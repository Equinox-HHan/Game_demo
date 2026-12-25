#include "LocalDatabase.h"
#include "sqlite3.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace retro {

std::string GenerateSyncCode() {
    uint8_t rnd[8] = {};
    bool csprng_ok = false;

#if defined(_WIN32) || defined(_WIN64)
    using BCryptGenRandomFn = long(__stdcall*)(void*, unsigned char*, unsigned long, unsigned long);
    static HMODULE bcrypt_mod = LoadLibraryA("bcrypt.dll");
    static BCryptGenRandomFn gen_fn = bcrypt_mod
        ? reinterpret_cast<BCryptGenRandomFn>(GetProcAddress(bcrypt_mod, "BCryptGenRandom"))
        : nullptr;
    if (gen_fn && gen_fn(nullptr, rnd, static_cast<unsigned long>(sizeof(rnd)), 0x00000002UL) == 0) {
        csprng_ok = true;
    }
#else
    std::ifstream urandom("/dev/urandom", std::ios::binary);
    if (urandom.read(reinterpret_cast<char*>(rnd), static_cast<std::streamsize>(sizeof(rnd)))) {
        csprng_ok = true;
    }
#endif

    if (!csprng_ok) {
        std::random_device rd;
        auto now_ns = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        uint64_t seed = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()) ^
                        static_cast<uint64_t>(now_ns);
        std::mt19937_64 gen(seed);
        uint64_t v = gen();
        for (size_t i = 0; i < 8; ++i) {
            rnd[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
        }
    }

    std::string code = "RETRO-XXXX-XXXX";
    const int positions[8] = {6, 7, 8, 9, 11, 12, 13, 14};
    for (int i = 0; i < 8; ++i) {
        code[static_cast<size_t>(positions[i])] = kSyncCodeAlphabet[rnd[i] & 31u];
    }
    return code;
}

namespace {

std::string EscapeJsonStr(const std::string& input) {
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

void SkipJsonWs(const std::string& s, size_t& pos) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
}

bool ParseJsonStrToken(const std::string& s, size_t& pos, std::string& out) {
    SkipJsonWs(s, pos);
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
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

void SkipJsonValue(const std::string& s, size_t& pos) {
    SkipJsonWs(s, pos);
    if (pos >= s.size()) return;
    if (s[pos] == '"') {
        std::string dummy;
        ParseJsonStrToken(s, pos, dummy);
        return;
    }
    if (s[pos] == '{' || s[pos] == '[') {
        char open_ch = s[pos];
        char close_ch = (open_ch == '{') ? '}' : ']';
        int depth = 0;
        bool in_str = false;
        bool esc = false;
        while (pos < s.size()) {
            char c = s[pos++];
            if (in_str) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') in_str = false;
                continue;
            }
            if (c == '"') in_str = true;
            else if (c == open_ch) ++depth;
            else if (c == close_ch) {
                --depth;
                if (depth <= 0) break;
            }
        }
        return;
    }
    while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && !std::isspace(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
}

bool ParseFlatJsonStringMap(const std::string& json, std::map<std::string, std::string>& out) {
    out.clear();
    size_t pos = 0;
    SkipJsonWs(json, pos);
    if (pos >= json.size() || json[pos] != '{') return false;
    ++pos;
    SkipJsonWs(json, pos);
    if (pos < json.size() && json[pos] == '}') return true;

    int safety = 0;
    while (pos < json.size() && safety < 512) {
        ++safety;
        std::string key;
        if (!ParseJsonStrToken(json, pos, key)) return false;
        SkipJsonWs(json, pos);
        if (pos >= json.size() || json[pos] != ':') return false;
        ++pos;
        SkipJsonWs(json, pos);
        if (pos < json.size() && json[pos] == '"') {
            std::string val;
            if (!ParseJsonStrToken(json, pos, val)) return false;
            out[key] = val;
        } else {
            SkipJsonValue(json, pos);
        }
        SkipJsonWs(json, pos);
        if (pos < json.size() && json[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < json.size() && json[pos] == '}') {
            return true;
        }
        return false;
    }
    return false;
}

int64_t ParseInt64Safe(const std::string& s, int64_t fallback = 0) {
    if (s.empty()) return fallback;
    char* endptr = nullptr;
    long long v = std::strtoll(s.c_str(), &endptr, 10);
    if (endptr == s.c_str() || *endptr != '\0') return fallback;
    return static_cast<int64_t>(v);
}

} // namespace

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

    // Ensure device ID and sync code are initialized and user record exists
    GetDeviceId();
    GetSyncCode();

    int init_wallet = GetWalletCoinsLocked();
    auto wallet_cb = wallet_changed_callback_;
    if (wallet_cb) {
        wallet_cb(init_wallet);
    }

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

        -- 5. Daily & custom seed records (v1.1.0 additive)
        CREATE TABLE IF NOT EXISTS daily_records (
            seed_key        TEXT NOT NULL,
            game_id         TEXT NOT NULL,
            high_score      INTEGER NOT NULL DEFAULT 0,
            best_time_ms    INTEGER NOT NULL DEFAULT 0,
            cleared         INTEGER NOT NULL DEFAULT 0,
            play_count      INTEGER NOT NULL DEFAULT 1,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            PRIMARY KEY (seed_key, game_id)
        );

        -- 6. Trajectory ghost replays (v1.1.0 additive)
        CREATE TABLE IF NOT EXISTS ghost_replays (
            scope_key       TEXT NOT NULL,
            game_id         TEXT NOT NULL,
            player_name     TEXT NOT NULL DEFAULT 'RetroGeek',
            final_score     INTEGER NOT NULL DEFAULT 0,
            duration_ms     INTEGER NOT NULL DEFAULT 0,
            cleared         INTEGER NOT NULL DEFAULT 0,
            blob            BLOB NOT NULL,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            PRIMARY KEY (scope_key, game_id)
        );

        -- 7. Personal records per (game_id, map_size, speed_tier, accel_bps) (v1.3.0 additive)
        CREATE TABLE IF NOT EXISTS personal_records (
            game_id         TEXT NOT NULL,
            map_size        TEXT NOT NULL DEFAULT 'default',
            speed_tier      TEXT NOT NULL DEFAULT 'medium',
            accel_bps       INTEGER NOT NULL DEFAULT 100,
            high_score      INTEGER NOT NULL DEFAULT 0,
            play_count      INTEGER NOT NULL DEFAULT 0,
            total_coins     INTEGER NOT NULL DEFAULT 0,
            best_cleared    INTEGER NOT NULL DEFAULT 0,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            PRIMARY KEY (game_id, map_size, speed_tier, accel_bps)
        );

        -- 8. Weekly seasonal records (UTC+8 ISO week_id) (v1.3.0 additive)
        CREATE TABLE IF NOT EXISTS weekly_records (
            week_id         TEXT NOT NULL,
            game_id         TEXT NOT NULL,
            map_size        TEXT NOT NULL DEFAULT 'default',
            speed_tier      TEXT NOT NULL DEFAULT 'medium',
            accel_bps       INTEGER NOT NULL DEFAULT 100,
            high_score      INTEGER NOT NULL DEFAULT 0,
            play_count      INTEGER NOT NULL DEFAULT 0,
            total_coins     INTEGER NOT NULL DEFAULT 0,
            best_cleared    INTEGER NOT NULL DEFAULT 0,
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            PRIMARY KEY (week_id, game_id, map_size, speed_tier, accel_bps)
        );

        -- 9. Parameter-aware cloud sync outbox (v1.3.0 additive)
        CREATE TABLE IF NOT EXISTS record_sync_queue (
            game_id         TEXT NOT NULL,
            map_size        TEXT NOT NULL DEFAULT 'default',
            speed_tier      TEXT NOT NULL DEFAULT 'medium',
            accel_bps       INTEGER NOT NULL DEFAULT 100,
            week_id         TEXT NOT NULL DEFAULT '',
            synced          INTEGER NOT NULL DEFAULT 0,
            retry_count     INTEGER NOT NULL DEFAULT 0,
            last_error      TEXT NOT NULL DEFAULT '',
            updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
            PRIMARY KEY (game_id, map_size, speed_tier, accel_bps)
        );

        -- Indexes for fast ranking lookup
        CREATE INDEX IF NOT EXISTS idx_game_rank ON leaderboards(game_id, high_score DESC);
        CREATE INDEX IF NOT EXISTS idx_local_personal_game ON personal_records(game_id, high_score DESC);
        CREATE INDEX IF NOT EXISTS idx_local_weekly_game ON weekly_records(week_id, game_id, high_score DESC);
    )";

