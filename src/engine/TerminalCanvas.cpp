#include "TerminalCanvas.h"

#include <cstdio>
#include <cmath>
#include <algorithm>
#include <cctype>

namespace retro {

TerminalCanvas::TerminalCanvas(int width, int height)
    : width_(width), height_(height) {
    if (height_ % 2 != 0) height_--;
    if (width_ < 20) width_ = 20;
    if (height_ < 10) height_ = 10;

    front_buffer_.assign(width_ * height_, colors::Black);
    back_buffer_.assign(width_ * height_, colors::Black);
    front_buffer_valid_.assign(width_ * height_, false);

    text_grid_.assign((height_ / 2) * width_, TextGlyph{});
    front_text_grid_.assign((height_ / 2) * width_, TextGlyph{});

    output_buffer_.reserve(65536);
}

void TerminalCanvas::Resize(int width, int height) {
    if (height % 2 != 0) height--;
    if (width < 20) width = 20;
    if (height < 10) height = 10;

    if (width_ == width && height_ == height) return;

    width_ = width;
    height_ = height;
    front_buffer_.assign(width_ * height_, colors::Black);
    back_buffer_.assign(width_ * height_, colors::Black);
    front_buffer_valid_.assign(width_ * height_, false);

    text_grid_.assign((height_ / 2) * width_, TextGlyph{});
    front_text_grid_.assign((height_ / 2) * width_, TextGlyph{});

    force_redraw_ = true;
}

void TerminalCanvas::Clear(Pixel color) {
    std::fill(back_buffer_.begin(), back_buffer_.end(), color);
    std::fill(text_grid_.begin(), text_grid_.end(), TextGlyph{});
}

void TerminalCanvas::SetPixel(int x, int y, Pixel color) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    back_buffer_[y * width_ + x] = color;
}

Pixel TerminalCanvas::GetPixel(int x, int y) const {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return colors::Black;
    return back_buffer_[y * width_ + x];
}

