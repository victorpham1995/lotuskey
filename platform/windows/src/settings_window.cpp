#include "settings_window.h"
#include "ui_a11y_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace lotus::win {

namespace {

constexpr wchar_t kSettingsClassName[] = L"LotusKeySettingsWindow_v1";
constexpr int kEditBaseId = 400;

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

std::string trim_copy_sw(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool contains_ci_lower_needle_sw(const std::string& haystack, const std::string& lower_needle) {
    if (lower_needle.empty()) return true;
    return WinConfigManager::to_lower_ascii(haystack).find(lower_needle) != std::string::npos;
}

bool contains_ci_sw(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return contains_ci_lower_needle_sw(haystack, WinConfigManager::to_lower_ascii(needle));
}

std::wstring str_expand_label(LotusLang lang, bool expanded) {
    if (lang == LOTUS_LANG_EN) {
        return expanded ? L"Collapse" : L"Expand";
    }
    return expanded ? L"Thu g\u1ecdn" : L"M\u1edf r\u1ed9ng";
}

std::wstring str_saved_auto(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"Saved automatically"
        : L"\u0110\u00e3 l\u01b0u t\u1ef1 \u0111\u1ed9ng";
}

std::wstring str_pick_color_btn(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Pick..." : L"Ch\u1ecdn...";
}

std::wstring str_special_case_ph(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"app.exe:off / force_vi / browser_fix"
        : L"app.exe:off / force_vi / browser_fix";
}

std::wstring str_empty_list(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"No items" : L"Ch\u01b0a c\u00f3 m\u1ee5c n\u00e0o";
}

std::wstring charset_label_sw(LotusLang lang, int charset_id) {
    int norm = lotus_normalize_charset_id(charset_id);
    switch (norm) {
        case LOTUS_CHARSET_COMBINING_CFG: return ui_str(lang, LOTUS_STR_CS_COMBINING);
        case LOTUS_CHARSET_TCVN3_CFG:     return ui_str(lang, LOTUS_STR_CS_TCVN3);
        case LOTUS_CHARSET_VNI_WIN_CFG:   return ui_str(lang, LOTUS_STR_CS_VNI_WIN);
        case LOTUS_CHARSET_UNICODE:
        default:                          return ui_str(lang, LOTUS_STR_CS_UNICODE);
    }
}

std::wstring icon_minimal_label_sw(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Minimal" : L"T\u1ed1i gi\u1ea3n";
}

std::wstring icon_shield_label_sw(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Shield" : L"Khi\u00ean";
}

std::wstring icon_style_label_sw(LotusLang lang, const WinConfig& cfg) {
    TrayIconStyle style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
    switch (style) {
        case TrayIconStyle::Monogram: return ui_str(lang, LOTUS_STR_IC_MONOGRAM);
        case TrayIconStyle::Badge:    return ui_str(lang, LOTUS_STR_IC_BADGE);
        case TrayIconStyle::Lotus:    return ui_str(lang, LOTUS_STR_IC_LOTUS);
        case TrayIconStyle::Minimal:  return icon_minimal_label_sw(lang);
        case TrayIconStyle::Shield:   return icon_shield_label_sw(lang);
        case TrayIconStyle::FlagUs:
        case TrayIconStyle::FlagUk:
        case TrayIconStyle::FlagE:
        default:                      return ui_str(lang, LOTUS_STR_IC_VN_FLAG);
    }
}

std::wstring off_pair_label_sw(LotusLang lang, const std::string& flag_variant) {
    std::string fv = WinConfigManager::to_lower_ascii(flag_variant);
    if (fv == "uk") return ui_str(lang, LOTUS_STR_IC_OFF_UK);
    if (fv == "e")  return ui_str(lang, LOTUS_STR_IC_OFF_E);
    return ui_str(lang, LOTUS_STR_IC_OFF_US);
}

std::wstring restore_key_label_sw(LotusLang lang, int mode) {
    if (mode == LOTUS_RESTORE_KEY_SHIFT_BACKSPACE) return ui_str(lang, LOTUS_STR_RK_SHIFT_BS);
    if (mode == LOTUS_RESTORE_KEY_NONE) return ui_str(lang, LOTUS_STR_RK_NONE);
    return ui_str(lang, LOTUS_STR_RK_ESC);
}

constexpr int kMacroListVisibleRows = 3;

LotusMacroHotkey effective_macro_hotkey_sw(const WinConfig& cfg) {
    LotusMacroHotkey hk = cfg.macro_trigger_hotkey;
    if (hk.vk_code == 0u || hk.canonical[0] == '\0') {
        if (!lotus_macro_hotkey_parse(cfg.macro_trigger_key.c_str(), &hk)) {
            lotus_macro_hotkey_parse("Tab", &hk);
        }
    }
    return hk;
}

bool macro_hotkey_matches_preset_sw(const LotusMacroHotkey& hk, const char* preset_str) {
    LotusMacroHotkey target{};
    if (!lotus_macro_hotkey_parse(preset_str, &target)) {
        return false;
    }
    return hk.mods == target.mods && hk.vk_code == target.vk_code;
}

std::wstring format_macro_hotkey_display_sw(const LotusMacroHotkey& hk) {
    char disp[64]{};
    lotus_macro_hotkey_format_display(hk.mods, hk.vk_code, disp, sizeof(disp));
    if (disp[0] == '\0') {
        return L"Tab";
    }
    return utf8_to_wstring(disp);
}

bool is_modifier_vk_sw(uint32_t vk) {
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
            return true;
        default:
            return false;
    }
}

uint32_t query_held_macro_mods_sw(WPARAM current_vk, bool is_keydown, LPARAM lParam, bool* out_win_held) {
    auto key_down = [](int vk) -> bool {
        return (GetKeyState(vk) & 0x8000) != 0;
    };
    bool ctrl = key_down(VK_CONTROL) || key_down(VK_LCONTROL) || key_down(VK_RCONTROL);
    bool alt = key_down(VK_MENU) || key_down(VK_LMENU) || key_down(VK_RMENU) || ((lParam & (1LL << 29)) != 0);
    bool shift = key_down(VK_SHIFT) || key_down(VK_LSHIFT) || key_down(VK_RSHIFT);
    bool win = key_down(VK_LWIN) || key_down(VK_RWIN);

    if (is_keydown) {
        if (current_vk == VK_CONTROL || current_vk == VK_LCONTROL || current_vk == VK_RCONTROL) ctrl = true;
        if (current_vk == VK_MENU || current_vk == VK_LMENU || current_vk == VK_RMENU) alt = true;
        if (current_vk == VK_SHIFT || current_vk == VK_LSHIFT || current_vk == VK_RSHIFT) shift = true;
        if (current_vk == VK_LWIN || current_vk == VK_RWIN) win = true;
    }

    uint32_t mods = 0u;
    if (ctrl) mods |= LOTUS_MOD_CTRL;
    if (alt) mods |= LOTUS_MOD_ALT;
    if (shift) mods |= LOTUS_MOD_SHIFT;
    if (out_win_held) *out_win_held = win;
    return mods;
}

std::wstring format_modifier_preview_sw(uint32_t mods, bool win_held) {
    std::wstring s;
    auto append = [&](const wchar_t* part) {
        if (!s.empty()) s += L" + ";
        s += part;
    };
    if (mods & LOTUS_MOD_CTRL) append(L"Ctrl");
    if (mods & LOTUS_MOD_ALT) append(L"Alt");
    if (mods & LOTUS_MOD_SHIFT) append(L"Shift");
    if (win_held) append(L"Win");
    if (!s.empty()) s += L" + ...";
    return s;
}

LotusStringId hotkey_error_string_id_sw(LotusHotkeyValidationStatus st) {
    switch (st) {
        case LOTUS_HOTKEY_ERR_PLAIN_ALNUM: return LOTUS_STR_ERR_HOTKEY_PLAIN_ALNUM;
        case LOTUS_HOTKEY_ERR_EDIT_NAV:    return LOTUS_STR_ERR_HOTKEY_EDIT_NAV;
        case LOTUS_HOTKEY_ERR_OS_RESERVED: return LOTUS_STR_ERR_HOTKEY_OS_RESERVED;
        case LOTUS_HOTKEY_ERR_INVALID:
        default:                           return LOTUS_STR_ERR_HOTKEY_INVALID;
    }
}

bool is_macro_preset_id_sw(SettingsItemId id) {
    return id >= SettingsItemId::MacroPresetTab && id <= SettingsItemId::MacroPresetF2;
}

Gdiplus::Color to_gdip(uint32_t rgb, uint8_t alpha = 255) {
    return Gdiplus::Color(
        alpha,
        static_cast<BYTE>(LOTUS_COLOR_R(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_G(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_B(rgb))
    );
}

Gdiplus::Color to_gdip_argb(uint32_t argb) {
    return Gdiplus::Color(
        static_cast<BYTE>(LOTUS_COLOR_A(argb)),
        static_cast<BYTE>(LOTUS_COLOR_R(argb)),
        static_cast<BYTE>(LOTUS_COLOR_G(argb)),
        static_cast<BYTE>(LOTUS_COLOR_B(argb))
    );
}

void draw_icon_pair_preview(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const WinConfig& cfg,
    const LotusThemeTokens& tray_tokens,
    const LotusThemeTokens& app_tokens,
    const Gdiplus::Font& slash_font,
    UINT dpi
) {
    const float rx = static_cast<float>(ui_scale_dip(kControlInnerRadiusDip, dpi));
    draw_rounded_card(g, rc, rx, app_tokens.bg_elevated, app_tokens.border_rgba, 1.0f);

    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    const float icon_sz = static_cast<float>(std::min(ui_scale_dip(16, dpi), std::max(10, h - ui_scale_dip(8, dpi))));
    const float slash_w = static_cast<float>(ui_scale_dip(10, dpi));
    const float gap = static_cast<float>(ui_scale_dip(4, dpi));
    const float total_w = icon_sz * 2.0f + slash_w + gap * 2.0f;
    const float start_x = static_cast<float>(rc.left) + (static_cast<float>(w) - total_w) * 0.5f;
    const float icon_y = static_cast<float>(rc.top) + (static_cast<float>(h) - icon_sz) * 0.5f;

    TrayIconSpec on_spec = make_tray_icon_spec(cfg, tray_tokens, static_cast<int>(icon_sz));
    on_spec.enabled = true;
    TrayIconSpec off_spec = on_spec;
    off_spec.enabled = false;

    draw_tray_icon(g, start_x, icon_y, icon_sz, on_spec);

    Gdiplus::StringFormat fmt_c;
    fmt_c.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt_c.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::SolidBrush slash_b(to_gdip(theme_muted_text_rgb(app_tokens)));
    Gdiplus::RectF slash_rc(start_x + icon_sz + gap, static_cast<float>(rc.top), slash_w, static_cast<float>(h));
    g.DrawString(L"/", -1, &slash_font, slash_rc, &fmt_c, &slash_b);

    draw_tray_icon(g, start_x + icon_sz + gap * 2.0f + slash_w, icon_y, icon_sz, off_spec);
}

} // namespace

MacroValidationResult validate_macro_entry(
    const std::string& raw_key_utf8,
    const std::string& raw_val_utf8,
    LotusLang lang
) {
    std::string k_trim = trim_copy_sw(raw_key_utf8);
    std::string v_trim = trim_copy_sw(raw_val_utf8);
    if (k_trim.empty() || v_trim.empty()) {
        return { MacroValidationStatus::Empty, ui_str(lang, LOTUS_STR_ERR_MACRO_EMPTY) };
    }
    for (unsigned char ch : raw_key_utf8) {
        if (std::isspace(ch) || ch == '=') {
            return { MacroValidationStatus::InvalidKey, ui_str(lang, LOTUS_STR_ERR_MACRO_INVALID) };
        }
    }
    return { MacroValidationStatus::Valid, L"" };
}

std::string format_special_case_entry(const std::string& exe, const AppSpecialCase& sc) {
    AppRule r = AppTracker::rule_from_special_case(sc);
    std::map<std::string, AppRule> single;
    single[exe] = r;
    return AppTracker::serialize_special_cases(single);
}

SettingsLayout compute_settings_layout(
    const WinConfig& cfg,
    const LotusMacroTable& macros,
    bool expanded,
    SettingsTab active_tab,
    const std::string& macro_filter_utf8,
    int macro_scroll,
    int excluded_scroll,
    int special_scroll,
    int selected_macro_idx,
    int selected_excluded_idx,
    int selected_special_idx,
    const std::wstring& macro_error_msg,
    UINT dpi,
    bool macro_hotkey_recording,
    const std::wstring& macro_hotkey_preview,
    const std::wstring& macro_hotkey_feedback,
    bool macro_hotkey_is_error,
    bool macro_hotkey_is_warn
) {
    if (dpi < 96) dpi = 96;
    LotusLang lang = lotus_lang_from_str(cfg.ui_lang.c_str());

    const int width_px = ui_scale_dip(kSettingsWidthDip, dpi);
    const int label_col = ui_scale_dip(kLabelColumnDip, dpi);
    const int pad_x = ui_scale_dip(14, dpi);
    const int pad_y = ui_scale_dip(12, dpi);
    const int row_gap = ui_scale_dip(8, dpi);
    const int col_gap = ui_scale_dip(12, dpi);
    const int inner_w = width_px - pad_x * 2;
    const int ctrl_x = pad_x + label_col + col_gap;
    const int ctrl_w = inner_w - label_col - col_gap;
    const int row_h = ui_scale_dip(28, dpi);
    const int chk_h = ui_scale_dip(24, dpi);
    const int track_pad = ui_scale_dip(2, dpi);
    const int seg_gap = ui_scale_dip(2, dpi);

    SettingsLayout layout;
    layout.width_px = width_px;
    layout.label_col_px = label_col;
    layout.dpi = dpi;
    layout.expanded = expanded;
    layout.active_tab = active_tab;
    layout.macro_hotkey_recording = macro_hotkey_recording;

    auto add_edit = [&](SettingsEditId id, const RECT& frame, bool vis, const std::wstring& cue, bool enabled = true) {
        const int epad_x = ui_scale_dip(8, dpi);
        const int epad_y = ui_scale_dip(5, dpi);
        SettingsEditPlacement ep;
        ep.id = id;
        ep.frame_rect = frame;
        ep.edit_rect = RECT{
            frame.left + epad_x,
            frame.top + epad_y,
            frame.right - epad_x,
            frame.bottom - epad_y
        };
        ep.visible = vis;
        ep.enabled = enabled;
        ep.cue_text = cue;
        layout.edits.push_back(std::move(ep));
    };

    auto add_segmented_row = [&](int row_y,
                                 const std::wstring& row_label,
                                 int count,
                                 const SettingsItemId* ids,
                                 const std::wstring* labels,
                                 const bool* selected_flags,
                                 bool enabled = true,
                                 int custom_row_h = 0) {
        const int h_use = (custom_row_h > 0) ? custom_row_h : row_h;
        RECT track_rc{ ctrl_x, row_y, ctrl_x + ctrl_w, row_y + h_use };
        layout.segmented_tracks.push_back(track_rc);

        const int seg_inner_w = ctrl_w - track_pad * 2;
        const int pw = (seg_inner_w - seg_gap * (count - 1)) / count;
        RECT lbl_rc{ pad_x, row_y, pad_x + label_col, row_y + h_use };

        int px = ctrl_x + track_pad;
        for (int i = 0; i < count; ++i) {
            SettingsItemRect p;
            p.id = ids[i];
            p.kind = SettingsItemKind::SegmentedPill;
            int right_x = (i == count - 1) ? (ctrl_x + ctrl_w - track_pad) : (px + pw);
            p.rect = RECT{ px, row_y + track_pad, right_x, row_y + h_use - track_pad };
            if (i == 0 && !row_label.empty()) {
                p.label_rect = lbl_rc;
                p.has_label = true;
                p.value_text = row_label;
            }
            p.label = labels[i];
            p.selected = selected_flags[i];
            p.enabled = enabled;
            p.muted = !enabled;
            layout.items.push_back(std::move(p));
            px += pw + seg_gap;
        }
    };

    int y = 0;

    // -----------------------------------------------------------------------
    // 1. Flush Header (Monogram L·K + "Lotus Key" + Single Unified Status Toggle)
    // -----------------------------------------------------------------------
    {
        const int hdr_h = ui_scale_dip(52, dpi);
        layout.header_rect = RECT{ 0, y, width_px, y + hdr_h };

        const int icon_sz = ui_scale_dip(24, dpi);
        layout.header_icon_rect = RECT{
            pad_x,
            y + (hdr_h - icon_sz) / 2,
            pad_x + icon_sz,
            y + (hdr_h + icon_sz) / 2
        };

        const int sw_w = ui_scale_dip(198, dpi);
        const int sw_h = ui_scale_dip(28, dpi);
        const int sw_x = width_px - pad_x - sw_w;
        const int sw_y = y + (hdr_h - sw_h) / 2;

        SettingsItemRect sw;
        sw.id = SettingsItemId::HeaderEnableSwitch;
        sw.kind = SettingsItemKind::StatusToggle;
        sw.rect = RECT{ sw_x, sw_y, sw_x + sw_w, sw_y + sw_h };
        sw.checked = cfg.enabled;
        sw.label = ui_str(lang, cfg.enabled ? LOTUS_STR_VN_STATUS_ON : LOTUS_STR_VN_STATUS_OFF);
        layout.items.push_back(std::move(sw));

        y += hdr_h;
        layout.divider_ys.push_back(y);
        y += pad_y;
    }

    // -----------------------------------------------------------------------
    // 2. Essential Rows (Flush directly on bg_surface, exact 108px label column)
    // -----------------------------------------------------------------------
    {
        // Row 1: Kiểu gõ (3 segmented pills in neutral track)
        {
            const SettingsItemId im_ids[3] = {
                SettingsItemId::ImTelex, SettingsItemId::ImVni, SettingsItemId::ImTelexVni
            };
            const std::wstring im_lbls[3] = {
                ui_str(lang, LOTUS_STR_IM_TELEX),
                ui_str(lang, LOTUS_STR_IM_VNI),
                ui_str(lang, LOTUS_STR_IM_TELEX_VNI)
            };
            const bool im_sel[3] = {
                cfg.input_method == LOTUS_IM_TELEX,
                cfg.input_method == LOTUS_IM_VNI,
                cfg.input_method == LOTUS_IM_TELEX_VNI
            };
            add_segmented_row(y, ui_str_clean(lang, LOTUS_STR_LBL_INPUT_METHOD), 3, im_ids, im_lbls, im_sel);
            y += row_h + row_gap;
        }

        // Row 2: Bảng mã (Dropdown)
        {
            SettingsItemRect dd;
            dd.id = SettingsItemId::DropdownCharset;
            dd.kind = SettingsItemKind::Dropdown;
            dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
            dd.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
            dd.has_label = true;
            dd.label = ui_str_clean(lang, LOTUS_STR_LBL_CHARSET);
            dd.value_text = charset_label_sw(lang, cfg.charset);
            layout.items.push_back(std::move(dd));
            y += row_h + row_gap;
        }

        // Row 3: Phím chuyển (Dropdown)
        {
            SettingsItemRect dd;
            dd.id = SettingsItemId::DropdownToggleKey;
            dd.kind = SettingsItemKind::Dropdown;
            dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
            dd.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
            dd.has_label = true;
            dd.label = ui_str_clean(lang, LOTUS_STR_LBL_TOGGLE_KEY);
            dd.value_text = format_shortcut_label(cfg.toggle_shortcut, lang);
            layout.items.push_back(std::move(dd));
            y += row_h + row_gap;
        }

        // Row 4: Biểu tượng (Dropdown + live On/Off preview pair)
        const TrayIconStyle cur_ic_style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
        const bool is_vn_flag = (cur_ic_style == TrayIconStyle::FlagUs ||
                                 cur_ic_style == TrayIconStyle::FlagUk ||
                                 cur_ic_style == TrayIconStyle::FlagE);
        {
            const int pair_w = ui_scale_dip(64, dpi);
            const int pair_gap = ui_scale_dip(8, dpi);
            SettingsItemRect dd;
            dd.id = SettingsItemId::DropdownIconStyle;
            dd.kind = SettingsItemKind::Dropdown;
            dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w - pair_w - pair_gap, y + row_h };
            dd.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
            dd.has_label = true;
            dd.label = ui_str_clean(lang, LOTUS_STR_LBL_ICON_STYLE);
            dd.value_text = icon_style_label_sw(lang, cfg);
            layout.items.push_back(std::move(dd));

            layout.icon_pair_basic_rect = RECT{
                ctrl_x + ctrl_w - pair_w,
                y,
                ctrl_x + ctrl_w,
                y + row_h
            };
            y += row_h + (is_vn_flag ? row_gap : 0);
        }

        // Row 5: Khi tắt gõ Việt (Off-pair dropdown bound to flag_variant when Cờ Việt Nam is selected)
        if (is_vn_flag) {
            SettingsItemRect dd;
            dd.id = SettingsItemId::DropdownOffPair;
            dd.kind = SettingsItemKind::Dropdown;
            dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
            dd.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
            dd.has_label = true;
            dd.label = ui_str_clean(lang, LOTUS_STR_LBL_OFF_PAIR);
            dd.value_text = off_pair_label_sw(lang, cfg.flag_variant);
            layout.items.push_back(std::move(dd));
            y += row_h;
        }

        y += pad_y;
        layout.divider_ys.push_back(y);
    }

    // -----------------------------------------------------------------------
    // 3. Expanded 4 Unnumbered Flush Tabs + Active Tab Panel
    // -----------------------------------------------------------------------
    if (expanded) {
        const int tab_h = ui_scale_dip(34, dpi);
        const int tab_gap = ui_scale_dip(4, dpi);
        const int tab_w = (inner_w - tab_gap * 3) / 4;
        layout.tab_strip_rect = RECT{ 0, y, width_px, y + tab_h };

        struct TabDef {
            SettingsItemId id;
            SettingsTab tab;
            LotusStringId str_id;
        };
        const TabDef tabs[4] = {
            { SettingsItemId::TabRules,  SettingsTab::Rules,  LOTUS_STR_TAB_RULES },
            { SettingsItemId::TabMacros, SettingsTab::Macros, LOTUS_STR_TAB_SHORTCUTS },
            { SettingsItemId::TabApps,   SettingsTab::Apps,   LOTUS_STR_TAB_APPS },
            { SettingsItemId::TabSystem, SettingsTab::System, LOTUS_STR_TAB_SYSTEM }
        };

        int tx = pad_x;
        for (int i = 0; i < 4; ++i) {
            SettingsItemRect tb;
            tb.id = tabs[i].id;
            tb.kind = SettingsItemKind::TabButton;
            tb.rect = RECT{ tx, y, (i == 3) ? (pad_x + inner_w) : (tx + tab_w), y + tab_h };
            tb.selected = (active_tab == tabs[i].tab);
            tb.label = ui_str(lang, tabs[i].str_id);
            layout.items.push_back(std::move(tb));
            tx += tab_w + tab_gap;
        }
        y += tab_h;
        layout.divider_ys.push_back(y);
        y += pad_y;

        if (active_tab == SettingsTab::Rules) {
            // Restore key row (108px label column)
            SettingsItemRect rk;
            rk.id = SettingsItemId::DropdownRestoreKey;
            rk.kind = SettingsItemKind::Dropdown;
            rk.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
            rk.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
            rk.has_label = true;
            rk.label = ui_str_clean(lang, LOTUS_STR_LBL_RESTORE_KEY);
            rk.value_text = restore_key_label_sw(lang, cfg.restore_key_mode);
            layout.items.push_back(std::move(rk));
            y += row_h + ui_scale_dip(8, dpi);

            struct RuleToggle {
                SettingsItemId id;
                bool checked;
                LotusStringId str_id;
            };
            const bool grave_on = (WinConfigManager::to_lower_ascii(cfg.mode_menu_key) != "none");
            const RuleToggle rules[7] = {
                { SettingsItemId::OptFreeTone,   cfg.free_tone_marking,  LOTUS_STR_OPT_FREE_TONE },
                { SettingsItemId::OptModern,     cfg.modern_orthography, LOTUS_STR_OPT_MODERN },
                { SettingsItemId::OptW2u,        cfg.w2u,                LOTUS_STR_OPT_W2U },
                { SettingsItemId::OptBracket,    cfg.bracket_transform,  LOTUS_STR_OPT_BRACKET },
                { SettingsItemId::OptBilingual,  cfg.smart_bilingual,    LOTUS_STR_OPT_BILINGUAL },
                { SettingsItemId::OptQuickTelex, cfg.quick_telex,        LOTUS_STR_OPT_QUICK_TELEX },
                { SettingsItemId::OptGraveMenu,  grave_on,               LOTUS_STR_OPT_GRAVE_MENU }
            };
            for (int i = 0; i < 7; ++i) {
                SettingsItemRect chk;
                chk.id = rules[i].id;
                chk.kind = SettingsItemKind::Checkbox;
                chk.rect = RECT{ pad_x, y, pad_x + inner_w, y + chk_h };
                chk.checked = rules[i].checked;
                chk.label = ui_str(lang, rules[i].str_id);
                layout.items.push_back(std::move(chk));
                y += chk_h + (i < 6 ? ui_scale_dip(2, dpi) : 0);
            }
        } else if (active_tab == SettingsTab::Macros) {
            const bool sub_enabled = cfg.macro_enabled;
            const bool is_hotkey_mode = (cfg.macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY);
            const int m_chk_h = ui_scale_dip(22, dpi);
            const int m_row_h = ui_scale_dip(26, dpi);
            const int m_chip_h = ui_scale_dip(22, dpi);
            const int m_gap = ui_scale_dip(5, dpi);

            // Master switch: Bật gõ tắt
            {
                SettingsItemRect chk;
                chk.id = SettingsItemId::OptMacroEnable;
                chk.kind = SettingsItemKind::Checkbox;
                chk.rect = RECT{ pad_x, y, pad_x + inner_w, y + m_chk_h };
                chk.checked = cfg.macro_enabled;
                chk.label = ui_str(lang, LOTUS_STR_OPT_MACRO_ENABLE);
                layout.items.push_back(std::move(chk));
                y += m_chk_h + ui_scale_dip(4, dpi);
            }

            // Trigger mode segmented row: Tự động | Phím tắt
            {
                const SettingsItemId mode_ids[2] = {
                    SettingsItemId::MacroModeAuto,
                    SettingsItemId::MacroModeHotkey
                };
                const std::wstring mode_lbls[2] = {
                    ui_str(lang, LOTUS_STR_MACRO_MODE_AUTO),
                    ui_str(lang, LOTUS_STR_MACRO_MODE_HOTKEY)
                };
                const bool mode_sel[2] = { !is_hotkey_mode, is_hotkey_mode };
                add_segmented_row(
                    y,
                    ui_str_clean(lang, LOTUS_STR_LBL_MACRO_TRIGGER_MODE),
                    2,
                    mode_ids,
                    mode_lbls,
                    mode_sel,
                    sub_enabled,
                    m_row_h
                );
                y += m_row_h + m_gap;
            }

            if (is_hotkey_mode) {
                const LotusMacroHotkey eff_hk = effective_macro_hotkey_sw(cfg);
                const std::wstring hk_disp = format_macro_hotkey_display_sw(eff_hk);

                // Phím kích hoạt: [MacroHotkeyRecorder] [Đặt lại]
                {
                    const int btn_gap = ui_scale_dip(6, dpi);
                    const int reset_w = ui_scale_dip(62, dpi);
                    const int rec_w = std::max(ui_scale_dip(80, dpi), ctrl_w - reset_w - btn_gap);

                    SettingsItemRect rec;
                    rec.id = SettingsItemId::MacroHotkeyRecorder;
                    rec.kind = SettingsItemKind::HotkeyRecorder;
                    rec.rect = RECT{ ctrl_x, y, ctrl_x + rec_w, y + m_row_h };
                    rec.label_rect = RECT{ pad_x, y, pad_x + label_col, y + m_row_h };
                    rec.has_label = true;
                    rec.enabled = sub_enabled;
                    rec.muted = !sub_enabled;
                    rec.selected = (sub_enabled && macro_hotkey_recording);
                    rec.label = ui_str_clean(lang, LOTUS_STR_LBL_MACRO_TRIGGER_KEY);
                    if (sub_enabled && macro_hotkey_recording) {
                        rec.value_text = !macro_hotkey_preview.empty()
                            ? macro_hotkey_preview
                            : ui_str(lang, LOTUS_STR_MACRO_KEY_RECORDING);
                    } else {
                        rec.value_text = hk_disp;
                    }
                    layout.items.push_back(std::move(rec));

                    SettingsItemRect rst;
                    rst.id = SettingsItemId::BtnMacroHotkeyReset;
                    rst.kind = SettingsItemKind::ActionButton;
                    rst.rect = RECT{ ctrl_x + rec_w + btn_gap, y, ctrl_x + ctrl_w, y + m_row_h };
                    rst.enabled = sub_enabled;
                    rst.muted = !sub_enabled;
                    rst.label = ui_str(lang, LOTUS_STR_BTN_MACRO_KEY_RESET);
                    layout.items.push_back(std::move(rst));

                    y += m_row_h + m_gap;
                }

                // Gợi ý nhanh: [Tab] [Ctrl + Space] [Shift + Space] [Alt + Space] [F2]
                {
                    struct PresetDef {
                        SettingsItemId id;
                        const char* canonical;
                        const wchar_t* label;
                        int weight;
                    };
                    const PresetDef presets[5] = {
                        { SettingsItemId::MacroPresetTab,        "Tab",         L"Tab",           36 },
                        { SettingsItemId::MacroPresetCtrlSpace,  "Ctrl+Space",  L"Ctrl + Space",  78 },
                        { SettingsItemId::MacroPresetShiftSpace, "Shift+Space", L"Shift + Space", 84 },
                        { SettingsItemId::MacroPresetAltSpace,   "Alt+Space",   L"Alt + Space",   70 },
                        { SettingsItemId::MacroPresetF2,         "F2",          L"F2",            28 }
                    };
                    const int chip_gap = ui_scale_dip(4, dpi);
                    const int avail_w = ctrl_w - chip_gap * 4;
                    const int total_weight = 36 + 78 + 84 + 70 + 28;
                    int px = ctrl_x;
                    for (int i = 0; i < 5; ++i) {
                        int cw = (i == 4)
                            ? ((ctrl_x + ctrl_w) - px)
                            : MulDiv(avail_w, presets[i].weight, total_weight);
                        SettingsItemRect chip;
                        chip.id = presets[i].id;
                        chip.kind = SettingsItemKind::ActionButton;
                        chip.rect = RECT{ px, y, px + cw, y + m_chip_h };
                        if (i == 0) {
                            chip.label_rect = RECT{ pad_x, y, pad_x + label_col, y + m_chip_h };
                            chip.has_label = true;
                            chip.value_text = ui_str_clean(lang, LOTUS_STR_LBL_MACRO_KEY_PRESETS);
                        }
                        chip.label = presets[i].label;
                        chip.selected = macro_hotkey_matches_preset_sw(eff_hk, presets[i].canonical);
                        chip.enabled = sub_enabled;
                        chip.muted = !sub_enabled;
                        layout.items.push_back(std::move(chip));
                        px += cw + chip_gap;
                    }
                    y += m_chip_h + m_gap;
                }

                // Inline helper / warning / error feedback
                layout.macro_hotkey_is_error = macro_hotkey_is_error;
                layout.macro_hotkey_is_warn = (!macro_hotkey_is_error && macro_hotkey_is_warn);
                layout.macro_hotkey_hint_text = !macro_hotkey_feedback.empty()
                    ? macro_hotkey_feedback
                    : ui_str(lang, LOTUS_STR_HINT_MACRO_HOTKEY);
                const int hint_h = (layout.macro_hotkey_is_error || layout.macro_hotkey_is_warn)
                    ? ui_scale_dip(26, dpi)
                    : ui_scale_dip(18, dpi);
                layout.macro_hotkey_hint_rect = RECT{ pad_x, y, pad_x + inner_w, y + hint_h };
                y += hint_h + m_gap;
            } else {
                layout.macro_hotkey_is_error = false;
                layout.macro_hotkey_is_warn = false;
                layout.macro_hotkey_hint_text = ui_str(lang, LOTUS_STR_HINT_MACRO_AUTO);
                const int hint_h = ui_scale_dip(18, dpi);
                layout.macro_hotkey_hint_rect = RECT{ pad_x, y, pad_x + inner_w, y + hint_h };
                y += hint_h + m_gap;
            }

            layout.divider_ys.push_back(y);
            y += ui_scale_dip(6, dpi);

            // Secondary options: Tự động viết hoa / Gõ tắt cả khi tắt tiếng Việt
            {
                const SettingsItemId sec_ids[2] = { SettingsItemId::OptMacroCap, SettingsItemId::OptMacroOff };
                const bool sec_chk[2] = { cfg.auto_capitalize_macro, cfg.macro_in_off_mode };
                const LotusStringId sec_str[2] = { LOTUS_STR_OPT_MACRO_CAP, LOTUS_STR_OPT_MACRO_OFF };
                for (int i = 0; i < 2; ++i) {
                    SettingsItemRect chk;
                    chk.id = sec_ids[i];
                    chk.kind = SettingsItemKind::Checkbox;
                    chk.rect = RECT{ pad_x, y, pad_x + inner_w, y + m_chk_h };
                    chk.checked = sec_chk[i];
                    chk.enabled = sub_enabled;
                    chk.muted = !sub_enabled;
                    chk.label = ui_str(lang, sec_str[i]);
                    layout.items.push_back(std::move(chk));
                    y += m_chk_h + (i == 0 ? ui_scale_dip(2, dpi) : ui_scale_dip(4, dpi));
                }
            }

            // Search box
            add_edit(
                SettingsEditId::MacroSearch,
                RECT{ pad_x, y, pad_x + inner_w, y + m_row_h },
                true,
                ui_str(lang, LOTUS_STR_PH_MACRO_SEARCH),
                sub_enabled
            );
            y += m_row_h + m_gap;

            // Key + Val + Add/Del buttons
            {
                const int key_w = ui_scale_dip(84, dpi);
                const int btn_add_w = ui_scale_dip(84, dpi);
                const int btn_del_w = ui_scale_dip(48, dpi);
                const int g = ui_scale_dip(4, dpi);
                const int val_x = pad_x + key_w + g;
                const int val_w = inner_w - key_w - btn_add_w - btn_del_w - g * 3;

                add_edit(
                    SettingsEditId::MacroKey,
                    RECT{ pad_x, y, pad_x + key_w, y + m_row_h },
                    true,
                    ui_str(lang, LOTUS_STR_PH_MACRO_KEY),
                    sub_enabled
                );
                add_edit(
                    SettingsEditId::MacroVal,
                    RECT{ val_x, y, val_x + val_w, y + m_row_h },
                    true,
                    ui_str(lang, LOTUS_STR_PH_MACRO_VAL),
                    sub_enabled
                );

                SettingsItemRect add_b;
                add_b.id = SettingsItemId::BtnMacroAdd;
                add_b.kind = SettingsItemKind::ActionButton;
                add_b.rect = RECT{ val_x + val_w + g, y, val_x + val_w + g + btn_add_w, y + m_row_h };
                add_b.primary_accent = false;
                add_b.enabled = sub_enabled;
                add_b.muted = !sub_enabled;
                add_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_ADD);
                layout.items.push_back(std::move(add_b));

                SettingsItemRect del_b;
                del_b.id = SettingsItemId::BtnMacroDel;
                del_b.kind = SettingsItemKind::ActionButton;
                del_b.rect = RECT{ pad_x + inner_w - btn_del_w, y, pad_x + inner_w, y + m_row_h };
                del_b.enabled = sub_enabled && (selected_macro_idx >= 0 && static_cast<size_t>(selected_macro_idx) < macros.count);
                del_b.interactive = del_b.enabled;
                del_b.muted = !sub_enabled;
                del_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_DEL);
                layout.items.push_back(std::move(del_b));

                y += m_row_h + m_gap;
            }

            if (!macro_error_msg.empty()) {
                const int err_h = ui_scale_dip(22, dpi);
                layout.macro_error_rect = RECT{ pad_x, y, pad_x + inner_w, y + err_h };
                y += err_h + m_gap;
            }

            // Filtered macro list (up to kMacroListVisibleRows visible rows)
            const std::string macro_filter_lower = WinConfigManager::to_lower_ascii(macro_filter_utf8);
            for (size_t i = 0; i < macros.count && i < LOTUS_MAX_MACROS; ++i) {
                if (macro_filter_lower.empty() ||
                    contains_ci_lower_needle_sw(macros.entries[i].key, macro_filter_lower) ||
                    contains_ci_lower_needle_sw(macros.entries[i].val, macro_filter_lower)) {
                    layout.filtered_macro_indices.push_back(static_cast<int>(i));
                }
            }

            const int list_row_h = ui_scale_dip(21, dpi);
            const int vis_rows = kMacroListVisibleRows;
            const int list_h = list_row_h * vis_rows + ui_scale_dip(4, dpi);
            layout.macro_list_rect = RECT{ pad_x, y, pad_x + inner_w, y + list_h };

            const int total = static_cast<int>(layout.filtered_macro_indices.size());
            const int max_scroll = std::max(0, total - vis_rows);
            const int scroll = std::max(0, std::min(macro_scroll, max_scroll));
            for (int r = 0; r < vis_rows && (scroll + r) < total; ++r) {
                int m_idx = layout.filtered_macro_indices[static_cast<size_t>(scroll + r)];
                SettingsItemRect row;
                row.id = SettingsItemId::MacroRow;
                row.kind = SettingsItemKind::ListRow;
                row.rect = RECT{
                    layout.macro_list_rect.left + ui_scale_dip(2, dpi),
                    layout.macro_list_rect.top + ui_scale_dip(2, dpi) + r * list_row_h,
                    layout.macro_list_rect.right - ui_scale_dip(2, dpi),
                    layout.macro_list_rect.top + ui_scale_dip(2, dpi) + (r + 1) * list_row_h
                };
                row.extra_index = m_idx;
                row.selected = (m_idx == selected_macro_idx);
                row.enabled = sub_enabled;
                row.muted = !sub_enabled;
                row.label = utf8_to_wstring(macros.entries[m_idx].key);
                row.value_text = utf8_to_wstring(macros.entries[m_idx].val);
                layout.items.push_back(std::move(row));
            }
            y += list_h + m_gap;

            // Macro Import / Export row
            {
                const int g = ui_scale_dip(6, dpi);
                const int btn_w = (inner_w - g) / 2;

                SettingsItemRect imp_b;
                imp_b.id = SettingsItemId::BtnMacroImport;
                imp_b.kind = SettingsItemKind::ActionButton;
                imp_b.rect = RECT{ pad_x, y, pad_x + btn_w, y + m_row_h };
                imp_b.enabled = sub_enabled;
                imp_b.muted = !sub_enabled;
                imp_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_IMPORT);
                layout.items.push_back(std::move(imp_b));

                SettingsItemRect exp_b;
                exp_b.id = SettingsItemId::BtnMacroExport;
                exp_b.kind = SettingsItemKind::ActionButton;
                exp_b.rect = RECT{ pad_x + btn_w + g, y, pad_x + inner_w, y + m_row_h };
                exp_b.enabled = sub_enabled && (macros.count > 0);
                exp_b.interactive = exp_b.enabled;
                exp_b.muted = !sub_enabled;
                exp_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_EXPORT);
                layout.items.push_back(std::move(exp_b));

