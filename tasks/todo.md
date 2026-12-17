# Task Checklist: Terminal Retro Arcade — v1.1.0

## Task 1: `ghost-core` — Seed Derivation, 15Hz Trajectory Engine & `.rghost` Format
- [x] Add `src/engine/GhostReplay.h/.cpp` (`RunMode`, `ChallengeConfig`, `GetTodaySeedKey`, `DeriveChallengeSeed`, `GhostSample`, `GhostReplay`, `GhostRecorder`, `GhostPlayer`, `RGH1` binary codec + CRC32 + `PersistCompletedGhostRun` / `ExportGhostToDefaultDir`)
- [x] Register `src/engine/GhostReplay.cpp` in `CMakeLists.txt` and `build.bat`
- [x] Add `RunGhostCoreSelfTest()` headless assertions in `src/main.cpp`

## Task 2: `ghost-storage` — Additive SQLite Tables & PB Rules
- [x] Add `daily_records` and `ghost_replays` tables in `LocalDatabase::InitSchema()`
- [x] Add `DailyRecord` struct, `IsBetterGhostRun()`, `SaveDailyRecord()`, `GetDailyRecord()`, `SaveGhostReplayIfBest()`, `LoadGhostReplay()`, `GetGhostExportDirectory()`, `IsFreeModeGhostEnabled()` / `SetFreeModeGhostEnabled()`
- [x] Add `RunGhostStorageSelfTest()` headless assertions in `src/main.cpp`

## Checkpoint 1: Core Trajectory & Storage Foundations
- [x] Build succeeds cleanly with zero external DLLs
- [x] `.\build\retro.exe --test-all` passes 100%

## Task 3: `daily-keys-i18n-ui` — Customizable Hotkeys, Bilingual Strings, Settings & Blend Helper
- [x] Add `ActionId::ToggleDailyMode` (`D`, Lobby scope), `ActionId::ToggleGhost` (`V`), `ActionId::ExportGhost` (`X`) to `KeyBindings` with scope-aware conflict swap & SQLite persistence
- [x] Add `BlendPixel()` helper to `TerminalCanvas`
- [x] Add all `v1.1.0` EN/ZH `TextId` strings to `I18n.h/.cpp` (63 verified keys)
- [x] Add `Free-Mode PB Ghost: OFF/ON` toggle + 3 new rebind rows to `SettingsOverlay` and dynamic display in `ManualOverlay`

## Task 4: `daily-games` — Deterministic Seeding, Ghost Racing & Full-Path Export Across 4 Games
- [x] Extend `IGame.h` with `ConfigureChallenge`, `SetGhostReplay`, `GetLastRecordedGhost`, `HasExportableGhost`, `ExportLastGhost`, `SetGhostVisible`, `IsGhostVisible`, `GetLastExportedPath`
- [x] Wire `DinoGame`: Daily deterministic RNG + fixed `120.0f` daily spawn X + 15Hz recorder + translucent ghost Dino + pace HUD + `[X]` export with full path reminder
- [x] Wire `SnakeGame`: Daily deterministic RNG + locked `36×18` standard grid (fits 80×25 terminals) + 15Hz recorder + HUD pace bar + `[X]` export with full path reminder
- [x] Wire `TetrisGame`: Daily deterministic 7-Bag RNG + 15Hz recorder + HUD pace bar + `[X]` export with full path reminder
- [x] Wire `MarioGame`: Speedrun elapsed timer + 15Hz recorder + translucent ghost Mario silhouette + HUD lead/lag + `[X]` export with full path reminder
- [x] Add `RunDailyDeterminismAndGhostGamesSelfTest()` headless assertions in `src/main.cpp`

## Task 5: `daily-lobby-cli` — Lobby Daily Mode, CLI Dispatch, Host Wiring & Self-Tests
- [x] Add Daily Mode toggle (`ToggleDailyMode`, default `D`), today's seed banner, daily best & ghost-ready status in `AsciiLobby`
- [x] Wire `RunGameSession` / `RunGameHost` in `src/main.cpp` to auto-load/save PB/Daily ghosts, print exported path on exit, and support `retro daily <game> [--seed] [--ghost]`, `retro <game> [--seed] [--ghost]`, `retro ghost info <file>`
- [x] Add `RunDailyLobbyAndSettingsSelfTest()` headless assertions in `src/main.cpp`

## Task 6: Documentation & Final Verification
- [x] Update `README.md`, `spec/SPEC-v1.1.0.md`, `spec/capability-map-v1.1.0.md`, `tasks/todo.md`
- [x] Run final `cmd /c build.bat`, `.\retro.exe --test-all`, and CLI smoke tests (`retro help`, `retro config show`, `retro ghost info`)
- [x] Verify clean `git status` on `version_1.1.0` (awaiting user instruction before commit/push)