    char* err_msg = nullptr;
    int rc = sqlite3_exec(db_, schema, nullptr, nullptr, &err_msg);
    if (rc != SQLITE_OK) {
        std::cerr << "[LocalDatabase] Schema creation failed: "
                  << (err_msg ? err_msg : "unknown error") << std::endl;
        sqlite3_free(err_msg);
        return false;
    }

    MigrateLegacyLeaderboardsLocked();
    MigrateLegacySnakeMapSizeLocked();
    EnsureShopWalletInitializedLocked();
    return true;
}

void LocalDatabase::MigrateLegacyLeaderboardsLocked() {
    if (!db_) return;

    int existing_count = 0;
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM personal_records;", -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                existing_count = sqlite3_column_int(stmt, 0);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (existing_count > 0) return;

    struct LegacyRow {
        std::string game_id;
        int high_score = 0;
        int play_count = 0;
        int total_coins = 0;
    };
    std::vector<LegacyRow> legacy_rows;
    {
        const char* sql = R"(
            SELECT game_id, MAX(high_score), MAX(play_count), MAX(total_coins)
            FROM leaderboards
            GROUP BY game_id;
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const unsigned char* gid = sqlite3_column_text(stmt, 0);
                if (!gid || gid[0] == '\0') continue;
                LegacyRow row;
                row.game_id = reinterpret_cast<const char*>(gid);
                row.high_score = sqlite3_column_int(stmt, 1);
                row.play_count = sqlite3_column_int(stmt, 2);
                row.total_coins = sqlite3_column_int(stmt, 3);
                legacy_rows.push_back(std::move(row));
            }
            sqlite3_finalize(stmt);
        }
    }

    const char* ins_sql = R"(
        INSERT OR IGNORE INTO personal_records
            (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, 0, CURRENT_TIMESTAMP);
    )";
    for (const auto& row : legacy_rows) {
        RunParamKey std_key = StandardParamKeyForGame(row.game_id);
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, ins_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, row.game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, std_key.map_size.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, std_key.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 4, std_key.accel_bps);
            sqlite3_bind_int(stmt, 5, row.high_score);
            sqlite3_bind_int(stmt, 6, row.play_count);
            sqlite3_bind_int(stmt, 7, row.total_coins);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }

    // Also migrate any unsynced legacy sync_queue entries so upgrading users don't get stuck pending
    std::vector<std::string> pending_legacy_games;
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "SELECT game_id FROM sync_queue WHERE synced = 0;", -1, &stmt, nullptr) == SQLITE_OK) {
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                const unsigned char* gid = sqlite3_column_text(stmt, 0);
                if (gid && gid[0] != '\0') {
                    pending_legacy_games.emplace_back(reinterpret_cast<const char*>(gid));
                }
            }
            sqlite3_finalize(stmt);
        }
    }
    for (const auto& gid : pending_legacy_games) {
        if (IsValidGameId(gid)) {
            EnqueueParamSyncRecordLocked(gid, StandardParamKeyForGame(gid), "NONE");
        }
    }
}

void LocalDatabase::MigrateLegacySnakeMapSizeLocked() {
    if (!db_) return;

    // v1.4.1: 将早期版本写入的 snake (map_size='default') 战绩平滑迁移至标准中地图 ('medium')，取 MAX 防丢分且完全幂等
    int legacy_cnt = 0;
    {
        const char* check_sql = R"(
            SELECT (SELECT COUNT(*) FROM personal_records WHERE game_id = 'snake' AND map_size = 'default')
                 + (SELECT COUNT(*) FROM weekly_records WHERE game_id = 'snake' AND map_size = 'default')
                 + (SELECT COUNT(*) FROM record_sync_queue WHERE game_id = 'snake' AND map_size = 'default');
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, check_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                legacy_cnt = sqlite3_column_int(stmt, 0);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (legacy_cnt <= 0) return;

    const char* migrate_sql = R"(
        BEGIN IMMEDIATE;

        INSERT INTO personal_records
            (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
        SELECT game_id, 'medium', speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at
        FROM personal_records
        WHERE game_id = 'snake' AND map_size = 'default'
        ON CONFLICT(game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            high_score   = MAX(personal_records.high_score, excluded.high_score),
            play_count   = MAX(personal_records.play_count, excluded.play_count),
            total_coins  = MAX(personal_records.total_coins, excluded.total_coins),
            best_cleared = MAX(personal_records.best_cleared, excluded.best_cleared),
            updated_at   = CASE
                             WHEN excluded.high_score > personal_records.high_score
                             THEN excluded.updated_at
                             ELSE personal_records.updated_at
                           END;
        DELETE FROM personal_records WHERE game_id = 'snake' AND map_size = 'default';

        INSERT INTO weekly_records
            (week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
        SELECT week_id, game_id, 'medium', speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at
        FROM weekly_records
        WHERE game_id = 'snake' AND map_size = 'default'
        ON CONFLICT(week_id, game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            high_score   = MAX(weekly_records.high_score, excluded.high_score),
            play_count   = MAX(weekly_records.play_count, excluded.play_count),
            total_coins  = MAX(weekly_records.total_coins, excluded.total_coins),
            best_cleared = MAX(weekly_records.best_cleared, excluded.best_cleared),
            updated_at   = CASE
                             WHEN excluded.high_score > weekly_records.high_score
                             THEN excluded.updated_at
                             ELSE weekly_records.updated_at
                           END;
        DELETE FROM weekly_records WHERE game_id = 'snake' AND map_size = 'default';

        INSERT INTO record_sync_queue
            (game_id, map_size, speed_tier, accel_bps, week_id, synced, retry_count, last_error, updated_at)
        SELECT game_id, 'medium', speed_tier, accel_bps, week_id, synced, retry_count, last_error, updated_at
        FROM record_sync_queue
        WHERE game_id = 'snake' AND map_size = 'default'
        ON CONFLICT(game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            week_id = CASE
                WHEN excluded.week_id != '' AND excluded.week_id != 'NONE' THEN excluded.week_id
                ELSE record_sync_queue.week_id
            END,
            synced = MIN(record_sync_queue.synced, excluded.synced),
            updated_at = CURRENT_TIMESTAMP;
        DELETE FROM record_sync_queue WHERE game_id = 'snake' AND map_size = 'default';

        COMMIT;
    )";

    char* err_msg = nullptr;
    if (sqlite3_exec(db_, migrate_sql, nullptr, nullptr, &err_msg) != SQLITE_OK) {
        std::cerr << "[LocalDatabase] Snake map_size migration failed: "
                  << (err_msg ? err_msg : "unknown error") << std::endl;
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        if (err_msg) sqlite3_free(err_msg);
    }
}

void LocalDatabase::EnsureShopWalletInitializedLocked() {
    if (!db_) return;
    if (GetConfig("shop.wallet_init", "") == "1") return;

    int64_t lifetime_coins = 0;
    const char* sql = "SELECT COALESCE(SUM(total_coins), 0) FROM personal_records;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            lifetime_coins = sqlite3_column_int64(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }

    int clamped = static_cast<int>(std::clamp<int64_t>(lifetime_coins, 0, kMaxWalletCoins));
    SetConfig("shop.wallet_coins", std::to_string(clamped));
    SetConfig("shop.wallet_init", "1");
    // 重要边界：首次自动继承不调用 MarkProfileDirty()，避免新设备 0 币覆盖云端已有档案
}

int LocalDatabase::GetWalletCoinsLocked() {
    if (!db_) return 0;
    EnsureShopWalletInitializedLocked();
    int64_t v = ParseInt64Safe(GetConfig("shop.wallet_coins", "0"), 0);
    return static_cast<int>(std::clamp<int64_t>(v, 0, kMaxWalletCoins));
}

bool LocalDatabase::SetWalletCoinsLocked(int coins) {
    if (!db_) return false;
    int clamped = std::clamp(coins, 0, kMaxWalletCoins);
    bool ok = SetConfig("shop.wallet_coins", std::to_string(clamped));
    if (ok) {
        SetConfig("shop.wallet_init", "1");
    }
    return ok;
}

bool LocalDatabase::AddWalletCoinsLocked(int delta) {
    if (!db_ || delta <= 0) return false;
    int cur = GetWalletCoinsLocked();
    int64_t next = static_cast<int64_t>(cur) + delta;
    return SetWalletCoinsLocked(static_cast<int>(std::clamp<int64_t>(next, 0, kMaxWalletCoins)));
}

int LocalDatabase::GetWalletCoins() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return GetWalletCoinsLocked();
}

bool LocalDatabase::AddWalletCoins(int delta, bool mark_profile_dirty) {
    std::function<void(int)> wallet_cb;
    int new_wallet = 0;
    bool ok = false;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (!db_ || delta <= 0) return false;
        ok = AddWalletCoinsLocked(delta);
        if (ok) {
            if (mark_profile_dirty) {
                MarkProfileDirty();
            }
            new_wallet = GetWalletCoinsLocked();
            wallet_cb = wallet_changed_callback_;
        }
    }
    if (ok && wallet_cb) {
        wallet_cb(new_wallet);
    }
    return ok;
}

bool LocalDatabase::TrySpendWalletCoins(int cost, int* out_remaining) {
    std::function<void(int)> wallet_cb;
    int new_wallet = 0;
    bool ok = false;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (!db_ || cost < 0) {
            if (out_remaining) *out_remaining = 0;
            return false;
        }
        int cur = GetWalletCoinsLocked();
        if (cur < cost) {
            if (out_remaining) *out_remaining = cur;
            return false;
        }
        new_wallet = cur - cost;
        ok = SetWalletCoinsLocked(new_wallet);
        if (ok) {
            MarkProfileDirty();
            if (out_remaining) *out_remaining = new_wallet;
            wallet_cb = wallet_changed_callback_;
        } else if (out_remaining) {
            *out_remaining = cur;
        }
    }
    if (ok && wallet_cb) {
        wallet_cb(new_wallet);
    }
    return ok;
}

bool LocalDatabase::RecordAssistedRun(const std::string& game_id, int coins) {
    std::function<void(int)> wallet_cb;
    std::function<void()> push_cb;
    int new_wallet = 0;
    bool added = false;
    bool should_push_profile = false;
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (!db_ || game_id.empty()) return false;
        int safe_coins = std::max(0, coins);
        if (safe_coins > 0) {
            added = AddWalletCoinsLocked(safe_coins);
            if (added) {
                MarkProfileDirty();
                new_wallet = GetWalletCoinsLocked();
                wallet_cb = wallet_changed_callback_;
            }
        }
        should_push_profile = added || IsProfileDirty();
        if (should_push_profile) {
            push_cb = profile_push_callback_;
        }
    }
    if (added && wallet_cb) {
        wallet_cb(new_wallet);
    }
    if (should_push_profile && push_cb) {
        push_cb();
    }
    return true;
}

void LocalDatabase::SetProfilePushCallback(std::function<void()> cb) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    profile_push_callback_ = std::move(cb);
}

