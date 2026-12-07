#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "lotus_strings.h"
#include "lotus_theme.h"
#include "tray_flyout.h"
#include "tray_icons.h"
#include "ui_a11y_win.h"
#include "win_config.h"

namespace {

using namespace lotus::win;

int g_pass = 0;
int g_fail = 0;

WinConfig make_default_test_config() {
    WinConfig cfg{};
    lotus_theme_config_defaults(&cfg.theme);
    return cfg;
}

void expect_true(const char* name, bool cond) {
    if (cond) {
        std::printf("  [PASS] %s\n", name);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s (expected true)\n", name);
        ++g_fail;
    }
}

void expect_eq_int(const char* name, int expected, int actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s (%d)\n", name, actual);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected=%d actual=%d\n", name, expected, actual);
        ++g_fail;
    }
}

size_t count_non_zero_alpha(const std::vector<uint32_t>& argb) {
    size_t count = 0;
    for (uint32_t px : argb) {
        if ((px >> 24) > 0) ++count;
    }
    return count;
}

size_t count_transparent_pixels(const std::vector<uint32_t>& argb) {
    size_t count = 0;
    for (uint32_t px : argb) {
        if ((px >> 24) == 0) ++count;
    }
    return count;
}

size_t count_diff_pixels(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    if (a.size() != b.size()) return std::max(a.size(), b.size());
    size_t diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) ++diff;
    }
    return diff;
}

bool contains_emoji_or_surrogate(const std::wstring& s) {
    for (wchar_t ch : s) {
        if (ch >= 0xD800 && ch <= 0xDFFF) return true; // UTF-16 surrogates (emojis)
        if (ch >= 0x2600 && ch <= 0x27BF) return true; // Dingbats/symbols
    }
    return false;
}

bool contains_jargon(const std::wstring& s) {
    static const wchar_t* kBanned[] = {
        L"(NFC)", L"(NFD)", L"(ABC)", L"SEN Flex", L"Macro",
        L"Symbolic", L"Win32", L"TSF", L"IBus", L"Wayland"
    };
    for (const wchar_t* term : kBanned) {
        if (s.find(term) != std::wstring::npos) return true;
    }
    return false;
}

