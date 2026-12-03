# Spec: Terminal Retro Arcade — v1.0.2

> **Version**: `v1.0.2`  
> **Working Branch**: `version_1.0.2`  
> **Status**: Implemented & Verified (`build.bat` + `retro.exe --test-all` 100% PASS)  
> **Capability Map**: [spec/capability-map.md](capability-map.md)

---

## 1. Objective

Upgrade **Terminal Retro Arcade** from a single-language, silent, fixed-key v1.0.1 demo into a polished, internationalized, customizable, and tactile terminal arcade platform while preserving its **zero external runtime dependency, single static binary, 60 FPS native terminal** architecture.

### Core User Goals
1. **Native Chinese & English Experience**: Auto-detect system language on first launch (Chinese on ZH locales, English otherwise) and allow instant EN/ZH switching without mojibake or column drift.
2. **Full Player Customization**: Provide a dedicated in-app Settings Overlay where players can rebind controls, switch language, toggle 8-bit SFX, toggle CRT scanlines, and switch retro palettes — all persisted locally in SQLite.
3. **Always-Available Dynamic Controls Manual**: Press `H` (or `?`) anywhere (Lobby or any of the 4 games) to inspect a clear, bilingual, dynamically bound controls guide while automatically pausing active gameplay.
4. **Tactile Arcade Game Juice**: Add synthesized zero-dependency 8-bit sound effects (`RetroAudio`), subtle canvas screen shake, and optional CRT scanlines.
5. **Terminal Geek Utility**: Add a global Boss Key (`Tab` by default) to instantly disguise the terminal as a realistic build log and pause gameplay/audio, restoring seamlessly on a second press.

---

## 2. Tech Stack

- **Language**: C++17 (GCC MinGW-w64 / Clang / MSVC compatible)
- **Storage**: Embedded SQLite3 (`src/db/sqlite3.c/.h`, WAL mode, `local_inventory` KV table)
- **OS APIs**:
  - Windows: `kernel32`, `user32`, `shell32`, `winmm` (`timeBeginPeriod` + `waveOut*` PCM audio), `winhttp`
  - Linux / macOS: POSIX `termios`, `ioctl`, `pthread`, `dl` (audio falls back silently without breaking build)
- **External Dependencies**: **None** (no SDL, no OpenAL, no JSON/i18n libraries, no external `.wav` or `.json` runtime files)

---

## 3. Commands

```powershell
# Windows Static Build (zero DLL deps -> build/retro.exe & retro.exe)
cmd /c build.bat

# Cross-Platform CMake Build
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Full Offline Automated Self-Test Suite
.\retro.exe --test-all

# Targeted Self-Tests
.\retro.exe --test-db
.\retro.exe --test-games
.\retro.exe --test-lobby
.\retro.exe --test-cloud
.\retro.exe --test-render 60 120 80

# Interactive Launch & Config Inspection
.\retro.exe
.\retro.exe config show
.\retro.exe config set-lang zh
.\retro.exe config set-lang en
.\retro.exe config set-lang auto
```

---

## 4. Project Structure

```text
spec/
├── capability-map.md              # v1.0.2 module boundaries & build order
└── SPEC-v1.0.2.md                 # This specification
src/
├── engine/
│   ├── Color.h                    # Pixel, palettes, CRT scanline helper
│   ├── TerminalDriver.h/.cpp      # Full KeyCode enum, raw input, IsKeyDown, locale helpers
│   ├── TerminalCanvas.h/.cpp      # Half-block delta buffer + UTF-8 CJK text grid + shake/scanlines
│   ├── I18n.h/.cpp                # [NEW] EN/ZH static dictionary + OS locale detection
│   ├── RetroAudio.h/.cpp          # [NEW] Zero-dependency 8-bit waveform PCM synthesizer
│   └── KeyBindings.h/.cpp         # [NEW] Logical ActionId map, rebind/conflict logic, SQLite persistence
├── ui/
│   ├── SettingsOverlay.h/.cpp     # [NEW] Interactive settings & key-rebinding overlay
│   ├── ManualOverlay.h/.cpp       # [NEW] Dynamic bilingual controls manual overlay
│   └── BossScreen.h/.cpp          # [NEW] Fake build-log boss key disguise screen
├── lobby/
│   └── AsciiLobby.h/.cpp          # Bilingual lobby, Settings [O] & Manual [H] entry points
├── games/
│   ├── IGame.h                    # Pause query/toggle hook (optional) + action routing
│   ├── dino/DinoGame.h/.cpp       # Bilingual HUD, KeyBindings, Audio & Shake triggers
│   ├── snake/SnakeGame.h/.cpp     # Bilingual HUD, KeyBindings, Audio & Shake triggers
│   ├── tetris/TetrisGame.h/.cpp   # Bilingual HUD, KeyBindings, Audio & Shake triggers
│   └── mario/MarioGame.h/.cpp     # Bilingual HUD, KeyBindings, Audio & Shake triggers
└── main.cpp                       # Host loop integrating Boss Key, Manual, Settings, Audio, CLI & self-tests
```

