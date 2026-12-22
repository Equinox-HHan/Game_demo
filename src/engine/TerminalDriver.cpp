#include "TerminalDriver.h"
#include "TerminalFont.h"

#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iostream>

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

namespace {

KeyCode MapPrintableChar(int ch) {
    if (ch == 32) return KeyCode::Space;
    if (ch == 13 || ch == 10) return KeyCode::Enter;
    if (ch == 27) return KeyCode::Escape;
    if (ch == 9) return KeyCode::Tab;
    if (ch == 8 || ch == 127) return KeyCode::Backspace;
    if (ch == '?') return KeyCode::Question;
    if (ch >= 'a' && ch <= 'z') {
        return static_cast<KeyCode>(static_cast<int>(KeyCode::KeyA) + (ch - 'a'));
    }
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<KeyCode>(static_cast<int>(KeyCode::KeyA) + (ch - 'A'));
    }
    if (ch >= '0' && ch <= '9') {
        return static_cast<KeyCode>(static_cast<int>(KeyCode::Key0) + (ch - '0'));
    }
    return KeyCode::Other;
}

} // namespace

std::string KeyCodeToLabel(KeyCode key) {
    if (key >= KeyCode::KeyA && key <= KeyCode::KeyZ) {
        char c = static_cast<char>('A' + (static_cast<int>(key) - static_cast<int>(KeyCode::KeyA)));
        return std::string(1, c);
    }
    if (key >= KeyCode::Key0 && key <= KeyCode::Key9) {
        char c = static_cast<char>('0' + (static_cast<int>(key) - static_cast<int>(KeyCode::Key0)));
        return std::string(1, c);
    }
    switch (key) {
        case KeyCode::Up: return "UP";
        case KeyCode::Down: return "DOWN";
        case KeyCode::Left: return "LEFT";
        case KeyCode::Right: return "RIGHT";
        case KeyCode::Space: return "SPACE";
        case KeyCode::Enter: return "ENTER";
        case KeyCode::Escape: return "ESC";
        case KeyCode::Tab: return "TAB";
        case KeyCode::Backspace: return "BKSP";
        case KeyCode::Question: return "?";
        case KeyCode::F1: return "F1";
        case KeyCode::F2: return "F2";
        case KeyCode::F3: return "F3";
        case KeyCode::F4: return "F4";
        default: return "-";
    }
}

std::string KeyCodeToToken(KeyCode key) {
    if (key >= KeyCode::KeyA && key <= KeyCode::KeyZ) {
        char c = static_cast<char>('A' + (static_cast<int>(key) - static_cast<int>(KeyCode::KeyA)));
        return std::string("KEY_") + c;
    }
    if (key >= KeyCode::Key0 && key <= KeyCode::Key9) {
        char c = static_cast<char>('0' + (static_cast<int>(key) - static_cast<int>(KeyCode::Key0)));
        return std::string("KEY_") + c;
    }
    switch (key) {
        case KeyCode::Up: return "UP";
        case KeyCode::Down: return "DOWN";
        case KeyCode::Left: return "LEFT";
        case KeyCode::Right: return "RIGHT";
        case KeyCode::Space: return "SPACE";
        case KeyCode::Enter: return "ENTER";
        case KeyCode::Escape: return "ESCAPE";
        case KeyCode::Tab: return "TAB";
        case KeyCode::Backspace: return "BACKSPACE";
        case KeyCode::Question: return "QUESTION";
        case KeyCode::F1: return "F1";
        case KeyCode::F2: return "F2";
        case KeyCode::F3: return "F3";
        case KeyCode::F4: return "F4";
        default: return "NONE";
    }
}

