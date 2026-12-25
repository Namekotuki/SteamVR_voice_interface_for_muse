# b18

SteamVR Voice Interface for Muse ベータ版 b18 です。

> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **アバター表示の回復を速くしました**:
  起動直後などに既定のアバター画像のような
  表示を先に取得してしまった場合、本物のアバターを
  探し直す再確認までの待ち時間を最大45秒から
  約10秒に短縮しました。名前がまだ確定していない
  段階で取得した場合も、同じ間隔で再確認します。
  アイコンのような表示になっても、約10秒以内に
  実アバターへ切り替わる見込みです（実機未確認）。

## アップデート方法

- Windows版は、b1〜b17からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b17からアプリ内
  アップデートで更新できます。b9以前からは
  インストールコマンドを一度再実行してください
  （README参照）。設定とログインは保持されます。

## 注意

- **b14から単体版を更新する場合**: 旧b14側の
  問題により、更新後にアプリが起動しないことが
  あります。その場合は一度だけ、Konsoleで
  次のコマンドを実行してから起動し直して
  ください。

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  ログイン状態は消えません。b15以降からの
  更新ではこの操作は不要です。
- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b18 (English)

SteamVR Voice Interface for Muse beta b18.

> See the README for installation and uninstallation instructions.

## Changes

- **Faster avatar display recovery**:
  If a default-looking avatar image is captured first, such as right after startup, the wait before re-checking for the real avatar was shortened from up to 45 seconds to about 10 seconds. Captures made before the name is confirmed are also re-checked at the same interval. Even if an icon-like display appears, it is expected to switch to the real avatar within about 10 seconds (not verified on device).

## How to update

- Windows: from b1–b17, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b17, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- **When updating the standalone version from b14**: Due to the old b14-side problem, the app may not start after updating. In that case, run the following command once in Konsole, then start it again.

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  Sign-in state is not lost. This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
