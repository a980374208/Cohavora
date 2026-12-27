# Cohavora Web Theme Designer

Independent offline WebGL 1/2 shader studio, Bake-on-Export `.cohatheme` packager, and optional Emscripten WASM bridge for Cohavora dynamic themes.

## Directory Layout

- `index.html`, `src/styles.css`, `src/i18n.js`, `src/i18n_packs.js`, `src/app.js` — Standalone 3-column studio UI (8 active built-in modes with mode `2` retired/reserved and auto-falling back to Nebula, up to 8 composable layers, Light/Dark/Teal surface tones, 5 Cohavora UI mockup overlays including excluded central video stage in Meeting Perimeter, interactive SVG Bezier path handles, GPU budget meter, and built-in 17-language localization).
- `src/generated_shaders.js` — **Auto-generated** GLSL ES2/WebGL shaders and C++ enum/schema constants extracted from `src/visual_effects/`.
- `src/client_theme.js` — Offline snapshot of the client design tokens, custom quad and particle shaders, motion parameters and render budgets.
- `scripts/sync_shaders.py` — Synchronizer and validator for both snapshots.
- `src/webgl_engine.js` — WebGL 1/2 renderer running all 8 active C++ modes (`Simple=0`, `Nebula=1`, `Tide=3`, `Aurora=4`, `Orbit=5`, `Bokeh=6`, `Contours=7`, `Custom=8`; `Moonlight=2` retired/reserved and safely falls back to `Nebula`) plus composable layers (`gradient`, `image`, `nebula`, `tide`, `aurora`, `orbit`, `bokeh`, `contours`, `particles`, `ribbon`, `path`), 4 shapes (`dot`, `star`, `snowflake`, `streak`), 5 motions (`float`, `meteor`, `snow`, `galaxy`, `alongPath`), 96-curve / 6000-particle mesh parity, and 24-slot `uTrail[24]` cursor reactions.
- `src/zip_bake.js` — Dual-mode (Browser + Node.js) Bake-on-Export processor (desktop `<=2560x1440`, mobile `<=1080x1920`, poster `<=320x180`, 3-pass separable blur, RGBA luminance & scrim stats, PKZIP CRC-32 builder/parser, and synchronous pure-JS RFC 1950/1951 zlib `cohatheme1:` share code codec).
- `CMakeLists.txt` & `wasm_bridge.cpp` — Optional Emscripten WASM build compiling `src/visual_effects/effect.cpp`, `src/visual_effects/theme_package.cpp`, and `wasm_bridge.cpp`.

---

## 1. Quick Start (Standalone, No WASM Required)

Because `webgl_engine.js`, `generated_shaders.js`, and `zip_bake.js` are zero-CDN UMD scripts, the studio runs standalone offline:

```powershell
# Serve locally from web/theme_designer/
python -m http.server 8090 --directory web/theme_designer
```

Then open `http://localhost:8090/` in Chrome/Edge/Firefox.

### Layer editing

- Zoom from 25% to 400% with the canvas toolbar or wheel. Over a scrollable mockup use Alt+wheel. Click the percentage to reset the view. Drag with Pan enabled, the middle mouse button, or Space held while the canvas has focus. Zoom scales the preview without increasing the WebGL buffer size.
- Click a layer name for a single selection. Ctrl/Cmd+click or click a thumbnail to toggle membership. Shift+click selects a range. The inspector edits the active row. Drag a selected grip to move the selection together. A locked layer cannot be moved or crossed.
- Group assigns the selection a numbered group without changing the stacking order. Click its chip to select all members. Ungroup removes selected members. Use Hide/Show for a persistent batch change or Solo for a temporary preview, including hidden members. Selection and groups are draft-only metadata.
- Set before captures the current background. Edit the layers, enable Compare and drag the divider or use its left/right arrow keys. Both sides use the same animation clock and UI overlay. Importing a theme, restoring a draft or changing the wallpaper establishes a new baseline. Comparison, zoom, pan and Solo never change the exported theme.
- Drag a layer by its dotted grip to reorder it. The list runs from the bottom of the composition to the top. Locked rows cannot be crossed. The arrow buttons remain available for keyboard users. Thumbnails are isolated stills, including for hidden layers.
- Collapse individual inspector sections using their headings. In full-screen editing, use the toolbar to switch mockups and reopen the layer list or inspector. Exit restores the previous panel layout. Browsers without fullscreen permission retain the in-page focus layout.

