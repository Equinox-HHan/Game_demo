#include "games/tetris/TetrisGame.h"
#include "db/LocalDatabase.h"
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

TetrisGame::TetrisGame() {
    auto seed = static_cast<unsigned int>(std::chrono::system_clock::now().time_since_epoch().count());
    rng_.seed(seed);
    grid_.assign(kBoardHeight, std::vector<TetrominoType>(kBoardWidth, TetrominoType::None));
}

void TetrisGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;

    CalculateLayout();

    LocalDatabase& db = LocalDatabase::Instance();
    high_score_ = db.GetHighScore("tetris");
    db_high_score_ = high_score_;

    Reset();
}

void TetrisGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;
    CalculateLayout();
}

void TetrisGame::CalculateLayout() {
    // 动态自适应：当高度充裕时使用 3x3 像素网格，紧凑窗口下使用 2x2 像素网格
    if (canvas_h_ >= 68 && canvas_w_ >= 90) {
        cell_size_ = 3;
    } else {
        cell_size_ = 2;
    }

    int board_pixel_w = kBoardWidth * cell_size_;
    int board_pixel_h = kBoardHeight * cell_size_;

    board_ox_ = (canvas_w_ - board_pixel_w) / 2;
    board_oy_ = (canvas_h_ - board_pixel_h) / 2;
    if (board_oy_ < 4) board_oy_ = 4;
}

void TetrisGame::ResolveEffectiveTuning() {
    if (challenge_cfg_.IsDaily()) {
        // 每日同种挑战锁定标准重力与增速系数，保证全球竞速公平一致
        active_speed_tier_ = SpeedTier::Medium;
        active_accel_alpha_ = 1.0f;
    } else {
        GameSpeedConfig sc = GameplayConfig::Instance().GetSpeedConfig("tetris");
        active_speed_tier_ = gameplay_override_.has_speed_tier ? gameplay_override_.speed_tier : sc.tier;
        active_accel_alpha_ = GameplayConfig::ClampAccelAlpha(
            gameplay_override_.has_accel_alpha ? gameplay_override_.accel_alpha : sc.accel_alpha);
    }
}

void TetrisGame::RecomputeGravityInterval() {
    gravity_interval_ = GameplayConfig::ComputeTetrisGravityInterval(
        active_speed_tier_, lines_cleared_, active_accel_alpha_);
    if (gravity_timer_ > gravity_interval_) {
        gravity_timer_ = gravity_interval_;
    }
}

void TetrisGame::SetGameplayOverride(const GameplayOverride& ov) {
    gameplay_override_ = ov;
    ResolveEffectiveTuning();
}

void TetrisGame::RefreshGameplayConfig() {
    if (challenge_cfg_.IsDaily()) {
        pending_config_refresh_ = false;
        ResolveEffectiveTuning();
        return;
    }
    const GameplayConfig& gc = GameplayConfig::Instance();
    const GameSpeedConfig sc = gc.GetSpeedConfig("tetris");
    const SpeedTier next_tier = sc.tier;
    const float next_alpha = GameplayConfig::ClampAccelAlpha(sc.accel_alpha);

    const bool changed = (next_tier != active_speed_tier_) ||
                         (std::abs(next_alpha - active_accel_alpha_) > 1e-4f);
    if (!changed) {
        pending_config_refresh_ = false;
        return;
    }

    gameplay_override_ = GameplayOverride{};
    pending_config_refresh_ = false;
    ResolveEffectiveTuning();
    RecomputeGravityInterval();
    if (!is_game_over_) {
        tuning_mutated_in_run_ = true;
        high_score_ = db_high_score_;
        is_new_record_ = false;
    }
}

void TetrisGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    ResolveEffectiveTuning();
}

void TetrisGame::SetItemModeEnabled(bool enabled) {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && enabled);
}

void TetrisGame::RefreshShopState() {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && ShopSystem::Instance().IsItemModeEnabled());
}

void TetrisGame::PushRewindSnapshot() {
    TetrisTurnSnapshot snap;
    snap.grid = grid_;
    snap.bag = bag_;
    snap.next_queue = next_queue_;
    snap.rng = rng_;
    snap.current_piece = current_piece_;
    snap.piece_x = piece_x_;
    snap.piece_y = piece_y_;
    snap.piece_rot = piece_rot_;
    snap.hold_piece = hold_piece_;
    snap.can_hold = can_hold_;
    snap.score = score_;
    snap.lines_cleared = lines_cleared_;
    snap.level = level_;
    snap.coins = coins_;
    rewind_history_.push_back(std::move(snap));
    while (rewind_history_.size() > kMaxRewindSnapshots) {
        rewind_history_.pop_front();
    }
}

bool TetrisGame::TryUseItem() {
    // 铁律：仅自由模式、存活、未暂停且至少已有 1 块落定时可发动（严禁 Game Over 复活，0 块落定不浪费次数）
    if (!IsItemModeEnabled() || is_game_over_ || is_paused_) {
        return false;
    }
    if (rewind_history_.empty() || (!is_clearing_ && rewind_history_.size() < 2)) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    if (!ShopSystem::Instance().ConsumeCharge(ShopItemId::TetrisRewind)) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }

    used_item_in_run_ = true;
    high_score_ = db_high_score_;
    is_new_record_ = false;

    TetrisTurnSnapshot target = rewind_history_.front();
    grid_ = target.grid;
    bag_ = target.bag;
    next_queue_ = target.next_queue;
    rng_ = target.rng;
    current_piece_ = target.current_piece;
    piece_x_ = target.piece_x;
    piece_y_ = target.piece_y;
    piece_rot_ = target.piece_rot;
    hold_piece_ = target.hold_piece;
    can_hold_ = target.can_hold;
    score_ = target.score;
    lines_cleared_ = target.lines_cleared;
    level_ = target.level;
    coins_ = target.coins;

    gravity_timer_ = 0.0f;
    lock_delay_timer_ = 0.0f;
    lock_resets_count_ = 0;
    is_on_ground_ = false;
    is_clearing_ = false;
    clear_anim_timer_ = 0.0f;
    cleared_rows_.clear();
    tetris_splash_timer_ = 0.0f;
    das_dir_ = 0;
    das_timer_ = 0.0f;
    arr_timer_ = 0.0f;
    RecomputeGravityInterval();

    // 防止连续空按在同一快照上重复浪费次数
    rewind_history_.clear();
    rewind_history_.push_back(std::move(target));

    rewind_fx_timer_ = 0.45f;
    RetroAudio::Instance().Play(SfxId::ItemRewind);
    TerminalCanvas::RequestGlobalShake(1, 0.10f);
    return true;
}

