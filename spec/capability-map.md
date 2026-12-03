# Capability Map: Terminal Retro Arcade — v1.0.2

> **Branch**: `version_1.0.2`  
> **Status**: Proposed (awaiting user approval before planning & implementation)

## Active Modules (In Scope for v1.0.2)

| Module ID | Responsibility | Depends On |
| :--- | :--- | :--- |
| `canvas-utf8` | Upgrade `TerminalCanvas` text layer to support UTF-8 double-width (CJK) glyphs safely under delta rendering, plus display-column width & truncation helpers, screen shake offset, and optional CRT scanline dimming. | — |
| `i18n-system` | Compile-time EN/ZH string dictionary, OS locale auto-detection as default language, runtime hot-swap, SQLite persistence (`lang`), and CLI `retro config set-lang <auto\|zh\|en>`. | `canvas-utf8` |
| `juice-audio` | Zero-dependency in-memory 8-bit chiptune PCM synthesizer (`RetroAudio`: square/triangle/noise SFX via WinMM `waveOutWrite`, silent graceful fallback on POSIX), mute toggle persisted in SQLite (`audio_muted`), and canvas shake/CRT triggers across games. | `canvas-utf8` |
| `settings-keybind` | Expand `KeyCode` to full keyboard (`A-Z`, `0-9`, `Tab`, `F1-F4`, etc.), logical `ActionId` keybinding table with conflict handling & reset-to-defaults, SQLite persistence, and an interactive Settings Overlay (`O` / `F1`) managing key rebinding, language, audio mute, CRT scanlines, and color theme. | `i18n-system`, `juice-audio` |
| `key-manual` | Unified interactive Controls & Manual Overlay (`H` / `?`) accessible from both Lobby and all 4 games (auto-pausing active gameplay), dynamically displaying the player's current custom keybindings and game-specific tips in EN/ZH. | `i18n-system`, `settings-keybind` |
| `boss-key` | Global Boss Key (`Tab` by default, remappable via `settings-keybind`) that instantly pauses gameplay & audio and swaps the terminal view to a convincing scrolling CMake/build log screen; pressing again restores the exact frame seamlessly. | `i18n-system`, `juice-audio`, `settings-keybind` |

## Build Order

```text
1. canvas-utf8
2. i18n-system  ||  juice-audio
3. settings-keybind
4. key-manual   ||  boss-key
```

## Deferred Modules (Out of Scope — Parked for v1.1 / v2.0)

| Module ID | Summary | Reason Deferred |
| :--- | :--- | :--- |
| `gameplay-upgrades` | Tetris Combo/B2B/T-Spin/40L Sprint, Dino near-miss/weather/shield, Snake boost/power-fruits/portals, Mario power-ups/multi-stage/custom ASCII maps | Keep v1.0.2 focused on platform polish, i18n, settings, audio/juice, and UX completeness |
| `meta-economy` | Arcade coin shop (unlockable palettes/skins), achievement wall, inline lobby rename & cloud Top 10 tab | Depends on broader content pool; cleaner as dedicated v1.1 retention milestone |
| `mashup-daily` | Cartridge Glitch Mashup mode & Daily Seed runs + cloud daily leaderboard | High-creativity v2.0 flagship feature; builds on top of `gameplay-upgrades` |