---

## 5. Module Specifications & Acceptance Criteria

### 5.1 `canvas-utf8` — UTF-8 Double-Width Text & Visual Juice Primitives

- **Text Layer Upgrade**:
  - Replace `TextGlyph::ch` (`char`) with fixed-size UTF-8 sequence storage `char utf8[5]` (`\0`-terminated) and `uint8_t width` (`0` = trailing half of a wide glyph, `1` = ASCII/narrow glyph, `2` = leading half of a CJK wide glyph).
  - When writing a wide glyph at column `c`:
    - If `c + 1 >= width_` (cannot fit 2 columns on right edge), do not emit partial glyph.
    - Occupy `c` with `width = 2` and `c + 1` with `width = 0` (same `fg`/`bg`/`transparent`).
    - If overwriting either half of an existing wide glyph, clear/invalidate the paired sibling cell so no half-character artifact can ever survive a delta diff.
  - Provide public helpers on `TerminalCanvas` (or free functions in `retro`):
    - `int DisplayWidthUtf8(const std::string& text)` — counts CJK/fullwidth codepoints as 2 columns, ASCII as 1.
    - `std::string TruncateUtf8Cols(const std::string& text, int max_cols)` — truncates safely on UTF-8 codepoint boundaries within `max_cols`, appending `...` when truncated.
- **Screen Shake & CRT Scanlines**:
  - `TriggerShake(int intensity_px, float duration_sec)` + `UpdateEffects(float dt)` applies bounded integer pixel offset `(shake_x_, shake_y_)` during `Present()` sampling without altering game coordinates.
  - `SetScanlines(bool enabled)` / `IsScanlinesEnabled() const`: when enabled, `Present()` dims odd physical pixel rows (`y_bottom`) by `~16%` (`* 84 / 100`) to create subtle CRT scanline texture.
- **Acceptance Criteria**:
  1. Rendering mixed ASCII + Chinese strings (e.g., `"玩家: 极客  得分: 1200"`) aligns columns cleanly and never splits UTF-8 byte sequences.
  2. Overwriting a wide glyph at `c` or `c + 1` with ASCII leaves zero ghost/orphan cells in delta diff.
  3. `DisplayWidthUtf8("中A文")` returns `5`; `TruncateUtf8Cols("超级马里奥关卡", 7)` returns valid UTF-8 with display width `<= 7`.

### 5.2 `i18n-system` — System-Default Bilingual Localization

- **Language Mode**:
  - `enum class Language { En, Zh };`
  - `enum class LangPreference { Auto, En, Zh };` stored in SQLite `local_inventory["lang"]` (`"auto"` / `"en"` / `"zh"`). Default on fresh DB: `"auto"`.
  - OS auto-detection:
    - Windows: `GetUserDefaultUILanguage()` primary language ID == `LANG_CHINESE` (`0x04`) → `Zh`, otherwise `En`.
    - POSIX: inspect `LC_ALL` → `LC_MESSAGES` → `LANG`; if starts with `"zh"` (case-insensitive) → `Zh`, otherwise `En`.
- **Dictionary & Coverage**:
  - Compile-time flat `enum class TextId` lookup (`I18n::Tr(TextId)`), zero heap allocations for static strings, zero external files.
  - Covers: Lobby UI (header, cartridge titles/subtitles, footer, toasts, leaderboard overlay), Settings Overlay, Manual Overlay, Boss Key hint, Game HUDs / Pause / Game Over / Stage Clear banners, and key CLI messages.
  - Top 5-row ASCII Art title (`RETRO ARCADE`) stays ASCII art for visual fidelity; subtitle switches between EN and ZH.
- **Controls & CLI**:
  - In-app toggle via Settings Overlay OR dedicated quick-switch key (default `G`, remappable).
  - CLI: `retro config set-lang <auto|zh|en>` and `retro config show` displays current preference & resolved language.
