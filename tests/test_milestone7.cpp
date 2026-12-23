#include "ddp2/about_ui.h"
#include "ddp2/cjk_glyphs.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/gfx_filter.h"
#include "ddp2/hw/pgm_machine.h"
#include "ddp2/i18n.h"
#include "ddp2/igs023_gfx.h"
#include "ddp2/launcher_config.h"
#include "ddp2/pause_ui.h"
#include "ddp2/qol.h"
#include "ddp2/scoreboard.h"
#include "ddp2/soundtrack.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] test_milestone7.cpp:" << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define EXPECT(x) expect((x), #x, __LINE__)

void write_be16(std::array<uint8_t, 0x20000>& ram, uint32_t off, uint16_t val) {
    ram[off]     = static_cast<uint8_t>((val >> 8) & 0xFFu);
    ram[off + 1] = static_cast<uint8_t>(val & 0xFFu);
}

void write_be32(std::array<uint8_t, 0x20000>& ram, uint32_t off, uint32_t val) {
    ram[off]     = static_cast<uint8_t>((val >> 24) & 0xFFu);
    ram[off + 1] = static_cast<uint8_t>((val >> 16) & 0xFFu);
    ram[off + 2] = static_cast<uint8_t>((val >> 8) & 0xFFu);
    ram[off + 3] = static_cast<uint8_t>(val & 0xFFu);
}

uint32_t to_bcd32(uint64_t val) {
    uint32_t out = 0;
    uint32_t shift = 0;
    for (int i = 0; i < 8; ++i) {
        out |= static_cast<uint32_t>(val % 10ull) << shift;
        val /= 10ull;
        shift += 4u;
    }
    return out;
}

uint32_t read_be32_raw(const uint8_t* mem, uint32_t off) {
    return (static_cast<uint32_t>(mem[off]) << 24) |
           (static_cast<uint32_t>(mem[off + 1]) << 16) |
           (static_cast<uint32_t>(mem[off + 2]) << 8) |
           static_cast<uint32_t>(mem[off + 3]);
}

// ============================================================================
// 1. Stage Scoring Ladder Fix (S1 -> S2 -> S3 -> S7 via native 0x815A7E)
// ============================================================================
void test_stage_scoring_ladder_transitions() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m7_stage_records.ini";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    const ddp2::Ddp2RamMap map = ddp2::default_ddp2_ram_map(ddp2::GameVersion::V102);
    EXPECT(map.calibrated);
    EXPECT(map.stage_off == 0u); // Unreliable 0x815A71 disabled in favor of 0x815A7E transition tracker
    EXPECT(map.stage_start_score_off == 0x15A7Eu);

    ddp2::Ddp2TelemetryTracker tracker;
    tracker.init(map, tmp);

    std::array<uint8_t, 0x20000> ram{};

    // Stage 1 start: player active, score = 0, stage_start_score = 0
    write_be16(ram, map.player_active_off, 1u);
    write_be32(ram, map.score_off, to_bcd32(1200000ull));
    write_be32(ram, map.stage_start_score_off, to_bcd32(0ull));
    ram[map.lives_off] = 2u;
    tracker.update_from_ram(ram, 40, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().in_game);
    EXPECT(tracker.telemetry().stage == 1);
    EXPECT(tracker.records().active_stage == 1);
    EXPECT(tracker.records().current_stage_score == 1200000ull);
    EXPECT(tracker.records().stage_best_score[0] == 1200000ull);

    // Finish Stage 1 at 5,456,500 -> transition to Stage 2 (game writes 0x05456500 to 0x815A7E)
    write_be32(ram, map.score_off, to_bcd32(5456500ull));
    write_be32(ram, map.stage_start_score_off, to_bcd32(5456500ull));
    tracker.update_from_ram(ram, 42, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().stage == 2);
    EXPECT(tracker.records().active_stage == 2);
    EXPECT(tracker.records().stage_best_score[0] == 5456500ull);
    EXPECT(tracker.records().current_stage_score == 0ull);

    // Earn 3,000,000 in Stage 2 (total 8,456,500)
    write_be32(ram, map.score_off, to_bcd32(8456500ull));
    tracker.update_from_ram(ram, 44, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().stage == 2);
    EXPECT(tracker.records().current_stage_score == 3000000ull);
    EXPECT(tracker.records().stage_best_score[1] == 3000000ull);

    // Advance to Stage 3 (native stage_start_score increases to 10,000,000)
    write_be32(ram, map.score_off, to_bcd32(10500000ull));
    write_be32(ram, map.stage_start_score_off, to_bcd32(10000000ull));
    tracker.update_from_ram(ram, 46, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().stage == 3);
    EXPECT(tracker.records().stage_best_score[1] == 4543500ull);
    EXPECT(tracker.records().current_stage_score == 500000ull);
    EXPECT(tracker.records().stage_best_score[2] == 500000ull);

    // Continue during Stage 3 (score drops below stage_start_score, native_ss stays 10M)
    write_be32(ram, map.score_off, to_bcd32(100000ull));
    tracker.update_from_ram(ram, 40, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().stage == 3);
    EXPECT(tracker.records().current_stage_score == 0ull);
    // Earn 150,000 after continuing in Stage 3
    write_be32(ram, map.score_off, to_bcd32(250000ull));
    tracker.update_from_ram(ram, 40, 8, 60.0, true, 100.0);
    EXPECT(tracker.records().current_stage_score == 150000ull);

    // Savestate rewind back to Stage 1 (native_ss drops to 0)
    write_be32(ram, map.score_off, to_bcd32(500000ull));
    write_be32(ram, map.stage_start_score_off, to_bcd32(0ull));
    tracker.update_from_ram(ram, 35, 8, 60.0, true, 100.0);
    EXPECT(tracker.telemetry().stage == 1);
    // Stage 1 PB (5,456,500) must be preserved
    EXPECT(tracker.records().stage_best_score[0] == 5456500ull);

    // Flush and reload from disk
    tracker.flush_records();
    ddp2::Ddp2StageRecords loaded{};
    EXPECT(ddp2::load_stage_records(tmp, loaded));
    EXPECT(loaded.all_time_high_score == 10500000ull);
    EXPECT(loaded.stage_best_score[0] == 5456500ull);
    EXPECT(loaded.stage_best_score[1] == 4543500ull);
    EXPECT(loaded.stage_best_score[2] == 500000ull);

    std::filesystem::remove(tmp, ec);
}