KeyCode KeyCodeFromToken(const std::string& token) {
    std::string up = token;
    std::transform(up.begin(), up.end(), up.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    if (up.size() == 5 && up.rfind("KEY_", 0) == 0) {
        char c = up[4];
        if (c >= 'A' && c <= 'Z') {
            return static_cast<KeyCode>(static_cast<int>(KeyCode::KeyA) + (c - 'A'));
        }
        if (c >= '0' && c <= '9') {
            return static_cast<KeyCode>(static_cast<int>(KeyCode::Key0) + (c - '0'));
        }
    }
    if (up == "UP") return KeyCode::Up;
    if (up == "DOWN") return KeyCode::Down;
    if (up == "LEFT") return KeyCode::Left;
    if (up == "RIGHT") return KeyCode::Right;
    if (up == "SPACE") return KeyCode::Space;
    if (up == "ENTER") return KeyCode::Enter;
    if (up == "ESCAPE" || up == "ESC") return KeyCode::Escape;
    if (up == "TAB") return KeyCode::Tab;
    if (up == "BACKSPACE") return KeyCode::Backspace;
    if (up == "QUESTION") return KeyCode::Question;
    if (up == "F1") return KeyCode::F1;
    if (up == "F2") return KeyCode::F2;
    if (up == "F3") return KeyCode::F3;
    if (up == "F4") return KeyCode::F4;
    return KeyCode::None;
}

TerminalDriver& TerminalDriver::Instance() {
    static TerminalDriver instance;
    return instance;
}

TerminalDriver::TerminalDriver() = default;

TerminalDriver::~TerminalDriver() {
    Restore();
}

bool TerminalDriver::Init() {
    if (initialized_.load(std::memory_order_acquire)) return true;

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

    DWORD out_mode = original_out_mode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
#ifdef DISABLE_NEWLINE_AUTO_RETURN
    out_mode |= DISABLE_NEWLINE_AUTO_RETURN;
#endif
    SetConsoleMode(hOut, out_mode);

    DWORD in_mode = original_in_mode_ & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
    SetConsoleMode(hIn, in_mode);

    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);

    // v1.4.0: 仅传统 conhost.exe 且开启自动优选时，临时切至清晰等宽 TrueType 字体（退出/Ctrl+C 100% 还原）
    has_saved_conhost_font_ = false;
    conhost_font_modified_.store(false, std::memory_order_release);
    if (conhost_auto_font_enabled_ && DetectTerminalHost() == TerminalHost::WindowsConhost) {
        CONSOLE_FONT_INFOEX orig{};
        orig.cbSize = sizeof(orig);
        if (GetCurrentConsoleFontEx(hOut, FALSE, &orig)) {
            saved_conhost_font_.n_font = orig.nFont;
            saved_conhost_font_.size_x = orig.dwFontSize.X;
            saved_conhost_font_.size_y = orig.dwFontSize.Y;
            saved_conhost_font_.font_family = orig.FontFamily;
            saved_conhost_font_.font_weight = orig.FontWeight;
            std::wcsncpy(saved_conhost_font_.face_name, orig.FaceName, 31);
            saved_conhost_font_.face_name[31] = L'\0';
            has_saved_conhost_font_ = true;

            char utf8_face[128] = {};
            int flen = WideCharToMultiByte(CP_UTF8, 0, orig.FaceName, -1, utf8_face,
                                           static_cast<int>(sizeof(utf8_face)), nullptr, nullptr);
            std::string cur_face = (flen > 1) ? std::string(utf8_face) : std::string();

            if (IsSuboptimalConhostFont(cur_face, static_cast<int>(orig.dwFontSize.Y))) {
                const wchar_t* kCandidates[] = {
                    L"Cascadia Mono",
                    L"Sarasa Mono SC",
                    L"Sarasa Term SC",
                    L"JetBrains Mono",
                    L"Consolas"
                };
                SHORT target_y = (orig.dwFontSize.Y >= 18 && orig.dwFontSize.Y <= 24)
                                     ? orig.dwFontSize.Y
                                     : static_cast<SHORT>(18);
                for (const wchar_t* cand : kCandidates) {
                    CONSOLE_FONT_INFOEX next{};
                    next.cbSize = sizeof(next);
                    next.nFont = 0;
                    next.dwFontSize.X = 0;
                    next.dwFontSize.Y = target_y;
                    next.FontFamily = FF_DONTCARE;
                    next.FontWeight = FW_NORMAL;
                    std::wcsncpy(next.FaceName, cand, LF_FACESIZE - 1);
                    next.FaceName[LF_FACESIZE - 1] = L'\0';

                    if (SetCurrentConsoleFontEx(hOut, FALSE, &next)) {
                        CONSOLE_FONT_INFOEX verify{};
                        verify.cbSize = sizeof(verify);
                        if (GetCurrentConsoleFontEx(hOut, FALSE, &verify)) {
                            if (_wcsicmp(verify.FaceName, orig.FaceName) != 0 ||
                                verify.dwFontSize.Y != orig.dwFontSize.Y) {
                                conhost_font_modified_.store(true, std::memory_order_release);
                            }
                            if (_wcsicmp(verify.FaceName, cand) == 0) {
                                break;
                            }
                        } else {
                            conhost_font_modified_.store(true, std::memory_order_release);
                        }
                    }
                }
            }
        }
    }

    active_terminal_fg_wnd_ = reinterpret_cast<void*>(GetForegroundWindow());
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
    timeBeginPeriod(1);
#endif

    initialized_.store(true, std::memory_order_release);
#if defined(_WIN32) || defined(_WIN64)
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
#endif

    std::cout << "\033[?1049h\033[?25l\033[?7l\033[2J\033[H" << std::flush;

    return true;
}

