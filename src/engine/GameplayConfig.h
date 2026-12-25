#pragma once

#include "db/CloudTypes.h"
#include <cstdint>
#include <string>
#include <vector>

namespace retro {

enum class SpeedTier : uint8_t {
    Low = 0,
    Medium = 1,
    High = 2,
    ExtraHigh = 3
};

enum class ArenaMapSize : uint8_t {
    Small = 0,
    Medium = 1,
    Large = 2
};

using DinoMapSize = ArenaMapSize;
using SnakeMapSize = ArenaMapSize;

struct GameSpeedConfig {
    SpeedTier tier = SpeedTier::Medium;
    float accel_alpha = 1.0f; // 增速函数斜率倍率 α，0.0 = 匀速，1.0 = 标准
};

// 单次启动临时覆盖（用于 CLI --speed / --accel / --map，不覆盖持久化设置）
struct GameplayOverride {
    bool has_speed_tier = false;
    SpeedTier speed_tier = SpeedTier::Medium;
    bool has_accel_alpha = false;
    float accel_alpha = 1.0f;
    bool has_dino_map_size = false;
    DinoMapSize dino_map_size = DinoMapSize::Medium;
    bool has_snake_map_size = false;
    SnakeMapSize snake_map_size = SnakeMapSize::Medium;

    bool HasAny() const {
        return has_speed_tier || has_accel_alpha || has_dino_map_size || has_snake_map_size;
    }
};

struct DinoSpeedParams {
    float base_speed = 54.0f;  // 起始滚动速度 (px/s)
    float max_speed = 106.0f;  // 封顶滚动速度 (px/s)
    float base_slope = 0.040f; // 标准每分增速斜率 (px/s per score)
};

struct SnakeSpeedParams {
    float base_interval = 0.095f;  // 起始步进间隔 (s/step)
    float min_interval = 0.045f;   // 最快步进间隔下限 (s/step)
    float decay_per_food = 0.975f; // 标准每吃 1 颗红苹果等比衰减公比
};

struct TetrisSpeedParams {
    float base_interval = 0.800f;    // 起始重力下落间隔 (s/row)
    float min_interval = 0.060f;     // 最快重力下落间隔下限 (s/row)
    float decay_per_10lines = 0.85f; // 标准每消 10 行等比衰减公比（按消行数连续平滑）
};

struct DinoMapDims {
    int width = 120;
    int height = 54;
};

// v1.4.1: 贪吃蛇三挡固定竞技场地（2x2 单元格网格 + 锁定居中逻辑画布像素尺寸）
struct SnakeMapDims {
    int grid_w = 36;
    int grid_h = 18;
    int arena_w = 80;
    int arena_h = 50;
};

class GameplayConfig {
public:
    static constexpr float kMinAccelAlpha = 0.0f;
    static constexpr float kMaxAccelAlpha = 3.0f;

    static GameplayConfig& Instance();

    void LoadFromDatabase();
    void SaveToDatabase() const;
    void ResetToDefaults(bool persist = true);

    GameSpeedConfig GetSpeedConfig(const std::string& game_id) const;
    void SetSpeedTier(const std::string& game_id, SpeedTier tier, bool persist = true);
    void SetAccelAlpha(const std::string& game_id, float alpha, bool persist = true);

    DinoMapSize GetDinoMapSize() const { return dino_map_size_; }
    void SetDinoMapSize(DinoMapSize size, bool persist = true);

    SnakeMapSize GetSnakeMapSize() const { return snake_map_size_; }
    void SetSnakeMapSize(SnakeMapSize size, bool persist = true);

    // 步进调整辅助（供设置界面左右键 / 回车使用）
    static SpeedTier StepSpeedTier(SpeedTier current, int dir);
    static float StepAccelAlpha(float current, int dir);
    static DinoMapSize StepDinoMapSize(DinoMapSize current, int dir);
    static SnakeMapSize StepSnakeMapSize(SnakeMapSize current, int dir);
    static float ClampAccelAlpha(float alpha);

