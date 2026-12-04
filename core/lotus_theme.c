/*
 * LotusKey - Adaptive Theme & WCAG 2.1 Contrast Token Engine (C99)
 */
#include "lotus_theme.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct LotusHsl {
    double h; /* [0, 360) */
    double s; /* [0, 100] */
    double l; /* [0, 100] */
} LotusHsl;

static uint8_t lotus_clamp_u8(double v) {
    if (v <= 0.0) return 0u;
    if (v >= 255.0) return 255u;
    return (uint8_t)(v + 0.5);
}

static int lotus_hex_val(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

static bool lotus_ascii_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static double lotus_linearize_channel(uint8_t ch) {
    double s = (double)ch / 255.0;
    if (s <= 0.04045) {
        return s / 12.92;
    }
    return pow((s + 0.055) / 1.055, 2.4);
}

double lotus_theme_rel_luminance(uint32_t rgb) {
    double r = lotus_linearize_channel(LOTUS_COLOR_R(rgb));
    double g = lotus_linearize_channel(LOTUS_COLOR_G(rgb));
    double b = lotus_linearize_channel(LOTUS_COLOR_B(rgb));
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double lotus_theme_contrast_ratio(uint32_t rgb1, uint32_t rgb2) {
    double l1 = lotus_theme_rel_luminance(rgb1);
    double l2 = lotus_theme_rel_luminance(rgb2);
    double hi = fmax(l1, l2);
    double lo = fmin(l1, l2);
    return (hi + 0.05) / (lo + 0.05);
}

static LotusHsl lotus_rgb_to_hsl(uint32_t rgb) {
    double r = (double)LOTUS_COLOR_R(rgb) / 255.0;
    double g = (double)LOTUS_COLOR_G(rgb) / 255.0;
    double b = (double)LOTUS_COLOR_B(rgb) / 255.0;

    double mx = fmax(r, fmax(g, b));
    double mn = fmin(r, fmin(g, b));
    double l = (mx + mn) * 0.5;
    double h = 0.0;
    double s = 0.0;

    if (mx != mn) {
        double d = mx - mn;
        s = (l > 0.5) ? (d / (2.0 - mx - mn)) : (d / (mx + mn));
        if (mx == r) {
            h = (g - b) / d + (g < b ? 6.0 : 0.0);
        } else if (mx == g) {
            h = (b - r) / d + 2.0;
        } else {
            h = (r - g) / d + 4.0;
        }
        h /= 6.0;
    }

    LotusHsl out;
    out.h = h * 360.0;
    out.s = s * 100.0;
    out.l = l * 100.0;
    return out;
}

static uint32_t lotus_hsl_to_rgb(double h, double s, double l) {
    double hn = fmod(fmod(h, 360.0) + 360.0, 360.0);
    double sn = fmax(0.0, fmin(100.0, s)) / 100.0;
    double ln = fmax(0.0, fmin(100.0, l)) / 100.0;

    double c = (1.0 - fabs(2.0 * ln - 1.0)) * sn;
    double x = c * (1.0 - fabs(fmod(hn / 60.0, 2.0) - 1.0));
    double m = ln - c * 0.5;

    double r = 0.0, g = 0.0, b = 0.0;
    if (hn < 60.0) {
        r = c; g = x;
    } else if (hn < 120.0) {
        r = x; g = c;
    } else if (hn < 180.0) {
        g = c; b = x;
    } else if (hn < 240.0) {
        g = x; b = c;
    } else if (hn < 300.0) {
        r = x; b = c;
    } else {
        r = c; b = x;
    }

    return LOTUS_RGB(
        lotus_clamp_u8((r + m) * 255.0),
        lotus_clamp_u8((g + m) * 255.0),
        lotus_clamp_u8((b + m) * 255.0)
    );
}

static void lotus_derive_accent_solid(uint32_t base_rgb, uint32_t *out_solid, uint32_t *out_fg) {
    const uint32_t white = 0xFFFFFFu;
    const uint32_t dark_fg = 0x18181Bu;

    double white_ratio = lotus_theme_contrast_ratio(base_rgb, white);
    double dark_ratio = lotus_theme_contrast_ratio(base_rgb, dark_fg);

    if (white_ratio >= LOTUS_THEME_WCAG_AA_MIN) {
        *out_solid = base_rgb;
        *out_fg = white;
        return;
    }
    if (dark_ratio >= LOTUS_THEME_WCAG_AA_MIN && white_ratio < 3.0) {
        *out_solid = base_rgb;
        *out_fg = dark_fg;
        return;
    }

    /* Nudge lightness darker so crisp white label achieves >= 4.5:1 */
    LotusHsl hsl = lotus_rgb_to_hsl(base_rgb);
    double cur_l = hsl.l;
    for (int i = 0; i < 32 && cur_l > 8.0; i++) {
        cur_l = fmax(8.0, cur_l - 3.0);
        uint32_t cand = lotus_hsl_to_rgb(hsl.h, hsl.s, cur_l);
        if (lotus_theme_contrast_ratio(cand, white) >= LOTUS_THEME_WCAG_AA_MIN) {
            *out_solid = cand;
            *out_fg = white;
            return;
        }
    }

    if (dark_ratio >= white_ratio) {
        *out_solid = base_rgb;
        *out_fg = dark_fg;
    } else {
        *out_solid = base_rgb;
        *out_fg = white;
    }
}

static uint32_t lotus_derive_accent_text(uint32_t base_rgb, uint32_t bg_rgb, bool is_dark) {
    if (lotus_theme_contrast_ratio(base_rgb, bg_rgb) >= LOTUS_THEME_ACCENT_TEXT_MIN) {
        return base_rgb;
    }

    LotusHsl hsl = lotus_rgb_to_hsl(base_rgb);
    double step = is_dark ? 3.0 : -3.0;
    double sat_cap = is_dark ? 85.0 : 92.0;
    double adj_s = fmin(hsl.s, sat_cap);
    double cur_l = hsl.l;

    for (int i = 0; i < 34; i++) {
        cur_l = fmax(6.0, fmin(94.0, cur_l + step));
        uint32_t cand = lotus_hsl_to_rgb(hsl.h, adj_s, cur_l);
        if (lotus_theme_contrast_ratio(cand, bg_rgb) >= LOTUS_THEME_ACCENT_TEXT_MIN) {
            return cand;
        }
    }

    return is_dark ? 0xF4F4F5u : 0x18181Bu;
}

void lotus_theme_compute_tokens(
    bool is_dark,
    uint32_t base_accent_rgb,
    bool surface_adaptive,
    LotusThemeTokens *out_tokens
) {
    if (!out_tokens) return;
    (void)surface_adaptive;

    uint32_t base = base_accent_rgb & 0xFFFFFFu;
    /* Anti-Slop true-neutral surfaces: never tint canvas/surface/elevated/input with accent */
    uint32_t bg_window   = is_dark ? 0x0B0B0Du : 0xF5F4F0u;
    uint32_t bg_surface  = is_dark ? 0x121214u : 0xFFFFFFu;
    uint32_t bg_elevated = is_dark ? 0x1A1A1Eu : 0xECEAE4u;
    uint32_t bg_hover    = is_dark ? 0x222227u : 0xE4E1DAu;
    uint32_t bg_input    = is_dark ? 0x141418u : 0xFFFFFFu;

    uint32_t accent_solid = base;
    uint32_t accent_fg = 0xFFFFFFu;
    lotus_derive_accent_solid(base, &accent_solid, &accent_fg);
    uint32_t accent_text = lotus_derive_accent_text(base, bg_surface, is_dark);

    uint8_t br = LOTUS_COLOR_R(base);
    uint8_t bg = LOTUS_COLOR_G(base);
    uint8_t bb = LOTUS_COLOR_B(base);

    out_tokens->bg_window          = bg_window;
    out_tokens->bg_surface         = bg_surface;
    out_tokens->bg_elevated        = bg_elevated;
    out_tokens->bg_input           = bg_input;
    out_tokens->bg_hover           = bg_hover;
    out_tokens->text_primary       = is_dark ? 0xF4F4F5u : 0x18181Bu;
    out_tokens->text_secondary     = is_dark ? 0xA1A1AAu : 0x52525Bu;
    out_tokens->border_rgba        = is_dark ? LOTUS_RGBA(255, 255, 255, 20) : LOTUS_RGBA(24, 24, 27, 23);
    out_tokens->border_strong_rgba = is_dark ? LOTUS_RGBA(255, 255, 255, 36) : LOTUS_RGBA(24, 24, 27, 41);
    out_tokens->switch_off         = is_dark ? 0x2C2C32u : 0xD4D4D8u;
    out_tokens->accent_solid       = accent_solid;
    out_tokens->accent_fg          = accent_fg;
    out_tokens->accent_text        = accent_text;
    out_tokens->accent_subtle_rgba = LOTUS_RGBA(br, bg, bb, is_dark ? 41 : 28);
    out_tokens->accent_border_rgba = LOTUS_RGBA(br, bg, bb, is_dark ? 107 : 89);
    out_tokens->danger             = is_dark ? 0xF87171u : 0xC81E1Eu;
    out_tokens->is_dark            = is_dark;
    out_tokens->base_accent        = base;
}

uint32_t lotus_theme_alpha_blend(uint32_t fg_rgba, uint32_t bg_rgb) {
    double a = (double)LOTUS_COLOR_A(fg_rgba) / 255.0;
    double inv = 1.0 - a;
    uint8_t r = lotus_clamp_u8((double)LOTUS_COLOR_R(fg_rgba) * a + (double)LOTUS_COLOR_R(bg_rgb) * inv);
    uint8_t g = lotus_clamp_u8((double)LOTUS_COLOR_G(fg_rgba) * a + (double)LOTUS_COLOR_G(bg_rgb) * inv);
    uint8_t b = lotus_clamp_u8((double)LOTUS_COLOR_B(fg_rgba) * a + (double)LOTUS_COLOR_B(bg_rgb) * inv);
    return LOTUS_RGB(r, g, b);
}

bool lotus_theme_parse_hex(const char *hex_str, uint32_t *out_rgb) {
    if (!hex_str || !out_rgb) return false;

    const char *p = hex_str;
    while (*p && isspace((unsigned char)*p)) p++;

    if (*p == '#') {
        p++;
    } else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    }

    size_t hex_len = 0;
    while (p[hex_len] && !isspace((unsigned char)p[hex_len])) {
        if (lotus_hex_val(p[hex_len]) < 0) return false;
        hex_len++;
    }
    const char *tail = p + hex_len;
    while (*tail) {
        if (!isspace((unsigned char)*tail)) return false;
        tail++;
    }

    if (hex_len == 3) {
        int r = lotus_hex_val(p[0]);
        int g = lotus_hex_val(p[1]);
        int b = lotus_hex_val(p[2]);
        *out_rgb = LOTUS_RGB((uint32_t)(r * 17), (uint32_t)(g * 17), (uint32_t)(b * 17));
        return true;
    }
    if (hex_len == 6) {
        uint32_t r = (uint32_t)((lotus_hex_val(p[0]) << 4) | lotus_hex_val(p[1]));
        uint32_t g = (uint32_t)((lotus_hex_val(p[2]) << 4) | lotus_hex_val(p[3]));
        uint32_t b = (uint32_t)((lotus_hex_val(p[4]) << 4) | lotus_hex_val(p[5]));
        *out_rgb = LOTUS_RGB(r, g, b);
        return true;
    }
    return false;
}

bool lotus_theme_format_hex(uint32_t rgb, char *out_buf, size_t buf_size) {
    if (!out_buf || buf_size < 8) return false;
    int written = snprintf(
        out_buf, buf_size, "#%02X%02X%02X",
        (unsigned)LOTUS_COLOR_R(rgb),
        (unsigned)LOTUS_COLOR_G(rgb),
        (unsigned)LOTUS_COLOR_B(rgb)
    );
    return written == 7;
}

bool lotus_theme_format_rgba(uint32_t rgba, char *out_buf, size_t buf_size) {
    if (!out_buf || buf_size < 28) return false;
    double alpha = (double)LOTUS_COLOR_A(rgba) / 255.0;
    int written = snprintf(
        out_buf, buf_size, "rgba(%u, %u, %u, %.2f)",
        (unsigned)LOTUS_COLOR_R(rgba),
        (unsigned)LOTUS_COLOR_G(rgba),
        (unsigned)LOTUS_COLOR_B(rgba),
        alpha
    );
    return written > 0 && (size_t)written < buf_size;
}

void lotus_theme_config_defaults(LotusThemeConfig *out_cfg) {
    if (!out_cfg) return;
    out_cfg->theme = LOTUS_THEME_AUTO;
    out_cfg->accent_source = LOTUS_ACCENT_SYSTEM;
    out_cfg->accent_custom_rgb = LOTUS_THEME_BRAND_RGB;
    out_cfg->surface_style = LOTUS_SURFACE_ADAPTIVE;
    out_cfg->tint_badge_icon = false;
}

static size_t lotus_trim_copy(const char *src, size_t len, char *dst, size_t dst_cap) {
    if (!src || !dst || dst_cap == 0) return 0;
    size_t start = 0;
    while (start < len && isspace((unsigned char)src[start])) start++;
    while (len > start && isspace((unsigned char)src[len - 1])) len--;
    if (len - start >= 2) {
        char first = src[start], last = src[len - 1];
        if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
            start++;
            len--;
        }
    }
    size_t out_len = len - start;
    if (out_len >= dst_cap) out_len = dst_cap - 1;
    memcpy(dst, src + start, out_len);
    dst[out_len] = '\0';
    return out_len;
}

