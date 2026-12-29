# b22

SteamVR Voice Interface for Muse ベータ版 b22 です。
チャットログのアバター表示を大きく調整できるようにしました。

> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **アバターの表示位置**
  - チャットログのアバターを、オフ／左／右で切り替えられます。
  - チャットログをパネルにドッキングした時も、分離した時も使えます。
- **アバターのサイズ**
  - 50〜200%の範囲で調整できます。
  - ログ側の下隅を基準に、上と外側へ大きくなります。
  - 左右やサイズを変えても、ログ自体の位置は動きません。
  - 切り替え時の表示のガタつきもなくなりました。
- **設定画面**
  - チャットログのプレビューは、最大表示件数（3／5／8件）によらず、同じ縮尺で表示されます。
  - 位置調整は、XYZとピッチ／ヨー／ロールの2列にまとめました。
  - プレビューを高くしました。
- **ライセンス**
  - 本プロジェクトのコードと文書は、b22以降 MIT License です。
  - b21以前のバージョンは CC0 1.0 Universal で配布されていました。

## アップデート方法

- **Windows版**
  - b1〜b21：アプリ内アップデートで更新できます。
  - a49以前：b22のzipを一度手動で入れ替えてください。
- **Steam Frame単体版**
  - b10〜b21：アプリ内アップデートで更新できます。
  - b9以前：インストールコマンドを一度再実行してください（README参照）。
  - 設定とログインは保持されます。
  - 旧「アバター表示オン／オフ」設定は、左表示へ自動で移行します。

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

# b22 (English)

SteamVR Voice Interface for Muse beta b22.
The chat-log avatar is now much more adjustable.

> See the README for installation and uninstallation instructions.

## Changes

- **Avatar position**
  - The chat-log avatar can be set to off, left, or right.
  - This works both when the chat log is docked to the panel and when it is separated.
- **Avatar size**
  - Adjustable from 50% to 200%.
  - The avatar grows upward and outward from the bottom corner on the log side.
  - The log itself does not move when you switch side or size.
  - Display jitter when switching is also gone.
- **Settings screen**
  - The chat-log preview now keeps the same scale regardless of the maximum visible count (3/5/8).
  - Position controls are grouped into two columns: X/Y/Z and pitch/yaw/roll.
  - The preview is taller.
- **License**
  - This project's code and documentation are under the MIT License from b22 onward.
  - Versions up to b21 were distributed under CC0 1.0 Universal.

## How to update

- **Windows**
  - b1–b21: update with the in-app update.
  - a49 or earlier: manually replace with the b22 zip once.
- **Steam Frame standalone**
  - b10–b21: update with the in-app update.
  - b9 or earlier: re-run the install command once (see the README).
  - Settings and sign-in are kept.
  - The old avatar on/off setting migrates to left automatically.

## Notes

- **When updating the standalone version from b14**
  - Due to a problem on the old b14 side, the app may not start after updating.
  - In that case, run the following command once in Konsole, then start the app again.

    ```bash
    pkill -f 'browser-profile-chromium'
    ```

  - Sign-in state is not lost.
  - This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
