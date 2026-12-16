# Spec: Terminal Retro Arcade — v1.1.0 (Daily Seed & Ghost Race)

> **Version**: `v1.1.0`  
> **Working Branch**: `version_1.1.0`  
> **Status**: Implemented & Verified (`build.bat` + `retro.exe --test-all` 100% PASS)  
> **Capability Map**: [spec/capability-map-v1.1.0.md](capability-map-v1.1.0.md)  
> **Decision One-Pager**: [docs/ideas/daily-seed-ghost-race.md](../docs/ideas/daily-seed-ghost-race.md)

---

## 1. Objective

Add **Daily Seed Challenges**, **15Hz Trajectory Ghost Racing**, and **Zero-Server `.rghost` Friend Sharing** to **Terminal Retro Arcade** while preserving its zero-dependency C++17 static binary, Local-First SQLite architecture, 60 FPS terminal rendering, and 100% compatibility with existing `v1.0.2` Free Play gameplay and tests.

### Core User Goals
1. **Fair Daily & Custom Seed Challenges**: Friends running `retro daily <game>` (defaulting to today's `YYYY-MM-DD` seed) or `--seed <word>` experience the exact same deterministic RNG sequence in Tetris, Dino, and Snake (and the same classic 1-1 speedrun track in Mario), independent of terminal window dimensions.
2. **Drift-Free 15Hz Trajectory Ghost Racing**: Avoid variable-`dt` / real-time key-polling desync by recording compact 15Hz state trajectories and rendering smooth 60 FPS interpolated ghosts:
   - **Mario & Dino**: Non-intrusive translucent/tinted ghost silhouette racing alongside the player + live HUD lead/lag indicator.
   - **Tetris & Snake**: Live HUD ghost pace comparison bar (`VS [Name]: +420` / `-180`) comparing current score against the ghost's score at the same elapsed timestamp.
3. **Zero-Server Friend Competition (`.rghost` Files)**: After any run, press `X` on the Game Over / Stage Clear screen to export a compact `.rghost` file (~1–15 KB with CRC32 integrity check), send it directly in chat, and let friends race your ghost via `retro <game> --ghost <file.rghost>` (automatically adopting the ghost's embedded seed).
4. **Clean Mode Separation**: Ghost racing is **enabled by default in `DAILY` mode**, and **disabled by default in `FREE` mode**, with a persistent toggle in `SettingsOverlay` (`Free-Mode PB Ghost: OFF / ON`) for players who want to race their all-time PB in free play.

---

## 2. Tech Stack

- **Language**: C++17 (GCC MinGW-w64 / Clang / MSVC compatible)
- **Storage**: Embedded SQLite3 (`src/db/sqlite3.c/.h`, WAL mode) — strictly additive tables only
- **Serialization**: Custom compact little-endian binary format (`RGH1`) + built-in IEEE CRC32 (zero third-party libs)
- **External Dependencies**: **None** (zero runtime DLLs, zero external assets, zero cloud requirement)

---

## 3. Commands

```powershell
# Windows Static Build (zero DLL deps -> build/retro.exe & retro.exe)
cmd /c build.bat

# Cross-Platform CMake Build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Full Offline Automated Self-Test Suite (all v1.0.x + v1.1.0 assertions)
.\retro.exe --test-all

# New v1.1.0 CLI Commands
.\retro.exe daily dino                              # Today's Daily Challenge (auto-loads today's PB ghost if present)
.\retro.exe daily snake --seed lunch                # Custom-seed friend challenge
.\retro.exe daily tetris --ghost .\alice.rghost     # Race friend's ghost on its seed
.\retro.exe mario --ghost .\alice.rghost            # Shorthand: auto-adopts ghost's game/seed and starts ghost race
.\retro.exe ghost info .\alice.rghost               # Inspect .rghost metadata & verify CRC32 integrity
```

---

## 4. Project Structure

```text
spec/
├── capability-map-v1.1.0.md       # v1.1.0 module boundaries & build order
└── SPEC-v1.1.0.md                 # This specification
src/
├── engine/
│   ├── GhostReplay.h/.cpp         # [NEW] RunMode, ChallengeConfig, Seed hash, 15Hz Recorder/Player, RGH1 + CRC32
│   ├── I18n.h/.cpp                # Add bilingual strings for Daily Mode, Ghost Pace, Export toast, Settings row
│   └── TerminalCanvas.h/.cpp      # Helper for alpha-blended ghost pixel tinting (if needed)
├── db/
│   └── LocalDatabase.h/.cpp       # Additive tables (daily_records, ghost_replays) + CRUD + PB comparator
├── ui/
│   └── SettingsOverlay.h/.cpp     # Add "Free-Mode PB Ghost: OFF/ON" persisted setting
├── lobby/
│   └── AsciiLobby.h/.cpp          # Add [D] Daily Mode toggle, today's seed banner & daily PB display
├── games/
│   ├── IGame.h                    # Optional virtual ConfigureChallenge / SetGhostReplay / Export hooks
│   ├── dino/DinoGame.h/.cpp       # Deterministic RNG + fixed daily spawn X + ghost Dino silhouette & pace HUD
│   ├── snake/SnakeGame.h/.cpp     # Deterministic RNG + locked 36x18 daily grid + ghost pace HUD
│   ├── tetris/TetrisGame.h/.cpp   # Deterministic 7-Bag RNG + ghost pace HUD
│   └── mario/MarioGame.h/.cpp     # Speedrun elapsed timer + ghost Mario silhouette + time/distance HUD
└── main.cpp                       # CLI routing (daily, --seed, --ghost, ghost info), host ghost wiring & --test-all
```

---

## 5. Module Specifications & Acceptance Criteria

### 5.1 `ghost-core` — Seed Derivation, 15Hz Trajectory Engine & `.rghost` Format

- **Challenge Configuration**:
  - `enum class RunMode : uint8_t { Free = 0, Daily = 1 };`
  - `struct ChallengeConfig { RunMode mode = RunMode::Free; std::string seed_key; uint32_t seed_value = 0; bool ghost_enabled = false; };`
  - `std::string GetTodaySeedKey()` returns local calendar date `"YYYY-MM-DD"`.
  - `uint32_t DeriveChallengeSeed(const std::string& game_id, const std::string& seed_key)` computes a deterministic FNV-1a 32-bit hash of `game_id + ":" + seed_key` (if result is `0`, fallback to `0x9E3779B9u`).
- **Trajectory Data Model**:
  - `struct GhostSample { uint32_t time_ms = 0; float x = 0.0f; float y = 0.0f; int32_t score = 0; uint8_t state = 0; uint8_t flags = 0; };`
  - `struct GhostReplay`:
    - `uint8_t format_version = 1;`
    - `std::string game_id;` (`"dino"`, `"snake"`, `"tetris"`, `"mario"`)
    - `std::string seed_key;` (e.g. `"2026-12-16"`, `"lunch"`, or `"free"`)
    - `uint32_t seed_value = 0;`
    - `std::string player_name;` (sanitized UTF-8, max 24 bytes)
    - `int32_t final_score = 0;`
    - `uint32_t duration_ms = 0;`
    - `bool cleared = false;` (used primarily by Mario 1-1 flagpole clear)
    - `std::vector<GhostSample> samples;`
- **Recorder & Player**:
  - `GhostRecorder`: samples at **15 Hz** (`kSampleIntervalMs = 66` ms), always records `t = 0` start sample and final sample upon `Finish(...)`; hard cap `kMaxSamples = 18000` (~20 min) to bound memory safely.
  - `GhostPlayer`: `SampleAt(uint32_t time_ms)` performs `std::lower_bound` binary search + linear interpolation on `x`, `y`, `score`, while taking step-wise `state`/`flags` from the preceding sample. Clamps cleanly at start/end and exposes `IsFinished(time_ms)`.
- **Compact `.rghost` Binary Format (`RGH1`)**:
  - Little-endian layout:
    1. Magic `"RGH1"` (4 bytes) + `uint8_t version` (`1`) + `uint8_t cleared` + `uint16_t reserved`
    2. Length-prefixed strings (`uint8_t len` + bytes): `game_id`, `seed_key`, `player_name`
    3. `uint32_t seed_value`, `int32_t final_score`, `uint32_t duration_ms`, `uint32_t sample_count`
    4. Per sample (12 bytes each): `uint16_t delta_ms` (clamped `0..65535`), `int16_t x_q4` (fixed-point `round(x * 16)`), `int16_t y_q4`, `int32_t score`, `uint8_t state`, `uint8_t flags`
    5. Trailing `uint32_t crc32` computed over all preceding bytes.
  - Default export directory: `<LocalDatabase dir>/ghosts/<game_id>_<safe_seed>_<score>.rghost` (auto-created if missing).
- **Acceptance Criteria**:
  1. `DeriveChallengeSeed("tetris", "2026-12-16")` returns identical non-zero `uint32_t` across calls and distinct values for different games or dates.
  2. Recording a synthetic 3-second trajectory at 60 FPS yields ~45–47 samples, and `SampleAt()` interpolates intermediate coordinates within `0.1 px` tolerance.
  3. `Serialize()` → `Deserialize()` round-trips metadata & samples losslessly (within fixed-point `1/16 px` quantization); flipping any single byte or truncating the buffer causes `Deserialize()` to return `false` cleanly without throwing or crashing.

---

### 5.2 `ghost-storage` — Additive SQLite Tables & PB Rules

- **Additive Schema (in `LocalDatabase::InitSchema()`)**:
  ```sql
  CREATE TABLE IF NOT EXISTS daily_records (
      seed_key     TEXT NOT NULL,
      game_id      TEXT NOT NULL,
      high_score   INTEGER NOT NULL DEFAULT 0,
      best_time_ms INTEGER NOT NULL DEFAULT 0,
      cleared      INTEGER NOT NULL DEFAULT 0,
      play_count   INTEGER NOT NULL DEFAULT 1,
      updated_at   DATETIME DEFAULT CURRENT_TIMESTAMP,
      PRIMARY KEY (seed_key, game_id)
  );

  CREATE TABLE IF NOT EXISTS ghost_replays (
      scope_key    TEXT NOT NULL,     -- 'pb' or 'daily:<seed_key>'
      game_id      TEXT NOT NULL,
      player_name  TEXT NOT NULL DEFAULT 'RetroGeek',
      final_score  INTEGER NOT NULL DEFAULT 0,
      duration_ms  INTEGER NOT NULL DEFAULT 0,
      cleared      INTEGER NOT NULL DEFAULT 0,
      blob         BLOB NOT NULL,
      updated_at   DATETIME DEFAULT CURRENT_TIMESTAMP,
      PRIMARY KEY (scope_key, game_id)
  );
  ```
- **PB Comparison Rules (`IsBetterRun`)**:
  - **Mario**: `cleared == true` always beats `cleared == false`; if both cleared, **shorter `duration_ms`** wins (tie-break: higher `final_score`); if neither cleared, higher `final_score` wins.
  - **Dino / Snake / Tetris**: higher `final_score` wins (tie-break: shorter `duration_ms`).
- **Settings Config**:
  - `local_inventory["ghost_in_free_mode"]`: `"0"` (default `OFF`) or `"1"` (`ON`).
- **Acceptance Criteria**:
  1. Opening an existing `v1.0.2` SQLite database upgrades seamlessly without altering `users`, `leaderboards`, `local_inventory`, or `sync_queue`.
  2. Saving a better daily/PB ghost replaces the stored BLOB; saving a worse run preserves the existing PB ghost while still incrementing `daily_records.play_count`.
  3. Mario PB comparison prefers a 38s clear (score 12000) over a 45s clear (score 15000), and prefers any clear over an uncleared run.

---

### 5.3 `daily-games` — Deterministic Seeding, Ghost Rendering & Export Across 4 Games

- **`IGame` Interface Extensions** (all defaulted to preserve backward compatibility):
  ```cpp
  virtual void ConfigureChallenge(const ChallengeConfig& cfg) { (void)cfg; }
  virtual void SetGhostReplay(const GhostReplay* ghost) { (void)ghost; }
  virtual bool HasExportableGhost() const { return false; }
  virtual bool ExportLastGhost(std::string& out_path) const { (void)out_path; return false; }
  virtual void SetGhostVisible(bool visible) { (void)visible; }
  virtual bool IsGhostVisible() const { return false; }
  ```
- **Per-Game Determinism & Fairness**:
  - **Tetris (`TetrisGame`)**: When `mode == RunMode::Daily`, `Reset()` seeds `rng_` with `cfg.seed_value` before `InitBag()`, guaranteeing identical 7-Bag piece sequences on all terminals.
  - **Dino (`DinoGame`)**: When `mode == RunMode::Daily`, `Reset()` seeds `rng_` with `cfg.seed_value` and spawns obstacles from a fixed logical distance (`kDailyObstacleSpawnX = 120.0f` instead of `canvas_w_`), guaranteeing identical obstacle type & timing cadence across `120×80` and `80×50` viewports.
  - **Snake (`SnakeGame`)**: When `mode == RunMode::Daily`, locks logical grid to standard `36×18` (72×36 px, fits cleanly even on compact 80×25 terminals; gracefully clamped only if physical canvas is even smaller), centers it, and seeds `rng_` with `cfg.seed_value` so apples & golden apples spawn at identical grid coordinates.
  - **Mario (`MarioGame`)**: Keeps classic World 1-1 map unmodified; tracks exact `run_elapsed_ms_` (stops ticking upon touching the flagpole so finish time is pure speedrun time).
- **Ghost Visualization & UX**:
  - **Blend Helper**: Draw ghost sprites with soft alpha blending (`45%` cyan `{90, 235, 255}` tint for friend/external ghosts or soft gold `{255, 215, 95}` for own PB ghost) onto `TerminalCanvas` *before* drawing the live player sprite so the live player always renders cleanly on top.
  - **Mario**: Ghost Mario silhouette rendered in world space `(sample.x - camera_x_, sample.y + render_offset_y_)` with synced facing & run/jump pose; HUD shows `GHOST [Name]` + real-time lead/lag (`+14m` / `-8m`, or finish time delta).
  - **Dino**: Ghost Dino silhouette rendered at `(dino_x_, sample.y)` with synced jump/duck posture; HUD shows `VS [Name]: +120` / `-45`.
  - **Tetris & Snake**: Compact HUD pace line comparing live score vs `GhostPlayer::SampleAt(elapsed_ms).score` (`VS [Name]: +340` in green / `-120` in amber-red).
  - **Ghost Visibility Toggle & Customizable Hotkeys**: Add three new customizable actions to `KeyBindings` & `SettingsOverlay` (and display dynamically in `ManualOverlay`):
    - `ActionId::ToggleDailyMode` (default `D` in Lobby): switch between Free Play and Daily Challenge.
    - `ActionId::ToggleGhost` (default `V` in-game): show/hide the ghost overlay without interrupting recording.
    - `ActionId::ExportGhost` (default `X` on settlement): export `.rghost` to `<LocalDatabase dir>/ghosts/` (`%LOCALAPPDATA%\RetroArcade\ghosts\` on Windows, `~/.local/share/retro/ghosts/` on POSIX).
  - **One-Key Export with Full Path Reminder**: On Game Over / Stage Clear, if a valid recorded trajectory exists, HUD displays `[<ExportKey>] Export .rghost` (`[<ExportKey>] 导出幽灵 .rghost`); pressing it writes `<db_dir>/ghosts/<game>_<seed>_<score>.rghost`, plays `SfxId::MenuSelect`, and displays a clear bilingual confirmation banner **showing the full exported directory/file path** so the player can immediately locate and share it.
- **Acceptance Criteria**:
  1. Running `TetrisGame`, `DinoGame`, and `SnakeGame` in `RunMode::Daily` with the same `seed_value` on both `120×80` and `80×50` canvases yields identical initial 7-Bag sequence, identical Dino obstacle sequence, and identical Snake initial apple positions.
  2. Running `MarioGame` and `DinoGame` with an active `GhostReplay` renders ghost pixels cleanly without crashing at screen boundaries or interfering with live player collision/physics.
  3. Exporting a ghost produces a valid `.rghost` file that `GhostReplay::LoadFromFile()` reads back with matching game ID, seed, score, and non-empty samples.

---

### 5.4 `daily-lobby-cli` — Lobby Daily Mode, Settings Toggle, CLI & Self-Tests

- **Lobby (`AsciiLobby`)**:
  - Press `D` to toggle `LobbyMode::Free` ↔ `LobbyMode::Daily` (persisted only in-session, starts in `Free` by default to keep familiar landing UX).
  - In `Daily` mode:
    - Header shows bright badge `[DAILY CHALLENGE: YYYY-MM-DD]` (`[每日同种挑战: YYYY-MM-DD]`).
    - Preview panel displays today's best score/clear time from `daily_records` and whether today's PB ghost is ready (`[PB GHOST READY]` / `[今日幽灵就绪]`).
    - Launching any cartridge starts it with `RunMode::Daily`, today's `seed_key`, and auto-loaded `daily:<YYYY-MM-DD>` PB ghost (if present).
- **Settings (`SettingsOverlay`)**:
  - Add toggle row `Free-Mode PB Ghost: OFF / ON` (`自由模式 PB 幽灵: 关闭 / 开启`) backed by `local_inventory["ghost_in_free_mode"]`.
  - In `Free` mode, host loads the `"pb"` ghost only when `ghost_in_free_mode == "1"` (or when `--ghost <file>` is explicitly passed via CLI).
- **CLI Dispatch (`src/main.cpp`)**:
  - `retro daily <dino|snake|tetris|mario> [--seed <str>] [--ghost <path>]`
  - `retro <dino|snake|tetris|mario> [--seed <str>] [--ghost <path>]`
    - When `--ghost <path>` is provided: load and validate `.rghost` first; if file is missing/corrupted or `game_id` mismatches the requested game, print a clear localized error message and exit non-zero cleanly. If `--seed` is omitted, automatically adopt the `.rghost` file's `seed_key` & `seed_value` in `RunMode::Daily` so the player immediately races on the exact same seed!
  - `retro ghost info <path>`: validate CRC32 and print game, seed, player name, final score, duration, clear status, and sample count.
- **I18n (`src/engine/I18n.h/.cpp`)**:
  - Add all new `TextId` entries in both English and Chinese; zero hardcoded English-only strings in new UI.

---

## 6. Code Style & Architectural Conventions

- Follow existing `namespace retro`, `PascalCase` types/methods, `snake_case_` members, `kPascalCase` constants.
- Keep `GhostReplay` pure C++17 with zero platform-specific headers (portable across Windows/Linux/macOS).
- Example ghost blending helper pattern:
  ```cpp
  Pixel BlendGhost(Pixel base, Pixel tint) {
      return {
          static_cast<uint8_t>((base.r * 55 + tint.r * 45) / 100),
          static_cast<uint8_t>((base.g * 55 + tint.g * 45) / 100),
          static_cast<uint8_t>((base.b * 55 + tint.b * 45) / 100),
      };
  }
  ```

---

## 7. Testing Strategy

Extend `.\retro.exe --test-all` with dedicated headless `[v1.1.0]` test blocks (keeping all existing `v1.0.2` assertions untouched and 100% green):
1. **`TestGhostCore()`**: Seed determinism, 15Hz sampling & cap, `SampleAt()` linear interpolation, `RGH1` serialize/deserialize round-trip, single-bit corruption & truncation CRC32 rejection, file save/load round-trip.
2. **`TestGhostStorage()`**: Additive SQLite schema creation, `daily_records` & `ghost_replays` CRUD, Mario clear/time/score PB ranking, score-game PB ranking, `ghost_in_free_mode` default `OFF` & toggle persistence.
3. **`TestDailyDeterminismAndGhosts()`**: Cross-viewport (`120×80` vs `80×50`) deterministic verification for Tetris 7-Bag, Dino obstacle spawns, and Snake `36×18` apples; Mario & Dino ghost rendering & export round-trip; Tetris & Snake pace delta checks.
4. **`TestDailyLobbyAndSettings()`**: `AsciiLobby` `D` Daily mode toggle & render in EN/ZH; `SettingsOverlay` `Free-Mode PB Ghost` toggle persistence; `I18n` completeness check covering all new `TextId` entries.

---

## 8. Boundaries

- **Always**:
  - Work strictly on branch `version_1.1.0` (per [GEMINI.md](../GEMINI.md) Section 8.5–8.6).
  - Run `cmd /c build.bat` and `.\retro.exe --test-all` after each vertical slice.
  - Keep `retro.exe` zero-dependency static with zero external assets.
- **Ask First**:
  - Any `git commit` or `git push` (per [GEMINI.md](../GEMINI.md) Section 8.1 — never commit/push without explicit user instruction).
  - Any modification to existing SQLite tables (`users`, `leaderboards`, `local_inventory`, `sync_queue`) or `cloud/` Worker code.
- **Never**:
  - Alter `RunMode::Free` default physics, scoring, or RNG behavior when ghost is disabled.
  - Remove or weaken existing `v1.0.2` `--test-all` assertions.

---

## 9. Success Criteria (Definition of Done for v1.1.0)

- [x] `cmd /c build.bat` builds cleanly with zero warnings/errors and produces standalone static `retro.exe`.
- [x] `.\retro.exe --test-all` passes 100% (all existing `v1.0.2` assertions + all new `v1.1.0` assertions).
- [x] Same daily/custom seed produces identical Tetris 7-Bag, Dino obstacle stream, and Snake `36×18` apple sequence across different terminal sizes.
- [x] Mario & Dino display smooth, non-obstructive 60 FPS interpolated ghost silhouettes in Daily mode (and when enabled in Free mode); Tetris & Snake display accurate live ghost pace deltas.
- [x] Pressing `X` on Game Over / Stage Clear exports a valid `.rghost` file to `<db_dir>/ghosts/` with a full-path reminder; running `retro <game> --ghost <file>` or `retro ghost info <file>` loads and races it cleanly; corrupted files fail safely with a clear message.
- [x] `AsciiLobby` supports pressing `D` to switch Daily mode; `SettingsOverlay` persists `Free-Mode PB Ghost` (default `OFF`) and supports rebinding `D/V/X`; all new UI renders cleanly in both EN and ZH.

---

## 10. Out of Scope (Deferred)

- **Cloudflare D1 Daily Leaderboard & Auto-#1 Ghost Sync (`v1.1.x` / `v1.2.0`)**: Deferred to keep `v1.1.0` zero-ops and shippable in 1–2 days.
- **Clipboard Base64 Ghost Share Code**: Deferred per user selection of `.rghost` file exchange.
- **Deterministic Input-Stream Replay**: Explicitly excluded due to variable `dt` & hardware key-polling desync risk.
- **Mario Randomized Daily Terrain**: Classic World 1-1 preserved for pure speedrun ghost racing.

---

## 11. Resolved Decisions (Approved by User)

1. **`.rghost` Export Path & User Reminder**: Export by default to `<LocalDatabase dir>/ghosts/` (`%LOCALAPPDATA%\RetroArcade\ghosts\` on Windows, `~/.local/share/retro/ghosts/` on Linux/macOS), and prominently display the full exported file path in the UI toast/banner (and CLI output) so the user can locate and share it effortlessly.
2. **Customizable New Hotkeys**: Keep `D` (Lobby Daily toggle), `V` (In-game Ghost visibility toggle), and `X` (Settlement `.rghost` export) as defaults, and register all three as remappable `ActionId` entries in `KeyBindings`, `SettingsOverlay`, and `ManualOverlay`.
3. **Free-Mode Ghost Default**: Ghost racing is enabled by default in `DAILY` mode and disabled by default in `FREE` mode, with a persistent `Free-Mode PB Ghost: OFF / ON` toggle in `SettingsOverlay`.
