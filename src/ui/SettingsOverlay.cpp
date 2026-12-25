#include "ui/SettingsOverlay.h"
#include "db/CloudSyncWorker.h"
#include "db/LocalDatabase.h"
#include "engine/GameplayConfig.h"
#include "engine/I18n.h"
#include "engine/RetroAudio.h"
#include "engine/UiTheme.h"
#include "ui/UiKit.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace retro {

namespace {

constexpr size_t kMaxNicknameEditBytes = 24;
constexpr size_t kMaxSyncCodeEditBytes = 20;
constexpr size_t kMaxEndpointEditBytes = 160;

// UTF-8 safe tail truncation so the blinking edit cursor always stays visible on narrow terminals
std::string TailUtf8ByCols(const std::string& s, int max_cols) {
    if (max_cols <= 0) return "";
    if (DisplayWidthUtf8(s) <= max_cols) return s;
    if (max_cols <= 3) return TruncateUtf8Cols(s, max_cols);

    std::vector<size_t> starts;
    for (size_t i = 0; i < s.size();) {
        starts.push_back(i);
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = 1;
        if ((c & 0x80u) == 0x00u) len = 1;
        else if ((c & 0xE0u) == 0xC0u) len = 2;
        else if ((c & 0xF0u) == 0xE0u) len = 3;
        else if ((c & 0xF8u) == 0xF0u) len = 4;
        i += std::min(len, s.size() - i);
    }
    int budget = max_cols - 3; // reserve "..."
    for (size_t idx = 0; idx < starts.size(); ++idx) {
        std::string tail = s.substr(starts[idx]);
        if (DisplayWidthUtf8(tail) <= budget) {
            return "..." + tail;
        }
    }
    return "...";
}

struct DisplaySlot {
    bool is_header = false;
    int row_idx = -1;
    std::string header_label;
};

constexpr uint8_t kAllTunableGamesMask = 0x07u;

uint8_t GameTuningBit(const std::string& game_id) {
    if (game_id == "dino") return 0x01u;
    if (game_id == "snake") return 0x02u;
    if (game_id == "tetris") return 0x04u;
    return 0x00u;
}

} // namespace

void SettingsOverlay::RefreshCachedDisplay() {
    LocalDatabase& db = LocalDatabase::Instance();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    if (db.IsOpen()) {
        cached_nickname_ = db.GetNickname();
        cached_sync_code_ = db.GetSyncCode();
        cached_pending_sync_ = std::max(db.GetPendingParamSyncCount(), db.GetPendingSyncCount());
    } else {
        cached_nickname_ = "RetroGeek";
        cached_sync_code_ = "RETRO-****-****";
        cached_pending_sync_ = 0;
    }
    cached_endpoint_ = cloud.GetEndpoint();
    cached_is_default_ep_ = cloud.IsUsingDefaultEndpoint();
    cached_is_offline_ep_ = cloud.IsForcedOffline();
    cached_is_configured_ = cloud.IsConfigured();
}

int SettingsOverlay::GetTotalRows() const {
    return kPrefRowCount + static_cast<int>(ActionId::Count) + 1; // +1 for Reset Key Bindings
}

void SettingsOverlay::Open(const std::string& context_game_id, bool run_tuning_locked) {
    open_ = true;
    capturing_key_ = false;
    edit_target_ = EditTarget::None;
    edit_buffer_.clear();
    font_check_.Close();
    tuning_changed_ = false;
    tuning_changed_mask_ = 0;
    context_game_id_ = context_game_id;
    run_tuning_locked_ = run_tuning_locked;
    profile_changed_ = false;
    profile_pushed_on_close_ = false;
    account_changed_ = false;
    reveal_sync_code_ = false;
    cursor_blink_timer_ = 0.0f;
    cache_refresh_timer_ = 0.0f;
    // Drain any stale account link completion from a previous closed session
    LinkAccountResult stale_res;
    CloudSyncWorker::Instance().ConsumeAccountLinkResult(stale_res);
    free_mode_ghost_ = LocalDatabase::Instance().IsFreeModeGhostEnabled();
    RefreshCachedDisplay();
    status_msg_.clear();
    status_timer_ = 0.0f;
}

void SettingsOverlay::Close() {
    bool was_open = open_;
    open_ = false;
    capturing_key_ = false;
    font_check_.Close();
    if (edit_target_ != EditTarget::None) {
        edit_target_ = EditTarget::None;
        edit_buffer_.clear();
        TerminalDriver::Instance().FlushInputBuffer();
    }

    // Batched profile push: send at most ONE async profile update when closing Settings
    if (was_open && profile_changed_) {
        profile_changed_ = false;
        LocalDatabase& db = LocalDatabase::Instance();
        if (db.IsOpen()) {
            db.MarkProfileDirty();
        }
        CloudSyncWorker::Instance().NotifyProfileUpdated();
        profile_pushed_on_close_ = true;
    }
}

bool SettingsOverlay::ConsumeTuningChanged() {
    bool changed = tuning_changed_;
    tuning_changed_ = false;
    tuning_changed_mask_ = 0;
    return changed;
}

bool SettingsOverlay::ConsumeTuningChangedForGame(const std::string& game_id) {
    uint8_t bit = GameTuningBit(game_id);
    if (bit == 0) return false;
    bool changed = (tuning_changed_mask_ & bit) != 0;
    tuning_changed_mask_ = static_cast<uint8_t>(tuning_changed_mask_ & ~bit);
    if (tuning_changed_mask_ == 0) {
        tuning_changed_ = false;
    }
    return changed;
}

bool SettingsOverlay::ConsumeProfilePushedOnClose() {
    bool pushed = profile_pushed_on_close_;
    profile_pushed_on_close_ = false;
    return pushed;
}

bool SettingsOverlay::ConsumeAccountChanged() {
    bool changed = account_changed_;
    account_changed_ = false;
    return changed;
}

void SettingsOverlay::SelectRow(int row) {
    int total = GetTotalRows();
    selected_row_ = std::clamp(row, 0, total - 1);
}

void SettingsOverlay::SetStatus(const std::string& msg, Pixel color, float duration) {
    status_msg_ = msg;
    status_color_ = color;
    status_timer_ = duration;
}

