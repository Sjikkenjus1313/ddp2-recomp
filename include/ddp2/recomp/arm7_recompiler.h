#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2::recomp {

/// Configuration for the optional IGS027A ARM7TDMI (ARMv4T ARM + Thumb) -> C++20 static recompiler.
struct Arm7RecompOptions {
    std::string region_tag = "world";
    std::filesystem::path out_dir;
    std::vector<uint32_t> extra_arm_seeds;
    std::vector<uint32_t> extra_thumb_seeds;
    uint32_t int_crc32 = 0;
    uint32_t ext_crc32 = 0;
};

struct Arm7RecompReport {
    bool   ok = false;
    size_t arm_blocks = 0;
    size_t thumb_blocks = 0;
    size_t arm_insns = 0;
    size_t thumb_insns = 0;
    size_t lifted_fast_insns = 0;
    size_t fallback_insns = 0;
    double elapsed_ms = 0.0;
    std::filesystem::path emitted_cpp;
    std::string error;
};

/// Static recompiler for the IGS027A ARM7TDMI protection MCU (internal 16 KB + external 128 KB ROM).
class Arm7Recompiler {
public:
    Arm7RecompReport recompile(const std::vector<uint8_t>& int_rom,
                               const std::vector<uint8_t>& ext_rom,
                               const Arm7RecompOptions& opts) const;
};

} // namespace ddp2::recomp
