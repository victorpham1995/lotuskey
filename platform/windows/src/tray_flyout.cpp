#include "tray_flyout.h"
#include "ui_a11y_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

namespace lotus::win {

namespace {

constexpr wchar_t kFlyoutWindowClass[] = L"LotusKeyTrayFlyoutWnd_v1";

// Dynamic DWM constants (Windows 10 1903+ & Windows 11)
constexpr DWORD kDwmwaUseImmersiveDarkModeOld = 19;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwaBorderColor = 34;
constexpr DWORD kDwmwaSystemBackdropType = 38;
constexpr DWORD kDwmwcpRound = 2;
constexpr DWORD kDwmsbtNone = 1;
constexpr DWORD kDwmsbtTransientWindow = 3; // Acrylic

struct LotusNotifyIconIdentifier {
    DWORD cbSize;
    HWND hWnd;
    UINT uID;
    GUID guidItem;
};

std::wstring strip_trailing_colon(std::wstring s) {
    while (!s.empty() && (s.back() == L':' || s.back() == L' ')) {
        s.pop_back();
    }
    return s;
}

std::wstring str_w(LotusLang lang, LotusStringId id) {
    wchar_t buf[256] = {};
    lotus_str_w(lang, id, buf, static_cast<int>(sizeof(buf) / sizeof(buf[0])));
    return std::wstring(buf);
}

int normalize_charset_local(int charset_id) {
    if (charset_id == LOTUS_CHARSET_COMBINING_CFG || charset_id == LOTUS_CHARSET_COMBINING_ENUM) {
        return LOTUS_CHARSET_COMBINING_CFG;
    }
    if (charset_id == LOTUS_CHARSET_TCVN3_CFG || charset_id == LOTUS_CHARSET_TCVN3_ENUM) {
        return LOTUS_CHARSET_TCVN3_CFG;
    }
    if (charset_id == LOTUS_CHARSET_VNI_WIN_CFG || charset_id == LOTUS_CHARSET_VNI_WIN_ENUM) {
        return LOTUS_CHARSET_VNI_WIN_CFG;
    }
    return LOTUS_CHARSET_UNICODE;
}

void normalize_tray_config_local(WinConfig& cfg) {
    WinConfigManager::normalize(cfg);
}

std::wstring charset_short_label(LotusLang lang, int charset_id) {
    int norm = normalize_charset_local(charset_id);
    if (norm == LOTUS_CHARSET_COMBINING_CFG) {
        return str_w(lang, LOTUS_STR_CS_COMBINING);
    }
    if (norm == LOTUS_CHARSET_TCVN3_CFG) {
        return str_w(lang, LOTUS_STR_CS_TCVN3);
    }
    if (norm == LOTUS_CHARSET_VNI_WIN_CFG) {
        return str_w(lang, LOTUS_STR_CS_VNI_WIN);
    }
    return (lang == LOTUS_LANG_EN) ? L"Unicode" : L"Unicode d\u1ef1ng s\u1eb5n";
}

std::wstring icon_minimal_label(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Minimal" : L"T\u1ed1i gi\u1ea3n";
}

std::wstring icon_shield_label(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Shield" : L"Khi\u00ean";
}

std::wstring icon_short_label(LotusLang lang, const WinConfig& cfg) {
    TrayIconStyle style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
    switch (style) {
        case TrayIconStyle::Monogram:
            return str_w(lang, LOTUS_STR_IC_MONOGRAM);
        case TrayIconStyle::Badge:
            return str_w(lang, LOTUS_STR_IC_BADGE);
        case TrayIconStyle::Lotus:
            return str_w(lang, LOTUS_STR_IC_LOTUS);
        case TrayIconStyle::Minimal:
            return icon_minimal_label(lang);
        case TrayIconStyle::Shield:
            return icon_shield_label(lang);
        case TrayIconStyle::FlagUs:
        case TrayIconStyle::FlagUk:
        case TrayIconStyle::FlagE:
        default:
            return str_w(lang, LOTUS_STR_IC_VN_FLAG);
    }
}

std::wstring off_pair_short_label(LotusLang lang, const WinConfig& cfg) {
    std::string fv = WinConfigManager::to_lower_ascii(cfg.flag_variant);
    if (fv == "uk") return str_w(lang, LOTUS_STR_IC_OFF_UK);
    if (fv == "e") return str_w(lang, LOTUS_STR_IC_OFF_E);
    return str_w(lang, LOTUS_STR_IC_OFF_US);
}

void apply_flyout_app_icon(HWND hwnd, HINSTANCE hinstance, UINT dpi, HICON& inout_big, HICON& inout_small) {
    if (!hwnd || !IsWindow(hwnd)) return;
    HINSTANCE inst = hinstance ? hinstance : GetModuleHandleW(nullptr);
    if (dpi == 0) dpi = 96;
    const int big_px = MulDiv(32, static_cast<int>(dpi), 96);
    const int small_px = tray_icon_size_for_dpi(dpi);

    HICON new_big = reinterpret_cast<HICON>(LoadImageW(
        inst, MAKEINTRESOURCEW(kIdAppIcon), IMAGE_ICON, big_px, big_px, LR_DEFAULTCOLOR));
    HICON new_small = reinterpret_cast<HICON>(LoadImageW(
        inst, MAKEINTRESOURCEW(kIdAppIcon), IMAGE_ICON, small_px, small_px, LR_DEFAULTCOLOR));

    if (new_big) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(new_big));
        if (inout_big && inout_big != new_big) DestroyIcon(inout_big);
        inout_big = new_big;
    }
    if (new_small) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(new_small));
        if (inout_small && inout_small != new_small) DestroyIcon(inout_small);
        inout_small = new_small;
    }
}

void destroy_flyout_app_icons(HICON& inout_big, HICON& inout_small) {
    if (inout_big) {
        DestroyIcon(inout_big);
        inout_big = nullptr;
    }
    if (inout_small) {
        DestroyIcon(inout_small);
        inout_small = nullptr;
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

void draw_vector_checkmark(Gdiplus::Graphics& g, float cx, float cy, float sz, const Gdiplus::Color& color, float stroke_w) {
    Gdiplus::Pen pen(color, stroke_w);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::PointF pts[3] = {
        Gdiplus::PointF(cx - sz * 0.34f, cy + sz * 0.02f),
        Gdiplus::PointF(cx - sz * 0.06f, cy + sz * 0.30f),
        Gdiplus::PointF(cx + sz * 0.36f, cy - sz * 0.24f)
    };
    g.DrawLines(&pen, pts, 3);
}

void draw_vector_chevron(Gdiplus::Graphics& g, float cx, float cy, float sz, bool expanded, const Gdiplus::Color& color, float stroke_w) {
    Gdiplus::Pen pen(color, stroke_w);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    if (expanded) {
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(cx - sz * 0.32f, cy - sz * 0.16f),
            Gdiplus::PointF(cx, cy + sz * 0.18f),
            Gdiplus::PointF(cx + sz * 0.32f, cy - sz * 0.16f)
        };
        g.DrawLines(&pen, pts, 3);
    } else {
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(cx - sz * 0.16f, cy - sz * 0.32f),
            Gdiplus::PointF(cx + sz * 0.18f, cy),
            Gdiplus::PointF(cx - sz * 0.16f, cy + sz * 0.32f)
        };
        g.DrawLines(&pen, pts, 3);
    }
}

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800u
#endif

HMODULE load_system32_dll_flyout(const wchar_t* dll_name) {
    if (!dll_name || dll_name[0] == L'\0') return nullptr;
    if (HMODULE loaded = GetModuleHandleW(dll_name)) return loaded;
    if (HMODULE mod = LoadLibraryExW(dll_name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        return mod;
    }
    wchar_t sys_dir[MAX_PATH]{};
    UINT len = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::wstring full = std::wstring(sys_dir, len) + L"\\" + dll_name;
        return LoadLibraryW(full.c_str());
    }
    return nullptr;
}

bool query_shell_tray_icon_rect(HWND host_hwnd, UINT icon_id, RECT& out_rect) {
    HMODULE shell32 = load_system32_dll_flyout(L"shell32.dll");
    if (!shell32) return false;

    using GetRectFn = HRESULT(WINAPI*)(const LotusNotifyIconIdentifier*, RECT*);
    auto fn = reinterpret_cast<GetRectFn>(
        reinterpret_cast<void*>(GetProcAddress(shell32, "Shell_NotifyIconGetRect"))
    );
    if (!fn) return false;

    LotusNotifyIconIdentifier id{};
    id.cbSize = sizeof(id);
    id.hWnd = host_hwnd;
    id.uID = icon_id;
    RECT rc{};
    if (SUCCEEDED(fn(&id, &rc)) && (rc.right > rc.left) && (rc.bottom > rc.top)) {
        out_rect = rc;
        return true;
    }
    return false;
}

UINT query_dpi_for_point(POINT pt) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (mon) {
        HMODULE shcore = load_system32_dll_flyout(L"shcore.dll");
        if (shcore) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto fn = reinterpret_cast<GetDpiForMonitorFn>(
                reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))
            );
            if (fn) {
                UINT dx = 96;
                UINT dy = 96;
                if (SUCCEEDED(fn(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx >= 96) {
                    return dx;
                }
            }
        }
    }
    if (user32) {
        using GetDpiForSysFn = UINT(WINAPI*)();
        auto fn = reinterpret_cast<GetDpiForSysFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForSystem"))
        );
        if (fn) {
            UINT sys_dpi = fn();
            if (sys_dpi >= 96) return sys_dpi;
        }
    }
    return 96;
}

