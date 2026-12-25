#pragma once

#include "games/IGame.h"
#include <vector>
#include <random>

namespace retro {

enum class DinoState {
    Running,
    Jumping,
    Ducking,
    Dead
};

enum class ObstacleType {
    CactusSingle,
    CactusDouble,
    CactusTall,
    BirdLow,
    BirdHigh
};

struct Obstacle {
    ObstacleType type;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    int anim_frame = 0;
    float anim_timer = 0.0f;
};

struct Cloud {
    float x = 0.0f;
    float y = 0.0f;
    float speed = 0.0f;
};

struct DustParticle {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float life = 0.0f;
    float max_life = 0.0f;
    bool custom_color = false;
    Pixel color{200, 200, 200};
};

struct Star {
    int x = 0;
    int y = 0;
    int twinkle_phase = 0;
};

class DinoGame : public IGame {
public:
    DinoGame();
    ~DinoGame() override = default;

    void Init(int canvas_w, int canvas_h) override;
    void OnResize(int new_w, int new_h) override;
    void HandleInput(KeyCode key) override;
    void Update(float dt) override;
    void Render(TerminalCanvas& canvas) override;

    bool IsGameOver() const override { return is_game_over_; }
    bool ShouldExit() const override { return should_exit_; }
    void Reset() override;
    GameReport GetReport() const override;
    std::string GetGameId() const override { return "dino"; }

    // v1.1.0 每日同种挑战与轨迹幽灵接口
    void ConfigureChallenge(const ChallengeConfig& cfg) override;
    void SetGhostReplay(const GhostReplay* ghost) override;
    const GhostReplay* GetLastRecordedGhost() const override { return has_last_ghost_ ? &last_recorded_ghost_ : nullptr; }
    bool HasExportableGhost() const override { return has_last_ghost_; }
    bool ExportLastGhost(std::string& out_path) override;
    void SetGhostVisible(bool visible) override { ghost_visible_ = visible; }
    bool IsGhostVisible() const override { return ghost_visible_; }
    std::string GetLastExportedPath() const override { return exported_ghost_path_; }

    // v1.2.0 速度挡位、增速系数 α 与固定场地配置接口
    void SetGameplayOverride(const GameplayOverride& ov) override;
    void RefreshGameplayConfig() override;
    void QueueGameplayConfigForNextRun() override { pending_config_refresh_ = true; }
    bool IsTuningMutatedInRun() const override { return tuning_mutated_in_run_; }

    // v1.5.0 物资商店与主动道具生命周期钩子（小恐龙 · 喷火器）
    void SetItemModeEnabled(bool enabled) override;
    bool IsItemModeEnabled() const override { return item_mode_enabled_ && !challenge_cfg_.IsDaily(); }
    bool IsAssistedRun() const override { return used_item_in_run_; }
    void RefreshShopState() override;

