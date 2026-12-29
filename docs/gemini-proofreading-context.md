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

- チャット切り替え用小パネルは「ドックパネル」と略さず、「操作パネルへのドッキング」「操作パネルにドッキングしたチャット切り替えパネル」と書く。チャットログのドッキング表示とは区別する。

## Exact SteamVR action names (assets/input/actions.json localization)

Use these exact names in bindings tables; do not paraphrase (e.g. not 発話 / 会話の開始／終了 / レーザークリック / 既定位置にリセット).

| Action | Japanese | English | Default |
|---|---|---|---|
| push_to_talk | マイクのミュート切り替え | Toggle microphone mute | Frame: left bumper; Touch/Index: left grip |
| toggle_conversation | 通話の開始／終了 | Start / end conversation | Frame: left D-pad up; Touch: left Y; Index: left B |
| expand_chat_log | チャットログの全文表示／折りたたみ切り替え | Toggle chat log full text / fold | Frame: left D-pad right; Touch/Index: right stick click |
| reset_placement | パネル位置を既定に戻す | Reset panel position to default | Frame: left D-pad left; Touch/Index: left stick click |
| pointer_click | パネルを押す（独自レーザー） | Click panel (own laser) | Left/right trigger (all) |
| grab_panel | パネルを掴む（長押し、グリップバーをポイント） | Grab panel (hold, point at grip bar) | Frame: left/right grip; Touch/Index: right grip |
| grab_distance | 掴んだパネルの距離調整（スティック） | Push/pull grabbed panel (stick) | Right stick up/down (all) |
| chat_list_scroll | チャット一覧をスクロール（スティック、ダッシュボード） | Scroll chat list (stick, dashboard) | Left/right stick up/down (all) |
| chat_candidate_next | チャット候補を次へ | Next chat candidate | Unbound by default |
| chat_candidate_previous | チャット候補を前へ | Previous chat candidate | Unbound by default |
| chat_switch_confirm | 選択中のチャットへ切り替え | Switch to selected chat | Unbound by default |
| pointer_grip | パネルを押す／つかむ（旧・任意） | Click / grab panel (legacy, optional) | Unbound by default |

## Exact settings / panel labels (src/i18n.cpp)

- Speaker indicator examples: JP 「待機中」「（名前）が発言中」「（名前）が思考中」「あなたが発言中」; EN STANDBY / "<name> IS SPEAKING" / "<name> IS THINKING" / "YOU ARE SPEAKING". Do not paraphrase as 話しています／考えています.
- Panel reset button: JP 「リセット」, EN "RESET" (not RESET in Japanese text).
- Chat-log placement labels: JP 「チャットログの表示方法」「パネルにドッキング」「分離」; EN "CHAT LOG PLACEMENT" / "DOCKED" / "SEPARATED". This is distinct from docking the chat-switching panel to the operation panel.
- Windows connection controls are two separate choices: connection method (内蔵ブラウザー／外部ブラウザー; embedded/external browser) and, only for external, browser to use (自動選択／Chrome／Edge; Auto/Chrome/Edge). Do not merge them into one "connection method (Auto/Chrome/Edge)".
- Standalone Call tab shows static 「Chromium（システムのブラウザー）」 / "Chromium (system browser)"; there is no browser choice.
- Browser tab buttons: JP 「ブラウザーを再起動」, embedded connection shows 「内蔵を表示」; EN "RELAUNCH BROWSER" / "SHOW EMBEDDED" (not "Restart browser"). Windows also: 再読み込み／別ウィンドウ／タブに戻す／デスクトップ設定画面を開く (RELOAD / SEPARATE / BACK TO TAB / OPEN DESKTOP SETTINGS).
- Settings tabs JP: 通話／チャット一覧／表示と入力／チャットログ／ブラウザー／その他. EN: CALL / CHAT LIST / DISPLAY+INPUT / CHAT LOG / BROWSER / OTHER. Language buttons at top: ENGLISH／日本語.
- Chat Log tab includes 最大表示件数 (MAX ENTRIES SHOWN), 遅延追従 ON/OFF and 遅延追従の速さ (LAG FOLLOW / LAG FOLLOW SPEED), and チャットログのプレビュー (CHAT LOG PREVIEW — not a test-text input).
- Display+Input tab includes パネル表示感度 (PANEL VIEW SENSITIVITY) and ボタン割り当て（初期設定） (BUTTON BINDINGS (DEFAULT)).
- Call tab current-state box: いまの状態 with 通話／マイク／音声出力／現在のチャット (CURRENT STATE: CALL / MIC / AUDIO OUTPUT / CURRENT CHAT).
- Chat-switching dock controls in Call tab: パネル：表示／パネル：非表示, 左側／右側 (PANEL: SHOWN/HIDDEN, LEFT/RIGHT SIDE).

## Install / registration facts

- Standalone installer creates a `.desktop` launch entry; SteamVR dashboard program-list registration happens on first app launch, not by the installer itself. Do not say the installer registers it in the dashboard program list.
- Standalone uninstaller removes SteamVR registration (via `--unregister`, SteamVR running), install folder, and the `.desktop` launch entry; settings/login kept unless `--purge`.
- Log file is next to the executable (extract folder on Windows, `~/steamvr-voice-interface-for-muse/` standalone), previous run `muse-voice.prev.log`; if the exe folder is not writable it falls back to the per-user data folder.
