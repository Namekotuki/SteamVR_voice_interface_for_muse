# b6

SteamVR Voice Interface for Muse ベータ版 b6 です。
左手追従チャットログへ右手からレーザーが出ない問題の
修正と、設定画面の整理です。診断表示やヒントなどの
不要な表示を外し、言語設定を最上部へ移し、
ボタン割り当ての説明を接続中のコントローラーに
合わせて自動で切り替えるようにしました。更新がある
時は、設定画面右下のバージョン表示の左隣に
「更新があります」と表示されます。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b6.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b6.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **反対の手からのレーザー修正**:
  左手に追従しているチャットログに対して右手から
  操作用レーザーが出ず、掴みバーが表示されていても
  操作できない問題を直しました。左手パネル＋右手ログ、
  右手パネル＋左手ログの両方で、パネル側の手から
  分離チャットログの掴みバーや全文表示の矢印を
  操作できる想定です。HMD追従中のパネル直接操作が
  無効なのは従来通りです。
- **設定画面の整理**:
  チャットログタブの「CHAT: ...」診断表示、通話タブの
  「ヒント」、設定画面上部のバージョン表示（右下のみ
  残します）、「表示と入力」タブの入力診断表示を
  外しました。診断情報はログファイルへの出力を
  維持しています。
- **ボタン割り当て表示の自動切り替え**:
  「表示と入力」タブの「ボタン割り当て（初期設定）」の
  説明文が、接続中のコントローラー種別
  （Steam Frame／Oculus Touch／Index）に合わせて
  自動で切り替わるようになりました。判定できない
  場合は、誤ったボタン名を出さず汎用文言を表示します。
  「SteamVRバインド設定を開く」ボタンはボタン割り当て
  表示の下へ移動しました。
- **言語設定を最上部へ**:
  言語設定をタブより上の一番上の空きスペースへ
  移動し、どのタブでも見えて操作できるように
  しました（SteamVRダッシュボード／デスクトップ
  設定画面の両方）。
- **チャットログ設定の文言と展開**:
  「チャットログのポップアップ」を
  「チャットログの表示設定」に、表示オン／オフを
  「ログの表示」に、「左隣にアバターを表示」を
  「ログの左にアバターを表示」に変更しました。
  「ログの表示」がオフの時は、その下の設定項目と
  プレビューを非表示にし、オンの時だけ展開します。
  表示秒数の設定には「ログの表示時間」の見出しを
  付けました（値は「8秒」等）。
- **更新通知の表示**:
  起動時の更新確認で新しいバージョンが見つかった
  場合、設定画面右下のバージョン表示の左隣に
  「更新があります（新バージョン）」と表示されます
  （全タブ共通）。確認中・最新版・確認失敗時は
  表示されません。ダウンロードや適用は従来通り
  「その他」タブから行います。「その他」タブの
  更新ステータス行の日本語表示の途中切れも
  直しました。

## アップデートについて

- **b1〜b5からはアプリ内アップデートでb6へ
  更新できます。** 設定ファイルとログイン
  （プロファイル）はそのまま引き継がれます。
- **a49以前から更新する場合は、b1以降のzipを
  一度手動でダウンロードして入れ替えて
  ください。** a49以前のアプリは b〇〇 表記の
  バージョンを解釈できないため、アプリ内
  アップデートでは検出できません。
- 旧設定ファイルはそのまま読めます。

## 注意

- 本アプリはベータ版であり、動作は保証されません。
  不具合が発生した際は自己責任となります。
  本アプリの使用によって生じた損害等について、
  開発者・配布者は責任を負いません。
- Firefoxは未対応です（接続方法で選択すると
  未対応表示となり起動しません）。
- アバターと名前の取得はWeb版Museページの
  表示に依存します。環境により汎用表示のまま
  になる場合があります。
- このプロジェクトは、MetaのパーソナルAI
  エージェント Museが全て作っています。

---

# b6 (English)

SteamVR Voice Interface for Muse beta b6.
A fix for no laser coming from the right hand to a left-hand-following chat log, and settings screen cleanup. Unnecessary displays such as diagnostics and hints were removed, the language setting moved to the top, and button assignment explanations now switch automatically to match the connected controller. When an update is available, "Update available" is shown to the left of the version display at the bottom right of the settings screen.

## Download

- `steamvr-voice-interface-for-muse-win64-b6.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b6.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Laser fix from the opposite hand**: Fixed the operation laser not coming from the right hand to a chat log following the left hand, making it inoperable even though the grab bar was shown. In both left panel + right log and right panel + left log, the panel-side hand is expected to operate the separated chat log grab bar and full-display arrow. Direct panel operation while following the HMD remains disabled as before.
- **Settings screen cleanup**: Removed the "CHAT: ..." diagnostic display in the chat log tab, the "Hint" in the call tab, the version display at the top of the settings screen (bottom right only remains), and the input diagnostic display in the "Display & Input" tab. Diagnostic output to the log file is kept.
- **Automatic button assignment display switching**: The "Button assignments (default)" explanation in the "Display & Input" tab now switches automatically to match the connected controller type (Steam Frame / Oculus Touch / Index). If it cannot be determined, generic wording is shown instead of wrong button names. The "Open SteamVR binding settings" button moved below the button assignment display.
- **Language setting at the top**: The language setting moved to the empty space at the very top, above the tabs, so it is visible and operable on every tab (both SteamVR dashboard and desktop settings screen).
- **Chat log setting wording and expansion**: "Chat log popup" became "Chat log display settings", the show on/off became "Show log", and "Show avatar on the left" became "Show avatar to the left of the log". When "Show log" is off, the settings below it and the preview are hidden; they expand only when on. The display-seconds setting got a "Log display time" heading (values like "8 sec").
- **Update notification display**: When the startup update check finds a new version, "Update available (new version)" is shown to the left of the version display at the bottom right of the settings screen (all tabs). It is not shown while checking, when up to date, or when the check fails. Downloading and applying are done from the "Other" tab as before. Also fixed the Japanese update status line in the "Other" tab being cut off midway.

## Updating

- **From b1–b5, in-app update can update to b6.** The config file and sign-in (profile) are carried over as-is.
- **When updating from a49 or earlier, manually download a b1-or-later zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so in-app update cannot detect it.
- Old config files can be read as-is.

## Notes

- This app is a beta; operation is not guaranteed. Any problems are at your own risk. The developer/distributor is not liable for damages arising from use of this app.
- Firefox is not supported (selecting it as the connection method shows not-supported and does not launch).
- Avatar and name fetching depend on the web Muse page display and may remain generic depending on the environment.
- This project is built entirely by Muse, Meta's personal AI agent.
