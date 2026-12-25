# Spec: 复古物资商店与四合一主动道具系统（v1.5.0）

> **文档角色**：跨会话辅助编程权威规格书（Implementation-Ready Engineering Spec）。所有新会话在实现本功能前必须以本文档为准，严格遵守边界约束与验收标准。  
> **建议开发分支**：基于当前 `main`（v1.4.1 基线）新建 `version_1.5.0` 分支开发；**每次阶段性完成后仅做本地 `git commit`，未经用户明确指令禁止 `git push`**。

---

## 1. 目标、范围与开发边界（Intent & Boundaries）

### 1.1 目标（Objective）
为终端复古四合一平台（Terminal Retro Arcade）新增统一的「复古物资商店（Retro Supply Shop）」与四款游戏专属局内主动道具系统，形成 **「跨游戏赚金币 → 商店按份囤货 → 开启携带开关爽玩破局」** 的完整闭环，同时 100% 保护现有纯技巧排位榜与每日挑战的公平性。

### 1.2 验收标准（Success Criteria）
1. **零警告静态构建**：Windows `build.bat` 与 `CMakeLists.txt` 均完成更新，`build.bat` 零警告静态编译生成无外部 DLL 依赖的 `retro.exe`。
2. **经济与同步闭环**：
   - 老玩家升级后首次打开数据库，自动将现有历史累计金币（`SUM(personal_records.total_coins)`）初始化为商店初始可用余额，原历史累计金币统计不受消费影响。
   - 钱包余额与四款物资剩余次数存本机 SQLite，并通过现有 `accounts.profile_json` 随 `sync_code` 跨设备 LWW 同步，**零修改 Cloudflare D1 表结构与 Worker API**。
3. **公平隔离严格成立**：
   - 仅自由模式可用；大厅按 `[I]` 手动开启「携带物资」（默认关闭，防冲榜误触；与每日挑战 `[D]` 严格互斥）。
   - 仅在局内实际发动过 ≥1 次道具时标记为「道具局（Assisted）」：照常将本局赚取金币计入可消费钱包，但**不写入 `personal_records`/`weekly_records`/`leaderboards` 高分、不入云端排位同步队列、不覆写 `"pb"` 幽灵录像**。
4. **四款道具机制精确落地**：小恐龙喷火器、贪吃蛇减速卡（短平台 + 半余弦平滑 S 曲线）、俄罗斯方块时间倒流（完整回溯最近 3 块且防刷分、仅存活可用）、像素马里奥无敌星（6 秒彩虹撞飞板栗仔、掉坑致命）全部达标并具备独立视觉粒子与 8-bit 合成音效。
5. **交互与主题一致性**：`ShopOverlay` 复刻 `UiKit` 风格，完美适配 7 套 `UiTheme`（含 `Soft Paper` 浅色）、中英双语、3 种边框风格及窄终端（`80x44` / `54x24`）；大厅 `[B]` 与 Game Over 结算页 `[B]` 可开店补货，局内暂停严格禁止开店。
6. **全量自动化回归绿灯**：`.\retro.exe --test-all` 100% 通过（含新增 v1.5.0 全套无头商店/经济/云同步/四款道具自测，且既有 v1.0.x~v1.4.1 测试零回归）。

### 1.3 明确不做（Out of Scope / Deferred to V2）
- 不新增云端「道具独立排行榜」，不修改 `cloud/schema.sql` 与 `cloud/src/index.ts`。
- 「每日同种挑战（Daily Seed）」完全禁止携带或触发道具。
- 局内暂停（Pause）状态禁止打开商店现买现用。
- 首发不包含皮肤、主题、双倍金币卡等通用类商品。
- 俄罗斯方块「时间倒流」不支持封顶 Game Over 瞬间倒流复活。
- 商店不提供卖出/退款功能。

### 1.4 工程红线（Boundaries）
- **Always（必须做到）**：
  - 遵循项目 C++17 代码风格（`namespace retro`、成员尾随下划线 `foo_`、驼峰方法名、`UiTheme` 语义色、`Tr()`/`TrPick()` 双语）。
  - 60 FPS `Render()` 路径**严禁执行 SQLite 查询**（所有余额、库存数据必须在状态变更或 `Open()`/`RefreshShopState()` 时缓存到内存）。
  - 同步更新 `CMakeLists.txt` 与 `build.bat` 的源文件列表。
  - 每次提交前跑完 `.\build.bat` 与 `.\retro.exe --test-all`。
- **Ask First（改动前先问用户）**：
  - 任何需要修改 `cloud/schema.sql` 或 `cloud/src/index.ts` 的需求。
  - 调整已定稿的四款商品定价、单份次数、上限或数学曲线参数。
- **Never（严禁执行）**：
  - 未经用户明确要求执行 `git push`。
  - 修改第三方 `src/db/sqlite3.c/.h`。
  - 删除或弱化现有 `--test-all` 断言来凑绿灯。

---

## 2. 构建与验证命令（Commands）

```powershell
# 1. 创建版本分支（从 main 切出，如尚未创建）
git checkout -b version_1.5.0

# 2. Windows 静态编译（零警告、零外部运行时 DLL）
.\build.bat

# 3. 全量离线自动化回归测试（主验收入口）
.\retro.exe --test-all

# 4. 单项快速测试
.\retro.exe --test-games
.\retro.exe --test-lobby
.\retro.exe --test-db

# 5. 手工 CLI 冒烟验证
.\retro.exe shop
.\retro.exe dino --items
.\retro.exe snake --items
.\retro.exe tetris --items
.\retro.exe mario --items
```

---

## 3. 能力模块依赖图与推荐实施顺序（Capability Map）

