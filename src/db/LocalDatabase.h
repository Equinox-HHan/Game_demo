#pragma once

#include "db/CloudTypes.h"
#include "engine/GhostReplay.h"
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace retro {

struct GameStats {
    std::string game_id;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    std::string updated_at;
};

// v1.1.0: 每日同种/自定义种子本地最佳记录
struct DailyRecord {
    std::string seed_key;
    std::string game_id;
    int high_score = 0;
    uint32_t best_time_ms = 0;
    bool cleared = false;
    int play_count = 0;
    std::string updated_at;
    bool has_record = false;
};

// 待同步到云端的本地脏数据记录 (Day 6 Local-First Outbox)
struct PendingSyncRecord {
    std::string game_id;
    std::string device_id;
    std::string nickname;
    int high_score = 0;
    int play_count = 0;
    int total_coins = 0;
    int retry_count = 0;
    std::string last_error;
    std::string updated_at;
};

class LocalDatabase {
public:
    static LocalDatabase& Instance();

    bool Open(const std::string& custom_path = "");
    void Close();
    bool IsOpen() const;

    std::string GetDbPath() const;
    std::string GetDeviceId();

    // v1.3.0: 跨设备云存档凭证与档案元数据
    std::string GetSyncCode();
    bool SetSyncCode(const std::string& code);
    std::string GetPublicId();
    bool SetPublicId(const std::string& public_id);
    int64_t GetProfileUpdatedAt();
    bool SetProfileUpdatedAt(int64_t unix_ts);
    void MarkProfileDirty(int64_t explicit_ts = 0);
    bool IsProfileDirty();
    void ClearProfileDirty(int64_t synced_ts);
    int64_t GetLastSyncAt();
    void SetLastSyncAt(int64_t unix_ts);

    // 玩家昵称管理 (用于云端排行榜展示)
    std::string GetNickname();
    bool SetNickname(const std::string& nickname);

    // Game stats & scores
    int GetHighScore(const std::string& game_id);
    bool SaveScore(const std::string& game_id, int score, int coins = 0);
    bool SaveRunRecord(const std::string& game_id,
                       const RunParamKey& params,
                       int score,
                       int coins = 0,
                       bool cleared = false,
                       const std::string& explicit_week_id = "");
    GameStats GetGameStats(const std::string& game_id);
    std::vector<GameStats> GetAllGameStats();

    // v1.3.0: 参数联表个人生涯/周战绩查询与同步队列
    std::vector<ParamRecord> GetPersonalRecords(const std::string& game_id = "");
    std::vector<ParamRecord> GetWeeklyRecords(const std::string& week_id, const std::string& game_id = "");
    int GetParamHighScore(const std::string& game_id, const RunParamKey& params);
    void GetLifetimeSummary(int& out_total_plays, int& out_total_coins);
    void GetWeeklySummary(const std::string& week_id, int& out_weekly_plays, int& out_weekly_coins);

    std::vector<PendingParamSync> GetPendingParamSyncRecords();
    int GetPendingParamSyncCount();
    bool MarkParamSynced(const std::string& game_id,
                         const RunParamKey& params,
                         const std::string& week_id,
                         int synced_high_score = -1,
                         int synced_play_count = -1);
    bool RecordParamSyncFailure(const std::string& game_id,
                                const RunParamKey& params,
                                const std::string& error_msg);
    int QueueAllParamRecordsForSync();

    // v1.3.0: Tier-2 个人档案导出（严格排除敏感键与每日/幽灵表）与双向合并
    ProfileSnapshot ExportProfileSnapshot();
    MergeResult MergeCloudArchive(const CloudArchivePayload& archive);
    static bool IsSyncedPreferenceKey(const std::string& key);

    // Local configuration & inventory
    std::string GetConfig(const std::string& key, const std::string& default_val = "");
    bool SetConfig(const std::string& key, const std::string& val);

    // v1.5.0: 复古物资商店钱包与道具局隔离落盘接口
    static constexpr int kMaxWalletCoins = 10000000;
    int GetWalletCoins();
    bool AddWalletCoins(int delta, bool mark_profile_dirty = true);
    bool TrySpendWalletCoins(int cost, int* out_remaining = nullptr);
    bool RecordAssistedRun(const std::string& game_id, int coins);
    void SetProfilePushCallback(std::function<void()> cb);
    void SetWalletChangedCallback(std::function<void(int)> cb);

    // Day 6: 云端异步同步队列 (sync_queue) 接口
    void SetScoreSavedCallback(std::function<void(const std::string&)> cb);
    std::vector<PendingSyncRecord> GetPendingSyncRecords();
    int GetPendingSyncCount();
    bool IsGameSynced(const std::string& game_id);
    bool MarkSynced(const std::string& game_id, int synced_high_score, int synced_play_count);
    bool RecordSyncFailure(const std::string& game_id, const std::string& error_msg);
    int QueueAllStatsForSync();

    // v1.1.0: 每日挑战记录与轨迹幽灵存储接口
    std::string GetGhostExportDirectory() const;
    bool SaveDailyRecord(const std::string& seed_key,
                         const std::string& game_id,
                         int score,
                         uint32_t duration_ms,
                         bool cleared,
                         bool* out_is_new_best = nullptr);
    DailyRecord GetDailyRecord(const std::string& seed_key, const std::string& game_id);

    bool SaveGhostReplayIfBest(const std::string& scope_key,
                               const GhostReplay& replay,
                               bool* out_replaced = nullptr);
    bool LoadGhostReplay(const std::string& scope_key,
                         const std::string& game_id,
                         GhostReplay& out);
    bool HasGhostReplay(const std::string& scope_key, const std::string& game_id);

    bool IsFreeModeGhostEnabled();
    bool SetFreeModeGhostEnabled(bool enabled);

    ~LocalDatabase();

private:
    LocalDatabase();
    LocalDatabase(const LocalDatabase&) = delete;
    LocalDatabase& operator=(const LocalDatabase&) = delete;

    std::string ResolveDefaultDbPath();
    bool InitSchema();
    void MigrateLegacyLeaderboardsLocked();
    void MigrateLegacySnakeMapSizeLocked();
    void EnsureShopWalletInitializedLocked();
    int GetWalletCoinsLocked();
    bool SetWalletCoinsLocked(int coins);
    bool AddWalletCoinsLocked(int delta);
    std::string GenerateDeviceId();
    bool SetNicknameInternalLocked(const std::string& clean_nick);
    bool EnqueueSyncRecordLocked(const std::string& game_id, int high_score, int play_count, int total_coins);
    bool EnqueueParamSyncRecordLocked(const std::string& game_id,
                                      const RunParamKey& params,
                                      const std::string& week_id);
    void RefreshLegacyLeaderboardFromPersonalLocked(const std::string& game_id);

    mutable std::recursive_mutex mutex_;
    sqlite3* db_ = nullptr;
    std::string db_path_;
    std::string device_id_;
    std::function<void(const std::string&)> score_saved_callback_;
    std::function<void()> profile_push_callback_;
    std::function<void(int)> wallet_changed_callback_;
};

} // namespace retro