TrayIconStyle icon_style_for_item(FlyoutItemId id, const WinConfig& cfg) {
    switch (id) {
        case FlyoutItemId::IcFlagVn:   return parse_tray_icon_style("flag", cfg.flag_variant);
        case FlyoutItemId::IcFlagUs:   return TrayIconStyle::FlagUs;
        case FlyoutItemId::IcFlagUk:   return TrayIconStyle::FlagUk;
        case FlyoutItemId::IcFlagE:    return TrayIconStyle::FlagE;
        case FlyoutItemId::IcMonogram: return TrayIconStyle::Monogram;
        case FlyoutItemId::IcBadge:    return TrayIconStyle::Badge;
        case FlyoutItemId::IcLotus:    return TrayIconStyle::Lotus;
        case FlyoutItemId::IcSymbolic: return TrayIconStyle::Minimal;
        case FlyoutItemId::IcShield:   return TrayIconStyle::Shield;
        default:                       return TrayIconStyle::FlagUs;
    }
}

bool is_icon_preview_item(FlyoutItemId id) {
    return id == FlyoutItemId::IcFlagVn ||
           id == FlyoutItemId::IcFlagUs ||
           id == FlyoutItemId::IcFlagUk ||
           id == FlyoutItemId::IcFlagE ||
           id == FlyoutItemId::IcMonogram ||
           id == FlyoutItemId::IcBadge ||
           id == FlyoutItemId::IcLotus ||
           id == FlyoutItemId::IcSymbolic ||
           id == FlyoutItemId::IcShield;
}

bool is_off_pair_preview_item(FlyoutItemId id) {
    return id == FlyoutItemId::IcFlagUs ||
           id == FlyoutItemId::IcFlagUk ||
           id == FlyoutItemId::IcFlagE;
}

} // namespace

int scale_dip(int dip, UINT dpi) {
    if (dpi == 0) dpi = 96;
    return MulDiv(dip, static_cast<int>(dpi), 96);
}

std::wstring format_toggle_shortcut_badge(ToggleShortcut shortcut) {
    switch (shortcut) {
        case ToggleShortcut::Both:
        case ToggleShortcut::CtrlShift:
            return L"Ctrl+Shift";
        case ToggleShortcut::AltZ:
            return L"Alt+Z";
        case ToggleShortcut::ShiftSpace:
            return L"Shift+Space";
        case ToggleShortcut::None:
        default:
            return L"";
    }
}

std::wstring format_tray_tooltip(const WinConfig& cfg) {
    LotusLang lang = lotus_lang_from_str(cfg.ui_lang.c_str());
    std::wstring status = str_w(lang, cfg.enabled ? LOTUS_STR_VN_STATUS_ON : LOTUS_STR_VN_STATUS_OFF);

    LotusStringId im_id = LOTUS_STR_IM_TELEX;
    if (cfg.input_method == LOTUS_IM_VNI) im_id = LOTUS_STR_IM_VNI;
    else if (cfg.input_method == LOTUS_IM_TELEX_VNI) im_id = LOTUS_STR_IM_TELEX_VNI;
    std::wstring im = str_w(lang, im_id);

    std::wstring tip = str_w(lang, LOTUS_STR_APP_NAME) + L" - " + status + L" [" + im + L"]";
    if (tip.size() >= 127) {
        tip.resize(126);
    }
    return tip;
}

