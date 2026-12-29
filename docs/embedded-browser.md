# 内蔵ブラウザ方式の比較と設計（a14）

ユーザーの質問への回答と設計記録:

> SteamVR用の君と会話するためのアプリだけど、今のところ
> WindowsだとEdgeを利用するシステムになっているね。
> ブラウザをChromeかFirefoxベースで内蔵することはできないかな？

> マイクのミュートは本体そのもののマイクをミュートする方式に
> なってる？ Museの会話インターフェイスにmuteのボタンが
> あったから、それを切り替える方式に出来るといいな。

## 結論

- **Windows: WebView2内蔵を実装した（`adapter = embedded`）**。
  アプリ自身のウィンドウの中でMuse webが動き、Edgeの
  ウィンドウ・プロファイル・デバッグポートは一切使わない。
- **Firefox/Gecko内蔵はできない**（下記）。
- **Steam Frame単体（Linux/SteamOS）向けの内蔵はCEFが候補**
  だが、配布サイズと検証コストが大きいため未実装。
  当面は既存のCDP方式（Chromium駆動）が単体化の本命。
- **マイクのミュートは、最初から一貫してWeb版Muse会話UIの
  muteボタンをクリックする方式**であり、OS／本体マイクは
  一切操作していない。内蔵方式でも同じボタンを同じJSで
  切り替える（下記「ミュート方式」）。

## 方式比較

| 方式 | エンジン | 追加配布サイズ | ライセンス | Windows | Linux/SteamOS | 操作方法 |
|---|---|---|---|---|---|---|
| CDP駆動（a8–a13、既存） | 外部Edge/Chrome/Chromium | 0 | — | ○ | ○（Chromium） | CDP `Runtime.evaluate` |
| **WebView2（a14採用）** | Edge/Chromium（Evergreenランタイム） | loader DLL 約195KB | SDKはBSD系（告知同梱） | ○（Win11標準搭載、Win10も大半に配信済み） | × | `ExecuteScript` |
| CEF | Chromium同梱 | libcef約120MB＋リソース約25MB＋サブプロセスexe | BSD | ○ | ○（x64/ARM64ビルドあり） | `ExecuteJavaScript`／CefMessageRouter等 |
| Gecko/Firefox | Gecko | — | MPL | × | × | 埋め込みAPIなし |
| Servo | Servo | 数十MB級（要検証） | MPL | △ | △ | 実験的。WebRTC/音声会話の実用性未確認 |

### WebView2

- EvergreenランタイムはWindows 11に標準搭載、対象の
  Windows 10にも配信済み。アプリは `WebView2Loader.dll`
  （x64で約195KB）だけ同梱すればよい。Fixed Version
  （ランタイム同梱）は250MB超になるため使わない。
- `ExecuteScript` で既存の `buildBrowserActionJs` をそのまま
  実行できるため、ボタン探索・ログイン待ち・a13のPTT
  ミュートゲートをCDP方式と共有できる。ただし
  `ExecuteScript` はPromiseを待たないので、クリック後に
  ページ更新を待つ既存JSの結果は
  `window.__museVoiceResult` 経由でポーリング取得する
  （`buildEmbeddedActionJs`）。
- マイク許可は `PermissionRequested` イベントで制御。
  既定はランタイムの許可プロンプトを内蔵ウィンドウに出す。
  `embedded_mic_permission = allow` の場合のみ、設定した
  Museオリジンへのマイク許可を自動許可する（他オリジン・
  カメラ等は常にプロンプト）。
- 音声出力のため `--autoplay-policy=no-user-gesture-required`
  を環境オプションで渡す（通話開始がコントローラー操作で、
  ページ側からユーザー操作に見えないため）。
- デバッグポートを開かないので、CDP方式にあった
  「ローカルの他プロセスが専用プロファイルを操作できる」
  注意点が消える。
- プロファイルは専用
  （`%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\embedded-profile`。a19以前のプロファイルは移行されません）。
  Edge側のログインは引き継がれないため、初回は内蔵
  ウィンドウで再ログイン＋マイク許可が必要。
- MinGWクロスコンパイル: SDKヘッダ `WebView2.h` は
  llvm-mingwでコンパイル可能（`EventToken.h` の大文字小文字
  だけシムが必要。CMakeが生成）。WRLヘッダはMinGWに無いため
  コールバックと環境オプションは自前実装。loaderは
  動的ロードなので、DLLやランタイムが無くてもアプリは
  起動して理由を表示する。

### CEF（Chromium Embedded Framework）

