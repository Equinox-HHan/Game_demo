#pragma once

#include "engine/TerminalCanvas.h"
#include <string>
#include <vector>

namespace retro {

// 全局摸鱼老板键伪装屏：逼真滚动的 CMake / C++ Release 编译日志，零游戏痕迹
class BossScreen {
public:
    BossScreen();

    void Activate();
    void Deactivate();
    void Toggle();
    bool IsActive() const { return active_; }

    void Update(float dt);
    void Render(TerminalCanvas& canvas);

private:
    void PushNextLogLine();

    bool active_ = false;
    float elapsed_ = 0.0f;
    float line_timer_ = 0.0f;
    int step_index_ = 0;
    std::vector<std::string> log_lines_;
};

} // namespace retro