void SettingsOverlay::PopLastUtf8Char(std::string& s) {
    if (s.empty()) return;
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0u) == 0x80u) {
        s.pop_back();
    }
    if (!s.empty()) {
        s.pop_back();
    }
}

void SettingsOverlay::BeginTextEdit(EditTarget target, const std::string& initial_value) {
    edit_target_ = target;
    edit_buffer_ = initial_value;
    cursor_blink_timer_ = 0.0f;
    TerminalDriver::Instance().FlushInputBuffer();
    RetroAudio::Instance().Play(SfxId::MenuMove);
    status_msg_.clear();
    status_timer_ = 0.0f;
}

void SettingsOverlay::CancelTextEdit() {
    edit_target_ = EditTarget::None;
    edit_buffer_.clear();
    TerminalDriver::Instance().FlushInputBuffer();
    RetroAudio::Instance().Play(SfxId::MenuMove);
}

void SettingsOverlay::CommitTextEdit() {
    EditTarget target = edit_target_;
    std::string raw = edit_buffer_;
    edit_target_ = EditTarget::None;
    edit_buffer_.clear();
    TerminalDriver::Instance().FlushInputBuffer();

    LocalDatabase& db = LocalDatabase::Instance();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();
    RetroAudio& audio = RetroAudio::Instance();

    if (target == EditTarget::Nickname) {
        std::string clean = SanitizeNicknameUtf8(raw);
        if (db.IsOpen()) {
            db.SetNickname(clean);
        }
        profile_changed_ = true;
        account_changed_ = true;
        RefreshCachedDisplay();
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::SettingsNicknameSaved)) + clean, colors::RetroGreen, 3.0f);
        return;
    }

    if (target == EditTarget::SyncCode) {
        std::string code = NormalizeSyncCode(raw);
        if (code.empty()) {
            return;
        }
        if (!IsValidSyncCode(code)) {
            audio.Play(SfxId::BrickBump);
            SetStatus(Tr(TextId::SettingsSyncCodeInvalid), colors::ClassicRed, 3.5f);
            return;
        }
        if (!cloud.IsConfigured()) {
            audio.Play(SfxId::BrickBump);
            SetStatus(Tr(TextId::LobbyToastLocalOnly), colors::AmberYellow, 3.5f);
            return;
        }
        audio.Play(SfxId::MenuSelect);
        SetStatus(Tr(TextId::SettingsSyncCodeLinking), colors::CyberCyan, 6.0f);
        cloud.RequestAccountLink(code);
        return;
    }

    if (target == EditTarget::CloudEndpoint) {
        size_t start = 0;
        while (start < raw.size() && std::isspace(static_cast<unsigned char>(raw[start]))) start++;
        size_t end = raw.size();
        while (end > start && std::isspace(static_cast<unsigned char>(raw[end - 1]))) end--;
        std::string trimmed = raw.substr(start, end - start);
        std::string lower = ToLowerAsciiTrimmed(trimmed);

        bool has_default = (CloudSyncWorker::kDefaultCloudEndpoint &&
                            CloudSyncWorker::kDefaultCloudEndpoint[0] != '\0');

        if (lower == "offline" || lower == "off" || lower == "none" || trimmed.empty()) {
            cloud.SetEndpoint((trimmed.empty() && !has_default) ? "" : "offline");
            account_changed_ = true;
            RefreshCachedDisplay();
            audio.Play(SfxId::MenuSelect);
            SetStatus(Tr(TextId::SettingsEndpointOffline), colors::AmberYellow, 3.0f);
            return;
        }
        if (lower == "default" || lower == "official") {
            cloud.SetEndpoint("");
            account_changed_ = true;
            RefreshCachedDisplay();
            if (cloud.IsConfigured()) {
                cloud.RequestPullArchive();
            }
            audio.Play(SfxId::MenuSelect);
            SetStatus(Tr(TextId::SettingsEndpointSaved), colors::RetroGreen, 3.0f);
            return;
        }
        if (IsValidCloudUrl(trimmed)) {
            cloud.SetEndpoint(trimmed);
            account_changed_ = true;
            RefreshCachedDisplay();
            cloud.RequestPullArchive();
            audio.Play(SfxId::MenuSelect);
            SetStatus(Tr(TextId::SettingsEndpointSaved), colors::RetroGreen, 3.0f);
            return;
        }
        audio.Play(SfxId::BrickBump);
        SetStatus(Tr(TextId::SettingsEndpointInvalid), colors::ClassicRed, 3.5f);
    }
}

bool SettingsOverlay::HandleTextEvent(const TextInputEvent& ev, TerminalCanvas& /*canvas*/) {
    if (!open_ || edit_target_ == EditTarget::None || ev.type == TextEventType::None) {
        return false;
    }

    if (ev.type == TextEventType::Escape) {
        CancelTextEdit();
        return true;
    }
    if (ev.type == TextEventType::Enter) {
        CommitTextEdit();
        return true;
    }
    if (ev.type == TextEventType::Backspace) {
        PopLastUtf8Char(edit_buffer_);
        cursor_blink_timer_ = 0.0f;
        return true;
    }
    if (ev.type == TextEventType::DeleteAll) {
        edit_buffer_.clear();
        cursor_blink_timer_ = 0.0f;
        return true;
    }
    if (ev.type == TextEventType::Char && !ev.utf8.empty()) {
        size_t max_bytes = kMaxNicknameEditBytes;
        if (edit_target_ == EditTarget::SyncCode) max_bytes = kMaxSyncCodeEditBytes;
        else if (edit_target_ == EditTarget::CloudEndpoint) max_bytes = kMaxEndpointEditBytes;

        std::string filtered;
        filtered.reserve(ev.utf8.size());
        for (unsigned char c : ev.utf8) {
            if (c < 0x20 || c == 0x7F) continue;
            if (edit_target_ == EditTarget::Nickname && (c == '<' || c == '>' || c == '"')) continue;
            if (edit_target_ == EditTarget::SyncCode) {
                char uc = static_cast<char>(std::toupper(c));
                if ((uc >= 'A' && uc <= 'Z') || (uc >= '0' && uc <= '9') || uc == '-') {
                    filtered.push_back(uc);
                }
                continue;
            }
            if (edit_target_ == EditTarget::CloudEndpoint && c > 0x7E) continue;
            filtered.push_back(static_cast<char>(c));
        }

        if (!filtered.empty() && edit_buffer_.size() + filtered.size() <= max_bytes) {
            edit_buffer_ += filtered;
            cursor_blink_timer_ = 0.0f;
        }
        return true;
    }
    return true;
}

