#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iterator>
#include <sstream>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace retro {

namespace {

thread_local const CloudSyncWorker* g_active_cloud_worker = nullptr;

#if defined(_WIN32) || defined(_WIN64)
struct WinHttpAsyncState {
    std::atomic<int> refs{1};      // Caller ref (+1 while registered with WinHttpSetStatusCallback)
    HANDLE step_event = nullptr;   // Auto-reset event signaled per async WinHTTP step
    HANDLE closed_event = nullptr; // Manual-reset event signaled on HANDLE_CLOSING
    std::atomic<DWORD> last_status{0};
    std::atomic<DWORD> avail_bytes{0};
    std::atomic<DWORD> read_bytes{0};
    std::atomic<DWORD> async_error{0};
    std::wstring headers;          // Heap-owned so async WinHttpSendRequest outlives early teardown
    std::string body_copy;         // Heap-owned so async WinHttpSendRequest outlives early teardown
    std::vector<char> read_buf;    // Heap-owned so async WinHttpReadData outlives early teardown

    void Release() {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            if (step_event) ::CloseHandle(step_event);
            if (closed_event) ::CloseHandle(closed_event);
            delete this;
        }
    }
};

void CALLBACK WinHttpAsyncCallback(HINTERNET /*hInternet*/,
                                   DWORD_PTR dwContext,
                                   DWORD dwInternetStatus,
                                   LPVOID lpvStatusInformation,
                                   DWORD dwStatusInformationLength) {
    if (dwContext == 0) return;
    auto* st = reinterpret_cast<WinHttpAsyncState*>(dwContext);
    switch (dwInternetStatus) {
        case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
        case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
            st->last_status.store(dwInternetStatus, std::memory_order_release);
            if (st->step_event) ::SetEvent(st->step_event);
            break;
        case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE: {
            DWORD bytes = 0;
            if (lpvStatusInformation && dwStatusInformationLength >= sizeof(DWORD)) {
                bytes = *static_cast<const DWORD*>(lpvStatusInformation);
            }
            st->avail_bytes.store(bytes, std::memory_order_release);
            st->last_status.store(dwInternetStatus, std::memory_order_release);
            if (st->step_event) ::SetEvent(st->step_event);
            break;
        }
        case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
            st->read_bytes.store(dwStatusInformationLength, std::memory_order_release);
            st->last_status.store(dwInternetStatus, std::memory_order_release);
            if (st->step_event) ::SetEvent(st->step_event);
            break;
        case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: {
            DWORD err = ERROR_WINHTTP_OPERATION_CANCELLED;
            if (lpvStatusInformation) {
                const auto* async_res = static_cast<const WINHTTP_ASYNC_RESULT*>(lpvStatusInformation);
                err = async_res->dwError;
            }
            st->async_error.store(err, std::memory_order_release);
            st->last_status.store(dwInternetStatus, std::memory_order_release);
            if (st->step_event) ::SetEvent(st->step_event);
            break;
        }
        case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
            if (st->closed_event) ::SetEvent(st->closed_event);
            st->Release();
            break;
        default:
            break;
    }
}

struct HInternetGuard {
    HINTERNET h = nullptr;
    ~HInternetGuard() {
        if (h) WinHttpCloseHandle(h);
    }
};
#endif

#if defined(_WIN32) || defined(_WIN64)
std::wstring Utf8ToWide(const std::string& str) {
    if (str.empty()) return std::wstring();
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()), nullptr, 0);
    if (size_needed <= 0) return std::wstring();
    std::wstring result(size_needed, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()), &result[0], size_needed);
    return result;
}

std::string FormatWinHttpError(DWORD err) {
    switch (err) {
        case ERROR_WINHTTP_TIMEOUT: return "request_timeout";
        case ERROR_WINHTTP_CANNOT_CONNECT: return "cannot_connect";
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "dns_resolution_failed";
        case ERROR_WINHTTP_CONNECTION_ERROR: return "connection_error";
        case ERROR_WINHTTP_SECURE_FAILURE: return "tls_handshake_failed";
        case ERROR_WINHTTP_INVALID_URL: return "invalid_url";
        default: {
            std::ostringstream oss;
            oss << "winhttp_error_" << err;
            return oss.str();
        }
    }
}
#endif

// ---------- Zero-Dependency Safe JSON Parser Helpers ----------

void SkipWs(const std::string& s, size_t& pos) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
}

void AppendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool ParseHex4(const std::string& s, size_t pos, uint32_t& out) {
    if (pos + 4 > s.size()) return false;
    uint32_t val = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = s[pos + i];
        val <<= 4;
        if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + (c - 'A'));
        else return false;
    }
    out = val;
    return true;
}

bool ParseJsonStringAt(const std::string& s, size_t& pos, std::string& out) {
    SkipWs(s, pos);
    if (pos >= s.size() || s[pos] != '"') return false;
    ++pos;
    out.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < s.size()) {
            char esc = s[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (ParseHex4(s, pos, cp)) {
                        pos += 4;
                        AppendUtf8Codepoint(out, cp);
                    }
                    break;
                }
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

// Find a top-level field's value position inside a JSON object string (ignoring nested objects/arrays & string literals)
bool FindTopLevelFieldValuePos(const std::string& obj, const std::string& target_key, size_t& out_val_pos) {
    size_t pos = 0;
    SkipWs(obj, pos);
    if (pos >= obj.size() || obj[pos] != '{') return false;
    ++pos;

    int depth = 1;
    bool expect_key = true;
    while (pos < obj.size() && depth > 0) {
        SkipWs(obj, pos);
        if (pos >= obj.size()) break;
        char c = obj[pos];

        if (depth == 1 && expect_key) {
            if (c == '}') return false;
            if (c == ',') {
                ++pos;
                continue;
            }
            if (c != '"') return false;
            std::string key;
            if (!ParseJsonStringAt(obj, pos, key)) return false;
            SkipWs(obj, pos);
            if (pos >= obj.size() || obj[pos] != ':') return false;
            ++pos;
            SkipWs(obj, pos);
            if (key == target_key) {
                out_val_pos = pos;
                return true;
            }
            expect_key = false;
            continue;
        }

        // Skip value at depth 1 or inside nested structures
        if (c == '"') {
            std::string dummy;
            if (!ParseJsonStringAt(obj, pos, dummy)) return false;
        } else if (c == '{' || c == '[') {
            ++depth;
            ++pos;
        } else if (c == '}' || c == ']') {
            --depth;
            ++pos;
            if (depth == 1) expect_key = false;
        } else if (c == ',' && depth == 1) {
            ++pos;
            expect_key = true;
        } else {
            ++pos;
        }
    }
    return false;
}

bool ExtractBalancedSpan(const std::string& s, size_t start_pos, char open_ch, char close_ch, std::string& out) {
    if (start_pos >= s.size() || s[start_pos] != open_ch) return false;
    int depth = 0;
    bool in_string = false;
    bool escaped = false;
    for (size_t i = start_pos; i < s.size(); ++i) {
        char c = s[i];
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') {
            in_string = true;
        } else if (c == open_ch) {
            ++depth;
        } else if (c == close_ch) {
            --depth;
            if (depth == 0) {
                out = s.substr(start_pos, i - start_pos + 1);
                return true;
            }
        }
    }
    return false;
}

bool ExtractJsonString(const std::string& obj, const std::string& key, std::string& out) {
    size_t val_pos = 0;
    if (!FindTopLevelFieldValuePos(obj, key, val_pos)) return false;
    return ParseJsonStringAt(obj, val_pos, out);
}

bool ExtractJsonInt64(const std::string& obj, const std::string& key, int64_t& out) {
    size_t cur = 0;
    if (!FindTopLevelFieldValuePos(obj, key, cur)) return false;
    SkipWs(obj, cur);
    if (cur >= obj.size()) return false;
    size_t start = cur;
    if (obj[cur] == '-') ++cur;
    if (cur >= obj.size() || !std::isdigit(static_cast<unsigned char>(obj[cur]))) {
        return false;
    }
    while (cur < obj.size() && std::isdigit(static_cast<unsigned char>(obj[cur]))) {
        ++cur;
    }
    std::string num_str = obj.substr(start, cur - start);
    errno = 0;
    char* endptr = nullptr;
    long long parsed = std::strtoll(num_str.c_str(), &endptr, 10);
    if (endptr == num_str.c_str() || *endptr != '\0') return false;
    if (errno == ERANGE) {
        out = (parsed < 0) ? INT64_MIN : INT64_MAX;
        return true;
    }
    out = static_cast<int64_t>(parsed);
    return true;
}

bool ExtractJsonInt(const std::string& obj, const std::string& key, int& out) {
    int64_t v = 0;
    if (!ExtractJsonInt64(obj, key, v)) return false;
    v = std::clamp<int64_t>(v, static_cast<int64_t>(INT_MIN), static_cast<int64_t>(INT_MAX));
    out = static_cast<int>(v);
    return true;
}

std::string SanitizeHeaderValue(const std::string& raw) {
    std::string clean;
    clean.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c < 0x20 || c == 0x7F) continue; // Strip CR/LF/control chars to prevent header injection
        clean.push_back(static_cast<char>(c));
    }
    return clean;
}

