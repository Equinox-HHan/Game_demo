#include "engine/GhostReplay.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace retro {

namespace {

constexpr char kMagic[4] = {'R', 'G', 'H', '1'};

void AppendU8(std::vector<uint8_t>& out, uint8_t v) {
    out.push_back(v);
}

void AppendU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void AppendI16(std::vector<uint8_t>& out, int16_t v) {
    AppendU16(out, static_cast<uint16_t>(v));
}

void AppendU32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void AppendI32(std::vector<uint8_t>& out, int32_t v) {
    AppendU32(out, static_cast<uint32_t>(v));
}

void AppendString8(std::vector<uint8_t>& out, const std::string& s, size_t max_len) {
    size_t len = std::min(s.size(), std::min<size_t>(max_len, 255));
    AppendU8(out, static_cast<uint8_t>(len));
    out.insert(out.end(), s.begin(), s.begin() + static_cast<std::ptrdiff_t>(len));
}

bool ReadU8(const uint8_t* data, size_t len, size_t& pos, uint8_t& out) {
    if (pos + 1 > len) return false;
    out = data[pos++];
    return true;
}

bool ReadU16(const uint8_t* data, size_t len, size_t& pos, uint16_t& out) {
    if (pos + 2 > len) return false;
    out = static_cast<uint16_t>(data[pos]) |
          (static_cast<uint16_t>(data[pos + 1]) << 8);
    pos += 2;
    return true;
}

bool ReadI16(const uint8_t* data, size_t len, size_t& pos, int16_t& out) {
    uint16_t u = 0;
    if (!ReadU16(data, len, pos, u)) return false;
    out = static_cast<int16_t>(u);
    return true;
}

bool ReadU32(const uint8_t* data, size_t len, size_t& pos, uint32_t& out) {
    if (pos + 4 > len) return false;
    out = static_cast<uint32_t>(data[pos]) |
          (static_cast<uint32_t>(data[pos + 1]) << 8) |
          (static_cast<uint32_t>(data[pos + 2]) << 16) |
          (static_cast<uint32_t>(data[pos + 3]) << 24);
    pos += 4;
    return true;
}

bool ReadI32(const uint8_t* data, size_t len, size_t& pos, int32_t& out) {
    uint32_t u = 0;
    if (!ReadU32(data, len, pos, u)) return false;
    out = static_cast<int32_t>(u);
    return true;
}

bool ReadString8(const uint8_t* data, size_t len, size_t& pos, std::string& out) {
    uint8_t slen = 0;
    if (!ReadU8(data, len, pos, slen)) return false;
    if (pos + slen > len) return false;
    out.assign(reinterpret_cast<const char*>(data + pos), slen);
    pos += slen;
    return true;
}

int16_t QuantizeCoord(float v) {
    if (!std::isfinite(v)) return 0;
    float scaled = std::round(v * 16.0f);
    if (scaled > 32767.0f) return 32767;
    if (scaled < -32768.0f) return -32768;
    return static_cast<int16_t>(scaled);
}

bool IsSupportedGameId(const std::string& id) {
    return id == "dino" || id == "snake" || id == "tetris" || id == "mario";
}

} // namespace

std::string GetTodaySeedKey() {
    std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#if defined(_WIN32) || defined(_WIN64)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  tm_buf.tm_year + 1900,
                  tm_buf.tm_mon + 1,
                  tm_buf.tm_mday);
    return std::string(buf);
}

uint32_t DeriveChallengeSeed(const std::string& game_id, const std::string& seed_key) {
    const std::string combined = game_id + ":" + seed_key;
    uint32_t hash = 2166136261u; // FNV-1a 32-bit offset basis
    for (unsigned char ch : combined) {
        hash ^= static_cast<uint32_t>(ch);
        hash *= 16777619u;
    }
    return (hash == 0u) ? 0x9E3779B9u : hash;
}

std::string SanitizeFilenameToken(const std::string& raw, size_t max_len) {
    std::string out;
    out.reserve(std::min(raw.size(), max_len));
    for (unsigned char ch : raw) {
        if (out.size() >= max_len) break;
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_') {
            out.push_back(static_cast<char>(ch));
        } else if (ch == ' ' || ch == '.' || ch == ':') {
            out.push_back('-');
        }
    }
    return out.empty() ? "run" : out;
}

