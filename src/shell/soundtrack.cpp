#include "ddp2/soundtrack.h"

#include <algorithm>

namespace ddp2 {

const std::array<SoundtrackEntry, kSoundtrackCount>& soundtrack_catalog() {
    // Official tracklist from: BEE STORM / DODONPACHI SOUND TRAX (SCDC-00126, Sep 19, 2001)
    // Composed by Eddie You & Andrew Persons Lin (IGS)
    static const std::array<SoundtrackEntry, kSoundtrackCount> kTracks = {{
        {  1, "Opening Demo",                         "オープニング デモ",                  "Attract / Intro",          "0:39", 0x01u },
        {  2, "Mode Select",                          "モードセレクト",                     "Combat / Internet Rank",   "0:22", 0x02u },
        {  3, "Airship Select",                       "自機セレクト",                       "Type-A / B / C Select",    "0:53", 0x03u },
        {  4, "Awakening ~ NIGHTMARE",                "覚醒 (ステージ1) ~ 夢魔",             "Stage 1 / BOSS BEE",       "1:12", 0x04u },
        {  5, "Move Out",                             "出撃 (ステージ2)",                   "Stage 2: Attack",          "2:06", 0x05u },
        {  6, "DEEP FEAR",                            "戦慄 (DEEP-FEAR)",                  "Stage 2 Boss: PATROL BEE", "2:40", 0x06u },
        {  7, "Flight",                               "飛翔 (ステージ3)",                   "Stage 3: Soar",            "2:10", 0x07u },
        {  8, "DRAGNET",                              "天羅 (DRAGNET)",                    "Stage 3 Boss: HEX COMB",   "1:34", 0x08u },
        {  9, "Invasion",                             "侵襲 (ステージ4)",                   "Stage 4: Invasion",        "2:30", 0x09u },
        { 10, "SNARE",                                "地網 (SNARE)",                      "Stage 4 Boss: CRAZY BEE",  "2:26", 0x0Au },
        { 11, "Imprisonment",                         "禁錮 (ステージ5)",                   "Stage 5: Imprisonment",    "2:41", 0x0Bu },
        { 12, "PANIC",                                "驚愕 (PANIC)",                      "Stage 5 Boss: ARMED BEE",  "3:41", 0x0Cu },
        { 13, "End",                                  "終結 (ステージ6)",                   "Stage 6: The End",         "2:35", 0x0Du },
        { 14, "DEEP BLUE",                            "深藍 (DEEP-BLUE)",                  "Stage 6 Boss: MATRIX BEE", "1:54", 0x0Eu },
        { 15, "Conspiracy (Fake Ending)",             "陰謀 (偽エンディング)",              "Stage 6 Normal Clear",     "0:14", 0x0Fu },
        { 16, "Truth (Stage 7)",                      "真相 (ステージ7)",                   "Stage 7: The Truth",       "0:37", 0x10u },
        { 17, "UNKNOWN (Secret Bee)",                 "陰霾 (UNKNOWN)",                    "Stage 7 TLB: SECRET BEE",  "2:10", 0x11u },
        { 18, "Truth (True Ending)",                  "真相 (真エンディング)",              "True Ending (TLB Clear)",  "0:23", 0x12u },
        { 19, "Staff Roll",                           "スタッフロール",                     "Credits",                  "1:19", 0x13u },
        { 20, "Name Entry",                           "ネームエントリー",                   "High Score Entry",         "0:38", 0x14u },
    }};
    return kTracks;
}

int resolve_now_playing_track(const Ddp2LiveTelemetry& tel, bool audio_active) {
    if (!tel.ram_calibrated || !tel.in_game) {
        return audio_active ? 0 : 0; // Track 01: Opening Demo / Attract
    }

    const int st = std::clamp(tel.stage, 1, 7);
    const bool boss = tel.boss_active && tel.boss_is_stage_boss;

    switch (st) {
        case 1: return 3;               // 04: Awakening (Stage 1) ~ NIGHTMARE (BOSS BEE)
        case 2: return boss ? 5 : 4;    // 05: Move Out / 06: DEEP FEAR (PATROL BEE)
        case 3: return boss ? 7 : 6;    // 07: Flight / 08: DRAGNET (HEX COMB)
        case 4: return boss ? 9 : 8;    // 09: Invasion / 10: SNARE (CRAZY BEE)
        case 5: return boss ? 11 : 10;  // 11: Imprisonment / 12: PANIC (ARMED BEE)
        case 6: return boss ? 13 : 12;  // 13: End / 14: DEEP BLUE (MATRIX BEE)
        case 7: return boss ? 16 : 15;  // 16: Truth (Stage 7) / 17: UNKNOWN (SECRET BEE)
        default: return 3;
    }
}

const char* soundtrack_display_title(int track_idx, UiLanguage resolved_lang) {
    const auto& cat = soundtrack_catalog();
    const int idx = std::clamp(track_idx, 0, kSoundtrackCount - 1);
    if (resolved_lang == UiLanguage::Japanese) {
        return cat[static_cast<size_t>(idx)].title_jp;
    }
    return cat[static_cast<size_t>(idx)].title_en;
}

} // namespace ddp2
