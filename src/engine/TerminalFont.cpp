#include "engine/TerminalFont.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <vector>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace retro {

namespace {

// 推荐等宽/中日韩 2:1 对齐字体优先级榜单（规格 §5.3.A）
const char* kRankedRecommendedFonts[] = {
    "Sarasa Term SC",
    "Sarasa Mono SC",
    "Maple Mono NF CN",
    "Maple Mono CN",
    "Maple Mono",
    "Cascadia Mono",
    "Cascadia Code",
    "JetBrains Mono",
    "JetBrainsMono Nerd Font",
    "Fira Code",
    "SF Mono",
    "Menlo",
    "Consolas",
    "DejaVu Sans Mono",
    "Noto Sans Mono",
    "Ubuntu Mono"
};

std::string SafeGetEnv(const char* name) {
    const char* v = std::getenv(name);
    return (v && v[0] != '\0') ? std::string(v) : std::string();
}

std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

std::string TrimAscii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        start++;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        end--;
    }
    return s.substr(start, end - start);
}

std::string NormalizeFontKey(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        if (std::isalnum(ch)) {
            out.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    return out;
}

std::string EscapeJsonString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char ch : s) {
        switch (ch) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (ch < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

bool FileExists(const std::string& path) {
    if (path.empty()) return false;
#if defined(_WIN32) || defined(_WIN64)
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);
    DWORD attr = GetFileAttributesW(wpath.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

bool ReadFileToString(const std::string& path, std::string& out) {
#if defined(_WIN32) || defined(_WIN64)
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);
    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hf, &sz) || sz.QuadPart < 0 || sz.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(hf);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    size_t total = 0;
    while (total < out.size()) {
        DWORD chunk = 0;
        DWORD to_read = static_cast<DWORD>(std::min<size_t>(out.size() - total, 65536));
        if (!ReadFile(hf, &out[total], to_read, &chunk, nullptr)) {
            CloseHandle(hf);
            return false;
        }
        if (chunk == 0) break;
        total += chunk;
    }
    out.resize(total);
    CloseHandle(hf);
    return true;
#else
    struct stat st{};
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        static_cast<uint64_t>(st.st_size) > 16u * 1024u * 1024u) {
        return false;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (!ifs.good() && !ifs.eof()) return false;
    out = oss.str();
    return out.size() <= 16u * 1024u * 1024u;
#endif
}

bool WriteStringToFile(const std::string& path, const std::string& data) {
#if defined(_WIN32) || defined(_WIN64)
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);
    HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    size_t total = 0;
    while (total < data.size()) {
        DWORD written = 0;
        DWORD to_write = static_cast<DWORD>(std::min<size_t>(data.size() - total, 65536));
        if (!WriteFile(hf, data.data() + total, to_write, &written, nullptr) || written == 0) {
            CloseHandle(hf);
            return false;
        }
        total += written;
    }
    FlushFileBuffers(hf);
    CloseHandle(hf);
    return true;
#else
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
    ofs.flush();
    return ofs.good();
#endif
}

bool AtomicReplaceFile(const std::string& tmp_path, const std::string& dst_path) {
#if defined(_WIN32) || defined(_WIN64)
    auto toWide = [](const std::string& s) -> std::wstring {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        if (wlen <= 0) return L"";
        std::wstring ws(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &ws[0], wlen);
        return ws;
    };
    std::wstring wtmp = toWide(tmp_path);
    std::wstring wdst = toWide(dst_path);
    if (wtmp.empty() || wdst.empty()) return false;
    return MoveFileExW(wtmp.c_str(), wdst.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return std::rename(tmp_path.c_str(), dst_path.c_str()) == 0;
#endif
}

void RemoveFileQuiet(const std::string& path) {
    if (path.empty()) return;
#if defined(_WIN32) || defined(_WIN64)
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return;
    std::wstring wpath(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], wlen);
    DeleteFileW(wpath.c_str());
#else
    std::remove(path.c_str());
#endif
}

std::string MakeTimestampSuffix() {
    std::time_t now = std::time(nullptr);
    std::tm tm_val{};
#if defined(_WIN32) || defined(_WIN64)
    localtime_s(&tm_val, &now);
#else
    localtime_r(&now, &tm_val);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d-%02d%02d%02d",
                  tm_val.tm_year + 1900, tm_val.tm_mon + 1, tm_val.tm_mday,
                  tm_val.tm_hour, tm_val.tm_min, tm_val.tm_sec);
    return std::string(buf);
}

#if defined(_WIN32) || defined(_WIN64)
std::string WideToUtf8(const wchar_t* ws) {
    if (!ws || ws[0] == L'\0') return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return "";
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, &out[0], len, nullptr, nullptr);
    return out;
}

int CALLBACK EnumFontProcW(const LOGFONTW* lf, const TEXTMETRICW* /*tm*/, DWORD /*font_type*/, LPARAM lparam) {
    auto* seen = reinterpret_cast<std::set<std::string>*>(lparam);
    if (lf && seen) {
        std::string name = WideToUtf8(lf->lfFaceName);
        if (!name.empty() && name[0] != '@') {
            seen->insert(ToLowerAscii(name));
        }
    }
    return 1;
}

std::string ResolveCurrentExecutablePath() {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    if (len > 0 && len < sizeof(buf) / sizeof(buf[0])) {
        return WideToUtf8(buf);
    }
    return "retro.exe";
}
#else
void ScanFontDirectoryNames(const std::string& dir_path, std::set<std::string>& norm_names, int depth) {
    if (depth > 3 || dir_path.empty()) return;
    DIR* dir = opendir(dir_path.c_str());
    if (!dir) return;
    while (dirent* ent = readdir(dir)) {
        if (!ent->d_name || ent->d_name[0] == '.') continue;
        std::string full = dir_path + "/" + ent->d_name;
        struct stat st{};
        if (stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            ScanFontDirectoryNames(full, norm_names, depth + 1);
        } else if (S_ISREG(st.st_mode)) {
            std::string lower = ToLowerAscii(ent->d_name);
            if (lower.size() > 4 &&
                (lower.rfind(".ttf") == lower.size() - 4 ||
                 lower.rfind(".otf") == lower.size() - 4 ||
                 lower.rfind(".ttc") == lower.size() - 4)) {
                norm_names.insert(NormalizeFontKey(ent->d_name));
            }
        }
    }
    closedir(dir);
}