static bool lotus_apply_theme_kv(const char *key, const char *val, LotusThemeConfig *cfg) {
    if (!key || !val || !cfg) return false;

    if (lotus_ascii_ieq(key, "THEME") || lotus_ascii_ieq(key, "theme")) {
        if (lotus_ascii_ieq(val, "dark")) cfg->theme = LOTUS_THEME_DARK;
        else if (lotus_ascii_ieq(val, "light")) cfg->theme = LOTUS_THEME_LIGHT;
        else cfg->theme = LOTUS_THEME_AUTO;
        return true;
    }
    if (lotus_ascii_ieq(key, "ACCENT_SOURCE") || lotus_ascii_ieq(key, "accent_source")) {
        if (lotus_ascii_ieq(val, "lotus")) cfg->accent_source = LOTUS_ACCENT_LOTUS;
        else if (lotus_ascii_ieq(val, "custom")) cfg->accent_source = LOTUS_ACCENT_CUSTOM;
        else cfg->accent_source = LOTUS_ACCENT_SYSTEM;
        return true;
    }
    if (lotus_ascii_ieq(key, "ACCENT_CUSTOM_HEX") || lotus_ascii_ieq(key, "accent_custom_hex")) {
        uint32_t parsed = 0;
        if (lotus_theme_parse_hex(val, &parsed)) {
            cfg->accent_custom_rgb = parsed;
        }
        return true;
    }
    if (lotus_ascii_ieq(key, "SURFACE_STYLE") || lotus_ascii_ieq(key, "surface_style")) {
        if (lotus_ascii_ieq(val, "solid")) cfg->surface_style = LOTUS_SURFACE_SOLID;
        else cfg->surface_style = LOTUS_SURFACE_ADAPTIVE;
        return true;
    }
    if (lotus_ascii_ieq(key, "TINT_BADGE_ICON") || lotus_ascii_ieq(key, "tint_badge_icon")) {
        cfg->tint_badge_icon = lotus_ascii_ieq(val, "true") || strcmp(val, "1") == 0;
        return true;
    }
    return false;
}

