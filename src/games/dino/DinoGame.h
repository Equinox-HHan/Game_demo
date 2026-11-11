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

    // 无头/自动化自测辅助接口
    void SimulateJump();
    void SimulateDuck();
    int GetScore() const { return score_; }
    float GetDinoY() const { return dino_y_; }
    DinoState GetDinoState() const { return state_; }

private:
    void SpawnObstacle();
    void CheckCollisions();
    void DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color);
    void DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color);
    void DrawGround(TerminalCanvas& canvas, Pixel color);
    void DrawClouds(TerminalCanvas& canvas, Pixel color);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;
    float ground_y_ = 64.0f;

    // Dino 物理属性
    float dino_x_ = 16.0f;
    float dino_y_ = 0.0f; // 相对地面的垂直高度 (0 为贴地)
    float dino_vy_ = 0.0f;
    DinoState state_ = DinoState::Running;
    bool is_jumping_key_down_ = false;
    float duck_timer_ = 0.0f;

    // 动画步频
    float leg_anim_timer_ = 0.0f;
    int leg_frame_ = 0;

    // 关卡速度与障碍物
    float current_speed_ = 35.0f; // 像素/秒
    float spawn_cooldown_ = 0.0f;
    std::vector<Obstacle> obstacles_;
    std::vector<Cloud> clouds_;
    std::vector<int> ground_bumps_;

    // 计分与昼夜模式
    int score_ = 0;
    int high_score_ = 0;
    float score_accumulator_ = 0.0f;
    bool is_night_mode_ = false;
    float flash_score_timer_ = 0.0f; // 满百整百闪烁特效

    // 运行状态
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    std::mt19937 rng_;
};

} // namespace retro
