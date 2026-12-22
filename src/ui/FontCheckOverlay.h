#pragma once

#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include "engine/TerminalFont.h"
#include <string>

namespace retro {

// v1.4.0: 设置内可打开的实时字体与终端体检覆盖层（禁止在 Render() 中扫描字体或读 SQLite）
class FontCheckOverlay {
public:
    FontCheckOverlay() = default;

    void Open();
    void Close();
    bool IsOpen() const { return open_; }

    // 处理按键；[B] 实时切换边框风格并本地持久化，[Esc/Enter/Q] 关闭返回设置
    bool HandleInput(KeyCode key, TerminalCanvas& canvas);
    void Render(TerminalCanvas& canvas);

    const TerminalFontReport& GetCachedReport() const { return report_; }

private:
    bool open_ = false;
    TerminalFontReport report_;
};

} // namespace retro
