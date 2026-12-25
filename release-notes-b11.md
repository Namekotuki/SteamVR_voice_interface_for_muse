# b11

SteamVR Voice Interface for Muse ベータ版 b11 です。
Steam Frame単体版（SteamOS / ARM64）でb10から赤と青が
入れ替わって表示されていた問題の修正、単体版の
アンインストールコマンド（SteamVRダッシュボードの
プログラム起動一覧への登録解除を含む）の追加、
古いチャットログが新しい発言のように再表示される
問題の修正です。

> **Steam Frame単体版は初期段階で、動作が
> 安定していません。** 画面のチラつきや表示の
> 固まり、アプリやSteam Frame自体の強制終了などが
> 起こる場合があります。自己責任でお試しください。
> 不具合が起きた場合は、アプリのフォルダにある
> `muse-voice.log` を添えて報告してもらえると
> 助かります。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b11.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b11.zip.sha256`
  （SHA-256 チェックサム）
- `steamvr-voice-interface-for-muse-linux-arm64-b11.tar.gz`
  （Steam Frame単体版。初期段階・不安定）
- `steamvr-voice-interface-for-muse-linux-arm64-b11.tar.gz.sha256`
  （SHA-256 チェックサム）

## Steam Frame単体版のインストール（初期段階・不安定）

Steam FrameのデスクトップモードでKonsoleを開き、
次のコマンドを貼り付けて実行してください。

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

`~/steamvr-voice-interface-for-muse` へ
インストールされ、デスクトップモードのアプリ一覧
にも登録されます。b10からはアプリ内アップデートで
b11へ更新できます（コマンドの再実行でも更新
できます）。b9以前からの更新は、このコマンドを
一度再実行してください（設定とログインは保持
されます）。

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

## Steam Frame単体版のアンインストール

まずアプリを終了し、SteamVRを起動したまま、
デスクトップモードのKonsoleで次のコマンドを
実行してください。SteamVRダッシュボードの
プログラム起動一覧への登録解除（自動起動の
解除を含む）、アプリのフォルダ、デスクトップ
エントリの削除までをまとめて行います。

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash
```

設定とログイン（ブラウザープロファイル）は
既定では残ります（再インストール時に引き継がれ
ます）。それも消したい場合は `--purge` を付けて
ください。消すと再インストール時にログインの
やり直しが必要です。

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash -s -- --purge
```

登録解除にはb11以降のバイナリが必要です。
b10以前のまま実行すると、スクリプトが警告を
出して登録解除を飛ばし、ファイルだけを削除
します（登録が一覧に残る場合があります）。
先にb11へ更新してからアンインストールすると
確実です。SteamVRが起動していない場合も登録は
解除できません。一覧の表示は、SteamVRの
再起動で消える場合があります。

手動で消す場合は、アプリを終了してから次を
実行してください（登録はSteamVR側に残ります）。

```bash
rm -rf ~/steamvr-voice-interface-for-muse ~/.local/share/applications/steamvr-voice-interface-for-muse.desktop
rm -rf ~/.local/share/steamvr-voice-interface-for-muse  # 設定とログインも消す場合
```

## 変更点

- **色の修正（Steam Frame単体版）**:
  b10で赤と青を入れ替える処理を入れたところ、
  実機では赤と青が完全に反転して表示されて
  いました（青い部分が黄色く見える、紫っぽく
  見える等）。b10の色修正は誤りだったため、
  その入れ替えを取り除きました。上下反転の
  修正はそのままです（実機未確認）。
- **アンインストールコマンド／登録解除**:
  `--unregister` フラグを追加し、自動起動を
  解除してからSteamVRダッシュボードの
  プログラム起動一覧への登録を解除できるように
  しました。単体版はアンインストールコマンドで
  登録解除からファイル削除までまとめて行えます
  （上記参照）。Windows版でも
  `steamvr-voice-interface-for-muse.exe --unregister`
  で登録と自動起動を解除できます（実機未確認）。
- **古いチャットログの再表示修正**:
  履歴のあるチャットで、古い発言が新しい発言の
  ようにポップアップ表示されることがありました
  （Steam Frame単体版で確認）。ページを読み取る
  たびに発言者の判定が揺れる場合があり、その揺れで
  同じ発言が新しいものと誤認されていました。
  発言者の判定が揺れても同じ発言として扱うように
  直しました。Windows版にも同じ修正が入ります
  （実機未確認）。

## アップデート方法

- Windows版は、b1〜b10からはアプリ内アップデートで
  更新できます。
- a49以前は、b1以降のzipを一度手動で入れ替えて
  ください。設定とログインは引き継がれます。
- Steam Frame単体版は、b10からアプリ内
  アップデートでb11へ更新できます
  （インストールコマンドの再実行でも更新
  できます）。b9以前からはインストールコマンドを
  一度再実行してください。
  設定とログインは保持されます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b11 (English)

SteamVR Voice Interface for Muse beta b11.
A fix for red and blue being swapped since b10 on the Steam Frame standalone version (SteamOS / ARM64), an uninstall command for the standalone version (including unregistering from the SteamVR dashboard program launch list), and a fix for old chat logs being re-displayed as if new messages.

> **The Steam Frame standalone version is at an early stage and is not stable.** Screen flickering, frozen display, and forced termination of the app or Steam Frame itself may occur. Try it at your own risk. If a problem occurs, a report with `muse-voice.log` from the app folder attached would help.

## Download

- `steamvr-voice-interface-for-muse-win64-b11.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b11.zip.sha256`
  (SHA-256 checksum)
- `steamvr-voice-interface-for-muse-linux-arm64-b11.tar.gz`
  (Steam Frame standalone. Early stage, unstable)
- `steamvr-voice-interface-for-muse-linux-arm64-b11.tar.gz.sha256`
  (SHA-256 checksum)

## Installing the Steam Frame standalone version (early stage, unstable)

Open Konsole in Steam Frame desktop mode, paste the following command, and run it.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/install-linux-arm64.sh | bash
```

