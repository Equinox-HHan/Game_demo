#include "games/dino/DinoGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include <algorithm>
#include <chrono>

namespace retro {

namespace {

// 恐龙标准奔跑位图 (宽 9 x 高 10)
// 'X' 代表身体实心点, 'o' 代表眼部, '.' 代表空白
const char* DINO_SPRITE_RUN1[] = {
    "....#####",
    "....#.###",
    "....#####",
    "....####.",
    "....####.",
    ".#.#####.",
    "########.",
    ".######..",
    "..##.....",
    "..#.#...."
};

const char* DINO_SPRITE_RUN2[] = {
    "....#####",
    "....#.###",
    "....#####",
    "....####.",
    "....####.",
    ".#.#####.",
    "########.",
    ".######..",
    "..##.....",
    "..#..#..."
};

// 恐龙下蹲俯冲位图 (宽 12 x 高 5)
const char* DINO_SPRITE_DUCK1[] = {
    ".......#####",
    ".#.#####.###",
    "############",
    ".##########.",
    "...##..#...."
};

const char* DINO_SPRITE_DUCK2[] = {
    ".......#####",
    ".#.#####.###",
    "############",
    ".##########.",
    "...#..##...."
};

// 翼龙双帧扇翅动画位图 (宽 8 x 高 5)
const char* BIRD_FRAME_UP[] = {
    "..#.....",
    "..##....",
    "#######.",
    "..##..##",
    "........"
};

const char* BIRD_FRAME_DOWN[] = {
    "........",
    "..##....",
    "#######.",
    "..##..##",
    "..#....."
};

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
    dino_x_ = 14.0f;
    dino_y_ = 0.0f;
    dino_vy_ = 0.0f;
    state_ = DinoState::Running;
    is_jumping_key_down_ = false;
    duck_timer_ = 0.0f;
    current_speed_ = 42.0f;
    spawn_cooldown_ = 1.0f;

    score_ = 0;
    score_accumulator_ = 0.0f;
    is_night_mode_ = false;
    flash_score_timer_ = 0.0f;

    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;

    obstacles_.clear();
    clouds_.clear();
    ground_bumps_.clear();

    // 初始化初始背景云朵
    std::uniform_real_distribution<float> cloud_x_dist(0.0f, static_cast<float>(canvas_w_));
    std::uniform_real_distribution<float> cloud_y_dist(10.0f, ground_y_ - 25.0f);
    for (int i = 0; i < 4; ++i) {
        clouds_.push_back({cloud_x_dist(rng_), cloud_y_dist(rng_), 6.0f + (i % 3) * 2.0f});
    }

    // 初始化地面碎石纹理
    ground_bumps_.resize(canvas_w_ / 2, 0);
    std::uniform_int_distribution<int> bump_dist(0, 4);
    for (size_t i = 0; i < ground_bumps_.size(); ++i) {
        ground_bumps_[i] = bump_dist(rng_);
    }
}

void DinoGame::HandleInput(KeyCode key) {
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

    // 游戏中按键处理
    if (key == KeyCode::Space || key == KeyCode::KeyW || key == KeyCode::Up) {
        if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
            dino_vy_ = -52.0f; // 起跳初速度
            state_ = DinoState::Jumping;
            is_jumping_key_down_ = true;
        }
    } else if (key == KeyCode::KeyS || key == KeyCode::Down) {
        if (state_ == DinoState::Jumping) {
            // 空中俯冲下坠冲量
            dino_vy_ += 40.0f;
            state_ = DinoState::Ducking;
        } else if (state_ == DinoState::Running) {
            state_ = DinoState::Ducking;
            duck_timer_ = 0.35f; // 下蹲持续时长
        }
    }
}

void DinoGame::SimulateJump() {
    if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
        dino_vy_ = -52.0f;
        state_ = DinoState::Jumping;
        is_jumping_key_down_ = true;
    }
}

void DinoGame::SimulateDuck() {
    if (state_ == DinoState::Jumping) {
        dino_vy_ += 40.0f;
        state_ = DinoState::Ducking;
    } else if (state_ == DinoState::Running) {
        state_ = DinoState::Ducking;
        duck_timer_ = 0.35f;
    }
}

