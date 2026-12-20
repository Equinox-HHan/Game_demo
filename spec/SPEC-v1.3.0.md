# Spec: Terminal Retro Arcade — v1.3.0 (Cloud Archive, Weekly Leaderboards & Personal Data Center)

> **Version**: `v1.3.0`  
> **Working Branch**: `version_1.3.0` (from `main` @ `v1.2.0`)  
> **Status**: Approved Design — Ready for Implementation  
> **Capability Map**: [spec/capability-map-v1.3.0.md](capability-map-v1.3.0.md)  
> **Governance**: Must follow [GEMINI.md](../GEMINI.md) Section 7.2 (Mandatory Auto Code Review Gate) & Section 8.1 (No Auto-Commit / No Auto-Push without explicit user instruction).

---

## 1. Objective

Complete the **Cloud Archive, Weekly & All-Time Leaderboard, and Personal Data Center** module for **Terminal Retro Arcade** on top of the existing Local-First C++17 + Cloudflare Workers/D1 architecture:

1. **Tier-2 Full Cloud Archive (Cross-Device Sync & Recovery)**:
   - Every player gets an automatic anonymous identity plus a human-readable private **Sync Code** (`RETRO-XXXX-XXXX`).
   - Syncs **user profile** (`nickname`), **all-time & weekly game stats**, **per-parameter high-score matrix** (`map_size × speed_tier × accel_bps`), and **all local preferences** (`lang`, `palette`, `audio_muted`, `crt_scanlines`, `ghost_in_free_mode`, custom `KeyBindings`, `GameplayConfig` tuning).
   - **Explicitly excludes** `daily_records` and `ghost_replays` (they remain 100% local-only).
   - Entering the same `sync_code` on a new device links the account and bi-directionally merges cloud & local archives (`MAX` for scores/plays/coins so no progress is ever lost; Last-Write-Wins timestamp for preference settings).
2. **Per-Game & Plan-A Overall Leaderboards with Weekly Rollover**:
   - **Weekly Season Rollover**: Automatically rolls over every **Monday 00:00 Beijing Time (`UTC+8`)** using deterministic ISO week key `week_id` (`YYYY-Www`) — zero cron jobs required, prevents score overflow/stagnation while keeping permanent lifetime career stats intact.
   - **Per-Game Leaderboards**: Separate rankings for `dino`, `snake`, `tetris`, `mario`, supporting both **Weekly** (default, with live countdown to next Monday 00:00 UTC+8) and **All-Time** scopes. Defaults to each game's **Standard Ranked Config** (`medium` map / `medium` speed / `1.0x` accel; Mario default), plus an interactive parameter filter so friends can also inspect/compete on custom parameter combos.
   - **Plan-A Overall Leaderboard (Relative-to-Top1 Normalization)**: Prevents score-scale dominance across games (Dino ~1.5k vs Mario ~16k). For each game `g ∈ {dino, snake, tetris, mario}` using Standard Ranked Config:
     - `norm[u, g] = top1[g] > 0 ? round(1000 * score[u, g] / top1[g]) : 0` (clamped `0..1000`)
     - `overall[u] = round((norm[u, dino] + norm[u, snake] + norm[u, tetris] + norm[u, mario]) * 0.25)` (`0..1000`, strictly 25% weight per game).
3. **Dedicated Full-Screen Leaderboard & Personal Data Center UI + In-Settings Account Management**:
   - Full-screen **6-tab** `LeaderboardCenter` launched from Lobby `[L]`: `[Overall]`, `[Dino]`, `[Snake]`, `[Tetris]`, `[Mario]`, `[My Data]`.
   - `[My Data]` displays user profile, lifetime vs. weekly summary, sync status, weekly reset countdown, and an interactive **Parameter High-Score Matrix** (`Select Game → Select Map Size → 2D grid of Speed Tier × Accel α` + overflow list for non-preset CLI α values).
   - `[O]` Settings Overlay gains a top **Account & Cloud** section with inline UTF-8 text editing for Nickname, Sync Code binding/viewing, Cloud Endpoint configuration, and manual Sync Now.
4. **Strict Sync Cadence (Zero 60 FPS Blocking)**:
   - **Post-run**: Immediate local SQLite write + background async push.
   - **Settings edit**: Single batched async profile push when closing `SettingsOverlay` (if dirty).
   - **Startup / Lobby open**: Silent background pull + merge of cloud archive.
   - **Leaderboard UI**: **30-second local memory TTL cache** + manual `[R]` force refresh (with **3-second** anti-spam cooldown).
   - **In-game**: Zero background polling during active gameplay.
5. **Beginner-Friendly Manual Deployment Guide**:
   - Deliver `docs/CLOUD_DEPLOY.md` with exhaustive step-by-step instructions for deploying Cloudflare D1 + Worker, verifying endpoints, inspecting D1 tables in the Cloudflare dashboard, and baking/configuring the URL in `retro.exe`.

---

## 2. Tech Stack

- **Client**: C++17 (GCC MinGW-w64 / Clang / MSVC), zero external libraries or runtime DLLs, static Win32 links (`kernel32 user32 shell32 winmm winhttp`), POSIX (`pthread dl` + system `curl` fallback).
- **Local Storage**: Embedded SQLite3 (`src/db/sqlite3.c/.h`, WAL mode, `std::recursive_mutex`).
- **Cloud Backend**: Cloudflare Workers (TypeScript, `@cloudflare/workers-types`) + Cloudflare D1 (Serverless SQLite), Wrangler v3+.
- **Verification**: Built-in C++ headless test runner (`retro.exe --test-all`), plus local HTTP mock server test script for end-to-end cloud verification (`retro.exe --test-cloud <url>`).

---

## 3. Commands

