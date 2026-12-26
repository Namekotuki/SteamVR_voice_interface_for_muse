# b10

SteamVR Voice Interface for Muse ベータ版 b10 です。
Steam Frame単体版（SteamOS / ARM64）で画面全体が
上下反転し、色もおかしくなっていた問題の修正と、
単体版へのアプリ内アップデートの追加です。

> **Steam Frame単体版は初期段階で、動作が
> 安定していません。** 画面のチラつきや表示の
> 固まり、アプリやSteam Frame自体の強制終了などが
> 起こる場合があります。自己責任でお試しください。
> 不具合が起きた場合は、アプリのフォルダにある
> `muse-voice.log` を添えて報告してもらえると
> 助かります。

> **Steam Frame単体版をb9以前から更新する場合は、
> インストールコマンドを一度再実行してください。**
> b9以前の単体版はアプリ内アップデートに対応して
> いないため、アプリ内からはb10へ更新できません。
> b10以降は単体版でもアプリ内アップデートが
> 使えます。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b10.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b10.zip.sha256`
  （SHA-256 チェックサム）
- `steamvr-voice-interface-for-muse-linux-arm64-b10.tar.gz`
  （Steam Frame単体版。初期段階・不安定）
- `steamvr-voice-interface-for-muse-linux-arm64-b10.tar.gz.sha256`
  （SHA-256 チェックサム）

## Steam Frame単体版のインストール（初期段階・不安定）

Steam FrameのデスクトップモードでKonsoleを開き、
次のコマンドを貼り付けて実行してください。

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

`~/steamvr-voice-interface-for-muse` へ
インストールされ、デスクトップモードのアプリ一覧
にも登録されます。b9以前からの更新も、この
コマンドの再実行で行ってください（設定と
ログインは保持されます）。b10以降の更新は
アプリ内アップデートでもできます。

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

- **上下反転・色の修正（Steam Frame単体版）**:
  b9でパネル・ダッシュボード設定画面・
  チャットログ全体が上下反転し、色もおかしく
  なっていました。描画方式（OpenGL）の行の向きと
  色の並びを、SteamVR側の取り込み方に合わせて
  直しました（実機未確認。色については症状からの
  推定で直しているため、まだおかしい場合は
  どのようにおかしいか報告をお願いします）。
- **単体版のアプリ内アップデート**:
  Windows版と同じく、設定画面の更新確認から
  ダウンロード（SHA-256検証付き）・適用・
  再起動までできるようになりました。失敗時は
  旧版へ戻り、設定とログインは保持されます。
  ただしb9以前の単体版はこの仕組みを持たない
  ため、b10へは一度だけインストールコマンドの
  再実行で更新してください。b10以降はアプリ内で
  更新できます（実機未確認）。

## アップデート方法

- Windows版は、b1〜b9からはアプリ内アップデートで
  更新できます。
- a49以前は、b1以降のzipを一度手動で入れ替えて
  ください。設定とログインは引き継がれます。
- Steam Frame単体版は、b9以前からはインストール
  コマンドの再実行でb10へ更新してください。
  b10以降はアプリ内アップデートが使えます
  （コマンドの再実行でも更新できます）。
  設定とログインは保持されます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b10 (English)

SteamVR Voice Interface for Muse beta b10.
A fix for the whole screen being flipped vertically with wrong colors on the Steam Frame standalone version (SteamOS / ARM64), and in-app update added to the standalone version.

> **The Steam Frame standalone version is at an early stage and is not stable.** Screen flickering, frozen display, and forced termination of the app or Steam Frame itself may occur. Try it at your own risk. If a problem occurs, a report with `muse-voice.log` from the app folder attached would help.

> **When updating the Steam Frame standalone version from b9 or earlier, re-run the install command once.** Standalone versions at b9 or earlier do not support in-app update, so they cannot update to b10 from within the app. From b10 onward, in-app update works on the standalone version too.

## Download

- `steamvr-voice-interface-for-muse-win64-b10.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b10.zip.sha256`
  (SHA-256 checksum)
- `steamvr-voice-interface-for-muse-linux-arm64-b10.tar.gz`
  (Steam Frame standalone. Early stage, unstable)
- `steamvr-voice-interface-for-muse-linux-arm64-b10.tar.gz.sha256`
  (SHA-256 checksum)

## Installing the Steam Frame standalone version (early stage, unstable)

Open Konsole in Steam Frame desktop mode, paste the following command, and run it.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

It installs to `~/steamvr-voice-interface-for-muse` and is also registered in the desktop-mode app list. Updating from b9 or earlier is also done by re-running this command (settings and sign-in are kept). Updates from b10 onward can also use in-app update.

To launch, start SteamVR, then use the dashboard program launch list, the desktop-mode app list, or run `~/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse` in Konsole. On first launch, sign in to Muse in the Chromium window and grant microphone permission.

The standalone version has no embedded browser and connects only via the system Chromium (Flatpak `org.chromium.Chromium`). See "Steam Frame standalone (early stage, unstable)" in the README for details.

## Changes

- **Vertical flip and color fix (Steam Frame standalone)**: In b9 the whole panel, dashboard settings screen, and chat log were flipped vertically and colors were wrong. The rendering method's (OpenGL) row orientation and color order were fixed to match how SteamVR ingests them (not verified on device. The color fix is inferred from the symptoms, so if colors are still wrong, please report how they look).
- **Standalone in-app update**: As on Windows, download (with SHA-256 verification), apply, and restart can now be done from the settings update check. On failure it returns to the old version, and settings and sign-in are kept. However, standalone versions at b9 or earlier do not have this mechanism, so update to b10 by re-running the install command once. From b10 onward, in-app update works (not verified on device).

## How to update

- Windows: from b1–b9, in-app update can update.
- From a49 or earlier, manually replace with a b1-or-later zip once. Settings and sign-in are carried over.
- Steam Frame standalone: from b9 or earlier, update to b10 by re-running the install command. From b10 onward, in-app update works (re-running the command also updates). Settings and sign-in are kept.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
