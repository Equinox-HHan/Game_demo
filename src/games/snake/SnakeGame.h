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
};

struct GoldenApple {
    GridPoint pos;
    bool active = false;
    float timer = 0.0f; // 剩余存活时间 (秒)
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

    // 无头/自动化自测辅助接口
    void SimulateDirection(SnakeDir dir);
    void ForceStep();
    int GetScore() const { return score_; }
    int GetSnakeLength() const { return static_cast<int>(snake_.size()); }
    GridPoint GetHeadPos() const { return snake_.empty() ? GridPoint{0,0} : snake_.front(); }

private:
    void SpawnFood();
    void SpawnGoldenApple();
    void Step();
    bool IsOccupiedBySnake(const GridPoint& pt) const;

    void DrawCell(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool rounded = false);
    void DrawSnakeHead(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color);
    void DrawFood(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool pulse);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    // 棋盘网格参数
    int cell_size_ = 3; // 每个单元格占据 3x3 像素
    int grid_w_ = 34;   // 34 x 3 = 102 像素
    int grid_h_ = 22;   // 22 x 3 = 66 像素
    int board_ox_ = 9;  // 棋盘在画布中的左偏移
    int board_oy_ = 11; // 棋盘在画布中的上偏移

    // 贪吃蛇数据
    std::deque<GridPoint> snake_;
    SnakeDir current_dir_ = SnakeDir::Right;
    SnakeDir pending_dir_ = SnakeDir::Right;
    bool dir_locked_in_step_ = false;

    // 食物与道具
    GridPoint food_pos_{10, 10};
    GoldenApple golden_apple_;
    int foods_eaten_count_ = 0;

    // 节拍时钟
    float step_timer_ = 0.0f;
    float step_interval_ = 0.11f; // 初始步频 110ms

    // 计分与统计
    int score_ = 0;
    int high_score_ = 0;
    int coins_ = 0;
    bool is_paused_ = false;
    bool is_game_over_ = false;
    bool should_exit_ = false;
    bool is_new_record_ = false;

    // 呼吸动画
    float pulse_timer_ = 0.0f;

    std::mt19937 rng_;
};

} // namespace retro
