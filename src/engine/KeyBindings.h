#pragma once

#include "engine/TerminalDriver.h"
#include <array>
#include <string>

namespace retro {

enum class ActionId {
    // 核心游玩动作（跨游戏统一）
    MoveUp = 0,       // 上 / 旋转顺时针 / 跳（默认 W + ↑）
    MoveDown,         // 下 / 下蹲 / 软降（默认 S + ↓）
    MoveLeft,         // 左移（默认 A + ←）
    MoveRight,        // 右移（默认 D + →）
    ActionPrimary,    // 主动作：跳跃 / 硬降 / 确认（默认 Space）
    ActionSecondary,  // 副动作：逆时针旋转 / 疾跑（默认 Z）
    ActionHold,       // 暂存 Hold / 备用疾跑（默认 C）
    Pause,            // 暂停 / 继续（默认 P）
    Restart,          // 重新开始（默认 R）

    // 全局系统快捷键
    ToggleTheme,      // 切换复古主题滤镜（默认 T）
    ToggleMute,       // 开关 8-bit 音效（默认 M）
    ToggleLang,       // 快捷切换中英文（默认 G）
    OpenManual,       // 打开/关闭按键操作说明书（默认 H，兼容 ?）
    OpenSettings,     // 打开/关闭系统设置与改键界面（默认 O）
    BossKey,          // 全局摸鱼老板键（默认 Tab）

    // v1.1.0 每日同种挑战与幽灵竞速快捷键
    ToggleDailyMode,  // 大厅切换自由/每日挑战模式（默认 D，仅大厅作用域）
    ToggleGhost,      // 游戏内显示/隐藏幽灵残影（默认 V）
    ExportGhost,      // 结算画面导出 .rghost 文件（默认 X）

    // v1.5.0 复古物资商店与局内主动道具快捷键
    UseItem,          // 局内发动携带物资（默认 E）
    OpenShop,         // 大厅/结算页打开物资商店（默认 B）
    ToggleItemMode,   // 大厅开关携带物资模式（默认 I）

    Count
};

enum class RebindStatus {
    Updated = 0,
    Swapped,
    Unchanged,
    ReservedKey
};

struct RebindResult {
    RebindStatus status = RebindStatus::Unchanged;
    ActionId swapped_with = ActionId::Count;
};

class KeyBindings {
public:
    static KeyBindings& Instance();

    void LoadFromDatabase();
    void SaveAllToDatabase() const;
    void ResetToDefaults(bool persist = true);

    KeyCode GetKey(ActionId action) const;
    std::string GetKeyLabel(ActionId action) const;
    std::string GetActionDisplayName(ActionId action) const;

    // 匹配单次按键事件（方向动作自动兼容箭头键，说明书兼容 '?'）
    bool Matches(KeyCode key, ActionId action) const;

    // 查询实时按住状态（供 Mario / Dino / Tetris DAS 使用）
    bool IsActionHeld(ActionId action) const;

    // 是否为受保护的导航保留键（Esc / Enter / 箭头键等不可被误改锁死）
    static bool IsReservedKey(KeyCode key);

    // 改键并自动处理冲突互换
    RebindResult Rebind(ActionId action, KeyCode new_key, bool persist = true);

    static KeyCode GetDefaultKey(ActionId action);
    static const char* GetStorageKey(ActionId action);

private:
    KeyBindings();

    std::array<KeyCode, static_cast<size_t>(ActionId::Count)> bindings_;
};

} // namespace retro