bool ProbeFcListFamilies(std::set<std::string>& exact_lower) {
    int pipefd[2];
    if (pipe(pipefd) != 0) return false;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    }
    if (pid == 0) {
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        // Silence stderr cleanly
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        char* const argv[] = {
            const_cast<char*>("fc-list"),
            const_cast<char*>(":"),
            const_cast<char*>("family"),
            nullptr
        };
        execvp("fc-list", argv);
        _exit(127);
    }

    close(pipefd[1]);
    std::string raw;
    raw.reserve(32768);
    char buf[4096];
    constexpr size_t kMaxBytes = 512u * 1024u;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    bool hit_eof = false;
    bool hit_cap = false;
    bool timed_out = false;
    while (raw.size() < kMaxBytes) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            timed_out = true;
            break;
        }
        int rem_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
        if (rem_ms <= 0) {
            timed_out = true;
            break;
        }
        pollfd pfd{};
        pfd.fd = pipefd[0];
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, std::min(rem_ms, 150));
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            continue;
        }
        if (pfd.revents & (POLLIN | POLLHUP)) {
            ssize_t n = read(pipefd[0], buf, sizeof(buf));
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (n == 0) {
                hit_eof = true;
                break;
            }
            size_t avail = kMaxBytes - raw.size();
            size_t take = std::min(static_cast<size_t>(n), avail);
            raw.append(buf, take);
            if (raw.size() >= kMaxBytes) {
                hit_cap = true;
                break;
            }
        } else if (pfd.revents & (POLLERR | POLLNVAL)) {
            break;
        }
    }
    close(pipefd[0]);

    if (!hit_eof) {
        kill(pid, SIGKILL);
    }

    int status = 0;
    pid_t wp = -1;
    do {
        wp = waitpid(pid, &status, 0);
    } while (wp < 0 && errno == EINTR);

    if (raw.empty() || timed_out) {
        return false;
    }
    if (!hit_cap && (!WIFEXITED(status) || WEXITSTATUS(status) != 0)) {
        return false;
    }

    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        size_t pos = 0;
        while (pos < line.size()) {
            size_t comma = line.find(',', pos);
            std::string part = (comma == std::string::npos) ? line.substr(pos) : line.substr(pos, comma - pos);
            std::string trimmed = ToLowerAscii(TrimAscii(part));
            if (!trimmed.empty()) {
                exact_lower.insert(trimmed);
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    return !exact_lower.empty();
}

std::string ResolveCurrentExecutablePath() {
    char buf[1024] = {};
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        return std::string(buf);
    }
    return "retro";
}
#endif

// ========================== JSONC 词法辅助 ==========================

bool SkipWsAndComments(const std::string& s, size_t& pos) {
    while (pos < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[pos]);
        if (std::isspace(c)) {
            pos++;
            continue;
        }
        if (c == '/' && pos + 1 < s.size()) {
            if (s[pos + 1] == '/') {
                pos += 2;
                while (pos < s.size() && s[pos] != '\n') pos++;
                continue;
            }
            if (s[pos + 1] == '*') {
                pos += 2;
                bool closed = false;
                while (pos + 1 < s.size()) {
                    if (s[pos] == '*' && s[pos + 1] == '/') {
                        pos += 2;
                        closed = true;
                        break;
                    }
                    pos++;
                }
                if (!closed) return false; // Unterminated block comment
                continue;
            }
        }
        break;
    }
    return true;
}

bool ParseJsonString(const std::string& s, size_t& pos, std::string& out) {
    out.clear();
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '\\') {
            if (pos >= s.size()) return false;
            char esc = s[pos++];
            switch (esc) {
                case '"':  out.push_back('"');  break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/');  break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(esc);  break;
            }
        } else if (c == '"') {
            return true;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            return false;
        } else {
            out.push_back(c);
        }
    }
    return false;
}

size_t FindMatchingClose(const std::string& s, size_t open_pos, char open_ch, char close_ch) {
    if (open_pos >= s.size() || s[open_pos] != open_ch) return std::string::npos;
    int depth = 0;
    size_t pos = open_pos;
    while (pos < s.size()) {
        if (!SkipWsAndComments(s, pos)) return std::string::npos;
        if (pos >= s.size()) break;
        char c = s[pos];
        if (c == '"') {
            std::string dummy;
            if (!ParseJsonString(s, pos, dummy)) return std::string::npos;
            continue;
        }
        if (c == open_ch) {
            depth++;
        } else if (c == close_ch) {
            depth--;
            if (depth == 0) return pos;
        }
        pos++;
    }
    return std::string::npos;
}

bool SkipJsonValue(const std::string& s, size_t& pos) {
    if (!SkipWsAndComments(s, pos) || pos >= s.size()) return false;
    char c = s[pos];
    if (c == '"') {
        std::string dummy;
        return ParseJsonString(s, pos, dummy);
    }
    if (c == '{') {
        size_t close = FindMatchingClose(s, pos, '{', '}');
        if (close == std::string::npos) return false;
        pos = close + 1;
        return true;
    }
    if (c == '[') {
        size_t close = FindMatchingClose(s, pos, '[', ']');
        if (close == std::string::npos) return false;
        pos = close + 1;
        return true;
    }
    // Primitive (number, true, false, null)
    size_t start = pos;
    while (pos < s.size()) {
        char ch = s[pos];
        if (std::isspace(static_cast<unsigned char>(ch)) || ch == ',' || ch == '}' || ch == ']' || ch == '/') {
            break;
        }
        pos++;
    }
    return pos > start;
}

// 在给定 JSON 对象 [obj_open, obj_close] 的顶层查找某个键的值起始偏移
bool FindKeyValueStartInObject(const std::string& s,
                               size_t obj_open,
                               size_t obj_close,
                               const std::string& target_key,
                               size_t& out_val_pos) {
    size_t pos = obj_open + 1;
    while (pos < obj_close) {
        if (!SkipWsAndComments(s, pos) || pos >= obj_close) break;
        if (s[pos] == ',') {
            pos++;
            continue;
        }
        if (s[pos] != '"') return false;
        std::string key;
        if (!ParseJsonString(s, pos, key)) return false;
        if (!SkipWsAndComments(s, pos) || pos >= obj_close || s[pos] != ':') return false;
        pos++; // skip ':'
        if (!SkipWsAndComments(s, pos) || pos >= obj_close) return false;
        if (key == target_key) {
            out_val_pos = pos;
            return true;
        }
        if (!SkipJsonValue(s, pos)) return false;
    }
    return false;
}

