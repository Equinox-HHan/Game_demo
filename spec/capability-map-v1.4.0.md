# Capability Map: Terminal Retro Arcade — v1.4.0 (Terminal Font Optimization, Typography Engine & Unified UI Aesthetics)

> **Version**: `v1.4.0`  
> **Branch**: `version_1.4.0` (branched from `main` @ `v1.3.1`)  
> **Status**: Approved Design — Ready for Planning & Implementation  
> **Master Spec**: [spec/SPEC-v1.4.0.md](SPEC-v1.4.0.md)

---

## Active Modules (In Scope for v1.4.0)

| Module ID | Responsibility | Depends On |
| :--- | :--- | :--- |
| `canvas-typography` | Upgrade `TerminalCanvas` text layer (`TextGlyph`) with ANSI SGR font style flags (`Bold`, `Dim`, `Italic`, `Underline`), clean SGR state diffing with zero bleed into `▀` half-block pixels, styled text drawing overloads (`DrawTextRowStyled` / `DrawTextStyled`), East Asian Ambiguous width safety helpers, and Unicode/ASCII border glyph resolution (`BorderStyle`: `Auto`, `Rounded`, `Sharp`, `Ascii`). | — |
| `ui-theme-system` | Expand `PaletteTheme` from 4 to 7 themes — adding **Soft Midnight** (`midnight`, new default), **Warm Retro** (`warm`), and **Soft Paper** (`paper`) alongside preserved classics (`nes`, `matrix`, `gameboy`, `amber`). Separate semantic **UI Color Tokens (`UiTheme`)** (surface elevation hierarchy, 3-level text contrast, semantic accents, selection & badge colors) from pixel-layer `ApplyPalette()`, keeping game sprites readable in every theme (including Light `paper`) and preserving raw passthrough for `BossScreen`. | — |
| `terminal-font-adapter` | Cross-terminal host detection (`WindowsTerminal`, `VSCode`, `WindowsConhost`, `ITerm2`, `AppleTerminal`, `Kitty`, `Alacritty`, `WezTerm`, `Ghostty`, `GnomeTerminal`, `Konsole`, `Unknown`) and installed monospace/CJK font discovery (zero external deps). Legacy `conhost` runtime best-font switching with 100% exit restoration in `TerminalDriver`. New `retro font` CLI suite (`check`, `setup-wt [--dry-run]`, `guide [host]`) featuring timestamped backup + idempotent dedicated `"Retro Arcade"` Windows Terminal profile (`lineHeight: 1.0`) and tailored copy-paste configs for VSCode/IDE & Linux/macOS. | `canvas-typography` |
| `ui-kit-components` | Reusable zero-allocation TUI component primitives (`src/ui/UiKit.h/.cpp`): `DrawCard`, `DrawModal`, `DrawDivider`, `DrawSectionHeader`, `DrawBadge`, `DrawKeyHintBar`, `DrawScrollBar`, and `DrawBannerArt` using rounded Unicode box-drawing (`╭─╮│╰─╯`) with automatic `Sharp`/`Ascii` fallback and semantic `UiTheme` tokens. Also includes interactive `FontCheckOverlay` (live CJK 2:1 ruler, `▀` seam strip, box-drawing, SGR weight samples & 24-bit gradient) accessible from Settings. | `canvas-typography`, `ui-theme-system`, `terminal-font-adapter` |
| `lobby-and-overlays-redesign` | Unified visual overhaul of `AsciiLobby` (refined block-art `RETRO ARCADE` header, elevated cartridge cards, restrained selection pulse, structured preview pane, decluttered keycap footer), `SettingsOverlay` (visual section headers for Account / Display & Typography / Gameplay Tuning / Keybindings without breaking contiguous selectable row indices, plus Border Style toggle and Font Check entry), `LeaderboardCenter` (modern pill tabs, subtle row striping & hierarchy, crisp matrix borders), `ManualOverlay` (sectioned card styling), and bilingual `I18n` updates. | `ui-kit-components` |
| `ingame-hud-polish` | Unified visual refresh of in-game HUD bars, borders, and Pause / GameOver / StageClear modals across all 4 games (`DinoGame`, `SnakeGame`, `TetrisGame`, `MarioGame`) using `UiKit` + `UiTheme` + SGR text weights — fixing low-contrast `DarkGray` labels (e.g., Tetris controls) and blocky modal frames while maintaining **0% behavioral change** to physics, hitboxes, scoring, RNG/Daily determinism, or pixel sprites. | `ui-kit-components` |
| `cli-docs-and-verification` | Wire `retro font` CLI subcommands, update `retro config set-theme` / `set-border`, `play.ps1` / `play.sh` (`v1.4.0` + optional non-intrusive font tip), `build.bat` / `CMakeLists.txt`, `GEMINI.md`, and add comprehensive `v1.4.0` headless self-tests inside `--test-all` (SGR emission & reset, 7-theme contrast & cycle, border fallback, terminal detection, WT profile JSON dry-run/idempotency/backup, multi-viewport EN/ZH rendering across all redesigned screens). | `terminal-font-adapter`, `lobby-and-overlays-redesign`, `ingame-hud-polish` |

---

## Build Order (Acyclic Dependency DAG)

```text
1. canvas-typography            (SGR Bold/Dim/Italic/Underline + BorderStyle + EAW safety)
2. ui-theme-system              (7-theme PaletteTheme + semantic UiTheme tokens + default=midnight)
3. terminal-font-adapter        (4-terminal detector, font scan, conhost live restore, WT profile & guides)
4. ui-kit-components            (Reusable UiKit rounded cards/modals/badges + FontCheckOverlay)
5. lobby-and-overlays-redesign  (AsciiLobby, grouped SettingsOverlay, LeaderboardCenter, ManualOverlay, I18n)
6. ingame-hud-polish            (Dino / Snake / Tetris / Mario HUDs & Pause/GameOver/Clear modals)
7. cli-docs-and-verification    (CLI retro font/config, launchers/build scripts, full v1.4.0 --test-all)
```

> Modules `1` (`canvas-typography`) and `2` (`ui-theme-system`) have no mutual dependency and can be implemented sequentially or in parallel as the foundation slice; Modules `5` and `6` are independent after Module `4` (`ui-kit-components`) is green.

---

## Deferred Modules (Out of Scope for v1.4.0)

| Module ID | Summary | Reason Deferred |
| :--- | :--- | :--- |
| `auto-font-downloader` | Downloading and installing open-source `.ttf`/`.otf` fonts (e.g., Maple Mono / Sarasa) from the internet automatically | Explicitly excluded during intent alignment; preserves offline-first zero-surprise philosophy and avoids OS font-registry permission complexity. |
| `gameplay-physics-rework` | Modifying game mechanics, physics, hitboxes, levels, or core pixel art sprites in Dino / Snake / Tetris / Mario | Explicitly out of scope; `v1.4.0` is strictly a typography, font-environment, and UI visual quality upgrade with zero gameplay regression risk. |
| `boss-screen-theming` | Applying colorful themes or rounded borders to `BossScreen` | Intentionally excluded; `BossScreen` must stay plain neutral CMake build logs for authentic stealth disguise. |
| `custom-user-theme-json` | Loading arbitrary user-authored `.json`/`.toml` color scheme files from disk | Over-engineering for 7 curated built-in themes; can be reconsidered in a future `v1.5+` if players request custom palette sharing. |
| `gui-or-graphics-protocol` | Kitty Graphics / Sixel image rendering or native GUI window wrapper | Violates the project's core principle of 100% terminal-native zero-dependency portability across PowerShell, CMD, Bash, and Zsh. |
