#include "ddp2/about_ui.h"
#include "ddp2/arrange_audio.h"
#include "ddp2/cjk_glyphs.h"
#include "ddp2/cjk_hi_font.h"
#include "ddp2/ddp2_gadgets.h"
#include "ddp2/gadget_ui.h"
#include "ddp2/i18n.h"
#include "ddp2/launcher_config.h"
#include "ddp2/pause_ui.h"
#include "ddp2/practice.h"
#include "ddp2/qol.h"
#include "ddp2/scoreboard.h"
#include "ddp2/ui_theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace {

using namespace ddp2;

int g_failures = 0;

#define EXPECT(cond)                                                                      \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "[FAIL] test_milestone8.cpp:%d: %s\n", __LINE__, #cond); \
            ++g_failures;                                                                 \
        }                                                                                 \
    } while (0)

void wr_be16(std::array<uint8_t, 0x20000>& ram, uint32_t off, uint16_t v) {
    ram[off & 0x1FFFFu] = static_cast<uint8_t>(v >> 8);
    ram[(off + 1u) & 0x1FFFFu] = static_cast<uint8_t>(v & 0xFFu);
}

void wr_be32(std::array<uint8_t, 0x20000>& ram, uint32_t off, uint32_t v) {
    ram[off & 0x1FFFFu] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    ram[(off + 1u) & 0x1FFFFu] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    ram[(off + 2u) & 0x1FFFFu] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    ram[(off + 3u) & 0x1FFFFu] = static_cast<uint8_t>(v & 0xFFu);
}

void wr_le16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFFu));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
}

void wr_le32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFFu));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFu));
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFu));
}

void check_all_utf8_glyphs_present(const char* s, const char* context) {
    if (!s) return;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p) {
        uint32_t cp = 0;
        if (*p < 0x80u) {
            ++p;
            continue;
        } else if ((*p & 0xE0u) == 0xC0u && p[1]) {
            cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu);
            p += 2;
        } else if ((*p & 0xF0u) == 0xE0u && p[1] && p[2]) {
            cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu);
            p += 3;
        } else if ((*p & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
            cp = ((p[0] & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
            p += 4;
        } else {
            ++p;
            continue;
        }
        if (!find_cjk_glyph(cp)) {
            std::fprintf(stderr, "[FAIL] Missing CJK glyph U+%04X in %s (text='%s')\n", cp, context, s);
            ++g_failures;
        }
    }
}

void test_cross_version_ram_autocalibration() {
    // 1. Verify hardware-calibrated built-in V1.01 & V1.00 RAM maps (identical layout, verified from live savestates!)
    for (GameVersion ver : { GameVersion::V101, GameVersion::V100 }) {
        const Ddp2RamMap vm = default_ddp2_ram_map(ver);
        EXPECT(vm.calibrated && !vm.needs_runtime_calibration);
        EXPECT(vm.p1_block_verified && vm.weapon_block_verified && vm.entity_table_verified && vm.operator_nvram_verified);
        EXPECT(vm.energy_off == 0x15922u);
        EXPECT(vm.score_off == 0x1593Au);
        EXPECT(vm.chain_off == 0x1594Eu);
        EXPECT(vm.boss_active_off == 0x1596Au);
        EXPECT(vm.player_active_off == 0x15970u);
        EXPECT(vm.lives_off == 0x15976u);
        EXPECT(vm.stage_start_score_off == 0x15980u);
        EXPECT(vm.style_flag_off == 0x125FEu);
        EXPECT(vm.power_off == 0x12609u);
        EXPECT(vm.bombs_off == 0x1260Du);
        EXPECT(vm.entity_table_off == 0x0EFE0u);
        EXPECT(vm.boss_ptr_table_off == 0x16394u);
        EXPECT(vm.operator_base_off == 0x03800u && vm.operator_diff_off == 0x03807u);

        // Regression test for CFIGHTER.C:222 ((UINT)IDTYPE < MAX_FIGTYPE):
        // Setting starting_lives = 5 in Death Label MUST NOT touch lives_off - 2 (IDTYPE = 2)!
        hw::PgmMachine mach;
        for (uint32_t i = 0; i < 6u; ++i) mach.bus_write8(0x803800u + i, 0x01u);
        mach.bus_write8(0x803806u, 0x00u);
        mach.bus_write8(0x803807u, 0x01u);
        mach.bus_write8(0x803808u, 0x03u);
        mach.bus_write8(0x800000u + vm.lives_off - 2u, 2u); // Fighter IDTYPE = 2 (Type-C)
        mach.bus_write8(0x800000u + vm.lives_off, 2u);      // Default 2 reserve lives

        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::DeathLabel;
        cfg.difficulty = GameDifficulty::VeryHard;
        cfg.starting_lives = 5;

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.score = 0ull;
        tel.stage = 1;
        tel.lives = 2;

        eng.tick(mach, tel, vm, cfg);
        EXPECT(mach.main_ram()[0x03807u] == 3u);            // Operator Hardest
        EXPECT(mach.main_ram()[0x03808u] == 5u);            // Operator Starting Lives = 5
        EXPECT(mach.main_ram()[vm.lives_off] == 4u);        // 4 live reserve ships
        EXPECT(mach.main_ram()[vm.lives_off - 2u] == 2u);   // Fighter IDTYPE untouched (must stay < 3!)
    }

    // 2. Test fallback runtime auto-calibrator on hypothetical shifted RAM layouts!
    struct Case {
        GameVersion ver;
        uint32_t p1_base;
        uint32_t wpn_base;
        uint32_t nv_base;
        uint32_t ent_base;
        uint32_t boss_tbl;
    };
    const Case cases[2] = {
        { GameVersion::V101, 0x15D60u, 0x12480u, 0x03920u, 0x0F3E2u, 0x16896u },
        { GameVersion::V100, 0x15500u, 0x12820u, 0x03780u, 0x0ECE2u, 0x16196u },
    };

    for (const auto& c : cases) {
        Ddp2RamMap m{};
        m.calibrated = true;
        m.needs_runtime_calibration = true;
        m.score_bcd = true;
        m.energy_32bit = true;
        m.energy_max = 0x10000u;
        m.chain_bcd = true;
        m.entity_stride = 0x192u;
        m.entity_count = 16u;
        m.entity_hp_field = 0xC6u;
        m.midboss_hp_threshold = 8000;
        m.operator_base_off = 0x03800u;

        std::array<uint8_t, 0x20000> ram{};
        // Populate Operator NVRAM signature
        for (uint32_t i = 0; i < 6u; ++i) ram[c.nv_base + i] = 0x01u;
        ram[c.nv_base + 6u] = 0x00u;
        ram[c.nv_base + 7u] = 0x02u; // Hard
        ram[c.nv_base + 8u] = 0x03u; // 3 Lives

        // Populate shifted Player Block signature
        wr_be32(ram, c.p1_base + 0x00u, 0x8000u);     // 50% energy
        wr_be32(ram, c.p1_base + 0x10u, 0x40000000u); // Fixed-point invariant
        wr_be32(ram, c.p1_base + 0x18u, 0x01234560u); // 1,234,560 BCD score
        wr_be16(ram, c.p1_base + 0x2Cu, 0x0085u);     // 85 HIT chain
        wr_be16(ram, c.p1_base + 0x46u, 0xFFFFu);     // Sentinel
        wr_be16(ram, c.p1_base + 0x48u, 0x0001u);     // Stage boss active
        wr_be16(ram, c.p1_base + 0x4Eu, 0x0101u);     // Player active
        ram[c.p1_base + 0x54u] = 4u;                  // 4 reserve lives (5 total ships)
        wr_be32(ram, c.p1_base + 0x5Eu, 0x00500000u); // Stage start 500,000 BCD

        // Populate shifted Weapon/Style Block signature (with Dual-Vtable + b1 != b2: 3 current bombs, 5 max bombs!
        // Intentionally omit 0x012C on V100 to verify Dual-Vtable calibration even without 0x012C!)
        wr_be16(ram, c.wpn_base + 0x02u, 0x0001u); // Bomb Style
        wr_be16(ram, c.wpn_base + 0x08u, (c.ver == GameVersion::V101) ? 0x012Cu : 0x0000u);
        wr_be16(ram, c.wpn_base + 0x0Au, 0x0002u); // Power LV 3 (raw 2)
        wr_be16(ram, c.wpn_base + 0x0Cu, 0x0000u);
        wr_be16(ram, c.wpn_base + 0x0Eu, 0x0003u); // 3 Current Bombs
        wr_be16(ram, c.wpn_base + 0x10u, 0x0005u); // 5 Max Bombs (b1 != b2!)
        wr_be32(ram, c.wpn_base + 0x12u, 0x0015031Eu);
        wr_be32(ram, c.wpn_base + 0x16u, 0x001513B0u);
        wr_be32(ram, c.wpn_base + 0x1Au, 0x00153CE0u);
        wr_be32(ram, c.wpn_base + 0x1Eu, 0x0015357Au);
        wr_be32(ram, c.wpn_base + 0x22u, 0x00153888u);
        wr_be32(ram, c.wpn_base + 0x26u, 0x00153BA6u);
        wr_be16(ram, c.wpn_base + 0x2Au, 0x0001u);     // Style copy
        wr_be32(ram, c.wpn_base + 0x2Cu, 0x008096F6u); // Companion RAM ptr
        for (uint32_t k = 0; k < 7u; ++k) {
            wr_be32(ram, c.wpn_base + 0x38u + k * 4u, 0x00155E78u + k * 0x100u);
        }

        // Decoy random 0x012C with 0 bombs + decoy popcorn-enemy list (0x16572 with HP=3200) BEFORE boss spawns!
        wr_be16(ram, 0x08002u, 0x0001u);
        wr_be16(ram, 0x08008u, 0x012Cu);
        const uint32_t decoy_tbl = 0x16572u;
        for (uint32_t i = 0; i < 3u; ++i) {
            const uint32_t eoff = 0x0D000u + i * 0x192u;
            wr_be32(ram, decoy_tbl + i * 4u, 0x800000u + eoff);
            wr_be16(ram, eoff, 0x0001u);
            wr_be32(ram, eoff + 0xC6u, 3200u);
        }

        // First frame BEFORE boss spawns (stage_boss_flag = 0) -> must NOT lock onto decoy list OR guess entity_table_off!
        wr_be16(ram, c.p1_base + 0x48u, 0x0000u);
        Ddp2TelemetryTracker trk;
        trk.init(m, {}, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, GameMode::Arcade);
        trk.update_from_ram(ram, 48, 8, 59.19, true, 99.9);
        EXPECT(trk.ram_map().p1_block_verified);
        EXPECT(trk.ram_map().weapon_block_verified);
        EXPECT(!trk.ram_map().entity_table_verified); // Must stay unverified until real boss spawns (prevents CFIGHTER.C crash!)
        EXPECT(trk.ram_map().entity_table_off == 0u);
        EXPECT(trk.ram_map().boss_ptr_table_off == 0u);
        EXPECT(trk.telemetry().power_level == 3);
        EXPECT(trk.telemetry().bombs == 3);
        EXPECT(!trk.telemetry().is_energy_style);
        EXPECT(trk.telemetry().energy_pct == 0); // Bomb Style suppresses Energy gauge (zero flickering!)
        EXPECT(!trk.telemetry().boss_active);

        // Verify Death Label rules do NOT corrupt unverified memory before entity_table_verified locks
        {
            hw::PgmMachine safe_mach;
            for (uint32_t i = 0; i < 0x100u; ++i) safe_mach.bus_write8(0x80EFE2u + i, 0x5Au);
            Ddp2GameplayRulesEngine safe_eng;
            safe_eng.reset();
            GameplayRuleConfig dl_cfg{};
            dl_cfg.game_mode = GameMode::DeathLabel;
            dl_cfg.difficulty = GameDifficulty::VeryHard;
            safe_eng.tick(safe_mach, trk.telemetry(), trk.ram_map(), dl_cfg);
            EXPECT(safe_mach.main_ram()[0x0EFE2u + 0xC6u] == 0x5Au); // Untouched!
        }

        // Now spawn real Stage Boss (Core + 2 Sub-parts) and raise stage_boss_flag!
        wr_be16(ram, c.p1_base + 0x48u, 0x0001u);
        for (uint32_t i = 0; i < 3u; ++i) {
            const uint32_t eoff = c.ent_base + i * 0x192u;
            wr_be32(ram, c.boss_tbl + i * 4u, 0x800000u + eoff);
            wr_be16(ram, eoff, 0x0001u); // active flags
            wr_be32(ram, eoff + 0xC6u, (i == 0u) ? 50000u : 12000u);
        }
        trk.update_from_ram(ram, 48, 8, 59.19, true, 99.9);

        const auto& tel = trk.telemetry();
        const auto& lm  = trk.ram_map();
        EXPECT(lm.auto_calibrated);
        EXPECT(lm.entity_table_verified);
        EXPECT(lm.operator_nvram_verified);
        EXPECT(lm.operator_base_off == c.nv_base);
        EXPECT(lm.operator_diff_off == c.nv_base + 7u);
        EXPECT(lm.boss_ptr_table_off == c.boss_tbl);
        EXPECT(tel.in_game);
        EXPECT(tel.score == 1234560ull);
        EXPECT(tel.power_level == 3);
        EXPECT(tel.lives == 4);
        EXPECT(tel.bombs == 3);
        EXPECT(tel.energy_pct == 0);
        EXPECT(tel.chain_hits == 85);
        EXPECT(tel.boss_active);
        EXPECT(tel.boss_is_stage_boss);
        EXPECT(tel.boss_hp == 50000);
        EXPECT(tel.boss_parts_alive == 2);
        EXPECT(tel.boss_parts_hp == 24000);

        // Transient stage_boss_flag flicker (1 -> 0 for a few frames) must NOT flip label to MIDBOSS!
        wr_be16(ram, c.p1_base + 0x48u, 0x0000u);
        trk.update_from_ram(ram, 48, 8, 59.19, true, 99.9);
        EXPECT(trk.telemetry().boss_active);
        EXPECT(trk.telemetry().boss_is_stage_boss);

        // Switch to Energy Style (style=0, bombs=0x40) -> Energy bar shows 50%, bombs=0!
        wr_be16(ram, c.wpn_base + 0x02u, 0x0000u);
        wr_be16(ram, c.wpn_base + 0x0Eu, 0x0040u);
        trk.update_from_ram(ram, 48, 8, 59.19, true, 99.9);
        EXPECT(trk.telemetry().is_energy_style);
        EXPECT(trk.telemetry().energy_pct == 50);
        EXPECT(trk.telemetry().bombs == 0);
    }

    // Verify new V1.3 default config: Fullscreen ON, M2 Sidebars OFF, Legacy HUD OFF
    {
        LauncherConfig def_cfg{};
        EXPECT(def_cfg.fullscreen == true);
        EXPECT(def_cfg.side_gadgets == false);
        EXPECT(def_cfg.show_hud == false);
    }
    std::cout << "  [PASS] Cross-version v1.01 & v1.00 shifted RAM auto-calibration (Dual-Vtable Weapon, Safe Death Label, Bomb/Energy Isolation)\n";
}

void test_arrange_black_death_label_rules() {
    hw::PgmMachine mach;
    const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);

    // Initialize Operator NVRAM block
    for (uint32_t i = 0; i < 6u; ++i) mach.bus_write8(0x803800u + i, 0x01u);
    mach.bus_write8(0x803806u, 0x00u);
    mach.bus_write8(0x803807u, 0x01u); // Normal
    mach.bus_write8(0x803808u, 0x03u);

    // ---- 1. ARRANGE MODE ----
    {
        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::Arrange;
        cfg.difficulty = GameDifficulty::Normal;
        cfg.extend_mode = ExtendMode::Off; // Should activate built-in 20M/60M/120M/200M extends!

        mach.bus_write8(0x800000u + map.power_off, 0u); // Start at raw LV1
        mach.bus_write8(0x800000u + map.lives_off, 2u);
        mach.bus_write16(0x800000u + map.style_flag_off, 1u); // Bomb Style
        mach.bus_write8(0x800000u + map.bombs_off, 2u);
        mach.bus_write32(0x800000u + map.energy_off, 0x2000u);

        // Spawn a boss entity with 10,000 HP
        mach.bus_write16(0x800000u + map.entity_table_off, 1u);
        mach.bus_write32(0x800000u + map.entity_table_off + map.entity_hp_field, 10000u);

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.score = 1000ull;
        tel.stage = 1;
        tel.lives = 2;

        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.main_ram()[map.power_off] == 4u); // LV5 MAX on fresh run!
        const int32_t scaled_boss = static_cast<int32_t>(mach.bus_read32(0x800000u + map.entity_table_off + map.entity_hp_field));
        EXPECT(scaled_boss == 14000); // +40% Boss HP!

        // Energy 2.0x boost: game adds +0x1000 -> Arrange doubles to +0x2000 -> 0x4000
        mach.bus_write32(0x800000u + map.energy_off, 0x3000u);
        // Simulate respawn (lives 2 -> 1, power dropped to 0 -> stays MAX LV5 raw 4 & restores MAX 5 bombs!)
        mach.bus_write8(0x800000u + map.power_off, 0u);
        tel.lives = 1;
        // Advance stage 1 -> 2
        tel.stage = 2;
        // Cross 20M -> should award built-in Arrange 1UP extend!
        tel.score = 21000000ull;

        const GameplayRuleEvent ev = eng.tick(mach, tel, map, cfg);
        EXPECT(mach.main_ram()[map.power_off] == 4u); // Permanent LV5 MAX power even after death!
        EXPECT(mach.main_ram()[map.bombs_off] == 5u); // Full MAX 5 bombs restored on death!
        EXPECT(ev.extend_awarded);
        EXPECT(mach.bus_read32(0x800000u + map.energy_off) == 0x4000u); // 2.0x energy charge!
    }

    // ---- 2. BLACK LABEL MODE ----
    {
        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::BlackLabel;
        cfg.difficulty = GameDifficulty::Normal;
        cfg.unlock_stage7_tlb = false; // Auto-forced ON in Black Label!

        mach.bus_write8(0x803807u, 1u);
        mach.bus_write16(0x800000u + map.entity_table_off, 1u);
        mach.bus_write32(0x800000u + map.entity_table_off + map.entity_hp_field, 1000u);
        mach.bus_write32(0x800000u + map.score_off, 0x10000000u); // 100M BCD

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.stage = 6;
        tel.boss_active = true;
        tel.boss_is_stage_boss = true;
        tel.score = 100000000ull;

        const GameplayRuleEvent ev = eng.tick(mach, tel, map, cfg);
        EXPECT(mach.main_ram()[0x03807u] == 2u); // Normal -> Operator Hard (2)
        EXPECT(mach.bus_read32(0x800000u + map.entity_table_off + map.entity_hp_field) == 1400u); // +40% HP on BL Normal
        EXPECT(ev.tlb_unlocked_bonus);
        EXPECT(mach.bus_read32(0x800000u + map.score_off) == 0x40000000u); // Stage 7 Hibachi unlocked!
    }

    // ---- 3. DEATH LABEL MODE ----
    {
        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::DeathLabel;
        cfg.difficulty = GameDifficulty::VeryHard;

        mach.bus_write8(0x803807u, 1u);
        mach.bus_write16(0x800000u + map.style_flag_off, 1u);
        mach.bus_write8(0x800000u + map.bombs_off, 3u);
        mach.bus_write16(0x800000u + map.entity_table_off, 1u);
        mach.bus_write32(0x800000u + map.entity_table_off + map.entity_hp_field, 1000u);

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.stage = 1;
        tel.score = 1000ull;

        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.main_ram()[0x03807u] == 3u); // ALWAYS Hardest (3)
        EXPECT(mach.main_ram()[map.bombs_off] == 1u); // Brutal 1-Bomb Death Label VeryHard start!
        EXPECT(mach.bus_read32(0x800000u + map.entity_table_off + map.entity_hp_field) == 2300u); // +130% HP on VeryHard
    }

    // ---- 4. Per-Mode Stage Record Buckets & Scoreboard Roundtrip ----
    const auto tmp = std::filesystem::temp_directory_path();
    const auto rec_path = tmp / "ddp2_test_m8_records.ini";
    const auto sb_path  = tmp / "ddp2_test_m8_scoreboard.ini";
    std::filesystem::remove(rec_path);
    std::filesystem::remove(sb_path);

    EXPECT(stage_records_bucket_key(GameMode::Arcade, DifficultyMode::ArcadeOperator, GameDifficulty::Normal) == "op_normal");
    EXPECT(stage_records_bucket_key(GameMode::Arrange, DifficultyMode::ArcadeOperator, GameDifficulty::Normal) == "arr_normal");
    EXPECT(stage_records_bucket_key(GameMode::BlackLabel, DifficultyMode::ArcadeOperator, GameDifficulty::Hard) == "bl_hard");
    EXPECT(stage_records_bucket_key(GameMode::DeathLabel, DifficultyMode::ArcadeOperator, GameDifficulty::VeryHard) == "dl_veryhard");

    Ddp2StageRecords r_arr{}, r_dl{}, r_chk{};
    r_arr.all_time_high_score = 99000000ull;
    r_arr.stage_best_score[0] = 22000000ull;
    r_dl.all_time_high_score  = 450000000ull;
    r_dl.stage_best_score[0]  = 55000000ull;
    EXPECT(save_stage_records_for(rec_path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, r_arr, GameMode::Arrange));
    EXPECT(save_stage_records_for(rec_path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, r_dl, GameMode::DeathLabel));
    EXPECT(load_stage_records_for(rec_path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, r_chk, GameMode::Arrange));
    EXPECT(r_chk.all_time_high_score == 99000000ull && r_chk.stage_best_score[0] == 22000000ull);
    EXPECT(load_stage_records_for(rec_path, DifficultyMode::ArcadeOperator, GameDifficulty::Normal, r_chk, GameMode::DeathLabel));
    EXPECT(r_chk.all_time_high_score == 450000000ull && r_chk.stage_best_score[0] == 55000000ull);

    LocalScoreboard sb;
    ScoreboardEntry se{};
    se.score = 412345600ull;
    se.stage_reached = 7;
    se.cleared_1cc = true;
    se.cleared_tlb = true;
    se.game_mode = GameMode::BlackLabel;
    se.difficulty = GameDifficulty::Hard;
    EXPECT(sb.record_run(se) == 1);
    EXPECT(sb.save(sb_path));
    LocalScoreboard sb2;
    EXPECT(sb2.load(sb_path));
    EXPECT(sb2.entries().size() == 1u);
    EXPECT(sb2.entries()[0].game_mode == GameMode::BlackLabel);

    std::filesystem::remove(rec_path);
    std::filesystem::remove(sb_path);
    std::cout << "  [PASS] Arrange, Black Label & Death Label gameplay rules + isolated PB buckets & scoreboard\n";
}

