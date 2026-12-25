# 🎮 Terminal Retro Arcade v1.5.1 (极客复古终端街机平台)

> **纯终端原生 60 FPS 真彩渲染 · 复古物资商店与四合一主动道具 · 平滑等比加速曲线与排位公平双保险 · 7 套 WCAG 主题 + 跨设备云存档 · 一行命令秒级开玩**

[![Release](https://img.shields.io/badge/Release-v1.5.1-brightgreen?style=flat-square)](https://github.com/Equinox-HHan/Game_demo/releases/latest)
[![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-blue?style=flat-square)](https://github.com/Equinox-HHan/Game_demo)
[![Render Engine](https://img.shields.io/badge/Render-ANSI%20Half--Block%20TrueColor-cyan?style=flat-square)](https://github.com/Equinox-HHan/Game_demo)
[![Database](https://img.shields.io/badge/Database-SQLite%20(Local--First)%20%2B%20Cloudflare%20D1%20(Optional)-orange?style=flat-square)](https://github.com/Equinox-HHan/Game_demo)
[![License](https://img.shields.io/badge/License-MIT-green?style=flat-square)](#开源协议)

---

## 📖 项目简介

**Terminal Retro Arcade** 是一款原生运行在命令行终端（Windows Terminal、PowerShell、CMD、Bash、zsh）内的极客复古综合街机平台。项目采用纯 C++17 静态编译，零外部图形库与运行时 DLL 依赖，依托 **ANSI 半字符高密像素引擎（Half-Block Engine）** 直接在字符终端实现 **24 位真彩（TrueColor）、自适应分辨率、60 FPS 零频闪差量渲染** 的街机体验。

平台内置 **交互式 ASCII 艺术卡带大厅** 与 **4 款完整可玩经典游戏**，默认采用 **Local-First（本地优先）** 架构，断网即可完整保存战绩、金币与主题偏好，并支持按需绑定 Cloudflare Workers + D1 开启全球排行榜。

---

## ✨ 核心特性

- **100% 终端原生，零窗口弹窗**：直接嵌入任意支持 VT100 / ANSI TrueColor 的终端，支持动态缩放自适应与退出后完整恢复原终端屏幕（Alternate Screen Buffer）。
- **半字符真彩差量渲染引擎**：利用 UTF-8 半块字符 `▀` 在单字符格内纵向绘制双像素，配合前后双缓冲差量刷新（Delta Buffering），静止帧输出 0 字节、单像素变更仅输出约 45 字节，彻底消除终端闪烁。
- **四合一复古游戏矩阵**：
  1. 🦖 **Google 小恐龙（Dino Runner）**：13×13 精致像素暴龙、玩家友好核心复合碰撞体、四挡起始速度与增速倍率 $\alpha$、小/中/大居中固定逻辑场地、低空翼龙下蹲俯冲、昼夜星月交替与扬尘粒子。
  2. 🐍 **经典贪吃蛇（Snake）**：2×2 宝石网格、小/中/大三挡居中固定场地（终端足够大时锁死画布不拉伸）、2 级连按输入缓冲队列防丢键、同帧防反向自毙锁与限时倒计时金苹果。
  3. 🧱 **经典俄罗斯方块（Tetris）**：12×20 街机宽幅容器、7-Bag 公平发牌、完整 SRS 踢墙旋转、0.5s 触底锁死延迟、Ghost 落点虚影、单次锁存 Hold 暂存与 4 行 `TETRIS!` 爆奖。
  4. 🍄 **像素马里奥（Mario 1-1）**：`8×8` 图块与 `8×10` 精细像素建模、自然比例 ~4.5 格可变跳跃、高摩擦精准启停与反向急刹、普通砖 2 级裂纹/击碎防刷分、空中连踩与旗杆高度分级计分、矮屏平滑垂直跟镜、`P` 暂停及终点像素城堡。
- **v1.5.1 游戏加速曲线重构、排位公平双保险与计时/视觉精修**：
  - 📈 **平滑等比加速曲线（彻底告别尾端暴走与过早封顶）**：在 `GameplayConfig` 收口三游戏速度/间隔单点真源纯函数——俄罗斯方块改为 `0.85^(lines/10 × α)` **按消行数连续等比加速**（标准 1.0x 下每 10 行恒定 +17.65%，Medium 160 行平滑封顶，时间倒流同步回退重力）；贪吃蛇改为 `0.975^(n × α)` 等比衰减（四挡均在 23～30 颗红苹果平滑封顶，修复 `ExtraHigh` 11 颗即封顶失衡）；
  - 🛡️ **排位公平双保险架构（零污染个人榜 / 周榜 / 同步队列 / PB 幽灵）**：活跃对局内按 `[O]` 修改调优参数或后台云存档合并完成时，**锁定本局原参数与排位桶，新参数排队至下一局 / `[R]` 重开生效**（且跨游戏改参互不干扰 CLI 临时覆盖）；内核层同步增设 `tuning_mutated_in_run_` 硬防线，任何路径在活跃局强改参数都将强制走排位隔离（只发金币，结算标注 `[改参未入榜]`）；
  - ⏱️ **计时与视觉细节精修**：俄罗斯方块（上限 4 步/帧，触底即转 Lock Delay）与贪吃蛇（上限 3 步/帧，遇死即停）步进计时器重构为有上限 `while` 循环；贪吃蛇 `dt` 钳制前置至 `Update()` 顶部防止切窗瞬消金苹果；小恐龙满百精准区分「速度提升！」与匀速/满速下的「满百奖励！」，地面沙砾改为按 `current_speed_ * dt` 积分的 60px 世界坐标无缝滚动。
- **v1.5.0 复古物资商店与四合一局内主动道具系统（零改云端排位隔离）**：
  - 🛒 **跨游戏金币钱包与复古物资商店（大厅 / Game Over 按 `[B]`，或 `retro shop`）**：四款游戏赚取的金币统一汇总至个人钱包（老玩家自动无损继承历史累计金币），`shop.*` 库存复用 Tier-2 `profile_json` 跨设备双向同步；大厅支持 `[I]` 携带物资与 `[D]` 每日挑战互斥切换，局内暂停严禁开店，Game Over 可就地补货；
  - ⚡ **四合一专属局内主动道具（自由模式按 `[E]` 发动，自动标为 `[道具局]` 排位隔离但金币照发）**：
    - 🦖 **小恐龙 · 喷火器**：40px 扇形烈焰（0.35s 持续 / 0.4s CD）同帧焚毁前方仙人掌与翼龙；
    - 🐍 **贪吃蛇 · 减速卡**：8 秒“前 20% 平台半速 + 后 80% 半余弦平滑恢复”精准控场；
    - 🧱 **俄罗斯方块 · 时间倒流**：4 槽确定性快照精确回溯最近 3 块落块（同步回退分数/消行/重力，防刷分且 Game Over 禁复活）；
    - 🍄 **像素马里奥 · 无敌星**：6 秒彩虹无敌状态（末 1.5s 快闪预警），任意方向撞飞板栗仔 +200（深坑仍致命）。
- **v1.4.1 贪吃蛇三挡固定地图锁定 & 像素马里奥全面重构排雷**：
  - 🐍 **贪吃蛇小/中/大居中固定竞技盘（`Small 28×14` / `Medium 36×18` / `Large 48×24`）**：与小恐龙对齐，对应锁定逻辑画布 `64×42` / `80×50` / `104×62`；当终端实际尺寸 `>=` 所选地图尺寸时**严格锁死居中画布与网格**，拖拽放大终端不再拉伸棋盘，窄终端自动安全夹紧并显示提示；同步打通 `[O]` 设置、CLI `--map` / `config set-map snake`、`[L]` 榜单 `[M]` 筛选及本地/云端 `default -> medium` 无损迁移（每日挑战锁定标准中图 `36×18`）；
  - 🍄 **马里奥 8×8 建模、高摩擦精准手感、分级破砖与 9 类 Bug 排雷**：
    - 升级为 `8×8` 图块 + `8×10` 马里奥（`7×10` 判定盒）+ `8×7` 板栗仔，满跳校准至自然比例 ~4.5 格（~3.6 倍身高），前中段主砖行落位顺手的 `R8`（距地 3 格）并新增**平滑垂直跟镜**与**终点像素城堡**；
    - 彻底根除 Windows 轻点方向键 `0.16s` 黏滞计时与 `+30` 瞬时速度注入 Bug，大幅提高地面摩擦与反向急刹系数——轻点微移 ~0.3 格即稳停、行走/疾跑刹停干脆；
    - 普通砖改为 **2 级耐久破砖制（首击裂纹 `+30` → 次击击碎 `+20` 附碎砖粒子，单砖封顶 50 分防刷分）**，已空问号箱不再弹跳加分，顶砖同步震杀上方板栗仔；新增空中连踩递增（`+200/+400/+800/+1000`）与旗杆触碰高度分级（`+200~+1000`）；
    - 一并修复双怪同帧踩踏/高速落地帧误杀、角部滑入与台阶吸附穿墙、同顶双砖中心择优、隔空吃金币、补齐 `P` 暂停、关窗/重开防误跳锁、旗杆穿底座与旗帜悬停、右缘 20 列飘字消失等全部 9 类缺陷。
- **v1.4.0 视觉排版美学、7 套 WCAG 主题与跨终端字体适配**：
  - 🎨 **7 套语义化 WCAG 对比度主题（默认 `Soft Midnight`）**：在保留经典像素滤镜的同时，将 UI 语义色彩与画面滤镜解耦，新增 `Soft Midnight`（护眼深海蓝，新默认）、`Warm Terminal`（暖棕复古）、`Soft Paper`（护眼浅色日间）三套现代主题，并保留 `NES / Matrix / GameBoy / Amber` 四套经典街机主题（老用户已保存主题完整保留）；按 `T` 随时热切，全 7 套均通过 WCAG 对比度门禁；
  - ✒️ **零泄露 SGR 排版引擎与统一圆角 `UiKit`**：`TerminalCanvas` 支持 `Bold / Dim / Italic / Underline` 排版字重并在切回 `▀` 半字符像素时强制 `\033[0m` 零泄露；支持 `Auto / Rounded (╭─╮) / Sharp (┌─┐) / ASCII (+-+)` 本机边框模式；全面焕新 ASCII 方块渐变大标题、卡带大厅、4 组视觉分组设置面板、6 页签榜单、高亮键帽说明书及四款游戏 HUD（重点修复俄罗斯方块左侧提示暗灰与马里奥蓝天白云顶部 HUD 对比度），且**零改动任何游戏物理手感与像素精灵**；
  - 🔤 **跨终端字体体检、行高调优与 WT 独立 Profile**：内置 11 类终端宿主识别与本机中英等宽字体扫描，新增设置内实时「字体与排版体检」面板及 `retro font check` / `retro font setup-wt [--dry-run]`（先时间戳备份、兼容 JSONC 注释、幂等写入锁定 `lineHeight: 1.0` 的独立 `"Retro Arcade"` Profile、绝不改动默认配置） / `retro font guide [wt|vscode|macos|linux|conhost]`；传统 `conhost.exe` 启动期临时优选清晰字体并在退出/Ctrl+C 时 100% 还原。
- **交互式 ASCII 艺术大厅 & 7 大语义/复古主题热切**：
  - 无参数运行 `retro` 进入全屏动态卡带大厅（5 行渐变方块大标题、实时精灵预览、个人战绩面板、内置 6 页签数据中心）；
  - 随时按 `T` 键即时切换 **Soft Midnight / Warm Terminal / Soft Paper / NES TrueColor / Matrix 绿 / GameBoy DMG / 琥珀 CRT** 七套主题，自动落盘持久化。
- **v1.3.0 全量云存档、周/历史排行榜与个人数据中心**：
  - ☁️ **Tier-2 跨设备云存档（私有 `RETRO-XXXX-XXXX` 同步码）**：自动生成匿名身份与可读同步码，支持跨设备认领与双向冲突合并（战绩取 `MAX` 不丢分，昵称/语言/主题/音效/CRT/自定义改键/调优配置按 LWW 时间戳合并）；**每日挑战（`daily_records`）与 `.rghost` 幽灵轨迹保持 100% 纯本地不上云**；
  - 🏆 **方案 A 综合总榜（`0..1000`，四游戏各 25%）+ UTC+8 每周一 00:00 自动周重置**：消除跨游戏分值量纲差（如小恐龙 ~1.5k vs 马里奥 ~16k），同时永久保留历史战绩，并支持按游戏参数组合（`地图 × 速度 × 增速 α`）独立筛选榜单；
  - 📊 **全屏 6 页签排行榜与个人数据中心（大厅按 `[L]`）**：包含 `[1] 总榜`、`[2..5] 四款单游戏榜` 与 `[6] 我的数据`（交互式 `游戏 → 地图尺寸 → 起始速度 × 增速 α` 二维个人最佳矩阵 + CLI 非预设 α 溢出列表）；内置 **30 秒 TTL 缓存 + `[R]` 3 秒强刷防抖**，60 FPS 渲染零阻塞；
  - ✏️ **设置内联账户与云端管理（`[O]` 设置顶部）**：支持 UTF-8 中英文昵称内联编辑、同步码脱敏显示/跨设备恢复、云端 URL 配置与离线模式切换，关闭设置时自动单次合并推送；
  - 📖 **保姆级 Cloudflare 手动部署指南**：详见 [docs/CLOUD_DEPLOY.md](docs/CLOUD_DEPLOY.md)（零服务器成本、含编译期内置默认端点 `RETRO_DEFAULT_CLOUD_URL` 与 D1 控制台 SQL 巡检）。
- **v1.2.0 玩家体验精修 & 速度/地图自定义调优系统**：
  - 🦖 **小恐龙宽容核心判定 & 固定逻辑场地（Small / Medium / Large）**：内缩嘴尖/尾根/脚底与障碍刺尖/翼缘，起跳容错窗口翻倍（~7 帧 → ~15 帧）；新增 **小（`80×44`）/ 中（`120×54`）/ 大（`160×64`）** 三挡居中固定跑道，拖拽放缩终端边框不再改变实际游戏区与障碍密度（窄终端自动安全夹紧提示）；
  - 🍄 **马里奥长跳修复 & 弹性有限回头摄像机**：修复 Windows Terminal / VSCode / ConPTY 下实时按键焦点误判导致的矮跳截断问题并优化可变跳跃曲线（长按顶点跃升 37px）；告别死锁式单向卷轴，新增**回退距离与向前推进距离正相关**的平滑死区双向弹性镜头；
  - 🎚️ **四挡起始速度 + 独立增速系数 $\alpha$（小恐龙 / 贪吃蛇 / 俄罗斯方块）**：支持 `Low / Medium / High / Extra High` 四挡起始速度与 `0.0x`（全程匀速）～ `3.0x` 独立增速斜率倍率 $\alpha$，可在 `[O]` 设置面板实时查看每项参数的**精确效果说明**，也支持 `retro config set-speed / set-accel / set-map` 与启动参数 `--speed / --accel / --map`；**每日同种挑战（Daily）自动锁定标准参数（Medium / 1.0x / Medium 地图）**保障全球公平性。
- **v1.1.0 每日同种挑战 & 轨迹幽灵竞速（零服务器朋友互卷）**：
  - 📅 **公平每日同种挑战（`retro daily <game>` / 大厅按 `D` 切换）**：基于当日日期 `YYYY-MM-DD` 或自定义约战词（`--seed <word>`）生成确定性 FNV-1a 种子——跨终端尺寸完全公平（Tetris 同序 7-Bag、Dino 同节拍障碍、Snake 锁定 `36×18` 竞技盘、Mario 经典 1-1 速通计时）；
  - 👻 **零漂移 15Hz 轨迹幽灵竞速**：Mario & Dino 支持 60 FPS 插值半透明残影同屏赛跑（青色好友/金色 PB 残影），Tetris & Snake 在 HUD 实时展示当前时间点分数配速差（`VS [Name]: +340`）；自由模式默认关闭幽灵，可在 `[O]` 设置中随时开启「自由模式 PB 幽灵」；
  - 📦 **一键导出 `.rghost` 零服务器约战（结算按 `X`）**：内置带 CRC32 完整性校验的 `RGH1` 紧凑二进制格式，默认导出至 `%LOCALAPPDATA%\RetroArcade\ghosts\`（Linux/macOS 为 `~/.local/share/retro/ghosts/`）并**在结算界面与退出终端醒目展示完整文件路径**；朋友运行 `retro <game> --ghost <file.rghost>` 即可自动继承同款种子同屏竞速，支持 `retro ghost info <file.rghost>` 检验战报；
  - ⌨️ **新增热键全可自定义**：大厅每日切换（默认 `D`，作用域隔离不与右移冲突）、游戏内幽灵显隐（默认 `V`）、结算导出幽灵（默认 `X`）全部纳入 `[O]` 设置改键与 `[H]` 动态说明书。
- **v1.0.2 全新极客体验升级**：
  - 🌐 **默认跟随系统的中英文切换（UTF-8 CJK 双列宽安全渲染）**：首次启动自动识别系统语言，支持按 `G`/`F2` 或在设置面板随时无错位热切中英文，并支持 `retro config set-lang <auto|zh|en>`；
  - ⚙️ **统一设置界面与自定义改键（按 `O`/`F1`）**：支持全键盘自定义游戏与系统按键（冲突自动互换、内置保留键防锁死、一键恢复默认），同时集中控制语言、复古主题、8-bit 音效开关与 CRT 扫描线滤镜；
  - 📖 **全局动态按键说明书（按 `H`/`?`）**：大厅与四款游戏内随时唤出（游戏内自动暂停），实时展示玩家当前自定义键位与各游戏进阶技巧；
  - 🎵 **零依赖 8-bit 芯片合成音效 & 画布震屏 / CRT 扫描线**：纯内存数学合成方波/三角波/白噪声 15 种复古音效（Windows 直出 WinMM、POSIX 安全降级，按 `M` 一键静音），配合硬降/消行/踩怪震屏反馈；
  - 🕵️ **全局摸鱼老板键（按 `Tab`）**：一键静音冻结游戏，瞬间切换为逼真滚动的 CMake Release 编译日志，再按一次无缝恢复现场。
- **本地优先持久化 + 可选云端同步**：
  - 内嵌官方 SQLite3 单源文件，开箱即用、零配置断网畅玩；
  - 可选接入 Cloudflare Workers + D1 Serverless 后端，后台独立线程异步上报 + 5.0s 硬超时看门狗 + 离线脏队列补交，永不阻塞 60 FPS 主循环。

---

## 🕹️ 游戏矩阵一览

| 游戏 | CLI 直达命令 | 核心机制与亮点 | 状态 |
| :--- | :--- | :--- | :---: |
| **Google 小恐龙** | `retro dino` | 13×13 暴龙、宽容复合碰撞体、`S` 空中急坠/下蹲、喷火器道具、S/M/L 固定场地与速度同步无缝地面 | ✅ v1.5.1 |
| **经典贪吃蛇** | `retro snake` | 2×2 宝石网格、S/M/L 固定场地锁死画布、平滑等比加速曲线、半余弦减速卡、2 级输入缓冲与金苹果 | ✅ v1.5.1 |
| **俄罗斯方块** | `retro tetris` | 12×20 宽幅容器、7-Bag、SRS 踢墙、按行连续等比加速、0.5s 锁死延迟、时间倒流、Ghost 与 Hold | ✅ v1.5.1 |
| **像素马里奥** | `retro mario` | `8×8` 图块/`8×10` 建模、高摩擦精准微移、2 级破砖防刷分、6s 彩虹无敌星、连踩/旗杆分级与终点城堡 | ✅ v1.5.0 |

---

## 🚀 快速开始

### 方式一：一行命令即装即玩（推荐）

#### Windows（PowerShell）
从 GitHub Releases 自动拉取免依赖单文件 `retro.exe` 至 `%LOCALAPPDATA%\RetroArcade\bin` 并直接启动大厅：
```powershell
irm https://raw.githubusercontent.com/Equinox-HHan/Game_demo/main/play.ps1 | iex
```

若已克隆本仓库，也可在仓库根目录直接执行：
```powershell
.\play.ps1                # 启动 ASCII 艺术大厅
.\play.ps1 mario          # 直接启动像素马里奥
.\play.ps1 -InstallOnly   # 仅安装 retro.exe 到本地 PATH 目录
```

#### Linux / macOS（Bash / zsh）
克隆仓库后执行自举脚本（检测到本机 `g++`/`clang++` 时自动从源码编译安装至 `~/.local/bin/retro`）：
```bash
git clone https://github.com/Equinox-HHan/Game_demo.git
cd Game_demo
chmod +x play.sh && ./play.sh
```

> 也可直接前往 **[GitHub Releases (Latest)](https://github.com/Equinox-HHan/Game_demo/releases/latest)** 下载 Windows 独立可执行文件 `retro-windows-x64.exe`，双击或在终端运行即可。

### 方式二：命令行直达语法

```bash
retro                 # 进入全屏交互式 ASCII 艺术卡带大厅
retro lobby           # 同上，显式进入大厅
retro shop            # 打开全屏交互式复古物资商店（支持 list / buy <game>）
retro dino [--items]  # 直达 Google 小恐龙（--items 开启携带物资）
retro dino --speed high --accel 1.5 --map large  # 自定义挡位/增速倍率/固定地图开局
retro snake --map small --speed high             # 直达经典贪吃蛇（支持 --speed / --accel / --map / --items）
retro tetris          # 直达俄罗斯方块（支持 --speed / --accel / --items）
retro mario           # 直达像素马里奥（支持 --items）
retro config set-speed snake high       # 持久化贪吃蛇起始速度挡位
retro config set-accel dino 0.5         # 持久化小恐龙增速系数 α (0.0=匀速, 1.0=标准)
retro config set-map dino small         # 持久化小恐龙固定地图尺寸 (small|medium|large)
retro config set-map snake large        # 持久化贪吃蛇固定地图尺寸 (small|medium|large)
retro daily dino      # 进入今日同种挑战（自动加载今日 PB 幽灵）
retro daily snake --seed lunch        # 自定义约战词与朋友公平同种开跑
retro mario --ghost ./alice.rghost    # 自动匹配好友 .rghost 种子并同屏追残影
retro ghost info ./alice.rghost       # 校验并查看 .rghost 战报详情与 CRC32
retro demo            # 运行渲染引擎弹球演示
retro rank            # 查看本周方案 A 总榜 + 四游戏周榜（支持 --scope weekly|alltime 与 --map/--speed/--accel 筛选）
retro stats [game]    # 打印生涯/周汇总与二维参数联表个人最佳矩阵 (Map -> Speed x Accel a)
retro account show    # 查看昵称、Public ID 与脱敏同步码（加 --reveal 显示完整码）
retro account link RETRO-XXXX-XXXX  # 跨设备认领云端账户并双向合并存档
retro sync            # 手动双向同步（云端拉取合并 + 偏好推送 + 参数战绩补交）
retro font check      # 终端宿主识别、本机中英等宽字体推荐、中英 2:1 标尺与 ▀ 行高缝隙检测
retro font setup-wt --dry-run  # 预览 Windows Terminal 独立 "Retro Arcade" Profile（lineHeight=1.0）
retro font setup-wt   # 强制时间戳备份后幂等写入独立 WT Profile（不改 defaultProfile）
retro font guide [wt|vscode|macos|linux|conhost]  # 输出各终端可直接复制的字体与行高配置
retro config set-theme <midnight|warm|paper|nes|matrix|gameboy|amber>  # 切换 7 套主题
retro config set-border <auto|rounded|sharp|ascii>  # 切换本机终端边框风格（仅本地生效不上云）
retro config show     # 查看当前数据库路径、账户、主题、边框、调优与云端绑定状态
retro --test-all      # 一键运行全量离线自动化自测套件（v1.0 ~ v1.5.1）
retro --test-cloud <url>  # 对指定本地或线上 Worker 执行全链路 HTTP 联调与方案 A/超时校验
retro --test-render   # 运行 60 FPS 半字符真彩差量渲染基准测试
retro help            # 查看完整命令帮助
```

---

## ⌨️ 按键控制指南

### 大厅按键
| 按键 | 功能 |
| :--- | :--- |
| `W` / `S` 或 `↑` / `↓`、`1`~`4` | 切换 / 快捷选中卡带 |
| `Enter` / `Space` | 启动当前选中的游戏 |
| `B`（可在设置修改） | 打开 **复古物资商店**（购买四游戏专属道具，Game Over 页也可就地补货） |
| `I`（可在设置修改） | 开关 **携带物资模式**（开启后自动退出每日同种挑战，保持排位公平） |
| `D`（可在设置修改） | 切换 **自由模式 / 每日同种挑战（DAILY）** |
| `O` / `F1` | 打开分组系统设置与自定义改键界面（含账户同步、主题/框线/实时字体体检、玩法调优、改键） |
| `H` / `?` | 打开动态双语按键操作说明书 |
| `G` / `F2` | 即时切换中 / 英文界面（默认跟随系统语言） |
| `T` | 实时轮播 7 套语义与复古主题并自动保存 |
| `M` | 开关 8-bit 芯片合成音效（静音状态持久化） |
| `Tab` | 摸鱼老板键（伪装成 CMake 编译日志并冻结游戏与音效） |
| `L` | 打开 / 关闭全屏 6 页签排行榜与个人数据中心（总榜 / 四游戏参数榜 / 我的数据矩阵） |
| `Y` | 触发后台双向云存档同步（未绑定云端时提示本地模式） |
| `Q` / `Esc` | 退出平台并恢复原终端现场 |

### 游戏内按键
| 游戏 | 核心操控（均可在 `[O]` 设置中自定义） | 其他按键 |
| :--- | :--- | :--- |
| **全局通用** | `E` 发动局内主动道具，`B` 结算页开店，`O`/`F1` 设置改键，`H`/`?` 按键说明书（自动暂停），`V` 显隐幽灵，`X` 结算导出 `.rghost`，`G`/`F2` 中英热切，`T` 调色盘，`M` 静音，`Tab` 老板键 | `Q` / `Esc` 退出当前游戏返回大厅 |
| **Dino 小恐龙** | `Space` / `W` / `↑` 干脆定高跳跃，`S` / `↓` 下蹲或空中急坠 | 死亡后 `R` / `Space` / `Enter` 重开 |
| **Snake 贪吃蛇** | `W` `A` `S` `D` 或方向键转向 | `P` / `Space` 暂停/继续，`R` 重开 |
| **Tetris 俄罗斯方块** | `A` / `D` 或 `←` / `→` 平移（支持 DAS/ARR 连移），`W` / `↑` 顺转，`Z` 逆转，`S` / `↓` 软降，`Space` 硬降 | `C` 暂存 Hold，`P` 暂停，`R` / `Enter` 重开 |
| **Mario 马里奥** | `A` / `D` 或 `←` / `→` 移动，`Space` / `W` / `↑` 可变高度跳跃，`Z` / `C` 切换疾跑（HUD 显示 `[RUN]`） | `R` 重开，结算后 `Space` / `R` / `Enter` 再来一局 |

---

## 💾 本地持久化与可选云端排行榜说明

### 默认本地模式（Local-First，零配置即可发布和游玩）
本平台默认以 **纯离线本地优先模式（`LOCAL-ONLY`）** 运行，开箱即用、不依赖任何外部服务器。客户端自动创建并维护单文件 SQLite 数据库：
- **Windows**：`%LOCALAPPDATA%\RetroArcade\local_arcade.db`
- **Linux / macOS**：`~/.local/share/retro/local_arcade.db`

本地数据库完整保存：
- 匿名设备 ID（`retro-<32位十六进制>`）与自定义玩家昵称；
- 四款游戏各自的 **历史最高分（MAX 保护不降级）、累计游玩局数、累计金币数**；
- 7 套主题偏好（`midnight` / `warm` / `paper` / `nes` / `matrix` / `gameboy` / `amber`）与设备本机终端边框/字体配置（`ui_border_style`、`conhost_auto_font`，仅本地存储不上云）；
- 离线待同步发件箱（`sync_queue`）：日后如绑定云端服务，历史本地成绩可一键补交上榜。

### 可选：自建 Cloudflare Workers + D1 全球排行榜与云存档
如果你希望开启方案 A 综合总榜、每周/历史参数榜与跨设备云存档，可零服务器成本部署仓库内已就绪的 `cloud/` 目录。完整保姆级步骤、预期输出、D1 控制台 SQL 巡检与常见报错排查请直接查阅 **[docs/CLOUD_DEPLOY.md](docs/CLOUD_DEPLOY.md)**，核心速览如下：

```bash
cd cloud
npm install
npx wrangler login
# 1. 复制模板配置，创建 Cloudflare D1 数据库，并将输出的 database_id 填入本地 cloud/wrangler.toml（已被 .gitignore 忽略）
cp wrangler.toml.example wrangler.toml
npx wrangler d1 create retro-arcade-db
# 2. 初始化云端 v2 表结构 (accounts / personal_records / weekly_records)
npm run db:init:remote
# 3. 部署 Serverless Worker
npm run deploy
```

部署完成后，支持两种接入方式：
1. **编译期内置默认端点（推荐给朋友一键分发，零配置直连）**：`set RETRO_DEFAULT_CLOUD_URL=https://retro-arcade-cloud.<your-subdomain>.workers.dev && build.bat`；
2. **运行时配置**：在大厅按 `[O]` → `Cloud Endpoint` 内联输入 URL，或运行命令行：
```bash
retro config set-url https://retro-arcade-cloud.<your-subdomain>.workers.dev
retro config set-name YourNickname
retro sync
retro rank
retro account show
```

---

## 🛠️ 本地从源码构建（开发者指南）

### 环境要求
- 支持 **C++17** 的编译器（Windows 推荐 MinGW-w64 / MSYS2 UCRT64 `g++`，Linux/macOS 支持 `g++` 或 `clang++`）
- 可选：CMake >= 3.15

### Windows 极速静态编译（推荐）
```cmd
build.bat
```
编译成功后将在 `build\retro.exe` 与仓库根目录 `retro.exe` 生成静态链接的独立可执行文件（约 3.5MB，无额外运行时 DLL 依赖）。

### CMake 构建（跨平台）
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
构建产物位于 `build/retro.exe`（Linux / macOS 为 `build/retro`）。

### 自动化自测
```bash
./retro --test-all                 # 本地 SQLite + 四款游戏 + 大厅 + 离线云同步全套验证
./retro --test-cloud <worker-url>  # 对指定本地或线上 Worker 执行全链路 HTTP 联调与超时校验
./retro --test-render 60 120 80    # 运行 60 帧 120x80 真彩渲染性能基准
```

---

## 📂 工程目录结构

```text
Game_demo/
├── README.md                   # 项目说明与使用指南
├── GEMINI.md                   # 架构设计蓝图、版本分支规范与迭代排期
├── CMakeLists.txt              # 跨平台 CMake 构建配置
├── build.bat                   # Windows 静态编译一键脚本
├── play.ps1                    # Windows 一键安装与启动脚本
├── play.sh                     # Linux / macOS 一键编译启动脚本
├── cloud/                      # 可选云端 Serverless 后端 (Cloudflare Worker + D1 v2)
│   ├── package.json
│   ├── tsconfig.json
│   ├── wrangler.toml.example   # Worker 与 D1 绑定模板（本地复制为 wrangler.toml，已列入 .gitignore）
│   ├── schema.sql              # D1 v2 建表脚本 (accounts / personal_records / weekly_records)
│   └── src/index.ts            # REST API (健康检查 / 同步码认领 / 档案 LWW / 参数成绩 / 方案 A 总榜与周榜)
├── docs/
│   └── CLOUD_DEPLOY.md         # Cloudflare Workers + D1 保姆级手动部署与运维指南
└── src/
    ├── main.cpp                # CLI 分发、主循环宿主与全量自动化自测套件
    ├── engine/                 # TerminalDriver、TerminalCanvas (SGR)、UiTheme (7套WCAG)、TerminalFont、I18n、GameplayConfig、ShopSystem、GhostReplay
    ├── ui/                     # UiKit、FontCheckOverlay、SettingsOverlay、ShopOverlay、LeaderboardCenter (6页签)、ManualOverlay、BossScreen
    ├── db/                     # 内嵌 sqlite3、CloudTypes、LocalDatabase、CloudSyncWorker (30s 缓存 + 双向同步)
    ├── lobby/                  # AsciiLobby 交互式卡带大厅
    └── games/                  # IGame 接口与 dino / snake / tetris / mario 四款游戏
```

---

## 📄 开源协议

本项目采用 **MIT License** 开源发布，欢迎 Star、Issue 与 Pull Request！