std::string DetectLineIndent(const std::string& s, size_t pos) {
    size_t line_start = pos;
    while (line_start > 0 && s[line_start - 1] != '\n') {
        line_start--;
    }
    std::string indent;
    for (size_t i = line_start; i < pos; ++i) {
        if (s[i] == ' ' || s[i] == '\t') {
            indent.push_back(s[i]);
        } else {
            break;
        }
    }
    return indent;
}

std::string BuildWtProfileJsonObject(const std::string& exe_path,
                                     const std::string& font_face,
                                     const std::string& base_indent) {
    const std::string in1 = base_indent + "    ";
    const std::string in2 = base_indent + "        ";
    std::string cmd_val = "\"" + exe_path + "\"";
    std::ostringstream oss;
    oss << "{\n"
        << in1 << "\"guid\": \"" << kRetroWtProfileGuid << "\",\n"
        << in1 << "\"name\": \"Retro Arcade\",\n"
        << in1 << "\"commandline\": \"" << EscapeJsonString(cmd_val) << "\",\n"
        << in1 << "\"font\": {\n"
        << in2 << "\"face\": \"" << EscapeJsonString(font_face) << "\",\n"
        << in2 << "\"size\": 13,\n"
        << in2 << "\"weight\": \"normal\"\n"
        << in1 << "},\n"
        << in1 << "\"lineHeight\": 1.0,\n"
        << in1 << "\"antialiasingMode\": \"cleartype\",\n"
        << in1 << "\"background\": \"#111521\",\n"
        << in1 << "\"foreground\": \"#E4EAF6\",\n"
        << in1 << "\"cursorShape\": \"bar\",\n"
        << in1 << "\"padding\": \"6, 6, 6, 6\",\n"
        << in1 << "\"suppressApplicationTitle\": false\n"
        << base_indent << "}";
    return oss.str();
}

void EnsureCliUtf8Console() {
#if defined(_WIN32) || defined(_WIN64)
    SetConsoleOutputCP(CP_UTF8);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(hOut, &mode)) {
            SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#endif
}

} // namespace

TerminalEnvSnapshot CaptureCurrentTerminalEnv() {
    TerminalEnvSnapshot env;
    env.wt_session = SafeGetEnv("WT_SESSION");
    env.term_program = SafeGetEnv("TERM_PROGRAM");
    env.vscode_injection = SafeGetEnv("VSCODE_INJECTION");
    if (env.vscode_injection.empty()) {
        env.vscode_injection = SafeGetEnv("VSCODE_PID");
    }
    env.kitty_window_id = SafeGetEnv("KITTY_WINDOW_ID");
    env.alacritty_window_id = SafeGetEnv("ALACRITTY_WINDOW_ID");
    if (env.alacritty_window_id.empty()) {
        env.alacritty_window_id = SafeGetEnv("ALACRITTY_SOCKET");
    }
    env.wezterm_executable = SafeGetEnv("WEZTERM_EXECUTABLE");
    env.ghostty_resources = SafeGetEnv("GHOSTTY_RESOURCES_DIR");
    env.konsole_version = SafeGetEnv("KONSOLE_VERSION");
    env.vte_version = SafeGetEnv("VTE_VERSION");
    env.gnome_terminal_svc = SafeGetEnv("GNOME_TERMINAL_SERVICE");
    env.term = SafeGetEnv("TERM");
    env.colorterm = SafeGetEnv("COLORTERM");
#if defined(_WIN32) || defined(_WIN64)
    env.is_windows = true;
#else
    env.is_windows = false;
#endif
    return env;
}

TerminalHost DetectTerminalHost(const TerminalEnvSnapshot& env) {
    std::string tp = ToLowerAscii(env.term_program);
    std::string term = ToLowerAscii(env.term);

    // 优先识别 VSCode / Cursor 集成终端（避免从 Windows Terminal 启动 IDE 时误判 WT_SESSION）
    if (tp == "vscode" || !env.vscode_injection.empty()) {
        return TerminalHost::VSCode;
    }
    if (!env.wt_session.empty()) {
        return TerminalHost::WindowsTerminal;
    }
    if (!env.kitty_window_id.empty() || term.find("kitty") != std::string::npos) {
        return TerminalHost::Kitty;
    }
    if (!env.alacritty_window_id.empty() || term.find("alacritty") != std::string::npos) {
        return TerminalHost::Alacritty;
    }
    if (!env.wezterm_executable.empty() || tp == "wezterm") {
        return TerminalHost::WezTerm;
    }
    if (!env.ghostty_resources.empty() || tp == "ghostty" || term.find("ghostty") != std::string::npos) {
        return TerminalHost::Ghostty;
    }
    if (tp == "iterm.app") {
        return TerminalHost::ITerm2;
    }
    if (tp == "apple_terminal") {
        return TerminalHost::AppleTerminal;
    }
    if (!env.konsole_version.empty()) {
        return TerminalHost::Konsole;
    }
    if (!env.gnome_terminal_svc.empty() || !env.vte_version.empty()) {
        return TerminalHost::GnomeTerminal;
    }
    if (env.is_windows) {
        return TerminalHost::WindowsConhost;
    }
    return TerminalHost::Unknown;
}

TerminalHost DetectTerminalHost() {
    return DetectTerminalHost(CaptureCurrentTerminalEnv());
}

std::string TerminalHostDisplayName(TerminalHost host) {
    switch (host) {
        case TerminalHost::WindowsTerminal: return "Windows Terminal";
        case TerminalHost::VSCode:          return "VSCode / IDE Integrated Terminal";
        case TerminalHost::WindowsConhost:  return "Windows Console (conhost)";
        case TerminalHost::ITerm2:          return "iTerm2 (macOS)";
        case TerminalHost::AppleTerminal:   return "Apple Terminal.app (macOS)";
        case TerminalHost::Kitty:           return "Kitty Terminal";
        case TerminalHost::Alacritty:       return "Alacritty";
        case TerminalHost::WezTerm:         return "WezTerm";
        case TerminalHost::Ghostty:         return "Ghostty";
        case TerminalHost::GnomeTerminal:   return "GNOME Terminal / VTE";
        case TerminalHost::Konsole:         return "KDE Konsole";
        case TerminalHost::Unknown:
        default:                            return "Generic UTF-8 Terminal";
    }
}

