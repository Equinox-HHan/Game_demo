#include "games/dino/DinoGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace retro {

namespace {

// 16x16 超精细恐龙奔跑位图 (Frame 1)
const char* DINO_SPRITE_RUN1[] = {
    "...........#####",
    "...........#.###",
    "...........#####",
    "...........#####",
    "...........####.",
    "...........#####",
    "..#........###..",
    "..#.......######",
    "..##.....#######",
    "..##############",
    "...############.",
    "....##########..",
    ".....########...",
    "......##..##....",
    "......##...##...",
    ".....###...###.."
};

// 16x16 超精细恐龙奔跑位图 (Frame 2)
const char* DINO_SPRITE_RUN2[] = {
    "...........#####",
    "...........#.###",
    "...........#####",
    "...........#####",
    "...........####.",
    "...........#####",
    "..#........###..",
    "..#.......######",
    "..##.....#######",
    "..##############",
    "...############.",
    "....##########..",
    ".....########...",
    "......##..##....",
    ".....##....##...",
    "....###.....##.."
};

// 22x9 超精细恐龙俯冲下蹲位图 (Frame 1)
const char* DINO_SPRITE_DUCK1[] = {
    "................######",
    "................#.####",
    "................######",
    "...#............######",
    "...##..........#######",
    "...###################",
    "....#################.",
    "......##......##......",
    ".....###.....###......"
};

// 22x9 超精细恐龙俯冲下蹲位图 (Frame 2)
const char* DINO_SPRITE_DUCK2[] = {
    "................######",
    "................#.####",
    "................######",
    "...#............######",
    "...##..........#######",
    "...###################",
    "....#################.",
    ".....##........##.....",
    "....###.......###....."
};

// 单株仙人掌 (8 x 15)
const char* CACTUS_SINGLE[] = {
    "...##...",
    "...##...",
    ".####...",
    ".####.##",
    ".####.##",
    ".####.##",
    ".#######",
    ".#######",
    "...##.##",
    "...##...",
    "...##...",
    "...##...",
    "...##...",
    "...##...",
    "...##..."
};

// 双生仙人掌 (15 x 15)
const char* CACTUS_DOUBLE[] = {
    "...##......##..",
    "...##......##..",
    ".####....####..",
    ".####.##.####.##",
    ".####.##.####.##",
    ".####.##.####.##",
    ".#######.#######",
    ".#######.#######",
    "...##.##...##.##",
    "...##......##..",
    "...##......##..",
    "...##......##..",
    "...##......##..",
    "...##......##..",
    "...##......##.."
};

// 巨型高仙人掌 (9 x 18)
const char* CACTUS_TALL[] = {
    "....##...",
    "....##...",
    "..####...",
    "..####.##",
    "..####.##",
    ".#######.",
    ".#######.",
    "....##.##",
    "....##...",
    "....##...",
    "..####...",
    ".#######.",
    ".#######.",
    "....##...",
    "....##...",
    "....##...",
    "....##...",
    "....##..."
};

// 16x9 翼龙双帧扇翅动画位图
const char* BIRD_FRAME_UP[] = {
    "......##........",
    ".....####.......",
    "....######......",
    "...########.....",
    "..##########....",
    ".###############",
    "..##.###.##...##",
    ".....##.........",
    ".....#.........."
};

const char* BIRD_FRAME_DOWN[] = {
    "................",
    ".....#..........",
    ".....##.........",
    "..##.###.##...##",
    ".###############",
    "..##########....",
    "...########.....",
    "....######......",
    ".....####......."
};

struct Box {
    float x0, y0, x1, y1;
};

inline bool CheckOverlap(const Box& a, const Box& b) {
    return (a.x0 < b.x1) && (a.x1 > b.x0) && (a.y0 < b.y1) && (a.y1 > b.y0);
}

} // namespace

DinoGame::DinoGame()
    : rng_(static_cast<unsigned int>(std::chrono::system_clock::now().time_since_epoch().count())) {
}

void DinoGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;
    ground_y_ = static_cast<float>(canvas_h_ - 14);

    high_score_ = LocalDatabase::Instance().GetHighScore("dino");

    Reset();
}

void DinoGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;
    ground_y_ = static_cast<float>(canvas_h_ - 14);
}

void DinoGame::Reset() {
    dino_x_ = 16.0f;
    dino_y_ = 0.0f;
    dino_vy_ = 0.0f;
    state_ = DinoState::Running;
    is_jumping_key_down_ = false;
    jump_hold_timer_ = 0.0f;
    duck_timer_ = 0.0f;
    current_speed_ = 48.0f;
    spawn_cooldown_ = 1.2f;

    score_ = 0;
    coins_ = 0;
    score_accumulator_ = 0.0f;
    is_night_mode_ = false;
    star_twinkle_timer_ = 0.0f;
    flash_score_timer_ = 0.0f;
    speed_up_popup_timer_ = 0.0f;

    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;

    obstacles_.clear();
    clouds_.clear();
    stars_.clear();
    particles_.clear();

    // 初始化背景云朵
    std::uniform_real_distribution<float> cloud_x_dist(0.0f, static_cast<float>(canvas_w_));
    std::uniform_real_distribution<float> cloud_y_dist(8.0f, ground_y_ - 26.0f);
    for (int i = 0; i < 5; ++i) {
        clouds_.push_back({cloud_x_dist(rng_), cloud_y_dist(rng_), 6.0f + (i % 3) * 2.5f});
    }

    // 初始化星空 (黑夜模式用)
    std::uniform_int_distribution<int> star_x_dist(4, canvas_w_ - 4);
    std::uniform_int_distribution<int> star_y_dist(4, static_cast<int>(ground_y_ - 20));
    std::uniform_int_distribution<int> star_p_dist(0, 3);
    for (int i = 0; i < 18; ++i) {
        stars_.push_back({star_x_dist(rng_), star_y_dist(rng_), star_p_dist(rng_)});
    }
}

void DinoGame::HandleInput(KeyCode key) {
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

    // 游戏中按键处理（全面支持自定义改键）
    if (kb.Matches(key, ActionId::ActionPrimary) || kb.Matches(key, ActionId::MoveUp)) {
        if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
            // 科学起跳初速度 -102.0f，重力 210.0f，顶点跃升达 24.8 像素，完全从容超越所有障碍
            dino_vy_ = -102.0f;
            state_ = DinoState::Jumping;
            is_jumping_key_down_ = true;
            jump_hold_timer_ = 0.22f; // 长按升力时间窗口
            duck_timer_ = 0.0f;
            RetroAudio::Instance().Play(SfxId::Jump);
        }
    } else if (kb.Matches(key, ActionId::MoveDown)) {
        if (state_ == DinoState::Jumping) {
            // 空中俯冲急坠冲量：瞬间向下加速下潜
            dino_vy_ = std::max(dino_vy_ + 70.0f, 90.0f);
            state_ = DinoState::Ducking;
        } else if (state_ == DinoState::Running) {
            state_ = DinoState::Ducking;
            duck_timer_ = 0.45f;
        }
    }
}

void DinoGame::SimulateJump() {
    if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
        dino_vy_ = -102.0f;
        state_ = DinoState::Jumping;
        is_jumping_key_down_ = true;
        jump_hold_timer_ = 0.22f;
        duck_timer_ = 0.0f;
    }
}

void DinoGame::SimulateDuck() {
    if (state_ == DinoState::Jumping) {
        dino_vy_ = std::max(dino_vy_ + 70.0f, 90.0f);
        state_ = DinoState::Ducking;
    } else if (state_ == DinoState::Running) {
        state_ = DinoState::Ducking;
        duck_timer_ = 0.45f;
    }
}

