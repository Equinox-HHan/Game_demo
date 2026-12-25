#include "engine/GameplayConfig.h"
#include "engine/I18n.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace retro {

namespace {

constexpr float kAlphaPresets[] = {0.0f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f};
constexpr int kAlphaPresetCount = static_cast<int>(sizeof(kAlphaPresets) / sizeof(kAlphaPresets[0]));

inline std::string ToLowerTrimmed(const std::string& raw) {
    return ToLowerAsciiTrimmed(raw);
}

} // namespace

GameplayConfig& GameplayConfig::Instance() {
    static GameplayConfig instance;
    return instance;
}

float GameplayConfig::ClampAccelAlpha(float alpha) {
    if (!std::isfinite(alpha)) return 1.0f;
    float clamped = std::clamp(alpha, kMinAccelAlpha, kMaxAccelAlpha);
    return (clamped == 0.0f) ? 0.0f : clamped; // 归一化 -0.0f 为 +0.0f
}

GameSpeedConfig* GameplayConfig::FindMutableSpeedConfig(const std::string& game_id) {
    if (game_id == "dino") return &dino_speed_;
    if (game_id == "snake") return &snake_speed_;
    if (game_id == "tetris") return &tetris_speed_;
    return nullptr;
}

const GameSpeedConfig* GameplayConfig::FindSpeedConfig(const std::string& game_id) const {
    if (game_id == "dino") return &dino_speed_;
    if (game_id == "snake") return &snake_speed_;
    if (game_id == "tetris") return &tetris_speed_;
    return nullptr;
}

const char* GameplayConfig::GetSpeedDbKey(const std::string& game_id) {
    if (game_id == "dino") return "tuning.dino.speed";
    if (game_id == "snake") return "tuning.snake.speed";
    if (game_id == "tetris") return "tuning.tetris.speed";
    return nullptr;
}

const char* GameplayConfig::GetAccelDbKey(const std::string& game_id) {
    if (game_id == "dino") return "tuning.dino.accel";
    if (game_id == "snake") return "tuning.snake.accel";
    if (game_id == "tetris") return "tuning.tetris.accel";
    return nullptr;
}

void GameplayConfig::ResetToDefaults(bool persist) {
    dino_speed_ = GameSpeedConfig{};
    snake_speed_ = GameSpeedConfig{};
    tetris_speed_ = GameSpeedConfig{};
    dino_map_size_ = DinoMapSize::Medium;
    snake_map_size_ = SnakeMapSize::Medium;
    if (persist) {
        SaveToDatabase();
    }
}

void GameplayConfig::LoadFromDatabase() {
    ResetToDefaults(false);
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    const char* games[] = {"dino", "snake", "tetris"};
    for (const char* gid : games) {
        GameSpeedConfig* cfg = FindMutableSpeedConfig(gid);
        if (!cfg) continue;

        std::string raw_speed = db.GetConfig(GetSpeedDbKey(gid), "");
        if (!raw_speed.empty()) {
            cfg->tier = SpeedTierFromString(raw_speed);
        }

        std::string raw_accel = db.GetConfig(GetAccelDbKey(gid), "");
        float parsed_alpha = 1.0f;
        if (!raw_accel.empty() && TryParseAccelAlpha(raw_accel, parsed_alpha)) {
            cfg->accel_alpha = parsed_alpha;
        }
    }

    std::string raw_dino_map = db.GetConfig("tuning.dino.map_size", "");
    if (!raw_dino_map.empty()) {
        dino_map_size_ = DinoMapSizeFromString(raw_dino_map);
    }

    std::string raw_snake_map = db.GetConfig("tuning.snake.map_size", "");
    if (!raw_snake_map.empty()) {
        snake_map_size_ = SnakeMapSizeFromString(raw_snake_map);
    }
}

void GameplayConfig::SaveToDatabase() const {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    const char* games[] = {"dino", "snake", "tetris"};
    for (const char* gid : games) {
        const GameSpeedConfig* cfg = FindSpeedConfig(gid);
        if (!cfg) continue;
        db.SetConfig(GetSpeedDbKey(gid), SpeedTierToString(cfg->tier));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", cfg->accel_alpha);
        db.SetConfig(GetAccelDbKey(gid), buf);
    }

    db.SetConfig("tuning.dino.map_size", DinoMapSizeToString(dino_map_size_));
    db.SetConfig("tuning.snake.map_size", SnakeMapSizeToString(snake_map_size_));
}