```mermaid
flowchart LR
    M1["Phase 1: 经济与库存底座<br/>ShopSystem + LocalDatabase"] --> M2["Phase 2: 键位/音效/双语/接口<br/>KeyBindings + RetroAudio + I18n + IGame"]
    M2 --> M3["Phase 3: 商店 UI 与宿主集成<br/>ShopOverlay + AsciiLobby + main.cpp"]
    M2 --> M4["Phase 4: 四款游戏道具内核<br/>Dino + Snake + Tetris + Mario"]
    M3 --> M5["Phase 5: 说明书/设置/CLI/文档<br/>ManualOverlay + Settings + CLI"]
    M4 --> M5
    M5 --> M6["Phase 6: 全量自动化测试与编译验收<br/>RunV150ShopAndItemsSelfTest + build.bat"]
```

> **实施建议**：严格按 **Phase 1 → Phase 2 → Phase 3 → Phase 4（可逐游戏提交）→ Phase 5 → Phase 6** 顺序推进，每个 Phase 结束即编译验证，避免一次性修改几十个文件难以排查。

---

## 4. Phase 1：经济、库存与云同步底座设计

### 4.1 新增核心模块：`src/engine/ShopSystem.h` & `src/engine/ShopSystem.cpp`

设计单例 `ShopSystem`（风格对齐 `GameplayConfig` / `KeyBindings`），统一管理商品目录、钱包余额、库存数量、购买交易与携带开关状态：

```cpp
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
    int added_charges = 0;      // 实际增加次数（注意上限夹紧策略见下方）
    int new_charges = 0;
    int remaining_coins = 0;
};

} // namespace retro
```

#### 四款商品权威常量表（定稿不可擅改）

| `ShopItemId` | `game_id` | `db_key` | 英文 / 中文名 | 售价 (`price_coins`) | 单份次数 (`pack_charges`) | 持有上限 (`max_charges`) |
| :--- | :--- | :--- | :--- | :---: | :---: | :---: |
| `DinoFlamethrower` | `"dino"` | `"shop.item.dino_flamethrower"` | `Flamethrower` / `喷火器` | `15` | `+10` | `99` |
| `SnakeSlowdown` | `"snake"` | `"shop.item.snake_slowdown"` | `Slowdown Card` / `减速卡` | `20` | `+10` | `99` |
| `TetrisRewind` | `"tetris"` | `"shop.item.tetris_rewind"` | `Time Rewind` / `时间倒流` | `25` | `+5` | `99` |
| `MarioStar` | `"mario"` | `"shop.item.mario_star"` | `Super Star` / `无敌星` | `20` | `+5` | `99` |

#### 购买上限边界规则（防止浪费金币）
- 若当前库存已达 `max_charges` (`99`)：返回 `ShopBuyStatus::AtMaxCapacity`，**不扣币**。
- 若 `cur_charges + pack_charges > max_charges`（例如已有 `95` 次，买 `+10` 次）：
  - **推荐做法**：同样返回 `ShopBuyStatus::AtMaxCapacity`（或弹窗提示“剩余容量不足一份，请先消耗后再买”），避免花全价只拿到 4 次让玩家吃亏；或者夹紧至 99 并在 UI 明确标示。**请按“当 `cur_charges + pack_charges > max_charges` 时直接提示库存将超上限、拒绝扣费”实现（最公平无歧义），并保证当 `cur_charges == 99` 时必返 `AtMaxCapacity`。**
- 购买成功：扣除 `price_coins`，增加 `pack_charges`，写入 `LocalDatabase` 并调用 `MarkProfileDirty()`，触发 `SfxId::ShopBuy`。

#### 跨局状态与局内消耗接口
```cpp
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
    int GetWalletCoins() const;
    int GetCharges(ShopItemId id) const;
    int GetChargesForGame(const std::string& game_id) const;
    bool CanAfford(ShopItemId id) const;
    bool CanBuy(ShopItemId id) const; // 余额足够 && cur + pack <= max

    // 经济与消耗事务（立即持久化 SQLite + MarkProfileDirty）
    ShopBuyResult BuyItem(ShopItemId id);
    bool ConsumeCharge(ShopItemId id);        // 局内发动成功时扣 1 次
    void AddWalletCoins(int delta);           // 局后结算入账（纯手打局与道具局均入账）

    // 携带物资开关（持久化于 shop.items_enabled，默认 false）
    bool IsItemModeEnabled() const;
    void SetItemModeEnabled(bool enabled, bool persist = true);
    bool ToggleItemMode(bool persist = true);
};
```

### 4.2 `LocalDatabase` 扩展规范（`src/db/LocalDatabase.h/.cpp`）

#### 新增 `local_inventory` 持久化键（全部以 `shop.` 前缀命名）
- `shop.wallet_init`：`"1"` 表示已完成首次历史金币继承初始化
- `shop.wallet_coins`：非负整数字符串，当前可消费金币余额（范围夹紧 `[0, 10000000]`）
- `shop.items_enabled`：`"0"` / `"1"`，大厅「携带物资」开关（默认 `"0"`）
- `shop.item.dino_flamethrower`：`0..99`
- `shop.item.snake_slowdown`：`0..99`
- `shop.item.tetris_rewind`：`0..99`
- `shop.item.mario_star`：`0..99`

#### 关键改动清单（必须逐一检查）
1. **云端 Tier-2 同步白名单**：
   - 在 `LocalDatabase::IsSyncedPreferenceKey(const std::string& key)`（当前位于 `src/db/LocalDatabase.cpp:1902`）中增加：
     ```cpp
     if (key.rfind("shop.", 0) == 0) {
         return true;
     }
     ```
   - 如此 `ExportProfileSnapshot()` 与 `MergeCloudArchive()` 会自动通过现有 `accounts.profile_json`（16KB 限额）随 `sync_code` 同步钱包与库存，**无需任何 Cloudflare D1 / Worker 改动**。
