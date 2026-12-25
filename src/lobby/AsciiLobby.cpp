#include "lobby/AsciiLobby.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"
#include "engine/GhostReplay.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"
#include "engine/ShopSystem.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>

namespace retro {

namespace {

// 迷你小恐龙像素位图 (10x10)
const char* kMiniDino1[] = {
    ".....#####",
    ".....#.###",
    ".....#####",
    ".....###..",
    "#...#####.",
    "##.######.",
    ".########.",
    "..######..",
    "...##.#...",
    "...#..##.."
};

const char* kMiniDino2[] = {
    ".....#####",
    ".....#.###",
    ".....#####",
    ".....###..",
    "#...#####.",
    "##.######.",
    ".########.",
    "..######..",
    "...#.##...",
    "..##..#..."
};

// 迷你马里奥像素位图 (7x8)
const char* kMiniMario[] = {
    ".RRRRR.",
    "RRRRRRR",
    ".SSKSS.",
    ".SSSSS.",
    ".BBRBB.",
    "BBBBBBB",
    ".BB.BB.",
    ".NN.NN."
};

std::string LocalizedCartTitle(const std::string& id) {
    if (id == "dino") return Tr(TextId::GameDinoTitle);
    if (id == "snake") return Tr(TextId::GameSnakeTitle);
    if (id == "tetris") return Tr(TextId::GameTetrisTitle);
    if (id == "mario") return Tr(TextId::GameMarioTitle);
    return id;
}

std::string LocalizedCartSubtitle(const std::string& id) {
    if (id == "dino") return Tr(TextId::GameDinoSub);
    if (id == "snake") return Tr(TextId::GameSnakeSub);
    if (id == "tetris") return Tr(TextId::GameTetrisSub);
    if (id == "mario") return Tr(TextId::GameMarioSub);
    return "";
}

Pixel ThemeGameAccent(const UiTheme& theme, const std::string& id) {
    if (id == "dino") return theme.game_dino;
    if (id == "snake") return theme.game_snake;
    if (id == "tetris") return theme.game_tetris;
    if (id == "mario") return theme.game_mario;
    return theme.accent_primary;
}

std::string DynamicCartControls(const std::string& id) {
    const KeyBindings& kb = KeyBindings::Instance();
    bool zh = I18n::Instance().IsZh();
    if (id == "dino") {
        return kb.GetKeyLabel(ActionId::ActionPrimary) + (zh ? ":跳跃 " : ":Jump ") +
               kb.GetKeyLabel(ActionId::MoveDown) + (zh ? ":下蹲 " : ":Duck ") +
               kb.GetKeyLabel(ActionId::OpenManual) + (zh ? ":说明书" : ":Manual");
    }
    if (id == "snake") {
        return kb.GetKeyLabel(ActionId::MoveUp) + kb.GetKeyLabel(ActionId::MoveLeft) +
               kb.GetKeyLabel(ActionId::MoveDown) + kb.GetKeyLabel(ActionId::MoveRight) + (zh ? ":转向 " : ":Steer ") +
               kb.GetKeyLabel(ActionId::Pause) + (zh ? ":暂停 " : ":Pause ") +
               kb.GetKeyLabel(ActionId::OpenManual) + (zh ? ":说明书" : ":Manual");
    }
    if (id == "tetris") {
        return kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight) + (zh ? ":移 " : ":Move ") +
               kb.GetKeyLabel(ActionId::MoveUp) + (zh ? ":转 " : ":Rot ") +
               kb.GetKeyLabel(ActionId::ActionPrimary) + (zh ? ":硬降 " : ":Drop ") +
               kb.GetKeyLabel(ActionId::ActionHold) + (zh ? ":暂存" : ":Hold");
    }
    if (id == "mario") {
        return kb.GetKeyLabel(ActionId::MoveLeft) + "/" + kb.GetKeyLabel(ActionId::MoveRight) + (zh ? ":跑 " : ":Run ") +
               kb.GetKeyLabel(ActionId::ActionPrimary) + (zh ? ":跳 " : ":Jump ") +
               kb.GetKeyLabel(ActionId::ActionSecondary) + (zh ? ":疾跑 " : ":Sprint ") +
               kb.GetKeyLabel(ActionId::OpenManual) + (zh ? ":说明书" : ":Manual");
    }
    return "";
}

Pixel BlendColor(Pixel a, Pixel b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return Pixel{
        static_cast<uint8_t>(static_cast<float>(a.r) * (1.0f - t) + static_cast<float>(b.r) * t),
        static_cast<uint8_t>(static_cast<float>(a.g) * (1.0f - t) + static_cast<float>(b.g) * t),
        static_cast<uint8_t>(static_cast<float>(a.b) * (1.0f - t) + static_cast<float>(b.b) * t)
    };
}

} // namespace

AsciiLobby::AsciiLobby() {
    cartridges_ = {
        {
            "dino", "01", "GOOGLE DINO RUNNER",
            "Endless Desert Hurdles & Day/Night Cycle",
            "SPACE/W: Jump  S: Duck  R: Retry  Q: Lobby",
            colors::RetroGreen,
            LobbyAction::LaunchDino
        },
        {
            "snake", "02", "CLASSIC RETRO SNAKE",
            "2x2 Gem Grid, Input Queue & Golden Apples",
            "WASD/Arrows: Steer  P/Space: Pause  R: Retry  Q: Lobby",
            colors::CyberCyan,
            LobbyAction::LaunchSnake
        },
        {
            "tetris", "03", "RETRO ARCADE TETRIS",
            "12x20 Wide Well, SRS Kicks, Ghost & Hold",
            "A/D: Move  W/Up: Rotate  Space: Drop  C: Hold",
            colors::NeonPink,
            LobbyAction::LaunchTetris
        },
        {
            "mario", "04", "PIXEL MARIO 1-1",
            "AABB Physics, ?-Blocks, Goombas & Flagpole",
            "A/D: Run  Space/W: Jump  Z: Sprint  Q: Lobby",
            colors::AmberYellow,
            LobbyAction::LaunchMario
        }
    };
}

