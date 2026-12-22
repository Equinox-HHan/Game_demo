#include "ui/LeaderboardCenter.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"
#include "engine/GameplayConfig.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <map>
#include <sstream>

namespace retro {

namespace {

constexpr const char* kGameIds[4] = {"dino", "snake", "tetris", "mario"};
constexpr const char* kSpeedOrder[4] = {"low", "medium", "high", "extra_high"};
constexpr const char* kSpeedShort[4] = {"LOW", "MED", "HIGH", "XHGH"};
// Spec Section 5.7 [F] cycle order: 1.0x -> 0.0x -> 0.5x -> 0.75x -> 1.25x -> 1.5x -> 2.0x -> 2.5x -> 3.0x
constexpr int kFilterAlphaOrder[9] = {100, 0, 50, 75, 125, 150, 200, 250, 300};

std::string PadCols(const std::string& text, int target_cols) {
    std::string out = TruncateUtf8Cols(text, target_cols);
    int w = DisplayWidthUtf8(out);
    if (w < target_cols) {
        out.append(static_cast<size_t>(target_cols - w), ' ');
    }
    return out;
}

std::string PadColsLeft(const std::string& text, int target_cols) {
    std::string out = TruncateUtf8Cols(text, target_cols);
    int w = DisplayWidthUtf8(out);
    if (w < target_cols) {
        return std::string(static_cast<size_t>(target_cols - w), ' ') + out;
    }
    return out;
}

std::string ShortSpeedLabel(const std::string& tier) {
    if (tier == "low") return "Low";
    if (tier == "high") return "High";
    if (tier == "extra_high") return "XHigh";
    return "Med";
}

std::string ShortMapLabel(const std::string& map_size, bool zh) {
    if (map_size == "small") return zh ? "S图" : "S";
    if (map_size == "large") return zh ? "L图" : "L";
    return zh ? "M图" : "M";
}

std::string LocalizedGameTabName(LeaderboardTab tab, bool compact) {
    if (compact) {
        switch (tab) {
            case LeaderboardTab::Overall: return "ALL";
            case LeaderboardTab::Dino:    return "DIN";
            case LeaderboardTab::Snake:   return "SNK";
            case LeaderboardTab::Tetris:  return "TET";
            case LeaderboardTab::Mario:   return "MAR";
            case LeaderboardTab::MyData:  return "ME";
            default: return "";
        }
    }
    switch (tab) {
        case LeaderboardTab::Overall: return Tr(TextId::LbTabOverall);
        case LeaderboardTab::Dino:    return Tr(TextId::LbTabDino);
        case LeaderboardTab::Snake:   return Tr(TextId::LbTabSnake);
        case LeaderboardTab::Tetris:  return Tr(TextId::LbTabTetris);
        case LeaderboardTab::Mario:   return Tr(TextId::LbTabMario);
        case LeaderboardTab::MyData:  return Tr(TextId::LbTabMyData);
        default: return "";
    }
}

std::string FormatLastSyncShort(int64_t last_sync_at, bool zh) {
    if (last_sync_at <= 0) {
        return zh ? "从未同步" : "Never";
    }
    int64_t now = static_cast<int64_t>(std::time(nullptr));
    int64_t diff = std::max<int64_t>(0, now - last_sync_at);
    if (diff < 60) return std::to_string(diff) + (zh ? "秒前" : "s ago");
    if (diff < 3600) return std::to_string(diff / 60) + (zh ? "分前" : "m ago");
    if (diff < 86400) return std::to_string(diff / 3600) + (zh ? "时前" : "h ago");
    return std::to_string(diff / 86400) + (zh ? "天前" : "d ago");
}

std::string FormatCacheStatus(bool configured, bool is_loading, int age_sec, const std::string& err, bool zh) {
    if (!configured) return zh ? "纯本地模式" : "Local-Only";
    if (is_loading) return zh ? "同步中..." : "Syncing...";
    if (age_sec >= 0) {
        return zh ? ("缓存 " + std::to_string(age_sec) + "s 前")
                  : ("Cached " + std::to_string(age_sec) + "s ago");
    }
    if (!err.empty()) return zh ? "离线降级" : "Offline";
    return zh ? "待拉取" : "Ready";
}

} // namespace

LeaderboardCenter::LeaderboardCenter() {
    ResetFiltersToStandard();
}

void LeaderboardCenter::ResetFiltersToStandard() {
    for (int i = 0; i < 4; ++i) {
        game_filters_[static_cast<size_t>(i)] = StandardParamKeyForGame(kGameIds[i]);
    }
}

std::string LeaderboardCenter::TabToGameId(LeaderboardTab tab) {
    switch (tab) {
        case LeaderboardTab::Dino:   return "dino";
        case LeaderboardTab::Snake:  return "snake";
        case LeaderboardTab::Tetris: return "tetris";
        case LeaderboardTab::Mario:  return "mario";
        default: return "";
    }
}

int LeaderboardCenter::GameIdToFilterIndex(const std::string& game_id) {
    if (game_id == "dino") return 0;
    if (game_id == "snake") return 1;
    if (game_id == "tetris") return 2;
    if (game_id == "mario") return 3;
    return 0;
}

RunParamKey LeaderboardCenter::GetGameFilter(const std::string& game_id) const {
    return game_filters_[static_cast<size_t>(GameIdToFilterIndex(game_id))];
}

void LeaderboardCenter::ShowToast(const std::string& msg, Pixel color, float duration) {
    toast_msg_ = msg;
    toast_color_ = color;
    toast_timer_ = duration;
}

void LeaderboardCenter::RefreshLocalCache() {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) {
        cached_nickname_ = "RetroGeek";
        cached_public_id_ = "00000000";
        cached_last_sync_at_ = 0;
        cached_life_plays_ = 0;
        cached_life_coins_ = 0;
        cached_wk_plays_ = 0;
        cached_wk_coins_ = 0;
        cached_std_pbs_ = {0, 0, 0, 0};
        cached_active_game_pb_ = 0;
        cached_my_data_recs_.clear();
        cached_mario_life_ = ParamRecord{};
        cached_mario_week_ = ParamRecord{};
        return;
    }

