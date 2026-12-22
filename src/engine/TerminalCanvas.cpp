#include "TerminalCanvas.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace retro {

namespace {

std::atomic<int> g_pending_shake_intensity{0};
std::atomic<int> g_pending_shake_ms{0};

inline uint8_t NormalizeTextStyle(uint8_t style) {
    uint8_t clean = static_cast<uint8_t>(style & (StyleBold | StyleDim | StyleItalic | StyleUnderline));
    if ((clean & StyleBold) && (clean & StyleDim)) {
        clean = static_cast<uint8_t>(clean & ~StyleDim);
    }
    return clean;
}

// 解码一个 UTF-8 字符，返回字节长度与 Unicode 码点
size_t DecodeUtf8Codepoint(const std::string& text, size_t idx, uint32_t& cp) {
    if (idx >= text.size()) {
        cp = 0;
        return 0;
    }
    unsigned char b0 = static_cast<unsigned char>(text[idx]);
    if (b0 < 0x80) {
        cp = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0 && idx + 1 < text.size()) {
        unsigned char b1 = static_cast<unsigned char>(text[idx + 1]);
        if ((b1 & 0xC0) == 0x80) {
            cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
            return 2;
        }
    } else if ((b0 & 0xF0) == 0xE0 && idx + 2 < text.size()) {
        unsigned char b1 = static_cast<unsigned char>(text[idx + 1]);
        unsigned char b2 = static_cast<unsigned char>(text[idx + 2]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
            return 3;
        }
    } else if ((b0 & 0xF8) == 0xF0 && idx + 3 < text.size()) {
        unsigned char b1 = static_cast<unsigned char>(text[idx + 1]);
        unsigned char b2 = static_cast<unsigned char>(text[idx + 2]);
        unsigned char b3 = static_cast<unsigned char>(text[idx + 3]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
            return 4;
        }
    }
    cp = '?';
    return 1;
}

// 判定 Unicode 码点在等宽终端中是否占据 2 列（CJK / 全角符号 / 常用宽图形）
bool IsWideCodepoint(uint32_t cp) {
    if (cp < 0x1100) return false;
    return (cp >= 0x1100 && cp <= 0x115F) ||
           cp == 0x2329 || cp == 0x232A ||
           (cp >= 0x2E80 && cp <= 0x303E) ||
           (cp >= 0x3040 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE10 && cp <= 0xFE19) ||
           (cp >= 0xFE30 && cp <= 0xFE6F) ||
           (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) ||
           (cp >= 0x20000 && cp <= 0x2FFFD) ||
           (cp >= 0x30000 && cp <= 0x3FFFD);
}

Pixel ApplyScanlineDim(Pixel c) {
    return Pixel{
        static_cast<uint8_t>((static_cast<int>(c.r) * 84) / 100),
        static_cast<uint8_t>((static_cast<int>(c.g) * 84) / 100),
        static_cast<uint8_t>((static_cast<int>(c.b) * 84) / 100)
    };
}

} // namespace

BorderStyle NextBorderStyle(BorderStyle style) {
    int next = (static_cast<int>(style) + 1) % 4;
    return static_cast<BorderStyle>(next);
}

std::string BorderStyleToString(BorderStyle style) {
    switch (style) {
        case BorderStyle::Auto:    return "auto";
        case BorderStyle::Rounded: return "rounded";
        case BorderStyle::Sharp:   return "sharp";
        case BorderStyle::Ascii:   return "ascii";
    }
    return "auto";
}

BorderStyle BorderStyleFromString(const std::string& raw) {
    std::string lower = raw;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "rounded" || lower == "round" || lower == "unicode") {
        return BorderStyle::Rounded;
    }
    if (lower == "sharp" || lower == "box" || lower == "square") {
        return BorderStyle::Sharp;
    }
    if (lower == "ascii" || lower == "plain" || lower == "compat") {
        return BorderStyle::Ascii;
    }
    return BorderStyle::Auto;
}