void AsciiLobby::Init(int canvas_w, int canvas_h) {
    canvas_w_ = std::max(40, canvas_w);
    canvas_h_ = std::max(24, canvas_h);
    pending_action_ = LobbyAction::None;
    leaderboard_center_.Close();
    today_seed_key_ = GetTodaySeedKey();

    if (LocalDatabase::Instance().IsOpen()) {
        // 新装或未主动配置主题的老库默认进入 Soft Midnight；已保存旧主题的老用户保持原偏好不变
        std::string saved = LocalDatabase::Instance().GetConfig("palette", "midnight");
        palette_ = PaletteFromString(saved);
    }

    InitStars();
    RefreshStats();
}

void AsciiLobby::SetDailyMode(bool enabled) {
    daily_mode_ = enabled;
    if (daily_mode_ && ShopSystem::Instance().IsItemModeEnabled()) {
        ShopSystem::Instance().SetItemModeEnabled(false, true);
    }
    today_seed_key_ = GetTodaySeedKey();
    RefreshStats();
}

void AsciiLobby::OnResize(int new_w, int new_h) {
    canvas_w_ = std::max(40, new_w);
    canvas_h_ = std::max(24, new_h);
    InitStars();
}

void AsciiLobby::InitStars() {
    stars_.clear();
    std::mt19937 rng(202607);
    std::uniform_real_distribution<float> dist_x(2.0f, static_cast<float>(std::max(10, canvas_w_ - 3)));
    std::uniform_real_distribution<float> dist_y(4.0f, static_cast<float>(std::max(10, canvas_h_ - 5)));
    std::uniform_real_distribution<float> dist_spd(1.5f, 5.2f);
    std::uniform_int_distribution<int> dist_br(40, 105);

    int count = std::clamp((canvas_w_ * canvas_h_) / 320, 14, 34);
    stars_.reserve(count);
    for (int i = 0; i < count; ++i) {
        stars_.push_back(LobbyStar{
            dist_x(rng),
            dist_y(rng),
            dist_spd(rng),
            static_cast<uint8_t>(dist_br(rng))
        });
    }
}

void AsciiLobby::RefreshStats() {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    player_name_ = db.GetNickname();
    std::string dev = db.GetDeviceId();
    device_short_ = dev.size() > 14 ? dev.substr(0, 14) : dev;
    pending_sync_count_ = std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount());

    today_seed_key_ = GetTodaySeedKey();
    total_coins_all_ = 0;
    total_plays_all_ = 0;
    ShopSystem::Instance().LoadFromDatabase();
    wallet_coins_ = ShopSystem::Instance().GetWalletCoins();

    for (auto& cart : cartridges_) {
        GameStats s = db.GetGameStats(cart.id);
        cart.high_score = s.high_score;
        cart.play_count = s.play_count;
        cart.total_coins = s.total_coins;
        cart.synced = (s.play_count > 0) && db.IsGameSynced(cart.id);

        DailyRecord drec = db.GetDailyRecord(today_seed_key_, cart.id);
        cart.has_daily_record = drec.has_record;
        cart.daily_high_score = drec.high_score;
        cart.daily_best_time_ms = drec.best_time_ms;
        cart.daily_cleared = drec.cleared;
        cart.has_daily_ghost = db.HasGhostReplay("daily:" + today_seed_key_, cart.id);

        total_coins_all_ += s.total_coins;
        total_plays_all_ += s.play_count;
    }
    if (leaderboard_center_.IsOpen()) {
        leaderboard_center_.RefreshLocalCache();
    }
}

void AsciiLobby::SetPalette(PaletteTheme theme, bool persist) {
    palette_ = theme;
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("palette", PaletteToString(palette_));
    }
}

void AsciiLobby::CyclePalette() {
    SetPalette(NextPalette(palette_), true);
    RetroAudio::Instance().Play(SfxId::MenuSelect);
    const UiTheme& theme = GetUiTheme(palette_);
    ShowToast(std::string(Tr(TextId::LobbyToastThemeSwitched)) + PaletteDisplayName(palette_), theme.accent_gold, 2.2f);
}

void AsciiLobby::ShowToast(const std::string& msg, Pixel color, float duration) {
    toast_msg_ = msg;
    toast_color_ = color;
    toast_timer_ = duration;
}

std::string AsciiLobby::GetSelectedGameId() const {
    if (cartridges_.empty()) return "";
    return cartridges_[selected_index_].id;
}

LobbyAction AsciiLobby::ConsumeAction() {
    LobbyAction act = pending_action_;
    pending_action_ = LobbyAction::None;
    return act;
}

