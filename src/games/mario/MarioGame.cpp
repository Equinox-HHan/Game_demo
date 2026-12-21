#include "MarioGame.h"
#include "db/LocalDatabase.h"
#include "engine/TerminalDriver.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cmath>

namespace retro {

MarioGame::MarioGame() {
    level_map_.LoadDefaultLevel();
}

void MarioGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;
    render_offset_y_ = canvas_h_ - level_map_.GetHeightPixels();

    // 尝试拉取本地最高分
    LocalDatabase& db = LocalDatabase::Instance();
    high_score_ = db.GetHighScore("mario");

    Reset();
}

void MarioGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;
    render_offset_y_ = canvas_h_ - level_map_.GetHeightPixels();

    // 放缩终端时同步收紧镜头边界：防止窗口拉宽导致 min_camera_x_ > max_cam 触发 std::clamp 未定义行为，
    // 同时防止窗口缩窄使 min_camera_x_ 越过马里奥当前坐标造成瞬间穿墙瞬移
    float max_cam = std::max(0.0f, static_cast<float>(level_map_.GetWidthPixels() - canvas_w_));
    max_camera_x_ = std::clamp(max_camera_x_, 0.0f, max_cam);
    float budget = GetBacktrackBudget();
    min_camera_x_ = std::clamp(max_camera_x_ - budget, 0.0f, max_cam);
    if (min_camera_x_ > mario_box_.x) {
        min_camera_x_ = std::max(0.0f, mario_box_.x);
    }
    camera_x_ = std::clamp(camera_x_, min_camera_x_, max_cam);
}

void MarioGame::ResetPlayer() {
    mario_box_.x = level_map_.GetPlayerStartX();
    mario_box_.y = level_map_.GetPlayerStartY();
    mario_box_.w = mario_physics::kMarioW;
    mario_box_.h = mario_physics::kMarioH;
    vx_ = 0.0f;
    vy_ = 0.0f;
    is_grounded_ = true;
    facing_right_ = true;
    is_jump_held_ = false;
    state_ = MarioState::Normal;
    death_timer_ = 0.0f;
    clear_timer_ = 0.0f;
    flag_y_ = 12.0f;
    time_tally_accum_ = 0.0f;
    score_persisted_ = false;
    camera_x_ = 0.0f;
    furthest_x_ = mario_box_.x;
    max_camera_x_ = 0.0f;
    min_camera_x_ = 0.0f;
    jump_hold_elapsed_ = 0.0f;
    input_left_timer_ = 0.0f;
    input_right_timer_ = 0.0f;
    sprint_active_ = false;
    last_sprint_key_state_ = false;
    last_move_key_held_ = false;
    anim_timer_ = 0.0f;
    anim_frame_ = 0;
    coyote_timer_ = 0.0f;
    jump_buffer_timer_ = 0.0f;
    last_jump_key_state_ = false;
    is_new_record_ = false;
}

void MarioGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
}

void MarioGame::SetGhostReplay(const GhostReplay* ghost) {
    ghost_player_.Load(ghost);
}

bool MarioGame::ExportLastGhost(std::string& out_path) {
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

void MarioGame::Reset() {
    level_map_.LoadDefaultLevel();
    ResetPlayer();

    score_ = 0;
    coins_collected_ = 0;
    time_remaining_ = 300.0f;
    is_game_over_ = false;
    should_exit_ = false;
    run_elapsed_sec_ = 0.0f;
    run_elapsed_ms_ = 0;
    exported_ghost_path_.clear();
    export_failed_ = false;

    // 清空粒子动效
    bouncing_blocks_.clear();
    bouncing_coins_.clear();
    floating_texts_.clear();

    // 根据地图实体锚点生成巡逻怪
    goombas_.clear();
    for (const auto& spawn : level_map_.GetEntitySpawns()) {
        if (spawn.type == EntityType::Goomba) {
            Goomba g;
            g.box = RectF(spawn.pixel_x, spawn.pixel_y, 6.0f, 5.0f);
            g.vx = -18.0f;
            g.vy = 0.0f;
            g.is_alive = true;
            g.is_squished = false;
            g.squish_timer = 0.0f;
            g.is_grounded = false;
            g.anim_frame = 0;
            g.anim_timer = 0.0f;
            goombas_.push_back(g);
        }
    }

    std::string nick = LocalDatabase::Instance().IsOpen()
        ? LocalDatabase::Instance().GetNickname()
        : "RetroGeek";
    ghost_recorder_.Begin("mario",
                          challenge_cfg_.IsDaily() ? challenge_cfg_.seed_key : "free",
                          challenge_cfg_.seed_value,
                          nick);
    ghost_recorder_.RecordSample(0, mario_box_.x, mario_box_.y, 0, 0, facing_right_ ? 1 : 0, true);
}

void MarioGame::ForceAddGoomba(float x, float y, float vx) {
    Goomba g;
    g.box = RectF(x, y, 6.0f, 5.0f);
    g.vx = vx;
    g.vy = 0.0f;
    g.is_alive = true;
    g.is_squished = false;
    g.squish_timer = 0.0f;
    g.is_grounded = true;
    g.anim_frame = 0;
    g.anim_timer = 0.0f;
    goombas_.push_back(g);
}

void MarioGame::SimulateMove(float direction) {
    float max_speed = sprint_active_ ? mario_physics::kMaxSprintSpeed : mario_physics::kMaxWalkSpeed;
    if (direction > 0.0f) {
        facing_right_ = true;
        input_right_timer_ = 0.16f;
        input_left_timer_ = 0.0f;
        vx_ = std::min(vx_ + 30.0f, max_speed);
    } else if (direction < 0.0f) {
        facing_right_ = false;
        input_left_timer_ = 0.16f;
        input_right_timer_ = 0.0f;
        vx_ = std::max(vx_ - 30.0f, -max_speed);
    } else {
        input_left_timer_ = 0.0f;
        input_right_timer_ = 0.0f;
        vx_ = 0.0f;
    }
}

void MarioGame::SimulateJump() {
    jump_buffer_timer_ = mario_physics::kJumpBufferTime;
    if ((is_grounded_ || coyote_timer_ > 0.0f) && state_ == MarioState::Normal) {
        vy_ = -mario_physics::kJumpImpulse;
        is_grounded_ = false;
        coyote_timer_ = 0.0f;
        jump_buffer_timer_ = 0.0f;
        is_jump_held_ = true;
        jump_hold_elapsed_ = 0.0f;
        RetroAudio::Instance().Play(SfxId::Jump);
    }
}

void MarioGame::SimulateJumpRelease() {
    is_jump_held_ = false;
    if (vy_ < 0.0f) {
        // 松开跳跃键按 kJumpCutoffFactor (0.62) 柔和衰减垂直速度，实现经典可变跳跃高度控制
        vy_ *= mario_physics::kJumpCutoffFactor;
    }
}

void MarioGame::ForceSetPosition(float x, float y) {
    mario_box_.x = x;
    mario_box_.y = y;
    vx_ = 0.0f;
    vy_ = 0.0f;
    is_grounded_ = true;
}

void MarioGame::HandleInput(KeyCode key) {
    const KeyBindings& kb = KeyBindings::Instance();

    if (state_ == MarioState::Dead || (state_ == MarioState::LevelClear && is_game_over_)) {
        if (is_game_over_ && kb.Matches(key, ActionId::ExportGhost) && has_last_ghost_) {
            std::string path;
            if (ExportLastGhost(path)) {
                RetroAudio::Instance().Play(SfxId::MenuSelect);
            } else {
                RetroAudio::Instance().Play(SfxId::BrickBump);
            }
            return;
        }
        if (kb.Matches(key, ActionId::ActionPrimary) || kb.Matches(key, ActionId::Restart) || key == KeyCode::Enter) {
            Reset();
        } else if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
            should_exit_ = true;
        }
        return;
    }

    if (kb.Matches(key, ActionId::ToggleGhost)) {
        ghost_visible_ = !ghost_visible_;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }

    if (state_ == MarioState::FlagSliding || state_ == MarioState::WalkingToCastle) {
        // 通关滑落演出阶段禁止打断控制
        return;
    }

    if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
        should_exit_ = true;
    } else if (kb.Matches(key, ActionId::MoveRight)) {
        SimulateMove(1.0f);
        if (!TerminalDriver::Instance().HasRealTimeKeyState() && TerminalDriver::Instance().IsInitialized()) {
            input_right_timer_ = 0.24f; // POSIX 无实时键态采样时扩大按键重复容错窗口
        }
    } else if (kb.Matches(key, ActionId::MoveLeft)) {
        SimulateMove(-1.0f);
        if (!TerminalDriver::Instance().HasRealTimeKeyState() && TerminalDriver::Instance().IsInitialized()) {
            input_left_timer_ = 0.24f;
        }
    } else if (kb.Matches(key, ActionId::ActionPrimary) || kb.Matches(key, ActionId::MoveUp)) {
        // 避免 Windows 按键自动重复在按住跳跃时反复重填起跳缓冲
        if (!TerminalDriver::Instance().HasRealTimeKeyState() || !last_jump_key_state_) {
            SimulateJump();
        }
    } else if (kb.Matches(key, ActionId::ActionSecondary) || kb.Matches(key, ActionId::ActionHold)) {
        if (!TerminalDriver::Instance().HasRealTimeKeyState()) {
            sprint_active_ = !sprint_active_;
        }
    } else if (kb.Matches(key, ActionId::Restart)) {
        Reset();
    }
}