bool ExtractJsonBool(const std::string& obj, const std::string& key, bool& out) {
    size_t cur = 0;
    if (!FindTopLevelFieldValuePos(obj, key, cur)) return false;
    SkipWs(obj, cur);
    if (obj.compare(cur, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (obj.compare(cur, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

bool ExtractJsonObject(const std::string& obj, const std::string& key, std::string& out_obj) {
    size_t cur = 0;
    if (!FindTopLevelFieldValuePos(obj, key, cur)) return false;
    SkipWs(obj, cur);
    if (cur >= obj.size() || obj[cur] != '{') return false;
    return ExtractBalancedSpan(obj, cur, '{', '}', out_obj);
}

bool ExtractJsonArrayObjects(const std::string& obj, const std::string& key, std::vector<std::string>& out_objs) {
    out_objs.clear();
    size_t cur = 0;
    if (!FindTopLevelFieldValuePos(obj, key, cur)) return false;
    SkipWs(obj, cur);
    if (cur >= obj.size() || obj[cur] != '[') return false;

    std::string arr;
    if (!ExtractBalancedSpan(obj, cur, '[', ']', arr)) return false;

    bool in_string = false;
    bool escaped = false;
    int brace_depth = 0;
    size_t item_start = std::string::npos;

    for (size_t i = 1; i + 1 < arr.size(); ++i) {
        char c = arr[i];
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
            continue;
        }
        if (c == '"') {
            in_string = true;
            continue;
        }
        if (c == '{') {
            if (brace_depth == 0) item_start = i;
            ++brace_depth;
        } else if (c == '}') {
            --brace_depth;
            if (brace_depth == 0 && item_start != std::string::npos) {
                out_objs.push_back(arr.substr(item_start, i - item_start + 1));
                item_start = std::string::npos;
            }
        }
    }
    return true;
}

ParamRecord ParseParamRecordJson(const std::string& obj_str) {
    ParamRecord rec;
    ExtractJsonString(obj_str, "week_id", rec.week_id);
    ExtractJsonString(obj_str, "game_id", rec.game_id);
    ExtractJsonString(obj_str, "map_size", rec.params.map_size);
    ExtractJsonString(obj_str, "speed_tier", rec.params.speed_tier);
    ExtractJsonInt(obj_str, "accel_bps", rec.params.accel_bps);
    ExtractJsonInt(obj_str, "high_score", rec.high_score);
    ExtractJsonInt(obj_str, "play_count", rec.play_count);
    ExtractJsonInt(obj_str, "total_coins", rec.total_coins);
    int cleared_i = 0;
    bool cleared_b = false;
    if (ExtractJsonInt(obj_str, "best_cleared", cleared_i)) {
        rec.best_cleared = (cleared_i != 0);
    } else if (ExtractJsonBool(obj_str, "best_cleared", cleared_b)) {
        rec.best_cleared = cleared_b;
    }
    rec.params = NormalizeParamKey(rec.game_id, rec.params);
    return rec;
}

OverallRankEntry ParseOverallEntryJson(const std::string& obj_str, int fallback_rank) {
    OverallRankEntry e;
    ExtractJsonInt(obj_str, "rank", e.rank);
    ExtractJsonString(obj_str, "public_id", e.public_id);
    ExtractJsonString(obj_str, "nickname", e.nickname);
    ExtractJsonInt(obj_str, "overall_score", e.overall_score);
    ExtractJsonInt(obj_str, "dino_score", e.dino_score);
    ExtractJsonInt(obj_str, "snake_score", e.snake_score);
    ExtractJsonInt(obj_str, "tetris_score", e.tetris_score);
    ExtractJsonInt(obj_str, "mario_score", e.mario_score);
    ExtractJsonInt(obj_str, "dino_norm", e.dino_norm);
    ExtractJsonInt(obj_str, "snake_norm", e.snake_norm);
    ExtractJsonInt(obj_str, "tetris_norm", e.tetris_norm);
    ExtractJsonInt(obj_str, "mario_norm", e.mario_norm);
    ExtractJsonInt(obj_str, "total_coins", e.total_coins);
    ExtractJsonInt(obj_str, "total_plays", e.total_plays);
    if (e.nickname.empty()) e.nickname = "RetroGeek";
    if (e.rank <= 0) e.rank = fallback_rank;
    return e;
}

GameRankEntry ParseGameEntryJson(const std::string& obj_str, int fallback_rank) {
    GameRankEntry e;
    ExtractJsonInt(obj_str, "rank", e.rank);
    ExtractJsonString(obj_str, "public_id", e.public_id);
    ExtractJsonString(obj_str, "nickname", e.nickname);
    ExtractJsonInt(obj_str, "high_score", e.high_score);
    ExtractJsonInt(obj_str, "play_count", e.play_count);
    ExtractJsonInt(obj_str, "total_coins", e.total_coins);
    int clr_i = 0;
    bool clr_b = false;
    if (ExtractJsonInt(obj_str, "best_cleared", clr_i)) e.best_cleared = (clr_i != 0);
    else if (ExtractJsonBool(obj_str, "best_cleared", clr_b)) e.best_cleared = clr_b;
    ExtractJsonString(obj_str, "updated_at", e.updated_at);
    if (e.nickname.empty()) e.nickname = "RetroGeek";
    if (e.rank <= 0) e.rank = fallback_rank;
    return e;
}

bool ParseLegacyLeaderboardEntries(const std::string& json, std::vector<CloudRankEntry>& entries) {
    entries.clear();
    std::vector<std::string> objs;
    if (!ExtractJsonArrayObjects(json, "entries", objs)) return false;

    for (size_t i = 0; i < objs.size(); ++i) {
        CloudRankEntry entry;
        ExtractJsonInt(objs[i], "rank", entry.rank);
        ExtractJsonString(objs[i], "device_id", entry.device_id);
        ExtractJsonString(objs[i], "public_id", entry.public_id);
        ExtractJsonString(objs[i], "nickname", entry.nickname);
        ExtractJsonInt(objs[i], "high_score", entry.high_score);
        ExtractJsonInt(objs[i], "play_count", entry.play_count);
        ExtractJsonInt(objs[i], "total_coins", entry.total_coins);
        ExtractJsonString(objs[i], "updated_at", entry.updated_at);
        if (entry.nickname.empty()) entry.nickname = "RetroGeek";
        if (entry.rank <= 0) entry.rank = static_cast<int>(i) + 1;
        entries.push_back(std::move(entry));
    }
    return true;
}

bool ParseCloudArchiveResponse(const std::string& json, CloudArchivePayload& out) {
    out = CloudArchivePayload{};
    bool ok = false;
    if (!ExtractJsonBool(json, "ok", ok) || !ok) return false;

    ExtractJsonString(json, "week_id", out.week_id);
    ExtractJsonInt64(json, "seconds_until_reset", out.seconds_until_reset);

    std::string acc_obj;
    if (!ExtractJsonObject(json, "account", acc_obj)) return false;
    ExtractJsonString(acc_obj, "account_id", out.account_id);
    ExtractJsonString(acc_obj, "public_id", out.public_id);
    ExtractJsonString(acc_obj, "nickname", out.nickname);
    ExtractJsonString(acc_obj, "profile_json", out.profile_json);
    ExtractJsonInt64(acc_obj, "profile_updated_at", out.profile_updated_at);
    if (out.profile_json.empty()) out.profile_json = "{}";

    std::vector<std::string> personal_objs;
    if (ExtractJsonArrayObjects(json, "personal_records", personal_objs)) {
        for (const auto& s : personal_objs) {
            ParamRecord rec = ParseParamRecordJson(s);
            if (!rec.game_id.empty()) out.personal_records.push_back(std::move(rec));
        }
    }

    std::vector<std::string> weekly_objs;
    if (ExtractJsonArrayObjects(json, "weekly_records", weekly_objs)) {
        for (const auto& s : weekly_objs) {
            ParamRecord rec = ParseParamRecordJson(s);
            if (rec.week_id.empty()) rec.week_id = out.week_id;
            if (!rec.game_id.empty()) out.weekly_records.push_back(std::move(rec));
        }
    }

    return true;
}

} // namespace

CloudSyncWorker& CloudSyncWorker::Instance() {
    static CloudSyncWorker instance;
    return instance;
}

CloudSyncWorker::CloudSyncWorker() {
#if defined(_WIN32) || defined(_WIN64)
    stop_event_ = static_cast<void*>(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
#endif
}

CloudSyncWorker::~CloudSyncWorker() {
    Stop();
#if defined(_WIN32) || defined(_WIN64)
    if (stop_event_) {
        ::CloseHandle(static_cast<HANDLE>(stop_event_));
        stop_event_ = nullptr;
    }
#endif
}

std::string CloudSyncWorker::NormalizeEndpoint(std::string url) {
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.front()))) url.erase(url.begin());
    while (!url.empty() && std::isspace(static_cast<unsigned char>(url.back()))) url.pop_back();
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url;
}

std::string CloudSyncWorker::EscapeJson(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string CloudSyncWorker::MakeOverallCacheKey(LeaderboardScope scope) {
    return std::string("overall|") + (scope == LeaderboardScope::AllTime ? "alltime" : "weekly");
}

std::string CloudSyncWorker::MakeGameCacheKey(const std::string& game_id,
                                              LeaderboardScope scope,
                                              const RunParamKey& params) {
    RunParamKey norm = NormalizeParamKey(game_id, params);
    return "game|" + ToLowerAsciiTrimmed(game_id) + "|" +
           (scope == LeaderboardScope::AllTime ? "alltime" : "weekly") + "|" +
           norm.ToCanonicalKey();
}

std::string CloudSyncWorker::GetEndpoint() const {
    if (!ignore_env_for_tests_.load()) {
        const char* env_url = std::getenv("RETRO_CLOUD_URL");
        if (env_url && env_url[0] != '\0') {
            std::string norm = NormalizeEndpoint(env_url);
            if (ToLowerAsciiTrimmed(norm) == "offline") return "";
            return norm;
        }
    }
    if (LocalDatabase::Instance().IsOpen()) {
        std::string cfg = LocalDatabase::Instance().GetConfig("cloud_endpoint", "");
        if (!cfg.empty()) {
            std::string lower = ToLowerAsciiTrimmed(cfg);
            if (lower == "offline" || lower == "none" || lower == "off") return "";
            return NormalizeEndpoint(cfg);
        }
    }
    if (kDefaultCloudEndpoint && kDefaultCloudEndpoint[0] != '\0') {
        return NormalizeEndpoint(kDefaultCloudEndpoint);
    }
    return "";
}

bool CloudSyncWorker::IsUsingDefaultEndpoint() const {
    if (!ignore_env_for_tests_.load()) {
        const char* env_url = std::getenv("RETRO_CLOUD_URL");
        if (env_url && env_url[0] != '\0') return false;
    }
    if (LocalDatabase::Instance().IsOpen()) {
        std::string cfg = LocalDatabase::Instance().GetConfig("cloud_endpoint", "");
        if (!cfg.empty()) return false;
    }
    return kDefaultCloudEndpoint && kDefaultCloudEndpoint[0] != '\0';
}

bool CloudSyncWorker::IsForcedOffline() const {
    if (!ignore_env_for_tests_.load()) {
        const char* env_url = std::getenv("RETRO_CLOUD_URL");
        if (env_url && env_url[0] != '\0') {
            return ToLowerAsciiTrimmed(NormalizeEndpoint(env_url)) == "offline";
        }
    }
    if (LocalDatabase::Instance().IsOpen()) {
        std::string lower = ToLowerAsciiTrimmed(LocalDatabase::Instance().GetConfig("cloud_endpoint", ""));
        if (lower == "offline" || lower == "none" || lower == "off") return true;
    }
    return false;
}

bool CloudSyncWorker::SetEndpoint(const std::string& url) {
    std::string clean = NormalizeEndpoint(url);
    std::string lower = ToLowerAsciiTrimmed(clean);
    if (lower == "offline" || lower == "none" || lower == "off") {
        clean = "offline";
    }
    if (!LocalDatabase::Instance().IsOpen()) return false;
    bool ok = LocalDatabase::Instance().SetConfig("cloud_endpoint", clean);
    if (ok) {
        InvalidateLeaderboardCache();
        state_.store(IsConfigured() ? CloudState::Idle : CloudState::Unconfigured);
    }
    return ok;
}

std::string CloudSyncWorker::GetApiKey() const {
    const char* env_key = std::getenv("RETRO_CLOUD_API_KEY");
    if (env_key && env_key[0] != '\0') {
        return std::string(env_key);
    }
    if (LocalDatabase::Instance().IsOpen()) {
        return LocalDatabase::Instance().GetConfig("cloud_api_key", "");
    }
    return "";
}

bool CloudSyncWorker::SetApiKey(const std::string& api_key) {
    if (!LocalDatabase::Instance().IsOpen()) return false;
    return LocalDatabase::Instance().SetConfig("cloud_api_key", SanitizeHeaderValue(api_key));
}

bool CloudSyncWorker::IsConfigured() const {
    std::string ep = GetEndpoint();
    return ep.rfind("http://", 0) == 0 || ep.rfind("https://", 0) == 0;
}

void CloudSyncWorker::SetTimeoutMs(int timeout_ms) {
    if (timeout_ms < 200) timeout_ms = 200;
    if (timeout_ms > 15000) timeout_ms = 15000;
    timeout_ms_.store(timeout_ms);
}

std::string CloudSyncWorker::GetStateLabel() const {
    switch (state_.load()) {
        case CloudState::Unconfigured: return "LOCAL-ONLY";
        case CloudState::Idle: return "READY";
        case CloudState::Syncing: return "SYNCING";
        case CloudState::Online: return "ONLINE";
        case CloudState::Offline: return "OFFLINE";
    }
    return "UNKNOWN";
}

std::string CloudSyncWorker::GetLastError() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return last_error_;
}

void CloudSyncWorker::Start(bool auto_pull) {
    if (running_.exchange(true)) {
        return;
    }

#if defined(_WIN32) || defined(_WIN64)
    if (stop_event_) {
        ::ResetEvent(static_cast<HANDLE>(stop_event_));
    }
#endif

    bool configured = IsConfigured();
    state_.store(configured ? CloudState::Idle : CloudState::Unconfigured);

    LocalDatabase::Instance().SetScoreSavedCallback([this](const std::string& /*game_id*/) {
        if (LocalDatabase::Instance().IsProfileDirty()) {
            this->NotifyProfileUpdated();
        }
        this->NotifyPendingSync();
    });
    LocalDatabase::Instance().SetProfilePushCallback([this]() {
        this->NotifyProfileUpdated();
    });

    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        LocalDatabase& db = LocalDatabase::Instance();
        has_pending_work_ = db.IsOpen() && (db.GetPendingParamSyncCount() > 0 || db.GetPendingSyncCount() > 0);
        pending_profile_push_ = db.IsOpen() && db.IsProfileDirty();
        pending_pull_ = auto_pull && configured && db.IsOpen();
    }

    worker_thread_ = std::thread(&CloudSyncWorker::WorkerLoop, this);
}

