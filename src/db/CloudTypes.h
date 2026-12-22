#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace retro {

// ---------- Parameter Composite Key (map_size x speed_tier x accel_bps) ----------

struct RunParamKey {
    std::string map_size = "default";   // Dino & Snake: "small" | "medium" | "large"; Tetris/Mario: "default"
    std::string speed_tier = "medium";  // "low" | "medium" | "high" | "extra_high" (Mario always "medium")
    int accel_bps = 100;                // round(accel_alpha * 100), range 0..300 (Mario always 100)

    bool operator==(const RunParamKey& o) const {
        return map_size == o.map_size && speed_tier == o.speed_tier && accel_bps == o.accel_bps;
    }

    bool operator!=(const RunParamKey& o) const {
        return !(*this == o);
    }

    bool operator<(const RunParamKey& o) const {
        if (map_size != o.map_size) return map_size < o.map_size;
        if (speed_tier != o.speed_tier) return speed_tier < o.speed_tier;
        return accel_bps < o.accel_bps;
    }

    std::string ToCanonicalKey() const {
        return map_size + ":" + speed_tier + ":" + std::to_string(accel_bps);
    }

    std::string FormatAccelLabel() const {
        int clamped = std::clamp(accel_bps, 0, 300);
        char buf[24];
        if (clamped % 10 == 0) {
            std::snprintf(buf, sizeof(buf), "%.1fx", static_cast<double>(clamped) / 100.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%.2fx", static_cast<double>(clamped) / 100.0);
        }
        return buf;
    }
};

inline constexpr std::array<int, 9> kPresetAccelBps = {
    0, 50, 75, 100, 125, 150, 200, 250, 300
};

inline bool IsPresetAccelBps(int bps) {
    for (int preset : kPresetAccelBps) {
        if (preset == bps) return true;
    }
    return false;
}

inline int AccelAlphaToBps(float alpha) {
    if (!std::isfinite(alpha)) return 100;
    float clamped = std::clamp(alpha, 0.0f, 3.0f);
    return std::clamp(static_cast<int>(std::lround(clamped * 100.0f)), 0, 300);
}

inline float BpsToAccelAlpha(int bps) {
    return static_cast<float>(std::clamp(bps, 0, 300)) / 100.0f;
}

inline std::string ToLowerAsciiTrimmed(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) start++;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) end--;
    std::string out = raw.substr(start, end - start);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

inline bool GameHasMapSize(const std::string& game_id) {
    std::string g = ToLowerAsciiTrimmed(game_id);
    return g == "dino" || g == "snake";
}

inline RunParamKey StandardParamKeyForGame(const std::string& game_id) {
    if (GameHasMapSize(game_id)) {
        return RunParamKey{"medium", "medium", 100};
    }
    return RunParamKey{"default", "medium", 100};
}

inline RunParamKey NormalizeParamKey(const std::string& game_id, const RunParamKey& raw) {
    std::string g = ToLowerAsciiTrimmed(game_id);
    if (g == "mario") {
        return RunParamKey{"default", "medium", 100};
    }

    RunParamKey out;
    if (GameHasMapSize(g)) {
        std::string m = ToLowerAsciiTrimmed(raw.map_size);
        if (m == "s" || m == "small") out.map_size = "small";
        else if (m == "l" || m == "large" || m == "big") out.map_size = "large";
        else out.map_size = "medium";
    } else {
        out.map_size = "default";
    }

    std::string s = ToLowerAsciiTrimmed(raw.speed_tier);
    if (s == "low" || s == "l") {
        out.speed_tier = "low";
    } else if (s == "high" || s == "h") {
        out.speed_tier = "high";
    } else if (s == "extra_high" || s == "extra-high" || s == "extrahigh" || s == "xhigh" || s == "extra" || s == "eh") {
        out.speed_tier = "extra_high";
    } else {
        out.speed_tier = "medium";
    }

    out.accel_bps = std::clamp(raw.accel_bps, 0, 300);
    return out;
}