void LocalDatabase::SetWalletChangedCallback(std::function<void(int)> cb) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    wallet_changed_callback_ = std::move(cb);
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

bool LocalDatabase::SetNicknameInternalLocked(const std::string& clean_nick) {
    if (!db_) return false;
    std::string dev_id = GetDeviceId();
    const char* sql = "UPDATE users SET nickname = ?, last_active_at = CURRENT_TIMESTAMP WHERE device_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    bool ok = false;

    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, clean_nick.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }

    if (ok) {
        SetConfig("nickname", clean_nick);
    }
    return ok;
}

bool LocalDatabase::SetNickname(const std::string& nickname) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;

    std::string clean = SanitizeNicknameUtf8(nickname);
    return SetNicknameInternalLocked(clean);
}

std::string LocalDatabase::GetSyncCode() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return "";
    std::string code = NormalizeSyncCode(GetConfig("sync_code", ""));
    if (!IsValidSyncCode(code)) {
        code = GenerateSyncCode();
        SetConfig("sync_code", code);
    }
    return code;
}

bool LocalDatabase::SetSyncCode(const std::string& code) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    std::string normalized = NormalizeSyncCode(code);
    if (!IsValidSyncCode(normalized)) return false;
    return SetConfig("sync_code", normalized);
}

std::string LocalDatabase::GetPublicId() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return "";
    std::string pid = GetConfig("public_id", "");
    if (!pid.empty()) return pid;
    return DeriveFallbackPublicId(GetDeviceId());
}

bool LocalDatabase::SetPublicId(const std::string& public_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    std::string cleaned;
    for (unsigned char c : public_id) {
        if (std::isalnum(c)) cleaned.push_back(static_cast<char>(std::toupper(c)));
    }
    if (cleaned.empty()) return false;
    if (cleaned.size() > 16) cleaned.resize(16);
    return SetConfig("public_id", cleaned);
}

int64_t LocalDatabase::GetProfileUpdatedAt() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;
    return ParseInt64Safe(GetConfig("profile_updated_at", "0"), 0);
}

bool LocalDatabase::SetProfileUpdatedAt(int64_t unix_ts) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    if (unix_ts < 0) unix_ts = 0;
    return SetConfig("profile_updated_at", std::to_string(unix_ts));
}

void LocalDatabase::MarkProfileDirty(int64_t explicit_ts) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return;
    int64_t ts = explicit_ts > 0 ? explicit_ts : static_cast<int64_t>(std::time(nullptr));
    int64_t prev = GetProfileUpdatedAt();
    if (explicit_ts <= 0 && ts <= prev) {
        ts = prev + 1; // Strictly monotonic so same-second edits or clock skew still win LWW
    }
    SetConfig("profile_updated_at", std::to_string(ts));
    SetConfig("profile_dirty", "1");
}

bool LocalDatabase::IsProfileDirty() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    return GetConfig("profile_dirty", "0") == "1";
}

void LocalDatabase::ClearProfileDirty(int64_t synced_ts) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return;
    int64_t current_ts = GetProfileUpdatedAt();
    if (synced_ts >= current_ts) {
        SetConfig("profile_dirty", "0");
    }
}

int64_t LocalDatabase::GetLastSyncAt() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;
    return ParseInt64Safe(GetConfig("last_sync_at", "0"), 0);
}

void LocalDatabase::SetLastSyncAt(int64_t unix_ts) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return;
    if (unix_ts < 0) unix_ts = 0;
    SetConfig("last_sync_at", std::to_string(unix_ts));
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

