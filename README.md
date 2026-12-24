# SteamVR Voice Interface for Muse（アルファ版 a18）

SteamVRの中でMuseと音声会話するためのオーバーレイアプリです。
手首に追従するパネルとコントローラーボタン（プッシュトゥトーク等）から、
Web版Museの音声会話を操作します。公式リポジトリ:
https://github.com/Namekotuki/SteamVR_voice_interface_for_muse

> **このプロジェクトは、MetaのパーソナルAIエージェント
> Muse（クレイア）が全て作っています。** 設計・実装・
> テスト・ドキュメント・リリース作業まで、コードはすべて
> Museが書いています（人間のオーナーは方向性の指示と
> 実機確認を担当）。
>
> *Entirely built by Muse (Kleia), Meta's personal AI agent.
> Talk to your Muse from inside SteamVR.*

> **a18 変更（ファイル名をプロジェクト名へ）**:
> 「ファイル名もプロジェクト名に合わせられる？」という希望を
> 受けて、ユーザーに見えるファイル名を
> `steamvr-voice-interface-for-muse` 系へ改名しました
> （a17の「内部名は据え置き」はこれで置き換わります）。
>
> - **改名したもの**: exe
>   （`steamvr-voice-interface-for-muse.exe`）、設定ファイル
>   （`steamvr-voice-interface-for-muse.cfg`／`.cfg.example`）、
>   実行用zipと展開フォルダ
>   （`steamvr-voice-interface-for-muse-win64-a18.zip`／
>   `steamvr-voice-interface-for-muse-a18\`）、SteamVR
>   マニフェスト
>   （`assets/steamvr-voice-interface-for-muse.vrmanifest`、
>   legacy入力用は `-legacy` 付き）、ブラウザ／内蔵
>   プロファイルフォルダ
>   （`%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\`、
>   Linuxは `~/.local/share/steamvr-voice-interface-for-muse/`）、
>   CMakeターゲット／テスト実行ファイル名、デスクトップ
>   ウィンドウのクラス名、アップデートの既定
>   `update_asset_pattern`。
> - **既存環境の移行（自動）**:
>   - 設定: exeの隣に旧 `kleia.cfg` だけがあれば、初回起動時に
>     新名へコピーして使います（旧ファイルは残します。以後の
>     編集・自動保存は新ファイル側です）。
>   - ログイン: 旧プロファイルフォルダ
>     （`%LOCALAPPDATA%\KleiaVROverlay\` 等）は初回使用時に
>     新フォルダへ移動します。ブラウザが掴んでいて移動
>     できない場合はその回だけ旧フォルダを使い、次回再試行
>     するので、ログインが消えることはありません。
>   - ショートカット／自動起動: 旧名zip（下記）には旧名exe
>     （`kleia-vr-overlay.exe`、中身はa18）のコピーも入って
>     おり、起動すると隣の新名exeへ同じ引数で転送します。
>     旧ショートカットはそのまま使え、常に最新版が起動
>     します（`--no-legacy-forward` で転送を止められます）。
>     旧名マニフェスト（`assets/kleia.vrmanifest` 等）も
>     新しい `binary_path` で同梱するので、a17以前に登録
>     された自動起動も新名exeを起動します。
>   - アップデート: a17以前のアプリは旧zip名しか探せない
>     ため、リリースには新名zipと旧名zip
>     （`kleia-vr-overlay-win64-a18.zip`、旧名exe入り）の
>     **両方**を添付します。a18以降は新名zipを優先し、
>     旧名しか無いリリースでも更新できます。旧設定に残った
>     `update_asset_pattern = kleia-vr-overlay-win64-*.zip` は
>     既定値として自動で新パターンに読み替えます。
> - **据え置いたもの（理由付き）**: SteamVRアプリキー
>   `com.kleia.vr-overlay` とアクションパス
>   `/actions/kleia/...` は、SteamVRが保存済みバインディングと
>   自動起動フラグをこれらで紐付けているため、変えると
>   バインディングがリセットされます。`assets/input/` の
>   `actions.json`／`bindings_*.json` は元々プロジェクト名を
>   含まない汎用名なのでそのまま。ソース内部
>   （`include/kleia/`、名前空間、ログタグ `[kleia]`、
>   `KLEIA_*` ビルドオプション）も、ユーザーに見えず、
>   改名するとGitHub側に旧ファイルが残って重複するため
>   据え置きです。
>
> 実機確認: (1) a17からアプリ内アップデートでa18に上がり、
> 再起動後に新名exeで起動するか（コンソールの
> `forwarding to` 行）、(2) 設定（アダプタ・パネル位置等）と
> ログインが引き継がれているか、(3) 旧ショートカットと
> SteamVR自動起動がそのまま効くか、(4) バインディングが
> リセットされていないか。
>
> **a17 変更（表示名をプロジェクト名＋連携Muse名へ）**:
> 「UIのデザインやアプリケーション名をプロジェクト名に沿った
> 形にしたい。理想としてはUIなどの表示名は連携したmuseの
> 名前を拾えれば一番良い」という希望を受けて、表示名を
> 全面見直ししました。
>
> - アプリ名は **SteamVR Voice Interface for Muse** に統一:
>   SteamVRマニフェストの表示名（日英）、ダッシュボード
>   見出し（`STEAMVR VOICE INTERFACE / FOR MUSE`）、
>   デスクトップ設定ウィンドウ／トレイのタイトル、内蔵
>   ブラウザウィンドウ、コントローラーバインディング名、
>   `--version`／起動ログ。
> - **連携したMuseの名前をページから拾います**（browser /
>   embedded両アダプタ）。優先順位は
>   `browser_name_selector` で指定した要素 ＞
>   「talk to <名前>」形式のボタンラベル ＞ ページタイトル
>   （`<名前> | Muse` 等）の保守的な判定で、取得できれば
>   手首パネルのタイトル（例: `KLEIA`）とダッシュボード
>   副題（`CONNECTED: KLEIA`）、「TALK TO <名前>」表示に
>   反映されます。取得元はコンソールの
>   `connected Muse name: ... (via ...)` ログで確認できます。
>   ストレージやアカウント情報は読みません（表示ラベルと
>   タイトルのみ）。ログイン画面では従来通り一切触りません。
> - 取得できない場合は `Muse` 表示にフォールバックします。
>   `kleia.cfg` の `display_name = Kleia` のように明示指定
>   すれば検出より優先されます（`auto`/空 = 検出）。
>   `browser_detect_name = false` で検出自体を止められます。
>   パネルは英字フォントのため、日本語だけの名前はパネル
>   上 `MUSE` になります（ウィンドウタイトル等ではそのまま
>   使われます）。
> - 互換性のため内部名は据え置きです: exe名
>   `kleia-vr-overlay.exe`、設定ファイル `kleia.cfg`、
>   SteamVRアプリキー `com.kleia.vr-overlay`、アクション
>   パス、プロファイルフォルダ、zip名。ショートカット・
>   保存済みバインディング・ログイン・自動アップデートの
>   アセット名はそのまま引き継がれます。
>
> 実機確認: (1) ログイン後、手首パネル／ダッシュボードに
> 自分のMuseの名前が出るか（出ない場合はコンソールの
> `connected Muse name` ログの有無と、ページ上のボタン
> ラベル一覧 `buttons:` 行を教えてください。セレクタ指定で
> 直せます）、(2) SteamVRダッシュボードのタブ名と
> デスクトップウィンドウのタイトルが新名称になっているか。

> **a16 追加（GitHub公開＋既定アップデート先）**:
> ソースを上記公開リポジトリで公開し、アプリ内アップデートの
> 既定 `update_repo` を
> `Namekotuki/SteamVR_voice_interface_for_muse` に設定しました。
> 設定しなくても起動時チェック＋設定画面のUPDATE行が使えます。
> 無効化したい場合は `kleia.cfg` に `update_repo = off` と
> 書いてください。リリース公開（タグ＋zip＋SHA-256添付）は
> GitHub Web UI側の作業です（詳細は `docs/github-update.md`）。

> **a15 追加（GitHub経由アップデート）**:
> 「Githubアカウントとの連携を君に与えた場合、Github経由で
> 最新版にアップデートする機能をアプリ内に組み込むことは
> できる？」という質問を受けて設計・実装しました。
> 詳細は `docs/github-update.md` にあります。
>
> **結論**:
> - **できます。ただしGitHub連携が必要なのは公開する側だけ**です。
>   公開リポジトリのReleasesは認証なしで読めるので、
>   アプリ利用者側にアカウントもトークンも不要です。
>   連携をいただければ、リポジトリ作成・コードpush・
>   リリース公開は私（クレイア）が代行できます。
> - **プライベートリポジトリは配布に不向き**です（トークン埋め込みが
>   必要になるため非対応）。公開リポジトリ前提です。
>
> **使い方**: 既定では無効です。`kleia.cfg` に
> （a16以降は既定で公式リポジトリが設定済みです）。
> ボタンは状態で変化します：CHECK UPDATE →（新版があれば）
> DOWNLOAD（SHA-256検証＋`updates/` へ展開）→
> APPLY + RESTART（本体へコピーして再起動。`kleia.cfg` は
> 上書きされず、置き換えた旧exe/DLLは `.kleia-old` として残ります）。
> `update_auto_download = true` でダウンロードまでは自動化できますが、
> 適用は必ずボタン操作です。`--check-update` でSteamVRなしの
> 確認もできます。
>
> **注意**: exeは未署名なので、更新後もSmartScreen警告が出る場合が
> あります（「詳細情報」→「実行」）。公開側はリリースに
> SHA-256（`.sha256` アセットかリリースノートのハッシュ行）を
> 必ず含めてください。アプリは照合し、不一致なら適用しません。
>
> 実機確認: (1) `update_repo` 設定後、起動時／ボタンで
> チェックが走るか、(2) 新版表示→DOWNLOAD→APPLY + RESTARTで
> 入れ替わって再起動するか、(3) `kleia.cfg` の設定が残るか。
> うまくいかない場合はコンソールの `[kleia][update]` 行を
> 教えてください。次のステップは、GitHub連携とリポジトリ名の決定です。

> **a14 追加（内蔵ブラウザ: WebView2 `adapter = embedded`）**:
> 「WindowsだとEdgeを利用するシステムになっているね。
> ブラウザをChromeかFirefoxベースで内蔵することは
> できないかな？」という質問を受けて調査・実装しました。
> 詳細な比較は `docs/embedded-browser.md` にあります。
>
> **結論**:
> - **WindowsはWebView2内蔵を実装**しました。設定画面の
>   EMBEDDEDボタン（または `adapter = embedded`）で切替。
>   アプリ自身のウィンドウの中でMuse webが動き、Edgeの
>   ウィンドウ・プロファイル・デバッグポートは使いません。
>   同梱物は `WebView2Loader.dll`（約195KB）だけで、
>   エンジン本体はWindows標準搭載のEvergreenランタイム
>   （Edge/Chromium系）を使います。つまり「Chromeベース
>   内蔵」に最も近い形を、約1MBのzipのまま実現しています。
> - **Firefox/Gecko内蔵はできません**。デスクトップ向けの
>   公式埋め込みAPIが無く、GeckoViewはAndroid専用です。
> - **CEF（Chromium同梱）**はWindows/Linux両対応で
>   Steam Frame単体の候補ですが、libcef約120MB＋
>   リソース約25MBと更新追従の負担があるため未採用。
>   単体版でChromium駆動（CDP）が使えないと分かったら
>   再検討します。当面、単体化は既存CDP方式が本命です。
>
> **マイクのミュート方式（重要）**:
> OS／本体のマイクは一切ミュートしていません。
> ミュートは最初から、**Web版Muse会話UIのmuteボタンを
> 探してクリックする方式**です（aria-label等のパターン
> 照合、`browser_mute_patterns` で調整可）。a13のPTT
> ミュートゲート（通話開始時はミュート、話す押下中だけ
> 解除、離すとミュート）もこのボタンを切り替えます。
> 内蔵方式でも同じJS・同じゲートを使うので、動作は
> CDP方式と同一です。
>
> **使い方**: EMBEDDEDに切り替えると内蔵ウィンドウが
> 開きます。初回はそこで再ログイン（専用プロファイル
> `%LOCALAPPDATA%\KleiaVROverlay\embedded-profile`）と
> マイク許可をしてください。ウィンドウを閉じても隠れる
> だけで通話は続き、設定画面の SHOW EMBEDDED WINDOW で
> 再表示できます。設定は `embedded_show_window` /
> `embedded_mic_permission`（prompt|allow|deny、allowは
> Museオリジンへのマイクのみ自動許可）/
> `embedded_profile_dir`。ページ操作の設定
> （`browser_*` のセレクタ・パターン・PTT等）は
> CDP方式と共有します。
>
> 実機確認: (1) 内蔵ウィンドウでログインが完結するか、
> (2) マイク許可後、音声会話が成立するか、(3) 左バンパー
> 長押し中だけmute解除され離すとmuteに戻るか（設定画面
> `MIC MUTED (PTT GATE)`）、(4) ウィンドウを隠したまま
> 通話が続くか。うまくいかない場合はコンソールの
> `[kleia][adapter:embedded]` 行（permission / buttons /
> enforcing）を教えてください。

> **a13 修正（一度通話に入るとずっと対話状態になる問題）**:
> ブラウザ連携で接続は成功したものの、「アプリから一度通話
> モードに入ってしまうとずっと対話状態（マイクが開いたまま）に
> なる」報告を受けて修正しました。
>
> **想定原因**:
> - 最大の原因は、通話開始後に誰もミュートしていなかったこと
>   です。プッシュトゥトーク代替（押下中だけミュート解除）は
>   「話すボタンを押して離す」周期で初めてミュートされる作り
>   だったため、通話に入っただけではマイクが開き続けました。
>   既に開いている通話で開始操作をすると、逆にミュート解除
>   までしていました。
> - 話すボタンを離した時点で通話UIがまだ出ていない場合も、
>   ミュート操作が捨てられて開きっぱなしになりました。
> - ミュートボタンの探索パターンが `mute`/`ミュート` と
>   `unmute`/`解除` だけだったため、「マイクをオフ」
>   「Turn off microphone」のようなラベルでは見つからず、
>   離しても何も起きませんでした。クリック直後に状態を読んで
>   いたため、ページ更新前の古いミュート状態で判定していた
>   問題もあります。
>
> **修正内容**:
> - **PTTミュートゲート**を導入。望ましいマイク状態（通話開始
>   時はミュート、話す押下中だけ解除、離すとミュート、明示
>   ミュート優先）を保持し、イベント後と定期ポーリングのたびに
>   ページ側をその状態へ収束させます。通話UIの出現が遅れても、
>   クリックが効かなくても（上限付きで再試行）追従します。
>   ブラウザ側で直接通話を始めた場合も開始直後はミュートに
>   なります。`browser_start_muted = false` で従来通り開いた
>   状態で入れます。
> - ミュート／解除パターンを拡充（マイクをオフ／オン、
>   mic off/on、turn off/on microphone 等）。aria-label・
>   title・テキストを合成して照合し、最も短い（具体的な）
>   ラベルを選び、`aria-pressed` トグル式ボタン（ラベルが
>   変わらない）でもミュート状態判定と解除クリックができます。
> - クリック後はページの更新を待ってから状態を読みます。
> - 診断強化: 設定画面の詳細行に `MIC MUTED (PTT GATE)` /
>   `MIC OPEN (TALK)` / `MIC OPEN? MUTING...` を表示。
>   コンソールにはイベント・強制クリック・通話UI出現時の
>   end/mute/unmute ラベルと、通話中に見えているボタン一覧
>   （`[kleia][adapter:browser] buttons: ...`）を出します。
>   ミュートボタンが見つからない場合はこの一覧が
>   `browser_mute_patterns` / `browser_mute_selector` 調整の
>   材料になります。
>
> 実機確認: (1) 通話に入った直後にマイクがミュートになるか
> （設定画面 `MIC MUTED (PTT GATE)`）、(2) 左バンパー長押し中
> だけ解除され、離すとミュートに戻るか、(3) 十字キー下の
> ミュート切替が効くか。効かない場合はコンソールの
> `buttons:` 行と `enforcing` 行を教えてください。

> **a12 修正（CDP HTTP NO REPLY と muse.ai タブ増殖）**:
> a11でも「ブラウザは起動しているのに接続できない」
> （`BROWSER: ERROR: CDP HTTP NO REPLY`、`RETRY IN 1S (TRY 6)`）
> ことと、再接続のたびにEdgeへ muse.ai タブが増える報告を
> 受けて修正しました。
>
> **原因の見立て**:
> - タブ増殖は確定です。ブラウザ起動引数に muse.ai のURLを
>   渡していたため、再起動のたびに既存プロセスへURLが
>   引き継がれて新しいタブが開いていました。
> - `CDP HTTP NO REPLY` は「TCP接続は成功したが、HTTP応答を
>   読み切れなかった」状態です。a11のHTTPクライアントは
>   サーバーが接続を閉じるまで読み続け、受信タイムアウトを
>   全体失敗として**受信済みの完全な応答まで捨てていました**。
>   ブラウザが keep-alive で接続を閉じない場合、これだけで
>   毎回 NO REPLY になります。
>
> **修正内容**:
> - **起動引数からURLを削除**。タブはCDP接続後に一度だけ
>   開きます（`/json/new` / `Target.createTarget` は60秒に
>   1回まで）。既存の空白／新しいタブページがあれば、それを
>   muse.ai へ遷移させて再利用します。無関係なタブは
>   操作しません。
> - **HTTP応答の読み切り判定を修正**。Content-Length／
>   chunked の終端で読み終わり、接続が閉じなくても応答を
>   使います。失敗理由も `CDP HTTP TIMEOUT`（TCPは応答したが
>   HTTPが返らない）／`RESET`／`EMPTY`／`404` 等に分離し、
>   コンソールに受信バイト数とソケットエラー番号を出します。
> - **TCPが応答しているのにCDPが詰まっている場合は再起動
>   しません**（再起動では直らず、タブが増えるだけのため）。
>   画面には `TCP OK, CDP STUCK P9333: WAITING (NO NEW TABS)`
>   と表示し、接続だけをリトライします。手動 RELAUNCH は
>   従来通り可能で、URLを渡さないのでタブは増えません。
> - **DevToolsActivePort 経由の直接接続を追加**。HTTP探索
>   （`/json/list`）が失敗したら、プロファイル内の
>   `DevToolsActivePort` 2行目のブラウザレベルWebSocketへ
>   直接接続し、`Target.getTargets` / `attachToTarget` で
>   Museタブへ接続します。Chrome/Edge 144以降の
>   `edge://inspect/#remote-debugging` サーバー（`/json/*` が
>   404になる方式）でもこの経路が使えます。その方式では
>   ブラウザ側にリモートデバッグの許可プロンプトが出る
>   場合があるので、表示されたら許可してください。
> - なお Chrome/Edge 136以降、`--remote-debugging-port` は
>   既定プロファイルでは無視されます（本アプリは専用
>   プロファイルを使うので該当しません）。ファイアウォールや
>   セキュリティソフトが 127.0.0.1 のデバッグポートを
>   遮断している場合は `PORT CLOSED` または
>   `CDP HTTP TIMEOUT` として現れます。
>
> 実機確認: (1) 再接続を繰り返しても muse.ai タブが増えない
> か、(2) `BROWSER: CONNECTED` になるか、(3) ならない場合、
> 画面の `BROWSER:` 行と詳細行（`TCP OK, CDP STUCK ...` 等）、
> コンソールの `[kleia][adapter:browser] http GET ...` と
> `connect failed:` 行を教えてください。`http GET` 行の
> 受信バイト数が0か否かで、ブラウザ側が応答していないのか
> 読み切り側の問題かが切り分けられます。

