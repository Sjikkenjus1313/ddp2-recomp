#pragma once

#include "ddp2/hw/pgm_machine.h"
#include "ddp2/qol.h"
#include "ddp2/rom_manifest.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

/// Metadata inspected quickly from a `.ddp2state` file header + filesystem timestamp.
struct StateSlotMeta {
    bool        exists = false;
    uint64_t    frame_count = 0;
    uint32_t    payload_size = 0;
    std::string timestamp_str; // e.g. "2026-12-10 19:05" or "Saved"
};

/// 68000 Main RAM offset map (offsets relative to 0x800000, range 0x00000..0x1FFFF).
/// Zero means unmapped/uncalibrated for a given field.
struct Ddp2RamMap {
    bool     calibrated = false;
    uint32_t player_active_off = 0;     // 16-bit BE != 0 while P1 is in active gameplay
    uint32_t score_off = 0;             // 32-bit BE (or BCD if score_bcd=true)
    bool     score_bcd = false;
    uint32_t stage_start_score_off = 0; // 32-bit BE (same BCD mode as score) native stage-start snapshot
    uint32_t hiscore_off = 0;           // 32-bit BE
    uint32_t stage_off = 0;             // 8-bit stage value (+ stage_base -> 1..7)
    int      stage_base = 1;            // Add to raw byte to get 1..7
    uint32_t power_off = 0;             // 8-bit (0..4 -> Lv 1..5 MAX)
    uint32_t lives_off = 0;             // 8-bit reserve ships
    uint32_t bombs_off = 0;             // 8-bit (0..5 in Bomb Style; 0x40 in Energy Style)
    uint32_t style_flag_off = 0;        // 16-bit BE (0 = Energy Style, != 0 = Bomb Style)
    uint32_t energy_off = 0;            // 16-bit or 32-bit energy/charge gauge (0..energy_max)
    bool     energy_32bit = false;
    uint32_t energy_max = 100;
    uint32_t chain_off = 0;             // 16-bit hit counter
    bool     chain_bcd = false;

    // Boss & Midboss HP tracking: supports direct 16-bit HP override OR calibrated entity table
    uint32_t boss_hp_off = 0;           // Optional direct 16-bit current boss HP
    uint32_t boss_max_hp_off = 0;       // Optional direct 16-bit max HP (if 0, tracked from peak)
    uint32_t boss_active_off = 0;       // 16-bit BE != 0 during Stage Boss encounter
    uint32_t boss_ptr_table_off = 0;    // Up to 12x 32-bit BE pointers to active boss entities
    uint32_t entity_table_off = 0;      // Base of enemy/boss entity pool (for midboss detection)
    uint32_t entity_stride = 0x192u;    // Byte stride between entity structs
    uint32_t entity_count = 16u;        // Number of entity slots to scan for midbosses
    uint32_t entity_hp_field = 0xC6u;   // Signed 32-bit BE HP offset within entity struct
    int32_t  midboss_hp_threshold = 8000;
    uint32_t operator_base_off = 0x03800u; // Base of native IGS operator NVRAM block (0x03800..0x03808)
    uint32_t operator_diff_off = 0;        // Native IGS operator SRAM byte (0x03807: 0=Easy,1=Norm,2=Hard,3=Hardest)
    bool     needs_runtime_calibration = false; // True for v1.01/v1.00 until runtime signature lock completes
    bool     auto_calibrated = false;           // True once runtime multi-signature scanner locked offsets
    bool     p1_block_verified = false;         // True once Player Block (score/lives/energy/boss flag) is verified
    bool     weapon_block_verified = false;     // True once CFIGHTER Weapon Block (power/bombs/style) is verified
    bool     entity_table_verified = false;     // True once Entity Pool / Boss Pointer Table is verified
    bool     operator_nvram_verified = false;   // True once Operator NVRAM header (6x 0x01 + 0x00) is verified
};

/// Persisted All-Time High Score & Per-Stage Personal Best records (`<set>_records.ini`).
struct Ddp2StageRecords {
    static constexpr int kNumStages = 7; // Stages 1..6 + Stage 7 (True Last Boss)
    uint64_t all_time_high_score = 0;
    std::array<uint64_t, kNumStages> stage_best_score{};