void DinoGame::Update(float dt) {
    if (is_game_over_ || should_exit_) return;

    dt = std::min(dt, 0.05f);

    // 1. 物理重力与垂直动力学标定
    const float GRAVITY = 210.0f; // 重力加速度 px/s^2

    // 实时键态检测：真正支持轻按小跳/长按高跳，以及平滑持续下蹲（兼容自定义改键）
    TerminalDriver& driver = TerminalDriver::Instance();
    if (driver.HasRealTimeKeyState()) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool jump_held = kb.IsActionHeld(ActionId::ActionPrimary) || kb.IsActionHeld(ActionId::MoveUp);
        if (state_ == DinoState::Jumping && is_jumping_key_down_ && !jump_held) {
            is_jumping_key_down_ = false;
            jump_hold_timer_ = 0.0f;
            if (dino_vy_ < -30.0f) {
                dino_vy_ *= 0.65f; // 松开跳跃键平滑截断上升速度，实现真实可变跳跃高度
            }
        }

        bool duck_held = kb.IsActionHeld(ActionId::MoveDown);
        if (duck_held && dino_y_ <= 0.0f && state_ != DinoState::Dead) {
            state_ = DinoState::Ducking;
            duck_timer_ = std::max(duck_timer_, 0.12f);
        }
    }

    if (jump_hold_timer_ > 0.0f) {
        jump_hold_timer_ -= dt;
        // 长按跳跃持续提供平稳浮空升力
        if (is_jumping_key_down_ && dino_vy_ < 0.0f) {
            dino_vy_ -= 35.0f * dt;
        }
    }

    if (state_ == DinoState::Jumping || dino_y_ > 0.0f) {
        dino_vy_ += GRAVITY * dt;
        dino_y_ -= dino_vy_ * dt;

        if (dino_y_ <= 0.0f) {
            dino_y_ = 0.0f;
            dino_vy_ = 0.0f;
            state_ = (duck_timer_ > 0.0f) ? DinoState::Ducking : DinoState::Running;
            is_jumping_key_down_ = false;

            // 落地激起扬尘微粒
            for (int p = 0; p < 3; ++p) {
                particles_.push_back({
                    dino_x_ + 4.0f + p * 3.0f,
                    ground_y_ - 1.0f,
                    -15.0f - (p % 2) * 10.0f,
                    -12.0f - p * 6.0f,
                    0.25f,
                    0.25f
                });
            }
        }
    }

    // 下蹲计时器
    if (duck_timer_ > 0.0f) {
        duck_timer_ -= dt;
        if (duck_timer_ <= 0.0f && state_ == DinoState::Ducking && dino_y_ <= 0.0f) {
            state_ = DinoState::Running;
        }
    }

    // 2. 奔跑扬尘微粒生成
    if (state_ == DinoState::Running && dino_y_ <= 0.0f) {
        dust_spawn_timer_ += dt;
        if (dust_spawn_timer_ >= 0.12f) {
            dust_spawn_timer_ = 0.0f;
            particles_.push_back({
                dino_x_ - 1.0f,
                ground_y_ - 1.0f,
                -20.0f,
                -8.0f,
                0.22f,
                0.22f
            });
        }
    }

    // 更新扬尘粒子
    for (size_t i = 0; i < particles_.size(); ) {
        particles_[i].x += particles_[i].vx * dt;
        particles_[i].y += particles_[i].vy * dt;
        particles_[i].life -= dt;
        if (particles_[i].life <= 0.0f) {
            particles_.erase(particles_.begin() + i);
        } else {
            ++i;
        }
    }

    // 3. 动画步态更新
    leg_anim_timer_ += dt;
    if (leg_anim_timer_ >= 0.08f) {
        leg_anim_timer_ = 0.0f;
        leg_frame_ = (leg_frame_ + 1) % 2;
    }

    // 4. 计分系统与速度递增
    score_accumulator_ += dt * 10.0f;
    if (score_accumulator_ >= 1.0f) {
        int add = static_cast<int>(score_accumulator_);
        int old_score = score_;
        score_ += add;
        score_accumulator_ -= add;

        // 每整百奖励 1 枚金币与闪烁特效
        if ((score_ / 100) > (old_score / 100)) {
            flash_score_timer_ = 1.0f;
            speed_up_popup_timer_ = 1.2f;
            coins_ += 1;
            RetroAudio::Instance().Play(SfxId::Coin);
        }

        // 昼夜模式切换 (每 500 分切换一次)
        is_night_mode_ = ((score_ / 500) % 2 == 1);
    }

    if (flash_score_timer_ > 0.0f) flash_score_timer_ -= dt;
    if (speed_up_popup_timer_ > 0.0f) speed_up_popup_timer_ -= dt;

    // 繁星闪烁相位推进
    if (is_night_mode_) {
        star_twinkle_timer_ += dt;
        if (star_twinkle_timer_ >= 0.35f) {
            star_twinkle_timer_ = 0.0f;
            for (auto& star : stars_) {
                star.twinkle_phase = (star.twinkle_phase + 1) % 4;
            }
        }
    }

    // 速度平滑平缓提升 (初始 48，最高 100)
    current_speed_ = 48.0f + std::min(static_cast<float>(score_) * 0.038f, 52.0f);

    // 5. 云朵更新
    for (auto& cloud : clouds_) {
        cloud.x -= cloud.speed * dt;
        if (cloud.x < -20.0f) {
            cloud.x = static_cast<float>(canvas_w_) + 10.0f;
            std::uniform_real_distribution<float> y_dist(6.0f, ground_y_ - 26.0f);
            cloud.y = y_dist(rng_);
        }
    }

    // 6. 障碍物生成与移动
    spawn_cooldown_ -= dt;
    if (spawn_cooldown_ <= 0.0f) {
        SpawnObstacle();
    }

    for (size_t i = 0; i < obstacles_.size(); ) {
        obstacles_[i].x -= current_speed_ * dt;

        // 翼龙扇翅动画
        if (obstacles_[i].type == ObstacleType::BirdLow || obstacles_[i].type == ObstacleType::BirdHigh) {
            obstacles_[i].anim_timer += dt;
            if (obstacles_[i].anim_timer >= 0.14f) {
                obstacles_[i].anim_timer = 0.0f;
                obstacles_[i].anim_frame = (obstacles_[i].anim_frame + 1) % 2;
            }
        }

        if (obstacles_[i].x + obstacles_[i].width < -5.0f) {
            obstacles_.erase(obstacles_.begin() + i);
        } else {
            ++i;
        }
    }

    // 7. 高精度多盒复合碰撞检测
    CheckCollisions();
}