bool TetrisGame::SimulateUseItem() {
    return TryUseItem();
}

void TetrisGame::SetGhostReplay(const GhostReplay* ghost) {
    ghost_player_.Load(ghost);
}

bool TetrisGame::ExportLastGhost(std::string& out_path) {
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

void TetrisGame::Reset() {
    if (pending_config_refresh_) {
        gameplay_override_ = GameplayOverride{};
        pending_config_refresh_ = false;
    }
    tuning_mutated_in_run_ = false;
    ResolveEffectiveTuning();
    grid_.assign(kBoardHeight, std::vector<TetrominoType>(kBoardWidth, TetrominoType::None));
    bag_.clear();
    next_queue_.clear();

    if (challenge_cfg_.IsDaily()) {
        uint32_t seed = challenge_cfg_.seed_value != 0
            ? challenge_cfg_.seed_value
            : DeriveChallengeSeed("tetris", challenge_cfg_.seed_key);
        rng_.seed(seed);
    }

    InitBag();
    while (next_queue_.size() < 3) {
        next_queue_.push_back(NextFromBag());
    }

    hold_piece_ = TetrominoType::None;
    can_hold_ = true;

    score_ = 0;
    lines_cleared_ = 0;
    level_ = 1;
    coins_ = 0;
    RecomputeGravityInterval();
    gravity_timer_ = 0.0f;
    lock_delay_timer_ = 0.0f;
    lock_resets_count_ = 0;
    is_on_ground_ = false;

    is_clearing_ = false;
    clear_anim_timer_ = 0.0f;
    cleared_rows_.clear();
    tetris_splash_timer_ = 0.0f;
    last_tetris_points_ = 800;

    das_dir_ = 0;
    das_timer_ = 0.0f;
    arr_timer_ = 0.0f;

    is_game_over_ = false;
    is_paused_ = false;
    should_exit_ = false;
    is_new_record_ = false;
    used_item_in_run_ = false;
    rewind_history_.clear();
    rewind_fx_timer_ = 0.0f;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    if (LocalDatabase::Instance().IsOpen()) {
        db_high_score_ = LocalDatabase::Instance().GetHighScore("tetris");
        high_score_ = db_high_score_;
    }
    run_elapsed_sec_ = 0.0f;
    run_elapsed_ms_ = 0;
    exported_ghost_path_.clear();
    export_failed_ = false;

    std::string nick = LocalDatabase::Instance().IsOpen()
        ? LocalDatabase::Instance().GetNickname()
        : "RetroGeek";
    ghost_recorder_.Begin("tetris",
                          challenge_cfg_.IsDaily() ? challenge_cfg_.seed_key : "free",
                          challenge_cfg_.seed_value,
                          nick);
    ghost_recorder_.RecordSample(0, 0.0f, 0.0f, 0, 0, 1, true);

    SpawnPiece();
}

void TetrisGame::InitBag() {
    std::vector<TetrominoType> pieces = {
        TetrominoType::I, TetrominoType::J, TetrominoType::L,
        TetrominoType::O, TetrominoType::S, TetrominoType::T,
        TetrominoType::Z
    };
    std::shuffle(pieces.begin(), pieces.end(), rng_);
    bag_.insert(bag_.end(), pieces.begin(), pieces.end());
}

TetrominoType TetrisGame::NextFromBag() {
    if (bag_.empty()) {
        InitBag();
    }
    TetrominoType next = bag_.back();
    bag_.pop_back();
    return next;
}

void TetrisGame::SpawnPiece(TetrominoType type, bool reset_hold) {
    if (type == TetrominoType::None) {
        if (next_queue_.empty()) {
            next_queue_.push_back(NextFromBag());
        }
        current_piece_ = next_queue_.front();
        next_queue_.pop_front();
        while (next_queue_.size() < 3) {
            next_queue_.push_back(NextFromBag());
        }
    } else {
        current_piece_ = type;
    }

    piece_rot_ = 0;
    // 居中生成 (自适应 kBoardWidth)
    if (current_piece_ == TetrominoType::I) {
        piece_x_ = (kBoardWidth - 4) / 2;
        piece_y_ = -1; // I 的块在第 1 行，因此初始显现于 y = 0
    } else if (current_piece_ == TetrominoType::O) {
        piece_x_ = (kBoardWidth - 4) / 2; // O 块在 4x4 空间占 x=1,2，(W-4)/2 使其严格居中
        piece_y_ = 0;
    } else {
        piece_x_ = (kBoardWidth - 3) / 2; // 3x3 空间居中
        piece_y_ = 0;
    }

    if (reset_hold) {
        can_hold_ = true;
    }
    gravity_timer_ = 0.0f;
    lock_delay_timer_ = 0.0f;
    lock_resets_count_ = 0;
    is_on_ground_ = false;

    // 出生点碰撞检测 (Game Over 判定)
    if (!IsValidPosition(piece_x_, piece_y_, piece_rot_)) {
        if (is_game_over_) return;
        is_game_over_ = true;
        RetroAudio::Instance().Play(SfxId::GameOver);
        LocalDatabase& db = LocalDatabase::Instance();
        const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;
        if (unranked_run) {
            // 道具局或局中改参局严格隔离排位、最高分与 PB 幽灵；本局金币照常入钱包
            high_score_ = db_high_score_;
            is_new_record_ = false;
            db.RecordAssistedRun("tetris", coins_);
            has_last_ghost_ = false;
            return;
        }
        if (score_ > 0 && score_ > high_score_) {
            high_score_ = score_;
            db_high_score_ = high_score_;
            is_new_record_ = true;
        }
        RunParamKey run_key{
            "default",
            GameplayConfig::SpeedTierToString(active_speed_tier_),
            AccelAlphaToBps(active_accel_alpha_)
        };
        db.SaveRunRecord("tetris", run_key, score_, coins_, false);

        last_recorded_ghost_ = ghost_recorder_.Finish(
            run_elapsed_ms_,
            static_cast<float>(piece_x_), static_cast<float>(piece_y_),
            score_,
            static_cast<uint8_t>(std::min(lines_cleared_, 255)),
            static_cast<uint8_t>(std::min(level_, 255)),
            false);
        has_last_ghost_ = last_recorded_ghost_.IsValid();
        PersistCompletedGhostRun(challenge_cfg_, last_recorded_ghost_);
        if (!challenge_cfg_.is_external_ghost && has_last_ghost_) {
            if (!ghost_player_.HasReplay() ||
                IsBetterGhostRun("tetris",
                                 last_recorded_ghost_.final_score, last_recorded_ghost_.duration_ms, false,
                                 ghost_player_.GetReplay().final_score, ghost_player_.GetReplay().duration_ms, false)) {
                ghost_player_.Load(&last_recorded_ghost_);
            }
        }
        return;
    }

    // 仅在新方块回合起点（非 Hold 换块）抓拍确定性快照，维持最近 4 槽（撤回最近 3 块）
    if (reset_hold) {
        PushRewindSnapshot();
    }
}

bool TetrisGame::IsValidPosition(int px, int py, int rot, TetrominoType type) const {
    TetrominoType t = (type != TetrominoType::None) ? type : current_piece_;
    if (t == TetrominoType::None) return false;

    const auto& blocks = TetrominoData::GetBlocks(t, rot);
    for (const auto& b : blocks) {
        int gx = px + b.x;
        int gy = py + b.y;

        // X 轴越界检测
        if (gx < 0 || gx >= kBoardWidth) return false;
        // 触底越界检测
        if (gy >= kBoardHeight) return false;

        // 仅检测可见与合法行内的障碍方块
        if (gy >= 0) {
            if (grid_[gy][gx] != TetrominoType::None) {
                return false;
            }
        }
    }
    return true;
}

bool TetrisGame::TryMove(int dx, int dy) {
    if (is_game_over_ || is_paused_ || is_clearing_) return false;

    if (IsValidPosition(piece_x_ + dx, piece_y_ + dy, piece_rot_)) {
        piece_x_ += dx;
        piece_y_ += dy;

        // 若处于触底状态且进行有效水平位移，重置 lock delay 计时器 (最高容许 15 次调整)
        if (dx != 0 && is_on_ground_ && lock_resets_count_ < kMaxLockResets) {
            lock_delay_timer_ = 0.0f;
            lock_resets_count_++;
        }
        return true;
    }
    return false;
}

bool TetrisGame::TryRotate(bool clockwise) {
    if (is_game_over_ || is_paused_ || is_clearing_) return false;
    if (current_piece_ == TetrominoType::O) return true; // O 块不旋转

    int target_rot = (piece_rot_ + (clockwise ? 1 : 3)) % 4;
    const auto& kicks = TetrominoData::GetWallKicks(current_piece_, piece_rot_, target_rot);

    // 标准 SRS 踢墙判定
    for (const auto& kick : kicks) {
        int test_x = piece_x_ + kick.x;
        int test_y = piece_y_ + kick.y;

        if (IsValidPosition(test_x, test_y, target_rot)) {
            piece_x_ = test_x;
            piece_y_ = test_y;
            piece_rot_ = target_rot;

            if (is_on_ground_ && lock_resets_count_ < kMaxLockResets) {
                lock_delay_timer_ = 0.0f;
                lock_resets_count_++;
            }
            RetroAudio::Instance().Play(SfxId::Rotate);
            return true;
        }
    }
    return false;
}

int TetrisGame::GetGhostY() const {
    int gy = piece_y_;
    while (IsValidPosition(piece_x_, gy + 1, piece_rot_)) {
        gy++;
    }
    return gy;
}

void TetrisGame::HardDrop() {
    if (is_game_over_ || is_paused_ || is_clearing_) return;

    int gy = GetGhostY();
    int drop_dist = gy - piece_y_;
    piece_y_ = gy;
    score_ += drop_dist * 2; // 硬降额外加分
    RetroAudio::Instance().Play(SfxId::HardDrop);
    LockPiece();
}

void TetrisGame::SoftDrop() {
    if (is_game_over_ || is_paused_ || is_clearing_) return;

    if (TryMove(0, 1)) {
        score_ += 1;
        gravity_timer_ = 0.0f;
    }
}

void TetrisGame::HoldCurrentPiece() {
    if (is_game_over_ || is_paused_ || is_clearing_) return;
    if (!can_hold_) return;

    can_hold_ = false;
    TetrominoType current = current_piece_;

    if (hold_piece_ == TetrominoType::None) {
        hold_piece_ = current;
        SpawnPiece(TetrominoType::None, false);
    } else {
        TetrominoType temp = hold_piece_;
        hold_piece_ = current;
        SpawnPiece(temp, false);
    }
}

void TetrisGame::LockPiece() {
    const auto& blocks = TetrominoData::GetBlocks(current_piece_, piece_rot_);
    for (const auto& b : blocks) {
        int gx = piece_x_ + b.x;
        int gy = piece_y_ + b.y;
        if (gx >= 0 && gx < kBoardWidth && gy >= 0 && gy < kBoardHeight) {
            grid_[gy][gx] = current_piece_;
        }
    }

    CheckLineClears();
}

void TetrisGame::CheckLineClears() {
    cleared_rows_.clear();
    for (int y = 0; y < kBoardHeight; ++y) {
        bool full = true;
        for (int x = 0; x < kBoardWidth; ++x) {
            if (grid_[y][x] == TetrominoType::None) {
                full = false;
                break;
            }
        }
        if (full) {
            cleared_rows_.push_back(y);
        }
    }

    if (!cleared_rows_.empty()) {
        is_clearing_ = true;
        clear_anim_timer_ = 0.16f; // 约 10 帧纯白闪烁特效
    } else {
        SpawnPiece();
    }
}

void TetrisGame::CompleteLineClears() {
    int count = static_cast<int>(cleared_rows_.size());
    if (count <= 0) return;

    // 从网格中移除已满行并在顶层插入新空行
    for (int row : cleared_rows_) {
        for (int y = row; y > 0; --y) {
            grid_[y] = grid_[y - 1];
        }
        grid_[0] = std::vector<TetrominoType>(kBoardWidth, TetrominoType::None);
    }

    // 计分规则 (经典街机公式)
    int line_points = 0;
    switch (count) {
        case 1: line_points = 100 * level_; break;
        case 2: line_points = 300 * level_; break;
        case 3: line_points = 500 * level_; break;
        case 4:
            line_points = 800 * level_;
            last_tetris_points_ = line_points;
            tetris_splash_timer_ = 1.5f; // 触发 TETRIS 闪烁大字
            coins_ += 2; // Tetris 额外金币奖励
            break;
        default: break;
    }
    if (count >= 4) {
        RetroAudio::Instance().Play(SfxId::TetrisClear);
    } else {
        RetroAudio::Instance().Play(SfxId::LineClear);
    }
    score_ += line_points;
    coins_ += count;
    lines_cleared_ += count;

    // 升级与平滑等比提速: dt = max(dt_min, dt_0 * 0.85^((lines / 10.0) * alpha))
    level_ = 1 + (lines_cleared_ / 10);
    RecomputeGravityInterval();

    if (!used_item_in_run_ && !tuning_mutated_in_run_ && score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }

    cleared_rows_.clear();
    is_clearing_ = false;

    SpawnPiece();
}

void TetrisGame::HandleInput(KeyCode key) {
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
        if (kb.Matches(key, ActionId::Restart) || key == KeyCode::Enter) {
            Reset();
        }
        return;
    }

    if (kb.Matches(key, ActionId::ToggleGhost)) {
        ghost_visible_ = !ghost_visible_;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }

    if (kb.Matches(key, ActionId::Pause)) {
        is_paused_ = !is_paused_;
        das_dir_ = 0;
        das_timer_ = 0.0f;
        arr_timer_ = 0.0f;
        return;
    }

    if (is_paused_) return;

    if (kb.Matches(key, ActionId::UseItem)) {
        TryUseItem();
        return;
    }

    const bool has_rt_keys = TerminalDriver::Instance().HasRealTimeKeyState();

    if (kb.Matches(key, ActionId::MoveLeft)) {
        if (!has_rt_keys || das_dir_ != -1) {
            TryMove(-1, 0);
            das_dir_ = -1;
            das_timer_ = 0.0f;
            arr_timer_ = 0.0f;
        }
    } else if (kb.Matches(key, ActionId::MoveRight)) {
        if (!has_rt_keys || das_dir_ != 1) {
            TryMove(1, 0);
            das_dir_ = 1;
            das_timer_ = 0.0f;
            arr_timer_ = 0.0f;
        }
    } else if (kb.Matches(key, ActionId::MoveUp)) {
        TryRotate(true); // 顺时针旋转
    } else if (kb.Matches(key, ActionId::ActionSecondary)) {
        TryRotate(false); // 逆时针旋转
    } else if (kb.Matches(key, ActionId::MoveDown)) {
        SoftDrop();
    } else if (kb.Matches(key, ActionId::ActionPrimary)) {
        HardDrop();
    } else if (kb.Matches(key, ActionId::ActionHold)) {
        HoldCurrentPiece();
    } else if (kb.Matches(key, ActionId::Restart)) {
        Reset();
    }
}

