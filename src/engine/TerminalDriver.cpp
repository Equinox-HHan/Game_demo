#include "TerminalDriver.h"

#include <iostream>
#include <cstdio>
#include <csignal>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <timeapi.h>
#include <conio.h>

static BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    (void)ctrlType;
    retro::TerminalDriver::Instance().Restore();
    return FALSE; // Let the OS invoke the next handler / terminate cleanly
}

#else
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <cstdlib>

static void PosixSignalHandler(int sig) {
    retro::TerminalDriver::Instance().Restore();
    _exit(sig);
}
#endif

namespace retro {

TerminalDriver& TerminalDriver::Instance() {
    static TerminalDriver instance;
    return instance;
}

TerminalDriver::TerminalDriver() = default;

TerminalDriver::~TerminalDriver() {
    Restore();
}

bool TerminalDriver::Init() {
    if (initialized_) return true;

#if defined(_WIN32) || defined(_WIN64)
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);

    if (hOut == INVALID_HANDLE_VALUE || hIn == INVALID_HANDLE_VALUE) {
        return false;
    }

    if (!GetConsoleMode(hOut, &original_out_mode_)) {
        original_out_mode_ = 0;
    }
    if (!GetConsoleMode(hIn, &original_in_mode_)) {
        original_in_mode_ = 0;
    }

    original_cp_ = GetConsoleCP();
    original_output_cp_ = GetConsoleOutputCP();

    // Enable Virtual Terminal Processing (VT100) and UTF-8
    DWORD out_mode = original_out_mode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
#ifdef DISABLE_NEWLINE_AUTO_RETURN
    out_mode |= DISABLE_NEWLINE_AUTO_RETURN;
#endif
    SetConsoleMode(hOut, out_mode);

    DWORD in_mode = original_in_mode_ & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
    SetConsoleMode(hIn, in_mode);

    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);

    // Register Ctrl+C / close handler to guarantee restore on unexpected termination
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
#else
    termios raw;
    if (tcgetattr(STDIN_FILENO, &raw) == 0) {
        orig_termios_ = malloc(sizeof(termios));
        *(termios*)orig_termios_ = raw;

        raw.c_lflag &= ~(ECHO | ICANON);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    }

    std::signal(SIGINT, PosixSignalHandler);
    std::signal(SIGTERM, PosixSignalHandler);
#endif

#if defined(_WIN32) || defined(_WIN64)
    timeBeginPeriod(1); // 提升 Windows 定时器精度至 1ms，保证 60 FPS 平稳
#endif

    initialized_ = true;

    // 1. Enter Alternate Screen Buffer (saves user's primary terminal & scrollback!)
    // 2. Hide cursor (\033[?25l)
    // 3. Disable auto-wrap (\033[?7l) to prevent edge scrolling distortion
    // 4. Clear screen and move cursor to home 1,1 (\033[2J\033[H)
    std::cout << "\033[?1049h\033[?25l\033[?7l\033[2J\033[H" << std::flush;

    return true;
}

void TerminalDriver::Restore() {
    if (!initialized_) return;

    // 1. Reset text attributes & colors
    // 2. Clear alternate screen
    // 3. Show cursor
    // 4. Re-enable auto-wrap (\033[?7h)
    // 5. Switch back to Primary Screen Buffer (restores previous terminal view 100% cleanly!)
    std::cout << "\033[0m\033[2J\033[H\033[?25h\033[?7h\033[?1049l" << std::flush;

#if defined(_WIN32) || defined(_WIN64)
    timeEndPeriod(1);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);

    if (hOut != INVALID_HANDLE_VALUE && original_out_mode_ != 0) {
        SetConsoleMode(hOut, original_out_mode_);
    }
    if (hIn != INVALID_HANDLE_VALUE && original_in_mode_ != 0) {
        SetConsoleMode(hIn, original_in_mode_);
    }
    if (original_cp_ != 0) {
        SetConsoleCP(original_cp_);
    }
    if (original_output_cp_ != 0) {
        SetConsoleOutputCP(original_output_cp_);
    }
#else
    if (orig_termios_) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, (termios*)orig_termios_);
        free(orig_termios_);
        orig_termios_ = nullptr;
    }
#endif

    initialized_ = false;
}

void TerminalDriver::HideCursor() {
    std::cout << "\033[?25l" << std::flush;
}

void TerminalDriver::ShowCursor() {
    std::cout << "\033[?25h" << std::flush;
}

void TerminalDriver::ClearScreen() {
    std::cout << "\033[0m\033[2J\033[H" << std::flush;
}

void TerminalDriver::MoveCursor(int row, int col) {
    std::cout << "\033[" << row << ";" << col << "H";
}

bool TerminalDriver::GetTerminalSize(int& cols, int& rows) {
#if defined(_WIN32) || defined(_WIN64)
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return false;
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(hOut, &csbi)) return false;

    cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;

    // Fallback to buffer size if window coordinates are invalid
    if (cols <= 0 || rows <= 0) {
        cols = csbi.dwSize.X;
        rows = csbi.dwSize.Y;
    }

    if (cols <= 0) cols = 80;
    if (rows <= 0) rows = 24;
    return true;
#else
    winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
        cols = ws.ws_col;
        rows = ws.ws_row;
        return true;
    }
    cols = 80;
    rows = 24;
    return true;
#endif
}

