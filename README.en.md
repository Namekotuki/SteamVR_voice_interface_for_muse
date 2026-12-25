# SteamVR Voice Interface for Muse (beta b6)

[日本語版 README](README.md) | English

An overlay app for talking with your Muse by voice from inside SteamVR.
It operates the voice conversation in Muse on the web from a
wrist-following panel and controller buttons (push-to-talk and more).
Official repository:
https://github.com/Namekotuki/SteamVR_voice_interface_for_muse

> **This project is entirely built by Muse, Meta's personal AI
> agent.** Muse wrote all of the code, from design and implementation
> to testing, documentation, and release work (the human owner gives
> direction and tests on real hardware).
>
> *Entirely built by Muse, Meta's personal AI agent.
> Talk to your Muse from inside SteamVR.*

> **Disclaimer**: This app is a beta and its operation is not
> guaranteed. Use it at your own risk if problems occur. The
> developer and distributor accept no responsibility for any damage
> arising from the use of this app. Please understand this before
> using it.

## Latest release b6 overview (beta)

This release fixes the missing laser from the right hand to a chat log
following the left hand, and tidies up the settings screen. Unneeded
displays such as diagnostics and hints were removed, the language
setting was moved to the very top, and the button-binding explanation
now switches automatically to match the connected controller. When an
update is available, "Update available" is shown to the left of the
version display at the bottom right of the settings screen.

> **If you are updating from a49 or earlier, please download a b1 or
> later zip once and replace the app manually.** Apps at a49 and
> earlier cannot interpret b-numbered versions, so they cannot detect
> the update in-app. From b1–b5 you can update to b6 with the in-app
> updater. Your settings file and login (profile) are carried over
> as they are.

- **Opposite-hand laser fix**:
  Fixed the problem where no operation laser appeared from the right
  hand toward a chat log following the left hand, so the grab bar was
  shown but could not be operated. In both combinations — left-hand
  panel + right-hand log, and right-hand panel + left-hand log — the
  hand on the panel side should be able to operate the separated chat
  log's grab bar and full-text arrow (not yet verified on real
  hardware). Direct panel operation remaining disabled while following
  the HMD is unchanged.
- **Settings screen cleanup**:
  Removed the "CHAT: ..." diagnostics display on the chat log tab,
  the "Hint" on the call tab, the version display at the top of the
  settings screen (only the bottom-right one remains), and the input
  diagnostics display on the "Display & Input" tab. Diagnostic
  information is still written to the log file.
- **Automatic button-binding explanation switching**:
  The explanation under "Button bindings (defaults)" on the
  "Display & Input" tab now switches automatically to match the
  connected controller type (Steam Frame / Oculus Touch / Index).
  When the type cannot be determined, a generic message is shown
  instead of wrong button names. The "Open SteamVR binding settings"
  button was moved below the button-binding display.
- **Language setting at the very top**:
  The language setting was moved to the free space at the very top,
  above the tabs, so it is visible and operable from every tab
  (both the SteamVR dashboard and the desktop settings screen).
- **Chat log settings wording and expansion**:
  "Chat log popup" was renamed to "Chat log display settings", the
  on/off toggle to "Show log", and "Show avatar on the left" to
  "Show avatar to the left of the log". When "Show log" is off, the
  settings and preview below it are hidden; they expand only when it
  is on. The display-seconds setting now has a "Log display time"
  heading (the value is shown like "8s").
- **Update notice display**:
  When the startup update check finds a new version, "Update
  available (new version)" is shown to the left of the version
  display at the bottom right of the settings screen (common to all
  tabs). It is not shown while checking, when up to date, or when the
  check fails. Downloading and applying still happen from the "Other"
  tab, as before. The truncated Japanese text in the update status
  line on the "Other" tab was also fixed.

Real-hardware check points: whether the laser appears from the right
hand to a left-hand-following log and can operate the grab bar and
full-text arrow (and the reverse combination), whether the
diagnostics, hint, top version display, and input diagnostics are
gone, whether the button-binding explanation matches the connected
controller, whether "Open SteamVR binding settings" sits below the
bindings, whether the language setting is visible at the top of every
tab and operable, the three wording changes and the "Log display
time" heading, whether turning "Show log" off hides the settings and
preview below and turning it on expands them, whether the in-app
updater detects b6 from b5 and "Update available" appears at the
bottom right on startup, whether it starts with an old settings file,
and regressions in starting/ending calls, hold/toggle talk, mute,
laser, and audio.

