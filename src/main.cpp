#include "engine/TerminalDriver.h"
#include "engine/TerminalCanvas.h"
#include "engine/Color.h"
#include "db/LocalDatabase.h"

#include <iostream>
#include <chrono>
#include <thread>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>

using namespace retro;

void RunDatabaseSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 1] Running LocalDatabase Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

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

        // Draw border
        canvas.DrawRect(0, 0, canvas.GetWidth(), canvas.GetHeight(), colors::DarkGray);
        canvas.DrawRect(2, 2, canvas.GetWidth() - 4, canvas.GetHeight() - 4, colors::CyberCyan);

        // Update ball physics
        ball_x += vx;
        ball_y += vy;
        if (ball_x <= 6 || ball_x >= canvas.GetWidth() - 7) vx = -vx;
        if (ball_y <= 6 || ball_y >= canvas.GetHeight() - 7) vy = -vy;

        // Draw bouncy colorful ball
        uint8_t r = static_cast<uint8_t>((std::sin(frame * 0.05f) + 1.0f) * 127.0f);
        uint8_t g = static_cast<uint8_t>((std::cos(frame * 0.07f) + 1.0f) * 127.0f);
        uint8_t b = static_cast<uint8_t>((std::sin(frame * 0.03f + 1.5f) + 1.0f) * 127.0f);
        Pixel ball_color{r, g, b};

        canvas.FillCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 4, ball_color);
        canvas.DrawCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 5, colors::White);

        // Draw HUD Text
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

void RunInteractiveDemo(int custom_w = 0, int custom_h = 0, bool auto_resize = true) {
    TerminalDriver& driver = TerminalDriver::Instance();
    if (!driver.Init()) {
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return;
    }

    LocalDatabase& db = LocalDatabase::Instance();
    db.Open(); // Open default user db

    // Determine initial dimensions
    int term_cols = 120;
    int term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);

    int canvas_w = custom_w;
    int canvas_h = custom_h;

    if (canvas_w <= 0 || canvas_h <= 0) {
        // Auto-fit terminal: leave 1 row safety margin at bottom to prevent auto-scroll
        canvas_w = term_cols;
        canvas_h = std::max(20, (term_rows - 1) * 2);
    }

    TerminalCanvas canvas(canvas_w, canvas_h);
    driver.ClearScreen();
    canvas.ForceRedraw();

    float ball_x = canvas_w / 2.0f;
    float ball_y = canvas_h / 2.0f;
    float vx = 1.5f;
    float vy = 1.0f;

    // Player cursor
    int player_x = canvas_w / 2;
    int player_y = canvas_h / 2;

    int test_score = db.GetHighScore("dino");
    int frame_counter = 0;
    float current_fps = 60.0f;
    auto last_fps_time = std::chrono::steady_clock::now();
    int frames_since_last_fps = 0;

    std::string notification = "WASD/ARROWS: MOVE | SPACE: BURST | S: SAVE | Q: EXIT";

    bool running = true;
    while (running) {
        auto frame_start = std::chrono::steady_clock::now();

        // 1. Process Input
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
                    notification = "BALL SPEED BURST ACTIVATED!";
                    break;
                case KeyCode::KeyR:
                    test_score += 100;
                    db.SaveScore("dino", test_score, 1);
                    notification = "SAVED NEW SCORE: " + std::to_string(test_score);
                    break;
                default:
                    break;
            }
            key = driver.PollKey();
        }

        // Check for terminal resize every 15 frames (if auto-sizing is active)
        if (auto_resize && (frame_counter % 15 == 0)) {
            int current_cols = 0, current_rows = 0;
            if (driver.GetTerminalSize(current_cols, current_rows)) {
                int target_w = current_cols;
                int target_h = std::max(20, (current_rows - 1) * 2);
                if (target_w != canvas.GetWidth() || target_h != canvas.GetHeight()) {
                    canvas.Resize(target_w, target_h);
                    driver.ClearScreen();
                    ball_x = std::clamp(ball_x, 6.0f, static_cast<float>(target_w - 7));
                    ball_y = std::clamp(ball_y, 6.0f, static_cast<float>(target_h - 7));
                    player_x = std::clamp(player_x, 6, target_w - 7);
                    player_y = std::clamp(player_y, 6, target_h - 7);
                    notification = "RESIZED TO: " + std::to_string(target_w) + "x" + std::to_string(target_h);
                }
            }
        }

        int cur_w = canvas.GetWidth();
        int cur_h = canvas.GetHeight();

        // 2. Physics & Logic Update
        ball_x += vx;
        ball_y += vy;

        if (ball_x <= 5.0f) {
            ball_x = 5.0f;
            vx = -vx;
        } else if (ball_x >= cur_w - 6.0f) {
            ball_x = cur_w - 6.0f;
            vx = -vx;
        }

        if (ball_y <= 5.0f) {
            ball_y = 5.0f;
            vy = -vy;
        } else if (ball_y >= cur_h - 6.0f) {
            ball_y = cur_h - 6.0f;
            vy = -vy;
        }

        // 3. Render
        canvas.Clear(colors::Black);

        // Outer Frame
        canvas.DrawRect(0, 0, cur_w, cur_h, colors::DarkGray);
        canvas.DrawRect(1, 1, cur_w - 2, cur_h - 2, colors::RetroGreen);

        // Header Title
        std::string title = cur_w >= 70 ? "RETRO ARCADE // DAY 1 ENGINE FOUNDATION" : "RETRO ARCADE D1";
        canvas.DrawText(4, 4, title, colors::CyberCyan);

        // Subheader stats
        canvas.DrawText(4, 11, "FPS: " + std::to_string(static_cast<int>(current_fps)), colors::AmberYellow);
        canvas.DrawText(25, 11, "CANVAS: " + std::to_string(cur_w) + "x" + std::to_string(cur_h), colors::LightGray);

        if (cur_w >= 85) {
            canvas.DrawText(cur_w - 32, 11, "HIGH: " + std::to_string(db.GetHighScore("dino")), colors::CoinGold);
        }

        // Grid lines for retro aesthetic
        for (int gy = 20; gy < cur_h - 10; gy += 10) {
            canvas.DrawLine(2, gy, cur_w - 3, gy, Pixel{15, 25, 35});
        }
        for (int gx = 10; gx < cur_w - 3; gx += 15) {
            canvas.DrawLine(gx, 20, gx, cur_h - 10, Pixel{15, 25, 35});
        }

        // Bouncing Colorful Ball
        uint8_t r = static_cast<uint8_t>((std::sin(frame_counter * 0.04f) + 1.0f) * 127.0f);
        uint8_t g = static_cast<uint8_t>((std::cos(frame_counter * 0.05f) + 1.0f) * 127.0f);
        uint8_t b = static_cast<uint8_t>((std::sin(frame_counter * 0.06f + 2.0f) + 1.0f) * 127.0f);
        canvas.FillCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 4, Pixel{r, g, b});
        canvas.DrawCircle(static_cast<int>(ball_x), static_cast<int>(ball_y), 5, colors::White);

        // Interactive Player Cursor
        canvas.DrawRect(player_x - 3, player_y - 2, 7, 5, colors::NeonPink);
        canvas.SetPixel(player_x, player_y, colors::White);

        // Bottom Notification Bar
        if (cur_h >= 24) {
            canvas.DrawLine(2, cur_h - 8, cur_w - 3, cur_h - 8, colors::DarkGray);
            std::string disp_notice = notification;
            if (cur_w < 65 && disp_notice.size() > 20) {
                disp_notice = "WASD: MOVE | Q: EXIT";
            }
            canvas.DrawText(4, cur_h - 6, disp_notice, colors::RetroGreen);
        }

        // Present Delta Buffer to Terminal
        canvas.Present();

        // 4. Frame rate timing & FPS Calculation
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