std::string SettingsOverlay::GetCurrentRowHint() const {
    const GameplayConfig& gc = GameplayConfig::Instance();
    bool zh = I18n::Instance().IsZh();
    switch (selected_row_) {
        case RowNickname:
            return zh ? "回车直接输入昵称（支持中英文，≤24字节）；关闭设置时自动批量同步至云端"
                      : "Press Enter to edit nickname (ASCII/UTF-8, <=24B); synced when closing Settings";
        case RowSyncCode:
            return zh ? "左右键显示/隐藏完整同步码；回车输入已有同步码跨设备认领合并云存档"
                      : "Left/Right: reveal or mask Sync Code; Enter: link another device's Sync Code";
        case RowCloudEndpoint:
            return zh ? "回车配置 Cloudflare Worker 地址 (https://...)，输入 offline 切回纯本地模式"
                      : "Enter Worker URL (https://...), or type 'offline' for Local-Only mode";
        case RowSyncNow:
            return zh ? "立即执行后台双向同步（拉取云端存档合并 + 补交所有待同步战绩与配置）"
                      : "Trigger immediate non-blocking pull+merge and push pending scores & profile";
        case RowTheme:
            return zh ? "7 套语义配色：Soft Midnight / Warm / Paper 浅色 + 4 套经典复古主题"
                      : "7 semantic themes: Soft Midnight / Warm / Soft Paper light + 4 retro classics";
        case RowBorderStyle:
            return zh ? "圆角/直角/纯 ASCII 框线（仅本机生效不上云）；若终端乱码请切换为 ASCII"
                      : "Rounded/Sharp/ASCII frames (local-only); switch to ASCII if box-drawing garbles";
        case RowFontCheck:
            return zh ? "回车打开实时字体与对齐体检窗：中英 2:1 标尺、半字符缝隙条与 [B] 切框线"
                      : "Open live Font & Alignment Check: CJK 2:1 ruler, half-block seam & [B] border preview";
        case RowFreeGhost:
            return zh ? "自由模式是否显示个人最佳轨迹幽灵（每日同种挑战默认开启，纯本地不上云）"
                      : "Show personal-best trajectory ghost in Free Play (local-only, never synced)";
        case RowDinoSpeed:    return GameplayConfig::DescribeSpeedTierEffect("dino", gc.GetSpeedConfig("dino").tier);
        case RowDinoAccel:    return GameplayConfig::DescribeAccelAlphaEffect("dino", gc.GetSpeedConfig("dino").accel_alpha);
        case RowDinoMapSize:  return GameplayConfig::DescribeDinoMapSizeEffect(gc.GetDinoMapSize());
        case RowSnakeSpeed:   return GameplayConfig::DescribeSpeedTierEffect("snake", gc.GetSpeedConfig("snake").tier);
        case RowSnakeAccel:   return GameplayConfig::DescribeAccelAlphaEffect("snake", gc.GetSpeedConfig("snake").accel_alpha);
        case RowSnakeMapSize: return GameplayConfig::DescribeSnakeMapSizeEffect(gc.GetSnakeMapSize());
        case RowTetrisSpeed:  return GameplayConfig::DescribeSpeedTierEffect("tetris", gc.GetSpeedConfig("tetris").tier);
        case RowTetrisAccel:  return GameplayConfig::DescribeAccelAlphaEffect("tetris", gc.GetSpeedConfig("tetris").accel_alpha);
        case RowResetTuning:
            return zh ? "将三款游戏的起始速度、增速系数 α 与小恐龙/贪吃蛇地图尺寸全部还原为默认 (中速 / 1.0x)"
                      : "Reset speed tiers, accel factor a & Dino/Snake arena sizes to Medium / 1.0x";
        default: {
            int action_idx = selected_row_ - kPrefRowCount;
            if (action_idx == static_cast<int>(ActionId::UseItem)) {
                return zh ? "自由模式开启携带物资后，局内按此键发动该游戏专属主动道具（触发后标为道具局）"
                          : "Activate active supply item in Free Play when Equip is ON (marks run Assisted)";
            }
            if (action_idx == static_cast<int>(ActionId::OpenShop)) {
                return zh ? "在大厅或 Game Over 结算页打开复古物资商店补货（局内暂停严禁开店）"
                          : "Open Retro Supply Shop in Lobby or on Game Over (disabled during Pause)";
            }
            if (action_idx == static_cast<int>(ActionId::ToggleItemMode)) {
                return zh ? "大厅快捷开关携带物资模式（开启后自动关闭每日同种挑战，保持排位公平）"
                          : "Toggle Equip Supplies in Lobby (auto-disables Daily Challenge for fairness)";
            }
            return "";
        }
    }
}