void CloudSyncWorker::Stop() {
    LocalDatabase::Instance().SetScoreSavedCallback(nullptr);
    LocalDatabase::Instance().SetProfilePushCallback(nullptr);

    if (!running_.exchange(false)) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        has_pending_work_ = false;
        pending_pull_ = false;
        pending_profile_push_ = false;
        has_pending_link_ = false;
        pending_board_jobs_.clear();
    }
    cv_.notify_all();

#if defined(_WIN32) || defined(_WIN64)
    // Signal manual-reset stop event so any in-flight WINHTTP_FLAG_ASYNC wait aborts immediately
    if (stop_event_) {
        ::SetEvent(static_cast<HANDLE>(stop_event_));
    }
#endif

    if (worker_thread_.joinable()) {
        worker_thread_.join();
    }

    // Ensure no stale in-flight flags remain if the worker is stopped and restarted
    link_in_progress_.store(false);
    {
        std::lock_guard<std::mutex> lk(cache_mutex_);
        for (auto& kv : overall_cache_) {
            kv.second.is_loading = false;
            kv.second.snapshot.is_loading = false;
        }
        for (auto& kv : game_cache_) {
            kv.second.is_loading = false;
            kv.second.snapshot.is_loading = false;
        }
    }
}

void CloudSyncWorker::NotifyPendingSync() {
    if (!running_.load()) return;
    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        has_pending_work_ = true;
    }
    cv_.notify_one();
}

void CloudSyncWorker::NotifyProfileUpdated() {
    if (!running_.load()) return;
    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        pending_profile_push_ = true;
    }
    cv_.notify_one();
}

void CloudSyncWorker::RequestPullArchive() {
    if (!running_.load()) return;
    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        pending_pull_ = true;
    }
    cv_.notify_one();
}

bool CloudSyncWorker::ConsumeArchiveMergedFlag() {
    return archive_merged_flag_.exchange(false);
}

void CloudSyncWorker::RequestAccountLink(const std::string& raw_sync_code) {
    if (!running_.load()) {
        LinkAccountResult res;
        LinkAccountBlocking(raw_sync_code, res);
        std::lock_guard<std::mutex> lk(link_result_mutex_);
        last_link_result_ = std::move(res);
        has_link_result_ = true;
        return;
    }
    link_in_progress_.store(true);
    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        pending_link_code_ = raw_sync_code;
        has_pending_link_ = true;
    }
    cv_.notify_one();
}

bool CloudSyncWorker::ConsumeAccountLinkResult(LinkAccountResult& out_result) {
    std::lock_guard<std::mutex> lk(link_result_mutex_);
    if (!has_link_result_) return false;
    out_result = std::move(last_link_result_);
    has_link_result_ = false;
    return true;
}

bool CloudSyncWorker::WaitForIdle(int max_wait_ms) {
    std::unique_lock<std::mutex> lock(cv_mutex_);
    return idle_cv_.wait_for(lock, std::chrono::milliseconds(max_wait_ms), [this]() {
        return (!has_pending_work_ && !pending_pull_ && !pending_profile_push_ &&
                !has_pending_link_ && pending_board_jobs_.empty() &&
                !syncing_now_.load()) || !running_.load();
    });
}