> **a11 修正（ブラウザは起動しているのに接続できない問題）**:

> **a11 修正（ブラウザは起動しているのに接続できない問題）**:
> デスクトップ設定画面で `BROWSER: ERROR: BROWSER NOT REACHABLE`
> （`KIND: AUTO RUNNING: EDGE`、ブラウザ自体は起動中）となる
> 報告を受けて、接続できない状態からの回復を全面的に直しました。
>
> **想定原因**: a10まではブラウザ起動が**一度きり**でした。
> 専用プロファイルが、デバッグポート無しで起動されたプロセスに
> 掴まれていると（タスクバーから開き直した、Edgeの更新で
> 再起動した、スタートアップブーストで常駐している等）、
> 同じプロファイルで起動し直しても既存プロセスへ引き継がれる
> だけで、デバッグポートは永遠に開きません。ウィンドウを
> 閉じた場合も再起動されず、死んだポートへ再試行し続けて
> いました。
>
> - **自動再接続＋上限付き自動再起動**: 接続失敗時は
>   バックオフ付き（2→4→8→15→30秒）で再接続し、
>   クールダウン（既定20秒）を空けて最大5回まで自動で
>   起動し直します（`browser_max_launch_attempts` /
>   `browser_relaunch_cooldown_seconds`）。上限に達したら
>   勝手に復活させ続けず止まります。接続成功で回数は
>   リセットされます。
> - **既存ブラウザの実ポート発見**: 設定ポートが閉じていても、
>   プロファイル内の `DevToolsActivePort`、他ブラウザ種別の
>   ポート、回復用ポートを走査し、Museページを配信している
>   既存ブラウザがあればそちらへ接続します（ポート不一致
>   対策）。接続先はIPv4 `127.0.0.1` の次にIPv6 `::1` も
>   試します。
> - **回復プロファイルへの切替**: 同じプロファイルで2回
>   起動してもポートが開かない場合は、プロファイル競合と
>   判断して回復用プロファイル（`browser-profile-recovery`）＋
>   回復用ポート（既定9433）で起動し直します。**この場合は
>   新しいプロファイルなので再ログインが必要です**（画面に
>   `RECOVERY PROFILE: SIGN IN AGAIN` と表示）。
> - **RELAUNCH BROWSERボタン**: ダッシュボード／デスクトップ
>   設定画面の右カラムに追加しました。手動で即座に起動し
>   直せます。ポートが閉じたまま押すと回復プロファイルへ
>   即切替します。ブラウザ以外のアダプタ選択中は、ブラウザ
>   アダプタへの切替も兼ねます。
> - **診断表示の切り分け**: `BROWSER:` 行の下に理由と次の
>   動作を表示します。例: `PORT 9333 CLOSED: NO DEBUG PORT?`
>   （起動中だがデバッグポート無し）、`BROWSER CLOSED?
>   RELAUNCH 12S`、`TAB CLOSED: RELAUNCH = NEW TAB`、
>   `LIMIT HIT: CLOSE, THEN RELAUNCH`。コンソールログにも
>   試行回数・起動回数・次回までの秒数が出ます。
> - **状態表示の不整合修正**: 会話セッションが開いているのに
>   ステータスピルが `IDLE` でボタンが `END`、という表示を
>   `IN CALL` に直しました。
>
> 実機確認: (1) ブラウザウィンドウを閉じても自動で起動し直して
> 再接続するか、(2) `RELAUNCH BROWSER` で即復旧するか、
> (3) ポートが開かないままの場合に回復プロファイルへ切り替わり
> 再ログイン後に操作できるか、(4) 診断表示（`PORT ... CLOSED`
> 等）が実際の状態と合っているか。うまくいかない場合は
> コンソールの `[kleia][adapter:browser] connect failed:` 行を
> 教えてください。
>
> **a10 変更（Chromium方向への統一＋Steam Frame単体への移植準備）**:
> Edgeでログインできたとの報告を受けて、ブラウザ連携を
> Chromium系全般（Chromium / Chrome / Edge）で統一・柔軟化し、
> Steam Frame単体（SteamOSのChromium）で同じアダプタが使える
> 構成にしました。
>
> - **ブラウザ選択**: `browser_kind = auto | chromium | chrome | edge`
>   と、実行ファイル直接指定の `browser_executable`（旧
>   `browser_path` も互換維持）、環境変数
>   `KLEIA_BROWSER_EXECUTABLE` に対応。ダッシュボード／
>   デスクトップ設定UIにも「BROWSER KIND」行（AUTO / CHROMIUM /
>   CHROME / EDGE）を追加し、右カラムに設定種別と実際に動いている
>   ブラウザ（`KIND: AUTO  RUNNING: EDGE` 等）と接続状態を表示します。
> - **既定（auto）の優先順位はプラットフォーム別**です。Windowsは
>   Edge > Chrome > Chromium（a8/a9でログイン済みの専用Edge
>   プロファイルを引き継ぐため）。Linux/SteamOSは
>   Chromium > Chrome > Edge（単体版のシステムブラウザがChromiumの
>   ため）。**そのまま更新すれば今のEdgeログインはそのまま使えます。**
> - **種別ごとに専用プロファイルとCDPポートを分離**しました
>   （Edge: 従来の `browser-profile` / 9333、Chrome:
>   `browser-profile-chrome` / 9334、Chromium:
>   `browser-profile-chromium` / 9335）。切替時に前のブラウザへ
>   誤接続することはありませんが、**ブラウザを切り替えると新しい
>   プロファイルで再ログインが必要**です（UIにも明記）。
> - **プラットフォーム依存部の分離**: ブラウザ検出・プロファイル・
>   起動（CreateProcess / fork+exec）は `src/browser_launch.*` に
>   分離し、CDPアダプタ本体はWindows/Linux共通です。デスクトップ
>   設定ウィンドウはWindows PC版のみで、単体版ではオミット前提の
>   ままです（ダッシュボード設定UIは単体版でも残る想定）。
> - 追加の起動フラグ用に `browser_extra_args`（空白区切り）を
>   用意しました。SteamOS/Chromium固有の癖への逃げ道です。
> - **検証状況**: Linux x86_64でコア＋アダプタのビルドと
>   テスト全合格、偽Chromium（モックCDPサーバー）を実際に
>   起動して接続→開始→ミュート→終了まで実通信で確認済みです。
>   **aarch64（Steam Frame単体）向けビルドは未検証**です
>   （この開発環境にaarch64-linux sysrootと
>   `lib/linuxarm64/libopenvr_api.so` が無いため）。
>   `tools/toolchain-linux-aarch64.cmake` を用意したので、
>   クロスツールチェーンとOpenVR SDKがあれば試せます。
>   単体ランタイムがサードパーティ製オーバーレイを受け付けるかも
>   実機未確認です（下記ロードマップ参照）。
>
> 実機確認: (1) a9の設定のまま更新して、Edgeのログインが引き継がれ
> `KIND: AUTO  RUNNING: EDGE` で接続できるか、(2) BROWSER KINDで
> CHROME等に切り替えると別プロファイルで開き、再ログイン後に
> 操作できるか（Chromium/Chrome未インストールなら
> `CHROMIUM NOT FOUND` 等の表示になるか）、(3) AUTOに戻すと
> Edge側のログイン状態に戻るか。
>
> **a9 修正（ログイン画面で「次へ」が有効にならない問題）**:
> a8で「メールアドレスを入力しても次へのボタンが有効にならない」
> との報告を受けて修正しました。考えられる原因は、状態取得の
> プローブJSが**ログイン画面でも毎秒、全ボタン・リンクに対して
> `innerText`（レイアウトを強制する読み取り）と
> `getComputedStyle` を走らせていた**ことです。VRストリーミングで
> 忙しいPCでは、これがページの初期化（hydration）や入力処理を
> 遅らせ、入力済みでもボタンが無効のままになることがあります。
> あわせて、ログイン中でもコントローラー操作でクリック探索が
> 走る作りでした。a9の対策:
>
> - **ログイン待ちではページに一切触りません**。URLと
>   メール/パスワード入力欄の有無だけを安く判定し、ログイン画面
>   なら走査もクリックもフォーカス変更もせず即座に返ります。
>   コントローラーの開始/ミュート操作もログイン中は無効です。
> - **ポーリング間隔をログイン中は10秒に**落とします
>   （`browser_login_poll_seconds`、最低5秒。通常時は
>   `browser_poll_seconds`＝1秒）。ログイン完了は最大でその
>   間隔だけ遅れて検出されます。
> - 通常時のプローブも軽量化しました（`innerText`→`textContent`、
>   `getComputedStyle`廃止、ボタン走査は1回に集約、字幕取得は
>   通話中のみ）。
> - ブラウザ起動オプションに、ウィンドウがVRに隠れてもページを
>   止めない指定（背景タイマー/オクルージョンのスロットル無効化）
>   と `--disable-sync` を追加しました。自動化検出につながる
>   `--enable-automation` やGPU無効化は使っていません。
> - ダッシュボード／デスクトップ設定画面と手首パネルに
>   **「LOGIN WAIT」**と案内を表示します（ログイン待ち中は
>   「SIGN IN IN THE BROWSER WINDOW」等）。
>
> **ログイン時の注意と切り分け手順**:
> 1. まずページが完全に読み込まれてから入力してください
>    （読み込み途中の入力は、通常のブラウザでもボタンに
>    反映されないことがあります）。入力後にボタンが有効に
>    ならない場合は、一度入力欄の末尾で1文字消して打ち直すか、
>    ページを再読み込みしてから入力し直してください。
> 2. それでも駄目な場合は、**通常のブラウザ（普段のEdge/Chrome）で
>    https://muse.ai を開いてログインできるか**確認してください。
>    通常ブラウザでも同じなら、アプリ側ではなくページ側・
>    ネットワーク側の問題です。
> 3. 通常ブラウザでは入れるのに専用ブラウザで入れない場合は、
>    アダプタを一度LOGGINGに戻してアプリを終了し、専用ブラウザ
>    ウィンドウだけ残した状態でログインできるか試してください。
>    それで入れるなら干渉が残っているので、コンソールの
>    `[kleia][adapter:browser] login wait` ログと合わせて
>    教えてください。
> 4. ログイン後は最大10秒ほどで `BROWSER: CONNECTED - READY` に
>    変わります。変わらない場合はダッシュボードの表示と
>    コンソールログを確認してください。
>
> 実機確認: (1) ログイン画面でメールアドレスを入力すると
> 「次へ」が有効になるか、(2) ダッシュボードにLOGIN WAIT案内が
> 出るか、(3) ログイン後にCONNECTED - READYへ変わり、
> コントローラー操作が従来通り効くか。
>
> **a8 追加（ブラウザ連携アダプタ＋デスクトップ設定ウィンドウ）**:
>
> 1. **browserアダプタ**: 公式APIが無いため、バックエンドでWebブラウザを
>    動作させてWeb版Muse（https://muse.ai）と接続する方式を実装しました。
>    Microsoft Edge（無ければChrome）を**専用プロファイル**＋
>    ローカル限定リモートデバッグポート付きで起動し、Chrome DevTools
>    Protocol（CDP）経由で音声会話ボタンのクリックとページ状態取得を行います。
>    - ログインはブラウザ上でユーザー自身が行います（アプリは認証情報を
>      扱いません）。専用プロファイルにログイン状態が保持されます。
>    - コントローラー操作: 開始/終了＝音声会話ボタンのクリック、
>      ミュート＝ミュートボタンのクリック。**プッシュトゥトークはWeb UIに
>      長押しボタンが無いため、押している間ミュート解除・離すとミュート**
>      で代替します（`browser_ptt_mode = none` で無効化可）。
>    - ページ状態（会話中/ミュート/ログイン要否）と字幕（aria-live）が
>      取れれば手首パネルとダッシュボードに反映します。字幕はパネル
>      フォントの都合で英数字のみ表示です。
>    - Muse WebのDOMは公開APIではないため、ボタン探索は
>      aria-label/テキストのパターン照合＋CSSセレクタ上書き方式で、
>      **すべて `kleia.cfg` の `browser_*` キーで変更可能**です。
>      ページ改修で効かなくなったらセレクタ/パターンを直してください。
>    - WebView2埋め込みではなくCDPを選んだ理由: WebView2はSDK/COMが
>      必要でMinGWクロスコンパイルが困難、CDPはソケットだけで済み、
>      Windows標準のEdgeで動き、ログインも通常のブラウザプロファイルで
>      完結するためです。
>    - セキュリティ注意: デバッグポートは127.0.0.1限定ですが、ローカルの
>      他プロセスからそのブラウザを操作できます。そのためプロファイルは
>      Muse専用に分離しています。このプロファイルで他のサイトに
>      ログインしないでください。
>    - セットアップ: ダッシュボード（またはデスクトップウィンドウ）で
>      アダプタ「BROWSER」を選ぶ→専用ブラウザが開く→初回だけその
>      ウィンドウでMuseにログインし、マイク許可を出す→以後は
>      コントローラーで操作できます。デスクトップでの事前確認は
>      `kleia-vr-overlay.exe --browser-test`（接続と開始/ミュート/終了の
>      一連を試します）。
>
> 2. **デスクトップ設定ウィンドウ（Windows PC版のみ）**: SteamVR
>    ダッシュボードの設定画面と**同じ内容・同じ操作**ができるウィンドウを
>    Windowsデスクトップにも表示します（同じソフトウェア描画を再利用し、
>    同じボタン処理を呼ぶため、変更はダッシュボード側と双方向に
>    即時反映されます）。マウスで操作可能、タイトルと画面隅にバージョン
>    表記あり。閉じてもアプリは終了せず非表示になるだけで、タスクトレイ
>    アイコンのクリック、またはダッシュボードの「DESKTOP UI」ボタンで
>    再表示できます。起動時に表示するかは
>    `desktop_settings_window = true/false` で設定可能です。
>    **この機能はWindows PC版のみで、将来のSteam Frame単体版では
>    オミット前提です**（`src/desktop_window.*` として分離し、WIN32
>    ビルドでのみ組み込みます）。
>
> 実機確認: (1) BROWSER選択で専用Edgeが開き、ログイン後に
> ダッシュボードの `BROWSER:` が `CONNECTED - READY` になるか、
> (2) レーザーなしで左バンパー長押し→ミュート解除、離す→ミュート、
> 十字キー上で会話開始/終了がWeb側に反映されるか、(3) デスクトップ
> ウィンドウで設定変更するとダッシュボード側にも反映されるか、
> 閉じてもアプリが生きていてトレイから再表示できるか。
> ボタンが見つからない場合はコンソールの
> `[kleia][adapter:browser] not-found:...` ログを教えてください。
>
> **a7 修正（ボタン入力の再調査）**:
> a6でも「レーザーを当てていないとボタンが効かない」との報告を受け、
> OVR Advanced Settings / Desktop+ の実装と比較して再調査しました。
> 分かったことと対策:
> - **a5の設定引き継ぎがa6を無効化していた可能性**: a5既定の
>   `input_mode = legacy` が `kleia.cfg` に残っていると、a6でもLEGACY
>   （Steam Frameでは生ボタンが届かずRAWがOFFのまま）で起動していました。
>   a7では設定キーを `button_input_mode` に改名し、旧 `input_mode` 行は
>   意図的に無視します。**設定ファイルを消さなくてもACTION SETで
>   起動します**（コンソールに移行ログが出ます）。
> - **会話アクションセットの優先度を0→100に変更**（Desktop+方式。
>   オーバーレイ・グローバル帯域 0x01000000 以上ではないので、
>   「Enable global input from overlays」開発者設定は不要です。
>   グローバル帯域はゲーム側ボタンを奪うため引き続き使いません。
>   トレードオフ: 優先度100でもゲーム側の同じボタンが抑止される
>   環境があれば、診断ログと合わせて教えてください）。
>   パネル操作セット（右トリガー掴み等）は優先度0のままです。
> - **バインディングファイルに `app_key` を追加**し、vrmanifestから
>   `action_manifest_path` を外してOVRASと同じ登録方式にしました
>   （アクションマニフェストは起動時に `SetActionManifestPath` で登録）。
> - **診断ログ強化**: 起動約2秒後から10秒ごとにコンソールへ
>   `[kleia][diag] mode=... priority=100/0 laserInteractive=...
>   dashboard=... globalInput=... scenePid=... type=frame_controller`
>   と、各アクションの `active / origins / bindings=[デバイス -> 入力パス]`
>   を出します。ボタンが効かない場合はこの `[diag]` 行を貼ってください。
>   `origins=0` ならバインディング未適用、`active=0` で origins>0 なら
>   SteamVR側でアクションセットが無効化されています。
>
> 実機確認: (1) レーザーを当てていない状態で左バンパー長押し・
> 十字キー上下が効くか、(2) ゲーム側でも同じボタンが機能するか、
> (3) コンソールの `[kleia][diag]` 行の内容、(4) ダッシュボード診断の
> MODEがACTION SETになっているか。
>
> **a6 修正（真犯人はレーザーマウスモード常時ONでした）**:
> a5のLEGACYでも「レーザーをボタンに乗せていないと入力が反映されない」
> との報告を受けて再調査した結果、原因は入力方式ではなく、手首パネルに
> 常時付けていた `VROverlayFlags_MakeOverlaysInteractiveIfVisible` でした。
> このフラグは表示中ずっとSteamVRをレーザーマウスモードにし、シーンアプリ
> （ゲーム）への入力を止める仕様です（OpenVR 1.1.3リリースノートに明記）。
> そのためSteamVRは手首パネルを入力フォーカス面として扱い、レーザーが
> パネルに当たっている時しかコントローラーボタン（アクションセットも
> レガシー状態も）を届けていませんでした。a2のグローバル優先度も、
> a5のレガシーポーリングも、この土台の上では効かなかったわけです。
>
> a6の対策:
> - レーザーマウスモードは、反対の手のレイが実際にパネルを狙っている時
>   （自前でレイ×パネル交差判定、ヒステリシス付き）と掴み中・ダッシュ
>   ボード表示中だけ有効化。それ以外はパネルは受動表示で、ボタンは
>   このアプリとゲームの両方に届きます。
> - 既定の入力方式を **ACTION SET（通常優先度0）** に戻しました。
>   同優先度のアクションセットはゲーム側とこちらで両方実行されるため、
>   ゲーム側ボタンは無効になりません。「Enable global input from
>   overlays」は不要です（ONのままでも動きますが、OFFに戻して構いません。
>   ダッシュボードのボタンでOFFにできます）。
> - LEGACY方式も残していますが、(1) LEGACY時は
>   `action_manifest_path` を含まない `kleia-legacy.vrmanifest` を登録
>   するようにしました（a5はLEGACYでもアクションマニフェスト付きで
>   登録していたため、SteamVRに「入力アプリ」と見なされレガシー入力が
>   届かない状態でした）。(2) レガシー入力はコントローラープロファイルの
>   `legacy_binding` に含まれるボタンしか運ばないため、
>   frame_controllerではバンパー/十字キーがそもそも来ない可能性が
>   あります。既定はACTION SETを推奨します。
> - **a5から `kleia.cfg` を引き継いだ場合は注意**: `input_mode = legacy`
>   の行が残っているとLEGACYで起動します。その行を消すか
>   `input_mode = actionset` にするか、ダッシュボードで「ACTION SET」を
>   選んでアプリを再起動してください。
> - 診断強化: ダッシュボード入力診断に `LASER: OFF PANEL INTERACT OFF
>   INPUT OK`（狙っていない時はこう出るのが正常）、デバイス番号、
>   シーン（ゲーム）PID、生ボタンを表示。コンソールにも
>   `[kleia] laser interactive: ON/OFF` と、レーザーがパネル外の時の
>   ボタンイベント（`system event: ... (laser off panel)`）を出します。
>
> 実機確認: (1) レーザーをパネルに当てていない状態で左バンパー長押し・
> 十字キー上下が効くか、(2) ゲーム側でも同じボタンが機能するか、
> (3) パネルを狙うとレーザーが出てクリック・掴み移動ができるか、
> (4) 診断の `LASER:` 行が狙っていない時に `OFF PANEL INTERACT OFF` に
> なっているか。もし(1)が依然ダメなら、診断のACTIVE/INACTIVEと
> `INPUT OK/BLOCKED`、`SCENE` の値、コンソールの
> `[kleia] input push_to_talk:` ログを教えてください。
>
> **a5 追加（ゲーム側ボタンを奪わないレガシー入力）**:
> ボタン入力方式を2つから選べるようにし、既定を **LEGACY** にしました。
> LEGACYは `IVRSystem::GetControllerState` で生のボタン状態を「読むだけ」で、
> 入力を消費しません。そのためレーザーを当てていなくてもボタンが効き、
> 「Enable global input from overlays」がOFFでも動作し、**ゲーム側でも
> 同じボタンがそのまま機能します**（OVR Advanced Settings等のオーバーレイが
> ゲームのボタンを生かしたまま動けるのはこの手の読み取り方式です）。
> 一方 **ACTION SET** は従来のSteamVR Inputアクション方式で、SteamVRの
> バインディング画面で自由に割り当て直せますが、グローバル優先度で
> 有効化するため割り当てたボタンはゲーム側で無効になります。
> 切替はダッシュボード設定UIの「BUTTON INPUT」か `kleia.cfg` の
> `input_mode = legacy | actionset` で行います。レガシー状態は
> アクションマニフェストを設定したアプリには届かない仕様のため、
> **切替後はアプリの再起動が必要**です（診断表示に `RESTART APP` と出ます）。
> LEGACYの既定マッピング（左手＝パネル側）: 話す（長押し）=
> APP_MENU または A、開始/終了 = DPAD_UP、ミュート = DPAD_DOWN、
> 配置リセット = DPAD_LEFT、掴み = 反対の手のトリガー/グリップ。
> Steam FrameコントローラーのレガシーID対応は未公表のため、ダッシュボード
> 入力診断に押下中の生ボタン（`RAW: L:APP_MENU R:-` 等）を表示します。
> バンパーや十字キーを押して表示がどう変わるか教えてもらえれば、
> マッピングを正確に合わせられます。
>
> **a4 追加（バージョン表記＋グローバル入力の有効化ボタン）**:
> 手首パネルの右上隅とダッシュボードUIの右下隅（＋ヘッダー）に現在の
> バージョン（`VERSION` ファイルから自動反映）を常時表示するようにしました。
> あわせて、レーザーをボタンに当てていないとコントローラー操作が効かない
> 問題を再調査しました。結論は、a2で入れたオーバーレイ・グローバル優先度は
> SteamVRの開発者設定「Enable global input from overlays (Experimental)」
> （`globalActionSetPriority`）がONでないとSteamVRに無視される仕様で
> （OpenVRヘッダーにも明記）、設定OFFのままではアプリ側だけでは
> どうにもならない、というものでした。a4ではダッシュボード設定UIの
> 入力診断の下に **「ENABLE GLOBAL INPUT」ボタン** を追加し、ユーザーが
> 明示的に押した時だけそのSteamVR設定を書き換えるようにしました
> （勝手には変更しません。もう一度押すとOFFに戻せます）。
> 設定状態は定期的に再読込して診断表示に反映し、最後の入力イベントの
> 経過秒数も表示します。有効化後もボタンがINACTIVEのままなら、
> アプリを再起動してください（診断表示にも `ON (RESTART APP)` と出ます）。


