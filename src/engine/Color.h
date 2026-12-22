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

// 全局调色盘主题（v1.4.0 扩展至 7 套：3 套低疲劳现代主题 + 4 套经典复古主题）
enum class PaletteTheme {
    Midnight = 0, // [NEW DEFAULT] Soft Midnight（层次深蓝灰，低疲劳耐看）
    Warm     = 1, // [NEW] Warm Retro（Gruvbox 灵感暖棕琥珀，柔和护眼）
    Paper    = 2, // [NEW] Soft Paper（暖米纸张浅色日间模式，深炭墨字）
    NES      = 3, // [CLASSIC] 24-bit 经典原色真彩
    Matrix   = 4, // [CLASSIC] 黑客帝国荧光绿 CRT
    GameBoy  = 5, // [CLASSIC] 任天堂 DMG-01 四阶橄榄绿掌机
    Amber    = 6  // [CLASSIC] 经典 VT220 / IBM 琥珀色单色 CRT
};

inline constexpr int kPaletteThemeCount = 7;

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
    int next = (static_cast<int>(theme) + 1) % kPaletteThemeCount;
    return static_cast<PaletteTheme>(next);
}

inline PaletteTheme PrevPalette(PaletteTheme theme) {
    int prev = (static_cast<int>(theme) + kPaletteThemeCount - 1) % kPaletteThemeCount;
    return static_cast<PaletteTheme>(prev);
}

inline std::string PaletteToString(PaletteTheme theme) {
    switch (theme) {
        case PaletteTheme::Midnight: return "midnight";
        case PaletteTheme::Warm:     return "warm";
        case PaletteTheme::Paper:    return "paper";
        case PaletteTheme::NES:      return "nes";
        case PaletteTheme::Matrix:   return "matrix";
        case PaletteTheme::GameBoy:  return "gameboy";
        case PaletteTheme::Amber:    return "amber";
    }
    return "midnight";
}

inline std::string PaletteDisplayName(PaletteTheme theme) {
    switch (theme) {
        case PaletteTheme::Midnight: return "SOFT MIDNIGHT";
        case PaletteTheme::Warm:     return "WARM RETRO";
        case PaletteTheme::Paper:    return "SOFT PAPER";
        case PaletteTheme::NES:      return "NES TRUECOLOR";
        case PaletteTheme::Matrix:   return "MATRIX GREEN";
        case PaletteTheme::GameBoy:  return "GAMEBOY DMG";
        case PaletteTheme::Amber:    return "AMBER CRT";
    }
    return "SOFT MIDNIGHT";
}

inline PaletteTheme PaletteFromString(const std::string& raw) {
    std::string lower = raw;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "midnight" || lower == "soft" || lower == "dark" || lower == "default") {
        return PaletteTheme::Midnight;
    }
    if (lower == "warm" || lower == "gruvbox" || lower == "cozy") {
        return PaletteTheme::Warm;
    }
    if (lower == "paper" || lower == "light" || lower == "day") {
        return PaletteTheme::Paper;
    }
    if (lower == "nes" || lower == "classic") {
        return PaletteTheme::NES;
    }
    if (lower == "matrix" || lower == "green") {
        return PaletteTheme::Matrix;
    }
    if (lower == "gameboy" || lower == "gb" || lower == "dmg") {
        return PaletteTheme::GameBoy;
    }
    if (lower == "amber" || lower == "crt") {
        return PaletteTheme::Amber;
    }
    return PaletteTheme::Midnight;
}

inline Pixel ApplyPalette(Pixel c, PaletteTheme theme) {
    // Midnight / Paper / NES: 像素层保持原生 RGB 透传，确保四款游戏像素精灵色彩鲜明不泛白
    if (theme == PaletteTheme::Midnight ||
        theme == PaletteTheme::Paper ||
        theme == PaletteTheme::NES) {
        return c;
    }

    // Warm: 柔和暖色温微调，同时保持各游戏色相辨识度
    if (theme == PaletteTheme::Warm) {
        int r = std::min(255, (static_cast<int>(c.r) * 266) >> 8);
        int g = (static_cast<int>(c.g) * 252) >> 8;
        int b = (static_cast<int>(c.b) * 232) >> 8;
        return Pixel{
            static_cast<uint8_t>(r),
            static_cast<uint8_t>(g),
            static_cast<uint8_t>(b)
        };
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
