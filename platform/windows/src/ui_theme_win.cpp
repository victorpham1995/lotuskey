#include "ui_theme_win.h"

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
#include <cwchar>

namespace lotus::win {

namespace {

// Dynamic DWM attribute constants (Windows 10 1903+ & Windows 11 21H2 / 22H2+)
constexpr DWORD kDwmwaUseImmersiveDarkModeOld = 19;
constexpr DWORD kDwmwaUseImmersiveDarkMode    = 20;
constexpr DWORD kDwmwaWindowCornerPreference  = 33;
constexpr DWORD kDwmwaBorderColor             = 34;
constexpr DWORD kDwmwaSystemBackdropType      = 38;

constexpr DWORD kDwmwcpRound                  = 2;
constexpr DWORD kDwmsbtNone                   = 1;
constexpr DWORD kDwmsbtMainWindow             = 2; // Mica
constexpr DWORD kDwmsbtTransientWindow        = 3; // Acrylic

// Undocumented uxtheme.dll ordinals (Windows 10 1903+ / Windows 11)
constexpr WORD kOrdinalAllowDarkModeForWindow = 133;
constexpr WORD kOrdinalSetPreferredAppMode    = 135;
constexpr WORD kOrdinalFlushMenuThemes        = 136;

constexpr wchar_t kDropdownClassName[] = L"LotusKeyThemeDropdownPopup_v1";

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800u
#endif

HMODULE load_system32_dll_local(const wchar_t* dll_name) {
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

HMODULE get_uxtheme_module() {
    static HMODULE mod = load_system32_dll_local(L"uxtheme.dll");
    return mod;
}

HMODULE get_dwmapi_module() {
    static HMODULE mod = load_system32_dll_local(L"dwmapi.dll");
    return mod;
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

bool wcs_ieq_local(const wchar_t* a, const wchar_t* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        wchar_t ca = (*a >= L'A' && *a <= L'Z') ? static_cast<wchar_t>(*a - L'A' + L'a') : *a;
        wchar_t cb = (*b >= L'A' && *b <= L'Z') ? static_cast<wchar_t>(*b - L'A' + L'a') : *b;
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == L'\0' && *b == L'\0';
}

} // namespace

int ui_scale_dip(int px, UINT dpi) {
    if (dpi == 0) dpi = 96;
    return MulDiv(px, static_cast<int>(dpi), 96);
}

float ui_scale_dip_f(float px, UINT dpi) {
    if (dpi == 0) dpi = 96;
    return px * (static_cast<float>(dpi) / 96.0f);
}

UINT query_window_dpi(HWND hwnd) {
    if (hwnd && IsWindow(hwnd)) {
        HMODULE u32 = GetModuleHandleW(L"user32.dll");
        if (u32) {
            using GetDpiForWinFn = UINT(WINAPI*)(HWND);
            auto fn = reinterpret_cast<GetDpiForWinFn>(
                reinterpret_cast<void*>(GetProcAddress(u32, "GetDpiForWindow"))
            );
            if (fn) {
                UINT dpi = fn(hwnd);
                if (dpi >= 96) return dpi;
            }
        }
        RECT rc{};
        if (GetWindowRect(hwnd, &rc)) {
            return query_point_dpi(POINT{ (rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2 });
        }
    }
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        using GetDpiForSysFn = UINT(WINAPI*)();
        auto fn = reinterpret_cast<GetDpiForSysFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "GetDpiForSystem"))
        );
        if (fn) {
            UINT sys_dpi = fn();
            if (sys_dpi >= 96) return sys_dpi;
        }
    }
    return 96;
}

UINT query_point_dpi(POINT pt) {
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (mon) {
        HMODULE shcore = load_system32_dll_local(L"shcore.dll");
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
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        using GetDpiForSysFn = UINT(WINAPI*)();
        auto fn = reinterpret_cast<GetDpiForSysFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "GetDpiForSystem"))
        );
        if (fn) {
            UINT sys_dpi = fn();
            if (sys_dpi >= 96) return sys_dpi;
        }
    }
    return 96;
}

RECT get_monitor_work_area_for_point(POINT pt) {
    RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        }
    }
    return work;
}

RECT get_monitor_work_area_for_window(HWND hwnd) {
    RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    HMONITOR mon = (hwnd && IsWindow(hwnd))
        ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)
        : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        }
    }
    return work;
}

RECT clamp_rect_to_work_area(int x, int y, int width, int height, const RECT& work_area) {
    const int wa_w = std::max(1, static_cast<int>(work_area.right - work_area.left));
    const int wa_h = std::max(1, static_cast<int>(work_area.bottom - work_area.top));
    const int w = std::min(std::max(1, width), wa_w);
    const int h = std::min(std::max(1, height), wa_h);

    if (x + w > work_area.right) x = work_area.right - w;
    if (x < work_area.left) x = work_area.left;
    if (y + h > work_area.bottom) y = work_area.bottom - h;
    if (y < work_area.top) y = work_area.top;

    return RECT{ x, y, x + w, y + h };
}

bool adjust_client_window_size(HWND hwnd, int client_w, int client_h, UINT dpi, int& out_win_w, int& out_win_h) {
    DWORD style = hwnd ? static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE))
                       : (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
    DWORD ex_style = hwnd ? static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE)) : 0;

    RECT rc{ 0, 0, client_w, client_h };
    bool ok = false;

    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    UINT frame_dpi = (hwnd && IsWindow(hwnd)) ? query_window_dpi(hwnd) : ((dpi >= 96) ? dpi : 96);
    if (u32) {
        using AdjustRectDpiFn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        auto fn = reinterpret_cast<AdjustRectDpiFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "AdjustWindowRectExForDpi"))
        );
        if (fn && fn(&rc, style, FALSE, ex_style, frame_dpi)) {
            ok = true;
        }
    }
    if (!ok) {
        ok = (AdjustWindowRectEx(&rc, style, FALSE, ex_style) != FALSE);
    }
    out_win_w = rc.right - rc.left;
    out_win_h = rc.bottom - rc.top;
    return ok;
}

bool is_system_theme_change_msg(UINT msg, LPARAM lParam) {
    if (lotus_theme_is_immersive_color_change(msg, lParam)) {
        return true;
    }
    if (msg == WM_SETTINGCHANGE && lParam != 0) {
        return wcs_ieq_local(reinterpret_cast<const wchar_t*>(lParam), L"WindowsThemeElement");
    }
    return false;
}

void init_uxtheme_dark_support(bool allow_dark) {
    HMODULE uxtheme = get_uxtheme_module();
    if (!uxtheme) return;

    using SetPreferredAppModeFn = int(WINAPI*)(int);
    auto set_app_mode = reinterpret_cast<SetPreferredAppModeFn>(
        reinterpret_cast<void*>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(kOrdinalSetPreferredAppMode)))
    );
    if (set_app_mode) {
        // PreferredAppMode::AllowDark (1) allows Windows to respect AllowDarkModeForWindow per-HWND
        // and follows system/app theme seamlessly without locking out Light mode.
        set_app_mode(allow_dark ? 1 /* AllowDark */ : 3 /* ForceLight */);
    }

    using FlushMenuThemesFn = void(WINAPI*)();
    auto flush_menus = reinterpret_cast<FlushMenuThemesFn>(
        reinterpret_cast<void*>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(kOrdinalFlushMenuThemes)))
    );
    if (flush_menus) {
        flush_menus();
    }
}

