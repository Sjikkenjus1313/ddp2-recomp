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
    { "GAMEPLAY & MODES", "ゲームモード・難易度", "게임 모드 및 난이도", "遊戲模式與難度",   "游戏模式与难度" },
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

    // Gameplay / Mode / Difficulty / Extend Settings
    { "Game Mode",                 "ゲームモード",         "게임 모드",           "遊戲模式",         "游戏模式" },
    { "CAVE Dynamic Slowdown",     "CAVE処理落ち再現",     "CAVE 슬로우다운",     "CAVE 動態慢動作",  "CAVE 动态慢动作" },
    { "Difficulty",                "難易度",              "난이도",              "難度",             "难度" },
    { "Difficulty Engine",         "難易度方式",           "난이도 방식",         "難度引擎",         "难度引擎" },
    { "Starting Lives",            "初期残機数",           "시작 잔기",           "初始殘機數",       "初始残机数" },
    { "Bonus Life (Extend)",       "エクステンド",         "보너스 잔기",         "加台獎勵",         "加台奖励" },
    { "Stage 7 Hibachi Unlock",    "7面 秘蜂(真ボス)解放", "7면 히바치 해금",     "第7關 真頭目解鎖",  "第7关 真头目解锁" },
    { "Free Play (DIP)",           "フリープレイ",         "프리 플레이",         "免費遊玩",         "免费游玩" },
    { "Menu Language",             "メニュー言語",         "메뉴 언어",           "選單語言",         "菜单语言" },
    { "Soundtrack (SCDC-00126)",   "サウンドトラック",     "사운드트랙",          "原聲音樂",         "原声音乐" },
    { "Trigger Track Test",        "トラック再生テスト",   "트랙 재생 테스트",    "試聽音軌",         "试听音轨" },
    { "Reset Stage Bests",         "各面ベスト初期化",     "스테이지 기록 초기화", "重置關卡最佳",     "重置关卡最佳" },
    { "Ship Firepower",            "自機火力バランス",     "기체 화력 밸런스",    "戰機火力平衡",     "战机火力平衡" },

    // Display & System Settings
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
    { "Rapid-Fire Autofire Rate",  "連射速度 (オート連射)", "연사 속도",           "自動連射頻率",     "自动连射频率" },
    { "PGM System BIOS",           "PGMシステムBIOS",      "PGM 시스템 BIOS",     "PGM 系統 BIOS",    "PGM 系统 BIOS" },
    { "CPU Execution Engine",      "CPU実行エンジン",      "CPU 실행 엔진",       "CPU 執行引擎",     "CPU 执行引擎" },

    // Controls & Practice Sub-Menu Labels
    { "CONTROLS REMAPPER - [ENTER/A] Rebind   [DEL/Y] Clear",
      "キー設定 - [ENTER/A] 割当変更  [DEL/Y] 解除",
      "조작 설정 - [ENTER/A] 키 변경  [DEL/Y] 초기화",
      "按鍵設定 - [ENTER/A] 重新綁定  [DEL/Y] 清除",
      "按键设置 - [ENTER/A] 重新绑定  [DEL/Y] 清除" },
    { "ACTION",                    "操作項目",             "동작",                "動作",             "动作" },
    { "KEYBOARD",                  "キーボード",           "키보드",              "鍵盤",             "键盘" },
    { "XINPUT / PAD",              "XInput/パッド",        "XInput/패드",         "XInput/手把",      "XInput/手柄" },
    { "DINPUT / STICK",            "DInput/アケコン",      "DInput/스틱",         "DInput/搖桿",      "DInput/摇杆" },
    { "Reset All Controls to Default", "操作設定を初期化", "모든 조작 초기화",    "重設所有按鍵為預設", "重置所有按键为默认" },
    { "STAGE & BOSS BOOKMARKS  [S/X: Save] [A/ENT: Warp]",
      "面・ボスブックマーク [S/X:保存] [A/ENT:移動]",
      "스테이지/보스 북마크 [S/X:저장] [A/ENT:이동]",
      "關卡與頭目書籤 [S/X:儲存] [A/ENT:傳送]",
      "关卡与头目书签 [S/X:保存] [A/ENT:传送]" },
    { "TRAINING TOOLS & REPLAYS (.ddp2rep)",
      "練習ツール・リプレイ (.ddp2rep)",
      "연습 도구 및 리플레이 (.ddp2rep)",
      "練習工具與重播 (.ddp2rep)",
      "练习工具与回放 (.ddp2rep)" },
    { "Start Recording Deterministic Replay",
      "リプレイ録画を開始",
      "리플레이 녹화 시작",
      "開始錄製精確重播",
      "开始录制精确回放" },
    { "STOP & SAVE REPLAY",
      "録画停止・保存",
      "녹화 중지 및 저장",
      "停止並儲存重播",
      "停止并保存回放" },
    { "Grant MAX Shot Power (LV 4)",
      "ショットパワーMAX付与 (LV 4)",
      "샷 파워 MAX 부여 (LV 4)",
      "獲得滿級火力 (LV 4)",
      "获得满级火力 (LV 4)" },
    { "Refill Bombs (5) & Full Energy Bar",
      "ボム(5)・エネルギー全回復",
      "폭탄(5) 및 에너지 최대 충전",
      "補滿炸彈(5)與能量條",
      "补满炸弹(5)与能量槽" },
    { "Grant 5 Lives (Training Room)",
      "残機5付与 (練習用)",
      "잔기 5 부여 (연습용)",
      "獲得5條命 (練習專用)",
      "获得5条命 (练习专用)" },
    { "Invincible Drill Mode",
      "無敵練習モード",
      "무적 연습 모드",
      "無敵練習模式",
      "无敌练习模式" },
    { "Practice Speed",
      "練習スピード",
      "연습 속도",
      "練習速度",
      "练习速度" },
    { "SAVED REPLAYS (SELECT & PRESS ENTER/A):",
      "保存済みリプレイ (選択してENTER/A):",
      "저장된 리플레이 (선택 후 ENTER/A):",
      "已儲存的重播 (選擇後按 ENTER/A):",
      "已保存的回放 (选择后按 ENTER/A):" },

    // Sidebar / Gadget Headers
    { "SCORE & STAGE PB",          "スコア・各面自己ベスト", "점수 및 스테이지 기록", "分數與關卡紀錄",  "分数与关卡记录" },
    { "TOTAL SCORE",               "合計スコア",           "총 점수",             "總分數",           "总分数" },
    { "ALL-TIME HI-SCORE",         "ハイスコア",           "최고 점수",           "最高紀錄",         "最高记录" },
    { "SHIP STATUS & POWER",       "自機ステータス・パワー", "기체 상태 및 파워",   "戰機狀態與火力",   "战机状态与火力" },
    { "LIVES",                     "残機",                 "잔기",                "殘機",             "残机" },
    { "BOMBS",                     "ボム",                 "폭탄",                "炸彈",             "炸弹" },
    { "ENERGY",                    "エネルギー",           "에너지",              "能量",             "能量" },
    { "BOSS VITALITY",             "ボス耐久力",           "보스 체력",           "頭目血量",         "头目血量" },
    { "SUB-PARTS ARMOR",           "部位パーツ耐久",       "부위 파츠 내구",      "部位裝甲",         "部位装甲" },
    { "TARGET DESTROYED!",         "ターゲット撃破!",      "타겟 격파!",          "目標已摧毀!",      "目标已摧毁!" },
    { "STAGE LADDER & BESTS",      "ステージ進捗・ベスト", "스테이지 기록",       "關卡進度與最佳",   "关卡进度与最佳" },
    { "ARCADE INPUT MONITOR",      "入力モニター",         "입력 모니터",         "輸入監控",         "输入监控" },
    { "NOW PLAYING",               "再生中 BGM",           "재생 중 BGM",         "正在播放",         "正在播放" },
    { "SAVESTATE & PRACTICE",      "ステート・練習",       "세이브 및 연습",      "存檔與練習",       "存档与练习" },
    { "CAVE SLOWDOWN",             "処理落ち中",           "슬로우다운",          "動態慢動作",       "动态慢动作" },

    // Game Mode Value Labels
    { "ARCADE (Original 2001)",    "アーケード (2001年原作)", "아케이드 (2001 원작)", "街機模式 (2001原版)", "街机模式 (2001原版)" },
    { "ARRANGE (Max Power Remix)", "アレンジ (火力MAX・特別版)", "어레인지 (풀파워 리믹스)", "編曲模式 (滿火力加強)", "编曲模式 (满火力加强)" },
    { "BLACK LABEL (CAVE Maniac)", "ブラックレーベル (極)",  "블랙 라벨 (매니악)",  "黑標模式 (CAVE狂熱)", "黑标模式 (CAVE狂热)" },
    { "DEATH LABEL (Ultra Hell)",  "デスレーベル (超絶弾幕)", "데스 라벨 (초지옥)",  "死亡標籤 (終極彈幕)", "死亡标签 (终极弹幕)" },

    // CAVE Slowdown Value Labels
    { "AUTO (Black/Death Label)",  "自動 (BL/DL時のみ有効)", "자동 (BL/DL 모드)",   "自動 (黑標/死標啟用)", "自动 (黑标/死标启用)" },
    { "LIGHT (80% Floor)",         "軽め (最大80%速度)",    "약하게 (최저 80%)",   "輕度 (最低80%速度)",  "轻度 (最低80%速度)" },
    { "HEAVY (64% CAVE DOJ)",      "重め (大往生風64%)",    "강하게 (DOJ풍 64%)",  "重度 (大往生風64%)",  "重度 (大往生风64%)" },
    { "OFF (100% Locked)",         "OFF (常時100%固定)",   "꺼짐 (100% 고정)",    "關閉 (鎖定100%)",     "关闭 (锁定100%)" },

    // Difficulty Value Labels
    { "EASY",                      "イージー (EASY)",      "쉬움 (EASY)",         "簡單 (EASY)",      "简单 (EASY)" },
    { "NORMAL",                    "ノーマル (NORMAL)",    "보통 (NORMAL)",       "普通 (NORMAL)",    "普通 (NORMAL)" },
    { "HARD",                      "ハード (HARD)",        "어려움 (HARD)",       "困難 (HARD)",      "困难 (HARD)" },
    { "VERY HARD",                 "ベリーハード",         "매우 어려움",         "極難 (V.HARD)",    "极难 (V.HARD)" },

    // About / Navigation Hints
    { "< LEFT / RIGHT PAGE >",     "< 左右キーでページ切替 >", "< 좌/우 페이지 이동 >", "< 左右鍵切換頁數 >", "< 左右键切换页数 >" },
    { "UP/DN: Select   L/R: Adjust   Q/E or LB/RB: Tab   ENTER/A: OK   ESC/B: Resume",
      "上下:選択  左右:変更  Q/E・LB/RB:タブ  ENTER/A:決定  ESC/B:再開",
      "상하:선택  좌우:조정  Q/E·LB/RB:탭  ENTER/A:확인  ESC/B:재개",
      "上下:選擇  左右:調整  Q/E或LB/RB:分頁  ENTER/A:確認  ESC/B:返回",
      "上下:选择  左右:调整  Q/E或LB/RB:分页  ENTER/A:确认  ESC/B:返回" },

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

const char* tr_game_mode(GameMode m, UiLanguage lang) {
    switch (m) {
        case GameMode::Arcade:     return tr(StrId::ModeArcade, lang);
        case GameMode::Arrange:    return tr(StrId::ModeArrange, lang);
        case GameMode::BlackLabel: return tr(StrId::ModeBlackLabel, lang);
        case GameMode::DeathLabel: return tr(StrId::ModeDeathLabel, lang);
    }
    return tr(StrId::ModeArcade, lang);
}

const char* tr_slowdown_mode(SlowdownMode s, UiLanguage lang) {
    switch (s) {
        case SlowdownMode::AutoCave: return tr(StrId::SlowAutoCave, lang);
        case SlowdownMode::Light:    return tr(StrId::SlowLight, lang);
        case SlowdownMode::Heavy:    return tr(StrId::SlowHeavy, lang);
        case SlowdownMode::Off:      return tr(StrId::SlowOff, lang);
    }
    return tr(StrId::SlowAutoCave, lang);
}

} // namespace ddp2