```powershell
# Windows Static Build (zero DLL deps -> build/retro.exe & retro.exe)
cmd /c build.bat

# Optional: Bake official default cloud endpoint at compile time
# g++ ... -DRETRO_DEFAULT_CLOUD_URL="\"https://retro-arcade-cloud.<subdomain>.workers.dev\"" ...

# Cross-Platform CMake Build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Full Offline Automated Self-Test Suite (all v1.0.x + v1.1.0 + v1.2.0 + v1.3.0 assertions)
.\retro.exe --test-all

# Cloud E2E Test against local mock server or deployed Worker
.\retro.exe --test-cloud http://127.0.0.1:8787

# Cloudflare Worker TypeScript / Syntax Check
node --check cloud/src/index.ts
# (When cloud/node_modules installed: cd cloud && npm run typecheck)

# New / Upgraded v1.3.0 CLI Commands
.\retro.exe rank                                # Overall + 4-game Weekly Leaderboard (with local fallback)
.\retro.exe rank dino --scope alltime           # Specific game + scope (weekly | alltime)
.\retro.exe rank dino --map small --speed high --accel 2.0  # Parameter-filtered leaderboard
.\retro.exe stats [dino|snake|tetris|mario]     # Print personal career/weekly summary & parameter matrix
.\retro.exe sync                                # Bidirectional sync (push pending records/profile + pull merge)
.\retro.exe account show                        # Show nickname, public ID, masked sync code, cloud state
.\retro.exe account link RETRO-XXXX-XXXX        # Bind this device to an existing cloud account & pull archive
.\retro.exe config show                         # Existing config command + account/sync summary
```

---

## 4. Project Structure

```text
spec/
├── capability-map-v1.3.0.md       # Module boundaries & DAG build order
└── SPEC-v1.3.0.md                 # This specification
docs/
└── CLOUD_DEPLOY.md                # [NEW] Step-by-step Cloudflare Workers + D1 manual deploy guide
cloud/
├── package.json                   # Wrangler / TypeScript scripts
├── tsconfig.json                  # Workers TypeScript config
├── wrangler.toml                  # Worker + D1 binding template
├── schema.sql                     # [UPGRADED] D1 v2 schema: accounts, personal_records, weekly_records (+ legacy compat)
└── src/index.ts                   # [UPGRADED] v2 REST API + Plan A overall scoring + UTC+8 weekly engine
src/
├── engine/
│   ├── TerminalDriver.h/.cpp      # [UPGRADED] Add TextInputEvent + PollTextEvent() for UTF-8/ASCII inline editing
│   ├── GameplayConfig.h/.cpp      # [UPGRADED] Add RunParamKey helper, preset alpha list getter, IsStandardRankedConfig()
│   └── I18n.h/.cpp                # [UPGRADED] Bilingual EN/ZH strings for LeaderboardCenter, Personal Matrix, Account Settings
├── db/
│   ├── CloudTypes.h               # [NEW] Shared structs (RunParamKey, ParamRecord, ProfileSnapshot, OverallRankEntry, GameRankEntry, WeekInfo, UTC+8 week/countdown utils)
│   ├── LocalDatabase.h/.cpp       # [UPGRADED] Additive tables (personal_records, weekly_records, record_sync_queue), sync_code, ExportProfileJson/MergeProfileJson, SaveRunRecord
│   └── CloudSyncWorker.h/.cpp     # [UPGRADED] Bidirectional pull+push, LinkAccount, 30s TTL leaderboard cache + 3s refresh cooldown, default endpoint support
├── ui/
│   ├── SettingsOverlay.h/.cpp     # [UPGRADED] Top Account & Cloud section with inline text editing & dirty-flag batch push
│   └── LeaderboardCenter.h/.cpp   # [NEW] Full-screen 6-tab Leaderboard & Personal Data Center UI (Overall, 4 Games, My Data + 2D Parameter Matrix)
├── lobby/
│   └── AsciiLobby.h/.cpp          # [UPGRADED] Wire [L] to LeaderboardCenter, pass profile/stats updates seamlessly
├── games/
│   ├── dino/DinoGame.cpp          # [UPGRADED] Call SaveRunRecord with active (map_size, speed_tier, accel_bps)
│   ├── snake/SnakeGame.cpp        # [UPGRADED] Call SaveRunRecord with active ("default", speed_tier, accel_bps)
│   ├── tetris/TetrisGame.cpp      # [UPGRADED] Call SaveRunRecord with active ("default", speed_tier, accel_bps)
│   └── mario/MarioGame.cpp        # [UPGRADED] Call SaveRunRecord with ("default", "medium", 100) + cleared flag
└── main.cpp                       # [UPGRADED] Wire PollTextEvent when Settings editing text, settings-close profile sync, CLI account/stats/rank/sync, & v1.3.0 --test-all suites
```

---

## 5. Module Specifications & Exact Data Contracts

### 5.1 Shared Conventions: `RunParamKey` & UTC+8 Weekly Season (`src/db/CloudTypes.h`)

- **Parameter Key Normalization (`RunParamKey`)**:
  ```cpp
  struct RunParamKey {
      std::string map_size = "default";   // Dino: "small" | "medium" | "large"; Snake/Tetris/Mario: "default"
      std::string speed_tier = "medium";  // "low" | "medium" | "high" | "extra_high" (Mario always "medium")
      int accel_bps = 100;                // round(accel_alpha * 100), range 0..300 (Mario always 100)

      bool operator==(const RunParamKey& o) const;
      std::string ToCanonicalKey() const; // e.g. "medium:medium:100"
  };
  ```
