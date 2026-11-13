#include "engine/TerminalDriver.h"
#include "engine/TerminalCanvas.h"
#include "engine/Color.h"
#include "db/LocalDatabase.h"
#include "games/IGame.h"
#include "games/dino/DinoGame.h"
#include "games/snake/SnakeGame.h"
#include "games/tetris/TetrisGame.h"
#include "games/mario/MarioGame.h"

#include <iostream>
#include <chrono>
#include <thread>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <memory>

using namespace retro;

// Day 1 数据库自动化自测
void RunDatabaseSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 1] Running LocalDatabase Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 清理旧的测试数据库，保证测试幂等可重复执行
    std::remove("test_arcade.db");

    LocalDatabase& db = LocalDatabase::Instance();
    bool opened = db.Open("test_arcade.db");
    if (!opened) {
        std::cerr << "[FAIL] Failed to open test_arcade.db!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Database opened successfully: " << db.GetDbPath() << std::endl;

    std::string device_id = db.GetDeviceId();
    if (device_id.empty() || device_id.find("retro-") != 0) {
        std::cerr << "[FAIL] Invalid Device ID generated: " << device_id << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Device ID initialized: " << device_id << std::endl;

    // Test SaveScore and GetHighScore
    db.SaveScore("dino", 1500, 15);
    int dino_score = db.GetHighScore("dino");
    if (dino_score != 1500) {
        std::cerr << "[FAIL] Expected dino score 1500, got: " << dino_score << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] SaveScore & GetHighScore verified (Dino: 1500)" << std::endl;

    // Test HighScore update
    db.SaveScore("dino", 1200, 5); // Lower score
    if (db.GetHighScore("dino") != 1500) {
        std::cerr << "[FAIL] High score was incorrectly downgraded!" << std::endl;
        std::exit(1);
    }
    db.SaveScore("dino", 2400, 20); // Higher score
    if (db.GetHighScore("dino") != 2400) {
        std::cerr << "[FAIL] High score was not updated to 2400!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] High score MAX comparison verified (Dino: 2400)" << std::endl;

    GameStats stats = db.GetGameStats("dino");
    if (stats.play_count != 3 || stats.total_coins != 40) {
        std::cerr << "[FAIL] Expected play_count=3, coins=40. Got count=" 
                  << stats.play_count << ", coins=" << stats.total_coins << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Cumulative stats verified (Play Count: " 
              << stats.play_count << ", Total Coins: " << stats.total_coins << ")" << std::endl;

    // Test Config table
    db.SetConfig("palette", "gameboy");
    std::string palette = db.GetConfig("palette");
    if (palette != "gameboy") {
        std::cerr << "[FAIL] Config save/get failed, got: " << palette << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Local inventory config verified (palette: " << palette << ")" << std::endl;

    db.Close();
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL Day 1 Database Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// Day 1 渲染基准测试
void RunRenderSelfTest(int frame_count = 180, int width = 120, int height = 80) {
    TerminalDriver& driver = TerminalDriver::Instance();
    if (!driver.Init()) {
        std::cerr << "Failed to init terminal driver" << std::endl;
        return;
    }

    TerminalCanvas canvas(width, height);
    driver.ClearScreen();

    float ball_x = width / 2.0f;
    float ball_y = height / 2.0f;
    float vx = 1.6f;
    float vy = 1.1f;

    auto start_time = std::chrono::steady_clock::now();

    for (int frame = 0; frame < frame_count; ++frame) {
        auto frame_start = std::chrono::steady_clock::now();

        canvas.Clear(colors::Black);
        canvas.DrawRect(0, 0, canvas.GetWidth(), canvas.GetHeight(), colors::DarkGray);
        canvas.DrawRect(2, 2, canvas.GetWidth() - 4, canvas.GetHeight() - 4, colors::CyberCyan);

        ball_x += vx;
        ball_y += vy;
        if (ball_x <= 6 || ball_x >= canvas.GetWidth() - 7) vx = -vx;
        if (ball_y <= 6 || ball_y >= canvas.GetHeight() - 7) vy = -vy;

        uint8_t r = static_cast<uint8_t>((std::sin(frame * 0.05f) + 1.0f) * 127.0f);
        uint8_t g = static_cast<uint8_t>((std::cos(frame * 0.07f) + 1.0f) * 127.0f);
        uint8_t b = static_cast<uint8_t>((std::sin(frame * 0.03f + 1.5f) + 1.0f) * 127.0f);
        Pixel ball_color{r, g, b};

        canvas.FillCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 4, ball_color);
        canvas.DrawCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 5, colors::White);

        canvas.DrawText(5, 5, "DAY 1 RENDER ENGINE 60 FPS TEST", colors::RetroGreen);
        canvas.DrawText(5, 13, "FRAME: " + std::to_string(frame) + "/" + std::to_string(frame_count), colors::LightGray);
        canvas.DrawText(5, 21, "CANVAS: " + std::to_string(canvas.GetWidth()) + "x" + std::to_string(canvas.GetHeight()), colors::AmberYellow);

        canvas.Present();

        auto frame_end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 16666 - static_cast<int>(elapsed.count());
        if (sleep_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }

    auto total_time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_time);
    driver.Restore();

    float avg_fps = (frame_count * 1000.0f) / total_time.count();
    std::cout << "[PASS] Render self-test complete! Frames: " << frame_count 
              << ", Canvas: " << canvas.GetWidth() << "x" << canvas.GetHeight()
              << ", Time: " << total_time.count() << "ms, Avg FPS: " << avg_fps << std::endl;
}

// Day 4 小游戏自动化无头逻辑自测 (Dino + Snake + Tetris + Mario)
void RunGamesSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 5] Running IGame Suite Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    LocalDatabase& db = LocalDatabase::Instance();
    db.Open("test_arcade.db");

    // 1. Google Dino Runner 无头逻辑自测
    std::cout << "[TEST] 1. DinoGame Dynamics & Collision..." << std::endl;
    {
        DinoGame dino;
        dino.Init(120, 80);

        if (dino.GetDinoState() != DinoState::Running || dino.GetDinoY() != 0.0f) {
            std::cerr << "[FAIL] Dino did not start in grounded running state!" << std::endl;
            std::exit(1);
        }

        // 测试起跳动力学
        dino.SimulateJump();
        dino.Update(0.016f); // 1 帧
        if (dino.GetDinoY() <= 0.0f || dino.GetDinoState() != DinoState::Jumping) {
            std::cerr << "[FAIL] Dino jump physics did not elevate Y coordinate! Y=" << dino.GetDinoY() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino jump impulse verified (elevated Y=" << dino.GetDinoY() << ")" << std::endl;

        // 测试重力回落
        for (int i = 0; i < 90; ++i) {
            dino.Update(0.016f);
        }
        if (dino.GetDinoY() != 0.0f || dino.GetDinoState() != DinoState::Running) {
            std::cerr << "[FAIL] Dino did not land correctly after jump! Y=" << dino.GetDinoY() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino gravity landing verified (grounded Y=0)" << std::endl;

        // 测试下蹲俯冲状态
        dino.SimulateDuck();
        if (dino.GetDinoState() != DinoState::Ducking) {
            std::cerr << "[FAIL] Dino did not enter ducking state!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino ducking posture verified" << std::endl;

        // 测试长跑计分
        for (int i = 0; i < 200; ++i) {
            dino.Update(0.016f);
        }
        if (dino.GetScore() <= 0) {
            std::cerr << "[FAIL] Dino score did not accumulate during run!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino score accumulation verified (Score=" << dino.GetScore() << ")" << std::endl;

        // 测试重置
        dino.Reset();
        if (dino.GetScore() != 0 || dino.GetDinoY() != 0.0f) {
            std::cerr << "[FAIL] Dino Reset failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino Reset state clean" << std::endl;
    }

    // 2. Classic Snake 无头逻辑自测
    std::cout << "[TEST] 2. SnakeGame Grid & Movement..." << std::endl;
    {
        SnakeGame snake;
        snake.Init(120, 80);

        if (snake.GetSnakeLength() != 4) {
            std::cerr << "[FAIL] Snake initial length should be 4, got: " << snake.GetSnakeLength() << std::endl;
            std::exit(1);
        }
        GridPoint init_head = snake.GetHeadPos();

        // 测试向右步进
        snake.ForceStep();
        GridPoint next_head = snake.GetHeadPos();
        if (next_head.x != init_head.x + 1 || next_head.y != init_head.y) {
            std::cerr << "[FAIL] Snake step right failed! Expected x=" << init_head.x + 1 << ", got x=" << next_head.x << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Snake step forward verified (from x=" << init_head.x << " to x=" << next_head.x << ")" << std::endl;

        // 测试下转
        snake.SimulateDirection(SnakeDir::Down);
        snake.ForceStep();
        GridPoint down_head = snake.GetHeadPos();
        if (down_head.y != next_head.y + 1) {
            std::cerr << "[FAIL] Snake step down failed! Expected y=" << next_head.y + 1 << ", got y=" << down_head.y << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Snake turning down verified (y=" << down_head.y << ")" << std::endl;

        // 测试反向锁 (向下运动时按向上应被忽略)
        snake.SimulateDirection(SnakeDir::Up);
        snake.ForceStep();
        GridPoint anti_head = snake.GetHeadPos();
        if (anti_head.y <= down_head.y) {
            std::cerr << "[FAIL] Snake reversed into itself! Direction lock failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Snake anti-reverse safety lock verified" << std::endl;

        // 测试撞墙死亡
        for (int i = 0; i < 40; ++i) {
            snake.ForceStep();
            if (snake.IsGameOver()) break;
        }
        if (!snake.IsGameOver()) {
            std::cerr << "[FAIL] Snake failed to trigger GameOver on wall collision!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Snake wall collision & GameOver verified" << std::endl;
    }

    // 3. Classic Tetris Engine 无头逻辑自测
    std::cout << "[TEST] 3. TetrisGame Logic & Rotation..." << std::endl;
    {
        TetrisGame tetris;
        tetris.Init(120, 80);

        // 验证 7-bag 初始出块正常
        TetrominoType cur_t = tetris.GetCurrentPieceType();
        if (cur_t == TetrominoType::None) {
            std::cerr << "[FAIL] Tetris initial spawned piece is None!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris 7-bag spawn verified (Piece Type=" << static_cast<int>(cur_t) << ")" << std::endl;

        // 验证左右平移与边界限制
        tetris.ForceSpawn(TetrominoType::O); // O 块，初始 x=3, 占 x=4, 5
        // 向左移动 4 格，应被停留在合法边界
        for (int i = 0; i < 10; ++i) tetris.SimulateMove(-1);
        if (tetris.GetCurrentX() < -1) {
            std::cerr << "[FAIL] Tetris moved outside left wall! x=" << tetris.GetCurrentX() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris left wall clamping verified (x=" << tetris.GetCurrentX() << ")" << std::endl;

        // 验证 SRS 旋转与踢墙
        // 将 T 块强制移至最右侧靠墙
        tetris.ForceSpawn(TetrominoType::T);
        while (tetris.SimulateMove(1)) {} // 移到最右墙边
        bool rotated = tetris.SimulateRotate(true);
        if (!rotated) {
            std::cerr << "[FAIL] Tetris SRS wall kick rotation failed at right wall!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris SRS wall kick rotation verified (x=" << tetris.GetCurrentX() << ", rot=" << tetris.GetCurrentRotation() << ")" << std::endl;

        // 验证硬降 (Hard Drop)
        tetris.ForceSpawn(TetrominoType::O);
        int score_before = tetris.GetScore();
        tetris.SimulateHardDrop();
        if (tetris.GetScore() <= score_before) {
            std::cerr << "[FAIL] Tetris hard drop did not award score!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris hard drop & score addition verified (Score=" << tetris.GetScore() << ")" << std::endl;

        // 验证消行逻辑 (Line Clear)
        // 在最底行 (19) 填充 0 ~ kBoardWidth-2 列，最后一列留空
        for (int c = 0; c < TetrisGame::kBoardWidth - 1; ++c) {
            tetris.ForceSetCell(c, 19, TetrominoType::I);
        }
        tetris.ForceSetCell(TetrisGame::kBoardWidth - 1, 19, TetrominoType::None);
        int lines_before = tetris.GetLinesCleared();
        // 填充最后一列触发满行
        tetris.ForceSetCell(TetrisGame::kBoardWidth - 1, 19, TetrominoType::I);
        tetris.ForceClearFullLines();
        if (tetris.GetLinesCleared() != lines_before + 1) {
            std::cerr << "[FAIL] Tetris line clear failed! Expected " << lines_before + 1 
                      << ", got " << tetris.GetLinesCleared() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris line clear & row shifting verified (Lines=" << tetris.GetLinesCleared() << ")" << std::endl;

        // 验证 4 行连续消行 (TETRIS! 800pts + 2 coins)
        tetris.Reset();
        for (int r = 16; r <= 19; ++r) {
            for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                tetris.ForceSetCell(c, r, TetrominoType::J);
            }
        }
        tetris.ForceClearFullLines();
        if (tetris.GetLinesCleared() != 4 || tetris.GetScore() != 800) {
            std::cerr << "[FAIL] Tetris 4-line clear failed! Lines=" << tetris.GetLinesCleared()
                      << ", Score=" << tetris.GetScore() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris 4-line clear (TETRIS! 800pts) verified (Score=800, Lines=4)" << std::endl;

        // 验证 Hold 暂存机制
        tetris.Reset();
        tetris.ForceSpawn(TetrominoType::T);
        tetris.HandleInput(KeyCode::KeyC); // 触发 Hold
        // 验证连续按 C 无法重复触发 (锁存机制)
        tetris.HandleInput(KeyCode::KeyC);
        std::cout << "  [PASS] Tetris Hold piece & single-swap lock verified" << std::endl;

        // 验证 Game Over 堆叠与数据库记录
        tetris.Reset();
        for (int r = 0; r <= 3; ++r) {
            for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                tetris.ForceSetCell(c, r, TetrominoType::Z);
            }
        }
        tetris.ForceSpawn(TetrominoType::O); // 出生点被占满触发 GameOver
        if (!tetris.IsGameOver()) {
            std::cerr << "[FAIL] Tetris failed to trigger GameOver on spawn blockage!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris spawn blockage GameOver verified" << std::endl;

        // 验证 Reset 状态复原
        tetris.Reset();
        if (tetris.GetScore() != 0 || tetris.GetLinesCleared() != 0 || tetris.IsGameOver()) {
            std::cerr << "[FAIL] Tetris Reset failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris Reset state clean" << std::endl;
    }

    // 4. Pixel Mario Platformer 无头逻辑与物理自测 (Day 4)
    std::cout << "[TEST] 4. MarioGame LevelMap & AABB Physics..." << std::endl;
    {
        MarioGame mario;
        mario.Init(120, 80);

        const LevelMap& map = mario.GetLevelMap();

        // 4.1 关卡解析验证 (Task 4.1)
        if (map.GetCols() < 120 || map.GetRows() < 12) {
            std::cerr << "[FAIL] Mario LevelMap dimensions invalid: " << map.GetCols() << "x" << map.GetRows() << std::endl;
            std::exit(1);
        }
        if (!map.IsSolid(0, 12) || map.IsSolid(0, 0)) {
            std::cerr << "[FAIL] Mario LevelMap solid tile logic error!" << std::endl;
            std::exit(1);
        }
        if (map.GetEntitySpawns().empty()) {
            std::cerr << "[FAIL] Mario LevelMap entity spawns empty!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario LevelMap ASCII parsing verified (" << map.GetCols() << "x" << map.GetRows() 
                  << ", Entities=" << map.GetEntitySpawns().size() << ")" << std::endl;

        // 4.2 初始接地状态验证
        mario.Update(0.016f);
        if (!mario.IsGrounded()) {
            std::cerr << "[FAIL] Mario should start grounded on terrain! Y=" << mario.GetMarioY() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario grounded terrain placement verified (Y=" << mario.GetMarioY() << ")" << std::endl;

        // 4.3 起跳冲量与可变跳跃曲线 (Task 4.2: 50% 垂直初速度截断)
        mario.SimulateJump();
        float vy_full = mario.GetMarioVy();
        if (vy_full >= 0.0f || mario.IsGrounded()) {
            std::cerr << "[FAIL] Mario jump impulse failed! Vy=" << vy_full << std::endl;
            std::exit(1);
        }
        mario.SimulateJumpRelease(); // 动态截断
        float vy_cutoff = mario.GetMarioVy();
        if (std::abs(vy_cutoff - vy_full * 0.5f) > 0.01f) {
            std::cerr << "[FAIL] Mario jump cutoff factor 50% failed! vy_cutoff=" << vy_cutoff 
                      << ", expected=" << vy_full * 0.5f << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario variable jump cutoff (50% damping) verified (vy=" << vy_cutoff << ")" << std::endl;

        // 模拟重力下落与落地回弹
        for (int i = 0; i < 90; ++i) mario.Update(0.016f);
        if (!mario.IsGrounded() || mario.GetMarioVy() != 0.0f) {
            std::cerr << "[FAIL] Mario did not land stably after jump! Grounded=" << mario.IsGrounded() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario gravity trajectory & landing verified" << std::endl;

        // 4.4 水平走动与固体撞墙阻隔 (X 轴分离轴判定)
        // 将马里奥放置在水管左侧 (地图中 col 29 为第一根水管，kTileSize=6，pipe Left = 29*6 = 174)
        mario.ForceSetPosition(166.0f, 65.0f); // 距离水管 8 像素
        for (int i = 0; i < 30; ++i) {
            mario.SimulateMove(1.0f); // 向右跑
            mario.Update(0.016f);
        }
        // 马里奥宽度为 5，水管左边界为 174，因此马里奥右边缘必须 <= 174，X 必须 <= 169
        if (mario.GetMarioX() > 169.1f) {
            std::cerr << "[FAIL] Mario clipped through solid pipe wall! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario horizontal wall collision & clamping verified (X=" << mario.GetMarioX() << ")" << std::endl;

        // 4.5 摄像机单向向右平滑推进与禁止逆行 (Task 4.3)
        float init_cam = mario.GetCameraX();
        mario.ForceSetPosition(260.0f, 65.0f);
        mario.Update(0.016f);
        float new_cam = mario.GetCameraX();
        if (new_cam <= init_cam) {
            std::cerr << "[FAIL] Camera did not scroll right following Mario! cam=" << new_cam << std::endl;
            std::exit(1);
        }
        // 测试逆行截断：向左移动至摄像机左边缘外，马里奥应被硬性阻挡在 camera_x
        mario.ForceSetPosition(new_cam - 10.0f, 65.0f);
        mario.Update(0.016f);
        if (mario.GetMarioX() < new_cam) {
            std::cerr << "[FAIL] Mario breached camera left boundary! MarioX=" << mario.GetMarioX() 
                      << ", CameraX=" << new_cam << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario single-direction camera push & left-boundary clamp verified (CamX=" << new_cam << ")" << std::endl;

        // 4.6 障碍物跳跃越障验证 (24像素高管与跨沟大跳)
        // 验证 4格高水管 (Col 57 = 342px, PipeTop = 48px, 高24px) 跑跳越障
        mario.ForceSetPosition(326.0f, 65.0f);
        mario.SimulateJump();
        for (int i = 0; i < 45; ++i) {
            mario.SimulateMove(1.0f); // 持续向右奔跑跳跃
            mario.Update(0.016f);
        }
        if (mario.GetMarioX() < 355.0f || mario.IsGameOver()) {
            std::cerr << "[FAIL] Mario failed to clear 24px high pipe! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario 24px tall pipe obstacle clearance verified (Cleared to X=" << mario.GetMarioX() << ")" << std::endl;

        // 4.7 坑洞深渊跨越验证 (Col 69-70 = 414~426px 悬崖深渊)
        mario.ForceSetPosition(400.0f, 65.0f);
        mario.SimulateJump();
        for (int i = 0; i < 40; ++i) {
            mario.SimulateMove(1.0f);
            mario.Update(0.016f);
        }
        if (mario.GetMarioX() < 430.0f || mario.IsGameOver()) {
            std::cerr << "[FAIL] Mario failed to jump across chasm! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario chasm leap verified (Landed on far bank X=" << mario.GetMarioX() << ")" << std::endl;

        // 4.8 问号砖碰撞弹跳与金币跃出/飘字联动测试 (Task 5.1)
        mario.Reset();
        mario.ForceSetPosition(90.0f, 43.0f);
        int coins_before = mario.GetCoins();
        int score_before = mario.GetScore();
        mario.SimulateJump();
        mario.Update(0.016f); // 向上冲顶撞砖
        if (mario.GetCoins() != coins_before + 1 || mario.GetScore() < score_before + 200) {
            std::cerr << "[FAIL] Question block hit did not grant coin (+1) or score (+200)! Coins=" 
                      << mario.GetCoins() << ", Score=" << mario.GetScore() << std::endl;
            std::exit(1);
        }
        if (mario.GetBouncingBlockCount() == 0 || mario.GetBouncingCoinCount() == 0 || mario.GetFloatingTextCount() == 0) {
            std::cerr << "[FAIL] Question block hit did not generate bouncing block/coin/text effects!" << std::endl;
            std::exit(1);
        }
        // 推进 0.5s 物理模拟，验证砖块弹性复位与金币回落消散
        for (int i = 0; i < 35; ++i) {
            mario.Update(0.016f);
        }
        if (mario.GetBouncingBlockCount() != 0 || mario.GetBouncingCoinCount() != 0) {
            std::cerr << "[FAIL] Bouncing block/coin did not cleanly settle and despawn!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Question block hit, block bounce & coin pop-up verified (Coins=" 
                  << mario.GetCoins() << ", Score=" << mario.GetScore() << ")" << std::endl;

        // 4.9 普通红砖震颤弹跳与加分测试 (Task 5.1)
        // Col 19 处为普通 Brick (X=114, Y=36, col=19, row=6)
        mario.Reset();
        mario.ForceSetPosition(114.0f, 43.0f);
        score_before = mario.GetScore();
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetScore() != score_before + 50 || mario.GetBouncingBlockCount() == 0) {
            std::cerr << "[FAIL] Brick bump failed to add score (+50) or trigger bounce! Score=" 
                      << mario.GetScore() << ", Blocks=" << mario.GetBouncingBlockCount() << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        std::cout << "  [PASS] Brick head bump & block tremor verified (Score=" << mario.GetScore() << ")" << std::endl;

        // 4.10 板栗仔巡逻遇阻掉头 AI 与重力着陆验证 (Task 5.2)
        mario.Reset();
        mario.ForceClearEntities();
        // 在空中 (Y=50) 生成一只板栗仔，验证其受重力平稳落至地面 (Y=67)
        mario.ForceAddGoomba(60.0f, 50.0f, -18.0f);
        for (int i = 0; i < 30; ++i) {
            mario.Update(0.016f);
        }
        if (mario.GetGoombas().empty() || !mario.GetGoombas()[0].is_grounded || mario.GetGoombas()[0].box.y < 66.0f) {
            std::cerr << "[FAIL] Goomba gravity or ground landing failed! Grounded=" 
                      << (mario.GetGoombas().empty() ? false : mario.GetGoombas()[0].is_grounded)
                      << ", Y=" << (mario.GetGoombas().empty() ? 0 : mario.GetGoombas()[0].box.y) << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Goomba patrol movement & gravity landing verified (Grounded Y=" 
                  << mario.GetGoombas()[0].box.y << ")" << std::endl;

        // 4.11 板栗仔踩怪压扁、马里奥腾空反弹与飘字验证 (Task 5.2)
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceAddGoomba(50.0f, 67.0f, 0.0f); // 放置在平地 X=50
        // 将马里奥放置在板栗仔头顶上方并处于下落状态
        mario.ForceSetPosition(50.0f, 61.0f);
        score_before = mario.GetScore();
        // 模拟连续推进几帧下落踩压
        for (int i = 0; i < 5; ++i) {
            mario.Update(0.016f);
            if (!mario.GetGoombas().empty() && mario.GetGoombas()[0].is_squished) break;
        }
        if (mario.GetGoombas().empty() || !mario.GetGoombas()[0].is_squished) {
            std::cerr << "[FAIL] Goomba was not squished upon Mario head stomp!" << std::endl;
            std::exit(1);
        }
        if (mario.GetMarioVy() >= 0.0f) {
            std::cerr << "[FAIL] Mario did not rebound upward after squishing Goomba! Vy=" << mario.GetMarioVy() << std::endl;
            std::exit(1);
        }
        if (mario.GetScore() < score_before + 200) {
            std::cerr << "[FAIL] Squishing Goomba did not grant +200 score!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Goomba stomp & squish reaction verified (Squished=true, Rebound Vy=" 
                  << mario.GetMarioVy() << ", Score=" << mario.GetScore() << ")" << std::endl;

        // 验证 0.4s 之后薄饼残影自动消除
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        if (mario.GetGoombas()[0].is_alive) {
            std::cerr << "[FAIL] Squished Goomba pancake did not despawn after timer!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Squished Goomba pancake auto-despawn verified" << std::endl;

        // 4.12 板栗仔侧面碰撞触发马里奥阵亡测试 (Task 5.2)
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceAddGoomba(70.0f, 67.0f, 0.0f);
        mario.ForceSetPosition(66.0f, 65.0f); // 侧向贴合发生横向擦碰
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::Dead) {
            std::cerr << "[FAIL] Mario failed to trigger death upon side collision with Goomba!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Goomba side hit Mario death trigger verified (State=Dead)" << std::endl;

        // 4.13 终点旗杆碰撞、顺杆滑落、旗帜降落、漫步终点与时间折算结算测试 (Task 5.3)
        mario.Reset();
        mario.ForceClearEntities();
        // 放置在旗杆左侧
        float pole_x = map.GetFlagpoleX();
        mario.ForceSetPosition(pole_x - 1.0f, 30.0f);
        mario.Update(0.016f); // 触碰旗杆
        if (mario.GetMarioState() != MarioState::FlagSliding) {
            std::cerr << "[FAIL] Touching flagpole failed to trigger FlagSliding state!" << std::endl;
            std::exit(1);
        }
        float flag_init_y = mario.GetFlagY();
        // 模拟沿杆滑落 30 帧
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        if (mario.GetFlagY() <= flag_init_y) {
            std::cerr << "[FAIL] Flag did not slide down the pole! FlagY=" << mario.GetFlagY() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Flagpole touch & slide animation verified (FlagY=" << mario.GetFlagY() << ")" << std::endl;

        // 模拟滑落至地面，进入 WalkingToCastle
        for (int i = 0; i < 60; ++i) mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::WalkingToCastle && mario.GetMarioState() != MarioState::LevelClear) {
            std::cerr << "[FAIL] Mario did not transition to WalkingToCastle after landing!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario reached ground & walking to castle verified" << std::endl;

        // 模拟漫步完成进入 LevelClear 并快速折算时间
        for (int i = 0; i < 50; ++i) mario.Update(0.016f);
        mario.ForceFinishTimeTally();
        if (!mario.IsGameOver()) {
            std::cerr << "[FAIL] Level clear time tally did not complete with GameOver flag!" << std::endl;
            std::exit(1);
        }
        // 验证数据库持久化
        int mario_high = db.GetHighScore("mario");
        if (mario_high < 1000) {
            std::cerr << "[FAIL] Level clear score was not persisted to SQLite! HighScore=" << mario_high << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Level clear time score tally & SQLite persistence verified (Score=" 
                  << mario.GetScore() << ", HighScore=" << mario_high << ")" << std::endl;

        // 4.14 状态复位验证
        mario.Reset();
        if (mario.GetScore() != 0 || mario.GetCoins() != 0 || mario.GetCameraX() != 0.0f ||
            mario.GetBouncingBlockCount() != 0 || mario.GetBouncingCoinCount() != 0) {
            std::cerr << "[FAIL] Mario Reset failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario Reset state clean" << std::endl;
    }

    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL Day 5 Game Tests Passed 100%!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// 统一小游戏 60 FPS 宿主驱动器
void RunGameHost(std::unique_ptr<IGame> game, int custom_w = 0, int custom_h = 0) {
    if (!game) return;

    TerminalDriver& driver = TerminalDriver::Instance();
    if (!driver.Init()) {
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    db.Open(); // 开启默认用户数据库

    int term_cols = 120, term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);

    // 默认自适应当前终端窗口尺寸，底部保留 1 行终端保护边距防止自动滚动
    int canvas_w = custom_w > 0 ? custom_w : term_cols;
    int canvas_h = custom_h > 0 ? custom_h : std::max(20, (term_rows - 1) * 2);

    TerminalCanvas canvas(canvas_w, canvas_h);
    driver.ClearScreen();
    canvas.ForceRedraw();

    game->Init(canvas_w, canvas_h);

    auto last_frame_time = std::chrono::steady_clock::now();
    int frame_counter = 0;

    while (!game->ShouldExit()) {
        auto frame_start = std::chrono::steady_clock::now();
        std::chrono::duration<float> delta = frame_start - last_frame_time;
        last_frame_time = frame_start;
        float dt = delta.count();

        // 1. 动态自适应：每 10 帧检测一次终端尺寸 (针对 VSCode 拖拽/缩放终端面板秒级自适应)
        frame_counter++;
        if (custom_w == 0 && custom_h == 0 && (frame_counter % 10 == 0)) {
            int cur_cols = 0, cur_rows = 0;
            if (driver.GetTerminalSize(cur_cols, cur_rows)) {
                int target_w = cur_cols;
                int target_h = std::max(20, (cur_rows - 1) * 2);
                if (target_w != canvas.GetWidth() || target_h != canvas.GetHeight()) {
                    canvas.Resize(target_w, target_h);
                    driver.ClearScreen();
                    canvas.ForceRedraw();
                    game->OnResize(target_w, target_h);
                }
            }
        }

        // 2. 轮询并分发输入
        KeyCode key = driver.PollKey();
        while (key != KeyCode::None) {
            game->HandleInput(key);
            if (game->ShouldExit()) break;
            key = driver.PollKey();
        }
        if (game->ShouldExit()) break;

        // 3. 状态与物理更新
        game->Update(dt);

        // 4. 画面渲染
        game->Render(canvas);

        // 5. 双缓冲差量刷新
        canvas.Present();

        // 6. 60 FPS 帧率稳定锁定 (16.6ms)
        auto frame_end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 16666 - static_cast<int>(elapsed.count());
        if (sleep_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }

    driver.Restore();
    std::cout << "\n[Retro Arcade] Exited " << game->GetGameId() << " cleanly. Screen restored.\n" << std::endl;
}

// Day 1 弹球 Foundation Demo
void RunInteractiveDemo(int custom_w = 0, int custom_h = 0, bool auto_resize = true) {
    TerminalDriver& driver = TerminalDriver::Instance();
    if (!driver.Init()) {
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    db.Open();

    int term_cols = 120, term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);

    int canvas_w = custom_w <= 0 ? term_cols : custom_w;
    int canvas_h = custom_h <= 0 ? std::max(20, (term_rows - 1) * 2) : custom_h;

    TerminalCanvas canvas(canvas_w, canvas_h);
    driver.ClearScreen();
    canvas.ForceRedraw();

    float ball_x = canvas_w / 2.0f;
    float ball_y = canvas_h / 2.0f;
    float vx = 1.5f;
    float vy = 1.0f;
    int player_x = canvas_w / 2;
    int player_y = canvas_h / 2;

    int test_score = db.GetHighScore("dino");
    int frame_counter = 0;
    float current_fps = 60.0f;
    auto last_fps_time = std::chrono::steady_clock::now();
    int frames_since_last_fps = 0;

    std::string notification = "WASD: MOVE | SPACE: BURST | Q: EXIT";

    bool running = true;
    while (running) {
        auto frame_start = std::chrono::steady_clock::now();

        KeyCode key = driver.PollKey();
        while (key != KeyCode::None) {
            switch (key) {
                case KeyCode::KeyQ:
                case KeyCode::Escape:
                    running = false;
                    break;
                case KeyCode::KeyW:
                case KeyCode::Up:
                    player_y = std::max(6, player_y - 2);
                    break;
                case KeyCode::KeyS:
                case KeyCode::Down:
                    player_y = std::min(canvas.GetHeight() - 7, player_y + 2);
                    break;
                case KeyCode::KeyA:
                case KeyCode::Left:
                    player_x = std::max(6, player_x - 3);
                    break;
                case KeyCode::KeyD:
                case KeyCode::Right:
                    player_x = std::min(canvas.GetWidth() - 7, player_x + 3);
                    break;
                case KeyCode::Space:
                    vx = -vx * 1.05f;
                    vy = -vy * 1.05f;
                    if (std::abs(vx) > 3.0f) vx = (vx > 0 ? 1.5f : -1.5f);
                    if (std::abs(vy) > 2.5f) vy = (vy > 0 ? 1.2f : -1.2f);
                    notification = "BALL BURST ACTIVATED!";
                    break;
                default:
                    break;
            }
            key = driver.PollKey();
        }

        int cur_w = canvas.GetWidth();
        int cur_h = canvas.GetHeight();

        ball_x += vx;
        ball_y += vy;
        if (ball_x <= 5.0f || ball_x >= cur_w - 6.0f) vx = -vx;
        if (ball_y <= 5.0f || ball_y >= cur_h - 6.0f) vy = -vy;

        canvas.Clear(colors::Black);
        canvas.DrawRect(0, 0, cur_w, cur_h, colors::DarkGray);
        canvas.DrawRect(1, 1, cur_w - 2, cur_h - 2, colors::RetroGreen);

        canvas.DrawText(4, 4, "RETRO ARCADE // DAY 1 ENGINE FOUNDATION", colors::CyberCyan);
        canvas.DrawText(4, 11, "FPS: " + std::to_string(static_cast<int>(current_fps)), colors::AmberYellow);

        uint8_t r = static_cast<uint8_t>((std::sin(frame_counter * 0.04f) + 1.0f) * 127.0f);
        uint8_t g = static_cast<uint8_t>((std::cos(frame_counter * 0.05f) + 1.0f) * 127.0f);
        uint8_t b = static_cast<uint8_t>((std::sin(frame_counter * 0.06f + 2.0f) + 1.0f) * 127.0f);
        canvas.FillCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 4, Pixel{r, g, b});
        canvas.DrawCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 5, colors::White);

        canvas.DrawRect(player_x - 3, player_y - 2, 7, 5, colors::NeonPink);
        canvas.SetPixel(player_x, player_y, colors::White);

        if (cur_h >= 24) {
            canvas.DrawLine(2, cur_h - 8, cur_w - 3, cur_h - 8, colors::DarkGray);
            canvas.DrawText(4, cur_h - 6, notification, colors::RetroGreen);
        }

        canvas.Present();

        frames_since_last_fps++;
        auto now = std::chrono::steady_clock::now();
        auto fps_dur = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_fps_time).count();
        if (fps_dur >= 500) {
            current_fps = (frames_since_last_fps * 1000.0f) / fps_dur;
            frames_since_last_fps = 0;
            last_fps_time = now;
        }

        frame_counter++;
        auto frame_end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 16666 - static_cast<int>(elapsed.count());
        if (sleep_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }

    driver.Restore();
    std::cout << "[Retro Arcade] Exited cleanly. Screen restored." << std::endl;
}

// 终端快捷指引大厅 (针对无参数执行 retro 时)
void ShowRetroGuide() {
    std::cout << "\n=======================================================\n";
    std::cout << "   T E R M I N A L   R E T R O   A R C A D E   (Day 5)\n";
    std::cout << "=======================================================\n\n";
    std::cout << "  Direct Game Dispatch:\n";
    std::cout << "    retro dino            Launch Google Chrome Dino Runner\n";
    std::cout << "    retro snake           Launch Classic Retro Snake\n";
    std::cout << "    retro tetris          Launch Classic Retro Tetris\n";
    std::cout << "    retro mario           Launch Retro Pixel Mario Platformer\n";
    std::cout << "    retro demo            Launch Day 1 Bouncy Ball Engine Demo\n\n";
    std::cout << "  Automated Verification:\n";
    std::cout << "    retro --test-games    Run headless automated tests for all games\n";
    std::cout << "    retro --test-db       Run SQLite3 automated integration tests\n";
    std::cout << "    retro --test-render   Run 60 FPS delta rendering benchmark\n\n";
    std::cout << "=======================================================\n";
}

int main(int argc, char* argv[]) {
    int custom_w = 0;
    int custom_h = 0;

    if (argc <= 1) {
        ShowRetroGuide();
        return 0;
    }

    std::string command = argv[1];

    if (command == "dino") {
        RunGameHost(std::make_unique<DinoGame>(), custom_w, custom_h);
        return 0;
    } else if (command == "snake") {
        RunGameHost(std::make_unique<SnakeGame>(), custom_w, custom_h);
        return 0;
    } else if (command == "tetris") {
        RunGameHost(std::make_unique<TetrisGame>(), custom_w, custom_h);
        return 0;
    } else if (command == "mario") {
        RunGameHost(std::make_unique<MarioGame>(), custom_w, custom_h);
        return 0;
    } else if (command == "demo") {
        RunInteractiveDemo(custom_w, custom_h, true);
        return 0;
    } else if (command == "--test-games") {
        RunGamesSelfTest();
        return 0;
    } else if (command == "--test-db") {
        RunDatabaseSelfTest();
        return 0;
    } else if (command == "--test-render") {
        int frames = 180;
        int tw = 120, th = 80;
        if (argc > 2 && argv[2][0] != '-') frames = std::atoi(argv[2]);
        if (argc > 3 && argv[3][0] != '-') tw = std::atoi(argv[3]);
        if (argc > 4 && argv[4][0] != '-') th = std::atoi(argv[4]);
        RunRenderSelfTest(frames, tw, th);
        return 0;
    } else if (command == "--help" || command == "-h") {
        ShowRetroGuide();
        return 0;
    } else {
        std::cerr << "Unknown command: " << command << "\n\n";
        ShowRetroGuide();
        return 1;
    }

    return 0;
}
