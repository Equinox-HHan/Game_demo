# 极客复古终端游戏平台（Terminal Retro Arcade）渐进式开发与架构蓝图

> **项目目标**：在 7 个迭代周期（7 Days）内，使用 **C/C++** 从零开发并上线一款纯正复古黑客风格、完全运行于终端（Terminal）内、支持通过 Bash 与 PowerShell 一键启动运行的四合一游戏平台 Demo（包含：**Google 经典小恐龙**、**经典贪吃蛇**、**经典俄罗斯方块**、**像素马里奥**），并实现**端云解耦、本地优先、开发者免运维的全链路数据库架构**。

---

## 0. 当前项目进度总览（Progress Dashboard）

> **最后同步基线**：**v1.5.1 游戏加速曲线重构、排位公平双保险与计时/视觉细节精修就绪（`version_1.5.1` 分支）** · **演进里程碑**：`v1.0.0` → `v1.0.2` → `v1.1.0` → `v1.2.0` → `v1.3.0` → `v1.3.1` → `v1.4.0` → `v1.4.1` → `v1.5.0` → **`v1.5.1`（`GameplayConfig` 三游戏速度/间隔单点真源纯函数、俄罗斯方块 `0.85^(lines/10*α)` 按行连续等比与贪吃蛇 `0.975^(n*α)` 等比衰减曲线、宿主下一局生效排队 + 内核 `tuning_mutated_in_run_` 排位硬隔离双保险与云端合并零篡改、方块/贪吃蛇有上限 `while` 多步消费、贪吃蛇 `dt` 顶部钳制、小恐龙满百提示精准区分与 60px 世界坐标无缝地面滚动，以及 7 项专项回归自测）** · **当前状态**：`build.bat` 零警告静态编译（零运行时 DLL 依赖），`--test-all` 全量离线回归 100% 绿灯通过。

### 0.1 七日里程碑状态看板

| 迭代阶段 | 核心主题 | 状态 | 关键提交（Commit） | 交付与验收摘要 |
| :--- | :--- | :---: | :--- | :--- |
| **Day 1** | 终端底层驱动、半字符真彩画布与嵌入式 SQLite 闭环 | ✅ 已完成 | `ca20fca` | VT100 驱动、120×80 差量双缓冲画布、静态内嵌 `sqlite3.c` 及自动建表持久化 |
| **Day 2** | 双轻量基准玩法闭环（小恐龙 + 贪吃蛇）与自适应画布 | ✅ 已完成 | `7a76118`, `a44a292` | `IGame` 抽象接口、画布动态自适应、原生矢量文本层、复合碰撞体与 2×2 精细像素 |
| **Day 3** | 经典俄罗斯方块引擎、SRS 踢墙与消行手感 | ✅ 已完成 | `b475ee8`, `d586d8e` | 12×20 街机宽幅容器、7-Bag、SRS 踢墙、0.5s 锁死延迟、Ghost 虚影、Hold 暂存 |
| **Day 4** | 像素马里奥物理引擎、AABB 动力学与横向卷轴关卡 | ✅ 已完成 | `ef1112c`, `93d3c33` | 160×14 World 1-1 关卡解析、分离轴 AABB、60FPS 键态直采、土狼时间与台阶圆滑吸附 |
| **Day 5** | 像素马里奥核心交互（顶砖、踩怪、金币、旗杆通关） | ✅ 已完成 | `9b938d4` | 问号砖/红砖弹跳与金币飘字、板栗仔巡逻/踩扁/侧碰、旗杆滑落与时间折算持久化 |
| **Day 6** | 云端 Serverless（Cloudflare D1）与后台非阻塞异步同步 | ✅ 已完成 | `60fda16` | `cloud/` Worker+D1 REST API、`LocalDatabase` `sync_queue`、`CloudSyncWorker` 2s 硬超时与断网补交、`retro sync/rank/config` |
| **Day 7** | 终端 ASCII 艺术大厅、CLI 全量调度与一键发布脚本 | ✅ 已完成 | `v1.0.0` | `AsciiLobby` 动态卡带大厅与迷你精灵预览、4 主题全局调色盘热切、`build.bat`/`play.ps1`/`play.sh` 静态单文件交付 |
| **v1.0.2** | 中英双语、自定义改键、8-bit 合成音效、CRT 与老板键 | ✅ 已完成 | `v1.0.2` | `I18n` CJK 双列宽渲染、`KeyBindings`、`RetroAudio`、`SettingsOverlay`、`ManualOverlay`、`BossScreen` |
| **v1.1.0** | 每日同种挑战（Daily Seed）与 15Hz 轨迹幽灵竞速 | ✅ 已完成 | `v1.1.0` | `GhostReplay` (`RGH1`+CRC32)、本地 `daily_records`/`ghost_replays`、`.rghost` 导出导入 |
| **v1.2.0** | 玩家体验精修、独立四挡速度/增速 α 与恐龙固定地图 | ✅ 已完成 | `v1.2.0` | `GameplayConfig`、恐龙宽容碰撞盒与 S/M/L 固定跑道、马里奥长跳与弹性回头镜头 |
| **v1.3.0** | Tier-2 云存档、方案 A 总榜、周/历史参数榜与个人数据中心 | ✅ 已完成 | `v1.3.0` | D1 v2 + Worker API、`CloudTypes`、`LocalDatabase` 参数矩阵与合并、双向 `CloudSyncWorker` 30s 缓存、`PollTextEvent`、`SettingsOverlay` 内联账户、`LeaderboardCenter` 6 页签与 `docs/CLOUD_DEPLOY.md` |
| **v1.3.1** | 跨国联机超时/Windows 代理优化、退出取消与发布自动升级 | ✅ 已完成 | `v1.3.1` | 默认超时提升至 5.0s、WinHTTP 按 IE 系统代理直配避开慢 WPAD 并显式启用 TLS 1.2/1.3、`Stop()` 毫秒级取消在途请求、离线自测兼容烘焙默认端点与 `play.ps1`/`play.sh` 版本热更新 |
| **v1.4.0** | 终端字体优化、SGR 排版引擎与 7 主题统一 UI 美学 | ✅ 已完成 | `v1.4.0` | `TextStyle` SGR 零泄露差分与 `BorderStyle`、7 套 WCAG 语义 `UiTheme`（默认 `Soft Midnight`）、`TerminalFont` 11 宿主探测 + `conhost` 退出 100% 还原 + JSONC 安全 `retro font setup-wt`、`UiKit` + `FontCheckOverlay`、大厅/分组设置/榜单/说明书与四合一 HUD 统一精修 |
| **v1.4.1** | 贪吃蛇固定地图锁定 + 马里奥 8×8 重构、高摩擦手感、防刷分与全链路排雷 | ✅ 已完成 | `932b5a0` | 贪吃蛇 S/M/L 三挡居中锁定与 `default -> medium` 无损迁移；马里奥升级 `8×8` 图块/`8×10` 建模（`7×10` 判定盒）/`8×7` 板栗仔与 ~4.5 格自然跳跃、高摩擦急停、普通砖 2 级破砖防刷分、9 类碰撞/旗杆/暂停排雷、终点像素城堡与 30 行矮屏平滑垂直跟镜 |
| **v1.5.0** | 复古物资商店与四合一局内主动道具系统（零改云端排位隔离） | ✅ 已完成 | `08cbf8e` | `ShopSystem` 钱包/库存底座与老玩家历史金币继承、`shop.*` 复用 `profile_json` 同步、`RecordAssistedRun` 道具局排位隔离；`KeyBindings` (`E`/`B`/`I`) + 6 段新 8-bit 音效 + `ShopOverlay`（7 主题 & 窄屏适配）+ 大厅 `[I]`/`[D]` 互斥 + Game Over 就地 `[B]` 补货 + `retro shop`/`--items` CLI；四合一主动道具（恐龙喷火器、贪吃蛇半余弦减速卡、方块 3 块时间倒流、马里奥 6s 无敌星）与 9 项无头自测 100% 绿灯 |
| **v1.5.1** | 游戏加速曲线重构、排位公平双保险与计时/视觉细节精修 | ✅ 已完成 | `version_1.5.1` | `GameplayConfig` 收口三游戏单点真源纯函数，俄罗斯方块（`0.85^(lines/10*α)` 按行连续平滑）与贪吃蛇（`0.975^(n*α)` 全挡 23~30 颗平滑封顶）重构为等比曲线；宿主层 `QueueGameplayConfigForNextRun` / 按游戏粒度 `ConsumeTuningChangedForGame` 与内核层 `tuning_mutated_in_run_` 排位硬隔离双保险（含云端合并保护）；方块/贪吃蛇有上限 `while` 步进、贪吃蛇 `dt` 顶部钳制、小恐龙满百/提速弹窗精准区分与 60px 速度同步无缝沙砾滚动，及 7 项 `RunV151SpeedAndFairnessSelfTest` 100% 绿灯 |

### 0.2 仓库代码资产盘点（不含第三方 `sqlite3.c/.h`）

当前项目自研 C++17 核心代码涵盖引擎层、UI 覆盖层、本地/云端数据层、大厅与四合一游戏内核，另含 `cloud/` 云端 Cloudflare Worker + D1 v2 部署工程（5 个文件）、`docs/CLOUD_DEPLOY.md` 手动部署指南与跨平台一键分发脚本（`build.bat`、`play.ps1`、`play.sh`）：