std::string TerminalHostShortKey(TerminalHost host) {
    switch (host) {
        case TerminalHost::WindowsTerminal: return "wt";
        case TerminalHost::VSCode:          return "vscode";
        case TerminalHost::WindowsConhost:  return "conhost";
        case TerminalHost::ITerm2:
        case TerminalHost::AppleTerminal:   return "macos";
        case TerminalHost::Kitty:
        case TerminalHost::Alacritty:
        case TerminalHost::WezTerm:
        case TerminalHost::Ghostty:
        case TerminalHost::GnomeTerminal:
        case TerminalHost::Konsole:         return "linux";
        case TerminalHost::Unknown:
        default:                            return "linux";
    }
}

bool IsSuboptimalConhostFont(const std::string& face_name, int cell_height_px) {
    if (cell_height_px > 0 && cell_height_px < 16) {
        return true;
    }
    std::string trimmed = TrimAscii(face_name);
    if (trimmed.empty()) return true;
    std::string lower = ToLowerAscii(trimmed);
    if (lower == "terminal" || lower == "raster fonts" || lower == "fixedsys" ||
        lower == "nsimsun" || lower == "simsun" || lower == "mingliu" ||
        trimmed == "\xE6\x96\xB0\xE5\xAE\x8B\xE4\xBD\x93" || // 新宋体
        trimmed == "\xE5\xAE\x8B\xE4\xBD\x93") {             // 宋体
        return true;
    }
    return false;
}

std::vector<std::string> ScanInstalledRecommendedFonts() {
    std::vector<std::string> found;
#if defined(_WIN32) || defined(_WIN64)
    std::set<std::string> installed_lower;
    HDC hdc = GetDC(nullptr);
    if (hdc != nullptr) {
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        EnumFontFamiliesExW(hdc, &lf, EnumFontProcW,
                            reinterpret_cast<LPARAM>(&installed_lower), 0);
        ReleaseDC(nullptr, hdc);
    }
    for (const char* rec : kRankedRecommendedFonts) {
        if (installed_lower.count(ToLowerAscii(rec)) > 0) {
            found.emplace_back(rec);
        }
    }
#else
    std::set<std::string> installed_lower;
    bool fc_ok = ProbeFcListFamilies(installed_lower);
    if (fc_ok) {
        for (const char* rec : kRankedRecommendedFonts) {
            if (installed_lower.count(ToLowerAscii(rec)) > 0) {
                found.emplace_back(rec);
            }
        }
    } else {
        std::set<std::string> norm_files;
        std::string home = SafeGetEnv("HOME");
        std::vector<std::string> dirs = {
            "/usr/share/fonts",
            "/usr/local/share/fonts",
            "/System/Library/Fonts",
            "/Library/Fonts"
        };
        if (!home.empty()) {
            dirs.push_back(home + "/.local/share/fonts");
            dirs.push_back(home + "/Library/Fonts");
        }
        for (const auto& d : dirs) {
            ScanFontDirectoryNames(d, norm_files, 0);
        }
        for (const char* rec : kRankedRecommendedFonts) {
            std::string key = NormalizeFontKey(rec);
            for (const auto& f : norm_files) {
                if (f.find(key) != std::string::npos) {
                    found.emplace_back(rec);
                    break;
                }
            }
        }
    }
#endif
    return found;
}

std::string LocateWindowsTerminalSettingsPath() {
#if defined(_WIN32) || defined(_WIN64)
    std::string local_app;
    DWORD needed = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (needed > 1) {
        std::wstring wval(static_cast<size_t>(needed), L'\0');
        DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", &wval[0], needed);
        if (got > 0 && got < needed) {
            wval.resize(got);
            local_app = WideToUtf8(wval.c_str());
        }
    }
    if (local_app.empty()) return "";
    const std::string candidates[3] = {
        local_app + "\\Packages\\Microsoft.WindowsTerminal_8wekyb3d8bbwe\\LocalState\\settings.json",
        local_app + "\\Packages\\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\\LocalState\\settings.json",
        local_app + "\\Microsoft\\Windows Terminal\\settings.json"
    };
    for (const auto& p : candidates) {
        if (FileExists(p)) return p;
    }
#endif
    return "";
}

bool DetectAutoUnicodeRoundedSupport() {
    TerminalEnvSnapshot env = CaptureCurrentTerminalEnv();
    TerminalHost host = DetectTerminalHost(env);
    std::string term_lower = ToLowerAscii(env.term);
    if (term_lower == "dumb") {
        return false;
    }
#if defined(_WIN32) || defined(_WIN64)
    if (host == TerminalHost::WindowsConhost) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut == INVALID_HANDLE_VALUE) {
            return false;
        }
        CONSOLE_FONT_INFOEX cfi{};
        cfi.cbSize = sizeof(cfi);
        if (!GetCurrentConsoleFontEx(hOut, FALSE, &cfi)) {
            return false;
        }
        std::string fl = ToLowerAscii(TrimAscii(WideToUtf8(cfi.FaceName)));
        if (fl.empty() || fl == "terminal" || fl == "raster fonts" || fl == "fixedsys") {
            return false;
        }
    }
#else
    (void)host;
#endif
    return true;
}

TerminalFontReport ProbeTerminalFontEnvironment() {
    TerminalFontReport r;
    TerminalEnvSnapshot env = CaptureCurrentTerminalEnv();
    r.host = DetectTerminalHost(env);
    r.host_name = TerminalHostDisplayName(r.host);

    std::string term_lower = ToLowerAscii(env.term);
    std::string colorterm_lower = ToLowerAscii(env.colorterm);

    r.supports_truecolor = true;
    if (term_lower == "dumb") {
        r.supports_truecolor = false;
    } else if (r.host == TerminalHost::AppleTerminal &&
               colorterm_lower != "truecolor" && colorterm_lower != "24bit") {
        r.supports_truecolor = false;
    }

#if defined(_WIN32) || defined(_WIN64)
    if (r.host == TerminalHost::WindowsConhost) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut != INVALID_HANDLE_VALUE) {
            CONSOLE_FONT_INFOEX cfi{};
            cfi.cbSize = sizeof(cfi);
            if (GetCurrentConsoleFontEx(hOut, FALSE, &cfi)) {
                r.active_conhost_font = WideToUtf8(cfi.FaceName);
                r.active_conhost_font_px = static_cast<int>(cfi.dwFontSize.Y);
            }
        }
    }