void DinoGame::SpawnObstacle() {
    float min_distance = 55.0f + current_speed_ * 0.35f;
    if (!obstacles_.empty()) {
        float last_x = obstacles_.back().x;
        if (static_cast<float>(canvas_w_) - last_x < min_distance) {
            return;
        }
    }

    std::uniform_int_distribution<int> type_dist(0, 100);
    int roll = type_dist(rng_);

    Obstacle obs;
    obs.x = static_cast<float>(canvas_w_) + 5.0f;

    if (score_ > 200 && roll > 72) {
        // 生成空中翼龙
        bool low = (roll > 86);
        obs.type = low ? ObstacleType::BirdLow : ObstacleType::BirdHigh;
        obs.width = 16.0f;
        obs.height = 9.0f;
        // Low: 离地 14 像素 (Ducking 状态高度仅 6 像素，轻松贴地滑过；站立 16 像素必撞)
        // High: 离地 22 像素 (奔跑可直接通过，起跳会撞击)
        obs.y = low ? (ground_y_ - 14.0f) : (ground_y_ - 22.0f);
    } else if (roll > 45) {
        // 双连仙人掌
        obs.type = ObstacleType::CactusDouble;
        obs.width = 15.0f;
        obs.height = 15.0f;
        obs.y = ground_y_ - obs.height;
    } else if (roll > 20) {
        // 巨型高仙人掌
        obs.type = ObstacleType::CactusTall;
        obs.width = 9.0f;
        obs.height = 18.0f;
        obs.y = ground_y_ - obs.height;
    } else {
        // 单株仙人掌
        obs.type = ObstacleType::CactusSingle;
        obs.width = 8.0f;
        obs.height = 15.0f;
        obs.y = ground_y_ - obs.height;
    }

    obstacles_.push_back(obs);

    std::uniform_real_distribution<float> cd_dist(1.3f, 2.6f);
    spawn_cooldown_ = cd_dist(rng_);
}