void AsciiLobby::HandleInput(KeyCode key) {
    if (key == KeyCode::None) return;

    const KeyBindings& kb = KeyBindings::Instance();
    const UiTheme& theme = GetUiTheme(palette_);

    // v1.3.0: 全屏 6 页签排行榜与个人数据中心打开时全权接管输入
    if (leaderboard_center_.IsOpen()) {
        if (key == KeyCode::KeyT) {
            CyclePalette();
            return;
        }
        if (key == KeyCode::KeyG || key == KeyCode::F2) {
            I18n::Instance().ToggleLanguage(true);
            RetroAudio::Instance().Play(SfxId::MenuSelect);
            return;
        }
        leaderboard_center_.HandleInput(key);
        return;
    }

    int count = static_cast<int>(cartridges_.size());

    if (kb.Matches(key, ActionId::MoveUp)) {
        selected_index_ = (selected_index_ - 1 + count) % count;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }
    if (kb.Matches(key, ActionId::MoveDown)) {
        selected_index_ = (selected_index_ + 1) % count;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return;
    }
    if (kb.Matches(key, ActionId::ToggleTheme)) {
        CyclePalette();
        return;
    }
    if (kb.Matches(key, ActionId::ToggleLang)) {
        I18n::Instance().ToggleLanguage(true);
        RetroAudio::Instance().Play(SfxId::MenuSelect);
        ShowToast(std::string(Tr(TextId::LobbyToastLangSwitched)) + I18n::Instance().GetPreferenceDisplayName(), theme.accent_primary, 2.2f);
        return;
    }
    if (kb.Matches(key, ActionId::ToggleMute)) {
        RetroAudio::Instance().ToggleMute(true);
        bool muted = RetroAudio::Instance().IsMuted();
        if (!muted) RetroAudio::Instance().Play(SfxId::MenuSelect);
        ShowToast(muted ? Tr(TextId::LobbyToastAudioMuted) : Tr(TextId::LobbyToastAudioUnmuted),
                  muted ? theme.accent_warning : theme.accent_success, 2.2f);
        return;
    }
    if (kb.Matches(key, ActionId::ToggleDailyMode)) {
        daily_mode_ = !daily_mode_;
        today_seed_key_ = GetTodaySeedKey();
        bool disabled_supplies = false;
        if (daily_mode_ && ShopSystem::Instance().IsItemModeEnabled()) {
            ShopSystem::Instance().SetItemModeEnabled(false, true);
            CloudSyncWorker::Instance().NotifyProfileUpdated();
            disabled_supplies = true;
        }
        RefreshStats();
        RetroAudio::Instance().Play(SfxId::PowerToast);
        if (daily_mode_) {
            if (disabled_supplies) {
                ShowToast(std::string(Tr(TextId::LobbyToastDailyDisabledSupplies)) + " [" + today_seed_key_ + "]",
                          theme.accent_gold, 2.8f);
            } else {
                ShowToast(std::string(Tr(TextId::LobbyToastDailyOn)) + today_seed_key_, theme.accent_gold, 2.6f);
            }
        } else {
            ShowToast(Tr(TextId::LobbyToastDailyOff), theme.accent_primary, 2.2f);
        }
        return;
    }
    if (kb.Matches(key, ActionId::ToggleItemMode)) {
        bool now_on = ShopSystem::Instance().ToggleItemMode(true);
        bool disabled_daily = false;
        if (now_on && daily_mode_) {
            daily_mode_ = false;
            disabled_daily = true;
        }
        CloudSyncWorker::Instance().NotifyProfileUpdated();
        RefreshStats();
        RetroAudio::Instance().Play(SfxId::PowerToast);
        if (now_on) {
            ShowToast(disabled_daily ? Tr(TextId::LobbyToastSuppliesDisabledDaily)
                                     : Tr(TextId::LobbyToastSuppliesOn),
                      theme.accent_success, 2.6f);
        } else {
            ShowToast(Tr(TextId::LobbyToastSuppliesOff), theme.accent_primary, 2.2f);
        }
        return;
    }

    if (kb.Matches(key, ActionId::ActionPrimary) || key == KeyCode::Enter) {
        if (selected_index_ >= 0 && selected_index_ < count) {
            RetroAudio::Instance().Play(SfxId::MenuSelect);
            pending_action_ = cartridges_[selected_index_].action;
        }
        return;
    }

    switch (key) {
        case KeyCode::Key1:
            selected_index_ = 0;
            RetroAudio::Instance().Play(SfxId::MenuMove);
            break;
        case KeyCode::Key2:
            selected_index_ = 1;
            RetroAudio::Instance().Play(SfxId::MenuMove);
            break;
        case KeyCode::Key3:
            selected_index_ = 2;
            RetroAudio::Instance().Play(SfxId::MenuMove);
            break;
        case KeyCode::Key4:
            selected_index_ = 3;
            RetroAudio::Instance().Play(SfxId::MenuMove);
            break;
        case KeyCode::KeyL:
            RefreshStats();
            leaderboard_center_.Open(LeaderboardTab::Overall);
            RetroAudio::Instance().Play(SfxId::MenuSelect);
            break;
        case KeyCode::KeyY: {
            CloudSyncWorker& cloud = CloudSyncWorker::Instance();
            if (!cloud.IsConfigured()) {
                ShowToast(Tr(TextId::LobbyToastLocalOnly), theme.accent_warning, 3.0f);
            } else {
                LocalDatabase::Instance().QueueAllParamRecordsForSync();
                cloud.RequestPullArchive();
                if (LocalDatabase::Instance().IsProfileDirty()) {
                    cloud.NotifyProfileUpdated();
                }
                cloud.NotifyPendingSync();
                RetroAudio::Instance().Play(SfxId::PowerToast);
                ShowToast(std::string(Tr(TextId::LobbyToastSyncTriggered)) + cloud.GetEndpoint(), theme.accent_primary, 2.5f);
            }
            break;
        }
        case KeyCode::KeyQ:
        case KeyCode::Escape:
            pending_action_ = LobbyAction::Exit;
            break;
        default:
            break;
    }
}

