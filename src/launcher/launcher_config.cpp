#include "ddp2/launcher_config.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace ddp2 {

namespace {

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1u);
}

std::string to_lower(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

bool parse_bool(const std::string& v, bool fallback) {
    const std::string l = to_lower(v);
    if (l == "1" || l == "true" || l == "on" || l == "yes") return true;
    if (l == "0" || l == "false" || l == "off" || l == "no") return false;
    return fallback;
}

} // namespace

uint32_t game_version_number(GameVersion ver) {
    switch (ver) {
        case GameVersion::V100: return 100u;
        case GameVersion::V101: return 101u;
        case GameVersion::V102: return 102u;
    }
    return 102u;
}

LauncherCatalog build_launcher_catalog(const std::filesystem::path& rom_dir,
                                       const DetectedRomInventory& inventory,
                                       const recomp::RecompModuleDescriptor* const* compiled_modules,
                                       size_t module_count) {
    LauncherCatalog cat;
    cat.rom_dir = rom_dir;
    cat.inventory = inventory;

    const bool has_any_bios = !inventory.bios_versions.empty();

    auto has_ver = [&](GameVersion v) {
        return std::find(inventory.versions.begin(), inventory.versions.end(), v) != inventory.versions.end();
    };
    auto has_reg = [&](GameRegion r) {
        return std::find(inventory.regions.begin(), inventory.regions.end(), r) != inventory.regions.end();
    };

    // Order: V102 -> V101 -> V100, and regions: World, Japan, Hong Kong, Korea, Taiwan, China
    static constexpr GameVersion kVersionOrder[3] = {
        GameVersion::V102, GameVersion::V101, GameVersion::V100
    };
    static constexpr GameRegion kRegionOrder[6] = {
        GameRegion::World, GameRegion::Japan, GameRegion::HongKong,
        GameRegion::Korea, GameRegion::Taiwan, GameRegion::China
    };

    for (GameVersion ver : kVersionOrder) {
        const uint32_t vnum = game_version_number(ver);
        const auto* native_mod = recomp::find_recomp_module(compiled_modules, module_count, vnum, 0u);
        const bool prog_ok = has_ver(ver);

        for (GameRegion reg : kRegionOrder) {
            SetEntryStatus entry;
            entry.spec = get_game_set(ver, reg);
            entry.has_prog_rom = prog_ok;
            entry.has_region_rom = has_reg(reg);
            entry.has_bios = has_any_bios;
            entry.native_module = native_mod;

            if (entry.has_prog_rom && entry.has_region_rom && entry.has_bios) {
                if (native_mod && native_mod->entry_count > 0) {
                    entry.status = SetAvailability::ReadyNative;
                    char buf[96];
                    std::snprintf(buf, sizeof(buf), "NATIVE C++ (%zu fns / %zu insns)",
                                  native_mod->function_count, native_mod->instruction_count);
                    entry.detail = buf;
                    cat.ready_native_count++;
                } else {
                    entry.status = SetAvailability::ReadyShell;
                    entry.detail = "READY (PGM Shell / Run build_recomp to lift)";
                    cat.ready_shell_count++;
                }
            } else {
                entry.status = SetAvailability::MissingRom;
                std::string missing;
                if (!entry.has_bios) {
                    missing += "pgm.zip(BIOS)";
                }
                if (!entry.has_prog_rom) {
                    if (!missing.empty()) missing += ", ";
                    missing += get_program_rom_spec(ver).filename;
                }
                if (!entry.has_region_rom) {
                    if (!missing.empty()) missing += ", ";
                    missing += get_region_prot_rom_spec(reg).filename;
                }
                entry.detail = "Missing: " + missing;
            }
            cat.sets.push_back(std::move(entry));
        }
    }

    return cat;
}