#endif

    r.supports_unicode_rounded = DetectAutoUnicodeRoundedSupport();

    r.installed_recommended_fonts = ScanInstalledRecommendedFonts();
    if (!r.installed_recommended_fonts.empty()) {
        r.best_recommended_font = r.installed_recommended_fonts.front();
    } else {
#if defined(_WIN32) || defined(_WIN64)
        r.best_recommended_font = "Cascadia Mono";
#elif defined(__APPLE__)
        r.best_recommended_font = "Menlo";
#else
        r.best_recommended_font = "DejaVu Sans Mono";
#endif
    }

    r.wt_settings_path = LocateWindowsTerminalSettingsPath();
    if (!r.wt_settings_path.empty()) {
        std::string content;
        if (ReadFileToString(r.wt_settings_path, content)) {
            std::string lower_content = ToLowerAscii(content);
            r.wt_profile_installed = (lower_content.find(ToLowerAscii(kRetroWtProfileGuid)) != std::string::npos);
        }
    }

    return r;
}

bool ValidateBalancedJsonc(const std::string& content) {
    std::vector<char> stack;
    size_t pos = 0;
    bool saw_root = false;
    while (pos < content.size()) {
        if (!SkipWsAndComments(content, pos)) return false;
        if (pos >= content.size()) break;
        char c = content[pos];
        if (c == '"') {
            std::string dummy;
            if (!ParseJsonString(content, pos, dummy)) return false;
            continue;
        }
        if (c == '{' || c == '[') {
            saw_root = true;
            stack.push_back(c);
        } else if (c == '}') {
            if (stack.empty() || stack.back() != '{') return false;
            stack.pop_back();
        } else if (c == ']') {
            if (stack.empty() || stack.back() != '[') return false;
            stack.pop_back();
        }
        pos++;
    }
    return saw_root && stack.empty();
}

WtPatchResult PatchWindowsTerminalSettingsJson(const std::string& original_json,
                                               const std::string& exe_path,
                                               const std::string& font_face) {
    WtPatchResult res;
    if (original_json.empty()) {
        res.error = "settings.json is empty.";
        return res;
    }

    // 跳过可选 UTF-8 BOM
    size_t start_pos = 0;
    if (original_json.size() >= 3 &&
        static_cast<unsigned char>(original_json[0]) == 0xEF &&
        static_cast<unsigned char>(original_json[1]) == 0xBB &&
        static_cast<unsigned char>(original_json[2]) == 0xBF) {
        start_pos = 3;
    }

    if (!ValidateBalancedJsonc(original_json.substr(start_pos))) {
        res.error = "Original settings.json has unbalanced braces/brackets or unterminated strings/comments.";
        return res;
    }

    size_t root_open = start_pos;
    if (!SkipWsAndComments(original_json, root_open) ||
        root_open >= original_json.size() || original_json[root_open] != '{') {
        res.error = "Root JSON object '{' not found in settings.json.";
        return res;
    }
    size_t root_close = FindMatchingClose(original_json, root_open, '{', '}');
    if (root_close == std::string::npos) {
        res.error = "Root JSON object is not closed.";
        return res;
    }

    size_t profiles_val_pos = 0;
    if (!FindKeyValueStartInObject(original_json, root_open, root_close, "profiles", profiles_val_pos)) {
        res.error = "Key \"profiles\" not found in settings.json.";
        return res;
    }

    size_t list_open = std::string::npos;
    size_t list_close = std::string::npos;

    if (original_json[profiles_val_pos] == '[') {
        // Legacy format: "profiles": [ ... ]
        list_open = profiles_val_pos;
        list_close = FindMatchingClose(original_json, list_open, '[', ']');
    } else if (original_json[profiles_val_pos] == '{') {
        // Standard format: "profiles": { "defaults": {...}, "list": [ ... ] }
        size_t prof_close = FindMatchingClose(original_json, profiles_val_pos, '{', '}');
        if (prof_close == std::string::npos) {
            res.error = "Malformed \"profiles\" object in settings.json.";
            return res;
        }
        size_t list_val_pos = 0;
        if (FindKeyValueStartInObject(original_json, profiles_val_pos, prof_close, "list", list_val_pos)) {
            if (original_json[list_val_pos] != '[') {
                res.error = "\"profiles.list\" is not an array.";
                return res;
            }
            list_open = list_val_pos;
            list_close = FindMatchingClose(original_json, list_open, '[', ']');
        } else {
            // "profiles" object exists without a "list" array: insert "list": [ <profile> ] cleanly
            std::string prof_indent = DetectLineIndent(original_json, prof_close);
            std::string entry_indent = prof_indent + "    ";
            std::string item_indent = entry_indent + "    ";
            std::string profile_obj = BuildWtProfileJsonObject(exe_path, font_face, item_indent);

            // Find last non-ws/non-comment token inside profiles object
            size_t scan = profiles_val_pos + 1;
            size_t last_tok = std::string::npos;
            char last_ch = 0;
            while (scan < prof_close) {
                if (!SkipWsAndComments(original_json, scan) || scan >= prof_close) break;
                if (original_json[scan] == '"') {
                    std::string dummy;
                    if (!ParseJsonString(original_json, scan, dummy)) break;
                    last_tok = scan - 1;
                    last_ch = '"';
                    continue;
                }
                last_tok = scan;
                last_ch = original_json[scan];
                scan++;
            }

            std::string patched = original_json;
            std::string insert_block = "\n" + entry_indent + "\"list\": [\n" +
                                       item_indent + profile_obj + "\n" +
                                       entry_indent + "]\n" + prof_indent;
            if (last_tok != std::string::npos && last_ch != ',') {
                patched.insert(prof_close, insert_block);
                patched.insert(last_tok + 1, ",");
            } else {
                patched.insert(prof_close, insert_block);
            }

            if (!ValidateBalancedJsonc(patched.substr(start_pos))) {
                res.error = "Patched settings.json failed structural validation.";
                return res;
            }
            res.ok = true;
            res.updated_existing = false;
            res.patched_content = std::move(patched);
            return res;
        }
    } else {
        res.error = "Unsupported \"profiles\" value type in settings.json.";
        return res;
    }

    if (list_open == std::string::npos || list_close == std::string::npos) {
        res.error = "Could not locate closing ']' of profiles list.";
        return res;
    }

    // 扫描 profiles.list 中是否已存在我们的确定性 GUID
    std::string target_guid_lower = ToLowerAscii(kRetroWtProfileGuid);
    size_t existing_start = std::string::npos;
    size_t existing_end = std::string::npos;
    size_t last_tok_pos = std::string::npos;
    char last_tok_ch = 0;
    std::string detected_item_indent;

    size_t pos = list_open + 1;
    while (pos < list_close) {
        if (!SkipWsAndComments(original_json, pos) || pos >= list_close) break;
        char c = original_json[pos];
        if (c == ',') {
            last_tok_pos = pos;
            last_tok_ch = ',';
            pos++;
            continue;
        }
        if (c == '{') {
            size_t obj_close = FindMatchingClose(original_json, pos, '{', '}');
            if (obj_close == std::string::npos || obj_close >= list_close) {
                res.error = "Malformed profile entry inside profiles list.";
                return res;
            }
            if (detected_item_indent.empty()) {
                detected_item_indent = DetectLineIndent(original_json, pos);
            }
            size_t guid_val_pos = 0;
            if (FindKeyValueStartInObject(original_json, pos, obj_close, "guid", guid_val_pos)) {
                std::string guid_str;
                size_t tmp_pos = guid_val_pos;
                if (ParseJsonString(original_json, tmp_pos, guid_str)) {
                    if (ToLowerAscii(guid_str) == target_guid_lower) {
                        existing_start = pos;
                        existing_end = obj_close;
                    }
                }
            }
            last_tok_pos = obj_close;
            last_tok_ch = '}';
            pos = obj_close + 1;
            continue;
        }
        // Other unexpected element inside array: skip safely
        size_t before = pos;
        if (!SkipJsonValue(original_json, pos)) {
            res.error = "Unexpected token inside profiles list.";
            return res;
        }
        if (pos > before) {
            last_tok_pos = pos - 1;
            last_tok_ch = original_json[pos - 1];
        }
    }

    std::string patched = original_json;
    if (existing_start != std::string::npos && existing_end != std::string::npos) {
        std::string indent = DetectLineIndent(original_json, existing_start);
        std::string new_obj = BuildWtProfileJsonObject(exe_path, font_face, indent);
        patched.replace(existing_start, existing_end - existing_start + 1, new_obj);
        res.updated_existing = true;
    } else {
        std::string close_indent = DetectLineIndent(original_json, list_close);
        std::string item_indent = detected_item_indent.empty() ? (close_indent + "    ") : detected_item_indent;
        std::string new_obj = BuildWtProfileJsonObject(exe_path, font_face, item_indent);

        std::string insertion = "\n" + item_indent + new_obj + "\n" + close_indent;
        if (last_tok_pos == std::string::npos) {
            // Empty list []
            patched.insert(list_close, insertion);
        } else if (last_tok_ch == ',') {
            // JSONC trailing comma already present -> do NOT add duplicate comma
            patched.insert(list_close, insertion);
        } else {
            // Standard JSON: append comma right after last profile element, then insert new object before ']'
            patched.insert(list_close, insertion);
            patched.insert(last_tok_pos + 1, ",");
        }
        res.updated_existing = false;
    }

    if (!ValidateBalancedJsonc(patched.substr(start_pos))) {
        res.error = "Patched settings.json failed balanced JSONC verification.";
        return res;
    }

    res.ok = true;
    res.patched_content = std::move(patched);
    return res;
}