void DinoGame::CheckCollisions() {
    // 构造恐龙的高精度复合碰撞体 (Compound Multi-Box)
    // 消除单一包围盒在头颈下部、后腿下部的大面积“空气死区”
    std::vector<Box> dino_boxes;

    if (state_ == DinoState::Ducking) {
        // 下蹲俯冲态：极致扁平流线盒 (宽 17 x 高 5.5 像素，贴地滑行)
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - 9.0f;
        dino_boxes.push_back({dx + 3.0f, dy + 3.5f, dx + 20.0f, dy + 9.0f});
    } else {
        // 站立/跳跃态：头部盒 + 躯干核心盒 + 双腿盒 (三盒贴合)
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - 16.0f;

        // 1. 头部盒 (靠右上)
        dino_boxes.push_back({dx + 9.5f, dy + 1.0f, dx + 15.0f, dy + 6.0f});
        // 2. 躯干胸腹核心盒
        dino_boxes.push_back({dx + 4.0f, dy + 6.0f, dx + 13.0f, dy + 12.0f});
        // 3. 腿部盒 (较窄，避免被跳跃擦过障碍的边缘误判)
        dino_boxes.push_back({dx + 6.0f, dy + 12.0f, dx + 11.5f, dy + 15.5f});
    }

    for (const auto& obs : obstacles_) {
        // 障碍物采用带内缩保护边缘 (Inset Padding) 的紧凑盒
        Box obs_box;
        if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
            obs_box = {obs.x + 2.5f, obs.y + 1.5f, obs.x + obs.width - 2.5f, obs.y + obs.height - 1.5f};
        } else {
            obs_box = {obs.x + 2.0f, obs.y + 1.0f, obs.x + obs.width - 2.0f, obs.y + obs.height};
        }

        // 精细多盒求交判定
        bool hit = false;
        for (const auto& dbox : dino_boxes) {
            if (CheckOverlap(dbox, obs_box)) {
                hit = true;
                break;
            }
        }

        if (hit) {
            is_game_over_ = true;
            state_ = DinoState::Dead;
            RetroAudio::Instance().Play(SfxId::GameOver);
            TerminalCanvas::RequestGlobalShake(2, 0.16f);

            if (score_ > high_score_) {
                high_score_ = score_;
                is_new_record_ = true;
            }

            LocalDatabase::Instance().SaveScore("dino", score_, coins_);
            break;
        }
    }
}

void DinoGame::Render(TerminalCanvas& canvas) {
    Pixel bg_color = is_night_mode_ ? Pixel{12, 16, 24} : colors::Black;
    canvas.Clear(bg_color);

    Pixel main_fg = is_night_mode_ ? colors::CyberCyan : colors::White;
    Pixel accent_color = is_night_mode_ ? Pixel{80, 110, 130} : colors::LightGray;
    Pixel dino_color = is_game_over_ ? colors::ClassicRed : main_fg;

    // 1. 黑夜模式渲染皎洁月亮与繁星
    if (is_night_mode_) {
        DrawStarsAndMoon(canvas);
    }

    // 2. 绘制浮云
    DrawClouds(canvas, is_night_mode_ ? Pixel{40, 50, 65} : Pixel{70, 80, 95});

    // 3. 绘制地面 (带分层砂砾质感)
    DrawGround(canvas, accent_color);

    // 4. 绘制奔跑与落地扬尘微粒
    DrawParticles(canvas);

    // 5. 绘制障碍物
    for (const auto& obs : obstacles_) {
        Pixel obs_col = (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh)
                        ? colors::AmberYellow
                        : (is_night_mode_ ? colors::RetroGreen : Pixel{60, 200, 90});
        DrawObstacle(canvas, obs, obs_col);
    }

    // 6. 绘制小恐龙
    int draw_dx = static_cast<int>(dino_x_);
    int draw_dy = static_cast<int>(ground_y_ - dino_y_ - ((state_ == DinoState::Ducking) ? 9 : 16));
    DrawDino(canvas, draw_dx, draw_dy, dino_color);

    // 7. 绘制顶部 HUD 与超清文字
    DrawHUD(canvas);

    // 8. 游戏结束弹窗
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

void DinoGame::DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color) {
    if (state_ == DinoState::Ducking) {
        const char** sprite = (leg_frame_ == 0) ? DINO_SPRITE_DUCK1 : DINO_SPRITE_DUCK2;
        for (int row = 0; row < 9; ++row) {
            for (int col = 0; col < 22; ++col) {
                char c = sprite[row][col];
                if (c == '#') {
                    canvas.SetPixel(draw_x + col, draw_y + row, color);
                } else if (c == 'o' || (row == 1 && col == 17 && state_ == DinoState::Dead)) {
                    canvas.SetPixel(draw_x + col, draw_y + row, state_ == DinoState::Dead ? colors::ClassicRed : colors::Black);
                }
            }
        }
    } else {
        const char** sprite = (leg_frame_ == 0 || state_ == DinoState::Jumping) ? DINO_SPRITE_RUN1 : DINO_SPRITE_RUN2;
        for (int row = 0; row < 16; ++row) {
            for (int col = 0; col < 16; ++col) {
                char c = sprite[row][col];
                if (c == '#') {
                    canvas.SetPixel(draw_x + col, draw_y + row, color);
                } else if (c == 'o' || (row == 1 && col == 12 && state_ == DinoState::Dead)) {
                    canvas.SetPixel(draw_x + col, draw_y + row, state_ == DinoState::Dead ? colors::ClassicRed : colors::Black);
                }
            }
        }
    }
}

