#include "engine/I18n.h"
#include "db/LocalDatabase.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#if defined(_WIN32) || defined(_WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace retro {

namespace {

struct BilingualEntry {
    const char* en;
    const char* zh;
};

constexpr BilingualEntry kTextTable[static_cast<size_t>(TextId::Count)] = {
    // 通用状态与选项
    {"ON", "开启"},
    {"OFF", "关闭"},
    {"AUTO", "自动"},
    {"English", "英文"},
    {"Chinese", "中文"},
    {"AUTO (System)", "自动 (跟随系统)"},
    {"English (EN)", "英文 (EN)"},
    {"Chinese (ZH)", "简体中文 (ZH)"},

    // 大厅核心文案
    {":: TERMINAL 60FPS TRUECOLOR 4-IN-1 CARTRIDGE SYSTEM ::", ":: 终端原生 60FPS 真彩四合一复古街机系统 ::"},
    {" GAME CARTRIDGES [1-4] ", " 游戏卡带列表 [1-4] "},
    {" LIVE PREVIEW // ", " 实时预览 // "},
    {"PRESS [ENTER] OR [SPACE] TO PLAY", "按 [ENTER] 或 [SPACE] 投币开玩"},
    {"=== RETRO ARCADE HALL OF FAME (LOCAL PROFILE) ===", "=== 复古街机名人堂 (本地战绩总览) ==="},
    {"CLI Global Top 10: 'retro rank'  |  Press [L] or [ESC] to close", "命令行查全球榜: retro rank  |  按 [L] 或 [ESC] 关闭"},
    {"LOCAL-ONLY MODE: Run 'retro config set-url <url>' to bind cloud", "当前为本地离线模式: 运行 retro config set-url <url> 绑定云端"},
    {"CLOUD SYNC TRIGGERED -> ", "已触发后台云同步 -> "},
    {"THEME SWITCHED -> ", "主题滤镜已切换 -> "},
    {"LANGUAGE -> ", "界面语言已切换 -> "},
    {"AUDIO SFX: MUTED", "8-bit 音效: 已静音"},
    {"AUDIO SFX: ON", "8-bit 音效: 已开启"},
    {"CRT SCANLINES: ON", "CRT 扫描线: 已开启"},
    {"CRT SCANLINES: OFF", "CRT 扫描线: 已关闭"},

    // 四款游戏名称与副标题
    {"GOOGLE DINO RUNNER", "谷歌小恐龙跑酷"},
    {"Endless Desert Hurdles & Day/Night Cycle", "无尽沙漠越障 · 昼夜交替与飞翼翼龙"},
    {"CLASSIC RETRO SNAKE", "经典复古贪吃蛇"},
    {"2x2 Gem Grid, Input Queue & Golden Apples", "2x2 宝石网格 · 双级连按队列与金苹果"},
    {"RETRO ARCADE TETRIS", "街机俄罗斯方块"},
    {"12x20 Wide Well, SRS Kicks, Ghost & Hold", "12x20 宽幅容器 · SRS 踢墙 · 虚影与暂存"},
    {"PIXEL MARIO 1-1", "像素马里奥 1-1"},
    {"AABB Physics, ?-Blocks, Goombas & Flagpole", "精准跳跃物理 · 顶砖踩怪与旗杆通关"},

    // 通用弹窗与状态
    {"GAME PAUSED", "游戏已暂停"},
    {"G A M E   O V E R", "游 戏 结 束"},
    {"* NEW HIGH SCORE *", "* 刷新历史最高纪录 *"},
    {"* STAGE CLEAR! *", "* 恭喜通关！ *"},
    {"[R] RESTART  |  [Q] QUIT", "[R] 重新开始  |  [Q] 返回退出"},

    // 设置界面
    {"=== SETTINGS & KEY BINDINGS ===", "=== 系统设置与自定义按键 ==="},
    {"[ PREFERENCES ]", "[ 偏好设置 ]"},
    {"[ CUSTOM KEY BINDINGS ] (Enter: Rebind)", "[ 自定义按键 ] (回车开始改键)"},
    {"Language", "界面语言"},
    {"Color Theme", "色彩主题"},
    {"8-Bit Sound SFX", "8-bit 复古音效"},
    {"CRT Scanlines", "CRT 扫描线效果"},
    {"Free-Mode PB Ghost", "自由模式 PB 幽灵"},
    {"Dino: Start Speed", "小恐龙: 起始速度挡位"},
    {"Dino: Accel Factor (a)", "小恐龙: 增速系数 α"},
    {"Dino: Arena Map Size", "小恐龙: 固定地图尺寸"},
    {"Snake: Start Speed", "贪吃蛇: 起始速度挡位"},
    {"Snake: Accel Factor (a)", "贪吃蛇: 增速系数 α"},
    {"Snake: Arena Map Size", "贪吃蛇: 固定地图尺寸"},
    {"Tetris: Start Speed", "俄罗斯方块: 起始速度挡位"},
    {"Tetris: Accel Factor (a)", "俄罗斯方块: 增速系数 α"},
    {"Reset Speed & Map Tuning to Defaults", "恢复默认速度与地图参数"},
    {"SPEED & MAP TUNING RESTORED (MEDIUM / 1.0x)", "速度挡位、增速系数 α 与地图尺寸已恢复默认"},
    {"Reset Key Bindings to Defaults", "一键恢复默认按键"},
    {"PRESS NEW KEY... (ESC TO CANCEL)", "请按下新按键... (按 ESC 取消)"},
    {"RESERVED KEY (ESC/ENTER/ARROWS CANNOT BE REBOUND)", "系统保留键 (ESC/回车/方向箭头不可占用)"},
    {"CONFLICT SWAPPED -> ", "检测到按键冲突，已自动互换 -> "},
    {"BOUND -> ", "按键已更新 -> "},
    {"ALL KEY BINDINGS RESTORED TO DEFAULTS", "全部按键已恢复默认设置"},
    {"[UP/DOWN] Move  [LEFT/RIGHT/ENTER] Change  [ESC] Close", "[上下] 选择  [左右/回车] 修改  [ESC] 保存关闭"},

    // v1.1.0 每日同种挑战与幽灵竞速
    {"FREE PLAY", "自由模式"},
    {"DAILY CHALLENGE", "每日同种挑战"},
    {"DAILY CHALLENGE MODE ENABLED -> ", "已切换至每日同种挑战 -> "},
    {"SWITCHED TO FREE PLAY MODE", "已切回自由畅玩模式"},
    {"FREE-MODE PB GHOST: ON", "自由模式 PB 幽灵: 已开启"},
    {"FREE-MODE PB GHOST: OFF", "自由模式 PB 幽灵: 已关闭"},
    {"GHOST SAVED: ", "幽灵已导出至: "},
    {"GHOST EXPORT FAILED", "幽灵导出失败"},

    // 按键说明书
    {"=== CONTROLS & KEY MANUAL ===", "=== 按键操作说明书 ==="},
    {"[ GLOBAL SHORTCUTS ]", "[ 全局通用快捷键 ]"},
    {"[ ACTIVE CONTROLS ]", "[ 当前操作键位 ]"},
    {"[ PRO TIPS ]", "[ 进阶操作技巧 ]"},
    {"[UP/DOWN] Scroll  |  [O] Settings  |  [H / ESC] Close", "[上下] 翻页  |  [O] 改键设置  |  [H / ESC] 关闭"},

    // v1.3.0 账户与云端设置
    {"[ ACCOUNT & CLOUD ]", "[ 账户与云端存档 ]"},
    {"Player Nickname", "玩家昵称"},
    {"Cloud Sync Code", "云同步码 (Sync Code)"},
    {"Cloud Endpoint", "云端服务器地址"},
    {"Sync Cloud Archive Now", "立即双向同步云存档"},
    {"[TYPE] Edit  [BKSP] Del  [CTRL+U] Clear  [ENTER] Save  [ESC] Cancel", "[输入] 编辑  [退格] 删除  [Ctrl+U] 清空  [回车] 保存  [ESC] 取消"},
    {"NICKNAME SAVED -> ", "玩家昵称已保存 -> "},
    {"LINKING ACCOUNT & MERGING CLOUD ARCHIVE...", "正在校验同步码并合并云端存档..."},
    {"ACCOUNT LINKED & ARCHIVE MERGED -> ", "已认领云端账户并合并存档 -> "},
    {"INVALID SYNC CODE (FORMAT: RETRO-XXXX-XXXX)", "同步码格式无效 (需为 RETRO-XXXX-XXXX)"},
    {"SYNC CODE NOT FOUND ON CLOUD SERVER", "云端未找到该同步码，已保留原本地账户"},
    {"CLOUD ENDPOINT UPDATED", "云端服务器地址已更新"},
    {"SWITCHED TO LOCAL-ONLY OFFLINE MODE", "已切换至纯本地离线模式"},
    {"INVALID URL (USE http://, https:// OR offline)", "地址无效 (请输入 http(s):// 或 offline)"},
    {"BIDIRECTIONAL CLOUD SYNC TRIGGERED", "已触发后台双向云端同步"},

    // v1.3.0 全屏排行榜与个人数据中心
    {"RETRO ARCADE LEADERBOARD & DATA CENTER", "复古街机排行榜与个人数据中心"},
    {"OVERALL", "总榜"},
    {"DINO", "小恐龙"},
    {"SNAKE", "贪吃蛇"},
    {"TETRIS", "方块"},
    {"MARIO", "马里奥"},
    {"MY DATA", "我的数据"},
    {"WEEKLY", "本周榜"},
    {"ALL-TIME", "历史总榜"},
    {"STD RANKED", "标准排位"},
    {"CUSTOM", "自定义参数"},
    {"Cloud not configured. Press [O] in Lobby to bind URL or view [6] MY DATA.", "未绑定云端地址。请在大厅按 [O] 配置云端，或按 [6] 查看本地个人矩阵。"},
    {"Fetching latest cloud leaderboard...", "正在后台拉取最新云端榜单..."},
    {"No scores recorded in this bucket yet. Play a round to claim #1!", "该参数组合暂无成绩，快开一局抢占榜首！"},
    {"Refresh cooldown (3s) - please wait", "刷新冷却中 (3秒防抖)，请稍后再试"},
    {"Refreshing leaderboard from cloud...", "正在向云端强制刷新榜单..."},
    {"[1-6/L/R] Tab  [W] Weekly/All  [R] Refresh  [ESC/L] Close", "[1-6/左右] 切页  [W] 周/历史榜  [R] 强刷  [ESC/L] 关闭"},
    {"[1-6] Tab  [Up/Down] Game  [M] Map  [</>] Cols  [ESC/L] Close", "[1-6] 切页  [上下] 选游戏  [M] 换地图  [左右] 滚列  [ESC/L] 关闭"},

    // v1.4.0 统一视觉排版、分组设置与字体体检
    {"DISPLAY & TYPOGRAPHY", "外观与排版"},
    {"GAMEPLAY TUNING", "玩法调优"},
    {"Border Style", "边框字符风格"},
    {"Font & Terminal Check", "字体与终端体检"},
    {"BORDER STYLE -> ", "边框风格已切换 -> "},
    {"FONT & TERMINAL DIAGNOSTIC", "字体与终端体检"},
    {"[B] Cycle Border  [ESC / ENTER] Back", "[B] 切换边框风格  [ESC / 回车] 返回"},

    // v1.5.0 复古物资商店与四合一主动道具
    {"RETRO SUPPLY SHOP", "复古物资商店"},
    {"WALLET", "钱包金币"},
    {"SUPPLIES: ON", "携带物资: 开"},
    {"SUPPLIES: OFF", "携带物资: 关"},
    {"BUY", "可购"},
    {"LOW COINS", "余额不足"},
    {"MAX 99", "已满 99"},
    {"Free play only. Using an item marks run as Assisted (unranked; coins still go to wallet).", "仅自由模式可用。局内发动后标为道具局（不计入排位榜，赚取金币照常入钱包）。"},
    {"Trigger Key", "发动按键"},
    {"[UP/DOWN] Select  [ENTER/SPACE] Buy  [I] Equip  [ESC/B] Close", "[上下] 选择  [回车/空格] 购买  [I] 开关携带  [ESC/B] 关闭"},
    {"PURCHASED -> ", "购买成功 -> "},
    {"INSUFFICIENT COINS", "金币余额不足"},
    {"INVENTORY FULL (EXCEEDS MAX 99)", "库存将超 99 上限，未扣金币"},
    {"EQUIP SUPPLIES: ON (FREE PLAY)", "携带物资已开启（仅自由模式生效）"},
    {"EQUIP SUPPLIES: OFF (PURE RANKED)", "携带物资已关闭（纯技巧排位模式）"},
    {"SUPPLIES ON", "携带物资"},
    {"SUPPLIES EQUIPPED (FREE PLAY)", "已开启携带物资模式（自由畅玩）"},
    {"SUPPLIES OFF (PURE RANKED MODE)", "已关闭携带物资（纯技巧排位模式）"},
    {"SUPPLIES ON -> DAILY MODE OFF", "已切换携带物资（每日挑战已关闭）"},
    {"DAILY MODE ON -> SUPPLIES OFF", "已开启每日挑战（携带物资已关闭）"},
    {"ASSISTED RUN", "道具局"},
    {"Unranked (Assisted) - Coins added to wallet", "道具局不计入排位榜，本局金币已入钱包"},
    {"[B] SHOP", "[B] 补货"}
};

} // namespace

