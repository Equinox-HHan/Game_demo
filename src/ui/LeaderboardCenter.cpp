#include "ui/LeaderboardCenter.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"
#include "engine/GameplayConfig.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"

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
    if (diff < 60) {
        return std::to_string(diff) + (zh ? "秒前" : "s ago");
    }
    if (diff < 3600) {
        return std::to_string(diff / 60) + (zh ? "分前" : "m ago");
    }
    if (diff < 86400) {
        return std::to_string(diff / 3600) + (zh ? "时前" : "h ago");
    }
    return std::to_string(diff / 86400) + (zh ? "天前" : "d ago");
}

std::string FormatCacheStatus(bool configured, bool is_loading, int age_sec, const std::string& err, bool zh) {
    if (!configured) {
        return zh ? "纯本地模式" : "Local-Only";
    }
    if (is_loading) {
        return zh ? "同步中..." : "Syncing...";
    }
    if (age_sec >= 0) {
        return zh ? ("缓存 " + std::to_string(age_sec) + "s 前")
                  : ("Cached " + std::to_string(age_sec) + "s ago");
    }
    if (!err.empty()) {
        return zh ? "离线降级" : "Offline";
    }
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

    // Exit keys
    if (key == KeyCode::Escape || key == KeyCode::KeyL || key == KeyCode::KeyQ) {
        Close();
        audio.Play(SfxId::MenuMove);
        return true;
    }

    // Direct 1..6 tab selection
    if (key >= KeyCode::Key1 && key <= KeyCode::Key6) {
        int idx = static_cast<int>(key) - static_cast<int>(KeyCode::Key1);
        SetActiveTab(static_cast<LeaderboardTab>(idx));
        audio.Play(SfxId::MenuMove);
        return true;
    }

    // Scope toggle [W] (plus [Tab] only when BossKey is not bound to Tab)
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

    // Force refresh [R]
    if (key == KeyCode::KeyR && active_tab_ != LeaderboardTab::MyData) {
        RequestCurrentTabFetch(true);
        audio.Play(SfxId::MenuSelect);
        return true;
    }

    // Tab-specific navigation & filters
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
        if (key == KeyCode::KeyM && my_data_game_idx_ == 0) {
            if (my_data_dino_map_ == "medium") my_data_dino_map_ = "small";
            else if (my_data_dino_map_ == "small") my_data_dino_map_ = "large";
            else my_data_dino_map_ = "medium";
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

    // Left / Right tab switching on Leaderboard tabs (0..4)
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

    // Per-game parameter filters (Tabs 1..4)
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
        if (key == KeyCode::KeyM && gid == "dino") {
            if (f.map_size == "medium") f.map_size = "small";
            else if (f.map_size == "small") f.map_size = "large";
            else f.map_size = "medium";
            RefreshLocalCache();
            RequestCurrentTabFetch(false);
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (key == KeyCode::KeyS && gid != "mario") {
            // Medium -> Low -> High -> Extra High -> Medium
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
    bool zh = I18n::Instance().IsZh();
    WeekInfo week = GetCurrentUtc8WeekInfo();

    std::string week_str = week.week_id + (zh ? " · 重置 " : " · Reset ") +
                           FormatWeekCountdown(week.seconds_until_reset, zh);
    int week_w = DisplayWidthUtf8(week_str);

    std::string title = Tr(TextId::LbTitle);
    int max_title_w = std::max(12, ow - 6 - week_w - 2);
    std::string drawn_title = TruncateUtf8Cols(title, max_title_w);
    canvas.DrawTextRow(ox + 3, top_row, drawn_title, colors::CoinGold);
    if (ox + ow - 3 - week_w > ox + 3 + DisplayWidthUtf8(drawn_title) + 1) {
        canvas.DrawTextRow(ox + ow - 3 - week_w, top_row, week_str, colors::CyberCyan);
    }

    // Tab bar row
    int tab_row = top_row + 1;
    canvas.FillRect(ox + 2, tab_row * 2, ow - 4, 2, Pixel{14, 22, 40});
    bool compact_tabs = (ow < 72);
    int cur_x = ox + 3;
    for (int i = 0; i < static_cast<int>(LeaderboardTab::Count); ++i) {
        LeaderboardTab tab = static_cast<LeaderboardTab>(i);
        bool active = (tab == active_tab_);
        std::string label = "[" + std::to_string(i + 1) + "]" + LocalizedGameTabName(tab, compact_tabs);
        int lw = DisplayWidthUtf8(label);
        if (cur_x + lw >= ox + ow - 2) break;

        if (active) {
            canvas.FillRect(cur_x - 1, tab_row * 2, lw + 2, 2, Pixel{34, 62, 108});
            canvas.DrawTextRow(cur_x, tab_row, label, colors::CoinGold);
        } else {
            canvas.DrawTextRow(cur_x, tab_row, label, colors::LightGray);
        }
        cur_x += lw + (compact_tabs ? 1 : 2);
    }
}

void LeaderboardCenter::RenderOverallTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row) {
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    bool configured = cloud.IsConfigured();

    OverallBoardSnapshot snap;
    bool has_slot = cloud.GetOverallLeaderboardCached(scope_, snap);
    int age_sec = cloud.GetOverallCacheAgeSec(scope_);

    // Sub-header row
    std::string scope_tag = std::string("[ ") +
                            (scope_ == LeaderboardScope::Weekly ? Tr(TextId::LbScopeWeekly) : Tr(TextId::LbScopeAllTime)) +
                            " ]";
    std::string formula_tag = (ow >= 82)
        ? (zh ? " 方案A总榜 (0..1000 · 四游戏各25% · 标准排位)" : " Plan-A Overall (0..1000 · 25%/game · Std)")
        : (zh ? " 方案A (0..1000)" : " Plan-A (0..1000)");
    std::string cache_tag = FormatCacheStatus(configured, snap.is_loading, age_sec, snap.error, zh);
    int cache_w = DisplayWidthUtf8(cache_tag);

    canvas.DrawTextRow(ox + 3, start_row,
                       TruncateUtf8Cols(scope_tag + formula_tag, std::max(12, ow - 6 - cache_w - 1)),
                       scope_ == LeaderboardScope::Weekly ? colors::RetroGreen : colors::CoinGold);
    canvas.DrawTextRow(ox + ow - 3 - cache_w, start_row, cache_tag,
                       configured ? colors::CyberCyan : colors::Gray);

    int row = start_row + 1;
    if (row > end_row) return;

    // Offline / Unconfigured / Loading / Error fallback
    if (!configured || !has_slot || !snap.ok) {
        std::string msg;
        Pixel msg_col = colors::AmberYellow;
        if (!configured) {
            msg = Tr(TextId::LbOfflineHint);
        } else if (snap.is_loading) {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = colors::CyberCyan;
        } else if (!snap.error.empty()) {
            msg = (zh ? "云端暂不可用 (" : "Cloud unavailable (") + snap.error +
                  (zh ? ") — 显示本地标准排位成绩" : ") — showing local standard records");
        } else {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = colors::CyberCyan;
        }

        auto lines = WrapUtf8ByCols(msg, std::max(20, ow - 8), 2);
        for (const auto& l : lines) {
            if (row > end_row) break;
            canvas.DrawTextRow(ox + 4, row++, l, msg_col);
        }

        // Local standard PB summary (from cached snapshot, zero SQLite queries in Render)
        if (row + 2 <= end_row) {
            row++;
            std::string loc_hdr = zh ? "[ 本地标准排位最高分 (切至 [6] 我的数据 看完整参数矩阵) ]"
                                     : "[ Local Standard High Scores (Press [6] MY DATA for full matrix) ]";
            canvas.DrawTextRow(ox + 4, row++, TruncateUtf8Cols(loc_hdr, ow - 8), colors::CyberCyan);
            for (int i = 0; i < 4 && row <= end_row; ++i) {
                std::string gid = kGameIds[i];
                int pb = cached_std_pbs_[static_cast<size_t>(i)];
                std::ostringstream oss;
                oss << "  " << PadCols(gid, 8) << "  PB: " << pb;
                canvas.DrawTextRow(ox + 4, row++, TruncateUtf8Cols(oss.str(), ow - 8), colors::LightGray);
            }
        }
        return;
    }

    if (snap.entries.empty()) {
        int msg_row = std::min(row + 1, end_row);
        canvas.DrawTextRow(ox + 4, msg_row, TruncateUtf8Cols(Tr(TextId::LbEmptyHint), ow - 8), colors::LightGray);
        return;
    }

    // Table header
    bool wide = (ow >= 84);
    bool medium = (!wide && ow >= 64);
    int inner_w = ow - 6;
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
    canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(hdr, inner_w), colors::AmberYellow);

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
        if (is_me) {
            my_row_visible = true;
            canvas.FillRect(ox + 2, row * 2, ow - 4, 2, Pixel{24, 48, 68});
        }
        Pixel col = is_me ? colors::CoinGold
                  : (e.rank == 1 ? colors::RetroGreen : (e.rank <= 3 ? colors::CyberCyan : colors::White));
        canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(format_overall_row(e), inner_w), col);
    }

    if (snap.has_my_entry && !my_row_visible && row <= end_row) {
        canvas.FillRect(ox + 2, end_row * 2, ow - 4, 2, Pixel{26, 44, 72});
        canvas.DrawTextRow(ox + 3, end_row, TruncateUtf8Cols(format_overall_row(snap.my_entry), inner_w), colors::CoinGold);
    }
}

