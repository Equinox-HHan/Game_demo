#include "games/snake/SnakeGame.h"
#include "db/LocalDatabase.h"
#include "engine/Color.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include "engine/ShopSystem.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace retro {

SnakeGame::SnakeGame()
    : rng_(static_cast<unsigned int>(std::chrono::system_clock::now().time_since_epoch().count())) {
}

void SnakeGame::ResolveEffectiveTuning() {
    if (challenge_cfg_.IsDaily()) {
        // 每日同种挑战锁定标准速度、增速系数与中地图 (36x18)，保证全球竞速公平一致
        active_speed_tier_ = SpeedTier::Medium;
        active_accel_alpha_ = 1.0f;
        active_map_size_ = SnakeMapSize::Medium;
    } else {
        const GameplayConfig& gc = GameplayConfig::Instance();
        GameSpeedConfig sc = gc.GetSpeedConfig("snake");
        active_speed_tier_ = gameplay_override_.has_speed_tier ? gameplay_override_.speed_tier : sc.tier;
        active_accel_alpha_ = GameplayConfig::ClampAccelAlpha(
            gameplay_override_.has_accel_alpha ? gameplay_override_.accel_alpha : sc.accel_alpha);
        active_map_size_ = gameplay_override_.has_snake_map_size ? gameplay_override_.snake_map_size : gc.GetSnakeMapSize();
    }
}

void SnakeGame::RecomputeStepInterval() {
    step_interval_ = GameplayConfig::ComputeSnakeStepInterval(
        active_speed_tier_, foods_eaten_count_, active_accel_alpha_);
}

void SnakeGame::SetGameplayOverride(const GameplayOverride& ov) {
    gameplay_override_ = ov;
    ResolveEffectiveTuning();
}

void SnakeGame::RefreshGameplayConfig() {
    if (challenge_cfg_.IsDaily()) {
        pending_config_refresh_ = false;
        ResolveEffectiveTuning();
        return;
    }
    const GameplayConfig& gc = GameplayConfig::Instance();
    const GameSpeedConfig sc = gc.GetSpeedConfig("snake");
    const SpeedTier next_tier = sc.tier;
    const float next_alpha = GameplayConfig::ClampAccelAlpha(sc.accel_alpha);
    const SnakeMapSize next_map = gc.GetSnakeMapSize();

    const bool changed = (next_tier != active_speed_tier_) ||
                         (std::abs(next_alpha - active_accel_alpha_) > 1e-4f) ||
                         (next_map != active_map_size_);
    if (!changed) {
        pending_config_refresh_ = false;
        return;
    }

    int old_grid_w = grid_w_;
    int old_grid_h = grid_h_;
    gameplay_override_ = GameplayOverride{};
    pending_config_refresh_ = false;
    ResolveEffectiveTuning();
    ComputeGridLayout();
    if (grid_w_ != old_grid_w || grid_h_ != old_grid_h) {
        ClampEntitiesToGrid();
    }
    RecomputeStepInterval();
    if (!is_game_over_) {
        tuning_mutated_in_run_ = true;
    }
}

void SnakeGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    ResolveEffectiveTuning();
}

float SnakeGame::ComputeSlowdownSpeedFactor(float progress) {
    float u = std::clamp(progress, 0.0f, 1.0f);
    float f = 1.0f;
    if (u > kSlowdownPlateauRatio) {
        constexpr float kPi = 3.14159265358979323846f;
        float phase = (u - kSlowdownPlateauRatio) / (1.0f - kSlowdownPlateauRatio);
        f = 0.5f * (1.0f + std::cos(kPi * phase));
    }
    return 1.0f - (1.0f - kSlowdownMinSpeedFactor) * f;
}

float SnakeGame::GetEffectiveStepInterval() const {
    if (!slowdown_active_) return step_interval_;
    float factor = ComputeSlowdownSpeedFactor(slowdown_elapsed_ / kSlowdownDuration);
    return step_interval_ / std::max(0.1f, factor);
}

