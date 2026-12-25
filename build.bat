@echo off
setlocal
chcp 65001 >nul
set "BUILD_DIR=build"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

echo ========================================================
echo  Terminal Retro Arcade v1.5.0 - Static Build (Windows)
echo ========================================================

REM Optional: Set RETRO_DEFAULT_CLOUD_URL env var before running build.bat to bake a default Worker URL
set "RAW_CLOUD_URL="
set "CLOUD_URL_DEF="
if defined RETRO_DEFAULT_CLOUD_URL (
    set "RAW_CLOUD_URL=%RETRO_DEFAULT_CLOUD_URL:"=%"
)
if defined RAW_CLOUD_URL (
    if not "%RAW_CLOUD_URL%"=="" (
        set "CLOUD_URL_DEF=-DRETRO_DEFAULT_CLOUD_URL=\"%RAW_CLOUD_URL%\""
        echo [INFO] Baking default cloud endpoint from RETRO_DEFAULT_CLOUD_URL
    )
)

if not exist "%BUILD_DIR%\sqlite3.o" (
    echo [INFO] Compiling embedded SQLite3 engine [one-time]...
    gcc -O2 -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION=1 -c src/db/sqlite3.c -o "%BUILD_DIR%\sqlite3.o"
    if errorlevel 1 (
        echo [ERROR] SQLite3 compilation failed!
        exit /b 1
    )
    echo [SUCCESS] SQLite3 engine compiled.
) else (
    echo [INFO] Reusing cached SQLite3 object %BUILD_DIR%\sqlite3.o
)

echo [INFO] Compiling C++17 Engine + Cloud Sync + ASCII Lobby + 4-in-1 Games...
g++ -std=c++17 -O2 -s %CLOUD_URL_DEF% ^
    -Isrc -Isrc/engine -Isrc/db -Isrc/lobby -Isrc/games ^
    src/main.cpp ^
    src/engine/TerminalDriver.cpp ^
    src/engine/TerminalCanvas.cpp ^
    src/engine/UiTheme.cpp ^
    src/engine/TerminalFont.cpp ^
    src/engine/I18n.cpp ^
    src/engine/RetroAudio.cpp ^
    src/engine/KeyBindings.cpp ^
    src/engine/GhostReplay.cpp ^
    src/engine/GameplayConfig.cpp ^
    src/engine/ShopSystem.cpp ^
    src/ui/UiKit.cpp ^
    src/ui/FontCheckOverlay.cpp ^
    src/ui/SettingsOverlay.cpp ^
    src/ui/ShopOverlay.cpp ^
    src/ui/LeaderboardCenter.cpp ^
    src/ui/ManualOverlay.cpp ^
    src/ui/BossScreen.cpp ^
    src/db/LocalDatabase.cpp ^
    src/db/CloudSyncWorker.cpp ^
    src/lobby/AsciiLobby.cpp ^
    src/games/dino/DinoGame.cpp ^
    src/games/snake/SnakeGame.cpp ^
    src/games/tetris/TetrisGame.cpp ^
    src/games/mario/LevelMap.cpp ^
    src/games/mario/MarioGame.cpp ^
    "%BUILD_DIR%\sqlite3.o" ^
    -static -static-libgcc -static-libstdc++ ^
    -lkernel32 -luser32 -lgdi32 -lshell32 -lwinmm -lwinhttp ^
    -o "%BUILD_DIR%\retro.exe"

if errorlevel 1 (
    echo [ERROR] C++ Engine compilation failed!
    exit /b 1
)

copy /y "%BUILD_DIR%\retro.exe" "retro.exe" >nul
for %%A in (retro.exe) do set "BIN_SIZE=%%~zA"

echo ========================================================
echo  [SUCCESS] Build complete! Standalone binary: retro.exe
echo  Binary Size: %BIN_SIZE% bytes (zero runtime DLL deps)
echo ========================================================
echo  Launch ASCII Lobby:    .\retro.exe
echo  Retro Supply Shop:     .\retro.exe shop  /  .\retro.exe shop list
echo  Direct Game Launch:    .\retro.exe [dino^|snake^|tetris^|mario] [--items]
echo  Leaderboard ^& Sync:    .\retro.exe rank  /  .\retro.exe sync
echo  Configure Cloud/Theme: .\retro.exe config show
echo  Full Self-Test Suite:  .\retro.exe --test-all
echo ========================================================
