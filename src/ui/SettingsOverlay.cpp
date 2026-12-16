#include "ui/SettingsOverlay.h"
#include "db/LocalDatabase.h"
#include "engine/I18n.h"
#include "engine/RetroAudio.h"

#include <algorithm>

namespace retro {

int SettingsOverlay::GetTotalRows() const {
    return kPrefRowCount + static_cast<int>(ActionId::Count) + 1; // +1 for Reset Defaults
}

void SettingsOverlay::Open() {
    open_ = true;
    capturing_key_ = false;
    free_mode_ghost_ = LocalDatabase::Instance().IsFreeModeGhostEnabled();
    status_msg_.clear();
    status_timer_ = 0.0f;
}

void SettingsOverlay::Close() {
    open_ = false;
    capturing_key_ = false;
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

void SettingsOverlay::ActivateCurrentRow(TerminalCanvas& canvas, int dir) {
    (void)dir;
    I18n& i18n = I18n::Instance();
    RetroAudio& audio = RetroAudio::Instance();
    KeyBindings& kb = KeyBindings::Instance();

    if (selected_row_ == 0) {
        // 语言偏好轮播：AUTO -> ZH -> EN -> AUTO
        i18n.CyclePreference(true);
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::LobbyToastLangSwitched)) + i18n.GetPreferenceDisplayName(), colors::CyberCyan);
        return;
    }

    if (selected_row_ == 1) {
        // 色彩主题轮播
        PaletteTheme next = NextPalette(canvas.GetPalette());
        canvas.SetPalette(next);
        if (LocalDatabase::Instance().IsOpen()) {
            LocalDatabase::Instance().SetConfig("palette", PaletteToString(next));
        }
        audio.Play(SfxId::MenuSelect);
        SetStatus(std::string(Tr(TextId::LobbyToastThemeSwitched)) + PaletteDisplayName(next), colors::CoinGold);
        return;
    }

    if (selected_row_ == 2) {
        // 8-bit 音效开关
        audio.ToggleMute(true);
        if (!audio.IsMuted()) {
            audio.Play(SfxId::MenuSelect);
        }
        SetStatus(audio.IsMuted() ? Tr(TextId::LobbyToastAudioMuted) : Tr(TextId::LobbyToastAudioUnmuted),
                  audio.IsMuted() ? colors::AmberYellow : colors::RetroGreen);
        return;
    }

    if (selected_row_ == 3) {
        // CRT 扫描线开关
        bool next_crt = !canvas.IsScanlinesEnabled();
        canvas.SetScanlines(next_crt);
        if (LocalDatabase::Instance().IsOpen()) {
            LocalDatabase::Instance().SetConfig("crt_scanlines", next_crt ? "1" : "0");
        }
        audio.Play(SfxId::MenuSelect);
        SetStatus(next_crt ? Tr(TextId::LobbyToastScanlinesOn) : Tr(TextId::LobbyToastScanlinesOff),
                  next_crt ? colors::RetroGreen : colors::LightGray);
        return;
    }

    if (selected_row_ == 4) {
        // 自由模式 PB 幽灵开关 (默认 OFF；DAILY 模式始终开启)
        LocalDatabase& db = LocalDatabase::Instance();
        free_mode_ghost_ = !free_mode_ghost_;
        if (db.IsOpen()) {
            db.SetFreeModeGhostEnabled(free_mode_ghost_);
        }
        audio.Play(SfxId::MenuSelect);
        SetStatus(free_mode_ghost_ ? Tr(TextId::LobbyToastFreeGhostOn) : Tr(TextId::LobbyToastFreeGhostOff),
                  free_mode_ghost_ ? colors::CyberCyan : colors::LightGray);
        return;
    }

    int reset_row = kPrefRowCount + static_cast<int>(ActionId::Count);
    if (selected_row_ == reset_row) {
        kb.ResetToDefaults(true);
        audio.Play(SfxId::PowerToast);
        SetStatus(Tr(TextId::SettingsDefaultsRestored), colors::RetroGreen);
        return;
    }

    // 选中某项按键绑定：进入按键捕获模式
    capturing_key_ = true;
    audio.Play(SfxId::MenuMove);
    SetStatus(Tr(TextId::SettingsPressNewKey), colors::CoinGold, 6.0f);
}

