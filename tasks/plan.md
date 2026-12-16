# Implementation Plan: Terminal Retro Arcade — v1.0.2

Source spec: [spec/SPEC-v1.0.2.md](../spec/SPEC-v1.0.2.md)  
Capability map: [spec/capability-map.md](../spec/capability-map.md)

## Overview

Implement six verified v1.0.2 capabilities on branch `version_1.0.2` in thin vertical slices: UTF-8 CJK canvas rendering with screen shake & CRT scanlines, OS-default EN/ZH localization, zero-dependency WinMM 8-bit synthesized SFX, full-keyboard custom keybindings & unified Settings Overlay, dynamic bilingual Controls Manual Overlay, and stealth Boss Key screen. Every slice builds cleanly with `build.bat`, passes `retro.exe --test-all`, and is committed locally without pushing to remote.

## Architecture Decisions

1. **Double-Width CJK Delta Safety**: Store UTF-8 sequences (`char utf8[5]`) + `uint8_t width` (`0/1/2`) in `TextGlyph`. Writing over either half of an existing wide cell invalidates its paired sibling cell so delta redraws never corrupt terminal columns.
2. **Compile-Time Zero-Dependency I18n**: Use a flat `TextId` enum and static EN/ZH table in `src/engine/I18n.h/.cpp` with OS locale auto-detection (`GetUserDefaultUILanguage` on Windows, `LC_ALL`/`LANG` on POSIX), persisted in `local_inventory["lang"]`.
3. **Zero-Asset 8-Bit PCM Audio**: Pre-synthesize short 22050 Hz 16-bit mono PCM waveforms (square, triangle, LFSR noise) into memory once at `RetroAudio::Init()` and stream non-blockingly via already-linked `winmm` `waveOutWrite` (4-voice pool); silent no-op on POSIX and headless test runs.
4. **Unified Action-Driven Keybindings**: Expand `KeyCode` to full keyboard (`A-Z`, `0-9`, `Tab`, `F1-F4`, `?`, `Backspace`) and route gameplay + global shortcuts through `KeyBindings` (`ActionId`) with automatic swap on conflict, reserved safety keys (`Esc`, `Enter`, Arrows), and SQLite persistence.
5. **Host-Level Overlays**: Mount `SettingsOverlay`, `ManualOverlay`, and `BossScreen` in the shared host loops (`RunAsciiLobby` / `RunGameSession`), automatically freezing game `Update(dt)` while any overlay or Boss Screen is active.

## Task Order & Checkpoints

### Phase 1: Engine Foundations
- Task 1: `canvas-utf8` — UTF-8 CJK text layer, display-width helpers, screen shake & CRT scanlines
- Task 2: `i18n-system` — OS-default EN/ZH dictionary, SQLite persistence & CLI `set-lang`
- Task 3: `juice-audio` — Zero-dependency 8-bit `RetroAudio` synthesizer + SFX/shake hooks in 4 games
- **Checkpoint 1**: Engine foundations compile clean and pass `--test-all`.

### Phase 2: Custom Controls & Overlays
- Task 4: `settings-keybind` (Core) — Full `KeyCode` driver + `KeyBindings` persistence + wire 4 games
- Task 5: `settings-keybind` (UI) + `key-manual` + `boss-key` — Interactive Settings, Dynamic Manual & Boss Screen components + headless tests
- **Checkpoint 2**: All overlay components and custom keybindings verified headlessly.

### Phase 3: Full Bilingual Integration & Release Readiness
- Task 6: Wire bilingual UI, Settings (`O`), Manual (`H`/`?`), Boss Key (`Tab`), Mute (`M`), Lang (`G`) into `AsciiLobby`, 4 games, and `main.cpp` host loops
- Task 7: Update docs (`README.md`, `ANTIGRAVITY.md`), run full build + `--test-all` verification
- **Checkpoint 3**: Definition of Done 100% verified on `version_1.0.2`.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :---: | :--- |
| CJK wide glyph overwrites leaving half-char artifacts in delta buffer | High | Invalidate paired sibling cell on both write and diff check; add explicit headless assertions |
| WinMM audio device missing in CI/headless environment | Medium | Fail-soft in `RetroAudio::Init()` (disable playback silently if `waveOutOpen` fails or driver uninitialized) |
| Custom keybinding trapping player inside menu/game | High | Hard-reserve `Escape`, `Enter`, and Arrow keys for navigation; auto-swap conflicts; include Reset Defaults |
| Breaking existing 54 `--test-all` assertions | High | Keep default keybindings 100% backward-compatible with v1.0.1 keys and run `--test-all` after every slice |