void test_cave_slowdown_controller() {
    CaveSlowdownController ctl;
    // Pure Arcade + AutoCave -> strictly 1.00 (no slowdown, no turbo)
    for (int i = 0; i < 30; ++i) {
        const double sp = ctl.update(200, true, true, GameMode::Arcade, SlowdownMode::AutoCave);
        EXPECT(sp == 1.0);
    }
    // Death Label VeryHard on light/medium wave (80 sprites) -> stays locked at 1.00 (59.19 FPS, zero FPS speedup!)
    ctl.reset();
    double sp_light = 1.0;
    for (int i = 0; i < 60; ++i) {
        sp_light = ctl.update(80, true, false, GameMode::DeathLabel, SlowdownMode::AutoCave, GameDifficulty::VeryHard);
    }
    EXPECT(sp_light >= 0.995 && sp_light <= 1.005);
    EXPECT(!ctl.turbo_active());
    EXPECT(!ctl.active());

    // Black Label + AutoCave under massive bullet curtain (225 sprites + boss) -> smooth slowdown ~0.78
    ctl.reset();
    double sp_bl = 1.0;
    for (int i = 0; i < 40; ++i) {
        sp_bl = ctl.update(225, true, true, GameMode::BlackLabel, SlowdownMode::AutoCave, GameDifficulty::Normal);
    }
    EXPECT(sp_bl >= 0.76 && sp_bl <= 0.80);
    EXPECT(ctl.active());
    EXPECT(ctl.slowdown_percent() >= 20);

    // Death Label + AutoCave under extreme bullet curtain (240 sprites + boss) -> smooth CAVE DOJ slowdown ~0.70
    double sp_dl = 1.0;
    for (int i = 0; i < 40; ++i) {
        sp_dl = ctl.update(240, true, true, GameMode::DeathLabel, SlowdownMode::AutoCave, GameDifficulty::VeryHard);
    }
    EXPECT(sp_dl >= 0.68 && sp_dl <= 0.73);

    // Clear bullets -> smoothly recovers back to locked 1.00 (59.19 FPS)
    double sp_rec = sp_dl;
    for (int i = 0; i < 100; ++i) {
        sp_rec = ctl.update(20, true, false, GameMode::DeathLabel, SlowdownMode::AutoCave, GameDifficulty::VeryHard);
    }
    EXPECT(sp_rec > 0.99 && sp_rec <= 1.005);

    // SlowdownMode::Off in Death Label Normal -> strictly locked 1.00 (59.19 FPS)
    ctl.reset();
    double sp_off = 1.0;
    for (int i = 0; i < 40; ++i) {
        sp_off = ctl.update(250, true, true, GameMode::DeathLabel, SlowdownMode::Off, GameDifficulty::Normal);
    }
    EXPECT(sp_off >= 0.995 && sp_off <= 1.005);
    std::cout << "  [PASS] Audio-decoupled CaveSlowdownController (Locked 59.19 FPS + dense-curtain CAVE slowdown)\n";
}

void test_arrange_audio_wav_player() {
    const auto tmp = std::filesystem::temp_directory_path() / "ddp2_m8_arrange_wav_test";
    const auto dir = tmp / "music" / "arrange";
    std::filesystem::create_directories(dir);
    const auto wav_path = dir / "track_04.wav";

    // Build a valid 22,050 Hz mono 16-bit PCM WAV (2205 samples = 0.1s sine wave)
    constexpr uint32_t kRate = 22050u;
    constexpr uint32_t kSamples = 2205u;
    constexpr uint32_t kDataBytes = kSamples * 2u;
    std::vector<uint8_t> wav;
    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    wr_le32(wav, 36u + kDataBytes);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    wr_le32(wav, 16u);
    wr_le16(wav, 1u); // PCM
    wr_le16(wav, 1u); // Mono
    wr_le32(wav, kRate);
    wr_le32(wav, kRate * 2u);
    wr_le16(wav, 2u);
    wr_le16(wav, 16u);
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    wr_le32(wav, kDataBytes);
    for (uint32_t i = 0; i < kSamples; ++i) {
        const int16_t s = static_cast<int16_t>(16000.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / kRate));
        wr_le16(wav, static_cast<uint16_t>(s));
    }
    {
        std::ofstream f(wav_path, std::ios::binary);
        f.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
    }

    ArrangeAudioPlayer player;
    const int found = player.scan_directory(tmp);
    EXPECT(found == 1);
    EXPECT(player.has_track(3));
    EXPECT(!player.has_track(0));
    EXPECT(player.select_track(3));
    EXPECT(player.is_playing());

    // Mix across loop wrap (>4410 frames @ 44.1 kHz) and verify non-zero stereo output
    std::vector<int16_t> mix(6000u * 2u, 0);
    player.mix_into(mix.data(), 6000, 100);
    int64_t energy = 0;
    for (size_t i = 2400u * 2u; i < mix.size(); ++i) energy += std::abs(mix[i]);
    EXPECT(energy > 1000000ll);

    player.stop();
    EXPECT(!player.is_playing());
    std::filesystem::remove_all(tmp);
    std::cout << "  [PASS] ArrangeAudioPlayer WAV decode, 22k->44.1k resampling, looping & mixing\n";
}

void test_v13_localization_and_cjk_coverage() {
    static constexpr UiLanguage kLangs[5] = {
        UiLanguage::English, UiLanguage::Japanese, UiLanguage::Korean,
        UiLanguage::TradChinese, UiLanguage::SimpChinese
    };

    // Verify every StrId across all 5 languages has non-empty text & 0 missing CJK glyphs
    for (UiLanguage lang : kLangs) {
        for (uint16_t i = 0; i < static_cast<uint16_t>(StrId::Count); ++i) {
            const char* s = tr(static_cast<StrId>(i), lang);
            EXPECT(s != nullptr && s[0] != '\0');
            check_all_utf8_glyphs_present(s, "i18n::tr");
        }
        for (int gm = 0; gm < 4; ++gm) {
            check_all_utf8_glyphs_present(tr_game_mode(static_cast<GameMode>(gm), lang), "tr_game_mode");
        }
        for (int sm = 0; sm < 4; ++sm) {
            check_all_utf8_glyphs_present(tr_slowdown_mode(static_cast<SlowdownMode>(sm), lang), "tr_slowdown_mode");
        }
    }

    // Verify all 11 About pages render cleanly in all 5 languages with non-empty localized titles
    EXPECT(ui::kAboutPageCount == 11);
    std::vector<uint32_t> canvas(860u * 420u, 0u);
    for (UiLanguage lang : kLangs) {
        for (int p = 0; p < ui::kAboutPageCount; ++p) {
            const char* title = ui::about_page_title(p, lang);
            EXPECT(title != nullptr && title[0] != '\0');
            check_all_utf8_glyphs_present(title, "about_page_title");
            ui::render_about_game_panel(canvas.data(), 860, 420, 0, 0, 860, 420, p, lang);
        }
    }

    // Verify LauncherConfig persistence of game_mode & slowdown_mode
    const auto cfg_path = std::filesystem::temp_directory_path() / "ddp2_test_m8_cfg.ini";
    LauncherConfig c1{};
    c1.game_mode = GameMode::DeathLabel;
    c1.slowdown_mode = SlowdownMode::Heavy;
    EXPECT(save_launcher_config(cfg_path, c1));
    LauncherConfig c2{};
    EXPECT(load_launcher_config(cfg_path, c2));
    EXPECT(c2.game_mode == GameMode::DeathLabel);
    EXPECT(c2.slowdown_mode == SlowdownMode::Heavy);
    std::filesystem::remove(cfg_path);

    std::cout << "  [PASS] 5-language localization, 10 About pages, zero missing CJK glyphs & config roundtrip\n";
}