WtPatchResult ApplyWindowsTerminalProfile(const std::string& settings_path_override,
                                          bool dry_run,
                                          const std::string& exe_path_override,
                                          const std::string& font_face_override) {
    WtPatchResult res;
    res.dry_run = dry_run;

    std::string settings_path = settings_path_override.empty()
        ? LocateWindowsTerminalSettingsPath()
        : settings_path_override;
    res.settings_path = settings_path;

    if (settings_path.empty() || !FileExists(settings_path)) {
        res.error = "Windows Terminal settings.json not found on this machine.";
        return res;
    }

    std::string original;
    if (!ReadFileToString(settings_path, original)) {
        res.error = "Failed to read settings.json: " + settings_path;
        return res;
    }

    std::string exe_path = exe_path_override.empty() ? ResolveCurrentExecutablePath() : exe_path_override;
    std::string font_face = font_face_override;
    if (font_face.empty()) {
        TerminalFontReport rep = ProbeTerminalFontEnvironment();
        font_face = rep.best_recommended_font;
    }

    WtPatchResult patch = PatchWindowsTerminalSettingsJson(original, exe_path, font_face);
    patch.settings_path = settings_path;
    patch.dry_run = dry_run;
    if (!patch.ok) {
        return patch;
    }
    if (dry_run) {
        return patch;
    }

    // 强制先创建带时间戳的完整备份，备份失败立即中止
    std::string ts = MakeTimestampSuffix();
    std::string backup_path = settings_path + ".retro-bak-" + ts;
    for (int seq = 1; FileExists(backup_path) && seq <= 99; ++seq) {
        backup_path = settings_path + ".retro-bak-" + ts + "-" + std::to_string(seq);
    }
    if (!WriteStringToFile(backup_path, original)) {
        patch.ok = false;
        patch.error = "Failed to write mandatory backup file: " + backup_path;
        return patch;
    }
    std::string verify_backup;
    if (!ReadFileToString(backup_path, verify_backup) || verify_backup != original) {
        patch.ok = false;
        patch.error = "Backup verification failed; aborted without modifying settings.json.";
        return patch;
    }
    patch.backup_path = backup_path;

    // 写入临时文件并原子替换目标 settings.json（附带进程 PID 防并发碰撞）
#if defined(_WIN32) || defined(_WIN64)
    unsigned long pid_num = static_cast<unsigned long>(GetCurrentProcessId());
#else
    unsigned long pid_num = static_cast<unsigned long>(getpid());
#endif
    std::string tmp_path = settings_path + ".retro-tmp." + std::to_string(pid_num);
    if (!WriteStringToFile(tmp_path, patch.patched_content)) {
        RemoveFileQuiet(tmp_path);
        patch.ok = false;
        patch.error = "Failed to write temporary settings file: " + tmp_path;
        return patch;
    }
    if (!AtomicReplaceFile(tmp_path, settings_path)) {
        RemoveFileQuiet(tmp_path);
        patch.ok = false;
        patch.error = "Failed to atomically replace settings.json (backup preserved at " + backup_path + ").";
        return patch;
    }

    return patch;
}

