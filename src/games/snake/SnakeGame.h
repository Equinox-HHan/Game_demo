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
    bool IsOpposite(SnakeDir a, SnakeDir b) const;

    void DrawCell(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool rounded = false);
    void DrawSnakeHead(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color);
    void DrawSnakeTail(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color);
    void DrawFood(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool is_golden);
    void DrawHUD(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    // 棋盘网格参数 (高精 2x2 像素颗粒度)
    int cell_size_ = 2; // 每个单元格占据 2x2 像素 (颗粒度减小 50%，美感大幅跃升)
    int grid_w_ = 54;
    int grid_h_ = 34;
    int board_ox_ = 6;  // 棋盘在画布中的左偏移
    int board_oy_ = 8;  // 棋盘在画布中的上偏移

    // 贪吃蛇数据
    std::deque<GridPoint> snake_;
    SnakeDir current_dir_ = SnakeDir::Right;
    std::deque<SnakeDir> input_queue_; // 2 级连按输入缓冲队列

    // 食物与道具
    GridPoint food_pos_{12, 12};
    GoldenApple golden_apple_;
    int foods_eaten_count_ = 0;

    // 节拍时钟
    float step_timer_ = 0.0f;
    float step_interval_ = 0.095f; // 初始步频 95ms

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

    std::mt19937 rng_;
};

} // namespace retro
