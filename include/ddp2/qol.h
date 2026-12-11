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
    SharpPixel  = 0, // Crisp native nearest-neighbor pixels
    Scale2x     = 1, // 2x EPX / AdvMAME edge-directed pixel smoothing
    XbrLite2x   = 2, // 2x diagonal-aware HD pixel upscaler
    CrtPhosphor = 3, // 2x RGB aperture-grille phosphor + bright-bullet bloom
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
        case GraphicsFilter::SharpPixel:  return "Sharp Pixel (1x)";
        case GraphicsFilter::Scale2x:     return "Scale2x (EPX 2x)";
        case GraphicsFilter::XbrLite2x:   return "xBR-Lite HD (2x)";
        case GraphicsFilter::CrtPhosphor: return "CRT Phosphor + Bloom";
    }
    return "Sharp Pixel (1x)";
}

inline const char* graphics_filter_short(GraphicsFilter f) {
    switch (f) {
        case GraphicsFilter::SharpPixel:  return "SHARP";
        case GraphicsFilter::Scale2x:     return "SCALE2X";
        case GraphicsFilter::XbrLite2x:   return "XBR-HD";
        case GraphicsFilter::CrtPhosphor: return "CRT-RGB";
    }
    return "SHARP";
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
