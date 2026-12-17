#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace retro {

enum class RunMode : uint8_t {
    Free = 0,
    Daily = 1
};

struct ChallengeConfig {
    RunMode mode = RunMode::Free;
    std::string seed_key;
    uint32_t seed_value = 0;
    bool ghost_enabled = false;
    bool is_external_ghost = false;

    bool IsDaily() const { return mode == RunMode::Daily; }
};

struct GhostSample {
    uint32_t time_ms = 0;
    float x = 0.0f;
    float y = 0.0f;
    int32_t score = 0;
    uint8_t state = 0;
    uint8_t flags = 0;
};

struct GhostReplay {
    static constexpr uint8_t kCurrentFormatVersion = 1;
    static constexpr size_t kMaxSamples = 18000;

    uint8_t format_version = kCurrentFormatVersion;
    std::string game_id;
    std::string seed_key;
    uint32_t seed_value = 0;
    std::string player_name = "RetroGeek";
    int32_t final_score = 0;
    uint32_t duration_ms = 0;
    bool cleared = false;
    std::vector<GhostSample> samples;

    bool IsValid() const;

    std::vector<uint8_t> Serialize() const;
    static bool Deserialize(const uint8_t* data, size_t len, GhostReplay& out, std::string* err = nullptr);
    static bool Deserialize(const std::vector<uint8_t>& blob, GhostReplay& out, std::string* err = nullptr);

    bool SaveToFile(const std::string& path, std::string* err = nullptr) const;
    static bool LoadFromFile(const std::string& path, GhostReplay& out, std::string* err = nullptr);
};

// 确定性种子与辅助工具
std::string GetTodaySeedKey();
uint32_t DeriveChallengeSeed(const std::string& game_id, const std::string& seed_key);
std::string SanitizeFilenameToken(const std::string& raw, size_t max_len = 24);
std::string SanitizePlayerName(const std::string& raw, size_t max_len = 24);
uint32_t ComputeCrc32(const uint8_t* data, size_t len);
std::string FormatDurationMs(uint32_t duration_ms);

// 统一 PB 判定规则（Mario: 通关优先 -> 用时更短 -> 分数更高；其余游戏: 分数更高 -> 用时更短）
bool IsBetterGhostRun(const std::string& game_id,
                      int32_t cand_score,
                      uint32_t cand_duration_ms,
                      bool cand_cleared,
                      int32_t best_score,
                      uint32_t best_duration_ms,
                      bool best_cleared);

// 局后统一持久化（更新本地 PB / Daily 记录与幽灵缓存）及默认目录导出
void PersistCompletedGhostRun(const ChallengeConfig& cfg, const GhostReplay& replay);
bool ExportGhostToDefaultDir(const GhostReplay& replay, std::string& out_path, std::string* err = nullptr);

// 15Hz 轻量轨迹录制器
class GhostRecorder {
public:
    static constexpr uint32_t kSampleIntervalMs = 66; // ~15Hz

    void Begin(const std::string& game_id,
               const std::string& seed_key,
               uint32_t seed_value,
               const std::string& player_name);

    void RecordSample(uint32_t elapsed_ms,
                      float x,
                      float y,
                      int32_t score,
                      uint8_t state = 0,
                      uint8_t flags = 0,
                      bool force = false);

    GhostReplay Finish(uint32_t elapsed_ms,
                       float x,
                       float y,
                       int32_t final_score,
                       uint8_t state = 0,
                       uint8_t flags = 0,
                       bool cleared = false);

    void Cancel();
    bool IsActive() const { return active_; }
    size_t GetSampleCount() const { return replay_.samples.size(); }

private:
    bool active_ = false;
    uint32_t last_sample_ms_ = 0;
    bool has_first_sample_ = false;
    GhostReplay replay_;
};

// 60FPS 线性插值幽灵回放器
class GhostPlayer {
public:
    void Load(const GhostReplay* replay);
    void Clear();

    bool HasReplay() const { return has_replay_ && !replay_.samples.empty(); }
    const GhostReplay& GetReplay() const { return replay_; }

    GhostSample SampleAt(uint32_t time_ms) const;
    bool IsFinished(uint32_t time_ms) const;

private:
    bool has_replay_ = false;
    GhostReplay replay_;
};

} // namespace retro
