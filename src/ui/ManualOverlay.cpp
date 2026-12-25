#include "ui/ManualOverlay.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>

namespace retro {

namespace {

// 渲染带 [KEY] 高亮键帽的说明书正文行（自动按列裁切，绝不劈开 UTF-8 宽字符）
void DrawHighlightedManualLine(TerminalCanvas& canvas,
                               int col,
                               int term_row,
                               int max_cols,
                               const std::string& text,
                               Pixel base_fg,
                               Pixel key_fg,
                               Pixel bg) {
    std::string clipped = TruncateUtf8Cols(text, max_cols);
    int cur_x = col;
    size_t pos = 0;
    while (pos < clipped.size()) {
        size_t lb = clipped.find('[', pos);
        if (lb == std::string::npos) {
            std::string tail = clipped.substr(pos);
            canvas.DrawTextRow(cur_x, term_row, tail, base_fg, bg, false);
            break;
        }
        size_t rb = clipped.find(']', lb + 1);
        if (rb == std::string::npos) {
            std::string tail = clipped.substr(pos);
            canvas.DrawTextRow(cur_x, term_row, tail, base_fg, bg, false);
            break;
        }
        if (lb > pos) {
            std::string seg = clipped.substr(pos, lb - pos);
            canvas.DrawTextRow(cur_x, term_row, seg, base_fg, bg, false);
            cur_x += DisplayWidthUtf8(seg);
        }
        std::string token = clipped.substr(lb, rb - lb + 1);
        canvas.DrawTextRow(cur_x, term_row, token, key_fg, bg, false, StyleBold);
        cur_x += DisplayWidthUtf8(token);
        pos = rb + 1;
    }
}

} // namespace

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
    lines.push_back({Tr(TextId::ManualSectionControls), colors::CoinGold, ManualTone::SectionHeader});