2. **老玩家历史金币首次继承（`EnsureShopWalletInitializedLocked()`）**：
   - 在 `LocalDatabase::Open()` 初始化完表并执行完旧表迁移后调用。
   - 逻辑：检查 `local_inventory` 中是否存在 `shop.wallet_init == "1"`；若不存在，查询 `SELECT COALESCE(SUM(total_coins), 0) FROM personal_records;`，写入 `shop.wallet_coins = std::to_string(lifetime_coins)` 与 `shop.wallet_init = "1"`。
   - **重要边界**：首次自动初始化时**不要**调用 `MarkProfileDirty()`（保持 `profile_updated_at` 原值），这样一台刚装好的新设备绑定已有 `sync_code` 时，云端已有的 `profile_updated_at > 0` 会干净覆盖本机 0 币初值；而当老玩家首次花币或赚币时，再触发 `MarkProfileDirty()` 推送到云端。
   - 同样在 `MergeCloudArchive()` 合并完 `personal_records` 与 `cloud_prefs` 后，若 `shop.wallet_init` 仍不为 `"1"`（例如云端是 v1.4.x 旧档案不含 `shop.*`），重新执行一次 `EnsureShopWalletInitializedLocked()`，让合并后的生涯总金币自动成为初始余额！
3. **纯技巧局 vs 道具局的金币入账分离（极其重要！）**：
   - **纯技巧局**：游戏照旧调用 `LocalDatabase::SaveRunRecord(game_id, params, score, coins, cleared)`。在 `SaveRunRecord` 事务成功提交时，若 `safe_coins > 0`，同步给钱包加币（`AddWalletCoinsLocked(safe_coins)`，同时更新内存中 `ShopSystem` 或由调用层同步刷新，避免数据库与 `ShopSystem` 内存余额脱节！**最佳实践**：钱包唯一事实源由 `LocalDatabase` 提供原子方法 `GetWalletCoins()` / `AddWalletCoins(int)` / `TrySpendWalletCoins(int)`，`ShopSystem` 读写全部委托给 `LocalDatabase` 并维持内存镜像）。
   - **道具局（`used_item_in_run == true`）**：四款游戏在结算落盘处判断 `if (used_item_in_run_)`：
     - **禁止**调用 `db.SaveRunRecord(...)`！
     - **禁止**调用 `PersistCompletedGhostRun(...)` 与 `db.SaveDailyRecord(...)`！
     - **改为**调用 `db.RecordAssistedRun(game_id, coins)`：仅当 `coins > 0` 时给 `shop.wallet_coins` 增加 `coins` 并 `MarkProfileDirty()`，绝不触碰 `personal_records`、`weekly_records`、`leaderboards`、`sync_queue`、`record_sync_queue` 与 `ghost_replays`。
   - **特别注意云同步触发**：`ShopSystem::BuyItem()` / `ConsumeCharge()` / `RecordAssistedRun()` 调用 `MarkProfileDirty()` 后，可顺手通知 `CloudSyncWorker::Instance().NotifyScoreSaved()`（或由商店关闭/下次 sync 推送档案，参考 `SettingsOverlay` 关闭时推送档案的做法，避免买一件就打一次 HTTP 造成频繁请求——建议：**购买和局后入账标脏，商店关闭与局结束时触发一次异步 `RequestProfilePush()`**）。

---

## 5. Phase 2：键位、音效、双语与 `IGame` 接口扩展

### 5.1 `KeyBindings`（`src/engine/KeyBindings.h/.cpp`）
在 `enum class ActionId`（`Count` 之前）新增 3 个动作：
- `UseItem`：默认 **`KeyCode::KeyE`**（存储键 `"bind.use_item"`，名称 `"Use Supply Item"` / `"发动携带物资"`）
- `OpenShop`：默认 **`KeyCode::KeyB`**（存储键 `"bind.open_shop"`，名称 `"Open Supply Shop"` / `"打开物资商店"`）
- `ToggleItemMode`：默认 **`KeyCode::KeyI`**（存储键 `"bind.toggle_item_mode"`，名称 `"Toggle Equip Supplies"` / `"开关携带物资"`）

> 校验：`E`、`B`、`I` 在当前全部 18 个 `ActionId` 以及大厅快捷键中均为 100% 空闲键位。自动继承 `SettingsOverlay` 改键列表与冲突互换机制，无需特殊处理。

### 5.2 `RetroAudio`（`src/engine/RetroAudio.h/.cpp`）
在 `enum class SfxId`（`Count` 之前）新增 6 段纯内存 8-bit PCM 合成音效：
- `ShopBuy`：清脆上升双音和弦（金币成交感，类似升级/收银叮咚）
- `ShopError`：低沉短促双嗡鸣（余额不足 / 达上限 / 冷却中提示）
- `ItemFlame`：LFSR 白噪声带通呼啸 + 低频方波（喷火器烈焰喷射声）
- `ItemSlowdown`：三角波/方波平滑下行滑音（时间变慢降调声）
- `ItemRewind`：快速倒放式上行琶音脉冲（磁带倒带时间倒流声）
- `ItemStar`：轻快连续高音彩虹琶音（经典无敌星激活欢快音色）

### 5.3 `I18n`（`src/engine/I18n.h/.cpp`）
为商店标题、余额标签、购买成功/余额不足/达上限提示、携带物资开关 Toast、道具局徽章、四款物资文案、大厅/结算页快捷提示等补全完整中英文 `TextId`（确保 `RunI18nSelfTest()` 遍历全部 `TextId::Count` 均非空）。

### 5.4 `IGame` 接口扩展（`src/games/IGame.h`）
遵循项目向后兼容约定，增加带默认空实现的可选虚函数：
```cpp
// v1.5.0: 物资商店与主动道具生命周期钩子
virtual void SetItemModeEnabled(bool enabled) { (void)enabled; }
virtual bool IsItemModeEnabled() const { return false; }
virtual bool IsAssistedRun() const { return false; }
virtual void RefreshShopState() {} // 结算页开关商店补货后同步最新内存库存与余额
```

---

## 6. Phase 3：商店 UI (`ShopOverlay`)、大厅与主循环集成

