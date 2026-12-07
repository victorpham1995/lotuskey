/*
 * LotusKey - Theme Token & WCAG 2.1 AA Contrast Test Suite
 *
 * Compile & run on Windows (MinGW-w64):
 *   gcc -std=c99 -O2 -Wall -Wextra -Icore core/lotus_theme.c tests/test_theme_wcag.c -ladvapi32 -lm -o test_theme_wcag.exe
 *   ./test_theme_wcag.exe
 *
 * Compile & run on Linux:
 *   gcc -std=c99 -O2 -Wall -Wextra -Icore core/lotus_theme.c tests/test_theme_wcag.c -lm -o test_theme_wcag
 *   ./test_theme_wcag
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lotus_theme.h"

static int g_pass = 0;
static int g_fail = 0;

static void check_true(bool cond, const char *label) {
    if (cond) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(stderr, "FAIL: %s\n", label);
    }
}

static void check_contrast_ge(uint32_t fg, uint32_t bg, double min_ratio, const char *ctx) {
    double r = lotus_theme_contrast_ratio(fg, bg);
    if (r + 1e-6 >= min_ratio) {
        g_pass++;
    } else {
        g_fail++;
        fprintf(
            stderr,
            "FAIL [%s]: contrast(#%06X, #%06X) = %.3f < %.2f\n",
            ctx,
            (unsigned)(fg & 0xFFFFFFu),
            (unsigned)(bg & 0xFFFFFFu),
            r,
            min_ratio
        );
    }
}

static void test_wcag_extreme_accents(void) {
    static const struct {
        const char *name;
        uint32_t rgb;
    } kAccents[] = {
        { "Win11 Blue",    0x0078D4u },
        { "GNOME Blue",    0x3584E4u },
        { "Ubuntu Orange", 0xE95420u },
        { "KDE Violet",    0x7C3AEDu },
        { "Teal",          0x0D9488u },
        { "Amber Gold",    0xD97706u },
        { "Bright Yellow", 0xFACC15u },
        { "Dark Navy",     0x0F172Au },
        { "Lotus Brand",   0xD81B60u },
        { "Pure White",    0xFFFFFFu },
        { "Pure Black",    0x000000u },
        { "Neon Green",    0x00FF00u },
    };

    const size_t n_accents = sizeof(kAccents) / sizeof(kAccents[0]);
    for (size_t i = 0; i < n_accents; i++) {
        for (int dark = 0; dark <= 1; dark++) {
            for (int adaptive = 0; adaptive <= 1; adaptive++) {
                LotusThemeTokens tok;
                char ctx[128];

                lotus_theme_compute_tokens(dark != 0, kAccents[i].rgb, adaptive != 0, &tok);
                snprintf(
                    ctx, sizeof(ctx), "%s (dark=%d adaptive=%d)",
                    kAccents[i].name, dark, adaptive
                );

                check_true(tok.is_dark == (dark != 0), ctx);
                check_true(tok.base_accent == (kAccents[i].rgb & 0xFFFFFFu), ctx);

                /* Mandatory WCAG AA >= 4.5:1 checks */
                check_contrast_ge(tok.text_primary, tok.bg_surface, 4.5, ctx);
                check_contrast_ge(tok.text_secondary, tok.bg_surface, 4.5, ctx);
                check_contrast_ge(tok.accent_text, tok.bg_surface, 4.5, ctx);
                check_contrast_ge(tok.accent_fg, tok.accent_solid, 4.5, ctx);

                /* Additional surface & semantic checks */
                check_contrast_ge(tok.text_primary, tok.bg_window, 4.5, ctx);
                check_contrast_ge(tok.text_primary, tok.bg_input, 4.5, ctx);
                check_contrast_ge(tok.text_secondary, tok.bg_elevated, 4.5, ctx);
                check_contrast_ge(tok.danger, tok.bg_surface, 4.5, ctx);
                check_contrast_ge(tok.danger, tok.bg_window, 4.5, ctx);
            }
        }
    }
}

