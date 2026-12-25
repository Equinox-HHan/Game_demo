#include "engine/ShopSystem.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace retro {

namespace {

const std::array<ShopItemDef, static_cast<size_t>(ShopItemId::Count)> kShopCatalog = {{
    {
        ShopItemId::DinoFlamethrower,
        "dino_flamethrower",
        "dino",
        "shop.item.dino_flamethrower",
        "Flamethrower",
        "喷火器",
        "FLAME",
        "喷火",
        "0.35s / 40px flame cone incinerates cacti & birds ahead (0.4s CD).",
        "喷出 40px 扇形烈焰持续 0.35 秒焚毁前方仙人掌与翼龙（冷却 0.4 秒）。",
        15,
        10,
        99
    },
    {
        ShopItemId::SnakeSlowdown,
        "snake_slowdown",
        "snake",
        "shop.item.snake_slowdown",
        "Slowdown Card",
        "减速卡",
        "SLOW",
        "减速",
        "Cut speed to 50% for 8s (1.6s hold + 6.4s smooth cosine recovery).",
        "8 秒内先降速至 50%（前 1.6 秒稳态平台 + 后 6.4 秒半余弦平滑回速）。",
        20,
        10,
        99
    },
    {
        ShopItemId::TetrisRewind,
        "tetris_rewind",
        "tetris",
        "shop.item.tetris_rewind",
        "Time Rewind",
        "时间倒流",
        "REWIND",
        "倒流",
        "Rewind last 3 locked pieces, score, coins & queue (alive only).",
        "完整回溯最近 3 块已落定方块、分数、金币与后续队列（仅存活可发动）。",
        25,
        5,
        99
    },
    {
        ShopItemId::MarioStar,
        "mario_star",
        "mario",
        "shop.item.mario_star",
        "Super Star",
        "无敌星",
        "STAR",
        "无敌",
        "6s rainbow invincibility blasts Goombas for +200 pts (pits stay fatal).",
        "6 秒彩虹无敌撞飞板栗仔 +200 分（最后 1.5 秒快闪预警，掉深坑仍致命）。",
        20,
        5,
        99
    }
}};

std::string LowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

} // namespace

ShopSystem& ShopSystem::Instance() {
    static ShopSystem instance;
    return instance;
}

ShopSystem::ShopSystem() {
    ResetMemoryDefaults();
    LocalDatabase::Instance().SetWalletChangedCallback([this](int new_coins) {
        wallet_coins_ = std::clamp(new_coins, 0, LocalDatabase::kMaxWalletCoins);
    });
}

int ShopSystem::ParseIntClamped(const std::string& raw, int min_v, int max_v, int fallback) {
    if (raw.empty()) return fallback;
    char* endptr = nullptr;
    long long v = std::strtoll(raw.c_str(), &endptr, 10);
    if (endptr == raw.c_str() || *endptr != '\0') return fallback;
    if (v < min_v) return min_v;
    if (v > max_v) return max_v;
    return static_cast<int>(v);
}

void ShopSystem::ResetMemoryDefaults() {
    wallet_coins_ = 0;
    charges_.fill(0);
    items_enabled_ = false;
}

void ShopSystem::LoadFromDatabase() {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) {
        ResetMemoryDefaults();
        return;
    }

    wallet_coins_ = std::clamp(db.GetWalletCoins(), 0, LocalDatabase::kMaxWalletCoins);
    items_enabled_ = (db.GetConfig("shop.items_enabled", "0") == "1");
    for (size_t i = 0; i < static_cast<size_t>(ShopItemId::Count); ++i) {
        const ShopItemDef& def = kShopCatalog[i];
        charges_[i] = ParseIntClamped(db.GetConfig(def.db_key, "0"), 0, def.max_charges, 0);
    }
}

void ShopSystem::SaveToDatabase(bool mark_profile_dirty) const {
    LocalDatabase& db = LocalDatabase::Instance();
    if (!db.IsOpen()) return;

    db.SetConfig("shop.wallet_coins", std::to_string(std::clamp(wallet_coins_, 0, LocalDatabase::kMaxWalletCoins)));
    db.SetConfig("shop.wallet_init", "1");
    db.SetConfig("shop.items_enabled", items_enabled_ ? "1" : "0");
    for (size_t i = 0; i < static_cast<size_t>(ShopItemId::Count); ++i) {
        const ShopItemDef& def = kShopCatalog[i];
        int c = std::clamp(charges_[i], 0, def.max_charges);
        db.SetConfig(def.db_key, std::to_string(c));
    }
    if (mark_profile_dirty) {
        db.MarkProfileDirty();
    }
}

const std::array<ShopItemDef, static_cast<size_t>(ShopItemId::Count)>& ShopSystem::GetCatalog() {
    return kShopCatalog;
}