bool LocalDatabase::EnqueueParamSyncRecordLocked(const std::string& game_id,
                                                 const RunParamKey& params,
                                                 const std::string& week_id) {
    if (!db_) return false;
    RunParamKey norm = NormalizeParamKey(game_id, params);

    const char* sql = R"(
        INSERT INTO record_sync_queue
            (game_id, map_size, speed_tier, accel_bps, week_id, synced, retry_count, last_error, updated_at)
        VALUES (?, ?, ?, ?, ?, 0, 0, '', CURRENT_TIMESTAMP)
        ON CONFLICT(game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            week_id = CASE
                WHEN excluded.week_id != '' AND excluded.week_id != 'NONE' THEN excluded.week_id
                ELSE record_sync_queue.week_id
            END,
            synced = 0,
            updated_at = CURRENT_TIMESTAMP;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, norm.accel_bps);
        sqlite3_bind_text(stmt, 5, week_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

void LocalDatabase::RefreshLegacyLeaderboardFromPersonalLocked(const std::string& game_id) {
    if (!db_ || game_id.empty()) return;
    std::string dev_id = GetDeviceId();

    int max_score = 0;
    int sum_plays = 0;
    int sum_coins = 0;
    {
        const char* agg_sql = R"(
            SELECT COALESCE(MAX(high_score), 0),
                   COALESCE(SUM(play_count), 0),
                   COALESCE(SUM(total_coins), 0)
            FROM personal_records
            WHERE game_id = ?;
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, agg_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                max_score = sqlite3_column_int(stmt, 0);
                sum_plays = sqlite3_column_int(stmt, 1);
                sum_coins = sqlite3_column_int(stmt, 2);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (sum_plays <= 0 && max_score <= 0) return;

    const char* upsert_sql = R"(
        INSERT INTO leaderboards (game_id, device_id, high_score, play_count, total_coins, updated_at)
        VALUES (?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(game_id, device_id) DO UPDATE SET
            high_score  = MAX(leaderboards.high_score, excluded.high_score),
            play_count  = MAX(leaderboards.play_count, excluded.play_count),
            total_coins = MAX(leaderboards.total_coins, excluded.total_coins),
            updated_at  = CURRENT_TIMESTAMP;
    )";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, upsert_sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 3, max_score);
        sqlite3_bind_int(stmt, 4, std::max(1, sum_plays));
        sqlite3_bind_int(stmt, 5, sum_coins);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
}

bool LocalDatabase::SaveScore(const std::string& game_id, int score, int coins) {
    return SaveRunRecord(game_id, StandardParamKeyForGame(game_id), score, coins, false);
}

bool LocalDatabase::SaveRunRecord(const std::string& game_id,
                                  const RunParamKey& params,
                                  int score,
                                  int coins,
                                  bool cleared,
                                  const std::string& explicit_week_id) {
    std::function<void(const std::string&)> cb_copy;
    std::function<void(int)> wallet_cb_copy;
    int new_wallet = 0;
    bool wallet_updated = false;
    bool success = false;

    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (!db_ || game_id.empty()) return false;

        std::string dev_id = GetDeviceId();
        RunParamKey norm = NormalizeParamKey(game_id, params);
        int safe_score = std::max(0, score);
        int safe_coins = std::max(0, coins);
        int cleared_int = (game_id == "mario" && cleared) ? 1 : 0;
        std::string week_id = explicit_week_id.empty() ? GetCurrentUtc8WeekInfo().week_id : explicit_week_id;

        bool in_txn = (sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr) == SQLITE_OK);

        // 1. Parameter-aware lifetime personal_records UPSERT
        const char* personal_sql = R"(
            INSERT INTO personal_records
                (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
            VALUES (?, ?, ?, ?, ?, 1, ?, ?, CURRENT_TIMESTAMP)
            ON CONFLICT(game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
                high_score   = MAX(personal_records.high_score, excluded.high_score),
                play_count   = personal_records.play_count + 1,
                total_coins  = personal_records.total_coins + excluded.total_coins,
                best_cleared = MAX(personal_records.best_cleared, excluded.best_cleared),
                updated_at   = CURRENT_TIMESTAMP;
        )";
        bool p_ok = false;
        {
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db_, personal_sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 4, norm.accel_bps);
                sqlite3_bind_int(stmt, 5, safe_score);
                sqlite3_bind_int(stmt, 6, safe_coins);
                sqlite3_bind_int(stmt, 7, cleared_int);
                p_ok = (sqlite3_step(stmt) == SQLITE_DONE);
                sqlite3_finalize(stmt);
            }
        }

        // 2. Weekly seasonal records UPSERT (UTC+8 ISO week_id)
        const char* weekly_sql = R"(
            INSERT INTO weekly_records
                (week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
            VALUES (?, ?, ?, ?, ?, ?, 1, ?, ?, CURRENT_TIMESTAMP)
            ON CONFLICT(week_id, game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
                high_score   = MAX(weekly_records.high_score, excluded.high_score),
                play_count   = weekly_records.play_count + 1,
                total_coins  = weekly_records.total_coins + excluded.total_coins,
                best_cleared = MAX(weekly_records.best_cleared, excluded.best_cleared),
                updated_at   = CURRENT_TIMESTAMP;
        )";
        bool w_ok = false;
        {
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db_, weekly_sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, week_id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 4, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 5, norm.accel_bps);
                sqlite3_bind_int(stmt, 6, safe_score);
                sqlite3_bind_int(stmt, 7, safe_coins);
                sqlite3_bind_int(stmt, 8, cleared_int);
                w_ok = (sqlite3_step(stmt) == SQLITE_DONE);
                sqlite3_finalize(stmt);
            }
        }

        // 3. Legacy leaderboards aggregate UPSERT (100% backward compat)
        const char* legacy_sql = R"(
            INSERT INTO leaderboards (game_id, device_id, high_score, play_count, total_coins, updated_at)
            VALUES (?, ?, ?, 1, ?, CURRENT_TIMESTAMP)
            ON CONFLICT(game_id, device_id) DO UPDATE SET
                high_score  = MAX(leaderboards.high_score, excluded.high_score),
                play_count  = leaderboards.play_count + 1,
                total_coins = leaderboards.total_coins + excluded.total_coins,
                updated_at  = CURRENT_TIMESTAMP;
        )";
        bool l_ok = false;
        {
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db_, legacy_sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, dev_id.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 3, safe_score);
                sqlite3_bind_int(stmt, 4, safe_coins);
                l_ok = (sqlite3_step(stmt) == SQLITE_DONE);
                sqlite3_finalize(stmt);
            }
        }

        success = p_ok && w_ok && l_ok;
        if (success) {
            if (safe_coins > 0 && AddWalletCoinsLocked(safe_coins)) {
                MarkProfileDirty();
                new_wallet = GetWalletCoinsLocked();
                wallet_updated = true;
                wallet_cb_copy = wallet_changed_callback_;
            }
            GameStats agg = GetGameStats(game_id);
            EnqueueSyncRecordLocked(game_id, agg.high_score, agg.play_count, agg.total_coins);
            EnqueueParamSyncRecordLocked(game_id, norm, week_id);
            if (in_txn) sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
            cb_copy = score_saved_callback_;
        } else if (in_txn) {
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        }
    }

    if (wallet_updated && wallet_cb_copy) {
        wallet_cb_copy(new_wallet);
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

std::string LocalDatabase::GetGhostExportDirectory() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::filesystem::path base_dir;
    if (!db_path_.empty() && db_path_ != ":memory:") {
        std::filesystem::path p(db_path_);
        if (p.has_parent_path() && !p.parent_path().empty()) {
            base_dir = p.parent_path();
        } else {
            base_dir = std::filesystem::current_path();
        }
    }
    if (base_dir.empty()) {
#if defined(_WIN32) || defined(_WIN64)
        char local_app_data[MAX_PATH];
        DWORD len = GetEnvironmentVariableA("LOCALAPPDATA", local_app_data, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            base_dir = std::filesystem::path(local_app_data) / "RetroArcade";
        } else {
            base_dir = std::filesystem::current_path();
        }
#else
        const char* home = std::getenv("HOME");
        if (home) {
            base_dir = std::filesystem::path(home) / ".local" / "share" / "retro";
        } else {
            base_dir = std::filesystem::current_path();
        }
#endif
    }
    return (base_dir / "ghosts").string();
}