static void test_luminance_and_hex_helpers(void) {
    /* Exact WCAG reference anchors: black=0.0, white=1.0, ratio(black, white)=21.0 */
    check_true(fabs(lotus_theme_rel_luminance(0x000000u) - 0.0) < 1e-9, "black luminance == 0");
    check_true(fabs(lotus_theme_rel_luminance(0xFFFFFFu) - 1.0) < 1e-9, "white luminance == 1");
    check_true(fabs(lotus_theme_contrast_ratio(0x000000u, 0xFFFFFFu) - 21.0) < 1e-6, "black/white == 21");

    uint32_t parsed = 0;
    check_true(lotus_theme_parse_hex("#D81B60", &parsed) && parsed == 0xD81B60u, "parse #D81B60");
    check_true(lotus_theme_parse_hex("  #abc ", &parsed) && parsed == 0xAABBCCu, "parse #abc");
    check_true(lotus_theme_parse_hex("0x0078d4", &parsed) && parsed == 0x0078D4u, "parse 0x0078d4");
    check_true(!lotus_theme_parse_hex(NULL, &parsed), "reject NULL hex");
    check_true(!lotus_theme_parse_hex("#12", &parsed), "reject short hex");
    check_true(!lotus_theme_parse_hex("#12345", &parsed), "reject 5-digit hex");
    check_true(!lotus_theme_parse_hex("#GGGGGG", &parsed), "reject non-hex");

    char buf[32];
    check_true(lotus_theme_format_hex(0x0078D4u, buf, sizeof(buf)) && strcmp(buf, "#0078D4") == 0, "format #0078D4");
    check_true(!lotus_theme_format_hex(0x0078D4u, buf, 4), "format small buffer rejected");
    check_true(
        lotus_theme_format_rgba(LOTUS_RGBA(216, 27, 96, 41), buf, sizeof(buf))
            && strncmp(buf, "rgba(216, 27, 96,", 17) == 0,
        "format rgba"
    );
}

static void test_config_reader_helpers(void) {
    LotusThemeConfig cfg;
    lotus_theme_config_defaults(&cfg);
    check_true(cfg.theme == LOTUS_THEME_AUTO, "default theme auto");
    check_true(cfg.accent_source == LOTUS_ACCENT_SYSTEM, "default accent system");
    check_true(cfg.accent_custom_rgb == 0xD81B60u, "default custom hex #D81B60");
    check_true(cfg.surface_style == LOTUS_SURFACE_ADAPTIVE, "default surface adaptive");
    check_true(!cfg.tint_badge_icon, "default tint_badge_icon false");

    check_true(lotus_theme_config_parse_env_line("THEME=\"dark\"", &cfg), "parse THEME=dark");
    check_true(lotus_theme_config_parse_env_line("ACCENT_SOURCE=\"custom\"", &cfg), "parse ACCENT_SOURCE=custom");
    check_true(lotus_theme_config_parse_env_line("ACCENT_CUSTOM_HEX=\"#7c3aed\"", &cfg), "parse ACCENT_CUSTOM_HEX");
    check_true(lotus_theme_config_parse_env_line("SURFACE_STYLE=\"solid\"", &cfg), "parse SURFACE_STYLE=solid");
    check_true(lotus_theme_config_parse_env_line("TINT_BADGE_ICON=\"true\"", &cfg), "parse TINT_BADGE_ICON=true");

    check_true(cfg.theme == LOTUS_THEME_DARK, "cfg theme dark");
    check_true(cfg.accent_source == LOTUS_ACCENT_CUSTOM, "cfg accent custom");
    check_true(cfg.accent_custom_rgb == 0x7C3AEDu, "cfg custom rgb 0x7C3AED");
    check_true(cfg.surface_style == LOTUS_SURFACE_SOLID, "cfg surface solid");
    check_true(cfg.tint_badge_icon, "cfg tint_badge_icon true");

    LotusThemeTokens resolved;
    lotus_theme_resolve_from_config(&cfg, false, &resolved);
    check_true(resolved.is_dark, "resolved dark");
    check_true(resolved.base_accent == 0x7C3AEDu, "resolved base accent 0x7C3AED");
    check_true(resolved.bg_surface == 0x121214u, "solid dark bg_surface");
    check_contrast_ge(resolved.accent_text, resolved.bg_surface, 4.5, "resolved config contrast");

    /* Write temporary config.json including nested special_cases and verify top-level load */
    const char *tmp_json = "test_tmp_lotus_theme.json";
    FILE *fp = fopen(tmp_json, "w");
    check_true(fp != NULL, "create temp json");
    if (fp) {
        fprintf(
            fp,
            "{\n"
            "  \"special_cases\": {\"Code.exe\": {\"theme\": \"light\"}},\n"
            "  \"theme\": \"light\",\n"
            "  \"accent_source\": \"lotus\",\n"
            "  \"accent_custom_hex\": \"#0078D4\",\n"
            "  \"surface_style\": \"adaptive\",\n"
            "  \"tint_badge_icon\": true\n"
            "}\n"
        );
        fclose(fp);

        LotusThemeConfig jcfg;
        lotus_theme_config_defaults(&jcfg);
        check_true(lotus_theme_config_load_json_file(tmp_json, &jcfg), "load json file");
        check_true(jcfg.theme == LOTUS_THEME_LIGHT, "json theme light");
        check_true(jcfg.accent_source == LOTUS_ACCENT_LOTUS, "json accent lotus");
        check_true(jcfg.accent_custom_rgb == 0x0078D4u, "json accent custom hex");
        check_true(jcfg.surface_style == LOTUS_SURFACE_ADAPTIVE, "json surface adaptive");
        check_true(jcfg.tint_badge_icon, "json tint_badge_icon true");
        remove(tmp_json);
    }
}

