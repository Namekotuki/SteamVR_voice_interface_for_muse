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

## 最新版 a18 の概要

ファイル名をプロジェクト名へ改名しました：exe／設定ファイル／
zip／SteamVRマニフェスト／プロファイルフォルダが
`steamvr-voice-interface-for-muse` 系になり、旧名からの移行
（設定コピー、プロファイル移動、旧名exeからの転送、旧名zipでの
アプリ内アップデート）は自動で行われます。SteamVRアプリキー
`com.kleia.vr-overlay` とアクションパスは、保存済みバインディングと
自動起動を守るため据え置きです。

実機確認ポイント：a17からのアプリ内アップデート、設定とログインの
引き継ぎ、旧ショートカット／自動起動、バインディングの保持。

**パッチノート（a18以前の全履歴）は [CHANGELOG.md](CHANGELOG.md)
にまとめています。** 今後のバージョンのパッチノートも
CHANGELOG.md の先頭に追記し、READMEには最新版の概要と
リンクだけを残す運用です。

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
CHANGELOG.md     パッチノート（全バージョンの変更履歴）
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
- パッチノートは `CHANGELOG.md` に集約します。新バージョンでは
  CHANGELOG.md の先頭に追記し、README冒頭の「最新版の概要」を
  差し替えるだけにしてください（履歴をREADMEに戻さない）。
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