DailyRecord LocalDatabase::GetDailyRecord(const std::string& seed_key, const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    DailyRecord rec;
    rec.seed_key = seed_key;
    rec.game_id = game_id;
    if (!db_ || seed_key.empty() || game_id.empty()) return rec;

    const char* sql = R"(
        SELECT high_score, best_time_ms, cleared, play_count, updated_at
        FROM daily_records
        WHERE seed_key = ? AND game_id = ?;
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, seed_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            rec.high_score = sqlite3_column_int(stmt, 0);
            rec.best_time_ms = static_cast<uint32_t>(sqlite3_column_int64(stmt, 1));
            rec.cleared = (sqlite3_column_int(stmt, 2) != 0);
            rec.play_count = sqlite3_column_int(stmt, 3);
            const unsigned char* ts = sqlite3_column_text(stmt, 4);
            if (ts) rec.updated_at = reinterpret_cast<const char*>(ts);
            rec.has_record = true;
        }
        sqlite3_finalize(stmt);
    }
    return rec;
}

bool LocalDatabase::SaveDailyRecord(const std::string& seed_key,
                                    const std::string& game_id,
                                    int score,
                                    uint32_t duration_ms,
                                    bool cleared,
                                    bool* out_is_new_best) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (out_is_new_best) *out_is_new_best = false;
    if (!db_ || seed_key.empty() || game_id.empty()) return false;

    DailyRecord existing = GetDailyRecord(seed_key, game_id);
    bool is_better = !existing.has_record ||
                     IsBetterGhostRun(game_id,
                                      score, duration_ms, cleared,
                                      existing.high_score, existing.best_time_ms, existing.cleared);

    int new_score = existing.has_record ? existing.high_score : score;
    uint32_t new_time = existing.has_record ? existing.best_time_ms : duration_ms;
    bool new_cleared = existing.has_record ? existing.cleared : cleared;
    int new_plays = existing.has_record ? (existing.play_count + 1) : 1;

    if (is_better) {
        new_score = score;
        new_time = duration_ms;
        new_cleared = cleared;
    }

    const char* sql = R"(
        INSERT INTO daily_records (seed_key, game_id, high_score, best_time_ms, cleared, play_count, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(seed_key, game_id) DO UPDATE SET
            high_score = excluded.high_score,
            best_time_ms = excluded.best_time_ms,
            cleared = excluded.cleared,
            play_count = excluded.play_count,
            updated_at = CURRENT_TIMESTAMP;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, seed_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 3, new_score);
        sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(new_time));
        sqlite3_bind_int(stmt, 5, new_cleared ? 1 : 0);
        sqlite3_bind_int(stmt, 6, new_plays);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
            if (is_better && out_is_new_best) *out_is_new_best = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

bool LocalDatabase::HasGhostReplay(const std::string& scope_key, const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_ || scope_key.empty() || game_id.empty()) return false;

    const char* sql = "SELECT 1 FROM ghost_replays WHERE scope_key = ? AND game_id = ? LIMIT 1;";
    sqlite3_stmt* stmt = nullptr;
    bool exists = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, scope_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        exists = (sqlite3_step(stmt) == SQLITE_ROW);
        sqlite3_finalize(stmt);
    }
    return exists;
}

bool LocalDatabase::LoadGhostReplay(const std::string& scope_key,
                                    const std::string& game_id,
                                    GhostReplay& out) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_ || scope_key.empty() || game_id.empty()) return false;

    const char* sql = "SELECT blob FROM ghost_replays WHERE scope_key = ? AND game_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, scope_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const void* data = sqlite3_column_blob(stmt, 0);
            int bytes = sqlite3_column_bytes(stmt, 0);
            if (data && bytes > 0) {
                ok = GhostReplay::Deserialize(static_cast<const uint8_t*>(data),
                                              static_cast<size_t>(bytes), out);
            }
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

bool LocalDatabase::SaveGhostReplayIfBest(const std::string& scope_key,
                                          const GhostReplay& replay,
                                          bool* out_replaced) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (out_replaced) *out_replaced = false;
    if (!db_ || scope_key.empty() || !replay.IsValid()) return false;

    bool should_replace = true;
    const char* check_sql = R"(
        SELECT final_score, duration_ms, cleared
        FROM ghost_replays
        WHERE scope_key = ? AND game_id = ?;
    )";
    sqlite3_stmt* check_stmt = nullptr;
    if (sqlite3_prepare_v2(db_, check_sql, -1, &check_stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(check_stmt, 1, scope_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(check_stmt, 2, replay.game_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(check_stmt) == SQLITE_ROW) {
            int32_t prev_score = sqlite3_column_int(check_stmt, 0);
            uint32_t prev_dur = static_cast<uint32_t>(sqlite3_column_int64(check_stmt, 1));
            bool prev_cleared = (sqlite3_column_int(check_stmt, 2) != 0);
            should_replace = IsBetterGhostRun(replay.game_id,
                                              replay.final_score, replay.duration_ms, replay.cleared,
                                              prev_score, prev_dur, prev_cleared);
        }
        sqlite3_finalize(check_stmt);
    }

    if (!should_replace) {
        return true; // Existing PB is better; preserved cleanly
    }

    std::vector<uint8_t> blob = replay.Serialize();
    const char* upsert_sql = R"(
        INSERT INTO ghost_replays (scope_key, game_id, player_name, final_score, duration_ms, cleared, blob, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(scope_key, game_id) DO UPDATE SET
            player_name = excluded.player_name,
            final_score = excluded.final_score,
            duration_ms = excluded.duration_ms,
            cleared = excluded.cleared,
            blob = excluded.blob,
            updated_at = CURRENT_TIMESTAMP;
    )";

    sqlite3_stmt* stmt = nullptr;
    bool ok = false;
    if (sqlite3_prepare_v2(db_, upsert_sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, scope_key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, replay.game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, replay.player_name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, replay.final_score);
        sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(replay.duration_ms));
        sqlite3_bind_int(stmt, 6, replay.cleared ? 1 : 0);
        sqlite3_bind_blob(stmt, 7, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_DONE) {
            ok = true;
            if (out_replaced) *out_replaced = true;
        }
        sqlite3_finalize(stmt);
    }
    return ok;
}

bool LocalDatabase::IsFreeModeGhostEnabled() {
    return GetConfig("ghost_in_free_mode", "0") == "1";
}

bool LocalDatabase::SetFreeModeGhostEnabled(bool enabled) {
    return SetConfig("ghost_in_free_mode", enabled ? "1" : "0");
}

// ---------- v1.3.0: Parameter Matrix, Outbox & Tier-2 Profile Merge ----------

