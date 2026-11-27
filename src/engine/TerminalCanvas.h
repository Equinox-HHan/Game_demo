#pragma once

#include "Color.h"
#include <vector>
#include <string>

namespace retro {

// 原生文本图元：直接使用终端自身的矢量字体渲染，保证字迹 100% 清晰
struct TextGlyph {
    char ch = 0;          // 0 表示无文本覆盖 (使用半字符 TrueColor 像素渲染)
    Pixel fg{255, 255, 255};
    Pixel bg{0, 0, 0};
    bool transparent = true; // true 则背景继承底层像素颜色

    bool operator==(const TextGlyph& o) const {
        return ch == o.ch && fg == o.fg && bg == o.bg && transparent == o.transparent;
    }
    bool operator!=(const TextGlyph& o) const {
        return !(*this == o);
    }
};

class TerminalCanvas {
public:
    static constexpr int DEFAULT_WIDTH = 120;
    static constexpr int DEFAULT_HEIGHT = 80;

    TerminalCanvas(int width = DEFAULT_WIDTH, int height = DEFAULT_HEIGHT);

    int GetWidth() const { return width_; }
    int GetHeight() const { return height_; }
    int GetTerminalRows() const { return height_ / 2; }
    int GetTerminalCols() const { return width_; }

    // 动态自适应尺寸调整
    void Resize(int width, int height);

    void Clear(Pixel color = colors::Black);
    void SetPixel(int x, int y, Pixel color);
    Pixel GetPixel(int x, int y) const;

    // 基本绘图图元
    void DrawLine(int x0, int y0, int x1, int y1, Pixel color);
    void DrawRect(int x, int y, int w, int h, Pixel color);
    void FillRect(int x, int y, int w, int h, Pixel color);
    void DrawCircle(int xc, int yc, int r, Pixel color);
    void FillCircle(int xc, int yc, int r, Pixel color);

    // 原生清晰矢量字体渲染 (解决马赛克粗糙问题，100% 清晰可读)
    void DrawText(int x, int y, const std::string& text, Pixel color, bool transparent_bg = true);
    void DrawTextRow(int col, int term_row, const std::string& text, Pixel fg, Pixel bg = colors::Black, bool transparent_bg = true);

    // 差量刷新与终端输出
    void Present();
    void ForceRedraw();

    // Day 7: 全局复古调色盘热切支持
    void SetPalette(PaletteTheme theme);
    PaletteTheme GetPalette() const { return palette_; }

private:
    int width_;
    int height_;
    PaletteTheme palette_ = PaletteTheme::NES;
    std::vector<Pixel> front_buffer_;
    std::vector<Pixel> back_buffer_;
    std::vector<bool> front_buffer_valid_;

    // 原生文本层 (覆盖于半字符像素层之上)
    std::vector<TextGlyph> text_grid_;
    std::vector<TextGlyph> front_text_grid_;

    bool force_redraw_ = true;
    std::string output_buffer_;
};

} // namespace retro
