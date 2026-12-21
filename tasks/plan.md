# Implementation Plan: Terminal Retro Arcade — v1.3.0

Source spec: [spec/SPEC-v1.3.0.md](../spec/SPEC-v1.3.0.md)  
Capability map: [spec/capability-map-v1.3.0.md](../spec/capability-map-v1.3.0.md)

## Overview

Implement **Tier-2 Full Cloud Archive (Sync Code cross-device recovery)**, **Cloudflare Workers + D1 v2 Weekly & All-Time Leaderboards (Plan-A relative-to-top1 overall scoring)**, **Per-Parameter High-Score Matrix (`Map Size → Speed Tier × Accel α`)**, **In-Settings Inline Account Editing**, and a **Dedicated 6-Tab Full-Screen Leaderboard & Personal Data Center UI** on branch `version_1.3.0`, delivered with a complete manual Cloudflare deployment guide (`docs/CLOUD_DEPLOY.md`).

## Architecture Decisions

1. **Sparse Composite-Key Parameter Matrix (`accel_bps` integer)**: Store `(game_id, map_size, speed_tier, accel_bps)` sparsely in both local SQLite and Cloudflare D1 using integer `accel_bps = round(alpha * 100)` (`0..300`) instead of floating-point keys. Zero floating-point drift, max ~181 preset rows per player (< 0.04% of D1's free 5 GB tier), and seamless support for non-preset CLI `--accel` values.
2. **UTC+8 Monday 00:00 Pure-Math ISO Week Partitioning**: Compute `week_id` (`YYYY-Www`) and `seconds_until_reset` identically in TypeScript (`cloud/src/index.ts`) and C++ (`src/db/CloudTypes.h`) using pure Unix-epoch + 8h civil-date math. Eliminates cron jobs, OS timezone divergence, and score overflow while preserving permanent lifetime records in `personal_records`.
3. **Plan-A Overall Normalization (`0..1000`, 25% per game)**: Compute `norm[u,g] = round(1000 * score[u,g] / top1[g])` over each game's Standard Ranked Config (`Medium / 1.0x / Dino Medium`) and average across all 4 games (`round(sum * 0.25)`). Completely neutralizes score-scale differences (Dino ~1.5k vs Mario ~16k) without arbitrary hand-tuned weights.
4. **Private `sync_code` vs. Public `public_id`**: Separate private account recovery/write credential (`RETRO-XXXX-XXXX`, sent via `X-Retro-Sync-Code`, masked in UI, never returned on public leaderboards) from public 8-char `public_id` shown on leaderboards. Zero registration friction while preventing trivial spoofing in an open-source repo.
5. **Strict Non-Blocking Sync Cadence & 30s TTL Cache**: Background `CloudSyncWorker` thread handles startup pull+merge, post-run immediate push, settings-close batched profile push, and async leaderboard fetches backed by a 30s memory cache + 3s manual refresh cooldown. Main 60 FPS loop never waits on HTTP.
6. **Isolated `PollTextEvent` for Inline TUI Editing**: Add `TerminalDriver::PollTextEvent()` (Win32 `ReadConsoleInputW` + POSIX UTF-8 stream decoder) active ONLY when `SettingsOverlay::IsEditingText()` is true, preserving gameplay `PollKey()` with zero regression risk.

## Dependency Graph

```text
Phase 1 (Foundations)
  Task 1: cloud-backend (cloud/schema.sql + cloud/src/index.ts)
  Task 2: CloudTypes + LocalDatabase additive tables, param matrix & profile merge
  Task 3: 4-game SaveRunRecord parameter wiring
    │
    ▼ [Checkpoint 1: DB + Games + Worker syntax/unit checks]
Phase 2 (Cloud Transport & Input Primitives)
  Task 4: CloudSyncWorker bidirectional sync, LinkAccount & 30s TTL leaderboard cache
  Task 5: TerminalDriver::PollTextEvent UTF-8/ASCII single-line input
    │
    ▼ [Checkpoint 2: Mock HTTP E2E cloud tests + build + --test-all]
Phase 3 (TUI Overlays & Data Center)
  Task 6: I18n bilingual strings + SettingsOverlay Account & Cloud section (inline editing + close push)
  Task 7: LeaderboardCenter 6-tab full-screen UI (Overall, 4 Games + param filters, My Data 2D Matrix)
    │
    ▼ [Checkpoint 3: Headless UI & wide/compact render tests + --test-all]
Phase 4 (Integration, CLI, Deployment Guide & Quality Gate)
  Task 8: AsciiLobby + main.cpp host/CLI wiring (`rank`, `stats`, `account`, `sync`, startup merge apply)
  Task 9: Comprehensive v1.3.0 `--test-all` + `--test-cloud` mock E2E verification
  Task 10: docs/CLOUD_DEPLOY.md manual guide, README.md / GEMINI.md sync & Mandatory 5-Dimension Code Review
    │
    ▼ [Checkpoint 4: Final build, 100% test pass, 0 Critical/Required review issues]
```

## Parallelization Opportunities

- **Safe in parallel**: Task 1 (`cloud/`) and Task 2 (`CloudTypes` + `LocalDatabase`) can be implemented independently once the JSON contract in `SPEC-v1.3.0.md` Section 5.2 is fixed; Task 5 (`TerminalDriver::PollTextEvent`) is independent of Task 4 (`CloudSyncWorker`).
- **Must be sequential**: Task 2 → Task 3 → Task 4 → Task 6 → Task 7 → Task 8 → Task 9 → Task 10.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :---: | :--- |
| Inserting Account rows at top of `SettingsOverlay` breaks existing hardcoded `SelectRow(3/4/5/6)` assertions in `src/main.cpp` | High | Define named `SettingsOverlay::Row` enum constants for every preference row and update test assertions in `main.cpp` to use enum names cleanly without weakening any behavior check. |
| Windows `_getch()` corrupting UTF-8 Chinese nicknames or swallowing `Ctrl+V` paste | High | Use `PeekConsoleInputW` + `ReadConsoleInputW` inside `PollTextEvent()` only during text edit mode, flushing stale input events cleanly on edit entry/exit. |
| Narrow terminals (`60×24` or `80×24`) overflowing 9-column Personal Matrix or 7-column Overall table | Medium | Use `DisplayWidthUtf8` + `TruncateUtf8Cols` everywhere, hide secondary columns on narrow widths, and support horizontal column windowing (`< ... >`) for the 9 preset α columns. |
| Startup async cloud merge overwriting user's active in-memory `I18n`/`KeyBindings`/`GameplayConfig`/`Canvas` mid-frame | High | Background worker writes only to thread-safe `LocalDatabase` and flips an atomic `archive_merged_` flag; main thread reloads in-memory singletons safely between frames in `RunAsciiLobby` / `RunGameHost`. |
| Leaking private `sync_code` in public leaderboard responses or terminal screenshots | High | Never select `sync_code` in leaderboard SQL queries; mask `sync_code` by default in `SettingsOverlay` & `retro account show`; assert zero `sync_code` occurrence in `--test-cloud` responses. |
| Cloudflare D1 SQLite vs local SQLite slight syntax differences | Medium | Use strictly standard SQLite 3 syntax (`INSERT ... ON CONFLICT DO UPDATE`, `MAX(...)`, parameterized `?` bindings) verified both in `cloud/src/index.ts` and local mock test harness. |

## Open Questions

None — all 5 design decisions and the parameter-matrix / leaderboard linkage rule were explicitly confirmed by the user.