void test_icon_styles_and_dpi_matrix() {
    std::printf("[TEST] GDI+ 5+ Tray Icon Styles x {VI, EN} x {16, 20, 24, 32} x {standard, tinted}\n");

    expect_eq_int("DPI 96 -> 16px", 16, tray_icon_size_for_dpi(96));
    expect_eq_int("DPI 120 -> 20px", 20, tray_icon_size_for_dpi(120));
    expect_eq_int("DPI 144 -> 24px", 24, tray_icon_size_for_dpi(144));
    expect_eq_int("DPI 192 -> 32px", 32, tray_icon_size_for_dpi(192));

    expect_true("parse lotus", parse_tray_icon_style("lotus") == TrayIconStyle::Lotus);
    expect_true("parse badge", parse_tray_icon_style("badge") == TrayIconStyle::Badge);
    expect_true("parse shield", parse_tray_icon_style("shield") == TrayIconStyle::Shield);
    expect_true("parse minimal", parse_tray_icon_style("minimal") == TrayIconStyle::Minimal);
    expect_true("parse symbolic", parse_tray_icon_style("symbolic") == TrayIconStyle::Minimal);
    expect_true("parse monogram", parse_tray_icon_style("monogram") == TrayIconStyle::Monogram);
    expect_true("parse monogram-lk", parse_tray_icon_style("monogram-lk") == TrayIconStyle::Monogram);
    expect_true("parse flag us", parse_tray_icon_style("flag", "us") == TrayIconStyle::FlagUs);
    expect_true("parse flag uk", parse_tray_icon_style("flag", "uk") == TrayIconStyle::FlagUk);
    expect_true("parse flag e", parse_tray_icon_style("flag", "e") == TrayIconStyle::FlagE);
    expect_true("parse flag-e", parse_tray_icon_style("flag-e") == TrayIconStyle::FlagE);
    expect_true("style key monogram", std::string(tray_icon_style_key(TrayIconStyle::Monogram)) == "monogram");
    expect_true("style key flag-e", std::string(tray_icon_style_key(TrayIconStyle::FlagE)) == "flag-e");

    const TrayIconStyle styles[] = {
        TrayIconStyle::Lotus,
        TrayIconStyle::Badge,
        TrayIconStyle::Shield,
        TrayIconStyle::Minimal,
        TrayIconStyle::Monogram,
        TrayIconStyle::FlagUs,
        TrayIconStyle::FlagUk,
        TrayIconStyle::FlagE
    };
    const int sizes[] = { 16, 20, 24, 32 };

    // Warm up 1 icon + pixel extraction before measuring baseline GDI handles
    {
        TrayIconSpec warm;
        warm.style = TrayIconStyle::Lotus;
        warm.size_px = 16;
        HICON hwarm = render_tray_icon(warm);
        if (hwarm) {
            int ww = 0, wh = 0;
            std::vector<uint32_t> wpx;
            extract_hicon_argb_pixels(hwarm, ww, wh, wpx);
            DestroyIcon(hwarm);
        }
        std::vector<uint32_t> wpx2;
        render_tray_icon_pixels(warm, wpx2);
    }

    DWORD gdi_after_pass1 = 0;
    DWORD user_after_pass1 = 0;
    int rendered_count = 0;

    for (int pass = 0; pass < 2; ++pass) {
        const DWORD gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD user_before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

        for (int sz : sizes) {
            std::vector<std::vector<uint32_t>> vi_buffers;
            std::vector<std::vector<uint32_t>> en_flag_buffers;
            for (TrayIconStyle st : styles) {
                for (int tinted = 0; tinted <= 1; ++tinted) {
                    std::vector<uint32_t> vi_px;
                    std::vector<uint32_t> en_px;

                    for (int en_idx = 0; en_idx < 2; ++en_idx) {
                        const bool enabled = (en_idx == 0);
                        TrayIconSpec spec;
                        spec.style = st;
                        spec.enabled = enabled;
                        spec.size_px = sz;
                        spec.is_dark_taskbar = true;
                        spec.tint_badge_icon = (tinted == 1);
                        spec.accent_solid_rgb = 0x0078D4u; // Windows Blue accent
                        spec.accent_fg_rgb = 0xFFFFFFu;
                        spec.accent_text_rgb = 0x38BDF8u;

                        HICON hicon = render_tray_icon(spec);
                        if (!hicon) {
                            std::printf("  [FAIL] render_tray_icon returned null for style=%s sz=%d\n",
                                        tray_icon_style_key(st), sz);
                            ++g_fail;
                            continue;
                        }
                        if (pass == 0) ++rendered_count;

                        int w = 0;
                        int h = 0;
                        std::vector<uint32_t> px;
                        bool ok = extract_hicon_argb_pixels(hicon, w, h, px);
                        DestroyIcon(hicon);

                        if (!ok || w != sz || h != sz || count_non_zero_alpha(px) < 16) {
                            std::printf("  [FAIL] invalid HICON pixels for style=%s sz=%d (w=%d h=%d alpha=%zu)\n",
                                        tray_icon_style_key(st), sz, w, h, count_non_zero_alpha(px));
                            ++g_fail;
                        }

                        if ((st == TrayIconStyle::Minimal ||
                             st == TrayIconStyle::Monogram ||
                             (st == TrayIconStyle::FlagE && !enabled)) &&
                            count_transparent_pixels(px) == 0) {
                            std::printf("  [FAIL] hollow/transparent icon (%s) had zero transparent pixels at sz=%d\n",
                                        tray_icon_style_key(st), sz);
                            ++g_fail;
                        }

                        if (enabled) vi_px = std::move(px);
                        else en_px = std::move(px);
                    }

                    // VI and EN must be visibly distinct for every style x size x tint
                    if (count_diff_pixels(vi_px, en_px) < 10) {
                        std::printf("  [FAIL] VI vs EN pixels not distinct for style=%s sz=%d tinted=%d\n",
                                    tray_icon_style_key(st), sz, tinted);
                        ++g_fail;
                    }

                    if (tinted == 0) {
                        vi_buffers.push_back(vi_px);
                        if (st == TrayIconStyle::FlagUs || st == TrayIconStyle::FlagUk || st == TrayIconStyle::FlagE) {
                            en_flag_buffers.push_back(en_px);
                        }
                    } else {
                        std::vector<uint32_t> std_px;
                        TrayIconSpec std_spec;
                        std_spec.style = st;
                        std_spec.enabled = true;
                        std_spec.size_px = sz;
                        std_spec.is_dark_taskbar = true;
                        std_spec.tint_badge_icon = false;
                        render_tray_icon_pixels(std_spec, std_px);

                        std::vector<uint32_t> tint_px;
                        TrayIconSpec tint_spec = std_spec;
                        tint_spec.tint_badge_icon = true;
                        tint_spec.accent_solid_rgb = 0x0078D4u;
                        tint_spec.accent_fg_rgb = 0xFFFFFFu;
                        tint_spec.accent_text_rgb = 0x38BDF8u;
                        render_tray_icon_pixels(tint_spec, tint_px);

                        if (count_diff_pixels(std_px, tint_px) < 6) {
                            std::printf("  [FAIL] tinted vs standard VI identical for style=%s sz=%d\n",
                                        tray_icon_style_key(st), sz);
                            ++g_fail;
                        }
                    }
                }
            }

            // Verify distinct visual output across distinct style families (Lotus, Badge, Shield, Minimal, Monogram, Flag)
            for (size_t i = 0; i < 6; ++i) {
                for (size_t j = i + 1; j < 6; ++j) {
                    if (count_diff_pixels(vi_buffers[i], vi_buffers[j]) < 12) {
                        std::printf("  [FAIL] style %zu and %zu look identical at sz=%d\n", i, j, sz);
                        ++g_fail;
                    }
                }
            }

            // Verify FlagUs / FlagUk / FlagE share Phim Co Viet Nam ON state and have distinct OFF states
            if (vi_buffers.size() >= 8 && en_flag_buffers.size() == 3) {
                expect_eq_int("FlagUs vs FlagUk share identical VN ON keycap",
                              0, static_cast<int>(count_diff_pixels(vi_buffers[5], vi_buffers[6])));
                expect_eq_int("FlagUs vs FlagE share identical VN ON keycap",
                              0, static_cast<int>(count_diff_pixels(vi_buffers[5], vi_buffers[7])));
                for (size_t i = 0; i < 3; ++i) {
                    for (size_t j = i + 1; j < 3; ++j) {
                        if (count_diff_pixels(en_flag_buffers[i], en_flag_buffers[j]) < 12) {
                            std::printf("  [FAIL] Flag OFF pair %zu and %zu look identical at sz=%d\n", i, j, sz);
                            ++g_fail;
                        }
                    }
                }
            }
        }

        const DWORD gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD user_after = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        if (pass == 0) {
            gdi_after_pass1 = gdi_after;
            user_after_pass1 = user_after;
        } else {
            expect_eq_int("Zero GDI handle leaks across repeat 128-icon pass", static_cast<int>(gdi_before), static_cast<int>(gdi_after));
            expect_eq_int("Zero USER handle leaks across repeat 128-icon pass", static_cast<int>(user_before), static_cast<int>(user_after));
        }
    }
    (void)gdi_after_pass1;
    (void)user_after_pass1;

    expect_eq_int("Rendered full 8x2x4x2 icon matrix", 128, rendered_count);

    // Test TrayIconCache reuse and cleanup
    {
        const DWORD cache_gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        {
            TrayIconCache cache;
            TrayIconSpec s;
            s.style = TrayIconStyle::Lotus;
            s.size_px = 24;
            HICON h1 = cache.get_or_create(s);
            HICON h2 = cache.get_or_create(s);
            expect_true("TrayIconCache returns identical cached HICON", h1 != nullptr && h1 == h2);
            expect_eq_int("TrayIconCache size == 1", 1, static_cast<int>(cache.size()));
        }
        const DWORD cache_gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        expect_eq_int("TrayIconCache destructor frees GDI handles", static_cast<int>(cache_gdi_before), static_cast<int>(cache_gdi_after));
    }
}

