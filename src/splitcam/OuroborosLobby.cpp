#include "PCH.h"

#include "splitcam/OuroborosLobby.h"
#include "splitcam/SplitSlimUI.h"
#include "api/ALYSLC_API.h"

#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace OuroborosSplitCam
{
    namespace
    {
        constexpr std::uint16_t kPadUp    = 0x0001;
        constexpr std::uint16_t kPadDown  = 0x0002;
        constexpr std::uint16_t kPadLeft  = 0x0004;
        constexpr std::uint16_t kPadRight = 0x0008;
        constexpr std::uint16_t kPadStart = 0x0010;
        constexpr std::uint16_t kPadBack  = 0x0020;
        constexpr std::uint16_t kPadLB    = 0x0100;
        constexpr std::uint16_t kPadRB    = 0x0200;
        constexpr std::uint16_t kPadA     = 0x1000;
        constexpr std::uint16_t kPadB     = 0x2000;
        constexpr std::uint16_t kPadX     = 0x4000;
        constexpr std::uint16_t kPadY     = 0x8000;

        // Skyrim weathered gold + obsidian palette matching SplitSlimUI
        constexpr ImU32 kColBg       = IM_COL32( 10,  14,  13, 240);
        constexpr ImU32 kColCard     = IM_COL32( 18,  24,  21, 242);
        constexpr ImU32 kColLane     = IM_COL32( 14,  20,  18, 224);
        constexpr ImU32 kColLaneHi   = IM_COL32( 36,  42,  32, 232);
        constexpr ImU32 kColBorder   = IM_COL32(138, 150, 132, 115);
        constexpr ImU32 kColGold     = IM_COL32(228, 200, 122, 255);
        constexpr ImU32 kColGoldDim  = IM_COL32(176, 152,  90, 210);
        constexpr ImU32 kColReady    = IM_COL32(146, 212, 152, 255);
        constexpr ImU32 kColText     = IM_COL32(222, 220, 204, 255);
        constexpr ImU32 kColMuted    = IM_COL32(166, 174, 158, 225);
        constexpr ImU32 kColDim      = IM_COL32(114, 122, 110, 185);

        constexpr std::array<ImU32, 4> kPlayerAccents = {
            IM_COL32(165, 244, 106, 255), // P1 — #A5F46A (green)
            IM_COL32(119, 216, 255, 255), // P2 — #77D8FF (blue)
            IM_COL32(218, 150, 255, 255), // P3 — #DA96FF (violet)
            IM_COL32(255, 182, 100, 255)  // P4 — #FFB664 (amber)
        };

        enum class PadFamily : int
        {
            kXbox        = 0,
            kPlayStation = 1
        };

        struct SlotState
        {
            bool          connected{ false };
            int           physicalPort{ -1 }; // XInput port 0..3 currently driving this logical P(idx+1) slot
            PadFamily     family{ PadFamily::kXbox };
            bool          familyOverridden{ false };
            int           assignedSlot{ -1 }; // -1 = Center spine; 0..g_playerCount-1 = screen slot
            float         visualX{ 960.0f };  // Smoothly animated in 1920x1080 reference coordinates
            float         visualY{ 410.0f };
            bool          ready{ false };
            std::uint16_t prevButtons{ 0 };
            bool          prevLT{ false };
            bool          prevRT{ false };
            bool          stickLatchL{ false };
            bool          stickLatchR{ false };
            bool          stickLatchU{ false };
            bool          stickLatchD{ false };
            double        lastSeenSec{ -10.0 };
        };

        struct RectF
        {
            float x{ 0.0f }, y{ 0.0f }, w{ 0.0f }, h{ 0.0f };
        };

        enum class LaunchMode : int
        {
            kNewCoopGame  = 0, // Default: fresh New Co-op Game in Alternate Start Reborn!
            kContinueCoop = 1, // Resume latest save with Split-Screen Co-op
            kArmForLoad   = 2, // Arm Co-op and pick any save from Main Menu LOAD / NEW
            kCount        = 3
        };

        std::mutex                   g_lobMtx;
        std::atomic<bool>            g_lobbyOpen{ false };
        std::atomic<bool>            g_mainMenuCached{ false };
        std::array<SlotState, 4>     g_slots{};
        int                          g_playerCount{ 2 }; // Default 2 screens/players; LT/RT switches 2..4!
        int                          g_selectedMouseSlot{ -1 };
        std::uint8_t                 g_lastHidMask{ 0xFFu };
        LaunchMode                   g_launchMode{ LaunchMode::kNewCoopGame };
        bool                         g_wantCharCreatorOnNewGame{ true };
        bool                         g_coopArmed{ false };
        bool                         g_armedSwapSides{ false };
        bool                         g_pendingAutoStart{ false };
        bool                         g_pendingAutoStartStage2{ false };
        bool                         g_pendingCharCreator{ false };
        bool                         g_isNewGamePending{ false };
        bool                         g_suppressOneStartupRaceMenu{ false };
        double                       g_gameplayEnteredAtSec{ 0.0 };
        double                       g_autoStartEarliestSec{ 0.0 };
        double                       g_autoStartDeadlineSec{ 0.0 };
        double                       g_autoStartStage2Sec{ 0.0 };
        std::uint32_t                g_autoStartP2FormID{ 0 };
        double                       g_suppressRaceMenuUntil{ 0.0 };
        double                       g_lobbyTimeSec{ 0.0 };
        bool                         g_prevMouseLeft{ false };
        std::string                  g_statusLine;
        double                       g_statusUntil{ 0.0 };

        ALYSLC_API::IVALYSLC3* GetAlyslcApiCached()
        {
            static ALYSLC_API::IVALYSLC3* s_api = nullptr;
            if (!s_api) {
                if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
                    s_api = static_cast<ALYSLC_API::IVALYSLC3*>(p);
                }
            }
            return s_api;
        }

        // 15 Split_Screen_Lobby_Assets DX11 textures (no Main Menu logo sprite)
        ComPtr<ID3D11ShaderResourceView>              g_texFrame;
        ComPtr<ID3D11ShaderResourceView>              g_texSlot;
        ComPtr<ID3D11ShaderResourceView>              g_texChoosePos;
        std::array<ComPtr<ID3D11ShaderResourceView>, 4> g_texLabel;
        std::array<ComPtr<ID3D11ShaderResourceView>, 4> g_texXbox;
        std::array<ComPtr<ID3D11ShaderResourceView>, 4> g_texPS;
        ID3D11Device*                                 g_logoDev{ nullptr };
        bool                                          g_logoTried{ false };

        double NowSec()
        {
            static const auto s_t0 = std::chrono::steady_clock::now();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_t0).count();
        }

        ImVec2 StartCenterForPlayer(int a_idx, int a_playerCount)
        {
            if (a_playerCount == 2) {
                static constexpr std::array<ImVec2, 4> k2P = {{
                    { 960.0f, 375.0f },
                    { 960.0f, 645.0f },
                    { 960.0f, 174.0f },
                    { 960.0f, 825.0f }
                }};
                return k2P[std::clamp(a_idx, 0, 3)];
            }
            // Exact layout.json start_center coords
            static constexpr std::array<ImVec2, 4> k4P = {{
                { 960.0f, 174.0f },
                { 960.0f, 381.0f },
                { 960.0f, 588.0f },
                { 960.0f, 795.0f }
            }};
            return k4P[std::clamp(a_idx, 0, 3)];
        }

        RectF ScreenSlotRect(int a_slotIdx, int a_playerCount)
        {
            if (a_playerCount <= 2) {
                // 2 players: centered Left / Right using exact 720x405 dimensions from layout.json
                return (a_slotIdx == 0)
                    ? RectF{   80.0f, 304.0f, 720.0f, 405.0f }
                    : RectF{ 1120.0f, 304.0f, 720.0f, 405.0f };
            }
            // 3 or 4 players: exact layout.json rectangles
            static constexpr std::array<RectF, 4> kSlots4 = {{
                {   80.0f,  90.0f, 720.0f, 405.0f }, // top_left
                { 1120.0f,  90.0f, 720.0f, 405.0f }, // top_right
                {   80.0f, 519.0f, 720.0f, 405.0f }, // bottom_left
                { 1120.0f, 519.0f, 720.0f, 405.0f }  // bottom_right
            }};
            return kSlots4[std::clamp(a_slotIdx, 0, 3)];
        }

        ImVec2 TargetCenterForSlot(int a_playerIdx, int a_assignedSlot, int a_playerCount)
        {
            if (a_assignedSlot < 0 || a_assignedSlot >= a_playerCount) {
                return StartCenterForPlayer(a_playerIdx, a_playerCount);
            }
            const RectF r = ScreenSlotRect(a_assignedSlot, a_playerCount);
            // Offset slightly upward inside the 720x405 box so controller + label [0, +99] sit centered inside it
            return { r.x + r.w * 0.5f, r.y + r.h * 0.41f };
        }

        int FindLogicalIndexForPortLocked(int a_port)
        {
            for (int i = 0; i < 4; ++i) {
                if (g_slots[i].connected && g_slots[i].physicalPort == a_port) return i;
            }
            return -1;
        }

        void RefreshHidFamiliesLocked()
        {
            UINT count = 0;
            if (::GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) return;
            std::vector<RAWINPUTDEVICELIST> list(count);
            if (::GetRawInputDeviceList(list.data(), &count, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1)) return;

            std::vector<PadFamily> detected;
            for (const auto& d : list) {
                if (d.dwType != RIM_TYPEHID) continue;
                RID_DEVICE_INFO rdi{};
                rdi.cbSize = sizeof(rdi);
                UINT sz = sizeof(rdi);
                if (::GetRawInputDeviceInfoA(d.hDevice, RIDI_DEVICEINFO, &rdi, &sz) == static_cast<UINT>(-1)) continue;
                if (rdi.hid.usUsagePage != 0x01) continue;
                if (rdi.hid.usUsage != 0x04 && rdi.hid.usUsage != 0x05) continue;
                detected.push_back((rdi.hid.dwVendorId == 0x054Cu) ? PadFamily::kPlayStation : PadFamily::kXbox);
            }
            if (detected.empty()) return;

            bool allPS = std::all_of(detected.begin(), detected.end(), [](PadFamily f) { return f == PadFamily::kPlayStation; });
            std::size_t ci = 0;
            for (int i = 0; i < 4; ++i) {
                if (!g_slots[i].connected || g_slots[i].familyOverridden) continue;
                g_slots[i].family = (ci < detected.size()) ? detected[ci] : (allPS ? PadFamily::kPlayStation : PadFamily::kXbox);
                ++ci;
            }
        }

        bool IsScreenSlotTakenLocked(int a_screenSlot, int a_ignorePlayerIdx)
        {
            for (int i = 0; i < 4; ++i) {
                if (i != a_ignorePlayerIdx && g_slots[i].connected && g_slots[i].assignedSlot == a_screenSlot) {
                    return true;
                }
            }
            return false;
        }

        // Computes swapSides from P1/P2 visual slot positions:
        //   Left slots: 0 (Top-Left) & 2 (Bottom-Left)
        //   Right slots: 1 (Top-Right) & 3 (Bottom-Right)
        //   Default (when unassigned): swapSides=false => P2 Left | P1 Right
        bool ComputeSwapSidesLocked()
        {
            const auto& p1 = g_slots[0];
            const auto& p2 = g_slots[1];
            if (p1.connected && p1.assignedSlot >= 0) {
                const bool p1Left = (p1.assignedSlot % 2) == 0;
                return p1Left; // true => P1 Left | P2 Right
            }
            if (p2.connected && p2.assignedSlot >= 0) {
                const bool p2Right = (p2.assignedSlot % 2) == 1;
                return p2Right; // true => P2 Right -> P1 Left
            }
            return false;
        }

        void SetPlayerCountLocked(int a_nextCount)
        {
            g_playerCount = std::clamp(a_nextCount, 2, 4);
            for (int i = 0; i < 4; ++i) {
                if (g_slots[i].assignedSlot >= g_playerCount) {
                    g_slots[i].assignedSlot = -1;
                    g_slots[i].ready = false;
                }
            }
        }

        // Native Scaleform MainMenu ("StartMenu.swf") & Ouroboros UI Theme injection state
        constexpr double                 kOuroborosSplitScreenMenuIndex = 9999.0;
        constexpr double                 kOuroborosMainScale = 720.0 / 941.0;
        std::atomic<bool>                g_nativeMenuInjected{ false };
        std::atomic<bool>                g_ouroborosThemeActive{ false };
        std::atomic<bool>                g_ouroborosTitleActive{ false };
        std::atomic<bool>                g_ouroborosMenuHome{ true };
        std::atomic<bool>                g_splitRowFocused{ false };
        std::atomic<bool>                g_splitRowHovered{ false };
        std::atomic<int>                 g_mainListSelectedIndex{ 0 };
        std::atomic<int>                 g_topNativeMainIdx{ 0 };
        std::atomic<bool>                g_scaleformSyncInFlight{ false };
        std::atomic<bool>                g_scaleformForceSync{ false };
        double                           g_lastScaleformSyncSec{ 0.0 };
        double                           g_themeAttachStartSec{ 0.0 };

        class MainListPressHandler : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                if (a_params.argCount < 1 || !a_params.args) return;
                const RE::GFxValue& ev = a_params.args[0];
                if (!ev.IsObject()) return;
                RE::GFxValue entry;
                if (!ev.GetMember("entry", &entry) || !entry.IsObject()) return;
                RE::GFxValue idxVal;
                if (!entry.GetMember("index", &idxVal) || !idxVal.IsNumber()) return;
                if (std::abs(idxVal.GetNumber() - kOuroborosSplitScreenMenuIndex) < 0.5) {
                    logger::info("[OuroborosLobby] Native MainMenu 'SPLIT SCREEN' selected!");
                    OuroborosLobby::Get().OpenLobbyFromMainMenu();
                }
            }
        };

        class TitleGamepadConnectedHandler : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params& a_params) override
            {
                bool anyConn = false;
                {
                    std::scoped_lock lk(g_lobMtx);
                    for (const auto& s : g_slots) {
                        if (s.connected) {
                            anyConn = true;
                            break;
                        }
                    }
                }
                auto* input = RE::BSInputDeviceManager::GetSingleton();
                if (a_params.retVal) {
                    a_params.retVal->SetBoolean(anyConn && input && input->IsGamepadEnabled());
                }
            }
        };

        class SplitRowRollOverHandler : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override
            {
                g_splitRowHovered.store(true, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
            }
        };

        class SplitRowRollOutHandler : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override
            {
                g_splitRowHovered.store(false, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
            }
        };

        class SplitRowReleaseHandler : public RE::GFxFunctionHandler
        {
        public:
            void Call(Params&) override
            {
                g_splitRowFocused.store(false, std::memory_order_relaxed);
                g_splitRowHovered.store(false, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
                logger::info("[OuroborosLobby] Ouroboros UI MainMenu 'Split Screen' clicked!");
                OuroborosLobby::Get().OpenLobbyFromMainMenu();
            }
        };

        void EnsureStartMenuTranslations()
        {
            static std::atomic<bool> s_done{ false };
            if (s_done.load(std::memory_order_relaxed)) return;

            auto* sm = RE::BSScaleformManager::GetSingleton();
            if (!sm) return;
            RE::BSScaleformTranslator* tr = sm->translator;
            RE::GPtr<RE::BSScaleformTranslator> stateTr;
            if (!tr && sm->loader) {
                stateTr = sm->loader->GetState<RE::BSScaleformTranslator>(RE::GFxState::StateType::kTranslator);
                tr = stateTr.get();
            }
            if (!tr) return;

            struct KV { const wchar_t* k; const wchar_t* v; };
            static constexpr std::array<KV, 12> kStartPairs = {{
                { L"$CRS_START_PLAYTIME",                       L"PLAY TIME" },
                { L"$CRS_START_DATE",                           L"DATE" },
                { L"$CRS_START_LOCATION",                       L"LOCATION" },
                { L"$CRS_START_CHARACTERS",                     L"CHARACTERS" },
                { L"$CRS_START_SAVES",                          L"SAVES" },
                { L"$CRS_START_SELECT_CHARACTER_TO_VIEW_SAVES", L"Select a character to view saves." },
                { L"$CRS_START_CONTINUE_CONFIRM",               L"Continue from this save?" },
                { L"$CRS_START_NO_SAVES",                       L"No saves found." },
                { L"$CRS_START_PREVIEW_FAILED",                 L"Save preview unavailable." },
                { L"$CRS_START_SAVE_CORRUPT",                   L"This save is corrupt." },
                { L"$CRS_START_SAVE_OBSOLETE",                  L"This save is obsolete." },
                { L"$CRS_START_QUIT_CONFIRM",                   L"Quit to desktop?" }
            }};
            for (const auto& kv : kStartPairs) {
                RE::BSFixedStringW key(kv.k);
                RE::BSFixedStringW val(kv.v);
                auto it = tr->translator.translationMap.find(key);
                if (it != tr->translator.translationMap.end()) {
                    it->second = std::move(val);
                } else {
                    tr->translator.translationMap.emplace(std::move(key), std::move(val));
                }
            }
            s_done.store(true, std::memory_order_relaxed);
            logger::info("[OuroborosLobby] Registered {} StartMenu translation keys.", kStartPairs.size());
        }

        void SetMainForegroundHidden(RE::GFxValue& a_root, RE::GFxValue& a_menuMc, bool a_hide)
        {
            static constexpr std::array<const char*, 9> kNames = {
                "MainList", "MainListHolder", "MainRowBackground_mc", "Logo_mc", "GameLogo_mc",
                "VersionText", "HVersionText", "FooterRule_mc", "FooterLowerRule_mc"
            };
            for (auto* parent : { &a_root, &a_menuMc }) {
                if (!parent->IsDisplayObject()) continue;
                for (const char* name : kNames) {
                    RE::GFxValue node, vis, saved;
                    if (!parent->GetMember(name, &node) || !node.IsDisplayObject()) continue;
                    if (a_hide) {
                        if (!node.GetMember("__OuroborosTitleVisible", &saved) || saved.IsUndefined()) {
                            if (!node.GetMember("_visible", &vis)) vis = RE::GFxValue(true);
                            node.SetMember("__OuroborosTitleVisible", vis);
                        }
                        if (node.GetMember("_visible", &vis) && vis.IsBool() && vis.GetBool()) {
                            node.SetMember("__OuroborosTitleVisible", vis);
                        }
                        node.SetMember("_visible", RE::GFxValue(false));
                    } else if (node.GetMember("__OuroborosTitleVisible", &saved) && !saved.IsUndefined()) {
                        node.SetMember("_visible", saved);
                        node.DeleteMember("__OuroborosTitleVisible");
                    }
                }
            }
        }

        // WIC straight-alpha PNG loader for the 15 Split_Screen_Lobby_Assets textures!
        IWICImagingFactory* GetWicFactory()
        {
            static IWICImagingFactory* s_wic = nullptr;
            if (s_wic) return s_wic;
            HRESULT hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&s_wic));
            if (hr == CO_E_NOTINITIALIZED) {
                ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&s_wic));
            }
            if (FAILED(hr)) s_wic = nullptr;
            return s_wic;
        }

        ComPtr<ID3D11ShaderResourceView> LoadPngSRV(ID3D11Device* a_dev, const std::filesystem::path& a_path)
        {
            ComPtr<ID3D11ShaderResourceView> out;
            if (!a_dev || !std::filesystem::exists(a_path)) return out;
            auto* wic = GetWicFactory();
            if (!wic) return out;

            ComPtr<IWICBitmapDecoder> decoder;
            if (FAILED(wic->CreateDecoderFromFilename(
                    a_path.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) || !decoder) {
                return out;
            }
            ComPtr<IWICBitmapFrameDecode> frame;
            if (FAILED(decoder->GetFrame(0, &frame)) || !frame) return out;

            ComPtr<IWICFormatConverter> conv;
            if (FAILED(wic->CreateFormatConverter(&conv)) || !conv) return out;
            if (FAILED(conv->Initialize(
                    frame.Get(), GUID_WICPixelFormat32bppRGBA,
                    WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                return out;
            }

            UINT w = 0, h = 0;
            if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0 || w > 4096 || h > 4096) return out;
            std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4u);
            if (FAILED(conv->CopyPixels(nullptr, w * 4u, static_cast<UINT>(pixels.size()), pixels.data()))) {
                return out;
            }

            D3D11_TEXTURE2D_DESC td{};
            td.Width = w;
            td.Height = h;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_IMMUTABLE;
            td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

            D3D11_SUBRESOURCE_DATA sd{};
            sd.pSysMem = pixels.data();
            sd.SysMemPitch = w * 4u;

            ComPtr<ID3D11Texture2D> tex;
            if (SUCCEEDED(a_dev->CreateTexture2D(&td, &sd, &tex)) && tex) {
                D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
                srvd.Format = td.Format;
                srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                srvd.Texture2D.MipLevels = 1;
                a_dev->CreateShaderResourceView(tex.Get(), &srvd, &out);
            }
            return out;
        }

        // Safely invokes Skyrim MainMenu launch actions from main thread
        void TriggerLaunchLocked(LaunchMode a_mode, bool a_mainMenuOpen)
        {
            g_armedSwapSides = ComputeSwapSidesLocked();
            g_coopArmed = true;
            g_pendingAutoStart = true;

            if (!a_mainMenuOpen) {
                // In-game lobby apply!
                g_lobbyOpen.store(false, std::memory_order_relaxed);
                g_statusLine = g_armedSwapSides ? "Applied layout: P1 Left | P2 Right" : "Applied layout: P2 Left | P1 Right";
                g_statusUntil = NowSec() + 3.0;
                return;
            }

            if (a_mode == LaunchMode::kContinueCoop) {
                g_isNewGamePending = false;
                g_lobbyOpen.store(false, std::memory_order_relaxed);
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([]() {
                        if (auto* slm = RE::BGSSaveLoadManager::GetSingleton()) {
                            slm->PopulateSaveList();
                            if (!slm->LoadMostRecentSaveGame()) {
                                logger::warn("[OuroborosLobby] LoadMostRecentSaveGame returned false; armed for manual Load!");
                            }
                        }
                    });
                }
            } else if (a_mode == LaunchMode::kNewCoopGame) {
                g_isNewGamePending = true;
                g_gameplayEnteredAtSec = 0.0;
                g_lobbyOpen.store(false, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([]() {
                        if (auto* ui = RE::UI::GetSingleton()) {
                            if (auto mm = ui->GetMenu(RE::MainMenu::MENU_NAME); mm && mm->uiMovie) {
                                RE::GFxMovieView* movie = mm->uiMovie.get();
                                RE::GFxValue menuMc;
                                bool invoked = false;
                                if (movie->GetVariable(&menuMc, "_root.MenuHolder.Menu_mc") && menuMc.IsObject()) {
                                    RE::GFxValue list;
                                    if (menuMc.GetMember("MainList", &list) && list.IsObject()) {
                                        list.SetMember("disableSelection", RE::GFxValue(false));
                                        list.SetMember("disableInput", RE::GFxValue(false));
                                    }
                                    RE::GFxValue fadeArg("StartNewGame");
                                    if (menuMc.Invoke("FadeOutAndCall", nullptr, &fadeArg, 1)) {
                                        invoked = true;
                                        logger::info("[OuroborosLobby] Triggered New Game via Menu_mc.FadeOutAndCall('StartNewGame')");
                                    }
                                    if (!invoked) {
                                        RE::GFxValue gd;
                                        if ((movie->GetVariable(&gd, "_global.gfx.io.GameDelegate") ||
                                             movie->GetVariable(&gd, "gfx.io.GameDelegate")) && gd.IsObject()) {
                                            RE::GFxValue emptyArr;
                                            movie->CreateArray(&emptyArr);
                                            RE::GFxValue gdArgs[2]{ RE::GFxValue("StartNewGame"), emptyArr };
                                            if (gd.Invoke("call", nullptr, gdArgs, 2)) {
                                                invoked = true;
                                                logger::info("[OuroborosLobby] Triggered New Game via GameDelegate.call('StartNewGame', [])");
                                            }
                                        }
                                    }
                                    if (!invoked && (menuMc.Invoke("UIStartNewGame") || menuMc.Invoke("StartNewGame"))) {
                                        invoked = true;
                                        logger::info("[OuroborosLobby] Triggered New Game via Menu_mc.UIStartNewGame / StartNewGame");
                                    }
                                }
                                if (!invoked) {
                                    RE::GFxValue fadeArg2("StartNewGame");
                                    if (movie->Invoke("_root.Menu_mc.FadeOutAndCall", nullptr, &fadeArg2, 1) ||
                                        movie->Invoke("_root.Menu_mc.StartNewGame", nullptr, nullptr, 0)) {
                                        invoked = true;
                                        logger::info("[OuroborosLobby] Triggered New Game via fallback _root.Menu_mc invoke");
                                    }
                                }
                                if (!invoked) {
                                    logger::warn("[OuroborosLobby] All Scaleform StartNewGame tiers failed; user can click NEW with Co-op armed.");
                                }
                            }
                        }
                    });
                }
                g_statusLine = "New Co-op Game Starting in Alternate Start Reborn!";
                g_statusUntil = NowSec() + 6.0;
            } else {
                // Arm Co-op & return to Main Menu so user can pick any save from LOAD or NEW!
                g_isNewGamePending = false;
                g_lobbyOpen.store(false, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
                g_statusLine = g_armedSwapSides
                    ? "Co-op Armed (P1 Left | P2 Right) — Pick Load or New!"
                    : "Co-op Armed (P2 Left | P1 Right) — Pick Load or New!";
                g_statusUntil = NowSec() + 8.0;
            }
        }

        // Stage 1: Wait for ALYSLC's __CanStartCoop global, resolve P2 from __CoopNPCSummonsList (0x810),
        // place P2 beside P1, and call ALYSLC::InitializeCoopPlayers!
        void TryAutoStartStage1OnMainThread()
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([]() {
                    auto* api = GetAlyslcApiCached();
                    if (!api) return;
                    if (api->IsSessionActive()) return;

                    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                    auto* p1 = RE::PlayerCharacter::GetSingleton();
                    auto* dh = RE::TESDataHandler::GetSingleton();
                    if (!vm || !p1 || !dh) return;

                    auto* modFile = dh->LookupModByName("ALYSLC.esp");
                    if (!modFile) return;

                    // Wait until ALYSLC's initialization quest sets __CanStartCoop = 1.0 (or until deadline expires)
                    auto* canStart = dh->LookupForm<RE::TESGlobal>(0x84A, "ALYSLC.esp");
                    if (canStart && canStart->value < 0.5f) {
                        std::scoped_lock lk(g_lobMtx);
                        if (NowSec() < g_autoStartDeadlineSec) {
                            g_pendingAutoStart = true;
                            g_autoStartEarliestSec = NowSec() + 0.50;
                            return;
                        }
                        logger::warn("[OuroborosLobby] __CanStartCoop still 0 at deadline; attempting summon anyway.");
                    }

                    // Collect P1..P(N) assigned XInput ports (based on player's chosen slot/order!)
                    std::vector<std::int32_t> deviceIDs;
                    int desiredPlayers = 2;
                    {
                        std::scoped_lock lk(g_lobMtx);
                        desiredPlayers = std::clamp(g_playerCount, 2, 4);
                        std::array<int, 4> orderedPorts{ -1, -1, -1, -1 };
                        for (int i = 0; i < 4; ++i) {
                            if (!g_slots[i].connected) continue;
                            const int s = g_slots[i].assignedSlot;
                            if (s >= 0 && s < 4 && orderedPorts[s] < 0) {
                                orderedPorts[s] = g_slots[i].physicalPort;
                            }
                        }
                        // Slot 1 (Right/Top-Right) is P1, Slot 0 (Left/Top-Left) is P2 when swapSides=false;
                        // reverse when swapSides=true! Append remaining connected ports cleanly.
                        auto pushPort = [&](int port) {
                            if (port < 0) return;
                            if (std::find(deviceIDs.begin(), deviceIDs.end(), port) == deviceIDs.end()) {
                                deviceIDs.push_back(port);
                            }
                        };
                        if (g_armedSwapSides) {
                            pushPort(orderedPorts[0]);
                            pushPort(orderedPorts[1]);
                        } else {
                            pushPort(orderedPorts[1]);
                            pushPort(orderedPorts[0]);
                        }
                        pushPort(orderedPorts[2]);
                        pushPort(orderedPorts[3]);
                        for (int i = 0; i < 4; ++i) {
                            if (g_slots[i].connected) pushPort(g_slots[i].physicalPort);
                        }
                    }
                    if (deviceIDs.empty()) {
                        deviceIDs = { 0, 1 };
                    } else if (deviceIDs.size() == 1) {
                        const int singlePad = deviceIDs[0];
                        deviceIDs = { 4, singlePad }; // KB+M for P1 + connected pad for P2
                    }
                    while (static_cast<int>(deviceIDs.size()) > desiredPlayers) {
                        deviceIDs.pop_back();
                    }
                    const int numCompanions = std::clamp(static_cast<int>(deviceIDs.size()) - 1, 1, 3);

                    // Collect companion actors from ALYSLC's __CoopNPCSummonsList (0x810)
                    std::vector<RE::Actor*> coopActors{ p1 };
                    if (auto* summonsList = dh->LookupForm<RE::BGSListForm>(0x810, "ALYSLC.esp")) {
                        for (auto* f : summonsList->forms) {
                            if (static_cast<int>(coopActors.size()) >= 1 + numCompanions) break;
                            if (auto* a = f ? f->As<RE::Actor>() : nullptr) {
                                if (std::find(coopActors.begin(), coopActors.end(), a) == coopActors.end()) {
                                    coopActors.push_back(a);
                                }
                            }
                        }
                    }
                    if (coopActors.size() < 2) {
                        for (auto* fl : dh->GetFormArray<RE::BGSListForm>()) {
                            if (!fl || fl->GetFile(0) != modFile || fl->forms.empty()) continue;
                            if (auto* a = fl->forms[0] ? fl->forms[0]->As<RE::Actor>() : nullptr) {
                                coopActors.push_back(a);
                                break;
                            }
                        }
                    }

                    if (coopActors.size() < 2) {
                        logger::error("[OuroborosLobby] Failed to locate ALYSLC companion actor in __CoopNPCSummonsList (0x810); use Hold Back + Start fallback.");
                        RE::SendHUDMessage::ShowHUDMessage("Ouroboros: Press Hold Back + Start to summon P2.", nullptr, true);
                        return;
                    }
                    while (deviceIDs.size() > coopActors.size()) deviceIDs.pop_back();

                    for (std::size_t ci = 1; ci < coopActors.size(); ++ci) {
                        coopActors[ci]->Enable(false);
                        coopActors[ci]->MoveTo(p1);
                    }
                    RE::Actor* p2Actor = coopActors[1];
                    const int actualCompanions = static_cast<int>(coopActors.size()) - 1;
                    const int didP1 = deviceIDs[0], didP2 = deviceIDs[1];

                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
                    auto* initArgs = RE::MakeFunctionArguments(
                        static_cast<std::int32_t>(actualCompanions),
                        std::move(deviceIDs),
                        std::move(coopActors));
                    vm->DispatchStaticCall("ALYSLC", "InitializeCoopPlayers", initArgs, cb);

                    {
                        std::scoped_lock lk(g_lobMtx);
                        g_autoStartP2FormID = p2Actor->GetFormID();
                        g_pendingAutoStartStage2 = true;
                        g_autoStartStage2Sec = NowSec() + 0.45;
                    }

                    logger::info("[OuroborosLobby] Auto-start Stage 1: InitializeCoopPlayers dispatched for P2 '{}' (0x{:08X}), P1 did={}, P2 did={}",
                        p2Actor->GetName() ? p2Actor->GetName() : "Companion", p2Actor->GetFormID(), didP1, didP2);
                });
            }
        }

        // Stage 2: Place companion cleanly beside P1, fix equip stutter anims, and start ALYSLC session + camera!
        void TryAutoStartStage2OnMainThread(std::uint32_t a_p2FormID)
        {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_p2FormID]() {
                    auto* api = GetAlyslcApiCached();
                    if (!api || api->IsSessionActive()) return;

                    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
                    auto* p2Actor = RE::TESForm::LookupByID<RE::Actor>(a_p2FormID);
                    if (!vm) return;

                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb;
                    if (p2Actor) {
                        RE::Actor* p2Arg1 = p2Actor;
                        RE::Actor* p2Arg2 = p2Actor;
                        auto* tpArgs = RE::MakeFunctionArguments(std::move(p2Arg1), true);
                        vm->DispatchStaticCall("ALYSLC", "TeleportToP1OrAway", tpArgs, cb);

                        auto* fixArgs = RE::MakeFunctionArguments(std::move(p2Arg2));
                        vm->DispatchStaticCall("ALYSLC", "FixStutterAnimsAfterEquipBug", fixArgs, cb);
                    }

                    auto* emptyArgs = RE::MakeFunctionArguments();
                    vm->DispatchStaticCall("ALYSLC", "StartCoopSession", emptyArgs, cb);

                    auto* camArgs = RE::MakeFunctionArguments(true);
                    vm->DispatchStaticCall("ALYSLC", "ToggleCoopCamera", camArgs, cb);

                    logger::info("[OuroborosLobby] Auto-start Stage 2: ALYSLC co-op session started seamlessly!");
                    RE::SendHUDMessage::ShowHUDMessage("Ouroboros Split-Screen Co-op Started!", nullptr, true);
                });
            }
        }
        // Injects native "SPLIT SCREEN" right into Skyrim's StartMenu.swf MainList (alongside CONTINUE / NEW / LOAD)
        // and keeps MainList input cleanly paused while the Ouroboros Lobby modal is open.
        // Strictly dispatched onto Skyrim's Main Thread via SKSE::GetTaskInterface()->AddTask!
        void QueueMainMenuScaleformSync(bool a_mainMenuOpen)
        {
            if (!a_mainMenuOpen) {
                g_nativeMenuInjected.store(false, std::memory_order_relaxed);
                g_ouroborosThemeActive.store(false, std::memory_order_relaxed);
                g_ouroborosTitleActive.store(false, std::memory_order_relaxed);
                g_ouroborosMenuHome.store(true, std::memory_order_relaxed);
                g_splitRowFocused.store(false, std::memory_order_relaxed);
                g_splitRowHovered.store(false, std::memory_order_relaxed);
                g_themeAttachStartSec = 0.0;
                return;
            }

            const double now = NowSec();
            const bool forced = g_scaleformForceSync.exchange(false, std::memory_order_relaxed);
            if (!forced && (now - g_lastScaleformSyncSec) < 0.05) {
                return;
            }
            if (g_scaleformSyncInFlight.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            g_lastScaleformSyncSec = now;

            auto* tasks = SKSE::GetTaskInterface();
            if (!tasks) {
                g_scaleformSyncInFlight.store(false, std::memory_order_release);
                return;
            }

            tasks->AddTask([]() {
                struct Guard { ~Guard() { g_scaleformSyncInFlight.store(false, std::memory_order_release); } } guard;

                auto* ui = RE::UI::GetSingleton();
                if (!ui || !ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) {
                    g_nativeMenuInjected.store(false, std::memory_order_relaxed);
                    return;
                }
                auto mm = ui->GetMenu(RE::MainMenu::MENU_NAME);
                if (!mm || !mm->uiMovie) return;
                RE::GFxMovieView* movie = mm->uiMovie.get();

                EnsureStartMenuTranslations();

                RE::GFxValue root;
                if (!movie->GetVariable(&root, "_root") || !root.IsDisplayObject()) {
                    return;
                }

                RE::GFxValue menuMc;
                if (!movie->GetVariable(&menuMc, "_root.MenuHolder.Menu_mc") || !menuMc.IsObject()) {
                    if (!movie->GetVariable(&menuMc, "_root.Menu_mc") || !menuMc.IsObject()) {
                        menuMc = root;
                    }
                }

                // Attach Ouroboros UI Main Menu theme SWF ONLY to MainMenu
                static const bool s_hasOuroborosTheme = std::filesystem::exists("Data\\Interface\\Ouroboros\\ouroboros_theme.swf");
                if (s_hasOuroborosTheme) {
                    RE::GFxValue padFn;
                    if (!root.GetMember("__OuroborosTitleGamepadConnected", &padFn) || padFn.IsUndefined()) {
                        auto* h = new TitleGamepadConnectedHandler();
                        movie->CreateFunction(&padFn, h);
                        h->Release();
                        root.SetMember("__OuroborosTitleGamepadConnected", padFn);
                    }
                    root.SetMember("__OuroborosMenuKind", RE::GFxValue("startmenu"));
                    root.SetMember("__OuroborosFogDurationMs", RE::GFxValue(450.0));
                    root.SetMember("__OuroborosSurfaceAlpha", RE::GFxValue(100.0));
                    root.SetMember("__OuroborosFogWhite", RE::GFxValue(false));
                    root.SetMember("__OuroborosContactDepth50", RE::GFxValue(1.0));

                    RE::GFxValue driverClip;
                    if (!root.GetMember("__OuroborosThemeDriver", &driverClip) || !driverClip.IsDisplayObject()) {
                        RE::GFxValue pending;
                        const bool isPending = root.GetMember("__OuroborosThemeLoading", &pending) && pending.IsBool() && pending.GetBool();
                        if (!isPending) {
                            int depth = 32000;
                            for (; depth < 32016; ++depth) {
                                RE::GFxValue occupied, arg(static_cast<double>(depth));
                                if (!root.Invoke("getInstanceAtDepth", &occupied, &arg, 1) || !occupied.IsDisplayObject()) {
                                    break;
                                }
                            }
                            if (depth < 32016 && root.CreateEmptyMovieClip(&driverClip, "__OuroborosThemeDriver", depth)) {
                                driverClip.SetMember("hitTestDisable", RE::GFxValue(true));
                                driverClip.SetMember("tabEnabled", RE::GFxValue(false));
                                driverClip.SetMember("focusEnabled", RE::GFxValue(false));
                                root.SetMember("__OuroborosThemeLoading", RE::GFxValue(true));
                                g_themeAttachStartSec = NowSec();
                                SetMainForegroundHidden(root, menuMc, true);
                                RE::GFxValue src("Ouroboros/ouroboros_theme.swf");
                                if (!driverClip.Invoke("loadMovie", nullptr, &src, 1)) {
                                    root.SetMember("__OuroborosThemeLoading", RE::GFxValue(false));
                                    root.DeleteMember("__OuroborosThemeDriver");
                                    SetMainForegroundHidden(root, menuMc, false);
                                    logger::warn("[OuroborosLobby] Failed to load Ouroboros/ouroboros_theme.swf on MainMenu.");
                                } else {
                                    logger::info("[OuroborosLobby] Requested Ouroboros UI MainMenu skin (startmenu).");
                                }
                            }
                        }
                    }
                }

                RE::GFxValue mainList;
                if (!menuMc.GetMember("MainList", &mainList) || !mainList.IsObject()) {
                    if (!menuMc.GetMember("MainListHolder", &mainList) || !mainList.IsObject() ||
                        !mainList.GetMember("List_mc", &mainList) || !mainList.IsObject()) {
                        return;
                    }
                }

                const bool lobbyOpen = g_lobbyOpen.load(std::memory_order_relaxed);
                mainList.SetMember("disableSelection", RE::GFxValue(lobbyOpen));
                mainList.SetMember("disableInput", RE::GFxValue(lobbyOpen));
                mainList.SetMember("bDisableSelection", RE::GFxValue(lobbyOpen));
                mainList.SetMember("bDisableInput", RE::GFxValue(lobbyOpen));

                // Sync MainList state & Ouroboros UI theme readiness
                RE::GFxValue titleActiveVal, themeReadyVal, stateVal, prefsClip, selIdxVal;
                const bool titleActive = root.GetMember("__OuroborosTitleActive", &titleActiveVal) && titleActiveVal.IsBool() && titleActiveVal.GetBool();
                const bool themeReady  = root.GetMember("__OuroborosThemeReady", &themeReadyVal) && themeReadyVal.IsNumber() && themeReadyVal.GetNumber() >= 44.0;
                g_ouroborosTitleActive.store(titleActive, std::memory_order_relaxed);
                g_ouroborosThemeActive.store(themeReady, std::memory_order_relaxed);

                if (s_hasOuroborosTheme && !themeReady && g_themeAttachStartSec > 0.0 && (NowSec() - g_themeAttachStartSec) > 3.0) {
                    SetMainForegroundHidden(root, menuMc, false);
                }

                bool isHome = !stateVal.IsString();
                if (menuMc.GetMember("currentState", &stateVal) && stateVal.IsString()) {
                    isHome = (std::string_view(stateVal.GetString()) == "Main");
                }
                if (root.GetMember("__OuroborosPortalSettings49", &prefsClip) && prefsClip.IsDisplayObject()) {
                    RE::GFxValue pv;
                    if (prefsClip.GetMember("_visible", &pv) && pv.IsBool() && pv.GetBool()) {
                        isHome = false;
                    }
                }
                g_ouroborosMenuHome.store(isHome, std::memory_order_relaxed);

                if (mainList.GetMember("selectedIndex", &selIdxVal) && selIdxVal.IsNumber()) {
                    g_mainListSelectedIndex.store(static_cast<int>(selIdxVal.GetNumber()), std::memory_order_relaxed);
                }

                RE::GFxValue entryList;
                if (!mainList.GetMember("entryList", &entryList) || !entryList.IsArray()) {
                    return;
                }
                const std::uint32_t count = entryList.GetArraySize();
                if (count < 2) {
                    return;
                }

                int topNative = 0;
                {
                    RE::GFxValue e0, disVal;
                    if (entryList.GetElement(0, &e0) && e0.IsObject() &&
                        e0.GetMember("disabled", &disVal) && disVal.IsBool() && disVal.GetBool()) {
                        topNative = 1;
                    }
                }
                g_topNativeMainIdx.store(topNative, std::memory_order_relaxed);

                bool armed = false;
                {
                    std::scoped_lock lk(g_lobMtx);
                    armed = g_coopArmed;
                }

                // Always keep vanilla Skyrim logo hidden on MainMenu
                for (const char* logoName : { "Logo_mc", "GameLogo_mc" }) {
                    RE::GFxValue lc;
                    if (menuMc.GetMember(logoName, &lc) && lc.IsDisplayObject()) lc.SetMember("_visible", RE::GFxValue(false));
                    if (root.GetMember(logoName, &lc) && lc.IsDisplayObject()) root.SetMember(logoName, lc), lc.SetMember("_visible", RE::GFxValue(false));
                }

                if (themeReady) {
                    const char* rowLabel = armed ? "Split Screen [Armed]" : "Split Screen";
                    RE::GFxValue splitRow;
                    if (!root.GetMember("__OuroborosSplitScreenRow", &splitRow) || !splitRow.IsDisplayObject()) {
                        RE::GFxValue driver, ctrl, engr, mainObj;
                        if (root.GetMember("__OuroborosThemeDriver", &driver) && driver.IsDisplayObject() &&
                            driver.GetMember("__crController", &ctrl) && ctrl.IsObject() &&
                            ctrl.GetMember("engraved", &engr) && engr.IsObject() &&
                            engr.GetMember("main", &mainObj) && mainObj.IsObject()) {
                            RE::GFxValue mkArgs[4]{
                                RE::GFxValue(60.0 * kOuroborosMainScale),
                                RE::GFxValue(355.0 * kOuroborosMainScale),
                                RE::GFxValue(rowLabel),
                                RE::GFxValue("__OuroborosSplitScreenRow")
                            };
                            mainObj.Invoke("makeRow", &splitRow, mkArgs, 4);
                        }
                        if (splitRow.IsDisplayObject()) {
                            splitRow.SetMember("__OuroborosPersistentNav", RE::GFxValue(true));

                            RE::GFxValue fnOver, fnOut, fnRel;
                            auto* hOver = new SplitRowRollOverHandler();
                            movie->CreateFunction(&fnOver, hOver);
                            hOver->Release();
                            splitRow.SetMember("onRollOver", fnOver);

                            auto* hOut = new SplitRowRollOutHandler();
                            movie->CreateFunction(&fnOut, hOut);
                            hOut->Release();
                            splitRow.SetMember("onRollOut", fnOut);

                            auto* hRel = new SplitRowReleaseHandler();
                            movie->CreateFunction(&fnRel, hRel);
                            hRel->Release();
                            splitRow.SetMember("onRelease", fnRel);

                            logger::info("[OuroborosLobby] Added Ouroboros UI plaque entry 'Split Screen' above Continue.");
                        }
                    }

                    if (splitRow.IsDisplayObject()) {
                        const bool showRow = !titleActive && isHome && !lobbyOpen;
                        splitRow.SetMember("_visible", RE::GFxValue(showRow));
                        splitRow.SetMember("enabled", RE::GFxValue(showRow));

                        RE::GFxValue lbl;
                        if (splitRow.GetMember("Label", &lbl) && lbl.IsDisplayObject()) {
                            RE::GFxValue curTxt;
                            if (!lbl.GetMember("text", &curTxt) || !curTxt.IsString() ||
                                std::string_view(curTxt.GetString()) != rowLabel) {
                                lbl.SetMember("text", RE::GFxValue(rowLabel));
                            }
                            const bool lit = showRow && (g_splitRowFocused.load(std::memory_order_relaxed) ||
                                                         g_splitRowHovered.load(std::memory_order_relaxed));
                            lbl.SetMember("textColor", RE::GFxValue(lit ? static_cast<double>(0xF3E9D4) : static_cast<double>(0xE0E0E0)));

                            RE::GFxValue gem;
                            if (splitRow.GetMember("Gem", &gem) && gem.IsDisplayObject()) {
                                gem.SetMember("_alpha", RE::GFxValue(lit ? 100.0 : 0.0));
                                gem.SetMember("_xscale", RE::GFxValue(100.0));
                                gem.SetMember("_yscale", RE::GFxValue(100.0));
                                gem.SetMember("_x", RE::GFxValue(0.0));
                                gem.SetMember("_y", RE::GFxValue(0.0));
                            }
                        }

                        // Dim native Continue/NewGame highlight while controller is focused on Split Screen
                        if (g_splitRowFocused.load(std::memory_order_relaxed) && showRow) {
                            for (int ri = 0; ri < 4; ++ri) {
                                char rName[32];
                                std::snprintf(rName, sizeof(rName), "__OuroborosPortalRow%d", ri);
                                RE::GFxValue portalRow, gem, rLbl;
                                if (root.GetMember(rName, &portalRow) && portalRow.IsDisplayObject()) {
                                    if (portalRow.GetMember("Gem", &gem) && gem.IsDisplayObject()) {
                                        gem.SetMember("_alpha", RE::GFxValue(0.0));
                                    }
                                    if (portalRow.GetMember("Label", &rLbl) && rLbl.IsDisplayObject()) {
                                        rLbl.SetMember("textColor", RE::GFxValue(static_cast<double>(0xE0E0E0)));
                                    }
                                }
                            }
                        }
                        g_nativeMenuInjected.store(true, std::memory_order_relaxed);
                    }
                    return;
                }

                if (s_hasOuroborosTheme) {
                    // Wait cleanly until OuroborosTheme finishes loading before fallback injection
                    return;
                }

                // Fallback for non-Ouroboros vanilla MainMenu if ouroboros_theme.swf is absent
                const char* desiredLabel = armed ? "SPLIT SCREEN [ARMED]" : "SPLIT SCREEN";
                std::int32_t foundIdx = -1;
                for (std::uint32_t i = 0; i < count; ++i) {
                    RE::GFxValue item;
                    if (!entryList.GetElement(i, &item) || !item.IsObject()) continue;
                    RE::GFxValue idxVal;
                    if (item.GetMember("index", &idxVal) && idxVal.IsNumber() &&
                        std::abs(idxVal.GetNumber() - kOuroborosSplitScreenMenuIndex) < 0.5) {
                        foundIdx = static_cast<std::int32_t>(i);
                        RE::GFxValue txtVal;
                        if (!item.GetMember("text", &txtVal) || !txtVal.IsString() ||
                            std::string_view(txtVal.GetString()) != desiredLabel) {
                            item.SetMember("text", RE::GFxValue(desiredLabel));
                            mainList.Invoke("InvalidateData");
                        }
                        break;
                    }
                }

                RE::GFxValue existingListener;
                if (!menuMc.GetMember("_ouroborosListener", &existingListener) || !existingListener.IsObject()) {
                    auto* pressHandler = new MainListPressHandler();
                    RE::GFxValue listenerObj;
                    movie->CreateObject(&listenerObj);
                    RE::GFxValue fnVal;
                    movie->CreateFunction(&fnVal, pressHandler);
                    pressHandler->Release();
                    listenerObj.SetMember("onOuroborosPress", fnVal);
                    menuMc.SetMember("_ouroborosListener", listenerObj);

                    RE::GFxValue evArgs[3]{
                        RE::GFxValue("itemPress"),
                        listenerObj,
                        RE::GFxValue("onOuroborosPress")
                    };
                    mainList.Invoke("addEventListener", nullptr, evArgs, 3);
                }

                if (foundIdx < 0) {
                    std::uint32_t insertIdx = 0;
                    RE::GFxValue firstItem;
                    if (entryList.GetElement(0, &firstItem) && firstItem.IsObject()) {
                        RE::GFxValue firstTxt;
                        if (firstItem.GetMember("text", &firstTxt) && firstTxt.IsString()) {
                            std::string s = firstTxt.GetString();
                            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                            if (s.find("CONTINUE") != std::string::npos) {
                                insertIdx = 1;
                            }
                        }
                    }

                    RE::GFxValue prevSel;
                    const bool hadSel = mainList.GetMember("selectedIndex", &prevSel) && prevSel.IsNumber();

                    RE::GFxValue splitEntry;
                    movie->CreateObject(&splitEntry);
                    splitEntry.SetMember("text", RE::GFxValue(desiredLabel));
                    splitEntry.SetMember("index", RE::GFxValue(kOuroborosSplitScreenMenuIndex));
                    splitEntry.SetMember("disabled", RE::GFxValue(false));
                    splitEntry.SetMember("showIcon", RE::GFxValue(false));

                    RE::GFxValue spliceArgs[3]{
                        RE::GFxValue(static_cast<double>(insertIdx)),
                        RE::GFxValue(0.0),
                        splitEntry
                    };
                    entryList.Invoke("splice", nullptr, spliceArgs, 3);
                    mainList.Invoke("InvalidateData");

                    if (hadSel) {
                        mainList.SetMember("selectedIndex", prevSel);
                    }
                    logger::info("[OuroborosLobby] Injected native '{}' option into MainMenu MainList at index {} (total entries={})",
                        desiredLabel, insertIdx, entryList.GetArraySize());
                }

                g_nativeMenuInjected.store(true, std::memory_order_relaxed);
            });
        }
    }

    OuroborosLobby& OuroborosLobby::Get()
    {
        static OuroborosLobby inst;
        return inst;
    }

    void OuroborosLobby::ToggleLobby()
    {
        std::scoped_lock lk(g_lobMtx);
        const bool next = !g_lobbyOpen.load(std::memory_order_relaxed);
        g_lobbyOpen.store(next, std::memory_order_relaxed);
        g_scaleformForceSync.store(true, std::memory_order_relaxed);
        if (next) {
            for (auto& s : g_slots) s.ready = false;
            RefreshHidFamiliesLocked();
        }
    }

    void OuroborosLobby::OpenLobbyFromMainMenu()
    {
        std::scoped_lock lk(g_lobMtx);
        g_lobbyOpen.store(true, std::memory_order_relaxed);
        g_scaleformForceSync.store(true, std::memory_order_relaxed);
        for (auto& s : g_slots) s.ready = false;
        RefreshHidFamiliesLocked();
    }

    void OuroborosLobby::CloseLobby()
    {
        g_lobbyOpen.store(false, std::memory_order_relaxed);
        g_scaleformForceSync.store(true, std::memory_order_relaxed);
    }

    bool OuroborosLobby::IsLobbyOpen() const
    {
        return g_lobbyOpen.load(std::memory_order_relaxed);
    }

    bool OuroborosLobby::IsMainMenuOpen() const
    {
        return g_mainMenuCached.load(std::memory_order_relaxed);
    }

    void OuroborosLobby::OnGameLoadOrNewGame(bool a_isNewGame)
    {
        std::scoped_lock lk(g_lobMtx);
        g_lobbyOpen.store(false, std::memory_order_relaxed);
        g_pendingAutoStartStage2 = false;
        g_autoStartP2FormID = 0;
        g_gameplayEnteredAtSec = 0.0;
        if (a_isNewGame) {
            g_isNewGamePending = true;
        }
        if (g_coopArmed) {
            g_pendingAutoStart = true;
            const double now = NowSec();
            g_autoStartEarliestSec = now + (a_isNewGame ? 2.0 : 1.2);
            g_autoStartDeadlineSec = now + 35.0;
            if ((a_isNewGame || g_isNewGamePending) && g_wantCharCreatorOnNewGame) {
                g_pendingCharCreator = true;
                g_suppressOneStartupRaceMenu = true;
                g_suppressRaceMenuUntil = now + 30.0;
            } else {
                g_suppressOneStartupRaceMenu = false;
                g_suppressRaceMenuUntil = 0.0;
            }
        }
    }

    void OuroborosLobby::TickAutoStartCoop(bool& a_ioSwapSides)
    {
        bool runStage1 = false;
        std::uint32_t runStage2P2 = 0;
        {
            std::scoped_lock lk(g_lobMtx);
            if (g_coopArmed) {
                a_ioSwapSides = g_armedSwapSides;
            }
            const double now = NowSec();
            if (g_pendingAutoStart) {
                auto* ui = RE::UI::GetSingleton();
                const bool menusCleared = ui &&
                    !ui->IsMenuOpen(RE::MainMenu::MENU_NAME) &&
                    !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
                if (menusCleared && g_gameplayEnteredAtSec <= 0.0) {
                    g_gameplayEnteredAtSec = now;
                    // Give ARTHLALChargenQuest clean time after loading closes to run Fragment_12 -> SetStage(10)
                    g_autoStartEarliestSec = (std::max)(g_autoStartEarliestSec,
                        now + (g_isNewGamePending ? 1.8 : 1.0));
                }
                if (now >= g_autoStartEarliestSec) {
                    const bool suppressRace = (g_suppressOneStartupRaceMenu && now < g_suppressRaceMenuUntil);
                    const bool inGameplay = menusCleared &&
                        (suppressRace || !ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) &&
                        !ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
                    if (inGameplay) {
                        g_pendingAutoStart = false;
                        runStage1 = true;
                    }
                }
            }
            if (g_pendingAutoStartStage2 && now >= g_autoStartStage2Sec) {
                g_pendingAutoStartStage2 = false;
                runStage2P2 = g_autoStartP2FormID;
            }
        }
        if (runStage1) {
            TryAutoStartStage1OnMainThread();
        }
        if (runStage2P2 != 0) {
            TryAutoStartStage2OnMainThread(runStage2P2);
        }
    }

    bool OuroborosLobby::ConsumePendingCharCreator()
    {
        std::scoped_lock lk(g_lobMtx);
        if (!g_pendingCharCreator) return false;
        g_pendingCharCreator = false;
        g_isNewGamePending = false;
        return true;
    }

    bool OuroborosLobby::ConsumeStartupRaceMenuSuppression()
    {
        std::scoped_lock lk(g_lobMtx);
        if (g_suppressOneStartupRaceMenu && NowSec() < g_suppressRaceMenuUntil) {
            g_suppressOneStartupRaceMenu = false;
            g_suppressRaceMenuUntil = 0.0;
            return true;
        }
        g_suppressOneStartupRaceMenu = false;
        return false;
    }

    void OuroborosLobby::AllowVanillaRaceMenuOnce()
    {
        std::scoped_lock lk(g_lobMtx);
        g_suppressOneStartupRaceMenu = false;
        g_suppressRaceMenuUntil = 0.0;
    }

    int OuroborosLobby::GetControllerSide(int a_userIndex) const
    {
        if (a_userIndex < 0 || a_userIndex >= 4) return 0;
        std::scoped_lock lk(g_lobMtx);
        const int idx = FindLogicalIndexForPortLocked(a_userIndex);
        if (idx < 0) return 0;
        const int s = g_slots[idx].assignedSlot;
        if (s < 0) return 0;
        return ((s % 2) == 0) ? -1 : +1;
    }

    int OuroborosLobby::GetPlayerCountSetting() const
    {
        std::scoped_lock lk(g_lobMtx);
        return g_playerCount;
    }

    void OuroborosLobby::SetPortConnected(int a_xinputPort, bool a_connected)
    {
        if (a_xinputPort < 0 || a_xinputPort >= 4) return;
        std::scoped_lock lk(g_lobMtx);
        const int existing = FindLogicalIndexForPortLocked(a_xinputPort);
        if (a_connected) {
            if (existing >= 0) {
                g_slots[existing].lastSeenSec = NowSec();
                return;
            }
            // Assign dynamically to the lowest free logical player slot:
            // 1st connected -> P1 (index 0), 2nd -> P2 (index 1), etc.
            for (int i = 0; i < 4; ++i) {
                if (!g_slots[i].connected) {
                    auto& s = g_slots[i];
                    const ImVec2 sc = StartCenterForPlayer(i, g_playerCount);
                    s.connected      = true;
                    s.physicalPort   = a_xinputPort;
                    s.familyOverridden = false;
                    s.assignedSlot   = -1;
                    s.visualX        = sc.x;
                    s.visualY        = sc.y;
                    s.ready          = false;
                    s.prevButtons    = 0;
                    s.prevLT         = false;
                    s.prevRT         = false;
                    s.stickLatchL    = s.stickLatchR = s.stickLatchU = s.stickLatchD = false;
                    s.lastSeenSec    = NowSec();
                    RefreshHidFamiliesLocked();
                    logger::info("[OuroborosLobby] Controller connected on XInput port {} -> assigned P{}", a_xinputPort, i + 1);
                    break;
                }
            }
        } else if (existing >= 0) {
            auto& s = g_slots[existing];
            s.connected    = false;
            s.physicalPort = -1;
            s.assignedSlot = -1;
            s.ready        = false;
            s.prevButtons  = 0;
            logger::info("[OuroborosLobby] Controller disconnected from XInput port {} (freed P{})", a_xinputPort, existing + 1);
        }
    }

    bool OuroborosLobby::ProcessRawPad(int a_userIndex, PadSnapshot& a_ioPad, bool a_mainMenuOpen, bool /*a_splitActive*/)
    {
        if (a_userIndex < 0 || a_userIndex >= 4) return false;
        SetPortConnected(a_userIndex, true);

        std::scoped_lock lk(g_lobMtx);
        const int idx = FindLogicalIndexForPortLocked(a_userIndex);
        if (idx < 0) return false;
        auto& sl = g_slots[idx];
        const double now = NowSec();
        sl.lastSeenSec = now;

        const std::uint16_t cur  = a_ioPad.buttons;
        const std::uint16_t edge = static_cast<std::uint16_t>(cur & ~sl.prevButtons);
        sl.prevButtons = cur;

        const bool ltNow  = a_ioPad.leftTrigger > 120;
        const bool rtNow  = a_ioPad.rightTrigger > 120;
        const bool ltEdge = ltNow && !sl.prevLT;
        const bool rtEdge = rtNow && !sl.prevRT;
        sl.prevLT = ltNow;
        sl.prevRT = rtNow;

        const bool open = g_lobbyOpen.load(std::memory_order_relaxed);
        const float lx = static_cast<float>(a_ioPad.thumbLX) / 32767.0f;
        const float ly = static_cast<float>(a_ioPad.thumbLY) / 32767.0f;
        const bool stL = (lx < -0.55f), stR = (lx > 0.55f), stU = (ly > 0.55f), stD = (ly < -0.55f);

        if (!open) {
            const bool titleActive = g_ouroborosTitleActive.load(std::memory_order_relaxed);
            const bool upEdge   = ((edge & kPadUp) != 0)   || (stU && !sl.stickLatchU);
            const bool downEdge = ((edge & kPadDown) != 0) || (stD && !sl.stickLatchD);
            sl.stickLatchU = stU;
            sl.stickLatchD = stD;

            // Navigate controller focus onto & off Ouroboros UI's top 'Split Screen' plaque row
            if (!titleActive && a_mainMenuOpen &&
                g_ouroborosThemeActive.load(std::memory_order_relaxed) &&
                g_ouroborosMenuHome.load(std::memory_order_relaxed)) {
                if (!g_splitRowFocused.load(std::memory_order_relaxed)) {
                    if (upEdge && g_mainListSelectedIndex.load(std::memory_order_relaxed) <= g_topNativeMainIdx.load(std::memory_order_relaxed)) {
                        g_splitRowFocused.store(true, std::memory_order_relaxed);
                        g_scaleformForceSync.store(true, std::memory_order_relaxed);
                        a_ioPad.buttons = 0;
                        a_ioPad.thumbLY = 0;
                        return true;
                    }
                } else {
                    if (edge & kPadA) {
                        g_splitRowFocused.store(false, std::memory_order_relaxed);
                        g_lobbyOpen.store(true, std::memory_order_relaxed);
                        g_scaleformForceSync.store(true, std::memory_order_relaxed);
                        for (auto& s : g_slots) s.ready = false;
                        RefreshHidFamiliesLocked();
                        a_ioPad.buttons = 0;
                        return true;
                    }
                    if (downEdge || (edge & kPadB)) {
                        g_splitRowFocused.store(false, std::memory_order_relaxed);
                        g_scaleformForceSync.store(true, std::memory_order_relaxed);
                        a_ioPad.buttons = 0;
                        a_ioPad.thumbLY = 0;
                        return true;
                    }
                    if (upEdge) {
                        a_ioPad.buttons = 0;
                        a_ioPad.thumbLY = 0;
                        return true;
                    }
                }
            }

            // On MainMenu, pressing [Y] on any controller immediately opens "CO-OP (SPLIT SCREEN)" Lobby!
            if (a_mainMenuOpen && !titleActive && (edge & kPadY)) {
                g_splitRowFocused.store(false, std::memory_order_relaxed);
                g_lobbyOpen.store(true, std::memory_order_relaxed);
                g_scaleformForceSync.store(true, std::memory_order_relaxed);
                for (auto& s : g_slots) s.ready = false;
                RefreshHidFamiliesLocked();
                a_ioPad.buttons = 0;
                return true;
            }
            return false;
        }

        // LT / RT switches 2..4 Players/Screens (Default = 2)
        if (ltEdge) {
            SetPlayerCountLocked(g_playerCount - 1);
        } else if (rtEdge) {
            SetPlayerCountLocked(g_playerCount + 1);
        }

        // [Back / Share]: toggle controller sprite style Xbox <-> PlayStation DualSense!
        if (edge & kPadBack) {
            sl.family = (sl.family == PadFamily::kXbox) ? PadFamily::kPlayStation : PadFamily::kXbox;
            sl.familyOverridden = true;
        }

        // Left Stick + D-Pad smoothly move controller & label between Center and visible screen slots
        const bool moveL = ((edge & kPadLeft)  != 0) || (stL && !sl.stickLatchL);
        const bool moveR = ((edge & kPadRight) != 0) || (stR && !sl.stickLatchR);
        const bool moveU = (stU && !sl.stickLatchU) || (!a_mainMenuOpen && (edge & kPadUp)   != 0);
        const bool moveD = (stD && !sl.stickLatchD) || (!a_mainMenuOpen && (edge & kPadDown) != 0);
        sl.stickLatchL = stL; sl.stickLatchR = stR; sl.stickLatchU = stU; sl.stickLatchD = stD;

        auto tryClaimSlot = [&](int targetSlot) {
            if (targetSlot < 0 || targetSlot >= g_playerCount) return false;
            if (IsScreenSlotTakenLocked(targetSlot, idx)) return false;
            sl.assignedSlot = targetSlot;
            sl.ready = false;
            return true;
        };

        if (moveL) {
            if (sl.assignedSlot < 0) {
                if (!tryClaimSlot(0)) tryClaimSlot(2);
            } else if ((sl.assignedSlot % 2) == 1) {
                sl.assignedSlot = -1;
                sl.ready = false;
            }
        } else if (moveR) {
            if (sl.assignedSlot < 0) {
                if (!tryClaimSlot(1)) tryClaimSlot(3);
            } else if ((sl.assignedSlot % 2) == 0) {
                sl.assignedSlot = -1;
                sl.ready = false;
            }
        }
        if (moveU && g_playerCount >= 3) {
            if (sl.assignedSlot == 2) tryClaimSlot(0);
            else if (sl.assignedSlot == 3) tryClaimSlot(1);
            else if (sl.assignedSlot < 0) {
                if (!tryClaimSlot(0)) tryClaimSlot(1);
            }
        } else if (moveD && g_playerCount >= 3) {
            if (sl.assignedSlot == 0) tryClaimSlot(2);
            else if (sl.assignedSlot == 1) tryClaimSlot(3);
            else if (sl.assignedSlot < 0) {
                if (!tryClaimSlot(2)) tryClaimSlot(3);
            }
        }

        // LB / RB (or D-Pad Up / Down on Main Menu) cycles Launch Mode cleanly
        if (a_mainMenuOpen) {
            if (edge & (kPadLB | kPadUp)) {
                g_launchMode = static_cast<LaunchMode>((static_cast<int>(g_launchMode) + static_cast<int>(LaunchMode::kCount) - 1) % static_cast<int>(LaunchMode::kCount));
            } else if (edge & (kPadRB | kPadDown)) {
                g_launchMode = static_cast<LaunchMode>((static_cast<int>(g_launchMode) + 1) % static_cast<int>(LaunchMode::kCount));
            }
        }

        // [X]: on Main Menu toggle New-Game Split Char Creator; in-game open Split Char Creator immediately!
        if (edge & kPadX) {
            if (a_mainMenuOpen) {
                g_wantCharCreatorOnNewGame = !g_wantCharCreatorOnNewGame;
            } else {
                g_pendingCharCreator = true;
                g_lobbyOpen.store(false, std::memory_order_relaxed);
            }
        }

        // [A]: Ready up (or launch if already ready / all assigned pads ready!)
        if (edge & kPadA) {
            if (!sl.ready) {
                sl.ready = true;
                int assigned = 0, readyCnt = 0;
                for (const auto& s : g_slots) {
                    if (s.connected && s.assignedSlot >= 0) {
                        ++assigned;
                        if (s.ready) ++readyCnt;
                    }
                }
                if (assigned > 0 && readyCnt == assigned) {
                    TriggerLaunchLocked(g_launchMode, a_mainMenuOpen);
                }
            } else {
                TriggerLaunchLocked(g_launchMode, a_mainMenuOpen);
            }
        } else if (edge & kPadStart) {
            TriggerLaunchLocked(g_launchMode, a_mainMenuOpen);
        } else if (edge & kPadB) {
            g_lobbyOpen.store(false, std::memory_order_relaxed);
        }

        // Eat all pad inputs while Ouroboros Lobby is open so MainMenu / gameplay doesn't react underneath!
        a_ioPad.buttons = 0;
        a_ioPad.leftTrigger = 0;
        a_ioPad.rightTrigger = 0;
        a_ioPad.thumbLX = 0;
        a_ioPad.thumbLY = 0;
        a_ioPad.thumbRX = 0;
        a_ioPad.thumbRY = 0;
        return true;
    }

    void OuroborosLobby::EnsureLogoTexture(ID3D11Device* a_dev)
    {
        if (!a_dev) return;
        if (g_logoTried && g_logoDev == a_dev) return;
        g_logoDev = a_dev;
        g_logoTried = true;

        // Load the 15 Split_Screen_Lobby_Assets PNG sprites via WIC -> DX11 SRVs
        const std::filesystem::path base = "Data\\SKSE\\Plugins\\OuroborosLobby";
        g_texFrame     = LoadPngSRV(a_dev, base / "ui" / "screen-frame.png");
        g_texSlot      = LoadPngSRV(a_dev, base / "ui" / "empty-slot.png");
        g_texChoosePos = LoadPngSRV(a_dev, base / "ui" / "choose-position.png");
        for (int i = 0; i < 4; ++i) {
            char fn[16];
            std::snprintf(fn, sizeof(fn), "p%d.png", i + 1);
            g_texLabel[i] = LoadPngSRV(a_dev, base / "ui" / "labels" / fn);
            g_texXbox[i]  = LoadPngSRV(a_dev, base / "controllers" / "xbox" / fn);
            g_texPS[i]    = LoadPngSRV(a_dev, base / "controllers" / "playstation" / fn);
        }
        logger::info("[OuroborosLobby] Loaded PNG lobby textures: frame={} slot={} choose={} p1_xbox={} p1_ps={} p1_lbl={}",
            g_texFrame != nullptr, g_texSlot != nullptr, g_texChoosePos != nullptr,
            g_texXbox[0] != nullptr, g_texPS[0] != nullptr, g_texLabel[0] != nullptr);
    }

    void OuroborosLobby::ReleaseResources()
    {
        g_texFrame.Reset();
        g_texSlot.Reset();
        g_texChoosePos.Reset();
        for (int i = 0; i < 4; ++i) {
            g_texLabel[i].Reset();
            g_texXbox[i].Reset();
            g_texPS[i].Reset();
        }
        g_logoDev = nullptr;
        g_logoTried = false;
    }

    void OuroborosLobby::RenderOverlay(
        ImDrawList* a_dl,
        float       a_screenW,
        float       a_screenH,
        float       a_dt,
        bool        a_mainMenuOpen,
        bool        a_splitActive,
        bool&       a_ioSwapSides)
    {
        g_mainMenuCached.store(a_mainMenuOpen, std::memory_order_relaxed);
        g_lobbyTimeSec += a_dt;

        // Keep native Scaleform MainMenu ("SPLIT SCREEN" inside CONTINUE/NEW/LOAD) synced on Main Thread
        QueueMainMenuScaleformSync(a_mainMenuOpen);

        std::scoped_lock lk(g_lobMtx);

        const double now = NowSec();
        int connCount = 0;
        for (int i = 0; i < 4; ++i) {
            auto& s = g_slots[i];
            if (s.connected && (now - s.lastSeenSec) > 1.8) {
                s.connected = false;
                s.physicalPort = -1;
                s.assignedSlot = -1;
                s.ready = false;
            }
            if (s.connected) {
                ++connCount;
                const ImVec2 target = TargetCenterForSlot(i, s.assignedSlot, g_playerCount);
                const float k = std::clamp(a_dt * 12.0f, 0.0f, 1.0f);
                s.visualX += (target.x - s.visualX) * k;
                s.visualY += (target.y - s.visualY) * k;
            }
        }

        // Mouse hit-testing helper (works cleanly on MainMenu without fighting Scaleform!)
        POINT pt{};
        ::GetCursorPos(&pt);
        HWND fg = ::GetForegroundWindow();
        if (fg) ::ScreenToClient(fg, &pt);
        const ImVec2 mouse{ static_cast<float>(pt.x), static_cast<float>(pt.y) };
        const bool mouseDown = (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool mouseClick = mouseDown && !g_prevMouseLeft;
        g_prevMouseLeft = mouseDown;

        auto inRect = [&](ImVec2 lo, ImVec2 hi) {
            return mouse.x >= lo.x && mouse.x <= hi.x && mouse.y >= lo.y && mouse.y <= hi.y;
        };

        const bool open = g_lobbyOpen.load(std::memory_order_relaxed);

        // ---- 1. MAIN MENU STATUS (when lobby is closed; NO logo badge!) ----
        if (a_mainMenuOpen && !open) {
            const bool titleNow = g_ouroborosTitleActive.load(std::memory_order_relaxed);
            const bool nativeOk = g_nativeMenuInjected.load(std::memory_order_relaxed);
            const float bxRight = a_screenW - 44.0f;
            float toastY = 38.0f;

            if (!titleNow && (g_coopArmed || !nativeOk)) {
                const float bw = g_coopArmed ? 380.0f : 420.0f;
                const float bh = 68.0f;
                const float bx = bxRight - bw;
                const float by = 38.0f;
                const ImVec2 lo{ bx, by }, hi{ bx + bw, by + bh };
                const bool hov = inRect(lo, hi);

                const ImU32 bgCol = hov ? IM_COL32(18, 28, 24, 240) : IM_COL32(10, 14, 13, 215);
                const ImU32 brdCol = (hov || g_coopArmed)
                    ? kPlayerAccents[0]
                    : kColGoldDim;
                const ImU32 titleCol = hov
                    ? IM_COL32(255, 255, 255, 255)
                    : kColText;
                const ImU32 subCol = g_coopArmed
                    ? kPlayerAccents[0]
                    : kColMuted;

                a_dl->AddRectFilled(lo, hi, bgCol, 6.0f);
                a_dl->AddRect(lo, hi, brdCol, 6.0f, 0, hov ? 2.0f : 1.4f);

                const float tx = bx + 18.0f;
                if (g_coopArmed) {
                    a_dl->AddText({ tx, by + 10.0f }, titleCol, "SPLIT SCREEN ARMED");
                    char sub[96];
                    std::snprintf(sub, sizeof(sub), "%dP %s  |  [Y / F9] Lobby",
                        g_playerCount,
                        g_armedSwapSides ? "P1 Left / P2 Right" : "P2 Left / P1 Right");
                    a_dl->AddText({ tx, by + 36.0f }, subCol, sub);
                } else {
                    a_dl->AddText({ tx, by + 10.0f }, titleCol, "SPLIT SCREEN CO-OP");
                    char sub[96];
                    std::snprintf(sub, sizeof(sub), "%d Pad%s Connected  |  [Y / F9] Setup",
                        connCount, connCount == 1 ? "" : "s");
                    a_dl->AddText({ tx, by + 36.0f }, subCol, sub);
                }

                if (hov && mouseClick) {
                    g_lobbyOpen.store(true, std::memory_order_relaxed);
                    g_scaleformForceSync.store(true, std::memory_order_relaxed);
                    for (auto& s : g_slots) s.ready = false;
                    RefreshHidFamiliesLocked();
                }
                toastY = by + bh + 12.0f;
            }

            if (!g_statusLine.empty() && now < g_statusUntil) {
                const auto ssz = ImGui::CalcTextSize(g_statusLine.c_str());
                const float tw = ssz.x + 20.0f;
                const float tx = bxRight - tw;
                const float ty = toastY;
                a_dl->AddRectFilled({ tx, ty - 4.0f }, { tx + tw, ty + ssz.y + 5.0f }, IM_COL32(12, 18, 15, 232), 3.5f);
                a_dl->AddRect({ tx, ty - 4.0f }, { tx + tw, ty + ssz.y + 5.0f }, IM_COL32(48, 228, 134, 210), 3.5f, 0, 1.0f);
                a_dl->AddText({ tx + 10.0f, ty }, IM_COL32(236, 248, 242, 255), g_statusLine.c_str());
            }
            return;
        }

        if (!open) return;

        // ---- 2. REVAMPED 1920x1080 PNG SPLIT-SCREEN CONTROLLER LOBBY ----
        // 1) Solid #000000 backdrop across entire viewport
        a_dl->AddRectFilled({ 0.0f, 0.0f }, { a_screenW, a_screenH }, IM_COL32(0, 0, 0, 255));

        const float scale = (std::min)(a_screenW / 1920.0f, a_screenH / 1080.0f);
        const float offX  = (a_screenW - 1920.0f * scale) * 0.5f;
        const float offY  = (a_screenH - 1080.0f * scale) * 0.5f;
        auto toScreen = [&](float rx, float ry) -> ImVec2 {
            return { offX + rx * scale, offY + ry * scale };
        };

        // 2) Full-canvas perimeter screen-frame.png
        if (g_texFrame) {
            a_dl->AddImage(reinterpret_cast<ImTextureID>(g_texFrame.Get()),
                toScreen(0.0f, 0.0f), toScreen(1920.0f, 1080.0f));
        }

        // 3) Top Controls Bar (Player Count [LT] 2..4 [RT] + Launch Mode + Char Creator)
        const float topY = 26.0f;
        const float topH = 44.0f;
        {
            // Left-center pill: [LT] 2 / 3 / 4 PLAYERS [RT]
            const float pcW = 360.0f;
            const float pcX = 80.0f;
            const ImVec2 pcLo = toScreen(pcX, topY), pcHi = toScreen(pcX + pcW, topY + topH);
            a_dl->AddRectFilled(pcLo, pcHi, IM_COL32(14, 18, 22, 225), 6.0f * scale);
            a_dl->AddRect(pcLo, pcHi, kColGoldDim, 6.0f * scale, 0, 1.3f * scale);

            const ImVec2 ltLo = toScreen(pcX + 6.0f, topY + 4.0f), ltHi = toScreen(pcX + 66.0f, topY + topH - 4.0f);
            const ImVec2 rtLo = toScreen(pcX + pcW - 66.0f, topY + 4.0f), rtHi = toScreen(pcX + pcW - 6.0f, topY + topH - 4.0f);
            const bool hovLT = inRect(ltLo, ltHi), hovRT = inRect(rtLo, rtHi);
            a_dl->AddRectFilled(ltLo, ltHi, hovLT ? IM_COL32(42, 54, 48, 235) : IM_COL32(22, 28, 26, 220), 4.0f * scale);
            a_dl->AddRectFilled(rtLo, rtHi, hovRT ? IM_COL32(42, 54, 48, 235) : IM_COL32(22, 28, 26, 220), 4.0f * scale);
            a_dl->AddText(toScreen(pcX + 18.0f, topY + 10.0f), g_playerCount > 2 ? kColGold : kColDim, "[LT]");
            a_dl->AddText(toScreen(pcX + pcW - 56.0f, topY + 10.0f), g_playerCount < 4 ? kColGold : kColDim, "[RT]");
            if (hovLT && mouseClick) SetPlayerCountLocked(g_playerCount - 1);
            if (hovRT && mouseClick) SetPlayerCountLocked(g_playerCount + 1);

            char pcBuf[48];
            std::snprintf(pcBuf, sizeof(pcBuf), "%d PLAYERS", g_playerCount);
            const auto psz = ImGui::CalcTextSize(pcBuf);
            a_dl->AddText({ (pcLo.x + pcHi.x - psz.x) * 0.5f, (pcLo.y + pcHi.y - psz.y) * 0.5f }, kColText, pcBuf);

            // Right pill strip: Launch Mode / Apply + Split Char Creator
            if (a_mainMenuOpen) {
                static constexpr const char* kModes[3] = {
                    "NEW CO-OP (ALT START)",
                    "CONTINUE LATEST SAVE",
                    "ARM & PICK SAVE"
                };
                const float mw = 236.0f;
                const float mx0 = 1120.0f;
                for (int m = 0; m < 3; ++m) {
                    const ImVec2 blo = toScreen(mx0 + m * (mw + 6.0f), topY);
                    const ImVec2 bhi = toScreen(mx0 + m * (mw + 6.0f) + mw, topY + topH);
                    const bool sel = (static_cast<int>(g_launchMode) == m);
                    const bool hov = inRect(blo, bhi);
                    a_dl->AddRectFilled(blo, bhi, (sel || hov) ? IM_COL32(34, 48, 38, 240) : IM_COL32(14, 18, 20, 220), 5.0f * scale);
                    a_dl->AddRect(blo, bhi, (sel || hov) ? kPlayerAccents[0] : kColBorder, 5.0f * scale, 0, (sel || hov) ? 1.8f : 1.0f);
                    const auto tsz = ImGui::CalcTextSize(kModes[m]);
                    a_dl->AddText({ (blo.x + bhi.x - tsz.x) * 0.5f, (blo.y + bhi.y - tsz.y) * 0.5f },
                        (sel || hov) ? kPlayerAccents[0] : kColMuted, kModes[m]);
                    if (hov && mouseClick) {
                        g_launchMode = static_cast<LaunchMode>(m);
                        TriggerLaunchLocked(g_launchMode, true);
                    }
                }
                // [X] Char Creator toggle pill between LT/RT pill & Launch buttons
                const ImVec2 ccLo = toScreen(456.0f, topY), ccHi = toScreen(796.0f, topY + topH);
                const bool ccHov = inRect(ccLo, ccHi);
                a_dl->AddRectFilled(ccLo, ccHi, ccHov ? IM_COL32(34, 48, 38, 235) : IM_COL32(14, 18, 20, 220), 5.0f * scale);
                a_dl->AddRect(ccLo, ccHi, g_wantCharCreatorOnNewGame ? kPlayerAccents[0] : kColBorder, 5.0f * scale, 0, 1.3f);
                char ccBuf[48];
                std::snprintf(ccBuf, sizeof(ccBuf), "[X] Split Char Creator: %s", g_wantCharCreatorOnNewGame ? "ON" : "OFF");
                const auto csz = ImGui::CalcTextSize(ccBuf);
                a_dl->AddText({ (ccLo.x + ccHi.x - csz.x) * 0.5f, (ccLo.y + ccHi.y - csz.y) * 0.5f },
                    g_wantCharCreatorOnNewGame ? kPlayerAccents[0] : kColMuted, ccBuf);
                if (ccHov && mouseClick) g_wantCharCreatorOnNewGame = !g_wantCharCreatorOnNewGame;
            } else {
                const ImVec2 apLo = toScreen(1120.0f, topY), apHi = toScreen(1472.0f, topY + topH);
                const ImVec2 ccLo = toScreen(1488.0f, topY), ccHi = toScreen(1840.0f, topY + topH);
                const bool apH = inRect(apLo, apHi), ccH = inRect(ccLo, ccHi);
                a_dl->AddRectFilled(apLo, apHi, apH ? IM_COL32(34, 54, 40, 240) : IM_COL32(14, 20, 18, 225), 5.0f * scale);
                a_dl->AddRect(apLo, apHi, kPlayerAccents[0], 5.0f * scale, 0, 1.6f);
                const char* apTxt = "[A] APPLY SIDES & RESUME";
                const auto apSz = ImGui::CalcTextSize(apTxt);
                a_dl->AddText({ (apLo.x + apHi.x - apSz.x) * 0.5f, (apLo.y + apHi.y - apSz.y) * 0.5f }, kPlayerAccents[0], apTxt);
                if (apH && mouseClick) TriggerLaunchLocked(LaunchMode::kContinueCoop, false);

                a_dl->AddRectFilled(ccLo, ccHi, ccH ? IM_COL32(32, 48, 58, 240) : IM_COL32(14, 20, 22, 225), 5.0f * scale);
                a_dl->AddRect(ccLo, ccHi, kPlayerAccents[1], 5.0f * scale, 0, 1.5f);
                const char* ccTxt = "[X] SPLIT CHAR CREATOR";
                const auto ccSz = ImGui::CalcTextSize(ccTxt);
                a_dl->AddText({ (ccLo.x + ccHi.x - ccSz.x) * 0.5f, (ccLo.y + ccHi.y - ccSz.y) * 0.5f }, kPlayerAccents[1], ccTxt);
                if (ccH && mouseClick) {
                    g_pendingCharCreator = true;
                    g_lobbyOpen.store(false, std::memory_order_relaxed);
                }
            }
        }

        // 4) Draw 2..4 empty-slot.png destination frames
        const bool previewSwap = ComputeSwapSidesLocked();
        a_ioSwapSides = previewSwap;

        for (int k = 0; k < g_playerCount; ++k) {
            const RectF r = ScreenSlotRect(k, g_playerCount);
            const ImVec2 slo = toScreen(r.x, r.y);
            const ImVec2 shi = toScreen(r.x + r.w, r.y + r.h);

            // Check if a player sits in this slot & whether ready
            int occupant = -1;
            for (int i = 0; i < 4; ++i) {
                if (g_slots[i].connected && g_slots[i].assignedSlot == k) {
                    occupant = i;
                    break;
                }
            }

            if (g_texSlot) {
                a_dl->AddImage(reinterpret_cast<ImTextureID>(g_texSlot.Get()), slo, shi);
            } else {
                a_dl->AddRectFilled(slo, shi, IM_COL32(12, 16, 20, 220), 10.0f * scale);
                a_dl->AddRect(slo, shi, kColBorder, 10.0f * scale, 0, 2.0f * scale);
            }

            if (occupant >= 0 && g_slots[occupant].ready) {
                const ImU32 occCol = kPlayerAccents[occupant];
                a_dl->AddRect(slo, shi, occCol, 12.0f * scale, 0, 2.8f * scale);
                const char* rdy = "READY";
                const auto rsz = ImGui::CalcTextSize(rdy);
                const ImVec2 badgeLo{ shi.x - rsz.x - 36.0f * scale, slo.y + 16.0f * scale };
                const ImVec2 badgeHi{ shi.x - 16.0f * scale, slo.y + rsz.y + 28.0f * scale };
                a_dl->AddRectFilled(badgeLo, badgeHi, IM_COL32(8, 12, 10, 235), 4.0f * scale);
                a_dl->AddRect(badgeLo, badgeHi, occCol, 4.0f * scale, 0, 1.5f * scale);
                a_dl->AddText({ badgeLo.x + 10.0f * scale, badgeLo.y + 6.0f * scale }, occCol, rdy);
            }

            // Mouse click on slot assigns selected or first unassigned controller to this slot
            if (mouseClick && inRect(slo, shi)) {
                int targetPid = -1;
                if (g_selectedMouseSlot >= 0 && g_selectedMouseSlot < 4 && g_slots[g_selectedMouseSlot].connected) {
                    targetPid = g_selectedMouseSlot;
                } else {
                    for (int i = 0; i < 4; ++i) {
                        if (g_slots[i].connected && g_slots[i].assignedSlot < 0) { targetPid = i; break; }
                    }
                    if (targetPid < 0) {
                        for (int i = 0; i < 4; ++i) {
                            if (g_slots[i].connected) { targetPid = i; break; }
                        }
                    }
                }
                if (targetPid >= 0 && !IsScreenSlotTakenLocked(k, targetPid)) {
                    g_slots[targetPid].assignedSlot = k;
                    g_slots[targetPid].ready = false;
                }
            }
        }

        // 5) Draw ONLY connected controllers (dynamic P1..P4 order) + matching label sprites!
        if (connCount == 0) {
            const char* waitTxt = "Connect a controller to join...";
            const auto wsz = ImGui::CalcTextSize(waitTxt);
            const ImVec2 cpos = toScreen(960.0f, 495.0f);
            a_dl->AddText({ cpos.x - wsz.x * 0.5f, cpos.y - wsz.y * 0.5f }, kColMuted, waitTxt);
        } else {
            for (int i = 0; i < 4; ++i) {
                auto& s = g_slots[i];
                if (!s.connected) continue;

                // Exact layout.json sizes: controller [238, 179], label [114, 50] at offset [0, +99]
                const float cw = 238.0f * scale, ch = 179.0f * scale;
                const float lw = 114.0f * scale, lh =  50.0f * scale;
                const ImVec2 ctrlCenter = toScreen(s.visualX, s.visualY);
                const ImVec2 lblCenter  = toScreen(s.visualX, s.visualY + 99.0f);

                const ImVec2 clo{ ctrlCenter.x - cw * 0.5f, ctrlCenter.y - ch * 0.5f };
                const ImVec2 chi{ ctrlCenter.x + cw * 0.5f, ctrlCenter.y + ch * 0.5f };
                const ImVec2 llo{ lblCenter.x  - lw * 0.5f, lblCenter.y  - lh * 0.5f };
                const ImVec2 lhi{ lblCenter.x  + lw * 0.5f, lblCenter.y  + lh * 0.5f };

                auto& padTex = (s.family == PadFamily::kPlayStation) ? g_texPS[i] : g_texXbox[i];
                if (padTex) {
                    a_dl->AddImage(reinterpret_cast<ImTextureID>(padTex.Get()), clo, chi);
                } else {
                    const ImU32 acc = s.ready ? kColReady : kPlayerAccents[i];
                    a_dl->AddRectFilled(clo, chi, IM_COL32(22, 26, 30, 240), 18.0f * scale);
                    a_dl->AddRect(clo, chi, acc, 18.0f * scale, 0, 2.5f * scale);
                    char fb[8]; std::snprintf(fb, sizeof(fb), "P%d", i + 1);
                    const auto fsz = ImGui::CalcTextSize(fb);
                    a_dl->AddText({ ctrlCenter.x - fsz.x * 0.5f, ctrlCenter.y - fsz.y * 0.5f }, acc, fb);
                }

                if (g_texLabel[i]) {
                    a_dl->AddImage(reinterpret_cast<ImTextureID>(g_texLabel[i].Get()), llo, lhi);
                } else {
                    char ptg[8]; std::snprintf(ptg, sizeof(ptg), "P%d", i + 1);
                    const auto tsz = ImGui::CalcTextSize(ptg);
                    a_dl->AddText({ lblCenter.x - tsz.x * 0.5f, lblCenter.y - tsz.y * 0.5f }, kPlayerAccents[i], ptg);
                }

                if (mouseClick && inRect(clo, chi)) {
                    g_selectedMouseSlot = i;
                    s.family = (s.family == PadFamily::kXbox) ? PadFamily::kPlayStation : PadFamily::kXbox;
                    s.familyOverridden = true;
                }
            }
        }

        // 6) Shared instruction sprite at exact layout.json rect { 440, 936, 1040, 68 }
        if (g_texChoosePos) {
            a_dl->AddImage(reinterpret_cast<ImTextureID>(g_texChoosePos.Get()),
                toScreen(440.0f, 936.0f), toScreen(1480.0f, 1004.0f));
        } else {
            const char* chTxt = "Move your stick to choose a position";
            const auto csz = ImGui::CalcTextSize(chTxt);
            const ImVec2 cp = toScreen(960.0f, 970.0f);
            a_dl->AddText({ cp.x - csz.x * 0.5f, cp.y - csz.y * 0.5f }, kColText, chTxt);
        }

        // 7) Subtle single-line bottom control legend
        const char* hint = a_mainMenuOpen
            ? "[LT/RT] 2-4 Players   [LS / D-Pad] Choose Slot   [A] Ready / Launch   [Back] Xbox/PS   [LB/RB] Mode   [Start] Launch   [B / F9] Close"
            : "[LT/RT] 2-4 Players   [LS / D-Pad] Choose Slot   [A] Apply   [Back] Xbox/PS   [X] Split Char Creator   [B / F9] Close";
        const auto hsz = ImGui::CalcTextSize(hint);
        const ImVec2 hp = toScreen(960.0f, 1038.0f);
        a_dl->AddText({ hp.x - hsz.x * 0.5f, hp.y - hsz.y * 0.5f }, kColMuted, hint);
    }
}
