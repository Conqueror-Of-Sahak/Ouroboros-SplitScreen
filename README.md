<p align="center">
  <img src="assets/ouroboros-logo.png" alt="Ouroboros Split-Screen Logo" width="360">
</p>

<h1 align="center">Ouroboros Split-Screen Plugin</h1>

<p align="center">
  <strong>Native Split-Screen Engine for Skyrim SE/AE (2-4 Players)</strong><br>
  Multi-Camera DX11 Rendering, Per-Player HUD, Slim Menus, and Simultaneous Character Creator<br>
  <em>Built on SKSE64. Requires Joessarian's WIP mod <a href="https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op">ALYSLC (Adventurers Like You: Skyrim Local Co-op)</a>.</em>
</p>

---

## Overview

**Ouroboros Split-Screen** (`Ouroboros.dll`) is a native **SKSE64 / DirectX 11 split-screen engine** for Skyrim Special Edition and Anniversary Edition built with CommonLibSSE-NG (currently developed and tested on AE `1.6.1170`, with SE `1.5.97` / AE `1.6.x` / `1.7.x` support targeted through CommonLibSSE-NG).

It currently provides **2-player vertical split-screen** with a **4-slot controller lobby**, with expansion toward 3-4 player split-screen planned as co-op integration matures. Ouroboros bundles **zero** ALYSLC binaries or scripts: it communicates at runtime through ALYSLC's SKSE plugin API (`src/api/ALYSLC_API.h`), so users install ALYSLC directly from Joessarian's page and load Ouroboros alongside it.

## Implemented Features

- **DX11 Split-Screen Compositor (`SplitCompositorDX11.cpp`, `SplitCamMain.cpp`):** Renders independent left and right player viewports with configurable Alternate-Frame mode (default: one `RenderWorld` per Present for Community Shaders 2.0 Deferred/HDR compatibility and lower GPU load) or Double-Pass mode (`F7` toggles live). Supports live split-screen toggle (`F8` or `L3+R3`), side swap (`bSwapSides`), per-player camera orbit, zoom, shoulder offset, and center seam line.
- **Per-Player Controls (`SplitCamMain.cpp`):** Drives P1 with native camera-relative vanilla player controls while split-screen is active, while P2-P4 use ALYSLC's controller movement relative to their own viewport heading.
- **Per-Half Co-op HUD (`SplitSlimUI.cpp`):** Top compass with partner bearing and distance markers, dynamically scaling Health/Magicka/Stamina bars positioned below the compass, Quick-Flask and potion cycling (compatible with `TrueFlasks NG` and standard potions), level-up and perk point alerts, downed-partner bleedout and revive banners, and equipped gear pills.
- **Per-Half Unpaused Slim Menus (`SplitSlimUI.cpp`):**
  - **Inventory & Container / Gift Grid:** Controller grid inventory, right/left/two-hand equipping, item gifting between co-op players, and live container Quick-Loot.
  - **Magic & Spells:** School-filtered spell, shout, and power equipping.
  - **Horizontal Constellation Skills & Perks:** Vanilla-style constellation perk trees with per-player perk unlocking and attribute level-ups.
  - **Co-op Hub, Travel Votes & Dialogue:** Load-door and world-map agreement prompts plus P2 dialogue and `Simple Outfit System` container support.
- **Simultaneous Per-Half Character Creator (`OuroborosCharCreator.cpp`):**
  - 11 scrollable vanilla/RaceMenu-ordered tabs (`RACE`, `BODY`, `HEAD`, `FACE`, `EYES`, `BROW`, `MOUTH`, `NOSE`, `HAIR`, `MAKEUP`, `FACE PAINT`), with no 3BA/CBBE body sliders.
  - Separate **Select Preset** modal for RaceMenu `.jslot` presets (`[A]` applies only the chosen preset, with race/body metadata badges, matching filter, and worn-armor preservation across race/sex/preset changes).
  - Live face tint layer editing (`TESNPC::tintLayers` and `PlayerCharacter::GetTintList()`) and independent Right Stick 3D preview camera orbit.