This is the first prototype of a SteamVR overlay app for talking to
your own Muse from inside VR while using a Steam Frame.

- A panel that follows the left/right controller or the HMD
  (selected under "Overlay window follows" on the "Display & Input"
  tab of the settings screen. Direct panel operation is disabled
  while following the HMD. While following a wrist, "Hide panel when
  not looking at it" and "Panel display sensitivity" can also be set.
  Showing/hiding fades smoothly. b4/b5)
- Talk with controller buttons (hold push-to-talk and press-to-toggle
  can be selected in the settings UI / `talk_mode`. a23)
- The panel itself can be clicked with its own laser pointer (start/end
  call, unmute / voice input active. a40/a48. The mute button was
  removed in a43). While following the HMD it only shows status
  (standby / in call, muted / voice input active), with no grab bar
  or reset
- **Drag to move by grabbing the grip bar at the bottom of the panel**
  (v0.2). The panel keeps following the controller, and the released
  position becomes the new "position relative to the controller". It
  is restored on the next launch, and the "RESET" button at the
  panel's bottom right returns it to the default position
- Status display: IDLE / IN CALL / LISTENING / SPEAKING + a caption
  line (the center shows only states such as standby / thinking /
  speaking)
- The icon at the top left shows the connected Muse's avatar image if
  it can be fetched from the page; until then it shows a generic mark
  and keeps retrying (a48). An avatar fetched after the name is known
  is saved and shown immediately from the next launch (a49/b1).
  Fetches suspected to be the default image are not fixed or saved,
  and fetching keeps being retried (b3/b4. Pixels identical to the
  initial screen do not clear the suspicion even if repeated. There is
  also a path that recovers the icon from the large avatar during a
  call). The proper name is likewise retried and reflected in the
  display once fetched (Japanese names are shown as-is in the Japanese
  UI. It is also picked up from page titles in the form
  "Chat — <name>". a49). Because this depends on the page display, it
  may remain generic depending on the environment
- Chat log popups are shown (display seconds, show/hide, maximum
  visible count 3/5/8, text size small/medium/large, and popup size
  small/medium/large can be changed in the settings UI.
  a25/a43/a44/b3. Long logs fold to 3 lines, and the arrow or a
  controller button toggles full text / folded. a26/a48/b1). You can
  choose to dock it to the panel or separate it to follow the
  left hand / right hand / HMD, and when separated, the avatar to the
  left of the log can also be set (a48, wording changed in b6). Your
  own bubbles have no name (speaker labels such as "You:" are also
  removed. b2), and while adjusting the position in VR and while the
  chat log settings tab is shown in the SteamVR dashboard, the same
  test text as the preview is shown, and preview time does not consume
  display time (a49/b1/b4. Tab display or position adjustment on the
  desktop side is not applied to the overlay). Changing the maximum
  visible count grows upward from the bottom edge (b4). Only new
  utterances are shown; old logs are not shown again (b5). The
  full-text button is always on; to disable it, unbind it (b5). When
  separated, it can also be operated by laser from the opposite hand,
  and lagged following (on/off and speed) can be set (b5). When
  separated, the avatar to the left of the log shows the large avatar
  from the call screen almost full-body in a square at about 10 fps
  during a call, and is not shown when the log is empty (b2/b3/b4)
- **Settings UI in the SteamVR dashboard** (a3, tabbed in a42,
  reorganized in a47). From the system button → this app's tab, various
  settings can be checked and changed in VR on the
  "Call / Display & Input / Chat Log / Browser / Other" tabs (input
  diagnostics display removed in b6. The language setting is always
  shown above the tabs). The desktop settings screen uses the same tab
  UI, and the embedded browser is shown in its "Browser" tab (a42).
  On the "Call" tab, call volume (0–100%) can also be adjusted with
  −/+ and by dragging the bar directly (b2/b3)

![Panel preview (LISTENING)](preview_listening.png)
![Panel preview (grabbing to move)](preview_grabbing.png)
![Dashboard settings UI preview](preview_dashboard.png)
![Chat log popup preview](preview_chatlog_ja.png)

## Connection method (operates Muse on the web)

This app works by operating the voice conversation screen of Muse on
the web. There are two connection methods, switchable on the "Call"
tab of the settings screen.