inline bool IsStandardRankedConfig(const std::string& game_id, const RunParamKey& raw) {
    return NormalizeParamKey(game_id, raw) == StandardParamKeyForGame(game_id);
}

// ---------- Pure Integer UTC+8 ISO Week Engine (matches cloud/src/index.ts) ----------

struct WeekInfo {
    std::string week_id;             // e.g. "2026-W51"
    int64_t seconds_until_reset = 0; // Always in [1, 604800]
    int64_t server_time = 0;         // Unix epoch seconds
};

namespace detail {

inline int64_t FloorDiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    int64_t r = a % b;
    if (r < 0) q--;
    return q;
}

struct CivilDate {
    int64_t year = 1970;
    int month = 1;
    int day = 1;
};

// Howard Hinnant civil-from-days algorithm (pure integer, timezone-independent)
inline CivilDate CivilFromDays(int64_t z) {
    z += 719468;
    int64_t era = FloorDiv(z, 146097);
    int64_t doe = z - era * 146097; // [0, 146096]
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; // [0, 399]
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100); // [0, 365]
    int64_t mp = (5 * doy + 2) / 153; // [0, 11]
    int d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1); // [1, 31]
    int m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);    // [1, 12]
    y += (m <= 2 ? 1 : 0);
    return CivilDate{y, m, d};
}

inline int64_t DaysFromCivil(int64_t y, int m, int d) {
    y -= (m <= 2 ? 1 : 0);
    int64_t era = FloorDiv(y, 400);
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

} // namespace detail

inline WeekInfo ComputeUtc8WeekInfo(int64_t unix_sec) {
    int64_t cst_sec = unix_sec + 8LL * 3600LL;
    int64_t days = detail::FloorDiv(cst_sec, 86400LL);
    int64_t sec_of_day = cst_sec - days * 86400LL;
    int64_t mon0 = (((days + 3) % 7) + 7) % 7; // 0 = Monday .. 6 = Sunday
    int64_t seconds_until_reset = (7 - mon0) * 86400LL - sec_of_day;

    int64_t thu_days = days + (3 - mon0);
    detail::CivilDate thu_civil = detail::CivilFromDays(thu_days);
    int64_t jan1_days = detail::DaysFromCivil(thu_civil.year, 1, 1);
    int64_t iso_week = detail::FloorDiv(thu_days - jan1_days, 7LL) + 1;

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04lld-W%02lld",
                  static_cast<long long>(thu_civil.year),
                  static_cast<long long>(iso_week));
    return WeekInfo{std::string(buf), seconds_until_reset, unix_sec};
}

inline WeekInfo GetCurrentUtc8WeekInfo() {
    return ComputeUtc8WeekInfo(static_cast<int64_t>(std::time(nullptr)));
}

inline std::string FormatWeekCountdown(int64_t seconds, bool zh) {
    if (seconds < 0) seconds = 0;
    int64_t days = seconds / 86400;
    int64_t hours = (seconds % 86400) / 3600;
    int64_t mins = (seconds % 3600) / 60;
    if (days == 0 && hours == 0 && mins == 0 && seconds > 0) mins = 1;

    char buf[64];
    if (days > 0) {
        if (zh) {
            std::snprintf(buf, sizeof(buf), "%lld天%02lld时",
                          static_cast<long long>(days), static_cast<long long>(hours));
        } else {
            std::snprintf(buf, sizeof(buf), "%lldd %02lldh",
                          static_cast<long long>(days), static_cast<long long>(hours));
        }
    } else if (hours > 0) {
        if (zh) {
            std::snprintf(buf, sizeof(buf), "%lld时%02lld分",
                          static_cast<long long>(hours), static_cast<long long>(mins));
        } else {
            std::snprintf(buf, sizeof(buf), "%lldh %02lldm",
                          static_cast<long long>(hours), static_cast<long long>(mins));
        }
    } else {
        if (zh) {
            std::snprintf(buf, sizeof(buf), "%lld分", static_cast<long long>(mins));
        } else {
            std::snprintf(buf, sizeof(buf), "%lldm", static_cast<long long>(mins));
        }
    }
    return buf;
}

