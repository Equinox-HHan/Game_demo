# Task Checklist: Terminal Retro Arcade — v1.0.2

## Task 1: `canvas-utf8` — UTF-8 CJK Text Rendering, Screen Shake & CRT Scanlines
- [ ] Upgrade `TextGlyph` to `utf8[5]` + `width` (`0/1/2`) with sibling invalidation in `TerminalCanvas`
- [ ] Add `DisplayWidthUtf8()` & `TruncateUtf8Cols()` helpers
- [ ] Add `TriggerShake()`, `UpdateEffects()`, `SetScanlines()` / `IsScanlinesEnabled()`
- [ ] Add headless assertions in `src/main.cpp`
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Task 2: `i18n-system` — System-Default EN/ZH Localization & CLI Config
- [ ] Add `src/engine/I18n.h/.cpp` with OS locale auto-detection (`GetUserDefaultUILanguage` / `LC_ALL` / `LANG`), `LangPreference` (`Auto/En/Zh`), static `TextId` EN/ZH table, and SQLite persistence
- [ ] Add `retro config set-lang <auto|zh|en>` and display language in `retro config show`
- [ ] Register source files in `CMakeLists.txt` and `build.bat`
- [ ] Add headless assertions verifying auto-detect, persistence, and non-empty EN/ZH strings
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Task 3: `juice-audio` — Zero-Dependency 8-Bit PCM Synthesizer & Game Juice Hooks
- [ ] Add `src/engine/RetroAudio.h/.cpp` (WinMM `waveOut` 4-voice non-blocking PCM synth, POSIX/headless safe no-op, mute persistence)
- [ ] Wire `RetroAudio::Play()` & `TerminalCanvas::TriggerShake()` into Dino, Snake, Tetris, Mario, and Lobby
- [ ] Register in `CMakeLists.txt` and `build.bat`, add headless safety tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Checkpoint 1: Engine Foundations
- [ ] Build succeeds cleanly with zero external DLLs
- [ ] `.\retro.exe --test-all` passes 100%

## Task 4: `settings-keybind` (Core) — Full `KeyCode` Driver & `KeyBindings` System
- [ ] Expand `KeyCode` in `TerminalDriver.h/.cpp` (`KeyA-KeyZ`, `Key0-Key9`, `Tab`, `Backspace`, `Question`, `F1-F4`) + `IsKeyDown` + key label/serialization helpers
- [ ] Add `src/engine/KeyBindings.h/.cpp` (`ActionId`, conflict auto-swap, reserved-key guard, `ResetToDefaults`, SQLite persistence)
- [ ] Route Dino, Snake, Tetris, Mario input & real-time `IsKeyDown` checks through `KeyBindings`
- [ ] Register in `CMakeLists.txt` and `build.bat`, add headless tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Task 5: Overlays — `SettingsOverlay`, `ManualOverlay` & `BossScreen`
- [ ] Add `src/ui/SettingsOverlay.h/.cpp` (Language, Theme, Mute, CRT Scanlines, Key Rebinding + Reset Defaults)
- [ ] Add `src/ui/ManualOverlay.h/.cpp` (Context-aware bilingual controls guide reflecting live `KeyBindings`, scrollable on narrow terminals)
- [ ] Add `src/ui/BossScreen.h/.cpp` (Realistic scrolling CMake/C++ release build log stealth screen)
- [ ] Register in `CMakeLists.txt` and `build.bat`, add headless tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Checkpoint 2: Controls & Overlays
- [ ] Build succeeds cleanly
- [ ] `.\retro.exe --test-all` passes 100%

## Task 6: Full Bilingual Integration & Host Wiring
- [ ] Localize `AsciiLobby` and all 4 game HUDs/popups (Dino, Snake, Tetris, Mario) using `I18n` + `DisplayWidthUtf8`/`TruncateUtf8Cols`
- [ ] Wire `SettingsOverlay` (`O`), `ManualOverlay` (`H`/`?`), `BossScreen` (`Tab`), `ToggleMute` (`M`), `ToggleLang` (`G`), `CRT Scanlines`, and `Canvas::UpdateEffects(dt)` into `RunGameSession` & `RunAsciiLobby` in `src/main.cpp`
- [ ] Verify Lobby and all games render cleanly in both EN and ZH at wide and narrow viewports
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all`

## Task 7: Documentation & Final Verification
- [ ] Update `README.md`, `ANTIGRAVITY.md`, and `tasks/todo.md`
- [ ] Run final `cmd /c build.bat && .\retro.exe --test-all` and verify clean git status on `version_1.0.2`
- **Verify**: Zero errors, 100% test pass, all commits local on `version_1.0.2` (no push)