void CloudSyncWorker::WorkerLoop() {
    g_active_cloud_worker = this;
    struct WorkerTlsGuard {
        ~WorkerTlsGuard() { g_active_cloud_worker = nullptr; }
    } tls_guard;

    while (running_.load()) {
        bool do_pull = false;
        bool do_profile = false;
        bool do_scores = false;
        bool do_link = false;
        std::string link_code;
        std::deque<BoardFetchJob> board_jobs;

        {
            std::unique_lock<std::mutex> lock(cv_mutex_);
            cv_.wait(lock, [this]() {
                return has_pending_work_ || pending_pull_ || pending_profile_push_ ||
                       has_pending_link_ || !pending_board_jobs_.empty() || !running_.load();
            });
            if (!running_.load()) break;

            do_link = has_pending_link_;
            if (do_link) {
                link_code = std::move(pending_link_code_);
                pending_link_code_.clear();
                has_pending_link_ = false;
            }
            do_pull = pending_pull_;
            pending_pull_ = false;
            do_profile = pending_profile_push_;
            pending_profile_push_ = false;
            do_scores = has_pending_work_;
            has_pending_work_ = false;
            board_jobs.swap(pending_board_jobs_);
            syncing_now_.store(true);
        }

        // 1. Cross-device account link request (highest priority)
        if (do_link && running_.load()) {
            LinkAccountResult res;
            LinkAccountBlocking(link_code, res);
            {
                std::lock_guard<std::mutex> lk(link_result_mutex_);
                last_link_result_ = std::move(res);
                has_link_result_ = true;
            }
            link_in_progress_.store(false);
        }

        // 2. Startup / manual silent pull + merge
        if (do_pull && running_.load() && IsConfigured()) {
            LinkAccountResult pull_res;
            if (PullAndMergeArchiveBlocking(pull_res)) {
                if (pull_res.merge.local_ahead_queued > 0) do_scores = true;
                if (pull_res.merge.profile_local_ahead) do_profile = true;
            }
        }

        // 3. Batched profile push (on settings close or local-ahead after merge)
        if (do_profile && running_.load() && IsConfigured()) {
            std::string err;
            PushProfileBlocking(err);
        }

        // 4. Parameter-aware pending run scores push
        if (do_scores && running_.load()) {
            ProcessPendingBatch(true);
        }

        // 5. Async leaderboard cache refresh jobs
        while (!board_jobs.empty() && running_.load()) {
            BoardFetchJob job = std::move(board_jobs.front());
            board_jobs.pop_front();
            if (!IsConfigured()) continue;

            // Snapshot cache epoch right before sending HTTP GET so post-sync refreshes
            // (after step 4 Invalidates cache) keep their fresh data while responses
            // already in-flight across a concurrent SetEndpoint/LinkAccount are discarded.
            uint64_t fetch_epoch = 0;
            {
                std::lock_guard<std::mutex> lk(cache_mutex_);
                fetch_epoch = cache_epoch_;
            }

            if (job.is_overall) {
                OverallBoardSnapshot snap;
                bool ok = FetchOverallLeaderboardBlocking(job.scope, 15, snap);
                auto now_steady = std::chrono::steady_clock::now();
                std::lock_guard<std::mutex> lk(cache_mutex_);
                if (cache_epoch_ != fetch_epoch) continue;
                auto& slot = overall_cache_[job.cache_key];
                slot.is_loading = false;
                slot.last_attempt_tp = now_steady;
                if (ok) {
                    snap.is_loading = false;
                    snap.from_cache = false;
                    slot.snapshot = std::move(snap);
                    slot.has_data = true;
                    slot.fetched_tp = now_steady;
                } else if (snap.error == "request_cancelled") {
                    slot.snapshot.is_loading = false;
                } else {
                    slot.snapshot.is_loading = false;
                    slot.snapshot.error = snap.error;
                    if (!slot.has_data) {
                        slot.snapshot.ok = false;
                        slot.snapshot.scope = job.scope;
                    }
                }
            } else {
                GameBoardSnapshot snap;
                bool ok = FetchGameLeaderboardBlocking(job.game_id, job.scope, job.params, 15, snap);
                auto now_steady = std::chrono::steady_clock::now();
                std::lock_guard<std::mutex> lk(cache_mutex_);
                if (cache_epoch_ != fetch_epoch) continue;
                auto& slot = game_cache_[job.cache_key];
                slot.is_loading = false;
                slot.last_attempt_tp = now_steady;
                if (ok) {
                    snap.is_loading = false;
                    snap.from_cache = false;
                    slot.snapshot = std::move(snap);
                    slot.has_data = true;
                    slot.fetched_tp = now_steady;
                } else if (snap.error == "request_cancelled") {
                    slot.snapshot.is_loading = false;
                } else {
                    slot.snapshot.is_loading = false;
                    slot.snapshot.error = snap.error;
                    if (!slot.has_data) {
                        slot.snapshot.ok = false;
                        slot.snapshot.game_id = job.game_id;
                        slot.snapshot.scope = job.scope;
                        slot.snapshot.params = job.params;
                        slot.snapshot.is_standard = IsStandardRankedConfig(job.game_id, job.params);
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(cv_mutex_);
            syncing_now_.store(false);
        }
        idle_cv_.notify_all();
    }
}

bool CloudSyncWorker::PerformAccountLinkInternal(const std::string& sync_code,
                                                 const std::string& mode,
                                                 LinkAccountResult& out_result) {
    out_result = LinkAccountResult{};
    std::string norm_code = NormalizeSyncCode(sync_code);
    if (!IsValidSyncCode(norm_code)) {
        out_result.error = "invalid_sync_code";
        return false;
    }
    if (!LocalDatabase::Instance().IsOpen()) {
        out_result.error = "database_closed";
        return false;
    }
    if (!IsConfigured()) {
        state_.store(CloudState::Unconfigured);
        out_result.error = "cloud_endpoint_not_configured";
        return false;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    ProfileSnapshot snap = db.ExportProfileSnapshot();

    std::ostringstream payload;
    payload << "{"
            << "\"sync_code\":\"" << EscapeJson(norm_code) << "\","
            << "\"mode\":\"" << EscapeJson(mode) << "\","
            << "\"device_id\":\"" << EscapeJson(db.GetDeviceId()) << "\","
            << "\"nickname\":\"" << EscapeJson(snap.nickname) << "\","
            << "\"profile_json\":\"" << EscapeJson(snap.profile_json) << "\","
            << "\"profile_updated_at\":" << snap.profile_updated_at
            << "}";

    std::string url = GetEndpoint() + "/api/account/link";
    HttpResult res = PerformHttpRequest("POST", url, payload.str(), GetApiKey(), timeout_ms_.load(), norm_code);
    out_result.http_status = res.status_code;

    if (!res.transport_ok) {
        out_result.error = res.error.empty() ? "network_unreachable" : res.error;
        if (out_result.error != "request_cancelled") {
            state_.store(CloudState::Offline);
            std::lock_guard<std::mutex> lk(state_mutex_);
            last_error_ = out_result.error;
        }
        return false;
    }

    if (res.status_code < 200 || res.status_code >= 300) {
        std::string api_err;
        if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
            out_result.error = api_err;
        } else {
            out_result.error = "http_" + std::to_string(res.status_code);
        }
        std::lock_guard<std::mutex> lk(state_mutex_);
        last_error_ = out_result.error;
        return false;
    }

    CloudArchivePayload archive;
    if (!ParseCloudArchiveResponse(res.body, archive)) {
        out_result.error = "invalid_account_payload";
        return false;
    }

    // ONLY commit new sync_code after server confirms 200 OK
    if (mode == "link") {
        db.SetSyncCode(norm_code);
    }

    MergeResult merge = db.MergeCloudArchive(archive);
    db.SetLastSyncAt(static_cast<int64_t>(std::time(nullptr)));

    out_result.ok = true;
    out_result.sync_code = norm_code;
    out_result.public_id = db.GetPublicId();
    out_result.nickname = db.GetNickname();
    out_result.merge = merge;

    if (mode == "link" || merge.preferences_updated || merge.nickname_updated ||
        merge.personal_merged_count > 0 || merge.weekly_merged_count > 0) {
        archive_merged_flag_.store(true);
    }

    if (mode == "link") {
        InvalidateLeaderboardCache();
    }

    state_.store(CloudState::Online);
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        last_error_.clear();
    }
    return true;
}

bool CloudSyncWorker::PullAndMergeArchiveBlocking(LinkAccountResult& out_result) {
    if (!LocalDatabase::Instance().IsOpen()) {
        out_result = LinkAccountResult{};
        out_result.error = "database_closed";
        return false;
    }
    return PerformAccountLinkInternal(LocalDatabase::Instance().GetSyncCode(), "ensure", out_result);
}

bool CloudSyncWorker::LinkAccountBlocking(const std::string& raw_sync_code, LinkAccountResult& out_result) {
    const bool is_worker = (g_active_cloud_worker == this);
    if (is_worker && !running_.load()) {
        out_result = LinkAccountResult{};
        out_result.error = "request_cancelled";
        return false;
    }
    if (!PerformAccountLinkInternal(raw_sync_code, "link", out_result)) {
        return false;
    }
    // Push back any strictly superior local records or newer local profile immediately
    if (out_result.merge.local_ahead_queued > 0 && (!is_worker || running_.load())) {
        ProcessPendingBatch(is_worker);
    }
    if (out_result.merge.profile_local_ahead && (!is_worker || running_.load())) {
        std::string perr;
        PushProfileBlocking(perr);
    }
    return true;
}

bool CloudSyncWorker::PushProfileBlocking(std::string& out_error) {
    out_error.clear();
    if (!LocalDatabase::Instance().IsOpen()) {
        out_error = "database_closed";
        return false;
    }
    if (!IsConfigured()) {
        state_.store(CloudState::Unconfigured);
        out_error = "cloud_endpoint_not_configured";
        return false;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    std::string sync_code = db.GetSyncCode();
    ProfileSnapshot snap = db.ExportProfileSnapshot();
    if (snap.profile_updated_at <= 0) {
        snap.profile_updated_at = static_cast<int64_t>(std::time(nullptr));
        db.SetProfileUpdatedAt(snap.profile_updated_at);
    }

    std::ostringstream payload;
    payload << "{"
            << "\"sync_code\":\"" << EscapeJson(sync_code) << "\","
            << "\"device_id\":\"" << EscapeJson(db.GetDeviceId()) << "\","
            << "\"nickname\":\"" << EscapeJson(snap.nickname) << "\","
            << "\"profile_json\":\"" << EscapeJson(snap.profile_json) << "\","
            << "\"profile_updated_at\":" << snap.profile_updated_at
            << "}";

    std::string url = GetEndpoint() + "/api/profile";
    HttpResult res = PerformHttpRequest("POST", url, payload.str(), GetApiKey(), timeout_ms_.load(), sync_code);
    if (!res.transport_ok) {
        out_error = res.error.empty() ? "network_unreachable" : res.error;
        if (out_error != "request_cancelled") {
            state_.store(CloudState::Offline);
            std::lock_guard<std::mutex> lk(state_mutex_);
            last_error_ = out_error;
        }
        return false;
    }

    if (res.status_code < 200 || res.status_code >= 300) {
        std::string api_err;
        if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
            out_error = api_err;
        } else {
            out_error = "http_" + std::to_string(res.status_code);
        }
        return false;
    }

    bool api_ok = false;
    ExtractJsonBool(res.body, "ok", api_ok);
    if (!api_ok) {
        out_error = "profile_push_rejected";
        return false;
    }

    std::string acc_obj;
    if (ExtractJsonObject(res.body, "account", acc_obj)) {
        std::string pid;
        if (ExtractJsonString(acc_obj, "public_id", pid) && !pid.empty()) {
            db.SetPublicId(pid);
        }
        int64_t server_ts = 0;
        if (ExtractJsonInt64(acc_obj, "profile_updated_at", server_ts) && server_ts > snap.profile_updated_at) {
            // Server holds a newer profile -> merge it back cleanly
            CloudArchivePayload newer;
            newer.public_id = pid;
            ExtractJsonString(acc_obj, "nickname", newer.nickname);
            ExtractJsonString(acc_obj, "profile_json", newer.profile_json);
            newer.profile_updated_at = server_ts;
            db.MergeCloudArchive(newer);
            archive_merged_flag_.store(true);
        }
    }

    db.ClearProfileDirty(snap.profile_updated_at);
    db.SetLastSyncAt(static_cast<int64_t>(std::time(nullptr)));
    state_.store(CloudState::Online);
    {
        std::lock_guard<std::mutex> lk(state_mutex_);
        last_error_.clear();
    }
    return true;
}

SyncSummary CloudSyncWorker::ProcessPendingBatch(bool abort_on_stop) {
    auto t0 = std::chrono::steady_clock::now();
    SyncSummary summary;
    summary.endpoint = GetEndpoint();
    summary.configured = IsConfigured();

    if (!LocalDatabase::Instance().IsOpen()) {
        return summary;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    auto pending = db.GetPendingParamSyncRecords();
    if (pending.empty()) {
        if (!summary.configured) {
            state_.store(CloudState::Unconfigured);
        } else if (state_.load() == CloudState::Syncing) {
            state_.store(CloudState::Online);
        }
        auto t1 = std::chrono::steady_clock::now();
        summary.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
        return summary;
    }

    if (!summary.configured) {
        state_.store(CloudState::Unconfigured);
        for (const auto& rec : pending) {
            SyncItemResult item;
            item.game_id = rec.game_id;
            item.params = rec.params;
            item.high_score = rec.high_score;
            item.play_count = rec.play_count;
            item.total_coins = rec.total_coins;
            item.success = false;
            item.error_message = "cloud_endpoint_not_configured";
            summary.items.push_back(std::move(item));
            summary.attempted++;
            summary.failed++;
        }
        auto t1 = std::chrono::steady_clock::now();
        summary.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
        return summary;
    }

    state_.store(CloudState::Syncing);
    std::string api_key = GetApiKey();
    std::string post_url = summary.endpoint + "/api/score";
    int timeout = timeout_ms_.load();
    bool circuit_broken = false;
    bool aborted = false;
    std::string circuit_error;

    for (const auto& rec : pending) {
        if (abort_on_stop && !running_.load()) {
            aborted = true;
            break;
        }
        SyncItemResult item;
        item.game_id = rec.game_id;
        item.params = rec.params;
        item.high_score = rec.high_score;
        item.play_count = rec.play_count;
        item.total_coins = rec.total_coins;

        if (circuit_broken) {
            summary.attempted++;
            item.success = false;
            item.error_message = circuit_error;
            db.RecordParamSyncFailure(rec.game_id, rec.params, circuit_error);
            summary.failed++;
            summary.items.push_back(std::move(item));
            continue;
        }

        std::ostringstream payload;
        payload << "{"
                << "\"sync_code\":\"" << EscapeJson(rec.sync_code) << "\","
                << "\"device_id\":\"" << EscapeJson(rec.device_id) << "\","
                << "\"nickname\":\"" << EscapeJson(rec.nickname) << "\","
                << "\"game_id\":\"" << EscapeJson(rec.game_id) << "\","
                << "\"map_size\":\"" << EscapeJson(rec.params.map_size) << "\","
                << "\"speed_tier\":\"" << EscapeJson(rec.params.speed_tier) << "\","
                << "\"accel_bps\":" << rec.params.accel_bps << ","
                << "\"high_score\":" << rec.high_score << ","
                << "\"play_count\":" << rec.play_count << ","
                << "\"total_coins\":" << rec.total_coins << ","
                << "\"best_cleared\":" << (rec.best_cleared ? 1 : 0) << ","
                << "\"week_id\":\"" << EscapeJson(rec.week_id) << "\","
                << "\"weekly_high_score\":" << rec.weekly_high_score << ","
                << "\"weekly_play_count\":" << rec.weekly_play_count << ","
                << "\"weekly_coins\":" << rec.weekly_coins << ","
                << "\"weekly_cleared\":" << (rec.weekly_cleared ? 1 : 0)
                << "}";

        HttpResult res = PerformHttpRequest("POST", post_url, payload.str(), api_key, timeout, rec.sync_code);
        if (abort_on_stop && !res.transport_ok && res.error == "request_cancelled") {
            aborted = true;
            break;
        }
        summary.attempted++;
        item.http_status = res.status_code;

        bool api_ok = false;
        if (res.transport_ok && res.status_code >= 200 && res.status_code < 300) {
            ExtractJsonBool(res.body, "ok", api_ok);
            if (!api_ok && res.body.find("\"ok\"") == std::string::npos) {
                api_ok = true;
            }
        }

        if (api_ok) {
            ExtractJsonInt(res.body, "rank", item.cloud_rank);
            std::string pid;
            if (ExtractJsonString(res.body, "public_id", pid) && !pid.empty()) {
                db.SetPublicId(pid);
            }
            item.success = true;
            db.MarkParamSynced(rec.game_id, rec.params, rec.week_id, rec.high_score, rec.play_count);
            summary.succeeded++;
        } else {
            std::string err = !res.error.empty() ? res.error : ("http_" + std::to_string(res.status_code));
            std::string api_err;
            if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
                err = api_err;
            }
            item.success = false;
            item.error_message = err;
            db.RecordParamSyncFailure(rec.game_id, rec.params, err);
            summary.failed++;

            if (!res.transport_ok) {
                circuit_broken = true;
                circuit_error = err;
            }

            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                last_error_ = err;
            }
        }

        summary.items.push_back(std::move(item));
    }

    if (summary.succeeded > 0) {
        db.SetLastSyncAt(static_cast<int64_t>(std::time(nullptr)));
        InvalidateLeaderboardCache();
    }

    if (aborted && summary.succeeded == 0 && summary.failed == 0) {
        CloudState expected = CloudState::Syncing;
        state_.compare_exchange_strong(expected, CloudState::Idle);
    } else if (summary.failed == 0 && summary.succeeded > 0) {
        state_.store(CloudState::Online);
        std::lock_guard<std::mutex> lock(state_mutex_);
        last_error_.clear();
    } else if (summary.succeeded > 0) {
        state_.store(CloudState::Online);
    } else if (summary.failed > 0) {
        state_.store(CloudState::Offline);
    } else {
        CloudState expected = CloudState::Syncing;
        state_.compare_exchange_strong(expected, CloudState::Idle);
    }

    auto t1 = std::chrono::steady_clock::now();
    summary.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    return summary;
}

SyncSummary CloudSyncWorker::SyncAllBlocking(bool force_queue_all) {
    bool pulled = false;
    bool pref_updated = false;
    bool profile_pushed = false;
    int p_merged = 0;
    int w_merged = 0;
    bool transport_offline = false;
    std::string offline_err;

    if (force_queue_all && LocalDatabase::Instance().IsOpen()) {
        if (IsConfigured()) {
            LinkAccountResult pull_res;
            if (PullAndMergeArchiveBlocking(pull_res)) {
                pulled = true;
                pref_updated = pull_res.merge.preferences_updated;
                p_merged = pull_res.merge.personal_merged_count;
                w_merged = pull_res.merge.weekly_merged_count;
            } else if (state_.load() == CloudState::Offline) {
                transport_offline = true;
                offline_err = pull_res.error;
            }
            if (!transport_offline) {
                std::string perr;
                if (PushProfileBlocking(perr)) {
                    profile_pushed = true;
                } else if (state_.load() == CloudState::Offline) {
                    transport_offline = true;
                    offline_err = perr;
                }
            }
        }
        LocalDatabase::Instance().QueueAllParamRecordsForSync();
    }

    if (transport_offline && LocalDatabase::Instance().IsOpen()) {
        // Short-circuit batch when initial pull/profile already hit transport offline (no 6s stall)
        SyncSummary summary;
        summary.configured = true;
        summary.endpoint = GetEndpoint();
        auto pending = LocalDatabase::Instance().GetPendingParamSyncRecords();
        std::string err = offline_err.empty() ? "network_unreachable" : offline_err;
        for (const auto& rec : pending) {
            SyncItemResult item;
            item.game_id = rec.game_id;
            item.params = rec.params;
            item.high_score = rec.high_score;
            item.play_count = rec.play_count;
            item.total_coins = rec.total_coins;
            item.success = false;
            item.error_message = err;
            LocalDatabase::Instance().RecordParamSyncFailure(rec.game_id, rec.params, err);
            summary.attempted++;
            summary.failed++;
            summary.items.push_back(std::move(item));
        }
        return summary;
    }

    SyncSummary summary = ProcessPendingBatch(false);
    summary.pulled_archive = pulled;
    summary.profile_synced = profile_pushed;
    summary.preferences_updated = pref_updated;
    summary.personal_merged = p_merged;
    summary.weekly_merged = w_merged;
    return summary;
}

// ---------- 30s TTL Leaderboard Cache & 3s Manual Cooldown ----------

void CloudSyncWorker::InvalidateLeaderboardCache() {
    std::lock_guard<std::mutex> lk(cache_mutex_);
    cache_epoch_++;
    overall_cache_.clear();
    game_cache_.clear();
}

bool CloudSyncWorker::GetOverallLeaderboardCached(LeaderboardScope scope, OverallBoardSnapshot& out_snap) const {
    std::lock_guard<std::mutex> lk(cache_mutex_);
    auto it = overall_cache_.find(MakeOverallCacheKey(scope));
    if (it == overall_cache_.end()) return false;
    out_snap = it->second.snapshot;
    out_snap.is_loading = it->second.is_loading;
    out_snap.from_cache = it->second.has_data;
    return it->second.has_data || it->second.is_loading || !it->second.snapshot.error.empty();
}

bool CloudSyncWorker::GetGameLeaderboardCached(const std::string& game_id,
                                               LeaderboardScope scope,
                                               const RunParamKey& params,
                                               GameBoardSnapshot& out_snap) const {
    std::lock_guard<std::mutex> lk(cache_mutex_);
    auto it = game_cache_.find(MakeGameCacheKey(game_id, scope, params));
    if (it == game_cache_.end()) return false;
    out_snap = it->second.snapshot;
    out_snap.is_loading = it->second.is_loading;
    out_snap.from_cache = it->second.has_data;
    return it->second.has_data || it->second.is_loading || !it->second.snapshot.error.empty();
}

int CloudSyncWorker::GetOverallCacheAgeSec(LeaderboardScope scope) const {
    std::lock_guard<std::mutex> lk(cache_mutex_);
    auto it = overall_cache_.find(MakeOverallCacheKey(scope));
    if (it == overall_cache_.end() || !it->second.has_data) return -1;
    auto diff = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - it->second.fetched_tp).count();
    return static_cast<int>(std::max<long long>(0, diff));
}