// ---------- Sync Code & Public ID Helpers ----------

inline constexpr const char* kSyncCodeAlphabet = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"; // 32 chars (no 0/O/1/I)

inline std::string NormalizeSyncCode(const std::string& raw) {
    size_t start = 0;
    while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) start++;
    size_t end = raw.size();
    while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) end--;
    std::string out = raw.substr(start, end - start);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

inline bool IsValidSyncCode(const std::string& raw) {
    std::string s = NormalizeSyncCode(raw);
    if (s.size() != 15) return false; // "RETRO-XXXX-XXXX"
    if (s.compare(0, 6, "RETRO-") != 0 || s[10] != '-') return false;
    const std::string alphabet(kSyncCodeAlphabet);
    for (int idx : {6, 7, 8, 9, 11, 12, 13, 14}) {
        if (alphabet.find(s[static_cast<size_t>(idx)]) == std::string::npos) {
            return false;
        }
    }
    return true;
}

inline bool IsValidGameId(const std::string& raw) {
    return raw == "dino" || raw == "snake" || raw == "tetris" || raw == "mario";
}

inline bool IsValidCloudUrl(const std::string& raw) {
    if (raw.size() < 9 || raw.size() > 256) return false;
    size_t scheme_len = 0;
    if (raw.rfind("https://", 0) == 0) scheme_len = 8;
    else if (raw.rfind("http://", 0) == 0) scheme_len = 7;
    else return false;

    for (unsigned char c : raw) {
        if (c <= 0x20 || c >= 0x7F) return false; // reject whitespace & control/non-ASCII chars
    }
    size_t host_end = raw.find_first_of("/?#", scheme_len);
    std::string host_port = (host_end == std::string::npos)
        ? raw.substr(scheme_len)
        : raw.substr(scheme_len, host_end - scheme_len);
    if (host_port.empty()) return false;
    // Strip optional :port and verify non-empty host
    size_t colon = host_port.rfind(':');
    std::string host = (colon != std::string::npos && host_port.front() != '[')
        ? host_port.substr(0, colon)
        : host_port;
    return !host.empty();
}

// Defined in LocalDatabase.cpp using OS CSPRNG (BCryptGenRandom / /dev/urandom) to avoid leaking <windows.h> into headers.
std::string GenerateSyncCode();

inline std::string MaskSyncCode(const std::string& raw, bool show_last4 = true) {
    std::string s = NormalizeSyncCode(raw);
    if (!IsValidSyncCode(s)) return "RETRO-****-****";
    if (!show_last4) return "RETRO-****-****";
    return "RETRO-****-" + s.substr(11, 4);
}

inline std::string DeriveFallbackPublicId(const std::string& seed) {
    uint32_t hash = 2166136261u;
    for (unsigned char c : seed) {
        hash ^= static_cast<uint32_t>(c);
        hash *= 16777619u;
    }
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", hash);
    return buf;
}

// ---------- UTF-8 Safe Byte-Length Truncation ----------

inline std::string TruncateUtf8Bytes(const std::string& s, size_t max_bytes) {
    if (s.size() <= max_bytes) return s;
    size_t i = 0;
    size_t last_valid = 0;
    while (i < s.size()) {
        unsigned char lead = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if ((lead & 0x80u) == 0x00u) len = 1;
        else if ((lead & 0xE0u) == 0xC0u) len = 2;
        else if ((lead & 0xF0u) == 0xE0u) len = 3;
        else if ((lead & 0xF8u) == 0xF0u) len = 4;
        else len = 1;
        if (i + len > s.size()) len = s.size() - i;
        if (i + len > max_bytes) break;
        i += len;
        last_valid = i;
    }
    return s.substr(0, last_valid);
}