- **Standard Ranked Config Predicate**:
  - `dino`: `map_size == "medium" && speed_tier == "medium" && accel_bps == 100`
  - `snake` / `tetris` / `mario`: `map_size == "default" && speed_tier == "medium" && accel_bps == 100`
  - Helper `RunParamKey StandardParamKeyForGame(const std::string& game_id)` returns the exact standard key above.
  - Helper `RunParamKey NormalizeParamKey(const std::string& game_id, const RunParamKey& raw)` enforces valid enums and forces Mario to `("default", "medium", 100)` and Snake/Tetris `map_size` to `"default"`.
- **UTC+8 Weekly Season Algorithm (Pure Integer Math — Identical in C++ & TypeScript)**:
  - Input: Unix epoch seconds `unix_sec`.
  - `cst_sec = unix_sec + 8 * 3600`.
  - Compute civil date `(year, month, day)` and day-of-week `mon0` (`0 = Monday .. 6 = Sunday`) from `days = floor(cst_sec / 86400)` using Howard Hinnant's civil-from-days formula (no local timezone dependency!).
  - Compute ISO-8601 week year and week number (`01..53`) → `week_id = "YYYY-Www"` (e.g. `"2026-W51"`).
  - Countdown to next Monday 00:00 UTC+8:
    - `sec_of_day = cst_sec - days * 86400`
    - `seconds_until_reset = (7 - mon0) * 86400 - sec_of_day` (always in `1 .. 604800`).
- **Sync Code Format**:
  - Pattern: `^RETRO-[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{4}-[23456789ABCDEFGHJKLMNPQRSTUVWXYZ]{4}$`
  - Alphabet (32 unambiguous chars, no `0/O/1/I`): `"23456789ABCDEFGHJKLMNPQRSTUVWXYZ"`.
  - Input normalization trims whitespace and uppercases before validation.
  - Display masking: `RETRO-****-XXXX` (last 4 visible) or `RETRO-****-****` when hidden, toggleable in Settings/My Data.

---

### 5.2 `cloud-backend` — Cloudflare Workers + D1 v2 Schema & REST API

#### A. D1 Database Schema (`cloud/schema.sql`)
```sql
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

CREATE INDEX IF NOT EXISTS idx_personal_rank
    ON personal_records(game_id, map_size, speed_tier, accel_bps, high_score DESC);

CREATE INDEX IF NOT EXISTS idx_weekly_rank
    ON weekly_records(week_id, game_id, map_size, speed_tier, accel_bps, high_score DESC);

CREATE INDEX IF NOT EXISTS idx_accounts_sync_code
    ON accounts(sync_code);
```

#### B. REST API Endpoints (`cloud/src/index.ts`)
Optional `API_KEY` check (`X-Retro-Key` header) applies to write endpoints when `env.API_KEY` is non-empty (default empty for zero-friction open play). Every response includes CORS headers and `Content-Type: application/json; charset=utf-8`.

1. **`GET /api/health`**:
   - Returns `{ ok: true, service: "retro-arcade-cloud", version: "1.3.0", week_id, seconds_until_reset, server_time }`.
2. **`POST /api/account/link`** (Register / Pull / Cross-Device Recover):
   - Header: `X-Retro-Sync-Code` (or body `sync_code`).
   - Body: `{ sync_code, mode: "ensure" | "link", device_id?, nickname?, profile_json?, profile_updated_at? }`
     - `mode = "link"` (user typed an existing Sync Code on a new device): strictly looks up `accounts WHERE sync_code = ?`. If missing, returns `404 { ok: false, error: "sync_code_not_found" }`.
     - `mode = "ensure"` (normal startup pull): looks up by `sync_code`; if not found, auto-creates the account (generating a unique 8-char uppercase hex `public_id` via SHA-256/random) and returns the created account.
   - Response (`200`):
     ```json
     {
       "ok": true,
       "week_id": "2026-W51",
       "seconds_until_reset": 215400,
       "account": {
         "account_id": "retro-...",
         "public_id": "A3F9C21B",
         "nickname": "RetroGeek",
         "profile_json": "{\"lang\":\"auto\",...}",
         "profile_updated_at": 1766240000
       },
       "personal_records": [
         { "game_id": "dino", "map_size": "medium", "speed_tier": "medium", "accel_bps": 100, "high_score": 1250, "play_count": 4, "total_coins": 12, "best_cleared": 0 }
       ],
       "weekly_records": [
         { "week_id": "2026-W51", "game_id": "dino", "map_size": "medium", "speed_tier": "medium", "accel_bps": 100, "high_score": 1250, "play_count": 2, "total_coins": 6, "best_cleared": 0 }
       ]
     }
     ```
   - Note: `weekly_records` returns entries for the current `week_id` only; `personal_records` returns all sparse rows for the account (capped at 256 rows).
3. **`POST /api/profile`** (Dedicated Profile Push — Nickname & Preferences):
   - Header: `X-Retro-Sync-Code`.
   - Body: `{ sync_code?, device_id?, nickname, profile_json, profile_updated_at }`.
   - Validation: `nickname` sanitized (max 24 UTF-8 bytes, no control chars/`<>\"`), `profile_json` valid JSON string `<= 16384` bytes.
   - Ensures account exists, updates `nickname` & `profile_json` **only if `excluded.profile_updated_at >= accounts.profile_updated_at`** (LWW protection), always returns latest canonical `{ ok: true, account: { ... } }`.
