#include "PCH.h"

#include "api/ALYSLC_API.h"
#include "splitcam/SacredSplitCamMath.h"
#include "splitcam/SplitCompositorDX11.h"
#include "splitcam/SplitSlimUI.h"
#include "splitcam/OroborousLobby.h"
#include "splitcam/OroborousCharCreator.h"
#include "splitcam/OroborousFollowers.h"

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace
{
    namespace M = SacredSplitCam::Math;

    // ---- Dynamic XInput Raw Struct (matches xinput1_4.dll ABI) --------------
    struct XInputGamepadRaw
    {
        std::uint16_t wButtons;
        std::uint8_t  bLeftTrigger;
        std::uint8_t  bRightTrigger;
        std::int16_t  sThumbLX;
        std::int16_t  sThumbLY;
        std::int16_t  sThumbRX;
        std::int16_t  sThumbRY;
    };

    struct XInputStateRaw
    {
        std::uint32_t    dwPacketNumber;
        XInputGamepadRaw Gamepad;
    };

    using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XInputStateRaw*);

    constexpr std::uint16_t kPadLThumb = 0x0040;
    constexpr std::uint16_t kPadRThumb = 0x0080;

    // ---- INI Configuration (Data\SKSE\Plugins\SacredSplitCam.ini) -----------
    struct SplitCamSettings
    {
        bool  enabledByDefault{ true };
        bool  doublePassPerFrame{ false }; // false = Alternate-Frame (1 RenderWorld per Present; required for Community Shaders 2.0 Deferred/HDR!); F7 toggles live
        bool  swapSides{ false };          // false = P2 Left / P1 Right (per user seating)
        bool  disableTAAInSplit{ true };
        bool  hideVanillaHUDInSplit{ true };
        bool  cameraWallCollision{ true };
        bool  invertLeftStickX[2]{ false, false };
        bool  invertLeftStickY[2]{ false, false };
        int   maxVanillaFollowers{ 3 };
        float verticalFOV{ 72.0f };
        float seamPixels{ 2.0f };
        M::OrbitConfig orbit{};
    };

    SplitCamSettings g_cfg{};

    void LoadOrCreateIni()
    {
        std::filesystem::path iniPath = "Data\\SKSE\\Plugins\\Oroborous.ini";
        const std::filesystem::path legacyIni = "Data\\SKSE\\Plugins\\SacredSplitCam.ini";
        if (!std::filesystem::exists(iniPath) && std::filesystem::exists(legacyIni)) {
            iniPath = legacyIni;
        }
        if (!std::filesystem::exists(iniPath)) {
            std::error_code ec;
            std::filesystem::create_directories(iniPath.parent_path(), ec);
            std::ofstream out(iniPath);
            if (out) {
                out << "; Oroborous - Dual-Camera Vertical Split-Screen Co-op for ALYSLC (SE 1.5.97 & AE 1.6.1170)\n"
                    << "; Toggle split-screen live anytime with [F8] or [L3 + R3 (click both sticks)]\n"
                    << "; Switch Double-Pass (both views every frame) vs Alternate-Frame (lighter GPU) with [F7]\n\n"
                    << "[General]\n"
                    << "bEnabledByDefault = 1\n"
                    << "; 0 = Alternate-Frame (1 RenderWorld per Present - REQUIRED for Community Shaders 2.0 Deferred/HDR & half GPU load)\n"
                    << "; 1 = Double-Pass (both views in 1 frame - vanilla/non-CS only; F7 toggles live)\n"
                    << "bDoublePassPerFrame = 0\n"
                    << "; 0 = Player 2 on LEFT, Player 1 on RIGHT (matches seating)\n"
                    << "; 1 = Player 1 on LEFT, Player 2 on RIGHT\n"
                    << "bSwapSides = 0\n"
                    << "; Automatically suppresses vanilla TAA while split-screen is active to prevent alternating-frame ghosting\n"
                    << "bDisableTAAInSplitScreen = 1\n"
                    << "; Automatically hides vanilla centered HUD while split-screen is active so per-half HUD (top compass + slim Sarah bars) shines\n"
                    << "bHideVanillaHUDInSplit = 1\n"
                    << "fSeamPixels = 2.0\n\n"
                    << "[Camera]\n"
                    << "fVerticalFOV = 72.0\n"
                    << "fCameraDistance = 235.0\n"
                    << "fCameraMinDistance = 48.0\n"
                    << "fCameraHeightOffset = 118.0\n"
                    << "fCameraShoulderOffset = 46.0\n"
                    << "fRightStickSensX = 2.65\n"
                    << "fRightStickSensY = 1.95\n"
                    << "fRightStickDeadzone = 0.16\n"
                    << "bInvertY = 0\n\n"
                    << "[Followers]\n"
                    << "; Max vanilla followers for P1 (auto-yields if NFF/AFT/EFF/UMF/SFE is installed; co-op players P2-P4 never count)\n"
                    << "iMaxVanillaFollowers = 3\n";
            }
        }

        auto readBool = [&](const char* sec, const char* key, bool def) {
            return ::GetPrivateProfileIntA(sec, key, def ? 1 : 0, iniPath.string().c_str()) != 0;
        };
        auto readInt = [&](const char* sec, const char* key, int def) {
            return static_cast<int>(::GetPrivateProfileIntA(sec, key, def, iniPath.string().c_str()));
        };
        auto readFloat = [&](const char* sec, const char* key, float def) {
            char buf[64]{};
            ::GetPrivateProfileStringA(sec, key, "", buf, sizeof(buf), iniPath.string().c_str());
            if (!buf[0]) return def;
            try { return std::stof(buf); } catch (...) { return def; }
        };

        g_cfg.enabledByDefault     = readBool("General", "bEnabledByDefault", true);
        g_cfg.doublePassPerFrame   = readBool("General", "bDoublePassPerFrame", false);
        g_cfg.swapSides            = readBool("General", "bSwapSides", false);
        g_cfg.disableTAAInSplit    = readBool("General", "bDisableTAAInSplitScreen", true);
        g_cfg.hideVanillaHUDInSplit= readBool("General", "bHideVanillaHUDInSplit", true);
        g_cfg.cameraWallCollision  = readBool("Camera",  "bCameraWallCollision", true);
        g_cfg.seamPixels           = std::clamp(readFloat("General", "fSeamPixels", 2.0f), 0.0f, 12.0f);
        g_cfg.verticalFOV          = std::clamp(readFloat("Camera", "fVerticalFOV", 72.0f), 45.0f, 100.0f);
        g_cfg.orbit.distance       = std::clamp(readFloat("Camera", "fCameraDistance", 235.0f), 90.0f, 550.0f);
        g_cfg.orbit.minDistance    = std::clamp(readFloat("Camera", "fCameraMinDistance", 48.0f), 20.0f, 120.0f);
        g_cfg.orbit.heightOffset   = std::clamp(readFloat("Camera", "fCameraHeightOffset", 118.0f), 40.0f, 200.0f);
        g_cfg.orbit.shoulderOffset = std::clamp(readFloat("Camera", "fCameraShoulderOffset", 46.0f), -90.0f, 90.0f);
        g_cfg.orbit.sensX          = std::clamp(readFloat("Camera", "fRightStickSensX", 2.65f), 0.3f, 8.0f);
        g_cfg.orbit.sensY          = std::clamp(readFloat("Camera", "fRightStickSensY", 1.95f), 0.3f, 8.0f);
        g_cfg.orbit.deadzone       = std::clamp(readFloat("Camera", "fRightStickDeadzone", 0.16f), 0.04f, 0.45f);
        g_cfg.orbit.invertY        = readBool("Camera", "bInvertY", false);
        g_cfg.invertLeftStickX[0]  = readBool("Camera", "bInvertP1LeftStickX", false);
        g_cfg.invertLeftStickY[0]  = readBool("Camera", "bInvertP1LeftStickY", false);
        g_cfg.invertLeftStickX[1]  = readBool("Camera", "bInvertP2LeftStickX", false);
        g_cfg.invertLeftStickY[1]  = readBool("Camera", "bInvertP2LeftStickY", false);
        g_cfg.maxVanillaFollowers  = std::clamp(readInt("Followers", "iMaxVanillaFollowers", 3), 1, 10);

        logger::info("[SplitCam] Config loaded: enabled={} doublePass={} swapSides={} vFOV={:.1f} dist={:.0f} disableTAA={} maxFollowers={}",
            g_cfg.enabledByDefault, g_cfg.doublePassPerFrame, g_cfg.swapSides, g_cfg.verticalFOV, g_cfg.orbit.distance, g_cfg.disableTAAInSplit, g_cfg.maxVanillaFollowers);
    }

    // ---- Module Runtime State -----------------------------------------------
    ALYSLC_API::IVALYSLC1* g_api1 = nullptr;
    ALYSLC_API::IVALYSLC3* g_api3 = nullptr;
    RE::TESGlobal*         g_tdmDirMoveGlob = nullptr;

    std::atomic<bool> g_userEnabled{ true };
    std::atomic<bool> g_doublePass{ true };
    std::atomic<bool> g_splitActiveThisFrame{ false };
    std::atomic<bool> g_resetCompositorPending{ false };
    std::atomic<int>  g_activeViewSlot{ 0 }; // 0 = Left viewport, 1 = Right viewport
    std::atomic<int>  g_didP1{ -1 };
    std::atomic<int>  g_didP2{ -1 };
    std::atomic<float> g_sharedCamYaw{ 0.0f };
    std::atomic<float> g_p1SkyrimRefYaw{ 0.0f };
    std::atomic<bool>  g_dialogueOpen{ false };
    std::atomic<int>   g_lastDialogueOwnerPid{ 0 };

    std::mutex g_camMutex;
    std::array<M::OrbitCamera, 2> g_cams{}; // [0] = P1 (PID 0), [1] = P2 (PID 1)
    std::array<float, 2> g_pendingRx{};     // Accumulated RS input per player
    std::array<float, 2> g_pendingRy{};
    std::array<bool, 4>  g_prevToggleChord{};
    std::array<std::atomic<double>, 2> g_lastActivatePressSec{ 0.0, 0.0 };

    double SteadyNowSecMain()
    {
        static const auto s_epoch = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_epoch).count();
    }

    std::uint64_t g_splitFrameCounter = 0;
    bool          g_needSeedBoth = true;
    bool          g_wasSplittingLastFrame = false;
    bool          g_savedTAASetting = false;
    bool          g_taaOverridden = false;
    std::chrono::steady_clock::time_point g_lastRenderTP = std::chrono::steady_clock::now();

    XInputGetStateFn g_origAlyslcXInput = nullptr;
    XInputGetStateFn g_origSkyrimXInput = nullptr;

    // Shared per-controller dedup + monotonic dwPacketNumber state across ALYSLC.dll & SkyrimSE.exe XInput hooks
    struct PadDedupSlot
    {
        bool             valid{ false };
        bool             servedAlyslc{ false };
        bool             servedSkyrim{ false };
        bool             splitActive{ false };
        int              pid{ -1 };
        XInputGamepadRaw rawGamepad{};
        XInputGamepadRaw alyslcOut{};
        XInputGamepadRaw skyrimOut{};
        std::chrono::steady_clock::time_point evalTP{};

        // [0] = ALYSLC.dll, [1] = SkyrimSE.exe
        std::array<bool, 2>             hasEmitted{};
        std::array<XInputGamepadRaw, 2> lastEmitted{};
        std::array<std::uint32_t, 2>    lastRawPkt{};
        std::array<std::uint32_t, 2>    synthPkt{};
    };

    std::mutex                        g_xinputMutex;
    std::array<PadDedupSlot, 4>       g_padCache{};
    std::array<std::atomic<double>,4> g_lastLobbyPollSec{};

    void EnsureALYSLCApi()
    {
        if (g_api1) return;
        if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
            auto* full = static_cast<ALYSLC_API::IVALYSLC3*>(p);
            g_api3 = full;
            g_api1 = full;
            logger::info("[SplitCam] Connected to ALYSLC_API cleanly");
        }
    }

    RE::Actor* GetCoopActor(std::int32_t a_pid)
    {
        EnsureALYSLCApi();
        if (!g_api1 || !g_api1->IsSessionActive()) return nullptr;
        const auto h = ALYSLC_API::FindPlayerByPID(g_api1, a_pid);
        if (auto ptr = h.get()) return ptr.get();
        if (a_pid == 0) return RE::PlayerCharacter::GetSingleton();
        return nullptr;
    }

    // Returns true ONLY during live 2-player co-op gameplay (or while Sarah's Split Sacred UI is open!).
    // Automatically drops cleanly back to full-screen during MainMenu, Loading, Map, Journal, Dialogue, Crafting, etc.
    // NOTE: Do NOT include FaderMenu here — Skyrim keeps "Fader Menu" permanently open at alpha=0 during all gameplay!
    bool ShouldSplitScreenNow()
    {
        EnsureALYSLCApi();
        const bool sessionActive = (g_api1 && g_api1->IsSessionActive());
        static std::string s_lastDiagState;

        auto noteBlocked = [&](const char* a_reason) -> bool {
            if (sessionActive && s_lastDiagState != a_reason) {
                s_lastDiagState = a_reason;
                logger::info("[SplitCam] Split-screen paused while co-op session active: {}", a_reason);
            }
            return false;
        };

        if (!sessionActive) {
            if (!s_lastDiagState.empty()) {
                s_lastDiagState.clear();
            }
            return false;
        }
        if (!g_userEnabled.load(std::memory_order_relaxed)) {
            return noteBlocked("user_disabled (F8 / L3+R3)");
        }

        auto* ui = RE::UI::GetSingleton();
        if (!ui) return noteBlocked("UI_singleton_null");

        const bool nativePopupOpen =
            ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
            ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME) ||
            ui->IsMenuOpen(RE::TutorialMenu::MENU_NAME);
        g_dialogueOpen.store(nativePopupOpen, std::memory_order_relaxed);

        // Keep split-screen ACTIVE during DialogueMenu so both players keep their own clean cameras
        // instead of dropping back to ALYSLC's shared camera (the talking player navigates DialogueMenu cleanly!).
        const char* blockingMenu = nullptr;
        if      (ui->IsMenuOpen(RE::MainMenu::MENU_NAME))        blockingMenu = "MainMenu";
        else if (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))     blockingMenu = "LoadingMenu";
        else if (ui->IsMenuOpen(RE::MapMenu::MENU_NAME))         blockingMenu = "MapMenu";
        else if (ui->IsMenuOpen(RE::JournalMenu::MENU_NAME))     blockingMenu = "JournalMenu";
        else if (ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME))    blockingMenu = "CraftingMenu";
        else if (ui->IsMenuOpen(RE::LockpickingMenu::MENU_NAME)) blockingMenu = "LockpickingMenu";
        else if (ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME))     blockingMenu = "RaceSexMenu";
        else if (ui->IsMenuOpen(RE::BarterMenu::MENU_NAME))      blockingMenu = "BarterMenu";
        else if (ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME))   blockingMenu = "ContainerMenu";
        else if (ui->IsMenuOpen(RE::GiftMenu::MENU_NAME))        blockingMenu = "GiftMenu";
        else if (ui->IsMenuOpen(RE::StatsMenu::MENU_NAME))       blockingMenu = "StatsMenu";
        else if (ui->IsMenuOpen(RE::BookMenu::MENU_NAME))        blockingMenu = "BookMenu";
        else if (ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME))   blockingMenu = "SleepWaitMenu";
        else if (ui->IsMenuOpen(RE::Console::MENU_NAME))         blockingMenu = "Console";
        if (blockingMenu) {
            return noteBlocked(blockingMenu);
        }

        auto* p1 = GetCoopActor(0);
        auto* p2 = GetCoopActor(1);
        if (!p1) return noteBlocked("P1_actor_null");
        if (!p2) return noteBlocked("P2_actor_null");
        if (!p1->Is3DLoaded()) return noteBlocked("P1_3D_not_loaded");

        // Partner Cell-Follow Watchdog: if P2 didn't cross a scripted teleport/door with P1
        // (e.g., exiting Alternate Start Reborn sanctum -> Whiterun/start location), bring P2 along after 2.0s.
        {
            auto* p1Cell  = p1->GetParentCell();
            auto* p2Cell  = p2->GetParentCell();
            auto* p1World = p1->GetWorldspace();
            auto* p2World = p2->GetWorldspace();
            const bool diffInterior = (p1Cell && p1Cell->IsInteriorCell() && p2Cell != p1Cell);
            const bool diffWorld    = (p1World != p2World);
            const bool farApart     = (!diffInterior && !diffWorld && p1Cell && p2Cell &&
                                       p1->GetPosition().GetDistance(p2->GetPosition()) > 4500.0f);
            const bool p2NeedsFollow = (!p2->Is3DLoaded() || diffInterior || diffWorld || farApart) &&
                                       !p1->IsDead() && !nativePopupOpen;

            static const auto s_t0 = std::chrono::steady_clock::now();
            const double nowSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_t0).count();
            static double s_separatedSinceSec = 0.0;
            static double s_lastFollowDispatchSec = -10.0;

            if (!p2NeedsFollow) {
                s_separatedSinceSec = 0.0;
            } else {
                if (s_separatedSinceSec <= 0.0) {
                    s_separatedSinceSec = nowSec;
                }
                if ((nowSec - s_separatedSinceSec) >= 2.0 && (nowSec - s_lastFollowDispatchSec) >= 3.5) {
                    s_lastFollowDispatchSec = nowSec;
                    if (auto* tasks = SKSE::GetTaskInterface()) {
                        const std::uint32_t p2FormID = p2->GetFormID();
                        tasks->AddTask([p2FormID]() {
                            EnsureALYSLCApi();
                            if (!g_api1 || !g_api1->IsSessionActive()) return;
                            auto* curP1 = GetCoopActor(0);
                            auto* curP2 = RE::TESForm::LookupByID<RE::Actor>(p2FormID);
                            if (!curP1 || !curP1->Is3DLoaded() || !curP2) return;

                            curP2->Enable(false);
                            if (curP2->GetParentCell() != curP1->GetParentCell() ||
                                curP2->GetWorldspace() != curP1->GetWorldspace() ||
                                !curP2->Is3DLoaded()) {
                                curP2->MoveTo(curP1);
                            }
                            if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
                                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
                                RE::Actor* p2Arg = curP2;
                                auto* tpArgs = RE::MakeFunctionArguments(std::move(p2Arg), true);
                                vm->DispatchStaticCall("ALYSLC", "TeleportToP1OrAway", tpArgs, cb);
                            }
                            auto* c = curP1->GetParentCell();
                            logger::info("[SplitCam] Partner cell-follow watchdog: brought P2 to P1 in '{}' (cell=0x{:08X})",
                                (c && c->GetName()) ? c->GetName() : "Cell",
                                c ? c->GetFormID() : 0u);
                        });
                    }
                }
            }
        }

        if (!p2->Is3DLoaded()) return noteBlocked("P2_3D_not_loaded");

        // Refresh controller DID mapping for our dual XInput IAT hooks
        const auto h0 = ALYSLC_API::FindPlayerByPID(g_api1, 0);
        const auto h1 = ALYSLC_API::FindPlayerByPID(g_api1, 1);
        const int did1 = h0 ? g_api1->GetALYSLCPlayerDID(h0) : -1;
        const int did2 = h1 ? g_api1->GetALYSLCPlayerDID(h1) : -1;
        const int prevDid1 = g_didP1.exchange(did1, std::memory_order_relaxed);
        const int prevDid2 = g_didP2.exchange(did2, std::memory_order_relaxed);

        if (s_lastDiagState != "ACTIVE" || prevDid1 != did1 || prevDid2 != did2) {
            s_lastDiagState = "ACTIVE";
            logger::info("[SplitCam] Split-screen ACTIVE: P1='{}' (did={}) | P2='{}' (did={}) | layout={} | doublePass={}",
                p1->GetName() ? p1->GetName() : "P1", did1,
                p2->GetName() ? p2->GetName() : "P2", did2,
                g_cfg.swapSides ? "P1 Left / P2 Right" : "P2 Left / P1 Right",
                g_doublePass.load(std::memory_order_relaxed));
        }
        return true;
    }

    void ToggleSplitScreen(const char* a_source)
    {
        const bool next = !g_userEnabled.load();
        g_userEnabled.store(next);
        g_needSeedBoth = true;
        if (!next) {
            g_resetCompositorPending.store(true, std::memory_order_relaxed);
            SacredSplitCam::SplitSlimUI::Get().CloseAll();
        }
        logger::info("[SplitCam] Split-Screen Camera {} (via {})", next ? "ENABLED" : "DISABLED", a_source);
        const char* msg = next
            ? (g_cfg.swapSides
                ? "Split-Screen Camera: ON (Left: P1 | Right: P2)"
                : "Split-Screen Camera: ON (Left: P2 | Right: P1)")
            : "Split-Screen Camera: OFF (Shared Camera)";
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddUITask([msg]() {
                RE::SendHUDMessage::ShowHUDMessage(msg, nullptr, true);
            });
        }
    }

    // ---- Havok Wall-Collision Raycast (Prevents Camera Clipping in Dungeons) -
    float CastCameraWallRay(RE::Actor* a_actor, const M::Vec3& a_from, const M::Vec3& a_to)
    {
        if (!g_cfg.cameraWallCollision || !a_actor) return 1.0f;
        if (!std::isfinite(a_from.x) || !std::isfinite(a_from.y) || !std::isfinite(a_from.z) ||
            !std::isfinite(a_to.x)   || !std::isfinite(a_to.y)   || !std::isfinite(a_to.z)) {
            return 1.0f;
        }
        const float dx = a_to.x - a_from.x;
        const float dy = a_to.y - a_from.y;
        const float dz = a_to.z - a_from.z;
        if (dx * dx + dy * dy + dz * dz < 1.0f) return 1.0f;

        auto* cell = a_actor->GetParentCell();
        auto* bhkWorld = cell ? cell->GetbhkWorld() : nullptr;
        if (!bhkWorld) return 1.0f;

        const float scale = RE::bhkWorld::GetWorldScale();
        RE::bhkPickData pick{};
        pick.rayInput.from = RE::hkVector4(a_from.x * scale, a_from.y * scale, a_from.z * scale, 0.0f);
        pick.rayInput.to   = RE::hkVector4(a_to.x * scale,   a_to.y * scale,   a_to.z * scale,   0.0f);
        pick.ray           = pick.rayInput.to - pick.rayInput.from;
        pick.rayInput.enableShapeCollectionFilter = true;
        // Layer 1 (Static) / collision filter matching camera raycast (ignores actors & triggers)
        pick.rayInput.filterInfo.filter = (1u << 16) | static_cast<std::uint32_t>(RE::COL_LAYER::kCameraPick);

        bool hit = false;
        {
            RE::BSReadLockGuard lock(bhkWorld->worldLock);
            hit = bhkWorld->PickObject(pick) && pick.rayOutput.HasHit();
        }
        if (hit) {
            return std::clamp(pick.rayOutput.hitFraction, 0.05f, 1.0f);
        }
        return 1.0f;
    }

    // ---- TAA Suppression Helper (Prevents Alternating-View Ghosting) --------
    void UpdateTAAOverride(bool a_suppress)
    {
        if (!g_cfg.disableTAAInSplit) return;
        auto* ism = RE::ImageSpaceManager::GetSingleton();
        auto* taa = ism ? ism->GetRuntimeData().BSImagespaceShaderISTemporalAA : nullptr;

        if (a_suppress) {
            if (!g_taaOverridden) {
                g_savedTAASetting = taa ? taa->taaEnabled : false;
                g_taaOverridden = true;
            }
            if (taa) taa->taaEnabled = false;
        } else if (g_taaOverridden) {
            if (taa) taa->taaEnabled = g_savedTAASetting;
            g_taaOverridden = false;
        }
    }

    // ---- Shared Dual-IAT XInputGetState Hook (ALYSLC.dll + SkyrimSE.exe) ----
    // Hooks BOTH ALYSLC.dll (XINPUT1_4.dll) AND SkyrimSE.exe (XINPUT1_3.dll) so:
    //   1) Bare D-Pad NEVER leaks to SkyrimSE OR ALYSLC to open vanilla menus (Inventory/Magic/Stats/Map/Favorites)!
    //   2) LB + D-Pad R/L/U/D opens slim per-half Inv/Magic/Skills/Map; Tap X drinks Quick-Potion; Hold X sheathes!
    //   3) Both P1 and P2 get independent Right-Stick orbit cameras & camera-relative Left-Stick movement!
    //   4) Same-frame duplicate polls from ALYSLC.dll + SkyrimSE.exe are cleanly deduped with monotonic dwPacketNumber!
    DWORD ProcessSharedXInput(
        DWORD            a_userIndex,
        XInputStateRaw*  a_state,
        XInputGetStateFn a_origFn,
        bool             a_forALYSLC)
    {
        const DWORD res = a_origFn ? a_origFn(a_userIndex, a_state) : ERROR_DEVICE_NOT_CONNECTED;
        if (a_userIndex < 4) {
            if (res == ERROR_SUCCESS) {
                g_lastLobbyPollSec[a_userIndex].store(SteadyNowSecMain(), std::memory_order_relaxed);
            } else {
                SacredSplitCam::OroborousLobby::Get().SetPortConnected(static_cast<int>(a_userIndex), false);
            }
        }
        if (res != ERROR_SUCCESS || !a_state || a_userIndex >= 4) {
            return res;
        }

        const bool splitNow = g_splitActiveThisFrame.load(std::memory_order_relaxed);
        const int did1 = g_didP1.load(std::memory_order_relaxed);
        const int did2 = g_didP2.load(std::memory_order_relaxed);
        int pid = -1;
        if (static_cast<int>(a_userIndex) == did1) pid = 0;
        else if (static_cast<int>(a_userIndex) == did2) pid = 1;

        const int consumer = a_forALYSLC ? 0 : 1;
        const XInputGamepadRaw raw = a_state->Gamepad;
        const std::uint32_t rawPkt = a_state->dwPacketNumber;
        const auto nowTP = std::chrono::steady_clock::now();

        bool triggerToggle = false;
        XInputGamepadRaw outGamepad = raw;
        std::uint32_t outPkt = rawPkt;

        {
            std::scoped_lock xlk(g_xinputMutex);
            auto& c = g_padCache[a_userIndex];
            const bool alreadyServedThisConsumer = a_forALYSLC ? c.servedAlyslc : c.servedSkyrim;
            const bool canReuse =
                c.valid &&
                !alreadyServedThisConsumer &&
                c.splitActive == splitNow &&
                c.pid == pid &&
                (std::memcmp(&raw, &c.rawGamepad, sizeof(raw)) == 0) &&
                ((nowTP - c.evalTP) < std::chrono::milliseconds(12));

            if (canReuse) {
                if (a_forALYSLC) c.servedAlyslc = true;
                else             c.servedSkyrim = true;
            } else {
                XInputGamepadRaw alyslcOut = raw;
                XInputGamepadRaw skyrimOut = raw;

                // 0. Oroborous Main Menu / Controller Side-Select Lobby (highest priority when open, or [Y] on MainMenu!)
                const bool mainMenuNow = SacredSplitCam::OroborousLobby::Get().IsMainMenuOpen();
                SacredSplitCam::PadSnapshot lobbySnap{
                    raw.wButtons, raw.bLeftTrigger, raw.bRightTrigger,
                    raw.sThumbLX, raw.sThumbLY, raw.sThumbRX, raw.sThumbRY
                };
                if (SacredSplitCam::OroborousLobby::Get().ProcessRawPad(
                        static_cast<int>(a_userIndex), lobbySnap, mainMenuNow, splitNow)) {
                    alyslcOut = {};
                    skyrimOut = {};
                } else {
                // Check toggle chord: Click Left Stick + Click Right Stick (L3 + R3) — deduped across both hooks!
                const bool chordNow = (raw.wButtons & (kPadLThumb | kPadRThumb)) == (kPadLThumb | kPadRThumb);
                const bool chordPrev = g_prevToggleChord[a_userIndex];
                g_prevToggleChord[a_userIndex] = chordNow;

                if (chordNow && !chordPrev && g_api1 && g_api1->IsSessionActive()) {
                    triggerToggle = true;
                    const auto stripped = static_cast<std::uint16_t>(raw.wButtons & ~(kPadLThumb | kPadRThumb));
                    alyslcOut.wButtons = stripped;
                    skyrimOut.wButtons = stripped;
                } else if (splitNow && pid >= 0) {
                    // If this specific player currently owns ANY native Skyrim menu (Map, Dialogue, Container, etc.),
                    // let their inputs pass untouched while the other player keeps split-screen camera & controls!
                    const int menuOwner = g_api3 ? g_api3->GetMenuControlPID() : -1;
                    if (menuOwner == 0 || menuOwner == 1) {
                        g_lastDialogueOwnerPid.store(menuOwner, std::memory_order_relaxed);
                    }
                    const bool ownsDialogueFallback =
                        (menuOwner < 0 && g_dialogueOpen.load(std::memory_order_relaxed) &&
                         pid == g_lastDialogueOwnerPid.load(std::memory_order_relaxed));
                    if (menuOwner == pid || ownsDialogueFallback) {
                        std::scoped_lock lk(g_camMutex);
                        g_pendingRx[pid] = 0.0f;
                        g_pendingRy[pid] = 0.0f;
                    } else {
                        static const bool s_hasSkyrimSouls = (::GetModuleHandleA("SkyrimSoulsRE.dll") != nullptr);
                        if ((raw.wButtons & 0x1000) != 0) {
                            g_lastActivatePressSec[pid].store(SteadyNowSecMain(), std::memory_order_relaxed);
                        }
                        SacredSplitCam::PadSnapshot padSnap{
                            raw.wButtons,
                            raw.bLeftTrigger,
                            raw.bRightTrigger,
                            raw.sThumbLX,
                            raw.sThumbLY,
                            raw.sThumbRX,
                            raw.sThumbRY
                        };
                        const bool charCreatorConsumed =
                            SacredSplitCam::OroborousCharCreator::Get().ProcessPadInput(pid, padSnap, true);
                        const bool slimMenuConsumed = charCreatorConsumed ||
                            SacredSplitCam::SplitSlimUI::Get().ProcessPadInput(pid, padSnap, true, s_hasSkyrimSouls);

                        XInputGamepadRaw san{};
                        san.wButtons      = padSnap.buttons;
                        san.bLeftTrigger  = padSnap.leftTrigger;
                        san.bRightTrigger = padSnap.rightTrigger;
                        san.sThumbLX      = padSnap.thumbLX;
                        san.sThumbLY      = padSnap.thumbLY;
                        san.sThumbRX      = padSnap.thumbRX;
                        san.sThumbRY      = padSnap.thumbRY;

                        auto applyCameraRelativeStick = [&](XInputGamepadRaw& outAlyslc, XInputGamepadRaw& outSkyrim, float myCamYaw) {
                            float lx = static_cast<float>(outAlyslc.sThumbLX) / 32767.0f;
                            float ly = static_cast<float>(outAlyslc.sThumbLY) / 32767.0f;
                            if (g_cfg.invertLeftStickX[pid]) lx = -lx;
                            if (g_cfg.invertLeftStickY[pid]) ly = -ly;
                            if (lx * lx + ly * ly > 0.002f) {
                                // ALYSLC uses cameraRoot->world.rotate (sharedYaw) for movement/actions.
                                const float sharedYaw = g_sharedCamYaw.load(std::memory_order_relaxed);
                                const auto rotAlyslc = M::RotateStickForCameraDelta(lx, ly, myCamYaw, sharedYaw);
                                outAlyslc.sThumbLX = static_cast<std::int16_t>(std::clamp(rotAlyslc.x * 32767.0f, -32767.0f, 32767.0f));
                                outAlyslc.sThumbLY = static_cast<std::int16_t>(std::clamp(rotAlyslc.y * 32767.0f, -32767.0f, 32767.0f));

                                // SkyrimSE + TrueDirectionalMovement (P1) uses (player->angle.z + ThirdPersonState->freeRotation.x),
                                // NOT ALYSLC's overridden cameraRoot->world.rotate! Compensate P1's Skyrim input against g_p1SkyrimRefYaw!
                                const float skyrimRefYaw = (pid == 0)
                                    ? g_p1SkyrimRefYaw.load(std::memory_order_relaxed)
                                    : sharedYaw;
                                const auto rotSkyrim = M::RotateStickForCameraDelta(lx, ly, myCamYaw, skyrimRefYaw);
                                outSkyrim.sThumbLX = static_cast<std::int16_t>(std::clamp(rotSkyrim.x * 32767.0f, -32767.0f, 32767.0f));
                                outSkyrim.sThumbLY = static_cast<std::int16_t>(std::clamp(rotSkyrim.y * 32767.0f, -32767.0f, 32767.0f));
                            }
                        };

                        if (slimMenuConsumed) {
                            float myCamYaw = 0.0f;
                            {
                                std::scoped_lock lk(g_camMutex);
                                g_pendingRx[pid] = 0.0f;
                                g_pendingRy[pid] = 0.0f;
                                myCamYaw = g_cams[pid].yaw;
                            }
                            alyslcOut = san;
                            skyrimOut = san;
                            if (s_hasSkyrimSouls && !charCreatorConsumed) {
                                applyCameraRelativeStick(alyslcOut, skyrimOut, myCamYaw);
                            }
                        } else {
                            const float rx = static_cast<float>(san.sThumbRX) / 32767.0f;
                            const float ry = static_cast<float>(san.sThumbRY) / 32767.0f;

                            float myCamYaw = 0.0f;
                            {
                                std::scoped_lock lk(g_camMutex);
                                g_pendingRx[pid] = rx;
                                g_pendingRy[pid] = ry;
                                myCamYaw = g_cams[pid].yaw;
                            }

                            // Zero Right Stick for BOTH ALYSLC & SkyrimSE so shared/native camera never fights split orbit!
                            san.sThumbRX = 0;
                            san.sThumbRY = 0;

                            alyslcOut = san;
                            skyrimOut = san;
                            applyCameraRelativeStick(alyslcOut, skyrimOut, myCamYaw);
                        }
                    }
                }
                }

                c.rawGamepad   = raw;
                c.alyslcOut    = alyslcOut;
                c.skyrimOut    = skyrimOut;
                c.splitActive  = splitNow;
                c.pid          = pid;
                c.evalTP       = nowTP;
                c.valid        = true;
                c.servedAlyslc = a_forALYSLC;
                c.servedSkyrim = !a_forALYSLC;
            }

            outGamepad = a_forALYSLC ? c.alyslcOut : c.skyrimOut;

            // Synthesize monotonic dwPacketNumber so SkyrimSE's BSWin32GamepadDevice never ignores
            // delayed state transitions (e.g., Hold X crossing the 0.30s Sheathe threshold while raw pkt is static)!
            const bool outputChanged = !c.hasEmitted[consumer] ||
                (std::memcmp(&outGamepad, &c.lastEmitted[consumer], sizeof(outGamepad)) != 0);
            const bool passthroughChanged = (!splitNow && rawPkt != c.lastRawPkt[consumer]);
            if (outputChanged || passthroughChanged) {
                c.synthPkt[consumer] = (std::max)(c.synthPkt[consumer] + 1u, rawPkt);
                c.lastEmitted[consumer] = outGamepad;
                c.hasEmitted[consumer] = true;
            }
            c.lastRawPkt[consumer] = rawPkt;
            outPkt = c.synthPkt[consumer];
        }

        if (triggerToggle) {
            ToggleSplitScreen("L3+R3");
        }

        a_state->Gamepad = outGamepad;
        a_state->dwPacketNumber = outPkt;
        return res;
    }

    DWORD WINAPI HookedALYSLCXInputGetState(DWORD a_userIndex, XInputStateRaw* a_state)
    {
        return ProcessSharedXInput(a_userIndex, a_state, g_origAlyslcXInput, true);
    }

    DWORD WINAPI HookedSkyrimXInputGetState(DWORD a_userIndex, XInputStateRaw* a_state)
    {
        return ProcessSharedXInput(a_userIndex, a_state, g_origSkyrimXInput, false);
    }

    bool PatchModuleXInputIAT(HMODULE a_mod, const char* a_modName, XInputGetStateFn& a_outOrig, XInputGetStateFn a_hookFn)
    {
        if (a_outOrig) return true; // already patched
        if (!a_mod) {
            logger::warn("[SplitCam] {} not loaded; XInput IAT hook skipped", a_modName);
            return false;
        }
        auto* base = reinterpret_cast<std::uint8_t*>(a_mod);
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

        const auto& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!impDir.VirtualAddress || !impDir.Size) return false;

        auto* desc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + impDir.VirtualAddress);
        for (; desc->Name; ++desc) {
            const char* dllName = reinterpret_cast<const char*>(base + desc->Name);
            if (!dllName) continue;
            const bool isXInputDll =
                (_stricmp(dllName, "XINPUT1_4.dll") == 0) ||
                (_stricmp(dllName, "XINPUT1_3.dll") == 0) ||
                (_stricmp(dllName, "XINPUT9_1_0.dll") == 0);
            if (!isXInputDll) continue;

            auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(
                base + (desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk));
            auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + desc->FirstThunk);

            for (; origThunk->u1.AddressOfData; ++origThunk, ++iatThunk) {
                bool isXInputGetState = false;
                bool byOrd = false;
                if (IMAGE_SNAP_BY_ORDINAL64(origThunk->u1.Ordinal)) {
                    // XINPUT1_4.dll and XINPUT1_3.dll both export XInputGetState at Ordinal 2!
                    isXInputGetState = (IMAGE_ORDINAL64(origThunk->u1.Ordinal) == 2);
                    byOrd = true;
                } else {
                    auto* impByName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
                    isXInputGetState = impByName && (std::strcmp(impByName->Name, "XInputGetState") == 0);
                }
                if (!isXInputGetState) continue;

                DWORD oldProt = 0;
                if (::VirtualProtect(&iatThunk->u1.Function, sizeof(void*), PAGE_READWRITE, &oldProt)) {
                    a_outOrig = reinterpret_cast<XInputGetStateFn>(iatThunk->u1.Function);
                    iatThunk->u1.Function = reinterpret_cast<ULONGLONG>(a_hookFn);
                    ::VirtualProtect(&iatThunk->u1.Function, sizeof(void*), oldProt, &oldProt);
                    logger::info("[SplitCam] Patched {} IAT {}::XInputGetState ({}) cleanly!",
                        a_modName, dllName, byOrd ? "Ordinal 2" : "by name");
                    return true;
                }
            }
        }
        logger::warn("[SplitCam] Could not locate XInputGetState in {} IAT", a_modName);
        return false;
    }

    void PatchAllXInputIATs()
    {
        PatchModuleXInputIAT(::GetModuleHandleA("ALYSLC.dll"), "ALYSLC.dll", g_origAlyslcXInput, &HookedALYSLCXInputGetState);
        PatchModuleXInputIAT(::GetModuleHandleA(nullptr),      "SkyrimSE.exe", g_origSkyrimXInput, &HookedSkyrimXInputGetState);
    }

    // ---- Keyboard F8 Toggle Sink --------------------------------------------
    class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        static KeySink* GetSingleton()
        {
            static KeySink s;
            return &s;
        }

        RE::BSEventNotifyControl ProcessEvent(
            RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
        {
            if (!a_event) return RE::BSEventNotifyControl::kContinue;
            for (auto* e = *a_event; e; e = e->next) {
                auto* btn = e->AsButtonEvent();
                if (!btn || !btn->IsDown()) continue;
                // F8 (0x42) -> Toggle Split-Screen ON/OFF
                // F7 (0x41) -> Switch Double-Pass vs Alternate-Frame mode
                // F9 (0x43) -> Toggle Oroborous Co-op Controller Lobby (Main Menu & In-Game!)
                // F10 (0x44) -> Open/Close Simultaneous Split-Screen Character Creator (Both Players!)
                if (btn->GetDevice() == RE::INPUT_DEVICE::kKeyboard) {
                    if (btn->GetIDCode() == 0x42) {
                        ToggleSplitScreen("F8");
                    } else if (btn->GetIDCode() == 0x43) {
                        SacredSplitCam::OroborousLobby::Get().ToggleLobby();
                    } else if (btn->GetIDCode() == 0x44) {
                        if (SacredSplitCam::OroborousCharCreator::Get().IsAnyOpen()) {
                            SacredSplitCam::OroborousCharCreator::Get().CloseAll();
                        } else if (g_splitActiveThisFrame.load(std::memory_order_relaxed)) {
                            SacredSplitCam::SplitSlimUI::Get().CloseAll();
                            SacredSplitCam::OroborousCharCreator::Get().OpenForBoth();
                        }
                    } else if (btn->GetIDCode() == 0x41) {
                        const bool next = !g_doublePass.load();
                        g_doublePass.store(next);
                        g_needSeedBoth = true;
                        logger::info("[SplitCam] Render mode switched to {}", next ? "DOUBLE-PASS (both views/frame)" : "ALTERNATE-FRAME");
                        const char* msg = next
                            ? "Split-Screen Mode: DOUBLE-PASS (Full FPS both halves)"
                            : "Split-Screen Mode: ALTERNATE-FRAME (Lighter GPU)";
                        if (auto* tasks = SKSE::GetTaskInterface()) {
                            tasks->AddUITask([msg]() { RE::SendHUDMessage::ShowHUDMessage(msg, nullptr, true); });
                        }
                    }
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // ---- Load-Door Travel Vote Hook (TESObjectDOOR::Activate vtable 0x37) ----
    struct DoorActivateHook
    {
        static bool thunk(
            RE::TESObjectDOOR*  a_this,
            RE::TESObjectREFR*  a_targetRef,
            RE::TESObjectREFR*  a_activatorRef,
            std::uint8_t        a_arg3,
            RE::TESBoundObject* a_object,
            std::int32_t        a_targetCount)
        {
            EnsureALYSLCApi();
            if (!a_this || !a_targetRef || !g_api1 || !g_api1->IsSessionActive() ||
                !g_userEnabled.load(std::memory_order_relaxed)) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }

            // Never intercept locked load doors (lockpicking/key handling stays untouched)
            if (a_targetRef->IsLocked()) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }

            // Skip normal interior swinging doors that don't trigger a load transition
            auto* extraTp = a_targetRef->extraList.GetByType<RE::ExtraTeleport>();
            const bool hasTp = (extraTp && extraTp->teleportData && extraTp->teleportData->linkedDoor);
            const bool hasRandomTp = !a_this->randomTeleports.empty();
            if (!hasTp && !hasRandomTp) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }

            // Allow previously approved vote activation straight through
            if (SacredSplitCam::SplitSlimUI::Get().IsDoorApprovedForBypass(a_targetRef->GetFormID())) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }

            auto* p1 = GetCoopActor(0);
            auto* p2 = GetCoopActor(1);
            if (!p1 || !p2 || !a_activatorRef) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }
            if (a_activatorRef != p1 && a_activatorRef != p2) {
                return func(a_this, a_targetRef, a_activatorRef, a_arg3, a_object, a_targetCount);
            }

            // Disambiguate true activating player (ALYSLC may route P2 door activation through P1!)
            int pid = (a_activatorRef == p2) ? 1 : 0;
            if (a_activatorRef == p1) {
                const double now = SteadyNowSecMain();
                const bool p1Recent = (now - g_lastActivatePressSec[0].load(std::memory_order_relaxed)) < 0.75;
                const bool p2Recent = (now - g_lastActivatePressSec[1].load(std::memory_order_relaxed)) < 0.75;
                if (p2Recent && !p1Recent) {
                    pid = 1;
                } else if (p2Recent && p1Recent) {
                    const float d1 = p1->GetPosition().GetDistance(a_targetRef->GetPosition());
                    const float d2 = p2->GetPosition().GetDistance(a_targetRef->GetPosition());
                    if (d2 + 24.0f < d1) pid = 1;
                }
            }

            std::string destLabel;
            if (hasTp) {
                if (auto linkedPtr = extraTp->teleportData->linkedDoor.get()) {
                    if (auto* cell = linkedPtr->GetParentCell(); cell && cell->IsInteriorCell()) {
                        const char* cn = cell->GetFullName();
                        if (!cn || !*cn) cn = cell->GetName();
                        if (cn && *cn) destLabel = cn;
                    } else if (auto* ws = linkedPtr->GetWorldspace()) {
                        const char* wn = ws->GetFullName();
                        if (!wn || !*wn) wn = ws->GetName();
                        if (wn && *wn) destLabel = wn;
                    }
                    if (destLabel.empty()) {
                        const char* ln = linkedPtr->GetDisplayFullName();
                        if (ln && *ln) destLabel = ln;
                    }
                }
            }
            if (destLabel.empty()) {
                const char* dn = a_targetRef->GetDisplayFullName();
                destLabel = (dn && *dn) ? dn : "Next Area";
            }

            if (SacredSplitCam::SplitSlimUI::Get().OnLoadDoorActivated(pid, a_targetRef, destLabel.c_str())) {
                return func(a_this, a_targetRef, p1, a_arg3, a_object, a_targetCount);
            }
            return false;
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // ---- Main::RenderWorld Pre/Post Camera Injection ------------------------
    struct SavedCameraState
    {
        bool              valid{ false };
        RE::NiTransform   rootLocal{};
        RE::NiTransform   rootWorld{};
        RE::NiTransform   niWorld{};
        RE::NiFrustum     frustum{};
        float             worldFOV{ 80.0f };
    };

    // ---- Vanilla Menu Interceptor (ContainerMenu / GiftMenu / Startup RaceSexMenu) ----
    class MenuInterceptSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        static MenuInterceptSink* GetSingleton()
        {
            static MenuInterceptSink s;
            return &s;
        }

        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            if (!a_event || !a_event->opening) return RE::BSEventNotifyControl::kContinue;
            auto* mq = RE::UIMessageQueue::GetSingleton();
            if (!mq) return RE::BSEventNotifyControl::kContinue;

            // 1. Suppress duplicate vanilla/ALYSLC RaceSexMenu once during seamless New-Game Split Char Creator
            if (a_event->menuName == RE::RaceSexMenu::MENU_NAME) {
                if (SacredSplitCam::OroborousLobby::Get().ConsumeStartupRaceMenuSuppression()) {
                    mq->AddMessage(RE::RaceSexMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    logger::info("[SplitCam] Suppressed initial startup RaceSexMenu once (Alternate Start advancing to Stage 10; Oroborous Split Char Creator queued)");
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            if (!g_userEnabled.load(std::memory_order_relaxed) || !g_api1 || !g_api1->IsSessionActive()) {
                return RE::BSEventNotifyControl::kContinue;
            }

            auto pickOwnerPID = [&](RE::TESObjectREFR* a_target) -> int {
                int ownerPid = g_api3 ? g_api3->GetMenuControlPID() : -1;
                if (ownerPid == 0 || ownerPid == 1) return ownerPid;
                if (a_target) {
                    auto* p1 = GetCoopActor(0);
                    auto* p2 = GetCoopActor(1);
                    if (p1 && p2) {
                        const float d1 = p1->GetPosition().GetDistance(a_target->GetPosition());
                        const float d2 = p2->GetPosition().GetDistance(a_target->GetPosition());
                        return (d2 + 12.0f < d1) ? 1 : 0;
                    }
                }
                return 0;
            };

            // Preserve full DialogueMenu ownership (including P2) across sub-prompts/MessageBoxes
            if (a_event->menuName == RE::DialogueMenu::MENU_NAME) {
                int talkingPid = g_api3 ? g_api3->GetMenuControlPID() : -1;
                RE::ObjectRefHandle speakerHandle{};
                if (auto* mtm = RE::MenuTopicManager::GetSingleton()) {
                    speakerHandle = mtm->speaker;
                }
                if (talkingPid != 0 && talkingPid != 1) {
                    const double nowSec = SteadyNowSecMain();
                    const double p1Sec  = g_lastActivatePressSec[0].load(std::memory_order_relaxed);
                    const double p2Sec  = g_lastActivatePressSec[1].load(std::memory_order_relaxed);
                    if ((nowSec - p2Sec) < 1.5 && p2Sec > p1Sec) {
                        talkingPid = 1;
                    } else if ((nowSec - p1Sec) < 1.5 && p1Sec > p2Sec) {
                        talkingPid = 0;
                    } else if (auto spk = speakerHandle.get()) {
                        auto* p1 = GetCoopActor(0);
                        auto* p2 = GetCoopActor(1);
                        if (p1 && p2) {
                            const float d1 = p1->GetPosition().GetDistance(spk->GetPosition());
                            const float d2 = p2->GetPosition().GetDistance(spk->GetPosition());
                            talkingPid = (d2 + 12.0f < d1) ? 1 : 0;
                        } else {
                            talkingPid = 0;
                        }
                    } else {
                        talkingPid = 0;
                    }
                    if (talkingPid == 1 && g_api3) {
                        g_api3->RequestMenuControl(1, RE::DialogueMenu::MENU_NAME, speakerHandle);
                    }
                }
                g_lastDialogueOwnerPid.store((talkingPid == 1) ? 1 : 0, std::memory_order_relaxed);
                return RE::BSEventNotifyControl::kContinue;
            }

            // 2. Replace ugly vanilla/SkyUI ContainerMenu with Oroborous Split Grid Container/Loot UI
            if (a_event->menuName == RE::ContainerMenu::MENU_NAME) {
                RE::NiPointer<RE::TESObjectREFR> refPtr;
                const auto handle = RE::ContainerMenu::GetTargetRefHandle();
                if (handle != 0) RE::LookupReferenceByHandle(handle, refPtr);
                if (refPtr) {
                    auto isFollowerFrameworkContainer = [](RE::TESForm* a_form) -> bool {
                        if (!a_form) return false;
                        if (auto* f = a_form->GetFile(0)) {
                            const char* fn = f->GetFilename().data();
                            if (_stricmp(fn, "Simple Outfit System.esp") == 0 ||
                                _stricmp(fn, "nwsFollowerFramework.esp") == 0) {
                                return true;
                            }
                        }
                        return false;
                    };
                    if (isFollowerFrameworkContainer(refPtr.get()) || isFollowerFrameworkContainer(refPtr->GetBaseObject())) {
                        logger::info("[SplitCam] Letting follower-mod native ContainerMenu open cleanly ('{}')",
                            refPtr->GetDisplayFullName() ? refPtr->GetDisplayFullName() : "Container");
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    const int pid = pickOwnerPID(refPtr.get());
                    const auto cmode = RE::ContainerMenu::GetContainerMode();
                    const bool isSteal = (cmode == RE::ContainerMenu::ContainerMode::kSteal ||
                                          cmode == RE::ContainerMenu::ContainerMode::kPickpocket);
                    SacredSplitCam::SplitSlimUI::Get().OpenContainerForPlayer(pid, refPtr.get(), isSteal, false);
                    mq->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    logger::info("[SplitCam] Intercepted ContainerMenu ('{}', pid={}, steal={}) -> Oroborous Grid Loot UI",
                        refPtr->GetDisplayFullName() ? refPtr->GetDisplayFullName() : "Container", pid, isSteal);
                }
            }
            // 3. Replace vanilla GiftMenu (partner trade / follower gift without quest script callback)
            else if (a_event->menuName == RE::GiftMenu::MENU_NAME) {
                if (!RE::GiftMenu::GetCallbackFn()) {
                    RE::NiPointer<RE::TESObjectREFR> refPtr;
                    const auto handle = RE::GiftMenu::GetReceiverRefHandle();
                    if (handle != 0) RE::LookupReferenceByHandle(handle, refPtr);
                    const int pid = pickOwnerPID(refPtr.get());
                    auto* partner = GetCoopActor(1 - pid);
                    if (refPtr && partner && refPtr->GetFormID() == partner->GetFormID()) {
                        SacredSplitCam::SplitSlimUI::Get().OpenMenuForPlayer(pid, 0);
                    } else if (refPtr) {
                        SacredSplitCam::SplitSlimUI::Get().OpenContainerForPlayer(pid, refPtr.get(), false, true);
                    } else {
                        SacredSplitCam::SplitSlimUI::Get().OpenMenuForPlayer(pid, 0);
                    }
                    mq->AddMessage(RE::GiftMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    logger::info("[SplitCam] Intercepted GiftMenu (pid={}) -> Oroborous Grid Inventory", pid);
                }
            }
            // 4. Replace vanilla fullscreen MagicMenu with that player's OWN per-half Sacred Grimoire (instant, no vote)
            else if (a_event->menuName == RE::MagicMenu::MENU_NAME) {
                const int ownerPid = (g_api3 && g_api3->GetMenuControlPID() == 1) ? 1 : 0;
                mq->AddMessage(RE::MagicMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::TweenMenu::MENU_NAME)) {
                    mq->AddMessage(RE::TweenMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                }
                SacredSplitCam::SplitSlimUI::Get().OpenMenuForPlayer(ownerPid, 1);
                logger::info("[SplitCam] Intercepted MagicMenu (pid={}) -> P{} Sacred Grimoire", ownerPid, ownerPid + 1);
            }
            // 5. Replace vanilla fullscreen InventoryMenu with that player's OWN per-half Grid Inventory (instant, no vote)
            else if (a_event->menuName == RE::InventoryMenu::MENU_NAME) {
                const int ownerPid = (g_api3 && g_api3->GetMenuControlPID() == 1) ? 1 : 0;
                mq->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::TweenMenu::MENU_NAME)) {
                    mq->AddMessage(RE::TweenMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                }
                SacredSplitCam::SplitSlimUI::Get().OpenMenuForPlayer(ownerPid, 0);
                logger::info("[SplitCam] Intercepted InventoryMenu (pid={}) -> P{} Grid Inventory", ownerPid, ownerPid + 1);
            }
            // 6. Intercept direct MapMenu opens (e.g. keyboard 'M' or TweenMenu -> Map) -> World Map Co-op Vote
            else if (a_event->menuName == RE::MapMenu::MENU_NAME) {
                if (!SacredSplitCam::SplitSlimUI::Get().IsMapApprovedForBypass()) {
                    const int ownerPid = (g_api3 && g_api3->GetMenuControlPID() == 1) ? 1 : 0;
                    mq->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    if (auto* ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(RE::TweenMenu::MENU_NAME)) {
                        mq->AddMessage(RE::TweenMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    }
                    SacredSplitCam::SplitSlimUI::Get().OnWorldMapRequested(ownerPid);
                    logger::info("[SplitCam] Intercepted MapMenu (pid={}) -> World Map Co-op Vote", ownerPid);
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void UpdateBothOrbitCameras(float a_dt, float a_sharedYaw)
    {
        static std::array<RE::FormID, 2> s_lastCellID{ 0, 0 };
        std::array<RE::Actor*, 2> actors = { GetCoopActor(0), GetCoopActor(1) };
        std::array<float, 2> rx{}, ry{};
        {
            std::scoped_lock lk(g_camMutex);
            rx = g_pendingRx;
            ry = g_pendingRy;
        }

        for (int pid = 0; pid < 2; ++pid) {
            auto* actor = actors[pid];
            if (!actor) continue;
            const auto pos = actor->GetPosition();
            const M::Vec3 actorV{ pos.x, pos.y, pos.z };

            const RE::FormID curCell = actor->GetParentCell() ? actor->GetParentCell()->GetFormID() : 0u;
            const bool cellChanged = (curCell != 0u && s_lastCellID[pid] != 0u && curCell != s_lastCellID[pid]);
            if (curCell != 0u) s_lastCellID[pid] = curCell;
            const bool manualReset = SacredSplitCam::SplitSlimUI::Get().ConsumeCameraResetRequest(pid);

            M::Vec3 piv{}, desired{};
            const auto ccPose = SacredSplitCam::OroborousCharCreator::Get().GetCameraPose(pid);
            {
                std::scoped_lock lk(g_camMutex);
                auto& cam = g_cams[pid];
                if (!cam.initialized || cellChanged || manualReset) {
                    cam.Reset(actorV, actor->GetAngleZ(), g_cfg.orbit);
                    if (cellChanged) {
                        logger::info("[SplitCam] P{} cell changed (0x{:08X}) -> camera re-seeded behind actor", pid + 1, curCell);
                    }
                }

                if (ccPose.active) {
                    M::OrbitConfig ccCfg = g_cfg.orbit;
                    ccCfg.distance       = ccPose.distance;
                    ccCfg.heightOffset   = ccPose.heightOffset;
                    ccCfg.shoulderOffset = ccPose.shoulderOffset;
                    cam.yaw   = M::WrapAngle0To2Pi(actor->GetAngleZ() + M::kPi + ccPose.yawOffsetRad);
                    cam.pitch = ccPose.pitchRad;
                    cam.UpdatePivotAndDesired(actorV, a_dt, ccCfg, piv, desired);
                } else {
                    if (pid == 0 && g_didP1.load(std::memory_order_relaxed) >= 4) {
                        cam.yaw = a_sharedYaw;
                    } else {
                        cam.ApplyRightStick(rx[pid], ry[pid], a_dt, g_cfg.orbit);
                    }
                    cam.UpdatePivotAndDesired(actorV, a_dt, g_cfg.orbit, piv, desired);
                }
            }

            const float hitFrac = CastCameraWallRay(actor, piv, desired);

            {
                std::scoped_lock lk(g_camMutex);
                g_cams[pid].FinalizeWithCollision(piv, desired, hitFrac, a_dt, g_cfg.orbit);
            }
        }
    }

    SavedCameraState ApplySplitCameraForView(int a_viewSlot, bool a_updateOrbits)
    {
        SavedCameraState saved{};
        auto* playerCam = RE::PlayerCamera::GetSingleton();
        auto* niCam = RE::Main::WorldRootCamera();
        if (!playerCam || !playerCam->cameraRoot || !niCam) return saved;

        if (a_updateOrbits) {
            const auto& curRot = playerCam->cameraRoot->world.rotate;
            const float sharedYaw = M::ExtractSkyrimYaw(curRot.entry);
            g_sharedCamYaw.store(sharedYaw, std::memory_order_relaxed);

            // Track P1's exact Skyrim/TDM reference yaw dynamically:
            //   - When 360° freeRotationEnabled is active on ThirdPersonState, TDM/movement uses
            //     (angle.z + freeRotation.x) regardless of the TDM global toggle state.
            //   - Otherwise (blocking, freeRotation disabled, dialogue/camera lock), movement uses
            //     sharedYaw (never bare angle.z, which can be 180° opposite sharedYaw and rotates with P1!).
            float p1SkyrimRefYaw = sharedYaw;
            float dbgP1AngZ = 0.0f, dbgFreeX = 0.0f;
            int   dbgCamState = -1;
            bool  freeRotEnabled = false;
            const bool tdmGlob = (!g_tdmDirMoveGlob || g_tdmDirMoveGlob->value > 0.5f);
            if (auto* p1 = GetCoopActor(0); p1 && playerCam->currentState) {
                dbgP1AngZ = p1->GetAngleZ();
                dbgCamState = static_cast<int>(playerCam->currentState->id);
                if (playerCam->currentState->id == RE::CameraState::kThirdPerson ||
                    playerCam->currentState->id == RE::CameraState::kMount ||
                    playerCam->currentState->id == RE::CameraState::kDragon) {
                    auto* tps = static_cast<RE::ThirdPersonState*>(
                        playerCam->cameraStates[RE::CameraState::kThirdPerson].get());
                    if (tps) {
                        dbgFreeX = tps->freeRotation.x;
                        freeRotEnabled = tps->freeRotationEnabled;
                        p1SkyrimRefYaw = freeRotEnabled
                            ? M::WrapAngle0To2Pi(dbgP1AngZ + dbgFreeX)
                            : sharedYaw;
                    }
                } else if (playerCam->currentState->id == RE::CameraState::kFirstPerson) {
                    p1SkyrimRefYaw = M::WrapAngle0To2Pi(dbgP1AngZ);
                }
            }
            g_p1SkyrimRefYaw.store(p1SkyrimRefYaw, std::memory_order_relaxed);

            static int  s_prevCamState = -99;
            static bool s_prevFreeRot  = false;
            if (s_prevCamState != dbgCamState || s_prevFreeRot != freeRotEnabled) {
                s_prevCamState = dbgCamState;
                s_prevFreeRot  = freeRotEnabled;
                logger::info("[SplitCam] Yaw ref transition: camState={} freeRotEnabled={} tdmGlob={} | angleZ={:.1f}deg freeRotX={:.1f}deg -> p1Ref={:.1f}deg shared={:.1f}deg",
                    dbgCamState, freeRotEnabled, tdmGlob,
                    dbgP1AngZ * (180.0f / M::kPi),
                    dbgFreeX * (180.0f / M::kPi),
                    p1SkyrimRefYaw * (180.0f / M::kPi),
                    sharedYaw * (180.0f / M::kPi));
            }

            // Compute dt & update both independent smooth orbit cameras once per frame
            const auto nowTP = std::chrono::steady_clock::now();
            const float dt = std::clamp(
                std::chrono::duration<float>(nowTP - g_lastRenderTP).count(), 0.001f, 0.05f);
            g_lastRenderTP = nowTP;
            UpdateBothOrbitCameras(dt, sharedYaw);
        }

        // Seat mapping: slot 0 = Left viewport, slot 1 = Right viewport
        // Default (swapSides=false): Left = P2 (PID 1), Right = P1 (PID 0)
        const int targetPID = g_cfg.swapSides
            ? (a_viewSlot == 0 ? 0 : 1)
            : (a_viewSlot == 0 ? 1 : 0);

        M::Vec3 camPos{};
        float camPitch = 0.14f, camYaw = 0.0f;
        {
            std::scoped_lock lk(g_camMutex);
            camPos = g_cams[targetPID].computedPos;
            camPitch = g_cams[targetPID].pitch;
            camYaw = g_cams[targetPID].yaw;
        }

        // Save original Skyrim camera & frustum verbatim
        saved.valid     = true;
        saved.rootLocal = playerCam->cameraRoot->local;
        saved.rootWorld = playerCam->cameraRoot->world;
        saved.niWorld   = niCam->world;
        saved.frustum   = niCam->GetRuntimeData2().viewFrustum;
        saved.worldFOV  = playerCam->worldFOV;

        // Build exact Skyrim orthonormal camera matrices & half-width projection frustum
        const auto basis = M::BuildSkyrimCameraMatrices(camPitch, camYaw);
        const auto screenSz = RE::BSGraphics::Renderer::GetScreenSize();
        const auto halfF = M::ComputeHalfFrustum(
            static_cast<float>(screenSz.width), static_cast<float>(screenSz.height),
            g_cfg.verticalFOV, saved.frustum.fNear, saved.frustum.fFar);

        RE::NiMatrix3 nodeMat{}, niMat{};
        std::memcpy(nodeMat.entry, basis.nodeMat.m, sizeof(nodeMat.entry));
        std::memcpy(niMat.entry, basis.niMat.m, sizeof(niMat.entry));

        const RE::NiPoint3 pPos{ camPos.x, camPos.y, camPos.z };
        playerCam->cameraRoot->local.translate = pPos;
        playerCam->cameraRoot->world.translate = pPos;
        playerCam->cameraRoot->local.rotate = nodeMat;
        playerCam->cameraRoot->world.rotate = nodeMat;

        niCam->world.translate = pPos;
        niCam->world.rotate = niMat;

        auto& vf = niCam->GetRuntimeData2().viewFrustum;
        vf.fLeft   = halfF.left;
        vf.fRight  = halfF.right;
        vf.fTop    = halfF.top;
        vf.fBottom = halfF.bottom;

        RE::NiUpdateData upd{};
        playerCam->cameraRoot->UpdateDownwardPass(upd, 0);
        return saved;
    }

    void RestoreCameraState(const SavedCameraState& a_saved)
    {
        if (!a_saved.valid) return;
        auto* playerCam = RE::PlayerCamera::GetSingleton();
        auto* niCam = RE::Main::WorldRootCamera();
        if (!playerCam || !playerCam->cameraRoot || !niCam) return;

        playerCam->cameraRoot->local = a_saved.rootLocal;
        playerCam->cameraRoot->world = a_saved.rootWorld;
        playerCam->worldFOV = a_saved.worldFOV;

        niCam->world = a_saved.niWorld;
        niCam->GetRuntimeData2().viewFrustum = a_saved.frustum;

        RE::NiUpdateData upd{};
        playerCam->cameraRoot->UpdateDownwardPass(upd, 0);
    }

    void RunSplitRenderWorld(RE::Main* a_this, bool a_arg2, REL::Relocation<void(RE::Main*, bool)>& a_orig)
    {
        if (g_resetCompositorPending.exchange(false, std::memory_order_relaxed)) {
            SacredSplitCam::SplitCompositorDX11::Get().ResetTextures();
        }
        const bool split = ShouldSplitScreenNow();
        g_splitActiveThisFrame.store(split, std::memory_order_relaxed);
        UpdateTAAOverride(split);

        if (!split) {
            if (g_wasSplittingLastFrame) {
                g_wasSplittingLastFrame = false;
                g_needSeedBoth = true;
            }
            a_orig(a_this, a_arg2);
            return;
        }

        g_wasSplittingLastFrame = true;

        if (g_doublePass.load(std::memory_order_relaxed)) {
            // Double-Pass Full-FPS Mode (inspired by Oblivion SplitScreen sMode=double):
            // Render Pass 1 (Left = P2), capture to Left view texture, then render Pass 2 (Right = P1).
            // DrawInterfaceStartHook then captures Pass 2 into Right view texture and composites both!
            const auto saved = ApplySplitCameraForView(0, true);
            a_orig(a_this, a_arg2);

            bool capturedLeft = false;
            if (auto* rData = RE::BSGraphics::Renderer::GetRendererDataSingleton()) {
                if (rData->forwarder && rData->context && rData->renderWindows[0].swapChain) {
                    capturedLeft = SacredSplitCam::SplitCompositorDX11::Get().CaptureOnly(
                        reinterpret_cast<ID3D11Device*>(rData->forwarder),
                        reinterpret_cast<ID3D11DeviceContext*>(rData->context),
                        reinterpret_cast<IDXGISwapChain*>(rData->renderWindows[0].swapChain),
                        0, false);
                }
            }

            // Restore original base transform before applying Slot 1 camera cleanly
            RestoreCameraState(saved);
            if (capturedLeft) {
                const auto saved2 = ApplySplitCameraForView(1, false);
                g_activeViewSlot.store(1, std::memory_order_relaxed);
                g_needSeedBoth = false;
                a_orig(a_this, a_arg2);
                RestoreCameraState(saved2);
            } else {
                // Fallback if swapchain wasn't ready on first frame
                g_activeViewSlot.store(0, std::memory_order_relaxed);
            }
            return;
        }

        // Alternate-Frame Mode (1 clean Main::RenderWorld per Present -> 100% Community Shaders 2.0 Deferred/HDR safe!)
        const auto frameIdx = g_splitFrameCounter++;
        const int viewSlot = static_cast<int>(frameIdx & 1ULL);
        g_activeViewSlot.store(viewSlot, std::memory_order_relaxed);

        const auto saved = ApplySplitCameraForView(viewSlot, true);
        a_orig(a_this, a_arg2);
        RestoreCameraState(saved);

        if (frameIdx < 5) {
            logger::info("[SplitCam] Split frame #{} RenderWorld done (slot={}, mode=AlternateFrame)", frameIdx + 1, viewSlot);
        }
    }

    // ---- SE 1.5.97 & AE 1.6.1170 Render Hooks -------------------------------
    struct MainRenderWorldHook1
    {
        static void thunk(RE::Main* a_this, bool a_arg2)
        {
            static bool s_logged = false;
            if (!s_logged) {
                s_logged = true;
                logger::info("[SplitCam] MainRenderWorldHook1 active (first frame rendered)");
            }
            RunSplitRenderWorld(a_this, a_arg2, func);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    struct MainRenderWorldHook2
    {
        static void thunk(RE::Main* a_this, bool a_arg2)
        {
            static bool s_logged = false;
            if (!s_logged) {
                s_logged = true;
                logger::info("[SplitCam] MainRenderWorldHook2 active (first alt frame rendered)");
            }
            RunSplitRenderWorld(a_this, a_arg2, func);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    struct MainRenderWorldHook3
    {
        static void thunk(RE::Main* a_this, bool a_arg2)
        {
            static bool s_logged = false;
            if (!s_logged) {
                s_logged = true;
                logger::info("[SplitCam] MainRenderWorldHook3 active (first AE PGO frame rendered at Main::Draw+0x4C8)");
            }
            RunSplitRenderWorld(a_this, a_arg2, func);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    // Runs RIGHT AFTER 3D World Post-Processing writes to SwapChain BackBuffer
    // and RIGHT BEFORE Scaleform HUD & Sarah's Split Sacred UI render!
    struct DrawInterfaceStartHook
    {
        static void thunk(std::int64_t a_ui)
        {
            static bool s_logged = false;
            if (!s_logged) {
                s_logged = true;
                logger::info("[SplitCam] DrawInterfaceStartHook active (first UI pass)");
            }
            const bool split = g_splitActiveThisFrame.load(std::memory_order_relaxed);
            auto* rData = RE::BSGraphics::Renderer::GetRendererDataSingleton();

            if (split && rData && rData->forwarder && rData->context && rData->renderWindows[0].swapChain) {
                const int slot = g_activeViewSlot.load(std::memory_order_relaxed);
                const bool seed = g_needSeedBoth;
                if (SacredSplitCam::SplitCompositorDX11::Get().CaptureAndComposite(
                        reinterpret_cast<ID3D11Device*>(rData->forwarder),
                        reinterpret_cast<ID3D11DeviceContext*>(rData->context),
                        reinterpret_cast<IDXGISwapChain*>(rData->renderWindows[0].swapChain),
                        slot, seed, g_cfg.seamPixels)) {
                    g_needSeedBoth = false;
                }
                static std::uint32_t s_uiSplitFrames = 0;
                if (s_uiSplitFrames < 5) {
                    ++s_uiSplitFrames;
                    logger::info("[SplitCam] Split frame #{} CaptureAndComposite done (slot={}, seed={})", s_uiSplitFrames, slot, seed);
                }
            }

            // Let Skyrim's Scaleform menus render normally
            func(a_ui);

            // Poll all 4 XInput ports for live presence + Lobby input (Skyrim only polls XInput 0 on MainMenu,
            // and unassigned 3P/4P ports aren't polled in gameplay unless we check them here!)
            if (SacredSplitCam::OroborousLobby::Get().IsMainMenuOpen() ||
                SacredSplitCam::OroborousLobby::Get().IsLobbyOpen()) {
                if (auto pollFn = g_origSkyrimXInput ? g_origSkyrimXInput : g_origAlyslcXInput) {
                    const bool mm = SacredSplitCam::OroborousLobby::Get().IsMainMenuOpen();
                    const bool lb = SacredSplitCam::OroborousLobby::Get().IsLobbyOpen();
                    const double nowS = SteadyNowSecMain();
                    for (DWORD ci = 0; ci < 4; ++ci) {
                        XInputStateRaw st{};
                        const bool conn = (pollFn(ci, &st) == ERROR_SUCCESS);
                        SacredSplitCam::OroborousLobby::Get().SetPortConnected(static_cast<int>(ci), conn);
                        if (conn && lb && (nowS - g_lastLobbyPollSec[ci].load(std::memory_order_relaxed)) > 0.012) {
                            SacredSplitCam::PadSnapshot ps{
                                st.Gamepad.wButtons, st.Gamepad.bLeftTrigger, st.Gamepad.bRightTrigger,
                                st.Gamepad.sThumbLX, st.Gamepad.sThumbLY, st.Gamepad.sThumbRX, st.Gamepad.sThumbRY
                            };
                            SacredSplitCam::OroborousLobby::Get().ProcessRawPad(static_cast<int>(ci), ps, mm, split);
                        }
                    }
                }
            }

            // Render Slim Modernized Split HUD (top-center compass + Sarah bars), Per-Half Menus,
            // Simultaneous Split Character Creator, & Oroborous Main Menu / P1-P4 Lobby on top!
            if (rData && rData->forwarder && rData->context && rData->renderWindows[0].swapChain) {
                float yaw1 = 0.0f, yaw2 = 0.0f;
                {
                    std::scoped_lock lk(g_camMutex);
                    yaw1 = g_cams[0].yaw;
                    yaw2 = g_cams[1].yaw;
                }
                SacredSplitCam::FrameRenderInfo fi{};
                fi.device         = reinterpret_cast<ID3D11Device*>(rData->forwarder);
                fi.context        = reinterpret_cast<ID3D11DeviceContext*>(rData->context);
                fi.swapChain      = reinterpret_cast<IDXGISwapChain*>(rData->renderWindows[0].swapChain);
                fi.hwnd           = rData->renderWindows[0].hWnd;
                fi.splitActive    = split;
                fi.swapSides      = g_cfg.swapSides;
                fi.swapSidesPtr   = &g_cfg.swapSides;
                fi.hideVanillaHUD = g_cfg.hideVanillaHUDInSplit;
                fi.doublePassMode = g_doublePass.load(std::memory_order_relaxed);
                fi.camYawP1       = yaw1;
                fi.camYawP2       = yaw2;
                SacredSplitCam::SplitSlimUI::Get().RenderFrame(fi);
            }
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    template <class HookT>
    bool InstallVerifiedCallHook(std::uintptr_t a_addr, const char* a_label)
    {
        const auto opcode = *reinterpret_cast<const std::uint8_t*>(a_addr);
        if (opcode != 0xE8) {
            logger::error("[SplitCam] Refusing to patch {}: expected 0xE8 CALL, found 0x{:02X} at 0x{:X}",
                a_label, opcode, a_addr);
            return false;
        }
        auto& trampoline = SKSE::GetTrampoline();
        HookT::func = trampoline.write_call<5>(a_addr, HookT::thunk);
        logger::info("[SplitCam] Installed call hook {} at 0x{:X}", a_label, a_addr);
        return true;
    }

    std::uintptr_t FindDirectCallToTarget(std::uintptr_t a_funcStart, std::size_t a_maxBytes, std::uintptr_t a_expectedTarget)
    {
        const auto* code = reinterpret_cast<const std::uint8_t*>(a_funcStart);
        for (std::size_t i = 0; i + 5 <= a_maxBytes; ++i) {
            if (code[i] != 0xE8) continue;
            std::int32_t rel = 0;
            std::memcpy(&rel, code + i + 1, sizeof(rel));
            const auto callSite = a_funcStart + i;
            const auto target = static_cast<std::uintptr_t>(
                static_cast<std::intptr_t>(callSite + 5) + static_cast<std::intptr_t>(rel));
            if (target == a_expectedTarget) {
                return callSite;
            }
        }
        return 0;
    }

    void LogDirectCallsInRange(std::uintptr_t a_funcStart, std::size_t a_maxBytes, const char* a_name)
    {
        const auto* code = reinterpret_cast<const std::uint8_t*>(a_funcStart);
        for (std::size_t i = 0; i + 5 <= a_maxBytes; ++i) {
            if (code[i] != 0xE8) continue;
            std::int32_t rel = 0;
            std::memcpy(&rel, code + i + 1, sizeof(rel));
            const auto callSite = a_funcStart + i;
            const auto target = static_cast<std::uintptr_t>(
                static_cast<std::intptr_t>(callSite + 5) + static_cast<std::intptr_t>(rel));
            logger::info("[SplitCam]   {} +0x{:03X} -> 0x{:X}", a_name, i, target);
        }
    }

    void InstallRenderHooks()
    {
        // Verified Address Library IDs for BOTH SE 1.5.97 and AE 1.6.1170+:
        //   Main::Draw                  = SE 35556 (0x5B1020, size 0x600) | AE 36555 (0x643C00, size 0x670)
        //   Main::DrawAlt (RW caller 2) = SE 35558 (0x5B1650, size 0x0C0) | AE 36557 (0x6442A0, size 0x0C0)
        //   Main::RenderWorld           = SE 35559 (0x5B1710, size 0x150) | AE 36558 (0x644360, size 0x150)
        //   UI::DrawInterfaceStart      = SE 79947 (0xEBF510, size 0x390) | AE 82084 (0xFA4F00, size 0x400)
        const auto mainDrawAddr      = REL::RelocationID(35556, 36555).address();
        const auto altDrawAddr       = REL::RelocationID(35558, 36557).address();
        const auto renderWorldTarget = REL::RelocationID(35559, 36558).address();
        const auto drawUiTarget      = REL::RelocationID(79947, 82084).address();

        logger::info("[SplitCam] Resolved targets: Main::Draw=0x{:X} AltDraw=0x{:X} RenderWorld=0x{:X} DrawInterfaceStart=0x{:X}",
            mainDrawAddr, altDrawAddr, renderWorldTarget, drawUiTarget);

        const std::size_t mainScanLen = REL::Module::IsAE() ? 0x670 : 0x600;
        const std::size_t altScanLen  = 0x0C0;

        auto rwCall1 = FindDirectCallToTarget(mainDrawAddr, mainScanLen, renderWorldTarget);
        auto rwCall2 = FindDirectCallToTarget(altDrawAddr,  altScanLen,  renderWorldTarget);
        auto uiCall  = FindDirectCallToTarget(mainDrawAddr, mainScanLen, drawUiTarget);

        // Fallback to verified fixed offsets if another SKSE plugin (e.g. HitchHunter.dll) already patched the E8 rel32 before us:
        //   SE 1.5.97:   Main::Draw+0x2DC -> RenderWorld, AltDraw+0x78 -> RenderWorld, Main::Draw+0x3AB -> DrawInterfaceStart
        //   AE 1.6.1170: Main::Draw+0x284 AND Main::Draw+0x4C8 -> RenderWorld (PGO hot callsite!), AltDraw+0x78 -> RenderWorld, Main::Draw+0x371 -> DrawInterfaceStart
        std::uintptr_t rwCall3 = 0;
        const bool isAE1170 = REL::Module::IsAE() && REL::Module::get().version() >= REL::Version(1, 6, 1170, 0);
        if (!rwCall1) {
            if (REL::Module::IsSE()) {
                rwCall1 = mainDrawAddr + 0x2DC;
            } else if (isAE1170) {
                rwCall1 = mainDrawAddr + 0x284;
                logger::info("[SplitCam] Main::Draw->RenderWorld[1] already hooked by earlier plugin; chaining at verified AE offset Main::Draw+0x284");
            }
        }
        if (isAE1170) {
            // AE 1.6.1170 Main::Draw has TWO RenderWorld callsites (+0x284 and +0x4C8); +0x4C8 is the hot gameplay block!
            const auto secondSite = mainDrawAddr + 0x4C8;
            if (rwCall1 != secondSite) {
                rwCall3 = secondSite;
            }
        }
        if (!rwCall2 && (REL::Module::IsSE() || REL::Module::IsAE())) {
            rwCall2 = altDrawAddr + 0x78;
        }
        if (!uiCall) {
            if (REL::Module::IsSE()) {
                uiCall = mainDrawAddr + 0x3AB;
            } else if (isAE1170) {
                uiCall = mainDrawAddr + 0x371;
                logger::info("[SplitCam] Main::Draw->DrawInterfaceStart already hooked by earlier plugin; chaining at verified AE offset Main::Draw+0x371");
            }
        }

        if (rwCall1) {
            logger::info("[SplitCam] Found Main::Draw->RenderWorld[1] at Main::Draw+0x{:X}", rwCall1 - mainDrawAddr);
            InstallVerifiedCallHook<MainRenderWorldHook1>(rwCall1, "Main::Draw->RenderWorld[1]");
        } else {
            logger::error("[SplitCam] Could not locate E8 call to Main::RenderWorld (0x{:X}) inside Main::Draw (0x{:X})!",
                renderWorldTarget, mainDrawAddr);
            LogDirectCallsInRange(mainDrawAddr, mainScanLen, "Main::Draw");
        }

        if (rwCall3) {
            logger::info("[SplitCam] Found Main::Draw->RenderWorld[3] at Main::Draw+0x{:X}", rwCall3 - mainDrawAddr);
            InstallVerifiedCallHook<MainRenderWorldHook3>(rwCall3, "Main::Draw->RenderWorld[3]");
        }

        if (rwCall2) {
            logger::info("[SplitCam] Found Main::DrawAlt->RenderWorld[2] at AltDraw+0x{:X}", rwCall2 - altDrawAddr);
            InstallVerifiedCallHook<MainRenderWorldHook2>(rwCall2, "Main::Draw->RenderWorld[2]");
        } else {
            logger::error("[SplitCam] Could not locate E8 call to Main::RenderWorld (0x{:X}) inside AltDraw (0x{:X})!",
                renderWorldTarget, altDrawAddr);
            LogDirectCallsInRange(altDrawAddr, altScanLen, "Main::DrawAlt");
        }

        if (uiCall) {
            logger::info("[SplitCam] Found Main::Draw->DrawInterfaceStart at Main::Draw+0x{:X}", uiCall - mainDrawAddr);
            InstallVerifiedCallHook<DrawInterfaceStartHook>(uiCall, "Main::Draw->DrawInterfaceStart");
        } else {
            logger::error("[SplitCam] Could not locate E8 call to DrawInterfaceStart (0x{:X}) inside Main::Draw (0x{:X})!",
                drawUiTarget, mainDrawAddr);
        }
    }

    void InitLogging()
    {
        auto path = logger::log_directory();
        if (!path) return;
        *path /= "Oroborous.log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
        auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg)
    {
        if (!a_msg) return;
        if (a_msg->type == SKSE::MessagingInterface::kPostLoad) {
            PatchAllXInputIATs();
        } else if (a_msg->type == SKSE::MessagingInterface::kPostPostLoad) {
            SacredSplitCam::OroborousCharCreator::Get().AcquireSkeeInterfaces();
        } else if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
            EnsureALYSLCApi();
            PatchAllXInputIATs();
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                g_tdmDirMoveGlob = dh->LookupForm<RE::TESGlobal>(0x807, "TrueDirectionalMovement.esp");
            }
            SacredSplitCam::OroborousFollowers::Get().InitializeOnDataLoaded(g_cfg.maxVanillaFollowers);
            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuInterceptSink::GetSingleton());
            }
            if (auto* idm = RE::BSInputDeviceManager::GetSingleton()) {
                idm->AddEventSink(KeySink::GetSingleton());
            }
            REL::Relocation<std::uintptr_t> doorVtbl{ RE::VTABLE_TESObjectDOOR[0] };
            DoorActivateHook::func = doorVtbl.write_vfunc(0x37, &DoorActivateHook::thunk);
            logger::info("[SplitCam] Installed TESObjectDOOR::Activate (vtable 0x37) hook for Co-op Load-Door Travel Voting");
        } else if (a_msg->type == SKSE::MessagingInterface::kPostLoadGame) {
            SacredSplitCam::OroborousFollowers::Get().OnPostLoadGame();
        } else if (a_msg->type == SKSE::MessagingInterface::kPreLoadGame ||
                   a_msg->type == SKSE::MessagingInterface::kNewGame) {
            std::scoped_lock lk(g_camMutex);
            g_cams[0].initialized = false;
            g_cams[1].initialized = false;
            g_needSeedBoth = true;
            g_resetCompositorPending.store(true, std::memory_order_relaxed);
            SacredSplitCam::SplitSlimUI::Get().CloseAll();
            SacredSplitCam::OroborousCharCreator::Get().CloseAll();
            SacredSplitCam::OroborousLobby::Get().OnGameLoadOrNewGame(
                a_msg->type == SKSE::MessagingInterface::kNewGame);
        }
    }
}

SKSEPluginInfo(
    .Version              = { 1, 0, 0, 0 },
    .Name                 = "Oroborous",
    .Author               = "OroborousCoop",
    .RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary)

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
    InitLogging();
    SKSE::Init(a_skse);
    logger::info("Oroborous 1.0.0 (Runtime {}) build " __DATE__ " " __TIME__,
        REL::Module::get().version().string());
    SKSE::AllocTrampoline(256);

    LoadOrCreateIni();
    g_userEnabled.store(g_cfg.enabledByDefault);
    g_doublePass.store(g_cfg.doublePassPerFrame);

    InstallRenderHooks();
    SacredSplitCam::SplitSlimUI::Get().RegisterSerialization();

    if (auto* msg = SKSE::GetMessagingInterface()) {
        msg->RegisterListener(OnMessage);
    }

    logger::info("[SplitCam] Initialized cleanly. Toggle live anytime with [F8] or [L3 + R3].");
    return true;
}
