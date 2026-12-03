#include "games/snake/SnakeGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include <algorithm>
#include <chrono>

namespace retro {

SnakeGame::SnakeGame()
    : rng_(static_cast<unsigned int>(std::chrono::system_clock::now().time_since_epoch().count())) {
}

void SnakeGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;

    // 高精细度 2x2 像素颗粒度：减小像素尺寸，网格面积翻倍，大幅提升细腻感
    cell_size_ = 2;
    grid_w_ = std::max(20, (canvas_w_ - 8) / cell_size_);
    grid_h_ = std::max(14, (canvas_h_ - 12) / cell_size_);

    board_ox_ = (canvas_w_ - grid_w_ * cell_size_) / 2;
    board_oy_ = 8;

    high_score_ = LocalDatabase::Instance().GetHighScore("snake");

    Reset();
}

void SnakeGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;

    cell_size_ = 2;
    grid_w_ = std::max(20, (canvas_w_ - 8) / cell_size_);
    grid_h_ = std::max(14, (canvas_h_ - 12) / cell_size_);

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
    input_queue_.clear();

    int start_x = grid_w_ / 3;
    int start_y = grid_h_ / 2;

    // 初始生成 4 格长的水平贪吃蛇 (朝右)
    snake_.push_front({start_x - 3, start_y});
    snake_.push_front({start_x - 2, start_y});
    snake_.push_front({start_x - 1, start_y});
    snake_.push_front({start_x,     start_y});

    current_dir_ = SnakeDir::Right;

    score_ = 0;
    coins_ = 0;
    foods_eaten_count_ = 0;
    step_timer_ = 0.0f;
    step_interval_ = 0.095f; // 初始步频 95ms

    is_paused_ = false;
    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;
    pulse_timer_ = 0.0f;
    tongue_timer_ = 0.0f;

    golden_apple_.active = false;
    golden_apple_.timer = 0.0f;

    SpawnFood();
}

bool SnakeGame::IsOpposite(SnakeDir a, SnakeDir b) const {
    return (a == SnakeDir::Up && b == SnakeDir::Down) ||
           (a == SnakeDir::Down && b == SnakeDir::Up) ||
           (a == SnakeDir::Left && b == SnakeDir::Right) ||
           (a == SnakeDir::Right && b == SnakeDir::Left);
}

void SnakeGame::HandleInput(KeyCode key) {
    if (should_exit_) return;

    const KeyBindings& kb = KeyBindings::Instance();

    if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
        should_exit_ = true;
        return;
    }

    if (is_game_over_) {
        if (kb.Matches(key, ActionId::Restart) || kb.Matches(key, ActionId::ActionPrimary) || key == KeyCode::Enter) {
            Reset();
        }
        return;
    }

    if (kb.Matches(key, ActionId::Pause) || kb.Matches(key, ActionId::ActionPrimary)) {
        is_paused_ = !is_paused_;
        return;
    }

    if (kb.Matches(key, ActionId::Restart)) {
        Reset();
        return;
    }

    if (is_paused_) return;

    // 2 级连按输入缓冲队列 (Input Queue) — 支持自定义方向键 + 箭头键
    SnakeDir next_dir = current_dir_;
    bool has_dir = false;

    if (kb.Matches(key, ActionId::MoveUp)) {
        next_dir = SnakeDir::Up;
        has_dir = true;
    } else if (kb.Matches(key, ActionId::MoveDown)) {
        next_dir = SnakeDir::Down;
        has_dir = true;
    } else if (kb.Matches(key, ActionId::MoveLeft)) {
        next_dir = SnakeDir::Left;
        has_dir = true;
    } else if (kb.Matches(key, ActionId::MoveRight)) {
        next_dir = SnakeDir::Right;
        has_dir = true;
    }

    if (has_dir) {
        SnakeDir last_dir = input_queue_.empty() ? current_dir_ : input_queue_.back();
        if (!IsOpposite(next_dir, last_dir) && next_dir != last_dir) {
            if (input_queue_.size() < 2) {
                input_queue_.push_back(next_dir);
            }
        }
    }
}