- **Controller Lobby & Follower Support (`OuroborosLobby.cpp`, `OuroborosFollowers.cpp`):** Dynamic 4-port lobby that only shows connected controllers, side swap before starting, and native 3-follower support for P1 (auto-yields if NFF, AFT, EFF, UMF, or SFE is installed; co-op players P2-P4 do not count toward the follower limit).
- **Optional Load-Order Patches (`data/`):** Includes `Ouroboros.ini`, `0z_Ouroboros_ExcludeCoopFromSkyValor.ini` (prevents SkyValor follower stat bloat on ALYSLC co-op actors while keeping vanilla/load-order race attributes intact alongside runtime normalization), and `Ouroboros_party_blacklist.ini` (optional Skyrim Party Sheet blacklist).

## ALYSLC Integration & Planned API Hooks

For Joessarian and contributors reviewing how Ouroboros hooks into ALYSLC:

- **Current runtime calls:** `SplitCamMain.cpp`, `SplitSlimUI.cpp`, `OuroborosLobby.cpp`, `OuroborosCharCreator.cpp`, and `OuroborosFollowers.cpp` query `ALYSLC_API::IVALYSLC1` / `IVALYSLC3` (`src/api/ALYSLC_API.h`) for session state, player handles, menu control, and movement state.
- **Planned API integration points (waiting on upcoming ALYSLC API additions):**
  1. **Split-screen camera & P1 movement defer (`SplitCamMain.cpp`):** Hook into ALYSLC's upcoming split-screen toggle and getter so ALYSLC disables its shared camera logic and P1 AI movement while split-screen is active.
  2. **Per-player perk & perk-point bookkeeping (`SplitSlimUI.cpp`):** Ouroboros currently keeps a temporary SKSE co-save fallback (`SSCM`) for P2 perk unlocks and attribute gains; once ALYSLC exposes getters for available perk points and unlocked perks plus a perk-unlock sync call, ALYSLC will serve as the single source of truth for save serialization.
  3. **Direct co-op session initialization (`OuroborosLobby.cpp`):** Ready to wire the native controller lobby directly into ALYSLC's upcoming C++ `CanStartCoopSession()` / `RequestStartCoopSession(...)` functions.

## Requirements

1. **The Elder Scrolls V: Skyrim Special Edition / Anniversary Edition** (tested on AE `1.6.1170`)
2. **SKSE64**
3. **Address Library for SKSE Plugins**
4. **Joessarian's WIP mod [Adventurers Like You: Skyrim Local Co-op (ALYSLC)](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op)** *(hard requirement)*
5. *(Optional)* **RaceMenu (SKEE)** for `.jslot` character preset import support

## Building from Source

Dependencies are managed via `vcpkg.json` (`spdlog`, `fmt`, `rapidcsv`, `directxtk`, `imgui`) and `FetchContent` (`CommonLibSSE-NG`):

```powershell
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
cmake --build build --config Release -j
.\build\Release\OuroborosSplitCamTests.exe
```

This builds `Ouroboros.dll`, `Ouroboros.pdb`, and the unit test binary `OuroborosSplitCamTests.exe`.

## Credits & Inspirations

- **[Joessarian](https://github.com/Joessarian):** Creator of [Adventurers Like You: Skyrim Local Co-op (ALYSLC)](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op) and the ALYSLC SKSE plugin API that powers co-op player management and integration.
- **Junji Ito:** Artistic inspiration from *Uzumaki* for the spiral-dragon **Ouroboros** split-screen project logo.
- **CharmedBaryon, [alandtse](https://github.com/alandtse/CommonLibSSE-NG), [Ryan-rsm-McKenzie](https://github.com/Ryan-rsm-McKenzie), and contributors:** CommonLibSSE-NG.
- **Omar Cornut ([ocornut](https://github.com/ocornut/imgui)):** Dear ImGui.
- **Expired:** RaceMenu / SKEE interface support.

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)**. See [LICENSE](LICENSE) for full terms, matching ALYSLC and CommonLibSSE-NG (subject to CommonLibSSE-NG's Skyrim SE/AE modding exception notice where applicable).

Author: **Conqueror Of Sahak** ([GitHub](https://github.com/Conqueror-Of-Sahak/Ouroboros-SplitScreen))
