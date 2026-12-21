#pragma once

#include "engine/Color.h"

namespace retro {

// v1.4.0: 语义化 UI 色彩 Token 系统（与像素滤镜 ApplyPalette 解耦）
struct UiTheme {
    // 表面层级（canvas < panel < card < selected / editing）
    Pixel bg_canvas;       // 全屏大厅 / 外部画布底色
    Pixel bg_panel;        // 主容器 / 弹窗背景
    Pixel bg_card;         // 未选中卡片 / 表格斑马纹交替底色
    Pixel bg_selected;     // 聚焦列表项 / 选中卡片填充
    Pixel bg_editing;      // 内联文本编辑 / 改键捕获高亮填充
    Pixel bg_badge;        // 胶囊徽章 / 标签底色

    // 边框与分隔线
    Pixel border_subtle;   // 外框与柔和分隔线
    Pixel border_panel;    // 面板 / 未激活卡片框线
    Pixel border_focus;    // 激活面板 / 弹窗焦点框线

    // 三级文字信息层级
    Pixel text_primary;    // 主标题、选中项、主数值
    Pixel text_secondary;  // 副标题、正文、未选中标签
    Pixel text_muted;      // 辅助提示、分隔符、弱化元数据

    // 语义强调色（针对各主题校准 WCAG AA+ 对比度）
    Pixel accent_primary;  // 品牌主色 / 焦点强调
    Pixel accent_success;  // 在线 / 已同步 / 新纪录
    Pixel accent_warning;  // 待同步 / 周榜 / 警示
    Pixel accent_danger;   // 失败 / 错误 / 非法输入
    Pixel accent_special;  // 特色高亮 / 编辑光标
    Pixel accent_gold;     // 金币 / PB / 榜首奖杯

    // 四合一卡带专属强调色
    Pixel game_dino;
    Pixel game_snake;
    Pixel game_tetris;
    Pixel game_mario;

    // 5 行大标题垂直渐变色
    Pixel banner_rows[5];

    // 叠加在实心 accent_primary / badge 背景之上的文字色
    Pixel text_on_accent;
    bool is_light = false;
};

// 获取指定主题的语义 UI 色彩 Token（零分配只读引用）
const UiTheme& GetUiTheme(PaletteTheme theme);

// WCAG 2.1 相对亮度与对比度计算（供自测与 UI 校准使用）
double RelativeLuminance(Pixel c);
double ContrastRatio(Pixel a, Pixel b);
Pixel EffectiveThemePixel(Pixel c, PaletteTheme theme);

} // namespace retro
