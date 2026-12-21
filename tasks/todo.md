# Task Checklist: Terminal Retro Arcade — v1.4.0

Source spec: [spec/SPEC-v1.4.0.md](../spec/SPEC-v1.4.0.md)  
Implementation plan: [tasks/plan.md](plan.md)

---

## Phase 1: Core Engine Foundations

### Task 1: `canvas-typography` — `TerminalCanvas` SGR Styles, `BorderStyle` & EAW Safety
**Description:** Add `TextStyle` bitmask (`StyleNone`, `StyleBold`, `StyleDim`, `StyleItalic`, `StyleUnderline`) and `BorderStyle` (`Auto`, `Rounded`, `Sharp`, `Ascii`) to `TerminalCanvas.h/.cpp`; extend `TextGlyph` with `style` and clean SGR state diffing with mandatory `\033[0m` reset + color cache invalidation when turning styles off or returning to `▀` half-block pixels; add `RenderToAnsiStringForTest()`, `SetRawPassthrough(bool)`, and `BorderStyle` parsing/resolution helpers.
- **Acceptance criteria:**
  - [x] `TextGlyph::style` is included in `operator==` and `DrawTextRow`/`DrawText` preserve source compatibility while accepting `uint8_t style = StyleNone`.
  - [x] Turning off any SGR style bit or transitioning from styled text to `▀` pixel emits `\033[0m` and resets cached FG/BG/style.
  - [x] `BorderStyle` supports `Auto` / `Rounded` / `Sharp` / `Ascii` with clean string round-trip and auto-resolution setter on `TerminalCanvas`.
  - [x] `SetRawPassthrough(bool)` bypasses `ApplyPalette` and scanlines cleanly for `BossScreen`.
  - [x] `RenderToAnsiStringForTest()` builds the exact ANSI diff frame without writing to stdout.
- **Verification:**
  - [x] `cmd /c build.bat` compiles cleanly with zero warnings.
- **Dependencies:** None
- **Files likely touched:** `src/engine/TerminalCanvas.h`, `src/engine/TerminalCanvas.cpp`

### Task 2: `ui-theme-system` — 7-Theme `PaletteTheme` & Semantic `UiTheme` Tokens
**Description:** Expand `PaletteTheme` in `src/engine/Color.h` to 7 themes (`Midnight` new default → `Warm` → `Paper` → `NES` → `Matrix` → `GameBoy` → `Amber`) with alias parser, `NextPalette` mod 7, and updated `ApplyPalette`. Create `src/engine/UiTheme.h` and `src/engine/UiTheme.cpp` providing WCAG-calibrated `UiTheme` semantic color tokens and relative luminance contrast helpers.
- **Acceptance criteria:**
  - [x] `PaletteTheme` supports all 7 values, aliases, display names, and `Midnight` default fallback.
  - [x] `ApplyPalette()` keeps identity passthrough for `Midnight`/`Paper`/`NES`, subtle warm tint for `Warm`, and preserves `Matrix`/`GameBoy`/`Amber` filters verbatim.
  - [x] `GetUiTheme(PaletteTheme)` returns calibrated tokens for all 7 themes passing WCAG `>= 4.5:1` (`text_primary` on `bg_panel` & `bg_selected`) and `>= 3.0:1` (`text_secondary` on `bg_panel`), including post-`ApplyPalette()` checks for monochrome themes.
  - [x] `BossScreen` renders with raw RGB passthrough active regardless of current theme.
- **Verification:**
  - [x] `cmd /c build.bat` builds cleanly with `src/engine/UiTheme.cpp`.
- **Dependencies:** None
- **Files likely touched:** `src/engine/Color.h`, `src/engine/UiTheme.h` (new), `src/engine/UiTheme.cpp` (new)

## Checkpoint 1: After Tasks 1–2
- [x] `cmd /c build.bat` succeeds cleanly.
- [x] `.\retro.exe --test-all` passes existing regression baseline.

---

