# Spec: Terminal Retro Arcade — v1.4.0 (Terminal Font Optimization, Typography Engine & Unified UI Aesthetics)

> **Version**: `v1.4.0`  
> **Working Branch**: `version_1.4.0` (from `main` @ `v1.3.1`)  
> **Status**: Approved Design — Ready for Planning & Implementation  
> **Capability Map**: [spec/capability-map-v1.4.0.md](capability-map-v1.4.0.md)  
> **Governance**: Must follow [GEMINI.md](../GEMINI.md) Section 7.2 (Mandatory Auto Code Review Gate) & Section 8.1 (No Auto-Commit / No Auto-Push without explicit user instruction).

---

## 0. Explicit Assumptions (Review Before Approval)

1. **Zero Cloud Backend Changes Needed**: `cloud/src/index.ts` validates `profile_json` as an opaque JSON object (`<= 16 KB`) with no hardcoded palette allowlist. Therefore, new theme values (`"midnight"`, `"warm"`, `"paper"`) sync transparently via existing Tier-2 cloud profiles without redeploying the Cloudflare Worker.
2. **Device-Local Terminal Preferences**: Border style (`ui_border_style`: `"auto" | "rounded" | "sharp" | "ascii"`) and `conhost` auto-font toggle (`conhost_auto_font`: `"1" | "0"`) describe **local terminal host capabilities**, so they persist in local SQLite `local_inventory` and are **not** overwritten across devices by cloud `profile_json` sync. Theme (`palette`) remains cloud-synced as before.
3. **Existing User Theme Preservation**: New installs and existing users who never explicitly saved a `"palette"` row in `local_inventory` will automatically default to `"midnight"` (**Soft Midnight**). Existing users who already explicitly saved `"nes"`, `"matrix"`, `"gameboy"`, or `"amber"` keep their saved choice untouched.
4. **Windows System Libraries**: Font discovery on Windows may use core OS libraries (`gdi32` / `advapi32`) that are already part of every Windows installation (zero third-party DLLs, fully compatible with `-static -static-libgcc -static-libstdc++`), while POSIX uses `fc-list` via safe `fork/execvp` with directory fallback.
5. **BossScreen Integrity**: Activating the Boss Key (`Tab`) continues to temporarily switch the canvas to raw RGB passthrough so `BossScreen` always renders as neutral dark-gray CMake compiler logs regardless of the active theme (including `paper` Light theme).

---

## 1. Objective

Deliver a cohesive, eye-friendly visual and typographic upgrade across **Terminal Retro Arcade** on two coordinated fronts:

1. **Engine-Level Typography & Unified TUI Aesthetics**:
   - Upgrade `TerminalCanvas` to emit ANSI SGR text attributes (**Bold**, **Dim**, **Italic**, **Underline**) cleanly with zero style leakage onto `▀` half-block pixels.
   - Replace lopsided pixel-drawn borders (`DrawRect`, where vertical edges are 1 full column thick and horizontal edges are 1 half-block thin) with crisp **Unicode rounded box-drawing (`╭─╮│╰─╯`)**, subtle dividers (`─`), pill badges, and structured visual hierarchy — with safe automatic/manual fallback to `Sharp` (`┌─┐│└─┘`) or `Ascii` (`+-|`) and strict avoidance of East Asian Ambiguous width collisions.
   - Introduce a **Semantic UI Theme System (`UiTheme`)** across **7 palettes**:
     - **3 New Comfortable Themes**: **Soft Midnight** (`midnight`, new default), **Warm Retro** (`warm`), **Soft Paper** (`paper`, high-readability light mode);
     - **4 Preserved Classic Themes**: **NES TrueColor** (`nes`), **Matrix Green** (`matrix`), **GameBoy DMG** (`gameboy`), **Amber CRT** (`amber`).
   - Redesign **every user-facing surface** under one consistent design language: `AsciiLobby`, grouped `SettingsOverlay`, `LeaderboardCenter`, `ManualOverlay`, and all 4 games' HUD bars & Pause/GameOver/StageClear modals — while keeping gameplay physics, hitboxes, scoring, RNG determinism, and `BossScreen` completely untouched.
2. **Cross-Terminal Host Font & Line-Height Optimization (All 4 Terminal Families)**:
   - **Legacy Windows Console (`conhost.exe`)**: Automatically detect raster/tiny/non-ideal fonts on startup, temporarily switch to the best installed crisp monospace font via Win32 `SetCurrentConsoleFontEx`, and **100% restore** the original font on exit (`TerminalDriver::Restore()`).
   - **Windows Terminal (`WT_SESSION` / `wt.exe`)**: Zero silent modification on startup; provide opt-in `retro font setup-wt` (with `--dry-run` preview and mandatory timestamped `.retro-bak` backup) that idempotently adds a dedicated **`"Retro Arcade"`** profile with optimal installed font, `lineHeight: 1.0` (eliminating `▀` half-block horizontal seams!), ClearType antialiasing, and Soft Midnight background — never touching `defaultProfile` or existing user profiles.
   - **VSCode / Cursor / IDE Integrated Terminal & Linux / macOS Terminals**: Auto-detect host terminal (`TERM_PROGRAM`, `KITTY_WINDOW_ID`, `ALACRITTY_WINDOW_ID`, `WT_SESSION`, etc.) and installed monospace/CJK fonts, provide tailored copy-paste config snippets via `retro font guide`, and ship an interactive **Font & Alignment Diagnostic Overlay** inside Settings (`retro font check` in CLI).

---

## 2. Tech Stack

- **Language & Build**: C++17 (MinGW-w64 GCC / Clang / MSVC), zero external libraries, zero runtime DLL dependencies (`-static -static-libgcc -static-libstdc++`).
- **Platform APIs**:
  - Windows: `kernel32` (`GetCurrentConsoleFontEx` / `SetCurrentConsoleFontEx`), `user32`, `gdi32` (`EnumFontFamiliesExW`), `shell32`, `winmm`, `winhttp`.
  - POSIX (Linux / macOS): `termios`, `ioctl`, `fork/execvp` (`fc-list` optional probe), standard filesystem font directory scan, `pthread`, `dl`.