void LeaderboardCenter::RenderGameTab(TerminalCanvas& canvas,
                                      const std::string& game_id,
                                      int ox,
                                      int ow,
                                      int start_row,
                                      int end_row) {
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    bool configured = cloud.IsConfigured();

    RunParamKey filter = GetGameFilter(game_id);
    bool is_std = IsStandardRankedConfig(game_id, filter);

    GameBoardSnapshot snap;
    bool has_slot = cloud.GetGameLeaderboardCached(game_id, scope_, filter, snap);
    int age_sec = cloud.GetGameCacheAgeSec(game_id, scope_, filter);

    // Filter + Scope sub-header
    std::string scope_tag = (scope_ == LeaderboardScope::Weekly) ? Tr(TextId::LbScopeWeekly) : Tr(TextId::LbScopeAllTime);
    std::string param_desc;
    if (game_id == "mario") {
        param_desc = "1-1";
    } else if (game_id == "dino") {
        param_desc = ShortMapLabel(filter.map_size, zh) + "/" +
                     ShortSpeedLabel(filter.speed_tier) + "/" + filter.FormatAccelLabel();
    } else {
        param_desc = ShortSpeedLabel(filter.speed_tier) + "/" + filter.FormatAccelLabel();
    }
    std::string badge = "[" + scope_tag + "] [" +
                        std::string(is_std ? Tr(TextId::LbStandardBadge) : Tr(TextId::LbCustomBadge)) +
                        ": " + param_desc + "]";
    std::string filter_keys = (game_id == "dino")
        ? (zh ? " [M]图[S]速[F]α[0]标" : " [M]Map[S]Spd[F]a[0]Std")
        : (game_id == "mario" ? "" : (zh ? " [S]速[F]α[0]标" : " [S]Spd[F]a[0]Std"));
    std::string cache_tag = FormatCacheStatus(configured, snap.is_loading, age_sec, snap.error, zh);
    int cache_w = DisplayWidthUtf8(cache_tag);

    std::string left_meta = (ow >= 80) ? (badge + filter_keys) : badge;
    canvas.DrawTextRow(ox + 3, start_row,
                       TruncateUtf8Cols(left_meta, std::max(12, ow - 6 - cache_w - 1)),
                       is_std ? colors::RetroGreen : colors::AmberYellow);
    canvas.DrawTextRow(ox + ow - 3 - cache_w, start_row, cache_tag,
                       configured ? colors::CyberCyan : colors::Gray);

    int row = start_row + 1;
    if (row > end_row) return;

    if (!configured || !has_slot || !snap.ok) {
        std::string msg;
        Pixel msg_col = colors::AmberYellow;
        if (!configured) {
            msg = Tr(TextId::LbOfflineHint);
        } else if (snap.is_loading) {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = colors::CyberCyan;
        } else if (!snap.error.empty()) {
            msg = (zh ? "云端暂不可用 (" : "Cloud unavailable (") + snap.error + ")";
        } else {
            msg = Tr(TextId::LbSyncingHint);
            msg_col = colors::CyberCyan;
        }

        auto lines = WrapUtf8ByCols(msg, std::max(20, ow - 8), 2);
        for (const auto& l : lines) {
            if (row > end_row) break;
            canvas.DrawTextRow(ox + 4, row++, l, msg_col);
        }

        if (row + 1 <= end_row) {
            int local_pb = cached_active_game_pb_;
            std::string pb_line = (zh ? "本地该参数最佳成绩: " : "Local PB for this filter: ") +
                                  (local_pb > 0 ? std::to_string(local_pb) : "-");
            canvas.DrawTextRow(ox + 4, row + 1, TruncateUtf8Cols(pb_line, ow - 8), colors::CoinGold);
        }
        return;
    }

    if (snap.entries.empty()) {
        int msg_row = std::min(row + 1, end_row);
        canvas.DrawTextRow(ox + 4, msg_row, TruncateUtf8Cols(Tr(TextId::LbEmptyHint), ow - 8), colors::LightGray);
        return;
    }

    int inner_w = ow - 6;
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
    canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(hdr, inner_w), colors::AmberYellow);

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
        if (is_me) {
            my_row_visible = true;
            canvas.FillRect(ox + 2, row * 2, ow - 4, 2, Pixel{24, 48, 68});
        }
        Pixel col = is_me ? colors::CoinGold
                  : (e.rank == 1 ? colors::RetroGreen : (e.rank <= 3 ? colors::CyberCyan : colors::White));
        canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(format_game_row(e), inner_w), col);
    }

    if (snap.has_my_entry && !my_row_visible && row <= end_row) {
        canvas.FillRect(ox + 2, end_row * 2, ow - 4, 2, Pixel{26, 44, 72});
        canvas.DrawTextRow(ox + 3, end_row, TruncateUtf8Cols(format_game_row(snap.my_entry), inner_w), colors::CoinGold);
    }
}