## Phase 2: Terminal Font Adapter & Shared UI Components

### Task 3: `terminal-font-adapter` — 4-Terminal Host Detector, Font Scan, `conhost` Live Restore & WT Profile Patcher
**Description:** Create `src/engine/TerminalFont.h/.cpp` implementing host detection (`WindowsTerminal`, `VSCode`, `WindowsConhost`, `ITerm2`, `AppleTerminal`, `Kitty`, `Alacritty`, `WezTerm`, `Ghostty`, `GnomeTerminal`, `Konsole`, `Unknown`) with testable mock-env overload, zero-dep installed monospace/CJK font scan (`EnumFontFamiliesExW` via `gdi32` on Win32, `fc-list` via safe `fork/execvp` + directory fallback on POSIX), JSONC-safe idempotent Windows Terminal `"Retro Arcade"` profile patcher (`--dry-run` + timestamped `.retro-bak-*` backup + atomic rename + never touching `defaultProfile`), and CLI printers for `retro font check`, `retro font setup-wt`, and `retro font guide`. Upgrade `TerminalDriver` for legacy `conhost` runtime font optimization and 100% exit/Ctrl+C restoration.
- **Acceptance criteria:**
  - [x] `DetectTerminalHost` & mock-env overload accurately classify all supported terminal families.
  - [x] Legacy `conhost` font switching triggers only when `WindowsConhost` and `conhost_auto_font != "0"`, verifies change, never fails `Init()`, and restores 100% in `Restore()` and `ConsoleCtrlHandler`.
  - [x] WT `settings.json` JSONC patcher handles standard JSON, `//` and `/* */` comments, trailing commas, legacy array `"profiles": [...]`, idempotent GUID update, mandatory `.retro-bak-*` backup, atomic write, `--dry-run`, and never alters `defaultProfile`.
  - [x] `retro font check` and `retro font guide [target]` print clean UTF-8 diagnostic and ready-to-paste configs using detected local font.
- **Verification:**
  - [x] `cmd /c build.bat` builds cleanly with `-lgdi32` and zero runtime DLL deps.
- **Dependencies:** Task 1
- **Files likely touched:** `src/engine/TerminalFont.h` (new), `src/engine/TerminalFont.cpp` (new), `src/engine/TerminalDriver.h`, `src/engine/TerminalDriver.cpp`

### Task 4: `ui-kit-components` — Shared `UiKit` Primitives, `FontCheckOverlay` & Bilingual `I18n`
**Description:** Create `src/ui/UiKit.h/.cpp` (`GetBoxGlyphs`, `DrawCard`, `DrawModal`, `DrawDivider`, `DrawSectionHeader`, `DrawBadge`, `DrawProgressBar`, `DrawKeyHintBar`, `DrawScrollBar`, `DrawBannerArt`) and `src/ui/FontCheckOverlay.h/.cpp` (interactive live CJK 2:1 alignment ruler, `▀` half-block seam strip, rounded box & SGR weight sample, 24-bit gradient, `[B]` live border style switcher). Add all `v1.4.0` bilingual EN/ZH strings to `src/engine/I18n.h/.cpp`.
- **Acceptance criteria:**
  - [x] All `UiKit` primitives respect `canvas.GetResolvedBorderStyle()` (`Rounded` / `Sharp` / `Ascii`), avoid EAW ambiguity collisions, and clamp cleanly on narrow viewports (`50×24`).
  - [x] `FontCheckOverlay` caches `TerminalFontReport` on open (zero font scans inside `Render()`), supports `[B]` live border style switching & persistence to `local_inventory`, and closes cleanly on `Esc`/`Enter`.
  - [x] Every `TextId` in `I18n` has non-empty EN and ZH entries.
- **Verification:**
  - [x] `cmd /c build.bat` compiles all new UI modules cleanly.
