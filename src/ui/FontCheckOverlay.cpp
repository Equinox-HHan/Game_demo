#include "ui/FontCheckOverlay.h"

#include "db/LocalDatabase.h"
#include "engine/I18n.h"
#include "engine/RetroAudio.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>
#include <string>
#include <vector>

namespace retro {

void FontCheckOverlay::Open() {
    open_ = true;
    // 仅在打开面板时采样一次本机终端与字体环境，确保 60 FPS Render() 零 I/O 零阻塞
    report_ = ProbeTerminalFontEnvironment();
}

void FontCheckOverlay::Close() {
    open_ = false;
}

bool FontCheckOverlay::HandleInput(KeyCode key, TerminalCanvas& canvas) {
    if (!open_) return false;

    if (key == KeyCode::Escape || key == KeyCode::Enter || key == KeyCode::KeyQ) {
        Close();
        RetroAudio::Instance().Play(SfxId::MenuSelect);
        return true;
    }

    if (key == KeyCode::KeyB || key == KeyCode::Left || key == KeyCode::Right || key == KeyCode::Space) {
        BorderStyle cur = canvas.GetBorderStyle();
        BorderStyle next = (key == KeyCode::Left)
            ? static_cast<BorderStyle>((static_cast<uint8_t>(cur) + 3) % 4)
            : NextBorderStyle(cur);
        canvas.SetBorderStyle(next);
        if (LocalDatabase::Instance().IsOpen()) {
            // 设备本地持久化，不调用 MarkProfileDirty()（严禁同步覆盖其他设备终端配置）
            LocalDatabase::Instance().SetConfig("ui_border_style", BorderStyleToString(next));
        }
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return true;
    }

    return true; // 模态覆盖层吞掉其余按键，避免泄露到底层设置或游戏
}

void FontCheckOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const bool zh = I18n::Instance().IsZh();
    int w = canvas.GetWidth();
    int rows = canvas.GetTerminalRows();

    int ow = std::clamp(w - 6, 44, 88);
    if (ow > w - 2) ow = std::max(20, w - 2);
    int oh = std::clamp(rows - 4, 14, 24);
    if (oh > rows - 2) oh = std::max(10, rows - 2);

    int ox = std::max(1, (w - ow) / 2);
    int top_row = std::max(1, (rows - oh) / 2);
    int bottom_row = top_row + oh - 1;
    int inner_w = std::max(10, ow - 4);

    ui::DrawModal(canvas, ox, top_row, ow, oh,
                  theme, theme.border_focus,
                  Tr(TextId::FontCheckTitle), theme.text_primary, true);

    BorderStyle pref = canvas.GetBorderStyle();
    BorderStyle resolved = canvas.GetResolvedBorderStyle();
    ui::BoxGlyphs g = ui::GetBoxGlyphs(resolved);

    const int content_limit = bottom_row - 2; // bottom_row - 2 绘制底部分隔线，正文行严格 < content_limit
    int r = top_row + 1;
    if (r < content_limit) {
        std::string host_line = std::string(zh ? "终端宿主: " : "Host Terminal: ") + report_.host_name;
        canvas.DrawTextRow(ox + 2, r++, TruncateUtf8Cols(host_line, inner_w),
                           theme.text_primary, theme.bg_panel, false, StyleBold);
    }

    if (r < content_limit) {
        std::string border_line = std::string(zh ? "边框模式: " : "Border Mode  : ") +
                                  BorderStyleDisplayName(pref, zh) +
                                  " -> " + BorderStyleToString(resolved);
        canvas.DrawTextRow(ox + 2, r++, TruncateUtf8Cols(border_line, inner_w),
                           theme.accent_primary, theme.bg_panel, false);
    }

    if (r < content_limit) {
        std::string font_line = std::string(zh ? "推荐本机字体: " : "Best Local Font: ") +
                                report_.best_recommended_font;
        if (!report_.active_conhost_font.empty()) {
            font_line += " (" + report_.active_conhost_font + ")";
        }
        canvas.DrawTextRow(ox + 2, r++, TruncateUtf8Cols(font_line, inner_w),
                           theme.text_secondary, theme.bg_panel, false);
    }

    // 1. 中英 2:1 宽度对齐标尺
    if (r + 3 <= content_limit) {
        ui::DrawSectionHeader(canvas, ox + 2, r++, inner_w,
                              zh ? "中英 2:1 对齐标尺 (竖线应对齐)" : "CJK 2:1 Alignment Ruler (pipes align)",
                              theme.accent_primary, theme.border_subtle, theme.bg_panel);
        std::string ruler_zh = std::string(g.v) + "\xE4\xB8\xAD\xE6\x96\x87\xE5\xAE\xBD\xE5\xBA\xA6\xE5\xAF\xB9\xE9\xBD\x90\xE6\xA3\x80\xE6\xB5\x8B" + g.v;
        std::string ruler_en = std::string(g.v) + "1234567890123456" + g.v;
        canvas.DrawTextRow(ox + 4, r++, TruncateUtf8Cols(ruler_zh, inner_w - 2),
                           theme.text_primary, theme.bg_card, false);
        canvas.DrawTextRow(ox + 4, r++, TruncateUtf8Cols(ruler_en, inner_w - 2),
                           theme.accent_gold, theme.bg_card, false);
    }

