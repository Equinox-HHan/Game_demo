# Implementation Plan: Terminal Retro Arcade — v1.1.0

Source spec: [spec/SPEC-v1.1.0.md](../spec/SPEC-v1.1.0.md)  
Capability map: [spec/capability-map-v1.1.0.md](../spec/capability-map-v1.1.0.md)

## Overview

Implement **Daily Seed Challenges**, **15Hz Trajectory Ghost Racing**, and **Zero-Server `.rghost` Friend Sharing** on branch `version_1.1.0` in five clean vertical slices: `ghost-core`, `ghost-storage`, customizable hotkeys + bilingual settings/manual, deterministic seeding & ghost racing in all 4 games, and Lobby/CLI/self-test integration. Every slice builds cleanly via `cmd /c build.bat` and passes `.\retro.exe --test-all` with zero regressions.

## Architecture Decisions

1. **15Hz Trajectory Snapshots (`RGH1`) over Input-Stream Replay**: Because `RunGameSession` uses variable `dt` and hardware `IsActionHeld` polling, trajectory snapshots (`delta_ms`, fixed-point `x_q4`/`y_q4`, `score`, `state`, `flags` — 12 bytes/sample) with 60 FPS linear interpolation guarantee 100% drift-free playback across terminals and frame rates, protected by trailing IEEE CRC32.
2. **Scoped Key Conflict Guard**: Gameplay actions (`MoveRight = D`) and Lobby-only actions (`ToggleDailyMode = D`) live in separate interaction scopes (Lobby vs. Gameplay), so `KeyBindings::Rebind` checks conflicts within compatible scopes instead of colliding `ToggleDailyMode` with `MoveRight`. `ToggleGhost` (`V`) and `ExportGhost` (`X`) are globally conflict-free and remappable in `SettingsOverlay`.
3. **Export to `<db_dir>/ghosts/` with Full-Path Reminder**: Pressing the configured `ExportGhost` key on Game Over / Stage Clear writes `<db_dir>/ghosts/<game>_<seed>_<score>.rghost` (`%LOCALAPPDATA%\RetroArcade\ghosts\` on Windows) and displays the full saved path clearly in the settlement banner/toast (and CLI) so players can find and share the file immediately.
4. **Viewport-Independent Daily Fairness**: Tetris seeds 7-Bag deterministically; Dino uses a fixed logical daily spawn distance (`120.0f`); Snake locks a standard `36×24` daily competition grid; Mario preserves classic World 1-1 as a pure speedrun ghost race.
5. **Additive-Only SQLite Schema**: Add `daily_records` and `ghost_replays` tables and `local_inventory["ghost_in_free_mode"]` (`"0"` default) without touching existing `users`, `leaderboards`, or `sync_queue`.

## Task Order & Checkpoints

### Phase 1: Core Trajectory & Storage Foundations
- Task 1 (`ghost-core`): Implement `src/engine/GhostReplay.h/.cpp` + build integration + `TestGhostCore()`
- Task 2 (`ghost-storage`): Extend `src/db/LocalDatabase.h/.cpp` with `daily_records`, `ghost_replays`, PB ranking, and `ghost_in_free_mode` + `TestGhostStorage()`
- **Checkpoint 1**: Core trajectory engine & SQLite persistence compile clean and pass `--test-all`.

### Phase 2: Customizable Controls, Bilingual UI & Canvas Blend
- Task 3 (`daily-keys-i18n-ui`): Extend `KeyBindings` (`ToggleDailyMode`, `ToggleGhost`, `ExportGhost`), `I18n` EN/ZH strings, `SettingsOverlay` (Free-Mode PB Ghost toggle + 3 new rebind rows), `ManualOverlay`, and `TerminalCanvas::BlendPixel`
- **Checkpoint 2**: Rebinding, Settings, Manual, and bilingual dictionary compile clean and pass `--test-all`.

### Phase 3: Four Games Daily Determinism, Ghost Racing & Export
- Task 4 (`daily-games`): Extend `IGame.h` and wire Daily Seed + 15Hz Ghost recording/rendering + `[X]` export with full path reminder into `DinoGame`, `SnakeGame`, `TetrisGame`, and `MarioGame` + `TestDailyDeterminismAndGhosts()`
- **Checkpoint 3**: Cross-viewport determinism (`120×80` vs `80×50`) and ghost rendering/export verified headlessly.

### Phase 4: Lobby Daily Mode, CLI Commands & Final Release Verification
- Task 5 (`daily-lobby-cli`): Wire `AsciiLobby` Daily toggle, `src/main.cpp` CLI (`retro daily`, `--seed`, `--ghost`, `retro ghost info`), host ghost auto-load/save & `TestDailyLobbyAndSettings()`
- Task 6 (`docs-and-verify`): Update `README.md`, `GEMINI.md`, `spec/SPEC-v1.1.0.md`, `spec/capability-map-v1.1.0.md`, `tasks/todo.md`, and run final build + `--test-all` + CLI smoke checks
- **Checkpoint 4**: Definition of Done 100% verified on `version_1.1.0`.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :---: | :--- |
| `ToggleDailyMode` default `D` colliding with `MoveRight = D` during rebind | High | Partition `KeyBindings` conflict checks by scope (Lobby-only vs Gameplay/Global) while keeping `IsReservedKey` guard |
| Ghost silhouette obscuring live Mario/Dino or breaking 4 palettes | Medium | Blend 45% tint onto background *before* drawing live player sprite; provide instant `ToggleGhost` hotkey (`V`) |
| Corrupted or mismatched `.rghost` file crashing client | High | Validate magic `"RGH1"`, bounds, sample count cap, CRC32 checksum, and `game_id` match before playback |
| Breaking existing `v1.0.2` Free Play tests or UX | High | Default `RunMode::Free` + `ghost_in_free_mode = OFF`; run `retro.exe --test-all` after every single slice |
