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
        "Voice Interface for Muse", "Voice Interface for Muse",
        "START CALL", "END CALL",
        "HOLD GRIP BAR TO MOVE PANEL", "MOVING... RELEASE TO SET",
        "RESET",
        "CONNECTED: ", "VERSION ",
        "CALL STATE", "CONNECTION (HOW TO REACH MUSE)",
        "BROWSER TO USE (SWITCH: SIGN IN AGAIN)",
        "OVERLAY WINDOW FOLLOWS",
        "PANEL SIZE", "PLACEMENT / VISIBILITY",
        "AUTO START", "SETTINGS WINDOW",
        "EXTERNAL BROWSER", "EMBEDDED", "AUTO",
        "LEFT HAND", "RIGHT HAND", "HMD",
        "PANEL CONTROL OFF WHILE FOLLOWING HMD",
        "RESET POSITION", "PANEL: ON", "PANEL: OFF",
        "AUTO START: ON", "AUTO START: OFF",
        "SHOW SETTINGS ON DESKTOP: ON",
        "SHOW SETTINGS ON DESKTOP: OFF",
        "SHOW EMBEDDED", "RELAUNCH BROWSER",
        "CONNECTION", "CONNECTION: NOT SELECTED",
        "ENGINE: WEBVIEW2 (IN-APP)", "KIND: ", "RUNNING: ",
        "CHOOSE EXTERNAL OR EMBEDDED",
        "SIGN IN IN THE EMBEDDED WINDOW",
        "SIGN IN IN THE BROWSER WINDOW", "STARTING",
        "BUTTON BINDINGS (DEFAULT)",
        "L BUMPER HOLD   TALK TO ",
        "L DPAD UP       START / END CALL",
        "L DPAD RIGHT    FULL TEXT / FOLD",
        "CHANGE IN STEAMVR BINDING SETTINGS",
        "SETTINGS AUTO-SAVED", "LANGUAGE",
        "TALK MODE", "HOLD", "TOGGLE",
        "L BUMPER TAP    TALK TO ",
        "CHAT LOG SETTINGS", "SHOW LOG: ON", "SHOW LOG: OFF",
        "LOG DISPLAY TIME", "MUSE", "CHAT",
        "FULL TEXT", "COLLAPSE",
        "KEEP EXPANDED: ON", "KEEP EXPANDED: OFF",
        "OPEN STEAMVR BINDING SETTINGS",
        "TRIGGER CLICK / GRIP GRAB ONLY",
        "LASER POINTER ANGLE CHANGE", "PITCH", "YAW", "RESET",
        // a47: tabbed settings UI (Call / Display+Input /
        // Chat Log / Browser / Other).
        "CALL", "DISPLAY+INPUT", "CHAT LOG", "BROWSER", "OTHER",
        "OPEN BROWSER TAB >",
        "NOTE: EMBEDDED VIEW IN BROWSER TAB",
        "CURRENT STATE", "CALL", "MIC", "AUDIO OUTPUT",
        "MUTED (TALK UNMUTES)", "OPEN",
        "TEXT SIZE", "SMALL", "MEDIUM", "LARGE",
        "CHAT LOG PREVIEW", "POPUP SIZE",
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
        "PANEL POSITION (MOVE CM / ROTATE DEG)",
        "X", "Y", "Z", "PITCH", "YAW", "ROLL",
        "QUIT APP", "MIC OPEN", "MUTED", "STANDBY", "IN CALL",
        "CHAT LOG PLACEMENT", "DOCKED", "SEPARATED",
        "CHAT LOG FOLLOWS",
        "AVATAR: LEFT", "AVATAR: RIGHT", "AVATAR: OFF",
        "SIZE", "SPEED",
        "LAG FOLLOW: ON", "LAG FOLLOW: OFF",
        "CHAT LOG POSITION (MOVE CM / ROTATE DEG)",
        "RESET CHAT LOG POSITION",
        "CALL VOLUME (0-100%)",
        "MAX ENTRIES SHOWN",
        "HIDE WHEN NOT LOOKING: ON",
        "HIDE WHEN NOT LOOKING: OFF",
        "PANEL VIEW SENSITIVITY",
        "RE-FETCH AVATAR", "RE-FETCHING AVATAR...",
        "LAG FOLLOW SPEED",
        "UPDATE AVAILABLE",
        "CHROMIUM (SYSTEM BROWSER)",
        "CONNECTING", "CONNECTING...", "PRESS AGAIN TO RETRY",
        // Chat switching.
        "CHAT LIST", "CHAT SWITCHING", "ENABLE CHAT SWITCHING",
        "PANEL: SHOWN", "PANEL: HIDDEN", "LEFT SIDE",
        "RIGHT SIDE", "CHAT SWITCH", "CANDIDATE",
        "CURRENT CHAT", "CURRENT CHAT", "MAIN CHAT",
        "(NO NAME)", "SWITCH", "+ NEW SIDE CHAT",
        "+ CREATE NEW SIDE CHAT", "SELECT A CHAT TO CALL",
        "COULDN'T FETCH THE CHAT LIST",
        "CHECK THE CONNECTION AND REOPEN",
        "SWITCHING ENDS THE CALL",
        "CONTROLLER ACTIONS UNBOUND BY DEFAULT",
        "ASSIGN IN STEAMVR BINDING SETTINGS",
        "Loading…", "New chat in progress", "Current chat: ",
    };
    static const UiStrings ja = {
        "Voice Interface for Muse", "Voice Interface for Muse",
        "通話を開始", "通話を終了",
        "バーをつかんで移動", "移動中…離すと確定",
        "リセット",
        "接続先：", "バージョン：",
        "通話状態", "接続方法",
        "使用するブラウザー（切り替えると再ログイン）",
        "オーバーレイウィンドウの追従先",
        "パネルのサイズ", "パネルの配置と表示",
        "自動起動", "設定画面の表示先",
        "外部ブラウザー", "内蔵ブラウザー",
        "自動選択",
        "左手", "右手", "HMD",
        "HMDに追従中はパネルの直接操作が無効になります",
        "位置をリセット", "パネル：表示中",
        "パネル：非表示",
        "自動起動：ON", "自動起動：OFF",
        "デスクトップに設定画面を表示：ON",
        "デスクトップに設定画面を表示：OFF",
        "内蔵を表示", "ブラウザーを再起動",
        "接続の状態", "接続方法が未選択です",
        "エンジン：WebView2（内蔵）", "使用ブラウザー：", "起動中：",
        "接続方法を選んでください",
        "内蔵ブラウザーでログインしてください",
        "ブラウザーでログインしてください", "起動しています",
        "ボタン割り当て（初期設定）",
        "左バンパー長押し　話しかける：",
        "左十字キー上　通話の開始／終了",
        "左十字キー右　全文表示／折りたたみ",
        "SteamVRバインド設定で変更できます",
        "設定は自動で保存されます", "言語",
        "話し方：", "長押し", "トグル",
        "左バンパーを押す　話しかける：",
        "チャットログの表示設定", "ログの表示：オン",
        "ログの表示：オフ",
        "ログの表示時間", "Muse", "チャット",
        "全文を表示", "折りたたむ",
        "全文表示中はログを消さない：ON", "全文表示中はログを消さない：OFF",
        "SteamVRバインド設定を開く",
        "トリガー 押す／グリップ つかむ専用",
        "レーザーポインターの角度変更", "上下", "左右", "リセット",
        // a47: tabbed settings UI.
        "通話", "表示と入力", "チャットログ", "ブラウザー", "その他",
        "ブラウザータブを開く　>",
        "※内蔵ブラウザーの画面は「ブラウザー」タブで確認可能",
        "いまの状態", "通話", "マイク", "音声出力",
        "ミュート中（発話ボタンで解除）", "開いている",
        "文字サイズ", "小", "中", "大",
        "チャットログのプレビュー", "ポップアップの大きさ",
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
        "パネル位置の調整（移動cm・回転度）",
        "X（左右）", "Y（上下）", "Z（前後）",
        "ピッチ", "ヨー", "ロール",
        "アプリを終了する", "音声入力中", "ミュート中",
        "待機中", "通話中",
        "チャットログの表示方法", "パネルにドッキング", "分離",
        "チャットログの追従先",
        "アバター：左", "アバター：右", "アバター：オフ",
        "サイズ", "速さ",
        "遅延追従：ON", "遅延追従：OFF",
        "チャットログ位置の調整（移動cm・回転度）",
        "チャットログ位置をリセット",
        "通話音量（0〜100%）",
        "最大表示件数",
        "パネルを見ていない時は非表示：ON",
        "パネルを見ていない時は非表示：OFF",
        "パネル表示感度",
        "アバターを再取得する", "アバターを再取得中…",
        "遅延追従の速さ",
        "更新があります",
        "Chromium（システムのブラウザー）",
        "接続中", "接続中…", "もう一度押すと再試行",
        // Chat switching.
        "チャット一覧", "チャット切り替え",
        "チャットの切り替えを有効化する",
        "パネル：表示", "パネル：非表示", "左側", "右側",
        "チャット切り替え", "切り替え候補", "現在のチャット",
        "現在のチャットです", "メインチャット", "（名前なし）",
        "切り替える", "＋新しいサイドチャット",
        "＋新しいサイドチャットを作成", "通話するチャットを選択",
        "チャット一覧を取得できませんでした",
        "接続を確認してから開き直してください",
        "切り替えると通話は終了します",
        "コントローラー操作は既定で未割り当てです",
        "SteamVRのバインド設定で割り当ててください",
        "取得中…", "新規作成中のチャット",
        "現在のチャット：",
    };
    return lang == Language::Japanese ? ja : en;
}