    // 无头/自动化自测辅助接口
    void SimulateJump();
    void SimulateDuck();
    bool SimulateUseItem();
    bool IsFlameActive() const { return flame_timer_ > 0.0f; }
    float GetFlameTimer() const { return flame_timer_; }
    float GetFlameCooldown() const { return flame_cooldown_; }
    void ForceClearObstacles() { obstacles_.clear(); spawn_cooldown_ = 999.0f; dist_since_last_spawn_ = 9999.0f; }
    void ForceSpawnObstacle(ObstacleType type, float x);
    int GetScore() const { return score_; }
    int GetCoins() const { return coins_; }
    bool IsSpeedBoostPopupActive() const { return speed_up_popup_timer_ > 0.0f && popup_is_speed_boost_; }
    bool IsMilestonePopupActive() const { return speed_up_popup_timer_ > 0.0f; }
    float GetGroundScrollPx() const { return ground_scroll_px_; }
    float GetDinoX() const { return dino_x_; }
    float GetDinoY() const { return dino_y_; }
    float GetCurrentSpeed() const { return current_speed_; }
    SpeedTier GetActiveSpeedTier() const { return active_speed_tier_; }
    float GetActiveAccelAlpha() const { return active_accel_alpha_; }
    DinoMapSize GetActiveMapSize() const { return active_map_size_; }
    int GetArenaWidth() const { return arena_w_; }
    int GetArenaHeight() const { return arena_h_; }
    int GetArenaOffsetX() const { return arena_ox_; }
    int GetArenaOffsetY() const { return arena_oy_; }
    bool IsArenaClamped() const { return arena_clamped_; }
    DinoState GetDinoState() const { return state_; }
    const std::vector<Obstacle>& GetObstacles() const { return obstacles_; }

private:
    void ResolveEffectiveTuning();
    void ComputeArenaLayout(bool shift_existing_entities);
    void RecomputeCurrentSpeed();
    void SetArenaPixel(TerminalCanvas& canvas, int lx, int ly, Pixel color) const;
    void BlendArenaPixel(TerminalCanvas& canvas, int lx, int ly, Pixel color, uint8_t alpha_pct) const;
    void SpawnObstacle();
    bool TryUseItem();
    void ApplyFlameIncineration();
    void CheckCollisions();
    void DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color);
    void DrawFlameCone(TerminalCanvas& canvas);
    void DrawGhostDino(TerminalCanvas& canvas);
    void DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color);
    void DrawGround(TerminalCanvas& canvas, Pixel color);
    void DrawClouds(TerminalCanvas& canvas, Pixel color);
    void DrawStarsAndMoon(TerminalCanvas& canvas);
    void DrawParticles(TerminalCanvas& canvas);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    // v1.2.0 居中固定逻辑场地（放缩终端边框不影响实际游戏区域）
    int arena_w_ = 120;
    int arena_h_ = 54;
    int arena_ox_ = 0;
    int arena_oy_ = 0;
    bool arena_clamped_ = false;
    float ground_y_ = 47.0f;

    // v1.2.0 速度挡位、增速系数 α 与场地尺寸状态
    GameplayOverride gameplay_override_;
    SpeedTier active_speed_tier_ = SpeedTier::Medium;
    float active_accel_alpha_ = 1.0f;
    DinoMapSize active_map_size_ = DinoMapSize::Medium;
    DinoSpeedParams speed_params_;
    bool pending_config_refresh_ = false;
    bool tuning_mutated_in_run_ = false;

    // Dino 物理属性 (高精标定)
    float dino_x_ = 16.0f;
    float dino_y_ = 0.0f; // 相对地面的垂直高度 (0 为贴地)
    float dino_vy_ = 0.0f;
    DinoState state_ = DinoState::Running;
    bool is_jumping_key_down_ = false;
    float jump_hold_timer_ = 0.0f;
    float duck_timer_ = 0.0f;

    // 动画步频
    float leg_anim_timer_ = 0.0f;
    int leg_frame_ = 0;

    // 关卡速度与障碍物
    float current_speed_ = 54.0f; // 像素/秒
    float spawn_cooldown_ = 0.0f;
    float dist_since_last_spawn_ = 9999.0f; // 上次刷障后已滚过距离（扣除障碍尾缘），确保小地图高速下安全间距不失效
    std::vector<Obstacle> obstacles_;
    std::vector<Cloud> clouds_;
    std::vector<Star> stars_;
    std::vector<DustParticle> particles_;
    float dust_spawn_timer_ = 0.0f;

    // 计分与昼夜模式
    int score_ = 0;
    int high_score_ = 0;
    int coins_ = 0;
    float score_accumulator_ = 0.0f;
    bool is_night_mode_ = false;
    float star_twinkle_timer_ = 0.0f;
    float flash_score_timer_ = 0.0f; // 满百整百闪烁特效
    float speed_up_popup_timer_ = 0.0f; // 提速/满百提示
    bool popup_is_speed_boost_ = false; // 区分“速度提升”与匀速/满速下的“满百奖励”
    float ground_scroll_px_ = 0.0f;     // 地面沙砾按真实 current_speed_ * dt 积分滚动 (mod 60)

    // 运行状态
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    // v1.5.0 喷火器主动道具状态
    static constexpr float kFlameDuration = 0.35f;
    static constexpr float kFlameCooldown = 0.40f;
    static constexpr float kFlameRangePx = 40.0f;
    static constexpr float kFlameHalfHStart = 2.5f;
    static constexpr float kFlameHalfHEnd = 8.5f;
    bool item_mode_enabled_ = false;
    bool used_item_in_run_ = false;
    float flame_timer_ = 0.0f;
    float flame_cooldown_ = 0.0f;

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
    std::mt19937 bg_rng_;
};

} // namespace retro
