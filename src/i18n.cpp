#include "muse_voice/i18n.hpp"

namespace muse_voice {

Language parseLanguage(const std::string& value) {
    if (value == "ja" || value == "jp" || value == "japanese" ||
        value == "Japanese" || value == "JA")
        return Language::Japanese;
    return Language::English;
}

const char* languageCode(Language lang) {
    return lang == Language::Japanese ? "ja" : "en";
}

const UiStrings& uiStrings(Language lang) {
    static const UiStrings en = {
        "STEAMVR VOICE INTERFACE", "STEAMVR VOICE FOR MUSE",
        "START CALL", "END CALL", "HOLD TALK", "TAP TALK",
        "LISTENING",
        "HOLD GRIP BAR TO MOVE PANEL", "MOVING... RELEASE TO SET",
        "RESET",
        "CONNECTED: ", "VERSION ",
        "CALL", "CONNECTION (HOW TO REACH MUSE)",
        "BROWSER KIND (SWITCH: SIGN IN AGAIN)", "WRIST PANEL HAND",
        "WRIST PANEL SIZE", "PLACEMENT / VISIBILITY",
        "BUTTON INPUT (RESTART TO APPLY)", "STARTUP / DESKTOP WINDOW",
        "MUTE", "UNMUTE", "BROWSER", "EMBEDDED", "AUTO",
        "LEFT", "RIGHT", "RESET POS", "PANEL: ON", "PANEL: OFF",
        "LEGACY", "ACTION SET*", "AUTO: ON", "AUTO: OFF",
        "DESKTOP: ON", "DESKTOP: OFF",
        "SHOW EMBEDDED", "RELAUNCH BROWSER",
        "GLOBAL INPUT: ON", "GLOBAL INPUT: OFF",
        "CONNECTION", "CONNECTION: NOT SELECTED",
        "ENGINE: WEBVIEW2 (IN-APP)", "KIND: ", "RUNNING: ",
        "CHOOSE BROWSER OR EMBEDDED",
        "SIGN IN IN THE EMBEDDED WINDOW",
        "SIGN IN IN THE BROWSER WINDOW", "STARTING",
        "BUTTON BINDINGS (DEFAULT)",
        "L BUMPER HOLD   TALK TO ",
        "L DPAD UP       START / END CALL",
        "L DPAD DOWN     MUTE",
        "R TRIGGER       GRAB GRIP BAR",
        "CHANGE IN STEAMVR BINDING UI",
        "INPUT DIAGNOSTICS",
        "PUSH TO TALK", "START / END CALL", "MUTE        ",
        "ACTIVE", "INACTIVE", "PRESSED",
        "GLOBAL INPUT: ", "UNKNOWN", "ON", "OFF", "ON (RESTART)",
        "DASH: ", "OPEN", "CLOSED",
        "LAST: ", "MODE:", "RESTART",
        "LASER: ", "AIMING ", "OFF PANEL ",
        "INTERACT ON", "INTERACT OFF", "OK", "BLOCKED",
        "SETTINGS AUTO-SAVED", "LANGUAGE",
        "TALK MODE", "HOLD", "TOGGLE",
        "L BUMPER TAP    TALK TO ",
        "CHAT LOG POPUP (ABOVE PANEL)", "LOG: ON", "LOG: OFF",
        "SEC", "YOU", "MUSE",
        "FULL TEXT", "COLLAPSE",
        "KEEP EXPANDED: ON", "KEEP EXPANDED: OFF",
        "OPEN BINDINGS", "OWN LASER: ON", "OWN LASER: OFF",
        "R TRIGGER/GRIP  CLICK / GRAB",
        "LASER ANGLE: PITCH", "PITCH", "YAW", "RESET",
        // a42: tabbed settings UI.
        "CALL", "DISPLAY", "INPUT", "BROWSER", "OTHER",
        "OPEN BROWSER TAB >",
        "NOTE: EMBEDDED BROWSER = BROWSER TAB",
        "CURRENT STATE", "CALL", "MIC", "AUDIO OUTPUT",
        "MUTED (TALK BUTTON UNMUTES)", "OPEN",
        "HINT",
        "EVERYDAY CONTROLS LIVE HERE.",
        "DISPLAY / INPUT: THEIR OWN TABS.",
        "TEXT SIZE", "SMALL", "MEDIUM", "LARGE",
        "CHAT LOG PREVIEW", "POPUP SIZE", "OWN LASER POINTER",
        "RELOAD", "SEPARATE", "BACK TO TAB",
        "THE EMBEDDED BROWSER IS SHOWN IN THE",
        "DESKTOP SETTINGS WINDOW'S BROWSER TAB.",
        "THE EXTERNAL BROWSER RUNS IN ITS OWN WINDOW.",
        "USE RELAUNCH TO SHOW / RECOVER IT.",
        "OPEN DESKTOP SETTINGS",
        "APP UPDATE", "CONFIG FILE", "OPEN CONFIG FOLDER",
        "VERSION INFO", "VERSION", "CONNECTION", "CONFIG",
        "OTHER",
        "- SETTINGS ARE SAVED AUTOMATICALLY",
        "- LOG: muse-voice.log BY THE EXE",
        "- STUCK? SHARE THE LOG FOR HELP",
    };
    static const UiStrings ja = {
        "SteamVR音声インターフェース", "Muse用SteamVR音声",
        "通話を開始", "通話を終了",
        "長押しで話す", "押して話す", "聞き取り中",
        "バーをつかんで移動", "移動中…離すと確定",
        "リセット",
        "接続先：", "バージョン：",
        "通話", "接続方法",
        "使用するブラウザー（切り替えると再ログイン）",
        "パネルを表示する手",
        "手首パネルのサイズ", "パネルの配置と表示",
        "ボタン入力方式（再起動後に適用）",
        "起動とデスクトップ表示",
        "ミュート", "ミュート解除", "外部ブラウザー", "内蔵ブラウザー",
        "自動選択",
        "左手", "右手", "位置をリセット", "パネル：表示中",
        "パネル：非表示",
        "従来方式", "アクション方式*", "自動起動：ON", "自動起動：OFF",
        "デスクトップ：ON", "デスクトップ：OFF",
        "内蔵を表示", "ブラウザーを再起動",
        "グローバル入力：オン", "グローバル入力：オフ",
        "接続の状態", "接続方法が未選択です",
        "エンジン：WebView2（内蔵）", "使用ブラウザー：", "起動中：",
        "接続方法を選んでください",
        "内蔵ブラウザーでログインしてください",
        "ブラウザーでログインしてください", "起動しています",
        "ボタン割り当て（初期設定）",
        "左バンパー長押し　話しかける：",
        "左十字キー上　通話の開始／終了",
        "左十字キー下　ミュート切り替え",
        "右トリガー　バーをつかむ",
        "SteamVRのボタン割り当て画面で変更できます",
        "入力の診断",
        "話すボタン", "通話の開始／終了", "ミュート",
        "有効", "無効", "押している",
        "グローバル入力：", "不明", "有効", "無効", "有効（要再起動）",
        "ダッシュボード：", "表示中", "非表示",
        "直近の入力：", "方式：", "再起動が必要",
        "レーザー：", "パネル上 ", "パネル外 ",
        "操作可 ", "操作不可 ", "入力は正常", "入力が遮断中",
        "設定は自動で保存されます", "言語",
        "話し方：", "長押し", "トグル",
        "左バンパーを押す　話しかける：",
        "チャットログのポップアップ", "ログ：オン",
        "ログ：オフ",
        "秒", "あなた", "Muse",
        "全文を表示", "折りたたむ",
        "全文表示中はログを消さない：ON", "全文表示中はログを消さない：OFF",
        "割り当てを開く", "独自レーザー：オン", "独自レーザー：オフ",
        "右トリガー／グリップ　押す／つかむ",
        "レーザーの角度：上下", "上下", "左右", "リセット",
        // a42: tabbed settings UI.
        "通話", "表示", "入力", "ブラウザー", "その他",
        "ブラウザータブを開く　>",
        "※内蔵ブラウザーの画面は「ブラウザー」タブに統合",
        "いまの状態", "通話", "マイク", "音声出力",
        "ミュート中（発話ボタンで解除）", "開いている",
        "ヒント",
        "よく使う操作はこのタブに集約。",
        "表示・入力の細かい設定は各タブへ。",
        "文字サイズ", "小", "中", "大",
        "チャットログのプレビュー", "ポップアップの大きさ",
        "独自レーザー",
        "再読み込み", "別ウィンドウ", "タブに戻す",
        "内蔵ブラウザーはデスクトップ設定画面の",
        "「ブラウザー」タブに表示されます。",
        "外部ブラウザーは別ウィンドウで動作します。",
        "表示／復旧は「ブラウザーを再起動」から。",
        "デスクトップ設定画面を開く",
        "アプリの更新", "設定ファイル", "設定ファイルの場所を開く",
        "バージョン情報", "バージョン", "接続方式", "設定の保存先",
        "その他",
        "・設定は自動で保存されます",
        "・ログは実行フォルダの muse-voice.log",
        "・困ったときはログを貼って相談",
    };
    return lang == Language::Japanese ? ja : en;
}

const char* statusText(Language lang, Status s) {
    if (lang == Language::Japanese) {
        switch (s) {
            case Status::Idle: return "待機中";
            case Status::InCall: return "通話中";
            case Status::Listening: return "聞き取り中";
            case Status::Speaking: return "発話中";
            case Status::Muted: return "ミュート中";
        }
        return "?";
    }
    return toString(s);
}

std::string subtitleText(Language lang, Status s, bool conversationActive,
                         const std::string& museName, TalkMode talkMode) {
    // a39: the wrist-panel centre line shows state only, in a
    // small fixed vocabulary the user asked for:
    //   待機中 / <name>が思考中 / <name>が発言中 /
    //   あなたが発言中 / ミュート中
    // (It used to be replaced by the live caption -- the
    // longest aria-live text on the page -- which surfaced
    // unrelated sentences.) Talk mode no longer changes the
    // wording; the talk button itself says hold/tap.
    (void)talkMode;
    std::string name = museName.empty() ? "MUSE" : museName;
    if (lang == Language::Japanese) {
        switch (s) {
            case Status::Muted: return "ミュート中";
            case Status::Speaking: return name + "が発言中";
            case Status::Listening: return "あなたが発言中";
            case Status::InCall: return name + "が思考中";
            case Status::Idle:
                return conversationActive ? name + "が思考中"
                                          : "待機中";
        }
        return "待機中";
    }
    switch (s) {
        case Status::Muted: return "MUTED";
        case Status::Speaking: return name + " IS SPEAKING";
        case Status::Listening: return "YOU ARE SPEAKING";
        case Status::InCall: return name + " IS THINKING";
        case Status::Idle:
            return conversationActive ? name + " IS THINKING"
                                      : "STANDBY";
    }
    return "STANDBY";
}

std::string localizeLine(Language lang, const std::string& line) {
    if (lang != Language::Japanese) return line;
    // Browser adapter summaries / subtitle overrides.
    if (line == "CONNECTED - READY") return "接続済み（準備完了）";
    if (line == "IN CALL") return "通話中";
    if (line == "IN CALL (MUTED)") return "通話中（ミュート中）";
    if (line == "LOGIN WAIT IN BROWSER") return "ログイン待ち";
    if (line == "LOGIN WAIT: SIGN IN IN BROWSER")
        return "ログイン待ち：ブラウザーでログインしてください";
    if (line == "BROWSER STARTING...") return "ブラウザー起動中…";
    if (line == "NOT CONNECTED (RETRYING)") return "未接続（再試行中）";
    if (line.rfind("ERROR: ", 0) == 0)
        return "エラー：" + line.substr(7);
    if (line.rfind("BROWSER: ", 0) == 0)
        return "ブラウザー：" + localizeLine(lang, line.substr(9));
    // Updater button labels / status.
    if (line == "UPDATE OFF") return "更新確認はOFF";
    if (line == "CHECK UPDATE") return "更新を確認する";
    if (line == "CHECKING...") return "確認しています…";
    if (line == "WORKING...") return "処理しています…";
    if (line == "DOWNLOAD") return "ダウンロード";
    if (line == "APPLY + RESTART") return "適用して再起動する";
    if (line == "APPLYING...") return "適用しています…";
    if (line == "UPDATE: OFF (SET update_repo)")
        return "アプリの更新：OFF（update_repoが未設定）";
    if (line == "UPDATE: NOT CHECKED") return "アプリの更新：未確認";
    if (line == "UPDATE: CHECKING GITHUB...") return "アプリの更新：確認しています…";
    if (line == "UPDATE: CHECK FAILED") return "アプリの更新：確認に失敗しました";
    if (line == "UPDATE: DOWNLOAD FAILED") return "アプリの更新：ダウンロードに失敗しました";
    if (line == "UPDATE: NOTHING TO DOWNLOAD") return "アプリの更新：ダウンロード対象がありません";
    if (line.rfind("UPDATE: UP TO DATE", 0) == 0)
        return "アプリの更新：最新版です" + line.substr(18);
    if (line.rfind("UPDATE: DOWNLOADING", 0) == 0)
        return "アプリの更新：ダウンロード中" + line.substr(19);
    if (line.rfind("UPDATE: ", 0) == 0 &&
        line.find(" AVAILABLE") != std::string::npos)
        return "アプリの更新：" + line.substr(8);
    if (line.rfind("UPDATE: ", 0) == 0 &&
        line.find(" READY") != std::string::npos)
        return "アプリの更新：" + line.substr(8);
    if (line.rfind("UPDATE: ", 0) == 0)
        return "アプリの更新：" + line.substr(8);
    return line;
}

}  // namespace muse_voice