void test_tx_hud_exact_lives_bombs_energy() {
    Ddp2TelemetryTracker trk;
    Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
    trk.init(map, {});

    std::array<uint8_t, 0x20000> ram{};
    ram[map.player_active_off]     = 0x01u;
    ram[map.player_active_off + 1] = 0x01u;
    ram[map.lives_off]             = 3u;     // Stale RAM lives = 3 (should be overridden by exact TX HUD!)
    ram[map.style_flag_off + 1]    = 0x01u;  // Bomb Style
    ram[map.bombs_off]             = 5u;     // Stale RAM max bombs = 5 (should be overridden by exact TX HUD!)

    trk.update_from_ram(ram, 32, 4, 59.19, true, 100.0);
    EXPECT(trk.telemetry().in_game);
    EXPECT(trk.telemetry().lives == 3);
    EXPECT(trk.telemetry().bombs == 5);

    std::array<uint16_t, 0x2000 / 2> tx{};
    auto set_tx = [&](int col, int row, uint16_t tile) {
        tx[static_cast<size_t>((row * 64 + col) * 2)] = tile;
    };

    // Without P1 "1P" HUD header, sync_from_tx_hud leaves RAM values untouched
    trk.sync_from_tx_hud(tx);
    EXPECT(trk.telemetry().lives == 3);
    EXPECT(trk.telemetry().bombs == 5);

    // Draw P1 "1P" header at cols 53..54, rows 0..2
    set_tx(53, 0, 0xC268u); set_tx(53, 1, 0xC26Au); set_tx(53, 2, 0xC26Cu);
    set_tx(54, 0, 0xC269u); set_tx(54, 1, 0xC26Bu); set_tx(54, 2, 0xC26Du);

    // Draw 2 reserve ships (rows 1..4) and 3 full bombs + 2 empty bombs (rows 2..10)
    auto set_ship = [&](int slot, bool present) {
        const int r = 1 + slot * 2;
        set_tx(49, r, present ? 0xC280u : 0x0000u);
        set_tx(50, r, present ? 0xC281u : 0x0000u);
        set_tx(51, r, present ? 0xC282u : 0x0000u);
        set_tx(49, r + 1, present ? 0xC283u : 0x0000u);
        set_tx(50, r + 1, present ? 0xC284u : 0x0000u);
        set_tx(51, r + 1, present ? 0xC285u : 0x0000u);
    };
    set_ship(0, true);
    set_ship(1, true);
    set_tx(1, 1, 0xC2A2u);
    set_tx(1, 2, 0xC2BCu);
    set_tx(1, 4, 0xC2BCu);
    set_tx(1, 6, 0xC2BCu);
    set_tx(1, 8, 0xC2C0u);
    set_tx(1, 10, 0xC2C0u);
    set_tx(1, 12, 0xC2A4u);

    trk.sync_from_tx_hud(tx);
    EXPECT(!trk.telemetry().is_energy_style);
    EXPECT(trk.telemetry().lives == 2);
    EXPECT(trk.telemetry().bombs == 3);
    EXPECT(trk.telemetry().energy_pct == 0);

    // Lose both reserve ships -> 0 (LAST SHIP), drop 2 bombs -> 1 bomb left
    set_ship(1, false);
    set_ship(0, false);
    set_tx(1, 6, 0xC2C0u);
    set_tx(1, 4, 0xC2C0u);
    trk.sync_from_tx_hud(tx);
    EXPECT(trk.telemetry().lives == 0);
    EXPECT(trk.telemetry().bombs == 1);

    // Switch TX bar to Energy Style (25/64 px = 39%, matches real v102_s0_en savestate!)
    set_tx(1, 1, 0xC286u);
    set_tx(1, 2, 0xC288u);
    set_tx(1, 3, 0xC2A2u);
    set_tx(1, 4, 0xC2B6u); // 8 px
    set_tx(1, 5, 0xC2B6u); // 8 px
    set_tx(1, 6, 0xC2B6u); // 8 px
    set_tx(1, 7, 0xC2A8u); // 1 px -> total 25/64 = 39%
    set_tx(1, 8, 0xC2A6u);
    set_tx(1, 9, 0xC2A6u);
    set_tx(1, 10, 0xC2A6u);
    set_tx(1, 11, 0xC2A6u);
    set_tx(1, 12, 0xC2A4u);
    trk.sync_from_tx_hud(tx);
    EXPECT(trk.telemetry().is_energy_style);
    EXPECT(trk.telemetry().bombs == 0);
    EXPECT(trk.telemetry().energy_pct == 39);

    std::cout << "  [PASS] Exact IGS023 TX HUD telemetry sync (lives, bombs, Energy Style)\n";
}

void test_v14_phase1_tate_triggers_and_energy() {
    // 1. Default orientation is Landscape (tate_mode == false), and v2 -> v3 migrates inverted tate flag cleanly
    {
        LauncherConfig def{};
        EXPECT(def.tate_mode == false);

        const auto tmp = std::filesystem::temp_directory_path() / "ddp2_test_v14_cfg_migrate.ini";
        {
            std::ofstream f(tmp, std::ios::trunc);
            f << "config_version=2\ntate=1\n"; // Pre-v1.4 upright horizontal monitor user
        }
        LauncherConfig loaded{};
        EXPECT(load_launcher_config(tmp, loaded));
        EXPECT(loaded.tate_mode == false); // Migrated cleanly to Landscape (upright)!

        {
            std::ofstream f(tmp, std::ios::trunc);
            f << "config_version=2\ntate=0\n"; // Pre-v1.4 rotated vertical monitor user
        }
        EXPECT(load_launcher_config(tmp, loaded));
        EXPECT(loaded.tate_mode == true); // Migrated cleanly to TATE (vertical monitor)!

        // Save at config_version=3 and verify lossless roundtrip without double-inverting
        loaded.tate_mode = true;
        loaded.input_remap.binding(BindableAction::ShotA).pad_button = kPadTriggerRight;
        loaded.input_remap.binding(BindableAction::BombB).pad_button = kPadTriggerLeft;
        loaded.input_remap.binding(BindableAction::OptionD).raw_joy_button = kRawJoyAxisBase + 4 * 2; // AX4+
        loaded.input_remap.binding(BindableAction::RapidC).raw_joy_button = kRawJoyHatBase + 0;       // HAT-U
        EXPECT(save_launcher_config(tmp, loaded));

        LauncherConfig loaded2{};
        EXPECT(load_launcher_config(tmp, loaded2));
        EXPECT(loaded2.tate_mode == true);
        EXPECT(loaded2.input_remap.binding(BindableAction::ShotA).pad_button == kPadTriggerRight);
        EXPECT(loaded2.input_remap.binding(BindableAction::BombB).pad_button == kPadTriggerLeft);
        EXPECT(loaded2.input_remap.binding(BindableAction::OptionD).raw_joy_button == kRawJoyAxisBase + 8);
        EXPECT(loaded2.input_remap.binding(BindableAction::RapidC).raw_joy_button == kRawJoyHatBase);
        EXPECT(loaded2.input_remap.is_pad_button_bound(kPadTriggerRight));
        EXPECT(loaded2.input_remap.is_pad_button_bound(kPadTriggerLeft));
        EXPECT(!loaded2.input_remap.is_pad_button_bound(99));
        std::filesystem::remove(tmp);
    }

    // 2. Display names for XInput LT/RT triggers and DirectInput joystick axes / hats
    {
        EXPECT(pad_button_display_name(kPadTriggerLeft) == "PAD LT");
        EXPECT(pad_button_display_name(kPadTriggerRight) == "PAD RT");
        EXPECT(raw_joy_button_display_name(kRawJoyAxisBase + 0) == "AX0+");
        EXPECT(raw_joy_button_display_name(kRawJoyAxisBase + 1) == "AX0-");
        EXPECT(raw_joy_button_display_name(kRawJoyAxisBase + 10) == "AX5+");
        EXPECT(raw_joy_button_display_name(kRawJoyHatBase + 0) == "HAT-U");
        EXPECT(raw_joy_button_display_name(kRawJoyHatBase + 3) == "HAT-R");
    }

    // 3. Hardware-verified Energy HUD RAM byte (score_off - 0x91 = 0..64) survives MAX/Energy Blast TX flash
    {
        Ddp2TelemetryTracker trk;
        const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
        trk.init(map, {});

        std::array<uint8_t, 0x20000> ram{};
        wr_be16(ram, map.player_active_off, 0x0101u);
        wr_be32(ram, map.score_off, 0x01234560u);
        wr_be16(ram, map.style_flag_off, 0x0000u); // Energy Style
        ram[map.bombs_off] = 0x40u;
        wr_be32(ram, map.energy_off, 0x1340u); // Low stale graze counter (~7%)
        ram[map.score_off - 0x94u] = 0x02u;    // Energy HUD mode active
        ram[map.score_off - 0x91u] = 64u;      // MAX Energy = 64/64 px (100%)
        trk.update_from_ram(ram, 40, 8, 59.19, true, 100.0);
        EXPECT(trk.telemetry().is_energy_style);
        EXPECT(trk.telemetry().energy_pct == 100);

        // Simulate flashing TX tiles during Energy Blast (tiles outside 0xC2A6..0xC2B7) -> must retain 100%!
        std::array<uint16_t, 0x2000 / 2> tx{};
        auto set_tx = [&](int col, int row, uint16_t tile) {
            tx[static_cast<size_t>((row * 64 + col) * 2)] = tile;
        };
        set_tx(53, 0, 0xC268u); set_tx(53, 1, 0xC26Au); set_tx(53, 2, 0xC26Cu);
        set_tx(54, 0, 0xC269u); set_tx(54, 1, 0xC26Bu); set_tx(54, 2, 0xC26Du);
        set_tx(1, 3, 0xC2A2u);
        set_tx(1, 12, 0xC2A4u);
        for (int r = 4; r <= 11; ++r) set_tx(1, r, 0xC2D0u); // Flashing MAX tile ID
        trk.sync_from_tx_hud(tx);
        EXPECT(trk.telemetry().is_energy_style);
        EXPECT(trk.telemetry().energy_pct == 100);
    }

    // 4. 3D metallic gadget panels render cleanly across 0..6 reserve lives
    {
        std::vector<uint32_t> lbuf(static_cast<size_t>(ui::kGadgetPanelW * ui::kGadgetPanelH), 0u);
        std::vector<uint32_t> rbuf(static_cast<size_t>(ui::kGadgetPanelW * ui::kGadgetPanelH), 0u);
        LoadedRomSet roms{};
        roms.version = GameVersion::V102;
        roms.region = GameRegion::World;
        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.score = 12345600ull;
        tel.power_level = 4;
        tel.lives = 5;
        tel.bombs = 3;
        tel.boss_active = true;
        tel.boss_is_stage_boss = true;
        tel.boss_hp = 20000;
        tel.boss_max_hp = 40000;
        tel.boss_hp_pct = 50;
        Ddp2StageRecords rec{};
        StateSlotMeta sm{};
        hw::PgmInputState in{};
        ui::render_left_gadget_panel(lbuf.data(), roms, tel, rec, 0, sm,
                                     PracticeSpeed::Full, AutofireRate::Hz30, false,
                                     ScanlineMode::Off, false, GameDifficulty::Hard,
                                     DifficultyMode::ArcadeOperator, UiLanguage::English, GameMode::BlackLabel);
        ui::render_right_gadget_panel(rbuf.data(), tel, rec, in, true, 100, false, 3,
                                      DifficultyMode::ArcadeOperator, GameDifficulty::Hard,
                                      UiLanguage::English, GameMode::BlackLabel);
        EXPECT(lbuf[0] != 0u && rbuf[0] != 0u);
    }

    std::cout << "  [PASS] V1.4 Phase 1 (TATE/Landscape migration, XInput LT/RT + DInput axes, Energy HUD fallback, 3D metallic gadgets)\n";
}