std::string BorderStyleDisplayName(BorderStyle style, bool zh) {
    switch (style) {
        case BorderStyle::Auto:    return zh ? "自动 (Auto)" : "AUTO";
        case BorderStyle::Rounded: return zh ? "圆角 Unicode (╭─╮)" : "ROUNDED (╭─╮)";
        case BorderStyle::Sharp:   return zh ? "直角 Unicode (┌─┐)" : "SHARP (┌─┐)";
        case BorderStyle::Ascii:   return zh ? "纯 ASCII (+-+)" : "ASCII (+-+)";
    }
    return zh ? "自动 (Auto)" : "AUTO";
}

bool IsAmbiguousIconCodepoint(uint32_t cp) {
    // 常见东亚模糊宽几何/星形符号，在中日韩终端中容易与紧邻文字重叠
    return cp == 0x2605 || cp == 0x2606 || // ★ ☆
           cp == 0x25CF || cp == 0x25CB || // ● ○
           cp == 0x25C6 || cp == 0x25C7 || // ◆ ◇
           cp == 0x25B2 || cp == 0x25B6 || // ▲ ▶
           cp == 0x25B8 || cp == 0x25BC;   // ▸ ▼
}

int DisplayWidthUtf8(const std::string& text) {
    int cols = 0;
    for (size_t i = 0; i < text.size(); ) {
        uint32_t cp = 0;
        size_t len = DecodeUtf8Codepoint(text, i, cp);
        if (len == 0) break;
        i += len;
        if (cp == '\n' || cp == '\r') continue;
        cols += IsWideCodepoint(cp) ? 2 : 1;
    }
    return cols;
}

std::string TruncateUtf8Cols(const std::string& text, int max_cols) {
    if (max_cols <= 0) return "";
    if (DisplayWidthUtf8(text) <= max_cols) return text;
    if (max_cols <= 3) {
        return std::string(static_cast<size_t>(max_cols), '.');
    }

    int target_cols = max_cols - 3;
    int cur_cols = 0;
    std::string out;
    out.reserve(text.size());

    for (size_t i = 0; i < text.size(); ) {
        uint32_t cp = 0;
        size_t len = DecodeUtf8Codepoint(text, i, cp);
        if (len == 0) break;
        int w = IsWideCodepoint(cp) ? 2 : 1;
        if (cur_cols + w > target_cols) {
            break;
        }
        out.append(text, i, len);
        cur_cols += w;
        i += len;
    }
    out += "...";
    return out;
}

std::vector<std::string> WrapUtf8ByCols(const std::string& text, int max_cols, int max_lines) {
    std::vector<std::string> lines;
    if (max_cols <= 0 || max_lines <= 0 || text.empty()) return lines;

    size_t i = 0;
    while (i < text.size() && static_cast<int>(lines.size()) < max_lines) {
        const bool is_last_line = (static_cast<int>(lines.size()) + 1 == max_lines);
        if (is_last_line) {
            std::string rest = text.substr(i);
            lines.push_back(TruncateUtf8Cols(rest, max_cols));
            break;
        }

        std::string cur;
        int cur_cols = 0;
        while (i < text.size()) {
            uint32_t cp = 0;
            size_t len = DecodeUtf8Codepoint(text, i, cp);
            if (len == 0) break;
            if (cp == '\n' || cp == '\r') {
                i += len;
                break;
            }
            int w = IsWideCodepoint(cp) ? 2 : 1;
            if (cur_cols + w > max_cols) {
                if (cur.empty()) {
                    // Single wide glyph wider than max_cols: advance safely to avoid infinite loop
                    cur.append(text, i, len);
                    i += len;
                }
                break;
            }
            cur.append(text, i, len);
            cur_cols += w;
            i += len;
        }
        lines.push_back(std::move(cur));
    }
    return lines;
}

