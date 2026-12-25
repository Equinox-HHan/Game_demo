#include "games/dino/DinoGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include "engine/ShopSystem.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"
#include <algorithm>
#include <array>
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
// - 速度挡位与增速曲线参数由 GameplayConfig 统一提供（默认 Medium: 54 -> 106 px/s, α=1.0x）
constexpr float kDinoJumpVelocity = -158.0f;
constexpr float kDinoGravity = 560.0f;
constexpr float kDinoFastFallBoost = 160.0f;
constexpr float kDinoFastFallMinVy = 190.0f;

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

void DinoGame::ResolveEffectiveTuning() {
    if (challenge_cfg_.IsDaily()) {
        // 每日同种挑战强制锁定标准公平参数，保证不同玩家与 .rghost 竞速基准 100% 一致
        active_speed_tier_ = SpeedTier::Medium;
        active_accel_alpha_ = 1.0f;
        active_map_size_ = DinoMapSize::Medium;
    } else {
        const GameplayConfig& gc = GameplayConfig::Instance();
        GameSpeedConfig sc = gc.GetSpeedConfig("dino");
        active_speed_tier_ = gameplay_override_.has_speed_tier ? gameplay_override_.speed_tier : sc.tier;
        active_accel_alpha_ = GameplayConfig::ClampAccelAlpha(
            gameplay_override_.has_accel_alpha ? gameplay_override_.accel_alpha : sc.accel_alpha);
        active_map_size_ = gameplay_override_.has_dino_map_size ? gameplay_override_.dino_map_size : gc.GetDinoMapSize();
    }
    speed_params_ = GameplayConfig::GetDinoSpeedParams(active_speed_tier_);
}

void DinoGame::ComputeArenaLayout(bool shift_existing_entities) {
    DinoMapDims dims = GameplayConfig::GetDinoMapDims(active_map_size_);
    float old_ground_y = ground_y_;

    arena_clamped_ = (canvas_w_ < dims.width) || (canvas_h_ < dims.height);
    int max_avail_w = std::max(1, canvas_w_);
    int max_avail_h = std::max(2, canvas_h_ & ~1);
    arena_w_ = std::min(dims.width, max_avail_w);
    arena_h_ = std::min(dims.height, max_avail_h) & ~1;
    if (arena_h_ < 2) arena_h_ = max_avail_h;

    arena_ox_ = std::max(0, (canvas_w_ - arena_w_) / 2);
    arena_oy_ = std::max(0, ((canvas_h_ - arena_h_) / 2) & ~1);

    int ground_margin = (arena_h_ <= 24) ? 2 : ((arena_h_ <= 46) ? 5 : 7);
    ground_y_ = static_cast<float>(arena_h_ - ground_margin);
    dino_x_ = challenge_cfg_.IsDaily() ? 12.0f : ((active_map_size_ == DinoMapSize::Small) ? 10.0f : 12.0f);

    if (shift_existing_entities && std::abs(ground_y_ - old_ground_y) > 0.01f) {
        float dy = ground_y_ - old_ground_y;
        for (auto& obs : obstacles_) {
            obs.y += dy;
        }
        for (auto& p : particles_) {
            p.y += dy;
        }
        float cloud_max_y = std::max(8.0f, ground_y_ - 22.0f);
        for (auto& c : clouds_) {
            c.y = std::clamp(c.y, 6.0f, cloud_max_y);
        }
    }
}

void DinoGame::RecomputeCurrentSpeed() {
    current_speed_ = GameplayConfig::ComputeDinoSpeed(
        active_speed_tier_, score_, active_accel_alpha_);
}

void DinoGame::SetArenaPixel(TerminalCanvas& canvas, int lx, int ly, Pixel color) const {
    if (lx < 1 || lx >= arena_w_ - 1 || ly < 1 || ly >= arena_h_ - 1) return;
    canvas.SetPixel(arena_ox_ + lx, arena_oy_ + ly, color);
}

void DinoGame::BlendArenaPixel(TerminalCanvas& canvas, int lx, int ly, Pixel color, uint8_t alpha_pct) const {
    if (lx < 1 || lx >= arena_w_ - 1 || ly < 1 || ly >= arena_h_ - 1) return;
    canvas.BlendPixel(arena_ox_ + lx, arena_oy_ + ly, color, alpha_pct);
}

void DinoGame::SetGameplayOverride(const GameplayOverride& ov) {
    gameplay_override_ = ov;
    ResolveEffectiveTuning();
}

void DinoGame::RefreshGameplayConfig() {
    if (challenge_cfg_.IsDaily()) {
        pending_config_refresh_ = false;
        ResolveEffectiveTuning();
        return;
    }
    const GameplayConfig& gc = GameplayConfig::Instance();
    const GameSpeedConfig sc = gc.GetSpeedConfig("dino");
    const SpeedTier next_tier = sc.tier;
    const float next_alpha = GameplayConfig::ClampAccelAlpha(sc.accel_alpha);
    const DinoMapSize next_map = gc.GetDinoMapSize();

    const bool changed = (next_tier != active_speed_tier_) ||
                         (std::abs(next_alpha - active_accel_alpha_) > 1e-4f) ||
                         (next_map != active_map_size_);
    if (!changed) {
        pending_config_refresh_ = false;
        return;
    }

    gameplay_override_ = GameplayOverride{};
    pending_config_refresh_ = false;
    ResolveEffectiveTuning();
    ComputeArenaLayout(true);
    RecomputeCurrentSpeed();
    if (!is_game_over_) {
        tuning_mutated_in_run_ = true;
    }
}

void DinoGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;
    ResolveEffectiveTuning();
    ComputeArenaLayout(false);

    high_score_ = LocalDatabase::Instance().GetHighScore("dino");

    Reset();
}

void DinoGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;
    // 放缩终端边框时仅重新居中固定逻辑画框（或终端过小时安全夹紧），不改变自由/每日逻辑跑道尺寸
    ComputeArenaLayout(true);
}

void DinoGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    ResolveEffectiveTuning();
}

void DinoGame::SetItemModeEnabled(bool enabled) {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && enabled);
}

void DinoGame::RefreshShopState() {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && ShopSystem::Instance().IsItemModeEnabled());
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
    if (pending_config_refresh_) {
        gameplay_override_ = GameplayOverride{};
        pending_config_refresh_ = false;
    }
    tuning_mutated_in_run_ = false;
    ResolveEffectiveTuning();
    ComputeArenaLayout(false);
    dino_y_ = 0.0f;
    dino_vy_ = 0.0f;
    state_ = DinoState::Running;
    is_jumping_key_down_ = false;
    jump_hold_timer_ = 0.0f;
    duck_timer_ = 0.0f;
    score_ = 0;
    RecomputeCurrentSpeed();
    spawn_cooldown_ = 1.0f;
    dist_since_last_spawn_ = 9999.0f;

    coins_ = 0;
    score_accumulator_ = 0.0f;
    is_night_mode_ = false;
    star_twinkle_timer_ = 0.0f;
    flash_score_timer_ = 0.0f;
    speed_up_popup_timer_ = 0.0f;
    popup_is_speed_boost_ = false;
    ground_scroll_px_ = 0.0f;

    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;
    used_item_in_run_ = false;
    flame_timer_ = 0.0f;
    flame_cooldown_ = 0.0f;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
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

    // 装饰云朵与星空使用独立随机源成员 bg_rng_，并严格落在当前固定逻辑场地内部
    bg_rng_.seed(challenge_cfg_.IsDaily() ? 0xD1A02026u : static_cast<uint32_t>(rng_()));
    float cloud_max_y = std::max(10.0f, ground_y_ - 22.0f);
    std::uniform_real_distribution<float> cloud_x_dist(0.0f, static_cast<float>(arena_w_));
    std::uniform_real_distribution<float> cloud_y_dist(7.0f, cloud_max_y);
    for (int i = 0; i < 5; ++i) {
        clouds_.push_back({cloud_x_dist(bg_rng_), cloud_y_dist(bg_rng_), 6.0f + (i % 3) * 2.5f});
    }

    std::uniform_int_distribution<int> star_x_dist(4, std::max(5, arena_w_ - 4));
    std::uniform_int_distribution<int> star_y_dist(5, std::max(6, static_cast<int>(ground_y_ - 16)));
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

    if (kb.Matches(key, ActionId::UseItem)) {
        TryUseItem();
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

bool DinoGame::TryUseItem() {
    if (!IsItemModeEnabled() || is_game_over_ || state_ == DinoState::Dead) {
        return false;
    }
    if (flame_cooldown_ > 0.0f) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    if (!ShopSystem::Instance().ConsumeCharge(ShopItemId::DinoFlamethrower)) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    used_item_in_run_ = true;
    flame_timer_ = kFlameDuration;
    flame_cooldown_ = kFlameCooldown;
    RetroAudio::Instance().Play(SfxId::ItemFlame);
    TerminalCanvas::RequestGlobalShake(1, 0.10f);
    return true;
}

bool DinoGame::SimulateUseItem() {
    return TryUseItem();
}

void DinoGame::ApplyFlameIncineration() {
    if (flame_timer_ <= 0.0f || obstacles_.empty()) return;

    const bool ducking = (state_ == DinoState::Ducking);
    const float origin_x = ducking ? (dino_x_ + 13.0f) : (dino_x_ + 11.0f);
    const float origin_y = ducking ? (ground_y_ - 4.0f) : (ground_y_ - dino_y_ - 9.0f);

    for (size_t i = 0; i < obstacles_.size(); ) {
        const Obstacle& obs = obstacles_[i];
        float d0 = std::max(0.0f, obs.x - origin_x);
        float d1 = std::min(kFlameRangePx, obs.x + obs.width - origin_x);
        bool hit = false;
        if (d1 > d0) {
            float half_h = kFlameHalfHStart + (kFlameHalfHEnd - kFlameHalfHStart) * (d1 / kFlameRangePx);
            float fy0 = origin_y - half_h;
            float fy1 = std::min(ground_y_, origin_y + half_h);
            if (fy0 < obs.y + obs.height && fy1 > obs.y) {
                hit = true;
            }
        }
        if (hit) {
            float cx = obs.x + obs.width * 0.5f;
            float cy = obs.y + obs.height * 0.5f;
            static const Pixel kEmberColors[4] = {
                Pixel{255, 240, 110},
                Pixel{255, 135, 35},
                Pixel{230, 55, 30},
                Pixel{115, 115, 125}
            };
            for (int p = 0; p < 10; ++p) {
                float angle_vx = -12.0f + static_cast<float>((p % 5) - 2) * 14.0f;
                float angle_vy = -26.0f + static_cast<float>(p % 4) * 10.0f;
                particles_.push_back(DustParticle{
                    cx + static_cast<float>((p % 3) - 1) * 1.5f,
                    cy + static_cast<float>((p % 4) - 2) * 1.2f,
                    angle_vx,
                    angle_vy,
                    0.28f + static_cast<float>(p % 3) * 0.06f,
                    0.40f,
                    true,
                    kEmberColors[p % 4]
                });
            }
            obstacles_.erase(obstacles_.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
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

    dt = std::clamp(dt, 0.0f, 0.05f);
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
        float prev_speed = current_speed_;
        score_ += add;
        score_accumulator_ -= add;
        // 速度平滑提升：v = min(v_max, v_0 + score * 0.040 * alpha)
        RecomputeCurrentSpeed();

        // 每整百奖励 1 枚金币与闪烁特效；仅在确实发生提速时提示“速度提升”，匀速/满速时提示“满百奖励”
        if ((score_ / 100) > (old_score / 100)) {
            flash_score_timer_ = 1.0f;
            speed_up_popup_timer_ = 1.2f;
            popup_is_speed_boost_ = (active_accel_alpha_ > 0.001f) &&
                                    (current_speed_ > prev_speed + 1e-5f);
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

    // 5. 云朵更新 (使用独立 bg_rng_，绝不污染每日模式障碍物 rng_)
    for (auto& cloud : clouds_) {
        cloud.x -= cloud.speed * dt;
        if (cloud.x < -20.0f) {
            cloud.x = static_cast<float>(arena_w_) + 6.0f;
            std::uniform_real_distribution<float> y_dist(7.0f, std::max(10.0f, ground_y_ - 22.0f));
            cloud.y = y_dist(bg_rng_);
        }
    }

    // 6. 地面沙砾、障碍物生成与移动（三者统一按 current_speed_ * dt 同步推进）
    ground_scroll_px_ = std::fmod(ground_scroll_px_ + current_speed_ * dt, 60.0f);
    dist_since_last_spawn_ += current_speed_ * dt;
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

    // 7. 喷火器先焚毁前方障碍再做碰撞检测，确保贴脸救命同帧生效
    if (flame_cooldown_ > 0.0f) {
        flame_cooldown_ = std::max(0.0f, flame_cooldown_ - dt);
    }
    if (flame_timer_ > 0.0f) {
        ApplyFlameIncineration();
        flame_timer_ = std::max(0.0f, flame_timer_ - dt);
    }

    // 8. 高精度多盒复合碰撞检测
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
    // 逻辑生成边界完全由选定的地图尺寸决定（每日模式固定 Medium=120px），缩放终端边框不影响障碍密度与节拍
    const DinoMapDims logic_dims = GameplayConfig::GetDinoMapDims(active_map_size_);
    const float ref_w = static_cast<float>(logic_dims.width);
    // 障碍安全间距基于物理跑速计算，并由 dist_since_last_spawn_ 持续追踪尾缘滚过距离，
    // 即使在小地图 (80px) 高速挡位下前一个障碍已滚出左边缘被回收，安全间距与随机节拍依然严格生效
    float min_gap = 54.0f + current_speed_ * 0.45f;
    if (dist_since_last_spawn_ < min_gap) {
        return;
    }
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
        // BirdLow: 躯干碰撞盒位于 [ground_y - 12.8, ground_y - 9.2]（站立 11.5px 必撞，下蹲 5.5px 轻松滑过）
        // BirdHigh: 躯干碰撞盒位于 [ground_y - 18.8, ground_y - 15.2]（站立直过，起跳必撞）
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
    // 尾缘位于 ref_w + 4 + obs.width，故重置为 -(obs.width + 4.0f) 与 ref_w - trailing_edge 严格等价
    dist_since_last_spawn_ = -(obs.width + 4.0f);

    // 额外随机间隔，让节拍自然舒展
    std::uniform_real_distribution<float> cd_dist(0.45f, 1.35f);
    spawn_cooldown_ = cd_dist(rng_);
}

void DinoGame::CheckCollisions() {
    // v1.2.0 玩家友好型核心复合碰撞体 (固定栈数组，60FPS 热路径零堆分配)
    // 适当内缩恐龙嘴尖、尾根、脚尖与仙人掌刺尖/翼龙翼缘，显著放宽起跳与落地容错窗口
    std::array<Box, 3> dino_boxes{};
    size_t dino_box_count = 0;

    if (state_ == DinoState::Ducking) {
        // 下蹲态：核心流线盒 (宽 9.5 x 高 4.5 像素，顶边位于 ground_y - 5.5，从容滑过低飞翼龙)
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - static_cast<float>(kDinoDuckH);
        dino_boxes[dino_box_count++] = {dx + 3.5f, dy + 1.5f, dx + 13.0f, dy + 6.0f};
    } else {
        // 站立/跳跃态：头部核心盒 + 躯干核心盒 + 腿部核心盒（脚底内缩 1.5px、前吻/尾根各内缩 1.5~2px）
        float dx = dino_x_;
        float dy = ground_y_ - dino_y_ - static_cast<float>(kDinoRunH);

        // 1. 头部核心盒 (cols 7.5..11.0, rows 1.5..4.5，顶边位于 ground_y - 11.5，遇低飞翼龙必撞、高飞翼龙直过)
        dino_boxes[dino_box_count++] = {dx + 7.5f, dy + 1.5f, dx + 11.0f, dy + 4.5f};
        // 2. 躯干核心盒 (cols 4.0..8.5, rows 4.5..9.5)
        dino_boxes[dino_box_count++] = {dx + 4.0f, dy + 4.5f, dx + 8.5f, dy + 9.5f};
        // 3. 腿部核心盒 (cols 4.5..8.0, rows 9.5..11.5，脚底留 1.5px 容错避免起跳/落地擦顶误杀)
        dino_boxes[dino_box_count++] = {dx + 4.5f, dy + 9.5f, dx + 8.0f, dy + 11.5f};
    }

    for (const auto& obs : obstacles_) {
        // 障碍物采用宽容内缩核心盒（擦到仙人掌外刺尖/翼龙翼尖不冤死）
        Box obs_box;
        if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
            // 翼龙仅取躯干核心 (高 3.6px)，避免扇翅边缘空气误碰
            obs_box = {obs.x + 2.5f, obs.y + 2.2f, obs.x + obs.width - 2.5f, obs.y + obs.height - 2.2f};
        } else if (obs.type == ObstacleType::CactusDouble) {
            obs_box = {obs.x + 2.2f, obs.y + 2.0f, obs.x + obs.width - 2.2f, obs.y + obs.height};
        } else {
            obs_box = {obs.x + 2.0f, obs.y + 2.0f, obs.x + obs.width - 2.0f, obs.y + obs.height};
        }

        // 精细多盒求交判定
        bool hit = false;
        for (size_t bi = 0; bi < dino_box_count; ++bi) {
            if (CheckOverlap(dino_boxes[bi], obs_box)) {
                hit = true;
                break;
            }
        }

        if (hit) {
            is_game_over_ = true;
            state_ = DinoState::Dead;
            RetroAudio::Instance().Play(SfxId::GameOver);

            const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;
            if (unranked_run) {
                // 道具局或局中改参局严格隔离排位、最高分与 PB 幽灵；本局赚取金币照常计入商店钱包
                LocalDatabase::Instance().RecordAssistedRun("dino", coins_);
                has_last_ghost_ = false;
            } else {
                if (score_ > high_score_) {
                    high_score_ = score_;
                    is_new_record_ = true;
                }

                RunParamKey run_key{
                    GameplayConfig::DinoMapSizeToString(active_map_size_),
                    GameplayConfig::SpeedTierToString(active_speed_tier_),
                    AccelAlphaToBps(active_accel_alpha_)
                };
                LocalDatabase::Instance().SaveRunRecord("dino", run_key, score_, coins_, false);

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
            }
            break;
        }
    }
}

void DinoGame::Render(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const bool paper_day = (!is_night_mode_ && canvas.GetPalette() == PaletteTheme::Paper);

    // 外围留白与主题协调，突出居中固定逻辑游戏画框
    canvas.Clear(theme.bg_canvas);

    Pixel bg_color = is_night_mode_
        ? Pixel{14, 18, 30}
        : (paper_day ? Pixel{238, 232, 218} : Pixel{10, 12, 18});
    canvas.FillRect(arena_ox_, arena_oy_, arena_w_, arena_h_, bg_color);

    Pixel main_fg = is_night_mode_
        ? colors::CyberCyan
        : (paper_day ? Pixel{42, 46, 54} : colors::White);
    Pixel accent_color = is_night_mode_
        ? Pixel{80, 110, 130}
        : (paper_day ? Pixel{128, 120, 106} : colors::LightGray);
    Pixel dino_color = is_game_over_
        ? (paper_day ? Pixel{186, 48, 56} : colors::ClassicRed)
        : main_fg;

    // 1. 黑夜模式渲染皎洁月亮与繁星
    if (is_night_mode_) {
        DrawStarsAndMoon(canvas);
    }

    // 2. 绘制浮云
    Pixel cloud_col = is_night_mode_
        ? Pixel{40, 50, 65}
        : (paper_day ? Pixel{188, 180, 164} : Pixel{70, 80, 95});
    DrawClouds(canvas, cloud_col);

    // 3. 绘制地面 (带分层砂砾质感)
    DrawGround(canvas, accent_color);

    // 4. 绘制奔跑与落地扬尘微粒
    DrawParticles(canvas);

    // 5. 绘制障碍物
    for (const auto& obs : obstacles_) {
        Pixel obs_col;
        if (obs.type == ObstacleType::BirdLow || obs.type == ObstacleType::BirdHigh) {
            obs_col = paper_day ? Pixel{184, 102, 18} : colors::AmberYellow;
        } else {
            obs_col = is_night_mode_
                ? colors::RetroGreen
                : (paper_day ? Pixel{36, 138, 72} : Pixel{60, 200, 90});
        }
        DrawObstacle(canvas, obs, obs_col);
    }

    // 5.5 绘制半透明幽灵恐龙残影（先画幽灵再画本体，不遮挡碰撞视线）
    if (ghost_visible_ && ghost_player_.HasReplay()) {
        DrawGhostDino(canvas);
    }

    // 6. 绘制小恐龙与喷火器扇形烈焰
    int draw_dx = static_cast<int>(dino_x_);
    int draw_dy = static_cast<int>(ground_y_ - dino_y_ - ((state_ == DinoState::Ducking) ? kDinoDuckH : kDinoRunH));
    DrawDino(canvas, draw_dx, draw_dy, dino_color);
    if (flame_timer_ > 0.0f) {
        DrawFlameCone(canvas);
    }

    // 7. 绘制场地边框、顶部 HUD 与外围状态栏
    DrawHUD(canvas);

    // 8. 游戏结束弹窗（统一 UiKit 圆角语义模态框）
    if (is_game_over_) {
        const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;
        bool show_path = !unranked_run && (!exported_ghost_path_.empty() || export_failed_);
        int popup_w = std::min((show_path || unranked_run) ? 70 : 58, canvas_w_ - 4);
        int popup_h_rows = show_path ? 11 : (unranked_run ? 8 : 7);
        int term_rows = canvas.GetTerminalRows();
        if (popup_h_rows > term_rows - 2) popup_h_rows = std::max(5, term_rows - 2);
        int popup_x = std::max(1, (canvas_w_ - popup_w) / 2);
        int top_r = std::max(1, (term_rows - popup_h_rows) / 2);

        std::string modal_title;
        if (used_item_in_run_) {
            modal_title = std::string(Tr(TextId::GameOver)) + " [" + Tr(TextId::AssistedRunBadge) + "]";
        } else if (tuning_mutated_in_run_) {
            modal_title = std::string(Tr(TextId::GameOver)) + " [" + TrPick("TUNING CHANGED", "改参未入榜") + "]";
        } else {
            modal_title = std::string(Tr(TextId::GameOver));
        }
        ui::DrawModal(canvas, popup_x, top_r, popup_w, popup_h_rows,
                      theme, unranked_run ? theme.accent_warning : theme.accent_danger,
                      modal_title, unranked_run ? theme.accent_warning : theme.accent_danger, true);

        std::string t2 = (!unranked_run && is_new_record_)
            ? std::string(Tr(TextId::NewRecord))
            : (std::string(TrPick("FINAL SCORE: ", "最终得分: ")) + std::to_string(score_) +
               TrPick("  COINS: ", "  金币: ") + std::to_string(coins_));
        Pixel c2 = (!unranked_run && is_new_record_) ? theme.accent_gold : theme.text_primary;
        std::string t2_trim = TruncateUtf8Cols(t2, popup_w - 4);
        canvas.DrawTextRow(popup_x + std::max(2, (popup_w - DisplayWidthUtf8(t2_trim)) / 2),
                           top_r + 2, t2_trim, c2, theme.bg_panel, false, StyleBold);

        int div_row = top_r + 3;
        if (unranked_run && popup_h_rows >= 8) {
            std::string raw_notice = used_item_in_run_
                ? std::string(Tr(TextId::AssistedRunNotice))
                : std::string(TrPick("Tuning changed mid-run: excluded from rankings & PB (coins kept)",
                                     "局中修改过调优参数，本局不计入排位与最高分（金币照发）"));
            std::string notice = TruncateUtf8Cols(raw_notice, popup_w - 4);
            canvas.DrawTextRow(popup_x + std::max(2, (popup_w - DisplayWidthUtf8(notice)) / 2),
                               top_r + 3, notice, theme.accent_warning, theme.bg_panel, false, StyleDim);
            div_row = top_r + 4;
        }

        if (div_row < top_r + popup_h_rows - 2) {
            ui::DrawDivider(canvas, popup_x, div_row, popup_w, theme.border_subtle, theme.bg_panel, true);
        }

        const KeyBindings& kb = KeyBindings::Instance();
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("RESTART", "重开")},
            {kb.GetKeyLabel(ActionId::OpenShop), TrPick("SHOP", "商店补货")}
        };
        if (!unranked_run && has_last_ghost_) {
            hints.push_back({kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT", "导出幽灵")});
        }
        hints.push_back({"Q", TrPick("QUIT", "退出")});
        int hint_row = std::min(div_row + 1, top_r + popup_h_rows - 2);
        ui::DrawKeyHintBar(canvas, popup_x + 2, hint_row, popup_w - 4, hints, theme, theme.bg_panel, true);

        if (show_path && popup_h_rows >= 9) {
            if (!exported_ghost_path_.empty()) {
                std::string saved_hdr = TrPick("SAVED! Locate file at:", "幽灵已导出！请在此路径查找:");
                std::string hdr_trim = TruncateUtf8Cols(saved_hdr, popup_w - 4);
                canvas.DrawTextRow(popup_x + std::max(2, (popup_w - DisplayWidthUtf8(hdr_trim)) / 2),
                                   top_r + 6, hdr_trim, theme.accent_success, theme.bg_panel, false, StyleBold);
                auto path_lines = WrapUtf8ByCols(exported_ghost_path_, std::max(16, popup_w - 4), 2);
                for (size_t li = 0; li < path_lines.size() && (top_r + 7 + static_cast<int>(li) < top_r + popup_h_rows - 1); ++li) {
                    canvas.DrawTextRow(popup_x + 2, top_r + 7 + static_cast<int>(li),
                                       path_lines[li], theme.accent_primary, theme.bg_panel, false);
                }
            } else if (export_failed_) {
                std::string err_msg = TruncateUtf8Cols(Tr(TextId::GhostExportFailed), popup_w - 4);
                canvas.DrawTextRow(popup_x + std::max(2, (popup_w - DisplayWidthUtf8(err_msg)) / 2),
                                   top_r + 6, err_msg, theme.accent_danger, theme.bg_panel, false, StyleBold);
            }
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
                    BlendArenaPixel(canvas, draw_x + c, draw_y + r, tint, 46);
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
                    BlendArenaPixel(canvas, draw_x + c, draw_y + r, tint, 46);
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
            SetArenaPixel(canvas, px, py, color);
        } else if (c == 's') {
            SetArenaPixel(canvas, px, py, shade);
        } else if (c == 'e') {
            SetArenaPixel(canvas, px, py, eye_col);
        } else if (c == 'O') {
            SetArenaPixel(canvas, px, py, dead_eye);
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
                if (ch == '#') SetArenaPixel(canvas, ox + c, oy + r, color);
                else if (ch == 'h') SetArenaPixel(canvas, ox + c, oy + r, hi);
                else if (ch == 'd') SetArenaPixel(canvas, ox + c, oy + r, dark);
                else if (ch == 'e') SetArenaPixel(canvas, ox + c, oy + r, eye_col);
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
    // 主地面地平线（严格裁切于固定场地内）
    for (int lx = 1; lx < arena_w_ - 1; ++lx) {
        SetArenaPixel(canvas, lx, gy, color);
    }

    // 次级砂砾细节层（按真实 current_speed_ * dt 积分的 60px 世界坐标无缝滚动，周期 = LCM(5, 12)）
    const int scroll_i = static_cast<int>(std::floor(ground_scroll_px_));
    for (int lx = 1; lx < arena_w_ - 1; ++lx) {
        int wx = scroll_i + lx;
        if (wx % 5 == 0) {
            int cell = (wx / 5) % 12;
            if (cell % 3 == 0) {
                SetArenaPixel(canvas, lx, gy + 2, Pixel{70, 75, 85});
                if (lx + 1 < arena_w_ - 1) {
                    SetArenaPixel(canvas, lx + 1, gy + 2, Pixel{70, 75, 85});
                }
            } else if (cell % 4 == 0) {
                int sub_y = (arena_h_ <= 46) ? (gy + 3) : (gy + 4);
                SetArenaPixel(canvas, lx, sub_y, Pixel{50, 55, 65});
            }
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
        if (cx < -20 || cx >= arena_w_) continue;

        for (int x = cx + 4; x <= cx + 8; ++x) SetArenaPixel(canvas, x, cy, hi);
        for (int x = cx + 2; x <= cx + 11; ++x) SetArenaPixel(canvas, x, cy + 1, hi);
        for (int x = cx; x <= cx + 13; ++x) SetArenaPixel(canvas, x, cy + 2, color);
    }
}

void DinoGame::DrawStarsAndMoon(TerminalCanvas& canvas) {
    int mx = arena_w_ - 22;
    int my = 7;
    if (mx > 32) {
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
                    SetArenaPixel(canvas, mx + c, my + r, colors::AmberYellow);
                }
            }
        }
    }

    for (const auto& star : stars_) {
        if (star.x > 1 && star.x < arena_w_ - 1 && star.y > 4 && star.y < static_cast<int>(ground_y_) - 4) {
            uint8_t brightness = static_cast<uint8_t>(140 + (star.twinkle_phase % 2) * 90);
            SetArenaPixel(canvas, star.x, star.y, Pixel{brightness, brightness, brightness});
        }
    }
}

void DinoGame::DrawFlameCone(TerminalCanvas& canvas) {
    const bool ducking = (state_ == DinoState::Ducking);
    const float origin_x = ducking ? (dino_x_ + 13.0f) : (dino_x_ + 11.0f);
    const float origin_y = ducking ? (ground_y_ - 4.0f) : (ground_y_ - dino_y_ - 9.0f);
    const float life_ratio = std::clamp(flame_timer_ / kFlameDuration, 0.0f, 1.0f);
    const int max_dx = std::max(4, static_cast<int>(kFlameRangePx * (0.65f + 0.35f * life_ratio)));

    const Pixel col_core{255, 240, 120};
    const Pixel col_mid{255, 130, 35};
    const Pixel col_outer{230, 50, 30};

    for (int dx = 0; dx <= max_dx; ++dx) {
        float t = static_cast<float>(dx) / kFlameRangePx;
        float half_h = kFlameHalfHStart + (kFlameHalfHEnd - kFlameHalfHStart) * t;
        // 末端轻微抖动收尖
        float wobble = std::sin(run_elapsed_sec_ * 48.0f + static_cast<float>(dx) * 0.55f) * (0.8f + t * 1.4f);
        float tip_taper = (dx > max_dx - 6) ? (static_cast<float>(max_dx - dx + 1) / 7.0f) : 1.0f;
        float eff_h = std::max(0.8f, half_h * tip_taper);

        int y_min = static_cast<int>(std::floor(origin_y + wobble - eff_h));
        int y_max = static_cast<int>(std::ceil(origin_y + wobble + eff_h));
        int ground_limit = static_cast<int>(ground_y_) - 1;
        if (y_max > ground_limit) y_max = ground_limit;

        for (int ly = y_min; ly <= y_max; ++ly) {
            float dist = std::abs(static_cast<float>(ly) - (origin_y + wobble)) / std::max(0.5f, eff_h);
            Pixel c = col_outer;
            if (dist < 0.38f && t < 0.72f) {
                c = col_core;
            } else if (dist < 0.72f) {
                c = col_mid;
            }
            SetArenaPixel(canvas, static_cast<int>(origin_x) + dx, ly, c);
        }
    }
}

void DinoGame::DrawParticles(TerminalCanvas& canvas) {
    for (const auto& p : particles_) {
        int px = static_cast<int>(p.x);
        int py = static_cast<int>(p.y);
        float ratio = std::clamp(p.life / std::max(0.01f, p.max_life), 0.0f, 1.0f);
        if (p.custom_color) {
            Pixel c{
                static_cast<uint8_t>(p.color.r * (0.35f + 0.65f * ratio)),
                static_cast<uint8_t>(p.color.g * (0.35f + 0.65f * ratio)),
                static_cast<uint8_t>(p.color.b * (0.35f + 0.65f * ratio))
            };
            SetArenaPixel(canvas, px, py, c);
        } else {
            uint8_t alpha = static_cast<uint8_t>(ratio * 200);
            SetArenaPixel(canvas, px, py, Pixel{alpha, alpha, alpha});
        }
    }
}

void DinoGame::DrawHUD(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const bool paper_day = (!is_night_mode_ && canvas.GetPalette() == PaletteTheme::Paper);
    const KeyBindings& kb = KeyBindings::Instance();
    Pixel border_col = is_night_mode_ ? theme.border_panel : theme.border_focus;
    if (arena_ox_ >= 1 && arena_oy_ >= 1 &&
        arena_ox_ + arena_w_ + 1 <= canvas_w_ && arena_oy_ + arena_h_ + 1 <= canvas_h_) {
        canvas.DrawRect(arena_ox_ - 1, arena_oy_ - 1, arena_w_ + 2, arena_h_ + 2, theme.border_subtle);
    }
    canvas.DrawRect(arena_ox_, arena_oy_, arena_w_, arena_h_, border_col);

    // 速度挡位 / 增速倍率 α / 地图尺寸状态标签
    std::string mode_tag;
    if (challenge_cfg_.IsDaily()) {
        mode_tag = "[DAILY STD]";
    } else {
        mode_tag = "[" + GameplayConfig::SpeedTierShortTag(active_speed_tier_) +
                   " a" + GameplayConfig::FormatAccelAlpha(active_accel_alpha_) +
                   " " + GameplayConfig::DinoMapSizeShortTag(active_map_size_) + "]";
    }

    // 标题与分数面板（确保在深色夜空与浅色 Paper 白昼下均有高对比度）
    std::string title = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("DAILY DINO // ", "每日小恐龙 // ")) + challenge_cfg_.seed_key)
        : (std::string(TrPick("RETRO DINO ", "复古小恐龙 ")) + mode_tag);

    std::string score_str = std::to_string(score_);
    while (score_str.length() < 5) score_str = "0" + score_str;
    std::string high_str = std::to_string(high_score_);
    while (high_str.length() < 5) high_str = "0" + high_str;
    bool flash_gold = (flash_score_timer_ > 0.0f && static_cast<int>(flash_score_timer_ * 8) % 2 == 0);
    Pixel arena_text_primary = is_night_mode_ ? Pixel{232, 240, 252}
                             : (paper_day ? theme.text_primary : Pixel{232, 238, 248});
    Pixel arena_text_sec = is_night_mode_ ? Pixel{158, 174, 200}
                         : (paper_day ? theme.text_secondary : Pixel{156, 168, 192});
    Pixel arena_gold = paper_day ? theme.accent_gold : Pixel{250, 214, 112};
    Pixel arena_accent = paper_day ? theme.accent_primary : Pixel{114, 198, 248};
    Pixel arena_success = paper_day ? theme.accent_success : Pixel{126, 224, 168};
    Pixel score_color = flash_gold ? arena_gold : arena_text_primary;
    std::string sc_text = "HI " + high_str + "  " + score_str;

    int sc_w = DisplayWidthUtf8(sc_text);
    int max_title_w = std::max(14, arena_w_ - sc_w - 6);
    canvas.DrawText(arena_ox_ + 2, arena_oy_ + 2, TruncateUtf8Cols(title, max_title_w),
                    challenge_cfg_.IsDaily() ? arena_gold : arena_accent, true, StyleBold);
    if (arena_w_ >= sc_w + 18) {
        canvas.DrawText(arena_ox_ + arena_w_ - sc_w - 2, arena_oy_ + 2, sc_text, score_color, true, StyleBold);
    }

    ui::BoxGlyphs dg = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    std::string sep = std::string(" ") + dg.dot + " ";
    std::string ctrl = "[" + kb.GetKeyLabel(ActionId::ActionPrimary) + "] " + TrPick("JUMP", "跳跃") +
                       sep + "[" + kb.GetKeyLabel(ActionId::MoveDown) + "] " + TrPick("DUCK", "下蹲") +
                       sep + "[" + kb.GetKeyLabel(ActionId::ToggleGhost) + "] " + TrPick("GHOST", "幽灵") +
                       sep + "[" + kb.GetKeyLabel(ActionId::OpenSettings) + "] " + TrPick("SET", "设置");
    std::string spd = std::string(TrPick("SPD ", "速度 ")) + std::to_string(static_cast<int>(current_speed_)) +
                      TrPick("  COINS ", "  金币 ") + std::to_string(coins_);

    // 高度充裕 (>=48px) 时在场地内绘制第 2 行控制与速度栏；紧凑小地图 (44px) 尽量放到画框下方外缘，避免跳跃最高点遮字
    bool room_below = (arena_oy_ + arena_h_ + 2 < canvas_h_);
    if (arena_h_ >= 48) {
        int spd_w = DisplayWidthUtf8(spd);
        canvas.DrawText(arena_ox_ + 2, arena_oy_ + 4,
                        TruncateUtf8Cols(ctrl, std::max(14, arena_w_ - spd_w - 6)),
                        arena_text_sec, true, StyleDim);
        if (arena_w_ >= spd_w + 18) {
            canvas.DrawText(arena_ox_ + arena_w_ - spd_w - 2, arena_oy_ + 4, spd, arena_gold, true, StyleNone);
        }
    } else if (room_below) {
        int footer_y = arena_oy_ + arena_h_ + 2;
        int spd_w = DisplayWidthUtf8(spd);
        canvas.DrawText(arena_ox_ + 1, footer_y,
                        TruncateUtf8Cols(ctrl, std::max(14, arena_w_ - spd_w - 4)),
                        theme.text_secondary, true, StyleDim);
        if (arena_w_ >= spd_w + 16) {
            canvas.DrawText(arena_ox_ + arena_w_ - spd_w - 1, footer_y, spd, theme.accent_gold, true, StyleBold);
        }
    }

    // 提速闪烁提示 / 喷火器状态 / 实时幽灵配速条 / 窄终端夹紧提示
    int status_y = (arena_h_ >= 48) ? (arena_oy_ + 6) : (arena_oy_ + 4);
    if (IsItemModeEnabled()) {
        int ch = ShopSystem::Instance().GetCharges(ShopItemId::DinoFlamethrower);
        const ShopItemDef& def = ShopSystem::GetItemDef(ShopItemId::DinoFlamethrower);
        bool zh = I18n::Instance().IsZh();
        std::string item_hud = "[" + kb.GetKeyLabel(ActionId::UseItem) + "] " +
                               (zh ? def.short_tag_zh : def.short_tag_en) +
                               " x" + std::to_string(ch);
        if (flame_timer_ > 0.0f) {
            item_hud += zh ? " [喷火中!]" : " [FIRING!]";
        } else if (used_item_in_run_) {
            item_hud += std::string(" [") + Tr(TextId::AssistedRunBadge) + "]";
        }
        Pixel item_col = (flame_timer_ > 0.0f) ? Pixel{255, 160, 50}
                       : (used_item_in_run_ ? arena_gold : (ch > 0 ? arena_success : arena_text_sec));
        canvas.DrawText(arena_ox_ + 2, status_y, TruncateUtf8Cols(item_hud, arena_w_ - 4),
                        item_col, true, StyleBold);
    } else if (speed_up_popup_timer_ > 0.0f) {
        const char* popup_text = popup_is_speed_boost_
            ? TrPick("SPEED BOOST! +1 COIN", "速度提升！金币 +1")
            : TrPick("100 PTS BONUS! +1 COIN", "满百奖励！金币 +1");
        canvas.DrawText(arena_ox_ + 2, status_y,
                        TruncateUtf8Cols(popup_text, arena_w_ - 4),
                        arena_gold, true, StyleBold);
    } else if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        int diff = score_ - gs.score;
        std::string sign = (diff >= 0) ? "+" : "";
        std::string pace = "VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 12) + "]: " +
                           sign + std::to_string(diff);
        canvas.DrawText(arena_ox_ + 2, status_y, TruncateUtf8Cols(pace, arena_w_ - 4),
                        diff >= 0 ? arena_success : arena_gold, true, StyleBold);
    } else if (arena_clamped_) {
        DinoMapDims want = GameplayConfig::GetDinoMapDims(active_map_size_);
        std::string warn = std::string(TrPick("[!] Terminal < map (", "[!] 终端小于所选地图 (")) +
                           std::to_string(want.width) + "x" + std::to_string(want.height) +
                           TrPick("), resize larger", ")，建议放大窗口");
        canvas.DrawText(arena_ox_ + 2, status_y, TruncateUtf8Cols(warn, arena_w_ - 4), arena_gold);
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
