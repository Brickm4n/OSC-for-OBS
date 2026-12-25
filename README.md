# OSC for OBS — native OBS plugin

Control [OBS Studio](https://obsproject.com/) via **OSC** (Open Sound Control) — as a **native plugin that runs inside OBS**, not a separate application.

This is a C++ port of the original [OSC for OBS](https://github.com/jshea2/OSC-for-OBS) Electron app (original app by Joe Shea, kept under [`legacy/`](legacy/)). Instead of bridging OSC → obs-websocket → OBS over a network socket, the plugin:

- runs a UDP **OSC server inside OBS** (default port `3333`)
- talks to **libobs / obs-frontend-api directly** (no obs-websocket needed at all)
- sends **OSC feedback** back out (scene changes, TouchOSC dynamic state, stats)
- provides an **OBS dock** ("OSC for OBS") for settings, a live log, and a small OSC tester

The OSC protocol is the same as the standalone app, so existing QLab / TouchOSC setups keep working. Full command reference: **[docs/osc-commands.md](docs/osc-commands.md)**.

## Requirements

- OBS Studio **33.x** (built and tested against 33.0.3, 64-bit Windows)
- Built with: Visual Studio 2022 Build Tools (MSVC), CMake ≥ 3.28, Qt 6 (any 6.x ≤ your OBS's Qt), and an obs-studio SDK build (see below)

## Building

### 1. OBS SDK (once per machine)

The plugin links against `libobs` and `obs-frontend-api`, which OBS's installer does not ship. Build them from the matching obs-studio tag:

```powershell
# obs-studio source at your OBS version (e.g. 33.0.3)
git clone --depth 1 --branch 33.0.3 https://github.com/obsproject/obs-studio.git C:\src\obs-studio-src

# prebuilt dependencies (FFmpeg, jansson, zlib, uthash, SIMDe, ...) from
# https://github.com/obsproject/obs-deps/releases  -> windows-deps-<date>-x64.zip
Expand-Archive windows-deps-2026-10-23-x64.zip -DestinationPath C:\deps\obs-deps

cmake -S C:\src\obs-studio-src -B C:\src\obs-studio-build -G "Visual Studio 17 2022" -A x64 `
  -DENABLE_FRONTEND=OFF -DENABLE_SCRIPTING=OFF -DENABLE_CORE_MODULES=OFF `
  -DCMAKE_PREFIX_PATH=C:/deps/obs-deps

cmake --build C:\src\obs-studio-build --config RelWithDebInfo --target libobs obs-frontend-api
```

### 2. Qt

Install a Qt 6 MSVC x64 kit (Qt 6.10.3 used here; any Qt ≤ the version your OBS ships works — OBS 33.0.3 ships Qt 6.11.1):

```powershell
pip install aqtinstall
python -m aqt install-qt windows desktop 6.10.3 win64_msvc2022_64 --outputdir C:\Qt --base https://mirrors.ocf.berkeley.edu/qt/
```

### 3. The plugin

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DOBS_BUILD_DIR=C:/src/obs-studio-build `
  -DOBS_DEPS_DIR=C:/deps/obs-deps `
  -DQT_DIR=C:/Qt/6.10.3/msvc2022_64

cmake --build build --config RelWithDebInfo
```

(If your SDK/deps/Qt live at the default paths baked into `CMakeLists.txt`, you can skip the `-D` flags.)

## Installing

The build also produces **`Install-OSC-for-OBS.exe`** — a single-file installer with the plugin DLL embedded as a resource (plus `Uninstall-OSC-for-OBS.exe`; both have the UAC manifest and app icon). Just run the installer, or copy the DLL manually:

```powershell
# GUI route (self-contained: the DLL is embedded in the exe)
.\build\RelWithDebInfo\Install-OSC-for-OBS.exe

# or manually — OBS 30+ scans C:\ProgramData\obs-studio\plugins\<name>\ for
# third-party plugins (same place obs-websocket/DistroAV install to):
New-Item -ItemType Directory -Force -Path "C:\ProgramData\obs-studio\plugins\osc-for-obs" | Out-Null
Copy-Item build\RelWithDebInfo\osc-for-obs.dll "C:\ProgramData\obs-studio\plugins\osc-for-obs\" -Force
```

The CMake build stages the freshly compiled `osc-for-obs.dll` and bakes it into the installer automatically, so the exe is never out of sync with the plugin.

(The older `C:\Program Files\obs-studio\obs-plugins\64bit\` location is still scanned, but only when OBS's working directory is its `bin\64bit` folder — ProgramData is the reliable spot.)

Restart OBS. The log shows `[osc-for-obs] OSC for OBS plugin loaded` and `OSC input listening on 127.0.0.1:3333`; the dock appears under **Docks → OSC for OBS** (right-click the menu bar → Docks if it's hidden).

## Using

1. Open the dock: **Docks → OSC for OBS** (enable it, check the IP/port, *Apply && Save*)
2. Point your OSC application (QLab, TouchOSC, ...) at `127.0.0.1:3333` (or your machine's LAN IP if OBS is on another machine)
3. Send commands like `/scene Wide`, `/go`, `/Webcam_1/Text_1/visible 1` — see [docs/osc-commands.md](docs/osc-commands.md)
4. **OSC output/feedback**: enable *Send OSC on active scene change* and set the output IP/port/prefix/suffix (e.g. QLab receives `/cue/Wide_Shot/start`). Turn on *TouchOSC feedback mode* for dynamic state (item lists, volumes, mute, media, stats).

The dock's OSC tester has **↑/↓ command history** and **Tab autocomplete** — commands plus live scene/source/filter names from your OBS project (e.g. `/Scene/` → that scene's sources, `/Text_1/m` → `/mediaPlay`). Enter accepts a completion; Enter again sends.

Settings persist in `%APPDATA%\obs-studio\plugin_config\osc-for-obs\config.json`.

### Underscores, not spaces

As in the original app: OBS names with spaces must use `_` inside OSC *addresses* (`/scene/Webcam_1`), while *arguments* may contain spaces (`/scene Webcam 1` in QLab). Names containing underscores are ambiguous — same caveat as the original app.

## Differences from the standalone app

| Area | Behavior |
|---|---|
| Connection | None needed — the plugin runs inside OBS (no IP/port/password fields, no connect button) |
| `/go` / `/back` | Follow the app's **README** (go = next scene, back = previous). The Electron app's code had them swapped relative to its own docs |
| `/move` `/movex` `/movey` `/align` `/size` `/spin` `/fitToScreen` `/getSceneItemTransform` | Operate on the plugin-side selection, set with **`/select/[scene]/[source]`** (new command). The app used OBS's UI selection via obs-websocket, which plugins cannot access. `/move x y` now sets absolute canvas-pixel position (the app's `*2000+540/960` fader scaling is gone) |
| `/hotkey` | Not supported — triggering user hotkeys has no public plugin API |
| `/transOverrideType` `/transOverrideDuration` | Not supported — per-scene transition overrides are not public API |
| `/refreshBrowser` | Not supported — browser refresh uses obs-websocket's private API |
| `/takeScreenshot` | Saves to OBS's screenshot folder (Settings → Stream/Output) instead of Documents |
| Stats feedback | `/fps` reports the canvas frame rate (live FPS isn't exposed to plugins); `/averageFrameTime` is not sent (no public API) |
| OSC tester | The dock has a one-line tester (`/scene Wide` → Send) in place of the app's separate window |
| Config | JSON in `plugin_config` + dock UI, instead of `default.txt` save/load |

Everything else — the full OSC command set, TouchOSC feedback messages, bundle handling (`/_samplerate` skipped), text-source polling loops, underscore/space mapping — is ported faithfully.

## Known limitations (no public API)

These OBS features are only reachable through obs-websocket's in-tree access or private hooks, so they cannot be ported to an out-of-tree plugin:

- Triggering user-defined hotkeys (`/hotkey`)
- Per-scene transition overrides (`/transOverrideType`, `/transOverrideDuration`)
- Browser source cache refresh (`/refreshBrowser`)
- Live render statistics (average frame time, live FPS)

## Project layout

```
CMakeLists.txt        plugin build
src/
  plugin.cpp/.hpp     OBS module entry points, lifecycle
  osc.cpp/.hpp        OSC 1.0 parser/encoder (messages + bundles)
  osc-server.*        UDP input listener thread
  osc-client.*        UDP output sender (feedback)
  commands.*          OSC -> OBS command router (the ported handler chain)
  obs-control.*       libobs / frontend-api helpers
  feedback.*          OBS -> OSC feedback (events + 500ms state poller)
  settings.*          JSON config persistence
  dock.*              Qt dock UI (settings, log, tester)
  log.*               thread-safe log bus
  processor.*         marshals OSC messages onto the UI thread
  keysend.*           Win32 SendInput key simulation (/keypress)
legacy/               the original Electron app (reference)
docs/                 command reference
```

## Credits & license

- **This plugin** (`src/`, installers): **GPL-2.0-only** — see [LICENSE](LICENSE). It links against OBS Studio's `libobs` / `obs-frontend-api`, which are GPL-2.0, so a distributed plugin must carry the same license. This is an independent C++ reimplementation of the original app's OSC command protocol (a functional interface), not a copy of its source code.
- **Original *OSC for OBS* application**: © 2020 Joe Shea, **MIT** — declared in its `package.json` and preserved here with the full license text under [legacy/](legacy/) ([legacy/LICENSE](legacy/LICENSE)); the original README lives in [docs/osc-commands-original.md](docs/osc-commands-original.md).
- **OBS Studio**: GPL-2.0, © OBS Project contributors. "OBS" and "OBS Studio" are trademarks of the OBS Project; this project references OBS descriptively (a plugin *for* OBS) and continues the original app's name. Not affiliated with or endorsed by the OBS Project.
- Inspired by [ObSC](https://github.com/CarloCattano/ObSC)

*This section is a summary, not legal advice.*