GameSpeedConfig GameplayConfig::GetSpeedConfig(const std::string& game_id) const {
    const GameSpeedConfig* cfg = FindSpeedConfig(game_id);
    return cfg ? *cfg : GameSpeedConfig{};
}

void GameplayConfig::SetSpeedTier(const std::string& game_id, SpeedTier tier, bool persist) {
    GameSpeedConfig* cfg = FindMutableSpeedConfig(game_id);
    if (!cfg) return;
    cfg->tier = tier;
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig(GetSpeedDbKey(game_id), SpeedTierToString(tier));
    }
}

void GameplayConfig::SetAccelAlpha(const std::string& game_id, float alpha, bool persist) {
    GameSpeedConfig* cfg = FindMutableSpeedConfig(game_id);
    if (!cfg) return;
    cfg->accel_alpha = ClampAccelAlpha(alpha);
    if (persist && LocalDatabase::Instance().IsOpen()) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", cfg->accel_alpha);
        LocalDatabase::Instance().SetConfig(GetAccelDbKey(game_id), buf);
    }
}

void GameplayConfig::SetDinoMapSize(DinoMapSize size, bool persist) {
    dino_map_size_ = size;
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("tuning.dino.map_size", DinoMapSizeToString(size));
    }
}

void GameplayConfig::SetSnakeMapSize(SnakeMapSize size, bool persist) {
    snake_map_size_ = size;
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("tuning.snake.map_size", SnakeMapSizeToString(size));
    }
}

SpeedTier GameplayConfig::StepSpeedTier(SpeedTier current, int dir) {
    int idx = static_cast<int>(current);
    int step = (dir < 0) ? -1 : 1;
    idx = (idx + step + 4) % 4;
    return static_cast<SpeedTier>(idx);
}

float GameplayConfig::StepAccelAlpha(float current, int dir) {
    float c = ClampAccelAlpha(current);
    if (dir < 0) {
        for (int i = kAlphaPresetCount - 1; i >= 0; --i) {
            if (kAlphaPresets[i] < c - 0.005f) {
                return kAlphaPresets[i];
            }
        }
        return kAlphaPresets[kAlphaPresetCount - 1];
    } else {
        for (int i = 0; i < kAlphaPresetCount; ++i) {
            if (kAlphaPresets[i] > c + 0.005f) {
                return kAlphaPresets[i];
            }
        }
        return kAlphaPresets[0];
    }
}

DinoMapSize GameplayConfig::StepDinoMapSize(DinoMapSize current, int dir) {
    int idx = static_cast<int>(current);
    int step = (dir < 0) ? -1 : 1;
    idx = (idx + step + 3) % 3;
    return static_cast<DinoMapSize>(idx);
}

SnakeMapSize GameplayConfig::StepSnakeMapSize(SnakeMapSize current, int dir) {
    return StepDinoMapSize(current, dir);
}

DinoSpeedParams GameplayConfig::GetDinoSpeedParams(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return {44.0f,  90.0f, 0.040f};
        case SpeedTier::High:      return {68.0f, 124.0f, 0.040f};
        case SpeedTier::ExtraHigh: return {82.0f, 142.0f, 0.040f};
        case SpeedTier::Medium:
        default:                   return {54.0f, 106.0f, 0.040f};
    }
}

SnakeSpeedParams GameplayConfig::GetSnakeSpeedParams(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return {0.130f, 0.065f, 0.975f};
        case SpeedTier::High:      return {0.070f, 0.035f, 0.975f};
        case SpeedTier::ExtraHigh: return {0.050f, 0.028f, 0.975f};
        case SpeedTier::Medium:
        default:                   return {0.095f, 0.045f, 0.975f};
    }
}

TetrisSpeedParams GameplayConfig::GetTetrisSpeedParams(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return {1.100f, 0.100f, 0.85f};
        case SpeedTier::High:      return {0.500f, 0.045f, 0.85f};
        case SpeedTier::ExtraHigh: return {0.280f, 0.035f, 0.85f};
        case SpeedTier::Medium:
        default:                   return {0.800f, 0.060f, 0.85f};
    }
}

float GameplayConfig::ComputeDinoSpeed(SpeedTier tier, int score, float alpha) {
    DinoSpeedParams p = GetDinoSpeedParams(tier);
    float a = ClampAccelAlpha(alpha);
    if (score <= 0 || a <= 0.0f) {
        return p.base_speed;
    }
    float bonus = static_cast<float>(score) * p.base_slope * a;
    return std::min(p.max_speed, p.base_speed + bonus);
}

