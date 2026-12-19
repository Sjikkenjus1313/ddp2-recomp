#include "ddp2/input_remap.h"

#include <cstdio>
#include <cstdlib>

namespace ddp2 {

namespace {

// Standard USB HID / SDL2 scancode constants (kept SDL-header-free for ddp2_hw unit tests)
constexpr int kScA      = 4;
constexpr int kScC      = 6;
constexpr int kScD      = 7;
constexpr int kScF      = 9;
constexpr int kScJ      = 13;
constexpr int kScK      = 14;
constexpr int kScL      = 15;
constexpr int kScP      = 19;
constexpr int kScR      = 21;
constexpr int kScS      = 22;
constexpr int kScV      = 25;
constexpr int kScW      = 26;
constexpr int kScX      = 27;
constexpr int kScZ      = 29;
constexpr int kSc1      = 30;
constexpr int kSc5      = 34;
constexpr int kScReturn = 40;
constexpr int kScEscape = 41;
constexpr int kScTab    = 43;
constexpr int kScSpace  = 44;
constexpr int kScF1     = 58;
constexpr int kScF9     = 66;
constexpr int kScRight  = 79;
constexpr int kScLeft   = 80;
constexpr int kScDown   = 81;
constexpr int kScUp     = 82;
constexpr int kScLShift = 225;

// SDL_GameControllerButton constants
constexpr int kPadA     = 0;
constexpr int kPadB     = 1;
constexpr int kPadX     = 2;
constexpr int kPadY     = 3;
constexpr int kPadBack  = 4;
constexpr int kPadGuide = 5;
constexpr int kPadStart = 6;
constexpr int kPadL3    = 7;
constexpr int kPadR3    = 8;
constexpr int kPadLB    = 9;
constexpr int kPadRB    = 10;
constexpr int kPadUp    = 11;
constexpr int kPadDown  = 12;
constexpr int kPadLeft  = 13;
constexpr int kPadRight = 14;

} // namespace

void InputRemapConfig::reset_defaults() {
    binding(BindableAction::Up)              = { kScUp,     kScW,      kPadUp,    -1 };
    binding(BindableAction::Down)            = { kScDown,   kScS,      kPadDown,  -1 };
    binding(BindableAction::Left)            = { kScLeft,   kScA,      kPadLeft,  -1 };
    binding(BindableAction::Right)           = { kScRight,  kScD,      kPadRight, -1 };
    binding(BindableAction::ShotA)           = { kScZ,      kScJ,      kPadA,      0 };
    binding(BindableAction::BombB)           = { kScX,      kScK,      kPadB,      1 };
    binding(BindableAction::RapidC)          = { kScV,      kScLShift, kPadX,      3 };
    binding(BindableAction::OptionD)         = { kScC,      kScL,      kPadY,      2 };
    binding(BindableAction::Start)           = { kSc1,      kScReturn, kPadStart,  7 };
    binding(BindableAction::Coin)            = { kSc5,      kScTab,    kPadBack,   6 };
    binding(BindableAction::QuickSave)       = { kScF1,     -1,        kPadL3,    -1 };
    binding(BindableAction::QuickLoad)       = { kScF9,     -1,        kPadR3,    -1 };
    binding(BindableAction::PauseMenu)       = { kScEscape, kScP,      kPadGuide, -1 };
    binding(BindableAction::PracticeRestart) = { kScR,      kScF,      kPadLB,    -1 };
    (void)kPadRB;
    (void)kScSpace;
}

const char* bindable_action_name(BindableAction a) {
    switch (a) {
        case BindableAction::Up:              return "Move Up";
        case BindableAction::Down:            return "Move Down";
        case BindableAction::Left:            return "Move Left";
        case BindableAction::Right:           return "Move Right";
        case BindableAction::ShotA:           return "Button A (Shot / Laser)";
        case BindableAction::BombB:           return "Button B (Bomb / Energy)";
        case BindableAction::RapidC:          return "Button C (Rapid-Fire A)";
        case BindableAction::OptionD:         return "Button D (Option / v102)";
        case BindableAction::Start:           return "Player 1 Start";
        case BindableAction::Coin:            return "Insert Coin";
        case BindableAction::QuickSave:       return "Quick-Save Slot";
        case BindableAction::QuickLoad:       return "Quick-Load Slot";
        case BindableAction::PauseMenu:       return "Pause Menu";
        case BindableAction::PracticeRestart: return "Practice Restart";
        case BindableAction::Count:           break;
    }
    return "Unknown";
}

const char* bindable_action_ini_key(BindableAction a) {
    switch (a) {
        case BindableAction::Up:              return "bind_up";
        case BindableAction::Down:            return "bind_down";
        case BindableAction::Left:            return "bind_left";
        case BindableAction::Right:           return "bind_right";
        case BindableAction::ShotA:           return "bind_shot_a";
        case BindableAction::BombB:           return "bind_bomb_b";
        case BindableAction::RapidC:          return "bind_rapid_c";
        case BindableAction::OptionD:         return "bind_option_d";
        case BindableAction::Start:           return "bind_start";
        case BindableAction::Coin:            return "bind_coin";
        case BindableAction::QuickSave:       return "bind_quicksave";
        case BindableAction::QuickLoad:       return "bind_quickload";
        case BindableAction::PauseMenu:       return "bind_pause";
        case BindableAction::PracticeRestart: return "bind_practice_restart";
        case BindableAction::Count:           break;
    }
    return "bind_unknown";
}

bool InputRemapConfig::apply_ini_kv(const std::string& key, const std::string& val) {
    for (size_t i = 0; i < kBindableActionCount; ++i) {
        const auto act = static_cast<BindableAction>(i);
        if (key == bindable_action_ini_key(act)) {
            int k1 = -1, k2 = -1, p = -1, j = -1;
            if (std::sscanf(val.c_str(), "%d,%d,%d,%d", &k1, &k2, &p, &j) == 4) {
                bindings[i] = { k1, k2, p, j };
                return true;
            }
            return false;
        }
    }
    return false;
}

std::vector<std::string> InputRemapConfig::to_ini_lines() const {
    std::vector<std::string> lines;
    lines.reserve(kBindableActionCount);
    for (size_t i = 0; i < kBindableActionCount; ++i) {
        const auto act = static_cast<BindableAction>(i);
        const auto& b = bindings[i];
        char buf[96];
        std::snprintf(buf, sizeof(buf), "%s = %d,%d,%d,%d",
                      bindable_action_ini_key(act),
                      b.key_primary, b.key_secondary, b.pad_button, b.raw_joy_button);
        lines.emplace_back(buf);
    }
    return lines;
}

std::string scancode_display_name(int sc) {
    if (sc < 0) return "---";
    if (sc >= 4 && sc <= 29) {
        char s[2] = { static_cast<char>('A' + (sc - 4)), '\0' };
        return s;
    }
    if (sc >= 30 && sc <= 38) {
        char s[2] = { static_cast<char>('1' + (sc - 30)), '\0' };
        return s;
    }
    if (sc == 39) return "0";
    if (sc >= 58 && sc <= 69) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "F%d", sc - 57);
        return buf;
    }
    switch (sc) {
        case 40:  return "ENTER";
        case 41:  return "ESC";
        case 42:  return "BKSP";
        case 43:  return "TAB";
        case 44:  return "SPACE";
        case 45:  return "-";
        case 46:  return "=";
        case 47:  return "[";
        case 48:  return "]";
        case 51:  return ";";
        case 54:  return ",";
        case 55:  return ".";
        case 56:  return "/";
        case 73:  return "INS";
        case 74:  return "HOME";
        case 75:  return "PGUP";
        case 76:  return "DEL";
        case 77:  return "END";
        case 78:  return "PGDN";
        case 79:  return "RIGHT";
        case 80:  return "LEFT";
        case 81:  return "DOWN";
        case 82:  return "UP";
        case 224: return "LCTRL";
        case 225: return "LSHFT";
        case 226: return "LALT";
        case 228: return "RCTRL";
        case 229: return "RSHFT";
        case 230: return "RALT";
        default: {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "KEY%d", sc);
            return buf;
        }
    }
}

