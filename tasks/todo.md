# Task Checklist: Terminal Retro Arcade — v1.0.2

## Task 1: `canvas-utf8` — UTF-8 CJK Text Rendering, Screen Shake & CRT Scanlines
- [x] Upgrade `TextGlyph` to `utf8[5]` + `width` (`0/1/2`) with sibling invalidation in `TerminalCanvas`
- [x] Add `DisplayWidthUtf8()` & `TruncateUtf8Cols()` helpers
- [x] Add `TriggerShake()`, `UpdateEffects()`, `SetScanlines()` / `IsScanlinesEnabled()`
- [x] Add headless assertions in `src/main.cpp`
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS (`78436ff`)

## Task 2: `i18n-system` — System-Default EN/ZH Localization & CLI Config
- [x] Add `src/engine/I18n.h/.cpp` with OS locale auto-detection (`GetUserDefaultUILanguage` / `LC_ALL` / `LANG`), `LangPreference` (`Auto/En/Zh`), static `TextId` EN/ZH table, and SQLite persistence
- [x] Add `retro config set-lang <auto|zh|en>` and display language in `retro config show`
- [x] Register source files in `CMakeLists.txt` and `build.bat`
- [x] Add headless assertions verifying auto-detect, persistence, and non-empty EN/ZH strings
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS (`b35cc6d`)

## Task 3: `juice-audio` — Zero-Dependency 8-Bit PCM Synthesizer & Game Juice Hooks
- [x] Add `src/engine/RetroAudio.h/.cpp` (WinMM `waveOut` 4-voice non-blocking PCM synth, POSIX/headless safe no-op, mute persistence)
- [x] Wire `RetroAudio::Play()` & `TerminalCanvas::TriggerShake()` into Dino, Snake, Tetris, Mario, and Lobby
- [x] Register in `CMakeLists.txt` and `build.bat`, add headless safety tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS (`6f4ae06`)

## Checkpoint 1: Engine Foundations
- [x] Build succeeds cleanly with zero external DLLs
- [x] `.\retro.exe --test-all` passes 100%

## Task 4: `settings-keybind` (Core) — Full `KeyCode` Driver & `KeyBindings` System
- [x] Expand `KeyCode` in `TerminalDriver.h/.cpp` (`KeyA-KeyZ`, `Key0-Key9`, `Tab`, `Backspace`, `Question`, `F1-F4`) + `IsKeyDown` + key label/serialization helpers
- [x] Add `src/engine/KeyBindings.h/.cpp` (`ActionId`, conflict auto-swap, reserved-key guard, `ResetToDefaults`, SQLite persistence)
- [x] Route Dino, Snake, Tetris, Mario input & real-time `IsKeyDown` checks through `KeyBindings`
- [x] Register in `CMakeLists.txt` and `build.bat`, add headless tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS (`170a0bd`)

## Task 5: Overlays — `SettingsOverlay`, `ManualOverlay` & `BossScreen`
- [x] Add `src/ui/SettingsOverlay.h/.cpp` (Language, Theme, Mute, CRT Scanlines, Key Rebinding + Reset Defaults)
- [x] Add `src/ui/ManualOverlay.h/.cpp` (Context-aware bilingual controls guide reflecting live `KeyBindings`, scrollable on narrow terminals)
- [x] Add `src/ui/BossScreen.h/.cpp` (Realistic scrolling CMake/C++ release build log stealth screen)
- [x] Register in `CMakeLists.txt` and `build.bat`, add headless tests
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS (`4e42fba`)

## Checkpoint 2: Controls & Overlays
- [x] Build succeeds cleanly
- [x] `.\retro.exe --test-all` passes 100%

## Task 6: Full Bilingual Integration & Host Wiring
- [x] Localize `AsciiLobby` and all 4 game HUDs/popups (Dino, Snake, Tetris, Mario) using `I18n` + `DisplayWidthUtf8`/`TruncateUtf8Cols`
- [x] Wire `SettingsOverlay` (`O`), `ManualOverlay` (`H`/`?`), `BossScreen` (`Tab`), `ToggleMute` (`M`), `ToggleLang` (`G`), `CRT Scanlines`, and `Canvas::UpdateEffects(dt)` into `RunGameSession` & `RunAsciiLobby` in `src/main.cpp`
- [x] Verify Lobby and all games render cleanly in both EN and ZH at wide and narrow viewports
- **Verify**: `cmd /c build.bat && .\retro.exe --test-all` ✅ PASS

## Task 7: Documentation & Final Verification
- [x] Update `README.md`, `spec/SPEC-v1.0.2.md`, `spec/capability-map.md`, and `tasks/todo.md`
- [x] Verify clean git status and full commit history on `version_1.0.2` (local commits only, no remote push)