    WeekInfo week = GetCurrentUtc8WeekInfo();
    cached_nickname_ = db.GetNickname();
    cached_public_id_ = db.GetPublicId();
    cached_last_sync_at_ = db.GetLastSyncAt();
    db.GetLifetimeSummary(cached_life_plays_, cached_life_coins_);
    db.GetWeeklySummary(week.week_id, cached_wk_plays_, cached_wk_coins_);
    for (int i = 0; i < 4; ++i) {
        cached_std_pbs_[static_cast<size_t>(i)] =
            db.GetParamHighScore(kGameIds[i], StandardParamKeyForGame(kGameIds[i]));
    }

    if (active_tab_ >= LeaderboardTab::Dino && active_tab_ <= LeaderboardTab::Mario) {
        std::string gid = TabToGameId(active_tab_);
        cached_active_game_pb_ = db.GetParamHighScore(gid, GetGameFilter(gid));
    } else {
        cached_active_game_pb_ = 0;
    }

    std::string sel_gid = kGameIds[std::clamp(my_data_game_idx_, 0, 3)];
    if (sel_gid == "mario") {
        auto life_m = db.GetPersonalRecords("mario");
        auto wk_m = db.GetWeeklyRecords(week.week_id, "mario");
        cached_mario_life_ = life_m.empty() ? ParamRecord{} : life_m.front();
        cached_mario_week_ = wk_m.empty() ? ParamRecord{} : wk_m.front();
        cached_my_data_recs_.clear();
    } else {
        cached_my_data_recs_ = (my_data_scope_ == LeaderboardScope::Weekly)
            ? db.GetWeeklyRecords(week.week_id, sel_gid)
            : db.GetPersonalRecords(sel_gid);
    }
}

void LeaderboardCenter::Open(LeaderboardTab initial_tab) {
    open_ = true;
    active_tab_ = initial_tab;
    toast_msg_.clear();
    toast_timer_ = 0.0f;
    my_data_col_offset_ = 0;
    local_refresh_timer_ = 0.0f;
    RefreshLocalCache();
    RequestCurrentTabFetch(false);
}

void LeaderboardCenter::Close() {
    open_ = false;
}

void LeaderboardCenter::SetActiveTab(LeaderboardTab tab) {
    int clamped = std::clamp(static_cast<int>(tab), 0, static_cast<int>(LeaderboardTab::Count) - 1);
    active_tab_ = static_cast<LeaderboardTab>(clamped);
    RefreshLocalCache();
    RequestCurrentTabFetch(false);
}

void LeaderboardCenter::SetScope(LeaderboardScope scope) {
    scope_ = scope;
    RefreshLocalCache();
    RequestCurrentTabFetch(false);
}

void LeaderboardCenter::RequestCurrentTabFetch(bool force) {
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    if (!cloud.IsConfigured()) {
        if (force) {
            ShowToast(Tr(TextId::LobbyToastLocalOnly), colors::AmberYellow, 2.8f);
        }
        return;
    }

    bool cooldown_blocked = false;
    bool dispatched = false;

    if (active_tab_ == LeaderboardTab::Overall) {
        dispatched = cloud.RequestOverallLeaderboardRefresh(scope_, force, &cooldown_blocked);
    } else if (active_tab_ != LeaderboardTab::MyData) {
        std::string gid = TabToGameId(active_tab_);
        dispatched = cloud.RequestGameLeaderboardRefresh(
            gid, scope_, GetGameFilter(gid), force, &cooldown_blocked);
    }

    if (force) {
        if (cooldown_blocked) {
            ShowToast(Tr(TextId::LbRefreshCooldown), colors::AmberYellow, 2.2f);
        } else if (dispatched) {
            ShowToast(Tr(TextId::LbRefreshing), colors::CyberCyan, 2.0f);
        }
    }
}