### Local draft

The studio automatically restores one draft per browser profile and origin. IndexedDB holds the theme, the original wallpaper blob, preview settings and inspector section state. This includes personal images on shared computers. Clear the local draft from the left panel before leaving a shared computer. Clearing keeps the current canvas open and subsequent changes create a new draft.

Wait for the saved indicator before closing the tab. Private browsing, storage quotas, clearing site data and switching origins can prevent recovery. Concurrent tabs use the same draft, so the last save wins. Export a theme package for a portable backup.

### History and shortcuts

- Undo up to 50 layer edits with Ctrl/Cmd+Z. Redo with Ctrl/Cmd+Shift+Z or Ctrl+Y. A continuous slider or path drag counts as one edit. Text inputs keep their native undo behavior.
- Layer history excludes metadata, global controls and wallpaper assets. Applying a preset, resetting or importing a theme, replacing or clearing the wallpaper, and changing bake blur on an editable image layer start a new history.
- Locking protects layer properties, visibility, deletion and direct swaps. Duplicating a locked layer creates an editable copy.
- Select a Path or Along-Path particle layer in Custom mode on the bare canvas to drag its four control points. The inspector also accepts numeric coordinates.

---

## 2. Client theme synchronization

Desktop UI and designer WASM builds run the incremental `cohavora_web_theme_sync` target with host Python 3.10+. The target refreshes the offline files in this checkout when inputs listed in `scripts/client_inputs.txt` change. If Python is unavailable, CMake warns and the previous snapshots stay in use. Set `COHAVORA_SYNC_WEB_THEME=OFF` for read-only builds.

From the repository root, run one of these commands for development or verification.

```powershell
python -B web/theme_designer/scripts/sync_shaders.py --watch
python -B web/theme_designer/scripts/sync_shaders.py
python -B web/theme_designer/scripts/sync_shaders.py --check
```

Watch mode polls client sources until Ctrl+C. Reload the open designer after a refresh. The check command never writes snapshots and returns a nonzero status for stale data.

Edit client declarations in AppTheme, design_tokens, settings_dialog and visual_effects. The exporter builds `src/client_theme.js` and `src/generated_shaders.js` before replacing changed files. Existing control variants, color roles, glass settings, mode and layer lists, GLSL, scene profiles and draw budgets use these snapshots. New standard shader modes use the C++ enum name until translations are provided. New rendering passes, widget structures, shader interfaces and unsupported C++ expressions need adapter changes. Verify these against the desktop client.

---

## 3. Building the Emscripten WASM Module (`cohavora_effects.wasm`)

