# GitHub経由アップデート（a15/a16、a18改名対応）設計・運用メモ

## 結論：できる。ただしアカウント連携が必要なのは「公開する側」だけ

- **アプリ利用者側（アップデートを受け取る側）にGitHubアカウント連携は不要**です。
  公開リポジトリのGitHub Releasesは、認証なしで
  `GET https://api.github.com/repos/{owner}/{repo}/releases/latest`
  を読め、zipアセットもHTTPSでそのままダウンロードできます。
  アプリ内にトークンを埋め込む必要はありません。
- **クレイア側（私）にGitHub連携が必要なのは公開作業**です：
  リポジトリ作成、コードのpush、リリース（タグ＋zip＋SHA-256）の公開。
  連携をいただければ、この一連を私が代行できます。
- **プライベートリポジトリは配布に不向き**です。非公開リポジトリの
  リリースを読むにはトークンが必要で、アプリに埋め込んだトークンは
  抽出・悪用され得るため、このアプリでは対応しません。
  公開リポジトリ前提です（ソースも公開される点はご了承ください）。

## アプリ側の動作（a15実装）

a16以降、既定で公式公開リポジトリ
`Namekotuki/SteamVR_voice_interface_for_muse` が設定されており、
そのまま動きます。変更・無効化は設定ファイル
（`steamvr-voice-interface-for-muse.cfg`。a18以前の
`kleia.cfg` は初回起動時に自動コピー）で行います
（無効化は `update_repo = off`）。

```ini
update_repo = Namekotuki/SteamVR_voice_interface_for_muse
update_check_on_start = true           ; 起動時に1回チェック（既定true）
update_auto_download = false           ; 新版を自動ダウンロード（既定false）
update_asset_pattern = steamvr-voice-interface-for-muse-win64-*.zip
```

流れ（設定画面のUPDATE行、ボタンは状態で変化します）:

1. **CHECK UPDATE**（または起動時チェック）: GitHub APIで最新リリースを
   取得し、タグ（`a15` 等）を現在のバージョンと比較。
   新しければ `UPDATE: a16 AVAILABLE (NOW a15)` と表示します。
2. **DOWNLOAD**: zipを `updates/` フォルダへダウンロードし、
   SHA-256を検証して `updates/a16/` へ展開（ステージング）。
   まだ本体には触りません。
3. **APPLY + RESTART**: 展開済みファイルをインストール先へコピーし、
   新しいexeを起動して旧プロセスは終了します。
   設定ファイル（新名・旧名とも）は上書きされません。
   実行中のexeや読み込み済みDLLは
   `<名前>.kleia-old` にリネームしてから置き換えるので、
   問題があれば手動で戻せます。

安全対策:

- HTTPS必須（アセットURLがhttpsでないリリースは拒否）。
- SHA-256検証：GitHubが返すアセットdigest、リリースノート内の
  ハッシュ、`.sha256` アセットの順に探し、あれば必ず照合します。
  不一致ならzipを削除して何も適用しません。
  ハッシュが公開されていない場合は警告ログを出して続行します
  （HTTPS＋GitHubアカウントが信頼の根拠になるため）。
  公開側は必ずハッシュを含めてください（下記）。
- zip展開はパストラバーサル（`../`、絶対パス、ドライブ文字、
  バックスラッシュ）、シンボリックリンク、CRC不一致、
  展開サイズ上限をチェックします。
- ダウンロードと適用は別々の明示ボタンです（自動ダウンロードを
  有効にしても、適用は必ずボタン操作）。
- 未認証GitHub APIのレート制限は60回/時/IPです。起動時チェック
  1回＋手動チェック程度なら問題になりません。

CLIでも確認できます（SteamVR不要）:

```
steamvr-voice-interface-for-muse.exe --check-update
```

## a18のファイル名改名とアップデート互換

a18でexe／zip名が `steamvr-voice-interface-for-muse` 系に
変わりました。検証結果と対策:

- **a17以前のアプリは新名zipを検出できません。** 既定の
  `update_asset_pattern` が `kleia-vr-overlay-win64-*.zip` で、
  新名zipにマッチしないためです。さらに適用前の確認で
  zip内に `kleia-vr-overlay.exe` があることも要求します。
