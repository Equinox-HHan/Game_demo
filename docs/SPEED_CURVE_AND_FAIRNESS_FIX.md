# Spec: 游戏加速曲线重构、排位公平补漏与计时细节精修（v1.5.1）

> **文档角色**：跨会话实施级修复规格书（Implementation-Ready Fix Specification）。新会话在开始编码前必须完整通读本文档，并严格按 **Phase 1 → Phase 2 → Phase 3** 的优先级顺序执行。  
> **目标基线**：当前 `main`（v1.5.0 复古物资商店与四合一主动道具基线）  
> **建议开发分支**：基于 `main` 新建 `version_1.5.1`（如已存在则检出复用）  
> **Git 红线**：每阶段验收通过后执行本地 `git commit`；**未经用户明确指令，严禁执行 `git push`**。

---

## 1. 问题背景与修复总览

经全仓库速度与计时系统审计，确认以下三类待修项，按用户指定的严格优先级分为三个阶段推进：

| 优先级 | 阶段 | 核心议题 | 涉及模块 | 严重度 |
| :---: | :--- | :--- | :--- | :---: |
| **P0（先做）** | **Phase 1** | **核心加速曲线重构**：俄罗斯方块 & 贪吃蛇由“线性减时间间隔 $\Delta t$”重构为“等比指数平滑曲线”，彻底消除尾端双曲线暴走与高档位过早封顶 | `GameplayConfig`、`TetrisGame`、`SnakeGame`、`main.cpp`（自测） | 🔴 严重 |
| **P0（先做）** | **Phase 2** | **排位公平安全补漏**：堵死“低速/匀速开局刷高分 → 局内 `[O]` 切回标准挡结算冲榜”与“后台云同步合并篡改进行中单局参数”的双重漏洞 | `IGame`、`SettingsOverlay`、`DinoGame`、`SnakeGame`、`TetrisGame`、`main.cpp` | 🔴 高危 |
| **P1（最后）** | **Phase 3** | **计时与视觉细节精修**：方块/贪吃蛇步进计时器改有上限 `while`、贪吃蛇 `dt` 钳制前置、小恐龙匀速/满速满百提示修正与地面沙砾按真实速度滚动 | `TetrisGame`、`SnakeGame`、`DinoGame`、`main.cpp` | 🟡 优化 |

### 1.1 明确不做（Out of Scope）
- **零修改云端与数据库表结构**：不改动 `cloud/schema.sql`、`cloud/src/index.ts` 与 `src/db/CloudTypes.h`（现有 `(map_size, speed_tier, accel_bps)` 参数桶协议完全复用）。
- **不动像素马里奥（Mario）物理与速度体系**：马里奥为固定走/跑双速平台物理，不接入 `GameplayConfig`。
- **不改第三方库**：严禁修改 `src/db/sqlite3.c/.h`。
- **不削弱既有测试**：仅将 `v1.2.0` 自测中硬编码旧线性公式的精确数值断言更新为新等比公式断言，严禁删除或放宽任何无关测试。

### 1.2 验收标准（Definition of Done）
1. `.\build.bat` 零警告静态编译生成 `retro.exe`（无外部运行时 DLL 依赖）。
2. 俄罗斯方块在全部 4 挡速度及 $\alpha \in [0.0, 3.0]$ 下呈平滑单调等比提速，按消行数连续推进无整 10 行阶跃突跳；贪吃蛇四挡均在 23~30 颗红苹果区间平滑封顶，不再出现 `ExtraHigh` 11 颗即封顶失衡。
3. 排位安全双保险生效：
   - 正常游玩的进行中对局内按 `[O]` 修改当前游戏速度/增速/地图，或后台云档案合并完成时，**绝不改变进行中本局参数**，统一延后至下一局 / `[R]` 重开生效；
   - 即便内核层 `RefreshGameplayConfig()` 被直接调用并在活跃局内改动了参数，也会置位 `tuning_mutated_in_run_` 并在结算时强制走排位隔离路径（只发金币，零污染 `personal_records` / `weekly_records` / 同步队列 / PB 幽灵）。
