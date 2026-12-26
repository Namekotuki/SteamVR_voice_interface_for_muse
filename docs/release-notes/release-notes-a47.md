# a47

a45公開後の変更（a46〜a47）をまとめて公開します。

## 主な変更

- チャットログの発言者判定を改善し、ユーザーの発言は青枠＋「あなた」で表示。判定できない発言は中立表示（a46）
- チャットログのポップアップ表示・消滅・移動を約60fpsで滑らかに（a46）
- 設定画面のタブを「通話／表示と入力／チャットログ／ブラウザー／その他」に再編（a47）
- ボタン入力はSteamVR Inputのアクション方式のみにし、レガシー方式を削除
- 独自レーザーポインターは常時オンにし、オン／オフ設定を削除。「レーザーポインターの角度変更」として調整可能
- グローバル入力はオフ固定とし、設定項目を削除（ゲーム側のボタンに影響しにくくするため）
- 「SteamVRバインド設定を開く」ボタンからバインド画面を直接開ける
- 通話タブは「通話状態を起動／通話状態を終了」の操作に整理し、ミュートボタンを削除
- デバッグ用コンソールウィンドウを削除。ログは `muse-voice.log` に出力。終了はタスクトレイ右クリックから
- 「使用するブラウザー」は外部ブラウザー選択時のみ表示。Windows版の選択肢は自動選択／Firefox／Chrome／Edge
- その他タブに「デスクトップに設定画面を表示」を自動起動とは別項目として表示
- 「オーバーレイウィンドウの追従先」に左手／右手／HMDを選択可能。HMDに追従中はパネルの直接操作が無効になります
- パネル位置を設定画面からXYZ移動（1cm刻み）と回転（2°刻み）の6項目で調整可能
- チャットログ設定を専用タブに集約し、プレビュー文章をテスト用文章に変更
- 通話開始時の二重クリック防止ガードを追加

## 注意・未対応

- Firefoxは選択肢にありますが、現時点では未対応です。選択すると未対応である旨を表示し、起動しません。外部ブラウザーを使う場合はEdge／Chrome、または内蔵ブラウザーを選んでください。
- 連携したMuseのアバター画像は、環境により取得できる場合があります。
- 連携したMuseの固有名の読み込みは未実装で、今後実装予定です。表示名は汎用的な「MUSE」のままです。
- 旧設定ファイルの `input_mode` / `button_input_mode` / `own_laser` 等のキーは無視されます。Windowsで `browser_kind = chromium` が残っている場合は自動選択にフォールバックします。

## アップデートについて

- a20以降からは、設定画面の更新確認でアプリ内アップデートができます。
- a19以前からはアプリ内アップデートできないため、このzipを手動で展開して一度入れ替えてください。

## 添付ファイル

- `steamvr-voice-interface-for-muse-win64-a47.zip`（Windows x64実行用）
- `steamvr-voice-interface-for-muse-win64-a47.zip.sha256`（SHA-256照合用）

このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# a47 (English)

This release combines the changes since a45 (a46–a47).

## Main changes

- Improved chat log speaker detection: your messages are shown with a blue frame and "You"; undetectable speakers get a neutral display (a46)
- Chat log popup appearance, disappearance, and movement are smooth at about 60 fps (a46)
- Settings tabs reorganized into "Call / Display & Input / Chat Log / Browser / Other" (a47)
- Button input now uses SteamVR Input actions only; the legacy method was removed
- The custom laser pointer is always on and its on/off setting was removed. It can be adjusted as "laser pointer angle"
- Global input is fixed off and its setting was removed (to avoid affecting game buttons)
- The "Open SteamVR binding settings" button opens the binding screen directly
- The Call tab is organized around start/end call operations, and the mute button was removed
- Removed the debug console window. Logs go to `muse-voice.log`. Quit from the task tray right-click menu
- "Browser to use" is shown only when an external browser is selected. Windows choices are Auto / Firefox / Chrome / Edge
- The Other tab shows "Show settings screen on desktop" as a separate item from auto-start
- "Overlay window follow target" can be left hand / right hand / HMD. While following the HMD, direct panel operation is disabled
- Panel position can be adjusted from the settings screen in 6 items: XYZ movement (1 cm steps) and rotation (2° steps)
- Chat log settings are collected in a dedicated tab, and the preview text is now test text
- Added a double-click guard when starting a call

## Notes / not supported

- Firefox appears as a choice but is not supported yet. Selecting it shows a not-supported message and does not launch. For an external browser, choose Edge/Chrome, or use the embedded browser.
- The connected Muse's avatar image may be fetched depending on the environment.
- Loading the connected Muse's proper name is not implemented yet and is planned for later. The display name remains the generic "MUSE".
- Old config keys such as `input_mode`, `button_input_mode`, and `own_laser` are ignored. If `browser_kind = chromium` remains on Windows, it falls back to auto selection.

## Updating

- From a20 or later, in-app update is available via the update check in the settings screen.
- From a19 or earlier, in-app update is not available; manually extract this zip and replace the old version once.

## Attachments

- `steamvr-voice-interface-for-muse-win64-a47.zip` (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-a47.zip.sha256` (SHA-256 checksum)

This project is built entirely by Muse, Meta's personal AI agent.