void AsciiLobby::Update(float dt) {
    if (dt > 0.1f) dt = 0.1f;
    anim_time_ += dt;

    for (auto& star : stars_) {
        star.x -= star.speed * dt;
        if (star.x < 2.0f) {
            star.x = static_cast<float>(canvas_w_ - 3);
        }
    }

    if (toast_timer_ > 0.0f) {
        toast_timer_ -= dt;
        if (toast_timer_ <= 0.0f) {
            toast_timer_ = 0.0f;
            toast_msg_.clear();
        }
    }

    leaderboard_center_.Update(dt);

    stats_refresh_timer_ += dt;
    if (stats_refresh_timer_ >= 1.5f) {
        stats_refresh_timer_ = 0.0f;
        if (LocalDatabase::Instance().IsOpen()) {
            pending_sync_count_ = std::max(LocalDatabase::Instance().GetPendingParamSyncCount(),
                                           LocalDatabase::Instance().GetPendingSyncCount());
            for (auto& cart : cartridges_) {
                if (cart.play_count > 0) {
                    cart.synced = LocalDatabase::Instance().IsGameSynced(cart.id);
                }
            }
        }
    }
}

void AsciiLobby::DrawBackground(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(palette_);
    int term_rows = canvas.GetTerminalRows();
    canvas.Clear(theme.bg_canvas);

    // 统一单层柔和圆角/直角/ASCII 外框
    ui::DrawCard(canvas, 0, 0, canvas_w_, term_rows, theme.bg_canvas, theme.border_subtle);

    // 浅色 Soft Paper / GameBoy 主题禁用刺眼暗星，深色主题绘制柔和缓慢低眩光星点
    if (!theme.is_light) {
        for (size_t i = 0; i < stars_.size(); ++i) {
            const auto& s = stars_[i];
            int sx = static_cast<int>(s.x);
            int sy = static_cast<int>(s.y);
            if (sx <= 1 || sx >= canvas_w_ - 2 || sy <= 3 || sy >= canvas_h_ - 4) continue;
            float twinkle = 0.55f + 0.45f * std::sin(anim_time_ * 1.8f + static_cast<float>(i));
            float factor = (static_cast<float>(s.brightness) / 255.0f) * twinkle * 0.55f;
            canvas.SetPixel(sx, sy, BlendColor(theme.bg_canvas, theme.accent_primary, factor));
        }
    }
}

void AsciiLobby::DrawHeader(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(palette_);
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();

    // 顶部状态栏 (Row 1)：左=玩家徽章+钱包金币+模式三态胶囊，右=主题胶囊+音效+云端状态
    const ShopSystem& shop_sys = ShopSystem::Instance();
    const bool supplies_on = !daily_mode_ && shop_sys.IsItemModeEnabled();
    int live_wallet = shop_sys.GetWalletCoins();

    std::string player_tag = TruncateUtf8Cols(player_name_, 16);
    int cur_x = 2;
    cur_x += ui::DrawBadge(canvas, cur_x, 1, player_tag, theme.text_primary, theme.bg_badge, StyleBold);
    std::string coin_str = std::string(zh ? "  钱包 " : "  WALLET ") + std::to_string(live_wallet) + (zh ? "币" : "c");
    canvas.DrawTextRow(cur_x, 1, coin_str, theme.accent_gold, theme.bg_canvas, false, StyleBold);
    int left_end_x = cur_x + DisplayWidthUtf8(coin_str);

    // 三态模式胶囊：[DAILY] / [SUPPLIES ON] / [FREE]
    std::string mode_tag = daily_mode_
        ? (zh ? "每日挑战" : "DAILY")
        : (supplies_on ? std::string(Tr(TextId::LobbyModeSupplies)) : std::string(Tr(TextId::LobbyModeFree)));
    Pixel mode_fg = daily_mode_ ? theme.accent_gold : (supplies_on ? theme.accent_success : theme.text_muted);
    Pixel mode_bg = (daily_mode_ || supplies_on) ? theme.bg_badge : theme.bg_card;
    int mode_w = DisplayWidthUtf8(mode_tag) + 2;
    if (left_end_x + 2 + mode_w < canvas_w_ - 20) {
        left_end_x += 2;
        left_end_x += ui::DrawBadge(canvas, left_end_x, 1, mode_tag, mode_fg, mode_bg,
                                    (daily_mode_ || supplies_on) ? StyleBold : StyleNone);
    }

    std::string cloud_badge = cloud.GetStateLabel();
    if (pending_sync_count_ > 0) {
        cloud_badge += "(" + std::to_string(pending_sync_count_) + ")";
    }
    CloudState cs = cloud.GetState();
    Pixel cloud_col = (cs == CloudState::Online) ? theme.accent_success
                    : (cs == CloudState::Syncing ? theme.accent_primary
                    : (cs == CloudState::Offline ? theme.accent_warning : theme.text_muted));

    std::string sfx_tag = RetroAudio::Instance().IsMuted() ? (zh ? "静音" : "MUTE") : (zh ? "音效" : "SFX");
    std::string theme_tag = PaletteDisplayName(palette_);

    // 自右向左安放右侧状态徽章，避免窄屏撞击左侧玩家名
    int right_cursor = canvas_w_ - 2;
    int cloud_w = DisplayWidthUtf8(cloud_badge) + 2;
    if (right_cursor - cloud_w > left_end_x + 2) {
        right_cursor -= cloud_w;
        ui::DrawBadge(canvas, right_cursor, 1, cloud_badge, cloud_col, theme.bg_badge, StyleBold);
    }
    int sfx_w = DisplayWidthUtf8(sfx_tag) + 2;
    if (right_cursor - sfx_w - 1 > left_end_x + 2) {
        right_cursor -= (sfx_w + 1);
        ui::DrawBadge(canvas, right_cursor, 1, sfx_tag,
                      RetroAudio::Instance().IsMuted() ? theme.text_muted : theme.accent_success,
                      theme.bg_card, StyleNone);
    }
    int theme_w = DisplayWidthUtf8(theme_tag) + 2;
    if (right_cursor - theme_w - 1 > left_end_x + 2) {
        right_cursor -= (theme_w + 1);
        ui::DrawBadge(canvas, right_cursor, 1, theme_tag, theme.accent_primary, theme.bg_badge, StyleBold);
    }

    // 分隔线 (Row 2)
    ui::DrawDivider(canvas, 0, 2, canvas_w_, theme.border_subtle, theme.bg_canvas, true);

    bool use_wide_banner = (canvas_w_ >= 76 && canvas_h_ >= 44);
    if (use_wide_banner) {
        int art_rows = ui::DrawBannerArt(canvas, 3, 3, canvas_w_ - 6, theme, theme.bg_canvas);
        int sub_row = 3 + art_rows;
        std::string use_key = KeyBindings::Instance().GetKeyLabel(ActionId::UseItem);
        std::string sub;
        Pixel sub_col = theme.text_secondary;
        uint8_t sub_style = StyleDim;
        if (daily_mode_) {
            sub = std::string(zh ? "每日同种挑战 [" : "DAILY CHALLENGE [") + today_seed_key_ +
                  (zh ? "] · 公平同种 + 轨迹幽灵竞速（禁用物资）" : "] · SAME SEED + GHOST RACE (NO SUPPLIES)");
            sub_col = theme.accent_gold;
            sub_style = StyleBold;
        } else if (supplies_on) {
            sub = zh ? ("携带物资模式 · 局内按 [" + use_key + "] 发动专属道具（触发后为道具局，不计排位）")
                     : ("SUPPLIES MODE · Press [" + use_key + "] in-game to activate (Assisted runs unranked)");
            sub_col = theme.accent_success;
            sub_style = StyleBold;
        } else {
            sub = std::string(Tr(TextId::LobbySubtitle));
        }
        std::string sub_trim = TruncateUtf8Cols(sub, canvas_w_ - 6);
        int sub_col_x = std::max(3, (canvas_w_ - DisplayWidthUtf8(sub_trim)) / 2);
        canvas.DrawTextRow(sub_col_x, sub_row, sub_trim, sub_col, theme.bg_canvas, false, sub_style);
    } else {
        std::string compact = daily_mode_
            ? (std::string(zh ? "每日同种挑战 [" : "DAILY CHALLENGE [") + today_seed_key_ + "]")
            : (supplies_on
                ? std::string(zh ? "携带物资模式 · 四合一复古街机" : "SUPPLIES MODE · RETRO ARCADE 4-IN-1")
                : std::string(zh ? "终端复古街机 · 四合一" : "TERMINAL RETRO ARCADE · 4-IN-1"));
        Pixel compact_col = daily_mode_ ? theme.accent_gold
                          : (supplies_on ? theme.accent_success : theme.banner_rows[0]);
        ui::DrawSectionHeader(canvas, 3, 3, canvas_w_ - 6, compact,
                              compact_col, theme.border_subtle, theme.bg_canvas);
    }
}