bool load_launcher_config(const std::filesystem::path& path, LauncherConfig& out_cfg) {
    std::ifstream f(path);
    if (!f) return false;

    int cfg_ver = 1;
    std::string line;
    while (std::getline(f, line)) {
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;

        const std::string key = to_lower(trim(t.substr(0, eq)));
        const std::string val = trim(t.substr(eq + 1u));

        if (key == "config_version") {
            cfg_ver = std::atoi(val.c_str());
        } else if (key == "version") {
            if (auto v = parse_version(val)) out_cfg.version = *v;
        } else if (key == "region") {
            if (auto r = parse_region(val)) out_cfg.region = *r;
        } else if (key == "bios") {
            const std::string l = to_lower(val);
            if (l == "v1" || l == "1") out_cfg.bios = PgmBiosVersion::V1;
            else if (l == "v2" || l == "2") out_cfg.bios = PgmBiosVersion::V2;
        } else if (key == "tate") {
            out_cfg.tate_mode = parse_bool(val, out_cfg.tate_mode);
        } else if (key == "tate_rotation") {
            const int tr = std::atoi(val.c_str());
            if (tr >= 0 && tr <= 1) out_cfg.tate_rotation = static_cast<TateRotation>(tr);
        } else if (key == "scale") {
            const int sc = std::atoi(val.c_str());
            if (sc >= 1 && sc <= 4) out_cfg.scale = sc;
        } else if (key == "fullscreen") {
            out_cfg.fullscreen = parse_bool(val, out_cfg.fullscreen);
        } else if (key == "display_zoom") {
            out_cfg.display_zoom_percent = std::clamp(std::atoi(val.c_str()), 75, 150);
        } else if (key == "arcade_aspect") {
            out_cfg.arcade_aspect = parse_bool(val, out_cfg.arcade_aspect);
        } else if (key == "side_gadgets") {
            out_cfg.side_gadgets = parse_bool(val, out_cfg.side_gadgets);
        } else if (key == "integer_scaling") {
            out_cfg.integer_scaling = parse_bool(val, out_cfg.integer_scaling);
        } else if (key == "gfx_filter") {
            const int gf = std::atoi(val.c_str());
            if (gf >= 0 && gf <= 4) out_cfg.gfx_filter = static_cast<GraphicsFilter>(gf);
        } else if (key == "scanlines") {
            const int sm = std::atoi(val.c_str());
            if (sm >= 0 && sm <= 2) out_cfg.scanlines = static_cast<ScanlineMode>(sm);
        } else if (key == "autofire") {
            const int af = std::atoi(val.c_str());
            if (af >= 0 && af <= 4) out_cfg.autofire_rate = static_cast<AutofireRate>(af);
        } else if (key == "game_mode") {
            const int gm = std::atoi(val.c_str());
            if (gm >= 0 && gm <= 3) out_cfg.game_mode = static_cast<GameMode>(gm);
        } else if (key == "slowdown_mode") {
            const int sd = std::atoi(val.c_str());
            if (sd >= 0 && sd <= 3) out_cfg.slowdown_mode = static_cast<SlowdownMode>(sd);
        } else if (key == "firepower_mode") {
            const int fp = std::atoi(val.c_str());
            if (fp >= 0 && fp <= 3) out_cfg.firepower_mode = static_cast<FirepowerMode>(fp);
        } else if (key == "difficulty") {
            const int df = std::atoi(val.c_str());
            if (df >= 0 && df <= 3) out_cfg.difficulty = static_cast<GameDifficulty>(df);
        } else if (key == "difficulty_mode") {
            const int dm = std::atoi(val.c_str());
            if (dm >= 0 && dm <= 2) out_cfg.difficulty_mode = static_cast<DifficultyMode>(dm);
        } else if (key == "starting_lives") {
            out_cfg.starting_lives = std::clamp(std::atoi(val.c_str()), 1, 5);
        } else if (key == "extend_mode") {
            const int em = std::atoi(val.c_str());
            if (em >= 0 && em <= 5) out_cfg.extend_mode = static_cast<ExtendMode>(em);
        } else if (key == "unlock_stage7_tlb") {
            out_cfg.unlock_stage7_tlb = parse_bool(val, out_cfg.unlock_stage7_tlb);
        } else if (key == "language") {
            const int lg = std::atoi(val.c_str());
            if (lg >= 0 && lg <= 5) out_cfg.language = static_cast<UiLanguage>(lg);
        } else if (key == "hitbox_overlay") {
            out_cfg.hitbox_overlay = parse_bool(val, out_cfg.hitbox_overlay);
        } else if (key == "volume") {
            const int vol = std::atoi(val.c_str());
            out_cfg.volume_percent = std::clamp(vol, 0, 100);
        } else if (key == "freeplay") {
            out_cfg.freeplay = parse_bool(val, out_cfg.freeplay);
        } else if (key == "dip_music") {
            out_cfg.dip_music_on = parse_bool(val, out_cfg.dip_music_on);
        } else if (key == "dip_voice") {
            out_cfg.dip_voice_on = parse_bool(val, out_cfg.dip_voice_on);
        } else if (key == "audio") {
            out_cfg.enable_audio = parse_bool(val, out_cfg.enable_audio);
        } else if (key == "hud") {
            out_cfg.show_hud = parse_bool(val, out_cfg.show_hud);
        } else if (key == "prefer_native") {
            out_cfg.prefer_native = parse_bool(val, out_cfg.prefer_native);
        } else {
            out_cfg.input_remap.apply_ini_kv(key, val);
        }
    }

    // One-time migration from pre-v1.3 config files (missing config_version = 2):
    // adopt Fullscreen ON, M2 Sidebars OFF, and Legacy HUD OFF cleanly while preserving all other settings.
    if (cfg_ver < 2) {
        out_cfg.fullscreen = true;
        out_cfg.side_gadgets = false;
        out_cfg.show_hud = false;
    }
    // One-time migration from pre-v1.4 config files (config_version < 3):
    // v1.4 fixed reversed TATE vs Landscape semantics (Landscape = horizontal monitor upright + gadgets,
    // TATE = physically rotated vertical monitor), so invert the legacy boolean to preserve user's layout.
    if (cfg_ver < 3) {
        out_cfg.tate_mode = !out_cfg.tate_mode;
    }
    return true;
}

