#include "ui/ManualOverlay.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"

#include <algorithm>

namespace retro {

void ManualOverlay::Open(const std::string& context_game_id) {
    open_ = true;
    open_settings_requested_ = false;
    context_id_ = context_game_id.empty() ? "lobby" : context_game_id;
    scroll_offset_ = 0;
}

void ManualOverlay::Close() {
    open_ = false;
}

bool ManualOverlay::ConsumeOpenSettingsRequest() {
    bool v = open_settings_requested_;
    open_settings_requested_ = false;
    return v;
}

bool ManualOverlay::HandleInput(KeyCode key) {
    if (!open_ || key == KeyCode::None) return false;

    const KeyBindings& kb = KeyBindings::Instance();

    if (key == KeyCode::Escape || key == KeyCode::Enter || key == KeyCode::Space ||
        kb.Matches(key, ActionId::OpenManual)) {
        Close();
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return true;
    }

    if (kb.Matches(key, ActionId::OpenSettings)) {
        Close();
        open_settings_requested_ = true;
        RetroAudio::Instance().Play(SfxId::MenuSelect);
        return true;
    }

    if (key == KeyCode::Up || key == KeyCode::KeyW) {
        if (scroll_offset_ > 0) scroll_offset_--;
        return true;
    }
    if (key == KeyCode::Down || key == KeyCode::KeyS) {
        scroll_offset_++;
        return true;
    }

    return true;
}

std::vector<ManualLine> ManualOverlay::BuildLines() const {
    const KeyBindings& kb = KeyBindings::Instance();
    bool zh = I18n::Instance().IsZh();
    std::vector<ManualLine> lines;

    auto keyTag = [&](ActionId id) -> std::string {
        return "[" + kb.GetKeyLabel(id) + "]";
    };

    // 1. 当前上下文操作键位
    lines.push_back({Tr(TextId::ManualSectionControls), colors::CoinGold});

    if (context_id_ == "dino") {
        lines.push_back({
            (zh ? "  跳跃             : " : "  Jump               : ") + keyTag(ActionId::ActionPrimary) + " / " + keyTag(ActionId::MoveUp) + " / [UP]",
            colors::White});
        lines.push_back({
            (zh ? "  下蹲 / 空中急坠  : " : "  Duck / Air Plunge  : ") + keyTag(ActionId::MoveDown) + " / [DOWN]",
            colors::White});
        lines.push_back({
            (zh ? "  死亡后重新开局   : " : "  Restart on Death   : ") + keyTag(ActionId::Restart) + " / [ENTER]",
            colors::LightGray});
    } else if (context_id_ == "snake") {
        lines.push_back({
            (zh ? "  四向移动转向   : " : "  Steer 4-Way      : ") +
                keyTag(ActionId::MoveUp) + "/" + keyTag(ActionId::MoveLeft) + "/" +
                keyTag(ActionId::MoveDown) + "/" + keyTag(ActionId::MoveRight) + " / [ARROWS]",
            colors::White});
        lines.push_back({
            (zh ? "  暂停 / 继续游戏: " : "  Pause / Resume   : ") + keyTag(ActionId::Pause) + " / " + keyTag(ActionId::ActionPrimary),
            colors::White});
        lines.push_back({
            (zh ? "  立即重新开局   : " : "  Instant Restart  : ") + keyTag(ActionId::Restart),
            colors::LightGray});
    } else if (context_id_ == "tetris") {
        lines.push_back({
            (zh ? "  左右平移(DAS)  : " : "  Move Left/Right  : ") + keyTag(ActionId::MoveLeft) + " / " + keyTag(ActionId::MoveRight) + " / [LEFT/RIGHT]",
            colors::White});
        lines.push_back({
            (zh ? "  顺转 / 逆转    : " : "  Rotate CW / CCW  : ") + keyTag(ActionId::MoveUp) + " / " + keyTag(ActionId::ActionSecondary),
            colors::White});
        lines.push_back({
            (zh ? "  软降 / 一键硬降: " : "  Soft / Hard Drop : ") + keyTag(ActionId::MoveDown) + " / " + keyTag(ActionId::ActionPrimary),
            colors::White});
        lines.push_back({
            (zh ? "  暂存 Hold 方块 : " : "  Hold Piece       : ") + keyTag(ActionId::ActionHold),
            colors::CyberCyan});
        lines.push_back({
            (zh ? "  暂停 / 重开    : " : "  Pause / Restart  : ") + keyTag(ActionId::Pause) + " / " + keyTag(ActionId::Restart),
            colors::LightGray});
    } else if (context_id_ == "mario") {
        lines.push_back({
            (zh ? "  左右跑动       : " : "  Run Left / Right : ") + keyTag(ActionId::MoveLeft) + " / " + keyTag(ActionId::MoveRight) + " / [LEFT/RIGHT]",
            colors::White});
        lines.push_back({
            (zh ? "  可变高度跳跃   : " : "  Variable Jump    : ") + keyTag(ActionId::ActionPrimary) + " / " + keyTag(ActionId::MoveUp) + " / [UP]",
            colors::White});
        lines.push_back({
            (zh ? "  切换疾跑加速   : " : "  Toggle Sprint    : ") + keyTag(ActionId::ActionSecondary) + " / " + keyTag(ActionId::ActionHold),
            colors::RetroGreen});
        lines.push_back({
            (zh ? "  立即重开本关   : " : "  Restart Stage    : ") + keyTag(ActionId::Restart),
            colors::LightGray});
    } else {
        // 大厅视图
        lines.push_back({
            (zh ? "  选择卡带       : " : "  Select Cartridge : ") + keyTag(ActionId::MoveUp) + " / " + keyTag(ActionId::MoveDown) + " / [UP/DOWN] / [1-4]",
            colors::White});
        lines.push_back({
            std::string(zh ? "  启动选中游戏   : " : "  Launch Game      : ") + "[ENTER] / " + keyTag(ActionId::ActionPrimary),
            colors::RetroGreen});
        lines.push_back({
            std::string(zh ? "  每日同种挑战   : " : "  Daily Challenge  : ") + keyTag(ActionId::ToggleDailyMode),
            colors::CoinGold});
        lines.push_back({
            std::string(zh ? "  名人堂 / 云同步: " : "  Rank / Cloud Sync: ") + "[L] / [Y]",
            colors::CyberCyan});
    }

    lines.push_back({"", colors::Black});

    // 2. 全局快捷键
    lines.push_back({Tr(TextId::ManualSectionGlobal), colors::CoinGold});
    lines.push_back({
        std::string(zh ? "  系统设置与改键 : " : "  Settings & Rebind: ") + keyTag(ActionId::OpenSettings) + " / [F1]",
        colors::CyberCyan});
    lines.push_back({
        std::string(zh ? "  中英文即时热切 : " : "  Switch EN / ZH   : ") + keyTag(ActionId::ToggleLang) + " / [F2]",
        colors::CyberCyan});
    lines.push_back({
        std::string(zh ? "  复古主题 / 静音: " : "  Theme / Audio SFX: ") + keyTag(ActionId::ToggleTheme) + " / " + keyTag(ActionId::ToggleMute),
        colors::White});
    lines.push_back({
        std::string(zh ? "  摸鱼老板键伪装 : " : "  Boss Key Stealth : ") + keyTag(ActionId::BossKey),
        colors::AmberYellow});
    lines.push_back({
        std::string(zh ? "  幽灵显隐 / 导出: " : "  Ghost Show/Export: ") + keyTag(ActionId::ToggleGhost) + " / " + keyTag(ActionId::ExportGhost),
        colors::CyberCyan});
    lines.push_back({
        std::string(zh ? "  打开/关闭说明书: " : "  Toggle Manual    : ") + keyTag(ActionId::OpenManual) + " / [?]",
        colors::LightGray});
    lines.push_back({
        std::string(zh ? "  返回大厅 / 退出: " : "  Return / Quit    : ") + "[Q] / [ESC]",
        colors::LightGray});

    lines.push_back({"", colors::Black});

    // 3. 进阶小技巧
    lines.push_back({Tr(TextId::ManualSectionTips), colors::CoinGold});
    if (context_id_ == "dino") {
        lines.push_back({zh ? "  * 玩家友好核心判定盒，略微擦边不冤死，越障容错更从容。" : "  * Player-favorable core hitbox forgives edge grazes.", colors::RetroGreen});
        lines.push_back({zh ? "  * 空中按下蹲可急速落地，遇低飞翼龙请按住下蹲贴地滑过。" : "  * Press Duck mid-air to fast-fall; hold Duck under low birds.", colors::LightGray});
        lines.push_back({zh ? "  * 在设置 [O] 可独立调起始速度挡位、增速系数 α 与小/中/大固定场地。" : "  * Adjust Speed Tier, Accel a & Fixed S/M/L Arena in [O] Settings.", colors::CyberCyan});
        lines.push_back({zh ? "  * 自由模式缩放终端不影响逻辑场地；每日挑战锁定中速/1.0x/中图。" : "  * Resizing window won't alter arena; Daily locks Med / 1.0x / M.", colors::AmberYellow});
    } else if (context_id_ == "snake") {
        lines.push_back({zh ? "  * 支持双级连按输入缓冲，高速下可提前连续拐弯。" : "  * 2-step input queue lets you buffer rapid corner turns.", colors::RetroGreen});
        lines.push_back({zh ? "  * 每吃 4 颗红苹果刷出限时金苹果，吃掉 +350 分与金币。" : "  * Every 4 apples spawns a timed Golden Apple (+350 & coin).", colors::LightGray});
        lines.push_back({zh ? "  * 在设置 [O] 可独立调四挡起始步频与增速系数 α (0.0x=匀速)。" : "  * Tune Speed Tier & Accel a (0.0x=flat) in [O] Settings (Daily locked).", colors::CyberCyan});
    } else if (context_id_ == "tetris") {
        lines.push_back({zh ? "  * 内置 SRS 踢墙与 0.5s 触底锁死延迟，贴墙可微调。" : "  * SRS wall-kicks + 0.5s lock delay let you tuck pieces in.", colors::RetroGreen});
        lines.push_back({zh ? "  * 一次消 4 行触发 TETRIS 爆奖与额外金币奖励。" : "  * Clear 4 lines at once for TETRIS bonus & extra coins.", colors::LightGray});
        lines.push_back({zh ? "  * 在设置 [O] 可独立调四挡起始下落速度与升级增速系数 α。" : "  * Tune Gravity Speed Tier & Accel a in [O] Settings (Daily locked).", colors::CyberCyan});
    } else if (context_id_ == "mario") {
        lines.push_back({zh ? "  * 轻点跳跃短跳、按住跳跃高跳；踩怪瞬间按住跳跃触发高反弹！" : "  * Tap for short hop, hold for high jump; hold on stomp for high bounce!", colors::RetroGreen});
        lines.push_back({zh ? "  * 镜头支持弹性有限回退，可适当后退助跑或补吃漏掉的金币。" : "  * Elastic camera lets you backtrack proportionally to your forward progress.", colors::CyberCyan});
        lines.push_back({zh ? "  * 开启疾跑 [RUN] 后冲刺助跑可轻松飞越深渊与高管。" : "  * Toggle Sprint [RUN] to leap effortlessly over wide pits.", colors::LightGray});
    } else {
        lines.push_back({zh ? "  * 按 [O] 可独立配置速度挡位、增速系数 α、小恐龙场地与自定义按键。" : "  * Press [O] for per-game Speed Tiers, Accel a, Dino Map & Keybinds.", colors::RetroGreen});
        lines.push_back({zh ? "  * 按老板键可瞬间暂停游戏并伪装成 CMake 编译日志。" : "  * Hit Boss Key anytime to pause & disguise as CMake logs.", colors::LightGray});
    }

    return lines;
}

void ManualOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    int cw = canvas.GetWidth();
    int ch = canvas.GetHeight();
    int ow = std::min(cw - 4, 78);
    int oh = std::min(ch - 4, 52) & ~1;
    if (ow < 32 || oh < 16) return;

