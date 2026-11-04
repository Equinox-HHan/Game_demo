#pragma once

#include <cstdint>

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
}

} // namespace retro