- 本物のChromium埋め込み。Windows/Linux/macOS、x64/ARM64の
  バイナリ配布があり、BSDライセンス。Steam Frame単体
  （SteamOS ARM64）でも原理的には動く唯一の「内蔵」候補。
- 代償はサイズと運用: libcef約120MB＋リソース約25MB、
  サブプロセス用exe、Chromium更新への追従（セキュリティ
  更新を自分で配る責任）。現在の約1MBのzipとは別物になる。
- DOM操作は `CefFrame::ExecuteJavaScript` で既存JSを流用
  できる見込み。マイク許可は `CefPermissionHandler`。
- 採用条件: Steam Frame単体版で「Chromiumが標準で入って
  いない／CDP駆動が許可されない」ことが実機で分かった
  時点で再検討する。それまではCDP＋Chromiumの方が軽い。

### Firefox / Gecko

- デスクトップ向けの公式埋め込みAPIが存在しない。
  GeckoViewはAndroid専用ライブラリで、デスクトップFirefoxは
  他プロセスに組み込むウィジェットとして提供されていない。
  旧来のlibxul/XPCOM埋め込みも実用的な経路ではない。
- Firefoxを外部プロセスとして駆動するならWebDriver/
  Marionette経由が理論上あるが、CDP方式より重く、
  ボタン操作の信頼性も劣るため採用しない。外部
  ブラウザーとしてのFirefox対応も対象外とし、選択肢は
  設定画面・設定ファイルのどちらにも出さない（古い
  設定に残ったFirefox指定は既定のブラウザー選択へ
  フォールバックする）。
- Servoは実験段階で、WebRTC音声会話がMuse webで実用に
  なる保証がないため候補から外す。

## ミュート方式（重要）

**OS／本体のマイクは一切ミュートしていない。**
コード内にCore Audio（`IAudioEndpointVolume::SetMute` 等）
やマイクデバイス操作は存在しない。

ミュートは全方式で共通して、Web版Muse会話UIの
mute/unmuteボタンを探してクリックする方式:

1. 既存JS（`buildBrowserActionJs`）が aria-label / title /
   テキストのパターン（`browser_mute_patterns` /
   `browser_unmute_patterns`、セレクタ上書き可）で
   mute/unmuteボタンを特定し、`target.click()` する。
2. a13のPTTミュートゲートが「望ましい状態」を保持し、
   通話開始時はミュート、話すボタン押下中だけ解除、
   離すとミュートへ、ページ側を収束させる。
3. CDP方式は `Runtime.evaluate`、内蔵方式は
   `ExecuteScript` で、**同じJS・同じゲート**を実行する。

つまりコントローラーのPTT（b1で独立したミュート操作は廃止）は、Museの会話画面で
muteボタンを押すのと全く同じ動作になる。

## 切替設計

- `adapter = embedded`（設定画面の CONNECTION 行の
  EMBEDDED ボタンでも切替可）。a19からWindowsの既定接続は
  こちらで、Windows以外では `browser`（CDP）が既定になる。
  両方式は独立に共存し、切替時に会話状態は引き継がれる
  （旧接続へ終了イベント、新接続へ開始イベント）。
- ページ操作の設定（`browser_url`、セレクタ、パターン、
  `browser_ptt_mode`、`browser_start_muted`、ポーリング間隔）
  は両方式で共有する。
- 内蔵専用設定: `embedded_profile_dir`、
  `embedded_show_window`、`embedded_mic_permission`。
- 設定画面の RELAUNCH BROWSER ボタンは、内蔵方式では
  「SHOW EMBEDDED WINDOW」（ウィンドウ表示／作成リトライ）
  になる。タブ増殖は構造上起きない（ページは1つだけ）。
- Linux/SteamOSで `embedded` を選ぶと
  `EMBEDDED: WINDOWS ONLY` と表示し、CDP方式への誘導を出す。

## 未検証（実機確認が必要）

- WebView2内でのMuseログイン（OAuth等の遷移が内蔵
  ウィンドウで完結するか）。
- マイク許可プロンプトの表示と、許可後の音声会話
  （WebRTC）がSteamVR使用中でも安定するか。
- コントローラー操作（開始／終了／PTT）が
  内蔵ページへ反映されるか。特にmuteボタン探索が
  CDP方式と同じラベルで当たるか（コンソールの
  `[muse-voice][adapter:embedded] buttons:` ログで確認可能）。
- ウィンドウを閉じ（隠し）た状態で通話が継続するか。