void LeaderboardCenter::RenderMyDataTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row) {
    bool zh = I18n::Instance().IsZh();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();

    int inner_w = ow - 6;
    int row = start_row;

    // 1. Top Profile Card (uses cached local snapshot — zero SQLite queries in Render!)
    const std::string& nick = cached_nickname_;
    const std::string& pid = cached_public_id_;
    std::string state_lbl = cloud.GetStateLabel();
    std::string sync_ago = FormatLastSyncShort(cached_last_sync_at_, zh);

    int life_plays = cached_life_plays_;
    int life_coins = cached_life_coins_;
    int wk_plays = cached_wk_plays_;
    int wk_coins = cached_wk_coins_;

    std::string line1 = (zh ? "玩家: " : "Player: ") + nick + " (#" + pid + ")  [" + state_lbl + "]";
    std::string line1_r = (zh ? "上次同步: " : "Sync: ") + sync_ago;
    int r1w = DisplayWidthUtf8(line1_r);
    canvas.DrawTextRow(ox + 3, row, TruncateUtf8Cols(line1, std::max(14, inner_w - r1w - 1)), colors::CoinGold);
    if (ox + ow - 3 - r1w > ox + 3 + 16) {
        canvas.DrawTextRow(ox + ow - 3 - r1w, row, line1_r, colors::CyberCyan);
    }
    row++;
    if (row > end_row) return;

    std::string line2 = (zh ? "生涯: " : "Life: ") + std::to_string(life_plays) +
                        (zh ? "局 / " : "P / ") + std::to_string(life_coins) +
                        (zh ? "币  |  本周: " : "C  |  Week: ") + std::to_string(wk_plays) +
                        (zh ? "局 / " : "P / ") + std::to_string(wk_coins) + (zh ? "币" : "C");
    canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(line2, inner_w), colors::LightGray);
    if (row > end_row) return;

    // 2. Game & Map Selector Row
    std::string sel_gid = kGameIds[std::clamp(my_data_game_idx_, 0, 3)];
    std::ostringstream gbar;
    gbar << (zh ? "游戏: " : "Game: ");
    for (int i = 0; i < 4; ++i) {
        std::string gname = LocalizedGameTabName(static_cast<LeaderboardTab>(i + 1), ow < 68);
        if (i == my_data_game_idx_) {
            gbar << "[" << gname << "] ";
        } else {
            gbar << gname << " ";
        }
    }
    if (sel_gid == "dino") {
        gbar << (zh ? " | [M]地图:" : " | [M]Map:") << ShortMapLabel(my_data_dino_map_, zh);
    }
    std::string scope_s = (my_data_scope_ == LeaderboardScope::Weekly)
        ? (zh ? "[本周]" : "[WK]") : (zh ? "[历史]" : "[ALL]");
    int sw = DisplayWidthUtf8(scope_s);
    canvas.FillRect(ox + 2, row * 2, ow - 4, 2, Pixel{18, 30, 52});
    canvas.DrawTextRow(ox + 3, row, TruncateUtf8Cols(gbar.str(), std::max(14, inner_w - sw - 1)), colors::RetroGreen);
    canvas.DrawTextRow(ox + ow - 3 - sw, row, scope_s, colors::AmberYellow);
    row++;
    if (row > end_row) return;

    // 3A. Mario Dedicated Summary Card (uses cached snapshot)
    if (sel_gid == "mario") {
        last_max_col_offset_ = 0;
        my_data_col_offset_ = 0;

        const ParamRecord& life_m = cached_mario_life_;
        const ParamRecord& wk_m = cached_mario_week_;

        row++;
        if (row <= end_row) {
            std::string h = zh ? "  [ 像素马里奥 1-1 个人档案 (标准固定物理) ]"
                               : "  [ PIXEL MARIO 1-1 CAREER & WEEKLY CARD ]";
            canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(h, inner_w), colors::CyberCyan);
        }
        if (row <= end_row) {
            std::string l = (zh ? "  历史最高分 : " : "  All-Time Best : ") +
                            (life_m.high_score > 0 ? std::to_string(life_m.high_score) : "-") +
                            (zh ? "   |   本周最高分 : " : "   |   Weekly Best : ") +
                            (wk_m.high_score > 0 ? std::to_string(wk_m.high_score) : "-");
            canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(l, inner_w), colors::CoinGold);
        }
        if (row <= end_row) {
            std::string clr = life_m.best_cleared ? (zh ? "已通关 ★" : "CLEARED *") : (zh ? "未通关" : "NOT YET");
            std::string l = (zh ? "  1-1 通关状态: " : "  Stage Cleared : ") + clr;
            canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(l, inner_w),
                               life_m.best_cleared ? colors::RetroGreen : colors::LightGray);
        }
        if (row <= end_row) {
            std::string l = (zh ? "  累计局数/金币: " : "  Lifetime P/C  : ") +
                            std::to_string(life_m.play_count) + " / " + std::to_string(life_m.total_coins) +
                            (zh ? "   |   本周: " : "   |   Weekly: ") +
                            std::to_string(wk_m.play_count) + " / " + std::to_string(wk_m.total_coins);
            canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(l, inner_w), colors::White);
        }
        return;
    }

    // 3B. 2D Parameter High-Score Matrix (4 Speed Tiers x 9 Preset Accel a + Non-Preset Overflow)
    std::string target_map = (sel_gid == "dino") ? my_data_dino_map_ : "default";
    std::map<std::string, int> grid_pb; // "speed|bps" -> high_score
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

    const int label_w = 6; // "LOW  "
    const int col_w = (ow >= 82) ? 7 : 6;
    const int total_cols = static_cast<int>(kPresetAccelBps.size()); // 9
    int avail_for_cols = std::max(col_w, inner_w - label_w - 4);
    int vis_cols = std::clamp(avail_for_cols / col_w, 1, total_cols);
    last_max_col_offset_ = std::max(0, total_cols - vis_cols);
    my_data_col_offset_ = std::clamp(my_data_col_offset_, 0, last_max_col_offset_);

    // Matrix column header row
    if (row <= end_row) {
        std::string hdr = PadCols(zh ? "速度\\α" : "SPD\\a", label_w);
        hdr += (my_data_col_offset_ > 0) ? "<" : " ";
        for (int c = 0; c < vis_cols; ++c) {
            int bps = kPresetAccelBps[static_cast<size_t>(my_data_col_offset_ + c)];
            RunParamKey tmp{"default", "medium", bps};
            hdr += PadColsLeft(tmp.FormatAccelLabel(), col_w);
        }
        if (my_data_col_offset_ < last_max_col_offset_) hdr += " >";
        canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(hdr, inner_w), colors::AmberYellow);
    }

    // 4 Speed rows
    bool std_map_match = (sel_gid != "dino") || (target_map == "medium");
    for (int s = 0; s < 4 && row <= end_row; ++s) {
        std::string speed_key = kSpeedOrder[s];
        std::string line_prefix = PadCols(kSpeedShort[s], label_w) + " ";
        canvas.DrawTextRow(ox + 3, row, line_prefix, (s == 1) ? colors::CoinGold : colors::CyberCyan);

        int cx = ox + 3 + label_w + 1;
        for (int c = 0; c < vis_cols; ++c) {
            int bps = kPresetAccelBps[static_cast<size_t>(my_data_col_offset_ + c)];
            bool is_std_cell = std_map_match && (s == 1) && (bps == 100);
            std::string k = speed_key + "|" + std::to_string(bps);
            auto it = grid_pb.find(k);
            int val = (it != grid_pb.end()) ? it->second : 0;

            std::string cell_txt = (val > 0)
                ? (is_std_cell ? ("*" + std::to_string(val)) : std::to_string(val))
                : (is_std_cell ? "*-" : "-");
            Pixel cell_col = is_std_cell
                ? colors::CoinGold
                : (val > 0 ? colors::White : colors::DarkGray);
            if (is_std_cell) {
                canvas.FillRect(cx, row * 2, col_w, 2, Pixel{34, 46, 26});
            }
            canvas.DrawTextRow(cx, row, PadColsLeft(cell_txt, col_w), cell_col);
            cx += col_w;
        }
        row++;
    }

    // Standard legend & Non-preset CLI alpha overflow line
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
            canvas.DrawTextRow(ox + 3, row++, TruncateUtf8Cols(ov.str(), inner_w), colors::CyberCyan);
        } else if (row + 1 <= end_row) {
            std::string legend = zh ? "注: * 标记为标准排位配置 (参与总榜归一化)，按 [W] 切换历史/本周矩阵"
                                    : "Note: * marks Standard Ranked config (counts for Overall); [W] toggles All/Week";
            canvas.DrawTextRow(ox + 3, row + 1, TruncateUtf8Cols(legend, inner_w), colors::Gray);
        }
    }
}