void SettingsOverlay::ActivateCurrentRow(TerminalCanvas& canvas, int dir) {
    I18n& i18n = I18n::Instance();
    RetroAudio& audio = RetroAudio::Instance();
    KeyBindings& kb = KeyBindings::Instance();
    GameplayConfig& gc = GameplayConfig::Instance();
    LocalDatabase& db = LocalDatabase::Instance();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();

    if (selected_row_ == RowNickname) {
        BeginTextEdit(EditTarget::Nickname, db.IsOpen() ? db.GetNickname() : "RetroGeek");
        return;
    }

    if (selected_row_ == RowSyncCode) {
        BeginTextEdit(EditTarget::SyncCode, "");
        return;
    }

    if (selected_row_ == RowCloudEndpoint) {
        BeginTextEdit(EditTarget::CloudEndpoint, cloud.GetEndpoint());
        return;
    }

    if (selected_row_ == RowSyncNow) {
        if (!cloud.IsConfigured()) {
            audio.Play(SfxId::BrickBump);
            SetStatus(Tr(TextId::LobbyToastLocalOnly), colors::AmberYellow, 3.0f);
            return;
        }
        bool should_push_profile = false;
        if (db.IsOpen()) {
            if (profile_changed_) {
                db.MarkProfileDirty();
                profile_changed_ = false;
            }
            should_push_profile = db.IsProfileDirty();
            db.QueueAllParamRecordsForSync();
        }
        cloud.RequestPullArchive();
        if (should_push_profile) {
            cloud.NotifyProfileUpdated();
        }
        cloud.NotifyPendingSync();
        RefreshCachedDisplay();
        audio.Play(SfxId::PowerToast);
        SetStatus(Tr(TextId::SettingsSyncTriggered), colors::CyberCyan, 3.0f);
        return;
    }

    if (selected_row_ == RowLang) {
        if (dir < 0) {
            i18n.CyclePreference(false);
            i18n.CyclePreference(true);
        } else {
            i18n.CyclePreference(true);
        }
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::LobbyToastLangSwitched)) + i18n.GetPreferenceDisplayName(), colors::CyberCyan);
        return;
    }

    if (selected_row_ == RowTheme) {
        PaletteTheme next = (dir < 0) ? PrevPalette(canvas.GetPalette()) : NextPalette(canvas.GetPalette());
        canvas.SetPalette(next);
        if (db.IsOpen()) {
            db.SetConfig("palette", PaletteToString(next));
        }
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::LobbyToastThemeSwitched)) + PaletteDisplayName(next), colors::CoinGold);
        return;
    }

    if (selected_row_ == RowBorderStyle) {
        int cur_i = static_cast<int>(canvas.GetBorderStyle());
        int next_i = (dir < 0) ? ((cur_i + 3) % 4) : ((cur_i + 1) % 4);
        BorderStyle next = static_cast<BorderStyle>(next_i);
        canvas.SetBorderStyle(next);
        if (db.IsOpen()) {
            // 设备本地偏好：不设置 profile_changed_，不覆盖其他设备终端配置
            db.SetConfig("ui_border_style", BorderStyleToString(next));
        }
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::SettingsBorderSwitched)) + BorderStyleDisplayName(next, i18n.IsZh()),
                  colors::CyberCyan);
        return;
    }

    if (selected_row_ == RowAudio) {
        audio.ToggleMute(true);
        profile_changed_ = true;
        if (!audio.IsMuted()) {
            audio.Play(SfxId::MenuSelect);
        }
        SetStatus(audio.IsMuted() ? Tr(TextId::LobbyToastAudioMuted) : Tr(TextId::LobbyToastAudioUnmuted),
                  audio.IsMuted() ? colors::AmberYellow : colors::RetroGreen);
        return;
    }

    if (selected_row_ == RowScanlines) {
        bool next_crt = !canvas.IsScanlinesEnabled();
        canvas.SetScanlines(next_crt);
        if (db.IsOpen()) {
            db.SetConfig("crt_scanlines", next_crt ? "1" : "0");
        }
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        SetStatus(next_crt ? Tr(TextId::LobbyToastScanlinesOn) : Tr(TextId::LobbyToastScanlinesOff),
                  next_crt ? colors::RetroGreen : colors::LightGray);
        return;
    }

    if (selected_row_ == RowFontCheck) {
        font_check_.Open();
        audio.Play(SfxId::MenuSelect);
        return;
    }

    if (selected_row_ == RowFreeGhost) {
        free_mode_ghost_ = !free_mode_ghost_;
        if (db.IsOpen()) {
            db.SetFreeModeGhostEnabled(free_mode_ghost_);
        }
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        SetStatus(free_mode_ghost_ ? Tr(TextId::LobbyToastFreeGhostOn) : Tr(TextId::LobbyToastFreeGhostOff),
                  free_mode_ghost_ ? colors::CyberCyan : colors::LightGray);
        return;
    }

    auto notifyLockedOrHint = [&](uint8_t changed_bits, const std::string& normal_msg, Pixel normal_col, float duration) {
        if (run_tuning_locked_ && (GameTuningBit(context_game_id_) & changed_bits) != 0) {
            SetStatus(TrPick("Saved! Active run locked; applies next run or [R] restart",
                             "已保存！当前局参数已锁定，下一局 / 按 [R] 重开生效"),
                      colors::AmberYellow, 4.0f);
        } else {
            SetStatus(normal_msg, normal_col, duration);
        }
    };

    if (selected_row_ == RowDinoSpeed || selected_row_ == RowSnakeSpeed || selected_row_ == RowTetrisSpeed) {
        const char* gid = (selected_row_ == RowDinoSpeed) ? "dino"
                        : (selected_row_ == RowSnakeSpeed ? "snake" : "tetris");
        SpeedTier next = GameplayConfig::StepSpeedTier(gc.GetSpeedConfig(gid).tier, dir);
        gc.SetSpeedTier(gid, next, true);
        uint8_t bit = GameTuningBit(gid);
        tuning_changed_ = true;
        tuning_changed_mask_ |= bit;
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        notifyLockedOrHint(bit, GameplayConfig::DescribeSpeedTierEffect(gid, next), colors::CoinGold, 4.0f);
        return;
    }

    if (selected_row_ == RowDinoAccel || selected_row_ == RowSnakeAccel || selected_row_ == RowTetrisAccel) {
        const char* gid = (selected_row_ == RowDinoAccel) ? "dino"
                        : (selected_row_ == RowSnakeAccel ? "snake" : "tetris");
        float next_alpha = GameplayConfig::StepAccelAlpha(gc.GetSpeedConfig(gid).accel_alpha, dir);
        gc.SetAccelAlpha(gid, next_alpha, true);
        uint8_t bit = GameTuningBit(gid);
        tuning_changed_ = true;
        tuning_changed_mask_ |= bit;
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        notifyLockedOrHint(bit, GameplayConfig::DescribeAccelAlphaEffect(gid, next_alpha), colors::CyberCyan, 4.0f);
        return;
    }

    if (selected_row_ == RowDinoMapSize) {
        DinoMapSize next_map = GameplayConfig::StepDinoMapSize(gc.GetDinoMapSize(), dir);
        gc.SetDinoMapSize(next_map, true);
        uint8_t bit = GameTuningBit("dino");
        tuning_changed_ = true;
        tuning_changed_mask_ |= bit;
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        notifyLockedOrHint(bit, GameplayConfig::DescribeDinoMapSizeEffect(next_map), colors::RetroGreen, 4.0f);
        return;
    }

    if (selected_row_ == RowSnakeMapSize) {
        SnakeMapSize next_map = GameplayConfig::StepSnakeMapSize(gc.GetSnakeMapSize(), dir);
        gc.SetSnakeMapSize(next_map, true);
        uint8_t bit = GameTuningBit("snake");
        tuning_changed_ = true;
        tuning_changed_mask_ |= bit;
        profile_changed_ = true;
        audio.Play(SfxId::MenuSelect);
        notifyLockedOrHint(bit, GameplayConfig::DescribeSnakeMapSizeEffect(next_map), colors::RetroGreen, 4.0f);
        return;
    }

    if (selected_row_ == RowResetTuning) {
        gc.ResetToDefaults(true);
        tuning_changed_ = true;
        tuning_changed_mask_ |= kAllTunableGamesMask;
        profile_changed_ = true;
        audio.Play(SfxId::PowerToast);
        notifyLockedOrHint(kAllTunableGamesMask, Tr(TextId::SettingsTuningRestored), colors::RetroGreen, 3.2f);
        return;
    }

    int reset_row = kPrefRowCount + static_cast<int>(ActionId::Count);
    if (selected_row_ == reset_row) {
        kb.ResetToDefaults(true);
        profile_changed_ = true;
        audio.Play(SfxId::PowerToast);
        SetStatus(Tr(TextId::SettingsDefaultsRestored), colors::RetroGreen);
        return;
    }

    // Keybinding row: enter key capture mode
    capturing_key_ = true;
    audio.Play(SfxId::MenuMove);
    SetStatus(Tr(TextId::SettingsPressNewKey), colors::CoinGold, 6.0f);
}