- **Dependencies:** Task 1, Task 2, Task 3
- **Files likely touched:** `src/ui/UiKit.h` (new), `src/ui/UiKit.cpp` (new), `src/ui/FontCheckOverlay.h` (new), `src/ui/FontCheckOverlay.cpp` (new), `src/engine/I18n.h`, `src/engine/I18n.cpp`

## Checkpoint 2: After Tasks 3–4
- [x] `cmd /c build.bat` builds cleanly with zero warnings.
- [x] `.\retro.exe --test-all` passes 100%.

---

## Phase 3: Unified Visual Redesign Across All Surfaces

### Task 5: `lobby-and-overlays-redesign` — Redesign `AsciiLobby`, Grouped `SettingsOverlay`, `LeaderboardCenter` & `ManualOverlay`
**Description:** Overhaul `AsciiLobby` (crisp block-art `RETRO ARCADE` gradient banner with ASCII fallback, elevated cartridge cards, steady `›`/`>` indicator + restrained CTA pulse, structured preview pane, decluttered `DrawKeyHintBar` footer, calm `Paper`-friendly ambient background), `SettingsOverlay` (4 non-focusable visual section headers with contiguous selectable `Row` indices, new `RowBorderStyle` and `RowFontCheck` rows launching `FontCheckOverlay`, scrollbar, high-contrast inline editing), `LeaderboardCenter` (rounded `UiKit` container, pill tabs with `StyleBold | StyleUnderline`, zebra row striping, crisp matrix framing), and `ManualOverlay` (sectioned `UiKit` modal with highlighted keycaps and scrollbar).
- **Acceptance criteria:**
  - [x] All 4 redesigned surfaces use `GetUiTheme(canvas.GetPalette())`, `UiKit` primitives, and SGR text weights consistently across all 7 themes (including `Paper` light mode).
  - [x] `SettingsOverlay` opens/closes `FontCheckOverlay` cleanly without leaking keys to gameplay/lobby; `RowBorderStyle` updates `canvas.SetBorderStyle(...)` and persists `ui_border_style` locally (not marking cloud profile dirty).
  - [x] All surfaces render cleanly on wide (`120×80`), standard (`80×44`), and compact (`60×26` / `54×24`) viewports in both EN and ZH.
- **Verification:**
  - [x] `cmd /c build.bat` and `.\retro.exe --test-all` pass 100%.
- **Dependencies:** Task 4
- **Files likely touched:** `src/lobby/AsciiLobby.h/.cpp`, `src/ui/SettingsOverlay.h/.cpp`, `src/ui/LeaderboardCenter.cpp`, `src/ui/ManualOverlay.cpp`

### Task 6: `ingame-hud-polish` — Unified HUD & Modal Polish Across Dino, Snake, Tetris & Mario
**Description:** Upgrade HUD headers, arena frames, and Pause/GameOver/StageClear modals across `DinoGame`, `SnakeGame`, `TetrisGame`, and `MarioGame` using `UiKit` + `UiTheme` + SGR weights. Fix low-contrast `DarkGray` side controls in `TetrisGame` and add a crisp tinted top HUD bar strip in `MarioGame` for 100% legibility against blue sky and clouds.
- **Acceptance criteria:**
  - [x] Zero changes to physics constants, hitboxes, spawn RNG, collision math, scoring formulas, Daily Seed determinism, Ghost replay format, or core pixel sprites.
  - [x] `TetrisGame` left controls & right stats panels are crisp and readable in all 7 themes.
  - [x] `MarioGame` top HUD bar remains high-contrast against bright sky and white clouds.
  - [x] Pause, GameOver, and StageClear modals across all 4 games use `UiKit::DrawCard` with `UiTheme` tokens and SGR hierarchy.
- **Verification:**
  - [x] `cmd /c build.bat` and `.\retro.exe --test-all` (including all Daily determinism, Ghost, and 4-game regression assertions) pass 100%.
- **Dependencies:** Task 4
- **Files likely touched:** `src/games/dino/DinoGame.cpp`, `src/games/snake/SnakeGame.cpp`, `src/games/tetris/TetrisGame.cpp`, `src/games/mario/MarioGame.cpp`

