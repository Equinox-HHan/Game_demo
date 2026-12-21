# Task Checklist: Terminal Retro Arcade — v1.3.0

Source spec: [spec/SPEC-v1.3.0.md](../spec/SPEC-v1.3.0.md)  
Implementation plan: [tasks/plan.md](plan.md)

---

## Phase 1: Cloud Backend & Local Parameter-Matrix Storage Foundations

### Task 1: `cloud-backend` — Cloudflare D1 v2 Schema & Worker REST API
**Description:** Upgrade `cloud/schema.sql` and `cloud/src/index.ts` to support `accounts`, `personal_records`, and `weekly_records`, UTC+8 Monday 00:00 ISO week rollover, Plan-A relative-to-top1 overall scoring (`0..1000`, 25% per game), cross-device `sync_code` linking, dedicated `/api/profile` LWW endpoint, parameter-aware `/api/score`, and `/api/leaderboard/overall` + `/api/leaderboard/game` (preserving v1.0 `/api/leaderboard` alias).
- **Acceptance criteria:**
  - [x] `cloud/schema.sql` defines `accounts`, `personal_records`, `weekly_records` and ranking indexes cleanly.
  - [x] `cloud/src/index.ts` computes UTC+8 Monday 00:00 `week_id` and `seconds_until_reset` deterministically with pure integer math.
  - [x] Public leaderboard endpoints NEVER return `sync_code`; Plan-A overall math matches Spec Section 5.2 exactly.
  - [x] `POST /api/account/link` (`ensure` and `link` modes), `POST /api/profile` (LWW + 16KB limit), and `POST /api/score` (parameter normalization + weekly/personal MAX UPSERT) validate inputs cleanly.
- **Verification:**
  - [x] `node --check cloud/src/index.ts` exits 0 (and `npm run typecheck` in `cloud/` if deps installed).
- **Dependencies:** None
- **Files likely touched:** `cloud/schema.sql`, `cloud/src/index.ts`, `cloud/wrangler.toml`, `cloud/package.json`
- **Estimated scope:** Medium (4 files)

### Task 2: `local-cloud-storage` — `CloudTypes.h` & `LocalDatabase` Additive Schema, Sync Code & Profile Merge
**Description:** Add `src/db/CloudTypes.h` (shared structs + UTC+8 ISO week/countdown pure math + `RunParamKey` normalization + `SyncCode` validator/masker) and extend `LocalDatabase` with additive tables (`personal_records`, `weekly_records`, `record_sync_queue`), legacy `leaderboards` one-time migration, `SaveRunRecord()`, sparse matrix queries, `ExportProfileSnapshot()` (strictly excluding secrets & daily/ghost tables), and `MergeCloudArchive()` (`MAX` records + LWW config).
- **Acceptance criteria:**
  - [x] Opening an existing v1.2.0 SQLite DB upgrades seamlessly and migrates existing `leaderboards` rows into standard `personal_records`.
  - [x] `SaveScore()` delegates to `SaveRunRecord()` with `StandardParamKeyForGame()`, keeping 100% compatibility with existing tests.
  - [x] `ExportProfileSnapshot()` excludes `sync_code`, `cloud_api_key`, `cloud_endpoint`, `daily_records`, and `ghost_replays`.
  - [x] `MergeCloudArchive()` preserves higher local AND higher cloud records (`MAX`) and applies preferences via LWW `profile_updated_at`.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100% (including new `RunCloudTypesAndWeekSelfTest()` & `RunPersonalMatrixAndProfileMergeSelfTest()`).
- **Dependencies:** None
- **Files likely touched:** `src/db/CloudTypes.h` (new), `src/db/LocalDatabase.h`, `src/db/LocalDatabase.cpp`, `src/engine/GameplayConfig.h`, `src/engine/GameplayConfig.cpp`
- **Estimated scope:** Medium (5 files)

### Task 3: `game-param-persistence` — Wire Active Parameter Keys into All 4 Games
**Description:** Update game-over / stage-clear persistence in `DinoGame`, `SnakeGame`, `TetrisGame`, and `MarioGame` to call `LocalDatabase::SaveRunRecord(...)` with each run's active `(map_size, speed_tier, accel_bps)` and Mario's `cleared` status.
- **Acceptance criteria:**
  - [x] Dino persists `(active_map_size_, active_speed_tier_, round(active_accel_alpha_ * 100))`.
  - [x] Snake & Tetris persist `("default", active_speed_tier_, round(active_accel_alpha_ * 100))`.
  - [x] Mario persists `("default", "medium", 100)` with `cleared = true` on `FinalizeStageClear()` and `cleared = false` on `TriggerDeath()`.
  - [x] Existing free-play and daily-mode high-score displays and ghost exports suffer zero regressions.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100%.