DwmApplyResult apply_adaptive_window_chrome(
    HWND hwnd,
    const LotusThemeTokens& tokens,
    const LotusThemeConfig& theme_cfg,
    WindowBackdropKind preferred_backdrop,
    int fallback_corner_radius_px
) {
    DwmApplyResult res;
    if (!hwnd || !IsWindow(hwnd)) return res;

    init_uxtheme_dark_support(true);

    HMODULE uxtheme = get_uxtheme_module();
    if (uxtheme) {
        using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);
        auto allow_dark = reinterpret_cast<AllowDarkModeForWindowFn>(
            reinterpret_cast<void*>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(kOrdinalAllowDarkModeForWindow)))
        );
        if (allow_dark) {
            allow_dark(hwnd, tokens.is_dark ? TRUE : FALSE);
            res.uxtheme_applied = true;
        }
    }

    HMODULE dwmapi = get_dwmapi_module();
    if (dwmapi) {
        using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        auto set_attr = reinterpret_cast<DwmSetAttrFn>(
            reinterpret_cast<void*>(GetProcAddress(dwmapi, "DwmSetWindowAttribute"))
        );
        if (set_attr) {
            HIGHCONTRASTW hc{};
            hc.cbSize = sizeof(hc);
            const bool is_hc = (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) != FALSE) &&
                               ((hc.dwFlags & HCF_HIGHCONTRASTON) != 0u);

            BOOL dark = tokens.is_dark ? TRUE : FALSE;
            if (SUCCEEDED(set_attr(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark))) ||
                SUCCEEDED(set_attr(hwnd, kDwmwaUseImmersiveDarkModeOld, &dark, sizeof(dark)))) {
                res.dark_mode_applied = true;
            }

            DWORD corner = kDwmwcpRound;
            if (SUCCEEDED(set_attr(hwnd, kDwmwaWindowCornerPreference, &corner, sizeof(corner)))) {
                res.corner_applied = true;
            }

            COLORREF border_cref = 0xFFFFFFFFu;
            if (!is_hc) {
                uint32_t border_rgb = lotus_theme_alpha_blend(tokens.border_strong_rgba, tokens.bg_window);
                border_cref = lotus_theme_to_colorref(border_rgb);
            }
            if (SUCCEEDED(set_attr(hwnd, kDwmwaBorderColor, &border_cref, sizeof(border_cref)))) {
                res.border_applied = true;
            }

            DWORD backdrop = kDwmsbtNone;
            if (!is_hc && theme_cfg.surface_style != LOTUS_SURFACE_SOLID) {
                if (preferred_backdrop == WindowBackdropKind::MainWindowMica) {
                    backdrop = kDwmsbtMainWindow;
                } else if (preferred_backdrop == WindowBackdropKind::TransientAcrylic) {
                    backdrop = kDwmsbtTransientWindow;
                }
            }
            if (SUCCEEDED(set_attr(hwnd, kDwmwaSystemBackdropType, &backdrop, sizeof(backdrop)))) {
                res.backdrop_applied = true;
            }
        }
    }

    if (!res.corner_applied && fallback_corner_radius_px > 0) {
        RECT rc{};
        if (GetWindowRect(hwnd, &rc)) {
            const int w = rc.right - rc.left;
            const int h = rc.bottom - rc.top;
            if (w > 0 && h > 0) {
                HRGN rgn = CreateRoundRectRgn(
                    0, 0, w + 1, h + 1,
                    fallback_corner_radius_px * 2,
                    fallback_corner_radius_px * 2
                );
                if (rgn) {
                    if (SetWindowRgn(hwnd, rgn, TRUE) == 0) {
                        DeleteObject(rgn);
                    }
                }
            }
        }
    } else if (res.corner_applied && fallback_corner_radius_px > 0) {
        SetWindowRgn(hwnd, nullptr, FALSE);
    }

    SetWindowPos(
        hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
    );

    return res;
}

void apply_dark_mode_to_child_control(HWND child, bool is_dark) {
    if (!child || !IsWindow(child)) return;

    HMODULE uxtheme = get_uxtheme_module();
    if (!uxtheme) return;

    using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);
    auto allow_dark = reinterpret_cast<AllowDarkModeForWindowFn>(
        reinterpret_cast<void*>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(kOrdinalAllowDarkModeForWindow)))
    );
    if (allow_dark) {
        allow_dark(child, is_dark ? TRUE : FALSE);
    }

    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    auto set_theme = reinterpret_cast<SetWindowThemeFn>(
        reinterpret_cast<void*>(GetProcAddress(uxtheme, "SetWindowTheme"))
    );
    if (set_theme) {
        set_theme(child, is_dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    }
}

bool apply_window_app_icon(HWND hwnd, HINSTANCE hinstance, UINT dpi, HICON& inout_big, HICON& inout_small) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    HINSTANCE inst = hinstance ? hinstance : GetModuleHandleW(nullptr);
    if (dpi == 0) dpi = query_window_dpi(hwnd);

    const int big_px = ui_scale_dip(32, dpi);
    const int small_px = tray_icon_size_for_dpi(dpi);

    HICON new_big = reinterpret_cast<HICON>(LoadImageW(
        inst,
        MAKEINTRESOURCEW(kIdAppIcon),
        IMAGE_ICON,
        big_px,
        big_px,
        LR_DEFAULTCOLOR
    ));
    HICON new_small = reinterpret_cast<HICON>(LoadImageW(
        inst,
        MAKEINTRESOURCEW(kIdAppIcon),
        IMAGE_ICON,
        small_px,
        small_px,
        LR_DEFAULTCOLOR
    ));

    if (!new_big && !new_small) {
        return false;
    }

    if (new_big) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(new_big));
        if (inout_big && inout_big != new_big) {
            DestroyIcon(inout_big);
        }
        inout_big = new_big;
    }
    if (new_small) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(new_small));
        if (inout_small && inout_small != new_small) {
            DestroyIcon(inout_small);
        }
        inout_small = new_small;
    }
    return true;
}

void destroy_window_app_icons(HICON& inout_big, HICON& inout_small) {
    if (inout_big) {
        DestroyIcon(inout_big);
        inout_big = nullptr;
    }
    if (inout_small) {
        DestroyIcon(inout_small);
        inout_small = nullptr;
    }
}

uint32_t theme_muted_text_rgb(const LotusThemeTokens& /*tokens*/) {
    return 0x71717Au;
}

uint32_t theme_seg_track_rgb(const LotusThemeTokens& tokens) {
    return tokens.is_dark ? 0x0E0E11u : 0xE8E6E0u;
}

