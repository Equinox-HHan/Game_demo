#pragma once

#include "engine/ShopSystem.h"
#include "engine/TerminalCanvas.h"
#include "engine/TerminalDriver.h"
#include <array>
#include <string>

namespace retro {

class ShopOverlay {
public:
    ShopOverlay() = default;

    // focus_game_id 非空时自动将焦点定位到对应游戏商品行（如从 Dino 结算页按 [B] 打开）
    void Open(const std::string& focus_game_id = "");
    void Close();
    bool IsOpen() const { return open_; }

    // 商店期间若有购买或携带开关变更，关闭后供宿主触发后台 profile_json 推送
    bool ConsumeChangedOnClose();
    // 商店内主动打开携带物资开关时置位，供大厅自动关闭每日挑战实现严格互斥
    bool ConsumeSuppliesEnabledEvent();
    // 商店内主动切换过携带物资开关时置位，供 --items 会话判断是否覆盖初始 CLI 标志
    bool ConsumeSuppliesToggledEvent();

    // 处理按键；返回 true 表示已被商店消费
    bool HandleInput(KeyCode key);
    void Update(float dt);
    void Render(TerminalCanvas& canvas);

    // 刷新内存缓存（60 FPS Render() 严格零 SQLite 查询）
    void RefreshCache();

    // 自动化无头自测辅助接口
    int GetSelectedIndex() const { return selected_index_; }
    void SelectIndex(int index);
    int GetCachedWalletCoins() const { return cached_wallet_; }
    int GetCachedCharges(ShopItemId id) const;
    bool IsCachedItemModeEnabled() const { return cached_items_enabled_; }
    const std::string& GetStatusMessage() const { return status_msg_; }

private:
    void SetStatus(const std::string& msg, Pixel color, float duration = 2.6f);
    void PurchaseSelected();
    void ToggleSupplies();

    bool open_ = false;
    int selected_index_ = 0;

    // 内存只读缓存，保障 60 FPS Render() 零 SQLite 访问
    int cached_wallet_ = 0;
    std::array<int, static_cast<size_t>(ShopItemId::Count)> cached_charges_{};
    bool cached_items_enabled_ = false;

    bool changed_in_session_ = false;
    bool changed_on_close_ = false;
    bool supplies_enabled_event_ = false;
    bool supplies_toggled_event_ = false;

    std::string status_msg_;
    Pixel status_color_ = colors::RetroGreen;
    float status_timer_ = 0.0f;
};

} // namespace retro
