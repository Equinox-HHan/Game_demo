#include "ui/UiKit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace retro {
namespace ui {

namespace {

std::string RepeatGlyph(const char* glyph, int count) {
    if (count <= 0 || !glyph) return "";
    std::string out;
    size_t glen = std::strlen(glyph);
    out.reserve(glen * static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        out.append(glyph, glen);
    }
    return out;
}

} // namespace

BoxGlyphs GetBoxGlyphs(BorderStyle resolved) {
    if (resolved == BorderStyle::Ascii) {
        return BoxGlyphs{
            "+", "+", "+", "+", "-", "|", "+", "+", ">", "-", "*"
        };
    }
    if (resolved == BorderStyle::Sharp) {
        return BoxGlyphs{
            "\xE2\x94\x8C", // ┌
            "\xE2\x94\x90", // ┐
            "\xE2\x94\x94", // └
            "\xE2\x94\x98", // ┘
            "\xE2\x94\x80", // ─
            "\xE2\x94\x82", // │
            "\xE2\x94\x9C", // ├
            "\xE2\x94\xA4", // ┤
            "\xE2\x80\xBA", // ›
            "\xC2\xB7",     // ·
            "\xE2\x9C\x93"  // ✓
        };
    }
    // Rounded (default modern UTF-8)
    return BoxGlyphs{
        "\xE2\x95\xAD", // ╭
        "\xE2\x95\xAE", // ╮
        "\xE2\x95\xB0", // ╰
        "\xE2\x95\xAF", // ╯
        "\xE2\x94\x80", // ─
        "\xE2\x94\x82", // │
        "\xE2\x94\x9C", // ├
        "\xE2\x94\xA4", // ┤
        "\xE2\x80\xBA", // ›
        "\xC2\xB7",     // ·
        "\xE2\x9C\x93"  // ✓
    };
}

void FillRows(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows, Pixel bg) {
    if (w_cols <= 0 || h_rows <= 0) return;
    canvas.FillRect(col, term_row * 2, w_cols, h_rows * 2, bg);
}

void DrawCard(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows,
              Pixel bg, Pixel border_col,
              const std::string& title, Pixel title_fg,
              Pixel title_bg, bool title_pill) {
    if (w_cols < 2 || h_rows < 2) return;
    int max_cols = canvas.GetWidth();
    int max_rows = canvas.GetTerminalRows();
    if (col >= max_cols || term_row >= max_rows || col + w_cols <= 0 || term_row + h_rows <= 0) {
        return;
    }

    // 填充卡片实底并清理底层文字
    FillRows(canvas, col, term_row, w_cols, h_rows, bg);

    BoxGlyphs g = GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    int inner_w = std::max(0, w_cols - 2);
    std::string hline = RepeatGlyph(g.h, inner_w);

    // 顶边与底边
    canvas.DrawTextRow(col, term_row, std::string(g.tl) + hline + g.tr, border_col, bg, false);
    canvas.DrawTextRow(col, term_row + h_rows - 1, std::string(g.bl) + hline + g.br, border_col, bg, false);

    // 左右边框
    for (int r = term_row + 1; r < term_row + h_rows - 1; ++r) {
        if (r < 0 || r >= max_rows) continue;
        canvas.DrawTextRow(col, r, g.v, border_col, bg, false);
        canvas.DrawTextRow(col + w_cols - 1, r, g.v, border_col, bg, false);
    }

    // 可选标题（居中或胶囊样式）
    if (!title.empty() && w_cols >= 6) {
        int max_title_cols = w_cols - 4;
        std::string clipped = TruncateUtf8Cols(title, max_title_cols);
        std::string padded = " " + clipped + " ";
        int pw = DisplayWidthUtf8(padded);
        int tx = col + std::max(1, (w_cols - pw) / 2);
        Pixel tbg = title_pill ? title_bg : bg;
        canvas.DrawTextRow(tx, term_row, padded, title_fg, tbg, false, StyleBold);
    }
}

void DrawModal(TerminalCanvas& canvas, int col, int term_row, int w_cols, int h_rows,
               const UiTheme& theme, Pixel border_col,
               const std::string& title, Pixel title_fg, bool title_pill) {
    Pixel pill_bg = title_pill ? border_col : theme.bg_panel;
    Pixel pill_fg = title_pill ? theme.text_on_accent : title_fg;
    DrawCard(canvas, col, term_row, w_cols, h_rows,
             theme.bg_panel, border_col, title, pill_fg, pill_bg, title_pill);
}

void DrawDivider(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                 Pixel border_col, Pixel bg, bool with_endcaps) {
    if (w_cols <= 0 || term_row < 0 || term_row >= canvas.GetTerminalRows()) return;
    BoxGlyphs g = GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    if (with_endcaps && w_cols >= 2) {
        std::string line = std::string(g.ml) + RepeatGlyph(g.h, w_cols - 2) + g.mr;
        canvas.DrawTextRow(col, term_row, line, border_col, bg, false);
    } else {
        canvas.DrawTextRow(col, term_row, RepeatGlyph(g.h, w_cols), border_col, bg, false);
    }
}

void DrawSectionHeader(TerminalCanvas& canvas, int col, int term_row, int w_cols,
                       const std::string& label, Pixel label_fg, Pixel rule_fg, Pixel bg) {
    if (w_cols < 4 || term_row < 0 || term_row >= canvas.GetTerminalRows()) return;
    BoxGlyphs g = GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    std::string prefix = RepeatGlyph(g.h, 2) + " ";
    int prefix_w = 3;
    std::string clipped = TruncateUtf8Cols(label, std::max(1, w_cols - prefix_w - 2));
    int label_w = DisplayWidthUtf8(clipped);

    canvas.DrawTextRow(col, term_row, prefix, rule_fg, bg, false, StyleDim);
    canvas.DrawTextRow(col + prefix_w, term_row, clipped, label_fg, bg, false, StyleBold);

    int after_col = col + prefix_w + label_w;
    int remain = (col + w_cols) - after_col;
    if (remain >= 2) {
        canvas.DrawTextRow(after_col, term_row, " " + RepeatGlyph(g.h, remain - 1),
                           rule_fg, bg, false, StyleDim);
    }
}

int DrawBadge(TerminalCanvas& canvas, int col, int term_row,
              const std::string& label, Pixel fg, Pixel bg, uint8_t style) {
    if (label.empty() || term_row < 0 || term_row >= canvas.GetTerminalRows()) return 0;
    std::string padded = " " + label + " ";
    canvas.DrawTextRow(col, term_row, padded, fg, bg, false, style);
    return DisplayWidthUtf8(padded);
}

void DrawProgressBar(TerminalCanvas& canvas, int col, int term_row, int bar_cols,
                     float ratio, Pixel fill_col, Pixel track_col, Pixel bg) {
    if (bar_cols <= 0 || term_row < 0 || term_row >= canvas.GetTerminalRows()) return;
    float clamped = std::clamp(ratio, 0.0f, 1.0f);
    int filled = static_cast<int>(std::round(clamped * static_cast<float>(bar_cols)));
    filled = std::clamp(filled, 0, bar_cols);

    bool ascii = (canvas.GetResolvedBorderStyle() == BorderStyle::Ascii);
    const char* fill_glyph = ascii ? "#" : "\xE2\x96\x88"; // █
    const char* track_glyph = ascii ? "-" : "\xE2\x94\x80"; // ─

    if (filled > 0) {
        canvas.DrawTextRow(col, term_row, RepeatGlyph(fill_glyph, filled), fill_col, bg, false);
    }
    if (filled < bar_cols) {
        canvas.DrawTextRow(col + filled, term_row, RepeatGlyph(track_glyph, bar_cols - filled),
                           track_col, bg, false, StyleDim);
    }
}

void DrawKeyHintBar(TerminalCanvas& canvas, int col, int term_row, int max_cols,
                    const std::vector<KeyHintItem>& items, const UiTheme& theme, Pixel bg,
                    bool centered) {
    if (items.empty() || max_cols <= 4 || term_row < 0 || term_row >= canvas.GetTerminalRows()) {
        return;
    }
    BoxGlyphs g = GetBoxGlyphs(canvas.GetResolvedBorderStyle());
    std::string sep = std::string(" ") + g.dot + " ";
    int sep_w = 3;

    // 优先展示前置重要快捷键，窄终端优雅省略尾部次要提示，绝不半词截断
    std::vector<int> widths;
    widths.reserve(items.size());
    size_t fit_count = 0;
    int total_w = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        int key_w = DisplayWidthUtf8(items[i].key) + 2; // [KEY]
        int lbl_w = items[i].label.empty() ? 0 : (1 + DisplayWidthUtf8(items[i].label));
        int item_w = key_w + lbl_w;
        int add_w = item_w + (fit_count > 0 ? sep_w : 0);
        if (total_w + add_w > max_cols) {
            if (fit_count == 0) {
                // 连第一项都放不下时退回安全截断
                std::string single = "[" + items[i].key + "] " + items[i].label;
                std::string clipped = TruncateUtf8Cols(single, max_cols);
                int cx = centered ? (col + std::max(0, (max_cols - DisplayWidthUtf8(clipped)) / 2)) : col;
                canvas.DrawTextRow(cx, term_row, clipped, theme.text_secondary, bg, false);
                return;
            }
            break;
        }
        widths.push_back(item_w);
        total_w += add_w;
        fit_count++;
    }