                y += m_row_h;
            }
        } else if (active_tab == SettingsTab::Apps) {
            {
                SettingsItemRect papp;
                papp.id = SettingsItemId::OptPerApp;
                papp.kind = SettingsItemKind::Checkbox;
                papp.rect = RECT{ pad_x, y, pad_x + inner_w, y + chk_h };
                papp.checked = cfg.per_app_remember;
                papp.label = ui_str(lang, LOTUS_STR_OPT_PER_APP);
                layout.items.push_back(std::move(papp));
                y += chk_h + ui_scale_dip(2, dpi);

                SettingsItemRect durl;
                durl.id = SettingsItemId::OptDisableUrl;
                durl.kind = SettingsItemKind::Checkbox;
                durl.rect = RECT{ pad_x, y, pad_x + inner_w, y + chk_h };
                durl.checked = cfg.auto_disable_url_bar;
                durl.label = ui_str(lang, LOTUS_STR_OPT_DISABLE_URL);
                layout.items.push_back(std::move(durl));
                y += chk_h + ui_scale_dip(8, dpi);
                layout.divider_ys.push_back(y);
                y += ui_scale_dip(8, dpi);
            }

            // Excluded apps input + buttons + list
            {
                const int g = ui_scale_dip(4, dpi);
                const int btn_w = ui_scale_dip(58, dpi);
                const int in_w = inner_w - btn_w * 2 - g * 2;
                add_edit(
                    SettingsEditId::ExcludedAppInput,
                    RECT{ pad_x, y, pad_x + in_w, y + row_h },
                    true,
                    ui_str(lang, LOTUS_STR_PH_APP_EXCLUDE)
                );

                SettingsItemRect add_b;
                add_b.id = SettingsItemId::BtnExcludedAdd;
                add_b.kind = SettingsItemKind::ActionButton;
                add_b.rect = RECT{ pad_x + in_w + g, y, pad_x + in_w + g + btn_w, y + row_h };
                add_b.primary_accent = false;
                add_b.label = ui_str(lang, LOTUS_STR_BTN_APP_ADD);
                layout.items.push_back(std::move(add_b));

                SettingsItemRect del_b;
                del_b.id = SettingsItemId::BtnExcludedDel;
                del_b.kind = SettingsItemKind::ActionButton;
                del_b.rect = RECT{ pad_x + inner_w - btn_w, y, pad_x + inner_w, y + row_h };
                del_b.enabled = (selected_excluded_idx >= 0 &&
                                 static_cast<size_t>(selected_excluded_idx) < cfg.excluded_apps.size());
                del_b.interactive = del_b.enabled;
                del_b.label = ui_str(lang, LOTUS_STR_BTN_APP_DEL);
                layout.items.push_back(std::move(del_b));
                y += row_h + ui_scale_dip(5, dpi);

                const int list_row_h = ui_scale_dip(21, dpi);
                const int vis_rows = 3;
                const int list_h = list_row_h * vis_rows + ui_scale_dip(4, dpi);
                layout.excluded_list_rect = RECT{ pad_x, y, pad_x + inner_w, y + list_h };

                const int total = static_cast<int>(cfg.excluded_apps.size());
                const int scroll = std::max(0, std::min(excluded_scroll, std::max(0, total - vis_rows)));
                for (int r = 0; r < vis_rows && (scroll + r) < total; ++r) {
                    int idx = scroll + r;
                    SettingsItemRect row;
                    row.id = SettingsItemId::ExcludedAppRow;
                    row.kind = SettingsItemKind::ListRow;
                    row.rect = RECT{
                        layout.excluded_list_rect.left + ui_scale_dip(2, dpi),
                        layout.excluded_list_rect.top + ui_scale_dip(2, dpi) + r * list_row_h,
                        layout.excluded_list_rect.right - ui_scale_dip(2, dpi),
                        layout.excluded_list_rect.top + ui_scale_dip(2, dpi) + (r + 1) * list_row_h
                    };
                    row.extra_index = idx;
                    row.selected = (idx == selected_excluded_idx);
                    row.label = utf8_to_wstring(cfg.excluded_apps[static_cast<size_t>(idx)]);
                    layout.items.push_back(std::move(row));
                }
                y += list_h + ui_scale_dip(8, dpi);
            }

            // Special cases input + buttons + list
            {
                const int g = ui_scale_dip(4, dpi);
                const int btn_w = ui_scale_dip(58, dpi);
                const int in_w = inner_w - btn_w * 2 - g * 2;
                add_edit(
                    SettingsEditId::SpecialCaseInput,
                    RECT{ pad_x, y, pad_x + in_w, y + row_h },
                    true,
                    str_special_case_ph(lang)
                );

                SettingsItemRect add_b;
                add_b.id = SettingsItemId::BtnSpecialAdd;
                add_b.kind = SettingsItemKind::ActionButton;
                add_b.rect = RECT{ pad_x + in_w + g, y, pad_x + in_w + g + btn_w, y + row_h };
                add_b.primary_accent = false;
                add_b.label = ui_str(lang, LOTUS_STR_BTN_APP_ADD);
                layout.items.push_back(std::move(add_b));

                SettingsItemRect del_b;
                del_b.id = SettingsItemId::BtnSpecialDel;
                del_b.kind = SettingsItemKind::ActionButton;
                del_b.rect = RECT{ pad_x + inner_w - btn_w, y, pad_x + inner_w, y + row_h };
                del_b.enabled = (selected_special_idx >= 0 &&
                                 static_cast<size_t>(selected_special_idx) < cfg.special_cases.size());
                del_b.interactive = del_b.enabled;
                del_b.label = ui_str(lang, LOTUS_STR_BTN_APP_DEL);
                layout.items.push_back(std::move(del_b));
                y += row_h + ui_scale_dip(5, dpi);

                for (const auto& kv : cfg.special_cases) {
                    layout.special_case_keys.push_back(kv.first);
                }

                const int list_row_h = ui_scale_dip(21, dpi);
                const int vis_rows = 2;
                const int list_h = list_row_h * vis_rows + ui_scale_dip(4, dpi);
                layout.special_list_rect = RECT{ pad_x, y, pad_x + inner_w, y + list_h };

                const int total = static_cast<int>(layout.special_case_keys.size());
                const int scroll = std::max(0, std::min(special_scroll, std::max(0, total - vis_rows)));
                for (int r = 0; r < vis_rows && (scroll + r) < total; ++r) {
                    int idx = scroll + r;
                    const std::string& exe = layout.special_case_keys[static_cast<size_t>(idx)];
                    const auto it = cfg.special_cases.find(exe);
                    std::string formatted = (it != cfg.special_cases.end())
                        ? format_special_case_entry(exe, it->second)
                        : exe;

                    SettingsItemRect row;
                    row.id = SettingsItemId::SpecialCaseRow;
                    row.kind = SettingsItemKind::ListRow;
                    row.rect = RECT{
                        layout.special_list_rect.left + ui_scale_dip(2, dpi),
                        layout.special_list_rect.top + ui_scale_dip(2, dpi) + r * list_row_h,
                        layout.special_list_rect.right - ui_scale_dip(2, dpi),
                        layout.special_list_rect.top + ui_scale_dip(2, dpi) + (r + 1) * list_row_h
                    };
                    row.extra_index = idx;
                    row.selected = (idx == selected_special_idx);
                    row.label = utf8_to_wstring(formatted);
                    layout.items.push_back(std::move(row));
                }
                y += list_h;
            }
        } else {
            // Tab 4: System & Appearance
            {
                const SettingsItemId l_ids[2] = { SettingsItemId::SysLangVi, SettingsItemId::SysLangEn };
                const std::wstring l_lbls[2] = { ui_str(lang, LOTUS_STR_LANG_VI), ui_str(lang, LOTUS_STR_LANG_EN) };
                const bool l_sel[2] = { lang == LOTUS_LANG_VI, lang == LOTUS_LANG_EN };
                add_segmented_row(y, ui_str_clean(lang, LOTUS_STR_UI_LANG_LABEL), 2, l_ids, l_lbls, l_sel);
                y += row_h + row_gap;
            }

            {
                const SettingsItemId t_ids[3] = {
                    SettingsItemId::ThemeAuto, SettingsItemId::ThemeDark, SettingsItemId::ThemeLight
                };
                const std::wstring t_lbls[3] = {
                    ui_str(lang, LOTUS_STR_THEME_AUTO),
                    ui_str(lang, LOTUS_STR_THEME_DARK),
                    ui_str(lang, LOTUS_STR_THEME_LIGHT)
                };
                const bool t_sel[3] = {
                    cfg.theme.theme == LOTUS_THEME_AUTO,
                    cfg.theme.theme == LOTUS_THEME_DARK,
                    cfg.theme.theme == LOTUS_THEME_LIGHT
                };
                add_segmented_row(y, ui_str_clean(lang, LOTUS_STR_LBL_THEME), 3, t_ids, t_lbls, t_sel);
                y += row_h + row_gap;
            }

            {
                const SettingsItemId a_ids[3] = {
                    SettingsItemId::AccentSystem, SettingsItemId::AccentLotus, SettingsItemId::AccentCustom
                };
                const std::wstring a_lbls[3] = {
                    ui_str(lang, LOTUS_STR_ACCENT_SYSTEM),
                    ui_str(lang, LOTUS_STR_ACCENT_LOTUS),
                    ui_str(lang, LOTUS_STR_ACCENT_CUSTOM)
                };
                const bool a_sel[3] = {
                    cfg.theme.accent_source == LOTUS_ACCENT_SYSTEM,
                    cfg.theme.accent_source == LOTUS_ACCENT_LOTUS,
                    cfg.theme.accent_source == LOTUS_ACCENT_CUSTOM
                };
                add_segmented_row(y, ui_str_clean(lang, LOTUS_STR_LBL_ACCENT_SOURCE), 3, a_ids, a_lbls, a_sel);
                y += row_h + row_gap;
            }

            // Custom Accent Hex + Swatch / ChooseColorW picker row (108px label col)
            {
                const int sw_w = ui_scale_dip(32, dpi);
                const int pick_w = ui_scale_dip(74, dpi);
                const int g = ui_scale_dip(6, dpi);

                SettingsItemRect swatch;
                swatch.id = SettingsItemId::BtnAccentPicker;
                swatch.kind = SettingsItemKind::ColorSwatch;
                swatch.rect = RECT{ ctrl_x, y, ctrl_x + sw_w, y + row_h };
                swatch.label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
                swatch.has_label = true;
                swatch.value_text = ui_str_clean(lang, LOTUS_STR_LBL_ACCENT_CUSTOM);
                layout.items.push_back(std::move(swatch));
                layout.accent_swatch_rect = RECT{ ctrl_x, y, ctrl_x + sw_w, y + row_h };

                add_edit(
                    SettingsEditId::AccentHexInput,
                    RECT{ ctrl_x + sw_w + g, y, ctrl_x + ctrl_w - pick_w - g, y + row_h },
                    true,
                    L"#D81B60"
                );

                SettingsItemRect pick_btn;
                pick_btn.id = SettingsItemId::BtnAccentPicker;
                pick_btn.kind = SettingsItemKind::ActionButton;
                pick_btn.rect = RECT{ ctrl_x + ctrl_w - pick_w, y, ctrl_x + ctrl_w, y + row_h };
                pick_btn.label = str_pick_color_btn(lang);
                layout.items.push_back(std::move(pick_btn));

                y += row_h + row_gap;
            }

            // Surface style row (108px label col)
            {
                const SettingsItemId s_ids[2] = { SettingsItemId::SurfaceAdaptive, SettingsItemId::SurfaceSolid };
                const std::wstring s_lbls[2] = {
                    ui_str(lang, LOTUS_STR_SURFACE_ADAPTIVE),
                    ui_str(lang, LOTUS_STR_SURFACE_SOLID)
                };
                const bool s_sel[2] = {
                    cfg.theme.surface_style != LOTUS_SURFACE_SOLID,
                    cfg.theme.surface_style == LOTUS_SURFACE_SOLID
                };
                add_segmented_row(y, ui_str_clean(lang, LOTUS_STR_LBL_SURFACE_STYLE), 2, s_ids, s_lbls, s_sel);
                y += row_h + row_gap;
            }

            // Tint badge icon + live On/Off tray icon pair preview
            {
                const int pair_w = ui_scale_dip(64, dpi);
                const int pair_gap = ui_scale_dip(8, dpi);
                SettingsItemRect tint;
                tint.id = SettingsItemId::OptTintTray;
                tint.kind = SettingsItemKind::Checkbox;
                tint.rect = RECT{ pad_x, y, pad_x + inner_w - pair_w - pair_gap, y + row_h };
                tint.checked = cfg.theme.tint_badge_icon;
                tint.label = ui_str(lang, LOTUS_STR_OPT_TINT_TRAY);
                layout.items.push_back(std::move(tint));

                layout.icon_pair_system_rect = RECT{
                    pad_x + inner_w - pair_w,
                    y,
                    pad_x + inner_w,
                    y + row_h
                };
                y += row_h + ui_scale_dip(6, dpi);
                layout.divider_ys.push_back(y);
                y += ui_scale_dip(6, dpi);
            }

            // System & compatibility switches (2-column compact rows)
            {
                const int col_w = (inner_w - ui_scale_dip(12, dpi)) / 2;
                const int col2_x = pad_x + col_w + ui_scale_dip(12, dpi);

                SettingsItemRect auto_c;
                auto_c.id = SettingsItemId::OptAutostart;
                auto_c.kind = SettingsItemKind::Checkbox;
                auto_c.rect = RECT{ pad_x, y, pad_x + col_w, y + chk_h };
                auto_c.checked = cfg.autostart;
                auto_c.label = ui_str(lang, LOTUS_STR_OPT_AUTOSTART_WIN);
                layout.items.push_back(std::move(auto_c));

                SettingsItemRect snd_c;
                snd_c.id = SettingsItemId::OptSound;
                snd_c.kind = SettingsItemKind::Checkbox;
                snd_c.rect = RECT{ col2_x, y, pad_x + inner_w, y + chk_h };
                snd_c.checked = cfg.sound_enabled;
                snd_c.label = ui_str(lang, LOTUS_STR_OPT_SOUND_ENABLED);
                layout.items.push_back(std::move(snd_c));
                y += chk_h + ui_scale_dip(3, dpi);

                SettingsItemRect adm_c;
                adm_c.id = SettingsItemId::OptRunAdmin;
                adm_c.kind = SettingsItemKind::Checkbox;
                adm_c.rect = RECT{ pad_x, y, pad_x + col_w, y + chk_h };
                adm_c.checked = cfg.run_as_admin;
                adm_c.label = ui_str(lang, LOTUS_STR_OPT_RUN_AS_ADMIN);
                layout.items.push_back(std::move(adm_c));

                SettingsItemRect ime_c;
                ime_c.id = SettingsItemId::OptUseIme;
                ime_c.kind = SettingsItemKind::Checkbox;
                ime_c.rect = RECT{ col2_x, y, pad_x + inner_w, y + chk_h };
                ime_c.checked = cfg.use_ime;
                ime_c.label = ui_str(lang, LOTUS_STR_OPT_USE_IME);
                layout.items.push_back(std::move(ime_c));
                y += chk_h + ui_scale_dip(3, dpi);

                const int sub_indent = ui_scale_dip(10, dpi);
                SettingsItemRect br_c;
                br_c.id = SettingsItemId::OptImeBrowser;
                br_c.kind = SettingsItemKind::Checkbox;
                br_c.rect = RECT{ pad_x + sub_indent, y, pad_x + col_w, y + chk_h };
                br_c.checked = cfg.ime_browser;
                br_c.enabled = cfg.use_ime;
                br_c.muted = !cfg.use_ime;
                br_c.label = ui_str(lang, LOTUS_STR_OPT_IME_BROWSER);
                layout.items.push_back(std::move(br_c));

                SettingsItemRect uwp_c;
                uwp_c.id = SettingsItemId::OptImeUwp;
                uwp_c.kind = SettingsItemKind::Checkbox;
                uwp_c.rect = RECT{ col2_x, y, pad_x + inner_w, y + chk_h };
                uwp_c.checked = cfg.ime_uwp;
                uwp_c.enabled = cfg.use_ime;
                uwp_c.muted = !cfg.use_ime;
                uwp_c.label = ui_str(lang, LOTUS_STR_OPT_IME_UWP);
                layout.items.push_back(std::move(uwp_c));
                y += chk_h;
            }
        }

        y += pad_y;
        layout.divider_ys.push_back(y);
    }

    // -----------------------------------------------------------------------
    // 4. Clean 3-Control Footer (Converter left; Reset + Expand/Collapse right)
    // -----------------------------------------------------------------------
    {
        const int foot_h = ui_scale_dip(44, dpi);
        const int btn_h = ui_scale_dip(26, dpi);
        const int btn_y = y + (foot_h - btn_h) / 2;
        const int btn_gap = ui_scale_dip(8, dpi);
        const int conv_w = ui_scale_dip(98, dpi);
        const int reset_w = ui_scale_dip(84, dpi);
        const int exp_w = ui_scale_dip(96, dpi);

        layout.footer_rect = RECT{ 0, y, width_px, y + foot_h };

        SettingsItemRect conv_btn;
        conv_btn.id = SettingsItemId::BtnOpenConverter;
        conv_btn.kind = SettingsItemKind::ActionButton;
        conv_btn.rect = RECT{ pad_x, btn_y, pad_x + conv_w, btn_y + btn_h };
        conv_btn.label = ui_str(lang, LOTUS_STR_BTN_CONVERTER);
        layout.items.push_back(std::move(conv_btn));

        SettingsItemRect exp_btn;
        exp_btn.id = SettingsItemId::BtnToggleExpand;
        exp_btn.kind = SettingsItemKind::ExpandToggle;
        exp_btn.rect = RECT{ pad_x + inner_w - exp_w, btn_y, pad_x + inner_w, btn_y + btn_h };
        exp_btn.checked = expanded;
        exp_btn.label = str_expand_label(lang, expanded);
        layout.items.push_back(std::move(exp_btn));

        SettingsItemRect rst_btn;
        rst_btn.id = SettingsItemId::BtnResetDefaults;
        rst_btn.kind = SettingsItemKind::ActionButton;
        rst_btn.rect = RECT{
            pad_x + inner_w - exp_w - btn_gap - reset_w,
            btn_y,
            pad_x + inner_w - exp_w - btn_gap,
            btn_y + btn_h
        };
        rst_btn.label = ui_str(lang, LOTUS_STR_BTN_RESET);
        layout.items.push_back(std::move(rst_btn));

        y += foot_h;
    }

    layout.height_px = y;
    return layout;
}

