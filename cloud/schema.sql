-- Terminal Retro Arcade v1.3.0 - Cloudflare D1 Serverless SQLite Schema (v2)
-- Deploy via:
--   npx wrangler d1 execute retro-arcade-db --local --file=./schema.sql
--   npx wrangler d1 execute retro-arcade-db --remote --file=./schema.sql

-- 1. Player accounts & Tier-2 cloud profile snapshots
CREATE TABLE IF NOT EXISTS accounts (
    account_id          TEXT PRIMARY KEY,              -- stable internal ID (e.g. device_id on first register)
    public_id           TEXT NOT NULL UNIQUE,          -- 8-char public display tag (e.g. "A3F9C21B"), safe for leaderboards
    sync_code           TEXT NOT NULL UNIQUE,          -- private recovery credential ("RETRO-XXXX-XXXX"), NEVER returned on public boards
    nickname            TEXT NOT NULL DEFAULT 'RetroGeek',
    profile_json        TEXT NOT NULL DEFAULT '{}',    -- serialized Tier-2 preferences snapshot (<= 16KB)
    profile_updated_at  INTEGER NOT NULL DEFAULT 0,    -- Unix epoch seconds for LWW config merge
    created_at          DATETIME DEFAULT CURRENT_TIMESTAMP,
    last_active_at      DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 2. Lifetime personal records per (account, game, map_size, speed_tier, accel_bps)
CREATE TABLE IF NOT EXISTS personal_records (
    account_id          TEXT NOT NULL,
    game_id             TEXT NOT NULL,                 -- 'dino' | 'snake' | 'tetris' | 'mario'
    map_size            TEXT NOT NULL DEFAULT 'default',
    speed_tier          TEXT NOT NULL DEFAULT 'medium',
    accel_bps           INTEGER NOT NULL DEFAULT 100,
    high_score          INTEGER NOT NULL DEFAULT 0,
    play_count          INTEGER NOT NULL DEFAULT 1,
    total_coins         INTEGER NOT NULL DEFAULT 0,
    best_cleared        INTEGER NOT NULL DEFAULT 0,    -- Mario stage clear flag (0/1)
    updated_at          DATETIME DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (account_id, game_id, map_size, speed_tier, accel_bps),
    FOREIGN KEY (account_id) REFERENCES accounts(account_id)
);

-- 3. Weekly seasonal records (auto-partitioned by UTC+8 ISO week_id, zero cron needed)
CREATE TABLE IF NOT EXISTS weekly_records (
    week_id             TEXT NOT NULL,                 -- e.g. '2026-W51' (UTC+8 Mon 00:00)
    account_id          TEXT NOT NULL,
    game_id             TEXT NOT NULL,
    map_size            TEXT NOT NULL DEFAULT 'default',
    speed_tier          TEXT NOT NULL DEFAULT 'medium',
    accel_bps           INTEGER NOT NULL DEFAULT 100,
    high_score          INTEGER NOT NULL DEFAULT 0,
    play_count          INTEGER NOT NULL DEFAULT 1,
    total_coins         INTEGER NOT NULL DEFAULT 0,
    best_cleared        INTEGER NOT NULL DEFAULT 0,
    updated_at          DATETIME DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (week_id, account_id, game_id, map_size, speed_tier, accel_bps),
    FOREIGN KEY (account_id) REFERENCES accounts(account_id)
);

-- 4. Ranking & lookup indexes
CREATE INDEX IF NOT EXISTS idx_personal_rank
    ON personal_records(game_id, map_size, speed_tier, accel_bps, high_score DESC);

CREATE INDEX IF NOT EXISTS idx_weekly_rank
    ON weekly_records(week_id, game_id, map_size, speed_tier, accel_bps, high_score DESC);

CREATE INDEX IF NOT EXISTS idx_accounts_sync_code
    ON accounts(sync_code);