void test_v14_phase2_arm7_bullets_and_firepower() {
    // 1. Ship-Aware Firepower Balance table verification
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::Arcade, 0, true) == 0);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::Arrange, 2, false) == 0);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::BlackLabel, 0, true) == 30);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::BlackLabel, 0, false) == 15);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::DeathLabel, 1, true) == 20);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Auto, GameMode::DeathLabel, 2, false) == 25);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Arcade, GameMode::DeathLabel, 0, true) == 0);
    EXPECT(Ddp2GameplayRulesEngine::ship_firepower_bonus_pct(FirepowerMode::Overdrive, GameMode::Arcade, 0, true) == 45);

    // 2. Live Ship-Aware Firepower damage boost + >= 1 HP kill-blow clamp
    {
        hw::PgmMachine mach;
        const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
        Ddp2GameplayRulesEngine eng;
        eng.reset();

        // Select Fighter Type-A (IDTYPE = 0 at lives_off - 2)
        mach.bus_write8(0x800000u + map.lives_off - 2u, 0u);
        mach.bus_write8(0x800000u + map.lives_off, 2u);

        // Spawn a boss entity (HP = 10000 -> scaled in BL Normal +40% = 14000)
        const uint32_t ent0 = map.entity_table_off;
        mach.bus_write16(0x800000u + ent0, 1u);
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 10000u);

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.score = 100000ull;
        tel.stage = 1;
        tel.lives = 2;

        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::BlackLabel;
        cfg.difficulty = GameDifficulty::Normal;
        cfg.firepower_mode = FirepowerMode::Auto; // Auto -> Strong (+30% Type-A vs Boss)

        eng.tick(mach, tel, map, cfg);
        const int32_t after_spawn = static_cast<int32_t>(mach.bus_read32(0x800000u + ent0 + map.entity_hp_field));
        EXPECT(after_spawn == 14000);

        // Player deals 1000 raw damage -> Type-A Strong adds +30% (+300) -> 12700 HP!
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 13000u);
        eng.tick(mach, tel, map, cfg);
        const int32_t after_hit = static_cast<int32_t>(mach.bus_read32(0x800000u + ent0 + map.entity_hp_field));
        EXPECT(after_hit == 12700);

        // Near-kill clamp test: drop HP from 12700 -> 100 (delta 12600 > 8000 ignored? Use 1000 -> 200)
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 500u); // Jump handled
        // Reset entity to 500 HP cleanly
        mach.bus_write16(0x800000u + ent0, 0u);
        eng.tick(mach, tel, map, cfg);
        mach.bus_write16(0x800000u + ent0, 1u);
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 2500u);
        eng.tick(mach, tel, map, cfg); // scaled to 3500
        // Deal 3400 dmg (HP -> 100); +30% extra (+1020) must clamp to 1 HP (never <= 0)!
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 100u);
        eng.tick(mach, tel, map, cfg);
        const int32_t clamped = static_cast<int32_t>(mach.bus_read32(0x800000u + ent0 + map.entity_hp_field));
        EXPECT(clamped == 1);
    }

    // 3. IGS027A ARM7 Dynamic Extra-Bullet Engine (0x18000090, 128 slots x 0x44 bytes)
    {
        hw::PgmMachine mach;
        const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
        Ddp2GameplayRulesEngine eng;
        eng.reset();

        constexpr uint32_t kPoolBase = 0x18000090u;
        constexpr uint32_t kStride   = 0x44u;
        auto& arm = mach.prot();

        auto write_bullet = [&](uint32_t slot, int16_t x, int16_t y, int16_t vx, int16_t vy, uint16_t ang, uint16_t spd) {
            const uint32_t a = kPoolBase + slot * kStride;
            arm.arm_write16(a + 0x00u, 2u);      // active standard enemy bullet
            arm.arm_write16(a + 0x02u, 0x0023u); // needle type
            arm.arm_write16(a + 0x06u, static_cast<uint16_t>(x));
            arm.arm_write16(a + 0x08u, static_cast<uint16_t>(y));
            arm.arm_write16(a + 0x10u, static_cast<uint16_t>(vx));
            arm.arm_write16(a + 0x12u, static_cast<uint16_t>(vy));
            arm.arm_write16(a + 0x14u, static_cast<uint16_t>(vx));
            arm.arm_write16(a + 0x16u, static_cast<uint16_t>(vy));
            arm.arm_write16(a + 0x18u, ang);
            arm.arm_write16(a + 0x1Au, spd);
            arm.arm_write32(a + 0x20u, 0xBA1F170Au); // sprite attr/mask preserved on clone
        };

        // Pre-existing bullet in slot 0 before priming
        write_bullet(0, 200, 110, -960, 0, 0x80u, 0x0280u);
        arm.arm_write16(0x18000002u, 1u);
        arm.arm_write16(0x18000006u, 1u);

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.score = 500000ull;
        tel.stage = 1;
        tel.lives = 2;

        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::DeathLabel;
        cfg.difficulty = GameDifficulty::VeryHard;
        cfg.firepower_mode = FirepowerMode::Auto;

        // Tick 1: primes pool without mutating pre-existing slot 0
        eng.tick(mach, tel, map, cfg);
        EXPECT(eng.extra_bullets_spawned() == 0u);
        EXPECT(arm.arm_read16(0x18000002u) == 1u);

        // Tick 2: game spawns 2 brand-new bullets in slots 1 & 2 (serial 0 & 1) -> Death Label VeryHard clones +3 EACH (+6 total!)
        // Place Player 1 at (48, 180) so the aimed magnet clone (slot 125 for bullet 1) fires noticeably toward +Y!
        arm.arm_write16(0x18002FA4u, 48u);
        arm.arm_write16(0x18002FA6u, 180u);
        write_bullet(1, 300, 100, -960, 0, 0x80u, 0x0280u);
        write_bullet(2, 300, 124, -960, 0, 0x80u, 0x0280u);
        arm.arm_write16(0x18000002u, 3u);
        arm.arm_write16(0x18000006u, 3u);

        eng.tick(mach, tel, map, cfg);
        EXPECT(eng.extra_bullets_spawned() == 6u);
        EXPECT(arm.arm_read16(0x18000002u) == 9u);
        EXPECT(arm.arm_read16(0x18000006u) == 9u);
        // Cloned bullets live in upper slots 127..122, preserve sprite mask, and include an aimed magnet shot toward P1!
        const uint32_t c127 = kPoolBase + 127u * kStride;
        const uint32_t c126 = kPoolBase + 126u * kStride;
        const uint32_t c125 = kPoolBase + 125u * kStride; // k==2 aimed magnet sniper for bullet 1!
        EXPECT(arm.arm_read16(c127 + 0x00u) == 2u);
        EXPECT(arm.arm_read32(c127 + 0x20u) == 0xBA1F170Au);
        const int16_t vy127 = static_cast<int16_t>(arm.arm_read16(c127 + 0x12u));
        const int16_t vy126 = static_cast<int16_t>(arm.arm_read16(c126 + 0x12u));
        const int16_t vx125 = static_cast<int16_t>(arm.arm_read16(c125 + 0x10u));
        const int16_t vy125 = static_cast<int16_t>(arm.arm_read16(c125 + 0x12u));
        EXPECT(vy127 != vy126);              // Symmetrical opposite spread flanks!
        EXPECT(vx125 < 0 && vy125 > 200);    // Aimed toward P1 at (48, 180) from (300, 100)!

        // Tick 3: move P1 upward to (48, 24) while bullet c125 is still far -> magnet gently steers VY downward!
        arm.arm_write16(0x18002FA6u, 24u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(eng.extra_bullets_spawned() == 6u); // ZERO recursive re-cloning!
        EXPECT(arm.arm_read16(0x18000002u) == 9u);
        const int16_t vy125_curved = static_cast<int16_t>(arm.arm_read16(c125 + 0x12u));
        EXPECT(vy125_curved < vy125); // Curved gently toward P1's new Y=24 position!

        // Tick 4: CEST.C:397 regression — simulate leaked/underflowed counters (0xFFFF in arm_ram & shareram)
        // when all slots clear between Stage 1 and Stage 2 -> MUST self-heal to 0!
        for (uint32_t s = 0; s < 128u; ++s) {
            arm.arm_write16(kPoolBase + s * kStride, 0u);
        }
        arm.arm_write16(0x18000002u, 0xFFFFu);
        arm.arm_write16(0x18000006u, 0xFFFEu);
        arm.arm_write16(0x48001F02u, 0xFFFFu);
        arm.arm_write16(0x48001F06u, 0xFFFEu);
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(0x18000002u) == 0u);
        EXPECT(arm.arm_read16(0x18000006u) == 0u);
        EXPECT(arm.arm_read16(0x48001F02u) == 0u);
        EXPECT(arm.arm_read16(0x48001F06u) == 0u);

        // Tick 5: Cursor-behind allocation & shareram_1500 busy-slot avoidance (serial=2 -> 3 clones: 48, 47, 46!)
        // Set ARM7 allocator cursor to slot 50 (0x18000090 + 50*0x44); mark slot 49 busy in shareram_1500!
        // Next cloned bullets MUST land at slots 48, 47, 46 (skipping busy shareram slot 49).
        arm.arm_write32(0x18000088u, kPoolBase + 50u * kStride);
        arm.arm_write16(0x48001500u + 49u * 16u, 2u); // still active in 68K shareram mirror!
        write_bullet(50, 260, 110, -960, 0, 0x80u, 0x0280u);
        arm.arm_write16(0x18000002u, 1u);
        arm.arm_write16(0x18000006u, 1u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(kPoolBase + 49u * kStride) == 0u); // Never touched busy shareram slot!
        EXPECT(arm.arm_read16(kPoolBase + 48u * kStride) == 2u);
        EXPECT(arm.arm_read16(kPoolBase + 47u * kStride) == 2u);
        EXPECT(arm.arm_read16(kPoolBase + 46u * kStride) == 2u);
        EXPECT(arm.arm_read16(0x18000002u) == 4u);
        EXPECT(arm.arm_read16(0x18000006u) == 4u);

        // Tick 6: Cloned bullet off-screen safety auto-despawn + exact counter reconciliation
        arm.arm_write16(kPoolBase + 48u * kStride + 0x06u, static_cast<uint16_t>(500)); // off-screen!
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(kPoolBase + 48u * kStride) == 0u);
        EXPECT(arm.arm_read16(0x18000002u) == 3u);
        EXPECT(arm.arm_read16(0x18000006u) == 3u);

        // Tick 7: Safe cap & 18/frame DL burst cap (56 free slots reserved during boss volleys!)
        for (uint32_t s = 0; s < 128u; ++s) {
            arm.arm_write16(kPoolBase + s * kStride, 0u);
            arm.arm_write16(0x48001500u + s * 16u, 0u);
        }
        arm.arm_write32(0x18000088u, kPoolBase);
        eng.tick(mach, tel, map, cfg); // clear
        // Spawn 20 brand-new native bullets in one frame -> max 18 clones added (never spikes!)
        for (uint32_t s = 1; s <= 20u; ++s) {
            write_bullet(s, 260, 100, -960, 0, 0x80u, 0x0280u);
        }
        arm.arm_write16(0x18000002u, 20u);
        arm.arm_write16(0x18000006u, 20u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(0x18000002u) == 38u); // 20 native + 18 per-frame DL cap!
        EXPECT(arm.arm_read16(0x18000006u) == 38u);

        // Tick 8: Stage 1 Boss Freeze Regression (boss safe_cap=72 + zero-slot magnet + emergency recycler!)
        // Simulate boss active with 18 existing clones (slots 127..110) + 86 native boss rage-spiral bullets = 104 >= 96!
        tel.boss_active = true;
        arm.arm_write16(0x18002FA4u, 48u);
        arm.arm_write16(0x18002FA6u, 190u);
        for (uint32_t s = 21u; s <= 86u; ++s) {
            write_bullet(s, 300, 90, -960, 0, 0x80u, 0x0280u);
        }
        arm.arm_write16(0x18000002u, 104u);
        arm.arm_write16(0x18000006u, 104u);
        eng.tick(mach, tel, map, cfg);
        // Emergency clone recycler MUST trim clones so total active <= 88 (leaving >= 40 free ARM7 slots!)
        EXPECT(arm.arm_read16(0x18000002u) <= 88u);
        EXPECT(arm.arm_read16(0x18000006u) == arm.arm_read16(0x18000002u));
        EXPECT(arm.arm_read16(0x48001F02u) == arm.arm_read16(0x18000002u));
        // Zero-slot boss-spiral magnet conversion must have re-aimed at least one new native bullet toward P1 (+Y)!
        bool found_reaimed = false;
        for (uint32_t s = 21u; s <= 86u; ++s) {
            const int16_t vy = static_cast<int16_t>(arm.arm_read16(kPoolBase + s * kStride + 0x12u));
            if (vy > 200) { found_reaimed = true; break; }
        }
        EXPECT(found_reaimed);

        // Tick 9: Stuck Honeycombs / Bonus Bees Regression (ddp2101_slot1/2/3 fix!)
        // 9a. A cloned bullet converted by the game into a st==5 Honeycomb at x=-40 (scrolling off bottom)
        //     or x=485 (spawning at top) MUST NEVER be deleted by clone cleanup!
        tel.boss_active = false;
        for (uint32_t s = 0; s < 128u; ++s) {
            arm.arm_write16(kPoolBase + s * kStride, 0u);
            arm.arm_write16(0x48001500u + s * 16u, 0u);
        }
        arm.arm_write32(0x18000088u, kPoolBase);
        eng.tick(mach, tel, map, cfg); // clean slate
        write_bullet(1, 260, 100, -960, 0, 0x80u, 0x0280u);
        arm.arm_write16(0x18000002u, 1u);
        arm.arm_write16(0x18000006u, 1u);
        eng.tick(mach, tel, map, cfg); // spawns clones in slots 127, 126, 125
        EXPECT(arm.arm_read16(kPoolBase + 127u * kStride) == 2u);
        // Game converts clone slot 127 into st==5 Honeycomb at x=-40 & slot 126 into st==5 at x=485!
        arm.arm_write16(kPoolBase + 127u * kStride, 5u);
        arm.arm_write16(kPoolBase + 127u * kStride + 0x06u, static_cast<uint16_t>(-40));
        arm.arm_write16(kPoolBase + 126u * kStride, 5u);
        arm.arm_write16(kPoolBase + 126u * kStride + 0x06u, static_cast<uint16_t>(485));
        arm.arm_write16(0x18000010u, 2u);
        arm.arm_write16(0x48001F10u, 2u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(kPoolBase + 127u * kStride) == 5u); // Still alive!
        EXPECT(arm.arm_read16(kPoolBase + 126u * kStride) == 5u); // Still alive!
        EXPECT(arm.arm_read16(0x18000010u) == 2u);

        // 9b. Corrupted savestate auto-heal (ARM[0x10]=40, SH[0x1F10]=40, ARM[0x08]=2 with 0 live st==5/st==3)
        for (uint32_t s = 0; s < 128u; ++s) {
            arm.arm_write16(kPoolBase + s * kStride, 0u);
        }
        arm.arm_write16(0x18000010u, 40u);
        arm.arm_write16(0x48001F10u, 40u);
        arm.arm_write16(0x18000008u, 2u);
        arm.arm_write16(0x48001F08u, 2u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(arm.arm_read16(0x18000010u) == 0u);
        EXPECT(arm.arm_read16(0x48001F10u) == 0u);
        EXPECT(arm.arm_read16(0x18000008u) == 0u);
        EXPECT(arm.arm_read16(0x48001F08u) == 0u);

        // Tick 10: High-Cadence Multi-Wave Echoes (200-300% BL / 300-400% DL), DL Predictive Lead, & Boss Anti-Freeze!
        // 10a. Death Label Very Hard (400% = +3 staggered waves @ t+6, t+12, t+18) & Black Label Easy (200% = +1 @ t+11)!
        {
            Ddp2GameplayRulesEngine cad_eng;
            cad_eng.reset();
            hw::PgmMachine cad_mach;
            auto& carm = cad_mach.prot();
            auto wr_b = [&](uint32_t slot, int16_t x, int16_t y, int16_t vx, int16_t vy) {
                const uint32_t a = kPoolBase + slot * kStride;
                carm.arm_write16(a + 0x00u, 2u);
                carm.arm_write16(a + 0x02u, 0x0023u);
                carm.arm_write16(a + 0x06u, static_cast<uint16_t>(x));
                carm.arm_write16(a + 0x08u, static_cast<uint16_t>(y));
                carm.arm_write16(a + 0x10u, static_cast<uint16_t>(vx));
                carm.arm_write16(a + 0x12u, static_cast<uint16_t>(vy));
                carm.arm_write16(a + 0x14u, static_cast<uint16_t>(vx));
                carm.arm_write16(a + 0x16u, static_cast<uint16_t>(vy));
                carm.arm_write16(a + 0x18u, 0x80u);
                carm.arm_write16(a + 0x1Au, 0x0280u);
            };
            carm.arm_write16(0x18002FA4u, 48u);
            carm.arm_write16(0x18002FA6u, 112u);
            cad_eng.tick(cad_mach, tel, map, cfg); // prime

            wr_b(1, 320, 112, -960, 0);
            carm.arm_write16(0x18000002u, 1u);
            carm.arm_write16(0x18000006u, 1u);
            cad_eng.tick(cad_mach, tel, map, cfg); // initial spawn (+3 clones + 3 staggered echoes @ t+6, t+12, t+18)
            const uint32_t after_init = cad_eng.extra_bullets_spawned();
            EXPECT(after_init == 3u);

            for (int f = 0; f < 5; ++f) cad_eng.tick(cad_mach, tel, map, cfg);
            EXPECT(cad_eng.extra_bullets_spawned() == after_init); // not yet due at t+5
            cad_eng.tick(cad_mach, tel, map, cfg);                 // t+6 -> wave 1!
            EXPECT(cad_eng.extra_bullets_spawned() == after_init + 1u);
            for (int f = 0; f < 6; ++f) cad_eng.tick(cad_mach, tel, map, cfg); // t+12 -> wave 2!
            EXPECT(cad_eng.extra_bullets_spawned() == after_init + 2u);
            for (int f = 0; f < 6; ++f) cad_eng.tick(cad_mach, tel, map, cfg); // t+18 -> wave 3 (400% total)!
            EXPECT(cad_eng.extra_bullets_spawned() == after_init + 3u);
            EXPECT(carm.arm_read16(0x18000002u) == 7u);

            // Black Label Easy (200% = +1 staggered wave @ t+11)
            Ddp2GameplayRulesEngine bl_eng;
            bl_eng.reset();
            hw::PgmMachine bl_mach;
            auto& barm = bl_mach.prot();
            GameplayRuleConfig bl_cfg = cfg;
            bl_cfg.game_mode = GameMode::BlackLabel;
            bl_cfg.difficulty = GameDifficulty::Easy;
            barm.arm_write16(0x18002FA4u, 48u);
            barm.arm_write16(0x18002FA6u, 112u);
            bl_eng.tick(bl_mach, tel, map, bl_cfg); // prime
            const uint32_t a1 = kPoolBase + kStride;
            barm.arm_write16(a1 + 0x00u, 2u); barm.arm_write16(a1 + 0x06u, 320u); barm.arm_write16(a1 + 0x08u, 112u);
            barm.arm_write16(a1 + 0x10u, static_cast<uint16_t>(-960)); barm.arm_write16(a1 + 0x18u, 0x80u); barm.arm_write16(a1 + 0x1Au, 0x0280u);
            barm.arm_write16(0x18000002u, 1u); barm.arm_write16(0x18000006u, 1u);
            bl_eng.tick(bl_mach, tel, map, bl_cfg); // +1 clone + 1 echo @ t+11
            const uint32_t bl_init = bl_eng.extra_bullets_spawned();
            for (int f = 0; f < 10; ++f) bl_eng.tick(bl_mach, tel, map, bl_cfg);
            EXPECT(bl_eng.extra_bullets_spawned() == bl_init);
            bl_eng.tick(bl_mach, tel, map, bl_cfg); // t+11 -> 200% follow-up fires!
            EXPECT(bl_eng.extra_bullets_spawned() == bl_init + 1u);
        }

        // 10b. Death Label Predictive Lead-Intercept Aiming vs Stationary (and Black Label must NOT lead!)
        {
            auto measure_odd_sniper_vy = [&](GameMode mode, bool moving_down) -> int16_t {
                Ddp2GameplayRulesEngine leng;
                leng.reset();
                hw::PgmMachine lmach;
                auto& larm = lmach.prot();
                GameplayRuleConfig lcfg = cfg;
                lcfg.game_mode = mode;
                lcfg.difficulty = GameDifficulty::VeryHard;
                auto wr_b = [&](uint32_t slot, int16_t x, int16_t y) {
                    const uint32_t a = kPoolBase + slot * kStride;
                    larm.arm_write16(a + 0x00u, 2u);
                    larm.arm_write16(a + 0x02u, 0x0023u);
                    larm.arm_write16(a + 0x06u, static_cast<uint16_t>(x));
                    larm.arm_write16(a + 0x08u, static_cast<uint16_t>(y));
                    larm.arm_write16(a + 0x10u, static_cast<uint16_t>(-960));
                    larm.arm_write16(a + 0x12u, 0u);
                    larm.arm_write16(a + 0x14u, static_cast<uint16_t>(-960));
                    larm.arm_write16(a + 0x16u, 0u);
                    larm.arm_write16(a + 0x18u, 0x80u);
                    larm.arm_write16(a + 0x1Au, 0x0280u);
                };
                // Establish smooth P1 velocity ending at (48, 96)
                for (int step = 0; step < 6; ++step) {
                    const int16_t py = moving_down ? static_cast<int16_t>(76 + step * 4) : 96;
                    larm.arm_write16(0x18002FA4u, 48u);
                    larm.arm_write16(0x18002FA6u, static_cast<uint16_t>(py));
                    leng.tick(lmach, tel, map, lcfg);
                }
                // Spawn 2 native bullets (serial 0 = direct, serial 1 = predictive in Death Label!)
                wr_b(1, 320, 96);
                wr_b(2, 320, 96);
                larm.arm_write16(0x18000002u, 2u);
                larm.arm_write16(0x18000006u, 2u);
                leng.tick(lmach, tel, map, lcfg);
                // In DL VH (extra_n=3 each): bullet 1 uses slots 127,126,125; bullet 2 (serial=1) sniper is slot 122!
                // In BL VH (extra_n=2 each): bullet 1 uses slots 127,126; bullet 2 (serial=1) sniper is slot 124!
                const uint32_t sniper_slot = (mode == GameMode::DeathLabel) ? 122u : 124u;
                return static_cast<int16_t>(larm.arm_read16(kPoolBase + sniper_slot * kStride + 0x12u));
            };

            const int16_t dl_stat_vy = measure_odd_sniper_vy(GameMode::DeathLabel, false);
            const int16_t dl_move_vy = measure_odd_sniper_vy(GameMode::DeathLabel, true);
            EXPECT(dl_move_vy > dl_stat_vy + 80); // Death Label leads significantly downward (+Y)!

            const int16_t bl_stat_vy = measure_odd_sniper_vy(GameMode::BlackLabel, false);
            const int16_t bl_move_vy = measure_odd_sniper_vy(GameMode::BlackLabel, true);
            EXPECT(bl_move_vy == bl_stat_vy); // Black Label NEVER applies predictive lead!
        }

        // 10c. Stage 1 Boss Cold-Boot Anti-Freeze: st==4 Boss Object triggers 54-slot cap even BEFORE tel.boss_active,
        //      proactive edge-first recycler trims >=60 down to <=50, AND load_nvram zeroes transient 0x804000..0x81FFFF!
        {
            hw::PgmMachine bmach;
            Ddp2GameplayRulesEngine beng;
            beng.reset();
            auto& barm = bmach.prot();
            Ddp2LiveTelemetry btel = tel;
            btel.boss_active = false; // Simulate fresh startup BEFORE boss HP bar locks!
            barm.arm_write16(kPoolBase, 4u); // Slot 0 = Stage Boss st==4 object!
            barm.arm_write16(0x18000002u, 1u);
            barm.arm_write16(0x1800000Au, 1u);
            beng.tick(bmach, btel, map, cfg); // prime

            // Spawn 55 native bullets with boss st==4 active -> boss_or_special cap=54 MUST prevent adding ANY clones!
            for (uint32_t s = 1u; s <= 55u; ++s) {
                const uint32_t a = kPoolBase + s * kStride;
                barm.arm_write16(a + 0x00u, 2u); barm.arm_write16(a + 0x06u, 300u); barm.arm_write16(a + 0x08u, 100u);
                barm.arm_write16(a + 0x10u, static_cast<uint16_t>(-960)); barm.arm_write16(a + 0x18u, 0x80u); barm.arm_write16(a + 0x1Au, 0x0280u);
            }
            barm.arm_write16(0x18000002u, 56u);
            barm.arm_write16(0x18000006u, 55u);
            beng.tick(bmach, btel, map, cfg);
            EXPECT(beng.extra_bullets_spawned() == 0u); // Zero clones added (>=72 free slots preserved for boss burst!)

            // Verify load_nvram preserves 0x803800 Operator SRAM & zeroes stale 0x815A6E gameplay RAM!
            const auto nv_path = std::filesystem::temp_directory_path() / "ddp2_test_v14_clean_nv.nv";
            bmach.bus_write8(0x803807u, 0x03u); // Operator Hardest
            bmach.bus_write16(0x815A6Eu, 0x0101u); // Stale player_active from previous exit!
            EXPECT(bmach.save_nvram(nv_path));
            hw::PgmMachine bmach2;
            EXPECT(bmach2.load_nvram(nv_path));
            EXPECT(bmach2.bus_read8(0x803807u) == 0x03u);  // Operator SRAM preserved!
            EXPECT(bmach2.bus_read16(0x815A6Eu) == 0x0000u); // Stale gameplay RAM cleaned!
            std::filesystem::remove(nv_path);
        }
    }

    // 4. FirepowerMode INI persistence roundtrip
    {
        const auto tmp = std::filesystem::temp_directory_path() / "ddp2_test_v14_p2_cfg.ini";
        LauncherConfig cfg{};
        cfg.firepower_mode = FirepowerMode::Overdrive;
        EXPECT(save_launcher_config(tmp, cfg));
        LauncherConfig loaded{};
        EXPECT(load_launcher_config(tmp, loaded));
        EXPECT(loaded.firepower_mode == FirepowerMode::Overdrive);
        std::filesystem::remove(tmp);
    }

    std::cout << "  [PASS] V1.4 Phase 2 (Ship-Aware Firepower + 200-400% Cadence + DL Predictive Aim + Cold-Boot Boss Safety)\n";
}

