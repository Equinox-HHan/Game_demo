#pragma once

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
    KeyW,
    KeyA,
    KeyS,
    KeyD,
    KeyQ,
    KeyT,
    KeyR,
    KeyC,
    KeyZ,
    KeyP,
    KeyL,
    KeyY,
    Key1,
    Key2,
    Key3,
    Key4,
    Other
};

class TerminalDriver {
public:
    static TerminalDriver& Instance();

    bool Init();
    void Restore();
    KeyCode PollKey();
    bool IsKeyDown(KeyCode key);
    bool HasRealTimeKeyState() const;

    void HideCursor();
    void ShowCursor();
    void ClearScreen();
    void MoveCursor(int row, int col);
    bool GetTerminalSize(int& cols, int& rows);

    bool IsInitialized() const { return initialized_; }

    ~TerminalDriver();

private:
    TerminalDriver();
    TerminalDriver(const TerminalDriver&) = delete;
    TerminalDriver& operator=(const TerminalDriver&) = delete;

    bool initialized_ = false;

#if defined(_WIN32) || defined(_WIN64)
    unsigned long original_out_mode_ = 0;
    unsigned long original_in_mode_ = 0;
    unsigned int original_cp_ = 0;
    unsigned int original_output_cp_ = 0;
#else
    void* orig_termios_ = nullptr;
#endif
};

} // namespace retro
