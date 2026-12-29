# Development

Developer notes for SteamVR Voice Interface for Muse.
User documentation is in [README.md](../README.md) /
[README.en.md](../README.en.md). Design memos:
[embedded-browser.md](embedded-browser.md),
[github-update.md](github-update.md).

## Layout

- `src/`, `include/muse_voice/` — C++17 sources. The core
  logic (state machine, panel/dashboard/chat-log rendering,
  config, updater) is platform-independent; OpenVR, WebView2,
  and the browser adapters sit at the edges.
- `assets/` — SteamVR manifest, input bindings, app icon.
- `tests/test_core.cpp` — headless test suite.
- `tools/` — build/package scripts, install/uninstall
  scripts for the standalone version, font/icon generators.
- `docs/images/` — README preview images (generated, see
  below).
- `VERSION` — single source of the version label
  (beta: `b` + number). Bump it for each release.
- `CHANGELOG.md`, `docs/release-notes/release-notes-<version>.md`
  — history and per-release notes. Release notes contain
  changes only; install/uninstall instructions live in
  the README.

## UI text rule

Never put debug/diagnostic strings in the UI (settings
tabs, panel, dock) — including for new features. Diag
status lines (e.g. `CHAT-SWITCH: READY chats=...`) go to
the log file only; the UI shows user-facing state and
guidance only.

## Input actions

Click and grab are separate SteamVR Input actions
(`assets/input/actions.json`). `pointer_click` (triggers by
default) presses panel buttons and can drag a grab bar.
`grab_panel` (right grip by default; both grips on
Steam Frame, whose left grip is otherwise unused) only
grabs: it starts a drag when the laser
is on the panel/chat grab bar and does nothing elsewhere,
so the grip never presses buttons. `pointer_grip` is a
legacy optional action kept only so manual bindings that
use it keep working; it is not in any default binding.

## Headless build and tests

No headset or OpenVR needed:

```bash
cmake -S . -B build -DMUSE_VOICE_WITH_OPENVR=OFF
cmake --build build
./build/steamvr_voice_interface_for_muse_tests
ctest --test-dir build
```

## Windows build

Requirements: Visual Studio 2022 (C++ workload) or the
MinGW-w64 cross toolchain, CMake 3.20+, SteamVR.
The OpenVR SDK is fetched from GitHub
(ValveSoftware/openvr) on first build, or point
`-DMUSE_VOICE_OPENVR_DIR` at an existing checkout.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

Cross-compiling from Linux (how releases are built) uses
`tools/toolchain-mingw64.cmake`; see
`tools/package-release.sh`.

## Steam Frame standalone (Linux / ARM64) build

Cross-compiled with the aarch64 toolchain file
`tools/toolchain-linux-aarch64.cmake` against the OpenVR
SDK's `lib/linuxarm64/libopenvr_api.so`. The binary links
`libopenvr_api.so` by SONAME and finds it next to the
executable via `$ORIGIN` RUNPATH (see `tools/openvr_stub.c`
for why a link-time stub is used). Strip the binary before
packaging. EGL/GLES2 are loaded with dlopen at runtime, so
they are not link-time dependencies.

Package layout mirrors the Windows zip: executable,
`libopenvr_api.so`, `assets/`, config example, README
files, CHANGELOG, VERSION, LICENSE, LICENSE-noto.txt,
LICENSE-openvr.txt, THIRD-PARTY-NOTICES.md, docs/.

## Preview images

The app can render its UI headlessly:

```bash
./build/steamvr-voice-interface-for-muse \
  --preview out.png --state listening --lang ja \
  --preview-avatar
```

Useful states: `listening` (panel), `connecting`
(wrist connecting layout; add `--preview-name NAME`
for long-name layout checks), `chatlog-separated`,
`dashboard-call`, `dashboard-call-standalone`,
`dashboard-call-chat-switch`, `dashboard-chat-list`,
`dock-right-pending`, `dock-left-pending`,
`dock-left-current`, `dashboard-call-in-call`,
`dashboard-call-in-call-input`, `dashboard-chatlog`,
`dashboard-display-input`, `dashboard-browser`,
`dashboard-other`. `--lang ja|en`
selects the UI language. README images in `docs/images/`
are generated this way (both languages) and quantized to
256 colors to keep them small. Regenerate them when the UI
changes; do not reuse stale `preview_*.png` files from the
project root (those are development leftovers and are not
shipped).

Other headless modes: `--demo` (state transitions),
`--version`, `--unregister` (remove SteamVR registration
and auto-start; SteamVR must be running).

## Release process

1. Bump `VERSION`, update `CHANGELOG.md`, write
   `docs/release-notes/release-notes-<version>.md`
   (changes only). Release
   notes are bilingual: Japanese first, then a `---`
   separator, then a faithful English translation headed
   `# <version> (English)` (headings such as Changes /
   How to update / Notes; version numbers, commands, and
   code blocks identical in both languages). The GitHub
   release page uses the same bilingual text. Do not
   describe the Steam Frame standalone version as early
   stage or unstable in release notes or the README; it
   is stable as of b18 (the general beta disclaimer
   still applies).
2. Build both packages with the unified script:

   ```bash
   tools/package-release.sh
   ```

   One run cross-compiles Windows x64 (MinGW + WebView2)
   and Linux ARM64 standalone (zig, target
   `aarch64-linux-gnu.2.36`, against the OpenVR SDK's
   `lib/linuxarm64/libopenvr_api.so` via the
   `tools/openvr_stub.c` SONAME stub; the ARM64 binary is
   stripped), runs the headless tests, and writes to the
   project root:

   - `steamvr-voice-interface-for-muse-win64-<version>.zip`
     + `.sha256`
   - `steamvr-voice-interface-for-muse-linux-arm64-<version>.tar.gz`
     + `.sha256`

   plus the source zip in the parent directory. The
   `.sha256` files sit next to each package; the in-app
   updater verifies them. Both staged binaries are checked
   to contain the current `VERSION` label before packaging
   (the b12 stale-build guard), and `assets/app-icon.ico`
   (build-time only, embedded into the Windows exe) is
   excluded from both packages. Re-running the script is
   idempotent.

   Toolchain paths are overridable via environment
   variables (the script fails early with a clear message
   when one is missing):

   - `OUT_DIR` — output directory instead of the project
     root (the source zip goes there too; use this for
     test runs that must not overwrite published assets)
   - `ZIG` — zig executable or its directory (default
     `~/workspace/.cache/zig-x86_64-linux-0.15.2/zig`)
   - `OPENVR_SDK` — full OpenVR SDK checkout with
     `lib/linuxarm64/libopenvr_api.so` for the ARM64 build
     (default `~/workspace/.cache/openvr-full`); also used
     for Windows unless `MUSE_VOICE_OPENVR_DIR` is set
     (Windows default `~/workspace/.cache/openvr-master`)
   - `AARCH64_TARGET` — zig target triple (default
     `aarch64-linux-gnu.2.36`)
   - `AARCH64_STRIP` — strip tool for the ARM64 binary
     (default: `llvm-strip` / `aarch64-linux-gnu-strip`
     from `PATH` or the workspace llvm-mingw cache)
3. Push the source snapshot to GitHub `main`.
4. Create the GitHub release (tag = version, Latest) and
   attach: Windows zip + `.sha256`, standalone tar.gz +
   `.sha256`.
5. Verify on real hardware; record what was and was not
   confirmed in the release notes / changelog.

The standalone installer (`tools/install-linux-arm64.sh`)
and uninstaller (`tools/uninstall-linux-arm64.sh`) are
fetched from `main` by users, so they must exist on `main`
before a release that references them is published.