| 模块 | 文件清单 | 当前职责与状态 |
| :--- | :--- | :--- |
| **驱动与渲染引擎** | `src/engine/{Color.h, UiTheme.h/.cpp, TerminalDriver.h/.cpp, TerminalCanvas.h/.cpp, TerminalFont.h/.cpp, I18n.h/.cpp, RetroAudio.h/.cpp, KeyBindings.h/.cpp, GhostReplay.h/.cpp, GameplayConfig.h/.cpp, ShopSystem.h/.cpp}` | ✅ VT100/Raw Input、`conhost` 临时优选字体与退出 100% 还原、`PollTextEvent`、SGR 排版零泄露画布、7 套 WCAG 语义主题、跨终端字体扫描与 WT JSONC 独立 Profile、双语、21 段 8-bit 音效、改键、幽灵、调优与物资商店经济底座 |
| **UI 覆盖层与数据中心** | `src/ui/{UiKit.h/.cpp, FontCheckOverlay.h/.cpp, SettingsOverlay.h/.cpp, ShopOverlay.h/.cpp, LeaderboardCenter.h/.cpp, ManualOverlay.h/.cpp, BossScreen.h/.cpp}` | ✅ 统一圆角/直角/ASCII `UiKit` 组件库、实时字体与对齐体检窗、4 组视觉分组设置（含本机框线风格）、复古物资商店弹窗（零查询 60 FPS 渲染 & 7 主题/窄屏适配）、6 页签排行榜与矩阵、高亮键帽说明书与原色透传老板键 |
| **交互式 ASCII 大厅** | `src/lobby/AsciiLobby.h/.cpp` | ✅ 5 行方块艺术渐变大标题（含 ASCII 降级）、高对比卡带卡片、4 款实时动态精灵预览、钱包余额与专属物资库存展示、`[B]` 开店、`[I]`/`[D]` 三态互斥、克制微脉动 CTA、7 主题热切、`[L]` 6 页签数据中心与响应省略底栏 |
| **本地数据库层** | `src/db/{CloudTypes.h, LocalDatabase.h/.cpp}` + `sqlite3.h/.c` | ✅ WAL 模式、UTC+8 周重置引擎、匿名指纹 + `sync_code`、稀疏参数联表 `personal_records`/`weekly_records`、首次历史金币钱包继承、`shop.*` 纳入 Tier-2 `profile_json` 同步、`RecordAssistedRun` 道具局隔离落盘与双向 MAX/LWW 合并 |
| **云端异步同步层** | `src/db/CloudSyncWorker.h/.cpp` | ✅ 单后台线程双向同步、`WINHTTP_FLAG_ASYNC` / POSIX `0600`+`execvp`/`poll` 毫秒退出取消、5.0s 硬超时、断网熔断、30s TTL 缓存 + 3s 强刷防抖 |
| **云端 Serverless** | `cloud/{wrangler.toml, schema.sql, package.json, tsconfig.json, src/index.ts}` + `docs/CLOUD_DEPLOY.md` | ✅ Cloudflare D1 v2 + Worker REST API（`/api/health`、`/api/account/link`、`/api/profile`、`/api/score`、`/api/leaderboard/overall`、`/api/leaderboard/game` 及 v1.0 兼容路由；v1.5.0 零改动复用 `profile_json`） |
| **宿主与自测框架** | `src/main.cpp`, `src/games/IGame.h` | ✅ 60 FPS 大厅↔游戏无缝共享会话、Game Over `[B]` 就地补货（暂停禁购）、活跃局调优锁定与下一局排队、`PollTextEvent` 路由、`BossScreen` 原始 RGB 透传、`shop`/`--items`/`font`/`rank`/`stats`/`account`/`sync`/`config`/`help` CLI 与全量 `v1.0.x ~ v1.5.1` `--test-all` / `--test-cloud` |
| **四合一游戏内核** | `src/games/{dino, snake, tetris, mario}/*` | ✅ 小恐龙（喷火器）、贪吃蛇（半余弦减速卡，均支持 S/M/L 居中锁定画布）、俄罗斯方块（3 块时间倒流）、像素马里奥（6s 彩虹无敌星）；全量接入 `UiKit` + `UiTheme` 统一 HUD、粒子特效、结算弹窗与道具局排位隔离 |
| **构建与一键分发** | `CMakeLists.txt`, `build.bat`, `play.ps1`, `play.sh` | ✅ C++17 零运行时 DLL 静态编译（Windows 链系统库 `gdi32`，支持 `RETRO_DEFAULT_CLOUD_URL`，v1.5.0 纳入 `ShopSystem.cpp` 与 `ShopOverlay.cpp`）与跨平台一行流自举脚本 |

### 0.3 最新自动化验证基线

当前静态单文件 `retro.exe` 已通过 `build.bat` 零警告构建完毕（无外部运行时 DLL 依赖），全量验证 **100% 绿灯通过**：
* `.\retro.exe --test-all`：**100% PASS**，完整覆盖 `v1.0.x`、`v1.1.0`、`v1.2.0`、`v1.3.0`、`v1.4.0`、`v1.4.1`、`v1.5.0` 与 **`v1.5.1`** 全套无头回归测试（含 v1.5.1 新增的 7 项专项验证：俄罗斯方块等比连续曲线与时间倒流重力回退、贪吃蛇四挡 23~30 颗等比平滑曲线与减速卡兼容、Dino/Snake/Tetris 局内改参排位硬隔离与金币照发、宿主下一局排队生效与跨游戏 `SettingsOverlay` 粒度隔离、方块 35ms/贪吃蛇 28ms 有上限 `while` 多步消费、贪吃蛇极端 `dt=10.0s` 金苹果保护、小恐龙匀速/满速满百提示区分与 60px 速度同步无缝沙砾滚动）；
* `.\retro.exe --test-cloud <local-worker-url>`（本地真实 `cloud/schema.sql` + `cloud/src/index.ts` + SQLite 端到端联调）：**100% PASS**（含方案 A 总榜归一化 `Alpha=250 / Beta=375`、周/历史参数桶隔离、跨设备 `sync_code` 认领合并与 404 防护、LWW 保护、零 `sync_code` 泄露、30s TTL 缓存 + 3s 冷却、异步 Worker 刷新与 1.0s 硬超时中断）；
* `node --check cloud/src/index.ts`：**语法检查通过（Exit 0）**。

---

---

## 1. 核心定位与工程设计原则

1. **终端原生沉浸（100% Terminal-Native）**：不依赖外部 GUI 弹窗，游戏画面直接渲染在用户的命令行终端（PowerShell、CMD、Windows Terminal、Linux Bash、macOS zsh）内部，尽显纯粹的 Unix/BBS 极客复古美感。
2. **极简命令直达（CLI Dispatcher）**：
   * 终端交互大厅：直接键入 `retro` 唤起 ASCII 艺术大厅。
   * 快速启动单款游戏：支持 `retro dino`、`retro snake`、`retro tetris`、`retro mario` 秒级进入。
3. **零外部运行依赖与极限轻量**：纯 C/C++ 静态编译，包含嵌入式 SQLite 引擎在内全部静态打包，无需 GPU 图形驱动或动态链接库，最终单二进制可执行文件压缩后仅 **1MB 左右**。
4. **ANSI 半字符高密像素技术（Half-Block Pixel Engine）**：利用 UTF-8 的半字符 `▀`（上半块）与 `▄`（下半块），将一个字符网格竖向拆分为 2 个独立着色像素，在 120×40 的终端中实现 **120×80 的 24位 TrueColor 真彩像素画布**，流畅跑动 60 FPS！
5. **本地优先与全链路数据库架构（Local-First Database Architecture）**：
   * **用户端**：嵌入式单源码 SQLite 静态内嵌，断网单机数据秒级存取。
   * **云端**：Serverless Cloudflare D1（分布式云端 SQLite），零成本、自带全球 HTTPS 域名、免购买服务器与备案。
6. **单行命令秒级自举拉起（One-Line Bootstrap）**：
   * Windows: `irm https://.../play.ps1 | iex`
   * Linux/macOS: `curl -fsSL https://.../play.sh | bash`
7. **Git 提交与版本管理规范（强制约束）**：
   * 每次修改完成自动完成本地提交（`git commit`），**没有用户明确指令不要擅自推送到云端（禁止未经确认执行 `git push`）**。
   * 迭代开发统一在对应版本分支（如 `version_1.0.2`）上进行，保持 `main` 分支稳定可发布。

---

## 2. 系统整体分层架构

```mermaid
flowchart TD
    subgraph Client_Env["用户端终端环境 (PowerShell / Bash / CMD)"]
        CLI_Input["命令行入口 (retro [game_name])"]
        Terminal_Driver["终端驱动 (ANSI VT100 / Raw Input)"]
    end

    subgraph Client_Core["终端客户端引擎核心 (Client Core)"]
        Canvas_Engine["半字符真彩双缓冲画布 (120x80 @ 60FPS)"]
        Game_Host["小游戏容器宿主 (IGame 生命周期调度)"]
        
        subgraph Quad_Games["四合一小游戏内核"]
            Dino["小恐龙跑酷"]
            Snake["经典贪吃蛇"]
            Tetris["俄罗斯方块"]
            Mario["像素马里奥"]
        end
        
        Local_DB_Adapter["本地数据库适配器 (SQLite Amalgamation)"]
        Async_Sync_Worker["异步同步工作线程 (Background Worker)"]
    end

    subgraph Local_Storage["用户端本地存储 (Local Disk)"]
        Local_DB[("local_arcade.db<br/>(嵌入式单文件 SQLite)")]
    end

    subgraph Cloud_Serverless["云端免运维基础设施 (Developer Cloud)"]
        CF_Worker["Cloudflare Worker (Serverless REST API)"]
        Cloud_D1[("Cloudflare D1<br/>(云端分布式 Serverless SQLite)")]
        Dev_Dashboard["开发者 Web 控制台 (SQL 管理 / 巡检)"]
    end

    CLI_Input --> Game_Host
    Game_Host --> Quad_Games
    Quad_Games --> Canvas_Engine
    Canvas_Engine --> Terminal_Driver

    Quad_Games -->|1. 本地优先同步写| Local_DB_Adapter
    Local_DB_Adapter --> Local_DB

    Quad_Games -->|2. 触发异步上报| Async_Sync_Worker
    Async_Sync_Worker -.->|3. 非阻塞 HTTPS (超时断网静默)| CF_Worker
    CF_Worker --> Cloud_D1
    Cloud_D1 -.-> Dev_Dashboard
```

---

## 3. 全链路数据库（DB）架构设计

### 3.1 四个维度的职责划分

