#pragma once

#include "games/IGame.h"
#include "LevelMap.h"
#include "Physics.h"
#include <vector>
#include <string>

namespace retro {

enum class MarioState {
    Normal,
    Dead,
    FlagSliding,
    WalkingToCastle,
    LevelClear
};

struct Goomba {
    RectF box{0.0f, 0.0f, mario_physics::kGoombaW, mario_physics::kGoombaH};
    float vx = -mario_physics::kGoombaSpeed;
    float vy = 0.0f;
    bool is_alive = true;
    bool is_squished = false;
    float squish_timer = 0.0f;
    bool is_grounded = false;
    int anim_frame = 0;
    float anim_timer = 0.0f;
};

// 弹跳震颤砖块 (仅互动砖 Question / Brick / BrickCracked 被顶击时向上微弹落回)
struct BouncingBlock {
    int col = 0;
    int row = 0;
    TileType type = TileType::Air;
    float offset_y = 0.0f;
    float vy = -44.0f;
    bool active = true;
};

// 普通砖第 2 击破碎飞溅粒子
struct BrickDebris {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float life = 0.65f;
    bool active = true;
};

// 跃出并下落的金币动画实体
struct BouncingCoin {
    float x = 0.0f;
    float y = 0.0f;
    float vy = -96.0f;
    float life = 0.44f;
    int anim_frame = 0;
    bool active = true;
};

// 浮空得分飘字效果
struct FloatingText {
    float x = 0.0f;
    float y = 0.0f;
    std::string text;
    Pixel color{255, 255, 255};
    float life = 0.65f;
    bool active = true;
};

// v1.5.0 无敌星彩虹星尘粒子
struct StarSparkle {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    Pixel color{255, 230, 80};
    float life = 0.42f;
    bool active = true;
};

class MarioGame : public IGame {
public:
    MarioGame();
    ~MarioGame() override = default;

    // IGame 统一生命周期接口
    void Init(int canvas_w, int canvas_h) override;
    void OnResize(int new_w, int new_h) override;
    void HandleInput(KeyCode key) override;
    void Update(float dt) override;
    void Render(TerminalCanvas& canvas) override;
    void OnOverlayClosed() override;

    bool IsGameOver() const override { return is_game_over_; }
    bool ShouldExit() const override { return should_exit_; }
    void Reset() override;
    GameReport GetReport() const override;
    std::string GetGameId() const override { return "mario"; }

    // v1.1.0 每日同种挑战与轨迹幽灵接口
    void ConfigureChallenge(const ChallengeConfig& cfg) override;
    void SetGhostReplay(const GhostReplay* ghost) override;
    const GhostReplay* GetLastRecordedGhost() const override { return has_last_ghost_ ? &last_recorded_ghost_ : nullptr; }
    bool HasExportableGhost() const override { return has_last_ghost_; }
    bool ExportLastGhost(std::string& out_path) override;
    void SetGhostVisible(bool visible) override { ghost_visible_ = visible; }
    bool IsGhostVisible() const override { return ghost_visible_; }
    std::string GetLastExportedPath() const override { return exported_ghost_path_; }

    // v1.5.0 物资商店与主动道具生命周期钩子（像素马里奥 · 无敌星）
    static constexpr float kStarDuration = 6.0f;
    static constexpr float kStarBlinkWarnSec = 1.5f;
    static constexpr int kStarKillScore = 200;

    void SetItemModeEnabled(bool enabled) override;
    bool IsItemModeEnabled() const override { return item_mode_enabled_ && !challenge_cfg_.IsDaily(); }
    bool IsAssistedRun() const override { return used_item_in_run_; }
    void RefreshShopState() override;

    bool SimulateUseItem();
    bool IsStarActive() const { return star_active_; }
    float GetStarTimer() const { return star_timer_; }

    // 自动化/无头逻辑自测专用查询接口
    float GetMarioX() const { return mario_box_.x; }
    float GetMarioY() const { return mario_box_.y; }
    float GetMarioVx() const { return vx_; }
    float GetMarioVy() const { return vy_; }
    bool IsGrounded() const { return is_grounded_; }
    bool IsPaused() const { return is_paused_; }
    float GetCameraX() const { return camera_x_; }
    float GetCameraY() const { return camera_y_; }
    float GetMinCameraX() const { return min_camera_x_; }
    float GetMaxCameraX() const { return max_camera_x_; }
    float GetBacktrackBudget() const;
    int GetScore() const { return score_; }
    int GetCoins() const { return coins_collected_; }
    int GetStompCombo() const { return stomp_combo_; }
    int GetLastFlagpoleBonus() const { return last_flagpole_bonus_; }
    MarioState GetMarioState() const { return state_; }
    bool IsLevelClear() const { return state_ == MarioState::LevelClear; }
    float GetTimeRemaining() const { return time_remaining_; }
    float GetFlagY() const { return flag_y_; }
    const LevelMap& GetLevelMap() const { return level_map_; }

    // 实体与动效自测查询
    size_t GetGoombaCount() const { return goombas_.size(); }
    const std::vector<Goomba>& GetGoombas() const { return goombas_; }
    std::vector<Goomba>& GetGoombasMutable() { return goombas_; }
    size_t GetBouncingBlockCount() const { return bouncing_blocks_.size(); }
    size_t GetBrickDebrisCount() const { return brick_debris_.size(); }
    size_t GetBouncingCoinCount() const { return bouncing_coins_.size(); }
    size_t GetFloatingTextCount() const { return floating_texts_.size(); }