// ============================================================================
// 2. Gameplay Rules Engine (Difficulty, Lives, Extends, Stage 7 TLB, Run End)
// ============================================================================
void test_gameplay_rules_difficulty_lives_extends_tlb() {
    // All difficulties must preserve locked 59.1856 Hz arcade clock (zero FPS drift or audio cuts)
    EXPECT(ddp2::Ddp2GameplayRulesEngine::tempo_multiplier(ddp2::GameDifficulty::Easy) == 1.0);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::tempo_multiplier(ddp2::GameDifficulty::Normal) == 1.0);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::tempo_multiplier(ddp2::GameDifficulty::Hard) == 1.0);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::tempo_multiplier(ddp2::GameDifficulty::VeryHard) == 1.0);

    EXPECT(ddp2::Ddp2GameplayRulesEngine::next_extend_threshold(ddp2::ExtendMode::Off, 0) == 0ull);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::next_extend_threshold(ddp2::ExtendMode::At10M, 0) == 10000000ull);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::next_extend_threshold(ddp2::ExtendMode::At10M, 1) == 0ull);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::next_extend_threshold(ddp2::ExtendMode::Every50M, 0) == 50000000ull);
    EXPECT(ddp2::Ddp2GameplayRulesEngine::next_extend_threshold(ddp2::ExtendMode::Every50M, 2) == 150000000ull);

    ddp2::hw::PgmMachine mach;
    const ddp2::Ddp2RamMap map = ddp2::default_ddp2_ram_map(ddp2::GameVersion::V102);
    EXPECT(map.operator_diff_off == 0x03807u);
    ddp2::Ddp2GameplayRulesEngine engine;
    engine.reset();

    const uint8_t* ram = mach.main_ram().data();
    // Mark IGS operator SRAM config block initialized (0x803800 = 0x01)
    mach.bus_write8(0x803800u, 0x01u);
    mach.bus_write8(0x803807u, 0x01u); // Start at Arcade Normal

    // (A) Test pure ARCADE OPERATOR MODE: writes native 0x803807 (0..3) and does NOT modify entity HP
    const uint32_t ent0_hp_off = map.entity_table_off + map.entity_hp_field;
    mach.bus_write16(0x800000u + map.entity_table_off, 1u);
    mach.bus_write32(0x800000u + ent0_hp_off, 1000u);
    ddp2::GameplayRuleConfig op_cfg;
    op_cfg.difficulty = ddp2::GameDifficulty::VeryHard;
    op_cfg.difficulty_mode = ddp2::DifficultyMode::ArcadeOperator;
    ddp2::Ddp2LiveTelemetry tel{};
    tel.ram_calibrated = true;
    tel.in_game = false; // Operator byte syncs even on title screen!
    engine.tick(mach, tel, map, op_cfg);
    EXPECT(ram[0x03807u] == 3u); // Hardest (0x03)

    tel.in_game = true;
    tel.score = 0ull;
    tel.stage = 1;
    engine.tick(mach, tel, map, op_cfg);
    EXPECT(ram[0x03807u] == 3u);
    EXPECT(read_be32_raw(ram, ent0_hp_off) == 1000u); // Unmodified in pure Arcade Operator mode!

    // (B) Test RECOMP OVERDRIVE MODE: sets ROM baseline 0x803807=1 + Hard (+25% HP), 5 lives, Every50M extend, TLB unlock
    engine.reset();
    ddp2::GameplayRuleConfig cfg;
    cfg.difficulty = ddp2::GameDifficulty::Hard;
    cfg.difficulty_mode = ddp2::DifficultyMode::RecompOverdrive;
    cfg.starting_lives = 5;
    cfg.extend_mode = ddp2::ExtendMode::Every50M;
    cfg.unlock_stage7_tlb = true;

    // Frame 1: Start of fresh run (in_game false -> true, score < 50k)
    mach.bus_write8(0x800000u + map.lives_off, 2u); // Arcade default 3 total (2 reserve)
    mach.bus_write8(0x800000u + map.power_off, 0u);
    mach.bus_write16(0x800000u + map.entity_table_off, 1u); // Active entity flag != 0
    mach.bus_write32(0x800000u + ent0_hp_off, 1000u);

    tel = ddp2::Ddp2LiveTelemetry{};
    tel.ram_calibrated = true;
    tel.in_game = true;
    tel.score = 0ull;
    tel.stage = 1;
    tel.lives = 2;
    tel.chain_hits = 42;

    auto ev1 = engine.tick(mach, tel, map, cfg);
    EXPECT(!ev1.extend_awarded);
    EXPECT(!ev1.run_finished);
    EXPECT(ram[0x03807u] == 1u); // Normal ROM baseline in pure Recomp Overdrive mode
    EXPECT(ram[map.lives_off] == 4u); // 5 starting lives -> 4 reserve ships
    EXPECT(read_be32_raw(ram, ent0_hp_off) == 1250u); // +25% HP on Hard

    // Frame 2: Same entity takes damage (down to 1000) -> MUST NOT re-scale again
    mach.bus_write32(0x800000u + ent0_hp_off, 1000u);
    tel.score = 52000000ull; // Cross 50M extend threshold
    tel.stage = 3;
    tel.chain_hits = 128;
    auto ev2 = engine.tick(mach, tel, map, cfg);
    EXPECT(read_be32_raw(ram, ent0_hp_off) == 1000u);
    EXPECT(ev2.extend_awarded);
    EXPECT(ev2.new_lives == 6); // 5 reserve + 1 active = 6 total ships
    EXPECT(ram[map.lives_off] == 5u);

    // Frame 3: Stage 6 Boss reached -> Stage 7 TLB Unlock Assist sets score >= 400M BCD
    tel.stage = 6;
    tel.boss_active = true;
    tel.boss_is_stage_boss = true;
    tel.score = 95000000ull;
    mach.bus_write32(0x800000u + map.score_off, to_bcd32(95000000ull));
    auto ev3 = engine.tick(mach, tel, map, cfg);
    EXPECT(ev3.tlb_unlocked_bonus);
    EXPECT(read_be32_raw(ram, map.score_off) == 0x40000000u);

    // Frame 4: Reach Stage 7, then finish run (in_game true -> false)
    tel.stage = 7;
    tel.score = 412000000ull;
    engine.tick(mach, tel, map, cfg);

    tel.in_game = false;
    auto ev5 = engine.tick(mach, tel, map, cfg);
    EXPECT(ev5.run_finished);
    EXPECT(ev5.finished_score == 412000000ull);
    EXPECT(ev5.finished_stage == 7);
    EXPECT(ev5.finished_1cc);
    EXPECT(ev5.finished_tlb);
    EXPECT(ev5.finished_max_chain == 128);

    // Verify Recomp Overdrive Easy difficulty (-25% HP + Power LV2 start)
    engine.reset();
    mach.bus_write8(0x800000u + map.power_off, 0u);
    mach.bus_write8(0x800000u + map.lives_off, 2u);
    mach.bus_write16(0x800000u + map.entity_table_off, 1u);
    mach.bus_write32(0x800000u + ent0_hp_off, 2000u);
    ddp2::GameplayRuleConfig easy_cfg;
    easy_cfg.difficulty = ddp2::GameDifficulty::Easy;
    easy_cfg.difficulty_mode = ddp2::DifficultyMode::RecompOverdrive;
    easy_cfg.starting_lives = 3;
    tel.in_game = true;
    tel.stage = 1;
    tel.score = 1000ull;
    tel.boss_active = false;
    tel.boss_is_stage_boss = false;
    engine.tick(mach, tel, map, easy_cfg);
    EXPECT(ram[0x03807u] == 1u);
    EXPECT(ram[map.power_off] == 1u); // LV2 boost on Easy
    EXPECT(read_be32_raw(ram, ent0_hp_off) == 1500u); // -25% HP on Easy

    // (C) Verify COMBINED MODE Very Hard: writes 0x803807=3 AND applies +50% HP + 2-bomb start
    engine.reset();
    mach.bus_write8(0x800000u + map.bombs_off, 3u);
    mach.bus_write16(0x800000u + map.entity_table_off, 1u);
    mach.bus_write32(0x800000u + ent0_hp_off, 2000u);
    ddp2::GameplayRuleConfig vh_cfg;
    vh_cfg.difficulty = ddp2::GameDifficulty::VeryHard;
    vh_cfg.difficulty_mode = ddp2::DifficultyMode::Combined;
    vh_cfg.starting_lives = 3;
    tel.in_game = true;
    tel.score = 0ull;
    engine.tick(mach, tel, map, vh_cfg);
    EXPECT(ram[0x03807u] == 3u); // Operator Hardest
    EXPECT(ram[map.bombs_off] == 2u); // Recomp Overdrive 2-bomb start
    EXPECT(read_be32_raw(ram, ent0_hp_off) == 3000u); // Recomp Overdrive +50% HP
}

