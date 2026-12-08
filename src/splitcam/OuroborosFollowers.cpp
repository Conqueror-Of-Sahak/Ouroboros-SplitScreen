#include "PCH.h"

#include "splitcam/OuroborosFollowers.h"
#include "api/ALYSLC_API.h"

#include <RE/C/Character.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace OuroborosSplitCam
{
    namespace
    {
        constexpr RE::FormID kDialogueFollowerQuestID      = 0x000750BAu;
        constexpr RE::FormID kPlayerFollowerCountGlobID    = 0x000BCC98u;
        constexpr RE::FormID kCurrentFollowerFactionID     = 0x0005C84Eu;
        constexpr RE::FormID kPlayerFollowerPackageID      = 0x0005C84Bu;

        constexpr std::array<const char*, 12> kExternalFollowerFrameworks = {
            "nwsFollowerFramework.esp",
            "EFFCore.esm",
            "AmazingFollowerTweaks.esp",
            "iAFT.esp",
            "SimpleFollowerExtension.esp",
            "SimpleFollowerExtensionAE.esp",
            "UMF.esm",
            "MultipleFollowers.esp",
            "BusyFollowerFramework.esp",
            "FollowerLivePackage.esp",
            "MFF_Core.esm",
            "UFO - Ultimate Follower Overhaul.esp"
        };

        std::mutex              g_flwMtx;
        std::vector<RE::FormID> g_managedFollowers;
        std::atomic<bool>       g_multiFollowerActive{ false };
        std::atomic<bool>       g_hooksInstalled{ false };
        std::atomic<bool>       g_hasManagedFollowers{ false };
        std::atomic<int>        g_maxVanillaFollowers{ 3 };

        RE::TESQuest*   g_dialogueFollowerQuest  = nullptr;
        RE::TESGlobal*  g_playerFollowerCount    = nullptr;
        RE::TESFaction* g_currentFollowerFaction = nullptr;
        RE::TESPackage* g_playerFollowerPackage  = nullptr;

        ALYSLC_API::IVALYSLC1* GetAlyslcApiCached()
        {
            static ALYSLC_API::IVALYSLC1* s_api = nullptr;
            if (!s_api) {
                if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
                    s_api = static_cast<ALYSLC_API::IVALYSLC1*>(p);
                }
            }
            return s_api;
        }

        bool IsCoopPlayerActor(RE::Actor* a_actor)
        {
            if (!a_actor) return false;
            if (a_actor->IsPlayerRef()) return true;

            if (auto* api = GetAlyslcApiCached(); api && api->IsSessionActive()) {
                if (api->IsALYSLCCharacter(a_actor->GetHandle())) {
                    return true;
                }
            }

            if (auto* f = a_actor->GetFile(0); f && _stricmp(f->GetFilename().data(), ALYSLC_API::ALYSLCPluginName) == 0) {
                return true;
            }
            if (auto* base = a_actor->GetActorBase()) {
                if (auto* bf = base->GetFile(0); bf && _stricmp(bf->GetFilename().data(), ALYSLC_API::ALYSLCPluginName) == 0) {
                    return true;
                }
            }
            return false;
        }

        bool IsActiveVanillaFollower(RE::Actor* a_actor)
        {
            if (!a_actor || IsCoopPlayerActor(a_actor)) return false;
            if (a_actor->IsDead() || a_actor->IsDeleted() || a_actor->IsDisabled()) return false;
            if (!a_actor->IsPlayerTeammate()) return false;
            if (!g_currentFollowerFaction || !a_actor->IsInFaction(g_currentFollowerFaction)) return false;
            return true;
        }

        RE::Actor* GetDialogueFollowerAlias0Actor()
        {
            if (!g_dialogueFollowerQuest) return nullptr;
            const auto refHandle = g_dialogueFollowerQuest->GetAliasedRef(0);
            if (!refHandle) return nullptr;
            const auto ptr = refHandle.get();
            return ptr ? ptr->As<RE::Actor>() : nullptr;
        }

        void SyncManagedFollowersLocked()
        {
            std::vector<RE::FormID> cleaned;
            cleaned.reserve(g_managedFollowers.size() + 1);

            for (const RE::FormID id : g_managedFollowers) {
                if (id == 0) continue;
                if (std::find(cleaned.begin(), cleaned.end(), id) != cleaned.end()) continue;
                if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                    if (!IsActiveVanillaFollower(actor)) {
                        continue;
                    }
                    cleaned.push_back(id);
                }
            }

            if (auto* alias0 = GetDialogueFollowerAlias0Actor(); alias0 && IsActiveVanillaFollower(alias0)) {
                const RE::FormID aid = alias0->GetFormID();
                if (std::find(cleaned.begin(), cleaned.end(), aid) == cleaned.end()) {
                    cleaned.push_back(aid);
                }
            }

            g_managedFollowers = std::move(cleaned);
            g_hasManagedFollowers.store(!g_managedFollowers.empty(), std::memory_order_release);
        }

        struct SetDialogueWithPlayerHook
        {
            static bool thunk(RE::Character* a_this, bool a_flag, bool a_forceGreet, RE::TESTopicInfo* a_topic)
            {
                if (!g_multiFollowerActive.load(std::memory_order_relaxed) || !a_this || IsCoopPlayerActor(a_this) ||
                    !g_dialogueFollowerQuest || !g_playerFollowerCount) {
                    return func(a_this, a_flag, a_forceGreet, a_topic);
                }

                if (a_flag) {
                    bool isManaged = false;
                    int managedCount = 0;
                    {
                        std::scoped_lock lk(g_flwMtx);
                        SyncManagedFollowersLocked();
                        isManaged = std::find(g_managedFollowers.begin(), g_managedFollowers.end(), a_this->GetFormID()) != g_managedFollowers.end();
                        managedCount = static_cast<int>(g_managedFollowers.size());
                    }

                    if (isManaged) {
                        // Make sure DialogueFollower Alias 0 points at the exact follower being spoken to
                        // (needed for both P1 and P2 so Wait / Follow / Trade / Dismiss / follower mods target them).
                        g_dialogueFollowerQuest->ForceRefIntoAlias(0, a_this);
                        g_playerFollowerCount->value = 1.0f;
                    } else {
                        const int maxF = g_maxVanillaFollowers.load(std::memory_order_relaxed);
                        g_playerFollowerCount->value = (managedCount < maxF) ? 0.0f : 1.0f;
                    }

                    return func(a_this, a_flag, a_forceGreet, a_topic);
                } else {
                    const bool res = func(a_this, a_flag, a_forceGreet, a_topic);

                    bool stillFollowing = false;
                    RE::FormID remainingId = 0;
                    float newCount = 0.0f;
                    {
                        std::scoped_lock lk(g_flwMtx);
                        SyncManagedFollowersLocked();
                        stillFollowing = std::find(g_managedFollowers.begin(), g_managedFollowers.end(), a_this->GetFormID()) != g_managedFollowers.end();
                        remainingId = g_managedFollowers.empty() ? 0 : g_managedFollowers.back();
                        newCount = static_cast<float>(g_managedFollowers.size());
                    }

                    g_playerFollowerCount->value = newCount;

                    if (!stillFollowing && !IsActiveVanillaFollower(a_this)) {
                        a_this->EvaluatePackage(true, true);
                    }

                    if (!GetDialogueFollowerAlias0Actor() && remainingId != 0) {
                        if (auto* rem = RE::TESForm::LookupByID<RE::Actor>(remainingId); rem && IsActiveVanillaFollower(rem)) {
                            g_dialogueFollowerQuest->ForceRefIntoAlias(0, rem);
                        }
                    }

                    return res;
                }
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        struct CheckForCurrentAliasPackageHook
        {
            static RE::TESPackage* thunk(RE::Character* a_this)
            {
                auto* origPkg = func(a_this);
                if (origPkg) {
                    return origPkg;
                }
                if (!g_multiFollowerActive.load(std::memory_order_relaxed) ||
                    !g_hasManagedFollowers.load(std::memory_order_acquire) ||
                    !a_this || !g_playerFollowerPackage) {
                    return nullptr;
                }
                if (!IsActiveVanillaFollower(a_this)) {
                    return nullptr;
                }

                bool isManaged = false;
                {
                    std::scoped_lock lk(g_flwMtx);
                    isManaged = std::find(g_managedFollowers.begin(), g_managedFollowers.end(), a_this->GetFormID()) != g_managedFollowers.end();
                }
                if (!isManaged) {
                    return nullptr;
                }

                if (auto* avo = a_this->AsActorValueOwner()) {
                    if (avo->GetActorValue(RE::ActorValue::kWaitingForPlayer) >= 0.5f) {
                        return nullptr;
                    }
                }
                return g_playerFollowerPackage;
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };
    }

    void OuroborosFollowers::InitializeOnDataLoaded(int a_maxVanillaFollowers)
    {
        g_maxVanillaFollowers.store(std::clamp(a_maxVanillaFollowers, 1, 10), std::memory_order_relaxed);

        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            logger::error("[OuroborosFollowers] TESDataHandler unavailable on DataLoaded.");
            return;
        }

        for (const char* espName : kExternalFollowerFrameworks) {
            if (dh->LookupModByName(espName)) {
                g_multiFollowerActive.store(false, std::memory_order_relaxed);
                logger::info("[OuroborosFollowers] Detected external follower framework '{}'; yielding follower slot management for 100% compatibility",
                    espName);
                return;
            }
        }

        g_dialogueFollowerQuest  = dh->LookupForm<RE::TESQuest>(kDialogueFollowerQuestID, "Skyrim.esm");
        g_playerFollowerCount    = dh->LookupForm<RE::TESGlobal>(kPlayerFollowerCountGlobID, "Skyrim.esm");
        g_currentFollowerFaction = dh->LookupForm<RE::TESFaction>(kCurrentFollowerFactionID, "Skyrim.esm");
        g_playerFollowerPackage  = dh->LookupForm<RE::TESPackage>(kPlayerFollowerPackageID, "Skyrim.esm");

        if (!g_dialogueFollowerQuest || !g_playerFollowerCount || !g_currentFollowerFaction || !g_playerFollowerPackage) {
            logger::error("[OuroborosFollowers] Missing core Skyrim.esm follower forms (quest={}, glob={}, fact={}, pkg={}). Disabling.",
                g_dialogueFollowerQuest != nullptr,
                g_playerFollowerCount != nullptr,
                g_currentFollowerFaction != nullptr,
                g_playerFollowerPackage != nullptr);
            return;
        }

        if (!g_hooksInstalled.exchange(true, std::memory_order_acq_rel)) {
            REL::Relocation<std::uintptr_t> charVtbl{ RE::VTABLE_Character[0] };
            SetDialogueWithPlayerHook::func      = charVtbl.write_vfunc(0x41, &SetDialogueWithPlayerHook::thunk);
            CheckForCurrentAliasPackageHook::func = charVtbl.write_vfunc(0x49, &CheckForCurrentAliasPackageHook::thunk);
        }

        g_multiFollowerActive.store(true, std::memory_order_relaxed);
        logger::info("[OuroborosFollowers] Active (maxVanillaFollowers={}, zero-ESP hooks on Character::SetDialogueWithPlayer & CheckForCurrentAliasPackage)",
            g_maxVanillaFollowers.load(std::memory_order_relaxed));
    }

    void OuroborosFollowers::OnPostLoadGame()
    {
        if (!g_multiFollowerActive.load(std::memory_order_relaxed)) return;

        std::vector<RE::FormID> activeCopy;
        {
            std::scoped_lock lk(g_flwMtx);
            SyncManagedFollowersLocked();
            activeCopy = g_managedFollowers;
        }

        if (g_playerFollowerCount) {
            g_playerFollowerCount->value = static_cast<float>(activeCopy.size());
        }

        for (const RE::FormID fid : activeCopy) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(fid); actor && IsActiveVanillaFollower(actor)) {
                actor->EvaluatePackage(true, false);
            }
        }

        if (!GetDialogueFollowerAlias0Actor() && !activeCopy.empty()) {
            if (auto* first = RE::TESForm::LookupByID<RE::Actor>(activeCopy.back()); first && IsActiveVanillaFollower(first)) {
                g_dialogueFollowerQuest->ForceRefIntoAlias(0, first);
            }
        }

        logger::info("[OuroborosFollowers] OnPostLoadGame synced {} active vanilla follower(s)", activeCopy.size());
    }

    void OuroborosFollowers::OnCosaveSave(SKSE::SerializationInterface* a_intfc)
    {
        if (!a_intfc) return;
        std::vector<RE::FormID> snapshot;
        {
            std::scoped_lock lk(g_flwMtx);
            if (g_multiFollowerActive.load(std::memory_order_relaxed)) {
                SyncManagedFollowersLocked();
            }
            snapshot = g_managedFollowers;
        }

        if (!a_intfc->OpenRecord(kCosaveRecFollowers, kCosaveFollowersVer)) return;
        const std::uint32_t count = static_cast<std::uint32_t>(snapshot.size());
        a_intfc->WriteRecordData(&count, sizeof(count));
        for (const RE::FormID id : snapshot) {
            a_intfc->WriteRecordData(&id, sizeof(id));
        }
    }

    void OuroborosFollowers::OnCosaveLoad(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
    {
        if (!a_intfc || a_type != kCosaveRecFollowers || a_version != kCosaveFollowersVer) return;
        std::uint32_t count = 0;
        if (!a_intfc->ReadRecordData(&count, sizeof(count))) return;

        std::vector<RE::FormID> loaded;
        const std::uint32_t safeCount = (std::min)(count, 32u);
        loaded.reserve(safeCount);
        for (std::uint32_t i = 0; i < safeCount; ++i) {
            RE::FormID raw = 0;
            if (!a_intfc->ReadRecordData(&raw, sizeof(raw))) break;
            RE::FormID resolved = 0;
            if (a_intfc->ResolveFormID(raw, resolved) && resolved != 0) {
                if (std::find(loaded.begin(), loaded.end(), resolved) == loaded.end()) {
                    loaded.push_back(resolved);
                }
            }
        }

        std::scoped_lock lk(g_flwMtx);
        g_managedFollowers = std::move(loaded);
        g_hasManagedFollowers.store(!g_managedFollowers.empty(), std::memory_order_release);
    }

    void OuroborosFollowers::OnCosaveRevert()
    {
        std::scoped_lock lk(g_flwMtx);
        g_managedFollowers.clear();
        g_hasManagedFollowers.store(false, std::memory_order_release);
    }

    bool OuroborosFollowers::IsMultiFollowerActive() const noexcept
    {
        return g_multiFollowerActive.load(std::memory_order_relaxed);
    }

    int OuroborosFollowers::GetMaxVanillaFollowers() const noexcept
    {
        return g_maxVanillaFollowers.load(std::memory_order_relaxed);
    }
}
