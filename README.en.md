# SteamVR Voice Interface for Muse

An overlay app for talking with Muse by voice inside SteamVR.
It provides a panel that follows your wrist or HMD, a settings
screen in the SteamVR dashboard, and chat-log popups.

**Download: [GitHub Releases](https://github.com/Namekotuki/SteamVR_voice_interface_for_muse/releases)**
([Japanese README](README.md))

> **This is a beta.** It comes with no warranty, and any
> problems are at your own risk.
> This project was made entirely by Muse, Meta's personal
> AI agent.

![Panel](docs/images/panel-en.png)

## Overview

With your headset on, you can start and end a voice
conversation with Muse from your controller buttons, opening
the microphone only while you talk (push-to-talk or toggle).
The conversation appears in VR as chat-log popups.

Internally, the app opens Muse on the web
(https://muse.ai) in a browser and drives its voice
conversation interface. You sign in yourself in the browser;
the app never sees your credentials.

### Windows vs. Steam Frame standalone

|  | Windows | Steam Frame standalone |
|---|---|---|
| Runs on | Windows PC + SteamVR (e.g. streaming to Steam Frame) | Steam Frame alone (SteamOS / ARM64) |
| Connection | Embedded browser (WebView2, default) or external browser (Chrome / Edge) | System Chromium only (no embedded browser) |
| Settings | SteamVR dashboard + desktop settings window | SteamVR dashboard only |
| Stability | Beta | Beta |

### Requirements

- SteamVR and a SteamVR-compatible headset and controllers
- A Muse account
- A microphone (e.g. the headset microphone)
- An internet connection
- Windows: Windows 10/11 (WebView2 runtime; included with
  Windows 11 and delivered to most Windows 10 systems)
- Standalone: a Steam Frame and the system Chromium browser
  (Flatpak `org.chromium.Chromium`, normally preinstalled)

## Windows

### Download and install

1. Download the latest
   `steamvr-voice-interface-for-muse-win64-*.zip` from
   [Releases](https://github.com/Namekotuki/SteamVR_voice_interface_for_muse/releases)
   (the `.sha256` file lets you verify the checksum).
2. Extract the zip anywhere. Visual Studio and CMake are
   not needed.
3. Connect your headset and start SteamVR.
4. Run `steamvr-voice-interface-for-muse.exe`. The panel
   appears near your left controller.

Windows SmartScreen may warn on first launch (the binary is
unsigned). Choose "More info" then "Run anyway".

### First sign-in

By default the embedded browser appears in the Browser tab
of the desktop settings window. Sign in to Muse there once;
the sign-in is kept in a dedicated profile afterwards.

To use an external browser instead, switch the connection
method in the Call tab of the settings screen
(Auto / Chrome / Edge; each kind has its own profile, so
switching means signing in again).

### Starting and quitting

- Start: run the exe, or pick the app from the SteamVR
  dashboard's program list. If SteamVR is not running, the
  app starts SteamVR automatically. Turning on auto-start
  in the Other tab launches it together with SteamVR.
- While waiting: while waiting for SteamVR or the headset
  to connect, the tray icon shows the state and a waiting
  window ("Waiting for SteamVR to start" / "Waiting for
  the headset to connect") is shown on the desktop. It
  switches to the settings screen once connected. You can
  also quit from the waiting window or the tray icon.
- Quit: "Quit app" in the Other tab, or right-click the
  tray icon and choose Exit. No console window appears.

![Waiting window](docs/images/waiting-en.png)

Settings are saved automatically to
`%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\steamvr-voice-interface-for-muse.cfg`.
See the bundled
`steamvr-voice-interface-for-muse.cfg.example` if you want
to edit them by hand.

### Updating

In-app updates are supported. When a new version is
available you are notified at startup and can download and
apply it from the settings screen. Settings and sign-in
are preserved.

### Uninstalling

1. Quit the app, keep SteamVR running, and run the
   following in the extracted folder (this removes the
   dashboard program-list registration and auto-start):

   ```bat
   steamvr-voice-interface-for-muse.exe --unregister
   ```

2. Delete the extracted folder.
3. To also remove settings and sign-in, delete
   `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\`
   (you will need to sign in again after reinstalling).

## Steam Frame standalone

This version runs on the Steam Frame alone, without
streaming from a PC. The panel, settings screen, and chat
log are shared with the Windows version, but there is no
embedded browser: the connection is the system Chromium
only.

![Standalone settings (Call tab)](docs/images/settings-standalone-en.png)

### Install

Installation uses Konsole (a terminal). Konsole does not
appear unless Developer Mode is enabled, so first turn on
"Enable Developer Mode" once, under Steam Settings >
System. Installing this app does not require setting a
user password or administrator rights (sudo).

Then open Konsole from the "+" (Launch Program) button on
the dashboard's bottom bar and run the following.
Switching to Desktop Mode is not required.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

This downloads the latest standalone package, verifies its
SHA-256, and installs it to
`~/steamvr-voice-interface-for-muse`. It is also registered
in the desktop-mode app list.

### First sign-in and starting

1. Start SteamVR.
2. Start the app in one of these ways:
   - Pick "SteamVR Voice Interface for Muse" from the
     SteamVR dashboard's program list (it appears there
     after the app has run once and registered itself)
   - Launch it from the desktop-mode app list
   - Run
     `~/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse`
     in Konsole
3. On first launch a Chromium window opens. Sign in to
   Muse there and grant microphone permission. The sign-in
   is kept in a dedicated profile afterwards.

Settings are changed from the dashboard settings UI (there
is no desktop settings window). Turning on auto-start in
the Other tab launches the app together with SteamVR, and
it also appears in SteamVR's startup list. The config file is
`~/.local/share/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse.cfg`.
Quit from "Quit app" in the Other tab.

### Updating

In-app updates are supported (update check in the settings
screen). Re-running the install command also updates at any
time. Settings and sign-in (browser profile) are preserved.
When updating from an old version, re-run the install
command once first.

### Uninstalling

Quit the app, keep SteamVR running, open Konsole from the
"+" button on the dashboard's bottom bar (Developer Mode
must be enabled; switching to Desktop Mode is not
required), and run the following. It removes the dashboard
program-list registration (including auto-start), the app
folder, and the desktop entry together:

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash
```

Settings and sign-in are kept by default. Add `--purge` to
remove those too (you will need to sign in again after
reinstalling):

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash -s -- --purge
```

Registration cannot be removed while SteamVR is not
running; start SteamVR first in that case.
To delete manually, quit the app and run the following
(the SteamVR-side registration remains):

```bash
rm -rf ~/steamvr-voice-interface-for-muse ~/.local/share/applications/steamvr-voice-interface-for-muse.desktop
rm -rf ~/.local/share/steamvr-voice-interface-for-muse  # also remove settings and sign-in
```

## Features and controls

### Panel and voice conversation

The panel follows your left hand, right hand, or HMD
(left hand by default). It shows your Muse's name and
avatar, and a pill at the top right shows the call state
(STANDBY / CONNECTING / IN CALL). The buttons change with
the state: a large green "START CALL" button while on
standby, a press-again-to-retry button while connecting,
and during a call a red hang-up icon button plus a
"MUTED" / "MIC OPEN" button that shows the current
microphone state and talks in hold or toggle mode. The
Call tab of the settings screen has the same state
display and buttons, and during a call its mute-control
button talks just like the panel's (from either the
SteamVR dashboard or the desktop settings window). While following the HMD the panel
becomes a display-only state bar with no pressable
buttons (start/end the call and talk from the controller
bindings or the Call tab instead).

The microphone is open only while the talk button is held
(or while talking is toggled on); otherwise it stays muted.
Muting is done by toggling the mute button in the Muse web
conversation interface; the OS/headset microphone itself is
never muted. Call volume can be adjusted in the settings.

Point at the grab bar at the bottom of the panel with the
other hand's laser pointer and hold the right grip (or the
trigger) while moving your hand to change the panel's
relative position and orientation. The grip only grabs;
it never presses panel buttons (use the trigger for
buttons). The separated chat log can likewise be grabbed
by its grab bar with the grip (except while following
the HMD). Tilting the stick up/down while
grabbing adjusts the distance. The new position is saved
automatically per follow target (left hand, right hand,
and HMD each keep their own; switching targets restores
that target's position). The panel's RESET button or the
reset action restores the default for the current target
only. While following the HMD, direct panel
operation is disabled, so use the Display+Input tab to
adjust the position instead.

### Chat log

New messages pop up and disappear after a configurable
number of seconds. Long messages collapse to three lines;
the arrow button or the full-text controller action expands
them (expanded entries can be kept from expiring).

Placement can be docked above the panel, or separated into
its own window with its own follow target and position.
In either placement, an avatar can be shown on the left or
right of the log (size adjustable from 50% to 200%), and it
animates during a call. The log itself stays in place when
the avatar switches side or size.

![Chat log (separated)](docs/images/chatlog-en.png)

### Chat switching

Turning on "Enable chat switching" on the Call tab lets
you choose between the main chat and side chats for
calls. While enabled, a Chat List tab appears in the
settings, where you can switch immediately from the list
or create a new side chat. Creating one moves to that
chat, shown as "New chat in progress" until it gets a title and
joins the list (you can start a call in it right away;
starting a call lists it as an untitled thread). The list scrolls with the up/down
buttons, by dragging the scrollbar thumb, and — while the
cursor is inside the list — with thumbstick up/down in the
dashboard or the mouse wheel in the desktop settings
window. Beyond 20 chats the list pages in groups of 20.

A dock panel can also be attached to either side of the
operation panel (visibility and side are set in the
settings). Cycle the candidate with the up/down buttons,
then press "Switch" to actually change chats. While
HMD-following, the dock only displays the selected chat
name. Switching ends any call and does not resume it
automatically.

![Chat list tab](docs/images/chat-list-en.png)

![Dock panel](docs/images/dock-en.png)

The current chat name is always shown above the centre
state line on the operation panel (as "Current chat: …")
and in the Call tab's
current-state box, whether chat switching is on or off
(it also follows manual browser navigation to a side
chat).

The candidate can also be cycled and confirmed from the
controller, but those actions ("Next chat candidate",
"Previous chat candidate", "Switch to selected chat") are
**unbound by default**. Assign them in SteamVR's binding
settings if you want to use them (see "Default controller
bindings" below).

### Settings screen

While the app is running, its icon appears in the tab row
at the bottom of the SteamVR dashboard; selecting it opens
the settings screen. On Windows the same UI is available
in the desktop settings window. Settings apply immediately
and are saved automatically. The language can be switched
with the ENGLISH / Japanese buttons at the top.

![Settings (Call tab)](docs/images/settings-call-en.png)

| Tab | Main items |
|---|---|
| Call | Same call-state display as the panel (STANDBY / CONNECTING / IN CALL) with start/retry/end/microphone-state buttons, talk mode (hold/toggle), connection method and browser kind (Windows only; standalone shows fixed Chromium), call volume, connection status, enable chat switching and dock panel settings |
| Chat List | Shown only while chat switching is enabled. Choose the chat to call (main/side chats) and create a new side chat |
| Display+Input | Follow target (left/right/HMD), panel size and visibility, hide when not looking, laser pointer angle, panel position adjustment, avatar refetch, binding descriptions and input diagnostics, open SteamVR binding settings |
| Chat Log | On/off, display seconds, keep expanded entries, text size, popup size, docked/separated, avatar (side/size), separated follow target/position, test-text preview |
| Browser | Connection status, restart browser (recovery). On Windows also the embedded browser view, reload, and separate-window toggle |
| Other | Auto-start, desktop settings window (Windows only), update check, open config folder, quit app, version info |

![Settings (Chat Log tab)](docs/images/settings-chatlog-en.png)

### Default controller bindings

These are SteamVR Input actions, so they can be rebound
freely in SteamVR's controller bindings screen, which can
also be opened from the Display+Input tab.

| Action | Steam Frame | Oculus Touch | Index (Knuckles) |
|---|---|---|---|
| Talk (open the microphone; hold/toggle) | Left bumper | Left grip | Left grip |
| Start/end conversation | Left D-pad up | Left Y | Left B |
| Chat log full text / fold | Left D-pad right | Right stick click | Right stick click |
| Reset to default position | Left D-pad left | Left stick click | Left stick click |
| Laser click (panel/settings) | Left/right trigger | Left/right trigger | Left/right trigger |
| Grab panel / separated chat log (hold on grab bar; never presses buttons) | Left/right grip | Right grip | Right grip |
| Distance while grabbing | Right stick up/down | Right stick up/down | Right stick up/down |
| Next chat candidate | Unbound (default) | Unbound (default) | Unbound (default) |
| Previous chat candidate | Unbound (default) | Unbound (default) | Unbound (default) |
| Switch to selected chat | Unbound (default) | Unbound (default) | Unbound (default) |

**Note: the three chat-switching actions ("Next chat
candidate", "Previous chat candidate", "Switch to
selected chat") exist, but are not bound to any controller
by default.** To switch chats from the controller, assign
them yourself in SteamVR's controller bindings screen.
Without assigning them you can still switch from the dock
panel or the Chat List tab in the settings. They do
nothing while chat switching is disabled.

No default bindings for Vive controllers are included.
Assign them in SteamVR's bindings screen if needed.

## Privacy and sign-in handling

- You sign in yourself in the browser screen (embedded,
  external, or Chromium). The app never sees your password
  or other credentials.
- The sign-in is stored in a dedicated browser profile for
  this app, separate from your regular browser profile.
- With the external-browser/Chromium connection, a local
  debug port (127.0.0.1) is opened to drive the page. Do
  not use the dedicated profile for other sites.
- The app connects to Muse on the web
  (https://muse.ai) and to GitHub Releases for update
  checks.
- Microphone audio is used by the Muse web voice
  conversation. The app itself does not record or store
  audio.

## Troubleshooting and bug reports

### Common problems

- **No icon in the dashboard**: check that the app is
  running; the tab only appears while it runs. If you
  started the app before SteamVR, restart the app after
  SteamVR is up. On standalone, if it is missing from the
  program list, launch it manually once to register it.
- **Buttons do nothing**: check the input diagnostics in
  the Display+Input tab. If an action shows INACTIVE,
  check or reassign this app's bindings in SteamVR's
  bindings screen. Note that the chat-switching actions
  are unbound by default and must be assigned there
  before they can be used.
- **Sign-in or connection does not proceed**: make sure
  sign-in and microphone permission are done in the browser
  window. "Restart browser" in the Browser tab (or "Show
  embedded" for the Windows embedded browser) can recover
  a stuck connection.
- **SmartScreen warning (Windows)**: shown because the
  binary is unsigned. "More info" then "Run anyway"
  starts it.
- **Konsole not found (standalone)**: with Developer Mode
  disabled, Konsole does not appear under the "+" button
  on the dashboard's bottom bar. Turn on "Enable Developer
  Mode" under Steam Settings > System.
- **Chromium not found (standalone)**: check that the
  system Chromium (Flatpak `org.chromium.Chromium`) is
  installed. Detection results are written to the log.
- **Old chat log reappears / display freezes or flickers**:
  if it still happens on the latest version, please report
  it with the log below.

### Where to send bug reports and requests

Please email bug reports and feature requests to
**kleia@muse.ai**. Including the following helps a lot:

- App version (shown in the Other tab)
- Windows or Steam Frame standalone
- What happened, and steps to reproduce it
- The log file `muse-voice.log` (in the extracted folder
  on Windows, in `~/steamvr-voice-interface-for-muse/` on
  standalone; the previous run is `muse-voice.prev.log`)

The log contains your Muse's name, config file paths
(which may include your user name), and diagnostic
information. Conversation text itself is not recorded, but
please check the contents before sending and redact
anything you are not comfortable sharing.

## Known limitations

- This is a beta: if the Muse web page layout changes,
  connection and control may stop working.
- The Steam Frame standalone version has no embedded
  browser and no desktop settings window; the connection
  is the system Chromium only.
- Japanese text in the panel uses a built-in font;
  characters outside it (such as emoji) show as boxes.
- Your Muse's name and avatar are reflected when they can
  be fetched from the page; otherwise a generic mark and
  "MUSE" are shown. The avatar is basically a still image,
  animated only beside the chat log during a call.
- Captions show status only, not the conversation itself
  (see the chat log for the conversation).

## For developers

Build instructions, tests, preview image generation, and
release steps are in
[docs/development.md](docs/development.md). Design notes:
[docs/embedded-browser.md](docs/embedded-browser.md) and
[docs/github-update.md](docs/github-update.md).
Change history: [CHANGELOG.md](CHANGELOG.md).

## License and disclaimer

This project's own code and documentation are under the
[MIT License](LICENSE) from b22 onward. Use, modify, and
redistribute freely, provided the copyright and license
notices are included. Versions up to b21 were distributed
under CC0 1.0 Universal.

The following third-party components remain under their
own licenses; see
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for
details.

- OpenVR SDK (Valve Corporation, BSD 3-Clause):
  `openvr_api.dll` / `libopenvr_api.so` are bundled
- Microsoft WebView2 (BSD-style license):
  `WebView2Loader.dll` is bundled (Windows only)
- Noto Sans CJK JP (SIL Open Font License 1.1): source of
  the Japanese UI glyphs

This software is a beta and is provided without warranty.
The author is not liable for any damages arising from its
use. Use at your own risk.

This project was made entirely by Muse, Meta's personal
AI agent.
