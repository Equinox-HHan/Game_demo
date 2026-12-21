#include "games/tetris/TetrisGame.h"
#include "db/LocalDatabase.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include <algorithm>
#include <chrono>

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
    speed_params_ = GameplayConfig::GetTetrisSpeedParams(active_speed_tier_);
}

void TetrisGame::RecomputeGravityInterval() {
    gravity_interval_ = std::max(
        speed_params_.min_interval,
        speed_params_.base_interval -
            static_cast<float>(level_ - 1) * speed_params_.base_slope * active_accel_alpha_);
}

void TetrisGame::SetGameplayOverride(const GameplayOverride& ov) {
    gameplay_override_ = ov;
    ResolveEffectiveTuning();
}

void TetrisGame::RefreshGameplayConfig() {
    gameplay_override_ = GameplayOverride{};
    ResolveEffectiveTuning();
    RecomputeGravityInterval();
}

void TetrisGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
    ResolveEffectiveTuning();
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
        if (score_ > 0 && score_ > high_score_) {
            high_score_ = score_;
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

    // 升级与提速: dt = max(dt_min, dt_0 - (level - 1) * 0.070 * alpha)
    level_ = 1 + (lines_cleared_ / 10);
    RecomputeGravityInterval();

    if (score_ > high_score_) {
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

    dt = std::min(dt, 0.05f);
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
        if (gravity_timer_ >= gravity_interval_) {
            gravity_timer_ -= gravity_interval_;
            TryMove(0, 1);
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
    int board_pixel_w = kBoardWidth * cell_size_;
    int board_pixel_h = kBoardHeight * cell_size_;

    // 1. 左侧 HOLD 视窗与动态双语控制指引
    int left_x = std::max(2, board_ox_ - 18);
    int hold_box_y = board_oy_;
    const KeyBindings& kb = KeyBindings::Instance();

    canvas.DrawText(left_x, hold_box_y, TrPick("HOLD", "暂存 HOLD"), colors::CyberCyan);
    canvas.DrawRect(left_x, hold_box_y + 4, 14, 12, can_hold_ ? colors::CyberCyan : colors::DarkGray);

    if (hold_piece_ != TetrominoType::None) {
        DrawMiniTetromino(canvas, left_x + 1, hold_box_y + 5, hold_piece_);
    }

    // 控制指引文本（实时反映自定义按键）
    int guide_y = hold_box_y + 20;
    if (guide_y + 30 <= canvas_h_) {
        canvas.DrawText(left_x, guide_y,      TrPick("CTRLS:", "按键:"), colors::LightGray);
        canvas.DrawText(left_x, guide_y + 4,  kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight) + TrPick(" : Move", " : 平移"), colors::DarkGray);
        canvas.DrawText(left_x, guide_y + 8,  kb.GetKeyLabel(ActionId::MoveUp) + "/" + kb.GetKeyLabel(ActionId::ActionSecondary) + TrPick(" : Turn", " : 旋转"), colors::DarkGray);
        canvas.DrawText(left_x, guide_y + 12, kb.GetKeyLabel(ActionId::MoveDown) + TrPick(" : Soft", " : 软降"), colors::DarkGray);
        canvas.DrawText(left_x, guide_y + 16, kb.GetKeyLabel(ActionId::ActionPrimary) + TrPick(" : Hard", " : 硬降"), colors::DarkGray);
        canvas.DrawText(left_x, guide_y + 20, kb.GetKeyLabel(ActionId::ActionHold) + TrPick(" : Hold", " : 暂存"), colors::DarkGray);
        canvas.DrawText(left_x, guide_y + 24, kb.GetKeyLabel(ActionId::OpenManual) + TrPick(" : Help", " : 说明书"), colors::CyberCyan);
        canvas.DrawText(left_x, guide_y + 28, TrPick("Q   : Quit", "Q   : 退出"), colors::DarkGray);
    }

    // 2. 右侧 NEXT 预览视窗与战绩面板
    int right_x = board_ox_ + board_pixel_w + 5;
    int next_box_y = board_oy_;

    canvas.DrawText(right_x, next_box_y, TrPick("NEXT", "下一方块"), colors::NeonPink);
    canvas.DrawRect(right_x, next_box_y + 4, 14, 12, colors::NeonPink);

    if (!next_queue_.empty()) {
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 5, next_queue_[0]);
    }

    // 紧随其后的第 2、3 块预览
    if (next_queue_.size() >= 3 && board_pixel_h >= 50) {
        canvas.DrawRect(right_x, next_box_y + 18, 14, 10, colors::DarkGray);
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 18, next_queue_[1]);

        canvas.DrawRect(right_x, next_box_y + 30, 14, 10, colors::DarkGray);
        DrawMiniTetromino(canvas, right_x + 1, next_box_y + 30, next_queue_[2]);
    }

    // 战绩看板
    int stats_y = next_box_y + (next_queue_.size() >= 3 && board_pixel_h >= 50 ? 43 : 20);
    if (stats_y + 24 <= canvas_h_) {
        canvas.DrawText(right_x, stats_y,      TrPick("SCORE", "当前得分"), colors::LightGray);
        canvas.DrawText(right_x, stats_y + 4,  std::to_string(score_), colors::RetroGreen);

        canvas.DrawText(right_x, stats_y + 9,  TrPick("HIGH", "最高纪录"), colors::LightGray);
        canvas.DrawText(right_x, stats_y + 13, std::to_string(high_score_), colors::AmberYellow);

        canvas.DrawText(right_x, stats_y + 18, std::string(TrPick("LEVEL: ", "等级: ")) + std::to_string(level_), colors::CyberCyan);
        canvas.DrawText(right_x, stats_y + 22, std::string(TrPick("LINES: ", "消行: ")) + std::to_string(lines_cleared_), colors::White);
        canvas.DrawText(right_x, stats_y + 26, std::string(TrPick("COINS: ", "金币: ")) + std::to_string(coins_), colors::CoinGold);
    }

    // 3. 顶部街机霓虹标题（每日模式下显示当日种子）与常驻幽灵配速条（兼容 80x50 与 120x80）
    std::string mode_tag = challenge_cfg_.IsDaily()
        ? ""
        : (" [" + GameplayConfig::SpeedTierShortTag(active_speed_tier_) +
           " a" + GameplayConfig::FormatAccelAlpha(active_accel_alpha_) + "]");
    std::string hdr = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("DAILY TETRIS // ", "每日方块 // ")) + challenge_cfg_.seed_key)
        : (std::string(TrPick("RETRO TETRIS", "俄罗斯方块")) + mode_tag);
    canvas.DrawText(board_ox_ - 2, std::max(2, board_oy_ - 3), TruncateUtf8Cols(hdr, std::max(16, canvas_w_ - board_ox_)),
                    challenge_cfg_.IsDaily() ? colors::CoinGold : colors::RetroGreen);

    if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        int diff = score_ - gs.score;
        std::string sign = (diff >= 0) ? "+" : "";
        std::string pace = "VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 10) + "]: " +
                           sign + std::to_string(diff);
        int pace_x = std::max(2, canvas_w_ - DisplayWidthUtf8(pace) - 2);
        canvas.DrawText(pace_x, 2, TruncateUtf8Cols(pace, std::max(12, canvas_w_ - pace_x - 1)),
                        diff >= 0 ? colors::RetroGreen : colors::AmberYellow);
    }

    // 4. TETRIS 4-Line Clear 爆裂特效
    if (tetris_splash_timer_ > 0.0f) {
        std::string splash_msg = "* TETRIS! +" + std::to_string(last_tetris_points_) + " *";
        int splash_w = std::max(28, DisplayWidthUtf8(splash_msg) + 6);
        int splash_x = board_ox_ + (board_pixel_w - splash_w) / 2;
        int splash_y = board_oy_ + board_pixel_h / 2 - 4;
        canvas.DrawRect(splash_x - 2, splash_y - 2, splash_w + 4, 8, colors::NeonPink);
        canvas.FillRect(splash_x - 1, splash_y - 1, splash_w + 2, 6, colors::GbDarkest);
        canvas.DrawText(splash_x + (splash_w - DisplayWidthUtf8(splash_msg)) / 2, splash_y, splash_msg, colors::CoinGold);
    }

    // 5. 暂停弹窗
    if (is_paused_) {
        int pw = 30;
        int ph = 8;
        int px = board_ox_ + (board_pixel_w - pw) / 2;
        int py = board_oy_ + (board_pixel_h - ph) / 2;
        canvas.FillRect(px, py, pw, ph, colors::Black);
        canvas.DrawRect(px, py, pw, ph, colors::AmberYellow);
        std::string p1 = Tr(TextId::Paused);
        std::string p2 = std::string(TrPick("PRESS [", "按 [")) + kb.GetKeyLabel(ActionId::Pause) + TrPick("] RESUME", "] 继续");
        canvas.DrawText(px + std::max(1, (pw - DisplayWidthUtf8(p1)) / 2), py + 2, p1, colors::AmberYellow);
        canvas.DrawText(px + std::max(1, (pw - DisplayWidthUtf8(p2)) / 2), py + 5, p2, colors::LightGray);
    }

    // 6. Game Over 结算弹窗
    if (is_game_over_) {
        bool show_path = !exported_ghost_path_.empty() || export_failed_;
        int gw = std::min(show_path ? 68 : 44, canvas_w_ - 4);
        int gh = show_path ? 24 : 16;
        int gx = (canvas_w_ - gw) / 2;
        int gy = ((canvas_h_ - gh) / 2) & ~1;
        canvas.FillRect(gx, gy, gw, gh, colors::GbDarkest);
        canvas.DrawRect(gx, gy, gw, gh, colors::ClassicRed);

        std::string g1 = Tr(TextId::GameOver);
        canvas.DrawText(gx + std::max(1, (gw - DisplayWidthUtf8(g1)) / 2), gy + 2, g1, colors::ClassicRed);
        canvas.DrawText(gx + 3, gy + 5, std::string(TrPick("SCORE: ", "最终得分: ")) + std::to_string(score_), colors::White);
        canvas.DrawText(gx + 3, gy + 8, is_new_record_ ? std::string(Tr(TextId::NewRecord)) : (std::string(TrPick("BEST:  ", "历史最高: ")) + std::to_string(high_score_)),
                        is_new_record_ ? colors::CoinGold : colors::AmberYellow);
        std::string g4 = "[" + kb.GetKeyLabel(ActionId::Restart) + "] " + TrPick("REPLAY", "重开") +
                         " | [" + kb.GetKeyLabel(ActionId::ExportGhost) + "] " + TrPick("EXPORT .rghost", "导出幽灵") +
                         " | [Q] " + TrPick("QUIT", "退出");
        canvas.DrawText(gx + std::max(1, (gw - DisplayWidthUtf8(g4)) / 2), gy + 11,
                        TruncateUtf8Cols(g4, gw - 4), colors::CyberCyan);

        if (!exported_ghost_path_.empty()) {
            std::string saved_hdr = TrPick("SAVED! Locate file at:", "幽灵已导出！请在此路径查找:");
            canvas.DrawText(gx + std::max(1, (gw - DisplayWidthUtf8(saved_hdr)) / 2), gy + 14,
                            TruncateUtf8Cols(saved_hdr, gw - 4), colors::RetroGreen);
            auto path_lines = WrapUtf8ByCols(exported_ghost_path_, std::max(16, gw - 4), 2);
            for (size_t li = 0; li < path_lines.size(); ++li) {
                canvas.DrawText(gx + 2, gy + 16 + static_cast<int>(li) * 2, path_lines[li], colors::CyberCyan);
            }
        } else if (export_failed_) {
            std::string err_msg = Tr(TextId::GhostExportFailed);
            canvas.DrawText(gx + std::max(1, (gw - DisplayWidthUtf8(err_msg)) / 2), gy + 14,
                            TruncateUtf8Cols(err_msg, gw - 4), colors::ClassicRed);
        }
    }
}

void TetrisGame::Render(TerminalCanvas& canvas) {
    canvas.Clear(colors::Black);

    int board_pixel_w = kBoardWidth * cell_size_;
    int board_pixel_h = kBoardHeight * cell_size_;

    // 1. 绘制棋盘边框 (赛博霓虹双线质感)
    canvas.DrawRect(board_ox_ - 1, board_oy_ - 1, board_pixel_w + 2, board_pixel_h + 2, colors::DarkGray);
    canvas.DrawLine(board_ox_ - 1, board_oy_ - 1, board_ox_ - 1, board_oy_ + board_pixel_h, colors::CyberCyan);
    canvas.DrawLine(board_ox_ + board_pixel_w, board_oy_ - 1, board_ox_ + board_pixel_w, board_oy_ + board_pixel_h, colors::CyberCyan);
    canvas.DrawLine(board_ox_ - 1, board_oy_ + board_pixel_h, board_ox_ + board_pixel_w, board_oy_ + board_pixel_h, colors::CyberCyan);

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