const char* callPhaseText(Language lang, CallPhase phase) {
    const UiStrings& ui = uiStrings(lang);
    switch (phase) {
        case CallPhase::Standby: return ui.standbyState;
        case CallPhase::Connecting: return ui.connecting;
        case CallPhase::InCall: return ui.inCallState;
    }
    return ui.standbyState;
}

std::string subtitleText(Language lang, Status s, bool conversationActive,
                         const std::string& museName, TalkMode talkMode,
                         bool thinking) {
    // a39: the wrist-panel centre line shows state only, in a
    // small fixed vocabulary the user asked for:
    //   待機中 / <name>が思考中 / <name>が発言中 /
    //   あなたが発言中
    // a48: "thinking" needs positive page evidence (typing /
    // generating indicator). An open call by itself is
    // standby: before a48 every in-call idle moment read as
    // thinking, even with nothing being prepared.
    (void)talkMode;
    (void)conversationActive;
    std::string name = museName.empty() ? "MUSE" : museName;
    if (lang == Language::Japanese) {
        switch (s) {
            case Status::Speaking: return name + "が発言中";
            case Status::Listening: return "あなたが発言中";
            case Status::InCall:
            case Status::Idle:
                return thinking ? name + "が思考中" : "待機中";
        }
        return "待機中";
    }
    switch (s) {
        case Status::Speaking: return name + " IS SPEAKING";
        case Status::Listening: return "YOU ARE SPEAKING";
        case Status::InCall:
        case Status::Idle:
            return thinking ? name + " IS THINKING" : "STANDBY";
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
    if (line.rfind("EMBEDDED: ", 0) == 0 &&
        line != "EMBEDDED: LOADING PAGE..." &&
        line != "EMBEDDED: SCRIPT ERROR (RETRYING)" &&
        line != "EMBEDDED: SCRIPT TIMEOUT (RETRYING)")
        return "内蔵ブラウザー：" +
               localizeLine(lang, line.substr(10));
    // Settings detail line (Browser tab / Call tab): states
    // the user may need to act on. The adapters keep these as
    // stable English strings (they also reach the log); only
    // the display is localized here. Keep each Japanese line
    // within the settings box width (26 chars).
    auto startsWith = [&](const char* prefix) {
        return line.rfind(prefix, 0) == 0;
    };
    // Trailing " (n/m)" attempt counter, kept verbatim.
    auto attemptSuffix = [&]() -> std::string {
        size_t p = line.rfind(" (");
        if (p != std::string::npos && !line.empty() &&
            line.back() == ')' &&
            line.find('/', p) != std::string::npos)
            return "（" + line.substr(p + 2, line.size() - p - 3) +
                   "）";
        return "";
    };
    // First run of digits after `pos` (port / seconds / try).
    auto numberAfter = [&](size_t pos) -> std::string {
        size_t b = line.find_first_of("0123456789", pos);
        if (b == std::string::npos) return "";
        size_t e = line.find_first_not_of("0123456789", b);
        return line.substr(b, e == std::string::npos
                                  ? std::string::npos
                                  : e - b);
    };
    if (line == "CONNECTION LOST: RECONNECTING")
        return "接続が切れました：再接続中";
    if (line == "RECOVERY PROFILE: SIGN IN AGAIN")
        return "復旧用プロファイル：再ログインを";
    if (startsWith("RECOVERY PROFILE: SIGN IN"))
        return "復旧用プロファイル：ログインを" + attemptSuffix();
    if (startsWith("PAGE TIMED OUT: AUTO RELOADING"))
        return "ページ応答なし：自動再読込中" + attemptSuffix();
    if (line == "PAGE TIMED OUT: RELOAD IN BROWSER TAB")
        return "ページ応答なし：タブで再読込を";
    if (line == "MANUAL RELAUNCH...")
        return "ブラウザーを再起動しています…";
    if (startsWith("LAUNCHED ") &&
        line.find(" - WAITING FOR PORT ") != std::string::npos)
        return "ブラウザー起動：接続待ち" + attemptSuffix();
    if (line == "LAUNCH FAILED: CHECK KIND/EXE")
        return "起動失敗：種類／実行ファイル確認";
    if (line == "AUTO-LAUNCH OFF: PRESS RELAUNCH")
        return "自動起動OFF：再起動で開始";
    if (line == "LIMIT HIT: CLOSE, THEN RELAUNCH")
        return "起動上限：閉じてから再起動を";
    if (startsWith("BROWSER CLOSED? RELAUNCH ")) {
        std::string secs = numberAfter(25);
        return secs.empty() || secs == "0"
                   ? "ブラウザー終了？再起動できます"
                   : "ブラウザー終了？" + secs + "秒後に再起動";
    }
    if (startsWith("PORT ") &&
        line.find(" CLOSED: NO DEBUG PORT?") !=
            std::string::npos)
        return "ポート" + numberAfter(5) + "に接続できません";
    if (startsWith("CDP TIMEOUT P"))
        return "ブラウザー応答なし：再試行中";
    if (line == "TAB CLOSED: RELAUNCH = NEW TAB")
        return "タブが閉じました：再起動で新規";
    if (startsWith("RETRY IN ")) {
        std::string secs = numberAfter(9);
        size_t tp = line.find("(TRY ");
        std::string tries =
            tp == std::string::npos ? "" : numberAfter(tp + 5);
        return secs + "秒後に再試行" +
               (tries.empty() ? "" : "（" + tries + "回目）");
    }
    if (startsWith("EXISTING BROWSER, PORT "))
        return "起動中のブラウザーに接続中";
    if (line == "EMBEDDED: LOADING PAGE...")
        return "ページを読み込んでいます…";
    if (line == "EMBEDDED WINDOW: SIGN IN IF ASKED")
        return "必要なら内蔵画面でログインを";
    if (line == "SIGN IN IN THE EMBEDDED WINDOW" ||
        line == "LOGIN WAIT: SIGN IN IN APP WINDOW")
        return "内蔵画面でログインしてください";
    if (line == "EMBEDDED: SCRIPT ERROR (RETRYING)")
        return "内蔵画面エラー：再試行中";
    if (line == "EMBEDDED: SCRIPT TIMEOUT (RETRYING)")
        return "内蔵画面応答なし：再試行中";
    if (line == "RELAUNCH = RETRY")
        return "「ブラウザーを再起動」で再試行";
    if (line == "RECOVERING (RELAUNCH = RETRY NOW)")
        return "復旧中（再起動で今すぐ再試行）";
    if (line == "USE BROWSER ADAPTER OR REBUILD WITH WEBVIEW2" ||
        line == "USE EXTERNAL BROWSER")
        return "外部ブラウザーを使ってください";
    if (line == "WEBVIEW2LOADER.DLL NEXT TO EXE?")
        return "WebView2Loader.dllがありません";
    if (line == "ENTRY POINT NOT FOUND")
        return "WebView2の読み込みに失敗";
    if (line == "INSTALL EDGE WEBVIEW2 RUNTIME")
        return "WebView2ランタイムが必要です";
    // Embedded navigation failures: "<reason> (AUTO
    // RELOADING...)" / "(RETRYING...)" / "(RELAUNCH =
    // RETRY)", where <reason> is a WebView2 error name,
    // optionally with " HTTP nnn". The reason itself is
    // log-grade detail; the display only needs the state
    // (and the HTTP code, when there is one).
    for (const auto& suffix :
         {std::pair<const char*, const char*>{
              " (AUTO RELOADING...)", "：自動再読込中"},
          {" (RETRYING...)", "：再試行中"},
          {" (RELAUNCH = RETRY)", "：再起動で再試行"}}) {
        size_t sl = std::string(suffix.first).size();
        if (line.size() > sl &&
            line.compare(line.size() - sl, sl, suffix.first) ==
                0) {
            std::string head = line.substr(0, line.size() - sl);
            size_t hp = head.rfind(" HTTP ");
            std::string code =
                hp == std::string::npos
                    ? ""
                    : "（HTTP " +
                          head.substr(hp + 6) + "）";
            return "ページ読み込み失敗" + code + suffix.second;
        }
    }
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
        line.find(" AVAILABLE") != std::string::npos) {
        // "UPDATE: b6 AVAILABLE (NOW b5)" -> concise
        // Japanese that fits the Other-tab status box
        // (the verbatim tail used to truncate mid-tag).
        std::string tag = line.substr(
            8, line.find(" AVAILABLE") - 8);
        std::string now;
        size_t np = line.find("(NOW ");
        if (np != std::string::npos &&
            line.back() == ')')
            now = line.substr(np + 5, line.size() - np - 6);
        return "アプリの更新：" + tag + "があります" +
               (now.empty() ? "" : "（現在 " + now + "）");
    }
    if (line.rfind("UPDATE: ", 0) == 0 &&
        line.find(" READY") != std::string::npos)
        return "アプリの更新：" + line.substr(8);
    if (line.rfind("UPDATE: ", 0) == 0)
        return "アプリの更新：" + line.substr(8);
    return line;
}

}  // namespace muse_voice