bool LeaderboardCenter::HandleInput(KeyCode key) {
    if (!open_ || key == KeyCode::None) return false;

    RetroAudio& audio = RetroAudio::Instance();

    if (key == KeyCode::Escape || key == KeyCode::KeyL || key == KeyCode::KeyQ) {
        Close();
        audio.Play(SfxId::MenuMove);
        return true;
    }

    if (key >= KeyCode::Key1 && key <= KeyCode::Key6) {
        int idx = static_cast<int>(key) - static_cast<int>(KeyCode::Key1);
        SetActiveTab(static_cast<LeaderboardTab>(idx));
        audio.Play(SfxId::MenuMove);
        return true;
    }

    bool tab_toggle_allowed = (key == KeyCode::Tab &&
                               KeyBindings::Instance().GetKey(ActionId::BossKey) != KeyCode::Tab);
    if (key == KeyCode::KeyW || tab_toggle_allowed) {
        if (active_tab_ == LeaderboardTab::MyData) {
            my_data_scope_ = (my_data_scope_ == LeaderboardScope::AllTime)
                ? LeaderboardScope::Weekly
                : LeaderboardScope::AllTime;
            RefreshLocalCache();
        } else {
            scope_ = (scope_ == LeaderboardScope::Weekly)
                ? LeaderboardScope::AllTime
                : LeaderboardScope::Weekly;
            RequestCurrentTabFetch(false);
        }
        audio.Play(SfxId::MenuSelect);
        return true;
    }

    if (key == KeyCode::KeyR && active_tab_ != LeaderboardTab::MyData) {
        RequestCurrentTabFetch(true);
        audio.Play(SfxId::MenuSelect);
        return true;
    }

    if (active_tab_ == LeaderboardTab::MyData) {
        if (key == KeyCode::Up) {
            my_data_game_idx_ = (my_data_game_idx_ + 3) % 4;
            my_data_col_offset_ = 0;
            RefreshLocalCache();
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::Down || key == KeyCode::KeyS) {
            my_data_game_idx_ = (my_data_game_idx_ + 1) % 4;
            my_data_col_offset_ = 0;
            RefreshLocalCache();
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::KeyM && (my_data_game_idx_ == 0 || my_data_game_idx_ == 1)) {
            std::string& map_ref = (my_data_game_idx_ == 0) ? my_data_dino_map_ : my_data_snake_map_;
            if (map_ref == "medium") map_ref = "small";
            else if (map_ref == "small") map_ref = "large";
            else map_ref = "medium";
            RefreshLocalCache();
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::Left || key == KeyCode::KeyA) {
            if (my_data_col_offset_ > 0) {
                my_data_col_offset_--;
            } else {
                SetActiveTab(LeaderboardTab::Mario);
            }
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::Right || key == KeyCode::KeyD) {
            if (my_data_col_offset_ < last_max_col_offset_) {
                my_data_col_offset_++;
            } else {
                SetActiveTab(LeaderboardTab::Overall);
            }
            audio.Play(SfxId::MenuMove);
            return true;
        }
        return true;
    }

    if (key == KeyCode::Left || key == KeyCode::KeyA) {
        int next = (static_cast<int>(active_tab_) - 1 + static_cast<int>(LeaderboardTab::Count))
                   % static_cast<int>(LeaderboardTab::Count);
        SetActiveTab(static_cast<LeaderboardTab>(next));
        audio.Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Right || key == KeyCode::KeyD) {
        int next = (static_cast<int>(active_tab_) + 1) % static_cast<int>(LeaderboardTab::Count);
        SetActiveTab(static_cast<LeaderboardTab>(next));
        audio.Play(SfxId::MenuMove);
        return true;
    }

    if (active_tab_ >= LeaderboardTab::Dino && active_tab_ <= LeaderboardTab::Mario) {
        std::string gid = TabToGameId(active_tab_);
        int fidx = GameIdToFilterIndex(gid);
        RunParamKey& f = game_filters_[static_cast<size_t>(fidx)];

        if (key == KeyCode::Key0) {
            f = StandardParamKeyForGame(gid);
            RefreshLocalCache();
            RequestCurrentTabFetch(false);
            audio.Play(SfxId::MenuSelect);
            return true;
        }
        if (key == KeyCode::KeyM && GameHasMapSize(gid)) {
            if (f.map_size == "medium") f.map_size = "small";
            else if (f.map_size == "small") f.map_size = "large";
            else f.map_size = "medium";
            RefreshLocalCache();
            RequestCurrentTabFetch(false);
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::KeyS && gid != "mario") {
            if (f.speed_tier == "medium") f.speed_tier = "low";
            else if (f.speed_tier == "low") f.speed_tier = "high";
            else if (f.speed_tier == "high") f.speed_tier = "extra_high";
            else f.speed_tier = "medium";
            RefreshLocalCache();
            RequestCurrentTabFetch(false);
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::KeyF && gid != "mario") {
            int pos = 0;
            for (int i = 0; i < 9; ++i) {
                if (kFilterAlphaOrder[i] == f.accel_bps) {
                    pos = i;
                    break;
                }
            }
            f.accel_bps = kFilterAlphaOrder[(pos + 1) % 9];
            RefreshLocalCache();
            RequestCurrentTabFetch(false);
            audio.Play(SfxId::MenuMove);
            return true;
        }
    }

    return true;
}

void LeaderboardCenter::Update(float dt) {
    if (!open_) return;
    local_refresh_timer_ += dt;
    if (local_refresh_timer_ >= 1.0f) {
        local_refresh_timer_ = 0.0f;
        RefreshLocalCache();
    }
    if (toast_timer_ > 0.0f) {
        toast_timer_ -= dt;
        if (toast_timer_ <= 0.0f) {
            toast_timer_ = 0.0f;
            toast_msg_.clear();
        }
    }
}

void LeaderboardCenter::RenderHeaderAndTabs(TerminalCanvas& canvas, int ox, int /*oy*/, int ow, int top_row) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    bool zh = I18n::Instance().IsZh();
    WeekInfo week = GetCurrentUtc8WeekInfo();

    std::string week_str = week.week_id + " " + g.dot + (zh ? " 重置 " : " Reset ") +
                           FormatWeekCountdown(week.seconds_until_reset, zh);
    int week_badge_w = DisplayWidthUtf8(week_str) + 2;

    std::string title = Tr(TextId::LbTitle);
    int max_title_w = std::max(12, ow - 6 - week_badge_w - 2);
    std::string drawn_title = TruncateUtf8Cols(title, max_title_w);
    canvas.DrawTextRow(ox + 2, top_row, drawn_title, theme.accent_gold, theme.bg_panel, false, StyleBold);
    if (ox + ow - 2 - week_badge_w > ox + 2 + DisplayWidthUtf8(drawn_title) + 1) {
        ui::DrawBadge(canvas, ox + ow - 2 - week_badge_w, top_row, week_str,
                      theme.accent_primary, theme.bg_badge, StyleBold);
    }

    // 现代胶囊标签栏 (Row top_row + 1)
    int tab_row = top_row + 1;
    ui::FillRows(canvas, ox + 1, tab_row, ow - 2, 1, theme.bg_card);
    bool compact_tabs = (ow < 74);
    int cur_x = ox + 2;
    for (int i = 0; i < static_cast<int>(LeaderboardTab::Count); ++i) {
        LeaderboardTab tab = static_cast<LeaderboardTab>(i);
        bool active = (tab == active_tab_);
        std::string label = "[" + std::to_string(i + 1) + "]" + LocalizedGameTabName(tab, compact_tabs);
        int lw = DisplayWidthUtf8(label);
        int pill_w = lw + (active ? 2 : 0);
        if (cur_x + pill_w >= ox + ow - 1) break;

        if (active) {
            cur_x += ui::DrawBadge(canvas, cur_x, tab_row, label,
                                   theme.text_on_accent, theme.accent_primary,
                                   static_cast<uint8_t>(StyleBold | StyleUnderline));
            cur_x += 1;
        } else {
            canvas.DrawTextRow(cur_x, tab_row, label, theme.text_secondary, theme.bg_card, false, StyleNone);
            cur_x += lw + (compact_tabs ? 1 : 2);
        }
    }
}

