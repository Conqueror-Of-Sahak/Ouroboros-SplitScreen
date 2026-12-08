#pragma once

struct ImDrawList;

namespace OuroborosSplitCam
{
    // Reskins ALYSLC's UIExtensions (CustomMenu) & MessageBoxMenu dialogs into
    // Ouroboros dark-obsidian / weathered-gold panels without disturbing the
    // underlying Scaleform focus, callbacks, or ALYSLC controller ownership.
    class OuroborosAlyslcSkin
    {
    public:
        static OuroborosAlyslcSkin& Get();

        void TickAndRender(
            ImDrawList* a_dl,
            float       a_screenW,
            float       a_screenH,
            float       a_dt,
            bool        a_mainMenuOpen);
    };
}
