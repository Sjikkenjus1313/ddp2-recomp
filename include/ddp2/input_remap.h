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

/// Virtual controller/joystick codes stored inside ActionBinding::pad_button / raw_joy_button
/// so analog triggers (XInput LT/RT, DualSense L2/R2) and DirectInput axes map cleanly.
inline constexpr int kPadTriggerLeft  = 100; // SDL_CONTROLLER_AXIS_TRIGGERLEFT  (> threshold)
inline constexpr int kPadTriggerRight = 101; // SDL_CONTROLLER_AXIS_TRIGGERRIGHT (> threshold)
inline constexpr int kRawJoyAxisBase  = 100; // 100 + axis*2 (+), 100 + axis*2 + 1 (-)
inline constexpr int kRawJoyHatBase   = 200; // 200=Up, 201=Down, 202=Left, 203=Right

/// Single action binding across keyboard (primary + secondary) and gamepad/raw joystick.
/// Negative values (-1) mean unbound.
struct ActionBinding {
    int key_primary = -1;    // SDL_Scancode (USB HID usage ID)
    int key_secondary = -1;  // Optional alternate SDL_Scancode
    int pad_button = -1;     // SDL_GameControllerButton (0..14) or kPadTriggerLeft/Right (100..101)
    int raw_joy_button = -1; // Raw USB joystick button (0..63), axis (100..199), or hat (200..203)
};

/// Full player input binding profile, serializable to/from `ddp2_config.ini`.
struct InputRemapConfig {
    std::array<ActionBinding, kBindableActionCount> bindings{};

    InputRemapConfig() { reset_defaults(); }

    void reset_defaults();

    ActionBinding& binding(BindableAction a) { return bindings[static_cast<size_t>(a)]; }
    const ActionBinding& binding(BindableAction a) const { return bindings[static_cast<size_t>(a)]; }

    /// Returns true if any action currently binds the given `pad_button` code (e.g. kPadTriggerRight).
    bool is_pad_button_bound(int pad_code) const {
        if (pad_code < 0) return false;
        for (const auto& b : bindings) {
            if (b.pad_button == pad_code) return true;
        }
        return false;
    }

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
