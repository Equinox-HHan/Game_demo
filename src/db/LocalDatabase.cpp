#include "LocalDatabase.h"
#include "sqlite3.h"

#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace retro {

LocalDatabase& LocalDatabase::Instance() {
    static LocalDatabase instance;
    return instance;
}

LocalDatabase::LocalDatabase() = default;

LocalDatabase::~LocalDatabase() {
    Close();
}

bool LocalDatabase::IsOpen() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_ != nullptr;
}

std::string LocalDatabase::GetDbPath() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_path_;
}

std::string LocalDatabase::ResolveDefaultDbPath() {
#if defined(_WIN32) || defined(_WIN64)
    char local_app_data[MAX_PATH];
    DWORD len = GetEnvironmentVariableA("LOCALAPPDATA", local_app_data, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::filesystem::path dir = std::filesystem::path(local_app_data) / "RetroArcade";
        return (dir / "local_arcade.db").string();
    }
    const char* app_data = std::getenv("APPDATA");
    if (app_data) {
        std::filesystem::path dir = std::filesystem::path(app_data) / "RetroArcade";
        return (dir / "local_arcade.db").string();
    }
    return "./local_arcade.db";
#else
    const char* home = std::getenv("HOME");
    if (home) {
        std::filesystem::path dir = std::filesystem::path(home) / ".local" / "share" / "retro";
        return (dir / "local_arcade.db").string();
    }
    return "./local_arcade.db";
#endif
}

bool LocalDatabase::Open(const std::string& custom_path) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (db_) return true;

    db_path_ = custom_path.empty() ? ResolveDefaultDbPath() : custom_path;

    try {
        std::filesystem::path p(db_path_);
        if (p.has_parent_path()) {
            std::filesystem::create_directories(p.parent_path());
        }
    } catch (const std::exception& e) {
        std::cerr << "[LocalDatabase] Failed to create directories for: " << db_path_
                  << " (" << e.what() << ")" << std::endl;
        return false;
    }

    int rc = sqlite3_open(db_path_.c_str(), &db_);
    if (rc != SQLITE_OK) {
        std::cerr << "[LocalDatabase] Cannot open database: " << sqlite3_errmsg(db_) << std::endl;
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        return false;
    }

    // Enable WAL, busy timeout (for concurrent background sync), and foreign keys
    sqlite3_busy_timeout(db_, 1500);
    sqlite3_exec(db_, "PRAGMA journal_mode = WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(db_, "PRAGMA foreign_keys = ON;", nullptr, nullptr, nullptr);

    if (!InitSchema()) {
        Close();
        return false;
    }

    // Ensure device ID is initialized and user record exists
    GetDeviceId();

    return true;
}

void LocalDatabase::Close() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    device_id_.clear();
}

bool LocalDatabase::InitSchema() {
    if (!db_) return false;

    const char* schema = R"(
        -- 1. Users table
        CREATE TABLE IF NOT EXISTS users (
            device_id       TEXT PRIMARY KEY,
            nickname        TEXT NOT NULL DEFAULT 'RetroGeek',
            created_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            last_active_at  DATETIME DEFAULT CURRENT_TIMESTAMP
        );

        -- 2. Leaderboards table
        CREATE TABLE IF NOT EXISTS leaderboards (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            game_id         TEXT NOT NULL,
            device_id       TEXT NOT NULL,
            high_score      INTEGER NOT NULL DEFAULT 0,
            play_count      INTEGER NOT NULL DEFAULT 1,
            total_coins     INTEGER NOT NULL DEFAULT 0,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            FOREIGN KEY(device_id) REFERENCES users(device_id),
            UNIQUE(game_id, device_id)
        );

        -- 3. Local inventory & config
        CREATE TABLE IF NOT EXISTS local_inventory (
            item_key        TEXT PRIMARY KEY,
            item_value      TEXT NOT NULL,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP
        );

        -- 4. Local-only cloud sync outbox (Day 6)
        CREATE TABLE IF NOT EXISTS sync_queue (
            game_id         TEXT PRIMARY KEY,
            high_score      INTEGER NOT NULL DEFAULT 0,
            play_count      INTEGER NOT NULL DEFAULT 0,
            total_coins     INTEGER NOT NULL DEFAULT 0,
            synced          INTEGER NOT NULL DEFAULT 0,
            retry_count     INTEGER NOT NULL DEFAULT 0,
            last_error      TEXT NOT NULL DEFAULT '',
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP
        );

        -- Index for fast ranking lookup
        CREATE INDEX IF NOT EXISTS idx_game_rank ON leaderboards(game_id, high_score DESC);
    )";

    char* err_msg = nullptr;
    int rc = sqlite3_exec(db_, schema, nullptr, nullptr, &err_msg);
    if (rc != SQLITE_OK) {
        std::cerr << "[LocalDatabase] Schema creation failed: "
                  << (err_msg ? err_msg : "unknown error") << std::endl;
        sqlite3_free(err_msg);
        return false;
    }

    return true;
}

