# b16

SteamVR Voice Interface for Muse ベータ版 b16 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **遅延追従のブレをさらに改善**:
  b15で遅延追従はかなり滑らかになりましたが、
  頭を動かしている間にウィンドウが二重に
  見えるようなブレが残ることがありました。
  追従の平滑化を、速度を持つ臨界減衰
  スプリングに変え、動き始めや止まる瞬間に
  速度が跳ばないようにしました。あわせて、
  姿勢を取得した実時刻の間隔で計算し、
  予測も次の表示タイミングに合わせるように
  しました。追従の遅れ量と、追従速度設定の
  意味は従来通りです。Windows版と単体版の
  両方に適用されます。

## アップデート方法

- Windows版は、b1〜b15からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b15からアプリ内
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

# b16 (English)

SteamVR Voice Interface for Muse beta b16.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **Further improved lag-follow blur**:
  Lag follow became much smoother in b15, but a blur like the window appearing double could remain while moving the head. Follow smoothing was changed to a critically damped spring with velocity, so velocity does not jump when movement starts or stops. Calculation also uses the actual interval of pose acquisition times, and prediction is aligned to the next display timing. The amount of follow delay and the meaning of the follow speed setting are as before. Applies to both Windows and standalone versions.

## How to update

- Windows: from b1–b15, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b15, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- **When updating the standalone version from b14**: Due to the old b14-side problem, the app may not start after updating. In that case, run the following command once in Konsole, then start it again.

  ```bash
  pkill -f 'browser-profile-chromium'
  ```

  Sign-in state is not lost. This operation is unnecessary for updates from b15 onward.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