void MarioGame::AddFloatingText(float x, float y, const std::string& text, Pixel color) {
    FloatingText ft;
    ft.x = x;
    ft.y = y;
    ft.text = text;
    ft.color = color;
    ft.life = 0.60f;
    ft.active = true;
    floating_texts_.push_back(ft);
}

void MarioGame::OnHeadHitTile(const RectF& tile_box) {
    int col = static_cast<int>((tile_box.x + 1.0f) / mario_physics::kTileSize);
    int row = static_cast<int>((tile_box.y + 1.0f) / mario_physics::kTileSize);

    TileType tile = level_map_.GetTile(col, row);

    // 检查该砖块是否已经在弹跳中，若不在则激活向上弹跳 2~3 像素
    bool already_bouncing = false;
    for (const auto& b : bouncing_blocks_) {
        if (b.col == col && b.row == row && b.active) {
            already_bouncing = true;
            break;
        }
    }

    if (!already_bouncing) {
        BouncingBlock bb;
        bb.col = col;
        bb.row = row;
        bb.type = tile;
        bb.offset_y = 0.0f;
        bb.vy = -34.0f; // 向上初速度
        bb.active = true;
        bouncing_blocks_.push_back(bb);
    }

    if (tile == TileType::Question) {
        // 顶开问号砖：变为已开启空白铁箱，跃出翻转金币
        level_map_.SetTile(col, row, TileType::QuestionEmpty);
        coins_collected_++;
        score_ += 200;
        RetroAudio::Instance().Play(SfxId::Coin);

        // 生成金币腾空跃起动画实体
        BouncingCoin coin;
        coin.x = static_cast<float>(col * mario_physics::kTileSize + 1);
        coin.y = static_cast<float>(row * mario_physics::kTileSize - 5);
        coin.vy = -75.0f;
        coin.life = 0.42f;
        coin.anim_frame = 0;
        coin.active = true;
        bouncing_coins_.push_back(coin);

        AddFloatingText(static_cast<float>(col * mario_physics::kTileSize - 1),
                        static_cast<float>(row * mario_physics::kTileSize - 8),
                        "+200", colors::CoinGold);
    } else if (tile == TileType::Brick) {
        // 顶普通砖：敲击震颤得分
        score_ += 50;
        RetroAudio::Instance().Play(SfxId::BrickBump);
        AddFloatingText(static_cast<float>(col * mario_physics::kTileSize),
                        static_cast<float>(row * mario_physics::kTileSize - 6),
                        "+50", colors::White);
    }
}

void MarioGame::UpdateEffects(float dt) {
    // 1. 砖块上弹与回落物理模拟
    for (auto& b : bouncing_blocks_) {
        if (!b.active) continue;
        b.offset_y += b.vy * dt;
        b.vy += 320.0f * dt; // 重力下坠回拉
        if (b.offset_y >= 0.0f) {
            b.offset_y = 0.0f;
            b.active = false;
        }
    }
    bouncing_blocks_.erase(
        std::remove_if(bouncing_blocks_.begin(), bouncing_blocks_.end(),
                       [](const BouncingBlock& b) { return !b.active; }),
        bouncing_blocks_.end());

    // 2. 金币腾空翻转物理模拟
    for (auto& coin : bouncing_coins_) {
        if (!coin.active) continue;
        coin.y += coin.vy * dt;
        coin.vy += 260.0f * dt;
        coin.life -= dt;
        coin.anim_frame = static_cast<int>((0.42f - coin.life) * 16.0f) % 3;
        if (coin.life <= 0.0f) {
            coin.active = false;
        }
    }
    bouncing_coins_.erase(
        std::remove_if(bouncing_coins_.begin(), bouncing_coins_.end(),
                       [](const BouncingCoin& c) { return !c.active; }),
        bouncing_coins_.end());

    // 3. 浮空飘字效果
    for (auto& ft : floating_texts_) {
        if (!ft.active) continue;
        ft.y -= 14.0f * dt;
        ft.life -= dt;
        if (ft.life <= 0.0f) {
            ft.active = false;
        }
    }
    floating_texts_.erase(
        std::remove_if(floating_texts_.begin(), floating_texts_.end(),
                       [](const FloatingText& ft) { return !ft.active; }),
        floating_texts_.end());
}

void MarioGame::FinalizeGhostAndDaily(bool cleared, float final_x, float final_y) {
    if (!ghost_recorder_.IsActive()) return;
    last_recorded_ghost_ = ghost_recorder_.Finish(
        run_elapsed_ms_, final_x, final_y, score_,
        static_cast<uint8_t>(anim_frame_), facing_right_ ? 1 : 0, cleared);
    has_last_ghost_ = last_recorded_ghost_.IsValid();
    PersistCompletedGhostRun(challenge_cfg_, last_recorded_ghost_);
    if (!challenge_cfg_.is_external_ghost && has_last_ghost_) {
        if (!ghost_player_.HasReplay() ||
            IsBetterGhostRun("mario",
                             last_recorded_ghost_.final_score, last_recorded_ghost_.duration_ms, cleared,
                             ghost_player_.GetReplay().final_score, ghost_player_.GetReplay().duration_ms, ghost_player_.GetReplay().cleared)) {
            ghost_player_.Load(&last_recorded_ghost_);
        }
    }
}

void MarioGame::FinalizeStageClear() {
    if (score_persisted_) return;
    score_ += 1000; // 最终通关大奖
    if (score_ > 0 && score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }
    LocalDatabase& db = LocalDatabase::Instance();
    db.SaveRunRecord("mario", RunParamKey{"default", "medium", 100}, score_, coins_collected_, true);
    high_score_ = std::max(high_score_, db.GetHighScore("mario"));

    FinalizeGhostAndDaily(true, level_map_.GetFlagpoleX(), mario_box_.y);

    score_persisted_ = true;
    is_game_over_ = true;
}

void MarioGame::TriggerDeath() {
    if (state_ == MarioState::Dead) return;
    const float death_x = mario_box_.x;
    const float death_y = mario_box_.y;

    state_ = MarioState::Dead;
    death_timer_ = 2.0f;
    vy_ = -110.0f; // 阵亡后腾空跃起动画
    vx_ = 0.0f;
    RetroAudio::Instance().Play(SfxId::GameOver);

    // 同步结算并立即封存阵亡瞬间的准确坐标与每日幽灵（避免 2s 坠落偏离或快速重开丢失）
    if (score_ > 0 && score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }
    LocalDatabase& db = LocalDatabase::Instance();
    db.SaveRunRecord("mario", RunParamKey{"default", "medium", 100}, score_, coins_collected_, false);
    high_score_ = std::max(high_score_, db.GetHighScore("mario"));
    FinalizeGhostAndDaily(false, death_x, death_y);
}