int hit_test_settings(const SettingsLayout& layout, POINT client_pt) {
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const auto& item = layout.items[i];
        if (!item.interactive || !item.enabled) continue;
        if (PtInRect(&item.rect, client_pt) != FALSE) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// SettingsWindow
// ---------------------------------------------------------------------------

SettingsWindow::~SettingsWindow() {
    destroy();
}

bool SettingsWindow::create(HINSTANCE hinstance, HWND owner_hwnd) {
    if (hwnd_) return true;
    hinstance_ = hinstance ? hinstance : GetModuleHandleW(nullptr);
    owner_hwnd_ = owner_hwnd;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = SettingsWindow::window_proc;
    wc.hInstance = hinstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    hwnd_ = CreateWindowExW(
        0,
        kSettingsClassName,
        ui_str(lang, LOTUS_STR_SETTINGS_TITLE).c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, kSettingsWidthDip, 360,
        owner_hwnd_,
        nullptr,
        hinstance_,
        this
    );
    if (!hwnd_) return false;

    create_child_edits();
    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    apply_chrome();
    return true;
}

void SettingsWindow::destroy() {
    cancel_macro_hotkey_recording(false);
    a11y_slot_.detach();
    dropdown_.dismiss();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
    }
    backbuffer_.release();
    font_cache_.release();
    destroy_window_app_icons(app_icon_big_, app_icon_small_);
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
    if (edit_bg_brush_) {
        DeleteObject(edit_bg_brush_);
        edit_bg_brush_ = nullptr;
    }
    for (int i = 0; i < 6; ++i) {
        edit_ctrls_[i] = nullptr;
        orig_edit_procs_[i] = nullptr;
    }
}

void SettingsWindow::create_child_edits() {
    if (!hwnd_) return;
    DWORD style = WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL;
    for (int i = 0; i < 6; ++i) {
        edit_ctrls_[i] = CreateWindowExW(
            0, L"EDIT", L"", style,
            0, 0, 80, 20,
            hwnd_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditBaseId + i)),
            hinstance_,
            nullptr
        );
        if (edit_ctrls_[i]) {
            SetPropW(edit_ctrls_[i], L"LotusSettingsWnd", this);
            SetPropW(edit_ctrls_[i], L"LotusEditIdx", reinterpret_cast<HANDLE>(static_cast<INT_PTR>(i)));
            orig_edit_procs_[i] = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(
                    edit_ctrls_[i],
                    GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(edit_subclass_proc)
                )
            );
        }
    }
    update_edit_styles_and_fonts();
}

