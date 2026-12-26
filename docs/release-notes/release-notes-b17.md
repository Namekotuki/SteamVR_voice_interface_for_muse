# b17

SteamVR Voice Interface for Muse ベータ版 b17 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **外部ブラウザーのUI言語をアプリ設定に合わせる**:
  アプリの言語設定が日本語なら、外部ブラウザー
  （Steam Frame単体版のChromium、Windows版の
  Chrome／Edge）も日本語で起動するように
  しました。言語を切り替えた場合は、ブラウザーを
  再起動したときに反映されます。ログイン状態は
  保持されます。
- **設定画面の表示整理と日本語化**:
  設定画面に出ていたマイク状態のデバッグ表示
  （「MIC OPEN (TALK)」等）を出さないように
  しました。マイクの状態は手首パネルと通話タブの
  「いまの状態」で確認できます。あわせて、
  接続が切れたときやページ応答なしなどの案内表示を
  日本語UIでは日本語で出すようにしました。
  英語UIでは従来通り英語で表示されます。
- **遅延追従の間欠的なブレ対策**:
  b16で遅延追従はだいぶ滑らかになりましたが、
  時々少しブレるタイミングが残っていました。
  1秒ごとのデバイス確認を追従の変換更新の後へ
  回し、診断記録の間隔を広げ、遅延追従中の
  吹き出しアニメーションの描画頻度を少し
  落として、追従のタイミングが乱れにくく
  しました。あわせて、フレーム落ちの回数などを
  ログに集計して残すようにしました。

## アップデート方法

- Windows版は、b1〜b16からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b16からアプリ内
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
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b17 (English)

SteamVR Voice Interface for Muse beta b17.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **External browser UI language follows the app setting**:
  If the app language setting is Japanese, the external browser (Steam Frame standalone Chromium, Windows Chrome/Edge) also starts in Japanese. When the language is switched, it applies when the browser restarts. Sign-in state is kept.
- **Settings screen display cleanup and Japanese localization**:
  The microphone state debug display ("MIC OPEN (TALK)", etc.) shown in the settings screen is no longer shown. Microphone state can be checked on the wrist panel and in "Current state" on the Call tab. Guidance displays for disconnection, page unresponsiveness, and similar cases are now shown in Japanese in the Japanese UI. The English UI shows English as before.
- **Intermittent lag-follow blur countermeasures**:
  Lag follow became much smoother in b16, but moments of slight blur remained. The once-per-second device check was moved after follow transform updates, diagnostic recording intervals were widened, and bubble animation drawing frequency during lag follow was slightly reduced, making follow timing less likely to be disturbed. Frame drop counts and similar data are also aggregated into the log.

## How to update

- Windows: from b1–b16, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b16, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- **When updating the standalone version from b14**: Due to the old b14-side problem, the app may not start after updating. In that case, run the following command once in Konsole, then start it again.

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  Sign-in state is not lost. This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
