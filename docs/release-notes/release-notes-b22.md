# b22

SteamVR Voice Interface for Muse ベータ版 b22 です。
チャットログのアバター表示を大きく調整できるようにしました。

> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **アバターの表示位置を切り替えられます**:
  チャットログのアバターをオフ／左／右で切り替えられる
  ようにしました。パネルにドッキングした時も、分離した
  時も使えます。
- **アバターのサイズを調整できます**:
  50〜200%の範囲で調整できます。ログ側の下隅を基準に
  上と外側へ大きくなり、左右やサイズを変えてもログ
  自体の位置は動きません。切り替え時の表示のガタつきも
  なくしました。
- **設定画面の改善**:
  チャットログのプレビューは、最大表示件数（3／5／8件）に
  よらず同じ縮尺で表示されるようになりました。
  位置調整はXYZとピッチ／ヨー／ロールの2列に詰め、
  プレビューを高くしました。
- **ライセンスを変更しました**:
  本プロジェクトのコードと文書は、b22以降
  MIT License です。b21以前のバージョンは
  CC0 1.0 Universal で配布されていました。

## アップデート方法

- Windows版は、b1〜b21からはアプリ内アップデートで
  更新できます。a49以前は、b22のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b21からアプリ内
  アップデートで更新できます。b9以前からは
  インストールコマンドを一度再実行してください
  （README参照）。設定とログインは保持されます。
  旧「アバター表示オン／オフ」設定は、左表示へ
  自動で移行します。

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

# b22 (English)

SteamVR Voice Interface for Muse beta b22.
The chat-log avatar is now much more adjustable.

> See the README for installation and uninstallation instructions.

## Changes

- **Avatar side switching**:
  The chat-log avatar can now be set to off, left, or
  right. This works both docked to the panel and
  separated.
- **Avatar size adjustment**:
  Adjustable from 50% to 200%. The avatar grows upward
  and outward from the bottom corner on the log side,
  and the log itself does not move when you switch side
  or size. Display jitter when switching is also gone.
- **Settings improvements**:
  The chat-log preview now keeps the same scale
  regardless of the maximum visible count (3/5/8).
  Position controls are packed into two columns
  (X/Y/Z and pitch/yaw/roll), and the preview is taller.
- **License change**:
  This project's code and documentation are under the
  MIT License from b22 onward. Versions up to b21 were
  distributed under CC0 1.0 Universal.

## How to update

- Windows: from b1–b21, in-app update can update. From a49 or earlier, manually replace with the b22 zip once.
- Steam Frame standalone: from b10–b21, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept. The old avatar on/off setting migrates to left automatically.

## Notes

- **When updating the standalone version from b14**: Due to the old b14-side problem, the app may not start after updating. In that case, run the following command once in Konsole, then start it again.

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  Sign-in state is not lost. This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