void SnakeGame::SimulateDirection(SnakeDir dir) {
    SnakeDir last_dir = input_queue_.empty() ? current_dir_ : input_queue_.back();
    if (!IsOpposite(dir, last_dir)) {
        input_queue_.push_back(dir);
    }
}

void SnakeGame::ForceStep() {
    Step();
}

void SnakeGame::Update(float dt) {
    if (is_game_over_ || should_exit_ || is_paused_) return;

    pulse_timer_ += dt;
    tongue_timer_ += dt;
    if (tongue_timer_ >= 0.45f) {
        tongue_timer_ = 0.0f;
    }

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
    // 弹出缓冲队列中的下一个方向
    if (!input_queue_.empty()) {
        current_dir_ = input_queue_.front();
        input_queue_.pop_front();
    }

    GridPoint head = snake_.front();
    GridPoint next_head = head;

    switch (current_dir_) {
        case SnakeDir::Up:    next_head.y -= 1; break;
        case SnakeDir::Down:  next_head.y += 1; break;
        case SnakeDir::Left:  next_head.x -= 1; break;
        case SnakeDir::Right: next_head.x += 1; break;
    }

    // 1. 墙壁碰撞检测
    if (next_head.x < 0 || next_head.x >= grid_w_ || next_head.y < 0 || next_head.y >= grid_h_) {
        is_game_over_ = true;
        RetroAudio::Instance().Play(SfxId::GameOver);
        TerminalCanvas::RequestGlobalShake(2, 0.14f);
        if (score_ > high_score_) {
            high_score_ = score_;
            is_new_record_ = true;
        }
        LocalDatabase::Instance().SaveScore("snake", score_, coins_);
        return;
    }

    // 2. 自身咬尾碰撞检测
    for (size_t i = 0; i < snake_.size() - 1; ++i) {
        if (next_head == snake_[i]) {
            is_game_over_ = true;
            RetroAudio::Instance().Play(SfxId::GameOver);
            TerminalCanvas::RequestGlobalShake(2, 0.14f);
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
        RetroAudio::Instance().Play(SfxId::EatFood);

        // 步频逐渐加速 (最快 0.045s)
        step_interval_ = std::max(0.045f, 0.095f - static_cast<float>(foods_eaten_count_) * 0.002f);

        SpawnFood();

        // 每吃 4 颗普通食物，高概率刷出限时金苹果
        if (!golden_apple_.active && (foods_eaten_count_ % 4 == 0)) {
            SpawnGoldenApple();
        }
    }

    // 金苹果
    if (golden_apple_.active && next_head == golden_apple_.pos) {
        ate_food = true;
        score_ += 350;
        coins_ += 1;
        golden_apple_.active = false;
        RetroAudio::Instance().Play(SfxId::GoldenApple);
        TerminalCanvas::RequestGlobalShake(1, 0.08f);
    }

    // 未吃到任何食物时正常缩尾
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
    while (attempts++ < 300) {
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
    while (attempts++ < 300) {
        GridPoint pt{x_dist(rng_), y_dist(rng_)};
        if (!IsOccupiedBySnake(pt) && !(pt == food_pos_)) {
            golden_apple_.pos = pt;
            golden_apple_.active = true;
            golden_apple_.max_timer = 7.0f;
            golden_apple_.timer = 7.0f;
            return;
        }
    }
}

void SnakeGame::Render(TerminalCanvas& canvas) {
    canvas.Clear(colors::Black);

    // 1. 绘制外部金属边框
    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, colors::DarkGray);

    // 2. 绘制棋盘边框 (双重霓虹发光边框)
    int bx = board_ox_ - 1;
    int by = board_oy_ - 1;
    int bw = grid_w_ * cell_size_ + 2;
    int bh = grid_h_ * cell_size_ + 2;

    canvas.DrawRect(bx, by, bw, bh, colors::CyberCyan);
    canvas.DrawRect(bx - 1, by - 1, bw + 2, bh + 2, Pixel{15, 35, 50});

    // 3. 绘制普通食物 (精细 2x2 鲜红苹果带绿叶与高光)
    DrawFood(canvas, food_pos_.x, food_pos_.y, colors::ClassicRed, false);

    // 4. 绘制闪烁金苹果 (四向闪烁金芒)
    if (golden_apple_.active) {
        bool blink = (golden_apple_.timer > 2.0f) || (static_cast<int>(golden_apple_.timer * 8) % 2 == 0);
        if (blink) {
            DrawFood(canvas, golden_apple_.pos.x, golden_apple_.pos.y, colors::CoinGold, true);
        }
    }

    // 5. 绘制蛇身 (自尾向头平滑渐变：Cyber Green 到 Deep Electric Blue)
    size_t len = snake_.size();
    for (size_t i = len - 1; i > 0; --i) {
        float ratio = static_cast<float>(i) / static_cast<float>(len);
        // 头部青绿 -> 尾部钴蓝
        uint8_t r = static_cast<uint8_t>(10 + ratio * 20);
        uint8_t g = static_cast<uint8_t>(240 - ratio * 150);
        uint8_t b = static_cast<uint8_t>(140 + ratio * 100);

        Pixel body_col{r, g, b};
        if (i == len - 1) {
            // 蛇尾优雅收拢
            DrawSnakeTail(canvas, snake_[i].x, snake_[i].y, current_dir_, body_col);
        } else {
            DrawCell(canvas, snake_[i].x, snake_[i].y, body_col, true);
        }
    }

    // 6. 绘制蛇头 (带明眸眼睛与吐信动画)
    if (!snake_.empty()) {
        Pixel head_col = is_game_over_ ? colors::ClassicRed : colors::RetroGreen;
        DrawSnakeHead(canvas, snake_.front().x, snake_.front().y, current_dir_, head_col);
    }

    // 7. 绘制顶部 HUD 与超清文字
    DrawHUD(canvas);

    // 8. 暂停提示
    if (is_paused_ && !is_game_over_) {
        int pw = 28, ph = 8;
        int px = (canvas_w_ - pw) / 2;
        int py = (canvas_h_ - ph) / 2;
        canvas.FillRect(px, py, pw, ph, Pixel{20, 25, 35});
        canvas.DrawRect(px, py, pw, ph, colors::CyberCyan);
        int tr = py / 2;
        std::string p_str = std::string("** ") + Tr(TextId::Paused) + " **";
        canvas.DrawText(px + std::max(1, (pw - DisplayWidthUtf8(p_str)) / 2), (tr + 2) * 2, p_str, colors::CoinGold);
        return;
    }

    // 9. 游戏结束弹窗
    if (is_game_over_) {
        int popup_w = std::min(48, canvas_w_ - 6);
        int popup_h = 16;
        int popup_x = (canvas_w_ - popup_w) / 2;
        int popup_y = (canvas_h_ - popup_h) / 2;

        canvas.FillRect(popup_x, popup_y, popup_w, popup_h, Pixel{25, 20, 30});
        canvas.DrawRect(popup_x, popup_y, popup_w, popup_h, colors::ClassicRed);

        int tr = popup_y / 2;
        std::string t1 = Tr(TextId::GameOver);
        canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(t1)) / 2), (tr + 2) * 2, t1, colors::ClassicRed);

        std::string t2 = is_new_record_
            ? std::string(Tr(TextId::NewRecord))
            : (std::string(TrPick("FINAL SCORE: ", "最终得分: ")) + std::to_string(score_) +
               TrPick("  COINS: ", "  金币: ") + std::to_string(coins_));
        Pixel c2 = is_new_record_ ? colors::CoinGold : colors::White;
        canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(t2)) / 2), (tr + 4) * 2, t2, c2);

        const KeyBindings& kb = KeyBindings::Instance();
        std::string t3 = "[" + kb.GetKeyLabel(ActionId::Restart) + "] " + TrPick("RESTART", "重开") +
                         " | [Q] " + TrPick("QUIT", "退出");
        canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(t3)) / 2), (tr + 6) * 2, t3, colors::AmberYellow);
    }
}

