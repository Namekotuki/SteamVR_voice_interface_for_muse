# a48

終了ボタン、状態表示の正確化、パネル表示の見直し、チャットログの分離表示です。

## 主な変更

- 設定画面「その他」タブに「アプリを終了する」ボタンを追加。押すとタスクが完全に終了します（デスクトップ設定ウィンドウを非表示にするだけでは終了しません。トレイ右クリック→「終了」も従来通り使えます）
- 中央の状態表示「○○が思考中」は、ページ側に入力中・生成中の表示が見えた時だけ出るようにしました。通話中でも何も準備していない間は「待機中」です。判定できない場合は待機中が既定です（要素指定用に `browser_thinking_selector` も追加）
- アバター取得に失敗しても諦めず、間隔を空けて再取得を試み続けます。取得できたら手首パネル・設定UI・ダッシュボードタブアイコン・分離チャットログのアバター欄へ反映されます
- 固有名も再取得を試み続け、「○○と通話」等の日本語ボタン表記からも拾います。日本語の名前は日本語UIでそのまま表示されます
- HMD追従中のパネルは掴みバー・リセットを表示せず、左側が「待機中／通話中」、話す部分が「ミュート中／音声入力中」の状態表示になりました
- 手首追従中の話す部分は「ミュート解除／音声入力中」になりました。HMD／手首どちらも話す部分の右上に「長押し／トグル」の話し方バッジが出ます
- チャットログの表示方法に「パネルにドッキング」（従来）と「分離」を追加。分離時は左手／右手／HMDのどれかに追従し、手首追従時は下部のバーを掴んで移動できます。位置はXYZ＋回転の6項目で調整・保存・リセットできます
- 分離中はチャットログの左隣にMuseのアバターを表示するオン／オフ設定を追加（ドッキング中は設定自体が非表示）
- コントローラーのボタンで、表示中の折りたたまれたチャットログを全て全文表示できるようにしました（SteamVR Inputアクション `expand_chat_log`、バインド変更可能）。既定はSteam Frameが左十字キー右、Touch／Knucklesが右スティック押し込み。「チャットログ」タブでオン／オフできます

## 注意・未対応

- Firefoxは選択肢にありますが、現時点では未対応です。選択すると未対応である旨を表示し、起動しません。外部ブラウザーを使う場合はEdge／Chrome、または内蔵ブラウザーを選んでください。
- 連携したMuseのアバター画像と固有名は、ページから取得できれば反映され、取得できない間は再取得を試み続けます。ページ表示に依存するため、環境により汎用マーク・「MUSE」表示のままの場合があります。その場合は設定ファイルの `browser_avatar_selector` / `display_name` で明示指定できます。
- 旧設定ファイルはそのまま読めます（新キーが無ければドッキング等の既定値になります）。

## アップデートについて

- a20以降からは、設定画面の更新確認でアプリ内アップデートができます。
- a19以前からはアプリ内アップデートできないため、このzipを手動で展開して一度入れ替えてください。

## 添付ファイル

- `steamvr-voice-interface-for-muse-win64-a48.zip`（Windows x64実行用）
- `steamvr-voice-interface-for-muse-win64-a48.zip.sha256`（SHA-256照合用）

このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# a48 (English)

A quit button, more accurate status display, revised panel display, and separated chat log display.

## Main changes

- Added a "Quit app" button to the "Other" settings tab. Pressing it fully ends the task (hiding the desktop settings window does not quit; tray right-click → "Quit" also still works)
- The central "○○ is thinking" status now appears only when an input/generation indicator is visible on the page. Even during a call, it shows "Standby" while nothing is being prepared. If detection fails, standby is the default (`browser_thinking_selector` was also added for element selection)
- If avatar fetching fails, the app keeps retrying at intervals instead of giving up. Once fetched, it is reflected in the wrist panel, settings UI, dashboard tab icon, and the separated chat log avatar area
- The proper name is also retried, and is picked up from Japanese button labels such as "○○と通話". Japanese names are shown as-is in the Japanese UI
- While following the HMD, the panel shows no grab bar or reset; the left side shows "Standby / In call" and the talk area shows "Muted / Voice input active"
- While following the wrist, the talk area shows "Unmute / Voice input active". Both HMD and wrist modes show a "Hold / Toggle" talk-mode badge at the top right of the talk area
- Chat log display modes: "Docked to panel" (previous) and "Separated". When separated, it follows the left hand, right hand, or HMD, and while following a wrist it can be moved by grabbing the bottom bar. Position can be adjusted, saved, and reset with 6 items (XYZ + rotation)
- Added an on/off setting to show the Muse avatar next to the separated chat log (the setting itself is hidden while docked)
- A controller button can now expand all visible folded chat logs to full text (SteamVR Input action `expand_chat_log`, rebindable). Defaults: left D-pad right on Steam Frame, right stick click on Touch/Knuckles. Can be toggled in the "Chat Log" tab

## Notes / not supported

- Firefox appears as a choice but is not supported yet. Selecting it shows a not-supported message and does not launch. For an external browser, choose Edge/Chrome, or use the embedded browser.
- The connected Muse's avatar image and proper name are reflected if they can be fetched from the page; until then, fetching keeps being retried. Because this depends on page display, the generic mark and "MUSE" may remain depending on the environment. In that case, specify them explicitly with `browser_avatar_selector` / `display_name` in the config file.
- Old config files can be read as-is (missing new keys fall back to defaults such as docking).

## Updating

- From a20 or later, in-app update is available via the update check in the settings screen.
- From a19 or earlier, in-app update is not available; manually extract this zip and replace the old version once.

## Attachments

- `steamvr-voice-interface-for-muse-win64-a48.zip` (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-a48.zip.sha256` (SHA-256 checksum)

This project is built entirely by Muse, Meta's personal AI agent.
