#pragma once

#include <cstdint>

namespace ddp2 {

/// Frame-accurate shmup autofire cadence (based on ~60 Hz PGM frame rate).
enum class AutofireRate : uint8_t {
    Off   = 0,
    Hz30  = 1, // 1 frame ON, 1 frame OFF (30 shots/sec)
    Hz20  = 2, // 1 frame ON, 2 frames OFF (20 shots/sec)
    Hz15  = 3, // 2 frames ON, 2 frames OFF (15 shots/sec)
    Hz10  = 4, // 3 frames ON, 3 frames OFF (10 shots/sec)
};

enum class ScanlineMode : uint8_t {
    Off    = 0,
    Subtle = 1, // 25% darkening on alternating hardware scanlines
    Arcade = 2, // 50% classic CRT scanlines
};

enum class PracticeSpeed : uint8_t {
    Full    = 0, // 100% (59.19 Hz)
    Half    = 1, // 50% practice slow-motion
    Quarter = 2, // 25% bullet-pattern study speed
};

/// Real-time video upscaling & CRT visual enhancement filter.
enum class GraphicsFilter : uint8_t {
    SharpPixel    = 0, // Crisp native nearest-neighbor pixels
    SharpBilinear = 1, // Ultra-lightweight crisp 2x + GPU linear (zero shimmer, ~0.1ms CPU)
    Scale2x       = 2, // 2x EPX / AdvMAME edge-directed pixel smoothing (multithreaded)
    XbrLite2x     = 3, // 2x diagonal-aware HD pixel upscaler (multithreaded)
    CrtPhosphor   = 4, // 2x RGB aperture-grille phosphor + bright-bullet bloom (multithreaded)
};

/// 4-level in-game Difficulty preset (accessible directly in Launcher & Pause Menu).
enum class GameDifficulty : uint8_t {
    Easy     = 0, // Arcade Operator 0 (Easy) / Recomp Overdrive Novice
    Normal   = 1, // Arcade Operator 1 (Normal) / 100% Pure Arcade
    Hard     = 2, // Arcade Operator 2 (Hard) / Recomp Overdrive Veteran
    VeryHard = 3, // Arcade Operator 3 (Hardest) / Recomp Overdrive Maniac
};

/// Selects which difficulty engine is active (all locked to 59.19 Hz arcade clock).
enum class DifficultyMode : uint8_t {
    ArcadeOperator  = 0, // Genuine 2001 IGS Operator ROM byte (0x803807 = 0..3): bullet speed/density/rank
    RecompOverdrive = 1, // ddp2-recomp custom balance rules (enemy/boss HP, Energy rate, LV2/2-Bomb perks)
    Combined        = 2, // Both IGS Operator ROM difficulty AND Recomp Overdrive rules stacked together
};

/// Score-based Bonus Life (Extend) setting (in addition to Stage 4's hidden 1UP).
enum class ExtendMode : uint8_t {
    Off      = 0, // Arcade pure (no score extends; only Stage 4 hidden 1UP)
    At10M    = 1, // 1UP at 10,000,000 pts
    At20M    = 2, // 1UP at 20,000,000 pts
    At50M    = 3, // 1UP at 50,000,000 pts
    At100M   = 4, // 1UP at 100,000,000 pts
    Every50M = 5, // 1UP every 50,000,000 pts (50M, 100M, 150M, ...)
};

/// High-level Game Mode (works across all 18 ROM versions & 6 regions).
enum class GameMode : uint8_t {
    Arcade     = 0, // Authentic 2001 IGS Arcade ruleset (Operator / Overdrive / Combined)
    Arrange    = 1, // Arrange Mode: LV5 MAX Start, Top-Graze Energy, Stage Bomb Refill, +40% Boss HP, Custom WAV OST
    BlackLabel = 2, // Black Label: CAVE-style Maniac Remix, +35% HP, 1.5x Hyper, TLB Unlocked, Auto CAVE Slowdown
    DeathLabel = 3, // Death Label: Extreme Maniac Tier, +65% HP, 2x Hyper, 2-Bomb Start, TLB, Heavy CAVE Slowdown
};

/// Authentic CAVE-style sprite-density Dynamic Slowdown engine (audio-decoupled!).
enum class SlowdownMode : uint8_t {
    AutoCave = 0, // Active automatically in Black Label (medium) & Death Label (heavy); off in pure Arcade
    Light    = 1, // Gentle CAVE slowdown in any mode (down to ~80% speed under dense bullet curtains)
    Heavy    = 2, // Deep DDP DOJ / Futari Black Label slowdown in any mode (down to ~64% speed)
    Off      = 3, // Strictly locked 100% 59.1856 Hz (no dynamic slowdown)
};

/// Vertical monitor (TATE) rotation direction.
enum class TateRotation : uint8_t {
    Ccw270 = 0, // Standard arcade TATE (270 deg CCW / top-left)
    Cw90   = 1, // Inverted TATE (90 deg CW / top-right)
};

/// Menu UI localization matching the 6 supported ROM regions.
enum class UiLanguage : uint8_t {
    Auto        = 0, // Match selected ROM region automatically
    English     = 1, // World (English)
    Japanese    = 2, // Japan (日本語)
    Korean      = 3, // Korea (한국어)
    TradChinese = 4, // Taiwan / Hong Kong (繁體中文)
    SimpChinese = 5, // China (简体中文)
};

inline const char* autofire_rate_name(AutofireRate r) {
    switch (r) {
        case AutofireRate::Off:  return "OFF";
        case AutofireRate::Hz30: return "30Hz (1on/1off)";
        case AutofireRate::Hz20: return "20Hz (1on/2off)";
        case AutofireRate::Hz15: return "15Hz (2on/2off)";
        case AutofireRate::Hz10: return "10Hz (3on/3off)";
    }
    return "OFF";
}

inline const char* autofire_rate_short(AutofireRate r) {
    switch (r) {
        case AutofireRate::Off:  return "OFF";
        case AutofireRate::Hz30: return "30Hz";
        case AutofireRate::Hz20: return "20Hz";
        case AutofireRate::Hz15: return "15Hz";
        case AutofireRate::Hz10: return "10Hz";
    }
    return "OFF";
}

inline const char* scanline_mode_name(ScanlineMode m) {
    switch (m) {
        case ScanlineMode::Off:    return "OFF";
        case ScanlineMode::Subtle: return "25% Subtle";
        case ScanlineMode::Arcade: return "50% Arcade CRT";
    }
    return "OFF";
}

inline const char* practice_speed_short(PracticeSpeed s) {
    switch (s) {
        case PracticeSpeed::Full:    return "100%";
        case PracticeSpeed::Half:    return "50%";
        case PracticeSpeed::Quarter: return "25%";
    }
    return "100%";
}

inline const char* graphics_filter_name(GraphicsFilter f) {
    switch (f) {
        case GraphicsFilter::SharpPixel:    return "Sharp Pixel (1x)";
        case GraphicsFilter::SharpBilinear: return "Sharp Bilinear (Fast HD)";
        case GraphicsFilter::Scale2x:       return "Scale2x (EPX 2x MT)";
        case GraphicsFilter::XbrLite2x:     return "xBR-Lite HD (2x MT)";
        case GraphicsFilter::CrtPhosphor:   return "CRT Phosphor + Bloom";
    }
    return "Sharp Pixel (1x)";
}

inline const char* graphics_filter_short(GraphicsFilter f) {
    switch (f) {
        case GraphicsFilter::SharpPixel:    return "SHARP";
        case GraphicsFilter::SharpBilinear: return "SHARP-BL";
        case GraphicsFilter::Scale2x:       return "SCALE2X";
        case GraphicsFilter::XbrLite2x:     return "XBR-HD";
        case GraphicsFilter::CrtPhosphor:   return "CRT-RGB";
    }
    return "SHARP";
}

inline const char* difficulty_name(GameDifficulty d) {
    switch (d) {
        case GameDifficulty::Easy:     return "EASY (Novice)";
        case GameDifficulty::Normal:   return "NORMAL (Arcade)";
        case GameDifficulty::Hard:     return "HARD (Veteran)";
        case GameDifficulty::VeryHard: return "VERY HARD (Maniac)";
    }
    return "NORMAL (Arcade)";
}

inline const char* difficulty_short(GameDifficulty d) {
    switch (d) {
        case GameDifficulty::Easy:     return "EASY";
        case GameDifficulty::Normal:   return "NORM";
        case GameDifficulty::Hard:     return "HARD";
        case GameDifficulty::VeryHard: return "V.HARD";
    }
    return "NORM";
}

inline const char* difficulty_mode_name(DifficultyMode m) {
    switch (m) {
        case DifficultyMode::ArcadeOperator:  return "ARCADE (IGS Operator ROM)";
        case DifficultyMode::RecompOverdrive: return "RECOMP (Overdrive Rules)";
        case DifficultyMode::Combined:        return "COMBINED (Operator + Recomp)";
    }
    return "ARCADE (IGS Operator ROM)";
}

inline const char* difficulty_mode_short(DifficultyMode m) {
    switch (m) {
        case DifficultyMode::ArcadeOperator:  return "OP";
        case DifficultyMode::RecompOverdrive: return "RC";
        case DifficultyMode::Combined:        return "OP+RC";
    }
    return "OP";
}

inline const char* extend_mode_name(ExtendMode m) {
    switch (m) {
        case ExtendMode::Off:      return "OFF (Arcade Pure)";
        case ExtendMode::At10M:    return "1UP @ 10,000,000";
        case ExtendMode::At20M:    return "1UP @ 20,000,000";
        case ExtendMode::At50M:    return "1UP @ 50,000,000";
        case ExtendMode::At100M:   return "1UP @ 100,000,000";
        case ExtendMode::Every50M: return "1UP Every 50,000,000";
    }
    return "OFF (Arcade Pure)";
}

inline const char* extend_mode_short(ExtendMode m) {
    switch (m) {
        case ExtendMode::Off:      return "OFF";
        case ExtendMode::At10M:    return "10M";
        case ExtendMode::At20M:    return "20M";
        case ExtendMode::At50M:    return "50M";
        case ExtendMode::At100M:   return "100M";
        case ExtendMode::Every50M: return "EV 50M";
    }
    return "OFF";
}

inline const char* tate_rotation_name(TateRotation r) {
    return (r == TateRotation::Cw90) ? "90 deg CW (Right)" : "270 deg CCW (Left)";
}

inline const char* tate_rotation_short(TateRotation r) {
    return (r == TateRotation::Cw90) ? "90 CW" : "270 CCW";
}

inline const char* ui_language_name(UiLanguage lang) {
    switch (lang) {
        case UiLanguage::Auto:        return "AUTO (Match ROM Region)";
        case UiLanguage::English:     return "English (World)";
        case UiLanguage::Japanese:    return "Japanese (日本語)";
        case UiLanguage::Korean:      return "Korean (한국어)";
        case UiLanguage::TradChinese: return "Trad. Chinese (繁體中文)";
        case UiLanguage::SimpChinese: return "Simp. Chinese (简体中文)";
    }
    return "English (World)";
}

inline const char* ui_language_short(UiLanguage lang) {
    switch (lang) {
        case UiLanguage::Auto:        return "AUTO";
        case UiLanguage::English:     return "EN";
        case UiLanguage::Japanese:    return "JP";
        case UiLanguage::Korean:      return "KR";
        case UiLanguage::TradChinese: return "TC";
        case UiLanguage::SimpChinese: return "SC";
    }
    return "EN";
}

inline const char* game_mode_name(GameMode m) {
    switch (m) {
        case GameMode::Arcade:     return "ARCADE (Original 2001)";
        case GameMode::Arrange:    return "ARRANGE (Max Power / Remix)";
        case GameMode::BlackLabel: return "BLACK LABEL (CAVE Maniac)";
        case GameMode::DeathLabel: return "DEATH LABEL (Ultra Hell)";
    }
    return "ARCADE (Original 2001)";
}

inline const char* game_mode_short(GameMode m) {
    switch (m) {
        case GameMode::Arcade:     return "ARC";
        case GameMode::Arrange:    return "ARR";
        case GameMode::BlackLabel: return "BL";
        case GameMode::DeathLabel: return "DL";
    }
    return "ARC";
}

/// Ship-Aware Firepower Balance setting (balances dense Black/Death Label curtains without sponginess).
enum class FirepowerMode : uint8_t {
    Auto      = 0, // 1.0x in Arcade/Arrange; automatic Ship-Aware Strong balance in Black/Death Label
    Arcade    = 1, // Pure 1.0x original arcade firepower in all modes
    Strong    = 2, // Ship-Aware Strong (+30%/+15% Type-A, +20% Type-B, +25% Type-C) in all modes
    Overdrive = 3, // Ship-Aware Overdrive (+45%/+30% Type-A, +35% Type-B, +40% Type-C)
};

inline const char* firepower_mode_name(FirepowerMode m) {
    switch (m) {
        case FirepowerMode::Auto:      return "AUTO (Ship-Aware BL/DL)";
        case FirepowerMode::Arcade:    return "ARCADE (1.0x Pure)";
        case FirepowerMode::Strong:    return "STRONG (Ship-Aware)";
        case FirepowerMode::Overdrive: return "OVERDRIVE (+35~45%)";
    }
    return "AUTO (Ship-Aware BL/DL)";
}

inline const char* firepower_mode_short(FirepowerMode m) {
    switch (m) {
        case FirepowerMode::Auto:      return "AUTO";
        case FirepowerMode::Arcade:    return "1.0x";
        case FirepowerMode::Strong:    return "STRG";
        case FirepowerMode::Overdrive: return "OVRD";
    }
    return "AUTO";
}

inline const char* slowdown_mode_name(SlowdownMode s) {
    switch (s) {
        case SlowdownMode::AutoCave: return "AUTO (Black/Death Label)";
        case SlowdownMode::Light:    return "LIGHT (80% Floor)";
        case SlowdownMode::Heavy:    return "HEAVY (64% CAVE DOJ)";
        case SlowdownMode::Off:      return "OFF (100% Locked)";
    }
    return "AUTO (Black/Death Label)";
}

inline const char* slowdown_mode_short(SlowdownMode s) {
    switch (s) {
        case SlowdownMode::AutoCave: return "AUTO";
        case SlowdownMode::Light:    return "LIGHT";
        case SlowdownMode::Heavy:    return "HEAVY";
        case SlowdownMode::Off:      return "OFF";
    }
    return "AUTO";
}

/// Authentic CAVE-style sprite-density Dynamic Slowdown controller (locked 59.19 FPS base clock;
/// 100% audio-decoupled so Z80/ICS2115 music stays pitch-perfect under dense bullet curtains!).
class CaveSlowdownController {
public:
    void reset() { smoothed_speed_ = 1.0; }