bool lotus_theme_config_parse_env_line(const char *line, LotusThemeConfig *cfg) {
    if (!line || !cfg) return false;
    while (*line && isspace((unsigned char)*line)) line++;
    if (*line == '\0' || *line == '#') return false;

    const char *eq = strchr(line, '=');
    if (!eq) return false;

    char key[64];
    char val[128];
    lotus_trim_copy(line, (size_t)(eq - line), key, sizeof(key));
    lotus_trim_copy(eq + 1, strlen(eq + 1), val, sizeof(val));
    return lotus_apply_theme_kv(key, val, cfg);
}

bool lotus_theme_config_load_env_file(const char *path, LotusThemeConfig *out_cfg) {
    if (!path || !out_cfg) return false;
    FILE *fp = fopen(path, "r");
    if (!fp) return false;

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        lotus_theme_config_parse_env_line(line, out_cfg);
    }
    fclose(fp);
    return true;
}

static const char *lotus_skip_ws(const char *p) {
    while (p && *p && isspace((unsigned char)*p)) p++;
    return p;
}

static const char *lotus_read_json_string(const char *p, char *out, size_t cap) {
    if (!p || *p != '"') return NULL;
    p++;
    size_t idx = 0;
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            p++;
        }
        if (out && idx + 1 < cap) {
            out[idx++] = *p;
        }
        p++;
    }
    if (out && cap > 0) out[idx] = '\0';
    return (*p == '"') ? (p + 1) : NULL;
}

