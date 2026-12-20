#pragma once

#include "games/IGame.h"
#include "LevelMap.h"
#include "Physics.h"
#include <vector>
#include <string>

namespace retro {

enum class MarioState {
    Normal,
    Jumping,
    Falling,
    Dead,
    FlagSliding,
    WalkingToCastle,
    LevelClear
};

struct Goomba {
    RectF box{0.0f, 0.0f, 6.0f, 5.0f};
    float vx = -18.0f;
    float vy = 0.0f;
    bool is_alive = true;
    bool is_squished = false;
    float squish_timer = 0.0f;
    bool is_grounded = false;
    int anim_frame = 0;
    float anim_timer = 0.0f;
};

// 弹跳震颤砖块 (Task 5.1: 问号砖/普通砖被顶击时向上微弹 2~3 像素落回)
struct BouncingBlock {
    int col = 0;
    int row = 0;
    TileType type = TileType::Air;
    float offset_y = 0.0f;
    float vy = -32.0f;
    bool active = true;
};

// 跃出并下落的金币动画实体 (Task 5.1: 顶问号砖跃出 5~7 像素并翻转)
struct BouncingCoin {
    float x = 0.0f;
    float y = 0.0f;
    float vy = -75.0f;
    float life = 0.42f;
    int anim_frame = 0;
    bool active = true;
};

// 浮空得分飘字效果 (如踩怪 +200, 顶金币 +200)
struct FloatingText {
    float x = 0.0f;
    float y = 0.0f;
    std::string text;
    Pixel color{255, 255, 255};
    float life = 0.60f;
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

    // Day 4 & Day 5 自动化/无头逻辑自测专用接口
    float GetMarioX() const { return mario_box_.x; }
    float GetMarioY() const { return mario_box_.y; }
    float GetMarioVx() const { return vx_; }
    float GetMarioVy() const { return vy_; }
    bool IsGrounded() const { return is_grounded_; }
    float GetCameraX() const { return camera_x_; }
    float GetMinCameraX() const { return min_camera_x_; }
    float GetMaxCameraX() const { return max_camera_x_; }
    float GetBacktrackBudget() const;
    int GetScore() const { return score_; }
    int GetCoins() const { return coins_collected_; }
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
    size_t GetBouncingCoinCount() const { return bouncing_coins_.size(); }
    size_t GetFloatingTextCount() const { return floating_texts_.size(); }

    void SimulateMove(float direction); // -1.0f: left, +1.0f: right, 0.0f: stop
    void SimulateJump();
    void SimulateJumpRelease();
    void ForceSetPosition(float x, float y);
    void ForceClearEntities() { goombas_.clear(); }
    void ForceAddGoomba(float x, float y, float vx = -18.0f);
    void ForceTriggerFlagpoleHit();
    void ForceFinishTimeTally();

private:
    void ResetPlayer();
    void UpdatePlayerPhysics(float dt);
    void UpdateCamera(float dt);
    void UpdateEntities(float dt);
    void UpdateEffects(float dt);
    void CheckEntityCollisions();
    void OnHeadHitTile(const RectF& tile_box);
    void TriggerDeath();
    void TriggerFlagpoleHit();
    void FinalizeGhostAndDaily(bool cleared, float final_x, float final_y);
    void FinalizeStageClear();
    void AddFloatingText(float x, float y, const std::string& text, Pixel color);

    // 绘制子模块
    void DrawBackground(TerminalCanvas& canvas, int render_offset_y);
    void DrawLevelTiles(TerminalCanvas& canvas, int render_offset_y);
    void DrawGoombas(TerminalCanvas& canvas, int render_offset_y);
    void DrawGhostMario(TerminalCanvas& canvas, int render_offset_y);
    void DrawMario(TerminalCanvas& canvas, int render_offset_y);
    void DrawEffects(TerminalCanvas& canvas, int render_offset_y);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;
    int render_offset_y_ = 0;

    LevelMap level_map_;
    RectF mario_box_{24.0f, 65.0f, mario_physics::kMarioW, mario_physics::kMarioH};
    float vx_ = 0.0f;
    float vy_ = 0.0f;
    bool is_grounded_ = false;
    bool facing_right_ = true;
    bool is_jump_held_ = false;

    MarioState state_ = MarioState::Normal;
    float death_timer_ = 0.0f;
    float clear_timer_ = 0.0f;
    float flag_y_ = 12.0f; // 终点旗帜当前高度 (随马里奥滑落)
    float time_tally_accum_ = 0.0f;
    bool score_persisted_ = false;

    // 弹性有限双向卷轴摄像机（可回退距离随已向前推进距离正相关增长）
    float camera_x_ = 0.0f;
    float furthest_x_ = 24.0f;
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

    // 输入平滑缓冲与手感增强计时器
    float input_left_timer_ = 0.0f;
    float input_right_timer_ = 0.0f;
    bool sprint_active_ = false;
    bool last_sprint_key_state_ = false;
    bool last_move_key_held_ = false;
    float anim_timer_ = 0.0f;
    int anim_frame_ = 0;
    float coyote_timer_ = 0.0f;
    float jump_buffer_timer_ = 0.0f;
    bool last_jump_key_state_ = false;

    // 实体与动态特效列表
    std::vector<Goomba> goombas_;
    std::vector<BouncingBlock> bouncing_blocks_;
    std::vector<BouncingCoin> bouncing_coins_;
    std::vector<FloatingText> floating_texts_;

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