void TetrisGame::Update(float dt) {
    if (is_game_over_ || is_paused_) return;

    dt = std::clamp(dt, 0.0f, 0.05f);
    run_elapsed_sec_ += dt;
    run_elapsed_ms_ = static_cast<uint32_t>(run_elapsed_sec_ * 1000.0f);
    ghost_recorder_.RecordSample(run_elapsed_ms_,
                                 static_cast<float>(piece_x_),
                                 static_cast<float>(piece_y_),
                                 score_,
                                 static_cast<uint8_t>(std::min(lines_cleared_, 255)),
                                 static_cast<uint8_t>(std::min(level_, 255)));

    if (tetris_splash_timer_ > 0.0f) {
        tetris_splash_timer_ -= dt;
    }
    if (rewind_fx_timer_ > 0.0f) {
        rewind_fx_timer_ = std::max(0.0f, rewind_fx_timer_ - dt);
    }

    // 消行闪烁动画状态
    if (is_clearing_) {
        clear_anim_timer_ -= dt;
        if (clear_anim_timer_ <= 0.0f) {
            CompleteLineClears();
        }
        return;
    }

    // 竞技手感 DAS / ARR 水平自动连移 (依赖实时键态采样，支持自定义改键)
    TerminalDriver& driver = TerminalDriver::Instance();
    if (driver.HasRealTimeKeyState()) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool left_down = kb.IsActionHeld(ActionId::MoveLeft);
        bool right_down = kb.IsActionHeld(ActionId::MoveRight);

        int held_dir = 0;
        if (left_down && !right_down) held_dir = -1;
        else if (right_down && !left_down) held_dir = 1;
        else if (left_down && right_down) held_dir = das_dir_; // 双键同按时保持后按方向

        if (held_dir == 0) {
            das_dir_ = 0;
            das_timer_ = 0.0f;
            arr_timer_ = 0.0f;
        } else if (held_dir != das_dir_) {
            das_dir_ = held_dir;
            das_timer_ = 0.0f;
            arr_timer_ = 0.0f;
            TryMove(das_dir_, 0);
        } else {
            das_timer_ += dt;
            if (das_timer_ >= kDasDelay) {
                arr_timer_ += dt;
                while (arr_timer_ >= kArrInterval) {
                    arr_timer_ -= kArrInterval;
                    if (!TryMove(das_dir_, 0)) {
                        arr_timer_ = 0.0f;
                        break;
                    }
                }
            }
        }
    }

    // 触底检测与 Lock Delay 判定
    bool can_fall = IsValidPosition(piece_x_, piece_y_ + 1, piece_rot_);
    if (!can_fall) {
        is_on_ground_ = true;
        lock_delay_timer_ += dt;
        if (lock_delay_timer_ >= kLockDelayThreshold) {
            LockPiece();
        }
    } else {
        is_on_ground_ = false;
        lock_delay_timer_ = 0.0f;

        gravity_timer_ += dt;
        constexpr int kMaxGravityStepsPerFrame = 4;
        int steps = 0;
        while (gravity_timer_ >= gravity_interval_ && steps < kMaxGravityStepsPerFrame) {
            gravity_timer_ -= gravity_interval_;
            if (!TryMove(0, 1)) {
                gravity_timer_ = 0.0f;
                is_on_ground_ = true;
                break;
            }
            ++steps;
        }
        if (gravity_timer_ > gravity_interval_) {
            gravity_timer_ = gravity_interval_;
        }
    }
}