bool lotus_theme_config_load_json_file(const char *path, LotusThemeConfig *out_cfg) {
    if (!path || !out_cfg) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return false;
    }
    long fsize = ftell(fp);
    if (fsize < 0 || fsize > 1024L * 1024L) {
        fclose(fp);
        return false;
    }
    rewind(fp);

    char *buf = (char *)malloc((size_t)fsize + 1u);
    if (!buf) {
        fclose(fp);
        return false;
    }
    size_t nread = fread(buf, 1u, (size_t)fsize, fp);
    fclose(fp);
    buf[nread] = '\0';

    /* Scan top-level JSON object (depth == 1), ignoring nested objects/arrays like special_cases */
    int depth = 0;
    bool expect_key = false;
    const char *p = buf;
    while (*p) {
        p = lotus_skip_ws(p);
        if (!*p) break;

        if (*p == '{') {
            depth++;
            expect_key = (depth == 1);
            p++;
        } else if (*p == '}') {
            if (depth > 0) depth--;
            expect_key = false;
            p++;
        } else if (*p == '[') {
            depth++;
            expect_key = false;
            p++;
        } else if (*p == ']') {
            if (depth > 0) depth--;
            expect_key = false;
            p++;
        } else if (*p == ',') {
            if (depth == 1) expect_key = true;
            p++;
        } else if (*p == '"' && depth == 1 && expect_key) {
            char key[64];
            const char *after_key = lotus_read_json_string(p, key, sizeof(key));
            if (!after_key) break;
            p = lotus_skip_ws(after_key);
            if (*p != ':') continue;
            p = lotus_skip_ws(p + 1);
            expect_key = false;

            if (*p == '"') {
                char val[128];
                const char *after_val = lotus_read_json_string(p, val, sizeof(val));
                if (!after_val) break;
                lotus_apply_theme_kv(key, val, out_cfg);
                p = after_val;
            } else if (*p != '{' && *p != '[') {
                char val[64];
                size_t vi = 0;
                while (*p && *p != ',' && *p != '}' && *p != ']' && !isspace((unsigned char)*p)) {
                    if (vi + 1 < sizeof(val)) val[vi++] = *p;
                    p++;
                }
                val[vi] = '\0';
                lotus_apply_theme_kv(key, val, out_cfg);
            }
        } else if (*p == '"') {
            const char *after = lotus_read_json_string(p, NULL, 0);
            if (!after) break;
            p = after;
        } else {
            p++;
        }
    }

    free(buf);
    return true;
}

