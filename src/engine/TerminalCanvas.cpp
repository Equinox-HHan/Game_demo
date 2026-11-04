#include "TerminalCanvas.h"

#include <cstdio>
#include <cmath>
#include <algorithm>
#include <cctype>

namespace retro {

namespace {

// 3x5 compact bitmap font for characters
// Each character is represented by 5 rows, each row has 3 bits (bits 2..0)
struct Glyph {
    char c;
    uint8_t rows[5];
};

const Glyph FONT_MAP[] = {
    {'0', {0b111, 0b101, 0b101, 0b101, 0b111}},
    {'1', {0b010, 0b110, 0b010, 0b010, 0b111}},
    {'2', {0b111, 0b001, 0b111, 0b100, 0b111}},
    {'3', {0b111, 0b001, 0b111, 0b001, 0b111}},
    {'4', {0b101, 0b101, 0b111, 0b001, 0b001}},
    {'5', {0b111, 0b100, 0b111, 0b001, 0b111}},
    {'6', {0b111, 0b100, 0b111, 0b101, 0b111}},
    {'7', {0b111, 0b001, 0b010, 0b010, 0b010}},
    {'8', {0b111, 0b101, 0b111, 0b101, 0b111}},
    {'9', {0b111, 0b101, 0b111, 0b001, 0b111}},
    {'A', {0b010, 0b101, 0b111, 0b101, 0b101}},
    {'B', {0b110, 0b101, 0b110, 0b101, 0b110}},
    {'C', {0b011, 0b100, 0b100, 0b100, 0b011}},
    {'D', {0b110, 0b101, 0b101, 0b101, 0b110}},
    {'E', {0b111, 0b100, 0b110, 0b100, 0b111}},
    {'F', {0b111, 0b100, 0b110, 0b100, 0b100}},
    {'G', {0b011, 0b100, 0b101, 0b101, 0b011}},
    {'H', {0b101, 0b101, 0b111, 0b101, 0b101}},
    {'I', {0b111, 0b010, 0b010, 0b010, 0b111}},
    {'J', {0b001, 0b001, 0b001, 0b101, 0b010}},
    {'K', {0b101, 0b110, 0b100, 0b110, 0b101}},
    {'L', {0b100, 0b100, 0b100, 0b100, 0b111}},
    {'M', {0b101, 0b111, 0b101, 0b101, 0b101}},
    {'N', {0b110, 0b101, 0b101, 0b101, 0b101}},
    {'O', {0b010, 0b101, 0b101, 0b101, 0b010}},
    {'P', {0b110, 0b101, 0b110, 0b100, 0b100}},
    {'Q', {0b010, 0b101, 0b101, 0b110, 0b011}},
    {'R', {0b110, 0b101, 0b110, 0b101, 0b101}},
    {'S', {0b011, 0b100, 0b010, 0b001, 0b110}},
    {'T', {0b111, 0b010, 0b010, 0b010, 0b010}},
    {'U', {0b101, 0b101, 0b101, 0b101, 0b111}},
    {'V', {0b101, 0b101, 0b101, 0b101, 0b010}},
    {'W', {0b101, 0b101, 0b101, 0b111, 0b101}},
    {'X', {0b101, 0b101, 0b010, 0b101, 0b101}},
    {'Y', {0b101, 0b101, 0b010, 0b010, 0b010}},
    {'Z', {0b111, 0b001, 0b010, 0b100, 0b111}},
    {':', {0b000, 0b010, 0b000, 0b010, 0b000}},
    {'-', {0b000, 0b000, 0b111, 0b000, 0b000}},
    {'+', {0b000, 0b010, 0b111, 0b010, 0b000}},
    {'!', {0b010, 0b010, 0b010, 0b000, 0b010}},
    {'?', {0b110, 0b001, 0b010, 0b000, 0b010}},
    {'.', {0b000, 0b000, 0b000, 0b000, 0b010}},
    {'/', {0b001, 0b001, 0b010, 0b100, 0b100}},
    {'#', {0b010, 0b111, 0b010, 0b111, 0b010}},
    {'%', {0b101, 0b001, 0b010, 0b100, 0b101}},
    {'x', {0b101, 0b101, 0b010, 0b101, 0b101}},
    {'X', {0b101, 0b101, 0b010, 0b101, 0b101}}
};

const uint8_t* GetGlyphRows(char c) {
    char upper = (char)std::toupper((unsigned char)c);
    for (const auto& g : FONT_MAP) {
        if (g.c == upper) return g.rows;
    }
    return nullptr;
}

} // namespace

TerminalCanvas::TerminalCanvas(int width, int height)
    : width_(width), height_(height) {
    if (height_ % 2 != 0) height_--;
    if (width_ < 20) width_ = 20;
    if (height_ < 10) height_ = 10;

    front_buffer_.assign(width_ * height_, colors::Black);
    back_buffer_.assign(width_ * height_, colors::Black);
    front_buffer_valid_.assign(width_ * height_, false);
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
    force_redraw_ = true;
}

void TerminalCanvas::Clear(Pixel color) {
    std::fill(back_buffer_.begin(), back_buffer_.end(), color);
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

void TerminalCanvas::DrawChar(int x, int y, char c, Pixel color) {
    const uint8_t* rows = GetGlyphRows(c);
    if (!rows) return;

    for (int r = 0; r < 5; ++r) {
        uint8_t row_bits = rows[r];
        if (row_bits & 0b100) SetPixel(x + 0, y + r, color);
        if (row_bits & 0b010) SetPixel(x + 1, y + r, color);
        if (row_bits & 0b001) SetPixel(x + 2, y + r, color);
    }
}

void TerminalCanvas::DrawText(int x, int y, const std::string& text, Pixel color) {
    int cur_x = x;
    for (char c : text) {
        if (c == '\n') {
            cur_x = x;
            y += 6;
            continue;
        }
        if (c == ' ') {
            cur_x += 4;
            continue;
        }
        DrawChar(cur_x, y, c, color);
        cur_x += 4;
    }
}

void TerminalCanvas::ForceRedraw() {
    force_redraw_ = true;
    std::fill(front_buffer_valid_.begin(), front_buffer_valid_.end(), false);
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

        for (int c = 0; c < term_cols; ++c) {
            Pixel cur_top = back_buffer_[top_row_offset + c];
            Pixel cur_bottom = back_buffer_[bottom_row_offset + c];

            bool top_valid = front_buffer_valid_[top_row_offset + c];
            bool bottom_valid = front_buffer_valid_[bottom_row_offset + c];

            Pixel prev_top = front_buffer_[top_row_offset + c];
            Pixel prev_bottom = front_buffer_[bottom_row_offset + c];

            bool needs_update = force_redraw_ || !top_valid || !bottom_valid ||
                                cur_top != prev_top || cur_bottom != prev_bottom;

            if (needs_update) {
                int target_row = r + 1;
                int target_col = c + 1;

                // Move cursor if not contiguous
                if (cursor_row != target_row || cursor_col != target_col) {
                    output_buffer_ += "\033[";
                    output_buffer_ += std::to_string(target_row);
                    output_buffer_ += ";";
                    output_buffer_ += std::to_string(target_col);
                    output_buffer_ += "H";
                    cursor_row = target_row;
                    cursor_col = target_col;
                }

                // Update Foreground (top pixel)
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

                // Update Background (bottom pixel)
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

                // Half block character: UTF-8 ▀
                output_buffer_ += "\xE2\x96\x80";

                cursor_col++;

                front_buffer_[top_row_offset + c] = cur_top;
                front_buffer_[bottom_row_offset + c] = cur_bottom;
                front_buffer_valid_[top_row_offset + c] = true;
                front_buffer_valid_[bottom_row_offset + c] = true;
            }
        }
    }

    if (!output_buffer_.empty()) {
        output_buffer_ += "\033[0m"; // Reset styles to prevent bleeding
        std::fwrite(output_buffer_.data(), 1, output_buffer_.size(), stdout);
        std::fflush(stdout);
    }

    force_redraw_ = false;
}

} // namespace retro