std::vector<ParamRecord> LocalDatabase::GetPersonalRecords(const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<ParamRecord> list;
    if (!db_) return list;

    const char* sql = game_id.empty()
        ? "SELECT game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at "
          "FROM personal_records ORDER BY game_id ASC, map_size ASC, speed_tier ASC, accel_bps ASC;"
        : "SELECT game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at "
          "FROM personal_records WHERE game_id = ? ORDER BY map_size ASC, speed_tier ASC, accel_bps ASC;";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        if (!game_id.empty()) {
            sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            ParamRecord rec;
            const unsigned char* gid = sqlite3_column_text(stmt, 0);
            const unsigned char* ms = sqlite3_column_text(stmt, 1);
            const unsigned char* st = sqlite3_column_text(stmt, 2);
            const unsigned char* upd = sqlite3_column_text(stmt, 8);
            if (gid) rec.game_id = reinterpret_cast<const char*>(gid);
            if (ms) rec.params.map_size = reinterpret_cast<const char*>(ms);
            if (st) rec.params.speed_tier = reinterpret_cast<const char*>(st);
            rec.params.accel_bps = sqlite3_column_int(stmt, 3);
            rec.high_score = sqlite3_column_int(stmt, 4);
            rec.play_count = sqlite3_column_int(stmt, 5);
            rec.total_coins = sqlite3_column_int(stmt, 6);
            rec.best_cleared = (sqlite3_column_int(stmt, 7) != 0);
            if (upd) rec.updated_at = reinterpret_cast<const char*>(upd);
            list.push_back(std::move(rec));
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

std::vector<ParamRecord> LocalDatabase::GetWeeklyRecords(const std::string& week_id, const std::string& game_id) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<ParamRecord> list;
    if (!db_ || week_id.empty()) return list;

    const char* sql = game_id.empty()
        ? "SELECT game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at "
          "FROM weekly_records WHERE week_id = ? ORDER BY game_id ASC, map_size ASC, speed_tier ASC, accel_bps ASC;"
        : "SELECT game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at "
          "FROM weekly_records WHERE week_id = ? AND game_id = ? ORDER BY map_size ASC, speed_tier ASC, accel_bps ASC;";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, week_id.c_str(), -1, SQLITE_TRANSIENT);
        if (!game_id.empty()) {
            sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            ParamRecord rec;
            rec.week_id = week_id;
            const unsigned char* gid = sqlite3_column_text(stmt, 0);
            const unsigned char* ms = sqlite3_column_text(stmt, 1);
            const unsigned char* st = sqlite3_column_text(stmt, 2);
            const unsigned char* upd = sqlite3_column_text(stmt, 8);
            if (gid) rec.game_id = reinterpret_cast<const char*>(gid);
            if (ms) rec.params.map_size = reinterpret_cast<const char*>(ms);
            if (st) rec.params.speed_tier = reinterpret_cast<const char*>(st);
            rec.params.accel_bps = sqlite3_column_int(stmt, 3);
            rec.high_score = sqlite3_column_int(stmt, 4);
            rec.play_count = sqlite3_column_int(stmt, 5);
            rec.total_coins = sqlite3_column_int(stmt, 6);
            rec.best_cleared = (sqlite3_column_int(stmt, 7) != 0);
            if (upd) rec.updated_at = reinterpret_cast<const char*>(upd);
            list.push_back(std::move(rec));
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

int LocalDatabase::GetParamHighScore(const std::string& game_id, const RunParamKey& params) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_ || game_id.empty()) return 0;
    RunParamKey norm = NormalizeParamKey(game_id, params);

    const char* sql = R"(
        SELECT high_score FROM personal_records
        WHERE game_id = ? AND map_size = ? AND speed_tier = ? AND accel_bps = ?;
    )";
    sqlite3_stmt* stmt = nullptr;
    int score = 0;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, norm.accel_bps);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            score = sqlite3_column_int(stmt, 0);
        }
        sqlite3_finalize(stmt);
    }
    return score;
}

void LocalDatabase::GetLifetimeSummary(int& out_total_plays, int& out_total_coins) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    out_total_plays = 0;
    out_total_coins = 0;
    if (!db_) return;

    const char* sql = "SELECT COALESCE(SUM(play_count), 0), COALESCE(SUM(total_coins), 0) FROM personal_records;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            out_total_plays = sqlite3_column_int(stmt, 0);
            out_total_coins = sqlite3_column_int(stmt, 1);
        }
        sqlite3_finalize(stmt);
    }
}

void LocalDatabase::GetWeeklySummary(const std::string& week_id, int& out_weekly_plays, int& out_weekly_coins) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    out_weekly_plays = 0;
    out_weekly_coins = 0;
    if (!db_ || week_id.empty()) return;

    const char* sql = "SELECT COALESCE(SUM(play_count), 0), COALESCE(SUM(total_coins), 0) FROM weekly_records WHERE week_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, week_id.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            out_weekly_plays = sqlite3_column_int(stmt, 0);
            out_weekly_coins = sqlite3_column_int(stmt, 1);
        }
        sqlite3_finalize(stmt);
    }
}

std::vector<PendingParamSync> LocalDatabase::GetPendingParamSyncRecords() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<PendingParamSync> list;
    if (!db_) return list;

    std::string dev_id = GetDeviceId();
    std::string sync_code = GetSyncCode();
    std::string nick = GetNickname();
    std::string cur_week = GetCurrentUtc8WeekInfo().week_id;

    const char* sql = R"(
        SELECT q.game_id, q.map_size, q.speed_tier, q.accel_bps, q.week_id,
               q.retry_count, q.last_error,
               COALESCE(p.high_score, 0), COALESCE(p.play_count, 0), COALESCE(p.total_coins, 0), COALESCE(p.best_cleared, 0),
               COALESCE(w.high_score, 0), COALESCE(w.play_count, 0), COALESCE(w.total_coins, 0), COALESCE(w.best_cleared, 0),
               CASE WHEN w.week_id IS NOT NULL THEN 1 ELSE 0 END
        FROM record_sync_queue q
        LEFT JOIN personal_records p
          ON p.game_id = q.game_id AND p.map_size = q.map_size
         AND p.speed_tier = q.speed_tier AND p.accel_bps = q.accel_bps
        LEFT JOIN weekly_records w
          ON w.week_id = ? AND w.game_id = q.game_id AND w.map_size = q.map_size
         AND w.speed_tier = q.speed_tier AND w.accel_bps = q.accel_bps
        WHERE q.synced = 0
        ORDER BY q.updated_at ASC;
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, cur_week.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            PendingParamSync rec;
            const unsigned char* gid = sqlite3_column_text(stmt, 0);
            const unsigned char* ms = sqlite3_column_text(stmt, 1);
            const unsigned char* st = sqlite3_column_text(stmt, 2);
            const unsigned char* qweek = sqlite3_column_text(stmt, 4);
            const unsigned char* err = sqlite3_column_text(stmt, 6);

            if (gid) rec.game_id = reinterpret_cast<const char*>(gid);
            if (ms) rec.params.map_size = reinterpret_cast<const char*>(ms);
            if (st) rec.params.speed_tier = reinterpret_cast<const char*>(st);
            rec.params.accel_bps = sqlite3_column_int(stmt, 3);
            std::string queued_week = qweek ? reinterpret_cast<const char*>(qweek) : "";
            bool has_cur_week_row = (sqlite3_column_int(stmt, 15) != 0);

            rec.device_id = dev_id;
            rec.sync_code = sync_code;
            rec.nickname = nick;
            rec.retry_count = sqlite3_column_int(stmt, 5);
            if (err) rec.last_error = reinterpret_cast<const char*>(err);

            rec.high_score = sqlite3_column_int(stmt, 7);
            rec.play_count = std::max(1, sqlite3_column_int(stmt, 8));
            rec.total_coins = sqlite3_column_int(stmt, 9);
            rec.best_cleared = (sqlite3_column_int(stmt, 10) != 0);

            if (has_cur_week_row && (queued_week.empty() || queued_week == cur_week || queued_week == "NONE")) {
                rec.week_id = cur_week;
                rec.weekly_high_score = sqlite3_column_int(stmt, 11);
                rec.weekly_play_count = std::max(1, sqlite3_column_int(stmt, 12));
                rec.weekly_coins = sqlite3_column_int(stmt, 13);
                rec.weekly_cleared = (sqlite3_column_int(stmt, 14) != 0);
            } else {
                // No record played in current UTC+8 week for this bucket -> prevent polluting weekly board
                rec.week_id = "NONE";
                rec.weekly_high_score = 0;
                rec.weekly_play_count = 0;
                rec.weekly_coins = 0;
                rec.weekly_cleared = false;
            }
            list.push_back(std::move(rec));
        }
        sqlite3_finalize(stmt);
    }
    return list;
}