void TerminalCanvas::DrawLine(int x0, int y0, int x1, int y1, Pixel color) {
    int dx = std::abs(x1 - x0);
    int dy = -std::abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    while (true) {
        SetPixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void TerminalCanvas::DrawRect(int x, int y, int w, int h, Pixel color) {
    if (w <= 0 || h <= 0) return;
    DrawLine(x, y, x + w - 1, y, color);
    DrawLine(x, y + h - 1, x + w - 1, y + h - 1, color);
    DrawLine(x, y, x, y + h - 1, color);
    DrawLine(x + w - 1, y, x + w - 1, y + h - 1, color);
}

void TerminalCanvas::FillRect(int x, int y, int w, int h, Pixel color) {
    if (w <= 0 || h <= 0) return;
    int x_start = std::max(0, x);
    int x_end = std::min(width_, x + w);
    int y_start = std::max(0, y);
    int y_end = std::min(height_, y + h);

    for (int cy = y_start; cy < y_end; ++cy) {
        int row_offset = cy * width_;
        for (int cx = x_start; cx < x_end; ++cx) {
            back_buffer_[row_offset + cx] = color;
        }
    }
}

void TerminalCanvas::DrawCircle(int xc, int yc, int r, Pixel color) {
    if (r < 0) return;
    int x = 0;
    int y = r;
    int d = 3 - 2 * r;

    auto plot8 = [&](int cx, int cy, int px, int py) {
        SetPixel(cx + px, cy + py, color);
        SetPixel(cx - px, cy + py, color);
        SetPixel(cx + px, cy - py, color);
        SetPixel(cx - px, cy - py, color);
        SetPixel(cx + py, cy + px, color);
        SetPixel(cx - py, cy + px, color);
        SetPixel(cx + py, cy - px, color);
        SetPixel(cx - py, cy - px, color);
    };

    plot8(xc, yc, x, y);
    while (y >= x) {
        x++;
        if (d > 0) {
            y--;
            d = d + 4 * (x - y) + 10;
        } else {
            d = d + 4 * x + 6;
        }
        plot8(xc, yc, x, y);
    }
}

void TerminalCanvas::FillCircle(int xc, int yc, int r, Pixel color) {
    if (r < 0) return;
    int x_start = std::max(0, xc - r);
    int x_end = std::min(width_ - 1, xc + r);
    int y_start = std::max(0, yc - r);
    int y_end = std::min(height_ - 1, yc + r);

    int r2 = r * r;
    for (int y = y_start; y <= y_end; ++y) {
        int dy = y - yc;
        for (int x = x_start; x <= x_end; ++x) {
            int dx = x - xc;
            if (dx * dx + dy * dy <= r2) {
                SetPixel(x, y, color);
            }
        }
    }
}

void TerminalCanvas::DrawTextRow(int col, int term_row, const std::string& text, Pixel fg, Pixel bg, bool transparent_bg) {
    int cur_col = col;
    int max_rows = height_ / 2;
    for (size_t i = 0; i < text.size(); ) {
        unsigned char b = static_cast<unsigned char>(text[i]);
        if (b == '\n') {
            cur_col = col;
            term_row++;
            ++i;
            continue;
        }
        char glyph_ch = ' ';
        if (b < 0x80) {
            glyph_ch = (b >= 0x20 && b != 0x7F) ? static_cast<char>(b) : ' ';
            ++i;
        } else {
            // 按 UTF-8 首字节消费完整多字节序列，防止拆列或差量刷新输出残缺字节
            size_t seq_len = 1;
            if ((b & 0xE0) == 0xC0) seq_len = 2;
            else if ((b & 0xF0) == 0xE0) seq_len = 3;
            else if ((b & 0xF8) == 0xF0) seq_len = 4;
            i = std::min(text.size(), i + seq_len);
            glyph_ch = '*';
        }
        if (cur_col >= 0 && cur_col < width_ && term_row >= 0 && term_row < max_rows) {
            text_grid_[term_row * width_ + cur_col] = TextGlyph{glyph_ch, fg, bg, transparent_bg};
        }
        cur_col++;
    }
}

void TerminalCanvas::DrawText(int x, int y, const std::string& text, Pixel color, bool transparent_bg) {
    DrawTextRow(x, y / 2, text, color, colors::Black, transparent_bg);
}

void TerminalCanvas::ForceRedraw() {
    force_redraw_ = true;
    std::fill(front_buffer_valid_.begin(), front_buffer_valid_.end(), false);
}

void TerminalCanvas::SetPalette(PaletteTheme theme) {
    if (palette_ == theme) return;
    palette_ = theme;
    ForceRedraw();
}

void TerminalCanvas::Present() {
    output_buffer_.clear();

    int term_rows = height_ / 2;
    int term_cols = width_;

    int last_fg_r = -1, last_fg_g = -1, last_fg_b = -1;
    int last_bg_r = -1, last_bg_g = -1, last_bg_b = -1;
    int cursor_row = -1;
    int cursor_col = -1;

    for (int r = 0; r < term_rows; ++r) {
        int y_top = r * 2;
        int y_bottom = y_top + 1;
        int top_row_offset = y_top * width_;
        int bottom_row_offset = y_bottom * width_;
        int text_row_offset = r * width_;

        for (int c = 0; c < term_cols; ++c) {
            Pixel cur_top = ApplyPalette(back_buffer_[top_row_offset + c], palette_);
            Pixel cur_bottom = ApplyPalette(back_buffer_[bottom_row_offset + c], palette_);
            TextGlyph cur_text = text_grid_[text_row_offset + c];
            if (cur_text.ch != 0) {
                cur_text.fg = ApplyPalette(cur_text.fg, palette_);
                cur_text.bg = ApplyPalette(cur_text.bg, palette_);
            }

            bool top_valid = front_buffer_valid_[top_row_offset + c];
            bool bottom_valid = front_buffer_valid_[bottom_row_offset + c];

            Pixel prev_top = front_buffer_[top_row_offset + c];
            Pixel prev_bottom = front_buffer_[bottom_row_offset + c];
            TextGlyph prev_text = front_text_grid_[text_row_offset + c];

            bool needs_update = force_redraw_ || !top_valid || !bottom_valid ||
                                cur_text != prev_text ||
                                (cur_text.ch == 0 && (cur_top != prev_top || cur_bottom != prev_bottom)) ||
                                (cur_text.ch != 0 && cur_text.transparent && (cur_top != prev_top));

            if (needs_update) {
                int target_row = r + 1;
                int target_col = c + 1;

                // 移动光标
                if (cursor_row != target_row || cursor_col != target_col) {
                    output_buffer_ += "\033[";
                    output_buffer_ += std::to_string(target_row);
                    output_buffer_ += ";";
                    output_buffer_ += std::to_string(target_col);
                    output_buffer_ += "H";
                    cursor_row = target_row;
                    cursor_col = target_col;
                }

                if (cur_text.ch != 0) {
                    // 原生超清矢量文本渲染
                    if (cur_text.fg.r != last_fg_r || cur_text.fg.g != last_fg_g || cur_text.fg.b != last_fg_b) {
                        output_buffer_ += "\033[38;2;";
                        output_buffer_ += std::to_string(cur_text.fg.r);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_text.fg.g);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_text.fg.b);
                        output_buffer_ += "m";
                        last_fg_r = cur_text.fg.r;
                        last_fg_g = cur_text.fg.g;
                        last_fg_b = cur_text.fg.b;
                    }

                    Pixel bg_color = cur_text.transparent ? cur_top : cur_text.bg;
                    if (bg_color.r != last_bg_r || bg_color.g != last_bg_g || bg_color.b != last_bg_b) {
                        output_buffer_ += "\033[48;2;";
                        output_buffer_ += std::to_string(bg_color.r);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(bg_color.g);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(bg_color.b);
                        output_buffer_ += "m";
                        last_bg_r = bg_color.r;
                        last_bg_g = bg_color.g;
                        last_bg_b = bg_color.b;
                    }

                    output_buffer_ += cur_text.ch;
                } else {
                    // 半字符 TrueColor 像素渲染 (▀)
                    if (cur_top.r != last_fg_r || cur_top.g != last_fg_g || cur_top.b != last_fg_b) {
                        output_buffer_ += "\033[38;2;";
                        output_buffer_ += std::to_string(cur_top.r);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_top.g);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_top.b);
                        output_buffer_ += "m";
                        last_fg_r = cur_top.r;
                        last_fg_g = cur_top.g;
                        last_fg_b = cur_top.b;
                    }

                    if (cur_bottom.r != last_bg_r || cur_bottom.g != last_bg_g || cur_bottom.b != last_bg_b) {
                        output_buffer_ += "\033[48;2;";
                        output_buffer_ += std::to_string(cur_bottom.r);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_bottom.g);
                        output_buffer_ += ";";
                        output_buffer_ += std::to_string(cur_bottom.b);
                        output_buffer_ += "m";
                        last_bg_r = cur_bottom.r;
                        last_bg_g = cur_bottom.g;
                        last_bg_b = cur_bottom.b;
                    }

                    output_buffer_ += "\xE2\x96\x80";
                }

                cursor_col++;

                front_buffer_[top_row_offset + c] = cur_top;
                front_buffer_[bottom_row_offset + c] = cur_bottom;
                front_text_grid_[text_row_offset + c] = cur_text;
                front_buffer_valid_[top_row_offset + c] = true;
                front_buffer_valid_[bottom_row_offset + c] = true;
            }
        }
    }

    if (!output_buffer_.empty()) {
        output_buffer_ += "\033[0m";
        std::fwrite(output_buffer_.data(), 1, output_buffer_.size(), stdout);
        std::fflush(stdout);
    }

    force_redraw_ = false;
}

} // namespace retro
