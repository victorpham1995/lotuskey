#include "quick_menu.h"
#include "ui_a11y_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>

namespace lotus::win {

namespace {

constexpr wchar_t kQuickMenuClassName[] = L"LotusKeyQuickMenuHUD_v1";

int normalize_charset_qm(int charset_id) {
    return lotus_normalize_charset_id(charset_id);
}

std::wstring charset_label_qm(LotusLang lang, int charset_id) {
    int norm = normalize_charset_qm(charset_id);
    switch (norm) {
        case LOTUS_CHARSET_COMBINING_CFG: return ui_str(lang, LOTUS_STR_CS_COMBINING);
        case LOTUS_CHARSET_TCVN3_CFG:     return ui_str(lang, LOTUS_STR_CS_TCVN3);
        case LOTUS_CHARSET_VNI_WIN_CFG:   return ui_str(lang, LOTUS_STR_CS_VNI_WIN);
        case LOTUS_CHARSET_UNICODE:
        default:                          return ui_str(lang, LOTUS_STR_CS_UNICODE);
    }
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

} // namespace

std::wstring format_quick_menu_hint(const WinConfig& cfg) {
    LotusLang lang = lotus_lang_from_str(cfg.ui_lang.c_str());
    const bool has_grave = (WinConfigManager::to_lower_ascii(cfg.mode_menu_key) != "none");
    const std::wstring toggle_badge = format_hotkey_badge(cfg.toggle_shortcut);

    std::wstring hint;
    auto append_part = [&](const std::wstring& part) {
        if (part.empty()) return;
        if (!hint.empty()) hint += L" \u2022 ";
        hint += part;
    };

    if (lang == LOTUS_LANG_EN) {
        if (has_grave) {
            append_part(L"`` type `");
        }
        if (!toggle_badge.empty()) {
            append_part(toggle_badge + L" switch");
        }
        append_part(L"Esc close");
    } else {
        if (has_grave) {
            append_part(L"`` g\u00f5 `");
        }
        if (!toggle_badge.empty()) {
            append_part(toggle_badge + L" \u0111\u1ed5i");
        }
        append_part(L"Esc \u0111\u00f3ng");
    }
    return hint;
}

QuickMenuLayout compute_quick_menu_layout(
    const WinConfig& cfg,
    bool charset_dropdown_open,
    UINT dpi
) {
    if (dpi < 96) dpi = 96;
    LotusLang lang = lotus_lang_from_str(cfg.ui_lang.c_str());

    const int width_px = ui_scale_dip(kQuickMenuWidthDip, dpi);
    const int pad_x = ui_scale_dip(12, dpi);
    const int pad_y = ui_scale_dip(10, dpi);
    const int inner_w = width_px - pad_x * 2;
    const int gap_y = ui_scale_dip(10, dpi);
    const int norm_cs = normalize_charset_qm(cfg.charset);

    QuickMenuLayout layout;
    layout.width_px = width_px;
    layout.dpi = dpi;

    int y = pad_y;

    // 1. Header row (Monogram L·K + "Lotus Key" / Status + [Space] + Switch)
    const int header_h = ui_scale_dip(36, dpi);
    {
        const int icon_sz = ui_scale_dip(22, dpi);
        layout.header_icon_rect = RECT{ pad_x, y + (header_h - icon_sz) / 2, pad_x + icon_sz, y + (header_h + icon_sz) / 2 };

        const int sw_w = ui_scale_dip(36, dpi);
        const int sw_h = ui_scale_dip(20, dpi);
        layout.switch_rect = RECT{
            pad_x + inner_w - sw_w,
            y + (header_h - sw_h) / 2,
            pad_x + inner_w,
            y + (header_h + sw_h) / 2
        };

        QuickMenuItemRect hdr;
        hdr.id = QuickMenuItemId::ToggleEnabled;
        hdr.kind = QuickMenuItemKind::HeaderSwitch;
        hdr.rect = RECT{ pad_x, y, pad_x + inner_w, y + header_h };
        hdr.interactive = true;
        hdr.checked = cfg.enabled;
        hdr.label = ui_str(lang, cfg.enabled ? LOTUS_STR_VN_STATUS_ON : LOTUS_STR_VN_STATUS_OFF);
        hdr.keycap = L"Space";
        layout.items.push_back(std::move(hdr));
        y += header_h + gap_y;
        layout.divider_ys.push_back(y);
        y += gap_y;
    }

    // 2. 3 Input Method Pills inside shared neutral segmented track with [1], [2], [3] keycaps
    {
        const int pill_h = ui_scale_dip(28, dpi);
        const int track_pad = ui_scale_dip(2, dpi);
        const int pill_gap = ui_scale_dip(2, dpi);
        layout.segmented_track_rect = RECT{ pad_x, y, pad_x + inner_w, y + pill_h };

        const int seg_w = inner_w - track_pad * 2;
        const int w_telex = ui_scale_dip(82, dpi);
        const int w_vni = ui_scale_dip(74, dpi);
        const int w_both = seg_w - w_telex - w_vni - pill_gap * 2;

        struct ModeDef {
            QuickMenuItemId id;
            int mode;
            int w;
            LotusStringId str_id;
            const wchar_t* key;
        };
        const ModeDef defs[3] = {
            { QuickMenuItemId::ImTelex,    LOTUS_IM_TELEX,     w_telex, LOTUS_STR_IM_TELEX,     L"1" },
            { QuickMenuItemId::ImVni,      LOTUS_IM_VNI,       w_vni,   LOTUS_STR_IM_VNI,       L"2" },
            { QuickMenuItemId::ImTelexVni, LOTUS_IM_TELEX_VNI, w_both,  LOTUS_STR_IM_TELEX_VNI, L"3" }
        };

        int px = pad_x + track_pad;
        for (const auto& def : defs) {
            QuickMenuItemRect item;
            item.id = def.id;
            item.kind = QuickMenuItemKind::ModePill;
            item.rect = RECT{ px, y + track_pad, px + def.w, y + pill_h - track_pad };
            item.interactive = true;
            item.checked = (cfg.input_method == def.mode);
            item.label = ui_str(lang, def.str_id);
            item.keycap = def.key;
            layout.items.push_back(std::move(item));
            px += def.w + pill_gap;
        }
        y += pill_h + gap_y;
        layout.divider_ys.push_back(y);
        y += gap_y;
    }

    // 3. Compact Charset Selector + Inline Expandable List
    {
        const int row_h = ui_scale_dip(28, dpi);
        const int lbl_w = ui_scale_dip(68, dpi);
        const int col_gap = ui_scale_dip(8, dpi);

        layout.charset_label_rect = RECT{ pad_x, y, pad_x + lbl_w, y + row_h };

        QuickMenuItemRect cs;
        cs.id = QuickMenuItemId::CharsetSelector;
        cs.kind = QuickMenuItemKind::DropdownRow;
        cs.rect = RECT{ pad_x + lbl_w + col_gap, y, pad_x + inner_w, y + row_h };
        cs.interactive = true;
        cs.expanded = charset_dropdown_open;
        cs.label = charset_label_qm(lang, norm_cs);
        layout.items.push_back(std::move(cs));
        y += row_h;

        if (charset_dropdown_open) {
            y += ui_scale_dip(4, dpi);
            const int opt_h = ui_scale_dip(24, dpi);
            const int opt_gap = ui_scale_dip(2, dpi);
            struct CsDef {
                QuickMenuItemId id;
                int val;
                LotusStringId str_id;
            };
            const CsDef cs_defs[4] = {
                { QuickMenuItemId::CharsetUnicode,   LOTUS_CHARSET_UNICODE,       LOTUS_STR_CS_UNICODE },
                { QuickMenuItemId::CharsetCombining, LOTUS_CHARSET_COMBINING_CFG, LOTUS_STR_CS_COMBINING },
                { QuickMenuItemId::CharsetTcvn3,     LOTUS_CHARSET_TCVN3_CFG,     LOTUS_STR_CS_TCVN3 },
                { QuickMenuItemId::CharsetVniWin,    LOTUS_CHARSET_VNI_WIN_CFG,   LOTUS_STR_CS_VNI_WIN }
            };
            for (int i = 0; i < 4; ++i) {
                QuickMenuItemRect opt;
                opt.id = cs_defs[i].id;
                opt.kind = QuickMenuItemKind::CharsetOption;
                opt.rect = RECT{ pad_x + lbl_w + col_gap, y, pad_x + inner_w, y + opt_h };
                opt.interactive = true;
                opt.checked = (norm_cs == cs_defs[i].val);
                opt.label = ui_str(lang, cs_defs[i].str_id);
                layout.items.push_back(std::move(opt));
                y += opt_h + (i < 3 ? opt_gap : 0);
            }
        }
        y += gap_y;
        layout.divider_ys.push_back(y);
        y += gap_y;
    }

    // 4. 3 Quick Toggles (Flush directly on bg_surface — zero nested box)
    {
        const int chk_h = ui_scale_dip(24, dpi);
        const int chk_gap = ui_scale_dip(3, dpi);

        struct OptDef {
            QuickMenuItemId id;
            bool checked;
            LotusStringId str_id;
        };
        const OptDef opts[3] = {
            { QuickMenuItemId::OptBilingual, cfg.smart_bilingual,    LOTUS_STR_OPT_BILINGUAL },
            { QuickMenuItemId::OptModern,    cfg.modern_orthography, LOTUS_STR_OPT_MODERN },
            { QuickMenuItemId::OptMacro,     cfg.macro_enabled,      LOTUS_STR_OPT_MACRO_ENABLE }
        };

        for (int i = 0; i < 3; ++i) {
            QuickMenuItemRect item;
            item.id = opts[i].id;
            item.kind = QuickMenuItemKind::CheckRow;
            item.rect = RECT{ pad_x, y, pad_x + inner_w, y + chk_h };
            item.interactive = true;
            item.checked = opts[i].checked;
            item.label = ui_str(lang, opts[i].str_id);
            layout.items.push_back(std::move(item));
            y += chk_h + (i < 2 ? chk_gap : 0);
        }

        y += gap_y;
        layout.divider_ys.push_back(y);
        y += gap_y;
    }

    // 5. [C] Chuyển mã & [S] Cài đặt buttons
    {
        const int btn_h = ui_scale_dip(28, dpi);
        const int btn_gap = ui_scale_dip(8, dpi);
        const int btn_w = (inner_w - btn_gap) / 2;

        QuickMenuItemRect btn_c;
        btn_c.id = QuickMenuItemId::ActionConverter;
        btn_c.kind = QuickMenuItemKind::ActionButton;
        btn_c.rect = RECT{ pad_x, y, pad_x + btn_w, y + btn_h };
        btn_c.interactive = true;
        btn_c.label = ui_str(lang, LOTUS_STR_BTN_CONVERTER);
        btn_c.keycap = L"C";
        layout.items.push_back(std::move(btn_c));

        QuickMenuItemRect btn_s;
        btn_s.id = QuickMenuItemId::ActionSettings;
        btn_s.kind = QuickMenuItemKind::ActionButton;
        btn_s.rect = RECT{ pad_x + btn_w + btn_gap, y, pad_x + inner_w, y + btn_h };
        btn_s.interactive = true;
        btn_s.label = ui_str(lang, LOTUS_STR_QM_OPEN_SETUP);
        btn_s.keycap = L"S";
        layout.items.push_back(std::move(btn_s));

        y += btn_h + gap_y;
        layout.divider_ys.push_back(y);
        y += ui_scale_dip(6, dpi);
    }

    // 6. Dynamic Shortcut Hint Footer
    {
        const int hint_h = ui_scale_dip(18, dpi);
        QuickMenuItemRect hint;
        hint.id = QuickMenuItemId::None;
        hint.kind = QuickMenuItemKind::HintFooter;
        hint.rect = RECT{ pad_x, y, pad_x + inner_w, y + hint_h };
        hint.interactive = false;
        hint.label = format_quick_menu_hint(cfg);
        layout.items.push_back(std::move(hint));
        y += hint_h;
    }

    layout.height_px = y + pad_y;
    return layout;
}

int hit_test_quick_menu(const QuickMenuLayout& layout, POINT client_pt) {
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const auto& item = layout.items[i];
        if (!item.interactive) continue;
        if (PtInRect(&item.rect, client_pt) != FALSE) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

RECT compute_quick_menu_anchor_rect(
    POINT anchor_pt,
    const RECT& work_area,
    int width_px,
    int height_px,
    int offset_px
) {
    const int wa_w = std::max(1, static_cast<int>(work_area.right - work_area.left));
    const int wa_h = std::max(1, static_cast<int>(work_area.bottom - work_area.top));
    const int w = std::min(std::max(1, width_px), wa_w);
    const int h = std::min(std::max(1, height_px), wa_h);

    int x = anchor_pt.x + offset_px;
    int y = anchor_pt.y + offset_px;

    if (x + w > work_area.right) {
        x = anchor_pt.x - w - offset_px;
    }
    if (y + h > work_area.bottom) {
        y = anchor_pt.y - h - offset_px;
    }
    return clamp_rect_to_work_area(x, y, w, h, work_area);
}

POINT query_caret_or_cursor_anchor() {
    POINT pt{};
    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD tid = GetWindowThreadProcessId(fg, nullptr);
        if (tid != 0) {
            GUITHREADINFO gti{};
            gti.cbSize = sizeof(gti);
            if (GetGUIThreadInfo(tid, &gti) && gti.hwndCaret &&
                (gti.rcCaret.right > gti.rcCaret.left || gti.rcCaret.bottom > gti.rcCaret.top)) {
                POINT caret_pt{ gti.rcCaret.left, gti.rcCaret.bottom };
                if (ClientToScreen(gti.hwndCaret, &caret_pt)) {
                    return caret_pt;
                }
            }
        }
    }
    GetCursorPos(&pt);
    return pt;
}

QuickMenuActionResult dispatch_quick_menu_key(WPARAM vk_code, WinConfig& cfg) {
    QuickMenuActionResult res;
    switch (vk_code) {
        case VK_SPACE:
            cfg.enabled = !cfg.enabled;
            res.handled = true;
            res.config_changed = true;
            res.toggled_enabled = true;
            res.action = QuickMenuKeyAction::ToggledEnabled;
            return res;

        case '1':
        case VK_NUMPAD1:
            if (cfg.input_method != LOTUS_IM_TELEX) {
                cfg.input_method = LOTUS_IM_TELEX;
                res.config_changed = true;
            }
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            return res;

        case '2':
        case VK_NUMPAD2:
            if (cfg.input_method != LOTUS_IM_VNI) {
                cfg.input_method = LOTUS_IM_VNI;
                res.config_changed = true;
            }
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            return res;

        case '3':
        case VK_NUMPAD3:
            if (cfg.input_method != LOTUS_IM_TELEX_VNI) {
                cfg.input_method = LOTUS_IM_TELEX_VNI;
                res.config_changed = true;
            }
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            return res;

        case 'C':
            res.handled = true;
            res.should_dismiss = true;
            res.action = QuickMenuKeyAction::OpenConverter;
            return res;

        case 'S':
            res.handled = true;
            res.should_dismiss = true;
            res.action = QuickMenuKeyAction::OpenSettings;
            return res;

        case VK_ESCAPE:
            res.handled = true;
            res.should_dismiss = true;
            res.action = QuickMenuKeyAction::Dismiss;
            return res;

        default:
            break;
    }
    return res;
}

QuickMenuActionResult apply_quick_menu_item_action(
    QuickMenuItemId id,
    WinConfig& cfg,
    bool& charset_dropdown_open
) {
    QuickMenuActionResult res;
    switch (id) {
        case QuickMenuItemId::ToggleEnabled:
            cfg.enabled = !cfg.enabled;
            res.handled = true;
            res.config_changed = true;
            res.toggled_enabled = true;
            res.action = QuickMenuKeyAction::ToggledEnabled;
            return res;

        case QuickMenuItemId::ImTelex:
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            if (cfg.input_method != LOTUS_IM_TELEX) {
                cfg.input_method = LOTUS_IM_TELEX;
                res.config_changed = true;
            }
            return res;

        case QuickMenuItemId::ImVni:
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            if (cfg.input_method != LOTUS_IM_VNI) {
                cfg.input_method = LOTUS_IM_VNI;
                res.config_changed = true;
            }
            return res;

        case QuickMenuItemId::ImTelexVni:
            res.handled = true;
            res.action = QuickMenuKeyAction::SetInputMethod;
            if (cfg.input_method != LOTUS_IM_TELEX_VNI) {
                cfg.input_method = LOTUS_IM_TELEX_VNI;
                res.config_changed = true;
            }
            return res;

        case QuickMenuItemId::CharsetSelector:
            charset_dropdown_open = !charset_dropdown_open;
            res.handled = true;
            res.charset_list_toggled = true;
            return res;

        case QuickMenuItemId::CharsetUnicode:
            cfg.charset = LOTUS_CHARSET_UNICODE;
            charset_dropdown_open = false;
            res.handled = true;
            res.config_changed = true;
            res.charset_list_toggled = true;
            return res;

        case QuickMenuItemId::CharsetCombining:
            cfg.charset = LOTUS_CHARSET_COMBINING_CFG;
            charset_dropdown_open = false;
            res.handled = true;
            res.config_changed = true;
            res.charset_list_toggled = true;
            return res;

        case QuickMenuItemId::CharsetTcvn3:
            cfg.charset = LOTUS_CHARSET_TCVN3_CFG;
            charset_dropdown_open = false;
            res.handled = true;
            res.config_changed = true;
            res.charset_list_toggled = true;
            return res;

        case QuickMenuItemId::CharsetVniWin:
            cfg.charset = LOTUS_CHARSET_VNI_WIN_CFG;
            charset_dropdown_open = false;
            res.handled = true;
            res.config_changed = true;
            res.charset_list_toggled = true;
            return res;

        case QuickMenuItemId::OptBilingual:
            cfg.smart_bilingual = !cfg.smart_bilingual;
            res.handled = true;
            res.config_changed = true;
            return res;

        case QuickMenuItemId::OptModern:
            cfg.modern_orthography = !cfg.modern_orthography;
            res.handled = true;
            res.config_changed = true;
            return res;

        case QuickMenuItemId::OptMacro:
            cfg.macro_enabled = !cfg.macro_enabled;
            res.handled = true;
            res.config_changed = true;
            return res;

        case QuickMenuItemId::ActionConverter:
            res.handled = true;
            res.should_dismiss = true;
            res.action = QuickMenuKeyAction::OpenConverter;
            return res;

        case QuickMenuItemId::ActionSettings:
            res.handled = true;
            res.should_dismiss = true;
            res.action = QuickMenuKeyAction::OpenSettings;
            return res;

        default:
            break;
    }
    return res;
}

// ---------------------------------------------------------------------------
// QuickMenuWindow
// ---------------------------------------------------------------------------

QuickMenuWindow::~QuickMenuWindow() {
    destroy();
}

bool QuickMenuWindow::create(HINSTANCE hinstance, HWND owner_hwnd) {
    if (hwnd_) return true;
    hinstance_ = hinstance ? hinstance : GetModuleHandleW(nullptr);
    owner_hwnd_ = owner_hwnd;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
    wc.lpfnWndProc = QuickMenuWindow::window_proc;
    wc.hInstance = hinstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kQuickMenuClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kQuickMenuClassName,
        ui_str(LOTUS_LANG_VI, LOTUS_STR_QUICK_MENU_TITLE).c_str(),
        WS_POPUP | WS_CLIPCHILDREN,
        0, 0, kQuickMenuWidthDip, 280,
        owner_hwnd_,
        nullptr,
        hinstance_,
        this
    );
    if (!hwnd_) return false;

    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    apply_chrome();
    return true;
}

void QuickMenuWindow::destroy() {
    a11y_slot_.detach();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
    }
    backbuffer_.release();
    font_cache_.release();
    destroy_window_app_icons(app_icon_big_, app_icon_small_);
}

