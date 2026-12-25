#include "MarioGame.h"
#include "db/LocalDatabase.h"
#include "engine/TerminalDriver.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include "engine/ShopSystem.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cmath>

namespace retro {

namespace {

constexpr uint8_t kGhostFlagFacingRight = 1u << 0;
constexpr uint8_t kGhostFlagAirborne    = 1u << 1;
constexpr uint8_t kGhostFlagScale8x8    = 1u << 2;

int StompScoreForCombo(int combo) {
    if (combo <= 1) return 200;
    if (combo == 2) return 400;
    if (combo == 3) return 800;
    return 1000;
}

int FlagpoleScoreForRatio(float grab_ratio) {
    if (grab_ratio >= 0.80f) return 1000;
    if (grab_ratio >= 0.55f) return 600;
    if (grab_ratio >= 0.30f) return 400;
    return 200;
}

} // namespace

MarioGame::MarioGame() {
    level_map_.LoadDefaultLevel();
}

void MarioGame::Init(int canvas_w, int canvas_h) {
    canvas_w_ = canvas_w;
    canvas_h_ = canvas_h;

    LocalDatabase& db = LocalDatabase::Instance();
    high_score_ = db.GetHighScore("mario");

    Reset();
}

void MarioGame::OnResize(int new_w, int new_h) {
    canvas_w_ = new_w;
    canvas_h_ = new_h;

    // 放缩终端时同步收紧水平与垂直镜头边界：防止 min_camera_x_ > max_cam 或缩窄瞬间穿墙瞬移
    float max_cam = std::max(0.0f, static_cast<float>(level_map_.GetWidthPixels() - canvas_w_));
    max_camera_x_ = std::clamp(max_camera_x_, 0.0f, max_cam);
    float budget = GetBacktrackBudget();
    min_camera_x_ = std::clamp(max_camera_x_ - budget, 0.0f, max_cam);
    if (min_camera_x_ > mario_box_.x) {
        min_camera_x_ = std::max(0.0f, mario_box_.x);
    }
    camera_x_ = std::clamp(camera_x_, min_camera_x_, max_cam);

    SnapVerticalCamera();
}

void MarioGame::OnOverlayClosed() {
    // 覆盖层（设置/说明书/老板键）关闭回到游戏时，锁住跳跃键直到松开并清空短暂移动输入，杜绝按空格关窗触发误跳
    TerminalDriver& driver = TerminalDriver::Instance();
    const KeyBindings& kb = KeyBindings::Instance();
    if (driver.HasRealTimeKeyState()) {
        bool jump_held = kb.IsActionHeld(ActionId::ActionPrimary) || kb.IsActionHeld(ActionId::MoveUp);
        require_jump_release_ = jump_held;
        last_jump_key_state_ = jump_held;
        last_sprint_key_state_ = kb.IsActionHeld(ActionId::ActionSecondary) || kb.IsActionHeld(ActionId::ActionHold);
    } else {
        require_jump_release_ = false;
        last_jump_key_state_ = false;
    }
    pending_tap_dir_ = 0;
    input_left_timer_ = 0.0f;
    input_right_timer_ = 0.0f;
    jump_buffer_timer_ = 0.0f;
}

void MarioGame::SnapVerticalCamera() {
    const float level_h = static_cast<float>(level_map_.GetHeightPixels());
    const float playable_h = static_cast<float>(std::max(16, canvas_h_ - mario_physics::kHudHeightPx));
    if (level_h <= playable_h) {
        camera_y_ = level_h - static_cast<float>(canvas_h_);
        return;
    }

    const float min_cam_y = -static_cast<float>(mario_physics::kHudHeightPx);
    const float max_cam_y = level_h - static_cast<float>(canvas_h_);
    const float top_anchor = static_cast<float>(mario_physics::kHudHeightPx) +
                             std::max(10.0f, playable_h * mario_physics::kCameraTopAnchorRatio);
    const float bottom_anchor = static_cast<float>(mario_physics::kHudHeightPx) +
                                std::max(20.0f, playable_h * mario_physics::kCameraBottomAnchorRatio);

    float desired = max_cam_y;
    if (mario_box_.y - desired < top_anchor) {
        desired = mario_box_.y - top_anchor;
    } else if (mario_box_.Bottom() - desired > bottom_anchor) {
        desired = mario_box_.Bottom() - bottom_anchor;
    }
    camera_y_ = std::clamp(desired, min_cam_y, max_cam_y);
}

void MarioGame::ResetPlayer() {
    mario_box_.x = level_map_.GetPlayerStartX();
    mario_box_.y = level_map_.GetPlayerStartY();
    mario_box_.w = mario_physics::kMarioW;
    mario_box_.h = mario_physics::kMarioH;
    vx_ = 0.0f;
    vy_ = 0.0f;
    prev_mario_bottom_ = mario_box_.Bottom();
    frame_max_fall_vy_ = 0.0f;
    is_grounded_ = true;
    facing_right_ = true;
    is_jump_held_ = false;
    is_paused_ = false;
    entered_castle_ = false;
    state_ = MarioState::Normal;
    death_timer_ = 0.0f;
    flag_y_ = level_map_.GetFlagpoleTopY() + static_cast<float>(mario_physics::kTileSize);
    time_tally_accum_ = 0.0f;
    score_persisted_ = false;
    stomp_combo_ = 0;
    last_flagpole_bonus_ = 0;
    bump_sfx_cooldown_ = 0.0f;
    camera_x_ = 0.0f;
    furthest_x_ = mario_box_.x;
    max_camera_x_ = 0.0f;
    min_camera_x_ = 0.0f;
    jump_hold_elapsed_ = 0.0f;
    input_left_timer_ = 0.0f;
    input_right_timer_ = 0.0f;
    pending_tap_dir_ = 0;
    last_move_dir_ = 0;
    sprint_active_ = false;
    anim_timer_ = 0.0f;
    anim_frame_ = 0;
    coyote_timer_ = 0.0f;
    jump_buffer_timer_ = 0.0f;
    is_new_record_ = false;

    // 若玩家是按住空格重开新局，等待松开空格后再接受新跳跃，杜绝首帧误跳
    TerminalDriver& driver = TerminalDriver::Instance();
    const KeyBindings& kb = KeyBindings::Instance();
    if (driver.HasRealTimeKeyState()) {
        bool jump_held = kb.IsActionHeld(ActionId::ActionPrimary) || kb.IsActionHeld(ActionId::MoveUp);
        require_jump_release_ = jump_held;
        last_jump_key_state_ = jump_held;
        last_sprint_key_state_ = kb.IsActionHeld(ActionId::ActionSecondary) || kb.IsActionHeld(ActionId::ActionHold);
    } else {
        require_jump_release_ = false;
        last_jump_key_state_ = false;
        last_sprint_key_state_ = false;
    }

    SnapVerticalCamera();
}

void MarioGame::ConfigureChallenge(const ChallengeConfig& cfg) {
    challenge_cfg_ = cfg;
    ghost_visible_ = cfg.ghost_enabled;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
}

void MarioGame::SetItemModeEnabled(bool enabled) {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && enabled);
}

void MarioGame::RefreshShopState() {
    item_mode_enabled_ = (!challenge_cfg_.IsDaily() && ShopSystem::Instance().IsItemModeEnabled());
}

void MarioGame::SpawnStarSparkles(float world_x, float world_y, int count) {
    static const Pixel kRainbow[6] = {
        Pixel{255, 80, 80},
        Pixel{255, 168, 45},
        Pixel{255, 240, 75},
        Pixel{80, 240, 125},
        Pixel{75, 225, 255},
        Pixel{220, 115, 255}
    };
    for (int i = 0; i < count; ++i) {
        float angle = (6.2831853f * static_cast<float>(i)) / static_cast<float>(std::max(1, count)) +
                      star_flash_phase_ * 3.0f;
        StarSparkle sp;
        sp.x = world_x + std::cos(angle) * 2.5f;
        sp.y = world_y + std::sin(angle) * 2.5f;
        sp.vx = std::cos(angle) * (24.0f + static_cast<float>(i % 3) * 10.0f);
        sp.vy = std::sin(angle) * (22.0f + static_cast<float>(i % 2) * 10.0f) - 10.0f;
        sp.color = kRainbow[(i + static_cast<int>(star_flash_phase_ * 12.0f)) % 6];
        sp.life = 0.36f + static_cast<float>(i % 3) * 0.07f;
        sp.active = true;
        star_sparkles_.push_back(sp);
    }
}

bool MarioGame::TryUseItem() {
    if (!IsItemModeEnabled() || state_ != MarioState::Normal || is_paused_ || is_game_over_) {
        return false;
    }
    if (star_active_) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    if (!ShopSystem::Instance().ConsumeCharge(ShopItemId::MarioStar)) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        return false;
    }
    used_item_in_run_ = true;
    star_active_ = true;
    star_timer_ = kStarDuration;
    star_flash_phase_ = 0.0f;
    star_trail_timer_ = 0.0f;
    RetroAudio::Instance().Play(SfxId::ItemStar);
    SpawnStarSparkles(mario_box_.x + mario_box_.w * 0.5f, mario_box_.y + mario_box_.h * 0.5f, 10);
    return true;
}