    int cur_x = centered ? (col + std::max(0, (max_cols - total_w) / 2)) : col;
    for (size_t i = 0; i < fit_count; ++i) {
        if (i > 0) {
            canvas.DrawTextRow(cur_x, term_row, sep, theme.text_muted, bg, false, StyleDim);
            cur_x += sep_w;
        }
        std::string key_tok = "[" + items[i].key + "]";
        canvas.DrawTextRow(cur_x, term_row, key_tok, theme.accent_primary, bg, false, StyleBold);
        cur_x += DisplayWidthUtf8(key_tok);
        if (!items[i].label.empty()) {
            std::string lbl = " " + items[i].label;
            canvas.DrawTextRow(cur_x, term_row, lbl, theme.text_secondary, bg, false, StyleDim);
            cur_x += DisplayWidthUtf8(lbl);
        }
    }
}

void DrawScrollBar(TerminalCanvas& canvas, int col, int start_row, int visible_rows,
                   int scroll_offset, int total_items, const UiTheme& theme, Pixel bg) {
    if (visible_rows <= 0 || total_items <= visible_rows) return;
    if (col < 0 || col >= canvas.GetWidth()) return;

    int max_scroll = std::max(1, total_items - visible_rows);
    int clamped_scroll = std::clamp(scroll_offset, 0, max_scroll);
    int thumb_h = std::max(1, (visible_rows * visible_rows) / total_items);
    if (thumb_h > visible_rows) thumb_h = visible_rows;
    int track_span = visible_rows - thumb_h;
    int thumb_top = (track_span > 0) ? ((clamped_scroll * track_span) / max_scroll) : 0;

    bool ascii = (canvas.GetResolvedBorderStyle() == BorderStyle::Ascii);
    const char* track_ch = ascii ? "|" : "\xE2\x94\x82"; // │
    const char* thumb_ch = ascii ? "#" : "\xE2\x94\x82"; // │ bold accent (guaranteed 1-col width)

    for (int i = 0; i < visible_rows; ++i) {
        int r = start_row + i;
        if (r < 0 || r >= canvas.GetTerminalRows()) continue;
        bool in_thumb = (i >= thumb_top && i < thumb_top + thumb_h);
        if (in_thumb) {
            canvas.DrawTextRow(col, r, thumb_ch, theme.accent_primary, bg, false, StyleBold);
        } else {
            canvas.DrawTextRow(col, r, track_ch, theme.border_subtle, bg, false, StyleDim);
        }
    }
}

