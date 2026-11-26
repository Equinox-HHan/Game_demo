#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <sstream>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace retro {

namespace {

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

// 轻量 JSON 字段解析工具 (零外部依赖，适配 Worker 固定 Schema)
void SkipWs(const std::string& s, size_t& pos) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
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
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool ExtractJsonString(const std::string& obj, const std::string& key, std::string& out) {
    std::string pattern = "\"" + key + "\"";
    size_t pos = obj.find(pattern);
    while (pos != std::string::npos) {
        size_t cur = pos + pattern.size();
        SkipWs(obj, cur);
        if (cur < obj.size() && obj[cur] == ':') {
            ++cur;
            return ParseJsonStringAt(obj, cur, out);
        }
        pos = obj.find(pattern, pos + 1);
    }
    return false;
}

bool ExtractJsonInt(const std::string& obj, const std::string& key, int& out) {
    std::string pattern = "\"" + key + "\"";
    size_t pos = obj.find(pattern);
    while (pos != std::string::npos) {
        size_t cur = pos + pattern.size();
        SkipWs(obj, cur);
        if (cur < obj.size() && obj[cur] == ':') {
            ++cur;
            SkipWs(obj, cur);
            if (cur >= obj.size()) return false;
            bool neg = false;
            if (obj[cur] == '-') {
                neg = true;
                ++cur;
            }
            if (cur >= obj.size() || !std::isdigit(static_cast<unsigned char>(obj[cur]))) {
                return false;
            }
            long long val = 0;
            while (cur < obj.size() && std::isdigit(static_cast<unsigned char>(obj[cur]))) {
                val = val * 10 + (obj[cur] - '0');
                ++cur;
            }
            out = static_cast<int>(neg ? -val : val);
            return true;
        }
        pos = obj.find(pattern, pos + 1);
    }
    return false;
}

bool ExtractJsonBool(const std::string& obj, const std::string& key, bool& out) {
    std::string pattern = "\"" + key + "\"";
    size_t pos = obj.find(pattern);
    while (pos != std::string::npos) {
        size_t cur = pos + pattern.size();
        SkipWs(obj, cur);
        if (cur < obj.size() && obj[cur] == ':') {
            ++cur;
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
        pos = obj.find(pattern, pos + 1);
    }
    return false;
}

bool ParseLeaderboardEntries(const std::string& json, std::vector<CloudRankEntry>& entries) {
    entries.clear();
    size_t key_pos = json.find("\"entries\"");
    if (key_pos == std::string::npos) return false;
    size_t arr_start = json.find('[', key_pos);
    if (arr_start == std::string::npos) return false;

    // 扫描数组内所有顶层对象 {...}
    size_t i = arr_start + 1;
    bool in_string = false;
    bool escaped = false;
    int brace_depth = 0;
    size_t obj_start = std::string::npos;

    for (; i < json.size(); ++i) {
        char c = json[i];
        if (in_string) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                in_string = false;
            }
            continue;
        }
        if (c == '"') {
            in_string = true;
            continue;
        }
        if (c == ']' && brace_depth == 0) {
            break;
        }
        if (c == '{') {
            if (brace_depth == 0) obj_start = i;
            ++brace_depth;
        } else if (c == '}') {
            --brace_depth;
            if (brace_depth == 0 && obj_start != std::string::npos) {
                std::string obj_str = json.substr(obj_start, i - obj_start + 1);
                CloudRankEntry entry;
                ExtractJsonInt(obj_str, "rank", entry.rank);
                ExtractJsonString(obj_str, "device_id", entry.device_id);
                ExtractJsonString(obj_str, "nickname", entry.nickname);
                ExtractJsonInt(obj_str, "high_score", entry.high_score);
                ExtractJsonInt(obj_str, "play_count", entry.play_count);
                ExtractJsonInt(obj_str, "total_coins", entry.total_coins);
                ExtractJsonString(obj_str, "updated_at", entry.updated_at);
                if (entry.nickname.empty()) entry.nickname = "RetroGeek";
                if (entry.rank <= 0) entry.rank = static_cast<int>(entries.size()) + 1;
                entries.push_back(std::move(entry));
                obj_start = std::string::npos;
            }
        }
    }

    return true;
}

} // namespace

CloudSyncWorker& CloudSyncWorker::Instance() {
    static CloudSyncWorker instance;
    return instance;
}

CloudSyncWorker::CloudSyncWorker() = default;

CloudSyncWorker::~CloudSyncWorker() {
    Stop();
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
    for (char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) >= 0x20) {
                    out.push_back(c);
                }
                break;
        }
    }
    return out;
}