It installs to `~/steamvr-voice-interface-for-muse` and is also registered in the desktop-mode app list. From b10, in-app update can update to b11 (re-running the command also updates). Updating from b9 or earlier is done by re-running this command once (settings and sign-in are kept).

To launch, start SteamVR, then use the dashboard program launch list, the desktop-mode app list, or run `~/steamvr-voice-interface-for-muse/steamvr-voice-interface-for-muse` in Konsole. On first launch, sign in to Muse in the Chromium window and grant microphone permission.

The standalone version has no embedded browser and connects only via the system Chromium (Flatpak `org.chromium.Chromium`). See "Steam Frame standalone (early stage, unstable)" in the README for details.

## Uninstalling the Steam Frame standalone version

First quit the app, keep SteamVR running, and run the following command in desktop-mode Konsole. It unregisters from the SteamVR dashboard program launch list (including disabling auto-start), and deletes the app folder and desktop entry, all together.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash
```

Settings and sign-in (browser profile) remain by default (carried over on reinstall). To delete those too, add `--purge`. Deleting them requires signing in again on reinstall.

```bash
curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash -s -- --purge
```

Unregistering requires a b11-or-later binary. Running it while still on b10 or earlier makes the script warn and skip unregistering, deleting only files (the registration may remain in the list). Updating to b11 before uninstalling is reliable. Registration also cannot be removed if SteamVR is not running. The list entry may disappear after restarting SteamVR.

To delete manually, quit the app and run the following (the registration remains on the SteamVR side).

```bash
rm -rf ~/steamvr-voice-interface-for-muse ~/.local/share/applications/steamvr-voice-interface-for-muse.desktop
rm -rf ~/.local/share/steamvr-voice-interface-for-muse  # To also delete settings and sign-in
```

## Changes

- **Color fix (Steam Frame standalone)**: The red/blue swap added in b10 made red and blue display completely inverted on device (blue parts looking yellow, purplish, etc.). The b10 color fix was wrong, so that swap was removed. The vertical flip fix remains (not verified on device).
- **Uninstall command / unregistering**: Added an `--unregister` flag to disable auto-start and then unregister from the SteamVR dashboard program launch list. The standalone version can do everything from unregistering to file deletion with the uninstall command (see above). On Windows, `steamvr-voice-interface-for-muse.exe --unregister` also removes the registration and auto-start (not verified on device).
- **Old chat log re-display fix**: In chats with history, old messages could pop up as if they were new (confirmed on the Steam Frame standalone version). Speaker detection could waver each time the page was read, and that wavering made the same message be mistaken for a new one. Messages are now treated as the same even if speaker detection wavers. The same fix is included in the Windows version (not verified on device).

## How to update

- Windows: from b1–b10, in-app update can update.
- From a49 or earlier, manually replace with a b1-or-later zip once. Settings and sign-in are carried over.
- Steam Frame standalone: from b10, in-app update can update to b11 (re-running the install command also updates). From b9 or earlier, re-run the install command once. Settings and sign-in are kept.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