uint32_t theme_seg_thumb_rgb(const LotusThemeTokens& tokens) {
    return tokens.is_dark ? 0x242429u : 0xFFFFFFu;
}

std::wstring utf8_to_wstring(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), &out[0], needed);
    return out;
}

std::string wstring_to_utf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), &out[0], needed, nullptr, nullptr);
    return out;
}

std::wstring ui_str(LotusLang lang, LotusStringId id) {
    wchar_t buf[256]{};
    lotus_str_w(lang, id, buf, static_cast<int>(sizeof(buf) / sizeof(buf[0])));
    return std::wstring(buf);
}

std::wstring ui_str_clean(LotusLang lang, LotusStringId id) {
    std::wstring s = ui_str(lang, id);
    while (!s.empty() && (s.back() == L':' || s.back() == L' ')) {
        s.pop_back();
    }
    return s;
}

std::wstring format_shortcut_label(ToggleShortcut shortcut, LotusLang lang) {
    switch (shortcut) {
        case ToggleShortcut::Both:       return ui_str(lang, LOTUS_STR_TG_BOTH);
        case ToggleShortcut::CtrlShift:  return ui_str(lang, LOTUS_STR_TG_CTRL_SHIFT);
        case ToggleShortcut::AltZ:       return ui_str(lang, LOTUS_STR_TG_ALT_Z);
        case ToggleShortcut::ShiftSpace: return ui_str(lang, LOTUS_STR_TG_SHIFT_SPACE);
        case ToggleShortcut::None:
        default:                         return ui_str(lang, LOTUS_STR_TG_NONE);
    }
}

std::wstring format_hotkey_badge(ToggleShortcut shortcut) {
    switch (shortcut) {
        case ToggleShortcut::Both:       return L"Ctrl+Shift / Alt+Z";
        case ToggleShortcut::CtrlShift:  return L"Ctrl+Shift";
        case ToggleShortcut::AltZ:       return L"Alt+Z";
        case ToggleShortcut::ShiftSpace: return L"Shift+Space";
        case ToggleShortcut::None:
        default:                         return L"";
    }
}

HBRUSH create_theme_brush(uint32_t rgb) {
    return CreateSolidBrush(lotus_theme_to_colorref(rgb));
}

void add_rounded_rect_path(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float max_r = std::min(w, h) * 0.5f;
    float radius = std::max(0.0f, std::min(r, max_r));
    if (radius <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    float d = radius * 2.0f;
    path.StartFigure();
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void draw_rounded_card(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    uint32_t fill_rgb,
    uint32_t border_rgba,
    float border_w
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);
    Gdiplus::SolidBrush fill(to_gdip(fill_rgb));
    g.FillPath(&fill, &path);

    if (LOTUS_COLOR_A(border_rgba) > 0 && border_w > 0.0f) {
        Gdiplus::Pen pen(to_gdip_argb(border_rgba), border_w);
        g.DrawPath(&pen, &path);
    }
}

void draw_hairline_divider(
    Gdiplus::Graphics& g,
    float x1,
    float y,
    float x2,
    const LotusThemeTokens& tokens
) {
    if (x2 <= x1) return;
    Gdiplus::Pen pen(to_gdip_argb(tokens.border_rgba), 1.0f);
    g.DrawLine(&pen, x1, y, x2, y);
}

void draw_segmented_track(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens
) {
    draw_rounded_card(g, rc, radius, theme_seg_track_rgb(tokens), tokens.border_rgba, 1.0f);
}

void draw_status_toggle_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);

    Gdiplus::SolidBrush fill(to_gdip(hovered ? tokens.bg_hover : tokens.bg_elevated));
    g.FillPath(&fill, &path);

    Gdiplus::Pen border(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
    g.DrawPath(&border, &path);

    if (focused) {
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&fpen, &path);
    }

    const float pad_x = std::max(8.0f, h * 0.34f);
    const float dot_d = std::max(7.0f, std::min(9.0f, h * 0.30f));
    const float dot_x = x + pad_x;
    const float dot_y = y + (h - dot_d) * 0.5f;

    if (active) {
        Gdiplus::SolidBrush dot_fill(to_gdip(tokens.accent_solid));
        g.FillEllipse(&dot_fill, dot_x, dot_y, dot_d, dot_d);
    } else {
        Gdiplus::Pen dot_ring(to_gdip(theme_muted_text_rgb(tokens)), 1.5f);
        g.DrawEllipse(&dot_ring, dot_x + 0.5f, dot_y + 0.5f, dot_d - 1.0f, dot_d - 1.0f);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const float text_x = dot_x + dot_d + std::max(6.0f, h * 0.24f);
    Gdiplus::SolidBrush txt(to_gdip(tokens.text_primary));
    Gdiplus::RectF trc(text_x, y, std::max(10.0f, (x + w - pad_x) - text_x), h);
    g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);
}

void draw_tab_underline_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float hover_radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused,
    float indicator_h
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    if (hovered && !active) {
        Gdiplus::GraphicsPath hpath;
        add_rounded_rect_path(hpath, x + 2.0f, y + 2.0f, std::max(2.0f, w - 4.0f), std::max(2.0f, h - 6.0f), hover_radius);
        Gdiplus::SolidBrush hfill(to_gdip(tokens.bg_hover));
        g.FillPath(&hfill, &hpath);
    }

    if (focused) {
        Gdiplus::GraphicsPath fpath;
        add_rounded_rect_path(fpath, x + 1.0f, y + 1.0f, std::max(2.0f, w - 2.0f), std::max(2.0f, h - 4.0f), hover_radius);
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&fpen, &fpath);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const uint32_t text_rgb = (active || hovered) ? tokens.text_primary : tokens.text_secondary;
    Gdiplus::SolidBrush txt(to_gdip(text_rgb));
    Gdiplus::RectF trc(x + 2.0f, y, std::max(4.0f, w - 4.0f), std::max(4.0f, h - indicator_h));
    g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);

    if (active) {
        const float bar_h = std::max(2.0f, indicator_h);
        Gdiplus::SolidBrush bar(to_gdip(tokens.accent_solid));
        g.FillRectangle(&bar, x + 4.0f, y + h - bar_h, std::max(4.0f, w - 8.0f), bar_h);
    }
}