// ============================================================================
// 3. Official 20-Track SCDC-00126 Soundtrack Catalog & Now Playing Resolver
// ============================================================================
void test_soundtrack_catalog_and_now_playing() {
    const auto& cat = ddp2::soundtrack_catalog();
    EXPECT(static_cast<int>(cat.size()) == ddp2::kSoundtrackCount);
    EXPECT(ddp2::kSoundtrackCount == 20);
    for (int i = 0; i < ddp2::kSoundtrackCount; ++i) {
        EXPECT(cat[static_cast<size_t>(i)].track_num == i + 1);
        EXPECT(cat[static_cast<size_t>(i)].title_en != nullptr && cat[static_cast<size_t>(i)].title_en[0] != '\0');
        EXPECT(cat[static_cast<size_t>(i)].title_jp != nullptr && cat[static_cast<size_t>(i)].title_jp[0] != '\0');
        EXPECT(cat[static_cast<size_t>(i)].scene != nullptr && cat[static_cast<size_t>(i)].scene[0] != '\0');
    }

    ddp2::Ddp2LiveTelemetry tel{};
    tel.ram_calibrated = true;
    tel.in_game = false;
    EXPECT(ddp2::resolve_now_playing_track(tel, false) == 0); // Track 01: Opening Demo

    tel.in_game = true;
    tel.stage = 1;
    tel.boss_active = false;
    EXPECT(ddp2::resolve_now_playing_track(tel, true) == 3); // Track 04: Awakening ~ NIGHTMARE

    tel.stage = 2;
    EXPECT(ddp2::resolve_now_playing_track(tel, true) == 4); // Track 05: Move Out

    tel.boss_active = true;
    tel.boss_is_stage_boss = true;
    EXPECT(ddp2::resolve_now_playing_track(tel, true) == 5); // Track 06: DEEP FEAR (Stage 2 Boss)

    tel.stage = 7;
    EXPECT(ddp2::resolve_now_playing_track(tel, true) == 16); // Track 17: UNKNOWN (Secret Bee / Hibachi)

    EXPECT(std::strcmp(ddp2::soundtrack_display_title(0, ddp2::UiLanguage::English), cat[0].title_en) == 0);
    EXPECT(std::strcmp(ddp2::soundtrack_display_title(0, ddp2::UiLanguage::Japanese), cat[0].title_jp) == 0);
}