int RunFontCheckCli(const std::string& configured_border_style) {
    EnsureCliUtf8Console();
    TerminalFontReport rep = ProbeTerminalFontEnvironment();
    BorderStyle pref = BorderStyleFromString(configured_border_style);
    BorderStyle resolved = (pref == BorderStyle::Auto)
        ? (rep.supports_unicode_rounded ? BorderStyle::Rounded : BorderStyle::Ascii)
        : pref;

    std::cout << "\n===================================================================\n";
    std::cout << "  TERMINAL RETRO ARCADE v1.4.0 — FONT & TERMINAL DIAGNOSTIC\n";
    std::cout << "===================================================================\n";
    std::cout << "  Host Terminal      : " << rep.host_name << "\n";
    std::cout << "  24-bit TrueColor   : " << (rep.supports_truecolor ? "YES" : "LIMITED (fallback recommended)") << "\n";
    std::cout << "  Border Style       : " << BorderStyleToString(pref)
              << " -> resolved: " << BorderStyleToString(resolved) << "\n";
    if (!rep.active_conhost_font.empty()) {
        std::cout << "  Active conhost Font: " << rep.active_conhost_font
                  << " (" << rep.active_conhost_font_px << "px)\n";
    }
    std::cout << "  Recommended Pick   : " << rep.best_recommended_font << "\n";
    std::cout << "  Installed Matches  : ";
    if (rep.installed_recommended_fonts.empty()) {
        std::cout << "(none of ranked CJK/mono list detected — see 'retro font guide')\n";
    } else {
        for (size_t i = 0; i < rep.installed_recommended_fonts.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << rep.installed_recommended_fonts[i];
        }
        std::cout << "\n";
    }
    if (!rep.wt_settings_path.empty()) {
        std::cout << "  Windows Terminal   : " << (rep.wt_profile_installed ? "Retro Arcade profile INSTALLED" : "detected (profile not yet added)") << "\n";
    }

    std::cout << "\n--- 1. CJK 2:1 Width Alignment Ruler (vertical pipes should line up) ---\n";
    std::cout << "  |中文宽度对齐检测|\n";
    std::cout << "  |1234567890123456|\n";

    std::cout << "\n--- 2. Half-Block Seam Check (horizontal gaps mean lineHeight > 1.0) ---\n";
    std::cout << "  ";
    for (int i = 0; i < 24; ++i) {
        int r = 70 + (i * 7);
        int g = 180 - (i * 3);
        int b = 245 - (i * 4);
        std::cout << "\033[38;2;" << r << ";" << g << ";" << b << "m"
                  << "\033[48;2;" << r << ";" << g << ";" << b << "m\xE2\x96\x80";
    }
    std::cout << "\033[0m\n  ";
    for (int i = 0; i < 24; ++i) {
        int r = 70 + (i * 7);
        int g = 180 - (i * 3);
        int b = 245 - (i * 4);
        std::cout << "\033[38;2;" << r << ";" << g << ";" << b << "m"
                  << "\033[48;2;" << r << ";" << g << ";" << b << "m\xE2\x96\x80";
    }
    std::cout << "\033[0m\n";

    std::cout << "\n--- 3. Rounded Box-Drawing & SGR Font Weight Sample ---\n";
    {
        std::string bar37;
        for (int i = 0; i < 37; ++i) bar37 += "\xE2\x94\x80";
        std::cout << "  \xE2\x95\xAD" << bar37 << "\xE2\x95\xAE\n";
        std::cout << "  \xE2\x94\x82 \033[1mBold\033[0m  Regular  \033[2mDim\033[0m  \033[4mUnderline\033[0m  \xE2\x9C\x93 OK \xE2\x94\x82\n";
        std::cout << "  \xE2\x95\xB0" << bar37 << "\xE2\x95\xAF\n";
    }

    std::cout << "\n--- Next Action ---\n";
    if (rep.host == TerminalHost::WindowsTerminal || !rep.wt_settings_path.empty()) {
        std::cout << "  * Windows Terminal: run 'retro font setup-wt --dry-run' to preview a dedicated\n";
        std::cout << "    \"Retro Arcade\" profile (lineHeight=1.0, font=" << rep.best_recommended_font << ").\n";
    }
    if (rep.host == TerminalHost::VSCode) {
        std::cout << "  * VSCode / IDE    : run 'retro font guide vscode' for copy-paste settings.json.\n";
    } else if (rep.host == TerminalHost::WindowsConhost) {
        std::cout << "  * Legacy conhost  : auto-switches to crisp TrueType font on launch & restores on exit.\n";
        std::cout << "    For best 60FPS experience, consider Windows Terminal ('retro font guide wt').\n";
    } else {
        std::cout << "  * Terminal Config : run 'retro font guide " << TerminalHostShortKey(rep.host) << "' for tailored settings.\n";
    }
    std::cout << "  * Border Fallback : if rounded corners look garbled, run 'retro config set-border ascii'.\n";
    std::cout << "===================================================================\n\n";
    return 0;
}