| 维度 | 角色定位 | 核心痛点与需求 | 解决方案与技术选型 |
| :--- | :--- | :--- | :--- |
| **本地端 (Local)** | 数据持久存储 | 终端无 MySQL/PostgreSQL 运行库，断网必须能存、读数据。 | **嵌入式单文件 SQLite (`sqlite3.c`)** 静态链接编译进可执行文件。在用户本地生成单个 `.db` 文件。 |
| **云端 (Cloud)** | 全球排行与汇总 | 开发者无独立服务器、无独立域名、主机不常开、零预算。 | **Cloudflare D1 (Serverless Distributed SQLite)**。免服务器、免运维，自带全球 HTTPS API 节点，每天 500 万次免费读取。 |
| **用户端 (User)** | 游戏与交互体验 | 弱网/断网不能影响主游戏循环，绝不能因 HTTP 请求导致 60 FPS 掉帧。 | **本地优先写入（Local-First Write） + 独立后台线程异步上报（Async Thread）**。上报成功刷新云端缓存，失败静默重试，游玩体验零阻断。 |
| **开发者端 (Dev)** | 运营与数据巡检 | 开发者希望在网页或命令行直观查看玩家得分、作弊筛选与全服数据。 | **Cloudflare Web Console + Wrangler CLI**。无需自行开发后端管理后台，直接在浏览器控制台执行标准 SQL 审查数据。 |

### 3.2 统一数据模型与 SQL Schema

```sql
-- 1. 用户/设备凭证表 (基于匿名硬件指纹，免注册登录)
CREATE TABLE IF NOT EXISTS users (
    device_id       TEXT PRIMARY KEY,
    nickname        TEXT NOT NULL DEFAULT 'RetroGeek',
    created_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
    last_active_at  DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- 2. 游戏最高分与战绩总表
CREATE TABLE IF NOT EXISTS leaderboards (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    game_id         TEXT NOT NULL,              -- 'dino', 'snake', 'tetris', 'mario'
    device_id       TEXT NOT NULL,
    high_score      INTEGER NOT NULL DEFAULT 0,
    play_count      INTEGER NOT NULL DEFAULT 1,
    total_coins     INTEGER NOT NULL DEFAULT 0,
    updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY(device_id) REFERENCES users(device_id),
    UNIQUE(game_id, device_id)
);

-- 3. 本地特有：用户配置与解锁资产表 (存放在本地 SQLite，不上报云端)
CREATE TABLE IF NOT EXISTS local_inventory (
    item_key        TEXT PRIMARY KEY,           -- 如 'palette_gameboy', 'palette_amber', 'sfx_volume'
    item_value      TEXT NOT NULL,
    updated_at      DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE INDEX IF NOT EXISTS idx_game_rank ON leaderboards(game_id, high_score DESC);
```

### 3.3 本地路径与用户端容错机制
* **Windows 系统**：`%LOCALAPPDATA%\RetroArcade\local_arcade.db`
* **Linux / macOS 系统**：`~/.local/share/retro/local_arcade.db`
* **非阻塞异步同步**：后台工作线程执行 HTTPS 请求，超时限制为 2.0 秒，离线或失败时静默跳过，绝不阻塞 60 FPS 主循环。

---

## 4. 终端原生渲染与输入底层技术方案

### 4.1 半字符真彩像素渲染（Half-Block Engine）
利用 UTF-8 字符 `▀`（`\xE2\x96\x80`），结合 ANSI 背景色和前景色，在一个字符位里同时绘制两个垂直排列的正方形“像素”：
* **前景色（Foreground Color）**：渲染字符上半部分像素颜色。
* **背景色（Background Color）**：渲染字符下半部分像素颜色。

```cpp
struct Pixel {
    uint8_t r, g, b;
    bool operator==(const Pixel& o) const { return r == o.r && g == o.g && b == o.b; }
    bool operator!=(const Pixel& o) const { return !(*this == o); }
};

class TerminalCanvas {
private:
    int width;              // 画布像素宽（120）
    int height;             // 画布像素高（80，对应终端 40 行文本）
    std::vector<Pixel> frontBuffer;
    std::vector<Pixel> backBuffer;

public:
    TerminalCanvas(int w, int h);
    void SetPixel(int x, int y, Pixel color);
    void Clear(Pixel color);
    void Present();         // 差量比对，利用 ANSI 转义码将差异输出到终端
};
```

### 4.2 差量渲染（Delta Rendering）防闪烁算法
1. 内存中维护 `frontBuffer`（当前屏幕展示）与 `backBuffer`（下一帧待绘）。
2. 每帧执行 `Present()` 时，只针对前后颜色变化的像素坐标生成 ANSI 控制序列：
   * `\033[y;xH`：精确定位光标到目标行与列。
   * `\033[38;2;R;G;Bm`：设置上半像素 RGB。
   * `\033[48;2;R;G;Bm`：设置下半像素 RGB。
   * 写入 `▀`。
3. 帧率稳定锁定在 **60 FPS**，消除全屏清屏导致的闪烁与光标撕裂。

### 4.3 终端网格与像素画布坐标映射机制（Coordinate Mapping & Scale Factor）
终端在物理本质上是字符文本网格，每个字符单元格在常见等宽字体（Consolas、Cascadia Code、Fira Code、Menlo 等）下的垂直长宽比通常约为 2:1（字符高度约为宽度的 2 倍）。

半字符技术（UTF-8 `▀` / `\xE2\x96\x80`）通过上下对称对半分割，完美抹平了这一宽高比失真：
$$W_{canvas} = Cols_{terminal}, \quad H_{canvas} = Rows_{terminal} \times 2$$
此时上半块像素与下半块像素分别近似为 $1:1$ 的正方形虚拟像素。

在工程实现中，必须严格遵循以下几何约束：
1. **尺寸偶数对齐约束**：画布像素高度 $H$ 必须为偶数。若外部传入奇数高度，构造函数与 `Resize()` 会强制执行 `if (height_ % 2 != 0) height_--;`，保证每个终端字符行恰好容纳 2 个垂直像素。
2. **像素到终端字符单元格的映射**：
   * 终端行号（1-based ANSI 光标）：$Row_{term} = \lfloor y / 2 \rfloor + 1$
   * 终端列号（1-based ANSI 光标）：$Col_{term} = x + 1$
   * 当 $y \pmod 2 == 0$ 时，该像素映射为当前字符单元格的**上半像素（前景色 FG）**；
   * 当 $y \pmod 2 == 1$ 时，该像素映射为当前字符单元格的**下半像素（背景色 BG）**。

### 4.4 终端边界效应与自动换行卷屏规避（Edge Auto-Wrap & Screen Scrolling Defense）
在开发与实测终端游戏画布时，最常见且隐蔽的致命 Bug 是**画面上下剧烈跳动或整屏上滚（Screen Jitter / Glitch）**。其本质是终端的**边界自动换行（Auto-Wrap / Linewrap）机制**。

#### 1. 痛点起因与灾难后果
标准终端（VT100、XTerm、Windows Console Host、ConPTY）默认开启自动折行模式（DECAWM）。当双缓冲渲染向终端右下角最后一个字符单元格（第 $Rows_{term}$ 行、第 $Cols_{term}$ 列）写入字符时，终端会自动触发一次硬件级换行（Line Feed, `\n`）。
这会导致整个终端屏幕物理向上平移 1 行，屏幕顶部的第一行被滚入回滚缓冲区（Scrollback Buffer），后续所有基于绝对坐标定位的光标 `\033[row;colH` 均发生 1 行偏移，造成致命的画面撕裂与双缓冲差量对比彻底失效。

#### 2. 双重防御架构（Dual Defense Architecture）
为彻底杜绝硬件级滚屏，引擎采用了“驱动层转义序列 + 画布层保护边距”双重防护方案：

```mermaid
flowchart TD
    Init["程序启动 / 驱动初始化"] --> CMD1["驱动层发送 \\033[?7l (关闭 DEC 自动折行模式)"]
    CMD1 --> SizeCheck["查询终端物理尺寸 (Cols, Rows)"]
    SizeCheck --> GuardRow["画布层保留底部 1 行安全边距: MaxHeight = (Rows - 1) * 2"]
    GuardRow --> Render["差量双缓冲 60 FPS 渲染 (绝不触碰终端最后一行最后一列)"]
    Render --> Exit["程序退出恢复"]
    Exit --> CMD2["驱动层发送 \\033[?7h (恢复终端默认自动折行模式)"]
```

* **驱动层（ANSI DECAWM 禁用）**：
  * 初始化时向 stdout 注入 `\033[?7l`，明确通知终端关闭自动换行功能；
  * 程序退出（`Restore()`）时向 stdout 注入 `\033[?7h`，恢复用户终端的原有行为。
* **画布层（安全行距截断 Guard Row）**：
  * 考虑到 VSCode 内置终端的部分早期版本或特殊终端可能屏蔽或忽略 `\033[?7l` 指令，引擎在主调度器（`RunGameHost`）中设定安全保护机制：
    $$H_{canvas} = \max\Big(20, \; (Rows_{term} - 1) \times 2\Big)$$
  * 画布物理高度主动预留底部 1 个字符行，从空间几何上确保无论如何绘制，光标绝无可能触碰屏幕最底行，从根源上实现 100% 防卷屏稳定性。

### 4.5 运行时动态自适应与 VSCode 尺寸锁死解决机制（Dynamic Sizing & ConPTY Adaptation）

#### 1. 痛点分析（VSCode 终端尺寸锁死）
在现代开发者环境中，终端绝非一成不变的 80×24 或 120×80 窗口。在 VSCode、Windows Terminal 中，用户会随时：
* 左右拖动侧边栏、上下拖动集成终端面板大小；
* 在开发过程中随时分屏（Split Terminal）；
* 使用快捷键 `Ctrl + =` 或 `Ctrl + -` 缩放终端字体大小。

若引擎尺寸锁死为静态尺寸：
* **视口缩小时**：字符超出物理宽度强制折行，破坏坐标映射，满屏出现错乱乱码；
* **视口放大时**：游戏画布孤立在左上角狭小区域，右方与下方产生大面积黑边，毫无沉浸感；
* **高频查询开销**：若每一帧都调用系统 API 查询终端尺寸（如 Win32 的 `GetConsoleScreenBufferInfo`），过高的系统调用上下文切换将严重拉低 60 FPS 帧率。

