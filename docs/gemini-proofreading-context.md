# Gemini proofreading context

Context for proofreading README / release notes for **SteamVR Voice Interface for Muse** (SteamVR overlay for voice conversation with web Muse). Use these facts and terms; do not invent features. Keep Japanese and English versions in parity. Prefer concise bullets/tables over long prose, but do not drop troubleshooting details, warnings, or images.

## Correct terms

- **SteamVRダッシュボード** (SteamVR dashboard) — the in-VR dashboard. Never call it デスクトップモード / Desktop Mode. "Desktop Mode not required" is only correct when saying installation does not need switching to it.
- **デスクトップ設定画面** (desktop settings window) — Windows build only. The Steam Frame standalone build has no desktop settings window and no embedded browser.
- **パネル中央の発言者表示** (speaker indicator in the center of the panel) — shows status only (speaking/thinking etc.), not conversation text. Do not call it 字幕 / captions.
- **プログラム起動一覧** — SteamVR dashboard program launch list where the app/Konsole are launched from (dashboard bottom "+").
- Generic **"Muse"** wording in public text. Never a specific Muse's personal name. Display name/avatar come from the connected user's own Muse at runtime.
- Current chat name display: 「現在のチャット：」 on panel, 「いまの状態」 in Call tab. Provisional new chat: 「新規作成中のチャット」 / "New chat in progress"; after call starts it lists as 「無題のスレッド」 / untitled thread.

## Facts that must stay accurate

- **No debug / input-diagnostics UI.** Diagnostics go to log file only (`muse-voice.log`, previous `muse-voice.prev.log`). Never tell users to check ACTIVE/INACTIVE or an input diagnostics screen. Button problems: check SteamVR bindings, then report with log.
- **Grip rules:** grip grabs only, never presses panel buttons (trigger clicks). Steam Frame: either grip grabs. Oculus Touch / Index: right grip grabs (left grip is talk). Grab bar pointed at with other hand's laser; stick up/down while grabbing adjusts distance. Panel position saved per follow target (left hand / right hand / HMD separately); RESET restores current target only.
- **Login profile:** user signs in themselves in browser; app never sees passwords/credentials, but sign-in state is saved in a dedicated browser profile (separate from normal profile). External browser/Chromium opens local debug port (127.0.0.1); dedicated profile must not be used for other sites. Switching browser kind requires signing in again.
- **Mic:** open only while talk held / toggled on; muting toggles Muse web UI mute button, never OS/headset mic. Audio not recorded/stored by app.
- **Panel states:** standby large green start button; connecting press-again-to-retry (never cancel/disable); in call red hang-up + MUTED/MIC OPEN button. HMD-follow panel and dock are display-only.
- **Chat log avatar:** off / left / right, size 50–200%, docked and separated both supported; log position does not move when side/size changes; animated avatar during call beside log.
- **Chat switching:** opt-in in Call tab; Chat List tab + dock panel appear only when enabled; candidate select then confirm in dock, immediate in list; switching ends call, no auto-resume; three controller actions exist but **unbound by default**; no Vive default bindings.
- **Builds:** Windows (WebView2 runtime default — Win11 standard, most Win10 delivered; not "bundled" — or external Chrome/Edge; no Firefox) and Steam Frame standalone Linux ARM64 (system Chromium Flatpak `org.chromium.Chromium` only). Standalone is a supported stable target — never call it early/unstable. Overall app is beta, no warranty.
- **Updates:** in-app update both builds; SHA-256 verification; settings/sign-in preserved. Standalone can also re-run install command.
- **License:** MIT License from **b22** onward; b21 and earlier were CC0 1.0 Universal (already-granted CC0 cannot be revoked). Third-party components keep their licenses (OpenVR BSD-3, WebView2, Noto Sans CJK JP OFL 1.1) — see THIRD-PARTY-NOTICES.md.
- **Avatar detection:** never reject by color count alone; default/low-color avatars must be detected. (Internal rule; mention only if relevant.)
- Japanese UI uses embedded Noto-based font; unsupported glyphs (emoji) show as □. English UI uses same Noto base since b20.
- Bug reports: version, platform, repro steps, log file. Log may contain Muse name and paths with user name; conversation text itself is not recorded.

## Style

- Bilingual release notes: Japanese first, `---`, English under `# <tag> (English)`. Notes cover changes/update only; installation stays in README.
- Do not claim device-unverified fixes are confirmed.
- Keep commands copyable, one at a time where user runs them.
