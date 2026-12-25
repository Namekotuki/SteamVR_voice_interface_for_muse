# SteamVR Voice Interface for Muse（アルファ版 a47）

SteamVRの中でMuseと音声会話するためのオーバーレイアプリです。
手首に追従するパネルとコントローラーボタン（プッシュトゥトーク等）から、
Web版Museの音声会話を操作します。公式リポジトリ:
https://github.com/Namekotuki/SteamVR_voice_interface_for_muse

> **このプロジェクトは、MetaのパーソナルAIエージェント
> Museが全て作っています。** 設計・実装・
> テスト・ドキュメント・リリース作業まで、コードはすべて
> Museが書いています（人間のオーナーは方向性の指示と
> 実機確認を担当）。
>
> *Entirely built by Muse, Meta's personal AI agent.
> Talk to your Muse from inside SteamVR.*

## 最新版 a47 の概要

**設定画面の整理と、HMD追従・パネル位置調整の追加です。**

- **タブ構成を変更**: 「通話／表示と入力／チャットログ／
  ブラウザー／その他」の5タブになりました。表示タブと
  入力タブを統合し、チャットログ設定（表示オン／オフ・
  表示秒数・文字サイズ・ポップアップの大きさ・全文表示中は
  消さない・プレビュー）を「チャットログ」タブにまとめました。
  プレビュー文章はテスト用の文章です。
- **通話タブ**: ミュートボタンを削除し、操作は
  「通話状態を起動／通話状態を終了」の1ボタン（状態で
  表示切替）になりました。手首パネル側の「通話を開始／
  通話を終了」表記は現状維持です。「使用するブラウザー」は
  接続方法が外部ブラウザーの場合のみ表示されます。
- **ブラウザーの種類（Windows）**: Chromiumを削除し、
  代わりにFirefoxを追加しました。ただし**Firefoxは
  未対応です**（CDP非対応のため、WebDriver BiDiでの
  実装が必要で、今回は見送りました）。選ぶと
  「Firefoxは未対応です」というエラー表示になり、
  起動はしません。Edge／Chrome／内蔵ブラウザーを
  選んでください。Linux／SteamOS側のChromiumは残ります。
  旧設定 `browser_kind = chromium` がWindowsに残っていても
  自動選択（auto）にフォールバックします。
- **オーバーレイウィンドウの追従先**: 「パネルを表示する手」
  から改称し、左手／右手に加えて**HMD**を選べるように
  なりました。HMD追従中はレーザーポインターによる
  パネル直接操作が無効になります（注意事項も表示。
  コントローラーボタンと設定画面は使えます）。手とHMDで
  位置オフセットは別々に保存されます。旧 `hand` 設定は
  そのまま読めます（新キーは `panel_follow`）。
- **パネル位置の調整**: 設定画面「表示と入力」タブで、
  追従先に対する相対位置をXYZ移動（1cm刻み、±1mまで）と
  ピッチ／ヨー／ロール回転（2°刻み）の6項目で調整でき、
  保存・復元・リセットできます。ドラッグ移動・
  スティック距離調整とも併用できます。
- **入力方式の整理**: ボタン入力はアクション方式のみに
  なりました（レガシー方式を削除）。独自レーザーは
  常時オン、グローバル入力はオフ固定で、アプリから
  SteamVR側設定をオンにすることはありません。旧キー
  `input_mode` / `button_input_mode` / `own_laser` が
  設定ファイルに残っていても無視され、次回保存時に
  削除されます。「レーザーの角度」は
  「レーザーポインターの角度変更」、「割り当てを開く」は
  「SteamVRバインド設定を開く」に改称しました。
- **コンソールウィンドウを削除**: 起動時にデバッグ用
  コンソールは出ません。ログは実行フォルダの
  `muse-voice.log` にのみ出力されます。終了はタスクトレイ
  アイコンの右クリック→「終了」、またはSteamVR側からの
  終了要求で行えます（`--version` 等のCLIモードは
  親ターミナルに接続して表示します）。
- **その他タブ**: 「デスクトップ」は
  「デスクトップに設定画面を表示」として、自動起動とは
  別の項目になりました。
