#pragma once

#include <cstdint>

struct ImDrawList;

namespace OuroborosSplitCam
{
    struct PadSnapshot;

    struct CharCreatorCamPose
    {
        bool  active{ false };
        float yawOffsetRad{ 0.0f }; // relative to actor's facing direction (0 = facing front of actor!)
        float pitchRad{ 0.06f };
        float distance{ 105.0f };
        float heightOffset{ 118.0f };
        float shoulderOffset{ -24.0f }; // shifts character to the RIGHT of the half-screen, clear of left menu panel!
    };

    // Simultaneous Per-Half Split-Screen Character Creator ("ShowRaceMenu" inside each player's own screen!).
    // Works independently for BOTH P1 and P2 at the same time with live 3D rotating camera preview,
    // scrollable categories (Race, Sex, Weight, Preset, Hair, Hair Color, Eyes, Brows, Beard, Scars, Skin Tone),
    // and optional [Y] handoff to full RaceMenu for P1!
    class OroborousCharCreator
    {
    public:
        static OroborousCharCreator& Get();

        // Queries SKEE (RaceMenu skee64.dll) Preset / Overlay / ActorUpdateManager interfaces (call on kPostPostLoad!)
        void AcquireSkeeInterfaces();

        void OpenForBoth();
        void ToggleForPlayer(int a_pid);
        void CloseAll();

        bool IsOpenForPlayer(int a_pid) const;
        bool IsAnyOpen() const;

        // Processes per-player controller input when this player's Character Creator is open (or LB+Back toggle).
        // Returns true if this player's Character Creator consumed input this frame.
        bool ProcessPadInput(int a_pid, PadSnapshot& a_ioPad, bool a_splitActive);

        // Live 3D preview camera pose override for SplitCamMain (faces front of actor, orbits with Right Stick!)
        CharCreatorCamPose GetCameraPose(int a_pid) const;

        // Dispatches queued main-thread appearance mutations & renders open per-half Character Creator panels
        void TickMainThreadAndRender(ImDrawList* a_dl, float a_halfW, float a_screenH, bool a_swapSides, float a_dt);

    private:
        OroborousCharCreator() = default;
    };
}