- **Dependencies:** Task 2
- **Files likely touched:** `src/games/dino/DinoGame.cpp`, `src/games/snake/SnakeGame.cpp`, `src/games/tetris/TetrisGame.cpp`, `src/games/mario/MarioGame.cpp`
- **Estimated scope:** Small (4 files)

## Checkpoint 1: After Tasks 1–3
- [x] `cmd /c build.bat` builds cleanly with zero warnings/errors.
- [x] `.\retro.exe --test-all` passes 100%.
- [x] `node --check cloud/src/index.ts` passes.

---

## Phase 2: Bidirectional Cloud Transport & Inline Text Input

### Task 4: `cloud-sync-client` — Upgraded Bidirectional `CloudSyncWorker` & 30s TTL Cache
**Description:** Upgrade `CloudSyncWorker` to support optional compile-time `RETRO_DEFAULT_CLOUD_URL` + `"offline"` override, startup silent pull (`mode="ensure"` + merge flag), post-game parameter-aware push (`POST /api/score` with `X-Retro-Sync-Code`), batched profile push (`POST /api/profile`), cross-device account linking (`POST /api/account/link` `mode="link"`), and thread-safe 30s TTL leaderboard cache with 3s manual refresh cooldown for both overall and per-game queries.
- **Acceptance criteria:**
  - [x] All network calls stay strictly on the background thread (or blocking CLI helpers) with 2.0s WinHTTP/curl watchdog timeout and offline circuit breaker.
  - [x] Cache hits within 30s perform zero HTTP requests; forced refreshes within 3s return cooldown notice.
  - [x] Failed `LinkAccount` (e.g., 404 or offline) never corrupts or overwrites the local `sync_code`.
  - [x] `ConsumeArchiveMergedFlag()` lets the main loop safely reload updated preferences on the main thread.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100%.
- **Dependencies:** Task 1, Task 2
- **Files likely touched:** `src/db/CloudSyncWorker.h`, `src/db/CloudSyncWorker.cpp`, `build.bat`, `CMakeLists.txt`, `play.sh`
- **Estimated scope:** Medium (5 files)

### Task 5: `inline-text-input` — Cross-Platform `TerminalDriver::PollTextEvent`
**Description:** Add `TextEventType`, `TextInputEvent`, and `TerminalDriver::PollTextEvent()` supporting non-blocking single-line UTF-8/ASCII text input (Win32 `PeekConsoleInputW`/`ReadConsoleInputW` + POSIX UTF-8 decoder, Backspace, Enter, Escape, Ctrl+U, URL punctuation, CJK characters) while leaving `PollKey()` untouched.
- **Acceptance criteria:**
  - [x] `PollKey()` gameplay behavior is 100% unchanged.
  - [x] `PollTextEvent()` cleanly distinguishes ASCII, UTF-8 multi-byte chars, Backspace, Enter, Escape, and Ctrl+U without hanging when no input is queued.
  - [x] Compiles cleanly with MinGW-w64 static linking and POSIX headers.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100%.
- **Dependencies:** None
- **Files likely touched:** `src/engine/TerminalDriver.h`, `src/engine/TerminalDriver.cpp`
- **Estimated scope:** Small (2 files)

## Checkpoint 2: After Tasks 4–5
- [x] `cmd /c build.bat` builds cleanly with zero external DLLs.
- [x] `.\retro.exe --test-all` passes 100%.

---

## Phase 3: Bilingual Settings Account UI & Full-Screen Leaderboard/Data Center

### Task 6: `settings-account-ui` — Bilingual Strings & Account/Cloud Section in `SettingsOverlay`
**Description:** Add EN/ZH `I18n` entries for Account Settings & LeaderboardCenter, add Account & Cloud rows (`RowNickname`, `RowSyncCode`, `RowCloudEndpoint`, `RowSyncNow`) to `SettingsOverlay` with inline `HandleTextEvent()` editing, masked/revealable Sync Code, Sync Code recovery linking, and batched profile push on close (`ConsumeProfileDirtyOnClose()`).
- **Acceptance criteria:**
  - [x] Nickname (ASCII & UTF-8 Chinese, <= 24 bytes), Sync Code (`RETRO-XXXX-XXXX`), and Cloud Endpoint (`http(s)://...` or `offline`) can be edited inline and cancelled cleanly with `Esc`.
  - [x] Changing multiple settings/keybinds/tuning inside one Settings session triggers at most ONE profile push upon closing Settings.
  - [x] Every new `TextId` is non-empty in both EN and ZH; `SettingsOverlay` renders cleanly on `100×56` and `60×20` canvases.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100% (update `main.cpp` settings test rows to named `SettingsOverlay::Row` enums).