void AsciiLobby::DrawCartridgeList(TerminalCanvas& canvas, int ox, int oy, int w, int h) {
    const UiTheme& theme = GetUiTheme(palette_);
    bool zh = I18n::Instance().IsZh();
    ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());

    int top_row = oy / 2;
    int h_rows = std::max(4, h / 2);
    ui::DrawCard(canvas, ox, top_row, w, h_rows,
                 theme.bg_panel, theme.border_panel,
                 Tr(TextId::LobbyCartridgesHeader), theme.text_primary, theme.bg_panel, false);

    int inner_top_row = top_row + 1;
    int inner_rows = std::max(4, h_rows - 2);
    int card_count = static_cast<int>(cartridges_.size());
    int slot_rows = std::max(1, inner_rows / card_count);

    for (int i = 0; i < card_count; ++i) {
        const auto& cart = cartridges_[i];
        bool selected = (i == selected_index_);
        Pixel accent = ThemeGameAccent(theme, cart.id);

        int r0 = inner_top_row + i * slot_rows;
        int rh = (i == card_count - 1) ? std::max(1, (inner_top_row + inner_rows) - r0)
                                       : std::max(1, slot_rows);
        int card_h_rows = (rh >= 3) ? (rh - 1) : rh;
        if (r0 >= top_row + h_rows - 1) continue;
        if (r0 + card_h_rows > top_row + h_rows - 1) {
            card_h_rows = (top_row + h_rows - 1) - r0;
        }
        if (card_h_rows <= 0) continue;

        Pixel fill_col = selected ? theme.bg_selected : theme.bg_card;
        ui::FillRows(canvas, ox + 2, r0, w - 4, card_h_rows, fill_col);

        // 左侧 1 列清晰色带（克制焦点强调，无闪烁跳动）
        for (int rr = 0; rr < card_h_rows; ++rr) {
            canvas.DrawTextRow(ox + 2, r0 + rr, g.v,
                               selected ? accent : theme.border_subtle, fill_col, false,
                               selected ? StyleBold : StyleDim);
        }

        // 稳态箭头指示器（无高频闪烁 >>）
        std::string prefix = selected ? (std::string(g.arrow) + " ") : "  ";
        std::string code_str = "[" + cart.code + "] ";
        std::string title_str = LocalizedCartTitle(cart.id);

        int text_x = ox + 4;
        int avail_w = std::max(8, w - 7);
        if (selected) {
            canvas.DrawTextRow(text_x, r0, prefix, accent, fill_col, false, StyleBold);
            int pw = DisplayWidthUtf8(prefix);
            canvas.DrawTextRow(text_x + pw, r0, code_str, accent, fill_col, false, StyleBold);
            int cw2 = DisplayWidthUtf8(code_str);
            canvas.DrawTextRow(text_x + pw + cw2, r0,
                               TruncateUtf8Cols(title_str, std::max(4, avail_w - pw - cw2)),
                               theme.text_primary, fill_col, false, StyleBold);
        } else {
            std::string line1 = prefix + code_str + title_str;
            canvas.DrawTextRow(text_x, r0, TruncateUtf8Cols(line1, avail_w),
                               theme.text_secondary, fill_col, false, StyleNone);
        }

        if (card_h_rows >= 2) {
            std::string line2 = (zh ? "  最高 " : "  HI ") + std::to_string(cart.high_score) +
                                " " + g.dot + (zh ? " 局数 " : " PLAYS ") + std::to_string(cart.play_count) +
                                " " + g.dot + (zh ? " 金币 " : " COINS ") + std::to_string(cart.total_coins);
            canvas.DrawTextRow(text_x, r0 + 1, TruncateUtf8Cols(line2, avail_w),
                               selected ? theme.text_secondary : theme.text_muted,
                               fill_col, false,
                               selected ? StyleNone : StyleDim);
        }
    }
}