void DinoGame::DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color) {
    int ox = static_cast<int>(obs.x);
    int oy = static_cast<int>(obs.y);

    if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
        const char** bsprite = (obs.anim_frame == 0) ? BIRD_FRAME_UP : BIRD_FRAME_DOWN;
        for (int r = 0; r < 9; ++r) {
            for (int c = 0; c < 16; ++c) {
                if (bsprite[r][c] == '#') {
                    canvas.SetPixel(ox + c, oy + r, color);
                }
            }
        }
        return;
    }

    if (obs.type == ObstacleType::CactusSingle) {
        for (int r = 0; r < 15; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (CACTUS_SINGLE[r][c] == '#') {
                    canvas.SetPixel(ox + c, oy + r, color);
                }
            }
        }
    } else if (obs.type == ObstacleType::CactusDouble) {
        for (int r = 0; r < 15; ++r) {
            for (int c = 0; c < 15; ++c) {
                if (CACTUS_DOUBLE[r][c] == '#') {
                    canvas.SetPixel(ox + c, oy + r, color);
                }
            }
        }
    } else if (obs.type == ObstacleType::CactusTall) {
        for (int r = 0; r < 18; ++r) {
            for (int c = 0; c < 9; ++c) {
                if (CACTUS_TALL[r][c] == '#') {
                    canvas.SetPixel(ox + c, oy + r, color);
                }
            }
        }
    }
}

void DinoGame::DrawGround(TerminalCanvas& canvas, Pixel color) {
    int gy = static_cast<int>(ground_y_);
    // 主地面地平线
    canvas.DrawLine(0, gy, canvas_w_ - 1, gy, color);

    // 次级砂砾细节层 (动态随分数移动)
    int offset = static_cast<int>(score_ * 3) % canvas_w_;
    for (int x = 0; x < canvas_w_; x += 5) {
        int px = (x - offset + canvas_w_) % canvas_w_;
        if ((px / 5) % 3 == 0) {
            canvas.SetPixel(px, gy + 2, Pixel{70, 75, 85});
            canvas.SetPixel(px + 1, gy + 2, Pixel{70, 75, 85});
        } else if ((px / 5) % 4 == 0) {
            canvas.SetPixel(px, gy + 4, Pixel{50, 55, 65});
        }
    }
}

void DinoGame::DrawClouds(TerminalCanvas& canvas, Pixel color) {
    for (const auto& cloud : clouds_) {
        int cx = static_cast<int>(cloud.x);
        int cy = static_cast<int>(cloud.y);
        if (cx < -20 || cx >= canvas_w_) continue;

        // 细腻的微型层次复古云朵
        canvas.DrawLine(cx + 3, cy, cx + 9, cy, color);
        canvas.DrawLine(cx + 1, cy + 1, cx + 13, cy + 1, color);
        canvas.DrawLine(cx, cy + 2, cx + 15, cy + 2, color);
    }
}

