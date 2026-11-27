# 🎮 Terminal Retro Arcade (极客复古终端游戏平台)

> **纯终端原生 60 FPS 真彩渲染 · 经典四合一复古矩阵 · 本地优先全链路免运维数据库 · 一行命令秒级自举拉起**

[![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-blue?style=flat-square)](https://github.com)
[![Render Engine](https://img.shields.io/badge/Render-ANSI%20Half--Block%20TrueColor-brightgreen?style=flat-square)](https://github.com)
[![Database](https://img.shields.io/badge/Database-SQLite%20(Local)%20%2B%20Cloudflare%20D1%20(Cloud)-orange?style=flat-square)](https://github.com)
[![License](https://img.shields.io/badge/License-MIT-green?style=flat-square)](LICENSE)

---

## 📖 项目简介

**Terminal Retro Arcade** 是一款运行在命令行终端（PowerShell、CMD、Windows Terminal、Bash、zsh）内部的极客复古综合游戏平台。它彻底抛弃了重量级游戏引擎与复杂的图形运行库依赖，直接在字符终端里通过 **ANSI 半字符高密像素技术（Half-Block Engine）** 实现了 **120×80 像素、24位真彩（TrueColor）、稳定 60 FPS 零频闪** 的流畅街机体验。

平台集成了 **4 款经典游戏**，支持通过命令行直达玩法，搭载了“本地优先 + 云端 Serverless”的零成本全链路数据库，无需开发者维护服务器即可享受全球排行榜对决。

---

## ✨ 核心特性

- **100% 终端原生（Terminal-Native）**：无任何 GUI 窗口弹窗，原生嵌入终端，支持 SSH 远程串流游玩，梦回 Unix/BBS 黄金极客时代。
- **半字符真彩高密像素（Half-Block Engine）**：利用 UTF-8 字符 `▀` 纵向一分为二的特性，配合 ANSI 前景/背景着色，单字符位呈现双倍纵向像素，差量缓冲（Delta Buffering）彻底消灭终端全屏刷新闪烁。
- **四合一复古游戏矩阵**：
  1. 🦖 **Google 经典小恐龙（Dino Runner）**：16×16 高密暴龙、多盒复合碰撞体、可变跳跃曲线、低空翼龙俯冲下蹲、昼夜星月与扬尘粒子。
  2. 🐍 **经典贪吃蛇（Snake）**：2×2 高密自适应宝石网格、2 级输入缓冲队列防丢键、同帧防反向锁与限时倒计时金苹果。
  3. 🧱 **经典俄罗斯方块（Tetris）**：12×20 街机宽幅网格、7-Bag 发牌、完整 SRS 踢墙、0.5s 触底锁死延迟、Ghost 虚影、Hold 暂存与 4 行 `TETRIS!` 爆奖。
  4. 🍄 **像素马里奥（Mario Platformer）**：160×14 World 1-1 关卡、分离轴 AABB + 土狼时间 + 台阶圆滑吸附、问号砖顶金币、板栗仔踩扁反弹与旗杆滑落通关。
- **全链路免运维数据库（Local-First DB Architecture）**：
  - **本地端**：静态内嵌官方单源文件 SQLite，自动于 `%LOCALAPPDATA%` 生成单文件数据库，断网 100% 畅玩。
  - **云端**：接入 Cloudflare D1（分布式 Serverless SQLite）+ Cloudflare Workers，全球 HTTPS API 节点，开发者零服务器支出。
  - **异步无感同步**：游戏主循环（60 FPS）与网络线程物理隔离，2.0 秒硬超时看门狗 + 离线脏数据持久化队列，永不卡顿。
- **交互式 ASCII 艺术大厅与全局调色盘热切**：
  - 无参数键入 `retro` 进入全屏动态卡带选单大厅（实时精灵预览 + 战绩面板 + 内置排行榜覆盖层）；
  - 随时按 `T` 键即时轮播 4 大复古主题（**NES TrueColor / Matrix 绿 / GameBoy DMG / 琥珀 CRT**），大厅与四款游戏全链路实时生效并自动持久化。
- **极简命令直达（CLI Dispatcher）**：终端键入 `retro [dino|snake|tetris|mario|rank|sync|config]` 秒级进入。
- **一行命令即装即玩（One-Line Bootstrap）**：静态编译零运行时 DLL 依赖，可执行文件仅约 2.5MB（压缩后约 1MB），无需安装环境与运行库。

---

## 🕹️ 游戏矩阵一览

| 游戏名称 | CLI 快速直达 | 核心机制与手感亮点 | 状态 |
| :--- | :--- | :--- | :---: |
| **Google 小恐龙** | `retro dino` | 16×16 暴龙、多盒复合碰撞体、`S` 键俯冲下蹲、昼夜星月与扬尘粒子 | ✅ 已上线 |
| **经典贪吃蛇** | `retro snake` | 2×2 宝石自适应网格、2 级输入缓冲防反向自毙、倒计时金苹果 | ✅ 已上线 |
| **俄罗斯方块** | `retro tetris` | 12×20 宽幅容器、7-Bag、完整 SRS 踢墙、0.5s 锁死延迟、Ghost/Hold | ✅ 已上线 |
| **像素马里奥** | `retro mario` | 160×14 关卡、60FPS 键态直采、土狼时间/台阶吸附、顶砖/踩怪/旗杆通关 | ✅ 已上线 |

---

## 🚀 快速开始

### 1. 玩家模式：一行命令秒级拉起（无需配置编译环境）

#### Windows 用户（PowerShell 一行流）
```powershell
irm https://raw.githubusercontent.com/yourname/retro-arcade/main/play.ps1 | iex
```

#### Linux / macOS 用户（Bash 一行流）
```bash
curl -fsSL https://raw.githubusercontent.com/yourname/retro-arcade/main/play.sh | bash
```

### 2. 命令行直达语法

游戏拉起或安装后，可以直接在终端使用别名：

```bash
retro                 # 进入全屏交互式 ASCII 艺术卡带大厅
retro dino            # 直达 Google 小恐龙
retro snake           # 直达经典贪吃蛇
retro tetris          # 直达俄罗斯方块
retro mario           # 直达像素马里奥
retro rank [game]     # 打印本地最高分与云端全服 Top 10 榜单
retro sync            # 手动触发离线分数的云端强制对齐补交
retro config show     # 查看/配置云端 Worker URL、玩家昵称与默认主题
retro --test-all      # 一键运行 DB + 四合一游戏 + 大厅 + 云端同步全量自测
retro help            # 查看按键与参数帮助
```

---

## ⌨️ 全局键位控制指南

| 操作 | 对应按键 | 说明 |
| :--- | :--- | :--- |
| **移动 / 方向** | `W` `A` `S` `D` 或 方向键 `↑` `↓` `←` `→` | 控制角色移动、贪吃蛇转向、俄罗斯方块平移/软降 |
| **主要动作 (Action A)** | `空格键 (Space)` 或 `K` | 小恐龙跳跃、方块旋转、马里奥起跳 |
| **次要动作 (Action B)** | `S` 或 `J` | 小恐龙俯冲下蹲、俄罗斯方块硬降（瞬间触底） |
| **调色盘即时切换** | `T` | 在大厅按 `T` 轮播复古色彩方案（NES 原色 / Matrix 绿 / GameBoy / 琥珀单色） |
| **暂停 / 返回** | `P` 或 `Esc` | 暂停游戏 / 从当前游戏退回 ASCII 大厅 |
| **重新开始** | `R` | 死亡或通关后一键快速重开 |

---

## 🛠️ 开发者指南 (Local Development)

本项目采用模块化工程设计，客户端核心采用 C/C++ 静态编译，辅助工具链（关卡字符可视化、资产打包工具、测试脚本）支持通过 Python 3.13 与 `uv` 高效管理。

### 环境依赖

- **C/C++ 构建**：支持 C++17 的编译器（GCC / MinGW、Clang 或 MSVC）与 CMake (>= 3.15)
- **辅助脚本与工具管理**：[uv](https://github.com/astral-sh/uv) (现代高性能 Python 包管理器)

### 1. 检出仓库与初始化 Python 辅助工具环境

```bash
# 克隆仓库
git clone https://github.com/yourname/retro-arcade.git
cd retro-arcade

# 使用 uv 同步并初始化虚拟环境
uv sync
```

### 2. 本地构建客户端二进制

#### Windows 平台（推荐使用 CMake 或一键构建批处理）
```cmd
# 方式 1：执行根目录一键脚本
build.bat

# 方式 2：标准 CMake 构建
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

构建成功后，在 `build/bin/` 目录下将生成单一轻量的可执行文件 `retro.exe`（或 `retro`）。

### 3. 云端 Serverless 排行榜部署（开发者运维）

云端依托 Cloudflare D1，开发者无需租用主机：

```bash
cd cloud
# 1. 创建 Cloudflare D1 数据库
npx wrangler d1 create retro-arcade-db

# 2. 执行数据库表结构迁移
npx wrangler d1 execute retro-arcade-db --file=./schema.sql

# 3. 部署 Serverless Worker
npx wrangler deploy
```

---

## 📂 项目工程结构

```text
game_demo/
├── ANTIGRAVITY.md              # 核心架构蓝图与保姆级逐日细化排期
├── README.md                   # 本文档
├── CMakeLists.txt              # CMake 静态编译工程配置
├── build.bat                   # Windows 极速一键本地编译批处理
├── play.ps1                    # 面向 Windows 用户的一键自举拉起脚本
├── play.sh                     # 面向 Linux/macOS 用户的一键自举拉起脚本
├── pyproject.toml              # 基于 uv 的辅助工具链项目配置
├── .python-version             # Python 运行版本约束 (>= 3.13)
├── cloud/                      # 云端 Serverless 部署目录 (Cloudflare Worker)
│   ├── wrangler.toml           # Cloudflare Worker & D1 配置文件
│   ├── schema.sql              # 云端 D1 数据库初始化建表脚本
│   └── src/
│       └── index.ts            # Worker REST API (上报成绩 / 全球 Top 10 排行榜)
└── src/
    ├── main.cpp                # 命令行 CLI 参数分发与主循环入口
    ├── engine/
    │   ├── TerminalDriver.h/.cpp   # ANSI 虚拟终端配置、Raw Input 跨平台非阻塞输入
    │   ├── TerminalCanvas.h/.cpp   # 半字符 (▀) 真彩像素双缓冲差量渲染引擎
    │   └── Color.h                 # 复古调色盘色彩定义 (GameBoy, Amber, Matrix 等)
    ├── db/
    │   ├── sqlite3.h / sqlite3.c   # 官方 SQLite 单源文件（静态编译内嵌）
    │   ├── LocalDatabase.h/.cpp    # 本地 SQLite 操作封装（自动建表、增删改查）
    │   └── CloudSyncWorker.h/.cpp  # 后台非阻塞异步网络同步线程
    ├── lobby/
    │   └── AsciiLobby.h/.cpp       # 终端 ASCII 艺术大厅
    └── games/
        ├── IGame.h                 # 小游戏统一抽象生命周期接口
        ├── dino/                   # Google 小恐龙 (DinoRunner)
        ├── snake/                  # 经典贪吃蛇 (SnakeGame)
        ├── tetris/                 # 经典俄罗斯方块 (TetrisGame)
        └── mario/                  # 像素马里奥 (MarioGame)
```

---

## 🗺️ 架构路线与详细设计

完整的系统设计原理、数学物理公式、AABB 碰撞检测模型、差量渲染防闪烁算法、双端 SQLite 数据流转以及 7 天冲刺敏捷甘特图，请详细参阅：
👉 **[ANTIGRAVITY.md](ANTIGRAVITY.md)**

---

## 🤝 参与贡献

欢迎提交 Issue 与 Pull Request！
无论是为像素马里奥贡献新的 ASCII 关卡、优化俄罗斯方块踢墙算法，还是增加新的复古调色盘主题，你的每一行代码都将让这个终端街机平台更加生动！

---

## 📄 开源许可证

本项目基于 [MIT License](LICENSE) 开源发布。保留极客初心，尽情畅玩！