std::string SanitizePlayerName(const std::string& raw, size_t max_len) {
    std::string out;
    out.reserve(std::min(raw.size(), max_len));
    size_t i = 0;
    while (i < raw.size()) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        size_t clen = 1;
        uint32_t cp = c;
        if (c < 0x80) {
            clen = 1;
            cp = c;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < raw.size() &&
                   (static_cast<unsigned char>(raw[i + 1]) & 0xC0) == 0x80) {
            clen = 2;
            cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(raw[i + 1]) & 0x3Fu);
        } else if ((c & 0xF0) == 0xE0 && i + 2 < raw.size() &&
                   (static_cast<unsigned char>(raw[i + 1]) & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(raw[i + 2]) & 0xC0) == 0x80) {
            clen = 3;
            cp = ((c & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(raw[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(raw[i + 2]) & 0x3Fu);
        } else if ((c & 0xF8) == 0xF0 && i + 3 < raw.size() &&
                   (static_cast<unsigned char>(raw[i + 1]) & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(raw[i + 2]) & 0xC0) == 0x80 &&
                   (static_cast<unsigned char>(raw[i + 3]) & 0xC0) == 0x80) {
            clen = 4;
            cp = ((c & 0x07u) << 18) |
                 ((static_cast<unsigned char>(raw[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(raw[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(raw[i + 3]) & 0x3Fu);
        } else {
            ++i;
            continue; // Skip invalid UTF-8 byte
        }

        // Strip ASCII C0, DEL, and Unicode C1 control chars (prevents terminal escape injection)
        if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F)) {
            i += clen;
            continue;
        }
        if (out.size() + clen > max_len) break;
        out.append(raw, i, clen);
        i += clen;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    size_t start = 0;
    while (start < out.size() && out[start] == ' ') ++start;
    if (start > 0) out.erase(0, start);
    return out.empty() ? "RetroGeek" : out;
}

uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::string FormatDurationMs(uint32_t duration_ms) {
    uint32_t total_centis = duration_ms / 10;
    uint32_t centis = total_centis % 100;
    uint32_t total_secs = total_centis / 100;
    uint32_t mins = total_secs / 60;
    uint32_t secs = total_secs % 60;

    char buf[32];
    if (mins > 0) {
        std::snprintf(buf, sizeof(buf), "%u:%02u.%02u", mins, secs, centis);
    } else {
        std::snprintf(buf, sizeof(buf), "%u.%02us", secs, centis);
    }
    return std::string(buf);
}

bool IsBetterGhostRun(const std::string& game_id,
                      int32_t cand_score,
                      uint32_t cand_duration_ms,
                      bool cand_cleared,
                      int32_t best_score,
                      uint32_t best_duration_ms,
                      bool best_cleared) {
    if (game_id == "mario") {
        if (cand_cleared != best_cleared) {
            return cand_cleared;
        }
        if (cand_cleared && best_cleared) {
            if (cand_duration_ms != best_duration_ms) {
                return cand_duration_ms < best_duration_ms;
            }
            return cand_score > best_score;
        }
        if (cand_score != best_score) {
            return cand_score > best_score;
        }
        return cand_duration_ms > best_duration_ms;
    }

    if (cand_score != best_score) {
        return cand_score > best_score;
    }
    if (best_duration_ms == 0) return cand_duration_ms > 0;
    if (cand_duration_ms == 0) return false;
    return cand_duration_ms < best_duration_ms;
}

bool GhostReplay::IsValid() const {
    return format_version == kCurrentFormatVersion &&
           IsSupportedGameId(game_id) &&
           !samples.empty() &&
           samples.size() <= kMaxSamples;
}

std::vector<uint8_t> GhostReplay::Serialize() const {
    std::vector<uint8_t> out;
    out.reserve(64 + samples.size() * 12);

    out.insert(out.end(), std::begin(kMagic), std::end(kMagic));
    AppendU8(out, kCurrentFormatVersion);
    AppendU8(out, cleared ? 1u : 0u);
    AppendU16(out, 0u);

    AppendString8(out, game_id, 16);
    AppendString8(out, seed_key, 64);
    AppendString8(out, SanitizePlayerName(player_name, 24), 24);

    AppendU32(out, seed_value);
    AppendI32(out, final_score);
    AppendU32(out, duration_ms);

    const uint32_t count = static_cast<uint32_t>(std::min(samples.size(), kMaxSamples));
    AppendU32(out, count);

    uint32_t prev_time = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const GhostSample& s = samples[i];
        uint32_t dt = (s.time_ms >= prev_time) ? (s.time_ms - prev_time) : 0u;
        uint16_t dt16 = static_cast<uint16_t>(std::min<uint32_t>(dt, 65535u));
        prev_time += dt16;

        AppendU16(out, dt16);
        AppendI16(out, QuantizeCoord(s.x));
        AppendI16(out, QuantizeCoord(s.y));
        AppendI32(out, s.score);
        AppendU8(out, s.state);
        AppendU8(out, s.flags);
    }

    uint32_t crc = ComputeCrc32(out.data(), out.size());
    AppendU32(out, crc);
    return out;
}

bool GhostReplay::Deserialize(const uint8_t* data, size_t len, GhostReplay& out, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };

    if (!data || len < 28) {
        return fail("Ghost file too small or empty");
    }

    // Check magic
    if (data[0] != static_cast<uint8_t>(kMagic[0]) ||
        data[1] != static_cast<uint8_t>(kMagic[1]) ||
        data[2] != static_cast<uint8_t>(kMagic[2]) ||
        data[3] != static_cast<uint8_t>(kMagic[3])) {
        return fail("Invalid .rghost header magic (expected RGH1)");
    }

    // Verify trailing CRC32
    size_t payload_len = len - 4;
    size_t crc_pos = payload_len;
    uint32_t stored_crc = 0;
    if (!ReadU32(data, len, crc_pos, stored_crc)) {
        return fail("Truncated CRC32 footer");
    }
    uint32_t actual_crc = ComputeCrc32(data, payload_len);
    if (stored_crc != actual_crc) {
        return fail("CRC32 checksum mismatch (file corrupted or modified)");
    }

    GhostReplay parsed;
    size_t pos = 4;
    uint8_t cleared_byte = 0;
    uint16_t reserved = 0;
    if (!ReadU8(data, payload_len, pos, parsed.format_version) ||
        !ReadU8(data, payload_len, pos, cleared_byte) ||
        !ReadU16(data, payload_len, pos, reserved)) {
        return fail("Truncated header fields");
    }
    if (parsed.format_version != kCurrentFormatVersion) {
        return fail("Unsupported .rghost format version");
    }
    parsed.cleared = (cleared_byte != 0);

    if (!ReadString8(data, payload_len, pos, parsed.game_id) ||
        !ReadString8(data, payload_len, pos, parsed.seed_key) ||
        !ReadString8(data, payload_len, pos, parsed.player_name)) {
        return fail("Truncated metadata strings");
    }
    if (!IsSupportedGameId(parsed.game_id)) {
        return fail("Unknown or unsupported game_id in .rghost");
    }
    parsed.seed_key = SanitizeFilenameToken(parsed.seed_key, 64);
    parsed.player_name = SanitizePlayerName(parsed.player_name, 24);

    uint32_t sample_count = 0;
    if (!ReadU32(data, payload_len, pos, parsed.seed_value) ||
        !ReadI32(data, payload_len, pos, parsed.final_score) ||
        !ReadU32(data, payload_len, pos, parsed.duration_ms) ||
        !ReadU32(data, payload_len, pos, sample_count)) {
        return fail("Truncated summary fields");
    }
    if (sample_count == 0 || sample_count > kMaxSamples) {
        return fail("Invalid sample count in .rghost");
    }
    if (pos + static_cast<size_t>(sample_count) * 12 != payload_len) {
        return fail("Payload length mismatch for sample stream");
    }

    parsed.samples.resize(sample_count);
    uint32_t running_time = 0;
    for (uint32_t i = 0; i < sample_count; ++i) {
        uint16_t dt16 = 0;
        int16_t x_q4 = 0;
        int16_t y_q4 = 0;
        int32_t score = 0;
        uint8_t state = 0;
        uint8_t flags = 0;

        if (!ReadU16(data, payload_len, pos, dt16) ||
            !ReadI16(data, payload_len, pos, x_q4) ||
            !ReadI16(data, payload_len, pos, y_q4) ||
            !ReadI32(data, payload_len, pos, score) ||
            !ReadU8(data, payload_len, pos, state) ||
            !ReadU8(data, payload_len, pos, flags)) {
            return fail("Truncated sample entry");
        }

        running_time += dt16;
        GhostSample& s = parsed.samples[i];
        s.time_ms = running_time;
        s.x = static_cast<float>(x_q4) / 16.0f;
        s.y = static_cast<float>(y_q4) / 16.0f;
        s.score = score;
        s.state = state;
        s.flags = flags;
    }

    out = std::move(parsed);
    return true;
}

bool GhostReplay::Deserialize(const std::vector<uint8_t>& blob, GhostReplay& out, std::string* err) {
    return Deserialize(blob.data(), blob.size(), out, err);
}

bool GhostReplay::SaveToFile(const std::string& path, std::string* err) const {
    if (!IsValid()) {
        if (err) *err = "Cannot save invalid or empty ghost replay";
        return false;
    }

    try {
        std::filesystem::path p(path);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path());
        }
    } catch (const std::exception& e) {
        if (err) *err = std::string("Failed to create export directory: ") + e.what();
        return false;
    }

    std::vector<uint8_t> bytes = Serialize();
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        if (err) *err = "Cannot open file for writing: " + path;
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!ofs.good()) {
        if (err) *err = "Write failed for file: " + path;
        return false;
    }
    return true;
}