| Connection method | Behavior |
|---|---|
| `embedded` (Windows default) | Opens Muse Web in the app's embedded browser (WebView2). Dedicated profile; no debug port is opened |
| `browser` (default outside Windows) | Launches a Chromium-based browser (Chrome/Edge on Windows, Chromium/Chrome/Edge on Linux/SteamOS) with a dedicated profile and operates Muse Web via the Chrome DevTools Protocol. Firefox, which appears in the Windows options, is not supported (selecting it shows an error) |

With either method, log in yourself the first time (in the "Browser"
tab of the desktop settings screen for the embedded method, or in the
opened browser window for the external method. The app never sees your
credentials). The embedded browser's microphone permission is
automatically granted to the Muse origin by default (a36. Can be
changed with `embedded_mic_permission`). From the second time on, the
login remains in the dedicated profile. Controller start/end/
push-to-talk actions are reflected by clicking the corresponding
buttons on the Muse Web screen (the OS or headset microphone itself is
not operated).

## Structure

```
include/muse_voice/  Platform-independent core (state machine,
src/                 panel rendering, connection, settings) + OpenVR shell
                     (main.cpp)
assets/input/    SteamVR Input action manifest + default bindings
                 (frame_controller / oculus_touch / knuckles)
assets/steamvr-voice-interface-for-muse.vrmanifest  SteamVR app registration manifest
tests/           Headless unit tests (no headset required)
steamvr-voice-interface-for-muse.cfg.example  Example settings file
CHANGELOG.md     Patch notes (change history for all versions)
```

The core uses only C++17 with no OS dependencies. The same code can be
used on a Windows PC and on a standalone Steam Frame (SteamOS / ARM64).
Only the OpenVR shell part in `src/main.cpp` needs replacing.

## Version notation (beta)

After the alpha stage (a1–a49), from b1 the version is written as
**b + number** (b1, b2, …) as a beta. The number increases by one with
each release. In version comparison, every beta is newer than every
alpha, and numbers are compared numerically (b2 < b10).

