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

// ============================================================================
// Chrome Dino 精致像素点阵与动力学参数 (按约 1/4 原版 600x150 比例标定)
// 符号说明:
//   恐龙: '#' 主体, 's' 腹部/后腿阴影, 'e' 眼睛, 'O' 死亡惊恐大眼, '.' 透明
//   仙人掌/翼龙: 'h' 迎光高光, '#' 主色, 'd' 背光阴影/棱纹, 'e' 眼睛, '.' 透明
// ============================================================================
constexpr int kDinoRunW = 13;
constexpr int kDinoRunH = 13;
constexpr int kDinoDuckW = 16;
constexpr int kDinoDuckH = 7;

constexpr int kCactusSingleW = 7;
constexpr int kCactusSingleH = 9;
constexpr int kCactusDoubleW = 12;
constexpr int kCactusDoubleH = 10;
constexpr int kCactusTallW = 8;
constexpr int kCactusTallH = 12;

constexpr int kBirdW = 12;
constexpr int kBirdH = 8;

// 重新标定的统一固定跳跃动力学（只保留跳跃与下蹲/急坠，取消长短跳）
// - 顶点高度: 158^2 / (2 * 560) = 22.29 px (1.71x 恐龙身高，越过 12px 最高仙人掌余量 > 10px)
// - 滞空时长: 2 * 158 / 560 = 0.564 s (贴合 chrome://dino/ 干脆节奏)
// - 最低初速 54 px/s 下，越过最宽 12px 双生仙人掌仍有 ~10 帧宽容窗口
constexpr float kDinoJumpVelocity = -158.0f;
constexpr float kDinoGravity = 560.0f;
constexpr float kDinoFastFallBoost = 160.0f;
constexpr float kDinoFastFallMinVy = 190.0f;
constexpr float kDinoBaseSpeed = 54.0f;
constexpr float kDinoMaxSpeedBonus = 52.0f; // 最高速 106 px/s

// 13x13 精致 T-Rex 奔跑位图 (Frame 1: 左腿着地, 右腿抬起)
const char* DINO_SPRITE_RUN1[kDinoRunH] = {
    ".......#####.",
    "......#e#####",
    "......#######",
    "......####...",
    "......#####..",
    "#....####....",
    "#...#######..",
    "##.######.#..",
    ".#######s....",
    "..######s....",
    "...##..s#....",
    "...##...s....",
    "...###......."
};

// 13x13 精致 T-Rex 奔跑位图 (Frame 2: 左腿抬起, 右腿着地)
const char* DINO_SPRITE_RUN2[kDinoRunH] = {
    ".......#####.",
    "......#e#####",
    "......#######",
    "......####...",
    "......#####..",
    "#....####....",
    "#...#######..",
    "##.######.#..",
    ".#######s....",
    "..######s....",
    "...s#..##....",
    "....s..##....",
    ".......###..."
};

// 13x13 精致 T-Rex 腾空跳跃位图 (双腿收齐平衡态)
const char* DINO_SPRITE_JUMP[kDinoRunH] = {
    ".......#####.",
    "......#e#####",
    "......#######",
    "......####...",
    "......#####..",
    "#....####....",
    "#...#######..",
    "##.######.#..",
    ".#######s....",
    "..######s....",
    "...##..##....",
    "...##..##....",
    "...###.###..."
};

// 13x13 精致 T-Rex 碰撞死亡位图 (惊恐大眼)
const char* DINO_SPRITE_DEAD[kDinoRunH] = {
    ".......#####.",
    "......#O#####",
    "......#######",
    "......####...",
    "......#####..",
    "#....####....",
    "#...#######..",
    "##.######.#..",
    ".#######s....",
    "..######s....",
    "...##..##....",
    "...##..##....",
    "...###.###..."
};

// 16x7 精致 T-Rex 俯冲下蹲位图 (Frame 1)
const char* DINO_SPRITE_DUCK1[kDinoDuckH] = {
    "..........#####.",
    "#........#e#####",
    "##..###########.",
    ".##########s.#..",
    "..########s.....",
    "....##...s#.....",
    "....###........."
};