4. **`POST /api/score`** (Parameter-Aware Run Record Push — Backward-Compatible with v1.0 Payload!):
   - Header: optional `X-Retro-Sync-Code` (if omitted, falls back to `device_id` legacy compat for old clients/tests).
   - Body:
     ```json
     {
       "sync_code": "RETRO-7K4M-9P2X",
       "device_id": "retro-...",
       "nickname": "Alice",
       "game_id": "dino",
       "map_size": "medium",
       "speed_tier": "medium",
       "accel_bps": 100,
       "high_score": 1500,
       "play_count": 5,
       "total_coins": 15,
       "best_cleared": 0,
       "week_id": "2026-W51",
       "weekly_high_score": 1500,
       "weekly_play_count": 3,
       "weekly_coins": 10,
       "weekly_cleared": 0
     }
     ```
   - Server normalizes `(game_id, map_size, speed_tier, accel_bps)` (legacy payloads without param fields default to `StandardParamKeyForGame(game_id)`).
   - Server computes authoritative `current_week_id` in UTC+8; updates `personal_records` via `MAX` UPSERT; if payload `week_id` matches `current_week_id` (or is omitted), also updates `weekly_records` for `current_week_id` via `MAX` UPSERT!
   - Returns `{ ok: true, week_id, game_id, map_size, speed_tier, accel_bps, high_score, weekly_high_score, rank }` (`rank` = weekly rank in that param bucket).
5. **`GET /api/leaderboard/overall?scope=weekly|alltime&limit=15&public_id=<optional>`**:
   - Computes Plan-A relative-to-top1 normalized scores across the 4 standard-config buckets:
     - `(dino, medium, medium, 100)`
     - `(snake, default, medium, 100)`
     - `(tetris, default, medium, 100)`
     - `(mario, default, medium, 100)`
   - Formula:
     - For each game `g`: `top1[g] = max score in scope`
     - `norm[u, g] = top1[g] > 0 ? Math.round((1000 * score[u, g]) / top1[g]) : 0`
     - `overall_score = Math.round((norm_dino + norm_snake + norm_tetris + norm_mario) * 0.25)`
   - Sorts by `overall_score DESC, raw_norm_sum DESC, total_coins DESC, updated_at ASC`.
   - Returns `{ ok: true, scope, week_id, seconds_until_reset, top1_refs: { dino, snake, tetris, mario }, total_players, entries: [...], my_entry: {...}|null }`.
   - Each entry contains ONLY public fields: `{ rank, public_id, nickname, overall_score, dino_score, snake_score, tetris_score, mario_score, dino_norm, snake_norm, tetris_norm, mario_norm, total_coins, total_plays }` (NEVER `sync_code`!).
6. **`GET /api/leaderboard/game?game=<id>&scope=weekly|alltime&map=<m>&speed=<s>&accel=<bps>&limit=15&public_id=<optional>`**:
   - Defaults `map/speed/accel` to `StandardParamKeyForGame(game)`.
   - Queries `weekly_records` (for current UTC+8 `week_id`) or `personal_records` joined with `accounts`, sorted by `high_score DESC, best_cleared DESC, updated_at ASC`.
   - Returns `{ ok: true, game, scope, week_id, seconds_until_reset, map_size, speed_tier, accel_bps, is_standard, total_players, entries: [...], my_entry: {...}|null }`.
7. **Legacy Alias `GET /api/leaderboard?game=<id>&limit=10`**:
   - Preserved for backward compatibility with v1.0 clients/tests; delegates to `alltime` standard-config `personal_records` and returns `{ ok: true, game, limit, entries }` (including `device_id: account_id` for legacy test compatibility).

#### C. Manual Deployment Guide (`docs/CLOUD_DEPLOY.md`)
Must include step-by-step copy-paste instructions with expected terminal outputs and troubleshooting:
1. Prerequisites (Cloudflare free account, Node.js >= 18).
2. `cd cloud && npm install` & `npx wrangler login`.
3. `npx wrangler d1 create retro-arcade-db` → copying `database_id` into `cloud/wrangler.toml`.
4. `npm run db:init:remote` (verifying tables created via `wrangler d1 execute ... --command="SELECT name FROM sqlite_master WHERE type='table'"`).
5. Optional `API_KEY` / Club Key setup (`wrangler secret put API_KEY` or `[vars]`).
6. `npm run deploy` → obtaining `https://retro-arcade-cloud.<subdomain>.workers.dev`.
7. Verifying deployment with `curl <url>/api/health` and `.\retro.exe --test-cloud <url>`.
8. Connecting clients: (a) baking `RETRO_DEFAULT_CLOUD_URL` into `build.bat` for zero-config friend distribution, and (b) configuring via `[O]` Settings or `retro config set-url`.
9. Inspecting data & rankings in Cloudflare Web Console (D1 Studio SQL examples) & optional custom domain binding for China network stability.

---

### 5.3 `local-cloud-storage` — Additive SQLite Tables, Parameter Matrix & Profile Merge

#### A. Additive Local SQLite Tables (`LocalDatabase::InitSchema()`)
Existing tables (`users`, `leaderboards`, `local_inventory`, `sync_queue`, `daily_records`, `ghost_replays`) MUST remain untouched so `v1.0.x ~ v1.2.0` databases upgrade seamlessly. Add:
```sql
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
```
- **One-time migration from legacy `leaderboards`**: On `InitSchema()`, if `personal_records` is empty and `leaderboards` has rows, seed each legacy row into `personal_records` under `StandardParamKeyForGame(game_id)` so upgrading users never lose their historical scores!
- **Account & Sync Code Keys in `local_inventory`**:
  - `sync_code`: auto-generated `RETRO-XXXX-XXXX` on first open if missing.
  - `public_id`: server-assigned 8-char tag (fallback: local deterministic 8-char hash of `device_id` until first cloud sync).
  - `profile_updated_at`: Unix epoch seconds updated whenever nickname or any synced preference changes.
  - `profile_dirty`: `"1"` when local profile has unsynced edits, `"0"` after push succeeds.
  - `last_sync_at`: Unix epoch seconds of last successful cloud sync.