    // Live run tracking (reset on new run / stage transition)
    int      active_stage = 1; // 1..7
    uint64_t stage_start_score = 0;
    uint64_t current_stage_score = 0;
    uint64_t current_total_score = 0;
    uint64_t prev_total_score = 0;
};

/// Real-time gameplay & hardware snapshot rendered into the M2-style sidebars.
struct Ddp2LiveTelemetry {
    bool     ram_calibrated = false;
    bool     ram_auto_calibrated = false;
    bool     in_game = false;
    bool     is_energy_style = false; // True in Energy Style (Energy bar active, Bombs OFF); False in Bomb Style (Bombs active, Energy OFF)
    uint64_t score = 0;
    uint64_t hiscore = 0;
    int      stage = 1;            // 1..7
    int      power_level = 1;      // 1..5 (DDP2 has a 5-level shot/laser power system: raw 0..4 -> LV 1..5 MAX)
    int      power_to_max = 4;     // 5 - power_level
    int      lives = 2;            // Reserve ships shown on HUD
    int      bombs = 3;            // Max 5 in Bomb Type
    int      energy_pct = 0;       // 0..100% (Energy Style only; 0 in Bomb Style)
    int      chain_hits = 0;
    bool     boss_active = false;
    bool     boss_is_stage_boss = false;
    int      boss_phase = 1;       // 1 = Phase 1, 2+ = multi-phase boss form
    int      boss_parts_alive = 0;
    int      boss_parts_hp = 0;    // Combined HP of destructible boss sub-parts (wings/turrets)
    int      boss_parts_max_hp = 0;
    int      boss_parts_pct = 0;   // 0..100%
    int      boss_hp = 0;
    int      boss_max_hp = 0;
    int      boss_hp_pct = 0;      // 0..100%

    // Always-available hardware telemetry
    int      sprite_count = 0;
    int      active_voices = 0;
    double   fps = 0.0;
    double   native_ratio = 0.0;
    bool     is_native = false;
    int      slowdown_pct = 0;     // Live CAVE dynamic slowdown reduction (0..38%)
    int      turbo_pct = 0;        // Live Black/Death Label audio-decoupled turbo (+2..+28%)

    // Live Arrange Mode HUD telemetry (Fever/Hyper Break, Point-Blank, Top-Graze, Auto-Shield, Cancels)
    int      arrange_fever_pct = 0;
    bool     arrange_break_active = false;
    bool     arrange_pointblank_active = false;
    bool     arrange_top_graze_active = false;
    bool     arrange_shield_active = false;
    int      arrange_cancels_total = 0;
};

/// Official DoDonPachi II: Bee Storm stage titles (Stages 1..7).
const char* ddp2_stage_name(int stage_1_to_7);

/// Fast header-only inspection of a `.ddp2state` slot file.
bool inspect_state_slot(const std::filesystem::path& path, StateSlotMeta& out);

/// Extract raw 128 KB 68000 Main RAM from a saved `.ddp2state` file (for RAM diff calibration).
bool extract_state_mainram(const std::filesystem::path& path, std::array<uint8_t, 0x20000>& out_ram);

/// Return the built-in calibrated 68000 Main RAM offset map for DoDonPachi II: Bee Storm.
Ddp2RamMap default_ddp2_ram_map(GameVersion ver);

/// Load per-version RAM map: starts from built-in calibrated defaults and applies optional `<rom_dir>/ddp2_rammap.ini` overrides.
Ddp2RamMap load_ddp2_ram_map(const std::filesystem::path& rom_dir, GameVersion ver);

/// Stable INI section key for a (DifficultyMode, GameDifficulty) stage-record bucket (e.g. "op_normal", "rc_hard").
std::string stage_records_bucket_key(DifficultyMode mode, GameDifficulty diff);

/// Mode-aware INI section key (Arcade keeps backward-compatible "op_normal"; Arrange="arr_*", BlackLabel="bl_*", DeathLabel="dl_*").
std::string stage_records_bucket_key(GameMode gmode, DifficultyMode mode, GameDifficulty diff);

/// Load & save per-set stage PB & all-time high score records (default bucket = Arcade Operator Normal).
bool load_stage_records(const std::filesystem::path& path, Ddp2StageRecords& out);
bool save_stage_records(const std::filesystem::path& path, const Ddp2StageRecords& rec);

