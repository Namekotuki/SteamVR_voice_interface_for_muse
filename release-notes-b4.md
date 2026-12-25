# b4

SteamVR Voice Interface for Muse ベータ版 b4 です。
通話中アバターのアニメーション表示（約10fps）、
手首パネルのアイコンがデフォルトに戻る問題の修正、
手首追従時に見ていない間パネルを隠す設定、
チャットログプレビューの条件整理と下端基準の
表示です。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b4.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b4.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **通話中アバターのアニメーション表示**:
  通話中、チャットログ横の大きな四角いアバターが
  約10fpsで動くようになりました。取得はページ内の
  再生中video／canvasを静止画より強く優先します
  （チャットログのオーバーレイのみ。手首パネル・
  設定UI・ダッシュボードタブアイコンは静止画の
  まま）。取得できない場合は静止画へ
  フォールバックし、ログが空の時は表示しません。
- **手首パネルのアイコンがデフォルトに戻る問題**:
  初期画面と名前取得後で同一ピクセルの取得は、
  繰り返し同一でもデフォルト疑いを解かず、
  キャッシュへも保存しないようにしました。
  ブラウザー再読み込み後は名前の再取得に合わせて
  アバターも取り直し、静止取得が疑わしい間は
  通話中の大きなアバターからアイコンを切り出して
  表示・保存する復旧経路も追加しました
  （初期アバターと同一／平坦なフレームは採用せず、
  次のフレームで再試行します。既に初期アバターが
  キャッシュに入っていても上書きされます）。
  設定画面「表示と入力」タブに「アバターを再取得する」
  ボタンも追加しました（押すと即時再スキャン／再取得し、
  通話中ならライブフレーム復旧も再武装します）。
- **パネルを見ていない時は非表示**（手首追従時のみ）:
  設定画面「表示と入力」タブに、オーバーレイが
  手首に追従している時だけ表示される
  「パネルを見ていない時は非表示」と
  「パネル表示感度」（0〜100%、既定50%、10%刻み）を
  追加しました。パネルの正面側にHMDがあり、かつ
  HMDがパネルの方を向いている時だけ表示します。
  判定にはヒステリシスと短い保持があり、境界で
  点滅しにくくしています。掴み移動中・レーザー
  照準中・ダッシュボード表示中は隠れません。
  HMD追従時はこの設定項目自体が表示されません。
- **プレビューはVR内ダッシュボードの時だけ**:
  チャットログ設定タブ表示中のプレビューは、
  SteamVRダッシュボードでVR内から見ている時だけ
  オーバーレイに適用されます。デスクトップ側の
  設定画面でチャットログタブを表示しても、
  オーバーレイは通常のチャットログのままです。
  デスクトップ側からの位置調整でもプレビューは
  出ません（VR内の掴みバー移動とダッシュボード
  からの調整では従来通り出ます）。
- **プレビュー中は自動で消えない**: プレビュー
  表示中は表示時間を消費せず、吹き出しが自動で
  消えなくなりました。全文表示／折りたたみの
  切り替えはプレビュー中も従来通り使えます。
- **チャットログは下端基準で上へ伸びる**:
  最大表示件数（3／5／8件）を変更した際、下の
  部分を基準にして上へ表示が増えるようにしました
  （ドッキング／分離の両方）。

## アップデートについて

- **b1〜b3からはアプリ内アップデートでb4へ
  更新できます。** 設定ファイルとログイン
  （プロファイル）はそのまま引き継がれます。
- **a49以前から更新する場合は、b1以降のzipを
  一度手動でダウンロードして入れ替えて
  ください。** a49以前のアプリは b〇〇 表記の
  バージョンを解釈できないため、アプリ内
  アップデートでは検出できません。
- 旧設定ファイルはそのまま読めます
  （`panel_hide_when_not_looking` が無ければオフ、
  `panel_look_sensitivity` が無ければ50）。

## 注意

