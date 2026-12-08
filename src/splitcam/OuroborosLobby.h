#pragma once

#include <array>
#include <cstdint>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;
struct ImDrawList;
struct ImFont;

namespace OuroborosSplitCam
{
    struct PadSnapshot;

    // 100% Original Ouroboros Co-op Main Menu Integration & Visual P1-P4 Controller Side-Select Lobby.
    //  - Renders a sleek "CO-OP (SPLIT SCREEN)" entry with the 3D Skyrim-gold Ouroboros sprite on MainMenu
    //  - Lets controllers P1..P4 slide Left / Right visually to choose screen sides & ready up
    //  - Launches Continue / New Co-op Game / Arm-for-Load cleanly while keeping original summon & L3+R3/F8 fallback intact
    class OuroborosLobby
    {
    public:
        static OuroborosLobby& Get();

        // Toggle / open the controller side-select lobby (works on MainMenu AND in-game via F9!)
        void ToggleLobby();
        void OpenLobbyFromMainMenu();
        void CloseLobby();

        bool IsLobbyOpen() const;
        bool IsMainMenuOpen() const;

        // Live physical controller presence notification (xinputPort 0..3)
        void SetPortConnected(int a_xinputPort, bool a_connected);

        // Returns true if lobby currently owns controller input (so Skyrim MainMenu/gameplay ignores pad events while open)
        bool ProcessRawPad(int a_userIndex, PadSnapshot& a_ioPad, bool a_mainMenuOpen, bool a_splitActive);

        // Called from SplitCamMain when gameplay loads/starts to apply chosen sides & auto-start co-op if armed
        void OnGameLoadOrNewGame(bool a_isNewGame);
        void TickAutoStartCoop(bool& a_ioSwapSides);

        // Consumes a one-shot request to open the simultaneous Split-Screen Character Creator!
        bool ConsumePendingCharCreator();

        // Returns true once to suppress the single automatic New-Game RaceSexMenu popup
        // so in-room RaceMenu activators and [Y] Full RaceMenu always work normally afterward.
        bool ConsumeStartupRaceMenuSuppression();
        void AllowVanillaRaceMenuOnce();

        // Loads the Ouroboros Main Menu + Split_Screen_Lobby_Assets PNG textures via WIC -> DX11 SRVs
        void EnsureLogoTexture(ID3D11Device* a_dev);
        void SetMainMenuFonts(ImFont* a_kicker, ImFont* a_skyrim, ImFont* a_sub, ImFont* a_row);
        void ReleaseResources();

        // Render Main Menu "CO-OP (SPLIT SCREEN)" entry AND/OR the interactive P1-P4 Controller Lobby modal
        void RenderOverlay(ImDrawList* a_dl, float a_screenW, float a_screenH, float a_dt,
                           bool a_mainMenuOpen, bool a_splitActive, bool& a_ioSwapSides);

        // Live controller-side assignment query
        // side: -1 = Left Screen, 0 = Center/Unassigned, +1 = Right Screen
        int GetControllerSide(int a_userIndex) const;
        int GetPlayerCountSetting() const;

    private:
        OuroborosLobby() = default;
    };
}