/// Load, save, or reset stage PB & high score records for a specific (GameMode, DifficultyMode, GameDifficulty) bucket
/// while preserving all other sections inside `<set>_records.ini`.
bool load_stage_records_for(const std::filesystem::path& path,
                            DifficultyMode mode, GameDifficulty diff,
                            Ddp2StageRecords& out,
                            GameMode gmode = GameMode::Arcade);
bool save_stage_records_for(const std::filesystem::path& path,
                            DifficultyMode mode, GameDifficulty diff,
                            const Ddp2StageRecords& rec,
                            GameMode gmode = GameMode::Arcade);
bool reset_stage_records_for(const std::filesystem::path& path,
                             DifficultyMode mode, GameDifficulty diff,
                             GameMode gmode = GameMode::Arcade);

/// Update live telemetry + stage score PB tracking from the active PGM machine.
class Ddp2TelemetryTracker {
public:
    void init(const Ddp2RamMap& map, const std::filesystem::path& records_path,
              DifficultyMode mode = DifficultyMode::ArcadeOperator,
              GameDifficulty diff = GameDifficulty::Normal,
              GameMode gmode = GameMode::Arcade);
    void set_difficulty_bucket(DifficultyMode mode, GameDifficulty diff,
                               GameMode gmode = GameMode::Arcade);
    void reset_current_records();
    void update(const hw::PgmMachine& machine, double fps, bool is_native);
    void update_from_ram(const std::array<uint8_t, 0x20000>& ram,
                         int sprite_count, int active_voices,
                         double fps, bool is_native, double native_ratio);
    /// Synchronize exact P1 reserve lives, bomb stock, style, and Energy bar directly from
    /// IGS023 TX layer VRAM (guaranteed 1:1 match with the game screen across v100/v101/v102!).
    void sync_from_tx_hud(const std::array<uint16_t, 0x2000 / 2>& tx);
    void set_slowdown_pct(int pct) { tel_.slowdown_pct = pct; }
    void set_speed_hud(int slow_pct, int turbo_pct) { tel_.slowdown_pct = slow_pct; tel_.turbo_pct = turbo_pct; }
    void set_arrange_hud(int fever_pct, bool break_active, bool pointblank_active,
                         bool shield_active, int cancels_total, bool top_graze_active = false) {
        tel_.arrange_fever_pct = fever_pct;
        tel_.arrange_break_active = break_active;
        tel_.arrange_pointblank_active = pointblank_active;
        tel_.arrange_top_graze_active = top_graze_active;
        tel_.arrange_shield_active = shield_active;
        tel_.arrange_cancels_total = cancels_total;
    }

    /// Cross-version runtime RAM signature scanner (locks shifted BSS offsets on v1.01/v1.00/any region).
    /// Returns true if Player/Weapon/Operator blocks were newly locked or updated.
    bool auto_calibrate_from_ram(const std::array<uint8_t, 0x20000>& ram);

    void flush_records();

    const Ddp2LiveTelemetry& telemetry() const { return tel_; }
    const Ddp2StageRecords&  records() const { return rec_; }
    const Ddp2RamMap&        ram_map() const { return map_; }
    GameMode                 active_game_mode() const { return active_game_mode_; }
    DifficultyMode           active_diff_mode() const { return active_diff_mode_; }
    GameDifficulty           active_diff() const { return active_diff_; }

private:
    bool scan_weapon_block_from_ram(const std::array<uint8_t, 0x20000>& ram, uint32_t p1_base);
    bool scan_boss_table_from_ram(const std::array<uint8_t, 0x20000>& ram);