FlyoutLayout compute_flyout_layout(const WinConfig& cfg, TraySubmenu expanded_submenu, UINT dpi) {
    if (dpi == 0) dpi = 96;
    LotusLang lang = lotus_lang_from_str(cfg.ui_lang.c_str());

    const int width_px = scale_dip(kTrayFlyoutWidthDip, dpi);
    const int pad_x = scale_dip(8, dpi);
    const int pad_y = scale_dip(8, dpi);
    const int inner_w = width_px - pad_x * 2;
    const int gap_y = scale_dip(2, dpi);
    const int sep_h = scale_dip(9, dpi);
    const int status_h = scale_dip(32, dpi);
    const int caption_h = scale_dip(18, dpi);
    const int pill_h = scale_dip(28, dpi);
    const int row_h = scale_dip(26, dpi);
    const int sub_row_h = scale_dip(24, dpi);
    const int indent_px = scale_dip(12, dpi);

    FlyoutLayout layout;
    layout.width_px = width_px;
    layout.dpi = dpi;

    int y = pad_y;

    auto push_row = [&](FlyoutItemId id,
                        FlyoutItemKind kind,
                        int h,
                        bool interactive,
                        bool checked,
                        bool expanded,
                        int indent,
                        std::wstring label,
                        std::wstring badge = L"",
                        bool show_status_icon = false) {
        FlyoutItemRect item;
        item.id = id;
        item.kind = kind;
        item.rect = RECT{ pad_x + indent, y, pad_x + inner_w, y + h };
        item.interactive = interactive;
        item.checked = checked;
        item.expanded = expanded;
        item.indent_level = (indent > 0) ? 1 : 0;
        item.label = std::move(label);
        item.badge = std::move(badge);
        item.show_status_icon = show_status_icon;
        layout.items.push_back(std::move(item));
        y += h + gap_y;
    };

    auto push_sep = [&](int indent = 0) {
        FlyoutItemRect sep;
        sep.id = FlyoutItemId::Separator;
        sep.kind = FlyoutItemKind::Separator;
        sep.rect = RECT{ pad_x + indent, y, pad_x + inner_w, y + sep_h };
        sep.interactive = false;
        sep.indent_level = (indent > 0) ? 1 : 0;
        layout.items.push_back(std::move(sep));
        y += sep_h;
    };

    // 1. Tier 1 Status Toggle Pill
    push_row(
        FlyoutItemId::ToggleEnabled,
        FlyoutItemKind::StatusHeader,
        status_h,
        true,
        cfg.enabled,
        false,
        0,
        str_w(lang, cfg.enabled ? LOTUS_STR_VN_STATUS_ON : LOTUS_STR_VN_STATUS_OFF),
        format_toggle_shortcut_badge(cfg.toggle_shortcut),
        true
    );

    push_sep();

    // 2. Quick Input Method Radios (Segmented Row inside 264dp neutral track)
    push_row(
        FlyoutItemId::CaptionInputMethod,
        FlyoutItemKind::SectionCaption,
        caption_h,
        false,
        false,
        false,
        0,
        strip_trailing_colon(str_w(lang, LOTUS_STR_LBL_INPUT_METHOD))
    );

    {
        const int track_pad = scale_dip(2, dpi);
        const int pill_gap = scale_dip(2, dpi);
        layout.segmented_track_rect = RECT{ pad_x, y, pad_x + inner_w, y + pill_h };
        const int seg_inner_w = inner_w - track_pad * 2;
        const int w_telex = scale_dip(70, dpi);
        const int w_vni = scale_dip(58, dpi);
        const int w_both = seg_inner_w - w_telex - w_vni - pill_gap * 2;

        struct PillDef {
            FlyoutItemId id;
            int mode;
            int w;
            LotusStringId str_id;
        };
        const PillDef defs[3] = {
            { FlyoutItemId::ImTelex,    LOTUS_IM_TELEX,     w_telex, LOTUS_STR_IM_TELEX },
            { FlyoutItemId::ImVni,      LOTUS_IM_VNI,       w_vni,   LOTUS_STR_IM_VNI },
            { FlyoutItemId::ImTelexVni, LOTUS_IM_TELEX_VNI, w_both,  LOTUS_STR_IM_TELEX_VNI }
        };

        int px = pad_x + track_pad;
        for (const auto& def : defs) {
            FlyoutItemRect pill;
            pill.id = def.id;
            pill.kind = FlyoutItemKind::SegmentedRadio;
            pill.rect = RECT{ px, y + track_pad, px + def.w, y + pill_h - track_pad };
            pill.interactive = true;
            pill.checked = (cfg.input_method == def.mode);
            pill.label = str_w(lang, def.str_id);
            layout.items.push_back(std::move(pill));
            px += def.w + pill_gap;
        }
        y += pill_h + gap_y;
    }

    push_sep();

    // 3. Submenu 1: Charset (Bảng mã)
    const int norm_cs = normalize_charset_local(cfg.charset);
    const bool cs_expanded = (expanded_submenu == TraySubmenu::Charset);
    std::wstring cs_header = strip_trailing_colon(str_w(lang, LOTUS_STR_LBL_CHARSET)) +
                             L": " + charset_short_label(lang, norm_cs);
    push_row(FlyoutItemId::SubCharset, FlyoutItemKind::SubmenuHeader, row_h, true, false, cs_expanded, 0, cs_header);

    if (cs_expanded) {
        push_row(FlyoutItemId::CsUnicode, FlyoutItemKind::RadioOption, sub_row_h, true,
                 norm_cs == LOTUS_CHARSET_UNICODE, false, indent_px, str_w(lang, LOTUS_STR_CS_UNICODE));
        push_row(FlyoutItemId::CsCombining, FlyoutItemKind::RadioOption, sub_row_h, true,
                 norm_cs == LOTUS_CHARSET_COMBINING_CFG, false, indent_px, str_w(lang, LOTUS_STR_CS_COMBINING));
        push_row(FlyoutItemId::CsTcvn3, FlyoutItemKind::RadioOption, sub_row_h, true,
                 norm_cs == LOTUS_CHARSET_TCVN3_CFG, false, indent_px, str_w(lang, LOTUS_STR_CS_TCVN3));
        push_row(FlyoutItemId::CsVniWin, FlyoutItemKind::RadioOption, sub_row_h, true,
                 norm_cs == LOTUS_CHARSET_VNI_WIN_CFG, false, indent_px, str_w(lang, LOTUS_STR_CS_VNI_WIN));
    }

    // 4. Submenu 2: Typing Options (Tùy chọn gõ)
    const bool opts_expanded = (expanded_submenu == TraySubmenu::Options);
    std::wstring opts_header = (lang == LOTUS_LANG_EN) ? L"Typing options" : L"T\u00f9y ch\u1ecdn g\u00f5";
    push_row(FlyoutItemId::SubOptions, FlyoutItemKind::SubmenuHeader, row_h, true, false, opts_expanded, 0, opts_header);

    if (opts_expanded) {
        push_row(FlyoutItemId::OptFreeTone, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.free_tone_marking, false, indent_px, str_w(lang, LOTUS_STR_OPT_FREE_TONE));
        push_row(FlyoutItemId::OptModern, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.modern_orthography, false, indent_px, str_w(lang, LOTUS_STR_OPT_MODERN));
        push_row(FlyoutItemId::OptW2u, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.w2u, false, indent_px, str_w(lang, LOTUS_STR_OPT_W2U));
        push_row(FlyoutItemId::OptBracket, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.bracket_transform, false, indent_px, str_w(lang, LOTUS_STR_OPT_BRACKET));
        push_row(FlyoutItemId::OptBilingual, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.smart_bilingual, false, indent_px, str_w(lang, LOTUS_STR_OPT_BILINGUAL));
        push_row(FlyoutItemId::OptMacro, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.macro_enabled, false, indent_px, str_w(lang, LOTUS_STR_OPT_MACRO_ENABLE));
    }

    // 5. Submenu 3: Tray Icon Style (5 icon style options + Tint toggle)
    const bool ic_expanded = (expanded_submenu == TraySubmenu::IconStyle);
    std::wstring ic_header = strip_trailing_colon(str_w(lang, LOTUS_STR_LBL_ICON_STYLE)) +
                             L": " + icon_short_label(lang, cfg);
    push_row(FlyoutItemId::SubIconStyle, FlyoutItemKind::SubmenuHeader, row_h, true, false, ic_expanded, 0, ic_header);

    if (ic_expanded) {
        TrayIconStyle cur_style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
        const bool is_vn_flag = (cur_style == TrayIconStyle::FlagUs ||
                                 cur_style == TrayIconStyle::FlagUk ||
                                 cur_style == TrayIconStyle::FlagE);
        const std::wstring shield_lbl = (lang == LOTUS_LANG_EN) ? L"Shield" : L"Khi\u00ean";
        push_row(FlyoutItemId::IcFlagVn, FlyoutItemKind::RadioOption, sub_row_h, true,
                 is_vn_flag, false, indent_px, str_w(lang, LOTUS_STR_IC_VN_FLAG));
        push_row(FlyoutItemId::IcMonogram, FlyoutItemKind::RadioOption, sub_row_h, true,
                 cur_style == TrayIconStyle::Monogram, false, indent_px, str_w(lang, LOTUS_STR_IC_MONOGRAM));
        push_row(FlyoutItemId::IcLotus, FlyoutItemKind::RadioOption, sub_row_h, true,
                 cur_style == TrayIconStyle::Lotus, false, indent_px, str_w(lang, LOTUS_STR_IC_LOTUS));
        push_row(FlyoutItemId::IcBadge, FlyoutItemKind::RadioOption, sub_row_h, true,
                 cur_style == TrayIconStyle::Badge, false, indent_px, str_w(lang, LOTUS_STR_IC_BADGE));
        push_row(FlyoutItemId::IcSymbolic, FlyoutItemKind::RadioOption, sub_row_h, true,
                 cur_style == TrayIconStyle::Minimal, false, indent_px, icon_minimal_label(lang));
        push_row(FlyoutItemId::IcShield, FlyoutItemKind::RadioOption, sub_row_h, true,
                 cur_style == TrayIconStyle::Shield, false, indent_px, shield_lbl);
        push_sep(indent_px);
        push_row(FlyoutItemId::OptTintTray, FlyoutItemKind::CheckOption, sub_row_h, true,
                 cfg.theme.tint_badge_icon, false, indent_px, str_w(lang, LOTUS_STR_OPT_TINT_TRAY));
    }

    // 6. Submenu 4: Off-pair variant (US / UK / Neutral E when flag icon is active)
    const TrayIconStyle active_icon_style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
    if (active_icon_style == TrayIconStyle::FlagUs ||
        active_icon_style == TrayIconStyle::FlagUk ||
        active_icon_style == TrayIconStyle::FlagE) {
        const bool off_expanded = (expanded_submenu == TraySubmenu::OffPair);
        std::wstring off_header = strip_trailing_colon(str_w(lang, LOTUS_STR_LBL_OFF_PAIR)) +
                                  L": " + off_pair_short_label(lang, cfg);
        push_row(FlyoutItemId::SubOffPair, FlyoutItemKind::SubmenuHeader, row_h, true, false, off_expanded, 0, off_header);

        if (off_expanded) {
            std::string fv = WinConfigManager::to_lower_ascii(cfg.flag_variant);
            push_row(FlyoutItemId::IcFlagUs, FlyoutItemKind::RadioOption, sub_row_h, true,
                     fv == "us" || (fv != "uk" && fv != "e"), false, indent_px, str_w(lang, LOTUS_STR_IC_OFF_US));
            push_row(FlyoutItemId::IcFlagUk, FlyoutItemKind::RadioOption, sub_row_h, true,
                     fv == "uk", false, indent_px, str_w(lang, LOTUS_STR_IC_OFF_UK));
            push_row(FlyoutItemId::IcFlagE, FlyoutItemKind::RadioOption, sub_row_h, true,
                     fv == "e", false, indent_px, str_w(lang, LOTUS_STR_IC_OFF_E));
        }
    }

    push_sep();

    // 6. Action Rows
    push_row(FlyoutItemId::ActionConverter, FlyoutItemKind::ActionRow, row_h, true,
             false, false, 0, str_w(lang, LOTUS_STR_CONV_CLIPBOARD));
    push_row(FlyoutItemId::ActionSettings, FlyoutItemKind::ActionRow, row_h, true,
             false, false, 0, str_w(lang, LOTUS_STR_SETTINGS_TITLE));

    push_sep();

    push_row(FlyoutItemId::ActionRestart, FlyoutItemKind::ActionRow, row_h, true,
             false, false, 0, str_w(lang, LOTUS_STR_MENU_RESTART));
    push_row(FlyoutItemId::ActionQuit, FlyoutItemKind::DangerActionRow, row_h, true,
             false, false, 0, str_w(lang, LOTUS_STR_MENU_QUIT));

    // Remove trailing gap_y and add bottom padding
    if (y > pad_y) {
        y -= gap_y;
    }
    layout.height_px = y + pad_y;
    return layout;
}