- **Storage**: Embedded SQLite3 (`src/db/sqlite3.c/.h`, WAL mode) — zero schema migration required (reuses existing `local_inventory` key-value table).
- **Verification**: Built-in headless C++ test runner (`retro.exe --test-all`), including new `v1.4.0` SGR, theme, border, font-adapter, WT JSON serializer/backup, and multi-viewport UI regression suites.

---

## 3. Commands

```powershell
# Windows Static Build (zero DLL deps -> build/retro.exe & retro.exe)
cmd /c build.bat

# Cross-Platform CMake Build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Full Offline Automated Self-Test Suite (all v1.0.x ~ v1.4.0 assertions)
.\retro.exe --test-all

# Targeted Self-Tests
.\retro.exe --test-lobby
.\retro.exe --test-games
.\retro.exe --test-render

# New v1.4.0 Terminal Font & Appearance CLI Commands
.\retro.exe font                           # Alias for `retro font check` (terminal & font diagnostic + live alignment test)
.\retro.exe font check                     # Inspect host terminal, installed CJK/mono fonts, CJK 2:1 & half-block alignment strips
.\retro.exe font setup-wt --dry-run        # Preview dedicated Windows Terminal "Retro Arcade" profile without writing disk
.\retro.exe font setup-wt                  # Back up settings.json & idempotently add/update "Retro Arcade" WT profile
.\retro.exe font guide [wt|vscode|macos|linux|conhost]  # Print tailored font & lineHeight=1.0 config using best detected local font

# Extended Config Commands
.\retro.exe config set-theme <midnight|warm|paper|nes|matrix|gameboy|amber>
.\retro.exe config set-border <auto|rounded|sharp|ascii>
.\retro.exe config show                    # Displays active theme, border style & detected terminal host
```

---

## 4. Project Structure

```text
spec/
├── capability-map-v1.4.0.md       # Module boundaries & DAG build order
└── SPEC-v1.4.0.md                 # This specification
src/
├── engine/
│   ├── Color.h                    # [UPGRADED] 7-theme PaletteTheme enum, alias parser, default=Midnight, pixel filter
│   ├── UiTheme.h / UiTheme.cpp    # [NEW] Semantic UiTheme color tokens for all 7 themes + WCAG contrast guarantees
│   ├── TerminalCanvas.h/.cpp      # [UPGRADED] TextStyle SGR flags, styled text API, clean SGR diffing, BorderStyle
│   ├── TerminalDriver.h/.cpp      # [UPGRADED] Legacy conhost live font switch & guaranteed exit restoration
│   ├── TerminalFont.h/.cpp        # [NEW] 4-terminal host detector, installed font scanner, WT profile manager, CLI guide/check
│   └── I18n.h/.cpp                # [UPGRADED] Bilingual EN/ZH strings for 7 themes, border styles, Settings groups & Font Check
├── ui/
│   ├── UiKit.h / UiKit.cpp        # [NEW] Shared rounded/sharp/ASCII card, modal, divider, badge, section header, key-hint & scrollbar primitives
│   ├── FontCheckOverlay.h/.cpp    # [NEW] Interactive in-app Font & Alignment Diagnostic overlay launched from Settings
│   ├── SettingsOverlay.h/.cpp     # [UPGRADED] Grouped visual sections, Border Style & Font Check rows, UiKit/UiTheme styling
│   ├── LeaderboardCenter.h/.cpp   # [UPGRADED] Unified UiKit frame, pill tabs, subtle row striping, semantic contrast
│   ├── ManualOverlay.h/.cpp       # [UPGRADED] Sectioned UiKit card styling & SGR hierarchy
│   └── BossScreen.h/.cpp          # [UNCHANGED] Preserves plain neutral CMake compiler log stealth disguise
├── lobby/
│   └── AsciiLobby.h/.cpp          # [UPGRADED] Block-art RETRO ARCADE title, elevated cards, restrained pulse, clean keycap footer
├── games/
│   ├── dino/DinoGame.cpp          # [UPGRADED] UiTheme-aware HUD, frame & Pause/GameOver modals (zero physics/sprite changes)
│   ├── snake/SnakeGame.cpp        # [UPGRADED] UiTheme-aware HUD, frame & Pause/GameOver modals (zero logic changes)
│   ├── tetris/TetrisGame.cpp      # [UPGRADED] Readable side-panel controls/stats (fixes DarkGray), UiKit Pause/GameOver/Tetris modals
│   └── mario/MarioGame.cpp        # [UPGRADED] Crisp high-contrast HUD bar & UiKit GameOver/StageClear modals (zero physics changes)
└── main.cpp                       # [UPGRADED] Wire `retro font`, `config set-border`, default="midnight", BossKey raw passthrough, v1.4.0 --test-all
build.bat / CMakeLists.txt         # [UPGRADED] Add UiTheme.cpp, TerminalFont.cpp, UiKit.cpp, FontCheckOverlay.cpp (+ gdi32 on Win32), v1.4.0 banner
play.ps1 / play.sh                 # [UPGRADED] TargetVersion = v1.4.0 + non-intrusive one-line `retro font` tip
GEMINI.md                          # [UPGRADED] Sync v1.4.0 milestone & file inventory upon delivery
```

---

## 5. Module Specifications & Exact Contracts

### 5.1 `canvas-typography` — SGR Font Styles & Safe Border Primitives (`TerminalCanvas.h/.cpp`)

#### A. Text Style Bitmask & `TextGlyph` Extension
```cpp
enum TextStyle : uint8_t {
    StyleNone      = 0,
    StyleBold      = 1 << 0, // ANSI SGR 1
    StyleDim       = 1 << 1, // ANSI SGR 2 (mutually exclusive with Bold; Bold wins if both set)
    StyleItalic    = 1 << 2, // ANSI SGR 3
    StyleUnderline = 1 << 3  // ANSI SGR 4
};

enum class BorderStyle : uint8_t {
    Auto    = 0, // Resolves to Rounded on modern UTF-8 terminals, Ascii on legacy raster conhost / dumb TERM
    Rounded = 1, // ╭ ─ ╮ │ ╰ ╯ ├ ┤
    Sharp   = 2, // ┌ ─ ┐ │ └ ┘ ├ ┤
    Ascii   = 3  // + - + | + + + +
};
```
- Add `uint8_t style = StyleNone;` to `TextGlyph` (included in `operator==` so style changes always trigger dirty cell re-rendering).
- Preserve all existing `DrawText(...)` and `DrawTextRow(...)` signatures (defaulting to `style = StyleNone`) for 100% source compatibility, and add overloads/default parameter:
  ```cpp
  void DrawTextRow(int col, int term_row, const std::string& text,
                   Pixel fg, Pixel bg = colors::Black,
                   bool transparent_bg = true, uint8_t style = StyleNone);
  void DrawText(int x, int y, const std::string& text,
                Pixel color, bool transparent_bg = true, uint8_t style = StyleNone);
  ```