void SettingsWindow::update_edit_styles_and_fonts() {
    if (has_last_edit_style_ &&
        last_edit_font_dpi_ == dpi_ &&
        last_edit_bg_rgb_ == app_tokens_.bg_input &&
        last_edit_dark_ == app_tokens_.is_dark) {
        return;
    }

    if (!has_last_edit_style_ || last_edit_font_dpi_ != dpi_ || !edit_font_) {
        if (edit_font_) {
            DeleteObject(edit_font_);
            edit_font_ = nullptr;
        }
        edit_font_ = CreateFontW(
            -ui_scale_dip(12, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );
    }
    if (!has_last_edit_style_ || last_edit_bg_rgb_ != app_tokens_.bg_input || !edit_bg_brush_) {
        if (edit_bg_brush_) {
            DeleteObject(edit_bg_brush_);
        }
        edit_bg_brush_ = create_theme_brush(app_tokens_.bg_input);
    }

    for (int i = 0; i < 6; ++i) {
        HWND ed = edit_ctrls_[i];
        if (!ed) continue;
        if (edit_font_ && (!has_last_edit_style_ || last_edit_font_dpi_ != dpi_)) {
            SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        }
        if (!has_last_edit_style_ || last_edit_dark_ != app_tokens_.is_dark) {
            apply_dark_mode_to_child_control(ed, app_tokens_.is_dark);
        }
        InvalidateRect(ed, nullptr, TRUE);
    }

    last_edit_font_dpi_ = dpi_;
    last_edit_bg_rgb_ = app_tokens_.bg_input;
    last_edit_dark_ = app_tokens_.is_dark;
    has_last_edit_style_ = true;
}

void SettingsWindow::sync_edit_placements_and_cues() {
    bool seen[6] = { false, false, false, false, false, false };
    for (const auto& ep : layout_.edits) {
        int idx = static_cast<int>(ep.id);
        if (idx < 0 || idx >= 6) continue;
        seen[idx] = ep.visible;
        HWND ed = edit_ctrls_[idx];
        if (!ed) continue;
        if (ep.visible) {
            SetWindowPos(
                ed,
                nullptr,
                ep.edit_rect.left,
                ep.edit_rect.top,
                std::max(10, static_cast<int>(ep.edit_rect.right - ep.edit_rect.left)),
                std::max(10, static_cast<int>(ep.edit_rect.bottom - ep.edit_rect.top)),
                SWP_NOZORDER | SWP_NOACTIVATE
            );
            EnableWindow(ed, ep.enabled ? TRUE : FALSE);
            SendMessageW(ed, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(ep.cue_text.c_str()));
            ShowWindow(ed, SW_SHOW);
        } else {
            ShowWindow(ed, SW_HIDE);
        }
    }
    for (int i = 0; i < 6; ++i) {
        if (!seen[i] && edit_ctrls_[i]) {
            ShowWindow(edit_ctrls_[i], SW_HIDE);
        }
    }
}

void SettingsWindow::sync_hex_edit_from_config() {
    HWND hex_ed = edit_ctrls_[static_cast<int>(SettingsEditId::AccentHexInput)];
    if (!hex_ed) return;
    char buf[16] = "#D81B60";
    lotus_theme_format_hex(cfg_.theme.accent_custom_rgb, buf, sizeof(buf));
    suppress_edit_events_ = true;
    set_edit_utf8(hex_ed, buf);
    suppress_edit_events_ = false;
}

void SettingsWindow::set_config_dir(const std::string& dir_utf8) {
    config_dir_ = dir_utf8;
}

void SettingsWindow::set_callbacks(SettingsCallbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

void SettingsWindow::show(
    const WinConfig& cfg,
    const LotusMacroTable& macros,
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens,
    UINT dpi
) {
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    macros_ = macros;
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    dpi_ = (dpi >= 96) ? dpi : 96;
    expanded_ = !cfg_.compact_mode;
    macro_error_.clear();
    cancel_macro_hotkey_recording(false);
    sync_macro_hotkey_warning_from_config();

    if (!hwnd_ && !create(hinstance_, owner_hwnd_)) return;

    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    SetWindowTextW(hwnd_, ui_str(lang, LOTUS_STR_SETTINGS_TITLE).c_str());
    update_edit_styles_and_fonts();
    sync_hex_edit_from_config();
    rebuild_layout_and_resize();
    apply_chrome();

    if (!IsWindowVisible(hwnd_)) {
        RECT rc{};
        GetWindowRect(hwnd_, &rc);
        RECT wa = get_monitor_work_area_for_window(hwnd_);
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        int cx = wa.left + ((wa.right - wa.left) - w) / 2;
        int cy = wa.top + ((wa.bottom - wa.top) - h) / 2;
        RECT clamped = clamp_rect_to_work_area(cx, cy, w, h, wa);
        SetWindowPos(hwnd_, nullptr, clamped.left, clamped.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    ShowWindow(hwnd_, SW_SHOW);
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    }
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::hide() {
    cancel_macro_hotkey_recording(true);
    dropdown_.dismiss();
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
    backbuffer_.release();
}

bool SettingsWindow::is_visible() const {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void SettingsWindow::update_state(
    const WinConfig& cfg,
    const LotusMacroTable& macros,
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens
) {
    bool lang_changed = (WinConfigManager::to_lower_ascii(cfg_.ui_lang) != WinConfigManager::to_lower_ascii(cfg.ui_lang));
    bool theme_changed = (app_tokens_.is_dark != app_tokens.is_dark) ||
                         (app_tokens_.bg_window != app_tokens.bg_window) ||
                         (app_tokens_.bg_input != app_tokens.bg_input) ||
                         (app_tokens_.text_primary != app_tokens.text_primary) ||
                         (app_tokens_.accent_solid != app_tokens.accent_solid) ||
                         (cfg_.theme.surface_style != cfg.theme.surface_style);
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    macros_ = macros;
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    expanded_ = !cfg_.compact_mode;
    if (!cfg_.macro_enabled || cfg_.macro_trigger_mode != LOTUS_MACRO_TRIGGER_HOTKEY || !expanded_) {
        cancel_macro_hotkey_recording(false);
    }
    if (!macro_hotkey_is_error_ || lang_changed) {
        sync_macro_hotkey_warning_from_config();
    }
    if (!hwnd_) {
        layout_ = compute_settings_layout(
            cfg_, macros_, expanded_, active_tab_, macro_filter_,
            macro_scroll_, excluded_scroll_, special_scroll_,
            selected_macro_idx_, selected_excluded_idx_, selected_special_idx_,
            macro_error_, dpi_,
            macro_hotkey_recording_, macro_hotkey_preview_, macro_hotkey_feedback_,
            macro_hotkey_is_error_, macro_hotkey_is_warn_
        );
        return;
    }
    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    if (lang_changed) {
        SetWindowTextW(hwnd_, ui_str(lang, LOTUS_STR_SETTINGS_TITLE).c_str());
    }
    if (theme_changed) {
        update_edit_styles_and_fonts();
        apply_chrome();
    }
    HWND hex_ed = edit_ctrls_[static_cast<int>(SettingsEditId::AccentHexInput)];
    if (GetFocus() != hex_ed) {
        sync_hex_edit_from_config();
    }
    rebuild_layout_and_resize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::refresh_theme(
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens
) {
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    if (!hwnd_) return;
    update_edit_styles_and_fonts();
    apply_chrome();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_dpi(UINT dpi, const RECT* suggested_rect) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi && !suggested_rect) return;
    dpi_ = dpi;
    if (!hwnd_) return;
    if (suggested_rect) {
        SetWindowPos(
            hwnd_,
            nullptr,
            suggested_rect->left,
            suggested_rect->top,
            suggested_rect->right - suggested_rect->left,
            suggested_rect->bottom - suggested_rect->top,
            SWP_NOZORDER | SWP_NOACTIVATE
        );
    }
    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    update_edit_styles_and_fonts();
    rebuild_layout_and_resize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_expanded(bool expanded) {
    if (!expanded) {
        cancel_macro_hotkey_recording(true);
    }
    expanded_ = expanded;
    cfg_.compact_mode = !expanded;
    focused_idx_ = -1;
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_active_tab(SettingsTab tab) {
    if (tab != active_tab_) {
        cancel_macro_hotkey_recording(true);
    }
    active_tab_ = tab;
    if (!expanded_) {
        expanded_ = true;
        cfg_.compact_mode = false;
    }
    focused_idx_ = -1;
    rebuild_layout_and_resize();
    if (hwnd_) {
        NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, hwnd_, OBJID_CLIENT, CHILDID_SELF);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::recompute_layout_only() {
    layout_ = compute_settings_layout(
        cfg_,
        macros_,
        expanded_,
        active_tab_,
        macro_filter_,
        macro_scroll_,
        excluded_scroll_,
        special_scroll_,
        selected_macro_idx_,
        selected_excluded_idx_,
        selected_special_idx_,
        macro_error_,
        dpi_,
        macro_hotkey_recording_,
        macro_hotkey_preview_,
        macro_hotkey_feedback_,
        macro_hotkey_is_error_,
        macro_hotkey_is_warn_
    );
    if (hovered_idx_ >= static_cast<int>(layout_.items.size())) {
        hovered_idx_ = -1;
    }
    if (focused_idx_ >= static_cast<int>(layout_.items.size()) ||
        (focused_idx_ >= 0 && (!layout_.items[static_cast<size_t>(focused_idx_)].interactive ||
                               !layout_.items[static_cast<size_t>(focused_idx_)].enabled))) {
        focused_idx_ = -1;
    }
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::rebuild_layout_and_resize() {
    layout_ = compute_settings_layout(
        cfg_,
        macros_,
        expanded_,
        active_tab_,
        macro_filter_,
        macro_scroll_,
        excluded_scroll_,
        special_scroll_,
        selected_macro_idx_,
        selected_excluded_idx_,
        selected_special_idx_,
        macro_error_,
        dpi_,
        macro_hotkey_recording_,
        macro_hotkey_preview_,
        macro_hotkey_feedback_,
        macro_hotkey_is_error_,
        macro_hotkey_is_warn_
    );
    if (hovered_idx_ >= static_cast<int>(layout_.items.size())) {
        hovered_idx_ = -1;
    }
    if (focused_idx_ >= static_cast<int>(layout_.items.size()) ||
        (focused_idx_ >= 0 && (!layout_.items[static_cast<size_t>(focused_idx_)].interactive ||
                               !layout_.items[static_cast<size_t>(focused_idx_)].enabled))) {
        focused_idx_ = -1;
    }
    sync_edit_placements_and_cues();
    if (!hwnd_) return;

    int win_w = 0;
    int win_h = 0;
    adjust_client_window_size(hwnd_, layout_.width_px, layout_.height_px, dpi_, win_w, win_h);
    RECT cur{};
    GetWindowRect(hwnd_, &cur);
    RECT wa = get_monitor_work_area_for_window(hwnd_);
    RECT clamped = clamp_rect_to_work_area(cur.left, cur.top, win_w, win_h, wa);
    if (clamped.left != cur.left || clamped.top != cur.top ||
        clamped.right != cur.right || clamped.bottom != cur.bottom) {
        SetWindowPos(
            hwnd_,
            nullptr,
            clamped.left,
            clamped.top,
            clamped.right - clamped.left,
            clamped.bottom - clamped.top,
            SWP_NOZORDER | SWP_NOACTIVATE
        );
    }
}

void SettingsWindow::apply_chrome() {
    if (!hwnd_) return;
    apply_adaptive_window_chrome(
        hwnd_,
        app_tokens_,
        cfg_.theme,
        WindowBackdropKind::MainWindowMica,
        0
    );
}

void SettingsWindow::persist_and_notify_config(bool toggled_enabled, bool autostart_changed) {
    WinConfigManager::normalize(cfg_);
    lotus_theme_resolve_from_config(&cfg_.theme, false, &app_tokens_);
    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
    if (hwnd_) {
        LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
        SetWindowTextW(hwnd_, ui_str(lang, LOTUS_STR_SETTINGS_TITLE).c_str());
        update_edit_styles_and_fonts();
        apply_chrome();
        rebuild_layout_and_resize();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else {
        layout_ = compute_settings_layout(
            cfg_, macros_, expanded_, active_tab_, macro_filter_,
            macro_scroll_, excluded_scroll_, special_scroll_,
            selected_macro_idx_, selected_excluded_idx_, selected_special_idx_,
            macro_error_, dpi_,
            macro_hotkey_recording_, macro_hotkey_preview_, macro_hotkey_feedback_,
            macro_hotkey_is_error_, macro_hotkey_is_warn_
        );
    }
    if (!config_dir_.empty() && (!hwnd_ || !callbacks_.on_config_changed)) {
        WinConfigManager::save_to_dir(config_dir_, cfg_);
    }
    if (callbacks_.on_config_changed) {
        callbacks_.on_config_changed(cfg_, toggled_enabled, autostart_changed);
    }
}

void SettingsWindow::persist_and_notify_macros() {
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    if (!config_dir_.empty()) {
        WinConfigManager::save_macros_to_dir(config_dir_, macros_);
    }
    if (callbacks_.on_macros_changed) {
        callbacks_.on_macros_changed(macros_);
    }
}

std::string SettingsWindow::get_edit_utf8(HWND edit) const {
    if (!edit) return {};
    int len = GetWindowTextLengthW(edit);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(edit, &buf[0], len + 1);
    buf.resize(static_cast<size_t>(len));
    return wstring_to_utf8(buf);
}

void SettingsWindow::set_edit_utf8(HWND edit, const std::string& utf8) {
    if (!edit) return;
    std::wstring w = utf8_to_wstring(utf8);
    SetWindowTextW(edit, w.c_str());
}

bool SettingsWindow::add_or_update_macro(const std::string& raw_key_utf8, const std::string& raw_val_utf8) {
    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    MacroValidationResult vr = validate_macro_entry(raw_key_utf8, raw_val_utf8, lang);
    if (vr.status != MacroValidationStatus::Valid) {
        macro_error_ = vr.error_message;
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }

    macro_error_.clear();
    std::string clean_key = trim_copy_sw(raw_key_utf8);
    std::string clean_val = trim_copy_sw(raw_val_utf8);
    for (char& ch : clean_val) {
        if (ch == '\r' || ch == '\n') ch = ' ';
    }

    int target_idx = -1;
    for (size_t i = 0; i < macros_.count; ++i) {
        if (clean_key == macros_.entries[i].key) {
            target_idx = static_cast<int>(i);
            break;
        }
    }

    if (target_idx >= 0) {
        std::snprintf(macros_.entries[target_idx].val, LOTUS_MACRO_VAL_MAX, "%s", clean_val.c_str());
        selected_macro_idx_ = target_idx;
    } else if (macros_.count < LOTUS_MAX_MACROS) {
        size_t idx = macros_.count++;
        std::snprintf(macros_.entries[idx].key, LOTUS_MACRO_KEY_MAX, "%s", clean_key.c_str());
        std::snprintf(macros_.entries[idx].val, LOTUS_MACRO_VAL_MAX, "%s", clean_val.c_str());
        selected_macro_idx_ = static_cast<int>(idx);
    } else {
        macro_error_ = (lang == LOTUS_LANG_EN)
            ? L"Macro limit reached (max 256 entries)."
            : L"\x0110\x00e3 \x0111\x1ea1t gi\x1edbi h\x1ea1n 256 t\x1eeb g\x00f5 t\x1eaft.";
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }

    suppress_edit_events_ = true;
    set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroKey)], "");
    set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroVal)], "");
    suppress_edit_events_ = false;

    persist_and_notify_macros();
    return true;
}

bool SettingsWindow::delete_selected_macro() {
    if (selected_macro_idx_ < 0 || static_cast<size_t>(selected_macro_idx_) >= macros_.count) {
        return false;
    }
    size_t idx = static_cast<size_t>(selected_macro_idx_);
    for (size_t i = idx; i + 1 < macros_.count; ++i) {
        macros_.entries[i] = macros_.entries[i + 1];
    }
    if (macros_.count > 0) --macros_.count;
    macros_.entries[macros_.count] = LotusMacroEntry{};
    selected_macro_idx_ = -1;
    macro_error_.clear();
    persist_and_notify_macros();
    return true;
}

bool SettingsWindow::import_macros_from_file(const std::string& path_utf8) {
    if (path_utf8.empty()) return false;
    FILE* fp = lotus_fopen_utf8(path_utf8.c_str(), "rb");
    if (!fp) return false;

    constexpr size_t kMaxMacroFileBytes = 1024u * 1024u;
    std::string content;
    char buf[4096];
    bool too_large = false;
    while (true) {
        size_t n = std::fread(buf, 1, sizeof(buf), fp);
        if (n > 0) {
            if (content.size() + n > kMaxMacroFileBytes) {
                too_large = true;
                break;
            }
            content.append(buf, n);
        }
        if (n < sizeof(buf)) break;
    }
    std::fclose(fp);

    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    if (too_large) {
        macro_error_ = (lang == LOTUS_LANG_EN)
            ? L"Macro file exceeds 1 MB limit."
            : L"Tệp gõ tắt vượt quá giới hạn 1 MB.";
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }

    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
    }

    size_t imported = 0;
    size_t skipped = 0;
    bool hit_limit = false;

    auto try_insert_macro = [&](const std::string& raw_k, const std::string& raw_v) {
        std::string key = trim_copy_sw(raw_k);
        std::string val = trim_copy_sw(raw_v);
        if (validate_macro_entry(key, val, lang).status != MacroValidationStatus::Valid) {
            ++skipped;
            return;
        }
        int existing_idx = -1;
        for (size_t i = 0; i < macros_.count; ++i) {
            if (key == macros_.entries[i].key) {
                existing_idx = static_cast<int>(i);
                break;
            }
        }
        if (existing_idx >= 0) {
            std::snprintf(macros_.entries[existing_idx].val, LOTUS_MACRO_VAL_MAX, "%s", val.c_str());
            ++imported;
        } else if (macros_.count < LOTUS_MAX_MACROS) {
            size_t idx = macros_.count++;
            std::snprintf(macros_.entries[idx].key, LOTUS_MACRO_KEY_MAX, "%s", key.c_str());
            std::snprintf(macros_.entries[idx].val, LOTUS_MACRO_VAL_MAX, "%s", val.c_str());
            ++imported;
        } else {
            hit_limit = true;
            ++skipped;
        }
    };

    auto append_utf8_cp = [](std::string& dst, uint32_t cp) {
        if (cp <= 0x7Fu) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            dst.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            dst.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            dst.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    };

    auto parse_hex4 = [](const std::string& s, size_t at, uint32_t& out_val) -> bool {
        if (at + 4 > s.size()) return false;
        uint32_t v = 0;
        for (size_t k = 0; k < 4; ++k) {
            char c = s[at + k];
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = 10 + (c - 'a');
            else if (c >= 'A' && c <= 'F') d = 10 + (c - 'A');
            else return false;
            v = (v << 4) | static_cast<uint32_t>(d);
        }
        out_val = v;
        return true;
    };

    auto parse_json_str = [&](const std::string& s, size_t& pos, std::string& out) -> bool {
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\' && pos < s.size()) {
                char esc = s[pos++];
                if (esc == '"' || esc == '\\' || esc == '/') {
                    out.push_back(esc);
                } else if (esc == 'b') {
                    out.push_back('\b');
                } else if (esc == 'f') {
                    out.push_back('\f');
                } else if (esc == 'n' || esc == 'r' || esc == 't') {
                    out.push_back(' ');
                } else if (esc == 'u') {
                    uint32_t u16 = 0;
                    if (parse_hex4(s, pos, u16)) {
                        pos += 4;
                        uint32_t cp = u16;
                        if (u16 >= 0xD800u && u16 <= 0xDBFFu) {
                            uint32_t lo = 0;
                            if (pos + 6 <= s.size() && s[pos] == '\\' && s[pos + 1] == 'u' &&
                                parse_hex4(s, pos + 2, lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                                pos += 6;
                                cp = 0x10000u + (((u16 - 0xD800u) << 10) | (lo - 0xDC00u));
                            } else {
                                cp = 0xFFFDu;
                            }
                        } else if (u16 >= 0xDC00u && u16 <= 0xDFFFu) {
                            cp = 0xFFFDu;
                        }
                        append_utf8_cp(out, cp);
                    } else {
                        out.push_back('u');
                    }
                } else {
                    out.push_back(esc);
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    };

    auto find_matching_json_brace = [](const std::string& s, size_t open_pos) -> size_t {
        if (open_pos >= s.size() || s[open_pos] != '{') return std::string::npos;
        int depth = 0;
        bool in_str = false;
        for (size_t i = open_pos; i < s.size(); ++i) {
            char c = s[i];
            if (in_str) {
                if (c == '\\') {
                    ++i; // Skip escaped char
                } else if (c == '"') {
                    in_str = false;
                }
            } else {
                if (c == '"') {
                    in_str = true;
                } else if (c == '{') {
                    ++depth;
                } else if (c == '}') {
                    --depth;
                    if (depth == 0) return i;
                }
            }
        }
        return std::string::npos;
    };

    std::string trimmed_all = trim_copy_sw(content);
    if (!trimmed_all.empty() && (trimmed_all[0] == '{' || trimmed_all[0] == '[')) {
        size_t pos = 0;
        if (trimmed_all[0] == '{') {
            while (pos < trimmed_all.size()) {
                while (pos < trimmed_all.size() && trimmed_all[pos] != '"') ++pos;
                if (pos >= trimmed_all.size()) break;
                std::string k, v;
                if (!parse_json_str(trimmed_all, pos, k)) break;
                while (pos < trimmed_all.size() && std::isspace(static_cast<unsigned char>(trimmed_all[pos]))) ++pos;
                if (pos < trimmed_all.size() && trimmed_all[pos] == ':') {
                    ++pos;
                    while (pos < trimmed_all.size() && std::isspace(static_cast<unsigned char>(trimmed_all[pos]))) ++pos;
                    if (parse_json_str(trimmed_all, pos, v)) {
                        try_insert_macro(k, v);
                    }
                }
            }
        } else {
            // JSON array of {"key": "...", "value": "..."}
            while (pos < trimmed_all.size()) {
                size_t obj = trimmed_all.find('{', pos);
                if (obj == std::string::npos) break;
                size_t obj_end = find_matching_json_brace(trimmed_all, obj);
                if (obj_end == std::string::npos) break;
                std::string slice = trimmed_all.substr(obj, obj_end - obj + 1);
                std::string found_k, found_v;
                size_t sp = 0;
                while (sp < slice.size()) {
                    while (sp < slice.size() && slice[sp] != '"') ++sp;
                    if (sp >= slice.size()) break;
                    std::string fk, fv;
                    if (!parse_json_str(slice, sp, fk)) break;
                    while (sp < slice.size() && (std::isspace(static_cast<unsigned char>(slice[sp])) || slice[sp] == ':')) ++sp;
                    if (parse_json_str(slice, sp, fv)) {
                        if (fk == "key") found_k = fv;
                        else if (fk == "value" || fk == "val") found_v = fv;
                    }
                }
                if (!found_k.empty()) {
                    try_insert_macro(found_k, found_v);
                }
                pos = obj_end + 1;
            }
        }
    } else {
        std::istringstream iss(content);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::string trimmed = trim_copy_sw(line);
            if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
            if (contains_ci_sw(trimmed, "DO NOT DELETE THIS LINE")) continue;

            size_t sep = trimmed.find('=');
            if (sep == std::string::npos) {
                sep = trimmed.find(':');
            }
            if (sep == std::string::npos) {
                sep = trimmed.find('\t');
            }
            if (sep == std::string::npos) {
                ++skipped;
                continue;
            }
            try_insert_macro(trimmed.substr(0, sep), trimmed.substr(sep + 1));
        }
    }

    if (imported == 0) {
        if (hit_limit) {
            macro_error_ = (lang == LOTUS_LANG_EN)
                ? L"Macro limit reached (max 256 entries)."
                : L"Đã đạt giới hạn 256 từ gõ tắt.";
            rebuild_layout_and_resize();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return false;
    }

    if (hit_limit) {
        macro_error_ = (lang == LOTUS_LANG_EN)
            ? L"Imported up to max limit (256 macros); extra entries skipped."
            : L"Đã nhập tối đa 256 từ gõ tắt; các dòng dư bị bỏ qua.";
    } else if (skipped > 0) {
        macro_error_ = (lang == LOTUS_LANG_EN)
            ? L"Imported macros (some invalid lines were skipped)."
            : L"Đã nhập gõ tắt (bỏ qua một số dòng không hợp lệ).";
    } else {
        macro_error_.clear();
    }
    persist_and_notify_macros();
    return true;
}

bool SettingsWindow::export_macros_to_file(const std::string& path_utf8) const {
    if (path_utf8.empty()) return false;
    std::string tmp_utf8 = path_utf8 + ".tmp";
    FILE* fp = lotus_fopen_utf8(tmp_utf8.c_str(), "wb");
    if (!fp) return false;

    std::ostringstream oss;
    oss << "# LotusKey Macros (key=value)\n";
    for (size_t i = 0; i < macros_.count && i < LOTUS_MAX_MACROS; ++i) {
        if (macros_.entries[i].key[0] != '\0') {
            oss << macros_.entries[i].key << "=" << macros_.entries[i].val << "\n";
        }
    }
    std::string out = oss.str();
    bool ok = (std::fwrite(out.data(), 1, out.size(), fp) == out.size());
    if (ok && std::fflush(fp) != 0) ok = false;
    if (std::fclose(fp) != 0) ok = false;

    std::wstring tmp_w = utf8_to_wstring(tmp_utf8);
    std::wstring dst_w = utf8_to_wstring(path_utf8);
    if (!ok || tmp_w.empty() || dst_w.empty()) {
        if (!tmp_w.empty()) DeleteFileW(tmp_w.c_str());
        return false;
    }
    if (!MoveFileExW(tmp_w.c_str(), dst_w.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_w.c_str());
        return false;
    }
    return true;
}

void SettingsWindow::open_macro_import_dialog() {
    if (!hwnd_) return;
    wchar_t file_buf[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"LotusKey Macros (*.conf;*.txt;*.json)\0*.conf;*.txt;*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        import_macros_from_file(wstring_to_utf8(file_buf));
    }
}

void SettingsWindow::open_macro_export_dialog() {
    if (!hwnd_) return;
    wchar_t file_buf[MAX_PATH] = L"lotuskey-macros.conf";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"LotusKey Macros (*.conf)\0*.conf\0Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"conf";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetSaveFileNameW(&ofn)) {
        export_macros_to_file(wstring_to_utf8(file_buf));
    }
}

bool SettingsWindow::add_excluded_app(const std::string& raw_exe_utf8) {
    std::string exe = AppTracker::normalize_exe_name(raw_exe_utf8);
    if (exe.empty()) return false;
    cfg_.excluded_apps.push_back(exe);
    WinConfigManager::normalize(cfg_);
    for (size_t i = 0; i < cfg_.excluded_apps.size(); ++i) {
        if (cfg_.excluded_apps[i] == exe) {
            selected_excluded_idx_ = static_cast<int>(i);
            break;
        }
    }
    suppress_edit_events_ = true;
    set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::ExcludedAppInput)], "");
    suppress_edit_events_ = false;
    persist_and_notify_config(false, false);
    return true;
}

bool SettingsWindow::delete_selected_excluded_app() {
    if (selected_excluded_idx_ < 0 ||
        static_cast<size_t>(selected_excluded_idx_) >= cfg_.excluded_apps.size()) {
        return false;
    }
    cfg_.excluded_apps.erase(cfg_.excluded_apps.begin() + selected_excluded_idx_);
    selected_excluded_idx_ = -1;
    persist_and_notify_config(false, false);
    return true;
}

bool SettingsWindow::add_special_case(const std::string& raw_spec_utf8) {
    std::string trimmed = trim_copy_sw(raw_spec_utf8);
    if (trimmed.empty()) return false;
    std::string spec = trimmed;
    if (spec.find(':') == std::string::npos && spec.find('=') == std::string::npos) {
        spec += ":off";
    }
    auto parsed_rules = AppTracker::parse_special_cases(spec);
    if (parsed_rules.empty()) return false;
    auto converted = AppTracker::to_win_config_special_cases(parsed_rules);
    for (const auto& kv : converted) {
        cfg_.special_cases[kv.first] = kv.second;
    }
    suppress_edit_events_ = true;
    set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::SpecialCaseInput)], "");
    suppress_edit_events_ = false;
    persist_and_notify_config(false, false);
    return true;
}

