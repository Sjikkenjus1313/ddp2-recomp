#include "ddp2/i18n.h"

#include <array>

namespace ddp2 {

UiLanguage resolve_ui_language(UiLanguage pref, GameRegion region) {
    if (pref != UiLanguage::Auto) return pref;
    switch (region) {
        case GameRegion::World:    return UiLanguage::English;
        case GameRegion::Japan:    return UiLanguage::Japanese;
        case GameRegion::Korea:    return UiLanguage::Korean;
        case GameRegion::Taiwan:   return UiLanguage::TradChinese;
        case GameRegion::HongKong: return UiLanguage::TradChinese;
        case GameRegion::China:    return UiLanguage::SimpChinese;
    }
    return UiLanguage::English;
}

namespace {

struct LangRow {
    const char* en;
    const char* jp;
    const char* kr;
    const char* tc;
    const char* sc;
};

// Table order matches StrId enum 1:1
constexpr std::array<LangRow, static_cast<size_t>(StrId::Count)> kStrings = {{
    // Launcher Tabs
    { "PLAY (18 SETS)",  "プレイ (18種)",    "플레이 (18종)",     "開始遊戲 (18版)",  "开始游戏 (18版)" },
    { "SETTINGS",        "設定",             "설정",              "設定",             "设置" },
    { "RECORDS",         "記録",             "기록",              "紀錄",             "记录" },
    { "ABOUT GAME",      "ゲーム紹介",        "게임 정보",          "關於遊戲",         "关于游戏" },

    // Pause Menu Tabs
    { "RESUME",          "再開",             "계속",              "繼續",             "继续" },
    { "STATES",          "ステート",          "세이브",            "即時存檔",         "即时存档" },
    { "PRACTICE",        "練習",             "연습",              "練習",             "练习" },
    { "GAMEPLAY",        "ゲーム設定",        "게임 설정",          "遊戲設定",         "游戏设置" },
    { "DISPLAY",         "表示",             "화면",              "顯示",             "显示" },
    { "CONTROLS",        "操作",             "조작",              "按鍵",             "按键" },
    { "ABOUT",           "紹介",             "정보",              "關於",             "关于" },

    // Launcher UI
    { "DODONPACHI II : BEE STORM", "怒首領蜂II : BEE STORM", "도돈파치 II : 비 스톰", "怒首領蜂II : 蜂暴", "怒首领蜂II : 蜂暴" },
    { "LAUNCH GAME",     "ゲーム起動",        "게임 시작",          "啟動遊戲",         "启动游戏" },
    { "RESCAN ROMS",     "ROM再読込",        "ROM 다시 스캔",      "重新掃描ROM",      "重新扫描ROM" },
    { "EXIT",            "終了",             "종료",              "離開",             "退出" },
    { "GAMEPLAY & DIFFICULTY", "ゲームプレイ・難易度", "게임플레이 및 난이도", "遊戲與難度設定", "游戏与难度设置" },
    { "DISPLAY & AUDIO", "表示・オーディオ",   "화면 및 오디오",      "顯示與音效",       "显示与音效" },
    { "LOCAL SCOREBOARD & 1CC HISTORY", "ハイスコア・1CC履歴", "하이스코어 및 1CC 기록", "本地排行榜與1CC紀錄", "本地排行榜与1CC记录" },
    { "No runs recorded yet. Play a game to post your first score!",
      "記録はまだありません。プレイしてスコアを残しましょう!",
      "기록이 없습니다. 플레이하여 첫 점수를 남겨보세요!",
      "尚無遊玩紀錄。開始遊戲留下您的第一個高分!",
      "暂无游玩记录。开始游戏留下您的第一个高分!" },

    // Pause Resume Actions
    { "Resume Game",               "ゲームを再開",        "게임 계속하기",       "繼續遊戲",         "继续游戏" },
    { "Quick-Save to Active Slot", "現在スロットへ保存",   "현재 슬롯에 저장",    "快速儲存至目前欄位", "快速保存至当前槽位" },
    { "Quick-Load Active Slot",    "現在スロットを読込",   "현재 슬롯 불러오기",  "快速讀取目前欄位",   "快速读取当前槽位" },
    { "Practice Restart",          "練習リスタート",       "연습 재시작",         "練習快速重開",      "练习快速重开" },
    { "Arcade Operator Menu (F2)", "オペレーターメニュー", "아케이드 설정 (F2)",  "街機測試選單 (F2)", "街机测试菜单 (F2)" },
    { "Soft Reset Machine (F3)",   "ソフトリセット (F3)",  "소프트 리셋 (F3)",    "軟重置主機 (F3)",   "软重置主机 (F3)" },
    { "Return to Launcher",        "ランチャーへ戻る",     "런처로 돌아가기",     "返回啟動器",       "返回启动器" },
    { "Quit to Desktop",           "デスクトップへ終了",   "바탕화면으로 종료",   "退出至桌面",       "退出到桌面" },

    // Gameplay / Difficulty / Extend Settings
    { "Difficulty",                "難易度",              "난이도",              "難度",             "难度" },
    { "Difficulty Mode",           "難易度モード",         "난이도 모드",         "難度模式",         "难度模式" },
    { "Starting Lives",            "初期残機数",           "시작 잔기",           "初始殘機數",       "初始残机数" },
    { "Bonus Life (Extend)",       "エクステンド",         "보너스 잔기",         "加台獎勵",         "加台奖励" },
    { "Stage 7 Hibachi Unlock",    "7面 秘蜂(真ボス)解放", "7면 히바치 해금",     "第7關 真頭目解鎖",  "第7关 真头目解锁" },
    { "Free Play (DIP)",           "フリープレイ",         "프리 플레이",         "免費遊玩",         "免费游玩" },
    { "Menu Language",             "メニュー言語",         "메뉴 언어",           "選單語言",         "菜单语言" },
    { "Soundtrack (SCDC-00126)",   "サウンドトラック",     "사운드트랙",          "原聲音樂",         "原声音乐" },
    { "Trigger Track Test",        "トラック再生テスト",   "트랙 재생 테스트",    "試聽音軌",         "试听音轨" },
    { "Reset Stage Bests",         "各面ベスト初期化",     "스테이지 기록 초기화", "重置關卡最佳",     "重置关卡最佳" },

    // Display Settings
    { "Fullscreen Mode",           "フルスクリーン",       "전체 화면",           "全螢幕模式",       "全屏模式" },
    { "Screen Orientation",        "画面向き (縦/横)",     "화면 방향",           "畫面方向",         "画面方向" },
    { "TATE Rotation",             "縦画面 回転方向",      "세로 회전 방향",      "直向旋轉方向",     "竖屏旋转方向" },
    { "Arcade Aspect Ratio",       "アーケード比率",       "아케이드 화면비",     "街機長寬比",       "街机长宽比" },
    { "Screen Size Zoom",          "画面ズーム",           "화면 확대",           "畫面縮放",         "画面缩放" },
    { "HD Graphics Filter",        "HDフィルター",         "HD 필터",             "HD 畫質濾鏡",      "HD 画质滤镜" },
    { "CRT Scanlines",             "CRTスキャンライン",    "CRT 스캔라인",        "CRT 掃描線",       "CRT 扫描线" },
    { "M2 Widescreen Sidebars",    "M2サイドガジェット",   "M2 사이드 가젯",      "M2 側邊資訊欄",    "M2 侧边信息栏" },
    { "Sprite Hitbox Overlay",     "当たり判定表示",       "히트박스 표시",       "判定框顯示",       "判定框显示" },
    { "Integer Scaling",           "整数スケーリング",     "정수 배율",           "整數縮放",         "整数缩放" },
    { "Master Volume",             "マスター音量",         "마스터 볼륨",         "主音量",           "主音量" },

    // Sidebar / Gadget Headers
    { "SCORE & STAGE PB",          "スコア・各面自己ベスト", "점수 및 스테이지 기록", "分數與關卡紀錄",  "分数与关卡记录" },
    { "TOTAL SCORE",               "合計スコア",           "총 점수",             "總分數",           "总分数" },
    { "ALL-TIME HI-SCORE",         "ハイスコア",           "최고 점수",           "最高紀錄",         "最高记录" },
    { "SHIP STATUS & POWER",       "自機ステータス・パワー", "기체 상태 및 파워",   "戰機狀態與火力",   "战机状态与火力" },
    { "LIVES",                     "残機",                 "잔기",                "殘機",             "残机" },
    { "BOMBS",                     "ボム",                 "폭탄",                "炸彈",             "炸弹" },
    { "ENERGY",                    "エネルギー",           "에너지",              "能量",             "能量" },
    { "BOSS VITALITY",             "ボス耐久力",           "보스 체력",           "頭目血量",         "头目血量" },
    { "STAGE LADDER & BESTS",      "ステージ進捗・ベスト", "스테이지 기록",       "關卡進度與最佳",   "关卡进度与最佳" },
    { "ARCADE INPUT MONITOR",      "入力モニター",         "입력 모니터",         "輸入監控",         "输入监控" },
    { "NOW PLAYING",               "再生中 BGM",           "재생 중 BGM",         "正在播放",         "正在播放" },
    { "SAVESTATE & PRACTICE",      "ステート・練習",       "세이브 및 연습",      "存檔與練習",       "存档与练习" },

    // Difficulty Value Labels
    { "EASY",                      "イージー (EASY)",      "쉬움 (EASY)",         "簡單 (EASY)",      "简单 (EASY)" },
    { "NORMAL",                    "ノーマル (NORMAL)",    "보통 (NORMAL)",       "普通 (NORMAL)",    "普通 (NORMAL)" },
    { "HARD",                      "ハード (HARD)",        "어려움 (HARD)",       "困難 (HARD)",      "困难 (HARD)" },
    { "VERY HARD",                 "ベリーハード",         "매우 어려움",         "極難 (V.HARD)",    "极难 (V.HARD)" },

    // Generic States
    { "ON",                        "ON",                   "켜짐",                "開啟",             "开启" },
    { "OFF",                       "OFF",                  "꺼짐",                "關閉",             "关闭" },
    { "SAVED",                     "保存済",               "저장됨",              "已儲存",           "已保存" },
    { "EMPTY",                     "空き",                 "비어 있음",           "空白",             "空白" },
    { "PINNED",                    "固定済",               "고정됨",              "已釘選",           "已固定" },
    { "READY",                     "準備完了",             "준비 완료",           "已就緒",           "已就绪" },
    { "MISSING",                   "未検出",               "누락됨",              "缺少ROM",          "缺少ROM" },
}};

} // namespace

const char* tr(StrId id, UiLanguage lang) {
    const size_t idx = static_cast<size_t>(id);
    if (idx >= kStrings.size()) return "";
    const auto& row = kStrings[idx];
    switch (lang) {
        case UiLanguage::Japanese:    return row.jp;
        case UiLanguage::Korean:      return row.kr;
        case UiLanguage::TradChinese: return row.tc;
        case UiLanguage::SimpChinese: return row.sc;
        case UiLanguage::Auto:
        case UiLanguage::English:
        default:                      return row.en;
    }
}

} // namespace ddp2