int LocalDatabase::GetPendingParamSyncCount() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;
    const char* sql = "SELECT COUNT(*) FROM record_sync_queue WHERE synced = 0;";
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

bool LocalDatabase::MarkParamSynced(const std::string& game_id,
                                    const RunParamKey& params,
                                    const std::string& /*week_id*/,
                                    int synced_high_score,
                                    int synced_play_count) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    RunParamKey norm = NormalizeParamKey(game_id, params);

    bool still_current = true;
    if (synced_high_score >= 0 && synced_play_count >= 0) {
        const char* check_sql = R"(
            SELECT high_score, play_count FROM personal_records
            WHERE game_id = ? AND map_size = ? AND speed_tier = ? AND accel_bps = ?;
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, check_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 4, norm.accel_bps);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                int cur_hs = sqlite3_column_int(stmt, 0);
                int cur_pc = sqlite3_column_int(stmt, 1);
                still_current = (cur_hs <= synced_high_score && cur_pc <= synced_play_count);
            }
            sqlite3_finalize(stmt);
        }
    }

    const char* upd_sql = R"(
        UPDATE record_sync_queue
        SET synced = ?,
            retry_count = CASE WHEN ? = 1 THEN 0 ELSE retry_count END,
            last_error = '',
            updated_at = CURRENT_TIMESTAMP
        WHERE game_id = ? AND map_size = ? AND speed_tier = ? AND accel_bps = ?;
    )";
    bool ok = false;
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, upd_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            int flag = still_current ? 1 : 0;
            sqlite3_bind_int(stmt, 1, flag);
            sqlite3_bind_int(stmt, 2, flag);
            sqlite3_bind_text(stmt, 3, game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 6, norm.accel_bps);
            ok = (sqlite3_step(stmt) == SQLITE_DONE);
            sqlite3_finalize(stmt);
        }
    }

    // Keep legacy sync_queue aligned when all parameter buckets for this game are synced
    if (ok && still_current) {
        int remaining_for_game = 0;
        const char* rem_sql = "SELECT COUNT(*) FROM record_sync_queue WHERE game_id = ? AND synced = 0;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, rem_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, game_id.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                remaining_for_game = sqlite3_column_int(stmt, 0);
            }
            sqlite3_finalize(stmt);
        }
        if (remaining_for_game == 0) {
            GameStats agg = GetGameStats(game_id);
            MarkSynced(game_id, agg.high_score, agg.play_count);
        }
    }
    return ok;
}

bool LocalDatabase::RecordParamSyncFailure(const std::string& game_id,
                                           const RunParamKey& params,
                                           const std::string& error_msg) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return false;
    RunParamKey norm = NormalizeParamKey(game_id, params);

    const char* sql = R"(
        UPDATE record_sync_queue
        SET synced = 0,
            retry_count = retry_count + 1,
            last_error = ?,
            updated_at = CURRENT_TIMESTAMP
        WHERE game_id = ? AND map_size = ? AND speed_tier = ? AND accel_bps = ?;
    )";
    bool ok = false;
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, error_msg.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, game_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 5, norm.accel_bps);
        ok = (sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }

    RecordSyncFailure(game_id, error_msg);
    return ok;
}

int LocalDatabase::QueueAllParamRecordsForSync() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) return 0;

    std::string cur_week = GetCurrentUtc8WeekInfo().week_id;
    auto weekly = GetWeeklyRecords(cur_week);
    std::set<std::string> weekly_keys;
    for (const auto& w : weekly) {
        weekly_keys.insert(w.game_id + "|" + w.params.ToCanonicalKey());
    }

    auto personal = GetPersonalRecords();
    int queued = 0;
    for (const auto& p : personal) {
        std::string key = p.game_id + "|" + p.params.ToCanonicalKey();
        std::string wid = weekly_keys.count(key) ? cur_week : "NONE";
        if (EnqueueParamSyncRecordLocked(p.game_id, p.params, wid)) {
            queued++;
        }
    }
    QueueAllStatsForSync();
    return queued;
}

bool LocalDatabase::IsSyncedPreferenceKey(const std::string& key) {
    if (key == "lang" || key == "palette" || key == "audio_muted" ||
        key == "crt_scanlines" || key == "ghost_in_free_mode") {
        return true;
    }
    if (key.rfind("bind.", 0) == 0 || key.rfind("tuning.", 0) == 0 || key.rfind("shop.", 0) == 0) {
        return true;
    }
    return false;
}

ProfileSnapshot LocalDatabase::ExportProfileSnapshot() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ProfileSnapshot snap;
    if (!db_) return snap;

    snap.nickname = GetNickname();
    snap.profile_updated_at = GetProfileUpdatedAt();

    std::map<std::string, std::string> prefs;
    const char* sql = "SELECT item_key, item_value FROM local_inventory ORDER BY item_key ASC;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char* k = sqlite3_column_text(stmt, 0);
            const unsigned char* v = sqlite3_column_text(stmt, 1);
            if (!k || !v) continue;
            std::string key = reinterpret_cast<const char*>(k);
            if (!IsSyncedPreferenceKey(key)) continue;
            prefs[key] = reinterpret_cast<const char*>(v);
        }
        sqlite3_finalize(stmt);
    }

    std::ostringstream oss;
    oss << "{";
    bool first = true;
    for (const auto& kv : prefs) {
        if (!first) oss << ",";
        first = false;
        oss << "\"" << EscapeJsonStr(kv.first) << "\":\"" << EscapeJsonStr(kv.second) << "\"";
    }
    oss << "}";
    snap.profile_json = oss.str();
    return snap;
}