bool GhostReplay::LoadFromFile(const std::string& path, GhostReplay& out, std::string* err) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        if (err) *err = "Ghost file not found: " + path;
        return false;
    }

    std::streamsize sz = ifs.tellg();
    if (sz <= 0 || sz > 2 * 1024 * 1024) {
        if (err) *err = "Invalid .rghost file size";
        return false;
    }

    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) {
        if (err) *err = "Failed to read .rghost file";
        return false;
    }

    return Deserialize(buf, out, err);
}

void GhostRecorder::Begin(const std::string& game_id,
                          const std::string& seed_key,
                          uint32_t seed_value,
                          const std::string& player_name) {
    replay_ = GhostReplay{};
    replay_.format_version = GhostReplay::kCurrentFormatVersion;
    replay_.game_id = game_id;
    replay_.seed_key = seed_key.empty() ? "free" : seed_key;
    replay_.seed_value = seed_value;
    replay_.player_name = SanitizePlayerName(player_name, 24);
    replay_.samples.clear();
    replay_.samples.reserve(512);

    last_sample_ms_ = 0;
    has_first_sample_ = false;
    active_ = true;
}

void GhostRecorder::RecordSample(uint32_t elapsed_ms,
                                 float x,
                                 float y,
                                 int32_t score,
                                 uint8_t state,
                                 uint8_t flags,
                                 bool force) {
    if (!active_) return;
    if (replay_.samples.size() >= GhostReplay::kMaxSamples) return;

    if (has_first_sample_ && elapsed_ms < last_sample_ms_) {
        elapsed_ms = last_sample_ms_;
    }

    if (!force && has_first_sample_) {
        if ((elapsed_ms - last_sample_ms_) < kSampleIntervalMs) {
            return;
        }
    }

    GhostSample s;
    s.time_ms = elapsed_ms;
    s.x = x;
    s.y = y;
    s.score = score;
    s.state = state;
    s.flags = flags;
    replay_.samples.push_back(s);

    last_sample_ms_ = elapsed_ms;
    has_first_sample_ = true;
}