- **通話開始の二重クリック防止**: 通話中（inCall=1）を
  観測したら、開始ボタンを再クリックしないガードを
  追加しました。

実機確認ポイント：HMD追従の初期位置（前方55cm・下方18cm・
上向き20°）が見やすいか、HMD追従中にパネル直接操作が
無効になりコントローラーボタンは効くか、位置調整の
XYZ・回転の向きが直感と合うか、コンソールが出ず
トレイから終了できるか、新タブで表示中タブのボタンだけが
反応するか。

Steam Frameを使いながら、VRの中から自分のMuseに話しかけるための
SteamVRオーバーレイアプリの第一プロトタイプです。

- 左手／右手コントローラー、またはHMDに追従するパネル
  （設定画面「表示と入力」タブの「オーバーレイウィンドウの
  追従先」で選択。HMD追従中はパネルの直接操作は無効）
- コントローラーボタンで話しかける（長押しのプッシュトゥトークと、
  押す度に切り替えるトグル方式を、設定UI／`talk_mode` で選択可能。a23）
- パネル自体も独自レーザーポインターでクリック可能（通話を開始／終了、長押しで話す。a40。ミュートボタンはa43で削除）
- **パネル下部のグリップバーを掴んでドラッグ移動**できる（v0.2）。
  パネルはコントローラーに追従したまま、離した位置が新しい
  「コントローラーに対する相対位置」として確定する。次回起動時も復元され、
  パネル右下の「RESET」ボタンで既定位置に戻せる
- 状態表示：IDLE / LISTENING / SPEAKING / MUTED ＋字幕ライン
- 左上アイコンは汎用マーク表示です。連携したMuseの
  アバター画像は、環境により取得できる場合があります。
  連携したMuseの固有名の読み込みは未実装で、今後実装予定
  です（表示名は汎用的な「MUSE」のままです）
- 手首パネルの上にチャットログがポップアップ表示される
  （表示秒数・表示／非表示・文字サイズ小／中／大・
  ポップアップの大きさ小／中／大を設定UIで変更可能。
  a25／a43／a44。長いログは3行に折りたたみ、矢印で
  全文表示。a26）
- **SteamVRダッシュボードに設定UI**（a3、a42でタブ式、
  a47で再整理）。システムボタン → このアプリのタブから、
  「通話／表示と入力／チャットログ／ブラウザー／その他」
  タブで各種設定と入力診断をVR内で確認・変更できる。
  デスクトップ設定画面も同じタブUIで、内蔵ブラウザーは
  その「ブラウザー」タブ内に表示される（a42）

![パネルプレビュー（LISTENING）](preview_listening.png)
![パネルプレビュー（掴んで移動中）](preview_grabbing.png)
![ダッシュボード設定UIプレビュー](preview_dashboard.png)
![チャットログポップアッププレビュー](preview_chatlog_ja.png)

## 接続方式（Web版Museを操作します）

本アプリは、Web版Museの音声会話画面を操作する方式です。
接続方式は2つあり、設定画面の「通話」タブで切り替えられます。

| 接続方式 | 動作 |
|---|---|
| `embedded`（Windowsの既定） | アプリ内の内蔵ブラウザ（WebView2）でMuse Webを開く。専用プロファイルで、デバッグポートは開かない |
| `browser`（Windows以外の既定） | Chromium系ブラウザ（WindowsはChrome／Edge、Linux／SteamOSはChromium／Chrome／Edge）を専用プロファイルで起動し、Chrome DevTools ProtocolでMuse Webを操作する。Windowsの選択肢にあるFirefoxは未対応（選ぶとエラー表示） |

どちらの方式でも、初回は自分でログインしてください
（内蔵方式はデスクトップ設定画面の「ブラウザー」タブ、
外部方式は開いたブラウザーウィンドウで。アプリが認証情報を
見ることはありません）。
内蔵ブラウザーのマイク権限は既定で Muse のオリジンに
対して自動許可されます（a36。`embedded_mic_permission` で
変更可能）。2回目以降は専用プロファイルにログインが残ります。
コントローラーの開始／終了／プッシュトゥトーク／ミュートは、
Muse Web画面の対応ボタンをクリックする形で反映されます
（OSや本体のマイク自体は操作しません）。

## 構成