    if (context_id_ == "dino") {
        lines.push_back({
            (zh ? "  跳跃             : " : "  Jump               : ") + keyTag(ActionId::ActionPrimary) + " / " + keyTag(ActionId::MoveUp) + " / [UP]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  下蹲 / 空中急坠  : " : "  Duck / Air Plunge  : ") + keyTag(ActionId::MoveDown) + " / [DOWN]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  发动携带喷火器   : " : "  Use Flamethrower   : ") + keyTag(ActionId::UseItem) + (zh ? " (自由模式)" : " (Free Play)"),
            colors::AmberYellow, ManualTone::AccentWarning});
        lines.push_back({
            (zh ? "  死亡后重开/补货  : " : "  Restart / Restock  : ") + keyTag(ActionId::Restart) + " / " + keyTag(ActionId::OpenShop),
            colors::LightGray, ManualTone::Secondary});
    } else if (context_id_ == "snake") {
        lines.push_back({
            (zh ? "  四向移动转向   : " : "  Steer 4-Way      : ") +
                keyTag(ActionId::MoveUp) + "/" + keyTag(ActionId::MoveLeft) + "/" +
                keyTag(ActionId::MoveDown) + "/" + keyTag(ActionId::MoveRight) + " / [ARROWS]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  暂停 / 继续游戏: " : "  Pause / Resume   : ") + keyTag(ActionId::Pause) + " / " + keyTag(ActionId::ActionPrimary),
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  发动减速卡物资 : " : "  Use Slowdown Card: ") + keyTag(ActionId::UseItem) + (zh ? " (自由模式)" : " (Free Play)"),
            colors::CyberCyan, ManualTone::AccentPrimary});
        lines.push_back({
            (zh ? "  重开 / 结算补货: " : "  Restart / Restock: ") + keyTag(ActionId::Restart) + " / " + keyTag(ActionId::OpenShop),
            colors::LightGray, ManualTone::Secondary});
    } else if (context_id_ == "tetris") {
        lines.push_back({
            (zh ? "  左右平移(DAS)  : " : "  Move Left/Right  : ") + keyTag(ActionId::MoveLeft) + " / " + keyTag(ActionId::MoveRight) + " / [LEFT/RIGHT]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  顺转 / 逆转    : " : "  Rotate CW / CCW  : ") + keyTag(ActionId::MoveUp) + " / " + keyTag(ActionId::ActionSecondary),
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  软降 / 一键硬降: " : "  Soft / Hard Drop : ") + keyTag(ActionId::MoveDown) + " / " + keyTag(ActionId::ActionPrimary),
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  暂存 Hold 方块 : " : "  Hold Piece       : ") + keyTag(ActionId::ActionHold),
            colors::CyberCyan, ManualTone::AccentPrimary});
        lines.push_back({
            (zh ? "  发动时间倒流   : " : "  Use Time Rewind  : ") + keyTag(ActionId::UseItem) + (zh ? " (存活回溯3块)" : " (Rewind 3, Alive)"),
            colors::CyberCyan, ManualTone::AccentPrimary});
        lines.push_back({
            (zh ? "  暂停 / 重开    : " : "  Pause / Restart  : ") + keyTag(ActionId::Pause) + " / " + keyTag(ActionId::Restart),
            colors::LightGray, ManualTone::Secondary});
    } else if (context_id_ == "mario") {
        lines.push_back({
            (zh ? "  左右跑动       : " : "  Run Left / Right : ") + keyTag(ActionId::MoveLeft) + " / " + keyTag(ActionId::MoveRight) + " / [LEFT/RIGHT]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  可变高度跳跃   : " : "  Variable Jump    : ") + keyTag(ActionId::ActionPrimary) + " / " + keyTag(ActionId::MoveUp) + " / [UP]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            (zh ? "  切换疾跑加速   : " : "  Toggle Sprint    : ") + keyTag(ActionId::ActionSecondary) + " / " + keyTag(ActionId::ActionHold),
            colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({
            (zh ? "  发动无敌星物资 : " : "  Use Super Star   : ") + keyTag(ActionId::UseItem) + (zh ? " (6秒彩虹无敌)" : " (6s Invincible)"),
            colors::CoinGold, ManualTone::AccentGold});
        lines.push_back({
            (zh ? "  暂停 / 重开    : " : "  Pause / Restart  : ") + keyTag(ActionId::Pause) + " / " + keyTag(ActionId::Restart),
            colors::LightGray, ManualTone::Secondary});
    } else {
        lines.push_back({
            (zh ? "  选择卡带       : " : "  Select Cartridge : ") + keyTag(ActionId::MoveUp) + " / " + keyTag(ActionId::MoveDown) + " / [UP/DOWN] / [1-4]",
            colors::White, ManualTone::Primary});
        lines.push_back({
            std::string(zh ? "  启动选中游戏   : " : "  Launch Game      : ") + "[ENTER] / " + keyTag(ActionId::ActionPrimary),
            colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({
            std::string(zh ? "  复古物资商店   : " : "  Supply Shop      : ") + keyTag(ActionId::OpenShop) +
                (zh ? "  |  开关携带: " : "  |  Equip: ") + keyTag(ActionId::ToggleItemMode),
            colors::CoinGold, ManualTone::AccentGold});
        lines.push_back({
            std::string(zh ? "  每日同种挑战   : " : "  Daily Challenge  : ") + keyTag(ActionId::ToggleDailyMode),
            colors::CoinGold, ManualTone::AccentGold});
        lines.push_back({
            std::string(zh ? "  榜单 / 云同步  : " : "  Rank / Cloud Sync: ") + "[L] / [Y]",
            colors::CyberCyan, ManualTone::AccentPrimary});
    }

    lines.push_back({"", colors::Black, ManualTone::Secondary});

    // 2. 全局快捷键
    lines.push_back({Tr(TextId::ManualSectionGlobal), colors::CoinGold, ManualTone::SectionHeader});
    lines.push_back({
        std::string(zh ? "  系统设置与改键 : " : "  Settings & Rebind: ") + keyTag(ActionId::OpenSettings) + " / [F1]",
        colors::CyberCyan, ManualTone::Primary});
    lines.push_back({
        std::string(zh ? "  中英文即时热切 : " : "  Switch EN / ZH   : ") + keyTag(ActionId::ToggleLang) + " / [F2]",
        colors::CyberCyan, ManualTone::Primary});
    lines.push_back({
        std::string(zh ? "  7套主题 / 静音 : " : "  7 Themes / Audio : ") + keyTag(ActionId::ToggleTheme) + " / " + keyTag(ActionId::ToggleMute),
        colors::White, ManualTone::Primary});
    lines.push_back({
        std::string(zh ? "  摸鱼老板键伪装 : " : "  Boss Key Stealth : ") + keyTag(ActionId::BossKey),
        colors::AmberYellow, ManualTone::AccentWarning});
    lines.push_back({
        std::string(zh ? "  复古物资商店   : " : "  Supply Shop      : ") + keyTag(ActionId::OpenShop) +
            (zh ? " (大厅/结算页，暂停禁购)" : " (Lobby/GameOver, not Pause)"),
        colors::CoinGold, ManualTone::AccentGold});
    lines.push_back({
        std::string(zh ? "  局内物资 / 开关: " : "  Use / Equip Item : ") + keyTag(ActionId::UseItem) + " / " + keyTag(ActionId::ToggleItemMode),
        colors::RetroGreen, ManualTone::AccentSuccess});
    lines.push_back({
        std::string(zh ? "  幽灵显隐 / 导出: " : "  Ghost Show/Export: ") + keyTag(ActionId::ToggleGhost) + " / " + keyTag(ActionId::ExportGhost),
        colors::CyberCyan, ManualTone::Primary});
    lines.push_back({
        std::string(zh ? "  打开/关闭说明书: " : "  Toggle Manual    : ") + keyTag(ActionId::OpenManual) + " / [?]",
        colors::LightGray, ManualTone::Secondary});
    lines.push_back({
        std::string(zh ? "  返回大厅 / 退出: " : "  Return / Quit    : ") + "[Q] / [ESC]",
        colors::LightGray, ManualTone::Secondary});

    lines.push_back({"", colors::Black, ManualTone::Secondary});

    // 3. 进阶小技巧
    lines.push_back({Tr(TextId::ManualSectionTips), colors::CoinGold, ManualTone::SectionHeader});
    if (context_id_ == "dino") {
        lines.push_back({zh ? "  - 玩家友好核心判定盒，略微擦边不冤死，越障容错更从容。" : "  - Player-favorable core hitbox forgives edge grazes.", colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({zh ? "  - 空中按下蹲可急速落地，遇低飞翼龙请按住下蹲贴地滑过。" : "  - Press Duck mid-air to fast-fall; hold Duck under low birds.", colors::LightGray, ManualTone::Secondary});
        lines.push_back({zh ? "  - 在设置 [O] 可独立调起始速度挡位、增速系数 α 与小/中/大固定场地。" : "  - Adjust Speed Tier, Accel a & Fixed S/M/L Arena in [O] Settings.", colors::CyberCyan, ManualTone::Primary});
        lines.push_back({zh ? "  - 自由模式缩放终端不影响逻辑场地；每日挑战锁定中速/1.0x/中图。" : "  - Resizing window won't alter arena; Daily locks Med / 1.0x / M.", colors::AmberYellow, ManualTone::AccentWarning});
        lines.push_back({zh ? "  - 专属物资「喷火器」(15币/+10次)：40px 扇形烈焰 0.35s 焚毁障碍，触发后标为道具局。" : "  - Supply [Flamethrower] (15c/+10): 40px 0.35s cone burns obstacles (Assisted run).", colors::CoinGold, ManualTone::AccentGold});
    } else if (context_id_ == "snake") {
        lines.push_back({zh ? "  - 支持双级连按输入缓冲，高速下可提前连续拐弯。" : "  - 2-step input queue lets you buffer rapid corner turns.", colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({zh ? "  - 每吃 4 颗红苹果刷出限时金苹果，吃掉 +350 分与金币。" : "  - Every 4 apples spawns a timed Golden Apple (+350 & coin).", colors::LightGray, ManualTone::Secondary});
        lines.push_back({zh ? "  - 在设置 [O] 可独立调起始步频、增速系数 α 与小/中/大固定场地。" : "  - Tune Speed Tier, Accel a & Fixed S/M/L Arena in [O] Settings.", colors::CyberCyan, ManualTone::Primary});
        lines.push_back({zh ? "  - 终端>=地图时锁死居中画布不拉伸；每日挑战锁定中速/1.0x/中图(36x18)。" : "  - Locks centered canvas when terminal fits; Daily locks Med / 1.0x / M (36x18).", colors::AmberYellow, ManualTone::AccentWarning});
        lines.push_back({zh ? "  - 专属物资「减速卡」(20币/+10次)：8 秒先半速稳态 1.6s 再半余弦平滑回速。" : "  - Supply [Slowdown Card] (20c/+10): 8s 50% speed (1.6s hold + 6.4s cosine recovery).", colors::CoinGold, ManualTone::AccentGold});
    } else if (context_id_ == "tetris") {
        lines.push_back({zh ? "  - 内置 SRS 踢墙与 0.5s 触底锁死延迟，贴墙可微调。" : "  - SRS wall-kicks + 0.5s lock delay let you tuck pieces in.", colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({zh ? "  - 一次消 4 行触发 TETRIS 爆奖与额外金币奖励。" : "  - Clear 4 lines at once for TETRIS bonus & extra coins.", colors::LightGray, ManualTone::Secondary});
        lines.push_back({zh ? "  - 在设置 [O] 可独立调四挡起始下落速度与升级增速系数 α。" : "  - Tune Gravity Speed Tier & Accel a in [O] Settings (Daily locked).", colors::CyberCyan, ManualTone::Primary});
        lines.push_back({zh ? "  - 专属物资「时间倒流」(25币/+5次)：存活时完整回溯最近 3 块及分数/队列（不可复活）。" : "  - Supply [Time Rewind] (25c/+5): Undo last 3 pieces, score & queue (alive only).", colors::CoinGold, ManualTone::AccentGold});
    } else if (context_id_ == "mario") {
        lines.push_back({zh ? "  - 轻点方向键微移即稳停，松手高摩擦急刹；长按跳跃高跳，轻点短跳。" : "  - Crisp high-friction stops on micro-taps; tap/hold Jump for arc height.", colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({zh ? "  - 普通红砖 2 级破砖：首击裂纹 +30，次击碎裂 +20（单砖封顶 50，禁刷分）。" : "  - 2-hit Bricks: Crack (+30) -> Shatter (+20, max 50/brick, anti-farm).", colors::CoinGold, ManualTone::AccentGold});
        lines.push_back({zh ? "  - 空中不落地连踩板栗仔享 +200/+400/+800 连击；从阶梯顶疾跑抓旗顶 +1000！" : "  - Mid-air stomp combos (+200/+400/+800) & sprint off stairs for +1000 flag!", colors::CyberCyan, ManualTone::Primary});
        lines.push_back({zh ? "  - 镜头支持横向弹性有限回退与低矮终端平滑垂直跟镜，绝不裁顶。" : "  - Elastic horizontal backtrack & smooth vertical camera keep sky/ground clear.", colors::LightGray, ManualTone::Secondary});
        lines.push_back({zh ? "  - 专属物资「无敌星」(20币/+5次)：6 秒彩虹无敌撞飞板栗仔 +200，掉深坑仍致命。" : "  - Supply [Super Star] (20c/+5): 6s rainbow invincibility blasts Goombas +200 (pits fatal).", colors::CoinGold, ManualTone::AccentGold});
    } else {
        lines.push_back({zh ? "  - 按 [B] 打开复古物资商店用金币囤货，按 [I] 开关携带物资（与每日挑战互斥）。" : "  - Press [B] for Supply Shop, [I] to toggle Equip Supplies (mutually exclusive with Daily).", colors::CoinGold, ManualTone::AccentGold});
        lines.push_back({zh ? "  - 按 [O] 进入分组设置：支持字体体检、边框风格、7套主题与速度调优。" : "  - Press [O] for grouped Settings: Font Check, Borders, 7 Themes & Tuning.", colors::RetroGreen, ManualTone::AccentSuccess});
        lines.push_back({zh ? "  - 命令行运行 retro font check 可检测终端字体与 lineHeight=1.0 对齐。" : "  - Run 'retro font check' in CLI to inspect fonts & lineHeight=1.0 seams.", colors::CyberCyan, ManualTone::Primary});
        lines.push_back({zh ? "  - 按老板键可瞬间暂停游戏并伪装成原色 CMake 编译日志。" : "  - Hit Boss Key anytime to pause & disguise as plain CMake build logs.", colors::LightGray, ManualTone::Secondary});
    }

    return lines;
}

void ManualOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    int cw = canvas.GetWidth();
    int term_rows = canvas.GetTerminalRows();
    int ow = std::min(cw - 4, 80);
    int oh_rows = std::min(term_rows - 2, 26);
    if (ow < 32 || oh_rows < 8) return;

    int ox = (cw - ow) / 2;
    int top_row = (term_rows - oh_rows) / 2;
    int bottom_row = top_row + oh_rows - 1;

    ui::DrawModal(canvas, ox, top_row, ow, oh_rows,
                  theme, theme.accent_success,
                  Tr(TextId::ManualTitle), theme.text_primary, true);

    auto lines = BuildLines();
    int list_start_row = top_row + 1;
    int footer_row = bottom_row - 1;
    bool show_div = (oh_rows >= 10);
    int list_end_row = footer_row - (show_div ? 2 : 1);
    int visible_rows = std::max(1, list_end_row - list_start_row + 1);

    int max_scroll = std::max(0, static_cast<int>(lines.size()) - visible_rows);
    scroll_offset_ = std::clamp(scroll_offset_, 0, max_scroll);

    bool has_scrollbar = (max_scroll > 0);
    int inner_w = ow - (has_scrollbar ? 6 : 4);

    auto resolveTone = [&](ManualTone tone) -> Pixel {
        switch (tone) {
            case ManualTone::Primary:       return theme.text_primary;
            case ManualTone::Secondary:     return theme.text_secondary;
            case ManualTone::AccentPrimary: return theme.accent_primary;
            case ManualTone::AccentSuccess: return theme.accent_success;
            case ManualTone::AccentWarning: return theme.accent_warning;
            case ManualTone::AccentGold:    return theme.accent_gold;
            case ManualTone::SectionHeader: return theme.accent_gold;
        }
        return theme.text_primary;
    };

    for (int v = 0; v < visible_rows; ++v) {
        int idx = scroll_offset_ + v;
        if (idx >= static_cast<int>(lines.size())) break;
        int r = list_start_row + v;
        const auto& line = lines[static_cast<size_t>(idx)];
        if (line.text.empty()) continue;

        if (line.tone == ManualTone::SectionHeader) {
            ui::DrawSectionHeader(canvas, ox + 2, r, inner_w, line.text,
                                  theme.accent_gold, theme.border_subtle, theme.bg_panel);
        } else {
            DrawHighlightedManualLine(canvas, ox + 2, r, inner_w, line.text,
                                      resolveTone(line.tone), theme.accent_primary, theme.bg_panel);
        }
    }

    if (has_scrollbar) {
        ui::DrawScrollBar(canvas, ox + ow - 2, list_start_row, visible_rows,
                          scroll_offset_, static_cast<int>(lines.size()), theme, theme.bg_panel);
        std::string pg = " " + std::to_string(scroll_offset_ + 1) + "/" + std::to_string(max_scroll + 1) + " ";
        int px = ox + ow - 2 - static_cast<int>(pg.size());
        std::string modal_title = TruncateUtf8Cols(Tr(TextId::ManualTitle), std::max(4, ow - 4));
        int pill_w = std::min(ow - 2, DisplayWidthUtf8(modal_title) + 2);
        int title_right = ox + std::max(1, (ow - pill_w) / 2) + pill_w;
        if (px > title_right + 1) {
            canvas.DrawTextRow(px, top_row, pg, theme.text_secondary, theme.bg_panel, false, StyleDim);
        }
    }

    if (show_div) {
        ui::DrawDivider(canvas, ox, footer_row - 1, ow, theme.border_subtle, theme.bg_panel, true);
    }

    bool zh = I18n::Instance().IsZh();
    std::vector<ui::KeyHintItem> hints = {
        {"UP/DOWN", zh ? "翻页" : "Scroll"},
        {"O", zh ? "设置与改键" : "Settings"},
        {"H / ESC", zh ? "关闭" : "Close"}
    };
    ui::DrawKeyHintBar(canvas, ox + 2, footer_row, ow - 4, hints, theme, theme.bg_panel, true);
}

} // namespace retro
