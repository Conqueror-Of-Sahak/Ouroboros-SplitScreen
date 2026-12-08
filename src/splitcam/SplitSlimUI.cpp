#include "PCH.h"

#ifdef PlaySound
#    undef PlaySound
#endif

#include "splitcam/SplitSlimUI.h"
#include "splitcam/OuroborosLobby.h"
#include "splitcam/OuroborosCharCreator.h"
#include "splitcam/OuroborosAlyslcSkin.h"
#include "splitcam/OuroborosFollowers.h"
#include "api/ALYSLC_API.h"
#include "ui/OuroborosConstellationContours.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace OuroborosSplitCam
{
    namespace
    {
        // XInput bitmasks
        constexpr std::uint16_t kPadUp     = 0x0001;
        constexpr std::uint16_t kPadDown   = 0x0002;
        constexpr std::uint16_t kPadLeft   = 0x0004;
        constexpr std::uint16_t kPadRight  = 0x0008;
        constexpr std::uint16_t kPadStart  = 0x0010;
        constexpr std::uint16_t kPadBack   = 0x0020;
        constexpr std::uint16_t kPadL3     = 0x0040;
        constexpr std::uint16_t kPadR3     = 0x0080;
        constexpr std::uint16_t kPadLB     = 0x0100;
        constexpr std::uint16_t kPadRB     = 0x0200;
        constexpr std::uint16_t kPadA      = 0x1000;
        constexpr std::uint16_t kPadB      = 0x2000;
        constexpr std::uint16_t kPadX      = 0x4000;
        constexpr std::uint16_t kPadY      = 0x8000;

        constexpr float kPi  = 3.14159265358979323846f;
        constexpr float kTau = 6.28318530717958647692f;

        namespace Pal
        {
            constexpr ImU32 kHealthTop    = IM_COL32(182, 118, 122, 255);
            constexpr ImU32 kHealthMid    = IM_COL32(124,  62,  72, 255);
            constexpr ImU32 kMagickaTop   = IM_COL32(132, 174, 186, 255);
            constexpr ImU32 kMagickaMid   = IM_COL32( 62, 102, 114, 255);
            constexpr ImU32 kStaminaTop   = IM_COL32(166, 176, 128, 255);
            constexpr ImU32 kStaminaMid   = IM_COL32( 94, 110,  72, 255);
            constexpr ImU32 kBarDeep      = IM_COL32( 24,  34,  30, 255);
            constexpr ImU32 kPhantomTop   = IM_COL32(186, 180, 148, 200);
            constexpr ImU32 kPhantomBot   = IM_COL32(124, 122,  96, 195);
            constexpr ImU32 kTrackBg      = IM_COL32( 10,  16,  14, 224);
            constexpr ImU32 kPanelBg      = IM_COL32( 11,  16,  14, 232);
            constexpr ImU32 kPanelHeader  = IM_COL32( 17,  24,  21, 242);
            constexpr ImU32 kSlotBg       = IM_COL32( 16,  22,  20, 230);
            constexpr ImU32 kRowAlt       = IM_COL32(255, 255, 255,   9);
            constexpr ImU32 kRowSel       = IM_COL32( 46,  62,  54, 165);
            constexpr ImU32 kCardBg       = IM_COL32( 18,  25,  22, 242);
            constexpr ImU32 kBorder       = IM_COL32(138, 150, 132, 108);
            constexpr ImU32 kBorderHi     = IM_COL32(206, 196, 158, 185);
            constexpr ImU32 kText         = IM_COL32(226, 225, 210, 255);
            constexpr ImU32 kTextMuted    = IM_COL32(180, 188, 174, 228);
            constexpr ImU32 kTextDim      = IM_COL32(132, 140, 128, 200);
            constexpr ImU32 kGold         = IM_COL32(232, 206, 130, 255);
            constexpr ImU32 kHostile      = IM_COL32(224,  86,  80, 255);
            constexpr ImU32 kEnchanted    = IM_COL32(124, 174, 236, 255);

            // Signature player colors:
            //   P1 = Pastel Pale Green
            //   P2 = Pale Ice Blue
            constexpr ImU32 kP1Accent     = IM_COL32(168, 234, 186, 255);
            constexpr ImU32 kP1AccentDim  = IM_COL32(136, 204, 154, 190);
            constexpr ImU32 kP1Fill       = IM_COL32( 36,  70,  48, 210);
            constexpr ImU32 kP2Accent     = IM_COL32(166, 224, 248, 255);
            constexpr ImU32 kP2AccentDim  = IM_COL32(126, 188, 220, 190);
            constexpr ImU32 kP2Fill       = IM_COL32( 28,  56,  76, 210);
        }

        inline ImU32 PlayerAccent(int pid)    { return (pid == 0) ? Pal::kP1Accent    : Pal::kP2Accent; }
        inline ImU32 PlayerAccentDim(int pid) { return (pid == 0) ? Pal::kP1AccentDim : Pal::kP2AccentDim; }
        inline ImU32 PlayerFill(int pid)      { return (pid == 0) ? Pal::kP1Fill      : Pal::kP2Fill; }

        enum class MenuTab : int
        {
            kInventory = 0,
            kMagic     = 1,
            kSkills    = 2,
            kEffects   = 3,
            kCoopHub   = 4,
            kLoot      = 5
        };

        enum class ItemCat : int
        {
            kAll = 0, kWeapons, kArmor, kPotions, kScrolls, kMisc, kCount
        };

        enum class SpellSchool : int
        {
            kAll = 0, kAlteration, kConjuration, kDestruction, kIllusion, kRestoration, kPowers, kShouts, kCount
        };

        enum class SpellHands : std::uint8_t
        {
            kEither = 0, kLeft, kRight, kBoth, kAuthored
        };

        enum class ItemIconKind : std::uint8_t
        {
            kSword1H = 0,
            kSword2H,
            kAxe,
            kMace,
            kDagger,
            kBow,
            kStaff,
            kShield,
            kHelmet,
            kArmorChest,
            kGauntlets,
            kBoots,
            kJewelry,
            kPotionHP,
            kPotionMP,
            kPotionSP,
            kPotionOther,
            kFood,
            kBook,
            kScroll,
            kAmmo,
            kSoulGem,
            kKey,
            kMisc
        };

        constexpr std::array<RE::ActorValue, 18> kSkills = {
            RE::ActorValue::kOneHanded, RE::ActorValue::kTwoHanded, RE::ActorValue::kArchery,
            RE::ActorValue::kBlock, RE::ActorValue::kSmithing, RE::ActorValue::kHeavyArmor,
            RE::ActorValue::kLightArmor, RE::ActorValue::kPickpocket, RE::ActorValue::kLockpicking,
            RE::ActorValue::kSneak, RE::ActorValue::kAlchemy, RE::ActorValue::kSpeech,
            RE::ActorValue::kAlteration, RE::ActorValue::kConjuration, RE::ActorValue::kDestruction,
            RE::ActorValue::kIllusion, RE::ActorValue::kRestoration, RE::ActorValue::kEnchanting
        };

        constexpr std::array<const char*, 18> kSkillNames = {
            "ONE-HANDED", "TWO-HANDED", "ARCHERY",
            "BLOCK", "SMITHING", "HEAVY ARMOR",
            "LIGHT ARMOR", "PICKPOCKET", "LOCKPICKING",
            "SNEAK", "ALCHEMY", "SPEECH",
            "ALTERATION", "CONJURATION", "DESTRUCTION",
            "ILLUSION", "RESTORATION", "ENCHANTING"
        };

        // ---- Snapshot Data Structures ---------------------------------------
        struct ItemSnap
        {
            std::uint32_t formID{ 0 };
            std::string   name;
            std::string   effectDesc;
            std::int32_t  count{ 1 };
            std::int32_t  value{ 0 };
            float         weight{ 0.0f };
            float         statVal{ 0.0f };
            ItemCat       cat{ ItemCat::kMisc };
            ItemIconKind  icon{ ItemIconKind::kMisc };
            bool          worn{ false };
            bool          wornRight{ false };
            bool          wornLeft{ false };
            bool          isWeapon{ false };
            bool          isTwoHand{ false };
            bool          isArmor{ false };
            bool          isPotion{ false };
            bool          isAmmo{ false };
            bool          isBook{ false };
            bool          isEnchanted{ false };
            bool          isQuest{ false };
        };

        struct SpellSnap
        {
            std::uint32_t formID{ 0 };
            std::string   name;
            std::string   desc;
            std::string   rankName;
            SpellSchool   school{ SpellSchool::kAll };
            SpellHands    hands{ SpellHands::kEither };
            float         cost{ 0.0f };
            float         baseStrength{ 0.0f };
            int           effectCount{ 0 };
            unsigned int  durationSec{ 0 };
            bool          sameDuration{ true };
            bool          isConcentration{ false };
            bool          isShout{ false };
            bool          isVoice{ false };
            bool          eqRight{ false };
            bool          eqLeft{ false };
            bool          eqVoice{ false };
        };

        struct PerkStarSnap
        {
            std::uint32_t    baseID{ 0 };
            std::uint32_t    nextID{ 0 };
            std::string      name;
            std::string      desc;
            float            x{ 0.0f };
            float            y{ 0.0f };
            int              ownedRanks{ 0 };
            int              maxRanks{ 1 };
            bool             canUnlock{ false };
            std::vector<int> children;
        };

        struct SkillTreeSnap
        {
            float                     level{ 15.0f };
            float                     xpFrac{ 0.0f };
            std::string               desc;
            std::vector<PerkStarSnap> nodes;
        };

        struct EffectSnap
        {
            std::string name;
            std::string desc;
            float       remaining{ 0.0f };
            float       duration{ 0.0f };
            bool        permanent{ true };
            bool        harmful{ false };
        };

        struct QuickPotionInfo
        {
            std::uint32_t flaskFormID{ 0 };
            std::string   flaskName;
            std::uint32_t bestFormID{ 0 };
            std::string   bestName;
            int           regularCount{ 0 };
            int           totalCount{ 0 };
        };

        struct HudSnap
        {
            bool        valid{ false };
            std::string actorName;
            float       hp{ 100.0f }, hpMax{ 100.0f };
            float       mp{ 100.0f }, mpMax{ 100.0f };
            float       sp{ 100.0f }, spMax{ 100.0f };
            float       carry{ 0.0f }, carryMax{ 300.0f };
            float       armorRating{ 0.0f };
            std::int32_t gold{ 0 };
            std::uint16_t level{ 1 };
            std::uint32_t perkPoints{ 0 };
            bool        pendingLevelUp{ false };
            std::string rightHand;
            std::string leftHand;
            std::string voice;
            std::array<QuickPotionInfo, 3> potions{};
            float       partnerBearing{ 0.0f };
            float       partnerDistM{ 0.0f };
            bool        hasPartner{ false };
            std::array<float, 8> hostileBearings{};
            int         hostileCount{ 0 };
            std::array<float, 5> resists{};
        };

        enum class ActionKind
        {
            kEquipOrUse,
            kEquipLeft,
            kGiveToPartner,
            kDropOne,
            kEquipSpellRight,
            kEquipSpellLeft,
            kEquipSpellBoth,
            kUnlockPerk,
            kClaimLevelUp,
            kOpenP2Stats,
            kOpenMap,
            kOpenJournal,
            kDrinkQuickPotion,
            kLootTakeOne,
            kLootTakeAll,
            kLootTakeAndEquip,
            kStoreItem,
            kQuickLootTakeOne,
            kQuickLootTakeAll,
            kTeleportToPartner
        };

        struct QueuedAction
        {
            ActionKind    kind{ ActionKind::kEquipOrUse };
            int           pid{ 0 };
            std::uint32_t formID{ 0 };
            std::uint32_t auxID{ 0 };
            int           arg{ 0 };
        };

        enum class SkillFocus : std::uint8_t
        {
            kSkillList    = 0,
            kPerkTree     = 1,
            kLevelUpModal = 2
        };

        struct PlayerUIState
        {
            bool        open{ false };
            MenuTab     tab{ MenuTab::kInventory };
            MenuTab     lastMainTab{ MenuTab::kInventory };
            ItemCat     itemCat{ ItemCat::kAll };
            SpellSchool spellSchool{ SpellSchool::kAll };
            int         selItem{ 0 };
            int         invFirstRow{ 0 };
            int         selLoot{ 0 };
            int         lootFirstRow{ 0 };
            int         selSpell{ 0 };
            int         selEffect{ 0 };
            int         selCoop{ 0 };
            int         skillIdx{ 0 };
            int         perkIdx{ 0 };
            int         lvlAttrChoice{ 0 };
            SkillFocus  skillFocus{ SkillFocus::kSkillList };
            bool        levelUpDeferred{ false };
            int         skillListFirst{ 0 };

            // Smooth horizontal constellation carousel offset (-1..+1 -> 0)
            float       carouselOffset{ 0.0f };
            bool        lsLatchL{ false }, lsLatchR{ false }, lsLatchU{ false }, lsLatchD{ false };

            std::uint32_t unlockPulsePerk{ 0 };
            double      unlockPulseAt{ -10.0 };

            // Active Container / Gift target (when intercepting vanilla ContainerMenu / GiftMenu)
            RE::ObjectRefHandle containerHandle{};
            std::string         containerName;
            bool                containerIsSteal{ false };
            bool                containerIsGift{ false };
            std::vector<ItemSnap> containerItems;

            // Smooth delayed phantom drain bars
            float       hpPhantom{ 1.0f };
            float       mpPhantom{ 1.0f };
            float       spPhantom{ 1.0f };

            // Quick-Potion single HUD slot
            int         potionSlot{ 0 };
            double      potionFlashUntil{ 0.0 };
            double      lastPotionScan{ -10.0 };
            std::array<QuickPotionInfo, 3> cachedPotions{};
            bool        xTracking{ false };
            double      xPressAt{ 0.0 };
            bool        xSheathePassed{ false };

            // Tap Back -> Open Menu Hub (Hold Back + Start -> ALYSLC Summon fallback)
            bool        backTracking{ false };
            double      backPressAt{ 0.0 };
            bool        backComboUsed{ false };

            // Input edge & repeat tracking
            std::uint16_t prevButtons{ 0 };
            std::uint16_t eatUntilRelease{ 0 };
            bool          lbHeld{ false };
            bool          prevLT{ false };
            bool          prevRT{ false };
            std::uint16_t heldDir{ 0 };
            double        heldSince{ 0.0 };
            double        nextRepeat{ 0.0 };

            // Toast notification
            std::string toast;
            double      toastUntil{ 0.0 };

            // Dual-player native QuickLoot state (independent per player!)
            bool                  qlActive{ false };
            RE::ObjectRefHandle   qlTargetHandle{};
            std::uint32_t         qlTargetFormID{ 0 };
            std::string           qlName;
            std::vector<ItemSnap> qlItems;
            int                   qlSel{ 0 };
            int                   qlFirst{ 0 };
            bool                  qlLocked{ false };
            std::string           qlLockLabel;
            bool                  qlSteal{ false };
            bool                  qlIsCorpse{ false };
            bool                  qlDirty{ true };
            double                qlLastScanSec{ -10.0 };
            bool                  qlATracking{ false };
            double                qlAPressAt{ 0.0 };
            bool                  qlAHoldFired{ false };
            std::uint16_t         qlHeldDir{ 0 };
            double                qlNextRepeat{ 0.0 };
            bool                  partnerDowned{ false };

            // Snapshots
            HudSnap                         hud{};
            std::vector<ItemSnap>           items;
            std::vector<SpellSnap>          spells;
            std::array<SkillTreeSnap, 18>   trees{};
            std::vector<EffectSnap>         effects;
            bool                            menuDataDirty{ true };
        };

        // ---- Global State ---------------------------------------------------
        std::mutex                   g_uiMutex;
        std::array<PlayerUIState, 2> g_players{};
        std::mutex                   g_actMutex;
        std::vector<QueuedAction>    g_actions;
        std::atomic<bool>            g_p0Open{ false };
        std::atomic<bool>            g_p1Open{ false };
        std::array<std::atomic<bool>, 2> g_camResetReq{ false, false };

        // SKSE co-save progression persistence ('SSCM') — byte-compatible with existing saves!
        std::mutex                                                      g_progMutex;
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>>   g_savedPerks;
        std::uint16_t                                                   g_p2ClaimedLevel{ 0 };
        float                                                           g_p2BonusHP{ 0.0f };
        float                                                           g_p2BonusMP{ 0.0f };
        float                                                           g_p2BonusSP{ 0.0f };
        float                                                           g_p2BonusCW{ 0.0f };
        std::atomic<bool>                                               g_needReapplySaved{ false };
        std::uint32_t                                                   g_reappliedP2FormID{ 0 };
        std::uint32_t                                                   g_normalizedP2FormID{ 0 };

        constexpr std::uint32_t kCosaveUniqueID  = 'SSCM';
        constexpr std::uint32_t kCosaveRecProg   = 'PROG';
        constexpr std::uint32_t kCosaveVersion   = 1u;

        ALYSLC_API::IVALYSLC1*       g_api1 = nullptr;
        ALYSLC_API::IVALYSLC3*       g_api3 = nullptr;

        // ImGui DX11 state (fonts scaled +35% for crystal-clear 1440p readability)
        bool                         g_imguiInit = false;
        ID3D11Device*                g_boundDev = nullptr;
        ImFont*                      g_fontMain    = nullptr; // 24px
        ImFont*                      g_fontSmall   = nullptr; // 19.5px
        ImFont*                      g_fontTitle   = nullptr; // 28px
        ImFont*                      g_fontCreator = nullptr; // 29px (Character Creator & ALYSLC Menus, 2.6m couch)
        ImFont*                      g_fontPrompt  = nullptr; // 32px Bold (Interact / Door / Hold Loot)
        ImFont*                      g_fontRevive  = nullptr; // 36px Bold (Revive / Downed / Urgent)
        bool                         g_hudWasHidden = false;
        std::chrono::steady_clock::time_point g_lastFrameTP = std::chrono::steady_clock::now();
        double                       g_timeSec = 0.0;

        double SteadyNowSec()
        {
            static const auto s_epoch = std::chrono::steady_clock::now();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_epoch).count();
        }

        // Co-op Vote state (Load Doors & World Map — prevents one player from interrupting the other)
        enum class CoopVoteKind : std::uint8_t
        {
            kNone     = 0,
            kLoadDoor = 1,
            kWorldMap = 2
        };

        struct DoorVoteState
        {
            bool                active{ false };
            CoopVoteKind        kind{ CoopVoteKind::kNone };
            RE::ObjectRefHandle doorHandle{};
            std::uint32_t       doorFormID{ 0 };
            std::string         destName;
            int                 initiatorPid{ 0 };
            bool                voted[2]{ false, false };
            double              startedAtSec{ 0.0 };
            double              expiresAtSec{ 0.0 };
        };
        DoorVoteState              g_doorVote{};
        std::atomic<std::uint32_t> g_doorApprovedFormID{ 0 };
        std::atomic<double>        g_doorApprovedUntilSec{ 0.0 };
        std::atomic<double>        g_mapApprovedUntilSec{ 0.0 };

        // High-visibility per-half HUD prompt state parsed from Scaleform HUDMovieBaseInstance.RolloverText
        struct PromptLine
        {
            std::string text;
            ImU32       color{ Pal::kText };
            bool        isRevive{ false };
            bool        isDanger{ false };
            float       lifePct{ -1.0f };
            float       revivePct{ -1.0f };
        };
        std::array<std::vector<PromptLine>, 2> g_prompts{};

        class DX11Guard
        {
        public:
            explicit DX11Guard(ID3D11DeviceContext* c) : ctx(c)
            {
                if (!ctx) return;
                ctx->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, &dsv);
                ctx->RSGetViewports(&numVP, vps);
                ctx->RSGetScissorRects(&numSc, sc);
                ctx->OMGetBlendState(&blend, bf, &sm);
                ctx->OMGetDepthStencilState(&dss, &sr);
                ctx->RSGetState(&rs);
            }
            ~DX11Guard()
            {
                if (!ctx) return;
                ctx->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, rtvs, dsv);
                ctx->RSSetViewports(numVP, vps);
                ctx->RSSetScissorRects(numSc, sc);
                ctx->OMSetBlendState(blend, bf, sm);
                ctx->OMSetDepthStencilState(dss, sr);
                ctx->RSSetState(rs);
                for (auto*& r : rtvs) if (r) r->Release();
                if (dsv) dsv->Release();
                if (blend) blend->Release();
                if (dss) dss->Release();
                if (rs) rs->Release();
            }
        private:
            ID3D11DeviceContext* ctx{};
            ID3D11RenderTargetView* rtvs[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
            ID3D11DepthStencilView* dsv{};
            UINT numVP{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
            UINT numSc{ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE };
            D3D11_VIEWPORT vps[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            D3D11_RECT sc[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
            ID3D11BlendState* blend{}; float bf[4]{}; UINT sm{ 0xFFFFFFFFu };
            ID3D11DepthStencilState* dss{}; UINT sr{ 0 };
            ID3D11RasterizerState* rs{};
        };

        void EnsureApi()
        {
            if (g_api1) return;
            if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
                auto* full = static_cast<ALYSLC_API::IVALYSLC3*>(p);
                g_api3 = full;
                g_api1 = full;
            }
        }

        RE::Actor* GetActorByPID(int a_pid)
        {
            EnsureApi();
            if (!g_api1 || !g_api1->IsSessionActive()) return nullptr;
            const auto h = ALYSLC_API::FindPlayerByPID(g_api1, a_pid);
            if (auto ptr = h.get()) return ptr.get();
            if (a_pid == 0) return RE::PlayerCharacter::GetSingleton();
            return nullptr;
        }

        void QueueAction(const QueuedAction& a)
        {
            std::scoped_lock lk(g_actMutex);
            g_actions.push_back(a);
        }

        void SetToastLocked(PlayerUIState& ps, std::string msg)
        {
            ps.toast = std::move(msg);
            ps.toastUntil = g_timeSec + 2.4;
        }

        void DispatchApprovedVoteLocked(bool a_alsoCloseMenus)
        {
            const CoopVoteKind kind = g_doorVote.kind;
            const auto doorHandle = g_doorVote.doorHandle;
            const std::uint32_t doorFormID = g_doorVote.doorFormID;
            const int initiatorPid = std::clamp(g_doorVote.initiatorPid, 0, 1);

            g_doorVote.active = false;
            g_doorVote.kind = CoopVoteKind::kNone;

            if (a_alsoCloseMenus) {
                for (int i = 0; i < 2; ++i) {
                    g_players[i].open = false;
                    g_players[i].containerHandle = {};
                    g_players[i].containerItems.clear();
                }
                g_p0Open.store(false, std::memory_order_relaxed);
                g_p1Open.store(false, std::memory_order_relaxed);
            }

            if (kind == CoopVoteKind::kWorldMap) {
                g_mapApprovedUntilSec.store(SteadyNowSec() + 2.5, std::memory_order_relaxed);
                if (auto* uiTasks = SKSE::GetTaskInterface()) {
                    uiTasks->AddUITask([initiatorPid]() {
                        RE::PlaySound("UIMenuOK");
                        EnsureApi();
                        if (g_api3 && g_api1 && g_api1->IsSessionActive()) {
                            g_api3->RequestMenuControl(initiatorPid, RE::MapMenu::MENU_NAME, RE::ObjectRefHandle{});
                        }
                        if (auto* mq = RE::UIMessageQueue::GetSingleton()) {
                            mq->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                        }
                    });
                }
            } else {
                g_doorApprovedFormID.store(doorFormID, std::memory_order_relaxed);
                g_doorApprovedUntilSec.store(SteadyNowSec() + 2.5, std::memory_order_relaxed);
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([doorHandle]() {
                        auto doorPtr = doorHandle.get();
                        auto* p1 = GetActorByPID(0);
                        if (doorPtr && p1) {
                            RE::PlaySound("UIMenuOK");
                            doorPtr->ActivateRef(p1, 0, nullptr, 0, false);
                        }
                    });
                }
            }
        }

        bool StartOrVoteWorldMapLocked(int a_pid)
        {
            const int pid = std::clamp(a_pid, 0, 1);
            const double now = SteadyNowSec();
            if (g_doorVote.active && now >= g_doorVote.expiresAtSec) {
                g_doorVote.active = false;
                g_doorVote.kind = CoopVoteKind::kNone;
            }

            if (g_doorVote.active && g_doorVote.kind == CoopVoteKind::kWorldMap) {
                if (!g_doorVote.voted[pid]) {
                    g_doorVote.voted[pid] = true;
                    DispatchApprovedVoteLocked(true);
                    logger::info("[SplitSlimUI] World Map vote PASSED (both agreed, P{} confirmed)", pid + 1);
                    return true;
                }
                g_doorVote.expiresAtSec = now + 18.0;
                SetToastLocked(g_players[pid], "Waiting on partner ([LB+A] Open Map / [LB+B] Wait)");
                return false;
            }

            g_doorVote = {};
            g_doorVote.active = true;
            g_doorVote.kind = CoopVoteKind::kWorldMap;
            g_doorVote.destName = "World Map";
            g_doorVote.initiatorPid = pid;
            g_doorVote.voted[pid] = true;
            g_doorVote.voted[1 - pid] = false;
            g_doorVote.startedAtSec = now;
            g_doorVote.expiresAtSec = now + 18.0;

            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddUITask([]() { RE::PlaySound("UIMenuFocus"); });
            }
            logger::info("[SplitSlimUI] World Map vote started by P{}", pid + 1);
            return false;
        }

        std::string TrimCopy(std::string_view sv)
        {
            std::size_t a = 0;
            while (a < sv.size() && static_cast<unsigned char>(sv[a]) <= ' ') ++a;
            std::size_t b = sv.size();
            while (b > a && static_cast<unsigned char>(sv[b - 1]) <= ' ') --b;
            return std::string(sv.substr(a, b - a));
        }

        std::string ToLowerCopy(std::string_view sv)
        {
            std::string s(sv);
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }

        bool StartsWithCaseInsensitive(std::string_view s, std::string_view prefix)
        {
            if (s.size() < prefix.size()) return false;
            for (std::size_t i = 0; i < prefix.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(s[i])) !=
                    std::tolower(static_cast<unsigned char>(prefix[i]))) {
                    return false;
                }
            }
            return true;
        }

        void ReplaceAllInPlace(std::string& s, std::string_view from, std::string_view to)
        {
            if (from.empty()) return;
            std::size_t pos = 0;
            while ((pos = s.find(from, pos)) != std::string::npos) {
                s.replace(pos, from.size(), to);
                pos += to.size();
            }
        }

        float ParseLabeledPct(std::string_view lowerLine, std::string_view fullLine, std::string_view key)
        {
            const std::size_t k = lowerLine.find(key);
            if (k == std::string_view::npos) return -1.0f;
            std::size_t i = k + key.size();
            while (i < fullLine.size() && (fullLine[i] == ':' || fullLine[i] == ' ')) ++i;
            if (i >= fullLine.size()) return -1.0f;
            char* endPtr = nullptr;
            const float val = std::strtof(std::string(fullLine.substr(i)).c_str(), &endPtr);
            if (endPtr && endPtr != std::string(fullLine.substr(i)).c_str()) {
                return std::clamp(val, 0.0f, 100.0f);
            }
            return -1.0f;
        }

        void ParseRolloverHtmlLines(const std::string& a_rawHtml, std::array<std::vector<PromptLine>, 2>& a_out)
        {
            a_out[0].clear();
            a_out[1].clear();
            if (a_rawHtml.empty()) return;

            std::string normalized = a_rawHtml;
            ReplaceAllInPlace(normalized, "<br/>", "\n");
            ReplaceAllInPlace(normalized, "<br />", "\n");
            ReplaceAllInPlace(normalized, "<br>", "\n");
            ReplaceAllInPlace(normalized, "<BR/>", "\n");
            ReplaceAllInPlace(normalized, "<BR>", "\n");
            ReplaceAllInPlace(normalized, "</p>", "\n");
            ReplaceAllInPlace(normalized, "</P>", "\n");
            std::replace(normalized.begin(), normalized.end(), '\r', '\n');

            std::size_t lineStart = 0;
            while (lineStart <= normalized.size()) {
                std::size_t lineEnd = normalized.find('\n', lineStart);
                if (lineEnd == std::string::npos) lineEnd = normalized.size();
                const std::string rawLine = normalized.substr(lineStart, lineEnd - lineStart);
                lineStart = (lineEnd == normalized.size()) ? (normalized.size() + 1) : (lineEnd + 1);

                // Scan <font color="#RRGGBB"> to preserve semantic danger / heal / revive / gold colors
                ImU32 parsedCol = Pal::kText;
                bool  hasColor  = false;
                bool  isDanger  = false;
                {
                    const std::string lowRaw = ToLowerCopy(rawLine);
                    std::size_t searchPos = 0;
                    while (true) {
                        const std::size_t h = lowRaw.find("#", searchPos);
                        if (h == std::string::npos || h + 7 > lowRaw.size()) break;
                        bool hexOk = true;
                        for (int k = 1; k <= 6; ++k) {
                            if (!std::isxdigit(static_cast<unsigned char>(lowRaw[h + k]))) { hexOk = false; break; }
                        }
                        if (hexOk) {
                            const unsigned int rgb = static_cast<unsigned int>(std::strtoul(rawLine.substr(h + 1, 6).c_str(), nullptr, 16));
                            const int r = static_cast<int>((rgb >> 16) & 0xFFu);
                            const int g = static_cast<int>((rgb >> 8) & 0xFFu);
                            const int b = static_cast<int>(rgb & 0xFFu);
                            if (r >= 175 && g <= 85 && b <= 85) {
                                parsedCol = IM_COL32(255, 108, 102, 255);
                                hasColor = true;
                                isDanger = true;
                                break;
                            } else if (g >= 175 && r <= 90 && b <= 90) {
                                parsedCol = IM_COL32(126, 240, 152, 255);
                                hasColor = true;
                            } else if (b >= 175 && r <= 90) {
                                parsedCol = IM_COL32(130, 212, 255, 255);
                                hasColor = true;
                            } else if (r >= 180 && g >= 70 && b <= 65) {
                                parsedCol = Pal::kGold;
                                hasColor = true;
                            } else if (!hasColor) {
                                parsedCol = IM_COL32(std::clamp(r + 25, 140, 255), std::clamp(g + 25, 140, 255), std::clamp(b + 25, 140, 255), 255);
                                hasColor = true;
                            }
                        }
                        searchPos = h + 1;
                    }
                }

                // Strip HTML tags cleanly
                std::string clean;
                clean.reserve(rawLine.size());
                bool inTag = false;
                for (char ch : rawLine) {
                    if (ch == '<') { inTag = true; continue; }
                    if (ch == '>') { inTag = false; continue; }
                    if (!inTag) clean.push_back(static_cast<unsigned char>(ch) < 0x20 ? ' ' : ch);
                }
                ReplaceAllInPlace(clean, "&nbsp;", " ");
                ReplaceAllInPlace(clean, "&amp;",  "&");
                ReplaceAllInPlace(clean, "&lt;",   "<");
                ReplaceAllInPlace(clean, "&gt;",   ">");
                ReplaceAllInPlace(clean, "&quot;", "\"");
                ReplaceAllInPlace(clean, "&#39;",  "'");
                clean = TrimCopy(clean);
                if (clean.empty()) continue;

                int targetPid = 0;
                if (StartsWithCaseInsensitive(clean, "P1:")) {
                    targetPid = 0;
                    clean = TrimCopy(clean.substr(3));
                } else if (StartsWithCaseInsensitive(clean, "Player 1:")) {
                    targetPid = 0;
                    clean = TrimCopy(clean.substr(9));
                } else if (StartsWithCaseInsensitive(clean, "P2:")) {
                    targetPid = 1;
                    clean = TrimCopy(clean.substr(3));
                } else if (StartsWithCaseInsensitive(clean, "Player 2:")) {
                    targetPid = 1;
                    clean = TrimCopy(clean.substr(9));
                } else if (StartsWithCaseInsensitive(clean, "P3:") || StartsWithCaseInsensitive(clean, "Player 3:") ||
                           StartsWithCaseInsensitive(clean, "P4:") || StartsWithCaseInsensitive(clean, "Player 4:")) {
                    continue;
                }
                if (clean.empty()) continue;

                const std::string lowClean = ToLowerCopy(clean);
                const bool isRevive =
                    (lowClean.find("[life]") != std::string::npos) ||
                    (lowClean.find("[revive]") != std::string::npos) ||
                    (lowClean.find("reviving") != std::string::npos) ||
                    (lowClean.find("revive") != std::string::npos) ||
                    (lowClean.find("downed") != std::string::npos);

                // Deduplicate identical consecutive/existing lines for this player
                bool dup = false;
                for (const auto& existing : a_out[targetPid]) {
                    if (existing.text == clean) { dup = true; break; }
                }
                if (dup) continue;

                PromptLine pl{};
                pl.text      = std::move(clean);
                pl.color     = isDanger ? IM_COL32(255, 108, 102, 255) : parsedCol;
                pl.isRevive  = isRevive;
                pl.isDanger  = isDanger;
                if (isRevive) {
                    pl.lifePct   = ParseLabeledPct(lowClean, pl.text, "[life]");
                    pl.revivePct = ParseLabeledPct(lowClean, pl.text, "[revive]");
                }
                a_out[targetPid].push_back(std::move(pl));
            }
        }

        void RefreshRolloverPromptsFromHUD(RE::GFxMovieView* a_movie)
        {
            std::array<std::vector<PromptLine>, 2> parsed{};
            if (a_movie) {
                RE::GFxValue rollover;
                if ((a_movie->GetVariable(&rollover, "_root.HUDMovieBaseInstance.RolloverText") ||
                     a_movie->GetVariable(&rollover, "HUDMovieBaseInstance.RolloverText")) &&
                    rollover.IsObject()) {
                    bool visible = true;
                    RE::GFxValue visVal;
                    if (rollover.GetMember("_visible", &visVal) && visVal.IsBool()) {
                        visible = visVal.GetBool();
                    }
                    double alpha = 100.0;
                    RE::GFxValue alphaVal;
                    if (rollover.GetMember("_alpha", &alphaVal) && alphaVal.IsNumber()) {
                        alpha = alphaVal.GetNumber();
                    }
                    if (visible && alpha >= 1.5) {
                        RE::GFxValue txtVal;
                        if (rollover.GetMember("htmlText", &txtVal) && txtVal.IsString() && txtVal.GetString()) {
                            ParseRolloverHtmlLines(txtVal.GetString(), parsed);
                        } else if (rollover.GetMember("text", &txtVal) && txtVal.IsString() && txtVal.GetString()) {
                            ParseRolloverHtmlLines(txtVal.GetString(), parsed);
                        }
                    }
                }
            }
            std::scoped_lock lk(g_uiMutex);
            g_prompts = std::move(parsed);
        }

        RE::ExtraDataList* FindFirstExtraList(RE::TESObjectREFR* a_holder, RE::TESBoundObject* a_obj)
        {
            if (!a_holder || !a_obj) return nullptr;
            if (auto* invChanges = a_holder->GetInventoryChanges()) {
                if (invChanges->entryList) {
                    for (auto* entry : *invChanges->entryList) {
                        if (entry && entry->object == a_obj && entry->extraLists) {
                            for (auto* xl : *entry->extraLists) {
                                if (xl) return xl;
                            }
                        }
                    }
                }
            }
            return nullptr;
        }

        std::size_t CountActiveEffects(RE::Actor* a_actor)
        {
            if (!a_actor) return 0;
            auto* mt = a_actor->AsMagicTarget();
            if (!mt) return 0;
            auto* list = mt->GetActiveEffectList();
            if (!list) return 0;
            std::size_t n = 0;
            for (auto* ae : *list) {
                if (ae && !ae->flags.any(RE::ActiveEffect::Flag::kInactive)) ++n;
            }
            return n;
        }

        // ---- Classification & Icon Helpers ----------------------------------
        ItemCat ClassifyItem(RE::TESBoundObject* obj)
        {
            if (!obj) return ItemCat::kMisc;
            switch (obj->GetFormType()) {
            case RE::FormType::Weapon:
            case RE::FormType::Ammo:        return ItemCat::kWeapons;
            case RE::FormType::Armor:
            case RE::FormType::Light:       return ItemCat::kArmor;
            case RE::FormType::AlchemyItem:
            case RE::FormType::Ingredient:  return ItemCat::kPotions;
            case RE::FormType::Scroll:
            case RE::FormType::Book:        return ItemCat::kScrolls;
            default:                        return ItemCat::kMisc;
            }
        }

        ItemIconKind ClassifyItemIcon(RE::TESBoundObject* obj)
        {
            if (!obj) return ItemIconKind::kMisc;
            if (auto* w = obj->As<RE::TESObjectWEAP>()) {
                switch (w->GetWeaponType()) {
                case RE::WEAPON_TYPE::kOneHandDagger: return ItemIconKind::kDagger;
                case RE::WEAPON_TYPE::kOneHandAxe:
                case RE::WEAPON_TYPE::kTwoHandAxe:    return ItemIconKind::kAxe;
                case RE::WEAPON_TYPE::kOneHandMace:   return ItemIconKind::kMace;
                case RE::WEAPON_TYPE::kTwoHandSword:  return ItemIconKind::kSword2H;
                case RE::WEAPON_TYPE::kBow:
                case RE::WEAPON_TYPE::kCrossbow:      return ItemIconKind::kBow;
                case RE::WEAPON_TYPE::kStaff:         return ItemIconKind::kStaff;
                default:                              return ItemIconKind::kSword1H;
                }
            }
            if (auto* a = obj->As<RE::TESObjectARMO>()) {
                using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                if (a->HasPartOf(Slot::kShield))   return ItemIconKind::kShield;
                if (a->HasPartOf(Slot::kHead) || a->HasPartOf(Slot::kHair) || a->HasPartOf(Slot::kCirclet))
                    return ItemIconKind::kHelmet;
                if (a->HasPartOf(Slot::kFeet))     return ItemIconKind::kBoots;
                if (a->HasPartOf(Slot::kHands))    return ItemIconKind::kGauntlets;
                if (a->HasPartOf(Slot::kRing) || a->HasPartOf(Slot::kAmulet))
                    return ItemIconKind::kJewelry;
                return ItemIconKind::kArmorChest;
            }
            if (auto* alch = obj->As<RE::AlchemyItem>()) {
                if (alch->IsFood()) return ItemIconKind::kFood;
                const char* nm = alch->GetName();
                std::string low = nm ? nm : "";
                for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (low.find("healing") != std::string::npos) return ItemIconKind::kPotionHP;
                if (low.find("magick") != std::string::npos)  return ItemIconKind::kPotionMP;
                if (low.find("vigor") != std::string::npos || low.find("stamina") != std::string::npos)
                    return ItemIconKind::kPotionSP;
                for (auto* eff : alch->effects) {
                    if (!eff || !eff->baseEffect || eff->baseEffect->IsDetrimental()) continue;
                    const auto av = eff->baseEffect->data.primaryAV;
                    if (av == RE::ActorValue::kHealth)  return ItemIconKind::kPotionHP;
                    if (av == RE::ActorValue::kMagicka) return ItemIconKind::kPotionMP;
                    if (av == RE::ActorValue::kStamina) return ItemIconKind::kPotionSP;
                }
                return ItemIconKind::kPotionOther;
            }
            switch (obj->GetFormType()) {
            case RE::FormType::Ammo:       return ItemIconKind::kAmmo;
            case RE::FormType::Book:       return ItemIconKind::kBook;
            case RE::FormType::Scroll:     return ItemIconKind::kScroll;
            case RE::FormType::SoulGem:    return ItemIconKind::kSoulGem;
            case RE::FormType::KeyMaster:  return ItemIconKind::kKey;
            case RE::FormType::Ingredient: return ItemIconKind::kPotionOther;
            default:                       return ItemIconKind::kMisc;
            }
        }

        std::string BuildItemEffectSummary(RE::TESBoundObject* obj)
        {
            if (!obj) return {};
            if (auto* alch = obj->As<RE::AlchemyItem>()) {
                std::string out;
                for (auto* eff : alch->effects) {
                    if (!eff || !eff->baseEffect) continue;
                    const char* nm = eff->baseEffect->GetName();
                    if (!nm || !*nm) continue;
                    if (!out.empty()) out += "  |  ";
                    out += nm;
                    if (eff->effectItem.magnitude > 0.0f) {
                        char b[32];
                        if (eff->effectItem.duration > 0)
                            std::snprintf(b, sizeof(b), " %.0f (%ds)", eff->effectItem.magnitude, eff->effectItem.duration);
                        else
                            std::snprintf(b, sizeof(b), " %.0f", eff->effectItem.magnitude);
                        out += b;
                    }
                    if (out.size() > 110) break;
                }
                return out;
            }
            if (auto* ench = obj->As<RE::TESEnchantableForm>(); ench && ench->formEnchanting) {
                std::string out;
                for (auto* eff : ench->formEnchanting->effects) {
                    if (!eff || !eff->baseEffect) continue;
                    const char* nm = eff->baseEffect->GetName();
                    if (!nm || !*nm) continue;
                    if (!out.empty()) out += "  |  ";
                    out += nm;
                    if (eff->effectItem.magnitude > 0.0f) {
                        char b[32];
                        std::snprintf(b, sizeof(b), " %.0f", eff->effectItem.magnitude);
                        out += b;
                    }
                    if (out.size() > 110) break;
                }
                if (!out.empty()) return out;
                const char* en = ench->formEnchanting->GetName();
                if (en && *en) return std::string("Enchanted: ") + en;
            }
            if (auto* book = obj->As<RE::TESObjectBOOK>(); book && book->TeachesSpell() && book->GetSpell()) {
                const char* sn = book->GetSpell()->GetName();
                if (sn && *sn) return std::string("Spell Tome — Teaches ") + sn;
            }
            return {};
        }

        void PopulateItemListFromActorOrRef(RE::TESObjectREFR* a_ref, RE::Actor* a_eqActor, std::vector<ItemSnap>& out)
        {
            out.clear();
            if (!a_ref) return;
            auto* eqR = a_eqActor ? a_eqActor->GetEquippedObject(false) : nullptr;
            auto* eqL = a_eqActor ? a_eqActor->GetEquippedObject(true)  : nullptr;
            auto inv = a_ref->GetInventory();
            out.reserve(inv.size());
            for (const auto& [obj, data] : inv) {
                if (!obj || data.first <= 0) continue;
                const char* nm = obj->GetName();
                if (!nm || !*nm) continue;
                if (!a_eqActor && obj->GetFormID() == 0x0000000F) {
                    // Gold in containers stays lootable!
                } else if (a_eqActor && obj->GetFormID() == 0x0000000F) {
                    continue; // Gold is shown in footer for inventory
                }
                if (auto* armo = obj->As<RE::TESObjectARMO>(); armo && !armo->GetPlayable()) continue;
                if (auto* weap = obj->As<RE::TESObjectWEAP>(); weap && !weap->GetPlayable()) continue;

                ItemSnap it{};
                it.formID = obj->GetFormID();
                it.name = nm;
                it.effectDesc = BuildItemEffectSummary(obj);
                it.count = data.first;
                it.value = obj->GetGoldValue();
                it.weight = obj->GetWeight();
                it.cat = ClassifyItem(obj);
                it.icon = ClassifyItemIcon(obj);

                if (auto* weap = obj->As<RE::TESObjectWEAP>()) {
                    it.isWeapon = true;
                    it.statVal = static_cast<float>(weap->GetAttackDamage());
                    it.isTwoHand = weap->IsTwoHandedSword() || weap->IsTwoHandedAxe() ||
                                   weap->IsBow() || weap->IsCrossbow() || weap->IsStaff();
                    it.isEnchanted = weap->formEnchanting != nullptr;
                } else if (auto* armo = obj->As<RE::TESObjectARMO>()) {
                    it.isArmor = true;
                    it.statVal = static_cast<float>(armo->GetArmorRating());
                    it.isEnchanted = armo->formEnchanting != nullptr;
                } else if (obj->Is(RE::FormType::AlchemyItem) || obj->Is(RE::FormType::Ingredient)) {
                    it.isPotion = true;
                } else if (obj->Is(RE::FormType::Book)) {
                    it.isBook = true;
                } else if (obj->Is(RE::FormType::Ammo)) {
                    it.isAmmo = true;
                }

                if (data.second) {
                    it.worn = (a_eqActor != nullptr) && data.second->IsWorn();
                    it.isQuest = data.second->IsQuestObject();
                    if (data.second->IsEnchanted()) it.isEnchanted = true;
                }
                if (eqR && eqR->GetFormID() == it.formID) { it.worn = true; it.wornRight = true; }
                if (eqL && eqL->GetFormID() == it.formID) { it.worn = true; it.wornLeft = true; }
                out.push_back(std::move(it));
            }
            std::sort(out.begin(), out.end(), [](const ItemSnap& a, const ItemSnap& b) {
                if (a.worn != b.worn) return a.worn > b.worn;
                if (a.cat != b.cat) return static_cast<int>(a.cat) < static_cast<int>(b.cat);
                return a.name < b.name;
            });
        }

        // ---- Progression & Co-Save Persistence ('SSCM') ----------------------
        int PerkRankCount(RE::BGSPerk* p)
        {
            int n = 0;
            for (; p && n < 32; p = p->nextPerk) ++n;
            return (std::max)(1, n);
        }

        int PerkOwnedRanks(RE::Actor* a, RE::BGSPerk* p)
        {
            int n = 0;
            for (; p && n < 32; p = p->nextPerk) {
                if (!a || !a->HasPerk(p)) break;
                ++n;
            }
            return n;
        }

        RE::BGSPerk* PerkNextRank(RE::Actor* a, RE::BGSPerk* p)
        {
            for (int i = 0; p && i < 32; p = p->nextPerk, ++i) {
                if (!a || !a->HasPerk(p)) return p;
            }
            return nullptr;
        }

        bool IsALYSLCSharedSkill(int a_skillIdx)
        {
            return a_skillIdx == 4 || a_skillIdx == 7 || a_skillIdx == 8 ||
                   a_skillIdx == 10 || a_skillIdx == 11 || a_skillIdx == 17;
        }

        bool HasSavedPerkForActor(std::uint32_t a_actorID, std::uint32_t a_perkID)
        {
            std::scoped_lock lk(g_progMutex);
            auto it = g_savedPerks.find(a_actorID);
            if (it == g_savedPerks.end()) return false;
            return std::find(it->second.begin(), it->second.end(), a_perkID) != it->second.end();
        }

        void RecordSavedPerkForActor(std::uint32_t a_actorID, std::uint32_t a_perkID)
        {
            std::scoped_lock lk(g_progMutex);
            auto& vec = g_savedPerks[a_actorID];
            if (std::find(vec.begin(), vec.end(), a_perkID) == vec.end()) {
                vec.push_back(a_perkID);
            }
        }

        bool GrantPerkToActor(RE::Actor* a_actor, RE::BGSPerk* a_perk)
        {
            if (!a_actor || !a_perk) return false;
            if (a_actor->HasPerk(a_perk)) return true;

            if (a_actor->IsPlayerRef()) {
                a_actor->AddPerk(a_perk, 0u);
                if (a_actor->HasPerk(a_perk)) return true;
            }
            if (auto* base = a_actor->GetActorBase()) {
                if (base->AddPerk(a_perk, 1)) {
                    for (auto& entry : a_perk->perkEntries) {
                        if (entry) entry->ApplyPerkEntry(a_actor);
                    }
                    return a_actor->HasPerk(a_perk);
                }
            }
            return a_actor->HasPerk(a_perk);
        }

        std::uint32_t ComputeP2AvailablePerkPoints(RE::Actor* a_p2)
        {
            if (!a_p2) return 0u;
            static bool s_checkedReq = false;
            static bool s_hasRequiem = false;
            if (!s_checkedReq) {
                s_checkedReq = true;
                if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                    s_hasRequiem = (dh->LookupModByName("Requiem.esp") != nullptr);
                }
            }

            auto* pc = RE::PlayerCharacter::GetSingleton();
            const std::uint32_t lvl = pc ? pc->GetLevel() : a_p2->GetLevel();
            const std::uint32_t earned = s_hasRequiem ? (lvl + 2u) : (lvl > 0u ? (lvl - 1u) : 0u);

            const std::uint32_t p2ID = a_p2->GetFormID();
            std::unordered_set<std::uint32_t> countedPerks;
            std::uint32_t used = 0u;

            for (int sk = 0; sk < 18; ++sk) {
                auto* info = RE::ActorValueList::GetActorValueInfo(kSkills[sk]);
                if (!info || !info->perkTree) continue;
                const bool sharedSkill = IsALYSLCSharedSkill(sk);

                std::unordered_set<RE::BGSSkillPerkTreeNode*> seenN;
                std::vector<RE::BGSSkillPerkTreeNode*> stack{ info->perkTree };
                while (!stack.empty()) {
                    auto* nd = stack.back(); stack.pop_back();
                    if (!nd || seenN.size() >= 512 || !seenN.insert(nd).second) continue;
                    for (auto* ch : nd->children) if (ch) stack.push_back(ch);
                    for (auto* p = nd->perk; p; p = p->nextPerk) {
                        const auto pid = p->GetFormID();
                        if (!countedPerks.insert(pid).second) continue;
                        if (!a_p2->HasPerk(p)) continue;
                        if (sharedSkill && pc && pc->HasPerk(p) && !HasSavedPerkForActor(p2ID, pid)) {
                            continue;
                        }
                        ++used;
                    }
                }
            }
            return (earned > used) ? (earned - used) : 0u;
        }

        void ReapplySavedProgressionOnMainThread(RE::Actor* a_p1, RE::Actor* a_p2)
        {
            const bool needNormalizeP2 = (a_p2 && g_normalizedP2FormID != a_p2->GetFormID());
            const bool needReapply = g_needReapplySaved.load(std::memory_order_relaxed) ||
                                     (a_p2 && g_reappliedP2FormID != a_p2->GetFormID());
            if (!a_p1 || !a_p2 || (!needNormalizeP2 && !needReapply)) return;

            const std::uint32_t p1ID = a_p1->GetFormID();
            const std::uint32_t p2ID = a_p2->GetFormID();
            std::vector<std::uint32_t> p1Perks, p2Perks;
            {
                std::scoped_lock lk(g_progMutex);
                if (auto it = g_savedPerks.find(p1ID); it != g_savedPerks.end()) p1Perks = it->second;
                if (auto it = g_savedPerks.find(p2ID); it != g_savedPerks.end()) p2Perks = it->second;
                if (g_p2ClaimedLevel == 0) g_p2ClaimedLevel = a_p1->GetLevel();
            }

            g_needReapplySaved.store(false, std::memory_order_relaxed);
            g_reappliedP2FormID = p2ID;
            if (!needNormalizeP2 && p1Perks.empty() && p2Perks.empty()) return;

            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([p1Perks = std::move(p1Perks), p2Perks = std::move(p2Perks), needNormalizeP2]() {
                    auto* p1 = GetActorByPID(0);
                    auto* p2 = GetActorByPID(1);
                    if (needNormalizeP2 && p2) {
                        SplitSlimUI::Get().NormalizeCoopPlayerAttributes(p2, false);
                    }
                    int restored = 0;
                    if (p1) {
                        for (auto fid : p1Perks) {
                            if (auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(fid); perk && !p1->HasPerk(perk)) {
                                if (GrantPerkToActor(p1, perk)) ++restored;
                            }
                        }
                    }
                    if (p2) {
                        for (auto fid : p2Perks) {
                            if (auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(fid); perk && !p2->HasPerk(perk)) {
                                if (GrantPerkToActor(p2, perk)) ++restored;
                            }
                        }
                    }
                    if (restored > 0) {
                        logger::info("[SplitSlimUI] Restored {} co-save unlocked perk(s) for P1/P2", restored);
                        std::scoped_lock lk(g_uiMutex);
                        g_players[0].menuDataDirty = true;
                        g_players[1].menuDataDirty = true;
                    }
                });
            }
        }

        void OnCosaveSave(SKSE::SerializationInterface* a_intfc)
        {
            if (!a_intfc) return;
            if (!a_intfc->OpenRecord(kCosaveRecProg, kCosaveVersion)) return;

            std::scoped_lock lk(g_progMutex);
            a_intfc->WriteRecordData(&g_p2ClaimedLevel, sizeof(g_p2ClaimedLevel));
            a_intfc->WriteRecordData(&g_p2BonusHP, sizeof(g_p2BonusHP));
            a_intfc->WriteRecordData(&g_p2BonusMP, sizeof(g_p2BonusMP));
            a_intfc->WriteRecordData(&g_p2BonusSP, sizeof(g_p2BonusSP));
            a_intfc->WriteRecordData(&g_p2BonusCW, sizeof(g_p2BonusCW));

            const std::uint32_t numActors = static_cast<std::uint32_t>(g_savedPerks.size());
            a_intfc->WriteRecordData(&numActors, sizeof(numActors));
            for (const auto& [actorID, perks] : g_savedPerks) {
                a_intfc->WriteRecordData(&actorID, sizeof(actorID));
                const std::uint32_t cnt = static_cast<std::uint32_t>(perks.size());
                a_intfc->WriteRecordData(&cnt, sizeof(cnt));
                for (auto pid : perks) {
                    a_intfc->WriteRecordData(&pid, sizeof(pid));
                }
            }
            OuroborosFollowers::Get().OnCosaveSave(a_intfc);
        }

        void OnCosaveRevert(SKSE::SerializationInterface*)
        {
            {
                std::scoped_lock lk(g_progMutex);
                g_savedPerks.clear();
                g_p2ClaimedLevel = 0;
                g_p2BonusHP = g_p2BonusMP = g_p2BonusSP = g_p2BonusCW = 0.0f;
                g_reappliedP2FormID = 0;
                g_normalizedP2FormID = 0;
                g_needReapplySaved.store(false, std::memory_order_relaxed);
            }
            OuroborosFollowers::Get().OnCosaveRevert();
        }

        void OnCosaveLoad(SKSE::SerializationInterface* a_intfc)
        {
            OnCosaveRevert(a_intfc);
            if (!a_intfc) return;

            std::uint32_t type = 0, ver = 0, len = 0;
            while (a_intfc->GetNextRecordInfo(type, ver, len)) {
                if (type == OuroborosFollowers::kCosaveRecFollowers) {
                    OuroborosFollowers::Get().OnCosaveLoad(a_intfc, type, ver);
                    continue;
                }
                if (type != kCosaveRecProg || ver != kCosaveVersion) continue;
                std::scoped_lock lk(g_progMutex);
                if (!a_intfc->ReadRecordData(&g_p2ClaimedLevel, sizeof(g_p2ClaimedLevel))) break;
                if (!a_intfc->ReadRecordData(&g_p2BonusHP, sizeof(g_p2BonusHP))) break;
                if (!a_intfc->ReadRecordData(&g_p2BonusMP, sizeof(g_p2BonusMP))) break;
                if (!a_intfc->ReadRecordData(&g_p2BonusSP, sizeof(g_p2BonusSP))) break;
                if (!a_intfc->ReadRecordData(&g_p2BonusCW, sizeof(g_p2BonusCW))) break;

                std::uint32_t numActors = 0;
                if (!a_intfc->ReadRecordData(&numActors, sizeof(numActors))) break;
                for (std::uint32_t a = 0; a < numActors && a < 16u; ++a) {
                    std::uint32_t rawActorID = 0, cnt = 0;
                    if (!a_intfc->ReadRecordData(&rawActorID, sizeof(rawActorID))) break;
                    if (!a_intfc->ReadRecordData(&cnt, sizeof(cnt))) break;
                    RE::FormID resActorID = 0;
                    const bool actorOk = a_intfc->ResolveFormID(rawActorID, resActorID);
                    for (std::uint32_t i = 0; i < cnt && i < 2048u; ++i) {
                        std::uint32_t rawPerkID = 0;
                        if (!a_intfc->ReadRecordData(&rawPerkID, sizeof(rawPerkID))) break;
                        RE::FormID resPerkID = 0;
                        if (actorOk && a_intfc->ResolveFormID(rawPerkID, resPerkID)) {
                            g_savedPerks[resActorID].push_back(resPerkID);
                        }
                    }
                }
                g_needReapplySaved.store(true, std::memory_order_relaxed);
            }
        }

        void ScanQuickPotions(RE::Actor* a_actor, std::array<QuickPotionInfo, 3>& out)
        {
            out = {};
            if (!a_actor) return;

            static bool s_tfChecked = false;
            static RE::BGSKeyword* s_kwFlaskHP = nullptr;
            static RE::BGSKeyword* s_kwFlaskMP = nullptr;
            static RE::BGSKeyword* s_kwFlaskSP = nullptr;
            if (!s_tfChecked) {
                s_tfChecked = true;
                if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                    s_kwFlaskHP = dh->LookupForm<RE::BGSKeyword>(0x800, "TrueFlasks.esp");
                    s_kwFlaskSP = dh->LookupForm<RE::BGSKeyword>(0x801, "TrueFlasks.esp");
                    s_kwFlaskMP = dh->LookupForm<RE::BGSKeyword>(0x802, "TrueFlasks.esp");
                }
            }

            std::array<float, 3> bestMag{ -1.0f, -1.0f, -1.0f };
            auto inv = a_actor->GetInventory([](RE::TESBoundObject& o) { return o.Is(RE::FormType::AlchemyItem); });
            for (const auto& [obj, data] : inv) {
                if (!obj || data.first <= 0) continue;
                auto* alch = obj->As<RE::AlchemyItem>();
                if (!alch || alch->IsPoison() || alch->IsFood()) continue;
                const char* nm = alch->GetName();
                if (!nm || !*nm) continue;

                int flaskBucket = -1;
                if (s_kwFlaskHP && alch->HasKeyword(s_kwFlaskHP))      flaskBucket = 0;
                else if (s_kwFlaskMP && alch->HasKeyword(s_kwFlaskMP)) flaskBucket = 1;
                else if (s_kwFlaskSP && alch->HasKeyword(s_kwFlaskSP)) flaskBucket = 2;
                else {
                    std::string low(nm);
                    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (low.find("flask of healing") != std::string::npos || low.find("healing flask") != std::string::npos) flaskBucket = 0;
                    else if (low.find("flask of magick") != std::string::npos || low.find("magicka flask") != std::string::npos) flaskBucket = 1;
                    else if (low.find("flask of vigor") != std::string::npos || low.find("stamina flask") != std::string::npos) flaskBucket = 2;
                }

                if (flaskBucket >= 0) {
                    if (out[flaskBucket].flaskFormID == 0) {
                        out[flaskBucket].flaskFormID = alch->GetFormID();
                        out[flaskBucket].flaskName = nm;
                    }
                    out[flaskBucket].totalCount += data.first;
                    continue;
                }

                int bucket = -1;
                float mag = 0.0f;
                for (auto* eff : alch->effects) {
                    if (!eff || !eff->baseEffect) continue;
                    auto* mgef = eff->baseEffect;
                    if (mgef->IsDetrimental()) continue;
                    const auto av = mgef->data.primaryAV;
                    const float m = eff->effectItem.magnitude;
                    if (av == RE::ActorValue::kHealth && m >= mag)       { bucket = 0; mag = m; }
                    else if (av == RE::ActorValue::kMagicka && m >= mag) { bucket = 1; mag = m; }
                    else if (av == RE::ActorValue::kStamina && m >= mag) { bucket = 2; mag = m; }
                }
                if (bucket < 0) continue;
                out[bucket].regularCount += data.first;
                out[bucket].totalCount += data.first;
                if (mag > bestMag[bucket]) {
                    bestMag[bucket] = mag;
                    out[bucket].bestFormID = alch->GetFormID();
                    out[bucket].bestName = nm;
                }
            }
        }

        void RefreshHudSnapshot(int a_pid, RE::Actor* a_actor, RE::Actor* a_partner, PlayerUIState& ps, HudSnap& out)
        {
            out = HudSnap{};
            if (!a_actor) return;
            out.valid = true;
            const char* nm = a_actor->GetDisplayFullName();
            out.actorName = (nm && *nm) ? nm : (a_pid == 0 ? "Player 1" : "Player 2");

            if (auto* avo = a_actor->AsActorValueOwner()) {
                out.hp = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kHealth));
                out.hpMax = (std::max)(1.0f, avo->GetPermanentActorValue(RE::ActorValue::kHealth) +
                    a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth));
                out.mp = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kMagicka));
                out.mpMax = (std::max)(1.0f, avo->GetPermanentActorValue(RE::ActorValue::kMagicka) +
                    a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagicka));
                out.sp = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kStamina));
                out.spMax = (std::max)(1.0f, avo->GetPermanentActorValue(RE::ActorValue::kStamina) +
                    a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kStamina));
                out.carry = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kInventoryWeight));
                out.carryMax = (std::max)(1.0f, avo->GetActorValue(RE::ActorValue::kCarryWeight));
                out.armorRating = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kDamageResist));
                out.resists[0] = avo->GetActorValue(RE::ActorValue::kResistFire);
                out.resists[1] = avo->GetActorValue(RE::ActorValue::kResistFrost);
                out.resists[2] = avo->GetActorValue(RE::ActorValue::kResistShock);
                out.resists[3] = avo->GetActorValue(RE::ActorValue::kResistMagic);
                out.resists[4] = avo->GetActorValue(RE::ActorValue::kPoisonResist);
            }

            out.gold = a_actor->GetGoldAmount();
            out.level = a_actor->GetLevel();

            if (a_pid == 0) {
                if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                    out.perkPoints = pc->GetGameStatsData().perkCount;
                    auto* sk = pc->GetInfoRuntimeData().skills;
                    out.pendingLevelUp = sk && sk->data && sk->data->levelThreshold > 0.0f && sk->CanLevelUp();
                }
            } else {
                out.perkPoints = ComputeP2AvailablePerkPoints(a_actor);
                if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                    std::scoped_lock lk(g_progMutex);
                    if (g_p2ClaimedLevel == 0) g_p2ClaimedLevel = pc->GetLevel();
                    out.pendingLevelUp = (pc->GetLevel() > g_p2ClaimedLevel);
                }
            }

            if (auto* eqR = a_actor->GetEquippedObject(false); eqR && eqR->GetName() && *eqR->GetName()) {
                out.rightHand = eqR->GetName();
            } else if (auto* spR = a_actor->GetActorRuntimeData().selectedSpells[RE::Actor::SlotTypes::kRightHand]; spR && spR->GetName()) {
                out.rightHand = spR->GetName();
            }
            if (auto* eqL = a_actor->GetEquippedObject(true); eqL && eqL->GetName() && *eqL->GetName()) {
                out.leftHand = eqL->GetName();
            } else if (auto* spL = a_actor->GetActorRuntimeData().selectedSpells[RE::Actor::SlotTypes::kLeftHand]; spL && spL->GetName()) {
                out.leftHand = spL->GetName();
            }
            if (auto* v = a_actor->GetActorRuntimeData().selectedPower; v && v->GetName() && *v->GetName()) {
                out.voice = v->GetName();
            }

            if (ps.menuDataDirty || (g_timeSec - ps.lastPotionScan) >= 0.35) {
                ScanQuickPotions(a_actor, ps.cachedPotions);
                ps.lastPotionScan = g_timeSec;
            }
            out.potions = ps.cachedPotions;

            if (a_partner && a_partner != a_actor) {
                const auto p0 = a_actor->GetPosition();
                const auto p1 = a_partner->GetPosition();
                const float dx = p1.x - p0.x;
                const float dy = p1.y - p0.y;
                const float distU = std::sqrt(dx * dx + dy * dy);
                out.hasPartner = true;
                out.partnerDistM = distU / 70.0f;
                out.partnerBearing = std::atan2(dx, dy);
            }

            if (auto* pl = RE::ProcessLists::GetSingleton()) {
                const auto myPos = a_actor->GetPosition();
                for (const auto& ah : pl->highActorHandles) {
                    if (out.hostileCount >= 8) break;
                    auto ptr = ah.get();
                    auto* other = ptr.get();
                    if (!other || other == a_actor || other == a_partner || other->IsDead()) continue;
                    if (!other->IsInCombat()) continue;
                    if (!other->IsHostileToActor(a_actor) && (!a_partner || !other->IsHostileToActor(a_partner))) continue;
                    const auto op = other->GetPosition();
                    const float dx = op.x - myPos.x;
                    const float dy = op.y - myPos.y;
                    if (dx * dx + dy * dy > 3200.0f * 3200.0f) continue;
                    out.hostileBearings[out.hostileCount++] = std::atan2(dx, dy);
                }
            }
        }

        const char* LockLevelLabel(RE::LOCK_LEVEL a_lvl)
        {
            switch (a_lvl) {
            case RE::LOCK_LEVEL::kVeryEasy:    return "Novice";
            case RE::LOCK_LEVEL::kEasy:        return "Apprentice";
            case RE::LOCK_LEVEL::kAverage:     return "Adept";
            case RE::LOCK_LEVEL::kHard:        return "Expert";
            case RE::LOCK_LEVEL::kVeryHard:    return "Master";
            case RE::LOCK_LEVEL::kRequiresKey: return "Key";
            default:                           return "Locked";
            }
        }

        void ClearQuickLootStateLocked(PlayerUIState& ps)
        {
            ps.qlActive = false;
            ps.qlTargetHandle = {};
            ps.qlTargetFormID = 0;
            ps.qlName.clear();
            ps.qlItems.clear();
            ps.qlLocked = false;
            ps.qlLockLabel.clear();
            ps.qlSteal = false;
            ps.qlIsCorpse = false;
            ps.qlATracking = false;
            ps.qlAHoldFired = false;
        }

        void RefreshQuickLootForPlayer(
            int            a_pid,
            RE::Actor*     a_actor,
            RE::Actor*     a_partner,
            float          a_camYaw,
            bool           a_partnerDowned,
            PlayerUIState& ps)
        {
            auto clear = [&]() { ClearQuickLootStateLocked(ps); };

            if (!a_actor || ps.open || a_partnerDowned || a_actor->IsDead() || a_actor->IsInKillMove() ||
                OuroborosCharCreator::Get().IsOpenForPlayer(a_pid)) {
                clear();
                return;
            }
            if (auto* ui = RE::UI::GetSingleton()) {
                const bool blocked =
                    ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::BarterMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::LockpickingMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::BookMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::MapMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::JournalMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME) ||
                    ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                if (blocked) {
                    clear();
                    return;
                }
            }

            const double now = SteadyNowSec();
            if (!ps.qlDirty && (now - ps.qlLastScanSec) < 0.12) {
                if (ps.qlActive) {
                    auto curRef = ps.qlTargetHandle.get();
                    if (!curRef || curRef->IsDeleted() || curRef->IsDisabled() ||
                        a_actor->GetPosition().GetDistance(curRef->GetPosition()) > 235.0f) {
                        clear();
                    }
                }
                return;
            }
            ps.qlLastScanSec = now;
            ps.qlDirty = false;

            auto* tes = RE::TES::GetSingleton();
            if (!tes) {
                clear();
                return;
            }

            const auto myPos = a_actor->GetPosition();
            auto* myCell = a_actor->GetParentCell();
            const float camFx = std::sin(a_camYaw), camFy = std::cos(a_camYaw);
            const float actYaw = a_actor->GetAngleZ();
            const float actFx = std::sin(actYaw), actFy = std::cos(actYaw);

            RE::TESObjectREFR* bestRef = nullptr;
            bool bestIsCorpse = false;
            float bestScore = 1e9f;
            float bestDist = 1e9f;
            float bestAlign = 0.0f;
            std::string bestName;

            tes->ForEachReferenceInRange(a_actor, 225.0f, [&](RE::TESObjectREFR* a_ref) {
                if (!a_ref || a_ref == a_actor || a_ref->IsDeleted() || a_ref->IsDisabled()) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                if (!a_ref->Is3DLoaded() || a_ref->IsActivationBlocked()) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                auto* refCell = a_ref->GetParentCell();
                if (myCell && refCell && myCell != refCell && (myCell->IsInteriorCell() || refCell->IsInteriorCell())) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }

                bool isCorpse = false;
                if (auto* oa = a_ref->As<RE::Actor>()) {
                    if (oa == a_actor || oa == a_partner || !oa->IsDead()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    isCorpse = true;
                } else {
                    auto* base = a_ref->GetBaseObject();
                    if (!base || !base->Is(RE::FormType::Container)) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                }

                const char* nm = a_ref->GetDisplayFullName();
                if (!nm || !*nm) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }

                const auto rp = a_ref->GetPosition();
                const float dz = rp.z - myPos.z;
                if (dz < -65.0f || dz > 145.0f) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }

                const float dx = rp.x - myPos.x;
                const float dy = rp.y - myPos.y;
                const float distXY = std::sqrt(dx * dx + dy * dy);
                if (distXY > 215.0f) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }

                float camDot = 1.0f, actDot = 1.0f;
                if (distXY > 6.0f) {
                    const float inv = 1.0f / distXY;
                    const float nx = dx * inv, ny = dy * inv;
                    camDot = nx * camFx + ny * camFy;
                    actDot = nx * actFx + ny * actFy;
                }
                const float align = (std::max)(camDot, actDot * 0.90f);
                const bool inCone = (align >= 0.45f && distXY <= 215.0f) || (distXY <= 90.0f && align >= 0.12f);
                if (!inCone) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }

                float score = distXY - align * 115.0f;
                if (ps.qlTargetFormID != 0 && a_ref->GetFormID() == ps.qlTargetFormID) {
                    score -= 32.0f; // hysteresis prevents flickering
                }
                if (score < bestScore) {
                    bestScore = score;
                    bestRef = a_ref;
                    bestIsCorpse = isCorpse;
                    bestDist = distXY;
                    bestAlign = align;
                    bestName = nm;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });

            // Yield to Talk / Load-Door / Loose-Item rollover prompts
            if (bestRef && a_pid >= 0 && a_pid <= 1) {
                const std::string lowName = ToLowerCopy(bestName);
                for (const auto& pl : g_prompts[a_pid]) {
                    if (pl.isRevive) continue;
                    const std::string low = ToLowerCopy(pl.text);
                    const bool isOtherInteract =
                        StartsWithCaseInsensitive(low, "talk ") ||
                        StartsWithCaseInsensitive(low, "speak ") ||
                        StartsWithCaseInsensitive(low, "pickpocket ") ||
                        StartsWithCaseInsensitive(low, "enter ") ||
                        StartsWithCaseInsensitive(low, "exit ") ||
                        StartsWithCaseInsensitive(low, "sit ") ||
                        StartsWithCaseInsensitive(low, "sleep ") ||
                        StartsWithCaseInsensitive(low, "use ") ||
                        StartsWithCaseInsensitive(low, "read ") ||
                        StartsWithCaseInsensitive(low, "pull ") ||
                        StartsWithCaseInsensitive(low, "push ") ||
                        StartsWithCaseInsensitive(low, "take ") ||
                        (StartsWithCaseInsensitive(low, "open ") && low.find(lowName) == std::string::npos);
                    if (isOtherInteract && !(bestDist < 85.0f && bestAlign > 0.85f)) {
                        bestRef = nullptr;
                        break;
                    }
                }
            }

            if (!bestRef) {
                clear();
                return;
            }

            const std::uint32_t newFid = bestRef->GetFormID();
            const std::uint32_t prevSelItemFid =
                (ps.qlTargetFormID == newFid && !ps.qlItems.empty())
                ? ps.qlItems[std::clamp(ps.qlSel, 0, static_cast<int>(ps.qlItems.size()) - 1)].formID
                : 0u;

            ps.qlLocked = bestRef->IsLocked();
            ps.qlLockLabel = ps.qlLocked ? LockLevelLabel(bestRef->GetLockLevel()) : "";
            ps.qlSteal = !bestIsCorpse && bestRef->IsCrimeToActivate();
            ps.qlIsCorpse = bestIsCorpse;
            ps.qlName = std::move(bestName);
            ps.qlTargetHandle = bestRef->CreateRefHandle();
            ps.qlTargetFormID = newFid;

            if (ps.qlLocked) {
                ps.qlItems.clear();
                ps.qlSel = 0;
                ps.qlFirst = 0;
                ps.qlActive = true;
                return;
            }

            PopulateItemListFromActorOrRef(bestRef, nullptr, ps.qlItems);
            std::sort(ps.qlItems.begin(), ps.qlItems.end(), [](const ItemSnap& a, const ItemSnap& b) {
                auto tier = [](const ItemSnap& it) -> int {
                    if (it.formID == 0x0000000Fu || it.formID == 0x0000000Au) return 0; // Gold & Lockpicks
                    if (it.isQuest) return 1;
                    if (it.isEnchanted || it.isPotion) return 2;
                    return 3;
                };
                const int ta = tier(a), tb = tier(b);
                if (ta != tb) return ta < tb;
                if (a.value != b.value) return a.value > b.value;
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
            });

            if (bestIsCorpse && ps.qlItems.empty()) {
                clear();
                return;
            }

            int restoredSel = 0;
            if (prevSelItemFid != 0u) {
                for (int i = 0; i < static_cast<int>(ps.qlItems.size()); ++i) {
                    if (ps.qlItems[i].formID == prevSelItemFid) {
                        restoredSel = i;
                        break;
                    }
                }
            }
            ps.qlSel = ps.qlItems.empty() ? 0 : std::clamp(restoredSel, 0, static_cast<int>(ps.qlItems.size()) - 1);
            if (prevSelItemFid == 0u) ps.qlFirst = 0;
            ps.qlActive = true;
        }

        void RefreshMenuSnapshots(int a_pid, RE::Actor* a_actor, PlayerUIState& ps)
        {
            if (!a_actor) return;

            // 1. Inventory
            PopulateItemListFromActorOrRef(a_actor, a_actor, ps.items);

            // 2. Container (if open)
            if (ps.containerHandle) {
                if (auto cRef = ps.containerHandle.get()) {
                    const char* nm = cRef->GetDisplayFullName();
                    ps.containerName = (nm && *nm) ? nm : (ps.containerIsGift ? "Transfer" : "Container");
                    PopulateItemListFromActorOrRef(cRef.get(), nullptr, ps.containerItems);
                } else {
                    ps.containerHandle = {};
                    ps.containerItems.clear();
                    if (ps.tab == MenuTab::kLoot) ps.tab = MenuTab::kInventory;
                }
            } else {
                ps.containerItems.clear();
            }

            // 3. Spells & Shouts (Full Ouroboros Magic Menu Metadata for both P1 & P2!)
            ps.spells.clear();
            auto* spL = a_actor->GetActorRuntimeData().selectedSpells[RE::Actor::SlotTypes::kLeftHand];
            auto* spR = a_actor->GetActorRuntimeData().selectedSpells[RE::Actor::SlotTypes::kRightHand];
            auto* eqLObj = a_actor->GetEquippedObject(true);
            auto* eqRObj = a_actor->GetEquippedObject(false);
            auto* spV = a_actor->GetActorRuntimeData().selectedPower;

            auto* defMgr = RE::BGSDefaultObjectManager::GetSingleton();
            auto* slotEither = defMgr ? defMgr->GetObject<RE::BGSEquipSlot>(RE::DEFAULT_OBJECT::kEitherHandEquip) : nullptr;
            auto* slotLDef   = defMgr ? defMgr->GetObject<RE::BGSEquipSlot>(RE::DEFAULT_OBJECT::kLeftHandEquip)   : nullptr;
            auto* slotRDef   = defMgr ? defMgr->GetObject<RE::BGSEquipSlot>(RE::DEFAULT_OBJECT::kRightHandEquip)  : nullptr;

            auto formatSpellDesc = [](RE::SpellItem* sp) -> std::string {
                if (!sp) return {};
                RE::BSString bs;
                sp->GetDescription(bs, sp);
                if (bs.c_str() && *bs.c_str()) return bs.c_str();
                std::string text;
                for (auto* eff : sp->effects) {
                    if (!eff || !eff->baseEffect) continue;
                    auto* setting = eff->baseEffect;
                    if (setting->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
                    const char* raw = setting->magicItemDescription.c_str();
                    std::string line = (raw && *raw) ? raw : (setting->GetName() ? setting->GetName() : "");
                    char num[48];
                    std::snprintf(num, sizeof(num), "%.0f", std::fabs(eff->GetMagnitude()));
                    ReplaceAllInPlace(line, "<mag>", num);
                    std::snprintf(num, sizeof(num), "%u", eff->GetDuration());
                    ReplaceAllInPlace(line, "<dur>", num);
                    std::snprintf(num, sizeof(num), "%u", eff->GetArea());
                    ReplaceAllInPlace(line, "<area>", num);
                    std::string cleaned;
                    cleaned.reserve(line.size());
                    for (char ch : line) {
                        if (ch != '<' && ch != '>') cleaned.push_back(ch);
                    }
                    cleaned = TrimCopy(cleaned);
                    if (!cleaned.empty() && text.find(cleaned) == std::string::npos) {
                        if (!text.empty()) text += "\n";
                        text += cleaned;
                    }
                }
                return text;
            };

            std::unordered_set<std::uint32_t> seenSp;
            auto addSpell = [&](RE::SpellItem* sp) {
                if (!sp || !seenSp.insert(sp->GetFormID()).second) return;
                using ST = RE::MagicSystem::SpellType;
                const auto st = sp->GetSpellType();
                if (st != ST::kSpell && st != ST::kPower && st != ST::kLesserPower && st != ST::kVoicePower) return;
                const char* nm = sp->GetName();
                if (!nm || !*nm) return;

                SpellSnap ss{};
                ss.formID = sp->GetFormID();
                ss.name = nm;
                ss.cost = sp->CalculateMagickaCost(a_actor);
                ss.isConcentration = (sp->GetCastingType() == RE::MagicSystem::CastingType::kConcentration);
                ss.isVoice = (st == ST::kPower || st == ST::kLesserPower || st == ST::kVoicePower);

                if (ss.isVoice) {
                    ss.school = SpellSchool::kPowers;
                    ss.rankName = "Power";
                    ss.hands = SpellHands::kAuthored;
                } else {
                    switch (sp->GetAssociatedSkill()) {
                    case RE::ActorValue::kAlteration:  ss.school = SpellSchool::kAlteration;  break;
                    case RE::ActorValue::kConjuration: ss.school = SpellSchool::kConjuration; break;
                    case RE::ActorValue::kDestruction: ss.school = SpellSchool::kDestruction; break;
                    case RE::ActorValue::kIllusion:    ss.school = SpellSchool::kIllusion;    break;
                    case RE::ActorValue::kRestoration: ss.school = SpellSchool::kRestoration; break;
                    default:                           ss.school = SpellSchool::kAll;         break;
                    }
                    int minSkill = 0;
                    if (auto* ce = sp->GetCostliestEffectItem(); ce && ce->baseEffect) {
                        minSkill = ce->baseEffect->GetMinimumSkillLevel();
                    }
                    ss.rankName = (minSkill >= 100) ? "Master"
                                : (minSkill >= 75)  ? "Expert"
                                : (minSkill >= 50)  ? "Adept"
                                : (minSkill >= 25)  ? "Apprentice"
                                                    : "Novice";

                    auto* slot = sp->GetEquipSlot();
                    if (sp->IsTwoHanded() && slot)         ss.hands = SpellHands::kBoth;
                    else if (!slot)                        ss.hands = SpellHands::kAuthored;
                    else if (slot == slotEither)           ss.hands = SpellHands::kEither;
                    else if (slot == slotLDef)             ss.hands = SpellHands::kLeft;
                    else if (slot == slotRDef)             ss.hands = SpellHands::kRight;
                    else                                   ss.hands = SpellHands::kAuthored;
                }

                RE::Effect* singleEff = nullptr;
                for (auto* eff : sp->effects) {
                    if (!eff || !eff->baseEffect) continue;
                    if (eff->baseEffect->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
                    const unsigned int d = eff->GetDuration();
                    if (ss.effectCount > 0 && ss.durationSec != d) ss.sameDuration = false;
                    if (ss.effectCount == 0) ss.durationSec = d;
                    singleEff = eff;
                    ++ss.effectCount;
                }
                if (ss.effectCount == 1 && singleEff) {
                    const float mag = singleEff->GetMagnitude();
                    if (std::isfinite(mag) && std::fabs(mag) > 0.001f) {
                        ss.baseStrength = std::fabs(mag);
                    }
                }
                ss.desc = formatSpellDesc(sp);

                ss.eqLeft  = (spL && spL->GetFormID() == ss.formID) || (eqLObj && eqLObj->GetFormID() == ss.formID);
                ss.eqRight = (spR && spR->GetFormID() == ss.formID) || (eqRObj && eqRObj->GetFormID() == ss.formID);
                ss.eqVoice = (spV && spV->GetFormID() == ss.formID);
                ps.spells.push_back(std::move(ss));
            };

            struct LocalSpellVisitor final : RE::Actor::ForEachSpellVisitor
            {
                decltype(addSpell)& fn;
                explicit LocalSpellVisitor(decltype(addSpell)& f) : fn(f) {}
                RE::BSContainer::ForEachResult Visit(RE::SpellItem* a_sp) override
                {
                    fn(a_sp);
                    return RE::BSContainer::ForEachResult::kContinue;
                }
            } localVisitor(addSpell);
            a_actor->VisitSpells(localVisitor);
            for (auto* sp : a_actor->GetActorRuntimeData().addedSpells) addSpell(sp);
            if (auto* base = a_actor->GetActorBase()) {
                if (auto* sl = base->GetSpellList(); sl && sl->spells) {
                    for (std::uint32_t i = 0; i < sl->numSpells; ++i) addSpell(sl->spells[i]);
                }
            }
            if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                for (auto* sh : dh->GetFormArray<RE::TESShout>()) {
                    if (!sh || !a_actor->HasShout(sh)) continue;
                    const char* sn = sh->GetName();
                    if (!sn || !*sn) continue;
                    SpellSnap ss{};
                    ss.formID = sh->GetFormID();
                    ss.name = sn;
                    ss.rankName = "Shout";
                    ss.hands = SpellHands::kAuthored;
                    ss.isShout = true;
                    ss.isVoice = true;
                    ss.school = SpellSchool::kShouts;
                    RE::BSString d;
                    sh->GetDescription(d, sh);
                    if (d.c_str() && *d.c_str()) ss.desc = d.c_str();
                    ss.eqVoice = (spV && spV->GetFormID() == ss.formID);
                    ps.spells.push_back(std::move(ss));
                }
            }
            std::sort(ps.spells.begin(), ps.spells.end(), [](const SpellSnap& a, const SpellSnap& b) {
                const bool ae = a.eqLeft || a.eqRight || a.eqVoice;
                const bool be = b.eqLeft || b.eqRight || b.eqVoice;
                if (ae != be) return ae > be;
                if (a.school != b.school) return static_cast<int>(a.school) < static_cast<int>(b.school);
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
            });

            // 4. Skills & 18 Constellations
            auto* avo = a_actor->AsActorValueOwner();
            auto* pc = (a_pid == 0) ? RE::PlayerCharacter::GetSingleton() : nullptr;
            const auto perkPts = (a_pid == 0)
                ? (pc ? pc->GetGameStatsData().perkCount : 0u)
                : ComputeP2AvailablePerkPoints(a_actor);
            for (int sk = 0; sk < 18; ++sk) {
                auto& tr = ps.trees[sk];
                tr.level = avo ? avo->GetBaseActorValue(kSkills[sk]) : 15.0f;
                tr.xpFrac = 0.0f;
                if (pc && pc->GetInfoRuntimeData().skills && pc->GetInfoRuntimeData().skills->data) {
                    const auto& sd = pc->GetInfoRuntimeData().skills->data->skills[sk];
                    if (sd.levelThreshold > 0.0f) tr.xpFrac = std::clamp(sd.xp / sd.levelThreshold, 0.0f, 1.0f);
                }
                tr.nodes.clear();
                tr.desc.clear();
                auto* info = RE::ActorValueList::GetActorValueInfo(kSkills[sk]);
                if (!info || !info->perkTree) continue;
                {
                    RE::BSString skDesc;
                    info->GetDescription(skDesc, info);
                    if (skDesc.c_str() && *skDesc.c_str()) tr.desc = skDesc.c_str();
                }

                std::vector<RE::BGSSkillPerkTreeNode*> rawNodes;
                std::unordered_set<RE::BGSSkillPerkTreeNode*> seenN;
                std::vector<RE::BGSSkillPerkTreeNode*> stack{ info->perkTree };
                while (!stack.empty()) {
                    auto* nd = stack.back(); stack.pop_back();
                    if (!nd || seenN.size() >= 512 || !seenN.insert(nd).second) continue;
                    if (nd->perk) rawNodes.push_back(nd);
                    for (auto* ch : nd->children) if (ch) stack.push_back(ch);
                }
                std::unordered_map<RE::BGSSkillPerkTreeNode*, int> idxMap;
                for (int i = 0; i < static_cast<int>(rawNodes.size()); ++i) idxMap[rawNodes[i]] = i;

                tr.nodes.reserve(rawNodes.size());
                for (auto* rn : rawNodes) {
                    auto* base = rn->perk;
                    auto* next = PerkNextRank(a_actor, base);
                    auto* shown = next ? next : base;
                    PerkStarSnap pn{};
                    pn.baseID = base->GetFormID();
                    pn.nextID = next ? next->GetFormID() : 0;
                    pn.name = (shown && shown->GetName() && *shown->GetName()) ? shown->GetName() : "Perk";
                    if (shown) {
                        RE::BSString d;
                        shown->GetDescription(d, shown);
                        if (d.c_str() && *d.c_str()) pn.desc = d.c_str();
                    }
                    // AVIF grid/offset axes are stored negated relative to screen coordinates (+x right, +y down)
                    const float ax = -static_cast<float>(static_cast<std::int32_t>(rn->perkGridX)) - rn->horizontalPosition;
                    const float ay = -static_cast<float>(static_cast<std::int32_t>(rn->perkGridY)) - rn->verticalPosition;
                    pn.x = std::isfinite(ax) ? ax : 0.0f;
                    pn.y = std::isfinite(ay) ? ay : 0.0f;
                    pn.ownedRanks = PerkOwnedRanks(a_actor, base);
                    pn.maxRanks = PerkRankCount(base);
                    pn.canUnlock = next && (perkPts > 0) && next->perkConditions.IsTrue(a_actor, a_actor);
                    for (auto* ch : rn->children) {
                        if (auto it = idxMap.find(ch); it != idxMap.end()) pn.children.push_back(it->second);
                    }
                    tr.nodes.push_back(std::move(pn));
                }
            }

            // 5. Active Effects
            ps.effects.clear();
            if (auto* mt = a_actor->AsMagicTarget()) {
                if (auto* list = mt->GetActiveEffectList()) {
                    for (auto* ae : *list) {
                        if (!ae || !ae->effect || !ae->effect->baseEffect) continue;
                        if (ae->flags.any(RE::ActiveEffect::Flag::kInactive)) continue;
                        auto* mgef = ae->effect->baseEffect;
                        if (mgef->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHideInUI)) continue;
                        const char* nm = mgef->GetName();
                        if (!nm || !*nm) continue;
                        EffectSnap es{};
                        es.name = nm;
                        es.duration = ae->duration;
                        es.remaining = (std::max)(0.0f, ae->duration - ae->elapsedSeconds);
                        es.permanent = (ae->duration <= 0.0f);
                        es.harmful = mgef->IsDetrimental();
                        if (ae->spell && ae->spell->GetName() && *ae->spell->GetName()) {
                            es.desc = std::string("Source: ") + ae->spell->GetName();
                        }
                        ps.effects.push_back(std::move(es));
                    }
                }
            }
            ps.menuDataDirty = false;
        }

        // ---- Execute Mutating Actions Safely on Skyrim Main Thread ----------
        void DispatchQueuedActions()
        {
            std::vector<QueuedAction> batch;
            {
                std::scoped_lock lk(g_actMutex);
                if (g_actions.empty()) return;
                batch.swap(g_actions);
            }
            auto* tasks = SKSE::GetTaskInterface();
            if (!tasks) return;

            tasks->AddTask([batch = std::move(batch)]() {
                auto* em = RE::ActorEquipManager::GetSingleton();
                auto* slotRight = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F42);
                auto* slotLeft  = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00013F43);
                auto* slotVoice = RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x00025BEE);

                for (const auto& act : batch) {
                    auto* actor = GetActorByPID(act.pid);
                    auto* partner = GetActorByPID(1 - act.pid);
                    if (!actor || !em) continue;

                    std::string toast;
                    switch (act.kind) {
                    case ActionKind::kEquipOrUse:
                    case ActionKind::kEquipLeft: {
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!obj) break;
                        if (auto* book = obj->As<RE::TESObjectBOOK>(); book && book->TeachesSpell() && book->GetSpell()) {
                            auto* sp = book->GetSpell();
                            if (!actor->HasSpell(sp)) {
                                actor->AddSpell(sp);
                                actor->RemoveItem(obj, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                                toast = std::string("Learned ") + (sp->GetName() ? sp->GetName() : "Spell");
                            } else {
                                toast = "Spell already known";
                            }
                            break;
                        }
                        if (obj->Is(RE::FormType::AlchemyItem) || obj->Is(RE::FormType::Ingredient)) {
                            em->EquipObject(actor, obj, FindFirstExtraList(actor, obj), 1, nullptr, false, false, true, false);
                            toast = std::string("Used ") + (obj->GetName() ? obj->GetName() : "Item");
                            break;
                        }
                        const bool wantLeft = (act.kind == ActionKind::kEquipLeft);
                        auto* eqR = actor->GetEquippedObject(false);
                        auto* eqL = actor->GetEquippedObject(true);
                        bool wornHere = (wantLeft && eqL && eqL->GetFormID() == act.formID) ||
                                        (!wantLeft && eqR && eqR->GetFormID() == act.formID);
                        if (!wornHere && (obj->Is(RE::FormType::Armor) || obj->Is(RE::FormType::Ammo))) {
                            auto inv = actor->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                            for (const auto& [o2, d2] : inv) if (d2.second && d2.second->IsWorn()) wornHere = true;
                        }
                        RE::BGSEquipSlot* slot = nullptr;
                        if (auto* w = obj->As<RE::TESObjectWEAP>()) {
                            const bool twoH = w->IsTwoHandedSword() || w->IsTwoHandedAxe() || w->IsBow() || w->IsCrossbow() || w->IsStaff();
                            if (!twoH) slot = wantLeft ? slotLeft : slotRight;
                        }
                        std::uint32_t qty = 1;
                        if (obj->Is(RE::FormType::Ammo)) {
                            auto inv = actor->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                            for (const auto& [o2, d2] : inv) qty = static_cast<std::uint32_t>((std::max)(1, d2.first));
                        }
                        auto* xl = FindFirstExtraList(actor, obj);
                        if (wornHere) em->UnequipObject(actor, obj, xl, qty, slot, false, false, true, false);
                        else          em->EquipObject(actor, obj, xl, qty, slot, false, false, true, false);
                        break;
                    }
                    case ActionKind::kGiveToPartner: {
                        if (!partner) break;
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!obj) break;
                        int owned = 0; bool quest = false;
                        auto inv = actor->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                        for (const auto& [o2, d2] : inv) { owned = d2.first; if (d2.second) quest = d2.second->IsQuestObject(); }
                        if (owned <= 0 || quest) { toast = quest ? "Cannot send quest item" : "Unavailable"; break; }
                        const int qty = obj->Is(RE::FormType::Ammo) ? (std::min)(owned, 20) : 1;
                        actor->RemoveItem(obj, qty, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, partner);
                        toast = std::string("Sent ") + (obj->GetName() ? obj->GetName() : "Item") + (act.pid == 0 ? " -> P2" : " -> P1");
                        break;
                    }
                    case ActionKind::kDropOne: {
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!obj) break;
                        int owned = 0; bool quest = false;
                        auto inv = actor->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                        for (const auto& [o2, d2] : inv) { owned = d2.first; if (d2.second) quest = d2.second->IsQuestObject(); }
                        if (owned > 0 && !quest) {
                            actor->RemoveItem(obj, 1, RE::ITEM_REMOVE_REASON::kDropping, nullptr, nullptr);
                            toast = std::string("Dropped ") + (obj->GetName() ? obj->GetName() : "Item");
                        }
                        break;
                    }
                    case ActionKind::kLootTakeOne:
                    case ActionKind::kLootTakeAndEquip: {
                        RE::ObjectRefHandle ch;
                        {
                            std::scoped_lock lk(g_uiMutex);
                            ch = g_players[act.pid].containerHandle;
                        }
                        auto cRef = ch.get();
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!cRef || !obj) break;
                        int avail = 0;
                        auto inv = cRef->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                        for (const auto& [o2, d2] : inv) avail = d2.first;
                        if (avail <= 0) break;
                        const int qty = (obj->Is(RE::FormType::Ammo) || obj->GetFormID() == 0x0000000F) ? avail : 1;
                        cRef->RemoveItem(obj, qty, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, actor);
                        actor->PlayPickUpSound(obj, true, false);
                        if (act.kind == ActionKind::kLootTakeAndEquip) {
                            em->EquipObject(actor, obj, FindFirstExtraList(actor, obj), 1, nullptr, false, false, true, false);
                            toast = std::string("Equipped ") + (obj->GetName() ? obj->GetName() : "Item");
                        } else {
                            toast = std::string("Took ") + (obj->GetName() ? obj->GetName() : "Item");
                        }
                        break;
                    }
                    case ActionKind::kLootTakeAll: {
                        RE::ObjectRefHandle ch;
                        {
                            std::scoped_lock lk(g_uiMutex);
                            ch = g_players[act.pid].containerHandle;
                        }
                        auto cRef = ch.get();
                        if (!cRef) break;
                        int moved = 0;
                        auto inv = cRef->GetInventory();
                        for (const auto& [obj, data] : inv) {
                            if (!obj || data.first <= 0) continue;
                            cRef->RemoveItem(obj, data.first, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, actor);
                            ++moved;
                        }
                        toast = (moved > 0) ? "Looted All" : "Container Empty";
                        break;
                    }
                    case ActionKind::kStoreItem: {
                        RE::ObjectRefHandle ch;
                        {
                            std::scoped_lock lk(g_uiMutex);
                            ch = g_players[act.pid].containerHandle;
                        }
                        auto cRef = ch.get();
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!cRef || !obj) break;
                        int owned = 0; bool quest = false;
                        auto inv = actor->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                        for (const auto& [o2, d2] : inv) { owned = d2.first; if (d2.second) quest = d2.second->IsQuestObject(); }
                        if (owned <= 0 || quest) { toast = quest ? "Quest Item" : "Unavailable"; break; }
                        const int qty = (act.arg != 0) ? owned : 1;
                        actor->RemoveItem(obj, qty, RE::ITEM_REMOVE_REASON::kStoreInContainer, nullptr, cRef.get());
                        toast = std::string("Stored ") + (obj->GetName() ? obj->GetName() : "Item");
                        break;
                    }
                    case ActionKind::kQuickLootTakeOne: {
                        RE::ObjectRefHandle ch;
                        {
                            std::scoped_lock lk(g_uiMutex);
                            ch = g_players[act.pid].qlTargetHandle;
                        }
                        auto cRef = ch.get();
                        auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(act.formID);
                        if (!cRef || !obj || cRef->IsLocked()) break;
                        int avail = 0;
                        auto inv = cRef->GetInventory([&](RE::TESBoundObject& o) { return &o == obj; });
                        for (const auto& [o2, d2] : inv) avail = d2.first;
                        if (avail <= 0) {
                            std::scoped_lock lk(g_uiMutex);
                            g_players[0].qlDirty = true;
                            g_players[1].qlDirty = true;
                            break;
                        }
                        const auto reason = (act.arg != 0) ? RE::ITEM_REMOVE_REASON::kSteal : RE::ITEM_REMOVE_REASON::kStoreInContainer;
                        cRef->RemoveItem(obj, avail, reason, nullptr, actor);
                        actor->PlayPickUpSound(obj, true, false);
                        {
                            std::scoped_lock lk(g_uiMutex);
                            g_players[0].qlDirty = true;
                            g_players[1].qlDirty = true;
                            g_players[act.pid].menuDataDirty = true;
                        }
                        const char* nm = obj->GetName() ? obj->GetName() : "Item";
                        if (act.arg != 0) {
                            toast = (avail > 1) ? ("Stole " + std::to_string(avail) + " " + nm) : (std::string("Stole ") + nm);
                        } else {
                            toast = (avail > 1) ? ("+" + std::to_string(avail) + " " + nm) : (std::string("+ ") + nm);
                        }
                        break;
                    }
                    case ActionKind::kQuickLootTakeAll: {
                        RE::ObjectRefHandle ch;
                        {
                            std::scoped_lock lk(g_uiMutex);
                            ch = g_players[act.pid].qlTargetHandle;
                        }
                        auto cRef = ch.get();
                        if (!cRef || cRef->IsLocked()) break;
                        const auto reason = (act.arg != 0) ? RE::ITEM_REMOVE_REASON::kSteal : RE::ITEM_REMOVE_REASON::kStoreInContainer;
                        int moved = 0;
                        auto inv = cRef->GetInventory();
                        for (const auto& [obj, data] : inv) {
                            if (!obj || data.first <= 0) continue;
                            const char* nm = obj->GetName();
                            if (!nm || !*nm) continue;
                            if (auto* armo = obj->As<RE::TESObjectARMO>(); armo && !armo->GetPlayable()) continue;
                            if (auto* weap = obj->As<RE::TESObjectWEAP>(); weap && !weap->GetPlayable()) continue;
                            cRef->RemoveItem(obj, data.first, reason, nullptr, actor);
                            ++moved;
                        }
                        if (moved > 0) RE::PlaySound("UIMenuOK");
                        {
                            std::scoped_lock lk(g_uiMutex);
                            g_players[0].qlDirty = true;
                            g_players[1].qlDirty = true;
                            g_players[act.pid].menuDataDirty = true;
                        }
                        toast = (moved > 0)
                            ? ((act.arg != 0 ? std::string("Stole All (") : std::string("Looted All (")) + std::to_string(moved) + ")")
                            : "Container Empty";
                        break;
                    }
                    case ActionKind::kEquipSpellRight:
                    case ActionKind::kEquipSpellLeft:
                    case ActionKind::kEquipSpellBoth: {
                        auto* form = RE::TESForm::LookupByID(act.formID);
                        if (!form) break;
                        if (auto* sh = form->As<RE::TESShout>()) {
                            em->EquipShout(actor, sh);
                            RE::PlaySound("UIMenuOK");
                            toast = std::string("Equipped Shout: ") + (sh->GetName() ? sh->GetName() : "Shout");
                        } else if (auto* sp = form->As<RE::SpellItem>()) {
                            using ST = RE::MagicSystem::SpellType;
                            const auto st = sp->GetSpellType();
                            const bool voiceSlot = (st == ST::kPower || st == ST::kLesserPower || st == ST::kVoicePower);
                            if (voiceSlot) {
                                em->EquipSpell(actor, sp, slotVoice ? slotVoice : sp->GetEquipSlot());
                                RE::PlaySound("UIMenuOK");
                                toast = std::string("Equipped Power: ") + (sp->GetName() ? sp->GetName() : "Power");
                            } else if (sp->IsTwoHanded() && sp->GetEquipSlot()) {
                                em->EquipSpell(actor, sp, sp->GetEquipSlot());
                                RE::PlaySound("UIMenuOK");
                                toast = std::string("Equipped ") + (sp->GetName() ? sp->GetName() : "Spell");
                            } else if (act.kind == ActionKind::kEquipSpellBoth) {
                                if (slotLeft)  em->EquipSpell(actor, sp, slotLeft);
                                if (slotRight) em->EquipSpell(actor, sp, slotRight);
                                RE::PlaySound("UIMenuOK");
                                toast = std::string("Equipped ") + (sp->GetName() ? sp->GetName() : "Spell") + " (Both Hands)";
                            } else {
                                auto* ownSlot = sp->GetEquipSlot();
                                auto* defSlot = (act.kind == ActionKind::kEquipSpellLeft) ? slotLeft : slotRight;
                                auto* targetSlot = (ownSlot && ownSlot->GetFormID() == 0x00013F45) ? ownSlot : defSlot;
                                if (ownSlot && (ownSlot == slotLeft || ownSlot == slotRight)) {
                                    targetSlot = ownSlot;
                                }
                                if (targetSlot) {
                                    em->EquipSpell(actor, sp, targetSlot);
                                    RE::PlaySound("UIMenuOK");
                                }
                            }
                        }
                        break;
                    }
                    case ActionKind::kUnlockPerk: {
                        auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(act.formID);
                        if (!perk || actor->HasPerk(perk)) break;
                        if (!perk->perkConditions.IsTrue(actor, actor)) {
                            toast = "Requirements not met";
                            break;
                        }
                        if (act.pid == 0) {
                            auto* pc = RE::PlayerCharacter::GetSingleton();
                            if (pc && pc->GetGameStatsData().perkCount > 0 && GrantPerkToActor(pc, perk)) {
                                pc->GetGameStatsData().perkCount -= 1;
                                RecordSavedPerkForActor(pc->GetFormID(), perk->GetFormID());
                                {
                                    std::scoped_lock lk(g_uiMutex);
                                    g_players[0].unlockPulsePerk = act.auxID;
                                    g_players[0].unlockPulseAt   = g_timeSec;
                                }
                                toast = std::string("Unlocked ") + (perk->GetName() ? perk->GetName() : "Perk");
                            }
                        } else {
                            const auto avail = ComputeP2AvailablePerkPoints(actor);
                            if (avail > 0 && GrantPerkToActor(actor, perk)) {
                                RecordSavedPerkForActor(actor->GetFormID(), perk->GetFormID());
                                {
                                    std::scoped_lock lk(g_uiMutex);
                                    g_players[1].unlockPulsePerk = act.auxID;
                                    g_players[1].unlockPulseAt   = g_timeSec;
                                }
                                toast = std::string("Unlocked ") + (perk->GetName() ? perk->GetName() : "Perk");
                            } else if (avail == 0) {
                                toast = "No P2 Perk Points";
                            }
                        }
                        break;
                    }
                    case ActionKind::kClaimLevelUp: {
                        constexpr RE::ActorValue avs[3] = {
                            RE::ActorValue::kHealth, RE::ActorValue::kMagicka, RE::ActorValue::kStamina };
                        const int ch = std::clamp(act.arg, 0, 2);
                        auto* gs = RE::GameSettingCollection::GetSingleton();
                        const float gain = (gs && gs->GetSetting("iAVDhmsLevelUp")) ? static_cast<float>(gs->GetSetting("iAVDhmsLevelUp")->GetInteger()) : 10.0f;
                        const float cw = (ch == 2 && gs && gs->GetSetting("fLevelUpCarryWeightMod")) ? gs->GetSetting("fLevelUpCarryWeightMod")->GetFloat() : 0.0f;

                        if (act.pid == 0) {
                            auto* pc = RE::PlayerCharacter::GetSingleton();
                            auto* sk = pc ? pc->GetInfoRuntimeData().skills : nullptr;
                            if (pc && sk && sk->data && sk->CanLevelUp()) {
                                if (auto* avo = pc->AsActorValueOwner()) {
                                    avo->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, avs[ch], gain);
                                    if (cw > 0.0f) avo->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kCarryWeight, cw);
                                }
                                sk->AdvanceLevel(false);
                                toast = std::string("Level Up! +") + (ch == 0 ? "Health" : (ch == 1 ? "Magicka" : "Stamina"));
                            }
                        } else {
                            auto* pc = RE::PlayerCharacter::GetSingleton();
                            bool canClaim = false;
                            {
                                std::scoped_lock lk(g_progMutex);
                                if (pc && g_p2ClaimedLevel > 0 && pc->GetLevel() > g_p2ClaimedLevel) {
                                    ++g_p2ClaimedLevel;
                                    if (ch == 0) g_p2BonusHP += gain;
                                    else if (ch == 1) g_p2BonusMP += gain;
                                    else { g_p2BonusSP += gain; g_p2BonusCW += cw; }
                                    canClaim = true;
                                }
                            }
                            if (canClaim) {
                                if (auto* avo = actor->AsActorValueOwner()) {
                                    avo->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, avs[ch], gain);
                                    if (cw > 0.0f) avo->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kCarryWeight, cw);
                                }
                                toast = std::string("P2 Level Up! +") + (ch == 0 ? "Health" : (ch == 1 ? "Magicka" : "Stamina"));
                            }
                        }
                        break;
                    }
                    case ActionKind::kOpenP2Stats: {
                        if (auto* uiTasks = SKSE::GetTaskInterface()) {
                            uiTasks->AddUITask([]() {
                                EnsureApi();
                                if (g_api3 && g_api1 && g_api1->IsSessionActive()) {
                                    g_api3->RequestMenuControl(1, RE::StatsMenu::MENU_NAME, RE::ObjectRefHandle{});
                                }
                                if (auto* mq = RE::UIMessageQueue::GetSingleton()) {
                                    mq->AddMessage(RE::StatsMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                                }
                            });
                        }
                        break;
                    }
                    case ActionKind::kOpenMap: {
                        const int mapPid = act.pid;
                        if (auto* uiTasks = SKSE::GetTaskInterface()) {
                            uiTasks->AddUITask([mapPid]() {
                                EnsureApi();
                                if (g_api3 && g_api1 && g_api1->IsSessionActive()) {
                                    g_api3->RequestMenuControl(mapPid, RE::MapMenu::MENU_NAME, RE::ObjectRefHandle{});
                                }
                                if (auto* mq = RE::UIMessageQueue::GetSingleton()) {
                                    mq->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                                }
                            });
                        }
                        break;
                    }
                    case ActionKind::kOpenJournal: {
                        if (auto* uiTasks = SKSE::GetTaskInterface()) {
                            uiTasks->AddUITask([]() {
                                if (auto* mq = RE::UIMessageQueue::GetSingleton()) {
                                    mq->AddMessage(RE::JournalMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                                }
                            });
                        }
                        break;
                    }
                    case ActionKind::kTeleportToPartner: {
                        if (partner && partner != actor) {
                            actor->MoveTo(partner);
                            g_camResetReq[act.pid].store(true, std::memory_order_relaxed);
                            toast = std::string("Teleported to ") + (act.pid == 0 ? "P2" : "P1");
                        }
                        break;
                    }
                    case ActionKind::kDrinkQuickPotion: {
                        // SAFE path for BOTH TrueFlasks NG and regular potions:
                        // Never call actor->DrinkPotion() directly (crashes in AE 1.6.1170 on TrueFlasksNG!).
                        // ActorEquipManager::EquipObject() invokes Skyrim's native potion consumption + TrueFlasksNG safely!
                        const int bucket = std::clamp(act.arg, 0, 2);
                        std::array<QuickPotionInfo, 3> livePots{};
                        ScanQuickPotions(actor, livePots);
                        const auto& pInfo = livePots[bucket];
                        bool drank = false;

                        if (pInfo.flaskFormID != 0) {
                            if (auto* flaskObj = RE::TESForm::LookupByID<RE::TESBoundObject>(pInfo.flaskFormID)) {
                                const std::size_t effBefore = CountActiveEffects(actor);
                                em->EquipObject(actor, flaskObj, FindFirstExtraList(actor, flaskObj),
                                                1, nullptr, false, false, true, false);
                                const std::size_t effAfter = CountActiveEffects(actor);
                                if (effAfter > effBefore || pInfo.regularCount <= 0) {
                                    drank = true;
                                    toast = std::string("Used ") + pInfo.flaskName;
                                }
                            }
                        }

                        if (!drank && pInfo.regularCount > 0 && pInfo.bestFormID != 0) {
                            if (auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(pInfo.bestFormID)) {
                                em->EquipObject(actor, obj, FindFirstExtraList(actor, obj),
                                                1, nullptr, false, false, true, false);
                                drank = true;
                                toast = std::string("Drank ") + pInfo.bestName;
                            }
                        }

                        if (drank) {
                            std::scoped_lock lk(g_uiMutex);
                            g_players[act.pid].potionFlashUntil = g_timeSec + 0.35;
                            g_players[act.pid].lastPotionScan = -10.0;
                        } else if (pInfo.flaskFormID != 0) {
                            toast = pInfo.flaskName + " Recharging";
                        } else {
                            static constexpr const char* kEmptyLbl[3] = { "No Health Potions", "No Magicka Potions", "No Stamina Potions" };
                            toast = kEmptyLbl[bucket];
                        }
                        break;
                    }
                    }

                    std::scoped_lock lk(g_uiMutex);
                    g_players[0].menuDataDirty = true;
                    g_players[1].menuDataDirty = true;
                    if (!toast.empty()) SetToastLocked(g_players[act.pid], std::move(toast));
                }
            });
        }

        // ---- Filter Helpers -------------------------------------------------
        std::vector<int> FilterItemsList(const std::vector<ItemSnap>& items, ItemCat cat)
        {
            std::vector<int> out;
            out.reserve(items.size());
            for (int i = 0; i < static_cast<int>(items.size()); ++i) {
                if (cat == ItemCat::kAll || items[i].cat == cat) out.push_back(i);
            }
            return out;
        }

        std::vector<int> FilterSpells(const PlayerUIState& ps)
        {
            std::vector<int> out;
            for (int i = 0; i < static_cast<int>(ps.spells.size()); ++i) {
                if (ps.spellSchool == SpellSchool::kAll || ps.spells[i].school == ps.spellSchool) out.push_back(i);
            }
            return out;
        }

        int MoveStarDirection(const SkillTreeSnap& tr, int cur, float dx, float dy)
        {
            if (tr.nodes.empty()) return 0;
            cur = std::clamp(cur, 0, static_cast<int>(tr.nodes.size()) - 1);
            const auto& origin = tr.nodes[cur];
            int best = cur;
            float bestScore = 1e9f;
            for (int i = 0; i < static_cast<int>(tr.nodes.size()); ++i) {
                if (i == cur) continue;
                const float vx = tr.nodes[i].x - origin.x;
                const float vy = tr.nodes[i].y - origin.y;
                const float proj = vx * dx + vy * dy;
                if (proj <= 0.05f) continue;
                const float perp = std::fabs(vx * (-dy) + vy * dx);
                const float score = proj + perp * 2.2f;
                if (score < bestScore) { bestScore = score; best = i; }
            }
            return best;
        }

        // ---- Procedural Vector RPG Icons for 6-Column Grid ------------------
        void DrawItemVectorIcon(ImDrawList* dl, ImVec2 c, float s, const ItemSnap& it, ImU32 accent)
        {
            const float r = s * 0.34f;
            const ImU32 metal  = it.isEnchanted ? Pal::kEnchanted : IM_COL32(212, 222, 224, 245);
            const ImU32 hilt   = IM_COL32(198, 166, 108, 245);
            const ImU32 leather= IM_COL32(158, 122,  86, 240);

            switch (it.icon) {
            case ItemIconKind::kSword1H:
            case ItemIconKind::kSword2H: {
                const float len = (it.icon == ItemIconKind::kSword2H) ? r * 1.15f : r * 0.92f;
                dl->AddLine({ c.x - len * 0.65f, c.y + len * 0.65f }, { c.x + len * 0.72f, c.y - len * 0.72f }, metal, 3.2f);
                dl->AddLine({ c.x - len * 0.35f, c.y - len * 0.02f }, { c.x + len * 0.02f, c.y + len * 0.35f }, hilt, 3.4f);
                dl->AddCircleFilled({ c.x - len * 0.68f, c.y + len * 0.68f }, 3.0f, hilt, 10);
                break;
            }
            case ItemIconKind::kDagger: {
                dl->AddLine({ c.x - r * 0.50f, c.y + r * 0.50f }, { c.x + r * 0.65f, c.y - r * 0.65f }, metal, 2.4f);
                dl->AddLine({ c.x - r * 0.28f, c.y + r * 0.02f }, { c.x - r * 0.02f, c.y + r * 0.28f }, hilt, 2.8f);
                break;
            }
            case ItemIconKind::kAxe: {
                dl->AddLine({ c.x - r * 0.65f, c.y + r * 0.75f }, { c.x + r * 0.45f, c.y - r * 0.75f }, leather, 2.8f);
                dl->AddQuadFilled(
                    { c.x + r * 0.10f, c.y - r * 0.65f },
                    { c.x + r * 0.78f, c.y - r * 0.45f },
                    { c.x + r * 0.62f, c.y + r * 0.15f },
                    { c.x + r * 0.08f, c.y - r * 0.15f }, metal);
                break;
            }
            case ItemIconKind::kMace: {
                dl->AddLine({ c.x - r * 0.65f, c.y + r * 0.70f }, { c.x + r * 0.35f, c.y - r * 0.35f }, leather, 2.8f);
                dl->AddCircleFilled({ c.x + r * 0.44f, c.y - r * 0.44f }, r * 0.36f, metal, 8);
                break;
            }
            case ItemIconKind::kBow: {
                dl->PathArcTo({ c.x - r * 0.15f, c.y }, r * 0.92f, -1.25f, 1.25f, 16);
                dl->PathStroke(leather, 0, 3.0f);
                dl->AddLine({ c.x + r * 0.12f, c.y - r * 0.85f }, { c.x + r * 0.12f, c.y + r * 0.85f }, IM_COL32(210, 210, 200, 180), 1.3f);
                break;
            }
            case ItemIconKind::kStaff: {
                dl->AddLine({ c.x - r * 0.55f, c.y + r * 0.85f }, { c.x + r * 0.45f, c.y - r * 0.65f }, leather, 2.8f);
                dl->AddCircleFilled({ c.x + r * 0.48f, c.y - r * 0.68f }, r * 0.28f, Pal::kEnchanted, 12);
                break;
            }
            case ItemIconKind::kShield: {
                ImVec2 pts[5] = {
                    { c.x - r * 0.68f, c.y - r * 0.65f },
                    { c.x + r * 0.68f, c.y - r * 0.65f },
                    { c.x + r * 0.60f, c.y + r * 0.25f },
                    { c.x,             c.y + r * 0.88f },
                    { c.x - r * 0.60f, c.y + r * 0.25f }
                };
                dl->AddConvexPolyFilled(pts, 5, IM_COL32(68, 82, 86, 230));
                dl->AddPolyline(pts, 5, metal, ImDrawFlags_Closed, 2.0f);
                dl->AddCircleFilled(c, r * 0.20f, hilt, 10);
                break;
            }
            case ItemIconKind::kHelmet: {
                dl->PathArcTo({ c.x, c.y + r * 0.15f }, r * 0.72f, kPi, kTau, 16);
                dl->PathFillConvex(IM_COL32(94, 108, 114, 235));
                dl->AddRectFilled({ c.x - r * 0.72f, c.y + r * 0.12f }, { c.x + r * 0.72f, c.y + r * 0.68f }, IM_COL32(94, 108, 114, 235), 2.0f);
                dl->AddLine({ c.x, c.y - r * 0.10f }, { c.x, c.y + r * 0.68f }, IM_COL32(18, 24, 26, 255), 3.0f);
                break;
            }
            case ItemIconKind::kArmorChest: {
                ImVec2 pts[6] = {
                    { c.x - r * 0.80f, c.y - r * 0.60f },
                    { c.x - r * 0.30f, c.y - r * 0.72f },
                    { c.x + r * 0.30f, c.y - r * 0.72f },
                    { c.x + r * 0.80f, c.y - r * 0.60f },
                    { c.x + r * 0.58f, c.y + r * 0.78f },
                    { c.x - r * 0.58f, c.y + r * 0.78f }
                };
                dl->AddConvexPolyFilled(pts, 6, IM_COL32(82, 98, 96, 230));
                dl->AddPolyline(pts, 6, metal, ImDrawFlags_Closed, 1.8f);
                break;
            }
            case ItemIconKind::kBoots: {
                dl->AddRectFilled({ c.x - r * 0.52f, c.y - r * 0.68f }, { c.x + r * 0.12f, c.y + r * 0.65f }, leather, 2.5f);
                dl->AddRectFilled({ c.x - r * 0.52f, c.y + r * 0.25f }, { c.x + r * 0.65f, c.y + r * 0.68f }, leather, 2.5f);
                break;
            }
            case ItemIconKind::kGauntlets: {
                dl->AddRectFilled({ c.x - r * 0.45f, c.y - r * 0.55f }, { c.x + r * 0.45f, c.y + r * 0.72f }, leather, 4.0f);
                dl->AddRect({ c.x - r * 0.45f, c.y - r * 0.55f }, { c.x + r * 0.45f, c.y + r * 0.72f }, metal, 4.0f, 0, 1.5f);
                break;
            }
            case ItemIconKind::kJewelry: {
                dl->AddCircle(c, r * 0.56f, hilt, 20, 3.2f);
                dl->AddCircleFilled({ c.x, c.y - r * 0.56f }, r * 0.24f, Pal::kEnchanted, 10);
                break;
            }
            case ItemIconKind::kPotionHP:
            case ItemIconKind::kPotionMP:
            case ItemIconKind::kPotionSP:
            case ItemIconKind::kPotionOther: {
                const ImU32 vc = (it.icon == ItemIconKind::kPotionHP) ? Pal::kHealthTop
                               : (it.icon == ItemIconKind::kPotionMP) ? Pal::kMagickaTop
                               : (it.icon == ItemIconKind::kPotionSP) ? Pal::kStaminaTop : IM_COL32(186, 152, 224, 255);
                dl->AddRectFilled({ c.x - r * 0.24f, c.y - r * 0.85f }, { c.x + r * 0.24f, c.y - r * 0.42f }, hilt, 1.5f);
                dl->AddCircleFilled({ c.x, c.y + r * 0.16f }, r * 0.60f, vc, 18);
                dl->AddCircle({ c.x, c.y + r * 0.16f }, r * 0.60f, metal, 18, 1.4f);
                break;
            }
            case ItemIconKind::kFood: {
                dl->AddCircleFilled(c, r * 0.58f, IM_COL32(198, 146, 92, 240), 16);
                dl->AddCircle(c, r * 0.58f, IM_COL32(232, 198, 142, 220), 16, 1.4f);
                break;
            }
            case ItemIconKind::kBook: {
                dl->AddRectFilled({ c.x - r * 0.62f, c.y - r * 0.72f }, { c.x + r * 0.62f, c.y + r * 0.72f }, IM_COL32(96, 62, 52, 240), 3.0f);
                dl->AddRect({ c.x - r * 0.62f, c.y - r * 0.72f }, { c.x + r * 0.62f, c.y + r * 0.72f }, hilt, 3.0f, 0, 1.6f);
                dl->AddLine({ c.x - r * 0.42f, c.y - r * 0.68f }, { c.x - r * 0.42f, c.y + r * 0.68f }, hilt, 1.5f);
                break;
            }
            case ItemIconKind::kScroll: {
                dl->AddRectFilled({ c.x - r * 0.52f, c.y - r * 0.68f }, { c.x + r * 0.52f, c.y + r * 0.68f }, IM_COL32(216, 198, 158, 240), 4.0f);
                dl->AddLine({ c.x - r * 0.28f, c.y }, { c.x + r * 0.28f, c.y }, IM_COL32(120, 86, 48, 220), 2.0f);
                break;
            }
            case ItemIconKind::kAmmo: {
                dl->AddLine({ c.x - r * 0.65f, c.y + r * 0.65f }, { c.x + r * 0.65f, c.y - r * 0.65f }, leather, 2.4f);
                dl->AddTriangleFilled({ c.x + r * 0.72f, c.y - r * 0.72f },
                    { c.x + r * 0.22f, c.y - r * 0.58f }, { c.x + r * 0.58f, c.y - r * 0.22f }, metal);
                break;
            }
            case ItemIconKind::kSoulGem: {
                dl->AddQuadFilled({ c.x, c.y - r * 0.85f }, { c.x + r * 0.52f, c.y },
                    { c.x, c.y + r * 0.85f }, { c.x - r * 0.52f, c.y }, IM_COL32(158, 126, 226, 235));
                break;
            }
            case ItemIconKind::kKey: {
                dl->AddCircle({ c.x - r * 0.35f, c.y - r * 0.25f }, r * 0.32f, Pal::kGold, 14, 2.4f);
                dl->AddLine({ c.x - r * 0.10f, c.y }, { c.x + r * 0.68f, c.y + r * 0.52f }, Pal::kGold, 2.6f);
                break;
            }
            default: {
                dl->AddCircleFilled(c, r * 0.45f, (accent & 0x00FFFFFFu) | 0x88000000u, 14);
                dl->AddCircle(c, r * 0.45f, IM_COL32(190, 198, 188, 220), 14, 1.6f);
                break;
            }
            }
        }

        // ---- Scaled HUD Drawing Helpers (+30-35% larger at 1440p!) ----------
        float NormalizeAngleRad(float a)
        {
            while (a >  kPi) a -= kTau;
            while (a < -kPi) a += kTau;
            return a;
        }

        void DrawSlimCompass(ImDrawList* dl, float halfX, float halfW, float camYaw, const HudSnap& h, int pid)
        {
            const float cw = (std::min)(420.0f, halfW * 0.42f);
            const float ch = 36.0f;
            const float cx = halfX + halfW * 0.5f;
            const float x0 = cx - cw * 0.5f;
            const float y0 = 18.0f;

            dl->AddRectFilled({ x0, y0 }, { x0 + cw, y0 + ch }, Pal::kTrackBg, 5.5f);
            dl->AddRect({ x0, y0 }, { x0 + cw, y0 + ch }, Pal::kBorder, 5.5f, 0, 1.3f);

            dl->AddTriangleFilled({ cx - 6.5f, y0 - 1.5f }, { cx + 6.5f, y0 - 1.5f }, { cx, y0 + 7.5f }, PlayerAccent(pid));

            dl->PushClipRect({ x0 + 10.0f, y0 }, { x0 + cw - 10.0f, y0 + ch }, true);
            const float fovSpan = kPi * 0.85f;
            const float pxPerRad = (cw - 20.0f) / fovSpan;

            struct Mark { float ang; const char* lbl; bool major; };
            static constexpr Mark kMarks[] = {
                { 0.0f,          "N",  true  },
                { kPi * 0.25f,   "NE", false },
                { kPi * 0.50f,   "E",  true  },
                { kPi * 0.75f,   "SE", false },
                { kPi,           "S",  true  },
                { -kPi * 0.75f,  "SW", false },
                { -kPi * 0.50f,  "W",  true  },
                { -kPi * 0.25f,  "NW", false },
            };

            for (int deg = 0; deg < 360; deg += 15) {
                const float rad = static_cast<float>(deg) * (kPi / 180.0f);
                const float d = NormalizeAngleRad(rad - camYaw);
                if (std::fabs(d) > fovSpan * 0.55f) continue;
                const float px = cx + d * pxPerRad;
                dl->AddLine({ px, y0 + ch - 7.0f }, { px, y0 + ch - 1.5f }, IM_COL32(150, 160, 146, 105), 1.2f);
            }

            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            for (const auto& m : kMarks) {
                const float d = NormalizeAngleRad(m.ang - camYaw);
                if (std::fabs(d) > fovSpan * 0.55f) continue;
                const float px = cx + d * pxPerRad;
                const auto ts = ImGui::CalcTextSize(m.lbl);
                const ImU32 col = (m.ang == 0.0f) ? Pal::kGold : (m.major ? Pal::kText : Pal::kTextDim);
                dl->AddText({ px - ts.x * 0.5f, y0 + (ch - ts.y) * 0.5f }, col, m.lbl);
            }

            for (int i = 0; i < h.hostileCount; ++i) {
                const float d = std::clamp(NormalizeAngleRad(h.hostileBearings[i] - camYaw), -fovSpan * 0.48f, fovSpan * 0.48f);
                const float px = cx + d * pxPerRad;
                dl->AddCircleFilled({ px, y0 + ch * 0.5f }, 5.5f, Pal::kHostile, 12);
            }

            if (h.hasPartner) {
                const float d = std::clamp(NormalizeAngleRad(h.partnerBearing - camYaw), -fovSpan * 0.47f, fovSpan * 0.47f);
                const float px = cx + d * pxPerRad;
                const float py = y0 + ch * 0.5f;
                const ImU32 partnerCol = PlayerAccent(1 - pid);
                dl->AddQuadFilled({ px, py - 7.5f }, { px + 7.5f, py }, { px, py + 7.5f }, { px - 7.5f, py }, partnerCol);
                if (h.partnerDistM >= 6.0f) {
                    char distBuf[24];
                    std::snprintf(distBuf, sizeof(distBuf), "%s %.0fm", (pid == 0 ? "P2" : "P1"), h.partnerDistM);
                    const auto ds = ImGui::CalcTextSize(distBuf);
                    dl->AddText({ px + 10.0f, y0 + (ch - ds.y) * 0.5f }, partnerCol, distBuf);
                }
            }
            if (g_fontSmall) ImGui::PopFont();
            dl->PopClipRect();
        }

        void DrawOuroborosSlimBar(ImDrawList* dl, float x, float y, float w, float h,
                              float frac, float phantomFrac, ImU32 colTop, ImU32 colMid,
                              const char* valText)
        {
            dl->AddRectFilled({ x, y }, { x + w, y + h }, Pal::kTrackBg, 3.5f);
            dl->AddRect({ x, y }, { x + w, y + h }, IM_COL32(118, 132, 118, 86), 3.5f, 0, 1.2f);

            const float pad = 1.5f;
            const float iw = w - pad * 2.0f;
            const float ih = h - pad * 2.0f;

            const float pf = std::clamp(phantomFrac, 0.0f, 1.0f);
            const float ff = std::clamp(frac, 0.0f, 1.0f);
            if (pf > ff + 0.004f) {
                dl->AddRectFilledMultiColor(
                    { x + pad, y + pad }, { x + pad + iw * pf, y + pad + ih },
                    Pal::kPhantomTop, Pal::kPhantomTop, Pal::kPhantomBot, Pal::kPhantomBot);
            }

            if (ff > 0.002f) {
                const float fx1 = x + pad + iw * ff;
                const float midY = y + pad + ih * 0.42f;
                dl->AddRectFilledMultiColor({ x + pad, y + pad }, { fx1, midY }, colTop, colTop, colMid, colMid);
                dl->AddRectFilledMultiColor({ x + pad, midY }, { fx1, y + pad + ih }, colMid, colMid, Pal::kBarDeep, Pal::kBarDeep);
                dl->AddLine({ x + pad, y + pad + 0.5f }, { fx1, y + pad + 0.5f }, IM_COL32(236, 228, 188, 56), 1.2f);
            }

            if (valText && *valText) {
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const auto ts = ImGui::CalcTextSize(valText);
                dl->AddText({ x + w + 8.0f, y + (h - ts.y) * 0.5f }, Pal::kTextMuted, valText);
                if (g_fontSmall) ImGui::PopFont();
            }
        }

        void DrawHalfHud(ImDrawList* dl, float halfX, float halfW, float screenH,
                         int pid, float camYaw, PlayerUIState& ps, float dt)
        {
            const auto& h = ps.hud;
            if (!h.valid) return;

            auto stepPhantom = [&](float cur, float& ph) {
                if (cur >= ph) ph = cur;
                else ph = (std::max)(cur, ph - dt * 0.42f);
            };
            const float hpF = std::clamp(h.hp / (std::max)(1.0f, h.hpMax), 0.0f, 1.0f);
            const float mpF = std::clamp(h.mp / (std::max)(1.0f, h.mpMax), 0.0f, 1.0f);
            const float spF = std::clamp(h.sp / (std::max)(1.0f, h.spMax), 0.0f, 1.0f);
            stepPhantom(hpF, ps.hpPhantom);
            stepPhantom(mpF, ps.mpPhantom);
            stepPhantom(spF, ps.spPhantom);

            const ImU32 accent = PlayerAccent(pid);

            // 1. Top-Center Slim Compass
            DrawSlimCompass(dl, halfX, halfW, camYaw, h, pid);

            // 2. Resource Bars + P1/P2 Pill positioned cleanly BELOW the compass with room to expand!
            const float bx      = halfX + 74.0f;
            const float maxBarW = std::clamp(halfW - 154.0f, 240.0f, 560.0f);
            auto calcStatBarW = [&](float maxVal) -> float {
                // Starts compact at 100 (148px) and grows visibly (+0.62px per point) as resource max increases!
                return std::clamp(148.0f + (maxVal - 100.0f) * 0.62f, 110.0f, maxBarW);
            };
            const float hpBarW = calcStatBarW(h.hpMax);
            const float mpBarW = calcStatBarW(h.mpMax);
            const float spBarW = calcStatBarW(h.spMax);

            const float barH   = 18.0f;
            const float gap    = 8.0f;
            const float totalH = barH * 3.0f + gap * 2.0f;
            const float by     = 66.0f;

            // Player Pill [P1] Pastel Pale Green / [P2] Pale Ice Blue
            dl->AddRectFilled({ halfX + 16.0f, by }, { halfX + 64.0f, by + totalH }, Pal::kTrackBg, 5.0f);
            dl->AddRect({ halfX + 16.0f, by }, { halfX + 64.0f, by + totalH }, accent, 5.0f, 0, 1.6f);
            const char* pTag = (pid == 0) ? "P1" : "P2";
            const auto ptSz = ImGui::CalcTextSize(pTag);
            dl->AddText({ halfX + 40.0f - ptSz.x * 0.5f, by + (totalH - ptSz.y) * 0.5f }, accent, pTag);

            char hpTxt[32], mpTxt[32], spTxt[32];
            std::snprintf(hpTxt, sizeof(hpTxt), "%.0f", h.hp);
            std::snprintf(mpTxt, sizeof(mpTxt), "%.0f", h.mp);
            std::snprintf(spTxt, sizeof(spTxt), "%.0f", h.sp);

            DrawOuroborosSlimBar(dl, bx, by, hpBarW, barH, hpF, ps.hpPhantom, Pal::kHealthTop, Pal::kHealthMid, hpTxt);
            DrawOuroborosSlimBar(dl, bx, by + barH + gap, mpBarW, barH, mpF, ps.mpPhantom, Pal::kMagickaTop, Pal::kMagickaMid, mpTxt);
            DrawOuroborosSlimBar(dl, bx, by + (barH + gap) * 2.0f, spBarW, barH, spF, ps.spPhantom, Pal::kStaminaTop, Pal::kStaminaMid, spTxt);

            // 2b. Quick-Flask / Potion Tile (+35% larger!)
            {
                const int pSlot = std::clamp(ps.potionSlot, 0, 2);
                const auto& pInfo = h.potions[pSlot];
                const float px0 = halfX + 16.0f;
                const float pw  = 216.0f;
                const float ph  = 56.0f;
                const float py0 = by + totalH + 10.0f;

                static constexpr const char* kPotTag[3] = { "HEALTH", "MAGICKA", "STAMINA" };
                static constexpr ImU32       kPotTop[3] = { Pal::kHealthTop, Pal::kMagickaTop, Pal::kStaminaTop };
                static constexpr ImU32       kPotMid[3] = { Pal::kHealthMid, Pal::kMagickaMid, Pal::kStaminaMid };

                const bool flashed = (g_timeSec < ps.potionFlashUntil);
                const bool empty = (pInfo.totalCount <= 0);
                dl->AddRectFilled({ px0, py0 }, { px0 + pw, py0 + ph }, Pal::kTrackBg, 5.0f);
                dl->AddRect({ px0, py0 }, { px0 + pw, py0 + ph },
                    flashed ? accent : (empty ? Pal::kBorder : kPotTop[pSlot]), 5.0f, 0, flashed ? 2.0f : 1.4f);

                // Large crisp potion vial icon
                const float vx = px0 + 26.0f;
                const float vy = py0 + ph * 0.5f + 3.0f;
                const ImU32 vialCol = empty ? IM_COL32(72, 78, 74, 160) : kPotMid[pSlot];
                const ImU32 vialHi  = empty ? IM_COL32(105, 112, 108, 170) : kPotTop[pSlot];
                dl->AddRectFilled({ vx - 4.5f, vy - 18.5f }, { vx + 4.5f, vy - 10.5f }, IM_COL32(176, 168, 138, 225), 1.5f);
                dl->AddCircleFilled({ vx, vy + 2.0f }, 11.5f, vialCol, 18);
                dl->AddCircleFilled({ vx - 3.2f, vy - 2.2f }, 3.4f, vialHi, 12);
                dl->AddCircle({ vx, vy + 2.0f }, 11.5f, vialHi, 18, 1.4f);

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                char topLbl[24];
                if (!ps.open) std::snprintf(topLbl, sizeof(topLbl), "< %s >", kPotTag[pSlot]);
                else          std::snprintf(topLbl, sizeof(topLbl), "%s", kPotTag[pSlot]);
                dl->AddText({ px0 + 50.0f, py0 + 6.0f }, empty ? Pal::kTextDim : kPotTop[pSlot], topLbl);

                char cntLbl[28];
                const char* xHint = (!ps.open && !empty) ? "  [X]" : "";
                if (pInfo.flaskFormID != 0 && pInfo.regularCount > 0) {
                    std::snprintf(cntLbl, sizeof(cntLbl), "FLK+%d%s", pInfo.regularCount, xHint);
                } else if (pInfo.flaskFormID != 0) {
                    std::snprintf(cntLbl, sizeof(cntLbl), "FLASK%s", xHint);
                } else if (!empty) {
                    std::snprintf(cntLbl, sizeof(cntLbl), "x%d%s", pInfo.regularCount, xHint);
                } else {
                    std::snprintf(cntLbl, sizeof(cntLbl), "Empty");
                }
                dl->AddText({ px0 + 50.0f, py0 + 30.0f }, empty ? Pal::kTextDim : Pal::kText, cntLbl);

                // Contextual Prompt Pill beside Quick-Flask
                const float cx0 = px0 + pw + 10.0f;
                const float maxPromptW = (halfX + halfW - 16.0f) - cx0;
                if (!ps.open && maxPromptW > 140.0f) {
                    if (ps.lbHeld) {
                        const char* chordTxt = "[Up] Skills   [Right] Inv   [Left] Magic   [Down] Map";
                        const auto csz = ImGui::CalcTextSize(chordTxt);
                        const float cw = (std::min)(maxPromptW, csz.x + 24.0f);
                        dl->AddRectFilled({ cx0, py0 }, { cx0 + cw, py0 + ph }, Pal::kPanelHeader, 5.0f);
                        dl->AddRect({ cx0, py0 }, { cx0 + cw, py0 + ph }, accent, 5.0f, 0, 1.5f);
                        dl->PushClipRect({ cx0 + 4.0f, py0 }, { cx0 + cw - 4.0f, py0 + ph }, true);
                        dl->AddText({ cx0 + 12.0f, py0 + 6.0f }, accent, "HOLD LB + D-PAD   (or tap [Back] for Menu)");
                        dl->AddText({ cx0 + 12.0f, py0 + 30.0f }, Pal::kText, chordTxt);
                        dl->PopClipRect();
                    } else if (h.pendingLevelUp || h.perkPoints > 0) {
                        char l1[40];
                        if (h.pendingLevelUp) std::snprintf(l1, sizeof(l1), "LEVEL UP READY!");
                        else                  std::snprintf(l1, sizeof(l1), "%u PERK POINT%s", h.perkPoints, h.perkPoints == 1 ? "" : "S");
                        const char* l2 = "[LB + Up] Skills";
                        const float bw = (std::min)(maxPromptW, (std::max)(ImGui::CalcTextSize(l1).x, ImGui::CalcTextSize(l2).x) + 26.0f);
                        const float pulse = h.pendingLevelUp ? (0.65f + 0.35f * std::sin(static_cast<float>(g_timeSec) * 3.8f)) : 0.90f;
                        const ImU32 brd = h.pendingLevelUp
                            ? IM_COL32(232, 206, 130, static_cast<int>(220.0f * pulse))
                            : accent;
                        dl->AddRectFilled({ cx0, py0 }, { cx0 + bw, py0 + ph }, Pal::kTrackBg, 5.0f);
                        dl->AddRect({ cx0, py0 }, { cx0 + bw, py0 + ph }, brd, 5.0f, 0, h.pendingLevelUp ? 1.8f : 1.2f);
                        dl->AddText({ cx0 + 12.0f, py0 + 6.0f }, h.pendingLevelUp ? Pal::kGold : accent, l1);
                        dl->AddText({ cx0 + 12.0f, py0 + 30.0f }, Pal::kTextMuted, l2);
                    }
                }
                if (g_fontSmall) ImGui::PopFont();
            }

            // 3. Bottom-Right Compact Equipped Pills
            if (!ps.open) {
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                float rx = halfX + halfW - 18.0f;
                const float py = screenH - 54.0f;
                const float pillH = 34.0f;
                const float minPillX = halfX + 16.0f;
                auto drawPill = [&](const char* prefix, const std::string& label, ImU32 col) {
                    if (label.empty()) return;
                    std::string s = std::string(prefix) + " " + (label.size() > 19 ? label.substr(0, 17) + ".." : label);
                    const auto sz = ImGui::CalcTextSize(s.c_str());
                    const float pw = sz.x + 20.0f;
                    const float px = rx - pw;
                    if (px < minPillX) return;
                    dl->AddRectFilled({ px, py }, { rx, py + pillH }, Pal::kTrackBg, 5.0f);
                    dl->AddRect({ px, py }, { rx, py + pillH }, Pal::kBorder, 5.0f, 0, 1.2f);
                    dl->AddText({ px + 10.0f, py + (pillH - sz.y) * 0.5f }, col, s.c_str());
                    rx = px - 9.0f;
                };
                drawPill("[V]", h.voice, Pal::kGold);
                drawPill("[L]", h.leftHand, Pal::kMagickaTop);
                drawPill("[R]", h.rightHand, accent);
                if (g_fontSmall) ImGui::PopFont();
            }

            // 4. Toast banner
            if (!ps.toast.empty() && g_timeSec < ps.toastUntil) {
                const auto ts = ImGui::CalcTextSize(ps.toast.c_str());
                const float tx = halfX + (halfW - ts.x) * 0.5f;
                const float ty = 214.0f;
                dl->AddRectFilled({ tx - 16.0f, ty - 6.0f }, { tx + ts.x + 16.0f, ty + ts.y + 6.0f }, Pal::kPanelHeader, 5.0f);
                dl->AddRect({ tx - 16.0f, ty - 6.0f }, { tx + ts.x + 16.0f, ty + ts.y + 6.0f }, accent, 5.0f, 0, 1.4f);
                dl->AddText({ tx, ty }, accent, ps.toast.c_str());
            }
        }

        // ---- +35% Large Per-Half Interaction, Hold-to-Loot, Talk, Door & Revive Banners ----
        void DrawHalfPrompts(
            ImDrawList*                  dl,
            float                        halfX,
            float                        halfW,
            float                        screenH,
            int                          pid,
            bool                         partnerDowned,
            const PlayerUIState&         ps,
            const std::vector<PromptLine>& lines)
        {
            const ImU32 accent = PlayerAccent(pid);
            const float maxWrapW = (std::max)(260.0f, halfW - 92.0f);

            std::vector<const PromptLine*> reviveLines;
            std::vector<const PromptLine*> interactLines;
            for (const auto& ln : lines) {
                if (ln.isRevive) reviveLines.push_back(&ln);
                else             interactLines.push_back(&ln);
            }

            // 1. Urgent 36px Bold Revive / Downed Banner
            const bool showAlertDown = partnerDowned && reviveLines.empty();
            if (!reviveLines.empty() || showAlertDown) {
                const float pulse = 0.68f + 0.32f * std::sin(static_cast<float>(g_timeSec) * 5.2f);
                const ImU32 brdCol = showAlertDown
                    ? IM_COL32(255, 86, 86, static_cast<int>(245.0f * pulse))
                    : IM_COL32(118, 232, 148, static_cast<int>(240.0f * pulse));

                if (g_fontRevive) ImGui::PushFont(g_fontRevive);

                std::vector<std::string> texts;
                std::vector<ImU32>       cols;
                float bestLife = -1.0f, bestRevive = -1.0f;

                if (!reviveLines.empty()) {
                    for (const auto* pl : reviveLines) {
                        texts.push_back(pl->text);
                        cols.push_back(pl->isDanger ? IM_COL32(255, 118, 112, 255) : IM_COL32(146, 245, 172, 255));
                        if (pl->lifePct >= 0.0f)   bestLife = pl->lifePct;
                        if (pl->revivePct >= 0.0f) bestRevive = pl->revivePct;
                    }
                } else {
                    char msg[64];
                    std::snprintf(msg, sizeof(msg), "%s IS DOWN! HOLD [A] TO REVIVE!", (pid == 0) ? "P2" : "P1");
                    texts.emplace_back(msg);
                    cols.push_back(IM_COL32(255, 126, 120, 255));
                }

                float maxLineW = 0.0f;
                float textBlockH = 0.0f;
                std::vector<ImVec2> szs;
                for (std::size_t i = 0; i < texts.size(); ++i) {
                    const ImVec2 sz = ImGui::CalcTextSize(texts[i].c_str(), nullptr, false, maxWrapW);
                    szs.push_back(sz);
                    maxLineW = (std::max)(maxLineW, sz.x);
                    textBlockH += sz.y + (i + 1 < texts.size() ? 6.0f : 0.0f);
                }

                const bool hasBars = (bestLife >= 0.0f || bestRevive >= 0.0f);
                const float barSectionH = hasBars ? 38.0f : 0.0f;
                const float padX = 28.0f, padY = 16.0f;
                const float boxW = (std::min)(halfW - 36.0f, (std::max)(340.0f, maxLineW + padX * 2.0f));
                const float boxH = textBlockH + barSectionH + padY * 2.0f;
                const float bx = halfX + (halfW - boxW) * 0.5f;
                const float by = (std::max)(130.0f, screenH - 270.0f - boxH * 0.5f);

                dl->AddRectFilled({ bx, by }, { bx + boxW, by + boxH }, IM_COL32(18, 10, 12, 244), 8.0f);
                dl->AddRect({ bx, by }, { bx + boxW, by + boxH }, brdCol, 8.0f, 0, 2.6f);

                float curY = by + padY;
                for (std::size_t i = 0; i < texts.size(); ++i) {
                    const float tx = halfX + (halfW - szs[i].x) * 0.5f;
                    dl->AddText(nullptr, 0.0f, { tx + 2.0f, curY + 2.0f }, IM_COL32(0, 0, 0, 235), texts[i].c_str(), nullptr, maxWrapW);
                    dl->AddText(nullptr, 0.0f, { tx, curY }, cols[i], texts[i].c_str(), nullptr, maxWrapW);
                    curY += szs[i].y + 6.0f;
                }

                if (hasBars) {
                    const float bw = (boxW - padX * 2.0f - 16.0f) * 0.5f;
                    const float barY = by + boxH - padY - 18.0f;
                    if (bestLife >= 0.0f) {
                        const float lf = std::clamp(bestLife / 100.0f, 0.0f, 1.0f);
                        dl->AddRectFilled({ bx + padX, barY }, { bx + padX + bw, barY + 14.0f }, Pal::kBarDeep, 3.0f);
                        if (lf > 0.0f) {
                            dl->AddRectFilled({ bx + padX, barY }, { bx + padX + bw * lf, barY + 14.0f }, IM_COL32(226, 78, 78, 255), 3.0f);
                        }
                        dl->AddRect({ bx + padX, barY }, { bx + padX + bw, barY + 14.0f }, Pal::kBorder, 3.0f, 0, 1.0f);
                    }
                    if (bestRevive >= 0.0f) {
                        const float rf = std::clamp(bestRevive / 100.0f, 0.0f, 1.0f);
                        const float rx0 = bx + padX + bw + 16.0f;
                        dl->AddRectFilled({ rx0, barY }, { rx0 + bw, barY + 14.0f }, Pal::kBarDeep, 3.0f);
                        if (rf > 0.0f) {
                            dl->AddRectFilled({ rx0, barY }, { rx0 + bw * rf, barY + 14.0f }, IM_COL32(96, 224, 134, 255), 3.0f);
                        }
                        dl->AddRect({ rx0, barY }, { rx0 + bw, barY + 14.0f }, Pal::kBorder, 3.0f, 0, 1.0f);
                    }
                }

                if (g_fontRevive) ImGui::PopFont();
            }

            // 2. Large 32px Bold Hold-to-Loot / Talk / Activate Door Interaction Banner
            if (!ps.open && !interactLines.empty()) {
                bool suppressContainerPrompt = false;
                if (ps.qlActive && !ps.partnerDowned) {
                    const std::string qLow = ToLowerCopy(ps.qlName);
                    for (const auto* pl : interactLines) {
                        const std::string low = ToLowerCopy(pl->text);
                        if (low.find("search") != std::string::npos ||
                            low.find("loot") != std::string::npos ||
                            low.find("open") != std::string::npos ||
                            low.find("steal") != std::string::npos ||
                            (!qLow.empty() && low.find(qLow) != std::string::npos)) {
                            suppressContainerPrompt = true;
                            break;
                        }
                    }
                }
                if (suppressContainerPrompt) interactLines.clear();
            }
            if (!ps.open && !interactLines.empty()) {
                if (g_fontPrompt) ImGui::PushFont(g_fontPrompt);

                bool anyDanger = false;
                bool anyHoldOrDoor = false;
                float maxLineW = 0.0f;
                float totalTextH = 0.0f;
                std::vector<ImVec2> szs;

                for (std::size_t i = 0; i < interactLines.size(); ++i) {
                    const auto* pl = interactLines[i];
                    if (pl->isDanger) anyDanger = true;
                    const std::string low = ToLowerCopy(pl->text);
                    if (low.find("hold") != std::string::npos || low.find("open") != std::string::npos ||
                        low.find("enter") != std::string::npos || low.find("exit") != std::string::npos ||
                        low.find("skyrim") != std::string::npos || low.find("door") != std::string::npos) {
                        anyHoldOrDoor = true;
                    }
                    const ImVec2 sz = ImGui::CalcTextSize(pl->text.c_str(), nullptr, false, maxWrapW);
                    szs.push_back(sz);
                    maxLineW = (std::max)(maxLineW, sz.x);
                    totalTextH += sz.y + (i + 1 < interactLines.size() ? 6.0f : 0.0f);
                }

                const float padX = 26.0f, padY = 14.0f;
                const float boxW = (std::min)(halfW - 44.0f, maxLineW + padX * 2.0f);
                const float boxH = totalTextH + padY * 2.0f;
                const float bx = halfX + (halfW - boxW) * 0.5f;
                const float by = (std::min)(screenH - 64.0f - boxH, screenH - 165.0f - boxH * 0.5f);
                const ImU32 brd = anyDanger ? IM_COL32(236, 86, 82, 240)
                                : (anyHoldOrDoor ? Pal::kGold : accent);

                dl->AddRectFilled({ bx, by }, { bx + boxW, by + boxH }, IM_COL32(8, 13, 12, 236), 8.0f);
                dl->AddRect({ bx, by }, { bx + boxW, by + boxH }, brd, 8.0f, 0, 2.2f);

                float curY = by + padY;
                for (std::size_t i = 0; i < interactLines.size(); ++i) {
                    const auto* pl = interactLines[i];
                    const ImVec2 sz = szs[i];
                    const float tx = halfX + (halfW - sz.x) * 0.5f;
                    const ImU32 txtCol = (pl->color == Pal::kText) ? IM_COL32(246, 245, 235, 255) : pl->color;
                    dl->AddText(nullptr, 0.0f, { tx + 2.0f, curY + 2.0f }, IM_COL32(0, 0, 0, 235), pl->text.c_str(), nullptr, maxWrapW);
                    dl->AddText(nullptr, 0.0f, { tx, curY }, txtCol, pl->text.c_str(), nullptr, maxWrapW);
                    curY += sz.y + 6.0f;
                }

                if (g_fontPrompt) ImGui::PopFont();
            }
        }

        // ---- Large Clear Per-Half Native QuickLoot Widget ----
        void DrawHalfQuickLoot(
            ImDrawList*    dl,
            float          halfX,
            float          halfW,
            float          screenH,
            int            pid,
            PlayerUIState& ps,
            double         nowSec)
        {
            if (!ps.qlActive || ps.open || ps.partnerDowned) return;

            const ImU32 accent   = PlayerAccent(pid);
            const ImU32 fill     = PlayerFill(pid);
            const ImU32 stealRed = IM_COL32(236, 92, 86, 255);
            const ImU32 brdCol   = ps.qlSteal ? stealRed : (ps.qlLocked ? Pal::kGold : accent);

            const float boxW   = std::clamp(halfW * 0.62f, 400.0f, 560.0f);
            const float hdrH   = 54.0f;
            const float footH  = 48.0f;
            const float rowH   = 48.0f;
            const float rowGap = 4.0f;
            const float stride = rowH + rowGap;

            const int count = static_cast<int>(ps.qlItems.size());
            constexpr int kMaxVisRows = 6;
            const int shownRows = (ps.qlLocked || count == 0) ? 1 : (std::min)(count, kMaxVisRows);
            const float bodyPadY = 8.0f;
            const float bodyH = (ps.qlLocked || count == 0)
                ? 58.0f
                : (static_cast<float>(shownRows) * rowH + static_cast<float>(shownRows - 1) * rowGap + bodyPadY * 2.0f);
            const float boxH = hdrH + bodyH + footH;

            const float bx = halfX + (halfW - boxW) * 0.5f;
            const float by = std::clamp(screenH * 0.44f, 200.0f, screenH - boxH - 68.0f);

            // Backdrop & frame
            dl->AddRectFilled({ bx, by }, { bx + boxW, by + boxH }, IM_COL32(9, 14, 13, 240), 8.0f);
            dl->AddRect({ bx, by }, { bx + boxW, by + boxH }, brdCol, 8.0f, 0, 2.2f);

            // 1. Header (28px Bold Title + STEAL / LOCKED / Count Pill)
            dl->AddRectFilled({ bx + 1.0f, by + 1.0f }, { bx + boxW - 1.0f, by + hdrH },
                ps.qlSteal ? IM_COL32(42, 16, 16, 245) : IM_COL32(18, 26, 23, 245), 7.0f);
            dl->AddLine({ bx + 8.0f, by + hdrH }, { bx + boxW - 8.0f, by + hdrH }, brdCol, 1.3f);

            std::string rightTag;
            if (ps.qlLocked) {
                rightTag = ps.qlLockLabel.empty() ? "LOCKED" : ("LOCKED (" + ps.qlLockLabel + ")");
            } else if (ps.qlSteal && count > 0) {
                rightTag = "STEAL  (" + std::to_string(count) + ")";
            } else if (ps.qlSteal) {
                rightTag = "STEAL  (EMPTY)";
            } else if (count == 0) {
                rightTag = "EMPTY";
            } else if (count == 1) {
                rightTag = "1 ITEM";
            } else {
                rightTag = std::to_string(count) + " ITEMS";
            }

            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            const ImVec2 rsz = ImGui::CalcTextSize(rightTag.c_str());
            const float badgeW = rsz.x + 20.0f;
            const float badgeX1 = bx + boxW - 12.0f;
            const float badgeX0 = badgeX1 - badgeW;
            const float badgeY0 = by + 11.0f;
            const float badgeY1 = by + hdrH - 11.0f;
            dl->AddRectFilled({ badgeX0, badgeY0 }, { badgeX1, badgeY1 },
                ps.qlSteal ? IM_COL32(72, 22, 22, 240) : (ps.qlLocked ? IM_COL32(48, 38, 16, 240) : IM_COL32(24, 34, 30, 240)), 4.0f);
            dl->AddRect({ badgeX0, badgeY0 }, { badgeX1, badgeY1 }, brdCol, 4.0f, 0, 1.2f);
            dl->AddText({ badgeX0 + 10.0f, badgeY0 + (badgeY1 - badgeY0 - rsz.y) * 0.5f },
                ps.qlSteal ? stealRed : (ps.qlLocked ? Pal::kGold : accent), rightTag.c_str());
            if (g_fontSmall) ImGui::PopFont();

            if (g_fontTitle) ImGui::PushFont(g_fontTitle);
            const char* titleTxt = ps.qlName.empty() ? "Container" : ps.qlName.c_str();
            const ImVec2 tsz = ImGui::CalcTextSize(titleTxt);
            dl->PushClipRect({ bx + 14.0f, by + 4.0f }, { badgeX0 - 10.0f, by + hdrH - 4.0f }, true);
            dl->AddText({ bx + 16.0f, by + (hdrH - tsz.y) * 0.5f },
                ps.qlSteal ? stealRed : IM_COL32(242, 242, 232, 255), titleTxt);
            dl->PopClipRect();
            if (g_fontTitle) ImGui::PopFont();

            // 2. Body
            const float bodyY = by + hdrH;
            if (ps.qlLocked) {
                char msg[96];
                std::snprintf(msg, sizeof(msg), "Locked Container (%s)  —  Press [A] to Pick Lock",
                    ps.qlLockLabel.empty() ? "Locked" : ps.qlLockLabel.c_str());
                const ImVec2 msz = ImGui::CalcTextSize(msg);
                dl->AddText({ bx + (std::max)(14.0f, (boxW - msz.x) * 0.5f), bodyY + (bodyH - msz.y) * 0.5f },
                    Pal::kGold, msg);
            } else if (count == 0) {
                const char* msg = "Empty Container  —  Press [LB+A] to Open / Store Items";
                const ImVec2 msz = ImGui::CalcTextSize(msg);
                dl->AddText({ bx + (std::max)(14.0f, (boxW - msz.x) * 0.5f), bodyY + (bodyH - msz.y) * 0.5f },
                    Pal::kTextMuted, msg);
            } else {
                ps.qlSel = std::clamp(ps.qlSel, 0, count - 1);
                if (ps.qlSel < ps.qlFirst) ps.qlFirst = ps.qlSel;
                else if (ps.qlSel >= ps.qlFirst + kMaxVisRows) ps.qlFirst = ps.qlSel - kMaxVisRows + 1;
                ps.qlFirst = std::clamp(ps.qlFirst, 0, (std::max)(0, count - kMaxVisRows));

                const float listTop = bodyY + bodyPadY;
                const float scrollReserve = (count > kMaxVisRows) ? 14.0f : 0.0f;

                for (int vi = 0; vi < kMaxVisRows && (ps.qlFirst + vi) < count; ++vi) {
                    const int idx = ps.qlFirst + vi;
                    const auto& it = ps.qlItems[idx];
                    const bool isSel = (idx == ps.qlSel);
                    const float ry = listTop + static_cast<float>(vi) * stride;
                    const ImVec2 rlo{ bx + 10.0f, ry }, rhi{ bx + boxW - 10.0f - scrollReserve, ry + rowH };

                    dl->AddRectFilled(rlo, rhi,
                        isSel ? (ps.qlSteal ? IM_COL32(76, 26, 26, 232) : fill)
                              : ((idx & 1) ? IM_COL32(18, 25, 22, 185) : IM_COL32(14, 20, 18, 185)),
                        5.0f);
                    if (isSel) {
                        dl->AddRect(rlo, rhi, ps.qlSteal ? stealRed : accent, 5.0f, 0, 2.0f);
                        // Crisp gold diamond marker on active row
                        const ImVec2 dm{ rlo.x + 7.0f, ry + rowH * 0.5f };
                        dl->AddQuadFilled({ dm.x, dm.y - 4.0f }, { dm.x + 4.0f, dm.y },
                                          { dm.x, dm.y + 4.0f }, { dm.x - 4.0f, dm.y },
                                          ps.qlSteal ? stealRed : Pal::kGold);
                    }

                    // 36px crisp item vector icon
                    DrawItemVectorIcon(dl, { rlo.x + 28.0f, ry + rowH * 0.5f }, 36.0f, it, ps.qlSteal ? stealRed : accent);

                    // Value + Weight right columns in 18px font
                    char valBuf[24] = "";
                    char wgtBuf[24] = "";
                    if (it.value > 0)     std::snprintf(valBuf, sizeof(valBuf), "%dg", it.value);
                    if (it.weight > 0.0f) std::snprintf(wgtBuf, sizeof(wgtBuf), "%.1f", it.weight);

                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const ImVec2 vsz = ImGui::CalcTextSize(valBuf);
                    const ImVec2 wsz = ImGui::CalcTextSize(wgtBuf);
                    const float wColX = rhi.x - 10.0f;
                    const float vColX = wColX - 54.0f;
                    if (*valBuf) {
                        dl->AddText({ vColX - vsz.x, ry + (rowH - vsz.y) * 0.5f }, Pal::kGold, valBuf);
                    }
                    if (*wgtBuf) {
                        dl->AddText({ wColX - wsz.x, ry + (rowH - wsz.y) * 0.5f }, Pal::kTextMuted, wgtBuf);
                    }
                    if (g_fontSmall) ImGui::PopFont();

                    // Item Name + stack count in default 22px font
                    char nameBuf[144];
                    if (it.count > 1) {
                        std::snprintf(nameBuf, sizeof(nameBuf), "%s (%d)", it.name.c_str(), it.count);
                    } else {
                        std::snprintf(nameBuf, sizeof(nameBuf), "%s", it.name.c_str());
                    }
                    const ImU32 nameCol = (it.formID == 0x0000000Fu) ? Pal::kGold
                                        : (ps.qlSteal ? stealRed
                                        : (it.isEnchanted ? Pal::kEnchanted
                                        : (isSel ? accent : IM_COL32(238, 238, 228, 255))));
                    const ImVec2 nsz = ImGui::CalcTextSize(nameBuf);
                    const float nameMaxX = vColX - vsz.x - 12.0f;
                    dl->PushClipRect({ rlo.x + 52.0f, ry }, { (std::max)(rlo.x + 80.0f, nameMaxX), ry + rowH }, true);
                    dl->AddText({ rlo.x + 52.0f, ry + (rowH - nsz.y) * 0.5f }, nameCol, nameBuf);
                    dl->PopClipRect();
                }

                // Right-edge scrollbar when container has > 6 items
                if (count > kMaxVisRows) {
                    const float trX0 = bx + boxW - 14.0f;
                    const float trX1 = bx + boxW - 8.0f;
                    const float trY0 = listTop;
                    const float trY1 = bodyY + bodyH - bodyPadY;
                    const float trH = trY1 - trY0;
                    const float thumbH = (std::max)(26.0f, trH * (static_cast<float>(kMaxVisRows) / static_cast<float>(count)));
                    const float frac = static_cast<float>(ps.qlFirst) / static_cast<float>((std::max)(1, count - kMaxVisRows));
                    const float ty0 = trY0 + (trH - thumbH) * frac;
                    dl->AddRectFilled({ trX0, trY0 }, { trX1, trY1 }, IM_COL32(255, 255, 255, 26), 3.0f);
                    dl->AddRectFilled({ trX0, ty0 }, { trX1, ty0 + thumbH }, brdCol, 3.0f);
                }
            }

            // 3. Footer Action Bar (48px tall) with live [Hold A] progress fill bar!
            const float footY = by + boxH - footH;
            dl->AddRectFilled({ bx + 1.0f, footY }, { bx + boxW - 1.0f, by + boxH - 1.0f }, IM_COL32(15, 21, 19, 245), 7.0f);
            dl->AddLine({ bx + 8.0f, footY }, { bx + boxW - 8.0f, footY }, Pal::kBorder, 1.1f);

            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            if (!ps.qlLocked && count > 0) {
                const float padX = 10.0f, gap = 8.0f;
                const float cellW = (boxW - padX * 2.0f - gap * 3.0f) / 4.0f;
                const float by0 = footY + 7.0f, by1 = by + boxH - 7.0f;

                const char* actLbls[4] = {
                    ps.qlSteal ? "[A] Steal" : "[A] Take",
                    ps.qlSteal ? "[Hold A] Steal All" : "[Hold A] Take All",
                    "[Up/Dn] Scroll",
                    "[LB+A] Open"
                };

                for (int b = 0; b < 4; ++b) {
                    const float x0 = bx + padX + static_cast<float>(b) * (cellW + gap);
                    const float x1 = x0 + cellW;
                    const bool isHoldBtn = (b == 1);
                    dl->AddRectFilled({ x0, by0 }, { x1, by1 }, IM_COL32(22, 30, 27, 230), 4.0f);

                    // Live golden Hold-A fill bar when holding [A] to Take All
                    if (isHoldBtn && ps.qlATracking && !ps.qlAHoldFired) {
                        const float holdFrac = static_cast<float>(std::clamp((nowSec - ps.qlAPressAt) / 0.34, 0.0, 1.0));
                        if (holdFrac > 0.01f) {
                            dl->AddRectFilled({ x0 + 1.0f, by0 + 1.0f },
                                { x0 + 1.0f + (cellW - 2.0f) * holdFrac, by1 - 1.0f },
                                ps.qlSteal ? IM_COL32(190, 56, 52, 220) : IM_COL32(182, 148, 58, 220), 3.0f);
                        }
                    }

                    const ImU32 btnBrd = (b == 0 && ps.qlSteal) ? stealRed : ((b <= 1 || b == 3) ? brdCol : Pal::kBorder);
                    dl->AddRect({ x0, by0 }, { x1, by1 }, btnBrd, 4.0f, 0, 1.1f);
                    const ImVec2 lsz = ImGui::CalcTextSize(actLbls[b]);
                    dl->AddText({ x0 + (cellW - lsz.x) * 0.5f, by0 + (by1 - by0 - lsz.y) * 0.5f },
                        (b == 0 && ps.qlSteal) ? stealRed : ((b < 2 || b == 3) ? Pal::kText : Pal::kTextMuted), actLbls[b]);
                }
            } else {
                const char* hint = ps.qlLocked ? "[A] Pick Lock   |   Move away to dismiss" : "[LB+A] Store Items   |   Move away to dismiss";
                const ImVec2 hsz = ImGui::CalcTextSize(hint);
                dl->AddText({ bx + (boxW - hsz.x) * 0.5f, footY + (footH - hsz.y) * 0.5f }, Pal::kTextMuted, hint);
            }
            if (g_fontSmall) ImGui::PopFont();
        }

        // ---- Co-op Travel & World Map Vote Banner Across Center Seam ----
        void DrawCoopVoteBanner(
            ImDrawList*           dl,
            float                 screenW,
            float                 /*screenH*/,
            int                   leftPID,
            int                   rightPID,
            const DoorVoteState&  vote,
            bool                  p0Open,
            bool                  p1Open,
            double                nowSec)
        {
            if (!vote.active) return;

            const bool isMapVote = (vote.kind == CoopVoteKind::kWorldMap);
            const float totalDur  = static_cast<float>((std::max)(1.0, vote.expiresAtSec - vote.startedAtSec));
            const float remaining = static_cast<float>((std::max)(0.0, vote.expiresAtSec - nowSec));
            const float frac      = std::clamp(remaining / totalDur, 0.0f, 1.0f);

            const float bw = (std::min)(820.0f, screenW - 48.0f);
            const float bh = 158.0f;
            const float bx = (screenW - bw) * 0.5f;
            const float by = 86.0f;

            dl->AddRectFilled({ bx, by }, { bx + bw, by + bh }, IM_COL32(10, 15, 13, 244), 8.0f);
            dl->AddRect({ bx, by }, { bx + bw, by + bh }, Pal::kGold, 8.0f, 0, 2.4f);

            // Header in bold 32px font
            std::string title;
            if (isMapVote) {
                title = "OPEN WORLD MAP";
            } else {
                title = "TRAVEL TO: ";
                if (!vote.destName.empty()) {
                    std::string up = vote.destName;
                    for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                    title += up;
                } else {
                    title += "NEXT AREA";
                }
            }

            if (g_fontPrompt) ImGui::PushFont(g_fontPrompt);
            const ImVec2 tsz = ImGui::CalcTextSize(title.c_str(), nullptr, false, bw - 36.0f);
            const float tx = bx + (bw - tsz.x) * 0.5f;
            dl->AddText(nullptr, 0.0f, { tx + 2.0f, by + 12.0f }, IM_COL32(0, 0, 0, 235), title.c_str(), nullptr, bw - 36.0f);
            dl->AddText(nullptr, 0.0f, { tx, by + 10.0f }, Pal::kGold, title.c_str(), nullptr, bw - 36.0f);
            if (g_fontPrompt) ImGui::PopFont();

            // Side-by-side status cards matching current screen layout
            const int   pids[2] = { leftPID, rightPID };
            const bool  opens[2] = { (leftPID == 0 ? p0Open : p1Open), (rightPID == 0 ? p0Open : p1Open) };
            const float cardGap = 16.0f;
            const float cardW = (bw - 36.0f - cardGap) * 0.5f;
            const float cardY = by + 58.0f;
            const float cardH = 74.0f;

            for (int c = 0; c < 2; ++c) {
                const int pid = pids[c];
                const bool voted = vote.voted[pid];
                const ImU32 accent = PlayerAccent(pid);
                const float cx = bx + 18.0f + c * (cardW + cardGap);

                dl->AddRectFilled({ cx, cardY }, { cx + cardW, cardY + cardH },
                    voted ? PlayerFill(pid) : IM_COL32(16, 22, 20, 235), 6.0f);
                dl->AddRect({ cx, cardY }, { cx + cardW, cardY + cardH },
                    voted ? accent : Pal::kBorder, 6.0f, 0, voted ? 2.0f : 1.3f);

                char mainBuf[64];
                const char* subTxt = "";
                if (voted) {
                    std::snprintf(mainBuf, sizeof(mainBuf), "[READY] P%d READY", pid + 1);
                    subTxt = "[LB + B] Cancel";
                } else if (opens[c]) {
                    std::snprintf(mainBuf, sizeof(mainBuf), "P%d: CLOSE MENU [B] TO VOTE", pid + 1);
                    subTxt = isMapVote ? "then [LB + A] Open Map  |  [LB + B] Wait"
                                       : "then [LB + A] Go  |  [LB + B] Wait";
                } else {
                    std::snprintf(mainBuf, sizeof(mainBuf),
                        isMapVote ? "P%d: [LB + A] OPEN MAP   |   [LB + B] WAIT"
                                  : "P%d: [LB + A] TRAVEL   |   [LB + B] WAIT",
                        pid + 1);
                    subTxt = isMapVote ? "or press [LB + Down] to agree" : "or activate the door directly";
                }

                const ImVec2 msz = ImGui::CalcTextSize(mainBuf);
                dl->AddText({ cx + (cardW - msz.x) * 0.5f, cardY + 10.0f },
                    voted ? accent : (opens[c] ? Pal::kGold : Pal::kText), mainBuf);

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const ImVec2 ssz = ImGui::CalcTextSize(subTxt);
                dl->AddText({ cx + (cardW - ssz.x) * 0.5f, cardY + 42.0f }, Pal::kTextMuted, subTxt);
                if (g_fontSmall) ImGui::PopFont();
            }

            // Countdown bar along bottom edge
            const float barX = bx + 18.0f;
            const float barW = bw - 36.0f;
            const float barY = by + bh - 14.0f;
            dl->AddRectFilled({ barX, barY }, { barX + barW, barY + 6.0f }, Pal::kBarDeep, 3.0f);
            if (frac > 0.0f) {
                dl->AddRectFilled({ barX, barY }, { barX + barW * frac, barY + 6.0f }, Pal::kGold, 3.0f);
            }
        }

        // ---- Static Constellation VFX & Two-Pane Per-Player Skill Icons ----
        namespace OuroborosVFX
        {
            inline float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
            inline float Hash(std::uint32_t seed)
            {
                seed ^= seed >> 16; seed *= 0x7feb352du;
                seed ^= seed >> 15; seed *= 0x846ca68bu;
                seed ^= seed >> 16;
                return static_cast<float>(seed & 0x00ffffffu) / 16777216.0f;
            }
            inline ImU32 Fade(ImU32 col, float a)
            {
                const auto alpha = static_cast<ImU32>(((col >> IM_COL32_A_SHIFT) & 255u) * Clamp01(a));
                return (col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
            }
            inline void Glow(ImDrawList* dl, ImVec2 p, float radius, ImU32 col, float alpha)
            {
                if (alpha <= 0.0f || radius <= 0.0f) return;
                for (int i = 6; i >= 1; --i) {
                    const float f = static_cast<float>(i) / 6.0f;
                    dl->AddCircleFilled(p, radius * f, Fade(col, alpha * (0.025f + 0.085f * (1.0f - f))), 14);
                }
            }
            inline void Star(ImDrawList* dl, ImVec2 p, float size, ImU32 col, float alpha,
                             float time, std::uint32_t seed, bool learned = false, bool selected = false)
            {
                const float phase = Hash(seed + 23u) * kTau;
                const float pulse = selected
                    ? (0.86f + 0.14f * std::sin(time * 2.2f + phase))
                    : 0.92f;
                Glow(dl, p, size * 5.2f, col, alpha * (selected ? 0.45f : 0.24f) * pulse);
                dl->AddCircleFilled(p, (std::max)(2.1f, size * 0.88f),
                    Fade(learned ? IM_COL32(255, 244, 210, 255) : IM_COL32(236, 249, 255, 255), alpha * pulse), 12);
                dl->AddLine({ p.x - size * 2.4f, p.y }, { p.x + size * 2.4f, p.y }, Fade(col, alpha * pulse * 0.82f), 1.1f);
                dl->AddLine({ p.x, p.y - size * 3.2f }, { p.x, p.y + size * 3.2f }, Fade(col, alpha * pulse * 0.90f), 1.1f);
                if (selected) {
                    for (int half = 0; half < 2; ++half) {
                        dl->PathArcTo(p, size * 3.8f, time * 1.1f + half * kPi, time * 1.1f + half * kPi + 2.05f, 14);
                        dl->PathStroke(Fade(col, 0.94f), 0, 2.0f);
                    }
                }
            }
            inline void Background(ImDrawList* dl, ImVec2 lo, ImVec2 hi, float scale)
            {
                const float bw = hi.x - lo.x;
                const float bh = hi.y - lo.y;
                for (std::uint32_t i = 0; i < 190u; ++i) {
                    const ImVec2 p(lo.x + Hash(i + 1u) * bw,
                                   lo.y + Hash(i + 500u) * bh);
                    const float alpha = 0.18f + 0.56f * Hash(i + 1300u);
                    const ImU32 col = (i % 7u == 0u) ? IM_COL32(236, 221, 191, 255) : IM_COL32(178, 202, 225, 255);
                    dl->AddCircleFilled(p, (0.55f + Hash(i + 900u) * 1.10f) * scale, Fade(col, alpha), 8);
                }
            }
            inline float SegDistSq(ImVec2 p, ImVec2 a, ImVec2 b)
            {
                const float dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy;
                const float t = len > 0.0f ? Clamp01(((p.x - a.x) * dx + (p.y - a.y) * dy) / len) : 0.0f;
                const float x = p.x - a.x - dx * t, y = p.y - a.y - dy * t;
                return x * x + y * y;
            }
            inline void SimplifyContour(const std::vector<ImVec2>& input, std::size_t first, std::size_t last,
                                        float tolSq, std::vector<bool>& keep)
            {
                if (last <= first + 1) return;
                float bestD = tolSq;
                std::size_t bestIdx = 0;
                for (std::size_t i = first + 1; i < last; ++i) {
                    const float d = SegDistSq(input[i], input[first], input[last]);
                    if (d > bestD) { bestD = d; bestIdx = i; }
                }
                if (bestIdx) {
                    keep[bestIdx] = true;
                    SimplifyContour(input, first, bestIdx, tolSq, keep);
                    SimplifyContour(input, bestIdx, last, tolSq, keep);
                }
            }
            inline const std::vector<std::vector<ImVec2>>& CachedContours(int skill, float sourceToScreen)
            {
                struct Cache { int bucket{ -1 }; std::vector<std::vector<ImVec2>> loops; };
                static std::array<Cache, 18> cache;
                const float allowable = 0.35f / (std::max)(0.01f, sourceToScreen);
                const int bucket = static_cast<int>((std::min)(1.5f, allowable) * 16.0f);
                auto& entry = cache[skill];
                if (entry.bucket == bucket) return entry.loops;
                entry.bucket = bucket;
                entry.loops.clear();
                const float tol = static_cast<float>(bucket) / 16.0f;
                const auto& shape = Ouroboros::ConstellationContours::kShapes[skill];
                for (std::uint32_t ci = 0; ci < shape.count; ++ci) {
                    const auto& loop = Ouroboros::ConstellationContours::kLoops[shape.first + ci];
                    if (loop.count < 3) continue;
                    std::vector<ImVec2> orig;
                    orig.reserve(loop.count + 1);
                    for (std::uint32_t pi = 0; pi < loop.count; ++pi) {
                        const auto& pt = Ouroboros::ConstellationContours::kPoints[loop.first + pi];
                        orig.push_back({ static_cast<float>(pt.x), static_cast<float>(pt.y) });
                    }
                    orig.push_back(orig.front());
                    std::size_t opp = 1;
                    float maxD = 0.0f;
                    for (std::size_t i = 1; i < loop.count; ++i) {
                        const float dx = orig[i].x - orig[0].x, dy = orig[i].y - orig[0].y;
                        const float d = dx * dx + dy * dy;
                        if (d > maxD) { maxD = d; opp = i; }
                    }
                    std::vector<bool> keep(orig.size(), false);
                    keep[0] = keep[opp] = keep.back() = true;
                    SimplifyContour(orig, 0, opp, tol * tol, keep);
                    SimplifyContour(orig, opp, loop.count, tol * tol, keep);
                    std::vector<ImVec2> simp;
                    for (std::size_t i = 0; i < loop.count; ++i) {
                        if (keep[i]) simp.push_back(orig[i]);
                    }
                    if (simp.size() < 3) {
                        orig.pop_back();
                        simp = std::move(orig);
                    }
                    entry.loops.push_back(std::move(simp));
                }
                return entry.loops;
            }
            // Static constellation figure outline aligned to star centroid & aspect (no breathing/drift!)
            inline void Outline(ImDrawList* dl, int skill, ImVec2 centre, ImVec2 fit, float alphaMult, float thickness)
            {
                if (skill < 0 || skill >= 18 || fit.x <= 0.0f || fit.y <= 0.0f) return;
                const auto& shape = Ouroboros::ConstellationContours::kShapes[skill];
                const float sw = (std::max)(1.0f, static_cast<float>(shape.maxX - shape.minX));
                const float sh = (std::max)(1.0f, static_cast<float>(shape.maxY - shape.minY));
                const float sc = (std::min)(fit.x / sw, fit.y / sh);
                const float cx = 0.5f * static_cast<float>(shape.minX + shape.maxX);
                const float cy = 0.5f * static_cast<float>(shape.minY + shape.maxY);
                const ImU32 col = (skill < 6)  ? IM_COL32(202, 108, 159, 255)
                                : (skill < 12) ? IM_COL32(131, 193, 149, 255)
                                               : IM_COL32(117, 145, 245, 255);
                const auto& contours = CachedContours(skill, sc);
                std::vector<ImVec2> pts;
                for (const auto& cLoop : contours) {
                    if (cLoop.size() < 3) continue;
                    pts.resize(cLoop.size());
                    for (std::size_t i = 0; i < cLoop.size(); ++i) {
                        pts[i] = { centre.x + (cLoop[i].x - cx) * sc,
                                   centre.y + (cLoop[i].y - cy) * sc };
                    }
                    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), Fade(col, 0.07f * alphaMult), ImDrawFlags_Closed, 4.8f * thickness);
                    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), Fade(col, 0.18f * alphaMult), ImDrawFlags_Closed, 2.2f * thickness);
                    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), Fade(col, 0.58f * alphaMult), ImDrawFlags_Closed, 1.1f * thickness);
                }
            }
            inline void Connection(ImDrawList* dl, ImVec2 a, ImVec2 b, float scale, bool owned, bool active,
                                   float alphaMult, float time, std::uint32_t seed)
            {
                const ImU32 col = owned ? IM_COL32(232, 201, 143, 255)
                                        : (active ? IM_COL32(170, 221, 255, 255) : IM_COL32(113, 158, 196, 255));
                dl->AddLine(a, b, Fade(col, (active ? 0.16f : 0.08f) * alphaMult), (active ? 4.8f : 3.0f) * scale);
                dl->AddLine(a, b, Fade(col, (owned ? 0.85f : (active ? 0.74f : 0.48f)) * alphaMult), (active ? 1.8f : 1.15f) * scale);
                if (alphaMult > 0.5f && (owned || active)) {
                    const float phase = std::fmod(time * (owned ? 0.14f : 0.10f) + Hash(seed) * 10.0f, 1.0f);
                    Glow(dl, { a.x + (b.x - a.x) * phase, a.y + (b.y - a.y) * phase }, 4.6f * scale, col, 0.50f);
                }
            }
            inline void Awakening(ImDrawList* dl, ImVec2 p, float scale, float age)
            {
                if (age < 0.0f || age >= 2.2f) return;
                const ImU32 gold = IM_COL32(255, 218, 150, 255);
                const float burst = Clamp01(age / 0.35f);
                const float decay = Clamp01(1.0f - (age - 0.35f) / 1.85f);
                Glow(dl, p, (28.0f + burst * 48.0f) * scale, gold, decay * 0.65f);
            }
        }

        constexpr std::array<const char*, 18> kSkillDisplayNames = {
            "One-Handed", "Two-Handed", "Marksman",
            "Block", "Smithing", "Heavy Armor",
            "Light Armor", "Pickpocketing", "Lockpicking",
            "Sneak", "Alchemy", "Speechcraft",
            "Alteration", "Conjuration", "Destruction",
            "Illusion", "Restoration", "Enchanting"
        };

        void DrawSkillListIcon(ImDrawList* dl, ImVec2 c, float r, int skillIdx)
        {
            const ImU32 metal  = IM_COL32(204, 212, 218, 240);
            const ImU32 warm   = IM_COL32(214, 186, 126, 240);
            switch (skillIdx) {
            case 0: // One-Handed
                dl->AddLine({ c.x - r * 0.7f, c.y + r * 0.7f }, { c.x + r * 0.75f, c.y - r * 0.75f }, metal, 2.2f);
                dl->AddLine({ c.x - r * 0.35f, c.y + r * 0.05f }, { c.x - r * 0.05f, c.y + r * 0.35f }, warm, 2.4f);
                break;
            case 1: // Two-Handed
                dl->AddLine({ c.x - r * 0.8f, c.y + r * 0.8f }, { c.x + r * 0.85f, c.y - r * 0.85f }, metal, 2.8f);
                dl->AddLine({ c.x - r * 0.45f, c.y - r * 0.05f }, { c.x + r * 0.05f, c.y + r * 0.45f }, warm, 2.6f);
                break;
            case 2: // Marksman
                dl->PathArcTo({ c.x + r * 0.2f, c.y }, r * 0.85f, kPi * 0.65f, kPi * 1.35f, 10);
                dl->PathStroke(warm, 0, 1.8f);
                dl->AddLine({ c.x - r * 0.55f, c.y }, { c.x + r * 0.8f, c.y }, metal, 1.6f);
                break;
            case 3: // Block
                dl->AddCircleFilled(c, r * 0.78f, IM_COL32(126, 118, 100, 235), 14);
                dl->AddCircle(c, r * 0.78f, metal, 14, 1.6f);
                dl->AddCircleFilled(c, r * 0.25f, warm, 8);
                break;
            case 4: // Smithing
                dl->AddQuadFilled({ c.x - r * 0.65f, c.y + r * 0.45f }, { c.x + r * 0.65f, c.y + r * 0.45f },
                                  { c.x + r * 0.42f, c.y - r * 0.35f }, { c.x - r * 0.42f, c.y - r * 0.35f }, metal);
                break;
            case 5: // Heavy Armor
                dl->AddRectFilled({ c.x - r * 0.65f, c.y - r * 0.7f }, { c.x + r * 0.65f, c.y + r * 0.65f }, metal, 2.5f);
                dl->AddLine({ c.x, c.y - r * 0.7f }, { c.x, c.y + r * 0.65f }, IM_COL32(60, 68, 76, 220), 1.4f);
                break;
            case 6: // Light Armor
                dl->AddRectFilled({ c.x - r * 0.58f, c.y - r * 0.65f }, { c.x + r * 0.58f, c.y + r * 0.65f }, warm, 3.0f);
                dl->AddCircleFilled({ c.x, c.y - r * 0.55f }, r * 0.25f, IM_COL32(28, 24, 18, 240), 8);
                break;
            case 7: // Pickpocket
                dl->AddCircleFilled(c, r * 0.55f, warm, 10);
                dl->AddLine({ c.x - r * 0.4f, c.y - r * 0.5f }, { c.x - r * 0.4f, c.y - r * 0.85f }, warm, 1.5f);
                dl->AddLine({ c.x, c.y - r * 0.55f }, { c.x, c.y - r * 0.92f }, warm, 1.5f);
                dl->AddLine({ c.x + r * 0.4f, c.y - r * 0.5f }, { c.x + r * 0.4f, c.y - r * 0.85f }, warm, 1.5f);
                break;
            case 8: // Lockpicking
                dl->AddLine({ c.x - r * 0.7f, c.y + r * 0.65f }, { c.x + r * 0.65f, c.y - r * 0.65f }, metal, 1.8f);
                dl->AddLine({ c.x + r * 0.65f, c.y - r * 0.65f }, { c.x + r * 0.85f, c.y - r * 0.35f }, metal, 1.8f);
                dl->AddCircle({ c.x - r * 0.65f, c.y + r * 0.65f }, r * 0.24f, metal, 8, 1.4f);
                break;
            case 9: // Sneak
                dl->AddTriangleFilled({ c.x, c.y - r * 0.85f }, { c.x - r * 0.72f, c.y + r * 0.65f }, { c.x + r * 0.72f, c.y + r * 0.65f }, IM_COL32(198, 206, 212, 235));
                dl->AddCircleFilled({ c.x, c.y + r * 0.15f }, r * 0.28f, IM_COL32(28, 34, 42, 240), 10);
                break;
            case 10: // Alchemy
                dl->AddCircleFilled({ c.x, c.y + r * 0.25f }, r * 0.55f, IM_COL32(204, 62, 66, 245), 12);
                dl->AddRectFilled({ c.x - r * 0.22f, c.y - r * 0.72f }, { c.x + r * 0.22f, c.y - r * 0.18f }, metal, 1.0f);
                break;
            case 11: // Speech
                dl->AddCircleFilled(c, r * 0.68f, IM_COL32(216, 208, 188, 240), 12);
                dl->AddCircleFilled({ c.x - r * 0.22f, c.y - r * 0.15f }, 1.6f, IM_COL32(24, 24, 24, 255), 6);
                dl->AddCircleFilled({ c.x + r * 0.22f, c.y - r * 0.15f }, 1.6f, IM_COL32(24, 24, 24, 255), 6);
                break;
            case 12: // Alteration
                dl->AddTriangle({ c.x, c.y - r * 0.82f }, { c.x - r * 0.72f, c.y + r * 0.62f }, { c.x + r * 0.72f, c.y + r * 0.62f }, IM_COL32(138, 208, 152, 245), 1.8f);
                dl->AddCircle(c, r * 0.36f, IM_COL32(138, 208, 152, 245), 10, 1.5f);
                break;
            case 13: // Conjuration
                dl->AddCircle({ c.x, c.y }, r * 0.76f, IM_COL32(190, 134, 240, 245), 12, 1.8f);
                dl->AddTriangleFilled({ c.x, c.y - r * 0.45f }, { c.x - r * 0.38f, c.y + r * 0.40f }, { c.x + r * 0.38f, c.y + r * 0.40f }, IM_COL32(190, 134, 240, 210));
                break;
            case 14: // Destruction
                dl->AddTriangleFilled({ c.x, c.y - r * 0.90f }, { c.x - r * 0.58f, c.y + r * 0.65f }, { c.x + r * 0.58f, c.y + r * 0.65f }, IM_COL32(242, 136, 72, 245));
                dl->AddTriangleFilled({ c.x, c.y - r * 0.35f }, { c.x - r * 0.30f, c.y + r * 0.65f }, { c.x + r * 0.30f, c.y + r * 0.65f }, IM_COL32(252, 212, 120, 245));
                break;
            case 15: // Illusion
                dl->AddCircle({ c.x, c.y - r * 0.36f }, r * 0.36f, IM_COL32(126, 214, 198, 245), 10, 1.6f);
                dl->AddCircle({ c.x - r * 0.36f, c.y + r * 0.30f }, r * 0.36f, IM_COL32(126, 214, 198, 245), 10, 1.6f);
                dl->AddCircle({ c.x + r * 0.36f, c.y + r * 0.30f }, r * 0.36f, IM_COL32(126, 214, 198, 245), 10, 1.6f);
                break;
            case 16: // Restoration
                dl->AddQuadFilled({ c.x, c.y - r * 0.85f }, { c.x + r * 0.80f, c.y }, { c.x, c.y + r * 0.85f }, { c.x - r * 0.80f, c.y }, IM_COL32(236, 224, 158, 240));
                dl->AddCircleFilled(c, r * 0.28f, IM_COL32(255, 252, 232, 255), 8);
                break;
            default: // Enchanting
                dl->AddLine({ c.x - r * 0.82f, c.y }, { c.x + r * 0.82f, c.y }, IM_COL32(138, 194, 248, 245), 1.8f);
                dl->AddLine({ c.x, c.y - r * 0.82f }, { c.x, c.y + r * 0.82f }, IM_COL32(138, 194, 248, 245), 1.8f);
                dl->AddCircle(c, r * 0.44f, IM_COL32(138, 194, 248, 245), 10, 1.5f);
                break;
            }
        }

        // ---- Two-Pane Per-Player Skills Menu (Left: 18-Skill List, Right: Static Aligned Constellation + Title/XP + Perk Explainer + HP/MP/SP + Vanilla Level-Up Popup!) ----
        void DrawConstellationSkills(ImDrawList* dl, float x, float y, float w, float h, int pid, PlayerUIState& ps, float /*dt*/)
        {
            const int sk = std::clamp(ps.skillIdx, 0, 17);
            const auto& tr = ps.trees[sk];
            const ImU32 accent = PlayerAccent(pid);
            const ImU32 fill   = PlayerFill(pid);
            const ImU32 gold   = Pal::kGold;
            const float t      = static_cast<float>(g_timeSec);

            const bool listFocused = (ps.skillFocus == SkillFocus::kSkillList);
            const bool treeFocused = (ps.skillFocus == SkillFocus::kPerkTree);

            const float gapX = 8.0f;
            const float leftW = std::clamp(std::floor(w * 0.37f), 198.0f, 320.0f);
            const float rightX = x + leftW + gapX;
            const float rightW = (std::max)(180.0f, w - leftW - gapX);

            // =========================================================================
            // LEFT PANE: PERK POINTS HEADER + ALL 18 SKILLS LIST
            // =========================================================================
            dl->AddRectFilled({ x, y }, { x + leftW, y + h }, IM_COL32(11, 14, 13, 242), 5.0f);
            dl->AddRect({ x, y }, { x + leftW, y + h }, listFocused ? accent : Pal::kBorder, 5.0f, 0, listFocused ? 1.7f : 1.0f);

            const float hdrH = 38.0f;
            dl->AddRectFilled({ x + 1.0f, y + 1.0f }, { x + leftW - 1.0f, y + hdrH }, IM_COL32(22, 26, 22, 245), 4.0f);
            dl->AddLine({ x + 6.0f, y + hdrH }, { x + leftW - 6.0f, y + hdrH }, IM_COL32(168, 150, 96, 120), 1.1f);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            dl->AddText({ x + 10.0f, y + 10.0f }, Pal::kTextMuted, "PERK POINTS:");
            if (g_fontSmall) ImGui::PopFont();
            char ptStr[24];
            std::snprintf(ptStr, sizeof(ptStr), "%u", ps.hud.perkPoints);
            const auto ptsz = ImGui::CalcTextSize(ptStr);
            dl->AddText({ x + leftW - ptsz.x - 12.0f, y + (hdrH - ptsz.y) * 0.5f },
                ps.hud.perkPoints > 0 ? gold : Pal::kTextDim, ptStr);

            const float footHintH = 26.0f;
            const float listTop = y + hdrH + 4.0f;
            const float listBot = y + h - footHintH - 4.0f;
            const float listAvailH = (std::max)(120.0f, listBot - listTop);
            const float rowH = std::clamp(std::floor(listAvailH / 18.0f), 22.0f, 36.0f);
            const int visSkills = std::clamp(static_cast<int>(std::floor(listAvailH / rowH)), 1, 18);

            if (sk < ps.skillListFirst) ps.skillListFirst = sk;
            else if (sk >= ps.skillListFirst + visSkills) ps.skillListFirst = sk - visSkills + 1;
            ps.skillListFirst = std::clamp(ps.skillListFirst, 0, (std::max)(0, 18 - visSkills));

            dl->PushClipRect({ x + 2.0f, listTop }, { x + leftW - 2.0f, listBot }, true);
            for (int vi = 0; vi < visSkills && (ps.skillListFirst + vi) < 18; ++vi) {
                const int idx = ps.skillListFirst + vi;
                const auto& stTree = ps.trees[idx];
                const bool isSel = (idx == sk);
                const float ry = listTop + static_cast<float>(vi) * rowH;

                if (isSel) {
                    dl->AddRectFilled({ x + 4.0f, ry + 1.0f }, { x + leftW - 4.0f, ry + rowH - 1.0f },
                        listFocused ? fill : IM_COL32(30, 38, 34, 210), 3.0f);
                    dl->AddRect({ x + 4.0f, ry + 1.0f }, { x + leftW - 4.0f, ry + rowH - 1.0f },
                        listFocused ? accent : Pal::kBorderHi, 3.0f, 0, listFocused ? 1.5f : 1.0f);
                } else {
                    dl->AddLine({ x + 10.0f, ry + rowH }, { x + leftW - 10.0f, ry + rowH }, IM_COL32(255, 255, 255, 14), 1.0f);
                }

                // Skill emblem
                const float icR = (std::min)(9.5f, rowH * 0.34f);
                DrawSkillListIcon(dl, { x + 20.0f, ry + rowH * 0.5f }, icR, idx);

                // Check if any perk in this skill tree can currently be unlocked
                bool hasUnlockable = false;
                for (const auto& nd : stTree.nodes) {
                    if (nd.canUnlock) { hasUnlockable = true; break; }
                }

                // Right-side level number + optional green/gold '+' indicator
                const float plusReserve = hasUnlockable ? 18.0f : 6.0f;
                if (hasUnlockable) {
                    const float px = x + leftW - 15.0f;
                    const float py = ry + rowH * 0.5f;
                    const ImU32 plusCol = IM_COL32(126, 226, 136, 255);
                    dl->AddLine({ px - 4.5f, py }, { px + 4.5f, py }, plusCol, 2.2f);
                    dl->AddLine({ px, py - 4.5f }, { px, py + 4.5f }, plusCol, 2.2f);
                }

                char lvlBuf[16];
                std::snprintf(lvlBuf, sizeof(lvlBuf), "%d", static_cast<int>(std::round(stTree.level)));
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const auto lsz = ImGui::CalcTextSize(lvlBuf);
                const float lvlX = x + leftW - plusReserve - lsz.x - 4.0f;
                dl->AddText({ lvlX, ry + (rowH - lsz.y) * 0.5f }, isSel ? gold : Pal::kTextMuted, lvlBuf);

                // Skill Name clipped cleanly before level
                const float nmX = x + 36.0f;
                dl->PushClipRect({ nmX, ry }, { lvlX - 4.0f, ry + rowH }, true);
                dl->AddText({ nmX, ry + (rowH - lsz.y) * 0.5f },
                    isSel ? (listFocused ? accent : Pal::kText) : Pal::kText, kSkillDisplayNames[idx]);
                dl->PopClipRect();
                if (g_fontSmall) ImGui::PopFont();
            }
            dl->PopClipRect();

            // Left pane footer prompt
            dl->AddLine({ x + 6.0f, listBot + 2.0f }, { x + leftW - 6.0f, listBot + 2.0f }, IM_COL32(128, 136, 126, 70), 1.0f);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            const char* leftHint = listFocused ? "[A] Control Perk Tree" : "[B] Back to Skill List";
            const auto lhsz = ImGui::CalcTextSize(leftHint);
            dl->AddText({ x + (leftW - lhsz.x) * 0.5f, y + h - footHintH + 4.0f },
                listFocused ? accent : gold, leftHint);
            if (g_fontSmall) ImGui::PopFont();

            // =========================================================================
            // RIGHT PANE:
            //   1) Top: Static Aligned Constellation View
            //   2) Middle: Centered SKILL NAME + LEVEL + Thin XP Bar with center pip
            //   3) Lower: Perk / Skill Explainer
            //   4) Very Bottom: MP / HP / SP / Perk Points strip
            // =========================================================================
            const float statsBarH = 34.0f;
            const float expH      = 92.0f;
            const float bannerH   = 46.0f;
            const float mapH      = (std::max)(140.0f, h - bannerH - expH - statsBarH - 12.0f);

            const ImVec2 mLo{ rightX, y };
            const ImVec2 mHi{ rightX + rightW, y + mapH };

            // 1) Deep Night-Sky Cosmos Background
            dl->AddRectFilledMultiColor(mLo, mHi,
                IM_COL32(6, 12, 20, 250), IM_COL32(8, 16, 26, 250),
                IM_COL32(12, 26, 28, 250), IM_COL32(8, 18, 22, 250));
            dl->AddRect(mLo, mHi, treeFocused ? accent : Pal::kBorder, 5.0f, 0, treeFocused ? 1.8f : 1.0f);

            dl->PushClipRect({ mLo.x + 2.0f, mLo.y + 2.0f }, { mHi.x - 2.0f, mHi.y - 2.0f }, true);
            const ImVec2 canvCenter{ mLo.x + rightW * 0.5f, mLo.y + mapH * 0.5f };
            const ImU32 nebCol = (sk < 6)  ? IM_COL32(170, 92, 138, 255)
                               : (sk < 12) ? IM_COL32( 86, 178, 146, 255)
                                           : IM_COL32( 74, 152, 198, 255);
            OuroborosVFX::Glow(dl, canvCenter, (std::min)(rightW, mapH) * 0.52f, nebCol, 0.36f);
            OuroborosVFX::Background(dl, mLo, mHi, 1.0f);

            const float fitW = (std::max)(80.0f, rightW - 64.0f);
            const float fitH = (std::max)(80.0f, mapH - 44.0f);

            if (!tr.nodes.empty()) {
                float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
                for (const auto& nd : tr.nodes) {
                    minX = (std::min)(minX, nd.x); maxX = (std::max)(maxX, nd.x);
                    minY = (std::min)(minY, nd.y); maxY = (std::max)(maxY, nd.y);
                }
                const float spanX = (std::max)(0.05f, maxX - minX);
                const float spanY = (std::max)(0.05f, maxY - minY);
                // Uniform scale preserves true authored geometry & silhouette alignment (never squashed!)
                const float uniScale = (std::min)(fitW / spanX, fitH / spanY);
                const float midX = 0.5f * (minX + maxX);
                const float midY = 0.5f * (minY + maxY);

                std::vector<ImVec2> sPos(tr.nodes.size());
                float sLoX = 1e9f, sHiX = -1e9f, sLoY = 1e9f, sHiY = -1e9f;
                for (std::size_t i = 0; i < tr.nodes.size(); ++i) {
                    const float px = canvCenter.x + (tr.nodes[i].x - midX) * uniScale;
                    const float py = canvCenter.y + (tr.nodes[i].y - midY) * uniScale;
                    sPos[i] = { px, py };
                    sLoX = (std::min)(sLoX, px); sHiX = (std::max)(sHiX, px);
                    sLoY = (std::min)(sLoY, py); sHiY = (std::max)(sHiY, py);
                }

                // Static constellation silhouette centered directly on the star sign's centroid & bounds
                const ImVec2 starCent{ 0.5f * (sLoX + sHiX), 0.5f * (sLoY + sHiY) };
                const float starSpanW = (std::max)(sHiX - sLoX, fitW * 0.45f);
                const float starSpanH = (std::max)(sHiY - sLoY, fitH * 0.45f);
                const ImVec2 outlineFit{
                    (std::min)(rightW - 18.0f, starSpanW * 1.24f),
                    (std::min)(mapH - 14.0f, starSpanH * 1.24f)
                };
                OuroborosVFX::Outline(dl, sk, starCent, outlineFit, 0.92f, 1.1f);

                const int sel = std::clamp(ps.perkIdx, 0, static_cast<int>(tr.nodes.size()) - 1);

                // Perk Connections
                std::unordered_set<std::uint64_t> drawnEdges;
                for (int i = 0; i < static_cast<int>(tr.nodes.size()); ++i) {
                    for (int ch : tr.nodes[i].children) {
                        if (ch < 0 || ch >= static_cast<int>(tr.nodes.size())) continue;
                        const auto loE = static_cast<std::uint64_t>((std::min)(i, ch));
                        const auto hiE = static_cast<std::uint64_t>((std::max)(i, ch));
                        if (!drawnEdges.insert((loE << 32) | hiE).second) continue;

                        const bool bothOwned = (tr.nodes[i].ownedRanks > 0 && tr.nodes[ch].ownedRanks > 0);
                        const bool isAct = treeFocused && (i == sel || ch == sel);
                        OuroborosVFX::Connection(dl, sPos[i], sPos[ch], 1.1f, bothOwned, isAct, 1.0f, t,
                            tr.nodes[i].baseID ^ tr.nodes[ch].baseID);
                    }
                }

                // Perk Stars & Labels
                ImVec2 awakeningPos{};
                bool awakeningShow = false;
                for (int i = 0; i < static_cast<int>(tr.nodes.size()); ++i) {
                    const auto& nd = tr.nodes[i];
                    const bool isSel = treeFocused && (i == sel);
                    const bool learned = (nd.ownedRanks > 0);
                    const ImU32 col = learned ? IM_COL32(255, 218, 153, 255)
                                              : (nd.canUnlock ? IM_COL32(142, 236, 170, 255) : IM_COL32(142, 178, 220, 255));
                    const float sz = isSel ? 6.4f : (learned ? 4.8f : 3.8f);
                    OuroborosVFX::Star(dl, sPos[i], sz, col, (learned || nd.canUnlock || isSel) ? 1.0f : 0.85f, t, nd.baseID, learned, isSel);

                    if (nd.maxRanks > 1) {
                        const int pips = (std::min)(8, nd.maxRanks);
                        const float pipW = static_cast<float>(pips - 1) * 6.5f;
                        for (int p = 0; p < pips; ++p) {
                            dl->AddCircleFilled({ sPos[i].x - pipW * 0.5f + static_cast<float>(p) * 6.5f, sPos[i].y + 13.0f },
                                2.1f, p < nd.ownedRanks ? gold : IM_COL32(77, 99, 118, 255), 8);
                        }
                    }

                    if (nd.baseID == ps.unlockPulsePerk) {
                        awakeningPos = sPos[i];
                        awakeningShow = true;
                    }

                    if (isSel || learned) {
                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                        const auto lsz = ImGui::CalcTextSize(nd.name.c_str());
                        const float lx = std::clamp(sPos[i].x - lsz.x * 0.5f, mLo.x + 8.0f, mHi.x - lsz.x - 8.0f);
                        const float ly = std::clamp(sPos[i].y + (nd.maxRanks > 1 ? 18.0f : 12.0f), mLo.y + 6.0f, mHi.y - lsz.y - 6.0f);
                        if (isSel) {
                            dl->AddRectFilled({ lx - 7.0f, ly - 2.0f }, { lx + lsz.x + 7.0f, ly + lsz.y + 2.0f }, IM_COL32(5, 9, 15, 228), 4.0f);
                            dl->AddRect({ lx - 7.0f, ly - 2.0f }, { lx + lsz.x + 7.0f, ly + lsz.y + 2.0f }, accent, 4.0f, 0, 1.3f);
                        }
                        dl->AddText({ lx, ly }, isSel ? accent : IM_COL32(216, 210, 186, 210), nd.name.c_str());
                        if (g_fontSmall) ImGui::PopFont();
                    }
                }

                if (awakeningShow) {
                    OuroborosVFX::Awakening(dl, awakeningPos, 1.15f, static_cast<float>(g_timeSec - ps.unlockPulseAt));
                }
            } else {
                OuroborosVFX::Outline(dl, sk, canvCenter, { fitW * 0.85f, fitH * 0.85f }, 0.90f, 1.1f);
            }
            dl->PopClipRect();

            // 2) Centered SKILL NAME + LEVEL + Thin Vanilla Hairline XP Bar
            const float banY = mHi.y + 4.0f;
            char nameOnly[48], lvlOnly[24];
            std::snprintf(nameOnly, sizeof(nameOnly), "%s", kSkillNames[sk]);
            std::snprintf(lvlOnly, sizeof(lvlOnly), " %d", static_cast<int>(std::round(tr.level)));
            if (g_fontTitle) ImGui::PushFont(g_fontTitle);
            const auto nsz = ImGui::CalcTextSize(nameOnly);
            const auto vsz = ImGui::CalcTextSize(lvlOnly);
            const float totW = nsz.x + vsz.x;
            const float tx0 = rightX + (rightW - totW) * 0.5f;
            dl->AddText({ tx0, banY + 2.0f }, IM_COL32(236, 236, 230, 255), nameOnly);
            dl->AddText({ tx0 + nsz.x, banY + 2.0f }, gold, lvlOnly);
            if (g_fontTitle) ImGui::PopFont();

            const float lineY = banY + bannerH - 10.0f;
            const float xpBarW = rightW - 36.0f;
            const float xpX0 = rightX + 18.0f;
            dl->AddLine({ xpX0, lineY }, { xpX0 + xpBarW, lineY }, IM_COL32(140, 152, 146, 110), 1.5f);
            if (tr.xpFrac > 0.005f) {
                dl->AddLine({ xpX0, lineY }, { xpX0 + xpBarW * tr.xpFrac, lineY }, IM_COL32(218, 236, 246, 235), 2.5f);
            }
            // Centered glowing star pip on the divider line (matching vanilla/reference screenshot!)
            const ImVec2 midPip{ rightX + rightW * 0.5f, lineY };
            OuroborosVFX::Glow(dl, midPip, 10.0f, IM_COL32(220, 240, 255, 255), 0.45f);
            dl->AddCircleFilled(midPip, 3.2f, IM_COL32(246, 250, 255, 255), 10);

            // 3) Lower Band: Centered Perk / Skill Explainer
            const float expY = banY + bannerH + 2.0f;
            dl->AddRectFilled({ rightX, expY }, { rightX + rightW, expY + expH }, IM_COL32(10, 14, 15, 218), 4.0f);
            dl->AddRect({ rightX, expY }, { rightX + rightW, expY + expH }, Pal::kBorder, 4.0f, 0, 1.0f);

            if (treeFocused && !tr.nodes.empty()) {
                const auto& selN = tr.nodes[std::clamp(ps.perkIdx, 0, static_cast<int>(tr.nodes.size()) - 1)];
                char pTitle[128];
                std::snprintf(pTitle, sizeof(pTitle), "%s  (%d/%d)", selN.name.c_str(), selN.ownedRanks, selN.maxRanks);

                const char* badgeTxt = nullptr;
                ImU32 badgeCol = Pal::kTextMuted;
                if (selN.nextID == 0) {
                    badgeTxt = "LEARNED";
                    badgeCol = gold;
                } else if (selN.canUnlock) {
                    badgeTxt = "[A] UNLOCK PERK";
                    badgeCol = IM_COL32(142, 236, 170, 255);
                } else if (ps.hud.perkPoints == 0) {
                    badgeTxt = "NO PERK POINTS";
                    badgeCol = Pal::kTextDim;
                } else {
                    badgeTxt = "REQUIREMENTS NOT MET";
                    badgeCol = Pal::kTextDim;
                }

                const auto ptsz2 = ImGui::CalcTextSize(pTitle);
                dl->PushClipRect({ rightX + 8.0f, expY + 4.0f }, { rightX + rightW - 8.0f, expY + expH - 4.0f }, true);
                dl->AddText({ rightX + (std::max)(8.0f, (rightW - ptsz2.x) * 0.5f), expY + 6.0f },
                    selN.ownedRanks > 0 ? gold : (selN.canUnlock ? accent : Pal::kText), pTitle);

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                if (badgeTxt) {
                    const auto bsz = ImGui::CalcTextSize(badgeTxt);
                    dl->AddText({ rightX + (rightW - bsz.x) * 0.5f, expY + 26.0f }, badgeCol, badgeTxt);
                }
                const char* pDesc = selN.desc.empty() ? "No perk description available." : selN.desc.c_str();
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), { rightX + 12.0f, expY + 46.0f },
                    Pal::kTextMuted, pDesc, nullptr, rightW - 24.0f);
                if (g_fontSmall) ImGui::PopFont();
                dl->PopClipRect();
            } else {
                int ownedCount = 0;
                for (const auto& nd : tr.nodes) if (nd.ownedRanks > 0) ++ownedCount;
                dl->PushClipRect({ rightX + 10.0f, expY + 4.0f }, { rightX + rightW - 10.0f, expY + expH - 4.0f }, true);
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const char* skDesc = tr.desc.empty()
                    ? "Press [A] or [Right] to navigate the perks inside this constellation."
                    : tr.desc.c_str();
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), { rightX + 14.0f, expY + 8.0f },
                    Pal::kTextMuted, skDesc, nullptr, rightW - 28.0f);
                char subInf[96];
                std::snprintf(subInf, sizeof(subInf), "%d / %d Perks Unlocked   |   [A] Edit Perks",
                    ownedCount, static_cast<int>(tr.nodes.size()));
                const auto ssz = ImGui::CalcTextSize(subInf);
                dl->AddText({ rightX + (std::max)(10.0f, (rightW - ssz.x) * 0.5f), expY + expH - ssz.y - 6.0f },
                    accent, subInf);
                if (g_fontSmall) ImGui::PopFont();
                dl->PopClipRect();
            }

            // 4) Bottom Strip: Magicka / Health / Stamina Amounts + Perk Points (plus Level-Up prompt button if pending!)
            const float botY = expY + expH + 4.0f;
            dl->AddRectFilled({ rightX, botY }, { rightX + rightW, y + h }, IM_COL32(12, 16, 15, 236), 4.0f);
            dl->AddRect({ rightX, botY }, { rightX + rightW, y + h }, Pal::kBorder, 4.0f, 0, 1.0f);

            const float actualBotH = (y + h) - botY;
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            char mpTxt[32], hpTxt[32], spTxt[32], pkTxt[24];
            std::snprintf(mpTxt, sizeof(mpTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.mp), (std::max)(1.0f, ps.hud.mpMax));
            std::snprintf(hpTxt, sizeof(hpTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.hp), (std::max)(1.0f, ps.hud.hpMax));
            std::snprintf(spTxt, sizeof(spTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.sp), (std::max)(1.0f, ps.hud.spMax));
            std::snprintf(pkTxt, sizeof(pkTxt), "%u", ps.hud.perkPoints);

            struct StatCol { ImU32 dot; const char* txt; ImU32 tcol; };
            const StatCol cols[4] = {
                { Pal::kMagickaTop, mpTxt, IM_COL32(174, 218, 236, 255) },
                { Pal::kHealthTop,  hpTxt, IM_COL32(236, 168, 168, 255) },
                { Pal::kStaminaTop, spTxt, IM_COL32(168, 230, 180, 255) },
                { gold,             pkTxt, gold }
            };
            const int numCols = ps.hud.pendingLevelUp ? 5 : 4;
            const float cellW = rightW / static_cast<float>(numCols);
            for (int c = 0; c < 4; ++c) {
                const auto csz = ImGui::CalcTextSize(cols[c].txt);
                const float cx0 = rightX + static_cast<float>(c) * cellW + cellW * 0.5f;
                const float tot = 12.0f + csz.x;
                const float sx = cx0 - tot * 0.5f;
                const float sy = botY + (actualBotH - csz.y) * 0.5f;
                dl->AddCircleFilled({ sx + 4.0f, botY + actualBotH * 0.5f }, 4.0f, cols[c].dot, 10);
                dl->AddText({ sx + 12.0f, sy }, cols[c].tcol, cols[c].txt);
            }
            if (ps.hud.pendingLevelUp) {
                const float lx0 = rightX + 4.0f * cellW + 4.0f;
                const float lx1 = rightX + rightW - 4.0f;
                const char* luLbl = "[Y] LVL UP";
                const auto lsz2 = ImGui::CalcTextSize(luLbl);
                dl->AddRectFilled({ lx0, botY + 4.0f }, { lx1, botY + actualBotH - 4.0f }, IM_COL32(62, 52, 24, 245), 3.0f);
                dl->AddRect({ lx0, botY + 4.0f }, { lx1, botY + actualBotH - 4.0f }, gold, 3.0f, 0, 1.3f);
                dl->AddText({ lx0 + (lx1 - lx0 - lsz2.x) * 0.5f, botY + (actualBotH - lsz2.y) * 0.5f }, gold, luLbl);
            }
            if (g_fontSmall) ImGui::PopFont();

            // =========================================================================
            // VANILLA-STYLE PER-PLAYER LEVEL-UP ATTRIBUTE POPUP (IN-HALF ONLY!)
            // =========================================================================
            if (ps.skillFocus == SkillFocus::kLevelUpModal && ps.hud.pendingLevelUp) {
                dl->AddRectFilled({ x, y }, { x + w, y + h }, IM_COL32(4, 7, 9, 178), 5.0f);

                const float mw = (std::min)(w - 28.0f, 520.0f);
                const float mh = 186.0f;
                const float mx0 = x + (w - mw) * 0.5f;
                const float my0 = y + (h - mh) * 0.5f;

                dl->AddRectFilled({ mx0, my0 }, { mx0 + mw, my0 + mh }, IM_COL32(16, 20, 18, 250), 7.0f);
                dl->AddRect({ mx0, my0 }, { mx0 + mw, my0 + mh }, gold, 7.0f, 0, 2.0f);

                if (g_fontTitle) ImGui::PushFont(g_fontTitle);
                const char* luTitle = "LEVEL UP!";
                const auto ltsz = ImGui::CalcTextSize(luTitle);
                dl->AddText({ mx0 + (mw - ltsz.x) * 0.5f, my0 + 12.0f }, gold, luTitle);
                if (g_fontTitle) ImGui::PopFont();

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const char* sub = "Select an attribute to increase (+10) & gain +1 Perk Point:";
                const auto sbsz = ImGui::CalcTextSize(sub);
                dl->AddText({ mx0 + (std::max)(10.0f, (mw - sbsz.x) * 0.5f), my0 + 44.0f }, Pal::kTextMuted, sub);

                // Match vanilla/reference order: Health (0) | Stamina (2) | Magicka (1)
                struct AttrOpt { int choice; const char* name; float curMax; ImU32 col; ImU32 dark; };
                const AttrOpt opts[3] = {
                    { 0, "Health",  ps.hud.hpMax, Pal::kHealthTop,  IM_COL32(58, 24, 24, 235) },
                    { 2, "Stamina", ps.hud.spMax, Pal::kStaminaTop, IM_COL32(26, 54, 32, 235) },
                    { 1, "Magicka", ps.hud.mpMax, Pal::kMagickaTop, IM_COL32(24, 46, 58, 235) }
                };
                const float pGap = 10.0f;
                const float bw = (mw - 32.0f - pGap * 2.0f) / 3.0f;
                const float by1 = my0 + 72.0f;
                const float bh1 = 74.0f;

                for (int oi = 0; oi < 3; ++oi) {
                    const bool isPick = (ps.lvlAttrChoice == opts[oi].choice);
                    const float px0 = mx0 + 16.0f + static_cast<float>(oi) * (bw + pGap);
                    const float px1 = px0 + bw;
                    dl->AddRectFilled({ px0, by1 }, { px1, by1 + bh1 },
                        isPick ? opts[oi].dark : IM_COL32(20, 24, 22, 220), 5.0f);
                    dl->AddRect({ px0, by1 }, { px1, by1 + bh1 },
                        isPick ? opts[oi].col : Pal::kBorder, 5.0f, 0, isPick ? 2.2f : 1.0f);

                    const auto nsz2 = ImGui::CalcTextSize(opts[oi].name);
                    dl->AddText({ px0 + (bw - nsz2.x) * 0.5f, by1 + 12.0f },
                        isPick ? opts[oi].col : Pal::kText, opts[oi].name);

                    char valBuf[32];
                    std::snprintf(valBuf, sizeof(valBuf), "%.0f -> %.0f", opts[oi].curMax, opts[oi].curMax + 10.0f);
                    const auto vsz2 = ImGui::CalcTextSize(valBuf);
                    dl->AddText({ px0 + (bw - vsz2.x) * 0.5f, by1 + 38.0f },
                        isPick ? Pal::kText : Pal::kTextMuted, valBuf);
                }

                const char* ftr = "[D-Pad L/R] Select   [A] Confirm   [B] Later";
                const auto fsz = ImGui::CalcTextSize(ftr);
                dl->AddText({ mx0 + (mw - fsz.x) * 0.5f, my0 + mh - 28.0f }, Pal::kTextMuted, ftr);
                if (g_fontSmall) ImGui::PopFont();
            }
        }

        // ---- 6-Column Pure Grid Renderer (Shared by Inventory Grid AND Container/Loot Grid — ZERO Right-Side Stats!) ----
        void DrawPureItemGrid(ImDrawList* dl, float cx, float cy, float cw, float ch, int pid,
                              PlayerUIState& ps, const std::vector<ItemSnap>& sourceItems,
                              int& ioSelIdx, int& ioFirstRow, bool isLootMode)
        {
            const ImU32 accent = PlayerAccent(pid);
            const ImU32 fill   = PlayerFill(pid);

            static constexpr const char* kCatNames[6] = { "ALL", "WEAPONS", "ARMOR", "POTIONS", "BOOKS", "MISC" };
            const float catH = 38.0f;
            dl->AddRectFilled({ cx, cy }, { cx + cw, cy + catH }, Pal::kPanelHeader, 5.0f);
            dl->AddRect({ cx, cy }, { cx + cw, cy + catH }, Pal::kBorder, 5.0f, 0, 1.0f);

            char catBuf[96];
            if (isLootMode) {
                std::snprintf(catBuf, sizeof(catBuf), "%s%s   |   < LT  %s  RT >",
                    ps.containerIsSteal ? "[STEAL] " : "",
                    ps.containerName.empty() ? "CONTAINER" : ps.containerName.c_str(),
                    kCatNames[static_cast<int>(ps.itemCat)]);
            } else if (ps.containerHandle) {
                std::snprintf(catBuf, sizeof(catBuf), "STORING -> %s   |   < LT  %s  RT >",
                    ps.containerName.empty() ? "CONTAINER" : ps.containerName.c_str(),
                    kCatNames[static_cast<int>(ps.itemCat)]);
            } else {
                std::snprintf(catBuf, sizeof(catBuf), "< LT   %s   RT >", kCatNames[static_cast<int>(ps.itemCat)]);
            }
            dl->PushClipRect({ cx + 6.0f, cy }, { cx + cw - 6.0f, cy + catH }, true);
            dl->AddText({ cx + 12.0f, cy + 7.0f }, ps.containerIsSteal && isLootMode ? Pal::kHostile : accent, catBuf);
            dl->PopClipRect();

            // Bottom Detail Strip + Compact Carry/Gold Footer (Full width, ZERO side column!)
            const float footH = 32.0f;
            const float detailH = 82.0f;
            const float footY = cy + ch - footH;
            const float detailY = footY - detailH - 6.0f;

            const auto filt = FilterItemsList(sourceItems, ps.itemCat);
            const int count = static_cast<int>(filt.size());
            ioSelIdx = (count > 0) ? std::clamp(ioSelIdx, 0, count - 1) : 0;

            const int cols = 6;
            const float gap = 8.0f;
            const float gridTop = cy + catH + 8.0f;
            const float gridBot = detailY - 8.0f;
            const float availW = cw - 12.0f;
            const float cellSz = std::floor((availW - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
            const float stride = cellSz + gap;
            const int visRows = (std::max)(1, static_cast<int>(std::floor((gridBot - gridTop + gap) / stride)));
            const int totalRows = (count > 0) ? ((count + cols - 1) / cols) : 1;

            const int selRow = (count > 0) ? (ioSelIdx / cols) : 0;
            if (selRow < ioFirstRow) ioFirstRow = selRow;
            if (selRow >= ioFirstRow + visRows) ioFirstRow = selRow - visRows + 1;
            ioFirstRow = std::clamp(ioFirstRow, 0, (std::max)(0, totalRows - visRows));

            dl->PushClipRect({ cx, gridTop }, { cx + cw, gridBot }, true);
            for (int r = 0; r < visRows; ++r) {
                const int rowIdx = ioFirstRow + r;
                if (rowIdx >= totalRows) break;
                for (int c = 0; c < cols; ++c) {
                    const int flat = rowIdx * cols + c;
                    const float x0 = cx + static_cast<float>(c) * stride;
                    const float y0 = gridTop + static_cast<float>(r) * stride;
                    if (y0 + cellSz > gridBot + 2.0f) break;

                    const ImVec2 slo{ x0, y0 };
                    const ImVec2 shi{ x0 + cellSz, y0 + cellSz };

                    if (flat >= count) {
                        dl->AddRectFilled(slo, shi, IM_COL32(13, 18, 16, 130), 5.0f);
                        dl->AddRect(slo, shi, IM_COL32(92, 102, 92, 48), 5.0f, 0, 1.0f);
                        continue;
                    }

                    const auto& it = sourceItems[filt[flat]];
                    const bool isSel = (flat == ioSelIdx);

                    const ImU32 bgCol = isSel ? fill : (it.worn ? IM_COL32(28, 52, 44, 215) : Pal::kSlotBg);
                    dl->AddRectFilled(slo, shi, bgCol, 5.0f);
                    if (it.isEnchanted && !isSel) {
                        dl->AddRectFilled({ slo.x + 2.0f, slo.y + 2.0f }, { shi.x - 2.0f, shi.y - 2.0f },
                            IM_COL32(52, 82, 146, 56), 4.0f);
                    }
                    dl->AddRect(slo, shi,
                        isSel ? accent : (it.worn ? PlayerAccentDim(pid) : Pal::kBorder),
                        5.0f, 0, isSel ? 2.6f : (it.worn ? 1.6f : 1.0f));

                    DrawItemVectorIcon(dl, { x0 + cellSz * 0.5f, y0 + cellSz * 0.48f }, cellSz, it, accent);

                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    if (it.worn) {
                        const char* wt = (it.wornRight && it.wornLeft) ? "LR"
                                       : (it.wornRight ? "R" : (it.wornLeft ? "L" : "E"));
                        dl->AddText({ x0 + 5.0f, y0 + 3.0f }, accent, wt);
                    }
                    if (it.count > 1) {
                        char cb[16];
                        std::snprintf(cb, sizeof(cb), "%d", it.count);
                        const auto csz = ImGui::CalcTextSize(cb);
                        dl->AddText({ shi.x - csz.x - 5.0f, shi.y - csz.y - 3.0f }, Pal::kText, cb);
                    }
                    if (g_fontSmall) ImGui::PopFont();
                }
            }
            if (count == 0) {
                dl->AddText({ cx + 16.0f, gridTop + 16.0f }, Pal::kTextDim,
                    isLootMode ? "Container is empty." : "No items in this category.");
            }
            dl->PopClipRect();

            // Grid Scrollbar
            if (totalRows > visRows) {
                const float trackH = gridBot - gridTop;
                const float thumbH = (std::max)(26.0f, trackH * (static_cast<float>(visRows) / static_cast<float>(totalRows)));
                const float frac = static_cast<float>(ioFirstRow) / static_cast<float>((std::max)(1, totalRows - visRows));
                const float ty0 = gridTop + (trackH - thumbH) * frac;
                dl->AddRectFilled({ cx + cw - 7.0f, gridTop }, { cx + cw - 3.0f, gridBot }, IM_COL32(255, 255, 255, 24), 2.0f);
                dl->AddRectFilled({ cx + cw - 7.0f, ty0 }, { cx + cw - 3.0f, ty0 + thumbH }, accent, 2.0f);
            }

            // Detail Box for Focused Tile
            dl->AddRectFilled({ cx, detailY }, { cx + cw, detailY + detailH }, Pal::kCardBg, 5.0f);
            dl->AddRect({ cx, detailY }, { cx + cw, detailY + detailH }, Pal::kBorder, 5.0f, 0, 1.0f);
            if (count > 0) {
                const auto& selIt = sourceItems[filt[ioSelIdx]];
                std::string title = selIt.name;
                if (selIt.count > 1) title += "  (x" + std::to_string(selIt.count) + ")";
                dl->PushClipRect({ cx + 8.0f, detailY + 4.0f }, { cx + cw - 8.0f, detailY + 34.0f }, true);
                dl->AddText({ cx + 12.0f, detailY + 6.0f }, selIt.worn ? accent : Pal::kText, title.c_str());
                dl->PopClipRect();

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                char statLine[128];
                if (selIt.isWeapon)
                    std::snprintf(statLine, sizeof(statLine), "DMG %.0f   |   WT %.1f   |   VAL %d G", selIt.statVal, selIt.weight, selIt.value);
                else if (selIt.isArmor)
                    std::snprintf(statLine, sizeof(statLine), "ARMOR %.0f   |   WT %.1f   |   VAL %d G", selIt.statVal, selIt.weight, selIt.value);
                else
                    std::snprintf(statLine, sizeof(statLine), "WT %.1f   |   VAL %d G", selIt.weight, selIt.value);
                dl->AddText({ cx + 12.0f, detailY + 34.0f }, accent, statLine);

                if (!selIt.effectDesc.empty()) {
                    dl->PushClipRect({ cx + 10.0f, detailY + 56.0f }, { cx + cw - 10.0f, detailY + detailH - 3.0f }, true);
                    dl->AddText({ cx + 12.0f, detailY + 57.0f }, Pal::kTextMuted, selIt.effectDesc.c_str());
                    dl->PopClipRect();
                }
                if (g_fontSmall) ImGui::PopFont();
            }

            // Bottom Footer (Carry Weight | Gold)
            dl->AddLine({ cx, footY - 3.0f }, { cx + cw, footY - 3.0f }, Pal::kBorder, 1.0f);
            char footBuf[128];
            std::snprintf(footBuf, sizeof(footBuf), "Weight %.0f / %.0f     Armor %.0f     Gold %d",
                ps.hud.carry, ps.hud.carryMax, ps.hud.armorRating, ps.hud.gold);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            dl->AddText({ cx + 10.0f, footY + 4.0f }, Pal::kTextMuted, footBuf);
            if (g_fontSmall) ImGui::PopFont();
        }

        // ---- Ouroboros Magic Menu Colors, Sigils & Dual-Player Magic Book Renderer ----
        ImU32 OuroborosSpellColor(SpellSchool sch, int alpha = 255)
        {
            switch (sch) {
            case SpellSchool::kAlteration:  return IM_COL32(112, 194, 151, alpha);
            case SpellSchool::kConjuration: return IM_COL32(164, 111, 221, alpha);
            case SpellSchool::kDestruction: return IM_COL32(232, 111,  58, alpha);
            case SpellSchool::kIllusion:    return IM_COL32(122, 164, 231, alpha);
            case SpellSchool::kRestoration: return IM_COL32(235, 205, 111, alpha);
            case SpellSchool::kPowers:      return IM_COL32(198, 211, 220, alpha);
            case SpellSchool::kShouts:      return IM_COL32(158, 214, 226, alpha);
            default:                        return IM_COL32(218, 203, 145, alpha);
            }
        }

        const char* OuroborosSpellShortLabel(SpellSchool sch)
        {
            switch (sch) {
            case SpellSchool::kAlteration:  return "ALT";
            case SpellSchool::kConjuration: return "CONJ";
            case SpellSchool::kDestruction: return "DEST";
            case SpellSchool::kIllusion:    return "ILLU";
            case SpellSchool::kRestoration: return "REST";
            case SpellSchool::kPowers:      return "PWR";
            case SpellSchool::kShouts:      return "SHOUT";
            default:                        return "ALL";
            }
        }

        const char* OuroborosSpellFullLabel(SpellSchool sch)
        {
            switch (sch) {
            case SpellSchool::kAlteration:  return "ALTERATION";
            case SpellSchool::kConjuration: return "CONJURATION";
            case SpellSchool::kDestruction: return "DESTRUCTION";
            case SpellSchool::kIllusion:    return "ILLUSION";
            case SpellSchool::kRestoration: return "RESTORATION";
            case SpellSchool::kPowers:      return "POWERS";
            case SpellSchool::kShouts:      return "SHOUTS";
            default:                        return "ALL MAGIC";
            }
        }

        void DrawOuroborosCornerBrackets(ImDrawList* dl, ImVec2 lo, ImVec2 hi, ImU32 col, float len, float thick)
        {
            // Top-left
            dl->AddLine(lo, { lo.x + len, lo.y }, col, thick);
            dl->AddLine(lo, { lo.x, lo.y + len }, col, thick);
            // Top-right
            dl->AddLine({ hi.x, lo.y }, { hi.x - len, lo.y }, col, thick);
            dl->AddLine({ hi.x, lo.y }, { hi.x, lo.y + len }, col, thick);
            // Bottom-left
            dl->AddLine({ lo.x, hi.y }, { lo.x + len, hi.y }, col, thick);
            dl->AddLine({ lo.x, hi.y }, { lo.x, hi.y - len }, col, thick);
            // Bottom-right
            dl->AddLine(hi, { hi.x - len, hi.y }, col, thick);
            dl->AddLine(hi, { hi.x, hi.y - len }, col, thick);
        }

        void DrawOuroborosSchoolSigil(ImDrawList* dl, ImVec2 c, float r, SpellSchool sch, ImU32 col, float timeSec)
        {
            const float spin = timeSec * 0.45f;
            dl->AddCircle(c, r * 0.92f, (col & 0x00FFFFFFu) | 0x90000000u, 24, 1.4f);
            switch (sch) {
            case SpellSchool::kDestruction: {
                // Layered flame spearhead
                ImVec2 outer[3] = {
                    { c.x, c.y - r * 0.72f },
                    { c.x + r * 0.50f, c.y + r * 0.46f },
                    { c.x - r * 0.50f, c.y + r * 0.46f }
                };
                ImVec2 inner[3] = {
                    { c.x, c.y - r * 0.36f },
                    { c.x + r * 0.24f, c.y + r * 0.36f },
                    { c.x - r * 0.24f, c.y + r * 0.36f }
                };
                dl->AddTriangleFilled(outer[0], outer[1], outer[2], (col & 0x00FFFFFFu) | 0x55000000u);
                dl->AddTriangle(outer[0], outer[1], outer[2], col, 1.8f);
                dl->AddTriangleFilled(inner[0], inner[1], inner[2], col);
                break;
            }
            case SpellSchool::kRestoration: {
                // Radiant sun + cross
                dl->AddLine({ c.x - r * 0.62f, c.y }, { c.x + r * 0.62f, c.y }, col, 2.0f);
                dl->AddLine({ c.x, c.y - r * 0.62f }, { c.x, c.y + r * 0.62f }, col, 2.0f);
                for (int k = 0; k < 4; ++k) {
                    const float a = spin + k * (kPi * 0.5f) + kPi * 0.25f;
                    dl->AddLine(
                        { c.x + std::cos(a) * r * 0.32f, c.y + std::sin(a) * r * 0.32f },
                        { c.x + std::cos(a) * r * 0.70f, c.y + std::sin(a) * r * 0.70f },
                        col, 1.4f);
                }
                dl->AddCircleFilled(c, r * 0.24f, col, 14);
                break;
            }
            case SpellSchool::kConjuration: {
                // Inverted & upright arcane triangle star ( Oblivion sigil feel )
                ImVec2 up[3], dn[3];
                for (int i = 0; i < 3; ++i) {
                    const float a1 = -kPi * 0.5f + i * (kTau / 3.0f);
                    const float a2 =  kPi * 0.5f + i * (kTau / 3.0f);
                    up[i] = { c.x + std::cos(a1) * r * 0.66f, c.y + std::sin(a1) * r * 0.66f };
                    dn[i] = { c.x + std::cos(a2) * r * 0.66f, c.y + std::sin(a2) * r * 0.66f };
                }
                dl->AddTriangle(up[0], up[1], up[2], col, 1.6f);
                dl->AddTriangle(dn[0], dn[1], dn[2], col, 1.6f);
                dl->AddCircleFilled(c, r * 0.16f, col, 10);
                break;
            }
            case SpellSchool::kAlteration: {
                // Ouroboros diamond shield + inner bar
                ImVec2 pts[4] = {
                    { c.x, c.y - r * 0.68f },
                    { c.x + r * 0.56f, c.y },
                    { c.x, c.y + r * 0.68f },
                    { c.x - r * 0.56f, c.y }
                };
                dl->AddConvexPolyFilled(pts, 4, (col & 0x00FFFFFFu) | 0x40000000u);
                dl->AddPolyline(pts, 4, col, ImDrawFlags_Closed, 1.8f);
                dl->AddLine({ c.x, c.y - r * 0.44f }, { c.x, c.y + r * 0.44f }, col, 1.6f);
                break;
            }
            case SpellSchool::kIllusion: {
                // Mystic eye & crescent arcs
                dl->PathArcTo({ c.x, c.y + r * 0.36f }, r * 0.68f, -2.35f, -0.79f, 16);
                dl->PathStroke(col, 0, 1.8f);
                dl->PathArcTo({ c.x, c.y - r * 0.36f }, r * 0.68f, 0.79f, 2.35f, 16);
                dl->PathStroke(col, 0, 1.8f);
                dl->AddCircle(c, r * 0.25f, col, 14, 1.6f);
                dl->AddCircleFilled(c, r * 0.10f, col, 10);
                break;
            }
            case SpellSchool::kShouts: {
                // Concentric dragon voice shockwaves
                for (int w = 0; w < 3; ++w) {
                    const float rr = r * (0.30f + 0.22f * w);
                    dl->PathArcTo(c, rr, -0.85f, 0.85f, 12);
                    dl->PathStroke(col, 0, 1.8f);
                    dl->PathArcTo(c, rr, kPi - 0.85f, kPi + 0.85f, 12);
                    dl->PathStroke(col, 0, 1.8f);
                }
                dl->AddCircleFilled(c, r * 0.14f, col, 10);
                break;
            }
            default: {
                // Arcane star / Powers crest
                dl->AddCircle(c, r * 0.56f, col, 18, 1.5f);
                dl->AddLine({ c.x - r * 0.72f, c.y }, { c.x + r * 0.72f, c.y }, col, 1.4f);
                dl->AddLine({ c.x, c.y - r * 0.72f }, { c.x, c.y + r * 0.72f }, col, 1.4f);
                dl->AddCircleFilled(c, r * 0.18f, col, 12);
                break;
            }
            }
        }

        // Two-pane per-player Ouroboros Magic Menu UI (Left: School Filter + Spell List, Right: Deep-Cosmos Spell Preview + Stats + Hands)
        void DrawOuroborosMagicMenu(ImDrawList* dl, float cx, float cy, float cw, float ch, int pid, PlayerUIState& ps)
        {
            const ImU32 accent   = PlayerAccent(pid);
            const ImU32 fill     = PlayerFill(pid);
            const ImU32 gold     = Pal::kGold;
            const ImU32 goldLine = IM_COL32(196, 174, 124, 195);
            const ImU32 silver   = IM_COL32(236, 234, 224, 255);
            const ImU32 muted    = IM_COL32(182, 178, 166, 225);
            const ImU32 warning  = IM_COL32(222, 163, 135, 255);
            const ImU32 goldRule = IM_COL32(122, 111,  88, 145);
            const float tSec     = static_cast<float>(g_timeSec);

            const auto filt = FilterSpells(ps);
            const int count = static_cast<int>(filt.size());
            ps.selSpell = (count > 0) ? std::clamp(ps.selSpell, 0, count - 1) : 0;

            const float gapX   = 8.0f;
            const float leftW  = std::clamp(std::floor(cw * 0.43f), 220.0f, 380.0f);
            const float rightX = cx + leftW + gapX;
            const float rightW = (std::max)(180.0f, cw - leftW - gapX);

            // =========================================================================
            // LEFT PANE: GRIMOIRE HEADER + 8-SCHOOL PLAQUES + SCROLLABLE SPELL LIST
            // =========================================================================
            dl->AddRectFilled({ cx, cy }, { cx + leftW, cy + ch }, IM_COL32(10, 14, 13, 240), 5.0f);
            dl->AddRect({ cx, cy }, { cx + leftW, cy + ch }, accent, 5.0f, 0, 1.5f);

            const float hdrH = 34.0f;
            dl->AddRectFilled({ cx + 1.0f, cy + 1.0f }, { cx + leftW - 1.0f, cy + hdrH }, IM_COL32(20, 24, 21, 245), 4.0f);
            dl->AddText({ cx + 10.0f, cy + 7.0f }, silver, "GRIMOIRE");
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            char cntBuf[32];
            std::snprintf(cntBuf, sizeof(cntBuf), "%d SHOWN", count);
            const auto cbsz = ImGui::CalcTextSize(cntBuf);
            dl->AddText({ cx + leftW - cbsz.x - 10.0f, cy + 9.0f }, gold, cntBuf);

            // 2 compact rows x 4 school plaques cleanly inside the Left Pane
            const float filterTop = cy + hdrH + 6.0f;
            const float plaqueH   = 23.0f;
            const float plaqueGap = 4.0f;
            const float pw4 = (leftW - 16.0f - plaqueGap * 3.0f) / 4.0f;
            for (int si = 0; si < static_cast<int>(SpellSchool::kCount); ++si) {
                const auto sch = static_cast<SpellSchool>(si);
                const bool active = (ps.spellSchool == sch);
                const ImU32 sCol = OuroborosSpellColor(sch);
                const int row = si / 4;
                const int col = si % 4;
                const float px0 = cx + 8.0f + static_cast<float>(col) * (pw4 + plaqueGap);
                const float py0 = filterTop + static_cast<float>(row) * (plaqueH + 4.0f);
                const ImVec2 plo{ px0, py0 }, phi{ px0 + pw4, py0 + plaqueH };
                dl->AddRectFilled(plo, phi, active ? IM_COL32(34, 44, 38, 245) : IM_COL32(18, 22, 20, 215), 3.0f);
                dl->AddRect(plo, phi, active ? sCol : IM_COL32(96, 102, 92, 95), 3.0f, 0, active ? 1.6f : 1.0f);
                const char* sTxt = OuroborosSpellShortLabel(sch);
                const ImVec2 tsz = ImGui::CalcTextSize(sTxt);
                dl->AddText({ px0 + (pw4 - tsz.x) * 0.5f, py0 + (plaqueH - tsz.y) * 0.5f },
                    active ? IM_COL32(246, 236, 206, 255) : muted, sTxt);
            }
            if (g_fontSmall) ImGui::PopFont();

            const float schDividerY = filterTop + (plaqueH + 4.0f) * 2.0f + 4.0f;
            dl->AddLine({ cx + 8.0f, schDividerY }, { cx + leftW - 8.0f, schDividerY }, goldRule, 1.1f);

            const float leftFootH = 24.0f;
            const float listTop = schDividerY + 6.0f;
            const float listBot = cy + ch - leftFootH - 4.0f;
            const float rowH    = 48.0f;
            const float rowGap  = 3.0f;
            const float stride  = rowH + rowGap;
            const int visRows   = (std::max)(1, static_cast<int>(std::floor((listBot - listTop + rowGap) / stride)));
            int first = 0;
            if (ps.selSpell >= visRows / 2) {
                first = (std::min)(ps.selSpell - visRows / 2, (std::max)(0, count - visRows));
            }

            dl->PushClipRect({ cx + 2.0f, listTop }, { cx + leftW - 2.0f, listBot }, true);
            for (int vi = 0; vi < visRows && (first + vi) < count; ++vi) {
                const int idx = first + vi;
                const auto& sp = ps.spells[filt[idx]];
                const bool sel = (idx == ps.selSpell);
                const bool isEq = (sp.eqLeft || sp.eqRight || sp.eqVoice);
                const ImU32 sCol = OuroborosSpellColor(sp.school);
                const float ry = listTop + vi * stride;
                const ImVec2 rlo{ cx + 6.0f, ry }, rhi{ cx + leftW - 10.0f, ry + rowH };

                dl->AddRectFilled(rlo, rhi,
                    sel ? fill : (isEq ? IM_COL32(24, 42, 40, 220) : ((idx & 1) ? IM_COL32(15, 20, 19, 175) : IM_COL32(12, 16, 15, 175))),
                    3.5f);
                if (sel) {
                    dl->AddRect(rlo, rhi, accent, 3.5f, 0, 1.6f);
                } else {
                    dl->AddLine({ rlo.x + 6.0f, rhi.y + 1.0f }, { rhi.x - 6.0f, rhi.y + 1.0f }, IM_COL32(122, 111, 88, 60), 1.0f);
                }

                DrawOuroborosSchoolSigil(dl, { rlo.x + 20.0f, ry + rowH * 0.5f }, 13.0f, sp.school, sCol, sel ? tSec : 0.0f);

                const char* hTag = sp.eqVoice ? "V"
                                 : (sp.eqLeft && sp.eqRight) ? "L/R"
                                 : (sp.eqLeft ? "L" : (sp.eqRight ? "R" : ""));
                float tagEndX = rlo.x + 38.0f;
                if (*hTag) {
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const ImVec2 hsz = ImGui::CalcTextSize(hTag);
                    const float hx = rlo.x + 36.0f;
                    const float hy = ry + (rowH - hsz.y) * 0.5f;
                    dl->AddRectFilled({ hx - 3.0f, hy - 1.0f }, { hx + hsz.x + 3.0f, hy + hsz.y + 1.0f }, IM_COL32(18, 28, 32, 240), 2.5f);
                    dl->AddRect({ hx - 3.0f, hy - 1.0f }, { hx + hsz.x + 3.0f, hy + hsz.y + 1.0f }, accent, 2.5f, 0, 1.0f);
                    dl->AddText({ hx, hy }, accent, hTag);
                    if (g_fontSmall) ImGui::PopFont();
                    tagEndX = hx + hsz.x + 8.0f;
                }

                const float costW = 54.0f;
                dl->PushClipRect({ tagEndX, ry }, { rhi.x - costW, rhi.y }, true);
                dl->AddText({ tagEndX, ry + 5.0f }, isEq ? accent : (sel ? gold : silver), sp.name.c_str());
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                std::string sub = std::string(OuroborosSpellFullLabel(sp.school)) + " / " + (sp.rankName.empty() ? "Spell" : sp.rankName);
                dl->AddText({ tagEndX, ry + 26.0f }, muted, sub.c_str());
                if (g_fontSmall) ImGui::PopFont();
                dl->PopClipRect();

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                if (!sp.isVoice && sp.cost > 0.0f) {
                    char cb[24];
                    std::snprintf(cb, sizeof(cb), sp.isConcentration ? "%.0f/s" : "%.0f", sp.cost);
                    const ImVec2 csz = ImGui::CalcTextSize(cb);
                    const bool afford = (ps.hud.mp >= sp.cost);
                    dl->AddText({ rhi.x - csz.x - 8.0f, ry + (rowH - csz.y) * 0.5f },
                        afford ? Pal::kMagickaTop : warning, cb);
                } else {
                    const char* dash = sp.isShout ? "SHT" : (sp.isVoice ? "PWR" : "--");
                    const ImVec2 dsz = ImGui::CalcTextSize(dash);
                    dl->AddText({ rhi.x - dsz.x - 8.0f, ry + (rowH - dsz.y) * 0.5f }, muted, dash);
                }
                if (g_fontSmall) ImGui::PopFont();
            }
            if (count == 0) {
                dl->AddText({ cx + 14.0f, listTop + 16.0f }, Pal::kTextDim, "No spells or powers in this school.");
            }
            dl->PopClipRect();

            if (count > visRows) {
                const float trackH = listBot - listTop;
                const float thumbH = (std::max)(22.0f, trackH * (static_cast<float>(visRows) / static_cast<float>(count)));
                const float frac = static_cast<float>(first) / static_cast<float>((std::max)(1, count - visRows));
                const float ty0 = listTop + (trackH - thumbH) * frac;
                dl->AddRectFilled({ cx + leftW - 6.0f, listTop }, { cx + leftW - 3.0f, listBot }, IM_COL32(255, 255, 255, 22), 1.5f);
                dl->AddRectFilled({ cx + leftW - 6.0f, ty0 }, { cx + leftW - 3.0f, ty0 + thumbH }, accent, 1.5f);
            }

            dl->AddLine({ cx + 6.0f, listBot + 2.0f }, { cx + leftW - 6.0f, listBot + 2.0f }, IM_COL32(128, 136, 126, 70), 1.0f);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            const char* schHint = "[LT/RT or L/R] School   [D-Pad] Spell";
            const auto shsz = ImGui::CalcTextSize(schHint);
            dl->AddText({ cx + (leftW - shsz.x) * 0.5f, cy + ch - leftFootH + 3.0f }, Pal::kTextMuted, schHint);
            if (g_fontSmall) ImGui::PopFont();

            // =========================================================================
            // RIGHT PANE:
            //   1) Top: Deep-Cosmos Arcane Spell Preview Stage
            //   2) Middle: Centered Spell Title + Cost / Stats
            //   3) Lower: Centered Spell Explainer
            //   4) Bottom: Equip Action Plaques + Equipped Hands + MP/HP/SP Strip
            // =========================================================================
            const float statsBarH = 34.0f;
            const float handsH    = 36.0f;
            const float actH      = 34.0f;
            const float previewH  = std::clamp(std::floor(ch * 0.36f), 130.0f, 220.0f);

            const ImVec2 pLo{ rightX, cy };
            const ImVec2 pHi{ rightX + rightW, cy + previewH };

            dl->AddRectFilledMultiColor(pLo, pHi,
                IM_COL32(6, 12, 20, 250), IM_COL32(8, 16, 26, 250),
                IM_COL32(12, 24, 28, 250), IM_COL32(7, 16, 20, 250));
            dl->AddRect(pLo, pHi, Pal::kBorder, 5.0f, 0, 1.1f);
            dl->PushClipRect({ pLo.x + 2.0f, pLo.y + 2.0f }, { pHi.x - 2.0f, pHi.y - 2.0f }, true);
            OuroborosVFX::Background(dl, pLo, pHi, 1.0f);

            const ImVec2 medC{ rightX + rightW * 0.5f, cy + previewH * 0.5f };
            if (count > 0) {
                const auto& sp = ps.spells[filt[ps.selSpell]];
                const ImU32 sCol = OuroborosSpellColor(sp.school);
                const float medR = std::clamp(previewH * 0.34f, 34.0f, 62.0f);

                // Radial elemental nebula behind Arcane Medallion
                OuroborosVFX::Glow(dl, medC, medR * 2.2f, sCol, 0.45f);
                dl->AddCircleFilled(medC, medR + 6.0f, IM_COL32(4, 7, 10, 245), 44);
                dl->AddCircleFilled(medC, medR, (sCol & 0x00FFFFFFu) | 0x2C000000u, 36);
                for (int arc = 0; arc < 2; ++arc) {
                    dl->PathArcTo(medC, medR + 6.0f, tSec * 0.45f + arc * kPi, tSec * 0.45f + arc * kPi + 2.25f, 20);
                    dl->PathStroke(goldLine, 0, 2.2f);
                }
                dl->AddCircle(medC, medR - 3.0f, (sCol & 0x00FFFFFFu) | 0xB0000000u, 32, 1.6f);
                DrawOuroborosSchoolSigil(dl, medC, medR * 0.72f, sp.school, sCol, tSec);
            }
            dl->PopClipRect();

            // Lower detail card underneath Spell Preview Stage
            const float detY = pHi.y + 6.0f;
            const float detBot = cy + ch - statsBarH - 4.0f;
            dl->AddRectFilled({ rightX, detY }, { rightX + rightW, detBot }, IM_COL32(10, 14, 15, 228), 5.0f);
            dl->AddRect({ rightX, detY }, { rightX + rightW, detBot }, Pal::kBorder, 5.0f, 0, 1.0f);

            const float pad = 12.0f;
            const float handsY = detBot - handsH - 6.0f;
            const float actY   = handsY - actH - 6.0f;

            if (count > 0) {
                const auto& sp = ps.spells[filt[ps.selSpell]];
                float curY = detY + 8.0f;

                // Centered Spell Name + Vanilla-style hairline divider
                if (g_fontTitle) ImGui::PushFont(g_fontTitle);
                const auto tsz = ImGui::CalcTextSize(sp.name.c_str());
                dl->PushClipRect({ rightX + pad, curY }, { rightX + rightW - pad, curY + 30.0f }, true);
                dl->AddText({ rightX + (std::max)(pad, (rightW - tsz.x) * 0.5f), curY }, silver, sp.name.c_str());
                dl->PopClipRect();
                if (g_fontTitle) ImGui::PopFont();
                curY += 30.0f;

                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const bool usesMp = !sp.isVoice;
                const bool validCost = usesMp && std::isfinite(sp.cost) && sp.cost >= 0.0f;
                const bool affordable = !validCost || (ps.hud.mp >= sp.cost);
                char metaLine[96];
                if (validCost) {
                    std::snprintf(metaLine, sizeof(metaLine), "%s  •  %s  •  %.0f MAGICKA%s",
                        OuroborosSpellFullLabel(sp.school), sp.rankName.empty() ? "Spell" : sp.rankName.c_str(),
                        sp.cost, sp.isConcentration ? "/SEC" : "");
                } else {
                    std::snprintf(metaLine, sizeof(metaLine), "%s  •  %s",
                        OuroborosSpellFullLabel(sp.school), sp.isShout ? "Voice Shout" : "Power");
                }
                const auto mlsz = ImGui::CalcTextSize(metaLine);
                dl->AddText({ rightX + (std::max)(pad, (rightW - mlsz.x) * 0.5f), curY },
                    (validCost && !affordable) ? warning : gold, metaLine);
                curY += 22.0f;

                // Compact BASE STRENGTH | DURATION line
                std::string leftVal = sp.isConcentration ? "Continuous" : "Single cast";
                const char* leftHdr = "CASTING";
                if (sp.isShout)                          { leftHdr = "TYPE"; leftVal = "Shout"; }
                else if (sp.isVoice)                     { leftHdr = "TYPE"; leftVal = "Power"; }
                else if (sp.effectCount == 1 && sp.baseStrength > 0.001f) {
                    leftHdr = "STRENGTH";
                    char b[24]; std::snprintf(b, sizeof(b), "%.0f", sp.baseStrength);
                    leftVal = b;
                } else if (sp.effectCount > 1) {
                    leftHdr = "EFFECTS";
                    leftVal = std::to_string(sp.effectCount);
                }
                std::string rightVal = "--";
                if (sp.effectCount > 0 && !sp.sameDuration) rightVal = "Varies";
                else if (sp.effectCount > 0 && sp.durationSec > 0) rightVal = std::to_string(sp.durationSec) + "s";

                char statSummary[96];
                std::snprintf(statSummary, sizeof(statSummary), "%s: %s    |    DURATION: %s",
                    leftHdr, leftVal.c_str(), rightVal.c_str());
                const auto ssz = ImGui::CalcTextSize(statSummary);
                dl->AddText({ rightX + (std::max)(pad, (rightW - ssz.x) * 0.5f), curY }, muted, statSummary);
                curY += 22.0f;
                if (g_fontSmall) ImGui::PopFont();

                dl->AddLine({ rightX + pad, curY }, { rightX + rightW - pad, curY }, goldRule, 1.0f);
                curY += 6.0f;

                // Wrapped Spell Description
                const float descBot = actY - 6.0f;
                if (descBot > curY + 18.0f) {
                    dl->PushClipRect({ rightX + pad, curY }, { rightX + rightW - pad, descBot }, true);
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const char* dTxt = sp.desc.empty() ? "No description is provided for this spell." : sp.desc.c_str();
                    dl->AddText(nullptr, 0.0f, { rightX + pad + 4.0f, curY + 2.0f }, silver, dTxt, nullptr, rightW - (pad + 4.0f) * 2.0f);
                    if (g_fontSmall) ImGui::PopFont();
                    dl->PopClipRect();
                }

                // Equip Action Plaques
                auto drawEquipPlaque = [&](float px0, float px1, const char* lbl, bool activeEq, bool enabled) {
                    const ImU32 pBrd = !enabled ? IM_COL32(74, 80, 76, 95) : (activeEq ? accent : goldRule);
                    const ImU32 pBg  = !enabled ? IM_COL32(12, 15, 14, 150) : (activeEq ? fill : IM_COL32(20, 26, 24, 232));
                    const ImU32 pTxt = !enabled ? Pal::kTextDim : (activeEq ? accent : silver);
                    dl->AddRectFilled({ px0, actY }, { px1, actY + actH }, pBg, 4.0f);
                    dl->AddRect({ px0, actY }, { px1, actY + actH }, pBrd, 4.0f, 0, activeEq ? 1.8f : 1.1f);
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    const ImVec2 lsz = ImGui::CalcTextSize(lbl);
                    dl->AddText({ px0 + (px1 - px0 - lsz.x) * 0.5f, actY + (actH - lsz.y) * 0.5f }, pTxt, lbl);
                    if (g_fontSmall) ImGui::PopFont();
                };

                if (sp.isVoice || sp.hands == SpellHands::kAuthored) {
                    const char* lbl = sp.isShout ? (sp.eqVoice ? "[A] SHOUT EQUIPPED" : "[A] EQUIP SHOUT")
                                    : (sp.isVoice ? (sp.eqVoice ? "[A] POWER EQUIPPED" : "[A] EQUIP POWER")
                                                  : ((sp.eqLeft || sp.eqRight) ? "[A] EQUIPPED" : "[A] EQUIP"));
                    drawEquipPlaque(rightX + pad, rightX + rightW - pad, lbl, sp.eqVoice || sp.eqLeft || sp.eqRight, true);
                } else if (sp.hands == SpellHands::kBoth) {
                    drawEquipPlaque(rightX + pad, rightX + rightW - pad,
                        (sp.eqLeft && sp.eqRight) ? "[A / Y] TWO-HANDED EQUIPPED" : "[A / Y] EQUIP TWO-HANDED",
                        sp.eqLeft && sp.eqRight, true);
                } else {
                    const float pGap = 6.0f;
                    const float bw3 = (rightW - pad * 2.0f - pGap * 2.0f) / 3.0f;
                    const bool canR = (sp.hands == SpellHands::kEither || sp.hands == SpellHands::kRight);
                    const bool canL = (sp.hands == SpellHands::kEither || sp.hands == SpellHands::kLeft);
                    const bool canB = (sp.hands == SpellHands::kEither);
                    drawEquipPlaque(rightX + pad, rightX + pad + bw3, "[X] LEFT", sp.eqLeft, canL);
                    drawEquipPlaque(rightX + pad + bw3 + pGap, rightX + pad + bw3 * 2.0f + pGap, "[A] RIGHT", sp.eqRight, canR);
                    drawEquipPlaque(rightX + pad + (bw3 + pGap) * 2.0f, rightX + rightW - pad, "[Y] BOTH", sp.eqLeft && sp.eqRight, canB);
                }
            } else {
                dl->AddText({ rightX + pad, detY + 40.0f }, muted, "Choose a school to inspect spells.");
            }

            // Equipped Hands Strip
            dl->AddRectFilled({ rightX + pad, handsY }, { rightX + rightW - pad, handsY + handsH }, IM_COL32(14, 19, 17, 238), 4.0f);
            dl->AddRect({ rightX + pad, handsY }, { rightX + rightW - pad, handsY + handsH }, goldRule, 4.0f, 0, 1.0f);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            const float halfFoot = (rightW - pad * 2.0f - 20.0f) * 0.5f;
            for (int h = 0; h < 2; ++h) {
                const float hx = rightX + pad + 8.0f + h * (halfFoot + 8.0f);
                const float hy = handsY + 8.0f;
                const char* tag = (h == 0) ? "L:" : "R:";
                const std::string& nm = (h == 0) ? ps.hud.leftHand : ps.hud.rightHand;
                dl->AddText({ hx, hy }, IM_COL32(154, 212, 244, 255), tag);
                dl->PushClipRect({ hx + 20.0f, hy }, { hx + halfFoot, handsY + handsH - 2.0f }, true);
                dl->AddText({ hx + 20.0f, hy }, nm.empty() ? Pal::kTextDim : silver, nm.empty() ? "Empty" : nm.c_str());
                dl->PopClipRect();
            }

            // Bottom MP / HP / SP Footer Strip (matching Skills screen!)
            const float botY = detBot + 4.0f;
            dl->AddRectFilled({ rightX, botY }, { rightX + rightW, cy + ch }, IM_COL32(12, 16, 15, 236), 4.0f);
            dl->AddRect({ rightX, botY }, { rightX + rightW, cy + ch }, Pal::kBorder, 4.0f, 0, 1.0f);
            const float actualBotH = (cy + ch) - botY;
            char mpTxt[32], hpTxt[32], spTxt[32];
            std::snprintf(mpTxt, sizeof(mpTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.mp), (std::max)(1.0f, ps.hud.mpMax));
            std::snprintf(hpTxt, sizeof(hpTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.hp), (std::max)(1.0f, ps.hud.hpMax));
            std::snprintf(spTxt, sizeof(spTxt), "%.0f/%.0f", (std::max)(0.0f, ps.hud.sp), (std::max)(1.0f, ps.hud.spMax));
            const ImU32 dots[3] = { Pal::kMagickaTop, Pal::kHealthTop, Pal::kStaminaTop };
            const char* vals[3] = { mpTxt, hpTxt, spTxt };
            const ImU32 tcols[3] = { IM_COL32(174, 218, 236, 255), IM_COL32(236, 168, 168, 255), IM_COL32(168, 230, 180, 255) };
            const float cw3 = rightW / 3.0f;
            for (int c = 0; c < 3; ++c) {
                const auto csz = ImGui::CalcTextSize(vals[c]);
                const float cx0 = rightX + static_cast<float>(c) * cw3 + cw3 * 0.5f;
                const float sx = cx0 - (12.0f + csz.x) * 0.5f;
                dl->AddCircleFilled({ sx + 4.0f, botY + actualBotH * 0.5f }, 4.0f, dots[c], 10);
                dl->AddText({ sx + 12.0f, botY + (actualBotH - csz.y) * 0.5f }, tcols[c], vals[c]);
            }
            if (g_fontSmall) ImGui::PopFont();
        }

        // ---- Slim Compact Per-Half Menu Drawer ----
        void DrawHalfMenu(ImDrawList* dl, float halfX, float halfW, float screenH, int pid, PlayerUIState& ps, float dt)
        {
            if (!ps.open) return;

            const ImU32 accent = PlayerAccent(pid);
            const ImU32 fill   = PlayerFill(pid);

            const float mx = halfX + 20.0f;
            const float mw = (std::max)(340.0f, halfW - 40.0f);
            const float my = 236.0f;
            const float mh = (std::max)(340.0f, (std::min)(screenH - my - 24.0f, screenH * 0.78f));

            // 1. Dynamic Context-Sensitive Top Legend (strictly BELOW lowered bars & Quick-Flask!)
            dl->PushClipRect({ mx, 206.0f }, { mx + mw, my - 2.0f }, true);
            if (g_fontSmall) ImGui::PushFont(g_fontSmall);
            std::string legend;
            if (ps.tab == MenuTab::kLoot) {
                const auto filt = FilterItemsList(ps.containerItems, ps.itemCat);
                if (!filt.empty()) {
                    const auto& it = ps.containerItems[filt[std::clamp(ps.selLoot, 0, static_cast<int>(filt.size()) - 1)]];
                    legend = "[A] Take   [X] Take All   ";
                    if (it.isWeapon || it.isArmor || it.isPotion) legend += "[Y] Equip   ";
                }
                legend += "[LT/RT] Filter   [LB/RB] Tab   [B] Close";
            } else if (ps.tab == MenuTab::kInventory) {
                const auto filt = FilterItemsList(ps.items, ps.itemCat);
                if (!filt.empty()) {
                    const auto& it = ps.items[filt[std::clamp(ps.selItem, 0, static_cast<int>(filt.size()) - 1)]];
                    if (ps.containerHandle) {
                        if (!it.isQuest) legend = "[A] Store 1   [X] Store Stack   ";
                        legend += "[Y] Equip/Use   ";
                    } else {
                        const char* aVerb = it.isPotion ? "Use"
                                          : (it.isBook  ? "Read/Learn"
                                          : (it.worn    ? "Unequip" : "Equip"));
                        legend = std::string("[A] ") + aVerb + "   ";
                        if (it.isWeapon && !it.isTwoHand) legend += "[X] Offhand   ";
                        else if (!it.isQuest)             legend += "[X] Drop   ";
                        if (!it.isQuest)                  legend += (pid == 0 ? "[Y] ->P2   " : "[Y] ->P1   ");
                    }
                }
                legend += "[LT/RT] Cat   [LB/RB] Tab   [B] Close";
            } else if (ps.tab == MenuTab::kMagic) {
                const auto filt = FilterSpells(ps);
                if (!filt.empty()) {
                    const auto& sp = ps.spells[filt[std::clamp(ps.selSpell, 0, static_cast<int>(filt.size()) - 1)]];
                    legend = sp.isVoice ? "[A] Equip Power   " : "[A] Right   [X] Left   [Y] Both   ";
                }
                legend += "[LT/RT or L/R] School   [LB/RB] Tab   [B] Close";
            } else if (ps.tab == MenuTab::kSkills) {
                if (ps.skillFocus == SkillFocus::kLevelUpModal && ps.hud.pendingLevelUp) {
                    legend = "[D-Pad L/R] Pick Attribute   [A] Confirm Level Up   [B] Later";
                } else if (ps.skillFocus == SkillFocus::kPerkTree) {
                    const auto& tr = ps.trees[std::clamp(ps.skillIdx, 0, 17)];
                    const bool canUnlockSel = !tr.nodes.empty() &&
                        tr.nodes[std::clamp(ps.perkIdx, 0, static_cast<int>(tr.nodes.size()) - 1)].canUnlock;
                    if (canUnlockSel) legend = "[A] Unlock Perk   ";
                    if (ps.hud.pendingLevelUp) legend += "[Y] Level Up   ";
                    legend += "[D-Pad] Stars   [LT/RT] Tree   [B] Skill List";
                } else {
                    legend = "[D-Pad] Select Skill   [A / Right] Control Perks   ";
                    if (ps.hud.pendingLevelUp) legend += "[Y] Level Up   ";
                    else if (pid == 1)         legend += "[Y] Vanilla Stats   ";
                    legend += "[LB/RB] Tab   [B] Close";
                }
            } else if (ps.tab == MenuTab::kEffects) {
                legend = ps.effects.empty() ? "[LB/RB] Tab   [B] Close" : "[D-Pad] Scroll   [LB/RB] Tab   [B] Close";
            } else {
                legend = "[D-Pad] Select Action   [A] Activate   [LB/RB] Tab   [B] Close";
            }
            if (!legend.empty()) {
                const auto lsz = ImGui::CalcTextSize(legend.c_str());
                const float lx = mx + (std::max)(2.0f, (mw - lsz.x) * 0.5f);
                dl->AddText({ lx, 210.0f }, Pal::kTextMuted, legend.c_str());
            }
            if (g_fontSmall) ImGui::PopFont();
            dl->PopClipRect();

            // 2. Main Frosted Obsidian Panel
            dl->PushClipRect({ mx - 1.0f, my - 1.0f }, { mx + mw + 1.0f, my + mh + 1.0f }, true);
            dl->AddRectFilled({ mx, my }, { mx + mw, my + mh }, Pal::kPanelBg, 7.0f);
            dl->AddRect({ mx, my }, { mx + mw, my + mh }, accent, 7.0f, 0, 1.7f);

            // Bottom Tab Bar (5 tabs, plus LOOT when a container is active!)
            const bool hasContainer = static_cast<bool>(ps.containerHandle);
            const float tabBarH = 40.0f;
            const float tabY = my + mh - tabBarH;
            dl->AddLine({ mx, tabY }, { mx + mw, tabY }, Pal::kBorder, 1.1f);

            std::vector<std::pair<MenuTab, const char*>> tabs;
            if (hasContainer) tabs.push_back({ MenuTab::kLoot, "LOOT" });
            tabs.push_back({ MenuTab::kInventory, "GRID BAG" });
            tabs.push_back({ MenuTab::kMagic,     "MAGIC" });
            tabs.push_back({ MenuTab::kSkills,    "SKILLS" });
            tabs.push_back({ MenuTab::kEffects,   "EFFECTS" });
            if (!hasContainer) tabs.push_back({ MenuTab::kCoopHub, "CO-OP" });

            const float tw = mw / static_cast<float>(tabs.size());
            for (std::size_t t = 0; t < tabs.size(); ++t) {
                const bool active = (ps.tab == tabs[t].first);
                const float tx0 = mx + tw * static_cast<float>(t);
                if (active) {
                    dl->AddRectFilled({ tx0 + 3.0f, tabY + 3.0f }, { tx0 + tw - 3.0f, my + mh - 3.0f }, fill, 4.0f);
                    dl->AddLine({ tx0 + 10.0f, tabY + 2.0f }, { tx0 + tw - 10.0f, tabY + 2.0f }, accent, 2.5f);
                }
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                const auto ts = ImGui::CalcTextSize(tabs[t].second);
                dl->AddText({ tx0 + (tw - ts.x) * 0.5f, tabY + (tabBarH - ts.y) * 0.5f },
                    active ? accent : Pal::kTextMuted, tabs[t].second);
                if (g_fontSmall) ImGui::PopFont();
            }

            const float cx = mx + 12.0f;
            const float cy = my + 10.0f;
            const float cw = mw - 24.0f;
            const float ch = tabY - cy - 8.0f;

            // ---- LOOT / CONTAINER GRID TAB ----
            if (ps.tab == MenuTab::kLoot) {
                DrawPureItemGrid(dl, cx, cy, cw, ch, pid, ps, ps.containerItems, ps.selLoot, ps.lootFirstRow, true);
                dl->PopClipRect();
                return;
            }

            // ---- INVENTORY GRID TAB ----
            if (ps.tab == MenuTab::kInventory) {
                DrawPureItemGrid(dl, cx, cy, cw, ch, pid, ps, ps.items, ps.selItem, ps.invFirstRow, false);
                dl->PopClipRect();
                return;
            }

            // ---- SKILLS TAB (Vanilla-Skyrim Horizontal Constellation Carousel!) ----
            if (ps.tab == MenuTab::kSkills) {
                DrawConstellationSkills(dl, cx, cy, cw, ch, pid, ps, dt);
                dl->PopClipRect();
                return;
            }

            // ---- MAGIC TAB (Faithful Dual-Player Ouroboros Magic Menu!) ----
            if (ps.tab == MenuTab::kMagic) {
                DrawOuroborosMagicMenu(dl, cx, cy, cw, ch, pid, ps);
                dl->PopClipRect();
                return;
            }

            // ---- EFFECTS TAB ----
            if (ps.tab == MenuTab::kEffects) {
                static constexpr const char* kResLbl[5] = { "FIRE", "FROST", "SHOCK", "MAGIC", "POISON" };
                const float rw = cw / 5.0f;
                const float resH = 42.0f;
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                for (int r = 0; r < 5; ++r) {
                    const float rx = cx + rw * r;
                    dl->AddRectFilled({ rx + 3.0f, cy }, { rx + rw - 3.0f, cy + resH }, Pal::kPanelHeader, 4.0f);
                    char rb[32]; std::snprintf(rb, sizeof(rb), "%s %.0f%%", kResLbl[r], ps.hud.resists[r]);
                    const auto ts = ImGui::CalcTextSize(rb);
                    dl->AddText({ rx + (rw - ts.x) * 0.5f, cy + (resH - ts.y) * 0.5f }, Pal::kTextMuted, rb);
                }
                if (g_fontSmall) ImGui::PopFont();

                const int count = static_cast<int>(ps.effects.size());
                ps.selEffect = (count > 0) ? std::clamp(ps.selEffect, 0, count - 1) : 0;
                const float listTop = cy + resH + 10.0f;
                const float listBot = cy + ch - 4.0f;
                const float rowH = 38.0f;
                int first = (ps.selEffect > 5) ? (ps.selEffect - 5) : 0;

                dl->PushClipRect({ cx, listTop }, { cx + cw, listBot }, true);
                float ry = listTop;
                for (int i = first; i < count && ry < listBot; ++i) {
                    const auto& e = ps.effects[i];
                    const bool sel = (i == ps.selEffect);
                    if (sel) {
                        dl->AddRectFilled({ cx, ry }, { cx + cw, ry + rowH }, fill, 4.0f);
                        dl->AddRect({ cx, ry }, { cx + cw, ry + rowH }, accent, 4.0f, 0, 1.2f);
                    }
                    dl->AddText({ cx + 12.0f, ry + 7.0f }, e.harmful ? Pal::kHostile : Pal::kText, e.name.c_str());

                    char tb[32];
                    if (e.permanent) std::snprintf(tb, sizeof(tb), "PASSIVE");
                    else std::snprintf(tb, sizeof(tb), "%d:%02d", static_cast<int>(e.remaining) / 60, static_cast<int>(e.remaining) % 60);
                    if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                    dl->AddText({ cx + cw - 92.0f, ry + 8.0f }, Pal::kTextMuted, tb);
                    if (g_fontSmall) ImGui::PopFont();
                    ry += rowH;
                }
                if (count == 0) dl->AddText({ cx + 12.0f, listTop + 12.0f }, Pal::kTextDim, "No active effects.");
                dl->PopClipRect();
                dl->PopClipRect();
                return;
            }

            // ---- CO-OP MENU HUB TAB (Menu-Based Controls replacing 100+ ALYSLC key combos!) ----
            {
                const float hdrH = 42.0f;
                dl->AddRectFilled({ cx, cy }, { cx + cw, cy + hdrH }, Pal::kPanelHeader, 5.0f);
                dl->AddText({ cx + 14.0f, cy + 8.0f }, accent, "OUROBOROS CO-OP MENU HUB");

                static constexpr std::array<const char*, 6> kHubLabels = {
                    "World Map",
                    "Character Creator (Customize Appearance)",
                    "Teleport to Co-op Partner",
                    "Swap Screen Sides / Controller Lobby",
                    "Unstuck / Reset Split Camera",
                    "Skyrim Journal / Save & Load"
                };
                static constexpr std::array<const char*, 6> kHubDesc = {
                    "Open Skyrim's World Map on your screen.",
                    "Open the simultaneous split-screen Character Creator for your character.",
                    "Instantly bring your character safely beside your co-op partner.",
                    "Open the Ouroboros Controller Lobby to swap Left/Right sides.",
                    "Re-center your split-screen camera directly behind your character.",
                    "Open Skyrim's System & Quest Journal menu to Save or Load."
                };

                const int sel = std::clamp(ps.selCoop, 0, static_cast<int>(kHubLabels.size()) - 1);
                const float rowH = 54.0f;
                float ry = cy + hdrH + 12.0f;
                for (int i = 0; i < static_cast<int>(kHubLabels.size()); ++i) {
                    const bool isSel = (i == sel);
                    dl->AddRectFilled({ cx, ry }, { cx + cw, ry + rowH - 6.0f },
                        isSel ? fill : ((i & 1) ? Pal::kRowAlt : Pal::kSlotBg), 5.0f);
                    dl->AddRect({ cx, ry }, { cx + cw, ry + rowH - 6.0f },
                        isSel ? accent : Pal::kBorder, 5.0f, 0, isSel ? 1.5f : 1.0f);
                    dl->AddText({ cx + 16.0f, ry + 11.0f }, isSel ? accent : Pal::kText, kHubLabels[i]);
                    if (isSel) {
                        if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                        const auto asz = ImGui::CalcTextSize("[A] Open");
                        dl->AddText({ cx + cw - asz.x - 16.0f, ry + 13.0f }, accent, "[A] Select");
                        if (g_fontSmall) ImGui::PopFont();
                    }
                    ry += rowH;
                }

                const float dy = cy + ch - 76.0f;
                dl->AddRectFilled({ cx, dy }, { cx + cw, dy + 72.0f }, Pal::kCardBg, 5.0f);
                dl->AddRect({ cx, dy }, { cx + cw, dy + 72.0f }, Pal::kBorder, 5.0f, 0, 1.0f);
                if (g_fontSmall) ImGui::PushFont(g_fontSmall);
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), { cx + 14.0f, dy + 12.0f },
                    Pal::kTextMuted, kHubDesc[sel], nullptr, cw - 28.0f);
                if (g_fontSmall) ImGui::PopFont();
            }

            dl->PopClipRect();
        }

        bool EnsureImGuiInit(ID3D11Device* dev, ID3D11DeviceContext* ctx, void* /*hwnd*/)
        {
            if (g_imguiInit && g_boundDev == dev) return true;
            if (!dev || !ctx) return false;
            if (g_imguiInit) {
                ImGui_ImplDX11_Shutdown();
                ImGui::DestroyContext();
                g_imguiInit = false;
            }
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            auto& io = ImGui::GetIO();
            io.IniFilename = nullptr;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

            if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeui.ttf")) {
                g_fontMain    = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 24.0f);
                g_fontSmall   = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 19.5f);
                g_fontTitle   = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 28.0f);
                g_fontCreator = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 29.0f);
            } else {
                g_fontMain    = io.Fonts->AddFontDefault();
                g_fontSmall   = g_fontMain;
                g_fontTitle   = g_fontMain;
                g_fontCreator = g_fontMain;
            }
            if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeuib.ttf")) {
                g_fontPrompt = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 32.0f);
                g_fontRevive = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 36.0f);
            } else if (std::filesystem::exists("C:\\Windows\\Fonts\\segoeui.ttf")) {
                g_fontPrompt = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 32.0f);
                g_fontRevive = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 36.0f);
            } else {
                g_fontPrompt = g_fontTitle;
                g_fontRevive = g_fontTitle;
            }

            static const char* kMmFontPath = "Data\\SKSE\\Plugins\\OuroborosMainMenu\\ConceptSystemRoman-Regular.ttf";
            ImFont* mmKicker = g_fontSmall;
            ImFont* mmSkyrim = g_fontRevive;
            ImFont* mmSub    = g_fontMain;
            ImFont* mmRow    = g_fontTitle;
            if (std::filesystem::exists(kMmFontPath)) {
                if (auto* f = io.Fonts->AddFontFromFileTTF(kMmFontPath, 18.0f)) mmKicker = f;
                if (auto* f = io.Fonts->AddFontFromFileTTF(kMmFontPath, 62.0f)) mmSkyrim = f;
                if (auto* f = io.Fonts->AddFontFromFileTTF(kMmFontPath, 24.0f)) mmSub    = f;
                if (auto* f = io.Fonts->AddFontFromFileTTF(kMmFontPath, 27.0f)) mmRow    = f;
            }
            OuroborosLobby::Get().SetMainMenuFonts(mmKicker, mmSkyrim, mmSub, mmRow);

            ImGui_ImplDX11_Init(dev, ctx);
            g_boundDev = dev;
            g_imguiInit = true;
            logger::info("[SplitSlimUI] Initialized Ouroboros ImGui DX11 overlay (fonts: 24px / 19.5px / 28px / 32px Bold / 36px Bold)");
            return true;
        }
    }

    SplitSlimUI& SplitSlimUI::Get()
    {
        static SplitSlimUI inst;
        return inst;
    }

    void SplitSlimUI::RegisterSerialization()
    {
        if (auto* ser = SKSE::GetSerializationInterface()) {
            ser->SetUniqueID(kCosaveUniqueID);
            ser->SetSaveCallback(&OnCosaveSave);
            ser->SetLoadCallback(&OnCosaveLoad);
            ser->SetRevertCallback(&OnCosaveRevert);
            logger::info("[SplitSlimUI] Registered SKSE co-save serialization ('SSCM') for P1/P2 perks & level-ups");
        }
    }

    bool SplitSlimUI::IsAnyMenuOpen() const
    {
        return g_p0Open.load(std::memory_order_relaxed) || g_p1Open.load(std::memory_order_relaxed);
    }

    bool SplitSlimUI::IsPlayerMenuOpen(int a_pid) const
    {
        if (a_pid == 0) return g_p0Open.load(std::memory_order_relaxed);
        if (a_pid == 1) return g_p1Open.load(std::memory_order_relaxed);
        return false;
    }

    void SplitSlimUI::OpenContainerForPlayer(int a_pid, RE::TESObjectREFR* a_container, bool a_isSteal, bool a_isGiftMode)
    {
        if (a_pid < 0 || a_pid > 1 || !a_container) return;
        std::scoped_lock lk(g_uiMutex);
        auto& ps = g_players[a_pid];
        ps.containerHandle = a_container->CreateRefHandle();
        const char* nm = a_container->GetDisplayFullName();
        ps.containerName = (nm && *nm) ? nm : (a_isGiftMode ? "Gift / Trade" : "Container");
        ps.containerIsSteal = a_isSteal;
        ps.containerIsGift  = a_isGiftMode;
        ps.selLoot = 0;
        ps.lootFirstRow = 0;
        ps.tab = a_isGiftMode ? MenuTab::kInventory : MenuTab::kLoot;
        ps.open = true;
        ps.menuDataDirty = true;
        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
    }

    void SplitSlimUI::CloseContainerForPlayer(int a_pid)
    {
        if (a_pid < 0 || a_pid > 1) return;
        std::scoped_lock lk(g_uiMutex);
        auto& ps = g_players[a_pid];
        ps.containerHandle = {};
        ps.containerItems.clear();
        if (ps.tab == MenuTab::kLoot) ps.tab = MenuTab::kInventory;
    }

    void SplitSlimUI::OpenMenuForPlayer(int a_pid, int a_tabIndex)
    {
        if (a_pid < 0 || a_pid > 1) return;
        std::scoped_lock lk(g_uiMutex);
        auto& ps = g_players[a_pid];
        ps.open = true;
        ps.tab = static_cast<MenuTab>(std::clamp(a_tabIndex, 0, 4));
        ps.lastMainTab = ps.tab;
        if (ps.tab == MenuTab::kSkills) {
            ps.skillFocus = (ps.hud.pendingLevelUp && !ps.levelUpDeferred)
                ? SkillFocus::kLevelUpModal
                : SkillFocus::kSkillList;
        }
        ps.menuDataDirty = true;
        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
    }

    bool SplitSlimUI::ConsumeCameraResetRequest(int a_pid)
    {
        if (a_pid < 0 || a_pid > 1) return false;
        return g_camResetReq[a_pid].exchange(false, std::memory_order_relaxed);
    }

    void SplitSlimUI::CloseAll()
    {
        std::scoped_lock lk(g_uiMutex);
        for (int i = 0; i < 2; ++i) {
            g_players[i].open = false;
            g_players[i].containerHandle = {};
            g_players[i].containerItems.clear();
            ClearQuickLootStateLocked(g_players[i]);
        }
        g_doorVote = {};
        g_p0Open.store(false, std::memory_order_relaxed);
        g_p1Open.store(false, std::memory_order_relaxed);
    }

    bool SplitSlimUI::IsDoorApprovedForBypass(std::uint32_t a_doorFormID) const
    {
        return a_doorFormID != 0 &&
            g_doorApprovedFormID.load(std::memory_order_relaxed) == a_doorFormID &&
            SteadyNowSec() < g_doorApprovedUntilSec.load(std::memory_order_relaxed);
    }

    void SplitSlimUI::ClearDoorVote()
    {
        std::scoped_lock lk(g_uiMutex);
        g_doorVote = {};
    }

    bool SplitSlimUI::IsMapApprovedForBypass() const
    {
        return SteadyNowSec() < g_mapApprovedUntilSec.load(std::memory_order_relaxed);
    }

    bool SplitSlimUI::OnWorldMapRequested(int a_pid)
    {
        const int pid = std::clamp(a_pid, 0, 1);
        std::scoped_lock lk(g_uiMutex);
        if (SteadyNowSec() < g_mapApprovedUntilSec.load(std::memory_order_relaxed)) {
            return true;
        }
        return StartOrVoteWorldMapLocked(pid);
    }

    bool SplitSlimUI::OnLoadDoorActivated(int a_pid, RE::TESObjectREFR* a_door, const char* a_destName)
    {
        if (a_pid < 0 || a_pid > 1 || !a_door) return true;
        const std::uint32_t doorFid = a_door->GetFormID();
        const double now = SteadyNowSec();

        {
            std::scoped_lock lk(g_uiMutex);
            if (g_doorVote.active && now >= g_doorVote.expiresAtSec) {
                g_doorVote.active = false;
                g_doorVote.kind = CoopVoteKind::kNone;
            }

            if (g_doorVote.active && g_doorVote.kind == CoopVoteKind::kLoadDoor && g_doorVote.doorFormID == doorFid) {
                if (!g_doorVote.voted[a_pid]) {
                    g_doorVote.voted[a_pid] = true;
                    g_doorVote.active = false;
                    g_doorVote.kind = CoopVoteKind::kNone;
                    g_doorApprovedFormID.store(doorFid, std::memory_order_relaxed);
                    g_doorApprovedUntilSec.store(now + 2.5, std::memory_order_relaxed);
                    for (int i = 0; i < 2; ++i) {
                        g_players[i].open = false;
                        g_players[i].containerHandle = {};
                        g_players[i].containerItems.clear();
                    }
                    g_p0Open.store(false, std::memory_order_relaxed);
                    g_p1Open.store(false, std::memory_order_relaxed);
                } else {
                    g_doorVote.expiresAtSec = now + 18.0;
                    SetToastLocked(g_players[a_pid], "Waiting on partner ([LB+A] Go / [LB+B] Wait)");
                    return false;
                }
            } else {
                g_doorVote = {};
                g_doorVote.active = true;
                g_doorVote.kind = CoopVoteKind::kLoadDoor;
                g_doorVote.doorHandle = a_door->CreateRefHandle();
                g_doorVote.doorFormID = doorFid;
                g_doorVote.destName = (a_destName && *a_destName) ? a_destName : "Next Area";
                g_doorVote.initiatorPid = a_pid;
                g_doorVote.voted[a_pid] = true;
                g_doorVote.voted[1 - a_pid] = false;
                g_doorVote.startedAtSec = now;
                g_doorVote.expiresAtSec = now + 18.0;

                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddUITask([]() { RE::PlaySound("UIMenuFocus"); });
                }
                logger::info("[SplitSlimUI] Load-door vote started by P{} -> '{}' (0x{:08X})",
                    a_pid + 1, g_doorVote.destName, doorFid);
                return false;
            }
        }

        // Vote passed with both players at the door (mutex released before audio/logging!)
        RE::PlaySound("UIMenuOK");
        logger::info("[SplitSlimUI] Load-door vote PASSED (both at door) -> '{}' (0x{:08X})",
            (a_destName && *a_destName) ? a_destName : "Next Area", doorFid);
        return true;
    }

    bool SplitSlimUI::ProcessPadInput(int a_pid, PadSnapshot& a_ioPad, bool a_splitActive, bool a_unpausedMoveAllowed)
    {
        if (a_pid < 0 || a_pid > 1) return false;
        std::scoped_lock lk(g_uiMutex);
        auto& ps = g_players[a_pid];

        const std::uint16_t cur = a_ioPad.buttons;
        const std::uint16_t edge = static_cast<std::uint16_t>(cur & ~ps.prevButtons);
        ps.prevButtons = cur;
        ps.eatUntilRelease &= cur;

        const bool ltNow = a_ioPad.leftTrigger > 120;
        const bool rtNow = a_ioPad.rightTrigger > 120;
        const bool ltEdge = ltNow && !ps.prevLT;
        const bool rtEdge = rtNow && !ps.prevRT;
        ps.prevLT = ltNow;
        ps.prevRT = rtNow;

        if (!a_splitActive) {
            ps.lbHeld = false;
            ps.backTracking = false;
            ClearQuickLootStateLocked(ps);
            if (ps.open) {
                ps.open = false;
                ps.containerHandle = {};
                (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
            }
            return false;
        }

        ps.lbHeld = (!ps.open) && ((cur & kPadLB) != 0);

        const double nowSec = SteadyNowSec();

        if (!ps.open) {
            constexpr std::uint16_t kAllDPad = kPadUp | kPadDown | kPadLeft | kPadRight;
            if (g_doorVote.active && nowSec >= g_doorVote.expiresAtSec) {
                g_doorVote.active = false;
            }
            const bool isAlyslcSummonChord = ((cur & kPadBack) != 0) && ((cur & kPadStart) != 0);

            if (!isAlyslcSummonChord) {
                // Tap Back (< 0.35s without Start) opens the Ouroboros Menu Hub directly!
                const bool backNow = (cur & kPadBack) != 0;
                if (backNow && !ps.backTracking && !(cur & kPadLB)) {
                    ps.backTracking = true;
                    ps.backPressAt = nowSec;
                    ps.backComboUsed = false;
                    a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadBack);
                } else if (backNow && ps.backTracking) {
                    if (cur & kPadStart) {
                        ps.backComboUsed = true;
                    } else {
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadBack);
                    }
                } else if (!backNow && ps.backTracking) {
                    const double heldDur = nowSec - ps.backPressAt;
                    const bool combo = ps.backComboUsed;
                    ps.backTracking = false;
                    ps.backComboUsed = false;
                    if (!combo && heldDur < 0.38) {
                        ps.open = true;
                        ps.tab = ps.containerHandle ? MenuTab::kLoot : ps.lastMainTab;
                        if (ps.tab == MenuTab::kSkills) {
                            ps.skillFocus = (ps.hud.pendingLevelUp && !ps.levelUpDeferred)
                                ? SkillFocus::kLevelUpModal
                                : SkillFocus::kSkillList;
                        }
                        ps.menuDataDirty = true;
                        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadBack | kAllDPad));
                        return true;
                    }
                }

                if (cur & kPadLB) {
                    // Remote Co-op Vote: [LB + A] Approve Now, [LB + B] Cancel / Wait
                    if (g_doorVote.active) {
                        if ((edge & kPadA) && !g_doorVote.voted[a_pid]) {
                            const bool isMapVote = (g_doorVote.kind == CoopVoteKind::kWorldMap);
                            DispatchApprovedVoteLocked(true);
                            ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadLB | kPadA);
                            a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kPadA));
                            logger::info("[SplitSlimUI] {} vote PASSED via [LB+A] by P{}",
                                isMapVote ? "World Map" : "Load-door", a_pid + 1);
                            return false;
                        } else if (edge & kPadB) {
                            const std::string dest = g_doorVote.destName;
                            const bool isMapVote = (g_doorVote.kind == CoopVoteKind::kWorldMap);
                            const bool wasInit = (a_pid == g_doorVote.initiatorPid);
                            g_doorVote.active = false;
                            g_doorVote.kind = CoopVoteKind::kNone;
                            const std::string msg = (isMapVote ? std::string("World Map ") : ("Travel to " + dest + " "))
                                + (wasInit ? "cancelled" : "declined");
                            SetToastLocked(g_players[0], msg);
                            SetToastLocked(g_players[1], msg);
                            if (auto* tasks = SKSE::GetTaskInterface()) {
                                tasks->AddUITask([]() { RE::PlaySound("UIMenuCancel"); });
                            }
                            ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadLB | kPadB);
                            a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kPadB));
                            logger::info("[SplitSlimUI] {} vote cancelled by P{}",
                                isMapVote ? "World Map" : "Load-door", a_pid + 1);
                            return false;
                        }
                    }

                    // [LB + A] while looking at QuickLoot container (when no vote active): Open full 6-column Grid Container / Store UI
                    if (!g_doorVote.active && ps.qlActive && !ps.qlLocked && (edge & kPadA)) {
                        ps.containerHandle = ps.qlTargetHandle;
                        ps.containerName = ps.qlName;
                        ps.containerIsSteal = ps.qlSteal;
                        ps.containerIsGift = false;
                        ps.selLoot = 0;
                        ps.lootFirstRow = 0;
                        ps.tab = ps.qlItems.empty() ? MenuTab::kInventory : MenuTab::kLoot;
                        ps.open = true;
                        ps.menuDataDirty = true;
                        ps.qlActive = false;
                        ps.qlATracking = false;
                        ps.qlAHoldFired = false;
                        ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadLB | kPadA);
                        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kAllDPad | kPadA));
                        return true;
                    }

                    ps.xTracking = false;
                    ps.xSheathePassed = false;
                    MenuTab openTab = MenuTab::kLoot;
                    bool wantOpen = false;
                    if (edge & kPadRight)      { openTab = MenuTab::kInventory; wantOpen = true; }
                    else if (edge & kPadLeft)  { openTab = MenuTab::kMagic;     wantOpen = true; }
                    else if (edge & kPadUp)    { openTab = MenuTab::kSkills;    wantOpen = true; }
                    else if (edge & kPadDown) {
                        StartOrVoteWorldMapLocked(a_pid);
                        ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadLB | kAllDPad);
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kAllDPad));
                        return false;
                    }

                    if (wantOpen) {
                        ps.open = true;
                        ps.tab = openTab;
                        ps.lastMainTab = openTab;
                        if (openTab == MenuTab::kSkills) {
                            ps.skillFocus = (ps.hud.pendingLevelUp && !ps.levelUpDeferred)
                                ? SkillFocus::kLevelUpModal
                                : SkillFocus::kSkillList;
                        }
                        ps.menuDataDirty = true;
                        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kAllDPad));
                        return true;
                    }
                    a_ioPad.buttons &= static_cast<std::uint16_t>(~kAllDPad);
                } else {
                    if (edge & kPadLeft)  ps.potionSlot = (ps.potionSlot + 2) % 3;
                    if (edge & kPadRight) ps.potionSlot = (ps.potionSlot + 1) % 3;

                    // Dual-player native QuickLoot navigation & Take / Hold-to-Take-All
                    const bool qlInteractive = ps.qlActive && !ps.qlLocked && !ps.qlItems.empty() && !ps.partnerDowned;
                    if (qlInteractive) {
                        const int qCnt = static_cast<int>(ps.qlItems.size());
                        const std::uint16_t qlDirMask = static_cast<std::uint16_t>(cur & (kPadUp | kPadDown));
                        std::uint16_t qlStep = static_cast<std::uint16_t>(edge & (kPadUp | kPadDown));
                        if (qlDirMask != ps.qlHeldDir) {
                            ps.qlHeldDir = qlDirMask;
                            ps.qlNextRepeat = nowSec + 0.28;
                        } else if (qlDirMask != 0 && nowSec >= ps.qlNextRepeat) {
                            qlStep = qlDirMask;
                            ps.qlNextRepeat = nowSec + 0.09;
                        }
                        if (qlStep & kPadUp)   ps.qlSel = (ps.qlSel + qCnt - 1) % qCnt;
                        if (qlStep & kPadDown) ps.qlSel = (ps.qlSel + 1) % qCnt;

                        constexpr double kTakeAllHoldSec = 0.34;
                        const bool aNow = (cur & kPadA) != 0;
                        if (aNow && !ps.qlATracking) {
                            ps.qlATracking = true;
                            ps.qlAPressAt = nowSec;
                            ps.qlAHoldFired = false;
                            a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadA);
                        } else if (aNow && ps.qlATracking) {
                            a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadA);
                            if (!ps.qlAHoldFired && (nowSec - ps.qlAPressAt) >= kTakeAllHoldSec) {
                                ps.qlAHoldFired = true;
                                QueueAction({ ActionKind::kQuickLootTakeAll, a_pid, 0, ps.qlTargetFormID, ps.qlSteal ? 1 : 0 });
                            }
                        } else if (!aNow && ps.qlATracking) {
                            if (!ps.qlAHoldFired && qCnt > 0) {
                                const auto& item = ps.qlItems[std::clamp(ps.qlSel, 0, qCnt - 1)];
                                QueueAction({ ActionKind::kQuickLootTakeOne, a_pid, item.formID, ps.qlTargetFormID, ps.qlSteal ? 1 : 0 });
                            }
                            ps.qlATracking = false;
                            ps.qlAHoldFired = false;
                        }
                    } else {
                        ps.qlHeldDir = 0;
                        ps.qlATracking = false;
                        ps.qlAHoldFired = false;
                    }

                    a_ioPad.buttons &= static_cast<std::uint16_t>(~kAllDPad);

                    constexpr double kSheatheHoldSec = 0.30;
                    const bool xNow = (cur & kPadX) != 0;
                    if (xNow && !ps.xTracking) {
                        ps.xTracking = true;
                        ps.xPressAt = nowSec;
                        ps.xSheathePassed = false;
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadX);
                    } else if (xNow && ps.xTracking) {
                        if ((nowSec - ps.xPressAt) >= kSheatheHoldSec) {
                            ps.xSheathePassed = true;
                        } else {
                            a_ioPad.buttons &= static_cast<std::uint16_t>(~kPadX);
                        }
                    } else if (!xNow && ps.xTracking) {
                        if (!ps.xSheathePassed) {
                            QueueAction({ ActionKind::kDrinkQuickPotion, a_pid, 0, 0, ps.potionSlot });
                        }
                        // [LB + A] while looking at QuickLoot container (when no vote active): Open full 6-column Grid Container / Store UI
                    if (!g_doorVote.active && ps.qlActive && !ps.qlLocked && (edge & kPadA)) {
                        ps.containerHandle = ps.qlTargetHandle;
                        ps.containerName = ps.qlName;
                        ps.containerIsSteal = ps.qlSteal;
                        ps.containerIsGift = false;
                        ps.selLoot = 0;
                        ps.lootFirstRow = 0;
                        ps.tab = ps.qlItems.empty() ? MenuTab::kInventory : MenuTab::kLoot;
                        ps.open = true;
                        ps.menuDataDirty = true;
                        ps.qlActive = false;
                        ps.qlATracking = false;
                        ps.qlAHoldFired = false;
                        ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadLB | kPadA);
                        (a_pid == 0 ? g_p0Open : g_p1Open).store(true, std::memory_order_relaxed);
                        a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kAllDPad | kPadA));
                        return true;
                    }

                    ps.xTracking = false;
                        ps.xSheathePassed = false;
                    }
                }
            } else {
                ps.backTracking = false;
                ps.backComboUsed = true;
            }
            if (ps.eatUntilRelease) {
                a_ioPad.buttons &= static_cast<std::uint16_t>(~ps.eatUntilRelease);
            }
            return false;
        }
        ps.xTracking = false;
        ps.xSheathePassed = false;
        ps.backTracking = false;

        // Menu is OPEN!
        if (ps.tab == MenuTab::kSkills && (edge & kPadB) && !(edge & (kPadStart | kPadBack))) {
            if (ps.skillFocus == SkillFocus::kLevelUpModal) {
                ps.skillFocus = SkillFocus::kSkillList;
                ps.levelUpDeferred = true;
                ps.eatUntilRelease |= kPadB;
                a_ioPad.buttons = 0;
                a_ioPad.leftTrigger = 0;
                a_ioPad.rightTrigger = 0;
                a_ioPad.thumbRX = 0;
                a_ioPad.thumbRY = 0;
                return true;
            }
            if (ps.skillFocus == SkillFocus::kPerkTree) {
                ps.skillFocus = SkillFocus::kSkillList;
                ps.eatUntilRelease |= kPadB;
                a_ioPad.buttons = 0;
                a_ioPad.leftTrigger = 0;
                a_ioPad.rightTrigger = 0;
                a_ioPad.thumbRX = 0;
                a_ioPad.thumbRY = 0;
                return true;
            }
        }
        if (edge & (kPadB | kPadStart | kPadBack)) {
            ps.open = false;
            ps.skillFocus = SkillFocus::kSkillList;
            ps.levelUpDeferred = false;
            ps.containerHandle = {};
            ps.containerItems.clear();
            ps.eatUntilRelease |= static_cast<std::uint16_t>(kPadB | kPadStart | kPadBack);
            (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
            a_ioPad.buttons = 0;
            a_ioPad.leftTrigger = 0;
            a_ioPad.rightTrigger = 0;
            return true;
        }

        // Tab cycling (LB / RB)
        const bool hasContainer = static_cast<bool>(ps.containerHandle);
        std::vector<MenuTab> order;
        if (hasContainer) order.push_back(MenuTab::kLoot);
        order.push_back(MenuTab::kInventory);
        order.push_back(MenuTab::kMagic);
        order.push_back(MenuTab::kSkills);
        order.push_back(MenuTab::kEffects);
        if (!hasContainer) order.push_back(MenuTab::kCoopHub);

        auto curTabIt = std::find(order.begin(), order.end(), ps.tab);
        int tabPos = (curTabIt != order.end()) ? static_cast<int>(curTabIt - order.begin()) : 0;
        if (edge & kPadLB) {
            tabPos = (tabPos + static_cast<int>(order.size()) - 1) % static_cast<int>(order.size());
            ps.tab = order[tabPos];
            if (ps.tab != MenuTab::kLoot) ps.lastMainTab = ps.tab;
            if (ps.tab == MenuTab::kSkills) {
                ps.skillFocus = (ps.hud.pendingLevelUp && !ps.levelUpDeferred) ? SkillFocus::kLevelUpModal : SkillFocus::kSkillList;
            }
        } else if (edge & kPadRB) {
            tabPos = (tabPos + 1) % static_cast<int>(order.size());
            ps.tab = order[tabPos];
            if (ps.tab != MenuTab::kLoot) ps.lastMainTab = ps.tab;
            if (ps.tab == MenuTab::kSkills) {
                ps.skillFocus = (ps.hud.pendingLevelUp && !ps.levelUpDeferred) ? SkillFocus::kLevelUpModal : SkillFocus::kSkillList;
            }
        }

        // D-Pad directional repeat handling
        const std::uint16_t dirMask = static_cast<std::uint16_t>(cur & (kPadUp | kPadDown | kPadLeft | kPadRight));
        std::uint16_t stepDir = static_cast<std::uint16_t>(edge & (kPadUp | kPadDown | kPadLeft | kPadRight));
        if (dirMask != ps.heldDir) {
            ps.heldDir = dirMask;
            ps.heldSince = nowSec;
            ps.nextRepeat = nowSec + 0.28;
        } else if (dirMask != 0 && nowSec >= ps.nextRepeat) {
            stepDir = dirMask;
            ps.nextRepeat = nowSec + 0.08;
        }

        auto handleGridInput = [&](const std::vector<ItemSnap>& list, int& ioSel, bool isLoot) {
            if (ltEdge) { ps.itemCat = static_cast<ItemCat>((static_cast<int>(ps.itemCat) + 5) % 6); ioSel = 0; }
            if (rtEdge) { ps.itemCat = static_cast<ItemCat>((static_cast<int>(ps.itemCat) + 1) % 6); ioSel = 0; }
            const auto filt = FilterItemsList(list, ps.itemCat);
            const int cnt = static_cast<int>(filt.size());
            if (cnt <= 0) return;
            constexpr int cols = 6;
            ioSel = std::clamp(ioSel, 0, cnt - 1);
            if (stepDir & kPadLeft)  ioSel = (ioSel + cnt - 1) % cnt;
            if (stepDir & kPadRight) ioSel = (ioSel + 1) % cnt;
            if (stepDir & kPadUp)    ioSel = (ioSel - cols >= 0) ? (ioSel - cols) : ioSel;
            if (stepDir & kPadDown)  ioSel = (ioSel + cols < cnt) ? (ioSel + cols) : (cnt - 1);

            const auto& it = list[filt[std::clamp(ioSel, 0, cnt - 1)]];
            if (isLoot) {
                if (edge & kPadA) QueueAction({ ActionKind::kLootTakeOne,      a_pid, it.formID, 0, 0 });
                if (edge & kPadX) QueueAction({ ActionKind::kLootTakeAll,      a_pid, 0,         0, 0 });
                if (edge & kPadY) QueueAction({ ActionKind::kLootTakeAndEquip, a_pid, it.formID, 0, 0 });
            } else if (ps.containerHandle) {
                if (edge & kPadA) QueueAction({ ActionKind::kStoreItem,  a_pid, it.formID, 0, 0 });
                if (edge & kPadX) QueueAction({ ActionKind::kStoreItem,  a_pid, it.formID, 0, 1 });
                if (edge & kPadY) QueueAction({ ActionKind::kEquipOrUse, a_pid, it.formID, 0, 0 });
            } else {
                if (edge & kPadA) QueueAction({ ActionKind::kEquipOrUse, a_pid, it.formID, 0, 0 });
                if (edge & kPadX) QueueAction({ it.isWeapon ? ActionKind::kEquipLeft : ActionKind::kDropOne, a_pid, it.formID, 0, 0 });
                if (edge & kPadY) QueueAction({ ActionKind::kGiveToPartner, a_pid, it.formID, 0, 0 });
            }
        };

        if (ps.tab == MenuTab::kLoot) {
            handleGridInput(ps.containerItems, ps.selLoot, true);
        } else if (ps.tab == MenuTab::kInventory) {
            handleGridInput(ps.items, ps.selItem, false);
        } else if (ps.tab == MenuTab::kMagic) {
            constexpr int numSch = static_cast<int>(SpellSchool::kCount);
            if (ltEdge || (stepDir & kPadLeft)) {
                ps.spellSchool = static_cast<SpellSchool>((static_cast<int>(ps.spellSchool) + numSch - 1) % numSch);
                ps.selSpell = 0;
            }
            if (rtEdge || (stepDir & kPadRight)) {
                ps.spellSchool = static_cast<SpellSchool>((static_cast<int>(ps.spellSchool) + 1) % numSch);
                ps.selSpell = 0;
            }
            const auto filt = FilterSpells(ps);
            const int cnt = static_cast<int>(filt.size());
            if (cnt > 0) {
                if (stepDir & kPadUp)   ps.selSpell = (ps.selSpell + cnt - 1) % cnt;
                if (stepDir & kPadDown) ps.selSpell = (ps.selSpell + 1) % cnt;
                const auto& sp = ps.spells[filt[std::clamp(ps.selSpell, 0, cnt - 1)]];
                if (edge & kPadA) {
                    if (sp.hands == SpellHands::kLeft)       QueueAction({ ActionKind::kEquipSpellLeft,  a_pid, sp.formID, 0, 0 });
                    else if (sp.hands == SpellHands::kBoth)  QueueAction({ ActionKind::kEquipSpellBoth,  a_pid, sp.formID, 0, 0 });
                    else                                     QueueAction({ ActionKind::kEquipSpellRight, a_pid, sp.formID, 0, 0 });
                }
                if (edge & kPadX) {
                    if (sp.hands == SpellHands::kRight)      QueueAction({ ActionKind::kEquipSpellRight, a_pid, sp.formID, 0, 0 });
                    else if (sp.hands == SpellHands::kBoth)  QueueAction({ ActionKind::kEquipSpellBoth,  a_pid, sp.formID, 0, 0 });
                    else                                     QueueAction({ ActionKind::kEquipSpellLeft,  a_pid, sp.formID, 0, 0 });
                }
                if ((edge & kPadY) && !sp.isVoice) {
                    if (sp.hands == SpellHands::kLeft)       QueueAction({ ActionKind::kEquipSpellLeft,  a_pid, sp.formID, 0, 0 });
                    else if (sp.hands == SpellHands::kRight) QueueAction({ ActionKind::kEquipSpellRight, a_pid, sp.formID, 0, 0 });
                    else                                     QueueAction({ ActionKind::kEquipSpellBoth,  a_pid, sp.formID, 0, 0 });
                }
            }
        } else if (ps.tab == MenuTab::kSkills) {
            // Latched Left Stick optionally assists D-Pad inside Skills & Perk Trees
            const float lx = static_cast<float>(a_ioPad.thumbLX) / 32767.0f;
            const float ly = static_cast<float>(a_ioPad.thumbLY) / 32767.0f;
            const bool lsL = (lx < -0.60f), lsR = (lx > 0.60f), lsU = (ly > 0.60f), lsD = (ly < -0.60f);
            if (lsL && !ps.lsLatchL) stepDir |= kPadLeft;
            if (lsR && !ps.lsLatchR) stepDir |= kPadRight;
            if (lsU && !ps.lsLatchU) stepDir |= kPadUp;
            if (lsD && !ps.lsLatchD) stepDir |= kPadDown;
            ps.lsLatchL = lsL; ps.lsLatchR = lsR; ps.lsLatchU = lsU; ps.lsLatchD = lsD;

            if (ps.skillFocus == SkillFocus::kLevelUpModal) {
                if (!ps.hud.pendingLevelUp) {
                    ps.skillFocus = SkillFocus::kSkillList;
                } else {
                    // Left-to-right visual order: Health (0), Stamina (2), Magicka (1)
                    static constexpr int kOrder[3] = { 0, 2, 1 };
                    int oi = 0;
                    for (int k = 0; k < 3; ++k) if (kOrder[k] == ps.lvlAttrChoice) oi = k;
                    if (ltEdge || (stepDir & kPadLeft))  ps.lvlAttrChoice = kOrder[(oi + 2) % 3];
                    if (rtEdge || (stepDir & kPadRight)) ps.lvlAttrChoice = kOrder[(oi + 1) % 3];
                    if (edge & kPadA) {
                        QueueAction({ ActionKind::kClaimLevelUp, a_pid, 0, 0, ps.lvlAttrChoice });
                        ps.skillFocus = SkillFocus::kSkillList;
                        ps.levelUpDeferred = false;
                    }
                }
            } else if (ps.skillFocus == SkillFocus::kSkillList) {
                if (ltEdge || (stepDir & kPadUp)) {
                    ps.skillIdx = (ps.skillIdx + 17) % 18;
                    ps.perkIdx = 0;
                }
                if (rtEdge || (stepDir & kPadDown)) {
                    ps.skillIdx = (ps.skillIdx + 1) % 18;
                    ps.perkIdx = 0;
                }
                if ((edge & kPadA) || (stepDir & kPadRight)) {
                    ps.skillFocus = SkillFocus::kPerkTree;
                }
                if (edge & kPadY) {
                    if (ps.hud.pendingLevelUp) {
                        ps.skillFocus = SkillFocus::kLevelUpModal;
                        ps.levelUpDeferred = false;
                    } else if (a_pid == 1) {
                        ps.open = false;
                        g_p1Open.store(false, std::memory_order_relaxed);
                        QueueAction({ ActionKind::kOpenP2Stats, 1, 0, 0, 0 });
                    }
                }
            } else { // SkillFocus::kPerkTree
                if (ltEdge) {
                    ps.skillIdx = (ps.skillIdx + 17) % 18;
                    ps.perkIdx = 0;
                }
                if (rtEdge) {
                    ps.skillIdx = (ps.skillIdx + 1) % 18;
                    ps.perkIdx = 0;
                }
                const auto& tr = ps.trees[std::clamp(ps.skillIdx, 0, 17)];
                // Screen coordinates: +x right, +y down (so Up = dy=-1, Down = dy=+1)
                if (stepDir & kPadUp)    ps.perkIdx = MoveStarDirection(tr, ps.perkIdx,  0.0f, -1.0f);
                if (stepDir & kPadDown)  ps.perkIdx = MoveStarDirection(tr, ps.perkIdx,  0.0f,  1.0f);
                if (stepDir & kPadLeft)  ps.perkIdx = MoveStarDirection(tr, ps.perkIdx, -1.0f,  0.0f);
                if (stepDir & kPadRight) ps.perkIdx = MoveStarDirection(tr, ps.perkIdx,  1.0f,  0.0f);

                if ((edge & kPadA) && !tr.nodes.empty()) {
                    const auto& nd = tr.nodes[std::clamp(ps.perkIdx, 0, static_cast<int>(tr.nodes.size()) - 1)];
                    if (nd.canUnlock && nd.nextID) {
                        QueueAction({ ActionKind::kUnlockPerk, a_pid, nd.nextID, nd.baseID, 0 });
                    }
                }
                if ((edge & kPadY) && ps.hud.pendingLevelUp) {
                    ps.skillFocus = SkillFocus::kLevelUpModal;
                    ps.levelUpDeferred = false;
                }
            }
        } else if (ps.tab == MenuTab::kEffects) {
            const int cnt = static_cast<int>(ps.effects.size());
            if (cnt > 0) {
                if (stepDir & kPadUp)   ps.selEffect = (ps.selEffect + cnt - 1) % cnt;
                if (stepDir & kPadDown) ps.selEffect = (ps.selEffect + 1) % cnt;
            }
        } else if (ps.tab == MenuTab::kCoopHub) {
            constexpr int kNumHub = 6;
            if (stepDir & kPadUp)   ps.selCoop = (ps.selCoop + kNumHub - 1) % kNumHub;
            if (stepDir & kPadDown) ps.selCoop = (ps.selCoop + 1) % kNumHub;
            if (edge & kPadA) {
                switch (ps.selCoop) {
                case 0: // Map (Co-op Vote)
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    StartOrVoteWorldMapLocked(a_pid);
                    break;
                case 1: // Character Creator
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    OuroborosCharCreator::Get().ToggleForPlayer(a_pid);
                    break;
                case 2: // Teleport to Partner
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    QueueAction({ ActionKind::kTeleportToPartner, a_pid, 0, 0, 0 });
                    break;
                case 3: // Lobby
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    OuroborosLobby::Get().ToggleLobby();
                    break;
                case 4: // Reset Camera
                    g_camResetReq[a_pid].store(true, std::memory_order_relaxed);
                    SetToastLocked(ps, "Camera Re-Centered");
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    break;
                case 5: // Journal
                    ps.open = false;
                    (a_pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                    QueueAction({ ActionKind::kOpenJournal, a_pid, 0, 0, 0 });
                    break;
                }
            }
        }

        a_ioPad.buttons = 0;
        a_ioPad.leftTrigger = 0;
        a_ioPad.rightTrigger = 0;
        a_ioPad.thumbRX = 0;
        a_ioPad.thumbRY = 0;
        if (!a_unpausedMoveAllowed || ps.tab == MenuTab::kSkills) {
            a_ioPad.thumbLX = 0;
            a_ioPad.thumbLY = 0;
        }
        return true;
    }

    void SplitSlimUI::RenderFrame(const FrameRenderInfo& a_info)
    {
        auto* ui = RE::UI::GetSingleton();
        const bool mainMenuOpen = ui && ui->IsMenuOpen(RE::MainMenu::MENU_NAME);
        bool localSwap = a_info.swapSides;
        bool& swapRef = a_info.swapSidesPtr ? *a_info.swapSidesPtr : localSwap;

        OuroborosLobby::Get().TickAutoStartCoop(swapRef);

        RE::GFxMovieView* hudMovie = nullptr;
        if (ui) {
            if (auto hud = ui->GetMenu(RE::HUDMenu::MENU_NAME); hud && hud->uiMovie) {
                hudMovie = hud->uiMovie.get();
                const bool wantHide = a_info.splitActive && a_info.hideVanillaHUD;
                if (wantHide) {
                    if (hudMovie->GetVisible()) hudMovie->SetVisible(false);
                    g_hudWasHidden = true;
                } else if (g_hudWasHidden) {
                    hudMovie->SetVisible(true);
                    g_hudWasHidden = false;
                }
            }
        }

        const bool lobbyOpen = OuroborosLobby::Get().IsLobbyOpen();
        if (!a_info.splitActive) {
            if (IsAnyMenuOpen()) CloseAll();
            if (OuroborosCharCreator::Get().IsAnyOpen()) OuroborosCharCreator::Get().CloseAll();
            if (!mainMenuOpen && !lobbyOpen) {
                return;
            }
        } else if (OuroborosLobby::Get().ConsumePendingCharCreator()) {
            CloseAll();
            OuroborosCharCreator::Get().OpenForBoth();
        }

        if (!EnsureImGuiInit(a_info.device, a_info.context, a_info.hwnd)) return;
        OuroborosLobby::Get().EnsureLogoTexture(a_info.device);

        const auto nowTP = std::chrono::steady_clock::now();
        const float dt = std::clamp(std::chrono::duration<float>(nowTP - g_lastFrameTP).count(), 0.001f, 0.05f);
        g_lastFrameTP = nowTP;
        g_timeSec += dt;

        bool p0BleedOut = false;
        bool p1BleedOut = false;
        if (a_info.splitActive) {
            DispatchQueuedActions();
            RefreshRolloverPromptsFromHUD(hudMovie);

            auto* p1 = GetActorByPID(0);
            auto* p2 = GetActorByPID(1);
            p0BleedOut = (p1 && p1->AsActorState() && p1->AsActorState()->IsBleedingOut());
            p1BleedOut = (p2 && p2->AsActorState() && p2->AsActorState()->IsBleedingOut());
            ReapplySavedProgressionOnMainThread(p1, p2);

            // Auto-close container UI if target disappeared or player walked > 450u away
            {
                std::scoped_lock lk(g_uiMutex);
                for (int pid = 0; pid < 2; ++pid) {
                    auto& ps = g_players[pid];
                    if (!ps.containerHandle) continue;
                    auto* actor = (pid == 0) ? p1 : p2;
                    auto cRef = ps.containerHandle.get();
                    if (!cRef || !actor || actor->GetPosition().GetDistance(cRef->GetPosition()) > 450.0f) {
                        ps.containerHandle = {};
                        ps.containerItems.clear();
                        if (ps.tab == MenuTab::kLoot) {
                            ps.open = false;
                            ps.tab = ps.lastMainTab;
                            (pid == 0 ? g_p0Open : g_p1Open).store(false, std::memory_order_relaxed);
                        }
                    }
                }

                auto hasPromptDown = [](const std::vector<PromptLine>& lines) {
                    for (const auto& ln : lines) {
                        if (ln.isRevive && (ln.lifePct >= 0.0f || ln.text.find("Life") != std::string::npos)) return true;
                    }
                    return false;
                };
                const bool p0DownedNow = p0BleedOut || hasPromptDown(g_prompts[0]);
                const bool p1DownedNow = p1BleedOut || hasPromptDown(g_prompts[1]);
                g_players[0].partnerDowned = p1DownedNow;
                g_players[1].partnerDowned = p0DownedNow;

                RefreshHudSnapshot(0, p1, p2, g_players[0], g_players[0].hud);
                RefreshHudSnapshot(1, p2, p1, g_players[1], g_players[1].hud);
                RefreshQuickLootForPlayer(0, p1, p2, a_info.camYawP1, p1DownedNow, g_players[0]);
                RefreshQuickLootForPlayer(1, p2, p1, a_info.camYawP2, p0DownedNow, g_players[1]);
                if (g_players[0].open && g_players[0].menuDataDirty) RefreshMenuSnapshots(0, p1, g_players[0]);
                if (g_players[1].open && g_players[1].menuDataDirty) RefreshMenuSnapshots(1, p2, g_players[1]);
            }
        }

        ComPtr<ID3D11Texture2D> backBuffer;
        if (!a_info.swapChain ||
            FAILED(a_info.swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))) ||
            !backBuffer) {
            return;
        }
        D3D11_TEXTURE2D_DESC bbDesc{};
        backBuffer->GetDesc(&bbDesc);
        if (bbDesc.Width < 320 || bbDesc.Height < 240) return;

        auto makeSafeFmt = [](DXGI_FORMAT fmt) -> DXGI_FORMAT {
            switch (fmt) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS:    return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_TYPELESS:    return DXGI_FORMAT_B8G8R8A8_UNORM;
            case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
            case DXGI_FORMAT_R16G16B16A16_TYPELESS:return DXGI_FORMAT_R16G16B16A16_FLOAT;
            default:                               return fmt;
            }
        };
        D3D11_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = makeSafeFmt(bbDesc.Format);
        rtvDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;
        ComPtr<ID3D11RenderTargetView> rtv;
        HRESULT rtvHr = a_info.device->CreateRenderTargetView(backBuffer.Get(), &rtvDesc, &rtv);
        if (FAILED(rtvHr) || !rtv) {
            rtvHr = a_info.device->CreateRenderTargetView(backBuffer.Get(), nullptr, &rtv);
        }
        if (FAILED(rtvHr) || !rtv) return;

        DX11Guard guard(a_info.context);

        ImGui_ImplDX11_NewFrame();
        auto& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(bbDesc.Width), static_cast<float>(bbDesc.Height));
        io.DeltaTime = dt;
        ImGui::NewFrame();

        auto* dl = ImGui::GetForegroundDrawList();
        const float W = static_cast<float>(bbDesc.Width);
        const float H = static_cast<float>(bbDesc.Height);
        const float halfW = W * 0.5f;

        if (a_info.splitActive) {
            const int leftPID  = swapRef ? 0 : 1;
            const int rightPID = swapRef ? 1 : 0;
            const float leftYaw  = (leftPID == 0)  ? a_info.camYawP1 : a_info.camYawP2;
            const float rightYaw = (rightPID == 0) ? a_info.camYawP1 : a_info.camYawP2;
            const double nowSteady = SteadyNowSec();

            DoorVoteState voteSnap{};
            bool p0OpenSnap = false, p1OpenSnap = false;
            {
                std::scoped_lock lk(g_uiMutex);
                if (g_doorVote.active && nowSteady >= g_doorVote.expiresAtSec) {
                    const char* timeoutMsg = (g_doorVote.kind == CoopVoteKind::kWorldMap)
                        ? "World Map vote timed out"
                        : "Travel vote timed out";
                    g_doorVote.active = false;
                    g_doorVote.kind = CoopVoteKind::kNone;
                    SetToastLocked(g_players[0], timeoutMsg);
                    SetToastLocked(g_players[1], timeoutMsg);
                }
                voteSnap = g_doorVote;
                p0OpenSnap = g_players[0].open;
                p1OpenSnap = g_players[1].open;

                auto hasPromptDown = [](const std::vector<PromptLine>& lines) {
                    for (const auto& ln : lines) {
                        if (ln.isRevive && (ln.lifePct >= 0.0f || ln.text.find("Life") != std::string::npos)) return true;
                    }
                    return false;
                };
                const bool p0Downed = p0BleedOut || hasPromptDown(g_prompts[0]);
                const bool p1Downed = p1BleedOut || hasPromptDown(g_prompts[1]);

                DrawHalfHud(dl, 0.0f,  halfW, H, leftPID,  leftYaw,  g_players[leftPID],  dt);
                DrawHalfHud(dl, halfW, halfW, H, rightPID, rightYaw, g_players[rightPID], dt);

                DrawHalfPrompts(dl, 0.0f,  halfW, H, leftPID,  (leftPID == 0) ? p1Downed : p0Downed,  g_players[leftPID],  g_prompts[leftPID]);
                DrawHalfPrompts(dl, halfW, halfW, H, rightPID, (rightPID == 0) ? p1Downed : p0Downed, g_players[rightPID], g_prompts[rightPID]);

                DrawHalfQuickLoot(dl, 0.0f,  halfW, H, leftPID,  g_players[leftPID],  nowSteady);
                DrawHalfQuickLoot(dl, halfW, halfW, H, rightPID, g_players[rightPID], nowSteady);

                if (g_players[leftPID].open && !OuroborosCharCreator::Get().IsOpenForPlayer(leftPID)) {
                    DrawHalfMenu(dl, 0.0f, halfW, H, leftPID, g_players[leftPID], dt);
                }
                if (g_players[rightPID].open && !OuroborosCharCreator::Get().IsOpenForPlayer(rightPID)) {
                    DrawHalfMenu(dl, halfW, halfW, H, rightPID, g_players[rightPID], dt);
                }
            }

            if (voteSnap.active) {
                DrawCoopVoteBanner(dl, W, H, leftPID, rightPID, voteSnap, p0OpenSnap, p1OpenSnap, nowSteady);
            }

            if (OuroborosCharCreator::Get().IsAnyOpen()) {
                if (g_fontCreator) ImGui::PushFont(g_fontCreator);
                OuroborosCharCreator::Get().TickMainThreadAndRender(dl, halfW, H, swapRef, dt);
                if (g_fontCreator) ImGui::PopFont();
            }
        }

        if (g_fontCreator) ImGui::PushFont(g_fontCreator);
        OuroborosAlyslcSkin::Get().TickAndRender(dl, W, H, dt, mainMenuOpen);
        if (g_fontCreator) ImGui::PopFont();

        OuroborosLobby::Get().RenderOverlay(dl, W, H, dt, mainMenuOpen, a_info.splitActive, swapRef);

        ImGui::Render();

        ID3D11RenderTargetView* rtvArr[1] = { rtv.Get() };
        a_info.context->OMSetRenderTargets(1, rtvArr, nullptr);
        D3D11_VIEWPORT vp{ 0.0f, 0.0f, W, H, 0.0f, 1.0f };
        a_info.context->RSSetViewports(1, &vp);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    void SplitSlimUI::NormalizeCoopPlayerAttributes(RE::Actor* a_actor, bool a_force)
    {
        if (!a_actor || a_actor == RE::PlayerCharacter::GetSingleton()) return;
        const auto fid = a_actor->GetFormID();
        if (!a_force && g_normalizedP2FormID == fid) return;
        g_normalizedP2FormID = fid;

        auto containsCI = [](const char* hay, const char* needle) -> bool {
            if (!hay || !*hay || !needle || !*needle) return false;
            std::string h(hay);
            std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return h.find(needle) != std::string::npos;
        };
        auto isCotrRace = [&](const RE::TESRace* r) -> bool {
            if (!r) return false;
            if (auto* f = r->GetFile(0)) {
                const char* fn = f->GetFilename().data();
                if (containsCI(fn, "cor_allrace") || containsCI(fn, "cotr") || containsCI(fn, "cor_")) return true;
            }
            if (const char* ed = r->GetFormEditorID(); ed && *ed) {
                if (containsCI(ed, "00dz") || containsCI(ed, "cotr") || containsCI(ed, "cor_")) return true;
            }
            return false;
        };

        // 1. Strip SkyValor follower health ability & perk if present
        bool strippedSpell = false, strippedPerk = false;
        if (auto* sp = RE::TESForm::LookupByEditorID<RE::SpellItem>("SkyValor_Follower_Ability_Health")) {
            if (a_actor->HasSpell(sp)) {
                a_actor->RemoveSpell(sp);
                strippedSpell = true;
            }
        }
        if (auto* pk = RE::TESForm::LookupByEditorID<RE::BGSPerk>("SkyValor_Follower_Damage_Multiplier")) {
            if (a_actor->HasPerk(pk)) {
                a_actor->RemovePerk(pk);
                strippedPerk = true;
            }
        }

        // 2. Restore vanilla level-1 NPC stat offsets (50/50/50) matching Player Character base
        if (auto* npc = a_actor->GetActorBase()) {
            npc->actorData.healthOffset  = 50;
            npc->actorData.magickaOffset = 50;
            npc->actorData.staminaOffset = 50;
        }

        // 3. Determine exact vanilla/load-order race starting attributes (preserving COTR race equivalents too)
        float sHP = 50.0f, sMP = 50.0f, sSP = 50.0f;
        RE::TESRace* race = a_actor->GetRace();
        if (race) {
            sHP = race->data.startingHealth;
            sMP = race->data.startingMagicka;
            sSP = race->data.startingStamina;
            if (isCotrRace(race) && sHP == 50.0f && sMP == 50.0f && sSP == 50.0f) {
                if (const char* rName = race->GetName(); rName && *rName) {
                    if (auto* dh = RE::TESDataHandler::GetSingleton()) {
                        for (auto* cand : dh->GetFormArray<RE::TESRace>()) {
                            if (!cand || cand == race) continue;
                            if (!cand->data.flags.all(RE::RACE_DATA::Flag::kPlayable)) continue;
                            if (isCotrRace(cand)) continue;
                            if (const char* cn = cand->GetName(); cn && _stricmp(cn, rName) == 0) {
                                sHP = cand->data.startingHealth;
                                sMP = cand->data.startingMagicka;
                                sSP = cand->data.startingStamina;
                                break;
                            }
                        }
                    }
                }
            }
        }

        const float targetBaseHP = sHP + 50.0f;
        const float targetBaseMP = sMP + 50.0f;
        const float targetBaseSP = sSP + 50.0f;

        if (auto* avo = a_actor->AsActorValueOwner()) {
            const float oldBaseHP = avo->GetBaseActorValue(RE::ActorValue::kHealth);
            const float oldBaseMP = avo->GetBaseActorValue(RE::ActorValue::kMagicka);
            const float oldBaseSP = avo->GetBaseActorValue(RE::ActorValue::kStamina);

            avo->SetBaseActorValue(RE::ActorValue::kHealth,  targetBaseHP);
            avo->SetBaseActorValue(RE::ActorValue::kMagicka, targetBaseMP);
            avo->SetBaseActorValue(RE::ActorValue::kStamina, targetBaseSP);

            constexpr std::array<RE::ActorValue, 3> kResAVs = {
                RE::ActorValue::kHealth, RE::ActorValue::kMagicka, RE::ActorValue::kStamina
            };
            for (const auto av : kResAVs) {
                const float mx = (std::max)(1.0f, avo->GetPermanentActorValue(av) +
                    a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, av));
                const float cur = avo->GetActorValue(av);
                if (cur > mx + 0.5f) {
                    avo->DamageActorValue(av, cur - mx);
                }
            }

            logger::info("[SplitSlimUI] Normalized P2 {:08X} ('{}', race='{}') base stats: ({:.0f}/{:.0f}/{:.0f}) -> ({:.0f}/{:.0f}/{:.0f}) [strippedSpell={}, strippedPerk={}]",
                fid,
                a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "P2",
                (race && race->GetName()) ? race->GetName() : "?",
                oldBaseHP, oldBaseMP, oldBaseSP,
                targetBaseHP, targetBaseMP, targetBaseSP,
                strippedSpell, strippedPerk);
        }
    }

    void SplitSlimUI::Shutdown()
    {
        OuroborosLobby::Get().ReleaseResources();
        if (g_imguiInit) {
            ImGui_ImplDX11_Shutdown();
            ImGui::DestroyContext();
            g_imguiInit = false;
            g_boundDev = nullptr;
        }
    }
}