    // 查表获取各游戏具体物理与速度参数
    static DinoSpeedParams GetDinoSpeedParams(SpeedTier tier);
    static SnakeSpeedParams GetSnakeSpeedParams(SpeedTier tier);
    static TetrisSpeedParams GetTetrisSpeedParams(SpeedTier tier);
    static DinoMapDims GetDinoMapDims(DinoMapSize size);
    static SnakeMapDims GetSnakeMapDims(SnakeMapSize size);

    // v1.5.1: 三款调优游戏实时速度/间隔单点真源纯函数
    static float ComputeDinoSpeed(SpeedTier tier, int score, float alpha);
    static float ComputeSnakeStepInterval(SpeedTier tier, int foods_eaten, float alpha);
    static float ComputeTetrisGravityInterval(SpeedTier tier, int lines_cleared, float alpha);

    // 序列化与解析（严格解析供 CLI 校验，容错解析供 DB 读回）
    static std::string SpeedTierToString(SpeedTier tier);
    static bool TryParseSpeedTier(const std::string& raw, SpeedTier& out);
    static SpeedTier SpeedTierFromString(const std::string& raw);
    static std::string SpeedTierDisplayName(SpeedTier tier);
    static std::string SpeedTierShortTag(SpeedTier tier);

    static std::string ArenaMapSizeToString(ArenaMapSize size);
    static bool TryParseArenaMapSize(const std::string& raw, ArenaMapSize& out);

    static std::string DinoMapSizeToString(DinoMapSize size);
    static bool TryParseDinoMapSize(const std::string& raw, DinoMapSize& out);
    static DinoMapSize DinoMapSizeFromString(const std::string& raw);
    static std::string DinoMapSizeDisplayName(DinoMapSize size);
    static std::string DinoMapSizeShortTag(DinoMapSize size);

    static std::string SnakeMapSizeToString(SnakeMapSize size);
    static bool TryParseSnakeMapSize(const std::string& raw, SnakeMapSize& out);
    static SnakeMapSize SnakeMapSizeFromString(const std::string& raw);
    static std::string SnakeMapSizeDisplayName(SnakeMapSize size);
    static std::string SnakeMapSizeShortTag(SnakeMapSize size);

    static bool TryParseAccelAlpha(const std::string& raw, float& out);
    static std::string FormatAccelAlpha(float alpha);

    // 面向用户的实时参数效果双语说明（用于设置界面、CLI config 与说明书）
    static std::string DescribeSpeedTierEffect(const std::string& game_id, SpeedTier tier);
    static std::string DescribeAccelAlphaEffect(const std::string& game_id, float alpha);
    static std::string DescribeDinoMapSizeEffect(DinoMapSize size);
    static std::string DescribeSnakeMapSizeEffect(SnakeMapSize size);

    // v1.3.0: 参数联表键与标准排位配置辅助
    RunParamKey GetActiveRunParamKey(const std::string& game_id, const GameplayOverride* ov = nullptr) const;
    static const std::vector<int>& GetPresetAccelBpsList();
    static bool IsStandardRankedConfig(const std::string& game_id, const RunParamKey& key);

private:
    GameplayConfig() = default;

    GameSpeedConfig* FindMutableSpeedConfig(const std::string& game_id);
    const GameSpeedConfig* FindSpeedConfig(const std::string& game_id) const;
    static const char* GetSpeedDbKey(const std::string& game_id);
    static const char* GetAccelDbKey(const std::string& game_id);

    GameSpeedConfig dino_speed_;
    GameSpeedConfig snake_speed_;
    GameSpeedConfig tetris_speed_;
    DinoMapSize dino_map_size_ = DinoMapSize::Medium;
    SnakeMapSize snake_map_size_ = SnakeMapSize::Medium;
};

} // namespace retro