#### 2. 高性能降频采样与自适应管线（Resize Pipeline）
引擎实现了**10 帧降频采样感知 + 差量缓存动态重构 + 游戏视口几何重排**的完整自适应管线：

```mermaid
sequenceDiagram
    participant Host as 游戏宿主主循环 (60 FPS)
    participant Driver as TerminalDriver
    participant Canvas as TerminalCanvas
    participant Game as 子游戏 (Dino/Snake)

    loop 每 10 帧检测一次
        Host->>Driver: GetTerminalSize(cur_cols, cur_rows)
        alt 物理尺寸发生变化 (target_w != canvas.w || target_h != canvas.h)
            Host->>Canvas: Resize(target_w, target_h)
            Note over Canvas: 动态重分配 front/back 像素缓冲与 text_grid
            Host->>Driver: ClearScreen() (\033[2J\033[H)
            Host->>Canvas: ForceRedraw() (重置所有差量状态)
            Host->>Game: OnResize(target_w, target_h)
            Note over Game: 动态重排地平线/自适应居中网格
        end
    end
```

1. **降频检测**：主循环维持 60 FPS，但以 10 帧为一个检测步频（约 166ms 检测一次）。既能实现用户拖拽窗口时的“秒级跟手动感自适应”，又将系统调用开销压缩至每秒仅 6 次，CPU 占用率低于 0.1%。
2. **缓存安全重置**：`canvas.Resize()` 动态重构 `front_buffer_`、`back_buffer_`、`text_grid_` 与 `front_text_grid_`，并触发 `driver.ClearScreen()` 与 `canvas.ForceRedraw()`，彻底消除拖拽过程中的脏像素、边缘幽灵字符与重影。
3. **游戏逻辑无缝联动**：
   * **DinoGame**：地面物理基准线 `ground_y_` 动态更新为 `canvas_h - 14`，云朵与夜空星月生成范围自适应拉伸，右侧障碍物刷新坐标自适应新边界；
   * **SnakeGame**：单元格经 Day 2 打磨升级为高密度 $2 \times 2$ 像素（颗粒度减小 50%），按画布尺寸自适应重新计算网格行列数与居中偏移量，并使用 `std::clamp` 安全截断已有蛇身与食物坐标，绝不越界；
   * **TetrisGame**：自动根据终端视口高度动态切换方块单元格像素尺寸（2×2 或 3×3）并重新居中 12×20 棋盘与两侧 Hold / Next / Score 面板；
   * **MarioGame**：动态更新垂直渲染偏移 `render_offset_y_` 与横向卷轴视口宽度，确保 14 行关卡地形（84 像素高）始终贴合当前画布视窗。

### 4.6 混合渲染架构：终端原生矢量文本图层与半字符像素融合（Hybrid Text Layer）
在低分辨率半字符像素画布（如 120×80）中，若使用点阵位图（如 3×5、4×6 像素字模）绘制文字，字符极其粗糙扭曲，数字 `8`、`0`、`6` 或字母 `B`、`D` 极难辨别，严重损害街机 HUD看板、比分面板与结算弹窗的观感。

为此，引擎创新引入了**混合渲染图层架构（Hybrid Text Layer & TrueColor Pixel Fusion）**：

```text
┌──────────────────────────────────────────────────────────────┐
│  图层 2：原生矢量文本图层 (TextGlyph Grid: Rows x Cols)       │
│  - 采用操作系统终端矢量字体 (Cascadia Code / Consolas)       │
│  - 100% 锐利清晰、无点阵锯齿、字迹现代高雅                     │
├──────────────────────────────────────────────────────────────┤
│  图层 1：半字符 TrueColor 像素底图 (Pixel Grid: 2*Rows x Cols) │
│  - 纯正复古 8-bit / 16-bit 街机像素质感                      │
│  - 负责小恐龙、障碍物、蛇身、食物、关卡背景渲染               │
└──────────────────────────────────────────────────────────────┘
```

1. **数据结构抽象**：
   ```cpp
   struct TextGlyph {
       char ch = 0;              // 0 表示无文本覆盖 (使用半字符像素底图)
       Pixel fg{255, 255, 255};  // 文本前景色 (24-bit TrueColor)
       Pixel bg{0, 0, 0};        // 文本背景色
       bool transparent = true;  // 若为 true 则背景继承底层半字符像素颜色
   };
   ```
2. **差量合成算法**：
   在 `TerminalCanvas::Present()` 进行每行单元格扫描时：
   * 若当前单元格处 `cur_text.ch != 0`：优先输出该原生 ASCII 字符，背景色根据 `transparent` 自动混合底层像素颜色，文本由宿主终端的矢量字体引擎进行硬件级抗锯齿渲染；
   * 若 `cur_text.ch == 0`：正常执行上半像素与下半像素比对，输出半字符 `▀`。
3. **视觉效果**：既保留了纯粹复古的街机像素美学，又赋予了文字信息 100% 现代超清的极致可读性。

### 4.7 高精度帧同步与双模输入架构（1ms Timer & Hardware Key Polling）
1. **1ms 多媒体高精度时钟（Windows `winmm`）**：驱动初始化时调用 `timeBeginPeriod(1)`（退出时 `timeEndPeriod(1)`），消除默认 15.6ms 系统时钟粒度导致的 `sleep_for` 帧间隔抖动，锁定稳定 60 FPS。
2. **事件轮询 + 硬件键态直采双模输入**：
   * 离散操作游戏（贪吃蛇、俄罗斯方块、菜单导航）使用 `PollKey()` 非阻塞事件队列；
   * 连续动作平台游戏（像素马里奥）叠加 `IsKeyDown(KeyCode)` 硬件级实时键态查询（并带窗口焦点校验），彻底消除操作系统按键自动重复延迟（Auto-Repeat Delay）带来的起步顿挫与长按断触。

---

## 5. 四合一子游戏算法与当前实现规范

### 5.1 Google 经典小恐龙（Dino Runner — ✅ 已闭环）
* **核心物理**：起跳初速度 `-102.0f`、重力 `210.0f`（顶点跃升 24.8px），长按空格提供可变上升升力，空中按 `S` 键赋予向下俯冲冲量；采用**多盒复合碰撞体**（头部/躯干/腿部独立判定盒 + 障碍物内缩容错边距）。
* **障碍物与氛围**：16×16 像素暴龙与 22×9 下蹲流线造型，支持单/双/巨型仙人掌与低/高空双帧扇翅翼龙；包含奔跑扬尘粒子、昼夜模式切换（夜空星月）、整百闪烁提速与街机金币奖励。

### 5.2 经典贪吃蛇（Classic Snake — ✅ 已闭环）
* **核心机制**：自适应画布的 **$2 \times 2$ 高密像素网格**（120×80 默认画布下为 $54 \times 34$ 网格），`std::deque<GridPoint>` 记录蛇身，初始步频 95ms 随吃果递增。
* **手感与视觉**：2 级连按输入缓冲队列（`input_queue_`）+ 同帧防自噬反向锁；立体宝石倒角渐变蛇身、明眸吐信蛇头与收窄蛇尾；限时闪烁金苹果（7 秒倒计时 HUD 进度条 `GOLD [====--]`）与街机金币累计。

### 5.3 经典俄罗斯方块（Tetris — ✅ 已闭环）
* **核心机制**：由经典 10 列拓宽升级为 **$12 \times 20$ 街机宽幅容器**，7-Bag 公平随机发牌器与 Next 队列预览。
* **现代街机手感**：完整标准 **SRS 踢墙旋转偏移表**、0.5s 触底锁死延迟（Lock Delay，最多支持 15 次移动/旋转重置）、Ghost 落点虚影投影、`C` 键 Hold 单次暂存锁存、空格硬降加分；满行纯白高亮闪烁消行，4 行满消触发 `★ TETRIS! +800 ★` 霓虹特效与双倍金币。

### 5.4 像素马里奥（Mario Platformer — ✅ 已闭环）
* **纯文本关卡构建**：`LevelMap` 解析 **160 列 × 14 行** World 1-1 复刻 ASCII 关卡（`kTileSize = 6`，涵盖 `#` 地面、`B` 红砖、`?` 问号箱、`[]/{}` 水管、`S` 阶梯、`|/*` 旗杆、`C` 金币、`E` 板栗仔）。
* **AABB 物理与手感调优**：$5 \times 7$ 像素碰撞盒分离轴解算；60FPS 键态直采、起跳初速 $130.0$ px/s（最大跃升 33.8px，从容越过 24px 高管与悬崖）、松键 50% 垂直速度截断、土狼时间（0.12s）、预跳跃缓冲（0.14s）、台阶边缘圆滑吸附（2.2px）及单向向右平滑卷轴摄像机。
* **完整交互与通关闭环**：
  * 顶击问号砖/红砖：砖块上弹 2~3px 弹性回落，问号砖转为铁砖并跃出 3 帧旋转金币 + `+200` 飘字，红砖震颤 `+50`；
  * 板栗仔巡逻 AI：遇阻自动掉头、重力落体；下落踩头压扁为薄饼残影（0.35s 自动消散）并赋予标准/蓄力反弹（-85 / -120 px/s），侧碰触发死亡抛物线；
  * 旗杆终点结算：`FlagSliding`（顺杆滑落 + 绿旗同步下降）→ `WalkingToCastle`（自动漫步城堡）→ `LevelClear`（剩余时间每秒 50 分飞速折算 + 1000 通关大奖 → 自动持久化写入 SQLite）。

---

## 6. CLI 指令式启动与一键分发机制

