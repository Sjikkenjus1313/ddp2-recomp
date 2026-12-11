#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ddp2 {

/// Remappable arcade gameplay & QoL actions (stored using SDL2 scancode & controller button IDs).
enum class BindableAction : uint8_t {
    Up = 0,
    Down,
    Left,
    Right,
    ShotA,           // Shot (tap) / Laser (hold)
    BombB,           // Bomb / Energy Hyper
    RapidC,          // Dedicated Rapid-Fire Shot A (uses Autofire cadence)
    OptionD,         // Button 4 / Option Formation Cycle (ver. 102)
    Start,           // P1 Start (also Option Cycle in ver. 102)
    Coin,            // Insert Coin
    QuickSave,       // Quick-Save active slot
    QuickLoad,       // Quick-Load active slot
    PauseMenu,       // Toggle Pause Menu
    PracticeRestart, // Instant reload of active Practice Preset / Quick-Load
    Count
};

inline constexpr size_t kBindableActionCount = static_cast<size_t>(BindableAction::Count);

/// Single action binding across keyboard (primary + secondary) and gamepad/raw joystick.
/// Negative values (-1) mean unbound.
struct ActionBinding {
    int key_primary = -1;    // SDL_Scancode (USB HID usage ID)
    int key_secondary = -1;  // Optional alternate SDL_Scancode
    int pad_button = -1;     // SDL_GameControllerButton (0..14)
    int raw_joy_button = -1; // Raw USB joystick/arcade stick button index (0..31)
};

/// Full player input binding profile, serializable to/from `ddp2_config.ini`.
struct InputRemapConfig {
    std::array<ActionBinding, kBindableActionCount> bindings{};

    InputRemapConfig() { reset_defaults(); }

    void reset_defaults();

    ActionBinding& binding(BindableAction a) { return bindings[static_cast<size_t>(a)]; }
    const ActionBinding& binding(BindableAction a) const { return bindings[static_cast<size_t>(a)]; }

    /// Apply a `key = value` line from `ddp2_config.ini` (returns true if recognized).
    bool apply_ini_kv(const std::string& key, const std::string& val);

    /// Serialize all non-default or full bindings to `key = value` INI lines.
    std::vector<std::string> to_ini_lines() const;
};

const char* bindable_action_name(BindableAction a);
const char* bindable_action_ini_key(BindableAction a);
std::string scancode_display_name(int sdl_scancode);
std::string pad_button_display_name(int sdl_controller_button);
std::string raw_joy_button_display_name(int joy_button);

} // namespace ddp2