- 対策として、**リリースには新名zipと旧名zipの両方を添付**
  します（`tools/package-release.sh` が両方生成します）。
  旧名zipは同じ内容＋旧名exeのコピー入りで、a17以前は
  そちらをダウンロード・適用し、再起動で旧名exeが起動して
  隣の新名exeへ転送します。設定ファイル（`kleia.cfg`）は
  適用時に上書きされず、a18初回起動で新名へコピーされます。
- **a18以降のアプリ**は新名zipを優先して選び、旧名zipしか
  無いリリースでも更新できます。旧設定に残った
  `update_asset_pattern = kleia-vr-overlay-win64-*.zip` は
  旧既定値として自動で新パターンに読み替えられます
  （独自パターンはそのまま尊重します）。
- SHA-256はzipごとに別です。両方の `.sha256` アセットを
  添付してください（アプリは選んだzipに対応する
  `.sha256` を選びます）。リリースノートにハッシュを書く
  場合はzip名付きの行をzipごとに書いてください。

## 署名なしexeの自己更新に関する注意

- このアプリのexeにはコード署名がありません。初回ダウンロード時と
  同様、更新後のexeでもWindows SmartScreenの警告
  （「WindowsによってPCが保護されました」）が出る場合があります。
  その場合は「詳細情報」→「実行」で起動できます。
  自己更新で置き換えたファイルは、ブラウザ経由ダウンロードと違い
  Mark-of-the-Webが付かないため、警告が出ないこともありますが、
  保証はできません。
- ウイルス対策ソフトが「自己書き換え」を不審に見る可能性もあります。
  誤検知が出たら、除外設定か手動zip更新に切り替えてください。
- 根本対策はコード署名証明書の取得です（有償・審査あり）。
  個人配布の間は、SHA-256公開＋SmartScreen案内で運用するのが現実的です。

## 公開側の手順（クレイアが代行する場合）

前提：ユーザーからGitHubアカウント連携（リポジトリ作成・push・
リリース公開ができる権限）を受けること。公式リポジトリは
`Namekotuki/SteamVR_voice_interface_for_muse`（公開済み）。

1. `CHANGELOG.md` の先頭にその版のパッチノートを追記し、
   README冒頭の「最新版の概要」を差し替える（履歴は
   CHANGELOG.md に集約し、READMEには戻さない）。
2. プロジェクト一式をpushする
   （`build/`、`build-win64/`、`dist-win64/`、生成zip、
   設定ファイル実体は除外）。
3. リリースを作る：
   - タグはバージョンラベルそのもの（例：`a18`）。
     アプリはタグを数値比較するので、`a19`、`a20`…と単調に増やすこと。
   - アセットに**新名zipと旧名zipの両方**を添付する
     （`tools/package-release.sh` の出力）:
     `steamvr-voice-interface-for-muse-win64-a18.zip` と
     `kleia-vr-overlay-win64-a18.zip`（a17以前のアップデート用。
     中のフォルダ名はどちらも
     `steamvr-voice-interface-for-muse-a18/`）。
   - **SHA-256を必ず含める**：package-release.sh が生成する
     両zipの `.sha256` ファイルを一緒に添付するか、
     リリースノートにzip名付きで
     `SHA256 steamvr-voice-interface-for-muse-win64-a18.zip <64桁hex>`
     のようにzipごとの行を書く（両方推奨）。
     GitHubが自動で付けるアセットdigestもアプリは読みます。
   - プレリリース（prerelease）フラグを付けても構いません。
     GitHubの `/releases/latest` はプレリリースを返しませんが、
     アプリはその場合リリース一覧にフォールバックして
     最も新しいバージョンタグを選びます。ドラフトは公開される
     まで見えません。
4. ユーザー側は a16以降、既定で公式リポジトリが設定済みなので
   何もしなくてよい（無効化は設定ファイルに
   `update_repo = off`）。設定画面から更新できます。

注意：アプリは最新リリース（プレリリース含む、バージョンタグの
最大値）を選びます。
古いバージョンへの差し戻しを配りたい場合は、それより新しいタグで
再公開してください（アプリはダウングレードしません）。