    Ddp2RamMap            map_{};
    Ddp2StageRecords      rec_{};
    Ddp2LiveTelemetry     tel_{};
    std::filesystem::path records_path_;
    GameMode              active_game_mode_ = GameMode::Arcade;
    DifficultyMode        active_diff_mode_ = DifficultyMode::ArcadeOperator;
    GameDifficulty        active_diff_ = GameDifficulty::Normal;
    int                   observed_boss_peak_hp_ = 0;
    int                   observed_parts_peak_hp_ = 0;
    int                   prev_valid_boss_hp_ = 0;
    int                   boss_phase_ = 1;
    bool                  prev_boss_is_stage_ = false;
    bool                  locked_stage_core_ = false;
    int                   stage_boss_zero_frames_ = 0;
    int                   stage_boss_sticky_frames_ = 0;
    int                   last_stage_boss_peak_ = 0;
    int                   last_stage_boss_stage_ = 0;
    bool                  records_dirty_ = false;
    bool                  prev_in_game_ = false;
    int                   inactive_grace_frames_ = 0;
    bool                  has_stage_start_baseline_ = false;
    int                   tracked_stage_ = 1;
    uint64_t              last_native_stage_start_ = 0;
    uint32_t              autocal_scan_counter_ = 0;
    bool                  p1_block_locked_ = false;
    bool                  wpn_block_locked_ = false;
    bool                  boss_table_locked_ = false;
};

struct GameplayRuleConfig {
    GameDifficulty difficulty = GameDifficulty::Normal;
    DifficultyMode difficulty_mode = DifficultyMode::ArcadeOperator;
    int            starting_lives = 3; // 1..5
    ExtendMode     extend_mode = ExtendMode::Off;
    bool           unlock_stage7_tlb = false;
    GameMode       game_mode = GameMode::Arcade;
    FirepowerMode  firepower_mode = FirepowerMode::Auto;
};

struct GameplayRuleEvent {
    bool extend_awarded = false;
    int  new_lives = 0;
    bool tlb_unlocked_bonus = false;
    bool arrange_bomb_refilled = false;
    bool arrange_autobomb_triggered = false;
    bool arrange_autobomb_used_energy = false;
    bool arrange_break_activated = false;
    int  arrange_cancel_burst = 0;
    bool run_finished = false;
    uint64_t finished_score = 0;
    int  finished_stage = 1;
    bool finished_1cc = false;
    bool finished_tlb = false;
    int  finished_max_chain = 0;
};

/// Real-time in-game GameMode (Arcade / Arrange / Black Label / Death Label), Difficulty
/// (Arcade Operator SRAM + Recomp Overdrive), Ship-Aware Firepower Balance, ARM7 Dynamic
/// Extra-Bullet Engine (128-slot pool @ 0x18000090), Native Stage-Script Flying-Enemy Multiplier
/// & In-Place Golden Honeycomb Conversion, Starting Lives, Score Extend & Stage 7 TLB engine.
class Ddp2GameplayRulesEngine {
public:
    void reset();

    /// Immediately disarm any 1-frame Arrange native enemy replay overlay and restore the stage script
    /// pointer right after PgmMachine::run_frame() (before pause, savestates, or telemetry reads!).
    void post_frame_cleanup(hw::PgmMachine& machine);

    /// Tick once per emulated frame right after telemetry update.
    GameplayRuleEvent tick(hw::PgmMachine& machine,
                           const Ddp2LiveTelemetry& tel,
                           const Ddp2RamMap& map,
                           const GameplayRuleConfig& cfg);

    /// Always 1.0x across all difficulties so arcade 59.1856 Hz pacing and ICS2115 audio stay rock-steady
    /// (CAVE Dynamic Slowdown is handled cleanly by CaveSlowdownController with decoupled audio!).
    static double tempo_multiplier(GameDifficulty diff);

    /// Next score threshold for an extend given `extends_awarded` (0 if none remaining).
    static uint64_t next_extend_threshold(ExtendMode mode, int extends_awarded);

    /// Arrange Mode built-in bonus extend ladder when user ExtendMode is Off (20M / 60M / 120M / 200M).
    static uint64_t next_arrange_extend_threshold(int extends_awarded);

    /// Arrange Mode minimal difficulty-scaled bullet cancel percentage (Easy 30% -> Normal 22% -> Hard 15% -> Very Hard 10%).
    static int arrange_cancel_percent(GameDifficulty diff);

    /// Arrange Mode difficulty-scaled extra native flying-enemy percentage (Easy +50% / Normal +45% / Hard +40% / Very Hard +35%).
    static int arrange_extra_enemy_percent(GameDifficulty diff);

