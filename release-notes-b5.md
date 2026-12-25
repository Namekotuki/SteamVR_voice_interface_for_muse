# b5

SteamVR Voice Interface for Muse ベータ版 b5 です。
パネルの表示／非表示のフェード、パネル表示文の変更、
チャットログの取得漏れ・古いログの再表示の修正、
全文表示ボタンの常時オン化、反対の手から分離
チャットログへレーザーを当てる対応、チャットログの
遅延追従設定です。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b5.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b5.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **パネルの表示／非表示が滑らかに**:
  「パネルを見ていない時は非表示」（手首追従時のみ）で、
  パネルが約0.28秒かけてフェードイン／アウトする
  ようになりました。ドッキングしたチャットログも
  一緒にフェードします。掴み移動中・レーザー照準中・
  話すボタン保持中・ダッシュボード表示中・
  ドッキングプレビュー中は隠れない従来の挙動は
  そのままです。
- **パネル表示文**: パネルのタイトル下の文を
  日本語UI／英語UIとも「Voice Interface for Muse」に
  統一しました。
- **チャットログの取得漏れ・再表示を修正**:
  通話開始時や更新時に古いチャットログまでまとめて
  再表示される問題を直し、新しい発言だけが表示される
  ようにしました。同じ短い発言の繰り返しや、
  長い発言も取得できるようにしました。
  プレビュー条件・全文表示／折りたたみ・表示秒数・
  最大表示件数3／5／8は従来通りです。
- **全文表示ボタンは常にオン**: チャットログタブの
  オン／オフ設定項目を削除しました。無効にしたい
  場合はSteamVRのコントローラーバインドで
  `expand_chat_log` の割り当てを外してください。
- **反対の手からチャットログへレーザー**:
  パネルと分離チャットログが反対の手に追従している
  場合（左手パネル＋右手ログ、右手パネル＋左手ログの
  両方）でも、パネル側の手からチャットログへ
  レーザーを当てて、全文表示の矢印や掴みバーを
  操作できるようになりました。既定バインドに左手
  トリガーのクリックを追加しています。
  HMD追従中のパネル直接操作が無効なのは従来通りで、
  分離チャットログが手追従なら反対の手で操作できます。
- **チャットログの遅延追従**（分離時のみ）:
  チャットログタブに「遅延追従」（既定オン）と
  「遅延追従の速さ」（0〜100%、既定50%、10%刻み）を
  追加しました。頭（HMD）や手の動きに少し遅れて
  滑らかに追従します。速さを上げるほど遅れが小さく、
  下げるほどふわりと遅れます。ドッキング時は
  パネルと一体のため遅延しません。掴み移動中は
  手に直接追従し、離した位置から遅延追従に戻ります。

## アップデートについて

- **b1〜b4からはアプリ内アップデートでb5へ
  更新できます。** 設定ファイルとログイン
  （プロファイル）はそのまま引き継がれます。
- **a49以前から更新する場合は、b1以降のzipを
  一度手動でダウンロードして入れ替えて
  ください。** a49以前のアプリは b〇〇 表記の
  バージョンを解釈できないため、アプリ内
  アップデートでは検出できません。
- 旧設定ファイルはそのまま読めます
  （`chat_log_lag_follow` が無ければオン、
  `chat_log_lag_speed` が無ければ50。
  旧キー `chat_log_expand_button` は無視され、
  次の設定保存で削除されます）。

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

# b5 (English)

SteamVR Voice Interface for Muse beta b5.
Panel show/hide fading, panel text change, fixes for missed chat log fetching and old log re-display, always-on full-display button, laser operation of the separated chat log from the opposite hand, and chat log lag-follow settings.

## Download

- `steamvr-voice-interface-for-muse-win64-b5.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b5.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Smooth panel show/hide**: With "Hide panel when not looking" (wrist following only), the panel now fades in/out over about 0.28 seconds. The docked chat log fades together. The previous behavior of not hiding while grab-moving, laser-aiming, holding the talk button, while the dashboard is shown, or during docked preview is unchanged.
- **Panel text**: The text under the panel title is unified to "Voice Interface for Muse" in both Japanese and English UIs.
- **Fixed missed chat log fetching and re-display**: Fixed old chat logs being re-displayed together at call start or on update, so only new messages are shown. Repeated identical short messages and long messages can now be fetched too. Preview conditions, full-display/fold, display seconds, and maximum counts 3/5/8 are as before.
- **Full-display button always on**: Removed its on/off setting in the chat log tab. To disable it, unassign `expand_chat_log` in SteamVR controller bindings.
- **Laser to the chat log from the opposite hand**: Even when the panel and separated chat log follow opposite hands (left panel + right log, or right panel + left log), the panel-side hand can aim a laser at the chat log and operate the full-display arrow and grab bar. A left-hand trigger click was added to the default bindings. Direct panel operation while following the HMD remains disabled as before; if the separated chat log follows a hand, the opposite hand can operate it.
- **Chat log lag follow** (separated only): Added "Lag follow" (default on) and "Lag follow speed" (0–100%, default 50%, 10% steps) to the chat log tab. It follows head (HMD) and hand movement smoothly with a slight delay. Higher speed means less delay; lower speed means a softer, more delayed follow. When docked it is one with the panel, so there is no lag. While grab-moving it follows the hand directly, and returns to lag follow from the released position.

## Updating

- **From b1–b4, in-app update can update to b5.** The config file and sign-in (profile) are carried over as-is.
- **When updating from a49 or earlier, manually download a b1-or-later zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so in-app update cannot detect it.
- Old config files can be read as-is (on if `chat_log_lag_follow` is absent, 50 if `chat_log_lag_speed` is absent. The old key `chat_log_expand_button` is ignored and removed on the next settings save).

## Notes

- This app is a beta; operation is not guaranteed. Any problems are at your own risk. The developer/distributor is not liable for damages arising from use of this app.
- Firefox is not supported (selecting it as the connection method shows not-supported and does not launch).
- Avatar and name fetching depend on the web Muse page display and may remain generic depending on the environment.
- This project is built entirely by Muse, Meta's personal AI agent.