void SnakeGame::DrawCell(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool rounded) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    // 2x2 细致像素颗粒：左上微亮高光，右下暗角，呈现饱满立体的晶莹宝石质感
    if (rounded) {
        Pixel hi{static_cast<uint8_t>(std::min(255, color.r + 35)),
                 static_cast<uint8_t>(std::min(255, color.g + 35)),
                 static_cast<uint8_t>(std::min(255, color.b + 35))};
        Pixel lo{static_cast<uint8_t>(color.r * 0.75f),
                 static_cast<uint8_t>(color.g * 0.75f),
                 static_cast<uint8_t>(color.b * 0.75f)};
        canvas.SetPixel(px, py, hi);
        canvas.SetPixel(px + 1, py, color);
        canvas.SetPixel(px, py + 1, color);
        canvas.SetPixel(px + 1, py + 1, lo);
    } else {
        canvas.FillRect(px, py, cell_size_, cell_size_, color);
    }
}

void SnakeGame::DrawSnakeHead(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    // 蛇头 2x2 底色
    canvas.FillRect(px, py, cell_size_, cell_size_, color);

    // 根据朝向绘制明眸眼睛 (白色高光 + 黑色瞳孔)
    Pixel eye_color = is_game_over_ ? colors::ClassicRed : colors::White;

    switch (dir) {
        case SnakeDir::Up:
            canvas.SetPixel(px, py, eye_color);
            canvas.SetPixel(px + 1, py, eye_color);
            // 吐信动画
            if (tongue_timer_ < 0.12f && py - 1 >= board_oy_) {
                canvas.SetPixel(px, py - 1, colors::ClassicRed);
            }
            break;
        case SnakeDir::Down:
            canvas.SetPixel(px, py + 1, eye_color);
            canvas.SetPixel(px + 1, py + 1, eye_color);
            if (tongue_timer_ < 0.12f && py + 2 < board_oy_ + grid_h_ * cell_size_) {
                canvas.SetPixel(px, py + 2, colors::ClassicRed);
            }
            break;
        case SnakeDir::Left:
            canvas.SetPixel(px, py, eye_color);
            canvas.SetPixel(px, py + 1, eye_color);
            if (tongue_timer_ < 0.12f && px - 1 >= board_ox_) {
                canvas.SetPixel(px - 1, py, colors::ClassicRed);
            }
            break;
        case SnakeDir::Right:
            canvas.SetPixel(px + 1, py, eye_color);
            canvas.SetPixel(px + 1, py + 1, eye_color);
            if (tongue_timer_ < 0.12f && px + 2 < board_ox_ + grid_w_ * cell_size_) {
                canvas.SetPixel(px + 2, py, colors::ClassicRed);
            }
            break;
    }
}