void SnakeGame::SetItemModeEnabled(bool enabled) {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && enabled);
}

void SnakeGame::RefreshShopState() {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && ShopSystem::Instance().IsItemModeEnabled());
}

bool SnakeGame::TryUseItem() {
    if (!IsItemModeEnabled() || is_game_over_ || is_paused_) {
        return false;
    }
    if (slowdown_active_) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    if (!ShopSystem::Instance().ConsumeCharge(ShopItemId::SnakeSlowdown)) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    used_item_in_run_ = true;
    slowdown_active_ = true;
    slowdown_elapsed_ = 0.0f;
    RetroAudio::Instance().Play(SfxId::ItemSlowdown);
    return true;
}

bool SnakeGame::SimulateUseItem() {
    return TryUseItem();
}

void SnakeGame::SetGhostReplay(const GhostReplay* ghost) {
    ghost_player_.Load(ghost);
}

bool SnakeGame::ExportLastGhost(std::string& out_path) {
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

void SnakeGame::ComputeGridLayout() {
    cell_size_ = 2;
    SnakeMapDims dims = GameplayConfig::GetSnakeMapDims(active_map_size_);

    int max_avail_w = std::max(1, canvas_w_);
    int max_avail_h = std::max(2, canvas_h_ & ~1);
    arena_clamped_ = (canvas_w_ < dims.arena_w) || (canvas_h_ < dims.arena_h);

    // 终端尺寸 >= 所选地图尺寸时严格锁死逻辑画布并居中；终端过小时安全夹紧并提示
    arena_w_ = std::min(dims.arena_w, max_avail_w);
    arena_h_ = std::min(dims.arena_h, max_avail_h) & ~1;
    if (arena_h_ < 2) arena_h_ = max_avail_h;

    arena_ox_ = std::max(0, (canvas_w_ - arena_w_) / 2);
    arena_oy_ = std::max(0, ((canvas_h_ - arena_h_) / 2) & ~1);

    arena_top_pad_ = (arena_h_ >= 28) ? 10 : ((arena_h_ >= 22) ? 8 : 6);
    int bottom_pad = (arena_h_ >= 20) ? 4 : 2;

    int max_fit_w = std::max(1, (arena_w_ - 8) / cell_size_);
    int max_fit_h = std::max(1, (arena_h_ - arena_top_pad_ - bottom_pad) / cell_size_);

    grid_w_ = std::min(dims.grid_w, max_fit_w);
    grid_h_ = std::min(dims.grid_h, max_fit_h);

    board_ox_ = arena_ox_ + std::max(1, (arena_w_ - grid_w_ * cell_size_) / 2);
    board_oy_ = arena_oy_ + arena_top_pad_;
}

void SnakeGame::ClampEntitiesToGrid() {
    if (!snake_.empty()) {
        // 1. 先尝试整体刚体平移，保留完整蛇身拓扑与连贯性，避免直接逐段 clamp 造成堆叠自撞
        int min_x = snake_.front().x;
        int max_x = snake_.front().x;
        int min_y = snake_.front().y;
        int max_y = snake_.front().y;
        for (const auto& pt : snake_) {
            min_x = std::min(min_x, pt.x);
            max_x = std::max(max_x, pt.x);
            min_y = std::min(min_y, pt.y);
            max_y = std::max(max_y, pt.y);
        }

        int dx = 0;
        if (max_x >= grid_w_) dx = (grid_w_ - 1) - max_x;
        if (min_x + dx < 0) dx = -min_x;

        int dy = 0;
        if (max_y >= grid_h_) dy = (grid_h_ - 1) - max_y;
        if (min_y + dy < 0) dy = -min_y;

        // 若平移后蛇头恰好顶在当前前进方向边界且后方仍有富余，多内退 1 格给玩家留出转向反应窗口
        GridPoint shifted_head{snake_.front().x + dx, snake_.front().y + dy};
        if (current_dir_ == SnakeDir::Right && shifted_head.x >= grid_w_ - 1 && min_x + dx > 0) {
            dx -= 1;
        } else if (current_dir_ == SnakeDir::Left && shifted_head.x <= 0 && max_x + dx < grid_w_ - 1) {
            dx += 1;
        } else if (current_dir_ == SnakeDir::Down && shifted_head.y >= grid_h_ - 1 && min_y + dy > 0) {
            dy -= 1;
        } else if (current_dir_ == SnakeDir::Up && shifted_head.y <= 0 && max_y + dy < grid_h_ - 1) {
            dy += 1;
        }

        // 2. 应用平移与边界夹紧，并在极端超小视口下从蛇头起去重，确保任意两节绝不重叠导致冤死
        std::deque<GridPoint> compacted;
        for (const auto& pt : snake_) {
            GridPoint np{
                std::clamp(pt.x + dx, 0, grid_w_ - 1),
                std::clamp(pt.y + dy, 0, grid_h_ - 1)
            };
            bool dup = false;
            for (const auto& kept : compacted) {
                if (kept == np) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                compacted.push_back(np);
            }
        }
        if (!compacted.empty()) {
            snake_ = std::move(compacted);
        }
    }

    food_pos_.x = std::clamp(food_pos_.x, 0, grid_w_ - 1);
    food_pos_.y = std::clamp(food_pos_.y, 0, grid_h_ - 1);
    if (IsOccupiedBySnake(food_pos_)) {
        SpawnFood();
    }
    if (golden_apple_.active) {
        golden_apple_.pos.x = std::clamp(golden_apple_.pos.x, 0, grid_w_ - 1);
        golden_apple_.pos.y = std::clamp(golden_apple_.pos.y, 0, grid_h_ - 1);
        if (IsOccupiedBySnake(golden_apple_.pos) || golden_apple_.pos == food_pos_) {
            golden_apple_.active = false;
        }
    }
}

void SnakeGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;
    ResolveEffectiveTuning();
    ComputeGridLayout();

    high_score_ = LocalDatabase::Instance().GetHighScore("snake");

    Reset();
}

