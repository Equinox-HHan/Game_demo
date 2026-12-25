#include "ui/ShopOverlay.h"
#include "db/LocalDatabase.h"
#include "engine/I18n.h"
#include "engine/KeyBindings.h"
#include "engine/RetroAudio.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>
#include <vector>

namespace retro {

namespace {

Pixel ShopItemAccent(const UiTheme& theme, ShopItemId id) {
    switch (id) {
        case ShopItemId::DinoFlamethrower: return theme.game_dino;
        case ShopItemId::SnakeSlowdown:    return theme.game_snake;
        case ShopItemId::TetrisRewind:     return theme.game_tetris;
        case ShopItemId::MarioStar:        return theme.game_mario;
        default:                           return theme.accent_primary;
    }
}

const char* ShopItemGameBadge(ShopItemId id, bool zh) {
    switch (id) {
        case ShopItemId::DinoFlamethrower: return zh ? "恐龙" : "DINO";
        case ShopItemId::SnakeSlowdown:    return zh ? "贪吃蛇" : "SNAKE";
        case ShopItemId::TetrisRewind:     return zh ? "方块" : "TETRIS";
        case ShopItemId::MarioStar:        return zh ? "马里奥" : "MARIO";
        default:                           return "GAME";
    }
}

} // namespace

void ShopOverlay::RefreshCache() {
    const ShopSystem& shop = ShopSystem::Instance();
    cached_wallet_ = shop.GetWalletCoins();
    cached_items_enabled_ = shop.IsItemModeEnabled();
    for (size_t i = 0; i < static_cast<size_t>(ShopItemId::Count); ++i) {
        cached_charges_[i] = shop.GetCharges(static_cast<ShopItemId>(i));
    }
}

void ShopOverlay::Open(const std::string& focus_game_id) {
    if (LocalDatabase::Instance().IsOpen()) {
        ShopSystem::Instance().LoadFromDatabase();
    }
    RefreshCache();

    ShopItemId focus_id = ShopItemId::DinoFlamethrower;
    if (!focus_game_id.empty() && ShopSystem::TryFindItemForGame(focus_game_id, focus_id)) {
        selected_index_ = static_cast<int>(focus_id);
    } else {
        selected_index_ = std::clamp(selected_index_, 0, static_cast<int>(ShopItemId::Count) - 1);
    }

    open_ = true;
    changed_in_session_ = false;
    changed_on_close_ = false;
    supplies_enabled_event_ = false;
    supplies_toggled_event_ = false;
    status_msg_.clear();
    status_timer_ = 0.0f;
}

void ShopOverlay::Close() {
    if (!open_) return;
    open_ = false;
    if (changed_in_session_) {
        changed_on_close_ = true;
        changed_in_session_ = false;
    }
}

bool ShopOverlay::ConsumeChangedOnClose() {
    bool v = changed_on_close_;
    changed_on_close_ = false;
    return v;
}

bool ShopOverlay::ConsumeSuppliesEnabledEvent() {
    bool v = supplies_enabled_event_;
    supplies_enabled_event_ = false;
    return v;
}

bool ShopOverlay::ConsumeSuppliesToggledEvent() {
    bool v = supplies_toggled_event_;
    supplies_toggled_event_ = false;
    return v;
}

void ShopOverlay::SelectIndex(int index) {
    int count = static_cast<int>(ShopItemId::Count);
    if (count <= 0) return;
    selected_index_ = ((index % count) + count) % count;
}

int ShopOverlay::GetCachedCharges(ShopItemId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) return 0;
    return cached_charges_[idx];
}

void ShopOverlay::SetStatus(const std::string& msg, Pixel color, float duration) {
    status_msg_ = msg;
    status_color_ = color;
    status_timer_ = duration;
}

