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

    // 无头/自动化自测辅助接口
    void SimulateJump();
    void SimulateDuck();
    void ForceClearObstacles() { obstacles_.clear(); spawn_cooldown_ = 999.0f; }
    void ForceSpawnObstacle(ObstacleType type, float x);
    int GetScore() const { return score_; }
    float GetDinoX() const { return dino_x_; }
    float GetDinoY() const { return dino_y_; }
    DinoState GetDinoState() const { return state_; }

private:
    void SpawnObstacle();
    void CheckCollisions();
    void DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color);
    void DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color);
    void DrawGround(TerminalCanvas& canvas, Pixel color);
    void DrawClouds(TerminalCanvas& canvas, Pixel color);
    void DrawStarsAndMoon(TerminalCanvas& canvas);
    void DrawParticles(TerminalCanvas& canvas);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;
    float ground_y_ = 64.0f;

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
    float current_speed_ = 45.0f; // 像素/秒
    float spawn_cooldown_ = 0.0f;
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
    float speed_up_popup_timer_ = 0.0f; // 提速提示

    // 运行状态
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    std::mt19937 rng_;
};

} // namespace retro