- Store `BorderStyle border_style_ = BorderStyle::Auto;` and resolved effective style (`Rounded` / `Sharp` / `Ascii`) on `TerminalCanvas` so every UI module reads a single source of truth via `canvas.GetResolvedBorderStyle()`.

#### B. Bulletproof ANSI SGR Emission Rules (`TerminalCanvas::Present()`)
1. Track `uint8_t last_style = StyleNone;` across the frame output buffer.
2. Normalize `uint8_t cur_style = cur_text.HasText() ? cur_text.style : StyleNone;` (if both `StyleBold` and `StyleDim` are set, clear `StyleDim`).
3. **Turning styles OFF**: Whenever `(last_style & ~cur_style) != 0` (including transitioning from a styled text glyph back to a `▀` half-block pixel!), emit `"\033[0m"` and reset `last_fg_r = -1; last_bg_r = -1; last_style = StyleNone;`. This avoids legacy VT100 bugs with `\033[22m` and guarantees **zero bold/dim/underline bleeding** onto pixels or adjacent text.
4. **Turning styles ON**: Emit `\033[1m` / `\033[2m` / `\033[3m` / `\033[4m` (combined as one SGR sequence when multiple bits turn on, e.g., `\033[1;4m`) and update `last_style = cur_style`.
5. **Headless Capture Support**: Add `std::string RenderToAnsiStringForTest()` (or internal helper `BuildPresentBuffer()`) so `--test-all` can assert exact SGR sequences, reset boundaries, and zero style leakage deterministically without scraping stdout.

#### C. East Asian Ambiguous (EAW) Width Safety Contract
- Structural box-drawing (`╭╮╰╯─│├┤`) is emitted via `TextGlyph` and triggers existing cursor re-anchoring (`cursor_col = -1`) after non-ASCII bytes, preventing cumulative horizontal drift even on imperfect fonts.
- **Forbidden inline icon glyphs**: Do NOT use EAW-ambiguous stars/circles/triangles (`★`, `●`, `◆`, `▲`, `▶`, `▸`) tightly packed against adjacent text without a guard space or ASCII alternative; in `Ascii` border mode, ALL decorative indicators automatically fall back to pure 7-bit ASCII (`>`, `*`, `-`, `|`, `[x]`).
- In `Rounded` / `Sharp` modes, prefer narrow safe separators (`·`, `│`, `─`, `›`, `»`, `•`) always followed by at least one space when used as prefixes so CJK fallback fonts can never overlap the next glyph.

---

### 5.2 `ui-theme-system` — 7-Theme Semantic Palette Architecture (`Color.h` + `UiTheme.h/.cpp`)

#### A. Expanded `PaletteTheme` Enum & Default Migration
```cpp
enum class PaletteTheme {
    Midnight = 0, // [NEW DEFAULT] Soft Midnight (Tokyo Night / Catppuccin-inspired layered dark)
    Warm     = 1, // [NEW] Warm Retro (Gruvbox-inspired cozy espresso & amber-gold)
    Paper    = 2, // [NEW] Soft Paper (warm parchment daylight mode with deep charcoal ink)
    NES      = 3, // [CLASSIC] Original 24-bit NES vibrant truecolor
    Matrix   = 4, // [CLASSIC] Hacker green CRT monochrome
    GameBoy  = 5, // [CLASSIC] Nintendo DMG-01 4-shade olive handheld
    Amber    = 6  // [CLASSIC] Classic VT220 / IBM amber monochrome CRT
};
```
- **Cycle order (`NextPalette`)**: `Midnight → Warm → Paper → NES → Matrix → GameBoy → Amber → Midnight` (`mod 7`).
- **`PaletteFromString` parsing**:
  - `"midnight"` / `"soft"` / `"dark"` / `"default"` → `PaletteTheme::Midnight`
  - `"warm"` / `"gruvbox"` / `"cozy"` → `PaletteTheme::Warm`
  - `"paper"` / `"light"` / `"day"` → `PaletteTheme::Paper`
  - `"nes"` / `"classic"` → `PaletteTheme::NES`
  - `"matrix"` / `"green"` → `PaletteTheme::Matrix`
  - `"gameboy"` / `"gb"` / `"dmg"` → `PaletteTheme::GameBoy`
  - `"amber"` / `"crt"` → `PaletteTheme::Amber`
  - Unknown/empty fallback → `PaletteTheme::Midnight`.
- **Database default**: `db.GetConfig("palette", "midnight")` everywhere. Existing users who never wrote `"palette"` get `Midnight`; existing users with saved `"nes"` / `"matrix"` / `"gameboy"` / `"amber"` keep their exact preference.
- **Pixel-layer `ApplyPalette(Pixel c, PaletteTheme theme)`**:
  - `Midnight`, `Paper`, `NES`: **Identity passthrough (`return c`)** so game sprites (Mario, Tetris gems, Snake, Dino) retain authentic crisp colors and never wash out! (All UI panels, backdrops, borders, HUD bars, and modals pull their theme-specific colors from `UiTheme` instead.)
  - `Warm`: Gentle warm color-temperature harmonization (subtle warm tint, preserving hue legibility across all 4 games) while UI surfaces use `UiTheme(Warm)`.
  - `Matrix`, `GameBoy`, `Amber`: Preserves existing retro monochrome / 4-shade filters verbatim so classic fans get identical nostalgic visuals, while `UiTheme` supplies high-contrast luminance-safe tones that survive the monochrome filter cleanly.