bool SettingsWindow::delete_selected_special_case() {
    if (selected_special_idx_ < 0 ||
        static_cast<size_t>(selected_special_idx_) >= layout_.special_case_keys.size()) {
        return false;
    }
    const std::string& key = layout_.special_case_keys[static_cast<size_t>(selected_special_idx_)];
    cfg_.special_cases.erase(key);
    selected_special_idx_ = -1;
    persist_and_notify_config(false, false);
    return true;
}

bool SettingsWindow::apply_custom_accent_hex(const std::string& hex_utf8) {
    uint32_t rgb = 0;
    if (!lotus_theme_parse_hex(hex_utf8.c_str(), &rgb)) {
        return false;
    }
    cfg_.theme.accent_custom_rgb = rgb;
    cfg_.theme.accent_source = LOTUS_ACCENT_CUSTOM;
    sync_hex_edit_from_config();
    persist_and_notify_config(false, false);
    return true;
}

void SettingsWindow::open_accent_color_picker() {
    if (!hwnd_) return;
    static COLORREF s_custom_colors[16] = {
        RGB(216, 27, 96),  RGB(0, 120, 212), RGB(124, 58, 237), RGB(13, 148, 136),
        RGB(233, 84, 32),  RGB(217, 119, 6), RGB(22, 163, 74),  RGB(37, 99, 235),
        RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255),
        RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255)
    };
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.lpCustColors = s_custom_colors;
    cc.rgbResult = lotus_theme_to_colorref(cfg_.theme.accent_custom_rgb);
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        cfg_.theme.accent_custom_rgb = LOTUS_RGB(
            GetRValue(cc.rgbResult),
            GetGValue(cc.rgbResult),
            GetBValue(cc.rgbResult)
        );
        cfg_.theme.accent_source = LOTUS_ACCENT_CUSTOM;
        sync_hex_edit_from_config();
        persist_and_notify_config(false, false);
    }
}

void SettingsWindow::open_dropdown_for_item(SettingsItemId id) {
    if (!hwnd_) return;
    RECT anchor_client{};
    bool found = false;
    for (const auto& it : layout_.items) {
        if (it.id == id) {
            anchor_client = it.rect;
            found = true;
            break;
        }
    }
    if (!found) return;

    POINT tl{ anchor_client.left, anchor_client.top };
    POINT br{ anchor_client.right, anchor_client.bottom };
    ClientToScreen(hwnd_, &tl);
    ClientToScreen(hwnd_, &br);
    RECT anchor_screen{ tl.x, tl.y, br.x, br.y };

    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    std::vector<DropdownOptionItem> opts;

    if (id == SettingsItemId::DropdownCharset) {
        int norm = lotus_normalize_charset_id(cfg_.charset);
        const std::pair<int, LotusStringId> defs[4] = {
            { LOTUS_CHARSET_UNICODE,       LOTUS_STR_CS_UNICODE },
            { LOTUS_CHARSET_COMBINING_CFG, LOTUS_STR_CS_COMBINING },
            { LOTUS_CHARSET_TCVN3_CFG,     LOTUS_STR_CS_TCVN3 },
            { LOTUS_CHARSET_VNI_WIN_CFG,   LOTUS_STR_CS_VNI_WIN }
        };
        for (const auto& d : defs) {
            opts.push_back({ d.first, ui_str(lang, d.second), norm == d.first, false, {} });
        }
    } else if (id == SettingsItemId::DropdownToggleKey) {
        const ToggleShortcut defs[5] = {
            ToggleShortcut::Both,
            ToggleShortcut::CtrlShift,
            ToggleShortcut::AltZ,
            ToggleShortcut::ShiftSpace,
            ToggleShortcut::None
        };
        for (ToggleShortcut ts : defs) {
            opts.push_back({
                static_cast<int>(ts),
                format_shortcut_label(ts, lang),
                cfg_.toggle_shortcut == ts,
                false,
                {}
            });
        }
    } else if (id == SettingsItemId::DropdownIconStyle) {
        TrayIconStyle cur_style = parse_tray_icon_style(cfg_.icon_style, cfg_.flag_variant);
        const bool is_vn_flag = (cur_style == TrayIconStyle::FlagUs ||
                                 cur_style == TrayIconStyle::FlagUk ||
                                 cur_style == TrayIconStyle::FlagE);
        struct IcOpt {
            TrayIconStyle style;
            std::wstring label;
            bool selected;
        };
        const IcOpt defs[6] = {
            { TrayIconStyle::FlagUs,   ui_str(lang, LOTUS_STR_IC_VN_FLAG),  is_vn_flag },
            { TrayIconStyle::Monogram, ui_str(lang, LOTUS_STR_IC_MONOGRAM), cur_style == TrayIconStyle::Monogram },
            { TrayIconStyle::Lotus,    ui_str(lang, LOTUS_STR_IC_LOTUS),    cur_style == TrayIconStyle::Lotus },
            { TrayIconStyle::Badge,    ui_str(lang, LOTUS_STR_IC_BADGE),    cur_style == TrayIconStyle::Badge },
            { TrayIconStyle::Minimal,  icon_minimal_label_sw(lang),         cur_style == TrayIconStyle::Minimal },
            { TrayIconStyle::Shield,   icon_shield_label_sw(lang),          cur_style == TrayIconStyle::Shield }
        };
        for (const auto& d : defs) {
            TrayIconSpec spec = make_tray_icon_spec(cfg_, tray_tokens_, ui_scale_dip(14, dpi_));
            spec.style = d.style;
            spec.enabled = true;
            opts.push_back({
                static_cast<int>(d.style),
                d.label,
                d.selected,
                true,
                spec
            });
        }
    } else if (id == SettingsItemId::DropdownOffPair) {
        std::string fv = WinConfigManager::to_lower_ascii(cfg_.flag_variant);
        struct PairOpt {
            int val;
            TrayIconStyle st;
            LotusStringId sid;
            bool selected;
        };
        const PairOpt defs[3] = {
            { 0, TrayIconStyle::FlagUs, LOTUS_STR_IC_OFF_US, fv != "uk" && fv != "e" },
            { 1, TrayIconStyle::FlagUk, LOTUS_STR_IC_OFF_UK, fv == "uk" },
            { 2, TrayIconStyle::FlagE,  LOTUS_STR_IC_OFF_E,  fv == "e" }
        };
        for (const auto& d : defs) {
            TrayIconSpec spec = make_tray_icon_spec(cfg_, tray_tokens_, ui_scale_dip(14, dpi_));
            spec.style = d.st;
            spec.enabled = false;
            opts.push_back({
                d.val,
                ui_str(lang, d.sid),
                d.selected,
                true,
                spec
            });
        }
    } else if (id == SettingsItemId::DropdownRestoreKey) {
        const std::pair<int, LotusStringId> defs[3] = {
            { LOTUS_RESTORE_KEY_ESC,             LOTUS_STR_RK_ESC },
            { LOTUS_RESTORE_KEY_SHIFT_BACKSPACE, LOTUS_STR_RK_SHIFT_BS },
            { LOTUS_RESTORE_KEY_NONE,            LOTUS_STR_RK_NONE }
        };
        for (const auto& d : defs) {
            opts.push_back({ d.first, ui_str(lang, d.second), cfg_.restore_key_mode == d.first, false, {} });
        }
    }

    if (opts.empty()) return;
    open_dropdown_id_ = id;
    InvalidateRect(hwnd_, nullptr, FALSE);

    dropdown_.show(
        hinstance_,
        hwnd_,
        anchor_screen,
        anchor_client.right - anchor_client.left,
        opts,
        app_tokens_,
        cfg_.theme,
        dpi_,
        [this, id](int /*idx*/, int val) {
            if (id == SettingsItemId::DropdownCharset) {
                cfg_.charset = val;
            } else if (id == SettingsItemId::DropdownToggleKey) {
                cfg_.toggle_shortcut = static_cast<ToggleShortcut>(val);
            } else if (id == SettingsItemId::DropdownIconStyle) {
                TrayIconStyle st = static_cast<TrayIconStyle>(val);
                if (st == TrayIconStyle::Monogram) {
                    cfg_.icon_style = "monogram";
                } else if (st == TrayIconStyle::Badge) {
                    cfg_.icon_style = "badge";
                } else if (st == TrayIconStyle::Lotus) {
                    cfg_.icon_style = "lotus";
                } else if (st == TrayIconStyle::Minimal) {
                    cfg_.icon_style = "symbolic";
                } else if (st == TrayIconStyle::Shield) {
                    cfg_.icon_style = "shield";
                } else {
                    cfg_.icon_style = "flag";
                }
            } else if (id == SettingsItemId::DropdownOffPair) {
                cfg_.icon_style = "flag";
                if (val == 1) cfg_.flag_variant = "uk";
                else if (val == 2) cfg_.flag_variant = "e";
                else cfg_.flag_variant = "us";
            } else if (id == SettingsItemId::DropdownRestoreKey) {
                cfg_.restore_key_mode = val;
            }
            persist_and_notify_config(false, false);
        },
        [this]() {
            open_dropdown_id_ = SettingsItemId::None;
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
    );
}

bool SettingsWindow::click_item_by_id(SettingsItemId id) {
    for (const auto& item : layout_.items) {
        if (item.id == id && item.interactive && item.enabled) {
            activate_item(item);
            return true;
        }
    }
    return false;
}

void SettingsWindow::activate_item(const SettingsItemRect& item) {
    switch (item.id) {
        case SettingsItemId::HeaderEnableSwitch:
            cfg_.enabled = !cfg_.enabled;
            persist_and_notify_config(true, false);
            return;

        case SettingsItemId::SysLangVi:
            if (cfg_.ui_lang != "vi") {
                cfg_.ui_lang = "vi";
                macro_error_.clear();
                cancel_macro_hotkey_recording(true);
                sync_macro_hotkey_warning_from_config();
                persist_and_notify_config(false, false);
            }
            return;

        case SettingsItemId::SysLangEn:
            if (cfg_.ui_lang != "en") {
                cfg_.ui_lang = "en";
                macro_error_.clear();
                cancel_macro_hotkey_recording(true);
                sync_macro_hotkey_warning_from_config();
                persist_and_notify_config(false, false);
            }
            return;

        case SettingsItemId::ImTelex:
            cfg_.input_method = LOTUS_IM_TELEX;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::ImVni:
            cfg_.input_method = LOTUS_IM_VNI;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::ImTelexVni:
            cfg_.input_method = LOTUS_IM_TELEX_VNI;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::DropdownCharset:
        case SettingsItemId::DropdownToggleKey:
        case SettingsItemId::DropdownIconStyle:
        case SettingsItemId::DropdownOffPair:
        case SettingsItemId::DropdownRestoreKey:
            open_dropdown_for_item(item.id);
            return;

        case SettingsItemId::BtnToggleExpand:
            expanded_ = !expanded_;
            cfg_.compact_mode = !expanded_;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::TabRules:
            set_active_tab(SettingsTab::Rules);
            return;
        case SettingsItemId::TabMacros:
            set_active_tab(SettingsTab::Macros);
            return;
        case SettingsItemId::TabApps:
            set_active_tab(SettingsTab::Apps);
            return;
        case SettingsItemId::TabSystem:
            set_active_tab(SettingsTab::System);
            return;

        case SettingsItemId::OptFreeTone:
            cfg_.free_tone_marking = !cfg_.free_tone_marking;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptModern:
            cfg_.modern_orthography = !cfg_.modern_orthography;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptW2u:
            cfg_.w2u = !cfg_.w2u;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptBracket:
            cfg_.bracket_transform = !cfg_.bracket_transform;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptBilingual:
            cfg_.smart_bilingual = !cfg_.smart_bilingual;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptQuickTelex:
            cfg_.quick_telex = !cfg_.quick_telex;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptGraveMenu:
            cfg_.mode_menu_key = (WinConfigManager::to_lower_ascii(cfg_.mode_menu_key) == "none") ? "grave" : "None";
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::OptMacroEnable:
            cfg_.macro_enabled = !cfg_.macro_enabled;
            if (!cfg_.macro_enabled) {
                cancel_macro_hotkey_recording(true);
            }
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::MacroModeAuto:
            if (!cfg_.macro_enabled) return;
            cancel_macro_hotkey_recording(false);
            cfg_.macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
            macro_hotkey_feedback_.clear();
            macro_hotkey_is_error_ = false;
            macro_hotkey_is_warn_ = false;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::MacroModeHotkey:
            if (!cfg_.macro_enabled) return;
            cfg_.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
            macro_hotkey_preview_.clear();
            if (!macro_hotkey_is_error_) {
                sync_macro_hotkey_warning_from_config();
            }
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::MacroHotkeyRecorder:
            if (!cfg_.macro_enabled || cfg_.macro_trigger_mode != LOTUS_MACRO_TRIGGER_HOTKEY) return;
            if (!macro_hotkey_recording_) {
                if (hwnd_ && IsWindowVisible(hwnd_)) {
                    SetFocus(hwnd_);
                }
                macro_hotkey_preview_.clear();
                macro_hotkey_feedback_.clear();
                macro_hotkey_is_error_ = false;
                macro_hotkey_is_warn_ = false;
                set_macro_hotkey_recording(true);
                rebuild_layout_and_resize();
                if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            } else {
                cancel_macro_hotkey_recording(true);
            }
            return;
        case SettingsItemId::BtnMacroHotkeyReset:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("Tab");
            return;
        case SettingsItemId::MacroPresetTab:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("Tab");
            return;
        case SettingsItemId::MacroPresetCtrlSpace:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("Ctrl+Space");
            return;
        case SettingsItemId::MacroPresetShiftSpace:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("Shift+Space");
            return;
        case SettingsItemId::MacroPresetAltSpace:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("Alt+Space");
            return;
        case SettingsItemId::MacroPresetF2:
            if (!cfg_.macro_enabled) return;
            apply_macro_hotkey_preset("F2");
            return;
        case SettingsItemId::OptMacroCap:
            if (!cfg_.macro_enabled) return;
            cfg_.auto_capitalize_macro = !cfg_.auto_capitalize_macro;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptMacroOff:
            if (!cfg_.macro_enabled) return;
            cfg_.macro_in_off_mode = !cfg_.macro_in_off_mode;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::BtnMacroAdd:
            if (!cfg_.macro_enabled) return;
            add_or_update_macro(
                get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroKey)]),
                get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroVal)])
            );
            return;

        case SettingsItemId::BtnMacroDel:
            if (!cfg_.macro_enabled) return;
            delete_selected_macro();
            return;

        case SettingsItemId::BtnMacroImport:
            if (!cfg_.macro_enabled) return;
            open_macro_import_dialog();
            return;

        case SettingsItemId::BtnMacroExport:
            if (!cfg_.macro_enabled) return;
            open_macro_export_dialog();
            return;

        case SettingsItemId::MacroRow:
            if (!cfg_.macro_enabled) return;
            selected_macro_idx_ = item.extra_index;
            if (selected_macro_idx_ >= 0 && static_cast<size_t>(selected_macro_idx_) < macros_.count) {
                suppress_edit_events_ = true;
                set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroKey)],
                              macros_.entries[selected_macro_idx_].key);
                set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroVal)],
                              macros_.entries[selected_macro_idx_].val);
                suppress_edit_events_ = false;
            }
            macro_error_.clear();
            rebuild_layout_and_resize();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;

        case SettingsItemId::OptPerApp:
            cfg_.per_app_remember = !cfg_.per_app_remember;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptDisableUrl:
            cfg_.auto_disable_url_bar = !cfg_.auto_disable_url_bar;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::BtnExcludedAdd:
            add_excluded_app(get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::ExcludedAppInput)]));
            return;
        case SettingsItemId::BtnExcludedDel:
            delete_selected_excluded_app();
            return;
        case SettingsItemId::ExcludedAppRow:
            selected_excluded_idx_ = item.extra_index;
            rebuild_layout_and_resize();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        case SettingsItemId::BtnSpecialAdd:
            add_special_case(get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::SpecialCaseInput)]));
            return;
        case SettingsItemId::BtnSpecialDel:
            delete_selected_special_case();
            return;
        case SettingsItemId::SpecialCaseRow:
            selected_special_idx_ = item.extra_index;
            if (selected_special_idx_ >= 0 &&
                static_cast<size_t>(selected_special_idx_) < layout_.special_case_keys.size()) {
                const std::string& exe = layout_.special_case_keys[static_cast<size_t>(selected_special_idx_)];
                auto it = cfg_.special_cases.find(exe);
                if (it != cfg_.special_cases.end()) {
                    suppress_edit_events_ = true;
                    set_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::SpecialCaseInput)],
                                  format_special_case_entry(exe, it->second));
                    suppress_edit_events_ = false;
                }
            }
            rebuild_layout_and_resize();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;

        case SettingsItemId::ThemeAuto:
            cfg_.theme.theme = LOTUS_THEME_AUTO;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::ThemeDark:
            cfg_.theme.theme = LOTUS_THEME_DARK;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::ThemeLight:
            cfg_.theme.theme = LOTUS_THEME_LIGHT;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::AccentSystem:
            cfg_.theme.accent_source = LOTUS_ACCENT_SYSTEM;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::AccentLotus:
            cfg_.theme.accent_source = LOTUS_ACCENT_LOTUS;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::AccentCustom:
            cfg_.theme.accent_source = LOTUS_ACCENT_CUSTOM;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::BtnAccentPicker:
            open_accent_color_picker();
            return;

        case SettingsItemId::SurfaceAdaptive:
            cfg_.theme.surface_style = LOTUS_SURFACE_ADAPTIVE;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::SurfaceSolid:
            cfg_.theme.surface_style = LOTUS_SURFACE_SOLID;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::OptTintTray:
            cfg_.theme.tint_badge_icon = !cfg_.theme.tint_badge_icon;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::OptAutostart:
            cfg_.autostart = !cfg_.autostart;
            persist_and_notify_config(false, true);
            return;
        case SettingsItemId::OptRunAdmin:
            cfg_.run_as_admin = !cfg_.run_as_admin;
            persist_and_notify_config(false, true);
            return;
        case SettingsItemId::OptSound:
            cfg_.sound_enabled = !cfg_.sound_enabled;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptUseIme:
            cfg_.use_ime = !cfg_.use_ime;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptImeBrowser:
            if (!cfg_.use_ime) return;
            cfg_.ime_browser = !cfg_.ime_browser;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptImeUwp:
            if (!cfg_.use_ime) return;
            cfg_.ime_uwp = !cfg_.ime_uwp;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::BtnOpenConverter:
            if (callbacks_.on_open_converter) {
                callbacks_.on_open_converter();
            }
            return;

        case SettingsItemId::BtnResetDefaults: {
            if (hwnd_) {
                const bool is_en = (lotus_lang_from_str(cfg_.ui_lang.c_str()) == LOTUS_LANG_EN);
                const wchar_t* title = is_en ? L"Reset settings" : L"Kh\u00f4i ph\u1ee5c m\u1eb7c \u0111\u1ecbnh";
                const wchar_t* body = is_en
                    ? L"Reset all Lotus Key settings to factory defaults?"
                    : L"\u0110\u1eb7t l\u1ea1i to\u00e0n b\u1ed9 c\u00e0i \u0111\u1eb7t Lotus Key v\u1ec1 m\u1eb7c \u0111\u1ecbnh?";
                if (MessageBoxW(hwnd_, body, title, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                    return;
                }
            }
            bool prev_compact = !expanded_;
            WinConfig def = WinConfigManager::default_config();
            def.compact_mode = prev_compact;
            bool autostart_diff = (def.autostart != cfg_.autostart || def.run_as_admin != cfg_.run_as_admin);
            bool enabled_diff = (def.enabled != cfg_.enabled);
            cfg_ = def;
            macro_error_.clear();
            cancel_macro_hotkey_recording(false);
            macro_hotkey_feedback_.clear();
            macro_hotkey_is_error_ = false;
            macro_hotkey_is_warn_ = false;
            selected_excluded_idx_ = -1;
            selected_special_idx_ = -1;
            sync_hex_edit_from_config();
            persist_and_notify_config(enabled_diff, autostart_diff);
            if (!callbacks_.on_config_changed && callbacks_.on_reset_defaults) {
                callbacks_.on_reset_defaults(cfg_);
            }
            return;
        }

        default:
            return;
    }
}