bool SettingsOverlay::HandleInput(KeyCode key, TerminalCanvas& canvas) {
    if (!open_ || key == KeyCode::None) return false;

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
                audio.Play(SfxId::PowerToast);
                SetStatus(std::string(Tr(TextId::SettingsKeySwapped)) +
                          kb.GetActionDisplayName(res.swapped_with) + " [" + kb.GetKeyLabel(res.swapped_with) + "]",
                          colors::AmberYellow, 3.2f);
            } else {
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

    // 非捕获模式下导航与退出
    if (key == KeyCode::Escape || kb.Matches(key, ActionId::OpenSettings)) {
        Close();
        audio.Play(SfxId::MenuMove);
        return true;
    }

    int total = GetTotalRows();
    if (key == KeyCode::Up || key == KeyCode::KeyW) {
        selected_row_ = (selected_row_ - 1 + total) % total;
        audio.Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Down || key == KeyCode::KeyS) {
        selected_row_ = (selected_row_ + 1) % total;
        audio.Play(SfxId::MenuMove);
        return true;
    }
    if (key == KeyCode::Left || key == KeyCode::Right || key == KeyCode::Enter || key == KeyCode::Space) {
        // 左右键仅作用于顶部偏好选项，避免误触发改键捕获
        if ((key == KeyCode::Left || key == KeyCode::Right) && selected_row_ >= kPrefRowCount) {
            return true;
        }
        ActivateCurrentRow(canvas, key == KeyCode::Left ? -1 : 1);
        return true;
    }

    return true;
}

void SettingsOverlay::Update(float dt) {
    if (!open_) return;
    if (status_timer_ > 0.0f) {
        status_timer_ -= dt;
        if (status_timer_ <= 0.0f) {
            status_timer_ = 0.0f;
            if (!capturing_key_) {
                status_msg_.clear();
            }
        }
    }
}