GhostReplay GhostRecorder::Finish(uint32_t elapsed_ms,
                                  float x,
                                  float y,
                                  int32_t final_score,
                                  uint8_t state,
                                  uint8_t flags,
                                  bool cleared) {
    if (active_) {
        if (!has_first_sample_ || elapsed_ms >= last_sample_ms_) {
            if (replay_.samples.size() >= GhostReplay::kMaxSamples && !replay_.samples.empty()) {
                replay_.samples.back() = GhostSample{elapsed_ms, x, y, final_score, state, flags};
            } else if (!has_first_sample_ || elapsed_ms > last_sample_ms_ ||
                       replay_.samples.back().score != final_score ||
                       replay_.samples.back().state != state) {
                RecordSample(elapsed_ms, x, y, final_score, state, flags, true);
            }
        }
        replay_.final_score = final_score;
        replay_.duration_ms = elapsed_ms;
        replay_.cleared = cleared;
        active_ = false;
    }
    return replay_;
}

void GhostRecorder::Cancel() {
    active_ = false;
    has_first_sample_ = false;
    replay_.samples.clear();
}

void GhostPlayer::Load(const GhostReplay* replay) {
    if (replay && replay->IsValid()) {
        replay_ = *replay;
        has_replay_ = true;
    } else {
        Clear();
    }
}