void test_flyout_layout_and_dpi_scaling() {
    std::printf("[TEST] 264px 2-Tier Adaptive Flyout Layout, Bilingual Strings & Hit-Testing\n");

    WinConfig cfg = make_default_test_config();
    cfg.ui_lang = "vi";
    cfg.enabled = true;
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.toggle_shortcut = ToggleShortcut::CtrlShift;

    // 1. Check exact 264px width scaling across 100%-200% DPI
    expect_eq_int("Flyout width 96 DPI (100%)", 264, compute_flyout_layout(cfg, TraySubmenu::None, 96).width_px);
    expect_eq_int("Flyout width 120 DPI (125%)", 330, compute_flyout_layout(cfg, TraySubmenu::None, 120).width_px);
    expect_eq_int("Flyout width 144 DPI (150%)", 396, compute_flyout_layout(cfg, TraySubmenu::None, 144).width_px);
    expect_eq_int("Flyout width 192 DPI (200%)", 528, compute_flyout_layout(cfg, TraySubmenu::None, 192).width_px);

    // 2. Check Tier 1 items, horizontal IM radio pills, zero emojis/jargon, hit-testing
    FlyoutLayout base = compute_flyout_layout(cfg, TraySubmenu::None, 96);
    expect_true("Base layout height reasonable (>240 && <420)", base.height_px > 240 && base.height_px < 420);

    bool found_status = false;
    bool found_telex = false;
    bool found_vni = false;
    bool found_both = false;
    bool found_conv = false;
    bool found_settings = false;
    bool found_restart = false;
    bool found_quit = false;
    RECT rc_telex{}, rc_vni{}, rc_both{};

    for (const auto& item : base.items) {
        expect_true("No emoji/surrogate in flyout label", !contains_emoji_or_surrogate(item.label));
        expect_true("No technical jargon in flyout label", !contains_jargon(item.label));
        expect_true("Item rect stays within 264px width", item.rect.left >= 0 && item.rect.right <= base.width_px);

        if (item.id == FlyoutItemId::ToggleEnabled) {
            found_status = true;
            expect_true("Status ON label matches VN_STATUS_ON", item.label == L"Ti\u1ebfng Vi\u1ec7t (\u0110ang b\u1eadt)");
            expect_true("Shortcut badge shows Ctrl+Shift", item.badge == L"Ctrl+Shift");
        } else if (item.id == FlyoutItemId::ImTelex) {
            found_telex = true;
            rc_telex = item.rect;
            expect_true("Telex radio checked", item.checked);
        } else if (item.id == FlyoutItemId::ImVni) {
            found_vni = true;
            rc_vni = item.rect;
        } else if (item.id == FlyoutItemId::ImTelexVni) {
            found_both = true;
            rc_both = item.rect;
        } else if (item.id == FlyoutItemId::ActionConverter) {
            found_conv = true;
        } else if (item.id == FlyoutItemId::ActionSettings) {
            found_settings = true;
        } else if (item.id == FlyoutItemId::ActionRestart) {
            found_restart = true;
        } else if (item.id == FlyoutItemId::ActionQuit) {
            found_quit = true;
            expect_true("Quit row marked as DangerActionRow", item.kind == FlyoutItemKind::DangerActionRow);
        }
    }

    expect_true("Tier 1 has Status, 3 IM pills, Converter, Settings, Restart, Quit",
                found_status && found_telex && found_vni && found_both &&
                found_conv && found_settings && found_restart && found_quit);
    expect_true("IM pills sit on same horizontal row without overlap",
                rc_telex.top == rc_vni.top && rc_vni.top == rc_both.top &&
                rc_telex.right < rc_vni.left && rc_vni.right < rc_both.left);

    // Hit test every interactive item center & miss on separators
    for (size_t i = 0; i < base.items.size(); ++i) {
        const auto& item = base.items[i];
        POINT center{ (item.rect.left + item.rect.right) / 2, (item.rect.top + item.rect.bottom) / 2 };
        int hit = hit_test_flyout(base, center);
        if (item.interactive) {
            expect_eq_int("Hit test interactive item center", static_cast<int>(i), hit);
        } else {
            expect_eq_int("Hit test non-interactive item returns -1", -1, hit);
        }
    }

    // 3. Check Tier 2 submenus (Charset=4, Options=6, IconStyle=5+1) in VI & EN
    FlyoutLayout cs_layout = compute_flyout_layout(cfg, TraySubmenu::Charset, 96);
    int cs_opts = 0;
    for (const auto& item : cs_layout.items) {
        if (item.indent_level == 1 && item.interactive) ++cs_opts;
    }
    expect_eq_int("Charset submenu expands 4 charsets", 4, cs_opts);

    FlyoutLayout opt_layout = compute_flyout_layout(cfg, TraySubmenu::Options, 96);
    int opt_count = 0;
    for (const auto& item : opt_layout.items) {
        if (item.indent_level == 1 && item.interactive) ++opt_count;
    }
    expect_eq_int("Typing options submenu expands 6 options", 6, opt_count);

    FlyoutLayout ic_layout = compute_flyout_layout(cfg, TraySubmenu::IconStyle, 96);
    int ic_radios = 0;
    bool found_tint = false;
    bool found_shield = false;
    for (const auto& item : ic_layout.items) {
        if (item.indent_level == 1 && item.kind == FlyoutItemKind::RadioOption) ++ic_radios;
        if (item.id == FlyoutItemId::OptTintTray) found_tint = true;
        if (item.id == FlyoutItemId::IcShield) found_shield = true;
    }
    expect_eq_int("Icon submenu expands 6 icon options (incl. Shield)", 6, ic_radios);
    expect_true("Icon submenu includes IcShield", found_shield);
    expect_true("Icon submenu includes OptTintTray checkbox", found_tint);

    // Check English OFF label
    cfg.ui_lang = "en";
    cfg.enabled = false;
    FlyoutLayout en_layout = compute_flyout_layout(cfg, TraySubmenu::Options, 96);
    expect_true("EN OFF status label clean", en_layout.items[0].label == L"English (Vietnamese off)");
    for (const auto& item : en_layout.items) {
        expect_true("No jargon in EN flyout labels", !contains_jargon(item.label));
    }
}

