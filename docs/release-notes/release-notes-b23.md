# b23

SteamVR Voice Interface for Muse ベータ版 b23 です。
Windows版において、日本語などの非ASCII文字を含むフォルダに配置した際に発生していた問題を修正しました。

> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **日本語などを含むフォルダへの対応（Windows版）**
  - インストール先のパスに日本語などの非ASCII文字が含まれていると、パスが文字化けしてSteamVRへの登録に失敗し、コントローラーのボタン割り当てが読み込めないことがある問題を修正しました。
  - パスの変換処理を全面的に見直し、長い日本語フォルダ名などでも正しく登録・入力できるようにしました。
  - アプリ内アップデート後の自動再起動でも、日本語などを含むパスを正しく扱えるようにしました。
- **内部的な安定化**
  - アップデート用パッケージの展開処理において、異常に大きなサイズ値による桁あふれを防止するように改善しました。
  - 機能や画面の変更はありません。

## アップデート方法

- **Windows版**
  - b1〜b22：アプリ内アップデートで更新できます。
  - a49以前：b23のzipを一度手動で入れ替えてください。
- **Steam Frame単体版**
  - b10〜b22：アプリ内アップデートで更新できます。
  - b9以前：インストールコマンドを一度再実行してください（README参照）。
  - 設定とログインは保持されます。

## 注意

- **b14から単体版を更新する場合**
  - 旧b14側の問題により、更新後にアプリが起動しないことがあります。
  - その場合は一度だけ、Konsoleで次のコマンドを実行してから起動し直してください。

    ```bash
    pkill -f 'browser-profile-chromium'
    ```

  - ログイン状態は消えません。
  - b15以降からの更新では、この操作は不要です。
- ベータ版です。動作は保証されず、不具合が発生した場合は自己責任となります。
- このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# b23 (English)

SteamVR Voice Interface for Muse beta b23.
This release fixes a Windows issue that occurred when the app was placed in a folder whose name contained Japanese or other non-ASCII characters.

> See the README for installation and uninstallation instructions.

## Changes

- **Folders with Japanese / non-ASCII names (Windows)**
  - Fixed an issue where if the install folder name contained Japanese or other non-ASCII characters, the path could be garbled, SteamVR registration could fail, and controller button bindings might not load.
  - Path conversion has been reworked throughout, ensuring correct registration and input even with long Japanese folder names.
  - Automatic restart after an in-app update now also handles non-ASCII paths correctly.
- **Internal hardening**
  - Package extraction during updates now guards against integer overflow from abnormally large size values.
  - No feature or screen changes.

## How to update

- **Windows**
  - b1–b22: update with the in-app update.
  - a49 or earlier: manually replace with the b23 zip once.
- **Steam Frame standalone**
  - b10–b22: update with the in-app update.
  - b9 or earlier: re-run the install command once (see the README).
  - Settings and sign-in are kept.

## Notes

- **When updating the standalone version from b14**
  - Due to an issue in old b14 builds, the app may fail to start after updating.
  - If this occurs, run the following command once in Konsole, then start the app again:

    ```bash
    pkill -f 'browser-profile-chromium'
    ```

  - Sign-in state is not lost.
  - This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