// ============================================================================
// 4. Persistent Top-10 Local Scoreboard & 1CC History
// ============================================================================
void test_local_scoreboard_top10_and_persistence() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m7_scoreboard.ini";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    ddp2::LocalScoreboard sb;
    for (int i = 1; i <= 12; ++i) {
        ddp2::ScoreboardEntry e;
        e.score = static_cast<uint64_t>(i) * 10000000ull;
        e.stage_reached = (i >= 11) ? 7 : ((i % 6) + 1);
        e.cleared_1cc = (i >= 10);
        e.cleared_tlb = (i == 12);
        e.difficulty = (i == 12) ? ddp2::GameDifficulty::VeryHard : ddp2::GameDifficulty::Normal;
        e.starting_lives = 3;
        e.extend_mode = ddp2::ExtendMode::At50M;
        e.max_chain = i * 50;
        e.date_str = "2026-12-11";
        sb.record_run(e);
    }

    EXPECT(sb.total_runs() == 12);
    EXPECT(sb.total_1cc() == 3);
    EXPECT(sb.total_tlb() == 1);
    EXPECT(sb.entries().size() == ddp2::LocalScoreboard::kMaxEntries);
    EXPECT(sb.best_score() == 120000000ull);
    EXPECT(sb.entries().front().cleared_tlb);
    EXPECT(sb.entries().back().score == 30000000ull);

    EXPECT(sb.save(tmp));

    ddp2::LocalScoreboard reloaded;
    EXPECT(reloaded.load(tmp));
    EXPECT(reloaded.total_runs() == 12);
    EXPECT(reloaded.total_1cc() == 3);
    EXPECT(reloaded.total_tlb() == 1);
    EXPECT(reloaded.entries().size() == 10u);
    EXPECT(reloaded.best_score() == 120000000ull);
    EXPECT(reloaded.entries().front().difficulty == ddp2::GameDifficulty::VeryHard);
    EXPECT(reloaded.entries().front().max_chain == 600);
    EXPECT(reloaded.entries().front().date_str == "2026-12-11");

    std::filesystem::remove(tmp, ec);
}

// ============================================================================
// 5. Multi-Language i18n + Exhaustive Zero-Missing-CJK-Glyph Verification
// ============================================================================
bool decode_next_utf8(const char*& p, uint32_t& cp) {
    const uint8_t b0 = static_cast<uint8_t>(*p);
    if (b0 == 0) return false;
    if (b0 < 0x80u) { cp = b0; ++p; return true; }
    if ((b0 & 0xE0u) == 0xC0u && p[1]) {
        cp = ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6) | (static_cast<uint8_t>(p[1]) & 0x3Fu);
        p += 2;
        return true;
    }
    if ((b0 & 0xF0u) == 0xE0u && p[1] && p[2]) {
        cp = ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12) |
             ((static_cast<uint32_t>(static_cast<uint8_t>(p[1]) & 0x3Fu)) << 6) |
             (static_cast<uint8_t>(p[2]) & 0x3Fu);
        p += 3;
        return true;
    }
    if ((b0 & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
        cp = ((static_cast<uint32_t>(b0 & 0x07u)) << 18) |
             ((static_cast<uint32_t>(static_cast<uint8_t>(p[1]) & 0x3Fu)) << 12) |
             ((static_cast<uint32_t>(static_cast<uint8_t>(p[2]) & 0x3Fu)) << 6) |
             (static_cast<uint8_t>(p[3]) & 0x3Fu);
        p += 4;
        return true;
    }
    cp = '?';
    ++p;
    return true;
}

void verify_all_non_ascii_glyphs_exist(const char* s, const char* context) {
    const char* p = s;
    uint32_t cp = 0;
    while (decode_next_utf8(p, cp)) {
        if (cp >= 0x80u) {
            if (ddp2::find_cjk_glyph(cp) == nullptr) {
                std::cerr << "[FAIL] Missing CJK glyph U+" << std::hex << cp << std::dec
                          << " in " << context << " (\"" << s << "\")\n";
                ++g_failures;
            }
        }
    }
}

void test_i18n_and_zero_missing_cjk_glyphs() {
    // Region auto-detection across all 6 ROM regions
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::World)    == ddp2::UiLanguage::English);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::Japan)    == ddp2::UiLanguage::Japanese);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::Korea)    == ddp2::UiLanguage::Korean);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::Taiwan)   == ddp2::UiLanguage::TradChinese);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::HongKong) == ddp2::UiLanguage::TradChinese);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Auto, ddp2::GameRegion::China)    == ddp2::UiLanguage::SimpChinese);
    EXPECT(ddp2::resolve_ui_language(ddp2::UiLanguage::Korean, ddp2::GameRegion::World)  == ddp2::UiLanguage::Korean);

    const std::array<ddp2::UiLanguage, 5> langs = {
        ddp2::UiLanguage::English,
        ddp2::UiLanguage::Japanese,
        ddp2::UiLanguage::Korean,
        ddp2::UiLanguage::TradChinese,
        ddp2::UiLanguage::SimpChinese,
    };

    for (auto lang : langs) {
        verify_all_non_ascii_glyphs_exist(ddp2::ui_language_name(lang), "ui_language_name");
        for (uint16_t id = 0; id < static_cast<uint16_t>(ddp2::StrId::Count); ++id) {
            const char* text = ddp2::tr(static_cast<ddp2::StrId>(id), lang);
            EXPECT(text != nullptr && text[0] != '\0');
            verify_all_non_ascii_glyphs_exist(text, "i18n::tr");
        }
    }

    for (const auto& t : ddp2::soundtrack_catalog()) {
        verify_all_non_ascii_glyphs_exist(t.title_jp, "soundtrack.title_jp");
    }

    // Verify UTF-8 draw_text_argb renders pixels for Japanese / Korean / Chinese strings
    std::vector<uint32_t> fb(256 * 64, 0xFF000000u);
    const std::string sample_jp = ddp2::tr(ddp2::StrId::LblDifficulty, ddp2::UiLanguage::Japanese);
    const std::string sample_kr = ddp2::tr(ddp2::StrId::LblDifficulty, ddp2::UiLanguage::Korean);
    const std::string sample_tc = ddp2::tr(ddp2::StrId::LblDifficulty, ddp2::UiLanguage::TradChinese);
    EXPECT(ddp2::measure_text_argb(sample_jp, 1) > 0);
    EXPECT(ddp2::measure_text_argb(sample_kr, 1) > 0);
    EXPECT(ddp2::measure_text_argb(sample_tc, 1) > 0);

    ddp2::draw_text_argb(fb.data(), 256, 64, 4, 4, sample_jp, 0xFFFFFFFFu, 1);
    ddp2::draw_text_argb(fb.data(), 256, 64, 4, 24, sample_kr, 0xFFFFFFFFu, 1);
    ddp2::draw_text_argb(fb.data(), 256, 64, 4, 44, sample_tc, 0xFFFFFFFFu, 1);

    int lit_pixels = 0;
    for (uint32_t px : fb) {
        if (px == 0xFFFFFFFFu) ++lit_pixels;
    }
    EXPECT(lit_pixels > 100);
}

