# OSC Command Reference — OSC for OBS (plugin)

Same protocol as the original standalone app. A space in the syntax below separates the OSC **address** from its **arguments**:

| address | argument 1 | argument 2 |
|---------|------------|------------|
| `/scene` | `Wide` | |

**Names with spaces:** use `_` inside OSC *addresses* (`/scene/Webcam_1`), but plain spaces are fine in *arguments* (QLab: `/scene "Webcam 1"`). Names that themselves contain underscores are ambiguous — same caveat as the original app.

**OSC bundles** are supported; elements containing `/_samplerate` (TouchOSC) are skipped.

---

## Scenes

### `/scene [name]` — argument
Activate scene by name. Spaces allowed in the argument.
`/scene Wide` · `/scene Webcam 1` (QLab quoting)

### `/scene [index]` — numeric argument
Activate scene by 1-based index (floats floor: `/scene 1.9` = `/scene 1`). Indexes are logged in the dock/log at startup.

### `/scene/[scene_name]` — name in address
Activate scene by name in the address. Spaces as `_`: `/scene/Webcam_1`.

### `/scene/[scene_name]` + value `1` (TouchOSC)
Same as above; triggered by a TouchOSC button sending `1`.

### `/go` — next scene
Activates the next scene, wrapping to the first at the end.
*(The Electron app's code had `/go` and `/back` swapped relative to its own README; the plugin implements the documented behavior.)*

### `/back` — previous scene
Activates the previous scene, wrapping to the last at the start.

### `/previewScene [name]` — argument / `/previewScene/[name]` — in address
Set the **preview** scene (studio mode).

### `/studioTransition [type] [duration]`
Trigger the preview→program transition. Optional transition name (spaces as `_`) and duration in ms; without them the current transition is used.

---

## Transitions

### `/[type]/transition [duration]`
Set the current scene transition. `[type]` must match the OBS transition name (`Cut`, `Fade`, `Stinger`, `Fade_to_Color`, `Luma_Wipe`, `Slide`, `Swipe`, custom/plugin names incl. Move). Duration in ms; omit it to keep the current duration (it is logged).
`/Cut/transition` · `/Fade/transition 5000`

> **Not supported in the plugin:** `/transOverrideType/[type]` and `/transOverrideDuration [ms]` (per-scene transition overrides are not exposed to out-of-tree plugins).

---

## Source visibility & filters

### `/[scene]/[source]/visible [0|1|off|on|true|false]`
Show/hide a scene item.
`/Webcam_1/Audio_Input_Capture/visible 0`

### `/[source]/[filter]/filterVisibility [0|1|off|on|true|false]`
Enable/disable a filter on a source.
`/Video_Input/Color_Correction/filterVisibility 0`

### `/[index]/activeSceneItemVisibility [0|1]`
Set visibility of an item in the **current program scene** by index (0 = topmost item in the OBS scene list).

### `/[scene]/[index]/itemVisibility [0|1]`
Same, for a specific scene: `/Wide/2/itemVisibility 1`

---

## Text sources (FreeType 2 / GDI+)

### `/[source]/setText [text] [size] [font]`
Set text content (size/font args are accepted but ignored, as in the app — content only).
`/text_1/setText "Hello World."`

### `/[source]/getTextFreetype [1]` / `/[source]/getTextGDI [1]`
Poll the source's text every 500 ms and send `/[source]text [string]` back to your OSC client. Send `0` to stop the loop.

---

## Color / opacity (via the Color Correction filter)

### `/[source]/[filter]/opacity [0..1]`
### `/[source]/[filter]/gamma [-3..3]`
### `/[source]/[filter]/contrast [-2..2]`
### `/[source]/[filter]/brightness [-1..1]`
### `/[source]/[filter]/saturation [-1..5]`
### `/[source]/[filter]/hueShift [-180..180]`
Example: `/Text_1/Color_Correction/opacity 0.5`

---

## Transforms

### `/[scene]/[source]/position [x] [y]`
Move a source; `x`/`y` are offsets from the canvas center (source alignment should be center).

### `/[scene]/[source]/scale [float]`
`1` = original size, `0` = invisible, negative = mirrored.

### `/[scene]/[source]/rotate [degrees]`
Clockwise rotation; `360` = full turn.

### `/[scene]/[source]/alignment [int]`
```
 5 4 6
 1 0 2
 9 8 10
```
`0` = center.

### Selected-item commands (plugin selection)

The standalone app drove these from the OBS UI selection via obs-websocket. Plugins cannot see the UI selection, so the plugin keeps its own selection, set with:

### `/select/[scene]/[source]`
Marks a scene item as the plugin's "selected" item for the commands below.

### `/move [x] [y]` · `/movex [x]` · `/movey [y]`
Set the selected item's position (absolute canvas pixels).
*(The app's `/move` used TouchOSC-specific `value*2000+540/960` scaling; the plugin uses direct pixel coordinates.)*

### `/size [float]` — scale of the selected item
### `/spin [degrees]` — rotation of the selected item
### `/align [int]` — alignment of the selected item (see table above)
### `/fitToScreen` — alignment 5 + position 0,0 on the selected item (same values the app used)
### `/getSceneItemTransform` — logs the selected item's transform (position/scale/rotation/alignment/bounds) as JSON

---

## Audio

### `/[source]/mute` · `/[source]/unmute` · `/[source]/audioToggle [0|1]`
### `/[source]/volume [0..1]`
### `/[source]/monitorOff` · `/[source]/monitorOnly` · `/[source]/monitorAndOutput`

---

## Media sources

### `/[source]/mediaPlay` · `/[source]/mediaPause` · `/[source]/mediaRestart` · `/[source]/mediaStop`
### `/[source]/mediaCursor [ms]`
Set the playback cursor position in milliseconds.

---

## Browser sources

> **Not supported in the plugin:** `/[browser]/refreshBrowser` (uses obs-websocket's private API).

---

## Projectors

### `/[type]/openProjector [display] [name]`
`[type]`: `StudioProgram`, `Preview`, `Multiview`, `Scene`, `Source`.
`[display]`: monitor index (`0` = main, `1` = secondary; `-1`/omitted = windowed).
`[name]` only for `Scene`/`Source`.
`/StudioProgram/openProjector 1` · `/Preview/openProjector` · `/Scene/openProjector 0 "Scene 1"` · `/Multiview/openProjector -1`

---

## Studio mode

### `/setStudioMode [0|1]` · `/enableStudioMode` · `/disableStudioMode` · `/toggleStudioMode`

---

## Streaming / recording / virtual camera

### `/setRecording [0|1]` · `/startRecording` · `/stopRecording` · `/pauseRecording` · `/resumeRecording` · `/toggleRecording`
### `/setStreaming [0|1]` · `/startStreaming` · `/stopStreaming` · `/toggleStreaming`
### `/setVirtualCam [0|1]` · `/startVirtualCam` · `/stopVirtualCam` · `/toggleVirtualCam`

---

## Settings

### `/setSceneCollection [name]`
### `/setProfile [name]`

---

## Outputs (NDI etc.)

### `/listOutputs` — logs all output names
### `/startOutput [name]` · `/stopOutput [name]`
`/startOutput "NDI Main Output"`

---

## Misc

### `/rename [current] [new]` — rename a scene or source (spaces as `_` in arguments too, or quote them)
`/rename "Audio" "NewAudio"` — hmm: arguments with spaces work when quoted; `_` is also converted to space.

### `/sendCC [text]` — send embedded CEA-608 captions (requires an active stream)
### `/takeScreenshot` — saves a PNG of the current program scene to OBS's screenshot folder (Settings → Output)
### `/openExternal [url or file]` — open in the default app/browser
`/openExternal "https://google.com"` · `/openExternal "file://c:/windows/system32/calc.exe"`
### `/keypress [keys]` — simulate keypresses on the foreground window (Win32 SendInput; no Java needed anymore)
`/keypress "space"` · `/keypress "h,i"` · `/keypress "control,s"`
### `/getSourceSettings [name]` — logs the source's settings as JSON
### `/logAllSceneItems` — logs every scene item of every scene
### `/addSceneItem [name] [kind]` — create a new source of the given kind in the current scene (e.g. `/addSceneItem "My Text" text_ft2_source_v2`)
### `/duplicateCurrentScene` — duplicate the current scene with all items (`"<name> 2"`)

> **Not supported in the plugin:** `/[modifier]/[key]/hotkey` — triggering user-defined OBS hotkeys is not exposed to out-of-tree plugins.

---

# OBS → your application (feedback)

Enable in the dock: **Send OSC on active scene change** (+ output IP/port/prefix/suffix).

- **Scene change (normal mode):** sends `[prefix][Scene_Name_With_Underscores][suffix]` with value `1`.
  Default: `/cue/Wide_Shot/start` → 1
- **TouchOSC feedback mode** (`TouchOSC feedback mode` checkbox) sends the dynamic state used by the app's TouchOSC layout:
  - `/item/[i]/name`, `/item/[i]/visibility` — scene item list of the current scene (0 = topmost)
  - `/activeSceneCompleted [scene]` — after a transition finishes
  - `/transitionType [type]`, `/transitionDuration [ms]`
  - `/[source]/volume [float]`, `/[source]/audioToggle [0|1]`
  - `/[source]/mediaPlay|mediaPause|mediaStop [0|1]`
  - `/[scene]/[source]/visible [0|1]`
  - `/streaming [0|1]`, `/recording [0|1]`
  - Stats (while streaming/recording): `/fps "[n] fps"`, `/streamTime "HH:MM:SS"`, `/cpuUsage "[n]% cpu"`, `/freeDiskSpace "[n] free disk space"`, `/memoryUsage "[n] memory usage"`, `/kbpsEncoder "[n] kbps"`
    *(the app's `/averageFrameTime` is not sent — no public API; `/fps` reports the canvas frame rate)*

---

*Original command set and documentation: Joe Shea's OSC for OBS (see `docs/osc-commands-original.md` for the unmodified app README).*