#### B. Key New `LocalDatabase` Methods
- `std::string GetSyncCode();` / `bool SetSyncCode(const std::string& code);` / `std::string GetPublicId();` / `bool SetPublicId(const std::string& id);`
- `int64_t GetProfileUpdatedAt();` / `void MarkProfileDirty();` / `bool IsProfileDirty();` / `void ClearProfileDirty(int64_t synced_ts);`
- `bool SaveRunRecord(const std::string& game_id, const RunParamKey& params, int score, int coins = 0, bool cleared = false);`
  - Atomically updates:
    1. `personal_records` (`MAX(high_score)`, `play_count + 1`, `total_coins + coins`, `MAX(best_cleared)`);
    2. `weekly_records` for current UTC+8 `week_id` (`MAX(high_score)`, `play_count + 1`, `total_coins + coins`, `MAX(best_cleared)`);
    3. Legacy `leaderboards` + `sync_queue` (for backward compatibility with existing stats/tests);
    4. `record_sync_queue` (`synced = 0`, storing current `week_id`);
    5. Triggers `score_saved_callback_` outside mutex so `CloudSyncWorker` pushes asynchronously without blocking 60 FPS!
- Keep `SaveScore(game_id, score, coins)` forwarding to `SaveRunRecord(game_id, StandardParamKeyForGame(game_id), score, coins, false)` so all existing unit tests stay 100% compatible!
- Query helpers for Personal Data Center & Sync:
  - `std::vector<ParamRecord> GetPersonalRecords(const std::string& game_id = "");`
  - `std::vector<ParamRecord> GetWeeklyRecords(const std::string& week_id, const std::string& game_id = "");`
  - `int GetParamHighScore(const std::string& game_id, const RunParamKey& params);`
  - `std::vector<PendingParamSync> GetPendingParamSyncRecords();`
  - `bool MarkParamSynced(const std::string& game_id, const RunParamKey& params, const std::string& week_id);`
  - `int QueueAllParamRecordsForSync();`
- **Tier-2 Profile Snapshot Export & Bidirectional Merge**:
  - `ProfileSnapshot ExportProfileSnapshot();` — packages `nickname`, `profile_updated_at`, and JSON of synced preferences: `lang`, `palette`, `audio_muted`, `crt_scanlines`, `ghost_in_free_mode`, all `key.*` bindings, all `tuning.*` keys. (**Explicitly excludes** `device_id`, `sync_code`, `cloud_endpoint`, `cloud_api_key`, `daily_records`, `ghost_replays`!)
  - `MergeResult MergeCloudArchive(const CloudArchivePayload& archive);`
    - Merges every cloud `personal_record` & current-week `weekly_record` using `MAX(local, cloud)` on `high_score`, `play_count`, `total_coins`, `best_cleared` (and updates legacy `leaderboards` aggregate `MAX` as well).
    - If `archive.profile_updated_at > local_profile_updated_at`, applies cloud `nickname` and preferences into `local_inventory` + `users` and sets `profile_dirty = 0` (returns `preferences_updated = true` so host reloads `I18n`/`KeyBindings`/`GameplayConfig`/`RetroAudio`/`TerminalCanvas`).
    - If local had any records strictly exceeding cloud or `local_profile_updated_at > archive.profile_updated_at`, queues those items so the worker automatically pushes local gains back up!
- **4-Game Run Persistence Wiring**:
  - `DinoGame.cpp`: passes `RunParamKey{DinoMapSizeToString(active_map_size_), SpeedTierToString(active_speed_tier_), round(active_accel_alpha_ * 100)}`.
  - `SnakeGame.cpp`: passes `RunParamKey{"default", SpeedTierToString(active_speed_tier_), round(active_accel_alpha_ * 100)}`.
  - `TetrisGame.cpp`: passes `RunParamKey{"default", SpeedTierToString(active_speed_tier_), round(active_accel_alpha_ * 100)}`.
  - `MarioGame.cpp`: passes `RunParamKey{"default", "medium", 100}` with `cleared = true` on `FinalizeStageClear()` and `cleared = false` on `TriggerDeath()`.

---

### 5.4 `cloud-sync-client` — Bidirectional Async `CloudSyncWorker` & 30s TTL Cache

- **Default Endpoint Resolution**:
  - Compile-time macro `#ifndef RETRO_DEFAULT_CLOUD_URL` → `#define RETRO_DEFAULT_CLOUD_URL ""` (configurable in `build.bat` / `CMakeLists.txt`).
  - Priority: `RETRO_CLOUD_URL` env var → `local_inventory["cloud_endpoint"]` (`"offline"` forces disabled) → `RETRO_DEFAULT_CLOUD_URL` → `""` (Local-Only).