// 16x7 精致 T-Rex 俯冲下蹲位图 (Frame 2)
const char* DINO_SPRITE_DUCK2[kDinoDuckH] = {
    "..........#####.",
    "#........#e#####",
    "##..###########.",
    ".##########s.#..",
    "..########s.....",
    "....s#..##......",
    "........###....."
};

// 单株沙漠巨柱仙人掌 (7 x 9: 圆润冠顶 + 错落双臂 + 立体光影棱纹)
const char* CACTUS_SINGLE[kCactusSingleH] = {
    "...#...",
    "..h#d..",
    "h.h#d..",
    "h.h#d.d",
    "h#h#d.d",
    ".hh#d#d",
    "..h#dd.",
    "..h#d..",
    "..h#d.."
};

// 双生错落仙人掌丛 (12 x 10: 高矮自然错落 + 清晰留白缝隙)
const char* CACTUS_DOUBLE[kCactusDoubleH] = {
    "..#.........",
    "..#d........",
    "h.#d....#...",
    "h.#d.d.h#d..",
    "h##d.d.h#d.d",
    ".h#d#d.h#d.d",
    "..#dd..h#d#d",
    "..#d...h#dd.",
    "..#d...h#d..",
    "..#d...h#d.."
};

// 高大巨柱仙人掌 (8 x 12: 粗壮主干 + 三分叉枝臂 + 立体棱纹)
const char* CACTUS_TALL[kCactusTallH] = {
    "...##...",
    "..h##d..",
    "h.h##d..",
    "h.h##d.d",
    "h.h##d.d",
    "h#h##d.d",
    ".hh##d#d",
    "..h##dd.",
    "h.h##d..",
    "h#h##d..",
    "..h##d..",
    "..h##d.."
};

// 12x8 翼龙双帧扇翅位图 (尖喙朝左 + 头冠 + 利落振翅)
const char* BIRD_FRAME_UP[kBirdH] = {
    ".....h#.....",
    "....h##d....",
    "..h.###d....",
    "hh#e#####d..",
    "...########d",
    ".....####d..",
    "............",
    "............"
};

const char* BIRD_FRAME_DOWN[kBirdH] = {
    "............",
    "............",
    "..h.........",
    "hh#e#####d..",
    "...########d",
    "....h###d...",
    ".....h##d...",
    "......#d...."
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
    ground_y_ = static_cast<float>(canvas_h_ - 12);

    high_score_ = LocalDatabase::Instance().GetHighScore("dino");

    Reset();
}

void DinoGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;
    ground_y_ = static_cast<float>(canvas_h_ - 12);
    dino_x_ = challenge_cfg_.IsDaily()
        ? 12.0f
        : std::clamp(static_cast<float>(canvas_w_) * 0.10f, 8.0f, 16.0f);
}

void DinoGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
}

void DinoGame::SetGhostReplay(const GhostReplay* ghost) {
    ghost_player_.Load(ghost);
}

bool DinoGame::ExportLastGhost(std::string& out_path) {
    if (!has_last_ghost_) {
        export_failed_ = true;
        return false;
    }
    bool ok = ExportGhostToDefaultDir(last_recorded_ghost_, out_path);
    export_failed_ = !ok;
    if (ok) {
        exported_ghost_path_ = out_path;
    }
    return ok;
}

