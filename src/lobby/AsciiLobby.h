#pragma once

#include "engine/Color.h"
#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include "ui/LeaderboardCenter.h"
#include <string>
#include <vector>

namespace retro {

enum class LobbyAction {
    None = 0,
    LaunchDino,
    LaunchSnake,
    LaunchTetris,
    LaunchMario,
    Exit
};

struct CartridgeInfo {
    std::string id;
    std::string code;
    std::string title;
    std::string subtitle;
    std::string controls;
    Pixel accent;
    LobbyAction action;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    bool synced = false;
    int daily_high_score = 0;
    uint32_t daily_best_time_ms = 0;
    bool daily_cleared = false;
    bool has_daily_record = false;
    bool has_daily_ghost = false;
};

struct LobbyStar {
    float x = 0.0f;
    float y = 0.0f;
    float speed = 0.0f;
    uint8_t brightness = 120;
};

class AsciiLobby {
public:
    AsciiLobby();

    void Init(int canvas_w, int canvas_h);
    void OnResize(int new_w, int new_h);
    void RefreshStats();

    void HandleInput(KeyCode key);
    void Update(float dt);
    void Render(TerminalCanvas& canvas);

    LobbyAction ConsumeAction();
    PaletteTheme GetPalette() const { return palette_; }
    void SetPalette(PaletteTheme theme, bool persist = false);

    // 自动化无头自测辅助查询接口
    int GetSelectedIndex() const { return selected_index_; }
    bool IsLeaderboardOpen() const { return leaderboard_center_.IsOpen(); }
    LeaderboardCenter& GetLeaderboardCenter() { return leaderboard_center_; }
    bool IsDailyMode() const { return daily_mode_; }
    void SetDailyMode(bool enabled);
    std::string GetTodaySeed() const { return today_seed_key_; }
    std::string GetSelectedGameId() const;

private:
    void InitStars();
    void CyclePalette();
    void ShowToast(const std::string& msg, Pixel color, float duration = 2.4f);

    void DrawBackground(TerminalCanvas& canvas);
    void DrawHeader(TerminalCanvas& canvas);
    void DrawCartridgeList(TerminalCanvas& canvas, int ox, int oy, int w, int h);
    void DrawPreviewPanel(TerminalCanvas& canvas, int ox, int oy, int w, int h);
    void DrawPreviewSprite(TerminalCanvas& canvas, int px, int py, int pw, int ph, const std::string& game_id);
    void DrawFooter(TerminalCanvas& canvas);

    int canvas_w_ = 120;
    int canvas_h_ = 80;

    std::vector<CartridgeInfo> cartridges_;
    std::vector<LobbyStar> stars_;

    int selected_index_ = 0;
    PaletteTheme palette_ = PaletteTheme::Midnight;
    LobbyAction pending_action_ = LobbyAction::None;
    LeaderboardCenter leaderboard_center_;
    bool daily_mode_ = false;
    std::string today_seed_key_;

    std::string player_name_ = "RetroGeek";
    std::string device_short_ = "retro-local";
    int total_coins_all_ = 0;
    int wallet_coins_ = 0;
    int total_plays_all_ = 0;
    int pending_sync_count_ = 0;

    float anim_time_ = 0.0f;
    float stats_refresh_timer_ = 0.0f;

    std::string toast_msg_;
    Pixel toast_color_ = colors::RetroGreen;
    float toast_timer_ = 0.0f;
};

} // namespace retro
