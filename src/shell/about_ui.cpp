#include "ddp2/about_ui.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace ddp2::ui {

namespace {

int lang_col(UiLanguage lang) {
    switch (lang) {
        case UiLanguage::Japanese:    return 1;
        case UiLanguage::Korean:      return 2;
        case UiLanguage::TradChinese: return 3;
        case UiLanguage::SimpChinese: return 4;
        case UiLanguage::Auto:
        case UiLanguage::English:
        default:                      return 0;
    }
}

struct L5 {
    const char* s[5];
    const char* get(UiLanguage lang) const { return s[lang_col(lang)]; }
};

void draw_lines(uint32_t* buf, int w, int h, int x, int& ty, int step,
                const L5* rows, int count, UiLanguage lang,
                uint32_t normal_col, uint32_t accent_col, const char* accent_prefix = nullptr) {
    for (int i = 0; i < count; ++i) {
        const char* txt = rows[i].get(lang);
        if (txt && txt[0] != '\0') {
            bool is_acc = false;
            if (accent_prefix) {
                for (const char* p = accent_prefix; *p; ++p) {
                    if (txt[0] == *p) { is_acc = true; break; }
                }
            }
            draw_text_shadow(buf, w, h, x, ty, txt, is_acc ? accent_col : normal_col, 1);
        }
        ty += step;
    }
}

constexpr L5 kPageTitles[kAboutPageCount] = {
    {{ "1/11  HISTORY & DEVELOPERS",
       "1/11  歴史と開発スタッフ",
       "1/11  역사 및 개발진",
       "1/11  歷史與開發團隊",
       "1/11  历史与开发团队" }},
    {{ "2/11  SHIPS & COMBAT STYLES",
       "2/11  自機タイプと戦闘スタイル",
       "2/11  기체 및 전투 스타일",
       "2/11  戰機介紹與戰鬥風格",
       "2/11  战机介绍与战斗风格" }},
    {{ "3/11  SCORING, CHAIN & STAGE 7 TLB",
       "3/11  コンボ・蜂アイテム・7面真ボス",
       "3/11  스코어링·체인 및 7면 진보스",
       "3/11  連段計分與第7關真頭目",
       "3/11  连段计分与第7关真头目" }},
    {{ "4/11  ROM VERSIONS (100/101/102) & 6 REGIONS",
       "4/11  ROMバージョン(100/101/102)と6地域版",
       "4/11  ROM 버전(100/101/102) 및 6개 지역",
       "4/11  ROM版本(100/101/102)與六大地區",
       "4/11  ROM版本(100/101/102)与六大地区" }},
    {{ "5/11  IGS PGM HARDWARE & RECOMPILATION",
       "5/11  IGS PGM基板と静的再コンパイル",
       "5/11  IGS PGM 기판 및 정적 재컴파일",
       "5/11  IGS PGM硬體架構與靜態重編譯",
       "5/11  IGS PGM硬件架构与静态重编译" }},
    {{ "6/11  PRACTICE MODE, REPLAYS & HOTKEYS",
       "6/11  練習モード・リプレイ・ショートカット",
       "6/11  연습 모드·리플레이 및 단축키",
       "6/11  練習模式、重播與快捷鍵",
       "6/11  练习模式、回放与快捷键" }},
    {{ "7/11  SECRETS, HIDDEN 1UP, BEES & OST",
       "7/11  隠し1UP・蜂アイテム・公式サントラ",
       "7/11  숨겨진 1UP·황금벌 및 공식 OST",
       "7/11  隱藏1UP、黃金蜂與官方原聲帶",
       "7/11  隐藏1UP、黄金蜂与官方原声带" }},
    {{ "8/11  DIFFICULTY: OPERATOR vs RECOMP",
       "8/11  難易度: アーケード原作 vs リコンプ",
       "8/11  난이도: 아케이드 원작 vs 리컴프",
       "8/11  難度解析: 街機原版 vs 重編譯增強",
       "8/11  难度解析: 街机原版 vs 重编译增强" }},
    {{ "9/11  ARRANGE MODE & CUSTOM SOUNDTRACK",
       "9/11  アレンジモード & カスタムBGM導入",
       "9/11  어레인지 모드 및 커스텀 OST 가이드",
       "9/11  編曲模式 (ARRANGE) 與自訂原聲音樂",
       "9/11  编曲模式 (ARRANGE) 与自定义原声" }},
    {{ "10/11 BLACK / DEATH LABEL & CAVE SLOWDOWN",
       "10/11 ブラック/デスレーベル & CAVE処理落ち",
       "10/11 블랙/데스 라벨 및 CAVE 슬로우다운",
       "10/11 黑標/死標模式與 CAVE 動態慢動作",
       "10/11 黑标/死标模式与 CAVE 动态慢动作" }},
    {{ "11/11 A THANK YOU TO THE ORIGINAL CREATORS",
       "11/11 原作クリエイターの皆様へ感謝を込めて",
       "11/11 원작 제작진 여러분께 드리는 감사의 편지",
       "11/11 致原作開發團隊的感謝信",
       "11/11 致原作开发团队的感谢信" }},
};

} // namespace

const char* about_page_title(int page_idx, UiLanguage lang) {
    if (page_idx < 0 || page_idx >= kAboutPageCount) {
        return tr(StrId::TabAbout, lang);
    }
    return kPageTitles[page_idx].get(lang);
}