void TerminalCanvas::RequestGlobalShake(int intensity_px, float duration_sec) {
    if (intensity_px <= 0 || duration_sec <= 0.0f) return;
    int ms = static_cast<int>(duration_sec * 1000.0f);
    int prev_int = g_pending_shake_intensity.load(std::memory_order_relaxed);
    if (intensity_px >= prev_int) {
        g_pending_shake_intensity.store(intensity_px, std::memory_order_relaxed);
    }
    int prev_ms = g_pending_shake_ms.load(std::memory_order_relaxed);
    if (ms > prev_ms) {
        g_pending_shake_ms.store(ms, std::memory_order_relaxed);
    }
}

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

void TerminalCanvas::BlendPixel(int x, int y, Pixel tint, uint8_t alpha_pct) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    if (alpha_pct > 100) alpha_pct = 100;
    const int a = static_cast<int>(alpha_pct);
    const int inv = 100 - a;
    Pixel& dst = back_buffer_[y * width_ + x];
    dst.r = static_cast<uint8_t>((static_cast<int>(dst.r) * inv + static_cast<int>(tint.r) * a) / 100);
    dst.g = static_cast<uint8_t>((static_cast<int>(dst.g) * inv + static_cast<int>(tint.g) * a) / 100);
    dst.b = static_cast<uint8_t>((static_cast<int>(dst.b) * inv + static_cast<int>(tint.b) * a) / 100);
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

    // 同步清理覆盖区域内的底层文本图层，防止弹窗/覆盖层与背景文字重叠乱码
    ClearTextRect(x, y, w, h);
}