#ifdef _WIN32
static void test_windows_os_reader_smoke(void) {
    check_true(lotus_theme_abgr_to_rgb(0xFFD47800u) == 0x0078D4u, "ABGR 0xFFD47800 -> #0078D4");
    check_true(lotus_theme_abgr_to_rgb(0xFF601BD8u) == 0xD81B60u, "ABGR 0xFF601BD8 -> #D81B60");

    LotusWinOsTheme os_info;
    memset(&os_info, 0, sizeof(os_info));
    (void)lotus_theme_read_win_os(&os_info);

    check_true(os_info.accent_rgb <= 0xFFFFFFu, "Windows accent RGB within 24-bit bounds");
    uint32_t single_accent = lotus_theme_read_win_accent();
    check_true(single_accent == os_info.accent_rgb, "read_win_accent matches read_win_os");

    LotusThemeTokens win_tok, tray_tok;
    lotus_theme_compute_tokens(os_info.apps_dark, os_info.accent_rgb, true, &win_tok);
    lotus_theme_compute_tokens(os_info.system_dark, os_info.accent_rgb, true, &tray_tok);
    check_contrast_ge(win_tok.accent_text, win_tok.bg_surface, 4.5, "Win OS apps theme contrast");
    check_contrast_ge(tray_tok.accent_fg, tray_tok.accent_solid, 4.5, "Win OS tray button contrast");

    /* WM_SETTINGCHANGE ImmersiveColorSet helper checks */
    check_true(
        lotus_theme_is_immersive_color_change(WM_SETTINGCHANGE, (LPARAM)L"ImmersiveColorSet"),
        "WM_SETTINGCHANGE ImmersiveColorSet exact"
    );
    check_true(
        lotus_theme_is_immersive_color_change(WM_SETTINGCHANGE, (LPARAM)L"immersivecolorset"),
        "WM_SETTINGCHANGE ImmersiveColorSet case-insensitive"
    );
    check_true(
        !lotus_theme_is_immersive_color_change(WM_SETTINGCHANGE, (LPARAM)L"Environment"),
        "WM_SETTINGCHANGE Environment ignored"
    );
    check_true(
        !lotus_theme_is_immersive_color_change(WM_SETTINGCHANGE, (LPARAM)0),
        "WM_SETTINGCHANGE NULL lParam ignored"
    );
    check_true(
        !lotus_theme_is_immersive_color_change(WM_NULL, (LPARAM)L"ImmersiveColorSet"),
        "non-WM_SETTINGCHANGE ignored"
    );

    char hex_out[16];
    lotus_theme_format_hex(os_info.accent_rgb, hex_out, sizeof(hex_out));
    printf(
        "Windows OS reader smoke: accent=%s (found=%d) apps_dark=%d system_dark=%d\n",
        hex_out, (int)os_info.accent_found, (int)os_info.apps_dark, (int)os_info.system_dark
    );
}
#endif