## Checkpoint 3: After Tasks 5–6
- [x] `cmd /c build.bat` succeeds cleanly with zero warnings.
- [x] `.\retro.exe --test-all` passes 100%.

---

## Phase 4: CLI Wiring, Build/Launchers, Docs, Full Verification & Code Review Gate

### Task 7: `cli-docs-and-verification` — CLI Commands, Build/Launchers, Docs & Comprehensive v1.4.0 `--test-all`
**Description:** Wire `retro font [check|setup-wt [--dry-run]|guide [target]]`, `retro config set-theme <7 themes>`, `retro config set-border <auto|rounded|sharp|ascii>`, updated `retro config show` & `retro help`, default `"midnight"` theme loading, `BossScreen` raw passthrough in `src/main.cpp`. Update `build.bat`, `CMakeLists.txt`, `play.ps1`, `play.sh` (version `v1.4.0` + non-intrusive font tip), and `GEMINI.md`. Add `RunTypographyAndThemeSelfTest()`, `RunTerminalFontAdapterSelfTest()`, and update `RunLobbySelfTest()` for 7-theme cycling inside `src/main.cpp`.
- **Acceptance criteria:**
  - [x] `retro font`, `retro font check`, `retro font setup-wt --dry-run`, `retro font guide`, `retro config set-theme`, `retro config set-border`, `retro config show`, and `retro help` all work cleanly from CLI.
  - [x] `ui_border_style` and `conhost_auto_font` are verified excluded from `ExportProfileSnapshot()`.
  - [x] `RunTypographyAndThemeSelfTest()`, `RunTerminalFontAdapterSelfTest()`, and updated `RunLobbySelfTest()` cover all SPEC Section 7 assertions.
  - [x] `build.bat`, `CMakeLists.txt`, `play.ps1`, `play.sh`, and `GEMINI.md` are synced to `v1.4.0`.
- **Verification:**
  - [x] `cmd /c build.bat` zero warnings/errors, zero external DLL dependencies.
  - [x] `.\retro.exe --test-all` 100% PASS.
  - [x] CLI smoke checks for `font check`, `font setup-wt --dry-run`, `font guide vscode`, `config show`, `help`.
- **Dependencies:** Task 3, Task 5, Task 6
- **Files likely touched:** `src/main.cpp`, `build.bat`, `CMakeLists.txt`, `play.ps1`, `play.sh`, `GEMINI.md`

### Task 8: Mandatory 5-Dimension Auto Code Review Gate (`GEMINI.md` §7.2)
**Description:** Invoke independent `code-reviewer` subagent covering Correctness, Readability & Simplicity, Architecture, Security, and Performance; fix all `Critical` and `Required` defects to zero and re-run `cmd /c build.bat` + `.\retro.exe --test-all`. Present final summary, review report, and `git status` without executing `git commit` or `git push`.
- **Acceptance criteria:**
  - [x] Independent `code-reviewer` review completed across all 5 dimensions.
  - [x] 0 unresolved `Critical` or `Required` findings remaining.
  - [x] Final `cmd /c build.bat` and `.\retro.exe --test-all` 100% green after all review fixes.
  - [x] Zero `git commit` / `git push` executed; clean `git status` presented for user inspection.
- **Verification:**
  - [x] `cmd /c build.bat` && `.\retro.exe --test-all` && `git status`.
- **Dependencies:** Task 7
- **Files likely touched:** Any files refined during review + `tasks/todo.md`

## Checkpoint 4: Final Release Readiness Gate
- [x] All tasks 1–8 checked `[x]` in `tasks/todo.md`.
- [x] Standalone zero-DLL `retro.exe` built cleanly with zero warnings.
- [x] `.\retro.exe --test-all` passes 100%.
- [x] Five-dimension Code Review passed with 0 `Critical` / `Required` findings remaining.
- [x] Summary, review report, and `git status` presented to user awaiting explicit commit/push confirmation.