int CloudSyncWorker::GetGameCacheAgeSec(const std::string& game_id,
                                        LeaderboardScope scope,
                                        const RunParamKey& params) const {
    std::lock_guard<std::mutex> lk(cache_mutex_);
    auto it = game_cache_.find(MakeGameCacheKey(game_id, scope, params));
    if (it == game_cache_.end() || !it->second.has_data) return -1;
    auto diff = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - it->second.fetched_tp).count();
    return static_cast<int>(std::max<long long>(0, diff));
}

bool CloudSyncWorker::RequestOverallLeaderboardRefresh(LeaderboardScope scope,
                                                       bool force,
                                                       bool* out_cooldown_blocked) {
    if (out_cooldown_blocked) *out_cooldown_blocked = false;
    if (!IsConfigured()) return false;

    std::string key = MakeOverallCacheKey(scope);
    auto now = std::chrono::steady_clock::now();
    uint64_t req_epoch = 0;

    {
        std::lock_guard<std::mutex> lk(cache_mutex_);
        auto& slot = overall_cache_[key];
        if (slot.is_loading) return false;

        if (!force && slot.has_data) {
            auto age = std::chrono::duration_cast<std::chrono::seconds>(now - slot.fetched_tp).count();
            if (age < kLeaderboardCacheTtlSec) {
                return false; // 30s TTL cache hit -> zero HTTP traffic
            }
        }
        if (force && slot.last_attempt_tp.time_since_epoch().count() > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - slot.last_attempt_tp).count();
            if (elapsed < kManualRefreshCooldownSec) {
                if (out_cooldown_blocked) *out_cooldown_blocked = true;
                return false; // 3s anti-spam cooldown
            }
        }
        slot.is_loading = true;
        slot.snapshot.is_loading = true;
        slot.snapshot.scope = scope;
        req_epoch = cache_epoch_;
    }

    if (!running_.load()) {
        // Fallback for synchronous headless tests when worker thread is not running
        OverallBoardSnapshot snap;
        bool ok = FetchOverallLeaderboardBlocking(scope, 15, snap);
        auto done_tp = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(cache_mutex_);
        if (cache_epoch_ != req_epoch) return true;
        auto& slot = overall_cache_[key];
        slot.is_loading = false;
        slot.last_attempt_tp = done_tp;
        if (ok) {
            slot.snapshot = std::move(snap);
            slot.has_data = true;
            slot.fetched_tp = done_tp;
        } else {
            slot.snapshot.is_loading = false;
            slot.snapshot.error = snap.error;
        }
        return true;
    }

    {
        std::lock_guard<std::mutex> lk(cv_mutex_);
        pending_board_jobs_.push_back(BoardFetchJob{true, "", scope, RunParamKey{}, key});
    }
    cv_.notify_one();
    return true;
}