KeyCode TerminalDriver::PollKey() {
    if (!initialized_) return KeyCode::None;

#if defined(_WIN32) || defined(_WIN64)
    if (!_kbhit()) return KeyCode::None;

    int ch = _getch();
    if (ch == 0 || ch == 224) {
        int ext = _getch();
        switch (ext) {
            case 72: return KeyCode::Up;
            case 80: return KeyCode::Down;
            case 75: return KeyCode::Left;
            case 77: return KeyCode::Right;
            default: return KeyCode::Other;
        }
    }

    switch (ch) {
        case 32: return KeyCode::Space;
        case 13:
        case 10: return KeyCode::Enter;
        case 27: return KeyCode::Escape;
        case 'w':
        case 'W': return KeyCode::KeyW;
        case 'a':
        case 'A': return KeyCode::KeyA;
        case 's':
        case 'S': return KeyCode::KeyS;
        case 'd':
        case 'D': return KeyCode::KeyD;
        case 'q':
        case 'Q': return KeyCode::KeyQ;
        case 't':
        case 'T': return KeyCode::KeyT;
        case 'r':
        case 'R': return KeyCode::KeyR;
        case 'c':
        case 'C': return KeyCode::KeyC;
        case 'z':
        case 'Z': return KeyCode::KeyZ;
        case 'p':
        case 'P': return KeyCode::KeyP;
        case 'l':
        case 'L': return KeyCode::KeyL;
        case 'y':
        case 'Y': return KeyCode::KeyY;
        case '1': return KeyCode::Key1;
        case '2': return KeyCode::Key2;
        case '3': return KeyCode::Key3;
        case '4': return KeyCode::Key4;
        default: return KeyCode::Other;
    }
#else
    char ch = 0;
    int n = read(STDIN_FILENO, &ch, 1);
    if (n <= 0) return KeyCode::None;

    if (ch == 27) { // Escape sequence
        char seq[2];
        if (read(STDIN_FILENO, &seq[0], 1) <= 0) return KeyCode::Escape;
        if (read(STDIN_FILENO, &seq[1], 1) <= 0) return KeyCode::Escape;

        if (seq[0] == '[') {
            switch (seq[1]) {
                case 'A': return KeyCode::Up;
                case 'B': return KeyCode::Down;
                case 'C': return KeyCode::Right;
                case 'D': return KeyCode::Left;
            }
        }
        return KeyCode::Escape;
    }

    switch (ch) {
        case 32: return KeyCode::Space;
        case 10:
        case 13: return KeyCode::Enter;
        case 'w':
        case 'W': return KeyCode::KeyW;
        case 'a':
        case 'A': return KeyCode::KeyA;
        case 's':
        case 'S': return KeyCode::KeyS;
        case 'd':
        case 'D': return KeyCode::KeyD;
        case 'q':
        case 'Q': return KeyCode::KeyQ;
        case 't':
        case 'T': return KeyCode::KeyT;
        case 'r':
        case 'R': return KeyCode::KeyR;
        case 'c':
        case 'C': return KeyCode::KeyC;
        case 'z':
        case 'Z': return KeyCode::KeyZ;
        case 'p':
        case 'P': return KeyCode::KeyP;
        case 'l':
        case 'L': return KeyCode::KeyL;
        case 'y':
        case 'Y': return KeyCode::KeyY;
        case '1': return KeyCode::Key1;
        case '2': return KeyCode::Key2;
        case '3': return KeyCode::Key3;
        case '4': return KeyCode::Key4;
        default: return KeyCode::Other;
    }
#endif
}

bool TerminalDriver::HasRealTimeKeyState() const {
#if defined(_WIN32) || defined(_WIN64)
    return initialized_;
#else
    return false;
#endif
}

bool TerminalDriver::IsKeyDown(KeyCode key) {
#if defined(_WIN32) || defined(_WIN64)
    if (!initialized_) return false;

    // 若当前控制台窗口可见且不是前台激活窗口，则不接收按键，防止切屏误触
    // 注：在 Windows Terminal (ConPTY) 下 GetConsoleWindow() 返回隐藏伪控制台窗口，
    // 需结合 IsWindowVisible 判断，避免在 Windows Terminal 内误拦截真实键盘状态。
    HWND console_wnd = GetConsoleWindow();
    if (console_wnd && IsWindowVisible(console_wnd) && GetForegroundWindow() != console_wnd) {
        return false;
    }

    switch (key) {
        case KeyCode::KeyW:
            return (GetAsyncKeyState('W') & 0x8000) != 0;
        case KeyCode::KeyA:
            return (GetAsyncKeyState('A') & 0x8000) != 0;
        case KeyCode::KeyS:
            return (GetAsyncKeyState('S') & 0x8000) != 0;
        case KeyCode::KeyD:
            return (GetAsyncKeyState('D') & 0x8000) != 0;
        case KeyCode::Up:
            return (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
        case KeyCode::Down:
            return (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
        case KeyCode::Left:
            return (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
        case KeyCode::Right:
            return (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
        case KeyCode::Space:
            return (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        case KeyCode::KeyZ:
            return (GetAsyncKeyState('Z') & 0x8000) != 0;
        case KeyCode::KeyC:
            return (GetAsyncKeyState('C') & 0x8000) != 0;
        case KeyCode::KeyQ:
            return (GetAsyncKeyState('Q') & 0x8000) != 0;
        case KeyCode::KeyR:
            return (GetAsyncKeyState('R') & 0x8000) != 0;
        case KeyCode::Escape:
            return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        default:
            return false;
    }
#else
    (void)key;
    return false;
#endif
}

} // namespace retro
