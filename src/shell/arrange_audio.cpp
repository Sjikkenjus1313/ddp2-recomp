#include "ddp2/arrange_audio.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace ddp2 {

namespace {

uint16_t rd_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t rd_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

int16_t clamp_i16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
}

} // namespace

bool ArrangeAudioPlayer::decode_wav_to_44100_stereo(const std::filesystem::path& path,
                                                    std::vector<int16_t>& out_stereo) {
    out_stereo.clear();
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff fsz = f.tellg();
    if (fsz < 44 || fsz > 128ll * 1024ll * 1024ll) return false;

    std::vector<uint8_t> raw(static_cast<size_t>(fsz));
    f.seekg(0, std::ios::beg);
    f.read(reinterpret_cast<char*>(raw.data()), fsz);
    if (f.gcount() != fsz) return false;

    if (std::memcmp(raw.data(), "RIFF", 4) != 0 || std::memcmp(raw.data() + 8, "WAVE", 4) != 0) {
        return false;
    }

    uint16_t audio_fmt = 0;
    uint16_t channels = 0;
    uint32_t sample_rate = 0;
    uint16_t bits_per_sample = 0;
    const uint8_t* pcm_ptr = nullptr;
    uint32_t pcm_bytes = 0;

    size_t pos = 12;
    while (pos + 8 <= raw.size()) {
        const uint32_t csize = rd_le32(raw.data() + pos + 4);
        const size_t data_pos = pos + 8;
        if (data_pos + csize > raw.size()) break;

        if (std::memcmp(raw.data() + pos, "fmt ", 4) == 0 && csize >= 16) {
            audio_fmt       = rd_le16(raw.data() + data_pos + 0);
            channels        = rd_le16(raw.data() + data_pos + 2);
            sample_rate     = rd_le32(raw.data() + data_pos + 4);
            bits_per_sample = rd_le16(raw.data() + data_pos + 14);
            // WAVE_FORMAT_EXTENSIBLE (0xFFFE): read real SubFormat GUID first 2 bytes
            if (audio_fmt == 0xFFFEu && csize >= 40) {
                audio_fmt = rd_le16(raw.data() + data_pos + 24);
            }
        } else if (std::memcmp(raw.data() + pos, "data", 4) == 0) {
            pcm_ptr = raw.data() + data_pos;
            pcm_bytes = csize;
            break;
        }
        pos = data_pos + csize + (csize & 1u);
    }

    if (!pcm_ptr || pcm_bytes == 0 || channels == 0 || channels > 2 || sample_rate < 8000 || sample_rate > 192000) {
        return false;
    }
    const bool is_pcm   = (audio_fmt == 1u);
    const bool is_float = (audio_fmt == 3u && bits_per_sample == 32u);
    if (!is_pcm && !is_float) return false;
    if (is_pcm && bits_per_sample != 8u && bits_per_sample != 16u &&
        bits_per_sample != 24u && bits_per_sample != 32u) {
        return false;
    }

    const uint32_t bytes_per_sample = bits_per_sample / 8u;
    const uint32_t frame_bytes = bytes_per_sample * channels;
    if (frame_bytes == 0) return false;
    const size_t src_frames = pcm_bytes / frame_bytes;
    if (src_frames == 0) return false;

    auto read_sample = [&](size_t frame_idx, uint16_t ch) -> float {
        const uint8_t* p = pcm_ptr + frame_idx * frame_bytes + ch * bytes_per_sample;
        if (is_float) {
            float fv = 0.0f;
            std::memcpy(&fv, p, sizeof(float));
            return std::clamp(fv, -1.0f, 1.0f);
        }
        switch (bits_per_sample) {
            case 8:  return (static_cast<float>(p[0]) - 128.0f) / 128.0f;
            case 16: {
                const int16_t s = static_cast<int16_t>(rd_le16(p));
                return static_cast<float>(s) / 32768.0f;
            }
            case 24: {
                int32_t v = static_cast<int32_t>(p[0])
                          | (static_cast<int32_t>(p[1]) << 8)
                          | (static_cast<int32_t>(p[2]) << 16);
                if (v & 0x800000) v |= ~0xFFFFFF;
                return static_cast<float>(v) / 8388608.0f;
            }
            case 32: {
                const int32_t v = static_cast<int32_t>(rd_le32(p));
                return static_cast<float>(v) / 2147483648.0f;
            }
            default: return 0.0f;
        }
    };

    // Fast path: already 44.1 kHz
    if (sample_rate == static_cast<uint32_t>(kOutputRateHz)) {
        out_stereo.resize(src_frames * 2u);
        for (size_t i = 0; i < src_frames; ++i) {
            const float l = read_sample(i, 0);
            const float r = (channels == 2) ? read_sample(i, 1) : l;
            out_stereo[i * 2u + 0u] = clamp_i16(static_cast<int32_t>(l * 32767.0f));
            out_stereo[i * 2u + 1u] = clamp_i16(static_cast<int32_t>(r * 32767.0f));
        }
        return true;
    }

    // Linear-interpolation resample to 44,100 Hz stereo
    const double ratio = static_cast<double>(sample_rate) / static_cast<double>(kOutputRateHz);
    const size_t dst_frames = static_cast<size_t>(std::max<double>(1.0, static_cast<double>(src_frames) / ratio));
    out_stereo.resize(dst_frames * 2u);
    for (size_t i = 0; i < dst_frames; ++i) {
        const double src_pos = static_cast<double>(i) * ratio;
        const size_t idx0 = std::min(src_frames - 1u, static_cast<size_t>(src_pos));
        const size_t idx1 = std::min(src_frames - 1u, idx0 + 1u);
        const float frac = static_cast<float>(src_pos - static_cast<double>(idx0));

        const float l0 = read_sample(idx0, 0);
        const float l1 = read_sample(idx1, 0);
        const float r0 = (channels == 2) ? read_sample(idx0, 1) : l0;
        const float r1 = (channels == 2) ? read_sample(idx1, 1) : l1;

        const float l = l0 + (l1 - l0) * frac;
        const float r = r0 + (r1 - r0) * frac;
        out_stereo[i * 2u + 0u] = clamp_i16(static_cast<int32_t>(l * 32767.0f));
        out_stereo[i * 2u + 1u] = clamp_i16(static_cast<int32_t>(r * 32767.0f));
    }
    return true;
}

