# Implementation Plan: Terminal Retro Arcade — v1.4.0

Source spec: [spec/SPEC-v1.4.0.md](../spec/SPEC-v1.4.0.md)  
Capability map: [spec/capability-map-v1.4.0.md](../spec/capability-map-v1.4.0.md)

## Overview

Deliver **Engine-Level Typography & Unified TUI Aesthetics** (`SGR Bold/Dim/Italic/Underline`, rounded/sharp/ASCII `BorderStyle`, 7-theme semantic `UiTheme` with **Soft Midnight** as the new default, shared `UiKit` primitives, redesigned Lobby / Settings / Leaderboard / Manual, and polished 4-game HUDs & modals) alongside **Cross-Terminal Font & Line-Height Optimization** (4-terminal host detection, installed monospace/CJK font scan, legacy `conhost` runtime font switching with 100% exit restoration, safe opt-in `retro font setup-wt [--dry-run]`, `retro font check`, `retro font guide`, and in-Settings `FontCheckOverlay`) on branch `version_1.4.0`.

## Architecture Decisions

1. **Bulletproof ANSI SGR Diffing with Full Reset on Turn-Off**: `TerminalCanvas::Present()` tracks `last_style` across output cells. Whenever any active SGR bit turns off (including transitioning from styled text back to `▀` half-block pixels), emit `\033[0m` and invalidate `last_fg` / `last_bg` / `last_style`. This avoids legacy VT100 `\033[22m` bugs and guarantees zero Bold/Dim/Italic/Underline bleed onto half-block pixels or neighboring text.
2. **Decoupled Semantic `UiTheme` vs. Pixel `ApplyPalette`**: Separate 24-bit semantic UI color tokens (`UiTheme`: surface elevation, borders, 3-tier text contrast, semantic accents, cartridge accents, banner gradient) from pixel-layer `ApplyPalette()`. `Midnight`, `Paper`, and `NES` keep identity passthrough on pixels so game sprites stay crisp and true-colored, while `Warm` adds subtle warm harmonization and `Matrix` / `GameBoy` / `Amber` preserve their classic monochrome/4-shade CRT filters. `TerminalCanvas::SetRawPassthrough(bool)` keeps `BossScreen` 100% neutral CMake gray regardless of active theme (including `Paper` light mode).
3. **Device-Local Terminal Preferences & Legacy Theme Preservation**: `ui_border_style` (`auto|rounded|sharp|ascii`) and `conhost_auto_font` (`1|0`) persist solely in local SQLite `local_inventory` and are excluded from `LocalDatabase::IsSyncedPreferenceKey()` so cloud profile sync never overwrites another device's terminal capabilities. New/unconfigured DBs default `"palette"` to `"midnight"`, while users with an explicitly saved legacy theme keep their choice untouched.
4. **Zero-Surprise Cross-Terminal Font Strategy**:
   - Legacy `conhost.exe` only: opt-out automatic runtime switch via `SetCurrentConsoleFontEx` in `TerminalDriver::Init()` with unconditional restoration in `TerminalDriver::Restore()` and `ConsoleCtrlHandler`.
   - Windows Terminal / VSCode / Linux / macOS: zero silent modification on normal launch; `retro font setup-wt` performs JSONC-aware patching with mandatory timestamped `.retro-bak-*` backup, atomic temp-file swap, deterministic `"Retro Arcade"` GUID idempotency, `lineHeight: 1.0`, and strict non-modification of `defaultProfile`.
5. **Contiguous Row Compatibility in Grouped `SettingsOverlay`**: Render 4 non-focusable visual section headers (`Account & Cloud`, `Display & Typography`, `Gameplay Tuning`, `Key Bindings`) dynamically in the viewport list while keeping `SettingsOverlay::Row` indices contiguous and preserving existing `SelectRow(...)` contracts.
6. **Zero Gameplay Regression Invariant**: In-game HUD and modal updates in `DinoGame`, `SnakeGame`, `TetrisGame`, and `MarioGame` touch only HUD bars, frame chrome, and Pause/GameOver/StageClear modal rendering — zero modifications to physics, hitboxes, spawn RNG, scoring formulas, Daily Seed determinism, Ghost replay format, or core pixel sprites.

## Dependency Graph