static void test_anti_slop_neutral_surfaces(void) {
    static const uint32_t kWashAccents[] = { 0x0078D4u, 0xD81B60u, 0x00FF00u };
    for (size_t i = 0; i < sizeof(kWashAccents) / sizeof(kWashAccents[0]); i++) {
        for (int adaptive = 0; adaptive <= 1; adaptive++) {
            LotusThemeTokens dk, lt;
            lotus_theme_compute_tokens(true, kWashAccents[i], adaptive != 0, &dk);
            check_true(dk.bg_window == 0x0B0B0Du, "dark bg_window == #0B0B0D (no tint wash)");
            check_true(dk.bg_surface == 0x121214u, "dark bg_surface == #121214 (no tint wash)");
            check_true(dk.bg_elevated == 0x1A1A1Eu, "dark bg_elevated == #1A1A1E (no tint wash)");
            check_true(dk.bg_hover == 0x222227u, "dark bg_hover == #222227");
            check_true(dk.bg_input == 0x141418u, "dark bg_input == #141418 (no tint wash)");
            check_true(dk.text_primary == 0xF4F4F5u, "dark text_primary == #F4F4F5");
            check_true(dk.text_secondary == 0xA1A1AAu, "dark text_secondary == #A1A1AA");
            check_true(dk.switch_off == 0x2C2C32u, "dark switch_off == #2C2C32");
            check_true(dk.border_rgba == LOTUS_RGBA(255, 255, 255, 20), "dark border rgba(255,255,255,0.08)");
            check_true(dk.border_strong_rgba == LOTUS_RGBA(255, 255, 255, 36), "dark border_strong rgba(255,255,255,0.14)");

            lotus_theme_compute_tokens(false, kWashAccents[i], adaptive != 0, &lt);
            check_true(lt.bg_window == 0xF5F4F0u, "light bg_window == #F5F4F0 (no tint wash)");
            check_true(lt.bg_surface == 0xFFFFFFu, "light bg_surface == #FFFFFF (no tint wash)");
            check_true(lt.bg_elevated == 0xECEAE4u, "light bg_elevated == #ECEAE4 (no tint wash)");
            check_true(lt.bg_hover == 0xE4E1DAu, "light bg_hover == #E4E1DA");
            check_true(lt.bg_input == 0xFFFFFFu, "light bg_input == #FFFFFF (no tint wash)");
            check_true(lt.text_primary == 0x18181Bu, "light text_primary == #18181B");
            check_true(lt.text_secondary == 0x52525Bu, "light text_secondary == #52525B");
            check_true(lt.switch_off == 0xD4D4D8u, "light switch_off == #D4D4D8");
            check_true(lt.border_rgba == LOTUS_RGBA(24, 24, 27, 23), "light border rgba(24,24,27,0.09)");
            check_true(lt.border_strong_rgba == LOTUS_RGBA(24, 24, 27, 41), "light border_strong rgba(24,24,27,0.16)");
        }
    }
}