void SnakeGame::OnResize(int new_w, int new_h) {
    int old_grid_w = grid_w_;
    int old_grid_h = grid_h_;
    canvas_w_ = new_w;
    canvas_h_ = new_h;

    ComputeGridLayout();

    // 终端 >= 地图尺寸时网格锁定不变，仅重新居中；仅在夹紧导致网格尺寸变动时安全裁剪实体
    if (grid_w_ != old_grid_w || grid_h_ != old_grid_h) {
        ClampEntitiesToGrid();
    }
}

void SnakeGame::Reset() {
    if (pending_config_refresh_) {
        gameplay_override_ = GameplayOverride{};
        pending_config_refresh_ = false;
    }
    tuning_mutated_in_run_ = false;
    ResolveEffectiveTuning();
    ComputeGridLayout();
    snake_.clear();
    input_queue_.clear();

    if (challenge_cfg_.IsDaily()) {
        uint32_t seed = challenge_cfg_.seed_value != 0
            ? challenge_cfg_.seed_value
            : DeriveChallengeSeed("snake", challenge_cfg_.seed_key);
        rng_.seed(seed);
    }

    int start_x = std::clamp(grid_w_ / 3, std::min(3, grid_w_ - 1), grid_w_ - 1);
    int start_y = grid_h_ / 2;

    // 初始生成 4 格长的水平贪吃蛇 (朝右，极窄夹紧视口下保证不越界)
    int init_len = std::min(4, start_x + 1);
    for (int i = init_len - 1; i >= 0; --i) {
        snake_.push_front({start_x - i, start_y});
    }

    current_dir_ = SnakeDir::Right;

    score_ = 0;
    coins_ = 0;
    foods_eaten_count_ = 0;
    step_timer_ = 0.0f;
    RecomputeStepInterval();

    is_paused_ = false;
    is_game_over_ = false;
    should_exit_ = false;
    is_new_record_ = false;
    used_item_in_run_ = false;
    slowdown_active_ = false;
    slowdown_elapsed_ = 0.0f;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    pulse_timer_ = 0.0f;
    tongue_timer_ = 0.0f;
    run_elapsed_sec_ = 0.0f;
    run_elapsed_ms_ = 0;
    exported_ghost_path_.clear();
    export_failed_ = false;

    golden_apple_.active = false;
    golden_apple_.timer = 0.0f;

    SpawnFood();

    std::string nick = LocalDatabase::Instance().IsOpen()
        ? LocalDatabase::Instance().GetNickname()
        : "RetroGeek";
    ghost_recorder_.Begin("snake",
                          challenge_cfg_.IsDaily() ? challenge_cfg_.seed_key : "free",
                          challenge_cfg_.seed_value,
                          nick);
    GridPoint head = GetHeadPos();
    ghost_recorder_.RecordSample(0, static_cast<float>(head.x), static_cast<float>(head.y),
                                 0, static_cast<uint8_t>(snake_.size()), 0, true);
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

    if (kb.Matches(key, ActionId::Pause) || kb.Matches(key, ActionId::ActionPrimary)) {
        is_paused_ = !is_paused_;
        return;
    }

    if (kb.Matches(key, ActionId::Restart)) {
        Reset();
        return;
    }

    if (is_paused_) return;

    if (kb.Matches(key, ActionId::UseItem)) {
        TryUseItem();
        return;
    }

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

    // 顶部统一钳制 dt，防止切窗/卡顿导致金苹果倒计时瞬间归零或步进失真
    dt = std::clamp(dt, 0.0f, 0.05f);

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

    // 步进计时器（减速卡期间平滑推进倒计时并按实时曲线倍率延长步进间隔；暂停时已早退同步冻结）
    run_elapsed_sec_ += dt;
    run_elapsed_ms_ = static_cast<uint32_t>(run_elapsed_sec_ * 1000.0f);

    if (slowdown_active_) {
        slowdown_elapsed_ += dt;
        if (slowdown_elapsed_ >= kSlowdownDuration) {
            slowdown_active_ = false;
            slowdown_elapsed_ = 0.0f;
        }
    }

    step_timer_ += dt;
    constexpr int kMaxSnakeStepsPerFrame = 3;
    int steps = 0;
    while (!is_game_over_ && steps < kMaxSnakeStepsPerFrame) {
        float eff_interval = GetEffectiveStepInterval();
        if (step_timer_ < eff_interval) break;
        step_timer_ -= eff_interval;
        Step();
        ++steps;
    }
    if (!is_game_over_) {
        float eff_interval = GetEffectiveStepInterval();
        if (step_timer_ > eff_interval) {
            step_timer_ = eff_interval;
        }
    }

    if (!is_game_over_) {
        GridPoint head = GetHeadPos();
        ghost_recorder_.RecordSample(run_elapsed_ms_,
                                     static_cast<float>(head.x),
                                     static_cast<float>(head.y),
                                     score_,
                                     static_cast<uint8_t>(std::min<size_t>(snake_.size(), 255)),
                                     0);
    }
}

