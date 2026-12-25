#pragma once

#include "games/IGame.h"
#include <deque>
#include <vector>
#include <random>

namespace retro {

enum class SnakeDir {
    Up,
    Down,
    Left,
    Right
};

struct GridPoint {
    int x = 0;
    int y = 0;

    bool operator==(const GridPoint& o) const {
        return x == o.x && y == o.y;
    }
    bool operator!=(const GridPoint& o) const {
        return !(*this == o);
    }
};

struct GoldenApple {
    GridPoint pos;
    bool active = false;
    float timer = 0.0f;     // 剩余存活时间 (秒)
    float max_timer = 7.0f; // 初始存活时长
};

class SnakeGame : public IGame {
public:
    SnakeGame();
    ~SnakeGame() override = default;

    void Init(int canvas_w, int canvas_h) override;
    void OnResize(int new_w, int new_h) override;
    void HandleInput(KeyCode key) override;
    void Update(float dt) override;
    void Render(TerminalCanvas& canvas) override;

    bool IsGameOver() const override { return is_game_over_; }
    bool ShouldExit() const override { return should_exit_; }
    void Reset() override;
    GameReport GetReport() const override;
    std::string GetGameId() const override { return "snake"; }

    // v1.1.0 每日同种挑战与轨迹幽灵接口
    void ConfigureChallenge(const ChallengeConfig& cfg) override;
    void SetGhostReplay(const GhostReplay* ghost) override;
    const GhostReplay* GetLastRecordedGhost() const override { return has_last_ghost_ ? &last_recorded_ghost_ : nullptr; }
    bool HasExportableGhost() const override { return has_last_ghost_; }
    bool ExportLastGhost(std::string& out_path) override;
    void SetGhostVisible(bool visible) override { ghost_visible_ = visible; }
    bool IsGhostVisible() const override { return ghost_visible_; }
    std::string GetLastExportedPath() const override { return exported_ghost_path_; }

    // v1.2.0 / v1.4.1 速度挡位、增速系数 α 与固定地图尺寸接口
    void SetGameplayOverride(const GameplayOverride& ov) override;
    void RefreshGameplayConfig() override;
    void QueueGameplayConfigForNextRun() override { pending_config_refresh_ = true; }
    bool IsTuningMutatedInRun() const override { return tuning_mutated_in_run_; }

    // v1.5.0 物资商店与主动道具生命周期钩子（贪吃蛇 · 减速卡）
    static constexpr float kSlowdownDuration = 8.0f;
    static constexpr float kSlowdownPlateauRatio = 0.20f;
    static constexpr float kSlowdownMinSpeedFactor = 0.50f;
    static float ComputeSlowdownSpeedFactor(float progress);

    void SetItemModeEnabled(bool enabled) override;
    bool IsItemModeEnabled() const override { return item_mode_enabled_ && !challenge_cfg_.IsDaily(); }
    bool IsAssistedRun() const override { return used_item_in_run_; }
    void RefreshShopState() override;

    // 无头/自动化自测辅助接口
    void SimulateDirection(SnakeDir dir);
    void ForceStep();
    bool SimulateUseItem();
    bool IsSlowdownActive() const { return slowdown_active_; }
    float GetSlowdownElapsed() const { return slowdown_elapsed_; }
    float GetEffectiveStepInterval() const;
    void ForceSetFoodPos(GridPoint pt) { food_pos_ = pt; }
    void ForceSpawnGoldenAppleAt(GridPoint pt) {
        golden_apple_.pos = pt;
        golden_apple_.active = true;
        golden_apple_.max_timer = 7.0f;
        golden_apple_.timer = 7.0f;
    }
    bool IsGoldenAppleActive() const { return golden_apple_.active; }
    float GetGoldenAppleTimer() const { return golden_apple_.timer; }
    int GetScore() const { return score_; }
    int GetSnakeLength() const { return static_cast<int>(snake_.size()); }
    const std::deque<GridPoint>& GetSnakeSegments() const { return snake_; }
    GridPoint GetHeadPos() const { return snake_.empty() ? GridPoint{0,0} : snake_.front(); }
    GridPoint GetFoodPos() const { return food_pos_; }
    int GetGridW() const { return grid_w_; }
    int GetGridH() const { return grid_h_; }
    int GetArenaWidth() const { return arena_w_; }
    int GetArenaHeight() const { return arena_h_; }
    int GetArenaOffsetX() const { return arena_ox_; }
    int GetArenaOffsetY() const { return arena_oy_; }
    int GetBoardOffsetX() const { return board_ox_; }
    int GetBoardOffsetY() const { return board_oy_; }
    bool IsArenaClamped() const { return arena_clamped_; }
    float GetStepInterval() const { return step_interval_; }
    SpeedTier GetActiveSpeedTier() const { return active_speed_tier_; }
    float GetActiveAccelAlpha() const { return active_accel_alpha_; }
    SnakeMapSize GetActiveMapSize() const { return active_map_size_; }

private:
    void ResolveEffectiveTuning();
    void RecomputeStepInterval();
    void ComputeGridLayout();
    void ClampEntitiesToGrid();
    bool TryUseItem();
    void FinishRun();
    void SpawnFood();
    void SpawnGoldenApple();
    void Step();
    bool IsOccupiedBySnake(const GridPoint& pt) const;
    bool IsOpposite(SnakeDir a, SnakeDir b) const;

