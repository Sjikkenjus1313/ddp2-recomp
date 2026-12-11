#include "ddp2/replay.h"
#include "ddp2/crc32.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <fstream>

namespace ddp2 {

namespace {

constexpr char kReplayMagic[8] = { 'D', 'D', 'P', '2', 'R', 'E', 'P', '1' };
constexpr uint32_t kReplayFormatVersion = 1u;

void write_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void write_u64(std::vector<uint8_t>& out, uint64_t v) {
    write_u32(out, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    write_u32(out, static_cast<uint32_t>(v >> 32));
}

uint32_t read_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t read_u64(const uint8_t* p) {
    return static_cast<uint64_t>(read_u32(p)) |
           (static_cast<uint64_t>(read_u32(p + 4)) << 32);
}

uint16_t read_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

void write_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

} // namespace

ReplayFrameInput pack_replay_input(const hw::PgmInputState& in, bool rapid_held, AutofireRate rate) {
    ReplayFrameInput pkt{};
    uint16_t p1 = 0;
    if (in.p1_start) p1 |= (1u << 0);
    if (in.p1_up)    p1 |= (1u << 1);
    if (in.p1_down)  p1 |= (1u << 2);
    if (in.p1_left)  p1 |= (1u << 3);
    if (in.p1_right) p1 |= (1u << 4);
    if (in.p1_b1)    p1 |= (1u << 5);
    if (in.p1_b2)    p1 |= (1u << 6);
    if (in.p1_b3)    p1 |= (1u << 7);
    if (in.p1_b4)    p1 |= (1u << 8);

    uint16_t p2 = 0;
    if (in.p2_start) p2 |= (1u << 0);
    if (in.p2_up)    p2 |= (1u << 1);
    if (in.p2_down)  p2 |= (1u << 2);
    if (in.p2_left)  p2 |= (1u << 3);
    if (in.p2_right) p2 |= (1u << 4);
    if (in.p2_b1)    p2 |= (1u << 5);
    if (in.p2_b2)    p2 |= (1u << 6);
    if (in.p2_b3)    p2 |= (1u << 7);
    if (in.p2_b4)    p2 |= (1u << 8);

    uint16_t sys = 0;
    if (in.coin1)         sys |= (1u << 0);
    if (in.coin2)         sys |= (1u << 1);
    if (in.test_btn)      sys |= (1u << 2);
    if (in.service_btn)   sys |= (1u << 3);
    if (in.dip_service)   sys |= (1u << 4);
    if (in.dip_music_off) sys |= (1u << 5);
    if (in.dip_voice_off) sys |= (1u << 6);
    if (in.dip_freeplay)  sys |= (1u << 7);
    if (in.dip_stop)      sys |= (1u << 8);

    pkt.p1_bits = p1;
    pkt.p2_bits = p2;
    pkt.sys_dip_bits = sys;
    pkt.rapid_held = rapid_held ? 1u : 0u;
    pkt.autofire_rate = static_cast<uint8_t>(rate);
    return pkt;
}

void unpack_replay_input(const ReplayFrameInput& pkt, hw::PgmInputState& out_in, bool& out_rapid, AutofireRate& out_rate) {
    out_in.p1_start      = (pkt.p1_bits & (1u << 0)) != 0;
    out_in.p1_up         = (pkt.p1_bits & (1u << 1)) != 0;
    out_in.p1_down       = (pkt.p1_bits & (1u << 2)) != 0;
    out_in.p1_left       = (pkt.p1_bits & (1u << 3)) != 0;
    out_in.p1_right      = (pkt.p1_bits & (1u << 4)) != 0;
    out_in.p1_b1         = (pkt.p1_bits & (1u << 5)) != 0;
    out_in.p1_b2         = (pkt.p1_bits & (1u << 6)) != 0;
    out_in.p1_b3         = (pkt.p1_bits & (1u << 7)) != 0;
    out_in.p1_b4         = (pkt.p1_bits & (1u << 8)) != 0;

    out_in.p2_start      = (pkt.p2_bits & (1u << 0)) != 0;
    out_in.p2_up         = (pkt.p2_bits & (1u << 1)) != 0;
    out_in.p2_down       = (pkt.p2_bits & (1u << 2)) != 0;
    out_in.p2_left       = (pkt.p2_bits & (1u << 3)) != 0;
    out_in.p2_right      = (pkt.p2_bits & (1u << 4)) != 0;
    out_in.p2_b1         = (pkt.p2_bits & (1u << 5)) != 0;
    out_in.p2_b2         = (pkt.p2_bits & (1u << 6)) != 0;
    out_in.p2_b3         = (pkt.p2_bits & (1u << 7)) != 0;
    out_in.p2_b4         = (pkt.p2_bits & (1u << 8)) != 0;

    out_in.coin1         = (pkt.sys_dip_bits & (1u << 0)) != 0;
    out_in.coin2         = (pkt.sys_dip_bits & (1u << 1)) != 0;
    out_in.test_btn      = (pkt.sys_dip_bits & (1u << 2)) != 0;
    out_in.service_btn   = (pkt.sys_dip_bits & (1u << 3)) != 0;
    out_in.dip_service   = (pkt.sys_dip_bits & (1u << 4)) != 0;
    out_in.dip_music_off = (pkt.sys_dip_bits & (1u << 5)) != 0;
    out_in.dip_voice_off = (pkt.sys_dip_bits & (1u << 6)) != 0;
    out_in.dip_freeplay  = (pkt.sys_dip_bits & (1u << 7)) != 0;
    out_in.dip_stop      = (pkt.sys_dip_bits & (1u << 8)) != 0;

    out_rapid = (pkt.rapid_held != 0);
    out_rate = (pkt.autofire_rate <= 4u)
                   ? static_cast<AutofireRate>(pkt.autofire_rate)
                   : AutofireRate::Off;
}

bool ReplayRecorder::start(const hw::PgmMachine& machine,
                           const std::string& set_name,
                           GameVersion version,
                           GameRegion region) {
    initial_state_.clear();
    frames_.clear();
    if (!machine.save_state_to_buffer(initial_state_)) {
        recording_ = false;
        return false;
    }
    set_name_ = set_name;
    version_ = version;
    region_ = region;
    timestamp_utc_ = static_cast<uint64_t>(std::time(nullptr));
    recording_ = true;
    return true;
}

void ReplayRecorder::record_frame(const hw::PgmInputState& in, bool rapid_held, AutofireRate rate) {
    if (!recording_) return;
    frames_.push_back(pack_replay_input(in, rapid_held, rate));
}

bool ReplayRecorder::stop_and_save(const std::filesystem::path& path, uint32_t final_score) {
    if (!recording_) return false;
    recording_ = false;

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    // Header layout (fixed 64 bytes):
    //   [0..7]   Magic "DDP2REP1"
    //   [8..11]  Format version (1)
    //   [12..15] GameVersion (u8), GameRegion (u8), reserved (u16)
    //   [16..31] set_name (16 bytes null-padded)
    //   [32..39] timestamp_utc (u64)
    //   [40..43] initial_state_size (u32)
    //   [44..47] frame_count (u32)
    //   [48..51] final_score (u32)
    //   [52..55] payload_crc32 (u32)
    //   [56..63] reserved (8 bytes)
    std::vector<uint8_t> payload;
    payload.reserve(initial_state_.size() + frames_.size() * 8u);
    payload.insert(payload.end(), initial_state_.begin(), initial_state_.end());
    for (const auto& f : frames_) {
        write_u16(payload, f.p1_bits);
        write_u16(payload, f.p2_bits);
        write_u16(payload, f.sys_dip_bits);
        payload.push_back(f.rapid_held);
        payload.push_back(f.autofire_rate);
    }
    const uint32_t payload_crc = crc32_compute(payload.data(), payload.size());

    std::vector<uint8_t> header;
    header.reserve(64u);
    header.insert(header.end(), kReplayMagic, kReplayMagic + 8);
    write_u32(header, kReplayFormatVersion);
    header.push_back(static_cast<uint8_t>(version_));
    header.push_back(static_cast<uint8_t>(region_));
    header.push_back(0u);
    header.push_back(0u);
    for (size_t i = 0; i < 16u; ++i) {
        header.push_back(i < set_name_.size() ? static_cast<uint8_t>(set_name_[i]) : 0u);
    }
    write_u64(header, timestamp_utc_);
    write_u32(header, static_cast<uint32_t>(initial_state_.size()));
    write_u32(header, static_cast<uint32_t>(frames_.size()));
    write_u32(header, final_score);
    write_u32(header, payload_crc);
    write_u64(header, 0u);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
    out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    return out.good();
}

void ReplayRecorder::cancel() {
    recording_ = false;
    initial_state_.clear();
    frames_.clear();
}

ReplaySummary inspect_replay_file(const std::filesystem::path& path) {
    ReplaySummary s{};
    s.path = path;
    s.filename = path.filename().string();

    std::ifstream f(path, std::ios::binary);
    if (!f) return s;

    uint8_t hdr[64]{};
    if (!f.read(reinterpret_cast<char*>(hdr), 64)) return s;
    if (std::memcmp(hdr, kReplayMagic, 8) != 0) return s;
    if (read_u32(hdr + 8) != kReplayFormatVersion) return s;

    s.version = static_cast<GameVersion>(hdr[12] <= 2u ? hdr[12] : 2u);
    s.region  = static_cast<GameRegion>(hdr[13] <= 5u ? hdr[13] : 5u);
    char namebuf[17]{};
    std::memcpy(namebuf, hdr + 16, 16);
    s.set_name = namebuf;
    s.timestamp_utc = read_u64(hdr + 32);
    s.frame_count   = read_u32(hdr + 44);
    s.final_score   = read_u32(hdr + 48);
    s.valid = true;
    return s;
}

bool ReplayPlayer::load_and_start(const std::filesystem::path& path,
                                  hw::PgmMachine& machine,
                                  std::string* out_error) {
    stop();
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) {
        if (out_error) *out_error = "Could not open replay file.";
        return false;
    }
    const std::streamsize total_size = f.tellg();
    if (total_size < 64) {
        if (out_error) *out_error = "Replay file truncated.";
        return false;
    }
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(static_cast<size_t>(total_size));
    if (!f.read(reinterpret_cast<char*>(data.data()), total_size)) {
        if (out_error) *out_error = "Failed reading replay file.";
        return false;
    }

