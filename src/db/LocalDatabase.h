#pragma once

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

    // 玩家昵称管理 (用于云端排行榜展示)
    std::string GetNickname();
    bool SetNickname(const std::string& nickname);

    // Game stats & scores
    int GetHighScore(const std::string& game_id);
    bool SaveScore(const std::string& game_id, int score, int coins = 0);
    GameStats GetGameStats(const std::string& game_id);
    std::vector<GameStats> GetAllGameStats();

    // Local configuration & inventory
    std::string GetConfig(const std::string& key, const std::string& default_val = "");
    bool SetConfig(const std::string& key, const std::string& val);

    // Day 6: 云端异步同步队列 (sync_queue) 接口
    void SetScoreSavedCallback(std::function<void(const std::string&)> cb);
    std::vector<PendingSyncRecord> GetPendingSyncRecords();
    int GetPendingSyncCount();
    bool IsGameSynced(const std::string& game_id);
    bool MarkSynced(const std::string& game_id, int synced_high_score, int synced_play_count);
    bool RecordSyncFailure(const std::string& game_id, const std::string& error_msg);
    int QueueAllStatsForSync();

    ~LocalDatabase();

private:
    LocalDatabase();
    LocalDatabase(const LocalDatabase&) = delete;
    LocalDatabase& operator=(const LocalDatabase&) = delete;

    std::string ResolveDefaultDbPath();
    bool InitSchema();
    std::string GenerateDeviceId();
    bool EnqueueSyncRecordLocked(const std::string& game_id, int high_score, int play_count, int total_coins);

    mutable std::recursive_mutex mutex_;
    sqlite3* db_ = nullptr;
    std::string db_path_;
    std::string device_id_;
    std::function<void(const std::string&)> score_saved_callback_;
};

} // namespace retro
