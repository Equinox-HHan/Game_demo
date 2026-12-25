#include "engine/KeyBindings.h"
#include "engine/I18n.h"
#include "db/LocalDatabase.h"
#include <vector>

namespace retro {

namespace {

constexpr uint8_t kScopeGameplay = 1;
constexpr uint8_t kScopeLobby = 2;
constexpr uint8_t kScopeGlobal = kScopeGameplay | kScopeLobby;

struct ActionMeta {
    const char* db_key;
    KeyCode default_key;
    uint8_t scope;
    const char* name_en;
    const char* name_zh;
};

constexpr ActionMeta kActionMeta[static_cast<size_t>(ActionId::Count)] = {
    {"bind.move_up",          KeyCode::KeyW,  kScopeGlobal,   "Up / Jump / Rotate CW",       "上移 / 跳跃 / 顺时针旋转"},
    {"bind.move_down",        KeyCode::KeyS,  kScopeGlobal,   "Down / Duck / Soft Drop",     "下移 / 下蹲 / 软降"},
    {"bind.move_left",        KeyCode::KeyA,  kScopeGameplay, "Move Left",                   "向左移动"},
    {"bind.move_right",       KeyCode::KeyD,  kScopeGameplay, "Move Right",                  "向右移动"},
    {"bind.action_primary",   KeyCode::Space, kScopeGlobal,   "Jump / Hard Drop / Play",     "跳跃 / 硬降 / 启动"},
    {"bind.action_secondary", KeyCode::KeyZ,  kScopeGameplay, "Rotate CCW / Sprint",         "逆时针旋转 / 疾跑"},
    {"bind.action_hold",      KeyCode::KeyC,  kScopeGameplay, "Hold Piece / Alt Sprint",     "方块暂存 / 备用疾跑"},
    {"bind.pause",            KeyCode::KeyP,  kScopeGameplay, "Pause / Resume",              "暂停 / 继续"},
    {"bind.restart",          KeyCode::KeyR,  kScopeGameplay, "Restart Game",                "重新开局"},
    {"bind.toggle_theme",     KeyCode::KeyT,  kScopeGlobal,   "Cycle Color Theme",           "切换复古色彩主题"},
    {"bind.toggle_mute",      KeyCode::KeyM,  kScopeGlobal,   "Toggle 8-Bit Audio",          "开关 8-bit 音效"},
    {"bind.toggle_lang",      KeyCode::KeyG,  kScopeGlobal,   "Quick Switch EN/ZH",          "快捷切换中英文"},
    {"bind.open_manual",      KeyCode::KeyH,  kScopeGlobal,   "Controls Manual",             "打开按键操作说明书"},
    {"bind.open_settings",    KeyCode::KeyO,  kScopeGlobal,   "Settings & Keybinds",         "打开设置与改键界面"},
    {"bind.boss_key",         KeyCode::Tab,   kScopeGlobal,   "Boss Key (Stealth)",          "全局摸鱼老板键"},
    {"bind.toggle_daily",     KeyCode::KeyD,  kScopeLobby,    "Lobby: Daily Mode",           "大厅: 切换每日挑战"},
    {"bind.toggle_ghost",     KeyCode::KeyV,  kScopeGameplay, "Show / Hide Ghost",           "显示 / 隐藏幽灵残影"},
    {"bind.export_ghost",     KeyCode::KeyX,  kScopeGameplay, "Export Ghost (.rghost)",      "导出幽灵战报 (.rghost)"},
    {"bind.use_item",         KeyCode::KeyE,  kScopeGameplay, "Use Supply Item",             "发动携带物资"},
    {"bind.open_shop",        KeyCode::KeyB,  kScopeGlobal,   "Open Supply Shop",            "打开物资商店"},
    {"bind.toggle_item_mode", KeyCode::KeyI,  kScopeLobby,    "Toggle Equip Supplies",       "开关携带物资"}
};

} // namespace

KeyBindings& KeyBindings::Instance() {
    static KeyBindings instance;
    return instance;
}

KeyBindings::KeyBindings() {
    ResetToDefaults(false);
}

KeyCode KeyBindings::GetDefaultKey(ActionId action) {
    size_t idx = static_cast<size_t>(action);
    if (idx >= static_cast<size_t>(ActionId::Count)) return KeyCode::None;
    return kActionMeta[idx].default_key;
}

const char* KeyBindings::GetStorageKey(ActionId action) {
    size_t idx = static_cast<size_t>(action);
    if (idx >= static_cast<size_t>(ActionId::Count)) return "";
    return kActionMeta[idx].db_key;
}

bool KeyBindings::IsReservedKey(KeyCode key) {
    switch (key) {
        case KeyCode::None:
        case KeyCode::Other:
        case KeyCode::Escape:
        case KeyCode::Enter:
        case KeyCode::Up:
        case KeyCode::Down:
        case KeyCode::Left:
        case KeyCode::Right:
        case KeyCode::Question:
        case KeyCode::Backspace:
        case KeyCode::KeyQ: // 保留 Q 与 Esc 用于随时退出游戏返回大厅
            return true;
        default:
            return false;
    }
}

void KeyBindings::ResetToDefaults(bool persist) {
    for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); ++i) {
        bindings_[i] = kActionMeta[i].default_key;
    }
    if (persist) {
        SaveAllToDatabase();
    }
}