void test_anchor_clamping_and_theme_contrast() {
    std::printf("[TEST] Monitor Work-Area Clamping & Theme Token WCAG Contrast\n");

    const RECT work_area{ 0, 0, 1920, 1032 };
    const int w = 264;
    const int h = 340;
    const int gap = 8;

    // Bottom taskbar tray icon
    RECT tray_bottom{ 1820, 1034, 1852, 1078 };
    RECT r_bot = compute_flyout_anchor_rect(POINT{ 1836, 1056 }, &tray_bottom, work_area, w, h, gap);
    expect_true("Bottom taskbar: flyout strictly above taskbar and clamped inside work_area",
                r_bot.bottom <= tray_bottom.top &&
                r_bot.left >= work_area.left && r_bot.right <= work_area.right &&
                r_bot.top >= work_area.top && r_bot.bottom <= work_area.bottom);

    // Top taskbar
    RECT work_top{ 0, 48, 1920, 1080 };
    RECT tray_top{ 1800, 4, 1832, 46 };
    RECT r_top = compute_flyout_anchor_rect(POINT{ 1816, 25 }, &tray_top, work_top, w, h, gap);
    expect_true("Top taskbar: flyout placed below taskbar inside work_area",
                r_top.top >= tray_top.bottom && r_top.bottom <= work_top.bottom && r_top.right <= work_top.right);

    // Right taskbar
    RECT work_right{ 0, 0, 1850, 1080 };
    RECT tray_right{ 1854, 980, 1916, 1012 };
    RECT r_right = compute_flyout_anchor_rect(POINT{ 1885, 996 }, &tray_right, work_right, w, h, gap);
    expect_true("Right taskbar: flyout placed to left of taskbar inside work_area",
                r_right.right <= tray_right.left && r_right.bottom <= work_right.bottom);

    // Left taskbar
    RECT work_left{ 64, 0, 1920, 1080 };
    RECT tray_left{ 4, 980, 60, 1012 };
    RECT r_left = compute_flyout_anchor_rect(POINT{ 32, 996 }, &tray_left, work_left, w, h, gap);
    expect_true("Left taskbar: flyout placed to right of taskbar inside work_area",
                r_left.left >= tray_left.right && r_left.left >= work_left.left);

    // Tiny screen clamping
    RECT tiny_wa{ 0, 0, 240, 220 };
    RECT r_tiny = compute_flyout_anchor_rect(POINT{ 239, 219 }, nullptr, tiny_wa, w, h, gap);
    expect_true("Tiny viewport clamped inside work_area",
                r_tiny.left >= tiny_wa.left && r_tiny.top >= tiny_wa.top &&
                r_tiny.right <= tiny_wa.right && r_tiny.bottom <= tiny_wa.bottom);

    // Theme contrast verification for tray dark + light + bright accent (#FACC15 yellow)
    for (int dark = 0; dark <= 1; ++dark) {
        LotusThemeConfig tcfg{};
        lotus_theme_config_defaults(&tcfg);
        tcfg.theme = dark ? LOTUS_THEME_DARK : LOTUS_THEME_LIGHT;
        tcfg.accent_source = LOTUS_ACCENT_CUSTOM;
        tcfg.accent_custom_rgb = 0xFACC15u; // Challenging bright yellow accent

        LotusThemeTokens tokens{};
        lotus_theme_resolve_from_config(&tcfg, true, &tokens);

        double c_text = lotus_theme_contrast_ratio(tokens.text_primary, tokens.bg_surface);
        double c_accent_btn = lotus_theme_contrast_ratio(tokens.accent_fg, tokens.accent_solid);
        double c_accent_txt = lotus_theme_contrast_ratio(tokens.accent_text, tokens.bg_surface);

        expect_true(dark ? "Dark tray text_primary WCAG AA >= 4.5" : "Light tray text_primary WCAG AA >= 4.5",
                    c_text >= LOTUS_THEME_WCAG_AA_MIN);
        expect_true(dark ? "Dark tray accent_fg/solid WCAG AA >= 4.5" : "Light tray accent_fg/solid WCAG AA >= 4.5",
                    c_accent_btn >= LOTUS_THEME_WCAG_AA_MIN);
        expect_true(dark ? "Dark tray accent_text/surface WCAG AA >= 4.5" : "Light tray accent_text/surface WCAG AA >= 4.5",
                    c_accent_txt >= LOTUS_THEME_WCAG_AA_MIN);
    }
}

