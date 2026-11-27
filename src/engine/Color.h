#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>

namespace retro {

struct Pixel {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;

    constexpr Pixel() = default;
    constexpr Pixel(uint8_t red, uint8_t green, uint8_t blue)
        : r(red), g(green), b(blue) {}

    bool operator==(const Pixel& other) const {
        return r == other.r && g == other.g && b == other.b;
    }

    bool operator!=(const Pixel& other) const {
        return !(*this == other);
    }
};

// Day 7: 全局复古调色盘主题
enum class PaletteTheme {
    NES = 0,     // 24-bit 经典原色真彩
    Matrix = 1,  // 黑客帝国荧光绿 CRT
    GameBoy = 2, // 任天堂 DMG-01 四阶橄榄绿掌机
    Amber = 3    // 经典 VT220 / IBM 琥珀色单色 CRT
};

namespace colors {
    // Basic colors
    inline constexpr Pixel Black{0, 0, 0};
    inline constexpr Pixel White{255, 255, 255};
    inline constexpr Pixel Gray{128, 128, 128};
    inline constexpr Pixel DarkGray{40, 40, 40};
    inline constexpr Pixel LightGray{200, 200, 200};

    // Retro Arcade Accents
    inline constexpr Pixel RetroGreen{0, 255, 128};
    inline constexpr Pixel CyberCyan{0, 220, 255};
    inline constexpr Pixel NeonPink{255, 0, 128};
    inline constexpr Pixel AmberYellow{255, 180, 0};
    inline constexpr Pixel ClassicRed{230, 40, 40};
    inline constexpr Pixel SkyBlue{92, 148, 252};
    inline constexpr Pixel GroundBrown{148, 92, 36};
    inline constexpr Pixel CoinGold{255, 215, 0};

    // GameBoy Palette
    inline constexpr Pixel GbDarkest{15, 56, 15};
    inline constexpr Pixel GbDark{48, 98, 48};
    inline constexpr Pixel GbLight{139, 172, 15};
    inline constexpr Pixel GbLightest{155, 188, 15};

    // Amber CRT Palette
    inline constexpr Pixel AmberDarkest{16, 7, 0};
    inline constexpr Pixel AmberDark{96, 46, 0};
    inline constexpr Pixel AmberMid{218, 132, 0};
    inline constexpr Pixel AmberBright{255, 212, 92};
}

inline PaletteTheme NextPalette(PaletteTheme theme) {
    int next = (static_cast<int>(theme) + 1) % 4;
    return static_cast<PaletteTheme>(next);
}

inline std::string PaletteToString(PaletteTheme theme) {
    switch (theme) {
        case PaletteTheme::NES: return "nes";
        case PaletteTheme::Matrix: return "matrix";
        case PaletteTheme::GameBoy: return "gameboy";
        case PaletteTheme::Amber: return "amber";
    }
    return "nes";
}

inline std::string PaletteDisplayName(PaletteTheme theme) {
    switch (theme) {
        case PaletteTheme::NES: return "NES TRUECOLOR";
        case PaletteTheme::Matrix: return "MATRIX GREEN";
        case PaletteTheme::GameBoy: return "GAMEBOY DMG";
        case PaletteTheme::Amber: return "AMBER CRT";
    }
    return "NES TRUECOLOR";
}

inline PaletteTheme PaletteFromString(const std::string& raw) {
    std::string lower = raw;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "matrix" || lower == "green") return PaletteTheme::Matrix;
    if (lower == "gameboy" || lower == "gb" || lower == "dmg") return PaletteTheme::GameBoy;
    if (lower == "amber" || lower == "crt") return PaletteTheme::Amber;
    return PaletteTheme::NES;
}

inline Pixel ApplyPalette(Pixel c, PaletteTheme theme) {
    if (theme == PaletteTheme::NES) {
        return c;
    }

    // 感知亮度 L in [0, 255]
    int lum = (77 * static_cast<int>(c.r) + 150 * static_cast<int>(c.g) + 29 * static_cast<int>(c.b)) >> 8;

    if (theme == PaletteTheme::Matrix) {
        if (lum < 12) return Pixel{0, 8, 2};
        uint8_t g = static_cast<uint8_t>(std::min(255, 28 + (lum * 227) / 255));
        uint8_t r = static_cast<uint8_t>(lum > 190 ? ((lum - 190) * 2) : (lum / 12));
        uint8_t b = static_cast<uint8_t>(lum > 160 ? ((lum - 160) * 120) / 95 : (lum / 10));
        return Pixel{r, g, b};
    }

    if (theme == PaletteTheme::GameBoy) {
        if (lum < 56) return colors::GbDarkest;
        if (lum < 122) return colors::GbDark;
        if (lum < 192) return colors::GbLight;
        return colors::GbLightest;
    }

    // PaletteTheme::Amber
    if (lum < 12) return colors::AmberDarkest;
    uint8_t r = static_cast<uint8_t>(std::min(255, 28 + (lum * 227) / 255));
    uint8_t g = static_cast<uint8_t>(std::min(225, 10 + (lum * 176) / 255));
    uint8_t b = static_cast<uint8_t>(lum > 180 ? ((lum - 180) * 110) / 75 : 0);
    return Pixel{r, g, b};
}

} // namespace retro