void DinoGame::Update(float dt) {
    if (is_game_over_ || should_exit_) return;

    // 限制单帧最大 dt 保证物理积分稳定
    dt = std::min(dt, 0.05f);

    // 1. 物理重力与垂直跳跃
    const float GRAVITY = 130.0f; // 重力加速度 px/s^2

    if (state_ == DinoState::Jumping || dino_y_ > 0.0f) {
        dino_vy_ += GRAVITY * dt;
        dino_y_ -= dino_vy_ * dt; // 向上为负 vy，因此减去

        if (dino_y_ <= 0.0f) {
            // 落地
            dino_y_ = 0.0f;
            dino_vy_ = 0.0f;
            state_ = (duck_timer_ > 0.0f) ? DinoState::Ducking : DinoState::Running;
            is_jumping_key_down_ = false;
        }
    }

    // 下蹲计时器
    if (duck_timer_ > 0.0f) {
        duck_timer_ -= dt;
        if (duck_timer_ <= 0.0f && state_ == DinoState::Ducking && dino_y_ <= 0.0f) {
            state_ = DinoState::Running;
        }
    }

    // 2. 动画步态更新
    leg_anim_timer_ += dt;
    if (leg_anim_timer_ >= 0.09f) {
        leg_anim_timer_ = 0.0f;
        leg_frame_ = (leg_frame_ + 1) % 2;
    }

    // 3. 计分系统与速度递增
    score_accumulator_ += dt * 10.0f;
    if (score_accumulator_ >= 1.0f) {
        int add = static_cast<int>(score_accumulator_);
        score_ += add;
        score_accumulator_ -= add;

        // 整百闪烁特效
        if (score_ % 100 == 0) {
            flash_score_timer_ = 1.0f;
        }

        // 昼夜模式切换 (每 500 分切换一次)
        is_night_mode_ = ((score_ / 500) % 2 == 1);
    }

    if (flash_score_timer_ > 0.0f) {
        flash_score_timer_ -= dt;
    }

    // 游戏速度随分数递增 (上限 95 px/s)
    current_speed_ = 42.0f + std::min(static_cast<float>(score_) * 0.035f, 53.0f);

    // 4. 云朵更新
    for (auto& cloud : clouds_) {
        cloud.x -= cloud.speed * dt;
        if (cloud.x < -20.0f) {
            cloud.x = static_cast<float>(canvas_w_) + 10.0f;
            std::uniform_real_distribution<float> y_dist(8.0f, ground_y_ - 26.0f);
            cloud.y = y_dist(rng_);
        }
    }

    // 5. 障碍物生成与移动
    spawn_cooldown_ -= dt;
    if (spawn_cooldown_ <= 0.0f) {
        SpawnObstacle();
    }

    for (size_t i = 0; i < obstacles_.size(); ) {
        obstacles_[i].x -= current_speed_ * dt;

        // 翼龙扇翅动画
        if (obstacles_[i].type == ObstacleType::BirdLow || obstacles_[i].type == ObstacleType::BirdHigh) {
            obstacles_[i].anim_timer += dt;
            if (obstacles_[i].anim_timer >= 0.15f) {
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

    // 6. 碰撞检测
    CheckCollisions();
}

void DinoGame::SpawnObstacle() {
    float min_distance = 45.0f + current_speed_ * 0.35f;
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

    if (score_ > 200 && roll > 75) {
        // 生成空中翼龙
        bool low = (roll > 88);
        obs.type = low ? ObstacleType::BirdLow : ObstacleType::BirdHigh;
        obs.width = 8.0f;
        obs.height = 5.0f;
        // Low: 离地 6 像素，刚好需要低头；High: 离地 14 像素，奔跑能安全跑过
        obs.y = low ? (ground_y_ - 8.0f) : (ground_y_ - 15.0f);
    } else if (roll > 50) {
        // 双连仙人掌
        obs.type = ObstacleType::CactusDouble;
        obs.width = 8.0f;
        obs.height = 8.0f;
        obs.y = ground_y_ - obs.height;
    } else if (roll > 25) {
        // 高个仙人掌
        obs.type = ObstacleType::CactusTall;
        obs.width = 5.0f;
        obs.height = 11.0f;
        obs.y = ground_y_ - obs.height;
    } else {
        // 单株仙人掌
        obs.type = ObstacleType::CactusSingle;
        obs.width = 4.0f;
        obs.height = 7.0f;
        obs.y = ground_y_ - obs.height;
    }

    obstacles_.push_back(obs);

    std::uniform_real_distribution<float> cd_dist(1.2f, 2.5f);
    spawn_cooldown_ = cd_dist(rng_);
}

void DinoGame::CheckCollisions() {
    // 计算恐龙 AABB 包围盒
    float dino_w = (state_ == DinoState::Ducking) ? 12.0f : 8.0f;
    float dino_h = (state_ == DinoState::Ducking) ? 5.0f : 10.0f;
    float dino_left = dino_x_ + 1.0f; // 边缘容错 1 像素
    float dino_right = dino_x_ + dino_w - 1.0f;
    float dino_top = ground_y_ - dino_y_ - dino_h + 1.0f;
    float dino_bottom = ground_y_ - dino_y_;

    for (const auto& obs : obstacles_) {
        float obs_left = obs.x + 1.0f;
        float obs_right = obs.x + obs.width - 1.0f;
        float obs_top = obs.y + 1.0f;
        float obs_bottom = obs.y + obs.height;

        // AABB 轴重叠判断
        bool overlap_x = (dino_left < obs_right) && (dino_right > obs_left);
        bool overlap_y = (dino_top < obs_bottom) && (dino_bottom > obs_top);

        if (overlap_x && overlap_y) {
            // 撞障死亡！
            is_game_over_ = true;
            state_ = DinoState::Dead;

            if (score_ > high_score_) {
                high_score_ = score_;
                is_new_record_ = true;
            }

            LocalDatabase::Instance().SaveScore("dino", score_, 0);
            break;
        }
    }
}

void DinoGame::Render(TerminalCanvas& canvas) {
    Pixel bg_color = is_night_mode_ ? Pixel{16, 20, 24} : colors::Black;
    canvas.Clear(bg_color);

    Pixel main_fg = is_night_mode_ ? colors::CyberCyan : colors::White;
    Pixel accent_color = is_night_mode_ ? colors::RetroGreen : colors::LightGray;
    Pixel dino_color = is_game_over_ ? colors::ClassicRed : main_fg;

    // 1. 绘制浮云
    DrawClouds(canvas, Pixel{60, 70, 80});

    // 2. 绘制地面
    DrawGround(canvas, accent_color);

    // 3. 绘制障碍物
    for (const auto& obs : obstacles_) {
        Pixel obs_col = (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh)
                        ? colors::AmberYellow
                        : colors::RetroGreen;
        DrawObstacle(canvas, obs, obs_col);
    }

    // 4. 绘制小恐龙
    int draw_dx = static_cast<int>(dino_x_);
    int draw_dy = static_cast<int>(ground_y_ - dino_y_ - ((state_ == DinoState::Ducking) ? 5 : 10));
    DrawDino(canvas, draw_dx, draw_dy, dino_color);

    // 5. 绘制 HUD
    DrawHUD(canvas);

    // 6. 游戏结束弹窗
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

void DinoGame::DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color) {
    if (state_ == DinoState::Ducking) {
        const char** sprite = (leg_frame_ == 0) ? DINO_SPRITE_DUCK1 : DINO_SPRITE_DUCK2;
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 12; ++col) {
                char c = sprite[row][col];
                if (c == '#') {
                    canvas.SetPixel(draw_x + col, draw_y + row, color);
                } else if (c == '.') {
                    // 空白不绘
                }
            }
        }
    } else {
        const char** sprite = (leg_frame_ == 0 || state_ == DinoState::Jumping) ? DINO_SPRITE_RUN1 : DINO_SPRITE_RUN2;
        for (int row = 0; row < 10; ++row) {
            for (int col = 0; col < 9; ++col) {
                char c = sprite[row][col];
                if (c == '#') {
                    canvas.SetPixel(draw_x + col, draw_y + row, color);
                } else if (c == 'o' || (row == 1 && col == 5 && state_ == DinoState::Dead)) {
                    // 眼部 (死亡时显示黑色或红白眼)
                    canvas.SetPixel(draw_x + col, draw_y + row, state_ == DinoState::Dead ? colors::White : colors::Black);
                }
            }
        }
    }
}

void DinoGame::DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color) {
    int ox = static_cast<int>(obs.x);
    int oy = static_cast<int>(obs.y);
    int ow = static_cast<int>(obs.width);
    int oh = static_cast<int>(obs.height);

    if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
        const char** bsprite = (obs.anim_frame == 0) ? BIRD_FRAME_UP : BIRD_FRAME_DOWN;
        for (int r = 0; r < 5; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (bsprite[r][c] == '#') {
                    canvas.SetPixel(ox + c, oy + r, color);
                }
            }
        }
        return;
    }

    if (obs.type == ObstacleType::CactusSingle) {
        // 单株仙人掌 (带主干与两侧小枝条)
        canvas.FillRect(ox + 1, oy, 2, oh, color);
        canvas.SetPixel(ox, oy + 2, color);
        canvas.SetPixel(ox, oy + 3, color);
        canvas.SetPixel(ox + 3, oy + 3, color);
        canvas.SetPixel(ox + 3, oy + 4, color);
    } else if (obs.type == ObstacleType::CactusDouble) {
        // 双连仙人掌
        canvas.FillRect(ox + 1, oy + 1, 2, oh - 1, color);
        canvas.SetPixel(ox, oy + 3, color);
        canvas.FillRect(ox + 5, oy, 2, oh, color);
        canvas.SetPixel(ox + 7, oy + 2, color);
    } else if (obs.type == ObstacleType::CactusTall) {
        // 高个仙人掌
        canvas.FillRect(ox + 1, oy, 3, oh, color);
        canvas.SetPixel(ox, oy + 3, color);
        canvas.SetPixel(ox, oy + 4, color);
        canvas.SetPixel(ox + 4, oy + 5, color);
        canvas.SetPixel(ox + 4, oy + 6, color);
    }
}

