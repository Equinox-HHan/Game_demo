# Capability Map: Terminal Retro Arcade — v1.1.0

> **Version**: `v1.1.0`  
> **Branch**: `version_1.1.0`  
> **Source Decision**: [docs/ideas/daily-seed-ghost-race.md](../docs/ideas/daily-seed-ghost-race.md)  
> **Status**: Implemented & Verified (`--test-all` 100% PASS)

## Active Modules (In Scope for v1.1.0)

| Module ID | Responsibility | Depends On |
| :--- | :--- | :--- |
| `ghost-core` | Challenge mode & deterministic seed derivation (`YYYY-MM-DD` / custom `--seed`), 15Hz trajectory recording (`GhostRecorder`), 60FPS linear-interpolated playback (`GhostPlayer`), compact zero-dependency `.rghost` binary serialization with CRC32 integrity verification. | — |
| `ghost-storage` | Additive SQLite schema tables (`daily_records`, `ghost_replays`), PB comparison rules (Mario: clear → shortest time → score; Dino/Snake/Tetris: score), local ghost BLOB persistence, and `local_inventory["ghost_in_free_mode"]` config (default `OFF`). | `ghost-core` |
| `daily-games` | Backward-compatible `IGame` challenge/ghost hooks; deterministic seeding & viewport-fair challenge rules across all 4 games (Tetris 7-Bag, Dino fixed-X cadence, Snake `36×18` standard grid, Mario 1-1 speedrun); palette-safe translucent ghost silhouettes (Mario/Dino), live HUD pace diff bars (Tetris/Snake), and post-run `[X]` `.rghost` export with full path reminder. | `ghost-core`, `ghost-storage` |
| `daily-lobby-cli` | `AsciiLobby` Daily Mode toggle (`D`) with today's seed/best record display, `SettingsOverlay` toggle for Free-Mode PB Ghost, bilingual `I18n` strings, CLI commands (`retro daily <game> [--seed] [--ghost]`, `retro <game> --ghost <file>`, `retro ghost info <file>`), and full headless `--test-all` assertions. | `ghost-core`, `ghost-storage`, `daily-games` |

## Build Order

```text
1. ghost-core
2. ghost-storage
3. daily-games
4. daily-lobby-cli
```

## Deferred Modules (Out of Scope — Parked for v1.1.x / v1.2.0 / v2.0.0)

| Module ID | Summary | Reason Deferred |
| :--- | :--- | :--- |
| `cloud-daily-sync` | Cloudflare Worker + D1 `/api/daily` global daily leaderboard & automatic #1 ghost download | Keep `v1.1.0` strictly Local-First & deliverable in 1~2 days without backend deployment coupling |
| `clipboard-ghost-code` | Base64 text clipboard share code in addition to `.rghost` file | User selected `.rghost` file exchange as the clean, friction-free MVP transport |
| `build-companion` | `retro --wrap "<cmd>"` real build-wait arcade & live build log boss screen | Strong standalone `v1.2.0` candidate; orthogonal to Daily Seed & Ghost Race |
| `cartridge-remix` | WarioWare-style 4-in-1 Cartridge Chaos mode | High-creativity future `MINOR` milestone |