bool MarioGame::SimulateUseItem() {
    return TryUseItem();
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
    used_item_in_run_ = false;
    star_active_ = false;
    star_timer_ = 0.0f;
    star_flash_phase_ = 0.0f;
    star_trail_timer_ = 0.0f;
    if (challenge_cfg_.IsDaily()) {
        item_mode_enabled_ = false;
    }
    run_elapsed_sec_ = 0.0f;
    run_elapsed_ms_ = 0;
    exported_ghost_path_.clear();
    export_failed_ = false;

    // 清空粒子动效
    bouncing_blocks_.clear();
    brick_debris_.clear();
    bouncing_coins_.clear();
    floating_texts_.clear();
    star_sparkles_.clear();

    // 根据地图实体锚点生成巡逻怪
    goombas_.clear();
    for (const auto& spawn : level_map_.GetEntitySpawns()) {
        if (spawn.type == EntityType::Goomba) {
            Goomba g;
            g.box = RectF(spawn.pixel_x, spawn.pixel_y, mario_physics::kGoombaW, mario_physics::kGoombaH);
            g.vx = -mario_physics::kGoombaSpeed;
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
    uint8_t init_flags = static_cast<uint8_t>((facing_right_ ? kGhostFlagFacingRight : 0) | kGhostFlagScale8x8);
    ghost_recorder_.RecordSample(0, mario_box_.x, mario_box_.y, 0, 0, init_flags, true);
}

void MarioGame::ForceAddGoomba(float x, float y, float vx) {
    Goomba g;
    g.box = RectF(x, y, mario_physics::kGoombaW, mario_physics::kGoombaH);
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
    if (direction > 0.0f) {
        facing_right_ = true;
        input_right_timer_ = 0.035f;
        input_left_timer_ = 0.0f;
        if (is_grounded_ && vx_ >= 0.0f && vx_ < mario_physics::kTapStartSpeed) {
            vx_ = mario_physics::kTapStartSpeed;
        }
    } else if (direction < 0.0f) {
        facing_right_ = false;
        input_left_timer_ = 0.035f;
        input_right_timer_ = 0.0f;
        if (is_grounded_ && vx_ <= 0.0f && vx_ > -mario_physics::kTapStartSpeed) {
            vx_ = -mario_physics::kTapStartSpeed;
        }
    } else {
        input_left_timer_ = 0.0f;
        input_right_timer_ = 0.0f;
        pending_tap_dir_ = 0;
        vx_ = 0.0f;
    }
}

void MarioGame::SimulateLightTap(float direction) {
    if (direction > 0.0f) {
        pending_tap_dir_ = 1;
    } else if (direction < 0.0f) {
        pending_tap_dir_ = -1;
    } else {
        pending_tap_dir_ = 0;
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
        vy_ *= mario_physics::kJumpCutoffFactor;
    }
}

void MarioGame::ForceSetPosition(float x, float y) {
    mario_box_.x = x;
    mario_box_.y = y;
    prev_mario_bottom_ = mario_box_.Bottom();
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

    // 暂停菜单控制 (补齐 ActionId::Pause)
    if (is_paused_) {
        if (kb.Matches(key, ActionId::Pause) || key == KeyCode::Enter) {
            is_paused_ = false;
            OnOverlayClosed();
            RetroAudio::Instance().Play(SfxId::MenuMove);
        } else if (kb.Matches(key, ActionId::Restart)) {
            Reset();
        } else if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
            should_exit_ = true;
        }
        return;
    }

    if (state_ == MarioState::Normal && kb.Matches(key, ActionId::Pause)) {
        is_paused_ = true;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }

    if (kb.Matches(key, ActionId::ToggleGhost)) {
        ghost_visible_ = !ghost_visible_;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }

    if (state_ == MarioState::Normal && kb.Matches(key, ActionId::UseItem)) {
        TryUseItem();
        return;
    }

    if (state_ == MarioState::FlagSliding || state_ == MarioState::WalkingToCastle ||
        state_ == MarioState::LevelClear) {
        if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
            should_exit_ = true;
        }
        return;
    }

    TerminalDriver& driver = TerminalDriver::Instance();
    if (key == KeyCode::KeyQ || key == KeyCode::Escape) {
        should_exit_ = true;
    } else if (kb.Matches(key, ActionId::MoveRight)) {
        if (driver.HasRealTimeKeyState()) {
            // Windows 实时键态模式下绝不注入 0.16s 黏滞计时与 +30 瞬时突速，仅记录超短单次轻点脉冲
            if (last_move_dir_ <= 0) {
                pending_tap_dir_ = 1;
            }
        } else {
            facing_right_ = true;
            input_right_timer_ = mario_physics::kPosixTapHoldSec;
            input_left_timer_ = 0.0f;
            if (is_grounded_ && vx_ >= 0.0f && vx_ < mario_physics::kTapStartSpeed) {
                vx_ = mario_physics::kTapStartSpeed;
            }
        }
    } else if (kb.Matches(key, ActionId::MoveLeft)) {
        if (driver.HasRealTimeKeyState()) {
            if (last_move_dir_ >= 0) {
                pending_tap_dir_ = -1;
            }
        } else {
            facing_right_ = false;
            input_left_timer_ = mario_physics::kPosixTapHoldSec;
            input_right_timer_ = 0.0f;
            if (is_grounded_ && vx_ <= 0.0f && vx_ > -mario_physics::kTapStartSpeed) {
                vx_ = -mario_physics::kTapStartSpeed;
            }
        }
    } else if (kb.Matches(key, ActionId::ActionPrimary) || kb.Matches(key, ActionId::MoveUp)) {
        if (!require_jump_release_ && (!driver.HasRealTimeKeyState() || !last_jump_key_state_)) {
            SimulateJump();
        }
    } else if (kb.Matches(key, ActionId::ActionSecondary) || kb.Matches(key, ActionId::ActionHold)) {
        if (!driver.HasRealTimeKeyState()) {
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
    ft.life = 0.65f;
    ft.active = true;
    floating_texts_.push_back(ft);
}

void MarioGame::SpawnBrickDebris(int col, int row) {
    const float ts = static_cast<float>(mario_physics::kTileSize);
    const float bx = static_cast<float>(col) * ts;
    const float by = static_cast<float>(row) * ts;
    const float vxs[4] = {-42.0f, -18.0f, 18.0f, 42.0f};
    const float vys[4] = {-95.0f, -128.0f, -128.0f, -95.0f};
    const float oxs[4] = {0.0f, 1.0f, 4.0f, 5.0f};
    const float oys[4] = {4.0f, 0.0f, 0.0f, 4.0f};

    for (int i = 0; i < 4; ++i) {
        BrickDebris d;
        d.x = bx + oxs[i];
        d.y = by + oys[i];
        d.vx = vxs[i];
        d.vy = vys[i];
        d.life = 0.65f;
        d.active = true;
        brick_debris_.push_back(d);
    }
}

void MarioGame::BumpGoombasOnTile(int col, int row) {
    RectF tile_rect = level_map_.GetTileRect(col, row);
    for (auto& g : goombas_) {
        if (!g.is_alive || g.is_squished) continue;
        bool horiz_overlap = g.box.Right() > tile_rect.Left() + 0.5f &&
                             g.box.Left() < tile_rect.Right() - 0.5f;
        bool standing_on_top = std::abs(g.box.Bottom() - tile_rect.Top()) <= 2.5f;
        if (horiz_overlap && standing_on_top) {
            g.is_squished = true;
            g.squish_timer = 0.35f;
            score_ += 200;
            RetroAudio::Instance().Play(SfxId::Stomp);
            AddFloatingText(g.box.x, g.box.Top() - 5.0f, "+200", colors::CoinGold);
        }
    }
}

void MarioGame::OnHeadHitTile(int col, int row) {
    TileType tile = level_map_.GetTile(col, row);
    const float ts = static_cast<float>(mario_physics::kTileSize);

    // 仅互动砖块 (Question / Brick / BrickCracked) 触发弹跳与计分；空箱/阶梯/水管不弹跳、不刷分
    if (tile != TileType::Question && tile != TileType::Brick && tile != TileType::BrickCracked) {
        if (bump_sfx_cooldown_ <= 0.0f) {
            RetroAudio::Instance().Play(SfxId::BrickBump);
            bump_sfx_cooldown_ = 0.12f;
        }
        return;
    }

    auto triggerBounce = [&](TileType display_type) {
        for (auto& b : bouncing_blocks_) {
            if (b.col == col && b.row == row && b.active) {
                b.type = display_type;
                b.offset_y = 0.0f;
                b.vy = -44.0f;
                return;
            }
        }
        BouncingBlock bb;
        bb.col = col;
        bb.row = row;
        bb.type = display_type;
        bb.offset_y = 0.0f;
        bb.vy = -44.0f;
        bb.active = true;
        bouncing_blocks_.push_back(bb);
    };

    if (tile == TileType::Question) {
        // 问号箱仅首次有效：立即转为已开启空铁箱，跃出金币 +200
        level_map_.SetTile(col, row, TileType::QuestionEmpty);
        triggerBounce(TileType::QuestionEmpty);
        BumpGoombasOnTile(col, row);

        coins_collected_++;
        score_ += mario_physics::kScoreCoin;
        RetroAudio::Instance().Play(SfxId::Coin);

        BouncingCoin coin;
        coin.x = static_cast<float>(col) * ts + 1.0f;
        coin.y = static_cast<float>(row) * ts - 6.0f;
        coin.vy = -96.0f;
        coin.life = 0.44f;
        coin.anim_frame = 0;
        coin.active = true;
        bouncing_coins_.push_back(coin);

        AddFloatingText(static_cast<float>(col) * ts - 2.0f,
                        static_cast<float>(row) * ts - 8.0f,
                        "+200", colors::CoinGold);
    } else if (tile == TileType::Brick) {
        // 普通红砖 1 级 -> 2 级裂纹 (+30)
        level_map_.SetTile(col, row, TileType::BrickCracked);
        triggerBounce(TileType::BrickCracked);
        BumpGoombasOnTile(col, row);

        score_ += mario_physics::kScoreBrickCrack;
        RetroAudio::Instance().Play(SfxId::BrickBump);
        AddFloatingText(static_cast<float>(col) * ts,
                        static_cast<float>(row) * ts - 6.0f,
                        "+30", colors::White);
    } else if (tile == TileType::BrickCracked) {
        // 普通红砖 2 级 -> 击碎消失 (+20，单砖严格封顶 50 分，绝无刷分漏洞)
        level_map_.SetTile(col, row, TileType::Air);
        for (auto& b : bouncing_blocks_) {
            if (b.col == col && b.row == row) {
                b.active = false;
            }
        }
        BumpGoombasOnTile(col, row);
        SpawnBrickDebris(col, row);
        TerminalCanvas::RequestGlobalShake(1, 0.08f);

        score_ += mario_physics::kScoreBrickBreak;
        RetroAudio::Instance().Play(SfxId::Stomp);
        AddFloatingText(static_cast<float>(col) * ts,
                        static_cast<float>(row) * ts - 6.0f,
                        "+20", colors::AmberYellow);
    }
}

void MarioGame::UpdateEffects(float dt) {
    if (bump_sfx_cooldown_ > 0.0f) {
        bump_sfx_cooldown_ = std::max(0.0f, bump_sfx_cooldown_ - dt);
    }

    // 1. 砖块上弹与回落物理模拟
    for (auto& b : bouncing_blocks_) {
        if (!b.active) continue;
        b.offset_y += b.vy * dt;
        b.vy += 380.0f * dt;
        if (b.offset_y >= 0.0f) {
            b.offset_y = 0.0f;
            b.active = false;
        }
    }
    bouncing_blocks_.erase(
        std::remove_if(bouncing_blocks_.begin(), bouncing_blocks_.end(),
                       [](const BouncingBlock& b) { return !b.active; }),
        bouncing_blocks_.end());

    // 2. 破砖飞溅碎片物理模拟
    for (auto& d : brick_debris_) {
        if (!d.active) continue;
        d.x += d.vx * dt;
        d.y += d.vy * dt;
        d.vy += 360.0f * dt;
        d.life -= dt;
        if (d.life <= 0.0f) {
            d.active = false;
        }
    }
    brick_debris_.erase(
        std::remove_if(brick_debris_.begin(), brick_debris_.end(),
                       [](const BrickDebris& d) { return !d.active; }),
        brick_debris_.end());

    // 3. 金币腾空翻转物理模拟
    for (auto& coin : bouncing_coins_) {
        if (!coin.active) continue;
        coin.y += coin.vy * dt;
        coin.vy += 320.0f * dt;
        coin.life -= dt;
        coin.anim_frame = static_cast<int>((0.44f - coin.life) * 18.0f) % 3;
        if (coin.life <= 0.0f) {
            coin.active = false;
        }
    }
    bouncing_coins_.erase(
        std::remove_if(bouncing_coins_.begin(), bouncing_coins_.end(),
                       [](const BouncingCoin& c) { return !c.active; }),
        bouncing_coins_.end());

    // 4. 浮空飘字效果
    for (auto& ft : floating_texts_) {
        if (!ft.active) continue;
        ft.y -= 16.0f * dt;
        ft.life -= dt;
        if (ft.life <= 0.0f) {
            ft.active = false;
        }
    }
    floating_texts_.erase(
        std::remove_if(floating_texts_.begin(), floating_texts_.end(),
                       [](const FloatingText& ft) { return !ft.active; }),
        floating_texts_.end());

    // 5. 无敌星彩虹星尘粒子
    for (auto& sp : star_sparkles_) {
        if (!sp.active) continue;
        sp.x += sp.vx * dt;
        sp.y += sp.vy * dt;
        sp.vy += 45.0f * dt;
        sp.life -= dt;
        if (sp.life <= 0.0f) {
            sp.active = false;
        }
    }
    star_sparkles_.erase(
        std::remove_if(star_sparkles_.begin(), star_sparkles_.end(),
                       [](const StarSparkle& sp) { return !sp.active; }),
        star_sparkles_.end());
}

void MarioGame::FinalizeGhostAndDaily(bool cleared, float final_x, float final_y) {
    if (!ghost_recorder_.IsActive()) return;
    uint8_t flags = static_cast<uint8_t>((facing_right_ ? kGhostFlagFacingRight : 0) | kGhostFlagScale8x8);
    last_recorded_ghost_ = ghost_recorder_.Finish(
        run_elapsed_ms_, final_x, final_y, score_,
        static_cast<uint8_t>(anim_frame_), flags, cleared);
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
    score_ += mario_physics::kScoreStageClearBonus;
    LocalDatabase& db = LocalDatabase::Instance();
    if (used_item_in_run_) {
        // 道具局严格隔离排位、最高分与 PB 幽灵；本局赚取金币照常入钱包
        is_new_record_ = false;
        db.RecordAssistedRun("mario", coins_collected_);
        has_last_ghost_ = false;
        score_persisted_ = true;
        is_game_over_ = true;
        return;
    }
    if (score_ > 0 && score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }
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
    star_active_ = false;
    star_timer_ = 0.0f;
    death_timer_ = 2.0f;
    vy_ = -140.0f;
    vx_ = 0.0f;
    stomp_combo_ = 0;
    RetroAudio::Instance().Play(SfxId::GameOver);

    LocalDatabase& db = LocalDatabase::Instance();
    if (used_item_in_run_) {
        is_new_record_ = false;
        db.RecordAssistedRun("mario", coins_collected_);
        has_last_ghost_ = false;
        return;
    }

    if (score_ > 0 && score_ > high_score_) {
        high_score_ = score_;
        is_new_record_ = true;
    }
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

    const float pole_top = level_map_.GetFlagpoleTopY();
    const float pole_base = level_map_.GetFlagpoleBaseY();
    const float pole_span = std::max(1.0f, pole_base - pole_top);
    const float grab_ratio = std::clamp((pole_base - mario_box_.Bottom()) / pole_span, 0.0f, 1.0f);
    const int bonus = FlagpoleScoreForRatio(grab_ratio);

    state_ = MarioState::FlagSliding;
    star_active_ = false;
    star_timer_ = 0.0f;
    mario_box_.x = level_map_.GetFlagpoleX() - mario_box_.w + 2.0f;
    // 确保马里奥不低于底座顶部起始滑落
    const float slide_end_y = pole_base - mario_box_.h;
    if (mario_box_.y > slide_end_y) {
        mario_box_.y = slide_end_y;
    }
    vx_ = 0.0f;
    vy_ = 58.0f;
    flag_y_ = pole_top + static_cast<float>(mario_physics::kTileSize);
    last_flagpole_bonus_ = bonus;
    score_ += bonus;
    stomp_combo_ = 0;
    RetroAudio::Instance().Play(SfxId::StageClear);
    Pixel bonus_col = (bonus >= 600) ? colors::CoinGold : ((bonus >= 400) ? colors::AmberYellow : colors::White);
    AddFloatingText(mario_box_.x - 2.0f, mario_box_.y - 6.0f, "+" + std::to_string(bonus), bonus_col);
}

void MarioGame::ForceTriggerFlagpoleHit() {
    TriggerFlagpoleHit();
}

void MarioGame::ForceFinishTimeTally() {
    float total_rem = time_remaining_ + time_tally_accum_;
    if (total_rem > 0.0f) {
        int bonus = static_cast<int>(total_rem) * mario_physics::kScoreTimePerSec;
        score_ += bonus;
        time_remaining_ = 0.0f;
        time_tally_accum_ = 0.0f;
    }
    state_ = MarioState::LevelClear;
    FinalizeStageClear();
}

void MarioGame::UpdatePlayerPhysicsSubstep(float dt, int active_move_dir) {
    const float max_speed = sprint_active_ ? mario_physics::kMaxSprintSpeed : mario_physics::kMaxWalkSpeed;

    // 1. 水平加速度、反向高牵引急刹与高地面摩擦阻尼
    if (active_move_dir > 0) {
        facing_right_ = true;
        if (vx_ < 0.0f) {
            float decel = is_grounded_ ? mario_physics::kTurnDecel : (mario_physics::kAirAccel * 1.4f);
            vx_ = std::min(max_speed, vx_ + decel * dt);
        } else {
            float accel = is_grounded_ ? mario_physics::kRunAccel : mario_physics::kAirAccel;
            vx_ = std::min(max_speed, vx_ + accel * dt);
        }
    } else if (active_move_dir < 0) {
        facing_right_ = false;
        if (vx_ > 0.0f) {
            float decel = is_grounded_ ? mario_physics::kTurnDecel : (mario_physics::kAirAccel * 1.4f);
            vx_ = std::max(-max_speed, vx_ - decel * dt);
        } else {
            float accel = is_grounded_ ? mario_physics::kRunAccel : mario_physics::kAirAccel;
            vx_ = std::max(-max_speed, vx_ - accel * dt);
        }
    } else {
        float friction = is_grounded_ ? mario_physics::kFriction : mario_physics::kAirFriction;
        if (vx_ > 0.0f) {
            vx_ = std::max(0.0f, vx_ - friction * dt);
        } else if (vx_ < 0.0f) {
            vx_ = std::min(0.0f, vx_ + friction * dt);
        }
    }

    // 2. 分离轴 AABB - X 轴位移与带空位校验的台阶防卡角吸附 (Ledge Step Assist)
    float move_x = vx_ * dt;
    mario_box_.x += move_x;

    // 弹性左界与地图右界保护
    if (mario_box_.x < min_camera_x_) {
        mario_box_.x = min_camera_x_;
        if (vx_ < 0.0f) vx_ = 0.0f;
    }
    const float level_max_x = static_cast<float>(level_map_.GetWidthPixels()) - mario_box_.w;
    if (mario_box_.x > level_max_x) {
        mario_box_.x = level_max_x;
        if (vx_ > 0.0f) vx_ = 0.0f;
    }

    auto solid_tiles = level_map_.GetSurroundingSolidTiles(mario_box_);
    for (const auto& tile : solid_tiles) {
        if (!mario_box_.Intersects(tile)) continue;

        // 台阶/水管上沿微小挂角吸附：先严格验证吸附后的整副碰撞盒无任何实心块重叠，杜绝穿墙/卡进高管
        float foot_overlap = mario_box_.Bottom() - tile.Top();
        if (foot_overlap > 0.0f && foot_overlap <= mario_physics::kLedgeStepAssist && vy_ >= -40.0f) {
            RectF stepped_box(mario_box_.x, tile.Top() - mario_box_.h, mario_box_.w, mario_box_.h);
            if (!level_map_.IntersectsAnySolid(stepped_box)) {
                mario_box_.y = stepped_box.y;
                if (vy_ > 0.0f) vy_ = 0.0f;
                is_grounded_ = true;
                continue;
            }
        }

        if (move_x > 0.0f) {
            mario_box_.x = tile.Left() - mario_box_.w;
            vx_ = 0.0f;
        } else if (move_x < 0.0f) {
            mario_box_.x = tile.Right();
            vx_ = 0.0f;
        }
    }

    // 3. 分离轴 AABB - Y 轴双段可变重力、落地与中心优先顶砖判定
    float active_gravity = (vy_ < 0.0f && !is_jump_held_)
        ? mario_physics::kJumpReleaseGravity
        : mario_physics::kGravity;
    vy_ += active_gravity * dt;
    if (vy_ > mario_physics::kMaxFallSpeed) {
        vy_ = mario_physics::kMaxFallSpeed;
    }

    float move_y = vy_ * dt;
    if (vy_ > frame_max_fall_vy_) {
        frame_max_fall_vy_ = vy_;
    }
    mario_box_.y += move_y;
    is_grounded_ = false;

    solid_tiles = level_map_.GetSurroundingSolidTiles(mario_box_);
    if (move_y >= 0.0f) {
        for (const auto& tile : solid_tiles) {
            if (mario_box_.Intersects(tile)) {
                mario_box_.y = tile.Top() - mario_box_.h;
                vy_ = 0.0f;
                is_grounded_ = true;
                is_jump_held_ = false;
            }
        }
    } else {
        // 向上顶撞：先收集全部相交顶块，安全校验单侧角滑入，再按头顶水平中心优先选择最贴近的一块
        std::vector<RectF> ceiling_hits;
        for (const auto& tile : solid_tiles) {
            if (mario_box_.Intersects(tile)) {
                ceiling_hits.push_back(tile);
            }
        }
        if (!ceiling_hits.empty()) {
            bool corner_nudged = false;
            if (ceiling_hits.size() == 1) {
                const RectF& tile = ceiling_hits[0];
                float left_overlap = mario_box_.Right() - tile.Left();
                float right_overlap = tile.Right() - mario_box_.Left();
                if (left_overlap > 0.0f && left_overlap <= mario_physics::kCeilingCornerNudge && vx_ <= 5.0f) {
                    RectF nudged(tile.Left() - mario_box_.w, mario_box_.y, mario_box_.w, mario_box_.h);
                    if (nudged.x >= min_camera_x_ && !level_map_.IntersectsAnySolid(nudged)) {
                        mario_box_.x = nudged.x;
                        corner_nudged = true;
                    }
                } else if (right_overlap > 0.0f && right_overlap <= mario_physics::kCeilingCornerNudge && vx_ >= -5.0f) {
                    RectF nudged(tile.Right(), mario_box_.y, mario_box_.w, mario_box_.h);
                    if (nudged.x <= level_max_x && !level_map_.IntersectsAnySolid(nudged)) {
                        mario_box_.x = nudged.x;
                        corner_nudged = true;
                    }
                }
            }

            if (!corner_nudged) {
                float mario_cx = mario_box_.x + mario_box_.w * 0.5f;
                const RectF* best = &ceiling_hits[0];
                float best_dist = std::abs((best->x + best->w * 0.5f) - mario_cx);
                for (size_t i = 1; i < ceiling_hits.size(); ++i) {
                    float d = std::abs((ceiling_hits[i].x + ceiling_hits[i].w * 0.5f) - mario_cx);
                    if (d < best_dist) {
                        best_dist = d;
                        best = &ceiling_hits[i];
                    }
                }
                mario_box_.y = best->Bottom();
                vy_ = 0.0f;
                int hit_col = static_cast<int>(std::floor((best->x + 1.0f) / mario_physics::kTileSize));
                int hit_row = static_cast<int>(std::floor((best->y + 1.0f) / mario_physics::kTileSize));
                OnHeadHitTile(hit_col, hit_row);
            }
        }
    }

    // 4. 金币精确 AABB 拾取判定 (杜绝贴边整除隔空拾取)
    const float ts = static_cast<float>(mario_physics::kTileSize);
    int min_c = std::max(0, static_cast<int>(std::floor(mario_box_.Left() / ts)));
    int max_c = std::min(level_map_.GetCols() - 1, static_cast<int>(std::floor((mario_box_.Right() - 0.001f) / ts)));
    int min_r = std::max(0, static_cast<int>(std::floor(mario_box_.Top() / ts)));
    int max_r = std::min(level_map_.GetRows() - 1, static_cast<int>(std::floor((mario_box_.Bottom() - 0.001f) / ts)));

    for (int r = min_r; r <= max_r; ++r) {
        for (int c = min_c; c <= max_c; ++c) {
            if (level_map_.GetTile(c, r) == TileType::Coin &&
                mario_box_.Intersects(level_map_.GetTileRect(c, r))) {
                level_map_.SetTile(c, r, TileType::Air);
                coins_collected_++;
                score_ += mario_physics::kScoreCoin;
                RetroAudio::Instance().Play(SfxId::Coin);
                AddFloatingText(static_cast<float>(c) * ts,
                                static_cast<float>(r) * ts - 5.0f,
                                "+200", colors::CoinGold);
            }
        }
    }

    // 5. 跌入深渊或触碰终点旗杆检测
    if (mario_box_.y > static_cast<float>(level_map_.GetHeightPixels()) + 12.0f) {
        TriggerDeath();
    } else if (mario_box_.Right() >= level_map_.GetFlagpoleX() + 2.0f &&
               mario_box_.Bottom() <= level_map_.GetGroundTopY() + 2.0f) {
        TriggerFlagpoleHit();
    }
}

void MarioGame::UpdatePlayerPhysics(float dt) {
    TerminalDriver& driver = TerminalDriver::Instance();
    int active_move_dir = 0;

    // 1. 实时键态采样与精准轻点微移判定
    if (driver.HasRealTimeKeyState()) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool key_right = kb.IsActionHeld(ActionId::MoveRight);
        bool key_left = kb.IsActionHeld(ActionId::MoveLeft);
        bool key_jump = kb.IsActionHeld(ActionId::ActionPrimary) || kb.IsActionHeld(ActionId::MoveUp);
        bool key_sprint = kb.IsActionHeld(ActionId::ActionSecondary) || kb.IsActionHeld(ActionId::ActionHold);

        if (key_sprint && !last_sprint_key_state_) {
            sprint_active_ = !sprint_active_;
        }
        last_sprint_key_state_ = key_sprint;

        if (key_right && !key_left) {
            active_move_dir = 1;
            facing_right_ = true;
            pending_tap_dir_ = 0;
            if (is_grounded_ && last_move_dir_ == 0 && vx_ >= 0.0f && vx_ < mario_physics::kTapStartSpeed) {
                vx_ = mario_physics::kTapStartSpeed;
            }
        } else if (key_left && !key_right) {
            active_move_dir = -1;
            facing_right_ = false;
            pending_tap_dir_ = 0;
            if (is_grounded_ && last_move_dir_ == 0 && vx_ <= 0.0f && vx_ > -mario_physics::kTapStartSpeed) {
                vx_ = -mario_physics::kTapStartSpeed;
            }
        } else if (pending_tap_dir_ != 0) {
            // 超短单帧轻点脉冲：给出精确微移初速后立即释放给高摩擦力刹停 (~2.4px = 0.30 格)
            int dir = pending_tap_dir_;
            pending_tap_dir_ = 0;
            facing_right_ = (dir > 0);
            if (is_grounded_) {
                vx_ = static_cast<float>(dir) * mario_physics::kMicroTapSpeed;
            } else {
                const float max_s = sprint_active_ ? mario_physics::kMaxSprintSpeed : mario_physics::kMaxWalkSpeed;
                vx_ = std::clamp(vx_ + static_cast<float>(dir) * 20.0f, -max_s, max_s);
            }
        }
        last_move_dir_ = active_move_dir;

        // 跳跃键边沿判定与防串键松开锁
        if (require_jump_release_) {
            if (!key_jump) {
                require_jump_release_ = false;
            }
        } else {
            if (key_jump && !last_jump_key_state_ && (is_grounded_ || vy_ > 0.0f || !is_jump_held_)) {
                jump_buffer_timer_ = mario_physics::kJumpBufferTime;
            }
            if (!key_jump && is_jump_held_ && jump_hold_elapsed_ >= mario_physics::kMinJumpHoldTime) {
                SimulateJumpRelease();
            }
        }
        last_jump_key_state_ = key_jump;
    } else {
        // POSIX / 无头仿真路径
        if (pending_tap_dir_ != 0) {
            int dir = pending_tap_dir_;
            pending_tap_dir_ = 0;
            facing_right_ = (dir > 0);
            if (is_grounded_) {
                vx_ = static_cast<float>(dir) * mario_physics::kMicroTapSpeed;
            } else {
                const float max_s = sprint_active_ ? mario_physics::kMaxSprintSpeed : mario_physics::kMaxWalkSpeed;
                vx_ = std::clamp(vx_ + static_cast<float>(dir) * 20.0f, -max_s, max_s);
            }
        } else if (input_right_timer_ > 0.0f) {
            input_right_timer_ = std::max(0.0f, input_right_timer_ - dt);
            active_move_dir = 1;
        } else if (input_left_timer_ > 0.0f) {
            input_left_timer_ = std::max(0.0f, input_left_timer_ - dt);
            active_move_dir = -1;
        }
    }

    if (is_jump_held_ && vy_ < 0.0f) {
        jump_hold_elapsed_ += dt;
    }

    // 2. 土狼时间 (Coyote Time) 与预跳跃缓冲 (Jump Buffering)
    if (is_grounded_) {
        coyote_timer_ = mario_physics::kCoyoteTime;
    } else if (coyote_timer_ > 0.0f) {
        coyote_timer_ = std::max(0.0f, coyote_timer_ - dt);
    }

    if (jump_buffer_timer_ > 0.0f) {
        jump_buffer_timer_ = std::max(0.0f, jump_buffer_timer_ - dt);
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

    // 3. 记录移动前足底坐标与本帧最大下落速度（供踩怪防穿模与同帧落地防误杀），并对大 dt 自动子步拆分
    prev_mario_bottom_ = mario_box_.Bottom();
    frame_max_fall_vy_ = std::max(0.0f, vy_);
    int substeps = (dt > mario_physics::kMaxPhysicsSubStep) ? 2 : 1;
    float sub_dt = dt / static_cast<float>(substeps);
    for (int s = 0; s < substeps; ++s) {
        UpdatePlayerPhysicsSubstep(sub_dt, active_move_dir);
        if (state_ != MarioState::Normal) break;
    }

    // 4. 步态动画计时器更新
    if (is_grounded_ && std::abs(vx_) > 3.0f) {
        anim_timer_ += dt * (std::abs(vx_) * 0.18f);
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
    float max_budget = std::max(128.0f, static_cast<float>(canvas_w_) * mario_physics::kCameraBacktrackCapRatio);
    return std::clamp(
        mario_physics::kCameraBacktrackBase + mario_physics::kCameraBacktrackSlope * forward_dist,
        mario_physics::kCameraBacktrackBase,
        max_budget);
}

void MarioGame::UpdateCamera(float dt) {
    // 1. 水平弹性有限回头摄像机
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

    float desired_cam = camera_x_;
    if (mario_box_.x - camera_x_ > right_anchor) {
        desired_cam = mario_box_.x - right_anchor;
    } else if (mario_box_.x - camera_x_ < left_anchor) {
        desired_cam = mario_box_.x - left_anchor;
    }
    desired_cam = std::clamp(desired_cam, min_camera_x_, max_cam);

    float stiffness = (desired_cam >= camera_x_) ? 16.0f : 10.0f;
    float blend = 1.0f - std::exp(-stiffness * std::max(dt, 0.001f));
    camera_x_ += (desired_cam - camera_x_) * blend;
    if (std::abs(desired_cam - camera_x_) < 0.05f) {
        camera_x_ = desired_cam;
    }

    if (mario_box_.x < camera_x_) {
        camera_x_ = std::max(min_camera_x_, mario_box_.x);
    }
    camera_x_ = std::clamp(camera_x_, min_camera_x_, max_cam);

    // 2. 平滑垂直跟镜：大终端稳贴底，30 行等低矮终端上台阶/高跳自动柔和上移防裁顶
    const float level_h = static_cast<float>(level_map_.GetHeightPixels());
    const float playable_h = static_cast<float>(std::max(16, canvas_h_ - mario_physics::kHudHeightPx));
    if (level_h <= playable_h) {
        camera_y_ = level_h - static_cast<float>(canvas_h_);
    } else {
        const float min_cam_y = -static_cast<float>(mario_physics::kHudHeightPx);
        const float max_cam_y = level_h - static_cast<float>(canvas_h_);
        const float top_anchor = static_cast<float>(mario_physics::kHudHeightPx) +
                                 std::max(10.0f, playable_h * mario_physics::kCameraTopAnchorRatio);
        const float bottom_anchor = static_cast<float>(mario_physics::kHudHeightPx) +
                                    std::max(20.0f, playable_h * mario_physics::kCameraBottomAnchorRatio);

        float desired_y = camera_y_;
        if (mario_box_.y - camera_y_ < top_anchor) {
            desired_y = mario_box_.y - top_anchor;
        } else if (mario_box_.Bottom() - camera_y_ > bottom_anchor) {
            desired_y = mario_box_.Bottom() - bottom_anchor;
        } else if (is_grounded_ && mario_box_.Bottom() >= level_map_.GetGroundTopY() - 2.0f) {
            // 回到主地面时柔和归位，保持地面贴底的开阔主视野
            desired_y = max_cam_y;
        }
        desired_y = std::clamp(desired_y, min_cam_y, max_cam_y);
        float y_blend = 1.0f - std::exp(-10.0f * std::max(dt, 0.001f));
        camera_y_ += (desired_y - camera_y_) * y_blend;
        if (std::abs(desired_y - camera_y_) < 0.05f) {
            camera_y_ = desired_y;
        }
        camera_y_ = std::clamp(camera_y_, min_cam_y, max_cam_y);
    }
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

        // 实体激活距离：仅在摄像机视口附近激活巡逻
        if (g.box.Right() < camera_x_ - 40.0f || g.box.Left() > camera_x_ + static_cast<float>(canvas_w_) + 64.0f) {
            continue;
        }

        // 1. 水平巡逻与遇阻/越界掉头
        float move_x = g.vx * dt;
        g.box.x += move_x;

        if (g.box.x < 0.0f) {
            g.box.x = 0.0f;
            g.vx = std::abs(g.vx);
        }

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

        // 3. 迈步动画
        g.anim_timer += dt * 6.0f;
        if (g.anim_timer >= 1.0f) {
            g.anim_timer = 0.0f;
            g.anim_frame = (g.anim_frame + 1) % 2;
        }

        // 跌入深渊消亡
        if (g.box.y > static_cast<float>(level_map_.GetHeightPixels()) + 12.0f) {
            g.is_alive = false;
        }
    }
}

void MarioGame::CheckEntityCollisions() {
    if (state_ != MarioState::Normal) return;

    // 捕获本帧踩怪前的垂直速度与本帧最大下落速度：
    // 1) 防止同帧连踩两只相邻板栗仔时第 1 只反弹改负 vy_ 导致第 2 只误判阵亡
    // 2) 防止高速下落同帧先触地归零 vy_ 导致头顶踩怪误判成侧面撞击
    const float pre_stomp_vy = vy_;
    const bool had_downward_fall = (pre_stomp_vy > 0.0f) || (frame_max_fall_vy_ > 15.0f);
    bool stomped_any = false;
    bool lethal_hit = false;

    for (auto& g : goombas_) {
        if (!g.is_alive || g.is_squished) continue;
        if (!mario_box_.Intersects(g.box)) continue;

        // v1.5.0 无敌星状态：任意方向接触板栗仔直接撞飞击杀 +200，绝不触发死亡
        if (star_active_) {
            g.is_alive = false;
            g.is_squished = true;
            g.squish_timer = 0.25f;
            score_ += kStarKillScore;
            RetroAudio::Instance().Play(SfxId::Stomp);
            SpawnStarSparkles(g.box.x + g.box.w * 0.5f, g.box.y + g.box.h * 0.5f, 8);
            AddFloatingText(g.box.x, g.box.Top() - 5.0f, "+" + std::to_string(kStarKillScore), colors::CoinGold);
            continue;
        }

        // 结合上一帧足底高度 (prev_mario_bottom_) 与当前相对深度，杜绝高速下落穿模误判侧撞
        const bool from_above = (prev_mario_bottom_ <= g.box.Top() + g.box.h * 0.55f) ||
                                (pre_stomp_vy > 0.0f && mario_box_.Bottom() <= g.box.Top() + g.box.h * 0.65f);
        const bool head_above = (mario_box_.Top() < g.box.Top() + 1.0f);

        if (had_downward_fall && from_above && head_above) {
            g.is_squished = true;
            g.squish_timer = 0.35f;
            stomped_any = true;

            stomp_combo_++;
            int pts = StompScoreForCombo(stomp_combo_);
            score_ += pts;
            RetroAudio::Instance().Play(SfxId::Stomp);

            Pixel txt_col = (stomp_combo_ >= 2) ? colors::CoinGold : colors::White;
            AddFloatingText(g.box.x, g.box.Top() - 5.0f, "+" + std::to_string(pts), txt_col);
        } else {
            lethal_hit = true;
        }
    }

    if (stomped_any) {
        const KeyBindings& kb = KeyBindings::Instance();
        bool jump_held = kb.IsActionHeld(ActionId::ActionPrimary) ||
                         kb.IsActionHeld(ActionId::MoveUp) ||
                         is_jump_held_;
        vy_ = jump_held ? -mario_physics::kStompBounceHigh : -mario_physics::kStompBounceNormal;
        is_grounded_ = false;
        is_jump_held_ = jump_held;
        jump_hold_elapsed_ = 0.0f;
    } else if (lethal_hit) {
        TriggerDeath();
    }
}

void MarioGame::Update(float dt) {
    dt = std::clamp(dt, 0.0f, 0.05f);
    if (is_paused_) return;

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

    // 旗杆滑落演出：马里奥滑至底座顶面且旗帜完全滑落到底部，彻底避免穿底座与旗帜悬空
    if (state_ == MarioState::FlagSliding) {
        const float pole_base = level_map_.GetFlagpoleBaseY();
        const float slide_end_y = pole_base - mario_box_.h;
        const float flag_end_y = pole_base - 6.0f;

        if (mario_box_.y < slide_end_y) {
            mario_box_.y = std::min(slide_end_y, mario_box_.y + vy_ * dt);
        }
        if (flag_y_ < flag_end_y) {
            flag_y_ = std::min(flag_end_y, flag_y_ + 68.0f * dt);
        }
        UpdateCamera(dt);

        if (mario_box_.y >= slide_end_y - 0.01f && flag_y_ >= flag_end_y - 0.01f) {
            // 轻越过底座右侧直接踏上主地面，走向终点像素城堡
            state_ = MarioState::WalkingToCastle;
            mario_box_.x = level_map_.GetFlagpoleX() + static_cast<float>(mario_physics::kTileSize) + 1.0f;
            mario_box_.y = level_map_.GetGroundTopY() - mario_box_.h;
            facing_right_ = true;
            vx_ = 44.0f;
            vy_ = 0.0f;
            is_grounded_ = true;
        }
        return;
    }

    // 漫步进入终点像素城堡门洞
    if (state_ == MarioState::WalkingToCastle) {
        mario_box_.x += vx_ * dt;
        anim_timer_ += dt * 8.0f;
        if (anim_timer_ >= 1.0f) {
            anim_timer_ = 0.0f;
            anim_frame_ = (anim_frame_ + 1) % 3;
        }
        UpdateCamera(dt);

        if (mario_box_.x >= level_map_.GetCastleDoorX() - 2.0f) {
            mario_box_.x = level_map_.GetCastleDoorX() - 2.0f;
            vx_ = 0.0f;
            entered_castle_ = true;
            state_ = MarioState::LevelClear;
            time_tally_accum_ = 0.0f;
        }
        return;
    }

    // 通关倒计时折算得分
    if (state_ == MarioState::LevelClear) {
        if (time_remaining_ > 0.0f) {
            float tick = std::min(time_remaining_, dt * 85.0f);
            time_remaining_ -= tick;
            time_tally_accum_ += tick;
            while (time_tally_accum_ >= 1.0f) {
                time_tally_accum_ -= 1.0f;
                score_ += mario_physics::kScoreTimePerSec;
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
        time_remaining_ = 0.0f;
        TriggerDeath();
        return;
    }

    // 无敌星倒计时推进（仅在 Normal 且未暂停时递减）
    if (star_active_) {
        star_flash_phase_ += dt;
        star_timer_ -= dt;
        star_trail_timer_ += dt;
        if (star_trail_timer_ >= 0.07f && (std::abs(vx_) > 5.0f || !is_grounded_)) {
            star_trail_timer_ = 0.0f;
            SpawnStarSparkles(mario_box_.x + mario_box_.w * 0.5f, mario_box_.y + mario_box_.h * 0.5f, 2);
        }
        if (star_timer_ <= 0.0f) {
            star_timer_ = 0.0f;
            star_active_ = false;
        }
    }

    UpdatePlayerPhysics(dt);
    UpdateCamera(dt);
    UpdateEntities(dt);
    CheckEntityCollisions();
    if (state_ == MarioState::Normal && is_grounded_) {
        stomp_combo_ = 0; // 确认真正落地未触发踩怪反弹后再清零空中连击
    }

    if (state_ == MarioState::Normal) {
        uint8_t flags = static_cast<uint8_t>(
            (facing_right_ ? kGhostFlagFacingRight : 0) |
            (!is_grounded_ ? kGhostFlagAirborne : 0) |
            kGhostFlagScale8x8);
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

// ---------------- 渲染实现 (8x8 图块 + 8x10 马里奥 + 8x7 板栗仔 + 终点城堡) ----------------

void MarioGame::DrawBackground(TerminalCanvas& canvas, int render_offset_y) {
    canvas.Clear(colors::SkyBlue);

    // 飘逸白云 (水平半速 + 垂直 1/3 视差滚动，确保 30 行矮屏下蓝天白云依然可见)
    const float cloud_xs[] = {36.0f, 145.0f, 270.0f, 430.0f, 610.0f, 810.0f, 1020.0f};
    const int cloud_base_y = 24 + render_offset_y / 3;
    for (float cx_world : cloud_xs) {
        int cx = static_cast<int>(cx_world - camera_x_ * 0.4f);
        if (cx >= -24 && cx < canvas_w_ + 24 && cloud_base_y >= -8 && cloud_base_y < canvas_h_ + 8) {
            canvas.FillCircle(cx, cloud_base_y, 5, colors::White);
            canvas.FillCircle(cx + 6, cloud_base_y - 2, 6, colors::White);
            canvas.FillCircle(cx + 13, cloud_base_y, 5, colors::White);
            canvas.FillRect(cx - 2, cloud_base_y, 17, 5, colors::White);
        }
    }

    // 远景翠绿山峦与灌木丛
    const float hill_xs[] = {56.0f, 220.0f, 410.0f, 640.0f, 890.0f, 1090.0f};
    const int ground_y = static_cast<int>(level_map_.GetGroundTopY()) + render_offset_y;
    for (float hx_world : hill_xs) {
        int hx = static_cast<int>(hx_world - camera_x_);
        if (hx >= -30 && hx < canvas_w_ + 30) {
            canvas.FillCircle(hx, ground_y - 3, 7, Pixel{0, 142, 42});
            canvas.FillCircle(hx + 9, ground_y - 7, 10, Pixel{0, 166, 54});
            canvas.FillCircle(hx + 18, ground_y - 3, 7, Pixel{0, 142, 42});
        }
    }
}

void MarioGame::DrawLevelTiles(TerminalCanvas& canvas, int render_offset_y) {
    const int ts = mario_physics::kTileSize;
    int start_col = std::max(0, static_cast<int>(std::floor(camera_x_ / ts)) - 1);
    int end_col = std::min(level_map_.GetCols() - 1, static_cast<int>(std::floor((camera_x_ + canvas_w_) / ts)) + 1);
    const int ground_row = level_map_.GetGroundRow();

    for (int r = 0; r < level_map_.GetRows(); ++r) {
        for (int c = start_col; c <= end_col; ++c) {
            TileType t = level_map_.GetTile(c, r);
            if (t == TileType::Air) continue;

            int x0 = c * ts - static_cast<int>(std::round(camera_x_));
            int y0 = r * ts + render_offset_y;

            for (const auto& bb : bouncing_blocks_) {
                if (bb.col == c && bb.row == r && bb.active) {
                    y0 += static_cast<int>(std::round(bb.offset_y));
                    break;
                }
            }

            if (x0 + ts < 0 || x0 >= canvas_w_ || y0 + ts < 0 || y0 >= canvas_h_) {
                continue;
            }

            switch (t) {
                case TileType::Ground: {
                    canvas.FillRect(x0, y0, ts, ts, Pixel{146, 82, 36});
                    if (r == ground_row) {
                        canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{48, 204, 58});
                        canvas.DrawLine(x0, y0 + 1, x0 + ts - 1, y0 + 1, Pixel{34, 158, 44});
                    }
                    // 泥土纹理颗粒
                    canvas.SetPixel(x0 + 1, y0 + 3, Pixel{96, 52, 20});
                    canvas.SetPixel(x0 + 2, y0 + 3, Pixel{96, 52, 20});
                    canvas.SetPixel(x0 + 5, y0 + 5, Pixel{96, 52, 20});
                    canvas.SetPixel(x0 + 6, y0 + 6, Pixel{96, 52, 20});
                    canvas.SetPixel(x0 + 3, y0 + 6, Pixel{174, 108, 56});
                    break;
                }
                case TileType::Brick: {
                    canvas.FillRect(x0, y0, ts, ts, Pixel{196, 74, 38});
                    canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{226, 110, 68});
                    canvas.DrawLine(x0, y0 + 3, x0 + ts - 1, y0 + 3, Pixel{68, 24, 12});
                    canvas.DrawLine(x0, y0 + 7, x0 + ts - 1, y0 + 7, Pixel{68, 24, 12});
                    canvas.DrawLine(x0 + 3, y0, x0 + 3, y0 + 3, Pixel{68, 24, 12});
                    canvas.DrawLine(x0 + 7, y0 + 4, x0 + 7, y0 + 7, Pixel{68, 24, 12});
                    canvas.DrawLine(x0, y0 + 4, x0, y0 + 7, Pixel{68, 24, 12});
                    break;
                }
                case TileType::BrickCracked: {
                    // 2 级裂纹砖：略深暗砖体 + 醒目锯齿裂痕，一眼辨识“再顶 1 次即击碎”
                    canvas.FillRect(x0, y0, ts, ts, Pixel{156, 56, 30});
                    canvas.DrawLine(x0, y0 + 3, x0 + ts - 1, y0 + 3, Pixel{56, 18, 10});
                    canvas.DrawLine(x0, y0 + 7, x0 + ts - 1, y0 + 7, Pixel{56, 18, 10});
                    canvas.DrawLine(x0 + 3, y0, x0 + 3, y0 + 3, Pixel{56, 18, 10});
                    // 锯齿状深色裂纹与亮缝边缘
                    const Pixel crack_dark{32, 10, 6};
                    const Pixel crack_edge{232, 146, 104};
                    canvas.SetPixel(x0 + 2, y0 + 1, crack_dark);
                    canvas.SetPixel(x0 + 3, y0 + 2, crack_dark);
                    canvas.SetPixel(x0 + 4, y0 + 3, crack_dark);
                    canvas.SetPixel(x0 + 3, y0 + 4, crack_dark);
                    canvas.SetPixel(x0 + 4, y0 + 5, crack_dark);
                    canvas.SetPixel(x0 + 5, y0 + 6, crack_dark);
                    canvas.SetPixel(x0 + 6, y0 + 6, crack_dark);
                    canvas.SetPixel(x0 + 1, y0 + 5, crack_dark);
                    canvas.SetPixel(x0 + 2, y0 + 4, crack_dark);
                    canvas.SetPixel(x0 + 4, y0 + 2, crack_edge);
                    canvas.SetPixel(x0 + 5, y0 + 5, crack_edge);
                    break;
                }
                case TileType::Question: {
                    canvas.FillRect(x0, y0, ts, ts, Pixel{244, 186, 34});
                    // 立体亮暗边框 + 铆钉
                    canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{255, 226, 108});
                    canvas.DrawLine(x0, y0, x0, y0 + ts - 1, Pixel{255, 226, 108});
                    canvas.DrawLine(x0, y0 + ts - 1, x0 + ts - 1, y0 + ts - 1, Pixel{168, 106, 10});
                    canvas.DrawLine(x0 + ts - 1, y0, x0 + ts - 1, y0 + ts - 1, Pixel{168, 106, 10});
                    canvas.SetPixel(x0 + 1, y0 + 1, Pixel{168, 106, 10});
                    canvas.SetPixel(x0 + 6, y0 + 1, Pixel{168, 106, 10});
                    canvas.SetPixel(x0 + 1, y0 + 6, Pixel{168, 106, 10});
                    canvas.SetPixel(x0 + 6, y0 + 6, Pixel{168, 106, 10});
                    // 居中清晰 "?" 像素字形
                    canvas.SetPixel(x0 + 2, y0 + 2, colors::White);
                    canvas.SetPixel(x0 + 3, y0 + 1, colors::White);
                    canvas.SetPixel(x0 + 4, y0 + 1, colors::White);
                    canvas.SetPixel(x0 + 5, y0 + 2, colors::White);
                    canvas.SetPixel(x0 + 4, y0 + 3, colors::White);
                    canvas.SetPixel(x0 + 3, y0 + 4, colors::White);
                    canvas.SetPixel(x0 + 3, y0 + 6, colors::White);
                    break;
                }
                case TileType::QuestionEmpty: {
                    canvas.FillRect(x0, y0, ts, ts, Pixel{126, 114, 96});
                    canvas.DrawRect(x0, y0, ts, ts, Pixel{64, 56, 48});
                    canvas.SetPixel(x0 + 1, y0 + 1, Pixel{64, 56, 48});
                    canvas.SetPixel(x0 + 6, y0 + 1, Pixel{64, 56, 48});
                    canvas.SetPixel(x0 + 1, y0 + 6, Pixel{64, 56, 48});
                    canvas.SetPixel(x0 + 6, y0 + 6, Pixel{64, 56, 48});
                    break;
                }
                case TileType::PipeTopLeft: {
                    // 经典外凸管口左半
                    canvas.FillRect(x0, y0, ts, 5, Pixel{0, 174, 0});
                    canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{128, 240, 128});
                    canvas.DrawLine(x0 + 1, y0 + 1, x0 + 1, y0 + 4, Pixel{110, 232, 110});
                    canvas.DrawLine(x0 + 2, y0 + 1, x0 + 2, y0 + 4, Pixel{168, 250, 168});
                    canvas.DrawLine(x0, y0 + 4, x0 + ts - 1, y0 + 4, Pixel{0, 86, 0});
                    // 下方略收窄柱身
                    canvas.FillRect(x0 + 1, y0 + 5, ts - 1, 3, Pixel{0, 162, 0});
                    canvas.DrawLine(x0 + 2, y0 + 5, x0 + 2, y0 + 7, Pixel{110, 232, 110});
                    canvas.DrawLine(x0 + 1, y0 + 5, x0 + 1, y0 + 7, Pixel{0, 86, 0});
                    break;
                }
                case TileType::PipeTopRight: {
                    canvas.FillRect(x0, y0, ts, 5, Pixel{0, 168, 0});
                    canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{128, 240, 128});
                    canvas.DrawLine(x0 + 5, y0 + 1, x0 + 5, y0 + 4, Pixel{0, 118, 0});
                    canvas.DrawLine(x0 + 6, y0 + 1, x0 + 6, y0 + 4, Pixel{0, 92, 0});
                    canvas.DrawLine(x0 + 7, y0, x0 + 7, y0 + 4, Pixel{0, 68, 0});
                    canvas.DrawLine(x0, y0 + 4, x0 + ts - 1, y0 + 4, Pixel{0, 86, 0});
                    canvas.FillRect(x0, y0 + 5, ts - 1, 3, Pixel{0, 156, 0});
                    canvas.DrawLine(x0 + 5, y0 + 5, x0 + 5, y0 + 7, Pixel{0, 108, 0});
                    canvas.DrawLine(x0 + 6, y0 + 5, x0 + 6, y0 + 7, Pixel{0, 74, 0});
                    break;
                }
                case TileType::PipeBodyLeft: {
                    canvas.FillRect(x0 + 1, y0, ts - 1, ts, Pixel{0, 162, 0});
                    canvas.DrawLine(x0 + 1, y0, x0 + 1, y0 + ts - 1, Pixel{0, 86, 0});
                    canvas.DrawLine(x0 + 2, y0, x0 + 2, y0 + ts - 1, Pixel{110, 232, 110});
                    canvas.DrawLine(x0 + 3, y0, x0 + 3, y0 + ts - 1, Pixel{158, 246, 158});
                    break;
                }
                case TileType::PipeBodyRight: {
                    canvas.FillRect(x0, y0, ts - 1, ts, Pixel{0, 156, 0});
                    canvas.DrawLine(x0 + 5, y0, x0 + 5, y0 + ts - 1, Pixel{0, 108, 0});
                    canvas.DrawLine(x0 + 6, y0, x0 + 6, y0 + ts - 1, Pixel{0, 74, 0});
                    break;
                }
                case TileType::Stair: {
                    canvas.FillRect(x0, y0, ts, ts, Pixel{176, 134, 92});
                    canvas.DrawLine(x0, y0, x0 + ts - 1, y0, Pixel{222, 184, 138});
                    canvas.DrawLine(x0, y0, x0, y0 + ts - 1, Pixel{222, 184, 138});
                    canvas.DrawLine(x0, y0 + ts - 1, x0 + ts - 1, y0 + ts - 1, Pixel{98, 68, 40});
                    canvas.DrawLine(x0 + ts - 1, y0, x0 + ts - 1, y0 + ts - 1, Pixel{98, 68, 40});
                    canvas.DrawRect(x0 + 2, y0 + 2, ts - 4, ts - 4, Pixel{128, 92, 58});
                    break;
                }
                case TileType::Flagpole: {
                    canvas.DrawLine(x0 + 3, y0, x0 + 3, y0 + ts - 1, colors::LightGray);
                    canvas.DrawLine(x0 + 4, y0, x0 + 4, y0 + ts - 1, colors::White);
                    break;
                }
                case TileType::FlagTop: {
                    canvas.FillCircle(x0 + 3, y0 + 4, 3, colors::CoinGold);
                    canvas.SetPixel(x0 + 2, y0 + 2, colors::White);
                    break;
                }
                case TileType::Coin: {
                    canvas.FillRect(x0 + 2, y0 + 1, 4, 6, colors::CoinGold);
                    canvas.DrawRect(x0 + 1, y0 + 1, 6, 6, colors::AmberYellow);
                    canvas.DrawLine(x0 + 2, y0 + 2, x0 + 2, y0 + 5, colors::White);
                    break;
                }
                default:
                    break;
            }
        }
    }

    // 动态绘制终点三角旗帜 (随 flag_y_ 完整滑到底部)
    int pole_screen_x = static_cast<int>(std::round(level_map_.GetFlagpoleX() - camera_x_)) + 3;
    int flag_screen_y = static_cast<int>(std::round(flag_y_)) + render_offset_y;
    if (pole_screen_x >= -12 && pole_screen_x < canvas_w_ + 12) {
        canvas.DrawLine(pole_screen_x - 8, flag_screen_y, pole_screen_x - 1, flag_screen_y, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 7, flag_screen_y + 1, pole_screen_x - 1, flag_screen_y + 1, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 5, flag_screen_y + 2, pole_screen_x - 1, flag_screen_y + 2, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 4, flag_screen_y + 3, pole_screen_x - 1, flag_screen_y + 3, colors::RetroGreen);
        canvas.DrawLine(pole_screen_x - 2, flag_screen_y + 4, pole_screen_x - 1, flag_screen_y + 4, colors::RetroGreen);
        canvas.SetPixel(pole_screen_x - 4, flag_screen_y + 1, colors::CoinGold);
    }
}

void MarioGame::DrawCastle(TerminalCanvas& canvas, int render_offset_y) {
    int door_cx = static_cast<int>(std::round(level_map_.GetCastleDoorX() - camera_x_));
    int ground_y = static_cast<int>(level_map_.GetGroundTopY()) + render_offset_y;

    const int body_w = 38;
    const int body_h = 26;
    const int x0 = door_cx - body_w / 2;
    const int y0 = ground_y - body_h;
    if (x0 + body_w < -4 || x0 >= canvas_w_ + 4) return;

    const Pixel stone{188, 92, 54};
    const Pixel stone_hi{216, 122, 82};
    const Pixel mortar{94, 42, 22};
    const Pixel door_dark{18, 22, 34};

    // 主城墙与砖缝纹理
    canvas.FillRect(x0, y0, body_w, body_h, stone);
    canvas.DrawLine(x0, y0, x0 + body_w - 1, y0, stone_hi);
    for (int ry = y0 + 4; ry < ground_y; ry += 4) {
        canvas.DrawLine(x0, ry, x0 + body_w - 1, ry, mortar);
    }
    for (int rx = x0 + 6; rx < x0 + body_w - 2; rx += 6) {
        canvas.DrawLine(rx, y0, rx, ground_y - 1, mortar);
    }

    // 主墙垛口 (5 齿)
    for (int m = 0; m < 5; ++m) {
        int mx = x0 + 1 + m * 8;
        canvas.FillRect(mx, y0 - 4, 5, 4, stone);
        canvas.DrawLine(mx, y0 - 4, mx + 4, y0 - 4, stone_hi);
    }

    // 顶部中心箭楼与垛口
    const int tw = 20;
    const int th = 12;
    const int tx = door_cx - tw / 2;
    const int ty = y0 - th;
    canvas.FillRect(tx, ty, tw, th, stone);
    canvas.DrawRect(tx, ty, tw, th, mortar);
    for (int m = 0; m < 3; ++m) {
        int mx = tx + 1 + m * 7;
        canvas.FillRect(mx, ty - 4, 4, 4, stone);
        canvas.DrawLine(mx, ty - 4, mx + 3, ty - 4, stone_hi);
    }
    // 箭楼双窄窗
    canvas.FillRect(tx + 4, ty + 4, 3, 5, door_dark);
    canvas.FillRect(tx + tw - 7, ty + 4, 3, 5, door_dark);

    // 城堡拱形大门洞
    const int dw = 10;
    const int dh = 14;
    const int dx = door_cx - dw / 2;
    const int dy = ground_y - dh;
    canvas.FillRect(dx, dy + 2, dw, dh - 2, door_dark);
    canvas.FillRect(dx + 1, dy + 1, dw - 2, 2, door_dark);
    canvas.FillRect(dx + 2, dy, dw - 4, 2, door_dark);

    // 通关升起城堡胜利小旗
    if (state_ == MarioState::LevelClear) {
        int fx = door_cx;
        int fy = ty - 11;
        canvas.DrawLine(fx, fy, fx, ty - 4, colors::White);
        canvas.FillRect(fx + 1, fy, 6, 4, colors::ClassicRed);
        canvas.SetPixel(fx + 3, fy + 1, colors::CoinGold);
    }
}

void MarioGame::DrawGoombas(TerminalCanvas& canvas, int render_offset_y) {
    const Pixel cap{168, 86, 42};
    const Pixel cap_hi{196, 110, 62};
    const Pixel dark{92, 42, 16};
    const Pixel stem{236, 198, 152};

    for (const auto& g : goombas_) {
        if (!g.is_alive) continue;

        int gx = static_cast<int>(std::round(g.box.x - camera_x_));
        int gy = static_cast<int>(std::round(g.box.y)) + render_offset_y;

        if (gx + 8 < 0 || gx >= canvas_w_ || gy + 7 < 0 || gy >= canvas_h_) {
            continue;
        }

        if (g.is_squished) {
            // 踩扁薄饼状 (8x3)
            canvas.FillRect(gx, gy + 4, 8, 2, cap);
            canvas.DrawLine(gx + 1, gy + 5, gx + 6, gy + 5, stem);
            canvas.DrawLine(gx, gy + 6, gx + 7, gy + 6, dark);
            continue;
        }

        // 8x7 精细像素板栗仔
        // Row 0-1: 蘑菇伞盖
        canvas.DrawLine(gx + 2, gy, gx + 5, gy, cap_hi);
        canvas.DrawLine(gx + 1, gy + 1, gx + 6, gy + 1, cap);
        // Row 2: 凶萌八字眉
        canvas.DrawLine(gx, gy + 2, gx + 7, gy + 2, cap);
        canvas.SetPixel(gx + 2, gy + 2, dark);
        canvas.SetPixel(gx + 5, gy + 2, dark);
        // Row 3: 明眸瞪眼
        canvas.DrawLine(gx, gy + 3, gx + 7, gy + 3, cap);
        canvas.SetPixel(gx + 1, gy + 3, colors::White);
        canvas.SetPixel(gx + 2, gy + 3, colors::Black);
        canvas.SetPixel(gx + 5, gy + 3, colors::Black);
        canvas.SetPixel(gx + 6, gy + 3, colors::White);
        // Row 4: 伞檐底边
        canvas.DrawLine(gx, gy + 4, gx + 7, gy + 4, cap);
        // Row 5: 奶油躯干
        canvas.DrawLine(gx + 2, gy + 5, gx + 5, gy + 5, stem);
        // Row 6: 左右交替小脚
        if (g.anim_frame == 0) {
            canvas.DrawLine(gx, gy + 6, gx + 2, gy + 6, dark);
            canvas.DrawLine(gx + 5, gy + 6, gx + 6, gy + 6, dark);
        } else {
            canvas.DrawLine(gx + 1, gy + 6, gx + 2, gy + 6, dark);
            canvas.DrawLine(gx + 5, gy + 6, gx + 7, gy + 6, dark);
        }
    }
}

void MarioGame::DrawEffects(TerminalCanvas& canvas, int render_offset_y) {
    // 1. 破砖飞溅红砖碎片
    for (const auto& d : brick_debris_) {
        if (!d.active) continue;
        int dx = static_cast<int>(std::round(d.x - camera_x_));
        int dy = static_cast<int>(std::round(d.y)) + render_offset_y;
        if (dx < -3 || dx >= canvas_w_ || dy < -3 || dy >= canvas_h_) continue;
        canvas.FillRect(dx, dy, 3, 3, Pixel{196, 74, 38});
        canvas.SetPixel(dx, dy, Pixel{232, 126, 84});
        canvas.SetPixel(dx + 2, dy + 2, Pixel{72, 24, 12});
    }

    // 2. 腾空翻转金币
    for (const auto& coin : bouncing_coins_) {
        if (!coin.active) continue;
        int cx = static_cast<int>(std::round(coin.x - camera_x_));
        int cy = static_cast<int>(std::round(coin.y)) + render_offset_y;
        if (cx < -6 || cx >= canvas_w_ || cy < -6 || cy >= canvas_h_) continue;

        if (coin.anim_frame == 0) {
            canvas.FillRect(cx + 1, cy, 4, 6, colors::CoinGold);
            canvas.DrawRect(cx, cy, 6, 6, colors::AmberYellow);
            canvas.DrawLine(cx + 1, cy + 1, cx + 1, cy + 4, colors::White);
        } else if (coin.anim_frame == 1) {
            canvas.FillRect(cx + 1, cy, 3, 6, colors::CoinGold);
            canvas.DrawLine(cx + 2, cy + 1, cx + 2, cy + 4, colors::White);
        } else {
            canvas.DrawLine(cx + 2, cy, cx + 2, cy + 5, colors::AmberYellow);
        }
    }

    // 3.5 无敌星彩虹星尘粒子
    for (const auto& sp : star_sparkles_) {
        if (!sp.active) continue;
        int sx = static_cast<int>(std::round(sp.x - camera_x_));
        int sy = static_cast<int>(std::round(sp.y)) + render_offset_y;
        if (sx >= 0 && sx < canvas_w_ && sy >= mario_physics::kHudHeightPx && sy < canvas_h_) {
            canvas.SetPixel(sx, sy, sp.color);
        }
    }

    // 4. 浮空得分飘字 (修复右侧 20 列消失 Bug：自动夹紧到右缘且避让顶部 HUD)
    for (const auto& ft : floating_texts_) {
        if (!ft.active) continue;
        int tw = DisplayWidthUtf8(ft.text);
        int tx = static_cast<int>(std::round(ft.x - camera_x_));
        int ty = static_cast<int>(std::round(ft.y)) + render_offset_y;
        if (tx + tw > canvas_w_) tx = canvas_w_ - tw;
        if (tx < 0) tx = 0;
        if (ty >= mario_physics::kHudHeightPx + 1 && ty < canvas_h_ - 1) {
            canvas.DrawText(tx, ty, ft.text, ft.color, true, StyleBold);
        }
    }
}

void MarioGame::DrawMario(TerminalCanvas& canvas, int render_offset_y) {
    if (entered_castle_) return;

    // 7x10 判定盒居中对应 8x10 视觉建模
    int sx = static_cast<int>(std::floor(mario_box_.x - 0.5f - camera_x_));
    int sy = static_cast<int>(std::round(mario_box_.y)) + render_offset_y;

    if (sx + mario_physics::kMarioSpriteW < 0 || sx >= canvas_w_ ||
        sy + mario_physics::kMarioSpriteH < 0 || sy >= canvas_h_) {
        return;
    }

    Pixel red = colors::ClassicRed;
    Pixel red_hi{255, 102, 92};
    Pixel peach{255, 206, 156};
    Pixel brown{112, 58, 18};
    Pixel blue{32, 92, 212};
    Pixel gold{252, 214, 68};

    // v1.5.0 无敌星高频彩虹轮换（最后 1.5s 与原色交替快闪预警）
    if (star_active_ && state_ == MarioState::Normal) {
        bool show_rainbow = true;
        if (star_timer_ <= kStarBlinkWarnSec) {
            show_rainbow = (static_cast<int>(star_flash_phase_ * 18.0f) % 2 == 0);
        }
        if (show_rainbow) {
            static const Pixel kStarPalette[6] = {
                Pixel{255, 65, 75},
                Pixel{255, 158, 35},
                Pixel{255, 238, 65},
                Pixel{65, 238, 120},
                Pixel{55, 222, 255},
                Pixel{215, 95, 255}
            };
            int idx = static_cast<int>(star_flash_phase_ * 14.0f) % 6;
            red = kStarPalette[idx];
            red_hi = colors::White;
            blue = kStarPalette[(idx + 2) % 6];
            gold = kStarPalette[(idx + 4) % 6];
            peach = Pixel{255, 245, 210};
            brown = kStarPalette[(idx + 3) % 6];
        }
    }

    auto Put = [&](int dx, int dy, Pixel color) {
        int px = facing_right_ ? (sx + dx) : (sx + (mario_physics::kMarioSpriteW - 1 - dx));
        int py = sy + dy;
        if (px >= 0 && px < canvas_w_ && py >= 0 && py < canvas_h_) {
            canvas.SetPixel(px, py, color);
        }
    };

    if (state_ == MarioState::Dead) {
        // 8x10 阵亡惊愕张臂姿势
        Put(2, 0, red); Put(3, 0, red_hi); Put(4, 0, red); Put(5, 0, red);
        Put(1, 1, red); Put(2, 1, red); Put(3, 1, red); Put(4, 1, red); Put(5, 1, red); Put(6, 1, red);
        Put(1, 2, brown); Put(2, 2, peach); Put(3, 2, colors::Black); Put(4, 2, peach); Put(5, 2, colors::Black); Put(6, 2, brown);
        Put(1, 3, peach); Put(2, 3, peach); Put(3, 3, brown); Put(4, 3, brown); Put(5, 3, peach); Put(6, 3, peach);
        Put(0, 4, peach); Put(1, 4, red); Put(2, 4, red); Put(3, 4, blue); Put(4, 4, blue); Put(5, 4, red); Put(6, 4, red); Put(7, 4, peach);
        Put(1, 5, red); Put(2, 5, blue); Put(3, 5, gold); Put(4, 5, gold); Put(5, 5, blue); Put(6, 5, red);
        Put(2, 6, blue); Put(3, 6, blue); Put(4, 6, blue); Put(5, 6, blue);
        Put(1, 7, blue); Put(2, 7, blue); Put(5, 7, blue); Put(6, 7, blue);
        Put(0, 8, brown); Put(1, 8, brown); Put(6, 8, brown); Put(7, 8, brown);
        return;
    }

    // Row 0: 经典圆顶红帽 + 高光
    Put(2, 0, red); Put(3, 0, red_hi); Put(4, 0, red); Put(5, 0, red);
    // Row 1: 向前伸出的鸭舌帽檐
    Put(1, 1, red); Put(2, 1, red); Put(3, 1, red); Put(4, 1, red); Put(5, 1, red); Put(6, 1, red); Put(7, 1, red);
    // Row 2: 鬓发、脸颊与黑目
    Put(1, 2, brown); Put(2, 2, brown); Put(3, 2, peach); Put(4, 2, peach); Put(5, 2, colors::Black); Put(6, 2, peach);
    // Row 3: 侧面耳鬓、饱满圆鼻
    Put(0, 3, brown); Put(1, 3, brown); Put(2, 3, peach); Put(3, 3, peach); Put(4, 3, peach); Put(5, 3, peach); Put(6, 3, peach); Put(7, 3, peach);
    // Row 4: 下巴与标志性翘胡子
    Put(1, 4, brown); Put(2, 4, peach); Put(3, 4, peach); Put(4, 4, brown); Put(5, 4, brown); Put(6, 4, brown);

    if (state_ == MarioState::FlagSliding) {
        // 顺杆攀爬身姿：双臂向右扶住旗杆
        Put(1, 5, red); Put(2, 5, red); Put(3, 5, blue); Put(4, 5, red); Put(5, 5, red); Put(6, 5, peach); Put(7, 5, peach);
        Put(1, 6, red); Put(2, 6, blue); Put(3, 6, gold); Put(4, 6, blue); Put(5, 6, red); Put(6, 6, peach);
        Put(2, 7, blue); Put(3, 7, blue); Put(4, 7, blue); Put(5, 7, blue);
        Put(1, 8, blue); Put(2, 8, blue); Put(4, 8, blue); Put(5, 8, blue);
        Put(1, 9, brown); Put(2, 9, brown); Put(4, 9, brown); Put(5, 9, brown);
        return;
    }

    if (!is_grounded_) {
        // 经典举拳飞跃姿势
        Put(7, 2, peach);
        Put(7, 3, peach);
        Put(6, 4, red); Put(7, 4, red);
        Put(1, 5, red); Put(2, 5, red); Put(3, 5, blue); Put(4, 5, red); Put(5, 5, blue); Put(6, 5, red);
        Put(0, 6, peach); Put(1, 6, red); Put(2, 6, blue); Put(3, 6, gold); Put(4, 6, blue); Put(5, 6, gold); Put(6, 6, blue);
        Put(2, 7, blue); Put(3, 7, blue); Put(4, 7, blue); Put(5, 7, blue);
        Put(0, 8, blue); Put(1, 8, blue); Put(5, 8, blue); Put(6, 8, blue);
        Put(0, 9, brown); Put(1, 9, brown); Put(6, 9, brown); Put(7, 9, brown);
        return;
    }

    // 地面站立 / 奔跑躯干与双金扣背带裤
    Put(1, 5, red); Put(2, 5, red); Put(3, 5, blue); Put(4, 5, red); Put(5, 5, blue); Put(6, 5, red);
    if (anim_frame_ == 1) {
        Put(1, 6, red); Put(2, 6, blue); Put(3, 6, gold); Put(4, 6, blue); Put(5, 6, gold); Put(6, 6, red); Put(7, 6, peach);
    } else {
        Put(0, 6, peach); Put(1, 6, red); Put(2, 6, blue); Put(3, 6, gold); Put(4, 6, blue); Put(5, 6, gold); Put(6, 6, blue); Put(7, 6, peach);
    }
    Put(2, 7, blue); Put(3, 7, blue); Put(4, 7, blue); Put(5, 7, blue);

    // 步态腿部与棕靴动效
    if (anim_frame_ == 0) {
        Put(1, 8, blue); Put(2, 8, blue); Put(5, 8, blue); Put(6, 8, blue);
        Put(1, 9, brown); Put(2, 9, brown); Put(5, 9, brown); Put(6, 9, brown);
    } else if (anim_frame_ == 1) {
        Put(0, 8, blue); Put(1, 8, blue); Put(6, 8, blue); Put(7, 8, blue);
        Put(0, 9, brown); Put(1, 9, brown); Put(6, 9, brown); Put(7, 9, brown);
    } else {
        Put(2, 8, blue); Put(3, 8, blue); Put(4, 8, blue); Put(5, 8, blue);
        Put(2, 9, brown); Put(3, 9, brown); Put(5, 9, brown); Put(6, 9, brown);
    }
}

void MarioGame::DrawGhostMario(TerminalCanvas& canvas, int render_offset_y) {
    GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
    float gx = gs.x;
    float gy = gs.y;
    // 兼容旧版 6x6 像素尺度录制的 .rghost 文件，自动等比映射到 8x8 坐标系
    if ((gs.flags & kGhostFlagScale8x8) == 0) {
        const auto& rep = ghost_player_.GetReplay();
        if (!rep.samples.empty() && rep.samples.front().y < 75.0f) {
            constexpr float kScale = static_cast<float>(mario_physics::kTileSize) / 6.0f;
            gx = gs.x * kScale;
            gy = level_map_.GetGroundTopY() - (72.0f - (gs.y + 7.0f)) * kScale - mario_physics::kMarioH;
        }
    }

    int sx = static_cast<int>(std::floor(gx - 0.5f - camera_x_));
    int sy = static_cast<int>(std::round(gy)) + render_offset_y;
    if (sx < -10 || sx >= canvas_w_ + 10 || sy < -12 || sy >= canvas_h_ + 12) return;

    bool g_right = (gs.flags & kGhostFlagFacingRight) != 0;
    bool g_air = (gs.flags & kGhostFlagAirborne) != 0;
    Pixel tint = challenge_cfg_.is_external_ghost ? Pixel{80, 235, 255} : Pixel{255, 215, 95};

    auto Put = [&](int dx, int dy) {
        int px = g_right ? (sx + dx) : (sx + (mario_physics::kMarioSpriteW - 1 - dx));
        int py = sy + dy;
        canvas.BlendPixel(px, py, tint, 48);
    };

    // 8x10 幽灵马里奥半透明剪影
    for (int dx = 2; dx <= 5; ++dx) Put(dx, 0);
    for (int dx = 1; dx <= 7; ++dx) Put(dx, 1);
    for (int dx = 1; dx <= 6; ++dx) Put(dx, 2);
    for (int dx = 0; dx <= 7; ++dx) Put(dx, 3);
    for (int dx = 1; dx <= 6; ++dx) Put(dx, 4);
    for (int dx = 1; dx <= 6; ++dx) Put(dx, 5);
    for (int dx = 0; dx <= 7; ++dx) Put(dx, 6);
    for (int dx = 2; dx <= 5; ++dx) Put(dx, 7);
    if (g_air) {
        Put(0, 8); Put(1, 8); Put(5, 8); Put(6, 8);
        Put(0, 9); Put(1, 9); Put(6, 9); Put(7, 9);
    } else if (gs.state == 1) {
        Put(0, 8); Put(1, 8); Put(6, 8); Put(7, 8);
        Put(0, 9); Put(1, 9); Put(6, 9); Put(7, 9);
    } else {
        Put(1, 8); Put(2, 8); Put(5, 8); Put(6, 8);
        Put(1, 9); Put(2, 9); Put(5, 9); Put(6, 9);
    }
}

void MarioGame::DrawHUD(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const KeyBindings& kb = KeyBindings::Instance();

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

    std::string tip = "[" + kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight) + "] " + TrPick("Run", "移动") +
                      "  [" + kb.GetKeyLabel(ActionId::ActionPrimary) + "] " + TrPick("Jump", "跳跃") +
                      "  [" + kb.GetKeyLabel(ActionId::ActionSecondary) + "] " + TrPick("Sprint", "疾跑") +
                      "  [" + kb.GetKeyLabel(ActionId::Pause) + "] " + TrPick("Pause", "暂停") +
                      "  [" + kb.GetKeyLabel(ActionId::ToggleGhost) + "] " + TrPick("Ghost", "幽灵");
    if (star_active_) {
        std::ostringstream ss_star;
        ss_star << std::fixed << std::setprecision(1) << std::max(0.0f, star_timer_);
        std::string star_lbl = std::string(TrPick("STAR ", "无敌星 ")) + ss_star.str() + "s ";
        Pixel star_col = (star_timer_ <= kStarBlinkWarnSec && (static_cast<int>(star_flash_phase_ * 12.0f) % 2 == 0))
            ? Pixel{255, 120, 100} : Pixel{255, 235, 95};
        canvas.DrawTextRow(2, 1, star_lbl, star_col, hud_tint, true, StyleBold);
        int bx_bar = 2 + DisplayWidthUtf8(star_lbl);
        int bar_w = std::min(14, std::max(0, canvas_w_ - bx_bar - 18));
        if (bar_w >= 4) {
            ui::DrawProgressBar(canvas, bx_bar, 1, bar_w,
                                std::clamp(star_timer_ / kStarDuration, 0.0f, 1.0f),
                                star_col, Pixel{68, 86, 120}, hud_tint);
            std::string badge = std::string("  [") + Tr(TextId::AssistedRunBadge) + "]";
            if (bx_bar + bar_w + DisplayWidthUtf8(badge) <= canvas_w_ - 2) {
                canvas.DrawTextRow(bx_bar + bar_w, 1, badge, Pixel{248, 200, 104}, hud_tint, true, StyleBold);
            }
        }
    } else if (IsItemModeEnabled()) {
        int ch = ShopSystem::Instance().GetCharges(ShopItemId::MarioStar);
        const ShopItemDef& def = ShopSystem::GetItemDef(ShopItemId::MarioStar);
        bool zh = I18n::Instance().IsZh();
        std::string item_tip = "[" + kb.GetKeyLabel(ActionId::UseItem) + "] " +
                               (zh ? def.short_tag_zh : def.short_tag_en) +
                               " x" + std::to_string(ch);
        if (used_item_in_run_) {
            item_tip += std::string(" [") + Tr(TextId::AssistedRunBadge) + "]";
        }
        canvas.DrawTextRow(2, 1, TruncateUtf8Cols(item_tip + "  |  " + tip, canvas_w_ - 4),
                           used_item_in_run_ ? Pixel{248, 200, 104}
                           : (ch > 0 ? Pixel{126, 232, 168} : Pixel{188, 208, 236}),
                           hud_tint, true, StyleBold);
    } else if (ghost_visible_ && ghost_player_.HasReplay()) {
        GhostSample gs = ghost_player_.SampleAt(run_elapsed_ms_);
        float gx = gs.x;
        if ((gs.flags & kGhostFlagScale8x8) == 0 && !ghost_player_.GetReplay().samples.empty() &&
            ghost_player_.GetReplay().samples.front().y < 75.0f) {
            gx *= (static_cast<float>(mario_physics::kTileSize) / 6.0f);
        }
        int dx_px = static_cast<int>(std::round(mario_box_.x - gx));
        std::string pace = "  | VS [" + TruncateUtf8Cols(ghost_player_.GetReplay().player_name, 10) + "]: " +
                           (dx_px >= 0 ? "+" : "") + std::to_string(dx_px) + "px";
        canvas.DrawTextRow(2, 1, TruncateUtf8Cols(tip + pace, canvas_w_ - 4),
                           dx_px >= 0 ? Pixel{126, 232, 168} : Pixel{248, 200, 104},
                           hud_tint, true, StyleBold);
    } else {
        canvas.DrawTextRow(2, 1, TruncateUtf8Cols(tip, canvas_w_ - 4),
                           Pixel{188, 208, 236}, hud_tint, true, StyleDim);
    }

    int term_rows = canvas.GetTerminalRows();

    // 暂停模态弹窗
    if (is_paused_ && state_ == MarioState::Normal && !is_game_over_) {
        int box_w = std::min(46, canvas_w_ - 4);
        int box_h_rows = 5;
        int bx = std::max(1, (canvas_w_ - box_w) / 2);
        int top_r = std::max(2, (term_rows - box_h_rows) / 2);

        ui::DrawModal(canvas, bx, top_r, box_w, box_h_rows,
                      theme, theme.accent_primary, Tr(TextId::Paused), theme.accent_primary, true);
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Pause), TrPick("RESUME", "继续")},
            {kb.GetKeyLabel(ActionId::Restart), TrPick("RESTART", "重开")},
            {"Q", TrPick("QUIT", "退出")}
        };
        ui::DrawKeyHintBar(canvas, bx + 2, top_r + 2, box_w - 4, hints, theme, theme.bg_panel, true);
        return;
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

    // 阵亡结算弹窗
    if (state_ == MarioState::Dead && is_game_over_) {
        bool show_path = !used_item_in_run_ && (!exported_ghost_path_.empty() || export_failed_);
        int box_w = std::min((show_path || used_item_in_run_) ? 70 : 58, canvas_w_ - 4);
        int box_h_rows = show_path ? 10 : (used_item_in_run_ ? 8 : 6);
        if (box_h_rows > term_rows - 2) box_h_rows = std::max(5, term_rows - 2);
        int bx = std::max(1, (canvas_w_ - box_w) / 2);
        int top_r = std::max(2, (term_rows - box_h_rows) / 2);

        std::string modal_title = used_item_in_run_
            ? (std::string(Tr(TextId::GameOver)) + " [" + Tr(TextId::AssistedRunBadge) + "]")
            : std::string(Tr(TextId::GameOver));
        ui::DrawModal(canvas, bx, top_r, box_w, box_h_rows,
                      theme, used_item_in_run_ ? theme.accent_warning : theme.accent_danger,
                      modal_title, used_item_in_run_ ? theme.accent_warning : theme.accent_danger, true);

        std::string sc_line = std::string(TrPick("SCORE: ", "最终得分: ")) + std::to_string(score_) +
                              TrPick("  COINS: ", "  金币: ") + std::to_string(coins_collected_);
        canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(sc_line)) / 2), top_r + 2,
                           TruncateUtf8Cols(sc_line, box_w - 4), theme.text_primary, theme.bg_panel, false, StyleBold);

        int div_row = top_r + 3;
        if (used_item_in_run_ && box_h_rows >= 8) {
            std::string notice = TruncateUtf8Cols(Tr(TextId::AssistedRunNotice), box_w - 4);
            canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(notice)) / 2), top_r + 3,
                               notice, theme.accent_warning, theme.bg_panel, false, StyleDim);
            div_row = top_r + 4;
        }
        if (div_row < top_r + box_h_rows - 2) {
            ui::DrawDivider(canvas, bx, div_row, box_w, theme.border_subtle, theme.bg_panel, true);
        }
        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("RETRY", "重试")},
            {kb.GetKeyLabel(ActionId::OpenShop), TrPick("SHOP", "商店补货")}
        };
        if (!used_item_in_run_ && has_last_ghost_) {
            hints.push_back({kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT", "导出幽灵")});
        }
        hints.push_back({"Q", TrPick("QUIT", "退出")});
        int hint_row = std::min(div_row + 1, top_r + box_h_rows - 2);
        ui::DrawKeyHintBar(canvas, bx + 2, hint_row, box_w - 4, hints, theme, theme.bg_panel, true);
        if (show_path && box_h_rows >= 9) {
            drawExportRows(bx, top_r + 6, box_w, top_r + box_h_rows - 1);
        }
    } else if (state_ == MarioState::LevelClear && is_game_over_) {
        // 通关大结算面板
        bool show_path = !used_item_in_run_ && (!exported_ghost_path_.empty() || export_failed_);
        int box_w = std::min((show_path || used_item_in_run_) ? 70 : 58, canvas_w_ - 4);
        int box_h_rows = show_path ? 11 : 8;
        if (box_h_rows > term_rows - 2) box_h_rows = std::max(6, term_rows - 2);
        int bx = std::max(1, (canvas_w_ - box_w) / 2);
        int top_r = std::max(2, (term_rows - box_h_rows) / 2);

        std::string modal_title = used_item_in_run_
            ? (std::string(Tr(TextId::StageClear)) + " [" + Tr(TextId::AssistedRunBadge) + "]")
            : std::string(Tr(TextId::StageClear));
        ui::DrawModal(canvas, bx, top_r, box_w, box_h_rows,
                      theme, theme.accent_gold, modal_title, theme.accent_gold, true);

        std::string final_score = std::string(TrPick("SCORE: ", "得分: ")) + std::to_string(score_) +
                                  TrPick("  TIME: ", "  用时: ") + FormatDurationMs(run_elapsed_ms_);
        canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(final_score)) / 2), top_r + 2,
                           TruncateUtf8Cols(final_score, box_w - 4), theme.text_primary, theme.bg_panel, false, StyleBold);

        if (used_item_in_run_) {
            std::string notice = TruncateUtf8Cols(Tr(TextId::AssistedRunNotice), box_w - 4);
            canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(notice)) / 2), top_r + 3,
                               notice, theme.accent_warning, theme.bg_panel, false, StyleDim);
        } else if (is_new_record_) {
            std::string rec = TruncateUtf8Cols(Tr(TextId::NewRecord), box_w - 4);
            canvas.DrawTextRow(bx + std::max(2, (box_w - DisplayWidthUtf8(rec)) / 2), top_r + 3,
                               rec, theme.accent_success, theme.bg_panel, false, StyleBold);
        }
        ui::DrawDivider(canvas, bx, top_r + 4, box_w, theme.border_subtle, theme.bg_panel, true);

        std::vector<ui::KeyHintItem> hints = {
            {kb.GetKeyLabel(ActionId::Restart), TrPick("AGAIN", "再玩")},
            {kb.GetKeyLabel(ActionId::OpenShop), TrPick("SHOP", "商店补货")}
        };
        if (!used_item_in_run_ && has_last_ghost_) {
            hints.push_back({kb.GetKeyLabel(ActionId::ExportGhost), TrPick("EXPORT", "导出幽灵")});
        }
        hints.push_back({"Q", TrPick("QUIT", "退出")});
        ui::DrawKeyHintBar(canvas, bx + 2, top_r + 5, box_w - 4, hints, theme, theme.bg_panel, true);
        if (show_path && box_h_rows >= 10) {
            drawExportRows(bx, top_r + 7, box_w, top_r + box_h_rows - 1);
        }
    }
}

void MarioGame::Render(TerminalCanvas& canvas) {
    const int render_offset_y = -static_cast<int>(std::round(camera_y_));
    DrawBackground(canvas, render_offset_y);
    DrawCastle(canvas, render_offset_y);
    DrawLevelTiles(canvas, render_offset_y);
    DrawGoombas(canvas, render_offset_y);
    if (ghost_visible_ && ghost_player_.HasReplay()) {
        DrawGhostMario(canvas, render_offset_y);
    }
    DrawMario(canvas, render_offset_y);
    DrawEffects(canvas, render_offset_y);
    DrawHUD(canvas);
}

} // namespace retro