```text
Phase 1 (Core Engine Foundations)
  Slice 1: canvas-typography       (TerminalCanvas TextStyle SGR + BorderStyle + EAW safety + test ANSI capture)
  Slice 2: ui-theme-system         (7-theme PaletteTheme + UiTheme.h/.cpp + WCAG contrast + BossScreen passthrough)
    │
    ▼ [Checkpoint 1: Build + existing tests + SGR/Theme checks]
Phase 2 (Terminal Font Adapter & Shared UI Primitives)
  Slice 3: terminal-font-adapter   (TerminalFont.h/.cpp + TerminalDriver conhost font switch/restore + WT JSONC patcher)
  Slice 4: ui-kit-components       (UiKit.h/.cpp + FontCheckOverlay.h/.cpp + I18n bilingual strings)
    │
    ▼ [Checkpoint 2: Build + font/kit unit validation]
Phase 3 (Unified Visual Redesign Across All Surfaces)
  Slice 5: lobby-and-overlays-redesign (AsciiLobby, grouped SettingsOverlay, LeaderboardCenter, ManualOverlay)
  Slice 6: ingame-hud-polish           (Dino, Snake, Tetris, Mario HUDs & modals — zero physics/sprite changes)
    │
    ▼ [Checkpoint 3: Build + full multi-viewport headless render check]
Phase 4 (CLI, Build/Launchers, Docs, Full Self-Tests & Code Review Gate)
  Slice 7: cli-docs-and-verification   (retro font / config set-theme|set-border / help, build.bat, CMakeLists.txt, play.ps1/sh, GEMINI.md, v1.4.0 --test-all)
  Gate:    Mandatory 5-Dimension Auto Code Review (GEMINI.md §7.2) + Fix Critical/Required + Final Regression
    │
    ▼ [Checkpoint 4: Zero warnings static build, 100% --test-all pass, 0 Critical/Required review findings]
```

## Parallelization Opportunities

- **Independent foundations**: Slice 1 (`canvas-typography`) and Slice 2 (`ui-theme-system`) have no mutual dependency and can be authored cleanly together before Checkpoint 1.
- **Independent UI consumers**: Once Slice 4 (`ui-kit-components`) is green, Slice 5 (`lobby-and-overlays-redesign`) and Slice 6 (`ingame-hud-polish`) are independent and can be integrated sequentially with clean checkpoints.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :---: | :--- |
| SGR Bold/Dim/Underline leaking into adjacent `▀` half-block pixels or leaving terminal attributes dirty on exit | High | Emit `\033[0m` and invalidate `last_fg`/`last_bg`/`last_style` whenever `(last_style & ~cur_style) != 0`; verify exact ANSI byte sequences in `RunTypographyAndThemeSelfTest()`. |
| Monochrome filters (`Matrix`/`GameBoy`/`Amber`) collapsing `UiTheme` contrast ratios | High | Verify WCAG relative luminance contrast ratio AFTER `ApplyPalette()` for monochrome themes in automated self-tests (`>= 4.5:1` primary, `>= 3.0:1` secondary). |
| JSONC `//` comments, `/* */` comments, or trailing commas breaking Windows Terminal `settings.json` patching | High | Implement a lexical JSONC scanner tracking string literals, escapes, line/block comments, and brace/bracket nesting; validate balanced brackets before atomic write and always create `.retro-bak-<ts>` backup first. |
| `conhost` font switch failing on modern ConPTY or failing to restore on Ctrl+C | High | Gate strictly on `DetectTerminalHost() == TerminalHost::WindowsConhost && conhost_auto_font != "0"`; record original `CONSOLE_FONT_INFOEX` before mutation and restore unconditionally in `TerminalDriver::Restore()` (invoked by both destructor and `ConsoleCtrlHandler`). |
| Inserting `RowBorderStyle` & `RowFontCheck` in `SettingsOverlay` breaking existing tests in `src/main.cpp` | Medium | Keep `SettingsOverlay::Row` enum updated cleanly and use named enum values everywhere in `src/main.cpp`; verify all existing settings/account tests remain 100% green. |
| `Render()` hot path scanning fonts or querying SQLite at 60 FPS | High | Cache `TerminalFontReport` once when opening `FontCheckOverlay` (or on explicit refresh), never inside `Render()`; read border style / theme directly from `TerminalCanvas` in-memory state. |

## Open Questions

None — specification `spec/SPEC-v1.4.0.md` and `spec/capability-map-v1.4.0.md` are approved and locked for execution.