void LeaderboardCenter::RenderOverallTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    bool configured = cloud.IsConfigured();

    OverallBoardSnapshot snap;
    bool has_slot = cloud.GetOverallLeaderboardCached(scope_, snap);
    int age_sec = cloud.GetOverallCacheAgeSec(scope_);

    std::string scope_tag = std::string("[ ") +
                            (scope_ == LeaderboardScope::Weekly ? Tr(TextId::LbScopeWeekly) : Tr(TextId::LbScopeAllTime)) +
                            " ]";
    std::string formula_tag = (ow >= 82)
        ? (std::string(zh ? " 方案A总榜 (0..1000 " : " Plan-A Overall (0..1000 ") + g.dot +
           (zh ? " 四游戏各25% " : " 25%/game ") + g.dot + (zh ? " 标准排位)" : " Std)"))
        : (zh ? " 方案A (0..1000)" : " Plan-A (0..1000)");
    std::string cache_tag = FormatCacheStatus(configured, snap.is_loading, age_sec, snap.error, zh);
    int cache_w = DisplayWidthUtf8(cache_tag);

    canvas.DrawTextRow(ox + 2, start_row,
                       TruncateUtf8Cols(scope_tag + formula_tag, std::max(12, ow - 5 - cache_w - 1)),
                       scope_ == LeaderboardScope::Weekly ? theme.accent_success : theme.accent_gold,
                       theme.bg_panel, false, StyleBold);
    canvas.DrawTextRow(ox + ow - 2 - cache_w, start_row, cache_tag,
                       configured ? theme.accent_primary : theme.text_muted,
                       theme.bg_panel, false, StyleDim);

    int row = start_row + 1;
    if (row > end_row) return;

    if (!configured || !has_slot || !snap.ok) {
        std::string msg;
        Pixel msg_col = theme.accent_warning;
        if (!configured) {
            msg = Tr(TextId::LbOfflineHint);
        } else if (snap.is_loading) {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = theme.accent_primary;
        } else if (!snap.error.empty()) {
            msg = (zh ? "云端暂不可用 (" : "Cloud unavailable (") + snap.error +
                  (zh ? ") — 显示本地标准排位成绩" : ") — showing local standard records");
        } else {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = theme.accent_primary;
        }

        auto lines = WrapUtf8ByCols(msg, std::max(20, ow - 6), 2);
        for (const auto& l : lines) {
            if (row > end_row) break;
            canvas.DrawTextRow(ox + 3, row++, l, msg_col, theme.bg_panel, false);
        }

        if (row + 2 <= end_row) {
            row++;
            ui::DrawSectionHeader(canvas, ox + 2, row++, ow - 4,
                                  zh ? "本地标准排位最高分 ([6] 我的数据查看完整矩阵)"
                                     : "Local Standard High Scores ([6] MY DATA for full matrix)",
                                  theme.accent_primary, theme.border_subtle, theme.bg_panel);
            for (int i = 0; i < 4 && row <= end_row; ++i) {
                std::string gid = kGameIds[i];
                int pb = cached_std_pbs_[static_cast<size_t>(i)];
                Pixel stripe = (i % 2 == 1) ? theme.bg_card : theme.bg_panel;
                ui::FillRows(canvas, ox + 2, row, ow - 4, 1, stripe);
                std::ostringstream oss;
                oss << "  " << PadCols(gid, 10) << "PB: " << pb;
                canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(oss.str(), ow - 6),
                                   pb > 0 ? theme.text_primary : theme.text_muted, stripe, false,
                                   pb > 0 ? StyleBold : StyleDim);
            }
        }
        return;
    }

    if (snap.entries.empty()) {
        int msg_row = std::min(row + 1, end_row);
        canvas.DrawTextRow(ox + 3, msg_row, TruncateUtf8Cols(Tr(TextId::LbEmptyHint), ow - 6),
                           theme.text_secondary, theme.bg_panel, false);
        return;
    }

    bool wide = (ow >= 84);
    bool medium = (!wide && ow >= 64);
    int inner_w = ow - 4;
    std::string hdr;
    if (wide) {
        hdr = PadCols("RANK", 6) + PadCols(zh ? "玩家" : "PLAYER", 18) +
              PadColsLeft(zh ? "总分" : "OVERALL", 8) +
              PadColsLeft("DINO", 9) + PadColsLeft("SNAKE", 9) +
              PadColsLeft("TETRIS", 9) + PadColsLeft("MARIO", 9);
    } else if (medium) {
        hdr = PadCols("RNK", 5) + PadCols(zh ? "玩家" : "PLAYER", 15) +
              PadColsLeft("OVR", 6) +
              PadColsLeft("DIN", 7) + PadColsLeft("SNK", 7) +
              PadColsLeft("TET", 7) + PadColsLeft("MAR", 7);
    } else {
        hdr = PadCols("RNK", 5) + PadCols(zh ? "玩家" : "PLAYER", std::max(10, inner_w - 20)) +
              PadColsLeft("OVR", 7) + PadColsLeft("PLAY", 6);
    }
    canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(hdr, inner_w),
                       theme.accent_warning, theme.bg_panel, false, StyleBold);
    if (row < end_row) {
        ui::DrawDivider(canvas, ox, row++, ow, theme.border_subtle, theme.bg_panel, true);
    }

    const std::string& my_pid = cached_public_id_;
    bool my_row_visible = false;
    int max_rows = std::max(1, end_row - row + 1);
    bool reserve_my_pin = snap.has_my_entry && (snap.my_entry.rank > max_rows);
    int list_cap = reserve_my_pin ? std::max(1, max_rows - 1) : max_rows;

    auto format_overall_row = [&](const OverallRankEntry& e) -> std::string {
        std::string rstr = "#" + std::to_string(e.rank);
        std::string name = e.nickname;
        if (!my_pid.empty() && e.public_id == my_pid) name += "*";
        if (wide) {
            return PadCols(rstr, 6) + PadCols(name, 18) +
                   PadColsLeft(std::to_string(e.overall_score), 8) +
                   PadColsLeft(std::to_string(e.dino_score), 9) +
                   PadColsLeft(std::to_string(e.snake_score), 9) +
                   PadColsLeft(std::to_string(e.tetris_score), 9) +
                   PadColsLeft(std::to_string(e.mario_score), 9);
        }
        if (medium) {
            return PadCols(rstr, 5) + PadCols(name, 15) +
                   PadColsLeft(std::to_string(e.overall_score), 6) +
                   PadColsLeft(std::to_string(e.dino_score), 7) +
                   PadColsLeft(std::to_string(e.snake_score), 7) +
                   PadColsLeft(std::to_string(e.tetris_score), 7) +
                   PadColsLeft(std::to_string(e.mario_score), 7);
        }
        return PadCols(rstr, 5) + PadCols(name, std::max(10, inner_w - 20)) +
               PadColsLeft(std::to_string(e.overall_score), 7) +
               PadColsLeft(std::to_string(e.total_plays), 6);
    };

    for (size_t i = 0; i < snap.entries.size() && static_cast<int>(i) < list_cap; ++i) {
        const auto& e = snap.entries[i];
        bool is_me = (!my_pid.empty() && e.public_id == my_pid);
        Pixel row_bg = is_me ? theme.bg_selected : ((i % 2 == 1) ? theme.bg_card : theme.bg_panel);
        if (is_me) my_row_visible = true;
        if (row_bg != theme.bg_panel) {
            ui::FillRows(canvas, ox + 1, row, ow - 2, 1, row_bg);
        }
        Pixel col = is_me ? theme.accent_gold
                  : (e.rank == 1 ? theme.accent_success : (e.rank <= 3 ? theme.accent_primary : theme.text_primary));
        uint8_t st = (is_me || e.rank == 1) ? StyleBold : StyleNone;
        canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(format_overall_row(e), inner_w), col, row_bg, false, st);
    }

    if (snap.has_my_entry && !my_row_visible && row <= end_row) {
        ui::FillRows(canvas, ox + 1, end_row, ow - 2, 1, theme.bg_selected);
        canvas.DrawTextRow(ox + 2, end_row, TruncateUtf8Cols(format_overall_row(snap.my_entry), inner_w),
                           theme.accent_gold, theme.bg_selected, false, StyleBold);
    }
}

