#pragma once

#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include <cstdint>
#include <string>
#include <vector>

namespace retro {

enum class ManualTone : uint8_t {
    Primary = 0,
    Secondary,
    AccentPrimary,
    AccentSuccess,
    AccentWarning,
    AccentGold,
    SectionHeader
};

struct ManualLine {
    std::string text;
    Pixel color;
    ManualTone tone = ManualTone::Primary;
};

class ManualOverlay {
public:
    ManualOverlay() = default;

    void Open(const std::string& context_game_id);
    void Close();
    bool IsOpen() const { return open_; }

    // 返回 true 表示输入已消费
    bool HandleInput(KeyCode key);
    void Render(TerminalCanvas& canvas);

    // 若玩家在说明书中按设置键，允许宿主一键跳转打开设置面板
    bool ConsumeOpenSettingsRequest();

    // 生成当前动态双语说明书文本行（便于渲染与自动化自测验证）
    std::vector<ManualLine> BuildLines() const;

private:
    bool open_ = false;
    bool open_settings_requested_ = false;
    std::string context_id_ = "lobby";
    int scroll_offset_ = 0;
};

} // namespace retro