void render_about_game_panel(uint32_t* buf, int w, int h,
                             int x, int y, int rw, int rh,
                             int page_idx, UiLanguage lang) {
    page_idx = std::clamp(page_idx, 0, kAboutPageCount - 1);

    // Sub-header pill strip showing page title + navigation hint
    const int hdr_h = 34;
    draw_tactical_card(buf, w, h, x, y, rw, hdr_h, 0xFF131926u, Theme::kBorderAmber, Theme::kAmber);
    draw_text_shadow(buf, w, h, x + 14, y + 11, about_page_title(page_idx, lang), Theme::kAmberBright, 1);

    const std::string nav_hint = tr(StrId::AboutNavHint, lang);
    const int hint_w = measure_ui_text(nav_hint, 1);
    draw_text_shadow(buf, w, h, x + rw - hint_w - 14, y + 11, nav_hint, Theme::kTextMid, 1);

    const int cy = y + hdr_h + 12;
    const int ch = rh - hdr_h - 12;

    if (page_idx == 0) {
        // PAGE 1: HISTORY & DEVELOPERS
        const int left_w = rw - 176;
        draw_tactical_card(buf, w, h, x, cy, left_w, ch, Theme::kBgCard, Theme::kBorderDim, Theme::kAmber);

        int ty = cy + 14;
        draw_hi_text(buf, w, h, x + 16, ty, "DODONPACHI II: BEE STORM (2001)",
                     0xFFFFF8C4u, 0xFFE08C18u, HiFontSize::Large);
        ty += 26;

        static constexpr L5 kSub = {{
            "THE ONLY DONPACHI NOT DEVELOPED BY CAVE - AND THE GAME THAT SAVED THEM!",
            "CAVE以外が開発した唯一の怒首領蜂 - そしてCAVEを救った歴史的作品!",
            "CAVE가 아닌 IGS가 개발한 유일한 도돈파치 - CAVE를 구한 흥행작!",
            "唯一非 CAVE 開發的怒首領蜂 - 卻成為拯救 CAVE 街機事業的轉捩點!",
            "唯一非 CAVE 开发的怒首领蜂 - 却成为拯救 CAVE 街机事业的转折点!"
        }};
        draw_text_shadow(buf, w, h, x + 16, ty, kSub.get(lang), Theme::kCyan, 1);
        ty += 20;

        static constexpr L5 kStory[] = {
            {{ "- Developed in Taiwan by IGS (International Games System) on their custom",
               "- 台湾IGS社が自社開発のPGM基板上でCAVE公式ライセンスを受け制作。",
               "- 대만 IGS사가 자체 PGM 기판으로 CAVE 공식 라이선스를 받아 개발.",
               "- 由台灣鈊象電子(IGS)獲 CAVE 官方授權，於自家 PGM 街機基板開發。",
               "- 由台湾鈊象电子(IGS)获 CAVE 官方授权，于自家 PGM 街机基板开发。" }},
            {{ "  PolyGame Master (PGM) arcade board under an official license from CAVE.",
               "  日本では2001年にカプコンより発売され、ゲームマシン誌ランキング8位を記録。",
               "  일본에서는 2001년 캡콤이 유통하며 아케이드 차트 8위를 기록했습니다.",
               "  2001年由 Capcom 在日本發行，登上日本街機排行榜第8名。",
               "  2001年由 Capcom 在日本发行，登上日本街机排行榜第8名。" }},
            {{ "- Historical Turning Point: In 2001 CAVE planned to exit arcades after Progear.",
               "- 歴史的転換点: 当時プロギアの嵐後にアーケード撤退を検討していたCAVEは、",
               "- 역사적 전환점: 2001년 아케이드 철수를 고민하던 CAVE는 비 스톰의 대히트에",
               "- 歷史轉捩點: 2001年 CAVE 原計畫退出街機市場，本作大賣讓 CAVE 決定留駐，",
               "- 历史转折点: 2001年 CAVE 原计划退出街机市场，本作大卖让 CAVE 决定留驻，" }},
            {{ "  Bee Storm's hit convinced CAVE to adopt PGM for DaiOuJou, Ketsui & Espgaluda!",
               "  本作のヒットで撤退を撤回し、大往生・ケツイ・エスプガルーダをPGMで開発!",
               "  힘입어 PGM 기판으로 대왕생·케츠이·에스프가루다를 연달아 개발했습니다!",
               "  並採用 PGM 基板打造《怒首領蜂大往生》《決意》《聖戰之翼》!",
               "  并采用 PGM 基板打造《怒首领蜂大往生》《决意》《圣战之翼》!" }},
            {{ "", "", "", "", "" }},
            {{ "* KEY IGS DEVELOPMENT TEAM:",
               "* 主なIGS開発スタッフ:",
               "* 주요 IGS 개발진:",
               "* IGS 核心開發團隊:",
               "* IGS 核心开发团队:" }},
            {{ "  Director : WHY                 Producer : Vee",
               "  ディレクター : WHY             プロデューサー : Vee",
               "  디렉터 : WHY                   프로듀서 : Vee",
               "  總監 : WHY                     製作人 : Vee",
               "  总监 : WHY                     制作人 : Vee" }},
            {{ "  Program  : Laisam, Hawk Chen   Designer : Yan [Bastard]",
               "  プログラム   : Laisam, Hawk Chen  デザイン : Yan [Bastard]",
               "  프로그램 : Laisam, Hawk Chen   디자인 : Yan [Bastard]",
               "  程式 : Laisam, Hawk Chen       企劃 : Yan [Bastard]",
               "  程序 : Laisam, Hawk Chen       策划 : Yan [Bastard]" }},
            {{ "  Art Team : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB",
               "  グラフィック : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB",
               "  아트 팀 : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB",
               "  美術 : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB",
               "  美术 : MULDER, Swallow, Yang, GUN, Pipy, Kai, C.S.Y, Debby, JOB" }},
        };
        draw_lines(buf, w, h, x + 16, ty, 17, kStory, 9, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        // Right decorative card with 3D Wasp Emblem & quick facts
        const int rx = x + left_w + 12;
        const int rbw = rw - left_w - 12;
        draw_tactical_card(buf, w, h, rx, cy, rbw, ch, 0xFF101520u, Theme::kBorderAmber, Theme::kAmberBright);
        draw_wasp_emblem(buf, w, h, rx + rbw / 2, cy + 68, 44);
        draw_badge(buf, w, h, rx + 24, cy + 124, "IGS PGM 2001", 0xFF2B2210u, Theme::kAmberBright, 1);
        int fy = cy + 154;
        static constexpr L5 kFacts[] = {
            {{ "GENRE : Bullet Hell",  "ジャンル: 弾幕STG",  "장르 : 탄막 슈팅",  "類型: 彈幕射擊",  "类型: 弹幕射击" }},
            {{ "STAGES: 6 + Secret 7", "面数: 全6面+真7面",  "스테이지: 6+진7면", "關卡: 6關+隱藏7", "关卡: 6关+隐藏7" }},
            {{ "LOOPS : 1 Loop Only",  "周回: 1周エンド",    "루프: 1주 완결",    "周目: 單周目",    "周目: 单周目" }},
            {{ "MODES : Arcade,",      "モード: Arcade,",    "모드: Arcade,",     "模式: 街機,",     "模式: 街机," }},
            {{ "  Arrange, BL & DL",   "  Arrange/BL/DL",    "  Arrange/BL/DL",   "  編曲/黑標/死標", "  编曲/黑标/死标" }},
            {{ "SETS  : 3 Ver x 6 Reg","対応: 3版x6地域=18", "지원: 3버전x6지역", "支援: 3版x6地區", "支持: 3版x6地区" }},
        };
        draw_lines(buf, w, h, rx + 12, fy, 16, kFacts, 6, lang, Theme::kTextMid, Theme::kCyan);

    } else if (page_idx == 1) {
        // PAGE 2: SHIPS & COMBAT STYLES (with live vector ship diagrams!)
        const int ship_h = 152;
        const int gap = 12;
        const int card_w = (rw - gap * 2) / 3;

        static constexpr L5 kShipArc[3] = {
            {{ "ARC: 270 DEG WIDE", "広角 270度ワイド", "270도 와이드 샷", "270度超廣角散射", "270度超广角散射" }},
            {{ "ARC:  90 DEG BEAM", "集中 90度レーザー", "90도 집중 빔",   "90度高速集中光束", "90度高速集中光束" }},
            {{ "ARC: 180 DEG DUAL", "中間 180度バランス", "180도 밸런스",   "180度平衡雙向射擊", "180度平衡双向射击" }},
        };
        static constexpr L5 kShipSpd[3] = {
            {{ "SPD: SLOW / EASY",  "速度: 遅 / 初心者向", "속도: 느림/입문",  "速度: 慢 / 入門推薦", "速度: 慢 / 入门推荐" }},
            {{ "SPD: FAST / HARD",  "速度: 速 / 上級者向", "속도: 빠름/상급",  "速度: 快 / 高手向",   "速度: 快 / 高手向" }},
            {{ "SPD: MED / NORMAL", "速度: 標準 / 万能型", "속도: 보통/만능",  "速度: 中 / 全能型",   "速度: 中 / 全能型" }},
        };
        const char* names[3] = { "TYPE-A  (RED)", "TYPE-B  (BLUE)", "TYPE-C  (GREEN)" };
        const uint32_t cols[3] = { Theme::kCrimson, Theme::kCyan, Theme::kEmerald };

        for (int i = 0; i < 3; ++i) {
            const int sx = x + i * (card_w + gap);
            draw_ship_diagram(buf, w, h, sx, cy, card_w, 96, i);
            draw_tactical_card(buf, w, h, sx, cy + 98, card_w, ship_h - 98, Theme::kBgCard, Theme::kBorderDim, 0);
            draw_text_shadow(buf, w, h, sx + 10, cy + 106, names[i], cols[i], 1);
            draw_text_shadow(buf, w, h, sx + 10, cy + 120, kShipArc[i].get(lang), Theme::kTextHi, 1);
            draw_text_shadow(buf, w, h, sx + 10, cy + 134, kShipSpd[i].get(lang), Theme::kTextMid, 1);
        }

        const int by = cy + ship_h + 12;
        const int bh = std::max(96, ch - ship_h - 12);
        const int half_w = (rw - gap) / 2;

        draw_tactical_card(buf, w, h, x, by, half_w, bh, 0xFF1A1418u, Theme::kCrimson, Theme::kCrimson);
        static constexpr L5 kBombHdr = {{ "BOMB STYLE (CLASSIC)", "ボムスタイル (堅実攻略)", "봄 스타일 (생존형)", "炸彈風格 (經典生存)", "炸弹风格 (经典生存)" }};
        static constexpr L5 kBombLines[] = {
            {{ "- Starts with 3-5 stock Spread Bombs.",     "- ストックボムを所持して開始。",          "- 스톡 폭탄을 보유하고 시작합니다.",     "- 攜帶庫存炸彈開局(最多5發)。",       "- 携带库存炸弹开局(最多5发)。" }},
            {{ "- Cancels ALL onscreen bullets into",       "- 画面全体の敵弾を消しスコア化+無敵。",   "- 화면의 모든 적탄을 소거+무적 효과.",   "- 消除全畫面敵彈並轉為分數與無敵。",   "- 消除全画面敌弹并转为分数与无敌。" }},
            {{ "  bonus score items + invulnerability.",    "- 初心者や1CC(ノーコンクリア)に最適!",    "- 초보자 및 1CC 생존 클리어에 최적!",    "- 非常適合新手與一幣通關(1CC)攻略!",   "- 非常适合新手与一币通关(1CC)攻略!" }},
        };
        draw_text_shadow(buf, w, h, x + 14, by + 12, kBombHdr.get(lang), Theme::kCrimson, 1);
        int bty = by + 30;
        draw_lines(buf, w, h, x + 14, bty, 18, kBombLines, 3, lang, Theme::kTextHi, Theme::kAmberBright);

        const int ex = x + half_w + gap;
        draw_tactical_card(buf, w, h, ex, by, half_w, bh, 0xFF111C26u, Theme::kCyan, Theme::kCyan);
        static constexpr L5 kEnHdr = {{ "ENERGY STYLE (GRAZE / SCORING)", "エネルギースタイル (稼ぎ・ハイパー)", "에너지 스타일 (그레이즈/스코어링)", "能量風格 (擦彈高分 / 超載)", "能量风格 (擦弹高分 / 超载)" }};
        static constexpr L5 kEnLines[] = {
            {{ "- No stock bombs: GRAZE bullets to fill",   "- ボム無し: 敵弾カスりでゲージを溜め",    "- 폭탄 없음: 적탄 그레이즈로 게이지 충전", "- 無炸彈: 擦彈累積能量發動超載雷射!",  "- 无炸弹: 擦弹累积能量发动超载激光!" }},
            {{ "  the Energy Bar & unleash Hyper Laser!",   "  超強力なエネルギーレーザーを発動!",      "  강력한 하이퍼 에너지 레이저 발동!",     "- 密技: 釋放期間仍可繼續擦彈回充能量!", "- 秘技: 释放期间仍可继续擦弹回充能量!" }},
            {{ "- Pro Tip: Refill Energy DURING an Energy", "- コツ: 発動中もカスりで再チャージ可能!", "- 팁: 발동 중에도 그레이즈로 재충전!",    "- 撿取炸彈道具會改加 50,000 分!",      "- 捡取炸弹道具会改加 50,000 分!" }},
        };
        draw_text_shadow(buf, w, h, ex + 14, by + 12, kEnHdr.get(lang), Theme::kCyan, 1);
        int ety = by + 30;
        draw_lines(buf, w, h, ex + 14, ety, 18, kEnLines, 3, lang, Theme::kTextHi, Theme::kAmberBright);

    } else if (page_idx == 2) {
        // PAGE 3: SCORING, CHAINING & STAGE 7 TLB
        const int top_h = 152;
        draw_tactical_card(buf, w, h, x, cy, rw, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kAmber);
        int ty = cy + 12;
        static constexpr L5 kP3Hdr = {{
            "COMBO CHAINING, BEE MEDALS & TRUE LAST BOSS (HIBACHI)",
            "コンボチェイン・蜂アイテム・真ボス「秘蜂(ヒバチ)」",
            "콤보 체인·황금벌 메달 및 진보스 히바치(HIBACHI)",
            "連段計分機制、黃金蜂勳章與真頭目(火蜂)",
            "连段计分机制、黄金蜂勋章与真头目(火蜂)"
        }};
        draw_text_shadow(buf, w, h, x + 16, ty, kP3Hdr.get(lang), Theme::kAmberBright, 1);
        ty += 20;

        static constexpr L5 kP3Lines[] = {
            {{ "- DECAYING HIT CHAIN: Unlike CAVE's DoDonPachi (instant zero drop), Bee Storm's",
               "- 減少式チェイン: 途切れても即0にならず急速に減少するため、次の敵を倒せば",
               "- 감소형 히트 체인: 끊겨도 즉시 0이 되지 않고 빠르게 줄어들어 이어가기 가능!",
               "- 遞減式連段: 斷鏈不會瞬間歸零，而是快速遞減，擊破下個敵人即可搶救連段!",
               "- 递减式连段: 断链不会瞬间归零，而是快速递减，击破下个敌人即可抢救连段!" }},
            {{ "  chain ticks down rapidly, giving a rescue window to keep your combo alive!",
               "  コンボを救出できます! エネルギーレーザーをボスに当てると一気にヒット上昇。",
               "  에너지 하이퍼 레이저를 보스/적군에 쏘면 체인이 폭발적으로 상승합니다.",
               "- 能量超載雷射連段: 對頭目或敵群發射超載雷射可暴增連段數，4億分必備!",
               "- 能量超载激光连段: 对头目或敌群发射超载激光可暴增连段数，4亿分必备!" }},
            {{ "- BEE MEDALS: Hidden in destructible ground targets; worth a flat 20,000 pts.",
               "- 蜂アイテム: 地上物をレーザーで炙ると出現 (1個20,000点+面クリアボーナス)。",
               "- 황금벌 메달: 지상 목표물을 레이저로 파괴하면 출현 (개당 20,000점).",
               "- 黃金蜂勳章: 隱藏於地面建築中，用雷射掃描出現，每枚 20,000 分。",
               "- 黄金蜂勋章: 隐藏于地面建筑中，用激光扫描出现，每枚 20,000 分。" }},
            {{ "- SECRET STAGE 7 (THE TRUTH - HIBACHI): Reach 400,000,000 points by Stage 6",
               "- 隠し7面「真実 (秘蜂)」: コンバットモードで6面クリアまでに4億点達成で突入!",
               "- 비밀 7면(진실 - 히바치): 6면 클리어까지 4억 점 달성 시 진보스전 해금!",
               "- 隱藏第7關(真相-火蜂): 第6關結束前達4億分即可進入真頭目戰!",
               "- 隐藏第7关(真相-火蜂): 第6关结束前达4亿分即可进入真头目战!" }},
            {{ "  clear to fight the true final boss - or enable TLB Unlock / Black Label!",
               "  (ゲーム設定の「7面解放」またはブラック/デスレーベルでも自動解放!)",
               "  (게임 설정의 7면 해금 또는 블랙/데스 라벨에서는 자동 해금됩니다!)",
               "  (或在「遊戲設定」開啟第7關解鎖，黑標/死標模式會自動解鎖!)",
               "  (或在「游戏设置」开启第7关解锁，黑标/死标模式会自动解锁!)" }},
        };
        draw_lines(buf, w, h, x + 16, ty, 20, kP3Lines, 5, lang, Theme::kTextHi, Theme::kCyan);

        const int by = cy + top_h + 12;
        const int bh = std::max(96, ch - top_h - 12);
        draw_tactical_card(buf, w, h, x, by, rw, bh, 0xFF101520u, Theme::kBorderAmber, Theme::kCrimson);
        static constexpr L5 kLadHdr = {{
            "7-STAGE CAMPAIGN LADDER (1 LOOP ONLY - 400M UNLOCKS STAGE 7 TLB)",
            "全7ステージ構成 (1周エンド / 4億点で真7面へ)",
            "7스테이지 구성 (1주 완결 / 4억 점 달성 시 7면 해금)",
            "7大關卡流程 (單周目 / 達4億分解鎖第7關真頭目)",
            "7大关卡流程 (单周目 / 达4亿分解锁第7关真头目)"
        }};
        draw_text_shadow(buf, w, h, x + 14, by + 12, kLadHdr.get(lang), Theme::kAmberBright, 1);

        const char* stages[7] = {
            "ST1: Waking of Insects", "ST2: Attack", "ST3: Soar", "ST4: Invasion",
            "ST5: Imprisonment", "ST6: The End", "ST7: The Truth [TLB @ 400M]"
        };
        for (int i = 0; i < 7; ++i) {
            const int col_idx = (i < 4) ? 0 : 1;
            const int row_idx = (i < 4) ? i : (i - 4);
            const int sx = x + 18 + col_idx * (rw / 2 - 12);
            const int sy = by + 32 + row_idx * 17;
            draw_text_shadow(buf, w, h, sx, sy, stages[i], (i == 6) ? Theme::kCrimson : Theme::kTextMid, 1);
        }
        draw_text_shadow(buf, w, h, x + rw / 2 + 6, by + 84, "TLB UNLOCK TARGET: 400,000,000 PTS", Theme::kAmber, 1);
        draw_slider_bar(buf, w, h, x + rw / 2 + 6, by + 98, rw / 2 - 24, 12, 0.78f, Theme::kAmber);

    } else if (page_idx == 3) {
        // PAGE 4: ROM VERSIONS (100/101/102) & 6 REGIONS + AUTO-CALIBRATION
        const int top_h = 158;
        draw_tactical_card(buf, w, h, x, cy, rw, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kAmberBright);
        static constexpr L5 kP4Hdr = {{
            "THREE ARCADE PROGRAM REVISIONS (ALL 18 SETS AUTO-CALIBRATED IN V1.3!)",
            "3つのアーケード版ROM (V1.3より全18種でガジェット自動較正に対応!)",
            "3가지 아케이드 ROM 버전 (V1.3 전 18종 가젯 자동 보정 완벽 지원!)",
            "三大街機程式版本 (V1.3 全面支援18種版本自動RAM校準與側邊欄!)",
            "三大街机程序版本 (V1.3 全面支持18种版本自动RAM校准与侧边栏!)"
        }};
        draw_text_shadow(buf, w, h, x + 14, cy + 12, kP4Hdr.get(lang), Theme::kAmberBright, 1);

        struct VerRow { const char* tag; const char* rom; L5 d1; L5 d2; uint32_t col; };
        static constexpr VerRow kVers[3] = {
            { "VER. 102 (RECOMMENDED)", "v102.u8 (09/10/01)",
              {{ "Adds 4th Button (D/Start): CYCLE OPTION FORMATIONS (A->B->C) mid-flight!",
                 "第4ボタン(D/Start)で飛行中にオプション陣形(A->B->C)を切替可能!",
                 "4번 버튼(D/Start)으로 비행 중 옵션 대형(A->B->C) 전환 추가!",
                 "新增第4按鍵(D/Start): 飛行中隨時切換僚機陣型(A->B->C)!",
                 "新增第4按键(D/Start): 飞行中随时切换僚机阵型(A->B->C)!" }},
              {{ "Includes final sprite palette refinements & enemy spawn balance tweaks.",
                 "スプライト配色や敵配置も最終調整された決定版バージョン。",
                 "스프라이트 색상 및 적 배치 밸런스가 최종 조정된 완성판.",
                 "包含最終精靈配色與敵軍配置平衡調整，推薦首選。",
                 "包含最终精灵配色与敌军配置平衡调整，推荐首选。" }}, Theme::kEmerald },
            { "VER. 101", "v101_16m.u8 (07/10/01)",
              {{ "Intermediate summer 2001 arcade revision (classic 3-button layout).",
                 "2001年夏の中期バージョン (クラシック3ボタン操作)。",
                 "2001년 여름 중기 버전 (클래식 3버튼 조작).",
                 "2001年夏季中期街機版本 (經典3按鍵配置)。",
                 "2001年夏季中期街机版本 (经典3按键配置)。" }},
              {{ "V1.3 auto-calibrates shifted RAM offsets for live gadgets & modes!",
                 "V1.3のRAM自動較正によりガジェット・全モードが完全動作します!",
                 "V1.3 자동 RAM 보정으로 모든 가젯과 모드가 완벽하게 동작합니다!",
                 "V1.3 自動偵測偏移記憶體位址，側邊欄與新模式全面正常運作!",
                 "V1.3 自动侦测偏移内存地址，侧边栏与新模式全面正常运行!" }}, Theme::kCyan },
            { "VER. 100 (ORIGINAL)", "v100_u8.u8 (05/21/01)",
              {{ "Initial May 2001 arcade launch (original enemy spawns & palettes).",
                 "2001年5月の初期出荷版 (オリジナル敵配置・初期配色)。",
                 "2001년 5월 초기 출시판 (원래 적 배치 및 초기 색상).",
                 "2001年5月首發街機版本 (原始敵人配置與配色)。",
                 "2001年5月首发街机版本 (原始敌人配置与配色)。" }},
              {{ "Fully supported with native C++20 lifting & runtime RAM auto-calibration.",
                 "ネイティブC++20再コンパイルと自動較正に完全対応。",
                 "네이티브 C++20 재컴파일 및 런타임 자동 보정 완벽 지원.",
                 "完整支援原生 C++20 靜態重編譯與即時自動校準。",
                 "完整支持原生 C++20 静态重编译与实时自动校准。" }}, Theme::kAmber },
        };
        int vy = cy + 32;
        for (const auto& v : kVers) {
            draw_badge(buf, w, h, x + 14, vy, v.tag, 0xFF0E1420u, v.col, 1);
            draw_text_shadow(buf, w, h, x + 184, vy + 3, v.rom, Theme::kTextDim, 1);
            draw_text_shadow(buf, w, h, x + 18, vy + 18, v.d1.get(lang), Theme::kTextHi, 1);
            draw_text_shadow(buf, w, h, x + 18, vy + 30, v.d2.get(lang), Theme::kTextMid, 1);
            vy += 42;
        }

        const int by = cy + top_h + 10;
        const int bh = std::max(88, ch - top_h - 10);
        draw_tactical_card(buf, w, h, x, by, rw, bh, 0xFF101520u, Theme::kCyan, Theme::kCyan);
        static constexpr L5 kRegHdr = {{
            "6 OFFICIAL REGIONS (IGS027A ARM7 PROTECTION MCU)",
            "6つの公式地域版 (IGS027A ARM7プロテクトMCU制御)",
            "6개 공식 지역 버전 (IGS027A ARM7 보호 칩 제어)",
            "6大官方地區版本 (由 IGS027A ARM7 加密晶片控制)",
            "6大官方地区版本 (由 IGS027A ARM7 加密芯片控制)"
        }};
        static constexpr L5 kRegDesc = {{
            "Each region ROM embeds a 16 KB ARM7 firmware setting title, stage & boss text (3x6 = 18 sets):",
            "各地域ROM内蔵の16KB ARM7ファームウェアが言語・タイトル・ボス名を決定 (3版x6地域=18種):",
            "각 지역 ROM의 16KB ARM7 펌웨어가 언어·타이틀·보스명을 결정합니다 (3버전x6지역=18종):",
            "各地區卡匣內建專屬 16KB ARM7 韌體，決定語言、標題與頭目名稱 (3版本x6地區=18種):",
            "各地区卡带内置专属 16KB ARM7 固件，决定语言、标题与头目名称 (3版本x6地区=18种):"
        }};
        draw_text_shadow(buf, w, h, x + 14, by + 12, kRegHdr.get(lang), Theme::kCyan, 1);
        draw_text_shadow(buf, w, h, x + 14, by + 32, kRegDesc.get(lang), Theme::kTextHi, 1);

        const char* regs[6] = { "WORLD (EN)", "JAPAN (JP)", "HONG KONG (ZH)", "KOREA (KO)", "TAIWAN (ZH)", "CHINA (ZH)" };
        const int pill_w = (rw - 28) / 6;
        for (int i = 0; i < 6; ++i) {
            draw_badge(buf, w, h, x + 14 + i * pill_w, by + 58, regs[i], 0xFF182236u, Theme::kAmberBright, 1);
        }

    } else if (page_idx == 4) {
        // PAGE 5: IGS PGM HARDWARE & STATIC RECOMPILATION
        const int diag_h = 158;
        draw_pgm_architecture_diagram(buf, w, h, x, cy, rw, diag_h);

        const int by = cy + diag_h + 12;
        const int bh = std::max(90, ch - diag_h - 12);
        draw_tactical_card(buf, w, h, x, by, rw, bh, Theme::kBgCard, Theme::kBorderDim, Theme::kEmerald);
        int ty = by + 12;
        static constexpr L5 kHwHdr = {{
            "HOW DDP2-RECOMP WORKS (CLEAN-ROOM + STATIC RECOMPILATION)",
            "DDP2-RECOMP の仕組み (クリーンルーム + 静的C++20再コンパイル)",
            "DDP2-RECOMP 작동 원리 (클린룸 + 정적 C++20 재컴파일)",
            "DDP2-RECOMP 運作原理 (純淨架構 + 靜態 C++20 重編譯)",
            "DDP2-RECOMP 运行原理 (纯净架构 + 静态 C++20 重编译)"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kHwHdr.get(lang), Theme::kEmerald, 1);
        ty += 18;
        static constexpr L5 kHwLines[] = {
            {{ "- MC68000 -> C++20: ddp2_recomp lifts 67,500+ game instructions into native C++20",
               "- MC68000 -> C++20: 67,500以上の68000命令をネイティブC++20へ静的変換!",
               "- MC68000 -> C++20: 67,500개 이상의 68000 명령어를 네이티브 C++20으로 변환!",
               "- MC68000 -> C++20: 將超過 67,500 條 68000 機械碼靜態轉譯為原生 C++20!",
               "- MC68000 -> C++20: 将超过 67,500 条 68000 机器码静态转译为原生 C++20!" }},
            {{ "  with 100.000% frame-exact parity verified against the Musashi reference core.",
               "  Musashi参照コアと100.000%のフレーム完全一致を検証済みです。",
               "  Musashi 레퍼런스 코어와 100.000% 프레임 정확도 일치를 검증했습니다.",
               "  並與 Musashi 參考核心完成 100.000% 逐幀一致性驗證。",
               "  并与 Musashi 参考核心完成 100.000% 逐帧一致性验证。" }},
            {{ "- LEGAL NOTICE: Zero ROMs or BIOSes are included. Supply your own legal MAME",
               "- 法的注意: ROMやBIOSは一切含まれません。ご自身の合法的なMAMEダンプ",
               "- 법적 고지: ROM/BIOS는 포함되어 있지 않습니다. 본인이 소유한 합법적 ROM",
               "- 版權聲明: 本程式不含任何 ROM 或 BIOS，請自行提供合法備份的 pgm.zip 與 ddp2.zip。",
               "- 版权声明: 本程序不含任何 ROM 或 BIOS，请自行提供合法备份的 pgm.zip 与 ddp2.zip。" }},
            {{ "  dumps (pgm.zip + ddp2.zip) to play and compile your personal native binary.",
               "  (pgm.zip + ddp2.zip)をご用意の上、ネイティブ実行ファイルを作成してください。",
               "  (pgm.zip + ddp2.zip)을 사용하여 플레이 및 개인용 네이티브 빌드를 생성하세요.",
               "  所有原生編譯結果僅供個人合法使用。",
               "  所有原生编译结果仅供个人合法使用。" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 17, kHwLines, 4, lang, Theme::kTextMid, Theme::kTextHi);

    } else if (page_idx == 5) {
        // PAGE 6: PRACTICE / TRAINING MODE, REPLAYS & HOTKEYS
        const int half_w = (rw - 12) / 2;

        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kBorderAmber, Theme::kAmberBright);
        int ty = cy + 12;
        static constexpr L5 kPrHdr = {{
            "HOW PRACTICE & TRAINING MODE WORKS",
            "練習・トレーニングモードの使い方",
            "연습 및 트레이닝 모드 사용법",
            "練習與訓練模式使用教學",
            "练习与训练模式使用教程"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kPrHdr.get(lang), Theme::kAmberBright, 1);
        ty += 20;

        static constexpr L5 kPrLines[] = {
            {{ "* STEP 1 - BOOKMARK A STAGE OR BOSS:",
               "* ステップ1 - 面やボス地点を保存:",
               "* 1단계 - 스테이지/보스 북마크 저장:",
               "* 步驟1 - 標記關卡或頭目地點:",
               "* 步骤1 - 标记关卡或头目地点:" }},
            {{ "  Play to any tough spot -> [ESC] -> PRACTICE,",
               "  練習したい場面で[ESC]->練習タブを開き、",
               "  원하는 구간에서 [ESC]->연습 탭 선택 후",
               "  遊玩至想練習處按 [ESC]->練習分頁，",
               "  游玩至想练习处按 [ESC]->练习分页，" }},
            {{ "  pick a slot and press [S / Pad X] (SAVED).",
               "  行を選び[S / X]で保存 (EMPTY->保存済)。",
               "  원하는 슬롯에서 [S / X]로 저장하세요.",
               "  選擇欄位按 [S / X] 儲存 (空白->已儲存)。",
               "  选择槽位按 [S / X] 保存 (空白->已保存)。" }},
            {{ "* STEP 2 - WARP & PIN FOR INSTANT DRILLS:",
               "* ステップ2 - ワープ & ピン固定:",
               "* 2단계 - 워프 및 고정(PINNED):",
               "* 步驟2 - 傳送並釘選以反覆特訓:",
               "* 步骤2 - 传送并固定以反复特训:" }},
            {{ "  Press [ENTER / A] on any SAVED row to warp",
               "  保存済の行で[ENTER/A]を押すと即座にワープ",
               "  저장된 슬롯에서 [ENTER/A]를 누르면 즉시 이동",
               "  於「已儲存」按 [ENTER/A] 立刻傳送並釘選!",
               "  在「已保存」按 [ENTER/A] 立刻传送并固定!" }},
            {{ "  directly there and mark it PINNED!",
               "  して「固定済(PINNED)」に設定されます!",
               "  되며 '고정됨(PINNED)'으로 지정됩니다!",
               "  之後隨時可用單鍵一秒重試!",
               "  之后随时可用单键一秒重试!" }},
            {{ "* STEP 3 - 1-BUTTON INSTANT RETRY:",
               "* ステップ3 - ワンボタン即リトライ:",
               "* 3단계 - 원버튼 즉시 재시작:",
               "* 步驟3 - 單鍵瞬間重試:",
               "* 步骤3 - 单键瞬间重试:" }},
            {{ "  Press [R / Pad LB] ANYTIME in-game to reset",
               "  プレイ中いつでも[R / LB]で固定地点から",
               "  게임 중 언제든 [R / LB]로 고정 지점부터",
               "  遊戲中隨時按 [R / LB] 瞬間回到釘選點!",
               "  游戏中随时按 [R / LB] 瞬间回到固定点!" }},
            {{ "  to your PINNED spot in 1 frame! Plus LV5",
               "  1フレームで即再開! 右側で無敵・残機5・",
               "  1프레임 만에 재시작! 무적·50%/25% 슬로우",
               "  右側另提供滿火力、5命、無敵與慢速訓練!",
               "  右侧另提供满火力、5命、无敌与慢速训练!" }},
            {{ "  Power, 5 Lives, Invincible & 50%/25% Slow.",
               "  パワーMAX・50%/25%スロー練習も可能!",
               "  파워MAX·잔기5 등 훈련 도구도 완비!",
               "  助您輕鬆攻克火蜂與各關卡難點!",
               "  助您轻松攻克火蜂与各关卡难点!" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 18, kPrLines, 10, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        const int rx = x + half_w + 12;
        const int top_h = 116;
        draw_tactical_card(buf, w, h, rx, cy, half_w, top_h, Theme::kBgCard, Theme::kBorderDim, Theme::kCyan);
        int ry = cy + 12;
        static constexpr L5 kRepHdr = {{
            "DETERMINISTIC REPLAYS (.ddp2rep)",
            "完全再現リプレイ (.ddp2rep)",
            "정확한 리플레이 녹화 (.ddp2rep)",
            "精確輸入重播系統 (.ddp2rep)",
            "精确输入回放系统 (.ddp2rep)"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kRepHdr.get(lang), Theme::kCyan, 1);
        ry += 20;
        static constexpr L5 kRepLines[] = {
            {{ "- Capture frame-exact runs with CRC32 check.", "- CRC32検証付きでプレイを完全録画。",   "- CRC32 검증 포함 프레임 단위 완벽 녹화.", "- 支援 CRC32 校驗的逐幀精確重播錄製。", "- 支持 CRC32 校验的逐帧精确回放录制。" }},
            {{ "- Watch any saved .ddp2rep back identically.", "- 保存したリプレイを完全再現再生可能!", "- 저장된 .ddp2rep을 동일하게 재생 가능!", "- 可隨時挑選已存檔的重播完整回看!",   "- 可随时挑选已保存的回放完整回看!" }},
            {{ "- Load a savestate anytime to take control!", "- 再生中もステート読込で操作復帰可能!", "- 재생 중 세이브 로드로 즉시 조작 전환!", "- 播放中讀取即時存檔即可無縫接管操作!", "- 播放中读取即时存档即可无缝接管操作!" }},
        };
        draw_lines(buf, w, h, rx + 14, ry, 20, kRepLines, 3, lang, Theme::kTextMid, Theme::kTextHi);

        const int by = cy + top_h + 12;
        const int bh = std::max(100, ch - top_h - 12);
        draw_tactical_card(buf, w, h, rx, by, half_w, bh, 0xFF101520u, Theme::kEmerald, Theme::kEmerald);
        int ly = by + 12;
        static constexpr L5 kKeyHdr = {{ "QUICK HOTKEYS", "便利ショートカットキー", "주요 단축키", "常用快捷鍵", "常用快捷键" }};
        draw_text_shadow(buf, w, h, rx + 14, ly, kKeyHdr.get(lang), Theme::kEmerald, 1);
        ly += 18;
        const char* tip_lines[] = {
            "- [ESC / P / Guide] : Pause Menu",
            "- [F1 / L3] & [F9 / R3] : Quick-Save / Load",
            "- [R / LB] : Retry Pinned Practice",
            "- [U] : Cycle HD Filter   [H] : Hitboxes",
            "- [Alt+Enter] : Fullscreen   [F4] : TATE",
            "- [F2] : Operator Menu   [M] : M2 Sidebars",
        };
        for (const char* l : tip_lines) {
            draw_text_shadow(buf, w, h, rx + 14, ly, l, Theme::kTextMid, 1);
            ly += 16;
        }

    } else if (page_idx == 6) {
        // PAGE 7: SECRETS, HIDDEN 1UP, BEES & OFFICIAL SOUNDTRACK
        const int half_w = (rw - 12) / 2;
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kBorderAmber, Theme::kAmberBright);
        int ty = cy + 12;
        static constexpr L5 kSecHdr = {{
            "HIDDEN SECRETS & UNLOCKABLES",
            "隠し要素・シークレット情報",
            "숨겨진 요소 및 비밀 공략",
            "隱藏要素與秘密解鎖",
            "隐藏要素与秘密解锁"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kSecHdr.get(lang), Theme::kAmberBright, 1);
        ty += 20;

        static constexpr L5 kSecLines[] = {
            {{ "* STAGE 4 HIDDEN 1UP (ONLY ARCADE EXTEND):",
               "* 4面 隠し1UP (アーケード唯一のエクステンド):",
               "* 4면 숨겨진 1UP (원작 유일의 잔기 추가):",
               "* 第4關隱藏1UP (街機原版唯一加台):",
               "* 第4关隐藏1UP (街机原版唯一加台):" }},
            {{ "  Destroy EVERY fence post in the first row,",
               "  最初の柵の支柱をすべて破壊し、壁裏の",
               "  첫 울타리 기둥을 모두 부순 뒤 벽 뒤의",
               "  摧毀第一排柵欄的所有柱子，再擊破牆後",
               "  摧毁第一排栅栏的所有柱子，再击破墙后" }},
            {{ "  then destroy the hidden spider for 1UP!",
               "  隠し蜘蛛を倒すと唯一の1UPが出現!",
               "  숨겨진 거미를 잡으면 1UP 아이템 등장!",
               "  隱藏蜘蛛，即可掉落遊戲唯一隱藏1UP!",
               "  隐藏蜘蛛，即可掉落游戏唯一隐藏1UP!" }},
            {{ "* HIDDEN GOLDEN BEE MEDALS:",
               "* 隠し黄金蜂アイテム:",
               "* 숨겨진 황금벌 메달:",
               "* 隱藏黃金蜂勳章:",
               "* 隐藏黄金蜂勋章:" }},
            {{ "  Sweep your Laser over ground spots to",
               "  レーザーで地上を炙ると黄金蜂が出現し",
               "  레이저로 지상을 훑으면 황금벌이 출현해",
               "  用集中雷射掃描地面特定位置可現形黃金蜂",
               "  用集中激光扫描地面特定位置可现形黄金蜂" }},
            {{ "  reveal Golden Bees for huge stage bonuses.",
               "  ステージクリアボーナスが大幅アップ!",
               "  스테이지 클리어 보너스가 크게 오릅니다.",
               "  大幅提升過關分數倍率!",
               "  大幅提升过关分数倍率!" }},
            {{ "* JAPAN vs WORLD TURRET DIFFERENCE:",
               "* 日本版 vs 海外版の砲台違い (4・5面):",
               "* 일본판 vs 해외판 포탑 차이 (4·5면):",
               "* 日版與世界版砲台差異 (第4、5關):",
               "* 日版与世界版炮台差异 (第4、5关):" }},
            {{ "  Japan spawns Orange Turrets (great graze);",
               "  日本版はオレンジ砲台(カスり稼ぎ向き)、",
               "  일본판은 주황 포탑(그레이즈 유리), 해외",
               "  日版為橘色六角砲台(適合擦彈)，世界/韓",
               "  日版为橘色六角炮台(适合擦弹)，世界/韩" }},
            {{ "  World/Korea turns them into Green Turrets!",
               "  海外・韓国版では緑色の砲台になります!",
               "  및 한국판은 녹색 포탑으로 변경됩니다!",
               "  國版則改為綠色砲台!",
               "  国版则改为绿色炮台!" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 19, kSecLines, 9, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kCyan, Theme::kCyan);
        int ry = cy + 12;
        draw_text_shadow(buf, w, h, rx + 14, ry, "OFFICIAL SOUNDTRACK (SCDC-00126)", Theme::kCyan, 1);
        ry += 18;
        draw_text_shadow(buf, w, h, rx + 14, ry, "Composers: Eddie You & Andrew Persons Lin (IGS)", Theme::kAmber, 1);
        ry += 18;
        const char* ost_lines[] = {
            "01 Opening Demo               11 Imprisonment (St5)",
            "02 Mode Select                12 PANIC (Armed Bee)",
            "03 Airship Select             13 End (Stage 6)",
            "04 Awakening ~ NIGHTMARE(St1) 14 DEEP BLUE (Matrix)",
            "05 Move Out (Stage 2)         15 Conspiracy (Fake)",
            "06 DEEP FEAR (Patrol Bee)     16 Truth (Stage 7)",
            "07 Flight (Stage 3)           17 UNKNOWN (Hibachi)",
            "08 DRAGNET (Hex Comb)         18 Truth (True End)",
            "09 Invasion (Stage 4)         19 Staff Roll",
            "10 SNARE (Crazy Bee)          20 Name Entry",
        };
        for (const char* l : ost_lines) {
            draw_text_shadow(buf, w, h, rx + 14, ry, l, Theme::kTextMid, 1);
            ry += 16;
        }
        ry += 8;
        static constexpr L5 kOstFoot = {{
            "Live 'Now Playing' on Right M2 Sidebar + Sound Test!",
            "右サイドバーに再生中BGM表示 + サウンドテスト搭載!",
            "우측 사이드바 재생곡 표시 + 사운드 테스트 내장!",
            "右側資訊欄即時顯示曲目，暫停選單內建音樂測試!",
            "右侧信息栏实时显示曲目，暂停菜单内置音乐测试!"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kOstFoot.get(lang), Theme::kEmerald, 1);

    } else if (page_idx == 7) {
        // PAGE 8: DIFFICULTY MODES — ARCADE OPERATOR vs RECOMP OVERDRIVE
        const int half_w = (rw - 12) / 2;

        draw_tactical_card(buf, w, h, x, cy, half_w, ch, Theme::kBgCard, Theme::kCyan, Theme::kCyan);
        int ty = cy + 12;
        static constexpr L5 kOpHdr = {{
            "ARCADE OPERATOR MODE (2001 IGS ROM)",
            "アーケード原作モード (IGS ROM設定)",
            "아케이드 오퍼레이터 모드 (IGS ROM)",
            "街機原版難度 (2001 IGS ROM)",
            "街机原版难度 (2001 IGS ROM)"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kOpHdr.get(lang), Theme::kCyan, 1);
        ty += 20;

        static constexpr L5 kOpLines[] = {
            {{ "Writes directly to the real IGS PGM Operator",
               "実機のオペレーター設定(SRAM)へ直接反映!",
               "실제 IGS PGM 기판 설정(SRAM)에 직접 반영!",
               "直接寫入真實 IGS PGM 街機設定位址!",
               "直接写入真实 IGS PGM 街机设置地址!" }},
            {{ "SRAM byte - 59.19 FPS locked, pure music!",
               "常に59.19FPS固定で音楽も完全オリジナル。",
               "항상 59.19FPS 고정, 완벽한 아케이드 사운드!",
               "鎖定 59.19 FPS，原汁原味街機音效!",
               "锁定 59.19 FPS，原汁原味街机音效!" }},
            {{ "* EASY (ROM 0): Slower bullets, gentle rank.",
               "* EASY (0): 弾速低下・攻撃頻度緩和。",
               "* EASY (0): 느린 탄속, 완화된 난이도 랭크.",
               "* 簡單 (0): 彈速較慢、彈幕密度較低。",
               "* 简单 (0): 弹速较慢、弹幕密度较低。" }},
            {{ "* NORMAL (ROM 1): Factory arcade default.",
               "* NORMAL (1): 工場出荷時の標準難易度。",
               "* NORMAL (1): 공장 출하 기본 아케이드 난이도.",
               "* 普通 (1): 100% 街機出廠標準難度。",
               "* 普通 (1): 100% 街机出厂标准难度。" }},
            {{ "* HARD (ROM 2): Faster shots, higher rank.",
               "* HARD (2): 弾速上昇・高密度パターン。",
               "* HARD (2): 빠른 탄속과 촘촘한 탄막 패턴.",
               "* 困難 (2): 彈速加快、敵火密度與難度提升。",
               "* 困难 (2): 弹速加快、敌火密度与难度提升。" }},
            {{ "* VERY HARD (ROM 3): Max IGS speed & rank!",
               "* VERY HARD (3): 原作最高の弾速と猛攻!",
               "* VERY HARD (3): 원작 최고 탄속과 극한 랭크!",
               "* 極難 (3): 街機原版最高彈速與最高難度!",
               "* 极难 (3): 街机原版最高弹速与最高难度!" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 24, kOpLines, 6, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kBorderAmber, Theme::kAmberBright);
        int ry = cy + 12;
        static constexpr L5 kRcHdr = {{
            "RECOMP OVERDRIVE & COMBINED MODES",
            "リコンプ拡張モード & 複合モード",
            "리컴프 오버드라이브 및 복합 모드",
            "重編譯增強 (RECOMP) 與雙重疊加模式",
            "重编译增强 (RECOMP) 与双重叠加模式"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kRcHdr.get(lang), Theme::kAmberBright, 1);
        ry += 20;

        static constexpr L5 kRcLines[] = {
            {{ "RECOMP adds custom balance on Normal ROM:",
               "RECOMPは標準ROM上で独自バランスを適用:",
               "RECOMP는 표준 ROM에 커스텀 밸런스를 추가:",
               "RECOMP 在標準彈幕下加入專屬強化平衡:",
               "RECOMP 在标准弹幕下加入专属强化平衡:" }},
            {{ "* EASY: Enemy HP -25%, LV2 Start, +25% Energy.",
               "* EASY: 敵HP-25%、LV2開始、エネルギー+25%。",
               "* EASY: 적 HP -25%, LV2 시작, 에너지 +25%.",
               "* 簡單: 敵血-25%、LV2開局、能量充能+25%。",
               "* 简单: 敌血-25%、LV2开局、能量充能+25%。" }},
            {{ "* NORMAL: 100% pure arcade (no changes).",
               "* NORMAL: 100%純粋アーケード (変更なし)。",
               "* NORMAL: 100% 순수 아케이드 (변경 없음).",
               "* 普通: 100% 純淨街機(無任何數值改動)。",
               "* 普通: 100% 纯净街机(无任何数值改动)。" }},
            {{ "* HARD: Enemy HP +25%, Energy fills -15%.",
               "* HARD: 敵HP+25%、エネルギー効率-15%。",
               "* HARD: 적 HP +25%, 에너지 충전 -15%.",
               "* 困難: 敵血+25%、能量充能速度 -15%。",
               "* 困难: 敌血+25%、能量充能速度 -15%。" }},
            {{ "* VERY HARD: HP +50%, Energy -30%, 2 Bombs.",
               "* VERY HARD: HP+50%、エネルギー-30%、ボム2。",
               "* VERY HARD: HP +50%, 에너지 -30%, 폭탄 2개.",
               "* 極難: 敵血+50%、能量-30%、開局2顆炸彈。",
               "* 极难: 敌血+50%、能量-30%、开局2颗炸弹。" }},
            {{ "* COMBINED: Stacks Operator + Recomp rules!",
               "* COMBINED: 原作難易度+リコンプを同時適用!",
               "* COMBINED: 원작 난이도 + 리컴프 동시 적용!",
               "* 疊加模式: 同時套用原版難度與增強規則!",
               "* 叠加模式: 同时套用原版难度与增强规则!" }},
        };
        draw_lines(buf, w, h, rx + 14, ry, 24, kRcLines, 6, lang, Theme::kTextMid, Theme::kEmerald, "*");

    } else if (page_idx == 8) {
        // PAGE 9 (NEW IN V1.3): ARRANGE MODE & CUSTOM SOUNDTRACK GUIDE
        const int half_w = (rw - 12) / 2;

        // Left Card: Arrange Mode Rules & Gameplay Loop
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, 0xFF141824u, Theme::kEmerald, Theme::kEmerald);
        int ty = cy + 12;
        static constexpr L5 kArrHdr = {{
            "ARRANGE MODE (CAVE / M2-STYLE REMIX)",
            "アレンジモード (CAVE/M2風パワーアップ版)",
            "어레인지 모드 (CAVE/M2 스타일 리믹스)",
            "編曲模式 ARRANGE (CAVE/M2 風格爽快版)",
            "编曲模式 ARRANGE (CAVE/M2 风格爽快版)"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kArrHdr.get(lang), Theme::kEmerald, 1);
        ty += 22;

        static constexpr L5 kArrLines[] = {
            {{ "* PERMANENT LV5 MAX + FULL BOMBS / ENERGY:",
               "* 常時LV5MAX火力 + 復活時ボム&エネルギー全快:",
               "* 상시 LV5 MAX 화력 + 부활 시 폭탄/에너지 최대:",
               "* 常駐LV5滿火力 + 開局與復活滿能量/滿炸彈:",
               "* 常驻LV5满火力 + 开局与复活满能量/满炸弹:" }},
            {{ "  Start & stay LV5 MAX; Energy starts 100% &",
               "  常にLV5MAX維持! 開幕/復活時にエネルギー100%",
               "  항상 LV5 MAX 유지! 시작/부활 시 에너지 100%",
               "  全程鎖定LV5滿火力! 開局與復活能量100%全滿,",
               "  全程锁定LV5满火力! 开局与复活能量100%全满," }},
            {{ "  refills on death; Bomb Style restores 5/5 Bombs!",
               "  &ボム全5発を毎回完全回復! オートボムなし!",
               "  및 폭탄 5/5 매 부활 완전 복구! 오토봄 없음!",
               "  炸彈模式開局與每次復活回滿5/5顆! 無自動保命!",
               "  炸弹模式开局与每次复活回满5/5颗! 无自动保命!" }},
            {{ "* MINIMAL HONEYCOMB CANCELS + BIGGER WAVES:",
               "* 最小限ハチミツ消去 + 原作飛行編隊を大幅増強:",
               "* 최소한 벌꿀 소거 + 원작 비행 편대 증원:",
               "* 極簡黃金蜂巢消彈 + 原作飛行編隊等比增援:",
               "* 极简黄金蜂巢消弹 + 原作飞行编队等比增援:" }},
            {{ "  Cancelled bullets turn into Golden Honeycombs",
               "  消えた弾は回収可能な黄金ハチミツに変換!",
               "  소거된 탄은 황금 벌꿀로 즉시 변환됩니다!",
               "  被消除的子彈都會化為可回收黃金蜂巢!",
               "  被消除的子弹都会化为可回收黄金蜂巢!" }},
            {{ "  (minimal 30->10%); +35~50% native flying ships",
               "  最小消去(30->10%)で緊張感維持&飛行敵+35~50%!",
               "  최소 소거율(30->10%) 유지 & 원작 비행적 +35~50%!",
               "  極簡消彈(30->10%)保留難度，原作飛行編隊+35~50%!",
               "  极简消弹(30->10%)保留难度，原作飞行编队+35~50%!" }},
            {{ "  & +20~100% air/ground fire; 100% = HYPER BREAK!",
               "  原作軌道のまま増援&全敵弾+20~100%! 100%でBREAK!",
               "  원작 패턴 그대로 증원 + 전 적탄 +20~100% 증가!",
               "  沿原作航道增援並全敵彈+20~100%，滿槽發動BREAK!",
               "  沿原作航道增援并全敌弹+20~100%，满槽发动BREAK!" }},
            {{ "* TOP-SCREEN GRAZE ENERGY + POINT-BLANK (+25%):",
               "* 画面上部グレイズ急速充電 + 近接(+25%火力):",
               "* 화면 상단 그레이즈 급속 충전 + 근접 (+25%):",
               "* 頂部擦彈高風險充能 + 近距貼臉 (+25%火力):",
               "* 顶部擦弹高风险充能 + 近距贴脸 (+25%火力):" }},
            {{ "  Fly higher & graze bullets for up to 3x Energy",
               "  画面上部に近づいて弾を掠るほど最大3倍高速充電!",
               "  화면 상단에서 적탄에 근접할수록 최대 3배 에너지!",
               "  越靠近畫面頂部擦彈，能量恢復越快(最高3倍)!",
               "  越靠近画面顶部擦弹，能量恢复越快(最高3倍)!" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 19, kArrLines, 9, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        // Right Card: Custom Arrange Soundtrack Pipeline + Visual Track Guide
        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kAmberBright, Theme::kAmber);
        int ry = cy + 12;
        static constexpr L5 kOstArrHdr = {{
            "CUSTOM ARRANGE SOUNDTRACK (OPTIONAL WAV)",
            "カスタムアレンジBGM導入ガイド (任意WAV)",
            "커스텀 어레인지 OST 가이드 (선택 WAV)",
            "自訂編曲原聲帶教學 (選配 WAV 音檔)",
            "自定义编曲原声带教程 (选配 WAV 音频)"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kOstArrHdr.get(lang), Theme::kAmberBright, 1);
        ry += 20;

        static constexpr L5 kOstArrLines[] = {
            {{ "Plays authentic arcade OST by default!",
               "標準では原作アーケードBGMをそのまま再生!",
               "기본적으로는 원작 아케이드 OST가 재생됩니다!",
               "預設播放原汁原味街機原聲，免設定即可遊玩!",
               "默认播放原汁原味街机原声，免设置即可游玩!" }},
            {{ "* DROP-IN CUSTOM WAV FOLDER:",
               "* カスタムWAVの配置フォルダ:",
               "* 커스텀 WAV 배치 폴더:",
               "* 自訂音樂放置路徑:",
               "* 自定义音乐放置路径:" }},
            {{ "  <rom_dir>/music/arrange/track_01.wav .. 20",
               "  <ROMフォルダ>/music/arrange/track_01..20.wav",
               "  <ROM폴더>/music/arrange/track_01..20.wav",
               "  <ROM資料夾>/music/arrange/track_01..20.wav",
               "  <ROM文件夹>/music/arrange/track_01..20.wav" }},
            {{ "  Auto-resamples any WAV to 44.1kHz stereo,",
               "  任意のWAVを44.1kHzへ自動変換しループ再生!",
               "  모든 WAV를 44.1kHz로 자동 변환·루프 재생!",
               "  自動轉頻至 44.1kHz 無縫循環，並保留原版",
               "  自动转频至 44.1kHz 无缝循环，并保留原版" }},
            {{ "  loops seamlessly, & keeps real arcade SFX!",
               "  原作の効果音・ボイスはそのまま鳴ります!",
               "  원작 효과음·음성은 그대로 유지됩니다!",
               "  街機爆炸、雷射與語音音效，絕不互搶!",
               "  街机爆炸、激光与语音音效，绝不互抢!" }},
            {{ "* KEY STAGE/BOSS TRACK NUMBERS:",
               "* 主なステージ・ボス対応トラック番号:",
               "* 주요 스테이지/보스 트랙 번호:",
               "* 重點關卡與頭目音軌編號對照:",
               "* 重点关卡与头目音轨编号对照:" }},
        };
        draw_lines(buf, w, h, rx + 14, ry, 18, kOstArrLines, 6, lang, Theme::kTextMid, Theme::kCyan, "*");

        // Compact visual pill grid for key arrange tracks
        const char* trk_pills[6] = {
            "04: St1 Awakening", "05: St2 Move Out",  "06: Boss DEEP FEAR",
            "07: St3 Flight",    "09: St4 Invasion",  "17: Hibachi UNKNOWN"
        };
        for (int i = 0; i < 6; ++i) {
            const int px = rx + 14 + (i % 2) * ((half_w - 28) / 2);
            const int py = ry + 4 + (i / 2) * 22;
            draw_badge(buf, w, h, px, py, trk_pills[i], 0xFF1A2232u,
                       (i == 5) ? Theme::kCrimson : Theme::kAmberBright, 1);
        }

    } else if (page_idx == 9) {
        // PAGE 10 (NEW IN V1.3/V1.4): BLACK LABEL / DEATH LABEL & CAVE DYNAMIC SLOWDOWN
        const int half_w = (rw - 12) / 2;

        // Left Card: Black Label & Death Label Modes
        draw_tactical_card(buf, w, h, x, cy, half_w, ch, 0xFF1A1116u, Theme::kCrimson, Theme::kCrimson);
        int ty = cy + 12;
        static constexpr L5 kBlHdr = {{
            "BLACK LABEL & DEATH LABEL MODES",
            "ブラックレーベル & デスレーベル",
            "블랙 라벨 & 데스 라벨 모드",
            "黑標 (BLACK LABEL) 與死亡標籤模式",
            "黑标 (BLACK LABEL) 与死亡标签模式"
        }};
        draw_text_shadow(buf, w, h, x + 14, ty, kBlHdr.get(lang), Theme::kCrimson, 1);
        ty += 20;

        static constexpr L5 kBlLines[] = {
            {{ "Works across ALL 18 ROM versions & 6 regions",
               "全18種ROM・全6地域で完全動作! 59.19FPS固定",
               "전 18종 ROM·6개 지역 지원! 59.19FPS 고정",
               "完整支援全部 18 種版本與 6 大地區! 鎖定59.19FPS",
               "完整支持全部 18 种版本与 6 大地区! 锁定59.19FPS" }},
            {{ "at locked 59.19 FPS (zero audio pitch shift)!",
               "でARM7弾幕エンジンを直接強化します!",
               "상태로 ARM7 탄막 엔진을 실시간 확장합니다!",
               "直接強化 ARM7 動態彈幕引擎(維持原音高)!",
               "直接强化 ARM7 动态弹幕引擎(维持原音高)!" }},
            {{ "* BLACK LABEL (200-300% CADENCE & MAGNETS):",
               "* ブラックレーベル (連射200-300% & 自機狙い):",
               "* 블랙 라벨 (연사 200-300% & 40-60% 유도탄):",
               "* 黑標模式 (200-300%高射頻 + 40-60%追蹤彈):",
               "* 黑标模式 (200-300%高射频 + 40-60%追踪弹):" }},
            {{ "  +1~2 splits, 40-60% curving snipers, 200-300%",
               "  拡張弾(+1~2発)&40-60%自機狙い、敵連射速度が",
               "  추가탄(+1~2발)·40-60% 유도탄·적 연사 200~300%,",
               "  多向加彈(+1~2發)+40-60%曲線狙擊+敵射頻200~300%",
               "  多向加弹(+1~2发)+40-60%曲线狙击+敌射频200~300%" }},
            {{ "  enemy fire rate, Ship Firepower (+15~30%), TLB.",
               "  200~300%に倍増! 機体別火力(+15~30%)・7面解放!",
               "  기체 전용 화력(+15~30%)·7면 해금·슬로우!",
               "  戰機專屬火力強化(+15~30%)・7關解鎖・慢動作!",
               "  战机专属火力强化(+15~30%)・7关解锁・慢动作!" }},
            {{ "* DEATH LABEL (300-400% CADENCE + LEAD AIM):",
               "* デスレーベル (300-400%超連射 & 偏差予測):",
               "* 데스 라벨 (300-400% 폭주 연사 & 예측 사격):",
               "* 死亡標籤 (300-400%極限射頻 + 預判走位彈):",
               "* 死亡标签 (300-400%极限射频 + 预判走位弹):" }},
            {{ "  Hardest ROM + 3-way splits, 300-400% cadence,",
               "  最高難度+3方向弾&敵連射300~400%(最大4倍連射),",
               "  최고난이도+3방향 추가탄·연사 300~400%(최대4배!),",
               "  最高難度+三向加彈+敵射頻300~400%(最高4倍連發!),",
               "  最高难度+三向加弹+敌射频300~400%(最高4倍连发!)," }},
            {{ "  60-80% lead snipers; Bosses: 20/45/70/100% mag!",
               "  60-80%偏差狙い! ボス戦は20/45/70/100%誘導予測!",
               "  60-80% 예측탄 + 보스전 20/45/70/100% 유도 예측!",
               "  60-80%預判狙擊! 頭目戰全彈20/45/70/100%追蹤!",
               "  60-80%预判狙击! 头目战全弹20/45/70/100%追踪!" }},
        };
        draw_lines(buf, w, h, x + 14, ty, 19, kBlLines, 8, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        // Right Card: CAVE Shmup Slowdown History + Audio-Decoupled Diagram
        const int rx = x + half_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, half_w, ch, 0xFF101520u, Theme::kCyan, Theme::kCyan);
        int ry = cy + 12;
        static constexpr L5 kSlHdr = {{
            "CAVE SHMUP SLOWDOWN ENGINE (AUDIO-SAFE)",
            "CAVEシューティングの処理落ちと音響分離設計",
            "CAVE 슈팅 슬로우다운과 오디오 분리 엔진",
            "CAVE 彈幕慢動作歷史與音畫分離引擎",
            "CAVE 弹幕慢动作历史与音画分离引擎"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kSlHdr.get(lang), Theme::kCyan, 1);
        ry += 20;

        static constexpr L5 kSlLines[] = {
            {{ "* WHY CAVE SHMUPS HAVE SLOWDOWN:",
               "* CAVE作品に処理落ちが存在する理由:",
               "* CAVE 슈팅 게임에 슬로우다운이 있는 이유:",
               "* 為何 CAVE 彈幕名作都有「處理延遲(慢動作)」:",
               "* 为何 CAVE 弹幕名作都有「处理延迟(慢动作)」:" }},
            {{ "  In DDP DaiOuJou, Ketsui & Futari Black Label,",
               "  大往生・ケツイ・虫姫さまふたりBL等では、",
               "  대왕생·케츠이·후타리 블랙 라벨에서는 수백 발의",
               "  《大往生》《決意》《蟲姬雙人黑標》在滿屏彈幕",
               "  《大往生》《决意》《虫姬双人黑标》在满屏弹幕" }},
            {{ "  massive bullet curtains saturate hardware,",
               "  大量の弾幕がCPU負荷で自然にスロー化し、",
               "  탄막이 화면을 채울 때 하드웨어 부하로 속도가",
               "  下自然觸發硬體減速，反而讓玩家能在極窄縫隙",
               "  下自然触发硬件减速，反而让玩家能在极窄缝隙" }},
            {{ "  letting players micro-dodge impossible walls!",
               "  人間が精密に避けられるリズムを生みました!",
               "  느려져 극한의 탄막을 미세 회피할 수 있습니다!",
               "  中進行精準微調閃避，成為彈幕美學核心!",
               "  中进行精准微调闪避，成为弹幕美学核心!" }},
            {{ "* AUDIO-DECOUPLED DYNAMIC ENGINE:",
               "* 音楽が乱れない音響分離スローダウン:",
               "* 음정 왜곡 없는 오디오 분리 슬로우 엔진:",
               "* 零破音音畫分離動態慢動作引擎:",
               "* 零破音音画分离动态慢动作引擎:" }},
            {{ "  Monitors live IGS023 sprite density & slows",
               "  IGS023のスプライト密度に応じて68000のみを",
               "  IGS023 스프라이트 밀도에 따라 68000 속도만",
               "  即時監測 IGS023 精靈數量平滑調整 68000 節奏，",
               "  实时监测 IGS023 精灵数量平滑调整 68000 节奏，" }},
            {{ "  only 68K pacing (100%->64%) while Z80/ICS",
               "  滑らかに減速(最大64%)。Z80音源は100%等速で",
               "  부드럽게 감속(최저 64%)! Z80 사운드는 100%",
               "  Z80/ICS2115 音樂維持 100% 原速原音高不卡頓!",
               "  Z80/ICS2115 音乐维持 100% 原速原音高不卡顿!" }},
            {{ "  music stays 100% pitch-perfect & stutter-free!",
               "  動作するためBGMのテンポ・音程は一切崩れません!",
               "  유지되어 음악 끊김이나 음정 변화가 전혀 없습니다!",
               "  (可於選單自由切換 AUTO / LIGHT / HEAVY / OFF)",
               "  (可在菜单自由切换 AUTO / LIGHT / HEAVY / OFF)" }},
        };
        draw_lines(buf, w, h, rx + 14, ry, 17, kSlLines, 8, lang, Theme::kTextMid, Theme::kAmberBright, "*");

        // Visual 3-tier telemetry diagram: Sprite Load -> 68K Speed vs 100% Locked Z80 Audio
        const int gx = rx + 14;
        const int gy = ry + 6;
        const int gw = half_w - 28;
        const int gh = std::max(34, cy + ch - gy - 10);
        if (gh >= 82) {
            fill_rect_argb(buf, w, h, gx, gy, gw, gh, 0xFF0A1018u);
            draw_rect_outline_argb(buf, w, h, gx, gy, gw, gh, Theme::kBorderDim);
            draw_text_shadow(buf, w, h, gx + 10, gy + 6, "IGS023 SPRITE LOAD -> 68K SPEED vs Z80 AUDIO", Theme::kAmberBright, 1);

            struct BarRow { const char* lbl; float val; uint32_t col; };
            const BarRow bars[4] = {
                { "LIGHT   (60 SPR)  100%", 1.00f, Theme::kEmerald },
                { "DENSE  (140 SPR)   78%", 0.78f, Theme::kCyan },
                { "HELL   (190 SPR)   64%", 0.64f, Theme::kCrimson },
                { "Z80/ICS2115 AUDIO 100%", 1.00f, Theme::kAmberBright },
            };
            for (int b = 0; b < 4; ++b) {
                const int by_row = gy + 24 + b * 17;
                draw_text_shadow(buf, w, h, gx + 10, by_row + 1, bars[b].lbl, bars[b].col, 1);
                draw_slider_bar(buf, w, h, gx + 168, by_row + 1, gw - 178, 10, bars[b].val, bars[b].col);
            }
        } else if (gh >= 30) {
            fill_rect_argb(buf, w, h, gx, gy, gw, gh, 0xFF0A1018u);
            draw_rect_outline_argb(buf, w, h, gx, gy, gw, gh, Theme::kBorderDim);
            draw_text_shadow(buf, w, h, gx + 8, gy + 4, "IGS023 SPRITE LOAD -> 68K SPEED (Z80 AUDIO = 100%)", Theme::kEmerald, 1);
            draw_slider_bar(buf, w, h, gx + 8, gy + 18, gw - 16, 10, 0.72f, Theme::kCyan);
        }

    } else {
        // PAGE 11 (FINAL PAGE): A THANK YOU LETTER TO THE ORIGINAL CREATORS
        const int left_w = (rw * 65) / 100;
        const int right_w = rw - left_w - 12;

        // Left Card: Golden-Trimmed Heartfelt Thank You Letter
        draw_tactical_card(buf, w, h, x, cy, left_w, ch, 0xFF141822u, Theme::kBorderAmber, Theme::kAmberBright);
        int ty = cy + 14;
        static constexpr L5 kThanksHdr = {{
            "TO EVERYONE WHO CREATED DODONPACHI II: BEE STORM",
            "『怒首領蜂II』を生み出した全てのクリエイターの皆様へ",
            "도돈파치 II: 비 스톰을 만든 모든 제작진 여러분께",
            "獻給所有打造《怒首領蜂II》的原作創作者們",
            "献给所有打造《怒首领蜂II》的原作创作者们"
        }};
        draw_text_shadow(buf, w, h, x + 16, ty, kThanksHdr.get(lang), Theme::kAmberBright, 1);
        ty += 22;

        static constexpr L5 kLetterLines[] = {
            {{ "My thanks go out to the original creators of the game.",
               "原作の制作に携わった全ての皆様に心より感謝いたします。",
               "이 게임의 원작 제작진 여러분께 진심으로 감사드립니다.",
               "謹向所有參與本作開發的原作創作者們致上最誠摯的感謝。",
               "谨向所有参与本作开发的原作创作者们致上最诚挚的感谢。" }},
            {{ "You really made a great and fun game. The reason for this",
               "本当に素晴らしく、最高に楽しい作品を作ってくださりました。",
               "정말 훌륭하고 재미있는 게임을 만들어 주셨습니다.",
               "你們真的打造了一款極為出色且充滿樂趣的經典射擊遊戲。",
               "你们真的打造了一款极为出色且充满乐趣的经典射击游戏。" }},
            {{ "static recomp is because I believe you and this game deserve",
               "この静的リコンパイルを作ったのは、皆様と本作がもっと評価",
               "이 정적 리컴파일을 만든 이유는 여러분과 이 작품이 더 많은",
               "製作這個靜態重編譯計畫，是因為我相信你們與這款作品值得",
               "制作这个静态重编译计划，是因为我相信你们与这款作品值得" }},
            {{ "more recognition. I hope this recomp with additional gameplay",
               "されるべきだと信じており、追加機能を通じて世界中のSTGファン",
               "인정을 받아야 하며, 새로운 기능을 통해 더 많은 슈팅 팬들이",
               "獲得更多肯定，希望這些新玩法能吸引更多射擊玩家前來體驗。",
               "获得更多肯定，希望这些新玩法能吸引更多射击玩家前来体验。" }},
            {{ "features stimulates shmup fans to try and play this game more often.",
               "が本作を手に取って遊ぶきっかけになればと願っています。",
               "이 게임을 자주 즐기게 되기를 바라는 마음 때문입니다.",
               "",
               "" }},
            {{ "", "", "", "", "" }},
            {{ "With that said, I do hope that one day this game gets a proper",
               "そしていつの日か、本作が充実した追加機能やオンラインランキング",
               "무엇보다 언젠가 이 게임이 멋진 추가 모드와 온라인 랭킹을 갖춘",
               "同時，我衷心期盼有朝一日本作能在現代主機與平台上獲得正式",
               "同时，我衷心期盼有朝一日本作能在现代主机与平台上获得正式" }},
            {{ "re-release on modern systems with great additional gameplay features",
               "を備えた正式な現行機移植として蘇る日を心から願っています。",
               "정식 현대 기종 이식작으로 출시되기를 진심으로 바랍니다.",
               "移植重製，並加入豐富的額外遊戲模式與線上高分排行榜功能。",
               "移植重制，并加入丰富的额外游戏模式与线上高分排行榜功能。" }},
            {{ "and online scores possibilities. As a big fan of M2 STG's work,",
               "M2 ShotTriggers (M2 STG)の大ファンとして、M2ならば本作に",
               "M2 STG의 열렬한 팬으로서 M2라면 이 작품에 걸맞은 애정을",
               "身為 M2 STG 作品的忠實粉絲，我相信他們能給予本作應得的熱愛，",
               "身为 M2 STG 作品的忠实粉丝，我相信他们能给予本作应得的热爱，" }},
            {{ "I believe they can give the game the love it deserves, but I can",
               "ふさわしい深い愛情を注いでくれると信じていますが、他の素晴らしい",
               "담아줄 것이라 믿으며, 다른 훌륭한 팀들 또한 해낼 수 있을 것입니다.",
               "當然我相信也有其他優秀團隊同樣能將它打磨得閃閃發光。",
               "当然我相信也有其他优秀团队同样能将它打磨得闪闪发光。" }},
            {{ "imagine there are others who can do it too.",
               "開発チームにもきっとそれが出来ると期待しています。",
               "",
               "",
               "" }},
            {{ "", "", "", "", "" }},
        };
        const int line_step = (ch >= 300) ? 18 : 16;
        draw_lines(buf, w, h, x + 16, ty, line_step, kLetterLines, 12, lang, Theme::kTextHi, Theme::kAmberBright);
        static constexpr L5 kSigLine = {{
            "Kind regards from a fan.",
            "一ファンより、心からの敬意と感謝を込めて。",
            "진심을 담아, 한 팬으로부터.",
            "來自一位忠實粉絲的誠摯祝福。",
            "来自一位忠实粉丝的诚挚祝福。"
        }};
        draw_text_shadow(buf, w, h, x + 16, ty, kSigLine.get(lang), Theme::kAmberBright, 1);

        // Right Card: Honoring the Original 2001 Creators & Tribute Emblem
        const int rx = x + left_w + 12;
        draw_tactical_card(buf, w, h, rx, cy, right_w, ch, 0xFF101520u, Theme::kCyan, Theme::kAmber);
        int ry = cy + 14;
        static constexpr L5 kCredHdr = {{
            "IN HONOR OF THE 2001 ORIGINAL",
            "2001年 アーケード原作への敬意",
            "2001년 아케이드 원작을 기리며",
            "致敬 2001 年街機原作",
            "致敬 2001 年街机原作"
        }};
        draw_text_shadow(buf, w, h, rx + 14, ry, kCredHdr.get(lang), Theme::kCyan, 1);
        ry += 24;

        // Miniature 3D Golden Bee emblem centered in top box
        const int box_h = std::min(96, std::max(64, ch / 3));
        fill_vgrad(buf, w, h, rx + 14, ry, right_w - 28, box_h, 0xFF1E2634u, 0xFF0E131Cu);
        draw_rect_outline_argb(buf, w, h, rx + 14, ry, right_w - 28, box_h, Theme::kBorderAmber);
        draw_wasp_emblem(buf, w, h, rx + right_w / 2, ry + box_h / 2, std::min(34, (box_h - 14) / 2));
        ry += box_h + 14;

        static constexpr L5 kCredLines[] = {
            {{ "* DEVELOPMENT:",
               "* 開発:",
               "* 개발:",
               "* 開發製作:",
               "* 开发制作:" }},
            {{ "  IGS (International Games System)",
               "  IGS (International Games System)",
               "  IGS (International Games System)",
               "  IGS 鈊象電子 (Taiwan)",
               "  IGS 鈊象电子 (台湾)" }},
            {{ "* SUPERVISION & LICENSE:",
               "* 監修・ライセンス:",
               "* 감수 및 라이선스:",
               "* 監修與授權:",
               "* 监修与授权:" }},
            {{ "  CAVE Co., Ltd. (2001)",
               "  株式会社ケイブ (CAVE, 2001)",
               "  CAVE Co., Ltd. (2001)",
               "  CAVE Co., Ltd. (2001)",
               "  CAVE Co., Ltd. (2001)" }},
            {{ "* HARDWARE & AUDIO:",
               "* 基板・音源:",
               "* 기판 및 사운드:",
               "* 硬體平台與音效:",
               "* 硬件平台与音效:" }},
            {{ "  IGS PGM / IGS023 / ICS2115",
               "  IGS PGM / IGS023 / ICS2115",
               "  IGS PGM / IGS023 / ICS2115",
               "  IGS PGM / IGS023 / ICS2115",
               "  IGS PGM / IGS023 / ICS2115" }},
            {{ "* GADGET INSPIRATION:",
               "* ガジェット着想:",
               "* 가젯 영감:",
               "* 側邊欄靈感致敬:",
               "* 侧边栏灵感致敬:" }},
            {{ "  M2 ShotTriggers (M2 STG)",
               "  M2 ShotTriggers (M2 STG)",
               "  M2 ShotTriggers (M2 STG)",
               "  M2 ShotTriggers (M2 STG)",
               "  M2 ShotTriggers (M2 STG)" }},
        };
        const int cstep = std::min(18, std::max(14, (cy + ch - ry - 10) / 8));
        draw_lines(buf, w, h, rx + 14, ry, cstep, kCredLines, 8, lang, Theme::kTextMid, Theme::kAmberBright, "*");
    }
}

} // namespace ddp2::ui