    void DrawCell(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool rounded = false);
    void DrawSnakeHead(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color);
    void DrawSnakeTail(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color);
    void DrawFood(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool is_golden);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    // v1.4.1 居中锁定逻辑场地（终端 >= 地图尺寸时锁死画布，放缩不拉伸网格）
    int arena_w_ = 80;
    int arena_h_ = 50;
    int arena_ox_ = 0;
    int arena_oy_ = 0;
    int arena_top_pad_ = 10;
    bool arena_clamped_ = false;

    // 棋盘网格参数 (高精 2x2 像素颗粒度)
    int cell_size_ = 2; // 每个单元格占据 2x2 像素 (颗粒度减小 50%，美感大幅跃升)
    int grid_w_ = 36;
    int grid_h_ = 18;
    int board_ox_ = 4;  // 棋盘在画布中的左偏移
    int board_oy_ = 10; // 棋盘在画布中的上偏移

    // 贪吃蛇数据
    std::deque<GridPoint> snake_;
    SnakeDir current_dir_ = SnakeDir::Right;
    std::deque<SnakeDir> input_queue_; // 2 级连按输入缓冲队列

    // 食物与道具
    GridPoint food_pos_{12, 12};
    GoldenApple golden_apple_;
    int foods_eaten_count_ = 0;

    // 节拍时钟与 v1.2.0 / v1.4.1 速度及地图调优参数
    float step_timer_ = 0.0f;
    float step_interval_ = 0.095f; // 初始步频 (默认 Medium: 95ms)
    GameplayOverride gameplay_override_;
    SpeedTier active_speed_tier_ = SpeedTier::Medium;
    float active_accel_alpha_ = 1.0f;
    SnakeMapSize active_map_size_ = SnakeMapSize::Medium;
    bool pending_config_refresh_ = false;
    bool tuning_mutated_in_run_ = false;

    // 计分与统计
    int score_ = 0;
    int high_score_ = 0;
    int coins_ = 0;
    bool is_paused_ = false;
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    // 视觉与动画
    float pulse_timer_ = 0.0f;
    float tongue_timer_ = 0.0f;

    // v1.5.0 减速卡主动道具状态（前 20%=1.6s 平台 + 后 80%=6.4s 半余弦平滑恢复）
    bool item_mode_enabled_ = false;
    bool used_item_in_run_ = false;
    bool slowdown_active_ = false;
    float slowdown_elapsed_ = 0.0f;

    // v1.1.0 每日同种挑战与轨迹幽灵状态（每日模式锁定标准中地图 36x18，由 GameplayConfig 提供）
    ChallengeConfig challenge_cfg_;
    GhostRecorder ghost_recorder_;
    GhostPlayer ghost_player_;
    GhostReplay last_recorded_ghost_;
    bool has_last_ghost_ = false;
    bool ghost_visible_ = false;
    float run_elapsed_sec_ = 0.0f;
    uint32_t run_elapsed_ms_ = 0;
    std::string exported_ghost_path_;
    bool export_failed_ = false;

    std::mt19937 rng_;
};

} // namespace retro