- **Dependencies:** Task 2, Task 4, Task 5
- **Files likely touched:** `src/engine/I18n.h`, `src/engine/I18n.cpp`, `src/ui/SettingsOverlay.h`, `src/ui/SettingsOverlay.cpp`
- **Estimated scope:** Medium (4 files)

### Task 7: `leaderboard-datacenter-ui` — Dedicated 6-Tab `LeaderboardCenter` UI
**Description:** Implement `src/ui/LeaderboardCenter.h/.cpp` providing the full-screen 6-tab TUI (`[Overall]`, `[Dino]`, `[Snake]`, `[Tetris]`, `[Mario]`, `[My Data]`) with Weekly/All-Time toggle, UTC+8 Monday 00:00 reset countdown, per-game `map × speed × accel` parameter filters (default Standard), async 30s TTL cache + `[R]` 3s-cooldown refresh, and interactive `[My Data]` 2D Personal Matrix (`Game → Map Size → Speed × Accel α` + custom α overflow list).
- **Acceptance criteria:**
  - [x] All 6 tabs navigate cleanly (`Left/Right`, `1..6`, `Esc/L/Q`), render cleanly in EN and ZH at `120×80`, `80×44`, and `60×26` without CJK boundary corruption or overlap.
  - [x] `[Overall]` displays Plan-A normalized scores (`0..1000`), per-game breakdown (on wide viewports), and highlights/pins the player's own rank.
  - [x] Game tabs default to Standard Ranked Config and allow cycling Map (Dino), Speed, Accel α, or resetting `[0]` to Standard.
  - [x] `[My Data]` displays profile card, sync status, countdown, interactive 2D `Speed × Accel` PB grid per Game/Map, and lists non-preset CLI α records below the grid.
  - [x] Register `src/ui/LeaderboardCenter.cpp` in `build.bat`, `CMakeLists.txt`, and `play.sh`.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] `.\retro.exe --test-all` passes 100%.
- **Dependencies:** Task 2, Task 4, Task 6
- **Files likely touched:** `src/ui/LeaderboardCenter.h` (new), `src/ui/LeaderboardCenter.cpp` (new), `build.bat`, `CMakeLists.txt`, `play.sh`
- **Estimated scope:** Medium (5 files)

## Checkpoint 3: After Tasks 6–7
- [x] `cmd /c build.bat` succeeds cleanly.
- [x] `.\retro.exe --test-all` passes 100%.

---

## Phase 4: Lobby/Host/CLI Integration, E2E Tests, Deploy Guide & Auto Code Review

### Task 8: `lobby-host-cli-wiring` — Wire `LeaderboardCenter`, Text Input Routing, Startup Merge Reload & CLI Commands
**Description:** Replace the legacy local-only leaderboard popup in `AsciiLobby` with `LeaderboardCenter`, route `PollTextEvent()` when `SettingsOverlay::IsEditingText()` in `RunAsciiLobby` / `RunGameSession`, apply `CloudSyncWorker::ConsumeArchiveMergedFlag()` safely on the main loop (reloading preferences & refreshing lobby stats), fire batched profile push on Settings close, and upgrade CLI commands (`retro rank`, `retro stats`, `retro account`, `retro sync`, `retro config`, `retro help`).
- **Acceptance criteria:**
  - [x] Lobby `[L]` opens `LeaderboardCenter` (and `AsciiLobby::IsLeaderboardOpen()` preserves existing test contract).
  - [x] Editing Nickname/Sync Code/Endpoint in `[O]` Settings works in both Lobby and in-game without leaking keys to global hotkeys (`Tab`/`T`/`G`/`Q`).
  - [x] Startup cloud archive merge refreshes Lobby nickname/theme/language/stats smoothly with zero flicker.
  - [x] CLI `retro rank`, `retro stats`, `retro account show|link`, `retro sync`, `retro help` all print accurate formatted output and exit cleanly.
