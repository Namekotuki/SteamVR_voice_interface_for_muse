# b1

ベータ版の開始です。バージョン表記が a〇〇（アルファ版 a1〜a49）から b〇〇（ベータ版）に変わり、数字は1から始まります。アバター取得タイミングの修正、ミュート操作の削除、チャットログ全文表示のトグル化、チャットログ設定タブ表示中のプレビュー常時表示です。

## 主な変更

- アバター取得タイミングを修正しました。初期画面（タイトルがまだ「Muse」の段階）で取得したアバターはデフォルトアバターの可能性があるため仮取得とし、キャッシュへ保存しません。チャット画面に切り替わり名前が取れた時点で再スキャンして取り直し、その結果を表示とキャッシュ（`avatar-cache.rgba`）へ反映します。ログには取得段階（`stage=early`／`stage=named`）が出ます
- 十字キー下（Touch：左X、Knuckles：左A）のミュート切り替え操作をなくしました。アクション定義・既定バインド・関連コードも削除しています。話すボタンの長押し／トグルによるミュート解除・維持（通話開始時はミュート、話す間だけ解除、離すとミュート）は従来通りです。旧バインドや旧設定キー `toggle_mute_hotkey` が残っていても起動に影響しません
- チャットログ全文表示ボタンをトグル化しました。押すと折りたたまれたログが全文表示になり、もう一度押すと折りたたみに戻ります
- チャットログの設定タブを表示している間は、実際のチャットログにプレビューのテスト文章を常に表示し、新しい発言で上書きしません。タブを離れる／設定画面を閉じると通常表示に戻ります。プレビューの文章には、折りたたみ（3行超）が確認できる少し長い文章を追加しました

## 注意・未対応

- **a49以前から更新する場合は、このb1のzipを一度手動でダウンロードして入れ替えてください。** a49以前のアプリは b〇〇 表記のバージョンを解釈できないため、a49→b1 はアプリ内アップデートでは検出できません。b1以降（b2、b10…）はアプリ内アップデートが再び使えます。設定ファイルとログイン（プロファイル）はそのまま引き継がれます。
- Firefoxは選択肢にありますが、現時点では未対応です。選択すると未対応である旨を表示し、起動しません。外部ブラウザーを使う場合はEdge／Chrome、または内蔵ブラウザーを選んでください。
- 連携したMuseのアバター画像と固有名は、ページから取得できれば反映され、取得できない間は再取得を試み続けます。ページ表示に依存するため、環境により汎用マーク・「MUSE」表示のままの場合があります。その場合は設定ファイルの `browser_avatar_selector` / `display_name` で明示指定できます。アバターは静止画で、リアルタイム更新はしません。
- 旧設定ファイルはそのまま読めます（新キーはありません）。

## 添付ファイル

- `steamvr-voice-interface-for-muse-win64-b1.zip`（Windows x64実行用）
- `steamvr-voice-interface-for-muse-win64-b1.zip.sha256`（SHA-256照合用）

SHA-256: `20bc6828bf269649ee8fe1e8a624a4c37b24633931f68a71848cf39011353eb2`

このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# b1 (English)

The beta begins. Version notation changes from a○○ (alpha a1–a49) to b○○ (beta), with numbering restarting at 1. Avatar fetch timing fix, removal of a mute operation, chat log full-display toggle, and always-on preview while the chat log settings tab is shown.

## Main changes

- Fixed avatar fetch timing. An avatar fetched on the initial screen (while the title is still "Muse") may be the default avatar, so it is treated as provisional and not saved to cache. When the chat screen appears and the name is obtained, it rescans and applies that result to the display and cache (`avatar-cache.rgba`). The fetch stage (`stage=early` / `stage=named`) appears in the log
- Removed the D-pad down (Touch: left X, Knuckles: left A) mute toggle operation, including its action definition, default bindings, and related code. Mute release/hold via the talk button hold/toggle (muted at call start, unmuted only while talking, muted again on release) is unchanged. Leftover old bindings or the old config key `toggle_mute_hotkey` do not affect startup
- The chat log full-display button is now a toggle. Pressing it expands folded logs to full text; pressing again returns to folded
- While the chat log settings tab is shown, the actual chat log always shows the preview test text and is not overwritten by new messages. Leaving the tab or closing settings returns to normal display. The preview text now includes a slightly longer message so folding (over 3 lines) can be checked

## Notes / not supported

- **When updating from a49 or earlier, manually download this b1 zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so a49→b1 cannot be detected by in-app update. From b1 onward (b2, b10, …), in-app update works again. The config file and sign-in (profile) are carried over as-is.
- Firefox appears as a choice but is not supported yet. Selecting it shows a not-supported message and does not launch. For an external browser, choose Edge/Chrome, or use the embedded browser.
- The connected Muse's avatar image and proper name are reflected if they can be fetched from the page; until then, fetching keeps being retried. Because this depends on page display, the generic mark and "MUSE" may remain depending on the environment. In that case, specify them explicitly with `browser_avatar_selector` / `display_name` in the config file. The avatar is a still image and is not updated in real time.
- Old config files can be read as-is (no new keys).

## Attachments

- `steamvr-voice-interface-for-muse-win64-b1.zip` (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b1.zip.sha256` (SHA-256 checksum)

SHA-256: `20bc6828bf269649ee8fe1e8a624a4c37b24633931f68a71848cf39011353eb2`

This project is built entirely by Muse, Meta's personal AI agent.
