#pragma once

#include "db/CloudTypes.h"
#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include <array>
#include <string>
#include <vector>

namespace retro {

enum class LeaderboardTab : int {
    Overall = 0,
    Dino = 1,
    Snake = 2,
    Tetris = 3,
    Mario = 4,
    MyData = 5,
    Count = 6
};

class LeaderboardCenter {
public:
    LeaderboardCenter();

    void Open(LeaderboardTab initial_tab = LeaderboardTab::Overall);
    void Close();
    bool IsOpen() const { return open_; }

    // 处理键盘输入；返回 true 表示事件被消费
    bool HandleInput(KeyCode key);
    void Update(float dt);
    void Render(TerminalCanvas& canvas);

    // 查询与无头自测辅助接口
    LeaderboardTab GetActiveTab() const { return active_tab_; }
    void SetActiveTab(LeaderboardTab tab);
    LeaderboardScope GetScope() const { return scope_; }
    void SetScope(LeaderboardScope scope);
    RunParamKey GetGameFilter(const std::string& game_id) const;
    int GetMyDataGameIndex() const { return my_data_game_idx_; }
    std::string GetMyDataDinoMap() const { return my_data_dino_map_; }
    std::string GetMyDataSnakeMap() const { return my_data_snake_map_; }
    const std::string& GetToastMessage() const { return toast_msg_; }

    // 触发当前页签缓存检查或手动强刷
    void RequestCurrentTabFetch(bool force);
    void RefreshLocalCache();

private:
    static std::string TabToGameId(LeaderboardTab tab);
    static int GameIdToFilterIndex(const std::string& game_id);
    void ShowToast(const std::string& msg, Pixel color, float duration = 2.6f);
    void ResetFiltersToStandard();

    void RenderHeaderAndTabs(TerminalCanvas& canvas, int ox, int oy, int ow, int top_row);
    void RenderOverallTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row);
    void RenderGameTab(TerminalCanvas& canvas, const std::string& game_id, int ox, int ow, int start_row, int end_row);
    void RenderMyDataTab(TerminalCanvas& canvas, int ox, int ow, int start_row, int end_row);

    bool open_ = false;
    LeaderboardTab active_tab_ = LeaderboardTab::Overall;
    LeaderboardScope scope_ = LeaderboardScope::Weekly;
    LeaderboardScope my_data_scope_ = LeaderboardScope::AllTime;

    // 各游戏独立参数筛选器（默认标准排位配置）
    std::array<RunParamKey, 4> game_filters_;

    // [My Data] 交互游标状态
    int my_data_game_idx_ = 0; // 0=dino, 1=snake, 2=tetris, 3=mario
    std::string my_data_dino_map_ = "medium";
    std::string my_data_snake_map_ = "medium";
    int my_data_col_offset_ = 0;
    int last_max_col_offset_ = 0;

    // Cached local SQLite snapshot so 60 FPS Render() executes zero DB queries
    std::string cached_nickname_ = "RetroGeek";
    std::string cached_public_id_ = "00000000";
    int64_t cached_last_sync_at_ = 0;
    int cached_life_plays_ = 0;
    int cached_life_coins_ = 0;
    int cached_wk_plays_ = 0;
    int cached_wk_coins_ = 0;
    std::array<int, 4> cached_std_pbs_{0, 0, 0, 0};
    int cached_active_game_pb_ = 0;
    std::vector<ParamRecord> cached_my_data_recs_;
    ParamRecord cached_mario_life_;
    ParamRecord cached_mario_week_;
    float local_refresh_timer_ = 0.0f;

    std::string toast_msg_;
    Pixel toast_color_ = colors::CyberCyan;
    float toast_timer_ = 0.0f;
};

} // namespace retro