bool save_launcher_config(const std::filesystem::path& path, const LauncherConfig& cfg) {
    std::ofstream f(path, std::ios::trunc);
    if (!f) return false;

    f << "# DoDonPachi II: Bee Storm (ddp2-recomp) Launcher Configuration\n";
    f << "config_version = 3\n";
    f << "version = " << game_version_number(cfg.version) << "\n";
    f << "region = " << to_lower(region_to_short_code(cfg.region)) << "\n";
    f << "bios = " << (cfg.bios == PgmBiosVersion::V1 ? "v1" : "v2") << "\n";
    f << "tate = " << (cfg.tate_mode ? 1 : 0) << "\n";
    f << "tate_rotation = " << static_cast<int>(cfg.tate_rotation) << "\n";
    f << "scale = " << std::clamp(cfg.scale, 1, 4) << "\n";
    f << "fullscreen = " << (cfg.fullscreen ? 1 : 0) << "\n";
    f << "display_zoom = " << std::clamp(cfg.display_zoom_percent, 75, 150) << "\n";
    f << "arcade_aspect = " << (cfg.arcade_aspect ? 1 : 0) << "\n";
    f << "side_gadgets = " << (cfg.side_gadgets ? 1 : 0) << "\n";
    f << "integer_scaling = " << (cfg.integer_scaling ? 1 : 0) << "\n";
    f << "gfx_filter = " << static_cast<int>(cfg.gfx_filter) << "\n";
    f << "scanlines = " << static_cast<int>(cfg.scanlines) << "\n";
    f << "autofire = " << static_cast<int>(cfg.autofire_rate) << "\n";
    f << "game_mode = " << static_cast<int>(cfg.game_mode) << "\n";
    f << "slowdown_mode = " << static_cast<int>(cfg.slowdown_mode) << "\n";
    f << "firepower_mode = " << static_cast<int>(cfg.firepower_mode) << "\n";
    f << "difficulty = " << static_cast<int>(cfg.difficulty) << "\n";
    f << "difficulty_mode = " << static_cast<int>(cfg.difficulty_mode) << "\n";
    f << "starting_lives = " << std::clamp(cfg.starting_lives, 1, 5) << "\n";
    f << "extend_mode = " << static_cast<int>(cfg.extend_mode) << "\n";
    f << "unlock_stage7_tlb = " << (cfg.unlock_stage7_tlb ? 1 : 0) << "\n";
    f << "language = " << static_cast<int>(cfg.language) << "\n";
    f << "hitbox_overlay = " << (cfg.hitbox_overlay ? 1 : 0) << "\n";
    f << "volume = " << std::clamp(cfg.volume_percent, 0, 100) << "\n";
    f << "freeplay = " << (cfg.freeplay ? 1 : 0) << "\n";
    f << "dip_music = " << (cfg.dip_music_on ? 1 : 0) << "\n";
    f << "dip_voice = " << (cfg.dip_voice_on ? 1 : 0) << "\n";
    f << "audio = " << (cfg.enable_audio ? 1 : 0) << "\n";
    f << "hud = " << (cfg.show_hud ? 1 : 0) << "\n";
    f << "prefer_native = " << (cfg.prefer_native ? 1 : 0) << "\n";
    for (const auto& line : cfg.input_remap.to_ini_lines()) {
        f << line << "\n";
    }
    return f.good();
}

} // namespace ddp2