- 本アプリはベータ版であり、動作は保証されません。
  不具合が発生した際は自己責任となります。
  本アプリの使用によって生じた損害等について、
  開発者・配布者は責任を負いません。
- Firefoxは未対応です（接続方法で選択すると
  未対応表示となり起動しません）。
- アバターと名前の取得はWeb版Museページの
  表示に依存します。環境により汎用表示のまま
  になる場合があります。その場合は設定画面の
  診断表示と `muse-voice.log` のアバター関連
  ログ（`SUSPECT-DEFAULT`／`avatar verify`／
  `live avatar capturing`）を確認してください。
- このプロジェクトは、MetaのパーソナルAI
  エージェント Museが全て作っています。

---

# b4 (English)

SteamVR Voice Interface for Muse beta b4.
Animated in-call avatar display (about 10 fps), a fix for the wrist panel icon reverting to default, a setting to hide the panel while not looking at it during wrist following, and chat log preview condition cleanup with bottom-anchored display.

## Download

- `steamvr-voice-interface-for-muse-win64-b4.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b4.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Animated in-call avatar**: During a call, the large square avatar beside the chat log now moves at about 10 fps. Fetching strongly prefers a playing video/canvas in the page over still images (chat log overlay only; wrist panel, settings UI, and dashboard tab icon remain still images). If it cannot be fetched, it falls back to a still image, and it is not shown when the log is empty.
- **Wrist panel icon reverting to default**: A fetch with identical pixels on the initial screen and after name acquisition no longer clears the default suspicion even if repeatedly identical, and is not saved to cache. After a browser reload, the avatar is refetched along with the name, and while the still fetch is suspect, a recovery path crops an icon from the large in-call avatar for display and saving (frames identical to the initial avatar or flat frames are not adopted; it retries on the next frame. Even if the initial avatar is already in cache, it is overwritten). A "Re-fetch avatar" button was also added to the "Display & Input" settings tab (pressing it rescans/refetches immediately and, during a call, re-arms live-frame recovery).
- **Hide panel when not looking** (wrist following only): The "Display & Input" settings tab gained "Hide panel when not looking" and "Panel display sensitivity" (0–100%, default 50%, 10% steps), shown only while the overlay follows a wrist. The panel is shown only when the HMD is on the front side of the panel and facing it. Detection has hysteresis and a short hold to reduce flicker at the boundary. It does not hide while grab-moving, laser-aiming, or while the dashboard is shown. While following the HMD, this setting itself is not shown.
- **Preview only in the VR dashboard**: The preview while the chat log settings tab is shown applies to the overlay only when viewed from inside VR in the SteamVR dashboard. Showing the chat log tab in the desktop settings screen leaves the overlay as the normal chat log. Position adjustment from the desktop side also shows no preview (VR grab-bar movement and dashboard adjustment still show it as before).
- **Preview does not auto-hide**: While the preview is shown, display time is not consumed and bubbles no longer disappear automatically. Full-display/fold switching works during preview as before.
- **Chat log grows upward from the bottom**: When the maximum display count (3/5/8) changes, display grows upward from the bottom part as the anchor (both docked and separated).

## Updating

- **From b1–b3, in-app update can update to b4.** The config file and sign-in (profile) are carried over as-is.
- **When updating from a49 or earlier, manually download a b1-or-later zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so in-app update cannot detect it.
- Old config files can be read as-is (off if `panel_hide_when_not_looking` is absent, 50 if `panel_look_sensitivity` is absent).

## Notes

- This app is a beta; operation is not guaranteed. Any problems are at your own risk. The developer/distributor is not liable for damages arising from use of this app.
- Firefox is not supported (selecting it as the connection method shows not-supported and does not launch).
- Avatar and name fetching depend on the web Muse page display and may remain generic depending on the environment. In that case, check the settings diagnostic display and the avatar-related logs in `muse-voice.log` (`SUSPECT-DEFAULT` / `avatar verify` / `live avatar capturing`).
- This project is built entirely by Muse, Meta's personal AI agent.
