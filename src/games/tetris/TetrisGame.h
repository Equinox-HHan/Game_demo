#pragma once

#include "games/IGame.h"
#include "games/tetris/TetrominoData.h"
#include <vector>
#include <deque>
#include <random>

namespace retro {

class TetrisGame : public IGame {
public:
    static constexpr int kBoardWidth = 12; // 拓宽至 12 列街机宽幅容器 (原标准 10 列)
    static constexpr int kBoardHeight = 20;

    TetrisGame();
    ~TetrisGame() override = default;

    // IGame 生命周期接口
    void Init(int canvas_w, int canvas_h) override;
    void OnResize(int new_w, int new_h) override;
    void HandleInput(KeyCode key) override;
    void Update(float dt) override;
    void Render(TerminalCanvas& canvas) override;

    bool IsGameOver() const override { return is_game_over_; }
    bool ShouldExit() const override { return should_exit_; }
    void Reset() override;
    GameReport GetReport() const override;
    std::string GetGameId() const override { return "tetris"; }

    // v1.1.0 每日同种挑战与轨迹幽灵接口
    void ConfigureChallenge(const ChallengeConfig& cfg) override;
    void SetGhostReplay(const GhostReplay* ghost) override;
    const GhostReplay* GetLastRecordedGhost() const override { return has_last_ghost_ ? &last_recorded_ghost_ : nullptr; }
    bool HasExportableGhost() const override { return has_last_ghost_; }
    bool ExportLastGhost(std::string& out_path) override;
    void SetGhostVisible(bool visible) override { ghost_visible_ = visible; }
    bool IsGhostVisible() const override { return ghost_visible_; }
    std::string GetLastExportedPath() const override { return exported_ghost_path_; }

    // v1.2.0 速度挡位与增速系数 α 接口
    void SetGameplayOverride(const GameplayOverride& ov) override;
    void RefreshGameplayConfig() override;
    void QueueGameplayConfigForNextRun() override { pending_config_refresh_ = true; }
    bool IsTuningMutatedInRun() const override { return tuning_mutated_in_run_; }

    // v1.5.0 物资商店与主动道具生命周期钩子（俄罗斯方块 · 时间倒流）
    static constexpr int kRewindPieces = 3;
    static constexpr size_t kMaxRewindSnapshots = static_cast<size_t>(kRewindPieces + 1);

    void SetItemModeEnabled(bool enabled) override;
    bool IsItemModeEnabled() const override { return item_mode_enabled_ && !challenge_cfg_.IsDaily(); }
    bool IsAssistedRun() const override { return used_item_in_run_; }
    void RefreshShopState() override;

    // 无头自动化测试辅助接口
    void ForceSpawn(TetrominoType type);
    bool SimulateMove(int dx);
    bool SimulateRotate(bool clockwise);
    void SimulateHardDrop();
    void SimulateSoftDrop();
    bool SimulateUseItem();
    size_t GetRewindHistorySize() const { return rewind_history_.size(); }
    float GetRewindFxTimer() const { return rewind_fx_timer_; }
    void ForceSetCell(int gx, int gy, TetrominoType type);
    TetrominoType GetCell(int gx, int gy) const;
    void ForceClearFullLines();

    int GetScore() const { return score_; }
    int GetCoins() const { return coins_; }
    int GetLinesCleared() const { return lines_cleared_; }
    int GetLevel() const { return level_; }
    float GetGravityInterval() const { return gravity_interval_; }
    SpeedTier GetActiveSpeedTier() const { return active_speed_tier_; }
    float GetActiveAccelAlpha() const { return active_accel_alpha_; }
    TetrominoType GetCurrentPieceType() const { return current_piece_; }
    int GetCurrentX() const { return piece_x_; }
    int GetCurrentY() const { return piece_y_; }
    int GetCurrentRotation() const { return piece_rot_; }
    bool IsOnGround() const { return is_on_ground_; }
    float GetLockDelayTimer() const { return lock_delay_timer_; }
    int GetGhostY() const;
    const std::deque<TetrominoType>& GetNextQueue() const { return next_queue_; }

private:
    void ResolveEffectiveTuning();
    void RecomputeGravityInterval();
    void InitBag();
    TetrominoType NextFromBag();
    void SpawnPiece(TetrominoType type = TetrominoType::None, bool reset_hold = true);
    bool TryMove(int dx, int dy);
    bool TryRotate(bool clockwise);
    void HardDrop();
    void SoftDrop();
    void HoldCurrentPiece();
    void LockPiece();
    void CheckLineClears();
    void CompleteLineClears();
    void PushRewindSnapshot();
    bool TryUseItem();
    bool IsValidPosition(int px, int py, int rot, TetrominoType type = TetrominoType::None) const;