void AsciiLobby::DrawPreviewSprite(TerminalCanvas& canvas, int px, int py, int pw, int ph, const std::string& game_id) {
    // 迷你像素屏幕保留沉稳深色底框，保证四款像素精灵在含 Soft Paper 浅色主题在内的全部 7 套主题下均清晰鲜明
    canvas.FillRect(px, py, pw, ph, Pixel{12, 16, 26});
    const UiTheme& theme = GetUiTheme(palette_);
    canvas.DrawRect(px, py, pw, ph, theme.border_subtle);

    int cx = px + pw / 2;
    int cy = py + ph / 2;
    int ground_y = py + ph - 3;

    if (game_id == "dino") {
        canvas.DrawLine(px + 2, ground_y, px + pw - 3, ground_y, colors::RetroGreen);
        int run_frame = static_cast<int>(anim_time_ * 8.0f) % 2;
        int jump_phase = static_cast<int>(anim_time_ * 3.0f) % 6;
        int jump_off = (jump_phase == 2 || jump_phase == 3) ? 4 : 0;

        int dx = px + std::max(4, pw / 4 - 4);
        int dy = ground_y - 10 - jump_off;
        const char** spr = (run_frame == 0) ? kMiniDino1 : kMiniDino2;
        for (int r = 0; r < 10; ++r) {
            for (int c = 0; c < 10; ++c) {
                if (spr[r][c] == '#') {
                    canvas.SetPixel(dx + c, dy + r, colors::RetroGreen);
                }
            }
        }
        int span = std::max(10, pw - 10);
        int cac_x = px + pw - 4 - (static_cast<int>(anim_time_ * 18.0f) % span);
        canvas.FillRect(cac_x, ground_y - 7, 2, 7, colors::AmberYellow);
        canvas.FillRect(cac_x - 2, ground_y - 5, 2, 2, colors::AmberYellow);
        canvas.FillRect(cac_x + 2, ground_y - 4, 2, 2, colors::AmberYellow);
    } else if (game_id == "snake") {
        int segs = 10;
        for (int i = 0; i < segs; ++i) {
            float t = anim_time_ * 3.2f - i * 0.35f;
            int sx = cx + static_cast<int>(std::sin(t) * std::min(12, pw / 3));
            int sy = cy + static_cast<int>(std::cos(t * 1.4f) * std::min(5, ph / 3));
            Pixel col = (i == 0) ? colors::White : Pixel{0, static_cast<uint8_t>(240 - i * 15), static_cast<uint8_t>(220 - i * 10)};
            canvas.FillRect(sx, sy, 2, 2, col);
        }
        bool glow = (static_cast<int>(anim_time_ * 6.0f) % 2 == 0);
        canvas.FillRect(px + pw - 9, py + 4, 2, 2, glow ? colors::CoinGold : colors::ClassicRed);
    } else if (game_id == "tetris") {
        int well_w = std::min(20, pw - 8);
        int well_x = cx - well_w / 2;
        canvas.DrawRect(well_x, py + 2, well_w, ph - 4, Pixel{68, 78, 98});
        canvas.FillRect(well_x + 2, ground_y - 2, 6, 2, colors::CyberCyan);
        canvas.FillRect(well_x + 8, ground_y - 2, 4, 2, colors::AmberYellow);
        canvas.FillRect(well_x + 12, ground_y - 4, 4, 4, colors::RetroGreen);
        int fall = static_cast<int>(anim_time_ * 6.0f) % std::max(4, ph - 10);
        int tx = cx - 3;
        int ty = py + 3 + fall;
        canvas.FillRect(tx, ty, 6, 2, colors::NeonPink);
        canvas.FillRect(tx + 2, ty + 2, 2, 2, colors::NeonPink);
    } else if (game_id == "mario") {
        canvas.FillRect(px + 1, py + 1, pw - 2, ph - 2, Pixel{42, 86, 168});
        canvas.FillRect(px + 1, ground_y, pw - 2, 2, colors::GroundBrown);

        int qx = cx + 4;
        int qy = ground_y - 12;
        int bump = (static_cast<int>(anim_time_ * 4.0f) % 4 == 1) ? -1 : 0;
        canvas.FillRect(qx, qy + bump, 5, 5, colors::CoinGold);
        canvas.SetPixel(qx + 2, qy + 1 + bump, colors::Black);
        canvas.SetPixel(qx + 2, qy + 3 + bump, colors::Black);
        if (bump != 0) {
            canvas.FillRect(qx + 1, qy - 5, 3, 3, colors::AmberYellow);
        }

        int mx = cx - 8;
        int my = ground_y - 8 + (bump != 0 ? -3 : 0);
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 7; ++c) {
                char ch = kMiniMario[r][c];
                if (ch == 'R') canvas.SetPixel(mx + c, my + r, colors::ClassicRed);
                else if (ch == 'S') canvas.SetPixel(mx + c, my + r, Pixel{255, 200, 145});
                else if (ch == 'K') canvas.SetPixel(mx + c, my + r, colors::Black);
                else if (ch == 'B') canvas.SetPixel(mx + c, my + r, colors::SkyBlue);
                else if (ch == 'N') canvas.SetPixel(mx + c, my + r, colors::GroundBrown);
            }
        }
    }
}

