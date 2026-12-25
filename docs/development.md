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
- `CHANGELOG.md`, `release-notes-<version>.md` — history
  and per-release notes. Release notes contain changes
  only; install/uninstall instructions live in the README.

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

Useful states: `listening` (panel), `chatlog-separated`,
`dashboard-call`, `dashboard-call-standalone`,
`dashboard-chatlog`, `dashboard-display-input`,
`dashboard-browser`, `dashboard-other`. `--lang ja|en`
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
   `release-notes-<version>.md` (changes only).
2. Run headless tests; build Windows and ARM64 packages
   with checksums (`.sha256` next to each package; the
   in-app updater verifies them).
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
