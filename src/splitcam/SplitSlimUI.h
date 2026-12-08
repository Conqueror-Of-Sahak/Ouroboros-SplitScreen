#pragma once

#include <cstdint>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;

namespace RE
{
    class Actor;
    class TESObjectREFR;
}

namespace OuroborosSplitCam
{
    struct PadSnapshot
    {
        std::uint16_t buttons{ 0 };
        std::uint8_t  leftTrigger{ 0 };
        std::uint8_t  rightTrigger{ 0 };
        std::int16_t  thumbLX{ 0 };
        std::int16_t  thumbLY{ 0 };
        std::int16_t  thumbRX{ 0 };
        std::int16_t  thumbRY{ 0 };
    };

    struct FrameRenderInfo
    {
        ID3D11Device*        device{ nullptr };
        ID3D11DeviceContext* context{ nullptr };
        IDXGISwapChain*      swapChain{ nullptr };
        void*                hwnd{ nullptr };
        bool                 splitActive{ false };
        bool                 swapSides{ false }; // false = P2 Left / P1 Right
        bool*                swapSidesPtr{ nullptr };
        bool                 hideVanillaHUD{ true };
        bool                 doublePassMode{ true };
        float                camYawP1{ 0.0f };   // Skyrim world radians (0 = +Y North, CW)
        float                camYawP2{ 0.0f };
    };

    // Oroborous Split-Screen HUD + Pure Grid Inventory + Container/Gift Grid Intercept +
    // Vanilla-Style Horizontal Constellation Carousel + Menu-Based Co-op Hub.
    class SplitSlimUI
    {
    public:
        static SplitSlimUI& Get();

        // Register SKSE co-save serialization callbacks ('SSCM') so P1 & P2 in-half unlocked perks
        // and P2 claimed level-up attribute gains persist seamlessly across Save & Load with ALYSLC.
        void RegisterSerialization();

        // Intercept & process per-player XInput for slim half-menus.
        // Returns true if this player's half-menu is currently OPEN (so camera RS is paused and menu buttons are eaten).
        bool ProcessPadInput(int a_pid, PadSnapshot& a_ioPad, bool a_splitActive, bool a_unpausedMoveAllowed);

        // Returns true if either player currently has a slim half-menu open.
        bool IsAnyMenuOpen() const;
        bool IsPlayerMenuOpen(int a_pid) const;

        // Open / close native Oroborous Container/Loot/Gift Grid UI for a specific player.
        void OpenContainerForPlayer(int a_pid, RE::TESObjectREFR* a_container, bool a_isSteal, bool a_isGiftMode);
        void CloseContainerForPlayer(int a_pid);

        // Open a specific tab cleanly (0=Inventory, 1=Magic, 2=Skills, 3=Effects, 4=Co-op Hub).
        void OpenMenuForPlayer(int a_pid, int a_tabIndex);

        // One-shot camera reset trigger requested from the Co-op Menu Hub.
        bool ConsumeCameraResetRequest(int a_pid);

        // Load-Door Travel Vote: called from TESObjectDOOR::Activate hook when a co-op player activates
        // an unlocked load door. Returns true if both players have agreed and the door should activate now.
        bool OnLoadDoorActivated(int a_pid, RE::TESObjectREFR* a_door, const char* a_destName);
        bool IsDoorApprovedForBypass(std::uint32_t a_doorFormID) const;
        void ClearDoorVote();

        // World Map Co-op Vote: prevents one player from suddenly interrupting the other with fullscreen MapMenu.
        bool OnWorldMapRequested(int a_pid);
        bool IsMapApprovedForBypass() const;

        // Close both halves (e.g. on game load or fullscreen menu open).
        void CloseAll();

        // Remove SkyValor follower stat bloat from P2-P4 while keeping vanilla/load-order race attributes intact.
        void NormalizeCoopPlayerAttributes(RE::Actor* a_actor, bool a_force = false);

        // Render slim per-half HUD (top-center compass + Ouroboros-palette bars + Quick-Flask + equipped pills)
        // and any open per-half Oroborous menus onto the backbuffer.
        void RenderFrame(const FrameRenderInfo& a_info);

        void Shutdown();

    private:
        SplitSlimUI() = default;
        ~SplitSlimUI() { Shutdown(); }
    };
}
