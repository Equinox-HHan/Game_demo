#include "engine/TerminalDriver.h"
#include "engine/TerminalCanvas.h"
#include "engine/Color.h"
#include "engine/UiTheme.h"
#include "engine/TerminalFont.h"
#include "engine/I18n.h"
#include "engine/RetroAudio.h"
#include "engine/KeyBindings.h"
#include "engine/GhostReplay.h"
#include "engine/GameplayConfig.h"
#include "engine/ShopSystem.h"
#include "ui/UiKit.h"
#include "ui/FontCheckOverlay.h"
#include "ui/SettingsOverlay.h"
#include "ui/ShopOverlay.h"
#include "ui/LeaderboardCenter.h"
#include "ui/ManualOverlay.h"
#include "ui/BossScreen.h"
#include "db/LocalDatabase.h"
#include "db/CloudSyncWorker.h"
#include "db/sqlite3.h"
#include "lobby/AsciiLobby.h"
#include "games/IGame.h"
#include "games/dino/DinoGame.h"
#include "games/snake/SnakeGame.h"
#include "games/tetris/TetrisGame.h"
#include "games/mario/MarioGame.h"

#include <iostream>
#include <fstream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <cmath>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <cctype>
#include <memory>
#include <filesystem>

using namespace retro;

namespace {

void CleanupSqliteTestFiles(const std::string& db_path) {
    std::remove(db_path.c_str());
    std::remove((db_path + "-wal").c_str());
    std::remove((db_path + "-shm").c_str());
}

struct ScopedIgnoreEnvEndpoint {
    bool prev = false;
    explicit ScopedIgnoreEnvEndpoint(bool ignore = true) {
        prev = CloudSyncWorker::Instance().IsIgnoringEnvEndpointForTests();
        CloudSyncWorker::Instance().SetIgnoreEnvEndpointForTests(ignore);
    }
    ~ScopedIgnoreEnvEndpoint() {
        CloudSyncWorker::Instance().SetIgnoreEnvEndpointForTests(prev);
    }
};

} // namespace

// v1.0.2 Task 1: UTF-8 双列宽画布、震屏与 CRT 扫描线自动化自测
void RunCanvasUtf8SelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.0.2] Running Canvas UTF-8 & Effects Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 1. UTF-8 列宽与安全截断验证
    if (DisplayWidthUtf8("ABC") != 3 || DisplayWidthUtf8("中A文") != 5) {
        std::cerr << "[FAIL] DisplayWidthUtf8 calculation mismatch!" << std::endl;
        std::exit(1);
    }
    std::string trunc = TruncateUtf8Cols("超级马里奥关卡", 7);
    if (DisplayWidthUtf8(trunc) > 7 || trunc.empty()) {
        std::cerr << "[FAIL] TruncateUtf8Cols exceeded column limit: " << trunc << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] UTF-8 display width & safe truncation verified (" << trunc << ", cols=" << DisplayWidthUtf8(trunc) << ")" << std::endl;

    // 2. 双列宽写入、右半占位与覆盖联动清除验证
    TerminalCanvas canvas(40, 20);
    canvas.Clear(colors::Black);
    canvas.DrawTextRow(2, 1, "中文A", colors::White);
    TextGlyph g2 = canvas.GetTextGlyph(2, 1);
    TextGlyph g3 = canvas.GetTextGlyph(3, 1);
    TextGlyph g4 = canvas.GetTextGlyph(4, 1);
    TextGlyph g5 = canvas.GetTextGlyph(5, 1);
    TextGlyph g6 = canvas.GetTextGlyph(6, 1);
    if (g2.width != 2 || !g3.is_continuation || g4.width != 2 || !g5.is_continuation || g6.width != 1 || g6.utf8[0] != 'A') {
        std::cerr << "[FAIL] CJK double-width cell layout invalid!" << std::endl;
        std::exit(1);
    }
    // 覆盖宽字符右半列时必须联动清除其左半首列，杜绝残影
    canvas.DrawTextRow(3, 1, "X", colors::CyberCyan);
    if (canvas.GetTextGlyph(2, 1).HasText() || canvas.GetTextGlyph(3, 1).utf8[0] != 'X') {
        std::cerr << "[FAIL] Overwriting CJK trailing cell did not clear paired leading cell!" << std::endl;
        std::exit(1);
    }
    // 右边缘不足 2 列时禁止拆字
    canvas.DrawTextRow(39, 2, "中", colors::White);
    if (canvas.GetTextGlyph(39, 2).HasText()) {
        std::cerr << "[FAIL] CJK wide glyph should not split across canvas right boundary!" << std::endl;
        std::exit(1);
    }
    // 覆盖弹窗区域 FillRect 必须联动清空底层文本网格（杜绝说明书/设置层与背景文字重叠乱码）
    canvas.DrawTextRow(4, 3, "底层背景汉字TEST", colors::White);
    canvas.FillRect(4, 6, 12, 4, colors::Black);
    for (int col = 4; col < 16; ++col) {
        if (canvas.GetTextGlyph(col, 3).HasText()) {
            std::cerr << "[FAIL] FillRect did not clear underlying text_grid_ at col=" << col << "!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] CJK wide glyph pairing, overwrite cleanup, FillRect text clear & right-edge guard verified" << std::endl;

    // 3. 震屏与 CRT 扫描线状态验证
    canvas.SetScanlines(true);
    if (!canvas.IsScanlinesEnabled()) {
        std::cerr << "[FAIL] CRT scanlines toggle failed!" << std::endl;
        std::exit(1);
    }
    TerminalCanvas::RequestGlobalShake(2, 0.12f);
    canvas.UpdateEffects(0.016f);
    if (std::abs(canvas.GetShakeOffsetX()) > 2 || std::abs(canvas.GetShakeOffsetY()) > 2) {
        std::cerr << "[FAIL] Screen shake offset out of bounds!" << std::endl;
        std::exit(1);
    }
    canvas.UpdateEffects(0.20f);
    if (canvas.GetShakeOffsetX() != 0 || canvas.GetShakeOffsetY() != 0) {
        std::cerr << "[FAIL] Screen shake did not decay back to zero!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Screen shake decay & CRT scanlines toggle verified" << std::endl;
}

// v1.0.2 Task 2: 默认跟随系统的中英文切换与词典完整性自测
void RunI18nSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.0.2] Running I18n Bilingual Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_i18n_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_i18n_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_i18n_arcade.db!" << std::endl;
        std::exit(1);
    }

    I18n& i18n = I18n::Instance();
    i18n.LoadFromDatabase();
    if (i18n.GetPreference() != LangPreference::Auto ||
        i18n.GetLanguage() != i18n.DetectSystemLanguage()) {
        std::cerr << "[FAIL] Fresh DB did not default to Auto/System language!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Default Auto OS-locale resolution verified ("
              << (i18n.IsZh() ? "ZH" : "EN") << ")" << std::endl;

    // 校验所有 TextId 在中英文下均非空
    i18n.SetPreference(LangPreference::En, true);
    for (size_t i = 0; i < static_cast<size_t>(TextId::Count); ++i) {
        const char* s = i18n.Tr(static_cast<TextId>(i));
        if (!s || s[0] == '\0') {
            std::cerr << "[FAIL] Empty EN string at TextId=" << i << std::endl;
            std::exit(1);
        }
    }
    i18n.SetPreference(LangPreference::Zh, true);
    for (size_t i = 0; i < static_cast<size_t>(TextId::Count); ++i) {
        const char* s = i18n.Tr(static_cast<TextId>(i));
        if (!s || s[0] == '\0') {
            std::cerr << "[FAIL] Empty ZH string at TextId=" << i << std::endl;
            std::exit(1);
        }
    }
    if (db.GetConfig("lang") != "zh") {
        std::cerr << "[FAIL] Language preference did not persist to SQLite!" << std::endl;
        std::exit(1);
    }
    i18n.ToggleLanguage(true);
    if (i18n.GetLanguage() != Language::En || db.GetConfig("lang") != "en") {
        std::cerr << "[FAIL] ToggleLanguage failed!" << std::endl;
        std::exit(1);
    }
    i18n.SetPreference(LangPreference::Auto, true);
    db.Close();
    std::remove("test_i18n_arcade.db");
    std::cout << "[PASS] All EN/ZH dictionary entries & SQLite persistence verified ("
              << static_cast<size_t>(TextId::Count) << " keys)" << std::endl;
}

// v1.0.2 Task 3: 零依赖 8-bit 合成音效引擎无头安全自测
void RunAudioSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.0.2] Running RetroAudio 8-Bit Synth Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_audio_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_audio_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_audio_arcade.db!" << std::endl;
        std::exit(1);
    }

    RetroAudio& audio = RetroAudio::Instance();
    audio.Init();
    if (!audio.IsSynthesized()) {
        std::cerr << "[FAIL] RetroAudio failed to synthesize 8-bit PCM clips!" << std::endl;
        std::exit(1);
    }
    for (size_t i = 0; i < static_cast<size_t>(SfxId::Count); ++i) {
        if (audio.GetClipSampleCount(static_cast<SfxId>(i)) == 0) {
            std::cerr << "[FAIL] Empty PCM clip for SfxId=" << i << std::endl;
            std::exit(1);
        }
    }
    audio.Play(SfxId::Coin);
    audio.Play(SfxId::Jump);

    audio.SetMuted(true, true);
    if (!audio.IsMuted() || db.GetConfig("audio_muted") != "1") {
        std::cerr << "[FAIL] RetroAudio mute persistence failed!" << std::endl;
        std::exit(1);
    }
    audio.ToggleMute(true);
    if (audio.IsMuted() || db.GetConfig("audio_muted") != "0") {
        std::cerr << "[FAIL] RetroAudio unmute toggle failed!" << std::endl;
        std::exit(1);
    }
    audio.Shutdown();
    db.Close();
    std::remove("test_audio_arcade.db");
    std::cout << "[PASS] 8-bit PCM synthesis (" << static_cast<size_t>(SfxId::Count)
              << " clips), headless playback & mute persistence verified" << std::endl;
}

// v1.0.2 Task 4: 全键位驱动、自定义改键、冲突互换与 SQLite 持久化自测
void RunKeyBindingsSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.0.2] Running KeyBindings & Custom Rebind Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_keys_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_keys_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_keys_arcade.db!" << std::endl;
        std::exit(1);
    }

    KeyBindings& kb = KeyBindings::Instance();
    kb.ResetToDefaults(true);

    // 1. 保留键拦截验证
    auto res_esc = kb.Rebind(ActionId::ActionPrimary, KeyCode::Escape, true);
    auto res_q = kb.Rebind(ActionId::ActionPrimary, KeyCode::KeyQ, true);
    if (res_esc.status != RebindStatus::ReservedKey || res_q.status != RebindStatus::ReservedKey) {
        std::cerr << "[FAIL] Reserved keys (ESC/Q) were not rejected!" << std::endl;
        std::exit(1);
    }

    // 2. 改键为未占用键 K 并验证 Dino 响应自定义跳跃键
    auto res_k = kb.Rebind(ActionId::ActionPrimary, KeyCode::KeyK, true);
    if (res_k.status != RebindStatus::Updated || !kb.Matches(KeyCode::KeyK, ActionId::ActionPrimary)) {
        std::cerr << "[FAIL] Rebinding ActionPrimary to KeyK failed!" << std::endl;
        std::exit(1);
    }
    DinoGame dino;
    dino.Init(120, 80);
    dino.HandleInput(KeyCode::KeyK);
    dino.Update(0.016f);
    if (dino.GetDinoState() != DinoState::Jumping) {
        std::cerr << "[FAIL] DinoGame did not respond to custom rebound Jump key K!" << std::endl;
        std::exit(1);
    }

    // 3. 冲突自动互换验证：把 Pause (默认 P) 改绑到当前已被 ActionPrimary 占用的 K
    auto res_swap = kb.Rebind(ActionId::Pause, KeyCode::KeyK, true);
    if (res_swap.status != RebindStatus::Swapped ||
        res_swap.swapped_with != ActionId::ActionPrimary ||
        kb.GetKey(ActionId::Pause) != KeyCode::KeyK ||
        kb.GetKey(ActionId::ActionPrimary) != KeyCode::KeyP) {
        std::cerr << "[FAIL] Conflict auto-swap failed!" << std::endl;
        std::exit(1);
    }

    // 4. SQLite 重载持久性验证
    kb.ResetToDefaults(false); // 仅清内存不落盘
    kb.LoadFromDatabase();
    if (kb.GetKey(ActionId::Pause) != KeyCode::KeyK || kb.GetKey(ActionId::ActionPrimary) != KeyCode::KeyP) {
        std::cerr << "[FAIL] KeyBindings did not reload persisted bindings from SQLite!" << std::endl;
        std::exit(1);
    }

    // 5. 恢复默认按键（确保不污染后续回归测试）
    kb.ResetToDefaults(true);
    if (kb.GetKey(ActionId::ActionPrimary) != KeyCode::Space || kb.GetKey(ActionId::Pause) != KeyCode::KeyP) {
        std::cerr << "[FAIL] ResetToDefaults failed!" << std::endl;
        std::exit(1);
    }

    db.Close();
    std::remove("test_keys_arcade.db");
    std::cout << "[PASS] Key rebinding, reserved-key guard, conflict swap, Dino routing & SQLite reload verified" << std::endl;
}

// v1.0.2 Task 5: 设置面板、动态按键说明书与摸鱼老板键覆盖层自测
void RunOverlaysSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.0.2] Running Settings, Manual & BossScreen Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_overlays_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_overlays_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_overlays_arcade.db!" << std::endl;
        std::exit(1);
    }

    TerminalCanvas canvas(100, 56);
    KeyBindings& kb = KeyBindings::Instance();
    kb.ResetToDefaults(true);
    I18n::Instance().SetPreference(LangPreference::Zh, true);

    // 1. SettingsOverlay 改键、CRT 切换与渲染验证
    SettingsOverlay settings;
    settings.Open();
    settings.SelectRow(SettingsOverlay::RowScanlines); // CRT Scanlines 行
    settings.HandleInput(KeyCode::Enter, canvas);
    if (!canvas.IsScanlinesEnabled() || db.GetConfig("crt_scanlines") != "1") {
        std::cerr << "[FAIL] SettingsOverlay CRT scanlines toggle failed!" << std::endl;
        std::exit(1);
    }
    // 选中 ActionPrimary 行 并改绑为 KeyJ
    settings.SelectRow(SettingsOverlay::kPrefRowCount + static_cast<int>(ActionId::ActionPrimary));
    settings.HandleInput(KeyCode::Enter, canvas);
    if (!settings.IsCapturingKey()) {
        std::cerr << "[FAIL] SettingsOverlay did not enter key capture mode!" << std::endl;
        std::exit(1);
    }
    settings.HandleInput(KeyCode::KeyJ, canvas);
    if (settings.IsCapturingKey() || kb.GetKey(ActionId::ActionPrimary) != KeyCode::KeyJ) {
        std::cerr << "[FAIL] SettingsOverlay key capture rebind to J failed!" << std::endl;
        std::exit(1);
    }
    settings.Update(0.05f);
    settings.Render(canvas);
    settings.HandleInput(KeyCode::Escape, canvas);
    if (settings.IsOpen()) {
        std::cerr << "[FAIL] SettingsOverlay did not close on Escape!" << std::endl;
        std::exit(1);
    }

    // 2. ManualOverlay 动态反映最新自定义按键（验证 Mario 说明书包含 [J]）
    ManualOverlay manual;
    manual.Open("mario");
    auto lines = manual.BuildLines();
    bool found_custom_j = false;
    for (const auto& l : lines) {
        if (l.text.find("[J]") != std::string::npos) {
            found_custom_j = true;
            break;
        }
    }
    if (!found_custom_j) {
        std::cerr << "[FAIL] ManualOverlay did not dynamically display rebound key [J]!" << std::endl;
        std::exit(1);
    }
    manual.Render(canvas);
    manual.HandleInput(KeyCode::KeyO); // 跳转设置请求
    if (manual.IsOpen() || !manual.ConsumeOpenSettingsRequest()) {
        std::cerr << "[FAIL] ManualOverlay OpenSettings jump failed!" << std::endl;
        std::exit(1);
    }

    // 3. BossScreen 伪装屏状态与渲染验证
    BossScreen boss;
    boss.Activate();
    if (!boss.IsActive()) {
        std::cerr << "[FAIL] BossScreen failed to activate!" << std::endl;
        std::exit(1);
    }
    boss.Update(0.6f);
    boss.Render(canvas);
    boss.Deactivate();
    if (boss.IsActive()) {
        std::cerr << "[FAIL] BossScreen failed to deactivate!" << std::endl;
        std::exit(1);
    }

    // 恢复默认键位与环境
    kb.ResetToDefaults(true);
    I18n::Instance().SetPreference(LangPreference::Auto, true);
    db.Close();
    std::remove("test_overlays_arcade.db");
    std::cout << "[PASS] SettingsOverlay (CRT + live rebind), dynamic ManualOverlay ([J] in Mario) & BossScreen verified" << std::endl;
}

// Day 1 数据库自动化自测
void RunDatabaseSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 1] Running LocalDatabase Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 清理旧的测试数据库，保证测试幂等可重复执行
    CleanupSqliteTestFiles("test_arcade.db");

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
    CleanupSqliteTestFiles("test_arcade.db");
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

    CleanupSqliteTestFiles("test_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_arcade.db for games self-test!" << std::endl;
        std::exit(1);
    }

    // 1. Google Dino Runner 无头逻辑自测
    std::cout << "[TEST] 1. DinoGame Dynamics & Collision..." << std::endl;
    {
        DinoGame dino;
        dino.Init(120, 80);

        if (dino.GetDinoState() != DinoState::Running || dino.GetDinoY() != 0.0f) {
            std::cerr << "[FAIL] Dino did not start in grounded running state!" << std::endl;
            std::exit(1);
        }

        // 测试起跳动力学与实测顶点高度
        dino.SimulateJump();
        dino.Update(0.016f); // 1 帧
        if (dino.GetDinoY() <= 0.0f || dino.GetDinoState() != DinoState::Jumping) {
            std::cerr << "[FAIL] Dino jump physics did not elevate Y coordinate! Y=" << dino.GetDinoY() << std::endl;
            std::exit(1);
        }
        float dino_peak_y = dino.GetDinoY();
        for (int i = 0; i < 90; ++i) {
            dino.Update(0.016f);
            dino_peak_y = std::max(dino_peak_y, dino.GetDinoY());
        }
        if (dino.GetDinoY() != 0.0f || dino.GetDinoState() != DinoState::Running || dino_peak_y < 21.0f) {
            std::cerr << "[FAIL] Dino jump peak or landing invalid! Peak=" << dino_peak_y << ", Y=" << dino.GetDinoY() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Dino jump arc & landing verified (peak=" << dino_peak_y << "px)" << std::endl;

        // 逐一仿真验证：单一跳跃可无伤跳过全部三类地面仙人掌障碍物
        auto verifyJumpClear = [&](ObstacleType type, float spawn_x, const char* name) {
            dino.Reset();
            dino.ForceClearObstacles();
            dino.ForceSpawnObstacle(type, spawn_x);
            dino.SimulateJump();
            for (int f = 0; f < 60; ++f) {
                dino.Update(0.016f);
                if (dino.IsGameOver()) {
                    std::cerr << "[FAIL] Dino collided while jumping over " << name << " at frame " << f << "!" << std::endl;
                    std::exit(1);
                }
            }
            if (dino.GetDinoY() != 0.0f) {
                std::cerr << "[FAIL] Dino did not land after clearing " << name << "!" << std::endl;
                std::exit(1);
            }
        };
        verifyJumpClear(ObstacleType::CactusSingle, dino.GetDinoX() + 18.0f, "CactusSingle");
        verifyJumpClear(ObstacleType::CactusDouble, dino.GetDinoX() + 15.5f, "CactusDouble");
        verifyJumpClear(ObstacleType::CactusTall,   dino.GetDinoX() + 17.5f, "CactusTall");
        std::cout << "  [PASS] Dino single-jump clearance verified for all ground obstacles (Single/Double/Tall)" << std::endl;

        // 验证翼龙高度判定：低飞翼龙下蹲安全通过，高飞翼龙站立直过
        dino.Reset();
        dino.ForceClearObstacles();
        dino.ForceSpawnObstacle(ObstacleType::BirdLow, dino.GetDinoX() + 20.0f);
        for (int f = 0; f < 45; ++f) {
            dino.SimulateDuck();
            dino.Update(0.016f);
            if (dino.IsGameOver()) {
                std::cerr << "[FAIL] Ducking Dino was hit by BirdLow at frame " << f << "!" << std::endl;
                std::exit(1);
            }
        }
        dino.Reset();
        dino.ForceClearObstacles();
        dino.ForceSpawnObstacle(ObstacleType::BirdHigh, dino.GetDinoX() + 20.0f);
        for (int f = 0; f < 45; ++f) {
            dino.Update(0.016f);
            if (dino.IsGameOver()) {
                std::cerr << "[FAIL] Running Dino was hit by BirdHigh at frame " << f << "!" << std::endl;
                std::exit(1);
            }
        }
        std::cout << "  [PASS] Dino BirdLow (duck-clear) & BirdHigh (run-clear) altitudes verified" << std::endl;

        // 测试下蹲俯冲状态
        dino.Reset();
        dino.ForceClearObstacles();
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

        // 测试 P 键暂停与恢复一致性 (v1.0.2 修复)
        snake.HandleInput(KeyCode::KeyP);
        GridPoint paused_head = snake.GetHeadPos();
        snake.Update(0.25f);
        if (snake.GetHeadPos() != paused_head) {
            std::cerr << "[FAIL] Snake KeyP pause did not freeze movement!" << std::endl;
            std::exit(1);
        }
        snake.HandleInput(KeyCode::KeyP);
        std::cout << "  [PASS] Snake KeyP pause/resume verified" << std::endl;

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

        // 验证 Hold 暂存机制与同回合单次锁存
        tetris.Reset();
        TetrominoType first_piece = tetris.GetCurrentPieceType();
        tetris.HandleInput(KeyCode::KeyC); // 首次 Hold：暂存 first_piece 并弹出下一块
        TetrominoType after_first_hold = tetris.GetCurrentPieceType();
        if (after_first_hold == first_piece) {
            std::cerr << "[FAIL] Tetris Hold failed to swap out initial piece!" << std::endl;
            std::exit(1);
        }
        tetris.HandleInput(KeyCode::KeyC); // 同回合连续按 C 必须被锁定忽略
        if (tetris.GetCurrentPieceType() != after_first_hold) {
            std::cerr << "[FAIL] Tetris Hold single-swap lock broken! Swapped back on same turn!" << std::endl;
            std::exit(1);
        }
        tetris.SimulateHardDrop(); // 落块锁定后解锁下一回合 Hold
        tetris.HandleInput(KeyCode::KeyC);
        if (tetris.GetCurrentPieceType() != first_piece) {
            std::cerr << "[FAIL] Tetris Hold did not unlock after piece lock!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris Hold piece & single-swap lock verified" << std::endl;

        // 验证 Game Over 堆叠、0 分不误判新纪录与数据库记录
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
        if (tetris.GetReport().is_new_record) {
            std::cerr << "[FAIL] Tetris 0-score GameOver falsely triggered is_new_record!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris spawn blockage GameOver & zero-score record guard verified" << std::endl;

        // 验证 Reset 状态复原
        tetris.Reset();
        if (tetris.GetScore() != 0 || tetris.GetLinesCleared() != 0 || tetris.IsGameOver()) {
            std::cerr << "[FAIL] Tetris Reset failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Tetris Reset state clean" << std::endl;
    }

    // 4. Pixel Mario Platformer 全链路无头逻辑与物理自测 (8x8 重构 + 防刷分 + 高摩擦 + 9 类排雷 + 全程通关仿真)
    std::cout << "[TEST] 4. MarioGame LevelMap, High-Friction Physics, Anti-Exploit & End-to-End..." << std::endl;
    {
        MarioGame mario;
        mario.Init(120, 80);

        const LevelMap& map = mario.GetLevelMap();
        const float ts = static_cast<float>(mario_physics::kTileSize);
        const float ground_y = map.GetGroundTopY();
        const float mario_ground_y = ground_y - mario_physics::kMarioH;

        // 4.1 关卡解析验证 (160x14 @ 8x8 = 1280x112)
        if (map.GetCols() != 160 || map.GetRows() != 14 ||
            map.GetWidthPixels() != 160 * mario_physics::kTileSize ||
            map.GetHeightPixels() != 14 * mario_physics::kTileSize) {
            std::cerr << "[FAIL] Mario LevelMap dimensions invalid: " << map.GetCols() << "x" << map.GetRows() << std::endl;
            std::exit(1);
        }
        if (!map.IsSolid(0, map.GetGroundRow()) || map.IsSolid(0, 0) ||
            !LevelMap::IsTileSolid(TileType::BrickCracked)) {
            std::cerr << "[FAIL] Mario LevelMap solid tile logic error!" << std::endl;
            std::exit(1);
        }
        if (map.GetEntitySpawns().size() < 6) {
            std::cerr << "[FAIL] Mario LevelMap entity spawns insufficient: " << map.GetEntitySpawns().size() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario LevelMap 8x8 ASCII parsing verified (" << map.GetCols() << "x" << map.GetRows()
                  << ", " << map.GetWidthPixels() << "x" << map.GetHeightPixels()
                  << "px, Entities=" << map.GetEntitySpawns().size() << ")" << std::endl;

        // 4.2 初始接地状态验证
        mario.Update(0.016f);
        if (!mario.IsGrounded() || std::abs(mario.GetMarioY() - mario_ground_y) > 0.05f) {
            std::cerr << "[FAIL] Mario should start grounded on terrain! Y=" << mario.GetMarioY()
                      << ", expected=" << mario_ground_y << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario grounded terrain placement verified (Y=" << mario.GetMarioY() << ")" << std::endl;

        // 4.3 起跳冲量、可变跳跃曲线与自然比例高度验证 (~4.5 格 / ~3.6 倍身高，告别浮空超跳)
        mario.SimulateJump();
        float vy_full = mario.GetMarioVy();
        if (vy_full >= 0.0f || mario.IsGrounded()) {
            std::cerr << "[FAIL] Mario jump impulse failed! Vy=" << vy_full << std::endl;
            std::exit(1);
        }
        mario.SimulateJumpRelease();
        float vy_cutoff = mario.GetMarioVy();
        if (std::abs(vy_cutoff - vy_full * mario_physics::kJumpCutoffFactor) > 0.01f) {
            std::cerr << "[FAIL] Mario jump cutoff factor failed! vy_cutoff=" << vy_cutoff
                      << ", expected=" << vy_full * mario_physics::kJumpCutoffFactor << std::endl;
            std::exit(1);
        }
        float short_min_y = mario_ground_y;
        for (int i = 0; i < 80; ++i) {
            mario.Update(0.016f);
            short_min_y = std::min(short_min_y, mario.GetMarioY());
        }
        if (!mario.IsGrounded() || mario.GetMarioVy() != 0.0f) {
            std::cerr << "[FAIL] Mario did not land stably after short jump! Grounded=" << mario.IsGrounded() << std::endl;
            std::exit(1);
        }
        float short_peak = mario_ground_y - short_min_y;
        mario.SimulateJump();
        float long_min_y = mario_ground_y;
        for (int i = 0; i < 80; ++i) {
            mario.Update(0.016f);
            long_min_y = std::min(long_min_y, mario.GetMarioY());
        }
        float long_peak = mario_ground_y - long_min_y;
        float long_tiles = long_peak / ts;
        if (long_tiles < 4.2f || long_tiles > 4.9f || long_peak - short_peak < 22.0f) {
            std::cerr << "[FAIL] Mario jump height proportion invalid! short=" << short_peak
                      << "px, long=" << long_peak << "px (" << long_tiles << " tiles)" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario proportional jump curve verified (short=" << short_peak
                  << "px, long=" << long_peak << "px = " << long_tiles << " tiles)" << std::endl;

        // 4.4 高摩擦力、轻点微移与急停反向刹车验证 (诉求 #3)
        mario.Reset();
        mario.ForceClearEntities();
        float tap_start_x = mario.GetMarioX();
        mario.SimulateLightTap(1.0f);
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        float tap_dist = mario.GetMarioX() - tap_start_x;
        if (tap_dist < 1.2f || tap_dist > 4.2f || std::abs(mario.GetMarioVx()) > 0.01f) {
            std::cerr << "[FAIL] Mario light-tap micro-step out of range! dist=" << tap_dist
                      << "px (expected 1.2~4.2px), vx=" << mario.GetMarioVx() << std::endl;
            std::exit(1);
        }
        // 满速行走松手刹车停距 <= 0.55 格 (4.4px)
        mario.ForceSetPosition(60.0f, mario_ground_y);
        mario.ForceSetVelocity(mario_physics::kMaxWalkSpeed, 0.0f);
        float brake_start = mario.GetMarioX();
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        float walk_brake_dist = mario.GetMarioX() - brake_start;
        if (walk_brake_dist > 4.5f || std::abs(mario.GetMarioVx()) > 0.01f) {
            std::cerr << "[FAIL] Mario walk braking distance too slippery! dist=" << walk_brake_dist << "px" << std::endl;
            std::exit(1);
        }
        // 满速疾跑松手刹车停距 <= 1.0 格 (8.0px)，且反向按键急刹距离更短
        mario.ForceSetPosition(60.0f, mario_ground_y);
        mario.ForceSetVelocity(mario_physics::kMaxSprintSpeed, 0.0f);
        float sprint_start = mario.GetMarioX();
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        float sprint_brake_dist = mario.GetMarioX() - sprint_start;
        mario.ForceSetPosition(60.0f, mario_ground_y);
        mario.ForceSetVelocity(mario_physics::kMaxSprintSpeed, 0.0f);
        float turn_start = mario.GetMarioX();
        float turn_peak_x = turn_start;
        for (int i = 0; i < 15; ++i) {
            mario.SimulateMove(-1.0f);
            mario.Update(0.016f);
            turn_peak_x = std::max(turn_peak_x, mario.GetMarioX());
            if (mario.GetMarioVx() <= 0.0f) break;
        }
        float turn_brake_dist = turn_peak_x - turn_start;
        if (sprint_brake_dist > 8.0f || turn_brake_dist >= sprint_brake_dist * 0.75f) {
            std::cerr << "[FAIL] Mario sprint/turnaround friction insufficient! sprint=" << sprint_brake_dist
                      << "px, turn=" << turn_brake_dist << "px" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario high-friction micro-tap & braking verified (tap=" << tap_dist
                  << "px, walk_stop=" << walk_brake_dist << "px, sprint_stop=" << sprint_brake_dist
                  << "px, turn_stop=" << turn_brake_dist << "px)" << std::endl;

        // 4.5 水平撞墙阻隔 + 防台阶吸附穿入高管验证
        // Pipe 1 在 col 29 (X = 29*8 = 232)，高 2 格 (R10-R11)
        mario.Reset();
        mario.ForceClearEntities();
        float pipe1_left = 29.0f * ts;
        mario.ForceSetPosition(pipe1_left - 16.0f, mario_ground_y);
        for (int i = 0; i < 35; ++i) {
            mario.SimulateMove(1.0f);
            mario.Update(0.016f);
        }
        if (mario.GetMarioX() + mario_physics::kMarioW > pipe1_left + 0.1f) {
            std::cerr << "[FAIL] Mario clipped through solid Pipe 1 wall! Right="
                      << (mario.GetMarioX() + mario_physics::kMarioW) << ", pipe_left=" << pipe1_left << std::endl;
            std::exit(1);
        }
        // 在 Pipe 1 上下两块交界处 (R11 顶部缝隙) 向右撞击，绝不能触发 Ledge Step Assist 卡进 R10 实心管口
        mario.ForceSetPosition(pipe1_left - mario_physics::kMarioW - 1.0f, 11.0f * ts - mario_physics::kMarioH + 1.5f);
        mario.ForceSetVelocity(50.0f, 0.0f);
        mario.Update(0.016f);
        if (mario.GetMarioX() + mario_physics::kMarioW > pipe1_left + 0.1f ||
            map.IntersectsAnySolid(RectF(mario.GetMarioX(), mario.GetMarioY(), mario_physics::kMarioW, mario_physics::kMarioH))) {
            std::cerr << "[FAIL] Ledge step assist clipped Mario into stacked pipe wall!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario wall clamping & stacked-wall ledge-assist safety verified" << std::endl;

        // 4.6 弹性有限回头双向摄像机与正相关回退预算验证
        mario.Reset();
        mario.ForceClearEntities();
        float init_cam = mario.GetCameraX();
        mario.ForceSetPosition(320.0f, mario_ground_y);
        for (int i = 0; i < 20; ++i) mario.Update(0.016f);
        float pushed_cam = mario.GetCameraX();
        float budget_at_320 = mario.GetBacktrackBudget();
        float min_cam_at_320 = mario.GetMinCameraX();
        if (pushed_cam <= init_cam || min_cam_at_320 >= pushed_cam - 12.0f) {
            std::cerr << "[FAIL] Camera did not scroll right or open backtrack budget!" << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(pushed_cam - 16.0f, mario_ground_y);
        for (int i = 0; i < 25; ++i) mario.Update(0.016f);
        if (mario.GetCameraX() >= pushed_cam - 6.0f) {
            std::cerr << "[FAIL] Elastic camera did not pull back when Mario backtracked!" << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(min_cam_at_320 - 15.0f, mario_ground_y);
        mario.Update(0.016f);
        if (mario.GetMarioX() < min_cam_at_320 - 0.01f) {
            std::cerr << "[FAIL] Mario breached elastic backtrack limit!" << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(520.0f, mario_ground_y);
        mario.Update(0.016f);
        float budget_at_520 = mario.GetBacktrackBudget();
        if (budget_at_520 <= budget_at_320) {
            std::cerr << "[FAIL] Backtrack budget did not grow with forward progress!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario elastic backtrack camera verified (budget@320="
                  << budget_at_320 << "px -> budget@520=" << budget_at_520 << "px)" << std::endl;

        // 4.7 4 格高管 (32px, col 57-58) 越障 + 深渊 (col 69-70) 跨越与坠亡验证
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceSetPosition(57.0f * ts - 22.0f, mario_ground_y);
        mario.SimulateJump();
        for (int i = 0; i < 50; ++i) {
            mario.SimulateMove(1.0f);
            mario.Update(0.016f);
        }
        if (mario.GetMarioX() < 59.0f * ts || mario.IsGameOver()) {
            std::cerr << "[FAIL] Mario failed to clear 4-tile (32px) tall pipe! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(69.0f * ts - 18.0f, mario_ground_y);
        mario.SimulateJump();
        for (int i = 0; i < 45; ++i) {
            mario.SimulateMove(1.0f);
            mario.Update(0.016f);
        }
        if (mario.GetMarioX() < 71.0f * ts || mario.IsGameOver()) {
            std::cerr << "[FAIL] Mario failed to leap across pit! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceSetPosition(69.0f * ts + 4.0f, mario_ground_y);
        for (int i = 0; i < 65; ++i) {
            mario.Update(0.016f);
            if (mario.GetMarioState() == MarioState::Dead) break;
        }
        if (mario.GetMarioState() != MarioState::Dead) {
            std::cerr << "[FAIL] Mario chasm at col 69-70 failed to trigger fall death!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario 4-tile pipe clearance, chasm leap & pit fall-death verified" << std::endl;

        // 4.8 问号箱首次加分 + 二次空箱零分/不弹跳 + 双砖中心优先顶撞验证
        // col 15, row 8 为 '?'；col 19..23, row 8 为 'B?B?B'
        mario.Reset();
        mario.ForceClearEntities();
        const float r8_bottom = 9.0f * ts; // 72.0f
        mario.ForceSetPosition(15.0f * ts + 0.5f, r8_bottom + 1.0f);
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetCoins() != 1 || mario.GetScore() != 200 ||
            mario.GetLevelMap().GetTile(15, 8) != TileType::QuestionEmpty ||
            mario.GetBouncingBlockCount() == 0 || mario.GetBouncingCoinCount() == 0) {
            std::cerr << "[FAIL] First Question block hit failed! Coins=" << mario.GetCoins()
                      << ", Score=" << mario.GetScore() << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 35; ++i) mario.Update(0.016f);
        if (mario.GetBouncingBlockCount() != 0 || mario.GetBouncingCoinCount() != 0) {
            std::cerr << "[FAIL] Bouncing block/coin did not cleanly despawn!" << std::endl;
            std::exit(1);
        }
        // 二次顶已空问号箱：不加分、不加金币、不产生弹跳动画
        mario.ForceSetPosition(15.0f * ts + 0.5f, r8_bottom + 1.0f);
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetScore() != 200 || mario.GetCoins() != 1 || mario.GetBouncingBlockCount() != 0) {
            std::cerr << "[FAIL] QuestionEmpty should not award score or bounce!" << std::endl;
            std::exit(1);
        }
        // 双砖中心优先判定：左缘轻搭 col 19 ('B')，头顶中心位于 col 20 ('?') 下方 -> 必须命中 col 20 ('?') 而非左侧 'B'
        mario.ForceSetPosition(20.0f * ts - 1.0f, r8_bottom + 1.0f);
        int score_before_center = mario.GetScore();
        int coins_before_center = mario.GetCoins();
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetCoins() != coins_before_center + 1 || mario.GetScore() != score_before_center + 200 ||
            mario.GetLevelMap().GetTile(19, 8) != TileType::Brick ||
            mario.GetLevelMap().GetTile(20, 8) != TileType::QuestionEmpty) {
            std::cerr << "[FAIL] Dual-ceiling center-priority head hit failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Question block one-time reward, empty silent block & center-priority head hit verified" << std::endl;

        // 4.9 普通红砖 2 级耐久破砖防刷分 + 碎砖粒子 + 顶砖震杀上方板栗仔验证 (诉求 #2)
        mario.Reset();
        mario.ForceClearEntities();
        // 在 col 19, row 8 砖块正上方放置一只巡逻板栗仔
        mario.ForceAddGoomba(19.0f * ts, 8.0f * ts - mario_physics::kGoombaH, 0.0f);
        // 第 1 击：Brick -> BrickCracked (+30) 并顺带震杀上方板栗仔 (+200)
        mario.ForceSetPosition(19.0f * ts + 0.5f, r8_bottom + 1.0f);
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetLevelMap().GetTile(19, 8) != TileType::BrickCracked ||
            mario.GetScore() != 230 || !mario.GetGoombas()[0].is_squished) {
            std::cerr << "[FAIL] Brick Tier-1 crack (+30) or top-Goomba bump (+200) failed! Score="
                      << mario.GetScore() << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 30; ++i) mario.Update(0.016f);
        // 第 2 击：BrickCracked -> Air (+20) + 4 块碎砖粒子，单砖封顶 50 分
        int score_before_break = mario.GetScore();
        mario.ForceSetPosition(19.0f * ts + 0.5f, r8_bottom + 1.0f);
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetLevelMap().GetTile(19, 8) != TileType::Air ||
            mario.GetScore() != score_before_break + 20 ||
            mario.GetBrickDebrisCount() != 4) {
            std::cerr << "[FAIL] Brick Tier-2 shatter (+20 & 4 debris) failed! ScoreDelta="
                      << (mario.GetScore() - score_before_break)
                      << ", Debris=" << mario.GetBrickDebrisCount() << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 50; ++i) mario.Update(0.016f);
        if (mario.GetBrickDebrisCount() != 0) {
            std::cerr << "[FAIL] Brick debris did not despawn!" << std::endl;
            std::exit(1);
        }
        // 第 3 次在同一位置起跳：已空，严禁再刷一分！
        int score_after_break = mario.GetScore();
        mario.ForceSetPosition(19.0f * ts + 0.5f, r8_bottom + 1.0f);
        mario.SimulateJump();
        mario.Update(0.016f);
        if (mario.GetScore() != score_after_break) {
            std::cerr << "[FAIL] Shattered brick still awarded score (farming exploit)!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] 2-tier Brick crack (+30) -> shatter (+20, max 50, anti-farm) & top-Goomba bump verified" << std::endl;

        // 4.10 精确金币 AABB 拾取（贴边不隔空吃币）与板栗仔双怪同帧连踩/高速下落防误杀验证
        mario.Reset();
        mario.ForceClearEntities();
        // 金币在 col 33, row 7 (x=264..272, y=56..64)；放置马里奥右缘紧贴 264.0f (无相交)
        mario.ForceSetPosition(33.0f * ts - mario_physics::kMarioW, 7.0f * ts);
        mario.ForceSetVelocity(0.0f, 0.0f);
        // 仅检一步：不移动 X 时不应隔空吃币
        int coins_edge = mario.GetCoins();
        mario.Update(0.001f);
        if (mario.GetCoins() != coins_edge) {
            std::cerr << "[FAIL] Mario picked up adjacent coin across exact tile boundary!" << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(33.0f * ts + 1.0f, 7.0f * ts);
        mario.Update(0.001f);
        if (mario.GetCoins() != coins_edge + 1) {
            std::cerr << "[FAIL] Mario failed to pick up intersecting coin!" << std::endl;
            std::exit(1);
        }

        // 双板栗仔同帧踩踏：两怪并排放在地面，马里奥高速下落同时踩中两只 -> 必须两只全踩扁、+200/+400=+600 连击、绝不误杀！
        mario.Reset();
        mario.ForceClearEntities();
        const float goomba_ground_y = ground_y - mario_physics::kGoombaH;
        mario.ForceAddGoomba(80.0f, goomba_ground_y, 0.0f);
        mario.ForceAddGoomba(85.0f, goomba_ground_y, 0.0f);
        mario.ForceSetPosition(82.0f, goomba_ground_y - mario_physics::kMarioH - 1.0f);
        mario.ForceSetVelocity(0.0f, mario_physics::kMaxFallSpeed); // 最极端满速下落帧
        mario.Update(0.05f); // 最大钳位帧间隔 (50ms)
        if (mario.GetMarioState() != MarioState::Normal ||
            !mario.GetGoombas()[0].is_squished || !mario.GetGoombas()[1].is_squished ||
            mario.GetStompCombo() != 2 || mario.GetScore() != 600 || mario.GetMarioVy() >= 0.0f) {
            std::cerr << "[FAIL] Dual-Goomba high-speed simultaneous stomp failed! State="
                      << static_cast<int>(mario.GetMarioState()) << ", Combo=" << mario.GetStompCombo()
                      << ", Score=" << mario.GetScore() << ", Vy=" << mario.GetMarioVy() << std::endl;
            std::exit(1);
        }
        // 薄饼自动消除与落地连击清零
        for (int i = 0; i < 60; ++i) mario.Update(0.016f);
        if (mario.GetGoombas()[0].is_alive || mario.GetStompCombo() != 0) {
            std::cerr << "[FAIL] Squished Goomba despawn or combo reset on landing failed!" << std::endl;
            std::exit(1);
        }
        // 侧面撞击触发阵亡
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceAddGoomba(90.0f, goomba_ground_y, 0.0f);
        mario.ForceSetPosition(85.0f, mario_ground_y);
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::Dead) {
            std::cerr << "[FAIL] Goomba side collision did not trigger Dead state!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Exact coin AABB, dual-Goomba high-speed stomp combo (+600) & side-hit death verified" << std::endl;

        // 4.11 暂停功能 (P) + 30 行矮屏平滑垂直跟镜防裁顶验证
        mario.Reset();
        mario.ForceClearEntities();
        mario.OnResize(120, 58); // 30 行终端 (58px 像素高 < 112px 关卡高)
        float time_before_pause = mario.GetTimeRemaining();
        mario.HandleInput(KeyBindings::Instance().GetKey(ActionId::Pause));
        if (!mario.IsPaused()) {
            std::cerr << "[FAIL] Mario Pause hotkey did not enter paused state!" << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 20; ++i) mario.Update(0.016f);
        if (std::abs(mario.GetTimeRemaining() - time_before_pause) > 0.001f) {
            std::cerr << "[FAIL] Mario timer ticked while paused!" << std::endl;
            std::exit(1);
        }
        mario.HandleInput(KeyBindings::Instance().GetKey(ActionId::Pause));
        if (mario.IsPaused()) {
            std::cerr << "[FAIL] Mario Pause hotkey did not resume!" << std::endl;
            std::exit(1);
        }
        // 站上 7 级高台阶顶 (col 128, R5 top = 40px) 验证矮屏垂直镜头柔和上推、马里奥屏幕 Y 位于 HUD 下方绝不裁顶
        float cam_y_ground = mario.GetCameraY();
        mario.ForceSetPosition(128.0f * ts, 5.0f * ts - mario_physics::kMarioH);
        for (int i = 0; i < 40; ++i) mario.Update(0.016f);
        float cam_y_stair = mario.GetCameraY();
        float mario_screen_y = mario.GetMarioY() - cam_y_stair;
        if (cam_y_stair >= cam_y_ground - 10.0f || mario_screen_y < static_cast<float>(mario_physics::kHudHeightPx)) {
            std::cerr << "[FAIL] Vertical camera failed on 30-row terminal! cam_ground=" << cam_y_ground
                      << ", cam_stair=" << cam_y_stair << ", screen_y=" << mario_screen_y << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario Pause toggle & 30-row smooth vertical camera verified (camY "
                  << cam_y_ground << " -> " << cam_y_stair << ", screenY=" << mario_screen_y << ")" << std::endl;

        // 4.12 终点旗杆高度分级 (+1000 顶 vs +200 底)、防穿底座、旗帜落底与进城堡持久化验证
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceSetPosition(map.GetFlagpoleX() - 2.0f, map.GetFlagpoleTopY() + 2.0f);
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::FlagSliding || mario.GetLastFlagpoleBonus() != 1000) {
            std::cerr << "[FAIL] Top flagpole grab did not award +1000 tier! Bonus=" << mario.GetLastFlagpoleBonus() << std::endl;
            std::exit(1);
        }
        // 低处抓杆测试：奖励 +200，且旗帜必须完整滑至底部后才切 WalkingToCastle，并站在底座右侧绝不穿底座
        mario.Reset();
        mario.ForceClearEntities();
        mario.ForceSetPosition(map.GetFlagpoleX() - 2.0f, map.GetFlagpoleBaseY() - mario_physics::kMarioH);
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::FlagSliding || mario.GetLastFlagpoleBonus() != 200) {
            std::cerr << "[FAIL] Low flagpole grab did not award +200 tier! Bonus=" << mario.GetLastFlagpoleBonus() << std::endl;
            std::exit(1);
        }
        for (int i = 0; i < 120; ++i) {
            mario.Update(0.016f);
            if (mario.GetMarioState() == MarioState::WalkingToCastle) break;
        }
        if (mario.GetMarioState() != MarioState::WalkingToCastle ||
            mario.GetFlagY() < map.GetFlagpoleBaseY() - 7.0f ||
            mario.GetMarioX() < map.GetFlagpoleX() + ts) {
            std::cerr << "[FAIL] Flagpole transition failed! State=" << static_cast<int>(mario.GetMarioState())
                      << ", FlagY=" << mario.GetFlagY() << ", MarioX=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        // 走入城堡门洞并完成倒计时折算与 SQLite 落盘
        for (int i = 0; i < 160; ++i) {
            mario.Update(0.016f);
            if (mario.GetMarioState() == MarioState::LevelClear) break;
        }
        if (mario.GetMarioState() != MarioState::LevelClear) {
            std::cerr << "[FAIL] Mario did not reach castle door for LevelClear! X=" << mario.GetMarioX() << std::endl;
            std::exit(1);
        }
        mario.ForceFinishTimeTally();
        int mario_high = db.GetHighScore("mario");
        if (!mario.IsGameOver() || mario_high < 1000 || !mario.GetReport().is_new_record) {
            std::cerr << "[FAIL] Level clear score/SQLite persistence failed! HighScore=" << mario_high << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Flagpole height tiers (+200~+1000), flag settle, castle entry & SQLite persistence verified" << std::endl;

        // 4.13 全程端到端通关仿真：从起点 col 4 跑完 160 列全部水管/深渊/板栗仔/7 级台阶直达城堡通关 + 渲染无崩溃
        mario.Reset();
        mario.OnResize(120, 58); // 用最严苛的 30 行终端验证全流程渲染
        mario.SetSprintActive(true);
        TerminalCanvas sim_canvas(120, 58);
        bool reached_clear = false;
        for (int frame = 0; frame < 3600; ++frame) {
            if (mario.GetMarioState() == MarioState::Dead) {
                std::cerr << "[FAIL] End-to-end 1-1 bot died unexpectedly at X=" << mario.GetMarioX()
                          << ", Y=" << mario.GetMarioY() << ", frame=" << frame << std::endl;
                std::exit(1);
            }
            if (mario.GetMarioState() == MarioState::Normal) {
                mario.SimulateMove(1.0f);
                // 自动检测前方固体障碍、深渊缺口或迫近的板栗仔，以真实跳跃指令越障
                int front_col = static_cast<int>(std::floor((mario.GetMarioX() + mario_physics::kMarioW + 6.0f) / ts));
                int foot_row = static_cast<int>(std::floor((mario.GetMarioY() + mario_physics::kMarioH - 1.0f) / ts));
                bool wall_ahead = map.IsSolid(front_col, foot_row) || map.IsSolid(front_col + 1, foot_row);
                bool pit_ahead = !map.IsSolid(front_col, map.GetGroundRow()) && !map.IsSolid(front_col, foot_row + 1);
                bool goomba_ahead = false;
                for (const auto& g : mario.GetGoombas()) {
                    if (!g.is_alive || g.is_squished) continue;
                    float dx = g.box.Left() - (mario.GetMarioX() + mario_physics::kMarioW);
                    if (dx > -2.0f && dx < 22.0f && std::abs(g.box.Bottom() - (mario.GetMarioY() + mario_physics::kMarioH)) < 16.0f) {
                        goomba_ahead = true;
                        break;
                    }
                }
                if (mario.IsGrounded() && (wall_ahead || pit_ahead || goomba_ahead)) {
                    mario.SimulateJump();
                }
            }
            mario.Update(0.016f);
            if (frame % 30 == 0) {
                mario.Render(sim_canvas);
            }
            if (mario.GetMarioState() == MarioState::LevelClear && mario.IsGameOver()) {
                reached_clear = true;
                break;
            }
        }
        if (!reached_clear || mario.GetScore() < 2000) {
            std::cerr << "[FAIL] End-to-end 1-1 playthrough did not clear level! State="
                      << static_cast<int>(mario.GetMarioState()) << ", X=" << mario.GetMarioX()
                      << ", Score=" << mario.GetScore() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Full start-to-castle World 1-1 autonomous playthrough verified (Clear Score="
                  << mario.GetScore() << ", FlagBonus=+" << mario.GetLastFlagpoleBonus() << ")" << std::endl;

        // 4.14 状态复位验证
        mario.Reset();
        if (mario.GetScore() != 0 || mario.GetCoins() != 0 || mario.GetCameraX() != 0.0f ||
            mario.GetBouncingBlockCount() != 0 || mario.GetBrickDebrisCount() != 0 ||
            mario.GetBouncingCoinCount() != 0 || mario.IsPaused()) {
            std::cerr << "[FAIL] Mario Reset failed!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Mario Reset state clean" << std::endl;
    }

    db.Close();
    CleanupSqliteTestFiles("test_arcade.db");
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL Day 5 Game Tests Passed 100%!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// 初始化用户偏好（语言、按键绑定、音效、速度/地图调优、7 主题、设备本机边框风格与 CRT 扫描线）
void LoadUserPreferences(LocalDatabase& db, TerminalCanvas& canvas) {
    I18n::Instance().LoadFromDatabase();
    KeyBindings::Instance().LoadFromDatabase();
    GameplayConfig::Instance().LoadFromDatabase();
    ShopSystem::Instance().LoadFromDatabase();
    RetroAudio::Instance().LoadFromDatabase();
    RetroAudio::Instance().Init();
    if (db.IsOpen()) {
        // 新装/未配置默认进入 Soft Midnight；已主动保存过旧主题的老用户保持原偏好不变
        canvas.SetPalette(PaletteFromString(db.GetConfig("palette", "midnight")));
        canvas.SetBorderStyle(BorderStyleFromString(db.GetConfig("ui_border_style", "auto")));
        canvas.SetScanlines(db.GetConfig("crt_scanlines", "0") == "1");
    }
}

// 内部可复用的 60 FPS 游戏会话循环 (供单游戏直达与 ASCII 大厅无缝共享)
// v1.1.0: 统一为小游戏配置每日挑战种子与幽灵回放（在 Init 之前调用）
void ConfigureGameChallengeAndGhost(IGame& game,
                                    const ChallengeConfig* challenge_cfg,
                                    const GhostReplay* external_ghost,
                                    LocalDatabase& db,
                                    int item_mode_override = -1) {
    ChallengeConfig effective = challenge_cfg ? *challenge_cfg : ChallengeConfig{};
    GhostReplay loaded_ghost;
    const GhostReplay* ghost_ptr = nullptr;

    if (external_ghost && external_ghost->IsValid()) {
        if (effective.seed_key.empty() && !external_ghost->seed_key.empty() && external_ghost->seed_key != "free") {
            effective.mode = RunMode::Daily;
            effective.seed_key = external_ghost->seed_key;
            effective.seed_value = external_ghost->seed_value != 0
                ? external_ghost->seed_value
                : DeriveChallengeSeed(game.GetGameId(), external_ghost->seed_key);
        }
        effective.ghost_enabled = true;
        effective.is_external_ghost = true;
        ghost_ptr = external_ghost;
    } else if (effective.IsDaily()) {
        if (effective.seed_key.empty()) {
            effective.seed_key = GetTodaySeedKey();
        }
        if (effective.seed_value == 0) {
            effective.seed_value = DeriveChallengeSeed(game.GetGameId(), effective.seed_key);
        }
        effective.ghost_enabled = true;
        effective.is_external_ghost = false;
        if (db.IsOpen() && db.LoadGhostReplay("daily:" + effective.seed_key, game.GetGameId(), loaded_ghost)) {
            ghost_ptr = &loaded_ghost;
        }
    } else {
        bool free_ghost_on = db.IsOpen() && db.IsFreeModeGhostEnabled();
        effective.ghost_enabled = free_ghost_on;
        effective.is_external_ghost = false;
        if (free_ghost_on && db.LoadGhostReplay("pb", game.GetGameId(), loaded_ghost)) {
            ghost_ptr = &loaded_ghost;
        }
    }

    game.ConfigureChallenge(effective);
    game.SetGhostReplay(ghost_ptr);
    // v1.5.0 公平铁律：每日挑战/种子局强制禁用携带物资；自由局尊重 --items 或商店开关
    bool want_items = (item_mode_override >= 0) ? (item_mode_override != 0)
                                                : ShopSystem::Instance().IsItemModeEnabled();
    game.SetItemModeEnabled(!effective.IsDaily() && want_items);
}

// 共享终端与画布会话的小游戏主循环 (供独立 CLI 与 ASCII 大厅共用)
void RunGameSession(std::unique_ptr<IGame> game,
                    TerminalDriver& driver,
                    TerminalCanvas& canvas,
                    int custom_w = 0,
                    int custom_h = 0,
                    const ChallengeConfig* challenge_cfg = nullptr,
                    const GhostReplay* external_ghost = nullptr,
                    std::string* out_exported_path = nullptr,
                    const GameplayOverride* gameplay_override = nullptr,
                    int item_mode_override = -1) {
    if (!game) return;

    ConfigureGameChallengeAndGhost(*game, challenge_cfg, external_ghost, LocalDatabase::Instance(), item_mode_override);
    if (gameplay_override && gameplay_override->HasAny()) {
        game->SetGameplayOverride(*gameplay_override);
    }

    driver.ClearScreen();
    canvas.ForceRedraw();
    game->Init(canvas.GetWidth(), canvas.GetHeight());

    SettingsOverlay settings;
    ManualOverlay manual;
    ShopOverlay shop;
    BossScreen boss;

    auto last_frame_time = std::chrono::steady_clock::now();
    int frame_counter = 0;

    while (!game->ShouldExit()) {
        auto frame_start = std::chrono::steady_clock::now();
        std::chrono::duration<float> delta = frame_start - last_frame_time;
        last_frame_time = frame_start;
        float dt = std::min(delta.count(), 0.05f);

        // 1. 动态自适应：每 10 帧检测一次终端尺寸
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

        // 2. 轮询并分发输入 (最高优先级：内联文本编辑 -> 老板键 -> 设置/说明书/商店覆盖层 -> 全局热键 -> 游戏逻辑)
        const bool was_overlay_open = boss.IsActive() || settings.IsOpen() || manual.IsOpen() || shop.IsOpen();
        const KeyBindings& kb = KeyBindings::Instance();
        if (settings.IsOpen() && settings.IsEditingText()) {
            TextInputEvent tev;
            int text_events = 0;
            while (text_events < 64 && driver.PollTextEvent(tev)) {
                ++text_events;
                settings.HandleTextEvent(tev, canvas);
                if (!settings.IsEditingText()) break;
            }
        } else {
            KeyCode key = driver.PollKey();
            while (key != KeyCode::None) {
                if (!settings.IsCapturingKey() && !settings.IsEditingText() && kb.Matches(key, ActionId::BossKey)) {
                    if (!boss.IsActive()) {
                        RetroAudio::Instance().SilenceAll();
                        canvas.SetRawPassthrough(true);
                        boss.Activate();
                    } else {
                        boss.Deactivate();
                        canvas.SetRawPassthrough(false);
                    }
                    canvas.ForceRedraw();
                    key = driver.PollKey();
                    continue;
                }

                if (boss.IsActive()) {
                    key = driver.PollKey();
                    continue;
                }

                if (settings.IsOpen()) {
                    settings.HandleInput(key, canvas);
                    if (settings.ConsumeTuningChangedForGame(game->GetGameId())) {
                        if (game->IsGameOver()) {
                            game->RefreshGameplayConfig();
                        } else {
                            game->QueueGameplayConfigForNextRun();
                        }
                        canvas.ForceRedraw();
                    }
                    if (settings.IsEditingText()) break;
                } else if (manual.IsOpen()) {
                    manual.HandleInput(key);
                    if (manual.ConsumeOpenSettingsRequest()) {
                        settings.Open(game->GetGameId(), !game->IsGameOver());
                    }
                } else if (shop.IsOpen()) {
                    shop.HandleInput(key);
                    if (!shop.IsOpen()) {
                        if (shop.ConsumeChangedOnClose()) {
                            CloudSyncWorker::Instance().NotifyProfileUpdated();
                        }
                        if (shop.ConsumeSuppliesToggledEvent()) {
                            item_mode_override = -1;
                        }
                        if (item_mode_override < 0) {
                            game->RefreshShopState();
                        }
                        canvas.ForceRedraw();
                    }
                } else if (kb.Matches(key, ActionId::OpenSettings)) {
                    settings.Open(game->GetGameId(), !game->IsGameOver());
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (kb.Matches(key, ActionId::OpenManual)) {
                    manual.Open(game->GetGameId());
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (game->IsGameOver() && kb.Matches(key, ActionId::OpenShop)) {
                    // 仅允许在 Game Over 结算页就地开店补货；局内进行中与暂停状态严禁开店
                    shop.Open(game->GetGameId());
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (kb.Matches(key, ActionId::ToggleTheme)) {
                    PaletteTheme next_theme = NextPalette(canvas.GetPalette());
                    canvas.SetPalette(next_theme);
                    if (LocalDatabase::Instance().IsOpen()) {
                        LocalDatabase::Instance().SetConfig("palette", PaletteToString(next_theme));
                        LocalDatabase::Instance().MarkProfileDirty();
                    }
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (kb.Matches(key, ActionId::ToggleLang)) {
                    I18n::Instance().ToggleLanguage(true);
                    if (LocalDatabase::Instance().IsOpen()) {
                        LocalDatabase::Instance().MarkProfileDirty();
                    }
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (kb.Matches(key, ActionId::ToggleMute)) {
                    RetroAudio::Instance().ToggleMute(true);
                    if (LocalDatabase::Instance().IsOpen()) {
                        LocalDatabase::Instance().MarkProfileDirty();
                    }
                    if (!RetroAudio::Instance().IsMuted()) {
                        RetroAudio::Instance().Play(SfxId::MenuSelect);
                    }
                } else {
                    game->HandleInput(key);
                }

                if (game->ShouldExit()) break;
                key = driver.PollKey();
            }
        }
        if (game->ShouldExit()) break;

        const bool is_overlay_open = boss.IsActive() || settings.IsOpen() || manual.IsOpen() || shop.IsOpen();
        if (was_overlay_open && !is_overlay_open) {
            game->OnOverlayClosed();
        }

        // 后台云端存档合并或设置账户认领完成时，在主线程帧间安全重载内存偏好（老板键伪装期间延后，避免覆盖伪装主题）
        if (!boss.IsActive() &&
            (CloudSyncWorker::Instance().ConsumeArchiveMergedFlag() || settings.ConsumeAccountChanged())) {
            const GameplayConfig& gc = GameplayConfig::Instance();
            const std::string gid = game->GetGameId();
            const GameSpeedConfig prev_sc = gc.GetSpeedConfig(gid);
            const DinoMapSize prev_dino_map = gc.GetDinoMapSize();
            const SnakeMapSize prev_snake_map = gc.GetSnakeMapSize();

            LoadUserPreferences(LocalDatabase::Instance(), canvas);

            const GameSpeedConfig cur_sc = gc.GetSpeedConfig(gid);
            const bool persisted_tuning_changed =
                (gid == "dino" || gid == "snake" || gid == "tetris") &&
                ((cur_sc.tier != prev_sc.tier) ||
                 (std::abs(cur_sc.accel_alpha - prev_sc.accel_alpha) > 1e-4f) ||
                 (gid == "dino" && gc.GetDinoMapSize() != prev_dino_map) ||
                 (gid == "snake" && gc.GetSnakeMapSize() != prev_snake_map));
            if (persisted_tuning_changed) {
                if (game->IsGameOver()) {
                    game->RefreshGameplayConfig();
                } else {
                    game->QueueGameplayConfigForNextRun();
                }
            }
            game->RefreshShopState();
            canvas.ForceRedraw();
        }

        // 3. 状态与物理更新（老板键/设置/说明书/商店打开时自动冻结游戏逻辑）
        if (boss.IsActive()) {
            boss.Update(dt);
            boss.Render(canvas);
        } else {
            if (!settings.IsOpen() && !manual.IsOpen() && !shop.IsOpen()) {
                game->Update(dt);
                canvas.UpdateEffects(dt);
            }
            settings.Update(dt);
            shop.Update(dt);

            // 4. 画面渲染 + 覆盖层叠加
            game->Render(canvas);
            if (manual.IsOpen()) {
                manual.Render(canvas);
            }
            if (shop.IsOpen()) {
                shop.Render(canvas);
            }
            if (settings.IsOpen()) {
                settings.Render(canvas);
            }
        }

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

    if (out_exported_path) {
        *out_exported_path = game->GetLastExportedPath();
    }
}

// 统一小游戏 60 FPS 独立宿主驱动器
void RunGameHost(std::unique_ptr<IGame> game,
                 int custom_w = 0,
                 int custom_h = 0,
                 const ChallengeConfig* challenge_cfg = nullptr,
                 const GhostReplay* external_ghost = nullptr,
                 const GameplayOverride* gameplay_override = nullptr,
                 int item_mode_override = -1) {
    if (!game) return;
    std::string game_id = game->GetGameId();

    LocalDatabase& db = LocalDatabase::Instance();
    db.Open(); // 开启默认用户数据库（先于驱动初始化读取本机 conhost_auto_font 偏好）

    TerminalDriver& driver = TerminalDriver::Instance();
    driver.SetConhostAutoFontEnabled(!db.IsOpen() || db.GetConfig("conhost_auto_font", "1") != "0");
    if (!driver.Init()) {
        db.Close();
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    cloud.Start();

    int term_cols = 120, term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);

    int canvas_w = custom_w > 0 ? custom_w : term_cols;
    int canvas_h = custom_h > 0 ? custom_h : std::max(20, (term_rows - 1) * 2);

    TerminalCanvas canvas(canvas_w, canvas_h);
    canvas.SetAutoUnicodeRounded(DetectAutoUnicodeRoundedSupport());
    LoadUserPreferences(db, canvas);

    std::string last_exported_path;
    RunGameSession(std::move(game), driver, canvas, custom_w, custom_h,
                   challenge_cfg, external_ghost, &last_exported_path, gameplay_override,
                   item_mode_override);

    RetroAudio::Instance().Shutdown();
    cloud.WaitForIdle(300);
    cloud.Stop();

    driver.Restore();
    std::cout << "\n[Retro Arcade] Exited " << game_id
              << " cleanly. Screen restored. [Cloud: " << cloud.GetStateLabel()
              << ", Pending: " << std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount()) << "]\n";
    if (!last_exported_path.empty()) {
        std::cout << "[Retro Arcade] Exported Ghost (.rghost): " << last_exported_path << "\n";
    }
    std::cout << std::endl;
}

// Day 7: 极客复古交互式 ASCII 艺术大厅宿主循环
void RunAsciiLobby(int custom_w = 0, int custom_h = 0) {
    LocalDatabase& db = LocalDatabase::Instance();
    db.Open();

    TerminalDriver& driver = TerminalDriver::Instance();
    driver.SetConhostAutoFontEnabled(!db.IsOpen() || db.GetConfig("conhost_auto_font", "1") != "0");
    if (!driver.Init()) {
        db.Close();
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    cloud.Start();

    int term_cols = 120, term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);

    int canvas_w = custom_w > 0 ? custom_w : term_cols;
    int canvas_h = custom_h > 0 ? custom_h : std::max(20, (term_rows - 1) * 2);

    TerminalCanvas canvas(canvas_w, canvas_h);
    canvas.SetAutoUnicodeRounded(DetectAutoUnicodeRoundedSupport());
    LoadUserPreferences(db, canvas);
    driver.ClearScreen();
    canvas.ForceRedraw();

    AsciiLobby lobby;
    lobby.Init(canvas_w, canvas_h);
    canvas.SetPalette(lobby.GetPalette());

    SettingsOverlay settings;
    ManualOverlay manual;
    ShopOverlay shop;
    BossScreen boss;

    auto last_frame_time = std::chrono::steady_clock::now();
    int frame_counter = 0;
    bool running = true;
    std::string last_lobby_exported_path;

    while (running) {
        auto frame_start = std::chrono::steady_clock::now();
        std::chrono::duration<float> delta = frame_start - last_frame_time;
        last_frame_time = frame_start;
        float dt = std::min(delta.count(), 0.05f);

        // 动态自适应终端尺寸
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
                    lobby.OnResize(target_w, target_h);
                }
            }
        }

        // 轮询输入（内联文本编辑时独占 PollTextEvent，严禁泄漏至全局热键）
        const KeyBindings& kb = KeyBindings::Instance();
        if (settings.IsOpen() && settings.IsEditingText()) {
            TextInputEvent tev;
            int text_events = 0;
            while (text_events < 64 && driver.PollTextEvent(tev)) {
                ++text_events;
                settings.HandleTextEvent(tev, canvas);
                if (!settings.IsEditingText()) break;
            }
        } else {
            KeyCode key = driver.PollKey();
            while (key != KeyCode::None) {
                if (!settings.IsCapturingKey() && !settings.IsEditingText() && kb.Matches(key, ActionId::BossKey)) {
                    if (!boss.IsActive()) {
                        RetroAudio::Instance().SilenceAll();
                        canvas.SetRawPassthrough(true);
                        boss.Activate();
                    } else {
                        boss.Deactivate();
                        canvas.SetRawPassthrough(false);
                    }
                    canvas.ForceRedraw();
                    key = driver.PollKey();
                    continue;
                }

                if (boss.IsActive()) {
                    key = driver.PollKey();
                    continue;
                }

                if (settings.IsOpen()) {
                    settings.HandleInput(key, canvas);
                    lobby.SetPalette(canvas.GetPalette(), false);
                    if (settings.IsEditingText()) break;
                } else if (manual.IsOpen()) {
                    manual.HandleInput(key);
                    if (manual.ConsumeOpenSettingsRequest()) {
                        settings.Open();
                    }
                } else if (shop.IsOpen()) {
                    shop.HandleInput(key);
                    if (shop.ConsumeSuppliesEnabledEvent() && lobby.IsDailyMode()) {
                        lobby.SetDailyMode(false);
                    }
                    if (!shop.IsOpen()) {
                        if (shop.ConsumeChangedOnClose()) {
                            cloud.NotifyProfileUpdated();
                        }
                        lobby.RefreshStats();
                        canvas.ForceRedraw();
                    }
                } else if (!lobby.IsLeaderboardOpen() && kb.Matches(key, ActionId::OpenSettings)) {
                    settings.Open();
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (!lobby.IsLeaderboardOpen() && kb.Matches(key, ActionId::OpenManual)) {
                    manual.Open("lobby");
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else if (!lobby.IsLeaderboardOpen() && kb.Matches(key, ActionId::OpenShop)) {
                    shop.Open(lobby.GetSelectedGameId());
                    RetroAudio::Instance().Play(SfxId::MenuSelect);
                } else {
                    lobby.HandleInput(key);
                }
                key = driver.PollKey();
            }
        }

        // 启动静默云端拉取合并或跨设备账户认领后，在主线程帧间安全重载配置与大厅战绩（老板键期间延后）
        if (!boss.IsActive() && (cloud.ConsumeArchiveMergedFlag() || settings.ConsumeAccountChanged())) {
            LoadUserPreferences(db, canvas);
            lobby.SetPalette(canvas.GetPalette(), false);
            lobby.RefreshStats();
            canvas.ForceRedraw();
        }

        LobbyAction action = lobby.ConsumeAction();
        if (action == LobbyAction::Exit) {
            running = false;
            break;
        } else if (action != LobbyAction::None) {
            std::unique_ptr<IGame> selected_game;
            switch (action) {
                case LobbyAction::LaunchDino:   selected_game = std::make_unique<DinoGame>(); break;
                case LobbyAction::LaunchSnake:  selected_game = std::make_unique<SnakeGame>(); break;
                case LobbyAction::LaunchTetris: selected_game = std::make_unique<TetrisGame>(); break;
                case LobbyAction::LaunchMario:  selected_game = std::make_unique<MarioGame>(); break;
                default: break;
            }
            if (selected_game) {
                ChallengeConfig lobby_cfg;
                if (lobby.IsDailyMode()) {
                    lobby_cfg.mode = RunMode::Daily;
                    lobby_cfg.seed_key = lobby.GetTodaySeed();
                    lobby_cfg.seed_value = DeriveChallengeSeed(selected_game->GetGameId(), lobby_cfg.seed_key);
                    lobby_cfg.ghost_enabled = true;
                }
                std::string exported_path;
                RunGameSession(std::move(selected_game), driver, canvas, custom_w, custom_h,
                               &lobby_cfg, nullptr, &exported_path);
                if (!exported_path.empty()) {
                    last_lobby_exported_path = exported_path;
                }
                // 从游戏返回大厅：同步最新调色盘、战绩与尺寸，零闪烁平滑接管
                lobby.SetPalette(canvas.GetPalette(), false);
                lobby.OnResize(canvas.GetWidth(), canvas.GetHeight());
                lobby.RefreshStats();
                driver.ClearScreen();
                canvas.ForceRedraw();
                last_frame_time = std::chrono::steady_clock::now();
                continue;
            }
        }

        if (boss.IsActive()) {
            boss.Update(dt);
            boss.Render(canvas);
        } else {
            lobby.Update(dt);
            settings.Update(dt);
            shop.Update(dt);
            lobby.Render(canvas);
            if (manual.IsOpen()) {
                manual.Render(canvas);
            }
            if (shop.IsOpen()) {
                shop.Render(canvas);
            }
            if (settings.IsOpen()) {
                settings.Render(canvas);
            }
        }
        canvas.Present();

        auto frame_end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 16666 - static_cast<int>(elapsed.count());
        if (sleep_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }

    RetroAudio::Instance().Shutdown();
    cloud.WaitForIdle(300);
    cloud.Stop();
    driver.Restore();
    std::cout << "\n[Retro Arcade] Thanks for playing! [Theme: "
              << PaletteDisplayName(lobby.GetPalette())
              << ", Lang: " << I18n::Instance().GetPreferenceAsciiName()
              << ", Cloud: " << cloud.GetStateLabel()
              << ", Pending: " << std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount()) << "]\n";
    if (!last_lobby_exported_path.empty()) {
        std::cout << "[Retro Arcade] Last Exported Ghost (.rghost): " << last_lobby_exported_path << "\n";
    }
    std::cout << std::endl;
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

// Day 6 云端异步同步、断网降级与脏数据重试自动化自测
void RunCloudSelfTest(const std::string& mock_url = "") {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 6] Running CloudSyncWorker Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    CleanupSqliteTestFiles("test_cloud_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_cloud_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_cloud_arcade.db!" << std::endl;
        std::exit(1);
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    ScopedIgnoreEnvEndpoint env_guard(true);
    cloud.Stop();
    cloud.SetTimeoutMs(1000);

    // 1. 验证离线/未配置端点时的静默本地优先降级（兼容编译期内置默认端点）
    cloud.SetEndpoint("offline");
    db.SetNickname("CloudTester");
    if (db.GetNickname() != "CloudTester") {
        std::cerr << "[FAIL] Nickname persistence failed!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Nickname persistence verified (CloudTester)" << std::endl;

    db.SaveScore("dino", 880, 5);
    if (db.GetPendingSyncCount() != 1) {
        std::cerr << "[FAIL] Expected 1 pending sync record after SaveScore, got: "
                  << db.GetPendingSyncCount() << std::endl;
        std::exit(1);
    }
    SyncSummary uncfg = cloud.SyncAllBlocking(false);
    if (uncfg.configured || db.GetPendingSyncCount() != 1) {
        std::cerr << "[FAIL] Unconfigured cloud sync should gracefully keep dirty record!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Unconfigured local-only graceful fallback verified (Pending=1)" << std::endl;

    // 2. 验证断网/不可达地址非阻塞写入与脏数据保留 (模拟拔网线 60 FPS 零阻断)
    cloud.SetEndpoint("http://127.0.0.1:1");
    cloud.Start();

    auto t0 = std::chrono::steady_clock::now();
    db.SaveScore("snake", 420, 4);
    db.SaveScore("tetris", 1600, 3);
    auto t1 = std::chrono::steady_clock::now();
    auto main_thread_us = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();

    if (main_thread_us > 150000) {
        std::cerr << "[FAIL] SaveScore blocked main thread too long: " << main_thread_us << "us" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Non-blocking SaveScore main-thread latency verified (" << main_thread_us << " us)" << std::endl;

    // 等待后台线程完成失败尝试
    if (!cloud.WaitForIdle(6000)) {
        std::cerr << "[FAIL] CloudSyncWorker did not become idle within timeout!" << std::endl;
        std::exit(1);
    }

    auto pending_after_offline = db.GetPendingSyncRecords();
    if (pending_after_offline.size() != 3) {
        std::cerr << "[FAIL] Expected 3 dirty records preserved after offline failure, got: "
                  << pending_after_offline.size() << std::endl;
        std::exit(1);
    }
    bool has_retry_and_err = true;
    for (const auto& rec : pending_after_offline) {
        if (rec.retry_count < 1 || rec.last_error.empty()) {
            has_retry_and_err = false;
        }
    }
    if (!has_retry_and_err || cloud.GetState() != CloudState::Offline) {
        std::cerr << "[FAIL] Offline failure metadata not recorded properly! State="
                  << cloud.GetStateLabel() << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Offline degradation & dirty outbox preservation verified (Pending=3, State=OFFLINE)" << std::endl;

    cloud.Stop();

    // 3. 若提供了本地 Mock Server 或真实 Worker URL，则执行全链路 HTTP 联调、补交、排行拉取与超时验证
    if (!mock_url.empty()) {
        std::cout << "[TEST] End-to-End Cloud HTTP Sync against: " << mock_url << std::endl;
        cloud.SetEndpoint(mock_url);
        cloud.SetTimeoutMs(2000);

        // 3.1 健康检查
        std::string health_detail;
        if (!cloud.CheckHealth(health_detail)) {
            std::cerr << "[FAIL] Health check failed: " << health_detail << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] GET /api/health verified (" << health_detail << ")" << std::endl;

        // 3.2 断网恢复后执行补交 (模拟 `retro sync`)
        SyncSummary resync = cloud.SyncAllBlocking(false);
        if (resync.attempted != 3 || resync.succeeded != 3 || resync.failed != 0 || db.GetPendingSyncCount() != 0) {
            std::cerr << "[FAIL] Dirty records re-sync failed! attempted=" << resync.attempted
                      << ", ok=" << resync.succeeded << ", fail=" << resync.failed
                      << ", remaining=" << db.GetPendingSyncCount() << std::endl;
            std::exit(1);
        }
        if (!db.IsGameSynced("dino") || !db.IsGameSynced("snake") || !db.IsGameSynced("tetris")) {
            std::cerr << "[FAIL] Synced flags not updated in SQLite!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Offline dirty records recovery (retro sync) verified (3/3 synced, Pending=0)" << std::endl;

        // 3.3 后台线程实时异步上报测试 (模拟游戏中触发 SaveScore)
        cloud.Start();
        db.SaveScore("mario", 16350, 12);
        if (!cloud.WaitForIdle(4000)) {
            std::cerr << "[FAIL] Async mario score sync timed out!" << std::endl;
            std::exit(1);
        }
        if (!db.IsGameSynced("mario") || db.GetPendingSyncCount() != 0) {
            std::cerr << "[FAIL] Background thread failed to sync mario score!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Live background async sync verified (mario=16350, Pending=0)" << std::endl;
        cloud.Stop();

        // 3.4 拉取云端排行榜并验证 JSON 解析与排序
        std::vector<CloudRankEntry> board;
        std::string lb_err;
        if (!cloud.FetchLeaderboard("mario", 10, board, lb_err)) {
            std::cerr << "[FAIL] FetchLeaderboard(mario) failed: " << lb_err << std::endl;
            std::exit(1);
        }
        bool found_self = false;
        for (const auto& entry : board) {
            if (entry.device_id == db.GetDeviceId() && entry.high_score == 16350 && entry.nickname == "CloudTester") {
                found_self = true;
                break;
            }
        }
        if (!found_self) {
            std::cerr << "[FAIL] Uploaded mario score not found in cloud leaderboard!" << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] GET /api/leaderboard & JSON parser verified (entries=" << board.size()
                  << ", top=" << board[0].nickname << ":" << board[0].high_score << ")" << std::endl;

        // 3.5 超时保护测试 (针对 /slow 路由模拟 3 秒阻塞，设置 1000ms 超时必须在 2.0s 内中断返回)
        cloud.SetEndpoint(mock_url + "/slow");
        cloud.SetTimeoutMs(1000);
        auto st0 = std::chrono::steady_clock::now();
        std::vector<CloudRankEntry> slow_board;
        std::string slow_err;
        bool slow_ok = cloud.FetchLeaderboard("dino", 5, slow_board, slow_err);
        auto st1 = std::chrono::steady_clock::now();
        auto slow_ms = std::chrono::duration_cast<std::chrono::milliseconds>(st1 - st0).count();
        if (slow_ok || slow_ms > 2200) {
            std::cerr << "[FAIL] Timeout protection failed! ok=" << slow_ok
                      << ", elapsed=" << slow_ms << "ms, err=" << slow_err << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Strict timeout guard verified (aborted in " << slow_ms
                  << "ms, err=" << slow_err << ")" << std::endl;

        // 3.6 v1.3.0 方案 A 总榜归一化精确数值 + 周榜/历史榜 + 参数筛选 + 零 sync_code 泄露验证
        cloud.SetEndpoint(mock_url);
        cloud.SetTimeoutMs(2000);

        const std::string code_a = GenerateSyncCode();
        const std::string code_b = GenerateSyncCode();
        const std::string db_a = "test_v130_devA.db";
        const std::string db_b = "test_v130_devB.db";
        const std::string db_a2 = "test_v130_devA2.db";
        CleanupSqliteTestFiles(db_a);
        CleanupSqliteTestFiles(db_b);
        CleanupSqliteTestFiles(db_a2);

        // Player A: Standard Dino=2000 (top1), Custom Dino (small/high/137)=9999, Custom Snake (small/medium/100)=4444, Profile ts=1800000500
        db.Close();
        db.Open(db_a);
        cloud.SetEndpoint(mock_url);
        db.SetSyncCode(code_a);
        db.SetNickname("Alpha");
        db.SetConfig("palette", "matrix");
        db.SetConfig("lang", "zh");
        db.MarkProfileDirty(1800000500LL);
        std::string prof_err;
        if (!cloud.PushProfileBlocking(prof_err)) {
            std::cerr << "[FAIL] POST /api/profile for Alpha failed: " << prof_err << std::endl;
            std::exit(1);
        }
        db.SaveRunRecord("dino", RunParamKey{"medium", "medium", 100}, 2000, 10, false);
        db.SaveRunRecord("dino", RunParamKey{"small", "high", 137}, 9999, 5, false);
        db.SaveRunRecord("snake", RunParamKey{"small", "medium", 100}, 4444, 2, false);
        SyncSummary sa = cloud.SyncAllBlocking(false);
        if (sa.failed != 0 || sa.succeeded < 3) {
            std::cerr << "[FAIL] Alpha score sync failed! ok=" << sa.succeeded << ", fail=" << sa.failed << std::endl;
            std::exit(1);
        }
        std::string pid_a = db.GetPublicId();

        // Player B: Standard Dino=1000, Standard Mario=20000 (top1, cleared=true)
        db.Close();
        db.Open(db_b);
        cloud.SetEndpoint(mock_url);
        db.SetSyncCode(code_b);
        db.SetNickname("Beta");
        db.MarkProfileDirty(1800000400LL);
        cloud.PushProfileBlocking(prof_err);
        db.SaveRunRecord("dino", RunParamKey{"medium", "medium", 100}, 1000, 4, false);
        db.SaveRunRecord("mario", RunParamKey{"default", "medium", 100}, 20000, 20, true);
        SyncSummary sb = cloud.SyncAllBlocking(false);
        if (sb.failed != 0 || sb.succeeded < 2) {
            std::cerr << "[FAIL] Beta score sync failed!" << std::endl;
            std::exit(1);
        }
        std::string pid_b = db.GetPublicId();

        // Verify Plan-A Overall math:
        // Alpha: dino=2000/2000 -> norm=1000, others=0 => overall = round(1000 * 0.25) = 250
        // Beta : dino=1000/2000 -> norm=500, mario=20000/20000 -> norm=1000 => overall = round(1500 * 0.25) = 375
        OverallBoardSnapshot ov_weekly;
        if (!cloud.FetchOverallLeaderboardBlocking(LeaderboardScope::Weekly, 15, ov_weekly) || !ov_weekly.ok) {
            std::cerr << "[FAIL] GET /api/leaderboard/overall failed: " << ov_weekly.error << std::endl;
            std::exit(1);
        }
        int alpha_overall = -1, beta_overall = -1;
        for (const auto& e : ov_weekly.entries) {
            if (e.public_id == pid_a) alpha_overall = e.overall_score;
            if (e.public_id == pid_b) beta_overall = e.overall_score;
            if (e.public_id.find("RETRO-") != std::string::npos || e.nickname.find("RETRO-") != std::string::npos) {
                std::cerr << "[FAIL] sync_code leaked into overall leaderboard!" << std::endl;
                std::exit(1);
            }
        }
        if (alpha_overall != 250 || beta_overall != 375) {
            std::cerr << "[FAIL] Plan-A overall math mismatch! Expected Alpha=250 & Beta=375, got Alpha="
                      << alpha_overall << ", Beta=" << beta_overall << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Plan-A Overall normalization exact math verified (Alpha=250, Beta=375, top1_dino="
                  << ov_weekly.top1_dino << ", top1_mario=" << ov_weekly.top1_mario << ")" << std::endl;

        // Verify parameter isolation: standard Dino top is 2000 (NOT 9999), custom (small/high/137) top is 9999,
        // custom Snake small map (4444) stays strictly isolated from standard Snake medium map (and legacy map=default query works)
        GameBoardSnapshot dino_std, dino_custom, snake_small, snake_legacy_default;
        if (!cloud.FetchGameLeaderboardBlocking("dino", LeaderboardScope::Weekly, StandardParamKeyForGame("dino"), 10, dino_std) ||
            !cloud.FetchGameLeaderboardBlocking("dino", LeaderboardScope::AllTime, RunParamKey{"small", "high", 137}, 10, dino_custom) ||
            !cloud.FetchGameLeaderboardBlocking("snake", LeaderboardScope::AllTime, RunParamKey{"small", "medium", 100}, 10, snake_small) ||
            !cloud.FetchGameLeaderboardBlocking("snake", LeaderboardScope::AllTime, RunParamKey{"default", "medium", 100}, 10, snake_legacy_default)) {
            std::cerr << "[FAIL] GET /api/leaderboard/game failed!" << std::endl;
            std::exit(1);
        }
        if (dino_std.entries.empty() || dino_std.entries[0].high_score != 2000 ||
            dino_custom.entries.empty() || dino_custom.entries[0].high_score != 9999 || dino_custom.is_standard ||
            snake_small.entries.empty() || snake_small.entries[0].high_score != 4444 || snake_small.is_standard ||
            !snake_legacy_default.is_standard) {
            std::cerr << "[FAIL] Parameter bucket isolation failed! std_top="
                      << (dino_std.entries.empty() ? -1 : dino_std.entries[0].high_score)
                      << ", custom_top=" << (dino_custom.entries.empty() ? -1 : dino_custom.entries[0].high_score)
                      << ", snake_small=" << (snake_small.entries.empty() ? -1 : snake_small.entries[0].high_score) << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Per-game Weekly/AllTime & param bucket isolation verified (dino std=2000, custom 1.37x=9999, snake small=4444)" << std::endl;

        // 3.7 跨设备 Sync Code 认领合并 + 404 不覆盖原码 + 服务端 LWW 防旧覆盖
        db.Close();
        db.Open(db_a2);
        cloud.SetEndpoint(mock_url);
        std::string dev2_orig_code = db.GetSyncCode();
        db.SetNickname("Device2Old");
        db.SetConfig("palette", "amber");
        db.MarkProfileDirty(1800000100LL); // older than Alpha's 1800000500
        db.SaveRunRecord("tetris", RunParamKey{"default", "medium", 100}, 5500, 11, false); // superior local score

        // 404 test: bad sync code must NOT overwrite dev2_orig_code
        LinkAccountResult bad_link;
        if (cloud.LinkAccountBlocking("RETRO-ZZZZ-ZZZZ", bad_link) ||
            bad_link.error != "sync_code_not_found" ||
            db.GetSyncCode() != dev2_orig_code) {
            std::cerr << "[FAIL] 404 sync_code_not_found guard failed! err=" << bad_link.error << std::endl;
            std::exit(1);
        }

        // Valid link to Alpha: merges Dino=2000 & 9999, applies newer Alpha profile (matrix/zh), pushes Tetris=5500 back up!
        LinkAccountResult ok_link;
        if (!cloud.LinkAccountBlocking(code_a, ok_link) || !ok_link.ok ||
            db.GetSyncCode() != code_a ||
            db.GetNickname() != "Alpha" ||
            db.GetConfig("palette") != "matrix" ||
            db.GetParamHighScore("dino", StandardParamKeyForGame("dino")) != 2000 ||
            db.GetParamHighScore("dino", RunParamKey{"small", "high", 137}) != 9999 ||
            db.GetParamHighScore("tetris", StandardParamKeyForGame("tetris")) != 5500) {
            std::cerr << "[FAIL] Cross-device SyncCode link & bidirectional merge failed! err=" << ok_link.error << std::endl;
            std::exit(1);
        }

        // Verify Device 2's Tetris=5500 was pushed back to cloud
        GameBoardSnapshot tetris_board;
        if (!cloud.FetchGameLeaderboardBlocking("tetris", LeaderboardScope::AllTime, StandardParamKeyForGame("tetris"), 10, tetris_board) ||
            tetris_board.entries.empty() || tetris_board.entries[0].high_score != 5500) {
            std::cerr << "[FAIL] Local-ahead Tetris=5500 was not pushed back to cloud on link!" << std::endl;
            std::exit(1);
        }

        // Verify server LWW rejects stale profile push (ts=1800000001 < 1800000500)
        db.SetNickname("StaleOverwrite");
        db.SetProfileUpdatedAt(1800000001LL);
        cloud.PushProfileBlocking(prof_err);
        if (db.GetNickname() != "Alpha") {
            std::cerr << "[FAIL] Server LWW did not protect newer profile from stale overwrite! got=" << db.GetNickname() << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Cross-device SyncCode link, 404 guard, bidirectional MAX merge & LWW verified" << std::endl;

        // 3.8 30 秒 TTL 缓存命中 + 3 秒强刷冷却 + 后台工作线程异步缓存拉取验证
        cloud.InvalidateLeaderboardCache();
        bool cd_blocked = false;
        bool first_req = cloud.RequestOverallLeaderboardRefresh(LeaderboardScope::Weekly, false, &cd_blocked);
        bool second_cached = cloud.RequestOverallLeaderboardRefresh(LeaderboardScope::Weekly, false, &cd_blocked);
        bool force_too_soon = cloud.RequestOverallLeaderboardRefresh(LeaderboardScope::Weekly, true, &cd_blocked);
        if (!first_req || second_cached || force_too_soon || !cd_blocked) {
            std::cerr << "[FAIL] 30s TTL cache / 3s cooldown failed! first=" << first_req
                      << ", cached=" << second_cached << ", force=" << force_too_soon
                      << ", cd=" << cd_blocked << std::endl;
            std::exit(1);
        }

        cloud.InvalidateLeaderboardCache();
        cloud.Start(false);
        RunParamKey std_dino_key = StandardParamKeyForGame("dino");
        cloud.RequestGameLeaderboardRefresh("dino", LeaderboardScope::Weekly, std_dino_key, true);
        if (!cloud.WaitForIdle(4000)) {
            std::cerr << "[FAIL] Async worker leaderboard refresh timed out!" << std::endl;
            std::exit(1);
        }
        GameBoardSnapshot async_dino;
        if (!cloud.GetGameLeaderboardCached("dino", LeaderboardScope::Weekly, std_dino_key, async_dino) ||
            !async_dino.ok || async_dino.is_loading ||
            async_dino.entries.empty() || async_dino.entries[0].high_score != 2000) {
            std::cerr << "[FAIL] Async worker leaderboard cache did not populate expected Dino board!" << std::endl;
            std::exit(1);
        }
        cloud.Stop();
        std::cout << "  [PASS] 30s TTL cache, 3s cooldown & async worker leaderboard refresh verified" << std::endl;

        // 3.9 Stop() 毫秒级取消在途 5.0s 慢请求（验证不阻塞退出、不误标 ONLINE 且不污染 retry_count）
        cloud.SetEndpoint(mock_url + "/slow");
        cloud.SetTimeoutMs(5000);
        db.SaveScore("dino", 2500, 1);
        cloud.Start(false);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        auto cancel_t0 = std::chrono::steady_clock::now();
        cloud.Stop();
        auto cancel_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - cancel_t0)
                             .count();
        auto pending_after_cancel = db.GetPendingParamSyncRecords();
        bool found_cancel_err = false;
        for (const auto& pr : pending_after_cancel) {
            if (pr.last_error == "request_cancelled") {
                found_cancel_err = true;
            }
        }
        if (cancel_ms > 1000 || cloud.GetState() == CloudState::Online || found_cancel_err) {
            std::cerr << "[FAIL] Stop() cancellation failed! cancel_ms=" << cancel_ms
                      << ", state=" << cloud.GetStateLabel()
                      << ", cancel_err=" << found_cancel_err << std::endl;
            std::exit(1);
        }
        std::cout << "  [PASS] Stop() millisecond cancellation verified (stopped in " << cancel_ms
                  << "ms, state=" << cloud.GetStateLabel() << ", clean outbox)" << std::endl;

        db.Close();
        CleanupSqliteTestFiles(db_a);
        CleanupSqliteTestFiles(db_b);
        CleanupSqliteTestFiles(db_a2);
    }

    cloud.SetTimeoutMs(5000);
    db.Close();
    CleanupSqliteTestFiles("test_cloud_arcade.db");
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL Day 6 Cloud Sync Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// CLI: retro sync — v1.3.0 完整双向同步 (云端拉取合并 + 个人偏好推送 + 参数战绩补交)
int RunSyncCommand() {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[ERROR] Failed to open local SQLite database.\n";
        return 1;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    std::string endpoint = cloud.GetEndpoint();
    WeekInfo week = GetCurrentUtc8WeekInfo();

    std::cout << "\n===============================================================\n";
    std::cout << "   R E T R O   A R C A D E   //   C L O U D   S Y N C  v1.5.1\n";
    std::cout << "===============================================================\n";
    std::cout << "  Player    : " << db.GetNickname() << " (#" << db.GetPublicId() << ")\n";
    std::cout << "  Sync Code : " << MaskSyncCode(db.GetSyncCode(), true) << "\n";
    std::cout << "  Week      : " << week.week_id << " (Reset in " << FormatWeekCountdown(week.seconds_until_reset, false) << ")\n";
    std::cout << "  Endpoint  : " << (endpoint.empty() ? "(not configured / local-only)" : endpoint) << "\n";
    std::cout << "---------------------------------------------------------------\n";

    if (!cloud.IsConfigured()) {
        int pending = std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount());
        std::cout << "  [LOCAL-ONLY] Cloud endpoint is not configured yet.\n";
        std::cout << "  Pending local records waiting for sync: " << pending << "\n\n";
        std::cout << "  Bind your Cloudflare Worker URL via:\n";
        std::cout << "    retro config set-url https://retro-arcade-cloud.<subdomain>.workers.dev\n";
        std::cout << "  Or configure inline in Lobby [O] Settings -> Cloud Endpoint.\n";
        std::cout << "===============================================================\n\n";
        db.Close();
        return 0;
    }

    SyncSummary summary = cloud.SyncAllBlocking(true);
    std::cout << "  Pull/Merge: " << (summary.pulled_archive ? "OK" : "SKIPPED/OFFLINE")
              << " (personal=" << summary.personal_merged
              << ", weekly=" << summary.weekly_merged
              << (summary.preferences_updated ? ", prefs updated" : "") << ")\n";
    std::cout << "  Profile   : " << (summary.profile_synced ? "SYNCED" : "PENDING/OFFLINE") << "\n";
    std::cout << "---------------------------------------------------------------\n";

    if (summary.attempted == 0) {
        std::cout << "  No local parameter records recorded yet. Play a game first!\n";
    } else {
        std::cout << "  " << std::left << std::setw(8) << "GAME"
                  << std::setw(18) << "PARAMS"
                  << std::setw(9) << "HIGH"
                  << std::setw(7) << "PLAYS"
                  << std::setw(7) << "COINS"
                  << "STATUS\n";
        std::cout << "  -----------------------------------------------------------\n";
        for (const auto& item : summary.items) {
            std::string ptag = (item.game_id == "mario")
                ? "std"
                : ((GameHasMapSize(item.game_id) ? (item.params.map_size.substr(0, 1) + "/") : "") +
                   item.params.speed_tier + "/" + item.params.FormatAccelLabel());
            std::cout << "  " << std::left << std::setw(8) << item.game_id
                      << std::setw(18) << ptag
                      << std::setw(9) << item.high_score
                      << std::setw(7) << item.play_count
                      << std::setw(7) << item.total_coins;
            if (item.success) {
                std::cout << "SYNCED";
                if (item.cloud_rank > 0) std::cout << " (#" << item.cloud_rank << ")";
            } else {
                std::cout << "OFFLINE (" << item.error_message << ")";
            }
            std::cout << "\n";
        }
        std::cout << "---------------------------------------------------------------\n";
        std::cout << "  Summary   : " << summary.succeeded << "/" << summary.attempted
                  << " synced, " << summary.failed << " pending (" << summary.elapsed_ms << "ms)\n";
    }

    std::cout << "===============================================================\n\n";
    db.Close();
    return summary.failed == 0 ? 0 : 2;
}

// CLI: retro rank [overall|dino|snake|tetris|mario] [--scope weekly|alltime] [--map <s|m|l>] [--speed <tier>] [--accel <alpha>]
int RunRankCommand(int argc, char* argv[]) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[ERROR] Failed to open local SQLite database.\n";
        return 1;
    }

    std::string target = "";
    LeaderboardScope scope = LeaderboardScope::Weekly;
    bool has_map = false, has_speed = false, has_accel = false;
    std::string map_arg = "medium";
    std::string speed_arg = "medium";
    int accel_bps_arg = 100;

    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        std::string al = ToLowerAsciiTrimmed(a);
        if (al == "--scope" && i + 1 < argc) {
            std::string sv = ToLowerAsciiTrimmed(argv[++i]);
            if (sv == "alltime" || sv == "all" || sv == "history") {
                scope = LeaderboardScope::AllTime;
            } else if (sv == "weekly" || sv == "week") {
                scope = LeaderboardScope::Weekly;
            } else {
                std::cerr << "[ERROR] Invalid --scope value (use: weekly | alltime)\n";
                db.Close();
                return 1;
            }
        } else if (al == "--map" && i + 1 < argc) {
            ArenaMapSize ms = ArenaMapSize::Medium;
            if (!GameplayConfig::TryParseArenaMapSize(argv[++i], ms)) {
                std::cerr << "[ERROR] Invalid --map value (use: small | medium | large)\n";
                db.Close();
                return 1;
            }
            map_arg = GameplayConfig::ArenaMapSizeToString(ms);
            has_map = true;
        } else if (al == "--speed" && i + 1 < argc) {
            SpeedTier st = SpeedTier::Medium;
            if (!GameplayConfig::TryParseSpeedTier(argv[++i], st)) {
                std::cerr << "[ERROR] Invalid --speed value (use: low | medium | high | extra_high)\n";
                db.Close();
                return 1;
            }
            speed_arg = GameplayConfig::SpeedTierToString(st);
            has_speed = true;
        } else if (al == "--accel" && i + 1 < argc) {
            float alpha = 1.0f;
            if (!GameplayConfig::TryParseAccelAlpha(argv[++i], alpha)) {
                std::cerr << "[ERROR] Invalid --accel value (use 0.0 .. 3.0)\n";
                db.Close();
                return 1;
            }
            accel_bps_arg = AccelAlphaToBps(alpha);
            has_accel = true;
        } else if (a.rfind("--", 0) == 0) {
            std::cerr << "[ERROR] Unknown option: " << a << "\n";
            db.Close();
            return 1;
        } else if (target.empty()) {
            target = al;
        }
    }

    const std::vector<std::string> all_games = {"dino", "snake", "tetris", "mario"};
    bool show_overall = (target.empty() || target == "overall" || target == "all");
    std::vector<std::string> target_games;

    if (target.empty() || target == "all") {
        target_games = all_games;
    } else if (target == "overall") {
        // overall only
    } else if (std::find(all_games.begin(), all_games.end(), target) != all_games.end()) {
        target_games.push_back(target);
    } else {
        std::cerr << "[ERROR] Unknown rank target: " << target
                  << " (use: overall | dino | snake | tetris | mario)\n";
        db.Close();
        return 1;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    WeekInfo week = GetCurrentUtc8WeekInfo();
    std::string scope_label = (scope == LeaderboardScope::Weekly) ? "WEEKLY" : "ALL-TIME";
    std::string my_pid = db.GetPublicId();

    std::cout << "\n=======================================================================\n";
    std::cout << "   R E T R O   A R C A D E   //   L E A D E R B O A R D  [" << scope_label << "]\n";
    std::cout << "=======================================================================\n";
    std::cout << "  Player    : " << db.GetNickname() << " (#" << my_pid << ")\n";
    std::cout << "  Week      : " << week.week_id << " (Reset in " << FormatWeekCountdown(week.seconds_until_reset, false) << ")\n";
    std::cout << "-----------------------------------------------------------------------\n";

    std::cout << "  [LOCAL STANDARD RANKED PERSONAL BESTS]\n";
    std::cout << "  " << std::left << std::setw(10) << "GAME"
              << std::setw(12) << "ALL-TIME"
              << std::setw(10) << "PLAYS"
              << std::setw(10) << "COINS"
              << "CLOUD SYNC\n";
    std::cout << "  -------------------------------------------------------------------\n";
    for (const auto& g : (target_games.empty() ? all_games : target_games)) {
        GameStats s = db.GetGameStats(g);
        int std_pb = db.GetParamHighScore(g, StandardParamKeyForGame(g));
        std::string sync_tag = (s.play_count == 0) ? "-" : (db.IsGameSynced(g) ? "SYNCED" : "PENDING");
        std::cout << "  " << std::left << std::setw(10) << g
                  << std::setw(12) << std_pb
                  << std::setw(10) << s.play_count
                  << std::setw(10) << s.total_coins
                  << sync_tag << "\n";
    }

    std::cout << "-----------------------------------------------------------------------\n";
    if (!cloud.IsConfigured()) {
        std::cout << "  [LOCAL-ONLY] Cloud endpoint not configured.\n";
        std::cout << "  Configure via: retro config set-url <your-worker-url>\n";
        std::cout << "  Or inspect local parameter matrix: retro stats\n";
        std::cout << "=======================================================================\n\n";
        db.Close();
        return 0;
    }

    bool cloud_offline = false;
    if (show_overall) {
        OverallBoardSnapshot snap;
        std::cout << "  [CLOUD OVERALL LEADERBOARD — PLAN A (0..1000, 25%/GAME, " << scope_label << ")]\n";
        if (!cloud.FetchOverallLeaderboardBlocking(scope, 15, snap)) {
            std::cout << "  [OFFLINE] Cloud unavailable (" << snap.error << ").\n";
            if (cloud.GetState() == CloudState::Offline) {
                cloud_offline = true;
            }
        } else if (snap.entries.empty()) {
            std::cout << "  (No cloud scores submitted yet in this scope)\n";
        } else {
            std::cout << "  " << std::left << std::setw(6) << "RANK"
                      << std::setw(18) << "PLAYER"
                      << std::setw(9) << "OVERALL"
                      << std::setw(8) << "DINO"
                      << std::setw(8) << "SNAKE"
                      << std::setw(8) << "TETRIS"
                      << "MARIO\n";
            for (const auto& e : snap.entries) {
                std::string marker = (e.public_id == my_pid) ? " *" : "";
                std::cout << "  " << std::left << std::setw(6) << ("#" + std::to_string(e.rank))
                          << std::setw(18) << (e.nickname + marker)
                          << std::setw(9) << e.overall_score
                          << std::setw(8) << e.dino_score
                          << std::setw(8) << e.snake_score
                          << std::setw(8) << e.tetris_score
                          << e.mario_score << "\n";
            }
            if (snap.has_my_entry && snap.my_entry.rank > static_cast<int>(snap.entries.size())) {
                std::cout << "  -------------------------------------------------------------------\n";
                std::cout << "  MY RANK: #" << snap.my_entry.rank << "  " << snap.my_entry.nickname
                          << "  OVERALL=" << snap.my_entry.overall_score << "\n";
            }
        }
        std::cout << "\n";
    }

    for (const auto& g : target_games) {
        if (cloud_offline) {
            std::cout << "  [OFFLINE] Skipping remaining cloud leaderboard requests (endpoint unreachable).\n";
            break;
        }
        RunParamKey key = StandardParamKeyForGame(g);
        if (has_map && GameHasMapSize(g)) key.map_size = map_arg;
        if (has_speed && g != "mario") key.speed_tier = speed_arg;
        if (has_accel && g != "mario") key.accel_bps = accel_bps_arg;
        key = NormalizeParamKey(g, key);

        GameBoardSnapshot gsnap;
        std::cout << "  >> " << g << " [" << scope_label << " | "
                  << (IsStandardRankedConfig(g, key) ? "STANDARD" : "CUSTOM") << ": "
                  << key.ToCanonicalKey() << "] <<\n";
        if (!cloud.FetchGameLeaderboardBlocking(g, scope, key, 10, gsnap)) {
            std::cout << "     [OFFLINE] Cloud unavailable (" << gsnap.error << ").\n";
            if (cloud.GetState() == CloudState::Offline) {
                cloud_offline = true;
            }
            continue;
        }
        if (gsnap.entries.empty()) {
            std::cout << "     (No cloud scores recorded for this parameter combo yet)\n";
            continue;
        }
        std::cout << "     " << std::left << std::setw(6) << "RANK"
                  << std::setw(18) << "PLAYER"
                  << std::setw(12) << "HIGH SCORE"
                  << std::setw(8) << "PLAYS"
                  << std::setw(8) << "COINS"
                  << (g == "mario" ? "CLEARED\n" : "\n");
        for (const auto& e : gsnap.entries) {
            std::string marker = (e.public_id == my_pid) ? " *" : "";
            std::cout << "     " << std::left << std::setw(6) << ("#" + std::to_string(e.rank))
                      << std::setw(18) << (e.nickname + marker)
                      << std::setw(12) << e.high_score
                      << std::setw(8) << e.play_count
                      << std::setw(8) << e.total_coins
                      << (g == "mario" ? (e.best_cleared ? "YES\n" : "NO\n") : "\n");
        }
    }

    std::cout << "=======================================================================\n\n";
    db.Close();
    return 0;
}

// CLI: retro stats [dino|snake|tetris|mario] — 打印本地生涯/周汇总与二维参数联表矩阵
int RunStatsCommand(int argc, char* argv[]) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[ERROR] Failed to open local SQLite database.\n";
        return 1;
    }

    std::string filter = (argc >= 3) ? ToLowerAsciiTrimmed(argv[2]) : "";
    const std::vector<std::string> all_games = {"dino", "snake", "tetris", "mario"};
    std::vector<std::string> games;
    if (filter.empty() || filter == "all") {
        games = all_games;
    } else if (std::find(all_games.begin(), all_games.end(), filter) != all_games.end()) {
        games.push_back(filter);
    } else {
        std::cerr << "[ERROR] Unknown game: " << filter << " (use: dino | snake | tetris | mario)\n";
        db.Close();
        return 1;
    }

    WeekInfo week = GetCurrentUtc8WeekInfo();
    int life_plays = 0, life_coins = 0, wk_plays = 0, wk_coins = 0;
    db.GetLifetimeSummary(life_plays, life_coins);
    db.GetWeeklySummary(week.week_id, wk_plays, wk_coins);

    std::cout << "\n===============================================================================\n";
    std::cout << "   R E T R O   A R C A D E   //   P E R S O N A L   D A T A   C E N T E R\n";
    std::cout << "===============================================================================\n";
    std::cout << "  Player    : " << db.GetNickname() << " (#" << db.GetPublicId() << ")"
              << "   Sync Code: " << MaskSyncCode(db.GetSyncCode(), true) << "\n";
    std::cout << "  Lifetime  : " << life_plays << " plays / " << life_coins << " coins"
              << "   |   " << week.week_id << ": " << wk_plays << " plays / " << wk_coins
              << " coins (Reset in " << FormatWeekCountdown(week.seconds_until_reset, false) << ")\n";
    std::cout << "-------------------------------------------------------------------------------\n";

    const char* speed_order[4] = {"low", "medium", "high", "extra_high"};
    const char* speed_labels[4] = {"LOW  ", "MED  ", "HIGH ", "XHIGH"};

    for (const auto& gid : games) {
        auto recs = db.GetPersonalRecords(gid);
        if (gid == "mario") {
            auto wk_m = db.GetWeeklyRecords(week.week_id, "mario");
            ParamRecord lm = recs.empty() ? ParamRecord{} : recs.front();
            ParamRecord wm = wk_m.empty() ? ParamRecord{} : wk_m.front();
            std::cout << "\n  [ MARIO 1-1 ]\n";
            std::cout << "    All-Time PB : " << lm.high_score
                      << "   Weekly PB: " << wm.high_score
                      << "   Stage Cleared: " << (lm.best_cleared ? "YES *" : "NO")
                      << "   Plays: " << lm.play_count << "   Coins: " << lm.total_coins << "\n";
            continue;
        }

        bool has_maps = GameHasMapSize(gid);
        std::vector<std::string> maps = has_maps
            ? std::vector<std::string>{"small", "medium", "large"}
            : std::vector<std::string>{"default"};

        for (const auto& map_sz : maps) {
            std::map<std::string, int> grid;
            std::vector<ParamRecord> overflow;
            for (const auto& r : recs) {
                if (r.params.map_size != map_sz) continue;
                if (IsPresetAccelBps(r.params.accel_bps)) {
                    grid[r.params.speed_tier + "|" + std::to_string(r.params.accel_bps)] = r.high_score;
                } else {
                    overflow.push_back(r);
                }
            }
            if (has_maps && map_sz != "medium" && grid.empty() && overflow.empty()) {
                continue; // Keep CLI concise: always print standard medium map; print small/large when played
            }
            std::cout << "\n  [ " << gid << " | map=" << map_sz << " ] (* = Standard Ranked)\n";
            std::cout << "    SPD\\a  ";
            for (int bps : kPresetAccelBps) {
                RunParamKey tmp{"default", "medium", bps};
                std::cout << std::right << std::setw(7) << tmp.FormatAccelLabel();
            }
            std::cout << "\n";

            bool is_std_map = (!has_maps || map_sz == "medium");
            for (int s = 0; s < 4; ++s) {
                std::cout << "    " << speed_labels[s] << "  ";
                for (int bps : kPresetAccelBps) {
                    auto it = grid.find(std::string(speed_order[s]) + "|" + std::to_string(bps));
                    int val = (it != grid.end()) ? it->second : 0;
                    bool std_cell = is_std_map && (s == 1) && (bps == 100);
                    std::string cell = val > 0
                        ? (std_cell ? ("*" + std::to_string(val)) : std::to_string(val))
                        : (std_cell ? "*-" : "-");
                    std::cout << std::right << std::setw(7) << cell;
                }
                std::cout << "\n";
            }
            if (!overflow.empty()) {
                std::cout << "    Other a:";
                for (const auto& r : overflow) {
                    std::cout << " " << r.params.speed_tier << "/" << r.params.FormatAccelLabel()
                              << "=" << r.high_score;
                }
                std::cout << "\n";
            }
        }
    }

    std::cout << "===============================================================================\n\n";
    db.Close();
    return 0;
}

// CLI: retro account [show [--reveal] | link <RETRO-XXXX-XXXX>]
int RunAccountCommand(int argc, char* argv[]) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[ERROR] Failed to open local SQLite database.\n";
        return 1;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    std::string sub = (argc >= 3) ? ToLowerAsciiTrimmed(argv[2]) : "show";

    if (sub == "show") {
        bool reveal = (argc >= 4 && std::string(argv[3]) == "--reveal");
        std::string ep = cloud.GetEndpoint();
        std::string ep_label = cloud.IsForcedOffline()
            ? "(offline / disabled)"
            : (cloud.IsUsingDefaultEndpoint() ? (ep + " [OFFICIAL]") : (ep.empty() ? "(not configured / local-only)" : ep));
        int pending = std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount());

        std::cout << "\n=======================================================\n";
        std::cout << "   R E T R O   A R C A D E   //   A C C O U N T\n";
        std::cout << "=======================================================\n";
        std::cout << "  Nickname     : " << db.GetNickname() << "\n";
        std::cout << "  Public ID    : #" << db.GetPublicId() << "\n";
        std::cout << "  Sync Code    : " << (reveal ? db.GetSyncCode() : MaskSyncCode(db.GetSyncCode(), true))
                  << (reveal ? "  (PRIVATE - DO NOT SHARE PUBLICLY)" : "  (use --reveal to show full)") << "\n";
        std::string cloud_mode =
            (cloud.GetState() == CloudState::Unconfigured && cloud.IsConfigured())
                ? "READY"
                : cloud.GetStateLabel();
        std::cout << "  Cloud Mode   : " << cloud_mode << "\n";
        std::cout << "  Endpoint     : " << ep_label << "\n";
        std::cout << "  Pending Sync : " << pending << " record(s)\n";
        std::cout << "=======================================================\n\n";
        db.Close();
        return 0;
    }

    if (sub == "link" && argc >= 4) {
        std::string code = NormalizeSyncCode(argv[3]);
        if (!IsValidSyncCode(code)) {
            std::cerr << "[ERROR] Invalid sync code format. Expected: RETRO-XXXX-XXXX\n";
            db.Close();
            return 1;
        }
        if (!cloud.IsConfigured()) {
            std::cerr << "[ERROR] Cloud endpoint is not configured. Run: retro config set-url <url>\n";
            db.Close();
            return 1;
        }
        LinkAccountResult res;
        if (!cloud.LinkAccountBlocking(code, res)) {
            std::cerr << "[ERROR] Failed to link account: " << res.error
                      << " (local sync code preserved)\n";
            db.Close();
            return 2;
        }
        std::cout << "[OK] Account linked & cloud archive merged!\n";
        std::cout << "     Nickname : " << res.nickname << " (#" << res.public_id << ")\n";
        std::cout << "     Merged   : " << res.merge.personal_merged_count << " personal, "
                  << res.merge.weekly_merged_count << " weekly records"
                  << (res.merge.preferences_updated ? " (+ cloud preferences applied)" : "") << "\n";
        db.Close();
        return 0;
    }

    std::cout << "Usage:\n"
              << "  retro account show [--reveal]\n"
              << "  retro account link <RETRO-XXXX-XXXX>\n";
    db.Close();
    return 1;
}

// Day 7 ASCII 艺术大厅与全局调色盘自动化无头自测
void RunLobbySelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[Day 7] Running AsciiLobby & Palette Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    CleanupSqliteTestFiles("test_lobby_arcade.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_lobby_arcade.db")) {
        std::cerr << "[FAIL] Failed to open test_lobby_arcade.db!" << std::endl;
        std::exit(1);
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    ScopedIgnoreEnvEndpoint env_guard(true);
    cloud.Stop();
    cloud.SetEndpoint("offline");

    db.SaveScore("dino", 950, 8);
    db.SaveScore("mario", 14200, 11);

    AsciiLobby lobby;
    TerminalCanvas canvas(120, 80);
    lobby.Init(120, 80);

    // 1. 验证默认选中与上下环绕导航
    if (lobby.GetSelectedIndex() != 0 || lobby.GetSelectedGameId() != "dino") {
        std::cerr << "[FAIL] Lobby initial selection should be dino (0)!" << std::endl;
        std::exit(1);
    }
    lobby.HandleInput(KeyCode::Up); // 从 0 向上应环绕至 3 (mario)
    if (lobby.GetSelectedIndex() != 3 || lobby.GetSelectedGameId() != "mario") {
        std::cerr << "[FAIL] Lobby wrap-around UP navigation failed!" << std::endl;
        std::exit(1);
    }
    lobby.HandleInput(KeyCode::Key2); // 数字键直选 snake (1)
    if (lobby.GetSelectedIndex() != 1 || lobby.GetSelectedGameId() != "snake") {
        std::cerr << "[FAIL] Lobby numeric quick-select [2] failed!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Lobby cartridge wrap-around & quick-select [1-4] verified" << std::endl;

    // 2. 验证 Enter 触发启动动作
    lobby.HandleInput(KeyCode::Enter);
    if (lobby.ConsumeAction() != LobbyAction::LaunchSnake) {
        std::cerr << "[FAIL] Lobby Enter did not emit LaunchSnake action!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Lobby cartridge launch action dispatch verified (LaunchSnake)" << std::endl;

    // 3. 验证 T 键调色盘 7 主题完整轮播、新装默认 Midnight 与本地持久化
    PaletteTheme initial_theme = lobby.GetPalette();
    if (initial_theme != PaletteTheme::Midnight) {
        std::cerr << "[FAIL] Fresh Lobby should default to Midnight theme! got="
                  << PaletteToString(initial_theme) << std::endl;
        std::exit(1);
    }
    const PaletteTheme expected_cycle[kPaletteThemeCount] = {
        PaletteTheme::Warm,
        PaletteTheme::Paper,
        PaletteTheme::NES,
        PaletteTheme::Matrix,
        PaletteTheme::GameBoy,
        PaletteTheme::Amber,
        PaletteTheme::Midnight
    };
    for (int step = 0; step < kPaletteThemeCount; ++step) {
        lobby.HandleInput(KeyCode::KeyT);
        if (lobby.GetPalette() != expected_cycle[step] ||
            db.GetConfig("palette") != PaletteToString(expected_cycle[step])) {
            std::cerr << "[FAIL] 7-theme cycle mismatch at step " << step
                      << "! expected=" << PaletteToString(expected_cycle[step])
                      << ", got=" << PaletteToString(lobby.GetPalette()) << std::endl;
            std::exit(1);
        }
        lobby.Update(0.03f);
        lobby.Render(canvas);
    }
    // 验证 GameBoy 色彩滤镜算法正确映射
    Pixel mapped = ApplyPalette(colors::CyberCyan, PaletteTheme::GameBoy);
    if (mapped != colors::GbLight && mapped != colors::GbLightest &&
        mapped != colors::GbDark && mapped != colors::GbDarkest) {
        std::cerr << "[FAIL] GameBoy palette filter returned out-of-palette pixel!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] 7-theme palette hot-swap, full render & SQLite persistence verified (Midnight->Warm->Paper->NES->Matrix->GameBoy->Amber->Midnight)" << std::endl;

    // 4. 验证 L 键排行榜覆盖层开关与宽/窄视口渲染稳定性
    lobby.HandleInput(KeyCode::KeyL);
    if (!lobby.IsLeaderboardOpen()) {
        std::cerr << "[FAIL] Leaderboard overlay did not open on KeyL!" << std::endl;
        std::exit(1);
    }
    lobby.Update(0.05f);
    lobby.Render(canvas); // 宽屏渲染带排行榜覆盖层

    lobby.HandleInput(KeyCode::Escape);
    if (lobby.IsLeaderboardOpen()) {
        std::cerr << "[FAIL] Leaderboard overlay did not close on Escape!" << std::endl;
        std::exit(1);
    }

    // 窄屏极限缩放测试 (60x30)
    canvas.Resize(60, 30);
    lobby.OnResize(60, 30);
    lobby.Update(0.05f);
    lobby.Render(canvas);
    std::cout << "[PASS] Leaderboard overlay & responsive wide/narrow rendering verified" << std::endl;

    // 5. 验证 Q 键退出动作
    lobby.HandleInput(KeyCode::KeyQ);
    if (lobby.ConsumeAction() != LobbyAction::Exit) {
        std::cerr << "[FAIL] KeyQ did not emit LobbyAction::Exit!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Lobby clean exit dispatch verified" << std::endl;

    db.Close();
    CleanupSqliteTestFiles("test_lobby_arcade.db");
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL Day 7 AsciiLobby Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// CLI: retro config [show | set-url <url> | set-name <name> | set-key <key> | set-theme <theme> | clear-url]
int RunConfigCommand(int argc, char* argv[]) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[ERROR] Failed to open local SQLite database.\n";
        return 1;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    I18n::Instance().LoadFromDatabase();
    std::string action = (argc >= 3) ? argv[2] : "show";
    int exit_code = 0;

    auto toLowerAscii = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };

    if (action == "set-url" && argc >= 4) {
        std::string url = argv[3];
        std::string url_l = toLowerAscii(url);
        if (url_l == "offline" || url_l == "off" || url_l == "none") {
            cloud.SetEndpoint("offline");
            std::cout << "[OK] Cloud switched to local-only offline mode.\n";
        } else if (!IsValidCloudUrl(url)) {
            std::cerr << "[ERROR] Invalid URL: must be a valid http(s)://host... URL or 'offline'\n";
            db.Close();
            return 1;
        } else {
            cloud.SetEndpoint(url);
            std::cout << "[OK] Cloud endpoint saved: " << cloud.GetEndpoint() << "\n";
        }
    } else if (action == "clear-url") {
        cloud.SetEndpoint("");
        std::cout << "[OK] Cloud endpoint cleared (using default or local-only mode).\n";
    } else if (action == "set-name" && argc >= 4) {
        db.SetNickname(argv[3]);
        db.MarkProfileDirty();
        db.QueueAllParamRecordsForSync();
        std::cout << "[OK] Player nickname updated: " << db.GetNickname() << "\n";
    } else if (action == "set-key" && argc >= 4) {
        cloud.SetApiKey(argv[3]);
        std::cout << "[OK] Cloud API key saved.\n";
    } else if (action == "set-theme" && argc >= 4) {
        std::string raw_t = toLowerAscii(argv[3]);
        bool known = (raw_t == "midnight" || raw_t == "soft" || raw_t == "dark" || raw_t == "default" ||
                      raw_t == "warm" || raw_t == "gruvbox" || raw_t == "cozy" ||
                      raw_t == "paper" || raw_t == "light" || raw_t == "day" ||
                      raw_t == "nes" || raw_t == "classic" ||
                      raw_t == "matrix" || raw_t == "green" ||
                      raw_t == "gameboy" || raw_t == "gb" || raw_t == "dmg" ||
                      raw_t == "amber" || raw_t == "crt");
        if (!known) {
            std::cerr << "[ERROR] Invalid theme: " << argv[3]
                      << " (use: midnight | warm | paper | nes | matrix | gameboy | amber)\n";
            db.Close();
            return 1;
        }
        PaletteTheme t = PaletteFromString(raw_t);
        db.SetConfig("palette", PaletteToString(t));
        db.MarkProfileDirty();
        std::cout << "[OK] Retro color theme saved: " << PaletteDisplayName(t) << " (" << PaletteToString(t) << ")\n";
    } else if (action == "set-border" && argc >= 4) {
        std::string raw_b = toLowerAscii(argv[3]);
        bool known_b = (raw_b == "auto" || raw_b == "rounded" || raw_b == "round" || raw_b == "unicode" ||
                        raw_b == "sharp" || raw_b == "box" || raw_b == "square" ||
                        raw_b == "ascii" || raw_b == "plain" || raw_b == "compat");
        if (!known_b) {
            std::cerr << "[ERROR] Invalid border style: " << argv[3]
                      << " (use: auto | rounded | sharp | ascii)\n";
            db.Close();
            return 1;
        }
        BorderStyle bs = BorderStyleFromString(raw_b);
        auto borderAsciiLabel = [](BorderStyle s) -> const char* {
            switch (s) {
                case BorderStyle::Auto:    return "AUTO";
                case BorderStyle::Rounded: return "ROUNDED (Unicode)";
                case BorderStyle::Sharp:   return "SHARP (Unicode)";
                case BorderStyle::Ascii:   return "ASCII (+-+)";
            }
            return "AUTO";
        };
        // 设备本机偏好：仅写 local_inventory，不调用 MarkProfileDirty()
        db.SetConfig("ui_border_style", BorderStyleToString(bs));
        std::cout << "[OK] Local terminal border style saved: " << borderAsciiLabel(bs)
                  << " (" << BorderStyleToString(bs) << ")\n";
    } else if (action == "set-conhost-font" && argc >= 4) {
        std::string raw_c = toLowerAscii(argv[3]);
        if (raw_c == "1" || raw_c == "on" || raw_c == "true") {
            db.SetConfig("conhost_auto_font", "1");
            std::cout << "[OK] Legacy conhost auto-font optimization enabled (local-only).\n";
        } else if (raw_c == "0" || raw_c == "off" || raw_c == "false") {
            db.SetConfig("conhost_auto_font", "0");
            std::cout << "[OK] Legacy conhost auto-font optimization disabled (local-only).\n";
        } else {
            std::cerr << "[ERROR] Invalid value: " << argv[3] << " (use: on | off | 1 | 0)\n";
            db.Close();
            return 1;
        }
    } else if (action == "set-lang" && argc >= 4) {
        LangPreference lp = I18n::PreferenceFromString(argv[3]);
        I18n::Instance().SetPreference(lp, true);
        db.MarkProfileDirty();
        std::cout << "[OK] Language preference saved: " << I18n::Instance().GetPreferenceAsciiName() << "\n";
    } else if (action == "set-speed" && argc >= 5) {
        std::string gid = toLowerAscii(argv[3]);
        if (gid != "dino" && gid != "snake" && gid != "tetris") {
            std::cerr << "[ERROR] Speed tier supports: dino, snake, tetris\n";
            db.Close();
            return 1;
        }
        SpeedTier tier = SpeedTier::Medium;
        if (!GameplayConfig::TryParseSpeedTier(argv[4], tier)) {
            std::cerr << "[ERROR] Invalid speed tier: " << argv[4]
                      << " (use: low | medium | high | extra_high)\n";
            db.Close();
            return 1;
        }
        GameplayConfig::Instance().LoadFromDatabase();
        GameplayConfig::Instance().SetSpeedTier(gid, tier, true);
        db.MarkProfileDirty();
        std::cout << "[OK] " << gid << " start speed saved: " << GameplayConfig::SpeedTierToString(tier) << "\n";
        std::cout << "     Effect: " << GameplayConfig::DescribeSpeedTierEffect(gid, tier) << "\n";
    } else if (action == "set-accel" && argc >= 5) {
        std::string gid = toLowerAscii(argv[3]);
        if (gid != "dino" && gid != "snake" && gid != "tetris") {
            std::cerr << "[ERROR] Accel factor alpha supports: dino, snake, tetris\n";
            db.Close();
            return 1;
        }
        float alpha = 1.0f;
        if (!GameplayConfig::TryParseAccelAlpha(argv[4], alpha)) {
            std::cerr << "[ERROR] Invalid accel alpha: " << argv[4]
                      << " (use a number in 0.0 .. 3.0, e.g. 0.0, 0.5, 1.0, 1.5, 2.0)\n";
            db.Close();
            return 1;
        }
        GameplayConfig::Instance().LoadFromDatabase();
        GameplayConfig::Instance().SetAccelAlpha(gid, alpha, true);
        db.MarkProfileDirty();
        std::cout << "[OK] " << gid << " accel alpha saved: " << GameplayConfig::FormatAccelAlpha(alpha) << "\n";
        std::cout << "     Effect: " << GameplayConfig::DescribeAccelAlphaEffect(gid, alpha) << "\n";
    } else if (action == "set-map" && argc >= 4) {
        std::string gid = "dino";
        std::string raw_sz;
        if (argc >= 5) {
            gid = toLowerAscii(argv[3]);
            if (gid != "dino" && gid != "snake") {
                std::cerr << "[ERROR] Map size supports: dino, snake (use: retro config set-map <dino|snake> <small|medium|large>)\n";
                db.Close();
                return 1;
            }
            raw_sz = argv[4];
        } else {
            std::string arg3_l = toLowerAscii(argv[3]);
            if (arg3_l == "dino" || arg3_l == "snake") {
                std::cerr << "[ERROR] Missing map size for " << arg3_l
                          << " (use: retro config set-map " << arg3_l << " <small|medium|large>)\n";
                db.Close();
                return 1;
            }
            raw_sz = argv[3];
        }
        ArenaMapSize sz = ArenaMapSize::Medium;
        if (!GameplayConfig::TryParseArenaMapSize(raw_sz, sz)) {
            std::cerr << "[ERROR] Invalid " << gid << " map size: " << raw_sz
                      << " (use: small | medium | large)\n";
            db.Close();
            return 1;
        }
        GameplayConfig::Instance().LoadFromDatabase();
        if (gid == "snake") {
            GameplayConfig::Instance().SetSnakeMapSize(sz, true);
            db.MarkProfileDirty();
            SnakeMapDims dims = GameplayConfig::GetSnakeMapDims(sz);
            std::cout << "[OK] Snake fixed map size saved: " << GameplayConfig::SnakeMapSizeToString(sz)
                      << " (" << dims.grid_w << "x" << dims.grid_h << " grid, "
                      << dims.arena_w << "x" << dims.arena_h << " locked canvas)\n";
            std::cout << "     Effect: " << GameplayConfig::DescribeSnakeMapSizeEffect(sz) << "\n";
        } else {
            GameplayConfig::Instance().SetDinoMapSize(sz, true);
            db.MarkProfileDirty();
            DinoMapDims dims = GameplayConfig::GetDinoMapDims(sz);
            std::cout << "[OK] Dino fixed map size saved: " << GameplayConfig::DinoMapSizeToString(sz)
                      << " (" << dims.width << "x" << dims.height << ")\n";
            std::cout << "     Effect: " << GameplayConfig::DescribeDinoMapSizeEffect(sz) << "\n";
        }
    } else if (action == "reset-tuning") {
        GameplayConfig::Instance().ResetToDefaults(true);
        db.MarkProfileDirty();
        std::cout << "[OK] All game speed tiers, accel alpha (1.0x) & Dino/Snake map sizes (medium) reset to defaults.\n";
    } else if (action == "show") {
        std::string ep = cloud.GetEndpoint();
        std::string key = cloud.GetApiKey();
        WeekInfo week = GetCurrentUtc8WeekInfo();
        PaletteTheme theme = PaletteFromString(db.GetConfig("palette", "midnight"));
        BorderStyle border_pref = BorderStyleFromString(db.GetConfig("ui_border_style", "auto"));
        std::string host_label = TerminalHostDisplayName(DetectTerminalHost());
        GameplayConfig::Instance().LoadFromDatabase();
        const GameplayConfig& gc = GameplayConfig::Instance();
        GameSpeedConfig ds = gc.GetSpeedConfig("dino");
        GameSpeedConfig ss = gc.GetSpeedConfig("snake");
        GameSpeedConfig ts = gc.GetSpeedConfig("tetris");
        DinoMapDims ddims = GameplayConfig::GetDinoMapDims(gc.GetDinoMapSize());
        SnakeMapDims sdims = GameplayConfig::GetSnakeMapDims(gc.GetSnakeMapSize());
        DinoSpeedParams dp = GameplayConfig::GetDinoSpeedParams(ds.tier);
        SnakeSpeedParams sp = GameplayConfig::GetSnakeSpeedParams(ss.tier);
        TetrisSpeedParams tp = GameplayConfig::GetTetrisSpeedParams(ts.tier);
        std::cout << "\n=======================================================\n";
        std::cout << "   R E T R O   A R C A D E   //   C O N F I G  v1.5.1\n";
        std::cout << "=======================================================\n";
        std::cout << "  DB Path        : " << db.GetDbPath() << "\n";
        std::cout << "  Device ID      : " << db.GetDeviceId() << "\n";
        std::cout << "  Public ID      : #" << db.GetPublicId() << "\n";
        std::cout << "  Sync Code      : " << MaskSyncCode(db.GetSyncCode(), true) << " (private)\n";
        std::cout << "  Nickname       : " << db.GetNickname() << "\n";
        std::cout << "  Active Week    : " << week.week_id << " (Reset in " << FormatWeekCountdown(week.seconds_until_reset, false) << ")\n";
        std::cout << "  Language       : " << I18n::Instance().GetPreferenceAsciiName() << "\n";
        std::cout << "  Color Theme    : " << PaletteDisplayName(theme) << " (" << PaletteToString(theme) << ")\n";
        auto borderAsciiLabel = [](BorderStyle s) -> const char* {
            switch (s) {
                case BorderStyle::Auto:    return "AUTO";
                case BorderStyle::Rounded: return "ROUNDED (Unicode)";
                case BorderStyle::Sharp:   return "SHARP (Unicode)";
                case BorderStyle::Ascii:   return "ASCII (+-+)";
            }
            return "AUTO";
        };
        std::cout << "  Border Style   : " << borderAsciiLabel(border_pref) << " (" << BorderStyleToString(border_pref) << ", local)\n";
        std::cout << "  Terminal Host  : " << host_label << "\n";
        std::cout << "  Free PB Ghost  : " << (db.IsFreeModeGhostEnabled() ? "ON" : "OFF") << "\n";
        std::cout << "  Ghost Dir      : " << db.GetGhostExportDirectory() << "\n";
        std::cout << "  -----------------------------------------------------\n";
        std::cout << "  [GAMEPLAY TUNING (Free Play; Daily locks Medium/1.0x)]\n";
        std::cout << "  Dino           : speed=" << GameplayConfig::SpeedTierToString(ds.tier)
                  << " (" << static_cast<int>(dp.base_speed) << "->" << static_cast<int>(dp.max_speed) << " px/s)"
                  << ", alpha=" << GameplayConfig::FormatAccelAlpha(ds.accel_alpha)
                  << ", map=" << GameplayConfig::DinoMapSizeToString(gc.GetDinoMapSize())
                  << " (" << ddims.width << "x" << ddims.height << ")\n";
        std::cout << "  Snake          : speed=" << GameplayConfig::SpeedTierToString(ss.tier)
                  << " (" << static_cast<int>(std::round(sp.base_interval * 1000.0f)) << "->"
                  << static_cast<int>(std::round(sp.min_interval * 1000.0f)) << " ms)"
                  << ", alpha=" << GameplayConfig::FormatAccelAlpha(ss.accel_alpha)
                  << ", map=" << GameplayConfig::SnakeMapSizeToString(gc.GetSnakeMapSize())
                  << " (" << sdims.grid_w << "x" << sdims.grid_h << " grid / "
                  << sdims.arena_w << "x" << sdims.arena_h << ")\n";
        std::cout << "  Tetris         : speed=" << GameplayConfig::SpeedTierToString(ts.tier)
                  << " (" << static_cast<int>(std::round(tp.base_interval * 1000.0f)) << "->"
                  << static_cast<int>(std::round(tp.min_interval * 1000.0f)) << " ms)"
                  << ", alpha=" << GameplayConfig::FormatAccelAlpha(ts.accel_alpha) << "\n";
        std::cout << "  -----------------------------------------------------\n";
        std::cout << "  Cloud Endpoint : "
                  << (cloud.IsForcedOffline() ? "(offline / disabled)"
                      : (cloud.IsUsingDefaultEndpoint() ? (ep + " [OFFICIAL]")
                         : (ep.empty() ? "(not configured)" : ep))) << "\n";
        std::cout << "  Cloud API Key  : " << (key.empty() ? "(none)" : "***configured***") << "\n";
        std::cout << "  Pending Sync   : " << std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount()) << " record(s)\n";
        std::cout << "=======================================================\n\n";
    } else {
        bool is_help = (action == "help" || action == "--help" || action == "-h");
        std::ostream& os = is_help ? std::cout : std::cerr;
        if (!is_help) {
            os << "[ERROR] Unknown or incomplete config command: " << action << "\n";
            exit_code = 1;
        }
        os << "Usage:\n"
           << "  retro config show\n"
           << "  retro config set-speed <dino|snake|tetris> <low|medium|high|extra_high>\n"
           << "  retro config set-accel <dino|snake|tetris> <0.0..3.0>\n"
           << "  retro config set-map [dino|snake] <small|medium|large>\n"
           << "  retro config reset-tuning\n"
           << "  retro config set-url <https://your-worker.workers.dev>\n"
           << "  retro config clear-url\n"
           << "  retro config set-name <nickname>\n"
           << "  retro config set-theme <midnight|warm|paper|nes|matrix|gameboy|amber>\n"
           << "  retro config set-border <auto|rounded|sharp|ascii>\n"
           << "  retro config set-conhost-font <on|off>\n"
           << "  retro config set-lang <auto|zh|en>\n"
           << "  retro config set-key <api-key>\n";
    }

    db.Close();
    return exit_code;
}

// v1.1.0: 工厂与 CLI 工具函数
std::unique_ptr<IGame> CreateGameById(const std::string& id) {
    if (id == "dino") return std::make_unique<DinoGame>();
    if (id == "snake") return std::make_unique<SnakeGame>();
    if (id == "tetris") return std::make_unique<TetrisGame>();
    if (id == "mario") return std::make_unique<MarioGame>();
    return nullptr;
}

int RunGhostCommand(int argc, char* argv[]) {
    if (argc < 4 || std::string(argv[2]) != "info") {
        std::cout << "Usage:\n"
                  << "  retro ghost info <path-to-file.rghost>\n";
        return 1;
    }

    std::string path = argv[3];
    GhostReplay replay;
    std::string err;
    if (!GhostReplay::LoadFromFile(path, replay, &err)) {
        std::cerr << "[Ghost] Invalid .rghost file: " << err << "\n";
        return 1;
    }

    uintmax_t file_size = 0;
    try {
        file_size = std::filesystem::file_size(path);
    } catch (...) {}

    std::cout << "\n=======================================================\n";
    std::cout << "  RETRO ARCADE GHOST REPLAY (.rghost v" << static_cast<int>(replay.format_version) << ")\n";
    std::cout << "=======================================================\n";
    std::cout << "  File        : " << path << " (" << file_size << " bytes)\n";
    std::cout << "  Game        : " << replay.game_id << "\n";
    std::cout << "  Seed Key    : " << replay.seed_key << " (hash=" << replay.seed_value << ")\n";
    std::cout << "  Player      : " << replay.player_name << "\n";
    std::cout << "  Final Score : " << replay.final_score << "\n";
    std::cout << "  Duration    : " << FormatDurationMs(replay.duration_ms) << " (" << replay.duration_ms << " ms)\n";
    if (replay.game_id == "mario") {
        std::cout << "  Stage Clear : " << (replay.cleared ? "YES" : "NO") << "\n";
    }
    std::cout << "  Samples     : " << replay.samples.size() << " (~15Hz trajectory)\n";
    std::cout << "  Integrity   : CRC32 OK\n";
    std::cout << "=======================================================\n\n";
    return 0;
}

int RunDirectGameCli(const std::string& game_id,
                     bool force_daily,
                     int argc,
                     char* argv[],
                     int arg_start,
                     int custom_w,
                     int custom_h) {
    auto game = CreateGameById(game_id);
    if (!game) {
        std::cerr << "[Retro Arcade] Unknown game: " << game_id
                  << " (supported: dino, snake, tetris, mario)\n";
        return 1;
    }

    std::string custom_seed;
    std::string ghost_path;
    GameplayOverride gameplay_ov;
    bool items_flag = false;
    for (int i = arg_start; i < argc; ++i) {
        std::string opt = argv[i];
        if (opt == "--items") {
            items_flag = true;
        } else if (opt == "--seed" && i + 1 < argc) {
            std::string val = argv[++i];
            if (val.empty() || val.rfind("--", 0) == 0) {
                std::cerr << "[Retro Arcade] Invalid --seed value.\n";
                return 1;
            }
            custom_seed = val;
        } else if (opt == "--ghost" && i + 1 < argc) {
            std::string val = argv[++i];
            if (val.empty() || val.rfind("--", 0) == 0) {
                std::cerr << "[Retro Arcade] Invalid --ghost path.\n";
                return 1;
            }
            ghost_path = val;
        } else if (opt == "--speed" && i + 1 < argc) {
            if (game_id == "mario") {
                std::cerr << "[Retro Arcade] --speed is supported for dino, snake and tetris.\n";
                return 1;
            }
            SpeedTier tier = SpeedTier::Medium;
            if (!GameplayConfig::TryParseSpeedTier(argv[++i], tier)) {
                std::cerr << "[Retro Arcade] Invalid --speed value (use: low | medium | high | extra_high).\n";
                return 1;
            }
            gameplay_ov.has_speed_tier = true;
            gameplay_ov.speed_tier = tier;
        } else if (opt == "--accel" && i + 1 < argc) {
            if (game_id == "mario") {
                std::cerr << "[Retro Arcade] --accel is supported for dino, snake and tetris.\n";
                return 1;
            }
            float alpha = 1.0f;
            if (!GameplayConfig::TryParseAccelAlpha(argv[++i], alpha)) {
                std::cerr << "[Retro Arcade] Invalid --accel value (use 0.0 .. 3.0, e.g. 0.0, 1.0, 1.5).\n";
                return 1;
            }
            gameplay_ov.has_accel_alpha = true;
            gameplay_ov.accel_alpha = alpha;
        } else if (opt == "--map" && i + 1 < argc) {
            if (!GameHasMapSize(game_id)) {
                std::cerr << "[Retro Arcade] --map is supported for dino and snake (small | medium | large).\n";
                return 1;
            }
            ArenaMapSize sz = ArenaMapSize::Medium;
            if (!GameplayConfig::TryParseArenaMapSize(argv[++i], sz)) {
                std::cerr << "[Retro Arcade] Invalid --map value (use: small | medium | large).\n";
                return 1;
            }
            if (game_id == "dino") {
                gameplay_ov.has_dino_map_size = true;
                gameplay_ov.dino_map_size = sz;
            } else {
                gameplay_ov.has_snake_map_size = true;
                gameplay_ov.snake_map_size = sz;
            }
        } else {
            std::cerr << "[Retro Arcade] Unknown or incomplete option: " << opt << "\n";
            return 1;
        }
    }

    GhostReplay ext_ghost;
    const GhostReplay* ext_ptr = nullptr;
    if (!ghost_path.empty()) {
        std::string err;
        if (!GhostReplay::LoadFromFile(ghost_path, ext_ghost, &err)) {
            std::cerr << "[Retro Arcade] Failed to load ghost '" << ghost_path << "': " << err << "\n";
            return 1;
        }
        if (ext_ghost.game_id != game_id) {
            std::cerr << "[Retro Arcade] Ghost game mismatch: file is for '" << ext_ghost.game_id
                      << "', but you launched '" << game_id << "'.\n";
            return 1;
        }
        ext_ptr = &ext_ghost;
    }

    // 种子优先级: 显式 --seed > 好友 .rghost 内嵌非 free 种子 > daily 模式当日日期
    ChallengeConfig cfg;
    if (!custom_seed.empty()) {
        cfg.mode = RunMode::Daily;
        cfg.seed_key = custom_seed;
        cfg.seed_value = DeriveChallengeSeed(game_id, cfg.seed_key);
        cfg.ghost_enabled = true;
    } else if (ext_ptr && !ext_ptr->seed_key.empty() && ext_ptr->seed_key != "free") {
        cfg.mode = RunMode::Daily;
        cfg.seed_key = ext_ptr->seed_key;
        cfg.seed_value = ext_ptr->seed_value != 0
            ? ext_ptr->seed_value
            : DeriveChallengeSeed(game_id, ext_ptr->seed_key);
        cfg.ghost_enabled = true;
    } else if (force_daily) {
        cfg.mode = RunMode::Daily;
        cfg.seed_key = GetTodaySeedKey();
        cfg.seed_value = DeriveChallengeSeed(game_id, cfg.seed_key);
        cfg.ghost_enabled = true;
    }

    if (items_flag && cfg.IsDaily()) {
        std::cerr << "[Retro Arcade] Error: --items cannot be combined with Daily Challenge / seeded runs (fair-play isolation).\n";
        return 1;
    }

    if (cfg.IsDaily() && gameplay_ov.HasAny()) {
        std::cout << "[Retro Arcade] Note: Daily Challenge locks standard speed (medium), accel (1.0x) and fixed map (medium).\n";
    }

    RunGameHost(std::move(game), custom_w, custom_h, &cfg, ext_ptr,
                gameplay_ov.HasAny() ? &gameplay_ov : nullptr,
                items_flag ? 1 : -1);
    return 0;
}

// v1.5.0: 独立全屏交互式复古物资商店 (`retro shop`) 与便捷子命令 (`retro shop list|buy <game>`)
int RunShopCommand(int argc, char* argv[], int custom_w = 0, int custom_h = 0) {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.Open()) {
        std::cerr << "[Retro Arcade] Failed to open local database.\n";
        return 1;
    }
    I18n::Instance().LoadFromDatabase();
    KeyBindings::Instance().LoadFromDatabase();
    ShopSystem::Instance().LoadFromDatabase();

    if (argc >= 3) {
        std::string sub = argv[2];
        if (sub == "list") {
            const ShopSystem& shop = ShopSystem::Instance();
            std::cout << "\n=======================================================\n";
            std::cout << "  RETRO SUPPLY SHOP  |  WALLET: " << shop.GetWalletCoins()
                      << " coins  |  EQUIP: " << (shop.IsItemModeEnabled() ? "ON" : "OFF") << "\n";
            std::cout << "=======================================================\n";
            for (const auto& def : ShopSystem::GetCatalog()) {
                std::cout << "  [" << std::left << std::setw(6) << def.game_id << "] "
                          << std::setw(15) << def.name_en
                          << "  " << std::right << std::setw(2) << def.price_coins << "c -> +"
                          << std::setw(2) << def.pack_charges
                          << "   Stock: " << std::setw(2) << shop.GetCharges(def.id)
                          << "/" << def.max_charges << "\n";
            }
            std::cout << "=======================================================\n\n";
            return 0;
        }
        if (sub == "buy") {
            if (argc < 4) {
                std::cerr << "Usage: retro shop buy <dino|snake|tetris|mario>\n";
                return 1;
            }
            ShopItemId id = ShopItemId::DinoFlamethrower;
            if (!ShopSystem::TryFindItemForGame(argv[3], id)) {
                std::cerr << "[Retro Arcade] Unknown game item: " << argv[3]
                          << " (use: dino, snake, tetris, mario)\n";
                return 1;
            }
            const ShopItemDef& def = ShopSystem::GetItemDef(id);
            ShopBuyResult res = ShopSystem::Instance().BuyItem(id);
            if (res.status == ShopBuyStatus::Success) {
                std::cout << "[Retro Shop] Purchased " << def.name_en << " (+" << res.added_charges
                          << " -> x" << res.new_charges << "). Remaining wallet: "
                          << res.remaining_coins << " coins.\n";
                return 0;
            }
            if (res.status == ShopBuyStatus::AtMaxCapacity) {
                std::cerr << "[Retro Shop] Cannot buy " << def.name_en
                          << ": would exceed max capacity (" << def.max_charges << "), current x"
                          << res.new_charges << ". No coins deducted.\n";
                return 1;
            }
            std::cerr << "[Retro Shop] Insufficient coins for " << def.name_en
                      << " (need " << def.price_coins << ", have " << res.remaining_coins << ").\n";
            return 1;
        }
        std::cerr << "Usage: retro shop [list | buy <dino|snake|tetris|mario>]\n";
        return 1;
    }

    TerminalDriver& driver = TerminalDriver::Instance();
    driver.SetConhostAutoFontEnabled(db.GetConfig("conhost_auto_font", "1") != "0");
    if (!driver.Init()) {
        db.Close();
        std::cerr << "Failed to initialize terminal VT100 driver!" << std::endl;
        return 1;
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    cloud.Start();

    int term_cols = 120, term_rows = 40;
    driver.GetTerminalSize(term_cols, term_rows);
    int canvas_w = custom_w > 0 ? custom_w : term_cols;
    int canvas_h = custom_h > 0 ? custom_h : std::max(20, (term_rows - 1) * 2);

    TerminalCanvas canvas(canvas_w, canvas_h);
    canvas.SetAutoUnicodeRounded(DetectAutoUnicodeRoundedSupport());
    LoadUserPreferences(db, canvas);
    driver.ClearScreen();
    canvas.ForceRedraw();

    ShopOverlay shop;
    shop.Open("");
    BossScreen boss;

    auto last_frame_time = std::chrono::steady_clock::now();
    int frame_counter = 0;

    while (shop.IsOpen()) {
        auto frame_start = std::chrono::steady_clock::now();
        std::chrono::duration<float> delta = frame_start - last_frame_time;
        last_frame_time = frame_start;
        float dt = std::min(delta.count(), 0.05f);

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
                }
            }
        }

        const KeyBindings& kb = KeyBindings::Instance();
        KeyCode key = driver.PollKey();
        while (key != KeyCode::None) {
            if (kb.Matches(key, ActionId::BossKey)) {
                if (!boss.IsActive()) {
                    RetroAudio::Instance().SilenceAll();
                    canvas.SetRawPassthrough(true);
                    boss.Activate();
                } else {
                    boss.Deactivate();
                    canvas.SetRawPassthrough(false);
                }
                canvas.ForceRedraw();
                key = driver.PollKey();
                continue;
            }
            if (boss.IsActive()) {
                key = driver.PollKey();
                continue;
            }
            if (kb.Matches(key, ActionId::ToggleTheme)) {
                PaletteTheme next_theme = NextPalette(canvas.GetPalette());
                canvas.SetPalette(next_theme);
                db.SetConfig("palette", PaletteToString(next_theme));
                db.MarkProfileDirty();
                RetroAudio::Instance().Play(SfxId::MenuSelect);
            } else if (kb.Matches(key, ActionId::ToggleLang)) {
                I18n::Instance().ToggleLanguage(true);
                db.MarkProfileDirty();
                RetroAudio::Instance().Play(SfxId::MenuSelect);
            } else if (kb.Matches(key, ActionId::ToggleMute)) {
                RetroAudio::Instance().ToggleMute(true);
                db.MarkProfileDirty();
                if (!RetroAudio::Instance().IsMuted()) RetroAudio::Instance().Play(SfxId::MenuSelect);
            } else {
                shop.HandleInput(key);
            }
            if (!shop.IsOpen()) break;
            key = driver.PollKey();
        }

        if (!boss.IsActive() && cloud.ConsumeArchiveMergedFlag()) {
            LoadUserPreferences(db, canvas);
            shop.RefreshCache();
            canvas.ForceRedraw();
        }

        if (boss.IsActive()) {
            boss.Update(dt);
            boss.Render(canvas);
        } else {
            shop.Update(dt);
            const UiTheme& theme = GetUiTheme(canvas.GetPalette());
            canvas.Clear(theme.bg_canvas);
            shop.Render(canvas);
        }
        canvas.Present();

        auto frame_end = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(frame_end - frame_start);
        int sleep_us = 16666 - static_cast<int>(elapsed.count());
        if (sleep_us > 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(sleep_us));
        }
    }

    if (shop.ConsumeChangedOnClose() || db.IsProfileDirty()) {
        cloud.NotifyProfileUpdated();
    }
    RetroAudio::Instance().Shutdown();
    cloud.WaitForIdle(300);
    cloud.Stop();
    driver.Restore();
    std::cout << "\n[Retro Arcade] Closed Supply Shop. Wallet: "
              << ShopSystem::Instance().GetWalletCoins() << " coins.\n\n";
    return 0;
}

// v1.1.0 自动化自测套件 1: GhostReplay 种子派生、15Hz 录制、插值与 CRC32 校验
void RunGhostCoreSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.1.0] Running GhostReplay Core & RGH1 Codec Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    uint32_t s1 = DeriveChallengeSeed("tetris", "2026-12-16");
    uint32_t s2 = DeriveChallengeSeed("tetris", "2026-12-16");
    uint32_t s3 = DeriveChallengeSeed("dino", "2026-12-16");
    if (s1 == 0 || s1 != s2 || s1 == s3) {
        std::cerr << "[FAIL] DeriveChallengeSeed determinism or uniqueness check failed!" << std::endl;
        std::exit(1);
    }

    GhostRecorder rec;
    rec.Begin("mario", "2026-12-16", s1, "Alice");
    for (int f = 0; f <= 180; ++f) {
        uint32_t t_ms = static_cast<uint32_t>((f * 1000) / 60);
        float x = 24.0f + static_cast<float>(f) * 1.5f;
        float y = 65.0f - static_cast<float>(f % 10);
        rec.RecordSample(t_ms, x, y, f * 10, static_cast<uint8_t>(f % 3), 1);
    }
    GhostReplay finished = rec.Finish(3000, 294.0f, 65.0f, 1800, 0, 1, true);
    if (!finished.IsValid() || finished.samples.size() < 40 || finished.samples.size() > 55) {
        std::cerr << "[FAIL] Unexpected 15Hz sample count: " << finished.samples.size() << std::endl;
        std::exit(1);
    }

    // 序列化与反序列化验证
    std::vector<uint8_t> blob = finished.Serialize();
    GhostReplay parsed;
    std::string err;
    if (!GhostReplay::Deserialize(blob, parsed, &err)) {
        std::cerr << "[FAIL] GhostReplay Deserialize failed: " << err << std::endl;
        std::exit(1);
    }
    if (parsed.game_id != "mario" || parsed.seed_key != "2026-12-16" ||
        parsed.player_name != "Alice" || parsed.final_score != 1800 ||
        !parsed.cleared || parsed.samples.size() != finished.samples.size()) {
        std::cerr << "[FAIL] GhostReplay round-trip metadata mismatch!" << std::endl;
        std::exit(1);
    }

    // 插值精度验证
    GhostPlayer player;
    player.Load(&parsed);
    GhostSample mid = player.SampleAt(1500);
    if (std::abs(mid.x - 159.0f) > 2.5f || std::abs(mid.score - 900) > 25) {
        std::cerr << "[FAIL] GhostPlayer interpolation drift: x=" << mid.x << " score=" << mid.score << std::endl;
        std::exit(1);
    }

    // CRC32 单比特篡改与截断拒收验证
    std::vector<uint8_t> tampered = blob;
    tampered[tampered.size() / 2] ^= 0x01u;
    GhostReplay bad;
    if (GhostReplay::Deserialize(tampered, bad, &err)) {
        std::cerr << "[FAIL] Tampered .rghost unexpectedly passed CRC32!" << std::endl;
        std::exit(1);
    }
    if (GhostReplay::Deserialize(blob.data(), blob.size() - 5, bad, &err)) {
        std::cerr << "[FAIL] Truncated .rghost unexpectedly passed validation!" << std::endl;
        std::exit(1);
    }

    // 文件落盘回读验证
    std::string tmp_file = "test_ghost_core.rghost";
    std::remove(tmp_file.c_str());
    if (!finished.SaveToFile(tmp_file, &err) || !GhostReplay::LoadFromFile(tmp_file, parsed, &err)) {
        std::cerr << "[FAIL] GhostReplay SaveToFile/LoadFromFile failed: " << err << std::endl;
        std::exit(1);
    }
    std::remove(tmp_file.c_str());

    // 安全清洗验证: 构造含 ANSI 转义序列与极端分数的合法 CRC32 幽灵包，确保脱敏且插值无溢出
    GhostReplay crafted = finished;
    crafted.seed_key = "\x1b]0;evil\x07seed";
    crafted.player_name = "\x1b[31m极客玩家姓名超长测试ABCDEF";
    crafted.samples.front().score = INT32_MIN + 10;
    crafted.samples.back().score = INT32_MAX - 10;
    GhostReplay cleaned;
    if (!GhostReplay::Deserialize(crafted.Serialize(), cleaned, &err)) {
        std::cerr << "[FAIL] Crafted safe-deserialization failed: " << err << std::endl;
        std::exit(1);
    }
    if (cleaned.seed_key.find('\x1b') != std::string::npos ||
        cleaned.player_name.find('\x1b') != std::string::npos) {
        std::cerr << "[FAIL] Control escape bytes leaked past Deserialize sanitization!" << std::endl;
        std::exit(1);
    }
    GhostPlayer extreme_player;
    extreme_player.Load(&cleaned);
    GhostSample emid = extreme_player.SampleAt(1500);
    (void)emid;

    // UTF-8 按列安全折行验证（绝不劈开中文多字节字符）
    auto wrapped = WrapUtf8ByCols("C:\\Users\\极客玩家\\AppData\\Local\\RetroArcade\\ghosts\\mario_2026.rghost", 30, 2);
    if (wrapped.size() != 2 || DisplayWidthUtf8(wrapped[0]) > 30 || DisplayWidthUtf8(wrapped[1]) > 30) {
        std::cerr << "[FAIL] WrapUtf8ByCols violated display column bounds!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Seed hash, 15Hz recorder (" << finished.samples.size()
              << " samples), interpolation, RGH1 round-trip, CRC32 & ANSI/UTF-8 guards verified" << std::endl;
}

// v1.1.0 自动化自测套件 2: LocalDatabase 每日记录、PB 比较与幽灵 BLOB 持久化
void RunGhostStorageSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.1.0] Running Ghost Storage & PB Rules Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_ghost_storage.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_ghost_storage.db")) {
        std::cerr << "[FAIL] Failed to open test_ghost_storage.db!" << std::endl;
        std::exit(1);
    }

    if (db.IsFreeModeGhostEnabled()) {
        std::cerr << "[FAIL] Free-Mode PB Ghost should default to OFF!" << std::endl;
        std::exit(1);
    }
    db.SetFreeModeGhostEnabled(true);
    if (!db.IsFreeModeGhostEnabled()) {
        std::cerr << "[FAIL] SetFreeModeGhostEnabled(true) failed!" << std::endl;
        std::exit(1);
    }

    // Mario PB 规则: 38s 通关 (12000分) 优于 45s 通关 (15000分), 且任意通关优于未通关
    bool is_best = false;
    db.SaveDailyRecord("2026-12-16", "mario", 15000, 45000, true, &is_best);
    if (!is_best) {
        std::cerr << "[FAIL] First Mario daily record should be new best!" << std::endl;
        std::exit(1);
    }
    db.SaveDailyRecord("2026-12-16", "mario", 12000, 38000, true, &is_best);
    if (!is_best) {
        std::cerr << "[FAIL] Faster Mario clear (38s) should beat 45s clear!" << std::endl;
        std::exit(1);
    }
    db.SaveDailyRecord("2026-12-16", "mario", 20000, 30000, false, &is_best);
    if (is_best) {
        std::cerr << "[FAIL] Uncleared Mario run should not beat cleared PB!" << std::endl;
        std::exit(1);
    }
    DailyRecord mrec = db.GetDailyRecord("2026-12-16", "mario");
    if (!mrec.has_record || !mrec.cleared || mrec.best_time_ms != 38000 || mrec.play_count != 3) {
        std::cerr << "[FAIL] Mario DailyRecord state mismatch!" << std::endl;
        std::exit(1);
    }

    // Ghost BLOB 存储与优胜覆盖
    GhostRecorder r1;
    r1.Begin("tetris", "2026-12-16", 12345, "P1");
    r1.RecordSample(0, 0, 0, 0, 0, 1, true);
    GhostReplay g1 = r1.Finish(2000, 4, 10, 1200, 4, 1, false);
    bool replaced = false;
    db.SaveGhostReplayIfBest("daily:2026-12-16", g1, &replaced);
    if (!replaced) {
        std::cerr << "[FAIL] First ghost save should replace!" << std::endl;
        std::exit(1);
    }
    GhostReplay g_worse = g1;
    g_worse.final_score = 800;
    db.SaveGhostReplayIfBest("daily:2026-12-16", g_worse, &replaced);
    if (replaced) {
        std::cerr << "[FAIL] Worse ghost score should not overwrite PB ghost!" << std::endl;
        std::exit(1);
    }
    GhostReplay loaded;
    if (!db.LoadGhostReplay("daily:2026-12-16", "tetris", loaded) || loaded.final_score != 1200) {
        std::cerr << "[FAIL] LoadGhostReplay returned wrong data!" << std::endl;
        std::exit(1);
    }

    db.Close();
    std::remove("test_ghost_storage.db");
    std::cout << "[PASS] Additive daily_records & ghost_replays tables, Mario/score PB rules & config verified" << std::endl;
}

// v1.1.0 自动化自测套件 3: 四款游戏跨视口每日确定性与幽灵渲染/导出闭环
void RunDailyDeterminismAndGhostGamesSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.1.0] Running Daily Determinism & Ghost Race Games Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_daily_games.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    db.Open("test_daily_games.db");

    // 1. Tetris 跨视口 (120x80 vs 80x50) 7-Bag 同种一致性
    ChallengeConfig tcfg{RunMode::Daily, "2026-12-16", DeriveChallengeSeed("tetris", "2026-12-16"), true, false};
    TetrisGame t1, t2;
    t1.ConfigureChallenge(tcfg);
    t2.ConfigureChallenge(tcfg);
    t1.Init(120, 80);
    t2.Init(80, 50);
    if (t1.GetCurrentPieceType() != t2.GetCurrentPieceType() || t1.GetNextQueue() != t2.GetNextQueue()) {
        std::cerr << "[FAIL] Tetris Daily 7-Bag mismatch across viewports!" << std::endl;
        std::exit(1);
    }

    // 2. Snake 跨视口 (120x80 vs 80x50) 锁定 36x18 竞技网格与苹果坐标一致性
    ChallengeConfig scfg{RunMode::Daily, "2026-12-16", DeriveChallengeSeed("snake", "2026-12-16"), true, false};
    SnakeGame s1, s2;
    s1.ConfigureChallenge(scfg);
    s2.ConfigureChallenge(scfg);
    s1.Init(120, 80);
    s2.Init(80, 50);
    if (s1.GetGridW() != 36 || s1.GetGridH() != 18 ||
        s2.GetGridW() != 36 || s2.GetGridH() != 18 ||
        !(s1.GetFoodPos() == s2.GetFoodPos())) {
        std::cerr << "[FAIL] Snake Daily grid lock or food seed mismatch across viewports!" << std::endl;
        std::exit(1);
    }

    // 2.5 Tetris & Snake 幽灵配速 HUD 在 120x80 与 80x50 下均可见验证
    auto canvasContainsText = [](const TerminalCanvas& c, const std::string& needle) -> bool {
        for (int r = 0; r < c.GetTerminalRows(); ++r) {
            std::string row_str;
            for (int col = 0; col < c.GetTerminalCols(); ++col) {
                TextGlyph g = c.GetTextGlyph(col, r);
                if (g.HasText() && !g.is_continuation) {
                    row_str += g.utf8;
                } else if (!g.is_continuation) {
                    row_str += ' ';
                }
            }
            if (row_str.find(needle) != std::string::npos) return true;
        }
        return false;
    };

    GhostRecorder pace_rec;
    pace_rec.Begin("tetris", "2026-12-16", tcfg.seed_value, "Alice");
    pace_rec.RecordSample(0, 0, 0, 0, 0, 1, true);
    GhostReplay t_ghost = pace_rec.Finish(3000, 4, 10, 600, 2, 1, false);
    t1.SetGhostReplay(&t_ghost);
    t2.SetGhostReplay(&t_ghost);
    TerminalCanvas c120(120, 80);
    TerminalCanvas c80(80, 50);
    t1.Render(c120);
    t2.Render(c80);
    if (!canvasContainsText(c120, "VS [Alice]") || !canvasContainsText(c80, "VS [Alice]")) {
        std::cerr << "[FAIL] Tetris Ghost Pace HUD not visible on 120x80 or 80x50!" << std::endl;
        std::exit(1);
    }

    GhostRecorder s_pace_rec;
    s_pace_rec.Begin("snake", "2026-12-16", scfg.seed_value, "Bob");
    s_pace_rec.RecordSample(0, 10, 10, 0, 4, 0, true);
    GhostReplay s_ghost = s_pace_rec.Finish(3000, 15, 10, 300, 7, 0, false);
    s1.SetGhostReplay(&s_ghost);
    s1.Render(c120);
    if (!canvasContainsText(c120, "VS [Bob]")) {
        std::cerr << "[FAIL] Snake Ghost Pace HUD not visible!" << std::endl;
        std::exit(1);
    }

    // 3. Dino 跨视口 (120x80 vs 80x50) 长时 400 帧（覆盖云朵回绕）障碍物一致性 + 固定 dino_x_ + 幽灵导出
    ChallengeConfig dcfg{RunMode::Daily, "2026-12-16", DeriveChallengeSeed("dino", "2026-12-16"), true, false};
    DinoGame d1, d2;
    d1.ConfigureChallenge(dcfg);
    d2.ConfigureChallenge(dcfg);
    d1.Init(120, 80);
    d2.Init(80, 50);
    if (std::abs(d1.GetDinoX() - 12.0f) > 0.01f || std::abs(d2.GetDinoX() - 12.0f) > 0.01f) {
        std::cerr << "[FAIL] Dino Daily mode did not lock dino_x_ to 12.0f!" << std::endl;
        std::exit(1);
    }
    for (int f = 0; f < 400; ++f) {
        // 自动起跳越障，确保跑到 400 帧覆盖多次云朵回绕
        if (!d1.GetObstacles().empty() && d1.GetObstacles()[0].x < d1.GetDinoX() + 18.0f && d1.GetDinoY() <= 0.1f) {
            d1.SimulateJump();
            d2.SimulateJump();
        }
        d1.Update(1.0f / 60.0f);
        d2.Update(1.0f / 60.0f);
    }
    if (d1.IsGameOver() != d2.IsGameOver() ||
        d1.GetObstacles().size() != d2.GetObstacles().size() ||
        (!d1.GetObstacles().empty() && d1.GetObstacles()[0].type != d2.GetObstacles()[0].type)) {
        std::cerr << "[FAIL] Dino 400-frame Daily determinism diverged across viewports!" << std::endl;
        std::exit(1);
    }

    // 触发 Dino 碰撞并测试导出 .rghost（应落在当前测试目录 ghosts/ 而非用户真实 AppData）
    d1.Reset();
    d1.ForceClearObstacles();
    d1.ForceSpawnObstacle(ObstacleType::CactusSingle, d1.GetDinoX() + 3.0f);
    d1.Update(0.016f);
    if (!d1.IsGameOver() || !d1.HasExportableGhost()) {
        std::cerr << "[FAIL] Dino GameOver did not produce exportable ghost!" << std::endl;
        std::exit(1);
    }
    std::string dino_ghost_path;
    if (!d1.ExportLastGhost(dino_ghost_path)) {
        std::cerr << "[FAIL] Dino ExportLastGhost failed!" << std::endl;
        std::exit(1);
    }
    GhostReplay loaded_dino;
    if (!GhostReplay::LoadFromFile(dino_ghost_path, loaded_dino) || loaded_dino.game_id != "dino") {
        std::cerr << "[FAIL] Exported Dino .rghost failed to reload!" << std::endl;
        std::exit(1);
    }
    std::remove(dino_ghost_path.c_str());

    // 4. Mario 幽灵残影渲染、ToggleGhost (V) 切换、通关即时封存与阵亡即时封存验证
    ChallengeConfig mcfg{RunMode::Daily, "2026-12-16", DeriveChallengeSeed("mario", "2026-12-16"), true, true};
    GhostRecorder mrec;
    mrec.Begin("mario", "2026-12-16", mcfg.seed_value, "Friend");
    mrec.RecordSample(0, 24.0f, 65.0f, 0, 0, 1, true);
    GhostReplay friend_mario = mrec.Finish(1000, 80.0f, 65.0f, 500, 1, 1, false);

    MarioGame mario;
    ConfigureGameChallengeAndGhost(mario, nullptr, &friend_mario, db);
    mario.Init(120, 80);
    TerminalCanvas canvas(120, 80);
    mario.Update(0.1f);
    mario.Render(canvas);
    if (!mario.IsGhostVisible()) {
        std::cerr << "[FAIL] Mario ghost should be visible when external ghost is loaded!" << std::endl;
        std::exit(1);
    }
    mario.HandleInput(KeyBindings::Instance().GetKey(ActionId::ToggleGhost));
    if (mario.IsGhostVisible()) {
        std::cerr << "[FAIL] ToggleGhost hotkey did not hide Mario ghost!" << std::endl;
        std::exit(1);
    }
    mario.ForceTriggerFlagpoleHit();
    mario.ForceFinishTimeTally();
    if (!mario.HasExportableGhost() || !mario.GetLastRecordedGhost()->cleared) {
        std::cerr << "[FAIL] Mario ForceFinishTimeTally did not finalize cleared ghost!" << std::endl;
        std::exit(1);
    }

    // 验证 Mario 阵亡瞬间立即封存幽灵（无需等 2 秒坠落，且坐标未坠出地面以下）
    mario.Reset();
    mario.Update(0.05f);
    mario.ForceAddGoomba(mario.GetMarioX() + 1.0f, mario.GetMarioY() + 1.0f, -mario_physics::kGoombaSpeed);
    mario.Update(0.016f);
    if (mario.GetMarioState() != MarioState::Dead || !mario.HasExportableGhost() ||
        mario.GetLastRecordedGhost()->samples.back().y > mario.GetLevelMap().GetGroundTopY()) {
        std::cerr << "[FAIL] Mario death did not immediately finalize accurate ghost!" << std::endl;
        std::exit(1);
    }

    db.Close();
    std::remove("test_daily_games.db");
    try {
        std::filesystem::path test_ghost_dir = std::filesystem::current_path() / "ghosts";
        if (std::filesystem::exists(test_ghost_dir) && std::filesystem::is_empty(test_ghost_dir)) {
            std::filesystem::remove(test_ghost_dir);
        }
    } catch (...) {}
    std::cout << "[PASS] Cross-viewport 400-frame Daily determinism, Tetris/Snake pace HUD, Mario clear/death ghost & .rghost export verified" << std::endl;
}

// v1.1.0 自动化自测套件 4: 作用域改键防冲突、SettingsOverlay 幽灵开关与 Lobby 每日模式
void RunDailyLobbyAndSettingsSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.1.0] Running Scoped Keybinds, Free-Ghost Setting & Daily Lobby Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    std::remove("test_daily_lobby.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    db.Open("test_daily_lobby.db");

    KeyBindings& kb = KeyBindings::Instance();
    kb.ResetToDefaults(true);

    // 验证 MoveRight(D) 与 ToggleDailyMode(D) 跨作用域共存不冲突
    if (kb.GetKey(ActionId::MoveRight) != KeyCode::KeyD ||
        kb.GetKey(ActionId::ToggleDailyMode) != KeyCode::KeyD ||
        kb.GetKey(ActionId::ToggleGhost) != KeyCode::KeyV ||
        kb.GetKey(ActionId::ExportGhost) != KeyCode::KeyX) {
        std::cerr << "[FAIL] Default v1.1.0 hotkeys mismatch!" << std::endl;
        std::exit(1);
    }
    // 改绑 ToggleDailyMode -> KeyF 不应影响 MoveRight
    RebindResult r = kb.Rebind(ActionId::ToggleDailyMode, KeyCode::KeyF, true);
    if (r.status != RebindStatus::Updated || kb.GetKey(ActionId::MoveRight) != KeyCode::KeyD) {
        std::cerr << "[FAIL] Scoped rebind of ToggleDailyMode unexpectedly affected MoveRight!" << std::endl;
        std::exit(1);
    }
    // 改绑 ExportGhost -> KeyV 应与同作用域 ToggleGhost 互换
    RebindResult r2 = kb.Rebind(ActionId::ExportGhost, KeyCode::KeyV, true);
    if (r2.status != RebindStatus::Swapped || r2.swapped_with != ActionId::ToggleGhost ||
        kb.GetKey(ActionId::ToggleGhost) != KeyCode::KeyX) {
        std::cerr << "[FAIL] Same-scope conflict swap between ExportGhost and ToggleGhost failed!" << std::endl;
        std::exit(1);
    }
    kb.ResetToDefaults(true);

    // 全局键改绑到 KeyD 必须同时迁移 MoveRight 与 ToggleDailyMode，绝不留阴影冲突
    RebindResult r3 = kb.Rebind(ActionId::ToggleTheme, KeyCode::KeyD, true);
    if (r3.status != RebindStatus::Swapped ||
        kb.GetKey(ActionId::ToggleTheme) != KeyCode::KeyD ||
        kb.GetKey(ActionId::MoveRight) != KeyCode::KeyT ||
        kb.GetKey(ActionId::ToggleDailyMode) != KeyCode::KeyT) {
        std::cerr << "[FAIL] Global key rebind onto KeyD left conflicting scope shadowed!" << std::endl;
        std::exit(1);
    }
    // Lobby 动作改绑到大厅固定键 KeyL 应被拒收
    RebindResult r4 = kb.Rebind(ActionId::ToggleDailyMode, KeyCode::KeyL, true);
    if (r4.status != RebindStatus::ReservedKey) {
        std::cerr << "[FAIL] ToggleDailyMode should reject fixed Lobby key L!" << std::endl;
        std::exit(1);
    }
    kb.ResetToDefaults(true);

    // 验证 SettingsOverlay 第 4 行 (Free-Mode PB Ghost) 切换与落盘
    TerminalCanvas canvas(100, 56);
    SettingsOverlay settings;
    settings.Open();
    settings.SelectRow(SettingsOverlay::RowFreeGhost);
    settings.HandleInput(KeyCode::Enter, canvas);
    if (!db.IsFreeModeGhostEnabled()) {
        std::cerr << "[FAIL] SettingsOverlay Free-Mode PB Ghost toggle failed!" << std::endl;
        std::exit(1);
    }
    settings.Render(canvas);
    settings.Close();

    // 验证 AsciiLobby 按 ToggleDailyMode (D) 切换每日模式并双语渲染
    AsciiLobby lobby;
    lobby.Init(120, 60);
    if (lobby.IsDailyMode()) {
        std::cerr << "[FAIL] AsciiLobby should start in Free mode by default!" << std::endl;
        std::exit(1);
    }
    lobby.HandleInput(KeyCode::KeyD);
    if (!lobby.IsDailyMode()) {
        std::cerr << "[FAIL] AsciiLobby ToggleDailyMode did not enable Daily mode!" << std::endl;
        std::exit(1);
    }
    I18n::Instance().SetPreference(LangPreference::Zh, false);
    lobby.Render(canvas);
    I18n::Instance().SetPreference(LangPreference::En, false);
    lobby.Render(canvas);

    db.Close();
    std::remove("test_daily_lobby.db");
    std::cout << "[PASS] Scoped KeyBindings (D/V/X), Free-Mode PB Ghost setting & Daily Lobby bilingual render verified" << std::endl;
}

// v1.2.0 自动化自测套件: 恐龙宽容判定与固定场地、三游戏独立速度挡位与 α 增速、每日模式标准锁与设置面板
void RunV120TuningAndFixesSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.2.0] Running Hitbox, Fixed Arena, Speed Tiers & Accel Alpha Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    CleanupSqliteTestFiles("test_v120_tuning.db");
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open("test_v120_tuning.db")) {
        std::cerr << "[FAIL] Failed to open test_v120_tuning.db!" << std::endl;
        std::exit(1);
    }

    GameplayConfig& gc = GameplayConfig::Instance();
    gc.ResetToDefaults(true);

    // 1. 小恐龙宽容判定盒验证：外缘轻微擦边不冤死，中心实心碰撞准确死亡
    {
        DinoGame dino;
        dino.Init(120, 80);
        dino.ForceClearObstacles();
        // 外刺尖轻微擦边 (obs.x = dino_x + 8.5 -> 碰撞盒左缘 dino_x + 10.5，在恐龙腿/躯干外)
        dino.ForceSpawnObstacle(ObstacleType::CactusSingle, dino.GetDinoX() + 8.5f);
        dino.Update(0.001f);
        if (dino.IsGameOver()) {
            std::cerr << "[FAIL] Dino relaxed hitbox still killed on outer edge graze!" << std::endl;
            std::exit(1);
        }
        // 中心实心碰撞必死
        dino.Reset();
        dino.ForceClearObstacles();
        dino.ForceSpawnObstacle(ObstacleType::CactusSingle, dino.GetDinoX() + 3.0f);
        dino.Update(0.016f);
        if (!dino.IsGameOver()) {
            std::cerr << "[FAIL] Dino failed to detect direct core cactus collision!" << std::endl;
            std::exit(1);
        }
        // 低飞翼龙站立必撞
        dino.Reset();
        dino.ForceClearObstacles();
        dino.ForceSpawnObstacle(ObstacleType::BirdLow, dino.GetDinoX() + 5.0f);
        dino.Update(0.016f);
        if (!dino.IsGameOver()) {
            std::cerr << "[FAIL] Standing Dino failed to collide with BirdLow!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Dino player-favorable core hitbox (edge graze forgiven, core & BirdLow accurate) verified" << std::endl;

    // 2. 小恐龙 小/中/大 居中固定逻辑场地与放缩边框解耦验证
    {
        gc.SetDinoMapSize(DinoMapSize::Small, true);
        DinoGame dino;
        dino.Init(140, 80);
        if (dino.GetArenaWidth() != 80 || dino.GetArenaHeight() != 44 || dino.IsArenaClamped()) {
            std::cerr << "[FAIL] Dino Small arena dimensions wrong: "
                      << dino.GetArenaWidth() << "x" << dino.GetArenaHeight() << std::endl;
            std::exit(1);
        }
        // 拖拽放大终端边框：逻辑场地尺寸必须保持 80x44 不变，仅重新居中
        dino.OnResize(180, 96);
        if (dino.GetArenaWidth() != 80 || dino.GetArenaHeight() != 44 ||
            dino.GetArenaOffsetX() != 50 || dino.IsArenaClamped()) {
            std::cerr << "[FAIL] Dino Small arena changed on terminal enlarge! w="
                      << dino.GetArenaWidth() << ", ox=" << dino.GetArenaOffsetX() << std::endl;
            std::exit(1);
        }
        // 大地图在窄终端下自动安全夹紧并触发提示标志
        gc.SetDinoMapSize(DinoMapSize::Large, true);
        dino.RefreshGameplayConfig();
        dino.OnResize(100, 50);
        if (!dino.IsArenaClamped() || dino.GetArenaWidth() != 100 || dino.GetArenaHeight() != 50) {
            std::cerr << "[FAIL] Dino Large arena did not safely clamp on narrow terminal!" << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_large(100, 50);
        dino.Render(c_large);
    }
    std::cout << "[PASS] Dino fixed centered arena (S/M/L), resize invariance & narrow-window clamping verified" << std::endl;

    // 3. 三款游戏独立起始速度挡位、增速倍率 α 与 SQLite 持久化验证
    {
        gc.SetSpeedTier("dino", SpeedTier::ExtraHigh, true);
        gc.SetAccelAlpha("dino", 0.0f, true);
        gc.SetDinoMapSize(DinoMapSize::Large, true);

        gc.SetSpeedTier("snake", SpeedTier::Low, true);
        gc.SetAccelAlpha("snake", 2.0f, true);

        gc.SetSpeedTier("tetris", SpeedTier::High, true);
        gc.SetAccelAlpha("tetris", 0.5f, true);

        // 重载数据库验证独立持久化
        gc.ResetToDefaults(false);
        gc.LoadFromDatabase();
        if (gc.GetSpeedConfig("dino").tier != SpeedTier::ExtraHigh ||
            std::abs(gc.GetSpeedConfig("dino").accel_alpha - 0.0f) > 0.001f ||
            gc.GetDinoMapSize() != DinoMapSize::Large ||
            gc.GetSpeedConfig("snake").tier != SpeedTier::Low ||
            std::abs(gc.GetSpeedConfig("snake").accel_alpha - 2.0f) > 0.001f ||
            gc.GetSpeedConfig("tetris").tier != SpeedTier::High ||
            std::abs(gc.GetSpeedConfig("tetris").accel_alpha - 0.5f) > 0.001f) {
            std::cerr << "[FAIL] Per-game GameplayConfig SQLite persistence mismatch!" << std::endl;
            std::exit(1);
        }

        // Dino ExtraHigh + α=0.0 -> 跑 180 帧保持 82 px/s 匀速
        DinoGame dino;
        dino.Init(160, 80);
        dino.ForceClearObstacles();
        for (int i = 0; i < 180; ++i) dino.Update(0.016f);
        if (dino.GetScore() <= 0 || std::abs(dino.GetCurrentSpeed() - 82.0f) > 0.01f) {
            std::cerr << "[FAIL] Dino ExtraHigh alpha=0.0 did not remain flat 82 px/s! speed="
                      << dino.GetCurrentSpeed() << std::endl;
            std::exit(1);
        }

        // Snake Low (130ms) + α=2.0 -> 吃 1 颗红苹果按等比公比 0.975^(1*2.0) 降至 ~123.58ms
        SnakeGame snake;
        snake.Init(120, 80);
        if (std::abs(snake.GetStepInterval() - 0.130f) > 0.001f) {
            std::cerr << "[FAIL] Snake Low start interval mismatch: " << snake.GetStepInterval() << std::endl;
            std::exit(1);
        }
        GridPoint head = snake.GetHeadPos();
        snake.ForceSetFoodPos({head.x + 1, head.y});
        snake.ForceStep();
        const float expected_snake_step = GameplayConfig::ComputeSnakeStepInterval(SpeedTier::Low, 1, 2.0f);
        if (std::abs(expected_snake_step - 0.123581f) > 0.0005f ||
            std::abs(snake.GetStepInterval() - expected_snake_step) > 0.001f) {
            std::cerr << "[FAIL] Snake alpha=2.0 step acceleration mismatch: got=" << snake.GetStepInterval()
                      << ", expected=" << expected_snake_step << std::endl;
            std::exit(1);
        }

        // Tetris High (500ms) + α=0.5 -> 按消行数连续等比平滑提速：4 行即加速，10 行升至 Lv.2 降至 ~460.98ms
        TetrisGame tetris;
        tetris.Init(120, 80);
        if (std::abs(tetris.GetGravityInterval() - 0.500f) > 0.001f) {
            std::cerr << "[FAIL] Tetris High start interval mismatch: " << tetris.GetGravityInterval() << std::endl;
            std::exit(1);
        }
        for (int round = 0; round < 3; ++round) {
            int rows = (round < 2) ? 4 : 2;
            for (int r = 20 - rows; r < 20; ++r) {
                for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                    tetris.ForceSetCell(c, r, TetrominoType::I);
                }
            }
            tetris.ForceClearFullLines();
            if (round == 0) {
                const float expected_4lines = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::High, 4, 0.5f);
                if (tetris.GetLinesCleared() != 4 ||
                    std::abs(expected_4lines - 0.484009f) > 0.0005f ||
                    tetris.GetGravityInterval() >= 0.500f - 0.005f ||
                    std::abs(tetris.GetGravityInterval() - expected_4lines) > 0.001f) {
                    std::cerr << "[FAIL] Tetris 4-line continuous ramp mismatch! lines="
                              << tetris.GetLinesCleared() << ", interval=" << tetris.GetGravityInterval()
                              << ", expected=" << expected_4lines << std::endl;
                    std::exit(1);
                }
            }
        }
        const float expected_tetris_10lines = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::High, 10, 0.5f);
        if (tetris.GetLevel() != 2 ||
            std::abs(expected_tetris_10lines - 0.460977f) > 0.0005f ||
            std::abs(tetris.GetGravityInterval() - expected_tetris_10lines) > 0.001f) {
            std::cerr << "[FAIL] Tetris alpha=0.5 gravity scaling mismatch! level="
                      << tetris.GetLevel() << ", interval=" << tetris.GetGravityInterval()
                      << ", expected=" << expected_tetris_10lines << std::endl;
            std::exit(1);
        }

        // 4. 每日同种挑战强制锁定标准参数 (Medium / α=1.0x / Dino Medium 120x54 / Snake Medium 36x18)
        ChallengeConfig daily_cfg{RunMode::Daily, "2026-12-20", 12345u, true, false};
        GameplayOverride cli_ov{true, SpeedTier::ExtraHigh, true, 2.5f, true, DinoMapSize::Large, true, SnakeMapSize::Large};

        DinoGame d_daily;
        d_daily.ConfigureChallenge(daily_cfg);
        d_daily.SetGameplayOverride(cli_ov);
        d_daily.Init(160, 80);
        if (d_daily.GetActiveSpeedTier() != SpeedTier::Medium ||
            std::abs(d_daily.GetActiveAccelAlpha() - 1.0f) > 0.001f ||
            d_daily.GetActiveMapSize() != DinoMapSize::Medium ||
            d_daily.GetArenaWidth() != 120 || d_daily.GetArenaHeight() != 54) {
            std::cerr << "[FAIL] Dino Daily mode failed to lock standard Medium/1.0x/Medium!" << std::endl;
            std::exit(1);
        }

        SnakeGame s_daily;
        s_daily.ConfigureChallenge(daily_cfg);
        s_daily.SetGameplayOverride(cli_ov);
        s_daily.Init(120, 80);
        if (s_daily.GetActiveSpeedTier() != SpeedTier::Medium ||
            std::abs(s_daily.GetActiveAccelAlpha() - 1.0f) > 0.001f ||
            s_daily.GetActiveMapSize() != SnakeMapSize::Medium ||
            s_daily.GetGridW() != 36 || s_daily.GetGridH() != 18 ||
            s_daily.GetArenaWidth() != 80 || s_daily.GetArenaHeight() != 50 ||
            std::abs(s_daily.GetStepInterval() - 0.095f) > 0.001f) {
            std::cerr << "[FAIL] Snake Daily mode failed to lock standard Medium/1.0x/Medium!" << std::endl;
            std::exit(1);
        }

        TetrisGame t_daily;
        t_daily.ConfigureChallenge(daily_cfg);
        t_daily.SetGameplayOverride(cli_ov);
        t_daily.Init(120, 80);
        if (t_daily.GetActiveSpeedTier() != SpeedTier::Medium ||
            std::abs(t_daily.GetActiveAccelAlpha() - 1.0f) > 0.001f ||
            std::abs(t_daily.GetGravityInterval() - 0.800f) > 0.001f) {
            std::cerr << "[FAIL] Tetris Daily mode failed to lock standard Medium/1.0x!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Independent per-game Speed Tiers, Accel alpha curves, SQLite reload & Daily lock verified" << std::endl;

    // 5. SettingsOverlay 新增调优行交互、实时双语效果说明与一键复位验证
    {
        gc.ResetToDefaults(true);
        TerminalCanvas canvas(100, 56);
        SettingsOverlay settings;
        settings.Open();

        settings.SelectRow(SettingsOverlay::RowDinoSpeed); // Dino Speed -> High
        settings.HandleInput(KeyCode::Right, canvas);
        if (gc.GetSpeedConfig("dino").tier != SpeedTier::High || !settings.ConsumeTuningChanged()) {
            std::cerr << "[FAIL] SettingsOverlay Dino speed right-step failed!" << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        std::string zh_hint = settings.GetCurrentRowHint();
        I18n::Instance().SetPreference(LangPreference::En, false);
        std::string en_hint = settings.GetCurrentRowHint();
        if (zh_hint.empty() || en_hint.empty()) {
            std::cerr << "[FAIL] SettingsOverlay parameter effect hint missing!" << std::endl;
            std::exit(1);
        }

        settings.SelectRow(SettingsOverlay::RowDinoAccel); // Dino Accel α -> 0.75x (Left from 1.0x)
        settings.HandleInput(KeyCode::Left, canvas);
        if (std::abs(gc.GetSpeedConfig("dino").accel_alpha - 0.75f) > 0.001f) {
            std::cerr << "[FAIL] SettingsOverlay Dino accel alpha left-step failed!" << std::endl;
            std::exit(1);
        }
        settings.Render(canvas);

        settings.SelectRow(SettingsOverlay::RowResetTuning); // Reset Speed & Map Tuning
        settings.HandleInput(KeyCode::Enter, canvas);
        if (gc.GetSpeedConfig("dino").tier != SpeedTier::Medium ||
            std::abs(gc.GetSpeedConfig("dino").accel_alpha - 1.0f) > 0.001f ||
            gc.GetDinoMapSize() != DinoMapSize::Medium) {
            std::cerr << "[FAIL] SettingsOverlay Reset Tuning button failed!" << std::endl;
            std::exit(1);
        }
        // 紧凑极矮画布 (60x20) 渲染回归：不得崩溃或将提示覆盖至列表行
        TerminalCanvas compact_canvas(60, 20);
        settings.SelectRow(SettingsOverlay::RowDinoSpeed);
        settings.Render(compact_canvas);
        settings.Close();
    }
    std::cout << "[PASS] SettingsOverlay tuning rows, live bilingual effect hints, compact render & reset verified" << std::endl;

    // 6. 严格边界与回归验证：解析器拒收、小恐龙极矮夹紧与小图高速间距、局内热改覆盖 CLI、马里奥极端缩放
    {
        float parsed_a = 1.0f;
        SpeedTier parsed_t = SpeedTier::Medium;
        DinoMapSize parsed_m = DinoMapSize::Medium;
        if (GameplayConfig::TryParseAccelAlpha("-0.0", parsed_a) ||
            GameplayConfig::TryParseAccelAlpha("-1.0", parsed_a) ||
            GameplayConfig::TryParseAccelAlpha("3.5", parsed_a) ||
            GameplayConfig::TryParseAccelAlpha("0x1p0", parsed_a) ||
            GameplayConfig::TryParseAccelAlpha("nan", parsed_a) ||
            GameplayConfig::TryParseAccelAlpha("inf", parsed_a) ||
            GameplayConfig::TryParseSpeedTier("turbo", parsed_t) ||
            GameplayConfig::TryParseDinoMapSize("huge", parsed_m)) {
            std::cerr << "[FAIL] GameplayConfig strict parsers failed to reject invalid inputs!" << std::endl;
            std::exit(1);
        }
        if (GameplayConfig::FormatAccelAlpha(-0.0f) != "0.0x") {
            std::cerr << "[FAIL] Negative zero alpha not normalized!" << std::endl;
            std::exit(1);
        }

        // Dino 极矮极窄画布 (24x20) 必须严守 arena <= canvas
        DinoGame dino_tiny;
        dino_tiny.Init(24, 20);
        if (!dino_tiny.IsArenaClamped() || dino_tiny.GetArenaWidth() > 24 || dino_tiny.GetArenaHeight() > 20) {
            std::cerr << "[FAIL] Dino tiny viewport clamp violated canvas bounds: "
                      << dino_tiny.GetArenaWidth() << "x" << dino_tiny.GetArenaHeight() << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_tiny(24, 20);
        dino_tiny.Render(c_tiny);

        // Dino Small (80x44) + ExtraHigh (82 px/s) 下：即使首个障碍已移出左屏回收，后续障碍间距仍严格 >= min_gap
        gc.SetDinoMapSize(DinoMapSize::Small, true);
        gc.SetSpeedTier("dino", SpeedTier::ExtraHigh, true);
        gc.SetAccelAlpha("dino", 0.0f, true);
        DinoGame dino_small_fast;
        dino_small_fast.Init(120, 60);
        float last_spawn_travel = -999.0f;
        float travel = 0.0f;
        size_t prev_count = 0;
        float prev_back_x = -9999.0f;
        int spawns_observed = 0;
        for (int f = 0; f < 360 && spawns_observed < 3; ++f) {
            dino_small_fast.Update(1.0f / 60.0f);
            travel += dino_small_fast.GetCurrentSpeed() / 60.0f;
            if (dino_small_fast.IsGameOver()) {
                dino_small_fast.SimulateJump();
                break;
            }
            const auto& obs = dino_small_fast.GetObstacles();
            if (!obs.empty() && (obs.size() > prev_count || obs.back().x > prev_back_x + 5.0f)) {
                if (spawns_observed > 0) {
                    float gap_travel = travel - last_spawn_travel;
                    if (gap_travel < 88.0f) {
                        std::cerr << "[FAIL] Dino Small+ExtraHigh obstacle gap collapsed: " << gap_travel << std::endl;
                        std::exit(1);
                    }
                }
                last_spawn_travel = travel;
                spawns_observed++;
            }
            prev_count = obs.size();
            prev_back_x = obs.empty() ? -9999.0f : obs.back().x;
            // 始终腾空避障以确保跑够多次刷障
            if (dino_small_fast.GetDinoY() <= 0.01f && !obs.empty() && obs.front().x < dino_small_fast.GetDinoX() + 18.0f) {
                dino_small_fast.SimulateJump();
            }
        }
        if (spawns_observed < 2) {
            std::cerr << "[FAIL] Dino Small+ExtraHigh did not spawn enough obstacles to verify gap!" << std::endl;
            std::exit(1);
        }

        // CLI GameplayOverride 启动后，局内 [O] 修改设置触发 RefreshGameplayConfig 必须生效
        GameplayOverride ov{true, SpeedTier::ExtraHigh, true, 2.0f, true, DinoMapSize::Large};
        DinoGame dino_ov;
        dino_ov.SetGameplayOverride(ov);
        dino_ov.Init(160, 80);
        if (dino_ov.GetActiveSpeedTier() != SpeedTier::ExtraHigh) {
            std::cerr << "[FAIL] Initial CLI GameplayOverride did not apply!" << std::endl;
            std::exit(1);
        }
        gc.SetSpeedTier("dino", SpeedTier::Low, true);
        dino_ov.RefreshGameplayConfig();
        if (dino_ov.GetActiveSpeedTier() != SpeedTier::Low) {
            std::cerr << "[FAIL] RefreshGameplayConfig did not supersede CLI override!" << std::endl;
            std::exit(1);
        }

        // Mario 极端窄屏推进后大幅拉宽窗口 (60 -> 340) 与缩窄窗口 (340 -> 60)，绝不出现 min_cam > max_cam 或瞬移
        MarioGame mario_resize;
        mario_resize.Init(60, 80);
        mario_resize.ForceClearEntities();
        mario_resize.ForceSetPosition(1040.0f, mario_resize.GetLevelMap().GetPlayerStartY());
        for (int i = 0; i < 15; ++i) mario_resize.Update(0.016f);
        mario_resize.OnResize(340, 80);
        mario_resize.Update(0.016f);
        float max_cam_340 = std::max(0.0f, static_cast<float>(mario_resize.GetLevelMap().GetWidthPixels() - 340));
        if (mario_resize.GetMinCameraX() > max_cam_340 + 0.01f ||
            mario_resize.GetCameraX() > max_cam_340 + 0.01f ||
            mario_resize.GetCameraX() < mario_resize.GetMinCameraX() - 0.01f) {
            std::cerr << "[FAIL] Mario camera invariants broken after wide resize!" << std::endl;
            std::exit(1);
        }
        float x_before_narrow = mario_resize.GetMarioX();
        mario_resize.OnResize(60, 80);
        mario_resize.Update(0.016f);
        if (std::abs(mario_resize.GetMarioX() - x_before_narrow) > 1.0f) {
            std::cerr << "[FAIL] Mario position teleported on narrow resize!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Strict parsers, Dino tiny/Small+ExtraHigh gap, Settings override & Mario extreme resize verified" << std::endl;

    gc.ResetToDefaults(true);
    I18n::Instance().SetPreference(LangPreference::Auto, true);
    db.Close();
    CleanupSqliteTestFiles("test_v120_tuning.db");
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL v1.2.0 Tuning & Fix Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// v1.3.0 Task 2: UTC+8 周切换算法、参数键归一化与 SyncCode 自测
void RunCloudTypesAndWeekSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.3.0] Running CloudTypes, UTC+8 Week & SyncCode Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 1. UTC+8 Monday 00:00 rollover boundary (2026-12-20 23:59:59 vs 2026-12-21 00:00:00 UTC+8)
    WeekInfo sun_end = ComputeUtc8WeekInfo(1797782399LL);
    WeekInfo mon_start = ComputeUtc8WeekInfo(1797782400LL);
    if (sun_end.week_id != "2026-W51" || sun_end.seconds_until_reset != 1 ||
        mon_start.week_id != "2026-W52" || mon_start.seconds_until_reset != 604800) {
        std::cerr << "[FAIL] UTC+8 week rollover mismatch! sun=" << sun_end.week_id << "/" << sun_end.seconds_until_reset
                  << ", mon=" << mon_start.week_id << "/" << mon_start.seconds_until_reset << std::endl;
        std::exit(1);
    }

    // Year boundaries: 2020-12-31 (Thu -> 2020-W53), 2025-12-31 (Wed -> 2026-W01)
    WeekInfo w53 = ComputeUtc8WeekInfo(1609387200LL);
    WeekInfo y_cross = ComputeUtc8WeekInfo(1767196799LL);
    WeekInfo y_jan1 = ComputeUtc8WeekInfo(1767196800LL);
    if (w53.week_id != "2020-W53" || y_cross.week_id != "2026-W01" || y_jan1.week_id != "2026-W01" ||
        w53.seconds_until_reset < 1 || w53.seconds_until_reset > 604800) {
        std::cerr << "[FAIL] UTC+8 year-boundary ISO week mismatch! w53=" << w53.week_id
                  << ", y_cross=" << y_cross.week_id << ", y_jan1=" << y_jan1.week_id << std::endl;
        std::exit(1);
    }

    // 2. RunParamKey normalization & Standard Ranked Config predicate
    RunParamKey std_dino = StandardParamKeyForGame("dino");
    RunParamKey std_snake = StandardParamKeyForGame("snake");
    if (!IsStandardRankedConfig("dino", std_dino) ||
        !IsStandardRankedConfig("snake", std_snake) ||
        std_snake.map_size != "medium" ||
        IsStandardRankedConfig("dino", RunParamKey{"small", "medium", 100}) ||
        IsStandardRankedConfig("snake", RunParamKey{"large", "medium", 100}) ||
        IsStandardRankedConfig("tetris", RunParamKey{"default", "high", 100})) {
        std::cerr << "[FAIL] IsStandardRankedConfig predicate failed!" << std::endl;
        std::exit(1);
    }
    RunParamKey norm_mario = NormalizeParamKey("mario", RunParamKey{"large", "extra_high", 250});
    RunParamKey norm_snake = NormalizeParamKey("snake", RunParamKey{"small", "xhigh", 999});
    RunParamKey norm_snake_legacy = NormalizeParamKey("snake", RunParamKey{"default", "medium", 100});
    RunParamKey norm_tetris = NormalizeParamKey("tetris", RunParamKey{"small", "high", 150});
    if (!(norm_mario == RunParamKey{"default", "medium", 100}) ||
        norm_snake.map_size != "small" || norm_snake.speed_tier != "extra_high" || norm_snake.accel_bps != 300 ||
        norm_snake_legacy.map_size != "medium" ||
        norm_tetris.map_size != "default") {
        std::cerr << "[FAIL] NormalizeParamKey failed! mario=" << norm_mario.ToCanonicalKey()
                  << ", snake=" << norm_snake.ToCanonicalKey()
                  << ", snake_legacy=" << norm_snake_legacy.ToCanonicalKey()
                  << ", tetris=" << norm_tetris.ToCanonicalKey() << std::endl;
        std::exit(1);
    }

    // 3. SyncCode generation, validation & masking
    for (int i = 0; i < 16; ++i) {
        std::string code = GenerateSyncCode();
        if (!IsValidSyncCode(code) || MaskSyncCode(code, true).rfind("RETRO-****-", 0) != 0) {
            std::cerr << "[FAIL] Generated invalid sync_code: " << code << std::endl;
            std::exit(1);
        }
    }
    if (!IsValidSyncCode("  retro-7k4m-9p2x  ") ||
        IsValidSyncCode("RETRO-0O1I-ABCD") ||
        IsValidSyncCode("RETRO-7K4M-9P2") ||
        IsValidSyncCode("BAD-7K4M-9P2X")) {
        std::cerr << "[FAIL] SyncCode validation edge cases failed!" << std::endl;
        std::exit(1);
    }

    std::cout << "[PASS] UTC+8 ISO week rollover (W51/W52/W53/W01), RunParamKey & SyncCode verified" << std::endl;
}

// v1.3.0 Task 2 & 3: 老库迁移、稀疏参数联表、Tier-2 档案脱敏导出与双向 LWW/MAX 合并自测
void RunPersonalMatrixAndProfileMergeSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.3.0] Running Personal Matrix, Migration & Profile Merge Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    const std::string db_file = "test_v130_matrix.db";
    CleanupSqliteTestFiles(db_file);
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();

    // 1. 模拟 v1.2.0 老数据库升级：预先写入 leaderboards，清空 personal_records 后重新打开验证自动迁移
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
        std::exit(1);
    }
    db.SaveScore("dino", 880, 7);
    db.SaveScore("snake", 1400, 3);
    db.Close();

    // 抹除 personal_records 与 record_sync_queue 以模拟纯 v1.2.0 老表结构升级（保留未同步的 sync_queue）
    {
        sqlite3* raw = nullptr;
        if (sqlite3_open(db_file.c_str(), &raw) != SQLITE_OK || !raw) {
            std::cerr << "[FAIL] Failed to open raw sqlite for migration test!" << std::endl;
            std::exit(1);
        }
        sqlite3_exec(raw, "DROP TABLE IF EXISTS personal_records;", nullptr, nullptr, nullptr);
        sqlite3_exec(raw, "DROP TABLE IF EXISTS record_sync_queue;", nullptr, nullptr, nullptr);
        sqlite3_close(raw);
    }
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Failed to reopen upgraded " << db_file << std::endl;
        std::exit(1);
    }
    if (db.GetParamHighScore("dino", StandardParamKeyForGame("dino")) != 880 ||
        db.GetParamHighScore("snake", StandardParamKeyForGame("snake")) != 1400 ||
        db.GetPendingParamSyncCount() < 2) {
        std::cerr << "[FAIL] Legacy leaderboards/sync_queue -> v1.3.0 migration failed! pending="
                  << db.GetPendingParamSyncCount() << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] v1.2.0 -> v1.3.0 legacy leaderboards & unsynced sync_queue migration verified (dino=880, snake=1400)" << std::endl;

    // 2. 稀疏参数联表写入（含自定义非预设 alpha=1.37x 及 Mario 通关标志）+ Dino 实战落盘验证
    db.SaveRunRecord("dino", RunParamKey{"small", "high", 137}, 920, 4, false);
    db.SaveRunRecord("dino", RunParamKey{"large", "low", 50}, 650, 2, false);
    db.SaveRunRecord("snake", RunParamKey{"default", "extra_high", 200}, 2100, 6, false);
    db.SaveRunRecord("tetris", RunParamKey{"default", "high", 150}, 4200, 9, false);
    db.SaveRunRecord("mario", RunParamKey{"default", "medium", 100}, 15800, 14, true);

    if (db.GetParamHighScore("dino", RunParamKey{"small", "high", 137}) != 920 ||
        db.GetParamHighScore("snake", RunParamKey{"default", "extra_high", 200}) != 2100 ||
        db.GetParamHighScore("tetris", RunParamKey{"default", "high", 150}) != 4200) {
        std::cerr << "[FAIL] Sparse personal_records storage mismatch!" << std::endl;
        std::exit(1);
    }

    auto mario_recs = db.GetPersonalRecords("mario");
    if (mario_recs.size() != 1 || !mario_recs[0].best_cleared || mario_recs[0].high_score != 15800) {
        std::cerr << "[FAIL] Mario cleared flag or record persistence failed!" << std::endl;
        std::exit(1);
    }

    // 验证 DinoGame 使用自定义参数死亡后自动按参数桶写入 personal_records
    {
        GameplayOverride ov{true, SpeedTier::High, true, 1.5f, true, DinoMapSize::Small};
        DinoGame dino;
        dino.SetGameplayOverride(ov);
        dino.Init(120, 60);
        dino.ForceClearObstacles();
        for (int i = 0; i < 60; ++i) dino.Update(0.016f);
        dino.ForceSpawnObstacle(ObstacleType::CactusSingle, dino.GetDinoX() + 3.0f);
        dino.Update(0.016f);
        if (!dino.IsGameOver() || db.GetParamHighScore("dino", RunParamKey{"small", "high", 150}) <= 0) {
            std::cerr << "[FAIL] DinoGame did not persist score under active (small, high, 150) bucket!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Sparse parameter matrix persistence (preset + 1.37x + Mario clear + DinoGame hook) verified" << std::endl;

    // 3. ExportProfileSnapshot 严格排除敏感键与每日/幽灵数据
    db.SetNickname("测试玩家_Geek");
    db.SetConfig("lang", "zh");
    db.SetConfig("palette", "matrix");
    db.SetConfig("tuning.dino.speed", "high");
    db.SetConfig("bind.pause", "KeyP");
    db.SetConfig("cloud_endpoint", "https://secret.example.workers.dev");
    db.SetConfig("cloud_api_key", "super-secret-api-key");
    db.SaveDailyRecord("2026-12-20", "dino", 9999, 12000, false);
    db.MarkProfileDirty(1700000100LL);

    ProfileSnapshot snap = db.ExportProfileSnapshot();
    if (snap.nickname != "测试玩家_Geek" ||
        snap.profile_updated_at != 1700000100LL ||
        snap.profile_json.find("\"lang\":\"zh\"") == std::string::npos ||
        snap.profile_json.find("\"palette\":\"matrix\"") == std::string::npos ||
        snap.profile_json.find("\"tuning.dino.speed\":\"high\"") == std::string::npos ||
        snap.profile_json.find("\"bind.pause\":\"KeyP\"") == std::string::npos ||
        snap.profile_json.find("sync_code") != std::string::npos ||
        snap.profile_json.find("cloud_api_key") != std::string::npos ||
        snap.profile_json.find("super-secret-api-key") != std::string::npos ||
        snap.profile_json.find("cloud_endpoint") != std::string::npos ||
        snap.profile_json.find("device_id") != std::string::npos ||
        snap.profile_json.find("daily_records") != std::string::npos) {
        std::cerr << "[FAIL] ExportProfileSnapshot leaked secrets or missed synced preferences! json="
                  << snap.profile_json << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] Tier-2 ExportProfileSnapshot secret exclusion & preference coverage verified" << std::endl;

    // 4. MergeCloudArchive: MAX 记录合并 + LWW 时间戳拒绝旧配置 & 采纳新配置
    CloudArchivePayload stale_archive;
    stale_archive.public_id = "AB12CD34";
    stale_archive.nickname = "StaleCloudNick";
    stale_archive.profile_json = "{\"lang\":\"en\",\"palette\":\"amber\"}";
    stale_archive.profile_updated_at = 1700000050LL; // older than local 1700000100
    stale_archive.week_id = GetCurrentUtc8WeekInfo().week_id;
    stale_archive.personal_records.push_back(ParamRecord{"dino", "", RunParamKey{"medium", "medium", 100}, 1999, 10, 25, false, ""});
    stale_archive.personal_records.push_back(ParamRecord{"tetris", "", RunParamKey{"default", "high", 150}, 1000, 1, 1, false, ""}); // lower than local 4200
    stale_archive.personal_records.push_back(ParamRecord{"hacked_game", "", RunParamKey{"default", "medium", 100}, 99999, 1, 1, false, ""}); // invalid game_id must be ignored

    MergeResult r1 = db.MergeCloudArchive(stale_archive);
    if (!r1.ok || r1.preferences_updated || !r1.profile_local_ahead ||
        db.GetNickname() != "测试玩家_Geek" ||
        db.GetConfig("palette") != "matrix" ||
        db.GetPublicId() != "AB12CD34" ||
        db.GetParamHighScore("dino", StandardParamKeyForGame("dino")) != 1999 ||
        db.GetParamHighScore("tetris", RunParamKey{"default", "high", 150}) != 4200 ||
        !db.GetPersonalRecords("hacked_game").empty() ||
        r1.local_ahead_queued <= 0) {
        std::cerr << "[FAIL] MergeCloudArchive MAX/stale-LWW verification failed!" << std::endl;
        std::exit(1);
    }

    CloudArchivePayload newer_archive;
    newer_archive.public_id = "AB12CD34";
    newer_archive.nickname = "NewerCloudNick";
    newer_archive.profile_json = "{\"lang\":\"en\",\"palette\":\"gameboy\",\"tuning.snake.speed\":\"low\"}";
    newer_archive.profile_updated_at = 1700000200LL; // newer than local
    newer_archive.week_id = GetCurrentUtc8WeekInfo().week_id;

    MergeResult r2 = db.MergeCloudArchive(newer_archive);
    if (!r2.ok || !r2.preferences_updated ||
        db.GetNickname() != "NewerCloudNick" ||
        db.GetConfig("lang") != "en" ||
        db.GetConfig("palette") != "gameboy" ||
        db.GetConfig("tuning.snake.speed") != "low" ||
        db.IsProfileDirty()) {
        std::cerr << "[FAIL] MergeCloudArchive newer-LWW application failed!" << std::endl;
        std::exit(1);
    }

    // 5. MarkProfileDirty 同秒单调递增校验（防止同秒连改导致 LWW 丢失）
    db.MarkProfileDirty();
    int64_t ts1 = db.GetProfileUpdatedAt();
    db.MarkProfileDirty();
    int64_t ts2 = db.GetProfileUpdatedAt();
    if (ts2 <= ts1) {
        std::cerr << "[FAIL] MarkProfileDirty did not strictly advance profile_updated_at! ts1="
                  << ts1 << ", ts2=" << ts2 << std::endl;
        std::exit(1);
    }

    db.Close();
    CleanupSqliteTestFiles(db_file);
    std::cout << "[PASS] Bidirectional MergeCloudArchive (MAX records + LWW prefs + local-ahead requeue) verified" << std::endl;
}

// v1.3.0 Task 6 & 7: SettingsOverlay 内联 UTF-8 文本编辑、关闭单次批推与 LeaderboardCenter 6 页签渲染自测
void RunLeaderboardCenterAndSettingsAccountSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.3.0] Running Settings Account Inline-Edit & LeaderboardCenter Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    const std::string db_file = "test_v130_ui.db";
    CleanupSqliteTestFiles(db_file);
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
        std::exit(1);
    }

    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    ScopedIgnoreEnvEndpoint env_guard(true);
    cloud.Stop();
    cloud.SetEndpoint("offline");
    GameplayConfig::Instance().ResetToDefaults(true);
    I18n::Instance().SetPreference(LangPreference::Zh, true);

    TerminalCanvas canvas(100, 56);
    SettingsOverlay settings;
    settings.Open();

    // 1. Nickname 内联 UTF-8 中文编辑 + Backspace 退格整字 + 保存
    settings.SelectRow(SettingsOverlay::RowNickname);
    settings.HandleInput(KeyCode::Enter, canvas);
    if (!settings.IsEditingText() || settings.GetEditTarget() != SettingsOverlay::EditTarget::Nickname) {
        std::cerr << "[FAIL] SettingsOverlay did not enter Nickname inline edit mode!" << std::endl;
        std::exit(1);
    }
    settings.HandleTextEvent(TextInputEvent{TextEventType::DeleteAll, ""}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "极"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "客"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "王"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Backspace, ""}, canvas); // 应完整删除 3 字节中文字符 "王"
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "A"}, canvas);
    settings.Render(canvas); // 覆盖编辑态光标渲染
    settings.HandleTextEvent(TextInputEvent{TextEventType::Enter, ""}, canvas);
    if (settings.IsEditingText() || db.GetNickname() != "极客A") {
        std::cerr << "[FAIL] Nickname UTF-8 inline edit failed! got=" << db.GetNickname() << std::endl;
        std::exit(1);
    }

    // 2. Escape 取消编辑不得篡改已有昵称
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::DeleteAll, ""}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "CanceledName"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Escape, ""}, canvas);
    if (settings.IsEditingText() || db.GetNickname() != "极客A") {
        std::cerr << "[FAIL] Escape did not cancel Nickname inline edit cleanly!" << std::endl;
        std::exit(1);
    }

    // 3. Sync Code 脱敏显隐切换 & 无效同步码拒绝（保留原本地码）
    std::string orig_code = db.GetSyncCode();
    settings.SelectRow(SettingsOverlay::RowSyncCode);
    if (settings.IsSyncCodeRevealed()) {
        std::cerr << "[FAIL] SyncCode should be masked by default!" << std::endl;
        std::exit(1);
    }
    settings.HandleInput(KeyCode::Right, canvas);
    if (!settings.IsSyncCodeRevealed()) {
        std::cerr << "[FAIL] Right key did not toggle SyncCode reveal!" << std::endl;
        std::exit(1);
    }
    settings.HandleInput(KeyCode::Left, canvas);
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "INVALID-0000"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Enter, ""}, canvas);
    if (db.GetSyncCode() != orig_code) {
        std::cerr << "[FAIL] Invalid SyncCode modified local sync_code!" << std::endl;
        std::exit(1);
    }

    // 4. Cloud Endpoint 内联编辑（拒绝空主机 URL、接受有效 URL、窄屏编辑渲染 + offline 切换）
    settings.SelectRow(SettingsOverlay::RowCloudEndpoint);
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::DeleteAll, ""}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "https://"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Enter, ""}, canvas);
    if (cloud.GetEndpoint() == "https://" || !cloud.GetEndpoint().empty()) {
        std::cerr << "[FAIL] Empty-host URL 'https://' should be rejected! got=" << cloud.GetEndpoint() << std::endl;
        std::exit(1);
    }
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::DeleteAll, ""}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "https://demo.workers.dev/"}, canvas);
    {
        TerminalCanvas narrow_edit(44, 20);
        settings.Render(narrow_edit); // 验证极窄视口下长 URL 内联尾部滚动渲染不越界
    }
    settings.HandleTextEvent(TextInputEvent{TextEventType::Enter, ""}, canvas);
    if (cloud.GetEndpoint() != "https://demo.workers.dev") {
        std::cerr << "[FAIL] Inline CloudEndpoint URL edit failed! got=" << cloud.GetEndpoint() << std::endl;
        std::exit(1);
    }
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::DeleteAll, ""}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Char, "offline"}, canvas);
    settings.HandleTextEvent(TextInputEvent{TextEventType::Enter, ""}, canvas);
    if (cloud.IsConfigured() || !cloud.IsForcedOffline()) {
        std::cerr << "[FAIL] Inline CloudEndpoint offline toggle failed!" << std::endl;
        std::exit(1);
    }
    cloud.SetEndpoint("offline");

    // 5. 关闭设置时单次批量推送校验（期间多次改设置未提前推，关闭时仅触发一次）
    settings.SelectRow(SettingsOverlay::RowAudio);
    settings.HandleInput(KeyCode::Enter, canvas);
    settings.SelectRow(SettingsOverlay::RowDinoSpeed);
    settings.HandleInput(KeyCode::Right, canvas);
    if (settings.ConsumeProfilePushedOnClose()) {
        std::cerr << "[FAIL] Profile should not push before Settings closes!" << std::endl;
        std::exit(1);
    }
    // 紧凑与宽屏渲染验证
    TerminalCanvas compact_s(60, 20);
    settings.Render(compact_s);
    settings.Close();
    if (!settings.ConsumeProfilePushedOnClose() || !db.IsProfileDirty()) {
        std::cerr << "[FAIL] SettingsOverlay did not fire batched profile push on Close!" << std::endl;
        std::exit(1);
    }
    if (settings.ConsumeProfilePushedOnClose()) {
        std::cerr << "[FAIL] ConsumeProfilePushedOnClose did not reset after consume!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] SettingsOverlay UTF-8 inline edit, SyncCode mask, Endpoint toggle & batched close push verified" << std::endl;

    // 6. LeaderboardCenter 6 页签导航、周/历史切换、参数筛选器与 [My Data] 矩阵多视口双语渲染
    db.SaveRunRecord("dino", RunParamKey{"medium", "medium", 100}, 1500, 12, false);
    db.SaveRunRecord("dino", RunParamKey{"small", "high", 137}, 920, 4, false);
    db.SaveRunRecord("snake", RunParamKey{"default", "medium", 100}, 1800, 5, false);
    db.SaveRunRecord("tetris", RunParamKey{"default", "high", 150}, 3600, 8, false);
    db.SaveRunRecord("mario", RunParamKey{"default", "medium", 100}, 16200, 15, true);

    LeaderboardCenter lb;
    lb.Open(LeaderboardTab::Overall);
    if (!lb.IsOpen() || lb.GetActiveTab() != LeaderboardTab::Overall || lb.GetScope() != LeaderboardScope::Weekly) {
        std::cerr << "[FAIL] LeaderboardCenter initial state wrong!" << std::endl;
        std::exit(1);
    }
    lb.HandleInput(KeyCode::KeyW);
    if (lb.GetScope() != LeaderboardScope::AllTime) {
        std::cerr << "[FAIL] LeaderboardCenter Weekly/AllTime toggle failed!" << std::endl;
        std::exit(1);
    }
    lb.HandleInput(KeyCode::Key2); // Dino tab
    if (lb.GetActiveTab() != LeaderboardTab::Dino ||
        !IsStandardRankedConfig("dino", lb.GetGameFilter("dino"))) {
        std::cerr << "[FAIL] Dino tab did not default to Standard Ranked Config!" << std::endl;
        std::exit(1);
    }
    lb.HandleInput(KeyCode::KeyM); // medium -> small
    lb.HandleInput(KeyCode::KeyS); // medium -> low
    lb.HandleInput(KeyCode::KeyF); // 100 -> 0
    RunParamKey df = lb.GetGameFilter("dino");
    if (df.map_size != "small" || df.speed_tier != "low" || df.accel_bps != 0) {
        std::cerr << "[FAIL] Dino tab parameter filter keys M/S/F failed! got=" << df.ToCanonicalKey() << std::endl;
        std::exit(1);
    }
    lb.HandleInput(KeyCode::Key0); // Reset back to standard
    if (!IsStandardRankedConfig("dino", lb.GetGameFilter("dino"))) {
        std::cerr << "[FAIL] [0] reset to Standard filter failed!" << std::endl;
        std::exit(1);
    }

    // 切至 [6] 我的数据 并遍历所有游戏/地图及宽/中/窄三套视口 + 中英双语渲染
    lb.HandleInput(KeyCode::Key6);
    if (lb.GetActiveTab() != LeaderboardTab::MyData) {
        std::cerr << "[FAIL] Key6 did not open MyData tab!" << std::endl;
        std::exit(1);
    }
    lb.HandleInput(KeyCode::KeyM); // Dino map -> small (triggers non-preset 1.37x overflow line!)
    if (lb.GetMyDataDinoMap() != "small") {
        std::cerr << "[FAIL] MyData Dino map switch failed!" << std::endl;
        std::exit(1);
    }

    const int sizes[3][2] = {{120, 80}, {80, 44}, {60, 26}};
    for (int lang_i = 0; lang_i < 2; ++lang_i) {
        I18n::Instance().SetPreference(lang_i == 0 ? LangPreference::Zh : LangPreference::En, false);
        for (const auto& sz : sizes) {
            TerminalCanvas vc(sz[0], sz[1]);
            for (int t = 0; t < static_cast<int>(LeaderboardTab::Count); ++t) {
                lb.SetActiveTab(static_cast<LeaderboardTab>(t));
                lb.Update(0.05f);
                lb.Render(vc);
            }
            // Test narrow horizontal paging & game switching inside MyData
            lb.SetActiveTab(LeaderboardTab::MyData);
            lb.HandleInput(KeyCode::Right);
            lb.Render(vc);
            lb.HandleInput(KeyCode::Down); // snake
            lb.Render(vc);
            lb.HandleInput(KeyCode::Down); // tetris
            lb.Render(vc);
            lb.HandleInput(KeyCode::Down); // mario
            lb.Render(vc);
            lb.HandleInput(KeyCode::Down); // back to dino
        }
    }
    lb.HandleInput(KeyCode::Escape);
    if (lb.IsOpen()) {
        std::cerr << "[FAIL] LeaderboardCenter did not close on Escape!" << std::endl;
        std::exit(1);
    }

    GameplayConfig::Instance().ResetToDefaults(true);
    RetroAudio::Instance().SetMuted(false, false);
    I18n::Instance().SetPreference(LangPreference::Auto, true);
    db.Close();
    CleanupSqliteTestFiles(db_file);
    std::cout << "[PASS] LeaderboardCenter 6 tabs, Weekly/AllTime, M/S/F/0 filters & EN/ZH 120x80/80x44/60x26 Matrix verified" << std::endl;
}

// CLI: retro font [check | setup-wt [--dry-run] | guide [wt|vscode|macos|linux|conhost]]
int RunFontCommand(int argc, char* argv[]) {
    std::string sub = (argc >= 3) ? ToLowerAsciiTrimmed(argv[2]) : "check";
    if (sub == "check") {
        std::string border = "auto";
        LocalDatabase& db = LocalDatabase::Instance();
        if (db.Open()) {
            border = db.GetConfig("ui_border_style", "auto");
            db.Close();
        }
        return RunFontCheckCli(border);
    }
    if (sub == "setup-wt") {
        bool dry_run = false;
        for (int i = 3; i < argc; ++i) {
            std::string a = ToLowerAsciiTrimmed(argv[i]);
            if (a == "--dry-run" || a == "-n") {
                dry_run = true;
            } else {
                std::cerr << "[ERROR] Unknown option for 'retro font setup-wt': " << argv[i] << "\n";
                return 1;
            }
        }
        return RunFontSetupWtCli(dry_run, "");
    }
    if (sub == "guide") {
        std::string target = (argc >= 4) ? argv[3] : "";
        return RunFontGuideCli(target);
    }
    if (sub == "help" || sub == "--help" || sub == "-h") {
        std::cout << "Usage:\n"
                  << "  retro font [check]                      Inspect terminal host, fonts & alignment\n"
                  << "  retro font setup-wt [--dry-run]         Back up & add dedicated \"Retro Arcade\" WT profile\n"
                  << "  retro font guide [wt|vscode|macos|linux|conhost]  Print copy-paste font & lineHeight=1.0 config\n";
        return 0;
    }
    std::cerr << "[ERROR] Unknown 'retro font' subcommand: " << sub << "\n"
              << "Use: retro font [check | setup-wt [--dry-run] | guide [target]]\n";
    return 1;
}

// v1.4.0 自测套件 1: SGR 排版无泄露、7 主题 WCAG 对比度、默认迁移、BossScreen 透传与 UiKit 多视口渲染
void RunTypographyAndThemeSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.4.0] Running Typography SGR, 7-Theme WCAG & UiKit Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 1. SGR 样式位、Bold 优先于 Dim、从样式文本切回 ▀ 半字符像素必发 \033[0m（零样式泄露）
    {
        TerminalCanvas c(30, 12);
        c.Clear(Pixel{17, 21, 33});
        c.DrawTextRow(1, 0, "B", colors::White, Pixel{17, 21, 33}, false, StyleBold);
        c.DrawTextRow(3, 0, "D", colors::LightGray, Pixel{17, 21, 33}, false, StyleDim);
        c.DrawTextRow(5, 0, "BU", colors::CoinGold, Pixel{17, 21, 33}, false,
                      static_cast<uint8_t>(StyleBold | StyleDim | StyleUnderline));
        c.SetPixel(7, 0, colors::CyberCyan);
        c.SetPixel(7, 1, colors::RetroGreen);

        if (c.GetTextGlyph(1, 0).style != StyleBold ||
            c.GetTextGlyph(3, 0).style != StyleDim ||
            c.GetTextGlyph(5, 0).style != static_cast<uint8_t>(StyleBold | StyleUnderline)) {
            std::cerr << "[FAIL] TextGlyph SGR normalization failed!" << std::endl;
            std::exit(1);
        }

        std::string ansi = c.RenderToAnsiStringForTest(true);
        size_t pos_bold = ansi.find("\033[1m");
        size_t pos_dim = ansi.find("\033[2m");
        size_t pos_bu = ansi.find("\033[1;4m");
        if (pos_bold == std::string::npos || pos_dim == std::string::npos || pos_bu == std::string::npos) {
            std::cerr << "[FAIL] Expected SGR sequences (\\033[1m / \\033[2m / \\033[1;4m) missing!" << std::endl;
            std::exit(1);
        }
        size_t pos_bu_text = ansi.find('U', pos_bu);
        size_t pos_halfblock = (pos_bu_text != std::string::npos) ? ansi.find("\xE2\x96\x80", pos_bu_text) : std::string::npos;
        size_t pos_reset = (pos_bu_text != std::string::npos) ? ansi.find("\033[0m", pos_bu_text) : std::string::npos;
        if (pos_bu_text == std::string::npos || pos_halfblock == std::string::npos ||
            pos_reset == std::string::npos || pos_reset > pos_halfblock) {
            std::cerr << "[FAIL] SGR reset (\\033[0m) missing before half-block pixel transition (style bleed)!" << std::endl;
            std::exit(1);
        }

        // 部分样式关闭（StyleBold|StyleUnderline -> StyleBold）也必须先发 \033[0m 再重设 \033[1m
        TerminalCanvas c2(20, 4);
        c2.Clear(Pixel{17, 21, 33});
        c2.DrawTextRow(1, 0, "A", colors::CoinGold, Pixel{17, 21, 33}, false,
                       static_cast<uint8_t>(StyleBold | StyleUnderline));
        c2.DrawTextRow(2, 0, "B", colors::CoinGold, Pixel{17, 21, 33}, false, StyleBold);
        std::string ansi2 = c2.RenderToAnsiStringForTest(true);
        size_t pos_a = ansi2.find('A');
        size_t pos_b = (pos_a != std::string::npos) ? ansi2.find('B', pos_a) : std::string::npos;
        size_t pos_rst_ab = (pos_a != std::string::npos) ? ansi2.find("\033[0m", pos_a) : std::string::npos;
        size_t pos_rebold = (pos_rst_ab != std::string::npos) ? ansi2.find("\033[1m", pos_rst_ab) : std::string::npos;
        if (pos_a == std::string::npos || pos_b == std::string::npos ||
            pos_rst_ab == std::string::npos || pos_rst_ab > pos_b ||
            pos_rebold == std::string::npos || pos_rebold > pos_b) {
            std::cerr << "[FAIL] Partial SGR style turn-off (Bold+Underline -> Bold) did not emit \\033[0m + \\033[1m!" << std::endl;
            std::exit(1);
        }

        // BossScreen 原始 RGB 透传校验
        c.SetPalette(PaletteTheme::GameBoy);
        c.SetScanlines(true);
        c.SetRawPassthrough(true);
        c.Clear(Pixel{12, 12, 12});
        c.DrawTextRow(1, 0, "$ cmake", Pixel{110, 210, 130}, Pixel{12, 12, 12}, false);
        std::string boss_ansi = c.RenderToAnsiStringForTest(true);
        if (boss_ansi.find("38;2;110;210;130m") == std::string::npos ||
            boss_ansi.find("48;2;12;12;12m") == std::string::npos) {
            std::cerr << "[FAIL] SetRawPassthrough(true) did not bypass GameBoy/scanline filter for BossScreen!" << std::endl;
            std::exit(1);
        }
        c.SetRawPassthrough(false);
    }
    std::cout << "[PASS] SGR Bold/Dim/Underline emission, zero-bleed \\033[0m reset & BossScreen raw passthrough verified" << std::endl;

    // 2. 7 套主题枚举往返、别名解析、7 步循环、新库默认 Midnight、老库偏好保留与本地配置不上云
    {
        if (PaletteFromString("midnight") != PaletteTheme::Midnight ||
            PaletteFromString("soft") != PaletteTheme::Midnight ||
            PaletteFromString("gruvbox") != PaletteTheme::Warm ||
            PaletteFromString("light") != PaletteTheme::Paper ||
            PaletteFromString("classic") != PaletteTheme::NES ||
            PaletteFromString("green") != PaletteTheme::Matrix ||
            PaletteFromString("dmg") != PaletteTheme::GameBoy ||
            PaletteFromString("crt") != PaletteTheme::Amber ||
            PaletteFromString("unknown_xyz") != PaletteTheme::Midnight) {
            std::cerr << "[FAIL] PaletteFromString 7-theme alias/fallback mismatch!" << std::endl;
            std::exit(1);
        }
        PaletteTheme p = PaletteTheme::Midnight;
        for (int i = 0; i < kPaletteThemeCount; ++i) {
            if (PaletteFromString(PaletteToString(p)) != p) {
                std::cerr << "[FAIL] Palette round-trip failed for idx=" << i << std::endl;
                std::exit(1);
            }
            if (PrevPalette(NextPalette(p)) != p) {
                std::cerr << "[FAIL] PrevPalette(NextPalette) mismatch for idx=" << i << std::endl;
                std::exit(1);
            }
            p = NextPalette(p);
        }
        if (p != PaletteTheme::Midnight) {
            std::cerr << "[FAIL] 7-step NextPalette did not wrap back to Midnight!" << std::endl;
            std::exit(1);
        }

        const std::string db_file = "test_v140_theme.db";
        CleanupSqliteTestFiles(db_file);
        LocalDatabase& db = LocalDatabase::Instance();
        db.Close();
        if (!db.Open(db_file)) {
            std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
            std::exit(1);
        }
        if (PaletteFromString(db.GetConfig("palette", "midnight")) != PaletteTheme::Midnight) {
            std::cerr << "[FAIL] Fresh DB did not default palette to Midnight!" << std::endl;
            std::exit(1);
        }
        db.SetConfig("palette", "nes");
        db.SetConfig("ui_border_style", "ascii");
        db.SetConfig("conhost_auto_font", "0");
        if (PaletteFromString(db.GetConfig("palette", "midnight")) != PaletteTheme::NES) {
            std::cerr << "[FAIL] Explicit saved legacy 'nes' palette was overwritten!" << std::endl;
            std::exit(1);
        }
        ProfileSnapshot snap = db.ExportProfileSnapshot();
        if (snap.profile_json.find("ui_border_style") != std::string::npos ||
            snap.profile_json.find("conhost_auto_font") != std::string::npos) {
            std::cerr << "[FAIL] Device-local terminal keys leaked into cloud profile_json: "
                      << snap.profile_json << std::endl;
            std::exit(1);
        }
        db.Close();
        CleanupSqliteTestFiles(db_file);
    }
    std::cout << "[PASS] 7-theme round-trip, default=Midnight migration, legacy preservation & local-only isolation verified" << std::endl;

    // 3. 全部 7 套主题 WCAG 2.1 对比度自动化门禁（含单色滤镜映射后实测对比度）
    for (int i = 0; i < kPaletteThemeCount; ++i) {
        PaletteTheme pt = static_cast<PaletteTheme>(i);
        const UiTheme& t = GetUiTheme(pt);
        Pixel eff_primary = EffectiveThemePixel(t.text_primary, pt);
        Pixel eff_secondary = EffectiveThemePixel(t.text_secondary, pt);
        Pixel eff_panel = EffectiveThemePixel(t.bg_panel, pt);
        Pixel eff_selected = EffectiveThemePixel(t.bg_selected, pt);

        double cr_pri_panel = ContrastRatio(eff_primary, eff_panel);
        double cr_pri_sel = ContrastRatio(eff_primary, eff_selected);
        double cr_sec_panel = ContrastRatio(eff_secondary, eff_panel);

        if (cr_pri_panel < 4.5 || cr_pri_sel < 4.5 || cr_sec_panel < 3.0) {
            std::cerr << "[FAIL] WCAG contrast check failed for theme " << PaletteToString(pt)
                      << "! pri/panel=" << cr_pri_panel
                      << ", pri/sel=" << cr_pri_sel
                      << ", sec/panel=" << cr_sec_panel << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] All 7 UiTheme presets passed WCAG contrast gate (primary>=4.5:1, secondary>=3.0:1 post-filter)" << std::endl;

    // 4. BorderStyle 解析 + UiKit 多视口 (120x80 / 80x44 / 50x24) 渲染回归
    {
        TerminalCanvas vc(120, 80);
        vc.SetBorderStyle(BorderStyle::Auto);
        vc.SetAutoUnicodeRounded(true);
        if (vc.GetResolvedBorderStyle() != BorderStyle::Rounded) {
            std::cerr << "[FAIL] BorderStyle::Auto should resolve to Rounded when unicode supported!" << std::endl;
            std::exit(1);
        }
        vc.SetAutoUnicodeRounded(false);
        if (vc.GetResolvedBorderStyle() != BorderStyle::Ascii) {
            std::cerr << "[FAIL] BorderStyle::Auto should resolve to Ascii when unicode unsupported!" << std::endl;
            std::exit(1);
        }
        if (BorderStyleFromString(BorderStyleToString(BorderStyle::Sharp)) != BorderStyle::Sharp ||
            NextBorderStyle(BorderStyle::Ascii) != BorderStyle::Auto) {
            std::cerr << "[FAIL] BorderStyle round-trip or cycle failed!" << std::endl;
            std::exit(1);
        }

        const int viewports[3][2] = {{120, 80}, {80, 44}, {50, 24}};
        const BorderStyle styles[3] = {BorderStyle::Rounded, BorderStyle::Sharp, BorderStyle::Ascii};
        for (const auto& vp : viewports) {
            for (BorderStyle bs : styles) {
                TerminalCanvas cv(vp[0], vp[1]);
                cv.SetPalette(PaletteTheme::Paper);
                cv.SetBorderStyle(bs);
                const UiTheme& th = GetUiTheme(cv.GetPalette());
                ui::DrawCard(cv, 1, 1, vp[0] - 2, cv.GetTerminalRows() - 2,
                             th.bg_panel, th.border_focus, "卡片测试 Card", th.text_primary, th.bg_panel, false);
                ui::DrawBannerArt(cv, 2, 2, vp[0] - 4, th, th.bg_panel);
                ui::DrawDivider(cv, 1, 7, vp[0] - 2, th.border_subtle, th.bg_panel, true);
                ui::DrawSectionHeader(cv, 3, 8, vp[0] - 6, "分组标题 Section", th.accent_primary, th.border_subtle, th.bg_panel);
                ui::DrawProgressBar(cv, 3, 9, 12, 0.65f, th.accent_gold, th.border_subtle, th.bg_panel);
                ui::DrawScrollBar(cv, vp[0] - 3, 3, std::max(3, cv.GetTerminalRows() - 6), 4, 24, th, th.bg_panel);
                ui::DrawKeyHintBar(cv, 2, cv.GetTerminalRows() - 3, vp[0] - 4,
                                   {{"ENTER", "开玩"}, {"B", "框线"}, {"ESC", "退出"}}, th, th.bg_panel, true);
                std::string rendered = cv.RenderToAnsiStringForTest(true);
                if (rendered.empty()) {
                    std::cerr << "[FAIL] UiKit rendered empty frame on " << vp[0] << "x" << vp[1] << std::endl;
                    std::exit(1);
                }
            }
        }
    }
    std::cout << "[PASS] BorderStyle auto/manual resolution & UiKit multi-viewport (120x80/80x44/50x24) render verified" << std::endl;
}

// v1.4.0 自测套件 2: 跨终端宿主识别、JSONC WT Profile 补丁器（备份/幂等/dry-run/不改 defaultProfile）与 FontCheckOverlay
void RunTerminalFontAdapterSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.4.0] Running Terminal Font Adapter, WT JSONC Patcher & FontCheckOverlay Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    // 1. 全量终端宿主识别校验（含 VSCode 继承 WT_SESSION 优先判别）
    {
        TerminalEnvSnapshot e;
        e.is_windows = true;
        if (DetectTerminalHost(e) != TerminalHost::WindowsConhost) {
            std::cerr << "[FAIL] Expected WindowsConhost!" << std::endl;
            std::exit(1);
        }
        e.wt_session = "1234-5678";
        if (DetectTerminalHost(e) != TerminalHost::WindowsTerminal) {
            std::cerr << "[FAIL] Expected WindowsTerminal!" << std::endl;
            std::exit(1);
        }
        e.term_program = "vscode";
        if (DetectTerminalHost(e) != TerminalHost::VSCode) {
            std::cerr << "[FAIL] Expected VSCode to take priority over inherited WT_SESSION!" << std::endl;
            std::exit(1);
        }

        TerminalEnvSnapshot m;
        m.term_program = "iTerm.app";
        if (DetectTerminalHost(m) != TerminalHost::ITerm2) std::exit(1);
        m.term_program = "Apple_Terminal";
        if (DetectTerminalHost(m) != TerminalHost::AppleTerminal) std::exit(1);

        TerminalEnvSnapshot l;
        l.kitty_window_id = "1";
        if (DetectTerminalHost(l) != TerminalHost::Kitty) std::exit(1);
        l = TerminalEnvSnapshot{};
        l.alacritty_window_id = "42";
        if (DetectTerminalHost(l) != TerminalHost::Alacritty) std::exit(1);
        l = TerminalEnvSnapshot{};
        l.wezterm_executable = "/usr/bin/wezterm";
        if (DetectTerminalHost(l) != TerminalHost::WezTerm) std::exit(1);
        l = TerminalEnvSnapshot{};
        l.ghostty_resources = "/usr/share/ghostty";
        if (DetectTerminalHost(l) != TerminalHost::Ghostty) std::exit(1);
        l = TerminalEnvSnapshot{};
        l.konsole_version = "240200";
        if (DetectTerminalHost(l) != TerminalHost::Konsole) std::exit(1);
        l = TerminalEnvSnapshot{};
        l.vte_version = "7400";
        if (DetectTerminalHost(l) != TerminalHost::GnomeTerminal) std::exit(1);

        if (!IsSuboptimalConhostFont("Terminal", 16) ||
            !IsSuboptimalConhostFont("NSimSun", 18) ||
            !IsSuboptimalConhostFont("Consolas", 12) ||
            IsSuboptimalConhostFont("Cascadia Mono", 18)) {
            std::cerr << "[FAIL] IsSuboptimalConhostFont heuristic mismatch!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] All 11 TerminalHost detectors & conhost font quality heuristics verified" << std::endl;

    // 2. Windows Terminal settings.json JSONC 补丁器：标准 JSON、带注释/尾逗号 JSONC、幂等更新与绝不改 defaultProfile
    {
        const std::string jsonc_fixture =
            "{\n"
            "    // User comment must stay intact\n"
            "    \"defaultProfile\": \"{61c54bbd-c2c6-5271-96e7-009a87ff44bf}\",\n"
            "    \"profiles\": {\n"
            "        /* Block comment with { [ ] } inside */\n"
            "        \"defaults\": {\n"
            "            \"font\": { \"face\": \"Consolas\" }\n"
            "        },\n"
            "        \"list\": [\n"
            "            {\n"
            "                \"guid\": \"{61c54bbd-c2c6-5271-96e7-009a87ff44bf}\",\n"
            "                \"name\": \"Windows PowerShell\"\n"
            "            },\n"
            "        ]\n"
            "    }\n"
            "}\n";

        WtPatchResult r1 = PatchWindowsTerminalSettingsJson(jsonc_fixture, "D:\\Games\\retro.exe", "Sarasa Term SC");
        if (!r1.ok || r1.updated_existing ||
            r1.patched_content.find(kRetroWtProfileGuid) == std::string::npos ||
            r1.patched_content.find("\"lineHeight\": 1.0") == std::string::npos ||
            r1.patched_content.find("\"face\": \"Sarasa Term SC\"") == std::string::npos ||
            r1.patched_content.find("// User comment must stay intact") == std::string::npos ||
            r1.patched_content.find("\"defaultProfile\": \"{61c54bbd-c2c6-5271-96e7-009a87ff44bf}\"") == std::string::npos) {
            std::cerr << "[FAIL] JSONC WT settings first patch failed! err=" << r1.error << std::endl;
            std::exit(1);
        }

        WtPatchResult r2 = PatchWindowsTerminalSettingsJson(r1.patched_content, "D:\\Games\\retro.exe", "Cascadia Mono");
        size_t first_guid = r2.patched_content.find(kRetroWtProfileGuid);
        size_t second_guid = (first_guid != std::string::npos)
            ? r2.patched_content.find(kRetroWtProfileGuid, first_guid + 1)
            : std::string::npos;
        if (!r2.ok || !r2.updated_existing ||
            first_guid == std::string::npos || second_guid != std::string::npos ||
            r2.patched_content.find("\"face\": \"Cascadia Mono\"") == std::string::npos ||
            r2.patched_content.find("\"defaultProfile\": \"{61c54bbd-c2c6-5271-96e7-009a87ff44bf}\"") == std::string::npos) {
            std::cerr << "[FAIL] JSONC WT settings idempotent update failed! err=" << r2.error << std::endl;
            std::exit(1);
        }

        const std::string std_fixture =
            "{\n"
            "  \"defaultProfile\": \"{orig-default}\",\n"
            "  \"profiles\": {\n"
            "    \"list\": [\n"
            "      { \"guid\": \"{orig-default}\", \"name\": \"PowerShell\" }\n"
            "    ]\n"
            "  }\n"
            "}\n";
        const std::string tmp_settings = "test_v140_wt_settings.json";
        std::remove(tmp_settings.c_str());
        {
            std::ofstream ofs(tmp_settings, std::ios::binary | std::ios::trunc);
            ofs << std_fixture;
        }
        WtPatchResult dry = ApplyWindowsTerminalProfile(tmp_settings, true, "C:\\retro.exe", "Cascadia Mono");
        std::string after_dry;
        {
            std::ifstream ifs(tmp_settings, std::ios::binary);
            std::ostringstream oss;
            oss << ifs.rdbuf();
            after_dry = oss.str();
        }
        if (!dry.ok || !dry.dry_run || !dry.backup_path.empty() || after_dry != std_fixture) {
            std::cerr << "[FAIL] ApplyWindowsTerminalProfile --dry-run unexpectedly modified disk! err=" << dry.error << std::endl;
            std::remove(tmp_settings.c_str());
            std::exit(1);
        }

        WtPatchResult applied = ApplyWindowsTerminalProfile(tmp_settings, false, "C:\\retro.exe", "Cascadia Mono");
        std::string bak_content, new_content;
        if (applied.ok && !applied.backup_path.empty()) {
            std::ifstream bifs(applied.backup_path, std::ios::binary);
            std::ostringstream boss;
            boss << bifs.rdbuf();
            bak_content = boss.str();

            std::ifstream nifs(tmp_settings, std::ios::binary);
            std::ostringstream noss;
            noss << nifs.rdbuf();
            new_content = noss.str();
        }
        std::remove(tmp_settings.c_str());
        if (!applied.backup_path.empty()) std::remove(applied.backup_path.c_str());

        if (!applied.ok || applied.backup_path.find(".retro-bak-") == std::string::npos ||
            bak_content != std_fixture ||
            new_content.find(kRetroWtProfileGuid) == std::string::npos ||
            new_content.find("\"defaultProfile\": \"{orig-default}\"") == std::string::npos ||
            !ValidateBalancedJsonc(new_content)) {
            std::cerr << "[FAIL] ApplyWindowsTerminalProfile backup/write validation failed! err=" << applied.error << std::endl;
            std::exit(1);
        }

        // 额外 JSONC 边界夹具：UTF-8 BOM、空 list、旧版 profiles 数组、无 list 的 profiles 对象、字符串内嵌引号/花括号/注释
        const std::string bom_empty_fixture =
            "\xEF\xBB\xBF{\n"
            "  \"defaultProfile\": \"{bom-def}\",\n"
            "  \"profiles\": { \"list\": [] }\n"
            "}\n";
        WtPatchResult rb = PatchWindowsTerminalSettingsJson(bom_empty_fixture, "C:\\retro.exe", "Maple Mono CN");
        if (!rb.ok || rb.patched_content.find(kRetroWtProfileGuid) == std::string::npos ||
            rb.patched_content.find("\"defaultProfile\": \"{bom-def}\"") == std::string::npos) {
            std::cerr << "[FAIL] WT JSONC BOM + empty list fixture failed! err=" << rb.error << std::endl;
            std::exit(1);
        }

        const std::string legacy_arr_fixture =
            "{\n"
            "  \"defaultProfile\": \"{leg-def}\",\n"
            "  \"profiles\": [\n"
            "    { \"guid\": \"{leg-def}\", \"name\": \"Edge { // /* \\\" } Name\" }\n"
            "  ]\n"
            "}\n";
        WtPatchResult rl = PatchWindowsTerminalSettingsJson(legacy_arr_fixture, "C:\\retro.exe", "Cascadia Mono");
        if (!rl.ok || rl.patched_content.find(kRetroWtProfileGuid) == std::string::npos ||
            rl.patched_content.find("Edge { // /* \\\" } Name") == std::string::npos) {
            std::cerr << "[FAIL] WT JSONC legacy array + quoted braces fixture failed! err=" << rl.error << std::endl;
            std::exit(1);
        }

        const std::string no_list_fixture =
            "{\n"
            "  \"defaultProfile\": \"{nolist-def}\",\n"
            "  \"profiles\": {\n"
            "    \"defaults\": { \"font\": { \"face\": \"Consolas\" } }\n"
            "  }\n"
            "}\n";
        WtPatchResult rnl = PatchWindowsTerminalSettingsJson(no_list_fixture, "C:\\retro.exe", "JetBrains Mono");
        if (!rnl.ok || rnl.patched_content.find("\"list\"") == std::string::npos ||
            rnl.patched_content.find(kRetroWtProfileGuid) == std::string::npos) {
            std::cerr << "[FAIL] WT JSONC missing list under profiles fixture failed! err=" << rnl.error << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] WT JSONC patcher (comments, trailing commas, BOM, legacy array, idempotency, dry-run & backup) verified" << std::endl;

    // 3. SettingsOverlay 分组行 (RowBorderStyle + RowFontCheck) 与 FontCheckOverlay 实时 [B] 切框线 + 多视口渲染
    {
        const std::string db_file = "test_v140_font_overlay.db";
        CleanupSqliteTestFiles(db_file);
        LocalDatabase& db = LocalDatabase::Instance();
        db.Close();
        if (!db.Open(db_file)) {
            std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
            std::exit(1);
        }
        CloudSyncWorker::Instance().SetEndpoint("offline");

        TerminalCanvas canvas(120, 80);
        SettingsOverlay settings;
        settings.Open();

        settings.SelectRow(SettingsOverlay::RowBorderStyle);
        settings.HandleInput(KeyCode::Right, canvas);
        if (canvas.GetBorderStyle() != BorderStyle::Rounded || db.GetConfig("ui_border_style") != "rounded") {
            std::cerr << "[FAIL] SettingsOverlay RowBorderStyle did not switch/persist locally!" << std::endl;
            std::exit(1);
        }
        settings.Close();
        if (settings.ConsumeProfilePushedOnClose()) {
            std::cerr << "[FAIL] Local-only ui_border_style change should NOT trigger cloud profile push!" << std::endl;
            std::exit(1);
        }

        settings.Open();
        settings.SelectRow(SettingsOverlay::RowFontCheck);
        settings.HandleInput(KeyCode::Enter, canvas);
        if (!settings.IsFontCheckOpen()) {
            std::cerr << "[FAIL] RowFontCheck Enter did not open FontCheckOverlay!" << std::endl;
            std::exit(1);
        }
        BorderStyle before_b = canvas.GetBorderStyle();
        settings.HandleInput(KeyCode::KeyB, canvas);
        if (canvas.GetBorderStyle() != NextBorderStyle(before_b)) {
            std::cerr << "[FAIL] [B] inside FontCheckOverlay did not live-cycle BorderStyle!" << std::endl;
            std::exit(1);
        }
        const int sizes[3][2] = {{120, 80}, {80, 44}, {54, 24}};
        for (const auto& sz : sizes) {
            TerminalCanvas vc(sz[0], sz[1]);
            vc.SetBorderStyle(canvas.GetBorderStyle());
            settings.Render(vc);
        }
        settings.HandleInput(KeyCode::Escape, canvas);
        if (settings.IsFontCheckOpen() || !settings.IsOpen()) {
            std::cerr << "[FAIL] Escape inside FontCheckOverlay should close overlay and keep Settings open!" << std::endl;
            std::exit(1);
        }
        settings.Close();
        db.Close();
        CleanupSqliteTestFiles(db_file);
    }
    std::cout << "[PASS] SettingsOverlay grouped rows, local-only border toggle & FontCheckOverlay multi-viewport verified" << std::endl;
}

// v1.4.1 自测套件: 贪吃蛇三挡固定地图 (S/M/L)、终端 >= 地图锁死画布、窄屏夹紧、旧库 default->medium 迁移与设置/榜单联动
void RunV141SnakeFixedArenaSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.4.1] Running Snake Fixed S/M/L Arena, Canvas Lock & Migration Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    const std::string db_file = "test_v141_snake_map.db";
    CleanupSqliteTestFiles(db_file);
    LocalDatabase& db = LocalDatabase::Instance();
    db.Close();
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
        std::exit(1);
    }
    CloudSyncWorker::Instance().SetEndpoint("offline");

    GameplayConfig& gc = GameplayConfig::Instance();
    gc.ResetToDefaults(true);

    // 1. 三挡地图尺寸、居中锁定与放缩不变性（终端 >= 地图尺寸时锁死画布与网格）
    {
        struct Case {
            SnakeMapSize sz;
            int exp_gw, exp_gh, exp_aw, exp_ah;
        };
        const Case cases[3] = {
            {SnakeMapSize::Small,  28, 14,  64, 42},
            {SnakeMapSize::Medium, 36, 18,  80, 50},
            {SnakeMapSize::Large,  48, 24, 104, 62},
        };
        for (const auto& c : cases) {
            gc.SetSnakeMapSize(c.sz, true);
            SnakeGame snake;
            snake.Init(140, 80);
            if (snake.GetActiveMapSize() != c.sz ||
                snake.GetGridW() != c.exp_gw || snake.GetGridH() != c.exp_gh ||
                snake.GetArenaWidth() != c.exp_aw || snake.GetArenaHeight() != c.exp_ah ||
                snake.IsArenaClamped()) {
                std::cerr << "[FAIL] Snake map dims mismatch for " << GameplayConfig::SnakeMapSizeToString(c.sz)
                          << "! grid=" << snake.GetGridW() << "x" << snake.GetGridH()
                          << ", arena=" << snake.GetArenaWidth() << "x" << snake.GetArenaHeight() << std::endl;
                std::exit(1);
            }
            GridPoint head_before = snake.GetHeadPos();
            GridPoint food_before = snake.GetFoodPos();

            // 拖拽放大终端至 180x96：网格与逻辑画布严格锁死，仅重新居中，蛇与食物坐标纹丝不动
            snake.OnResize(180, 96);
            int exp_ox = (180 - c.exp_aw) / 2;
            int exp_oy = ((96 - c.exp_ah) / 2) & ~1;
            if (snake.GetGridW() != c.exp_gw || snake.GetGridH() != c.exp_gh ||
                snake.GetArenaWidth() != c.exp_aw || snake.GetArenaHeight() != c.exp_ah ||
                snake.GetArenaOffsetX() != exp_ox || snake.GetArenaOffsetY() != exp_oy ||
                snake.IsArenaClamped() ||
                snake.GetHeadPos() != head_before || snake.GetFoodPos() != food_before) {
                std::cerr << "[FAIL] Snake canvas/grid was not locked on terminal enlarge! grid="
                          << snake.GetGridW() << "x" << snake.GetGridH()
                          << ", ox=" << snake.GetArenaOffsetX() << ", oy=" << snake.GetArenaOffsetY() << std::endl;
                std::exit(1);
            }

            // 缩小终端但仍等于地图尺寸：依然锁死不夹紧
            snake.OnResize(c.exp_aw, c.exp_ah);
            if (snake.IsArenaClamped() ||
                snake.GetGridW() != c.exp_gw || snake.GetGridH() != c.exp_gh ||
                snake.GetArenaOffsetX() != 0 || snake.GetArenaOffsetY() != 0) {
                std::cerr << "[FAIL] Snake exact-fit terminal should not clamp!" << std::endl;
                std::exit(1);
            }

            // 7 套主题全量渲染无越界（含 Soft Paper 浅色主题）
            TerminalCanvas rc(140, 80);
            snake.OnResize(140, 80);
            for (int ti = 0; ti < kPaletteThemeCount; ++ti) {
                rc.SetPalette(static_cast<PaletteTheme>(ti));
                snake.Render(rc);
            }
        }
    }
    std::cout << "[PASS] Snake S/M/L fixed grids (28x14 / 36x18 / 48x24), canvas lock & 7-theme render verified" << std::endl;

    // 2. 窄终端安全夹紧、极矮画布 (24x20) 边界守卫与局内大->小热切夹紧
    {
        gc.SetSnakeMapSize(SnakeMapSize::Large, true);
        SnakeGame snake;
        snake.Init(120, 80);
        snake.OnResize(80, 44);
        if (!snake.IsArenaClamped() || snake.GetArenaWidth() != 80 || snake.GetArenaHeight() != 44 ||
            snake.GetGridW() > 36 || snake.GetGridH() > 15) {
            std::cerr << "[FAIL] Snake Large arena did not safely clamp on 80x44! arena="
                      << snake.GetArenaWidth() << "x" << snake.GetArenaHeight()
                      << ", grid=" << snake.GetGridW() << "x" << snake.GetGridH() << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_narrow(80, 44);
        snake.Render(c_narrow);

        // 极小视口 (24x20) 必须严守 arena <= canvas 且出生蛇身无负坐标
        SnakeGame tiny;
        tiny.Init(24, 20);
        if (!tiny.IsArenaClamped() || tiny.GetArenaWidth() > 24 || tiny.GetArenaHeight() > 20 ||
            tiny.GetHeadPos().x < 0 || tiny.GetHeadPos().x >= tiny.GetGridW() ||
            tiny.GetHeadPos().y < 0 || tiny.GetHeadPos().y >= tiny.GetGridH()) {
            std::cerr << "[FAIL] Snake tiny viewport (24x20) violated bounds!" << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_tiny(24, 20);
        tiny.Render(c_tiny);

        // CLI --map Large 启动后，将蛇走出 Small (28x14) 边界并拐弯，再局内 [O] 切至 Small 触发 RefreshGameplayConfig：
        // 必须安全平移保持所有蛇身互不重叠、不越界，且下一步不会发生冤死自撞
        GameplayOverride ov{true, SpeedTier::High, true, 1.5f, false, DinoMapSize::Medium, true, SnakeMapSize::Large};
        SnakeGame live_switch;
        live_switch.SetGameplayOverride(ov);
        live_switch.Init(140, 80);
        if (live_switch.GetActiveMapSize() != SnakeMapSize::Large || live_switch.GetGridW() != 48) {
            std::cerr << "[FAIL] Snake CLI GameplayOverride --map Large did not apply!" << std::endl;
            std::exit(1);
        }
        // 先向右推进至 x >= 34 (远超 Small 28 宽边界)，再向下弯折并吃果增长，模拟真实越界蛇形
        live_switch.ForceSetFoodPos({0, 0}); // 避开路径
        for (int s = 0; s < 18; ++s) live_switch.ForceStep();
        live_switch.SimulateDirection(SnakeDir::Down);
        live_switch.ForceStep();
        live_switch.ForceStep();
        live_switch.SimulateDirection(SnakeDir::Left);
        live_switch.ForceStep();
        if (live_switch.IsGameOver() || live_switch.GetHeadPos().x < 30) {
            std::cerr << "[FAIL] Snake failed to advance into Large outer zone before live shrink!" << std::endl;
            std::exit(1);
        }
        gc.SetSnakeMapSize(SnakeMapSize::Small, true);
        live_switch.RefreshGameplayConfig();
        const auto& segs = live_switch.GetSnakeSegments();
        if (live_switch.GetActiveMapSize() != SnakeMapSize::Small || live_switch.GetGridW() != 28 ||
            live_switch.GetGridH() != 14 || segs.size() != 4 ||
            live_switch.GetFoodPos().x < 0 || live_switch.GetFoodPos().x >= 28 ||
            live_switch.GetFoodPos().y < 0 || live_switch.GetFoodPos().y >= 14) {
            std::cerr << "[FAIL] Snake RefreshGameplayConfig did not switch Large->Small safely!" << std::endl;
            std::exit(1);
        }
        for (size_t i = 0; i < segs.size(); ++i) {
            if (segs[i].x < 0 || segs[i].x >= 28 || segs[i].y < 0 || segs[i].y >= 14) {
                std::cerr << "[FAIL] Snake segment out of bounds after Large->Small switch!" << std::endl;
                std::exit(1);
            }
            for (size_t j = i + 1; j < segs.size(); ++j) {
                if (segs[i] == segs[j]) {
                    std::cerr << "[FAIL] Snake segments collapsed into duplicate cells on shrink!" << std::endl;
                    std::exit(1);
                }
            }
        }
        // 切换后继续推进一步，绝不能因重叠导致误判自撞死亡
        live_switch.ForceStep();
        if (live_switch.IsGameOver()) {
            std::cerr << "[FAIL] Snake suffered unfair self/wall collision right after Large->Small shrink!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Snake narrow clamp, tiny 24x20 bounds & live Large->Small rigid-shift verified" << std::endl;

    // 3. SnakeGame 自定义地图落盘至对应参数桶 + tuning.snake.map_size SQLite/Profile 持久化 + 旧库 default->medium 迁移
    {
        gc.ResetToDefaults(true);
        gc.SetSnakeMapSize(SnakeMapSize::Small, true);
        gc.ResetToDefaults(false);
        gc.LoadFromDatabase();
        if (gc.GetSnakeMapSize() != SnakeMapSize::Small) {
            std::cerr << "[FAIL] tuning.snake.map_size SQLite reload failed!" << std::endl;
            std::exit(1);
        }
        ProfileSnapshot prof_snap = db.ExportProfileSnapshot();
        if (prof_snap.profile_json.find("\"tuning.snake.map_size\":\"small\"") == std::string::npos) {
            std::cerr << "[FAIL] ExportProfileSnapshot missing tuning.snake.map_size! json="
                      << prof_snap.profile_json << std::endl;
            std::exit(1);
        }
        SnakeMapSize parsed = SnakeMapSize::Medium;
        if (!GameplayConfig::TryParseSnakeMapSize("s", parsed) || parsed != SnakeMapSize::Small ||
            !GameplayConfig::TryParseSnakeMapSize("large", parsed) || parsed != SnakeMapSize::Large ||
            GameplayConfig::TryParseSnakeMapSize("xxl", parsed)) {
            std::cerr << "[FAIL] TryParseSnakeMapSize strict parser failed!" << std::endl;
            std::exit(1);
        }

        // 验证 Snake 吃果后撞墙死亡，自动落盘至 (snake, small, high, 150) 桶
        GameplayOverride ov{true, SpeedTier::High, true, 1.5f, false, DinoMapSize::Medium, true, SnakeMapSize::Small};
        SnakeGame s_run;
        s_run.SetGameplayOverride(ov);
        s_run.Init(120, 80);
        GridPoint h = s_run.GetHeadPos();
        s_run.ForceSetFoodPos({h.x + 1, h.y});
        s_run.ForceStep(); // score = 100
        for (int step = 0; step < 40 && !s_run.IsGameOver(); ++step) {
            s_run.ForceStep();
        }
        if (!s_run.IsGameOver() || db.GetParamHighScore("snake", RunParamKey{"small", "high", 150}) < 100) {
            std::cerr << "[FAIL] SnakeGame did not persist score under active (small, high, 150) bucket!" << std::endl;
            std::exit(1);
        }

        // 验证旧版 v1.3.0/v1.4.0 数据库中 snake (map_size='default') 与已有 'medium' 冲突时 MAX 合并迁移全表覆盖
        db.Close();
        {
            sqlite3* raw = nullptr;
            if (sqlite3_open(db_file.c_str(), &raw) != SQLITE_OK || !raw) {
                std::cerr << "[FAIL] Raw sqlite open failed for snake migration test!" << std::endl;
                std::exit(1);
            }
            const char* seed_legacy = R"(
                INSERT OR REPLACE INTO personal_records
                    (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared)
                VALUES ('snake', 'medium', 'medium', 100, 1200, 12, 5, 0);
                INSERT OR REPLACE INTO personal_records
                    (game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared)
                VALUES ('snake', 'default', 'medium', 100, 2750, 9, 14, 0);
                INSERT OR REPLACE INTO weekly_records
                    (week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared)
                VALUES ('2026-W52', 'snake', 'medium', 'medium', 100, 900, 6, 3, 0);
                INSERT OR REPLACE INTO weekly_records
                    (week_id, game_id, map_size, speed_tier, accel_bps, high_score, play_count, total_coins, best_cleared)
                VALUES ('2026-W52', 'snake', 'default', 'medium', 100, 1850, 4, 6, 0);
                INSERT OR REPLACE INTO record_sync_queue
                    (game_id, map_size, speed_tier, accel_bps, week_id, synced, retry_count, last_error)
                VALUES ('snake', 'medium', 'medium', 100, '2026-W52', 1, 0, '');
                INSERT OR REPLACE INTO record_sync_queue
                    (game_id, map_size, speed_tier, accel_bps, week_id, synced, retry_count, last_error)
                VALUES ('snake', 'default', 'medium', 100, '2026-W52', 0, 0, '');
            )";
            sqlite3_exec(raw, seed_legacy, nullptr, nullptr, nullptr);
            sqlite3_close(raw);
        }
        if (!db.Open(db_file)) {
            std::cerr << "[FAIL] Reopen failed after injecting legacy snake default rows!" << std::endl;
            std::exit(1);
        }
        if (db.GetParamHighScore("snake", StandardParamKeyForGame("snake")) != 2750) {
            std::cerr << "[FAIL] Legacy snake map_size='default' did not MAX-merge to 'medium'! got="
                      << db.GetParamHighScore("snake", StandardParamKeyForGame("snake")) << std::endl;
            std::exit(1);
        }
        auto all_snake = db.GetPersonalRecords("snake");
        bool checked_personal_max = false;
        for (const auto& r : all_snake) {
            if (r.params.map_size == "default") {
                std::cerr << "[FAIL] Stale snake map_size='default' row remained in personal_records!" << std::endl;
                std::exit(1);
            }
            if (r.params == StandardParamKeyForGame("snake") &&
                r.high_score == 2750 && r.play_count == 12 && r.total_coins == 14) {
                checked_personal_max = true;
            }
        }
        auto wk_snake = db.GetWeeklyRecords("2026-W52", "snake");
        bool checked_weekly_max = false;
        for (const auto& r : wk_snake) {
            if (r.params.map_size == "default") {
                std::cerr << "[FAIL] Stale snake map_size='default' row remained in weekly_records!" << std::endl;
                std::exit(1);
            }
            if (r.params == StandardParamKeyForGame("snake") &&
                r.high_score == 1850 && r.play_count == 6 && r.total_coins == 6) {
                checked_weekly_max = true;
            }
        }
        auto pending_q = db.GetPendingParamSyncRecords();
        bool checked_queue_migrated = false;
        for (const auto& q : pending_q) {
            if (q.game_id == "snake" && q.params.map_size == "default") {
                std::cerr << "[FAIL] Stale snake map_size='default' row remained in record_sync_queue!" << std::endl;
                std::exit(1);
            }
            if (q.game_id == "snake" && q.params == StandardParamKeyForGame("snake")) {
                checked_queue_migrated = true;
            }
        }
        if (!checked_personal_max || !checked_weekly_max || !checked_queue_migrated) {
            std::cerr << "[FAIL] Snake default->medium conflict MAX merge incomplete! personal=" << checked_personal_max
                      << ", weekly=" << checked_weekly_max << ", queue=" << checked_queue_migrated << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] Snake map/profile persistence, custom-bucket SaveRunRecord & full 3-table default->medium MAX migration verified" << std::endl;

    // 4. SettingsOverlay RowSnakeMapSize 与 LeaderboardCenter Snake [M] 地图筛选联动验证
    {
        gc.ResetToDefaults(true);
        TerminalCanvas canvas(100, 56);
        SettingsOverlay settings;
        settings.Open();
        settings.SelectRow(SettingsOverlay::RowSnakeMapSize);
        settings.HandleInput(KeyCode::Right, canvas); // Medium -> Large
        if (gc.GetSnakeMapSize() != SnakeMapSize::Large || !settings.ConsumeTuningChanged()) {
            std::cerr << "[FAIL] SettingsOverlay RowSnakeMapSize right-step failed!" << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        std::string zh_h = settings.GetCurrentRowHint();
        I18n::Instance().SetPreference(LangPreference::En, false);
        std::string en_h = settings.GetCurrentRowHint();
        if (zh_h.empty() || en_h.empty()) {
            std::cerr << "[FAIL] SettingsOverlay RowSnakeMapSize bilingual hint missing!" << std::endl;
            std::exit(1);
        }
        settings.Render(canvas);
        settings.SelectRow(SettingsOverlay::RowResetTuning);
        settings.HandleInput(KeyCode::Enter, canvas);
        if (gc.GetSnakeMapSize() != SnakeMapSize::Medium) {
            std::cerr << "[FAIL] RowResetTuning did not restore SnakeMapSize to Medium!" << std::endl;
            std::exit(1);
        }
        settings.Close();

        LeaderboardCenter lb;
        lb.Open(LeaderboardTab::Snake);
        if (!IsStandardRankedConfig("snake", lb.GetGameFilter("snake"))) {
            std::cerr << "[FAIL] Snake leaderboard tab did not default to standard Medium map!" << std::endl;
            std::exit(1);
        }
        lb.HandleInput(KeyCode::KeyM); // medium -> small
        if (lb.GetGameFilter("snake").map_size != "small") {
            std::cerr << "[FAIL] Snake leaderboard tab [M] map filter failed!" << std::endl;
            std::exit(1);
        }
        lb.HandleInput(KeyCode::Key0); // reset to standard
        if (lb.GetGameFilter("snake").map_size != "medium") {
            std::cerr << "[FAIL] Snake leaderboard tab [0] reset failed!" << std::endl;
            std::exit(1);
        }
        lb.HandleInput(KeyCode::Key6); // MyData
        lb.HandleInput(KeyCode::Down); // dino -> snake
        lb.HandleInput(KeyCode::KeyM); // medium -> small
        if (lb.GetMyDataSnakeMap() != "small") {
            std::cerr << "[FAIL] MyData Snake [M] map filter failed! got=" << lb.GetMyDataSnakeMap() << std::endl;
            std::exit(1);
        }
        lb.Render(canvas);
        lb.Close();
    }
    std::cout << "[PASS] SettingsOverlay RowSnakeMapSize & LeaderboardCenter Snake [M] map filter verified" << std::endl;

    gc.ResetToDefaults(true);
    I18n::Instance().SetPreference(LangPreference::Auto, true);
    db.Close();
    CleanupSqliteTestFiles(db_file);
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL v1.4.1 Snake Fixed Arena Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// v1.5.0: 复古物资商店、钱包继承与同步、排位隔离及四合一主动道具全量自动化回归自测（9 项矩阵）
void RunV150ShopAndItemsSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.5.0] Running Retro Supply Shop & 4-in-1 Active Items Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    const std::string db_file = "test_v150_shop.db";
    const std::string db_file_b = "test_v150_shop_devB.db";
    const std::string db_file_iso = "test_v150_isolation.db";
    CleanupSqliteTestFiles(db_file);
    CleanupSqliteTestFiles(db_file_b);
    CleanupSqliteTestFiles(db_file_iso);

    LocalDatabase& db = LocalDatabase::Instance();
    ShopSystem& shop = ShopSystem::Instance();
    GameplayConfig& gc = GameplayConfig::Instance();
    KeyBindings& kb = KeyBindings::Instance();
    kb.ResetToDefaults(false);
    gc.ResetToDefaults(false);

    // 1. 老玩家钱包继承与独立性（历史累计金币自动转为初始可消费余额，消费不缩水生涯金币）
    db.Close();
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Failed to open " << db_file << std::endl;
        std::exit(1);
    }
    db.SaveRunRecord("dino", StandardParamKeyForGame("dino"), 600, 20, false);
    db.SaveRunRecord("snake", StandardParamKeyForGame("snake"), 900, 15, false);
    db.SaveRunRecord("tetris", StandardParamKeyForGame("tetris"), 1200, 10, false);
    db.SaveRunRecord("mario", StandardParamKeyForGame("mario"), 3000, 10, true);
    db.Close();

    // 模拟 v1.4.1 老库升级：移除 shop.* 与 profile_updated_at 后重新打开，验证自动继承 55 币且不提前标脏
    {
        sqlite3* raw = nullptr;
        if (sqlite3_open(db_file.c_str(), &raw) != SQLITE_OK || !raw) {
            std::cerr << "[FAIL] Raw sqlite open failed in v1.5.0 migration setup!" << std::endl;
            std::exit(1);
        }
        sqlite3_exec(raw, "DELETE FROM local_inventory WHERE item_key LIKE 'shop.%' OR item_key IN ('profile_updated_at','profile_dirty');",
                     nullptr, nullptr, nullptr);
        sqlite3_close(raw);
    }
    if (!db.Open(db_file)) {
        std::cerr << "[FAIL] Reopen failed after simulating v1.4.1 upgrade!" << std::endl;
        std::exit(1);
    }
    shop.LoadFromDatabase();
    if (shop.GetWalletCoins() != 55 || db.GetProfileUpdatedAt() != 0 || db.IsProfileDirty()) {
        std::cerr << "[FAIL] Legacy lifetime coin inheritance failed! wallet=" << shop.GetWalletCoins()
                  << ", ts=" << db.GetProfileUpdatedAt() << ", dirty=" << db.IsProfileDirty() << std::endl;
        std::exit(1);
    }

    ShopBuyResult buy_dino = shop.BuyItem(ShopItemId::DinoFlamethrower);
    int lifetime_plays = 0, lifetime_coins = 0;
    db.GetLifetimeSummary(lifetime_plays, lifetime_coins);
    if (buy_dino.status != ShopBuyStatus::Success || buy_dino.added_charges != 10 ||
        buy_dino.new_charges != 10 || buy_dino.remaining_coins != 40 ||
        shop.GetWalletCoins() != 40 || shop.GetCharges(ShopItemId::DinoFlamethrower) != 10 ||
        lifetime_coins != 55) {
        std::cerr << "[FAIL] Purchase or lifetime coin independence failed! wallet=" << shop.GetWalletCoins()
                  << ", charges=" << shop.GetCharges(ShopItemId::DinoFlamethrower)
                  << ", lifetime_coins=" << lifetime_coins << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] 1. Legacy lifetime coins inheritance (55c -> 40c after 15c buy) & lifetime independence verified" << std::endl;

    // 2. 交易边界保护（余额不足 + 超 99 上限均拒绝扣币）
    shop.BuyItem(ShopItemId::SnakeSlowdown); // 40 - 20 = 20
    shop.BuyItem(ShopItemId::MarioStar);     // 20 - 20 = 0
    ShopBuyResult poor_buy = shop.BuyItem(ShopItemId::TetrisRewind); // 25c > 0
    if (poor_buy.status != ShopBuyStatus::InsufficientCoins ||
        shop.GetWalletCoins() != 0 || shop.GetCharges(ShopItemId::TetrisRewind) != 0) {
        std::cerr << "[FAIL] InsufficientCoins guard failed!" << std::endl;
        std::exit(1);
    }

    shop.AddWalletCoins(400);
    for (int i = 0; i < 8; ++i) {
        if (shop.BuyItem(ShopItemId::DinoFlamethrower).status != ShopBuyStatus::Success) {
            std::cerr << "[FAIL] Expected Dino buy #" << (i + 2) << " to succeed!" << std::endl;
            std::exit(1);
        }
    }
    // 此时 Dino 已有 90 次，再买 +10 将超 99 上限，必须返回 AtMaxCapacity 且不扣币
    int wallet_at_90 = shop.GetWalletCoins();
    ShopBuyResult cap_buy = shop.BuyItem(ShopItemId::DinoFlamethrower);
    if (cap_buy.status != ShopBuyStatus::AtMaxCapacity ||
        shop.GetCharges(ShopItemId::DinoFlamethrower) != 90 ||
        shop.GetWalletCoins() != wallet_at_90) {
        std::cerr << "[FAIL] AtMaxCapacity (90+10 > 99) guard failed! status="
                  << static_cast<int>(cap_buy.status) << ", ch="
                  << shop.GetCharges(ShopItemId::DinoFlamethrower) << std::endl;
        std::exit(1);
    }
    // 明确 99 满额时亦返 AtMaxCapacity
    db.SetConfig("shop.item.mario_star", "99");
    shop.LoadFromDatabase();
    int wallet_at_99 = shop.GetWalletCoins();
    ShopBuyResult exact99_buy = shop.BuyItem(ShopItemId::MarioStar);
    if (exact99_buy.status != ShopBuyStatus::AtMaxCapacity || shop.GetWalletCoins() != wallet_at_99) {
        std::cerr << "[FAIL] Exact-99 AtMaxCapacity guard failed!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] 2. Shop boundary guards (InsufficientCoins & AtMaxCapacity 90+10/99 zero-deduct) verified" << std::endl;

    // 3. 跨设备 profile_json 云存档同步闭环
    shop.BuyItem(ShopItemId::TetrisRewind); // +5
    shop.SetItemModeEnabled(true, true);
    int devA_wallet = shop.GetWalletCoins();
    int devA_dino = shop.GetCharges(ShopItemId::DinoFlamethrower);
    int devA_snake = shop.GetCharges(ShopItemId::SnakeSlowdown);
    int devA_tetris = shop.GetCharges(ShopItemId::TetrisRewind);
    int devA_mario = shop.GetCharges(ShopItemId::MarioStar);
    db.MarkProfileDirty(1900000100LL);
    ProfileSnapshot snapA = db.ExportProfileSnapshot();
    if (snapA.profile_json.find("\"shop.wallet_coins\"") == std::string::npos ||
        snapA.profile_json.find("\"shop.items_enabled\":\"1\"") == std::string::npos ||
        snapA.profile_json.find("\"shop.item.dino_flamethrower\"") == std::string::npos ||
        snapA.profile_json.find("\"shop.item.snake_slowdown\"") == std::string::npos ||
        snapA.profile_json.find("\"shop.item.tetris_rewind\"") == std::string::npos ||
        snapA.profile_json.find("\"shop.item.mario_star\"") == std::string::npos ||
        snapA.profile_json.find("sync_code") != std::string::npos ||
        snapA.profile_json.find("device_id") != std::string::npos) {
        std::cerr << "[FAIL] ExportProfileSnapshot missing shop.* keys or leaked secrets! json="
                  << snapA.profile_json << std::endl;
        std::exit(1);
    }

    db.Close();
    if (!db.Open(db_file_b)) {
        std::cerr << "[FAIL] Failed to open Device B db!" << std::endl;
        std::exit(1);
    }
    shop.LoadFromDatabase();
    if (shop.GetWalletCoins() != 0 || shop.GetCharges(ShopItemId::DinoFlamethrower) != 0) {
        std::cerr << "[FAIL] Fresh Device B expected 0 coins/charges!" << std::endl;
        std::exit(1);
    }
    CloudArchivePayload cloud_arch;
    cloud_arch.public_id = "SHOP1500";
    cloud_arch.nickname = "ShopSyncTester";
    cloud_arch.profile_json = snapA.profile_json;
    cloud_arch.profile_updated_at = snapA.profile_updated_at;
    cloud_arch.week_id = GetCurrentUtc8WeekInfo().week_id;
    MergeResult mr = db.MergeCloudArchive(cloud_arch);
    shop.LoadFromDatabase();
    if (!mr.ok || !mr.preferences_updated ||
        shop.GetWalletCoins() != devA_wallet ||
        !shop.IsItemModeEnabled() ||
        shop.GetCharges(ShopItemId::DinoFlamethrower) != devA_dino ||
        shop.GetCharges(ShopItemId::SnakeSlowdown) != devA_snake ||
        shop.GetCharges(ShopItemId::TetrisRewind) != devA_tetris ||
        shop.GetCharges(ShopItemId::MarioStar) != devA_mario) {
        std::cerr << "[FAIL] Cross-device MergeCloudArchive failed to restore shop wallet & 4 items!" << std::endl;
        std::exit(1);
    }
    std::cout << "[PASS] 3. Cross-device profile_json shop sync round-trip verified (wallet=" << devA_wallet << ")" << std::endl;

    // 4. 排位隔离与每日挑战禁令（道具局零污染高分/周榜/同步队列/PB幽灵；未按E纯手打局照常冲榜；每日挑战禁道具）
    db.Close();
    if (!db.Open(db_file_iso)) {
        std::cerr << "[FAIL] Failed to open isolation db!" << std::endl;
        std::exit(1);
    }
    shop.LoadFromDatabase();
    shop.AddWalletCoins(200);
    shop.BuyItem(ShopItemId::DinoFlamethrower);
    shop.BuyItem(ShopItemId::SnakeSlowdown);
    shop.BuyItem(ShopItemId::TetrisRewind);
    shop.BuyItem(ShopItemId::MarioStar);
    std::string cur_week = GetCurrentUtc8WeekInfo().week_id;

    {
        DinoGame dino_ast;
        dino_ast.SetItemModeEnabled(true);
        dino_ast.Init(120, 54);
        dino_ast.ForceClearObstacles();
        for (int i = 0; i < 210; ++i) dino_ast.Update(0.05f); // score >= 100 -> coins >= 1
        if (!dino_ast.SimulateUseItem() || !dino_ast.IsAssistedRun()) {
            std::cerr << "[FAIL] Assisted Dino failed to activate flamethrower!" << std::endl;
            std::exit(1);
        }
        // 等喷火持续时间结束再撞障死亡
        for (int i = 0; i < 10; ++i) dino_ast.Update(0.05f);
        int wallet_before = shop.GetWalletCoins();
        int earned = dino_ast.GetReport().coins_earned;
        dino_ast.ForceSpawnObstacle(ObstacleType::CactusSingle, dino_ast.GetDinoX() + 3.0f);
        dino_ast.Update(0.016f);
        if (!dino_ast.IsGameOver() || earned < 1 ||
            shop.GetWalletCoins() != wallet_before + earned ||
            !db.GetPersonalRecords("dino").empty() ||
            !db.GetWeeklyRecords(cur_week, "dino").empty() ||
            db.GetPendingParamSyncCount() != 0 ||
            db.HasGhostReplay("pb", "dino")) {
            std::cerr << "[FAIL] Assisted Dino polluted ranked records/sync/PB or missed wallet credit! earned="
                      << earned << ", wallet=" << shop.GetWalletCoins() << " vs " << (wallet_before + earned)
                      << ", pending=" << db.GetPendingParamSyncCount() << std::endl;
            std::exit(1);
        }
    }

    // 开启携带开关但全程未发动道具 -> 判定为纯技巧局，照常入高分与钱包
    {
        DinoGame dino_pure;
        dino_pure.SetItemModeEnabled(true);
        dino_pure.Init(120, 54);
        dino_pure.ForceClearObstacles();
        for (int i = 0; i < 210; ++i) dino_pure.Update(0.05f);
        int wallet_before = shop.GetWalletCoins();
        int earned = dino_pure.GetReport().coins_earned;
        dino_pure.ForceSpawnObstacle(ObstacleType::CactusSingle, dino_pure.GetDinoX() + 3.0f);
        dino_pure.Update(0.016f);
        if (!dino_pure.IsGameOver() || dino_pure.IsAssistedRun() ||
            db.GetParamHighScore("dino", StandardParamKeyForGame("dino")) < 100 ||
            db.GetPendingParamSyncCount() <= 0 ||
            shop.GetWalletCoins() != wallet_before + earned) {
            std::cerr << "[FAIL] Pure run with supplies-ON (unused) failed to save ranked record or wallet!" << std::endl;
            std::exit(1);
        }
    }

    // 每日挑战强制禁止全部 4 款游戏道具激活
    {
        ChallengeConfig daily_cfg;
        daily_cfg.mode = RunMode::Daily;
        daily_cfg.seed_key = "2026-12-25";
        daily_cfg.seed_value = DeriveChallengeSeed("dino", daily_cfg.seed_key);
        daily_cfg.ghost_enabled = true;

        int c0 = shop.GetCharges(ShopItemId::DinoFlamethrower);
        int c1 = shop.GetCharges(ShopItemId::SnakeSlowdown);
        int c2 = shop.GetCharges(ShopItemId::TetrisRewind);
        int c3 = shop.GetCharges(ShopItemId::MarioStar);

        DinoGame dd; dd.ConfigureChallenge(daily_cfg); dd.SetItemModeEnabled(true); dd.Init(120, 54);
        SnakeGame ds; ds.ConfigureChallenge(daily_cfg); ds.SetItemModeEnabled(true); ds.Init(120, 80);
        TetrisGame dt; dt.ConfigureChallenge(daily_cfg); dt.SetItemModeEnabled(true); dt.Init(120, 80); dt.SimulateHardDrop();
        MarioGame dm; dm.ConfigureChallenge(daily_cfg); dm.SetItemModeEnabled(true); dm.Init(120, 80);

        if (dd.IsItemModeEnabled() || dd.SimulateUseItem() ||
            ds.IsItemModeEnabled() || ds.SimulateUseItem() ||
            dt.IsItemModeEnabled() || dt.SimulateUseItem() ||
            dm.IsItemModeEnabled() || dm.SimulateUseItem() ||
            shop.GetCharges(ShopItemId::DinoFlamethrower) != c0 ||
            shop.GetCharges(ShopItemId::SnakeSlowdown) != c1 ||
            shop.GetCharges(ShopItemId::TetrisRewind) != c2 ||
            shop.GetCharges(ShopItemId::MarioStar) != c3) {
            std::cerr << "[FAIL] Daily challenge failed to lock out active supply items!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 4. Assisted-run ranked isolation, unused-item pure run & Daily lockout verified" << std::endl;

    // 5. 小恐龙喷火器专项（40px/0.35s 焚毁 CactusTall + BirdLow、存活、扣1次、0.4s 冷却拦截）
    {
        DinoGame dino;
        dino.SetItemModeEnabled(true);
        dino.Init(120, 54);
        dino.ForceClearObstacles();
        dino.ForceSpawnObstacle(ObstacleType::CactusTall, dino.GetDinoX() + 25.0f);
        dino.ForceSpawnObstacle(ObstacleType::BirdLow, dino.GetDinoX() + 26.0f);

        int ch_before = shop.GetCharges(ShopItemId::DinoFlamethrower);
        if (!dino.SimulateUseItem() || !dino.IsFlameActive() ||
            shop.GetCharges(ShopItemId::DinoFlamethrower) != ch_before - 1) {
            std::cerr << "[FAIL] Dino flamethrower activation failed!" << std::endl;
            std::exit(1);
        }
        dino.Update(0.016f);
        if (!dino.GetObstacles().empty() || dino.IsGameOver() || !dino.IsAssistedRun()) {
            std::cerr << "[FAIL] Dino flamethrower failed to incinerate CactusTall + BirdLow! rem="
                      << dino.GetObstacles().size() << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_dino(120, 54);
        dino.Render(c_dino);
        // 0.4s 冷却期内再按必须被拦截且不扣次
        if (dino.SimulateUseItem() || shop.GetCharges(ShopItemId::DinoFlamethrower) != ch_before - 1) {
            std::cerr << "[FAIL] Dino flamethrower 0.4s cooldown guard failed!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 5. Dino Flamethrower (incinerate CactusTall+BirdLow, render & 0.4s CD guard) verified" << std::endl;

    // 6. 贪吃蛇减速卡数学曲线与局内 8s 衰减归位专项
    {
        auto approx = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
        float f0 = SnakeGame::ComputeSlowdownSpeedFactor(0.0f);
        float f20 = SnakeGame::ComputeSlowdownSpeedFactor(0.20f);
        float f60 = SnakeGame::ComputeSlowdownSpeedFactor(0.60f);
        float f100 = SnakeGame::ComputeSlowdownSpeedFactor(1.00f);
        if (!approx(f0, 0.50f) || !approx(f20, 0.50f) || !approx(f60, 0.75f) || !approx(f100, 1.00f)) {
            std::cerr << "[FAIL] Snake slowdown cosine curve mismatch! f0=" << f0
                      << ", f20=" << f20 << ", f60=" << f60 << ", f100=" << f100 << std::endl;
            std::exit(1);
        }
        float prev_f = f20;
        for (int k = 21; k <= 100; ++k) {
            float cur_f = SnakeGame::ComputeSlowdownSpeedFactor(static_cast<float>(k) / 100.0f);
            if (!(cur_f > prev_f)) {
                std::cerr << "[FAIL] Snake slowdown curve not strictly monotonic at u=" << (k / 100.0f) << std::endl;
                std::exit(1);
            }
            prev_f = cur_f;
        }

        SnakeGame snake;
        snake.SetItemModeEnabled(true);
        snake.Init(120, 80);
        snake.ForceSetFoodPos({0, 0}); // 远离中央巡航环路，避免吃果改变自然步频
        float base_iv = snake.GetStepInterval();
        int ch_before = shop.GetCharges(ShopItemId::SnakeSlowdown);

        if (!snake.SimulateUseItem() || !snake.IsSlowdownActive() ||
            shop.GetCharges(ShopItemId::SnakeSlowdown) != ch_before - 1 ||
            !approx(snake.GetEffectiveStepInterval(), 2.0f * base_iv)) {
            std::cerr << "[FAIL] Snake slowdown activation or 2x interval check failed!" << std::endl;
            std::exit(1);
        }
        // 激活期重按被拒不扣次
        if (snake.SimulateUseItem() || shop.GetCharges(ShopItemId::SnakeSlowdown) != ch_before - 1) {
            std::cerr << "[FAIL] Snake slowdown active-state duplicate trigger guard failed!" << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_snake(120, 80);
        snake.Render(c_snake);

        // 安全中央矩形绕行推进 8.05s，验证自然到期并严格恢复发动前步进间隔
        for (int step = 0; step < 161; ++step) {
            GridPoint h = snake.GetHeadPos();
            if (h.x >= 20 && h.y <= 9) snake.SimulateDirection(SnakeDir::Down);
            else if (h.x >= 20 && h.y >= 13) snake.SimulateDirection(SnakeDir::Left);
            else if (h.x <= 12 && h.y >= 13) snake.SimulateDirection(SnakeDir::Up);
            else if (h.x <= 12 && h.y <= 9) snake.SimulateDirection(SnakeDir::Right);
            snake.Update(0.05f);
        }
        if (snake.IsGameOver() || snake.IsSlowdownActive() ||
            !approx(snake.GetEffectiveStepInterval(), base_iv)) {
            std::cerr << "[FAIL] Snake slowdown failed to expire cleanly after 8.05s! over=" << snake.IsGameOver()
                      << ", active=" << snake.IsSlowdownActive()
                      << ", eff=" << snake.GetEffectiveStepInterval() << " vs " << base_iv << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 6. Snake Slowdown Card (plateau+half-cosine curve, 2x interval, 8.05s recovery) verified" << std::endl;

    // 7. 俄罗斯方块时间倒流专项（0块拒用、4块回溯至第2块含消行防刷分、Game Over 不可复活）
    {
        TetrisGame tetris;
        tetris.SetItemModeEnabled(true);
        tetris.Init(120, 80);

        int ch_before = shop.GetCharges(ShopItemId::TetrisRewind);
        // 0 块落定时不可发动，不扣次
        if (tetris.GetRewindHistorySize() != 1 || tetris.SimulateUseItem() ||
            shop.GetCharges(ShopItemId::TetrisRewind) != ch_before) {
            std::cerr << "[FAIL] Tetris 0-locked rewind guard failed!" << std::endl;
            std::exit(1);
        }

        // 硬降第 1 块 -> 第 2 块出生，抓拍第 2 块起点基准状态
        tetris.SimulateHardDrop();
        const TetrominoType snap_piece = tetris.GetCurrentPieceType();
        const int snap_score = tetris.GetScore();
        const int snap_lines = tetris.GetLinesCleared();
        const int snap_coins = tetris.GetCoins();
        const std::deque<TetrominoType> snap_next = tetris.GetNextQueue();
        std::vector<std::vector<TetrominoType>> snap_grid(
            TetrisGame::kBoardHeight, std::vector<TetrominoType>(TetrisGame::kBoardWidth, TetrominoType::None));
        for (int y = 0; y < TetrisGame::kBoardHeight; ++y) {
            for (int x = 0; x < TetrisGame::kBoardWidth; ++x) {
                snap_grid[y][x] = tetris.GetCell(x, y);
            }
        }

        // 硬降第 2、3 块（左右错开避免顶封）
        tetris.SimulateMove(-3);
        tetris.SimulateHardDrop();
        tetris.SimulateMove(3);
        tetris.SimulateHardDrop();

        // 第 4 块落地前在其落点底行铺满其余空位，使其触发真实消行得分与金币奖励
        int gy4 = tetris.GetGhostY();
        int px4 = tetris.GetCurrentX();
        int rot4 = tetris.GetCurrentRotation();
        TetrominoType t4 = tetris.GetCurrentPieceType();
        const auto& blks4 = TetrominoData::GetBlocks(t4, rot4);
        int target_row = gy4 + blks4[0].y;
        for (const auto& b : blks4) {
            if (gy4 + b.y > target_row) target_row = gy4 + b.y;
        }
        target_row = std::clamp(target_row, 0, TetrisGame::kBoardHeight - 1);
        for (int x = 0; x < TetrisGame::kBoardWidth; ++x) {
            bool covered_by_p4 = false;
            for (const auto& b : blks4) {
                if (px4 + b.x == x && gy4 + b.y == target_row) {
                    covered_by_p4 = true;
                    break;
                }
            }
            if (!covered_by_p4 && tetris.GetCell(x, target_row) == TetrominoType::None) {
                tetris.ForceSetCell(x, target_row, TetrominoType::I);
            }
        }
        tetris.SimulateHardDrop();
        for (int i = 0; i < 6; ++i) tetris.Update(0.04f); // 完成 0.16s 消行动画并生成第 5 块

        if (tetris.GetLinesCleared() <= snap_lines || tetris.GetCoins() <= snap_coins ||
            tetris.GetScore() <= snap_score || tetris.GetRewindHistorySize() != 4) {
            std::cerr << "[FAIL] Tetris 4th piece line-clear setup failed! lines=" << tetris.GetLinesCleared()
                      << ", coins=" << tetris.GetCoins() << ", hist=" << tetris.GetRewindHistorySize() << std::endl;
            std::exit(1);
        }

        // 发动时间倒流 -> 必须 100% 精确回到第 2 块起点（撤销 #2/#3/#4 及消行分/金币/队列）
        if (!tetris.SimulateUseItem() || !tetris.IsAssistedRun() ||
            shop.GetCharges(ShopItemId::TetrisRewind) != ch_before - 1 ||
            tetris.GetRewindFxTimer() <= 0.0f ||
            tetris.GetCurrentPieceType() != snap_piece ||
            tetris.GetScore() != snap_score ||
            tetris.GetLinesCleared() != snap_lines ||
            tetris.GetCoins() != snap_coins ||
            tetris.GetNextQueue() != snap_next) {
            std::cerr << "[FAIL] Tetris Time Rewind failed exact state rollback! score="
                      << tetris.GetScore() << " vs " << snap_score
                      << ", lines=" << tetris.GetLinesCleared() << " vs " << snap_lines
                      << ", coins=" << tetris.GetCoins() << " vs " << snap_coins << std::endl;
            std::exit(1);
        }
        for (int y = 0; y < TetrisGame::kBoardHeight; ++y) {
            for (int x = 0; x < TetrisGame::kBoardWidth; ++x) {
                if (tetris.GetCell(x, y) != snap_grid[y][x]) {
                    std::cerr << "[FAIL] Tetris grid cell mismatch after rewind at (" << x << "," << y << ")!" << std::endl;
                    std::exit(1);
                }
            }
        }
        TerminalCanvas c_tet(120, 80);
        tetris.Render(c_tet);

        // 连续空按不得在同一快照上二次扣费
        if (tetris.SimulateUseItem() || shop.GetCharges(ShopItemId::TetrisRewind) != ch_before - 1) {
            std::cerr << "[FAIL] Tetris duplicate rewind on same snapshot was not blocked!" << std::endl;
            std::exit(1);
        }

        // 封顶 Game Over 后严禁倒流复活
        for (int i = 0; i < 40 && !tetris.IsGameOver(); ++i) {
            tetris.SimulateHardDrop();
            for (int u = 0; u < 6; ++u) tetris.Update(0.04f);
        }
        if (!tetris.IsGameOver() || tetris.SimulateUseItem() || !tetris.IsGameOver()) {
            std::cerr << "[FAIL] Tetris Game Over revive lockout failed!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 7. Tetris Time Rewind (0-guard, 3-piece exact anti-farm rollback & GameOver lock) verified" << std::endl;

    // 8. 像素马里奥无敌星专项（横向撞飞板栗仔 +200、防重触、6s 结束、掉深坑仍致命）
    {
        MarioGame mario;
        mario.SetItemModeEnabled(true);
        mario.Init(120, 80);
        mario.ForceClearEntities();
        mario.ForceAddGoomba(mario.GetMarioX() + 4.0f, mario.GetMarioY() + 3.0f, -15.0f);

        int score0 = mario.GetScore();
        int ch_before = shop.GetCharges(ShopItemId::MarioStar);
        if (!mario.SimulateUseItem() || !mario.IsStarActive() ||
            shop.GetCharges(ShopItemId::MarioStar) != ch_before - 1) {
            std::cerr << "[FAIL] Mario Super Star activation failed!" << std::endl;
            std::exit(1);
        }
        // 激活期重按不扣次
        if (mario.SimulateUseItem() || shop.GetCharges(ShopItemId::MarioStar) != ch_before - 1) {
            std::cerr << "[FAIL] Mario Super Star active-state duplicate guard failed!" << std::endl;
            std::exit(1);
        }
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::Normal ||
            mario.GetGoombas().empty() || mario.GetGoombas()[0].is_alive ||
            mario.GetScore() != score0 + 200) {
            std::cerr << "[FAIL] Mario Super Star failed to blast Goomba safely for +200! state="
                      << static_cast<int>(mario.GetMarioState()) << ", score=" << mario.GetScore() << std::endl;
            std::exit(1);
        }

        TerminalCanvas c_mario(120, 80);
        mario.Render(c_mario); // 彩虹无敌帧
        for (int i = 0; i < 100; ++i) mario.Update(0.05f); // 推进 5.0s -> 进入最后 1.5s 预警闪动
        mario.Render(c_mario);
        for (int i = 0; i < 24; ++i) mario.Update(0.05f);  // 总计 > 6.1s
        if (mario.IsStarActive()) {
            std::cerr << "[FAIL] Mario Super Star did not expire after 6.1s! rem=" << mario.GetStarTimer() << std::endl;
            std::exit(1);
        }

        // 无敌期内掉深坑仍必须致命
        if (!mario.SimulateUseItem() || !mario.IsStarActive()) {
            std::cerr << "[FAIL] Second Mario Super Star activation failed!" << std::endl;
            std::exit(1);
        }
        mario.ForceSetPosition(mario.GetMarioX(), static_cast<float>(mario.GetLevelMap().GetHeightPixels()) + 20.0f);
        mario.Update(0.016f);
        if (mario.GetMarioState() != MarioState::Dead) {
            std::cerr << "[FAIL] Mario Super Star incorrectly immunized pit fall death!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 8. Mario Super Star (Goomba blast +200, rainbow/warn render, 6.1s expiry & pit fatal) verified" << std::endl;

    // 9. 商店 UI、大厅 [I]/[D] 互斥与多视口 x 7 主题全量渲染验证
    {
        shop.SetItemModeEnabled(false, true);
        AsciiLobby lobby;
        lobby.Init(120, 80);
        lobby.HandleInput(KeyCode::KeyI);
        if (!shop.IsItemModeEnabled() || lobby.IsDailyMode()) {
            std::cerr << "[FAIL] Lobby [I] did not enable Supplies!" << std::endl;
            std::exit(1);
        }
        lobby.HandleInput(KeyCode::KeyD);
        if (!lobby.IsDailyMode() || shop.IsItemModeEnabled()) {
            std::cerr << "[FAIL] Lobby [D] did not mutually disable Supplies!" << std::endl;
            std::exit(1);
        }
        lobby.HandleInput(KeyCode::KeyI);
        if (!shop.IsItemModeEnabled() || lobby.IsDailyMode()) {
            std::cerr << "[FAIL] Lobby [I] did not mutually disable Daily Mode!" << std::endl;
            std::exit(1);
        }
        TerminalCanvas c_lob_wide(120, 80);
        lobby.Render(c_lob_wide);
        TerminalCanvas c_lob_narrow(54, 24);
        lobby.OnResize(54, 24);
        lobby.Render(c_lob_narrow);

        shop.AddWalletCoins(100);
        int snake_ch0 = shop.GetCharges(ShopItemId::SnakeSlowdown);
        ShopOverlay overlay;
        overlay.Open("snake");
        if (!overlay.IsOpen() || overlay.GetSelectedIndex() != static_cast<int>(ShopItemId::SnakeSlowdown)) {
            std::cerr << "[FAIL] ShopOverlay focus_game_id='snake' auto-select failed!" << std::endl;
            std::exit(1);
        }
        overlay.HandleInput(KeyCode::Enter); // 购买一份减速卡 (+10)
        if (overlay.GetCachedCharges(ShopItemId::SnakeSlowdown) != snake_ch0 + 10) {
            std::cerr << "[FAIL] ShopOverlay Enter purchase did not update cache!" << std::endl;
            std::exit(1);
        }
        bool prev_eq = overlay.IsCachedItemModeEnabled();
        overlay.HandleInput(KeyCode::KeyI);
        if (overlay.IsCachedItemModeEnabled() == prev_eq) {
            std::cerr << "[FAIL] ShopOverlay [I] toggle did not update cache!" << std::endl;
            std::exit(1);
        }

        const int viewports[3][2] = {{120, 80}, {80, 44}, {54, 24}};
        const PaletteTheme themes[7] = {
            PaletteTheme::Midnight, PaletteTheme::Warm, PaletteTheme::Paper,
            PaletteTheme::NES, PaletteTheme::Matrix, PaletteTheme::GameBoy,
            PaletteTheme::Amber
        };
        for (int v = 0; v < 3; ++v) {
            TerminalCanvas vc(viewports[v][0], viewports[v][1]);
            for (PaletteTheme t : themes) {
                vc.SetPalette(t);
                I18n::Instance().SetPreference(LangPreference::En, false);
                overlay.Render(vc);
                I18n::Instance().SetPreference(LangPreference::Zh, false);
                overlay.Render(vc);
            }
        }
        overlay.HandleInput(KeyCode::Escape);
        if (overlay.IsOpen() || !overlay.ConsumeChangedOnClose()) {
            std::cerr << "[FAIL] ShopOverlay Escape close or ConsumeChangedOnClose failed!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 9. ShopOverlay (3 viewports x 7 themes x EN/ZH), Lobby [I]/[D] mutual exclusion verified" << std::endl;

    I18n::Instance().SetPreference(LangPreference::Auto, false);
    kb.ResetToDefaults(false);
    gc.ResetToDefaults(false);
    shop.ResetMemoryDefaults();
    db.Close();
    CleanupSqliteTestFiles(db_file);
    CleanupSqliteTestFiles(db_file_b);
    CleanupSqliteTestFiles(db_file_iso);
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL v1.5.0 Retro Supply Shop & 4-in-1 Active Items Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// v1.5.1: 加速曲线重构、排位公平双保险与计时/视觉精修全量自动化回归自测（7 项矩阵）
void RunV151SpeedAndFairnessSelfTest() {
    std::cout << "========================================" << std::endl;
    std::cout << "[v1.5.1] Running Speed Curves, Ranked Fairness & Timing Self-Test..." << std::endl;
    std::cout << "========================================" << std::endl;

    const std::string db_fair = "test_v151_fairness.db";
    const std::string db_queue = "test_v151_queue.db";
    CleanupSqliteTestFiles(db_fair);
    CleanupSqliteTestFiles(db_queue);

    LocalDatabase& db = LocalDatabase::Instance();
    GameplayConfig& gc = GameplayConfig::Instance();
    ShopSystem& shop = ShopSystem::Instance();

    if (!db.Open(db_fair)) {
        std::cerr << "[FAIL] Failed to open test_v151_fairness.db!" << std::endl;
        std::exit(1);
    }
    gc.ResetToDefaults(true);
    shop.LoadFromDatabase();

    // 1. 俄罗斯方块等比连续曲线验证 + 时间倒流重力精确回退
    {
        float t0 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 0, 1.0f);
        float t5 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 5, 1.0f);
        float t10 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 10, 1.0f);
        float t50 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 50, 1.0f);
        float t90 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 90, 1.0f);
        float t100 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 100, 1.0f);
        float t110 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 110, 1.0f);
        float t159 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 159, 1.0f);
        float t160 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 160, 1.0f);

        if (std::abs(t0 - 0.800f) > 1e-5f ||
            !(t0 > t5 && t5 > t10 && t10 > t50 && t50 > t100 && t100 > t159 && t159 > t160) ||
            std::abs(t10 - 0.680f) > 0.001f ||
            std::abs(t50 - 0.35496f) > 0.002f ||
            std::abs(t100 - 0.15750f) > 0.002f ||
            std::abs(t160 - 0.060f) > 1e-5f) {
            std::cerr << "[FAIL] Tetris Medium exponential curve mismatch! t0=" << t0
                      << " t5=" << t5 << " t10=" << t10 << " t50=" << t50
                      << " t100=" << t100 << " t159=" << t159 << " t160=" << t160 << std::endl;
            std::exit(1);
        }

        // 相邻 10 行相对提速比严格恒定在 +17.65% ± 0.5%
        float boost_90_100 = (t90 / t100) - 1.0f;
        float boost_100_110 = (t100 / t110) - 1.0f;
        if (std::abs(boost_90_100 - 0.17647f) > 0.005f ||
            std::abs(boost_100_110 - 0.17647f) > 0.005f) {
            std::cerr << "[FAIL] Tetris 10-line relative boost not constant +17.65%! r1="
                      << boost_90_100 << " r2=" << boost_100_110 << std::endl;
            std::exit(1);
        }

        // Low (148 行封顶 100ms) 与 High (149 行封顶 45ms) 封顶行数校验
        float low147 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Low, 147, 1.0f);
        float low148 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Low, 148, 1.0f);
        float hi148 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::High, 148, 1.0f);
        float hi149 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::High, 149, 1.0f);
        if (low147 <= 0.100f || std::abs(low148 - 0.100f) > 1e-5f ||
            hi148 <= 0.045f || std::abs(hi149 - 0.045f) > 1e-5f) {
            std::cerr << "[FAIL] Tetris Low/High cap line mismatch! low147=" << low147
                      << " low148=" << low148 << " hi148=" << hi148 << " hi149=" << hi149 << std::endl;
            std::exit(1);
        }

        // ExtraHigh 40 行远未封顶 (~146ms)，128 行到达 35ms 封顶
        float eh40 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::ExtraHigh, 40, 1.0f);
        float eh127 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::ExtraHigh, 127, 1.0f);
        float eh128 = GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::ExtraHigh, 128, 1.0f);
        if (std::abs(eh40 - 0.14616f) > 0.002f || eh127 <= 0.035f || std::abs(eh128 - 0.035f) > 1e-5f) {
            std::cerr << "[FAIL] Tetris ExtraHigh curve mismatch! eh40=" << eh40
                      << " eh127=" << eh127 << " eh128=" << eh128 << std::endl;
            std::exit(1);
        }

        // α=0.0 全程锁死初始间隔
        if (std::abs(GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 0, 0.0f) - 0.800f) > 1e-5f ||
            std::abs(GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::Medium, 150, 0.0f) - 0.800f) > 1e-5f) {
            std::cerr << "[FAIL] Tetris alpha=0.0 failed to stay flat!" << std::endl;
            std::exit(1);
        }

        // 时间倒流回退消行后，重力间隔同步精确回退
        shop.AddWalletCoins(100);
        shop.BuyItem(ShopItemId::TetrisRewind);
        TetrisGame t_rw;
        t_rw.SetItemModeEnabled(true);
        t_rw.Init(120, 80);
        float before_clear = t_rw.GetGravityInterval();
        for (int r = 16; r < 20; ++r) {
            for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                t_rw.ForceSetCell(c, r, TetrominoType::I);
            }
        }
        t_rw.ForceClearFullLines();
        float after_clear = t_rw.GetGravityInterval();
        if (t_rw.GetLinesCleared() != 4 || !(after_clear < before_clear - 0.03f)) {
            std::cerr << "[FAIL] Tetris 4-line clear did not accelerate smoothly!" << std::endl;
            std::exit(1);
        }
        if (!t_rw.SimulateUseItem() || t_rw.GetLinesCleared() != 0 ||
            std::abs(t_rw.GetGravityInterval() - before_clear) > 1e-4f) {
            std::cerr << "[FAIL] Tetris rewind did not roll back gravity interval! lines="
                      << t_rw.GetLinesCleared() << " dt=" << t_rw.GetGravityInterval()
                      << " expected=" << before_clear << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 1. Tetris exponential continuous curve (all tiers, +17.65%/10L, alpha=0 & rewind rollback) verified" << std::endl;

    // 2. 贪吃蛇等比平滑曲线验证 + 减速卡兼容性
    {
        const SpeedTier tiers[4] = {SpeedTier::Low, SpeedTier::Medium, SpeedTier::High, SpeedTier::ExtraHigh};
        const int expected_cap_foods[4] = {28, 30, 28, 23};
        for (int ti = 0; ti < 4; ++ti) {
            SnakeSpeedParams p = GameplayConfig::GetSnakeSpeedParams(tiers[ti]);
            float prev = GameplayConfig::ComputeSnakeStepInterval(tiers[ti], 0, 1.0f);
            if (std::abs(prev - p.base_interval) > 1e-5f) {
                std::cerr << "[FAIL] Snake tier start mismatch!" << std::endl;
                std::exit(1);
            }
            int cap_at = -1;
            for (int n = 1; n <= 40; ++n) {
                float cur = GameplayConfig::ComputeSnakeStepInterval(tiers[ti], n, 1.0f);
                if (cur > prev + 1e-6f) {
                    std::cerr << "[FAIL] Snake curve non-monotonic!" << std::endl;
                    std::exit(1);
                }
                if (cap_at < 0 && std::abs(cur - p.min_interval) < 1e-5f) {
                    cap_at = n;
                }
                prev = cur;
            }
            if (cap_at != expected_cap_foods[ti] || cap_at < 23 || cap_at > 30) {
                std::cerr << "[FAIL] Snake tier " << ti << " capped at " << cap_at
                          << ", expected " << expected_cap_foods[ti] << std::endl;
                std::exit(1);
            }
        }

        // ExtraHigh 吃 11 颗仍未封顶 (~37.84ms > 28ms)
        float eh11 = GameplayConfig::ComputeSnakeStepInterval(SpeedTier::ExtraHigh, 11, 1.0f);
        if (std::abs(eh11 - 0.03784f) > 0.001f || eh11 <= 0.028f) {
            std::cerr << "[FAIL] Snake ExtraHigh @ 11 foods mismatch: " << eh11 << std::endl;
            std::exit(1);
        }

        // α=0.0 吃苹果全程匀速
        gc.SetSpeedTier("snake", SpeedTier::Low, true);
        gc.SetAccelAlpha("snake", 0.0f, true);
        SnakeGame flat_snake;
        flat_snake.Init(120, 80);
        for (int i = 0; i < 3; ++i) {
            GridPoint h = flat_snake.GetHeadPos();
            flat_snake.ForceSetFoodPos({h.x + 1, h.y});
            flat_snake.ForceStep();
        }
        if (std::abs(flat_snake.GetStepInterval() - 0.130f) > 1e-5f) {
            std::cerr << "[FAIL] Snake alpha=0.0 did not remain flat 130ms! got="
                      << flat_snake.GetStepInterval() << std::endl;
            std::exit(1);
        }

        // 减速卡 8s 半余弦恢复曲线与新步进间隔兼容
        gc.ResetToDefaults(true);
        shop.AddWalletCoins(100);
        shop.BuyItem(ShopItemId::SnakeSlowdown);
        SnakeGame slow_snake;
        slow_snake.SetItemModeEnabled(true);
        slow_snake.Init(120, 80);
        for (int i = 0; i < 5; ++i) {
            GridPoint h = slow_snake.GetHeadPos();
            slow_snake.ForceSetFoodPos({h.x + 1, h.y});
            slow_snake.ForceStep();
        }
        float base_5 = slow_snake.GetStepInterval();
        float exp_5 = GameplayConfig::ComputeSnakeStepInterval(SpeedTier::Medium, 5, 1.0f);
        if (std::abs(base_5 - exp_5) > 1e-4f || !slow_snake.SimulateUseItem()) {
            std::cerr << "[FAIL] Snake slowdown compat setup failed!" << std::endl;
            std::exit(1);
        }
        float slowed_0 = slow_snake.GetEffectiveStepInterval();
        if (std::abs(slowed_0 - base_5 / 0.50f) > 0.002f) {
            std::cerr << "[FAIL] Snake slowdown initial factor mismatch! got=" << slowed_0
                      << " expected=" << (base_5 / 0.50f) << std::endl;
            std::exit(1);
        }
        // 推进至 8.05s（期间保持远离墙体：转弯绕圈无需关心，只验证有效步进在半程和结束时恢复）
        float factor_mid = SnakeGame::ComputeSlowdownSpeedFactor(0.60f);
        if (!(factor_mid > 0.50f && factor_mid < 1.0f)) {
            std::cerr << "[FAIL] Snake slowdown half-cosine midpoint out of range!" << std::endl;
            std::exit(1);
        }
        slow_snake.ForceSetFoodPos({0, 0});
        // 沿中央宽阔矩形（x∈[10,24], y∈[9,14], 周长 38 >> 蛇长 9）按阶段单次转向巡航 8.1s，免疫咬尾与重复入队
        int leg = 0; // 0:Right->24, 1:Down->14, 2:Left->10, 3:Up->9
        for (int f = 0; f < 162; ++f) {
            GridPoint h = slow_snake.GetHeadPos();
            if (leg == 0 && h.x >= 24)      { slow_snake.SimulateDirection(SnakeDir::Down);  leg = 1; }
            else if (leg == 1 && h.y >= 14) { slow_snake.SimulateDirection(SnakeDir::Left);  leg = 2; }
            else if (leg == 2 && h.x <= 10) { slow_snake.SimulateDirection(SnakeDir::Up);    leg = 3; }
            else if (leg == 3 && h.y <= 9)  { slow_snake.SimulateDirection(SnakeDir::Right); leg = 0; }
            slow_snake.Update(0.05f);
            if (slow_snake.IsGameOver()) break;
        }
        if (slow_snake.IsGameOver() || slow_snake.IsSlowdownActive() ||
            std::abs(slow_snake.GetEffectiveStepInterval() - base_5) > 1e-4f) {
            std::cerr << "[FAIL] Snake slowdown did not cleanly recover to new curve interval!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 2. Snake exponential curve (23-30 food caps, ExtraHigh@11, alpha=0 & slowdown compat) verified" << std::endl;

    // 3. 排位公平双保险 · 内核硬防线（Dino / Snake / Tetris 三游戏全覆盖）
    {
        db.Close();
        CleanupSqliteTestFiles(db_fair);
        if (!db.Open(db_fair)) {
            std::cerr << "[FAIL] Failed to reopen clean fairness db!" << std::endl;
            std::exit(1);
        }
        shop.LoadFromDatabase();
        const std::string cur_week = GetCurrentUtc8WeekInfo().week_id;
        TerminalCanvas modal_canvas(120, 60);

        // 3a. Dino: Low + α=0.0 开局刷高分与金币 -> 局中 RefreshGameplayConfig 切标准挡 -> 结算严格隔离
        gc.SetSpeedTier("dino", SpeedTier::Low, true);
        gc.SetAccelAlpha("dino", 0.0f, true);
        gc.SetDinoMapSize(DinoMapSize::Large, true);
        DinoGame dino_cheat;
        dino_cheat.Init(160, 64);
        dino_cheat.ForceClearObstacles();
        for (int i = 0; i < 210; ++i) dino_cheat.Update(0.05f); // score >= 100, coins >= 1
        gc.SetSpeedTier("dino", SpeedTier::Medium, true);
        gc.SetAccelAlpha("dino", 1.0f, true);
        gc.SetDinoMapSize(DinoMapSize::Medium, true);
        dino_cheat.RefreshGameplayConfig();
        if (!dino_cheat.IsTuningMutatedInRun() || dino_cheat.GetActiveSpeedTier() != SpeedTier::Medium) {
            std::cerr << "[FAIL] Dino kernel RefreshGameplayConfig failed to mark tuning_mutated_in_run_!" << std::endl;
            std::exit(1);
        }
        int wallet_before = shop.GetWalletCoins();
        int earned = dino_cheat.GetCoins();
        dino_cheat.ForceSpawnObstacle(ObstacleType::CactusSingle, dino_cheat.GetDinoX() + 3.0f);
        dino_cheat.Update(0.016f);
        if (!dino_cheat.IsGameOver() || earned < 1 ||
            shop.GetWalletCoins() != wallet_before + earned ||
            !db.GetPersonalRecords("dino").empty() ||
            !db.GetWeeklyRecords(cur_week, "dino").empty() ||
            db.GetPendingParamSyncCount() != 0 ||
            db.HasGhostReplay("pb", "dino")) {
            std::cerr << "[FAIL] Dino mid-run tuning mutation polluted rankings/sync/PB or missed coins!" << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        dino_cheat.Render(modal_canvas);
        I18n::Instance().SetPreference(LangPreference::En, false);
        dino_cheat.Render(modal_canvas);

        // 3b. Snake: Low + α=0.0 开局吃普通苹果+金苹果 -> 局中切标准挡 -> 撞墙结算严格隔离
        gc.SetSpeedTier("snake", SpeedTier::Low, true);
        gc.SetAccelAlpha("snake", 0.0f, true);
        gc.SetSnakeMapSize(SnakeMapSize::Large, true);
        SnakeGame snake_cheat;
        snake_cheat.Init(120, 80);
        GridPoint sh = snake_cheat.GetHeadPos();
        snake_cheat.ForceSetFoodPos({sh.x + 1, sh.y});
        snake_cheat.ForceStep();
        sh = snake_cheat.GetHeadPos();
        snake_cheat.ForceSpawnGoldenAppleAt({sh.x + 1, sh.y});
        snake_cheat.ForceStep(); // coins == 1, score == 450
        gc.SetSpeedTier("snake", SpeedTier::Medium, true);
        gc.SetAccelAlpha("snake", 1.0f, true);
        gc.SetSnakeMapSize(SnakeMapSize::Medium, true);
        snake_cheat.RefreshGameplayConfig();
        if (!snake_cheat.IsTuningMutatedInRun() || snake_cheat.GetActiveSpeedTier() != SpeedTier::Medium) {
            std::cerr << "[FAIL] Snake kernel RefreshGameplayConfig failed to mark tuning_mutated_in_run_!" << std::endl;
            std::exit(1);
        }
        wallet_before = shop.GetWalletCoins();
        earned = snake_cheat.GetReport().coins_earned;
        snake_cheat.ForceSetFoodPos({0, 0});
        for (int s = 0; s < 60 && !snake_cheat.IsGameOver(); ++s) snake_cheat.ForceStep();
        if (!snake_cheat.IsGameOver() || earned != 1 ||
            shop.GetWalletCoins() != wallet_before + earned ||
            !db.GetPersonalRecords("snake").empty() ||
            !db.GetWeeklyRecords(cur_week, "snake").empty() ||
            db.GetPendingParamSyncCount() != 0 ||
            db.HasGhostReplay("pb", "snake")) {
            std::cerr << "[FAIL] Snake mid-run tuning mutation polluted rankings/sync/PB or missed coins!" << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        snake_cheat.Render(modal_canvas);
        I18n::Instance().SetPreference(LangPreference::En, false);
        snake_cheat.Render(modal_canvas);

        // 3c. Tetris: Low + α=0.0 消 4 行赚分与金币 -> 局中切标准挡 -> 恢复 db_high_score_ 且死亡严格隔离
        gc.SetSpeedTier("tetris", SpeedTier::Low, true);
        gc.SetAccelAlpha("tetris", 0.0f, true);
        TetrisGame tetris_cheat;
        tetris_cheat.Init(120, 80);
        for (int r = 16; r < 20; ++r) {
            for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                tetris_cheat.ForceSetCell(c, r, TetrominoType::I);
            }
        }
        tetris_cheat.ForceClearFullLines(); // score=800, coins=6
        gc.SetSpeedTier("tetris", SpeedTier::Medium, true);
        gc.SetAccelAlpha("tetris", 1.0f, true);
        tetris_cheat.RefreshGameplayConfig();
        if (!tetris_cheat.IsTuningMutatedInRun() ||
            tetris_cheat.GetReport().high_score != 0 ||
            tetris_cheat.GetReport().is_new_record) {
            std::cerr << "[FAIL] Tetris mid-run tuning mutation did not mark or restore db_high_score_!" << std::endl;
            std::exit(1);
        }
        wallet_before = shop.GetWalletCoins();
        earned = tetris_cheat.GetCoins();
        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                tetris_cheat.ForceSetCell(c, r, TetrominoType::O);
            }
        }
        tetris_cheat.ForceSpawn(TetrominoType::O);
        if (!tetris_cheat.IsGameOver() || earned < 4 ||
            shop.GetWalletCoins() != wallet_before + earned ||
            !db.GetPersonalRecords("tetris").empty() ||
            !db.GetWeeklyRecords(cur_week, "tetris").empty() ||
            db.GetPendingParamSyncCount() != 0 ||
            db.HasGhostReplay("pb", "tetris")) {
            std::cerr << "[FAIL] Tetris mid-run tuning mutation polluted rankings/sync/PB or missed coins!" << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        tetris_cheat.Render(modal_canvas);
        I18n::Instance().SetPreference(LangPreference::En, false);
        tetris_cheat.Render(modal_canvas);
    }
    std::cout << "[PASS] 3. Kernel hard-isolation on mid-run RefreshGameplayConfig (Dino/Snake/Tetris) verified" << std::endl;

    // 4. 排位公平双保险 · 宿主下一局生效与跨游戏无误伤
    {
        db.Close();
        CleanupSqliteTestFiles(db_queue);
        if (!db.Open(db_queue)) {
            std::cerr << "[FAIL] Failed to open test_v151_queue.db!" << std::endl;
            std::exit(1);
        }
        gc.ResetToDefaults(true);
        shop.LoadFromDatabase();

        GameplayOverride cli_ov{true, SpeedTier::Low, true, 0.0f, true, DinoMapSize::Small};
        DinoGame dino_q;
        dino_q.SetGameplayOverride(cli_ov);
        dino_q.Init(160, 80);
        if (dino_q.GetActiveSpeedTier() != SpeedTier::Low ||
            std::abs(dino_q.GetActiveAccelAlpha() - 0.0f) > 1e-4f ||
            dino_q.GetActiveMapSize() != DinoMapSize::Small) {
            std::cerr << "[FAIL] Dino initial CLI override setup failed!" << std::endl;
            std::exit(1);
        }
        // 局中修改全局配置并排队至下一局：本局参数与排位资格完全锁定不动
        gc.SetSpeedTier("dino", SpeedTier::High, true);
        gc.SetAccelAlpha("dino", 1.5f, true);
        gc.SetDinoMapSize(DinoMapSize::Large, true);
        dino_q.QueueGameplayConfigForNextRun();
        if (dino_q.GetActiveSpeedTier() != SpeedTier::Low ||
            std::abs(dino_q.GetActiveAccelAlpha() - 0.0f) > 1e-4f ||
            dino_q.GetActiveMapSize() != DinoMapSize::Small ||
            dino_q.IsTuningMutatedInRun()) {
            std::cerr << "[FAIL] QueueGameplayConfigForNextRun mutated active run!" << std::endl;
            std::exit(1);
        }
        dino_q.ForceClearObstacles();
        for (int i = 0; i < 210; ++i) dino_q.Update(0.05f);
        dino_q.ForceSpawnObstacle(ObstacleType::CactusSingle, dino_q.GetDinoX() + 3.0f);
        dino_q.Update(0.016f);
        RunParamKey orig_key{"small", "low", 0};
        RunParamKey next_key{"large", "high", 150};
        if (!dino_q.IsGameOver() ||
            db.GetParamHighScore("dino", orig_key) < 100 ||
            db.GetParamHighScore("dino", next_key) != 0) {
            std::cerr << "[FAIL] Queued run did not settle into original parameter bucket!" << std::endl;
            std::exit(1);
        }
        // 下一局 Reset() 清除旧 CLI override 并按新设置公平冲榜
        dino_q.Reset();
        if (dino_q.GetActiveSpeedTier() != SpeedTier::High ||
            std::abs(dino_q.GetActiveAccelAlpha() - 1.5f) > 1e-4f ||
            dino_q.GetActiveMapSize() != DinoMapSize::Large ||
            dino_q.IsTuningMutatedInRun()) {
            std::cerr << "[FAIL] Next Reset() did not adopt queued tuning cleanly!" << std::endl;
            std::exit(1);
        }
        dino_q.ForceClearObstacles();
        for (int i = 0; i < 210; ++i) dino_q.Update(0.05f);
        dino_q.ForceSpawnObstacle(ObstacleType::CactusSingle, dino_q.GetDinoX() + 3.0f);
        dino_q.Update(0.016f);
        if (!dino_q.IsGameOver() || db.GetParamHighScore("dino", next_key) < 100) {
            std::cerr << "[FAIL] Next run after Reset() failed to settle into new parameter bucket!" << std::endl;
            std::exit(1);
        }

        // SettingsOverlay::Open("dino", true) 跨游戏粒度隔离与锁定提示
        gc.ResetToDefaults(true);
        TerminalCanvas s_canvas(100, 56);
        SettingsOverlay settings;
        I18n::Instance().SetPreference(LangPreference::En, false);
        settings.Open("dino", true);
        settings.SelectRow(SettingsOverlay::RowSnakeSpeed);
        settings.HandleInput(KeyCode::Right, s_canvas);
        if (gc.GetSpeedConfig("snake").tier != SpeedTier::High ||
            settings.ConsumeTuningChangedForGame("dino") ||
            !settings.ConsumeTuningChangedForGame("snake") ||
            settings.ConsumeTuningChangedForGame("snake")) {
            std::cerr << "[FAIL] SettingsOverlay per-game ConsumeTuningChangedForGame cross-game isolation failed!" << std::endl;
            std::exit(1);
        }
        settings.SelectRow(SettingsOverlay::RowDinoSpeed);
        settings.HandleInput(KeyCode::Right, s_canvas);
        if (gc.GetSpeedConfig("dino").tier != SpeedTier::High ||
            !settings.ConsumeTuningChangedForGame("dino") ||
            settings.GetStatusMessage().find("next run") == std::string::npos) {
            std::cerr << "[FAIL] SettingsOverlay EN locked next-run notice failed! msg="
                      << settings.GetStatusMessage() << std::endl;
            std::exit(1);
        }
        I18n::Instance().SetPreference(LangPreference::Zh, false);
        settings.SelectRow(SettingsOverlay::RowResetTuning);
        settings.HandleInput(KeyCode::Enter, s_canvas);
        if (!settings.ConsumeTuningChangedForGame("dino") ||
            settings.GetStatusMessage().find("下一局") == std::string::npos) {
            std::cerr << "[FAIL] SettingsOverlay ZH RowResetTuning locked notice failed! msg="
                      << settings.GetStatusMessage() << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 4. Host next-run queueing, Reset() transition & per-game SettingsOverlay isolation verified" << std::endl;

    // 5. 计时器多步 while 消费验证（Tetris ExtraHigh 35ms + Snake ExtraHigh 28ms）
    {
        gc.SetSpeedTier("tetris", SpeedTier::ExtraHigh, true);
        gc.SetAccelAlpha("tetris", 3.0f, true);
        TetrisGame t_fast;
        t_fast.Init(120, 80);
        // 消 50 行直达 35ms 封顶 (ExtraHigh α=3.0 在 43 行已封顶)
        for (int round = 0; round < 13; ++round) {
            for (int r = 16; r < 20; ++r) {
                for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
                    t_fast.ForceSetCell(c, r, TetrominoType::I);
                }
            }
            t_fast.ForceClearFullLines();
        }
        if (std::abs(t_fast.GetGravityInterval() - 0.035f) > 1e-5f) {
            std::cerr << "[FAIL] Tetris fast setup did not cap at 35ms: " << t_fast.GetGravityInterval() << std::endl;
            std::exit(1);
        }
        t_fast.ForceSpawn(TetrominoType::O); // y = 0
        // 3 帧 * 0.05s = 0.15s -> floor(0.15 / 0.035) = 4 格（单 if 最多掉 3 格）
        for (int f = 0; f < 3; ++f) t_fast.Update(0.05f);
        if (t_fast.GetCurrentY() != 4) {
            std::cerr << "[FAIL] Tetris while-loop multi-step failed! y=" << t_fast.GetCurrentY()
                      << ", expected=4" << std::endl;
            std::exit(1);
        }
        // 继续下落直至触底：不越界且进入 Lock Delay
        for (int f = 0; f < 11; ++f) {
            t_fast.Update(0.05f);
            if (t_fast.IsOnGround()) break;
        }
        if (!t_fast.IsOnGround() || t_fast.GetCurrentY() != 18 ||
            t_fast.IsGameOver() || t_fast.GetLockDelayTimer() >= 0.5f) {
            std::cerr << "[FAIL] Tetris while-loop landing / Lock Delay violated! y=" << t_fast.GetCurrentY()
                      << " on_ground=" << t_fast.IsOnGround() << " lock=" << t_fast.GetLockDelayTimer() << std::endl;
            std::exit(1);
        }
        // 专项覆盖 while 循环内部同帧多步触底分支（在第 3 帧内跨越落座 + 撞底立即置 is_on_ground_ 且保留 0.0s Lock Delay）
        for (int c = 0; c < TetrisGame::kBoardWidth; ++c) {
            t_fast.ForceSetCell(c, 5, TetrominoType::T);
        }
        t_fast.ForceSpawn(TetrominoType::O); // y = 0; O 块占 y 与 y+1，故 y=3 时底边落在第 4 行紧贴第 5 行障碍
        for (int f = 0; f < 3; ++f) t_fast.Update(0.05f); // 第 3 帧累计 0.080s 触发 2 步：y=2->3 成功，再试 y=3->4 触底中止
        if (!t_fast.IsOnGround() || t_fast.GetCurrentY() != 3 ||
            t_fast.IsGameOver() || t_fast.GetLockDelayTimer() > 1e-5f) {
            std::cerr << "[FAIL] Tetris in-loop multi-step landing guard failed! y=" << t_fast.GetCurrentY()
                      << " on_ground=" << t_fast.IsOnGround() << " lock=" << t_fast.GetLockDelayTimer() << std::endl;
            std::exit(1);
        }

        // Snake ExtraHigh 28ms: 多帧 dt=0.05f 精确匹配 total_time / 0.028，撞墙即停
        gc.SetSpeedTier("snake", SpeedTier::ExtraHigh, true);
        gc.SetAccelAlpha("snake", 3.0f, true);
        gc.SetSnakeMapSize(SnakeMapSize::Large, true);
        SnakeGame s_fast;
        s_fast.Init(120, 80);
        for (int i = 0; i < 8; ++i) {
            GridPoint h = s_fast.GetHeadPos();
            s_fast.ForceSetFoodPos({h.x + 1, h.y});
            s_fast.ForceStep();
        }
        if (std::abs(s_fast.GetStepInterval() - 0.028f) > 1e-5f) {
            std::cerr << "[FAIL] Snake fast setup did not cap at 28ms: " << s_fast.GetStepInterval() << std::endl;
            std::exit(1);
        }
        s_fast.ForceSetFoodPos({0, 0});
        int x_start = s_fast.GetHeadPos().x; // 24 on 48-wide grid
        for (int f = 0; f < 10; ++f) s_fast.Update(0.05f); // 0.50s / 0.028s = 17.857 -> 17 steps
        int moved = s_fast.GetHeadPos().x - x_start;
        if (s_fast.IsGameOver() || moved != 17) {
            std::cerr << "[FAIL] Snake while-loop multi-step count mismatch! moved=" << moved
                      << ", expected=17" << std::endl;
            std::exit(1);
        }
        // 继续推进撞右侧墙壁：循环应立即在死亡帧中止
        for (int f = 0; f < 10 && !s_fast.IsGameOver(); ++f) s_fast.Update(0.05f);
        if (!s_fast.IsGameOver()) {
            std::cerr << "[FAIL] Snake failed to stop on wall collision during while-loop!" << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 5. Bounded while-loop multi-step consumption (Tetris 35ms + Snake 28ms) verified" << std::endl;

    // 6. 贪吃蛇大 dt 保护验证（dt 钳制前置保护 7.0s 金苹果不瞬间消失）
    {
        gc.ResetToDefaults(true);
        SnakeGame s_dt;
        s_dt.Init(120, 80);
        s_dt.ForceSetFoodPos({0, 0});
        s_dt.ForceSpawnGoldenAppleAt({0, 1});
        if (!s_dt.IsGoldenAppleActive() || std::abs(s_dt.GetGoldenAppleTimer() - 7.0f) > 0.01f) {
            std::cerr << "[FAIL] Snake golden apple test setup failed!" << std::endl;
            std::exit(1);
        }
        s_dt.Update(10.0f);
        if (!s_dt.IsGoldenAppleActive() ||
            s_dt.GetGoldenAppleTimer() < 6.90f || s_dt.GetGoldenAppleTimer() > 6.99f) {
            std::cerr << "[FAIL] Snake extreme dt=10.0s expired golden apple! active="
                      << s_dt.IsGoldenAppleActive() << " timer=" << s_dt.GetGoldenAppleTimer() << std::endl;
            std::exit(1);
        }
    }
    std::cout << "[PASS] 6. Snake top-of-Update dt clamp protecting 7.0s golden apple verified" << std::endl;

    // 7. 小恐龙满百提示精准区分与地面 60px 世界坐标同步无缝滚动验证
    {
        TerminalCanvas d_canvas(120, 54);

        // 7a. α=0.0 跑过 100 分：金币 +1、弹窗亮起，但绝不误报“速度提升！”
        gc.SetSpeedTier("dino", SpeedTier::Medium, true);
        gc.SetAccelAlpha("dino", 0.0f, true);
        gc.SetDinoMapSize(DinoMapSize::Medium, true);
        DinoGame d_flat;
        d_flat.Init(120, 54);
        d_flat.ForceClearObstacles();
        for (int f = 0; f < 205 && d_flat.GetScore() < 100; ++f) d_flat.Update(0.05f);
        if (d_flat.GetScore() < 100 || d_flat.GetCoins() != 1 ||
            !d_flat.IsMilestonePopupActive() || d_flat.IsSpeedBoostPopupActive()) {
            std::cerr << "[FAIL] Dino alpha=0.0 falsely triggered speed boost popup! score="
                      << d_flat.GetScore() << " coins=" << d_flat.GetCoins()
                      << " boost=" << d_flat.IsSpeedBoostPopupActive() << std::endl;
            std::exit(1);
        }
        d_flat.Render(d_canvas);

        // 7b. α=1.0 未满速过 100 分提示提速；达到 max_speed 后再过 1400 分不再提示提速
        gc.SetAccelAlpha("dino", 1.0f, true);
        DinoGame d_acc;
        d_acc.Init(120, 54);
        d_acc.ForceClearObstacles();
        for (int f = 0; f < 205 && d_acc.GetScore() < 100; ++f) d_acc.Update(0.05f);
        if (d_acc.GetScore() < 100 || d_acc.GetCoins() != 1 || !d_acc.IsSpeedBoostPopupActive()) {
            std::cerr << "[FAIL] Dino alpha=1.0 @ 100 pts failed to show speed boost popup!" << std::endl;
            std::exit(1);
        }
        d_acc.Render(d_canvas);
        // 继续跑到 1310 分确认已满速 (106 px/s)，再跨 1400 分
        for (int f = 0; f < 2600 && d_acc.GetScore() < 1310; ++f) d_acc.Update(0.05f);
        if (std::abs(d_acc.GetCurrentSpeed() - 106.0f) > 0.01f) {
            std::cerr << "[FAIL] Dino Medium alpha=1.0 did not reach max_speed=106 at 1310 pts! spd="
                      << d_acc.GetCurrentSpeed() << std::endl;
            std::exit(1);
        }
        for (int f = 0; f < 250 && d_acc.GetScore() < 1400; ++f) d_acc.Update(0.05f);
        if (d_acc.GetScore() < 1400 || d_acc.GetCoins() != 14 ||
            !d_acc.IsMilestonePopupActive() || d_acc.IsSpeedBoostPopupActive()) {
            std::cerr << "[FAIL] Dino capped at max_speed falsely triggered speed boost popup at 1400! boost="
                      << d_acc.IsSpeedBoostPopupActive() << std::endl;
            std::exit(1);
        }
        d_acc.Render(d_canvas);

        // 7c. 地面沙砾按 current_speed_ * dt 积分推进且 60px 无缝回绕
        gc.SetAccelAlpha("dino", 0.0f, true);
        gc.SetSpeedTier("dino", SpeedTier::Low, true);
        DinoGame d_slow;
        d_slow.Init(120, 54);
        d_slow.ForceClearObstacles();

        gc.SetSpeedTier("dino", SpeedTier::ExtraHigh, true);
        DinoGame d_fast;
        d_fast.Init(120, 54);
        d_fast.ForceClearObstacles();

        for (int f = 0; f < 10; ++f) {
            d_slow.Update(0.05f); // 44 * 0.5 = 22.0px
            d_fast.Update(0.05f); // 82 * 0.5 = 41.0px
        }
        float scroll_slow = d_slow.GetGroundScrollPx();
        float scroll_fast = d_fast.GetGroundScrollPx();
        if (std::abs(scroll_slow - 22.0f) > 0.1f ||
            std::abs(scroll_fast - 41.0f) > 0.1f ||
            !(scroll_fast > scroll_slow * 1.8f)) {
            std::cerr << "[FAIL] Dino ground scroll speed scaling mismatch! slow=" << scroll_slow
                      << " fast=" << scroll_fast << std::endl;
            std::exit(1);
        }
        // 再推 10 帧验证 60px 无缝回绕: (41 + 41) mod 60 = 22.0
        for (int f = 0; f < 10; ++f) d_fast.Update(0.05f);
        float wrapped = d_fast.GetGroundScrollPx();
        if (wrapped < 0.0f || wrapped >= 60.0f || std::abs(wrapped - 22.0f) > 0.1f) {
            std::cerr << "[FAIL] Dino ground scroll 60px wrap mismatch! wrapped=" << wrapped << std::endl;
            std::exit(1);
        }
        d_fast.Render(d_canvas);
    }
    std::cout << "[PASS] 7. Dino milestone popup accuracy (flat/accel/capped) & 60px speed-synced ground scroll verified" << std::endl;

    I18n::Instance().SetPreference(LangPreference::Auto, false);
    gc.ResetToDefaults(false);
    shop.ResetMemoryDefaults();
    db.Close();
    CleanupSqliteTestFiles(db_fair);
    CleanupSqliteTestFiles(db_queue);
    std::cout << "----------------------------------------" << std::endl;
    std::cout << "[SUCCESS] ALL v1.5.1 Speed Curves, Ranked Fairness & Timing Tests Passed!" << std::endl;
    std::cout << "========================================" << std::endl;
}

// CLI 帮助手册
void ShowRetroGuide() {
    std::cout << "\n=======================================================\n";
    std::cout << "  T E R M I N A L   R E T R O   A R C A D E   v1.5.1\n";
    std::cout << "=======================================================\n\n";
    std::cout << "  Interactive Lobby & Direct Game Dispatch:\n";
    std::cout << "    retro                 Launch Interactive ASCII Art Lobby\n";
    std::cout << "    retro shop            Open Fullscreen Interactive Retro Supply Shop\n";
    std::cout << "    retro shop list       Print wallet coins & supply stock table\n";
    std::cout << "    retro shop buy <game> Buy 1 pack for dino|snake|tetris|mario\n";
    std::cout << "    retro dino [--items]  Launch Google Chrome Dino Runner\n";
    std::cout << "    retro snake [--items] Launch Classic Retro Snake\n";
    std::cout << "    retro tetris [--items] Launch Classic Retro Tetris\n";
    std::cout << "    retro mario [--items] Launch Retro Pixel Mario Platformer\n";
    std::cout << "    retro demo            Launch Day 1 Bouncy Ball Engine Demo\n\n";
    std::cout << "  Terminal Font, Line-Height & Appearance Tools (v1.4.0):\n";
    std::cout << "    retro font [check]    Inspect terminal host, fonts, CJK 2:1 & half-block seams\n";
    std::cout << "    retro font setup-wt [--dry-run]  Back up & add dedicated \"Retro Arcade\" WT profile\n";
    std::cout << "    retro font guide [wt|vscode|macos|linux|conhost]  Print font & lineHeight=1.0 config\n";
    std::cout << "    retro config set-theme <midnight|warm|paper|nes|matrix|gameboy|amber>\n";
    std::cout << "    retro config set-border <auto|rounded|sharp|ascii>  (Local terminal frame style)\n\n";
    std::cout << "  Cloud Archive, Weekly Leaderboards & Personal Data Center (v1.3.0):\n";
    std::cout << "    retro rank [overall|dino|snake|tetris|mario] [--scope weekly|alltime]\n";
    std::cout << "               [--map small|medium|large] [--speed <tier>] [--accel <alpha>]\n";
    std::cout << "    retro stats [game]    Print lifetime/weekly stats & 2D parameter matrix\n";
    std::cout << "    retro account show [--reveal]      Inspect profile & masked Sync Code\n";
    std::cout << "    retro account link <RETRO-XXXX-XXXX>  Recover & merge cloud archive\n";
    std::cout << "    retro sync            Bidirectional sync (pull+merge & push records)\n";
    std::cout << "    retro config          Configure cloud URL, nickname, theme, border & tuning\n";
    std::cout << "    retro help            Display this command reference\n\n";
    std::cout << "  Per-Game Speed Tiers, Accel Alpha & Fixed Map Size (v1.2.0 / v1.4.1):\n";
    std::cout << "    retro <dino|snake|tetris> --speed <low|medium|high|extra_high>\n";
    std::cout << "                              --accel <0.0..3.0>  (0.0=flat, 1.0=std)\n";
    std::cout << "    retro <dino|snake> --map <small|medium|large>  (Locked centered arena)\n\n";
    std::cout << "  Daily Seed Challenge & Ghost Racing (v1.1.0, local-only):\n";
    std::cout << "    retro daily <game> [--seed <word>] [--ghost <file.rghost>]\n";
    std::cout << "    retro <game> --ghost <file.rghost>   Auto-match ghost's seed & race\n";
    std::cout << "    retro ghost info <file.rghost>       Inspect .rghost metadata & CRC32\n\n";
    std::cout << "  Automated Verification:\n";
    std::cout << "    retro --test-all      Run full offline automated suite (v1.5.1 + All)\n";
    std::cout << "    retro --test-cloud [url]  Run cloud sync & E2E mock HTTP tests\n";
    std::cout << "    retro --test-games    Run headless automated tests for all 4 games\n";
    std::cout << "    retro --test-lobby    Run ASCII lobby & 7-theme palette tests\n";
    std::cout << "    retro --test-db       Run SQLite3 automated integration tests\n";
    std::cout << "    retro --test-render   Run 60 FPS delta rendering benchmark\n\n";
    std::cout << "  Global & Lobby Hotkeys (Customizable via [O]):\n";
    std::cout << "    [B]       Lobby / Game Over: Open Retro Supply Shop (disabled on Pause)\n";
    std::cout << "    [I]       Lobby: Toggle Equip Supplies (mutually exclusive with [D] Daily)\n";
    std::cout << "    [E]       In-Game (Free Play): Activate Game-Specific Supply Item\n";
    std::cout << "    [L]       Lobby: Open 6-Tab Leaderboard & Personal Data Center\n";
    std::cout << "    [O / F1]  Open Grouped Settings (Account, Theme/Border/Font Check, Tuning, Keys)\n";
    std::cout << "    [D]       Lobby: Toggle Free Play / Daily Seed Challenge\n";
    std::cout << "    [V]       In-Game: Show / Hide Trajectory Ghost Overlay\n";
    std::cout << "    [X]       Settlement: Export .rghost (shows full saved file path)\n";
    std::cout << "    [H / ?]   Open Dynamic Bilingual Controls Manual\n";
    std::cout << "    [G / F2]  Quick Switch Language (EN / ZH, default: OS locale)\n";
    std::cout << "    [T]       Hot-swap 7 Themes (Midnight/Warm/Paper/NES/Matrix/GameBoy/Amber)\n";
    std::cout << "    [M]       Toggle 8-Bit Chiptune Sound Effects\n";
    std::cout << "    [Tab]     Boss Key (Instant Raw-RGB CMake Build-Log Stealth Disguise)\n";
    std::cout << "    [Q / Esc] Exit Game / Return to Lobby\n";
    std::cout << "=======================================================\n";
}

int main(int argc, char* argv[]) {
    int custom_w = 0;
    int custom_h = 0;

    // Day 7: 无参数直接启动沉浸式终端 ASCII 艺术大厅
    if (argc <= 1) {
        RunAsciiLobby(custom_w, custom_h);
        return 0;
    }

    std::string command = argv[1];

    if (command == "lobby") {
        RunAsciiLobby(custom_w, custom_h);
        return 0;
    } else if (command == "daily") {
        if (argc < 3) {
            std::cerr << "Usage: retro daily <dino|snake|tetris|mario> [--seed <word>] [--ghost <file.rghost>]\n";
            return 1;
        }
        return RunDirectGameCli(argv[2], true, argc, argv, 3, custom_w, custom_h);
    } else if (command == "ghost") {
        return RunGhostCommand(argc, argv);
    } else if (command == "shop") {
        return RunShopCommand(argc, argv, custom_w, custom_h);
    } else if (command == "dino" || command == "snake" || command == "tetris" || command == "mario") {
        return RunDirectGameCli(command, false, argc, argv, 2, custom_w, custom_h);
    } else if (command == "demo") {
        RunInteractiveDemo(custom_w, custom_h, true);
        return 0;
    } else if (command == "sync") {
        return RunSyncCommand();
    } else if (command == "rank") {
        return RunRankCommand(argc, argv);
    } else if (command == "stats") {
        return RunStatsCommand(argc, argv);
    } else if (command == "account") {
        return RunAccountCommand(argc, argv);
    } else if (command == "config") {
        return RunConfigCommand(argc, argv);
    } else if (command == "font") {
        return RunFontCommand(argc, argv);
    } else if (command == "--test-all") {
        ScopedIgnoreEnvEndpoint env_guard(true);
        RunCanvasUtf8SelfTest();
        RunI18nSelfTest();
        RunAudioSelfTest();
        RunKeyBindingsSelfTest();
        RunOverlaysSelfTest();
        RunGhostCoreSelfTest();
        RunGhostStorageSelfTest();
        RunDailyDeterminismAndGhostGamesSelfTest();
        RunDailyLobbyAndSettingsSelfTest();
        RunV120TuningAndFixesSelfTest();
        RunCloudTypesAndWeekSelfTest();
        RunPersonalMatrixAndProfileMergeSelfTest();
        RunLeaderboardCenterAndSettingsAccountSelfTest();
        RunTypographyAndThemeSelfTest();
        RunTerminalFontAdapterSelfTest();
        RunV141SnakeFixedArenaSelfTest();
        RunV150ShopAndItemsSelfTest();
        RunV151SpeedAndFairnessSelfTest();
        RunDatabaseSelfTest();
        RunGamesSelfTest();
        RunLobbySelfTest();
        RunCloudSelfTest("");
        std::cout << "\n[SUCCESS] FULL RETRO ARCADE v1.5.1 SELF-TEST SUITE PASSED 100%!\n";
        return 0;
    } else if (command == "--test-games") {
        RunGamesSelfTest();
        return 0;
    } else if (command == "--test-lobby") {
        RunLobbySelfTest();
        return 0;
    } else if (command == "--test-db") {
        RunDatabaseSelfTest();
        return 0;
    } else if (command == "--test-cloud") {
        std::string mock_url = (argc >= 3) ? argv[2] : "";
        RunCloudSelfTest(mock_url);
        return 0;
    } else if (command == "--test-render") {
        int frames = 180;
        int tw = 120, th = 80;
        if (argc > 2 && argv[2][0] != '-') frames = std::atoi(argv[2]);
        if (argc > 3 && argv[3][0] != '-') tw = std::atoi(argv[3]);
        if (argc > 4 && argv[4][0] != '-') th = std::atoi(argv[4]);
        RunRenderSelfTest(frames, tw, th);
        return 0;
    } else if (command == "help" || command == "--help" || command == "-h") {
        ShowRetroGuide();
        return 0;
    } else {
        std::cerr << "Unknown command: " << command << "\n\n";
        ShowRetroGuide();
        return 1;
    }

    return 0;
}