When [emsdk](https://emscripten.org/) is activated in your shell:

```bash
# Option A: Using local nlohmann/json.hpp from Cohavora deps/vcpkg_installed
emcmake cmake -S web/theme_designer -B web/theme_designer/build \
  -DCMAKE_BUILD_TYPE=Release \
  -DNLOHMANN_JSON_INCLUDE_DIR=deps/vcpkg_installed/x64-windows-static/include

# Option B: Allowing CMake FetchContent to fetch nlohmann/json.hpp when offline deps aren't present
emcmake cmake -S web/theme_designer -B web/theme_designer/build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCOHAVORA_WASM_ALLOW_FETCH_JSON=ON

# Compile using all host cores
cmake --build web/theme_designer/build --parallel
```

Notes:
- Emscripten automatically supplies zlib via `-s USE_ZLIB=1` (`COHAVORA_FX_HAS_ZLIB=1`).
- `COHAVORA_WASM_STAGE_TO_WEB=ON` (default) copies `cohavora_effects.js` and `cohavora_effects.wasm` next to `index.html`. Once staged and served over HTTP, `app.js` detects `./cohavora_effects.js`, upgrades the badge to `WebGL · WASM C++`, and cross-validates exported `.cohatheme` ZIPs and `cohatheme1:` share codes through C++ `cohavora_fx_validate_zip` and `cohavora_fx_validate_share_code`.
- When `cohavora_effects.wasm` is not compiled locally, `webgl_engine.js` and `zip_bake.js` run completely standalone with zero errors.

### Exported WASM C ABI Functions

- Validation & Share Code: `cohavora_fx_validate_zip`, `cohavora_fx_validate_share_code`, `cohavora_fx_validate_json`, `cohavora_fx_encode_share_code_from_json`, `cohavora_fx_decode_share_code_info`
- Luminance & Profiles: `cohavora_fx_compute_luminance_rgba`, `cohavora_fx_scene_profile`, `cohavora_fx_frame_fps`
- Motion & Trail Bridge: `cohavora_fx_motion_create`, `cohavora_fx_motion_destroy`, `cohavora_fx_motion_configure`, `cohavora_fx_motion_point`, `cohavora_fx_motion_advance`, `cohavora_fx_motion_read_state`
- WebGL2/GLES2 Canvas Bridge: `cohavora_fx_canvas_attach`, `cohavora_fx_canvas_set_json`, `cohavora_fx_canvas_render`, `cohavora_fx_canvas_detach`

---

## 4. Package Format & GPU Budget Limits

Must match `src/visual_effects/theme_package.h` / `theme_package.cpp`:
- **ZIP structure**: `manifest.json`, `theme.json`, and baked WebP assets `assets/bg_desktop.webp` (`<=2560x1440`), `assets/bg_mobile.webp` (`<=1080x1920`), `assets/poster.webp` (`<=320x180`). Zero inline Base64 / `data:` URLs.
- **Share code**: `cohatheme1:` + unpadded base64url(zlib-compressed procedural `theme.json` without `luminance`), `<= 16384` chars.
- **Budgets**: max `8` layers, max `4000` desktop particles (summed across layers), max `600` mobile particles, max `8,000,000` decoded pixels, max `20 MB` archive / `64 MB` unpacked.

---

## 5. Multi-Language Support (i18n)

- Modules: `src/i18n.js` (`window.CohavoraThemeDesignerI18n` / CommonJS `module.exports`) and `src/i18n_packs.js` (15 additional locale packs loaded via classic `<script defer>` for offline `file://` compatibility and `require()` in Node).
- Supported locales (17): `en` (English, default fallback), `zh-CN` (简体中文), `zh-TW` (繁體中文), `ja` (日本語), `de` (Deutsch), `es` (Español), `fr` (Français), `it` (Italiano), `ko` (한국어), `pt-BR` (Português (Brasil)), `ru` (Русский), `tr` (Türkçe), `pl` (Polski), `cs` (Čeština), `ar` (العربية, LTR chrome layout + BiDi text), `vi` (Tiếng Việt), and `id` (Bahasa Indonesia).
- Language selector: `#lang-select` in the top-right header offers `auto` (system language) plus all 17 native endonyms, persisted in `localStorage` under `cohavora_theme_designer_lang`.
- Auto-detection: reads `navigator.languages` (falling back to `navigator.language`); Traditional Chinese (`zh-TW`/`zh-HK`/`zh-MO`/`zh-Hant`) resolves to `zh-TW` before generic `zh` → `zh-CN`, `pt*` resolves to `pt-BR`, `id`/`in` resolves to `id`, and any unmatched locale falls back to `en`.
