# b15

SteamVR Voice Interface for Muse ベータ版 b15 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **単体版が更新後に起動しなくなる問題を修正**:
  b14では、アプリ終了後も残った専用Chromiumが
  起動ロックを保持してしまい、新しい本体が
  「すでに起動中」と判断して即終了することが
  ありました。ロックの継承を止め、更新時の
  再起動では専用Chromiumを終了してから
  起動し直すようにしました。ログイン状態は
  保持されます。起動を拒否した場合もログに
  理由が残るようになりました。
- **ページがタイムアウトしたときの自動復旧**:
  Museのページ読み込みがタイムアウトした場合、
  間隔を空けて最大3回まで自動で再読み込み
  します。ブラウザー接続自体が詰まった場合も、
  一定時間続いたら専用ブラウザーを再起動して
  接続し直します。通話中・ログイン待ち中は
  自動再読み込みを行いません。
- **チャットログのプレビューが残る問題を修正**:
  チャットログ設定タブを開いたままSteamVR
  ダッシュボードを閉じても、テスト用プレビューが
  表示されたままになることがありました。
  ダッシュボードを閉じた時点でプレビューも
  消えるようにしました。
- **遅延追従のカクつきを改善**:
  遅延追従が有効なとき、頭を動かすと追従が
  カクついて見えることがありました。表示の
  タイミングに合わせて更新し、姿勢も少し先まで
  予測して取得するようにしました。Windows版と
  単体版の両方に適用されます。
- **話すアクションの表示名を変更**:
  SteamVRのバインド設定で「Museに話しかける
  （長押し）」と表示されていたアクション名を
  「マイクのミュート切り替え」に変更しました
  （トグル発話でも自然な名前になりました）。
- **ダッシュボード用タイル画像の是正**:
  アプリ一覧タイル用の横長画像を用意し、
  正方形アイコンと使い分けるようにしました。
  環境によってはアイコン表示が改善する
  可能性があります。

## アップデート方法

- Windows版は、b1〜b14からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b14からアプリ内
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

  ログイン状態は消えません。b15以降の更新では
  ブラウザーが自動で閉じるため、この操作は
  不要になる見込みです。
- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b15 (English)

SteamVR Voice Interface for Muse beta b15.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **Fixed the standalone version not starting after update**:
  In b14, the dedicated Chromium remaining after the app exited held the startup lock, and the new main process could judge "already running" and exit immediately. Lock inheritance was stopped, and on update restart the dedicated Chromium is closed before starting again. Sign-in state is kept. The reason is now also logged when startup is refused.
- **Automatic recovery when the page times out**:
  If Muse page loading times out, it reloads automatically up to 3 times with intervals. If the browser connection itself gets stuck, the dedicated browser is restarted after a certain time and reconnected. No automatic reload happens during a call or while waiting for sign-in.
- **Fixed the chat log preview remaining**:
  Even after closing the SteamVR dashboard with the chat log settings tab open, the test preview could remain displayed. The preview now disappears when the dashboard closes.
- **Improved lag-follow judder**:
  With lag follow enabled, moving the head could make following look juddery. Updates are now timed to display timing, and poses are fetched with slight prediction. Applies to both Windows and standalone versions.
- **Talk action display name changed**:
  The action shown in SteamVR binding settings as "Museに話しかける（長押し）" was changed to "マイクのミュート切り替え" (a natural name for toggle talk as well).
- **Dashboard tile image correction**:
  A wide image for the app list tile was prepared and is now used separately from the square icon. Icon display may improve in some environments.

## How to update

- Windows: from b1–b14, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b14, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- **When updating the standalone version from b14**: Due to the old b14-side problem, the app may not start after updating. In that case, run the following command once in Konsole, then start it again.

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  Sign-in state is not lost. In updates from b15 onward, the browser closes automatically, so this operation is expected to be unnecessary.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
