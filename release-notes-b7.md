# b7

SteamVR Voice Interface for Muse ベータ版 b7 です。
チャットログに古い履歴が「チャット」という名前で
出てくる問題と、自動起動で古いバージョンが起動
される問題の修正、設定画面の整理、Firefox選択肢の
廃止です。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b7.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b7.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **チャットログに古い履歴が出る問題の修正**:
  通話開始直後の読み取りでは古い履歴の発言者判定が
  まだ安定しておらず、判定が後から安定したときに
  同じ古いメッセージが「チャット」という名前で
  新しいもののように表示されることがありました。
  基準を取り込んだ後の数回の変化は静かに吸収し、
  判定が安定してから新しいものだけを表示するように
  しました。
- **自動起動で古いバージョンが起動される問題の修正**:
  SteamVRに登録された参照先が古いフォルダのまま
  更新されず、自動起動で古いバージョンが起動される
  ことがありました。起動時に登録済みの参照先を確認
  し、今のインストール先と違う場合は古い登録を解除
  して登録し直すようにしました。自動起動の
  オン／オフは引き継ぎます。
- **設定画面の整理**:
  「パネルを見ていない時は非表示」をパネルの表示
  設定のすぐ下へ移動し、接続の状態の「AVATAR:」
  診断表示を隠しました（ログファイルへの出力は
  維持）。注記は「※内蔵ブラウザーの画面は
  「ブラウザー」タブで確認可能」に変更しました。
- **Firefox選択肢の廃止**:
  Windows版の外部ブラウザーは自動選択／Chrome／Edge
  のみになりました。既定は内蔵ブラウザーで、外部
  ブラウザーはオプションです。古い設定にFirefoxが
  残っていても自動選択に読み替えられます。
- **READMEの手順文言**:
  「VRHMDを接続し、SteamVRを起動する」に変更
  しました。英語版READMEも対応しています。

## アップデート方法

- b1〜b6からは、アプリ内アップデートで更新できます。
- a49以前は、b1以降のzipを一度手動で入れ替えて
  ください。設定とログインは引き継がれます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b7 (English)

SteamVR Voice Interface for Muse beta b7.
Fixes for old history appearing in the chat log under the name "Chat" and for auto-start launching an old version, settings screen cleanup, and removal of the Firefox option.

## Download

- `steamvr-voice-interface-for-muse-win64-b7.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b7.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Fixed old history appearing in the chat log**: In reads right after call start, speaker detection for old history was not yet stable, and when detection later stabilized, the same old messages could be displayed as if new under the name "Chat". The first few changes after taking the baseline are now absorbed quietly, and only new messages are shown once detection stabilizes.
- **Fixed auto-start launching an old version**: The reference registered in SteamVR could remain pointing at an old folder without updating, so auto-start launched an old version. At startup, the registered reference is checked; if it differs from the current install location, the old registration is removed and re-registered. The auto-start on/off state is carried over.
- **Settings screen cleanup**: "Hide panel when not looking" moved to just below the panel display settings, and the "AVATAR:" diagnostic display in connection status was hidden (log file output is kept). The note was changed to "※ The embedded browser screen can be checked in the 'Browser' tab".
- **Firefox option removed**: Windows external browsers are now Auto / Chrome / Edge only. The default is the embedded browser; external browsers are optional. Firefox remaining in old settings is read as Auto.
- **README procedure wording**: Changed to "Connect the VR HMD and start SteamVR". The English README matches.

## How to update

- From b1–b6, in-app update can update.
- From a49 or earlier, manually replace with a b1-or-later zip once. Settings and sign-in are carried over.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