void lotus_theme_resolve_from_config(
    const LotusThemeConfig *cfg,
    bool for_system_tray,
    LotusThemeTokens *out_tokens
) {
    if (!out_tokens) return;

    LotusThemeConfig local_cfg;
    if (cfg) {
        local_cfg = *cfg;
    } else {
        lotus_theme_config_defaults(&local_cfg);
    }

    bool is_dark = false;
    uint32_t base_accent = LOTUS_THEME_BRAND_RGB;

#ifdef _WIN32
    LotusWinOsTheme os_info;
    lotus_theme_read_win_os(&os_info);
    bool os_dark = for_system_tray ? os_info.system_dark : os_info.apps_dark;
    uint32_t os_accent = os_info.accent_rgb;
#else
    (void)for_system_tray;
    bool os_dark = false;
    uint32_t os_accent = LOTUS_THEME_BRAND_RGB;
#endif

    if (local_cfg.theme == LOTUS_THEME_DARK) {
        is_dark = true;
    } else if (local_cfg.theme == LOTUS_THEME_LIGHT) {
        is_dark = false;
    } else {
        is_dark = os_dark;
    }

    if (local_cfg.accent_source == LOTUS_ACCENT_LOTUS) {
        base_accent = LOTUS_THEME_BRAND_RGB;
    } else if (local_cfg.accent_source == LOTUS_ACCENT_CUSTOM) {
        base_accent = local_cfg.accent_custom_rgb & 0xFFFFFFu;
    } else {
        base_accent = os_accent;
    }

    bool adaptive = (local_cfg.surface_style != LOTUS_SURFACE_SOLID);
    lotus_theme_compute_tokens(is_dark, base_accent, adaptive, out_tokens);
}