> **a3 追加（SteamVRダッシュボード設定UI）**: アプリをSteamVR上に正式に
> 乗せ、`CreateDashboardOverlay` でSteamVRダッシュボード内にクレイアの
> 設定パネルを表示できるようにしました。システムボタンでダッシュボードを
> 開き、下部のタブ列からクレイアのアイコン（黒パンサー）を選ぶと設定UIが
> 出ます。会話の開始/終了・ミュート、アダプタ切替（logging/hotkey）、
> 左右どちらの手に付けるか、パネルサイズ、配置リセット、手首パネルの
> 表示/非表示、SteamVR起動時の自動起動をVR内から変更でき、変更は即時反映
> ＋ `kleia.cfg` へ自動保存されます（自動起動はSteamVR側に保存）。
> ホットキー表示・ボタン割り当て説明・バージョン表示に加え、ボタン入力が
> アプリに届いているかの入力診断（ACTIVE/INACTIVE・押下状態・
> グローバル入力設定ON/OFF・最後のイベント）も表示します。
> ダッシュボード内では常に入力フォーカスがあるため、ダッシュボード外の
> ボタン操作が効かない状態でも、ここから確実に操作・切り分けができます。
> 手首パネルはダッシュボード表示中も併存します（サイズ/手の変更が
> その場で見えます。邪魔な場合は設定UIの「PANEL: OFF」で隠せます）。
> 詳しくは「SteamVRダッシュボード設定UI（a3）」節を参照してください。
>
> **a2 修正（レーザーを当てていない時のボタン操作）**: コントローラーの
> ボタンによる会話操作（プッシュトゥトーク／会話の開始・終了／ミュート）が、
> レーザーポインターをパネルに当てている時にしか効かない問題を修正しました。
> 原因は、SteamVR Inputのアクションセットを通常優先度（0）で有効化していたため、
> オーバーレイアプリには入力フォーカスがある時（レーザーがパネルに当たっている時）
> しかボタン入力が届かなかったことです。a2では会話用アクションセット
> （`/actions/kleia`）を分離してオーバーレイ・グローバル優先度
> （`k_nActionSetOverlayGlobalPriorityMin`）で常時有効化し、レーザーを
> 当てていない状態でもボタンが効くようにしました。掴み移動などの
> パネル操作は別セット（`/actions/kleia_panel`）で通常優先度のままなので、
> 右トリガー等をゲームから奪いません。
> なお、この優先度帯はSteamVRの開発者設定
> 「Enable global input from overlays (Experimental)」
> （SteamVR設定 → 高度な設定を表示 → 開発者）で制御されます。
> a2でもボタンがレーザー照射時にしか効かない場合は、この設定をONにして
> アプリを再起動してください。起動ログに
> `SteamVR global overlay input (globalActionSetPriority): ON/OFF` と
> ボタン入力の到達ログ（`[kleia] input push_to_talk: ACTIVE ...` /
> `pressed` / `released`）が出るので、確認に使えます。
> ※ パネル操作アクションのパスが `/actions/kleia_panel/...` に変わったため、
> 掴み移動等をカスタムバインドしていた場合は再設定が必要です
> （会話操作のパスは従来通りです）。
>
> **v0.2.2 修正（表示切替時の瞬間的な消失）**: パネルの表示内容が
> 切り替わる瞬間に一瞬だけパネルが消える問題を修正しました。原因は
> `SetOverlayRaw` が呼び出しのたびに新規テクスチャとして扱われ
> （寸法を毎回渡す仕様）、SteamVR側でテクスチャの再確保・再アップロードが
> 起きて1フレーム空白になることでした。v0.2.2では、永続的なD3D11
> テクスチャを確保し、内容だけを in-place 更新（`UpdateSubresource`）して
> DXGI共有ハンドルで `SetOverlayTexture` に渡す方式に変更しています。
> テクスチャの再確保が起きないため、状態遷移やホバーハイライトの
> 切替でもパネルは消えません。D3D11が使えない環境では従来の
> `SetOverlayRaw` に自動フォールバックします（その場合は瞬間的な消失が
> 残ります。起動ログの `panel texture path:` でどちらか確認できます）。
>
> **v0.2.1 修正（点滅バグ）**: レーザーポインターをパネルに当てると
> ウィンドウが激しく点滅する問題を修正しました。原因は、ポインターの
> 座標が1px動くたびにパネルを再描画して `SetOverlayRaw` でテクスチャを
> 再転送していたこと（手の震えで毎秒約90回、しかも描画内容は
> ホバー中のボタンでしか変わらないため同一画像の再転送）でした。
> v0.2.1では、ホバーはボタン単位でのみ変化扱い（境界ヒステリシス付き）、
> 描画結果が前フレームと同一なら転送をスキップし、転送頻度にも
> 上限（最大約30回/秒）を設けています。

