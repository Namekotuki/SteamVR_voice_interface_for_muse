# a49

チャットログ表示の調整、アプリのアイコン設定、アバター／名前の取得修正、アップデートの後片付けです。

## 主な変更

- チャットログの自分の吹き出しから「あなた／YOU」の名前行をなくしました（青い枠で自分の発言だと分かります）。Muse側の名前表示は従来通りです
- チャットログの位置を調整しているとき（設定画面のXYZ＋回転の＋／−、リセット、ドッキング／分離や追従先の切替、分離時の掴みバーでのドラッグ）は、実際のチャットログに設定画面プレビューと同じテスト文章を表示します。調整を止めて数秒後に通常表示へ戻ります
- アプリのアイコンを設定しました。汎用Museマーク（ティール色のリング＋音声波形のような「M」＋琥珀色の点）が、Windowsのexeアイコン（エクスプローラー／タスクバー）、設定画面ウィンドウ、タスクトレイ、SteamVRダッシュボードのタブに表示されます。アバターが取得できている間は、ダッシュボードタブ等は従来通りアバター画像を優先します
- 名前の取得を修正しました。ページタイトルが「チャット — <名前> (<Name>)」／「Chat — <name>」形式のとき、末尾側を名前として拾います（括弧内は落とし、括弧の前を表示名にします）。判定結果はタイトルと一緒にログへ出ます
- アバターの取得を強化しました。ページが使える状態になった直後とログイン完了直後に即座に再スキャンします。一度取得できたアバターは `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\avatar-cache.rgba` に保存され、次回起動時から即座に表示されます（新しい取得結果で上書き。壊れたキャッシュは無視します）。候補の診断ログも拡充しました（画像の大きさ・減点理由、avatar系要素の有無と除外理由）
- アップデートの後片付けを追加しました。ダウンロードzip、展開用フォルダ、旧ファイルのバックアップ（`.update-old` 等）は、新バージョンの起動時に自動で削除されます。対象はアプリ自身が作る既知の命名パターンのものだけで、まだ適用していない新しいアップデートや無関係なファイルは残します

## 注意・未対応

- Firefoxは選択肢にありますが、現時点では未対応です。選択すると未対応である旨を表示し、起動しません。外部ブラウザーを使う場合はEdge／Chrome、または内蔵ブラウザーを選んでください。
- 連携したMuseのアバター画像と固有名は、ページから取得できれば反映され、取得できない間は再取得を試み続けます。ページ表示に依存するため、環境により汎用マーク・「MUSE」表示のままの場合があります。その場合は設定ファイルの `browser_avatar_selector` / `display_name` で明示指定できます。アバターは静止画で、リアルタイム更新はしません。
- 旧設定ファイルはそのまま読めます（新キーはありません）。

## アップデートについて

- a20以降からは、設定画面の更新確認でアプリ内アップデートができます。
- a19以前からはアプリ内アップデートできないため、このzipを手動で展開して一度入れ替えてください。

## 添付ファイル

- `steamvr-voice-interface-for-muse-win64-a49.zip`（Windows x64実行用）
- `steamvr-voice-interface-for-muse-win64-a49.zip.sha256`（SHA-256照合用）

SHA-256: `e66be843f14553ea4a8f03a0a77863dbd1f5931095d4533e16678c071c2d924f`

このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# a49 (English)

Chat log display adjustments, app icon, avatar/name fetching fixes, and update cleanup.

## Main changes

- Removed the "You / YOU" name line from your own chat log bubbles (the blue frame identifies your messages). The Muse-side name display is unchanged
- While adjusting the chat log position (XYZ + rotation +/− and reset in settings, docking/separated and follow-target switching, dragging the separated grab bar), the actual chat log shows the same test text as the settings preview. A few seconds after adjustment stops, it returns to normal display
- Set the app icon. The generic Muse mark (teal ring + an "M" like a voice waveform + amber dot) appears as the Windows exe icon (Explorer/taskbar), in the settings window, task tray, and SteamVR dashboard tab. While an avatar has been fetched, the dashboard tab and similar places still prefer the avatar image
- Fixed name fetching. When the page title is in the form "チャット — <名前> (<Name>)" / "Chat — <name>", the trailing part is taken as the name (the parenthesized part is dropped and the part before it is used as the display name). The result is logged together with the title
- Strengthened avatar fetching. It rescans immediately when the page becomes usable and right after sign-in completes. A fetched avatar is saved to `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\avatar-cache.rgba` and shown immediately from the next launch (overwritten by newer results; a broken cache is ignored). Candidate diagnostic logs were also expanded (image size, deduction reasons, presence of avatar-like elements and exclusion reasons)
- Added update cleanup. The downloaded zip, extraction folder, and old-file backups (`.update-old`, etc.) are deleted automatically when the new version starts. Only known naming patterns created by the app itself are targeted; not-yet-applied new updates and unrelated files are kept

## Notes / not supported

- Firefox appears as a choice but is not supported yet. Selecting it shows a not-supported message and does not launch. For an external browser, choose Edge/Chrome, or use the embedded browser.
- The connected Muse's avatar image and proper name are reflected if they can be fetched from the page; until then, fetching keeps being retried. Because this depends on page display, the generic mark and "MUSE" may remain depending on the environment. In that case, specify them explicitly with `browser_avatar_selector` / `display_name` in the config file. The avatar is a still image and is not updated in real time.
- Old config files can be read as-is (no new keys).

## Updating

- From a20 or later, in-app update is available via the update check in the settings screen.
- From a19 or earlier, in-app update is not available; manually extract this zip and replace the old version once.

## Attachments

- `steamvr-voice-interface-for-muse-win64-a49.zip` (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-a49.zip.sha256` (SHA-256 checksum)

SHA-256: `e66be843f14553ea4a8f03a0a77863dbd1f5931095d4533e16678c071c2d924f`

This project is built entirely by Muse, Meta's personal AI agent.