void MarioGame::TriggerFlagpoleHit() {
    if (state_ == MarioState::FlagSliding ||
        state_ == MarioState::WalkingToCastle ||
        state_ == MarioState::LevelClear) {
        return;
    }

    state_ = MarioState::FlagSliding;
    mario_box_.x = level_map_.GetFlagpoleX() - mario_box_.w;
    vx_ = 0.0f;
    vy_ = 45.0f; // 沿杆平稳滑落
    flag_y_ = 12.0f;
    score_ += 400; // 触碰旗杆荣誉加分
    RetroAudio::Instance().Play(SfxId::StageClear);
    AddFloatingText(mario_box_.x, mario_box_.y - 5.0f, "+400", colors::CoinGold);
}

void MarioGame::ForceTriggerFlagpoleHit() {
    TriggerFlagpoleHit();
}

void MarioGame::ForceFinishTimeTally() {
    if (time_remaining_ > 0.0f) {
        int bonus = static_cast<int>(time_remaining_) * 50;
        score_ += bonus;
        time_remaining_ = 0.0f;
    }
    FinalizeStageClear();
}

void MarioGame::UpdatePlayerPhysics(float dt) {
    TerminalDriver& driver = TerminalDriver::Instance();

    // 1. 底层高频键态采样 (支持自定义改键 + 箭头键)
    if (driver.HasRealTimeKeyState()) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool key_right = kb.IsActionHeld(ActionId::MoveRight);
        bool key_left = kb.IsActionHeld(ActionId::MoveLeft);
        bool key_jump = kb.IsActionHeld(ActionId::ActionPrimary) || kb.IsActionHeld(ActionId::MoveUp);
        bool key_sprint = kb.IsActionHeld(ActionId::ActionSecondary) || kb.IsActionHeld(ActionId::ActionHold);

        // 疾跑键严格边沿触发切换（解决既能开启也能关闭且不受长按重复干扰）
        if (key_sprint && !last_sprint_key_state_) {
            sprint_active_ = !sprint_active_;
        }
        last_sprint_key_state_ = key_sprint;

        if (key_right && !key_left) {
            facing_right_ = true;
            input_right_timer_ = 0.04f;
            input_left_timer_ = 0.0f;
            last_move_key_held_ = true;
        } else if (key_left && !key_right) {
            facing_right_ = false;
            input_left_timer_ = 0.04f;
            input_right_timer_ = 0.0f;
            last_move_key_held_ = true;
        } else if (last_move_key_held_) {
            // 松开方向键立即收紧输入计时，消除多余粘滞滑行
            input_left_timer_ = 0.0f;
            input_right_timer_ = 0.0f;
            last_move_key_held_ = false;
        }

        // 跳跃键实时边沿检测与释放截断（加入最小上升保护期，杜绝首帧误判成矮跳）
        if (key_jump && !last_jump_key_state_ && (is_grounded_ || vy_ > 0.0f || !is_jump_held_)) {
            jump_buffer_timer_ = mario_physics::kJumpBufferTime;
        }
        if (!key_jump && is_jump_held_ && jump_hold_elapsed_ >= mario_physics::kMinJumpHoldTime) {
            SimulateJumpRelease();
        }
        last_jump_key_state_ = key_jump;
    }

    if (is_jump_held_ && vy_ < 0.0f) {
        jump_hold_elapsed_ += dt;
    }

    // 2. 土狼时间 (Coyote Time) 与预跳跃缓冲 (Jump Buffering)
    if (is_grounded_) {
        coyote_timer_ = mario_physics::kCoyoteTime;
    } else {
        if (coyote_timer_ > 0.0f) coyote_timer_ -= dt;
    }

    if (jump_buffer_timer_ > 0.0f) {
        jump_buffer_timer_ -= dt;
        if ((is_grounded_ || coyote_timer_ > 0.0f) && state_ == MarioState::Normal) {
            vy_ = -mario_physics::kJumpImpulse;
            is_grounded_ = false;
            coyote_timer_ = 0.0f;
            jump_buffer_timer_ = 0.0f;
            is_jump_held_ = true;
            jump_hold_elapsed_ = 0.0f;
            RetroAudio::Instance().Play(SfxId::Jump);
        }
    }

    float max_speed = sprint_active_ ? mario_physics::kMaxSprintSpeed : mario_physics::kMaxWalkSpeed;

    // 3. 水平平滑动力学加速与摩擦阻尼
    if (input_right_timer_ > 0.0f) {
        input_right_timer_ -= dt;
        vx_ = std::min(max_speed, vx_ + mario_physics::kRunAccel * dt);
    } else if (input_left_timer_ > 0.0f) {
        input_left_timer_ -= dt;
        vx_ = std::max(-max_speed, vx_ - mario_physics::kRunAccel * dt);
    } else {
        float friction = is_grounded_ ? mario_physics::kFriction : mario_physics::kAirFriction;
        if (vx_ > 0.0f) {
            vx_ = std::max(0.0f, vx_ - friction * dt);
        } else if (vx_ < 0.0f) {
            vx_ = std::min(0.0f, vx_ + friction * dt);
        }
    }

    // 4. 分离轴 AABB 动力学 - X 轴位移修正与边缘吸附助推 (Ledge Step Assist)
    float move_x = vx_ * dt;
    mario_box_.x += move_x;

    // 弹性允许的左边界：允许在动态回退预算 min_camera_x_ 内回头助跑或补吃道具，触及下限时平滑止步
    if (mario_box_.x < min_camera_x_) {
        mario_box_.x = min_camera_x_;
        if (vx_ < 0.0f) vx_ = 0.0f;
    }

    auto solid_tiles = level_map_.GetSurroundingSolidTiles(mario_box_);
    for (const auto& tile : solid_tiles) {
        if (mario_box_.Intersects(tile)) {
            // 台阶与水管上边缘微小挂角圆滑吸附 (Ledge Step Assist)
            // 解决“脚尖切入顶部 1~2 像素就被当头横向撞停”的粗糙手感硬伤
            float foot_overlap = (mario_box_.y + mario_box_.h) - tile.Top();
            if (foot_overlap > 0.0f && foot_overlap <= mario_physics::kLedgeStepAssist && vy_ >= -35.0f) {
                mario_box_.y = tile.Top() - mario_box_.h;
                vy_ = 0.0f;
                is_grounded_ = true;
                continue; // 保留横向冲量，顺畅跨上台阶！
            }

            if (move_x > 0.0f) {
                // 向右移动撞墙：修正右边缘至固体左边缘
                mario_box_.x = tile.Left() - mario_box_.w;
                vx_ = 0.0f;
            } else if (move_x < 0.0f) {
                // 向左移动撞墙：修正左边缘至固体右边缘
                mario_box_.x = tile.Right();
                vx_ = 0.0f;
            }
        }
    }

    // 5. 分离轴 AABB 动力学 - Y 轴重力与位移修正 (含双段可变跳跃重力 + 顶头角部滑入优化)
    float active_gravity = (vy_ < 0.0f && !is_jump_held_)
        ? mario_physics::kJumpReleaseGravity
        : mario_physics::kGravity;
    vy_ += active_gravity * dt;
    if (vy_ > mario_physics::kMaxFallSpeed) {
        vy_ = mario_physics::kMaxFallSpeed;
    }

    float move_y = vy_ * dt;
    mario_box_.y += move_y;
    is_grounded_ = false;

    solid_tiles = level_map_.GetSurroundingSolidTiles(mario_box_);
    for (const auto& tile : solid_tiles) {
        if (mario_box_.Intersects(tile)) {
            if (move_y > 0.0f) {
                // 向下下落着陆：修正下底至图块上表面
                mario_box_.y = tile.Top() - mario_box_.h;
                vy_ = 0.0f;
                is_grounded_ = true;
                is_jump_held_ = false;
            } else if (move_y < 0.0f) {
                // 顶头碰撞：角部微小挂角滑入判定
                float left_overlap = mario_box_.Right() - tile.Left();
                float right_overlap = tile.Right() - mario_box_.Left();
                if (left_overlap <= 1.5f && vx_ <= 0.0f) {
                    mario_box_.x = tile.Left() - mario_box_.w;
                    continue;
                } else if (right_overlap <= 1.5f && vx_ >= 0.0f) {
                    mario_box_.x = tile.Right();
                    continue;
                }

                // 向上跳跃真正顶中砖块：修正头顶至图块下表面
                mario_box_.y = tile.Bottom();
                vy_ = 0.0f;
                OnHeadHitTile(tile);
            }
        }
    }

    // 6. 金币拾取判定
    int min_c = std::max(0, static_cast<int>(mario_box_.Left() / mario_physics::kTileSize));
    int max_c = std::min(level_map_.GetCols() - 1, static_cast<int>(mario_box_.Right() / mario_physics::kTileSize));
    int min_r = std::max(0, static_cast<int>(mario_box_.Top() / mario_physics::kTileSize));
    int max_r = std::min(level_map_.GetRows() - 1, static_cast<int>(mario_box_.Bottom() / mario_physics::kTileSize));

    for (int r = min_r; r <= max_r; ++r) {
        for (int c = min_c; c <= max_c; ++c) {
            if (level_map_.GetTile(c, r) == TileType::Coin) {
                level_map_.SetTile(c, r, TileType::Air);
                coins_collected_++;
                score_ += 200;
                RetroAudio::Instance().Play(SfxId::Coin);
                AddFloatingText(static_cast<float>(c * mario_physics::kTileSize),
                                static_cast<float>(r * mario_physics::kTileSize - 4),
                                "+200", colors::CoinGold);
            }
        }
    }

    // 7. 跌入深渊或触碰终点旗杆检测
    if (mario_box_.y > level_map_.GetHeightPixels() + 10.0f) {
        TriggerDeath();
    } else if (mario_box_.Right() >= level_map_.GetFlagpoleX()) {
        TriggerFlagpoleHit();
    }

    // 8. 步态动画计时器更新
    if (is_grounded_ && std::abs(vx_) > 2.0f) {
        anim_timer_ += dt * (std::abs(vx_) * 0.25f);
        if (anim_timer_ >= 1.0f) {
            anim_timer_ = 0.0f;
            anim_frame_ = (anim_frame_ + 1) % 3;
        }
    } else {
        anim_frame_ = 0;
    }
}