inline std::string SanitizeNicknameUtf8(const std::string& raw) {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == '"') continue;
        cleaned.push_back(static_cast<char>(c));
    }
    size_t start = 0;
    while (start < cleaned.size() && (cleaned[start] == ' ' || cleaned[start] == '\t')) start++;
    size_t end = cleaned.size();
    while (end > start && (cleaned[end - 1] == ' ' || cleaned[end - 1] == '\t')) end--;
    cleaned = cleaned.substr(start, end - start);
    if (cleaned.empty()) return "RetroGeek";
    cleaned = TruncateUtf8Bytes(cleaned, 24);
    while (!cleaned.empty() && (cleaned.back() == ' ' || cleaned.back() == '\t')) cleaned.pop_back();
    return cleaned.empty() ? "RetroGeek" : cleaned;
}

// ---------- Cloud & Local Record / Profile / Leaderboard Contracts ----------

struct ParamRecord {
    std::string game_id;
    std::string week_id; // empty for lifetime personal_records
    RunParamKey params;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    bool best_cleared = false;
    std::string updated_at;
};

struct PendingParamSync {
    std::string game_id;
    RunParamKey params;
    std::string week_id;
    std::string device_id;
    std::string sync_code;
    std::string nickname;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    bool best_cleared = false;
    int weekly_high_score = 0;
    int weekly_play_count = 0;
    int weekly_coins = 0;
    bool weekly_cleared = false;
    int retry_count = 0;
    std::string last_error;
};

struct ProfileSnapshot {
    std::string nickname = "RetroGeek";
    std::string profile_json = "{}";
    int64_t profile_updated_at = 0;
};

struct CloudArchivePayload {
    std::string account_id;
    std::string public_id;
    std::string nickname;
    std::string profile_json = "{}";
    int64_t profile_updated_at = 0;
    std::string week_id;
    int64_t seconds_until_reset = 0;
    std::vector<ParamRecord> personal_records;
    std::vector<ParamRecord> weekly_records;
};

struct MergeResult {
    bool ok = false;
    bool preferences_updated = false;
    bool nickname_updated = false;
    int personal_merged_count = 0;
    int weekly_merged_count = 0;
    int local_ahead_queued = 0;
    bool profile_local_ahead = false;
};

enum class LeaderboardScope : uint8_t {
    Weekly = 0,
    AllTime = 1
};

struct OverallRankEntry {
    int rank = 0;
    std::string public_id;
    std::string nickname;
    int overall_score = 0;
    int dino_score = 0;
    int snake_score = 0;
    int tetris_score = 0;
    int mario_score = 0;
    int dino_norm = 0;
    int snake_norm = 0;
    int tetris_norm = 0;
    int mario_norm = 0;
    int total_coins = 0;
    int total_plays = 0;
};

struct GameRankEntry {
    int rank = 0;
    std::string public_id;
    std::string nickname;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    bool best_cleared = false;
    std::string updated_at;
};

struct OverallBoardSnapshot {
    bool ok = false;
    bool is_loading = false;
    bool from_cache = false;
    LeaderboardScope scope = LeaderboardScope::Weekly;
    std::string week_id;
    int64_t seconds_until_reset = 0;
    int top1_dino = 0;
    int top1_snake = 0;
    int top1_tetris = 0;
    int top1_mario = 0;
    int total_players = 0;
    std::vector<OverallRankEntry> entries;
    bool has_my_entry = false;
    OverallRankEntry my_entry;
    int64_t fetched_at_sec = 0;
    std::string error;
};

struct GameBoardSnapshot {
    bool ok = false;
    bool is_loading = false;
    bool from_cache = false;
    std::string game_id;
    LeaderboardScope scope = LeaderboardScope::Weekly;
    RunParamKey params;
    bool is_standard = true;
    std::string week_id;
    int64_t seconds_until_reset = 0;
    int total_players = 0;
    std::vector<GameRankEntry> entries;
    bool has_my_entry = false;
    GameRankEntry my_entry;
    int64_t fetched_at_sec = 0;
    std::string error;
};

} // namespace retro
