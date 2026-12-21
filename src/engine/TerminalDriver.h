#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace retro {

enum class KeyCode {
    None = 0,
    Up,
    Down,
    Left,
    Right,
    Space,
    Enter,
    Escape,
    Tab,
    Backspace,
    Question,
    F1,
    F2,
    F3,
    F4,
    KeyA,
    KeyB,
    KeyC,
    KeyD,
    KeyE,
    KeyF,
    KeyG,
    KeyH,
    KeyI,
    KeyJ,
    KeyK,
    KeyL,
    KeyM,
    KeyN,
    KeyO,
    KeyP,
    KeyQ,
    KeyR,
    KeyS,
    KeyT,
    KeyU,
    KeyV,
    KeyW,
    KeyX,
    KeyY,
    KeyZ,
    Key0,
    Key1,
    Key2,
    Key3,
    Key4,
    Key5,
    Key6,
    Key7,
    Key8,
    Key9,
    Other
};

std::string KeyCodeToLabel(KeyCode key);
std::string KeyCodeToToken(KeyCode key);
KeyCode KeyCodeFromToken(const std::string& token);

// v1.3.0: 隔离的跨平台单行 UTF-8 文本输入事件（仅设置界面内联编辑时轮询，绝不影响游戏 PollKey()）
enum class TextEventType {
    None = 0,
    Char,       // UTF-8 printable character(s) in `utf8`
    Backspace,
    Enter,
    Escape,
    DeleteAll   // Ctrl+U
};

struct TextInputEvent {
    TextEventType type = TextEventType::None;
    std::string utf8; // 1..4 bytes UTF-8 when type == Char
};

class TerminalDriver {
public:
    static TerminalDriver& Instance();

    bool Init();
    void Restore();
    KeyCode PollKey();
    bool PollTextEvent(TextInputEvent& out);
    void FlushInputBuffer();
    bool IsKeyDown(KeyCode key);
    bool HasRealTimeKeyState() const;

    void HideCursor();
    void ShowCursor();
    void ClearScreen();
    void MoveCursor(int row, int col);
    bool GetTerminalSize(int& cols, int& rows);

    bool IsInitialized() const { return initialized_.load(std::memory_order_acquire); }

    // v1.4.0: 传统 Windows conhost 启动期自动优选字体（默认开启，退出时 100% 还原原字体）
    void SetConhostAutoFontEnabled(bool enabled) { conhost_auto_font_enabled_ = enabled; }
    bool IsConhostAutoFontEnabled() const { return conhost_auto_font_enabled_; }
    bool WasConhostFontModified() const { return conhost_font_modified_.load(std::memory_order_acquire); }

    ~TerminalDriver();

private:
    TerminalDriver();
    TerminalDriver(const TerminalDriver&) = delete;
    TerminalDriver& operator=(const TerminalDriver&) = delete;

    std::atomic<bool> initialized_{false};
    bool conhost_auto_font_enabled_ = true;
    std::atomic<bool> conhost_font_modified_{false};

#if defined(_WIN32) || defined(_WIN64)
    struct SavedConhostFont {
        unsigned long n_font = 0;
        short size_x = 0;
        short size_y = 0;
        unsigned int font_family = 0;
        unsigned int font_weight = 0;
        wchar_t face_name[32] = {};
    };
    unsigned long original_out_mode_ = 0;
    unsigned long original_in_mode_ = 0;
    unsigned int original_cp_ = 0;
    unsigned int original_output_cp_ = 0;
    void* active_terminal_fg_wnd_ = nullptr; // 最近接收到 PollKey 输入的前台宿主窗口，防 ConPTY/IDE 终端误拦截
    uint16_t pending_high_surrogate_ = 0;    // Win32 UTF-16 代理对高位缓存（支持完整 UTF-8 字符）
    bool has_saved_conhost_font_ = false;
    SavedConhostFont saved_conhost_font_{};
#else
    void* orig_termios_ = nullptr;
#endif
};

} // namespace retro