const ShopItemDef& ShopSystem::GetItemDef(ShopItemId id) {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) {
        return kShopCatalog[0];
    }
    return kShopCatalog[idx];
}

bool ShopSystem::TryFindItemForGame(const std::string& game_id, ShopItemId& out_id) {
    std::string g = LowerAscii(game_id);
    for (const auto& def : kShopCatalog) {
        if (g == def.game_id) {
            out_id = def.id;
            return true;
        }
    }
    return false;
}

int ShopSystem::GetCharges(ShopItemId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) return 0;
    return charges_[idx];
}

int ShopSystem::GetChargesForGame(const std::string& game_id) const {
    ShopItemId id = ShopItemId::DinoFlamethrower;
    if (!TryFindItemForGame(game_id, id)) return 0;
    return GetCharges(id);
}

bool ShopSystem::CanAfford(ShopItemId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) return false;
    return wallet_coins_ >= kShopCatalog[idx].price_coins;
}

bool ShopSystem::IsAtMaxCapacity(ShopItemId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) return true;
    const ShopItemDef& def = kShopCatalog[idx];
    return charges_[idx] >= def.max_charges || (charges_[idx] + def.pack_charges) > def.max_charges;
}

bool ShopSystem::CanBuy(ShopItemId id) const {
    return CanAfford(id) && !IsAtMaxCapacity(id);
}

ShopBuyResult ShopSystem::BuyItem(ShopItemId id) {
    ShopBuyResult res;
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) {
        res.status = ShopBuyStatus::InvalidItem;
        res.remaining_coins = wallet_coins_;
        return res;
    }

    const ShopItemDef& def = kShopCatalog[idx];
    LocalDatabase& db = LocalDatabase::Instance();
    if (db.IsOpen()) {
        wallet_coins_ = std::clamp(db.GetWalletCoins(), 0, LocalDatabase::kMaxWalletCoins);
    }

    int cur = charges_[idx];
    res.new_charges = cur;
    res.remaining_coins = wallet_coins_;

    // 防止玩家花全价却因 99 上限少拿次数：超出上限直接拒绝扣币
    if (cur >= def.max_charges || (cur + def.pack_charges) > def.max_charges) {
        res.status = ShopBuyStatus::AtMaxCapacity;
        return res;
    }

    if (wallet_coins_ < def.price_coins) {
        res.status = ShopBuyStatus::InsufficientCoins;
        return res;
    }

    int remaining = wallet_coins_ - def.price_coins;
    if (db.IsOpen()) {
        if (!db.TrySpendWalletCoins(def.price_coins, &remaining)) {
            wallet_coins_ = std::clamp(remaining, 0, LocalDatabase::kMaxWalletCoins);
            res.status = ShopBuyStatus::InsufficientCoins;
            res.remaining_coins = wallet_coins_;
            return res;
        }
        charges_[idx] = cur + def.pack_charges;
        db.SetConfig(def.db_key, std::to_string(charges_[idx]));
        // TrySpendWalletCoins 已调用 MarkProfileDirty()；此处保持最新库存一并落盘
    } else {
        wallet_coins_ = std::max(0, remaining);
        charges_[idx] = cur + def.pack_charges;
    }

    res.status = ShopBuyStatus::Success;
    res.added_charges = def.pack_charges;
    res.new_charges = charges_[idx];
    res.remaining_coins = wallet_coins_;
    return res;
}

bool ShopSystem::ConsumeCharge(ShopItemId id) {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ShopItemId::Count)) return false;
    if (charges_[idx] <= 0) return false;

    charges_[idx]--;
    const ShopItemDef& def = kShopCatalog[idx];
    LocalDatabase& db = LocalDatabase::Instance();
    if (db.IsOpen()) {
        db.SetConfig(def.db_key, std::to_string(charges_[idx]));
        db.MarkProfileDirty();
    }
    return true;
}

void ShopSystem::AddWalletCoins(int delta) {
    if (delta <= 0) return;
    LocalDatabase& db = LocalDatabase::Instance();
    if (db.IsOpen()) {
        db.AddWalletCoins(delta, true);
    } else {
        int64_t next = static_cast<int64_t>(wallet_coins_) + delta;
        wallet_coins_ = static_cast<int>(std::clamp<int64_t>(next, 0, LocalDatabase::kMaxWalletCoins));
    }
}

void ShopSystem::SetItemModeEnabled(bool enabled, bool persist) {
    items_enabled_ = enabled;
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("shop.items_enabled", enabled ? "1" : "0");
        LocalDatabase::Instance().MarkProfileDirty();
    }
}

bool ShopSystem::ToggleItemMode(bool persist) {
    SetItemModeEnabled(!items_enabled_, persist);
    return items_enabled_;
}

} // namespace retro
