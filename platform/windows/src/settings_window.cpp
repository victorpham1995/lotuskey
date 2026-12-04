#include "settings_window.h"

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

bool contains_ci_sw(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    std::string h = WinConfigManager::to_lower_ascii(haystack);
    std::string n = WinConfigManager::to_lower_ascii(needle);
    return h.find(n) != std::string::npos;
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
    UINT dpi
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

    auto add_edit = [&](SettingsEditId id, const RECT& frame, bool vis, const std::wstring& cue) {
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
        ep.cue_text = cue;
        layout.edits.push_back(std::move(ep));
    };

    auto add_segmented_row = [&](int row_y,
                                 const std::wstring& row_label,
                                 int count,
                                 const SettingsItemId* ids,
                                 const std::wstring* labels,
                                 const bool* selected_flags) {
        RECT track_rc{ ctrl_x, row_y, ctrl_x + ctrl_w, row_y + row_h };
        layout.segmented_tracks.push_back(track_rc);

        const int seg_inner_w = ctrl_w - track_pad * 2;
        const int pw = (seg_inner_w - seg_gap * (count - 1)) / count;
        RECT lbl_rc{ pad_x, row_y, pad_x + label_col, row_y + row_h };

        int px = ctrl_x + track_pad;
        for (int i = 0; i < count; ++i) {
            SettingsItemRect p;
            p.id = ids[i];
            p.kind = SettingsItemKind::SegmentedPill;
            int right_x = (i == count - 1) ? (ctrl_x + ctrl_w - track_pad) : (px + pw);
            p.rect = RECT{ px, row_y + track_pad, right_x, row_y + row_h - track_pad };
            if (i == 0 && !row_label.empty()) {
                p.label_rect = lbl_rc;
                p.has_label = true;
                p.value_text = row_label;
            }
            p.label = labels[i];
            p.selected = selected_flags[i];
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

        const int sw_w = ui_scale_dip(174, dpi);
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
            struct MacroToggle {
                SettingsItemId id;
                bool checked;
                LotusStringId str_id;
            };
            const MacroToggle mtogs[3] = {
                { SettingsItemId::OptMacroEnable, cfg.macro_enabled,         LOTUS_STR_OPT_MACRO_ENABLE },
                { SettingsItemId::OptMacroCap,    cfg.auto_capitalize_macro, LOTUS_STR_OPT_MACRO_CAP },
                { SettingsItemId::OptMacroOff,    cfg.macro_in_off_mode,     LOTUS_STR_OPT_MACRO_OFF }
            };
            for (const auto& mt : mtogs) {
                SettingsItemRect chk;
                chk.id = mt.id;
                chk.kind = SettingsItemKind::Checkbox;
                chk.rect = RECT{ pad_x, y, pad_x + inner_w, y + chk_h };
                chk.checked = mt.checked;
                chk.label = ui_str(lang, mt.str_id);
                layout.items.push_back(std::move(chk));
                y += chk_h + ui_scale_dip(2, dpi);
            }
            y += ui_scale_dip(4, dpi);

            // Search box
            add_edit(
                SettingsEditId::MacroSearch,
                RECT{ pad_x, y, pad_x + inner_w, y + row_h },
                true,
                ui_str(lang, LOTUS_STR_PH_MACRO_SEARCH)
            );
            y += row_h + row_gap;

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
                    RECT{ pad_x, y, pad_x + key_w, y + row_h },
                    true,
                    ui_str(lang, LOTUS_STR_PH_MACRO_KEY)
                );
                add_edit(
                    SettingsEditId::MacroVal,
                    RECT{ val_x, y, val_x + val_w, y + row_h },
                    true,
                    ui_str(lang, LOTUS_STR_PH_MACRO_VAL)
                );

                SettingsItemRect add_b;
                add_b.id = SettingsItemId::BtnMacroAdd;
                add_b.kind = SettingsItemKind::ActionButton;
                add_b.rect = RECT{ val_x + val_w + g, y, val_x + val_w + g + btn_add_w, y + row_h };
                add_b.primary_accent = false;
                add_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_ADD);
                layout.items.push_back(std::move(add_b));

                SettingsItemRect del_b;
                del_b.id = SettingsItemId::BtnMacroDel;
                del_b.kind = SettingsItemKind::ActionButton;
                del_b.rect = RECT{ pad_x + inner_w - btn_del_w, y, pad_x + inner_w, y + row_h };
                del_b.enabled = (selected_macro_idx >= 0 && static_cast<size_t>(selected_macro_idx) < macros.count);
                del_b.interactive = del_b.enabled;
                del_b.label = ui_str(lang, LOTUS_STR_BTN_MACRO_DEL);
                layout.items.push_back(std::move(del_b));

                y += row_h + ui_scale_dip(5, dpi);
            }

            if (!macro_error_msg.empty()) {
                const int err_h = ui_scale_dip(22, dpi);
                layout.macro_error_rect = RECT{ pad_x, y, pad_x + inner_w, y + err_h };
                y += err_h + ui_scale_dip(5, dpi);
            }

            // Filtered macro list (up to 4 visible rows)
            for (size_t i = 0; i < macros.count && i < LOTUS_MAX_MACROS; ++i) {
                if (macro_filter_utf8.empty() ||
                    contains_ci_sw(macros.entries[i].key, macro_filter_utf8) ||
                    contains_ci_sw(macros.entries[i].val, macro_filter_utf8)) {
                    layout.filtered_macro_indices.push_back(static_cast<int>(i));
                }
            }

            const int list_row_h = ui_scale_dip(22, dpi);
            const int vis_rows = 4;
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
                row.label = utf8_to_wstring(macros.entries[m_idx].key);
                row.value_text = utf8_to_wstring(macros.entries[m_idx].val);
                layout.items.push_back(std::move(row));
            }
            y += list_h;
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
                br_c.label = ui_str(lang, LOTUS_STR_OPT_IME_BROWSER);
                layout.items.push_back(std::move(br_c));

                SettingsItemRect uwp_c;
                uwp_c.id = SettingsItemId::OptImeUwp;
                uwp_c.kind = SettingsItemKind::Checkbox;
                uwp_c.rect = RECT{ col2_x, y, pad_x + inner_w, y + chk_h };
                uwp_c.checked = cfg.ime_uwp;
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
    dropdown_.dismiss();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
    }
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
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
    edit_font_ = CreateFontW(
        -ui_scale_dip(12, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
    );
    if (edit_bg_brush_) {
        DeleteObject(edit_bg_brush_);
    }
    edit_bg_brush_ = create_theme_brush(app_tokens_.bg_input);

    for (int i = 0; i < 6; ++i) {
        HWND ed = edit_ctrls_[i];
        if (!ed) continue;
        if (edit_font_) {
            SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        }
        apply_dark_mode_to_child_control(ed, app_tokens_.is_dark);
        InvalidateRect(ed, nullptr, TRUE);
    }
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
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::hide() {
    dropdown_.dismiss();
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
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
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    macros_ = macros;
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    expanded_ = !cfg_.compact_mode;
    if (!hwnd_) return;
    LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
    SetWindowTextW(hwnd_, ui_str(lang, LOTUS_STR_SETTINGS_TITLE).c_str());
    update_edit_styles_and_fonts();
    sync_hex_edit_from_config();
    rebuild_layout_and_resize();
    apply_chrome();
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

void SettingsWindow::set_dpi(UINT dpi) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi) return;
    dpi_ = dpi;
    if (!hwnd_) return;
    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    update_edit_styles_and_fonts();
    rebuild_layout_and_resize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_expanded(bool expanded) {
    expanded_ = expanded;
    cfg_.compact_mode = !expanded;
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::set_active_tab(SettingsTab tab) {
    active_tab_ = tab;
    if (!expanded_) {
        expanded_ = true;
        cfg_.compact_mode = false;
    }
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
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
        dpi_
    );
    sync_edit_placements_and_cues();
    if (!hwnd_) return;

    int win_w = 0;
    int win_h = 0;
    adjust_client_window_size(hwnd_, layout_.width_px, layout_.height_px, dpi_, win_w, win_h);
    RECT cur{};
    GetWindowRect(hwnd_, &cur);
    RECT wa = get_monitor_work_area_for_window(hwnd_);
    RECT clamped = clamp_rect_to_work_area(cur.left, cur.top, win_w, win_h, wa);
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
    if (!config_dir_.empty()) {
        WinConfigManager::save_to_dir(config_dir_, cfg_);
    }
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
            macro_error_, dpi_
        );
    }
    if (callbacks_.on_config_changed) {
        callbacks_.on_config_changed(cfg_, toggled_enabled, autostart_changed);
    }
}