// ============================================================================
// 6. Multithreaded HD Filters + SharpBilinear Determinism
// ============================================================================
void test_multithreaded_hd_filters_and_sharp_bilinear() {
    constexpr int W = 64;
    constexpr int H = 48;
    std::vector<uint32_t> src(W * H);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const uint8_t r = static_cast<uint8_t>((x * 4) & 0xFF);
            const uint8_t g = static_cast<uint8_t>((y * 5) & 0xFF);
            const uint8_t b = static_cast<uint8_t>(((x ^ y) * 7) & 0xFF);
            src[static_cast<size_t>(y * W + x)] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }

    const std::array<ddp2::GraphicsFilter, 5> filters = {
        ddp2::GraphicsFilter::SharpPixel,
        ddp2::GraphicsFilter::SharpBilinear,
        ddp2::GraphicsFilter::Scale2x,
        ddp2::GraphicsFilter::XbrLite2x,
        ddp2::GraphicsFilter::CrtPhosphor,
    };

    for (auto f : filters) {
        std::vector<uint32_t> dst1((W * 2) * (H * 2), 0u);
        std::vector<uint32_t> dst2((W * 2) * (H * 2), 0u);
        ddp2::apply_graphics_filter_2x(f, src.data(), W, H, dst1.data());
        ddp2::apply_graphics_filter_2x(f, src.data(), W, H, dst2.data());
        EXPECT(dst1 == dst2);
        // Verify non-empty output
        EXPECT(dst1[0] != 0u);
        EXPECT(dst1.back() != 0u);
    }
}

// ============================================================================
// 7. v1.2 Config Persistence, 7 About Pages & 7 Pause Tabs Render Smoke Test
// ============================================================================
void test_v12_config_persistence_and_ui_smoke() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m7_config.ini";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    ddp2::LauncherConfig cfg;
    cfg.difficulty = ddp2::GameDifficulty::VeryHard;
    cfg.difficulty_mode = ddp2::DifficultyMode::Combined;
    cfg.starting_lives = 5;
    cfg.extend_mode = ddp2::ExtendMode::Every50M;
    cfg.unlock_stage7_tlb = true;
    cfg.tate_rotation = ddp2::TateRotation::Cw90;
    cfg.language = ddp2::UiLanguage::Japanese;
    cfg.gfx_filter = ddp2::GraphicsFilter::SharpBilinear;
    EXPECT(ddp2::save_launcher_config(tmp, cfg));

    ddp2::LauncherConfig loaded;
    EXPECT(ddp2::load_launcher_config(tmp, loaded));
    EXPECT(loaded.difficulty == ddp2::GameDifficulty::VeryHard);
    EXPECT(loaded.difficulty_mode == ddp2::DifficultyMode::Combined);
    EXPECT(loaded.starting_lives == 5);
    EXPECT(loaded.extend_mode == ddp2::ExtendMode::Every50M);
    EXPECT(loaded.unlock_stage7_tlb == true);
    EXPECT(loaded.tate_rotation == ddp2::TateRotation::Cw90);
    EXPECT(loaded.language == ddp2::UiLanguage::Japanese);
    EXPECT(loaded.gfx_filter == ddp2::GraphicsFilter::SharpBilinear);

    std::filesystem::remove(tmp, ec);

    // Smoke-render all About This Game pages (8 in v1.2, expanded to 10 in v1.3)
    EXPECT(ddp2::ui::kAboutPageCount >= 8);
    std::vector<uint32_t> about_buf(860 * 540, 0xFF000000u);
    for (int p = 0; p < ddp2::ui::kAboutPageCount; ++p) {
        ddp2::ui::render_about_game_panel(about_buf.data(), 860, 540, 24, 112, 812, 376, p);
    }

    // Smoke-render all 7 Pause Menu tabs in Japanese & Korean
    EXPECT(ddp2::ui::kPauseTabCount == 7);
    std::vector<uint32_t> pause_buf(ddp2::ui::kPauseCanvasW * ddp2::ui::kPauseCanvasH, 0u);
    ddp2::LocalScoreboard sb;
    ddp2::ScoreboardEntry se;
    se.score = 98765432ull;
    se.stage_reached = 6;
    se.cleared_1cc = true;
    se.difficulty = ddp2::GameDifficulty::Hard;
    se.date_str = "2026-12-11";
    sb.record_run(se);

    ddp2::ui::PauseMenuView pv{};
    pv.scoreboard = &sb;
    pv.difficulty = ddp2::GameDifficulty::Hard;
    pv.starting_lives = 4;
    pv.extend_mode = ddp2::ExtendMode::At20M;
    pv.unlock_stage7_tlb = true;
    pv.tate_rotation = ddp2::TateRotation::Cw90;
    pv.gfx_filter = ddp2::GraphicsFilter::SharpBilinear;
    pv.resolved_lang = ddp2::UiLanguage::Japanese;
    for (int tab = 0; tab < ddp2::ui::kPauseTabCount; ++tab) {
        pv.active_tab = tab;
        ddp2::ui::render_pause_menu_v2(pause_buf.data(), pv);
    }
    EXPECT(pause_buf[100] != 0u);
}

