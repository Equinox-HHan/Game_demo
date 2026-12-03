#include "lobby/AsciiLobby.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>

namespace retro {

namespace {

// 宽屏像素块状 ASCII 大标题 (58 列宽 x 5 终端行)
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

std::string TruncateText(const std::string& s, int max_len) {
    if (max_len <= 0) return "";
    if (static_cast<int>(s.size()) <= max_len) return s;
    if (max_len <= 3) return s.substr(0, max_len);
    return s.substr(0, max_len - 3) + "...";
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

    // 从本地 SQLite 恢复上次保存的复古调色盘
    if (LocalDatabase::Instance().IsOpen()) {
        std::string saved = LocalDatabase::Instance().GetConfig("palette", "nes");
        palette_ = PaletteFromString(saved);
    }

    InitStars();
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

    total_coins_all_ = 0;
    total_plays_all_ = 0;

    for (auto& cart : cartridges_) {
        GameStats s = db.GetGameStats(cart.id);
        cart.high_score = s.high_score;
        cart.play_count = s.play_count;
        cart.total_coins = s.total_coins;
        cart.synced = (s.play_count > 0) && db.IsGameSynced(cart.id);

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
    ShowToast("THEME SWITCHED -> " + PaletteDisplayName(palette_), colors::CoinGold, 2.2f);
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

    // 排行榜覆盖层打开时，按 L/Esc/Enter/Space 关闭返回大厅
    if (show_leaderboard_) {
        if (key == KeyCode::KeyL || key == KeyCode::Escape ||
            key == KeyCode::Enter || key == KeyCode::Space || key == KeyCode::KeyQ) {
            show_leaderboard_ = false;
        } else if (key == KeyCode::KeyT) {
            CyclePalette();
        }
        return;
    }

    int count = static_cast<int>(cartridges_.size());
    switch (key) {
        case KeyCode::Up:
        case KeyCode::KeyW:
            selected_index_ = (selected_index_ - 1 + count) % count;
            break;
        case KeyCode::Down:
        case KeyCode::KeyS:
            selected_index_ = (selected_index_ + 1) % count;
            break;
        case KeyCode::Key1:
            selected_index_ = 0;
            break;
        case KeyCode::Key2:
            selected_index_ = 1;
            break;
        case KeyCode::Key3:
            selected_index_ = 2;
            break;
        case KeyCode::Key4:
            selected_index_ = 3;
            break;
        case KeyCode::Enter:
        case KeyCode::Space:
            if (selected_index_ >= 0 && selected_index_ < count) {
                pending_action_ = cartridges_[selected_index_].action;
            }
            break;
        case KeyCode::KeyT:
            CyclePalette();
            break;
        case KeyCode::KeyL:
            RefreshStats();
            show_leaderboard_ = true;
            break;
        case KeyCode::KeyY: {
            CloudSyncWorker& cloud = CloudSyncWorker::Instance();
            if (!cloud.IsConfigured()) {
                ShowToast("LOCAL-ONLY MODE: Run 'retro config set-url <url>' to bind cloud", colors::AmberYellow, 3.0f);
            } else {
                LocalDatabase::Instance().QueueAllStatsForSync();
                cloud.NotifyPendingSync();
                ShowToast("CLOUD SYNC TRIGGERED -> " + cloud.GetEndpoint(), colors::CyberCyan, 2.5f);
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

    // 每 1.5 秒温和刷新一次待同步计数（方便后台云线程完成后实时翻新状态）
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

    // 缓缓飘动的极客像素星空
    for (size_t i = 0; i < stars_.size(); ++i) {
        const auto& s = stars_[i];
        int sx = static_cast<int>(s.x);
        int sy = static_cast<int>(s.y);
        float twinkle = 0.7f + 0.3f * std::sin(anim_time_ * 3.0f + static_cast<float>(i));
        uint8_t v = static_cast<uint8_t>(std::clamp(s.brightness * twinkle, 25.0f, 170.0f));
        canvas.SetPixel(sx, sy, Pixel{static_cast<uint8_t>(v * 0.75f), static_cast<uint8_t>(v * 0.85f), v});
    }

    // 外层双线复古街机机台边框
    canvas.DrawRect(0, 0, canvas_w_, canvas_h_, Pixel{38, 48, 74});
    canvas.DrawRect(1, 1, canvas_w_ - 2, canvas_h_ - 2, Pixel{24, 32, 52});

    // 顶部霓虹呼吸扫描光带 (像素 y=2)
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
    // 第 1 终端行：系统状态顶栏
    std::string cloud_badge = CloudSyncWorker::Instance().GetStateLabel();
    if (pending_sync_count_ > 0) {
        cloud_badge += "(" + std::to_string(pending_sync_count_) + ")";
    }

    std::string left_info = "PLAYER:" + player_name_ + "  COINS:" + std::to_string(total_coins_all_);
    std::string right_info = "THEME:" + PaletteDisplayName(palette_) + "  CLOUD:" + cloud_badge;

    canvas.DrawTextRow(3, 1, TruncateText(left_info, canvas_w_ / 2 - 2), colors::CyberCyan);
    int rx = std::max(3, canvas_w_ - static_cast<int>(right_info.size()) - 3);
    if (rx > static_cast<int>(left_info.size()) + 4) {
        canvas.DrawTextRow(rx, 1, right_info, colors::AmberYellow);
    }

    // 标题区域：根据终端宽/高动态选择宽幅 ASCII Art 或紧凑徽标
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
        std::string sub = ":: TERMINAL 60FPS TRUECOLOR 4-IN-1 CARTRIDGE SYSTEM ::";
        int sub_col = std::max(3, (canvas_w_ - static_cast<int>(sub.size())) / 2);
        canvas.DrawTextRow(sub_col, 8, sub, colors::LightGray);
    } else {
        std::string compact = "=== TERMINAL RETRO ARCADE (4-IN-1) ===";
        int col = std::max(3, (canvas_w_ - static_cast<int>(compact.size())) / 2);
        canvas.DrawTextRow(col, 3, TruncateText(compact, canvas_w_ - 6), colors::RetroGreen);
    }
}

void AsciiLobby::DrawCartridgeList(TerminalCanvas& canvas, int ox, int oy, int w, int h) {
    // 面板底框
    canvas.FillRect(ox, oy, w, h, Pixel{14, 18, 32});
    canvas.DrawRect(ox, oy, w, h, Pixel{50, 72, 110});

    int title_row = oy / 2;
    canvas.DrawTextRow(ox + 2, title_row, " GAME CARTRIDGES [1-4] ", colors::White, Pixel{30, 52, 88}, false);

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

        // 左侧卡带色标竖条
        canvas.FillRect(ox + 3, cy + 1, 2, ch - 2, cart.accent);

        int text_row = (cy + 1) / 2;
        bool blink = (static_cast<int>(anim_time_ * 4.0f) % 2 == 0);
        std::string prefix = selected ? (blink ? ">> " : " > ") : "   ";
        std::string line1 = prefix + "[" + cart.code + "] " + cart.title;
        canvas.DrawTextRow(ox + 6, text_row, TruncateText(line1, w - 9),
                           selected ? colors::White : colors::LightGray);

        if (ch >= 6) {
            std::string line2 = "    HI:" + std::to_string(cart.high_score) +
                                "  PLAYS:" + std::to_string(cart.play_count) +
                                "  COINS:" + std::to_string(cart.total_coins);
            canvas.DrawTextRow(ox + 6, text_row + 1, TruncateText(line2, w - 9),
                               selected ? cart.accent : colors::Gray);
        }
    }
}

void AsciiLobby::DrawPreviewSprite(TerminalCanvas& canvas, int px, int py, int pw, int ph, const std::string& game_id) {
    // 像素视窗背景
    canvas.FillRect(px, py, pw, ph, Pixel{8, 10, 18});
    canvas.DrawRect(px, py, pw, ph, Pixel{42, 56, 86});

    int cx = px + pw / 2;
    int cy = py + ph / 2;
    int ground_y = py + ph - 3;

    if (game_id == "dino") {
        // 沙漠地面与移动仙人掌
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
        // 移动仙人掌
        int span = std::max(10, pw - 10);
        int cac_x = px + pw - 4 - (static_cast<int>(anim_time_ * 18.0f) % span);
        canvas.FillRect(cac_x, ground_y - 7, 2, 7, colors::AmberYellow);
        canvas.FillRect(cac_x - 2, ground_y - 5, 2, 2, colors::AmberYellow);
        canvas.FillRect(cac_x + 2, ground_y - 4, 2, 2, colors::AmberYellow);
    } else if (game_id == "snake") {
        // 游走的宝石贪吃蛇 + 闪烁金苹果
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
        // 霓虹下落 T 块与 I/O/L 堆叠
        int well_w = std::min(20, pw - 8);
        int well_x = cx - well_w / 2;
        canvas.DrawRect(well_x, py + 2, well_w, ph - 4, colors::DarkGray);
        // 底部已堆叠宝石块
        canvas.FillRect(well_x + 2, ground_y - 2, 6, 2, colors::CyberCyan);
        canvas.FillRect(well_x + 8, ground_y - 2, 4, 2, colors::AmberYellow);
        canvas.FillRect(well_x + 12, ground_y - 4, 4, 4, colors::RetroGreen);
        // 下落 T 块
        int fall = static_cast<int>(anim_time_ * 6.0f) % std::max(4, ph - 10);
        int tx = cx - 3;
        int ty = py + 3 + fall;
        canvas.FillRect(tx, ty, 6, 2, colors::NeonPink);
        canvas.FillRect(tx + 2, ty + 2, 2, 2, colors::NeonPink);
    } else if (game_id == "mario") {
        // 蓝天 + 红砖地 + 问号砖 + 跃动马里奥
        canvas.FillRect(px + 1, py + 1, pw - 2, ph - 2, Pixel{42, 86, 168});
        canvas.FillRect(px + 1, ground_y, pw - 2, 2, colors::GroundBrown);

        // 问号砖与金币弹跳
        int qx = cx + 4;
        int qy = ground_y - 12;
        int bump = (static_cast<int>(anim_time_ * 4.0f) % 4 == 1) ? -1 : 0;
        canvas.FillRect(qx, qy + bump, 5, 5, colors::CoinGold);
        canvas.SetPixel(qx + 2, qy + 1 + bump, colors::Black);
        canvas.SetPixel(qx + 2, qy + 3 + bump, colors::Black);
        if (bump != 0) {
            canvas.FillRect(qx + 1, qy - 5, 3, 3, colors::AmberYellow);
        }

        // 奔跑跳跃马里奥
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
    const auto& cart = cartridges_[selected_index_];

    canvas.FillRect(ox, oy, w, h, Pixel{14, 18, 32});
    canvas.DrawRect(ox, oy, w, h, cart.accent);

    int title_row = oy / 2;
    canvas.DrawTextRow(ox + 2, title_row, " LIVE PREVIEW // " + cart.id + " ", colors::Black, cart.accent, false);

    // 上半部分：动态精灵预览画框
    int sprite_h = std::clamp((h * 46) / 100, 12, 22);
    if (sprite_h > h - 10) sprite_h = std::max(8, h - 10);
    DrawPreviewSprite(canvas, ox + 2, oy + 4, w - 4, sprite_h, cart.id);

    // 下半部分：战绩详情与操控说明
    int info_row = (oy + 4 + sprite_h + 2) / 2;
    int max_row = (oy + h - 2) / 2;
    int inner_w = w - 4;

    if (info_row <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row, TruncateText(cart.title, inner_w), colors::White);
    }
    if (info_row + 1 <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row + 1, TruncateText(cart.subtitle, inner_w), colors::LightGray);
    }
    if (info_row + 3 <= max_row) {
        std::string stats_line = "BEST: " + std::to_string(cart.high_score) +
                                 "   PLAYS: " + std::to_string(cart.play_count) +
                                 "   COINS: " + std::to_string(cart.total_coins);
        canvas.DrawTextRow(ox + 2, info_row + 3, TruncateText(stats_line, inner_w), colors::CoinGold);
    }
    if (info_row + 4 <= max_row) {
        std::string sync_status = (cart.play_count == 0)
            ? "SYNC: NO RECORD YET"
            : (cart.synced ? "SYNC: CLOUD SYNCED" : "SYNC: PENDING LOCAL OUTBOX");
        Pixel sync_col = cart.synced ? colors::RetroGreen : colors::AmberYellow;
        canvas.DrawTextRow(ox + 2, info_row + 4, TruncateText(sync_status, inner_w), sync_col);
    }
    if (info_row + 6 <= max_row) {
        canvas.DrawTextRow(ox + 2, info_row + 6, TruncateText("KEYS: " + cart.controls, inner_w), colors::CyberCyan);
    }
    if (info_row + 8 <= max_row) {
        bool blink = (static_cast<int>(anim_time_ * 3.0f) % 2 == 0);
        std::string cta = blink ? ">>> PRESS [ENTER] OR [SPACE] TO INSERT COIN <<<"
                                : "    PRESS [ENTER] OR [SPACE] TO INSERT COIN    ";
        canvas.DrawTextRow(ox + 2, info_row + 8, TruncateText(cta, inner_w), cart.accent);
    }
}

void AsciiLobby::DrawFooter(TerminalCanvas& canvas) {
    int bottom_row = canvas.GetTerminalRows() - 2;
    if (bottom_row < 4) return;

    canvas.DrawLine(2, bottom_row * 2 - 2, canvas_w_ - 3, bottom_row * 2 - 2, Pixel{38, 48, 74});

    if (toast_timer_ > 0.0f && !toast_msg_.empty()) {
        std::string msg = "[*] " + toast_msg_;
        int col = std::max(3, (canvas_w_ - static_cast<int>(msg.size())) / 2);
        canvas.DrawTextRow(col, bottom_row, TruncateText(msg, canvas_w_ - 6), toast_color_);
    } else {
        std::string help = "[W/S] Select  [1-4] Quick  [ENTER] Play  [T] Theme  [L] Rank  [Y] Sync  [Q] Quit";
        int col = std::max(3, (canvas_w_ - static_cast<int>(help.size())) / 2);
        canvas.DrawTextRow(col, bottom_row, TruncateText(help, canvas_w_ - 6), colors::LightGray);
    }
}

void AsciiLobby::DrawLeaderboardOverlay(TerminalCanvas& canvas) {
    int ow = std::min(canvas_w_ - 8, 76);
    int oh = std::min(canvas_h_ - 8, 36);
    int ox = (canvas_w_ - ow) / 2;
    int oy = (canvas_h_ - oh) / 2;

    canvas.FillRect(ox, oy, ow, oh, Pixel{10, 14, 26});
    canvas.DrawRect(ox, oy, ow, oh, colors::CoinGold);
    canvas.DrawRect(ox + 1, oy + 1, ow - 2, oh - 2, colors::AmberYellow);

    int r0 = oy / 2 + 1;
    std::string header = "=== RETRO ARCADE HALL OF FAME (LOCAL PROFILE) ===";
    int hcol = ox + std::max(2, (ow - static_cast<int>(header.size())) / 2);
    canvas.DrawTextRow(hcol, r0, TruncateText(header, ow - 4), colors::CoinGold);

    std::string player_line = "PLAYER: " + player_name_ + " (" + device_short_ + "...)  TOTAL COINS: " +
                              std::to_string(total_coins_all_) + "  TOTAL PLAYS: " + std::to_string(total_plays_all_);
    canvas.DrawTextRow(ox + 3, r0 + 2, TruncateText(player_line, ow - 6), colors::CyberCyan);

    canvas.DrawTextRow(ox + 3, r0 + 4, TruncateText("GAME               HIGH SCORE   PLAYS   COINS   CLOUD", ow - 6), colors::LightGray);
    canvas.DrawTextRow(ox + 3, r0 + 5, TruncateText("-----------------------------------------------------", ow - 6), colors::Gray);

    for (size_t i = 0; i < cartridges_.size(); ++i) {
        const auto& c = cartridges_[i];
        std::ostringstream oss;
        std::string name = c.title;
        if (name.size() > 18) name.resize(18);
        oss << name;
        while (oss.str().size() < 19) oss << ' ';
        std::string hi = std::to_string(c.high_score);
        oss << hi;
        while (oss.str().size() < 32) oss << ' ';
        std::string pl = std::to_string(c.play_count);
        oss << pl;
        while (oss.str().size() < 40) oss << ' ';
        std::string co = std::to_string(c.total_coins);
        oss << co;
        while (oss.str().size() < 48) oss << ' ';
        oss << (c.play_count == 0 ? "-" : (c.synced ? "SYNCED" : "PENDING"));

        canvas.DrawTextRow(ox + 3, r0 + 6 + static_cast<int>(i) * 2,
                           TruncateText(oss.str(), ow - 6), c.accent);
    }

    int foot_r = (oy + oh) / 2 - 2;
    std::string tip = "CLI Global Top 10: run 'retro rank'  |  Press [L] or [ESC] to close";
    int tcol = ox + std::max(2, (ow - static_cast<int>(tip.size())) / 2);
    canvas.DrawTextRow(tcol, foot_r, TruncateText(tip, ow - 4), colors::White);
}

void AsciiLobby::Render(TerminalCanvas& canvas) {
    canvas.SetPalette(palette_);

    DrawBackground(canvas);
    DrawHeader(canvas);

    int body_top = (canvas_w_ >= 78 && canvas_h_ >= 44) ? 20 : 10;
    int body_bottom = canvas_h_ - 6;
    int body_h = std::max(18, body_bottom - body_top);

    if (canvas_w_ >= 76) {
        // 双栏宽屏街机布局：左侧卡带列表 + 右侧动态预览与详情
        int left_w = std::clamp((canvas_w_ * 46) / 100, 34, 54);
        int right_ox = 3 + left_w + 2;
        int right_w = canvas_w_ - right_ox - 3;
        DrawCartridgeList(canvas, 3, body_top, left_w, body_h);
        if (right_w >= 24) {
            DrawPreviewPanel(canvas, right_ox, body_top, right_w, body_h);
        }
    } else {
        // 紧凑窄屏布局：居中单栏卡带列表
        DrawCartridgeList(canvas, 3, body_top, canvas_w_ - 6, body_h);
    }

    DrawFooter(canvas);

    if (show_leaderboard_) {
        DrawLeaderboardOverlay(canvas);
    }
}

} // namespace retro