    // 渲染辅助函数
    void CalculateLayout();
    void DrawBlock(TerminalCanvas& canvas, int pixel_x, int pixel_y, Pixel base_color, bool ghost = false);
    void DrawMiniTetromino(TerminalCanvas& canvas, int box_x, int box_y, TetrominoType type);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    // 棋盘几何与自适应
    int cell_size_ = 2; // 2 或 3 像素
    int board_ox_ = 48; // 居中偏移 X
    int board_oy_ = 10; // 居中偏移 Y

    // 10x20 容器网格
    std::vector<std::vector<TetrominoType>> grid_;

    // 7-Bag 随机池与 Next 预览队列
    std::vector<TetrominoType> bag_;
    std::deque<TetrominoType> next_queue_;

    // 当前活动方块状态
    TetrominoType current_piece_ = TetrominoType::None;
    int piece_x_ = 3;
    int piece_y_ = 0;
    int piece_rot_ = 0;

    // Hold 暂存机制
    TetrominoType hold_piece_ = TetrominoType::None;
    bool can_hold_ = true;

    // 下落与锁死计时 (0.5s Lock Delay) + v1.2.0 速度挡位/增速倍率
    float gravity_timer_ = 0.0f;
    float gravity_interval_ = 0.8f;
    GameplayOverride gameplay_override_;
    SpeedTier active_speed_tier_ = SpeedTier::Medium;
    float active_accel_alpha_ = 1.0f;
    bool pending_config_refresh_ = false;
    bool tuning_mutated_in_run_ = false;
    float lock_delay_timer_ = 0.0f;
    static constexpr float kLockDelayThreshold = 0.5f; // 500ms 触底锁死延迟
    int lock_resets_count_ = 0;
    static constexpr int kMaxLockResets = 15;
    bool is_on_ground_ = false;

    // 消行与闪烁特效
    bool is_clearing_ = false;
    float clear_anim_timer_ = 0.0f;
    std::vector<int> cleared_rows_;
    float tetris_splash_timer_ = 0.0f;
    int last_tetris_points_ = 800;

    // 竞技手感 DAS / ARR 水平自动连移状态
    int das_dir_ = 0;           // -1: 左, 0: 无, +1: 右
    float das_timer_ = 0.0f;
    float arr_timer_ = 0.0f;
    static constexpr float kDasDelay = 0.15f;    // 150ms 首次连移延迟
    static constexpr float kArrInterval = 0.035f; // 35ms 连续步进间隔

    // 计分与统计
    int score_ = 0;
    int high_score_ = 0;
    int db_high_score_ = 0;
    int lines_cleared_ = 0;
    int level_ = 1;
    int coins_ = 0;

    bool is_game_over_ = false;
    bool is_paused_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    // v1.5.0 时间倒流完整确定性快照队列（上限 4 槽 -> 精确回溯最近 3 块已落方块）
    struct TetrisTurnSnapshot {
        std::vector<std::vector<TetrominoType>> grid;
        std::vector<TetrominoType> bag;
        std::deque<TetrominoType> next_queue;
        std::mt19937 rng;
        TetrominoType current_piece = TetrominoType::None;
        int piece_x = 0;
        int piece_y = 0;
        int piece_rot = 0;
        TetrominoType hold_piece = TetrominoType::None;
        bool can_hold = true;
        int score = 0;
        int lines_cleared = 0;
        int level = 1;
        int coins = 0;
    };
    bool item_mode_enabled_ = false;
    bool used_item_in_run_ = false;
    std::deque<TetrisTurnSnapshot> rewind_history_;
    float rewind_fx_timer_ = 0.0f;

    // v1.1.0 每日同种挑战与轨迹幽灵状态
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