// ============================================================================
// 8. Boss Vitality Meter Stability During Energy Blast & Phase Transitions
// ============================================================================
void test_boss_vitality_energy_blast_and_phase_transition() {
    auto write_be16 = [](std::array<uint8_t, 0x20000>& ram, uint32_t off, uint16_t v) {
        ram[off] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        ram[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto write_be32 = [](std::array<uint8_t, 0x20000>& ram, uint32_t off, uint32_t v) {
        ram[off] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        ram[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        ram[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        ram[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };

    const auto map = ddp2::default_ddp2_ram_map(ddp2::GameVersion::V102);
    std::array<uint8_t, 0x20000> ram{};
    write_be16(ram, map.player_active_off, 1u);
    write_be32(ram, map.score_off, 0x05000000u); // 5,000,000 BCD
    ram[map.power_off] = 3u;                     // LV 4 MAX
    ram[map.lives_off] = 2u;                     // 2 reserve lives
    ram[map.stage_off] = 1u;                     // Stage 2 (0-based 1)
    write_be16(ram, map.boss_active_off, 1u);

    // Stage Boss Core at 0x80EFE2 (off 0xEFE2) + 2 destructible parts at 0xF100, 0xF200
    write_be32(ram, map.boss_ptr_table_off + 0u, 0x0080EFE2u);
    write_be32(ram, map.boss_ptr_table_off + 4u, 0x0080F100u);
    write_be32(ram, map.boss_ptr_table_off + 8u, 0x0080F200u);
    write_be16(ram, 0xEFE2u, 0x0004u);
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 150000u);
    write_be16(ram, 0xF100u, 0x0004u);
    write_be32(ram, 0xF100u + map.entity_hp_field, 70000u);
    write_be16(ram, 0xF200u, 0x0004u);
    write_be32(ram, 0xF200u + map.entity_hp_field, 50000u);

    ddp2::Ddp2TelemetryTracker tracker;
    tracker.init(map, {});
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().in_game);
    EXPECT(tracker.telemetry().power_level == 4);
    EXPECT(tracker.telemetry().boss_active);
    EXPECT(tracker.telemetry().boss_is_stage_boss);
    EXPECT(tracker.telemetry().boss_phase == 1);
    EXPECT(tracker.telemetry().boss_hp == 150000);
    EXPECT(tracker.telemetry().boss_max_hp == 150000);
    EXPECT(tracker.telemetry().boss_hp_pct == 100);

    // 1. Simulate full Energy Blast (Hyper Laser) while boss is at 60% (90,000/150,000):
    //    player_active_off (0x812602) drops to 0, power_off temporarily reads 0, boss flags drop to 0,
    //    and boss HP is unreadable for 40 frames (~0.7s).
    //    Power-Up MUST stay LV4 (not empty!), in_game MUST stay true, Boss bar MUST hold 60% (not 0%!)
    //    and MUST NOT falsely reset to 100% when Energy Blast ends at 60,000 HP (40%)!
    write_be16(ram, map.player_active_off, 0u);
    ram[map.power_off] = 0u;
    write_be16(ram, 0xEFE2u, 0x0000u);
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 90000u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().in_game);
    EXPECT(tracker.telemetry().power_level == 4);
    EXPECT(tracker.telemetry().boss_hp_pct == 60);

    // Boss HP temporarily unreadable (0) for 40 frames mid-Energy Blast while boss is still healthy (60%)
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 0u);
    for (int f = 0; f < 40; ++f) {
        tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
        EXPECT(tracker.telemetry().in_game);
        EXPECT(tracker.telemetry().power_level == 4);
        EXPECT(tracker.telemetry().boss_active);
        EXPECT(tracker.telemetry().boss_hp_pct == 60);
    }

    // Energy Blast ends: player_active returns to 1, boss resumes at 60,000 HP -> MUST be 40% Phase 1!
    write_be16(ram, map.player_active_off, 1u);
    ram[map.power_off] = 3u;
    write_be16(ram, 0xEFE2u, 0x0004u);
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 60000u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().boss_active);
    EXPECT(tracker.telemetry().boss_phase == 1);
    EXPECT(tracker.telemetry().boss_max_hp == 150000);
    EXPECT(tracker.telemetry().boss_hp == 60000);
    EXPECT(tracker.telemetry().boss_hp_pct == 40);

    // 2. Simulate Player Death & Respawn mid-boss (0x812602 == 0 for 150 frames):
    //    in_game stays true, Power-Up holds until respawn, Boss Peak HP stays 150,000!
    write_be16(ram, map.player_active_off, 0u);
    ram[map.power_off] = 0u;
    for (int f = 0; f < 150; ++f) {
        tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
        EXPECT(tracker.telemetry().in_game);
        EXPECT(tracker.telemetry().power_level == 4);
        EXPECT(tracker.telemetry().boss_max_hp == 150000);
    }
    // Player respawns: 0x812602 returns to 1 with authentic arcade post-death LV1 (raw=0)
    write_be16(ram, map.player_active_off, 1u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().in_game);
    EXPECT(tracker.telemetry().power_level == 1);
    EXPECT(tracker.telemetry().boss_max_hp == 150000);
    EXPECT(tracker.telemetry().boss_hp_pct == 40);

    // 3. Genuine Phase 1 -> Phase 2 transition:
    //    First boss drains down near death (15,000 / 150,000 = 10%), then core HP hits -10 for 15 frames
    //    (frames 1..12 hold 10%, frames 13..15 enter 0% Phase Transition — NEVER jumping to parts HP!),
    //    then Phase 2 refills to 180,000 -> boss_phase == 2, 100%!
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 15000u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().boss_hp_pct == 10);

    write_be32(ram, 0xEFE2u + map.entity_hp_field, static_cast<uint32_t>(-10));
    for (int f = 1; f <= 15; ++f) {
        tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
        EXPECT(tracker.telemetry().boss_active);
        if (f < 2) {
            EXPECT(tracker.telemetry().boss_hp == 15000);
            EXPECT(tracker.telemetry().boss_hp_pct == 10);
        } else {
            EXPECT(tracker.telemetry().boss_hp == 0);
            EXPECT(tracker.telemetry().boss_hp_pct == 0);
        }
    }

    // Phase 2 begins: boss core refills to 180,000 HP
    write_be32(ram, 0xEFE2u + map.entity_hp_field, 180000u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(tracker.telemetry().boss_active);
    EXPECT(tracker.telemetry().boss_phase == 2);
    EXPECT(tracker.telemetry().boss_hp == 180000);
    EXPECT(tracker.telemetry().boss_max_hp == 180000);
    EXPECT(tracker.telemetry().boss_hp_pct == 100);

    // 4. True Boss Death: 0x815A68 clears to 0 and core HP <= 0
    write_be16(ram, map.boss_active_off, 0u);
    write_be32(ram, 0xEFE2u + map.entity_hp_field, static_cast<uint32_t>(-36));
    write_be32(ram, 0xF100u + map.entity_hp_field, static_cast<uint32_t>(-49));
    write_be32(ram, 0xF200u + map.entity_hp_field, static_cast<uint32_t>(-82));
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(!tracker.telemetry().boss_active);
    EXPECT(tracker.telemetry().boss_hp == 0);

    // 5. True Reset / Return to Title Screen (player_active == 0 and score cleared to 0)
    write_be16(ram, map.player_active_off, 0u);
    write_be32(ram, map.score_off, 0u);
    tracker.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
    EXPECT(!tracker.telemetry().in_game);

    // 6. Real Energy Style snapshot verification (0x812602 == 0, 0x815A6E == 0x0101,
    //    power=4 -> LV5 MAX (0..4 = 5 levels!), bombs byte=0x40 -> 0 bombs in Energy Style, score=30,292,980,
    //    stage_start_score=18,672,510, indestructible 999,988,800 HP terrain ignored!)
    std::array<uint8_t, 0x20000> eram{};
    write_be16(eram, map.player_active_off, 0x0101u);
    write_be16(eram, map.style_flag_off, 0x0000u); // Energy Style!
    eram[map.power_off] = 4u;                      // LV5 MAX (raw 0..4 -> LV 1..5!)
    eram[map.bombs_off] = 0x40u;                   // Energy Style internal 64 (NOT bombs)
    eram[map.lives_off] = 2u;                      // 2 reserve lives
    write_be32(eram, map.energy_off, 0x00001340u);
    write_be32(eram, map.score_off, 0x30292980u);
    write_be32(eram, map.stage_start_score_off, 0x18672510u);
    write_be16(eram, map.chain_off, 0x0134u);
    // Indestructible terrain entity with ~1B HP must NOT trigger boss meter
    write_be16(eram, map.entity_table_off + 7u * map.entity_stride, 0x0004u);
    write_be32(eram, map.entity_table_off + 7u * map.entity_stride + map.entity_hp_field, 999988800u);

    ddp2::Ddp2TelemetryTracker etracker;
    etracker.init(map, {});
    etracker.update_from_ram(eram, 0, 0, 59.19, true, 100.0);
    EXPECT(etracker.telemetry().in_game);
    EXPECT(etracker.telemetry().power_level == 5);
    EXPECT(etracker.telemetry().power_to_max == 0);
    EXPECT(etracker.telemetry().bombs == 0);
    EXPECT(etracker.telemetry().lives == 2);
    EXPECT(etracker.telemetry().score == 30292980ull);
    EXPECT(etracker.records().current_stage_score == 30292980ull - 18672510ull);
    EXPECT(etracker.telemetry().chain_hits == 134);
    EXPECT(!etracker.telemetry().boss_active);
}