void AsciiLobby::DrawPreviewPanel(TerminalCanvas& canvas, int ox, int oy, int w, int h) {
    const UiTheme& theme = GetUiTheme(palette_);
    bool zh = I18n::Instance().IsZh();
    const auto& cart = cartridges_[selected_index_];
    Pixel accent = ThemeGameAccent(theme, cart.id);

    int top_row = oy / 2;
    int h_rows = std::max(4, h / 2);
    std::string header = std::string(Tr(TextId::LobbyPreviewPrefix)) + cart.id;
    ui::DrawCard(canvas, ox, top_row, w, h_rows,
                 theme.bg_panel, accent,
                 header, theme.text_on_accent, accent, true);

    int sprite_h = std::clamp((h * 44) / 100, 10, 20);
    if (sprite_h > h - 10) sprite_h = std::max(8, h - 10);
    sprite_h = (sprite_h & ~1);
    int sprite_y = (top_row + 1) * 2;
    DrawPreviewSprite(canvas, ox + 2, sprite_y, w - 4, sprite_h, cart.id);

    int info_row = (sprite_y + sprite_h) / 2 + 1;
    int max_row = top_row + h_rows - 2;
    int inner_w = std::max(8, w - 4);

    if (info_row <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(LocalizedCartTitle(cart.id), inner_w),
                           theme.text_primary, theme.bg_panel, false, StyleBold);
    }
    if (info_row <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(LocalizedCartSubtitle(cart.id), inner_w),
                           theme.text_secondary, theme.bg_panel, false, StyleNone);
    }
    if (info_row + 1 <= max_row) {
        ui::DrawDivider(canvas, ox, info_row++, w, theme.border_subtle, theme.bg_panel, true);
    }
    if (info_row <= max_row) {
        if (daily_mode_) {
            std::string dline;
            if (cart.has_daily_record) {
                dline = (zh ? "今日最佳: " : "DAILY PB: ") + std::to_string(cart.daily_high_score);
                if (cart.id == "mario" && cart.daily_cleared) {
                    dline += (zh ? "  通关 " : "  CLR ") + FormatDurationMs(cart.daily_best_time_ms);
                }
            } else {
                dline = zh ? "今日挑战: 尚无记录，首局冲榜！" : "DAILY PB: NO RUN YET TODAY";
            }
            canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(dline, inner_w),
                               theme.accent_gold, theme.bg_panel, false, StyleBold);
        } else {
            std::string stats_line = (zh ? "最高分: " : "BEST: ") + std::to_string(cart.high_score) +
                                     (zh ? "   局数: " : "   PLAYS: ") + std::to_string(cart.play_count) +
                                     (zh ? "   金币: " : "   COINS: ") + std::to_string(cart.total_coins);
            canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(stats_line, inner_w),
                               theme.accent_gold, theme.bg_panel, false, StyleBold);
        }
    }
    if (info_row <= max_row) {
        if (daily_mode_) {
            std::string gstatus = cart.has_daily_ghost
                ? (zh ? "幽灵竞速: [今日 PB 幽灵就绪] 进局自动竞速" : "GHOST: [DAILY PB READY] AUTO-RACE ON")
                : (zh ? "幽灵竞速: 自动录制，结束后可按导出键分享" : "GHOST: RECORDING (EXPORT .rghost AFTER)");
            canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(gstatus, inner_w),
                               cart.has_daily_ghost ? theme.accent_success : theme.accent_primary,
                               theme.bg_panel, false);
        } else {
            std::string sync_status = (cart.play_count == 0)
                ? (zh ? "云同步: 暂无游玩记录" : "SYNC: NO RECORD YET")
                : (cart.synced ? (zh ? "云同步: 已同步至云端" : "SYNC: CLOUD SYNCED")
                               : (zh ? "云同步: 待同步 (本地缓存)" : "SYNC: PENDING LOCAL OUTBOX"));
            Pixel sync_col = (cart.play_count == 0) ? theme.text_muted
                           : (cart.synced ? theme.accent_success : theme.accent_warning);
            canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(sync_status, inner_w),
                               sync_col, theme.bg_panel, false);
        }
    }
    if (info_row <= max_row) {
        ShopItemId item_id = ShopItemId::DinoFlamethrower;
        if (ShopSystem::TryFindItemForGame(cart.id, item_id)) {
            const ShopItemDef& def = ShopSystem::GetItemDef(item_id);
            const ShopSystem& shop_sys = ShopSystem::Instance();
            int ch = shop_sys.GetCharges(item_id);
            bool equip = !daily_mode_ && shop_sys.IsItemModeEnabled();
            std::string use_k = KeyBindings::Instance().GetKeyLabel(ActionId::UseItem);
            std::string shop_k = KeyBindings::Instance().GetKeyLabel(ActionId::OpenShop);
            std::string item_line;
            Pixel item_col = theme.text_secondary;
            if (daily_mode_) {
                item_line = std::string(zh ? "专属物资: " : "SUPPLY: ") + (zh ? def.name_zh : def.name_en) +
                            " x" + std::to_string(ch) + (zh ? " (每日禁用)" : " (Daily Off)");
                item_col = theme.text_muted;
            } else if (equip) {
                item_line = std::string(zh ? "携带物资: " : "EQUIPPED: ") + (zh ? def.name_zh : def.name_en) +
                            " x" + std::to_string(ch) + " [" + use_k + "]";
                item_col = (ch > 0) ? theme.accent_success : theme.accent_warning;
            } else {
                item_line = std::string(zh ? "专属物资: " : "SUPPLY: ") + (zh ? def.name_zh : def.name_en) +
                            " x" + std::to_string(ch) + (zh ? " ([" : " ([") + shop_k + (zh ? "]商店)" : "]Shop)");
                item_col = theme.text_secondary;
            }
            canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(item_line, inner_w),
                               item_col, theme.bg_panel, false, equip ? StyleBold : StyleNone);
        }
    }
    if (info_row + 1 <= max_row) {
        std::string kline = std::string(zh ? "操作: " : "KEYS: ") + DynamicCartControls(cart.id);
        canvas.DrawTextRow(ox + 2, info_row++, TruncateUtf8Cols(kline, inner_w),
                           theme.text_muted, theme.bg_panel, false, StyleDim);
    }
    // 底部克制微脉动 CTA 胶囊按钮
    if (max_row >= info_row) {
        int cta_row = max_row;
        bool soft_alt = (static_cast<int>(anim_time_ * 1.4f) % 2 == 0);
        Pixel pill_bg = soft_alt ? accent : theme.bg_selected;
        Pixel pill_fg = soft_alt ? theme.text_on_accent : theme.text_primary;
        std::string cta_text = TruncateUtf8Cols(Tr(TextId::LobbyInsertCoin), std::max(8, inner_w - 4));
        int pill_w = DisplayWidthUtf8(cta_text) + 2;
        int cta_x = ox + std::max(2, (w - pill_w) / 2);
        ui::DrawBadge(canvas, cta_x, cta_row, cta_text, pill_fg, pill_bg, StyleBold);
    }
}