void LeaderboardCenter::RenderGameTab(TerminalCanvas& canvas,
                                      const std::string& game_id,
                                      int ox,
                                      int ow,
                                      int start_row,
                                      int end_row) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    bool configured = cloud.IsConfigured();

    RunParamKey filter = GetGameFilter(game_id);
    bool is_std = IsStandardRankedConfig(game_id, filter);

    GameBoardSnapshot snap;
    bool has_slot = cloud.GetGameLeaderboardCached(game_id, scope_, filter, snap);
    int age_sec = cloud.GetGameCacheAgeSec(game_id, scope_, filter);

    std::string scope_tag = (scope_ == LeaderboardScope::Weekly) ? Tr(TextId::LbScopeWeekly) : Tr(TextId::LbScopeAllTime);
    std::string param_desc;
    if (game_id == "mario") {
        param_desc = "1-1";
    } else if (GameHasMapSize(game_id)) {
        param_desc = ShortMapLabel(filter.map_size, zh) + "/" +
                     ShortSpeedLabel(filter.speed_tier) + "/" + filter.FormatAccelLabel();
    } else {
        param_desc = ShortSpeedLabel(filter.speed_tier) + "/" + filter.FormatAccelLabel();
    }
    std::string badge = "[" + scope_tag + "] [" +
                        std::string(is_std ? Tr(TextId::LbStandardBadge) : Tr(TextId::LbCustomBadge)) +
                        ": " + param_desc + "]";
    std::string filter_keys = GameHasMapSize(game_id)
        ? (zh ? " [M]图[S]速[F]α[0]标" : " [M]Map[S]Spd[F]a[0]Std")
        : (game_id == "mario" ? "" : (zh ? " [S]速[F]α[0]标" : " [S]Spd[F]a[0]Std"));
    std::string cache_tag = FormatCacheStatus(configured, snap.is_loading, age_sec, snap.error, zh);
    int cache_w = DisplayWidthUtf8(cache_tag);

    std::string left_meta = (ow >= 80) ? (badge + filter_keys) : badge;
    canvas.DrawTextRow(ox + 2, start_row,
                       TruncateUtf8Cols(left_meta, std::max(12, ow - 5 - cache_w - 1)),
                       is_std ? theme.accent_success : theme.accent_warning,
                       theme.bg_panel, false, StyleBold);
    canvas.DrawTextRow(ox + ow - 2 - cache_w, start_row, cache_tag,
                       configured ? theme.accent_primary : theme.text_muted,
                       theme.bg_panel, false, StyleDim);

    int row = start_row + 1;
    if (row > end_row) return;

    if (!configured || !has_slot || !snap.ok) {
        std::string msg;
        Pixel msg_col = theme.accent_warning;
        if (!configured) {
            msg = Tr(TextId::LbOfflineHint);
        } else if (snap.is_loading) {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = theme.accent_primary;
        } else if (!snap.error.empty()) {
            msg = (zh ? "云端暂不可用 (" : "Cloud unavailable (") + snap.error + ")";
        } else {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = theme.accent_primary;
        }

        auto lines = WrapUtf8ByCols(msg, std::max(20, ow - 6), 2);
        for (const auto& l : lines) {
            if (row > end_row) break;
            canvas.DrawTextRow(ox + 3, row++, l, msg_col, theme.bg_panel, false);
        }

        if (row + 1 <= end_row) {
            int local_pb = cached_active_game_pb_;
            std::string pb_line = (zh ? "本地该参数最佳成绩: " : "Local PB for this filter: ") +
                                  (local_pb > 0 ? std::to_string(local_pb) : "-");
            canvas.DrawTextRow(ox + 3, row + 1, TruncateUtf8Cols(pb_line, ow - 6),
                               theme.accent_gold, theme.bg_panel, false, StyleBold);
        }
        return;
    }

    if (snap.entries.empty()) {
        int msg_row = std::min(row + 1, end_row);
        canvas.DrawTextRow(ox + 3, msg_row, TruncateUtf8Cols(Tr(TextId::LbEmptyHint), ow - 6),
                           theme.text_secondary, theme.bg_panel, false);
        return;
    }

    int inner_w = ow - 4;
    bool wide = (ow >= 68);
    bool is_mario = (game_id == "mario");
    std::string hdr;
    if (wide) {
        hdr = PadCols("RANK", 6) + PadCols(zh ? "玩家" : "PLAYER", 22) +
              PadColsLeft(zh ? "最高分" : "SCORE", 11) +
              PadColsLeft(zh ? "局数" : "PLAYS", 8) +
              PadColsLeft(zh ? "金币" : "COINS", 8) +
              (is_mario ? PadColsLeft("CLR", 6) : "");
    } else {
        hdr = PadCols("RNK", 5) + PadCols(zh ? "玩家" : "PLAYER", std::max(10, inner_w - 22)) +
              PadColsLeft("SCORE", 9) + PadColsLeft("PLY", 6);
    }
    canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(hdr, inner_w),
                       theme.accent_warning, theme.bg_panel, false, StyleBold);
    if (row < end_row) {
        ui::DrawDivider(canvas, ox, row++, ow, theme.border_subtle, theme.bg_panel, true);
    }

    const std::string& my_pid = cached_public_id_;
    bool my_row_visible = false;
    int max_rows = std::max(1, end_row - row + 1);
    bool reserve_my_pin = snap.has_my_entry && (snap.my_entry.rank > max_rows);
    int list_cap = reserve_my_pin ? std::max(1, max_rows - 1) : max_rows;

    auto format_game_row = [&](const GameRankEntry& e) -> std::string {
        std::string rstr = "#" + std::to_string(e.rank);
        std::string name = e.nickname;
        if (!my_pid.empty() && e.public_id == my_pid) name += "*";
        if (wide) {
            return PadCols(rstr, 6) + PadCols(name, 22) +
                   PadColsLeft(std::to_string(e.high_score), 11) +
                   PadColsLeft(std::to_string(e.play_count), 8) +
                   PadColsLeft(std::to_string(e.total_coins), 8) +
                   (is_mario ? PadColsLeft(e.best_cleared ? "YES" : "-", 6) : "");
        }
        return PadCols(rstr, 5) + PadCols(name, std::max(10, inner_w - 22)) +
               PadColsLeft(std::to_string(e.high_score), 9) +
               PadColsLeft(std::to_string(e.play_count), 6);
    };

    for (size_t i = 0; i < snap.entries.size() && static_cast<int>(i) < list_cap; ++i) {
        const auto& e = snap.entries[i];
        bool is_me = (!my_pid.empty() && e.public_id == my_pid);
        Pixel row_bg = is_me ? theme.bg_selected : ((i % 2 == 1) ? theme.bg_card : theme.bg_panel);
        if (is_me) my_row_visible = true;
        if (row_bg != theme.bg_panel) {
            ui::FillRows(canvas, ox + 1, row, ow - 2, 1, row_bg);
        }
        Pixel col = is_me ? theme.accent_gold
                  : (e.rank == 1 ? theme.accent_success : (e.rank <= 3 ? theme.accent_primary : theme.text_primary));
        uint8_t st = (is_me || e.rank == 1) ? StyleBold : StyleNone;
        canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(format_game_row(e), inner_w), col, row_bg, false, st);
    }

    if (snap.has_my_entry && !my_row_visible && row <= end_row) {
        ui::FillRows(canvas, ox + 1, end_row, ow - 2, 1, theme.bg_selected);
        canvas.DrawTextRow(ox + 2, end_row, TruncateUtf8Cols(format_game_row(snap.my_entry), inner_w),
                           theme.accent_gold, theme.bg_selected, false, StyleBold);
    }
}