static void test_goi_f_rgba_and_accent_tokens(void) {
    char rgba_buf[48];
    check_true(
        lotus_theme_format_rgba(LOTUS_RGBA(216, 27, 96, 255), rgba_buf, sizeof(rgba_buf)) &&
            strcmp(rgba_buf, "rgba(216, 27, 96, 1.00)") == 0,
        "format_rgba dot decimal exact"
    );

    LotusThemeTokens tok;
    lotus_theme_compute_tokens(true, 0x001122u, true, &tok);
    uint8_t ar = LOTUS_COLOR_R(tok.accent_solid);
    uint8_t ag = LOTUS_COLOR_G(tok.accent_solid);
    uint8_t ab = LOTUS_COLOR_B(tok.accent_solid);
    check_true(
        LOTUS_COLOR_R(tok.accent_subtle_rgba) == ar &&
            LOTUS_COLOR_G(tok.accent_subtle_rgba) == ag &&
            LOTUS_COLOR_B(tok.accent_subtle_rgba) == ab,
        "accent_subtle_rgba RGB derived from adapted accent_solid"
    );
    check_true(
        LOTUS_COLOR_R(tok.accent_border_rgba) == ar &&
            LOTUS_COLOR_G(tok.accent_border_rgba) == ag &&
            LOTUS_COLOR_B(tok.accent_border_rgba) == ab,
        "accent_border_rgba RGB derived from adapted accent_solid"
    );
}

static void test_package_i_theme_hc_and_bom(void) {
    /* 1. Alpha blend check */
    uint32_t blended = lotus_theme_alpha_blend(LOTUS_RGBA(255, 255, 255, 255), 0x000000u);
    check_true(blended == 0xFFFFFFu, "alpha_blend opaque white over black == #FFFFFF");
    uint32_t transparent = lotus_theme_alpha_blend(LOTUS_RGBA(255, 0, 0, 0), 0x123456u);
    check_true(transparent == 0x123456u, "alpha_blend 0 alpha returns background");

    /* 2. High Contrast Black & White WCAG AA compliance */
    LotusThemeTokens hc_black;
    lotus_theme_compute_tokens(false, 0x0078D4u, false, &hc_black);
    lotus_theme_apply_high_contrast_palette(
        0x000000u, /* WINDOW */
        0xFFFFFFu, /* WINDOWTEXT */
        0x1AEBFFu, /* HIGHLIGHT (cyan on Win11 HC Black) */
        0x000000u, /* HIGHLIGHTTEXT */
        0x000000u, /* BTNFACE */
        0xFFFFFFu, /* BTNTEXT */
        0x3FF23Fu, /* GRAYTEXT */
        0xFFFFFFu, /* WINDOWFRAME */
        &hc_black
    );
    check_true(lotus_theme_contrast_ratio(hc_black.text_primary, hc_black.bg_hover) >= 4.5,
               "HC Black text_primary on bg_hover meets WCAG AA (>= 4.5:1)");
    check_true(lotus_theme_contrast_ratio(hc_black.danger, hc_black.bg_surface) >= 4.5,
               "HC Black danger on bg_surface meets WCAG AA (>= 4.5:1)");

    LotusThemeTokens hc_white;
    lotus_theme_compute_tokens(true, 0xD81B60u, false, &hc_white);
    lotus_theme_apply_high_contrast_palette(
        0xFFFFFFu, 0x000000u, 0x37006Eu, 0xFFFFFFu,
        0xF0F0F0u, 0x000000u, 0x600000u, 0x000000u,
        &hc_white
    );
    check_true(lotus_theme_contrast_ratio(hc_white.text_primary, hc_white.bg_hover) >= 4.5,
               "HC White text_primary on bg_hover meets WCAG AA (>= 4.5:1)");
    check_true(lotus_theme_contrast_ratio(hc_white.danger, hc_white.bg_surface) >= 4.5,
               "HC White danger on bg_surface meets WCAG AA (>= 4.5:1)");

    /* 3. UTF-8 BOM + >511 byte overlong line env loader */
    const char *env_path = "test_tmp_theme_bom.env";
    FILE *fp = fopen(env_path, "wb");
    check_true(fp != NULL, "create temp theme env file");
    if (fp) {
        fprintf(fp, "\xef\xbb\xbfTHEME=\"dark\"\nEXCLUDED_APPS=\"");
        for (int i = 0; i < 600; i++) fputc('a', fp);
        fprintf(fp, "=bogus_tail\nSURFACE_STYLE=solid\n");
        fclose(fp);
        LotusThemeConfig cfg;
        lotus_theme_config_defaults(&cfg);
        check_true(lotus_theme_config_load_env_file(env_path, &cfg), "load BOM + overlong env file");
        remove(env_path);
        check_true(cfg.theme == LOTUS_THEME_DARK, "BOM stripped on line 1 so THEME=dark parses");
        check_true(cfg.surface_style == LOTUS_SURFACE_SOLID, "SURFACE_STYLE=solid parses after drained overlong line");
    }

    /* 4. NULL pointer safety + cache invalidation */
    lotus_theme_resolve_from_config(NULL, false, NULL);
    lotus_theme_apply_high_contrast_palette(0, 0, 0, 0, 0, 0, 0, 0, NULL);
#ifdef _WIN32
    lotus_theme_invalidate_win_os_cache();
#endif
    check_true(true, "NULL and OS cache invalidation safety");
}