- **BossScreen Passthrough Flag**: `TerminalCanvas::SetRawPassthrough(bool enabled)` (used when `BossScreen` is active) bypasses `ApplyPalette` and scanlines cleanly without mutating user's saved `PaletteTheme`.

#### B. Semantic UI Color Tokens (`UiTheme`)
```cpp
struct UiTheme {
    // Surface elevation hierarchy (canvas < panel < card < elevated/selected)
    Pixel bg_canvas;       // Full-screen lobby / outer backdrop
    Pixel bg_panel;        // Main container / modal background
    Pixel bg_card;         // Unselected card / table stripe alt background
    Pixel bg_selected;     // Focused list item / active card fill
    Pixel bg_editing;      // Inline text edit / key capture highlight fill
    Pixel bg_badge;        // Pill badge / tag subtle fill

    // Borders & dividers
    Pixel border_subtle;   // Outer frame & muted dividers
    Pixel border_panel;    // Panel / inactive card frame
    Pixel border_focus;    // Active panel / modal focus border

    // 3-tier typography hierarchy
    Pixel text_primary;    // Main headings, active items, primary values
    Pixel text_secondary;  // Subtitles, body copy, unselected labels
    Pixel text_muted;      // Hints, separators, inactive metadata, empty cells

    // Semantic accents (calibrated per theme for comfortable WCAG AA+ contrast)
    Pixel accent_primary;  // Primary brand / focus accent (Sky Cyan / Warm Gold / Deep Teal)
    Pixel accent_success;  // Online / synced / new record / Dino
    Pixel accent_warning;  // Pending / weekly / sprint / Mario
    Pixel accent_danger;   // Game over / error / invalid input
    Pixel accent_special;  // Tetris / highlight / editing cursor
    Pixel accent_gold;     // Coins / PB / rank #1 / trophy

    // 4-game cartridge accents (harmonized per theme)
    Pixel game_dino;
    Pixel game_snake;
    Pixel game_tetris;
    Pixel game_mario;

    // Banner 5-row vertical gradient colors
    Pixel banner_rows[5];

    // Text color drawn ON TOP of solid accent_primary / badge fill
    Pixel text_on_accent;
    bool is_light = false;
};
```
- **Target Calibrated Reference Swatches**:
  - **`Midnight` (Default)**: `bg_canvas {17, 21, 33}`, `bg_panel {24, 30, 46}`, `bg_card {30, 38, 58}`, `bg_selected {42, 54, 82}`, `border_subtle {54, 66, 94}`, `border_focus {114, 178, 245}`, `text_primary {228, 234, 246}`, `text_secondary {158, 171, 198}`, `text_muted {104, 117, 146}`, `accent_primary {114, 198, 248}`, `accent_success {126, 224, 168}`, `accent_warning {246, 198, 110}`, `accent_danger {244, 118, 134}`, `accent_special {206, 152, 248}`, `accent_gold {248, 214, 118}`.
  - **`Warm` (Cozy Gruvbox-Retro)**: `bg_canvas {28, 25, 23}`, `bg_panel {38, 34, 30}`, `bg_card {48, 43, 38}`, `bg_selected {66, 57, 46}`, `border_subtle {88, 76, 64}`, `border_focus {232, 182, 92}`, `text_primary {238, 226, 198}`, `text_secondary {186, 170, 142}`, `text_muted {128, 116, 98}`, `accent_primary {132, 192, 168}`, `accent_success {168, 204, 116}`, `accent_warning {238, 178, 86}`, `accent_danger {232, 110, 96}`, `accent_special {212, 140, 170}`, `accent_gold {246, 206, 102}`.
  - **`Paper` (Soft Daylight Light)**: `bg_canvas {244, 239, 228}`, `bg_panel {235, 228, 214}`, `bg_card {226, 218, 202}`, `bg_selected {208, 218, 226}`, `border_subtle {188, 178, 160}`, `border_focus {38, 108, 148}`, `text_primary {38, 35, 31}`, `text_secondary {92, 85, 76}`, `text_muted {136, 128, 116}`, `accent_primary {28, 112, 152}`, `accent_success {34, 128, 76}`, `accent_warning {176, 108, 20}`, `accent_danger {186, 48, 56}`, `accent_special {136, 62, 156}`, `accent_gold {166, 112, 12}`, `text_on_accent {250, 248, 244}`, `is_light = true`.
  - **`NES` / `Matrix` / `GameBoy` / `Amber`**: Preserved vibrant/retro identities with properly separated `text_primary` > `text_secondary` > `text_muted` luminance steps so text hierarchy remains crystal-clear even after monochrome mapping.
- **Automated Contrast Guard**: Unit tests verify WCAG relative luminance contrast ratio (`>= 4.5:1` for `text_primary` on `bg_panel`/`bg_selected`, `>= 3.0:1` for `text_secondary` on `bg_panel`) across ALL 7 themes!

---

### 5.3 `terminal-font-adapter` — Cross-Terminal Detection, `conhost` Restore & `retro font` (`TerminalFont.h/.cpp`, `TerminalDriver.h/.cpp`)

#### A. Host Terminal Detection & Font Probe API
```cpp
enum class TerminalHost : uint8_t {
    Unknown = 0,
    WindowsTerminal,
    VSCode,
    WindowsConhost,
    ITerm2,
    AppleTerminal,
    Kitty,
    Alacritty,
    WezTerm,
    Ghostty,
    GnomeTerminal,
    Konsole
};

struct TerminalFontReport {
    TerminalHost host = TerminalHost::Unknown;
    std::string host_name;                // e.g., "Windows Terminal", "VSCode Integrated Terminal", "Windows Console (conhost)"
    std::string active_conhost_font;      // Non-empty on Win32 conhost (from GetCurrentConsoleFontEx)
    int active_conhost_font_px = 0;       // Cell height in px on conhost
    bool supports_truecolor = true;
    bool supports_unicode_rounded = true; // Used by BorderStyle::Auto
    std::vector<std::string> installed_recommended_fonts; // Ranked subset found on this machine
    std::string best_recommended_font;    // Top installed pick (or fallback suggestion if none found)
    std::string wt_settings_path;         // Located Windows Terminal settings.json path (empty if not installed)
    bool wt_profile_installed = false;    // Whether "Retro Arcade" profile GUID is already present
};
```
- **Ranked Recommended Monospace / CJK-Aligned Font List**:
  1. `"Sarasa Term SC"` / `"Sarasa Mono SC"` (ideal 2:1 CJK/ASCII alignment + crisp box-drawing)
  2. `"Maple Mono NF CN"` / `"Maple Mono CN"` / `"Maple Mono"`
  3. `"Cascadia Mono"` / `"Cascadia Code"`
  4. `"JetBrains Mono"` / `"JetBrainsMono Nerd Font"`
  5. `"Fira Code"`
  6. `"SF Mono"` / `"Menlo"` (macOS)
  7. `"Consolas"` / `"DejaVu Sans Mono"` / `"Noto Sans Mono"` / `"Ubuntu Mono"`