bool CloudSyncWorker::RequestGameLeaderboardRefresh(const std::string& game_id,
                                                    LeaderboardScope scope,
                                                    const RunParamKey& params,
                                                    bool force,
                                                    bool* out_cooldown_blocked) {
    if (out_cooldown_blocked) *out_cooldown_blocked = false;
    if (!IsConfigured() || !IsValidGameId(game_id)) return false;

    RunParamKey norm = NormalizeParamKey(game_id, params);
    std::string key = MakeGameCacheKey(game_id, scope, norm);
    auto now = std::chrono::steady_clock::now();
    uint64_t req_epoch = 0;

    {
        std::lock_guard<std::mutex> lk(cache_mutex_);
        auto& slot = game_cache_[key];
        if (slot.is_loading) return false;

        if (!force && slot.has_data) {
            auto age = std::chrono::duration_cast<std::chrono::seconds>(now - slot.fetched_tp).count();
            if (age < kLeaderboardCacheTtlSec) {
                return false;
            }
        }
        if (force && slot.last_attempt_tp.time_since_epoch().count() > 0) {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - slot.last_attempt_tp).count();
            if (elapsed < kManualRefreshCooldownSec) {
                if (out_cooldown_blocked) *out_cooldown_blocked = true;
                return false;
            }
        }
        slot.is_loading = true;
        slot.snapshot.is_loading = true;
        slot.snapshot.game_id = game_id;
        slot.snapshot.scope = scope;
        slot.snapshot.params = norm;
        slot.snapshot.is_standard = IsStandardRankedConfig(game_id, norm);
        req_epoch = cache_epoch_;
    }

    if (!running_.load()) {
        GameBoardSnapshot snap;
        bool ok = FetchGameLeaderboardBlocking(game_id, scope, norm, 15, snap);
        auto done_tp = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(cache_mutex_);
        if (cache_epoch_ != req_epoch) return true;
        auto& slot = game_cache_[key];
        slot.is_loading = false;
        slot.last_attempt_tp = done_tp;
        if (ok) {
            slot.snapshot = std::move(snap);
            slot.has_data = true;
            slot.fetched_tp = done_tp;
        } else {
            slot.snapshot.is_loading = false;
            slot.snapshot.error = snap.error;
        }
        return true;
    }

    {
        std::lock_guard<std::mutex> lk(cv_mutex_);
        pending_board_jobs_.push_back(BoardFetchJob{false, game_id, scope, norm, key});
    }
    cv_.notify_one();
    return true;
}

// ---------- Blocking Leaderboard Queries (v1.3.0 & Legacy v1.0) ----------

bool CloudSyncWorker::FetchOverallLeaderboardBlocking(LeaderboardScope scope,
                                                      int limit,
                                                      OverallBoardSnapshot& out_snap) {
    out_snap = OverallBoardSnapshot{};
    out_snap.scope = scope;
    if (!IsConfigured()) {
        out_snap.error = "cloud_endpoint_not_configured";
        return false;
    }

    std::string scope_str = (scope == LeaderboardScope::AllTime) ? "alltime" : "weekly";
    std::string url = GetEndpoint() + "/api/leaderboard/overall?scope=" + scope_str +
                      "&limit=" + std::to_string(std::clamp(limit, 1, 50));
    if (LocalDatabase::Instance().IsOpen()) {
        std::string pid = LocalDatabase::Instance().GetPublicId();
        if (!pid.empty()) {
            url += "&public_id=" + pid;
        }
    }

    HttpResult res = PerformHttpRequest("GET", url, "", GetApiKey(), timeout_ms_.load());
    if (!res.transport_ok) {
        out_snap.error = res.error.empty() ? "network_unreachable" : res.error;
        if (out_snap.error != "request_cancelled") {
            state_.store(CloudState::Offline);
        }
        return false;
    }
    if (res.status_code < 200 || res.status_code >= 300) {
        std::string api_err;
        if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
            out_snap.error = api_err;
        } else {
            out_snap.error = "http_" + std::to_string(res.status_code);
        }
        return false;
    }

    bool ok = false;
    if (!ExtractJsonBool(res.body, "ok", ok) || !ok) {
        out_snap.error = "invalid_overall_payload";
        return false;
    }

    ExtractJsonString(res.body, "week_id", out_snap.week_id);
    ExtractJsonInt64(res.body, "seconds_until_reset", out_snap.seconds_until_reset);
    ExtractJsonInt(res.body, "total_players", out_snap.total_players);

    std::string top1_obj;
    if (ExtractJsonObject(res.body, "top1_refs", top1_obj)) {
        ExtractJsonInt(top1_obj, "dino", out_snap.top1_dino);
        ExtractJsonInt(top1_obj, "snake", out_snap.top1_snake);
        ExtractJsonInt(top1_obj, "tetris", out_snap.top1_tetris);
        ExtractJsonInt(top1_obj, "mario", out_snap.top1_mario);
    }

    std::vector<std::string> entry_objs;
    if (ExtractJsonArrayObjects(res.body, "entries", entry_objs)) {
        for (size_t i = 0; i < entry_objs.size(); ++i) {
            out_snap.entries.push_back(ParseOverallEntryJson(entry_objs[i], static_cast<int>(i) + 1));
        }
    }

    std::string my_obj;
    if (ExtractJsonObject(res.body, "my_entry", my_obj)) {
        out_snap.has_my_entry = true;
        out_snap.my_entry = ParseOverallEntryJson(my_obj, 0);
    }

    out_snap.ok = true;
    out_snap.fetched_at_sec = static_cast<int64_t>(std::time(nullptr));
    state_.store(CloudState::Online);
    return true;
}

bool CloudSyncWorker::FetchGameLeaderboardBlocking(const std::string& game_id,
                                                   LeaderboardScope scope,
                                                   const RunParamKey& params,
                                                   int limit,
                                                   GameBoardSnapshot& out_snap) {
    std::string gid = ToLowerAsciiTrimmed(game_id);
    RunParamKey norm = NormalizeParamKey(gid, params);
    out_snap = GameBoardSnapshot{};
    out_snap.game_id = gid;
    out_snap.scope = scope;
    out_snap.params = norm;
    out_snap.is_standard = IsStandardRankedConfig(gid, norm);

    if (!IsValidGameId(gid)) {
        out_snap.error = "invalid_game_id";
        return false;
    }
    if (!IsConfigured()) {
        out_snap.error = "cloud_endpoint_not_configured";
        return false;
    }

    std::string scope_str = (scope == LeaderboardScope::AllTime) ? "alltime" : "weekly";
    std::string url = GetEndpoint() + "/api/leaderboard/game?game=" + gid +
                      "&scope=" + scope_str +
                      "&map=" + norm.map_size +
                      "&speed=" + norm.speed_tier +
                      "&accel=" + std::to_string(norm.accel_bps) +
                      "&limit=" + std::to_string(std::clamp(limit, 1, 50));
    if (LocalDatabase::Instance().IsOpen()) {
        std::string pid = LocalDatabase::Instance().GetPublicId();
        if (!pid.empty()) {
            url += "&public_id=" + pid;
        }
    }

    HttpResult res = PerformHttpRequest("GET", url, "", GetApiKey(), timeout_ms_.load());
    if (!res.transport_ok) {
        out_snap.error = res.error.empty() ? "network_unreachable" : res.error;
        if (out_snap.error != "request_cancelled") {
            state_.store(CloudState::Offline);
        }
        return false;
    }
    if (res.status_code < 200 || res.status_code >= 300) {
        std::string api_err;
        if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
            out_snap.error = api_err;
        } else {
            out_snap.error = "http_" + std::to_string(res.status_code);
        }
        return false;
    }

    bool ok = false;
    if (!ExtractJsonBool(res.body, "ok", ok) || !ok) {
        out_snap.error = "invalid_game_leaderboard_payload";
        return false;
    }

    ExtractJsonString(res.body, "week_id", out_snap.week_id);
    ExtractJsonInt64(res.body, "seconds_until_reset", out_snap.seconds_until_reset);
    ExtractJsonInt(res.body, "total_players", out_snap.total_players);
    ExtractJsonBool(res.body, "is_standard", out_snap.is_standard);

    std::vector<std::string> entry_objs;
    if (ExtractJsonArrayObjects(res.body, "entries", entry_objs)) {
        for (size_t i = 0; i < entry_objs.size(); ++i) {
            out_snap.entries.push_back(ParseGameEntryJson(entry_objs[i], static_cast<int>(i) + 1));
        }
    }

    std::string my_obj;
    if (ExtractJsonObject(res.body, "my_entry", my_obj)) {
        out_snap.has_my_entry = true;
        out_snap.my_entry = ParseGameEntryJson(my_obj, 0);
    }

    out_snap.ok = true;
    out_snap.fetched_at_sec = static_cast<int64_t>(std::time(nullptr));
    state_.store(CloudState::Online);
    return true;
}

bool CloudSyncWorker::FetchLeaderboard(const std::string& game_id,
                                       int limit,
                                       std::vector<CloudRankEntry>& out_entries,
                                       std::string& out_error) {
    out_entries.clear();
    out_error.clear();

    std::string gid = ToLowerAsciiTrimmed(game_id);
    if (!IsValidGameId(gid)) {
        out_error = "invalid_game_id";
        return false;
    }
    if (!IsConfigured()) {
        out_error = "cloud_endpoint_not_configured";
        return false;
    }

    std::string url = GetEndpoint() + "/api/leaderboard?game=" + gid + "&limit=" + std::to_string(std::clamp(limit, 1, 50));
    HttpResult res = PerformHttpRequest("GET", url, "", GetApiKey(), timeout_ms_.load());

    if (!res.transport_ok) {
        out_error = res.error.empty() ? "network_unreachable" : res.error;
        if (out_error != "request_cancelled") {
            state_.store(CloudState::Offline);
        }
        return false;
    }

    if (res.status_code < 200 || res.status_code >= 300) {
        std::string api_err;
        if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
            out_error = api_err;
        } else {
            out_error = "http_" + std::to_string(res.status_code);
        }
        return false;
    }

    if (!ParseLegacyLeaderboardEntries(res.body, out_entries)) {
        out_error = "invalid_leaderboard_payload";
        return false;
    }

    state_.store(CloudState::Online);
    return true;
}

bool CloudSyncWorker::CheckHealth(std::string& out_detail) {
    out_detail.clear();
    if (!IsConfigured()) {
        out_detail = "cloud_endpoint_not_configured";
        return false;
    }

    std::string url = GetEndpoint() + "/api/health";
    HttpResult res = PerformHttpRequest("GET", url, "", GetApiKey(), timeout_ms_.load());
    if (!res.transport_ok || res.status_code < 200 || res.status_code >= 300) {
        out_detail = !res.error.empty() ? res.error : ("http_" + std::to_string(res.status_code));
        state_.store(CloudState::Offline);
        return false;
    }

    std::string wid;
    ExtractJsonString(res.body, "week_id", wid);
    out_detail = "ok (" + std::to_string(res.elapsed_ms) + "ms" + (wid.empty() ? ")" : (", " + wid + ")"));
    state_.store(CloudState::Online);
    return true;
}

