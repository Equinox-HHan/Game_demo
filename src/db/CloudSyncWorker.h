#pragma once

#include "db/CloudTypes.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef RETRO_DEFAULT_CLOUD_URL
#define RETRO_DEFAULT_CLOUD_URL ""
#endif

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
    std::string public_id;
    std::string nickname;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    std::string updated_at;
};

struct SyncItemResult {
    std::string game_id;
    RunParamKey params;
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
    bool pulled_archive = false;
    bool profile_synced = false;
    bool preferences_updated = false;
    int personal_merged = 0;
    int weekly_merged = 0;
    std::vector<SyncItemResult> items;
};

struct LinkAccountResult {
    bool ok = false;
    int http_status = 0;
    std::string sync_code;
    std::string public_id;
    std::string nickname;
    MergeResult merge;
    std::string error;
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
    static constexpr const char* kDefaultCloudEndpoint = RETRO_DEFAULT_CLOUD_URL;
    static constexpr int kLeaderboardCacheTtlSec = 30;
    static constexpr int kManualRefreshCooldownSec = 3;

    static CloudSyncWorker& Instance();

    // 生命周期管理 (后台非阻塞工作线程)
    void Start(bool auto_pull = true);
    void Stop();
    bool IsRunning() const { return running_.load(); }

    // 配置管理 (优先级: 环境变量 RETRO_CLOUD_URL > 本地 SQLite cloud_endpoint ("offline"强制禁用) > 编译期默认端点)
    std::string GetEndpoint() const;
    bool SetEndpoint(const std::string& url);
    bool IsUsingDefaultEndpoint() const;
    bool IsForcedOffline() const;
    std::string GetApiKey() const;
    bool SetApiKey(const std::string& api_key);
    bool IsConfigured() const;

    // 仅供自动化自测隔离宿主机 RETRO_CLOUD_URL 环境变量使用
    void SetIgnoreEnvEndpointForTests(bool ignore) { ignore_env_for_tests_.store(ignore); }
    bool IsIgnoringEnvEndpointForTests() const { return ignore_env_for_tests_.load(); }

    // 超时保护配置 (默认 5000ms = 5.0s，兼容跨国 TLS + D1 冷启动且全后台异步零阻塞)
    void SetTimeoutMs(int timeout_ms);
    int GetTimeoutMs() const { return timeout_ms_.load(); }

    // 非阻塞触发后台异步同步 (主循环调用，微秒级返回，永不阻塞 60 FPS)
    void NotifyPendingSync();
    void NotifyProfileUpdated();
    void RequestPullArchive();

    // 供主循环安全重载被后台云端合入的偏好/昵称/战绩
    bool ConsumeArchiveMergedFlag();

    // 跨设备 Sync Code 认领与云存档合并 (阻塞供 CLI/测试，非阻塞供 SettingsOverlay)
    bool LinkAccountBlocking(const std::string& raw_sync_code, LinkAccountResult& out_result);
    void RequestAccountLink(const std::string& raw_sync_code);
    bool IsAccountLinkInProgress() const { return link_in_progress_.load(); }
    bool ConsumeAccountLinkResult(LinkAccountResult& out_result);

    // 阻塞拉取当前账户云档案并双向合并 (mode="ensure")
    bool PullAndMergeArchiveBlocking(LinkAccountResult& out_result);

    // 阻塞推送个人档案 (POST /api/profile)
    bool PushProfileBlocking(std::string& out_error);

    // 等待后台线程完成当前待处理批次 (用于自测或退出前短暂刷新)
    bool WaitForIdle(int max_wait_ms = 5000);

    // 同步执行全量补交 (force_queue_all=true 时执行完整双向同步：拉取合并 + 档案推送 + 全参数记录推送)
    SyncSummary SyncAllBlocking(bool force_queue_all = false);

    // v1.3.0: 30s TTL 排行榜内存缓存 + 3s 手动强刷冷却 (60 FPS 渲染零阻塞)
    bool GetOverallLeaderboardCached(LeaderboardScope scope, OverallBoardSnapshot& out_snap) const;
    bool GetGameLeaderboardCached(const std::string& game_id,
                                  LeaderboardScope scope,
                                  const RunParamKey& params,
                                  GameBoardSnapshot& out_snap) const;
    bool RequestOverallLeaderboardRefresh(LeaderboardScope scope,
                                          bool force,
                                          bool* out_cooldown_blocked = nullptr);
    bool RequestGameLeaderboardRefresh(const std::string& game_id,
                                       LeaderboardScope scope,
                                       const RunParamKey& params,
                                       bool force,
                                       bool* out_cooldown_blocked = nullptr);
    int GetOverallCacheAgeSec(LeaderboardScope scope) const;
    int GetGameCacheAgeSec(const std::string& game_id,
                           LeaderboardScope scope,
                           const RunParamKey& params) const;
    void InvalidateLeaderboardCache();