void LeaderboardCenter::RenderMyDataTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row) {
    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();

    int inner_w = ow - 4;
    int row = start_row;

    const std::string& nick = cached_nickname_;
    const std::string& pid = cached_public_id_;
    std::string state_lbl = cloud.GetStateLabel();
    std::string sync_ago = FormatLastSyncShort(cached_last_sync_at_, zh);

    std::string line1 = (zh ? "玩家: " : "Player: ") + nick + " (#" + pid + ")  [" + state_lbl + "]";
    std::string line1_r = (zh ? "同步: " : "Sync: ") + sync_ago;
    int r1w = DisplayWidthUtf8(line1_r);
    canvas.DrawTextRow(ox + 2, row, TruncateUtf8Cols(line1, std::max(14, inner_w - r1w - 1)),
                       theme.accent_gold, theme.bg_panel, false, StyleBold);
    if (ox + ow - 2 - r1w > ox + 2 + 16) {
        canvas.DrawTextRow(ox + ow - 2 - r1w, row, line1_r, theme.accent_primary, theme.bg_panel, false, StyleDim);
    }
    row++;
    if (row > end_row) return;

    std::string line2 = (zh ? "生涯: " : "Life: ") + std::to_string(cached_life_plays_) +
                        (zh ? "局 / " : "P / ") + std::to_string(cached_life_coins_) +
                        (zh ? "币  " : "C  ") + g.dot + (zh ? "  本周: " : "  Week: ") +
                        std::to_string(cached_wk_plays_) + (zh ? "局 / " : "P / ") +
                        std::to_string(cached_wk_coins_) + (zh ? "币" : "C");
    canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(line2, inner_w),
                       theme.text_secondary, theme.bg_panel, false);
    if (row > end_row) return;

    // 2. Game & Map Selector Bar
    std::string sel_gid = kGameIds[std::clamp(my_data_game_idx_, 0, 3)];
    std::ostringstream gbar;
    gbar << (zh ? "游戏: " : "Game: ");
    for (int i = 0; i < 4; ++i) {
        std::string gname = LocalizedGameTabName(static_cast<LeaderboardTab>(i + 1), ow < 68);
        if (i == my_data_game_idx_) gbar << "[" << gname << "] ";
        else gbar << gname << " ";
    }
    if (GameHasMapSize(sel_gid)) {
        const std::string& cur_map = (sel_gid == "dino") ? my_data_dino_map_ : my_data_snake_map_;
        gbar << "| " << (zh ? "[M]地图:" : "[M]Map:") << ShortMapLabel(cur_map, zh);
    }
    std::string scope_s = (my_data_scope_ == LeaderboardScope::Weekly)
        ? (zh ? "[本周]" : "[WK]") : (zh ? "[历史]" : "[ALL]");
    int sw = DisplayWidthUtf8(scope_s);
    ui::FillRows(canvas, ox + 1, row, ow - 2, 1, theme.bg_card);
    canvas.DrawTextRow(ox + 2, row, TruncateUtf8Cols(gbar.str(), std::max(14, inner_w - sw - 1)),
                       theme.accent_success, theme.bg_card, false, StyleBold);
    canvas.DrawTextRow(ox + ow - 2 - sw, row, scope_s, theme.accent_warning, theme.bg_card, false, StyleBold);
    row++;
    if (row > end_row) return;

    // 3A. Mario Dedicated Summary Card
    if (sel_gid == "mario") {
        last_max_col_offset_ = 0;
        my_data_col_offset_ = 0;

        const ParamRecord& life_m = cached_mario_life_;
        const ParamRecord& wk_m = cached_mario_week_;

        row++;
        if (row <= end_row) {
            ui::DrawSectionHeader(canvas, ox + 2, row++, inner_w,
                                  zh ? "像素马里奥 1-1 个人档案 (标准固定物理)"
                                     : "PIXEL MARIO 1-1 CAREER & WEEKLY CARD",
                                  theme.accent_primary, theme.border_subtle, theme.bg_panel);
        }
        if (row <= end_row) {
            std::string l = (zh ? "  历史最高分 : " : "  All-Time Best : ") +
                            (life_m.high_score > 0 ? std::to_string(life_m.high_score) : "-") +
                            (zh ? "   |   本周最高分 : " : "   |   Weekly Best : ") +
                            (wk_m.high_score > 0 ? std::to_string(wk_m.high_score) : "-");
            canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(l, inner_w),
                               theme.accent_gold, theme.bg_panel, false, StyleBold);
        }
        if (row <= end_row) {
            std::string clr = life_m.best_cleared ? (std::string(zh ? "已通关 " : "CLEARED ") + g.check)
                                                  : (zh ? "未通关" : "NOT YET");
            std::string l = (zh ? "  1-1 通关状态: " : "  Stage Cleared : ") + clr;
            canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(l, inner_w),
                               life_m.best_cleared ? theme.accent_success : theme.text_secondary,
                               theme.bg_panel, false,
                               life_m.best_cleared ? StyleBold : StyleNone);
        }
        if (row <= end_row) {
            std::string l = (zh ? "  累计局数/金币: " : "  Lifetime P/C  : ") +
                            std::to_string(life_m.play_count) + " / " + std::to_string(life_m.total_coins) +
                            (zh ? "   |   本周: " : "   |   Weekly: ") +
                            std::to_string(wk_m.play_count) + " / " + std::to_string(wk_m.total_coins);
            canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(l, inner_w),
                               theme.text_primary, theme.bg_panel, false);
        }
        return;
    }

    // 3B. 2D Parameter High-Score Matrix
    std::string target_map = (sel_gid == "dino") ? my_data_dino_map_
                           : ((sel_gid == "snake") ? my_data_snake_map_ : "default");
    std::map<std::string, int> grid_pb;
    std::vector<ParamRecord> custom_overflow;

    for (const auto& rec : cached_my_data_recs_) {
        if (rec.params.map_size != target_map) continue;
        if (IsPresetAccelBps(rec.params.accel_bps)) {
            std::string k = rec.params.speed_tier + "|" + std::to_string(rec.params.accel_bps);
            grid_pb[k] = std::max(grid_pb[k], rec.high_score);
        } else {
            custom_overflow.push_back(rec);
        }
    }

    const int label_w = 6;
    const int col_w = (ow >= 82) ? 7 : 6;
    const int total_cols = static_cast<int>(kPresetAccelBps.size());
    int avail_for_cols = std::max(col_w, inner_w - label_w - 4);
    int vis_cols = std::clamp(avail_for_cols / col_w, 1, total_cols);
    last_max_col_offset_ = std::max(0, total_cols - vis_cols);
    my_data_col_offset_ = std::clamp(my_data_col_offset_, 0, last_max_col_offset_);

    if (row <= end_row) {
        std::string hdr = PadCols(zh ? "速度\\α" : "SPD\\a", label_w);
        hdr += (my_data_col_offset_ > 0) ? "<" : " ";
        for (int c = 0; c < vis_cols; ++c) {
            int bps = kPresetAccelBps[static_cast<size_t>(my_data_col_offset_ + c)];
            RunParamKey tmp{"default", "medium", bps};
            hdr += PadColsLeft(tmp.FormatAccelLabel(), col_w);
        }
        if (my_data_col_offset_ < last_max_col_offset_) hdr += " >";
        canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(hdr, inner_w),
                           theme.accent_warning, theme.bg_panel, false, StyleBold);
    }

    bool std_map_match = !GameHasMapSize(sel_gid) || (target_map == "medium");
    for (int s = 0; s < 4 && row <= end_row; ++s) {
        std::string speed_key = kSpeedOrder[s];
        Pixel stripe = (s % 2 == 1) ? theme.bg_card : theme.bg_panel;
        if (stripe != theme.bg_panel) {
            ui::FillRows(canvas, ox + 1, row, ow - 2, 1, stripe);
        }
        std::string line_prefix = PadCols(kSpeedShort[s], label_w) + " ";
        canvas.DrawTextRow(ox + 2, row, line_prefix,
                           (s == 1) ? theme.accent_gold : theme.accent_primary, stripe, false,
                           (s == 1) ? StyleBold : StyleNone);

        int cx = ox + 2 + label_w + 1;
        for (int c = 0; c < vis_cols; ++c) {
            int bps = kPresetAccelBps[static_cast<size_t>(my_data_col_offset_ + c)];
            bool is_std_cell = std_map_match && (s == 1) && (bps == 100);
            std::string k = speed_key + "|" + std::to_string(bps);
            auto it = grid_pb.find(k);
            int val = (it != grid_pb.end()) ? it->second : 0;

            std::string cell_txt = (val > 0)
                ? (is_std_cell ? ("*" + std::to_string(val)) : std::to_string(val))
                : (is_std_cell ? "*-" : "-");
            Pixel cell_bg = is_std_cell ? theme.bg_selected : stripe;
            Pixel cell_col = is_std_cell
                ? theme.accent_gold
                : (val > 0 ? theme.text_primary : theme.text_muted);
            uint8_t cell_style = is_std_cell ? StyleBold : (val > 0 ? StyleNone : StyleDim);
            if (is_std_cell) {
                ui::FillRows(canvas, cx, row, col_w, 1, cell_bg);
            }
            canvas.DrawTextRow(cx, row, PadColsLeft(cell_txt, col_w), cell_col, cell_bg, false, cell_style);
            cx += col_w;
        }
        row++;
    }

    if (row <= end_row) {
        if (!custom_overflow.empty()) {
            std::ostringstream ov;
            ov << (zh ? "其他自定义α: " : "Other a: ");
            for (size_t i = 0; i < custom_overflow.size(); ++i) {
                if (i > 0) ov << "  ";
                ov << ShortSpeedLabel(custom_overflow[i].params.speed_tier) << "/"
                   << custom_overflow[i].params.FormatAccelLabel() << "="
                   << custom_overflow[i].high_score;
            }
            canvas.DrawTextRow(ox + 2, row++, TruncateUtf8Cols(ov.str(), inner_w),
                               theme.accent_primary, theme.bg_panel, false);
        } else if (row + 1 <= end_row) {
            std::string legend = zh ? "注: * 标记为标准排位配置 (参与总榜归一化)，按 [W] 切换历史/本周矩阵"
                                    : "Note: * marks Standard Ranked config (counts for Overall); [W] toggles All/Week";
            canvas.DrawTextRow(ox + 2, row + 1, TruncateUtf8Cols(legend, inner_w),
                               theme.text_muted, theme.bg_panel, false, StyleDim);
        }
    }
}