    int ox = (cw - ow) / 2;
    int oy = ((ch - oh) / 2) & ~1;

    canvas.FillRect(ox, oy, ow, oh, Pixel{10, 14, 26});
    canvas.DrawRect(ox, oy, ow, oh, colors::RetroGreen);
    canvas.DrawRect(ox + 1, oy + 1, ow - 2, oh - 2, Pixel{28, 72, 58});

    int top_row = oy / 2 + 1;
    int bottom_row = (oy + oh) / 2 - 2;

    std::string title = Tr(TextId::ManualTitle);
    int tcol = ox + std::max(2, (ow - DisplayWidthUtf8(title)) / 2);
    canvas.DrawTextRow(tcol, top_row, TruncateUtf8Cols(title, ow - 4), colors::RetroGreen);

    auto lines = BuildLines();
    int list_start_row = top_row + 2;
    int list_end_row = bottom_row - 1;
    int visible_rows = std::max(3, list_end_row - list_start_row + 1);

    int max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_rows);
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_scroll);

    int inner_w = ow - 6;
    for (int v = 0; v < visible_rows; ++v) {
        int idx = scroll_offset_ + v;
        if (idx >= static_cast<int>(lines.size())) break;
        if (!lines[idx].text.empty()) {
            canvas.DrawTextRow(ox + 3, list_start_row + v,
                               TruncateUtf8Cols(lines[idx].text, inner_w),
                               lines[idx].color);
        }
    }

    if (max_scroll > 0) {
        std::string pg = std::to_string(scroll_offset_ + 1) + "/" + std::to_string(max_scroll + 1);
        canvas.DrawTextRow(ox + ow - 3 - static_cast<int>(pg.size()), top_row, pg, colors::Gray);
    }

    std::string foot = Tr(TextId::ManualFooterHint);
    int fcol = ox + std::max(2, (ow - DisplayWidthUtf8(foot)) / 2);
    canvas.DrawTextRow(fcol, bottom_row, TruncateUtf8Cols(foot, ow - 4), colors::AmberYellow);
}

} // namespace retro
