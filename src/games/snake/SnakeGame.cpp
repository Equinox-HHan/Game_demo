#include "games/snake/SnakeGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include <algorithm>
#include <chrono>

namespace retro {

SnakeGame::SnakeGame()
    : rng_(static_cast<unsigned int>(std::chrono::system_clock::now().time_since_epoch().count())) {
}

void SnakeGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;

    // 动态适应画布尺寸
    cell_size_ = 3;
    grid_w_ = std::max(16, (canvas_w_ - 8) / cell_size_);
    grid_h_ = std::max(10, (canvas_h_ - 12) / cell_size_);

    board_ox_ = (canvas_w_ - grid_w_ * cell_size_) / 2;
    board_oy_ = 8;

    high_score_ = LocalDatabase::Instance().GetHighScore("snake");

    Reset();
}

void SnakeGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;

    cell_size_ = 3;
    grid_w_ = std::max(16, (canvas_w_ - 8) / cell_size_);
    grid_h_ = std::max(10, (canvas_h_ - 12) / cell_size_);

    board_ox_ = (canvas_w_ - grid_w_ * cell_size_) / 2;
    board_oy_ = 8;

    for (auto& pt : snake_) {
        pt.x = std::clamp(pt.x, 0, grid_w_ - 1);
        pt.y = std::clamp(pt.y, 0, grid_h_ - 1);
    }
    food_pos_.x = std::clamp(food_pos_.x, 0, grid_w_ - 1);
    food_pos_.y = std::clamp(food_pos_.y, 0, grid_h_ - 1);
}

void SnakeGame::Reset() {
    snake_.clear();
    int start_x = grid_w_ / 3;
    int start_y = grid_h_ / 2;

    // 初始生成 4 格长的水平贪吃蛇 (朝右)
    snake_.push_front({start_x - 3, start_y});
    snake_.push_front({start_x - 2, start_y});
    snake_.push_front({start_x - 1, start_y});
    snake_.push_front({start_x,     start_y});

    current_dir_ = SnakeDir::Right;
    pending_dir_ = SnakeDir::Right;
    dir_locked_in_step_ = false;

    score_ = 0;
    coins_ = 0;
    foods_eaten_count_ = 0;
    step_timer_ = 0.0f;
    step_interval_ = 0.11f;

    is_paused_ = false;
    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;
    pulse_timer_ = 0.0f;

    golden_apple_.active = false;
    golden_apple_.timer = 0.0f;

    SpawnFood();
}

void SnakeGame::HandleInput(KeyCode key) {
    if (should_exit_) return;

    if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
        should_exit_ = true;
        return;
    }

    if (is_game_over_) {
        if (key == KeyCode::KeyR || key == KeyCode::Space || key == KeyCode::Enter) {
            Reset();
        }
        return;
    }

    if (key == KeyCode::Space) {
        is_paused_ = !is_paused_;
        return;
    }

    if (is_paused_) return;

    // 转向按键处理 (同一步内防快速二次掉头死锁)
    if (dir_locked_in_step_) return;

    if ((key == KeyCode::KeyW || key == KeyCode::Up) && current_dir_ != SnakeDir::Down) {
        pending_dir_ = SnakeDir::Up;
        dir_locked_in_step_ = true;
    } else if ((key == KeyCode::KeyS || key == KeyCode::Down) && current_dir_ != SnakeDir::Up) {
        pending_dir_ = SnakeDir::Down;
        dir_locked_in_step_ = true;
    } else if ((key == KeyCode::KeyA || key == KeyCode::Left) && current_dir_ != SnakeDir::Right) {
        pending_dir_ = SnakeDir::Left;
        dir_locked_in_step_ = true;
    } else if ((key == KeyCode::KeyD || key == KeyCode::Right) && current_dir_ != SnakeDir::Left) {
        pending_dir_ = SnakeDir::Right;
        dir_locked_in_step_ = true;
    }
}

