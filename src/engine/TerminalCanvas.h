#pragma once

#include "Color.h"
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace retro {

// v1.4.0: ANSI SGR 文本样式位掩码（Bold 与 Dim 互斥，若同时置位则 Bold 优先）
enum TextStyle : uint8_t {
    StyleNone      = 0,
    StyleBold      = 1 << 0, // ANSI SGR 1
    StyleDim       = 1 << 1, // ANSI SGR 2
    StyleItalic    = 1 << 2, // ANSI SGR 3
    StyleUnderline = 1 << 3  // ANSI SGR 4
};

// v1.4.0: 统一边框字符集风格（设备本地持久化，不上云）
enum class BorderStyle : uint8_t {
    Auto    = 0, // 现代 UTF-8 终端自动解析为 Rounded，传统光栅 conhost / dumb TERM 自动降级 Ascii
    Rounded = 1, // ╭ ─ ╮ │ ╰ ╯ ├ ┤
    Sharp   = 2, // ┌ ─ ┐ │ └ ┘ ├ ┤
    Ascii   = 3  // + - + | + + + +
};

BorderStyle NextBorderStyle(BorderStyle style);
std::string BorderStyleToString(BorderStyle style);
BorderStyle BorderStyleFromString(const std::string& raw);
std::string BorderStyleDisplayName(BorderStyle style, bool zh = false);

// UTF-8 显示列宽计算（ASCII=1 列，CJK/全角字符=2 列）、按列安全截断与多行折行工具
int DisplayWidthUtf8(const std::string& text);
std::string TruncateUtf8Cols(const std::string& text, int max_cols);
std::vector<std::string> WrapUtf8ByCols(const std::string& text, int max_cols, int max_lines = 2);

// 判定 Unicode 码点是否属于容易在东亚字体下产生宽度歧义的高危装饰符号（如 ★●◆▲▶▸）
bool IsAmbiguousIconCodepoint(uint32_t cp);

// 原生文本图元：支持 ASCII 窄字符、UTF-8 CJK 双列宽字符与 ANSI SGR 样式
struct TextGlyph {
    char utf8[5] = {0, 0, 0, 0, 0}; // UTF-8 字节序列（'\0' 结尾）
    uint8_t width = 0;              // 0=空或宽字符右半占位，1=窄字符，2=双列宽字符首格
    bool is_continuation = false;   // true 表示紧跟在 width==2 字符后的右半列占位
    Pixel fg{255, 255, 255};
    Pixel bg{0, 0, 0};
    bool transparent = true;        // true 则背景继承底层像素颜色
    uint8_t style = StyleNone;      // ANSI SGR 文本样式位掩码

    bool HasText() const {
        return utf8[0] != 0 || is_continuation;
    }

    bool operator==(const TextGlyph& o) const {
        return std::memcmp(utf8, o.utf8, 5) == 0 &&
               width == o.width &&
               is_continuation == o.is_continuation &&
               fg == o.fg &&
               bg == o.bg &&
               transparent == o.transparent &&
               style == o.style;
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
    void BlendPixel(int x, int y, Pixel tint, uint8_t alpha_pct = 45);
    Pixel GetPixel(int x, int y) const;

    // 基本绘图图元
    void DrawLine(int x0, int y0, int x1, int y1, Pixel color);
    void DrawRect(int x, int y, int w, int h, Pixel color);
    void FillRect(int x, int y, int w, int h, Pixel color);
    void ClearTextRect(int x, int y, int w, int h);
    void DrawCircle(int xc, int yc, int r, Pixel color);
    void FillCircle(int xc, int yc, int r, Pixel color);

    // 原生清晰矢量字体渲染（支持 UTF-8 中英文混排、CJK 双列宽与 ANSI SGR 样式）
    void DrawText(int x, int y, const std::string& text, Pixel color,
                  bool transparent_bg = true, uint8_t style = StyleNone);
    void DrawTextRow(int col, int term_row, const std::string& text, Pixel fg,
                     Pixel bg = colors::Black, bool transparent_bg = true,
                     uint8_t style = StyleNone);

    // 显式带样式便捷别名
    void DrawTextStyled(int x, int y, const std::string& text, Pixel color,
                        uint8_t style, bool transparent_bg = true) {
        DrawText(x, y, text, color, transparent_bg, style);
    }
    void DrawTextRowStyled(int col, int term_row, const std::string& text, Pixel fg,
                           Pixel bg, uint8_t style, bool transparent_bg = true) {
        DrawTextRow(col, term_row, text, fg, bg, transparent_bg, style);
    }

    // 差量刷新与终端输出
    void Present();
    void ForceRedraw();

    // 供无头测试捕获本帧精确 ANSI 序列（不写入 stdout）
    std::string RenderToAnsiStringForTest(bool commit_front = true);

    // 全局调色盘、边框风格、原始透传（BossScreen 专用）与 CRT 扫描线滤镜
    void SetPalette(PaletteTheme theme);
    PaletteTheme GetPalette() const { return palette_; }

    void SetBorderStyle(BorderStyle style);
    BorderStyle GetBorderStyle() const { return border_style_; }
    void SetAutoUnicodeRounded(bool supported);
    bool IsAutoUnicodeRounded() const { return auto_unicode_rounded_; }
    BorderStyle GetResolvedBorderStyle() const;

    void SetRawPassthrough(bool enabled);
    bool IsRawPassthrough() const { return raw_passthrough_; }

    void SetScanlines(bool enabled);
    bool IsScanlinesEnabled() const { return scanlines_enabled_; }

    // 画布级镜头震动 (Screen Shake)
    void TriggerShake(int intensity_px, float duration_sec);
    void UpdateEffects(float dt);
    int GetShakeOffsetX() const { return shake_x_; }
    int GetShakeOffsetY() const { return shake_y_; }

    // 供游戏逻辑无侵入触发震屏（由主循环 UpdateEffects 消费）
    static void RequestGlobalShake(int intensity_px, float duration_sec);

    // 供无头自测检查文本网格状态
    TextGlyph GetTextGlyph(int col, int term_row) const;

private:
    void ClearTextCellPair(int term_row, int col);
    void BuildPresentBuffer(bool commit_front);

    int width_;
    int height_;
    PaletteTheme palette_ = PaletteTheme::Midnight;
    BorderStyle border_style_ = BorderStyle::Auto;
    bool auto_unicode_rounded_ = true;
    bool raw_passthrough_ = false;
    bool scanlines_enabled_ = false;

    // 震屏状态
    float shake_timer_ = 0.0f;
    float shake_duration_ = 0.0f;
    int shake_intensity_ = 0;
    int shake_x_ = 0;
    int shake_y_ = 0;
    uint32_t shake_rng_ = 0x5A17C3u;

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