void TetrisGame::DrawBlock(TerminalCanvas& canvas, int px, int py, Pixel base_color, bool ghost) {
    if (ghost) {
        // Ghost 投影方块：中空或微光轮廓
        Pixel ghost_edge{static_cast<uint8_t>(base_color.r / 3),
                         static_cast<uint8_t>(base_color.g / 3),
                         static_cast<uint8_t>(base_color.b / 3)};
        Pixel ghost_fill{18, 22, 28};

        if (cell_size_ == 2) {
            canvas.SetPixel(px, py, ghost_edge);
            canvas.SetPixel(px + 1, py, ghost_edge);
            canvas.SetPixel(px, py + 1, ghost_edge);
            canvas.SetPixel(px + 1, py + 1, ghost_fill);
        } else {
            canvas.DrawRect(px, py, 3, 3, ghost_edge);
            canvas.SetPixel(px + 1, py + 1, ghost_fill);
        }
        return;
    }

    // 实体方块：立体高光倒角
    uint8_t hr = std::min(255, base_color.r + 55);
    uint8_t hg = std::min(255, base_color.g + 55);
    uint8_t hb = std::min(255, base_color.b + 55);
    Pixel hi{hr, hg, hb};

    uint8_t sr = static_cast<uint8_t>(base_color.r * 0.55f);
    uint8_t sg = static_cast<uint8_t>(base_color.g * 0.55f);
    uint8_t sb = static_cast<uint8_t>(base_color.b * 0.55f);
    Pixel shadow{sr, sg, sb};

    if (cell_size_ == 2) {
        canvas.SetPixel(px, py, hi);
        canvas.SetPixel(px + 1, py, base_color);
        canvas.SetPixel(px, py + 1, base_color);
        canvas.SetPixel(px + 1, py + 1, shadow);
    } else {
        // 3x3 像素立体珠宝宝石质感
        canvas.SetPixel(px, py, hi);
        canvas.SetPixel(px + 1, py, hi);
        canvas.SetPixel(px + 2, py, base_color);

        canvas.SetPixel(px, py + 1, hi);
        canvas.SetPixel(px + 1, py + 1, base_color);
        canvas.SetPixel(px + 2, py + 1, shadow);

        canvas.SetPixel(px, py + 2, base_color);
        canvas.SetPixel(px + 1, py + 2, shadow);
        canvas.SetPixel(px + 2, py + 2, shadow);
    }
}