MergeResult LocalDatabase::MergeCloudArchive(const CloudArchivePayload& archive) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    MergeResult res;
    if (!db_) return res;

    if (!archive.public_id.empty()) {
        SetPublicId(archive.public_id);
    }

    std::string cur_week = !archive.week_id.empty()
        ? archive.week_id
        : GetCurrentUtc8WeekInfo().week_id;

    // Build cloud lookup maps to detect where local records exceed cloud
    std::map<std::string, ParamRecord> cloud_personal_map;
    std::map<std::string, ParamRecord> cloud_weekly_map;
    std::set<std::string> touched_games;

    bool in_txn = (sqlite3_exec(db_, "BEGIN IMMEDIATE;", nullptr, nullptr, nullptr) == SQLITE_OK);

    // 1. Merge cloud personal_records via MAX
    const char* merge_personal_sql = R"(
        INSERT INTO personal_records
            (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            high_score   = MAX(personal_records.high_score, excluded.high_score),
            play_count   = MAX(personal_records.play_count, excluded.play_count),
            total_coins  = MAX(personal_records.total_coins, excluded.total_coins),
            best_cleared = MAX(personal_records.best_cleared, excluded.best_cleared),
            updated_at   = CURRENT_TIMESTAMP;
    )";
    constexpr size_t kMaxImportRecords = 512;
    size_t personal_imported = 0;
    for (const auto& raw_rec : archive.personal_records) {
        if (personal_imported >= kMaxImportRecords) break;
        std::string gid = ToLowerAsciiTrimmed(raw_rec.game_id);
        if (!IsValidGameId(gid)) continue;
        personal_imported++;
        RunParamKey norm = NormalizeParamKey(gid, raw_rec.params);
        ParamRecord rec = raw_rec;
        rec.game_id = gid;
        rec.params = norm;
        rec.high_score = std::max(0, rec.high_score);
        rec.play_count = std::max(0, rec.play_count);
        rec.total_coins = std::max(0, rec.total_coins);
        rec.best_cleared = (rec.game_id == "mario" && rec.best_cleared);

        cloud_personal_map[rec.game_id + "|" + norm.ToCanonicalKey()] = rec;
        touched_games.insert(rec.game_id);

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, merge_personal_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, rec.game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 4, norm.accel_bps);
            sqlite3_bind_int(stmt, 5, rec.high_score);
            sqlite3_bind_int(stmt, 6, rec.play_count);
            sqlite3_bind_int(stmt, 7, rec.total_coins);
            sqlite3_bind_int(stmt, 8, rec.best_cleared ? 1 : 0);
            if (sqlite3_step(stmt) == SQLITE_DONE) {
                res.personal_merged_count++;
            }
            sqlite3_finalize(stmt);
        }
    }

    // 2. Merge cloud weekly_records via MAX
    const char* merge_weekly_sql = R"(
        INSERT INTO weekly_records
            (week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared, updated_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP)
        ON CONFLICT(week_id, game_id, map_size, speed_tier, accel_bps) DO UPDATE SET
            high_score   = MAX(weekly_records.high_score, excluded.high_score),
            play_count   = MAX(weekly_records.play_count, excluded.play_count),
            total_coins  = MAX(weekly_records.total_coins, excluded.total_coins),
            best_cleared = MAX(weekly_records.best_cleared, excluded.best_cleared),
            updated_at   = CURRENT_TIMESTAMP;
    )";
    size_t weekly_imported = 0;
    for (const auto& raw_rec : archive.weekly_records) {
        if (weekly_imported >= kMaxImportRecords) break;
        std::string gid = ToLowerAsciiTrimmed(raw_rec.game_id);
        if (!IsValidGameId(gid)) continue;
        std::string wid = raw_rec.week_id.empty() ? cur_week : raw_rec.week_id;
        if (wid.empty() || wid.size() > 16) continue;
        weekly_imported++;
        RunParamKey norm = NormalizeParamKey(gid, raw_rec.params);
        ParamRecord rec = raw_rec;
        rec.game_id = gid;
        rec.week_id = wid;
        rec.params = norm;
        rec.high_score = std::max(0, rec.high_score);
        rec.play_count = std::max(0, rec.play_count);
        rec.total_coins = std::max(0, rec.total_coins);
        rec.best_cleared = (rec.game_id == "mario" && rec.best_cleared);

        if (wid == cur_week) {
            cloud_weekly_map[rec.game_id + "|" + norm.ToCanonicalKey()] = rec;
        }
        touched_games.insert(rec.game_id);

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, merge_weekly_sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, wid.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, rec.game_id.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, norm.map_size.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, norm.speed_tier.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(stmt, 5, norm.accel_bps);
            sqlite3_bind_int(stmt, 6, rec.high_score);
            sqlite3_bind_int(stmt, 7, rec.play_count);
            sqlite3_bind_int(stmt, 8, rec.total_coins);
            sqlite3_bind_int(stmt, 9, rec.best_cleared ? 1 : 0);
            if (sqlite3_step(stmt) == SQLITE_DONE) {
                res.weekly_merged_count++;
            }
            sqlite3_finalize(stmt);
        }
    }

    // 3. Keep legacy leaderboards synchronized with merged personal records
    for (const auto& g : touched_games) {
        RefreshLegacyLeaderboardFromPersonalLocked(g);
    }

    // 4. Detect local records strictly ahead of cloud and enqueue for push-back
    auto local_personal = GetPersonalRecords();
    auto local_weekly = GetWeeklyRecords(cur_week);
    std::map<std::string, ParamRecord> local_weekly_map;
    for (const auto& lw : local_weekly) {
        local_weekly_map[lw.game_id + "|" + lw.params.ToCanonicalKey()] = lw;
    }

    for (const auto& lp : local_personal) {
        std::string key = lp.game_id + "|" + lp.params.ToCanonicalKey();
        bool personal_ahead = false;
        auto it = cloud_personal_map.find(key);
        if (it == cloud_personal_map.end()) {
            personal_ahead = (lp.high_score > 0 || lp.play_count > 0 || lp.total_coins > 0 || lp.best_cleared);
        } else {
            const auto& cp = it->second;
            personal_ahead = (lp.high_score > cp.high_score ||
                              lp.play_count > cp.play_count ||
                              lp.total_coins > cp.total_coins ||
                              (lp.best_cleared && !cp.best_cleared));
        }

        bool weekly_ahead = false;
        auto lwi = local_weekly_map.find(key);
        if (lwi != local_weekly_map.end()) {
            auto cwi = cloud_weekly_map.find(key);
            if (cwi == cloud_weekly_map.end()) {
                weekly_ahead = (lwi->second.high_score > 0 || lwi->second.play_count > 0);
            } else {
                const auto& cw = cwi->second;
                const auto& lw = lwi->second;
                weekly_ahead = (lw.high_score > cw.high_score ||
                                lw.play_count > cw.play_count ||
                                lw.total_coins > cw.total_coins ||
                                (lw.best_cleared && !cw.best_cleared));
            }
        }

        if (personal_ahead || weekly_ahead) {
            std::string wid = (lwi != local_weekly_map.end()) ? cur_week : "NONE";
            EnqueueParamSyncRecordLocked(lp.game_id, lp.params, wid);
            res.local_ahead_queued++;
        }
    }

    // 5. LWW profile merge (only apply cloud preferences if cloud timestamp > local timestamp)
    int64_t local_ts = GetProfileUpdatedAt();
    int pre_merge_wallet = GetWalletCoinsLocked();
    bool cloud_had_shop_wallet = false;
    if (archive.profile_updated_at > local_ts) {
        if (!archive.nickname.empty()) {
            SetNicknameInternalLocked(SanitizeNicknameUtf8(archive.nickname));
            res.nickname_updated = true;
        }
        std::map<std::string, std::string> cloud_prefs;
        if (ParseFlatJsonStringMap(archive.profile_json, cloud_prefs)) {
            for (const auto& kv : cloud_prefs) {
                if (!IsSyncedPreferenceKey(kv.first)) continue;
                if (kv.first.size() > 48 || kv.second.size() > 64) continue;
                bool printable_ascii = true;
                for (unsigned char c : kv.second) {
                    if (c < 0x20 || c > 0x7E) {
                        printable_ascii = false;
                        break;
                    }
                }
                if (printable_ascii) {
                    if (kv.first == "shop.wallet_init" || kv.first == "shop.wallet_coins") {
                        cloud_had_shop_wallet = true;
                    }
                    SetConfig(kv.first, kv.second);
                }
            }
        }
        if (cloud_had_shop_wallet && GetConfig("shop.wallet_init", "") != "1") {
            SetConfig("shop.wallet_init", "1");
        }
        SetConfig("profile_updated_at", std::to_string(archive.profile_updated_at));
        SetConfig("profile_dirty", "0");
        res.preferences_updated = true;
    } else if (archive.profile_updated_at == 0 && local_ts == 0 &&
               !archive.nickname.empty() && archive.nickname != "RetroGeek" && GetNickname() == "RetroGeek") {
        SetNicknameInternalLocked(SanitizeNicknameUtf8(archive.nickname));
        res.nickname_updated = true;
    } else if (local_ts > archive.profile_updated_at || IsProfileDirty()) {
        SetConfig("profile_dirty", "1");
        res.profile_local_ahead = true;
    }

    // 若云端为 v1.4.x 旧档案（不含 shop.*），且本机为全新 0 币设备，继承合并后的生涯总金币作为初始钱包余额
    if (!cloud_had_shop_wallet && local_ts == 0 && pre_merge_wallet == 0 && res.personal_merged_count > 0) {
        SetConfig("shop.wallet_init", "0");
    }
    EnsureShopWalletInitializedLocked();

    int post_merge_wallet = GetWalletCoinsLocked();
    auto wallet_cb = wallet_changed_callback_;

    if (in_txn) {
        sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
    }

    if (wallet_cb) {
        wallet_cb(post_merge_wallet);
    }

    res.ok = true;
    return res;
}

} // namespace retro
