#include "ui/BossScreen.h"

#include <algorithm>
#include <cstdio>

namespace retro {

namespace {

const char* kFakeBuildTemplates[] = {
    "Building CXX object CMakeFiles/core_runtime.dir/src/net/http_pool.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/net/tls_handshake.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/storage/wal_checkpoint.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/storage/btree_index.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/scheduler/fiber_queue.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/scheduler/epoll_reactor.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/metrics/prometheus_export.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/config/yaml_parser.cpp.o",
    "Building CXX object CMakeFiles/core_runtime.dir/src/crypto/sha256_simd.cpp.o",
    "Linking CXX static library libcore_runtime.a",
    "Building CXX object CMakeFiles/service_worker.dir/src/rpc/grpc_channel.cpp.o",
    "Building CXX object CMakeFiles/service_worker.dir/src/rpc/retry_policy.cpp.o",
    "Building CXX object CMakeFiles/service_worker.dir/src/cache/lru_shard.cpp.o",
    "Building CXX object CMakeFiles/service_worker.dir/src/worker/task_dispatcher.cpp.o",
    "Scanning dependencies of target integration_tests",
    "Building CXX object tests/CMakeFiles/integration_tests.dir/test_wal_recovery.cpp.o",
    "Building CXX object tests/CMakeFiles/integration_tests.dir/test_rpc_backoff.cpp.o",
    "Linking CXX executable bin/service_worker"
};

constexpr int kTemplateCount = static_cast<int>(sizeof(kFakeBuildTemplates) / sizeof(kFakeBuildTemplates[0]));

} // namespace

BossScreen::BossScreen() = default;

void BossScreen::Activate() {
    active_ = true;
    elapsed_ = 0.0f;
    line_timer_ = 0.0f;
    step_index_ = 0;
    log_lines_.clear();
    log_lines_.push_back("$ cmake --build build --config Release -j8");
    log_lines_.push_back("-- Configuring done (0.42s)");
    log_lines_.push_back("-- Generating done (0.18s)");
    log_lines_.push_back("-- Build files have been written to: /workspace/core-service/build");
    for (int i = 0; i < 6; ++i) {
        PushNextLogLine();
    }
}

void BossScreen::Deactivate() {
    active_ = false;
}

void BossScreen::Toggle() {
    if (active_) Deactivate();
    else Activate();
}

void BossScreen::PushNextLogLine() {
    int pct = std::min(99, 12 + (step_index_ * 5) % 86);
    char prefix[16];
    std::snprintf(prefix, sizeof(prefix), "[%3d%%] ", pct);
    std::string line = std::string(prefix) + kFakeBuildTemplates[step_index_ % kTemplateCount];
    log_lines_.push_back(line);
    step_index_++;
    if (log_lines_.size() > 80) {
        log_lines_.erase(log_lines_.begin());
    }
}

void BossScreen::Update(float dt) {
    if (!active_) return;
    elapsed_ += dt;
    line_timer_ += dt;
    if (line_timer_ >= 0.55f) {
        line_timer_ = 0.0f;
        PushNextLogLine();
    }
}

void BossScreen::Render(TerminalCanvas& canvas) {
    if (!active_) return;

    // 低调原生终端黑灰风格，零游戏元素痕迹
    canvas.Clear(Pixel{12, 12, 12});

    int term_rows = canvas.GetTerminalRows();
    int cols = canvas.GetWidth();
    int max_log_rows = std::max(1, term_rows - 2);

    int start_idx = std::max(0, static_cast<int>(log_lines_.size()) - max_log_rows);
    int r = 0;
    for (size_t i = static_cast<size_t>(start_idx); i < log_lines_.size() && r < max_log_rows; ++i, ++r) {
        const std::string& line = log_lines_[i];
        Pixel col = Pixel{190, 195, 200};
        if (line.rfind("$ ", 0) == 0) {
            col = Pixel{110, 210, 130};
        } else if (line.find("Linking") != std::string::npos) {
            col = Pixel{130, 195, 230};
        } else if (line.rfind("-- ", 0) == 0) {
            col = Pixel{140, 145, 150};
        }
        canvas.DrawTextRow(1, r, TruncateUtf8Cols(line, cols - 2), col);
    }

    // 底部状态行（模拟编译器工作进度）
    int secs = static_cast<int>(elapsed_);
    int mins = secs / 60;
    int rem = secs % 60;
    char status_buf[128];
    const char spinner[] = {'|', '/', '-', '\\'};
    char spin = spinner[static_cast<int>(elapsed_ * 6.0f) % 4];
    std::snprintf(status_buf, sizeof(status_buf),
                  "[%c] ninja: building Release target (jobs=8) | elapsed %02d:%02d",
                  spin, mins, rem);

    canvas.DrawTextRow(1, term_rows - 1, TruncateUtf8Cols(status_buf, cols - 2), Pixel{140, 150, 155});
}

} // namespace retro