std::string LocalDatabase::GenerateDeviceId() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<uint64_t> dist;

    uint64_t part1 = dist(gen);
    uint64_t part2 = dist(gen);

    std::ostringstream oss;
    oss << "retro-"
        << std::hex << std::setw(16) << std::setfill('0') << part1
        << std::setw(16) << std::setfill('0') << part2;
    return oss.str();
}

std::string LocalDatabase::GetDeviceId() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!device_id_.empty()) return device_id_;
    if (!db_) return "";

    std::string existing = GetConfig("device_id", "");
    if (!existing.empty()) {
        device_id_ = existing;
    } else {
        device_id_ = GenerateDeviceId();
        SetConfig("device_id", device_id_);
    }

    // Ensure user row exists
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "INSERT OR IGNORE INTO users (device_id, nickname) VALUES (?, 'RetroGeek');";
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, device_id_.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    return device_id_;
}

std::string LocalDatabase::GetNickname() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return "RetroGeek";

    std::string dev_id = GetDeviceId();
    const char* sql = "SELECT nickname FROM users WHERE device_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    std::string nick = "RetroGeek";

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, dev_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* text = sqlite3_column_text(stmt, 0);
            if (text && text[0] != '\0') nick = reinterpret_cast<const char*>(text);
        }
        sqlite3_finalize(stmt);
    }
    return nick;
}

bool LocalDatabase::SetNickname(const std::string& nickname) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    std::string clean = nickname;
    while (!clean.empty() && (clean.front() == ' ' || clean.front() == '\t')) clean.erase(clean.begin());
    while (!clean.empty() && (clean.back() == ' ' || clean.back() == '\t')) clean.pop_back();
    if (clean.empty()) clean = "RetroGeek";
    if (clean.size() > 24) clean.resize(24);

    std::string dev_id = GetDeviceId();
    const char* sql = "UPDATE users SET nickname = ?, last_active_at = CURRENT_TIMESTAMP WHERE device_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    bool ok = false;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, clean.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }

    if (ok) {
        SetConfig("nickname", clean);
    }
    return ok;
}

int LocalDatabase::GetHighScore(const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;

    std::string dev_id = GetDeviceId();
    const char* sql = "SELECT high_score FROM leaderboards WHERE game_id = ? AND device_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    int high_score = 0;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);

        if (sqlite3_step(stmt) == SQLITE_ROW) {
            high_score = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }

    return high_score;
}

bool LocalDatabase::EnqueueSyncRecordLocked(const std::string& game_id, int high_score, int play_count, int total_coins) {
    if (!db_) return false;

    const char* sql = R"(
        INSERT INTO sync_queue (game_id, high_score, play_count, total_coins, synced, retry_count, last_error, updated_at)
        VALUES (?, ?, ?, ?, 0, 0, '', CURRENT_TIMESTAMP)
        ON CONFLICT(game_id) DO UPDATE SET
            high_score  = MAX(sync_queue.high_score, excluded.high_score),
            play_count  = MAX(sync_queue.play_count, excluded.play_count),
            total_coins = MAX(sync_queue.total_coins, excluded.total_coins),
            synced      = 0,
            updated_at  = CURRENT_TIMESTAMP;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, high_score);
        sqlite3_bind_int(stmt, 3, play_count);
        sqlite3_bind_int(stmt, 4, total_coins);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

