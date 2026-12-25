#pragma once

#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include "engine/KeyBindings.h"
#include "ui/FontCheckOverlay.h"
#include <string>

namespace retro {

class SettingsOverlay {
public:
    enum Row : int {
        // Group 1: Account & Cloud
        RowNickname = 0,
        RowSyncCode = 1,
        RowCloudEndpoint = 2,
        RowSyncNow = 3,

        // Group 2: Display & Typography (v1.4.0)
        RowLang = 4,
        RowTheme = 5,
        RowBorderStyle = 6,
        RowAudio = 7,
        RowScanlines = 8,
        RowFontCheck = 9,
        RowFreeGhost = 10,

        // Group 3: Gameplay Tuning
        RowDinoSpeed = 11,
        RowDinoAccel = 12,
        RowDinoMapSize = 13,
        RowSnakeSpeed = 14,
        RowSnakeAccel = 15,
        RowSnakeMapSize = 16,
        RowTetrisSpeed = 17,
        RowTetrisAccel = 18,
        RowResetTuning = 19,
        kPrefRowCount = 20
    };

    enum class EditTarget : uint8_t {
        None = 0,
        Nickname,
        SyncCode,
        CloudEndpoint
    };

    SettingsOverlay() = default;

    void Open(const std::string& context_game_id = "", bool run_tuning_locked = false);
    void Close();
    bool IsOpen() const { return open_; }
    bool IsCapturingKey() const { return capturing_key_; }
    bool IsEditingText() const { return edit_target_ != EditTarget::None; }
    bool IsFontCheckOpen() const { return font_check_.IsOpen(); }
    FontCheckOverlay& GetFontCheckOverlay() { return font_check_; }
    EditTarget GetEditTarget() const { return edit_target_; }
    const std::string& GetEditBuffer() const { return edit_buffer_; }
    bool IsSyncCodeRevealed() const { return reveal_sync_code_; }

    bool ConsumeTuningChanged();
    bool ConsumeTuningChangedForGame(const std::string& game_id);
    bool ConsumeProfilePushedOnClose();
    bool ConsumeAccountChanged();

    // 处理普通按键；返回 true 表示事件已被设置界面消费
    bool HandleInput(KeyCode key, TerminalCanvas& canvas);
    // v1.3.0: 处理单行内联 UTF-8 文本输入事件（仅 IsEditingText() 时调用）
    bool HandleTextEvent(const TextInputEvent& ev, TerminalCanvas& canvas);

    void Update(float dt);
    void Render(TerminalCanvas& canvas);

    // 无头自测辅助接口
    int GetSelectedRow() const { return selected_row_; }
    void SelectRow(int row);
    int GetTotalRows() const;
    std::string GetCurrentRowHint() const;
    const std::string& GetStatusMessage() const { return status_msg_; }

private:
    void SetStatus(const std::string& msg, Pixel color, float duration = 2.6f);
    void ActivateCurrentRow(TerminalCanvas& canvas, int dir = 1);
    void BeginTextEdit(EditTarget target, const std::string& initial_value);
    void CancelTextEdit();
    void CommitTextEdit();
    void RefreshCachedDisplay();
    static void PopLastUtf8Char(std::string& s);

    bool open_ = false;
    bool capturing_key_ = false;
    bool free_mode_ghost_ = false;
    bool tuning_changed_ = false;
    std::string context_game_id_;
    bool run_tuning_locked_ = false;
    uint8_t tuning_changed_mask_ = 0; // bit0=dino, bit1=snake, bit2=tetris
    bool profile_changed_ = false;
    bool profile_pushed_on_close_ = false;
    bool account_changed_ = false;
    bool reveal_sync_code_ = false;

    EditTarget edit_target_ = EditTarget::None;
    std::string edit_buffer_;
    float cursor_blink_timer_ = 0.0f;

    // v1.4.0: 内置实时字体与终端体检子覆盖层
    FontCheckOverlay font_check_;

    // Cached display snapshot so 60 FPS Render() performs zero SQLite queries
    std::string cached_nickname_ = "RetroGeek";
    std::string cached_sync_code_ = "RETRO-****-****";
    std::string cached_endpoint_;
    bool cached_is_default_ep_ = false;
    bool cached_is_offline_ep_ = false;
    bool cached_is_configured_ = false;
    int cached_pending_sync_ = 0;
    float cache_refresh_timer_ = 0.0f;

    int selected_row_ = 0;
    int scroll_offset_ = 0;

    std::string status_msg_;
    Pixel status_color_ = colors::RetroGreen;
    float status_timer_ = 0.0f;
};

} // namespace retro