### 6.1 新建 `src/ui/ShopOverlay.h` & `src/ui/ShopOverlay.cpp`
- **视觉规范**：完全复用 `ui::DrawModal` / `ui::DrawCard` / `ui::DrawDivider` / `ui::DrawBadge` / `ui::DrawKeyHintBar`，严格使用 `GetUiTheme(canvas.GetPalette())` 语义色（适配全部 7 套主题含 `Soft Paper` 浅色主题）和 `BorderStyle`（圆角/直角/ASCII）。
- **零查询渲染**：`Open(const std::string& focus_game_id = "")` 时从 `ShopSystem` 读取钱包余额、4 件物资库存、携带开关状态到缓存字段；每次购买或切开关后更新缓存，60 FPS `Render()` 零 SQLite 调用。
- **信息布局（响应自适应标准 `120x80` 与紧凑 `80x44` / `54x24`）**：
  - **顶栏**：标题 `RETRO SUPPLY SHOP / 复古物资商店` + 右侧金色高亮当前余额胶囊 `[COINS: 120]` + 携带模式状态胶囊 `[SUPPLIES: ON/OFF]`。
  - **主体商品列表（4 行，对应四合一游戏）**：
    - 每行显示：焦点箭头 `›`、所属游戏色标胶囊（`DINO` / `SNAKE` / `TETRIS` / `MARIO`）、物资名称、单份价格与次数（如 `15c -> +10`）、当前库存（如 `x10 / 99`）及状态标签（可购 / 余额不足 / 已满）。
    - 下方详情说明卡片：动态展示当前高亮商品的详细机制说明（含衰减曲线/回溯步数/时长等）、默认触发键帽 `[E]`（实时从 `KeyBindings::GetKeyLabel(ActionId::UseItem)` 读取）以及公平规则提示（“自由局触发后标为道具局，不计入排位”）。
  - **底栏提示（`DrawKeyHintBar`）**：`[↑↓] 选择` · `[Enter/Space] 购买一份` · `[I] 开关携带物资` · `[Esc/B] 关闭`。
  - **交互与 Toast**：
    - `Open(focus_game_id)` 传入具体游戏 ID（如从 Dino 结算页按 `[B]` 打开）时，默认焦点自动定位到该游戏商品行！
    - 购买成功：播放 `SfxId::ShopBuy`，刷新余额/库存，弹出绿色 Toast；余额不足或达 99 上限：播放 `SfxId::ShopError`，弹出警告色 Toast。
    - 商店关闭时，若期间发生过购买或开关变动，置位 `dirty_on_close_` 供宿主通知 `CloudSyncWorker` 推送档案（或直接触发后台静默推送）。

### 6.2 `AsciiLobby`（`src/lobby/AsciiLobby.h/.cpp`）
- **顶栏/玩家信息区**：明确区分展示当前可用余额（`WALLET` / `钱包金币`）与历史总产出，或在现有位置展示可用钱包余额；右侧卡片额外显示当前选中游戏的专属物资及库存（例如 `喷火器 x10`）。
- **携带物资模式与每日模式互斥**：
  - 在大厅按 `ActionId::ToggleItemMode`（默认 `[I]`）：切换 `ShopSystem::Instance().ToggleItemMode(true)`。
  - **互斥规则**：
    - 当用户在大厅开启「携带物资」时，若当前处于 `daily_mode_`，自动关闭 `daily_mode_` 并弹出提示 Toast（如“已切换为携带物资模式（每日挑战已关闭）”）。
    - 当用户在大厅按 `[D]` 开启「每日同种挑战」时，自动关闭携带物资状态（或进入每日挑战时强行向游戏传递 `SetItemModeEnabled(false)`，且在大厅展示徽章清晰区分：`[FREE]` / `[SUPPLIES ON]` / `[DAILY]` 三态一目了然）。
- **商店入口**：大厅按 `ActionId::OpenShop`（默认 `[B]`）打开 `ShopOverlay`（默认焦点对准当前选中卡带对应的游戏！）。
- **底栏快捷键**：在 `DrawFooter` 中加入 `[B] 商店` 与 `[I] 物资`。

### 6.3 `RunGameSession` & `RunAsciiLobby`（`src/main.cpp`）
1. **启动游戏时传递携带状态**：
   - 在 `ConfigureGameChallengeAndGhost(...)` 或 `RunGameSession(...)` 初始化阶段：
     - 若是每日挑战（`effective.IsDaily()`）：强制 `game->SetItemModeEnabled(false)`（铁律：每日挑战禁道具）。
     - 若是自由模式：若 CLI 指定 `--items` 则 `true`，否则读取 `ShopSystem::Instance().IsItemModeEnabled()`，传入 `game->SetItemModeEnabled(enabled)`。
2. **结算页就地补货（仅 Game Over 允许，局内暂停严格禁止）**：
   - 在 `RunGameSession` 中与 `SettingsOverlay`、`ManualOverlay`、`BossScreen` 同级维护 `ShopOverlay shop;`。
   - 输入优先级：`boss` → `settings` → `manual` → `shop` → 全局热键 → 游戏。
   - **触发条件**：当 `!shop.IsOpen() && !settings.IsOpen() && !manual.IsOpen() && game->IsGameOver() && kb.Matches(key, ActionId::OpenShop)` 时，调用 `shop.Open(game->GetGameId())` 并播放 `SfxId::MenuSelect`！
   - 当游戏**未结束**（包括正常运行或暂停状态）按下 `[B]` 时，**严禁打开商店**。
   - 当 `shop` 从打开变为关闭时：
     - 调用 `game->RefreshShopState()`（同步最新余额、库存与携带开关状态，这样紧接着按 `[R]` 重开立刻生效）。
     - 触发现有 `game->OnOverlayClosed()` 防串键误跳保护。
     - 若 `shop.ConsumeChangedOnClose()`，通知后台云同步推送 `profile_json`。
   - 同时：当 `CloudSyncWorker::Instance().ConsumeArchiveMergedFlag()` 或 `settings.ConsumeAccountChanged()` 发生时，除了 `LoadUserPreferences`，也必须调用 `ShopSystem::Instance().LoadFromDatabase()` 与 `game->RefreshShopState()`！
