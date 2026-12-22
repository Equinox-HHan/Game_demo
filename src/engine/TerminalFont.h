#pragma once

#include "engine/TerminalCanvas.h"
#include <cstdint>
#include <string>
#include <vector>

namespace retro {

inline constexpr const char* kRetroWtProfileGuid = "{72657472-6f61-7263-6164-6570-726f66696c65}";

enum class TerminalHost : uint8_t {
    Unknown = 0,
    WindowsTerminal,
    VSCode,
    WindowsConhost,
    ITerm2,
    AppleTerminal,
    Kitty,
    Alacritty,
    WezTerm,
    Ghostty,
    GnomeTerminal,
    Konsole
};

// 可注入的环境快照（便于无头自动化测试覆盖全部终端宿主分支）
struct TerminalEnvSnapshot {
    std::string wt_session;
    std::string term_program;
    std::string vscode_injection;
    std::string kitty_window_id;
    std::string alacritty_window_id;
    std::string wezterm_executable;
    std::string ghostty_resources;
    std::string konsole_version;
    std::string vte_version;
    std::string gnome_terminal_svc;
    std::string term;
    std::string colorterm;
    bool is_windows = false;
};

struct TerminalFontReport {
    TerminalHost host = TerminalHost::Unknown;
    std::string host_name;
    std::string active_conhost_font;
    int active_conhost_font_px = 0;
    bool supports_truecolor = true;
    bool supports_unicode_rounded = true;
    std::vector<std::string> installed_recommended_fonts;
    std::string best_recommended_font;
    std::string wt_settings_path;
    bool wt_profile_installed = false;
};

struct WtPatchResult {
    bool ok = false;
    bool updated_existing = false;
    bool dry_run = false;
    std::string settings_path;
    std::string backup_path;
    std::string patched_content;
    std::string error;
};

// 宿主终端识别与探测
TerminalEnvSnapshot CaptureCurrentTerminalEnv();
TerminalHost DetectTerminalHost(const TerminalEnvSnapshot& env);
TerminalHost DetectTerminalHost();
std::string TerminalHostDisplayName(TerminalHost host);
std::string TerminalHostShortKey(TerminalHost host);

// 轻量零 I/O 启动探测（不枚举系统字体、不读磁盘 settings.json，适合游戏/大厅正常启动期）
bool DetectAutoUnicodeRoundedSupport();

// 已安装推荐等宽/中文字体扫描与综合体检报告（切勿在 60 FPS Render() 热路径调用）
std::vector<std::string> ScanInstalledRecommendedFonts();
std::string LocateWindowsTerminalSettingsPath();
TerminalFontReport ProbeTerminalFontEnvironment();

// 判定传统 conhost 当前字体是否属于低质量光栅/宋体/过小字号
bool IsSuboptimalConhostFont(const std::string& face_name, int cell_height_px);

// JSONC 安全的 Windows Terminal 独立 "Retro Arcade" Profile 补丁器（绝不修改 defaultProfile）
bool ValidateBalancedJsonc(const std::string& content);
WtPatchResult PatchWindowsTerminalSettingsJson(const std::string& original_json,
                                               const std::string& exe_path,
                                               const std::string& font_face);
WtPatchResult ApplyWindowsTerminalProfile(const std::string& settings_path_override = "",
                                          bool dry_run = false,
                                          const std::string& exe_path_override = "",
                                          const std::string& font_face_override = "");

// CLI 子命令执行器：retro font [check|setup-wt [--dry-run]|guide [target]]
int RunFontCheckCli(const std::string& configured_border_style = "auto");
int RunFontSetupWtCli(bool dry_run, const std::string& exe_path);
int RunFontGuideCli(const std::string& target = "");

} // namespace retro