void SnakeGame::SimulateDirection(SnakeDir dir) {
    if (dir == SnakeDir::Up && current_dir_ != SnakeDir::Down) pending_dir_ = SnakeDir::Up;
    else if (dir == SnakeDir::Down && current_dir_ != SnakeDir::Up) pending_dir_ = SnakeDir::Down;
    else if (dir == SnakeDir::Left && current_dir_ != SnakeDir::Right) pending_dir_ = SnakeDir::Left;
    else if (dir == SnakeDir::Right && current_dir_ != SnakeDir::Left) pending_dir_ = SnakeDir::Right;
}

void SnakeGame::ForceStep() {
    Step();
}

void SnakeGame::Update(float dt) {
    if (is_game_over_ || should_exit_ || is_paused_) return;

    pulse_timer_ += dt;

    // 更新金苹果倒计时
    if (golden_apple_.active) {
        golden_apple_.timer -= dt;
        if (golden_apple_.timer <= 0.0f) {
            golden_apple_.active = false;
        }
    }

    // 步进计时器
    step_timer_ += dt;
    if (step_timer_ >= step_interval_) {
        step_timer_ -= step_interval_;
        Step();
    }
}

void SnakeGame::Step() {
    current_dir_ = pending_dir_;
    dir_locked_in_step_ = false;

    GridPoint head = snake_.front();
    GridPoint next_head = head;

    switch (current_dir_) {
        case SnakeDir::Up:    next_head.y -= 1; break;
        case SnakeDir::Down:  next_head.y += 1; break;
        case SnakeDir::Left:  next_head.x -= 1; break;
        case SnakeDir::Right: next_head.x += 1; break;
    }

    // 1. 墙壁碰撞检测 (撞墙 Game Over)
    if (next_head.x < 0 || next_head.x >= grid_w_ || next_head.y < 0 || next_head.y >= grid_h_) {
        is_game_over_ = true;
        if (score_ > high_score_) {
            high_score_ = score_;
            is_new_record_ = true;
        }
        LocalDatabase::Instance().SaveScore("snake", score_, coins_);
        return;
    }

    // 2. 自身咬尾碰撞检测
    // 注意：如果蛇尾即将缩回且未吃到食物，咬到尾尖不算死；但为防止复杂边界，全身体检测
    for (size_t i = 0; i < snake_.size() - 1; ++i) {
        if (next_head == snake_[i]) {
            is_game_over_ = true;
            if (score_ > high_score_) {
                high_score_ = score_;
                is_new_record_ = true;
            }
            LocalDatabase::Instance().SaveScore("snake", score_, coins_);
            return;
        }
    }

    // 3. 推进蛇头
    snake_.push_front(next_head);

    // 4. 判定是否吃食
    bool ate_food = false;

    // 普通食物
    if (next_head == food_pos_) {
        ate_food = true;
        score_ += 100;
        foods_eaten_count_++;

        // 步频逐渐加速 (最快 0.045s)
        step_interval_ = std::max(0.045f, 0.11f - static_cast<float>(foods_eaten_count_) * 0.0025f);

        SpawnFood();

        // 每吃 4 颗普通食物，有较高概率刷出限时金苹果
        if (!golden_apple_.active && (foods_eaten_count_ % 4 == 0)) {
            SpawnGoldenApple();
        }
    }

    // 金苹果
    if (golden_apple_.active && next_head == golden_apple_.pos) {
        ate_food = true;
        score_ += 300;
        coins_ += 1;
        golden_apple_.active = false;
    }

    // 如果没有吃到任何食物，则移除尾部维持长度
    if (!ate_food) {
        snake_.pop_back();
    }
}

bool SnakeGame::IsOccupiedBySnake(const GridPoint& pt) const {
    for (const auto& seg : snake_) {
        if (seg == pt) return true;
    }
    return false;
}

void SnakeGame::SpawnFood() {
    std::uniform_int_distribution<int> x_dist(0, grid_w_ - 1);
    std::uniform_int_distribution<int> y_dist(0, grid_h_ - 1);

    int attempts = 0;
    while (attempts++ < 200) {
        GridPoint pt{x_dist(rng_), y_dist(rng_)};
        if (!IsOccupiedBySnake(pt)) {
            food_pos_ = pt;
            return;
        }
    }
}