#### B. Legacy `conhost.exe` Live Font Optimization & Guaranteed Restoration (`TerminalDriver`)
- Active **only** when `DetectTerminalHost() == TerminalHost::WindowsConhost` AND local config `conhost_auto_font != "0"` (default `"1"`).
- On `TerminalDriver::Init()`:
  1. Query `GetCurrentConsoleFontEx(hOut, FALSE, &orig_font_)` and record `has_saved_conhost_font_ = true`.
  2. Check if `orig_font_.FaceName` is empty / `"Terminal"` (legacy raster) / `"NSimSun"` / `"SimSun"` / `"新宋体"` / `"宋体"`, or `dwFontSize.Y < 16`.
  3. If suboptimal, iterate installed fonts in priority order (`Cascadia Mono` → `Sarasa Mono SC` → `JetBrains Mono` → `Consolas`) and apply `SetCurrentConsoleFontEx` with `dwFontSize.Y = 18` (or original height if `>= 18` and `<= 24`), `FontFamily = FF_DONTCARE`, `FontWeight = FW_NORMAL`.
  4. Verify via `GetCurrentConsoleFontEx` that the change succeeded; never fail `Init()` if font switch is rejected.
- On `TerminalDriver::Restore()` (including `ConsoleCtrlHandler` / destructor):
  - If `conhost_font_modified_ && has_saved_conhost_font_`, unconditionally call `SetCurrentConsoleFontEx(hOut, FALSE, &orig_font_)` and clear `conhost_font_modified_ = false`.

#### C. Safe Opt-In Windows Terminal Profile Installer (`retro font setup-wt [--dry-run]`)
- **Profile GUID (deterministic for idempotency)**: `"{72657472-6f61-7263-6164-6570-726f66696c65}"`.
- **Located paths (checked in order)**:
  1. `%LOCALAPPDATA%\Packages\Microsoft.WindowsTerminal_8wekyb3d8bbwe\LocalState\settings.json`
  2. `%LOCALAPPDATA%\Packages\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\LocalState\settings.json`
  3. `%LOCALAPPDATA%\Microsoft\Windows Terminal\settings.json`
- **Profile JSON payload** (fields strictly scoped to the new `"Retro Arcade"` profile):
  ```json
  {
    "guid": "{72657472-6f61-7263-6164-6570-726f66696c65}",
    "name": "Retro Arcade",
    "commandline": "\"<resolved-retro-exe-path>\"",
    "font": {
      "face": "<best_recommended_font>",
      "size": 13,
      "weight": "normal"
    },
    "lineHeight": 1.0,
    "antialiasingMode": "cleartype",
    "background": "#111521",
    "foreground": "#E4EAF6",
    "cursorShape": "bar",
    "padding": "6, 6, 6, 6",
    "suppressApplicationTitle": false
  }
  ```
- **JSONC-Safe Patching & Rollback Safety**:
  - Windows Terminal `settings.json` may contain `//` comments or trailing commas (JSONC). The patcher parses string/comment boundaries accurately to locate `"profiles"` → `"list": [ ... ]` (or handles legacy `"profiles": [ ... ]`), replacing an existing entry with our exact GUID or inserting cleanly before the closing `]` of `"list"` without corrupting comments or any other user settings!
  - **Mandatory safety steps**:
    1. Never touch `defaultProfile` or any other profile entry.
    2. Validate balanced braces/brackets on the resulting buffer before writing.
    3. Copy original `settings.json` to `settings.json.retro-bak-<YYYYMMDD-HHMMSS>` first; abort immediately if backup fails.
    4. Write to `settings.json.retro-tmp` and atomically replace `settings.json`.
    5. Print exact backup path and one-line rollback command.
  - `--dry-run` computes the exact patched result and prints a concise summary without writing any file.

#### D. Tailored Config Guides (`retro font guide [target]`) & Live Diagnostic (`retro font check`)
- `retro font check` prints (in UTF-8 ANSI) a structured report + live visual calibration strips:
  1. Host terminal, TrueColor status, resolved border style, installed recommended fonts & top pick.
  2. CJK 2:1 ruler (`|中文宽度对齐检测|` vs `|1234567890123456|`).
  3. Half-block `▀` seamless pixel strip (explaining that visible horizontal hairlines mean `lineHeight > 1.0`).
  4. Rounded box `╭───╮` & SGR `Bold` / `Dim` / `Underline` sample line.
  5. Actionable next step tailored to the detected host (`retro font setup-wt` for WT, `retro font guide vscode` for VSCode, etc.).
- `retro font guide [wt|vscode|macos|linux|conhost]` prints ready-to-paste config blocks using `report.best_recommended_font` (e.g., VSCode `terminal.integrated.fontFamily` + `lineHeight: 1.0` + `gpuAcceleration: "on"`, iTerm2/Kitty/Alacritty/WezTerm/Ghostty snippets).

---

### 5.4 `ui-kit-components` — Shared Visual Primitives & `FontCheckOverlay` (`src/ui/UiKit.h/.cpp`, `src/ui/FontCheckOverlay.h/.cpp`)