int RunFontSetupWtCli(bool dry_run, const std::string& exe_path) {
    EnsureCliUtf8Console();
    TerminalFontReport rep = ProbeTerminalFontEnvironment();
    WtPatchResult res = ApplyWindowsTerminalProfile("", dry_run, exe_path, rep.best_recommended_font);

    std::cout << "\n===================================================================\n";
    std::cout << "  WINDOWS TERMINAL PROFILE SETUP " << (dry_run ? "(DRY RUN)" : "") << "\n";
    std::cout << "===================================================================\n";
    if (!res.ok) {
        std::cout << "  [WARN] " << res.error << "\n";
        std::cout << "  Tip: Run 'retro font guide wt' to view the JSON profile snippet manually.\n";
        std::cout << "===================================================================\n\n";
        return 1;
    }

    std::cout << "  Settings File : " << res.settings_path << "\n";
    std::cout << "  Profile Name  : Retro Arcade (GUID " << kRetroWtProfileGuid << ")\n";
    std::cout << "  Selected Font : " << rep.best_recommended_font << " (size 13, lineHeight 1.0)\n";
    std::cout << "  Action        : " << (res.updated_existing ? "Update existing Retro Arcade profile" : "Add dedicated Retro Arcade profile") << "\n";
    std::cout << "  Safety        : defaultProfile & all other profiles remain UNTOUCHED.\n";

    if (dry_run) {
        std::cout << "\n  [DRY-RUN] Preview passed validation (0 bytes written to disk).\n";
        std::cout << "  Run 'retro font setup-wt' without --dry-run to back up and apply.\n";
    } else {
        std::cout << "  Backup Saved  : " << res.backup_path << "\n";
        std::cout << "\n  [OK] Applied! Open the '+' dropdown in Windows Terminal and pick \"Retro Arcade\".\n";
        std::cout << "  Rollback (PS) : Copy-Item -Force \"" << res.backup_path << "\" \"" << res.settings_path << "\"\n";
        std::cout << "  Rollback (CMD): cmd /c copy /y \"" << res.backup_path << "\" \"" << res.settings_path << "\"\n";
    }
    std::cout << "===================================================================\n\n";
    return 0;
}

int RunFontGuideCli(const std::string& target) {
    EnsureCliUtf8Console();
    TerminalFontReport rep = ProbeTerminalFontEnvironment();
    std::string key = ToLowerAscii(TrimAscii(target));
    if (key.empty()) {
        key = TerminalHostShortKey(rep.host);
    }

    std::string section = "linux";
    if (key == "wt" || key == "windowsterminal" || key == "windows") {
        section = "wt";
    } else if (key == "vscode" || key == "cursor" || key == "ide") {
        section = "vscode";
    } else if (key == "conhost" || key == "cmd" || key == "powershell") {
        section = "conhost";
    } else if (key == "macos" || key == "mac" || key == "iterm" || key == "iterm2") {
        section = "macos";
    } else if (key == "linux" || key == "kitty" || key == "alacritty" || key == "wezterm" || key == "ghostty") {
        section = "linux";
    }

    const std::string& font = rep.best_recommended_font;
    std::cout << "\n===================================================================\n";
    std::cout << "  TERMINAL RETRO ARCADE v1.4.0 — FONT & LINE-HEIGHT GUIDE (" << section << ")\n";
    std::cout << "  Detected Local Font Pick: " << font << "\n";
    std::cout << "===================================================================\n\n";

    if (section == "wt") {
        std::cout << "[Windows Terminal]\n";
        std::cout << "  Fastest safe setup (creates backup + dedicated \"Retro Arcade\" profile):\n";
        std::cout << "    retro font setup-wt --dry-run\n";
        std::cout << "    retro font setup-wt\n\n";
        std::cout << "  Or add manually inside \"profiles\" -> \"list\" in settings.json:\n";
        std::cout << BuildWtProfileJsonObject(ResolveCurrentExecutablePath(), font, "  ") << "\n\n";
    } else if (section == "vscode") {
        std::cout << "[VSCode / Cursor Integrated Terminal — settings.json]\n";
        std::cout << "  {\n";
        std::cout << "    \"terminal.integrated.fontFamily\": \"" << EscapeJsonString(font) << ", Cascadia Mono, Consolas, monospace\",\n";
        std::cout << "    \"terminal.integrated.fontSize\": 13,\n";
        std::cout << "    \"terminal.integrated.lineHeight\": 1.0,\n";
        std::cout << "    \"terminal.integrated.gpuAcceleration\": \"on\"\n";
        std::cout << "  }\n\n";
        std::cout << "  Tip: lineHeight = 1.0 eliminates thin horizontal gaps between half-block pixels.\n\n";
    } else if (section == "conhost") {
        std::cout << "[Legacy Windows Console (conhost.exe)]\n";
        std::cout << "  * Retro Arcade automatically switches raster/SimSun fonts to a crisp TrueType\n";
        std::cout << "    monospace font (" << font << ", 18px) on launch and restores on exit.\n";
        std::cout << "  * To disable auto-switching: run 'retro config set-conhost-font off'.\n";
        std::cout << "  * For smoother 60 FPS TrueColor & rounded borders, Windows Terminal is recommended.\n\n";
    } else if (section == "macos") {
        std::cout << "[macOS — iTerm2 / Ghostty / WezTerm / Kitty]\n";
        std::cout << "  * Note: Built-in Apple Terminal.app lacks full 24-bit TrueColor; iTerm2/WezTerm/Ghostty/Kitty recommended.\n";
        std::cout << "  * Recommended Font: \"" << font << "\" (or Sarasa Term SC / Maple Mono CN for exact 2:1 CJK).\n";
        std::cout << "  * iTerm2: Profiles -> Text -> Font = " << font << " 13pt, Vertical spacing = 100%.\n";
        std::cout << "  * WezTerm (~/.wezterm.lua):\n";
        std::cout << "      config.font = wezterm.font('" << font << "')\n";
        std::cout << "      config.line_height = 1.0\n\n";
    } else {
        std::cout << "[Linux / Modern Terminals — Kitty / Alacritty / WezTerm / Ghostty]\n";
        std::cout << "  * Recommended Font: \"" << font << "\" (or Sarasa Term SC / Noto Sans Mono + CJK fallback).\n\n";
        std::cout << "  # Kitty (~/.config/kitty/kitty.conf)\n";
        std::cout << "    font_family      " << font << "\n";
        std::cout << "    font_size        13.0\n";
        std::cout << "    modify_font cell_height 100%\n\n";
        std::cout << "  # Alacritty (~/.config/alacritty/alacritty.toml)\n";
        std::cout << "    [font]\n";
        std::cout << "    size = 13.0\n";
        std::cout << "    normal = { family = \"" << EscapeJsonString(font) << "\" }\n\n";
        std::cout << "  # Ghostty (~/.config/ghostty/config)\n";
        std::cout << "    font-family = " << font << "\n";
        std::cout << "    font-size = 13\n\n";
    }

    std::cout << "  Other targets: retro font guide [wt|vscode|conhost|macos|linux]\n";
    std::cout << "===================================================================\n\n";
    return 0;
}

} // namespace retro