void TerminalDriver::Restore() {
    if (!initialized_.exchange(false, std::memory_order_acq_rel)) return;

    // 统一使用 stdout 原子写出恢复序列，避免与 TerminalCanvas 的 fwrite 缓冲交错导致退出残影/乱码
    std::cout.flush();
    static constexpr const char kRestoreSeq[] = "\033[0m\033[2J\033[H\033[?25h\033[?7h\033[?1049l";
    std::fwrite(kRestoreSeq, 1, sizeof(kRestoreSeq) - 1, stdout);
    std::fflush(stdout);

#if defined(_WIN32) || defined(_WIN64)
    SetConsoleCtrlHandler(ConsoleCtrlHandler, FALSE);
    timeEndPeriod(1);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);

    if (conhost_font_modified_.exchange(false, std::memory_order_acq_rel) &&
        has_saved_conhost_font_ && hOut != INVALID_HANDLE_VALUE) {
        CONSOLE_FONT_INFOEX orig{};
        orig.cbSize = sizeof(orig);
        orig.nFont = saved_conhost_font_.n_font;
        orig.dwFontSize.X = saved_conhost_font_.size_x;
        orig.dwFontSize.Y = saved_conhost_font_.size_y;
        orig.FontFamily = saved_conhost_font_.font_family;
        orig.FontWeight = saved_conhost_font_.font_weight;
        std::wcsncpy(orig.FaceName, saved_conhost_font_.face_name, LF_FACESIZE - 1);
        orig.FaceName[LF_FACESIZE - 1] = L'\0';
        SetCurrentConsoleFontEx(hOut, FALSE, &orig);
    }

    if (hIn != INVALID_HANDLE_VALUE) {
        // 清空退出瞬间残留的按键输入缓冲，防止字符泄漏回终端命令行
        FlushConsoleInputBuffer(hIn);
    }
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
    active_terminal_fg_wnd_ = nullptr;
#else
    if (orig_termios_) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, (termios*)orig_termios_);
        free(orig_termios_);
        orig_termios_ = nullptr;
    }
#endif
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

    // 既然终端输入流确实收到了按键，当前前台窗口必定是承载本程序的终端宿主（兼容 Windows Terminal / VSCode / ConPTY / 传统控制台）
    HWND fg_on_input = GetForegroundWindow();
    if (fg_on_input != nullptr) {
        active_terminal_fg_wnd_ = reinterpret_cast<void*>(fg_on_input);
    }

    int ch = _getch();
    if (ch == 0 || ch == 224) {
        int ext = _getch();
        switch (ext) {
            case 72: return KeyCode::Up;
            case 80: return KeyCode::Down;
            case 75: return KeyCode::Left;
            case 77: return KeyCode::Right;
            case 59: return KeyCode::F1;
            case 60: return KeyCode::F2;
            case 61: return KeyCode::F3;
            case 62: return KeyCode::F4;
            default: return KeyCode::Other;
        }
    }

    return MapPrintableChar(ch);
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
        } else if (seq[0] == 'O') {
            switch (seq[1]) {
                case 'P': return KeyCode::F1;
                case 'Q': return KeyCode::F2;
                case 'R': return KeyCode::F3;
                case 'S': return KeyCode::F4;
            }
        }
        return KeyCode::Escape;
    }

    return MapPrintableChar(static_cast<unsigned char>(ch));
#endif
}

void TerminalDriver::FlushInputBuffer() {
    if (!initialized_) return;
#if defined(_WIN32) || defined(_WIN64)
    pending_high_surrogate_ = 0;
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn != INVALID_HANDLE_VALUE) {
        FlushConsoleInputBuffer(hIn);
    }