3. **CLI 扩展（`src/main.cpp`）**：
   - `retro shop`：直接以终端全屏模式打开交互式商店界面（按 `Esc/Q` 退出并清理终端），或支持 `retro shop list` / `retro shop buy <dino|snake|tetris|mario>` 便捷子命令（可选加分项，至少要支持 `retro shop` 交互式直达）。
   - `retro <dino|snake|tetris|mario> --items`：单次直启自由模式并启用携带物资（若同时传 `retro daily ... --items`，明确打印冲突报错退出非零码，保护每日挑战公平性）。
   - 同步更新 `ShowRetroGuide()` 帮助文案。

---

## 7. Phase 4：四合一游戏道具详细工程规格

### 7.0 四款游戏通用铁律
1. **每日挑战强制锁死**：若 `challenge_cfg_.IsDaily()` 为真，无视任何开关，`item_mode_enabled_` 强制为 `false`。
2. **首次消耗才标为道具局**：每局 `Reset()` 重置 `used_item_in_run_ = false`。仅当玩家成功消耗 ≥1 次库存时，才将 `used_item_in_run_ = true`。
3. **结算分流**：
   - 若 `!used_item_in_run_`：完全走现有逻辑（`SaveRunRecord` + 正常更新 `high_score_` + 正常保存 `"pb"` 幽灵 + 正常给钱包加币）。
   - 若 `used_item_in_run_`：
     - 调用 `db.RecordAssistedRun(GetGameId(), coins_earned)` 仅将本局金币入钱包；
     - **不调用** `SaveRunRecord`、**不更新** `high_score_`、**不置位** `is_new_record_`、**不覆盖** `"pb"` 幽灵；
     - Game Over 结算弹窗上清晰显示 `[道具局 / ASSISTED]` 徽章及“本次不计入排位榜，金币已入钱包”提示，并新增 `[B] 商店补货` 快捷提示！
4. **HUD 展示**：开启携带物资模式时，在各游戏 HUD 合适位置显示：`[E] 物资名 xN`（激活期间展示彩色倒计时进度条，触发后展示 `[道具局]` 徽章）。

---

### 7.1 小恐龙 · 喷火器（`src/games/dino/DinoGame.h/.cpp`）

- **商品映射**：`ShopItemId::DinoFlamethrower`（`15 币 / +10 次`）。
- **核心常量**：
  - `kFlameDuration = 0.35f`（火焰持续喷射时长，秒）
  - `kFlameCooldown = 0.40f`（从触发开始的防连按冷却，秒）
  - `kFlameRangePx = 40.0f`（前方有效射程，像素）
  - `kFlameHalfHStart = 2.5f`、`kFlameHalfHEnd = 8.5f`（纵向扇面半高从恐龙口部线性扩散至末端）
  - `kFlameObstacleBonusScore = 25`（焚毁 1 个障碍的趣味加分，**不直接加金币**；分值增长仍按原逻辑或注意防刷币——**为彻底杜绝“喷火加分凑 100 分白嫖 1 币”的套利，焚毁障碍仅播放视觉/音效并清除障碍，不额外赠送积分或金币**，更干净直接！）
- **触发条件**：
  - `item_mode_enabled_ && !challenge_cfg_.IsDaily() && !is_game_over_ && flame_cooldown_ <= 0.0f`。
  - 跑动、跳跃、下蹲三种存活状态**均可发动**。
  - 调用 `ShopSystem::Instance().ConsumeCharge(ShopItemId::DinoFlamethrower)`；库存为 0 时播 `SfxId::ShopError`（无扣费，不标道具局）。
  - 成功后：`used_item_in_run_ = true`、`flame_timer_ = kFlameDuration`、`flame_cooldown_ = kFlameCooldown`、播 `SfxId::ItemFlame`、触发轻度震屏 `TerminalCanvas::RequestGlobalShake(1, 0.10f)`。
- **动态火焰几何与判定顺序**：
  - 每帧 `Update(dt)` 中，**必须先更新火焰并做焚毁检测，再执行 `CheckCollisions()`**，保证贴脸救命同帧生效！
  - 口部实时坐标：
    - 站立/跳跃：`origin_x = dino_x_ + 11.0f`，`origin_y = ground_y_ - dino_y_ - 9.0f`
    - 下蹲：`origin_x = dino_x_ + 13.0f`，`origin_y = ground_y_ - 4.0f`
  - 障碍物 `obs` 被焚毁判定：
    - 水平重叠区间 `d0 = std::max(0.0f, obs.x - origin_x)`，`d1 = std::min(kFlameRangePx, obs.x + obs.width - origin_x)`；若 `d1 > d0`：
    - 取区间内最大扩散半径 `half_h = kFlameHalfHStart + (kFlameHalfHEnd - kFlameHalfHStart) * (d1 / kFlameRangePx)`；
    - 火焰纵区间 `[origin_y - half_h, std::min(ground_y_, origin_y + half_h)]` 与障碍纵区间 `[obs.y, obs.y + obs.height]` 重叠即判定命中！
    - 命中后：移除该障碍物，在其中心生成 8~12 颗火橙/暗灰灰烬粒子（扩展 `DustParticle` 增加可选 `Pixel color` 字段复用粒子系统）。
- **渲染效果**：
  - 在 `Render()` 中绘制多层次动态像素火舌（内芯明黄 `{255, 240, 120}`、中段亮橙 `{255, 130, 35}`、外缘赤红 `{230, 50, 30}`），边缘随时间轻微抖动呈扇形渐变收尖。
- **自动化测试辅助接口**：`SimulateUseItem()`、`IsFlameActive()`、`GetFlameTimer()`。

---

### 7.2 贪吃蛇 · 减速卡（`src/games/snake/SnakeGame.h/.cpp`）