void LeaderboardCenter::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    int cw = canvas.GetWidth();
    int ch = canvas.GetHeight();
    int ox = (cw >= 68) ? 2 : 0;
    int oy = (ch >= 28) ? 2 : 0;
    int ow = cw - ox * 2;
    int oh = (ch - oy * 2) & ~1;
    if (ow < 36 || oh < 16) return;

    canvas.FillRect(ox, oy, ow, oh, Pixel{8, 12, 24});
    canvas.DrawRect(ox, oy, ow, oh, colors::CyberCyan);
    if (ow >= 44 && oh >= 20) {
        canvas.DrawRect(ox + 1, oy + 1, ow - 2, oh - 2, Pixel{28, 52, 90});
    }

    int top_row = oy / 2 + 1;
    int bottom_row = (oy + oh) / 2 - 2;
    if (bottom_row <= top_row + 3) return;

    RenderHeaderAndTabs(canvas, ox, oy, ow, top_row);

    int body_start = top_row + 2;
    int toast_row = (!toast_msg_.empty() && bottom_row - 1 > body_start + 2) ? (bottom_row - 1) : -1;
    int body_end = (toast_row > 0) ? (toast_row - 1) : (bottom_row - 1);

    if (active_tab_ == LeaderboardTab::Overall) {
        RenderOverallTab(canvas, ox, ow, body_start, body_end);
    } else if (active_tab_ == LeaderboardTab::MyData) {
        RenderMyDataTab(canvas, ox, ow, body_start, body_end);
    } else {
        RenderGameTab(canvas, TabToGameId(active_tab_), ox, ow, body_start, body_end);
    }

    if (toast_row > 0) {
        int tw = DisplayWidthUtf8(toast_msg_);
        int tx = ox + std::max(3, (ow - tw) / 2);
        canvas.DrawTextRow(tx, toast_row, TruncateUtf8Cols(toast_msg_, ow - 6), toast_color_);
    }

    std::string foot = (active_tab_ == LeaderboardTab::MyData)
        ? Tr(TextId::LbFooterMyData)
        : Tr(TextId::LbFooterBoard);
    int fcol = ox + std::max(2, (ow - DisplayWidthUtf8(foot)) / 2);
    canvas.DrawTextRow(fcol, bottom_row, TruncateUtf8Cols(foot, ow - 4), colors::LightGray);
}

} // namespace retro
