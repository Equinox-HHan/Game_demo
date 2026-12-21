#pragma once

#include "engine/TerminalCanvas.h"
#include "engine/UiTheme.h"
#include <string>
#include <vector>

namespace retro {
namespace ui {

struct BoxGlyphs {
    const char* tl;
    const char* tr;
    const char* bl;
    const char* br;
    const char* h;
    const char* v;
    const char* ml;    // ├ or +
    const char* mr;    // ┤ or +
    const char* arrow; // "›" or ">"
    const char* dot;   // "·" or "-"
    const char* check; // "✓" or "*"
};

BoxGlyphs GetBoxGlyphs(BorderStyle resolved);

// 填充指定终端行/列区域的像素底色并同步清理底层文本层
void FillRows(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows, Pixel bg);

// 绘制实底圆角/直角/ASCII 卡片，带可选顶部加粗标题或胶囊标题
void DrawCard(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows,
              Pixel bg, Pixel border_col,
              const std::string& title = "", Pixel title_fg = colors::White,
              Pixel title_bg = colors::Black, bool title_pill = false);

// 绘制标准语义化弹窗（统一使用 UiTheme 背景与焦点/状态色框线）
void DrawModal(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows,
               const UiTheme& theme, Pixel border_col,
               const std::string& title, Pixel title_fg, bool title_pill = true);

// 绘制卡片内水平分隔线（可选左右 ├ ... ┤ 端点）
void DrawDivider(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                 Pixel border_col, Pixel bg, bool with_endcaps = true);

// 绘制分组标题栏："── SECTION ──────────"
void DrawSectionHeader(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                       const std::string& label, Pixel label_fg, Pixel rule_fg, Pixel bg);

// 绘制紧凑胶囊徽章 " LABEL "，返回占用的终端列宽
int DrawBadge(TerminalCanvas& canvas, int col, int term_row,
              const std::string& label, Pixel fg, Pixel bg, uint8_t style = StyleBold);

// 绘制平滑进度条（供贪吃蛇金苹果倒计时等 HUD 使用）
void DrawProgressBar(TerminalCanvas& canvas, int col, int term_row, int bar_cols,
                     float ratio, Pixel fill_col, Pixel track_col, Pixel bg);

// 底部快捷键提示条（亮色加粗键帽 + 柔和说明，窄终端优雅省略次要项）
struct KeyHintItem {
    std::string key;
    std::string label;
};

void DrawKeyHintBar(TerminalCanvas& canvas, int col, int term_row, int max_cols,
                    const std::vector<KeyHintItem>& items, const UiTheme& theme, Pixel bg,
                    bool centered = true);

// 可滚动列表右侧细滚动条
void DrawScrollBar(TerminalCanvas& canvas, int col, int start_row, int visible_rows,
                   int scroll_offset, int total_items, const UiTheme& theme, Pixel bg);

// 5 行 RETRO ARCADE 方块艺术大标题（支持自动降级纯 ASCII，带 5 阶垂直渐变）
int DrawBannerArt(TerminalCanvas& canvas, int col, int term_row, int max_cols,
                  const UiTheme& theme, Pixel bg);

} // namespace ui
} // namespace retro