I18n& I18n::Instance() {
    static I18n instance;
    return instance;
}

I18n::I18n() {
    ResolveLanguage();
}

Language I18n::DetectSystemLanguage() const {
#if defined(_WIN32) || defined(_WIN64)
    LANGID lang_id = GetUserDefaultUILanguage();
    WORD primary = PRIMARYLANGID(lang_id);
    if (primary == LANG_CHINESE) {
        return Language::Zh;
    }
    return Language::En;
#else
    const char* env_vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (const char* name : env_vars) {
        const char* val = std::getenv(name);
        if (val && val[0] != '\0') {
            std::string s(val);
            std::transform(s.begin(), s.end(), s.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (s.rfind("zh", 0) == 0) {
                return Language::Zh;
            }
            if (s != "c" && s != "posix") {
                return Language::En;
            }
        }
    }
    return Language::En;
#endif
}

void I18n::ResolveLanguage() {
    if (preference_ == LangPreference::Zh) {
        resolved_lang_ = Language::Zh;
    } else if (preference_ == LangPreference::En) {
        resolved_lang_ = Language::En;
    } else {
        resolved_lang_ = DetectSystemLanguage();
    }
}

void I18n::LoadFromDatabase() {
    LocalDatabase& db = LocalDatabase::Instance();
    if (db.IsOpen()) {
        std::string saved = db.GetConfig("lang", "auto");
        preference_ = PreferenceFromString(saved);
    } else {
        preference_ = LangPreference::Auto;
    }
    ResolveLanguage();
}

void I18n::SetPreference(LangPreference pref, bool persist) {
    preference_ = pref;
    ResolveLanguage();
    if (persist && LocalDatabase::Instance().IsOpen()) {
        LocalDatabase::Instance().SetConfig("lang", PreferenceToString(preference_));
    }
}

void I18n::ToggleLanguage(bool persist) {
    if (resolved_lang_ == Language::Zh) {
        SetPreference(LangPreference::En, persist);
    } else {
        SetPreference(LangPreference::Zh, persist);
    }
}

void I18n::CyclePreference(bool persist) {
    if (preference_ == LangPreference::Auto) {
        SetPreference(LangPreference::Zh, persist);
    } else if (preference_ == LangPreference::Zh) {
        SetPreference(LangPreference::En, persist);
    } else {
        SetPreference(LangPreference::Auto, persist);
    }
}

const char* I18n::Tr(TextId id) const {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(TextId::Count)) {
        return "";
    }
    return (resolved_lang_ == Language::Zh) ? kTextTable[idx].zh : kTextTable[idx].en;
}