Steam Frameを使いながら、VRの中からクレイア（Muse）に話しかけるための
SteamVRオーバーレイアプリの第一プロトタイプです。

- 左手（設定で右手も可）のコントローラーに追従する手首パネル
- コントローラーのボタンを押している間だけ話しかける「プッシュトゥトーク」
- パネル自体もレーザーポインターでクリック可能（START/END、HOLD TALK、MIC）
- **パネル下部のグリップバーを掴んでドラッグ移動**できる（v0.2）。
  パネルはコントローラーに追従したまま、離した位置が新しい
  「コントローラーに対する相対位置」として確定する。次回起動時も復元され、
  パネル右下の「RESET」ボタンで既定位置に戻せる
- 状態表示：IDLE / LISTENING / SPEAKING / MUTED ＋字幕ライン
- **SteamVRダッシュボードに設定UI**（a3）。システムボタン → クレイアの
  タブから、各種設定と入力診断をVR内で確認・変更できる

![パネルプレビュー（LISTENING）](preview_listening.png)
![パネルプレビュー（掴んで移動中）](preview_grabbing.png)
![ダッシュボード設定UIプレビュー](preview_dashboard.png)

## ⚠️ 正直な注意：まだ「本物のクレイア」とは直結していません

現時点で、外部アプリからこのClaude（記憶・人格を持ったクレイア本人）に
直接つなぐ公式APIは確認できていません。そのため本プロトタイプは、

