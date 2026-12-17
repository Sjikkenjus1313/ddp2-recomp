#pragma once

#include "ddp2/qol.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ddp2 {

struct ScoreboardEntry {
    uint64_t       score = 0;
    int            stage_reached = 1;       // 1..7
    bool           cleared_1cc = false;     // Cleared Stage 6/7 without continuing
    bool           cleared_tlb = false;     // Reached/cleared Stage 7 Hibachi
    GameMode       game_mode = GameMode::Arcade;
    GameDifficulty difficulty = GameDifficulty::Normal;
    int            starting_lives = 3;
    ExtendMode     extend_mode = ExtendMode::Off;
    int            max_chain = 0;
    std::string    date_str;                // YYYY-MM-DD
};

/// Persistent Top-10 Local Scoreboard & 1CC Clear History per ROM set (`<set>_scoreboard.ini`).
class LocalScoreboard {
public:
    static constexpr size_t kMaxEntries = 10;

    bool load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path) const;

    /// Record a completed run. Keeps entries sorted descending by score (capped at Top 10).
    /// Returns 1-based rank if the run entered the Top 10, or 0 otherwise.
    int record_run(const ScoreboardEntry& entry);

    const std::vector<ScoreboardEntry>& entries() const { return entries_; }
    int total_runs() const { return total_runs_; }
    int total_1cc() const { return total_1cc_; }
    int total_tlb() const { return total_tlb_; }
    uint64_t best_score() const { return entries_.empty() ? 0ull : entries_.front().score; }

private:
    std::vector<ScoreboardEntry> entries_;
    int total_runs_ = 0;
    int total_1cc_  = 0;
    int total_tlb_  = 0;
};

/// Return current local date as "YYYY-MM-DD".
std::string current_date_ymd();

} // namespace ddp2