### 6.1 全量指令清单（v1.3.0 全部已上线 ✅）
```bash
retro                        # ✅ 唤起全屏交互式终端 ASCII 艺术大厅（支持 1-4 快选、L 键 6 页签榜单/数据中心、O 键设置、D 键每日挑战、T 键换主题、Y 键双向云同步）
retro dino                   # ✅ 直达 Google 小恐龙跑酷（支持 --speed / --accel / --map）
retro snake                  # ✅ 直达经典贪吃蛇（支持 --speed / --accel）
retro tetris                 # ✅ 直达经典俄罗斯方块（支持 --speed / --accel）
retro mario                  # ✅ 直达像素马里奥
retro daily <game>           # ✅ 每日同种挑战（本地专属不上云，锁定标准参数）
retro demo                   # ✅ 启动渲染引擎弹球演示
retro rank [overall|game] [--scope weekly|alltime] [--map ...] [--speed ...] [--accel ...]  # ✅ 方案 A 总榜与参数筛选周/历史榜（断网自动降级）
retro stats [game]           # ✅ 打印个人生涯/周汇总与二维参数联表矩阵 (Map -> Speed x Accel α)
retro account [show [--reveal] | link <RETRO-XXXX-XXXX>]  # ✅ 查看账户/脱敏同步码，或跨设备认领合并云存档
retro sync                   # ✅ 双向同步（云端拉取合并 + 档案偏好推送 + 全量参数战绩补交）
retro config [show|set-url|set-name|set-theme|set-lang|set-speed|set-accel|set-map|reset-tuning|set-key|clear-url]  # ✅ 完整本地/云端与调优配置
retro help                   # ✅ 查看命令行帮助手册
retro --test-all             # ✅ 一键运行全量离线自动化自测套件（v1.0.x ~ v1.3.0 全覆盖）
retro --test-cloud [url]     # ✅ 执行云端双向同步、方案 A 总榜、跨设备认领、LWW、30s 缓存与硬超时 E2E 自测
retro --test-games           # ✅ 执行四合一游戏全量无头自动化回归测试
retro --test-lobby           # ✅ 执行 ASCII 艺术大厅与 4 主题调色盘自测
retro --test-db              # ✅ 执行本地 SQLite3 集成自测
retro --test-render          # ✅ 执行 60 FPS 差量渲染性能基准测试
```

---

## 7. 渐进式协作规范与前置门禁机制（Progressive Protocol）

为杜绝“盲目狂飙、地基不稳”以及“功能半成品堆积”的风险，项目确立以下**严格的前置门禁机制**：

### 7.1 “向前一步，必先回顾”门禁原则（Review-Before-Advance Gate）

```mermaid
flowchart TD
    StartStep["进入新阶段开发 (Day N)"] --> Step1["步骤 1: 前置回顾与回归检验 (Day N-1 Review)"]
    Step1 --> CheckBuild{"上日交付物能否编译跑通？"}
    CheckBuild -- 否 --> FixIssue["停步！修复前日缺陷直至绿灯"]
    FixIssue --> Step1
    CheckBuild -- 是 --> CheckDone{"核心功能是否 100% 达成验收标准？"}
    CheckDone -- 否 --> CompleteTask["补齐遗留任务"]
    CompleteTask --> Step1
    CheckDone -- 是 --> Step2["步骤 2: 与用户对齐前日成果，明确今日任务拆解"]
    Step2 --> Step3["步骤 3: 专注编码实现当日任务 (Atomic Coding)"]
    Step3 --> Step4["步骤 4: 自动五维代码审查 (Auto Code Review)"]
    Step4 --> Step4b["步骤 5: 修复审查缺陷并回归自测 (Build & --test-all)"]
    Step4b --> Step5["步骤 6: 汇报变更与审查结论，等待用户明确指令"]
```

1. **绝对禁止跳步**：在开始推进任何新一天/新阶段任务前，必须以简短、清晰的条目向用户**逐项回顾前一天（Day N-1）的已交付功能、验证情况与留存状态**。
2. **基石未稳，绝不加砖**：如果前一天的模块存在编译错误、内存泄漏或未闭环的交互 Bug，必须**就地修复并通过测试**，严禁带着隐患开启下一日开发。
3. **每日收尾交付明确**：每次阶段任务结束，输出可独立运行并验证的成果物，给出明确的终端验证命令。

### 7.2 编码完成后自动代码审查门禁（Auto Code Review Gate）

> [!IMPORTANT]
> **【强制质量门禁】**：**每次完成功能编码、重构或缺陷修复后，必须自动执行一次系统化的五维代码审查（Code Review），优先调用独立上下文审查代理（`code-reviewer`）并遵循 `code-review-and-quality` 规范，严禁跳过审查直接宣称完成或提交代码！**

每次编码完成后的自动审查必须覆盖以下五个维度并按严重级别分级处理：
1. **正确性（Correctness）**：核验实现与 Spec 验收标准一致、边界条件（空值/极值/窄终端/跨平台/异常输入）与失败路径全覆盖、自动化测试能真实捕捉回归。
2. **可读性与简洁度（Readability & Simplicity）**：命名一致、控制流清晰、及时抽取重复逻辑、杜绝死代码与过度抽象。
3. **架构一致性（Architecture）**：遵守现有分层边界与依赖方向（无循环依赖）、避免把特性逻辑塞进共享核心、控制单文件健康体量。
4. **安全性（Security）**：外部文件/CLI 参数/网络输入一律视为不可信，执行严格边界与完整性校验（如 CRC32、SQL 参数化、防路径穿越），严禁泄露密钥。
5. **性能与资源边界（Performance）**：60 FPS 主循环零阻塞、内存与采样有硬上限、避免热路径冗余分配与无界循环。

**缺陷处置铁律**：
* **`Critical`（阻断级）与 `Required`（必改级）**：必须**就地修复**并重新跑通 `build.bat` 与 `retro.exe --test-all` 回归验证，直至清零；
* **`Optional` / `Nit`（建议级）**：在交付汇报中如实列出，由用户决定是否采纳或顺延下一迭代；
* **审查结论随变更汇报**：每次任务结束必须附带简洁的审查结论摘要（发现项、已修复项、剩余可选建议与验证状态）。

---

## 8. Git 版本控制与提交安全规范（Git Workflow Protocol）

为保证代码资产完全受控于用户，杜绝误操作与脏提交，特确立以下 **Git 铁律**：

### 8.1 核心铁律：禁止自动提交（No Auto-Commit Policy）

> [!CAUTION]
> **【安全第一原则】**：
> **除非用户在对话中给出明确指令（如“请提交本次代码”、“commit 当前进度”、“提交并推送到仓库”等），AI 助手在任何情况下均绝对不得私自、擅自执行 `git commit` 或 `git push`！**
> 
> 日常开发中，AI 助手的职责是**编写代码、保证编译与测试通过、更新文档并使用 `git status` 呈现代码变更清单**，将最终的版本发布与提交决策权 100% 留给用户。

### 8.2 提交前检查清单（Pre-Commit Checklist）

当用户发出提交指令后，必须严格遵循以下核验流程：
1. **环境与中间件过滤（.gitignore 审查）**：
   * 确保 Python 虚拟环境（`.venv/`）、构建缓存（`build/`、`*.o`、`*.obj`）、本地测试数据库（`*.db`）与编译可执行文件（`*.exe`）绝不进入暂存区。
2. **变更范围确认与自动代码审查通过**：
   * 确认已按第 `7.2` 节完成五维代码审查，所有 `Critical` / `Required` 缺陷已清零；
   * 执行 `git status` 确认待提交文件列表；
   * 执行必要的格式化与编译测试（`build.bat` + `retro.exe --test-all` 全绿）。
3. **规范提交信息（Conventional Commits 规范）**：
   * `feat(模块名): 新增功能说明`（例如：`feat(engine): 实现半字符双缓冲差量画布`）
   * `fix(模块名): 修复缺陷说明`（例如：`fix(mario): 修复下落踩怪时 AABB 穿模边界判定`）
   * `refactor(模块名): 代码重构`
   * `docs: 文档更新`
   * `chore: 构建或环境配置调整`

### 8.3 语义化版本号划分规范（Semantic Versioning：`MAJOR.MINOR.PATCH`）

为保证后续长期迭代的边界清晰，发行版本严格遵循 **SemVer（`vMAJOR.MINOR.PATCH`）**，每个位次承载明确契约：

| 版本级别 | 编号示例 | 适用变更边界 | 典型场景（结合本项目） |
| :--- | :--- | :--- | :--- |
| **`PATCH`（修订版）** | `v1.0.1`、`v1.0.2`、`v1.0.3` | **缺陷修复、手感微调、构建/脚本修补、小幅体验打磨**；不新增独立游戏模式、不引入新数据表/新外部文件格式、100% 向后兼容。 | 修复渲染乱码/越界、修复马里奥长短跳或小恐龙间距、零 DLL 构建修正、文档与自测补全。 |
| **`MINOR`（次版本）** | `v1.1.0`、`v1.2.0`、`v1.3.0` | **向后兼容的明确功能里程碑**：新增玩法模式、新增引擎子系统、新增独立游戏卡带、新增向后兼容的本地/云端表结构或 CLI 子命令组。 | `v1.1.0` 每日同种挑战（Daily Seed）+ 15Hz 轨迹幽灵竞速（`.rghost`）；未来 `v1.2.0` 构建伴侣模式（`--wrap`）或卡带混剪（Remix）、金币商店/BGM 等。 |
| **`MAJOR`（主版本）** | `v2.0.0` | **破坏性架构升级或不兼容变更**：不兼容的本地数据库/云端 API 协议重构、核心接口重写或平台代际跃迁。 | 实时网络联机架构、插件化卡带 SDK、不兼容的云端 API v2 协议迁移。 |

> **当前节点定级结论**：
> * `v1.0.2` 属于 `v1.0.x` 完善与修复线的收口版本（集中了双语、改键、音效、老板键及物理/渲染打磨）；
> * 下一阶段的 **「每日同种挑战 + 轨迹幽灵竞速（含 `.rghost` 导出/导入与新本地表）」** 属于标准功能增量里程碑，定级为 **`v1.1.0`**（而非 `v1.0.3`），从而将“稳定维护线（`1.0.x`）”与“新玩法迭代线（`1.1.x`）”彻底分离。

### 8.4 连号发行与跳号发行规则（Sequential vs. Skipping Policy）

1. **同一层级内严格连号，禁止随意跳号**：
   * 同一版本线内按序递增：`v1.0.0 → v1.0.1 → v1.0.2`、`v1.1.0 → v1.1.1 → v1.1.2`。不允许无理由出现 `v1.0.2 → v1.0.5`。