void DinoGame::DrawStarsAndMoon(TerminalCanvas& canvas) {
    // 绘制右上角皎洁新月
    int mx = canvas_w_ - 26;
    int my = 8;
    if (mx > 40) {
        const char* MOON[] = {
            ".###.",
            "##...",
            "##...",
            "##...",
            ".###."
        };
        for (int r = 0; r < 5; ++r) {
            for (int c = 0; c < 5; ++c) {
                if (MOON[r][c] == '#') {
                    canvas.SetPixel(mx + c, my + r, colors::AmberYellow);
                }
            }
        }
    }

    // 绘制闪烁繁星
    for (const auto& star : stars_) {
        if (star.x < canvas_w_) {
            uint8_t brightness = static_cast<uint8_t>(140 + (star.twinkle_phase % 2) * 90);
            canvas.SetPixel(star.x, star.y, Pixel{brightness, brightness, brightness});
        }
    }
}

void DinoGame::DrawParticles(TerminalCanvas& canvas) {
    for (const auto& p : particles_) {
        int px = static_cast<int>(p.x);
        int py = static_cast<int>(p.y);
        if (px >= 0 && px < canvas_w_ && py >= 0 && py < canvas_h_) {
            uint8_t alpha = static_cast<uint8_t>((p.life / p.max_life) * 200);
            canvas.SetPixel(px, py, Pixel{alpha, alpha, alpha});
        }
    }
}

void DinoGame::DrawHUD(TerminalCanvas& canvas) {
    const KeyBindings& kb = KeyBindings::Instance();
    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, is_night_mode_ ? Pixel{30, 45, 60} : colors::DarkGray);

    // 标题与动态操作指南
    canvas.DrawText(2, 2, TrPick("RETRO DINO // CHROME RUNNER", "复古小恐龙 // 无尽沙漠跑酷"), colors::CyberCyan);
    std::string ctrl = "[" + kb.GetKeyLabel(ActionId::ActionPrimary) + "] " + TrPick("JUMP", "跳跃") +
                       " | [" + kb.GetKeyLabel(ActionId::MoveDown) + "] " + TrPick("DUCK", "下蹲") +
                       " | [" + kb.GetKeyLabel(ActionId::OpenManual) + "] " + TrPick("HELP", "说明书") +
                       " | [Q] " + TrPick("EXIT", "退出");
    canvas.DrawText(2, 4, TruncateUtf8Cols(ctrl, std::max(20, canvas_w_ - 28)), colors::LightGray);

    // 提速闪烁提示
    if (speed_up_popup_timer_ > 0.0f) {
        canvas.DrawText(2, 6, TrPick(">> SPEED BOOST! +1 COIN <<", ">> 速度提升！金币 +1 <<"), colors::CoinGold);
    }

    // 右侧得分面板
    std::string score_str = std::to_string(score_);
    while (score_str.length() < 5) score_str = "0" + score_str;

    std::string high_str = std::to_string(high_score_);
    while (high_str.length() < 5) high_str = "0" + high_str;

    Pixel score_color = (flash_score_timer_ > 0.0f && static_cast<int>(flash_score_timer_ * 8) % 2 == 0)
                        ? colors::CoinGold
                        : colors::White;

    std::string sc_text = "HI " + high_str + "  " + score_str;
    if (canvas_w_ >= 55) {
        canvas.DrawText(canvas_w_ - DisplayWidthUtf8(sc_text) - 2, 2, sc_text, score_color);
        std::string spd = std::string(TrPick("SPD ", "速度 ")) + std::to_string((int)current_speed_) +
                          TrPick("  COINS ", "  金币 ") + std::to_string(coins_);
        canvas.DrawText(canvas_w_ - DisplayWidthUtf8(spd) - 2, 4, spd, colors::AmberYellow);
    }
}

GameReport DinoGame::GetReport() const {
    GameReport report;
    report.game_id = "dino";
    report.current_score = score_;
    report.high_score = high_score_;
    report.coins_earned = coins_;
    report.is_new_record = is_new_record_;
    return report;
}

} // namespace retro