bool LocalDatabase::SaveScore(const std::string& game_id, int score, int coins) {
    std::function<void(const std::string&)> cb_copy;
    bool success = false;

    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (!db_) return false;

        std::string dev_id = GetDeviceId();

        // UPSERT style logic
        const char* sql = R"(
            INSERT INTO leaderboards (game_id, device_id, high_score, play_count, total_coins, updated_at)
            VALUES (?, ?, ?, 1, ?, CURRENT_TIMESTAMP)
            ON CONFLICT(game_id, device_id) DO UPDATE SET
                high_score = MAX(leaderboards.high_score, excluded.high_score),
                play_count = leaderboards.play_count + 1,
                total_coins = leaderboards.total_coins + excluded.total_coins,
                updated_at = CURRENT_TIMESTAMP;
        )";

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 3, score);
            sqlite3_bind_int(stmt, 4, coins);

            if (sqlite3_step(stmt) == SQLITE_DONE) {
                success = true;
            }
            sqlite3_finalize(stmt);
        }

        if (success) {
            GameStats agg = GetGameStats(game_id);
            EnqueueSyncRecordLocked(game_id, agg.high_score, agg.play_count, agg.total_coins);
            cb_copy = score_saved_callback_;
        }
    }

    // Invoke asynchronous cloud sync notification outside database mutex
    if (success && cb_copy) {
        cb_copy(game_id);
    }

    return success;
}

GameStats LocalDatabase::GetGameStats(const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GameStats stats;
    stats.game_id = game_id;
    if (!db_) return stats;

    std::string dev_id = GetDeviceId();
    const char* sql = "SELECT high_score, play_count, total_coins, updated_at FROM leaderboards WHERE game_id = ? AND device_id = ?;";
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);

        if (sqlite3_step(stmt) == SQLITE_ROW) {
            stats.high_score = sqlite3_column_int(stmt, 0);
            stats.play_count = sqlite3_column_int(stmt, 1);
            stats.total_coins = sqlite3_column_int(stmt, 2);
            const unsigned char* date_str = sqlite3_column_text(stmt, 3);
            if (date_str) stats.updated_at = reinterpret_cast<const char*>(date_str);
        }
        sqlite3_finalize(stmt);
    }

    return stats;
}

std::vector<GameStats> LocalDatabase::GetAllGameStats() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<GameStats> list;
    if (!db_) return list;

    std::string dev_id = GetDeviceId();
    const char* sql = "SELECT game_id, high_score, play_count, total_coins, updated_at FROM leaderboards WHERE device_id = ? ORDER BY high_score DESC;";
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, dev_id.c_str(), -1, SQLITE_TRANSIENT);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            GameStats s;
            const unsigned char* gid = sqlite3_column_text(stmt, 0);
            if (gid) s.game_id = reinterpret_cast<const char*>(gid);
            s.high_score = sqlite3_column_int(stmt, 1);
            s.play_count = sqlite3_column_int(stmt, 2);
            s.total_coins = sqlite3_column_int(stmt, 3);
            const unsigned char* dt = sqlite3_column_text(stmt, 4);
            if (dt) s.updated_at = reinterpret_cast<const char*>(dt);

            list.push_back(s);
        }
        sqlite3_finalize(stmt);
    }

    return list;
}

std::string LocalDatabase::GetConfig(const std::string& key, const std::string& default_val) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return default_val;

    const char* sql = "SELECT item_value FROM local_inventory WHERE item_key = ?;";
    sqlite3_stmt* stmt = nullptr;
    std::string val = default_val;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* text = sqlite3_column_text(stmt, 0);
            if (text) val = reinterpret_cast<const char*>(text);
        }
        sqlite3_finalize(stmt);
    }

    return val;
}