1. **オーバーレイUI＋コントローラー入力＋状態機械**（完成・テスト済み）
2. **連携アダプタ**（差し替え可能な接続口）

までを作ったものです。アダプタは2種類あります。

| アダプタ | 動作 |
|---|---|
| `logging`（初期値） | イベントをコンソールに記録するだけ。何にも接続しない安全な確認用 |
| `hotkey` | 設定したOSホットキーを送信（Windowsでは実際に送信）。PCで開いてVR内にピン留めした **Muse Web版の音声会話ウィンドウ** をボタン操作で駆動するための橋渡し |

将来、公式APIや音声ブリッジが使えるようになったら、アダプタを1つ追加するだけで
UI・入力・状態機械はそのまま使える設計にしてあります。

## 構成

```
include/kleia/   プラットフォーム非依存コア（状態機械・パネル描画・
src/             アダプタ・設定・a18改名の移行）＋ OpenVRシェル（main.cpp）
                 （内部名は歴史的経緯で kleia のまま。a18の項参照）
assets/input/    SteamVR Input アクションマニフェスト＋既定バインディング
                 （frame_controller / oculus_touch / knuckles）
assets/steamvr-voice-interface-for-muse.vrmanifest  SteamVRアプリ登録用マニフェスト
tests/           ヘッドレス単体テスト（ヘッドセット不要）
steamvr-voice-interface-for-muse.cfg.example  設定ファイルの例
```