float GameplayConfig::ComputeSnakeStepInterval(SpeedTier tier, int foods_eaten, float alpha) {
    SnakeSpeedParams p = GetSnakeSpeedParams(tier);
    float a = ClampAccelAlpha(alpha);
    if (foods_eaten <= 0 || a <= 0.0f) {
        return p.base_interval;
    }
    double exponent = static_cast<double>(foods_eaten) * static_cast<double>(a);
    float interval = static_cast<float>(
        static_cast<double>(p.base_interval) * std::pow(static_cast<double>(p.decay_per_food), exponent));
    return std::max(p.min_interval, interval);
}

float GameplayConfig::ComputeTetrisGravityInterval(SpeedTier tier, int lines_cleared, float alpha) {
    TetrisSpeedParams p = GetTetrisSpeedParams(tier);
    float a = ClampAccelAlpha(alpha);
    if (lines_cleared <= 0 || a <= 0.0f) {
        return p.base_interval;
    }
    double exponent = (static_cast<double>(lines_cleared) / 10.0) * static_cast<double>(a);
    float interval = static_cast<float>(
        static_cast<double>(p.base_interval) * std::pow(static_cast<double>(p.decay_per_10lines), exponent));
    return std::max(p.min_interval, interval);
}

DinoMapDims GameplayConfig::GetDinoMapDims(DinoMapSize size) {
    switch (size) {
        case DinoMapSize::Small: return {80, 44};
        case DinoMapSize::Large: return {160, 64};
        case DinoMapSize::Medium:
        default:                 return {120, 54};
    }
}

SnakeMapDims GameplayConfig::GetSnakeMapDims(SnakeMapSize size) {
    // 每格 2x2 像素；锁定居中画布宽 = grid_w * 2 + 8，高 = grid_h * 2 + 14（含 3 行 HUD 与双层边框）
    switch (size) {
        case SnakeMapSize::Small: return {28, 14, 64, 42};
        case SnakeMapSize::Large: return {48, 24, 104, 62};
        case SnakeMapSize::Medium:
        default:                  return {36, 18, 80, 50};
    }
}

std::string GameplayConfig::SpeedTierToString(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return "low";
        case SpeedTier::High:      return "high";
        case SpeedTier::ExtraHigh: return "extra_high";
        case SpeedTier::Medium:
        default:                   return "medium";
    }
}

bool GameplayConfig::TryParseSpeedTier(const std::string& raw, SpeedTier& out) {
    std::string s = ToLowerTrimmed(raw);
    if (s == "low" || s == "l") {
        out = SpeedTier::Low;
        return true;
    }
    if (s == "medium" || s == "med" || s == "m" || s == "normal" || s == "default") {
        out = SpeedTier::Medium;
        return true;
    }
    if (s == "high" || s == "h") {
        out = SpeedTier::High;
        return true;
    }
    if (s == "extra_high" || s == "extra-high" || s == "extrahigh" || s == "extra" || s == "xhigh" || s == "eh") {
        out = SpeedTier::ExtraHigh;
        return true;
    }
    return false;
}

SpeedTier GameplayConfig::SpeedTierFromString(const std::string& raw) {
    SpeedTier out = SpeedTier::Medium;
    if (TryParseSpeedTier(raw, out)) return out;
    return SpeedTier::Medium;
}

std::string GameplayConfig::SpeedTierDisplayName(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return TrPick("Low", "低速 (Low)");
        case SpeedTier::High:      return TrPick("High", "高速 (High)");
        case SpeedTier::ExtraHigh: return TrPick("Extra High", "极速 (Extra High)");
        case SpeedTier::Medium:
        default:                   return TrPick("Medium", "中速 (Medium)");
    }
}

std::string GameplayConfig::SpeedTierShortTag(SpeedTier tier) {
    switch (tier) {
        case SpeedTier::Low:       return "LOW";
        case SpeedTier::High:      return "HIGH";
        case SpeedTier::ExtraHigh: return "XHIGH";
        case SpeedTier::Medium:
        default:                   return "MED";
    }
}

std::string GameplayConfig::ArenaMapSizeToString(ArenaMapSize size) {
    return DinoMapSizeToString(size);
}

bool GameplayConfig::TryParseArenaMapSize(const std::string& raw, ArenaMapSize& out) {
    return TryParseDinoMapSize(raw, out);
}

std::string GameplayConfig::DinoMapSizeToString(DinoMapSize size) {
    switch (size) {
        case DinoMapSize::Small: return "small";
        case DinoMapSize::Large: return "large";
        case DinoMapSize::Medium:
        default:                 return "medium";
    }
}