void GhostPlayer::Clear() {
    has_replay_ = false;
    replay_ = GhostReplay{};
}

GhostSample GhostPlayer::SampleAt(uint32_t time_ms) const {
    if (!HasReplay()) {
        return GhostSample{};
    }

    const auto& samples = replay_.samples;
    if (time_ms <= samples.front().time_ms || samples.size() == 1) {
        return samples.front();
    }
    if (time_ms >= samples.back().time_ms) {
        return samples.back();
    }

    auto it = std::lower_bound(
        samples.begin(), samples.end(), time_ms,
        [](const GhostSample& s, uint32_t t) { return s.time_ms < t; });

    if (it == samples.begin()) return *it;
    if (it == samples.end()) return samples.back();
    if (it->time_ms == time_ms) return *it;

    const GhostSample& b = *it;
    const GhostSample& a = *(it - 1);
    uint32_t span = (b.time_ms > a.time_ms) ? (b.time_ms - a.time_ms) : 1u;
    float alpha = static_cast<float>(time_ms - a.time_ms) / static_cast<float>(span);
    alpha = std::clamp(alpha, 0.0f, 1.0f);

    GhostSample out;
    out.time_ms = time_ms;
    out.x = a.x + (b.x - a.x) * alpha;
    out.y = a.y + (b.y - a.y) * alpha;
    double score_interp = static_cast<double>(a.score) +
                          (static_cast<double>(b.score) - static_cast<double>(a.score)) * static_cast<double>(alpha);
    score_interp = std::clamp(std::round(score_interp),
                              static_cast<double>(INT32_MIN),
                              static_cast<double>(INT32_MAX));
    out.score = static_cast<int32_t>(score_interp);
    out.state = a.state;
    out.flags = a.flags;
    return out;
}

bool GhostPlayer::IsFinished(uint32_t time_ms) const {
    if (!HasReplay()) return true;
    return time_ms >= replay_.samples.back().time_ms;
}

void PersistCompletedGhostRun(const ChallengeConfig& cfg, const GhostReplay& replay) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen() || !replay.IsValid()) return;

    // 始终更新全历史个人最佳幽灵缓存（供自由模式开启 PB 幽灵时使用）
    db.SaveGhostReplayIfBest("pb", replay);

    if (cfg.IsDaily() && !cfg.seed_key.empty()) {
        db.SaveDailyRecord(cfg.seed_key, replay.game_id,
                           replay.final_score, replay.duration_ms, replay.cleared);
        db.SaveGhostReplayIfBest("daily:" + cfg.seed_key, replay);
    }
}

bool ExportGhostToDefaultDir(const GhostReplay& replay, std::string& out_path, std::string* err) {
    if (!replay.IsValid()) {
        if (err) *err = "No valid ghost trajectory to export";
        return false;
    }

    std::filesystem::path dir(LocalDatabase::Instance().GetGhostExportDirectory());
    std::string seed_tok = SanitizeFilenameToken(replay.seed_key.empty() ? "free" : replay.seed_key, 20);
    std::string filename = replay.game_id + "_" + seed_tok + "_" + std::to_string(replay.final_score) + ".rghost";
    std::filesystem::path full_path = dir / filename;

    out_path = full_path.string();
    return replay.SaveToFile(out_path, err);
}

} // namespace retro
