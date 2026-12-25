cmake_minimum_required(VERSION 3.15)
project(RetroArcade VERSION 1.5.1 LANGUAGES C CXX)

set(RETRO_DEFAULT_CLOUD_URL "" CACHE STRING "Optional default Cloudflare Worker URL baked at compile time")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include_directories(
    src
    src/engine
    src/db
    src/lobby
    src/games
)

set(SOURCES
    src/main.cpp
    src/engine/TerminalDriver.cpp
    src/engine/TerminalCanvas.cpp
    src/engine/UiTheme.cpp
    src/engine/TerminalFont.cpp
    src/engine/I18n.cpp
    src/engine/RetroAudio.cpp
    src/engine/KeyBindings.cpp
    src/engine/GhostReplay.cpp
    src/engine/GameplayConfig.cpp
    src/engine/ShopSystem.cpp
    src/ui/UiKit.cpp
    src/ui/FontCheckOverlay.cpp
    src/ui/SettingsOverlay.cpp
    src/ui/ShopOverlay.cpp
    src/ui/LeaderboardCenter.cpp
    src/ui/ManualOverlay.cpp
    src/ui/BossScreen.cpp
    src/db/LocalDatabase.cpp
    src/db/CloudSyncWorker.cpp
    src/db/sqlite3.c
    src/lobby/AsciiLobby.cpp
    src/games/dino/DinoGame.cpp
    src/games/snake/SnakeGame.cpp
    src/games/tetris/TetrisGame.cpp
    src/games/mario/LevelMap.cpp
    src/games/mario/MarioGame.cpp
)

add_executable(retro ${SOURCES})

# Target properties & compiler definitions
target_compile_definitions(retro PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION=1
    RETRO_DEFAULT_CLOUD_URL="${RETRO_DEFAULT_CLOUD_URL}"
)

if (WIN32)
    if (MINGW)
        target_link_options(retro PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    target_link_libraries(retro PRIVATE kernel32 user32 gdi32 shell32 winmm winhttp)
else()
    target_link_libraries(retro PRIVATE pthread dl)
endif()

# Output binary into build directory
set_target_properties(retro PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
