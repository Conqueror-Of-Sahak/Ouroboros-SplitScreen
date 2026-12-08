<p align="center">
  <img src="assets/ouroboros-logo.png" alt="Ouroboros Split-Screen Logo" width="360">
</p>

<h1 align="center">Ouroboros Split-Screen Plugin</h1>

<p align="center">
  <strong>True Native Split-Screen Engine for Skyrim SE/AE (2&ndash;4 Players) &mdash; Multi-Camera DX11 Rendering, Per-Player HUD, Slim Menus &amp; Simultaneous Character Creator</strong><br>
  <em>Built on SKSE64 &mdash; Requires Joessarian's WIP mod <a href="https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op">ALYSLC (Adventurers Like You: Skyrim Local Co-op)</a></em>
</p>

---

## Overview

**Ouroboros Split-Screen** (`Oroborous.dll`) is a native **SKSE64 / DirectX 11 split-screen engine** for Skyrim Special Edition &amp; Anniversary Edition (`1.5.97` &amp; `1.6.1170` via CommonLibSSE-NG) that brings **true multi-camera split-screen** (2-player vertical split-screen live now, expanding to 4-player split-screen), independent per-player HUD &amp; menus, and simultaneous character creation to [ALYSLC](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op).

Ouroboros bundles **zero** ALYSLC binaries or scripts &mdash; it communicates purely at runtime through ALYSLC's SKSE plugin API (`ALYSLC_API.h`). Users download and install ALYSLC directly from its own page and load Ouroboros alongside it.

## Key Features

- **Multi-Camera DX11 Split-Screen Compositor:** Renders independent per-player viewports simultaneously (2-player vertical split-screen live, expanding to up to 4 players) with smooth split camera orbit, zoom, shoulder offset, crosshair handling, and side-swap support.
- **Native P1 Controls + ALYSLC P2–P4 Parity:** Keeps P1 on responsive native camera-relative player controls in split-screen mode while P2–P4 continue using ALYSLC's controller handling relative to their own viewport heading.
- **Per-Half Co-op HUD:** Clean per-screen top compass, dynamically scaling Health / Magicka / Stamina bars, Quick-Flask / potion cycling (`TrueFlasks NG` compatible), level-up / perk point banners, downed-partner bleedout &amp; revive prompts, and partner ping distance markers.
- **Per-Half Unpaused Slim Menus:**
  - **Inventory &amp; Container / Gift Grid:** Fast controller grid inventory, equip right/left/two-hand, item gifting between co-op players, and live container Quick-Loot.
  - **Magic &amp; Spells:** School-filtered spell &amp; power equipping.
  - **Horizontal Constellation Skills &amp; Perks:** Vanilla-style perk trees with independent per-player perk unlocking and attribute level-ups.
  - **Co-op Hub, Travel Votes &amp; Dialogue:** Load-door &amp; world-map co-op agreement votes plus P2 interaction &amp; follower support (including native 3-follower slots).
- **Simultaneous Per-Half Character Creator:**
  - 11 scrollable vanilla / RaceMenu-ordered tabs (`RACE`, `BODY`, `HEAD`, `FACE`, `EYES`, `BROW`, `MOUTH`, `NOSE`, `HAIR`, `MAKEUP`, `FACE PAINT`).
  - Separate **Select Preset** modal for RaceMenu `.jslot` presets (`[A]` applies only the selected preset, no accidental cycling or stripping naked).
  - Real tint layer support (lipstick, blush, eyeliner, eye shadow, war paint, dirt) and independent per-player 3D preview camera orbit.
- **Optional Load-Order Patches Included (`data/`):**
  - **SkyValor Exclusion INI** (`0z_Oroborous_ExcludeCoopFromSkyValor.ini`) to prevent follower stat bloat on ALYSLC co-op actors while keeping vanilla/load-order race attributes intact (paired with runtime normalization).
  - **Skyrim Party Sheet Blacklist INI** (`Oroborous_party_blacklist.ini`) to keep co-op players off party-sheet widgets when using Ouroboros's HUD.

## Requirements

1. **The Elder Scrolls V: Skyrim Special Edition / Anniversary Edition**
2. **SKSE64**
3. **Address Library for SKSE Plugins**
4. **Joessarian's WIP mod [Adventurers Like You: Skyrim Local Co-op (ALYSLC)](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op)** *(hard requirement)*
5. *(Optional)* **RaceMenu (SKEE)** for `.jslot` character preset import support

## Building from Source

Dependencies are managed via `vcpkg.json` (`spdlog`, `fmt`, `rapidcsv`, `directxtk`, `imgui`) and `FetchContent` (`CommonLibSSE-NG`):

```powershell
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
cmake --build build --config Release -j
ctest --test-dir build --output-on-failure
```

This produces `Oroborous.dll`, `Oroborous.pdb`, and `SacredSplitCamTests.exe`.

## Credits &amp; Inspirations

- **[Joessarian](https://github.com/Joessarian)** &mdash; Creator of [Adventurers Like You: Skyrim Local Co-op (ALYSLC)](https://github.com/Joessarian/Adventurers-Like-You-Skyrim-Local-Co-op) and the ALYSLC SKSE API that makes Ouroboros Split-Screen possible.
- **Junji Ito** &mdash; Artistic inspiration from *Uzumaki* for the spiral-dragon **Ouroboros** split-screen project logo.
- **CharmedBaryon, [alandtse](https://github.com/alandtse/CommonLibSSE-NG), [Ryan-rsm-McKenzie](https://github.com/Ryan-rsm-McKenzie), and contributors** &mdash; CommonLibSSE-NG.
- **Omar Cornut ([ocornut](https://github.com/ocornut/imgui))** &mdash; Dear ImGui.
- **Expired** &mdash; RaceMenu / SKEE interface support.

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** &mdash; see [LICENSE](LICENSE) for full terms, matching ALYSLC and CommonLibSSE-NG (subject to CommonLibSSE-NG's Skyrim SE/AE modding exception notice where applicable).

Author: **Conqueror Of Sahak** ([GitHub](https://github.com/Conqueror-Of-Sahak/Ouroboros-SplitScreen))