bool SettingsOverlay::HandleInput(KeyCode key, TerminalCanvas& canvas) {
    if (!open_ || key == KeyCode::None) return false;
    if (font_check_.IsOpen()) {
        return font_check_.HandleInput(key, canvas);
    }
    if (IsEditingText()) return true; // Text input is routed through HandleTextEvent()

    KeyBindings& kb = KeyBindings::Instance();
    RetroAudio& audio = RetroAudio::Instance();

    if (capturing_key_) {
        if (key == KeyCode::Escape) {
            capturing_key_ = false;
            status_msg_.clear();
            status_timer_ = 0.0f;
            return true;
        }

        int action_idx = selected_row_ - kPrefRowCount;
        if (action_idx >= 0 && action_idx < static_cast<int>(ActionId::Count)) {
            ActionId action = static_cast<ActionId>(action_idx);
            RebindResult res = kb.Rebind(action, key, true);
            capturing_key_ = false;

            if (res.status == RebindStatus::ReservedKey) {
                SetStatus(Tr(TextId::SettingsReservedKey), colors::ClassicRed, 3.0f);
            } else if (res.status == RebindStatus::Swapped) {
                profile_changed_ = true;
                audio.Play(SfxId::PowerToast);
                SetStatus(std::string(Tr(TextId::SettingsKeySwapped)) +
                          kb.GetActionDisplayName(res.swapped_with) + " [" + kb.GetKeyLabel(res.swapped_with) + "]",
                          colors::AmberYellow, 3.2f);
            } else {
                if (res.status == RebindStatus::Updated) {
                    profile_changed_ = true;
                }
                audio.Play(SfxId::MenuSelect);
                SetStatus(std::string(Tr(TextId::SettingsKeyUpdated)) +
                          kb.GetActionDisplayName(action) + " -> [" + kb.GetKeyLabel(action) + "]",
                          colors::RetroGreen, 2.6f);
            }
        } else {
            capturing_key_ = false;
        }
        return true;
    }

    // Navigation & exit
    if (key == KeyCode::Escape || kb.Matches(key, ActionId::OpenSettings)) {
        Close();
        audio.Play(SfxId::MenuMove);
        return true;
    }

    int total = GetTotalRows();
    if (key == KeyCode::Up || key == KeyCode::KeyW) {
        selected_row_ = (selected_row_ - 1 + total) % total;
        status_msg_.clear();
        status_timer_ = 0.0f;
        audio.Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Down || key == KeyCode::KeyS) {
        selected_row_ = (selected_row_ + 1) % total;
        status_msg_.clear();
        status_timer_ = 0.0f;
        audio.Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Left || key == KeyCode::Right) {
        if (selected_row_ == RowSyncCode) {
            reveal_sync_code_ = !reveal_sync_code_;
            audio.Play(SfxId::MenuMove);
            return true;
        }
        if (selected_row_ >= RowLang && selected_row_ < RowResetTuning && selected_row_ != RowFontCheck) {
            ActivateCurrentRow(canvas, key == KeyCode::Left ? -1 : 1);
        }
        return true;
    }
    if (key == KeyCode::Enter || key == KeyCode::Space) {
        ActivateCurrentRow(canvas, 1);
        return true;
    }

    return true;
}

void SettingsOverlay::Update(float dt) {
    if (!open_) return;
    cursor_blink_timer_ += dt;
    cache_refresh_timer_ += dt;
    if (cache_refresh_timer_ >= 0.5f) {
        cache_refresh_timer_ = 0.0f;
        RefreshCachedDisplay();
    }

    // Poll async cross-device account link completion safely
    LinkAccountResult link_res;
    if (CloudSyncWorker::Instance().ConsumeAccountLinkResult(link_res)) {
        if (link_res.ok) {
            account_changed_ = true;
            free_mode_ghost_ = LocalDatabase::Instance().IsFreeModeGhostEnabled();
            RefreshCachedDisplay();
            RetroAudio::Instance().Play(SfxId::PowerToast);
            SetStatus(std::string(Tr(TextId::SettingsSyncCodeLinked)) +
                      link_res.nickname + " (#" + link_res.public_id + ")",
                      colors::RetroGreen, 4.0f);
        } else {
            RetroAudio::Instance().Play(SfxId::BrickBump);
            if (link_res.error == "sync_code_not_found") {
                SetStatus(Tr(TextId::SettingsSyncCodeNotFound), colors::ClassicRed, 4.0f);
            } else {
                SetStatus(std::string(TrPick("LINK ERROR: ", "绑定失败: ")) + link_res.error, colors::ClassicRed, 4.0f);
            }
        }
    }

    if (status_timer_ > 0.0f) {
        status_timer_ -= dt;
        if (status_timer_ <= 0.0f) {
            status_timer_ = 0.0f;
            if (!capturing_key_ && !IsEditingText()) {
                status_msg_.clear();
            }
        }
    }
}

void SettingsOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    const UiTheme& theme = GetUiTheme(canvas.GetPalette());
    ui::BoxGlyphs g = ui::GetBoxGlyphs(canvas.GetResolvedBorderStyle());

    int cw = canvas.GetWidth();
    int term_rows = canvas.GetTerminalRows();
    int ow = std::min(cw - 4, 86);
    int oh_rows = std::min(term_rows - 2, 28);
    if (ow < 32 || oh_rows < 8) return;

    int ox = (cw - ow) / 2;
    int top_row = (term_rows - oh_rows) / 2;
    int bottom_row = top_row + oh_rows - 1;

    ui::DrawModal(canvas, ox, top_row, ow, oh_rows,
                  theme, theme.border_focus,
                  Tr(TextId::SettingsTitle), theme.text_primary, true);

    int info_rows = (oh_rows >= 14) ? 2 : ((oh_rows >= 11) ? 1 : 0);
    bool show_bottom_div = (oh_rows >= 12);
    int footer_row = bottom_row - 1;
    int info_end_row = footer_row - 1;
    int list_start_row = top_row + 1;
    int list_end_row = info_end_row - info_rows - (show_bottom_div ? 1 : 0);
    if (list_end_row < list_start_row) {
        show_bottom_div = false;
        info_rows = 0;
        list_end_row = std::max(list_start_row, footer_row - 1);
    }
    int visible_rows = std::max(1, list_end_row - list_start_row + 1);

    // 构建包含 4 组不可聚焦视觉分组标题的扁平显示序列（保持 selected_row_ 连续索引 0..total-1）
    int total = GetTotalRows();
    std::vector<DisplaySlot> slots;
    slots.reserve(static_cast<size_t>(total + 4));
    int selected_slot_idx = 0;
    for (int idx = 0; idx < total; ++idx) {
        if (idx == RowNickname) {
            slots.push_back({true, -1, Tr(TextId::SettingsSectionAccount)});
        } else if (idx == RowLang) {
            slots.push_back({true, -1, Tr(TextId::SettingsSectionDisplay)});
        } else if (idx == RowDinoSpeed) {
            slots.push_back({true, -1, Tr(TextId::SettingsSectionTuning)});
        } else if (idx == kPrefRowCount) {
            slots.push_back({true, -1, Tr(TextId::SettingsSectionKeys)});
        }
        if (idx == selected_row_) {
            selected_slot_idx = static_cast<int>(slots.size());
        }
        slots.push_back({false, idx, ""});
    }

    int total_slots = static_cast<int>(slots.size());
    if (selected_slot_idx < scroll_offset_) {
        scroll_offset_ = selected_slot_idx;
        if (visible_rows >= 2 && scroll_offset_ > 0 && slots[static_cast<size_t>(scroll_offset_ - 1)].is_header) {
            scroll_offset_--;
        }
    } else if (selected_slot_idx >= scroll_offset_ + visible_rows) {
        scroll_offset_ = selected_slot_idx - visible_rows + 1;
    }
    if (visible_rows >= 2 && selected_slot_idx == 1 && scroll_offset_ == 1 && slots[0].is_header) {
        scroll_offset_ = 0;
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, std::max(0, total_slots - visible_rows));

    I18n& i18n = I18n::Instance();
    RetroAudio& audio = RetroAudio::Instance();
    KeyBindings& kb = KeyBindings::Instance();
    const GameplayConfig& gc = GameplayConfig::Instance();
    CloudSyncWorker& cloud = CloudSyncWorker::Instance();

    bool has_scrollbar = (total_slots > visible_rows);
    int inner_w = ow - (has_scrollbar ? 7 : 6);
    bool blink_on = (static_cast<int>(cursor_blink_timer_ * 2.5f) % 2 == 0);
    std::string cursor_ch = blink_on ? "_" : " ";

    auto mapStatusColor = [&](Pixel raw_c) -> Pixel {
        if (raw_c == colors::ClassicRed) return theme.accent_danger;
        if (raw_c == colors::AmberYellow) return theme.accent_warning;
        if (raw_c == colors::CoinGold) return theme.accent_gold;
        if (raw_c == colors::CyberCyan) return theme.accent_primary;
        if (raw_c == colors::RetroGreen) return theme.accent_success;
        return theme.text_secondary;
    };

    for (int v = 0; v < visible_rows; ++v) {
        int slot_i = scroll_offset_ + v;
        if (slot_i >= total_slots) break;
        const DisplaySlot& slot = slots[static_cast<size_t>(slot_i)];
        int r = list_start_row + v;

        if (slot.is_header) {
            ui::DrawSectionHeader(canvas, ox + 2, r, ow - (has_scrollbar ? 5 : 4),
                                  slot.header_label, theme.accent_primary, theme.border_subtle, theme.bg_panel);
            continue;
        }

        int idx = slot.row_idx;
        bool sel = (idx == selected_row_);
        bool editing_this = sel && IsEditingText();
        Pixel row_bg = sel ? (editing_this ? theme.bg_editing : theme.bg_selected) : theme.bg_panel;

        if (sel) {
            ui::FillRows(canvas, ox + 2, r, ow - (has_scrollbar ? 5 : 4), 1, row_bg);
        }

        std::string left_label;
        std::string right_val;
        Pixel val_col = theme.accent_primary;

        int max_edit_val_cols = std::max(10, inner_w - 14);
        if (idx == RowNickname) {
            left_label = Tr(TextId::SettingsNickname);
            if (sel && edit_target_ == EditTarget::Nickname) {
                std::string shown = TailUtf8ByCols(edit_buffer_, std::max(6, max_edit_val_cols - 5));
                right_val = "[ " + shown + cursor_ch + " ]";
                val_col = theme.accent_special;
            } else {
                right_val = "[ " + cached_nickname_ + " ]";
                val_col = theme.accent_gold;
            }
        } else if (idx == RowSyncCode) {
            left_label = Tr(TextId::SettingsSyncCode);
            if (sel && edit_target_ == EditTarget::SyncCode) {
                std::string shown = TailUtf8ByCols(edit_buffer_, std::max(6, max_edit_val_cols - 5));
                right_val = "[ " + shown + cursor_ch + " ]";
                val_col = theme.accent_special;
            } else {
                std::string disp = reveal_sync_code_ ? cached_sync_code_ : MaskSyncCode(cached_sync_code_, true);
                right_val = "< " + disp + " >";
                val_col = reveal_sync_code_ ? theme.accent_warning : theme.accent_primary;
            }
        } else if (idx == RowCloudEndpoint) {
            left_label = Tr(TextId::SettingsCloudEndpoint);
            if (sel && edit_target_ == EditTarget::CloudEndpoint) {
                std::string shown = TailUtf8ByCols(edit_buffer_, std::max(6, max_edit_val_cols - 5));
                right_val = "[ " + shown + cursor_ch + " ]";
                val_col = theme.accent_special;
            } else if (cached_is_offline_ep_) {
                right_val = "[ OFFLINE ]";
                val_col = theme.text_muted;
            } else if (cached_is_default_ep_) {
                right_val = "[ OFFICIAL ]";
                val_col = theme.accent_success;
            } else if (!cached_is_configured_) {
                right_val = "[ LOCAL-ONLY ]";
                val_col = theme.text_muted;
            } else {
                int max_url_w = std::max(12, inner_w / 2);
                right_val = "[ " + TruncateUtf8Cols(cached_endpoint_, max_url_w) + " ]";
                val_col = theme.accent_primary;
            }
        } else if (idx == RowSyncNow) {
            left_label = std::string("[ ") + Tr(TextId::SettingsSyncNow) + " ]";
            std::string st = cloud.GetStateLabel();
            if (cached_pending_sync_ > 0) st += " (" + std::to_string(cached_pending_sync_) + ")";
            right_val = st;
            CloudState cs = cloud.GetState();
            val_col = (cs == CloudState::Online) ? theme.accent_success
                    : (cs == CloudState::Syncing ? theme.accent_primary
                    : (cs == CloudState::Offline ? theme.accent_danger : theme.text_muted));
        } else if (idx == RowLang) {
            left_label = Tr(TextId::SettingsLanguage);
            right_val = "< " + i18n.GetPreferenceDisplayName() + " >";
            val_col = theme.accent_gold;
        } else if (idx == RowTheme) {
            left_label = Tr(TextId::SettingsTheme);
            right_val = "< " + PaletteDisplayName(canvas.GetPalette()) + " >";
            val_col = theme.accent_success;
        } else if (idx == RowBorderStyle) {
            left_label = Tr(TextId::SettingsBorderStyle);
            right_val = "< " + BorderStyleDisplayName(canvas.GetBorderStyle(), i18n.IsZh()) + " >";
            val_col = theme.accent_primary;
        } else if (idx == RowAudio) {
            left_label = Tr(TextId::SettingsAudio);
            right_val = std::string("< ") + (audio.IsMuted() ? Tr(TextId::Off) : Tr(TextId::On)) + " >";
            val_col = audio.IsMuted() ? theme.text_muted : theme.accent_success;
        } else if (idx == RowScanlines) {
            left_label = Tr(TextId::SettingsScanlines);
            right_val = std::string("< ") + (canvas.IsScanlinesEnabled() ? Tr(TextId::On) : Tr(TextId::Off)) + " >";
            val_col = canvas.IsScanlinesEnabled() ? theme.accent_success : theme.text_muted;
        } else if (idx == RowFontCheck) {
            left_label = std::string("[ ") + Tr(TextId::SettingsFontCheck) + " ]";
            right_val = i18n.IsZh() ? "打开体检 >" : "OPEN >";
            val_col = theme.accent_primary;
        } else if (idx == RowFreeGhost) {
            left_label = Tr(TextId::SettingsFreeModeGhost);
            right_val = std::string("< ") + (free_mode_ghost_ ? Tr(TextId::On) : Tr(TextId::Off)) + " >";
            val_col = free_mode_ghost_ ? theme.accent_primary : theme.text_muted;
        } else if (idx == RowDinoSpeed) {
            left_label = Tr(TextId::SettingsDinoSpeed);
            right_val = "< " + GameplayConfig::SpeedTierDisplayName(gc.GetSpeedConfig("dino").tier) + " >";
            val_col = theme.accent_gold;
        } else if (idx == RowDinoAccel) {
            left_label = Tr(TextId::SettingsDinoAccel);
            right_val = "< " + GameplayConfig::FormatAccelAlpha(gc.GetSpeedConfig("dino").accel_alpha) + " >";
            val_col = theme.accent_primary;
        } else if (idx == RowDinoMapSize) {
            left_label = Tr(TextId::SettingsDinoMapSize);
            right_val = "< " + GameplayConfig::DinoMapSizeDisplayName(gc.GetDinoMapSize()) + " >";
            val_col = theme.accent_success;
        } else if (idx == RowSnakeSpeed) {
            left_label = Tr(TextId::SettingsSnakeSpeed);
            right_val = "< " + GameplayConfig::SpeedTierDisplayName(gc.GetSpeedConfig("snake").tier) + " >";
            val_col = theme.accent_gold;
        } else if (idx == RowSnakeAccel) {
            left_label = Tr(TextId::SettingsSnakeAccel);
            right_val = "< " + GameplayConfig::FormatAccelAlpha(gc.GetSpeedConfig("snake").accel_alpha) + " >";
            val_col = theme.accent_primary;
        } else if (idx == RowSnakeMapSize) {
            left_label = Tr(TextId::SettingsSnakeMapSize);
            right_val = "< " + GameplayConfig::SnakeMapSizeDisplayName(gc.GetSnakeMapSize()) + " >";
            val_col = theme.accent_success;
        } else if (idx == RowTetrisSpeed) {
            left_label = Tr(TextId::SettingsTetrisSpeed);
            right_val = "< " + GameplayConfig::SpeedTierDisplayName(gc.GetSpeedConfig("tetris").tier) + " >";
            val_col = theme.accent_gold;
        } else if (idx == RowTetrisAccel) {
            left_label = Tr(TextId::SettingsTetrisAccel);
            right_val = "< " + GameplayConfig::FormatAccelAlpha(gc.GetSpeedConfig("tetris").accel_alpha) + " >";
            val_col = theme.accent_primary;
        } else if (idx == RowResetTuning) {
            left_label = std::string("[ ") + Tr(TextId::SettingsResetTuning) + " ]";
            right_val = "";
            val_col = theme.accent_warning;
        } else if (idx == total - 1) {
            left_label = std::string("[ ") + Tr(TextId::SettingsResetDefaults) + " ]";
            right_val = "";
            val_col = theme.accent_warning;
        } else {
            ActionId act = static_cast<ActionId>(idx - kPrefRowCount);
            left_label = kb.GetActionDisplayName(act);
            if (sel && capturing_key_) {
                right_val = TrPick("[ PRESS KEY... ]", "[ 请按新键... ]");
                val_col = theme.accent_special;
            } else {
                right_val = "[ " + kb.GetKeyLabel(act) + " ]";
                val_col = sel ? theme.accent_gold : theme.accent_primary;
            }
        }

        std::string prefix = sel ? (std::string(g.arrow) + " ") : "  ";
        int val_w = DisplayWidthUtf8(right_val);
        int min_left_w = editing_this ? 6 : 8;
        if (val_w > inner_w - min_left_w - 1) {
            right_val = editing_this
                ? TailUtf8ByCols(right_val, std::max(8, inner_w - min_left_w - 1))
                : TruncateUtf8Cols(right_val, std::max(8, inner_w - min_left_w - 1));
            val_w = DisplayWidthUtf8(right_val);
        }
        int max_left_w = std::max(min_left_w, inner_w - val_w - 1);
        std::string left_str = TruncateUtf8Cols(prefix + left_label, max_left_w);

        bool is_action_btn = (idx == RowSyncNow || idx == RowFontCheck || idx == RowResetTuning || idx == total - 1);
        Pixel left_col = sel ? theme.text_primary
                       : (is_action_btn ? theme.accent_warning : theme.text_secondary);
        canvas.DrawTextRow(ox + 3, r, left_str, left_col, row_bg, false,
                           sel ? StyleBold : StyleNone);

        if (!right_val.empty()) {
            int val_x = ox + ow - (has_scrollbar ? 4 : 3) - val_w;
            if (val_x >= ox + 3 + DisplayWidthUtf8(left_str)) {
                canvas.DrawTextRow(val_x, r, right_val, val_col, row_bg, false,
                                   (sel || editing_this) ? StyleBold : StyleNone);
            }
        }
    }

    if (has_scrollbar) {
        ui::DrawScrollBar(canvas, ox + ow - 2, list_start_row, visible_rows,
                          scroll_offset_, total_slots, theme, theme.bg_panel);
        std::string scroll_tag = " " + std::to_string(selected_row_ + 1) + "/" + std::to_string(total) + " ";
        int sx = ox + ow - 2 - static_cast<int>(scroll_tag.size());
        std::string modal_title = TruncateUtf8Cols(Tr(TextId::SettingsTitle), std::max(4, ow - 4));
        int pill_w = std::min(ow - 2, DisplayWidthUtf8(modal_title) + 2);
        int title_right = ox + std::max(1, (ow - pill_w) / 2) + pill_w;
        if (sx > title_right + 1) {
            canvas.DrawTextRow(sx, top_row, scroll_tag, theme.text_secondary, theme.bg_panel, false, StyleDim);
        }
    }

    if (show_bottom_div) {
        ui::DrawDivider(canvas, ox, list_end_row + 1, ow, theme.border_subtle, theme.bg_panel, true);
    }

    std::string active_info = !status_msg_.empty() ? status_msg_ : GetCurrentRowHint();
    Pixel active_col = !status_msg_.empty() ? mapStatusColor(status_color_) : theme.text_secondary;
    int info_top_row = footer_row - info_rows;
    if (info_rows > 0 && !active_info.empty() && info_top_row > list_end_row) {
        auto info_lines = WrapUtf8ByCols(active_info, std::max(20, ow - 6), info_rows);
        int start_info_row = footer_row - static_cast<int>(info_lines.size());
        for (size_t li = 0; li < info_lines.size(); ++li) {
            int rr = start_info_row + static_cast<int>(li);
            int icol = ox + std::max(3, (ow - DisplayWidthUtf8(info_lines[li])) / 2);
            canvas.DrawTextRow(icol, rr, info_lines[li], active_col, theme.bg_panel, false,
                               !status_msg_.empty() ? StyleBold : StyleDim);
        }
    }

    if (IsEditingText()) {
        bool zh = i18n.IsZh();
        std::vector<ui::KeyHintItem> hints = {
            {zh ? "输入" : "TYPE", zh ? "编辑" : "Edit"},
            {"BKSP", zh ? "删" : "Del"},
            {"CTRL+U", zh ? "清空" : "Clear"},
            {"ENTER", zh ? "保存" : "Save"},
            {"ESC", zh ? "取消" : "Cancel"}
        };
        ui::DrawKeyHintBar(canvas, ox + 2, footer_row, ow - 4, hints, theme, theme.bg_panel, true);
    } else if (capturing_key_) {
        std::string foot = Tr(TextId::SettingsPressNewKey);
        int fcol = ox + std::max(2, (ow - DisplayWidthUtf8(foot)) / 2);
        canvas.DrawTextRow(fcol, footer_row, TruncateUtf8Cols(foot, ow - 4),
                           theme.accent_gold, theme.bg_panel, false, StyleBold);
    } else {
        bool zh = i18n.IsZh();
        std::vector<ui::KeyHintItem> hints = {
            {"UP/DOWN", zh ? "选择" : "Move"},
            {"LEFT/RIGHT/ENTER", zh ? "修改" : "Change"},
            {"ESC", zh ? "保存关闭" : "Save & Close"}
        };
        ui::DrawKeyHintBar(canvas, ox + 2, footer_row, ow - 4, hints, theme, theme.bg_panel, true);
    }

    // 若字体体检子覆盖层已开启，叠加渲染于设置面板之上
    if (font_check_.IsOpen()) {
        font_check_.Render(canvas);
    }
}

} // namespace retro
