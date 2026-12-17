#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace ddp2 {

/// Zero-dependency custom Arrange Mode WAV soundtrack player.
/// Automatically discovers `<rom_dir>/music/arrange/track_01.wav` .. `track_20.wav`
/// (or `01.wav`..`20.wav`), decodes PCM 8/16/24/32-bit or IEEE Float 32-bit WAV,
/// resamples cleanly to 44,100 Hz stereo int16, and mixes seamlessly into SDL2 audio!
/// When no custom WAV file exists for a track, returns false so the original ICS2115
/// arcade soundtrack plays untouched.
class ArrangeAudioPlayer {
public:
    static constexpr int kOutputRateHz = 44100;
    static constexpr int kTrackCount   = 20;

    /// Scan `music/arrange/` under `rom_dir` (and optional fallback directory) for WAV tracks.
    /// Returns the number of custom tracks discovered (0..20).
    int scan_directory(const std::filesystem::path& rom_dir,
                       const std::filesystem::path& fallback_dir = {});

    /// Load a single WAV file directly into slot `track_idx` (0..19) — useful for tests too.
    bool load_track_file(int track_idx, const std::filesystem::path& wav_path);

    /// True if a custom Arrange WAV exists on disk for `track_idx` (0..19).
    bool has_track(int track_idx) const;

    /// Number of custom WAV tracks available (0..20).
    int available_track_count() const;

    /// Switch active custom track (loads lazily on first request). Returns true if custom audio is playing.
    bool select_track(int track_idx);

    /// Stop custom Arrange playback (reverts cleanly to arcade ICS2115 audio).
    void stop();

    /// True if custom Arrange audio is currently playing for the active track.
    bool is_playing() const;

    /// Mix `num_frames` stereo int16 frames additively into `dst_stereo_i16` (clamped safely),
    /// with seamless looping and smooth 50ms fade-in on track switch.
    void mix_into(int16_t* dst_stereo_i16, int num_frames, int volume_percent = 100);

    /// Static helper: decode a RIFF/WAVE file into interleaved 44.1 kHz stereo int16 PCM.
    static bool decode_wav_to_44100_stereo(const std::filesystem::path& path,
                                           std::vector<int16_t>& out_stereo);

private:
    mutable std::mutex mtx_;
    std::filesystem::path track_paths_[kTrackCount]{};
    std::vector<int16_t>  loaded_pcm_;
    int                   active_track_ = -1;
    size_t                play_frame_ = 0;
    int                   fade_frames_ = 0;
};

} // namespace ddp2