void draw_toggle_switch_row(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool checked,
    bool hovered,
    bool focused,
    bool muted,
    float radius,
    float switch_w,
    float switch_h
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    if (hovered) {
        Gdiplus::GraphicsPath row_bg;
        add_rounded_rect_path(row_bg, x, y, w, h, radius);
        Gdiplus::SolidBrush hfill(to_gdip(tokens.bg_hover));
        g.FillPath(&hfill, &row_bg);
    }
    if (focused) {
        Gdiplus::GraphicsPath fpath;
        add_rounded_rect_path(fpath, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, radius);
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.25f);
        g.DrawPath(&fpen, &fpath);
    }

    const float pad = 6.0f;
    const float sw_h = std::min(switch_h, std::max(14.0f, h - 4.0f));
    const float sw_w = std::max(sw_h * 1.65f, switch_w);
    const int sw_left = static_cast<int>(x + w - pad - sw_w);
    const int sw_top = static_cast<int>(y + (h - sw_h) * 0.5f);
    RECT sw_rc{
        sw_left,
        sw_top,
        sw_left + static_cast<int>(sw_w),
        sw_top + static_cast<int>(sw_h)
    };
    draw_toggle_switch(g, sw_rc, tokens, checked, hovered, false);

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const uint32_t text_rgb = muted ? tokens.text_secondary : tokens.text_primary;
    Gdiplus::SolidBrush txt(to_gdip(text_rgb));
    Gdiplus::RectF trc(x + pad, y, std::max(10.0f, static_cast<float>(sw_left) - (x + pad) - 8.0f), h);
    g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);
}

void draw_chevron_icon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    int direction_0down_1up_2right,
    uint32_t rgb,
    float stroke_w
) {
    Gdiplus::Pen pen(to_gdip(rgb), stroke_w);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    if (direction_0down_1up_2right == 1) {
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(cx - size * 0.34f, cy + size * 0.16f),
            Gdiplus::PointF(cx, cy - size * 0.18f),
            Gdiplus::PointF(cx + size * 0.34f, cy + size * 0.16f)
        };
        g.DrawLines(&pen, pts, 3);
    } else if (direction_0down_1up_2right == 2) {
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(cx - size * 0.16f, cy - size * 0.34f),
            Gdiplus::PointF(cx + size * 0.18f, cy),
            Gdiplus::PointF(cx - size * 0.16f, cy + size * 0.34f)
        };
        g.DrawLines(&pen, pts, 3);
    } else {
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(cx - size * 0.34f, cy - size * 0.16f),
            Gdiplus::PointF(cx, cy + size * 0.18f),
            Gdiplus::PointF(cx + size * 0.34f, cy - size * 0.16f)
        };
        g.DrawLines(&pen, pts, 3);
    }
}

void draw_checkmark_icon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    uint32_t rgb,
    float stroke_w
) {
    Gdiplus::Pen pen(to_gdip(rgb), stroke_w);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::PointF pts[3] = {
        Gdiplus::PointF(cx - size * 0.34f, cy + size * 0.02f),
        Gdiplus::PointF(cx - size * 0.06f, cy + size * 0.30f),
        Gdiplus::PointF(cx + size * 0.36f, cy - size * 0.24f)
    };
    g.DrawLines(&pen, pts, 3);
}

void draw_bidirectional_arrow(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float width,
    uint32_t rgb,
    float stroke_w
) {
    Gdiplus::Pen pen(to_gdip(rgb), stroke_w);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    float half = width * 0.42f;
    float tip = width * 0.20f;
    g.DrawLine(&pen, cx - half, cy, cx + half, cy);
    Gdiplus::PointF left_tip[3] = {
        Gdiplus::PointF(cx - half + tip, cy - tip),
        Gdiplus::PointF(cx - half, cy),
        Gdiplus::PointF(cx - half + tip, cy + tip)
    };
    Gdiplus::PointF right_tip[3] = {
        Gdiplus::PointF(cx + half - tip, cy - tip),
        Gdiplus::PointF(cx + half, cy),
        Gdiplus::PointF(cx + half - tip, cy + tip)
    };
    g.DrawLines(&pen, left_tip, 3);
    g.DrawLines(&pen, right_tip, 3);
}

void draw_pill_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused,
    const std::wstring& keycap,
    const Gdiplus::Font* keycap_font
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);

    if (active) {
        // Anti-Slop neutral elevated segmented thumb (#242429 dark / #FFFFFF light) — never saturated accent fill
        Gdiplus::SolidBrush fill(to_gdip(theme_seg_thumb_rgb(tokens)));
        g.FillPath(&fill, &path);
        Gdiplus::Pen border(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&border, &path);
    } else if (hovered) {
        Gdiplus::SolidBrush fill(to_gdip(tokens.bg_hover));
        g.FillPath(&fill, &path);
    }

    if (focused) {
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&fpen, &path);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const uint32_t text_rgb = (active || hovered) ? tokens.text_primary : tokens.text_secondary;
    Gdiplus::SolidBrush txt(to_gdip(text_rgb));

    if (!keycap.empty() && keycap_font) {
        Gdiplus::RectF lbl_m;
        Gdiplus::RectF cap_m;
        g.MeasureString(label.c_str(), -1, &font, Gdiplus::PointF(0, 0), &lbl_m);
        g.MeasureString(keycap.c_str(), -1, keycap_font, Gdiplus::PointF(0, 0), &cap_m);

        const float cap_pad = 8.0f;
        const float cap_w = std::max(16.0f, cap_m.Width + cap_pad);
        const float cap_h = std::min(h - 8.0f, std::max(15.0f, cap_m.Height + 2.0f));
        const float gap = 4.0f;
        const float total_w = std::min(w - 6.0f, lbl_m.Width + gap + cap_w);
        const float start_x = x + (w - total_w) * 0.5f;
        const float text_w = std::max(10.0f, total_w - cap_w - gap);

        Gdiplus::RectF trc(start_x, y, text_w, h);
        g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);

        const float kx = start_x + text_w + gap;
        const float ky = y + (h - cap_h) * 0.5f;
        Gdiplus::GraphicsPath kpath;
        add_rounded_rect_path(kpath, kx, ky, cap_w, cap_h, 4.0f);
        uint32_t cap_bg = active ? tokens.bg_surface : tokens.bg_elevated;
        Gdiplus::SolidBrush kfill(to_gdip(cap_bg));
        g.FillPath(&kfill, &kpath);
        Gdiplus::Pen kborder(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&kborder, &kpath);

        Gdiplus::SolidBrush ktxt(to_gdip(tokens.text_secondary));
        Gdiplus::RectF krc(kx, ky, cap_w, cap_h);
        g.DrawString(keycap.c_str(), -1, keycap_font, krc, &fmt, &ktxt);
    } else {
        Gdiplus::RectF trc(x + 3.0f, y, std::max(6.0f, w - 6.0f), h);
        g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);
    }
}