#### A. Shared Drawing Primitives (`UiKit`)
All boxes operate cleanly on **terminal character row/column coordinates** (avoiding half-block vertical misalignment!) while clearing underlying text and filling exact pixel backgrounds:
```cpp
namespace retro::ui {

struct BoxGlyphs {
    const char* tl; const char* tr;
    const char* bl; const char* br;
    const char* h;  const char* v;
    const char* ml; const char* mr; // T-junctions ├ ┤
    const char* arrow;              // "›" or ">"
    const char* dot;                // "·" or "-"
    const char* check;              // "✓" or "*"
};

BoxGlyphs GetBoxGlyphs(BorderStyle resolved);

// Draws filled card background + crisp 1-cell border + optional bold title pill on top edge
void DrawCard(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows,
              Pixel bg, Pixel border_col,
              const std::string& title = "", Pixel title_fg = colors::White,
              Pixel title_bg = colors::Black, bool title_pill = false);

// Draws horizontal rule inside a card (with optional ├ ... ┤ endcaps)
void DrawDivider(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                 Pixel border_col, Pixel bg, bool with_endcaps = true);

// Draws centered or left-aligned section header: "── SECTION ──────────"
void DrawSectionHeader(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                       const std::string& label, Pixel label_fg, Pixel rule_fg, Pixel bg);

// Draws compact badge "[ LABEL ]" or inverted pill " LABEL "
int DrawBadge(TerminalCanvas& canvas, int col, int term_row,
              const std::string& label, Pixel fg, Pixel bg, uint8_t style = StyleBold);

// Draws structured key-hint footer: highlighted keycaps + dimmed descriptions, auto-truncated cleanly
struct KeyHintItem {
    std::string key;
    std::string label;
};
void DrawKeyHintBar(TerminalCanvas& canvas, int col, int term_row, int max_cols,
                    const std::vector<KeyHintItem>& items, const UiTheme& theme, Pixel bg,
                    bool centered = true);

// Draws subtle vertical scrollbar track on the right edge of scrollable lists
void DrawScrollBar(TerminalCanvas& canvas, int col, int start_row, int visible_rows,
                   int scroll_offset, int total_items, const UiTheme& theme, Pixel bg);

} // namespace retro::ui
```

#### B. Interactive `FontCheckOverlay` (`src/ui/FontCheckOverlay.h/.cpp`)
- Opened from Settings (`Display & Typography` → `[ 字体与终端体检 / Font & Terminal Check ]`).
- Shows:
  - Detected host terminal (`host_name`), resolved border mode (`Rounded`/`Sharp`/`Ascii`), best detected font on system.
  - **Live CJK Alignment Ruler**: `│中文宽度对齐检测│` directly above `│1234567890123456│`.
  - **Live Half-Block Seam Strip**: 2 rows of seamless solid `▀` alternating accent blocks (lets user immediately verify `lineHeight: 1.0`).
  - **Live SGR & Box Sample**: `Bold` / `Regular` / `Dim` / `Underline` + `╭─╮│╰─╯` + 24-bit smooth gradient bar.
  - **Quick Action**: Press `[B]` inside the overlay to live-cycle `BorderStyle` (`Auto` / `Rounded` / `Sharp` / `Ascii`) and see immediate visual effect; press `[Esc]` / `[Enter]` to return to Settings. Also reminds the user of `retro font setup-wt` / `retro font guide`.

---

### 5.5 `lobby-and-overlays-redesign` — Lobby, Settings, Leaderboard & Manual Overhaul

1. **`AsciiLobby` (`src/lobby/AsciiLobby.cpp`)**:
   - **Background**: Uses `theme.bg_canvas` with softer, slower, low-glare ambient stars (disabled or ultra-subtle warm dots in `Paper` light mode so the background never looks dirty), framed by a single crisp outer rounded `UiKit` border instead of double thick pixel rectangles.
   - **Header & Title**:
     - Clean top status strip: Left shows bold player badge + coin count (`accent_gold`); Right shows active theme pill, audio indicator, and cloud sync status pill.
     - Wide-screen `RETRO ARCADE` banner upgraded to crisp Unicode half/full-block art (`█▀█ █▀▀ ▀█▀ ...`, with clean ASCII fallback when `BorderStyle::Ascii` is active), colored with `theme.banner_rows[0..4]` soft vertical gradient; compact mode renders a crisp centered bold title with subtle horizontal rules.
     - Subtitle rendered in `theme.text_secondary` (`StyleDim` in normal mode, `theme.accent_gold` + `StyleBold` in Daily Challenge mode).
   - **Left Pane — Cartridge Cards**:
     - Rounded `UiKit` container with subtle header; each of the 4 cartridges rendered as an elevated card (`bg_selected` + colored accent bar + `StyleBold` title on selected; `bg_card` + `text_secondary` on unselected).
     - Replaces frantic blinking `>>` with a clean steady accent indicator (`›` / `>`) and gentle subtle pulse on the CTA badge only.
     - Secondary stats line (`HI / PLAYS / COINS`) uses `text_secondary` / `text_muted` so titles stand out cleanly.
   - **Right Pane — Live Preview Panel**:
     - Pixel sprite viewport framed cleanly inside the card (preserving all 4 animated mini-sprites!); info block structured with clear 3-tier typography: Bold game title → Secondary subtitle → subtle horizontal divider → Gold PB/Daily stats → Color-coded Cloud/Ghost status pill → Dimmed controls hint → Clean bold `[ ENTER ] PLAY` CTA pill.
   - **Footer Bar**:
     - Decluttered using `ui::DrawKeyHintBar` (bold keycaps + dimmed concise labels, responsive priority dropping secondary shortcuts gracefully on narrow `< 78 col` viewports instead of hard mid-word truncation).
