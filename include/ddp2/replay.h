#pragma once

#include "ddp2/hw/pgm_machine.h"
#include "ddp2/qol.h"
#include "ddp2/rom_manifest.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

/// Compact per-frame deterministic input packet (8 bytes/frame).
struct ReplayFrameInput {
    uint16_t p1_bits = 0;       // start, up, down, left, right, b1..b4
    uint16_t p2_bits = 0;       // start, up, down, left, right, b1..b4
    uint16_t sys_dip_bits = 0;  // coin1, coin2, test, service, dip_service, dip_music_off, dip_voice_off, dip_freeplay, dip_stop
    uint8_t  rapid_held = 0;    // dedicated rapid-fire button held
    uint8_t  autofire_rate = 0; // AutofireRate enum value
};

/// Metadata header of a saved `.ddp2rep` replay file.
struct ReplaySummary {
    std::filesystem::path path;
    std::string filename;
    std::string set_name;
    GameVersion version = GameVersion::V102;
    GameRegion  region  = GameRegion::World;
    uint32_t    frame_count = 0;
    uint32_t    final_score = 0;
    uint64_t    timestamp_utc = 0;
    bool        valid = false;
};

ReplayFrameInput pack_replay_input(const hw::PgmInputState& in, bool rapid_held, AutofireRate rate);
void unpack_replay_input(const ReplayFrameInput& pkt, hw::PgmInputState& out_in, bool& out_rapid, AutofireRate& out_rate);

/// Deterministic replay recorder: snapshots initial machine state + streams inputs per frame.
class ReplayRecorder {
public:
    bool start(const hw::PgmMachine& machine,
               const std::string& set_name,
               GameVersion version,
               GameRegion region);

    void record_frame(const hw::PgmInputState& in, bool rapid_held, AutofireRate rate);

    /// Stop recording and write `.ddp2rep` to `path` with CRC32 integrity protection.
    bool stop_and_save(const std::filesystem::path& path, uint32_t final_score);

    void cancel();

    bool is_recording() const { return recording_; }
    uint32_t frame_count() const { return static_cast<uint32_t>(frames_.size()); }

private:
    bool recording_ = false;
    std::string set_name_;
    GameVersion version_ = GameVersion::V102;
    GameRegion  region_  = GameRegion::World;
    uint64_t    timestamp_utc_ = 0;
    std::vector<uint8_t> initial_state_;
    std::vector<ReplayFrameInput> frames_;
};

/// Deterministic replay player: restores initial snapshot and replays exact per-frame inputs.
class ReplayPlayer {
public:
    bool load_and_start(const std::filesystem::path& path,
                        hw::PgmMachine& machine,
                        std::string* out_error = nullptr);

    /// Advance by one frame and populate inputs. Returns false once replay finishes.
    bool next_frame(hw::PgmInputState& out_in, bool& out_rapid, AutofireRate& out_rate);

    void stop();

    bool is_playing() const { return playing_; }
    uint32_t frame_index() const { return index_; }
    uint32_t total_frames() const { return static_cast<uint32_t>(frames_.size()); }
    const ReplaySummary& summary() const { return summary_; }

private:
    bool playing_ = false;
    uint32_t index_ = 0;
    ReplaySummary summary_{};
    std::vector<ReplayFrameInput> frames_;
};

/// Inspect a single `.ddp2rep` file header without loading the full snapshot.
ReplaySummary inspect_replay_file(const std::filesystem::path& path);

/// Scan `replays_dir` for `.ddp2rep` files (newest first).
std::vector<ReplaySummary> scan_replays(const std::filesystem::path& replays_dir);

} // namespace ddp2