- **Acceptance Criteria**:
  1. Fresh database resolves `LangPreference::Auto` according to OS locale.
  2. Switching language updates Lobby, active overlays, and games on the very next frame and persists across restarts.
  3. Zero untranslated placeholder keys or garbled UTF-8 appear in either language.

### 5.3 `juice-audio` — Zero-Dependency 8-Bit Chiptune Synthesizer

- **Architecture**:
  - Singleton `RetroAudio::Instance()` with `Init()`, `Shutdown()`, `Play(SfxId)`, `SetMuted(bool)`, `IsMuted() const`.
  - Pre-synthesizes short 16-bit mono 22050 Hz PCM buffers in memory at `Init()` (total RAM < 128 KB) using pure C++ square wave, triangle wave, and LFSR noise generators — zero `.wav` files.
  - Windows playback via `winmm` `waveOutOpen` / `waveOutWrite` using a tiny non-blocking lock-free/mutex ring of wave headers (supports overlapping polyphony up to 4 voices; never blocks 60 FPS loop).
  - Headless / test mode (`!TerminalDriver::Instance().IsInitialized()`) and POSIX gracefully no-op playback while keeping state (`IsMuted`) fully testable.
- **SFX Set (`SfxId`)**:
  - `MenuMove`, `MenuSelect`, `Jump`, `Coin`, `Stomp`, `BrickBump`, `LineClear`, `TetrisClear`, `HardDrop`, `Rotate`, `EatFood`, `GoldenApple`, `PowerToast`, `GameOver`, `StageClear`.
- **Persistence & Hotkey**:
  - Persisted in `local_inventory["audio_muted"]` (`"0"` / `"1"`).
  - Quick mute key (default `M`, remappable) works globally in Lobby and all games.
- **Acceptance Criteria**:
  1. Builds cleanly with existing `build.bat` (`-lwinmm` already linked) and adds zero external DLLs or asset files.
  2. Calling `Play()` in rapid succession never blocks main loop (> 1ms) or crashes during `Shutdown()`.
  3. Muting via `M` or Settings silences playback immediately and persists across restarts.

### 5.4 `settings-keybind` — Custom Keybindings & Unified Settings Overlay

- **Full `KeyCode` Support**:
  - Expand `KeyCode` in `TerminalDriver.h` to cover `KeyA`–`KeyZ`, `Key0`–`Key9`, `Up`/`Down`/`Left`/`Right`, `Space`, `Enter`, `Escape`, `Tab`, `Backspace`, `Question` (`?`), `F1`–`F4`.
  - Provide `KeyCodeToLabel(KeyCode)` (e.g., `"SPACE"`, `"TAB"`, `"W"`, `"LEFT"`) and serialization helpers (`KeyCodeToToken` / `KeyCodeFromToken`).
- **Logical Actions (`ActionId`)**:
  - **Gameplay Actions** (Arrow keys `↑↓←→` always remain active secondary navigation/direction keys so players never lose control):
    - `MoveUp` (default `W`)
    - `MoveDown` (default `S`)
    - `MoveLeft` (default `A`)
    - `MoveRight` (default `D`)
    - `ActionPrimary` — Jump / Hard Drop (default `Space`)
    - `ActionSecondary` — Rotate CCW / Sprint (default `Z`)
    - `ActionHold` — Hold / Alt Sprint (default `C`)
    - `Pause` (default `P`)
    - `Restart` (default `R`)
  - **System Shortcuts**:
    - `ToggleTheme` (default `T`)
    - `ToggleMute` (default `M`)
    - `ToggleLang` (default `G`)
    - `OpenManual` (default `H`)
    - `OpenSettings` (default `O`)
    - `BossKey` (default `Tab`)
  - **Reserved Unbindable Safety Keys**: `Escape` (Back/Quit), `Enter` (Confirm), and Arrow keys (`↑↓←→`) are reserved for safe navigation and cannot be trapped by accidental rebinding.
- **Conflict Resolution & Persistence**:
  - Rebinding an action to a key already bound to another action automatically **swaps** the two bindings (or rejects reserved keys with a clear bilingual toast), preventing duplicate broken bindings.
  - Stored in SQLite `local_inventory` under keys `bind.<action_name>`.
  - Includes one-click **"Reset Defaults / 恢复默认按键"** inside Settings Overlay.
