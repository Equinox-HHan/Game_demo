#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace retro {

enum class ShopItemId : uint8_t {
    DinoFlamethrower = 0, // 小恐龙 · 喷火器
    SnakeSlowdown    = 1, // 贪吃蛇 · 减速卡
    TetrisRewind     = 2, // 俄罗斯方块 · 时间倒流
    MarioStar        = 3, // 像素马里奥 · 无敌星
    Count            = 4
};

struct ShopItemDef {
    ShopItemId id;
    const char* code;           // "dino_flamethrower" / "snake_slowdown" / "tetris_rewind" / "mario_star"
    const char* game_id;        // "dino" / "snake" / "tetris" / "mario"
    const char* db_key;         // "shop.item.dino_flamethrower" 等
    const char* name_en;
    const char* name_zh;
    const char* short_tag_en;   // HUD 紧凑标签，如 "FLAME" / "SLOW" / "REWIND" / "STAR"
    const char* short_tag_zh;   // HUD 紧凑标签，如 "喷火" / "减速" / "倒流" / "无敌"
    const char* desc_en;
    const char* desc_zh;
    int price_coins = 0;        // 单份售价
    int pack_charges = 0;       // 单份增加可用次数
    int max_charges = 99;       // 持有上限
};

enum class ShopBuyStatus : uint8_t {
    Success = 0,
    InsufficientCoins,
    AtMaxCapacity,
    InvalidItem
};

struct ShopBuyResult {
    ShopBuyStatus status = ShopBuyStatus::InvalidItem;
    int added_charges = 0;
    int new_charges = 0;
    int remaining_coins = 0;
};

class ShopSystem {
public:
    static ShopSystem& Instance();

    void LoadFromDatabase();
    void SaveToDatabase(bool mark_profile_dirty = false) const;
    void ResetMemoryDefaults();

    // 商店目录查询
    static const std::array<ShopItemDef, static_cast<size_t>(ShopItemId::Count)>& GetCatalog();
    static const ShopItemDef& GetItemDef(ShopItemId id);
    static bool TryFindItemForGame(const std::string& game_id, ShopItemId& out_id);

    // 钱包与库存查询（纯内存 O(1)，供 60 FPS Render 安全读取）
    int GetWalletCoins() const { return wallet_coins_; }
    int GetCharges(ShopItemId id) const;
    int GetChargesForGame(const std::string& game_id) const;
    bool CanAfford(ShopItemId id) const;
    bool IsAtMaxCapacity(ShopItemId id) const;
    bool CanBuy(ShopItemId id) const; // 余额足够 && cur + pack <= max

    // 经济与消耗事务（立即持久化 SQLite + MarkProfileDirty）
    ShopBuyResult BuyItem(ShopItemId id);
    bool ConsumeCharge(ShopItemId id);        // 局内发动成功时扣 1 次
    void AddWalletCoins(int delta);           // 局后结算入账（纯手打局与道具局均入账）

    // 携带物资开关（持久化于 shop.items_enabled，默认 false）
    bool IsItemModeEnabled() const { return items_enabled_; }
    void SetItemModeEnabled(bool enabled, bool persist = true);
    bool ToggleItemMode(bool persist = true);

private:
    ShopSystem();
    ShopSystem(const ShopSystem&) = delete;
    ShopSystem& operator=(const ShopSystem&) = delete;

    static int ParseIntClamped(const std::string& raw, int min_v, int max_v, int fallback = 0);

    int wallet_coins_ = 0;
    std::array<int, static_cast<size_t>(ShopItemId::Count)> charges_{};
    bool items_enabled_ = false;
};

} // namespace retro