- **商品映射**：`ShopItemId::SnakeSlowdown`（`20 币 / +10 次`）。
- **核心常量与数学函数（已定稿）**：
  - `kSlowdownDuration = 8.0f`（总持续时长 8.0 秒）
  - `kSlowdownPlateauRatio = 0.20f`（前 20% = `1.6s` 维持满额稳态减速）
  - `kSlowdownMinSpeedFactor = 0.50f`（初始降至自然速度的 `50%`，即步进间隔翻倍）
  - 归一化进度 $u = \text{clamp}(\text{elapsed} / T, 0.0, 1.0)$；衰减强度系数 $f(u) \in [0, 1]$：
    $$f(u) = \begin{cases} 1.0, & u \le 0.20 \\ \frac{1}{2}\left(1 + \cos\left(\pi \cdot \frac{u - 0.20}{0.80}\right)\right), & u > 0.20 \end{cases}$$
  - 实时速度倍率 $m(u) = 1.0 - (1.0 - 0.50) \cdot f(u) = 1.0 - 0.50 \cdot f(u) \in [0.50, 1.00]$。
  - 实时有效步进间隔：
    $$I_{\text{eff}}(t) = \frac{I_{\text{natural}}}{m(t / T)}$$
    - $t \in [0, 1.6\text{s}]$：$f(u)=1 \Rightarrow m=0.5 \Rightarrow I_{\text{eff}} = 2.0 \cdot I_{\text{natural}}$（速度减半）；
    - $t = 4.8\text{s}$ ($u=0.6$)：$f(0.6)=0.5 \Rightarrow m=0.75 \Rightarrow I_{\text{eff}} = 1.333 \cdot I_{\text{natural}}$；
    - $t = 8.0\text{s}$ ($u=1.0$)：$f(1.0)=0 \Rightarrow m=1.0 \Rightarrow I_{\text{eff}} = I_{\text{natural}}$（导数为 0，平滑归位）。
- **边界与防漏洞细节**：
  - `step_interval_` 继续严格保存**自然速度间隔**（由 `RecomputeStepInterval()` 仅按 `foods_eaten_count_`、`speed_params_`、`active_accel_alpha_` 计算）。
  - `Update(dt)` 中先推进 `slowdown_elapsed_ += dt`（超过 `8.0s` 时自动关闭 `slowdown_active_`），再以 `float eff_interval = GetEffectiveStepInterval()` 驱动 `step_timer_`！
  - 如此：若技能期间没吃红苹果，结束瞬间严格等于发动前速度；若技能期间吃了红苹果，结束时平滑归位到当前长度对应的自然速度，避免无限续杯卡掉增速。
  - **激活期防重触**：`if (slowdown_active_)` 时再按道具键播放 `SfxId::ShopError` 并拒绝扣次。
  - 暂停时（`is_paused_`）同步冻结 `slowdown_elapsed_` 倒计时。
- **渲染与反馈**：
  - 激活期间，棋盘边框微染冰蓝/青色脉冲，蛇身点缀轻微冷色光晕提示，HUD 用 `ui::DrawProgressBar` 渲染减速剩余时长条与当前速度倍率（如 `SLOW 50%` → `85%`）。
- **自动化测试辅助接口**：`SimulateUseItem()`、`IsSlowdownActive()`、`GetSlowdownElapsed()`、`GetEffectiveStepInterval()`、`ComputeSlowdownSpeedFactor(float progress)`（`static` 纯函数，便于单测精确校验边界点 $u=0, 0.2, 0.6, 1.0$ 与单调性！）。

---

### 7.3 俄罗斯方块 · 时间倒流（`src/games/tetris/TetrisGame.h/.cpp`）

- **商品映射**：`ShopItemId::TetrisRewind`（`25 币 / +5 次`）。
- **核心常量**：`kRewindPieces = 3`（回溯最近 3 个已落定方块之前），快照队列上限 `kMaxRewindSnapshots = kRewindPieces + 1`（即 `4` 个回合起点快照）。
- **完整确定性快照结构体 `TetrisTurnSnapshot`**：
  ```cpp
  struct TetrisTurnSnapshot {
      std::vector<std::vector<TetrominoType>> grid;
      std::vector<TetrominoType> bag;
      std::deque<TetrominoType> next_queue;
      std::mt19937 rng;
      TetrominoType current_piece = TetrominoType::None;
      int piece_x = 0;
      int piece_y = 0;
      int piece_rot = 0;
      TetrominoType hold_piece = TetrominoType::None;
      bool can_hold = true;
      int score = 0;
      int lines_cleared = 0;
      int level = 1;
      int coins = 0;
  };
  ```
- **精确抓拍与回溯逻辑（严防 off-by-one 与刷分漏洞）**：
  1. 在 `Reset()` 清空 `rewind_history_`。
  2. 在 `SpawnPiece(type, reset_hold)` 中：当 **`reset_hold == true`**（即每一颗新方块回合开始，而非 `HoldCurrentPiece()` 触发的换块）且出生点合法（`!is_game_over_`）时，压入当前完整快照 `PushRewindSnapshot()`；若 `rewind_history_.size() > kMaxRewindSnapshots`（即 `> 4`），执行 `rewind_history_.pop_front()`。
     - 追踪校验：
       - 开局生成第 1 块：`[S1]`（已落 0 块，不可回溯）；
       - 第 1 块落定、生成第 2 块：`[S1, S2]`（已落 1 块 → 回溯到 `S1`）；
       - 第 2 块落定、生成第 3 块：`[S1, S2, S3]`（已落 2 块 → 回溯到 `S1`）；
       - 第 3 块落定、生成第 4 块：`[S1, S2, S3, S4]`（已落 3 块 → 回溯到 `S1`，撤销最后 3 块！）；
       - 第 4 块落定、生成第 5 块：`[S2, S3, S4, S5]`（已落 4 块 → 回溯到 `S2`，精确撤销 #2、#3、#4 这最近 3 块！）。
  3. **触发条件**：
     - 必须满足：`item_mode_enabled_ && !challenge_cfg_.IsDaily() && !is_game_over_ && !is_paused_`（**严禁在 Game Over 时复活**）。
     - 必须满足：`rewind_history_.size() >= 2`（至少已有 1 块落定；0 块落定时按道具键播 `SfxId::ShopError`，不浪费库存！）。
     - 若处于 `is_clearing_`（0.16s 消行闪烁瞬间），允许直接中断消行动画并回溯到 `rewind_history_.front()`（因为此时该落块尚未触发新 `SpawnPiece`，`front()` 正好是最近最多 3 块之前，同时清零 `is_clearing_` 与 `cleared_rows_`）。
  4. **回溯执行**：
     - 消耗 1 次库存成功 → `used_item_in_run_ = true`；
     - 取出 `TetrisTurnSnapshot target = rewind_history_.front();`
     - 还原 `grid_`、`bag_`、`next_queue_`、`rng_`、`current_piece_`、`piece_x_`、`piece_y_`、`piece_rot_`、`hold_piece_`、`can_hold_`、`score_`、`lines_cleared_`、`level_`、`coins_`；
     - 重置瞬态：`gravity_timer_ = 0`、`lock_delay_timer_ = 0`、`lock_resets_count_ = 0`、`is_on_ground_ = false`、`is_clearing_ = false`、`cleared_rows_.clear()`、`das_dir_ = 0`、`das_timer_ = 0`、`arr_timer_ = 0`、`RecomputeGravityInterval()`；
     - 将 `rewind_history_` 重置为仅含 `{target}`（防止连续空按在同一快照上重复浪费次数！）；
     - 播 `SfxId::ItemRewind` + 触发棋盘短暂青紫色“时间波纹”特效 `rewind_fx_timer_ = 0.45f` + 轻震屏。
