# b9

SteamVR Voice Interface for Muse ベータ版 b9 です。
パネル・ダッシュボード設定画面・チャットログの
チラつきと、ダッシュボード設定画面の表示が
更新されなくなる問題の修正です。
あわせて、Steam Frame単体版（SteamOS / ARM64）の
存在とインストール方法を公開しました。

> **Steam Frame単体版は初期段階で、動作が
> 安定していません。** 画面のチラつきや表示の
> 固まり、アプリやSteam Frame自体の強制終了などが
> 起こる場合があります。自己責任でお試しください。
> 不具合が起きた場合は、アプリのフォルダにある
> `muse-voice.log` を添えて報告してもらえると
> 助かります。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b9.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b9.zip.sha256`
  （SHA-256 チェックサム）
- `steamvr-voice-interface-for-muse-linux-arm64-b9.tar.gz`
  （Steam Frame単体版。初期段階・不安定）
- `steamvr-voice-interface-for-muse-linux-arm64-b9.tar.gz.sha256`
  （SHA-256 チェックサム）

## Steam Frame単体版のインストール（初期段階・不安定）

Steam FrameのデスクトップモードでKonsoleを開き、
次のコマンドを貼り付けて実行してください。

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

`~/steamvr-voice-interface-for-muse` へ
インストールされ、デスクトップモードのアプリ一覧
にも登録されます。更新は同じコマンドの再実行で
できます（設定とログインは保持されます）。

起動は、SteamVRを起動したうえで、ダッシュボードの
プログラム起動一覧、デスクトップモードのアプリ一覧、
またはKonsoleで
`~/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse`
を実行してください。初回はChromiumウィンドウで
Museにログインし、マイク許可を与えてください。

単体版には内蔵ブラウザーはなく、システムの
Chromium（Flatpak版 `org.chromium.Chromium`）のみで
接続します。詳しくはREADMEの
「Steam Frame単体版（初期段階・不安定）」を
参照してください。

## 変更点

- **チラつきの修正（Steam Frame単体版）**:
  レーザーポインターがボタンなどに触れるたびに
  パネル・ダッシュボード設定画面・チャットログ
  全体が一瞬消えてチラつく問題を直しました。
  画面が変わるたびにテクスチャを作り直していた
  のを、同じテクスチャをその場で書き換える方式に
  変えています（実機未確認）。
- **ダッシュボード設定画面の表示が固まる問題の修正**:
  設定自体は変更できているのに、画面表示だけが
  更新されなくなることがありました。提示結果を
  確認して失敗時は再提示し、ダッシュボードを
  開いた時やタブを切り替えた時に強制的に
  再表示するようにしました（実機未確認）。
- **二重起動の防止**:
  アプリを複数起動するとオーバーレイや
  ブラウザー接続が競合して不安定になるため、
  同時に1つだけ起動するようにしました。
- **Steam Frame単体版の公開**:
  単体版の説明とインストール方法をREADMEと
  このリリースノートに記載しました。
  初期段階で動作が安定していない点に
  ご注意ください。

## アップデート方法

- Windows版は、b1〜b8からはアプリ内アップデートで
  更新できます。
- a49以前は、b1以降のzipを一度手動で入れ替えて
  ください。設定とログインは引き継がれます。
- Steam Frame単体版は、インストールコマンドの
  再実行で更新できます。設定とログインは
  保持されます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b9 (English)

SteamVR Voice Interface for Muse beta b9.
Fixes for flickering of the panel, dashboard settings screen, and chat log, and for the dashboard settings screen display stopping updating.
The existence and installation method of the Steam Frame standalone version (SteamOS / ARM64) are also published.

> **The Steam Frame standalone version is at an early stage and is not stable.** Screen flickering, frozen display, and forced termination of the app or Steam Frame itself may occur. Try it at your own risk. If a problem occurs, a report with `muse-voice.log` from the app folder attached would help.

## Download

- `steamvr-voice-interface-for-muse-win64-b9.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b9.zip.sha256`
  (SHA-256 checksum)
- `steamvr-voice-interface-for-muse-linux-arm64-b9.tar.gz`
  (Steam Frame standalone. Early stage, unstable)
- `steamvr-voice-interface-for-muse-linux-arm64-b9.tar.gz.sha256`
  (SHA-256 checksum)

## Installing the Steam Frame standalone version (early stage, unstable)

Open Konsole in Steam Frame desktop mode, paste the following command, and run it.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

It installs to `~/steamvr-voice-interface-for-muse` and is also registered in the desktop-mode app list. Updating is done by re-running the same command (settings and sign-in are kept).

To launch, start SteamVR, then use the dashboard program launch list, the desktop-mode app list, or run `~/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse` in Konsole. On first launch, sign in to Muse in the Chromium window and grant microphone permission.

The standalone version has no embedded browser and connects only via the system Chromium (Flatpak `org.chromium.Chromium`). See "Steam Frame standalone (early stage, unstable)" in the README for details.

## Changes

- **Flicker fix (Steam Frame standalone)**: Fixed the whole panel, dashboard settings screen, and chat log momentarily disappearing and flickering whenever the laser pointer touched a button or similar. Instead of recreating the texture every time the screen changed, the same texture is now rewritten in place (not verified on device).
- **Dashboard settings screen display freezing fix**: Settings themselves could be changed, but the screen display sometimes stopped updating. Presentation results are checked and re-presented on failure, and forced re-display happens when opening the dashboard or switching tabs (not verified on device).
- **Single-instance prevention**: Launching multiple copies made overlays and browser connections conflict and become unstable, so only one can run at a time.
- **Steam Frame standalone publication**: The standalone description and installation method are documented in the README and these release notes. Please note it is at an early stage and not stable.

## How to update

- Windows: from b1–b8, in-app update can update.
- From a49 or earlier, manually replace with a b1-or-later zip once. Settings and sign-in are carried over.
- Steam Frame standalone: update by re-running the install command. Settings and sign-in are kept.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