void KeyBindings::LoadFromDatabase() {
    ResetToDefaults(false);
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); ++i) {
        std::string token = db.GetConfig(kActionMeta[i].db_key, "");
        if (!token.empty()) {
            KeyCode parsed = KeyCodeFromToken(token);
            if (!IsReservedKey(parsed)) {
                bindings_[i] = parsed;
            }
        }
    }
}

void KeyBindings::SaveAllToDatabase() const {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); ++i) {
        db.SetConfig(kActionMeta[i].db_key, KeyCodeToToken(bindings_[i]));
    }
}

KeyCode KeyBindings::GetKey(ActionId action) const {
    size_t idx = static_cast<size_t>(action);
    if (idx >= static_cast<size_t>(ActionId::Count)) return KeyCode::None;
    return bindings_[idx];
}

std::string KeyBindings::GetKeyLabel(ActionId action) const {
    return KeyCodeToLabel(GetKey(action));
}

std::string KeyBindings::GetActionDisplayName(ActionId action) const {
    size_t idx = static_cast<size_t>(action);
    if (idx >= static_cast<size_t>(ActionId::Count)) return "";
    return I18n::Instance().Pick(kActionMeta[idx].name_en, kActionMeta[idx].name_zh);
}

bool KeyBindings::Matches(KeyCode key, ActionId action) const {
    if (key == KeyCode::None) return false;
    if (key == GetKey(action)) return true;

    // 方向箭头键与 '?' 始终作为内置备选键生效，保障跨菜单与基础游玩零阻碍
    switch (action) {
        case ActionId::MoveUp:     return key == KeyCode::Up;
        case ActionId::MoveDown:   return key == KeyCode::Down;
        case ActionId::MoveLeft:   return key == KeyCode::Left;
        case ActionId::MoveRight:  return key == KeyCode::Right;
        case ActionId::OpenManual: return key == KeyCode::Question;
        case ActionId::OpenSettings: return key == KeyCode::F1;
        case ActionId::ToggleLang: return key == KeyCode::F2;
        default: return false;
    }
}

bool KeyBindings::IsActionHeld(ActionId action) const {
    TerminalDriver& driver = TerminalDriver::Instance();
    if (!driver.HasRealTimeKeyState()) return false;

    if (driver.IsKeyDown(GetKey(action))) return true;
    switch (action) {
        case ActionId::MoveUp:    return driver.IsKeyDown(KeyCode::Up);
        case ActionId::MoveDown:  return driver.IsKeyDown(KeyCode::Down);
        case ActionId::MoveLeft:  return driver.IsKeyDown(KeyCode::Left);
        case ActionId::MoveRight: return driver.IsKeyDown(KeyCode::Right);
        default: return false;
    }
}

RebindResult KeyBindings::Rebind(ActionId action, KeyCode new_key, bool persist) {
    RebindResult res;
    size_t idx = static_cast<size_t>(action);
    if (idx >= static_cast<size_t>(ActionId::Count) || IsReservedKey(new_key)) {
        res.status = RebindStatus::ReservedKey;
        return res;
    }

    const uint8_t target_scope = kActionMeta[idx].scope;
    // 大厅作用域（含全局键）不可占用大厅固定快捷键 1-4 / L / Y
    if ((target_scope & kScopeLobby) != 0 &&
        (new_key == KeyCode::Key1 || new_key == KeyCode::Key2 ||
         new_key == KeyCode::Key3 || new_key == KeyCode::Key4 ||
         new_key == KeyCode::KeyL || new_key == KeyCode::KeyY)) {
        res.status = RebindStatus::ReservedKey;
        return res;
    }

    if (bindings_[idx] == new_key) {
        res.status = RebindStatus::Unchanged;
        return res;
    }

    // 收集所有重叠作用域的冲突动作（例如全局键改绑到 D 时需同时解决 MoveRight 与 ToggleDailyMode）
    KeyCode old_key = bindings_[idx];
    std::vector<size_t> conflicts;
    for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); ++i) {
        if (i != idx &&
            (kActionMeta[i].scope & target_scope) != 0 &&
            bindings_[i] == new_key) {
            conflicts.push_back(i);
        }
    }

    // 检查将冲突动作迁回 old_key 是否会与其各自作用域内的其他动作再次撞键
    for (size_t c : conflicts) {
        for (size_t j = 0; j < static_cast<size_t>(ActionId::Count); ++j) {
            if (j == idx || j == c) continue;
            if ((kActionMeta[j].scope & kActionMeta[c].scope) != 0 && bindings_[j] == old_key) {
                res.status = RebindStatus::ReservedKey;
                return res;
            }
        }
    }

    bindings_[idx] = new_key;
    if (!conflicts.empty()) {
        for (size_t c : conflicts) {
            bindings_[c] = old_key;
        }
        res.status = RebindStatus::Swapped;
        res.swapped_with = static_cast<ActionId>(conflicts.front());
    } else {
        res.status = RebindStatus::Updated;
    }

    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig(kActionMeta[idx].db_key, KeyCodeToToken(bindings_[idx]));
        for (size_t c : conflicts) {
            LocalDatabase::Instance().SetConfig(kActionMeta[c].db_key, KeyCodeToToken(bindings_[c]));
        }
    }
    return res;
}

} // namespace retro