void test_tray_controller_interactions_and_live_paint() {
    std::printf("[TEST] TrayController Clicks, TaskbarCreated, Flyout Actions & Live Paint\n");

    WinConfig cfg = make_default_test_config();
    cfg.enabled = true;

    // 1. Pure action state transitions
    TraySubmenu sub = TraySubmenu::None;
    FlyoutActionResult r1 = apply_flyout_item_action(FlyoutItemId::SubCharset, cfg, sub);
    expect_true("Clicking SubCharset opens Charset accordion", r1.submenu_changed && sub == TraySubmenu::Charset);
    FlyoutActionResult r2 = apply_flyout_item_action(FlyoutItemId::CsTcvn3, cfg, sub);
    expect_true("Selecting CsTcvn3 updates charset without dismissing",
                r2.config_changed && !r2.should_dismiss && cfg.charset == LOTUS_CHARSET_TCVN3_CFG);
    FlyoutActionResult r3 = apply_flyout_item_action(FlyoutItemId::OptTintTray, cfg, sub);
    expect_true("Toggling OptTintTray updates theme.tint_badge_icon",
                r3.config_changed && cfg.theme.tint_badge_icon);
    FlyoutActionResult r4 = apply_flyout_item_action(FlyoutItemId::ActionSettings, cfg, sub);
    expect_true("ActionSettings triggers dismiss + action",
                r4.should_dismiss && r4.triggered_action == FlyoutItemId::ActionSettings);

    // 2. Live hidden window + TrayController (without installing a real shell tray icon)
    const wchar_t* cls = L"LotusKeyTestTrayHost_v1";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);

    HWND host = CreateWindowExW(0, cls, L"TestHost", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    expect_true("Test host HWND created", host != nullptr);

    int toggle_count = 0;
    int config_change_count = 0;
    int settings_count = 0;
    bool last_enabled = true;

    TrayCallbacks cbs;
    cbs.on_toggle_enabled = [&](bool en) {
        ++toggle_count;
        last_enabled = en;
    };
    cbs.on_config_changed = [&](const WinConfig&) {
        ++config_change_count;
    };
    cbs.on_open_settings = [&]() {
        ++settings_count;
    };

    {
        TrayController tray;
        expect_true("TrayController::initialize succeeds",
                    tray.initialize(wc.hInstance, host, cfg, cbs, 96, false));
        expect_true("TaskbarCreated message registered (>0)", tray.taskbar_created_msg() != 0);
        expect_true("Initial tray HICON rendered", tray.current_hicon() != nullptr);

        // Single left-click toggles VI <-> EN immediately
        tray.handle_tray_notification(0, WM_LBUTTONUP, false);
        expect_eq_int("Left-click triggered toggle once", 1, toggle_count);
        expect_true("Left-click toggled enabled to false", !last_enabled && !tray.config().enabled);

        // Double-click opens Settings and restores immediate half-click state
        tray.handle_tray_notification(0, WM_LBUTTONDBLCLK, false);
        expect_eq_int("Double-click opened settings once", 1, settings_count);
        expect_true("Double-click reverted prior single-click toggle", tray.config().enabled);

        // Trailing WM_LBUTTONUP from OS double-click sequence must be suppressed
        int prev_toggles = toggle_count;
        tray.handle_tray_notification(0, WM_LBUTTONUP, false);
        expect_eq_int("Trailing LBUTTONUP after DBLCLK suppressed", prev_toggles, toggle_count);

        // TaskbarCreated message handled cleanly
        LRESULT lr = 99;
        bool handled = tray.handle_host_message(tray.taskbar_created_msg(), 0, 0, &lr);
        expect_true("TaskbarCreated handled cleanly", handled && lr == 0);

        // Live Flyout show, paint offscreen, and Esc dismiss
        tray.show_flyout();
        expect_true("Flyout window becomes visible on show_flyout()", tray.flyout_visible());

        HWND fw = tray.flyout().hwnd();
        if (fw) {
            RECT rc{};
            GetWindowRect(fw, &rc);
            const int expected_w = scale_dip(kTrayFlyoutWidthDip, tray.current_dpi());
            expect_eq_int("Live flyout window width == scaled 264dp at active monitor DPI",
                          expected_w, rc.right - rc.left);
            expect_eq_int("Live flyout width matches layout.width_px",
                          tray.flyout().current_layout().width_px, rc.right - rc.left);

            // Force WM_PAINT to exercise full GDI+ rendering path without leaks
            HDC hdc = GetDC(fw);
            if (hdc) {
                SendMessageW(fw, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdc), PRF_CLIENT);
                ReleaseDC(fw, hdc);
            }
            UpdateWindow(fw);

            // Click SubIconStyle via WM_LBUTTONUP to exercise Tier 2 accordion resize & live icon preview paint
            auto click_flyout_item = [&](FlyoutItemId target_id) -> bool {
                const auto& items = tray.flyout().current_layout().items;
                for (const auto& it : items) {
                    if (it.id == target_id) {
                        int cx = (it.rect.left + it.rect.right) / 2;
                        int cy = (it.rect.top + it.rect.bottom) / 2;
                        SendMessageW(fw, WM_MOUSEMOVE, 0, MAKELPARAM(cx, cy));
                        SendMessageW(fw, WM_LBUTTONUP, 0, MAKELPARAM(cx, cy));
                        return true;
                    }
                }
                return false;
            };

            const int base_h = rc.bottom - rc.top;
            expect_true("Click SubIconStyle expands Tier 2", click_flyout_item(FlyoutItemId::SubIconStyle));
            expect_true("Expanded submenu is IconStyle", tray.flyout().expanded_submenu() == TraySubmenu::IconStyle);
            RECT rc_exp{};
            GetWindowRect(fw, &rc_exp);
            expect_true("Expanded flyout height grew cleanly", (rc_exp.bottom - rc_exp.top) > base_h);

            hdc = GetDC(fw);
            if (hdc) {
                SendMessageW(fw, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdc), PRF_CLIENT);
                ReleaseDC(fw, hdc);
            }

            expect_true("Click IcBadge updates icon_style", click_flyout_item(FlyoutItemId::IcBadge));
            expect_true("WinConfig icon_style switched to badge", tray.config().icon_style == "badge");
            expect_true("on_config_changed callback fired", config_change_count > 0);

            expect_true("Click ActionSettings dismisses flyout", click_flyout_item(FlyoutItemId::ActionSettings));
            expect_true("ActionSettings dismissed flyout", !tray.flyout_visible());
            expect_eq_int("ActionSettings invoked on_open_settings", 2, settings_count);

            // Re-open and test keyboard navigation + Esc dismissal
            tray.show_flyout();
            expect_true("Flyout re-opened cleanly", tray.flyout_visible());
            SendMessageW(fw, WM_KEYDOWN, VK_DOWN, 0);
            SendMessageW(fw, WM_KEYDOWN, VK_ESCAPE, 0);
            expect_true("Esc key dismisses flyout cleanly", !tray.flyout_visible());
        }

        tray.shutdown();
    }

    if (host) DestroyWindow(host);
}