void draw_neutral_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool primary_accent,
    bool enabled,
    bool hovered,
    bool focused,
    const std::wstring& keycap,
    const Gdiplus::Font* keycap_font
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);

    uint32_t bg_rgb = tokens.bg_elevated;
    uint32_t fg_rgb = tokens.text_primary;
    uint32_t border_rgba = tokens.border_strong_rgba;

    if (!enabled) {
        bg_rgb = tokens.bg_surface;
        fg_rgb = tokens.text_secondary;
        border_rgba = tokens.border_rgba;
    } else if (primary_accent) {
        bg_rgb = hovered
            ? lotus_theme_alpha_blend(LOTUS_RGBA(255, 255, 255, 22), tokens.accent_solid)
            : tokens.accent_solid;
        fg_rgb = tokens.accent_fg;
        border_rgba = LOTUS_RGBA(LOTUS_COLOR_R(tokens.accent_solid),
                                 LOTUS_COLOR_G(tokens.accent_solid),
                                 LOTUS_COLOR_B(tokens.accent_solid), 255);
    } else if (hovered) {
        bg_rgb = tokens.bg_hover;
    }

    Gdiplus::SolidBrush fill(to_gdip(bg_rgb));
    g.FillPath(&fill, &path);
    Gdiplus::Pen border(to_gdip_argb(border_rgba), 1.0f);
    g.DrawPath(&border, &path);

    if (focused && enabled) {
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&fpen, &path);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::SolidBrush txt(to_gdip(fg_rgb, enabled ? 255 : 140));
    if (!keycap.empty() && keycap_font) {
        Gdiplus::RectF lbl_m;
        Gdiplus::RectF cap_m;
        g.MeasureString(label.c_str(), -1, &font, Gdiplus::PointF(0, 0), &lbl_m);
        g.MeasureString(keycap.c_str(), -1, keycap_font, Gdiplus::PointF(0, 0), &cap_m);

        const float cap_w = std::max(16.0f, cap_m.Width + 8.0f);
        const float cap_h = std::min(h - 8.0f, std::max(15.0f, cap_m.Height + 2.0f));
        const float gap = 5.0f;
        const float total_w = std::min(w - 8.0f, lbl_m.Width + gap + cap_w);
        const float start_x = x + (w - total_w) * 0.5f;
        const float text_w = std::max(10.0f, total_w - cap_w - gap);

        Gdiplus::RectF trc(start_x, y, text_w, h);
        g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);

        const float kx = start_x + text_w + gap;
        const float ky = y + (h - cap_h) * 0.5f;
        Gdiplus::GraphicsPath kpath;
        add_rounded_rect_path(kpath, kx, ky, cap_w, cap_h, 4.0f);
        Gdiplus::SolidBrush kfill(to_gdip(tokens.bg_surface));
        g.FillPath(&kfill, &kpath);
        Gdiplus::Pen kborder(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&kborder, &kpath);
        Gdiplus::SolidBrush ktxt(to_gdip(tokens.text_secondary));
        Gdiplus::RectF krc(kx, ky, cap_w, cap_h);
        g.DrawString(keycap.c_str(), -1, keycap_font, krc, &fmt, &ktxt);
    } else {
        Gdiplus::RectF trc(x + 4.0f, y, std::max(6.0f, w - 8.0f), h);
        g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);
    }
}

void draw_toggle_switch(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    bool checked,
    bool hovered,
    bool focused
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    const float r = h * 0.5f;
    Gdiplus::GraphicsPath track;
    add_rounded_rect_path(track, x, y, w, h, r);

    uint32_t track_rgb = checked ? tokens.accent_solid : tokens.switch_off;
    if (hovered) {
        track_rgb = lotus_theme_alpha_blend(
            tokens.is_dark ? LOTUS_RGBA(255, 255, 255, 26) : LOTUS_RGBA(0, 0, 0, 18),
            track_rgb
        );
    }
    Gdiplus::SolidBrush fill(to_gdip(track_rgb));
    g.FillPath(&fill, &track);

    if (focused) {
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&fpen, &track);
    }

    const float margin = std::max(2.0f, h * 0.14f);
    const float thumb_d = std::max(6.0f, h - margin * 2.0f);
    const float thumb_x = checked ? (x + w - margin - thumb_d) : (x + margin);
    const float thumb_y = y + margin;
    const uint32_t thumb_rgb = checked ? tokens.accent_fg : 0xFFFFFFu;

    Gdiplus::SolidBrush thumb(to_gdip(thumb_rgb));
    g.FillEllipse(&thumb, thumb_x, thumb_y, thumb_d, thumb_d);
}

void draw_checkbox_row(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool checked,
    bool hovered,
    bool focused,
    bool muted,
    float radius
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    if (hovered) {
        Gdiplus::GraphicsPath row_bg;
        add_rounded_rect_path(row_bg, x, y, w, h, radius);
        Gdiplus::SolidBrush hfill(to_gdip(tokens.bg_hover));
        g.FillPath(&hfill, &row_bg);
    }
    if (focused) {
        Gdiplus::GraphicsPath fpath;
        add_rounded_rect_path(fpath, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, radius);
        Gdiplus::Pen fpen(to_gdip(tokens.accent_solid), 1.25f);
        g.DrawPath(&fpen, &fpath);
    }

    const float pad = 4.0f;
    const float box_sz = std::min(15.0f, std::max(12.0f, h * 0.56f));
    const float bx = x + w - pad - box_sz;
    const float by = y + (h - box_sz) * 0.5f;

    Gdiplus::GraphicsPath bpath;
    add_rounded_rect_path(bpath, bx, by, box_sz, box_sz, 4.0f);
    if (checked) {
        Gdiplus::SolidBrush bfill(to_gdip(tokens.accent_solid, muted ? 160 : 255));
        g.FillPath(&bfill, &bpath);
        draw_checkmark_icon(
            g,
            bx + box_sz * 0.5f,
            by + box_sz * 0.5f,
            box_sz * 0.78f,
            tokens.accent_fg,
            std::max(1.4f, box_sz * 0.14f)
        );
    } else {
        Gdiplus::SolidBrush bfill(to_gdip(tokens.bg_input));
        g.FillPath(&bfill, &bpath);
        Gdiplus::Pen bpen(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&bpen, &bpath);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const uint32_t text_rgb = muted ? tokens.text_secondary : tokens.text_primary;
    Gdiplus::SolidBrush txt(to_gdip(text_rgb));
    Gdiplus::RectF trc(x + pad, y, std::max(10.0f, bx - (x + pad) - 6.0f), h);
    g.DrawString(label.c_str(), -1, &font, trc, &fmt, &txt);
}

void draw_dropdown_box(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& value_text,
    const Gdiplus::Font& font,
    bool open,
    bool hovered,
    bool focused
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);
    Gdiplus::SolidBrush fill(to_gdip(hovered ? tokens.bg_hover : tokens.bg_input));
    g.FillPath(&fill, &path);

    if (open || focused) {
        Gdiplus::Pen pen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&pen, &path);
    } else {
        Gdiplus::Pen pen(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&pen, &path);
    }

    const float chev_sz = std::min(10.0f, h * 0.42f);
    const float chev_cx = x + w - 8.0f - chev_sz * 0.5f;
    draw_chevron_icon(
        g,
        chev_cx,
        y + h * 0.5f,
        chev_sz,
        open ? 1 : 0,
        open ? tokens.accent_text : tokens.text_secondary,
        1.5f
    );

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::SolidBrush txt(to_gdip(tokens.text_primary));
    Gdiplus::RectF trc(x + 8.0f, y, std::max(10.0f, chev_cx - chev_sz - (x + 8.0f)), h);
    g.DrawString(value_text.c_str(), -1, &font, trc, &fmt, &txt);
}