int DrawBannerArt(TerminalCanvas& canvas, int col, int term_row, int max_cols,
                  const UiTheme& theme, Pixel bg) {
    static const char* kUnicodeArt[5] = {
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80 "
        "\xE2\x96\x80\xE2\x96\x80\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x84\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84    "
        "\xE2\x96\x84\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x84\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80 "
        "\xE2\x96\x84\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80",

        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88     "
        "  \xE2\x96\x88   "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88   \xE2\x96\x88    "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88     "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88    ",

        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80  "
        "  \xE2\x96\x88   "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88   \xE2\x96\x88    "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x88 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88     "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x88 "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80 ",

        "\xE2\x96\x88  \xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88     "
        "  \xE2\x96\x88   "
        "\xE2\x96\x88  \xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88   \xE2\x96\x88    "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88  \xE2\x96\x80\xE2\x96\x84 "
        "\xE2\x96\x88     "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88   \xE2\x96\x88 "
        "\xE2\x96\x88    ",

        "\xE2\x96\x80   \xE2\x96\x80 "
        "\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80 "
        "  \xE2\x96\x80   "
        "\xE2\x96\x80   \xE2\x96\x80 "
        "\xE2\x96\x80\xE2\x96\x84\xE2\x96\x84\xE2\x96\x84\xE2\x96\x80    "
        "\xE2\x96\x80   \xE2\x96\x80 "
        "\xE2\x96\x80   \xE2\x96\x80 "
        "\xE2\x96\x80\xE2\x96\x84\xE2\x96\x84\xE2\x96\x84\xE2\x96\x84 "
        "\xE2\x96\x80   \xE2\x96\x80 "
        "\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80  "
        "\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80\xE2\x96\x80"
    };

    static const char* kAsciiArt[5] = {
        "+===+ +==== ==+== +===+ .===.    .===. +===+ .==== .===. +===. +====",
        "|   | |       |   |   | |   |    |   | |   | |     |   | |   | |    ",
        "+==+' +===    |   +==+' |   |    |===| +==+' |     |===| |   | +=== ",
        "|  \\  |       |   |  \\  |   |    |   | |  \\  |     |   | |   | |    ",
        "'   ' '====   '   '   ' '==='    '   ' '   ' '==== '   ' '===' '===="
    };

    constexpr int kArtWidth = 68;
    if (max_cols < kArtWidth) {
        std::string title = "R E T R O   A R C A D E";
        std::string clipped = TruncateUtf8Cols(title, max_cols);
        int tx = col + std::max(0, (max_cols - DisplayWidthUtf8(clipped)) / 2);
        canvas.DrawTextRow(tx, term_row, clipped, theme.banner_rows[0], bg, false, StyleBold);
        return 1;
    }

    bool use_ascii = (canvas.GetResolvedBorderStyle() == BorderStyle::Ascii);
    const char* const* art = use_ascii ? kAsciiArt : kUnicodeArt;
    int ax = col + std::max(0, (max_cols - kArtWidth) / 2);
    for (int i = 0; i < 5; ++i) {
        canvas.DrawTextRow(ax, term_row + i, art[i], theme.banner_rows[i], bg, false, StyleBold);
    }
    return 5;
}

} // namespace ui
} // namespace retro