- **自动化测试辅助接口**：`SimulateUseItem()`、`GetRewindHistorySize()`、`GetRewindFxTimer()`。

---

### 7.4 像素马里奥 · 无敌星（`src/games/mario/MarioGame.h/.cpp`）

- **商品映射**：`ShopItemId::MarioStar`（`20 币 / +5 次`）。
- **核心常量**：
  - `kStarDuration = 6.0f`（无敌星总持续时长 6.0 秒）
  - `kStarBlinkWarnSec = 1.5f`（最后 1.5 秒加快闪烁/降饱和提示即将结束）
  - `kStarKillScore = 200`（无敌撞飞每个板栗仔的基础得分，可接入连击或固定 +200 并飘字）
- **触发条件**：
  - `item_mode_enabled_ && !challenge_cfg_.IsDaily() && state_ == MarioState::Normal && !is_paused_ && !is_game_over_ && !star_active_`（激活期防重复误触，已激活时播 `SfxId::ShopError`）。
  - 扣次成功 → `used_item_in_run_ = true`、`star_active_ = true`、`star_timer_ = kStarDuration`、`star_flash_phase_ = 0.0f`、播 `SfxId::ItemStar`、马里奥周围爆出一圈金色星尘粒子。
- **物理与碰撞规则**：
  - `Update(dt)` 中仅当 `state_ == MarioState::Normal && !is_paused_` 递减 `star_timer_`，归零自动结束无敌态；触碰旗杆进入 `FlagSliding` 时同步收起无敌态。
  - 在 `CheckEntityCollisions()` 中：
    - 当 `star_active_` 为真，马里奥与任何存活未压扁的板栗仔 `g` 发生 `mario_box_.Intersects(g.box)` 碰撞时（无论上方、侧面还是下方接触）：
      - **绝不触发 `TriggerDeath()`**；
      - 直接击杀该板栗仔：`g.is_alive = false`、`g.is_squished = true`、`g.squish_timer = 0.25f`，增加 `score_ += kStarKillScore`，调用 `AddFloatingText(..., "+200", theme.accent_gold)`，在板栗仔位置生成星尘飞溅粒子，播 `SfxId::Stomp`！
  - **深坑铁律**：`mario_box_.y > level_map_.GetHeightPixels() + 16.0f` 掉坑判定**保持照常触发 `TriggerDeath()`**，无敌星不能免疫掉坑！
- **渲染效果**：
  - 在 `DrawMario()` 中，若 `star_active_`：
    - 按 `star_flash_phase_` 高频轮换彩虹 24-bit TrueColor 调色盘（红/橙/黄/绿/青/紫），最后 `1.5s` 与原色交替快闪作为到期预警；
    - 奔跑与跳跃时在马里奥身后定期生成彩色像素星尘（复用 `BrickDebris` 或新增轻量 `StarSparkle` 结构体）。
  - HUD 显示无敌星倒计时进度条与 `[STAR 4.2s]` 胶囊。
- **自动化测试辅助接口**：`SimulateUseItem()`、`IsStarActive()`、`GetStarTimer()`。

---

## 8. 文件改动清单（File Touch Map）

### 新增文件（4 个）
1. `src/engine/ShopSystem.h`
2. `src/engine/ShopSystem.cpp`
3. `src/ui/ShopOverlay.h`
4. `src/ui/ShopOverlay.cpp`

### 修改文件（预计 16 个，严禁改动 `cloud/*` 与 `sqlite3.*`）
- **构建脚本**：`CMakeLists.txt`、`build.bat`（加入 `ShopSystem.cpp` 与 `ShopOverlay.cpp`，版本号同步标注 `1.5.0`）
- **数据库**：`src/db/LocalDatabase.h`、`src/db/LocalDatabase.cpp`（`shop.*` 同步白名单、首次钱包继承、钱包原子读写、`RecordAssistedRun`）
- **核心引擎**：`src/engine/KeyBindings.h/.cpp`、`src/engine/RetroAudio.h/.cpp`、`src/engine/I18n.h/.cpp`、`src/games/IGame.h`
- **大厅与 UI**：`src/lobby/AsciiLobby.h/.cpp`、`src/ui/ManualOverlay.cpp`（动态展示 `[E]`/`[B]`/`[I]` 及四款物资说明）、`src/ui/SettingsOverlay.cpp`（自动包含新增 3 个 `ActionId` 改键项，核查行高与滚动无越界）
- **四款游戏**：
  - `src/games/dino/DinoGame.h/.cpp`
  - `src/games/snake/SnakeGame.h/.cpp`
  - `src/games/tetris/TetrisGame.h/.cpp`
  - `src/games/mario/MarioGame.h/.cpp`