void SnakeGame::FinishRun() {
    if (is_game_over_) return;
    is_game_over_ = true;
    RetroAudio::Instance().Play(SfxId::GameOver);

    const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;
    if (unranked_run) {
        // 道具局或局中改参局严格隔离排位、最高分与 PB 幽灵；本局赚取金币照常计入商店钱包
        LocalDatabase::Instance().RecordAssistedRun("snake", coins_);
        has_last_ghost_ = false;
        return;
    }

    if (score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }
    RunParamKey run_key{
        GameplayConfig::SnakeMapSizeToString(active_map_size_),
        GameplayConfig::SpeedTierToString(active_speed_tier_),
        AccelAlphaToBps(active_accel_alpha_)
    };
    LocalDatabase::Instance().SaveRunRecord("snake", run_key, score_, coins_, false);

    GridPoint head = GetHeadPos();
    last_recorded_ghost_ = ghost_recorder_.Finish(
        run_elapsed_ms_,
        static_cast<float>(head.x), static_cast<float>(head.y),
        score_,
        static_cast<uint8_t>(std::min<size_t>(snake_.size(), 255)),
        0, false);
    has_last_ghost_ = last_recorded_ghost_.IsValid();
    PersistCompletedGhostRun(challenge_cfg_, last_recorded_ghost_);
    if (!challenge_cfg_.is_external_ghost && has_last_ghost_) {
        if (!ghost_player_.HasReplay() ||
            IsBetterGhostRun("snake",
                             last_recorded_ghost_.final_score, last_recorded_ghost_.duration_ms, false,
                             ghost_player_.GetReplay().final_score, ghost_player_.GetReplay().duration_ms, false)) {
            ghost_player_.Load(&last_recorded_ghost_);
        }
    }
}