void test_v14_arrange_mode_mechanics() {
    hw::PgmMachine mach;
    const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
    Ddp2GameplayRulesEngine eng;
    eng.reset();

    constexpr uint32_t kPoolBase = 0x18000090u;
    constexpr uint32_t kStride   = 0x44u;
    auto& arm = mach.prot();

    auto write_bullet = [&](uint32_t slot, int16_t x, int16_t y, int16_t vx, int16_t vy) {
        const uint32_t a = kPoolBase + slot * kStride;
        arm.arm_write16(a + 0x00u, 2u);
        arm.arm_write16(a + 0x02u, 0x0023u);
        arm.arm_write16(a + 0x06u, static_cast<uint16_t>(x));
        arm.arm_write16(a + 0x08u, static_cast<uint16_t>(y));
        arm.arm_write16(a + 0x10u, static_cast<uint16_t>(vx));
        arm.arm_write16(a + 0x12u, static_cast<uint16_t>(vy));
        arm.arm_write16(a + 0x14u, static_cast<uint16_t>(vx));
        arm.arm_write16(a + 0x16u, static_cast<uint16_t>(vy));
        arm.arm_write16(a + 0x18u, 0x80u);
        arm.arm_write16(a + 0x1Au, 0x0280u);
    };

    // Initialize Player 1 in Bomb Style (bombs=3, lives=2, score=0x00100000 BCD = 100,000)
    mach.bus_write8(0x800000u + map.lives_off, 2u);
    mach.bus_write8(0x800000u + map.bombs_off, 3u);
    mach.bus_write16(0x800000u + map.style_flag_off, 1u); // Bomb Style
    mach.bus_write32(0x800000u + map.score_off, 0x00100000u);
    arm.arm_write16(0x18002FA4u, 100u);
    arm.arm_write16(0x18002FA6u, 110u);

    Ddp2LiveTelemetry tel{};
    tel.ram_calibrated = true;
    tel.in_game = true;
    tel.is_energy_style = false;
    tel.score = 100000ull;
    tel.stage = 1;
    tel.lives = 2;
    tel.bombs = 3;

    GameplayRuleConfig cfg{};
    cfg.game_mode = GameMode::Arrange;
    cfg.difficulty = GameDifficulty::Normal;
    cfg.unlock_stage7_tlb = false; // Arrange MUST auto-unlock Stage 7 Hibachi!

    // 0. Verify minimal Arrange difficulty-scaled cancel percentages (30 -> 22 -> 15 -> 10%)
    EXPECT(Ddp2GameplayRulesEngine::arrange_cancel_percent(GameDifficulty::Easy) == 30);
    EXPECT(Ddp2GameplayRulesEngine::arrange_cancel_percent(GameDifficulty::Normal) == 22);
    EXPECT(Ddp2GameplayRulesEngine::arrange_cancel_percent(GameDifficulty::Hard) == 15);
    EXPECT(Ddp2GameplayRulesEngine::arrange_cancel_percent(GameDifficulty::VeryHard) == 10);

    auto clear_pool = [&]() {
        for (uint32_t s = 0; s < 128u; ++s) {
            arm.arm_write16(kPoolBase + s * kStride, 0u);
            arm.arm_write16(0x48001500u + s * 16u, 0u);
        }
        arm.arm_write16(0x18000002u, 0u);
        arm.arm_write16(0x18000006u, 0u);
        arm.arm_write16(0x18000010u, 0u);
        arm.arm_write16(0x48001F02u, 0u);
        arm.arm_write16(0x48001F06u, 0u);
        arm.arm_write16(0x48001F10u, 0u);
    };

    // 1. Prime run (Permanent MAX Power LV5 raw 4 AND FULL 5/5 Bombs right from start!)
    mach.bus_write8(0x800000u + map.power_off, 0u);
    mach.bus_write8(0x800000u + map.score_off - 0x94u, 0x01u); // Bomb Style HUD
    mach.bus_write8(0x800000u + map.score_off - 0x92u, 3u);
    mach.bus_write8(0x800000u + map.score_off - 0x91u, 3u);
    eng.tick(mach, tel, map, cfg);
    EXPECT(mach.bus_read8(0x800000u + map.power_off) == 4u);
    EXPECT(mach.bus_read8(0x800000u + map.bombs_off) == 5u);
    EXPECT(mach.bus_read8(0x800000u + map.bombs_off + 2u) == 5u);
    EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
    EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x91u) == 5u);

    // 2. NO Auto-Bomb / Shield Bubble: an imminent bullet at (104, 112) within 11.5px of P1 (100, 110)
    //    MUST stay lethal st==2 (player can actually die!) and MUST NOT consume bombs or spawn a shield!
    write_bullet(0, 104, 112, -960, 0);
    write_bullet(1, 300, 110, -960, 0);
    arm.arm_write16(0x18000002u, 2u);
    arm.arm_write16(0x18000006u, 2u);
    GameplayRuleEvent ev = eng.tick(mach, tel, map, cfg);
    EXPECT(!ev.arrange_autobomb_triggered);
    EXPECT(!eng.arrange_shield_active());
    EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
    EXPECT(arm.arm_read16(kPoolBase + 0u * kStride) == 2u); // Still lethal!
    EXPECT(arm.arm_read16(kPoolBase + 1u * kStride) == 2u);
    EXPECT(eng.honeycombs_spawned() == 0u);

    // 3. Death in Energy Style MUST refill Energy to 100% AND keep LV5 MAX Power across the full respawn animation!
    clear_pool();
    tel.boss_active = true;
    tel.is_energy_style = true;
    tel.bombs = 0;
    tel.energy_pct = 100;
    mach.bus_write8(0x800000u + map.score_off - 0x94u, 0x02u); // Energy Style HUD
    mach.bus_write8(0x800000u + map.bombs_off, 0x40u);
    mach.bus_write16(0x800000u + map.style_flag_off, 0u);
    mach.bus_write32(0x800000u + map.energy_off, map.energy_max);
    eng.tick(mach, tel, map, cfg);

    tel.lives = 1;
    mach.bus_write8(0x800000u + map.power_off, 0u);
    mach.bus_write32(0x800000u + map.energy_off, 0u);
    eng.tick(mach, tel, map, cfg);
    EXPECT(mach.bus_read8(0x800000u + map.power_off) == 4u);
    EXPECT(mach.bus_read32(0x800000u + map.energy_off) == map.energy_max);
    // Simulate game's respawn code zeroing Energy & Power 35 frames later -> respawn lock MUST re-fill both!
    for (int f = 0; f < 35; ++f) eng.tick(mach, tel, map, cfg);
    mach.bus_write8(0x800000u + map.power_off, 3u); // Even dropping LV5 -> LV4 on death MUST snap right back to LV5 (4)!
    mach.bus_write32(0x800000u + map.energy_off, 0u);
    eng.tick(mach, tel, map, cfg);
    EXPECT(mach.bus_read8(0x800000u + map.power_off) == 4u);
    EXPECT(mach.bus_read32(0x800000u + map.energy_off) == map.energy_max);
    for (int f = 0; f < 130; ++f) eng.tick(mach, tel, map, cfg); // let 150f respawn lock finish

    // 4. Minimal Midboss-Only Bullet Cancel:
    //    4a. Medium enemy (HP=2000 < 5000) MUST trigger ZERO bullet cancel!
    clear_pool();
    const uint32_t ent0 = map.entity_table_off;
    mach.bus_write16(0x800000u + ent0, 1u);
    mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 2000u); // Scaled +40% = 2800 < 5000 -> NO cancel!
    eng.tick(mach, tel, map, cfg);
    write_bullet(0, 130, 110, -960, 0);
    arm.arm_write16(0x18000002u, 1u);
    arm.arm_write16(0x18000006u, 1u);
    mach.bus_write16(0x800000u + ent0, 0u);
    ev = eng.tick(mach, tel, map, cfg);
    EXPECT(ev.arrange_cancel_burst == 0);
    EXPECT(arm.arm_read16(kPoolBase + 0u * kStride) == 2u);

    //    4b. True Midboss (HP=6000 >= 5000): minimal 72px local cancel at Normal 22% (2 of 10 nearby -> st==5 Honeycombs;
    //        8 nearby + outer >72px bullet remain lethal st==2!)
    clear_pool();
    mach.bus_write16(0x800000u + ent0, 1u);
    mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 6000u); // Midboss (>= 5000)
    eng.tick(mach, tel, map, cfg);
    for (uint32_t s = 0; s < 10u; ++s) {
        write_bullet(s, static_cast<int16_t>(130 + (s % 5u) * 8), static_cast<int16_t>(95 + (s / 5u) * 30), -960, 0);
    }
    write_bullet(10, 340, 110, -960, 0); // far bullet outside 72px radius
    arm.arm_write16(0x18000002u, 11u);
    arm.arm_write16(0x18000006u, 11u);
    const int fever_before_kill = eng.arrange_fever_pct();
    const uint32_t score_bcd_before = mach.bus_read32(0x800000u + map.score_off);
    const uint32_t honey_before_kill = eng.honeycombs_spawned();
    mach.bus_write16(0x800000u + ent0, 0u);
    ev = eng.tick(mach, tel, map, cfg);
    EXPECT(ev.arrange_cancel_burst == 2); // Minimal Normal 22% of 10 nearby = 2 cancelled, 8 stay lethal!
    int near_st5 = 0, near_st2 = 0;
    for (uint32_t s = 0; s < 10u; ++s) {
        const uint16_t st = arm.arm_read16(kPoolBase + s * kStride);
        if (st == 5u) ++near_st5;
        else if (st == 2u) ++near_st2;
    }
    EXPECT(near_st5 == 2 && near_st2 == 8);
    EXPECT(arm.arm_read16(kPoolBase + 10u * kStride) == 2u); // Far bullet outside 72px untouched!
    EXPECT(arm.arm_read16(0x18000010u) == 2u);               // 100% of cancelled bullets became st==5 Honeycombs!
    EXPECT(eng.honeycombs_spawned() == honey_before_kill + 2u);
    EXPECT(eng.arrange_fever_pct() > fever_before_kill);
    EXPECT(mach.bus_read32(0x800000u + map.score_off) > score_bcd_before);

    // 4c. Consistent Fever Meter: scoring keeps Fever from cooling off for 2.0s (120 frames) even in bottom half!
    clear_pool();
    tel.boss_active = false;
    arm.arm_write16(0x18002FA4u, 80u); // Bottom half (NOT point-blank)
    tel.score += 10000ull;
    eng.tick(mach, tel, map, cfg);
    const int fever_locked = eng.arrange_fever_pct();
    for (int f = 0; f < 60; ++f) eng.tick(mach, tel, map, cfg); // 1.0s pause between waves
    EXPECT(eng.arrange_fever_pct() >= fever_locked); // Must NOT cool off during active wave combat grace!

    // 5. Point-Blank (+25% firepower) + Dynamic Fever -> 100% HYPER BREAK (minimal 64px local Honeycomb ring!)
    tel.boss_active = true;
    arm.arm_write16(0x18002FA4u, 220u); // Close-range upper half (x >= 165)!
    arm.arm_write16(0x18002FA6u, 110u);
    eng.tick(mach, tel, map, cfg);
    EXPECT(eng.arrange_pointblank_active());

    bool break_triggered = false;
    for (int k = 0; k < 12 && !break_triggered; ++k) {
        clear_pool();
        mach.bus_write16(0x800000u + ent0, 1u);
        mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 6000u);
        eng.tick(mach, tel, map, cfg);
        for (uint32_t s = 0; s < 5u; ++s) {
            write_bullet(s, static_cast<int16_t>(240 + s * 6), 110, -960, 0); // inside 64px local ring
        }
        arm.arm_write16(0x18000002u, 5u);
        arm.arm_write16(0x18000006u, 5u);
        mach.bus_write16(0x800000u + ent0, 0u);
        ev = eng.tick(mach, tel, map, cfg);
        if (ev.arrange_break_activated) break_triggered = true;
    }
    EXPECT(break_triggered);
    EXPECT(eng.arrange_break_active());
    EXPECT(arm.arm_read16(0x18000010u) >= 1u); // Cancelled bullets transformed directly to st==5 Honeycombs!

    // During HYPER BREAK + Point-Blank, damage boost (capped at +65%) accelerates enemy melting!
    mach.bus_write16(0x800000u + ent0, 1u);
    mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 10000u);
    eng.tick(mach, tel, map, cfg); // scaled to 14000
    mach.bus_write32(0x800000u + ent0 + map.entity_hp_field, 13000u); // 1000 raw dmg
    eng.tick(mach, tel, map, cfg);
    const int32_t hp_after_break = static_cast<int32_t>(mach.bus_read32(0x800000u + ent0 + map.entity_hp_field));
    EXPECT(hp_after_break == 12350); // +65% bonus damage applied!

    // 5b. Arrange Native Stage-Script Flying-Enemy Multiplier (+50% Easy / +45% Norm / +40% Hard / +35% V.Hard):
    //     Replays authentic 22-byte stage script ROM records for flying formations ONLY (4 ships -> 6 on Easy!),
    //     NEVER spawns before the stage script starts, and NEVER duplicates ground enemies or bosses!
    {
        EXPECT(Ddp2GameplayRulesEngine::arrange_extra_enemy_percent(GameDifficulty::Easy)     == 50);
        EXPECT(Ddp2GameplayRulesEngine::arrange_extra_enemy_percent(GameDifficulty::Normal)   == 45);
        EXPECT(Ddp2GameplayRulesEngine::arrange_extra_enemy_percent(GameDifficulty::Hard)     == 40);
        EXPECT(Ddp2GameplayRulesEngine::arrange_extra_enemy_percent(GameDifficulty::VeryHard) == 35);

        // Build a synthetic Cart ROM containing a real 16-byte stage header + 22-byte stage enemy records
        LoadedRomSet mock_roms{};
        mock_roms.maincpu.assign(0x200000u, 0u);
        constexpr uint32_t kStageStart = 0x1233D6u;
        constexpr uint32_t kRecBase    = kStageStart + 16u;
        auto write_rom16 = [&](uint32_t addr, uint16_t val) {
            mock_roms.maincpu[addr]     = static_cast<uint8_t>(val >> 8);
            mock_roms.maincpu[addr + 1] = static_cast<uint8_t>(val & 0xFFu);
        };
        auto write_rom32 = [&](uint32_t addr, uint32_t val) {
            write_rom16(addr, static_cast<uint16_t>(val >> 16));
            write_rom16(addr + 2, static_cast<uint16_t>(val & 0xFFFFu));
        };
        // Records 0..3: 4 identical flying ships (trigger scroll = 0x0100, 0x0130, 0x0160, 0x0190)
        // Record 4:     1 ground turret (trigger scroll = 0x01C0) -> must NEVER be duplicated!
        // Record 5:     future sentinel record (trigger scroll = 0x0400)
        const uint16_t rec_trigs[6]  = { 0x0100u, 0x0130u, 0x0160u, 0x0190u, 0x01C0u, 0x0400u };
        const uint16_t rec_is_gnd[6] = { 0u, 0u, 0u, 0u, 1u, 0u };
        for (uint32_t r = 0; r < 6u; ++r) {
            const uint32_t ra = kRecBase + r * 22u;
            write_rom16(ra + 0x00u, rec_trigs[r]);        // Trigger scroll word at +0x00
            write_rom16(ra + 0x02u, rec_is_gnd[r]);       // Kind tag for mock 68K spawner
            write_rom32(ra + 0x04u, rec_is_gnd[r] ? 0x11EC48u : 0x10E0E4u);
        }

        hw::PgmMachine smach;
        smach.init(mock_roms);
        Ddp2GameplayRulesEngine seng;
        seng.reset();
        Ddp2LiveTelemetry stel = tel;
        stel.boss_active = false;
        GameplayRuleConfig scfg = cfg;
        scfg.difficulty = GameDifficulty::Easy; // +50% -> 4 flying ships become 6!

        // Pre-stage check (before CNPC & stage script are initialized): ZERO overlays or extra ships!
        for (int f = 0; f < 10; ++f) {
            seng.tick(smach, stel, map, scfg);
            EXPECT(!smach.has_rom_read_overlay());
            EXPECT(seng.arrange_extra_enemies_spawned() == 0u);
        }

        // Initialize V1.01-style shifted CNPC table at 0x0EFE0 (testing cross-version auto-detection too!)
        constexpr uint32_t kCnpcOff = 0x0EFE0u;
        smach.bus_write16(0x800000u + kCnpcOff - 2u, 0x0040u);
        for (uint32_t i = 0; i < 32u; ++i) {
            smach.bus_write32(0x800000u + kCnpcOff + i * 0x192u + 0x44u, 0x809FC4u + i * 0x100u);
        }
        smach.bus_write32(0x800000u + kCnpcOff - 0x06u, kStageStart);
        smach.bus_write32(0x800000u + kCnpcOff - 0x50u, kRecBase);
        smach.bus_write16(0x800000u + kCnpcOff - 0x2Au, 0x0080u);

        uint32_t next_slot = 0u;
        uint32_t total_flying_spawned = 0u;
        uint32_t total_ground_spawned = 0u;

        // Simulated 68000 stage spawner loop: reads script_ptr via bus_read16 (honoring 1-frame sentinel overlay!)
        auto sim_m68k_stage_frame = [&](uint16_t scroll) {
            smach.bus_write16(0x800000u + kCnpcOff - 0x2Au, scroll);
            // Age existing slots
            for (uint32_t i = 0; i < 32u; ++i) {
                const uint32_t o = 0x800000u + kCnpcOff + i * 0x192u;
                if (smach.bus_read16(o) != 0u) {
                    smach.bus_write16(o + 0x08u, static_cast<uint16_t>(smach.bus_read16(o + 0x08u) + 1u));
                }
            }
            uint32_t sp = smach.bus_read32(0x800000u + kCnpcOff - 0x50u);
            for (int guard = 0; guard < 8; ++guard) {
                const uint16_t trig = smach.bus_read16(sp);
                if (trig > scroll) break;
                const uint16_t is_gnd = smach.bus_read16(sp + 2u);
                const uint32_t def_id = smach.bus_read32(sp + 4u);
                const uint32_t slot = next_slot++ % 32u;
                const uint32_t o = 0x800000u + kCnpcOff + slot * 0x192u;
                smach.bus_write16(o + 0x00u, 0x0004u);
                smach.bus_write16(o + 0x02u, is_gnd ? 0x0384u : 0x0BB8u);
                smach.bus_write32(o + 0x04u, def_id);
                smach.bus_write16(o + 0x08u, 0x0000u);
                smach.bus_write16(o + 0xB0u, is_gnd ? 0x0102u : 0x0100u);
                smach.bus_write16(o + 0xBAu, is_gnd ? 0x0001u : 0x0003u);
                smach.bus_write32(o + 0xC6u, is_gnd ? 1200u : 250u);
                if (is_gnd) ++total_ground_spawned;
                else        ++total_flying_spawned;
                sp += 22u;
            }
            smach.bus_write32(0x800000u + kCnpcOff - 0x50u, sp);
        };

        // Prime first frame, then advance stage scroll smoothly across the 4-ship flying wave + 1 ground turret
        seng.tick(smach, stel, map, scfg);
        uint16_t scroll = 0x00E0u;
        for (int f = 0; f < 140; ++f) {
            scroll = static_cast<uint16_t>(scroll + 3u);
            sim_m68k_stage_frame(scroll);
            seng.post_frame_cleanup(smach);
            EXPECT(!smach.has_rom_read_overlay()); // Overlay MUST be cleared immediately after every frame!
            seng.tick(smach, stel, map, scfg);
        }
        seng.post_frame_cleanup(smach);

        EXPECT(seng.stage_script_trigger_offset() == 0);   // Auto-locked trigger word at +0x00!
        EXPECT(seng.arrange_extra_enemies_spawned() == 2u); // 4 flying ships + 50% (2 extra) = 6 total!
        EXPECT(total_flying_spawned == 6u);                 // All 6 spawned via the 68000's native stage spawner!
        EXPECT(total_ground_spawned == 1u);                 // Ground turret NEVER duplicated (zero overlap/floating)!
        EXPECT(smach.bus_read32(0x800000u + kCnpcOff - 0x50u) == kRecBase + 5u * 22u); // Exact script_ptr preserved!
    }

    // 6. Stage 7 Hibachi TLB auto-unlock in Arrange Mode (even with unlock_stage7_tlb = false!)
    tel.stage = 6;
    tel.boss_active = true;
    tel.boss_is_stage_boss = true;
    tel.score = 100000000ull;
    mach.bus_write32(0x800000u + map.score_off, 0x10000000u);
    ev = eng.tick(mach, tel, map, cfg);
    EXPECT(ev.tlb_unlocked_bonus);
    EXPECT(mach.bus_read32(0x800000u + map.score_off) == 0x40000000u);

    // 7. Smoke-test Left M2 Gadget rendering in Arrange Mode with FEVER / HYPER BREAK bar
    {
        std::vector<uint32_t> lbuf(ui::kGadgetPanelW * ui::kGadgetPanelH, 0u);
        LoadedRomSet roms{};
        roms.region = GameRegion::World;
        roms.version = GameVersion::V102;
        tel.arrange_fever_pct = 85;
        tel.arrange_break_active = true;
        tel.arrange_pointblank_active = true;
        tel.arrange_cancels_total = 42;
        Ddp2StageRecords rec{};
        StateSlotMeta sm{};
        ui::render_left_gadget_panel(lbuf.data(), roms, tel, rec, 0, sm,
                                     PracticeSpeed::Full, AutofireRate::Hz30, false,
                                     ScanlineMode::Off, false, GameDifficulty::Normal,
                                     DifficultyMode::ArcadeOperator, UiLanguage::English, GameMode::Arrange);
        EXPECT(lbuf[0] != 0u);
    }

    std::cout << "  [PASS] V1.4 Arrange Mode (Auto-Shield, Honeycomb/Bee Conversion, Fever/Hyper Break, Point-Blank, TLB)\n";
}