void DinoGame::DrawGround(TerminalCanvas& canvas, Pixel color) {
    int gy = static_cast<int>(ground_y_);
    // 主地面基准线
    canvas.DrawLine(0, gy, canvas_w_ - 1, gy, color);

    // 随机地表纹理碎石点
    int offset = static_cast<int>(score_ * 2) % 4;
    for (int x = 0; x < canvas_w_; x += 6) {
        int px = (x - offset + canvas_w_) % canvas_w_;
        if ((px / 6) % 3 == 0) {
            canvas.SetPixel(px, gy + 2, Pixel{70, 70, 80});
            canvas.SetPixel(px + 1, gy + 2, Pixel{70, 70, 80});
        } else if ((px / 6) % 5 == 0) {
            canvas.SetPixel(px, gy + 4, Pixel{50, 50, 60});
        }
    }
}

void DinoGame::DrawClouds(TerminalCanvas& canvas, Pixel color) {
    for (const auto& cloud : clouds_) {
        int cx = static_cast<int>(cloud.x);
        int cy = static_cast<int>(cloud.y);
        if (cx < -15 || cx >= canvas_w_) continue;

        // 简易复古云朵位图
        canvas.DrawLine(cx + 2, cy, cx + 8, cy, color);
        canvas.DrawLine(cx + 1, cy + 1, cx + 11, cy + 1, color);
        canvas.DrawLine(cx, cy + 2, cx + 12, cy + 2, color);
    }
}