- **Verification:**
  - [x] `cmd /c build.bat` succeeds cleanly.
  - [x] CLI smoke checks: `.\retro.exe help`, `.\retro.exe config show`, `.\retro.exe account show`, `.\retro.exe stats`, `.\retro.exe rank`.
- **Dependencies:** Task 6, Task 7
- **Files likely touched:** `src/lobby/AsciiLobby.h`, `src/lobby/AsciiLobby.cpp`, `src/main.cpp`
- **Estimated scope:** Medium (3 files)

### Task 9: `v130-tests` — Full Headless `--test-all` & Local Mock HTTP `--test-cloud` Verification
**Description:** Add all `[v1.3.0]` headless test suites to `src/main.cpp` (`RunCloudTypesAndWeekSelfTest`, `RunPersonalMatrixAndProfileMergeSelfTest`, `RunLeaderboardCenterAndSettingsAccountSelfTest`), upgrade `RunCloudSelfTest(mock_url)` to verify Plan-A overall math, weekly/alltime game leaderboards, param filters, cross-device `sync_code` linking, LWW profile sync, zero `sync_code` leak, and 2.0s timeout, and execute a real end-to-end test against a temporary local mock HTTP server matching `cloud/src/index.ts`.
- **Acceptance criteria:**
  - [x] `.\retro.exe --test-all` passes 100% with zero skipped/weakened historical assertions.
  - [x] `.\retro.exe --test-cloud <local-mock-url>` passes 100% end-to-end (verify Plan-A exact numbers, cross-device merge, 404 bad code, no `sync_code` leak, timeout abort).
  - [x] Zero leftover temporary test files (`test_*.db`, mock scripts) left in repo workspace.
- **Verification:**
  - [x] `cmd /c build.bat` + `.\retro.exe --test-all` + `.\retro.exe --test-cloud <mock_url>`.
- **Dependencies:** Task 8
- **Files likely touched:** `src/main.cpp`
- **Estimated scope:** Small (1 file)

### Task 10: `docs-and-review-gate` — Manual Cloudflare Deploy Guide, Docs Sync & Mandatory 5-Dimension Code Review
**Description:** Write `docs/CLOUD_DEPLOY.md` (exhaustive beginner-friendly step-by-step Cloudflare Workers + D1 manual deployment & troubleshooting guide), update `README.md` and `GEMINI.md` version/status sections for `v1.3.0`, and run the mandatory 5-dimension **Auto Code Review** (`code-reviewer` subagent + `code-review-and-quality` skill) per `GEMINI.md` Section 7.2, fixing all `Critical` and `Required` defects to zero and re-running final regression tests.
- **Acceptance criteria:**
  - [x] `docs/CLOUD_DEPLOY.md` covers Cloudflare login, D1 creation, `wrangler.toml` `database_id` setup, remote schema init, `wrangler deploy`, health verification, baking `RETRO_DEFAULT_CLOUD_URL` vs runtime config, D1 Web Console SQL inspection, and troubleshooting.
  - [x] `README.md` reflects `v1.3.0` features, CLI commands, and links to `docs/CLOUD_DEPLOY.md`.
  - [x] 5-dimension Code Review (`Correctness`, `Readability`, `Architecture`, `Security`, `Performance`) completed with 0 unresolved `Critical` or `Required` issues.
  - [x] Final `cmd /c build.bat`, `.\retro.exe --test-all`, `node --check cloud/src/index.ts`, and `git status` verified clean (NO `git commit` or `git push` without explicit user instruction!).
- **Verification:**
  - [x] `cmd /c build.bat` & `.\retro.exe --test-all` 100% PASS; `git status` presented to user.
- **Dependencies:** Task 9
- **Files likely touched:** `docs/CLOUD_DEPLOY.md` (new), `README.md`, `GEMINI.md`, `tasks/todo.md`, plus any files fixed from Code Review
- **Estimated scope:** Medium (4 files)

## Checkpoint 4: Final Release Readiness Gate
- [x] All tasks 1–10 checked `[x]` in `tasks/todo.md`.
- [x] Standalone zero-DLL `retro.exe` built and passes `--test-all` 100%.
- [x] Local mock HTTP `--test-cloud` E2E passed 100%.
- [x] Five-dimension Code Review passed with 0 `Critical`/`Required` findings remaining.
- [x] Workspace changes summarized with `git status`, awaiting explicit user instruction before any `git commit` / `git push`.
