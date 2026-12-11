#pragma once

#include "ddp2/launcher_config.h"
#include "ddp2/recomp/m68k_state.h"

#include <filesystem>
#include <optional>
#include <string>

namespace ddp2 {

/// Result of one interactive launcher session.
struct LauncherSelection {
    bool           launch_requested = false;
    LauncherConfig config{};
    const recomp::RecompModuleDescriptor* selected_module = nullptr;
};

/// Interactive SDL2 Multi-Version (100/101/102) & 6-Region Launcher (Milestone 4).
/// Supports Keyboard, SDL2 GameController, Raw USB Joystick, and Mouse input.
class LauncherApp {
public:
    LauncherApp(std::filesystem::path rom_dir,
                const recomp::RecompModuleDescriptor* const* compiled_modules,
                size_t module_count,
                LauncherConfig initial_config);

    /// Display the interactive launcher UI until the user chooses Launch or Quit.
    LauncherSelection run_once();

    /// Full interactive loop: Launcher -> Launch Game -> (Esc) -> Return to Launcher.
    int run_session(const std::filesystem::path& miss_trace_out_path = {},
                    const std::filesystem::path& trace_out_path = {});

private:
    std::filesystem::path rom_dir_;
    std::filesystem::path config_path_;
    const recomp::RecompModuleDescriptor* const* compiled_modules_ = nullptr;
    size_t module_count_ = 0;
    LauncherConfig config_{};
};

} // namespace ddp2