2. **跨层级升级允许自然跳号（SemVer 标准跃迁）**：
   * 当 `v1.0.2` 稳定无须补丁，且下一迭代已达到 `MINOR` 或 `MAJOR` 门槛时，**直接由 `v1.0.2` 跃迁发布 `v1.1.0`**，无需硬凑一个 `v1.0.3`；同理，后续可由 `v1.1.0` 直接跃迁 `v1.2.0` 或 `v2.0.0`。
   * `v1.0.3` 仅在已发布的 `v1.0.2` 确实需要独立修补（Hotfix / Patch）时启用。
3. **已打标签不可复用，未发布废案不占号**：
   * 任何**已推送并打 Tag 的版本号均为不可变快照**；即便刚发完就发现缺陷，也必须顺延至下一修订号（如 `v1.0.2 → v1.0.3`），严禁删 Tag 重打覆盖历史；
   * 若某个本地开发分支中途废弃且从未发布 Tag，直接删除分支即可，不消耗正式版本号。

### 8.5 分支编号与发行版本映射规范（Branch-to-Release Mapping）

为兼顾清晰度与轻量协作成本，项目采用 **「稳定主干 `main` + 版本对应分支 `version_X.Y.Z` + 不可变发行标签 `vX.Y.Z`」** 模型：

* **`main`（稳定主干）**：永远保持可编译、`--test-all` 100% 绿灯，其 `HEAD` 始终对应最新已正式发布的版本。
* **`version_X.Y.Z`（版本分支）**：与计划发布的版本 **严格 1:1 对应**（沿用现有命名如 `version_1.0.2`、`version_1.1.0`、`version_1.0.3`）。单人/轻量团队节奏下直接在该版本分支内做原子提交即可；仅当单一版本体量过大需并行隔离时，可临时从 `version_X.Y.Z` 切出短期 `feat/<topic>` / `fix/<topic>`，验收后合回该版本分支并立即删除。
* **`vX.Y.Z`（Annotated Tag）**：作为最终发行与 GitHub Release 的唯一真相来源。仅在 `version_X.Y.Z` 全部验收通过并合入 `main` 后，在 `main` 上执行 `git tag -a vX.Y.Z -m "Release vX.Y.Z: ..."`。

```mermaid
flowchart LR
    V100["main: v1.0.0"] --> V101["main: v1.0.1"]
    V101 --> B102["branch: version_1.0.2<br/>(QoL / 物理与渲染收口)"]
    B102 -->|"验收合并 + Tag"| V102["main: v1.0.2"]
    V102 -->|"新玩法里程碑(MINOR)"| B110["branch: version_1.1.0<br/>(Daily Seed + 轨迹幽灵)"]
    V102 -.->|"若需紧急补丁(PATCH)"| B103["branch: version_1.0.3<br/>(Hotfix)"]
    B110 -->|"验收合并 + Tag"| V110["main: v1.1.0"]
```

### 8.6 何时留在当前分支 vs. 何时新建分支（决策矩阵）

| 场景 | 正确操作 | 原因与约束 |
| :--- | :--- | :--- |
| 当前 `version_X.Y.Z` **尚未合入 `main` 且未打 Tag**，需补充该版本范围内的收尾修复、自测或文档（如规范补充） | **留在当前 `version_X.Y.Z` 分支继续开发** | 避免为未发布版本制造无意义的碎片分支。 |
| 上一版本已验收、合入 `main` 并打上 `vX.Y.Z` Tag，准备开始任何新需求或新修复 | **从 `main` 新建 `version_A.B.C` 分支** | 已发布版本分支视作归档冻结，绝不在旧版本分支上叠加新版本代码。 |
| 当前仍在未发布的 `version_1.0.2` 上，但准备启动跨级别大功能（如 `v1.1.0` 的 Daily Seed + 幽灵竞速） | **先收口并合并发布 `v1.0.2`，再从 `main` 新建 `version_1.1.0`** | 防止新功能的半成品污染已稳定的 `v1.0.2` 交付基线，确保随时可回退与独立发版。 |
| 正在 `version_1.1.0` 开发期间，已发布的 `v1.0.2` 出现紧急 Bug 需要立刻发补丁 | **从 `main`（或 `v1.0.2` Tag）新建 `version_1.0.3` 热修分支** | 独立验证、合并 `main` 并打 `v1.0.3` Tag 后，再将该修复合回 `version_1.1.0` 保持同步。 |

**标准发版收口流程（由用户显式确认后执行）**：
1. 在 `version_X.Y.Z` 上完成构建（`build.bat`）与全量自测（`retro.exe --test-all`），更新对应文档与变更摘要；
2. 切回 `main`，合并 `version_X.Y.Z`（`git merge --no-ff version_X.Y.Z` 以保留清晰版本演进脉络）；
3. 在 `main` 上打附注标签 `git tag -a vX.Y.Z -m "Release vX.Y.Z: <摘要>"`；
4. 推送 `main` 与标签（如需发布 GitHub Release），之后再基于最新 `main` 切出下一版本的 `version_A.B.C` 分支。

---

## 9. 细化渐进式落地执行表（相对迭代周期）

项目整体划分为 **7 个相对阶段（Day 1 ~ Day 7）**，摆脱死板的固定日历日期限制，以实际完成度和里程碑验收为基准稳步推进：

```mermaid
flowchart LR
    D1["✅ Day 1<br/>引擎底座与本地DB"] --> D2["✅ Day 2<br/>小恐龙与贪吃蛇闭环"]
    D2 --> D3["✅ Day 3<br/>经典俄罗斯方块"]
    D3 --> D4["✅ Day 4<br/>马里奥物理与地图"]
    D4 --> D5["✅ Day 5<br/>马里奥交互与结算"]
    D5 --> D6["✅ Day 6<br/>Serverless云端DB"]
    D6 --> D7["✅ Day 7<br/>大厅与一行流发布"]
```

---

### Day 1：终端底层驱动、半字符真彩画布与嵌入式 SQLite 闭环

> **当前状态**：✅ **已完成并提交 (Commit: `ca20fca`)**，`retro --test-db` 与 `retro --test-render` 全量通过。

* **前置回顾**：项目环境与依赖确认（C++17 编译器可用性、`uv` 虚拟环境管理正常）。
* **Task 1.1：终端虚拟终端（VT100）驱动与非阻塞键盘监听**
  * **目标**：在 Windows 与 Linux 终端开启 UTF-8 输出与 ANSI 模式，隐藏光标，捕获非阻塞单按键。
  * **代码文件**：`src/engine/TerminalDriver.h`, `src/engine/TerminalDriver.cpp`
  * **核心函数**：
    * `bool TerminalDriver::Init()`：Windows 下开启 `ENABLE_VIRTUAL_TERMINAL_PROCESSING`；设置代码页 `SetConsoleOutputCP(CP_UTF8)`；输出 `\033[?25l` 隐藏光标。
    * `void TerminalDriver::Restore()`：程序退出时恢复光标 `\033[?25h`。
    * `KeyCode TerminalDriver::PollKey()`：非阻塞轮询（Windows: `_kbhit()` + `_getch()`；Linux: `termios` Raw Mode）。
  * **验收标准**：无需按回车即可在终端实时捕获 WASD/空格键值；按 `Q` 退出并恢复光标。

* **Task 1.2：半字符（▀）真彩像素双缓冲差量画布**
  * **目标**：实现固定 120×80 像素虚拟画布，刷新时只向终端输出变更像素，杜绝频闪。
  * **代码文件**：`src/engine/TerminalCanvas.h`, `src/engine/TerminalCanvas.cpp`, `src/engine/Color.h`
  * **核心函数**：
    * `void TerminalCanvas::SetPixel(int x, int y, Pixel color)`：写入 `backBuffer`。
    * `void TerminalCanvas::Present()`：逐对差量比对 `frontBuffer` 与 `backBuffer`，生成 ANSI 流写入 stdout。
  * **验收标准**：在终端运行 60 FPS 弹跳的 24位 RGB 彩球，运行 30 秒屏幕 0% 频闪。

* **Task 1.3：官方单源码 `sqlite3.c` 编译集成与本地数据库封装**
  * **目标**：静态编译 SQLite，实现自动建表与分数本地持久化。
  * **代码文件**：`src/db/sqlite3.h`, `src/db/sqlite3.c`, `src/db/LocalDatabase.h`, `src/db/LocalDatabase.cpp`
  * **核心函数**：
    * `bool LocalDatabase::Open()`：自动定位 `%LOCALAPPDATA%/RetroArcade/local_arcade.db` 并建表。
    * `int LocalDatabase::GetHighScore(const std::string& gameId)`
    * `bool LocalDatabase::SaveScore(const std::string& gameId, int score, int coins)`
  * **验收标准**：磁盘自动生成 `local_arcade.db`；测试写入记录后重启程序能正确读出。

---

### Day 2：双轻量基准玩法闭环（Google 小恐龙 + 经典贪吃蛇）

> **当前状态**：✅ **已完成全量闭环、体验打磨与提交 (Commits: `7a76118`, `a44a292`)**，自动化测试通过率 100%。

* **前置回顾（Day 1 回顾清单）**：
  1. 验证 `TerminalDriver` 光标恢复与按键捕获稳定性；
  2. 验证 `TerminalCanvas` 差量双缓冲 60 FPS 刷新无卡顿；
  3. 验证本地 `local_arcade.db` 读写无报错。
* **Task 2.1：小游戏统一抽象接口 `IGame` 建立**
  * **代码文件**：`src/games/IGame.h`（Init, OnResize, HandleInput, Update, Render, IsGameOver, GetReport）
  * **达成效果**：规范生命周期管理与局后战报协议，解耦具体游戏与终端引擎驱动。
* **Task 2.2：Google 经典小恐龙跑酷（Dino Runner）**
  * **代码文件**：`src/games/dino/DinoGame.h`, `src/games/dino/DinoGame.cpp`
  * **核心逻辑**：跳跃动力学初速度截断、S 键下蹲俯冲、仙人掌与高低翼龙动态生成与扇翅动画、AABB 碰撞检测、日夜模式交替与整百闪烁。
  * **验收标准**：通过无头逻辑自测与交互测试，阵亡后最高分自动同步 SQLite。