void TetrisGame::DrawMiniTetromino(TerminalCanvas& canvas, int box_x, int box_y, TetrominoType type) {
    if (type == TetrominoType::None) return;

    const auto& blocks = TetrominoData::GetBlocks(type, 0);
    Pixel color = TetrominoData::GetColor(type);

    int mini_cell = 2; // 小窗固定 2x2 像素
    // 居中偏移修正
    int min_bx = 99, max_bx = -99, min_by = 99, max_by = -99;
    for (const auto& b : blocks) {
        min_bx = std::min(min_bx, b.x);
        max_bx = std::max(max_bx, b.x);
        min_by = std::min(min_by, b.y);
        max_by = std::max(max_by, b.y);
    }
    int width_pixels = (max_bx - min_bx + 1) * mini_cell;
    int height_pixels = (max_by - min_by + 1) * mini_cell;

    int start_x = box_x + (12 - width_pixels) / 2 - min_bx * mini_cell;
    int start_y = box_y + (10 - height_pixels) / 2 - min_by * mini_cell;

    for (const auto& b : blocks) {
        int px = start_x + b.x * mini_cell;
        int py = start_y + b.y * mini_cell;
        canvas.FillRect(px, py, mini_cell, mini_cell, color);
    }
}

void TetrisGame::DrawHUD(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    int board_pixel_w = kBoardWidth * cell_size_;
    int board_pixel_h = kBoardHeight * cell_size_;

    // 1. 左侧 HOLD 视窗与高可读性双语控制指引（修复旧版 DarkGray 在深色底不可辨认问题）
    int left_x = std::max(2, board_ox_ - 18);
    int hold_box_y = board_oy_;
    const KeyBindings& kb = KeyBindings::Instance();

    canvas.DrawTextRow(left_x, hold_box_y / 2, TrPick("HOLD", "暂存 HOLD"),
                       theme.accent_primary, theme.bg_canvas, false, StyleBold);
    canvas.FillRect(left_x, hold_box_y + 4, 14, 12, Pixel{12, 16, 26});
    canvas.DrawRect(left_x, hold_box_y + 4, 14, 12, can_hold_ ? theme.border_focus : theme.border_subtle);

    if (hold_piece_ != TetrominoType::None) {
        DrawMiniTetromino(canvas, left_x + 1, hold_box_y + 5, hold_piece_);
    }

    int guide_y = hold_box_y + 20;
    if (guide_y + 30 <= canvas_h_) {
        auto drawCtrlLine = [&](int py, const std::string& key_s, const std::string& desc_s, Pixel kcol) {
            int tr = py / 2;
            canvas.DrawTextRow(left_x, tr, key_s, kcol, theme.bg_canvas, false, StyleBold);
            canvas.DrawTextRow(left_x + DisplayWidthUtf8(key_s), tr, desc_s,
                               theme.text_secondary, theme.bg_canvas, false, StyleNone);
        };
        canvas.DrawTextRow(left_x, guide_y / 2, TrPick("CONTROLS", "键位操作"),
                           theme.text_primary, theme.bg_canvas, false, StyleBold);
        drawCtrlLine(guide_y + 4,  kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight), TrPick(" Move", " 平移"), theme.accent_primary);
        drawCtrlLine(guide_y + 8,  kb.GetKeyLabel(ActionId::MoveUp) + "/" + kb.GetKeyLabel(ActionId::ActionSecondary), TrPick(" Turn", " 旋转"), theme.accent_primary);
        drawCtrlLine(guide_y + 12, kb.GetKeyLabel(ActionId::MoveDown), TrPick(" Soft", " 软降"), theme.accent_primary);
        drawCtrlLine(guide_y + 16, kb.GetKeyLabel(ActionId::ActionPrimary), TrPick(" Hard", " 硬降"), theme.accent_gold);
        drawCtrlLine(guide_y + 20, kb.GetKeyLabel(ActionId::ActionHold), TrPick(" Hold", " 暂存"), theme.accent_special);
        drawCtrlLine(guide_y + 24, kb.GetKeyLabel(ActionId::OpenManual), TrPick(" Help", " 说明书"), theme.accent_success);
        drawCtrlLine(guide_y + 28, "Q", TrPick("   Quit", "   退出"), theme.text_muted);
        if (IsItemModeEnabled() && guide_y + 34 <= canvas_h_) {
            int ch = ShopSystem::Instance().GetCharges(ShopItemId::TetrisRewind);
            const ShopItemDef& def = ShopSystem::GetItemDef(ShopItemId::TetrisRewind);
            bool zh = I18n::Instance().IsZh();
            std::string item_tag = " " + std::string(zh ? def.short_tag_zh : def.short_tag_en) +
                                   " x" + std::to_string(ch);
            drawCtrlLine(guide_y + 32, kb.GetKeyLabel(ActionId::UseItem), item_tag,
                         (rewind_fx_timer_ > 0.0f) ? theme.accent_special
                         : (ch > 0 ? theme.accent_success : theme.text_muted));
            if (used_item_in_run_ && guide_y + 38 <= canvas_h_) {
                canvas.DrawTextRow(left_x, (guide_y + 36) / 2,
                                   std::string("[") + Tr(TextId::AssistedRunBadge) + "]",
                                   theme.accent_warning, theme.bg_canvas, false, StyleBold);
            }
        }
    }

    // 2. 右侧 NEXT 预览视窗与语义层级战绩面板
    int right_x = board_ox_ + board_pixel_w + 5;
    int next_box_y = board_oy_;

    canvas.DrawTextRow(right_x, next_box_y / 2, TrPick("NEXT", "下一方块"),
                       theme.accent_special, theme.bg_canvas, false, StyleBold);
    canvas.FillRect(right_x, next_box_y + 4, 14, 12, Pixel{12, 16, 26});
    canvas.DrawRect(right_x, next_box_y + 4, 14, 12, theme.accent_special);

    if (!next_queue_.empty()) {
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 5, next_queue_[0]);
    }

    if (next_queue_.size() >= 3 && board_pixel_h >= 50) {
        canvas.FillRect(right_x, next_box_y + 18, 14, 10, Pixel{12, 16, 26});
        canvas.DrawRect(right_x, next_box_y + 18, 14, 10, theme.border_panel);
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 18, next_queue_[1]);

        canvas.FillRect(right_x, next_box_y + 30, 14, 10, Pixel{12, 16, 26});
        canvas.DrawRect(right_x, next_box_y + 30, 14, 10, theme.border_subtle);
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 30, next_queue_[2]);
    }

    int stats_y = next_box_y + (next_queue_.size() >= 3 && board_pixel_h >= 50 ? 43 : 20);
    if (stats_y + 24 <= canvas_h_) {
        canvas.DrawTextRow(right_x, stats_y / 2,       TrPick("SCORE", "当前得分"), theme.text_muted, theme.bg_canvas, false, StyleDim);
        canvas.DrawTextRow(right_x, (stats_y + 4) / 2, std::to_string(score_), theme.accent_success, theme.bg_canvas, false, StyleBold);

        canvas.DrawTextRow(right_x, (stats_y + 9) / 2,  TrPick("HIGH", "最高纪录"), theme.text_muted, theme.bg_canvas, false, StyleDim);
        canvas.DrawTextRow(right_x, (stats_y + 13) / 2, std::to_string(high_score_), theme.accent_gold, theme.bg_canvas, false, StyleBold);

        canvas.DrawTextRow(right_x, (stats_y + 18) / 2, std::string(TrPick("LEVEL ", "等级 ")) + std::to_string(level_), theme.accent_primary, theme.bg_canvas, false, StyleBold);
        canvas.DrawTextRow(right_x, (stats_y + 22) / 2, std::string(TrPick("LINES ", "消行 ")) + std::to_string(lines_cleared_), theme.text_primary, theme.bg_canvas, false, StyleNone);
        canvas.DrawTextRow(right_x, (stats_y + 26) / 2, std::string(TrPick("COINS ", "金币 ")) + std::to_string(coins_), theme.accent_gold, theme.bg_canvas, false, StyleNone);
    }

    // 3. 顶部标题与常驻幽灵配速条（保持 80x50 与 120x80 可见）
    std::string mode_tag = challenge_cfg_.IsDaily()
        ? ""
        : (" [" + GameplayConfig::SpeedTierShortTag(active_speed_tier_) +
           " a" + GameplayConfig::FormatAccelAlpha(active_accel_alpha_) + "]");
    std::string hdr = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("DAILY TETRIS // ", "每日方块 // ")) + challenge_cfg_.seed_key)
        : (std::string(TrPick("RETRO TETRIS", "俄罗斯方块")) + mode_tag);
    canvas.DrawTextRow(board_ox_ - 2, std::max(1, (board_oy_ - 3) / 2),
                       TruncateUtf8Cols(hdr, std::max(16, canvas_w_ - board_ox_)),
                       challenge_cfg_.IsDaily() ? theme.accent_gold : theme.game_tetris,
                       theme.bg_canvas, false, StyleBold);

    if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        int diff = score_ - gs.score;
        std::string sign = (diff >= 0) ? "+" : "";
        std::string pace = "VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 10) + "]: " +
                           sign + std::to_string(diff);
        int pace_x = std::max(2, canvas_w_ - DisplayWidthUtf8(pace) - 2);
        canvas.DrawTextRow(pace_x, 1, TruncateUtf8Cols(pace, std::max(12, canvas_w_ - pace_x - 1)),
                           diff >= 0 ? theme.accent_success : theme.accent_warning,
                           theme.bg_canvas, false, StyleBold);
    }

    // 4. TETRIS 4-Line Clear 爆裂特效（UiKit 圆角卡片）
    if (tetris_splash_timer_ > 0.0f) {
        std::string splash_msg = "TETRIS! +" + std::to_string(last_tetris_points_);
        int splash_w = std::clamp(DisplayWidthUtf8(splash_msg) + 8, 26, canvas_w_ - 4);
        int splash_x = std::max(1, board_ox_ + (board_pixel_w - splash_w) / 2);
        int splash_r = std::max(1, (board_oy_ + board_pixel_h / 2) / 2 - 1);
        ui::DrawCard(canvas, splash_x, splash_r, splash_w, 3,
                     theme.bg_panel, theme.accent_special);
        canvas.DrawTextRow(splash_x + std::max(2, (splash_w - DisplayWidthUtf8(splash_msg)) / 2),
                           splash_r + 1, splash_msg, theme.accent_gold, theme.bg_panel, false, StyleBold);
    }

    // 5. 暂停弹窗（UiKit 圆角模态框）
    if (is_paused_) {
        int pw = std::min(34, canvas_w_ - 4);
        int ph_rows = 5;
        int px = std::max(1, board_ox_ + (board_pixel_w - pw) / 2);
        if (px + pw >= canvas_w_) px = std::max(1, (canvas_w_ - pw) / 2);
        int top_r = std::max(1, (board_oy_ + board_pixel_h / 2) / 2 - 2);
        ui::DrawModal(canvas, px, top_r, pw, ph_rows,
                      theme, theme.accent_warning, Tr(TextId::Paused), theme.accent_warning, true);
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Pause), TrPick("RESUME", "继续")},
            {"Q", TrPick("QUIT", "退出")}
        };
        ui::DrawKeyHintBar(canvas, px + 2, top_r + 2, pw - 4, hints, theme, theme.bg_panel, true);
    }

    // 6. Game Over 结算弹窗（UiKit 圆角模态框）
    if (is_game_over_) {
        const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;
        bool show_path = !unranked_run && (!exported_ghost_path_.empty() || export_failed_);
        int gw = std::min((show_path || unranked_run) ? 68 : 54, canvas_w_ - 4);
        int gh_rows = show_path ? 11 : (unranked_run ? 9 : 8);
        int term_rows = canvas.GetTerminalRows();
        if (gh_rows > term_rows - 2) gh_rows = std::max(6, term_rows - 2);
        int gx = std::max(1, (canvas_w_ - gw) / 2);
        int top_r = std::max(1, (term_rows - gh_rows) / 2);

        std::string modal_title;
        if (used_item_in_run_) {
            modal_title = std::string(Tr(TextId::GameOver)) + " [" + Tr(TextId::AssistedRunBadge) + "]";
        } else if (tuning_mutated_in_run_) {
            modal_title = std::string(Tr(TextId::GameOver)) + " [" + TrPick("TUNING CHANGED", "改参未入榜") + "]";
        } else {
            modal_title = std::string(Tr(TextId::GameOver));
        }
        ui::DrawModal(canvas, gx, top_r, gw, gh_rows,
                      theme, unranked_run ? theme.accent_warning : theme.accent_danger,
                      modal_title, unranked_run ? theme.accent_warning : theme.accent_danger, true);

        std::string s_line = std::string(TrPick("SCORE: ", "最终得分: ")) + std::to_string(score_) +
                             TrPick("   LINES: ", "   消行: ") + std::to_string(lines_cleared_);
        std::string b_line;
        if (used_item_in_run_) {
            b_line = std::string(Tr(TextId::AssistedRunNotice));
        } else if (tuning_mutated_in_run_) {
            b_line = std::string(TrPick("Tuning changed mid-run: excluded from rankings & PB (coins kept)",
                                        "局中修改过调优参数，本局不计入排位与最高分（金币照发）"));
        } else if (is_new_record_) {
            b_line = std::string(Tr(TextId::NewRecord));
        } else {
            b_line = std::string(TrPick("BEST: ", "历史最高: ")) + std::to_string(high_score_);
        }

        canvas.DrawTextRow(gx + std::max(2, (gw - DisplayWidthUtf8(s_line)) / 2), top_r + 2,
                           TruncateUtf8Cols(s_line, gw - 4), theme.text_primary, theme.bg_panel, false, StyleBold);
        canvas.DrawTextRow(gx + std::max(2, (gw - DisplayWidthUtf8(b_line)) / 2), top_r + 3,
                           TruncateUtf8Cols(b_line, gw - 4),
                           (!unranked_run && is_new_record_) ? theme.accent_gold : theme.accent_warning,
                           theme.bg_panel, false, unranked_run ? StyleDim : StyleBold);
        ui::DrawDivider(canvas, gx, top_r + 4, gw, theme.border_subtle, theme.bg_panel, true);

        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("REPLAY", "重开")},
            {kb.GetKeyLabel(ActionId::OpenShop), TrPick("SHOP", "商店补货")}
        };
        if (!unranked_run && has_last_ghost_) {
            hints.push_back({kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT", "导出幽灵")});
        }
        hints.push_back({"Q", TrPick("QUIT", "退出")});
        ui::DrawKeyHintBar(canvas, gx + 2, top_r + 5, gw - 4, hints, theme, theme.bg_panel, true);

        if (show_path && gh_rows >= 10) {
            if (!exported_ghost_path_.empty()) {
                std::string saved_hdr = TrPick("SAVED! Locate file at:", "幽灵已导出！请在此路径查找:");
                std::string hdr_trim = TruncateUtf8Cols(saved_hdr, gw - 4);
                canvas.DrawTextRow(gx + std::max(2, (gw - DisplayWidthUtf8(hdr_trim)) / 2),
                                   top_r + 7, hdr_trim, theme.accent_success, theme.bg_panel, false, StyleBold);
                auto path_lines = WrapUtf8ByCols(exported_ghost_path_, std::max(16, gw - 4), 2);
                for (size_t li = 0; li < path_lines.size() && (top_r + 8 + static_cast<int>(li) < top_r + gh_rows - 1); ++li) {
                    canvas.DrawTextRow(gx + 2, top_r + 8 + static_cast<int>(li),
                                       path_lines[li], theme.accent_primary, theme.bg_panel, false);
                }
            } else if (export_failed_) {
                std::string err_msg = TruncateUtf8Cols(Tr(TextId::GhostExportFailed), gw - 4);
                canvas.DrawTextRow(gx + std::max(2, (gw - DisplayWidthUtf8(err_msg)) / 2),
                                   top_r + 7, err_msg, theme.accent_danger, theme.bg_panel, false, StyleBold);
            }
        }
    }
}