4. Phase 3 四项精修全部落实并通过专项无头自测验证。
5. `.\retro.exe --test-all` 100% 绿灯通过（含新增 `RunV151SpeedAndFairnessSelfTest()` 全量回归矩阵）。
6. 同步更新 [GEMINI.md](file:///d:/Desktop/game_demo/GEMINI.md) 进度看板并完成本地 `git commit`（不 `git push`）。

---

## 2. Phase 1：核心加速曲线重构（优先执行）

### 2.1 根因简述
旧实现中俄罗斯方块与贪吃蛇均采用对**时间间隔 $\Delta t$ 做线性减法**（$\Delta t = \max(\Delta t_{\min}, \Delta t_0 - k \cdot x \cdot \alpha)$），且四个起始挡位共用同一个绝对减量（方块 `-70ms/级`、蛇 `-2ms/果`）：
- **俄罗斯方块（Medium 800→60ms）**：总速度倍率高达 `13.3×`。由于速度 $v = 1/\Delta t$，前 7 级每级仅提速 +10%~+18%，但 Lv.9→10 (+41%)、Lv.10→11 (**+70%**) 、Lv.11→12 (**+67%**) 出现双曲线断崖暴走；`ExtraHigh`（280ms 起）在 Lv.3→4 直接 +100%、Lv.4→5 再 +100%（40 行即封顶）；且每 10 行硬跳一级，12 列宽幅棋盘进一步拉长前期“慢热区”，放大骤然飙车感。
- **贪吃蛇（Medium 95→45ms）**：同源公式导致 `Low` 需 33 颗红苹果封顶，而 `ExtraHigh` 仅 11 颗红苹果就封顶，后半段相对增速为前期的 2 倍以上。

### 2.2 新数学模型（单点真源收口至 `GameplayConfig`）

将三款调优游戏的实时速度/间隔计算统一收口为 `GameplayConfig` 的静态纯函数，保证游戏内核、设置文案、自测三处 100% 同源：

#### A. 俄罗斯方块：等比衰减 + 按消行数连续平滑
$$\Delta t(\text{lines}) = \max\Big(\Delta t_{\min},\; \Delta t_0 \cdot r_{\text{tetris}}^{(\text{lines} / 10.0) \cdot \alpha}\Big)$$

- **公比参数**：`decay_per_10lines = 0.85f`（所有四挡统一公比，标准 $\alpha = 1.0$ 下**每 10 行恒定提速 +17.65%**，**每消 1 行仅柔和提速 +1.64%**，彻底消除整 10 行换挡突变与尾端暴走）。
- **边界保护**：`lines <= 0` 或 `alpha <= 0.0f` 时直接精确返回 `base_interval`（避免 `std::pow` 浮点误差）。
- **等级与计分不变**：`level_ = 1 + (lines_cleared_ / 10)` 继续保留用于 HUD 展示与经典消行倍率（100 / 300 / 500 / 800 × `level_`）。
- **四挡表现对照（$\alpha = 1.0\text{x}$）**：

| 挡位 | $\Delta t_0$ | $\Delta t_{\min}$ | 每 10 行提速 | 10 行时 | 50 行时 | 100 行时 | 封顶所需行数 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `Low` | `1100 ms` | `100 ms` | +17.65% | 935 ms | 488 ms | 217 ms | **148 行** (Lv.15~16) |
| `Medium` (默认) | `800 ms` | `60 ms` | +17.65% | 680 ms | 355 ms | 157 ms | **160 行** (Lv.16~17) |
| `High` | `500 ms` | `45 ms` | +17.65% | 425 ms | 222 ms | 98 ms | **149 行** (Lv.15~16) |
| `ExtraHigh` | `280 ms` | `35 ms` | +17.65% | 238 ms | 124 ms | 55 ms | **128 行** (Lv.13~14) |

- **$\alpha$ 倍率效果（以 Medium 为例）**：
  - `0.0x`：全程严格匀速 `800 ms`；
  - `0.5x`：每 10 行提速 `+8.5%`（约 319 行封顶；`High` 挡消 10 行由 `500 ms` 平滑降至 `500 * sqrt(0.85) ≈ 461.0 ms`）；
  - `1.0x`：标准每 10 行提速 `+17.6%`（160 行封顶）；
  - `2.0x`：每 10 行提速 `+38.4%`（80 行封顶）；
  - `3.0x`：每 10 行提速 `+62.8%`（53 行封顶）。

#### B. 贪吃蛇：等比衰减曲线
$$\Delta t(n) = \max\Big(\Delta t_{\min},\; \Delta t_0 \cdot r_{\text{snake}}^{n \cdot \alpha}\Big)$$

- **公比参数**：`decay_per_food = 0.975f`（$n$ 为累计吃掉的普通红苹果数 `foods_eaten_count_`，金苹果仍不触发加速）。
- **边界保护**：`foods_eaten <= 0` 或 `alpha <= 0.0f` 时直接精确返回 `base_interval`。
- **四挡表现对照（$\alpha = 1.0\text{x}$）**：

| 挡位 | $\Delta t_0$ | $\Delta t_{\min}$ | 每颗红苹果提速 | 10 颗时 | 20 颗时 | 封顶所需红苹果数（旧版） |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `Low` | `130 ms` | `65 ms` | +2.56% | 101 ms | 78 ms | **28 颗**（旧 33 颗） |
| `Medium` (默认) | `95 ms` | `45 ms` | +2.56% | 74 ms | 57 ms | **30 颗**（旧 25 颗） |
| `High` | `70 ms` | `35 ms` | +2.56% | 54 ms | 42 ms | **28 颗**（旧 18 颗） |
| `ExtraHigh` | `50 ms` | `28 ms` | +2.56% | 39 ms | 30 ms | **23 颗**（旧 11 颗） |

- **减速卡兼容性**：`SnakeGame::GetEffectiveStepInterval()` 基于 `step_interval_ / factor` 运行，与新曲线天然正交兼容，无需改动减速卡数学公式。

#### C. 小恐龙：保持健康线性速度公式，补充统一计算入口
$$v(\text{score}) = \min\Big(v_{\max},\; v_0 + \text{score} \cdot 0.040 \cdot \alpha\Big)$$
封装为 `GameplayConfig::ComputeDinoSpeed(SpeedTier tier, int score, float alpha)` 供 `DinoGame::RecomputeCurrentSpeed()` 调用，数值与手感保持完全不变。

### 2.3 Phase 1 精确文件改动清单

1. **[src/engine/GameplayConfig.h](file:///d:/Desktop/game_demo/src/engine/GameplayConfig.h)**
   - 更新 `SnakeSpeedParams`：`base_slope` 替换为 `float decay_per_food = 0.975f;`（保留 `base_interval`、`min_interval`）。
   - 更新 `TetrisSpeedParams`：`base_slope` 替换为 `float decay_per_10lines = 0.85f;`（保留 `base_interval`、`min_interval`）。
   - 新增静态纯函数声明：
     ```cpp
     static float ComputeDinoSpeed(SpeedTier tier, int score, float alpha);
     static float ComputeSnakeStepInterval(SpeedTier tier, int foods_eaten, float alpha);
     static float ComputeTetrisGravityInterval(SpeedTier tier, int lines_cleared, float alpha);
     ```
2. **[src/engine/GameplayConfig.cpp](file:///d:/Desktop/game_demo/src/engine/GameplayConfig.cpp)**
   - 更新 `GetSnakeSpeedParams()` 四挡公比为 `0.975f`，`GetTetrisSpeedParams()` 四挡公比为 `0.85f`。
   - 实现 `ComputeDinoSpeed`、`ComputeSnakeStepInterval`、`ComputeTetrisGravityInterval`（使用 `std::pow` 并做好 `alpha <= 0.0f`、`count <= 0`、`ClampAccelAlpha` 边界保护）。
   - 更新 `DescribeAccelAlphaEffect()`（[L424-L485](file:///d:/Desktop/game_demo/src/engine/GameplayConfig.cpp#L424-L485)）双语文案：
     - **贪吃蛇**：动态计算每颗红苹果的百分比提速 `pct = (std::pow(1.0f / 0.975f, a) - 1.0f) * 100.0f`，如：
       - ZH：`增速 α=1.0x: 每吃1红苹果平滑提速 +2.6% (等比衰减, 0.0x匀速; 每日锁定)`
       - EN：`Accel a=1.0x: +2.6% speed per apple (smooth ratio, 0.0x flat; Daily locks 1.0x)`
     - **俄罗斯方块**：动态计算每 10 行的百分比提速 `pct = (std::pow(1.0f / 0.85f, a) - 1.0f) * 100.0f`，如：
       - ZH：`增速 α=1.0x: 按消行平滑加速, 每10行提速 +17.6% (等比无突变; 每日锁定)`
       - EN：`Accel a=1.0x: Smooth per-line ramp, +17.6% per 10 lines (Daily locks 1.0x)`
   - 更新 `DescribeSpeedTierEffect()` 中的俄罗斯方块与贪吃蛇文案（核实起止 ms 准确无误，保持简洁不溢宽）。
3. **[src/games/tetris/TetrisGame.cpp](file:///d:/Desktop/game_demo/src/games/tetris/TetrisGame.cpp)**
   - `RecomputeGravityInterval()`（[L68-L73](file:///d:/Desktop/game_demo/src/games/tetris/TetrisGame.cpp#L68-L73)）改为：
     ```cpp
     gravity_interval_ = GameplayConfig::ComputeTetrisGravityInterval(
         active_speed_tier_, lines_cleared_, active_accel_alpha_);
     if (gravity_timer_ > gravity_interval_) {
         gravity_timer_ = gravity_interval_;
     }
     ```
   - 确认 `CompleteLineClears()`（[L504-L505](file:///d:/Desktop/game_demo/src/games/tetris/TetrisGame.cpp#L504-L505)）和 `TryUseItem()` 时间倒流恢复后均调用 `RecomputeGravityInterval()`（已有调用，倒流回退 `lines_cleared_` 时重力间隔会自动精确回退！）。
4. **[src/games/snake/SnakeGame.cpp](file:///d:/Desktop/game_demo/src/games/snake/SnakeGame.cpp)**
   - `RecomputeStepInterval()`（[L35-L40](file:///d:/Desktop/game_demo/src/games/snake/SnakeGame.cpp#L35-L40)）改为：
     ```cpp
     step_interval_ = GameplayConfig::ComputeSnakeStepInterval(
         active_speed_tier_, foods_eaten_count_, active_accel_alpha_);
     ```
5. **[src/games/dino/DinoGame.cpp](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp)**
   - `RecomputeCurrentSpeed()`（[L263-L266](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L263-L266)）改为调用 `GameplayConfig::ComputeDinoSpeed(active_speed_tier_, score_, active_accel_alpha_)`。
6. **[src/main.cpp](file:///d:/Desktop/game_demo/src/main.cpp)**
   - 同步更新 `RunV120TuningAndFixesSelfTest()` 中原线性断言（[L4253-L4287](file:///d:/Desktop/game_demo/src/main.cpp#L4253-L4287)）：
     - Snake Low (`0.130s`) + $\alpha = 2.0$ 吃 1 颗红苹果：期望值由 `0.126f` 更新为 `GameplayConfig::ComputeSnakeStepInterval(SpeedTier::Low, 1, 2.0f)`（约 `0.12358f`）；
     - Tetris High (`0.500s`) + $\alpha = 0.5$ 消 10 行升至 Lv.2：期望值由 `0.465f` 更新为 `GameplayConfig::ComputeTetrisGravityInterval(SpeedTier::High, 10, 0.5f)`（约 `0.46098f`），并验证中途消 4 行时速度已比 0 行平滑加快（证明按行连续平滑生效）。

---

## 3. Phase 2：排位公平安全补漏（优先执行）

### 3.1 漏洞全景与风险分析
当前代码存在三条排位/手感篡改路径：
1. **局内 `[O]` 热切参数刷榜**：在 [main.cpp:1510-1514](file:///d:/Desktop/game_demo/src/main.cpp#L1510-L1514)，玩家可以在低速匀速（`Low / α=0.0x`）开局刷高分，死亡前按 `[O]` 改回标准挡（`Medium / α=1.0x`），`RunGameSession` 立刻调用 `game->RefreshGameplayConfig()` 覆写 `active_speed_tier_` / `active_accel_alpha_` / `active_map_size_`，导致死亡结算 `SaveRunRecord()` 将低速局成绩写入标准排位表并同步上云参与全服总榜。
2. **后台云存档静默合并中途改参**：在 [main.cpp:1566-1572](file:///d:/Desktop/game_demo/src/main.cpp#L1566-L1572)，后台云同步合并完成时会在活跃对局帧间直接调用 `game->RefreshGameplayConfig()`，中途突变当前局速度/地图并冲掉 CLI `--speed`/`--accel`/`--map`。
3. **跨游戏误清 CLI 覆盖**：玩 `dino --speed high` 时在 `[O]` 里修改了 `snake` 的速度，`ConsumeTuningChanged()` 仍触发 `dino->RefreshGameplayConfig()`，把 `dino` 的 `gameplay_override_` 清空。

### 3.2 双保险架构设计（Defense-in-Depth）

同时在**宿主会话层**与**游戏内核层**建立两道防线，既优化实战体验，又从底层彻底封死作弊可能：

```mermaid
flowchart TD
    A["局内按 [O] 修改调优 / 云端后台存档合并"] --> B{"当前局是否已结束<br/>(game->IsGameOver())?"}
    B -- "是 (结算页)" --> C["立即调用 RefreshGameplayConfig()<br/>新参数就绪，不影响已结算上局"]
    B -- "否 (进行中)" --> D["仅调用 QueueGameplayConfigForNextRun()<br/>锁定本局原参数与原排位桶<br/>设置栏提示: 下一局 / [R] 重开生效"]
    D --> E["玩家按 [R] 或下局 Reset()"] --> F["清除旧 CLI override 并加载最新配置<br/>新局按新参数公平冲榜"]

    G["任何路径在活跃局直接调用<br/>RefreshGameplayConfig()"] --> H{"当前游戏实际生效参数<br/>(tier/alpha/map) 是否变化?"}
    H -- "未变化" --> I["无操作，不清空 override<br/>不标污当前局"]
    H -- "确实变化" --> J["应用新参数并置位<br/>tuning_mutated_in_run_ = true"]
    J --> K["本局结算时强制排位隔离:<br/>RecordAssistedRun 只发金币<br/>零写入个人榜/周榜/同步队列/PB幽灵"]
```

### 3.3 Phase 2 精确文件改动清单

1. **[src/games/IGame.h](file:///d:/Desktop/game_demo/src/games/IGame.h)**
   - 在 `v1.2.0` 钩子区域补充两个带默认空实现的虚函数（保持 100% 向后兼容）：
     ```cpp
     // v1.5.1: 将新调优配置排队至下次 Reset() 生效，绝不篡改进行中的活跃对局参数
     virtual void QueueGameplayConfigForNextRun() {}
     virtual bool IsTuningMutatedInRun() const { return false; }
     ```

2. **[src/ui/SettingsOverlay.h](file:///d:/Desktop/game_demo/src/ui/SettingsOverlay.h) & [src/ui/SettingsOverlay.cpp](file:///d:/Desktop/game_demo/src/ui/SettingsOverlay.cpp)**
   - 扩展 `Open` 签名（带默认参数，完全兼容既有无参 `settings.Open()` 调用）：
     ```cpp
     void Open(const std::string& context_game_id = "", bool run_tuning_locked = false);
     ```
   - 新增按游戏粒度的变动查询方法（同时保留 `ConsumeTuningChanged()` 兼容既有自测）：
     ```cpp
     bool ConsumeTuningChangedForGame(const std::string& game_id);
     ```
   - 内部新增：
     - `std::string context_game_id_;`
     - `bool run_tuning_locked_ = false;`
     - `uint8_t tuning_changed_mask_ = 0;`（bit0=`dino`, bit1=`snake`, bit2=`tetris`；`RowResetTuning` 置 `0x07`）。
   - 行为约定：
     - `Open(ctx, locked)` 时重置 `tuning_changed_ = false; tuning_changed_mask_ = 0; context_game_id_ = ctx; run_tuning_locked_ = locked;`；
     - `ActivateCurrentRow()` 修改某款游戏的 Speed/Accel/Map 或 `RowResetTuning` 时：
       - 置位 `tuning_changed_ = true` 及对应游戏 bit；
       - 若 `run_tuning_locked_` 为 `true` 且改动命中当前 `context_game_id_`（或为 `RowResetTuning` 且 `context_game_id_` 属于 `dino/snake/tetris`），在状态栏 `SetStatus(...)` 明确提示：
         - ZH：`已保存！当前局参数已锁定，下一局 / 按 [R] 重开生效`
         - EN：`Saved! Active run locked; applies next run or [R] restart`
     - `ConsumeTuningChangedForGame(game_id)` 仅检查并清除对应游戏的 bit（若清后 mask 为 0 同时清 `tuning_changed_`）；原有 `ConsumeTuningChanged()` 返回并清空 `tuning_changed_` 与 `tuning_changed_mask_`。

3. **[src/games/dino/DinoGame.h/.cpp](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp)、[src/games/snake/SnakeGame.h/.cpp](file:///d:/Desktop/game_demo/src/games/snake/SnakeGame.cpp)、[src/games/tetris/TetrisGame.h/.cpp](file:///d:/Desktop/game_demo/src/games/tetris/TetrisGame.cpp)**
   - 三款支持调优的游戏统一新增成员变量与接口覆盖：
     - `bool pending_config_refresh_ = false;`
     - `bool tuning_mutated_in_run_ = false;`
     - `void QueueGameplayConfigForNextRun() override { pending_config_refresh_ = true; }`
     - `bool IsTuningMutatedInRun() const override { return tuning_mutated_in_run_; }`
   - **`Reset()` 顶部逻辑**：
     ```cpp
     if (pending_config_refresh_) {
         gameplay_override_ = GameplayOverride{};
         pending_config_refresh_ = false;
     }
     tuning_mutated_in_run_ = false;
     ResolveEffectiveTuning();
     ```
   - **`RefreshGameplayConfig()` 内核硬防线（每日模式安全 + 无变化不误标 + 活跃局变动即标污）**：
     - 若 `challenge_cfg_.IsDaily()`：每日挑战锁定标准参数，直接 `ResolveEffectiveTuning()`，绝不标污。
     - 自由模式中，先基于全局 `GameplayConfig::Instance()` 计算“目标参数”（`next_tier`, `next_alpha`, 以及 Dino/Snake 的 `next_map`），与当前 `active_*` 比对（`alpha` 容差 `1e-4f`）：
       - **若完全未变化**：仅清空 `pending_config_refresh_ = false`（若原本无变化不要误标污、也不要因改了别的游戏参数而破坏本局 `gameplay_override_`！注意：如果当前有 `gameplay_override_` 且全局配置恰好与当前活跃参数不同，才视为变化并覆盖 `gameplay_override_`——这同时完美兼容旧自测 `main.cpp:4461` 和 `5603`！）。
       - **若确实发生变化**：清空 `gameplay_override_ = GameplayOverride{}`、`pending_config_refresh_ = false`，执行 `ResolveEffectiveTuning()` 与布局/速度重算；若 `!is_game_over_`，立即置位 **`tuning_mutated_in_run_ = true;`**！
       - **特别注意俄罗斯方块**：`TetrisGame` 内部维护 `db_high_score_`，若 `tuning_mutated_in_run_` 触发，像 `used_item_in_run_` 一样保持 `high_score_ = db_high_score_; is_new_record_ = false;` 防止局中刷新假新纪录。
   - **死亡结算隔离（三款游戏一致）**：
     - 判定条件由 `if (used_item_in_run_)` 扩展为 `const bool unranked_run = used_item_in_run_ || tuning_mutated_in_run_;`；
     - `unranked_run == true` 时：
       - 不更新 `high_score_`、`is_new_record_ = false`；
       - 仅调用 `LocalDatabase::Instance().RecordAssistedRun(game_id, coins_);`（金币照常入钱包，严禁写入 `personal_records` / `weekly_records` / `leaderboards` / `sync_queue`）；
       - `has_last_ghost_ = false;`（严禁覆写 `"pb"` 幽灵）；
       - 结算弹窗标题与提示行：若 `used_item_in_run_` 沿用既有 `[道具局]` 徽章与提示；若仅 `tuning_mutated_in_run_` 则显示 `[改参未入榜]` / `[TUNING CHANGED]` 与提示 `"局中修改过调优参数，本局不计入排位与最高分（金币照发）"` / `"Tuning changed mid-run: excluded from rankings & PB (coins kept)"`。

4. **[src/main.cpp](file:///d:/Desktop/game_demo/src/main.cpp) — `RunGameSession()` 宿主层防线**
   - 打开设置（[L1533](file:///d:/Desktop/game_demo/src/main.cpp#L1533) & [L1517](file:///d:/Desktop/game_demo/src/main.cpp#L1517) 从说明书跳转设置处）：
     - 均改为 `settings.Open(game->GetGameId(), !game->IsGameOver());`
   - 设置输入分支（[L1510-L1514](file:///d:/Desktop/game_demo/src/main.cpp#L1510-L1514)）：
     ```cpp
     if (settings.ConsumeTuningChangedForGame(game->GetGameId())) {
         if (game->IsGameOver()) {
             game->RefreshGameplayConfig();
         } else {
             game->QueueGameplayConfigForNextRun();
         }
         canvas.ForceRedraw();
     }
     ```
   - 后台云端合并完成分支（[L1566-L1572](file:///d:/Desktop/game_demo/src/main.cpp#L1566-L1572)）：
     ```cpp
     if (!boss.IsActive() &&
         (CloudSyncWorker::Instance().ConsumeArchiveMergedFlag() || settings.ConsumeAccountChanged())) {
         LoadUserPreferences(LocalDatabase::Instance(), canvas);
         if (game->IsGameOver()) {
             game->RefreshGameplayConfig();
         } else {
             game->QueueGameplayConfigForNextRun();
         }
         game->RefreshShopState();
         canvas.ForceRedraw();
     }
     ```

---

## 4. Phase 3：计时与视觉细节精修（最后执行）

完成 Phase 1 和 Phase 2 并验证绿灯后，执行以下 4 项精修：

### 4.1 俄罗斯方块 & 贪吃蛇步进计时器改为有上限 `while` 循环
- **[src/games/tetris/TetrisGame.cpp](file:///d:/Desktop/game_demo/src/games/tetris/TetrisGame.cpp#L654-L658)**：
  - 将单次 `if (gravity_timer_ >= gravity_interval_)` 替换为最多 4 步/帧的 `while` 循环：
    ```cpp
    gravity_timer_ += dt;
    constexpr int kMaxGravityStepsPerFrame = 4;
    int steps = 0;
    while (gravity_timer_ >= gravity_interval_ && steps < kMaxGravityStepsPerFrame) {
        gravity_timer_ -= gravity_interval_;
        if (!TryMove(0, 1)) {
            gravity_timer_ = 0.0f;
            is_on_ground_ = true;
            break;
        }
        ++steps;
    }
    if (gravity_timer_ > gravity_interval_) {
        gravity_timer_ = gravity_interval_;
    }
    ```
  - 触底后清零 `gravity_timer_` 交由 `lock_delay_timer_`（0.5s Lock Delay）接管，保证 SRS 贴底微调手感丝毫不减。
- **[src/games/snake/SnakeGame.cpp](file:///d:/Desktop/game_demo/src/games/snake/SnakeGame.cpp#L449-L453)**：
  - 将单次 `if (step_timer_ >= eff_interval)` 替换为最多 3 步/帧的 `while` 循环（每步重算 `GetEffectiveStepInterval()`，死亡即 `break`）：
    ```cpp
    step_timer_ += dt;
    constexpr int kMaxSnakeStepsPerFrame = 3;
    int steps = 0;
    while (!is_game_over_ && steps < kMaxSnakeStepsPerFrame) {
        float eff_interval = GetEffectiveStepInterval();
        if (step_timer_ < eff_interval) break;
        step_timer_ -= eff_interval;
        Step();
        ++steps;
    }
    if (!is_game_over_) {
        float eff_interval = GetEffectiveStepInterval();
        if (step_timer_ > eff_interval) {
            step_timer_ = eff_interval;
        }
    }
    ```

### 4.2 贪吃蛇 `Update()` 将 `dt` 钳制移至顶部
- **[src/games/snake/SnakeGame.cpp](file:///d:/Desktop/game_demo/src/games/snake/SnakeGame.cpp#L421-L438)**：
  - 将 `dt = std::clamp(dt, 0.0f, 0.05f);` 移至 `if (is_game_over_ || should_exit_ || is_paused_) return;` 之后的第一行，确保 `pulse_timer_`、`tongue_timer_`、**金苹果倒计时 `golden_apple_.timer`** 与步进/减速卡计时共享同一安全 `dt`。

### 4.3 小恐龙满百提示精准区分“提速”与“满百奖励”
- **[src/games/dino/DinoGame.h](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.h)** & **[src/games/dino/DinoGame.cpp](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L607-L626), [L1416-L1420](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L1416-L1420)**：
  - 新增成员 `bool popup_is_speed_boost_ = false;`（`Reset()` 清零），并提供只读查询 `bool IsSpeedBoostPopupActive() const` 供无头自测校验。
  - 在 `score_` 跨越整 100 节点时：
    - 先计算 `float prev_speed = current_speed_;`，再执行 `RecomputeCurrentSpeed();`，判定 `popup_is_speed_boost_ = (active_accel_alpha_ > 0.001f) && (current_speed_ > prev_speed + 0.001f);`（或在跨越整百时检查 `active_accel_alpha_ > 0.001f && prev_speed < speed_params_.max_speed - 0.01f`）。
    - HUD 展示：
      - `popup_is_speed_boost_ == true`：`TrPick("SPEED BOOST! +1 COIN", "速度提升！金币 +1")`
      - `popup_is_speed_boost_ == false`：`TrPick("100 PTS BONUS! +1 COIN", "满百奖励！金币 +1")`

### 4.4 小恐龙地面沙砾按真实 `current_speed_ * dt` 无缝滚动
- **[src/games/dino/DinoGame.h](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.h)** & **[src/games/dino/DinoGame.cpp](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L351-L370), [L643-L650](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L643-L650), [L1196-L1215](file:///d:/Desktop/game_demo/src/games/dino/DinoGame.cpp#L1196-L1215)**：
  - 新增成员 `float ground_scroll_px_ = 0.0f;`（`Reset()` 清零）与只读查询 `float GetGroundScrollPx() const { return ground_scroll_px_; }`。
  - 在 `DinoGame::Update(dt)` 中随障碍物同步推进：
    ```cpp
    ground_scroll_px_ = std::fmod(ground_scroll_px_ + current_speed_ * dt, 60.0f);
    ```
  - 重构 `DrawGround()` 沙砾层为**世界坐标周期采样（周期 60px = LCM(5, 12)）**，消除障碍物“地面滑冰”和沙砾按屏幕坐标取模造成的闪烁：
    ```cpp
    const int scroll_i = static_cast<int>(std::floor(ground_scroll_px_));
    for (int lx = 1; lx < arena_w_ - 1; ++lx) {
        int wx = scroll_i + lx;
        if (wx % 5 == 0) {
            int cell = (wx / 5) % 12;
            if (cell % 3 == 0) {
                SetArenaPixel(canvas, lx, gy + 2, Pixel{70, 75, 85});
                if (lx + 1 < arena_w_ - 1) {
                    SetArenaPixel(canvas, lx + 1, gy + 2, Pixel{70, 75, 85});
                }
            } else if (cell % 4 == 0) {
                int sub_y = (arena_h_ <= 46) ? (gy + 3) : (gy + 4);
                SetArenaPixel(canvas, lx, sub_y, Pixel{50, 55, 65});
            }
        }
    }
    ```
  - 顺带将 `main.cpp` 中 `retro config show` 横幅版本号同步更新为 `v1.5.1`。

---

## 5. 全量自动化测试矩阵（新增 `RunV151SpeedAndFairnessSelfTest`）

在 `src/main.cpp` 中新增 `RunV151SpeedAndFairnessSelfTest()` 并接入 `--test-all`，覆盖全部 7 项核心验收断言：

1. **俄罗斯方块等比连续曲线验证**：
   - 验证 Medium `α=1.0` 下 0→10→50→100→160 行严格单调平滑递减且到达 `60ms` 封顶；
   - 验证相邻 10 行（如 90→100→110 行）相对提速比严格恒定在 `+17.65% ± 0.5%`（彻底消除旧版 +70% 暴走）；
   - 验证单行连续性（如 5 行间隔严格介于 0 行与 10 行之间，无 10 行阶跃）；
   - 验证 `ExtraHigh` 在 40 行时远未封顶（约 `146ms`，非旧版 `35ms`）且 128 行到达 `35ms`；
   - 验证 `α=0.0` 全程锁死初始间隔；验证时间倒流回退消行后重力间隔同步精确回退。
2. **贪吃蛇等比平滑曲线验证**：
   - 验证四挡（`Low / Medium / High / ExtraHigh`）在 `α=1.0` 下均单调递减并在 `23~30` 颗红苹果区间平滑封顶；
   - 验证 `ExtraHigh` 吃 11 颗苹果时仍未封顶（约 `37.8ms > 28ms`）；
   - 验证 `α=0.0` 吃苹果全程匀速；验证减速卡 8s 半余弦曲线与新步进间隔完全兼容。
3. **排位公平双保险 · 内核硬防线（Dino / Snake / Tetris 三游戏全覆盖）**：
   - 模拟 `Low + α=0.0x` 开局刷出高分与金币 → 活跃局内直接调用 `RefreshGameplayConfig()` 切回标准 `Medium + α=1.0x` → 触发死亡结算：
     - 断言 `IsTuningMutatedInRun() == true`；
     - 断言 `personal_records`、`weekly_records`、`GetPendingParamSyncCount()` 与 `"pb"` 幽灵均为**零写入/零污染**；
     - 断言本局赚取金币照常进入商店钱包。
4. **排位公平双保险 · 宿主下一局生效与跨游戏无误伤**：
   - 验证活跃局内调用 `QueueGameplayConfigForNextRun()` 不改变当前局 `active_speed_tier_` / `active_accel_alpha_` 且不标污本局，当前局结束后仍正常记入原参数榜；下一次 `Reset()` 自动清除旧 CLI override 并按新设置起跑且正常入榜；
   - 验证 `SettingsOverlay::Open("dino", true)` 下修改 `RowSnakeSpeed` 时，`ConsumeTuningChangedForGame("dino")` 返回 `false`，不干扰 Dino；修改 `RowDinoSpeed` 时返回 `true` 且状态栏给出“下一局生效”提示。
5. **计时器多步 `while` 消费验证**：
   - 俄罗斯方块 `ExtraHigh` 极速下传入单帧 `dt = 0.05f`（超过 `35ms`）能正常稳定推进且触底不越界、保持 Lock Delay；
   - 贪吃蛇 `ExtraHigh` 极速（`28ms`）传入多帧 `dt = 0.05f` 时总步数与 `total_time / 0.028` 匹配（无单 `if` 丢步），撞墙后循环立即中止。
6. **贪吃蛇大 `dt` 保护验证**：
   - 生成金苹果（7.0s）后单次传入极端 `dt = 10.0f`，断言因 `dt` 钳制前置至 `0.05f`，金苹果不会瞬间消失。
7. **小恐龙满百提示与地面同步滚动验证**：
   - `α=0.0` 下跑到 100 分：断言金币 +1、且 `IsSpeedBoostPopupActive() == false`（不误报“速度提升！”）；
   - `α=1.0` 下未满速跑到 100 分：`IsSpeedBoostPopupActive() == true`；达到 `max_speed` 后再过整百：`IsSpeedBoostPopupActive() == false`；
   - 验证 `ground_scroll_px_` 在高速下推进速率显著快于低速（按 `current_speed_ * dt` 积分且自动按 `60.0f` 无缝回绕），渲染不崩溃。

---

## 6. 构建与验证命令

```powershell
# 1. 创建并切换至修复分支
git checkout -b version_1.5.1

# 2. Windows 零警告静态编译
.\build.bat

# 3. 全量离线自动化回归测试（必须 100% PASS）
.\retro.exe --test-all

# 4. 手工快速冒烟校验
.\retro.exe config show
.\retro.exe tetris
.\retro.exe snake
.\retro.exe dino --accel 0.0

# 5. 查看 diff 与提交状态（仅本地 git commit，严禁 git push）
git status
git diff --stat
```

---

## 7. 推荐提交节奏（仅本地 Commit，严禁 Push）

1. **Commit 1（Phase 1）**：`feat(tuning): replace linear interval subtraction with smooth exponential curves for tetris and snake`
2. **Commit 2（Phase 2）**：`fix(fairness): lock active run tuning and isolate mid-run mutated runs from ranked leaderboards`
3. **Commit 3（Phase 3 + Tests + Docs）**：`fix(timing): harden step loops, snake dt clamp, dino milestone popup & ground scroll with v1.5.1 self-tests`