int main(int argc, char* argv[]) {
    int custom_w = 0;
    int custom_h = 0;
    bool auto_resize = true;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--test-db") {
            RunDatabaseSelfTest();
            return 0;
        } else if (arg == "--test-render") {
            int frames = 180;
            int tw = 120, th = 80;
            if (i + 1 < argc && argv[i + 1][0] != '-') frames = std::atoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != '-') tw = std::atoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != '-') th = std::atoi(argv[++i]);
            RunRenderSelfTest(frames, tw, th);
            return 0;
        } else if (arg == "--fixed") {
            custom_w = 120;
            custom_h = 80;
            auto_resize = false;
        } else if (arg == "-w" || arg == "--width") {
            if (i + 1 < argc) {
                custom_w = std::atoi(argv[++i]);
                auto_resize = false;
            }
        } else if (arg == "-h" || arg == "--height") {
            if (i + 1 < argc) {
                custom_h = std::atoi(argv[++i]);
                auto_resize = false;
            }
        } else if (arg == "--size") {
            if (i + 1 < argc) {
                std::string s = argv[++i];
                auto pos = s.find('x');
                if (pos == std::string::npos) pos = s.find('X');
                if (pos != std::string::npos) {
                    custom_w = std::atoi(s.substr(0, pos).c_str());
                    custom_h = std::atoi(s.substr(pos + 1).c_str());
                    auto_resize = false;
                }
            }
        } else if (arg == "--help") {
            std::cout << "Retro Arcade - Day 1 Foundation Demo" << std::endl;
            std::cout << "Usage:" << std::endl;
            std::cout << "  retro                     Auto-detect terminal size & dynamic adaptation" << std::endl;
            std::cout << "  retro --fixed             Run in fixed standard 120x80 size" << std::endl;
            std::cout << "  retro --size 80x50        Run in custom 80x50 size (or -w 80 -h 50)" << std::endl;
            std::cout << "  retro --test-db           Run SQLite3 database automated tests" << std::endl;
            std::cout << "  retro --test-render       Run 60 FPS delta rendering benchmark" << std::endl;
            return 0;
        }
    }

    RunInteractiveDemo(custom_w, custom_h, auto_resize);
    return 0;
}