void SnakeGame::Step() {
    if (is_game_over_) return;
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
        FinishRun();
        return;
    }

    // 2. 自身咬尾碰撞检测
    for (size_t i = 0; i < snake_.size() - 1; ++i) {
        if (next_head == snake_[i]) {
            FinishRun();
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

        // 步频等比平滑加速: dt = max(dt_min, dt_0 * 0.975^(n * alpha))
        RecomputeStepInterval();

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
        if (!IsOccupiedBySnake(pt) && !(golden_apple_.active && pt == golden_apple_.pos)) {
            food_pos_ = pt;
            return;
        }
    }
    // 高占有率兜底线性扫描，防止小地图长蛇时食物重叠在蛇身上
    for (int y = 0; y < grid_h_; ++y) {
        for (int x = 0; x < grid_w_; ++x) {
            GridPoint pt{x, y};
            if (!IsOccupiedBySnake(pt) && !(golden_apple_.active && pt == golden_apple_.pos)) {
                food_pos_ = pt;
                return;
            }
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
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    canvas.Clear(theme.bg_canvas);

    // 1. 居中锁定逻辑场地画框（外围留白与主题协调，与小恐龙 S/M/L 锁定视觉保持一致）
    canvas.FillRect(arena_ox_, arena_oy_, arena_w_, arena_h_, theme.bg_panel);
    if (arena_ox_ >= 1 && arena_oy_ >= 1 &&
        arena_ox_ + arena_w_ + 1 <= canvas_w_ && arena_oy_ + arena_h_ + 1 <= canvas_h_) {
        canvas.DrawRect(arena_ox_ - 1, arena_oy_ - 1, arena_w_ + 2, arena_h_ + 2, theme.border_subtle);
    }
    canvas.DrawRect(arena_ox_, arena_oy_, arena_w_, arena_h_, theme.border_panel);

    // 2. 绘制棋盘底色与边框（深色游乐盘确保宝石蛇身与金苹果在所有主题下鲜明易辨）
    int bx = board_ox_ - 1;
    int by = board_oy_ - 1;
    int bw = grid_w_ * cell_size_ + 2;
    int bh = grid_h_ * cell_size_ + 2;

    Pixel board_border = theme.border_focus;
    if (slowdown_active_) {
        bool pulse = (static_cast<int>(pulse_timer_ * 6.0f) % 2 == 0);
        board_border = pulse ? Pixel{90, 232, 255} : Pixel{52, 182, 235};
    }
    canvas.FillRect(board_ox_, board_oy_, grid_w_ * cell_size_, grid_h_ * cell_size_, Pixel{10, 14, 22});
    canvas.DrawRect(bx, by, bw, bh, board_border);
    if (bx - 1 > arena_ox_ && by - 1 > arena_oy_ &&
        bx + bw < arena_ox_ + arena_w_ - 1 && by + bh < arena_oy_ + arena_h_ - 1) {
        canvas.DrawRect(bx - 1, by - 1, bw + 2, bh + 2, theme.border_subtle);
    }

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
    if (len > 1) {
        for (size_t i = len - 1; i > 0; --i) {
            float ratio = static_cast<float>(i) / static_cast<float>(len);
            uint8_t r = static_cast<uint8_t>(10 + ratio * 20);
            uint8_t g = static_cast<uint8_t>(240 - ratio * 150);
            uint8_t b = static_cast<uint8_t>(140 + ratio * 100);

            Pixel body_col{r, g, b};
            if (slowdown_active_) {
                body_col.r = static_cast<uint8_t>(std::min(255, static_cast<int>(body_col.r) + 32));
                body_col.g = static_cast<uint8_t>(std::min(255, static_cast<int>(body_col.g) + 18));
                body_col.b = static_cast<uint8_t>(std::min(255, static_cast<int>(body_col.b) + 45));
            }
            if (i == len - 1) {
                DrawSnakeTail(canvas, snake_[i].x, snake_[i].y, current_dir_, body_col);
            } else {
                DrawCell(canvas, snake_[i].x, snake_[i].y, body_col, true);
            }
        }
    }

    // 6. 绘制蛇头 (带明眸眼睛与吐信动画)
    if (!snake_.empty()) {
        Pixel head_col = is_game_over_ ? colors::ClassicRed : colors::RetroGreen;
        DrawSnakeHead(canvas, snake_.front().x, snake_.front().y, current_dir_, head_col);
    }

    // 7. 绘制顶部 HUD 与超清文字
    DrawHUD(canvas);

    // 8. 暂停提示（UiKit 圆角模态框）
    if (is_paused_ && !is_game_over_) {
        const KeyBindings& kb = KeyBindings::Instance();
        int pw = std::min(36, canvas_w_ - 4);
        int ph_rows = 5;
        int px = std::max(1, (canvas_w_ - pw) / 2);
        int top_r = std::max(1, (canvas.GetTerminalRows() - ph_rows) / 2);
        ui::DrawModal(canvas, px, top_r, pw, ph_rows,
                      theme, theme.border_focus, Tr(TextId::Paused), theme.accent_gold, true);
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Pause), TrPick("RESUME", "继续")},
            {"Q", TrPick("QUIT", "退出")}
        };
        ui::DrawKeyHintBar(canvas, px + 2, top_r + 2, pw - 4, hints, theme, theme.bg_panel, true);
        return;
    }

    // 9. 游戏结束弹窗（UiKit 圆角模态框）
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
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const KeyBindings& kb = KeyBindings::Instance();
    const Pixel hud_bg = theme.bg_panel;
    const int top_row = arena_oy_ / 2;

    std::string mode_tag = challenge_cfg_.IsDaily()
        ? ""
        : (" [" + GameplayConfig::SpeedTierShortTag(active_speed_tier_) +
           " a" + GameplayConfig::FormatAccelAlpha(active_accel_alpha_) +
           " " + GameplayConfig::SnakeMapSizeShortTag(active_map_size_) + "]");
    std::string title = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("DAILY SNAKE // SEED ", "每日贪吃蛇 // 种子 ")) + challenge_cfg_.seed_key)
        : (std::string(TrPick("RETRO SNAKE", "经典贪吃蛇")) + mode_tag);

    // 右侧积分看板
    std::string score_str = std::to_string(score_);
    std::string high_str = std::to_string(high_score_);
    std::string coins_str = std::to_string(coins_);

    std::string sc = std::string(TrPick("SCORE ", "得分 ")) + score_str + TrPick("  HI ", "  最高 ") + high_str;
    std::string extra = std::string(TrPick("COINS ", "金币 ")) + coins_str + TrPick("  LEN ", "  长度 ") + std::to_string(snake_.size());
    int sc_w = DisplayWidthUtf8(sc);
    int extra_w = DisplayWidthUtf8(extra);

    // 第 1 行 HUD：标题 + 得分/最高（极矮视口仅 1 行 HUD 时追加 [!] 夹紧角标）
    std::string header_title = title;
    if (arena_top_pad_ < 8 && arena_clamped_) {
        header_title = "[!] " + header_title;
    }
    int max_title_w = std::max(8, arena_w_ - ((arena_w_ >= sc_w + 18) ? (sc_w + 6) : 4));
    canvas.DrawTextRow(arena_ox_ + 2, top_row + 1, TruncateUtf8Cols(header_title, max_title_w),
                       (arena_top_pad_ < 8 && arena_clamped_) ? theme.accent_warning
                       : (challenge_cfg_.IsDaily() ? theme.accent_gold : theme.game_snake),
                       hud_bg, false, StyleBold);
    if (arena_w_ >= sc_w + 18) {
        canvas.DrawTextRow(arena_ox_ + arena_w_ - sc_w - 2, top_row + 1, sc,
                           theme.text_primary, hud_bg, false, StyleBold);
    }

    auto drawClampWarning = [&](int row) {
        SnakeMapDims want = GameplayConfig::GetSnakeMapDims(active_map_size_);
        std::string warn = std::string(TrPick("[!] Terminal < map (", "[!] 终端小于所选地图 (")) +
                           std::to_string(want.arena_w) + "x" + std::to_string(want.arena_h) +
                           TrPick("), resize larger", ")，建议放大窗口");
        canvas.DrawTextRow(arena_ox_ + 2, row,
                           TruncateUtf8Cols(warn, std::max(8, arena_w_ - 4)),
                           theme.accent_warning, hud_bg, false, StyleBold);
    };

    // 第 2 行 HUD：操作指引 + 金币/长度（超矮夹紧视口下优先显示夹紧提示）
    if (arena_top_pad_ >= 8) {
        if (arena_top_pad_ < 10 && arena_clamped_) {
            drawClampWarning(top_row + 2);
        } else {
            ui::BoxGlyphs sg = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
            std::string sep = std::string(" ") + sg.dot + " ";
            std::string ctrl = "[" + kb.GetKeyLabel(ActionId::MoveUp) + kb.GetKeyLabel(ActionId::MoveLeft) +
                               kb.GetKeyLabel(ActionId::MoveDown) + kb.GetKeyLabel(ActionId::MoveRight) + "] " + TrPick("MOVE", "移动") +
                               sep + "[" + kb.GetKeyLabel(ActionId::ToggleGhost) + "] " + TrPick("GHOST", "幽灵") +
                               sep + "[" + kb.GetKeyLabel(ActionId::OpenSettings) + "] " + TrPick("SET", "设置");
            int max_ctrl_w = std::max(10, arena_w_ - ((arena_w_ >= extra_w + 18) ? (extra_w + 6) : 4));
            canvas.DrawTextRow(arena_ox_ + 2, top_row + 2, TruncateUtf8Cols(ctrl, max_ctrl_w),
                               theme.text_secondary, hud_bg, false, StyleDim);
            if (arena_w_ >= extra_w + 18) {
                canvas.DrawTextRow(arena_ox_ + arena_w_ - extra_w - 2, top_row + 2, extra,
                                   theme.accent_gold, hud_bg, false, StyleNone);
            }
        }
    }

    // 第 3 行 HUD：减速卡倒计时进度条 / 金苹果限时进度条 / 携物提示 / 实时幽灵配速条 / 窄终端夹紧提示
    if (arena_top_pad_ >= 10) {
        int status_row = top_row + 3;
        int max_status_w = std::max(8, arena_w_ - 4);
        if (slowdown_active_) {
            float remain = std::max(0.0f, kSlowdownDuration - slowdown_elapsed_);
            float ratio = std::clamp(remain / kSlowdownDuration, 0.0f, 1.0f);
            int pct = static_cast<int>(std::round(ComputeSlowdownSpeedFactor(slowdown_elapsed_ / kSlowdownDuration) * 100.0f));
            std::string s_lbl = std::string(TrPick("SLOW ", "减速 ")) + std::to_string(pct) + "% ";
            canvas.DrawTextRow(arena_ox_ + 2, status_row, TruncateUtf8Cols(s_lbl, max_status_w),
                               theme.accent_primary, hud_bg, false, StyleBold);
            int sx = arena_ox_ + 2 + DisplayWidthUtf8(s_lbl);
            int bar_w = std::min(12, std::max(0, arena_ox_ + arena_w_ - 7 - sx));
            if (bar_w >= 4) {
                ui::DrawProgressBar(canvas, sx, status_row, bar_w, ratio, theme.accent_primary, theme.border_subtle, hud_bg);
                std::string sec_s = " " + std::to_string(static_cast<int>(remain + 0.9f)) + "s";
                if (sx + bar_w + DisplayWidthUtf8(sec_s) <= arena_ox_ + arena_w_ - 2) {
                    canvas.DrawTextRow(sx + bar_w, status_row, sec_s, theme.accent_primary, hud_bg, false, StyleBold);
                }
            }
        } else if (golden_apple_.active) {
            float ratio = std::clamp(golden_apple_.timer / golden_apple_.max_timer, 0.0f, 1.0f);
            std::string g_lbl = TrPick("GOLD ", "金苹果 ");
            canvas.DrawTextRow(arena_ox_ + 2, status_row, TruncateUtf8Cols(g_lbl, max_status_w),
                               theme.accent_gold, hud_bg, false, StyleBold);
            int gx = arena_ox_ + 2 + DisplayWidthUtf8(g_lbl);
            int bar_w = std::min(10, std::max(0, arena_ox_ + arena_w_ - 6 - gx));
            if (bar_w >= 4) {
                ui::DrawProgressBar(canvas, gx, status_row, bar_w, ratio, theme.accent_gold, theme.border_subtle, hud_bg);
                std::string sec_s = " " + std::to_string(static_cast<int>(golden_apple_.timer + 0.9f)) + "s";
                if (gx + bar_w + DisplayWidthUtf8(sec_s) <= arena_ox_ + arena_w_ - 2) {
                    canvas.DrawTextRow(gx + bar_w, status_row, sec_s, theme.accent_gold, hud_bg, false, StyleBold);
                }
            }
        } else if (IsItemModeEnabled()) {
            int ch = ShopSystem::Instance().GetCharges(ShopItemId::SnakeSlowdown);
            const ShopItemDef& def = ShopSystem::GetItemDef(ShopItemId::SnakeSlowdown);
            bool zh = I18n::Instance().IsZh();
            std::string item_s = "[" + kb.GetKeyLabel(ActionId::UseItem) + "] " +
                                 (zh ? def.short_tag_zh : def.short_tag_en) +
                                 " x" + std::to_string(ch);
            if (used_item_in_run_) {
                item_s += std::string(" [") + Tr(TextId::AssistedRunBadge) + "]";
            }
            canvas.DrawTextRow(arena_ox_ + 2, status_row, TruncateUtf8Cols(item_s, max_status_w),
                               used_item_in_run_ ? theme.accent_warning : (ch > 0 ? theme.accent_success : theme.text_muted),
                               hud_bg, false, StyleBold);
        } else if (ghost_visible_ && ghost_player_.HasReplay()) {
            GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
            int diff = score_ - gs.score;
            std::string sign = (diff >= 0) ? "+" : "";
            std::string pace = "VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 12) + "]: " +
                               sign + std::to_string(diff);
            canvas.DrawTextRow(arena_ox_ + 2, status_row, TruncateUtf8Cols(pace, max_status_w),
                               diff >= 0 ? theme.accent_success : theme.accent_warning,
                               hud_bg, false, StyleBold);
        } else if (arena_clamped_) {
            drawClampWarning(status_row);
        }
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
