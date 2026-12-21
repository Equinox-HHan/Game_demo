# Capability Map: Terminal Retro Arcade — v1.3.0 (Cloud Archive, Weekly Leaderboards & Personal Data Center)

> **Version**: `v1.3.0`  
> **Branch**: `version_1.3.0` (branched from `main` @ `v1.2.0`)  
> **Status**: Specification & Plan Ready (Awaiting Execution)  
> **Master Spec**: [spec/SPEC-v1.3.0.md](SPEC-v1.3.0.md)

---

## Active Modules (In Scope for v1.3.0)

| Module ID | Responsibility | Depends On |
| :--- | :--- | :--- |
| `cloud-backend` | Cloudflare Workers + D1 v2 schema (`accounts`, `personal_records`, `weekly_records`), UTC+8 Monday 00:00 ISO week helper, Plan A relative-to-top1 overall scoring (`0..1000`, 25% per game), REST API (`/api/health`, `/api/account/link`, `/api/profile`, `/api/score`, `/api/leaderboard/overall`, `/api/leaderboard/game`), backward-compatible v1.0 route aliases, and step-by-step manual deployment guide (`docs/CLOUD_DEPLOY.md`). | — |
| `local-cloud-storage` | Additive local SQLite schema (`personal_records`, `weekly_records`, `record_sync_queue`), `RunParamKey` (`map_size`, `speed_tier`, `accel_bps`), UTC+8 week/countdown helper, human-readable `sync_code` (`RETRO-XXXX-XXXX`), full Tier-2 profile JSON snapshot export/import & conflict merge (`MAX` for records, LWW timestamp for preferences), and parameter-aware run persistence in all 4 games (`Dino`, `Snake`, `Tetris`, `Mario`). | — |
| `cloud-sync-client` | Upgraded `CloudSyncWorker` with non-blocking bidirectional sync: startup silent pull+merge, post-game immediate async push, debounced settings-close profile push, cross-device `LinkAccountBySyncCode`, 30s TTL leaderboard cache with 3s cooldown manual `R` refresh, compile-time optional default endpoint (`kDefaultCloudEndpoint`), zero-dependency JSON parser/serializer, and 2.0s WinHTTP/curl hard-timeout guard. | `cloud-backend`, `local-cloud-storage` |
| `inline-text-input` | Cross-platform single-line UTF-8 text input polling (`TerminalDriver::PollTextEvent`) using Win32 `ReadConsoleInputW` / POSIX UTF-8 stream decoding (supporting ASCII, punctuation/URLs, CJK UTF-8, Backspace, Enter, Escape, paste), leaving gameplay `PollKey()` completely untouched. | — |
| `settings-account-ui` | Account & Cloud section in `SettingsOverlay` (`Nickname` inline edit, `Sync Code` masked view + reveal/link recovery, `Cloud Endpoint` inline edit/offline toggle, `Sync Now` action & status badge) + batched profile push on settings close + bilingual `I18n` entries. | `local-cloud-storage`, `cloud-sync-client`, `inline-text-input` |
| `leaderboard-datacenter-ui` | Dedicated full-screen `LeaderboardCenter` (`src/ui/LeaderboardCenter.h/.cpp`) opened via Lobby `[L]` (and mirrored via CLI `retro rank` / `retro stats` / `retro account`), featuring 6 tabs (`[Overall]`, `[Dino]`, `[Snake]`, `[Tetris]`, `[Mario]`, `[My Data]`), `Weekly / All-Time` toggle with Monday 00:00 UTC+8 countdown, per-game `map × speed × accel` parameter filter (defaulting to standard ranked config), interactive 2D Personal Matrix (`Game → Map Size → Speed × Accel α` + custom α overflow list), 30s cache + `[R]` force refresh, and full headless + mock-HTTP `--test-all` coverage. | `local-cloud-storage`, `cloud-sync-client`, `settings-account-ui` |

---

## Build Order (Acyclic Dependency DAG)

```text
1. cloud-backend            (Cloudflare Worker + D1 schema v2 + Plan A math + local mock contract)
2. local-cloud-storage      (Additive SQLite tables + RunParamKey + sync_code + profile merge + 4-game hooks)
3. cloud-sync-client        (Bidirectional async CloudSyncWorker + 30s cache + link/pull/push + mock HTTP E2E tests)
4. inline-text-input        (TerminalDriver::PollTextEvent UTF-8/ASCII single-line input)
5. settings-account-ui      (SettingsOverlay Account & Cloud section + settings-close profile push + I18n)
6. leaderboard-datacenter-ui (LeaderboardCenter 6-tab TUI + Personal Matrix + Lobby/CLI wiring + docs/CLOUD_DEPLOY.md)
```

---

## Deferred Modules (Out of Scope for v1.3.0)

| Module ID | Summary | Reason Deferred |
| :--- | :--- | :--- |
| `cloud-daily-records` | Syncing `daily_records` and Daily Seed leaderboards to Cloudflare D1 | Explicitly excluded by user decision ("每日挑战先不做任何保存"); daily records remain local-only. |
| `cloud-ghost-storage` | Uploading/downloading `.rghost` trajectory BLOBs to cloud / R2 | Keeps D1 lightweight and avoids binary storage/bandwidth overhead; local `.rghost` file export already covers friend sharing. |
| `strict-auth-oauth` | Password login, GitHub OAuth Device Flow, server-side anti-cheat replay verification | Friend-circle open-source vibe-coding demo; private `sync_code` + optional `API_KEY` + bounds validation is the right simplicity/safety balance. |
| `snake-map-size-tuning` | Adding Small/Medium/Large map sizes to Snake | Not part of `v1.2.0`; `personal_records.map_size` stores `"default"` for Snake/Tetris/Mario so future expansion is schema-compatible without migration. |
