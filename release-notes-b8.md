# b8

SteamVR Voice Interface for Muse ベータ版 b8 です。
Chromium系ブラウザーの検出・起動の改善と、
SteamVRへのアプリ登録（ダッシュボード表示・
自動起動）の確実化です。

## ダウンロード

- `steamvr-voice-interface-for-muse-win64-b8.zip`
  （Windows x64 実行用）
- `steamvr-voice-interface-for-muse-win64-b8.zip.sha256`
  （SHA-256 チェックサム）

## 変更点

- **Chromium系ブラウザーの検出・起動の改善**:
  通常の実行ファイルとして見つからない形式で
  インストールされたChromium系ブラウザーも
  検出して起動できるようにしました。Windows版の
  動作は従来どおりです。
- **SteamVRへのアプリ登録の確実化**:
  起動時のマニフェスト登録がSteamVR側に残らず、
  ダッシュボードのプログラム起動一覧に表示
  されないことがありました。マニフェストの内容と
  登録手順を見直し、登録後にSteamVR側の保存
  内容を確認して、必要なら登録し直すように
  しました。自動起動のオン／オフは引き継ぎます。

## アップデート方法

- b1〜b7からは、アプリ内アップデートで更新できます。
- a49以前は、b1以降のzipを一度手動で入れ替えて
  ください。設定とログインは引き継がれます。

## 注意

- ベータ版です。動作は保証されず、不具合が発生した
  場合は自己責任となります。
- このプロジェクトは、MetaのパーソナルAIエージェント
  Museが全て作っています。

---

# b8 (English)

SteamVR Voice Interface for Muse beta b8.
Improved Chromium-based browser detection/launching and more reliable app registration with SteamVR (dashboard display and auto-start).

## Download

- `steamvr-voice-interface-for-muse-win64-b8.zip`
  (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-b8.zip.sha256`
  (SHA-256 checksum)

## Changes

- **Improved Chromium-based browser detection/launching**: Chromium-based browsers installed in a form not found as a normal executable can now also be detected and launched. Windows behavior is as before.
- **More reliable app registration with SteamVR**: The startup manifest registration sometimes did not remain on the SteamVR side, so the app did not appear in the dashboard program launch list. The manifest contents and registration procedure were reviewed; after registering, the saved contents on the SteamVR side are checked and re-registered if necessary. The auto-start on/off state is carried over.

## How to update

- From b1–b7, in-app update can update.
- From a49 or earlier, manually replace with a b1-or-later zip once. Settings and sign-in are carried over.

## Notes

- This is a beta. Operation is not guaranteed, and any problems are at your own risk.
- This project is built entirely by Muse, Meta's personal AI agent.