float MarioGame::GetBacktrackBudget() const {
    float forward_dist = std::max(0.0f, furthest_x_ - level_map_.GetPlayerStartX());
    float max_budget = std::max(96.0f, static_cast<float>(canvas_w_) * mario_physics::kCameraBacktrackCapRatio);
    return std::clamp(
        mario_physics::kCameraBacktrackBase + mario_physics::kCameraBacktrackSlope * forward_dist,
        mario_physics::kCameraBacktrackBase,
        max_budget);
}

void MarioGame::UpdateCamera(float dt) {
    // 1. 记录最远前进里程，按与向前移动距离正相关的函数计算允许回退预算
    furthest_x_ = std::max(furthest_x_, mario_box_.x);
    float max_cam = std::max(0.0f, static_cast<float>(level_map_.GetWidthPixels() - canvas_w_));
    max_camera_x_ = std::clamp(max_camera_x_, 0.0f, max_cam);

    float right_anchor = static_cast<float>(canvas_w_) * mario_physics::kCameraRightAnchorRatio;
    float left_anchor = static_cast<float>(canvas_w_) * mario_physics::kCameraLeftAnchorRatio;

    float right_push = mario_box_.x - right_anchor;
    if (right_push > max_camera_x_) {
        max_camera_x_ = std::min(max_cam, right_push);
    }

    float budget = GetBacktrackBudget();
    min_camera_x_ = std::clamp(max_camera_x_ - budget, 0.0f, max_cam);

    // 2. 水平死区 [26%, 42%]：前进超过右缘前推视野，后退越过左缘弹性回拉镜头
    float desired_cam = camera_x_;
    if (mario_box_.x - camera_x_ > right_anchor) {
        desired_cam = mario_box_.x - right_anchor;
    } else if (mario_box_.x - camera_x_ < left_anchor) {
        desired_cam = mario_box_.x - left_anchor;
    }
    desired_cam = std::clamp(desired_cam, min_camera_x_, max_cam);

    // 3. 指数阻尼平滑追踪（前进跟手迅捷，回退柔和有弹性）
    float stiffness = (desired_cam >= camera_x_) ? 16.0f : 10.0f;
    float blend = 1.0f - std::exp(-stiffness * std::max(dt, 0.001f));
    camera_x_ += (desired_cam - camera_x_) * blend;
    if (std::abs(desired_cam - camera_x_) < 0.05f) {
        camera_x_ = desired_cam;
    }

    // 保证马里奥绝不因镜头弹性滞后而跑出屏幕左缘
    if (mario_box_.x < camera_x_) {
        camera_x_ = std::max(min_camera_x_, mario_box_.x);
    }
    camera_x_ = std::clamp(camera_x_, min_camera_x_, max_cam);
}

void MarioGame::UpdateEntities(float dt) {
    for (auto& g : goombas_) {
        if (!g.is_alive) continue;

        if (g.is_squished) {
            g.squish_timer -= dt;
            if (g.squish_timer <= 0.0f) {
                g.is_alive = false;
            }
            continue;
        }

        // 实体激活距离：只有在摄像机视口附近的怪物才开始巡逻
        if (g.box.Right() < camera_x_ - 30.0f || g.box.Left() > camera_x_ + canvas_w_ + 50.0f) {
            continue;
        }

        // 1. 水平巡逻移动与遇阻掉头 (Task 5.2)
        float move_x = g.vx * dt;
        g.box.x += move_x;

        auto solids = level_map_.GetSurroundingSolidTiles(g.box);
        for (const auto& tile : solids) {
            if (g.box.Intersects(tile)) {
                if (move_x > 0.0f) {
                    g.box.x = tile.Left() - g.box.w;
                    g.vx = -std::abs(g.vx);
                } else if (move_x < 0.0f) {
                    g.box.x = tile.Right();
                    g.vx = std::abs(g.vx);
                }
            }
        }

        // 2. 垂直重力下落与落地支撑
        g.vy += mario_physics::kGravity * dt;
        if (g.vy > mario_physics::kMaxFallSpeed) g.vy = mario_physics::kMaxFallSpeed;

        float move_y = g.vy * dt;
        g.box.y += move_y;
        g.is_grounded = false;

        solids = level_map_.GetSurroundingSolidTiles(g.box);
        for (const auto& tile : solids) {
            if (g.box.Intersects(tile)) {
                if (move_y > 0.0f) {
                    g.box.y = tile.Top() - g.box.h;
                    g.vy = 0.0f;
                    g.is_grounded = true;
                }
            }
        }

        // 3. 迈步踏步动画 (两只小脚交替)
        g.anim_timer += dt * 6.0f;
        if (g.anim_timer >= 1.0f) {
            g.anim_timer = 0.0f;
            g.anim_frame = (g.anim_frame + 1) % 2;
        }

        // 跌出地图坠亡
        if (g.box.y > level_map_.GetHeightPixels() + 10.0f) {
            g.is_alive = false;
        }
    }
}