static void test_mnop_theme_fixes(void) {
    /* 1. kSrgbLinearLut accuracy vs endpoints and reference contrast */
    double c_bw = lotus_theme_contrast_ratio(0xFFFFFFu, 0x000000u);
    check_true(c_bw > 20.999 && c_bw < 21.001, "LUT pure white/black contrast == 21.0");
    double l_mid = lotus_theme_rel_luminance(0x808080u);
    check_true(l_mid > 0.215 && l_mid < 0.2165, "LUT #808080 luminance ~= 0.21586");

    /* 2. .env comment stripping & JSON 'null' accent resilience */
    const char *env_path = "tmp_theme_mnop_test.env";
    FILE *fp = fopen(env_path, "w");
    if (fp) {
        fprintf(fp, "THEME=dark # trailing inline comment\nACCENT_CUSTOM_HEX= #123456\n");
        fclose(fp);
        LotusThemeConfig cfg;
        lotus_theme_config_defaults(&cfg);
        check_true(lotus_theme_config_load_env_file(env_path, &cfg), "load env with unquoted inline comment & spaced hex");
        remove(env_path);
        check_true(cfg.theme == LOTUS_THEME_DARK, "inline # comment stripped cleanly from THEME=dark");
        check_true(cfg.accent_custom_rgb == 0x123456u, "ACCENT_CUSTOM_HEX= #123456 parsed cleanly despite leading space");
    }

    const char *json_path = "tmp_theme_mnop_test.json";
    FILE *jfp = fopen(json_path, "w");
    if (jfp) {
        fprintf(jfp, "{\"theme\": \"light\", \"accent_custom_hex\": null}\n");
        fclose(jfp);
        LotusThemeConfig cfg;
        lotus_theme_config_defaults(&cfg);
        cfg.accent_custom_rgb = 0x112233u;
        check_true(lotus_theme_config_load_json_file(json_path, &cfg), "load JSON with null accent_custom_hex");
        remove(json_path);
        check_true(cfg.theme == LOTUS_THEME_LIGHT, "JSON theme=light parsed");
        check_true(cfg.accent_custom_rgb == 0x112233u, "JSON null does not clobber accent_custom_rgb");
    }
}

int main(void) {
    test_wcag_extreme_accents();
    test_anti_slop_neutral_surfaces();
    test_luminance_and_hex_helpers();
    test_config_reader_helpers();
    test_goi_f_rgba_and_accent_tokens();
    test_package_i_theme_hc_and_bom();
    test_mnop_theme_fixes();
#ifdef _WIN32
    test_windows_os_reader_smoke();
#endif

    printf("Lotus Key theme WCAG tests: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