void SettingsWindow::set_macro_hotkey_recording(bool recording) {
    if (macro_hotkey_recording_ == recording) return;
    macro_hotkey_recording_ = recording;
    if (callbacks_.on_macro_recording_changed) {
        callbacks_.on_macro_recording_changed(recording);
    }
}

void SettingsWindow::cancel_macro_hotkey_recording(bool sync_warning) {
    const bool was_rec = macro_hotkey_recording_;
    const bool had_preview = !macro_hotkey_preview_.empty();
    const bool had_err = macro_hotkey_is_error_;
    macro_hotkey_preview_.clear();
    set_macro_hotkey_recording(false);
    if (sync_warning) {
        sync_macro_hotkey_warning_from_config();
    }
    if (was_rec || had_preview || had_err) {
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::sync_macro_hotkey_warning_from_config() {
    macro_hotkey_is_error_ = false;
    macro_hotkey_is_warn_ = false;
    macro_hotkey_feedback_.clear();
    if (cfg_.macro_trigger_mode != LOTUS_MACRO_TRIGGER_HOTKEY) {
        return;
    }
    const LotusMacroHotkey hk = effective_macro_hotkey_sw(cfg_);
    if (lotus_macro_hotkey_validate(hk.mods, hk.vk_code, false) == LOTUS_HOTKEY_WARN) {
        LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
        macro_hotkey_feedback_ = ui_str(lang, LOTUS_STR_WARN_HOTKEY_OVERLAP);
        macro_hotkey_is_warn_ = true;
    }
}

void SettingsWindow::apply_macro_hotkey_preset(const char* preset_canonical) {
    set_macro_hotkey_recording(false);
    macro_hotkey_preview_.clear();
    cfg_.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
    LotusMacroHotkey parsed{};
    if (lotus_macro_hotkey_parse(preset_canonical, &parsed)) {
        cfg_.macro_trigger_hotkey = parsed;
        cfg_.macro_trigger_key = parsed.canonical;
    }
    sync_macro_hotkey_warning_from_config();
    persist_and_notify_config(false, false);
}

bool SettingsWindow::handle_macro_hotkey_keydown(WPARAM wParam, LPARAM lParam) {
    if (!macro_hotkey_recording_) return false;

    uint32_t vk = static_cast<uint32_t>(wParam);
    if (vk == VK_PROCESSKEY) {
        UINT sc = static_cast<UINT>((lParam >> 16) & 0xFFu);
        UINT mapped = MapVirtualKeyW(sc, MAPVK_VSC_TO_VK);
        if (mapped != 0) vk = mapped;
    }

    bool win_held = false;
    uint32_t mods = query_held_macro_mods_sw(wParam, true, lParam, &win_held);

    if (is_modifier_vk_sw(vk)) {
        std::wstring preview = format_modifier_preview_sw(mods, win_held);
        if (preview != macro_hotkey_preview_) {
            macro_hotkey_preview_ = std::move(preview);
            recompute_layout_only();
        }
        return true;
    }

    if (vk == VK_ESCAPE && mods == 0u && !win_held) {
        cancel_macro_hotkey_recording(true);
        return true;
    }

    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    LotusHotkeyValidationStatus st = lotus_macro_hotkey_validate(mods, vk, win_held);
    if (st != LOTUS_HOTKEY_OK && st != LOTUS_HOTKEY_WARN) {
        macro_hotkey_preview_.clear();
        macro_hotkey_feedback_ = ui_str(lang, hotkey_error_string_id_sw(st));
        macro_hotkey_is_error_ = true;
        macro_hotkey_is_warn_ = false;
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    char canonical[32]{};
    lotus_macro_hotkey_format(mods, vk, canonical, sizeof(canonical));
    LotusMacroHotkey parsed{};
    if (!lotus_macro_hotkey_parse(canonical, &parsed)) {
        macro_hotkey_preview_.clear();
        macro_hotkey_feedback_ = ui_str(lang, LOTUS_STR_ERR_HOTKEY_INVALID);
        macro_hotkey_is_error_ = true;
        macro_hotkey_is_warn_ = false;
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    cfg_.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
    cfg_.macro_trigger_hotkey = parsed;
    cfg_.macro_trigger_key = parsed.canonical;
    macro_hotkey_preview_.clear();
    if (st == LOTUS_HOTKEY_WARN) {
        macro_hotkey_feedback_ = ui_str(lang, LOTUS_STR_WARN_HOTKEY_OVERLAP);
        macro_hotkey_is_error_ = false;
        macro_hotkey_is_warn_ = true;
    } else {
        macro_hotkey_feedback_.clear();
        macro_hotkey_is_error_ = false;
        macro_hotkey_is_warn_ = false;
    }
    set_macro_hotkey_recording(false);
    persist_and_notify_config(false, false);
    return true;
}

bool SettingsWindow::handle_macro_hotkey_keyup(WPARAM wParam, LPARAM lParam) {
    if (!macro_hotkey_recording_) return false;
    const uint32_t vk = static_cast<uint32_t>(wParam);
    if (is_modifier_vk_sw(vk)) {
        bool win_held = false;
        uint32_t mods = query_held_macro_mods_sw(wParam, false, lParam, &win_held);
        std::wstring preview = format_modifier_preview_sw(mods, win_held);
        if (preview != macro_hotkey_preview_) {
            macro_hotkey_preview_ = std::move(preview);
            recompute_layout_only();
        }
    }
    return true;
}

void SettingsWindow::handle_edit_change(int ctrl_id) {
    if (suppress_edit_events_) return;
    int idx = ctrl_id - kEditBaseId;
    if (idx < 0 || idx >= 6) return;
    HWND ed = edit_ctrls_[idx];
    if (!ed) return;

    if (idx == static_cast<int>(SettingsEditId::MacroSearch)) {
        macro_filter_ = get_edit_utf8(ed);
        macro_scroll_ = 0;
        rebuild_layout_and_resize();
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    } else if (idx == static_cast<int>(SettingsEditId::MacroKey) ||
               idx == static_cast<int>(SettingsEditId::MacroVal)) {
        if (!macro_error_.empty()) {
            macro_error_.clear();
            rebuild_layout_and_resize();
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
    } else if (idx == static_cast<int>(SettingsEditId::AccentHexInput)) {
        std::string hex = get_edit_utf8(ed);
        while (!hex.empty() && (hex.front() == ' ' || hex.front() == '#')) hex.erase(hex.begin());
        while (!hex.empty() && hex.back() == ' ') hex.pop_back();
        uint32_t rgb = 0;
        if (hex.size() == 6 && lotus_theme_parse_hex(hex.c_str(), &rgb)) {
            cfg_.theme.accent_custom_rgb = rgb;
            cfg_.theme.accent_source = LOTUS_ACCENT_CUSTOM;
            persist_and_notify_config(false, false);
        }
    }
}

void SettingsWindow::move_focus(int delta) {
    if (layout_.items.empty()) return;
    const int n = static_cast<int>(layout_.items.size());
    const int prev_focused = focused_idx_;
    int idx = (focused_idx_ >= 0 && focused_idx_ < n) ? focused_idx_ : -1;
    for (int step = 0; step < n; ++step) {
        if (idx < 0) {
            idx = (delta >= 0) ? 0 : (n - 1);
        } else {
            idx = (idx + delta + n) % n;
        }
        const auto& it = layout_.items[static_cast<size_t>(idx)];
        if (it.interactive && it.enabled) {
            focused_idx_ = idx;
            if (hwnd_) {
                LONG child_id = 0;
                for (int k = 0; k <= idx; ++k) {
                    if (layout_.items[static_cast<size_t>(k)].interactive) ++child_id;
                }
                if (child_id > 0) {
                    NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, child_id);
                }
            }
            const RECT* old_r = (prev_focused >= 0 && prev_focused < n) ? &layout_.items[static_cast<size_t>(prev_focused)].rect : nullptr;
            const RECT* new_r = &layout_.items[static_cast<size_t>(focused_idx_)].rect;
            invalidate_item_transition(hwnd_, old_r, new_r);
            return;
        }
    }
}

void SettingsWindow::cycle_focus_tab(int delta) {
    const int step_dir = (delta >= 0) ? 1 : -1;
    std::vector<HWND> visible_edits;
    for (const auto& ep : layout_.edits) {
        if (!ep.visible) continue;
        int ei = static_cast<int>(ep.id);
        if (ei >= 0 && ei < 6 && edit_ctrls_[ei] && IsWindowVisible(edit_ctrls_[ei])) {
            visible_edits.push_back(edit_ctrls_[ei]);
        }
    }

    HWND cur_focus = GetFocus();
    for (size_t i = 0; i < visible_edits.size(); ++i) {
        if (visible_edits[i] == cur_focus) {
            int next_ei = static_cast<int>(i) + step_dir;
            if (next_ei >= 0 && next_ei < static_cast<int>(visible_edits.size())) {
                SetFocus(visible_edits[static_cast<size_t>(next_ei)]);
                if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            focused_idx_ = -1;
            if (hwnd_) SetFocus(hwnd_);
            move_focus(step_dir);
            return;
        }
    }

    std::vector<int> nav_items;
    for (size_t i = 0; i < layout_.items.size(); ++i) {
        if (layout_.items[i].interactive && layout_.items[i].enabled) {
            nav_items.push_back(static_cast<int>(i));
        }
    }
    if (nav_items.empty()) {
        if (!visible_edits.empty()) {
            SetFocus(step_dir > 0 ? visible_edits.front() : visible_edits.back());
        }
        return;
    }

    int pos = -1;
    for (size_t i = 0; i < nav_items.size(); ++i) {
        if (nav_items[i] == focused_idx_) {
            pos = static_cast<int>(i);
            break;
        }
    }
    if (!visible_edits.empty()) {
        bool enter_edits = (step_dir > 0 && pos >= 0 && pos + 1 == static_cast<int>(nav_items.size())) ||
                           (step_dir < 0 && pos <= 0);
        if (enter_edits) {
            const int prev = focused_idx_;
            focused_idx_ = -1;
            const RECT* old_r = (prev >= 0 && static_cast<size_t>(prev) < layout_.items.size())
                ? &layout_.items[static_cast<size_t>(prev)].rect : nullptr;
            invalidate_item_transition(hwnd_, old_r, nullptr);
            SetFocus(step_dir > 0 ? visible_edits.front() : visible_edits.back());
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    move_focus(step_dir);
}

void SettingsWindow::paint(HDC target_dc, const RECT* dirty_rect) {
    if (!hwnd_ || !target_dc) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem_dc = backbuffer_.begin_paint(target_dc, w, h);
    if (!mem_dc) return;
    font_cache_.ensure(dpi_);
    const bool need_full = backbuffer_.consume_needs_full_clear();

    {
        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());

        // Anti-Slop flush canvas (#121214 dark / #FFFFFF light) — zero nested card boxes
        Gdiplus::SolidBrush bg(to_gdip(app_tokens_.bg_surface));
        g.FillRectangle(&bg, 0, 0, w, h);

        const Gdiplus::Font& font_title = font_cache_.title();
        const Gdiplus::Font& font_reg = font_cache_.reg();
        const Gdiplus::Font& font_bold = font_cache_.bold();
        const Gdiplus::Font& font_sm = font_cache_.sm();
        const Gdiplus::Font& font_sm_b = font_cache_.sm_b();

        Gdiplus::StringFormat fmt_left;
        fmt_left.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt_left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt_left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat fmt_center;
        fmt_center.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt_center.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        const float rx_ctrl = static_cast<float>(ui_scale_dip(kControlInnerRadiusDip, dpi_));
        const float rx_thumb = static_cast<float>(ui_scale_dip(kSegmentedThumbRadiusDip, dpi_));
        const float sw_w = static_cast<float>(ui_scale_dip(34, dpi_));
        const float sw_h = static_cast<float>(ui_scale_dip(18, dpi_));

        // 1. Edge-to-edge 1px hairline section dividers
        for (int dy : layout_.divider_ys) {
            draw_hairline_divider(g, 0.0f, static_cast<float>(dy), static_cast<float>(w), app_tokens_);
        }

        // 2. Neutral segmented control tracks (#0E0E11 dark / #E8E6E0 light)
        for (const RECT& trc : layout_.segmented_tracks) {
            draw_segmented_track(g, trc, rx_ctrl, app_tokens_);
        }

        // 3. Header: Clean Monogram L·K + "Lotus Key" + "Đã lưu tự động"
        {
            const float ix = static_cast<float>(layout_.header_icon_rect.left);
            const float iy = static_cast<float>(layout_.header_icon_rect.top);
            const float isz = static_cast<float>(layout_.header_icon_rect.right - layout_.header_icon_rect.left);
            draw_brand_monogram_lk(
                g, ix, iy, isz,
                app_tokens_.text_primary,
                app_tokens_.accent_solid,
                cfg_.enabled
            );

            float right_limit = static_cast<float>(w - ui_scale_dip(14, dpi_));
            for (const auto& it : layout_.items) {
                if (it.id == SettingsItemId::HeaderEnableSwitch) {
                    right_limit = static_cast<float>(it.rect.left - ui_scale_dip(10, dpi_));
                    break;
                }
            }
            const float tx = static_cast<float>(layout_.header_icon_rect.right + ui_scale_dip(10, dpi_));
            const float tw = std::max(40.0f, right_limit - tx);
            const float ty = static_cast<float>(layout_.header_rect.top + ui_scale_dip(8, dpi_));
            const float th = static_cast<float>(layout_.header_rect.bottom - layout_.header_rect.top - ui_scale_dip(16, dpi_));

            Gdiplus::SolidBrush tb(to_gdip(app_tokens_.text_primary));
            g.DrawString(ui_str(lang, LOTUS_STR_APP_NAME).c_str(), -1, &font_title,
                         Gdiplus::RectF(tx, ty, tw, th * 0.56f), &fmt_left, &tb);

            Gdiplus::SolidBrush sb(to_gdip(theme_muted_text_rgb(app_tokens_)));
            g.DrawString(str_saved_auto(lang).c_str(), -1, &font_sm,
                         Gdiplus::RectF(tx, ty + th * 0.52f, tw, th * 0.48f), &fmt_left, &sb);
        }

        // 4. Live On/Off tray icon pair previews
        draw_icon_pair_preview(g, layout_.icon_pair_basic_rect, cfg_, tray_tokens_, app_tokens_, font_sm, dpi_);
        if (layout_.expanded && layout_.active_tab == SettingsTab::System) {
            draw_icon_pair_preview(g, layout_.icon_pair_system_rect, cfg_, tray_tokens_, app_tokens_, font_sm, dpi_);
        }

        // 5. Tab-specific list containers & inline macro validation banner
        if (layout_.expanded) {
            if (layout_.active_tab == SettingsTab::Macros) {
                if (!layout_.macro_hotkey_hint_text.empty() &&
                    layout_.macro_hotkey_hint_rect.bottom > layout_.macro_hotkey_hint_rect.top) {
                    const RECT& hrc = layout_.macro_hotkey_hint_rect;
                    Gdiplus::StringFormat fmt_wrap;
                    fmt_wrap.SetAlignment(Gdiplus::StringAlignmentNear);
                    fmt_wrap.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    fmt_wrap.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                    if (layout_.macro_hotkey_is_error || layout_.macro_hotkey_is_warn) {
                        uint32_t fg = app_tokens_.danger;
                        if (!layout_.macro_hotkey_is_error) {
                            fg = app_tokens_.is_dark ? 0xFBBF24u : 0xB45309u;
                            if (lotus_theme_contrast_ratio(fg, app_tokens_.bg_surface) < LOTUS_THEME_WCAG_AA_MIN) {
                                fg = app_tokens_.accent_text;
                            }
                        }
                        const uint32_t bg_tint = lotus_theme_alpha_blend(
                            LOTUS_RGBA(LOTUS_COLOR_R(fg), LOTUS_COLOR_G(fg), LOTUS_COLOR_B(fg), 28),
                            app_tokens_.bg_surface
                        );
                        draw_rounded_card(g, hrc, rx_ctrl, bg_tint, 0, 0.0f);
                        Gdiplus::SolidBrush hb(to_gdip(fg, cfg_.macro_enabled ? 255 : 150));
                        g.DrawString(
                            layout_.macro_hotkey_hint_text.c_str(),
                            -1,
                            &font_sm,
                            Gdiplus::RectF(
                                static_cast<float>(hrc.left + ui_scale_dip(8, dpi_)),
                                static_cast<float>(hrc.top),
                                std::max(20.0f, static_cast<float>(hrc.right - hrc.left - ui_scale_dip(16, dpi_))),
                                static_cast<float>(hrc.bottom - hrc.top)
                            ),
                            &fmt_wrap,
                            &hb
                        );
                    } else {
                        Gdiplus::SolidBrush hb(to_gdip(theme_muted_text_rgb(app_tokens_), cfg_.macro_enabled ? 255 : 150));
                        g.DrawString(
                            layout_.macro_hotkey_hint_text.c_str(),
                            -1,
                            &font_sm,
                            Gdiplus::RectF(
                                static_cast<float>(hrc.left),
                                static_cast<float>(hrc.top),
                                std::max(20.0f, static_cast<float>(hrc.right - hrc.left)),
                                static_cast<float>(hrc.bottom - hrc.top)
                            ),
                            &fmt_wrap,
                            &hb
                        );
                    }
                }
                draw_rounded_card(g, layout_.macro_list_rect, rx_ctrl, app_tokens_.bg_elevated, app_tokens_.border_rgba, 1.0f);
                if (!macro_error_.empty()) {
                    const uint32_t err_bg = lotus_theme_alpha_blend(
                        LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.danger),
                                   LOTUS_COLOR_G(app_tokens_.danger),
                                   LOTUS_COLOR_B(app_tokens_.danger), 28),
                        app_tokens_.bg_surface
                    );
                    draw_rounded_card(g, layout_.macro_error_rect, rx_ctrl, err_bg, 0, 0.0f);
                    Gdiplus::SolidBrush eb(to_gdip(app_tokens_.danger));
                    g.DrawString(
                        macro_error_.c_str(),
                        -1,
                        &font_sm,
                        Gdiplus::RectF(
                            static_cast<float>(layout_.macro_error_rect.left + ui_scale_dip(8, dpi_)),
                            static_cast<float>(layout_.macro_error_rect.top),
                            std::max(20.0f, static_cast<float>(layout_.macro_error_rect.right - layout_.macro_error_rect.left - ui_scale_dip(16, dpi_))),
                            static_cast<float>(layout_.macro_error_rect.bottom - layout_.macro_error_rect.top)
                        ),
                        &fmt_left,
                        &eb
                    );
                }
                if (layout_.filtered_macro_indices.empty()) {
                    Gdiplus::SolidBrush eb(to_gdip(theme_muted_text_rgb(app_tokens_)));
                    g.DrawString(
                        str_empty_list(lang).c_str(),
                        -1,
                        &font_sm,
                        Gdiplus::RectF(
                            static_cast<float>(layout_.macro_list_rect.left),
                            static_cast<float>(layout_.macro_list_rect.top),
                            static_cast<float>(layout_.macro_list_rect.right - layout_.macro_list_rect.left),
                            static_cast<float>(layout_.macro_list_rect.bottom - layout_.macro_list_rect.top)
                        ),
                        &fmt_center,
                        &eb
                    );
                }
            } else if (layout_.active_tab == SettingsTab::Apps) {
                draw_rounded_card(g, layout_.excluded_list_rect, rx_ctrl, app_tokens_.bg_elevated, app_tokens_.border_rgba, 1.0f);
                draw_rounded_card(g, layout_.special_list_rect, rx_ctrl, app_tokens_.bg_elevated, app_tokens_.border_rgba, 1.0f);
                if (cfg_.excluded_apps.empty()) {
                    Gdiplus::SolidBrush eb(to_gdip(theme_muted_text_rgb(app_tokens_)));
                    g.DrawString(
                        str_empty_list(lang).c_str(), -1, &font_sm,
                        Gdiplus::RectF(static_cast<float>(layout_.excluded_list_rect.left),
                                       static_cast<float>(layout_.excluded_list_rect.top),
                                       static_cast<float>(layout_.excluded_list_rect.right - layout_.excluded_list_rect.left),
                                       static_cast<float>(layout_.excluded_list_rect.bottom - layout_.excluded_list_rect.top)),
                        &fmt_center, &eb
                    );
                }
                if (layout_.special_case_keys.empty()) {
                    Gdiplus::SolidBrush eb(to_gdip(theme_muted_text_rgb(app_tokens_)));
                    g.DrawString(
                        str_empty_list(lang).c_str(), -1, &font_sm,
                        Gdiplus::RectF(static_cast<float>(layout_.special_list_rect.left),
                                       static_cast<float>(layout_.special_list_rect.top),
                                       static_cast<float>(layout_.special_list_rect.right - layout_.special_list_rect.left),
                                       static_cast<float>(layout_.special_list_rect.bottom - layout_.special_list_rect.top)),
                        &fmt_center, &eb
                    );
                }
            }
        }

        // 6. Child EDIT rounded frames (6px concentric)
        HWND foc = GetFocus();
        for (const auto& ep : layout_.edits) {
            if (!ep.visible) continue;
            HWND ed = edit_ctrls_[static_cast<int>(ep.id)];
            bool is_err = (!macro_error_.empty() &&
                           (ep.id == SettingsEditId::MacroKey || ep.id == SettingsEditId::MacroVal));
            if (!ep.enabled) {
                draw_rounded_card(g, ep.frame_rect, rx_ctrl, app_tokens_.bg_surface, app_tokens_.border_rgba, 1.0f);
            } else {
                draw_input_frame(g, ep.frame_rect, rx_ctrl, app_tokens_, (ed && foc == ed), is_err);
            }
        }

        // 7. All interactive layout items + 108px row labels
        for (size_t i = 0; i < layout_.items.size(); ++i) {
            const auto& item = layout_.items[i];
            const bool hov = item.enabled && (static_cast<int>(i) == hovered_idx_);
            const bool foc_item = item.enabled && (static_cast<int>(i) == focused_idx_);

            if (item.has_label) {
                const std::wstring& final_lbl =
                    (item.kind == SettingsItemKind::Dropdown || item.kind == SettingsItemKind::HotkeyRecorder)
                        ? item.label
                        : item.value_text;
                Gdiplus::SolidBrush lb(to_gdip(
                    item.muted ? theme_muted_text_rgb(app_tokens_) : app_tokens_.text_secondary,
                    item.muted ? 160 : 255
                ));
                g.DrawString(
                    final_lbl.c_str(),
                    -1,
                    &font_reg,
                    Gdiplus::RectF(
                        static_cast<float>(item.label_rect.left),
                        static_cast<float>(item.label_rect.top),
                        static_cast<float>(item.label_rect.right - item.label_rect.left),
                        static_cast<float>(item.label_rect.bottom - item.label_rect.top)
                    ),
                    &fmt_left,
                    &lb
                );
            }

            switch (item.kind) {
                case SettingsItemKind::StatusToggle:
                    draw_status_toggle_button(
                        g, item.rect, rx_ctrl, app_tokens_, item.label, font_bold, item.checked, hov, foc_item
                    );
                    break;

                case SettingsItemKind::ToggleSwitch:
                    draw_toggle_switch(g, item.rect, app_tokens_, item.checked, hov, foc_item);
                    break;

                case SettingsItemKind::SegmentedPill: {
                    LotusThemeTokens pill_tok = app_tokens_;
                    if (!item.enabled || item.muted) {
                        const uint32_t muted_rgb = theme_muted_text_rgb(app_tokens_);
                        pill_tok.text_primary = muted_rgb;
                        pill_tok.text_secondary = muted_rgb;
                        pill_tok.border_strong_rgba = app_tokens_.border_rgba;
                    }
                    draw_pill_button(
                        g,
                        item.rect,
                        rx_thumb,
                        pill_tok,
                        item.label,
                        item.selected ? font_bold : font_reg,
                        item.selected,
                        hov,
                        foc_item
                    );
                    break;
                }

                case SettingsItemKind::TabButton:
                    draw_tab_underline_button(
                        g,
                        item.rect,
                        rx_ctrl,
                        app_tokens_,
                        item.label,
                        item.selected ? font_bold : font_reg,
                        item.selected,
                        hov,
                        foc_item,
                        static_cast<float>(ui_scale_dip(2, dpi_))
                    );
                    break;

                case SettingsItemKind::Dropdown:
                    draw_dropdown_box(
                        g,
                        item.rect,
                        rx_ctrl,
                        app_tokens_,
                        item.value_text,
                        font_reg,
                        open_dropdown_id_ == item.id,
                        hov,
                        foc_item
                    );
                    break;

                case SettingsItemKind::ExpandToggle: {
                    draw_neutral_button(
                        g, item.rect, rx_ctrl, app_tokens_, item.label, font_reg,
                        false, true, hov, foc_item
                    );
                    const float chev_sz = static_cast<float>(ui_scale_dip(8, dpi_));
                    const float cx = static_cast<float>(item.rect.right - ui_scale_dip(14, dpi_));
                    const float cy = static_cast<float>(item.rect.top + item.rect.bottom) * 0.5f;
                    draw_chevron_icon(g, cx, cy, chev_sz, item.checked ? 1 : 0, app_tokens_.text_secondary, 1.4f);
                    break;
                }

                case SettingsItemKind::Checkbox:
                    draw_toggle_switch_row(
                        g, item.rect, app_tokens_, item.label, font_reg,
                        item.checked, hov, foc_item, item.muted, rx_ctrl, sw_w, sw_h
                    );
                    break;

                case SettingsItemKind::ActionButton:
                    if (is_macro_preset_id_sw(item.id)) {
                        const float x = static_cast<float>(item.rect.left);
                        const float y_c = static_cast<float>(item.rect.top);
                        const float w_c = static_cast<float>(item.rect.right - item.rect.left);
                        const float h_c = static_cast<float>(item.rect.bottom - item.rect.top);
                        if (w_c > 0.0f && h_c > 0.0f) {
                            uint32_t bg = app_tokens_.bg_elevated;
                            uint32_t bd = app_tokens_.border_rgba;
                            uint32_t fg = app_tokens_.text_secondary;
                            BYTE fg_a = 255;
                            float bd_w = 1.0f;
                            if (!item.enabled) {
                                bg = app_tokens_.bg_surface;
                                bd = app_tokens_.border_rgba;
                                fg = theme_muted_text_rgb(app_tokens_);
                                fg_a = 140;
                            } else if (item.selected) {
                                bg = lotus_theme_alpha_blend(app_tokens_.accent_subtle_rgba, app_tokens_.bg_elevated);
                                bd = foc_item
                                    ? LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.accent_solid),
                                                 LOTUS_COLOR_G(app_tokens_.accent_solid),
                                                 LOTUS_COLOR_B(app_tokens_.accent_solid), 255)
                                    : app_tokens_.accent_border_rgba;
                                bd_w = foc_item ? 1.5f : 1.0f;
                                fg = app_tokens_.accent_text;
                            } else {
                                bg = hov ? app_tokens_.bg_hover : app_tokens_.bg_elevated;
                                bd = foc_item
                                    ? LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.accent_solid),
                                                 LOTUS_COLOR_G(app_tokens_.accent_solid),
                                                 LOTUS_COLOR_B(app_tokens_.accent_solid), 255)
                                    : (hov ? app_tokens_.border_strong_rgba : app_tokens_.border_rgba);
                                bd_w = foc_item ? 1.5f : 1.0f;
                                fg = hov ? app_tokens_.text_primary : app_tokens_.text_secondary;
                            }
                            draw_rounded_card(g, item.rect, rx_thumb, bg, bd, bd_w);
                            Gdiplus::SolidBrush pb(to_gdip(fg, fg_a));
                            Gdiplus::RectF prc(x + 3.0f, y_c, std::max(6.0f, w_c - 6.0f), h_c);
                            g.DrawString(item.label.c_str(), -1, &font_sm, prc, &fmt_center, &pb);
                        }
                    } else {
                        draw_neutral_button(
                            g, item.rect, rx_ctrl, app_tokens_, item.label,
                            item.primary_accent ? font_bold : font_reg,
                            item.primary_accent, item.enabled, hov, foc_item
                        );
                    }
                    break;

                case SettingsItemKind::HotkeyRecorder: {
                    const float x = static_cast<float>(item.rect.left);
                    const float y_c = static_cast<float>(item.rect.top);
                    const float w_c = static_cast<float>(item.rect.right - item.rect.left);
                    const float h_c = static_cast<float>(item.rect.bottom - item.rect.top);
                    if (w_c <= 0.0f || h_c <= 0.0f) break;

                    const bool is_rec = (item.enabled && item.selected);
                    const bool is_err = (is_rec && layout_.macro_hotkey_is_error);
                    uint32_t bg_rgb = app_tokens_.bg_input;
                    uint32_t bd_rgba = app_tokens_.border_strong_rgba;
                    float bd_w = 1.0f;

                    if (!item.enabled) {
                        bg_rgb = app_tokens_.bg_surface;
                        bd_rgba = app_tokens_.border_rgba;
                    } else if (is_err) {
                        bg_rgb = lotus_theme_alpha_blend(app_tokens_.accent_subtle_rgba, app_tokens_.bg_input);
                        bd_rgba = LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.danger),
                                             LOTUS_COLOR_G(app_tokens_.danger),
                                             LOTUS_COLOR_B(app_tokens_.danger), 255);
                        bd_w = 1.5f;
                    } else if (is_rec || foc_item) {
                        bg_rgb = is_rec
                            ? lotus_theme_alpha_blend(app_tokens_.accent_subtle_rgba, app_tokens_.bg_input)
                            : (hov ? app_tokens_.bg_hover : app_tokens_.bg_input);
                        bd_rgba = LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.accent_solid),
                                             LOTUS_COLOR_G(app_tokens_.accent_solid),
                                             LOTUS_COLOR_B(app_tokens_.accent_solid), 255);
                        bd_w = 1.5f;
                    } else if (hov) {
                        bg_rgb = app_tokens_.bg_hover;
                    }

                    draw_rounded_card(g, item.rect, rx_ctrl, bg_rgb, bd_rgba, bd_w);

                    const float pad_in = static_cast<float>(ui_scale_dip(8, dpi_));
                    if (is_rec) {
                        const bool has_preview = !macro_hotkey_preview_.empty();
                        const uint32_t fg = has_preview ? app_tokens_.accent_text : app_tokens_.text_primary;
                        Gdiplus::SolidBrush tb(to_gdip(fg));
                        Gdiplus::RectF trc(x + pad_in, y_c, std::max(10.0f, w_c - pad_in * 2.0f), h_c);
                        g.DrawString(item.value_text.c_str(), -1, has_preview ? &font_bold : &font_sm, trc, &fmt_left, &tb);
                    } else {
                        const std::wstring chg_lbl = item.enabled ? ui_str(lang, LOTUS_STR_MACRO_KEY_CHANGE) : L"";
                        float right_reserved = 0.0f;
                        if (!chg_lbl.empty()) {
                            Gdiplus::RectF chg_m;
                            g.MeasureString(chg_lbl.c_str(), -1, &font_sm, Gdiplus::PointF(0, 0), &chg_m);
                            right_reserved = std::min(w_c * 0.42f, chg_m.Width + static_cast<float>(ui_scale_dip(8, dpi_)));
                            Gdiplus::StringFormat fmt_right;
                            fmt_right.SetAlignment(Gdiplus::StringAlignmentFar);
                            fmt_right.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                            fmt_right.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                            fmt_right.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                            Gdiplus::SolidBrush cb(to_gdip(theme_muted_text_rgb(app_tokens_)));
                            Gdiplus::RectF crc(x + w_c - pad_in - right_reserved, y_c, right_reserved, h_c);
                            g.DrawString(chg_lbl.c_str(), -1, &font_sm, crc, &fmt_right, &cb);
                        }
                        Gdiplus::SolidBrush tb(to_gdip(
                            item.enabled ? app_tokens_.text_primary : theme_muted_text_rgb(app_tokens_),
                            item.enabled ? 255 : 150
                        ));
                        Gdiplus::RectF trc(
                            x + pad_in,
                            y_c,
                            std::max(10.0f, w_c - pad_in * 2.0f - (right_reserved > 0.0f ? right_reserved + 4.0f : 0.0f)),
                            h_c
                        );
                        g.DrawString(item.value_text.c_str(), -1, &font_bold, trc, &fmt_left, &tb);
                    }
                    break;
                }

                case SettingsItemKind::ColorSwatch:
                    draw_rounded_card(
                        g,
                        item.rect,
                        rx_ctrl,
                        cfg_.theme.accent_custom_rgb,
                        foc_item
                            ? LOTUS_RGBA(LOTUS_COLOR_R(app_tokens_.accent_solid),
                                         LOTUS_COLOR_G(app_tokens_.accent_solid),
                                         LOTUS_COLOR_B(app_tokens_.accent_solid), 255)
                            : (hov ? LOTUS_RGBA(255, 255, 255, 220) : app_tokens_.border_strong_rgba),
                        (foc_item || hov) ? 1.8f : 1.0f
                    );
                    break;

                case SettingsItemKind::ListRow: {
                    const float rx = static_cast<float>(item.rect.left);
                    const float ry = static_cast<float>(item.rect.top);
                    const float rw = static_cast<float>(item.rect.right - item.rect.left);
                    const float rh = static_cast<float>(item.rect.bottom - item.rect.top);
                    Gdiplus::GraphicsPath rpath;
                    add_rounded_rect_path(rpath, rx, ry, rw, rh, 4.0f);
                    if (item.selected) {
                        Gdiplus::SolidBrush sf(to_gdip(app_tokens_.bg_hover));
                        g.FillPath(&sf, &rpath);
                        Gdiplus::Pen sp(to_gdip_argb(app_tokens_.border_strong_rgba), 1.0f);
                        g.DrawPath(&sp, &rpath);
                    } else if (hov) {
                        Gdiplus::SolidBrush hf(to_gdip(app_tokens_.bg_hover));
                        g.FillPath(&hf, &rpath);
                    }
                    if (foc_item) {
                        Gdiplus::Pen fp(to_gdip(app_tokens_.accent_solid), 1.25f);
                        g.DrawPath(&fp, &rpath);
                    }

                    if (!item.value_text.empty()) {
                        const float kw = static_cast<float>(ui_scale_dip(86, dpi_));
                        const uint32_t k_rgb = item.muted ? theme_muted_text_rgb(app_tokens_) : app_tokens_.text_primary;
                        const uint32_t v_rgb = item.muted ? theme_muted_text_rgb(app_tokens_) : app_tokens_.text_secondary;
                        const BYTE alpha = item.muted ? 150 : 255;
                        Gdiplus::SolidBrush kb(to_gdip(k_rgb, alpha));
                        g.DrawString(item.label.c_str(), -1, &font_sm_b,
                                     Gdiplus::RectF(rx + 6.0f, ry, kw, rh), &fmt_left, &kb);
                        Gdiplus::SolidBrush vb(to_gdip(v_rgb, alpha));
                        g.DrawString(item.value_text.c_str(), -1, &font_sm,
                                     Gdiplus::RectF(rx + kw + 10.0f, ry, std::max(20.0f, rw - kw - 14.0f), rh),
                                     &fmt_left, &vb);
                    } else {
                        const uint32_t t_rgb = item.muted ? theme_muted_text_rgb(app_tokens_) : app_tokens_.text_primary;
                        Gdiplus::SolidBrush tb(to_gdip(t_rgb, item.muted ? 150 : 255));
                        g.DrawString(item.label.c_str(), -1, item.selected ? &font_sm_b : &font_sm,
                                     Gdiplus::RectF(rx + 6.0f, ry, std::max(20.0f, rw - 12.0f), rh),
                                     &fmt_left, &tb);
                    }
                    break;
                }

                default:
                    break;
            }
        }

        // 8. Draw list scrollbar thumbs after ListRow hover/selection fills so they stay visible
        if (layout_.expanded) {
            if (layout_.active_tab == SettingsTab::Macros && !layout_.filtered_macro_indices.empty()) {
                draw_list_scrollbar_thumb(
                    g, layout_.macro_list_rect,
                    static_cast<int>(layout_.filtered_macro_indices.size()), kMacroListVisibleRows, macro_scroll_,
                    app_tokens_, dpi_
                );
            } else if (layout_.active_tab == SettingsTab::Apps) {
                if (!cfg_.excluded_apps.empty()) {
                    draw_list_scrollbar_thumb(
                        g, layout_.excluded_list_rect,
                        static_cast<int>(cfg_.excluded_apps.size()), 3, excluded_scroll_,
                        app_tokens_, dpi_
                    );
                }
                if (!layout_.special_case_keys.empty()) {
                    draw_list_scrollbar_thumb(
                        g, layout_.special_list_rect,
                        static_cast<int>(layout_.special_case_keys.size()), 2, special_scroll_,
                        app_tokens_, dpi_
                    );
                }
            }
        }
    }

    backbuffer_.blit(target_dc, w, h, need_full ? nullptr : dirty_rect);
}

