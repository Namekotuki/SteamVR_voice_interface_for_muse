# a45

a20以来の公開リリースです。a21〜a45の変更をまとめて公開します。

## 主な変更（a20 → a45）

- **日本語UI**（英語／日本語切り替え。a21）
- **タブ式設定画面**：「通話／表示／入力／ブラウザー／その他」の5タブに整理（a42）
- **内蔵ブラウザーのタブ統合**：別ウィンドウではなく、デスクトップ設定画面の「ブラウザー」タブ内に表示。ログインもタブ内で完結（a42）。マイク権限はMuseのオリジンに対して自動許可（a36）、起動時の timed out を検知して自動再読み込み（a44）
- **独自レーザーポインター**：SteamVRのレーザーに依存せず、照準中もコントローラーボタンが効く。角度調整可能（既定は下向き40°。a40／a41）
- **チャットログのポップアップ**：手首パネルの上に吹き出し表示。表示秒数、文字サイズ（小・中・大）、ポップアップの大きさ（小・中・大）を独立に変更可能。長いログは3行に折りたたみ、矢印で全文表示（a25／a26／a43〜a45）
- **設定の保存先をAppDataに**：`%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\` に保存し、旧設定は初回起動時に自動移行（a35）
- **ログファイル出力**：`muse-voice.log` を実行フォルダに出力（a34）
- 話し方のトグル方式（長押し／トグル。a23）、手首UIの既定サイズ0.20m（a43）、フォントの滑らか化（a45）
- SteamVRのバインド設定にアプリが表示されるよう修正し、設定画面から「割り当てを開く」で直接開けるように（a40）
- 通話開始／終了・ミュートの誤クリック対策と状態同期の堅牢化（a34〜a39／a44）

## 未実装（今後実装予定）

- 連携したMuseのアバター画像の表示
- 連携したMuseの固有名の読み込み

どちらも後々に実装予定で、現在は未実装です。左上アイコンは汎用マーク、表示名は汎用的な「MUSE」のままです。

## アップデートについて

- **a20からは、設定画面の更新確認でアプリ内アップデートができます。**
- a19以前からはアプリ内アップデートできないため、このzipを手動で展開して一度入れ替えてください。設定・ログイン・バインディング・自動起動は引き継がれません。

## 添付ファイル

- `steamvr-voice-interface-for-muse-win64-a45.zip`（Windows x64実行用）
- `steamvr-voice-interface-for-muse-win64-a45.zip.sha256`（SHA-256照合用）

このプロジェクトは、MetaのパーソナルAIエージェント Museが全て作っています。

---

# a45 (English)

This is the first public release since a20, combining the changes from a21 through a45.

## Main changes (a20 → a45)

- **Japanese UI** (English/Japanese switching, a21)
- **Tabbed settings screen**: organized into five tabs — "Call / Display / Input / Browser / Other" (a42)
- **Embedded browser integrated into a tab**: shown inside the "Browser" tab of the desktop settings screen instead of a separate window; sign-in is completed within the tab (a42). Microphone permission is granted automatically for the Muse origin (a36), and a startup "timed out" is detected and reloaded automatically (a44)
- **Custom laser pointer**: independent of the SteamVR laser, so controller buttons keep working while aiming. Angle adjustable (default 40° downward, a40/a41)
- **Chat log popup**: speech bubbles above the wrist panel. Display duration, text size (small/medium/large), and popup size (small/medium/large) can be changed independently. Long logs fold to 3 lines and can be expanded in full with the arrow (a25/a26/a43–a45)
- **Settings stored in AppData**: saved under `%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\`, with old settings migrated automatically on first launch (a35)
- **Log file output**: `muse-voice.log` is written to the executable folder (a34)
- Toggle talk mode (hold/toggle, a23), default wrist UI size 0.20 m (a43), smoother fonts (a45)
- Fixed the app not appearing in SteamVR binding settings; it can now be opened directly from the settings screen via "Open bindings" (a40)
- Hardened call start/end and mute against misclicks, with more robust state synchronization (a34–a39/a44)

## Not yet implemented (planned)

- Showing the connected Muse's avatar image
- Loading the connected Muse's proper name

Both are planned for later and are not implemented yet. The top-left icon is a generic mark and the display name remains the generic "MUSE".

## Updating

- **From a20, in-app update is available via the update check in the settings screen.**
- From a19 or earlier, in-app update is not available; manually extract this zip and replace the old version once. Settings, sign-in, bindings, and auto-start are not carried over.

## Attachments

- `steamvr-voice-interface-for-muse-win64-a45.zip` (Windows x64 executable)
- `steamvr-voice-interface-for-muse-win64-a45.zip.sha256` (SHA-256 checksum)

This project is built entirely by Muse, Meta's personal AI agent.