void draw_input_frame(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    bool focused,
    bool error_state
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, radius);
    Gdiplus::SolidBrush fill(to_gdip(tokens.bg_input));
    g.FillPath(&fill, &path);

    if (error_state) {
        Gdiplus::Pen pen(to_gdip(tokens.danger), 1.5f);
        g.DrawPath(&pen, &path);
    } else if (focused) {
        Gdiplus::Pen pen(to_gdip(tokens.accent_solid), 1.5f);
        g.DrawPath(&pen, &path);
    } else {
        Gdiplus::Pen pen(to_gdip_argb(tokens.border_strong_rgba), 1.0f);
        g.DrawPath(&pen, &path);
    }
}

void draw_status_badge(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    bool active,
    const std::wstring& text,
    const Gdiplus::Font& font
) {
    const float x = static_cast<float>(rc.left);
    const float y = static_cast<float>(rc.top);
    const float w = static_cast<float>(rc.right - rc.left);
    const float h = static_cast<float>(rc.bottom - rc.top);
    if (w <= 0.0f || h <= 0.0f) return;

    Gdiplus::GraphicsPath path;
    add_rounded_rect_path(path, x, y, w, h, h * 0.5f);

    if (active) {
        uint32_t bg = lotus_theme_alpha_blend(tokens.accent_subtle_rgba, tokens.bg_surface);
        Gdiplus::SolidBrush fill(to_gdip(bg));
        g.FillPath(&fill, &path);
        Gdiplus::Pen pen(to_gdip_argb(tokens.accent_border_rgba), 1.0f);
        g.DrawPath(&pen, &path);
    } else {
        Gdiplus::SolidBrush fill(to_gdip(tokens.bg_elevated));
        g.FillPath(&fill, &path);
        Gdiplus::Pen pen(to_gdip_argb(tokens.border_rgba), 1.0f);
        g.DrawPath(&pen, &path);
    }

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::SolidBrush txt(to_gdip(active ? tokens.accent_text : tokens.text_secondary));
    Gdiplus::RectF trc(x + 4.0f, y, std::max(4.0f, w - 8.0f), h);
    g.DrawString(text.c_str(), -1, &font, trc, &fmt, &txt);
}

void draw_list_scrollbar_thumb(
    Gdiplus::Graphics& g,
    const RECT& list_rc,
    int total_items,
    int visible_rows,
    int scroll_offset,
    const LotusThemeTokens& tokens,
    UINT dpi
) {
    if (total_items <= visible_rows || visible_rows <= 0) return;

    const int pad = ui_scale_dip(3, dpi);
    const float track_h = static_cast<float>((list_rc.bottom - list_rc.top) - pad * 2);
    if (track_h <= 8.0f) return;

    const float thumb_w = static_cast<float>(std::max(3, ui_scale_dip(3, dpi)));
    const float min_thumb_h = static_cast<float>(ui_scale_dip(16, dpi));
    const float raw_thumb_h = track_h * (static_cast<float>(visible_rows) / static_cast<float>(total_items));
    const float thumb_h = std::min(track_h, std::max(min_thumb_h, raw_thumb_h));

    const int max_scroll = std::max(1, total_items - visible_rows);
    const int clamped_scroll = std::max(0, std::min(scroll_offset, max_scroll));
    const float ratio = static_cast<float>(clamped_scroll) / static_cast<float>(max_scroll);

    const float tx = static_cast<float>(list_rc.right - pad) - thumb_w;
    const float ty = static_cast<float>(list_rc.top + pad) + ratio * (track_h - thumb_h);

    Gdiplus::GraphicsPath thumb_path;
    add_rounded_rect_path(thumb_path, tx, ty, thumb_w, thumb_h, thumb_w * 0.5f);
    Gdiplus::SolidBrush tb(to_gdip(theme_muted_text_rgb(tokens), tokens.is_dark ? 140 : 120));
    g.FillPath(&tb, &thumb_path);
}

void invalidate_item_transition(HWND hwnd, const RECT* old_rc, const RECT* new_rc, int pad_px) {
    if (!hwnd) return;
    if (old_rc && old_rc->right > old_rc->left && old_rc->bottom > old_rc->top) {
        RECT r{ old_rc->left - pad_px, old_rc->top - pad_px, old_rc->right + pad_px, old_rc->bottom + pad_px };
        InvalidateRect(hwnd, &r, FALSE);
    }
    if (new_rc && new_rc->right > new_rc->left && new_rc->bottom > new_rc->top) {
        RECT r{ new_rc->left - pad_px, new_rc->top - pad_px, new_rc->right + pad_px, new_rc->bottom + pad_px };
        InvalidateRect(hwnd, &r, FALSE);
    }
}

// ---------------------------------------------------------------------------
// UiOffscreenBuffer & UiFontCache
// ---------------------------------------------------------------------------

UiOffscreenBuffer::~UiOffscreenBuffer() {
    release();
}

void UiOffscreenBuffer::release() {
    if (mem_dc_) {
        if (old_bmp_) {
            SelectObject(mem_dc_, old_bmp_);
            old_bmp_ = nullptr;
        }
        if (bmp_) {
            DeleteObject(bmp_);
            bmp_ = nullptr;
        }
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
    } else if (bmp_) {
        DeleteObject(bmp_);
        bmp_ = nullptr;
    }
    width_ = 0;
    height_ = 0;
    needs_full_clear_ = true;
}

HDC UiOffscreenBuffer::begin_paint(HDC target_dc, int width, int height) {
    if (!target_dc || width <= 0 || height <= 0) return nullptr;
    if (mem_dc_ && bmp_ && width_ == width && height_ == height) {
        return mem_dc_;
    }

    release();
    mem_dc_ = CreateCompatibleDC(target_dc);
    if (!mem_dc_) return nullptr;
    bmp_ = CreateCompatibleBitmap(target_dc, width, height);
    if (!bmp_) {
        DeleteDC(mem_dc_);
        mem_dc_ = nullptr;
        return nullptr;
    }
    old_bmp_ = SelectObject(mem_dc_, bmp_);
    width_ = width;
    height_ = height;
    needs_full_clear_ = true;
    return mem_dc_;
}

void UiOffscreenBuffer::blit(HDC target_dc, int width, int height, const RECT* dirty_rect) const {
    if (!target_dc || !mem_dc_ || width <= 0 || height <= 0) return;
    if (dirty_rect && dirty_rect->right > dirty_rect->left && dirty_rect->bottom > dirty_rect->top) {
        const int x = (dirty_rect->left > 0) ? dirty_rect->left : 0;
        const int y = (dirty_rect->top > 0) ? dirty_rect->top : 0;
        const int r = (dirty_rect->right < width) ? dirty_rect->right : width;
        const int b = (dirty_rect->bottom < height) ? dirty_rect->bottom : height;
        if (r > x && b > y) {
            BitBlt(target_dc, x, y, r - x, b - y, mem_dc_, x, y, SRCCOPY);
            return;
        }
    }
    BitBlt(target_dc, 0, 0, width, height, mem_dc_, 0, 0, SRCCOPY);
}