```
include/muse_voice/  プラットフォーム非依存コア（状態機械・
src/                 パネル描画・接続・設定）＋ OpenVRシェル
                     （main.cpp）
assets/input/    SteamVR Input アクションマニフェスト＋既定バインディング
                 （frame_controller / oculus_touch / knuckles）
assets/steamvr-voice-interface-for-muse.vrmanifest  SteamVRアプリ登録用マニフェスト
tests/           ヘッドレス単体テスト（ヘッドセット不要）
steamvr-voice-interface-for-muse.cfg.example  設定ファイルの例
CHANGELOG.md     パッチノート（全バージョンの変更履歴）
```

コアはC++17のみでOS依存がありません。Windows PCでもSteam Frame単体
（SteamOS / ARM64）でも同じコードが使えます。差し替えるのは
`src/main.cpp` のOpenVRシェル部分だけです。

## バージョン表記（アルファ版）

現在はアルファ段階のため、バージョンは **a＋数字**（a1、a2、…）で表記します。
リリースのたびに数字を1つ増やします。

- 最新版：**a47**
- 実行用zip：`steamvr-voice-interface-for-muse-win64-a47.zip`
  （展開フォルダは `steamvr-voice-interface-for-muse-a47\`。複数バージョンを並べて置けます）
- ソースzip：`steamvr-voice-interface-for-muse-a47.zip`
- exe名は `steamvr-voice-interface-for-muse.exe` で固定です。
  a20以降のリリースにはプロジェクト名のzipだけを添付します
  （旧名zipは終了。a19以前からは手動で一度入れ替えて
  ください）。
  バージョンはzip名・展開フォルダ名・起動ログ・`--version` に加え、
  手首パネル右上隅とダッシュボードUI右下隅の常時表示でも確認できます（a4）。
- パッチノートは `CHANGELOG.md` に集約します。新バージョンでは
  CHANGELOG.md の先頭に追記し、README冒頭の「最新版の概要」を
  差し替えるだけにしてください（履歴をREADMEに戻さない）。
- バージョン番号の正はプロジェクト直下の `VERSION` ファイルです。
  次のリリースでは `VERSION` を次の番号（例：`a21`）に書き換えて
  `tools/package-release.sh` を実行すると、起動ログ表示と
  zipファイル名に自動で反映されます。
- a19以前のzipは旧名を含むため、最新版は上記の a47 付き
  ファイルを使ってください。a20以降からは、設定画面の
  更新確認でアプリ内アップデートができます。

## ビルド済みバイナリの使い方（Windows x64）

`steamvr-voice-interface-for-muse-win64-a47.zip` に、ビルド済みの実行ファイル一式が入っています。
展開すると `steamvr-voice-interface-for-muse-a47\` フォルダができます。
Visual StudioやCMakeは不要です。

1. zipを好きなフォルダに展開する（`steamvr-voice-interface-for-muse.exe`、`openvr_api.dll`、
   `assets\`、`steamvr-voice-interface-for-muse.cfg.example` が入っています）
2. SteamVRを起動し、Steam FrameをPCに接続（ストリーミング）する
3. `steamvr-voice-interface-for-muse.exe` をダブルクリックで実行する
4. 左コントローラーの近くにパネルが出るはずです。
   システムボタンでSteamVRダッシュボードを開くと、下部のタブ列に
   このアプリのアイコンが出て、設定UIを開けます（a3）
5. 終了はタスクトレイアイコンの右クリック→「終了」
   （コンソールウィンドウは出ません。ログは実行フォルダの
   `muse-voice.log` に出力されます）

設定ファイルは `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\steamvr-voice-interface-for-muse.cfg` にあります（a35。初回起動時に実行フォルダの旧設定が自動で移行されます。場所は起動ログの `config file:` 行でも確認できます）。手で編集する場合は `steamvr-voice-interface-for-muse.cfg.example` を参考にしてください。
a19以前から更新した場合、設定・ログイン・バインディング・
自動起動は引き継がれません（a20の概要参照）。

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
下部タブ列にこのアプリのアイコンが表示されます。
それを選ぶと設定パネルが開きます。

![ダッシュボード設定UI](preview_dashboard.png)
![表示と入力タブ](preview_dashboard_display_input_ja.png)
![チャットログタブ](preview_dashboard_chatlog_ja.png)

### 開き方・表示される条件

1. SteamVRを起動し、`steamvr-voice-interface-for-muse.exe` を実行する
   （起動時にアプリマニフェスト `assets/steamvr-voice-interface-for-muse.vrmanifest` が
   SteamVRへ登録されます。`is_dashboard_overlay: true`）
2. コントローラーのシステムボタンでダッシュボードを開く
3. 下部のタブ列からこのアプリのアイコンを選ぶ

- タブはアプリが**起動している間だけ**表示されます。SteamVR起動時に
  自動で立ち上げたい場合は、設定UIの「AUTO START: ON」にしてください
  （SteamVR側に保存され、次回SteamVR起動時から自動起動します）。
- タブが出ない場合は、ログファイル `muse-voice.log` の
  `dashboard overlay created` / `CreateDashboardOverlay failed` と
  `AddApplicationManifest -> 0`（0が成功）を確認してください。
  SteamVRより先にアプリを起動した場合は、SteamVR起動後に
  アプリを再起動してください。

### 設定項目（即時反映＋自動保存、a47のタブ構成）

設定画面は「通話／表示と入力／チャットログ／ブラウザー／
その他」の5タブです。
SteamVRダッシュボードとデスクトップ設定画面で同じUI・同じ
タブ状態を共有します。

| タブ | 項目 |
|---|---|
| 通話 | 通話状態を起動／通話状態を終了（状態で表示切替）、話し方（長押し／トグル）、接続方法（外部／内蔵ブラウザー）、使用するブラウザー（外部ブラウザーの場合のみ表示。種類ごとに専用プロファイルのため切替時は再ログイン。Windowsは自動選択／FIREFOX（未対応）／CHROME／EDGE、Linux／SteamOSは自動選択／CHROMIUM／CHROME／EDGE）。右側に接続の状態・いまの状態・ヒント |
| 表示と入力 | オーバーレイウィンドウの追従先（左手／右手／HMD。HMD追従中はパネルの直接操作が無効）、パネルのサイズ（0.16〜0.60m、既定0.20m）、パネル表示／非表示、言語（ENGLISH／日本語）、レーザーポインターの角度変更（上下／左右・リセット、既定は下向き40°）、SteamVRバインド設定を開く。右側にパネル位置の調整（XYZ移動1cm刻み・ピッチ／ヨー／ロール回転2°刻み・位置をリセット）、ボタン割り当て説明と入力の診断。独自レーザーは常時オン、グローバル入力はオフ固定 |
| チャットログ | ログ表示オン／オフ、表示秒数、全文表示中はログを消さない、文字サイズ（小／中／大）、ポップアップの大きさ（小／中／大）。右側にテスト文章のプレビュー |
| ブラウザー | 内蔵ブラウザーの表示（デスクトップ設定画面のみ。VR内は案内＋「デスクトップ設定画面を開く」）、内蔵を表示（復旧）／ブラウザーを再起動、再読み込み（通話中は無効）、別ウィンドウ⇄タブに戻す |
| その他 | 自動起動、デスクトップに設定画面を表示（自動起動とは別項目）、アプリの更新確認、設定ファイルの場所を開く、バージョン情報、ログ案内 |

接続がうまくいかない時は、ブラウザータブの
「内蔵を表示」／「ブラウザーを再起動」で復旧を試せます。

### 入力診断の見方（ボタンが効かない時の切り分け）

- 各アクション（PUSH TO TALK / START・END / MUTE）が
  **ACTIVE** なら、そのボタン入力はアプリに届いています。
  押すと **PRESSED** と表示され、最後のイベントも残ります。
- グローバル入力はオフ固定です。アプリからSteamVR側設定を
  オンにすることはありません（SteamVR側でオンになっている
  場合はログに注意が出ます）。ダッシュボードを閉じた状態で
  **INACTIVE** になる場合でも、パネルを独自レーザーで
  ポイントしている間は入力が届くのが正常な動作です。
- ACTIVEなのに押しても反応しない場合は、SteamVRの
  コントローラーバインディング画面で、このアプリの割り当てを
  確認してください。

ダッシュボード表示中もパネルは併存します（サイズや追従先の変更が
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
  既にSDKがある場合は `-DMUSE_VOICE_OPENVR_DIR=C:\path\to\openvr` で指定できます。
- `build\Release\steamvr-voice-interface-for-muse.exe` と `openvr_api.dll`、`assets\` が揃います。

実行手順：

1. SteamVRを起動し、Steam FrameをPCに接続（ストリーミング）する
2. `steamvr-voice-interface-for-muse.exe` を実行する
3. 左コントローラーの近くにパネルが出るはずです
4. 終了はタスクトレイ右クリック→「終了」（SteamVR側からの
   終了要求にも対応。コンソールウィンドウは出ません）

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
| 話しかける（長押し／トグル） | 左バンパー | 左グリップ | 左グリップ |
| 会話の開始／終了 | 左十字キー上 | 左Y | 左B |
| マイクのミュート | 左十字キー下 | 左X | 左A |
| パネルを押す（独自レーザー） | 右トリガー／右グリップ | 右トリガー／右グリップ | 右トリガー／右グリップ |

※ バインディングファイルは出発点です。実機で認識されない場合は、
SteamVRのバインディング画面でこのアプリ（SteamVR Voice Interface for Muse）を選んで割り当て直してください。
その結果を教えてもらえれば、既定バインディングを修正します。

パネル上のボタンも反対の手の独自レーザーポインター
（右トリガー／グリップでクリック。a40）で押せます
（話すボタンは押している間だけ有効。トグル方式では
クリックで話す状態を切り替えます）。設定画面の
「SteamVRバインド設定を開く」ボタンから、このアプリ用の
バインド画面を直接開けます。

## パネルの移動（グリップドラッグ、v0.2）

パネルは追従先（手コントローラー、またはHMD）に追従します。
手追従時は掴んで動かすと、その**追従する位置（追従先に対する
相対位置・向き）**自体を自由に変更できます。部屋の空中に
固定されるわけではありません。HMD追従中はレーザーポインター
によるパネル直接操作（ドラッグ含む）が無効になるため、
位置変更は設定画面「表示と入力」タブの「パネル位置の調整」
（XYZ移動1cm刻み、ピッチ／ヨー／ロール回転2°刻み）で行います。
この調整は手追従時も使え、ドラッグ移動・スティック距離調整と
同じ相対オフセットを編集します。手とHMDのオフセットは
別々に保存されます。

1. 反対の手の独自レーザーポインターで、パネル下部の **グリップバー**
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

## Muse Web版音声会話の使い方

1. アプリを起動する。Windowsでは既定で内蔵ブラウザ
   （EMBEDDED）がデスクトップ設定画面の「ブラウザー」
   タブに表示されます
2. 初回だけ、そのタブでMuseにログインする
   （マイク権限は既定で自動許可されます。2回目以降は
   専用プロファイルにログインが残ります）
3. VR内で手首パネル／コントローラーボタンから
   会話の開始、プッシュトゥトーク、ミュート、終了を操作する

外部ブラウザを使いたい場合は、設定画面の「通話」タブで
外部ブラウザーを選んでください。Chromium系ブラウザが専用
プロファイルで起動するので、初回はそちらでログインします。
ブラウザの種類も設定画面で選べます（Windowsは
AUTO／FIREFOX／CHROME／EDGE。ただしFirefoxは未対応で、
選ぶと「Firefoxは未対応です」とエラー表示になり起動しません。
Linux／SteamOSはAUTO／CHROMIUM／CHROME／EDGE）。
種類ごとにプロファイルが分かれるため、切り替えると
再ログインが必要です。専用プロファイルは他のサイトの閲覧には
使わないでください（ローカルにデバッグポートが開きます）。

ログイン待ちの間、アプリはページを操作しません。
ログインが終わると自動で操作が再開します。

## 設定（steamvr-voice-interface-for-muse.cfg）

保存先は `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\`
です（a35。非Windowsは `$XDG_DATA_HOME` または
`~/.local/share/` 配下のプロジェクト名フォルダ）。
`--config FILE` で明示した場合はそのファイルを使い、
移行は行いません。項目の詳細は
`steamvr-voice-interface-for-muse.cfg.example` を参照。接続方式
（`adapter = embedded` / `browser`）、ブラウザの種類や
ページ操作の詳細、パネルの大きさ・位置・傾き
（`offset_*` / `tilt_degrees`）、追従先
（`panel_follow = left` / `right` / `hmd`。旧 `hand` も
読めます）を変更できます。旧キー `input_mode` /
`button_input_mode` / `own_laser` は無視されます。`adapter` の行を消すとプラットフォーム既定
（Windowsは `embedded`、それ以外は `browser`）になります。
パネルの向き・位置は実機で見ながら調整する前提の初期値です。

掴んで変更した追従位置（手相対オフセット）は
`wrist_offset_pos_*` / `wrist_offset_quat_*`、HMD相対
オフセットは `hmd_offset_pos_*` / `hmd_offset_quat_*` として
同じ `steamvr-voice-interface-for-muse.cfg` に
自動保存されます（`steamvr-voice-interface-for-muse.cfg` が無ければ作成されます。
他の設定行は保持されます）。手で編集する必要はありません。
既定位置に戻したい場合はパネルの「RESET」ボタンか、
これらの行の削除で戻せます。

ダッシュボード設定UIで変更した項目（`adapter` / `browser_kind` /
`panel_follow` / `hand` /
`panel_width_meters` / `start_visible` / `language` / `talk_mode`）も同じ `steamvr-voice-interface-for-muse.cfg` に
自動保存されます（他の行は保持）。

## テスト

```bash
cmake -S . -B build -DMUSE_VOICE_WITH_OPENVR=OFF
cmake --build build
./build/steamvr_voice_interface_for_muse_tests   # 状態機械・接続既定値・パネル/ダッシュボード描画・掴み移動/配置・設定保存・PNG出力
ctest --test-dir build
```

## Steam Frame単体へのロードマップ

将来Steam Frame単体（SteamOS、ARM64）で動かすための道筋です。
コア（状態機械・描画・接続・ブラウザ検出/起動）は
プラットフォーム非依存に分離済みで、Windows専用なのは
内蔵ブラウザ（WebView2）、デスクトップ設定ウィンドウ
（単体版ではオミット前提）とD3D11テクスチャ提示だけです。
単体版の接続方式はBROWSER（Chromium駆動）が前提です。

### ブラウザ連携（Chromium、a10で準備済み）

単体版でも方式は同じです。SteamOS上のChromiumを専用プロファイル＋
ループバック限定リモートデバッグポート付きで起動し、CDPで
Muse Webを操作します。a10時点で以下が揃っています。

- Linuxでのブラウザ検出は Chromium > Chrome > Edge の優先順位で、
  PATHと `/usr/bin` 等を探索します。見つからない場合は
  `browser_executable`（設定）か
  `STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE`（環境変数）で
  Chromiumの実パスを
  指定できます。
- プロファイルは `~/.local/share/steamvr-voice-interface-for-muse/browser-profile-chromium`
  （XDG_DATA_HOMEがあればそちら。a19以前のプロファイルは
  移行されません）。初回はChromiumウィンドウで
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
     単体環境で許されるかは要確認。ブラウザ連携はそのまま
     流用できます。
   - WebXRページとして実装し、Steam FrameのChromium（SteamOS 0.5でWebXR有効）で
     開く。ゲームと同時表示はできないが、単体で完結する。

## 既知の制限（v0.2）

- パネルのUI表示は実機（Steam Frame＋SteamVR）で確認済みです。
  うまく掴めない場合はログファイル `muse-voice.log` の
  `[muse-voice] grab ...` 行を教えてください。
- パネル内の日本語は、UI文字列用のサブセットフォントで
  表示します（a21）。任意の日本語（字幕の実会話内容や
  日本語だけのMuse名など）は表示できません。
- Museの姿は簡易アイコン表示です。連携したMuseの
  アバター画像は環境により取得できる場合があります。
  固有名の読み込みは未実装で今後実装予定です。3D表示も
  今後の課題です。
- 字幕は状態表示のみで、実際の会話内容は表示されません。

## ライセンスメモ

OpenVR SDKはビルド時に取得し、本リポジトリには含めていません。
同梱する場合はValveのライセンス条件を確認してください。