// ============================================================================
// 9. Per-Difficulty Stage Personal Bests & Targeted Bucket Reset
// ============================================================================
void test_per_difficulty_stage_bests_and_reset() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m7_stage_bests.ini";
    std::error_code ec;
    std::filesystem::remove(tmp, ec);

    // Verify bucket key names are distinct and deterministic
    EXPECT(ddp2::stage_records_bucket_key(ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal) == "op_normal");
    EXPECT(ddp2::stage_records_bucket_key(ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Hard) == "op_hard");
    EXPECT(ddp2::stage_records_bucket_key(ddp2::DifficultyMode::RecompOverdrive, ddp2::GameDifficulty::VeryHard) == "rc_veryhard");
    EXPECT(ddp2::stage_records_bucket_key(ddp2::DifficultyMode::Combined, ddp2::GameDifficulty::Easy) == "comb_easy");

    // Save distinct PBs into 3 different difficulty buckets in the same INI file
    ddp2::Ddp2StageRecords r_norm{};
    r_norm.all_time_high_score = 12000000ull;
    r_norm.stage_best_score[0] = 2500000ull;
    r_norm.stage_best_score[1] = 4800000ull;
    EXPECT(ddp2::save_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal, r_norm));

    ddp2::Ddp2StageRecords r_hard{};
    r_hard.all_time_high_score = 25000000ull;
    r_hard.stage_best_score[0] = 6100000ull;
    r_hard.stage_best_score[1] = 9200000ull;
    EXPECT(ddp2::save_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Hard, r_hard));

    ddp2::Ddp2StageRecords r_rcvh{};
    r_rcvh.all_time_high_score = 41000000ull;
    r_rcvh.stage_best_score[0] = 8800000ull;
    EXPECT(ddp2::save_stage_records_for(tmp, ddp2::DifficultyMode::RecompOverdrive, ddp2::GameDifficulty::VeryHard, r_rcvh));

    // Reload each bucket and verify strict isolation
    ddp2::Ddp2StageRecords out{};
    EXPECT(ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal, out));
    EXPECT(out.all_time_high_score == 12000000ull);
    EXPECT(out.stage_best_score[0] == 2500000ull);
    EXPECT(out.stage_best_score[1] == 4800000ull);

    EXPECT(ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Hard, out));
    EXPECT(out.all_time_high_score == 25000000ull);
    EXPECT(out.stage_best_score[0] == 6100000ull);
    EXPECT(out.stage_best_score[1] == 9200000ull);

    EXPECT(ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::RecompOverdrive, ddp2::GameDifficulty::VeryHard, out));
    EXPECT(out.all_time_high_score == 41000000ull);
    EXPECT(out.stage_best_score[0] == 8800000ull);
    EXPECT(out.stage_best_score[1] == 0ull);

    // Reset ONLY [op_hard] -> must zero [op_hard] while preserving [op_normal] and [rc_veryhard]!
    EXPECT(ddp2::reset_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Hard));

    ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Hard, out);
    EXPECT(out.all_time_high_score == 0ull);
    EXPECT(out.stage_best_score[0] == 0ull);

    EXPECT(ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal, out));
    EXPECT(out.all_time_high_score == 12000000ull);
    EXPECT(out.stage_best_score[0] == 2500000ull);

    EXPECT(ddp2::load_stage_records_for(tmp, ddp2::DifficultyMode::RecompOverdrive, ddp2::GameDifficulty::VeryHard, out));
    EXPECT(out.all_time_high_score == 41000000ull);
    EXPECT(out.stage_best_score[0] == 8800000ull);

    // Verify Ddp2TelemetryTracker live bucket switching & reset_current_records()
    const auto map = ddp2::default_ddp2_ram_map(ddp2::GameVersion::V102);
    ddp2::Ddp2TelemetryTracker tracker;
    tracker.init(map, tmp, ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal);
    EXPECT(tracker.records().stage_best_score[0] == 2500000ull);

    tracker.set_difficulty_bucket(ddp2::DifficultyMode::RecompOverdrive, ddp2::GameDifficulty::VeryHard);
    EXPECT(tracker.records().stage_best_score[0] == 8800000ull);

    tracker.reset_current_records();
    EXPECT(tracker.records().stage_best_score[0] == 0ull);
    EXPECT(tracker.records().all_time_high_score == 0ull);

    // [op_normal] MUST still remain untouched!
    tracker.set_difficulty_bucket(ddp2::DifficultyMode::ArcadeOperator, ddp2::GameDifficulty::Normal);
    EXPECT(tracker.records().stage_best_score[0] == 2500000ull);

    std::filesystem::remove(tmp, ec);
}