* **Task 2.3：经典贪吃蛇（Classic Snake）**
  * **代码文件**：`src/games/snake/SnakeGame.h`, `src/games/snake/SnakeGame.cpp`
  * **核心逻辑**：平滑网格步进、同帧防自噬反向锁（Anti-Reverse Lock）、限时闪烁金苹果与街机金币系统、动态速度提升。
  * **验收标准**：通过转向与防反向测试，撞墙与咬尾即时触发 Game Over 并完成结算。
* **Task 2.4：终端画布尺寸自适应与原生超清文本图层（Canvas Dynamic Adaptation & HD Text）**
  * **代码文件**：`src/engine/TerminalCanvas.h/.cpp`, `src/engine/TerminalDriver.cpp`, `src/main.cpp`
  * **核心解决**：
    1. 彻底解决 VSCode / Windows Terminal 拖拽尺寸锁死与拉伸撕裂；
    2. 注入 `\033[?7l` 关闭终端自动换行并设立底部保护行，根治硬件级卷屏；
    3. 引入原生 `TextGlyph` 矢量文本覆盖层，彻底消除 3×5 像素马赛克字迹。
* **Task 2.5：自动化无头回归测试套件（Headless Verification Suite）**
  * **命令行接口**：`retro --test-games`
  * **覆盖项**：恐龙跳跃初速度、重力回落接地、下蹲形态、奔跑积分累计、贪吃蛇步进坐标偏移、转向响应、同帧防反向安全锁、撞墙死亡检测。
* **Task 2.6：全量体验与手感深度打磨（Full-Suite Refinement & Fine-Grained Polish）**
  * **触碰判定与物理精细化（彻底根治必死 Bug）**：
    1. **多盒复合碰撞体（Compound Multi-Box Hitbox）**：将小恐龙拆分为头部盒、胸腹躯干盒、双腿盒（下蹲为超低流线盒），并引入障碍物内缩缓冲边缘（Inset Padding），彻底消除头颈下部与后腿上部的大面积“空气死区”；
    2. **物理跳跃跃升标定**：起跳初速度调整为 `-102.0f`，重力标定为 `210.0f`，顶点跃升达 24.8 像素，从容越过 15~18 像素仙人掌；支持长按升力微调与空中 S 键急降俯冲。
  * **像素颗粒度减半与高密度位图重绘（High-Density Pixel Art）**：
    1. **小恐龙**：升级为 16×16 超清暴龙造型（眼部灵动高光、背部角质脊刺、清晰脚趾步态）、22×9 俯冲流线造型、单/双/巨型多叉仙人掌与 16×9 翼龙双帧翼膜扇翅；新增奔跑后脚扬尘微粒系统与夜空月亮繁星；
    2. **贪吃蛇**：单元格由 3×3 缩减至 **2×2 细致像素**（颗粒度减小 50%，棋盘容量翻倍），蛇身引入晶莹宝石立体倒角光影与 Cyberpunk 渐变，新增吐信明眸蛇头、收窄蛇尾与微型绿叶苹果。
  * **操控手感与输入队列（Input Queue）**：
    1. 贪吃蛇引入 2 级连按输入缓冲队列，杜绝高步频极速连按转弯丢键卡顿；
    2. 贪吃蛇右上角 HUD 新增金苹果限时倒计时进度条（`GOLD [====--] 4s`）；
    3. 小恐龙增加整百提速 +1 街机金币奖励机制，统一两款游戏经济系统；
    4. 驱动层注入 Windows `timeBeginPeriod(1)` 1ms 高精度定时器，彻底消除 `sleep_for` 毫秒级时钟调度抖动。

---

### Day 3：经典俄罗斯方块（Tetris Engine）与消行手感

> **当前状态**：✅ **已完成全量开发、宽幅优化与提交 (Commits: `b475ee8`, `d586d8e`)**，自动化测试通过率 100%（覆盖 7-bag 生成、左右夹持、SRS 踢墙、硬降、消行下沉、4 行 TETRIS 爆奖、Hold 锁存与 Game Over 判定；容器优化升级为 12 列宽幅街机布局）。

* **前置回顾（Day 2 回顾清单）**：
  1. 回归运行小恐龙与贪吃蛇，确认按键与渲染无冲突；
  2. 确认 `IGame` 抽象可平滑容纳后续游戏接入。
* **Task 3.1：7 种骨牌矩阵编码与空间旋转**
  * **代码文件**：`src/games/tetris/TetrominoData.h`（预定义 7 种经典形状 I/J/L/O/S/T/Z 各 4 个朝向位图、专属宝石色调与完整 SRS 踢墙偏移表）。
* **Task 3.2：核心容器网格逻辑与下落锁死**
  * **代码文件**：`src/games/tetris/TetrisGame.h`, `src/games/tetris/TetrisGame.cpp`
  * **核心逻辑**：$12 \times 20$ 街机宽幅容器、7-Bag 防发牌偏倚发生器、0.5s 触底锁死延迟（Lock Delay）、空格键硬降加分、Ghost 虚影投影下落定位、Hold 暂存机制（按 C 键单次置换）。
* **Task 3.3：踢墙检测（Wall Kick）与消行闪烁特效**
  * **核心逻辑**：标准 SRS 踢墙容错旋转；满行纯白高亮闪烁 10 帧后下沉消行并计分；4 行满消触发 `★ TETRIS! +800 ★` 霓虹弹窗与额外金币；Game Over 自动持久化得分至 `LocalDatabase`。
  * **验收标准**：完整体验一局俄罗斯方块，踢墙、锁死手感顺畅，消行判定无偏差，得分写入本地 DB。通过 `retro --test-games` 自动化测试。

---

### Day 4：像素马里奥基础物理引擎与横向卷轴关卡

> **当前状态**：✅ **已完成全量开发、手感/碰撞深度优化与提交 (Commits: `ef1112c`, `93d3c33`)**，自动化测试通过率 100%（覆盖 160 列关卡 ASCII 解析、实体锚点映射、5×7 分离轴 AABB 动力学、50% 可变跳跃高度截断、单向平滑卷轴摄像机、土狼时间、跳跃缓冲与台阶边缘圆滑吸附 Ledge Step Assist）。

* **前置回顾（Day 3 回顾清单）**：
  1. 回归俄罗斯方块连续消行逻辑与边界检测；
  2. 检查本地数据库各游戏最高分隔离记录情况。
* **Task 4.1：ASCII 纯文本字符关卡解析器**
  * **代码文件**：`src/games/mario/LevelMap.h`, `src/games/mario/LevelMap.cpp`
  * **实现细节**：解析 160 列 × 14 行经典 World 1-1 ASCII 关卡文本，映射地面（`#`）、红砖（`B`）、问号箱（`?`）、水管（`[]/{}`）、阶梯（`S`）、金币（`C`）、怪物（`E`）、旗杆（`|/*`）。
* **Task 4.2：分离轴 AABB 动力学与可变跳跃曲线**
  * **代码文件**：`src/games/mario/Physics.h`, `src/games/mario/MarioGame.h`, `src/games/mario/MarioGame.cpp`
  * **核心算法**：$5 \times 7$ 像素碰撞盒；先 X 轴位移修正，再 Y 轴位移修正并更新接地；松开跳跃键衰减 50% 垂直速度。
* **Task 4.3：水平平滑卷轴摄像机**
  * **实现细节**：摄像机视口跟随马里奥向右推移，单向推进禁止逆行退回。
  * **验收标准**：马里奥在 ASCII 关卡中跑跳、上下台阶无卡墙穿模。
* **Task 4.4：手感迟滞消除与台阶边缘圆滑吸附（Feel & Collision Polish）**
  * **代码文件**：`src/engine/TerminalDriver.h/.cpp`, `src/games/mario/Physics.h`, `src/games/mario/MarioGame.cpp`
  * **核心解决**：
    1. 实现 60 FPS 硬件级键态直采（`IsKeyDown`）与窗口激活过滤，彻底消除 Windows 控制台按键自动重复带来的抽搐卡顿；
    2. 引入土狼时间（0.12s）与预跳跃输入缓冲（0.14s），实现起落连贯与离台平滑跃升；
    3. 引入台阶与管壁边缘圆滑吸附（Ledge Step Assist, 2.2px），消除足尖切入边缘时的横向速度瞬间截死问题；
    4. 起跳初速度校准至 $130.0$ px/s，最大跳跃高度提升至 $33.8$ 像素（预留 10 像素避障净空），实现 24 像素极限高水管与悬崖深渊的从容越障。

---

### Day 5：像素马里奥核心交互打磨（顶砖、踩怪、金币与通关）

> **当前状态**：✅ **已完成全量核心交互开发、动效打磨与提交 (Commit: `9b938d4`)**，自动化无头测试套件通过率 100%（四款游戏共 36 项 PASS 断言全部绿灯）。

* **前置回顾（Day 4 回顾清单）**：
  1. 回归马里奥 AABB 落地与跳跃手感；
  2. 验证长关卡视口平移无撕裂。
* **Task 5.1：问号砖碰撞弹跳与金币弹出动画**
  * **代码文件**：`src/games/mario/MarioGame.h`, `src/games/mario/MarioGame.cpp`
  * **实现细节**：头部向上撞击问号砖，砖块上弹 2~3 像素变空白铁砖并弹性回落；金色金币跃出 5~7 像素并呈现 3 帧旋转动画，计入金币数；浮空得分文字 `+200` 向上飘逸淡出；普通红砖受顶击产生弹性微震动与 `+50` 积分。
* **Task 5.2：板栗仔巡逻 AI 与踩扁/受伤判定**
  * **实现细节**：板栗仔双脚 2 帧踏步交替动画；遇阻（水管/台阶/墙壁）自动掉头；下落（$v_y > 0$ 且足底接触头部）垂直踩中怪兽头部压成薄饼状残影，延迟 0.35 秒后消散；支持根据跳跃键赋予标准反弹（-85px/s）与大弹跳（-120px/s）；侧面碰撞判定受伤阵亡并触发腾空抛物线下坠动画。