void SnakeGame::DrawSnakeTail(TerminalCanvas& canvas, int gx, int gy, SnakeDir dir, Pixel color) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;
    (void)dir;

    // 蛇尾收窄，消除木棍感
    canvas.SetPixel(px, py, color);
    canvas.SetPixel(px + 1, py + 1, color);
}

void SnakeGame::DrawFood(TerminalCanvas& canvas, int gx, int gy, Pixel color, bool is_golden) {
    int px = board_ox_ + gx * cell_size_;
    int py = board_oy_ + gy * cell_size_;

    if (is_golden) {
        // 金苹果：金色晶体 + 周围动态闪烁金芒
        canvas.FillRect(px, py, cell_size_, cell_size_, colors::CoinGold);
        canvas.SetPixel(px, py, colors::White); // 高光

        // 闪烁金星粒子
        int pulse = static_cast<int>(pulse_timer_ * 6) % 2;
        if (pulse == 0) {
            if (py - 1 >= board_oy_) canvas.SetPixel(px, py - 1, Pixel{255, 235, 120});
            if (py + 2 < board_oy_ + grid_h_ * cell_size_) canvas.SetPixel(px + 1, py + 2, Pixel{255, 235, 120});
        } else {
            if (px - 1 >= board_ox_) canvas.SetPixel(px - 1, py + 1, Pixel{255, 235, 120});
            if (px + 2 < board_ox_ + grid_w_ * cell_size_) canvas.SetPixel(px + 2, py, Pixel{255, 235, 120});
        }
    } else {
        // 红苹果：2x2 饱满红果身 + 顶部微型绿叶
        canvas.SetPixel(px, py, Pixel{255, 40, 50});
        canvas.SetPixel(px + 1, py, Pixel{60, 220, 60}); // 绿叶
        canvas.SetPixel(px, py + 1, Pixel{220, 20, 30});
        canvas.SetPixel(px + 1, py + 1, Pixel{180, 15, 25});
    }
}

