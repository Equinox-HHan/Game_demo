# Cloudflare Workers + D1 云端排行榜与云存档手动部署指南（v1.3.0）

> 本指南面向 **零运维经验** 的开发者与朋友小圈子，手把手带你免费部署 **Terminal Retro Arcade v1.3.0** 的云端后端（Cloudflare Workers + Cloudflare D1 Serverless SQLite），支持：
> - **Tier-2 跨设备全量云存档**（昵称、生涯/周战绩、稀疏参数联表矩阵、语言/主题/音效/CRT/自定义改键与调优配置，通过私有 `RETRO-XXXX-XXXX` 同步码认领合并）；
> - **方案 A 综合总榜（`0..1000`，四游戏各占 25% 权重）** 与 **四款单游戏参数榜**；
> - **UTC+8 每周一 00:00 自动周重置赛季**（零定时任务，永久保留历史战绩）；
> - **每日挑战与 `.rghost` 幽灵轨迹保持 100% 本地**，不占用云端存储。

---

## 0. 免费额度与前置准备

### Cloudflare 免费套餐（Free Plan）是否够用？
完全足够朋友小圈子与中小型开源 Demo 长期零成本运行：
- **Cloudflare Workers**：每天 **100,000 次免费请求**；
- **Cloudflare D1（Serverless SQLite）**：**5 GB 免费存储**，每天 **500 万次行读取**、**10 万次行写入**；
- 客户端内置 **30 秒排行榜内存缓存 + 3 秒手动强刷防抖 + 仅在局后/关闭设置时推送**，普通玩家每天仅消耗数十次读写，免服务器、免域名备案、自带全球 HTTPS。

