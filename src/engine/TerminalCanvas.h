#pragma once

#include "Color.h"
#include <vector>
#include <string>

namespace retro {

class TerminalCanvas {
public:
    static constexpr int DEFAULT_WIDTH = 120;
    static constexpr int DEFAULT_HEIGHT = 80;

    TerminalCanvas(int width = DEFAULT_WIDTH, int height = DEFAULT_HEIGHT);

    int GetWidth() const { return width_; }
    int GetHeight() const { return height_; }
    int GetTerminalRows() const { return height_ / 2; }
    int GetTerminalCols() const { return width_; }

    // Dynamic resizing
    void Resize(int width, int height);

    void Clear(Pixel color = colors::Black);
    void SetPixel(int x, int y, Pixel color);
    Pixel GetPixel(int x, int y) const;

    // Primitives
    void DrawLine(int x0, int y0, int x1, int y1, Pixel color);
    void DrawRect(int x, int y, int w, int h, Pixel color);
    void FillRect(int x, int y, int w, int h, Pixel color);
    void DrawCircle(int xc, int yc, int r, Pixel color);
    void FillCircle(int xc, int yc, int r, Pixel color);

    // Text rendering on pixel grid (built-in 4x6 mini bitmap font)
    void DrawText(int x, int y, const std::string& text, Pixel color);

    // Delta rendering to terminal
    void Present();
    void ForceRedraw();

private:
    int width_;
    int height_;
    std::vector<Pixel> front_buffer_;
    std::vector<Pixel> back_buffer_;
    std::vector<bool> front_buffer_valid_;
    bool force_redraw_ = true;

    std::string output_buffer_;

    void DrawChar(int x, int y, char c, Pixel color);
};

} // namespace retro
