#pragma once

#include "ddp2/hw/pgm_machine.h"
#include "ddp2/rom_loader.h"

#include <filesystem>
#include <string>

namespace ddp2 {

struct ShellConfig {
    bool tate_mode = true;         // Default vertical (270 deg CCW) for DoDonPachi II
    int  scale = 2;                // 2x -> 448x896 TATE or 896x448 Landscape
    bool enable_audio = true;
    bool show_hud = true;          // Show compact telemetry bar at top for Milestone 2 boot UAT
    bool freeplay = true;
    std::filesystem::path nvram_path;
    std::filesystem::path trace_out_path;
};

/// Interactive SDL2 Native IGS PGM Hardware Shell (Milestone 2).
class ShellApp {
public:
    ShellApp(const LoadedRomSet& roms, const ShellConfig& config);
    ~ShellApp();

    int run();

private:
    const LoadedRomSet& roms_;
    ShellConfig config_;
    hw::PgmMachine machine_;

    bool tate_mode_ = true;
    bool show_hud_ = true;
    bool paused_ = false;
    bool muted_ = false;
    int  scale_ = 2;
};

} // namespace ddp2