void TetrisGame::Render(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    canvas.Clear(theme.bg_canvas);

    int board_pixel_w = kBoardWidth * cell_size_;
    int board_pixel_h = kBoardHeight * cell_size_;

    // 1. 深色棋盘底与主题化双线井框（保证 7 色宝石方块在含 Soft Paper 的所有主题下均清晰鲜明）
    Pixel well_border = (rewind_fx_timer_ > 0.0f) ? Pixel{150, 195, 255} : theme.border_focus;
    canvas.FillRect(board_ox_, board_oy_, board_pixel_w, board_pixel_h, Pixel{10, 13, 22});
    canvas.DrawRect(board_ox_ - 1, board_oy_ - 1, board_pixel_w + 2, board_pixel_h + 2, theme.border_subtle);
    canvas.DrawLine(board_ox_ - 1, board_oy_ - 1, board_ox_ - 1, board_oy_ + board_pixel_h, well_border);
    canvas.DrawLine(board_ox_ + board_pixel_w, board_oy_ - 1, board_ox_ + board_pixel_w, board_oy_ + board_pixel_h, well_border);
    canvas.DrawLine(board_ox_ - 1, board_oy_ + board_pixel_h, board_ox_ + board_pixel_w, board_oy_ + board_pixel_h, well_border);

    // 2. 绘制容器网格内像素底纹
    for (int y = 0; y < kBoardHeight; ++y) {
        for (int x = 0; x < kBoardWidth; ++x) {
            int px = board_ox_ + x * cell_size_;
            int py = board_oy_ + y * cell_size_;

            TetrominoType cell = grid_[y][x];

            if (cell != TetrominoType::None) {
                // 判断当前行是否正在满行闪烁
                bool is_row_flashing = (std::find(cleared_rows_.begin(), cleared_rows_.end(), y) != cleared_rows_.end());
                if (is_row_flashing) {
                    // 纯白高光闪烁消行
                    canvas.FillRect(px, py, cell_size_, cell_size_, colors::White);
                } else {
                    DrawBlock(canvas, px, py, TetrominoData::GetColor(cell), false);
                }
            } else {
                // 空单元格：微弱赛博网格点阵辅助对齐
                if (cell_size_ >= 2) {
                    canvas.SetPixel(px + cell_size_ / 2, py + cell_size_ / 2, Pixel{22, 26, 32});
                }
            }
        }
    }

    // 3. 绘制 Ghost 投影下落虚影 (在未死亡且非消行时)
    if (!is_game_over_ && !is_clearing_ && current_piece_ != TetrominoType::None) {
        int ghost_y = GetGhostY();
        if (ghost_y != piece_y_) {
            const auto& blocks = TetrominoData::GetBlocks(current_piece_, piece_rot_);
            Pixel piece_color = TetrominoData::GetColor(current_piece_);
            for (const auto& b : blocks) {
                int gx = piece_x_ + b.x;
                int gy = ghost_y + b.y;
                if (gx >= 0 && gx < kBoardWidth && gy >= 0 && gy < kBoardHeight) {
                    int px = board_ox_ + gx * cell_size_;
                    int py = board_oy_ + gy * cell_size_;
                    DrawBlock(canvas, px, py, piece_color, true);
                }
            }
        }
    }

    // 4. 绘制当前活动落块
    if (!is_game_over_ && !is_clearing_ && current_piece_ != TetrominoType::None) {
        const auto& blocks = TetrominoData::GetBlocks(current_piece_, piece_rot_);
        Pixel piece_color = TetrominoData::GetColor(current_piece_);
        for (const auto& b : blocks) {
            int gx = piece_x_ + b.x;
            int gy = piece_y_ + b.y;
            if (gx >= 0 && gx < kBoardWidth && gy >= 0 && gy < kBoardHeight) {
                int px = board_ox_ + gx * cell_size_;
                int py = board_oy_ + gy * cell_size_;
                DrawBlock(canvas, px, py, piece_color, false);
            }
        }
    }

    // 4.5 时间倒流青紫色波纹特效（自底向上扫过整个棋盘）
    if (rewind_fx_timer_ > 0.0f) {
        float prog = 1.0f - std::clamp(rewind_fx_timer_ / 0.45f, 0.0f, 1.0f);
        int wave_y = board_oy_ + static_cast<int>((1.0f - prog) * static_cast<float>(board_pixel_h));
        for (int dy = -2; dy <= 2; ++dy) {
            int py = wave_y + dy;
            if (py < board_oy_ || py >= board_oy_ + board_pixel_h) continue;
            Pixel wave_col = (dy == 0) ? Pixel{120, 235, 255} : Pixel{175, 110, 255};
            uint8_t alpha = (dy == 0) ? 72 : 42;
            for (int px = board_ox_; px < board_ox_ + board_pixel_w; ++px) {
                canvas.BlendPixel(px, py, wave_col, alpha);
            }
        }
    }

    // 5. 绘制 HUD 看板与视窗
    DrawHUD(canvas);
}