    // 无头仿真控制接口
    void SimulateMove(float direction);       // -1.0f: left, +1.0f: right, 0.0f: stop (持续按住移动一步)
    void SimulateLightTap(float direction);   // 模拟真实玩家极短单次轻点微移
    void SimulateJump();
    void SimulateJumpRelease();
    void SetSprintActive(bool active) { sprint_active_ = active; }
    void ForceSetPosition(float x, float y);
    void ForceSetVelocity(float vx, float vy) { vx_ = vx; vy_ = vy; }
    void ForceClearEntities() { goombas_.clear(); }
    void ForceAddGoomba(float x, float y, float vx = -mario_physics::kGoombaSpeed);
    void ForceTriggerFlagpoleHit();
    void ForceFinishTimeTally();

private:
    void ResetPlayer();
    void UpdatePlayerPhysicsSubstep(float dt, int active_move_dir);
    void UpdatePlayerPhysics(float dt);
    void UpdateCamera(float dt);
    void SnapVerticalCamera();
    void UpdateEntities(float dt);
    void UpdateEffects(float dt);
    void CheckEntityCollisions();
    void OnHeadHitTile(int col, int row);
    void BumpGoombasOnTile(int col, int row);
    void SpawnBrickDebris(int col, int row);
    void SpawnStarSparkles(float world_x, float world_y, int count);
    bool TryUseItem();
    void TriggerDeath();
    void TriggerFlagpoleHit();
    void FinalizeGhostAndDaily(bool cleared, float final_x, float final_y);
    void FinalizeStageClear();
    void AddFloatingText(float x, float y, const std::string& text, Pixel color);

    // 绘制子模块
    void DrawBackground(TerminalCanvas& canvas, int render_offset_y);
    void DrawLevelTiles(TerminalCanvas& canvas, int render_offset_y);
    void DrawCastle(TerminalCanvas& canvas, int render_offset_y);
    void DrawGoombas(TerminalCanvas& canvas, int render_offset_y);
    void DrawGhostMario(TerminalCanvas& canvas, int render_offset_y);
    void DrawMario(TerminalCanvas& canvas, int render_offset_y);
    void DrawEffects(TerminalCanvas& canvas, int render_offset_y);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    LevelMap level_map_;
    RectF mario_box_{
        4.0f * mario_physics::kTileSize,
        12.0f * mario_physics::kTileSize - mario_physics::kMarioH,
        mario_physics::kMarioW,
        mario_physics::kMarioH
    };
    float vx_ = 0.0f;
    float vy_ = 0.0f;
    float prev_mario_bottom_ = 0.0f;
    float frame_max_fall_vy_ = 0.0f;
    bool is_grounded_ = false;
    bool facing_right_ = true;
    bool is_jump_held_ = false;
    bool is_paused_ = false;
    bool entered_castle_ = false;

    MarioState state_ = MarioState::Normal;
    float death_timer_ = 0.0f;
    float flag_y_ = 16.0f; // 终点旗帜当前世界 Y 坐标
    float time_tally_accum_ = 0.0f;
    bool score_persisted_ = false;
    int stomp_combo_ = 0;
    int last_flagpole_bonus_ = 0;
    float bump_sfx_cooldown_ = 0.0f;

    // 横向弹性有限回头摄像机 + 平滑垂直跟镜
    float camera_x_ = 0.0f;
    float camera_y_ = 0.0f;
    float furthest_x_ = 32.0f;
    float max_camera_x_ = 0.0f;
    float min_camera_x_ = 0.0f;
    float jump_hold_elapsed_ = 0.0f;

    // 游戏统计
    int score_ = 0;
    int high_score_ = 0;
    int coins_collected_ = 0;
    float time_remaining_ = 300.0f;
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    // 输入平滑缓冲与高摩擦精准操控状态
    float input_left_timer_ = 0.0f;
    float input_right_timer_ = 0.0f;
    int pending_tap_dir_ = 0;         // Windows 极短帧内单次轻点脉冲 (-1/0/+1)
    int last_move_dir_ = 0;           // 上一帧实时方向键状态 (-1/0/+1)
    bool sprint_active_ = false;
    bool last_sprint_key_state_ = false;
    bool last_jump_key_state_ = false;
    bool require_jump_release_ = false; // 关弹窗/重开/恢复暂停后等待跳跃键松开，杜绝串键误跳
    float anim_timer_ = 0.0f;
    int anim_frame_ = 0;
    float coyote_timer_ = 0.0f;
    float jump_buffer_timer_ = 0.0f;

    // 实体与动态特效列表
    std::vector<Goomba> goombas_;
    std::vector<BouncingBlock> bouncing_blocks_;
    std::vector<BrickDebris> brick_debris_;
    std::vector<BouncingCoin> bouncing_coins_;
    std::vector<FloatingText> floating_texts_;
    std::vector<StarSparkle> star_sparkles_;

    // v1.5.0 无敌星主动道具状态
    bool item_mode_enabled_ = false;
    bool used_item_in_run_ = false;
    bool star_active_ = false;
    float star_timer_ = 0.0f;
    float star_flash_phase_ = 0.0f;
    float star_trail_timer_ = 0.0f;

    // v1.1.0 每日同种挑战与 1-1 速通幽灵状态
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
};

} // namespace retro