void MarioGame::CheckEntityCollisions() {
    if (state_ != MarioState::Normal) return;

    for (auto& g : goombas_) {
        if (!g.is_alive || g.is_squished) continue;

        if (mario_box_.Intersects(g.box)) {
            // Task 5.2 踩怪判定：马里奥处于下落态 (vy > 0)，且足部贴合板栗仔头部上表面
            bool is_falling = vy_ > 0.0f;
            bool feet_above = mario_box_.Bottom() <= g.box.Top() + 3.8f;
            bool top_above = mario_box_.Top() < g.box.Top();

            if (is_falling && feet_above && top_above) {
                // 踩扁板栗仔！压成薄饼并延迟消除
                g.is_squished = true;
                g.squish_timer = 0.35f;

                // 踩怪反弹：若按住跳跃键则触发高反弹并维持低重力上升弧线，否则触发标准反弹
                const KeyBindings& kb = KeyBindings::Instance();
                bool jump_held = kb.IsActionHeld(ActionId::ActionPrimary) ||
                                 kb.IsActionHeld(ActionId::MoveUp) ||
                                 is_jump_held_;
                vy_ = jump_held ? -120.0f : -85.0f;
                is_jump_held_ = jump_held;
                jump_hold_elapsed_ = 0.0f;
                score_ += 200;
                RetroAudio::Instance().Play(SfxId::Stomp);

                AddFloatingText(g.box.x, g.box.Top() - 4.0f, "+200", colors::White);
            } else {
                // 侧面撞击受伤阵亡
                TriggerDeath();
                break;
            }
        }
    }
}

void MarioGame::Update(float dt) {
    dt = std::min(dt, 0.05f);
    UpdateEffects(dt);

    if (state_ == MarioState::Dead) {
        vy_ += mario_physics::kGravity * dt;
        mario_box_.y += vy_ * dt;
        death_timer_ -= dt;
        if (death_timer_ <= 0.0f) {
            is_game_over_ = true;
        }
        return;
    }

    // Task 5.3: 旗杆滑落动画推进 (FlagSliding)
    if (state_ == MarioState::FlagSliding) {
        mario_box_.y += vy_ * dt;
        flag_y_ += vy_ * dt;
        float ground_y = 12.0f * mario_physics::kTileSize - mario_physics::kMarioH; // 65.0f

        if (mario_box_.y >= ground_y) {
            mario_box_.y = ground_y;
            flag_y_ = std::min(60.0f, flag_y_);
            // 落地后翻转到旗杆右侧，准备走向城堡
            state_ = MarioState::WalkingToCastle;
            mario_box_.x = level_map_.GetFlagpoleX() + 3.0f;
            facing_right_ = true;
            vx_ = 36.0f;
            vy_ = 0.0f;
            is_grounded_ = true;
        }
        return;
    }

    // Task 5.3: 向右走向城堡终点 (WalkingToCastle)
    if (state_ == MarioState::WalkingToCastle) {
        mario_box_.x += vx_ * dt;
        anim_timer_ += dt * 8.0f;
        if (anim_timer_ >= 1.0f) {
            anim_timer_ = 0.0f;
            anim_frame_ = (anim_frame_ + 1) % 3;
        }

        // 漫步 22 像素后到达城堡终点，同时平滑跟镜适配窄屏终端
        UpdateCamera(dt);
        if (mario_box_.x >= level_map_.GetFlagpoleX() + 25.0f) {
            vx_ = 0.0f;
            state_ = MarioState::LevelClear;
            time_tally_accum_ = 0.0f;
        }
        return;
    }

    // Task 5.3: 通关倒计时转换为得分 (LevelClear Score Ticking)
    if (state_ == MarioState::LevelClear) {
        if (time_remaining_ > 0.0f) {
            // 快速倒扣折算剩余时间
            float tick = std::min(time_remaining_, dt * 75.0f);
            time_remaining_ -= tick;
            time_tally_accum_ += tick;
            while (time_tally_accum_ >= 1.0f) {
                time_tally_accum_ -= 1.0f;
                score_ += 50; // 每扣 1 秒折算 50 分
            }
        } else {
            time_remaining_ = 0.0f;
            FinalizeStageClear();
        }
        return;
    }

    run_elapsed_sec_ += dt;
    run_elapsed_ms_ = static_cast<uint32_t>(run_elapsed_sec_ * 1000.0f);

    time_remaining_ -= dt;
    if (time_remaining_ <= 0.0f) {
        TriggerDeath();
        return;
    }

    UpdatePlayerPhysics(dt);
    UpdateCamera(dt);
    UpdateEntities(dt);
    CheckEntityCollisions();

    if (state_ == MarioState::Normal) {
        uint8_t flags = static_cast<uint8_t>((facing_right_ ? 1 : 0) | (!is_grounded_ ? 2 : 0));
        ghost_recorder_.RecordSample(run_elapsed_ms_, mario_box_.x, mario_box_.y,
                                     score_, static_cast<uint8_t>(anim_frame_), flags);
    }
}

GameReport MarioGame::GetReport() const {
    GameReport report;
    report.game_id = "mario";
    report.current_score = score_;
    report.high_score = high_score_;
    report.coins_earned = coins_collected_;
    report.is_new_record = is_new_record_;
    return report;
}

// ---------------- 渲染实现 ----------------

void MarioGame::DrawBackground(TerminalCanvas& canvas, int render_offset_y) {
    // 经典超级马里奥湛蓝晴空底色
    canvas.Clear(colors::SkyBlue);

    // 飘逸悠扬白云 (带视差半速滚动)
    const float cloud_xs[] = {30.0f, 110.0f, 220.0f, 360.0f, 500.0f, 680.0f, 850.0f};
    for (float cx_world : cloud_xs) {
        int cx = static_cast<int>(cx_world - camera_x_ * 0.4f);
        int cy = 12 + render_offset_y;
        if (cx >= -20 && cx < canvas_w_ + 20) {
            canvas.FillCircle(cx, cy, 4, colors::White);
            canvas.FillCircle(cx + 5, cy - 2, 5, colors::White);
            canvas.FillCircle(cx + 10, cy, 4, colors::White);
            canvas.FillRect(cx - 1, cy, 13, 4, colors::White);
        }
    }

    // 远景翠绿山峦与矮灌木丛
    const float hill_xs[] = {45.0f, 170.0f, 310.0f, 490.0f, 720.0f};
    int ground_y = 12 * mario_physics::kTileSize + render_offset_y;
    for (float hx_world : hill_xs) {
        int hx = static_cast<int>(hx_world - camera_x_);
        if (hx >= -25 && hx < canvas_w_ + 25) {
            canvas.FillCircle(hx, ground_y - 2, 6, Pixel{0, 140, 40});
            canvas.FillCircle(hx + 7, ground_y - 5, 8, Pixel{0, 160, 50});
            canvas.FillCircle(hx + 14, ground_y - 2, 6, Pixel{0, 140, 40});
        }
    }
}