### 本机环境要求
1. 一个免费的 [Cloudflare 账号](https://dash.cloudflare.com/sign-up)（无需绑卡即可使用 Free Plan）；
2. **Node.js >= 18**（推荐 Node 20/22/24 LTS，可通过 `node -v` 确认）；
3. 已克隆本仓库到本地（确保 `cloud/` 目录存在 `package.json`、`wrangler.toml`、`schema.sql`、`src/index.ts`）。

---

## 1. 安装依赖并登录 Cloudflare

打开 PowerShell / CMD / Bash，进入仓库的 `cloud/` 目录并安装依赖：

```bash
cd cloud
npm install
```

登录你的 Cloudflare 账号（会弹出浏览器授权页，点击 **Allow** 即可）：

```bash
npx wrangler login
```

**预期输出示例：**
```text
 ⛅️ wrangler 3.107.0
-------------------------------------------------------
Attempting to login via OAuth...
Opening a link in your default browser: https://dash.cloudflare.com/oauth2/auth?...
Successfully logged in.
```

> 可通过 `npx wrangler whoami` 验证当前登录账号与 Account ID。

---

## 2. 创建 Cloudflare D1 数据库并配置 `wrangler.toml`

在 `cloud/` 目录下执行建库命令：

```bash
npx wrangler d1 create retro-arcade-db
```

**预期输出示例：**
```text
✅ Successfully created DB 'retro-arcade-db' in region APAC
Created your new D1 database.

[[d1_databases]]
binding = "DB"
database_name = "retro-arcade-db"
database_id = "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"
```

复制控制台输出的真实 `database_id`（形如 `a1b2c3d4-5678-90ab-cdef-1234567890ab`）。由于 `cloud/wrangler.toml` 已被 `.gitignore` 忽略以防泄露个人 `database_id`，请先从模板复制生成本地配置：

```bash
# PowerShell / Bash 均可
cp wrangler.toml.example wrangler.toml
```

再打开 `cloud/wrangler.toml`，替换其中的占位符 `REPLACE_WITH_YOUR_D1_DATABASE_ID`：

```toml
name = "retro-arcade-cloud"
main = "src/index.ts"
compatibility_date = "2025-01-01"

[[d1_databases]]
binding = "DB"
database_name = "retro-arcade-db"
database_id = "替换为你刚获得的真实 database_id"

[vars]
# 留空 = 公开自由游玩（朋友零门槛直连）；
# 若希望仅限持有口令的圈子写入，建议使用第 4 节的 wrangler secret put API_KEY
API_KEY = ""
```

> ✅ **安全提示**：`cloud/wrangler.toml` 已列入 `.gitignore`，仓库仅追踪模板文件 `cloud/wrangler.toml.example`，因此你填入的真实 `database_id` 不会进入 Git 提交历史。

---

## 3. 初始化远端 D1 v2 数据表结构

执行仓库内已配置好的初始化脚本，将 `cloud/schema.sql` 应用到远端 D1 数据库：

```bash
npm run db:init:remote
```

（等价于 `npx wrangler d1 execute retro-arcade-db --remote --file=./schema.sql`）

**预期输出示例：**
```text
🌀 Executing on remote database retro-arcade-db (xxxxxxxx-...):
🌀 To execute on your local development database, remove the --remote flag from your wrangler command.
🚣 Executed 6 commands in 0.42ms
```

### 核验数据表是否创建成功
执行下方 SQL 检查已创建的表：

```bash
npx wrangler d1 execute retro-arcade-db --remote --command="SELECT name FROM sqlite_master WHERE type='table' ORDER BY name;"
```

**预期结果**应包含以下 3 张核心业务表：
- `accounts`（玩家账户、`public_id`、私有 `sync_code`、Tier-2 偏好快照 `profile_json` 与 LWW 时间戳）
- `personal_records`（永久生涯稀疏参数联表：`account_id × game_id × map_size × speed_tier × accel_bps`）
- `weekly_records`（UTC+8 每周一 00:00 自动分桶的赛季周榜表）

---

## 4. （可选）配置私有俱乐部写入密钥 `API_KEY`

默认情况下 `API_KEY = ""`，所有持有你 Worker URL 的玩家都可以直接同步成绩与上榜（私有 `sync_code` 已保护账户不被他人篡改）。

如果你希望**仅限内部好友群**写入数据，可设置一个共享口令：

```bash
# 推荐：使用 Cloudflare Secret 加密存储（不会写入明文 wrangler.toml）
npx wrangler secret put API_KEY
```

按提示输入你的自定义口令（例如 `retro-club-2026`）并回车。配置后，写接口（`POST /api/account/link`、`POST /api/profile`、`POST /api/score`）将要求请求头携带 `X-Retro-Key`。

客户端配置口令的方式：
```bash
retro config set-key retro-club-2026
# 或设置环境变量 RETRO_CLOUD_API_KEY
```

---

## 5. 部署 Cloudflare Worker 上线

在 `cloud/` 目录下先做一次类型检查（可选但推荐），然后执行部署：

```bash
npm run typecheck
npm run deploy
```

**首次使用 Cloudflare Workers 的额外交互提示（仅第一次部署出现）：**
如果你的 Cloudflare 账号此前从未部署过 Workers，上传后会出现注册免费子域名的交互提示：
```text
▲ [WARNING] You need to register a workers.dev subdomain before publishing to workers.dev

✔ Would you like to register a workers.dev subdomain now? ... yes
? What would you like your workers.dev subdomain to be? It will be accessible at https://<subdomain>.workers.dev »
```
操作方式：
1. 选择 `yes` 回车；
2. 输入一个全局唯一的**小写英文 / 数字 / 连字符**子域名（例如 `yourname-arcade`）并回车（若提示已被占用则换一个名称）；
3. 确认后即完成发布。*(注：若终端顶部出现黄字 `Wrangler ... out-of-date` 版本提醒，属于常规提示，不影响部署，可忽略。)*

**部署成功预期输出示例：**
```text
Total Upload: 42.90 KiB / gzip: 8.31 KiB
Your worker has access to the following bindings:
- D1 Databases:
  - DB: retro-arcade-db (xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx)
Uploaded retro-arcade-cloud (1.42 sec)
Deployed retro-arcade-cloud triggers (0.58 sec)
  https://retro-arcade-cloud.<你的子域名>.workers.dev
Current Version ID: ...
```

记下控制台输出的专属 HTTPS 域名：
`https://retro-arcade-cloud.<你的子域名>.workers.dev`

---

## 6. 端到端健康与全链路接口验收

### 6.1 检查 `/api/health`
在终端中运行（将 URL 替换为你自己的域名）：

**Bash / macOS / Linux / Git Bash：**
```bash
curl -sS https://retro-arcade-cloud.<你的子域名>.workers.dev/api/health
```

**Windows PowerShell：**
```powershell
Invoke-RestMethod -Uri "https://retro-arcade-cloud.<你的子域名>.workers.dev/api/health" | ConvertTo-Json -Depth 4
```

**预期 JSON 响应示例：**
```json
{
  "ok": true,
  "service": "retro-arcade-cloud",
  "version": "1.3.0",
  "week_id": "2026-W51",
  "seconds_until_reset": 215400,
  "server_time": 1797567000,
  "endpoints": [
    "GET /api/health",
    "POST /api/account/link",
    "POST /api/profile",
    "POST /api/score",
    "GET /api/leaderboard/overall?scope=weekly|alltime",
    "GET /api/leaderboard/game?game=dino&scope=weekly|alltime",
    "GET /api/leaderboard?game=dino"
  ]
}
```

### 6.2 用客户端内置自测做全链路联调（强烈推荐）
回到仓库根目录，运行内置云端测试（会验证健康检查、成绩上传、方案 A 总榜归一化、参数分桶隔离、跨设备 `sync_code` 认领与 404 防护、LWW 偏好合并、30 秒 TTL 缓存与 3 秒冷却）：

```powershell
.\retro.exe --test-cloud https://retro-arcade-cloud.<你的子域名>.workers.dev
```

> 💡 注意：直接对线上正式环境跑 `--test-cloud` 会在 D1 中写入 3 条测试记录（`CloudTester` / `Alpha` / `Beta`）。验收通过后可参考第 8 节的清理 SQL 一键删除测试数据，保持正式榜单干净！

---

## 7. 客户端接入云端的两种方式

### 方式 A：编译期内置默认端点（推荐用于打包发给朋友，零配置即开即玩）

你可以在编译时通过环境变量 `RETRO_DEFAULT_CLOUD_URL` 把你的 Worker URL 烘焙进 `retro.exe` / `retro` 二进制中。朋友拿到程序后**无需输入任何配置命令**即可自动连上你的排行榜与云存档，且随时可在 `[O]` 设置里输入 `offline` 切回纯本地模式！

#### Windows（CMD / `build.bat`）
```cmd
set RETRO_DEFAULT_CLOUD_URL=https://retro-arcade-cloud.<你的子域名>.workers.dev
build.bat
```

#### Windows（PowerShell）
```powershell
$env:RETRO_DEFAULT_CLOUD_URL = "https://retro-arcade-cloud.<你的子域名>.workers.dev"
cmd /c build.bat
```

#### 跨平台 CMake
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DRETRO_DEFAULT_CLOUD_URL="https://retro-arcade-cloud.<你的子域名>.workers.dev"
cmake --build build --config Release
```

#### Linux / macOS（`play.sh`）
```bash
RETRO_DEFAULT_CLOUD_URL="https://retro-arcade-cloud.<你的子域名>.workers.dev" ./play.sh
```

> 端点解析优先级：`RETRO_CLOUD_URL` 环境变量 → 本地 SQLite `cloud_endpoint`（设为 `offline` 强制关闭） → 编译期 `RETRO_DEFAULT_CLOUD_URL` → 纯本地离线模式。

### 方式 B：运行时配置（适用于已编译好的通用发行版）

#### 1. 终端大厅内图形化配置（最简单）
1. 启动 `retro`，按 **`[O]`** 打开系统设置；
2. 选中 **`Cloud Endpoint`（云端服务器地址）**，按回车直接粘贴你的 Worker URL，回车保存；
3. 选中 **`Player Nickname`（玩家昵称）**，回车输入中英文昵称并保存；
4. 选中 **`Sync Cloud Archive Now`（立即双向同步）** 回车，或直接按 `Esc` 关闭设置（自动合并推送一次）；
5. 回到大厅按 **`[L]`** 即可打开 6 页签全屏排行榜与个人数据中心！

#### 2. CLI 命令行配置与跨设备恢复存档
```powershell
# 绑定云端地址与昵称
.\retro.exe config set-url https://retro-arcade-cloud.<你的子域名>.workers.dev
.\retro.exe config set-name 你的昵称

# 查看本机账户信息（默认隐藏同步码中间段，加 --reveal 显示完整码供备份）
.\retro.exe account show
.\retro.exe account show --reveal

# 手动双向同步（拉取合并 + 推送偏好 + 补交所有历史参数战绩）
.\retro.exe sync

# 查看本周总榜 / 指定游戏与参数榜 / 个人数据矩阵
.\retro.exe rank
.\retro.exe rank dino --scope alltime
.\retro.exe rank dino --map small --speed high --accel 2.0
.\retro.exe stats

# 在另一台电脑上通过同步码认领账户并合并云端存档（不会覆盖更高的本地成绩）
.\retro.exe account link RETRO-XXXX-XXXX
```

---

## 8. 开发者数据巡检与日常运维（Cloudflare D1 Studio）

登录 [Cloudflare Dashboard](https://dash.cloudflare.com/) → 左侧菜单 **Storage & Databases → D1 SQL Database** → 点击 **`retro-arcade-db`** → 切换到 **Console** 标签页，即可免写后台直接执行标准 SQL：

### 常用巡检 SQL
```sql
-- 1. 查看活跃玩家列表（脱敏，绝不查询 sync_code）
SELECT public_id, nickname, profile_updated_at, created_at, last_active_at
FROM accounts
ORDER BY last_active_at DESC
LIMIT 30;

-- 2. 查看当前周榜（将 '2026-W51' 替换为 /api/health 返回的 week_id）
SELECT w.game_id, a.public_id, a.nickname, w.high_score, w.play_count, w.best_cleared
FROM weekly_records w
JOIN accounts a ON a.account_id = w.account_id
WHERE w.week_id = '2026-W51'
  AND ((w.game_id IN ('dino', 'snake') AND w.map_size IN ('medium', 'default')) OR (w.game_id IN ('tetris', 'mario') AND w.map_size = 'default'))
  AND w.speed_tier = 'medium' AND w.accel_bps = 100
ORDER BY w.game_id, w.high_score DESC;

-- 3. 查看某款游戏所有自定义参数桶的热度分布
SELECT game_id, map_size, speed_tier, accel_bps, COUNT(*) AS players, MAX(high_score) AS top_score
FROM personal_records
GROUP BY game_id, map_size, speed_tier, accel_bps
ORDER BY players DESC, top_score DESC;

-- 4. 清理 --test-cloud 联调产生的测试账号与成绩
DELETE FROM weekly_records  WHERE account_id IN (SELECT account_id FROM accounts WHERE nickname IN ('CloudTester', 'Alpha', 'Beta'));
DELETE FROM personal_records WHERE account_id IN (SELECT account_id FROM accounts WHERE nickname IN ('CloudTester', 'Alpha', 'Beta'));
DELETE FROM accounts WHERE nickname IN ('CloudTester', 'Alpha', 'Beta');
```

也可以在本地命令行直接用 Wrangler 查询远端数据库：
```bash
npx wrangler d1 execute retro-arcade-db --remote --command="SELECT COUNT(*) AS accounts FROM accounts;"
```

---

## 9. 国内直连优化与常见报错排查

### （可选）绑定自定义域名提升国内访问稳定性
Cloudflare 默认的 `*.workers.dev` 域名在部分国内运营商网络下可能波动或被阻断。如果你有一个闲置域名（托管在 Cloudflare DNS）：
1. 打开 Cloudflare Dashboard → **Workers & Pages** → 点击 **`retro-arcade-cloud`**；
2. 进入 **Settings → Domains & Routes → Add → Custom Domain**；
3. 绑定如 `arcade-api.yourdomain.com`，等待 1 分钟 SSL 证书自动签发后，即可用该自定义域名替代 `*.workers.dev`。

### 常见报错排查表

| 现象 / 报错信息 | 常见原因 | 解决方案 |
| :--- | :--- | :--- |
| `wrangler login` 浏览器授权后终端无响应 | 本地代理或防火墙拦截 `127.0.0.1:8976` OAuth 回调 | 临时关闭系统代理对 `localhost` 的转发，或在 Cloudflare Dashboard 生成 API Token 并设置 `CLOUDFLARE_API_TOKEN` 环境变量 |
| `Error: Couldn't find a D1 DB with the name or binding ...` | `cloud/wrangler.toml` 中的 `database_id` 仍是占位符 | 执行 `npx wrangler d1 list` 复制真实 UUID 填入 `cloud/wrangler.toml` |
| `D1_ERROR: no such table: accounts` | 创建 D1 后忘记初始化远端表结构 | 在 `cloud/` 执行 `npm run db:init:remote`（注意必须带 `--remote`） |
| 客户端返回 `http_401` / `unauthorized` | 服务端设置了 `API_KEY` 但客户端未配置 | 客户端执行 `retro config set-key <口令>`（或取消服务端密钥 `npx wrangler secret delete API_KEY`） |
| `sync_code_not_found`（404） | 输入的 `RETRO-XXXX-XXXX` 同步码拼写错误，或源设备从未成功连网同步过 | 先在源设备执行一次 `retro sync` 确保账户已上云，再核对同步码（不含 `0/O/1/I`） |
| `TLS alert: 'HandshakeFailure'`（刚首次部署完立刻请求） | 新注册的 `*.workers.dev` 子域名边缘 SSL 证书正在全球签发同步 | 等待 **1～2 分钟** 后重试 `/api/health` 即可恢复正常 |
| `request_timeout` / `tls_handshake_failed` / `cannot_connect` | `*.workers.dev` 当前网络不通或系统代理阻断 | 确认浏览器能否打开 `<url>/api/health`；国内建议按第 9 节绑定自定义域名；客户端 5.0s 硬超时会安全降级为本地模式，绝不卡死游戏 |
| 本地想不连 Cloudflare 先离线开发 Worker | — | 在 `cloud/` 下执行 `npm run db:init:local && npm run dev`，客户端指向 `http://127.0.0.1:8787` 即可全功能本地开发 |