std::string I18n::PreferenceToString(LangPreference pref) {
    switch (pref) {
        case LangPreference::En: return "en";
        case LangPreference::Zh: return "zh";
        case LangPreference::Auto:
        default: return "auto";
    }
}

LangPreference I18n::PreferenceFromString(const std::string& raw) {
    std::string lower = raw;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower == "zh" || lower == "cn" || lower == "zh-cn" || lower == "chinese") {
        return LangPreference::Zh;
    }
    if (lower == "en" || lower == "en-us" || lower == "english") {
        return LangPreference::En;
    }
    return LangPreference::Auto;
}

std::string I18n::GetPreferenceDisplayName() const {
    if (preference_ == LangPreference::Auto) {
        std::string resolved = (resolved_lang_ == Language::Zh) ? "ZH" : "EN";
        return std::string(Tr(TextId::LangPrefAuto)) + " [" + resolved + "]";
    }
    if (preference_ == LangPreference::Zh) {
        return Tr(TextId::LangPrefZh);
    }
    return Tr(TextId::LangPrefEn);
}

std::string I18n::GetPreferenceAsciiName() const {
    if (preference_ == LangPreference::Auto) {
        return (resolved_lang_ == Language::Zh) ? "Auto [ZH]" : "Auto [EN]";
    }
    if (preference_ == LangPreference::Zh) {
        return "Chinese (ZH)";
    }
    return "English (EN)";
}

} // namespace retro