GameReport TetrisGame::GetReport() const {
    GameReport report;
    report.game_id = "tetris";
    report.current_score = score_;
    report.high_score = high_score_;
    report.coins_earned = coins_;
    report.is_new_record = is_new_record_;
    return report;
}

// 自动化无头回归测试辅助实现
void TetrisGame::ForceSpawn(TetrominoType type) {
    SpawnPiece(type);
}

bool TetrisGame::SimulateMove(int dx) {
    return TryMove(dx, 0);
}

bool TetrisGame::SimulateRotate(bool clockwise) {
    return TryRotate(clockwise);
}

void TetrisGame::SimulateHardDrop() {
    HardDrop();
}

void TetrisGame::SimulateSoftDrop() {
    SoftDrop();
}

void TetrisGame::ForceSetCell(int gx, int gy, TetrominoType type) {
    if (gx >= 0 && gx < kBoardWidth && gy >= 0 && gy < kBoardHeight) {
        grid_[gy][gx] = type;
    }
}

TetrominoType TetrisGame::GetCell(int gx, int gy) const {
    if (gx >= 0 && gx < kBoardWidth && gy >= 0 && gy < kBoardHeight) {
        return grid_[gy][gx];
    }
    return TetrominoType::None;
}

void TetrisGame::ForceClearFullLines() {
    CheckLineClears();
    if (is_clearing_) {
        CompleteLineClears();
    }
}

} // namespace retro
