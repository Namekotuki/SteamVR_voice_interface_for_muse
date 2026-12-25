# b2（ベータ版）

タグ／タイトル：`b2`（Latest）
添付：`steamvr-voice-interface-for-muse-win64-b2.zip` と
`steamvr-voice-interface-for-muse-win64-b2.zip.sha256`

SHA-256:
`26dd27c24d4e81ba230f73a8986ac3ac74fb3fe1ef3d9b6d3cb2a898022fd1b8  steamvr-voice-interface-for-muse-win64-b2.zip`

## 変更内容

- **通話音量の調節**：設定画面「通話」タブに
  「通話音量（0〜100%）」の −／＋ ボタン（5%刻み）と
  バーを追加しました。Web版Museの通話音声の音量を
  調整し、設定として保存・復元されます。0%の間は
  出力ミュートの自動解除も行いません。
- **アップのアバターを優先**：アバター取得時、画面上部の
  顔寄り（アップ）の画像を全身像より優先して採用
  します。表示中のクロップも反映します。取得できない
  場合は従来候補・汎用マークへフォールバックします。
- **通話中はチャットログ左のアバターが動く**：分離
  チャットログの左隣アバターは、通話中は通話画面の
  動いているアバターを表示します（チャットログの
  オーバーレイのみ。手首パネル・設定UI・タブアイコンは
  静止画のまま）。取得できない場合は静止画へ
  フォールバックします。チャットログに何も表示されて
  いない時は左のアバターも表示しません。
- **「自分：」表示の削除**：自分の発言の前に付く
  「自分：」等の話者ラベルを取り除きます。あわせて
  チャットログの日本語メッセージ末尾の1文字が欠ける
  不具合を直しました。
- **リリース日時ベースの最新版判定**：アプリ内
  アップデートは、バージョン表記の比較に加えて
  GitHubリリースの公開日時でも新しさを判定します。
  将来ベータ表記が取れて表記が変わっても、b2以降の
  アプリは新しいリリースを検出できます。

## 注意

- **a49以前から更新する場合は、b1以降のzipを一度手動で
  ダウンロードして入れ替えてください。** a49以前の
  アプリは b〇〇 表記のバージョンを解釈できないため、
  アプリ内アップデートでは検出できません。b1からは
  アプリ内アップデートでb2へ更新できます。
- 設定ファイルとログイン（プロファイル）はそのまま
  引き継がれます。旧設定ファイルはそのまま読めます
  （新しい音量設定は、無ければ100%で始まります）。
- Firefoxは未対応です（選択すると未対応と表示され、
  起動しません）。外部ブラウザーはChrome／Edge等の
  Chromium系を使ってください。
- アバターと名前の取得はWeb版Museのページ表示に
  依存します。環境により汎用マーク・「MUSE」表示の
  ままの場合や、動くアバターが取得できず静止画表示に
  なる場合があります。
- 未署名バイナリのため、初回実行時にWindows
  SmartScreenの警告が出る場合があります。
  「詳細情報」→「実行」で起動できます。

## 実機確認ポイント

- 通話タブの音量 −／＋ で実際の通話音量が変わるか
  （0%で無音になるか、再起動後も保持されるか）
- アバターがアップの画像になるか
- 通話中のチャットログ左アバターが動き、通話終了で
  静止画に戻るか。ログが空の時に左アバターが出ないか
- チャットログの「自分：」が消えたか
- b1からアプリ内アップデートでb2を検出・適用できるか
- 通話開始・終了、長押し／トグル、レーザー、音声が
  従来通りか

---

# b2 (beta) (English)

Tag/title: `b2` (Latest)
Attachments: `steamvr-voice-interface-for-muse-win64-b2.zip` and
`steamvr-voice-interface-for-muse-win64-b2.zip.sha256`

SHA-256:
`26dd27c24d4e81ba230f73a8986ac3ac74fb3fe1ef3d9b6d3cb2a898022fd1b8  steamvr-voice-interface-for-muse-win64-b2.zip`

## Changes

- **Call volume adjustment**: Added "Call volume (0–100%)" −/+ buttons (5% steps) and a bar to the "Call" settings tab. It adjusts the web Muse call audio volume and is saved/restored as a setting. At 0%, output mute is not auto-released either.
- **Close-up avatar preferred**: When fetching the avatar, the face close-up image at the top of the screen is preferred over a full-body image, reflecting the displayed crop. If it cannot be fetched, it falls back to previous candidates or the generic mark.
- **Chat log side avatar moves during calls**: The avatar next to the separated chat log shows the moving avatar from the call screen during a call (chat log overlay only; wrist panel, settings UI, and tab icon remain still images). If it cannot be fetched, it falls back to a still image. When the chat log shows nothing, the side avatar is not shown either.
- **Removed the "自分：" label**: Speaker labels such as "自分：" before your messages are removed. Also fixed the last character of Japanese chat log messages being cut off.
- **Release-date-based latest-version detection**: In-app update now judges newness by GitHub release publication date in addition to version notation comparison. Even if beta notation is dropped and the notation changes in the future, apps from b2 onward can detect new releases.

## Notes

- **When updating from a49 or earlier, manually download a b1-or-later zip and replace the old version once.** Apps at a49 or earlier cannot interpret b○○ version notation, so in-app update cannot detect it. From b1, in-app update can update to b2.
- The config file and sign-in (profile) are carried over as-is. Old config files can be read as-is (the new volume setting starts at 100% if absent).
- Firefox is not supported (selecting it shows not-supported and does not launch). For an external browser, use a Chromium-based browser such as Chrome/Edge.
- Avatar and name fetching depend on the web Muse page display. Depending on the environment, the generic mark / "MUSE" may remain, or the moving avatar may not be fetched and a still image shown instead.
- Because the binary is unsigned, Windows SmartScreen may warn on first run. It can be launched via "More info" → "Run anyway".

## Device check points

- Does the Call tab volume −/+ change the actual call volume (silent at 0%, kept after restart)?
- Does the avatar become a close-up image?
- Does the chat log side avatar move during a call and return to a still image after the call? Is it hidden when the log is empty?
- Is "自分：" gone from the chat log?
- Can in-app update from b1 detect and apply b2?
- Are call start/end, hold/toggle, laser, and audio as before?