void TerminalCanvas::ClearTextRect(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    int x_start = std::max(0, x);
    int x_end = std::min(width_, x + w);
    int y_start = std::max(0, y);
    int y_end = std::min(height_, y + h);
    if (x_start >= x_end || y_start >= y_end) return;

    int max_rows = height_ / 2;
    int row_start = std::clamp(y_start / 2, 0, max_rows - 1);
    int row_end = std::clamp((y_end - 1) / 2, 0, max_rows - 1);

    for (int r = row_start; r <= row_end; ++r) {
        for (int c = x_start; c < x_end; ++c) {
            ClearTextCellPair(r, c);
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

void TerminalCanvas::ClearTextCellPair(int term_row, int col) {
    int max_rows = height_ / 2;
    if (term_row < 0 || term_row >= max_rows || col < 0 || col >= width_) return;

    int row_offset = term_row * width_;
    TextGlyph& cell = text_grid_[row_offset + col];
    if (cell.width == 2 && col + 1 < width_) {
        text_grid_[row_offset + col + 1] = TextGlyph{};
    } else if (cell.is_continuation && col - 1 >= 0) {
        text_grid_[row_offset + col - 1] = TextGlyph{};
    }
    cell = TextGlyph{};
}

void TerminalCanvas::DrawTextRow(int col, int term_row, const std::string& text,
                                 Pixel fg, Pixel bg, bool transparent_bg, uint8_t style) {
    int cur_col = col;
    int max_rows = height_ / 2;
    uint8_t norm_style = NormalizeTextStyle(style);

    for (size_t i = 0; i < text.size(); ) {
        uint32_t cp = 0;
        size_t seq_len = DecodeUtf8Codepoint(text, i, cp);
        if (seq_len == 0) break;

        if (cp == '\n') {
            cur_col = col;
            term_row++;
            i += seq_len;
            continue;
        }
        if (cp == '\r') {
            i += seq_len;
            continue;
        }

        uint8_t glyph_w = IsWideCodepoint(cp) ? 2 : 1;

        if (term_row >= 0 && term_row < max_rows) {
            if (glyph_w == 1) {
                if (cur_col >= 0 && cur_col < width_) {
                    ClearTextCellPair(term_row, cur_col);
                    TextGlyph g;
                    if (cp < 0x80) {
                        char ch = (cp >= 0x20 && cp != 0x7F) ? static_cast<char>(cp) : ' ';
                        g.utf8[0] = ch;
                        g.utf8[1] = '\0';
                    } else {
                        size_t copy_len = std::min<size_t>(seq_len, 4);
                        std::memcpy(g.utf8, text.data() + i, copy_len);
                        g.utf8[copy_len] = '\0';
                    }
                    g.width = 1;
                    g.is_continuation = false;
                    g.fg = fg;
                    g.bg = bg;
                    g.transparent = transparent_bg;
                    g.style = norm_style;
                    text_grid_[term_row * width_ + cur_col] = g;
                }
            } else {
                // 双列宽字符必须完整落入 [0, width_ - 1] 两列内，防止右边界拆字错位
                if (cur_col >= 0 && cur_col + 1 < width_) {
                    ClearTextCellPair(term_row, cur_col);
                    ClearTextCellPair(term_row, cur_col + 1);

                    TextGlyph lead;
                    size_t copy_len = std::min<size_t>(seq_len, 4);
                    std::memcpy(lead.utf8, text.data() + i, copy_len);
                    lead.utf8[copy_len] = '\0';
                    lead.width = 2;
                    lead.is_continuation = false;
                    lead.fg = fg;
                    lead.bg = bg;
                    lead.transparent = transparent_bg;
                    lead.style = norm_style;

                    TextGlyph trail;
                    trail.utf8[0] = '\0';
                    trail.width = 0;
                    trail.is_continuation = true;
                    trail.fg = fg;
                    trail.bg = bg;
                    trail.transparent = transparent_bg;
                    trail.style = norm_style;

                    text_grid_[term_row * width_ + cur_col] = lead;
                    text_grid_[term_row * width_ + cur_col + 1] = trail;
                }
            }
        }

        cur_col += glyph_w;
        i += seq_len;
    }
}

void TerminalCanvas::DrawText(int x, int y, const std::string& text, Pixel color,
                              bool transparent_bg, uint8_t style) {
    DrawTextRow(x, y / 2, text, color, colors::Black, transparent_bg, style);
}

TextGlyph TerminalCanvas::GetTextGlyph(int col, int term_row) const {
    int max_rows = height_ / 2;
    if (col < 0 || col >= width_ || term_row < 0 || term_row >= max_rows) {
        return TextGlyph{};
    }
    return text_grid_[term_row * width_ + col];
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

void TerminalCanvas::SetBorderStyle(BorderStyle style) {
    if (border_style_ == style) return;
    border_style_ = style;
    ForceRedraw();
}

void TerminalCanvas::SetAutoUnicodeRounded(bool supported) {
    if (auto_unicode_rounded_ == supported) return;
    auto_unicode_rounded_ = supported;
    if (border_style_ == BorderStyle::Auto) {
        ForceRedraw();
    }
}

BorderStyle TerminalCanvas::GetResolvedBorderStyle() const {
    if (border_style_ != BorderStyle::Auto) {
        return border_style_;
    }
    return auto_unicode_rounded_ ? BorderStyle::Rounded : BorderStyle::Ascii;
}

void TerminalCanvas::SetRawPassthrough(bool enabled) {
    if (raw_passthrough_ == enabled) return;
    raw_passthrough_ = enabled;
    ForceRedraw();
}

void TerminalCanvas::SetScanlines(bool enabled) {
    if (scanlines_enabled_ == enabled) return;
    scanlines_enabled_ = enabled;
    ForceRedraw();
}

void TerminalCanvas::TriggerShake(int intensity_px, float duration_sec) {
    if (intensity_px <= 0 || duration_sec <= 0.0f) return;
    shake_intensity_ = std::max(shake_intensity_, std::min(intensity_px, 4));
    shake_duration_ = std::max(shake_duration_, duration_sec);
    shake_timer_ = std::max(shake_timer_, duration_sec);
}

void TerminalCanvas::UpdateEffects(float dt) {
    // 消费来自游戏逻辑的全局震屏请求
    int req_ms = g_pending_shake_ms.exchange(0, std::memory_order_relaxed);
    int req_int = g_pending_shake_intensity.exchange(0, std::memory_order_relaxed);
    if (req_ms > 0 && req_int > 0) {
        TriggerShake(req_int, static_cast<float>(req_ms) / 1000.0f);
    }

    if (shake_timer_ > 0.0f) {
        shake_timer_ -= dt;
        if (shake_timer_ <= 0.0f) {
            shake_timer_ = 0.0f;
            shake_duration_ = 0.0f;
            shake_intensity_ = 0;
            shake_x_ = 0;
            shake_y_ = 0;
        } else {
            // 轻量 xorshift32 生成低振幅衰减偏移
            shake_rng_ ^= shake_rng_ << 13;
            shake_rng_ ^= shake_rng_ >> 17;
            shake_rng_ ^= shake_rng_ << 5;
            float decay = (shake_duration_ > 0.0f) ? (shake_timer_ / shake_duration_) : 1.0f;
            int mag = std::max(1, static_cast<int>(std::ceil(shake_intensity_ * decay)));
            int span = mag * 2 + 1;
            shake_x_ = static_cast<int>(shake_rng_ % span) - mag;
            shake_y_ = static_cast<int>((shake_rng_ >> 8) % span) - mag;
        }
    }
}

void TerminalCanvas::BuildPresentBuffer(bool commit_front) {
    output_buffer_.clear();

    int term_rows = height_ / 2;
    int term_cols = width_;

    int last_fg_r = -1, last_fg_g = -1, last_fg_b = -1;
    int last_bg_r = -1, last_bg_g = -1, last_bg_b = -1;
    uint8_t last_style = StyleNone;
    int cursor_row = -1;
    int cursor_col = -1;

    auto mapPixel = [&](Pixel p) -> Pixel {
        return raw_passthrough_ ? p : ApplyPalette(p, palette_);
    };

    auto samplePixel = [&](int x, int y) -> Pixel {
        int sx = x - shake_x_;
        int sy = y - shake_y_;
        if (sx < 0 || sx >= width_ || sy < 0 || sy >= height_) {
            return colors::Black;
        }
        return back_buffer_[sy * width_ + sx];
    };

    for (int r = 0; r < term_rows; ++r) {
        int y_top = r * 2;
        int y_bottom = y_top + 1;
        int top_row_offset = y_top * width_;
        int bottom_row_offset = y_bottom * width_;
        int text_row_offset = r * width_;

        for (int c = 0; c < term_cols; ++c) {
            Pixel cur_top = mapPixel(samplePixel(c, y_top));
            Pixel cur_bottom = mapPixel(samplePixel(c, y_bottom));
            if (scanlines_enabled_ && !raw_passthrough_) {
                cur_bottom = ApplyScanlineDim(cur_bottom);
            }

            TextGlyph cur_text = text_grid_[text_row_offset + c];
            if (cur_text.HasText()) {
                cur_text.fg = mapPixel(cur_text.fg);
                cur_text.bg = mapPixel(cur_text.bg);
                cur_text.style = NormalizeTextStyle(cur_text.style);
            }

            // 宽字符右半占位列已由左侧首列统一绘制与更新
            if (cur_text.is_continuation) {
                if (commit_front) {
                    front_buffer_[top_row_offset + c] = cur_top;
                    front_buffer_[bottom_row_offset + c] = cur_bottom;
                    front_text_grid_[text_row_offset + c] = cur_text;
                    front_buffer_valid_[top_row_offset + c] = true;
                    front_buffer_valid_[bottom_row_offset + c] = true;
                }
                continue;
            }

            bool top_valid = front_buffer_valid_[top_row_offset + c];
            bool bottom_valid = front_buffer_valid_[bottom_row_offset + c];

            Pixel prev_top = front_buffer_[top_row_offset + c];
            Pixel prev_bottom = front_buffer_[bottom_row_offset + c];
            TextGlyph prev_text = front_text_grid_[text_row_offset + c];

            bool needs_update = force_redraw_ || !top_valid || !bottom_valid ||
                                cur_text != prev_text ||
                                (!cur_text.HasText() && (cur_top != prev_top || cur_bottom != prev_bottom)) ||
                                (cur_text.HasText() && cur_text.transparent && (cur_top != prev_top));

            // 双列宽字符同时检查右半格脏状态，防止局部刷新漏刷右半格
            if (!needs_update && cur_text.width == 2 && c + 1 < term_cols) {
                bool r_valid = front_buffer_valid_[top_row_offset + c + 1] &&
                               front_buffer_valid_[bottom_row_offset + c + 1];
                TextGlyph cur_right = text_grid_[text_row_offset + c + 1];
                if (cur_right.HasText()) {
                    cur_right.fg = mapPixel(cur_right.fg);
                    cur_right.bg = mapPixel(cur_right.bg);
                    cur_right.style = NormalizeTextStyle(cur_right.style);
                }
                if (!r_valid || cur_right != front_text_grid_[text_row_offset + c + 1]) {
                    needs_update = true;
                }
            }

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

                // v1.4.0: 严格 ANSI SGR 状态差分（从样式文本切回 ▀ 像素或关闭任一样式位时强制发射 \033[0m 并失效颜色缓存）
                uint8_t cur_style = cur_text.HasText() ? cur_text.style : StyleNone;
                if ((last_style & ~cur_style) != 0) {
                    output_buffer_ += "\033[0m";
                    last_fg_r = last_fg_g = last_fg_b = -1;
                    last_bg_r = last_bg_g = last_bg_b = -1;
                    last_style = StyleNone;
                }
                uint8_t added_style = static_cast<uint8_t>(cur_style & ~last_style);
                if (added_style != 0) {
                    output_buffer_ += "\033[";
                    bool first_code = true;
                    auto appendSgr = [&](const char* code) {
                        if (!first_code) output_buffer_ += ';';
                        output_buffer_ += code;
                        first_code = false;
                    };
                    if (added_style & StyleBold) appendSgr("1");
                    if (added_style & StyleDim) appendSgr("2");
                    if (added_style & StyleItalic) appendSgr("3");
                    if (added_style & StyleUnderline) appendSgr("4");
                    output_buffer_ += 'm';
                    last_style = cur_style;
                }

                if (cur_text.HasText()) {
                    // 原生超清矢量文本渲染（支持 ASCII 与 UTF-8 CJK 宽字符）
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

                    output_buffer_ += cur_text.utf8;
                    if (cur_text.width == 2 || static_cast<unsigned char>(cur_text.utf8[0]) >= 0x80) {
                        // 宽字符及非 ASCII 符号（含框线 ╭─╮ 与东亚模糊宽字符如 α）输出后强制重定位光标，消除列宽漂移
                        cursor_col = -1;
                    } else {
                        cursor_col += 1;
                    }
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
                    cursor_col++;
                }

                if (commit_front) {
                    front_buffer_[top_row_offset + c] = cur_top;
                    front_buffer_[bottom_row_offset + c] = cur_bottom;
                    front_text_grid_[text_row_offset + c] = cur_text;
                    front_buffer_valid_[top_row_offset + c] = true;
                    front_buffer_valid_[bottom_row_offset + c] = true;
                }
            }
        }
    }

    if (!output_buffer_.empty()) {
        output_buffer_ += "\033[0m";
    }
    if (commit_front) {
        force_redraw_ = false;
    }
}

void TerminalCanvas::Present() {
    BuildPresentBuffer(true);
    if (!output_buffer_.empty()) {
        std::fwrite(output_buffer_.data(), 1, output_buffer_.size(), stdout);
        std::fflush(stdout);
    }
}

std::string TerminalCanvas::RenderToAnsiStringForTest(bool commit_front) {
    BuildPresentBuffer(commit_front);
    return output_buffer_;
}

} // namespace retro