bool GameplayConfig::TryParseDinoMapSize(const std::string& raw, DinoMapSize& out) {
    std::string s = ToLowerTrimmed(raw);
    if (s == "small" || s == "s") {
        out = DinoMapSize::Small;
        return true;
    }
    if (s == "medium" || s == "med" || s == "m" || s == "default") {
        out = DinoMapSize::Medium;
        return true;
    }
    if (s == "large" || s == "l" || s == "big") {
        out = DinoMapSize::Large;
        return true;
    }
    return false;
}

DinoMapSize GameplayConfig::DinoMapSizeFromString(const std::string& raw) {
    DinoMapSize out = DinoMapSize::Medium;
    if (TryParseDinoMapSize(raw, out)) return out;
    return DinoMapSize::Medium;
}

std::string GameplayConfig::DinoMapSizeDisplayName(DinoMapSize size) {
    switch (size) {
        case DinoMapSize::Small:  return TrPick("Small (80x44)", "小 (80x44)");
        case DinoMapSize::Large:  return TrPick("Large (160x64)", "大 (160x64)");
        case DinoMapSize::Medium:
        default:                  return TrPick("Medium (120x54)", "中 (120x54)");
    }
}

std::string GameplayConfig::DinoMapSizeShortTag(DinoMapSize size) {
    switch (size) {
        case DinoMapSize::Small: return "S";
        case DinoMapSize::Large: return "L";
        case DinoMapSize::Medium:
        default:                 return "M";
    }
}

std::string GameplayConfig::SnakeMapSizeToString(SnakeMapSize size) {
    return DinoMapSizeToString(size);
}

bool GameplayConfig::TryParseSnakeMapSize(const std::string& raw, SnakeMapSize& out) {
    return TryParseDinoMapSize(raw, out);
}

SnakeMapSize GameplayConfig::SnakeMapSizeFromString(const std::string& raw) {
    return DinoMapSizeFromString(raw);
}

std::string GameplayConfig::SnakeMapSizeDisplayName(SnakeMapSize size) {
    switch (size) {
        case SnakeMapSize::Small:  return TrPick("Small (28x14)", "小 (28x14)");
        case SnakeMapSize::Large:  return TrPick("Large (48x24)", "大 (48x24)");
        case SnakeMapSize::Medium:
        default:                   return TrPick("Medium (36x18)", "中 (36x18)");
    }
}

std::string GameplayConfig::SnakeMapSizeShortTag(SnakeMapSize size) {
    return DinoMapSizeShortTag(size);
}

bool GameplayConfig::TryParseAccelAlpha(const std::string& raw, float& out) {
    std::string s = ToLowerTrimmed(raw);
    if (s.empty()) return false;
    if (!s.empty() && s.back() == 'x') {
        s.pop_back();
    }
    if (s.empty()) return false;
    // 拒绝 C99 十六进制浮点（如 "0x1p0"）与负号前缀
    if (s.find('x') != std::string::npos || s.find('p') != std::string::npos || s.front() == '-') {
        return false;
    }

    char* endptr = nullptr;
    float val = std::strtof(s.c_str(), &endptr);
    if (endptr == s.c_str() || *endptr != '\0' || !std::isfinite(val)) {
        return false;
    }
    if (val < kMinAccelAlpha || val > kMaxAccelAlpha) {
        return false;
    }
    out = (val == 0.0f) ? 0.0f : val;
    return true;
}

std::string GameplayConfig::FormatAccelAlpha(float alpha) {
    float a = ClampAccelAlpha(alpha);
    float rounded2 = std::round(a * 100.0f) / 100.0f;
    char buf[24];
    int hundredths = static_cast<int>(std::round(rounded2 * 100.0f));
    if (hundredths % 10 == 0) {
        std::snprintf(buf, sizeof(buf), "%.1fx", rounded2);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2fx", rounded2);
    }
    return buf;
}