// ---------- Cross-Platform HTTP/HTTPS Transport with 5.0s Default Hard Timeout & Stop() Cancel ----------

HttpResult CloudSyncWorker::PerformHttpRequest(const std::string& method,
                                               const std::string& full_url,
                                               const std::string& json_body,
                                               const std::string& api_key,
                                               int timeout_ms,
                                               const std::string& sync_code) const {
    HttpResult result;
    auto t0 = std::chrono::steady_clock::now();
    const auto deadline = t0 + std::chrono::milliseconds(timeout_ms);
    const bool watch_stop = (g_active_cloud_worker == this);
    if (watch_stop && !running_.load()) {
        result.error = "request_cancelled";
        return result;
    }

#if defined(_WIN32) || defined(_WIN64)
    std::wstring wurl = Utf8ToWide(full_url);
    URL_COMPONENTS url_comp{};
    url_comp.dwStructSize = sizeof(url_comp);

    wchar_t host_buf[256] = {};
    wchar_t path_buf[1024] = {};
    wchar_t extra_buf[512] = {};

    url_comp.lpszHostName = host_buf;
    url_comp.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
    url_comp.lpszUrlPath = path_buf;
    url_comp.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));
    url_comp.lpszExtraInfo = extra_buf;
    url_comp.dwExtraInfoLength = static_cast<DWORD>(std::size(extra_buf));

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &url_comp)) {
        result.error = FormatWinHttpError(::GetLastError());
        return result;
    }

    std::wstring host(url_comp.lpszHostName, url_comp.dwHostNameLength);
    std::wstring path(url_comp.lpszUrlPath, url_comp.dwUrlPathLength);
    if (url_comp.dwExtraInfoLength > 0) {
        path.append(url_comp.lpszExtraInfo, url_comp.dwExtraInfoLength);
    }
    if (path.empty()) path = L"/";

    std::wstring host_lower = host;
    for (wchar_t& wc : host_lower) {
        if (wc >= L'A' && wc <= L'Z') wc = static_cast<wchar_t>(wc - L'A' + L'a');
    }
    bool is_loopback = (host_lower == L"127.0.0.1" || host_lower == L"localhost" ||
                        host_lower == L"::1" || host_lower == L"[::1]");

    DWORD access_type = WINHTTP_ACCESS_TYPE_NO_PROXY;
    LPCWSTR proxy_name = WINHTTP_NO_PROXY_NAME;
    LPCWSTR proxy_bypass = WINHTTP_NO_PROXY_BYPASS;

    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie_cfg{};
    bool has_ie_cfg = false;
    if (!is_loopback && WinHttpGetIEProxyConfigForCurrentUser(&ie_cfg)) {
        has_ie_cfg = true;
        if (ie_cfg.lpszProxy != nullptr && ie_cfg.lpszProxy[0] != L'\0') {
            access_type = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
            proxy_name = ie_cfg.lpszProxy;
            if (ie_cfg.lpszProxyBypass != nullptr && ie_cfg.lpszProxyBypass[0] != L'\0') {
                proxy_bypass = ie_cfg.lpszProxyBypass;
            }
        } else if (ie_cfg.lpszAutoConfigUrl != nullptr && ie_cfg.lpszAutoConfigUrl[0] != L'\0') {
#ifdef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
            access_type = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
#else
            access_type = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
#endif
        }
    }

    // Use WINHTTP_FLAG_ASYNC so Stop() / timeout cancellation via WinHttpCloseHandle is 100% Microsoft-supported
    // and never spawns a per-request watchdog thread.
    HINTERNET hSessionRaw = WinHttpOpen(L"TerminalRetroArcade/1.3.1",
                                        access_type,
                                        proxy_name,
                                        proxy_bypass,
                                        WINHTTP_FLAG_ASYNC);
    DWORD open_err = hSessionRaw ? 0 : ::GetLastError();
    if (!hSessionRaw && access_type != WINHTTP_ACCESS_TYPE_NO_PROXY) {
        // Fallback if IE proxy config contains an unsupported format (e.g. SOCKS-only string)
        hSessionRaw = WinHttpOpen(L"TerminalRetroArcade/1.3.1",
                                  WINHTTP_ACCESS_TYPE_NO_PROXY,
                                  WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS,
                                  WINHTTP_FLAG_ASYNC);
        open_err = hSessionRaw ? 0 : ::GetLastError();
    }
    if (has_ie_cfg) {
        if (ie_cfg.lpszAutoConfigUrl) ::GlobalFree(ie_cfg.lpszAutoConfigUrl);
        if (ie_cfg.lpszProxy) ::GlobalFree(ie_cfg.lpszProxy);
        if (ie_cfg.lpszProxyBypass) ::GlobalFree(ie_cfg.lpszProxyBypass);
    }
    if (!hSessionRaw) {
        result.error = FormatWinHttpError(open_err);
        return result;
    }
    HInternetGuard session_guard{hSessionRaw};

    if (url_comp.nScheme == INTERNET_SCHEME_HTTPS) {
        DWORD sec_proto = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
        DWORD sec_proto_13 = sec_proto | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(hSessionRaw, WINHTTP_OPTION_SECURE_PROTOCOLS, &sec_proto_13, sizeof(sec_proto_13))) {
            WinHttpSetOption(hSessionRaw, WINHTTP_OPTION_SECURE_PROTOCOLS, &sec_proto, sizeof(sec_proto));
        }
#else
        WinHttpSetOption(hSessionRaw, WINHTTP_OPTION_SECURE_PROTOCOLS, &sec_proto, sizeof(sec_proto));