void DinoGame::DrawHUD(TerminalCanvas& canvas) {
    // 顶部外框装饰
    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, colors::DarkGray);

    // 标题与操作指南 (超清晰原生矢量字体)
    canvas.DrawText(2, 2, "RETRO DINO // CHROME RUNNER", colors::CyberCyan);
    canvas.DrawText(2, 4, "SPACE: JUMP | S: DUCK | Q: EXIT", colors::LightGray);

    // 得分板 (右上角)
    std::string score_str = std::to_string(score_);
    while (score_str.length() < 5) score_str = "0" + score_str;

    std::string high_str = std::to_string(high_score_);
    while (high_str.length() < 5) high_str = "0" + high_str;

    Pixel score_color = (flash_score_timer_ > 0.0f && static_cast<int>(flash_score_timer_ * 8) % 2 == 0)
                        ? colors::CoinGold
                        : colors::White;

    std::string sc_text = "HI " + high_str + "  " + score_str;
    if (canvas_w_ >= 55) {
        canvas.DrawText(canvas_w_ - (int)sc_text.length() - 2, 2, sc_text, score_color);
        std::string spd = "SPD " + std::to_string((int)current_speed_);
        canvas.DrawText(canvas_w_ - (int)spd.length() - 2, 4, spd, colors::AmberYellow);
    }
}

GameReport DinoGame::GetReport() const {
    GameReport report;
    report.game_id = "dino";
    report.current_score = score_;
    report.high_score = high_score_;
    report.coins_earned = 0;
    report.is_new_record = is_new_record_;
    return report;
}

} // namespace retro
