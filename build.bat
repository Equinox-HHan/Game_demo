@echo off
chcp 65001 >nul
set "BUILD_DIR=build"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

echo ========================================================
echo  Terminal Retro Arcade - Fast Build System (Windows)
echo ========================================================

if not exist "%BUILD_DIR%\sqlite3.o" (
    echo [INFO] Compiling embedded SQLite3 engine [one-time]
    gcc -O2 -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION=1 -c src/db/sqlite3.c -o "%BUILD_DIR%\sqlite3.o"
    if errorlevel 1 (
        echo [ERROR] SQLite3 compilation failed!
        exit /b 1
    )
    echo [SUCCESS] SQLite3 engine compiled.
) else (
    echo [INFO] Reusing cached SQLite3 object %BUILD_DIR%\sqlite3.o
)

echo [INFO] Compiling C++17 Arcade Engine ^& Day 5 Games (Dino + Snake + Tetris + Mario Full Polish)...
g++ -std=c++17 -O2 -Isrc -Isrc/engine -Isrc/db -Isrc/games src/main.cpp src/engine/TerminalDriver.cpp src/engine/TerminalCanvas.cpp src/db/LocalDatabase.cpp src/games/dino/DinoGame.cpp src/games/snake/SnakeGame.cpp src/games/tetris/TetrisGame.cpp src/games/mario/LevelMap.cpp src/games/mario/MarioGame.cpp "%BUILD_DIR%\sqlite3.o" -lkernel32 -luser32 -lshell32 -lwinmm -o "%BUILD_DIR%\retro.exe"

if errorlevel 1 (
    echo [ERROR] C++ Engine compilation failed!
    exit /b 1
)

copy /y "%BUILD_DIR%\retro.exe" "retro.exe" >nul
echo ========================================================
echo  [SUCCESS] Build successful! Binary: retro.exe
echo ========================================================
echo  Play Dino Runner:      .\retro.exe dino
echo  Play Classic Snake:    .\retro.exe snake
echo  Play Classic Tetris:   .\retro.exe tetris
echo  Play Pixel Mario:       .\retro.exe mario
echo  Run Games Self-Test:   .\retro.exe --test-games
echo  Run DB Automated Test: .\retro.exe --test-db
echo  Run 60FPS Benchmark:   .\retro.exe --test-render
echo ========================================================