LRESULT CALLBACK SettingsWindow::edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<SettingsWindow*>(GetPropW(hwnd, L"LotusSettingsWnd"));
    int idx = static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"LotusEditIdx")));
    WNDPROC orig = (self && idx >= 0 && idx < 6) ? self->orig_edit_procs_[idx] : nullptr;

    if (msg == WM_SETFOCUS) {
        if (self && self->macro_hotkey_recording_) {
            self->cancel_macro_hotkey_recording(true);
        }
        if (self && self->hwnd_) InvalidateRect(self->hwnd_, nullptr, FALSE);
    } else if (msg == WM_KILLFOCUS) {
        if (self && self->hwnd_) InvalidateRect(self->hwnd_, nullptr, FALSE);
    } else if (msg == WM_KEYDOWN && wParam == 'A' &&
               (GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
               (GetKeyState(VK_MENU) & 0x8000) == 0) {
        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        return 0;
    } else if (msg == WM_KEYDOWN && wParam == VK_TAB && self) {
        bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        self->cycle_focus_tab(shift_down ? -1 : 1);
        return 0;
    } else if (msg == WM_KEYDOWN && wParam == VK_ESCAPE && self) {
        self->hide();
        return 0;
    } else if (msg == WM_KEYDOWN && wParam == VK_RETURN && self) {
        if (idx == static_cast<int>(SettingsEditId::MacroKey) ||
            idx == static_cast<int>(SettingsEditId::MacroVal)) {
            self->click_item_by_id(SettingsItemId::BtnMacroAdd);
            return 0;
        }
        if (idx == static_cast<int>(SettingsEditId::ExcludedAppInput)) {
            self->click_item_by_id(SettingsItemId::BtnExcludedAdd);
            return 0;
        }
        if (idx == static_cast<int>(SettingsEditId::SpecialCaseInput)) {
            self->click_item_by_id(SettingsItemId::BtnSpecialAdd);
            return 0;
        }
        if (idx == static_cast<int>(SettingsEditId::AccentHexInput)) {
            self->apply_custom_accent_hex(self->get_edit_utf8(hwnd));
            return 0;
        }
    } else if (msg == WM_CHAR && (wParam == 0x01 || wParam == '\t' || wParam == 0x1B || wParam == '\r')) {
        return 0;
    }
    return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK SettingsWindow::window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) ctx->hwnd_ = hwnd;
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle_message(msg, wParam, lParam);
}