bool LocalDatabase::SetConfig(const std::string& key, const std::string& val) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = R"(
        INSERT INTO local_inventory (item_key, item_value, updated_at)
        VALUES (?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(item_key) DO UPDATE SET
            item_value = excluded.item_value,
            updated_at = CURRENT_TIMESTAMP;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool success = false;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, val.c_str(), -1, SQLITE_TRANSIENT);

        if (sqlite3_step(stmt) == SQLITE_DONE) {
            success = true;
        }
        sqlite3_finalize(stmt);
    }

    return success;
}

void LocalDatabase::SetScoreSavedCallback(std::function<void(const std::string&)> cb) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    score_saved_callback_ = std::move(cb);
}

std::vector<PendingSyncRecord> LocalDatabase::GetPendingSyncRecords() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<PendingSyncRecord> list;
    if (!db_) return list;

    std::string dev_id = GetDeviceId();
    std::string nick = GetNickname();

    const char* sql = R"(
        SELECT game_id, high_score, play_count, total_coins, retry_count, last_error, updated_at
        FROM sync_queue
        WHERE synced = 0
        ORDER BY updated_at ASC;
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            PendingSyncRecord rec;
            const unsigned char* gid = sqlite3_column_text(stmt, 0);
            if (gid) rec.game_id = reinterpret_cast<const char*>(gid);
            rec.device_id = dev_id;
            rec.nickname = nick;
            rec.high_score = sqlite3_column_int(stmt, 1);
            rec.play_count = sqlite3_column_int(stmt, 2);
            rec.total_coins = sqlite3_column_int(stmt, 3);
            rec.retry_count = sqlite3_column_int(stmt, 4);
            const unsigned char* err = sqlite3_column_text(stmt, 5);
            if (err) rec.last_error = reinterpret_cast<const char*>(err);
            const unsigned char* upd = sqlite3_column_text(stmt, 6);
            if (upd) rec.updated_at = reinterpret_cast<const char*>(upd);
            list.push_back(std::move(rec));
        }
        sqlite3_finalize(stmt);
    }

    return list;
}

int LocalDatabase::GetPendingSyncCount() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;

    const char* sql = "SELECT COUNT(*) FROM sync_queue WHERE synced = 0;";
    sqlite3_stmt* stmt = nullptr;
    int count = 0;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            count = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return count;
}

bool LocalDatabase::IsGameSynced(const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = "SELECT synced FROM sync_queue WHERE game_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    bool synced = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            synced = (sqlite3_column_int(stmt, 0) == 1);
        }
        sqlite3_finalize(stmt);
    }
    return synced;
}

bool LocalDatabase::MarkSynced(const std::string& game_id, int synced_high_score, int synced_play_count) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    // 仅当期间没有更新更高的成绩或更多局数时才置 synced = 1，防止并发丢失新分数
    const char* sql = R"(
        UPDATE sync_queue
        SET synced = CASE
                WHEN high_score <= ? AND play_count <= ? THEN 1
                ELSE 0
            END,
            retry_count = CASE
                WHEN high_score <= ? AND play_count <= ? THEN 0
                ELSE retry_count
            END,
            last_error = '',
            updated_at = CURRENT_TIMESTAMP
        WHERE game_id = ?;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, synced_high_score);
        sqlite3_bind_int(stmt, 2, synced_play_count);
        sqlite3_bind_int(stmt, 3, synced_high_score);
        sqlite3_bind_int(stmt, 4, synced_play_count);
        sqlite3_bind_text(stmt, 5, game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

bool LocalDatabase::RecordSyncFailure(const std::string& game_id, const std::string& error_msg) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    const char* sql = R"(
        UPDATE sync_queue
        SET synced = 0,
            retry_count = retry_count + 1,
            last_error = ?,
            updated_at = CURRENT_TIMESTAMP
        WHERE game_id = ?;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, error_msg.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

int LocalDatabase::QueueAllStatsForSync() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;

    auto all_stats = GetAllGameStats();
    int queued = 0;
    for (const auto& s : all_stats) {
        if (EnqueueSyncRecordLocked(s.game_id, s.high_score, s.play_count, s.total_coins)) {
            queued++;
        }
    }
    return queued;
}

} // namespace retro
