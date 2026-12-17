#include "lobby/AsciiLobby.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"
#include "engine/GhostReplay.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>

namespace retro {

namespace {

// 宽屏像素块状 ASCII 大标题 (71 列宽 x 5 终端行)
const char* kWideBanner[] = {
    " ____  _____ _____ ____   ___     _    ____   ____    _    ____  _____ ",
    "|  _ \\| ____|_   _|  _ \\ / _ \\   / \\  |  _ \\ / ___|  / \\  |  _ \\| ____|",
    "| |_) |  _|   | | | |_) | | | | / _ \\ | |_) | |     / _ \\ | | | |  _|  ",
    "|  _ <| |___  | | |  _ <| |_| |/ ___ \\|  _ <| |___ / ___ \\| |_| | |___ ",
    "|_| \\_\\_____| |_| |_| \\_\\\\___//_/   \\_\\_| \\_\\\\____/_/   \\_\\____/|_____|"
};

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

std::string PadColsRight(const std::string& text, int target_cols) {
    std::string out = TruncateUtf8Cols(text, target_cols);
    int w = DisplayWidthUtf8(out);
    if (w < target_cols) {
        out.append(static_cast<size_t>(target_cols - w), ' ');
    }
    return out;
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
    show_leaderboard_ = false;
    today_seed_key_ = GetTodaySeedKey();

    if (LocalDatabase::Instance().IsOpen()) {
        std::string saved = LocalDatabase::Instance().GetConfig("palette", "nes");
        palette_ = PaletteFromString(saved);
    }

    InitStars();
    RefreshStats();
}

void AsciiLobby::SetDailyMode(bool enabled) {
    daily_mode_ = enabled;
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
    std::uniform_real_distribution<float> dist_spd(3.0f, 11.0f);
    std::uniform_int_distribution<int> dist_br(45, 130);

    int count = std::clamp((canvas_w_ * canvas_h_) / 260, 18, 48);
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
    pending_sync_count_ = db.GetPendingSyncCount();

    today_seed_key_ = GetTodaySeedKey();
    total_coins_all_ = 0;
    total_plays_all_ = 0;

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
    ShowToast(std::string(Tr(TextId::LobbyToastThemeSwitched)) + PaletteDisplayName(palette_), colors::CoinGold, 2.2f);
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

    // 排行榜覆盖层打开时，按 L/Esc/Enter/Space 关闭返回大厅
    if (show_leaderboard_) {
        if (key == KeyCode::KeyL || key == KeyCode::Escape ||
            key == KeyCode::Enter || key == KeyCode::Space || key == KeyCode::KeyQ) {
            show_leaderboard_ = false;
            RetroAudio::Instance().Play(SfxId::MenuMove);
        } else if (kb.Matches(key, ActionId::ToggleTheme)) {
            CyclePalette();
        } else if (kb.Matches(key, ActionId::ToggleLang)) {
            I18n::Instance().ToggleLanguage(true);
            RetroAudio::Instance().Play(SfxId::MenuSelect);
        }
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
        ShowToast(std::string(Tr(TextId::LobbyToastLangSwitched)) + I18n::Instance().GetPreferenceDisplayName(), colors::CyberCyan, 2.2f);
        return;
    }
    if (kb.Matches(key, ActionId::ToggleMute)) {
        RetroAudio::Instance().ToggleMute(true);
        bool muted = RetroAudio::Instance().IsMuted();
        if (!muted) RetroAudio::Instance().Play(SfxId::MenuSelect);
        ShowToast(muted ? Tr(TextId::LobbyToastAudioMuted) : Tr(TextId::LobbyToastAudioUnmuted),
                  muted ? colors::AmberYellow : colors::RetroGreen, 2.2f);
        return;
    }
    if (kb.Matches(key, ActionId::ToggleDailyMode)) {
        daily_mode_ = !daily_mode_;
        today_seed_key_ = GetTodaySeedKey();
        RefreshStats();
        RetroAudio::Instance().Play(SfxId::PowerToast);
        if (daily_mode_) {
            ShowToast(std::string(Tr(TextId::LobbyToastDailyOn)) + today_seed_key_, colors::CoinGold, 2.6f);
        } else {
            ShowToast(Tr(TextId::LobbyToastDailyOff), colors::CyberCyan, 2.2f);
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
            show_leaderboard_ = true;
            RetroAudio::Instance().Play(SfxId::MenuSelect);
            break;
        case KeyCode::KeyY: {
            CloudSyncWorker& cloud = CloudSyncWorker::Instance();
            if (!cloud.IsConfigured()) {
                ShowToast(Tr(TextId::LobbyToastLocalOnly), colors::AmberYellow, 3.0f);
            } else {
                LocalDatabase::Instance().QueueAllStatsForSync();
                cloud.NotifyPendingSync();
                RetroAudio::Instance().Play(SfxId::PowerToast);
                ShowToast(std::string(Tr(TextId::LobbyToastSyncTriggered)) + cloud.GetEndpoint(), colors::CyberCyan, 2.5f);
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

    stats_refresh_timer_ += dt;
    if (stats_refresh_timer_ >= 1.5f) {
        stats_refresh_timer_ = 0.0f;
        if (LocalDatabase::Instance().IsOpen()) {
            pending_sync_count_ = LocalDatabase::Instance().GetPendingSyncCount();
            for (auto& cart : cartridges_) {
                if (cart.play_count > 0) {
                    cart.synced = LocalDatabase::Instance().IsGameSynced(cart.id);
                }
            }
        }
    }
}

void AsciiLobby::DrawBackground(TerminalCanvas& canvas) {
    Pixel bg{10, 12, 22};
    canvas.Clear(bg);

    for (size_t i = 0; i < stars_.size(); ++i) {
        const auto& s = stars_[i];
        int sx = static_cast<int>(s.x);
        int sy = static_cast<int>(s.y);
        float twinkle = 0.7f + 0.3f * std::sin(anim_time_ * 3.0f + static_cast<float>(i));
        uint8_t v = static_cast<uint8_t>(std::clamp(s.brightness * twinkle, 25.0f, 170.0f));
        canvas.SetPixel(sx, sy, Pixel{static_cast<uint8_t>(v * 0.75f), static_cast<uint8_t>(v * 0.85f), v});
    }

    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, Pixel{38, 48, 74});
    canvas.DrawRect(1, 1, canvas_w_ - 2, canvas_h_ - 2, Pixel{24, 32, 52});

    int scan_x = static_cast<int>(std::fmod(anim_time_ * 42.0f, static_cast<float>(std::max(10, canvas_w_ - 4))));
    for (int x = 2; x < canvas_w_ - 2; ++x) {
        int dist = std::abs((x - 2) - scan_x);
        if (dist < 14) {
            float glow = 1.0f - (dist / 14.0f);
            Pixel c{
                static_cast<uint8_t>(20 + 20 * glow),
                static_cast<uint8_t>(140 + 115 * glow),
                static_cast<uint8_t>(180 + 75 * glow)
            };
            canvas.SetPixel(x, 2, c);
        } else {
            canvas.SetPixel(x, 2, Pixel{22, 42, 62});
        }
    }
}

void AsciiLobby::DrawHeader(TerminalCanvas& canvas) {
    bool zh = I18n::Instance().IsZh();
    std::string cloud_badge = CloudSyncWorker::Instance().GetStateLabel();
    if (pending_sync_count_ > 0) {
        cloud_badge += "(" + std::to_string(pending_sync_count_) + ")";
    }

    std::string left_info = std::string(zh ? "玩家:" : "PLAYER:") + player_name_ +
                            (zh ? "  金币:" : "  COINS:") + std::to_string(total_coins_all_);
    std::string sfx_tag = RetroAudio::Instance().IsMuted() ? (zh ? "静音" : "MUTE") : (zh ? "音效开" : "SFX");
    std::string right_info = std::string(zh ? "主题:" : "THEME:") + PaletteDisplayName(palette_) +
                             "  [" + sfx_tag + "]  " + cloud_badge;

    std::string left_trim = TruncateUtf8Cols(left_info, canvas_w_ / 2 - 2);
    canvas.DrawTextRow(3, 1, left_trim, colors::CyberCyan);
    int right_w = DisplayWidthUtf8(right_info);
    int rx = std::max(3, canvas_w_ - right_w - 3);
    if (rx > DisplayWidthUtf8(left_trim) + 4) {
        canvas.DrawTextRow(rx, 1, right_info, colors::AmberYellow);
    }

    bool use_wide_banner = (canvas_w_ >= 78 && canvas_h_ >= 44);
    if (use_wide_banner) {
        int banner_len = 71;
        int start_col = std::max(3, (canvas_w_ - banner_len) / 2);
        const Pixel row_colors[5] = {
            colors::CyberCyan,
            Pixel{40, 240, 210},
            colors::RetroGreen,
            colors::AmberYellow,
            colors::NeonPink
        };
        for (int i = 0; i < 5; ++i) {
            canvas.DrawTextRow(start_col, 3 + i, kWideBanner[i], row_colors[i]);
        }
        std::string sub = daily_mode_
            ? (std::string(zh ? "* 每日同种挑战 [" : "* DAILY CHALLENGE [") + today_seed_key_ +
               (zh ? "] - 公平同种 + 轨迹幽灵竞速 *" : "] - SAME SEED + GHOST RACE *"))
            : std::string(Tr(TextId::LobbySubtitle));
        int sub_col = std::max(3, (canvas_w_ - DisplayWidthUtf8(sub)) / 2);
        canvas.DrawTextRow(sub_col, 8, TruncateUtf8Cols(sub, canvas_w_ - 6),
                           daily_mode_ ? colors::CoinGold : colors::LightGray);
    } else {
        std::string compact = daily_mode_
            ? (std::string(zh ? "=== 每日同种挑战 [" : "=== DAILY CHALLENGE [") + today_seed_key_ + "] ===")
            : std::string(zh ? "=== 终端复古街机平台 (四合一) ===" : "=== TERMINAL RETRO ARCADE (4-IN-1) ===");
        int col = std::max(3, (canvas_w_ - DisplayWidthUtf8(compact)) / 2);
        canvas.DrawTextRow(col, 3, TruncateUtf8Cols(compact, canvas_w_ - 6),
                           daily_mode_ ? colors::CoinGold : colors::RetroGreen);
    }
}

void AsciiLobby::DrawCartridgeList(TerminalCanvas& canvas, int ox, int oy, int w, int h) {
    bool zh = I18n::Instance().IsZh();
    canvas.FillRect(ox, oy, w, h, Pixel{14, 18, 32});
    canvas.DrawRect(ox, oy, w, h, Pixel{50, 72, 110});

    int title_row = oy / 2;
    canvas.DrawTextRow(ox + 2, title_row, TruncateUtf8Cols(Tr(TextId::LobbyCartridgesHeader), w - 4),
                       colors::White, Pixel{30, 52, 88}, false);

    int inner_top = oy + 4;
    int inner_h = std::max(16, h - 6);
    int card_count = static_cast<int>(cartridges_.size());
    int card_slot_h = std::max(6, inner_h / card_count);

    for (int i = 0; i < card_count; ++i) {
        const auto& cart = cartridges_[i];
        bool selected = (i == selected_index_);

        int cy = inner_top + i * card_slot_h;
        int ch = std::max(5, card_slot_h - 2);
        if (cy + ch >= oy + h - 1) ch = (oy + h - 1) - cy;
        if (ch < 4) continue;

        Pixel fill_col = selected ? Pixel{26, 38, 64} : Pixel{18, 22, 38};
        Pixel border_col = selected ? cart.accent : Pixel{40, 50, 74};
        canvas.FillRect(ox + 2, cy, w - 4, ch, fill_col);
        canvas.DrawRect(ox + 2, cy, w - 4, ch, border_col);

        canvas.FillRect(ox + 3, cy + 1, 2, ch - 2, cart.accent);

        int text_row = (cy + 1) / 2;
        bool blink = (static_cast<int>(anim_time_ * 4.0f) % 2 == 0);
        std::string prefix = selected ? (blink ? ">> " : " > ") : "   ";
        std::string line1 = prefix + "[" + cart.code + "] " + LocalizedCartTitle(cart.id);
        canvas.DrawTextRow(ox + 6, text_row, TruncateUtf8Cols(line1, w - 9),
                           selected ? colors::White : colors::LightGray);

        if (ch >= 6) {
            std::string line2 = (zh ? "    最高:" : "    HI:") + std::to_string(cart.high_score) +
                                (zh ? "  局数:" : "  PLAYS:") + std::to_string(cart.play_count) +
                                (zh ? "  金币:" : "  COINS:") + std::to_string(cart.total_coins);
            canvas.DrawTextRow(ox + 6, text_row + 1, TruncateUtf8Cols(line2, w - 9),
                               selected ? cart.accent : colors::Gray);
        }
    }
}

void AsciiLobby::DrawPreviewSprite(TerminalCanvas& canvas, int px, int py, int pw, int ph, const std::string& game_id) {
    canvas.FillRect(px, py, pw, ph, Pixel{8, 10, 18});
    canvas.DrawRect(px, py, pw, ph, Pixel{42, 56, 86});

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
        canvas.DrawRect(well_x, py + 2, well_w, ph - 4, colors::DarkGray);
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
    bool zh = I18n::Instance().IsZh();
    const auto& cart = cartridges_[selected_index_];

    canvas.FillRect(ox, oy, w, h, Pixel{14, 18, 32});
    canvas.DrawRect(ox, oy, w, h, cart.accent);

    int title_row = oy / 2;
    std::string header = std::string(Tr(TextId::LobbyPreviewPrefix)) + cart.id + " ";
    canvas.DrawTextRow(ox + 2, title_row, TruncateUtf8Cols(header, w - 4), colors::Black, cart.accent, false);

    int sprite_h = std::clamp((h * 46) / 100, 12, 22);
    if (sprite_h > h - 10) sprite_h = std::max(8, h - 10);
    DrawPreviewSprite(canvas, ox + 2, oy + 4, w - 4, sprite_h, cart.id);

    int info_row = (oy + 4 + sprite_h + 2) / 2;
    int max_row = (oy + h - 2) / 2;
    int inner_w = w - 4;

    if (info_row <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row, TruncateUtf8Cols(LocalizedCartTitle(cart.id), inner_w), colors::White);
    }
    if (info_row + 1 <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row + 1, TruncateUtf8Cols(LocalizedCartSubtitle(cart.id), inner_w), colors::LightGray);
    }
    if (info_row + 3 <= max_row) {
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
            canvas.DrawTextRow(ox + 2, info_row + 3, TruncateUtf8Cols(dline, inner_w), colors::CoinGold);
        } else {
            std::string stats_line = (zh ? "最高分: " : "BEST: ") + std::to_string(cart.high_score) +
                                     (zh ? "   局数: " : "   PLAYS: ") + std::to_string(cart.play_count) +
                                     (zh ? "   金币: " : "   COINS: ") + std::to_string(cart.total_coins);
            canvas.DrawTextRow(ox + 2, info_row + 3, TruncateUtf8Cols(stats_line, inner_w), colors::CoinGold);
        }
    }
    if (info_row + 4 <= max_row) {
        if (daily_mode_) {
            std::string gstatus = cart.has_daily_ghost
                ? (zh ? "幽灵状态: [今日 PB 幽灵已就绪] 进局自动竞速" : "GHOST: [DAILY PB READY] AUTO-RACE ON")
                : (zh ? "幽灵状态: 本局自动录制，结束后可按导出键分享" : "GHOST: RECORDING RUN (EXPORT .rghost AFTER)");
            canvas.DrawTextRow(ox + 2, info_row + 4, TruncateUtf8Cols(gstatus, inner_w),
                               cart.has_daily_ghost ? colors::RetroGreen : colors::CyberCyan);
        } else {
            std::string sync_status = (cart.play_count == 0)
                ? (zh ? "云同步: 暂无游玩记录" : "SYNC: NO RECORD YET")
                : (cart.synced ? (zh ? "云同步: 已同步至云端" : "SYNC: CLOUD SYNCED")
                               : (zh ? "云同步: 待同步(本地缓存)" : "SYNC: PENDING LOCAL OUTBOX"));
            Pixel sync_col = cart.synced ? colors::RetroGreen : colors::AmberYellow;
            canvas.DrawTextRow(ox + 2, info_row + 4, TruncateUtf8Cols(sync_status, inner_w), sync_col);
        }
    }
    if (info_row + 6 <= max_row) {
        std::string kline = std::string(zh ? "按键: " : "KEYS: ") + DynamicCartControls(cart.id);
        canvas.DrawTextRow(ox + 2, info_row + 6, TruncateUtf8Cols(kline, inner_w), colors::CyberCyan);
    }
    if (info_row + 8 <= max_row) {
        bool blink = (static_cast<int>(anim_time_ * 3.0f) % 2 == 0);
        std::string cta = (blink ? ">>> " : "    ") + std::string(Tr(TextId::LobbyInsertCoin)) + (blink ? " <<<" : "    ");
        canvas.DrawTextRow(ox + 2, info_row + 8, TruncateUtf8Cols(cta, inner_w), cart.accent);
    }
}

void AsciiLobby::DrawFooter(TerminalCanvas& canvas) {
    int bottom_row = canvas.GetTerminalRows() - 2;
    if (bottom_row < 4) return;

    canvas.DrawLine(2, bottom_row * 2 - 2, canvas_w_ - 3, bottom_row * 2 - 2, Pixel{38, 48, 74});

    if (toast_timer_ > 0.0f && !toast_msg_.empty()) {
        std::string msg = "[*] " + toast_msg_;
        int col = std::max(3, (canvas_w_ - DisplayWidthUtf8(msg)) / 2);
        canvas.DrawTextRow(col, bottom_row, TruncateUtf8Cols(msg, canvas_w_ - 6), toast_color_);
    } else {
        const KeyBindings& kb = KeyBindings::Instance();
        bool zh = I18n::Instance().IsZh();
        std::string help =
            "[" + kb.GetKeyLabel(ActionId::MoveUp) + "/" + kb.GetKeyLabel(ActionId::MoveDown) + "]" + (zh ? "选 " : "Sel ") +
            "[ENTER]" + (zh ? "开玩 " : "Play ") +
            "[" + kb.GetKeyLabel(ActionId::ToggleDailyMode) + "]" + (zh ? "每日 " : "Daily ") +
            "[" + kb.GetKeyLabel(ActionId::OpenSettings) + "]" + (zh ? "设置 " : "Set ") +
            "[" + kb.GetKeyLabel(ActionId::OpenManual) + "]" + (zh ? "说明书 " : "Help ") +
            "[" + kb.GetKeyLabel(ActionId::ToggleLang) + "]" + (zh ? "中/EN " : "EN/中 ") +
            "[" + kb.GetKeyLabel(ActionId::ToggleTheme) + "]" + (zh ? "主题 " : "Theme ") +
            "[L]" + (zh ? "榜 " : "Rank ") +
            "[" + kb.GetKeyLabel(ActionId::BossKey) + "]" + (zh ? "老板键 " : "Boss ") +
            "[Q]" + (zh ? "退" : "Quit");
        int col = std::max(3, (canvas_w_ - DisplayWidthUtf8(help)) / 2);
        canvas.DrawTextRow(col, bottom_row, TruncateUtf8Cols(help, canvas_w_ - 6), colors::LightGray);
    }
}

void AsciiLobby::DrawLeaderboardOverlay(TerminalCanvas& canvas) {
    bool zh = I18n::Instance().IsZh();
    int ow = std::min(canvas_w_ - 8, 76);
    int oh = std::min(canvas_h_ - 8, 36) & ~1;
    int ox = (canvas_w_ - ow) / 2;
    int oy = ((canvas_h_ - oh) / 2) & ~1;

    canvas.FillRect(ox, oy, ow, oh, Pixel{10, 14, 26});
    canvas.DrawRect(ox, oy, ow, oh, colors::CoinGold);
    canvas.DrawRect(ox + 1, oy + 1, ow - 2, oh - 2, colors::AmberYellow);

    int r0 = oy / 2 + 1;
    std::string header = Tr(TextId::LobbyLeaderboardTitle);
    int hcol = ox + std::max(2, (ow - DisplayWidthUtf8(header)) / 2);
    canvas.DrawTextRow(hcol, r0, TruncateUtf8Cols(header, ow - 4), colors::CoinGold);

    std::string player_line = std::string(zh ? "玩家: " : "PLAYER: ") + player_name_ + " (" + device_short_ + "...)  " +
                              (zh ? "总金币: " : "COINS: ") + std::to_string(total_coins_all_) +
                              (zh ? "  总局数: " : "  PLAYS: ") + std::to_string(total_plays_all_);
    canvas.DrawTextRow(ox + 3, r0 + 2, TruncateUtf8Cols(player_line, ow - 6), colors::CyberCyan);

    std::string cols_hdr = zh
        ? (PadColsRight("游戏项目", 20) + PadColsRight("历史最高分", 13) + PadColsRight("局数", 8) + PadColsRight("金币", 8) + "同步状态")
        : "GAME                HIGH SCORE   PLAYS   COINS   CLOUD";
    canvas.DrawTextRow(ox + 3, r0 + 4, TruncateUtf8Cols(cols_hdr, ow - 6), colors::LightGray);
    canvas.DrawTextRow(ox + 3, r0 + 5, TruncateUtf8Cols("--------------------------------------------------------", ow - 6), colors::Gray);

    for (size_t i = 0; i < cartridges_.size(); ++i) {
        const auto& c = cartridges_[i];
        std::string sync_str = c.play_count == 0 ? "-" : (c.synced ? (zh ? "已同步" : "SYNCED") : (zh ? "待同步" : "PENDING"));
        std::string row = PadColsRight(LocalizedCartTitle(c.id), 20) +
                          PadColsRight(std::to_string(c.high_score), 13) +
                          PadColsRight(std::to_string(c.play_count), 8) +
                          PadColsRight(std::to_string(c.total_coins), 8) +
                          sync_str;
        canvas.DrawTextRow(ox + 3, r0 + 6 + static_cast<int>(i) * 2,
                           TruncateUtf8Cols(row, ow - 6), c.accent);
    }

    int foot_r = (oy + oh) / 2 - 2;
    std::string tip = Tr(TextId::LobbyLeaderboardCloseTip);
    int tcol = ox + std::max(2, (ow - DisplayWidthUtf8(tip)) / 2);
    canvas.DrawTextRow(tcol, foot_r, TruncateUtf8Cols(tip, ow - 4), colors::White);
}

void AsciiLobby::Render(TerminalCanvas& canvas) {
    canvas.SetPalette(palette_);

    DrawBackground(canvas);
    DrawHeader(canvas);

    int body_top = (canvas_w_ >= 78 && canvas_h_ >= 44) ? 20 : 10;
    int body_bottom = canvas_h_ - 6;
    int body_h = std::max(18, body_bottom - body_top);

    if (canvas_w_ >= 76) {
        int left_w = std::clamp((canvas_w_ * 46) / 100, 34, 54);
        int right_ox = 3 + left_w + 2;
        int right_w = canvas_w_ - right_ox - 3;
        DrawCartridgeList(canvas, 3, body_top, left_w, body_h);
        if (right_w >= 24) {
            DrawPreviewPanel(canvas, right_ox, body_top, right_w, body_h);
        }
    } else {
        DrawCartridgeList(canvas, 3, body_top, canvas_w_ - 6, body_h);
    }

    DrawFooter(canvas);

    if (show_leaderboard_) {
        DrawLeaderboardOverlay(canvas);
    }
}

} // namespace retro