std::string GameplayConfig::DescribeSpeedTierEffect(const std::string& game_id, SpeedTier tier) {
    bool zh = I18n::Instance().IsZh();
    char buf[192];

    if (game_id == "dino") {
        DinoSpeedParams p = GetDinoSpeedParams(tier);
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "小恐龙起始 %.0f px/s (封顶 %.0f)；挡位越高障碍来袭越快 (每日模式锁定中速)",
                          p.base_speed, p.max_speed);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Dino start %.0f px/s (cap %.0f); higher = faster hurdles (Daily locks Medium)",
                          p.base_speed, p.max_speed);
        }
        return buf;
    }

    if (game_id == "snake") {
        SnakeSpeedParams p = GetSnakeSpeedParams(tier);
        int base_ms = static_cast<int>(std::round(p.base_interval * 1000.0f));
        int min_ms = static_cast<int>(std::round(p.min_interval * 1000.0f));
        float steps_per_sec = 1.0f / p.base_interval;
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "贪吃蛇起始 %dms/格 (%.1f格/秒, 最快%dms)；间隔越短移速越快 (每日锁定)",
                          base_ms, steps_per_sec, min_ms);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Snake start %dms/step (%.1f/s, min %dms); lower ms = faster (Daily locks Med)",
                          base_ms, steps_per_sec, min_ms);
        }
        return buf;
    }

    if (game_id == "tetris") {
        TetrisSpeedParams p = GetTetrisSpeedParams(tier);
        int base_ms = static_cast<int>(std::round(p.base_interval * 1000.0f));
        int min_ms = static_cast<int>(std::round(p.min_interval * 1000.0f));
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "方块起始下落 %dms/行 (最快%dms)；间隔越短下落节奏越紧凑 (每日锁定)",
                          base_ms, min_ms);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Tetris drop %dms/row (min %dms); lower ms = faster gravity (Daily locks Med)",
                          base_ms, min_ms);
        }
        return buf;
    }

    return "";
}

std::string GameplayConfig::DescribeAccelAlphaEffect(const std::string& game_id, float alpha) {
    bool zh = I18n::Instance().IsZh();
    float a = ClampAccelAlpha(alpha);
    std::string a_str = FormatAccelAlpha(a);
    char buf[208];

    if (game_id == "dino") {
        if (a <= 0.001f) {
            return zh ? "增速 α=0.0x: 全程保持起始匀速，不随得分提速 (每日模式锁定 1.0x)"
                      : "Accel a=0.0x: Constant speed, never accelerates with score (Daily locks 1.0x)";
        }
        float per100 = 4.0f * a;
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "增速 α=%s: 每得100分提速 +%.1f px/s (1.0x标准, 0.0x匀速; 每日锁定)",
                          a_str.c_str(), per100);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Accel a=%s: +%.1f px/s per 100 pts (1.0x std, 0.0x flat; Daily locks 1.0x)",
                          a_str.c_str(), per100);
        }
        return buf;
    }

    if (game_id == "snake") {
        if (a <= 0.001f) {
            return zh ? "增速 α=0.0x: 吃苹果不提速，全程保持起始步频 (每日模式锁定 1.0x)"
                      : "Accel a=0.0x: Constant speed, eating apples won't speed up (Daily locks 1.0x)";
        }
        SnakeSpeedParams p = GetSnakeSpeedParams(SpeedTier::Medium);
        float pct = (std::pow(1.0f / p.decay_per_food, a) - 1.0f) * 100.0f;
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "增速 α=%s: 每吃1红苹果平滑提速 +%.1f%% (等比衰减, 0.0x匀速; 每日锁定)",
                          a_str.c_str(), pct);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Accel a=%s: +%.1f%% speed per apple (smooth ratio, 0.0x flat; Daily locks 1.0x)",
                          a_str.c_str(), pct);
        }
        return buf;
    }

    if (game_id == "tetris") {
        if (a <= 0.001f) {
            return zh ? "增速 α=0.0x: 消行不加快下落，全程保持起始重力 (每日模式锁定 1.0x)"
                      : "Accel a=0.0x: Constant gravity, line clears won't speed up (Daily locks 1.0x)";
        }
        TetrisSpeedParams p = GetTetrisSpeedParams(SpeedTier::Medium);
        float pct = (std::pow(1.0f / p.decay_per_10lines, a) - 1.0f) * 100.0f;
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "增速 α=%s: 按消行平滑加速, 每10行提速 +%.1f%% (等比无突变; 每日锁定)",
                          a_str.c_str(), pct);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Accel a=%s: Smooth per-line ramp, +%.1f%% per 10 lines (Daily locks 1.0x)",
                          a_str.c_str(), pct);
        }
        return buf;
    }

    return "";
}