void SnakeGame::SpawnGoldenApple() {
    std::uniform_int_distribution<int> x_dist(0, grid_w_ - 1);
    std::uniform_int_distribution<int> y_dist(0, grid_h_ - 1);

    int attempts = 0;
    while (attempts++ < 200) {
        GridPoint pt{x_dist(rng_), y_dist(rng_)};
        if (!IsOccupiedBySnake(pt) && !(pt == food_pos_)) {
            golden_apple_.pos = pt;
            golden_apple_.active = true;
            golden_apple_.timer = 6.5f; // 存活 6.5 秒
            return;
        }
    }
}

void SnakeGame::Render(TerminalCanvas& canvas) {
    canvas.Clear(colors::Black);

    // 1. 绘制外部金属框架与外框
    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, colors::DarkGray);

    // 2. 绘制棋盘边框 (霓虹青绿色发光边框)
    int bx = board_ox_ - 1;
    int by = board_oy_ - 1;
    int bw = grid_w_ * cell_size_ + 2;
    int bh = grid_h_ * cell_size_ + 2;

    canvas.DrawRect(bx, by, bw, bh, colors::CyberCyan);
    canvas.DrawRect(bx - 1, by - 1, bw + 2, bh + 2, Pixel{20, 45, 60});

    // 3. 绘制普通食物 (红苹果)
    DrawFood(canvas, food_pos_.x, food_pos_.y, colors::ClassicRed, false);

    // 4. 绘制闪烁金苹果
    if (golden_apple_.active) {
        // 限时快结束时高频闪烁
        bool blink = (golden_apple_.timer > 2.0f) || (static_cast<int>(golden_apple_.timer * 8) % 2 == 0);
        if (blink) {
            DrawFood(canvas, golden_apple_.pos.x, golden_apple_.pos.y, colors::CoinGold, true);
        }
    }

    // 5. 绘制蛇身 (自尾向头绘制渐变青绿色)
    size_t len = snake_.size();
    for (size_t i = len - 1; i > 0; --i) {
        float ratio = static_cast<float>(i) / static_cast<float>(len);
        uint8_t r = static_cast<uint8_t>(20 + ratio * 30);
        uint8_t g = static_cast<uint8_t>(180 + (1.0f - ratio) * 75);
        uint8_t b = static_cast<uint8_t>(80 + ratio * 140);
        Pixel body_col{r, g, b};
        DrawCell(canvas, snake_[i].x, snake_[i].y, body_col, true);
    }

    // 6. 绘制蛇头 (带灵动小眼睛)
    if (!snake_.empty()) {
        Pixel head_col = is_game_over_ ? colors::ClassicRed : colors::RetroGreen;
        DrawSnakeHead(canvas, snake_.front().x, snake_.front().y, current_dir_, head_col);
    }

    // 7. 绘制顶部 HUD
    DrawHUD(canvas);

    // 8. 暂停提示
    if (is_paused_ && !is_game_over_) {
        int pw = 24, ph = 8;
        int px = (canvas_w_ - pw) / 2;
        int py = (canvas_h_ - ph) / 2;
        canvas.FillRect(px, py, pw, ph, Pixel{20, 25, 35});
        canvas.DrawRect(px, py, pw, ph, colors::CyberCyan);
        int tr = py / 2;
        std::string p_str = "** PAUSED **";
        canvas.DrawText(px + (pw - (int)p_str.length()) / 2, (tr + 2) * 2, p_str, colors::CoinGold);
        return;
    }

    // 9. 游戏结束弹窗
    if (is_game_over_) {
        int popup_w = std::min(42, canvas_w_ - 6);
        int popup_h = 16;
        int popup_x = (canvas_w_ - popup_w) / 2;
        int popup_y = (canvas_h_ - popup_h) / 2;

        canvas.FillRect(popup_x, popup_y, popup_w, popup_h, Pixel{25, 20, 30});
        canvas.DrawRect(popup_x, popup_y, popup_w, popup_h, colors::ClassicRed);

        int tr = popup_y / 2;
        std::string t1 = "G A M E   O V E R";
        canvas.DrawText(popup_x + (popup_w - (int)t1.length()) / 2, (tr + 2) * 2, t1, colors::ClassicRed);

        std::string t2 = is_new_record_ ? "* NEW HIGH SCORE *" : ("FINAL SCORE: " + std::to_string(score_));
        Pixel c2 = is_new_record_ ? colors::CoinGold : colors::White;
        canvas.DrawText(popup_x + (popup_w - (int)t2.length()) / 2, (tr + 4) * 2, t2, c2);

        std::string t3 = "[R] RESTART | [Q] QUIT";
        canvas.DrawText(popup_x + (popup_w - (int)t3.length()) / 2, (tr + 6) * 2, t3, colors::AmberYellow);
    }
}