void SettingsWindow::persist_and_notify_macros() {
    if (!config_dir_.empty()) {
        WinConfigManager::save_macros_to_dir(config_dir_, macros_);
    }
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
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
                persist_and_notify_config(false, false);
            }
            return;

        case SettingsItemId::SysLangEn:
            if (cfg_.ui_lang != "en") {
                cfg_.ui_lang = "en";
                macro_error_.clear();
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
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptMacroCap:
            cfg_.auto_capitalize_macro = !cfg_.auto_capitalize_macro;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptMacroOff:
            cfg_.macro_in_off_mode = !cfg_.macro_in_off_mode;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::BtnMacroAdd:
            add_or_update_macro(
                get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroKey)]),
                get_edit_utf8(edit_ctrls_[static_cast<int>(SettingsEditId::MacroVal)])
            );
            return;

        case SettingsItemId::BtnMacroDel:
            delete_selected_macro();
            return;

        case SettingsItemId::MacroRow:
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
            cfg_.ime_browser = !cfg_.ime_browser;
            persist_and_notify_config(false, false);
            return;
        case SettingsItemId::OptImeUwp:
            cfg_.ime_uwp = !cfg_.ime_uwp;
            persist_and_notify_config(false, false);
            return;

        case SettingsItemId::BtnOpenConverter:
            if (callbacks_.on_open_converter) {
                callbacks_.on_open_converter();
            }
            return;

        case SettingsItemId::BtnResetDefaults: {
            bool prev_compact = !expanded_;
            WinConfig def = WinConfigManager::default_config();
            def.compact_mode = prev_compact;
            bool autostart_diff = (def.autostart != cfg_.autostart || def.run_as_admin != cfg_.run_as_admin);
            bool enabled_diff = (def.enabled != cfg_.enabled);
            cfg_ = def;
            macro_error_.clear();
            selected_excluded_idx_ = -1;
            selected_special_idx_ = -1;
            sync_hex_edit_from_config();
            persist_and_notify_config(enabled_diff, autostart_diff);
            if (callbacks_.on_reset_defaults) {
                callbacks_.on_reset_defaults(cfg_);
            }
            return;
        }

        default:
            return;
    }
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
        uint32_t rgb = 0;
        if (lotus_theme_parse_hex(hex.c_str(), &rgb)) {
            cfg_.theme.accent_custom_rgb = rgb;
            cfg_.theme.accent_source = LOTUS_ACCENT_CUSTOM;
            persist_and_notify_config(false, false);
        }
    }
}