void DinoGame::Reset() {
    ground_y_ = static_cast<float>(canvas_h_ - 12);
    dino_x_ = challenge_cfg_.IsDaily()
        ? 12.0f
        : std::clamp(static_cast<float>(canvas_w_) * 0.10f, 8.0f, 16.0f);
    dino_y_ = 0.0f;
    dino_vy_ = 0.0f;
    state_ = DinoState::Running;
    is_jumping_key_down_ = false;
    jump_hold_timer_ = 0.0f;
    duck_timer_ = 0.0f;
    current_speed_ = kDinoBaseSpeed;
    spawn_cooldown_ = 1.0f;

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
    run_elapsed_sec_ = 0.0f;
    run_elapsed_ms_ = 0;
    exported_ghost_path_.clear();
    export_failed_ = false;

    if (challenge_cfg_.IsDaily()) {
        uint32_t seed = challenge_cfg_.seed_value != 0
            ? challenge_cfg_.seed_value
            : DeriveChallengeSeed("dino", challenge_cfg_.seed_key);
        rng_.seed(seed);
    }

    obstacles_.clear();
    clouds_.clear();
    stars_.clear();
    particles_.clear();

    // 装饰云朵与星空使用独立随机源成员 bg_rng_，避免不同窗口尺寸消耗每日挑战障碍物 RNG
    bg_rng_.seed(challenge_cfg_.IsDaily() ? 0xD1A02026u : static_cast<uint32_t>(rng_()));
    std::uniform_real_distribution<float> cloud_x_dist(0.0f, static_cast<float>(canvas_w_));
    std::uniform_real_distribution<float> cloud_y_dist(8.0f, std::max(10.0f, ground_y_ - 26.0f));
    for (int i = 0; i < 5; ++i) {
        clouds_.push_back({cloud_x_dist(bg_rng_), cloud_y_dist(bg_rng_), 6.0f + (i % 3) * 2.5f});
    }

    std::uniform_int_distribution<int> star_x_dist(4, std::max(5, canvas_w_ - 4));
    std::uniform_int_distribution<int> star_y_dist(4, std::max(5, static_cast<int>(ground_y_ - 20)));
    std::uniform_int_distribution<int> star_p_dist(0, 3);
    for (int i = 0; i < 18; ++i) {
        stars_.push_back({star_x_dist(bg_rng_), star_y_dist(bg_rng_), star_p_dist(bg_rng_)});
    }

    std::string nick = LocalDatabase::Instance().IsOpen()
        ? LocalDatabase::Instance().GetNickname()
        : "RetroGeek";
    ghost_recorder_.Begin("dino",
                          challenge_cfg_.IsDaily() ? challenge_cfg_.seed_key : "free",
                          challenge_cfg_.seed_value,
                          nick);
    ghost_recorder_.RecordSample(0, dino_x_, dino_y_, 0, static_cast<uint8_t>(state_), 0, true);
}

void DinoGame::HandleInput(KeyCode key) {
    if (should_exit_) return;

    const KeyBindings& kb = KeyBindings::Instance();

    if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
        should_exit_ = true;
        return;
    }

    if (is_game_over_) {
        if (kb.Matches(key, ActionId::ExportGhost) && has_last_ghost_) {
            std::string path;
            if (ExportLastGhost(path)) {
                RetroAudio::Instance().Play(SfxId::MenuSelect);
            } else {
                RetroAudio::Instance().Play(SfxId::BrickBump);
            }
            return;
        }
        if (kb.Matches(key, ActionId::Restart) || kb.Matches(key, ActionId::ActionPrimary) || key == KeyCode::Enter) {
            Reset();
        }
        return;
    }

    if (kb.Matches(key, ActionId::ToggleGhost)) {
        ghost_visible_ = !ghost_visible_;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }

    // 游戏中按键处理（只保留干脆的单一跳跃 + 下蹲/空中急坠两个动作）
    if (kb.Matches(key, ActionId::ActionPrimary) || kb.Matches(key, ActionId::MoveUp)) {
        if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
            dino_vy_ = kDinoJumpVelocity;
            state_ = DinoState::Jumping;
            is_jumping_key_down_ = false;
            jump_hold_timer_ = 0.0f;
            duck_timer_ = 0.0f;
            RetroAudio::Instance().Play(SfxId::Jump);
        }
    } else if (kb.Matches(key, ActionId::MoveDown)) {
        if (state_ == DinoState::Jumping) {
            // 空中俯冲急坠冲量：瞬间向下加速落地
            dino_vy_ = std::max(dino_vy_ + kDinoFastFallBoost, kDinoFastFallMinVy);
            duck_timer_ = 0.18f;
        } else if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
            state_ = DinoState::Ducking;
            duck_timer_ = 0.35f;
        }
    }
}

void DinoGame::SimulateJump() {
    if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
        dino_vy_ = kDinoJumpVelocity;
        state_ = DinoState::Jumping;
        is_jumping_key_down_ = false;
        jump_hold_timer_ = 0.0f;
        duck_timer_ = 0.0f;
    }
}