void SnakeGame::DrawHUD(TerminalCanvas& canvas) {
    const KeyBindings& kb = KeyBindings::Instance();
    canvas.DrawText(2, 2, TrPick("RETRO SNAKE // 1997 CLASSIC", "经典贪吃蛇 // 1997 复古版"), colors::RetroGreen);
    std::string ctrl = "[" + kb.GetKeyLabel(ActionId::MoveUp) + kb.GetKeyLabel(ActionId::MoveLeft) +
                       kb.GetKeyLabel(ActionId::MoveDown) + kb.GetKeyLabel(ActionId::MoveRight) + "] " + TrPick("MOVE", "移动") +
                       " | [" + kb.GetKeyLabel(ActionId::Pause) + "] " + TrPick("PAUSE", "暂停") +
                       " | [" + kb.GetKeyLabel(ActionId::OpenManual) + "] " + TrPick("HELP", "说明书") +
                       " | [Q] " + TrPick("EXIT", "退出");
    canvas.DrawText(2, 4, TruncateUtf8Cols(ctrl, std::max(20, canvas_w_ - 28)), colors::LightGray);

    // 金苹果限时倒计时条 (HUD 视觉化)
    if (golden_apple_.active) {
        float ratio = std::clamp(golden_apple_.timer / golden_apple_.max_timer, 0.0f, 1.0f);
        int total_bars = 6;
        int active_bars = static_cast<int>(ratio * total_bars + 0.5f);
        std::string bar = "[";
        for (int b = 0; b < total_bars; ++b) {
            bar += (b < active_bars) ? "=" : "-";
        }
        bar += "] " + std::to_string(static_cast<int>(golden_apple_.timer + 0.9f)) + "s";
        canvas.DrawText(2, 6, std::string(TrPick("GOLD ", "金苹果 ")) + bar, colors::CoinGold);
    }

    // 右侧积分看板
    std::string score_str = std::to_string(score_);
    std::string high_str = std::to_string(high_score_);
    std::string coins_str = std::to_string(coins_);

    std::string sc = std::string(TrPick("SCORE ", "得分 ")) + score_str + TrPick("  HI ", "  最高 ") + high_str;
    std::string extra = std::string(TrPick("COINS ", "金币 ")) + coins_str + TrPick("  LEN ", "  长度 ") + std::to_string(snake_.size());

    if (canvas_w_ >= 55) {
        canvas.DrawText(canvas_w_ - DisplayWidthUtf8(sc) - 2, 2, sc, colors::White);
        canvas.DrawText(canvas_w_ - DisplayWidthUtf8(extra) - 2, 4, extra, colors::CoinGold);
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
