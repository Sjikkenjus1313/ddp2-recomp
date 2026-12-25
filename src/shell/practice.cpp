#include "ddp2/practice.h"

#include <chrono>
#include <cstdio>
#include <ctime>

namespace ddp2 {

namespace {

// Verified DDP2 68000 Main RAM offsets (calibrated from Bomb & Energy Style savestates)
constexpr uint32_t kAddrInGameActive = 0x815A6Eu; // 0x0101 while P1 is in gameplay (both Bomb & Energy styles)
constexpr uint32_t kAddrShotPower    = 0x81260Bu; // 0..4 (LV 1..LV 5 MAX; 0x812609 on v1.01/v1.00)
constexpr uint32_t kAddrBombStock    = 0x81260Fu; // 0..5 in Bomb Style (0x40 in Energy Style)
constexpr uint32_t kAddrEnergyGauge  = 0x815A20u; // u32 0..0x10000
constexpr uint32_t kAddrLivesLeft    = 0x815A74u; // u8 live reserve ships (0x815A72 is Fighter IDTYPE!)

uint16_t read_ram_be16(const std::array<uint8_t, 0x20000>& ram, uint32_t off) {
    return static_cast<uint16_t>((static_cast<uint16_t>(ram[off]) << 8) | ram[off + 1u]);
}

std::string format_mtime(const std::filesystem::path& p) {
    std::error_code ec;
    const auto ft = std::filesystem::last_write_time(p, ec);
    if (ec) return {};
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &tt);
#else
    localtime_r(&tt, &tm_val);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d-%02d %02d:%02d",
                  tm_val.tm_mon + 1, tm_val.tm_mday, tm_val.tm_hour, tm_val.tm_min);
    return buf;
}

} // namespace

const std::array<PracticePresetMeta, kPracticePresetCount>& practice_preset_catalog() {
    static const std::array<PracticePresetMeta, kPracticePresetCount> kCatalog = {{
        { 0, "ST1",  "Stage 1: Waking of Insects",   1, false },
        { 1, "ST1B", "Stage 1 Boss Drill",           1, true  },
        { 2, "ST2",  "Stage 2: Attack",              2, false },
        { 3, "ST2B", "Stage 2 Boss Drill",           2, true  },
        { 4, "ST3",  "Stage 3: Soar",                3, false },
        { 5, "ST3B", "Stage 3 Boss Drill",           3, true  },
        { 6, "ST4",  "Stage 4: Invasion",            4, false },
        { 7, "ST5",  "Stage 5: Imprisonment",        5, false },
        { 8, "ST6",  "Stage 6: The End",             6, false },
        { 9, "TLB",  "Stage 7: The Truth (Hibachi)", 7, true  },
    }};
    return kCatalog;
}

std::filesystem::path practice_preset_path(const std::filesystem::path& practice_dir,
                                           const std::string& set_name,
                                           int preset_id) {
    if (preset_id < 0 || preset_id >= kPracticePresetCount) preset_id = 0;
    const auto& meta = practice_preset_catalog()[static_cast<size_t>(preset_id)];
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%s_preset_%02d_%s.ddp2state",
                  set_name.c_str(), preset_id, meta.short_tag);
    return practice_dir / buf;
}

std::array<PracticePresetStatus, kPracticePresetCount> scan_practice_presets(
    const std::filesystem::path& practice_dir,
    const std::string& set_name) {
    std::array<PracticePresetStatus, kPracticePresetCount> out{};
    const auto& catalog = practice_preset_catalog();
    std::error_code ec;

    for (int i = 0; i < kPracticePresetCount; ++i) {
        auto& st = out[static_cast<size_t>(i)];
        st.meta = catalog[static_cast<size_t>(i)];
        st.path = practice_preset_path(practice_dir, set_name, i);
        if (std::filesystem::exists(st.path, ec)) {
            st.captured = true;
            st.file_size = std::filesystem::file_size(st.path, ec);
            st.timestamp = format_mtime(st.path);
        }
    }
    return out;
}

bool capture_practice_preset(const hw::PgmMachine& machine,
                             const std::filesystem::path& practice_dir,
                             const std::string& set_name,
                             int preset_id) {
    std::error_code ec;
    std::filesystem::create_directories(practice_dir, ec);
    const auto path = practice_preset_path(practice_dir, set_name, preset_id);
    return machine.save_state_file(path);
}

bool load_practice_preset(hw::PgmMachine& machine,
                          const std::filesystem::path& practice_dir,
                          const std::string& set_name,
                          int preset_id) {
    const auto path = practice_preset_path(practice_dir, set_name, preset_id);
    return machine.load_state_file(path);
}

void practice_apply_max_power(hw::PgmMachine& machine) {
    const auto& ram = machine.main_ram();
    if (read_ram_be16(ram, 0x12608u) == 0x012Cu) {
        machine.bus_write8(0x81260Bu, 4u); // v1.02: LV 5 MAX
    } else if (read_ram_be16(ram, 0x12606u) == 0x012Cu) {
        machine.bus_write8(0x812609u, 4u); // v1.01 / v1.00: LV 5 MAX
    } else {
        machine.bus_write8(kAddrShotPower, 4u);
    }
}

void practice_refill_bombs_and_energy(hw::PgmMachine& machine) {
    const auto& ram = machine.main_ram();
    const bool is_v101 = (read_ram_be16(ram, 0x12606u) == 0x012Cu);
    const uint32_t cap_off = is_v101 ? 0x1260Du : 0x1260Fu;
    const uint32_t hdr_off = is_v101 ? 0x158A6u : 0x159A4u; // score_off - 0x94 (0x01=Bomb, 0x02=Energy)
    const uint32_t eng_off = is_v101 ? 0x15922u : 0x15A20u;
    if (ram[cap_off] <= 5u) {
        machine.bus_write8(0x800000u + cap_off, 5u);
        machine.bus_write8(0x800000u + cap_off + 2u, 5u);
    }
    if (ram[hdr_off] == 0x01u) {
        machine.bus_write8(0x800000u + hdr_off + 2u, 5u); // Live bomb stock
        machine.bus_write8(0x800000u + hdr_off + 3u, 5u); // HUD bomb display
    } else if (ram[hdr_off] == 0x02u) {
        machine.bus_write8(0x800000u + hdr_off + 3u, 64u); // Energy HUD bar 100%
    }
    machine.bus_write32(0x800000u + eng_off, 0x00010000u);
}

void practice_apply_full_lives(hw::PgmMachine& machine) {
    machine.bus_write8(kAddrLivesLeft, 5u);
}

void practice_tick_modifiers(hw::PgmMachine& machine, const PracticeModifiers& mods) {
    if (!mods.invincible_drill) return;
    const auto& ram = machine.main_ram();
    if (ram[kAddrInGameActive - 0x800000u] == 0u && ram[kAddrInGameActive - 0x800000u + 1u] == 0u) return;
    // Keep lives & energy topped up during bullet-pattern study drills
    if (ram[kAddrLivesLeft - 0x800000u] < 3u) {
        machine.bus_write8(kAddrLivesLeft, 3u);
    }
    if (ram[kAddrBombStock - 0x800000u] < 3u) {
        machine.bus_write8(kAddrBombStock, 3u);
    }
    machine.bus_write32(kAddrEnergyGauge, 0x00010000u);
}

} // namespace ddp2