    // 2. 半字符 ▀ 无缝拼接与 24-bit 渐变条（可见横向细缝表示终端 lineHeight > 1.0）
    if (r + 3 <= content_limit) {
        ui::DrawSectionHeader(canvas, ox + 2, r++, inner_w,
                              zh ? "半字符缝隙与 24-bit 渐变 (有横缝请设 lineHeight=1.0)"
                                 : "Half-Block Seam & 24-bit Gradient (gaps => lineHeight=1.0)",
                              theme.accent_primary, theme.border_subtle, theme.bg_panel);
        int strip_w = std::clamp(inner_w - 4, 12, 56);
        int strip_x = ox + 4;
        int py_start = r * 2;
        for (int i = 0; i < strip_w; ++i) {
            float t = (strip_w > 1) ? (static_cast<float>(i) / static_cast<float>(strip_w - 1)) : 0.0f;
            Pixel top_c{
                static_cast<uint8_t>(60 + static_cast<int>(185.0f * t)),
                static_cast<uint8_t>(210 - static_cast<int>(90.0f * t)),
                static_cast<uint8_t>(248 - static_cast<int>(140.0f * t))
            };
            Pixel bot_c{
                static_cast<uint8_t>(90 + static_cast<int>(155.0f * t)),
                static_cast<uint8_t>(160 + static_cast<int>(70.0f * (1.0f - t))),
                static_cast<uint8_t>(235 - static_cast<int>(120.0f * t))
            };
            canvas.SetPixel(strip_x + i, py_start, top_c);
            canvas.SetPixel(strip_x + i, py_start + 1, top_c);
            canvas.SetPixel(strip_x + i, py_start + 2, bot_c);
            canvas.SetPixel(strip_x + i, py_start + 3, bot_c);
        }
        canvas.ClearTextRect(strip_x, py_start, strip_w, 4);
        r += 2;
    }

    // 3. SGR 字重与圆角框线样本
    if (r + 2 <= content_limit) {
        ui::DrawSectionHeader(canvas, ox + 2, r++, inner_w,
                              zh ? "SGR 排版字重与框线样本" : "SGR Typography & Box Sample",
                              theme.accent_primary, theme.border_subtle, theme.bg_panel);
        int sx = ox + 4;
        std::string box_sample = std::string(g.tl) + g.h + g.tr + g.v + g.bl + g.h + g.br + " ";
        canvas.DrawTextRow(sx, r, box_sample, theme.accent_primary, theme.bg_panel, false);
        sx += DisplayWidthUtf8(box_sample);
        if (sx + 4 < ox + ow - 2) {
            canvas.DrawTextRow(sx, r, "Bold", theme.text_primary, theme.bg_panel, false, StyleBold);
            sx += 6;
        }
        if (sx + 7 < ox + ow - 2) {
            canvas.DrawTextRow(sx, r, "Regular", theme.text_secondary, theme.bg_panel, false, StyleNone);
            sx += 9;
        }
        if (sx + 3 < ox + ow - 2) {
            canvas.DrawTextRow(sx, r, "Dim", theme.text_muted, theme.bg_panel, false, StyleDim);
            sx += 5;
        }
        if (sx + 9 < ox + ow - 2) {
            canvas.DrawTextRow(sx, r, "Underline", theme.accent_gold, theme.bg_panel, false, StyleUnderline);
        }
        r++;
    }

    // 命令行一键优化提示
    if (bottom_row - 3 >= r) {
        std::string cli_tip = (report_.host == TerminalHost::WindowsTerminal || !report_.wt_settings_path.empty())
            ? (zh ? "推荐命令行: retro font setup-wt --dry-run  |  retro font guide"
                  : "CLI Tip: retro font setup-wt --dry-run  |  retro font guide")
            : (zh ? "推荐命令行: retro font check  |  retro font guide " + TerminalHostShortKey(report_.host)
                  : "CLI Tip: retro font check  |  retro font guide " + TerminalHostShortKey(report_.host));
        canvas.DrawTextRow(ox + 2, bottom_row - 3, TruncateUtf8Cols(cli_tip, inner_w),
                           theme.accent_success, theme.bg_panel, false);
    }

    // 分隔线与快捷键底栏
    if (bottom_row - 2 >= top_row + 1) {
        ui::DrawDivider(canvas, ox, bottom_row - 2, ow, theme.border_subtle, theme.bg_panel, true);
    }
    if (bottom_row - 1 >= top_row + 1) {
        std::vector<ui::KeyHintItem> hints = {
            {"B", zh ? "实时切换框线" : "Cycle Border"},
            {"ESC / ENTER", zh ? "返回设置" : "Back to Settings"}
        };
        ui::DrawKeyHintBar(canvas, ox + 2, bottom_row - 1, inner_w, hints, theme, theme.bg_panel, true);
    }
}

} // namespace retro