- Latest version: **b6**
- Runnable zip: `steamvr-voice-interface-for-muse-win64-b6.zip`
  (extracts to `steamvr-voice-interface-for-muse-b6\`. Multiple
  versions can sit side by side)
- Source zip: `steamvr-voice-interface-for-muse-b6.zip`
- The exe name is fixed as `steamvr-voice-interface-for-muse.exe`.
  Releases from a20 onward attach only the project-name zip (the
  old-name zip ended. From a19 and earlier, replace manually once).
  The version can be checked in the zip name, extracted folder name,
  startup log, and `--version`, and is also always shown at the top
  right corner of the wrist panel and the bottom right corner of the
  dashboard UI (a4).
- Patch notes are collected in `CHANGELOG.md`. For a new version,
  append to the top of CHANGELOG.md and only replace the "Latest
  release overview" at the top of the README (do not bring the history
  back into the README).
- The source of truth for the version number is the `VERSION` file at
  the project root. For the next release, rewrite `VERSION` to the
  next number (e.g. `b7`) and run `tools/package-release.sh`, and it
  is reflected automatically in the startup log display and zip file
  names.
- Zips at a19 and earlier contain the old name, so use the b6 file
  above for the latest version. From a20–a49 the in-app updater works,
  but a49 and earlier cannot interpret b-numbered versions, so
  **replace the zip manually just once for a49 → b1**. From b1 onward,
  the in-app updater can be used again from the update check in the
  settings screen.

## Using the prebuilt binary (Windows x64)

`steamvr-voice-interface-for-muse-win64-b6.zip` contains a prebuilt
executable set. Extracting it creates a
`steamvr-voice-interface-for-muse-b6\` folder. Visual Studio and CMake
are not required.

1. Extract the zip to any folder (it contains
   `steamvr-voice-interface-for-muse.exe`, `openvr_api.dll`, `assets\`,
   and `steamvr-voice-interface-for-muse.cfg.example`)
2. Start SteamVR and connect the Steam Frame to the PC (streaming)
3. Double-click `steamvr-voice-interface-for-muse.exe` to run it
4. The panel should appear near the left controller. Opening the
   SteamVR dashboard with the system button shows this app's icon in
   the bottom tab row, where the settings UI can be opened (a3)
5. To quit, use "Quit app" on the "Other" tab of the settings screen,
   or right-click the task tray icon → "Quit" (no console window
   appears. Logs are written to `muse-voice.log` in the run folder)

The settings file is at
`%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\steamvr-voice-interface-for-muse.cfg`
(a35. On first launch, old settings in the run folder are migrated
automatically. The location can also be checked on the `config file:`
line of the startup log). To edit it by hand, refer to
`steamvr-voice-interface-for-muse.cfg.example`. If you updated from
a19 or earlier, settings, login, bindings, and auto-start are not
carried over (see the a20 overview).

- The only dependent DLLs are the bundled `openvr_api.dll` and standard
  Windows DLLs (the runtime is statically linked; the VC++
  redistributable package is not required either).
- Windows SmartScreen may warn on first run (because the binary is
  unsigned). It can be started via "More info" → "Run anyway".
- Checking without a headset: in a command prompt,
  `steamvr-voice-interface-for-muse.exe --demo` (state transitions) or
  `steamvr-voice-interface-for-muse.exe --preview out.png --state listening`
  (panel image output).
- This binary was cross-compiled on Linux with MinGW-w64. To rebuild,
  see `tools/toolchain-mingw64.cmake`.

## SteamVR dashboard settings UI (a3)

While the app is running, this app's icon is shown in the bottom tab
row of the SteamVR dashboard (the screen opened with the system
button). Selecting it opens the settings panel.

![Dashboard settings UI](preview_dashboard.png)
![Display & Input tab](preview_dashboard_display_input_ja.png)
![Chat log tab](preview_dashboard_chatlog_ja.png)

### How to open it / when it is shown

1. Start SteamVR and run `steamvr-voice-interface-for-muse.exe` (on
   startup, the app manifest
   `assets/steamvr-voice-interface-for-muse.vrmanifest` is registered
   with SteamVR. `is_dashboard_overlay: true`)
2. Open the dashboard with the controller's system button
3. Select this app's icon from the bottom tab row

- The tab is shown **only while the app is running**. To have it start
  automatically when SteamVR starts, set "AUTO START: ON" in the
  settings UI (saved on the SteamVR side; it auto-starts from the next
  SteamVR launch).
- If the tab does not appear, check `dashboard overlay created` /
  `CreateDashboardOverlay failed` and `AddApplicationManifest -> 0`
  (0 means success) in the log file `muse-voice.log`. If you started
  the app before SteamVR, restart the app after starting SteamVR.

### Settings items (applied immediately + auto-saved, a48 tab layout)

The settings screen has five tabs: "Call / Display & Input / Chat Log /
Browser / Other". The SteamVR dashboard and the desktop settings screen
share the same UI and tab state.

| Tab | Items |
|---|---|
| Call | Start call state / End call state (display switches by state), talk style (hold / toggle), connection method (external / embedded browser), browser to use (shown only for the external browser. Each type has a dedicated profile, so switching requires logging in again. Windows: auto / FIREFOX (not supported) / CHROME / EDGE; Linux/SteamOS: auto / CHROMIUM / CHROME / EDGE). On the right: connection status, current status, hint |
| Display & Input | Overlay window follows (left hand / right hand / HMD. Direct panel operation is disabled while following the HMD), panel size (0.16–0.60 m, default 0.20 m), panel show/hide, language (ENGLISH / Japanese), laser pointer angle adjustment (up/down, left/right, reset; default 40° downward), open SteamVR binding settings. On the right: panel position adjustment (XYZ movement in 1 cm steps, pitch/yaw/roll rotation in 2° steps, reset position), "Re-fetch avatar" button (pressing it immediately rescans/re-fetches the avatar. The button display changes while fetching, and the result appears in the diagnostics display and log), button-binding explanation and input diagnostics. The app's own laser is always on; global input is fixed off |
| Chat Log | Log display on/off, display seconds, don't erase the log while showing full text, text size (small/medium/large), popup size (small/medium/large), display method (dock to panel / separate), full-text / fold button (on/off). Only when separated: follows (left hand / right hand / HMD), show avatar on the left (on/off), and chat log position adjustment (XYZ + rotation, 6 items, reset) are also shown. On the right: a preview with test text |
| Browser | Embedded browser display (desktop settings screen only. In VR, guidance plus "Open desktop settings screen"), show embedded (recovery) / restart browser, reload (disabled during a call), separate window ⇄ back to tab |
| Other | Auto-start, show settings screen on desktop (separate from auto-start), app update check, open settings file location, quit app, version information, log guidance |

If the connection is not working, try recovery with "Show embedded" /
"Restart browser" on the Browser tab.

### Reading the input diagnostics (isolating why buttons don't work)

- If each action (PUSH TO TALK / START・END / FULL TEXT) is **ACTIVE**,
  that button input is reaching the app. Pressing it shows **PRESSED**,
  and the last event remains.
- Global input is fixed off. The app never turns on the SteamVR-side
  setting (if it is on in SteamVR, a note appears in the log). Even if
  it becomes **INACTIVE** with the dashboard closed, input reaching the
  app while pointing at the panel with its own laser is normal
  behavior.
- If it is ACTIVE but pressing does nothing, check this app's bindings
  on SteamVR's controller binding screen.

The panel coexists while the dashboard is shown (size and follow-target
changes can be checked on the spot). If it is in the way, hide it with
"PANEL: OFF".

## Building and running on a Windows PC (streaming to Steam Frame)

Requirements: Visual Studio 2022 (C++ workload), CMake 3.20 or later,
SteamVR.

```powershell
git clone <this project>
cd SteamVR_voice_interface_for_muse
cmake -S . -B build -A x64
cmake --build build --config Release
```

- On the first build, the OpenVR SDK is fetched automatically from
  GitHub (ValveSoftware/openvr). If you already have the SDK, specify
  it with `-DMUSE_VOICE_OPENVR_DIR=C:\path\to\openvr`.
- `build\Release\steamvr-voice-interface-for-muse.exe`,
  `openvr_api.dll`, and `assets\` will be ready.

Run steps:

1. Start SteamVR and connect the Steam Frame to the PC (streaming)
2. Run `steamvr-voice-interface-for-muse.exe`
3. The panel should appear near the left controller
4. To quit, use "Quit app" on the "Other" tab of the settings screen,
   or right-click the task tray → "Quit" (quit requests from SteamVR
   are also handled. No console window appears)

There are also modes for checking without a headset.

```powershell
steamvr-voice-interface-for-muse.exe --demo                                  # check state transitions with a simulated button sequence
steamvr-voice-interface-for-muse.exe --preview out.png --state listening     # write out a panel image
```

## Controller bindings (defaults)

They are defined as SteamVR Input actions, so they can be changed
freely from SteamVR's "Controller Bindings" screen.

| Action | Steam Frame | Oculus Touch | Index (Knuckles) |
|---|---|---|---|
| Talk (hold / toggle) | Left bumper | Left grip | Left grip |
| Start / end conversation | Left D-pad up | Left Y | Left B |
| Toggle chat log full text / fold | Left D-pad right | Right stick click | Right stick click |
| Press the panel (app's own laser) | Right trigger / right grip | Right trigger / right grip | Right trigger / right grip |

Note: The binding files are a starting point. If they are not
recognized on real hardware, select this app (SteamVR Voice Interface
for Muse) on SteamVR's binding screen and rebind. If you tell us the
result, we can fix the default bindings.

Buttons on the panel can also be pressed with the opposite hand's own
laser pointer (click with the right trigger/grip. a40) (the talk button
is active only while held. In toggle mode, clicking switches the talk
state). The "Open SteamVR binding settings" button in the settings
screen opens the binding screen for this app directly.

## Moving the panel (grip drag, v0.2)

The panel follows its follow target (hand controller or HMD). While
following a hand, grabbing and moving it changes the **follow position
itself (position and orientation relative to the follow target)**
freely. It is not fixed in mid-air in the room. While following the
HMD, direct panel operation by laser pointer (including dragging) is
disabled, so position changes are made with "Panel position adjustment"
on the "Display & Input" tab of the settings screen (XYZ movement in
1 cm steps, pitch/yaw/roll rotation in 2° steps). This adjustment can
also be used while following a hand, and edits the same relative offset
as drag movement and stick distance adjustment. Hand and HMD offsets
are saved separately.

1. Point at the **grip bar** at the bottom of the panel (the band that
   says "HOLD GRIP BAR TO MOVE PANEL") with the opposite hand's own
   laser pointer. The bar brightens when pointed at.
2. **Hold the trigger (or grip) and move your hand**, and the panel
   moves following your hand. While grabbed, the bar turns amber and
   shows "MOVING... RELEASE TO SET". Moving your hand forward/back
   changes the distance, and twisting your wrist changes the
   orientation. While grabbed, tilting the stick up/down also adjusts
   the distance (up = farther, down = closer. Clamped to 0.15–2.5 m).
3. Releasing the button fixes that position and orientation as the
   **new relative position (offset) to the controller**, and from then
   on it keeps following the controller at that position. The offset is
   auto-saved to `steamvr-voice-interface-for-muse.cfg` and appears at
   the same relative position on the next launch.
4. To return to the default position, click the **"RESET" button** at
   the panel's bottom right (shown in amber when the position has been
   changed), or use the reset action (Steam Frame: left D-pad left;
   Touch/Knuckles: left stick click).

| Action | Steam Frame | Oculus Touch | Index (Knuckles) |
|---|---|---|---|
| Grab the panel (hold) | Right trigger | Right grip | Right grip |
| Distance adjustment (while grabbing) | Right stick up/down | Right stick up/down | Right stick up/down |
| Reset to default position | Left D-pad left | Left stick click | Left stick click |

Note: Grabbing starts only while pointing at the grip bar (it does not
conflict with button operation). The Steam Frame stick input name
(`joystick`) is unconfirmed, so if distance adjustment does not work,
rebind it on the binding screen. Moving your hand forward/back always
works.

## Using voice conversation in Muse on the web

1. Launch the app. On Windows, the embedded browser (EMBEDDED) is shown
   by default in the "Browser" tab of the desktop settings screen
2. Log in to Muse in that tab just the first time (microphone
   permission is automatically granted by default. From the second
   time on, the login remains in the dedicated profile)
3. In VR, operate starting the conversation, push-to-talk, and ending
   it from the wrist panel / controller buttons (the microphone opens
   only while talking; otherwise mute is maintained)

To use an external browser, select the external browser on the "Call"
tab of the settings screen. A Chromium-based browser launches with a
dedicated profile, so log in there the first time. The browser type can
also be selected in the settings screen (Windows:
AUTO/FIREFOX/CHROME/EDGE. However, Firefox is not supported; selecting
it shows a "Firefox is not supported" error and it does not start.
Linux/SteamOS: AUTO/CHROMIUM/CHROME/EDGE). Profiles are separate per
type, so switching requires logging in again. Do not use the dedicated
profile for browsing other sites (a local debug port is opened).

While waiting for login, the app does not operate the page. Once login
finishes, operation resumes automatically.

## Settings (steamvr-voice-interface-for-muse.cfg)

The save location is `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\`
(a35. On non-Windows, a project-name folder under `$XDG_DATA_HOME` or
`~/.local/share/`). If explicitly specified with `--config FILE`, that
file is used and no migration is performed. For item details, see
`steamvr-voice-interface-for-muse.cfg.example`. The connection method
(`adapter = embedded` / `browser`), browser type and page-operation
details, panel size/position/tilt (`offset_*` / `tilt_degrees`), and
follow target (`panel_follow = left` / `right` / `hmd`. The old `hand`
is also readable) can be changed. The old keys `input_mode` /
`button_input_mode` / `own_laser` / `toggle_mute_hotkey` are ignored
and deleted on save. Deleting the `adapter` line makes it the platform
default (Windows: `embedded`, otherwise `browser`). The panel
orientation and position initial values assume adjustment while looking
at real hardware.

The follow position changed by grabbing (hand-relative offset) is
auto-saved to the same `steamvr-voice-interface-for-muse.cfg` as
`wrist_offset_pos_*` / `wrist_offset_quat_*`, and the HMD-relative
offset as `hmd_offset_pos_*` / `hmd_offset_quat_*` (created if
`steamvr-voice-interface-for-muse.cfg` does not exist. Other settings
lines are preserved). There is no need to edit them by hand. To return
to the default position, use the panel's "RESET" button or delete those
lines.

Items changed in the dashboard settings UI (`adapter` / `browser_kind` /
`panel_follow` / `hand` / `panel_width_meters` / `start_visible` /
`language` / `talk_mode`) are also auto-saved to the same
`steamvr-voice-interface-for-muse.cfg` (other lines are preserved).

## Tests

```bash
cmake -S . -B build -DMUSE_VOICE_WITH_OPENVR=OFF
cmake --build build
./build/steamvr_voice_interface_for_muse_tests   # state machine, connection defaults, panel/dashboard rendering, grab movement/placement, settings saving, PNG output
ctest --test-dir build
```

## Roadmap to standalone Steam Frame

This is the path toward eventually running standalone on a Steam Frame
(SteamOS, ARM64). The core (state machine, rendering, connection,
browser detection/launch) is separated platform-independently, and the
only Windows-specific parts are the embedded browser (WebView2), the
desktop settings window (assumed omitted in the standalone version),
and D3D11 texture presentation. The standalone version's connection
method assumes BROWSER (Chromium-driven).

### Browser integration (Chromium, prepared in a10)

The method is the same standalone. Chromium on SteamOS is launched with
a dedicated profile plus a loopback-only remote debugging port, and
Muse Web is operated via CDP. As of a10, the following are in place.

- Browser detection on Linux follows the priority Chromium > Chrome >
  Edge, searching PATH, `/usr/bin`, and so on. If not found, the actual
  Chromium path can be specified with `browser_executable` (setting) or
  `STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE` (environment variable).
- The profile is
  `~/.local/share/steamvr-voice-interface-for-muse/browser-profile-chromium`
  (or under XDG_DATA_HOME if set. Profiles from a19 and earlier are not
  migrated). The first time, login + microphone permission in the
  Chromium window are required. The a9 measure of not interfering with
  the page while waiting for login applies as-is.
- Launch is fork+exec (detached with setsid), and the CDP connection is
  loopback sockets only. On Linux x86_64, launch → connect →
  start/talk/end real communication has been verified against a fake
  Chromium (mock CDP).

Constraints and unconfirmed items expected standalone:

- **How to obtain Chromium**: Whether Chromium is included in SteamOS by
  default, or an additional install in desktop mode (flatpak, etc.) is
  needed, requires real-hardware confirmation. The flatpak version's
  executable is a wrapper, so it may take the form of specifying a
  wrapper script in `browser_executable`.
- **Window display**: How to show the login Chromium window in VR
  (SteamVR desktop display, or a separate overlay) depends on the
  standalone runtime. After login, CDP operation continues even if the
  window is not visible (with background-throttling disable flags).
- **Microphone permission**: Whether the first permission can be shown
  in the in-VR browser. If difficult, an escape hatch of adding
  media-permission flags to `browser_extra_args` is provided, but it is
  not included by default because of the security trade-off.
- **aarch64 build**: `tools/toolchain-linux-aarch64.cmake` is provided,
  but this development environment has no aarch64-linux sysroot, so it
  is **unverified**. Confirmation on real hardware / with the real SDK
  is needed, including whether the OpenVR SDK has
  `lib/linuxarm64/libopenvr_api.so`.

### Overlay shell

1. **Confirm on real hardware whether OpenVR overlays can be used
   standalone**
   Check whether the standalone Steam Frame SteamVR runtime accepts
   third-party overlays (`VRApplication_Overlay`) and SteamVR Input. If
   it does, building this app for ARM64 and placing it from desktop
   mode may be all that is needed (the dashboard settings UI is assumed
   usable as-is. The desktop settings window is omitted).
2. **Alternative shells if it cannot be used**
   - A native app drawing the panel with an OpenXR composition layer
     (`XR_KHR_composition_layer_quad`). However, whether "overlaying on
     top of other VR apps" is allowed in the standalone environment
     needs confirmation. Browser integration can be reused as-is.
   - Implement as a WebXR page and open it in the Steam Frame's Chromium
     (WebXR enabled in SteamOS 0.5). It cannot be shown at the same time
     as a game, but it is self-contained standalone.

## Known limitations (v0.2)

- Panel UI display has been confirmed on real hardware (Steam Frame +
  SteamVR). If grabbing does not work well, please tell us the
  `[muse-voice] grab ...` lines in the log file `muse-voice.log`.
- Japanese text in the panel is displayed with a built-in font
  (a21/a25). Characters not included, such as second-level kanji and
  emoji, become tofu (□).
- Muse's appearance is a simple icon display. The connected Muse's
  avatar image and proper name are reflected if they can be fetched
  from the page, and fetching keeps being retried until then (a48).
  Fetch results after the name is known are saved and shown from the
  next launch (a49/b1), but because this depends on the page display,
  it may remain a generic mark / "MUSE" display depending on the
  environment. The avatar is basically a still image; only to the left
  of the separated chat log during a call is a moving avatar shown
  (b2). 3D display is a future task.
- Captions show status only; the actual conversation content is not
  displayed.

## License notes

The OpenVR SDK is fetched at build time and is not included in this
repository. If bundling it, check Valve's license terms.