void LeaderboardCenter::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    int cw = canvas.GetWidth();
    int term_rows = canvas.GetTerminalRows();
    int ox = (cw >= 68) ? 2 : 0;
    int top_frame_row = (term_rows >= 14) ? 1 : 0;
    int ow = cw - ox * 2;
    int oh_rows = term_rows - top_frame_row * 2;
    if (ow < 36 || oh_rows < 8) return;

    ui::DrawCard(canvas, ox, top_frame_row, ow, oh_rows,
                 theme.bg_panel, theme.border_focus);

    int top_row = top_frame_row + 1;
    int footer_row = top_frame_row + oh_rows - 2;
    if (footer_row <= top_row + 3) return;

    RenderHeaderAndTabs(canvas, ox, top_frame_row * 2, ow, top_row);

    int body_start = top_row + 2;
    if (footer_row - body_start >= 5) {
        ui::DrawDivider(canvas, ox, body_start, ow, theme.border_subtle, theme.bg_panel, true);
        body_start++;
    }

    bool show_foot_div = (footer_row - body_start >= 4);
    int div_row = show_foot_div ? (footer_row - 1) : footer_row;
    int toast_row = (!toast_msg_.empty() && div_row - 1 > body_start + 1) ? (div_row - 1) : -1;
    int body_end = (toast_row > 0) ? (toast_row - 1) : (div_row - 1);

    if (active_tab_ == LeaderboardTab::Overall) {
        RenderOverallTab(canvas, ox, ow, body_start, body_end);
    } else if (active_tab_ == LeaderboardTab::MyData) {
        RenderMyDataTab(canvas, ox, ow, body_start, body_end);
    } else {
        RenderGameTab(canvas, TabToGameId(active_tab_), ox, ow, body_start, body_end);
    }

    if (toast_row > 0) {
        Pixel tcol = (toast_color_ == colors::AmberYellow) ? theme.accent_warning : theme.accent_primary;
        std::string trimmed = TruncateUtf8Cols(toast_msg_, ow - 4);
        int tx = ox + std::max(2, (ow - DisplayWidthUtf8(trimmed)) / 2);
        canvas.DrawTextRow(tx, toast_row, trimmed, tcol, theme.bg_panel, false, StyleBold);
    }

    if (show_foot_div) {
        ui::DrawDivider(canvas, ox, div_row, ow, theme.border_subtle, theme.bg_panel, true);
    }

    bool zh = I18n::Instance().IsZh();
    std::vector<ui::KeyHintItem> hints;
    if (active_tab_ == LeaderboardTab::MyData) {
        hints = {
            {"1-6", zh ? "切页" : "Tab"},
            {"UP/DOWN", zh ? "游戏" : "Game"},
            {"M", zh ? "地图" : "Map"},
            {"W", zh ? "历史/本周" : "All/Wk"},
            {"L/R", zh ? "滚列" : "Cols"},
            {"ESC/L", zh ? "关闭" : "Close"}
        };
    } else {
        hints = {
            {"1-6/L/R", zh ? "切页" : "Tab"},
            {"W", zh ? "周/历史" : "Wk/All"},
            {"R", zh ? "强刷" : "Refresh"},
            {"ESC/L", zh ? "关闭" : "Close"}
        };
    }
    ui::DrawKeyHintBar(canvas, ox + 2, footer_row, ow - 4, hints, theme, theme.bg_panel, true);
}

} // namespace retro