void QuickMenuWindow::set_callbacks(QuickMenuCallbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

bool QuickMenuWindow::is_visible() const {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void QuickMenuWindow::show_near_caret_or_cursor(
    const WinConfig& cfg,
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens,
    UINT dpi
) {
    POINT pt = query_caret_or_cursor_anchor();
    show_at(pt, cfg, app_tokens, tray_tokens, dpi);
}

void QuickMenuWindow::show_at(
    POINT anchor_pt,
    const WinConfig& cfg,
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens,
    UINT dpi
) {
    if (!hwnd_ && !create(hinstance_, owner_hwnd_)) return;

    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    dpi_ = (dpi >= 96) ? dpi : query_point_dpi(anchor_pt);
    last_anchor_pt_ = anchor_pt;
    charset_open_ = false;
    hovered_idx_ = -1;
    focused_idx_ = -1;

    SetWindowTextW(hwnd_, ui_str(lotus_lang_from_str(cfg_.ui_lang.c_str()), LOTUS_STR_QUICK_MENU_TITLE).c_str());
    rebuild_layout_and_resize(false);
    apply_chrome();

    suppressing_deactivate_ = true;
    SetForegroundWindow(hwnd_);
    ShowWindow(hwnd_, SW_SHOW);
    SetFocus(hwnd_);
    suppressing_deactivate_ = false;
    last_open_tick_ = GetTickCount64();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void QuickMenuWindow::dismiss() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) {
        backbuffer_.release();
        return;
    }
    ShowWindow(hwnd_, SW_HIDE);
    backbuffer_.release();
    charset_open_ = false;
    hovered_idx_ = -1;
    focused_idx_ = -1;
    mouse_tracking_ = false;
}

void QuickMenuWindow::update_state(
    const WinConfig& cfg,
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens
) {
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    if (!hwnd_) return;
    SetWindowTextW(hwnd_, ui_str(lotus_lang_from_str(cfg_.ui_lang.c_str()), LOTUS_STR_QUICK_MENU_TITLE).c_str());
    apply_chrome();
    if (IsWindowVisible(hwnd_)) {
        rebuild_layout_and_resize(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void QuickMenuWindow::refresh_theme(
    const LotusThemeTokens& app_tokens,
    const LotusThemeTokens& tray_tokens
) {
    app_tokens_ = app_tokens;
    tray_tokens_ = tray_tokens;
    if (!hwnd_) return;
    apply_chrome();
    if (IsWindowVisible(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void QuickMenuWindow::set_dpi(UINT dpi) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi) return;
    dpi_ = dpi;
    if (hwnd_) {
        apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
        if (IsWindowVisible(hwnd_)) {
            rebuild_layout_and_resize(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void QuickMenuWindow::rebuild_layout_and_resize(bool keep_current_pos) {
    layout_ = compute_quick_menu_layout(cfg_, charset_open_, dpi_);

    POINT probe = last_anchor_pt_;
    RECT cur_rc{};
    if (keep_current_pos && hwnd_ && GetWindowRect(hwnd_, &cur_rc)) {
        probe = POINT{ cur_rc.left, cur_rc.top };
    }
    RECT wa = get_monitor_work_area_for_point(probe);

    RECT target;
    if (keep_current_pos && hwnd_ && GetWindowRect(hwnd_, &cur_rc)) {
        target = clamp_rect_to_work_area(cur_rc.left, cur_rc.top, layout_.width_px, layout_.height_px, wa);
    } else {
        target = compute_quick_menu_anchor_rect(
            last_anchor_pt_,
            wa,
            layout_.width_px,
            layout_.height_px,
            ui_scale_dip(10, dpi_)
        );
    }

    if (hwnd_) {
        SetWindowPos(
            hwnd_,
            HWND_TOPMOST,
            target.left,
            target.top,
            target.right - target.left,
            target.bottom - target.top,
            SWP_NOACTIVATE
        );
        apply_chrome();
    }
}

void QuickMenuWindow::apply_chrome() {
    if (!hwnd_) return;
    DwmApplyResult res = apply_adaptive_window_chrome(
        hwnd_,
        app_tokens_,
        cfg_.theme,
        WindowBackdropKind::TransientAcrylic,
        ui_scale_dip(kWindowOuterRadiusDip, dpi_)
    );
    corner_applied_ = res.corner_applied;
}

void QuickMenuWindow::handle_action_result(const QuickMenuActionResult& res) {
    if (!res.handled) return;

    if (res.config_changed) {
        WinConfigManager::normalize(cfg_);
        rebuild_layout_and_resize(true);
        if (hwnd_) {
            NotifyWinEvent(EVENT_OBJECT_STATECHANGE, hwnd_, OBJID_CLIENT, CHILDID_SELF);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        if (callbacks_.on_config_changed) {
            callbacks_.on_config_changed(cfg_, res.toggled_enabled);
        }
    } else if (res.charset_list_toggled) {
        rebuild_layout_and_resize(true);
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }

    if (res.should_dismiss) {
        dismiss();
        if (res.action == QuickMenuKeyAction::OpenConverter && callbacks_.on_open_converter) {
            callbacks_.on_open_converter();
        } else if (res.action == QuickMenuKeyAction::OpenSettings && callbacks_.on_open_settings) {
            callbacks_.on_open_settings();
        }
    }
}

void QuickMenuWindow::move_focus(int delta) {
    if (layout_.items.empty()) return;
    int n = static_cast<int>(layout_.items.size());
    int idx = (focused_idx_ >= 0 && focused_idx_ < n) ? focused_idx_ : -1;
    for (int step = 0; step < n; ++step) {
        if (idx < 0) {
            idx = (delta >= 0) ? 0 : (n - 1);
        } else {
            idx = (idx + delta + n) % n;
        }
        if (layout_.items[static_cast<size_t>(idx)].interactive) {
            focused_idx_ = idx;
            if (hwnd_) {
                LONG child_id = 0;
                for (int k = 0; k <= idx; ++k) {
                    if (layout_.items[static_cast<size_t>(k)].interactive) ++child_id;
                }
                if (child_id > 0) {
                    NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, child_id);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return;
        }
    }
}

void QuickMenuWindow::paint(HDC target_dc, const RECT* dirty_rect) {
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

        Gdiplus::SolidBrush bg(to_gdip(app_tokens_.bg_surface));
        g.FillRectangle(&bg, 0, 0, w, h);

        uint32_t border_rgb = lotus_theme_alpha_blend(app_tokens_.border_strong_rgba, app_tokens_.bg_surface);
        Gdiplus::Pen border_pen(to_gdip(border_rgb), 1.0f);
        if (!corner_applied_) {
            Gdiplus::GraphicsPath bpath;
            add_rounded_rect_path(
                bpath, 0.5f, 0.5f,
                static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f,
                static_cast<float>(ui_scale_dip(kWindowOuterRadiusDip, dpi_))
            );
            g.DrawPath(&border_pen, &bpath);
        } else {
            g.DrawRectangle(&border_pen, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
        }

        const Gdiplus::Font& font_reg = font_cache_.reg();
        const Gdiplus::Font& font_bold = font_cache_.bold();
        const Gdiplus::Font& font_sm = font_cache_.sm();
        const Gdiplus::Font& font_kbd = font_cache_.kbd();

        Gdiplus::StringFormat fmt_left;
        fmt_left.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt_left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt_left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat fmt_center;
        fmt_center.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        const float rx_ctrl = static_cast<float>(ui_scale_dip(kControlInnerRadiusDip, dpi_));
        const float rx_thumb = static_cast<float>(ui_scale_dip(kSegmentedThumbRadiusDip, dpi_));
        const float sw_w = static_cast<float>(ui_scale_dip(34, dpi_));
        const float sw_h = static_cast<float>(ui_scale_dip(18, dpi_));
        LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());

        // Flush 1px hairline section dividers
        for (int dy : layout_.divider_ys) {
            draw_hairline_divider(g, 0.0f, static_cast<float>(dy), static_cast<float>(w), app_tokens_);
        }

        // Neutral segmented track (#0E0E11 dark / #E8E6E0 light)
        if (layout_.segmented_track_rect.right > layout_.segmented_track_rect.left) {
            draw_segmented_track(g, layout_.segmented_track_rect, rx_ctrl, app_tokens_);
        }

        // Draw Charset label
        {
            std::wstring cs_lbl = ui_str_clean(lang, LOTUS_STR_LBL_CHARSET);
            Gdiplus::SolidBrush txt(to_gdip(app_tokens_.text_secondary));
            Gdiplus::RectF rcf(
                static_cast<float>(layout_.charset_label_rect.left),
                static_cast<float>(layout_.charset_label_rect.top),
                static_cast<float>(layout_.charset_label_rect.right - layout_.charset_label_rect.left),
                static_cast<float>(layout_.charset_label_rect.bottom - layout_.charset_label_rect.top)
            );
            g.DrawString(cs_lbl.c_str(), -1, &font_reg, rcf, &fmt_left, &txt);
        }

        for (size_t i = 0; i < layout_.items.size(); ++i) {
            const auto& item = layout_.items[i];
            const bool hov = (static_cast<int>(i) == hovered_idx_);
            const bool foc = (static_cast<int>(i) == focused_idx_);

            switch (item.kind) {
                case QuickMenuItemKind::HeaderSwitch: {
                    const float ix = static_cast<float>(layout_.header_icon_rect.left);
                    const float iy = static_cast<float>(layout_.header_icon_rect.top);
                    const float isz = static_cast<float>(layout_.header_icon_rect.right - layout_.header_icon_rect.left);
                    draw_brand_monogram_lk(
                        g, ix, iy, isz,
                        app_tokens_.text_primary,
                        app_tokens_.accent_solid,
                        item.checked
                    );

                    // Title ("Lotus Key") + status text
                    const float text_x = static_cast<float>(layout_.header_icon_rect.right + ui_scale_dip(8, dpi_));
                    const float cap_w = static_cast<float>(ui_scale_dip(42, dpi_));
                    const float cap_h = static_cast<float>(ui_scale_dip(18, dpi_));
                    const float cap_gap = static_cast<float>(ui_scale_dip(6, dpi_));
                    const float cap_x = static_cast<float>(layout_.switch_rect.left) - cap_gap - cap_w;
                    const float cap_y = static_cast<float>(item.rect.top) +
                        (static_cast<float>(item.rect.bottom - item.rect.top) - cap_h) * 0.5f;

                    const float title_w = std::max(20.0f, cap_x - cap_gap - text_x);
                    const float top_y = static_cast<float>(item.rect.top);
                    const float half_h = static_cast<float>(item.rect.bottom - item.rect.top) * 0.5f;

                    Gdiplus::SolidBrush tbrush(to_gdip(app_tokens_.text_primary));
                    g.DrawString(ui_str(lang, LOTUS_STR_APP_NAME).c_str(), -1, &font_bold,
                                 Gdiplus::RectF(text_x, top_y, title_w, half_h), &fmt_left, &tbrush);

                    Gdiplus::SolidBrush sbrush(to_gdip(item.checked ? app_tokens_.accent_text : theme_muted_text_rgb(app_tokens_)));
                    g.DrawString(item.label.c_str(), -1, &font_sm,
                                 Gdiplus::RectF(text_x, top_y + half_h - 1.0f, title_w, half_h + 1.0f), &fmt_left, &sbrush);

                    // [Space] keycap
                    Gdiplus::GraphicsPath kpath;
                    add_rounded_rect_path(kpath, cap_x, cap_y, cap_w, cap_h, 4.0f);
                    Gdiplus::SolidBrush kfill(to_gdip(app_tokens_.bg_elevated));
                    g.FillPath(&kfill, &kpath);
                    Gdiplus::Pen kpen(to_gdip_argb(app_tokens_.border_strong_rgba), 1.0f);
                    g.DrawPath(&kpen, &kpath);
                    Gdiplus::SolidBrush ktxt(to_gdip(app_tokens_.text_secondary));
                    g.DrawString(item.keycap.c_str(), -1, &font_kbd, Gdiplus::RectF(cap_x, cap_y, cap_w, cap_h), &fmt_center, &ktxt);

                    // Toggle switch
                    draw_toggle_switch(g, layout_.switch_rect, app_tokens_, item.checked, hov, foc);
                    break;
                }

                case QuickMenuItemKind::ModePill:
                    draw_pill_button(
                        g,
                        item.rect,
                        rx_thumb,
                        app_tokens_,
                        item.label,
                        item.checked ? font_bold : font_reg,
                        item.checked,
                        hov,
                        foc,
                        item.keycap,
                        &font_kbd
                    );
                    break;

                case QuickMenuItemKind::DropdownRow:
                    draw_dropdown_box(
                        g,
                        item.rect,
                        rx_ctrl,
                        app_tokens_,
                        item.label,
                        font_reg,
                        item.expanded,
                        hov,
                        foc
                    );
                    break;

                case QuickMenuItemKind::CharsetOption: {
                    const float x = static_cast<float>(item.rect.left);
                    const float y = static_cast<float>(item.rect.top);
                    const float iw = static_cast<float>(item.rect.right - item.rect.left);
                    const float ih = static_cast<float>(item.rect.bottom - item.rect.top);
                    Gdiplus::GraphicsPath rpath;
                    add_rounded_rect_path(rpath, x, y, iw, ih, 4.0f);
                    if (hov) {
                        Gdiplus::SolidBrush hf(to_gdip(app_tokens_.bg_hover));
                        g.FillPath(&hf, &rpath);
                    } else if (item.checked) {
                        Gdiplus::SolidBrush sf(to_gdip(app_tokens_.bg_elevated));
                        g.FillPath(&sf, &rpath);
                    }
                    if (foc) {
                        Gdiplus::Pen fp(to_gdip(app_tokens_.accent_solid), 1.25f);
                        g.DrawPath(&fp, &rpath);
                    }
                    float right_lim = x + iw - 8.0f;
                    if (item.checked) {
                        const float csz = static_cast<float>(ui_scale_dip(10, dpi_));
                        draw_checkmark_icon(g, right_lim - csz * 0.5f, y + ih * 0.5f, csz, app_tokens_.accent_text, 1.5f);
                        right_lim -= csz + 4.0f;
                    }
                    Gdiplus::SolidBrush tb(to_gdip(app_tokens_.text_primary));
                    g.DrawString(item.label.c_str(), -1, item.checked ? &font_bold : &font_reg,
                                 Gdiplus::RectF(x + 8.0f, y, std::max(10.0f, right_lim - (x + 8.0f)), ih),
                                 &fmt_left, &tb);
                    break;
                }

                case QuickMenuItemKind::CheckRow:
                    draw_toggle_switch_row(
                        g, item.rect, app_tokens_, item.label, font_reg,
                        item.checked, hov, foc, false, rx_ctrl, sw_w, sw_h
                    );
                    break;

                case QuickMenuItemKind::ActionButton:
                    draw_neutral_button(
                        g,
                        item.rect,
                        rx_ctrl,
                        app_tokens_,
                        item.label,
                        font_reg,
                        false,
                        true,
                        hov,
                        foc,
                        item.keycap,
                        &font_kbd
                    );
                    break;

                case QuickMenuItemKind::HintFooter: {
                    const float x = static_cast<float>(item.rect.left);
                    const float y = static_cast<float>(item.rect.top);
                    const float iw = static_cast<float>(item.rect.right - item.rect.left);
                    const float ih = static_cast<float>(item.rect.bottom - item.rect.top);

                    Gdiplus::SolidBrush hb(to_gdip(theme_muted_text_rgb(app_tokens_)));
                    g.DrawString(item.label.c_str(), -1, &font_sm,
                                 Gdiplus::RectF(x, y, iw, ih),
                                 &fmt_left, &hb);
                    break;
                }

                default:
                    break;
            }
        }
    }

    backbuffer_.blit(target_dc, w, h, need_full ? nullptr : dirty_rect);
}

LRESULT CALLBACK QuickMenuWindow::window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<QuickMenuWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<QuickMenuWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) ctx->hwnd_ = hwnd;
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle_message(msg, wParam, lParam);
}

LRESULT QuickMenuWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETOBJECT:
            return a11y_slot_.handle_wm_getobject(hwnd_, wParam, lParam, [this]() {
                if (layout_.items.empty()) {
                    layout_ = compute_quick_menu_layout(cfg_, charset_open_, dpi_);
                }
                AccessibleWindowHost host;
                LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
                host.window_name = ui_str(lang, LOTUS_STR_APP_NAME);
                std::vector<QuickMenuItemId> item_ids;
                for (size_t i = 0; i < layout_.items.size(); ++i) {
                    const auto& it = layout_.items[i];
                    if (!it.interactive) continue;
                    AccessibleItemInfo ai;
                    ai.client_rect = it.rect;
                    ai.name = it.label;
                    switch (it.kind) {
                        case QuickMenuItemKind::HeaderSwitch:
                        case QuickMenuItemKind::CheckRow:
                            ai.role = ROLE_SYSTEM_CHECKBUTTON;
                            if (it.checked) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case QuickMenuItemKind::ModePill:
                            ai.role = ROLE_SYSTEM_RADIOBUTTON;
                            if (it.checked) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case QuickMenuItemKind::DropdownRow:
                            ai.role = ROLE_SYSTEM_DROPLIST;
                            break;
                        case QuickMenuItemKind::CharsetOption:
                            ai.role = ROLE_SYSTEM_LISTITEM;
                            if (it.checked) ai.state |= STATE_SYSTEM_SELECTED;
                            break;
                        default:
                            ai.role = ROLE_SYSTEM_PUSHBUTTON;
                            break;
                    }
                    if (static_cast<int>(i) == focused_idx_) {
                        host.focused_child_index = static_cast<int>(host.items.size());
                    }
                    item_ids.push_back(it.id);
                    host.items.push_back(std::move(ai));
                }
                host.on_do_default_action = [this, item_ids](int child_idx) {
                    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) return;
                    if (child_idx < 0 || static_cast<size_t>(child_idx) >= item_ids.size()) return;
                    const QuickMenuItemId target_id = item_ids[static_cast<size_t>(child_idx)];
                    for (const auto& it : layout_.items) {
                        if (it.id == target_id && it.interactive) {
                            QuickMenuActionResult res = apply_quick_menu_item_action(target_id, cfg_, charset_open_);
                            handle_action_result(res);
                            break;
                        }
                    }
                };
                return host;
            });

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
            int idx = hit_test_quick_menu(layout_, pt);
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
            pressed_idx_ = hit_test_quick_menu(layout_, pt);
            has_press_down_ = true;
            if (pressed_idx_ >= 0 && IsWindowVisible(hwnd_)) {
                SetCapture(hwnd_);
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            pressed_idx_ = -1;
            has_press_down_ = false;
            return 0;

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd_) {
                ReleaseCapture();
            }
            bool had_down = has_press_down_;
            int expected = pressed_idx_;
            has_press_down_ = false;
            pressed_idx_ = -1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_quick_menu(layout_, pt);
            if (idx >= 0 && (!had_down || idx == expected)) {
                focused_idx_ = idx;
                QuickMenuItemId id = layout_.items[static_cast<size_t>(idx)].id;
                QuickMenuActionResult res = apply_quick_menu_item_action(id, cfg_, charset_open_);
                handle_action_result(res);
            }
            return 0;
        }

        case WM_KEYDOWN: {
            if (wParam == VK_TAB) {
                bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                move_focus(shift_down ? -1 : 1);
                return 0;
            }
            if (wParam == VK_DOWN || wParam == VK_RIGHT) {
                move_focus(1);
                return 0;
            }
            if (wParam == VK_UP || wParam == VK_LEFT) {
                move_focus(-1);
                return 0;
            }
            if ((wParam == VK_RETURN || wParam == VK_SPACE) && focused_idx_ >= 0 &&
                static_cast<size_t>(focused_idx_) < layout_.items.size()) {
                QuickMenuItemId id = layout_.items[static_cast<size_t>(focused_idx_)].id;
                QuickMenuActionResult res = apply_quick_menu_item_action(id, cfg_, charset_open_);
                handle_action_result(res);
                return 0;
            }
            QuickMenuActionResult key_res = dispatch_quick_menu_key(wParam, cfg_);
            if (key_res.handled) {
                handle_action_result(key_res);
                return 0;
            }
            break;
        }

        case WM_CHAR:
            if (wParam == VK_TAB || wParam == VK_ESCAPE || wParam == VK_RETURN) {
                return 0;
            }
            break;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && !suppressing_deactivate_) {
                if (GetTickCount64() - last_open_tick_ > 80) {
                    dismiss();
                }
            }
            return 0;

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
            set_dpi(HIWORD(wParam));
            return 0;

        case WM_DESTROY:
            a11y_slot_.detach();
            backbuffer_.release();
            font_cache_.release();
            hwnd_ = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace lotus::win