void ShopOverlay::PurchaseSelected() {
    ShopItemId id = static_cast<ShopItemId>(std::clamp(selected_index_, 0, static_cast<int>(ShopItemId::Count) - 1));
    const ShopItemDef& def = ShopSystem::GetItemDef(id);
    ShopBuyResult res = ShopSystem::Instance().BuyItem(id);
    RefreshCache();

    bool zh = I18n::Instance().IsZh();
    const char* item_name = zh ? def.name_zh : def.name_en;

    if (res.status == ShopBuyStatus::Success) {
        changed_in_session_ = true;
        RetroAudio::Instance().Play(SfxId::ShopBuy);
        std::string msg = std::string(Tr(TextId::ShopToastBought)) + item_name +
                          " (+" + std::to_string(res.added_charges) +
                          " -> x" + std::to_string(res.new_charges) + ")";
        SetStatus(msg, colors::RetroGreen, 2.8f);
    } else if (res.status == ShopBuyStatus::AtMaxCapacity) {
        RetroAudio::Instance().Play(SfxId::ShopError);
        SetStatus(Tr(TextId::ShopToastMaxed), colors::AmberYellow, 2.6f);
    } else {
        RetroAudio::Instance().Play(SfxId::ShopError);
        std::string msg = std::string(Tr(TextId::ShopToastInsufficient)) +
                          " (" + std::to_string(def.price_coins) + (zh ? " 币)" : "c)");
        SetStatus(msg, colors::ClassicRed, 2.6f);
    }
}

void ShopOverlay::ToggleSupplies() {
    bool now_on = ShopSystem::Instance().ToggleItemMode(true);
    RefreshCache();
    changed_in_session_ = true;
    supplies_toggled_event_ = true;
    if (now_on) {
        supplies_enabled_event_ = true;
    }
    RetroAudio::Instance().Play(SfxId::PowerToast);
    SetStatus(now_on ? Tr(TextId::ShopToastSuppliesOn) : Tr(TextId::ShopToastSuppliesOff),
              now_on ? colors::RetroGreen : colors::CyberCyan, 2.6f);
}

bool ShopOverlay::HandleInput(KeyCode key) {
    if (!open_) return false;
    if (key == KeyCode::None) return true;

    const KeyBindings& kb = KeyBindings::Instance();
    int count = static_cast<int>(ShopItemId::Count);

    if (key == KeyCode::Escape || key == KeyCode::KeyQ || kb.Matches(key, ActionId::OpenShop)) {
        Close();
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return true;
    }

    if (kb.Matches(key, ActionId::MoveUp) || key == KeyCode::Up) {
        selected_index_ = (selected_index_ - 1 + count) % count;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return true;
    }
    if (kb.Matches(key, ActionId::MoveDown) || key == KeyCode::Down) {
        selected_index_ = (selected_index_ + 1) % count;
        RetroAudio::Instance().Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Key1) { SelectIndex(0); RetroAudio::Instance().Play(SfxId::MenuMove); return true; }
    if (key == KeyCode::Key2) { SelectIndex(1); RetroAudio::Instance().Play(SfxId::MenuMove); return true; }
    if (key == KeyCode::Key3) { SelectIndex(2); RetroAudio::Instance().Play(SfxId::MenuMove); return true; }
    if (key == KeyCode::Key4) { SelectIndex(3); RetroAudio::Instance().Play(SfxId::MenuMove); return true; }

    if (key == KeyCode::Enter || kb.Matches(key, ActionId::ActionPrimary)) {
        PurchaseSelected();
        return true;
    }

    if (kb.Matches(key, ActionId::ToggleItemMode) || key == KeyCode::KeyI) {
        ToggleSupplies();
        return true;
    }

    return true;
}

void ShopOverlay::Update(float dt) {
    if (!open_) return;
    if (status_timer_ > 0.0f) {
        status_timer_ -= dt;
        if (status_timer_ <= 0.0f) {
            status_timer_ = 0.0f;
            status_msg_.clear();
        }
    }
}

void ShopOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    const KeyBindings& kb = KeyBindings::Instance();
    const bool zh = I18n::Instance().IsZh();
    const ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());

    int w = canvas.GetWidth();
    int term_rows = canvas.GetTerminalRows();
    if (w < 24 || term_rows < 8) return;

    int box_w = std::clamp(w - 4, 48, 86);
    if (box_w > w - 2) box_w = std::max(24, w - 2);

    // 针对 120x80 (40行)、80x44 (22行) 与 54x24 (12行) 三档高度精准适配
    int desired_h = (term_rows >= 20) ? 19 : (term_rows >= 14 ? 14 : std::max(10, term_rows));
    int box_h = std::min(desired_h, term_rows);
    int bx = std::max(0, (w - box_w) / 2);
    int by = std::max(0, (term_rows - box_h) / 2);
    int inner_x = bx + 2;
    int inner_w = std::max(12, box_w - 4);
    int bottom_border_row = by + box_h - 1;
    int footer_row = bottom_border_row - 1;

    ui::DrawModal(canvas, bx, by, box_w, box_h, theme, theme.accent_gold,
                  Tr(TextId::ShopTitle), theme.accent_gold, true);

    // 1. 顶栏状态：左侧钱包余额胶囊 + 右侧携带物资开关胶囊
    int cur_row = by + 1;
    std::string wallet_str = std::string(Tr(TextId::ShopWalletLabel)) + ": " +
                             std::to_string(cached_wallet_) + (zh ? " 币" : "c");
    int wallet_w = ui::DrawBadge(canvas, inner_x, cur_row, wallet_str,
                                 theme.accent_gold, theme.bg_badge, StyleBold);

    std::string equip_str = cached_items_enabled_
        ? Tr(TextId::ShopSuppliesOn)
        : Tr(TextId::ShopSuppliesOff);
    int equip_w = DisplayWidthUtf8(equip_str) + 2;
    if (inner_x + wallet_w + 2 + equip_w <= bx + box_w - 2) {
        int ex = (bx + box_w - 2) - equip_w;
        ui::DrawBadge(canvas, ex, cur_row, equip_str,
                      cached_items_enabled_ ? theme.accent_success : theme.text_muted,
                      cached_items_enabled_ ? theme.bg_badge : theme.bg_card,
                      cached_items_enabled_ ? StyleBold : StyleNone);
    }
    cur_row++;

    const bool rich_layout = (box_h >= 17);
    const bool mid_layout = (box_h >= 13 && box_h < 17);

    if (rich_layout) {
        ui::DrawDivider(canvas, bx, cur_row++, box_w, theme.border_subtle, theme.bg_panel, true);
        std::string hdr = zh ? "专属主动物资清单（单份囤货，上限 99 次）"
                             : "EXCLUSIVE ACTIVE SUPPLIES (PACKS, MAX 99)";
        ui::DrawSectionHeader(canvas, inner_x, cur_row++, inner_w, hdr,
                              theme.accent_primary, theme.border_subtle, theme.bg_panel);
    } else if (mid_layout) {
        ui::DrawDivider(canvas, bx, cur_row++, box_w, theme.border_subtle, theme.bg_panel, true);
    }

    // 2. 四款商品主体行（在任何分辨率下 4 件商品 100% 全显）
    const auto& catalog = ShopSystem::GetCatalog();
    for (size_t i = 0; i < catalog.size(); ++i) {
        if (cur_row >= footer_row) break;
        const ShopItemDef& def = catalog[i];
        bool selected = (static_cast<int>(i) == selected_index_);
        Pixel accent = ShopItemAccent(theme, def.id);
        Pixel row_bg = selected ? theme.bg_selected : ((i % 2 == 1) ? theme.bg_card : theme.bg_panel);

        ui::FillRows(canvas, bx + 1, cur_row, box_w - 2, 1, row_bg);
        canvas.DrawTextRow(bx + 1, cur_row, g.v,
                           selected ? accent : theme.border_subtle, row_bg, false,
                           selected ? StyleBold : StyleDim);

        int charges = cached_charges_[i];
        bool maxed = (charges >= def.max_charges) || (charges + def.pack_charges > def.max_charges);
        bool afford = (cached_wallet_ >= def.price_coins);

        // 右侧状态标签与库存（自右向左排版，确保窄屏不重叠）
        std::string status_lbl;
        Pixel status_fg = theme.accent_success;
        if (maxed) {
            status_lbl = Tr(TextId::ShopStatusMaxed);
            status_fg = theme.accent_warning;
        } else if (!afford) {
            status_lbl = Tr(TextId::ShopStatusNoCoins);
            status_fg = theme.accent_danger;
        } else {
            status_lbl = Tr(TextId::ShopStatusReady);
            status_fg = theme.accent_success;
        }

        std::string stock_str = "x" + std::to_string(charges) + "/" + std::to_string(def.max_charges);
        std::string price_str = std::to_string(def.price_coins) + "c -> +" + std::to_string(def.pack_charges);

        int right_limit = bx + box_w - 2;
        if (inner_w >= 64) {
            int st_w = DisplayWidthUtf8(status_lbl) + 2;
            right_limit -= st_w;
            ui::DrawBadge(canvas, right_limit, cur_row, status_lbl, status_fg,
                          selected ? theme.bg_badge : theme.bg_card, StyleBold);
            right_limit -= 1;
        }

        int stock_w = DisplayWidthUtf8(stock_str);
        right_limit -= stock_w;
        if (right_limit > inner_x + 14) {
            canvas.DrawTextRow(right_limit, cur_row, stock_str,
                               charges > 0 ? theme.accent_gold : theme.text_muted,
                               row_bg, false, charges > 0 ? StyleBold : StyleDim);
            right_limit -= 2;
        }

        int price_w = DisplayWidthUtf8(price_str);
        if (right_limit - price_w > inner_x + 12) {
            right_limit -= price_w;
            canvas.DrawTextRow(right_limit, cur_row, price_str,
                               afford && !maxed ? theme.text_primary : theme.text_muted,
                               row_bg, false, selected ? StyleBold : StyleNone);
            right_limit -= 2;
        }

        // 左侧：焦点箭头 + 游戏色标胶囊 + 物资名称
        int lx = inner_x;
        std::string arrow = selected ? (std::string(g.arrow) + " ") : "  ";
        canvas.DrawTextRow(lx, cur_row, arrow, accent, row_bg, false, StyleBold);
        lx += DisplayWidthUtf8(arrow);

        if (inner_w >= 50) {
            std::string gbadge = ShopItemGameBadge(def.id, zh);
            int bw = ui::DrawBadge(canvas, lx, cur_row, gbadge,
                                   selected ? theme.text_on_accent : accent,
                                   selected ? accent : theme.bg_badge,
                                   StyleBold);
            lx += bw + 1;
        }

        int name_avail = std::max(4, right_limit - lx);
        std::string item_name = zh ? def.name_zh : def.name_en;
        canvas.DrawTextRow(lx, cur_row, TruncateUtf8Cols(item_name, name_avail),
                           selected ? theme.text_primary : theme.text_secondary,
                           row_bg, false, selected ? StyleBold : StyleNone);
        cur_row++;
    }

    // 3. 当前高亮商品详情说明卡片 + 公平隔离规则
    const ShopItemDef& sel = catalog[static_cast<size_t>(std::clamp(selected_index_, 0, 3))];
    Pixel sel_accent = ShopItemAccent(theme, sel.id);
    std::string trigger_key = kb.GetKeyLabel(ActionId::UseItem);
    std::string desc = zh ? sel.desc_zh : sel.desc_en;

    int toast_row = footer_row - (rich_layout ? 2 : 1);
    if (rich_layout && cur_row + 4 <= toast_row) {
        ui::DrawDivider(canvas, bx, cur_row++, box_w, theme.border_subtle, theme.bg_panel, true);
        int card_h = std::min(5, toast_row - cur_row);
        if (card_h >= 4) {
            std::string card_title = std::string(zh ? sel.name_zh : sel.name_en) +
                                     "  [" + trigger_key + "] " + Tr(TextId::ShopTriggerKeyLabel);
            ui::DrawCard(canvas, inner_x, cur_row, inner_w, card_h,
                         theme.bg_card, sel_accent, card_title, sel_accent, theme.bg_card, false);
            int d_inner_w = std::max(8, inner_w - 4);
            int desc_lines_budget = (card_h >= 5) ? 2 : 1;
            auto wrapped = WrapUtf8ByCols(desc, d_inner_w, desc_lines_budget);
            int dr = cur_row + 1;
            for (const auto& ln : wrapped) {
                if (dr < cur_row + card_h - 1) {
                    canvas.DrawTextRow(inner_x + 2, dr++, ln, theme.text_primary, theme.bg_card, false);
                }
            }
            if (dr < cur_row + card_h - 1) {
                std::string fair = TruncateUtf8Cols(Tr(TextId::ShopDetailFairRule), d_inner_w);
                canvas.DrawTextRow(inner_x + 2, dr, fair, theme.text_muted, theme.bg_card, false, StyleDim);
            }
            cur_row += card_h;
        }
    } else if (cur_row < toast_row) {
        std::string compact_desc = "[" + trigger_key + "] " + desc;
        canvas.DrawTextRow(inner_x, cur_row++, TruncateUtf8Cols(compact_desc, inner_w),
                           theme.text_secondary, theme.bg_panel, false);
        if (cur_row < toast_row) {
            canvas.DrawTextRow(inner_x, cur_row++, TruncateUtf8Cols(Tr(TextId::ShopDetailFairRule), inner_w),
                               theme.text_muted, theme.bg_panel, false, StyleDim);
        }
    }

    // 4. Toast 状态反馈行
    if (toast_row > by + 1 && toast_row < footer_row) {
        if (status_timer_ > 0.0f && !status_msg_.empty()) {
            // 将语义色映射到当前主题（确保浅色 Soft Paper 主题下依旧达到高对比度）
            Pixel msg_col = theme.accent_success;
            if (status_color_ == colors::ClassicRed) msg_col = theme.accent_danger;
            else if (status_color_ == colors::AmberYellow) msg_col = theme.accent_warning;
            else if (status_color_ == colors::CyberCyan) msg_col = theme.accent_primary;
            std::string trimmed = TruncateUtf8Cols(std::string(g.check) + " " + status_msg_, inner_w);
            int tx = inner_x + std::max(0, (inner_w - DisplayWidthUtf8(trimmed)) / 2);
            canvas.DrawTextRow(tx, toast_row, trimmed, msg_col, theme.bg_panel, false, StyleBold);
        } else {
            std::string idle_tip = zh
                ? ("提示: 结算页也可按 [" + kb.GetKeyLabel(ActionId::OpenShop) + "] 就地补货，暂停中禁购")
                : ("Tip: Press [" + kb.GetKeyLabel(ActionId::OpenShop) + "] on Game Over to restock (disabled on Pause)");
            std::string trimmed = TruncateUtf8Cols(idle_tip, inner_w);
            int tx = inner_x + std::max(0, (inner_w - DisplayWidthUtf8(trimmed)) / 2);
            canvas.DrawTextRow(tx, toast_row, trimmed, theme.text_muted, theme.bg_panel, false, StyleDim);
        }
    }

    if (rich_layout && footer_row - 1 > toast_row) {
        ui::DrawDivider(canvas, bx, footer_row - 1, box_w, theme.border_subtle, theme.bg_panel, true);
    }

    // 5. 底部快捷键提示条
    std::vector<ui::KeyHintItem> hints = {
        {kb.GetKeyLabel(ActionId::MoveUp) + "/" + kb.GetKeyLabel(ActionId::MoveDown), zh ? "选" : "Sel"},
        {"ENTER/SPACE", zh ? "购买一份" : "Buy Pack"},
        {kb.GetKeyLabel(ActionId::ToggleItemMode), zh ? "开关携带" : "Equip"},
        {"ESC/" + kb.GetKeyLabel(ActionId::OpenShop), zh ? "关闭" : "Close"}
    };
    ui::DrawKeyHintBar(canvas, inner_x, footer_row, inner_w, hints, theme, theme.bg_panel, true);
}

} // namespace retro