- **Settings Overlay UI (`SettingsOverlay`)**:
  - Accessible from Lobby (and from any game via `OpenSettings`, automatically pausing gameplay while open).
  - Two clean sections navigable with `↑`/`↓` (`W`/`S`) and `Enter`/`←`/`→`:
    1. **Preferences**: Language (`AUTO / 中文 / EN`), Retro Theme (`NES / Matrix / GameBoy / Amber`), Sound SFX (`ON / OFF`), CRT Scanlines (`ON / OFF`).
    2. **Key Bindings**: List of all customizable actions; press `Enter` to enter `"PRESS NEW KEY... (ESC CANCEL)"` capture mode, press any valid key to apply & save immediately; plus `[RESET DEFAULTS]` button.
- **Acceptance Criteria**:
  1. Rebinding e.g. `ActionPrimary` from `Space` to `K` immediately allows jumping in Dino/Mario and hard-dropping in Tetris using `K` (both `PollKey` and `IsKeyDown`).
  2. Rebinding persists in SQLite and reloads identically on next launch.
  3. Binding conflict triggers deterministic swap without creating duplicate bindings; `ResetToDefaults()` restores all defaults cleanly.

### 5.5 `key-manual` — Global Dynamic Controls Manual Overlay

- **Behavior**:
  - Press `OpenManual` (default `H`, plus `?` always accepted as alias) in Lobby or any of the 4 games to toggle `ManualOverlay`.
  - Opening inside a game freezes gameplay (`Update` paused) without losing state; closing (`H` / `Esc` / `Enter`) resumes smoothly.
- **Content (100% Dynamic & Bilingual)**:
  - Dynamically queries `KeyBindings::Instance().GetKeyLabel(ActionId)` so every displayed key matches the player's actual custom bindings.
  - Context-aware:
    - In Lobby: shows Lobby Navigation + Global Shortcuts + Overview of all 4 games.
    - In a Game (Dino / Snake / Tetris / Mario): highlights that game's specific controls & pro tips (e.g., Mario variable jump & sprint, Tetris SRS wall-kick & Hold, Dino air-plunge) plus Global Shortcuts (`Theme`, `Mute`, `Settings`, `Boss Key`, `Lang`).
  - Narrow-terminal friendly (scrolls with `↑`/`↓` if terminal height is compact).
- **Acceptance Criteria**:
  1. Mario and all other games now have complete in-game controls documentation accessible with 1 keypress.
  2. After rebinding a key in Settings, opening the Manual immediately reflects the newly bound key label.

### 5.6 `boss-key` — Global Boss Key Disguise Screen