std::string pad_button_display_name(int btn) {
    switch (btn) {
        case 0:  return "PAD A";
        case 1:  return "PAD B";
        case 2:  return "PAD X";
        case 3:  return "PAD Y";
        case 4:  return "BACK";
        case 5:  return "GUIDE";
        case 6:  return "START";
        case 7:  return "L3";
        case 8:  return "R3";
        case 9:  return "LB";
        case 10: return "RB";
        case 11: return "D-UP";
        case 12: return "D-DN";
        case 13: return "D-LT";
        case 14: return "D-RT";
        case kPadTriggerLeft:  return "PAD LT";
        case kPadTriggerRight: return "PAD RT";
        default: return "---";
    }
}

std::string raw_joy_button_display_name(int btn) {
    if (btn < 0) return "---";
    if (btn >= kRawJoyHatBase && btn <= kRawJoyHatBase + 3) {
        static constexpr const char* kHats[4] = { "HAT-U", "HAT-D", "HAT-L", "HAT-R" };
        return kHats[btn - kRawJoyHatBase];
    }
    if (btn >= kRawJoyAxisBase && btn < kRawJoyHatBase) {
        const int axis = (btn - kRawJoyAxisBase) / 2;
        const bool neg = ((btn - kRawJoyAxisBase) & 1) != 0;
        char buf[16];
        std::snprintf(buf, sizeof(buf), "AX%d%c", axis, neg ? '-' : '+');
        return buf;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "JOY%d", btn);
    return buf;
}

} // namespace ddp2
