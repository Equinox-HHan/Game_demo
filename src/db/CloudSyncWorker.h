#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace retro {

enum class CloudState {
    Unconfigured,
    Idle,
    Syncing,
    Online,
    Offline
};

struct CloudRankEntry {
    int rank = 0;
    std::string device_id;
    std::string nickname;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    std::string updated_at;
};

struct SyncItemResult {
    std::string game_id;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    bool success = false;
    int cloud_rank = 0;
    int http_status = 0;
    std::string error_message;
};

struct SyncSummary {
    bool configured = false;
    std::string endpoint;
    int attempted = 0;
    int succeeded = 0;
    int failed = 0;
    int elapsed_ms = 0;
    std::vector<SyncItemResult> items;
};

struct HttpResult {
    bool transport_ok = false;
    int status_code = 0;
    std::string body;
    std::string error;
    int elapsed_ms = 0;
};

class CloudSyncWorker {
public:
    static CloudSyncWorker& Instance();

    // 生命周期管理 (后台非阻塞工作线程)
    void Start();
    void Stop();
    bool IsRunning() const { return running_.load(); }

    // 配置管理 (优先级: 环境变量 RETRO_CLOUD_URL > 本地 SQLite cloud_endpoint)
    std::string GetEndpoint() const;
    bool SetEndpoint(const std::string& url);
    std::string GetApiKey() const;
    bool SetApiKey(const std::string& api_key);
    bool IsConfigured() const;

    // 超时保护配置 (默认 2000ms = 2.0s)
    void SetTimeoutMs(int timeout_ms);
    int GetTimeoutMs() const { return timeout_ms_.load(); }

    // 非阻塞触发后台异步同步 (主循环调用，微秒级返回，永不阻塞 60 FPS)
    void NotifyPendingSync();

    // 等待后台线程完成当前待处理批次 (用于自测或退出前短暂刷新)
    bool WaitForIdle(int max_wait_ms = 5000);

    // 同步执行全量补交 (供 CLI `retro sync` 使用)
    SyncSummary SyncAllBlocking(bool force_queue_all = false);

    // 拉取云端指定游戏排行榜 (供 CLI `retro rank` 使用，受 2.0s 超时保护)
    bool FetchLeaderboard(const std::string& game_id,
                          int limit,
                          std::vector<CloudRankEntry>& out_entries,
                          std::string& out_error);

    // 云端连通性健康检查 (GET /api/health)
    bool CheckHealth(std::string& out_detail);

    // 状态查询
    CloudState GetState() const { return state_.load(); }
    std::string GetStateLabel() const;
    std::string GetLastError() const;

    ~CloudSyncWorker();

private:
    CloudSyncWorker();
    CloudSyncWorker(const CloudSyncWorker&) = delete;
    CloudSyncWorker& operator=(const CloudSyncWorker&) = delete;

    void WorkerLoop();
    SyncSummary ProcessPendingBatch();

    // 底层跨平台 HTTP/HTTPS 客户端 (Windows: WinHTTP, POSIX: curl fallback)
    HttpResult PerformHttpRequest(const std::string& method,
                                  const std::string& full_url,
                                  const std::string& json_body,
                                  const std::string& api_key,
                                  int timeout_ms) const;

    static std::string NormalizeEndpoint(std::string url);
    static std::string EscapeJson(const std::string& input);

    std::atomic<bool> running_{false};
    std::atomic<bool> syncing_now_{false};
    std::atomic<int> timeout_ms_{2000};
    std::atomic<CloudState> state_{CloudState::Unconfigured};

    mutable std::mutex cv_mutex_;
    std::condition_variable cv_;
    std::condition_variable idle_cv_;
    bool has_pending_work_ = false;
    std::thread worker_thread_;

    mutable std::mutex state_mutex_;
    std::string last_error_;
};

} // namespace retro