void MarioGame::DrawLevelTiles(TerminalCanvas& canvas, int render_offset_y) {
    int start_col = std::max(0, static_cast<int>(camera_x_ / mario_physics::kTileSize) - 1);
    int end_col = std::min(level_map_.GetCols() - 1, static_cast<int>((camera_x_ + canvas_w_) / mario_physics::kTileSize) + 1);

    for (int r = 0; r < level_map_.GetRows(); ++r) {
        for (int c = start_col; c <= end_col; ++c) {
            TileType t = level_map_.GetTile(c, r);
            if (t == TileType::Air) continue;

            int x0 = c * mario_physics::kTileSize - static_cast<int>(camera_x_);
            int y0 = r * mario_physics::kTileSize + render_offset_y;

            // Task 5.1: 叠加弹跳砖块垂直偏移
            for (const auto& bb : bouncing_blocks_) {
                if (bb.col == c && bb.row == r && bb.active) {
                    y0 += static_cast<int>(bb.offset_y);
                    break;
                }
            }

            if (x0 + 6 < 0 || x0 >= canvas_w_ || y0 + 6 < 0 || y0 >= canvas_h_) {
                continue;
            }

            switch (t) {
                case TileType::Ground: {
                    canvas.FillRect(x0, y0, 6, 6, colors::GroundBrown);
                    if (r == 12) {
                        canvas.DrawLine(x0, y0, x0 + 5, y0, Pixel{45, 195, 45});
                    }
                    canvas.SetPixel(x0 + 1, y0 + 2, Pixel{90, 50, 20});
                    canvas.SetPixel(x0 + 4, y0 + 4, Pixel{90, 50, 20});
                    break;
                }
                case TileType::Brick: {
                    canvas.FillRect(x0, y0, 6, 6, Pixel{185, 70, 35});
                    canvas.DrawLine(x0, y0 + 2, x0 + 5, y0 + 2, Pixel{60, 20, 10});
                    canvas.DrawLine(x0, y0 + 5, x0 + 5, y0 + 5, Pixel{60, 20, 10});
                    canvas.SetPixel(x0 + 2, y0 + 1, Pixel{60, 20, 10});
                    canvas.SetPixel(x0 + 4, y0 + 4, Pixel{60, 20, 10});
                    break;
                }
                case TileType::Question: {
                    canvas.FillRect(x0, y0, 6, 6, colors::CoinGold);
                    canvas.DrawRect(x0, y0, 6, 6, Pixel{180, 120, 0});
                    canvas.SetPixel(x0 + 2, y0 + 1, colors::White);
                    canvas.SetPixel(x0 + 3, y0 + 1, colors::White);
                    canvas.SetPixel(x0 + 3, y0 + 2, colors::White);
                    canvas.SetPixel(x0 + 2, y0 + 3, colors::White);
                    canvas.SetPixel(x0 + 2, y0 + 4, colors::White);
                    break;
                }
                case TileType::QuestionEmpty: {
                    canvas.FillRect(x0, y0, 6, 6, Pixel{120, 110, 95});
                    canvas.DrawRect(x0, y0, 6, 6, Pixel{60, 55, 50});
                    canvas.SetPixel(x0 + 1, y0 + 1, Pixel{60, 55, 50});
                    canvas.SetPixel(x0 + 4, y0 + 1, Pixel{60, 55, 50});
                    canvas.SetPixel(x0 + 1, y0 + 4, Pixel{60, 55, 50});
                    canvas.SetPixel(x0 + 4, y0 + 4, Pixel{60, 55, 50});
                    break;
                }
                case TileType::PipeTopLeft:
                case TileType::PipeTopRight:
                case TileType::PipeBodyLeft:
                case TileType::PipeBodyRight: {
                    canvas.FillRect(x0, y0, 6, 6, Pixel{0, 168, 0});
                    canvas.DrawLine(x0 + 1, y0, x0 + 1, y0 + 5, Pixel{95, 225, 95});
                    canvas.DrawLine(x0 + 5, y0, x0 + 5, y0 + 5, Pixel{0, 85, 0});
                    break;
                }
                case TileType::Stair: {
                    canvas.FillRect(x0, y0, 6, 6, Pixel{168, 132, 98});
                    canvas.DrawRect(x0, y0, 6, 6, Pixel{90, 65, 45});
                    break;
                }
                case TileType::Flagpole: {
                    // 旗杆本体柱线
                    canvas.DrawLine(x0 + 2, y0, x0 + 2, y0 + 5, colors::LightGray);
                    canvas.DrawLine(x0 + 3, y0, x0 + 3, y0 + 5, colors::White);
                    break;
                }
                case TileType::FlagTop: {
                    canvas.FillCircle(x0 + 2, y0 + 3, 2, colors::CoinGold);
                    break;
                }
                case TileType::Coin: {
                    canvas.FillRect(x0 + 1, y0 + 1, 4, 4, colors::CoinGold);
                    canvas.DrawRect(x0 + 1, y0 + 1, 4, 4, colors::AmberYellow);
                    canvas.SetPixel(x0 + 2, y0 + 2, colors::White);
                    break;
                }
                default:
                    break;
            }
        }
    }

    // 动态绘制终点旗帜 (跟随 flag_y_ 滑落)
    int pole_screen_x = static_cast<int>(level_map_.GetFlagpoleX() - camera_x_);
    int flag_screen_y = static_cast<int>(flag_y_) + render_offset_y;
    if (pole_screen_x >= -10 && pole_screen_x < canvas_w_ + 10) {
        // 绿色三角形通关旗帜
        canvas.DrawLine(pole_screen_x - 5, flag_screen_y, pole_screen_x + 1, flag_screen_y, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 4, flag_screen_y + 1, pole_screen_x + 1, flag_screen_y + 1, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 3, flag_screen_y + 2, pole_screen_x + 1, flag_screen_y + 2, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 1, flag_screen_y + 3, pole_screen_x + 1, flag_screen_y + 3, colors::RetroGreen);
    }
}

void MarioGame::DrawGoombas(TerminalCanvas& canvas, int render_offset_y) {
    for (const auto& g : goombas_) {
        if (!g.is_alive) continue;

        int gx = static_cast<int>(g.box.x - camera_x_);
        int gy = static_cast<int>(g.box.y) + render_offset_y;

        if (gx + 6 < 0 || gx >= canvas_w_ || gy + 5 < 0 || gy >= canvas_h_) {
            continue;
        }

        if (g.is_squished) {
            // 被踩扁压成薄饼状
            canvas.FillRect(gx, gy + 3, 6, 2, Pixel{160, 82, 45});
            canvas.DrawLine(gx + 1, gy + 3, gx + 4, gy + 3, Pixel{220, 180, 130});
            continue;
        }

        // 蘑菇伞盖
        canvas.DrawLine(gx + 1, gy, gx + 4, gy, Pixel{160, 82, 45});
        canvas.DrawLine(gx, gy + 1, gx + 5, gy + 1, Pixel{160, 82, 45});
        // 明眸双目
        canvas.DrawLine(gx, gy + 2, gx + 5, gy + 2, Pixel{160, 82, 45});
        canvas.SetPixel(gx + 1, gy + 2, colors::White);
        canvas.SetPixel(gx + 4, gy + 2, colors::White);
        // 躯干
        canvas.DrawLine(gx + 1, gy + 3, gx + 4, gy + 3, Pixel{220, 180, 130});

        // 两只小脚左右交替迈步动效 (Task 5.2)
        if (g.anim_frame == 0) {
            canvas.SetPixel(gx, gy + 4, Pixel{80, 40, 10});
            canvas.SetPixel(gx + 4, gy + 4, Pixel{80, 40, 10});
        } else {
            canvas.SetPixel(gx + 1, gy + 4, Pixel{80, 40, 10});
            canvas.SetPixel(gx + 5, gy + 4, Pixel{80, 40, 10});
        }
    }
}

void MarioGame::DrawEffects(TerminalCanvas& canvas, int render_offset_y) {
    // 1. 腾空翻转金币渲染 (Task 5.1)
    for (const auto& coin : bouncing_coins_) {
        if (!coin.active) continue;
        int cx = static_cast<int>(coin.x - camera_x_);
        int cy = static_cast<int>(coin.y) + render_offset_y;
        if (cx < -4 || cx >= canvas_w_ || cy < -4 || cy >= canvas_h_) continue;

        if (coin.anim_frame == 0) {
            // 饱满正面金币
            canvas.FillRect(cx, cy, 4, 4, colors::CoinGold);
            canvas.DrawRect(cx, cy, 4, 4, colors::AmberYellow);
            canvas.SetPixel(cx + 1, cy + 1, colors::White);
        } else if (coin.anim_frame == 1) {
            // 倾斜半旋转
            canvas.FillRect(cx + 1, cy, 2, 4, colors::CoinGold);
            canvas.SetPixel(cx + 1, cy + 1, colors::White);
        } else {
            // 极细侧边翻转
            canvas.DrawLine(cx + 1, cy, cx + 1, cy + 3, colors::AmberYellow);
        }
    }

    // 2. 浮空飘字得分渲染
    for (const auto& ft : floating_texts_) {
        if (!ft.active) continue;
        int tx = static_cast<int>(ft.x - camera_x_);
        int ty = static_cast<int>(ft.y) + render_offset_y;
        if (tx >= 0 && tx < canvas_w_ - 20 && ty >= 0 && ty < canvas_h_) {
            canvas.DrawText(tx, ty, ft.text, ft.color);
        }
    }
}