#ifdef _WIN32
static bool lotus_read_hkcu_dword(const wchar_t *subkey, const wchar_t *value_name, DWORD *out_val) {
    if (!subkey || !value_name || !out_val) return false;
    HKEY hkey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_READ, &hkey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    LONG rc = RegQueryValueExW(hkey, value_name, NULL, &type, (LPBYTE)&data, &size);
    RegCloseKey(hkey);
    if (rc == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(DWORD)) {
        *out_val = data;
        return true;
    }
    return false;
}

static bool lotus_wcs_ieq(const wchar_t *a, const wchar_t *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        wchar_t ca = *a;
        wchar_t cb = *b;
        if (ca >= L'A' && ca <= L'Z') ca = (wchar_t)(ca - L'A' + L'a');
        if (cb >= L'A' && cb <= L'Z') cb = (wchar_t)(cb - L'A' + L'a');
        if (ca != cb) return false;
        a++;
        b++;
    }
    return *a == L'\0' && *b == L'\0';
}

bool lotus_theme_read_win_os(LotusWinOsTheme *out_info) {
    if (!out_info) return false;

    static const wchar_t *kDwmSubkey = L"Software\\Microsoft\\Windows\\DWM";
    static const wchar_t *kPersonalizeSubkey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

    DWORD raw_dw = 0;
    out_info->accent_found = lotus_read_hkcu_dword(kDwmSubkey, L"AccentColor", &raw_dw);
    out_info->accent_rgb = out_info->accent_found
        ? lotus_theme_abgr_to_rgb((uint32_t)raw_dw)
        : LOTUS_THEME_BRAND_RGB;

    out_info->apps_theme_found = lotus_read_hkcu_dword(kPersonalizeSubkey, L"AppsUseLightTheme", &raw_dw);
    out_info->apps_dark = out_info->apps_theme_found ? (raw_dw == 0) : false;

    out_info->system_theme_found = lotus_read_hkcu_dword(kPersonalizeSubkey, L"SystemUsesLightTheme", &raw_dw);
    out_info->system_dark = out_info->system_theme_found
        ? (raw_dw == 0)
        : (out_info->apps_theme_found ? out_info->apps_dark : false);

    return out_info->accent_found || out_info->apps_theme_found || out_info->system_theme_found;
}

uint32_t lotus_theme_read_win_accent(void) {
    DWORD raw_dw = 0;
    if (lotus_read_hkcu_dword(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", &raw_dw)) {
        return lotus_theme_abgr_to_rgb((uint32_t)raw_dw);
    }
    return LOTUS_THEME_BRAND_RGB;
}

bool lotus_theme_read_win_apps_dark(bool fallback_dark) {
    DWORD raw_dw = 0;
    if (lotus_read_hkcu_dword(
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            &raw_dw)) {
        return raw_dw == 0;
    }
    return fallback_dark;
}

bool lotus_theme_read_win_system_dark(bool fallback_dark) {
    DWORD raw_dw = 0;
    if (lotus_read_hkcu_dword(
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"SystemUsesLightTheme",
            &raw_dw)) {
        return raw_dw == 0;
    }
    return fallback_dark;
}

bool lotus_theme_is_immersive_color_change(UINT msg, LPARAM lParam) {
    if (msg != WM_SETTINGCHANGE || lParam == 0) {
        return false;
    }
    return lotus_wcs_ieq((const wchar_t *)lParam, L"ImmersiveColorSet");
}
#endif
