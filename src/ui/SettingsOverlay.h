#pragma once

#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include "engine/KeyBindings.h"
#include <string>

namespace retro {

class SettingsOverlay {
public:
    enum Row : int {
        RowLang = 0,
        RowTheme = 1,
        RowAudio = 2,
        RowScanlines = 3,
        RowFreeGhost = 4,
        RowDinoSpeed = 5,
        RowDinoAccel = 6,
        RowDinoMapSize = 7,
        RowSnakeSpeed = 8,
        RowSnakeAccel = 9,
        RowTetrisSpeed = 10,
        RowTetrisAccel = 11,
        RowResetTuning = 12,
        kPrefRowCount = 13
    };

    SettingsOverlay() = default;

    void Open();
    void Close();
    bool IsOpen() const { return open_; }
    bool IsCapturingKey() const { return capturing_key_; }
    bool ConsumeTuningChanged();

    // 处理按键；返回 true 表示事件已被设置界面消费
    bool HandleInput(KeyCode key, TerminalCanvas& canvas);
    void Update(float dt);
    void Render(TerminalCanvas& canvas);

    // 无头自测辅助接口
    int GetSelectedRow() const { return selected_row_; }
    void SelectRow(int row);
    int GetTotalRows() const;
    std::string GetCurrentRowHint() const;

private:
    void SetStatus(const std::string& msg, Pixel color, float duration = 2.6f);
    void ActivateCurrentRow(TerminalCanvas& canvas, int dir = 1);

    bool open_ = false;
    bool capturing_key_ = false;
    bool free_mode_ghost_ = false;
    bool tuning_changed_ = false;
    int selected_row_ = 0;
    int scroll_offset_ = 0;

    std::string status_msg_;
    Pixel status_color_ = colors::RetroGreen;
    float status_timer_ = 0.0f;
};

} // namespace retro