void SettingsWindow::paint(HDC target_dc) {
    if (!hwnd_ || !target_dc) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem_dc = CreateCompatibleDC(target_dc);
    if (!mem_dc) return;
    HBITMAP bmp = CreateCompatibleBitmap(target_dc, w, h);
    if (!bmp) {
        DeleteDC(mem_dc);
        return;
    }
    HGDIOBJ old = SelectObject(mem_dc, bmp);

    {
        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());

        // Anti-Slop flush canvas (#121214 dark / #FFFFFF light) — zero nested card boxes
        Gdiplus::SolidBrush bg(to_gdip(app_tokens_.bg_surface));
        g.FillRectangle(&bg, 0, 0, w, h);

        Gdiplus::FontFamily ff(L"Segoe UI");
        const float px_title = static_cast<float>(ui_scale_dip(14, dpi_));
        const float px_reg = static_cast<float>(ui_scale_dip(12, dpi_));
        const float px_sm = static_cast<float>(ui_scale_dip(11, dpi_));
        Gdiplus::Font font_title(&ff, px_title, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font font_reg(&ff, px_reg, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font font_bold(&ff, px_reg, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font font_sm(&ff, px_sm, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font font_sm_b(&ff, px_sm, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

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
            draw_input_frame(g, ep.frame_rect, rx_ctrl, app_tokens_, (ed && foc == ed), is_err);
        }

        // 7. All interactive layout items + 108px row labels
        for (size_t i = 0; i < layout_.items.size(); ++i) {
            const auto& item = layout_.items[i];
            const bool hov = (static_cast<int>(i) == hovered_idx_);

            if (item.has_label) {
                const std::wstring& final_lbl =
                    (item.kind == SettingsItemKind::Dropdown) ? item.label : item.value_text;
                Gdiplus::SolidBrush lb(to_gdip(app_tokens_.text_secondary));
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
                        g, item.rect, rx_ctrl, app_tokens_, item.label, font_bold, item.checked, hov, false
                    );
                    break;

                case SettingsItemKind::ToggleSwitch:
                    draw_toggle_switch(g, item.rect, app_tokens_, item.checked, hov, false);
                    break;

                case SettingsItemKind::SegmentedPill:
                    draw_pill_button(
                        g,
                        item.rect,
                        rx_thumb,
                        app_tokens_,
                        item.label,
                        item.selected ? font_bold : font_reg,
                        item.selected,
                        hov,
                        false
                    );
                    break;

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
                        false,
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
                        false
                    );
                    break;

                case SettingsItemKind::ExpandToggle: {
                    draw_neutral_button(
                        g, item.rect, rx_ctrl, app_tokens_, item.label, font_reg,
                        false, true, hov, false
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
                        item.checked, hov, false, false, rx_ctrl, sw_w, sw_h
                    );
                    break;

                case SettingsItemKind::ActionButton:
                    draw_neutral_button(
                        g, item.rect, rx_ctrl, app_tokens_, item.label,
                        item.primary_accent ? font_bold : font_reg,
                        item.primary_accent, item.enabled, hov, false
                    );
                    break;

                case SettingsItemKind::ColorSwatch:
                    draw_rounded_card(
                        g,
                        item.rect,
                        rx_ctrl,
                        cfg_.theme.accent_custom_rgb,
                        hov ? LOTUS_RGBA(255, 255, 255, 220) : app_tokens_.border_strong_rgba,
                        hov ? 1.8f : 1.0f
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

                    if (!item.value_text.empty()) {
                        const float kw = static_cast<float>(ui_scale_dip(86, dpi_));
                        Gdiplus::SolidBrush kb(to_gdip(app_tokens_.text_primary));
                        g.DrawString(item.label.c_str(), -1, &font_sm_b,
                                     Gdiplus::RectF(rx + 6.0f, ry, kw, rh), &fmt_left, &kb);
                        Gdiplus::SolidBrush vb(to_gdip(app_tokens_.text_secondary));
                        g.DrawString(item.value_text.c_str(), -1, &font_sm,
                                     Gdiplus::RectF(rx + kw + 10.0f, ry, std::max(20.0f, rw - kw - 14.0f), rh),
                                     &fmt_left, &vb);
                    } else {
                        Gdiplus::SolidBrush tb(to_gdip(app_tokens_.text_primary));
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
    }

    BitBlt(target_dc, 0, 0, w, h, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
}

LRESULT CALLBACK SettingsWindow::edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<SettingsWindow*>(GetPropW(hwnd, L"LotusSettingsWnd"));
    int idx = static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(hwnd, L"LotusEditIdx")));
    WNDPROC orig = (self && idx >= 0 && idx < 6) ? self->orig_edit_procs_[idx] : nullptr;

    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        if (self && self->hwnd_) InvalidateRect(self->hwnd_, nullptr, FALSE);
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

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, lotus_theme_to_colorref(app_tokens_.text_primary));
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
            paint(dc);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_PRINTCLIENT:
            paint(reinterpret_cast<HDC>(wParam));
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
            int idx = hit_test_settings(layout_, pt);
            if (idx != hovered_idx_) {
                hovered_idx_ = idx;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hovered_idx_ != -1) {
                hovered_idx_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONUP: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_settings(layout_, pt);
            if (idx >= 0) {
                activate_item(layout_.items[static_cast<size_t>(idx)]);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (!expanded_) break;
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int step = (delta > 0) ? -1 : 1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd_, &pt);
            if (active_tab_ == SettingsTab::Macros) {
                int max_s = std::max(0, static_cast<int>(layout_.filtered_macro_indices.size()) - 4);
                macro_scroll_ = std::max(0, std::min(macro_scroll_ + step, max_s));
                rebuild_layout_and_resize();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            } else if (active_tab_ == SettingsTab::Apps) {
                if (PtInRect(&layout_.special_list_rect, pt)) {
                    int max_s = std::max(0, static_cast<int>(layout_.special_case_keys.size()) - 2);
                    special_scroll_ = std::max(0, std::min(special_scroll_ + step, max_s));
                } else {
                    int max_s = std::max(0, static_cast<int>(cfg_.excluded_apps.size()) - 3);
                    excluded_scroll_ = std::max(0, std::min(excluded_scroll_ + step, max_s));
                }
                rebuild_layout_and_resize();
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;
        }

        case WM_SETTINGCHANGE:
            if (is_system_theme_change_msg(msg, lParam)) {
                LotusThemeTokens app_t{};
                LotusThemeTokens tray_t{};
                lotus_theme_resolve_from_config(&cfg_.theme, false, &app_t);
                lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_t);
                refresh_theme(app_t, tray_t);
                return 0;
            }
            break;

        case WM_DPICHANGED:
            set_dpi(HIWORD(wParam));
            return 0;

        case WM_CLOSE:
            hide();
            return 0;

        case WM_DESTROY:
            dropdown_.dismiss();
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