コアはC++17のみでOS依存がありません。Windows PCでもSteam Frame単体
（SteamOS / ARM64）でも同じコードが使えます。差し替えるのは
`src/main.cpp` のOpenVRシェル部分だけです。

## バージョン表記（アルファ版）

現在はアルファ段階のため、バージョンは **a＋数字**（a1、a2、…）で表記します。
リリースのたびに数字を1つ増やします。

- 最新版：**a18**（ファイル名をプロジェクト名へ改名＋旧名からの自動移行）
- 実行用zip：`steamvr-voice-interface-for-muse-win64-a18.zip`
  （展開フォルダは `steamvr-voice-interface-for-muse-a18\`。複数バージョンを並べて置けます）
- ソースzip：`steamvr-voice-interface-for-muse-a18.zip`
- exe名は `steamvr-voice-interface-for-muse.exe` で固定です（a18で改名。
  旧名 `kleia-vr-overlay.exe` のコピーは旧名zipに入っており、
  起動時に新名exeへ転送するので旧ショートカットも切れません）。
  リリースには旧名zip（`kleia-vr-overlay-win64-a18.zip`）も
  併せて添付します。a17以前のアプリ内アップデートが旧zip名
  しか探せないためです（手動ダウンロードは新名zipでOK）。
  バージョンはzip名・展開フォルダ名・起動ログ・`--version` に加え、
  手首パネル右上隅とダッシュボードUI右下隅の常時表示でも確認できます（a4）。
- バージョン番号の正はプロジェクト直下の `VERSION` ファイルです。
  次のリリースでは `VERSION` を次の番号（例：`a19`）に書き換えて
  `tools/package-release.sh` を実行すると、起動ログ表示と
  zipファイル名に自動で反映されます。
- バージョン表記のない旧zip（`kleia-vr-overlay-win64.zip` 等）は
  a1以前のものなので、最新版は上記の a18 付きファイルを使ってください。

## ビルド済みバイナリの使い方（Windows x64）

`steamvr-voice-interface-for-muse-win64-a18.zip` に、ビルド済みの実行ファイル一式が入っています。
展開すると `steamvr-voice-interface-for-muse-a18\` フォルダができます。
Visual StudioやCMakeは不要です。

1. zipを好きなフォルダに展開する（`steamvr-voice-interface-for-muse.exe`、`openvr_api.dll`、
   `assets\`、`steamvr-voice-interface-for-muse.cfg.example` が入っています）
2. SteamVRを起動し、Steam FrameをPCに接続（ストリーミング）する
3. `steamvr-voice-interface-for-muse.exe` をダブルクリックで実行する
4. 左コントローラーの近くにクレイアのパネルが出るはずです。
   システムボタンでSteamVRダッシュボードを開くと、下部のタブ列に
   クレイアのアイコンが出て、設定UIを開けます（a3）
5. 終了はコンソールで Ctrl+C

設定を変える場合は `steamvr-voice-interface-for-muse.cfg.example` を `steamvr-voice-interface-for-muse.cfg` にコピーして編集してください。
a17以前から更新した場合は、旧 `kleia.cfg` が初回起動時に自動で
新名へコピーされます（旧ファイルも残ります）。

- 依存DLLは同梱の `openvr_api.dll` とWindows標準DLLのみです
  （ランタイムは静的リンク済み。VC++再頒布可能パッケージも不要）。
- 初回実行時にWindows SmartScreenの警告が出る場合があります
  （未署名バイナリのため）。「詳細情報」→「実行」で起動できます。
- ヘッドセットなしの確認：コマンドプロンプトで
  `steamvr-voice-interface-for-muse.exe --demo`（状態遷移の確認）や
  `steamvr-voice-interface-for-muse.exe --preview out.png --state listening`（パネル画像出力）。
- このバイナリはLinux上でMinGW-w64によりクロスコンパイルしたものです。
  再ビルドする場合は `tools/toolchain-mingw64.cmake` を参照してください。

## SteamVRダッシュボード設定UI（a3）

アプリ起動中、SteamVRダッシュボード（システムボタンで開く画面）の
下部タブ列にクレイアのアイコン（黒パンサーのサムネイル）が表示されます。
それを選ぶと設定パネルが開きます。

![ダッシュボード設定UI](preview_dashboard.png)

### 開き方・表示される条件

1. SteamVRを起動し、`steamvr-voice-interface-for-muse.exe` を実行する
   （起動時にアプリマニフェスト `assets/steamvr-voice-interface-for-muse.vrmanifest` が
   SteamVRへ登録されます。`is_dashboard_overlay: true`）
2. コントローラーのシステムボタンでダッシュボードを開く
3. 下部のタブ列からクレイアのアイコンを選ぶ

- タブはアプリが**起動している間だけ**表示されます。SteamVR起動時に
  自動で立ち上げたい場合は、設定UIの「AUTO START: ON」にしてください
  （SteamVR側に保存され、次回SteamVR起動時から自動起動します）。
- タブが出ない場合は、コンソールログの
  `dashboard overlay created` / `CreateDashboardOverlay failed` と
  `AddApplicationManifest -> 0`（0が成功）を確認してください。
  SteamVRより先にアプリを起動した場合は、SteamVR起動後に
  アプリを再起動してください。

### 設定項目（即時反映＋自動保存）

| 項目 | 内容 |
|---|---|
| START / END、MUTE | 会話の開始/終了、ミュート（手首パネルと同じ操作） |
| ADAPTER: LOGGING / HOTKEY | 連携アダプタ切替。会話状態は引き継がれます |
| WRIST PANEL HAND: LEFT / RIGHT | 手首パネルを付ける手 |
| WRIST PANEL SIZE: − / ＋ | パネル幅 0.16〜0.60m（0.04m刻み） |
| RESET POS | 追従位置を既定に戻す |
| PANEL: ON / OFF | 手首パネルの表示/非表示 |
| AUTO START: ON / OFF | SteamVR起動時の自動起動（SteamVR側に保存） |
| ENABLE GLOBAL INPUT / GLOBAL INPUT: ON | SteamVR開発者設定「Enable global input from overlays」のON/OFF（a4）。レーザーを当てていない時のボタン操作に必要。押した時だけ書き換えます |

右側にはホットキー表示、既定のボタン割り当て説明、バージョン、
そして**入力診断（INPUT DIAGNOSTICS）**を表示します。

### 入力診断の見方（ボタンが効かない時の切り分け）

- 各アクション（PUSH TO TALK / START・END / MUTE）が
  **ACTIVE** なら、そのボタン入力はアプリに届いています。
  押すと **PRESSED** と表示され、最後のイベントも残ります。
- ダッシュボードを閉じた状態（レーザーをパネルに当てていない状態）で
  **INACTIVE** になる場合は、SteamVR側でグローバル入力が許可されて
  いません（`GLOBAL INPUT: OFF` と表示されます）。入力診断の下の
  **「ENABLE GLOBAL INPUT」ボタン** を押すと、その場でSteamVR設定を
  ONに書き換えます（a4。手動なら SteamVR設定 → 高度な設定を表示 →
  開発者 → 「Enable global input from overlays (Experimental)」）。
  有効化してもINACTIVEのままならアプリを再起動してください
  （診断表示が `GLOBAL INPUT: ON (RESTART APP)` になります）。
  なお、この設定をONにすると、割り当てたボタン（左バンパー・十字キー等）は
  ゲーム側では無効になります（オーバーレイが優先して受け取るため）。
  戻したい場合は同じボタンをもう一度押してOFFにしてください。
- ACTIVEなのに押しても反応しない場合は、SteamVRの
  コントローラーバインディング画面で、このアプリの割り当てを
  確認してください。

ダッシュボード表示中も手首パネルは併存します（サイズや手の変更が
その場で確認できます）。邪魔な場合は「PANEL: OFF」で隠してください。


## Windows PCでビルド＆実行（Steam Frameへストリーミングする想定）

必要なもの：Visual Studio 2022（C++ワークロード）、CMake 3.20以上、SteamVR。

```powershell
git clone <このプロジェクト>
cd SteamVR_voice_interface_for_muse
cmake -S . -B build -A x64
cmake --build build --config Release
```

- 初回ビルド時にOpenVR SDKをGitHub（ValveSoftware/openvr）から自動取得します。
  既にSDKがある場合は `-DKLEIA_OPENVR_DIR=C:\path\to\openvr` で指定できます。
- `build\Release\steamvr-voice-interface-for-muse.exe` と `openvr_api.dll`、`assets\` が揃います。

実行手順：

1. SteamVRを起動し、Steam FrameをPCに接続（ストリーミング）する
2. `steamvr-voice-interface-for-muse.exe` を実行する
3. 左コントローラーの近くにクレイアのパネルが出るはずです
4. 終了はコンソールで Ctrl+C（SteamVR側からの終了要求にも対応）

ヘッドセットなしの確認用モードもあります。

```powershell
steamvr-voice-interface-for-muse.exe --demo                                  # 擬似ボタン列で状態遷移を確認
steamvr-voice-interface-for-muse.exe --preview out.png --state listening     # パネル画像を書き出し
```

## コントローラー割り当て（既定）

SteamVR Inputのアクションとして定義しているので、SteamVRの
「コントローラーバインディング」画面から自由に変更できます。

| 操作 | Steam Frame | Oculus Touch | Index (Knuckles) |
|---|---|---|---|
| 話しかける（長押し） | 左バンパー | 左グリップ | 左グリップ |
| 会話の開始／終了 | 左十字キー上 | 左Y | 左B |
| マイクのミュート | 左十字キー下 | 左X | 左A |

※ バインディングファイルは出発点です。実機で認識されない場合は、
SteamVRのバインディング画面でこのアプリ（SteamVR Voice Interface for Muse）を選んで割り当て直してください。
その結果を教えてもらえれば、既定バインディングを修正します。

パネル上のボタンも反対の手のレーザーポインターで押せます
（HOLD TALKは押している間だけ有効）。

## パネルの移動（グリップドラッグ、v0.2）

パネルは常にコントローラー（手首）に追従します。掴んで動かすと、
その**追従する位置（コントローラーに対する相対位置・向き）**自体を
自由に変更できます。部屋の空中に固定されるわけではありません。

1. 反対の手のレーザーポインターで、パネル下部の **グリップバー**
   （「HOLD GRIP BAR TO MOVE PANEL」と書かれた帯）をポイントする。
   ポイントするとバーが明るくなります。
2. **トリガー（またはグリップ）を押したまま**手を動かすと、パネルが
   手に追従して移動します。掴んでいる間バーは琥珀色になり、
   「MOVING... RELEASE TO SET」と表示されます。
   手を前後させれば距離も変わり、手首をひねれば向きも変えられます。
   掴んだままスティックを上下に倒しても距離を調整できます
   （上＝遠ざける、下＝近づける。0.15〜2.5mでクランプ）。
3. ボタンを離すと、その位置・向きが **コントローラーに対する新しい
   相対位置（オフセット）** として確定し、以後はその位置で
   コントローラーに追従し続けます。オフセットは `steamvr-voice-interface-for-muse.cfg` に
   自動保存され、次回起動時も同じ相対位置で出ます。
4. 既定の位置に戻すには、パネル右下の **「RESET」ボタン** をクリック
   （位置を変更していると琥珀色で表示）、またはリセットアクション
   （Steam Frame：左十字キー左、Touch/Knuckles：左スティック押し込み）。

| 操作 | Steam Frame | Oculus Touch | Index (Knuckles) |
|---|---|---|---|
| パネルを掴む（長押し） | 右トリガー | 右グリップ | 右グリップ |
| 距離調整（掴み中） | 右スティック上下 | 右スティック上下 | 右スティック上下 |
| 既定位置にリセット | 左十字キー左 | 左スティック押し込み | 左スティック押し込み |

※ 掴みはグリップバーをポイントしている時だけ始まります（ボタン操作と
競合しません）。Steam Frameのスティック入力名（`joystick`）は未確認のため、
距離調整が効かない場合はバインディング画面で割り当て直してください。
手を前後させる方法は常に使えます。

## Muse Web版音声会話と組み合わせる場合

1. PCのブラウザでMuseを開き、音声会話を開始しておく
2. XS OverlayやSteamVRデスクトップでそのウィンドウをVR内にピン留めする
3. `steamvr-voice-interface-for-muse.cfg.example` を `steamvr-voice-interface-for-muse.cfg` にコピーし、`adapter = hotkey` に変更
4. `talk_hotkey` 等を、そのウィンドウ／マクロツールが受け付けるキーに合わせる

※ Muse Web版側に「押している間だけ話す」ホットキーが用意されているかは
未確認です。ここは実機・実画面で一緒に確認したいポイントです。
うまくいかない場合は、ミュート切り替えだけホットキー化する等の代替案を検討します。

## 設定（steamvr-voice-interface-for-muse.cfg）

`steamvr-voice-interface-for-muse.cfg.example` を参照。パネルの大きさ・位置・傾き（`offset_*` / `tilt_degrees`）、
左右どちらの手に付けるか、アダプタとホットキーを変更できます。
パネルの向き・位置は実機で見ながら調整する前提の初期値です。

掴んで変更した追従位置（コントローラー相対オフセット）は
`wrist_offset_pos_*` / `wrist_offset_quat_*` として同じ `steamvr-voice-interface-for-muse.cfg` に
自動保存されます（`steamvr-voice-interface-for-muse.cfg` が無ければ作成されます。
他の設定行は保持されます）。手で編集する必要はありません。
既定位置に戻したい場合はパネルの「RESET」ボタンか、
これらの行の削除で戻せます。

ダッシュボード設定UIで変更した項目（`adapter` / `browser_kind` / `hand` /
`panel_width_meters` / `start_visible`）も同じ `steamvr-voice-interface-for-muse.cfg` に
自動保存されます（他の行は保持）。ホットキーはダッシュボードでは
表示のみで、変更は `steamvr-voice-interface-for-muse.cfg` の編集で行います。

## テスト

```bash
cmake -S . -B build -DKLEIA_WITH_OPENVR=OFF
cmake --build build
./build/steamvr_voice_interface_for_muse_tests   # 状態機械・ホットキー・パネル/ダッシュボード描画・掴み移動/配置・設定保存・PNG出力
ctest --test-dir build
```

## Steam Frame単体へのロードマップ

将来Steam Frame単体（SteamOS、ARM64）で動かすための道筋です。
コア（状態機械・描画・アダプタ・ブラウザ検出/起動）は
プラットフォーム非依存に分離済みで、Windows専用なのは
デスクトップ設定ウィンドウ（単体版ではオミット前提）と
D3D11テクスチャ提示・ホットキー送信だけです。

### ブラウザ連携（Chromium、a10で準備済み）

単体版でも方式は同じです。SteamOS上のChromiumを専用プロファイル＋
ループバック限定リモートデバッグポート付きで起動し、CDPで
Muse Webを操作します。a10時点で以下が揃っています。

- Linuxでのブラウザ検出は Chromium > Chrome > Edge の優先順位で、
  PATHと `/usr/bin` 等を探索します。見つからない場合は
  `browser_executable`（設定）か
  `STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE`（環境変数。
  旧名 `KLEIA_BROWSER_EXECUTABLE` も可）でChromiumの実パスを
  指定できます。
- プロファイルは `~/.local/share/steamvr-voice-interface-for-muse/browser-profile-chromium`
  （XDG_DATA_HOMEがあればそちら。a18以前の
  `~/.local/share/kleia-vr-overlay/` は初回使用時に自動で
  移動します）。初回はChromiumウィンドウで
  ログイン＋マイク許可が必要です。ログイン待ち中はページに
  干渉しないa9の対策がそのまま効きます。
- 起動は fork+exec（setsidで分離）で、CDP接続はループバック
  ソケットのみ。Linux x86_64では偽Chromium（モックCDP）相手に
  起動→接続→開始/ミュート/終了の実通信を検証済みです。

単体版で想定される制約・未確認事項:

- **Chromiumの入手経路**: SteamOSにChromiumが標準で入っているか、
  デスクトップモードでの追加インストール（flatpak等）が必要かは
  実機確認が必要です。flatpak版は実行ファイルがラッパーになるため、
  `browser_executable` にラッパースクリプトを指定する形になる
  可能性があります。
- **ウィンドウ表示**: ログイン用ChromiumウィンドウをVR内にどう
  見せるか（SteamVRデスクトップ表示か、別オーバーレイか）は
  単体ランタイム次第です。ログイン後はウィンドウが見えなくても
  CDP操作は継続します（背景スロットル無効化フラグ付き）。
- **マイク許可**: 初回許可をVR内ブラウザで出せるか。難しい場合は
  `browser_extra_args` にメディア許可系フラグを足す逃げ道を
  用意していますが、セキュリティとのトレードオフがあるため
  既定には入れていません。
- **aarch64ビルド**: `tools/toolchain-linux-aarch64.cmake` を
  用意しましたが、この開発環境にはaarch64-linux sysrootが無く
  **未検証**です。OpenVR SDKの `lib/linuxarm64/libopenvr_api.so`
  の有無も含め、実機/実SDKでの確認が必要です。

### オーバーレイシェル

1. **単体でOpenVRオーバーレイが使えるか実機確認**
   Steam Frame単体のSteamVRランタイムが、サードパーティ製オーバーレイ
   （`VRApplication_Overlay`）とSteamVR Inputを受け付けるかを確認する。
   受け付けば、本アプリをARM64向けにビルドし、デスクトップモードから
   配置するだけで済む可能性があります（ダッシュボード設定UIも
   そのまま使える想定。デスクトップ設定ウィンドウはオミット）。
2. **使えない場合の代替シェル**
   - OpenXRのコンポジションレイヤー（`XR_KHR_composition_layer_quad`）で
     パネルを描くネイティブアプリ。ただし「他のVRアプリの上に重ねる」ことが
     単体環境で許されるかは要確認。ブラウザ連携アダプタはそのまま
     流用できます。
   - WebXRページとして実装し、Steam FrameのChromium（SteamOS 0.5でWebXR有効）で
     開く。ゲームと同時表示はできないが、単体で完結する。
3. **音声連携の残課題**
   - 公式API／音声ブリッジが提供されれば、アダプタを実装して直結する
   - Linux側のホットキー送信は現状ログ出力のみ（browserアダプタが
     本命のため優先度は低め）。uinput/ydotool等での実装が候補

## 既知の制限（v0.2）

- パネルのUI表示は実機（Steam Frame＋SteamVR）で確認済みです。
  v0.2のグリップドラッグ（掴み判定、ポインター追従、スティック距離調整、
  バインディング認識）は実機未確認です。うまく掴めない場合はコンソールの
  `[kleia] grab ...` ログを教えてください。
- パネル内の文字は英字のみ（内蔵5x7フォント）。日本語表示には
  フォント描画（stb_truetype等）の導入が必要です。
- クレイアの姿は簡易アイコン表示です。アバター画像や3D表示は今後の課題。
- 字幕は状態表示のみで、実際の会話内容は表示されません（連携先の
  フィードバックが取れるようになったら `AdapterSpeakingStarted` 等の
  受け口は用意済み）。
- Windows以外のホットキー送信は未実装（ログ出力のみ）。

## ライセンスメモ

OpenVR SDKはビルド時に取得し、本リポジトリには含めていません。
同梱する場合はValveのライセンス条件を確認してください。