void MarioGame::DrawMario(TerminalCanvas& canvas, int render_offset_y) {
    int sx = static_cast<int>(mario_box_.x - camera_x_);
    int sy = static_cast<int>(mario_box_.y) + render_offset_y;

    if (sx + 5 < 0 || sx >= canvas_w_ || sy + 7 < 0 || sy >= canvas_h_) {
        return;
    }

    const Pixel red = colors::ClassicRed;
    const Pixel peach{255, 204, 153};
    const Pixel brown{110, 55, 15};
    const Pixel blue{30, 90, 200};

    auto Put = [&](int dx, int dy, Pixel color) {
        int px = facing_right_ ? (sx + dx) : (sx + (4 - dx));
        int py = sy + dy;
        if (px >= 0 && px < canvas_w_ && py >= 0 && py < canvas_h_) {
            canvas.SetPixel(px, py, color);
        }
    };

    if (state_ == MarioState::Dead) {
        // 阵亡状态紧闭双眼
        Put(1, 0, red); Put(2, 0, red); Put(3, 0, red);
        Put(1, 1, peach); Put(2, 1, brown); Put(3, 1, peach);
        Put(1, 2, red); Put(2, 2, blue); Put(3, 2, red);
        Put(1, 3, blue); Put(2, 3, blue); Put(3, 3, blue);
        Put(0, 4, brown); Put(4, 4, brown);
        return;
    }

    if (state_ == MarioState::FlagSliding) {
        // 顺杆滑落攀爬身姿
        Put(1, 0, red); Put(2, 0, red); Put(3, 0, red);
        Put(1, 1, red); Put(2, 1, red); Put(3, 1, red); Put(4, 1, red);
        Put(0, 2, brown); Put(1, 2, peach); Put(2, 2, peach); Put(3, 2, colors::Black); Put(4, 2, peach);
        Put(1, 3, brown); Put(2, 3, peach); Put(3, 3, brown);
        Put(2, 4, red); Put(3, 4, blue); Put(4, 4, peach); // 右手扶杆
        Put(2, 5, blue); Put(3, 5, blue);
        Put(1, 6, brown); Put(2, 6, brown);
        return;
    }

    // 5x7 高精像素马里奥
    // Row 0: 红帽子顶
    Put(1, 0, red); Put(2, 0, red); Put(3, 0, red);
    // Row 1: 鸭舌帽檐
    Put(1, 1, red); Put(2, 1, red); Put(3, 1, red); Put(4, 1, red);
    // Row 2: 脸颊与灵动黑目
    Put(0, 2, brown); Put(1, 2, peach); Put(2, 2, peach); Put(3, 2, colors::Black); Put(4, 2, peach);
    // Row 3: 翘须小胡子与鬓角
    Put(0, 3, brown); Put(1, 3, brown); Put(2, 3, peach); Put(3, 3, brown); Put(4, 3, brown);
    // Row 4: 红衬衫与背带裤扣
    Put(1, 4, red); Put(2, 4, blue); Put(3, 4, red);
    // Row 5: 蓝色牛仔背带裤
    Put(1, 5, blue); Put(2, 5, blue); Put(3, 5, blue);

    // Row 6: 步态/腾空鞋履动效
    if (!is_grounded_) {
        // 腾空飞跃姿势
        Put(0, 6, brown); Put(4, 6, brown);
    } else if (anim_frame_ == 0) {
        Put(1, 6, brown); Put(3, 6, brown);
    } else if (anim_frame_ == 1) {
        Put(0, 6, brown); Put(2, 6, brown);
    } else {
        Put(2, 6, brown); Put(4, 6, brown);
    }
}

void MarioGame::DrawGhostMario(TerminalCanvas& canvas, int render_offset_y) {
    GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
    int sx = static_cast<int>(gs.x - camera_x_);
    int sy = static_cast<int>(gs.y) + render_offset_y;
    if (sx < -6 || sx >= canvas_w_ + 6 || sy < -8 || sy >= canvas_h_ + 8) return;

    bool g_right = (gs.flags & 1u) != 0;
    bool g_air = (gs.flags & 2u) != 0;
    Pixel tint = challenge_cfg_.is_external_ghost ? Pixel{80, 235, 255} : Pixel{255, 215, 95};

    auto Put = [&](int dx, int dy) {
        int px = g_right ? (sx + dx) : (sx + (4 - dx));
        int py = sy + dy;
        canvas.BlendPixel(px, py, tint, 48);
    };

    // 5x7 幽灵马里奥半透明剪影
    Put(1, 0); Put(2, 0); Put(3, 0);
    Put(1, 1); Put(2, 1); Put(3, 1); Put(4, 1);
    Put(0, 2); Put(1, 2); Put(2, 2); Put(3, 2); Put(4, 2);
    Put(0, 3); Put(1, 3); Put(2, 3); Put(3, 3); Put(4, 3);
    Put(1, 4); Put(2, 4); Put(3, 4);
    Put(1, 5); Put(2, 5); Put(3, 5);
    if (g_air) {
        Put(0, 6); Put(4, 6);
    } else if (gs.state == 0) {
        Put(1, 6); Put(3, 6);
    } else if (gs.state == 1) {
        Put(0, 6); Put(2, 6);
    } else {
        Put(2, 6); Put(4, 6);
    }
}