    /// Base gameplay speed before bullet-curtain slowdown: locked 1.0x (59.1856 Hz) across ALL modes!
    /// Black Label & Death Label intensity comes from genuine ARM7 extra bullets, dynamic pattern drift,
    /// and native bullet velocity scaling — never from artificial FPS speedup.
    static double base_mode_speed(GameMode /*game_mode*/, GameDifficulty /*diff*/) {
        return 1.0;
    }

    double update(int sprite_count, bool in_game, bool boss_active,
                  GameMode game_mode, SlowdownMode slow_mode,
                  GameDifficulty diff = GameDifficulty::Normal) {
        if (!in_game) {
            smoothed_speed_ += (1.0 - smoothed_speed_) * 0.25;
            if (smoothed_speed_ > 0.995 && smoothed_speed_ < 1.005) smoothed_speed_ = 1.0;
            return smoothed_speed_;
        }

        const double base_spd = base_mode_speed(game_mode, diff);
        if (slow_mode == SlowdownMode::Off) {
            smoothed_speed_ += (base_spd - smoothed_speed_) * 0.25;
            if (smoothed_speed_ > base_spd - 0.004 && smoothed_speed_ < base_spd + 0.004) {
                smoothed_speed_ = base_spd;
            }
            return smoothed_speed_;
        }

        // Resolve effective slowdown profile
        int profile = 0; // 0 = off, 1 = light, 2 = medium (Black Label), 3 = heavy (Death Label / Heavy)
        if (slow_mode == SlowdownMode::Light) {
            profile = 1;
        } else if (slow_mode == SlowdownMode::Heavy) {
            profile = 3;
        } else { // AutoCave
            if (game_mode == GameMode::BlackLabel) profile = 2;
            else if (game_mode == GameMode::DeathLabel) profile = 3;
            else profile = 0;
        }

        if (profile == 0) {
            smoothed_speed_ += (base_spd - smoothed_speed_) * 0.25;
            if (smoothed_speed_ > base_spd - 0.004 && smoothed_speed_ < base_spd + 0.004) {
                smoothed_speed_ = base_spd;
            }
            return smoothed_speed_;
        }

        // High-threshold CAVE slowdown: normal waves stay locked 59.19 FPS, and authentic
        // CAVE bullet-curtain slowdown engages smoothly when extra bullets flood the screen!
        const int eff_sprites = sprite_count + (boss_active ? 10 : 0);

        double start_spr = 115.0;
        double full_spr  = 220.0;
        double min_speed = 0.80;
        if (profile == 2) { // Black Label CAVE curve
            start_spr = 115.0;
            full_spr  = 220.0;
            min_speed = (diff == GameDifficulty::VeryHard) ? 0.76 : 0.78;
        } else if (profile == 3) { // Death Label / Heavy CAVE DOJ curve
            start_spr = (game_mode == GameMode::DeathLabel) ? 125.0 : 95.0;
            full_spr  = (game_mode == GameMode::DeathLabel) ? 225.0 : 205.0;
            min_speed = (game_mode == GameMode::DeathLabel) ? 0.70 : 0.66;
        }

        double target = base_spd;
        if (static_cast<double>(eff_sprites) > start_spr) {
            double t = (static_cast<double>(eff_sprites) - start_spr) / (full_spr - start_spr);
            if (t > 1.0) t = 1.0;
            if (t < 0.0) t = 0.0;
            t = t * t * (3.0 - 2.0 * t); // Smoothstep
            target = base_spd - t * (base_spd - min_speed);
        }

        // Asymmetric EMA: fast entry into bullet curtains, smooth release as bullets clear
        const double alpha = (target < smoothed_speed_) ? 0.28 : 0.12;
        smoothed_speed_ += (target - smoothed_speed_) * alpha;
        if (smoothed_speed_ < min_speed) smoothed_speed_ = min_speed;
        if (smoothed_speed_ > base_spd)  smoothed_speed_ = base_spd;
        return smoothed_speed_;
    }