void test_live_lives_decrement_and_boss_subparts_milking() {
    const auto map = ddp2::default_ddp2_ram_map(ddp2::GameVersion::V102);
    EXPECT(map.lives_off == 0x15A74u);

    ddp2::Ddp2TelemetryTracker tracker;
    tracker.init(map, {});

    std::array<uint8_t, 0x20000> ram{};
    auto wr16 = [&](uint32_t off, uint16_t v) {
        ram[off]     = static_cast<uint8_t>((v >> 8) & 0xFFu);
        ram[off + 1] = static_cast<uint8_t>(v & 0xFFu);
    };
    auto wr32 = [&](uint32_t off, uint32_t v) {
        ram[off]     = static_cast<uint8_t>((v >> 24) & 0xFFu);
        ram[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        ram[off + 2] = static_cast<uint8_t>((v >>  8) & 0xFFu);
        ram[off + 3] = static_cast<uint8_t>(v & 0xFFu);
    };

    // Active gameplay, static initial reserve 0x815A72 = 2, live reserve 0x815A74 = 2
    wr16(map.player_active_off, 0x0101u);
    ram[0x15A72u] = 2u;
    ram[0x15A74u] = 2u;
    tracker.update_from_ram(ram, 10, 4, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().in_game);
    EXPECT(tracker.telemetry().lives == 2); // 3 total ships

    // Player dies once -> 0x815A72 stays 2, 0x815A74 drops to 1
    ram[0x15A74u] = 1u;
    tracker.update_from_ram(ram, 10, 4, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().lives == 1); // 2 total ships

    // Player dies again -> 0x815A74 drops to 0 (LAST LIFE!)
    ram[0x15A74u] = 0u;
    tracker.update_from_ram(ram, 10, 4, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().lives == 0); // 1 total ship

    // Stage Boss with Core (150,000 HP) + 2 Destructible Wings (50,000 HP each)
    const uint32_t core_off  = 0x0EFE2u;
    const uint32_t wing1_off = 0x0EFE2u + 0x192u;
    const uint32_t wing2_off = 0x0EFE2u + 2u * 0x192u;
    wr16(map.boss_active_off, 1u);
    wr32(map.boss_ptr_table_off + 0u, 0x800000u + core_off);
    wr32(map.boss_ptr_table_off + 4u, 0x800000u + wing1_off);
    wr32(map.boss_ptr_table_off + 8u, 0x800000u + wing2_off);
    wr16(core_off,  4u); wr32(core_off  + map.entity_hp_field, 150000u);
    wr16(wing1_off, 4u); wr32(wing1_off + map.entity_hp_field,  50000u);
    wr16(wing2_off, 4u); wr32(wing2_off + map.entity_hp_field,  50000u);

    tracker.update_from_ram(ram, 40, 8, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().boss_active);
    EXPECT(tracker.telemetry().boss_hp_pct == 100);
    EXPECT(tracker.telemetry().boss_parts_alive == 2);
    EXPECT(tracker.telemetry().boss_parts_pct == 100);

    // Player milks wing 1 down to 0 HP (Core still 100%)
    wr32(wing1_off + map.entity_hp_field, static_cast<uint32_t>(-10));
    tracker.update_from_ram(ram, 40, 8, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().boss_hp_pct == 100);
    EXPECT(tracker.telemetry().boss_parts_alive == 1);
    EXPECT(tracker.telemetry().boss_parts_pct == 50);

    // Player destroys Core directly from 50% HP (even while wing 2 is still alive!) -> MUST hit 0% within 2 frames!
    wr32(core_off + map.entity_hp_field, 75000u);
    tracker.update_from_ram(ram, 40, 8, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().boss_hp_pct == 50);

    wr32(core_off + map.entity_hp_field, static_cast<uint32_t>(-36));
    tracker.update_from_ram(ram, 40, 8, 59.2, true, 100.0);
    tracker.update_from_ram(ram, 40, 8, 59.2, true, 100.0);
    EXPECT(tracker.telemetry().boss_hp == 0);
    EXPECT(tracker.telemetry().boss_hp_pct == 0);
    EXPECT(tracker.telemetry().boss_parts_pct == 0);
}

} // namespace

int main() {
    test_stage_scoring_ladder_transitions();
    test_gameplay_rules_difficulty_lives_extends_tlb();
    test_soundtrack_catalog_and_now_playing();
    test_local_scoreboard_top10_and_persistence();
    test_i18n_and_zero_missing_cjk_glyphs();
    test_multithreaded_hd_filters_and_sharp_bilinear();
    test_v12_config_persistence_and_ui_smoke();
    test_boss_vitality_energy_blast_and_phase_transition();
    test_per_difficulty_stage_bests_and_reset();
    test_live_lives_decrement_and_boss_subparts_milking();

    if (g_failures == 0) {
        std::cout << "[PASS] All Milestone 7 (v1.2) tests passed!\n";
        return 0;
    }
    std::cerr << "[FAIL] Milestone 7 (v1.2) tests had " << g_failures << " failure(s).\n";
    return 1;
}