void AsciiLobby::DrawFooter(TerminalCanvas& canvas) {
    const UiTheme& theme = GetUiTheme(palette_);
    int bottom_row = canvas.GetTerminalRows() - 2;
    if (bottom_row < 4) return;

    ui::DrawDivider(canvas, 0, bottom_row - 1, canvas_w_, theme.border_subtle, theme.bg_canvas, true);

    if (toast_timer_ > 0.0f && !toast_msg_.empty()) {
        ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
        std::string msg = std::string(g.check) + " " + toast_msg_;
        std::string trimmed = TruncateUtf8Cols(msg, canvas_w_ - 6);
        int col = std::max(2, (canvas_w_ - DisplayWidthUtf8(trimmed)) / 2);
        canvas.DrawTextRow(col, bottom_row, trimmed, toast_color_, theme.bg_canvas, false, StyleBold);
    } else {
        const KeyBindings& kb = KeyBindings::Instance();
        bool zh = I18n::Instance().IsZh();
        std::vector<ui::KeyHintItem> hints = {
            {"ENTER", zh ? "开玩" : "Play"},
            {kb.GetKeyLabel(ActionId::OpenShop), zh ? "商店" : "Shop"},
            {kb.GetKeyLabel(ActionId::ToggleItemMode), zh ? "物资" : "Items"},
            {"L", zh ? "榜单" : "Rank"},
            {kb.GetKeyLabel(ActionId::OpenSettings), zh ? "设置" : "Set"},
            {kb.GetKeyLabel(ActionId::ToggleDailyMode), zh ? "每日" : "Daily"},
            {kb.GetKeyLabel(ActionId::ToggleTheme), zh ? "主题" : "Theme"},
            {kb.GetKeyLabel(ActionId::ToggleLang), zh ? "中/EN" : "Lang"},
            {kb.GetKeyLabel(ActionId::OpenManual), zh ? "手册" : "Help"},
            {kb.GetKeyLabel(ActionId::BossKey), zh ? "老板" : "Boss"},
            {"Q", zh ? "退" : "Quit"}
        };
        ui::DrawKeyHintBar(canvas, 2, bottom_row, canvas_w_ - 4, hints, theme, theme.bg_canvas, true);
    }
}

void AsciiLobby::Render(TerminalCanvas& canvas) {
    canvas.SetPalette(palette_);

    if (leaderboard_center_.IsOpen()) {
        DrawBackground(canvas);
        leaderboard_center_.Render(canvas);
        return;
    }

    DrawBackground(canvas);
    DrawHeader(canvas);

    int body_top_row = (canvas_w_ >= 76 && canvas_h_ >= 44) ? 10 : 5;
    int body_bottom_row = canvas.GetTerminalRows() - 4;
    if (body_bottom_row < body_top_row + 3) {
        body_top_row = std::max(2, body_bottom_row - 3);
    }
    int body_h_rows = std::max(4, body_bottom_row - body_top_row + 1);
    int body_top = body_top_row * 2;
    int body_h = body_h_rows * 2;

    if (canvas_w_ >= 76) {
        int left_w = std::clamp((canvas_w_ * 45) / 100, 34, 52);
        int right_ox = 2 + left_w + 2;
        int right_w = canvas_w_ - right_ox - 2;
        DrawCartridgeList(canvas, 2, body_top, left_w, body_h);
        if (right_w >= 24) {
            DrawPreviewPanel(canvas, right_ox, body_top, right_w, body_h);
        }
    } else {
        DrawCartridgeList(canvas, 2, body_top, canvas_w_ - 4, body_h);
    }

    DrawFooter(canvas);
}

} // namespace retro