    double speed_factor() const { return smoothed_speed_; }
    bool   active() const { return smoothed_speed_ < 0.985; }
    bool   turbo_active() const { return smoothed_speed_ > 1.015; }
    int    slowdown_percent() const {
        if (smoothed_speed_ >= 1.0) return 0;
        const int pct = static_cast<int>((1.0 - smoothed_speed_) * 100.0 + 0.5);
        return (pct < 0) ? 0 : (pct > 50 ? 50 : pct);
    }
    int    turbo_percent() const {
        if (smoothed_speed_ <= 1.0) return 0;
        const int pct = static_cast<int>((smoothed_speed_ - 1.0) * 100.0 + 0.5);
        return (pct < 0) ? 0 : (pct > 50 ? 50 : pct);
    }

private:
    double smoothed_speed_ = 1.0;
};

/// Deterministic per-frame autofire pulse generator (zero OS timer jitter).
class AutofireGenerator {
public:
    void reset() { counter_ = 0; }

    /// Advance one game frame while the dedicated rapid-fire button is `held`.
    /// Returns true if the virtual Shot (A) button should be asserted this frame.
    bool tick(bool held, AutofireRate rate) {
        if (!held) {
            counter_ = 0;
            return false;
        }
        const uint32_t phase = counter_++;
        switch (rate) {
            case AutofireRate::Off:  return true;               // Acts as normal button when Off
            case AutofireRate::Hz30: return (phase % 2u) == 0u; // 1 on, 1 off
            case AutofireRate::Hz20: return (phase % 3u) == 0u; // 1 on, 2 off
            case AutofireRate::Hz15: return (phase % 4u) < 2u;  // 2 on, 2 off
            case AutofireRate::Hz10: return (phase % 6u) < 3u;  // 3 on, 3 off
        }
        return true;
    }

private:
    uint32_t counter_ = 0;
};

} // namespace ddp2
