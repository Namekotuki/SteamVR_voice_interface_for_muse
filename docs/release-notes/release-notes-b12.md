# b12

SteamVR Voice Interface for Muse ベータ版 b12 です。

> Steam Frame単体版は初期段階で、動作が安定していません。
> インストール・アンインストール方法はREADMEを参照してください。

## 変更点

- **明るさ（ガンマ）の修正（Steam Frame単体版）**:
  b11で色相と上下の向きは直りましたが、単体版では
  UI全体がWindows版よりかなり明るく白っぽく
  見えていました。色空間の宣言が自動任せになって
  おり、ガンマ済みの値がもう一度変換されていた
  ためとみられます。色空間を正しく宣言するように
  直しました。Windows版と同じ濃さになるはずです
  （実機未確認）。
- **古いチャットログ再表示の追加修正**:
  b11でも、発言者不明の古いメッセージが新しい
  発言のように表示されることがありました。
  通話開始後、発言者判定の確定には思ったより
  長くかかるため、履歴を取り込む待ち時間を
  判定が落ち着くまで延ばしました。発言者不明の
  ままの古い履歴は表示せず、新しい発言は発言者が
  確定してから表示します。通話開始直後の挨拶の
  ように、待ち時間中に末尾へ追加された発言は
  表示されます。Windows版にも同じ修正が入ります
  （実機未確認）。
- **単体版の設定画面の整理**:
  単体版はシステムのChromiumでのみ接続するため、
  設定画面から接続方法とブラウザーの種類
  （自動選択／Chromium／Chrome／Edge）の選択肢を
  取り除きました。デスクトップ設定画面の表示
  トグル（Windowsのみの機能）も単体版では
  表示しません。既存の設定ファイルにある
  `browser_kind` 等の値はそのまま読み込めますが、
  単体版では無視されます。Windows版の設定画面は
  変わりません。

## アップデート方法

- Windows版は、b1〜b11からはアプリ内アップデートで
  更新できます。a49以前は、b1以降のzipを一度手動で
  入れ替えてください。
- Steam Frame単体版は、b10・b11からアプリ内
  アップデートで更新できます。b9以前からは
  インストールコマンドを一度再実行してください
  （README参照）。設定とログインは保持されます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。特にSteam Frame
  単体版は初期段階で、動作が安定していません。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b12 (English)

SteamVR Voice Interface for Muse beta b12.

> The Steam Frame standalone version is at an early stage and is not stable.
> See the README for installation and uninstallation instructions.

## Changes

- **Brightness (gamma) fix (Steam Frame standalone)**:
  Hue and vertical orientation were fixed in b11, but on the standalone version the whole UI looked considerably brighter and washed out compared to Windows. The color space declaration was left to automatic handling, and gamma-corrected values appear to have been converted again. The color space is now declared correctly. It should match the Windows version's depth (not verified on device).
- **Additional old chat log re-display fix**:
  Even in b11, old messages with unknown speakers could be displayed as if new. Speaker detection takes longer than expected to settle after call start, so the wait for importing history was extended until detection settles. Old history that remains speaker-unknown is not shown, and new messages are shown after the speaker is determined. Messages appended at the end during the wait, such as the greeting right after call start, are shown. The same fix is included in the Windows version (not verified on device).
- **Standalone settings screen cleanup**:
  Because the standalone version connects only via the system Chromium, the connection method and browser type choices (Auto / Chromium / Chrome / Edge) were removed from its settings screen. The desktop settings screen display toggle (a Windows-only feature) is also not shown on standalone. Values such as `browser_kind` in existing config files can still be read but are ignored on standalone. The Windows settings screen is unchanged.

## How to update

- Windows: from b1–b11, in-app update can update. From a49 or earlier, manually replace with a b1-or-later zip once.
- Steam Frame standalone: from b10/b11, in-app update can update. From b9 or earlier, re-run the install command once (see README). Settings and sign-in are kept.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk. The Steam Frame standalone version in particular is at an early stage and is not stable.
- This project is built entirely by Muse, Meta's personal AI agent.
