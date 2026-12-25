#pragma once

#include <string>

namespace retro {

enum class Language {
    En = 0,
    Zh = 1
};

enum class LangPreference {
    Auto = 0,
    En = 1,
    Zh = 2
};

enum class TextId {
    // 通用状态与选项
    On = 0,
    Off,
    Auto,
    LangNameEn,
    LangNameZh,
    LangPrefAuto,
    LangPrefEn,
    LangPrefZh,

    // 大厅核心文案
    LobbySubtitle,
    LobbyCartridgesHeader,
    LobbyPreviewPrefix,
    LobbyInsertCoin,
    LobbyLeaderboardTitle,
    LobbyLeaderboardCloseTip,
    LobbyToastLocalOnly,
    LobbyToastSyncTriggered,
    LobbyToastThemeSwitched,
    LobbyToastLangSwitched,
    LobbyToastAudioMuted,
    LobbyToastAudioUnmuted,
    LobbyToastScanlinesOn,
    LobbyToastScanlinesOff,

    // 四款游戏名称与副标题
    GameDinoTitle,
    GameDinoSub,
    GameSnakeTitle,
    GameSnakeSub,
    GameTetrisTitle,
    GameTetrisSub,
    GameMarioTitle,
    GameMarioSub,

    // 通用弹窗与状态
    Paused,
    GameOver,
    NewRecord,
    StageClear,
    PressRestartOrQuit,

    // 设置界面
    SettingsTitle,
    SettingsSectionPrefs,
    SettingsSectionKeys,
    SettingsLanguage,
    SettingsTheme,
    SettingsAudio,
    SettingsScanlines,
    SettingsFreeModeGhost,
    SettingsDinoSpeed,
    SettingsDinoAccel,
    SettingsDinoMapSize,
    SettingsSnakeSpeed,
    SettingsSnakeAccel,
    SettingsSnakeMapSize,
    SettingsTetrisSpeed,
    SettingsTetrisAccel,
    SettingsResetTuning,
    SettingsTuningRestored,
    SettingsResetDefaults,
    SettingsPressNewKey,
    SettingsReservedKey,
    SettingsKeySwapped,
    SettingsKeyUpdated,
    SettingsDefaultsRestored,
    SettingsFooterHint,

    // v1.1.0 每日同种挑战与幽灵竞速
    LobbyModeFree,
    LobbyModeDaily,
    LobbyToastDailyOn,
    LobbyToastDailyOff,
    LobbyToastFreeGhostOn,
    LobbyToastFreeGhostOff,
    GhostExportSaved,
    GhostExportFailed,

    // 按键说明书
    ManualTitle,
    ManualSectionGlobal,
    ManualSectionControls,
    ManualSectionTips,
    ManualFooterHint,

    // v1.3.0 账户与云端设置
    SettingsSectionAccount,
    SettingsNickname,
    SettingsSyncCode,
    SettingsCloudEndpoint,
    SettingsSyncNow,
    SettingsEditFooterHint,
    SettingsNicknameSaved,
    SettingsSyncCodeLinking,
    SettingsSyncCodeLinked,
    SettingsSyncCodeInvalid,
    SettingsSyncCodeNotFound,
    SettingsEndpointSaved,
    SettingsEndpointOffline,
    SettingsEndpointInvalid,
    SettingsSyncTriggered,

    // v1.3.0 全屏排行榜与个人数据中心
    LbTitle,
    LbTabOverall,
    LbTabDino,
    LbTabSnake,
    LbTabTetris,
    LbTabMario,
    LbTabMyData,
    LbScopeWeekly,
    LbScopeAllTime,
    LbStandardBadge,
    LbCustomBadge,
    LbOfflineHint,
    LbSyncingHint,
    LbEmptyHint,
    LbRefreshCooldown,
    LbRefreshing,
    LbFooterBoard,
    LbFooterMyData,

    // v1.4.0 统一视觉排版、分组设置与字体体检
    SettingsSectionDisplay,
    SettingsSectionTuning,
    SettingsBorderStyle,
    SettingsFontCheck,
    SettingsBorderSwitched,
    FontCheckTitle,
    FontCheckFooter,

    // v1.5.0 复古物资商店与四合一主动道具
    ShopTitle,
    ShopWalletLabel,
    ShopSuppliesOn,
    ShopSuppliesOff,
    ShopStatusReady,
    ShopStatusNoCoins,
    ShopStatusMaxed,
    ShopDetailFairRule,
    ShopTriggerKeyLabel,
    ShopFooterHint,
    ShopToastBought,
    ShopToastInsufficient,
    ShopToastMaxed,
    ShopToastSuppliesOn,
    ShopToastSuppliesOff,
    LobbyModeSupplies,
    LobbyToastSuppliesOn,
    LobbyToastSuppliesOff,
    LobbyToastSuppliesDisabledDaily,
    LobbyToastDailyDisabledSupplies,
    AssistedRunBadge,
    AssistedRunNotice,
    PressShopRestockHint,

    // 计数哨兵
    Count
};

class I18n {
public:
    static I18n& Instance();

    // 探测操作系统当前语言（中文系统返回 Zh，其余返回 En）
    Language DetectSystemLanguage() const;

    // 从 LocalDatabase 加载持久化偏好（默认 "auto" 跟随系统）
    void LoadFromDatabase();

    void SetPreference(LangPreference pref, bool persist = true);
    LangPreference GetPreference() const { return preference_; }
    Language GetLanguage() const { return resolved_lang_; }
    bool IsZh() const { return resolved_lang_ == Language::Zh; }

    // 快捷切换中英文（显式在 En 与 Zh 间切换并持久化）
    void ToggleLanguage(bool persist = true);

    // 轮播偏好（Auto -> Zh -> En -> Auto，供设置界面使用）
    void CyclePreference(bool persist = true);

    // 查表翻译与双语便捷选择
    const char* Tr(TextId id) const;
    const char* Pick(const char* en, const char* zh) const {
        return (resolved_lang_ == Language::Zh) ? zh : en;
    }

    static std::string PreferenceToString(LangPreference pref);
    static LangPreference PreferenceFromString(const std::string& raw);
    std::string GetPreferenceDisplayName() const;
    std::string GetPreferenceAsciiName() const;

private:
    I18n();
    void ResolveLanguage();

    LangPreference preference_ = LangPreference::Auto;
    Language resolved_lang_ = Language::En;
};

inline const char* Tr(TextId id) {
    return I18n::Instance().Tr(id);
}

inline const char* TrPick(const char* en, const char* zh) {
    return I18n::Instance().Pick(en, zh);
}

} // namespace retro