std::string GameplayConfig::DescribeDinoMapSizeEffect(DinoMapSize size) {
    bool zh = I18n::Instance().IsZh();
    DinoMapDims d = GetDinoMapDims(size);
    char buf[192];
    if (size == DinoMapSize::Small) {
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "小地图 %dx%d: 视野紧凑、反应时间短；居中固定画框，缩放终端不影响场地",
                          d.width, d.height);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Small %dx%d: Tight reaction horizon; fixed centered arena ignores resize",
                          d.width, d.height);
        }
        return buf;
    }
    if (size == DinoMapSize::Large) {
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "大地图 %dx%d: 宽阔全景提前预判障碍；居中固定画框，缩放终端不影响场地",
                          d.width, d.height);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Large %dx%d: Wide desert horizon; fixed centered arena ignores resize",
                          d.width, d.height);
        }
        return buf;
    }
    if (zh) {
        std::snprintf(buf, sizeof(buf),
                      "中地图 %dx%d: 经典 Chrome 视野比例；居中固定画框，缩放终端不影响场地",
                      d.width, d.height);
    } else {
        std::snprintf(buf, sizeof(buf),
                      "Medium %dx%d: Classic Chrome ratio; fixed centered arena ignores resize",
                      d.width, d.height);
    }
    return buf;
}

std::string GameplayConfig::DescribeSnakeMapSizeEffect(SnakeMapSize size) {
    bool zh = I18n::Instance().IsZh();
    SnakeMapDims d = GetSnakeMapDims(size);
    char buf[224];
    if (size == SnakeMapSize::Small) {
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "小地图 %dx%d格 (锁定画布 %dx%d): 紧凑快节奏竞技盘；终端>=地图时锁死居中画框",
                          d.grid_w, d.grid_h, d.arena_w, d.arena_h);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Small %dx%d grid (%dx%d canvas): Tight fast arena; locks centered when terminal fits",
                          d.grid_w, d.grid_h, d.arena_w, d.arena_h);
        }
        return buf;
    }
    if (size == SnakeMapSize::Large) {
        if (zh) {
            std::snprintf(buf, sizeof(buf),
                          "大地图 %dx%d格 (锁定画布 %dx%d): 宽阔耐力盘；终端>=地图时锁死居中画框",
                          d.grid_w, d.grid_h, d.arena_w, d.arena_h);
        } else {
            std::snprintf(buf, sizeof(buf),
                          "Large %dx%d grid (%dx%d canvas): Spacious marathon arena; locks centered when terminal fits",
                          d.grid_w, d.grid_h, d.arena_w, d.arena_h);
        }
        return buf;
    }
    if (zh) {
        std::snprintf(buf, sizeof(buf),
                      "中地图 %dx%d格 (锁定画布 %dx%d): 标准竞技盘(与每日同规格)；终端>=地图时锁死居中画框",
                      d.grid_w, d.grid_h, d.arena_w, d.arena_h);
    } else {
        std::snprintf(buf, sizeof(buf),
                      "Medium %dx%d grid (%dx%d canvas): Standard ranked & Daily arena; locks centered when fits",
                      d.grid_w, d.grid_h, d.arena_w, d.arena_h);
    }
    return buf;
}

RunParamKey GameplayConfig::GetActiveRunParamKey(const std::string& game_id, const GameplayOverride* ov) const {
    if (game_id == "mario") {
        return RunParamKey{"default", "medium", 100};
    }
    GameSpeedConfig cfg = GetSpeedConfig(game_id);
    SpeedTier tier = (ov && ov->has_speed_tier) ? ov->speed_tier : cfg.tier;
    float alpha = (ov && ov->has_accel_alpha) ? ClampAccelAlpha(ov->accel_alpha) : cfg.accel_alpha;
    std::string map_size = "default";
    if (game_id == "dino") {
        DinoMapSize sz = (ov && ov->has_dino_map_size) ? ov->dino_map_size : dino_map_size_;
        map_size = DinoMapSizeToString(sz);
    } else if (game_id == "snake") {
        SnakeMapSize sz = (ov && ov->has_snake_map_size) ? ov->snake_map_size : snake_map_size_;
        map_size = SnakeMapSizeToString(sz);
    }
    return NormalizeParamKey(game_id, RunParamKey{map_size, SpeedTierToString(tier), AccelAlphaToBps(alpha)});
}

const std::vector<int>& GameplayConfig::GetPresetAccelBpsList() {
    static const std::vector<int> kList(kPresetAccelBps.begin(), kPresetAccelBps.end());
    return kList;
}

bool GameplayConfig::IsStandardRankedConfig(const std::string& game_id, const RunParamKey& key) {
    return retro::IsStandardRankedConfig(game_id, key);
}

} // namespace retro