std::string CloudSyncWorker::GetEndpoint() const {
    const char* env_url = std::getenv("RETRO_CLOUD_URL");
    if (env_url && env_url[0] != '\0') {
        return NormalizeEndpoint(env_url);
    }
    if (LocalDatabase::Instance().IsOpen()) {
        std::string cfg = LocalDatabase::Instance().GetConfig("cloud_endpoint", "");
        if (!cfg.empty()) {
            return NormalizeEndpoint(cfg);
        }
    }
    return "";
}

bool CloudSyncWorker::SetEndpoint(const std::string& url) {
    std::string clean = NormalizeEndpoint(url);
    if (!LocalDatabase::Instance().IsOpen()) return false;
    bool ok = LocalDatabase::Instance().SetConfig("cloud_endpoint", clean);
    if (ok) {
        state_.store(clean.empty() ? CloudState::Unconfigured : CloudState::Idle);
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
    return LocalDatabase::Instance().SetConfig("cloud_api_key", api_key);
}

bool CloudSyncWorker::IsConfigured() const {
    std::string ep = GetEndpoint();
    return ep.rfind("http://", 0) == 0 || ep.rfind("https://", 0) == 0;
}

void CloudSyncWorker::SetTimeoutMs(int timeout_ms) {
    if (timeout_ms < 200) timeout_ms = 200;
    if (timeout_ms > 10000) timeout_ms = 10000;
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

void CloudSyncWorker::Start() {
    if (running_.exchange(true)) {
        return; // 已经在运行中
    }

    state_.store(IsConfigured() ? CloudState::Idle : CloudState::Unconfigured);

    // 注册本地数据库自动同步钩子：任意游戏 SaveScore 后微秒级通知后台线程
    LocalDatabase::Instance().SetScoreSavedCallback([this](const std::string& /*game_id*/) {
        this->NotifyPendingSync();
    });

    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        // 启动时若已有离线遗留脏数据，立即触发一轮后台补交
        has_pending_work_ = LocalDatabase::Instance().IsOpen() &&
                            LocalDatabase::Instance().GetPendingSyncCount() > 0;
    }

    worker_thread_ = std::thread(&CloudSyncWorker::WorkerLoop, this);
}

void CloudSyncWorker::Stop() {
    LocalDatabase::Instance().SetScoreSavedCallback(nullptr);

    if (!running_.exchange(false)) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(cv_mutex_);
        has_pending_work_ = false;
    }
    cv_.notify_all();

    if (worker_thread_.joinable()) {
        worker_thread_.join();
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

bool CloudSyncWorker::WaitForIdle(int max_wait_ms) {
    std::unique_lock<std::mutex> lock(cv_mutex_);
    return idle_cv_.wait_for(lock, std::chrono::milliseconds(max_wait_ms), [this]() {
        return (!has_pending_work_ && !syncing_now_.load()) || !running_.load();
    });
}

void CloudSyncWorker::WorkerLoop() {
    while (running_.load()) {
        {
            std::unique_lock<std::mutex> lock(cv_mutex_);
            cv_.wait(lock, [this]() {
                return has_pending_work_ || !running_.load();
            });
            if (!running_.load()) break;
            has_pending_work_ = false;
            syncing_now_.store(true);
        }

        ProcessPendingBatch();

        {
            std::lock_guard<std::mutex> lock(cv_mutex_);
            syncing_now_.store(false);
        }
        idle_cv_.notify_all();
    }
}

SyncSummary CloudSyncWorker::ProcessPendingBatch() {
    auto t0 = std::chrono::steady_clock::now();
    SyncSummary summary;
    summary.endpoint = GetEndpoint();
    summary.configured = IsConfigured();

    if (!LocalDatabase::Instance().IsOpen()) {
        return summary;
    }

    auto pending = LocalDatabase::Instance().GetPendingSyncRecords();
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
    std::string circuit_error;

    for (const auto& rec : pending) {
        SyncItemResult item;
        item.game_id = rec.game_id;
        item.high_score = rec.high_score;
        item.play_count = rec.play_count;
        item.total_coins = rec.total_coins;
        summary.attempted++;

        if (circuit_broken) {
            item.success = false;
            item.error_message = circuit_error;
            LocalDatabase::Instance().RecordSyncFailure(rec.game_id, circuit_error);
            summary.failed++;
            summary.items.push_back(std::move(item));
            continue;
        }

        std::ostringstream payload;
        payload << "{"
                << "\"device_id\":\"" << EscapeJson(rec.device_id) << "\","
                << "\"nickname\":\"" << EscapeJson(rec.nickname) << "\","
                << "\"game_id\":\"" << EscapeJson(rec.game_id) << "\","
                << "\"high_score\":" << rec.high_score << ","
                << "\"play_count\":" << rec.play_count << ","
                << "\"total_coins\":" << rec.total_coins
                << "}";

        HttpResult res = PerformHttpRequest("POST", post_url, payload.str(), api_key, timeout);
        item.http_status = res.status_code;

        bool api_ok = false;
        if (res.transport_ok && res.status_code >= 200 && res.status_code < 300) {
            ExtractJsonBool(res.body, "ok", api_ok);
            // 若未显式包含 ok 字段但 HTTP 200，也视为成功
            if (!api_ok && res.body.find("\"ok\"") == std::string::npos) {
                api_ok = true;
            }
        }

        if (api_ok) {
            ExtractJsonInt(res.body, "rank", item.cloud_rank);
            item.success = true;
            LocalDatabase::Instance().MarkSynced(rec.game_id, rec.high_score, rec.play_count);
            summary.succeeded++;
        } else {
            std::string err = !res.error.empty() ? res.error : ("http_" + std::to_string(res.status_code));
            std::string api_err;
            if (ExtractJsonString(res.body, "error", api_err) && !api_err.empty()) {
                err = api_err;
            }
            item.success = false;
            item.error_message = err;
            LocalDatabase::Instance().RecordSyncFailure(rec.game_id, err);
            summary.failed++;

            // 传输层离线/超时立即熔断当前批次，避免连续 N 条记录重复阻塞等待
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

    if (summary.failed == 0) {
        state_.store(CloudState::Online);
        std::lock_guard<std::mutex> lock(state_mutex_);
        last_error_.clear();
    } else if (summary.succeeded > 0) {
        state_.store(CloudState::Online);
    } else {
        state_.store(CloudState::Offline);
    }

    auto t1 = std::chrono::steady_clock::now();
    summary.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    return summary;
}

SyncSummary CloudSyncWorker::SyncAllBlocking(bool force_queue_all) {
    if (force_queue_all && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().QueueAllStatsForSync();
    }
    return ProcessPendingBatch();
}

bool CloudSyncWorker::FetchLeaderboard(const std::string& game_id,
                                       int limit,
                                       std::vector<CloudRankEntry>& out_entries,
                                       std::string& out_error) {
    out_entries.clear();
    out_error.clear();

    if (!IsConfigured()) {
        out_error = "cloud_endpoint_not_configured";
        return false;
    }

    std::string url = GetEndpoint() + "/api/leaderboard?game=" + game_id + "&limit=" + std::to_string(limit);
    HttpResult res = PerformHttpRequest("GET", url, "", GetApiKey(), timeout_ms_.load());

    if (!res.transport_ok) {
        out_error = res.error.empty() ? "network_unreachable" : res.error;
        state_.store(CloudState::Offline);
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

    if (!ParseLeaderboardEntries(res.body, out_entries)) {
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

    out_detail = "ok (" + std::to_string(res.elapsed_ms) + "ms)";
    state_.store(CloudState::Online);
    return true;
}

HttpResult CloudSyncWorker::PerformHttpRequest(const std::string& method,
                                               const std::string& full_url,
                                               const std::string& json_body,
                                               const std::string& api_key,
                                               int timeout_ms) const {
    HttpResult result;
    auto t0 = std::chrono::steady_clock::now();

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

    bool is_loopback = (host == L"127.0.0.1" || host == L"localhost" || host == L"::1");
    DWORD access_type = is_loopback ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;

    HINTERNET hSession = WinHttpOpen(L"TerminalRetroArcade/1.0",
                                     access_type,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS,
                                     0);
    if (!hSession) {
        result.error = FormatWinHttpError(::GetLastError());
        return result;
    }

    // 严格 2.0 秒全链路超时保护 (DNS解析 / 建连 / 发送 / 接收)，且禁用隐式多轮连接重试
    WinHttpSetTimeouts(hSession, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    DWORD dw_session_timeout = static_cast<DWORD>(timeout_ms);
    WinHttpSetOption(hSession, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &dw_session_timeout, sizeof(dw_session_timeout));
    DWORD zero_retries = 0;
    WinHttpSetOption(hSession, WINHTTP_OPTION_CONNECT_RETRIES, &zero_retries, sizeof(zero_retries));

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), url_comp.nPort, 0);
    if (!hConnect) {
        result.error = FormatWinHttpError(::GetLastError());
        WinHttpCloseHandle(hSession);
        return result;
    }

    DWORD flags = (url_comp.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    std::wstring wmethod = Utf8ToWide(method);

    HINTERNET hRequest = WinHttpOpenRequest(hConnect,
                                            wmethod.c_str(),
                                            path.c_str(),
                                            nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            flags);
    if (!hRequest) {
        result.error = FormatWinHttpError(::GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return result;
    }

    WinHttpSetTimeouts(hRequest, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    DWORD dw_timeout = static_cast<DWORD>(timeout_ms);
    WinHttpSetOption(hRequest, WINHTTP_OPTION_CONNECT_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
    WinHttpSetOption(hRequest, WINHTTP_OPTION_SEND_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
    WinHttpSetOption(hRequest, WINHTTP_OPTION_RECEIVE_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
#ifdef WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT
    WinHttpSetOption(hRequest, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &dw_timeout, sizeof(dw_timeout));
#endif

    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    if (!api_key.empty()) {
        headers += L"X-Retro-Key: " + Utf8ToWide(api_key) + L"\r\n";
    }

    // 硬超时看门狗：严格保证 DNS/建连/首字节响应/响应体读取全链路不超过 timeout_ms
    std::mutex abort_mtx;
    std::condition_variable abort_cv;
    bool request_done = false;
    bool watchdog_aborted = false;
    HINTERNET shared_req = hRequest;

    std::thread watchdog([&]() {
        HINTERNET handle_to_cancel = nullptr;
        {
            std::unique_lock<std::mutex> lock(abort_mtx);
            bool finished = abort_cv.wait_for(
                lock,
                std::chrono::milliseconds(timeout_ms),
                [&]() { return request_done; });
            if (!finished && shared_req != nullptr) {
                watchdog_aborted = true;
                handle_to_cancel = shared_req;
                shared_req = nullptr;
            }
        }
        if (handle_to_cancel != nullptr) {
            WinHttpCloseHandle(handle_to_cancel);
        }
    });

    BOOL sent = WinHttpSendRequest(
        hRequest,
        headers.c_str(),
        static_cast<DWORD>(headers.size()),
        json_body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(json_body.data()),
        static_cast<DWORD>(json_body.size()),
        static_cast<DWORD>(json_body.size()),
        0);

    if (!sent) {
        result.error = FormatWinHttpError(::GetLastError());
    } else if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        result.error = FormatWinHttpError(::GetLastError());
    } else {
        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        if (WinHttpQueryHeaders(hRequest,
                                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX,
                                &status_code,
                                &status_size,
                                WINHTTP_NO_HEADER_INDEX)) {
            result.status_code = static_cast<int>(status_code);
        }

        std::string resp_body;
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
            std::string chunk(avail, '\0');
            DWORD read_bytes = 0;
            if (!WinHttpReadData(hRequest, &chunk[0], avail, &read_bytes) || read_bytes == 0) {
                break;
            }
            chunk.resize(read_bytes);
            resp_body += chunk;
            if (resp_body.size() > 262144) break; // 防御性上限 256KB
        }

        result.body = std::move(resp_body);
        result.transport_ok = true;
    }

    // 回收看门狗并保证 hRequest 精确关闭一次
    HINTERNET handle_to_close = nullptr;
    bool did_timeout = false;
    {
        std::lock_guard<std::mutex> lock(abort_mtx);
        request_done = true;
        did_timeout = watchdog_aborted;
        handle_to_close = shared_req;
        shared_req = nullptr;
    }
    abort_cv.notify_one();
    if (watchdog.joinable()) {
        watchdog.join();
    }

    if (did_timeout) {
        result.transport_ok = false;
        result.status_code = 0;
        result.body.clear();
        result.error = "request_timeout";
    }

    if (handle_to_close != nullptr) {
        WinHttpCloseHandle(handle_to_close);
    }
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
#else
    // POSIX (Linux / macOS) fallback via system curl with strict timeout
    auto escape_shell = [](const std::string& s) {
        std::string r = "'";
        for (char c : s) {
            if (c == '\'') r += "'\\''";
            else r.push_back(c);
        }
        r += "'";
        return r;
    };

    double sec = std::max(0.2, timeout_ms / 1000.0);
    std::ostringstream cmd;
    cmd << "curl -sS --connect-timeout " << sec << " --max-time " << sec
        << " -X " << method
        << " -H 'Content-Type: application/json'"
        << " -w '\\n%{http_code}'";
    if (!api_key.empty()) {
        cmd << " -H " << escape_shell("X-Retro-Key: " + api_key);
    }
    if (!json_body.empty()) {
        cmd << " --data-raw " << escape_shell(json_body);
    }
    cmd << " " << escape_shell(full_url) << " 2>/dev/null";

    FILE* pipe = popen(cmd.str().c_str(), "r");
    if (!pipe) {
        result.error = "popen_failed";
    } else {
        std::string raw;
        char buf[1024];
        while (fgets(buf, sizeof(buf), pipe) != nullptr) {
            raw += buf;
        }
        int exit_code = pclose(pipe);
        if (exit_code == 0 && !raw.empty()) {
            size_t last_nl = raw.rfind('\n');
            if (last_nl != std::string::npos) {
                result.body = raw.substr(0, last_nl);
                result.status_code = std::atoi(raw.substr(last_nl + 1).c_str());
                result.transport_ok = (result.status_code > 0);
            }
        } else {
            result.error = "curl_request_failed";
        }
    }
#endif

    auto t1 = std::chrono::steady_clock::now();
    result.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    return result;
}

} // namespace retro