void test_brand_monogram_and_ico_resources() {
    std::printf("[TEST] Clean Monogram L·K, Keycap VN Flag Colors & Multi-Resolution lotuskey.ico\n");

    // 1. Verify draw_brand_monogram_lk has NO curved arc above L (top-center void stays transparent)
    {
        const int sz = 48;
        Gdiplus::Bitmap bmp(sz, sz, PixelFormat32bppARGB);
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        draw_brand_monogram_lk(g, 0.0f, 0.0f, static_cast<float>(sz), 0xF4F4F5u, 0x2563EBu, true);

        // At 48px (u = 2.0), the removed top arc would pass near (9.5 * 2, 4.3 * 2) = (19, 8)
        Gdiplus::Color arc_probe;
        bmp.GetPixel(19, 8, &arc_probe);
        expect_eq_int("Monogram L·K has no top curved arc above L (transparent at (19,8))",
                      0, static_cast<int>(arc_probe.GetA()));

        // Straight L stem at (5.5 * 2, 12.0 * 2) = (11, 24) must be opaque stem (#F4F4F5)
        Gdiplus::Color stem_probe;
        bmp.GetPixel(11, 24, &stem_probe);
        expect_true("Monogram L stem opaque light ink at (11,24)",
                    stem_probe.GetA() > 230 && stem_probe.GetR() > 220 && stem_probe.GetB() > 220);

        // Center diamond at (14.8 * 2, 12.0 * 2) = (29, 24) must be opaque accent (#2563EB)
        Gdiplus::Color diamond_probe;
        bmp.GetPixel(29, 24, &diamond_probe);
        expect_true("Monogram diamond opaque accent (#2563EB) at (29,24)",
                    diamond_probe.GetA() > 230 && diamond_probe.GetB() > 200 && diamond_probe.GetR() < 80);
    }

    // 2. Verify Phim Co Viet Nam keycap has exact crimson (#DA251D) + gold star (#FFCD00)
    {
        TrayIconSpec vn;
        vn.style = TrayIconStyle::FlagUs;
        vn.enabled = true;
        vn.size_px = 24;
        vn.tint_badge_icon = false;
        std::vector<uint32_t> px;
        expect_true("render_tray_icon_pixels succeeds for 24px VN Flag", render_tray_icon_pixels(vn, px));
        if (px.size() == 24 * 24) {
            const uint32_t center = px[12 * 24 + 12];
            const uint32_t field = px[5 * 24 + 5];
            expect_true("VN keycap center star is #FFCD00 gold",
                        ((center >> 24) > 240) && (((center >> 16) & 0xFF) > 235) &&
                        (((center >> 8) & 0xFF) > 185) && ((center & 0xFF) < 30));
            expect_true("VN keycap field is #DA251D crimson",
                        ((field >> 24) > 240) && (((field >> 16) & 0xFF) > 195) &&
                        (((field >> 8) & 0xFF) < 55) && ((field & 0xFF) < 50));
        }
    }

    // 3. Verify render_brand_logo_icon across sizes/themes/states without handle leaks
    {
        const int logo_sizes[] = { 16, 20, 24, 32, 48 };
        const DWORD gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD user_before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

        for (int sz : logo_sizes) {
            HICON h_dark_on = render_brand_logo_icon(sz, true, 0x2563EBu, true);
            HICON h_dark_off = render_brand_logo_icon(sz, true, 0x2563EBu, false);
            HICON h_light_on = render_brand_logo_icon(sz, false, 0x1D4ED8u, true);
            expect_true("render_brand_logo_icon non-null", h_dark_on != nullptr && h_dark_off != nullptr && h_light_on != nullptr);

            int w1 = 0, h1 = 0, w2 = 0, h2 = 0, w3 = 0, h3 = 0;
            std::vector<uint32_t> p1, p2, p3;
            bool ok1 = extract_hicon_argb_pixels(h_dark_on, w1, h1, p1);
            bool ok2 = extract_hicon_argb_pixels(h_dark_off, w2, h2, p2);
            bool ok3 = extract_hicon_argb_pixels(h_light_on, w3, h3, p3);

            if (h_dark_on) DestroyIcon(h_dark_on);
            if (h_dark_off) DestroyIcon(h_dark_off);
            if (h_light_on) DestroyIcon(h_light_on);

            expect_true("Brand logo HICON dimensions match requested size",
                        ok1 && ok2 && ok3 && w1 == sz && h1 == sz && w2 == sz && h2 == sz && w3 == sz && h3 == sz);
            expect_true("Brand logo has transparent rounded corners", count_transparent_pixels(p1) > 0);
            expect_true("Brand logo ON vs OFF pixels distinct", count_diff_pixels(p1, p2) >= 10);
            expect_true("Brand logo dark vs light tile distinct", count_diff_pixels(p1, p3) >= 20);
        }

        const DWORD gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        const DWORD user_after = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        expect_eq_int("Zero GDI handle leaks in render_brand_logo_icon", static_cast<int>(gdi_before), static_cast<int>(gdi_after));
        expect_eq_int("Zero USER handle leaks in render_brand_logo_icon", static_cast<int>(user_before), static_cast<int>(user_after));
    }

    // 4. Verify platform/windows/resources/lotuskey.ico container + Win32 LoadImageW/ExtractIconExW
    {
        std::string file_dir = __FILE__;
        for (char& ch : file_dir) {
            if (ch == '\\') ch = '/';
        }
        size_t slash = file_dir.rfind('/');
        std::string tests_dir = (slash != std::string::npos) ? file_dir.substr(0, slash) : ".";
        const std::string candidates[] = {
            tests_dir + "/../resources/lotuskey.ico",
            "platform/windows/resources/lotuskey.ico",
            "../platform/windows/resources/lotuskey.ico",
            "../../platform/windows/resources/lotuskey.ico"
        };

        std::string found_ico;
        std::vector<uint8_t> ico_bytes;
        for (const auto& cand : candidates) {
            FILE* fp = std::fopen(cand.c_str(), "rb");
            if (fp) {
                std::fseek(fp, 0, SEEK_END);
                long sz = std::ftell(fp);
                std::fseek(fp, 0, SEEK_SET);
                if (sz > 22) {
                    ico_bytes.resize(static_cast<size_t>(sz));
                    size_t n = std::fread(ico_bytes.data(), 1, ico_bytes.size(), fp);
                    if (n == ico_bytes.size()) found_ico = cand;
                }
                std::fclose(fp);
                if (!found_ico.empty()) break;
            }
        }

        expect_true("Located platform/windows/resources/lotuskey.ico", !found_ico.empty());
        if (!found_ico.empty() && ico_bytes.size() >= 6) {
            const uint16_t reserved = static_cast<uint16_t>(ico_bytes[0] | (ico_bytes[1] << 8));
            const uint16_t type = static_cast<uint16_t>(ico_bytes[2] | (ico_bytes[3] << 8));
            const uint16_t count = static_cast<uint16_t>(ico_bytes[4] | (ico_bytes[5] << 8));
            expect_eq_int("ICO header reserved == 0", 0, static_cast<int>(reserved));
            expect_eq_int("ICO header type == 1", 1, static_cast<int>(type));
            expect_true("ICO header has >= 4 frames (6 expected)", count >= 4 && count == 6);

            std::set<int> widths;
            bool has_png_256 = false;
            if (ico_bytes.size() >= 6u + static_cast<size_t>(count) * 16u) {
                for (uint16_t i = 0; i < count; ++i) {
                    const size_t off = 6u + static_cast<size_t>(i) * 16u;
                    const int w = (ico_bytes[off] == 0) ? 256 : static_cast<int>(ico_bytes[off]);
                    const uint32_t res_sz =
                        static_cast<uint32_t>(ico_bytes[off + 8]) |
                        (static_cast<uint32_t>(ico_bytes[off + 9]) << 8) |
                        (static_cast<uint32_t>(ico_bytes[off + 10]) << 16) |
                        (static_cast<uint32_t>(ico_bytes[off + 11]) << 24);
                    const uint32_t img_off =
                        static_cast<uint32_t>(ico_bytes[off + 12]) |
                        (static_cast<uint32_t>(ico_bytes[off + 13]) << 8) |
                        (static_cast<uint32_t>(ico_bytes[off + 14]) << 16) |
                        (static_cast<uint32_t>(ico_bytes[off + 15]) << 24);
                    widths.insert(w);
                    if (w == 256 && static_cast<size_t>(img_off) + 4 <= ico_bytes.size() && res_sz > 8) {
                        has_png_256 = (ico_bytes[img_off] == 0x89 && ico_bytes[img_off + 1] == 'P' &&
                                       ico_bytes[img_off + 2] == 'N' && ico_bytes[img_off + 3] == 'G');
                    }
                }
            }
            expect_true("ICO contains 16, 24, 32, 48, 64, 256 frames",
                        widths.count(16) && widths.count(24) && widths.count(32) &&
                        widths.count(48) && widths.count(64) && widths.count(256));
            expect_true("ICO 256x256 frame is valid PNG", has_png_256);

            std::wstring wide_ico(found_ico.begin(), found_ico.end());
            HICON h16 = reinterpret_cast<HICON>(LoadImageW(nullptr, wide_ico.c_str(), IMAGE_ICON, 16, 16, LR_LOADFROMFILE));
            HICON h32 = reinterpret_cast<HICON>(LoadImageW(nullptr, wide_ico.c_str(), IMAGE_ICON, 32, 32, LR_LOADFROMFILE));
            HICON h_ex_lg = nullptr;
            HICON h_ex_sm = nullptr;
            UINT extracted = ExtractIconExW(wide_ico.c_str(), 0, &h_ex_lg, &h_ex_sm, 1);
            expect_true("LoadImageW loads 16px & 32px icons from lotuskey.ico", h16 != nullptr && h32 != nullptr);
            expect_true("ExtractIconExW extracts icon from lotuskey.ico", extracted >= 1 && (h_ex_lg != nullptr || h_ex_sm != nullptr));

            int lw = 0, lh = 0;
            std::vector<uint32_t> lpx;
            bool ok_l = extract_hicon_argb_pixels(h32, lw, lh, lpx);
            expect_true("Extracted 32px pixels from lotuskey.ico valid", ok_l && lw == 32 && lh == 32 && count_non_zero_alpha(lpx) > 100);

            if (h16) DestroyIcon(h16);
            if (h32) DestroyIcon(h32);
            if (h_ex_lg) DestroyIcon(h_ex_lg);
            if (h_ex_sm) DestroyIcon(h_ex_sm);
        }
    }
}