* **Task 5.3：旗杆终点通关与完整结算流程**
  * **实现细节**：触碰旗杆触发状态机切换为 `FlagSliding`，马里奥双手攀杆匀速滑落；终点绿色锦旗同步向下滑降；触底后翻转至右侧进入 `WalkingToCastle` 自动漫步；漫步完成后进入 `LevelClear`，剩余时间以每秒 50 分飞速扣减倒算累计至总分；最终加上 1000 分通关大奖并自动持久化写入本地 SQLite 数据库，弹出街机金色结算面板。
* **Task 5.4：Day 5 自动化无头回归自测套件扩展**
  * **命令行接口**：`retro --test-games`
  * **覆盖项**：全量回归 Google 小恐龙（5 项）、贪吃蛇（4 项）、俄罗斯方块（9 项），以及马里奥 Day 4~5 动力学与核心交互（14 组用例 / 18 项断言），100% 绿灯全通。

---

### Day 6：云端 Serverless（Cloudflare D1）与后台非阻塞异步同步

> **当前状态**：✅ **已完成全量开发、端到端闭环测试与提交 (Commit: `60fda16`)**，`retro --test-cloud` 9 项断言 100% 绿灯全通。

* **前置回顾（Day 5 回顾清单 — 已核验绿灯）**：
  1. 四款游戏（`dino` / `snake` / `tetris` / `mario`）单机游玩与本地 SQLite 计分闭环完毕；
  2. 运行 `.\retro.exe --test-db` 与 `.\retro.exe --test-games` 均 100% 通过，本地表结构（`users` / `leaderboards` / `local_inventory`）与第 3.2 节规范完全一致。
* **Task 6.1：Cloudflare D1 数据库初始化与 Worker REST API 编写**
  * **代码文件**：`cloud/wrangler.toml`, `cloud/schema.sql`, `cloud/package.json`, `cloud/tsconfig.json`, `cloud/src/index.ts`
  * **核心接口**：`GET /api/health`、`POST /api/score`（幂等 MAX UPSERT 并返回全服排名）、`GET /api/leaderboard?game=xxx&limit=10`（含输入校验、CORS 与可选 `X-Retro-Key` 鉴权）。
* **Task 6.2：线程安全本地同步队列与后台异步同步线程（`CloudSyncWorker`）**
  * **代码文件**：`src/db/LocalDatabase.h/.cpp`（新增 `std::recursive_mutex`、昵称接口与 `sync_queue` 脏数据表）、`src/db/CloudSyncWorker.h/.cpp`
  * **核心设计**：独立 `std::thread` 工作线程 + 自动挂钩 `SaveScore` 异步回调；Windows 零依赖原生 WinHTTP + 看门狗 2.0s 全链路硬超时保护（DNS/建连/TTFB/读体均严格受限）；传输层断网批次熔断。
* **Task 6.3：断网降级、CLI 指令联调与自动化自测验证**
  * **新增指令**：`retro sync`、`retro rank [game]`、`retro config [show|set-url|set-name|set-key|clear-url]`、`retro --test-cloud [url]`。
  * **验收结果**：断网游玩主线程 `SaveScore` 耗时 < 10ms（60 FPS 零阻断），脏数据持久化保留于 `sync_queue`；恢复连接后 `retro sync` 自动补交，`retro rank` 展示本地战绩 + 云端全球 Top 10。

---

### Day 7：终端 ASCII 大厅、CLI 调度器与一键安装脚本交付

> **当前状态**：✅ **已完成 v1.0 收官全量开发与验收闭环（工作区待审阅提交）**，`build.bat` 静态编译零 DLL 依赖（2.5MB），`retro --test-all` 51 项断言与 `play.ps1` 拉起均 100% 通过！

* **前置回顾（Day 6 回顾清单 — 已核验绿灯）**：
  1. `CloudSyncWorker` 2.0s 看门狗硬超时、断网熔断、脏数据补交与排行榜解析全部通过；
  2. 后台工作线程优雅回收零死锁、零内存泄漏。
* **Task 7.1：极客复古 ASCII 艺术大厅与全局 4 主题调色盘（`AsciiLobby` + `TerminalCanvas`）**
  * **代码文件**：`src/lobby/AsciiLobby.h`, `src/lobby/AsciiLobby.cpp`, `src/engine/Color.h`, `src/engine/TerminalCanvas.h/.cpp`
  * **实现细节**：
    1. 宽屏/窄屏自适应 `RETRO ARCADE` 霓虹 ASCII 大标题与飘动像素星空背景；
    2. 左侧 4 合 1 街机卡带选单（支持 `W/S`/`↑/↓` 环绕导航与数字键 `1~4` 一键直选）；右侧实时动态像素精灵预览窗（奔跑小恐龙、游走贪吃蛇、下落霓虹方块、顶砖马里奥）+ 实时最高分/局数/金币/云同步状态；
    3. 按 `T` 键在 **NES TrueColor / Matrix 绿 / GameBoy DMG / Amber 琥珀 CRT** 之间即时热切并持久化至 `local_inventory`，通过 `TerminalCanvas::Present()` 全局滤镜让大厅与四款游戏全链路实时生效；
    4. 内置 `L` 键全屏 Hall of Fame 战绩覆盖层与 `Y` 键后台一键云同步。
* **Task 7.2：命令行调度器全量完善与大厅↔游戏无缝会话切换（`main.cpp`）**
  * **实现细节**：无参数执行 `retro` 直接唤起 `AsciiLobby`，进入任意游戏并退出时无缝返回大厅刷新最新最高分与云端状态（全程共享单次备用屏会话，零闪烁）；新增 `retro help`、`retro config set-theme`、`retro --test-lobby` 与 `retro --test-all`。
* **Task 7.3：一键构建/启动脚本与最终单文件打包交付**
  * **代码文件**：`build.bat`（Windows 静态单文件构建）、`play.ps1`（Windows PowerShell 一行流自举脚本）、`play.sh`（Linux/macOS Bash 一行流自举脚本）、`README.md`（同步终版状态）
  * **验收结果**：`build.bat` 产出零运行时 DLL 依赖的 `retro.exe`（2,628,096 字节），`.\play.ps1` 自动安装至 `%LOCALAPPDATA%\RetroArcade\bin\retro.exe` 并秒级拉起，全链路闭环达成！

---

## 10. 代码工程结构规范与落地状态（v1.0 全量完成）

```text
game_demo/
├── GEMINI.md                       # [✅ 已落地] 完整架构蓝图、进度总览、版本分支规范与落地路线图
├── README.md                       # [✅ 已落地] 面向开发者与玩家的终版展示文档
├── pyproject.toml                  # [✅ 已落地] 基于 uv 的 Python 3.13 辅助工具配置
├── .python-version                 # [✅ 已落地] Python 运行版本约束
├── main.py                         # [✅ 已落地] Python 辅助工具骨架入口
├── .gitignore                      # [✅ 已落地] Git 忽略配置（过滤 .venv、build、node_modules、.wrangler 等）
├── CMakeLists.txt                  # [✅ 已落地] C++17 CMake 静态编译脚本（Win32 含 winmm + winhttp 链接）
├── build.bat                       # [✅ 已落地] Windows 零依赖静态单文件一键本地构建脚本
├── play.ps1                        # [✅ 已落地] 面向 Windows 用户的一键自举启动 PowerShell 脚本
├── play.sh                         # [✅ 已落地] 面向 Linux/macOS 用户的一键自举启动 Bash 脚本
├── cloud/                          # [✅ 已落地] 云端 Serverless 部署目录 (Cloudflare Worker + D1)
│   ├── package.json                # Node / Wrangler / TypeScript 脚本与依赖配置
│   ├── tsconfig.json               # Cloudflare Workers TypeScript 编译配置
│   ├── wrangler.toml               # D1 与 Worker 配置文件（部署时填入真实 database_id）
│   ├── schema.sql                  # 云端 D1 数据库初始化建表脚本
│   └── src/
│       └── index.ts                # Worker REST API (/api/health, /api/score, /api/leaderboard)
└── src/
    ├── main.cpp                    # [✅ 已落地,1611 行] CLI 路由、大厅↔游戏无缝宿主与 --test-all 自测套件
    ├── engine/
    │   ├── TerminalDriver.h/.cpp   # [✅ 已落地, 431 行] VT100 驱动、Raw Input、IsKeyDown 与 1ms 定时器
    │   ├── TerminalCanvas.h/.cpp   # [✅ 已落地, 398 行] 半字符(▀)真彩双缓冲画布 + 矢量文本层 + 全局调色盘
    │   └── Color.h                 # [✅ 已落地, 133 行] 24-bit TrueColor 与 4 套复古调色盘映射算法
    ├── db/
    │   ├── sqlite3.h / sqlite3.c   # [✅ 已落地] 官方 SQLite 单源文件（静态编译内嵌）
    │   ├── LocalDatabase.h/.cpp    # [✅ 已落地, 711 行] 线程安全本地 SQLite WAL 封装 + sync_queue 脏数据队列
    │   └── CloudSyncWorker.h/.cpp  # [✅ 已落地, 977 行] 后台非阻塞异步同步线程 + WinHTTP 2s 硬超时保护
    ├── lobby/
    │   └── AsciiLobby.h/.cpp       # [✅ 已落地, 764 行] 终端 ASCII 艺术大厅、动态精灵预览与调色盘热切
    └── games/
        ├── IGame.h                 # [✅ 已落地,  54 行] 小游戏统一抽象生命周期与战报接口
        ├── dino/                   # [✅ 已落地, 928 行] Google 小恐龙（多盒碰撞、16×16 暴龙、昼夜微粒）
        │   └── DinoGame.h/.cpp
        ├── snake/                  # [✅ 已落地, 637 行] 经典贪吃蛇（2×2 高密像素、2级输入队列、金苹果）
        │   └── SnakeGame.h/.cpp
        ├── tetris/                 # [✅ 已落地,1058 行] 经典俄罗斯方块（12×20 宽幅、7-Bag、SRS、Hold）
        │   ├── TetrisGame.h/.cpp
        │   └── TetrominoData.h
        └── mario/                  # [✅ 已落地,1573 行] 像素马里奥（160×14 关卡、AABB、顶砖/踩怪/通关）
            ├── MarioGame.h/.cpp
            ├── LevelMap.h/.cpp
            └── Physics.h
```