UiFontCache::~UiFontCache() {
    release();
}

void UiFontCache::release() {
    kbd_.reset();
    sm_b_.reset();
    sm_.reset();
    bold_.reset();
    reg_.reset();
    title_.reset();
    family_.reset();
    dpi_ = 0;
}

bool UiFontCache::ensure(UINT dpi) {
    UINT eff = (dpi >= 96) ? dpi : 96;
    if (family_ && title_ && reg_ && bold_ && sm_ && sm_b_ && kbd_ && dpi_ == eff) {
        return true;
    }
    release();

    family_ = std::make_unique<Gdiplus::FontFamily>(L"Segoe UI");
    if (!family_ || family_->GetLastStatus() != Gdiplus::Ok) {
        const Gdiplus::FontFamily* generic_sans = Gdiplus::FontFamily::GenericSansSerif();
        family_.reset(generic_sans ? generic_sans->Clone() : nullptr);
    }
    const float px_title = static_cast<float>(ui_scale_dip(14, eff));
    const float px_reg = static_cast<float>(ui_scale_dip(12, eff));
    const float px_sm = static_cast<float>(ui_scale_dip(11, eff));
    const float px_kbd = static_cast<float>(ui_scale_dip(10, eff));

    title_ = std::make_unique<Gdiplus::Font>(family_.get(), px_title, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    reg_   = std::make_unique<Gdiplus::Font>(family_.get(), px_reg, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    bold_  = std::make_unique<Gdiplus::Font>(family_.get(), px_reg, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    sm_    = std::make_unique<Gdiplus::Font>(family_.get(), px_sm, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    sm_b_  = std::make_unique<Gdiplus::Font>(family_.get(), px_sm, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    kbd_   = std::make_unique<Gdiplus::Font>(family_.get(), px_kbd, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    dpi_ = eff;
    return true;
}

UiFontCache::UiFontCache() = default;

// ---------------------------------------------------------------------------
// ThemeDropdownPopup
// ---------------------------------------------------------------------------

ThemeDropdownPopup::ThemeDropdownPopup() = default;

ThemeDropdownPopup::~ThemeDropdownPopup() {
    dismiss();
}

bool ThemeDropdownPopup::is_visible() const {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void ThemeDropdownPopup::show(
    HINSTANCE hinstance,
    HWND owner_hwnd,
    const RECT& anchor_screen_rect,
    int width_px,
    const std::vector<DropdownOptionItem>& items,
    const LotusThemeTokens& tokens,
    const LotusThemeConfig& theme_cfg,
    UINT dpi,
    std::function<void(int, int)> on_select,
    std::function<void()> on_close
) {
    dismiss();
    if (items.empty()) return;

    HINSTANCE inst = hinstance ? hinstance : GetModuleHandleW(nullptr);
    owner_hwnd_ = owner_hwnd;
    items_ = items;
    tokens_ = tokens;
    theme_cfg_ = theme_cfg;
    dpi_ = (dpi >= 96) ? dpi : 96;
    width_px_ = std::max(width_px, ui_scale_dip(120, dpi_));
    row_h_px_ = ui_scale_dip(28, dpi_);
    pad_px_ = ui_scale_dip(6, dpi_);
    hovered_idx_ = -1;
    focused_idx_ = 0;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].selected) {
            focused_idx_ = static_cast<int>(i);
            break;
        }
    }
    on_select_ = std::move(on_select);
    on_close_ = std::move(on_close);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
    wc.lpfnWndProc = ThemeDropdownPopup::window_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kDropdownClassName;
    RegisterClassExW(&wc);

    const int total_h = pad_px_ * 2 + static_cast<int>(items_.size()) * row_h_px_;
    RECT wa = get_monitor_work_area_for_point(POINT{ anchor_screen_rect.left, anchor_screen_rect.bottom });

    int target_x = anchor_screen_rect.left;
    int target_y = anchor_screen_rect.bottom + ui_scale_dip(2, dpi_);
    if (target_y + total_h > wa.bottom && (anchor_screen_rect.top - total_h - 2 >= wa.top)) {
        target_y = anchor_screen_rect.top - total_h - ui_scale_dip(2, dpi_);
    }
    RECT clamped = clamp_rect_to_work_area(target_x, target_y, width_px_, total_h, wa);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kDropdownClassName,
        L"",
        WS_POPUP | WS_CLIPCHILDREN,
        clamped.left,
        clamped.top,
        clamped.right - clamped.left,
        clamped.bottom - clamped.top,
        owner_hwnd_,
        nullptr,
        inst,
        this
    );
    if (!hwnd_) return;

    apply_adaptive_window_chrome(
        hwnd_,
        tokens_,
        theme_cfg_,
        WindowBackdropKind::TransientAcrylic,
        ui_scale_dip(kWindowOuterRadiusDip, dpi_)
    );

    suppressing_deactivate_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    suppressing_deactivate_ = false;
    open_tick_ = GetTickCount64();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ThemeDropdownPopup::dismiss() {
    a11y_slot_.detach();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
        if (on_close_) {
            auto cb = std::move(on_close_);
            on_close_ = nullptr;
            cb();
        }
    }
    backbuffer_.release();
    font_cache_.release();
    mouse_tracking_ = false;
}

int ThemeDropdownPopup::hit_test_client(POINT pt) const {
    if (pt.x < pad_px_ || pt.x >= width_px_ - pad_px_) return -1;
    int rel_y = pt.y - pad_px_;
    if (rel_y < 0) return -1;
    int idx = rel_y / row_h_px_;
    if (idx < 0 || static_cast<size_t>(idx) >= items_.size()) return -1;
    return idx;
}

void ThemeDropdownPopup::select_index(int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= items_.size()) return;
    int val = items_[static_cast<size_t>(idx)].value;
    auto cb = std::move(on_select_);
    on_select_ = nullptr;
    dismiss();
    if (cb) {
        cb(idx, val);
    }
}

void ThemeDropdownPopup::paint(HDC target_dc) {
    if (!hwnd_ || !target_dc) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem_dc = backbuffer_.begin_paint(target_dc, w, h);
    if (!mem_dc) return;
    font_cache_.ensure(dpi_);

    {
        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        Gdiplus::SolidBrush bg(to_gdip(tokens_.bg_surface));
        g.FillRectangle(&bg, 0, 0, w, h);

        uint32_t border_rgb = lotus_theme_alpha_blend(tokens_.border_strong_rgba, tokens_.bg_surface);
        Gdiplus::Pen border_pen(to_gdip(border_rgb), 1.0f);
        g.DrawRectangle(&border_pen, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);

        const Gdiplus::Font& font_reg = font_cache_.reg();
        const Gdiplus::Font& font_bold = font_cache_.bold();

        Gdiplus::StringFormat fmt;
        fmt.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        const float rx = static_cast<float>(ui_scale_dip(kControlInnerRadiusDip, dpi_));
        const float inner_pad = static_cast<float>(ui_scale_dip(8, dpi_));

        for (size_t i = 0; i < items_.size(); ++i) {
            const auto& it = items_[i];
            const float iy = static_cast<float>(pad_px_ + static_cast<int>(i) * row_h_px_);
            const float ix = static_cast<float>(pad_px_);
            const float iw = static_cast<float>(w - pad_px_ * 2);
            const float ih = static_cast<float>(row_h_px_);
            const bool hov = (static_cast<int>(i) == hovered_idx_);
            const bool foc = (static_cast<int>(i) == focused_idx_);

            Gdiplus::GraphicsPath rpath;
            add_rounded_rect_path(rpath, ix, iy + 1.0f, iw, ih - 2.0f, rx);
            if (hov) {
                Gdiplus::SolidBrush hf(to_gdip(tokens_.bg_hover));
                g.FillPath(&hf, &rpath);
            } else if (it.selected) {
                Gdiplus::SolidBrush sf(to_gdip(tokens_.bg_elevated));
                g.FillPath(&sf, &rpath);
            }
            if (foc) {
                Gdiplus::Pen fp(to_gdip(tokens_.accent_solid), 1.25f);
                g.DrawPath(&fp, &rpath);
            }

            float cur_x = ix + inner_pad;
            if (it.has_icon) {
                const float isz = static_cast<float>(ui_scale_dip(14, dpi_));
                draw_tray_icon(g, cur_x, iy + (ih - isz) * 0.5f, isz, it.icon_spec);
                cur_x += isz + static_cast<float>(ui_scale_dip(7, dpi_));
            }

            float right_lim = ix + iw - inner_pad;
            if (it.selected) {
                const float csz = static_cast<float>(ui_scale_dip(11, dpi_));
                draw_checkmark_icon(g, right_lim - csz * 0.5f, iy + ih * 0.5f, csz, tokens_.accent_text, 1.6f);
                right_lim -= csz + 4.0f;
            }

            Gdiplus::SolidBrush tb(to_gdip(tokens_.text_primary));
            Gdiplus::RectF trc(cur_x, iy, std::max(10.0f, right_lim - cur_x), ih);
            g.DrawString(it.label.c_str(), -1, it.selected ? &font_bold : &font_reg, trc, &fmt, &tb);
        }
    }

    backbuffer_.blit(target_dc, w, h);
}

LRESULT CALLBACK ThemeDropdownPopup::window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ThemeDropdownPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<ThemeDropdownPopup*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) ctx->hwnd_ = hwnd;
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle_message(msg, wParam, lParam);
}

