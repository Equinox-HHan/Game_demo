#pragma once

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

class LocalDatabase {
public:
    static LocalDatabase& Instance();

    bool Open(const std::string& custom_path = "");
    void Close();
    bool IsOpen() const { return db_ != nullptr; }

    std::string GetDbPath() const { return db_path_; }
    std::string GetDeviceId();

    // Game stats & scores
    int GetHighScore(const std::string& game_id);
    bool SaveScore(const std::string& game_id, int score, int coins = 0);
    GameStats GetGameStats(const std::string& game_id);
    std::vector<GameStats> GetAllGameStats();

    // Local configuration & inventory
    std::string GetConfig(const std::string& key, const std::string& default_val = "");
    bool SetConfig(const std::string& key, const std::string& val);

    ~LocalDatabase();

private:
    LocalDatabase();
    LocalDatabase(const LocalDatabase&) = delete;
    LocalDatabase& operator=(const LocalDatabase&) = delete;

    std::string ResolveDefaultDbPath();
    bool InitSchema();
    std::string GenerateDeviceId();

    sqlite3* db_ = nullptr;
    std::string db_path_;
    std::string device_id_;
};

} // namespace retro
