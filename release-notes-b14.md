# b14

SteamVR Voice Interface for Muse ベータ版 b14 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **グリップボタンは掴む専用になりました**:
  これまではグリップを押すと、パネル上のボタンも
  押せてしまいました。b14からはグリップは
  パネル下部のグリップバーを掴むためだけに
  使われ、グリップバー以外の場所で握っても
  ボタンは押されません。ボタン操作はこれまで
  通りトリガーで行います（実機未確認）。
- **Steam Frameは左右どちらのグリップでも掴めます**:
  これまで未割当だった左グリップにも掴む操作を
  割り当てました。Oculus TouchとIndexは
  左グリップが話すボタンのため、掴むのは
  右グリップのみです。
- **分離したチャットログもグリップで掴めます**:
  分離表示のチャットログ（HMD追従時を除く）は、
  グリップバーをポイントしてグリップを押すと
  掴んで移動できます。全文表示の矢印は
  トリガーでのみ押せます。

## アップデート方法

- Windows版は、b1〜b13からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b13からアプリ内
  アップデートで更新できます。b9以前からは
  インストールコマンドを一度再実行してください
  （README参照）。設定とログインは保持されます。

## 注意

- SteamVRに保存済みのカスタムボタン割り当てが
  ある場合、新しい既定割り当てが自動で反映
  されないことがあります。その場合はSteamVRの
  バインド設定で、右グリップ（Steam Frameは
  左グリップも）を「パネルを掴む」に割り当て
  直してください。
- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b14 (English)

SteamVR Voice Interface for Muse beta b14.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **Grip buttons are now grab-only**:
  Previously, pressing the grip could also press buttons on the panel. From b14, the grip is used only to grab the grip bar at the bottom of the panel, and squeezing anywhere other than the grip bar does not press buttons. Button operation is done with the trigger as before (not verified on device).
- **Steam Frame can grab with either grip**:
  The previously unassigned left grip was also assigned the grab operation. On Oculus Touch and Index, the left grip is the talk button, so grabbing is right grip only.
- **Separated chat log can also be grabbed with the grip**:
  The separated chat log (except while following the HMD) can be grabbed and moved by pointing at the grip bar and pressing the grip. The full-display arrow can be pressed with the trigger only.

## How to update

- Windows: from b1–b13, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b13, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- If custom button assignments are saved in SteamVR, the new default assignments may not be applied automatically. In that case, reassign the right grip (and the left grip on Steam Frame) to "Grab panel" in SteamVR binding settings.
- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