void DinoGame::SimulateDuck() {
    if (state_ == DinoState::Jumping) {
        dino_vy_ = std::max(dino_vy_ + kDinoFastFallBoost, kDinoFastFallMinVy);
        duck_timer_ = 0.18f;
    } else if (state_ == DinoState::Running || state_ == DinoState::Ducking) {
        state_ = DinoState::Ducking;
        duck_timer_ = 0.35f;
    }
}

void DinoGame::ForceSpawnObstacle(ObstacleType type, float x) {
    Obstacle obs;
    obs.type = type;
    obs.x = x;
    switch (type) {
        case ObstacleType::CactusSingle:
            obs.width = static_cast<float>(kCactusSingleW);
            obs.height = static_cast<float>(kCactusSingleH);
            obs.y = ground_y_ - obs.height;
            break;
        case ObstacleType::CactusDouble:
            obs.width = static_cast<float>(kCactusDoubleW);
            obs.height = static_cast<float>(kCactusDoubleH);
            obs.y = ground_y_ - obs.height;
            break;
        case ObstacleType::CactusTall:
            obs.width = static_cast<float>(kCactusTallW);
            obs.height = static_cast<float>(kCactusTallH);
            obs.y = ground_y_ - obs.height;
            break;
        case ObstacleType::BirdLow:
            obs.width = static_cast<float>(kBirdW);
            obs.height = static_cast<float>(kBirdH);
            obs.y = ground_y_ - 15.0f;
            break;
        case ObstacleType::BirdHigh:
            obs.width = static_cast<float>(kBirdW);
            obs.height = static_cast<float>(kBirdH);
            obs.y = ground_y_ - 21.0f;
            break;
    }
    obstacles_.push_back(obs);
}