- **主宿主与测试**：`src/main.cpp`（`RunAsciiLobby`、`RunGameSession`、`retro shop` / `--items`、`ShowRetroGuide`、`RunV150ShopAndItemsSelfTest()` 并挂入 `--test-all`）
- **架构文档**：实现完成并通过验收后同步更新 `GEMINI.md` 进度总览至 `v1.5.0`

---

## 9. 自动化无头验收测试矩阵（`RunV150ShopAndItemsSelfTest()`）

在 `src/main.cpp` 新增 `RunV150ShopAndItemsSelfTest()` 并挂入 `--test-all`，必须覆盖以下全部断言（均使用独立临时 `.db` 文件并在结束时 `CleanupSqliteTestFiles`）：

1. **老玩家钱包继承与独立性**：
   - 先写入多款游戏 `SaveRunRecord`（累计金币如 55），重开新 DB 会话初始化 `ShopSystem`，断言 `GetWalletCoins() == 55`；
   - 购买 1 份喷火器（15 币）后，断言 `GetWalletCoins() == 40`、`GetCharges(DinoFlamethrower) == 10`，且原 `GetLifetimeSummary()` 累计金币仍为 `55` 不缩水。
2. **交易边界保护**：
   - 余额不足买商品返回 `InsufficientCoins` 且余额/库存不变；
   - 囤货至 `90+`（或 `99`）再买超出上限 `99` 时返回 `AtMaxCapacity` 且不扣币。
3. **跨设备 `profile_json` 云存档同步闭环**：
   - `ExportProfileSnapshot().profile_json` 包含 `shop.wallet_coins` 与 `shop.item.*`；
   - 模拟新设备 `MergeCloudArchive()`（云端时间戳更新），断言本地钱包与四款物资库存 100% 还原。
4. **排位隔离与每日挑战禁令**：
   - 道具局触发道具并赚取金币后死亡：断言 `shop.wallet_coins` 正确增加，而 `personal_records.high_score`、`weekly_records.high_score`、`GetPendingParamSyncCount()` 与 `"pb"` 幽灵均**零污染**；
   - 纯技巧局（即使携带开关打开但全程未按 `[E]`）：断言正常记录 `high_score` 且正常加钱包金币；
   - 每日挑战模式下强制无法激活任何道具。
5. **小恐龙喷火器专项**：
   - 刷出 `CactusTall` 与 `BirdLow` 在前方 `25px` 处，触发 `SimulateUseItem()` 并步进 1 帧，断言障碍被清零、恐龙存活、库存 `-1`、立即再按被 `0.4s` 冷却拦截不重复扣次。
6. **贪吃蛇减速卡数学曲线专项**：
   - 校验纯函数：`u=0.0` 返回 `0.50`、`u=0.20` 返回 `0.50`、`u=0.60` 约 `0.75`、`u=1.0` 返回 `1.00`，且在 `[0.20, 1.0]` 严格单调递增；
   - 局内发动后验证 `GetEffectiveStepInterval() == 2.0 * GetStepInterval()`，激活期内重按被拒，推进 `8.05s` 后 `IsSlowdownActive() == false` 且严格恢复发动前步进间隔。
7. **俄罗斯方块时间倒流专项**：
   - 开局 0 块落定时按 `SimulateUseItem()` 被拒且不扣库存；
   - 连续记录初始棋盘/分数/Next 队列并硬降 4 个方块（含消行得分加币），发动 `SimulateUseItem()`：断言精确回溯到第 2 块出生前快照（撤回最近 3 块），棋盘、分数、消行、本局金币与后续方块序列完全一致（防刷分）；
   - 封顶 Game Over 后按 `SimulateUseItem()` 严格无效（不可复活）。
8. **像素马里奥无敌星专项**：
   - 发动 `SimulateUseItem()` 后横向撞向板栗仔：断言马里奥存活、板栗仔死亡且得分 `+200`；
   - 激活期重按不重复扣次；推进 `6.1s` 后无敌态自然结束；
   - 无敌期内强制置入深坑下方 `y > level_height + 20`，断言依然触发死亡（掉坑致命）。
9. **商店 UI、大厅互斥与多视口渲染**：
   - 大厅 `[I]` 与 `[D]` 互斥切换校验；
   - `ShopOverlay` 在 `120x80`、`80x44`、`54x24` 三种视口 × 7 套主题下无越界渲染，模拟买货/切开关/退出状态同步。

---

## 10. 实施检查表（Execution Checklist）

- [ ] **Phase 1**：`ShopSystem.h/.cpp` + `LocalDatabase` 钱包继承 / `shop.*` 同步 / `RecordAssistedRun`
- [ ] **Phase 2**：`KeyBindings` (`E`/`B`/`I`) + `RetroAudio` (6 新音效) + `I18n` 双语词条 + `IGame` 虚钩子
- [ ] **Phase 3**：`ShopOverlay.h/.cpp` + `AsciiLobby` (`[B]`/`[I]`/`[D]` 互斥与展示) + `main.cpp` (`RunAsciiLobby` / `RunGameSession` Game Over 补货 / CLI)
- [ ] **Phase 4A**：`DinoGame` 喷火器（扇形火柱 + 粒子 + 冷却 + 道具局结算）
- [ ] **Phase 4B**：`SnakeGame` 减速卡（短平台半余弦曲线 + HUD 进度条 + 道具局结算）
- [ ] **Phase 4C**：`TetrisGame` 时间倒流（4 槽快照 + 3 块回溯 + 防刷分 + 存活限定）
- [ ] **Phase 4D**：`MarioGame` 无敌星（6s 彩虹闪烁 + 撞飞板栗仔 + 掉坑致命）
- [ ] **Phase 5**：`ManualOverlay` & `SettingsOverlay` 联动 + `CMakeLists.txt` & `build.bat` 更新
- [ ] **Phase 6**：`RunV150ShopAndItemsSelfTest()` 接入 `--test-all`，执行 `.\build.bat` + `.\retro.exe --test-all` 100% 绿灯，同步更新 `GEMINI.md` 并完成本地 `git commit`（不 push）
