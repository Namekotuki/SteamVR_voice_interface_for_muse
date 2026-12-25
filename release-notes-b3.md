# b3

SteamVR Voice Interface for Muse ベータ版 b3 です。
デフォルトアバターに戻ってしまう問題への再取得、
チャットログ最大表示件数の設定、通話中アバターの
大きな四角表示、音量バーの直接操作、
ダッシュボードを閉じた時のプレビュー解除です。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b3.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b3.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **デフォルトアバター判定と再取得**: 取得した
  アバターがデフォルト画像の疑いがある場合
  （default／placeholder 等の手がかり、平坦な汎用
  画像らしいピクセル、初期画面の取得と同一の
  ピクセル）、固定・キャッシュ保存せず定期的に
  再取得を試みます。候補URLが変わらなくても、
  ページ側で実アバターに差し替われば拾えます。
  キャッシュにデフォルトが入っていても、疑いの
  ない取得で上書きされます。判定理由は設定画面の
  診断表示（`AVATAR: SUSPECT-DEFAULT (...)`）と
  ログで分かります。非常に平坦な実アバターは
  疑い扱いになり得ますが、表示はされ、再検証を
  続けるだけです。
- **チャットログ最大表示件数**: 「チャットログ」
  タブで最大表示件数を3件／5件／8件から選べます
  （既定3件）。5件／8件ではポップアップの帯が
  高くなり、プレビューもその件数分のテスト
  吹き出しで確認できます。設定として保存・復元
  され、旧設定ファイルはそのまま読めます。
  全文表示中は消さない既存挙動は維持します。
- **通話中アバターは大きく四角く**: 通話中、
  チャットログ横のアバターは右側の通常アバター
  ではなく通話画面で大きく表示されたものを
  取得し、丸ではなく四角い大きな表示でほぼ
  全身を映します（チャットログのオーバーレイ
  のみ。手首パネル・設定UI・ダッシュボード
  タブアイコンは静止画のまま）。取得できない
  場合は静止画へフォールバックし、ログが空の
  時は表示しません。
- **音量バーを直接掴んで調節**: 「通話」タブの
  音量バー自体をクリック／ドラッグして
  0〜100%を調節できます（5%刻み、つまみ表示
  付き）。SteamVRダッシュボードとデスクトップ
  設定画面の両対応で、−／＋ ボタンも従来通り
  使えます。0%で出力ミュートを自動解除しない
  挙動は維持します。
- **ダッシュボードを閉じたら通常表示**:
  チャットログ設定タブ表示中でも、SteamVR
  ダッシュボードを閉じたら通常のチャットログ
  表示に戻ります。デスクトップ設定画面を最後に
  操作していた場合は、そちらが表示されている間
  プレビューを維持します。

## アップデートについて

- **b1／b2からはアプリ内アップデートでb3へ
  更新できます。** 設定ファイルとログイン
  （プロファイル）はそのまま引き継がれます。
- **a49以前から更新する場合は、b1以降のzipを
  一度手動でダウンロードして入れ替えて
  ください。** a49以前のアプリは b〇〇 表記の
  バージョンを解釈できないため、アプリ内
  アップデートでは検出できません。
- 旧設定ファイルはそのまま読めます
  （`chat_log_max_visible` が無ければ3件）。

## 注意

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

# b3 (English)

SteamVR Voice Interface for Muse beta b3.
Re-fetching for the avatar reverting to default, a chat log maximum display count setting, a large square in-call avatar, direct volume bar operation, and preview release when the dashboard closes.

## Download

- `steamvr-voice-interface-for-muse-win64-b3.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b3.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Default avatar detection and re-fetching**: If a fetched avatar is suspected to be the default image (clues such as default/placeholder, flat generic-looking pixels, or pixels identical to the initial-screen fetch), it is not fixed or cached, and re-fetching is retried periodically. Even if the candidate URL does not change, a later swap to the real avatar on the page can be picked up. Even if the cache contains the default, an unsuspected fetch overwrites it. The reason is shown in the settings diagnostic display (`AVATAR: SUSPECT-DEFAULT (...)`) and the log. A very flat real avatar may be treated as suspect, but it is still displayed and merely keeps being re-verified.
- **Chat log maximum display count**: In the "Chat Log" tab, choose 3 / 5 / 8 messages (default 3). At 5/8 the popup band is taller, and the preview shows that many test bubbles. Saved/restored as a setting; old config files can be read as-is. The existing behavior of not hiding during full display is kept.
- **Large square in-call avatar**: During a call, the avatar beside the chat log is fetched from the large display on the call screen rather than the regular avatar, and shown large and square, showing almost the full body (chat log overlay only; wrist panel, settings UI, and dashboard tab icon remain still images). If it cannot be fetched, it falls back to a still image, and it is not shown when the log is empty.
- **Drag the volume bar directly**: The volume bar in the "Call" tab itself can be clicked/dragged to adjust 0–100% (5% steps, with a knob). Works in both the SteamVR dashboard and desktop settings screen; the −/+ buttons also still work. The behavior of not auto-releasing output mute at 0% is kept.
- **Normal display when the dashboard closes**: Even while the chat log settings tab is shown, closing the SteamVR dashboard returns to normal chat log display. If the desktop settings screen was operated last, the preview is kept while it is shown.

## Updating

- **From b1/b2, in-app update can update to b3.** The config file and sign-in (profile) are carried over as-is.
- **When updating from a49 or earlier, manually download a b1-or-later zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so in-app update cannot detect it.
- Old config files can be read as-is (3 messages if `chat_log_max_visible` is absent).

## Notes

- Firefox is not supported (selecting it as the connection method shows not-supported and does not launch).
- Avatar and name fetching depend on the web Muse page display and may remain generic depending on the environment. In that case, check the settings diagnostic display and the avatar-related logs in `muse-voice.log` (`SUSPECT-DEFAULT` / `avatar verify` / `live avatar capturing`).
- This project is built entirely by Muse, Meta's personal AI agent.
