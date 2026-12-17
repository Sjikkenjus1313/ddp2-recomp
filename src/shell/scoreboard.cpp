#include "ddp2/scoreboard.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace ddp2 {

namespace {

std::string trim_ws(std::string s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1u);
}

} // namespace

std::string current_date_ymd() {
    const std::time_t now = std::time(nullptr);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &now);
#else
    localtime_r(&now, &tm_val);
#endif
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday);
    return buf;
}

bool LocalScoreboard::load(const std::filesystem::path& path) {
    entries_.clear();
    total_runs_ = 0;
    total_1cc_  = 0;
    total_tlb_  = 0;

    std::ifstream f(path);
    if (!f) return false;

    std::string line;
    while (std::getline(f, line)) {
        line = trim_ws(line);
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim_ws(line.substr(0, eq));
        const std::string v = trim_ws(line.substr(eq + 1u));

        if (k == "total_runs") {
            total_runs_ = std::max(0, std::atoi(v.c_str()));
        } else if (k == "total_1cc") {
            total_1cc_ = std::max(0, std::atoi(v.c_str()));
        } else if (k == "total_tlb") {
            total_tlb_ = std::max(0, std::atoi(v.c_str()));
        } else if (k.rfind("run_", 0) == 0) {
            // Format: score|stage|1cc|tlb|diff|lives|extend|chain|date
            std::vector<std::string> cols;
            std::stringstream ss(v);
            std::string item;
            while (std::getline(ss, item, '|')) cols.push_back(item);
            if (cols.size() >= 9u) {
                ScoreboardEntry e{};
                e.score          = std::strtoull(cols[0].c_str(), nullptr, 10);
                e.stage_reached  = std::clamp(std::atoi(cols[1].c_str()), 1, 7);
                e.cleared_1cc    = (std::atoi(cols[2].c_str()) != 0);
                e.cleared_tlb    = (std::atoi(cols[3].c_str()) != 0);
                const int d      = std::clamp(std::atoi(cols[4].c_str()), 0, 3);
                e.difficulty     = static_cast<GameDifficulty>(d);
                e.starting_lives = std::clamp(std::atoi(cols[5].c_str()), 1, 5);
                const int em     = std::clamp(std::atoi(cols[6].c_str()), 0, 5);
                e.extend_mode    = static_cast<ExtendMode>(em);
                e.max_chain      = std::max(0, std::atoi(cols[7].c_str()));
                e.date_str       = cols[8];
                if (cols.size() >= 10u) {
                    const int gm = std::clamp(std::atoi(cols[9].c_str()), 0, 3);
                    e.game_mode  = static_cast<GameMode>(gm);
                }
                if (e.score > 0) entries_.push_back(std::move(e));
            }
        }
    }

    std::sort(entries_.begin(), entries_.end(), [](const ScoreboardEntry& a, const ScoreboardEntry& b) {
        return a.score > b.score;
    });
    if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);
    return true;
}

bool LocalScoreboard::save(const std::filesystem::path& path) const {
    std::ofstream f(path, std::ios::trunc);
    if (!f) return false;
    f << "# DoDonPachi II: Bee Storm - Local Scoreboard & 1CC Clear History\n";
    f << "total_runs = " << total_runs_ << "\n";
    f << "total_1cc = " << total_1cc_ << "\n";
    f << "total_tlb = " << total_tlb_ << "\n";
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        f << "run_" << (i + 1u) << " = "
          << e.score << "|"
          << e.stage_reached << "|"
          << (e.cleared_1cc ? 1 : 0) << "|"
          << (e.cleared_tlb ? 1 : 0) << "|"
          << static_cast<int>(e.difficulty) << "|"
          << e.starting_lives << "|"
          << static_cast<int>(e.extend_mode) << "|"
          << e.max_chain << "|"
          << (e.date_str.empty() ? current_date_ymd() : e.date_str) << "|"
          << static_cast<int>(e.game_mode) << "\n";
    }
    return f.good();
}

int LocalScoreboard::record_run(const ScoreboardEntry& raw) {
    if (raw.score == 0) return 0;

    ScoreboardEntry e = raw;
    if (e.date_str.empty()) e.date_str = current_date_ymd();
    e.stage_reached = std::clamp(e.stage_reached, 1, 7);

    ++total_runs_;
    if (e.cleared_1cc) ++total_1cc_;
    if (e.cleared_tlb) ++total_tlb_;

    entries_.push_back(e);
    std::stable_sort(entries_.begin(), entries_.end(), [](const ScoreboardEntry& a, const ScoreboardEntry& b) {
        return a.score > b.score;
    });
    if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);

    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].score == e.score && entries_[i].date_str == e.date_str &&
            entries_[i].stage_reached == e.stage_reached) {
            return static_cast<int>(i + 1u);
        }
    }
    return 0;
}

} // namespace ddp2