2. **`SettingsOverlay` (`src/ui/SettingsOverlay.cpp`)**:
   - **Grouped Visual Sections** (rendering non-focusable `DrawSectionHeader` rows while preserving contiguous `SettingsOverlay::Row` indices for arrow navigation and all existing unit tests!):
     1. **账户与云同步 (`Account & Cloud`)**: `RowNickname`, `RowSyncCode`, `RowCloudEndpoint`, `RowSyncNow`
     2. **外观与排版 (`Display & Typography`)**: `RowLang`, `RowTheme` (7 themes), `RowBorderStyle` (**NEW**), `RowAudio`, `RowScanlines`, `RowFontCheck` (**NEW**, opens `FontCheckOverlay`), `RowFreeGhost`
     3. **玩法调优 (`Gameplay Tuning`)**: `RowDinoSpeed`, `RowDinoAccel`, `RowDinoMapSize`, `RowSnakeSpeed`, `RowSnakeAccel`, `RowTetrisSpeed`, `RowTetrisAccel`, `RowResetTuning`
     4. **自定义按键 (`Key Bindings`)**: All `ActionId` entries + Reset Key Bindings
   - **Visual Polish**: Rounded `UiKit` modal frame, vertical `DrawScrollBar`, subtle divider above bottom context hint & footer, high-contrast inline text edit box (`bg_editing` + bold value + crisp cursor), and bold `[SAVE / SYNC]` action badges.
3. **`LeaderboardCenter` (`src/ui/LeaderboardCenter.cpp`)**:
   - Rounded `UiKit` full-screen container with bold title & week countdown pill.
   - Active tab rendered as a crisp inverted/underlined pill (`StyleBold | StyleUnderline`), inactive tabs in `text_secondary`.
   - Table headers in `StyleBold` with a thin horizontal divider underneath; subtle zebra row shading (`bg_panel` vs `bg_card`), highlighted "my row" (`bg_selected` + `accent_gold` bold), and clean matrix alignment with `*` standard-config badge in `[6] My Data`.
4. **`ManualOverlay` (`src/ui/ManualOverlay.cpp`)**:
   - Rounded `UiKit` modal with bold section dividers (`当前玩法操作` / `全局快捷键` / `进阶小技巧`), highlighted keycap tokens `[SPACE]` in `accent_primary` bold, body copy in `text_primary`/`text_secondary`, and right-edge scrollbar.

---

### 5.6 `ingame-hud-polish` — Unified 4-Game HUD & Modal Refresh

> **Strict Invariant**: Zero modifications to physics constants, hitboxes, spawn RNG, collision math, scoring formulas, Daily Seed determinism, Ghost recording/playback, or core pixel sprites.

- **Common Modal Upgrade**: Replace raw `FillRect` + `DrawRect` Pause / GameOver / StageClear popups in `DinoGame`, `SnakeGame`, `TetrisGame`, and `MarioGame` with `ui::DrawCard` using `UiTheme` tokens (`border_focus` for Pause, `accent_danger` for GameOver, `accent_gold` for StageClear), Bold titles, clean dividers, structured score/record badges, and readable `.rghost` export path display.
- **Per-Game HUD Refinements**:
  - **DinoGame**: Outer viewport backdrop uses `theme.bg_canvas`; arena frame uses crisp rounded/sharp border or soft accent frame; HUD top bar uses Bold score (`accent_gold` on milestone) + secondary speed/mode badges; fixes contrast when `Paper` theme is active.
  - **SnakeGame**: Outer backdrop uses `theme.bg_canvas`; crisp HUD header with Bold score, golden apple progress bar via `ui::DrawProgressBar`, and clean Pause/GameOver modals.
  - **TetrisGame**: Fixes low-contrast `colors::DarkGray` (`{40,40,40}` on black!) in the left controls panel by switching to `theme.text_secondary` / `theme.text_muted` with bold keycaps; upgrades `HOLD`, `NEXT`, and `SCORE/HIGH/LEVEL/LINES/COINS` panels to `UiTheme` typography; refines `TETRIS! +800` splash & Pause/GameOver modals.
  - **MarioGame**: Adds a subtle translucent/tinted top HUD bar strip (`2` terminal rows at top) so white/gold HUD text & controls remain 100% legible against bright blue sky and white scrolling clouds; upgrades Dead & StageClear modals with `UiKit` rounded cards and Bold badges.

---

## 6. Code Style & Reference Snippet

Follow existing repository C++17 conventions (PascalCase functions/types, snake_case locals, trailing `_` members, `namespace retro`, header-only lightweight structs where appropriate, zero RTTI/exceptions on hot paths). Example of clean `UiKit` + `UiTheme` + SGR usage:

```cpp
const UiTheme& theme = GetUiTheme(canvas.GetPalette());
ui::DrawCard(canvas, ox, top_row, ow, oh_rows,
             theme.bg_panel, theme.border_focus,
             Tr(TextId::SettingsTitle), theme.text_primary, theme.bg_panel, false);

ui::DrawSectionHeader(canvas, ox + 2, cur_row, ow - 4,
                      Tr(TextId::SettingsSectionDisplay),
                      theme.accent_primary, theme.border_subtle, theme.bg_panel);

canvas.DrawTextRow(ox + 3, row, prefix + label,
                   selected ? theme.text_primary : theme.text_secondary,
                   row_bg, false,
                   selected ? StyleBold : StyleNone);
```

---

## 7. Testing Strategy

All automated tests run offline via `.\retro.exe --test-all` (exit code 0 = 100% pass). New dedicated `v1.4.0` self-test functions added to `src/main.cpp`:

1. **`RunTypographyAndThemeSelfTest()`**:
   - Verifies `TextGlyph` style equality, SGR sequence emission (`\033[1m`, `\033[2m`, `\033[4m`), and mandatory `\033[0m` reset when transitioning from styled text back to `▀` half-block pixels (zero style bleed).
   - Verifies all 7 `PaletteTheme` enum values: round-trip `PaletteToString`/`PaletteFromString`, alias parsing, 7-step `NextPalette` wrap-around, fresh DB default == `Midnight`, preserved explicit legacy `"nes"`/`"matrix"` preferences.
   - Verifies **WCAG contrast ratio** (`>= 4.5:1` for `text_primary` on `bg_panel` & `bg_selected`, `>= 3.0:1` for `text_secondary` on `bg_panel`) across all 7 `UiTheme` presets (including `Paper` light mode and post-`ApplyPalette` luminance check for `Matrix`/`GameBoy`/`Amber`).
   - Verifies `BorderStyle` (`Auto`/`Rounded`/`Sharp`/`Ascii`) resolution and `UiKit` card/modal/divider/hint-bar rendering on wide (`120×80`), standard (`80×44`), and ultra-narrow (`50×24`) viewports without out-of-bounds writes or split CJK glyphs.