- **Non-Blocking Background Operations (Single Worker Thread + Condition Variable)**:
  1. **Startup Silent Pull**: `Start()` sets `pending_pull_ = true` when configured, running `POST /api/account/link` (`mode: "ensure"`) in background → `LocalDatabase::MergeCloudArchive(...)` → sets atomic `archive_merged_flag_` so the main loop reloads preferences/lobby stats safely on the main thread!
  2. **Post-Game Immediate Async Push**: `SaveRunRecord` triggers `NotifyPendingSync()` → worker pushes `record_sync_queue` entries to `POST /api/score` with `X-Retro-Sync-Code`.
  3. **Settings-Close Profile Push**: `NotifyProfileUpdated()` pushes `POST /api/profile` once when `SettingsOverlay` closes with unsynced profile changes.
  4. **Account Linking (`LinkAccountBlocking(sync_code, out_summary)` / `RequestAccountLink(sync_code)`)**: Calls `POST /api/account/link` (`mode: "link"`), validates `200 OK` (handles `404 sync_code_not_found` cleanly without overwriting local `sync_code`!), commits new `sync_code` + merges cloud archive, and pushes any superior local scores.
  5. **30-Second TTL Leaderboard Cache + 3-Second Manual Refresh Cooldown**:
     - Cache keyed by `(scope, game_id_or_overall, map_size, speed_tier, accel_bps)`.
     - `static constexpr int kLeaderboardCacheTtlSec = 30;`
     - `static constexpr int kManualRefreshCooldownSec = 3;`
     - `GetOverallLeaderboardCached(scope, out_snapshot)` and `GetGameLeaderboardCached(game_id, scope, params, out_snapshot)` return immediately without blocking (for 60 FPS rendering).
     - `RequestLeaderboardRefresh(key, bool force)`:
       - If `!force` and cache age `< 30s`: no-op (zero HTTP traffic!).
       - If `force` and elapsed since last fetch `< 3s`: rejected with `cooldown_active = true` (prevents key-mash spam).
       - Otherwise marks slot `is_loading = true` and wakes worker thread to fetch asynchronously!
  6. **Strict 2.0s Watchdog Timeout & Circuit Breaker**: Retained from v1.0 for every WinHTTP / curl request; offline failures never freeze the UI.

---

### 5.5 `inline-text-input` — `TerminalDriver::PollTextEvent`

- Add lightweight struct in `src/engine/TerminalDriver.h`:
  ```cpp
  enum class TextEventType {
      None = 0,
      Char,       // UTF-8 printable character(s) in `utf8`
      Backspace,
      Enter,
      Escape,
      DeleteAll   // Ctrl+U
  };

  struct TextInputEvent {
      TextEventType type = TextEventType::None;
      std::string utf8; // 1..4 bytes UTF-8 when type == Char
  };
  ```
- `bool TerminalDriver::PollTextEvent(TextInputEvent& out);`
  - **Windows**: Non-blocking `PeekConsoleInputW` / `ReadConsoleInputW` on `STD_INPUT_HANDLE`:
    - Ignores non-key / key-up events.
    - Maps `VK_RETURN → Enter`, `VK_ESCAPE → Escape`, `VK_BACK → Backspace`, `Ctrl+U → DeleteAll`.
    - Handles UTF-16 BMP characters & surrogate pairs via `WideCharToMultiByte(CP_UTF8, ...)` for full ASCII + CJK Chinese + URL punctuation support (`https://...`, `RETRO-...`, Chinese nicknames!).
  - **POSIX**: Non-blocking `read(STDIN_FILENO, ...)`:
    - Decodes 1..4 byte UTF-8 sequences cleanly; ignores escape arrows (`ESC [ ...`) vs bare `ESC`; handles `\r`/`\n`, `0x7f`/`0x08`, `0x15` (`Ctrl+U`).
- **Isolation Guarantee**: Gameplay loops and non-editing menus keep calling `PollKey()` unchanged — zero risk to Mario/Tetris/Dino/Snake input responsiveness!

---

### 5.6 `settings-account-ui` — Account & Cloud Section in `SettingsOverlay`

- **Row Structure (`SettingsOverlay::Row`)**:
  Insert an **Account & Cloud** section at the top of `SettingsOverlay` using explicit enum constants (and update existing tests in `src/main.cpp` to reference enum names instead of raw magic integers!):
  - `RowNickname`: Displays player nickname; `Enter` enters inline text edit mode (max 24 UTF-8 bytes, shows blinking cursor `_`, `Enter` saves & marks profile dirty, `Esc` cancels).
  - `RowSyncCode`: Displays masked Sync Code (`RETRO-****-XXXX`; `Left/Right` toggles full reveal vs masked); `Enter` opens inline Sync Code input to **Link / Recover** another device's cloud account (`RETRO-XXXX-XXXX`), showing immediate feedback (`Linking...` → `Account Linked & Merged!` or `Sync Code Not Found`).
  - `RowCloudEndpoint`: Displays configured URL / `OFFICIAL` / `OFFLINE`; `Enter` opens inline URL editor (accepts `http://...`, `https://...`, or empty/`offline` to switch to Local-Only).
  - `RowSyncNow`: Displays live state (`ONLINE / SYNCING / OFFLINE / LOCAL-ONLY` + pending count); `Enter` triggers immediate bidirectional sync.
  - Followed by existing Preference, Tuning, Reset Tuning, Key Bindings, and Reset Key Bindings rows.
- **Batched Push on Close**:
  - `SettingsOverlay` tracks `bool profile_changed_ = false;` whenever nickname, language, theme, audio mute, CRT scanlines, free ghost toggle, tuning, or keybindings change.
  - When `SettingsOverlay::Close()` runs (or host detects transition open → closed), `LocalDatabase::MarkProfileDirty()` + `CloudSyncWorker::NotifyProfileUpdated()` fires **once** (no spam while stepping through options!).
- **Host Loop Integration (`main.cpp`)**:
  - When `settings.IsEditingText()` is true, `RunAsciiLobby` and `RunGameSession` poll `driver.PollTextEvent(ev)` and forward to `settings.HandleTextEvent(ev, canvas)` instead of `PollKey()`, suppressing global hotkeys (like `Tab`, `T`, `G`, `Q`) while typing!

---

### 5.7 `leaderboard-datacenter-ui` — Full-Screen `LeaderboardCenter` (6 Tabs + Personal Matrix)

Create `src/ui/LeaderboardCenter.h/.cpp`, opened from `AsciiLobby` via `[L]`:

#### A. Layout & Navigation
- **Top Tab Bar** (switch via `Left`/`Right`, `A`/`D`, or number keys `1`–`6`):
  1. **`[1] 总榜 / OVERALL`** — Plan-A relative-to-top1 overall leaderboard (`0..1000`, 25% per game).
     - Columns: `RANK | PLAYER | OVERALL | DINO | SNAKE | TETRIS | MARIO` (compact terminals hide breakdown columns gracefully via `DisplayWidthUtf8` & `TruncateUtf8Cols`).
     - Highlights current player's row; if player is outside Top N, pins `MY RANK` bar at the bottom of the table.
  2. **`[2] 小恐龙 / DINO`**, **`[3] 贪吃蛇 / SNAKE`**, **`[4] 方块 / TETRIS`**, **`[5] 马里奥 / MARIO`**:
     - Default filter: **Standard Ranked Config** (`[标准: Med / 1.0x]` / Dino `[标准: M地图 / Med / 1.0x]`).
     - Filter hotkeys (on game tabs):
       - `[M]` (Dino only): cycle Map Size filter (`Medium → Small → Large`)
       - `[S]`: cycle Speed Tier filter (`Medium → Low → High → Extra High`)
       - `[F]`: cycle Accel α filter (`1.0x → 0.0x → 0.5x → 0.75x → 1.25x → 1.5x → 2.0x → 2.5x → 3.0x`)
       - `[0]`: instant reset back to Standard Ranked filter.
     - Columns: `RANK | PLAYER | SCORE | PLAYS | COINS` (+ `CLR` badge for Mario).
  3. **`[6] 我的数据 / MY DATA`** (Personal Data Center):
     - **Top Profile Card**: Nickname, Public ID (`#A3F9C21B`), Cloud Status (`ONLINE/OFFLINE/LOCAL-ONLY`), Last Sync Time, Total Lifetime Plays & Total Coins, Weekly Reset Countdown (`本周剩余: Xd Yh`).
     - **Interactive Parameter High-Score Matrix**:
       - Game selector (`W`/`S` or `[Tab]` / `[G]` inside My Data, or `Up`/`Down` to select Game + Map Size):
         - For **Dino**: choose Map Size (`Small 80×44` / `Medium 120×54` / `Large 160×64`), renders **4 rows (Low / Med / High / XHigh) × 9 columns (0.0x .. 3.0x)** grid displaying personal lifetime PB in each cell (`-` if unplayed, highlighted badge for current Standard cell `[Med/1.0x]`). On narrow terminals (`< 96` cols), allows horizontal window paging of the 9 α columns with clean `< ... >` indicators.
         - For **Snake / Tetris**: renders **4 rows × 9 columns** PB grid (under `Default` map).
         - For **Mario**: renders clean career vs. weekly card (`All-Time Best`, `Weekly Best`, `Stage Cleared: YES/NO`, `Plays`, `Coins`).
       - **Custom Non-Preset α Overflow Line**: If the player recorded any CLI non-preset α (e.g., `1.37x`), lists them compactly below the grid (`Other α: Med/1.37x=920 ...`) so zero records are ever hidden.
- **Shared Controls on Leaderboard Tabs (1–5)**:
  - `[W]` / `[Tab]`: Toggle Scope **`本周榜 (WEEKLY)` ↔ `历史总榜 (ALL-TIME)`**.
  - `[R]`: Force refresh current tab from cloud (respects 3s cooldown; shows toast if in cooldown).
  - `[Esc]` / `[L]` / `[Q]`: Close and return to Lobby.
- **Header Status & Countdown**:
  - Shows active week (`2026-W51 · 重置倒计时 2天05时` / `Reset in 2d 05h`), cache freshness (`Cached 12s ago` / `Syncing...` / `Offline - Local Only`).
  - When offline or unconfigured, gracefully renders local personal stats & `[My Data]` matrix in full fidelity and shows a clear bilingual hint on cloud leaderboard tabs instead of errors or hangs.

#### B. CLI Mirrors (`src/main.cpp`)
- `retro rank [overall|dino|snake|tetris|mario] [--scope weekly|alltime] [--map <s|m|l>] [--speed <tier>] [--accel <alpha>]`
- `retro stats [dino|snake|tetris|mario]` — prints lifetime/weekly stats & ASCII table of the `Map → Speed × Accel` matrix in terminal stdout.
- `retro account [show | link <RETRO-XXXX-XXXX>]`
- `retro sync` — executes full bidirectional sync (pull+merge + push profile + push pending param records) and prints concise table.

---

## 6. Code Style & Architectural Conventions

- Follow `namespace retro`, `PascalCase` classes/methods, `snake_case_` private members, `kPascalCase` constants.
- Zero external C++ third-party libraries (hand-written safe JSON parser/builder in `CloudSyncWorker.cpp` / `LocalDatabase.cpp`, strict buffer bounds, zero exceptions leaking across threads).
- All user-facing TUI strings MUST go through `I18n` (`Tr(...)` or `TrPick(en, zh)`) and respect UTF-8 display column width (`DisplayWidthUtf8` / `TruncateUtf8Cols`) — never split CJK double-width characters across box borders.
- Pure C++17 portable code except explicit `#if defined(_WIN32) || defined(_WIN64)` blocks in `TerminalDriver.cpp`, `LocalDatabase.cpp`, and `CloudSyncWorker.cpp`.

---

## 7. Testing Strategy

Extend `.\retro.exe --test-all` (keeping **100% of existing v1.0.x / v1.1.0 / v1.2.0 assertions green**) with dedicated `[v1.3.0]` automated test suites:

1. **`RunCloudTypesAndWeekSelfTest()`**:
   - UTC+8 ISO week rollover boundary tests (Sunday 23:59:59 UTC+8 vs Monday 00:00:00 UTC+8, year boundary week 52/53/01, countdown bounds `1..604800`).
   - `RunParamKey` normalization, `IsStandardRankedConfig`, `SyncCode` format generator & validator (valid/lowercase/invalid/ambiguous chars).