    if (std::memcmp(data.data(), kReplayMagic, 8) != 0 ||
        read_u32(data.data() + 8) != kReplayFormatVersion) {
        if (out_error) *out_error = "Invalid replay header.";
        return false;
    }

    const uint32_t state_size  = read_u32(data.data() + 40);
    const uint32_t frame_count = read_u32(data.data() + 44);
    const uint32_t expected_crc = read_u32(data.data() + 52);
    const size_t expected_payload = static_cast<size_t>(state_size) + static_cast<size_t>(frame_count) * 8u;
    if (64u + expected_payload != data.size()) {
        if (out_error) *out_error = "Replay payload size mismatch.";
        return false;
    }

    const uint32_t actual_crc = crc32_compute(data.data() + 64u, expected_payload);
    if (actual_crc != expected_crc) {
        if (out_error) *out_error = "Replay CRC32 integrity check failed.";
        return false;
    }

    if (!machine.load_state_from_buffer(data.data() + 64u, state_size)) {
        if (out_error) *out_error = "Failed restoring replay initial state.";
        return false;
    }

    frames_.resize(frame_count);
    const uint8_t* fp = data.data() + 64u + state_size;
    for (uint32_t i = 0; i < frame_count; ++i) {
        frames_[i].p1_bits       = read_u16(fp + 0);
        frames_[i].p2_bits       = read_u16(fp + 2);
        frames_[i].sys_dip_bits  = read_u16(fp + 4);
        frames_[i].rapid_held    = fp[6];
        frames_[i].autofire_rate = fp[7];
        fp += 8;
    }

    summary_ = inspect_replay_file(path);
    index_ = 0;
    playing_ = true;
    return true;
}

bool ReplayPlayer::next_frame(hw::PgmInputState& out_in, bool& out_rapid, AutofireRate& out_rate) {
    if (!playing_ || index_ >= frames_.size()) {
        playing_ = false;
        return false;
    }
    unpack_replay_input(frames_[index_++], out_in, out_rapid, out_rate);
    return true;
}

void ReplayPlayer::stop() {
    playing_ = false;
    index_ = 0;
    frames_.clear();
}

std::vector<ReplaySummary> scan_replays(const std::filesystem::path& replays_dir) {
    std::vector<ReplaySummary> out;
    std::error_code ec;
    if (!std::filesystem::exists(replays_dir, ec)) return out;

    for (const auto& entry : std::filesystem::directory_iterator(replays_dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != ".ddp2rep") continue;
        ReplaySummary s = inspect_replay_file(entry.path());
        if (s.valid) out.push_back(std::move(s));
    }

    std::sort(out.begin(), out.end(), [](const ReplaySummary& a, const ReplaySummary& b) {
        return a.timestamp_utc > b.timestamp_utc;
    });
    return out;
}

} // namespace ddp2