void SnakeGame::DrawCell(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool rounded) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    canvas.FillRect(px, py, cell_size_, cell_size_, color);
    if (rounded) {
        // 轻微切角，呈现复古圆润肉感
        canvas.SetPixel(px, py, Pixel{10, 20, 30});
    }
}

void SnakeGame::DrawSnakeHead(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    canvas.FillRect(px, py, cell_size_, cell_size_, color);

    // 根据面朝方向点缀眼睛像素
    Pixel eye_color = is_game_over_ ? colors::ClassicRed : colors::White;
    Pixel pupil_color = colors::Black;

    switch (dir) {
        case SnakeDir::Up:
            canvas.SetPixel(px, py, eye_color);
            canvas.SetPixel(px + 2, py, eye_color);
            break;
        case SnakeDir::Down:
            canvas.SetPixel(px, py + 2, eye_color);
            canvas.SetPixel(px + 2, py + 2, eye_color);
            break;
        case SnakeDir::Left:
            canvas.SetPixel(px, py, eye_color);
            canvas.SetPixel(px, py + 2, eye_color);
            break;
        case SnakeDir::Right:
            canvas.SetPixel(px + 2, py, eye_color);
            canvas.SetPixel(px + 2, py + 2, eye_color);
            break;
    }
}

void SnakeGame::DrawFood(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool pulse) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    canvas.FillRect(px, py, cell_size_, cell_size_, color);

    // 顶端苹果柄
    if (pulse) {
        canvas.SetPixel(px + 1, py, colors::White); // 闪烁高光点
    } else {
        canvas.SetPixel(px + 1, py, colors::RetroGreen); // 绿叶
    }
}

void SnakeGame::DrawHUD(TerminalCanvas& canvas) {
    // 标题与操作指南 (超清晰原生字体)
    canvas.DrawText(2, 2, "RETRO SNAKE // 1997 CLASSIC", colors::RetroGreen);
    canvas.DrawText(2, 4, "WASD: MOVE | SPACE: PAUSE | Q: EXIT", colors::LightGray);

    // 右侧积分看板
    std::string score_str = std::to_string(score_);
    std::string high_str = std::to_string(high_score_);
    std::string coins_str = std::to_string(coins_);

    std::string sc = "SCORE " + score_str + "  HI " + high_str;
    std::string extra = "COINS " + coins_str + "  LEN " + std::to_string(snake_.size());

    if (canvas_w_ >= 55) {
        canvas.DrawText(canvas_w_ - (int)sc.length() - 2, 2, sc, colors::White);
        canvas.DrawText(canvas_w_ - (int)extra.length() - 2, 4, extra, colors::CoinGold);
    }
}

GameReport SnakeGame::GetReport() const {
    GameReport report;
    report.game_id = "snake";
    report.current_score = score_;
    report.high_score = high_score_;
    report.coins_earned = coins_;
    report.is_new_record = is_new_record_;
    return report;
}

} // namespace retro