void DinoGame::Update(float dt) {
    if (is_game_over_ || should_exit_) return;

    dt = std::min(dt, 0.05f);
    run_elapsed_sec_ += dt;
    run_elapsed_ms_ = static_cast<uint32_t>(run_elapsed_sec_ * 1000.0f);

    // 1. 实时键态检测：仅检测持续下蹲/空中急坠（取消长短跳，保持固定干脆起跳曲线）
    TerminalDriver& driver = TerminalDriver::Instance();
    if (driver.HasRealTimeKeyState()) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool duck_held = kb.IsActionHeld(ActionId::MoveDown);
        if (duck_held && state_ != DinoState::Dead) {
            if (dino_y_ <= 0.0f) {
                state_ = DinoState::Ducking;
                duck_timer_ = std::max(duck_timer_, 0.08f);
            } else if (state_ == DinoState::Jumping) {
                dino_vy_ = std::max(dino_vy_, kDinoFastFallMinVy);
                duck_timer_ = std::max(duck_timer_, 0.08f);
            }
        }
    }

    if (state_ == DinoState::Jumping || dino_y_ > 0.0f) {
        dino_vy_ += kDinoGravity * dt;
        dino_y_ -= dino_vy_ * dt;

        if (dino_y_ <= 0.0f) {
            dino_y_ = 0.0f;
            dino_vy_ = 0.0f;
            state_ = (duck_timer_ > 0.0f) ? DinoState::Ducking : DinoState::Running;
            is_jumping_key_down_ = false;

            // 落地激起扬尘微粒
            for (int p = 0; p < 3; ++p) {
                particles_.push_back({
                    dino_x_ + 2.0f + p * 2.5f,
                    ground_y_ - 1.0f,
                    -15.0f - (p % 2) * 10.0f,
                    -10.0f - p * 5.0f,
                    0.22f,
                    0.22f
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

    // 速度平滑提升 (初始 54，最高 106，贴合 Chrome Dino 加速曲线)
    current_speed_ = kDinoBaseSpeed + std::min(static_cast<float>(score_) * 0.040f, kDinoMaxSpeedBonus);

    // 5. 云朵更新 (使用独立 bg_rng_，绝不污染每日模式障碍物 rng_)
    for (auto& cloud : clouds_) {
        cloud.x -= cloud.speed * dt;
        if (cloud.x < -20.0f) {
            cloud.x = static_cast<float>(canvas_w_) + 10.0f;
            std::uniform_real_distribution<float> y_dist(6.0f, std::max(10.0f, ground_y_ - 26.0f));
            cloud.y = y_dist(bg_rng_);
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

    // 8. 15Hz 轨迹采样录制
    if (!is_game_over_) {
        ghost_recorder_.RecordSample(run_elapsed_ms_,
                                     dino_x_,
                                     dino_y_,
                                     score_,
                                     static_cast<uint8_t>(state_),
                                     static_cast<uint8_t>(leg_frame_));
    }
}

void DinoGame::SpawnObstacle() {
    // 每日模式下锁定统一参考宽度 120px，确保不同尺寸终端的障碍物类型与节拍 100% 公平一致
    const float ref_w = challenge_cfg_.IsDaily() ? 120.0f : static_cast<float>(canvas_w_);
    float min_gap = std::max(50.0f, ref_w * 0.45f) + current_speed_ * 0.45f;
    if (!obstacles_.empty()) {
        const Obstacle& last = obstacles_.back();
        float trailing_edge = last.x + last.width;
        if (ref_w - trailing_edge < min_gap) {
            return;
        }
    }

    std::uniform_int_distribution<int> type_dist(0, 100);
    int roll = type_dist(rng_);

    Obstacle obs;
    obs.x = ref_w + 4.0f;

    if (score_ > 200 && roll > 72) {
        // 生成空中翼龙 (12 x 8)
        bool low = (roll > 86);
        obs.type = low ? ObstacleType::BirdLow : ObstacleType::BirdHigh;
        obs.width = static_cast<float>(kBirdW);
        obs.height = static_cast<float>(kBirdH);
        // BirdLow: 躯干碰撞盒位于 [ground_y - 13, ground_y - 9]（站立 12.5px 必撞，下蹲 6px 轻松滑过）
        // BirdHigh: 躯干碰撞盒位于 [ground_y - 19, ground_y - 15]（站立直过，起跳必撞）
        obs.y = low ? (ground_y_ - 15.0f) : (ground_y_ - 21.0f);
    } else if (roll > 48) {
        // 双生错落仙人掌 (12 x 10)
        obs.type = ObstacleType::CactusDouble;
        obs.width = static_cast<float>(kCactusDoubleW);
        obs.height = static_cast<float>(kCactusDoubleH);
        obs.y = ground_y_ - obs.height;
    } else if (roll > 24) {
        // 高大巨柱仙人掌 (8 x 12)
        obs.type = ObstacleType::CactusTall;
        obs.width = static_cast<float>(kCactusTallW);
        obs.height = static_cast<float>(kCactusTallH);
        obs.y = ground_y_ - obs.height;
    } else {
        // 单株沙漠仙人掌 (7 x 9)
        obs.type = ObstacleType::CactusSingle;
        obs.width = static_cast<float>(kCactusSingleW);
        obs.height = static_cast<float>(kCactusSingleH);
        obs.y = ground_y_ - obs.height;
    }

    obstacles_.push_back(obs);

    // 额外随机间隔，让节拍自然舒展
    std::uniform_real_distribution<float> cd_dist(0.45f, 1.35f);
    spawn_cooldown_ = cd_dist(rng_);
}

void DinoGame::CheckCollisions() {
    // 构造恐龙的高精度复合碰撞体 (Compound Multi-Box，严格匹配 13x13 站立与 16x7 下蹲精灵)
    std::vector<Box> dino_boxes;

    if (state_ == DinoState::Ducking) {
        // 下蹲态：扁平流线盒 (宽 12.5 x 高 5.5 像素，顶边位于 ground_y - 6.0)
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - static_cast<float>(kDinoDuckH);
        dino_boxes.push_back({dx + 2.0f, dy + 1.0f, dx + 14.5f, dy + 6.5f});
    } else {
        // 站立/跳跃态：头部盒 + 躯干核心盒 + 双腿盒 (三盒精确贴合，消除空角误判)
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - static_cast<float>(kDinoRunH);

        // 1. 头部盒 (cols 6..12, rows 0..4)
        dino_boxes.push_back({dx + 6.5f, dy + 0.5f, dx + 12.0f, dy + 4.5f});
        // 2. 躯干胸腹核心盒 (cols 2..9, rows 4..10)
        dino_boxes.push_back({dx + 2.5f, dy + 4.5f, dx + 9.5f, dy + 10.0f});
        // 3. 腿部盒 (cols 3.5..8.5, rows 10..12.5，内缩 0.5px 避免跳跃擦边误杀)
        dino_boxes.push_back({dx + 3.5f, dy + 10.0f, dx + 8.5f, dy + 12.5f});
    }

    for (const auto& obs : obstacles_) {
        // 障碍物采用带保护内缩 (Inset Padding) 的紧凑盒
        Box obs_box;
        if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
            // 翼龙仅取躯干核心 (高 4px)，避免扇翅边缘空气误碰
            obs_box = {obs.x + 1.5f, obs.y + 2.0f, obs.x + obs.width - 1.5f, obs.y + obs.height - 2.0f};
        } else if (obs.type == ObstacleType::CactusTall) {
            obs_box = {obs.x + 1.5f, obs.y + 1.0f, obs.x + obs.width - 1.5f, obs.y + obs.height};
        } else {
            obs_box = {obs.x + 1.0f, obs.y + 1.0f, obs.x + obs.width - 1.0f, obs.y + obs.height};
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

            if (score_ > high_score_) {
                high_score_ = score_;
                is_new_record_ = true;
            }

            LocalDatabase::Instance().SaveScore("dino", score_, coins_);

            last_recorded_ghost_ = ghost_recorder_.Finish(
                run_elapsed_ms_, dino_x_, dino_y_, score_,
                static_cast<uint8_t>(DinoState::Dead), 0, false);
            has_last_ghost_ = last_recorded_ghost_.IsValid();
            PersistCompletedGhostRun(challenge_cfg_, last_recorded_ghost_);
            if (!challenge_cfg_.is_external_ghost && has_last_ghost_) {
                if (!ghost_player_.HasReplay() ||
                    IsBetterGhostRun("dino",
                                     last_recorded_ghost_.final_score, last_recorded_ghost_.duration_ms, false,
                                     ghost_player_.GetReplay().final_score, ghost_player_.GetReplay().duration_ms, false)) {
                    ghost_player_.Load(&last_recorded_ghost_);
                }
            }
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

    // 5.5 绘制半透明幽灵恐龙残影（先画幽灵再画本体，不遮挡碰撞视线）
    if (ghost_visible_ && ghost_player_.HasReplay()) {
        DrawGhostDino(canvas);
    }

    // 6. 绘制小恐龙
    int draw_dx = static_cast<int>(dino_x_);
    int draw_dy = static_cast<int>(ground_y_ - dino_y_ - ((state_ == DinoState::Ducking) ? kDinoDuckH : kDinoRunH));
    DrawDino(canvas, draw_dx, draw_dy, dino_color);

    // 7. 绘制顶部 HUD 与超清文字
    DrawHUD(canvas);

    // 8. 游戏结束弹窗
    if (is_game_over_) {
        bool show_path = !exported_ghost_path_.empty() || export_failed_;
        int popup_w = std::min(show_path ? 70 : 52, canvas_w_ - 4);
        int popup_h = show_path ? 24 : 18;
        int popup_x = (canvas_w_ - popup_w) / 2;
        int popup_y = ((canvas_h_ - popup_h) / 2) & ~1;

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
                         " | [" + kb.GetKeyLabel(ActionId::ExportGhost) + "] " + TrPick("EXPORT .rghost", "导出幽灵") +
                         " | [Q] " + TrPick("QUIT", "退出");
        canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(t3)) / 2), (tr + 6) * 2,
                        TruncateUtf8Cols(t3, popup_w - 4), colors::AmberYellow);

        if (!exported_ghost_path_.empty()) {
            std::string saved_hdr = TrPick("SAVED! Locate file at:", "幽灵已导出！请在此路径查找:");
            canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(saved_hdr)) / 2), (tr + 8) * 2,
                            TruncateUtf8Cols(saved_hdr, popup_w - 4), colors::RetroGreen);
            auto path_lines = WrapUtf8ByCols(exported_ghost_path_, std::max(16, popup_w - 4), 2);
            for (size_t li = 0; li < path_lines.size(); ++li) {
                canvas.DrawText(popup_x + 2, (tr + 9 + static_cast<int>(li)) * 2, path_lines[li], colors::CyberCyan);
            }
        } else if (export_failed_) {
            std::string err_msg = Tr(TextId::GhostExportFailed);
            canvas.DrawText(popup_x + std::max(1, (popup_w - DisplayWidthUtf8(err_msg)) / 2), (tr + 8) * 2,
                            TruncateUtf8Cols(err_msg, popup_w - 4), colors::ClassicRed);
        }
    }
}

void DinoGame::DrawGhostDino(TerminalCanvas& canvas) {
    GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
    bool g_duck = (gs.state == static_cast<uint8_t>(DinoState::Ducking));
    int draw_x = static_cast<int>(dino_x_);
    int draw_y = static_cast<int>(ground_y_ - gs.y - (g_duck ? kDinoDuckH : kDinoRunH));
    Pixel tint = challenge_cfg_.is_external_ghost ? Pixel{80, 235, 255} : Pixel{255, 215, 95};

    if (g_duck) {
        const char** sprite = ((gs.flags % 2) == 0) ? DINO_SPRITE_DUCK1 : DINO_SPRITE_DUCK2;
        for (int r = 0; r < kDinoDuckH; ++r) {
            for (int c = 0; c < kDinoDuckW; ++c) {
                if (sprite[r][c] != '.') {
                    canvas.BlendPixel(draw_x + c, draw_y + r, tint, 46);
                }
            }
        }
    } else {
        const char** sprite = (gs.y > 0.5f)
            ? DINO_SPRITE_JUMP
            : (((gs.flags % 2) == 0) ? DINO_SPRITE_RUN1 : DINO_SPRITE_RUN2);
        for (int r = 0; r < kDinoRunH; ++r) {
            for (int c = 0; c < kDinoRunW; ++c) {
                if (sprite[r][c] != '.') {
                    canvas.BlendPixel(draw_x + c, draw_y + r, tint, 46);
                }
            }
        }
    }
}

void DinoGame::DrawDino(TerminalCanvas& canvas, int draw_x, int draw_y, Pixel color) {
    Pixel shade{
        static_cast<uint8_t>((static_cast<int>(color.r) * 68) / 100),
        static_cast<uint8_t>((static_cast<int>(color.g) * 68) / 100),
        static_cast<uint8_t>((static_cast<int>(color.b) * 68) / 100)
    };
    Pixel eye_col = is_night_mode_ ? Pixel{12, 16, 24} : colors::Black;
    Pixel dead_eye = colors::White;

    auto drawCell = [&](int px, int py, char c) {
        if (c == '#') {
            canvas.SetPixel(px, py, color);
        } else if (c == 's') {
            canvas.SetPixel(px, py, shade);
        } else if (c == 'e') {
            canvas.SetPixel(px, py, eye_col);
        } else if (c == 'O') {
            canvas.SetPixel(px, py, dead_eye);
        }
    };

    if (state_ == DinoState::Ducking) {
        const char** sprite = (leg_frame_ == 0) ? DINO_SPRITE_DUCK1 : DINO_SPRITE_DUCK2;
        for (int row = 0; row < kDinoDuckH; ++row) {
            for (int col = 0; col < kDinoDuckW; ++col) {
                drawCell(draw_x + col, draw_y + row, sprite[row][col]);
            }
        }
    } else {
        const char** sprite = nullptr;
        if (state_ == DinoState::Dead) {
            sprite = DINO_SPRITE_DEAD;
        } else if (state_ == DinoState::Jumping) {
            sprite = DINO_SPRITE_JUMP;
        } else {
            sprite = (leg_frame_ == 0) ? DINO_SPRITE_RUN1 : DINO_SPRITE_RUN2;
        }
        for (int row = 0; row < kDinoRunH; ++row) {
            for (int col = 0; col < kDinoRunW; ++col) {
                drawCell(draw_x + col, draw_y + row, sprite[row][col]);
            }
        }
    }
}

void DinoGame::DrawObstacle(TerminalCanvas& canvas, const Obstacle& obs, Pixel color) {
    int ox = static_cast<int>(obs.x);
    int oy = static_cast<int>(obs.y);

    Pixel hi{
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.r) + 55)),
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.g) + 55)),
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.b) + 45))
    };
    Pixel dark{
        static_cast<uint8_t>((static_cast<int>(color.r) * 58) / 100),
        static_cast<uint8_t>((static_cast<int>(color.g) * 58) / 100),
        static_cast<uint8_t>((static_cast<int>(color.b) * 58) / 100)
    };
    Pixel eye_col = is_night_mode_ ? Pixel{12, 16, 24} : colors::Black;

    auto drawSprite = [&](const char** spr, int rows, int cols) {
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                char ch = spr[r][c];
                if (ch == '#') canvas.SetPixel(ox + c, oy + r, color);
                else if (ch == 'h') canvas.SetPixel(ox + c, oy + r, hi);
                else if (ch == 'd') canvas.SetPixel(ox + c, oy + r, dark);
                else if (ch == 'e') canvas.SetPixel(ox + c, oy + r, eye_col);
            }
        }
    };

    if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
        const char** bsprite = (obs.anim_frame == 0) ? BIRD_FRAME_UP : BIRD_FRAME_DOWN;
        drawSprite(bsprite, kBirdH, kBirdW);
        return;
    }

    if (obs.type == ObstacleType::CactusSingle) {
        drawSprite(CACTUS_SINGLE, kCactusSingleH, kCactusSingleW);
    } else if (obs.type == ObstacleType::CactusDouble) {
        drawSprite(CACTUS_DOUBLE, kCactusDoubleH, kCactusDoubleW);
    } else if (obs.type == ObstacleType::CactusTall) {
        drawSprite(CACTUS_TALL, kCactusTallH, kCactusTallW);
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
    Pixel hi{
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.r) + 28)),
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.g) + 28)),
        static_cast<uint8_t>(std::min(255, static_cast<int>(color.b) + 28))
    };
    for (const auto& cloud : clouds_) {
        int cx = static_cast<int>(cloud.x);
        int cy = static_cast<int>(cloud.y);
        if (cx < -20 || cx >= canvas_w_) continue;

        // 蓬松多层复古云朵
        canvas.DrawLine(cx + 4, cy, cx + 8, cy, hi);
        canvas.DrawLine(cx + 2, cy + 1, cx + 11, cy + 1, hi);
        canvas.DrawLine(cx, cy + 2, cx + 13, cy + 2, color);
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
    std::string title = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("DAILY DINO // SEED ", "每日小恐龙 // 种子 ")) + challenge_cfg_.seed_key)
        : std::string(TrPick("RETRO DINO // CHROME RUNNER", "复古小恐龙 // 无尽沙漠跑酷"));
    canvas.DrawText(2, 2, TruncateUtf8Cols(title, std::max(20, canvas_w_ - 28)),
                    challenge_cfg_.IsDaily() ? colors::CoinGold : colors::CyberCyan);
    std::string ctrl = "[" + kb.GetKeyLabel(ActionId::ActionPrimary) + "] " + TrPick("JUMP", "跳跃") +
                       " | [" + kb.GetKeyLabel(ActionId::MoveDown) + "] " + TrPick("DUCK", "下蹲") +
                       " | [" + kb.GetKeyLabel(ActionId::ToggleGhost) + "] " + TrPick("GHOST", "幽灵") +
                       " | [" + kb.GetKeyLabel(ActionId::OpenManual) + "] " + TrPick("HELP", "说明书");
    canvas.DrawText(2, 4, TruncateUtf8Cols(ctrl, std::max(20, canvas_w_ - 28)), colors::LightGray);

    // 提速闪烁提示 或 实时幽灵配速条
    if (speed_up_popup_timer_ > 0.0f) {
        canvas.DrawText(2, 6, TrPick(">> SPEED BOOST! +1 COIN <<", ">> 速度提升！金币 +1 <<"), colors::CoinGold);
    } else if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        int diff = score_ - gs.score;
        std::string sign = (diff >= 0) ? "+" : "";
        std::string pace = "VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 12) + "]: " +
                           sign + std::to_string(diff);
        canvas.DrawText(2, 6, pace, diff >= 0 ? colors::RetroGreen : colors::AmberYellow);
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