2. **`RunTerminalFontAdapterSelfTest()`**:
   - Verifies host detection logic with controlled mock env inputs (`WT_SESSION`, `TERM_PROGRAM=vscode`, `KITTY_WINDOW_ID`, `ALACRITTY_WINDOW_ID`, `iTerm.app`, `conhost`).
   - Verifies Windows Terminal `settings.json` JSONC patcher against temporary test fixtures:
     - Standard JSON with `"profiles": { "list": [...] }`
     - JSONC containing `//` comments and trailing commas
     - Idempotent re-run (updating existing `"Retro Arcade"` GUID without duplicating)
     - Non-modification of `defaultProfile` and all other profiles
     - Mandatory `.retro-bak-*` backup creation and `--dry-run` zero-write guarantee.
   - Verifies `FontCheckOverlay` open, `[B]` border style live cycle, multi-viewport render (`120×80`, `80×44`, `54×24`), and `Escape` close.
3. **Updated Existing Regression Suites**:
   - Update `RunLobbySelfTest()` to validate the 7-theme cycle and confirm `AsciiLobby` renders cleanly across all 7 themes + wide/narrow viewports.
   - Keep `RunOverlaysSelfTest()`, `RunLeaderboardCenterAndSettingsAccountSelfTest()`, `RunDailyDeterminismAndGhostGamesSelfTest()`, `RunGamesSelfTest()`, `RunV120TuningAndFixesSelfTest()`, and `RunCloudSelfTest("")` 100% green (confirming zero gameplay/physics/account/cloud regressions!).

---

## 8. Boundaries

- **Always do**:
  - Keep 60 FPS main loop 100% non-blocking; zero SQLite or filesystem font scans inside `Render()`.
  - Restore legacy `conhost` console font unconditionally on `TerminalDriver::Restore()` and Ctrl+C handler.
  - Back up Windows Terminal `settings.json` before any opt-in write and validate output JSON structure before atomic rename.
  - Run `cmd /c build.bat` (zero warnings/errors, static zero-DLL binary) and `.\retro.exe --test-all` (100% pass).
  - Execute the mandatory 5-dimension **Auto Code Review Gate** (`GEMINI.md` §7.2) after implementation and fix all Critical/Required findings before reporting done.
- **Ask first**:
  - Any modification to `cloud/schema.sql`, `cloud/src/index.ts`, or local SQLite table schemas (none are expected for `v1.4.0`).
  - Adding any third-party library or external runtime dependency.
  - Executing `git commit`, `git tag`, or `git push`.
- **Never do**:
  - Silently modify user's Windows Terminal `settings.json`, VSCode `settings.json`, or macOS/Linux terminal config files on normal `retro` launch.
  - Alter `defaultProfile` in Windows Terminal.
  - Auto-download or install fonts from the internet.
  - Modify game physics, hitboxes, RNG sequences, Daily Seed determinism, or `BossScreen` stealth visuals.
  - Auto-commit or push without explicit user instruction (`GEMINI.md` §8.1).

---

## 9. Success Criteria

1. `TerminalCanvas` renders Bold / Dim / Underline text cleanly with verified zero style bleed into `▀` pixels and clean `Rounded` / `Sharp` / `Ascii` border rendering.
2. All 7 themes (`Midnight`, `Warm`, `Paper`, `NES`, `Matrix`, `GameBoy`, `Amber`) pass automated WCAG contrast assertions and look comfortable & legible across Lobby, Settings, LeaderboardCenter, Manual, and all 4 games.
3. New installs and unconfigured existing databases launch into **Soft Midnight** by default; users who explicitly selected a previous theme keep their saved theme.
4. `retro font check`, `retro font setup-wt [--dry-run]`, `retro font guide`, and Settings → Font Check overlay work across Windows Terminal, VSCode, legacy `conhost` (with verified exit restore), and Linux/macOS targets without silently touching user configs.
5. `SettingsOverlay` displays clean visual section headers (Account / Display & Typography / Gameplay Tuning / Key Bindings) and scrollbar without breaking keyboard navigation or existing row assertions.
6. All 4 games keep 100% identical gameplay/Daily determinism while displaying unified `UiKit` HUDs and modals (including fixed readable Tetris side controls and high-contrast Mario HUD bar).
7. `cmd /c build.bat` produces a zero-DLL standalone `retro.exe` cleanly, and `.\retro.exe --test-all` passes 100% of assertions.

---

## 10. Out of Scope (Deferred)

- **Automatic online font installer** (`auto-font-downloader`): Deferred to preserve offline-first simplicity and avoid OS privilege/registry mutations.
- **Gameplay / physics / sprite reworks** (`gameplay-physics-rework`): Deferred to keep `v1.4.0` focused purely on typography, terminal font environment, and UI visual comfort.
- **BossScreen visual redesign** (`boss-screen-theming`): Permanently excluded; plain compiler logs are essential to Boss Key stealth.
- **User-defined external theme JSON files** (`custom-user-theme-json`): Deferred to `v1.5+` if community theme sharing is requested.
- **Sixel / Kitty graphics protocol or native GUI wrapper** (`gui-or-graphics-protocol`): Excluded to maintain universal terminal portability.

---

## 11. Open Questions for Review

1. **Windows Terminal `setup-wt` scope**: Should `retro font setup-wt` solely create/update the dedicated `"Retro Arcade"` profile (leaving user's default PowerShell profile untouched, as drafted above), and is `font.size = 13`, `lineHeight = 1.0` a comfortable baseline?
2. **`conhost` live font switching**: On legacy Windows Console (`conhost.exe`), switching to an installed TrueType monospace font (`18px`) on startup and restoring on exit is enabled by default (toggleable via `conhost_auto_font` config). Confirm you want this automatic on legacy `conhost` while keeping Windows Terminal / VSCode / Linux / macOS strictly opt-in.
3. **Theme naming & order**: Are the 7 theme names and `T`-key cycle order — `Soft Midnight` (default) → `Warm Retro` → `Soft Paper` → `NES TrueColor` → `Matrix Green` → `GameBoy DMG` → `Amber CRT` — what you want?