int hit_test_flyout(const FlyoutLayout& layout, POINT client_pt) {
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const auto& item = layout.items[i];
        if (!item.interactive) continue;
        if (PtInRect(&item.rect, client_pt)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

RECT compute_flyout_anchor_rect(
    POINT anchor_pt,
    const RECT* tray_icon_rect,
    const RECT& work_area,
    int width_px,
    int height_px,
    int gap_px
) {
    const int wa_w = std::max(1, static_cast<int>(work_area.right - work_area.left));
    const int wa_h = std::max(1, static_cast<int>(work_area.bottom - work_area.top));
    const int w = std::min(width_px, wa_w);
    const int h = std::min(height_px, wa_h);
    const int margin = std::min(gap_px, 8);

    int x = anchor_pt.x - w / 2;
    int y = anchor_pt.y - h - gap_px;

    if (tray_icon_rect && tray_icon_rect->right > tray_icon_rect->left && tray_icon_rect->bottom > tray_icon_rect->top) {
        const int icon_cx = (tray_icon_rect->left + tray_icon_rect->right) / 2;
        const int icon_cy = (tray_icon_rect->top + tray_icon_rect->bottom) / 2;

        if (tray_icon_rect->top >= work_area.bottom - 2) {
            // Taskbar at bottom (standard Windows layout)
            x = icon_cx - w / 2;
            y = tray_icon_rect->top - gap_px - h;
        } else if (tray_icon_rect->bottom <= work_area.top + 2) {
            // Taskbar at top
            x = icon_cx - w / 2;
            y = tray_icon_rect->bottom + gap_px;
        } else if (tray_icon_rect->left >= work_area.right - 2) {
            // Taskbar on right
            x = tray_icon_rect->left - gap_px - w;
            y = icon_cy - h / 2;
        } else if (tray_icon_rect->right <= work_area.left + 2) {
            // Taskbar on left
            x = tray_icon_rect->right + gap_px;
            y = icon_cy - h / 2;
        } else {
            // Overflow flyout or floating icon rect
            x = icon_cx - w / 2;
            if (tray_icon_rect->top - gap_px - h >= work_area.top) {
                y = tray_icon_rect->top - gap_px - h;
            } else {
                y = tray_icon_rect->bottom + gap_px;
            }
        }
    } else {
        // Cursor anchor fallback
        x = anchor_pt.x - w + std::min(24, w / 4);
        if (anchor_pt.y - gap_px - h >= work_area.top + margin) {
            y = anchor_pt.y - gap_px - h;
        } else if (anchor_pt.y + gap_px + h <= work_area.bottom - margin) {
            y = anchor_pt.y + gap_px;
        } else {
            y = work_area.bottom - h - margin;
        }
    }

    const int min_x = work_area.left + ((wa_w > w + margin * 2) ? margin : 0);
    const int max_x = work_area.right - w - ((wa_w > w + margin * 2) ? margin : 0);
    const int min_y = work_area.top + ((wa_h > h + margin * 2) ? margin : 0);
    const int max_y = work_area.bottom - h - ((wa_h > h + margin * 2) ? margin : 0);

    x = std::max(min_x, std::min(x, std::max(min_x, max_x)));
    y = std::max(min_y, std::min(y, std::max(min_y, max_y)));

    return RECT{ x, y, x + w, y + h };
}

FlyoutActionResult apply_flyout_item_action(
    FlyoutItemId id,
    WinConfig& cfg,
    TraySubmenu& expanded_submenu
) {
    FlyoutActionResult res;
    res.handled = true;

    switch (id) {
        case FlyoutItemId::ToggleEnabled:
            cfg.enabled = !cfg.enabled;
            res.config_changed = true;
            res.toggled_enabled = true;
            break;

        case FlyoutItemId::ImTelex:
            if (cfg.input_method != LOTUS_IM_TELEX) {
                cfg.input_method = LOTUS_IM_TELEX;
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::ImVni:
            if (cfg.input_method != LOTUS_IM_VNI) {
                cfg.input_method = LOTUS_IM_VNI;
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::ImTelexVni:
            if (cfg.input_method != LOTUS_IM_TELEX_VNI) {
                cfg.input_method = LOTUS_IM_TELEX_VNI;
                res.config_changed = true;
            }
            break;

        case FlyoutItemId::SubCharset:
            expanded_submenu = (expanded_submenu == TraySubmenu::Charset) ? TraySubmenu::None : TraySubmenu::Charset;
            res.submenu_changed = true;
            break;
        case FlyoutItemId::SubOptions:
            expanded_submenu = (expanded_submenu == TraySubmenu::Options) ? TraySubmenu::None : TraySubmenu::Options;
            res.submenu_changed = true;
            break;
        case FlyoutItemId::SubIconStyle:
            expanded_submenu = (expanded_submenu == TraySubmenu::IconStyle) ? TraySubmenu::None : TraySubmenu::IconStyle;
            res.submenu_changed = true;
            break;
        case FlyoutItemId::SubOffPair:
            expanded_submenu = (expanded_submenu == TraySubmenu::OffPair) ? TraySubmenu::None : TraySubmenu::OffPair;
            res.submenu_changed = true;
            break;

        case FlyoutItemId::CsUnicode:
            if (normalize_charset_local(cfg.charset) != LOTUS_CHARSET_UNICODE) {
                cfg.charset = LOTUS_CHARSET_UNICODE;
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::CsCombining:
            if (normalize_charset_local(cfg.charset) != LOTUS_CHARSET_COMBINING_CFG) {
                cfg.charset = LOTUS_CHARSET_COMBINING_CFG;
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::CsTcvn3:
            if (normalize_charset_local(cfg.charset) != LOTUS_CHARSET_TCVN3_CFG) {
                cfg.charset = LOTUS_CHARSET_TCVN3_CFG;
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::CsVniWin:
            if (normalize_charset_local(cfg.charset) != LOTUS_CHARSET_VNI_WIN_CFG) {
                cfg.charset = LOTUS_CHARSET_VNI_WIN_CFG;
                res.config_changed = true;
            }
            break;

        case FlyoutItemId::OptFreeTone:
            cfg.free_tone_marking = !cfg.free_tone_marking;
            res.config_changed = true;
            break;
        case FlyoutItemId::OptModern:
            cfg.modern_orthography = !cfg.modern_orthography;
            res.config_changed = true;
            break;
        case FlyoutItemId::OptW2u:
            cfg.w2u = !cfg.w2u;
            res.config_changed = true;
            break;
        case FlyoutItemId::OptBracket:
            cfg.bracket_transform = !cfg.bracket_transform;
            res.config_changed = true;
            break;
        case FlyoutItemId::OptBilingual:
            cfg.smart_bilingual = !cfg.smart_bilingual;
            res.config_changed = true;
            break;
        case FlyoutItemId::OptMacro:
            cfg.macro_enabled = !cfg.macro_enabled;
            res.config_changed = true;
            break;

        case FlyoutItemId::IcFlagVn:
            if (cfg.icon_style != "flag") {
                cfg.icon_style = "flag";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcFlagUs:
            if (cfg.icon_style != "flag" || cfg.flag_variant != "us") {
                cfg.icon_style = "flag";
                cfg.flag_variant = "us";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcFlagUk:
            if (cfg.icon_style != "flag" || cfg.flag_variant != "uk") {
                cfg.icon_style = "flag";
                cfg.flag_variant = "uk";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcFlagE:
            if (cfg.icon_style != "flag" || cfg.flag_variant != "e") {
                cfg.icon_style = "flag";
                cfg.flag_variant = "e";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcMonogram:
            if (cfg.icon_style != "monogram") {
                cfg.icon_style = "monogram";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcBadge:
            if (cfg.icon_style != "badge") {
                cfg.icon_style = "badge";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcLotus:
            if (cfg.icon_style != "lotus") {
                cfg.icon_style = "lotus";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcSymbolic:
            if (cfg.icon_style != "symbolic") {
                cfg.icon_style = "symbolic";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::IcShield:
            if (cfg.icon_style != "shield") {
                cfg.icon_style = "shield";
                res.config_changed = true;
            }
            break;
        case FlyoutItemId::OptTintTray:
            cfg.theme.tint_badge_icon = !cfg.theme.tint_badge_icon;
            res.config_changed = true;
            break;

        case FlyoutItemId::ActionConverter:
        case FlyoutItemId::ActionSettings:
        case FlyoutItemId::ActionRestart:
        case FlyoutItemId::ActionQuit:
            res.should_dismiss = true;
            res.triggered_action = id;
            break;

        default:
            res.handled = false;
            break;
    }

    return res;
}

// ---------------------------------------------------------------------------
// TrayFlyoutWindow
// ---------------------------------------------------------------------------

TrayFlyoutWindow::~TrayFlyoutWindow() {
    destroy();
}

bool TrayFlyoutWindow::create(HINSTANCE hinstance, HWND owner_hwnd) {
    if (hwnd_) return true;
    hinstance_ = hinstance ? hinstance : GetModuleHandleW(nullptr);
    owner_hwnd_ = owner_hwnd;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
    wc.lpfnWndProc = TrayFlyoutWindow::window_proc;
    wc.hInstance = hinstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kFlyoutWindowClass;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kFlyoutWindowClass,
        L"Lotus Key",
        WS_POPUP | WS_CLIPCHILDREN,
        0, 0, kTrayFlyoutWidthDip, 320,
        owner_hwnd_,
        nullptr,
        hinstance_,
        this
    );

    if (!hwnd_) {
        return false;
    }

    apply_flyout_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    apply_dwm_style();
    return true;
}

void TrayFlyoutWindow::destroy() {
    a11y_slot_.detach();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
    }
    backbuffer_.release();
    font_cache_.release();
    destroy_flyout_app_icons(app_icon_big_, app_icon_small_);
}

void TrayFlyoutWindow::set_action_callback(
    std::function<void(const FlyoutActionResult& res, const WinConfig& updated_cfg)> on_action
) {
    on_action_ = std::move(on_action);
}

bool TrayFlyoutWindow::is_visible() const {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void TrayFlyoutWindow::show_at(
    POINT anchor_pt,
    const RECT* tray_icon_rect,
    const WinConfig& cfg,
    const LotusThemeTokens& tray_tokens,
    UINT dpi
) {
    if (!hwnd_ && !create(hinstance_, owner_hwnd_)) {
        return;
    }

    cfg_ = cfg;
    tokens_ = tray_tokens;
    dpi_ = (dpi >= 96) ? dpi : query_dpi_for_point(anchor_pt);
    expanded_submenu_ = TraySubmenu::None;
    hovered_index_ = -1;
    focused_index_ = -1;
    last_anchor_pt_ = anchor_pt;
    if (tray_icon_rect) {
        last_tray_rect_ = *tray_icon_rect;
        has_last_tray_rect_ = true;
    } else {
        last_tray_rect_ = RECT{};
        has_last_tray_rect_ = false;
    }

    apply_dwm_style();
    rebuild_layout_and_resize(false);

    suppressing_deactivate_ = true;
    SetForegroundWindow(hwnd_);
    ShowWindow(hwnd_, SW_SHOW);
    SetFocus(hwnd_);
    suppressing_deactivate_ = false;
    last_open_tick_ = GetTickCount64();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TrayFlyoutWindow::dismiss() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) {
        backbuffer_.release();
        return;
    }
    ShowWindow(hwnd_, SW_HIDE);
    backbuffer_.release();
    hovered_index_ = -1;
    focused_index_ = -1;
    mouse_tracking_ = false;
    last_dismiss_tick_ = GetTickCount64();
}

void TrayFlyoutWindow::update_state(const WinConfig& cfg, const LotusThemeTokens& tray_tokens) {
    cfg_ = cfg;
    tokens_ = tray_tokens;
    if (!hwnd_) return;
    apply_dwm_style();
    if (IsWindowVisible(hwnd_)) {
        rebuild_layout_and_resize(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TrayFlyoutWindow::set_dpi(UINT dpi) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi) return;
    dpi_ = dpi;
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        rebuild_layout_and_resize(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void TrayFlyoutWindow::rebuild_layout_and_resize(bool anchor_from_current) {
    layout_ = compute_flyout_layout(cfg_, expanded_submenu_, dpi_);

    POINT probe_pt = last_anchor_pt_;
    RECT cur_win{};
    if (anchor_from_current && hwnd_ && GetWindowRect(hwnd_, &cur_win)) {
        probe_pt = POINT{ (cur_win.left + cur_win.right) / 2, cur_win.bottom };
    }

    RECT work_area{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    HMONITOR mon = MonitorFromPoint(probe_pt, MONITOR_DEFAULTTONEAREST);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            work_area = mi.rcWork;
        }
    }

    const int gap_px = scale_dip(8, dpi_);
    const RECT* icon_rc_ptr = has_last_tray_rect_ ? &last_tray_rect_ : nullptr;
    RECT target = compute_flyout_anchor_rect(
        last_anchor_pt_,
        icon_rc_ptr,
        work_area,
        layout_.width_px,
        layout_.height_px,
        gap_px
    );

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
        apply_dwm_style();
    }
}

void TrayFlyoutWindow::apply_dwm_style() {
    if (!hwnd_) return;

    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    const bool is_hc = (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) != FALSE) &&
                       ((hc.dwFlags & HCF_HIGHCONTRASTON) != 0u);
    const DWORD backdrop = (!is_hc && cfg_.theme.surface_style != LOTUS_SURFACE_SOLID)
        ? kDwmsbtTransientWindow
        : kDwmsbtNone;
    const uint32_t border_rgb = lotus_theme_alpha_blend(tokens_.border_strong_rgba, tokens_.bg_window);
    const int win_w = layout_.width_px;
    const int win_h = layout_.height_px;

    if (last_dwm_valid_ &&
        last_dwm_dark_ == tokens_.is_dark &&
        last_dwm_hc_ == is_hc &&
        last_dwm_backdrop_ == backdrop &&
        last_dwm_border_rgb_ == border_rgb &&
        last_dwm_w_ == win_w &&
        last_dwm_h_ == win_h) {
        return;
    }

    bool dwm_rounded_ok = false;
    HMODULE dwmapi = load_system32_dll_flyout(L"dwmapi.dll");
    if (dwmapi) {
        using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        auto fn = reinterpret_cast<DwmSetAttrFn>(
            reinterpret_cast<void*>(GetProcAddress(dwmapi, "DwmSetWindowAttribute"))
        );
        if (fn) {
            BOOL dark = tokens_.is_dark ? TRUE : FALSE;
            if (FAILED(fn(hwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark)))) {
                fn(hwnd_, kDwmwaUseImmersiveDarkModeOld, &dark, sizeof(dark));
            }

            DWORD corner = kDwmwcpRound;
            if (SUCCEEDED(fn(hwnd_, kDwmwaWindowCornerPreference, &corner, sizeof(corner)))) {
                dwm_rounded_ok = true;
            }
            dwm_rounded_ok_ = dwm_rounded_ok;

            COLORREF border_cref = is_hc ? 0xFFFFFFFFu : lotus_theme_to_colorref(border_rgb);
            fn(hwnd_, kDwmwaBorderColor, &border_cref, sizeof(border_cref));
            fn(hwnd_, kDwmwaSystemBackdropType, &backdrop, sizeof(backdrop));
        }
    }

    if (!dwm_rounded_ok && win_w > 0 && win_h > 0) {
        dwm_rounded_ok_ = false;
        int r = scale_dip(12, dpi_);
        HRGN rgn = CreateRoundRectRgn(0, 0, win_w + 1, win_h + 1, r * 2, r * 2);
        if (rgn) {
            if (SetWindowRgn(hwnd_, rgn, TRUE) == 0) {
                DeleteObject(rgn);
            }
        }
    } else if (dwm_rounded_ok) {
        SetWindowRgn(hwnd_, nullptr, FALSE);
    }

    last_dwm_valid_ = true;
    last_dwm_dark_ = tokens_.is_dark;
    last_dwm_hc_ = is_hc;
    last_dwm_backdrop_ = backdrop;
    last_dwm_border_rgb_ = border_rgb;
    last_dwm_w_ = win_w;
    last_dwm_h_ = win_h;
}

void TrayFlyoutWindow::paint(HDC target_dc, const RECT* dirty_rect) {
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

        // Anti-Slop clean neutral surface fill (#121214 dark / #FFFFFF light)
        Gdiplus::SolidBrush win_brush(to_gdip(tokens_.bg_surface));
        g.FillRectangle(&win_brush, 0, 0, w, h);

        // Subtle 1px outer border (rounded path on Win10 software fallback, square edge-flush on Win11 DWM)
        uint32_t border_rgb = lotus_theme_alpha_blend(tokens_.border_strong_rgba, tokens_.bg_surface);
        Gdiplus::Pen border_pen(to_gdip(border_rgb), 1.0f);
        if (!dwm_rounded_ok_) {
            Gdiplus::GraphicsPath bpath;
            add_rounded_rect_path(
                bpath, 0.5f, 0.5f,
                static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f,
                static_cast<float>(scale_dip(12, dpi_))
            );
            g.DrawPath(&border_pen, &bpath);
        } else {
            g.DrawRectangle(&border_pen, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
        }

        const Gdiplus::Font& font_regular = font_cache_.reg();
        const Gdiplus::Font& font_bold = font_cache_.bold();
        const Gdiplus::Font& font_small = font_cache_.sm_b();
        const Gdiplus::Font& font_caption = font_cache_.sm_b();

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

        const float rx_item = static_cast<float>(scale_dip(6, dpi_));
        const float rx_thumb = static_cast<float>(scale_dip(4, dpi_));
        const float pad_inner = static_cast<float>(scale_dip(8, dpi_));
        const int indent_guide_x = scale_dip(13, dpi_);

        if (layout_.segmented_track_rect.right > layout_.segmented_track_rect.left) {
            const float tx = static_cast<float>(layout_.segmented_track_rect.left);
            const float ty = static_cast<float>(layout_.segmented_track_rect.top);
            const float tw = static_cast<float>(layout_.segmented_track_rect.right - layout_.segmented_track_rect.left);
            const float th = static_cast<float>(layout_.segmented_track_rect.bottom - layout_.segmented_track_rect.top);
            const uint32_t track_rgb = tokens_.is_dark ? 0x0E0E11u : 0xE8E6E0u;
            Gdiplus::GraphicsPath track_path;
            add_rounded_rect_path(track_path, tx, ty, tw, th, rx_item);
            Gdiplus::SolidBrush track_fill(to_gdip(track_rgb));
            g.FillPath(&track_fill, &track_path);
            Gdiplus::Pen track_pen(to_gdip_argb(tokens_.border_rgba), 1.0f);
            g.DrawPath(&track_pen, &track_path);
        }

        for (size_t i = 0; i < layout_.items.size(); ++i) {
            const auto& item = layout_.items[i];
            const bool hovered = (static_cast<int>(i) == hovered_index_);
            const bool focused = (static_cast<int>(i) == focused_index_);
            const float x = static_cast<float>(item.rect.left);
            const float y = static_cast<float>(item.rect.top);
            const float iw = static_cast<float>(item.rect.right - item.rect.left);
            const float ih = static_cast<float>(item.rect.bottom - item.rect.top);

            if (item.indent_level > 0) {
                Gdiplus::Pen guide_pen(to_gdip_argb(tokens_.border_rgba), 1.0f);
                g.DrawLine(&guide_pen,
                           static_cast<float>(indent_guide_x),
                           y,
                           static_cast<float>(indent_guide_x),
                           y + ih + static_cast<float>(scale_dip(3, dpi_)));
            }

            if (item.kind == FlyoutItemKind::Separator) {
                float sy = y + ih * 0.5f;
                Gdiplus::Pen sep_pen(to_gdip_argb(tokens_.border_rgba), 1.0f);
                g.DrawLine(&sep_pen, x + pad_inner * 0.5f, sy, x + iw - pad_inner * 0.5f, sy);
                continue;
            }

            if (item.kind == FlyoutItemKind::SectionCaption) {
                Gdiplus::SolidBrush cap_brush(to_gdip(tokens_.text_secondary));
                Gdiplus::RectF rcf(x + pad_inner * 0.5f, y, iw - pad_inner, ih);
                g.DrawString(item.label.c_str(), -1, &font_caption, rcf, &fmt_left, &cap_brush);
                continue;
            }

            if (item.kind == FlyoutItemKind::StatusHeader) {
                const uint32_t bg_rgb = hovered ? tokens_.bg_hover : tokens_.bg_elevated;
                Gdiplus::GraphicsPath card;
                add_rounded_rect_path(card, x, y, iw, ih, rx_item);
                Gdiplus::SolidBrush fill(to_gdip(bg_rgb));
                g.FillPath(&fill, &card);

                Gdiplus::Pen rim(to_gdip_argb(tokens_.border_strong_rgba), 1.0f);
                g.DrawPath(&rim, &card);

                float cur_x = x + pad_inner;
                const float dot_d = static_cast<float>(scale_dip(8, dpi_));
                const float dot_y = y + (ih - dot_d) * 0.5f;
                if (item.checked) {
                    Gdiplus::SolidBrush dot_b(to_gdip(tokens_.accent_solid));
                    g.FillEllipse(&dot_b, cur_x, dot_y, dot_d, dot_d);
                } else {
                    Gdiplus::Pen dot_p(to_gdip(0x71717Au), 1.5f);
                    g.DrawEllipse(&dot_p, cur_x + 0.5f, dot_y + 0.5f, dot_d - 1.0f, dot_d - 1.0f);
                }
                cur_x += dot_d + static_cast<float>(scale_dip(7, dpi_));

                float right_limit = x + iw - pad_inner;
                if (!item.badge.empty()) {
                    Gdiplus::RectF measure_rc;
                    g.MeasureString(item.badge.c_str(), -1, &font_small, Gdiplus::PointF(0, 0), &measure_rc);
                    float badge_w = measure_rc.Width + static_cast<float>(scale_dip(10, dpi_));
                    float badge_h = static_cast<float>(scale_dip(18, dpi_));
                    float bx = x + iw - pad_inner * 0.75f - badge_w;
                    float by = y + (ih - badge_h) * 0.5f;

                    Gdiplus::GraphicsPath bpath;
                    add_rounded_rect_path(bpath, bx, by, badge_w, badge_h, static_cast<float>(scale_dip(4, dpi_)));
                    Gdiplus::SolidBrush bfill(to_gdip(tokens_.bg_surface));
                    g.FillPath(&bfill, &bpath);
                    Gdiplus::Pen bpen(to_gdip_argb(tokens_.border_rgba), 1.0f);
                    g.DrawPath(&bpen, &bpath);

                    Gdiplus::SolidBrush btxt(to_gdip(tokens_.text_secondary));
                    Gdiplus::RectF brc(bx, by, badge_w, badge_h);
                    g.DrawString(item.badge.c_str(), -1, &font_small, brc, &fmt_center, &btxt);
                    right_limit = bx - static_cast<float>(scale_dip(6, dpi_));
                }

                Gdiplus::SolidBrush txt_brush(to_gdip(tokens_.text_primary));
                Gdiplus::RectF trc(cur_x, y, std::max(10.0f, right_limit - cur_x), ih);
                g.DrawString(item.label.c_str(), -1, &font_bold, trc, &fmt_left, &txt_brush);
            } else if (item.kind == FlyoutItemKind::SegmentedRadio) {
                Gdiplus::GraphicsPath pill;
                add_rounded_rect_path(pill, x, y, iw, ih, rx_thumb);

                if (item.checked) {
                    const uint32_t thumb_rgb = tokens_.is_dark ? 0x242429u : 0xFFFFFFu;
                    Gdiplus::SolidBrush fill(to_gdip(thumb_rgb));
                    g.FillPath(&fill, &pill);
                    Gdiplus::Pen border(to_gdip_argb(tokens_.border_strong_rgba), 1.0f);
                    g.DrawPath(&border, &pill);
                    Gdiplus::SolidBrush txt(to_gdip(tokens_.text_primary));
                    Gdiplus::RectF trc(x + 2.0f, y, iw - 4.0f, ih);
                    g.DrawString(item.label.c_str(), -1, &font_bold, trc, &fmt_center, &txt);
                } else {
                    if (hovered) {
                        Gdiplus::SolidBrush fill(to_gdip(tokens_.bg_hover));
                        g.FillPath(&fill, &pill);
                    }
                    Gdiplus::SolidBrush txt(to_gdip(hovered ? tokens_.text_primary : tokens_.text_secondary));
                    Gdiplus::RectF trc(x + 2.0f, y, iw - 4.0f, ih);
                    g.DrawString(item.label.c_str(), -1, &font_regular, trc, &fmt_center, &txt);
                }
            } else {
                // SubmenuHeader / RadioOption / CheckOption / ActionRow / DangerActionRow
                Gdiplus::GraphicsPath row_path;
                add_rounded_rect_path(row_path, x, y, iw, ih, rx_item);

                if (hovered) {
                    uint32_t hover_bg = (item.kind == FlyoutItemKind::DangerActionRow)
                        ? lotus_theme_alpha_blend(LOTUS_RGBA(220, 38, 38, 32), tokens_.bg_surface)
                        : tokens_.bg_hover;
                    Gdiplus::SolidBrush hfill(to_gdip(hover_bg));
                    g.FillPath(&hfill, &row_path);
                } else if (item.expanded) {
                    Gdiplus::SolidBrush efill(to_gdip(tokens_.bg_elevated));
                    g.FillPath(&efill, &row_path);
                }

                float cur_x = x + pad_inner;
                float right_limit = x + iw - pad_inner;

                // Optional mini icon preview on IconStyle / OffPair radio options
                if (is_icon_preview_item(item.id)) {
                    const float p_sz = static_cast<float>(scale_dip(14, dpi_));
                    TrayIconSpec preview_spec = make_tray_icon_spec(cfg_, tokens_, static_cast<int>(p_sz));
                    preview_spec.style = icon_style_for_item(item.id, cfg_);
                    preview_spec.enabled = !is_off_pair_preview_item(item.id);
                    draw_tray_icon(g, cur_x, y + (ih - p_sz) * 0.5f, p_sz, preview_spec);
                    cur_x += p_sz + static_cast<float>(scale_dip(7, dpi_));
                }

                if (item.kind == FlyoutItemKind::SubmenuHeader) {
                    const float chev_sz = static_cast<float>(scale_dip(10, dpi_));
                    const float chev_cx = x + iw - pad_inner - chev_sz * 0.5f;
                    draw_vector_chevron(
                        g,
                        chev_cx,
                        y + ih * 0.5f,
                        chev_sz,
                        item.expanded,
                        to_gdip(item.expanded ? tokens_.text_primary : tokens_.text_secondary),
                        std::max(1.25f, static_cast<float>(scale_dip(15, dpi_)) * 0.1f)
                    );
                    right_limit = chev_cx - chev_sz;
                } else if (item.kind == FlyoutItemKind::RadioOption) {
                    const float chk_sz = static_cast<float>(scale_dip(12, dpi_));
                    const float chk_cx = x + iw - pad_inner - chk_sz * 0.5f;
                    if (item.checked) {
                        draw_vector_checkmark(
                            g,
                            chk_cx,
                            y + ih * 0.5f,
                            chk_sz,
                            to_gdip(tokens_.accent_text),
                            std::max(1.5f, static_cast<float>(scale_dip(18, dpi_)) * 0.1f)
                        );
                    }
                    right_limit = chk_cx - chk_sz;
                } else if (item.kind == FlyoutItemKind::CheckOption) {
                    const float box_sz = static_cast<float>(scale_dip(14, dpi_));
                    const float bx = x + iw - pad_inner - box_sz;
                    const float by = y + (ih - box_sz) * 0.5f;
                    Gdiplus::GraphicsPath bpath;
                    add_rounded_rect_path(bpath, bx, by, box_sz, box_sz, static_cast<float>(scale_dip(4, dpi_)));
                    if (item.checked) {
                        Gdiplus::SolidBrush bfill(to_gdip(tokens_.accent_solid));
                        g.FillPath(&bfill, &bpath);
                        draw_vector_checkmark(
                            g,
                            bx + box_sz * 0.5f,
                            by + box_sz * 0.5f,
                            box_sz * 0.8f,
                            to_gdip(tokens_.accent_fg),
                            std::max(1.4f, box_sz * 0.14f)
                        );
                    } else {
                        Gdiplus::SolidBrush bfill(to_gdip(tokens_.bg_input));
                        g.FillPath(&bfill, &bpath);
                        Gdiplus::Pen bpen(to_gdip_argb(tokens_.border_strong_rgba), 1.0f);
                        g.DrawPath(&bpen, &bpath);
                    }
                    right_limit = bx - static_cast<float>(scale_dip(6, dpi_));
                }

                uint32_t text_rgb = tokens_.text_primary;
                if (item.kind == FlyoutItemKind::DangerActionRow) {
                    text_rgb = tokens_.danger;
                }

                Gdiplus::SolidBrush txt(to_gdip(text_rgb));
                const Gdiplus::Font& f = (item.expanded || (item.kind == FlyoutItemKind::RadioOption && item.checked))
                    ? font_bold
                    : font_regular;
                Gdiplus::RectF trc(cur_x, y, std::max(10.0f, right_limit - cur_x), ih);
                g.DrawString(item.label.c_str(), -1, &f, trc, &fmt_left, &txt);
            }

            if (focused) {
                Gdiplus::GraphicsPath fpath;
                add_rounded_rect_path(fpath, x + 0.5f, y + 0.5f, iw - 1.0f, ih - 1.0f, rx_item);
                Gdiplus::Pen fpen(to_gdip(tokens_.accent_solid), 1.5f);
                g.DrawPath(&fpen, &fpath);
            }
        }
    }

    backbuffer_.blit(target_dc, w, h, need_full ? nullptr : dirty_rect);
}

void TrayFlyoutWindow::activate_index(int index) {
    if (index < 0 || static_cast<size_t>(index) >= layout_.items.size()) return;
    const FlyoutItemId id = layout_.items[static_cast<size_t>(index)].id;
    if (!layout_.items[static_cast<size_t>(index)].interactive) return;

    FlyoutActionResult res = apply_flyout_item_action(id, cfg_, expanded_submenu_);
    if (!res.handled) return;

    if (hwnd_ && !res.should_dismiss) {
        LONG child_id = 0;
        for (int k = 0; k <= index; ++k) {
            if (layout_.items[static_cast<size_t>(k)].interactive) ++child_id;
        }
        if (child_id > 0) {
            NotifyWinEvent(EVENT_OBJECT_STATECHANGE, hwnd_, OBJID_CLIENT, child_id);
        }
    }

    if (res.should_dismiss) {
        dismiss();
    } else if (res.submenu_changed || res.config_changed) {
        rebuild_layout_and_resize(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    if (on_action_) {
        on_action_(res, cfg_);
    }
}

int TrayFlyoutWindow::first_interactive_index() const {
    for (size_t i = 0; i < layout_.items.size(); ++i) {
        if (layout_.items[i].interactive) return static_cast<int>(i);
    }
    return -1;
}

void TrayFlyoutWindow::move_focus(int delta) {
    if (layout_.items.empty()) return;
    int n = static_cast<int>(layout_.items.size());
    int idx = (focused_index_ >= 0 && focused_index_ < n) ? focused_index_ : -1;
    for (int step = 0; step < n; ++step) {
        if (idx < 0) {
            idx = (delta >= 0) ? 0 : (n - 1);
        } else {
            idx = (idx + delta + n) % n;
        }
        if (layout_.items[static_cast<size_t>(idx)].interactive) {
            focused_index_ = idx;
            LONG child_id = 0;
            for (int k = 0; k <= idx; ++k) {
                if (layout_.items[static_cast<size_t>(k)].interactive) ++child_id;
            }
            if (child_id > 0) {
                NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, child_id);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
}

LRESULT CALLBACK TrayFlyoutWindow::window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<TrayFlyoutWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<TrayFlyoutWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) {
            ctx->hwnd_ = hwnd;
        }
        return TRUE;
    }
    if (!self) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->handle_message(msg, wParam, lParam);
}

LRESULT TrayFlyoutWindow::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETOBJECT:
            return a11y_slot_.handle_wm_getobject(hwnd_, wParam, lParam, [this]() {
                if (layout_.items.empty()) {
                    layout_ = compute_flyout_layout(cfg_, expanded_submenu_, dpi_);
                }
                AccessibleWindowHost host;
                LotusLang lang = lotus_lang_from_str(cfg_.ui_lang.c_str());
                host.window_name = str_w(lang, LOTUS_STR_APP_NAME);
                std::vector<FlyoutItemId> item_ids;
                for (size_t i = 0; i < layout_.items.size(); ++i) {
                    const auto& it = layout_.items[i];
                    if (!it.interactive) continue;
                    AccessibleItemInfo ai;
                    ai.client_rect = it.rect;
                    ai.name = it.label;
                    switch (it.kind) {
                        case FlyoutItemKind::StatusHeader:
                        case FlyoutItemKind::CheckOption:
                            ai.role = ROLE_SYSTEM_CHECKBUTTON;
                            if (it.checked) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case FlyoutItemKind::SegmentedRadio:
                        case FlyoutItemKind::RadioOption:
                            ai.role = ROLE_SYSTEM_RADIOBUTTON;
                            if (it.checked) ai.state |= STATE_SYSTEM_CHECKED;
                            break;
                        case FlyoutItemKind::SubmenuHeader:
                            ai.role = ROLE_SYSTEM_MENUITEM;
                            break;
                        default:
                            ai.role = ROLE_SYSTEM_PUSHBUTTON;
                            break;
                    }
                    if (static_cast<int>(i) == focused_index_) {
                        host.focused_child_index = static_cast<int>(host.items.size());
                    }
                    item_ids.push_back(it.id);
                    host.items.push_back(std::move(ai));
                }
                host.on_do_default_action = [this, item_ids](int child_idx) {
                    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) return;
                    if (child_idx < 0 || static_cast<size_t>(child_idx) >= item_ids.size()) return;
                    const FlyoutItemId target_id = item_ids[static_cast<size_t>(child_idx)];
                    for (size_t i = 0; i < layout_.items.size(); ++i) {
                        if (layout_.items[i].id == target_id && layout_.items[i].interactive) {
                            activate_index(static_cast<int>(i));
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
                if (TrackMouseEvent(&tme)) {
                    mouse_tracking_ = true;
                }
            }
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_flyout(layout_, pt);
            if (idx != hovered_index_) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_index_ >= 0 && hovered_index_ < n) ? &layout_.items[static_cast<size_t>(hovered_index_)].rect : nullptr;
                const RECT* new_r = (idx >= 0 && idx < n) ? &layout_.items[static_cast<size_t>(idx)].rect : nullptr;
                hovered_index_ = idx;
                invalidate_item_transition(hwnd_, old_r, new_r);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hovered_index_ != -1) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_index_ >= 0 && hovered_index_ < n) ? &layout_.items[static_cast<size_t>(hovered_index_)].rect : nullptr;
                hovered_index_ = -1;
                invalidate_item_transition(hwnd_, old_r, nullptr);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            pressed_index_ = hit_test_flyout(layout_, pt);
            has_press_down_ = true;
            if (pressed_index_ >= 0 && IsWindowVisible(hwnd_)) {
                SetCapture(hwnd_);
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            pressed_index_ = -1;
            has_press_down_ = false;
            return 0;

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd_) {
                ReleaseCapture();
            }
            bool had_down = has_press_down_;
            int expected = pressed_index_;
            has_press_down_ = false;
            pressed_index_ = -1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_flyout(layout_, pt);
            if (idx >= 0 && (!had_down || idx == expected)) {
                focused_index_ = idx;
                activate_index(idx);
            }
            return 0;
        }

        case WM_KEYDOWN: {
            switch (wParam) {
                case VK_ESCAPE:
                    dismiss();
                    return 0;
                case VK_TAB:
                    move_focus(((GetKeyState(VK_SHIFT) & 0x8000) != 0) ? -1 : 1);
                    return 0;
                case VK_DOWN:
                    move_focus(1);
                    return 0;
                case VK_UP:
                    move_focus(-1);
                    return 0;
                case VK_RETURN:
                case VK_SPACE:
                    if (focused_index_ >= 0) {
                        activate_index(focused_index_);
                    } else {
                        int first = first_interactive_index();
                        if (first >= 0) activate_index(first);
                    }
                    return 0;
                case VK_LEFT:
                    if (expanded_submenu_ != TraySubmenu::None) {
                        expanded_submenu_ = TraySubmenu::None;
                        rebuild_layout_and_resize(true);
                        InvalidateRect(hwnd_, nullptr, FALSE);
                    }
                    return 0;
                case VK_RIGHT:
                    if (focused_index_ >= 0 && static_cast<size_t>(focused_index_) < layout_.items.size()) {
                        const auto kind = layout_.items[static_cast<size_t>(focused_index_)].kind;
                        if (kind == FlyoutItemKind::SubmenuHeader) {
                            activate_index(focused_index_);
                        }
                    }
                    return 0;
                default:
                    break;
            }
            break;
        }

        case WM_CHAR:
            if (wParam == VK_TAB || wParam == VK_ESCAPE || wParam == VK_RETURN) {
                return 0;
            }
            break;

        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            if (msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || is_system_theme_change_msg(msg, lParam) ||
                (lParam != 0 && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"Accessibility") == 0)) {
                lotus_theme_invalidate_win_os_cache();
                lotus_theme_resolve_from_config(&cfg_.theme, true, &tokens_);
                last_dwm_valid_ = false;
                apply_dwm_style();
                InvalidateRect(hwnd_, nullptr, FALSE);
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

        case WM_DPICHANGED:
            set_dpi(HIWORD(wParam));
            return 0;

        case WM_DESTROY:
            a11y_slot_.detach();
            backbuffer_.release();
            font_cache_.release();
            last_dwm_valid_ = false;
            hwnd_ = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

// ---------------------------------------------------------------------------
// TrayController
// ---------------------------------------------------------------------------

TrayController::~TrayController() {
    shutdown();
}

bool TrayController::initialize(
    HINSTANCE hinstance,
    HWND host_hwnd,
    const WinConfig& initial_cfg,
    TrayCallbacks callbacks,
    UINT initial_dpi,
    bool install_shell_icon
) {
    shutdown();

    hinstance_ = hinstance ? hinstance : GetModuleHandleW(nullptr);
    host_hwnd_ = host_hwnd;
    cfg_ = initial_cfg;
    normalize_tray_config_local(cfg_);
    callbacks_ = std::move(callbacks);
    dpi_ = (initial_dpi >= 96) ? initial_dpi : 96;
    shell_icon_enabled_ = install_shell_icon;

    taskbar_created_msg_ = RegisterWindowMessageW(L"TaskbarCreated");
    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);

    flyout_.set_action_callback([this](const FlyoutActionResult& res, const WinConfig& updated_cfg) {
        handle_flyout_action(res, updated_cfg);
    });
    if (host_hwnd_) {
        apply_flyout_app_icon(host_hwnd_, hinstance_, dpi_, host_icon_big_, host_icon_small_);
        flyout_.create(hinstance_, host_hwnd_);
    }

    initialized_ = true;
    update_shell_icon(true);
    return true;
}

void TrayController::shutdown() {
    if (!initialized_) return;
    flyout_.destroy();
    remove_tray_icon();
    icon_cache_.clear();
    destroy_flyout_app_icons(host_icon_big_, host_icon_small_);
    current_hicon_ = nullptr;
    initialized_ = false;
}

void TrayController::update_shell_icon(bool add_if_missing) {
    const int icon_px = tray_icon_size_for_dpi(dpi_);
    TrayIconSpec spec = make_tray_icon_spec(cfg_, tray_tokens_, icon_px);
    current_hicon_ = icon_cache_.get_or_create(spec);

    if (!shell_icon_enabled_ || !host_hwnd_) {
        return;
    }

    std::wstring tip = format_tray_tooltip(cfg_);
    if (icon_installed_ && current_hicon_ == last_nid_hicon_ && tip == last_nid_tip_) {
        return;
    }

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = host_hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kWmAppTrayCallback;
    nid.hIcon = current_hicon_;

    std::wcsncpy(nid.szTip, tip.c_str(), ARRAYSIZE(nid.szTip) - 1);
    nid.szTip[ARRAYSIZE(nid.szTip) - 1] = L'\0';

    if (icon_installed_) {
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid) && add_if_missing) {
            icon_installed_ = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
        }
    } else if (add_if_missing) {
        icon_installed_ = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
    }
    if (icon_installed_) {
        last_nid_hicon_ = current_hicon_;
        last_nid_tip_ = tip;
    }
}

bool TrayController::reinstall_tray_icon() {
    icon_installed_ = false;
    last_nid_hicon_ = nullptr;
    last_nid_tip_.clear();
    update_shell_icon(true);
    return icon_installed_;
}

void TrayController::remove_tray_icon() {
    if (!icon_installed_ || !host_hwnd_) {
        icon_installed_ = false;
        last_nid_hicon_ = nullptr;
        last_nid_tip_.clear();
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = host_hwnd_;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    icon_installed_ = false;
}

void TrayController::sync_config(const WinConfig& cfg) {
    if (!initialized_) return;
    cfg_ = cfg;
    normalize_tray_config_local(cfg_);
    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
    update_shell_icon(false);
    flyout_.update_state(cfg_, tray_tokens_);
}

void TrayController::refresh_theme() {
    if (!initialized_) return;
    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
    update_shell_icon(false);
    flyout_.update_state(cfg_, tray_tokens_);
}

void TrayController::set_dpi(UINT dpi) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi) return;
    dpi_ = dpi;
    update_shell_icon(false);
    flyout_.set_dpi(dpi_);
}

void TrayController::show_flyout() {
    POINT cursor{};
    GetCursorPos(&cursor);

    RECT icon_rc{};
    bool has_icon_rc = (host_hwnd_ != nullptr) && query_shell_tray_icon_rect(host_hwnd_, kTrayIconId, icon_rc);

    POINT probe = has_icon_rc
        ? POINT{ (icon_rc.left + icon_rc.right) / 2, (icon_rc.top + icon_rc.bottom) / 2 }
        : cursor;
    UINT active_dpi = query_dpi_for_point(probe);
    if (active_dpi >= 96 && active_dpi != dpi_) {
        dpi_ = active_dpi;
        update_shell_icon(false);
    }

    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
    flyout_.show_at(cursor, has_icon_rc ? &icon_rc : nullptr, cfg_, tray_tokens_, dpi_);
}

void TrayController::dismiss_flyout() {
    flyout_.dismiss();
}

void TrayController::invoke_toggle(bool toggled_from_left_click) {
    cfg_.enabled = !cfg_.enabled;
    lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
    update_shell_icon(false);
    flyout_.update_state(cfg_, tray_tokens_);

    if (toggled_from_left_click) {
        left_click_toggled_ = true;
        last_left_click_tick_ = GetTickCount64();
    }

    if (callbacks_.on_toggle_enabled) {
        callbacks_.on_toggle_enabled(cfg_.enabled);
    } else if (callbacks_.on_config_changed) {
        callbacks_.on_config_changed(cfg_);
    } else if (host_hwnd_) {
        PostMessageW(host_hwnd_, kWmAppToggleEnabled, 0, 0);
    }
}

void TrayController::invoke_open_settings() {
    if (callbacks_.on_open_settings) {
        callbacks_.on_open_settings();
    } else if (host_hwnd_) {
        PostMessageW(host_hwnd_, kWmAppShowSettings, 0, 0);
    }
}

void TrayController::invoke_open_converter() {
    if (callbacks_.on_open_converter) {
        callbacks_.on_open_converter();
    } else if (host_hwnd_) {
        PostMessageW(host_hwnd_, kWmAppOpenConverter, 0, 0);
    }
}

void TrayController::invoke_restart() {
    if (callbacks_.on_restart) {
        callbacks_.on_restart();
    } else if (host_hwnd_) {
        PostMessageW(host_hwnd_, kWmAppRestartApp, 0, 0);
    }
}

void TrayController::invoke_quit() {
    if (callbacks_.on_quit) {
        callbacks_.on_quit();
    } else if (host_hwnd_) {
        PostMessageW(host_hwnd_, WM_CLOSE, 0, 0);
    }
}

void TrayController::handle_flyout_action(const FlyoutActionResult& res, const WinConfig& updated_cfg) {
    if (!res.handled) return;

    if (res.config_changed) {
        cfg_ = updated_cfg;
        normalize_tray_config_local(cfg_);
        lotus_theme_resolve_from_config(&cfg_.theme, true, &tray_tokens_);
        update_shell_icon(false);
        flyout_.update_state(cfg_, tray_tokens_);

        if (res.toggled_enabled && callbacks_.on_toggle_enabled) {
            callbacks_.on_toggle_enabled(cfg_.enabled);
        } else if (callbacks_.on_config_changed) {
            callbacks_.on_config_changed(cfg_);
        }
    }

    if (res.should_dismiss) {
        switch (res.triggered_action) {
            case FlyoutItemId::ActionConverter:
                invoke_open_converter();
                break;
            case FlyoutItemId::ActionSettings:
                invoke_open_settings();
                break;
            case FlyoutItemId::ActionRestart:
                invoke_restart();
                break;
            case FlyoutItemId::ActionQuit:
                invoke_quit();
                break;
            default:
                break;
        }
    }
}

void TrayController::handle_tray_notification(WPARAM /*wParam*/, LPARAM lParam, bool allow_ui_popup) {
    const UINT mouse_msg = static_cast<UINT>(LOWORD(lParam));
    const uint64_t now = GetTickCount64();

    switch (mouse_msg) {
        case WM_LBUTTONUP:
        case 0x0400 /* NIN_SELECT */:
            if (ignore_next_lbuttonup_) {
                ignore_next_lbuttonup_ = false;
                return;
            }
            invoke_toggle(true);
            return;

        case WM_LBUTTONDBLCLK: {
            ignore_next_lbuttonup_ = true;
            // Revert immediate first-click toggle if double-click completed within OS threshold
            if (left_click_toggled_ && (now - last_left_click_tick_) <= GetDoubleClickTime() + 50u) {
                left_click_toggled_ = false;
                invoke_toggle(false);
            }
            dismiss_flyout();
            invoke_open_settings();
            return;
        }

        case WM_RBUTTONUP:
        case WM_CONTEXTMENU: {
            // Avoid double-firing when WM_RBUTTONUP is immediately followed by WM_CONTEXTMENU
            if ((now - last_right_popup_tick_) < 160u) {
                return;
            }
            // If flyout was just closed by clicking the tray icon itself (< 180ms ago), keep it closed
            if ((now - flyout_.last_dismiss_tick()) < 180u) {
                last_right_popup_tick_ = now;
                return;
            }
            last_right_popup_tick_ = now;
            if (flyout_.is_visible()) {
                dismiss_flyout();
            } else if (allow_ui_popup) {
                show_flyout();
            }
            return;
        }

        default:
            break;
    }
}

bool TrayController::handle_host_message(UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* out_result) {
    if (!initialized_) return false;

    if (taskbar_created_msg_ != 0 && msg == taskbar_created_msg_) {
        reinstall_tray_icon();
        if (out_result) *out_result = 0;
        return true;
    }

    if (msg == kWmAppTrayCallback) {
        handle_tray_notification(wParam, lParam, true);
        if (out_result) *out_result = 0;
        return true;
    }

    if (msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE) {
        if (msg == WM_THEMECHANGED ||
            lotus_theme_is_immersive_color_change(msg, lParam) ||
            (lParam != 0 && std::wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"WindowsThemeElement") == 0) ||
            (lParam != 0 && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"Accessibility") == 0)) {
            lotus_theme_invalidate_win_os_cache();
            refresh_theme();
        }
        return false; // Let host also handle WM_SETTINGCHANGE / WM_THEMECHANGED for its own app tokens
    }

    if (msg == WM_DPICHANGED) {
        set_dpi(HIWORD(wParam));
        return false;
    }

    return false;
}

} // namespace lotus::win