void SettingsOverlay::Render(TerminalCanvas& canvas) {
    if (!open_) return;

    int cw = canvas.GetWidth();
    int ch = canvas.GetHeight();
    int ow = std::min(cw - 4, 78);
    int oh = std::min(ch - 4, 52) & ~1;
    if (ow < 32 || oh < 16) return;

    int ox = (cw - ow) / 2;
    int oy = ((ch - oh) / 2) & ~1;

    canvas.FillRect(ox, oy, ow, oh, Pixel{10, 14, 26});
    canvas.DrawRect(ox, oy, ow, oh, colors::CyberCyan);
    canvas.DrawRect(ox + 1, oy + 1, ow - 2, oh - 2, Pixel{34, 62, 102});

    int top_row = oy / 2 + 1;
    int bottom_row = (oy + oh) / 2 - 2;

    std::string title = Tr(TextId::SettingsTitle);
    int tcol = ox + std::max(2, (ow - DisplayWidthUtf8(title)) / 2);
    canvas.DrawTextRow(tcol, top_row, TruncateUtf8Cols(title, ow - 4), colors::CoinGold);

    // 可视行区域
    int list_start_row = top_row + 2;
    int list_end_row = bottom_row - 2;
    int visible_rows = std::max(3, list_end_row - list_start_row + 1);

    int total = GetTotalRows();
    if (selected_row_ < scroll_offset_) {
        scroll_offset_ = selected_row_;
    } else if (selected_row_ >= scroll_offset_ + visible_rows) {
        scroll_offset_ = selected_row_ - visible_rows + 1;
    }
    scroll_offset_ = std::clamp(scroll_offset_, 0, std::max(0, total - visible_rows));

    I18n& i18n = I18n::Instance();
    RetroAudio& audio = RetroAudio::Instance();
    KeyBindings& kb = KeyBindings::Instance();

    int inner_w = ow - 6;

    for (int v = 0; v < visible_rows; ++v) {
        int idx = scroll_offset_ + v;
        if (idx >= total) break;

        int r = list_start_row + v;
        bool sel = (idx == selected_row_);

        if (sel) {
            canvas.FillRect(ox + 2, r * 2, ow - 4, 2, Pixel{24, 42, 74});
        }

        std::string left_label;
        std::string right_val;
        Pixel val_col = colors::CyberCyan;

        if (idx == 0) {
            left_label = Tr(TextId::SettingsLanguage);
            right_val = "< " + i18n.GetPreferenceDisplayName() + " >";
            val_col = colors::CoinGold;
        } else if (idx == 1) {
            left_label = Tr(TextId::SettingsTheme);
            right_val = "< " + PaletteDisplayName(canvas.GetPalette()) + " >";
            val_col = colors::RetroGreen;
        } else if (idx == 2) {
            left_label = Tr(TextId::SettingsAudio);
            right_val = std::string("< ") + (audio.IsMuted() ? Tr(TextId::Off) : Tr(TextId::On)) + " >";
            val_col = audio.IsMuted() ? colors::Gray : colors::RetroGreen;
        } else if (idx == 3) {
            left_label = Tr(TextId::SettingsScanlines);
            right_val = std::string("< ") + (canvas.IsScanlinesEnabled() ? Tr(TextId::On) : Tr(TextId::Off)) + " >";
            val_col = canvas.IsScanlinesEnabled() ? colors::RetroGreen : colors::Gray;
        } else if (idx == 4) {
            left_label = Tr(TextId::SettingsFreeModeGhost);
            right_val = std::string("< ") + (free_mode_ghost_ ? Tr(TextId::On) : Tr(TextId::Off)) + " >";
            val_col = free_mode_ghost_ ? colors::CyberCyan : colors::Gray;
        } else if (idx == total - 1) {
            left_label = std::string("[ ") + Tr(TextId::SettingsResetDefaults) + " ]";
            right_val = "";
            val_col = colors::AmberYellow;
        } else {
            ActionId act = static_cast<ActionId>(idx - kPrefRowCount);
            left_label = kb.GetActionDisplayName(act);
            if (sel && capturing_key_) {
                right_val = TrPick("[ PRESS KEY... ]", "[ 请按新键... ]");
                val_col = colors::NeonPink;
            } else {
                right_val = "[ " + kb.GetKeyLabel(act) + " ]";
                val_col = sel ? colors::CoinGold : colors::CyberCyan;
            }
        }

        std::string prefix = sel ? ">> " : "   ";
        int val_w = DisplayWidthUtf8(right_val);
        int max_left_w = std::max(8, inner_w - val_w - 2);
        std::string left_str = TruncateUtf8Cols(prefix + left_label, max_left_w);

        Pixel left_col = sel ? colors::White : (idx == total - 1 ? colors::AmberYellow : colors::LightGray);
        canvas.DrawTextRow(ox + 3, r, left_str, left_col);

        if (!right_val.empty()) {
            int val_x = ox + ow - 3 - val_w;
            if (val_x > ox + 3 + DisplayWidthUtf8(left_str)) {
                canvas.DrawTextRow(val_x, r, right_val, val_col);
            }
        }
    }

    // 滚动指示器
    if (total > visible_rows) {
        std::string scroll_tag = std::to_string(selected_row_ + 1) + "/" + std::to_string(total);
        canvas.DrawTextRow(ox + ow - 3 - static_cast<int>(scroll_tag.size()), top_row, scroll_tag, colors::Gray);
    }

    // 状态提示栏或操作说明栏
    if (!status_msg_.empty()) {
        int scol = ox + std::max(2, (ow - DisplayWidthUtf8(status_msg_)) / 2);
        canvas.DrawTextRow(scol, bottom_row - 1, TruncateUtf8Cols(status_msg_, ow - 4), status_color_);
    }

    std::string foot = capturing_key_ ? Tr(TextId::SettingsPressNewKey) : Tr(TextId::SettingsFooterHint);
    int fcol = ox + std::max(2, (ow - DisplayWidthUtf8(foot)) / 2);
    canvas.DrawTextRow(fcol, bottom_row, TruncateUtf8Cols(foot, ow - 4), colors::LightGray);
}

} // namespace retro
