#pragma once

#include <cstddef>
#include <cstdint>

namespace ddp2::recomp {

/// Abstract 24-bit MC68000 bus interface used by statically recompiled native C++ code.
/// Implemented by PgmMachine (production) and FlatMemoryBus (unit/differential tests).
struct IM68kBus {
    virtual ~IM68kBus() = default;
    virtual uint8_t  read8(uint32_t addr) = 0;
    virtual uint16_t read16(uint32_t addr) = 0;
    virtual uint32_t read32(uint32_t addr) = 0;
    virtual void     write8(uint32_t addr, uint8_t val) = 0;
    virtual void     write16(uint32_t addr, uint16_t val) = 0;
    virtual void     write32(uint32_t addr, uint32_t val) = 0;
};

/// Architectural MC68000 CPU state manipulated directly by statically recompiled C++ functions.
struct M68kState {
    uint32_t d[8]{};          // D0..D7
    uint32_t a[8]{};          // A0..A7 (A7 aliases SSP when SR.S=1, USP when SR.S=0)
    uint32_t usp = 0;         // Saved User Stack Pointer (valid when SR.S=1)
    uint32_t ssp = 0;         // Saved Supervisor Stack Pointer (valid when SR.S=0)
    uint32_t pc  = 0;         // 24-bit Program Counter
    uint16_t sr  = 0x2700u;   // Status Register (T, S, IPM, X, N, Z, V, C)
    int32_t  cycles_left = 0; // Remaining cycle budget for current execution slice
    uint8_t  irq_level = 0;   // Pending autovectored IRQ level (0..7)
    bool     stopped = false; // Halted by STOP instruction until interrupt
    bool     exception_taken = false; // Set when an exception/interrupt redirects PC

    // Runtime execution telemetry
    uint64_t native_insns   = 0;
    uint64_t fallback_insns = 0;
};

/// Signature of every statically recompiled native 68000 function/superblock.
using RecompFn = void (*)(M68kState& s, IM68kBus& bus);

/// Single entry in the static dispatch table emitted by `ddp2_recomp`.
struct DispatchEntry {
    uint32_t pc;
    RecompFn fn;
};

/// Metadata descriptor exported by a compiled recompiler output module.
struct RecompModuleDescriptor {
    const char*          set_name;
    uint32_t             version_number; // 100, 101, 102 (or 0 for generic/synthetic)
    uint32_t             cart_crc32;
    uint32_t             bios_crc32;
    const DispatchEntry* entries;
    size_t               entry_count;
    size_t               function_count;
    size_t               instruction_count;
};

/// Single-module entry point (returns default/highest-version compiled module).
const RecompModuleDescriptor* get_compiled_recomp_module();

/// Multi-version registry entry point supplied by generated `recomp_dispatch.cpp`.
const RecompModuleDescriptor* const* get_compiled_recomp_modules(size_t& out_count);

/// Match a compiled module from an array by exact cart_crc32 (if nonzero) or version_number.
inline const RecompModuleDescriptor* find_recomp_module(
    const RecompModuleDescriptor* const* mods,
    size_t count,
    uint32_t version_number,
    uint32_t cart_crc32 = 0u) {
    if (!mods || count == 0u) return nullptr;
    if (cart_crc32 != 0u) {
        for (size_t i = 0; i < count; ++i) {
            if (mods[i] && mods[i]->cart_crc32 == cart_crc32) {
                return mods[i];
            }
        }
    }
    if (version_number != 0u) {
        for (size_t i = 0; i < count; ++i) {
            if (mods[i] && mods[i]->version_number == version_number) {
                return mods[i];
            }
        }
    }
    return nullptr;
}

} // namespace ddp2::recomp
