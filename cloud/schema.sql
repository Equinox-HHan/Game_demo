-- Terminal Retro Arcade - Cloudflare D1 Serverless SQLite Schema
-- Deploy via:
--   npx wrangler d1 execute retro-arcade-db --local --file=./schema.sql
--   npx wrangler d1 execute retro-arcade-db --remote --file=./schema.sql

-- 1. 用户/设备凭证表 (基于匿名硬件指纹，免注册登录)
CREATE TABLE IF NOT EXISTS users (
    device_id       TEXT PRIMARY KEY,
    nickname        TEXT NOT NULL DEFAULT 'RetroGeek',
    created_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
    last_active_at  DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 2. 游戏最高分与战绩总表 (全服排行与汇总)
CREATE TABLE IF NOT EXISTS leaderboards (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    game_id         TEXT NOT NULL,              -- 'dino', 'snake', 'tetris', 'mario'
    device_id       TEXT NOT NULL,
    high_score      INTEGER NOT NULL DEFAULT 0,
    play_count      INTEGER NOT NULL DEFAULT 1,
    total_coins     INTEGER NOT NULL DEFAULT 0,
    updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY(device_id) REFERENCES users(device_id),
    UNIQUE(game_id, device_id)
);

-- 3. 排行榜查询加速索引
CREATE INDEX IF NOT EXISTS idx_game_rank ON leaderboards(game_id, high_score DESC);
CREATE INDEX IF NOT EXISTS idx_device_games ON leaderboards(device_id, game_id);