- **Behavior**:
  - Press `BossKey` (default `Tab`) anywhere in Lobby or gameplay to toggle `BossScreen`.
  - On activation:
    - Immediately pauses game physics/timers and silences any active audio;
    - Renders a realistic, monochrome/subdued terminal build log (`[ 64%] Building CXX object CMakeFiles/core.dir/net_worker.cpp.o`, incremental progress bar, subtle scrolling lines) using native terminal text so it blends seamlessly with PowerShell / Windows Terminal / Bash.
    - Displays zero game-related text or hints on screen (pure stealth).
  - Pressing `BossKey` again (or `Esc` twice? No — only `BossKey` toggles back so random glances/Esc don't accidentally reveal the game; `Ctrl+C` still exits cleanly via `TerminalDriver` signal handler) immediately restores the game/lobby screen cleanly.
- **Acceptance Criteria**:
  1. While Boss Screen is active, game score/timer/physics do not advance (`dt` frozen).
  2. Toggling Boss Screen off calls `ForceRedraw()` and restores the exact prior visual frame with zero artifacts.

---

## 6. Code Style & Architectural Conventions

- **Namespace**: `namespace retro { ... }`
- **Naming**: `PascalCase` for types/methods, `snake_case_` with trailing underscore for member variables, `kPascalCase` for constants.
- **Example Pattern (Action-Driven Input)**:
  ```cpp
  const auto& kb = KeyBindings::Instance();
  if (kb.Matches(key, ActionId::ActionPrimary)) {
      Jump();
      RetroAudio::Instance().Play(SfxId::Jump);
  }
  ```
- **Host-Layer Composition**: `BossScreen`, `ManualOverlay`, and `SettingsOverlay` live at the host level (`RunGameSession` / `RunAsciiLobby` in `src/main.cpp`), so every game inherits them automatically without duplicating overlay state in 4 game classes.

---

## 7. Testing Strategy

All new modules must be covered by automated headless assertions integrated into `.\retro.exe --test-all`:
1. **`--test-utf8` (or within `--test-all`)**: CJK display width, safe UTF-8 truncation, `TerminalCanvas` wide-glyph write + overwrite sibling invalidation + zero crash on right-edge boundary, CRT scanline brightness transform, shake offset clamping.
2. **`--test-i18n`**: Auto-locale resolution, EN/ZH toggle persistence in SQLite, non-empty verification for every `TextId` in both languages.
3. **`--test-settings`**: Key rebinding, conflict auto-swap, reserved-key rejection, `ResetToDefaults()`, SQLite round-trip reload, dynamic label reflection in `ManualOverlay`.
4. **`--test-juice`**: `RetroAudio` headless init/play/mute/shutdown safety; `BossScreen` active state freezes game update loop.
5. **Regression Gate**: All existing 54 assertions across `LocalDatabase`, `Dino`, `Snake`, `Tetris`, `Mario`, `AsciiLobby`, and `CloudSyncWorker` must remain 100% green.

---

## 8. Boundaries

- **Always**:
  - Work strictly on branch `version_1.0.2`.
  - Run `cmd /c build.bat` and `.\retro.exe --test-all` before every commit.
  - Auto-commit locally upon completing each verified milestone (`ANTIGRAVITY.md` rule).
  - Keep binary zero-dependency static (`retro.exe` must not require external DLLs or asset files).
- **Ask First**:
  - Any `git push` to remote (strictly forbidden without explicit user instruction).
  - Breaking changes to SQLite existing table schemas (`users`, `leaderboards`, `sync_queue`) or Cloudflare D1 API contract.
  - Adding third-party libraries.
- **Never**:
  - Remove or weaken existing self-test assertions to pass a check.
  - Allow custom keybindings to trap `Esc`, `Enter`, or Arrow keys in menus.

---

## 9. Success Criteria (Definition of Done for v1.0.2)

- [ ] `cmd /c build.bat` compiles with zero errors and produces standalone static `retro.exe`.
- [ ] `.\retro.exe --test-all` passes 100% (all existing + new v1.0.2 tests).
- [ ] On Chinese OS locale, fresh launch defaults to Chinese; on English OS locale, defaults to English; switching language in Settings or via hotkey updates all screens instantaneously with zero garbled text or alignment drift.
- [ ] Player can open Settings (`O`), rebind gameplay/system keys, toggle audio/CRT/theme/language, restart `retro.exe`, and verify all preferences persist.
- [ ] Pressing `H` / `?` in Lobby or any of the 4 games opens the bilingual dynamic Controls Manual and pauses gameplay cleanly.
- [ ] 8-bit synthesized SFX plays cleanly on Windows (with `M` mute toggle) and degrades silently on POSIX; screen shake & CRT scanlines operate smoothly at 60 FPS.
- [ ] Pressing Boss Key (`Tab`) anywhere disguises the terminal as a build log and freezes gameplay; pressing again restores seamlessly.

---

## 10. Out of Scope (Deferred to v1.1 / v2.0)

- **Gameplay Depth Upgrades (`v1.1`)**: Tetris Combo/B2B/T-Spin/40L Sprint, Dino near-miss/weather/shield, Snake boost/power-fruits/portals, Mario power-ups/multi-levels/custom ASCII maps.
- **Meta Economy (`v1.1`)**: Arcade coin shop for unlockable themes/skins, achievement badge wall, inline lobby nickname editor, cloud Top 10 tab inside Lobby.
- **Flagship Innovations (`v2.0`)**: Cartridge Glitch Mashup mode, Daily Seed runs + cloud daily leaderboard, Ghost replay racing, 5th shooting game cartridge.
- **Background Music (BGM)**: Only concise retro SFX in v1.0.2; optional chiptune BGM sequencer deferred to keep audio minimal and non-intrusive.

---

## 11. Open Questions (For Final Sign-Off)

1. **Keybinding Granularity**: Do you prefer the proposed **unified arcade layout** (shared `Up/Down/Left/Right` + `Primary/Secondary/Hold/Pause/Restart` + system hotkeys — 15 clean slots, simple and zero confusion) or **per-game independent bindings** (separate bind pages for Dino, Snake, Tetris, Mario — more flexible, ~30 slots)?
2. **Boss Key Disguise Style**: Is the **CMake / C++ release build log** disguise good, or do you prefer `git log` / `htop` system monitor / switchable styles?
3. **Default Hotkeys**: Are `O` (Settings), `H`/`?` (Controls Manual), `G` (Quick Language Switch), `M` (Mute), `Tab` (Boss Key), `T` (Theme) comfortable for you?