void test_goi_k_tray_polish_and_a11y() {
    std::printf("[TEST] Package K: IcShield, Hidden SubOffPair, DPI HICON Refresh & MSAA IAccessible\n");

    WinConfig cfg = make_default_test_config();
    cfg.icon_style = "flag";
    TraySubmenu sub = TraySubmenu::IconStyle;
    FlyoutActionResult rs = apply_flyout_item_action(FlyoutItemId::IcShield, cfg, sub);
    expect_true("Clicking IcShield sets icon_style == 'shield'", rs.config_changed && cfg.icon_style == "shield");

    FlyoutLayout shield_layout = compute_flyout_layout(cfg, TraySubmenu::OffPair, 96);
    bool has_off_pair = false;
    for (const auto& it : shield_layout.items) {
        if (it.id == FlyoutItemId::SubOffPair) has_off_pair = true;
    }
    expect_true("SubOffPair is hidden when icon_style != 'flag'", !has_off_pair);

    // TrayController::set_dpi regenerates HICON cleanly at new DPI
    const wchar_t* cls = L"LotusKeyTestTrayKHost_v1";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);
    HWND host = CreateWindowExW(0, cls, L"KHost", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    expect_true("KHost HWND created", host != nullptr);

    {
        TrayController tray;
        expect_true("TrayController initializes at 96 DPI", tray.initialize(wc.hInstance, host, cfg, {}, 96, false));
        HICON ic96 = tray.current_hicon();
        tray.set_dpi(144);
        HICON ic144 = tray.current_hicon();
        expect_true("TrayController::set_dpi(144) creates distinct scaled HICON", ic96 != nullptr && ic144 != nullptr && ic144 != ic96);

        // Verify TrayFlyoutWindow exposes MSAA IAccessible via WM_GETOBJECT
        CoInitialize(nullptr);
        TrayFlyoutWindow flyout;
        expect_true("TrayFlyoutWindow::create succeeds for MSAA test", flyout.create(wc.hInstance, host));
        LotusThemeTokens tray_tok{};
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_tok);
        flyout.update_state(cfg, tray_tok);
        LRESULT lr = SendMessageW(flyout.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc = nullptr;
        HRESULT hr = ObjectFromLresult(lr, IID_IAccessible, 0, reinterpret_cast<void**>(&acc));
        expect_true("TrayFlyoutWindow WM_GETOBJECT returns valid IAccessible", SUCCEEDED(hr) && acc != nullptr);
        if (acc) {
            LONG count = 0;
            acc->get_accChildCount(&count);
            expect_true("TrayFlyoutWindow MSAA child count > 0", count > 0);
            BSTR name = nullptr;
            VARIANT self_v{};
            self_v.vt = VT_I4;
            self_v.lVal = CHILDID_SELF;
            if (SUCCEEDED(acc->get_accName(self_v, &name)) && name) {
                expect_true("TrayFlyoutWindow MSAA accName non-empty", SysStringLen(name) > 0);
                SysFreeString(name);
            }
            acc->Release();
        }
        flyout.destroy();
        CoUninitialize();
        tray.shutdown();
    }
    if (host) DestroyWindow(host);
}