#endif
    }

    WinHttpSetTimeouts(hSessionRaw, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    DWORD dw_session_timeout = static_cast<DWORD>(timeout_ms);
#ifdef WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT
    WinHttpSetOption(hSessionRaw, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &dw_session_timeout, sizeof(dw_session_timeout));
#endif
    DWORD zero_retries = 0;
    WinHttpSetOption(hSessionRaw, WINHTTP_OPTION_CONNECT_RETRIES, &zero_retries, sizeof(zero_retries));

    HINTERNET hConnectRaw = WinHttpConnect(hSessionRaw, host.c_str(), url_comp.nPort, 0);
    if (!hConnectRaw) {
        result.error = FormatWinHttpError(::GetLastError());
        return result;
    }
    HInternetGuard connect_guard{hConnectRaw};

    // Heap-allocate refcounted async state (events, headers, request body, read buffer) BEFORE
    // AsyncRequestGuard so every async buffer and handle remains valid until BOTH the caller and
    // WinHTTP's final HANDLE_CLOSING callback release their references (zero UAF even on teardown timeout).
    struct AsyncStateRef {
        WinHttpAsyncState* ptr = nullptr;
        ~AsyncStateRef() {
            if (ptr) ptr->Release();
        }
    } st_ref{new WinHttpAsyncState()};
    WinHttpAsyncState* st = st_ref.ptr;
    st->step_event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    st->closed_event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!st->step_event || !st->closed_event) {
        result.error = "event_create_failed";
        return result;
    }
    st->read_buf.resize(16384);

    std::string safe_api_key = SanitizeHeaderValue(api_key);
    std::string safe_sync_code = SanitizeHeaderValue(sync_code);
    constexpr size_t kMaxRespBytes = 262144; // 256KB defensive response cap
    st->headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    if (!safe_api_key.empty()) {
        st->headers += L"X-Retro-Key: " + Utf8ToWide(safe_api_key) + L"\r\n";
    }
    if (!safe_sync_code.empty()) {
        st->headers += L"X-Retro-Sync-Code: " + Utf8ToWide(safe_sync_code) + L"\r\n";
    }
    st->body_copy = json_body;

    DWORD flags = (url_comp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    std::wstring wmethod = Utf8ToWide(method);

    HINTERNET hRequestRaw = WinHttpOpenRequest(hConnectRaw,
                                               wmethod.c_str(),
                                               path.c_str(),
                                               nullptr,
                                               WINHTTP_NO_REFERER,
                                               WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               flags);
    if (!hRequestRaw) {
        result.error = FormatWinHttpError(::GetLastError());
        return result;
    }

    DWORD_PTR ctx_ptr = reinterpret_cast<DWORD_PTR>(st);
    if (!WinHttpSetOption(hRequestRaw, WINHTTP_OPTION_CONTEXT_VALUE, &ctx_ptr, sizeof(ctx_ptr))) {
        DWORD opt_err = ::GetLastError();
        WinHttpCloseHandle(hRequestRaw);
        result.error = FormatWinHttpError(opt_err);
        return result;
    }

    // Hold a second reference for WinHTTP until WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING fires.
    st->refs.fetch_add(1, std::memory_order_relaxed);
    WINHTTP_STATUS_CALLBACK prev_cb = WinHttpSetStatusCallback(
        hRequestRaw,
        &WinHttpAsyncCallback,
        WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES,
        0);
    if (prev_cb == WINHTTP_INVALID_STATUS_CALLBACK) {
        DWORD cb_err = ::GetLastError();
        WinHttpCloseHandle(hRequestRaw);
        st->Release(); // Drop unused callback reference
        result.error = FormatWinHttpError(cb_err);
        return result;
    }

    struct AsyncRequestGuard {
        HINTERNET req = nullptr;
        HANDLE closed_ev = nullptr;
        ~AsyncRequestGuard() {
            if (req) {
                WinHttpCloseHandle(req);
                if (closed_ev) {
                    ::WaitForSingleObject(closed_ev, 5000);
                }
                req = nullptr;
            }
        }
    } req_guard{hRequestRaw, st->closed_event};

    WinHttpSetTimeouts(hRequestRaw, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    DWORD dw_timeout = static_cast<DWORD>(timeout_ms);
    WinHttpSetOption(hRequestRaw, WINHTTP_OPTION_CONNECT_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
    WinHttpSetOption(hRequestRaw, WINHTTP_OPTION_SEND_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
    WinHttpSetOption(hRequestRaw, WINHTTP_OPTION_RECEIVE_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
#ifdef WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT
    WinHttpSetOption(hRequestRaw, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
#endif

    auto wait_step = [&](DWORD expected_status) -> bool {
        if (watch_stop && !running_.load()) {
            result.error = "request_cancelled";
            return false;
        }
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            result.error = "request_timeout";
            return false;
        }
        auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        DWORD wait_ms = static_cast<DWORD>(std::max<long long>(1, rem_ms));

        HANDLE wait_handles[2] = {st->step_event, static_cast<HANDLE>(stop_event_)};
        DWORD handle_count = (watch_stop && stop_event_ != nullptr) ? 2 : 1;
        DWORD wr = ::WaitForMultipleObjects(handle_count, wait_handles, FALSE, wait_ms);
        if (wr == WAIT_OBJECT_0 + 1) {
            result.error = "request_cancelled";
            return false;
        }
        if (wr == WAIT_TIMEOUT) {
            result.error = "request_timeout";
            return false;
        }
        if (wr != WAIT_OBJECT_0) {
            result.error = "wait_failed";
            return false;
        }
        DWORD got = st->last_status.load(std::memory_order_acquire);
        if (got == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR) {
            result.error = FormatWinHttpError(st->async_error.load(std::memory_order_acquire));
            return false;
        }
        if (got != expected_status) {
            result.error = "unexpected_winhttp_status";
            return false;
        }
        return true;
    };

    bool step_ok = false;
    if (!watch_stop || running_.load()) {
        BOOL sent = WinHttpSendRequest(
            hRequestRaw,
            st->headers.c_str(),
            static_cast<DWORD>(st->headers.size()),
            st->body_copy.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(st->body_copy.data()),
            static_cast<DWORD>(st->body_copy.size()),
            static_cast<DWORD>(st->body_copy.size()),
            ctx_ptr);
        if (!sent) {
            result.error = FormatWinHttpError(::GetLastError());
        } else if (wait_step(WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE)) {
            if (!WinHttpReceiveResponse(hRequestRaw, nullptr)) {
                result.error = FormatWinHttpError(::GetLastError());
            } else if (wait_step(WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE)) {
                step_ok = true;
            }
        }
    } else {
        result.error = "request_cancelled";
    }

    if (step_ok) {
        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        if (WinHttpQueryHeaders(hRequestRaw,
                                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX,
                                &status_code,
                                &status_size,
                                WINHTTP_NO_HEADER_INDEX)) {
            result.status_code = static_cast<int>(status_code);
        }

        std::string resp_body;
        bool body_ok = true;
        while (resp_body.size() < kMaxRespBytes) {
            if (!WinHttpQueryDataAvailable(hRequestRaw, nullptr)) {
                result.error = FormatWinHttpError(::GetLastError());
                body_ok = false;
                break;
            }
            if (!wait_step(WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE)) {
                body_ok = false;
                break;
            }
            DWORD avail = st->avail_bytes.load(std::memory_order_acquire);
            if (avail == 0) break;

            size_t remaining = kMaxRespBytes - resp_body.size();
            DWORD to_read = static_cast<DWORD>(std::min<size_t>(avail, std::min<size_t>(st->read_buf.size(), remaining)));
            if (!WinHttpReadData(hRequestRaw, st->read_buf.data(), to_read, nullptr)) {
                result.error = FormatWinHttpError(::GetLastError());
                body_ok = false;
                break;
            }
            if (!wait_step(WINHTTP_CALLBACK_STATUS_READ_COMPLETE)) {
                body_ok = false;
                break;
            }
            DWORD got_bytes = st->read_bytes.load(std::memory_order_acquire);
            if (got_bytes == 0) break;
            resp_body.append(st->read_buf.data(), std::min<size_t>(got_bytes, st->read_buf.size()));
        }

        if (body_ok) {
            result.body = std::move(resp_body);
            result.transport_ok = true;
        } else {
            result.status_code = 0;
            result.body.clear();
            result.transport_ok = false;
        }
    }
#else
    // POSIX (Linux / macOS): Pass headers & body via private 0600 temp curl config file and
    // run curl directly via fork/execvp + poll() so Stop() cancels in-flight requests within ~50ms.
    constexpr size_t kMaxRespBytes = 262144; // 256KB defensive response cap
    auto escape_curl_cfg = [](const std::string& s) {
        std::string out = "\"";
        for (unsigned char c : s) {
            if (c == '\\') out += "\\\\";
            else if (c == '"') out += "\\\"";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c >= 0x20) out.push_back(static_cast<char>(c));
        }
        out += "\"";
        return out;
    };

    char cfg_tmpl[] = "/tmp/retro_curl_XXXXXX";
    int cfg_fd = mkstemp(cfg_tmpl);
    if (cfg_fd < 0) {
        result.error = "tmpfile_failed";
    } else {
        fchmod(cfg_fd, 0600);
        double sec = std::max(0.2, timeout_ms / 1000.0);
        std::string safe_api_key = SanitizeHeaderValue(api_key);
        std::string safe_sync_code = SanitizeHeaderValue(sync_code);

        std::ostringstream cfg;
        cfg << "silent\nshow-error\n"
            << "connect-timeout = " << sec << "\n"
            << "max-time = " << sec << "\n"
            << "request = " << escape_curl_cfg(method) << "\n"
            << "url = " << escape_curl_cfg(full_url) << "\n"
            << "header = \"Content-Type: application/json; charset=utf-8\"\n"
            << "header = \"Accept: application/json\"\n"
            << "write-out = \"\\n%{http_code}\"\n";
        if (!safe_api_key.empty()) {
            cfg << "header = " << escape_curl_cfg("X-Retro-Key: " + safe_api_key) << "\n";
        }
        if (!safe_sync_code.empty()) {
            cfg << "header = " << escape_curl_cfg("X-Retro-Sync-Code: " + safe_sync_code) << "\n";
        }

        std::string body_path;
        if (!json_body.empty()) {
            char body_tmpl[] = "/tmp/retro_body_XXXXXX";
            int body_fd = mkstemp(body_tmpl);
            if (body_fd >= 0) {
                fchmod(body_fd, 0600);
                body_path = body_tmpl;
                const char* ptr = json_body.data();
                size_t left = json_body.size();
                while (left > 0) {
                    ssize_t w = write(body_fd, ptr, left);
                    if (w <= 0) break;
                    ptr += w;
                    left -= static_cast<size_t>(w);
                }
                close(body_fd);
                cfg << "data-binary = " << escape_curl_cfg("@" + body_path) << "\n";
            }
        }

        std::string cfg_str = cfg.str();
        const char* cptr = cfg_str.data();
        size_t cleft = cfg_str.size();
        while (cleft > 0) {
            ssize_t w = write(cfg_fd, cptr, cleft);
            if (w <= 0) break;
            cptr += w;
            cleft -= static_cast<size_t>(w);
        }
        close(cfg_fd);

        int pipefd[2] = {-1, -1};
        if (pipe(pipefd) != 0) {
            result.error = "pipe_failed";
        } else {
            pid_t pid = fork();
            if (pid < 0) {
                close(pipefd[0]);
                close(pipefd[1]);
                result.error = "fork_failed";
            } else if (pid == 0) {
                if (pipefd[1] != STDOUT_FILENO) {
                    dup2(pipefd[1], STDOUT_FILENO);
                }
                int devnull = open("/dev/null", O_WRONLY);
                if (devnull >= 0) {
                    if (devnull != STDERR_FILENO) {
                        dup2(devnull, STDERR_FILENO);
                        close(devnull);
                    }
                }
                if (pipefd[0] != STDOUT_FILENO && pipefd[0] != STDERR_FILENO) close(pipefd[0]);
                if (pipefd[1] != STDOUT_FILENO && pipefd[1] != STDERR_FILENO) close(pipefd[1]);
                char* args[] = {const_cast<char*>("curl"), const_cast<char*>("-K"), cfg_tmpl, nullptr};
                execvp("curl", args);
                _exit(127);
            } else {
                close(pipefd[1]);
                int fl = fcntl(pipefd[0], F_GETFL, 0);
                if (fl >= 0) fcntl(pipefd[0], F_SETFL, fl | O_NONBLOCK);

                std::string raw;
                bool cancelled = false;
                bool timed_out = false;
                char buf[2048];
                while (raw.size() < kMaxRespBytes + 16) {
                    if (watch_stop && !running_.load()) {
                        cancelled = true;
                        break;
                    }
                    auto now = std::chrono::steady_clock::now();
                    if (now >= deadline) {
                        timed_out = true;
                        break;
                    }
                    auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
                    int wait_ms = static_cast<int>(std::min<long long>(50, std::max<long long>(1, rem_ms)));
                    struct pollfd pfd{};
                    pfd.fd = pipefd[0];
                    pfd.events = POLLIN;
                    int pr = poll(&pfd, 1, wait_ms);
                    if (pr < 0) {
                        if (errno == EINTR) continue;
                        break;
                    }
                    if (pr == 0) continue;
                    if (pfd.revents & (POLLIN | POLLHUP)) {
                        ssize_t n = read(pipefd[0], buf, sizeof(buf));
                        if (n > 0) {
                            size_t room = (kMaxRespBytes + 16) - raw.size();
                            raw.append(buf, std::min<size_t>(static_cast<size_t>(n), room));
                        } else if (n == 0) {
                            break;
                        } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                            break;
                        }
                    } else if (pfd.revents & (POLLERR | POLLNVAL)) {
                        break;
                    }
                }
                close(pipefd[0]);

                int wstatus = 0;
                auto wait_child_blocking = [&](int* status_out) -> pid_t {
                    pid_t wp = -1;
                    do {
                        wp = waitpid(pid, status_out, 0);
                    } while (wp < 0 && errno == EINTR);
                    return wp;
                };
                if (cancelled || timed_out) {
                    kill(pid, SIGTERM);
                    bool reaped = false;
                    for (int i = 0; i < 6; ++i) {
                        pid_t wp = waitpid(pid, &wstatus, WNOHANG);
                        if (wp == pid || (wp < 0 && errno != EINTR)) {
                            reaped = true;
                            break;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                    if (!reaped) {
                        kill(pid, SIGKILL);
                        wait_child_blocking(&wstatus);
                    }
                    result.error = cancelled ? "request_cancelled" : "request_timeout";
                } else {
                    pid_t wp = wait_child_blocking(&wstatus);
                    if (wp == pid && WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0 && !raw.empty()) {
                        size_t last_nl = raw.rfind('\n');
                        if (last_nl != std::string::npos) {
                            result.body = raw.substr(0, std::min(last_nl, kMaxRespBytes));
                            result.status_code = std::atoi(raw.substr(last_nl + 1).c_str());
                            result.transport_ok = (result.status_code > 0);
                        }
                    } else {
                        result.error = "curl_request_failed";
                    }
                }
            }
        }

        unlink(cfg_tmpl);
        if (!body_path.empty()) {
            unlink(body_path.c_str());
        }
    }
#endif

    auto t1 = std::chrono::steady_clock::now();
    result.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    return result;
}

} // namespace retro