LRESULT ThemeDropdownPopup::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETOBJECT:
            return a11y_slot_.handle_wm_getobject(hwnd_, wParam, lParam, [this]() {
                AccessibleWindowHost host;
                host.window_name = L"Options";
                for (size_t i = 0; i < items_.size(); ++i) {
                    const auto& it = items_[i];
                    AccessibleItemInfo ai;
                    int iy = pad_px_ + static_cast<int>(i) * row_h_px_;
                    ai.client_rect = RECT{ pad_px_, iy, width_px_ - pad_px_, iy + row_h_px_ };
                    ai.name = it.label;
                    ai.role = ROLE_SYSTEM_LISTITEM;
                    if (it.selected) ai.state |= STATE_SYSTEM_SELECTED;
                    if (static_cast<int>(i) == focused_idx_) {
                        ai.state |= STATE_SYSTEM_FOCUSED;
                        host.focused_child_index = static_cast<int>(host.items.size());
                    }
                    host.items.push_back(std::move(ai));
                }
                host.on_do_default_action = [this](int child_idx) {
                    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) return;
                    if (child_idx >= 0 && static_cast<size_t>(child_idx) < items_.size()) {
                        select_index(child_idx);
                    }
                };
                return host;
            });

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
            int idx = hit_test_client(pt);
            if (idx != hovered_idx_) {
                auto item_rc = [&](int i) -> RECT {
                    if (i < 0 || static_cast<size_t>(i) >= items_.size()) return RECT{};
                    int iy = pad_px_ + i * row_h_px_;
                    return RECT{ pad_px_, iy, width_px_ - pad_px_, iy + row_h_px_ };
                };
                RECT old_r = item_rc(hovered_idx_);
                RECT new_r = item_rc(idx);
                hovered_idx_ = idx;
                invalidate_item_transition(hwnd_, &old_r, &new_r);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hovered_idx_ != -1) {
                int iy = pad_px_ + hovered_idx_ * row_h_px_;
                RECT old_r{ pad_px_, iy, width_px_ - pad_px_, iy + row_h_px_ };
                hovered_idx_ = -1;
                invalidate_item_transition(hwnd_, &old_r, nullptr);
            }
            return 0;

        case WM_LBUTTONUP: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_client(pt);
            if (idx >= 0) {
                select_index(idx);
            } else {
                dismiss();
            }
            return 0;
        }

        case WM_KEYDOWN: {
            int n = static_cast<int>(items_.size());
            if (wParam == VK_ESCAPE) {
                dismiss();
                return 0;
            }
            if (wParam == VK_DOWN && n > 0) {
                focused_idx_ = (focused_idx_ + 1 + n) % n;
                NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, static_cast<LONG>(focused_idx_ + 1));
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_UP && n > 0) {
                focused_idx_ = (focused_idx_ - 1 + n) % n;
                NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, static_cast<LONG>(focused_idx_ + 1));
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if ((wParam == VK_RETURN || wParam == VK_SPACE) && focused_idx_ >= 0) {
                select_index(focused_idx_);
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
                if (GetTickCount64() - open_tick_ > 60) {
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
                lotus_theme_resolve_from_config(&theme_cfg_, false, &tokens_);
                apply_adaptive_window_chrome(
                    hwnd_,
                    tokens_,
                    theme_cfg_,
                    WindowBackdropKind::TransientAcrylic,
                    ui_scale_dip(kWindowOuterRadiusDip, dpi_)
                );
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            break;

        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wParam);
            if (new_dpi < 96) new_dpi = 96;
            UINT old_dpi = (dpi_ >= 96) ? dpi_ : 96;
            if (new_dpi != old_dpi) {
                dpi_ = new_dpi;
                width_px_ = std::max(ui_scale_dip(120, dpi_), MulDiv(width_px_, static_cast<int>(new_dpi), static_cast<int>(old_dpi)));
                row_h_px_ = ui_scale_dip(28, dpi_);
                pad_px_ = ui_scale_dip(6, dpi_);
                font_cache_.release();
                const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
                if (suggested) {
                    SetWindowPos(
                        hwnd_, nullptr,
                        suggested->left, suggested->top,
                        suggested->right - suggested->left, suggested->bottom - suggested->top,
                        SWP_NOZORDER | SWP_NOACTIVATE
                    );
                } else {
                    const int total_h = pad_px_ * 2 + static_cast<int>(items_.size()) * row_h_px_;
                    SetWindowPos(hwnd_, nullptr, 0, 0, width_px_, total_h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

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