int ArrangeAudioPlayer::scan_directory(const std::filesystem::path& rom_dir,
                                       const std::filesystem::path& fallback_dir) {
    std::lock_guard<std::mutex> lk(mtx_);
    for (int i = 0; i < kTrackCount; ++i) track_paths_[i].clear();
    loaded_pcm_.clear();
    active_track_ = -1;
    play_frame_ = 0;

    std::vector<std::filesystem::path> dirs;
    if (!rom_dir.empty()) dirs.push_back(rom_dir / "music" / "arrange");
    if (!fallback_dir.empty()) dirs.push_back(fallback_dir / "music" / "arrange");
    dirs.push_back(std::filesystem::path("music") / "arrange");

    std::error_code ec;
    int found = 0;
    for (int i = 0; i < kTrackCount; ++i) {
        char n1[32], n2[32];
        std::snprintf(n1, sizeof(n1), "track_%02d.wav", i + 1);
        std::snprintf(n2, sizeof(n2), "%02d.wav", i + 1);
        for (const auto& d : dirs) {
            const auto p1 = d / n1;
            const auto p2 = d / n2;
            if (std::filesystem::is_regular_file(p1, ec)) {
                track_paths_[i] = p1;
                ++found;
                break;
            }
            if (std::filesystem::is_regular_file(p2, ec)) {
                track_paths_[i] = p2;
                ++found;
                break;
            }
        }
    }
    return found;
}

bool ArrangeAudioPlayer::load_track_file(int track_idx, const std::filesystem::path& wav_path) {
    if (track_idx < 0 || track_idx >= kTrackCount) return false;
    std::vector<int16_t> pcm;
    if (!decode_wav_to_44100_stereo(wav_path, pcm)) return false;
    std::lock_guard<std::mutex> lk(mtx_);
    track_paths_[track_idx] = wav_path;
    loaded_pcm_ = std::move(pcm);
    active_track_ = track_idx;
    play_frame_ = 0;
    fade_frames_ = 0;
    return true;
}

bool ArrangeAudioPlayer::has_track(int track_idx) const {
    if (track_idx < 0 || track_idx >= kTrackCount) return false;
    std::lock_guard<std::mutex> lk(mtx_);
    return !track_paths_[track_idx].empty();
}

int ArrangeAudioPlayer::available_track_count() const {
    std::lock_guard<std::mutex> lk(mtx_);
    int n = 0;
    for (int i = 0; i < kTrackCount; ++i) {
        if (!track_paths_[i].empty()) ++n;
    }
    return n;
}

bool ArrangeAudioPlayer::select_track(int track_idx) {
    if (track_idx < 0 || track_idx >= kTrackCount) {
        stop();
        return false;
    }
    std::filesystem::path p;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (active_track_ == track_idx && !loaded_pcm_.empty()) return true;
        p = track_paths_[track_idx];
    }
    if (p.empty()) {
        stop();
        return false;
    }
    std::vector<int16_t> pcm;
    if (!decode_wav_to_44100_stereo(p, pcm)) {
        stop();
        return false;
    }
    std::lock_guard<std::mutex> lk(mtx_);
    loaded_pcm_ = std::move(pcm);
    active_track_ = track_idx;
    play_frame_ = 0;
    fade_frames_ = 0;
    return true;
}

void ArrangeAudioPlayer::stop() {
    std::lock_guard<std::mutex> lk(mtx_);
    active_track_ = -1;
    play_frame_ = 0;
    fade_frames_ = 0;
}

bool ArrangeAudioPlayer::is_playing() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return active_track_ >= 0 && !loaded_pcm_.empty();
}

void ArrangeAudioPlayer::mix_into(int16_t* dst_stereo_i16, int num_frames, int volume_percent) {
    if (!dst_stereo_i16 || num_frames <= 0) return;
    std::lock_guard<std::mutex> lk(mtx_);
    if (active_track_ < 0 || loaded_pcm_.size() < 2u) return;

    const size_t total_frames = loaded_pcm_.size() / 2u;
    const int vol = std::clamp(volume_percent, 0, 100);
    // Mix arrange music at 75% relative headroom so arcade SFX (explosions/lasers/voices) cut cleanly through!
    constexpr int kFadeLen = 2205; // 50 ms smooth fade-in

    for (int i = 0; i < num_frames; ++i) {
        const size_t idx = (play_frame_ % total_frames) * 2u;
        ++play_frame_;
        int gain_num = vol * 75;
        if (fade_frames_ < kFadeLen) {
            gain_num = (gain_num * fade_frames_) / kFadeLen;
            ++fade_frames_;
        }
        const int32_t ml = (static_cast<int32_t>(loaded_pcm_[idx + 0u]) * gain_num) / 10000;
        const int32_t mr = (static_cast<int32_t>(loaded_pcm_[idx + 1u]) * gain_num) / 10000;
        dst_stereo_i16[i * 2 + 0] = clamp_i16(static_cast<int32_t>(dst_stereo_i16[i * 2 + 0]) + ml);
        dst_stereo_i16[i * 2 + 1] = clamp_i16(static_cast<int32_t>(dst_stereo_i16[i * 2 + 1]) + mr);
    }
}

} // namespace ddp2