// ============================================================================
// 10. V1.4 Polish: 5-Level Power, Stage 1 Boss Freeze Guard, Top-Screen Graze
//     Energy Risk-Reward & Level Boss 20/45/70/90% Magnet + Predictive Aiming
// ============================================================================
void test_v14_boss_freeze_topgraze_bossmagnet_lv5() {
    // 1. 5-Level Power System (raw 0..4 -> LV 1..5 MAX) + Cross-Version Practice Max Power
    {
        for (int ver_i = 0; ver_i < 2; ++ver_i) {
            const GameVersion ver = (ver_i == 0) ? GameVersion::V102 : GameVersion::V101;
            const Ddp2RamMap map = default_ddp2_ram_map(ver);
            std::array<uint8_t, 0x20000> ram{};
            ram[map.player_active_off] = 0x01u;
            ram[map.player_active_off + 1u] = 0x01u;
            Ddp2TelemetryTracker trk;
            trk.init(map, {});
            for (uint8_t raw = 0u; raw <= 4u; ++raw) {
                ram[map.power_off] = raw;
                trk.update_from_ram(ram, 0, 0, 59.19, true, 100.0);
                EXPECT(trk.telemetry().power_level == static_cast<int>(raw) + 1);
                EXPECT(trk.telemetry().power_to_max == 4 - static_cast<int>(raw));
            }
            // Verify cross-version practice_apply_max_power writes 4u (LV 5 MAX) to the exact version's offset!
            hw::PgmMachine pm;
            const uint32_t anchor = (ver == GameVersion::V102) ? 0x12608u : 0x12606u;
            pm.bus_write16(0x800000u + anchor, 0x012Cu);
            pm.bus_write8(0x800000u + map.power_off, 1u);
            practice_apply_max_power(pm);
            EXPECT(pm.bus_read8(0x800000u + map.power_off) == 4u);
        }
    }

    // 2. Stage 1 Boss Freeze Guard (boss_flag==0, live Boss CNPC layer==0x0000):
    //    Emergency Guard MUST trim both outer st==2 AND lowest-X st==5 Honeycombs/Bees when occupancy >= 104,
    //    and cancel_arm7_bullets during boss fights MUST cap st==5 <= 30 while cancelling 100% of targeted bullets!
    {
        hw::PgmMachine mach;
        auto& arm = mach.prot();
        const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
        constexpr uint32_t kPoolBase = 0x18000090u;
        constexpr uint32_t kStride   = 0x44u;

        // Populate Stage 1 Boss CNPC at 0x80EFE2 with layer(+0xB0)==0x0000 & HP=120000, while tel.boss_active==false!
        const uint32_t boss_o = 0x800000u + map.entity_table_off;
        mach.bus_write16(boss_o + 0x00u, 0x0004u);
        mach.bus_write16(boss_o + 0xB0u, 0x0000u); // Boss layer!
        mach.bus_write32(boss_o + 0xC6u, 120000u);

        arm.arm_write16(0x18002FA4u, 120u); // P1 x
        arm.arm_write16(0x18002FA6u, 112u); // P1 y

        // Fill 110 slots: 40 st==5 Bees (low X = 10..205) + 70 st==2 bullets (some near outer border)
        for (uint32_t i = 0; i < 40u; ++i) {
            const uint32_t sa = kPoolBase + i * kStride;
            arm.arm_write16(sa + 0x00u, 5u);
            arm.arm_write16(sa + 0x06u, static_cast<uint16_t>(10u + i * 5u));
            arm.arm_write16(sa + 0x08u, 100u);
            arm.arm_write16(0x48001500u + i * 16u, 5u);
        }
        for (uint32_t i = 40u; i < 110u; ++i) {
            const uint32_t sa = kPoolBase + i * kStride;
            arm.arm_write16(sa + 0x00u, 2u);
            arm.arm_write16(sa + 0x06u, static_cast<uint16_t>((i < 52u) ? 15u : 260u));
            arm.arm_write16(sa + 0x08u, 112u);
            arm.arm_write16(sa + 0x10u, static_cast<uint16_t>(-400));
            arm.arm_write16(sa + 0x12u, 0u);
            arm.arm_write16(sa + 0x1Au, 0x0200u);
            arm.arm_write16(0x48001500u + i * 16u, 2u);
        }
        arm.arm_write16(0x18000002u, 110u);
        arm.arm_write16(0x18000006u, 70u);
        arm.arm_write16(0x18000010u, 40u);
        arm.arm_write16(0x48001F02u, 110u);
        arm.arm_write16(0x48001F06u, 70u);
        arm.arm_write16(0x48001F10u, 40u);

        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::Arrange;
        cfg.difficulty = GameDifficulty::Normal;
        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.boss_active = false; // Intentionally false (mimics Stage 1 Boss Taisabachi!)
        tel.lives = 2;

        eng.tick(mach, tel, map, cfg); // Prime
        eng.tick(mach, tel, map, cfg); // Active frame -> Emergency Guard trims safely below 95!
        const uint16_t after_all   = arm.arm_read16(0x18000002u);
        const uint16_t after_honey = arm.arm_read16(0x18000010u);
        EXPECT(after_all <= 94u);
        EXPECT(after_honey < 40u); // Lowest-X st==5 Bees were trimmed to prevent 128/128 lockup!
        EXPECT(arm.arm_read16(0x48001F02u) == after_all);
        EXPECT(arm.arm_read16(0x48001F10u) == after_honey);
    }

    // 3. Arrange Mode Top-of-Screen Bullet Graze Risk-Reward Energy Recovery:
    //    Grazing identical bullets near top of screen (x=390) recovers strictly MORE Energy than at bottom (x=70),
    //    syncs the Energy HUD pixel byte, and activates the TOP GRAZE! HUD indicator!
    {
        auto measure_graze_gain = [](int16_t p1_x, bool& out_top_graze_flag, uint8_t& out_hud_px) -> uint32_t {
            hw::PgmMachine mach;
            auto& arm = mach.prot();
            const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
            mach.bus_write16(0x800000u + map.style_flag_off, 0u); // Energy Style!
            mach.bus_write8(0x800000u + map.score_off - 0x94u, 0x02u); // Energy HUD active marker
            mach.bus_write8(0x800000u + map.score_off - 0x91u, 16u);
            mach.bus_write32(0x800000u + map.energy_off, map.energy_max / 4u); // 25% Energy

            Ddp2GameplayRulesEngine eng;
            eng.reset();
            GameplayRuleConfig cfg{};
            cfg.game_mode = GameMode::Arrange;
            cfg.difficulty = GameDifficulty::Normal;
            Ddp2LiveTelemetry tel{};
            tel.ram_calibrated = true;
            tel.in_game = true;
            tel.is_energy_style = true;
            tel.boss_active = true;
            tel.lives = 2;

            // Let 60-frame run-start full-energy lock expire cleanly
            arm.arm_write16(0x18002FA4u, static_cast<uint16_t>(p1_x));
            arm.arm_write16(0x18002FA6u, 112u);
            for (int f = 0; f < 65; ++f) eng.tick(mach, tel, map, cfg);

            // Reset Energy to 25% and place 2 close-graze enemy bullets (15px away from P1, safely outside 11.5px autobomb!)
            const uint32_t start_e = map.energy_max / 4u;
            mach.bus_write32(0x800000u + map.energy_off, start_e);
            mach.bus_write8(0x800000u + map.score_off - 0x91u, 16u);
            for (uint32_t b = 0; b < 2u; ++b) {
                const uint32_t sa = 0x18000090u + b * 0x44u;
                arm.arm_write16(sa + 0x00u, 2u);
                arm.arm_write16(sa + 0x06u, static_cast<uint16_t>(p1_x));
                arm.arm_write16(sa + 0x08u, static_cast<uint16_t>(112 + (b == 0u ? 15 : -15)));
                arm.arm_write16(sa + 0x10u, static_cast<uint16_t>(-400));
                arm.arm_write16(sa + 0x1Au, 0x0200u);
            }
            arm.arm_write16(0x18000002u, 2u);
            arm.arm_write16(0x18000006u, 2u);
            eng.tick(mach, tel, map, cfg);

            out_top_graze_flag = eng.arrange_top_graze_active();
            out_hud_px = mach.bus_read8(0x800000u + map.score_off - 0x91u);
            const uint32_t end_e = mach.bus_read32(0x800000u + map.energy_off);
            return (end_e > start_e) ? (end_e - start_e) : 0u;
        };

        bool bot_flag = false, top_flag = false;
        uint8_t bot_px = 0, top_px = 0;
        const uint32_t bot_gain = measure_graze_gain(70, bot_flag, bot_px);
        const uint32_t top_gain = measure_graze_gain(390, top_flag, top_px);
        EXPECT(bot_gain > 0u);
        EXPECT(top_gain >= bot_gain * 5u); // Top-of-screen risk-reward recovers drastically faster!
        EXPECT(!bot_flag);
        EXPECT(top_flag);                  // TOP GRAZE! HUD indicator lights up near top of screen!
        EXPECT(top_px > 16u);              // Energy HUD bar pixel byte synced!
    }

    // 4. Universal Level Boss Battle Magnet & Predictive Aiming: Easy 20%, Normal 45%, Hard 70%, Very Hard 100%!
    {
        EXPECT(Ddp2GameplayRulesEngine::boss_magnet_percent(GameDifficulty::Easy)     == 20);
        EXPECT(Ddp2GameplayRulesEngine::boss_magnet_percent(GameDifficulty::Normal)   == 45);
        EXPECT(Ddp2GameplayRulesEngine::boss_magnet_percent(GameDifficulty::Hard)     == 70);
        EXPECT(Ddp2GameplayRulesEngine::boss_magnet_percent(GameDifficulty::VeryHard) == 100);

        const GameDifficulty diffs[4] = {
            GameDifficulty::Easy, GameDifficulty::Normal, GameDifficulty::Hard, GameDifficulty::VeryHard
        };
        const int expected_reaimed[4] = { 4, 9, 14, 20 }; // Exact 20%, 45%, 70%, 100% of 20 boss bullets!

        for (int d = 0; d < 4; ++d) {
            hw::PgmMachine mach;
            auto& arm = mach.prot();
            const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);

            // Active Stage 1 Boss CNPC (layer == 0x0000) with tel.boss_active == false -> still triggers Boss Magnet!
            const uint32_t boss_o = 0x800000u + map.entity_table_off;
            mach.bus_write16(boss_o + 0x00u, 0x0004u);
            mach.bus_write16(boss_o + 0xB0u, 0x0000u);
            mach.bus_write32(boss_o + 0xC6u, 120000u);

            Ddp2GameplayRulesEngine eng;
            eng.reset();
            GameplayRuleConfig cfg{};
            cfg.game_mode = GameMode::Arrange; // Arrange Mode proves Boss Magnet works outside Black/Death Label too!
            cfg.difficulty = diffs[d];
            Ddp2LiveTelemetry tel{};
            tel.ram_calibrated = true;
            tel.in_game = true;
            tel.boss_active = false;
            tel.lives = 2;

            // Prime P1 motion moving upward in Y (vy > 0) so predictive lead-aiming deflects vy strongly positive!
            for (int f = 0; f < 5; ++f) {
                arm.arm_write16(0x18002FA4u, 100u);
                arm.arm_write16(0x18002FA6u, static_cast<uint16_t>(110 + f * 6));
                eng.tick(mach, tel, map, cfg);
            }
            // Spawn 20 fresh native boss bullets aimed straight left/downward (vx = -600, vy = -400) from (340, 110)
            // Any bullet selected by Boss Magnet & Prediction will immediately flip to positive vy (leading P1 upward!)
            for (uint32_t i = 0; i < 20u; ++i) {
                const uint32_t sa = 0x18000090u + i * 0x44u;
                arm.arm_write16(sa + 0x00u, 2u);
                arm.arm_write16(sa + 0x06u, 340u);
                arm.arm_write16(sa + 0x08u, 110u);
                arm.arm_write16(sa + 0x10u, static_cast<uint16_t>(-600));
                arm.arm_write16(sa + 0x12u, static_cast<uint16_t>(-400));
                arm.arm_write16(sa + 0x14u, static_cast<uint16_t>(-600));
                arm.arm_write16(sa + 0x16u, static_cast<uint16_t>(-400));
                arm.arm_write16(sa + 0x18u, 0x9Au);
                arm.arm_write16(sa + 0x1Au, 0x0260u);
            }
            arm.arm_write16(0x18000002u, 20u);
            arm.arm_write16(0x18000006u, 20u);
            eng.tick(mach, tel, map, cfg);

            int reaimed_count = 0;
            for (uint32_t i = 0; i < 20u; ++i) {
                const int16_t vy = static_cast<int16_t>(arm.arm_read16(0x18000090u + i * 0x44u + 0x12u));
                if (vy > 0) ++reaimed_count;
            }
            EXPECT(reaimed_count == expected_reaimed[d]);
        }

        // 4b. Arrange Mode Very Hard 100% Boss Magnet Tracking Edge Cases:
        //     st==4 special boss orb, stationary-bloom delayed launch, wing edge turret (y=2), instant slot reuse,
        //     AND active in-flight homing curve toward P1 on subsequent ticks!
        {
            hw::PgmMachine mach;
            auto& arm = mach.prot();
            const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
            const uint32_t boss_o = 0x800000u + map.entity_table_off;
            mach.bus_write16(boss_o + 0x00u, 0x0004u);
            mach.bus_write16(boss_o + 0xB0u, 0x0000u);
            mach.bus_write32(boss_o + 0xC6u, 120000u);

            Ddp2GameplayRulesEngine eng;
            eng.reset();
            GameplayRuleConfig cfg{};
            cfg.game_mode = GameMode::Arrange; // Boss Magnet Tracking is Arrange-ONLY!
            cfg.difficulty = GameDifficulty::VeryHard;
            Ddp2LiveTelemetry tel{};
            tel.ram_calibrated = true;
            tel.in_game = true;
            tel.boss_active = true;
            tel.lives = 2;

            arm.arm_write16(0x18002FA4u, 80u);
            arm.arm_write16(0x18002FA6u, 180u); // P1 at (80, 180)
            eng.tick(mach, tel, map, cfg);      // Prime

            auto put_slot = [&](uint32_t s, uint16_t st, int16_t x, int16_t y, int16_t vx, int16_t vy) {
                const uint32_t sa = 0x18000090u + s * 0x44u;
                arm.arm_write16(sa + 0x00u, st);
                arm.arm_write16(sa + 0x06u, static_cast<uint16_t>(x));
                arm.arm_write16(sa + 0x08u, static_cast<uint16_t>(y));
                arm.arm_write16(sa + 0x10u, static_cast<uint16_t>(vx));
                arm.arm_write16(sa + 0x12u, static_cast<uint16_t>(vy));
                arm.arm_write16(sa + 0x14u, static_cast<uint16_t>(vx));
                arm.arm_write16(sa + 0x16u, static_cast<uint16_t>(vy));
                arm.arm_write16(sa + 0x1Au, 0x0280u);
            };
            put_slot(0, 4u, 320, 60, +900, -400); // st==4 special boss orb shooting away (+X, -Y)!
            put_slot(1, 2u, 320, 2,  +900, -400); // Wing edge turret (y=2 < 6) shooting away!
            put_slot(2, 2u, 320, 60, 0,    0);    // Stationary bloom frame (vx=0, vy=0)!
            arm.arm_write16(0x18000002u, 3u);
            arm.arm_write16(0x18000006u, 2u);
            arm.arm_write16(0x1800000Au, 1u);
            eng.tick(mach, tel, map, cfg);

            // Slot 0 (st==4) and Slot 1 (wing edge) MUST immediately snap straight toward P1 (-X, +Y)!
            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 0u * 0x44u + 0x10u)) < -200);
            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 0u * 0x44u + 0x12u)) > 200);
            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 1u * 0x44u + 0x10u)) < -200);
            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 1u * 0x44u + 0x12u)) > 200);

            // Frame 2: Slot 2 launches out of bloom (+800, -300) -> MUST be magnet-pointed immediately!
            // AND Slot 1 instantly reuses/teleports >44px to (380, 30) with outward velocity -> MUST re-aim!
            put_slot(2, 2u, 320, 60, +800, -300);
            put_slot(1, 2u, 380, 30, +800, -300);
            // Also move P1 down to Y=24 so Slot 0 (st==4) actively curves downward in-flight!
            const int16_t s0_vy_before = static_cast<int16_t>(arm.arm_read16(0x18000090u + 0u * 0x44u + 0x12u));
            arm.arm_write16(0x18002FA6u, 24u);
            eng.tick(mach, tel, map, cfg);

            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 2u * 0x44u + 0x10u)) < -200); // Delayed launch snapped!
            EXPECT(static_cast<int16_t>(arm.arm_read16(0x18000090u + 1u * 0x44u + 0x10u)) < -200); // Instant reuse snapped!
            const int16_t s0_vy_after = static_cast<int16_t>(arm.arm_read16(0x18000090u + 0u * 0x44u + 0x12u));
            EXPECT(s0_vy_after < s0_vy_before - 20); // Active in-flight magnet curve toward P1's new Y=24!
        }

        // 4c. Non-Arrange modes (Arcade, Recomp Overdrive, Black Label, Death Label) MUST NOT run Boss Magnet Tracking!
        {
            struct ModeCase { GameMode gm; DifficultyMode dm; };
            const ModeCase non_arrange[4] = {
                { GameMode::Arcade,     DifficultyMode::ArcadeOperator },
                { GameMode::Arcade,     DifficultyMode::RecompOverdrive },
                { GameMode::BlackLabel, DifficultyMode::ArcadeOperator },
                { GameMode::DeathLabel, DifficultyMode::ArcadeOperator },
            };
            for (const auto& mc : non_arrange) {
                hw::PgmMachine mach;
                auto& arm = mach.prot();
                const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
                const uint32_t boss_o = 0x800000u + map.entity_table_off;
                mach.bus_write16(boss_o + 0x00u, 0x0004u);
                mach.bus_write16(boss_o + 0xB0u, 0x0000u);
                mach.bus_write32(boss_o + 0xC6u, 120000u);

                Ddp2GameplayRulesEngine eng;
                eng.reset();
                GameplayRuleConfig cfg{};
                cfg.game_mode = mc.gm;
                cfg.difficulty_mode = mc.dm;
                cfg.difficulty = GameDifficulty::VeryHard;
                Ddp2LiveTelemetry tel{};
                tel.ram_calibrated = true;
                tel.in_game = true;
                tel.boss_active = true;
                tel.lives = 2;

                arm.arm_write16(0x18002FA4u, 80u);
                arm.arm_write16(0x18002FA6u, 180u);
                eng.tick(mach, tel, map, cfg); // Prime

                // Boss st==4 orb & wing edge turret shooting away (+900, -400) MUST NOT be boss-magnet-snapped!
                const uint32_t s0 = 0x18000090u;
                const uint32_t s1 = 0x18000090u + 0x44u;
                arm.arm_write16(s0 + 0x00u, 4u); arm.arm_write16(s0 + 0x06u, 320u); arm.arm_write16(s0 + 0x08u, 60u);
                arm.arm_write16(s0 + 0x10u, 900u); arm.arm_write16(s0 + 0x12u, static_cast<uint16_t>(-400)); arm.arm_write16(s0 + 0x1Au, 0x0280u);
                arm.arm_write16(s1 + 0x00u, 2u); arm.arm_write16(s1 + 0x06u, 320u); arm.arm_write16(s1 + 0x08u, 2u);
                arm.arm_write16(s1 + 0x10u, 900u); arm.arm_write16(s1 + 0x12u, static_cast<uint16_t>(-400)); arm.arm_write16(s1 + 0x1Au, 0x0280u);
                arm.arm_write16(0x18000002u, 2u);
                arm.arm_write16(0x18000006u, 1u);
                arm.arm_write16(0x1800000Au, 1u);
                eng.tick(mach, tel, map, cfg);

                EXPECT(static_cast<int16_t>(arm.arm_read16(s0 + 0x10u)) == 900);
                EXPECT(static_cast<int16_t>(arm.arm_read16(s0 + 0x12u)) == -400);
                EXPECT(static_cast<int16_t>(arm.arm_read16(s1 + 0x10u)) == 900);
                EXPECT(static_cast<int16_t>(arm.arm_read16(s1 + 0x12u)) == -400);
            }
        }
    }

    // 5. Arrange Mode FULL 5/5 LIVE Bombs (score_off - 0x92 / -0x91 + capacity bytes) on Fresh Start,
    //    After Using Bombs & Dying, and Across Late ROM Respawn Reset!
    {
        hw::PgmMachine mach;
        const Ddp2RamMap map = default_ddp2_ram_map(GameVersion::V102);
        Ddp2GameplayRulesEngine eng;
        eng.reset();
        GameplayRuleConfig cfg{};
        cfg.game_mode = GameMode::Arrange;
        cfg.difficulty = GameDifficulty::Normal;

        Ddp2LiveTelemetry tel{};
        tel.ram_calibrated = true;
        tel.in_game = true;
        tel.is_energy_style = false;
        tel.boss_active = true;
        tel.stage = 1;
        tel.lives = 2;

        // Fresh run starts with 0 bombs in RAM + Bomb Style HUD (score_off - 0x94 == 0x01) -> MUST lock ALL 4 bytes to 5/5!
        mach.bus_write16(0x800000u + map.style_flag_off, 1u);
        mach.bus_write8(0x800000u + map.lives_off, 2u);
        mach.bus_write8(0x800000u + map.bombs_off, 0u);
        mach.bus_write8(0x800000u + map.bombs_off + 2u, 0u);
        mach.bus_write8(0x800000u + map.score_off - 0x94u, 0x01u); // Bomb Style HUD header
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 0u);    // Live bomb stock
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 0u);    // Live HUD bomb display
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.bombs_off) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.bombs_off + 2u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x91u) == 5u);

        for (int f = 0; f < 15; ++f) eng.tick(mach, tel, map, cfg);
        // Simulate ROM initializing default 3 live bombs at frame 15 -> topped straight back to 5/5!
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 3u);
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 3u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x91u) == 5u);

        // Player manually uses 1 bomb (5 -> 4 in LIVE bomb bytes while capacity bombs_off stays 5!) -> releases start lock cleanly!
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 4u);
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 4u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 4u);

        // Player uses 3 more bombs down to 1 (REAL hardware behavior: bombs_off stays 5, score_off - 0x92/0x91 = 1!),
        // then LOSES A LIFE (lives 2 -> 1) -> LIVE bomb stock & HUD MUST BOTH restore straight to FULL 5/5!
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 1u);
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 1u);
        mach.bus_write8(0x800000u + map.lives_off, 1u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x91u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.bombs_off) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.bombs_off + 2u) == 5u);

        // Simulate ROM resetting live bombs back to default 3 at frame 85 of the respawn animation -> 150f lock keeps FULL 5/5!
        for (int f = 0; f < 85; ++f) eng.tick(mach, tel, map, cfg);
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 3u);
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 3u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 5u);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x91u) == 5u);

        // After ship entry completes (frame 100), player manually fires a bomb (5 -> 4) -> lock releases so it stays 4!
        for (int f = 0; f < 15; ++f) eng.tick(mach, tel, map, cfg);
        mach.bus_write8(0x800000u + map.score_off - 0x92u, 4u);
        mach.bus_write8(0x800000u + map.score_off - 0x91u, 4u);
        eng.tick(mach, tel, map, cfg);
        EXPECT(mach.bus_read8(0x800000u + map.score_off - 0x92u) == 4u);
    }

    // 6. Unified HiDPI Bold Anti-Aliased CJK Font Atlas & 2x Overlay Rendering (JP / KR / TC / SC):
    {
        EXPECT(ui::cjk_hi_glyph_count() == kCjkGlyphCount);
        EXPECT(ui::cjk_hi_glyph_count() >= 1400u);

        // Verify zero empty HiDPI glyphs across all 1,568 codepoints
        for (size_t i = 0; i < kCjkGlyphCount; ++i) {
            const ui::CjkHiGlyph* hg = ui::find_cjk_hi_glyph(kCjkGlyphs[i].codepoint);
            EXPECT(hg != nullptr);
            if (hg) {
                EXPECT(hg->w > 0u && hg->h > 0u && hg->advance > 0u);
            }
        }

        // Render mixed CJK + ASCII across all 4 non-English scripts into a 2x HiDPI overlay buffer
        // and verify smooth anti-aliased multi-level shading (intermediate colors, NOT 1-bit monochrome!)
        constexpr int kW1 = 360, kH1 = 120;
        std::vector<uint32_t> fb1(kW1 * kH1, 0xFF0A1412u);
        std::vector<uint32_t> fb2((kW1 * 2) * (kH1 * 2), 0xFF0A1412u);

        const char* samples[4] = {
            "ゲーム開始 LV5 火力 200%",
            "게임 시작 LV5 화력 200%",
            "開始遊戲 LV5 火力 200%",
            "开始游戏 LV5 火力 200%",
        };
        ui::begin_hidpi_overlay();
        for (int i = 0; i < 4; ++i) {
            const int tw = ui::measure_hi_text(samples[i], ui::HiFontSize::Small);
            EXPECT(tw > 80 && tw < kW1);
            ui::draw_hi_text(fb1.data(), kW1, kH1, 12, 12 + i * 24, samples[i],
                             0xFFFFE57Cu, 0xFFFF9818u, (i == 0) ? ui::HiFontSize::Large : ui::HiFontSize::Small);
        }
        ui::flush_hidpi_overlay(fb2.data(), kW1 * 2, kH1 * 2);

        int bright_px = 0;
        int aa_mid_px = 0;
        for (uint32_t px : fb2) {
            if (px == 0xFF0A1412u) continue;
            const int r = static_cast<int>((px >> 16) & 0xFFu);
            if (r >= 220) ++bright_px;
            else if (r >= 40 && r <= 200) ++aa_mid_px; // Smooth anti-aliased edge pixels!
        }
        EXPECT(bright_px > 500);
        EXPECT(aa_mid_px > 300); // Confirms true anti-aliased TrueType rendering (NOT 1-bit 8-bit bitmap!)
    }

    std::cout << "  [PASS] V1.4 Polish (LV5 Power, Stage 1 Boss Freeze Guard, Top-Graze Energy, Boss Magnet, Full Bombs, HiDPI CJK)\n";
}

} // namespace

int main() {
    std::cout << "Running Milestone 8 (v1.3/v1.4) Unit Tests...\n";
    test_cross_version_ram_autocalibration();
    test_arrange_black_death_label_rules();
    test_cave_slowdown_controller();
    test_arrange_audio_wav_player();
    test_v13_localization_and_cjk_coverage();
    test_tx_hud_exact_lives_bombs_energy();
    test_v14_phase1_tate_triggers_and_energy();
    test_v14_phase2_arm7_bullets_and_firepower();
    test_v14_arrange_mode_mechanics();
    test_v14_boss_freeze_topgraze_bossmagnet_lv5();
    if (g_failures > 0) {
        std::fprintf(stderr, "[FAIL] Milestone 8 tests had %d failure(s).\n", g_failures);
        return 1;
    }
    std::cout << "All Milestone 8 tests PASSED!\n";
    return 0;
}