void MarioGame::DrawHUD(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const KeyBindings& kb = KeyBindings::Instance();

    // v1.4.0: 顶部 2 终端行半透明深色压暗条，确保白/金色 HUD 与控制指引在蓝天与滚动白云上始终 100% 清晰
    const Pixel hud_tint{14, 22, 40};
    for (int py = 0; py < 4 && py < canvas_h_; ++py) {
        for (int px = 0; px < canvas_w_; ++px) {
            canvas.BlendPixel(px, py, hud_tint, 78);
        }
    }
    if (canvas_h_ > 4) {
        for (int px = 0; px < canvas_w_; ++px) {
            canvas.BlendPixel(px, 4, Pixel{40, 68, 112}, 65);
        }
    }
    canvas.ClearTextRect(0, 0, canvas_w_, 4);

    // 原生清晰矢量文本 HUD 看板（中英双语 + 动态快捷键提示）
    std::ostringstream ss_score;
    ss_score << std::setw(6) << std::setfill('0') << score_;
    std::string hud_score = std::string(TrPick("MARIO  ", "马里奥 ")) + ss_score.str();

    std::string hud_coins = "$ x" + (coins_collected_ < 10 ? std::string("0") : "") + std::to_string(coins_collected_);
    std::string hud_world;
    if (challenge_cfg_.IsDaily()) {
        hud_world = std::string(TrPick("DAILY ", "每日 ")) + challenge_cfg_.seed_key + (sprint_active_ ? " [RUN]" : "");
    } else {
        hud_world = sprint_active_ ? TrPick("WORLD 1-1 [RUN]", "关卡 1-1 [疾跑]") : TrPick("WORLD 1-1", "关卡 1-1");
    }
    std::string hud_time = challenge_cfg_.IsDaily()
        ? (std::string(TrPick("RUN ", "用时 ")) + FormatDurationMs(run_elapsed_ms_))
        : (std::string(TrPick("TIME ", "时间 ")) + std::to_string(std::max(0, static_cast<int>(time_remaining_))));

    canvas.DrawTextRow(2, 0, hud_score, Pixel{238, 244, 255}, hud_tint, true, StyleBold);
    int coin_x = std::max(19, static_cast<int>(canvas_w_ * 0.25f));
    int world_x = std::max(coin_x + 9, static_cast<int>(canvas_w_ * 0.43f));
    int time_x = std::max(world_x + DisplayWidthUtf8(hud_world) + 2,
                          canvas_w_ - DisplayWidthUtf8(hud_time) - 2);
    canvas.DrawTextRow(coin_x, 0, hud_coins, Pixel{252, 216, 108}, hud_tint, true, StyleBold);
    if (world_x + DisplayWidthUtf8(hud_world) < time_x) {
        Pixel world_col = challenge_cfg_.IsDaily() ? Pixel{252, 216, 108}
                        : (sprint_active_ ? Pixel{126, 232, 168} : Pixel{238, 244, 255});
        canvas.DrawTextRow(world_x, 0, hud_world, world_col, hud_tint, true, StyleBold);
    }
    canvas.DrawTextRow(time_x, 0, hud_time, Pixel{248, 200, 104}, hud_tint, true, StyleBold);

    // 第二行精简操控指引 + 实时幽灵身位差
    std::string tip = "[" + kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight) + "] " + TrPick("Run", "移动") +
                      "  [" + kb.GetKeyLabel(ActionId::ActionPrimary) + "] " + TrPick("Jump", "跳跃") +
                      "  [" + kb.GetKeyLabel(ActionId::ActionSecondary) + "] " + TrPick("Sprint", "疾跑") +
                      "  [" + kb.GetKeyLabel(ActionId::ToggleGhost) + "] " + TrPick("Ghost", "幽灵");
    if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        int dx_px = static_cast<int>(std::round(mario_box_.x - gs.x));
        std::string pace = "  | VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 10) + "]: " +
                           (dx_px >= 0 ? "+" : "") + std::to_string(dx_px) + "px";
        canvas.DrawTextRow(2, 1, TruncateUtf8Cols(tip + pace, canvas_w_ - 4),
                           dx_px >= 0 ? Pixel{126, 232, 168} : Pixel{248, 200, 104},
                           hud_tint, true, StyleBold);
    } else {
        canvas.DrawTextRow(2, 1, TruncateUtf8Cols(tip, canvas_w_ - 4),
                           Pixel{188, 208, 236}, hud_tint, true, StyleDim);
    }

    auto drawExportRows = [&](int bx, int start_r, int box_w, int max_r) {
        if (!exported_ghost_path_.empty()) {
            std::string saved_hdr = TruncateUtf8Cols(TrPick("SAVED! Locate file at:", "幽灵已导出！请在此路径查找:"), box_w - 4);
            if (start_r < max_r) {
                canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(saved_hdr)) / 2),
                                   start_r, saved_hdr, theme.accent_success, theme.bg_panel, false, StyleBold);
            }
            auto path_lines = WrapUtf8ByCols(exported_ghost_path_, std::max(16, box_w - 4), 2);
            for (size_t li = 0; li < path_lines.size() && (start_r + 1 + static_cast<int>(li) < max_r); ++li) {
                canvas.DrawTextRow(bx + 2, start_r + 1 + static_cast<int>(li),
                                   path_lines[li], theme.accent_primary, theme.bg_panel, false);
            }
        } else if (export_failed_ && start_r < max_r) {
            std::string err_msg = TruncateUtf8Cols(Tr(TextId::GhostExportFailed), box_w - 4);
            canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(err_msg)) / 2),
                               start_r, err_msg, theme.accent_danger, theme.bg_panel, false, StyleBold);
        }
    };

    int term_rows = canvas.GetTerminalRows();
    // 阵亡结算弹窗（UiKit 圆角模态框）
    if (state_ == MarioState::Dead && is_game_over_) {
        bool show_path = !exported_ghost_path_.empty() || export_failed_;
        int box_w = std::min(show_path ? 70 : 54, canvas_w_ - 4);
        int box_h_rows = show_path ? 10 : 6;
        if (box_h_rows > term_rows - 2) box_h_rows = std::max(5, term_rows - 2);
        int bx = std::max(1, (canvas_w_ - box_w) / 2);
        int top_r = std::max(2, (term_rows - box_h_rows) / 2);

        ui::DrawModal(canvas, bx, top_r, box_w, box_h_rows,
                      theme, theme.accent_danger, Tr(TextId::GameOver), theme.accent_danger, true);

        std::string sc_line = std::string(TrPick("SCORE: ", "最终得分: ")) + std::to_string(score_) +
                              TrPick("  COINS: ", "  金币: ") + std::to_string(coins_collected_);
        canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(sc_line)) / 2), top_r + 2,
                           TruncateUtf8Cols(sc_line, box_w - 4), theme.text_primary, theme.bg_panel, false, StyleBold);
        if (box_h_rows >= 6) {
            ui::DrawDivider(canvas, bx, top_r + 3, box_w, theme.border_subtle, theme.bg_panel, true);
        }
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("RETRY", "重试")},
            {kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT .rghost", "导出幽灵")},
            {"Q", TrPick("QUIT", "退出")}
        };
        ui::DrawKeyHintBar(canvas, bx + 2, top_r + 4, box_w - 4, hints, theme, theme.bg_panel, true);
        if (show_path && box_h_rows >= 9) {
            drawExportRows(bx, top_r + 6, box_w, top_r + box_h_rows - 1);
        }
    } else if (state_ == MarioState::LevelClear && is_game_over_) {
        // 通关大结算面板（UiKit 金色圆角模态框）
        bool show_path = !exported_ghost_path_.empty() || export_failed_;
        int box_w = std::min(show_path ? 70 : 56, canvas_w_ - 4);
        int box_h_rows = show_path ? 11 : 8;
        if (box_h_rows > term_rows - 2) box_h_rows = std::max(6, term_rows - 2);
        int bx = std::max(1, (canvas_w_ - box_w) / 2);
        int top_r = std::max(2, (term_rows - box_h_rows) / 2);

        ui::DrawModal(canvas, bx, top_r, box_w, box_h_rows,
                      theme, theme.accent_gold, Tr(TextId::StageClear), theme.accent_gold, true);

        std::string final_score = std::string(TrPick("SCORE: ", "得分: ")) + std::to_string(score_) +
                                  TrPick("  TIME: ", "  用时: ") + FormatDurationMs(run_elapsed_ms_);
        canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(final_score)) / 2), top_r + 2,
                           TruncateUtf8Cols(final_score, box_w - 4), theme.text_primary, theme.bg_panel, false, StyleBold);

        if (is_new_record_) {
            std::string rec = TruncateUtf8Cols(Tr(TextId::NewRecord), box_w - 4);
            canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(rec)) / 2), top_r + 3,
                               rec, theme.accent_success, theme.bg_panel, false, StyleBold);
        }
        ui::DrawDivider(canvas, bx, top_r + 4, box_w, theme.border_subtle, theme.bg_panel, true);

        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("AGAIN", "再玩")},
            {kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT .rghost", "导出幽灵")},
            {"Q", TrPick("QUIT", "退出")}
        };
        ui::DrawKeyHintBar(canvas, bx + 2, top_r + 5, box_w - 4, hints, theme, theme.bg_panel, true);
        if (show_path && box_h_rows >= 10) {
            drawExportRows(bx, top_r + 7, box_w, top_r + box_h_rows - 1);
        }
    }
}

void MarioGame::Render(TerminalCanvas& canvas) {
    DrawBackground(canvas, render_offset_y_);
    DrawLevelTiles(canvas, render_offset_y_);
    DrawGoombas(canvas, render_offset_y_);
    if (ghost_visible_ && ghost_player_.HasReplay()) {
        DrawGhostMario(canvas, render_offset_y_);
    }
    DrawMario(canvas, render_offset_y_);
    DrawEffects(canvas, render_offset_y_);
    DrawHUD(canvas);
}

} // namespace retro