2. **`RunPersonalMatrixAndProfileMergeSelfTest()`**:
   - Additive schema upgrade on a pre-populated v1.2.0 DB (verifies legacy `leaderboards` migrates into standard `personal_records`).
   - Sparse `SaveRunRecord` across Dino (`small/medium/large` × speeds × preset & non-preset `1.37x`), Snake, Tetris, Mario (`cleared` flag).
   - `ExportProfileSnapshot()` excludes secrets (`sync_code`, `cloud_api_key`, `cloud_endpoint`) and daily/ghost tables.
   - `MergeCloudArchive()`: verifies `MAX` merge preserves higher local AND higher cloud records across devices, LWW preference merge applies newer cloud config and rejects older cloud config.
3. **`RunLeaderboardCenterAndSettingsAccountSelfTest()`**:
   - `SettingsOverlay` inline text editing via synthetic `TextInputEvent` stream (UTF-8 Chinese nickname, Backspace, Escape cancel, Sync Code validation, Cloud Endpoint edit, dirty flag set on close).
   - `LeaderboardCenter` tab switching (`1..6`), Weekly/All-Time toggle, Dino map/speed/accel parameter filters, `[My Data]` 2D matrix rendering with non-preset α overflow on both `120×80` wide and `60×26` compact viewports in EN and ZH without crash/overflow.
   - 30s cache TTL hit (no redundant request) & 3s manual refresh cooldown enforcement.
4. **End-to-End Cloud HTTP Self-Test (`retro.exe --test-cloud <mock_url>`)**:
   - Provide a tiny standalone zero-dependency test mock server (or Node script mirroring `cloud/src/index.ts` Plan-A math & D1 semantics) and verify:
     - `GET /api/health`
     - Multi-device `POST /api/account/link` (`ensure` + `link` + `404` on bad code + cross-device merge)
     - `POST /api/profile` (nickname & preference LWW sync)
     - `POST /api/score` (standard & custom params, weekly & lifetime updates)
     - `GET /api/leaderboard/overall` (verifies Plan-A exact math: e.g., Player A Dino=2000/2000→1000, Mario=0→0 → overall 250; Player B Dino=1000/2000→500, Mario=16000/16000→1000 → overall 375!)
     - `GET /api/leaderboard/game` (weekly vs alltime, standard vs custom param filter, `sync_code` never leaked in public response)
     - 2.0s hard timeout guard & offline graceful fallback.

---

## 8. Boundaries

- **Always**:
  - Work strictly on branch `version_1.3.0`.
  - Run `cmd /c build.bat` and `.\retro.exe --test-all` after every vertical slice.
  - Execute a full 5-dimension **Auto Code Review** (prefer `code-reviewer` subagent + `code-review-and-quality` skill) after implementation, fixing all `Critical` and `Required` findings to zero before reporting completion (per `GEMINI.md` Section 7.2).
  - Verify `node --check cloud/src/index.ts` (and `npm run typecheck` if deps installed).
- **Ask First**:
  - **NEVER** run `git commit` or `git push` without explicit user instruction (per `GEMINI.md` Section 8.1).
  - Never hardcode personal Cloudflare credentials or secrets into tracked files.
- **Never**:
  - Sync `daily_records` or `ghost_replays` to the cloud (explicitly excluded).
  - Expose `sync_code` or `cloud_api_key` in any public leaderboard API response or terminal log without masking.
  - Block the 60 FPS game loop or lobby render loop on network I/O.
  - Break or weaken existing `v1.0.x ~ v1.2.0` tests or gameplay physics.

---

## 9. Success Criteria (Definition of Done for v1.3.0)

- [ ] `cmd /c build.bat` builds cleanly with zero warnings/errors and produces standalone zero-DLL `retro.exe`.
- [ ] `.\retro.exe --test-all` passes 100% (all historical suites + all new `v1.3.0` assertions).
- [ ] Local mock HTTP E2E run of `.\retro.exe --test-cloud <url>` passes 100% (covering Plan-A overall math, weekly/alltime game leaderboards, param filtering, cross-device `sync_code` linking, profile LWW merge, and 2.0s timeout).
- [ ] `cloud/src/index.ts` and `cloud/schema.sql` pass syntax/type checks with zero `sync_code` leaks on public endpoints and exact UTC+8 Monday 00:00 week rollover.
- [ ] In `[O]` Settings, user can inline-edit Nickname (ASCII/UTF-8), view/link Sync Code, configure Cloud Endpoint, and trigger Sync Now; closing Settings sends at most 1 batched profile push.
- [ ] In Lobby `[L]`, dedicated 6-tab `LeaderboardCenter` renders Overall (Plan-A), 4 per-game Weekly/All-Time leaderboards with param filter, and `[My Data]` interactive `Game → Map Size → Speed × Accel` PB matrix smoothly in both EN and ZH (wide & compact terminals), with 30s TTL cache + `[R]` 3s-cooldown force refresh.
- [ ] `docs/CLOUD_DEPLOY.md` provides complete, crystal-clear manual deployment instructions for Cloudflare Workers + D1.
- [ ] Five-dimension Code Review completed with 0 unresolved `Critical`/`Required` issues.

---

## 10. Out of Scope (Deferred)

- **Daily Challenge Cloud Sync & Cloud Ghost BLOBs**: Explicitly excluded for `v1.3.0`; `daily_records` and `.rghost` remain local-only.
- **Formal Password / OAuth Authentication & Heavy Anti-Cheat**: Out of scope for friend-circle open-source demo.
- **Previous-Week Archive Browser UI**: `weekly_records` naturally preserves past weeks in D1 SQL for future browsing, while `v1.3.0` UI focuses on `Current Week (WEEKLY)` and `All-Time (ALL-TIME)`.
