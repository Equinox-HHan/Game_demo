#include "engine/UiTheme.h"

#include <algorithm>
#include <cmath>

namespace retro {

namespace {

UiTheme MakeMidnightTheme() {
    UiTheme t{};
    t.bg_canvas      = Pixel{17, 21, 33};
    t.bg_panel       = Pixel{24, 30, 46};
    t.bg_card        = Pixel{30, 38, 58};
    t.bg_selected    = Pixel{42, 54, 82};
    t.bg_editing     = Pixel{50, 42, 78};
    t.bg_badge       = Pixel{36, 46, 70};

    t.border_subtle  = Pixel{54, 66, 94};
    t.border_panel   = Pixel{72, 88, 122};
    t.border_focus   = Pixel{114, 178, 245};

    t.text_primary   = Pixel{228, 234, 246};
    t.text_secondary = Pixel{158, 171, 198};
    t.text_muted     = Pixel{104, 117, 146};

    t.accent_primary = Pixel{114, 198, 248};
    t.accent_success = Pixel{126, 224, 168};
    t.accent_warning = Pixel{246, 198, 110};
    t.accent_danger  = Pixel{244, 118, 134};
    t.accent_special = Pixel{206, 152, 248};
    t.accent_gold    = Pixel{248, 214, 118};

    t.game_dino      = Pixel{126, 224, 168};
    t.game_snake     = Pixel{114, 198, 248};
    t.game_tetris    = Pixel{206, 152, 248};
    t.game_mario     = Pixel{246, 186, 108};

    t.banner_rows[0] = Pixel{138, 218, 255};
    t.banner_rows[1] = Pixel{122, 196, 248};
    t.banner_rows[2] = Pixel{146, 178, 246};
    t.banner_rows[3] = Pixel{180, 162, 246};
    t.banner_rows[4] = Pixel{212, 156, 242};

    t.text_on_accent = Pixel{17, 21, 33};
    t.is_light       = false;
    return t;
}

UiTheme MakeWarmTheme() {
    UiTheme t{};
    t.bg_canvas      = Pixel{28, 25, 23};
    t.bg_panel       = Pixel{38, 34, 30};
    t.bg_card        = Pixel{48, 43, 38};
    t.bg_selected    = Pixel{66, 57, 46};
    t.bg_editing     = Pixel{76, 56, 44};
    t.bg_badge       = Pixel{58, 50, 42};

    t.border_subtle  = Pixel{88, 76, 64};
    t.border_panel   = Pixel{114, 98, 82};
    t.border_focus   = Pixel{232, 182, 92};

    t.text_primary   = Pixel{238, 226, 198};
    t.text_secondary = Pixel{186, 170, 142};
    t.text_muted     = Pixel{128, 116, 98};

    t.accent_primary = Pixel{132, 192, 168};
    t.accent_success = Pixel{168, 204, 116};
    t.accent_warning = Pixel{238, 178, 86};
    t.accent_danger  = Pixel{232, 110, 96};
    t.accent_special = Pixel{212, 140, 170};
    t.accent_gold    = Pixel{246, 206, 102};

    t.game_dino      = Pixel{168, 204, 116};
    t.game_snake     = Pixel{132, 192, 168};
    t.game_tetris    = Pixel{212, 140, 170};
    t.game_mario     = Pixel{238, 162, 86};

    t.banner_rows[0] = Pixel{248, 216, 122};
    t.banner_rows[1] = Pixel{240, 192, 102};
    t.banner_rows[2] = Pixel{228, 168, 92};
    t.banner_rows[3] = Pixel{216, 146, 94};
    t.banner_rows[4] = Pixel{196, 134, 102};

    t.text_on_accent = Pixel{28, 25, 23};
    t.is_light       = false;
    return t;
}

UiTheme MakePaperTheme() {
    UiTheme t{};
    t.bg_canvas      = Pixel{244, 239, 228};
    t.bg_panel       = Pixel{235, 228, 214};
    t.bg_card        = Pixel{226, 218, 202};
    t.bg_selected    = Pixel{208, 218, 226};
    t.bg_editing     = Pixel{224, 210, 230};
    t.bg_badge       = Pixel{214, 206, 190};

    t.border_subtle  = Pixel{188, 178, 160};
    t.border_panel   = Pixel{152, 142, 126};
    t.border_focus   = Pixel{38, 108, 148};

    t.text_primary   = Pixel{38, 35, 31};
    t.text_secondary = Pixel{92, 85, 76};
    t.text_muted     = Pixel{126, 118, 106};

    t.accent_primary = Pixel{28, 112, 152};
    t.accent_success = Pixel{34, 128, 76};
    t.accent_warning = Pixel{168, 100, 16};
    t.accent_danger  = Pixel{186, 48, 56};
    t.accent_special = Pixel{130, 56, 150};
    t.accent_gold    = Pixel{154, 102, 10};

    t.game_dino      = Pixel{34, 128, 76};
    t.game_snake     = Pixel{28, 112, 152};
    t.game_tetris    = Pixel{130, 56, 150};
    t.game_mario     = Pixel{176, 82, 28};

    t.banner_rows[0] = Pixel{26, 98, 138};
    t.banner_rows[1] = Pixel{36, 112, 148};
    t.banner_rows[2] = Pixel{54, 106, 138};
    t.banner_rows[3] = Pixel{86, 86, 132};
    t.banner_rows[4] = Pixel{118, 72, 124};

    t.text_on_accent = Pixel{250, 248, 244};
    t.is_light       = true;
    return t;
}

UiTheme MakeNesTheme() {
    UiTheme t{};
    t.bg_canvas      = Pixel{10, 12, 22};
    t.bg_panel       = Pixel{16, 20, 34};
    t.bg_card        = Pixel{22, 28, 46};
    t.bg_selected    = Pixel{32, 46, 78};
    t.bg_editing     = Pixel{48, 28, 66};
    t.bg_badge       = Pixel{28, 36, 58};

    t.border_subtle  = Pixel{56, 72, 108};
    t.border_panel   = Pixel{76, 98, 144};
    t.border_focus   = Pixel{0, 220, 255};

    t.text_primary   = Pixel{244, 246, 252};
    t.text_secondary = Pixel{170, 184, 212};
    t.text_muted     = Pixel{112, 126, 156};

    t.accent_primary = Pixel{0, 220, 255};
    t.accent_success = Pixel{0, 255, 128};
    t.accent_warning = Pixel{255, 190, 40};
    t.accent_danger  = Pixel{255, 92, 108};
    t.accent_special = Pixel{255, 110, 200};
    t.accent_gold    = Pixel{255, 215, 0};

    t.game_dino      = Pixel{0, 255, 128};
    t.game_snake     = Pixel{0, 220, 255};
    t.game_tetris    = Pixel{255, 96, 178};
    t.game_mario     = Pixel{255, 196, 48};

    t.banner_rows[0] = Pixel{0, 244, 255};
    t.banner_rows[1] = Pixel{0, 232, 210};
    t.banner_rows[2] = Pixel{60, 248, 152};
    t.banner_rows[3] = Pixel{255, 214, 60};
    t.banner_rows[4] = Pixel{255, 102, 168};

    t.text_on_accent = Pixel{10, 12, 22};
    t.is_light       = false;
    return t;
}

UiTheme MakeMatrixTheme() {
    // 经 ApplyPalette(Matrix) 单色绿映射后依然保持高对比度三级明度梯度
    UiTheme t{};
    t.bg_canvas      = Pixel{2, 8, 4};       // lum < 12 -> {0, 8, 2}
    t.bg_panel       = Pixel{6, 16, 8};      // lum ~ 12 -> {1, 38, 1}
    t.bg_card        = Pixel{10, 24, 12};    // lum ~ 18 -> {1, 44, 1}
    t.bg_selected    = Pixel{16, 40, 20};    // lum ~ 31 -> {2, 55, 3}
    t.bg_editing     = Pixel{22, 52, 26};    // lum ~ 41 -> {3, 64, 4}
    t.bg_badge       = Pixel{12, 30, 15};

    t.border_subtle  = Pixel{28, 72, 34};
    t.border_panel   = Pixel{48, 118, 56};
    t.border_focus   = Pixel{140, 248, 152};

    t.text_primary   = Pixel{200, 255, 210}; // lum ~ 233 -> 明亮荧光白绿
    t.text_secondary = Pixel{108, 212, 122}; // lum ~ 170 -> 中亮翠绿 (CR >= 4.5 on bg_panel)
    t.text_muted     = Pixel{68, 146, 78};   // lum ~ 115 -> 柔和暗绿

    t.accent_primary = Pixel{156, 255, 172};
    t.accent_success = Pixel{188, 255, 198};
    t.accent_warning = Pixel{172, 244, 180};
    t.accent_danger  = Pixel{218, 255, 224};
    t.accent_special = Pixel{164, 248, 176};
    t.accent_gold    = Pixel{228, 255, 232};

    t.game_dino      = Pixel{176, 255, 186};
    t.game_snake     = Pixel{164, 246, 176};
    t.game_tetris    = Pixel{186, 255, 196};
    t.game_mario     = Pixel{208, 255, 214};

    t.banner_rows[0] = Pixel{232, 255, 236};
    t.banner_rows[1] = Pixel{196, 255, 204};
    t.banner_rows[2] = Pixel{160, 244, 172};
    t.banner_rows[3] = Pixel{124, 220, 138};
    t.banner_rows[4] = Pixel{96, 192, 110};

    t.text_on_accent = Pixel{2, 8, 4};
    t.is_light       = false;
    return t;
}

UiTheme MakeGameBoyTheme() {
    // 遵循经典 DMG-01 掌机浅橄榄底 + 深墨绿字四阶映射（输入亮度按 56/122/192 阈值精准落阶）：
    // GbLightest (lum >= 192) / GbLight (122..191) / GbDark (56..121) / GbDarkest (< 56)
    // 映射后实测：CR(GbDarkest, GbLightest)=6.03:1, CR(GbDarkest, GbLight)=5.03:1, CR(GbDark, GbLightest)=3.29:1
    UiTheme t{};
    t.bg_canvas      = Pixel{146, 178, 36};  // lum=151 -> GbLight
    t.bg_panel       = Pixel{198, 226, 72};  // lum=202 -> GbLightest
    t.bg_card        = Pixel{196, 224, 68};  // lum=200 -> GbLightest
    t.bg_selected    = Pixel{146, 178, 36};  // lum=151 -> GbLight
    t.bg_editing     = Pixel{140, 172, 32};  // lum=145 -> GbLight
    t.bg_badge       = Pixel{146, 178, 36};  // lum=151 -> GbLight

    t.border_subtle  = Pixel{64, 114, 52};   // lum=91  -> GbDark
    t.border_panel   = Pixel{56, 106, 48};   // lum=84  -> GbDark
    t.border_focus   = Pixel{15, 56, 15};    // lum=38  -> GbDarkest

    t.text_primary   = Pixel{15, 56, 15};    // lum=38  -> GbDarkest
    t.text_secondary = Pixel{48, 98, 48};    // lum=77  -> GbDark
    t.text_muted     = Pixel{64, 112, 56};   // lum=90  -> GbDark

    t.accent_primary = Pixel{15, 56, 15};    // GbDarkest
    t.accent_success = Pixel{20, 62, 20};    // GbDarkest
    t.accent_warning = Pixel{32, 74, 28};    // GbDarkest
    t.accent_danger  = Pixel{15, 56, 15};    // GbDarkest
    t.accent_special = Pixel{24, 66, 24};    // GbDarkest
    t.accent_gold    = Pixel{15, 56, 15};    // GbDarkest

    t.game_dino      = Pixel{15, 56, 15};
    t.game_snake     = Pixel{15, 56, 15};
    t.game_tetris    = Pixel{15, 56, 15};
    t.game_mario     = Pixel{15, 56, 15};

    t.banner_rows[0] = Pixel{15, 56, 15};
    t.banner_rows[1] = Pixel{15, 56, 15};
    t.banner_rows[2] = Pixel{32, 72, 28};
    t.banner_rows[3] = Pixel{48, 98, 48};
    t.banner_rows[4] = Pixel{48, 98, 48};

    t.text_on_accent = Pixel{200, 228, 76};  // lum=204 -> GbLightest
    t.is_light       = true;
    return t;
}

UiTheme MakeAmberTheme() {
    // 经 ApplyPalette(Amber) 琥珀单色映射后依然保持高对比度三级明度梯度
    UiTheme t{};
    t.bg_canvas      = Pixel{14, 7, 2};      // lum < 12 -> AmberDarkest {16, 7, 0}
    t.bg_panel       = Pixel{24, 12, 4};     // lum ~ 14 -> {40, 19, 0}
    t.bg_card        = Pixel{34, 18, 6};     // lum ~ 21 -> {46, 24, 0}
    t.bg_selected    = Pixel{52, 28, 8};     // lum ~ 32 -> {56, 32, 0}
    t.bg_editing     = Pixel{66, 36, 10};    // lum ~ 41 -> {64, 38, 0}
    t.bg_badge       = Pixel{42, 22, 6};

    t.border_subtle  = Pixel{92, 52, 12};
    t.border_panel   = Pixel{132, 78, 18};
    t.border_focus   = Pixel{255, 206, 98};

    t.text_primary   = Pixel{255, 228, 148}; // lum ~ 226 -> 亮金琥珀
    t.text_secondary = Pixel{218, 162, 64};  // lum ~ 167 -> 中琥珀 (CR >= 4.5 on bg_panel)
    t.text_muted     = Pixel{152, 104, 36};  // lum ~ 110 -> 柔和暗琥珀

    t.accent_primary = Pixel{255, 214, 112};
    t.accent_success = Pixel{248, 222, 134};
    t.accent_warning = Pixel{255, 196, 84};
    t.accent_danger  = Pixel{255, 232, 164};
    t.accent_special = Pixel{246, 204, 102};
    t.accent_gold    = Pixel{255, 236, 176};

    t.game_dino      = Pixel{246, 212, 116};
    t.game_snake     = Pixel{238, 196, 96};
    t.game_tetris    = Pixel{252, 220, 132};
    t.game_mario     = Pixel{255, 232, 156};

    t.banner_rows[0] = Pixel{255, 240, 186};
    t.banner_rows[1] = Pixel{255, 222, 136};
    t.banner_rows[2] = Pixel{248, 196, 88};
    t.banner_rows[3] = Pixel{226, 166, 58};
    t.banner_rows[4] = Pixel{196, 132, 38};

    t.text_on_accent = Pixel{14, 7, 2};
    t.is_light       = false;
    return t;
}

double LinearizeSrgb(uint8_t channel) {
    double v = static_cast<double>(channel) / 255.0;
    if (v <= 0.03928) {
        return v / 12.92;
    }
    return std::pow((v + 0.055) / 1.055, 2.4);
}

} // namespace

const UiTheme& GetUiTheme(PaletteTheme theme) {
    static const UiTheme kThemes[kPaletteThemeCount] = {
        MakeMidnightTheme(),
        MakeWarmTheme(),
        MakePaperTheme(),
        MakeNesTheme(),
        MakeMatrixTheme(),
        MakeGameBoyTheme(),
        MakeAmberTheme()
    };
    int idx = static_cast<int>(theme);
    if (idx < 0 || idx >= kPaletteThemeCount) {
        idx = 0;
    }
    return kThemes[idx];
}

double RelativeLuminance(Pixel c) {
    return 0.2126 * LinearizeSrgb(c.r) +
           0.7152 * LinearizeSrgb(c.g) +
           0.0722 * LinearizeSrgb(c.b);
}

double ContrastRatio(Pixel a, Pixel b) {
    double la = RelativeLuminance(a);
    double lb = RelativeLuminance(b);
    if (la < lb) std::swap(la, lb);
    return (la + 0.05) / (lb + 0.05);
}

Pixel EffectiveThemePixel(Pixel c, PaletteTheme theme) {
    return ApplyPalette(c, theme);
}

} // namespace retro
