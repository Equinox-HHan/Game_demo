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

    // Day 4 自动化/无头逻辑自测专用接口
    float GetMarioX() const { return mario_box_.x; }
    float GetMarioY() const { return mario_box_.y; }
    float GetMarioVx() const { return vx_; }
    float GetMarioVy() const { return vy_; }
    bool IsGrounded() const { return is_grounded_; }
    float GetCameraX() const { return camera_x_; }
    int GetScore() const { return score_; }
    int GetCoins() const { return coins_collected_; }
    bool IsLevelClear() const { return state_ == MarioState::LevelClear; }
    const LevelMap& GetLevelMap() const { return level_map_; }

    void SimulateMove(float direction); // -1.0f: left, +1.0f: right, 0.0f: stop
    void SimulateJump();
    void SimulateJumpRelease();
    void ForceSetPosition(float x, float y);
    void ForceClearEntities() { goombas_.clear(); }

private:
    void ResetPlayer();
    void UpdatePlayerPhysics(float dt);
    void UpdateCamera();
    void UpdateEntities(float dt);
    void CheckEntityCollisions();
    void OnHeadHitTile(const RectF& tile_box);
    void TriggerDeath();
    void TriggerLevelClear();

    // 绘制子模块
    void DrawBackground(TerminalCanvas& canvas, int render_offset_y);
    void DrawLevelTiles(TerminalCanvas& canvas, int render_offset_y);
    void DrawGoombas(TerminalCanvas& canvas, int render_offset_y);
    void DrawMario(TerminalCanvas& canvas, int render_offset_y);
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

    // 摄像机单向卷轴
    float camera_x_ = 0.0f;

    // 游戏统计
    int score_ = 0;
    int high_score_ = 0;
    int coins_collected_ = 0;
    float time_remaining_ = 300.0f;
    bool is_game_over_ = false;
    bool should_exit_ = false;

    // 输入平滑缓冲与手感增强计时器
    float input_left_timer_ = 0.0f;
    float input_right_timer_ = 0.0f;
    bool sprint_active_ = false;
    float anim_timer_ = 0.0f;
    int anim_frame_ = 0;
    float coyote_timer_ = 0.0f;
    float jump_buffer_timer_ = 0.0f;
    bool last_jump_key_state_ = false;

    // 敌人列表
    std::vector<Goomba> goombas_;
};

} // namespace retro