    /// Arrange Mode Level Boss magnet tracking & predictive aiming rate (Easy 20% / Normal 45% / Hard 70% / Very Hard 100%).
    static int boss_magnet_percent(GameDifficulty diff);

    /// Ship-Aware Firepower bonus percentage (+0..+45%) based on FirepowerMode, GameMode,
    /// Fighter IDTYPE (0=Type-A wide, 1=Type-B narrow, 2=Type-C balanced), and target tier.
    static int ship_firepower_bonus_pct(FirepowerMode mode, GameMode gmode,
                                        int fighter_type, bool is_boss_or_midboss);

    /// Diagnostic counters of extra bullets, honeycombs & replayed native flying enemies during this run.
    uint32_t extra_bullets_spawned() const { return extra_bullets_spawned_; }
    uint32_t honeycombs_spawned() const { return honeycombs_spawned_; }
    uint32_t arrange_extra_enemies_spawned() const { return arrange_extra_enemies_spawned_; }
    int      stage_script_trigger_offset() const { return script_trigger_off_; }

    /// Live Arrange Mode HUD telemetry getters.
    int  arrange_fever_pct() const { return static_cast<int>(arrange_fever_ + 0.5); }
    bool arrange_break_active() const { return arrange_break_frames_ > 0; }
    bool arrange_pointblank_active() const { return arrange_pointblank_; }
    bool arrange_top_graze_active() const { return arrange_top_graze_frames_ > 0; }
    bool arrange_shield_active() const { return arrange_shield_frames_ > 0; }
    int  arrange_cancels_total() const { return arrange_cancels_total_; }

private:
    struct PendingEchoBullet {
        bool     active = false;
        uint8_t  delay_frames = 0;
        bool     is_aimed = false;
        bool     is_predictive = false;
        uint8_t  magnet_ttl = 0;
        uint32_t dwords[17]{}; // Exact 68-byte (0x44) ARM7 bullet template captured at spawn
    };

    struct PendingNativeEnemyReplay {
        bool     active = false;
        uint32_t rec_addr = 0u;     // Exact 22-byte ROM record address inside current stage script
        uint32_t script_start = 0u; // Stage script start guard (drops cleanly on stage transition)
        uint32_t rom_def = 0u;      // CNPC +0x04 pattern ID (ensures crisp formation spacing!)
        uint8_t  delay_frames = 0u;
        uint8_t  retry_frames = 0u;
    };

    struct PatternPace {
        uint32_t rom_def = 0u;
        uint32_t last_frame = 0u;
    };

    void convert_slot_to_honeycomb(hw::Igs027aProt& arm, uint32_t slot_idx,
                                   int16_t bx, int16_t by, uint32_t seed);
    void tick_arrange_native_waves(hw::PgmMachine& machine,
                                   const Ddp2LiveTelemetry& tel,
                                   const GameplayRuleConfig& cfg);
    void tick_arm7_bullet_engine(hw::PgmMachine& machine,
                                 const Ddp2LiveTelemetry& tel,
                                 const GameplayRuleConfig& cfg,
                                 bool has_boss_cnpc);

    int  cancel_arm7_bullets(hw::PgmMachine& machine, bool full_screen,
                             int16_t cx, int16_t cy, double visual_radius,
                             bool spawn_honeycombs = false, int cancel_pct = 100,
                             double guaranteed_radius = 0.0, bool is_boss_fight = false);
    void add_arrange_score_bonus(hw::PgmMachine& machine, const Ddp2RamMap& map, uint64_t bonus_pts);
    void record_pattern_pace(uint32_t rom_def, uint32_t frame);
    uint32_t last_pattern_frame(uint32_t rom_def) const;

    bool     prev_in_game_ = false;
    bool     used_continue_ = false;
    bool     tlb_boost_applied_ = false;
    int      last_applied_op_diff_ = -1;
    uint64_t peak_run_score_ = 0;
    uint64_t prev_score_ = 0;
    int      prev_stage_ = 1;
    int      prev_lives_ = 2;
    int      prev_raw_lives_ = 2;
    int      peak_stage_ = 1;
    int      peak_chain_ = 0;
    int      extends_awarded_ = 0;
    uint32_t prev_energy_raw_ = 0;
    std::array<int32_t, 16> last_ent_hp_{};
    std::array<int32_t, 16> ent_spawn_hp_{};
    std::array<int32_t, 16> ent_dmg_carry_{};
    std::array<bool, 16>    ent_scaled_{};