void test_mnop_tray_lru_eviction() {
    std::printf("\n--- Packages M/N/O/P TrayIconCache True LRU Eviction ---\n");
    TrayIconCache cache;
    TrayIconSpec s0{};
    s0.style = TrayIconStyle::FlagUs;
    s0.enabled = true;
    s0.size_px = 16;
    HICON h0 = cache.get_or_create(s0);
    expect_true("TrayIconCache creates entry 0", h0 != nullptr);

    for (int i = 1; i < 64; ++i) {
        TrayIconSpec si = s0;
        si.size_px = 16 + i;
        cache.get_or_create(si);
    }
    expect_true("TrayIconCache fills to 64 capacity", cache.size() == 64);

    // Touch entry 0 so its LRU timestamp becomes newest (even though its map key is smallest)
    HICON h0_again = cache.get_or_create(s0);
    expect_true("TrayIconCache re-accessing entry 0 hits same HICON", h0_again == h0);

    // Insert 65th distinct entry -> should evict entry 1 (oldest LRU), NOT entry 0
    TrayIconSpec s64 = s0;
    s64.size_px = 16 + 64;
    HICON h64 = cache.get_or_create(s64);
    expect_true("TrayIconCache inserts 65th entry keeping size == 64", h64 != nullptr && cache.size() == 64);
    expect_true("True LRU preserved recently touched entry 0 HICON", cache.get_or_create(s0) == h0);
}

void enable_pmv2_for_tests() {
    HMODULE u32 = LoadLibraryW(L"user32.dll");
    if (!u32) return;
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<SetDpiCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext"))
    );
    if (fn) {
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
}

} // namespace

int main() {
    enable_pmv2_for_tests();

    GdiplusSession gdiplus_session;
    if (!gdiplus_session.active()) {
        std::printf("FATAL: GdiplusStartup failed!\n");
        return 1;
    }

    test_icon_styles_and_dpi_matrix();
    test_brand_monogram_and_ico_resources();
    test_flyout_layout_and_dpi_scaling();
    test_anchor_clamping_and_theme_contrast();
    test_tray_controller_interactions_and_live_paint();
    test_goi_k_tray_polish_and_a11y();
    test_mnop_tray_lru_eviction();

    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
