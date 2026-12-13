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
