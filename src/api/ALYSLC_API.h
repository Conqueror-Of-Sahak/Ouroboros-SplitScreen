#pragma once

#include <cstdint>

// Runtime-resolved ALYSLC (Adventurers Like You: Skyrim Local Co-op) plugin API.
// Matches Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op include/ModAPI.h
// (ALYSLCInterface inherits IVALYSLC3 while RequestPluginAPI accepts V1/V2).
// Zero hard DLL import dependency: returns nullptr when ALYSLC.dll is not loaded.
namespace ALYSLC_API
{
    constexpr const auto ALYSLCPluginName = "ALYSLC.esp";

    enum class InterfaceVersion : std::uint8_t
    {
        V1 = 0,
        V2 = 1,
        V3 = 2
    };

    class IVALYSLC1
    {
    public:
        [[nodiscard]] virtual RE::ActorHandle GetALYSLCPlayerByDID(std::int32_t a_deviceID) const noexcept = 0;
        [[nodiscard]] virtual RE::ActorHandle GetALYSLCPlayerByPID(std::int32_t a_playerID) const noexcept = 0;
        [[nodiscard]] virtual std::int32_t    GetALYSLCPlayerDID(RE::ActorHandle a_actorHandle) const noexcept = 0;
        [[nodiscard]] virtual std::int32_t    GetALYSLCPlayerPID(RE::ActorHandle a_actorHandle) const noexcept = 0;
        [[nodiscard]] virtual bool            IsALYSLCCharacter(RE::ActorHandle a_actorHandle) const noexcept = 0;
        [[nodiscard]] virtual bool            IsALYSLCPlayer(RE::ActorHandle a_actorHandle) const noexcept = 0;
        [[nodiscard]] virtual bool            IsSessionActive() const noexcept = 0;
    };

    class IVALYSLC2 : public IVALYSLC1
    {
    public:
        [[nodiscard]] virtual bool IsPerformingAction(
            RE::ActorHandle a_playerActorHandle,
            std::uint32_t   a_playerActionIndex) const noexcept = 0;
        [[nodiscard]] virtual bool IsPressingInput(
            RE::ActorHandle a_playerActorHandle,
            std::uint32_t   a_inputIndex) const noexcept = 0;
    };

    class IVALYSLC3 : public IVALYSLC2
    {
    public:
        virtual void AddSkillXP(
            RE::ActorHandle a_playerActorHandle,
            RE::ActorValue  a_skillAV,
            float           a_baseXP) const noexcept = 0;
        [[nodiscard]] virtual std::int32_t    GetMenuControlPID() const noexcept = 0;
        [[nodiscard]] virtual RE::ActorHandle GetMenuControlPlayer() const noexcept = 0;
        virtual void RequestMenuControl(
            std::int32_t        a_playerID,
            RE::BSFixedString   a_menuName,
            RE::ObjectRefHandle a_assocObjRefHandle) const noexcept = 0;
    };

    using _RequestPluginAPI = void* (*)(const InterfaceVersion);

    [[nodiscard]] inline void* RequestPluginAPI(const InterfaceVersion a_ver = InterfaceVersion::V1) noexcept
    {
        HMODULE pluginHandle = ::GetModuleHandleA("ALYSLC.dll");
        if (!pluginHandle) {
            return nullptr;
        }
        auto fn = reinterpret_cast<_RequestPluginAPI>(
            ::GetProcAddress(pluginHandle, "RequestPluginAPI"));
        return fn ? fn(a_ver) : nullptr;
    }

    // Request ALYSLC's singleton (ALYSLCInterface inherits IVALYSLC3; RequestPluginAPI
    // in ALYSLC 1.0.x accepts V2/V1 and returns the full ALYSLCInterface* singleton).
    [[nodiscard]] inline IVALYSLC3* RequestFullInterface() noexcept
    {
        if (auto* p = RequestPluginAPI(InterfaceVersion::V3)) return static_cast<IVALYSLC3*>(p);
        if (auto* p = RequestPluginAPI(InterfaceVersion::V2)) return static_cast<IVALYSLC3*>(p);
        if (auto* p = RequestPluginAPI(InterfaceVersion::V1)) return static_cast<IVALYSLC3*>(p);
        return nullptr;
    }

    // Safe player lookup by PID [0..3]: scans GetALYSLCPlayerByDID(0..7) + GetALYSLCPlayerPID
    // to work around the `!!glob.coopPlayers[a_playerID]` typo inside ALYSLC 1.0.6's
    // GetALYSLCPlayerByPID implementation!
    [[nodiscard]] inline RE::ActorHandle FindPlayerByPID(const IVALYSLC1* a_api, std::int32_t a_pid) noexcept
    {
        if (!a_api || !a_api->IsSessionActive() || a_pid < 0 || a_pid > 3) {
            return {};
        }
        // Try native GetALYSLCPlayerByPID first (verify .get() in case ALYSLC returns an invalid non-zero handle)
        if (const auto direct = a_api->GetALYSLCPlayerByPID(a_pid); direct && direct.get()) {
            return direct;
        }
        // Scan device IDs 0..3 (XInput controllers) and 4..7 (KB+M)
        for (std::int32_t did = 0; did < 8; ++did) {
            const auto h = a_api->GetALYSLCPlayerByDID(did);
            if (h && h.get() && a_api->GetALYSLCPlayerPID(h) == a_pid) {
                return h;
            }
        }
        if (a_pid == 0) {
            if (auto* p1 = RE::PlayerCharacter::GetSingleton()) {
                return p1->GetHandle();
            }
        }
        return {};
    }
}