    // v1.3.0: 阻塞拉取总榜 / 单游戏参数榜 (供 CLI `retro rank` 与 `--test-cloud`)
    bool FetchOverallLeaderboardBlocking(LeaderboardScope scope,
                                         int limit,
                                         OverallBoardSnapshot& out_snap);
    bool FetchGameLeaderboardBlocking(const std::string& game_id,
                                      LeaderboardScope scope,
                                      const RunParamKey& params,
                                      int limit,
                                      GameBoardSnapshot& out_snap);

    // v1.0 兼容: 拉取云端指定游戏标准历史榜 (GET /api/leaderboard)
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
    struct BoardFetchJob {
        bool is_overall = false;
        std::string game_id;
        LeaderboardScope scope = LeaderboardScope::Weekly;
        RunParamKey params;
        std::string cache_key;
    };

    struct OverallCacheEntry {
        OverallBoardSnapshot snapshot;
        bool has_data = false;
        bool is_loading = false;
        std::chrono::steady_clock::time_point fetched_tp{};
        std::chrono::steady_clock::time_point last_attempt_tp{};
    };

    struct GameCacheEntry {
        GameBoardSnapshot snapshot;
        bool has_data = false;
        bool is_loading = false;
        std::chrono::steady_clock::time_point fetched_tp{};
        std::chrono::steady_clock::time_point last_attempt_tp{};
    };

    CloudSyncWorker();
    CloudSyncWorker(const CloudSyncWorker&) = delete;
    CloudSyncWorker& operator=(const CloudSyncWorker&) = delete;

    void WorkerLoop();
    SyncSummary ProcessPendingBatch(bool abort_on_stop = false);
    bool PerformAccountLinkInternal(const std::string& sync_code,
                                    const std::string& mode,
                                    LinkAccountResult& out_result);

    // 底层跨平台 HTTP/HTTPS 客户端 (Windows: WinHTTP, POSIX: curl fallback)
    HttpResult PerformHttpRequest(const std::string& method,
                                  const std::string& full_url,
                                  const std::string& json_body,
                                  const std::string& api_key,
                                  int timeout_ms,
                                  const std::string& sync_code = "") const;

    static std::string NormalizeEndpoint(std::string url);
    static std::string EscapeJson(const std::string& input);
    static std::string MakeOverallCacheKey(LeaderboardScope scope);
    static std::string MakeGameCacheKey(const std::string& game_id,
                                        LeaderboardScope scope,
                                        const RunParamKey& params);

    std::atomic<bool> running_{false};
    std::atomic<bool> syncing_now_{false};
    std::atomic<bool> archive_merged_flag_{false};
    std::atomic<bool> link_in_progress_{false};
    std::atomic<bool> ignore_env_for_tests_{false};
    std::atomic<int> timeout_ms_{5000};
    std::atomic<CloudState> state_{CloudState::Unconfigured};
#if defined(_WIN32) || defined(_WIN64)
    void* stop_event_ = nullptr; // Manual-reset Win32 HANDLE signaling Stop() to WINHTTP_FLAG_ASYNC waits
#endif

    mutable std::mutex cv_mutex_;
    std::condition_variable cv_;
    std::condition_variable idle_cv_;
    bool has_pending_work_ = false;
    bool pending_pull_ = false;
    bool pending_profile_push_ = false;
    bool has_pending_link_ = false;
    std::string pending_link_code_;
    std::deque<BoardFetchJob> pending_board_jobs_;
    std::thread worker_thread_;

    mutable std::mutex link_result_mutex_;
    bool has_link_result_ = false;
    LinkAccountResult last_link_result_;

    mutable std::mutex cache_mutex_;
    uint64_t cache_epoch_ = 0;
    std::map<std::string, OverallCacheEntry> overall_cache_;
    std::map<std::string, GameCacheEntry> game_cache_;

    mutable std::mutex state_mutex_;
    std::string last_error_;
};

} // namespace retro
