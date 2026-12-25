# b13

SteamVR Voice Interface for Muse ベータ版 b13 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **明るさ（ガンマ）の修正・再試行（Steam Frame単体版）**:
  b12で色空間の宣言を直しましたが、実機では
  明るさが変わりませんでした。今度は表示する
  ピクセル側で明るさの変換を行ってから渡す
  方式に切り替えました。Windows版と同じ濃さに
  なるはずです（実機未確認）。
- **単体版のバージョン表示・更新判定の修正**:
  b12の単体版は、中身がb12でもバージョン表示が
  b11のままで、更新しても「更新があります」が
  消えませんでした。ビルド時のバージョン
  ラベルの焼き込みを直しました。b12単体版から
  アプリ内アップデートでb13へ更新すると、
  バージョン表示と更新判定が正常に戻るはずです
  （実機未確認）。

## アップデート方法

- Windows版は、b1〜b12からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10〜b12からアプリ内
  アップデートで更新できます（b12は表示上b11でも
  そのまま更新できます）。b9以前からは
  インストールコマンドを一度再実行してください
  （README参照）。設定とログインは保持されます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b13 (English)

SteamVR Voice Interface for Muse beta b13.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **Brightness (gamma) fix, retry (Steam Frame standalone)**:
  The color space declaration was fixed in b12, but brightness did not change on device. This time, brightness conversion is applied on the displayed pixel side before handing them over. It should match the Windows version's depth (not verified on device).
- **Standalone version display / update detection fix**:
  The b12 standalone version showed b11 in the version display even though its contents were b12, and "Update available" did not disappear after updating. The build-time version label embedding was fixed. Updating from b12 standalone to b13 via in-app update should restore normal version display and update detection (not verified on device).

## How to update

- Windows: from b1–b12, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10–b12, in-app update can update (b12 can update as-is even though it displays as b11). From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