LRESULT SettingsWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETOBJECT:
            return a11y_slot_.handle_wm_getobject(hwnd_, wParam, lParam, [this]() {
                AccessibleWindowHost host;
                LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
                host.window_name = ui_str(lang, LOTUS_STR_SETTINGS_TITLE);
                struct ItemRef {
                    SettingsItemId id;
                    int extra_index;
                };
                std::vector<ItemRef> item_refs;
                for (size_t i = 0; i < layout_.items.size(); ++i) {
                    const auto& it = layout_.items[i];
                    if (!it.interactive) continue;
                    AccessibleItemInfo ai;
                    ai.client_rect = it.rect;
                    ai.name = it.label;
                    ai.value = it.value_text;
                    switch (it.kind) {
                        case SettingsItemKind::ToggleSwitch:
                        case SettingsItemKind::StatusToggle:
                        case SettingsItemKind::Checkbox:
                        case SettingsItemKind::ExpandToggle:
                            ai.role = ROLE_SYSTEM_CHECKBUTTON;
                            if (it.checked) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case SettingsItemKind::SegmentedPill:
                            ai.role = ROLE_SYSTEM_RADIOBUTTON;
                            if (it.checked || it.selected) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case SettingsItemKind::TabButton:
                            ai.role = ROLE_SYSTEM_PAGETAB;
                            if (it.selected) ai.state |= STATE_SYSTEM_SELECTED;
                            break;
                        case SettingsItemKind::Dropdown:
                            ai.role = ROLE_SYSTEM_DROPLIST;
                            break;
                        case SettingsItemKind::ListRow:
                            ai.role = ROLE_SYSTEM_LISTITEM;
                            if (it.selected) ai.state |= STATE_SYSTEM_SELECTED;
                            break;
                        case SettingsItemKind::HotkeyRecorder:
                            ai.role = ROLE_SYSTEM_PUSHBUTTON;
                            if (it.selected) ai.state |= STATE_SYSTEM_PRESSED;
                            break;
                        default:
                            ai.role = ROLE_SYSTEM_PUSHBUTTON;
                            if (is_macro_preset_id_sw(it.id)) {
                                ai.value.clear();
                                if (it.selected) ai.state |= STATE_SYSTEM_CHECKED;
                            }
                            break;
                    }
                    if (!it.enabled) {
                        ai.state |= STATE_SYSTEM_UNAVAILABLE;
                    }
                    if (static_cast<int>(i) == focused_idx_) {
                        host.focused_child_index = static_cast<int>(host.items.size());
                    }
                    item_refs.push_back(ItemRef{ it.id, it.extra_index });
                    host.items.push_back(std::move(ai));
                }
                if (layout_.expanded && layout_.active_tab == SettingsTab::Macros &&
                    !layout_.macro_hotkey_hint_text.empty() &&
                    layout_.macro_hotkey_hint_rect.bottom > layout_.macro_hotkey_hint_rect.top) {
                    AccessibleItemInfo hint_ai;
                    hint_ai.client_rect = layout_.macro_hotkey_hint_rect;
                    hint_ai.name = layout_.macro_hotkey_hint_text;
                    hint_ai.role = layout_.macro_hotkey_is_error ? ROLE_SYSTEM_ALERT : ROLE_SYSTEM_STATICTEXT;
                    hint_ai.state = STATE_SYSTEM_READONLY;
                    hint_ai.has_default_action = false;
                    host.items.push_back(std::move(hint_ai));
                }
                host.on_do_default_action = [this, item_refs](int child_idx) {
                    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) return;
                    if (child_idx < 0 || static_cast<size_t>(child_idx) >= item_refs.size()) return;
                    const ItemRef target = item_refs[static_cast<size_t>(child_idx)];
                    for (const auto& it : layout_.items) {
                        if (it.id == target.id && it.extra_index == target.extra_index &&
                            it.interactive && it.enabled) {
                            activate_item(it);
                            break;
                        }
                    }
                };
                return host;
            });

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            HWND child_ed = reinterpret_cast<HWND>(lParam);
            bool disabled_macro_ed = !cfg_.macro_enabled &&
                (child_ed == edit_ctrls_[static_cast<int>(SettingsEditId::MacroSearch)] ||
                 child_ed == edit_ctrls_[static_cast<int>(SettingsEditId::MacroKey)] ||
                 child_ed == edit_ctrls_[static_cast<int>(SettingsEditId::MacroVal)]);
            SetTextColor(hdc, lotus_theme_to_colorref(
                disabled_macro_ed ? theme_muted_text_rgb(app_tokens_) : app_tokens_.text_primary));
            SetBkColor(hdc, lotus_theme_to_colorref(app_tokens_.bg_input));
            return reinterpret_cast<LRESULT>(edit_bg_brush_);
        }

        case WM_COMMAND:
            if (HIWORD(wParam) == EN_CHANGE) {
                handle_edit_change(LOWORD(wParam));
                return 0;
            }
            break;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd_, &ps);
            paint(dc, &ps.rcPaint);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_PRINTCLIENT:
            paint(reinterpret_cast<HDC>(wParam), nullptr);
            return 0;

        case WM_MOUSEMOVE: {
            if (!mouse_tracking_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                if (TrackMouseEvent(&tme)) mouse_tracking_ = true;
            }
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (drag_scroll_target_ != 0 && expanded_) {
                auto apply_drag = [&](const RECT& rc, int total_items, int visible_rows, int& scroll_val) {
                    const int max_s = std::max(0, total_items - visible_rows);
                    if (max_s <= 0) {
                        scroll_val = 0;
                        return;
                    }
                    const int pad = ui_scale_dip(4, dpi_);
                    const int top = rc.top + pad;
                    const int track_h = std::max(1, static_cast<int>(rc.bottom - rc.top) - pad * 2);
                    const float ratio = std::max(0.0f, std::min(1.0f, static_cast<float>(pt.y - top) / static_cast<float>(track_h)));
                    int next_s = static_cast<int>(ratio * static_cast<float>(max_s) + 0.5f);
                    scroll_val = std::max(0, std::min(next_s, max_s));
                };
                int old_macro = macro_scroll_;
                int old_excl = excluded_scroll_;
                int old_spec = special_scroll_;
                if (drag_scroll_target_ == 1 && active_tab_ == SettingsTab::Macros) {
                    apply_drag(layout_.macro_list_rect, static_cast<int>(layout_.filtered_macro_indices.size()), kMacroListVisibleRows, macro_scroll_);
                } else if (drag_scroll_target_ == 2 && active_tab_ == SettingsTab::Apps) {
                    apply_drag(layout_.excluded_list_rect, static_cast<int>(cfg_.excluded_apps.size()), 3, excluded_scroll_);
                } else if (drag_scroll_target_ == 3 && active_tab_ == SettingsTab::Apps) {
                    apply_drag(layout_.special_list_rect, static_cast<int>(layout_.special_case_keys.size()), 2, special_scroll_);
                }
                if (macro_scroll_ != old_macro || excluded_scroll_ != old_excl || special_scroll_ != old_spec) {
                    recompute_layout_only();
                }
                return 0;
            }
            int idx = hit_test_settings(layout_, pt);
            if (idx != hovered_idx_) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_idx_ >= 0 && hovered_idx_ < n) ? &layout_.items[static_cast<size_t>(hovered_idx_)].rect : nullptr;
                const RECT* new_r = (idx >= 0 && idx < n) ? &layout_.items[static_cast<size_t>(idx)].rect : nullptr;
                hovered_idx_ = idx;
                invalidate_item_transition(hwnd_, old_r, new_r);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hovered_idx_ != -1) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_idx_ >= 0 && hovered_idx_ < n) ? &layout_.items[static_cast<size_t>(hovered_idx_)].rect : nullptr;
                hovered_idx_ = -1;
                invalidate_item_transition(hwnd_, old_r, nullptr);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            drag_scroll_target_ = 0;
            pressed_idx_ = -1;
            if (expanded_) {
                const int sb_hit_w = ui_scale_dip(14, dpi_);
                auto hit_sb = [&](const RECT& rc, int total_items, int visible_rows) {
                    if (total_items <= visible_rows) return false;
                    RECT sb{ rc.right - sb_hit_w, rc.top, rc.right, rc.bottom };
                    return PtInRect(&sb, pt) != FALSE;
                };
                if (active_tab_ == SettingsTab::Macros && hit_sb(layout_.macro_list_rect, static_cast<int>(layout_.filtered_macro_indices.size()), kMacroListVisibleRows)) {
                    drag_scroll_target_ = 1;
                } else if (active_tab_ == SettingsTab::Apps && hit_sb(layout_.excluded_list_rect, static_cast<int>(cfg_.excluded_apps.size()), 3)) {
                    drag_scroll_target_ = 2;
                } else if (active_tab_ == SettingsTab::Apps && hit_sb(layout_.special_list_rect, static_cast<int>(layout_.special_case_keys.size()), 2)) {
                    drag_scroll_target_ = 3;
                }
                if (drag_scroll_target_ != 0) {
                    cancel_macro_hotkey_recording(true);
                    SetCapture(hwnd_);
                    SendMessageW(hwnd_, WM_MOUSEMOVE, wParam, lParam);
                    return 0;
                }
            }
            pressed_idx_ = hit_test_settings(layout_, pt);
            if (macro_hotkey_recording_ && pressed_idx_ < 0) {
                cancel_macro_hotkey_recording(true);
            }
            has_press_down_ = true;
            if (pressed_idx_ >= 0 && IsWindowVisible(hwnd_)) {
                SetCapture(hwnd_);
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            drag_scroll_target_ = 0;
            pressed_idx_ = -1;
            has_press_down_ = false;
            return 0;

        case WM_LBUTTONUP: {
            if (drag_scroll_target_ != 0) {
                drag_scroll_target_ = 0;
                pressed_idx_ = -1;
                has_press_down_ = false;
                if (GetCapture() == hwnd_) ReleaseCapture();
                return 0;
            }
            if (GetCapture() == hwnd_) {
                ReleaseCapture();
            }
            bool had_down = has_press_down_;
            int expected = pressed_idx_;
            has_press_down_ = false;
            pressed_idx_ = -1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_settings(layout_, pt);
            if (idx >= 0 && (!had_down || idx == expected)) {
                const SettingsItemRect clicked_item = layout_.items[static_cast<size_t>(idx)];
                if (macro_hotkey_recording_ && clicked_item.id != SettingsItemId::MacroHotkeyRecorder) {
                    cancel_macro_hotkey_recording(true);
                }
                focused_idx_ = idx;
                activate_item(clicked_item);
            }
            return 0;
        }

        case WM_KILLFOCUS:
            if (macro_hotkey_recording_) {
                cancel_macro_hotkey_recording(true);
            }
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && macro_hotkey_recording_) {
                cancel_macro_hotkey_recording(true);
            }
            break;

        case WM_SYSKEYDOWN:
            if (handle_macro_hotkey_keydown(wParam, lParam)) {
                return 0;
            }
            break;

        case WM_KEYDOWN: {
            if (handle_macro_hotkey_keydown(wParam, lParam)) {
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                if (dropdown_.is_visible()) {
                    dropdown_.dismiss();
                } else {
                    hide();
                }
                return 0;
            }
            if (wParam == VK_TAB) {
                bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                cycle_focus_tab(shift_down ? -1 : 1);
                return 0;
            }
            if (wParam == VK_DOWN) {
                move_focus(1);
                return 0;
            }
            if (wParam == VK_UP) {
                move_focus(-1);
                return 0;
            }
            if (wParam == VK_LEFT || wParam == VK_RIGHT) {
                if (focused_idx_ >= 0 && static_cast<size_t>(focused_idx_) < layout_.items.size() &&
                    layout_.items[static_cast<size_t>(focused_idx_)].kind == SettingsItemKind::TabButton) {
                    const int dir = (wParam == VK_RIGHT) ? 1 : -1;
                    int cur_t = static_cast<int>(active_tab_);
                    int next_t = (cur_t + dir + 4) % 4;
                    set_active_tab(static_cast<SettingsTab>(next_t));
                    return 0;
                }
                move_focus((wParam == VK_RIGHT) ? 1 : -1);
                return 0;
            }
            if ((wParam == VK_SPACE || wParam == VK_RETURN) &&
                focused_idx_ >= 0 &&
                static_cast<size_t>(focused_idx_) < layout_.items.size()) {
                const auto& item = layout_.items[static_cast<size_t>(focused_idx_)];
                if (item.interactive && item.enabled) {
                    NotifyWinEvent(EVENT_OBJECT_STATECHANGE, hwnd_, OBJID_CLIENT, CHILDID_SELF);
                    activate_item(item);
                }
                return 0;
            }
            break;
        }

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (handle_macro_hotkey_keyup(wParam, lParam)) {
                return 0;
            }
            break;

        case WM_CHAR:
        case WM_SYSCHAR:
            if (macro_hotkey_recording_) {
                return 0;
            }
            if (msg == WM_CHAR && (wParam == VK_TAB || wParam == VK_ESCAPE || wParam == VK_RETURN)) {
                return 0;
            }
            break;

        case WM_MOUSEWHEEL: {
            if (!expanded_) break;
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int step = (delta > 0) ? -1 : 1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd_, &pt);
            if (active_tab_ == SettingsTab::Macros) {
                int max_s = std::max(0, static_cast<int>(layout_.filtered_macro_indices.size()) - kMacroListVisibleRows);
                macro_scroll_ = std::max(0, std::min(macro_scroll_ + step, max_s));
                recompute_layout_only();
                return 0;
            } else if (active_tab_ == SettingsTab::Apps) {
                if (PtInRect(&layout_.special_list_rect, pt)) {
                    int max_s = std::max(0, static_cast<int>(layout_.special_case_keys.size()) - 2);
                    special_scroll_ = std::max(0, std::min(special_scroll_ + step, max_s));
                } else if (PtInRect(&layout_.excluded_list_rect, pt)) {
                    int max_s = std::max(0, static_cast<int>(cfg_.excluded_apps.size()) - 3);
                    excluded_scroll_ = std::max(0, std::min(excluded_scroll_ + step, max_s));
                } else {
                    break;
                }
                recompute_layout_only();
                return 0;
            }
            break;
        }

        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            if (msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || is_system_theme_change_msg(msg, lParam) ||
                (lParam != 0 && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"Accessibility") == 0)) {
                lotus_theme_invalidate_win_os_cache();
                LotusThemeTokens app_t{};
                LotusThemeTokens tray_t{};
                lotus_theme_resolve_from_config(&cfg_.theme, false, &app_t);
                lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_t);
                refresh_theme(app_t, tray_t);
                return 0;
            }
            break;

        case WM_DPICHANGED:
            set_dpi(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;

        case WM_CLOSE:
            hide();
            return 0;

        case WM_DESTROY:
            a11y_slot_.detach();
            dropdown_.dismiss();
            backbuffer_.release();
            font_cache_.release();
            for (int i = 0; i < 6; ++i) {
                if (edit_ctrls_[i] && orig_edit_procs_[i]) {
                    SetWindowLongPtrW(edit_ctrls_[i], GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig_edit_procs_[i]));
                    RemovePropW(edit_ctrls_[i], L"LotusSettingsWnd");
                    RemovePropW(edit_ctrls_[i], L"LotusEditIdx");
                }
                edit_ctrls_[i] = nullptr;
                orig_edit_procs_[i] = nullptr;
            }
            hwnd_ = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace lotus::win