#else
    tcflush(STDIN_FILENO, TCIFLUSH);
#endif
}

bool TerminalDriver::PollTextEvent(TextInputEvent& out) {
    out = TextInputEvent{};
    if (!initialized_) return false;

#if defined(_WIN32) || defined(_WIN64)
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn == INVALID_HANDLE_VALUE) return false;

    for (int iter = 0; iter < 32; ++iter) {
        INPUT_RECORD rec{};
        DWORD num_read = 0;
        if (!PeekConsoleInputW(hIn, &rec, 1, &num_read) || num_read == 0) {
            return false;
        }
        if (!ReadConsoleInputW(hIn, &rec, 1, &num_read) || num_read == 0) {
            return false;
        }
        if (rec.EventType != KEY_EVENT || !rec.Event.KeyEvent.bKeyDown) {
            continue;
        }

        HWND fg_on_input = GetForegroundWindow();
        if (fg_on_input != nullptr) {
            active_terminal_fg_wnd_ = reinterpret_cast<void*>(fg_on_input);
        }

        WORD vk = rec.Event.KeyEvent.wVirtualKeyCode;
        wchar_t wc = rec.Event.KeyEvent.uChar.UnicodeChar;
        DWORD ctrl_state = rec.Event.KeyEvent.dwControlKeyState;
        bool ctrl_held = (ctrl_state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;

        if (vk == VK_RETURN || wc == L'\r' || wc == L'\n') {
            pending_high_surrogate_ = 0;
            out.type = TextEventType::Enter;
            return true;
        }
        if (vk == VK_ESCAPE || wc == 27) {
            pending_high_surrogate_ = 0;
            out.type = TextEventType::Escape;
            return true;
        }
        if (vk == VK_BACK || wc == 8) {
            pending_high_surrogate_ = 0;
            out.type = TextEventType::Backspace;
            return true;
        }
        if (wc == 0x15 || (ctrl_held && vk == 'U')) {
            pending_high_surrogate_ = 0;
            out.type = TextEventType::DeleteAll;
            return true;
        }

        uint16_t code_unit = static_cast<uint16_t>(wc);
        if (code_unit == 0) {
            continue; // Ignore pure modifier keydown (Shift/Ctrl/Alt) without breaking surrogate pair
        }
        if (code_unit >= 0xD800u && code_unit <= 0xDBFFu) {
            pending_high_surrogate_ = code_unit;
            continue;
        }
        if (code_unit >= 0xDC00u && code_unit <= 0xDFFFu) {
            if (pending_high_surrogate_ != 0) {
                wchar_t pair[2] = {static_cast<wchar_t>(pending_high_surrogate_), wc};
                pending_high_surrogate_ = 0;
                char utf8_buf[8] = {};
                int len = WideCharToMultiByte(CP_UTF8, 0, pair, 2, utf8_buf, static_cast<int>(sizeof(utf8_buf)), nullptr, nullptr);
                if (len > 0) {
                    out.type = TextEventType::Char;
                    out.utf8.assign(utf8_buf, static_cast<size_t>(len));
                    return true;
                }
            }
            continue;
        }

        pending_high_surrogate_ = 0;
        if (code_unit >= 0x20u && code_unit != 0x7Fu) {
            char utf8_buf[8] = {};
            int len = WideCharToMultiByte(CP_UTF8, 0, &wc, 1, utf8_buf, static_cast<int>(sizeof(utf8_buf)), nullptr, nullptr);
            if (len > 0) {
                out.type = TextEventType::Char;
                out.utf8.assign(utf8_buf, static_cast<size_t>(len));
                return true;
            }
        }
    }
    return false;
#else
    for (int iter = 0; iter < 16; ++iter) {
        unsigned char b0 = 0;
        ssize_t n = read(STDIN_FILENO, &b0, 1);
        if (n <= 0) return false;

        if (b0 == '\r' || b0 == '\n') {
            out.type = TextEventType::Enter;
            return true;
        }
        if (b0 == 0x7Fu || b0 == 0x08u) {
            out.type = TextEventType::Backspace;
            return true;
        }
        if (b0 == 0x15u) {
            out.type = TextEventType::DeleteAll;
            return true;
        }
        if (b0 == 0x1Bu) {
            unsigned char b1 = 0;
            if (read(STDIN_FILENO, &b1, 1) <= 0) {
                out.type = TextEventType::Escape;
                return true;
            }
            if (b1 == '[' || b1 == 'O') {
                // Consume CSI / SS3 arrow or function escape sequence without canceling text input
                for (int k = 0; k < 16; ++k) {
                    unsigned char bk = 0;
                    if (read(STDIN_FILENO, &bk, 1) <= 0) break;
                    if (bk >= 0x40u && bk <= 0x7Eu) break;
                }
                continue;
            }
            out.type = TextEventType::Escape;
            return true;
        }

        if (b0 >= 0x20u && b0 <= 0x7Eu) {
            out.type = TextEventType::Char;
            out.utf8.assign(1, static_cast<char>(b0));
            return true;
        }

        int extra = 0;
        if (b0 >= 0xC2u && b0 <= 0xDFu) extra = 1;
        else if (b0 >= 0xE0u && b0 <= 0xEFu) extra = 2;
        else if (b0 >= 0xF0u && b0 <= 0xF4u) extra = 3;
        else continue; // Reject invalid/overlong UTF-8 lead bytes (0xC0/0xC1/0xF5..0xFF)

        std::string seq(1, static_cast<char>(b0));
        bool valid = true;
        for (int i = 0; i < extra; ++i) {
            unsigned char cont = 0;
            ssize_t r = read(STDIN_FILENO, &cont, 1);
            if (r <= 0) {
                usleep(1000);
                r = read(STDIN_FILENO, &cont, 1);
            }
            if (r <= 0 || (cont & 0xC0u) != 0x80u) {
                valid = false;
                break;
            }
            seq.push_back(static_cast<char>(cont));
        }
        if (valid) {
            out.type = TextEventType::Char;
            out.utf8 = std::move(seq);
            return true;
        }
    }
    return false;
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

    HWND console_wnd = GetConsoleWindow();
    HWND fg = GetForegroundWindow();
    if (fg == nullptr) {
        return false; // 切屏过渡、锁屏或 UAC 期间严禁透传后台按键
    }

    HWND active_fg = reinterpret_cast<HWND>(active_terminal_fg_wnd_);
    if (active_fg != nullptr) {
        if (!IsWindow(active_fg)) {
            active_terminal_fg_wnd_ = nullptr;
            return false;
        }
        HWND root_console = console_wnd ? GetAncestor(console_wnd, GA_ROOT) : nullptr;
        if (fg != active_fg && fg != console_wnd && fg != root_console) {
            return false;
        }
    } else {
        if (!console_wnd || !IsWindowVisible(console_wnd)) {
            return false; // ConPTY / 隐藏伪控制台未锁定宿主窗口前，拒绝无校验全局键盘捕获
        }
        char cls[64] = {};
        GetClassNameA(console_wnd, cls, sizeof(cls));
        if (std::strcmp(cls, "PseudoConsoleWindow") == 0) {
            return false;
        }
        HWND root_console = GetAncestor(console_wnd, GA_ROOT);
        if (fg != console_wnd && fg != root_console) {
            return false;
        }
    }

    if (key >= KeyCode::KeyA && key <= KeyCode::KeyZ) {
        int vk = 'A' + (static_cast<int>(key) - static_cast<int>(KeyCode::KeyA));
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
    if (key >= KeyCode::Key0 && key <= KeyCode::Key9) {
        int vk = '0' + (static_cast<int>(key) - static_cast<int>(KeyCode::Key0));
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    switch (key) {
        case KeyCode::Up:        return (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
        case KeyCode::Down:      return (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
        case KeyCode::Left:      return (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
        case KeyCode::Right:     return (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
        case KeyCode::Space:     return (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        case KeyCode::Enter:     return (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
        case KeyCode::Escape:    return (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        case KeyCode::Tab:       return (GetAsyncKeyState(VK_TAB) & 0x8000) != 0;
        case KeyCode::Backspace: return (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
        case KeyCode::F1:        return (GetAsyncKeyState(VK_F1) & 0x8000) != 0;
        case KeyCode::F2:        return (GetAsyncKeyState(VK_F2) & 0x8000) != 0;
        case KeyCode::F3:        return (GetAsyncKeyState(VK_F3) & 0x8000) != 0;
        case KeyCode::F4:        return (GetAsyncKeyState(VK_F4) & 0x8000) != 0;
        default:                 return false;
    }
#else
    (void)key;
    return false;
#endif
}

} // namespace retro