    // IGS027A ARM7 Enemy Bullet Pool tracker (0x18000090, 128 slots x 0x44 bytes, identical across V100/V101/V102!)
    bool                        arm_pool_primed_ = false;
    std::array<uint16_t, 128>   prev_bullet_state_{};
    std::array<bool, 128>       bullet_cloned_{};
    std::array<bool, 128>       bullet_boss_tagged_{};
    std::array<int16_t, 128>    prev_bullet_x_{};
    std::array<int16_t, 128>    prev_bullet_y_{};
    std::array<uint16_t, 128>   bullet_clone_age_{};
    std::array<uint8_t, 128>    bullet_magnet_frames_{};
    std::array<PendingEchoBullet, 128> echo_queue_{};
    bool                        p1_vel_valid_ = false;
    int16_t                     prev_p1_x_ = 0;
    int16_t                     prev_p1_y_ = 0;
    double                      p1_vx_smooth_ = 0.0;
    double                      p1_vy_smooth_ = 0.0;
    uint32_t                    bullet_wave_phase_ = 0;
    uint32_t                    bullet_spawn_serial_ = 0;
    uint32_t                    extra_bullets_spawned_ = 0;
    uint32_t                    honeycombs_spawned_ = 0;
    uint32_t                    bullet_diag_logs_ = 0;

    // Arrange Mode CAVE-inspired mechanics (Auto-Shield, In-Place Honeycomb Cancels, Fever/Hyper Break, Top-Screen Graze)
    double   arrange_fever_ = 0.0;
    int      arrange_break_frames_ = 0;
    int      arrange_shield_frames_ = 0;
    int      arrange_autobomb_cd_ = 0;
    int      arrange_respawn_lock_frames_ = 0;
    int      arrange_run_start_lock_frames_ = 0;
    int      arrange_combat_grace_frames_ = 0;
    int      arrange_top_graze_frames_ = 0;
    bool     arrange_pointblank_ = false;
    int      arrange_cancels_total_ = 0;
    int      prev_chain_hits_ = 0;
    int      prev_boss_parts_alive_ = 0;
    bool     prev_boss_active_ = false;

    // Arrange Mode Native Stage-Script Flying-Enemy Multiplier (replays authentic 22B ROM records!)
    uint32_t stage_cnpc_base_ = 0u;
    uint32_t prev_stage_script_start_ = 0u;
    uint32_t prev_stage_script_ptr_ = 0u;
    int      script_trigger_off_ = -1;
    int      script_trigger_src_ = 0;
    std::array<uint8_t, 11>  trig_votes_a_{};
    std::array<uint8_t, 11>  trig_votes_b_{};
    std::array<uint8_t, 11>  trig_votes_mono_{};
    std::array<bool, 32>     prev_cnpc_active_{};
    std::array<uint16_t, 32> prev_cnpc_age_{};
    bool     cnpc_snapshot_valid_ = false;
    uint32_t arrange_frame_clock_ = 0u;
    int      arrange_enemy_accum_ = 0;
    uint32_t arrange_extra_enemies_spawned_ = 0u;
    uint32_t arrange_script_diag_logs_ = 0u;
    std::array<PatternPace, 16>              pattern_paces_{};
    std::array<PendingNativeEnemyReplay, 32> native_replay_queue_{};

    // Active 1-frame replay overlay/pointer guard (cleared unconditionally in post_frame_cleanup!)
    bool     replay_armed_ = false;
    uint32_t replay_cnpc_base_ = 0u;
    uint32_t replay_script_start_ = 0u;
    uint32_t replay_rec_addr_ = 0u;
    uint32_t replay_saved_script_ptr_ = 0u;
    uint32_t replay_rom_def_ = 0u;
};

/// CLI helper: compare 68000 Main RAM across two `.ddp2state` files and print candidate addresses.
/// `mode`: "all", "inc", "dec", "val" (with `target_val`).
int run_savestate_ram_diff(const std::filesystem::path& state_a,
                           const std::filesystem::path& state_b,
                           const std::string& mode,
                           uint32_t target_val);

} // namespace ddp2
