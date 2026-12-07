/*
 * LotusKey - Adaptive Theme & WCAG 2.1 Contrast Token Engine (C99)
 *
 * Pure C99 implementation with zero external dependencies (plus guarded Win32
 * Registry / WM_SETTINGCHANGE OS color readers under #ifdef _WIN32).
 *
 * Color Packing Convention:
 *   - Solid RGB colors:  0x00RRGGBB (e.g. 0xD81B60)
 *   - Alpha RGBA colors: 0xAARRGGBB (compatible with GDI+ ARGB; R/G/B share the
 *     same lower 24 bits as solid RGB colors)
 */
#ifndef LOTUS_THEME_H
#define LOTUS_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* LotusKey signature brand accent (#D81B60) */
#define LOTUS_THEME_BRAND_RGB         0xD81B60u
#define LOTUS_THEME_WCAG_AA_MIN       4.5
#define LOTUS_THEME_ACCENT_TEXT_MIN   4.6

/* Pack 8-bit channels into 0x00RRGGBB or 0xAARRGGBB */
#define LOTUS_RGB(r, g, b) \
    ((((uint32_t)(r) & 0xFFu) << 16) | (((uint32_t)(g) & 0xFFu) << 8) | ((uint32_t)(b) & 0xFFu))

#define LOTUS_RGBA(r, g, b, a) \
    ((((uint32_t)(a) & 0xFFu) << 24) | LOTUS_RGB((r), (g), (b)))

#define LOTUS_COLOR_R(c) ((uint8_t)(((uint32_t)(c) >> 16) & 0xFFu))
#define LOTUS_COLOR_G(c) ((uint8_t)(((uint32_t)(c) >> 8) & 0xFFu))
#define LOTUS_COLOR_B(c) ((uint8_t)((uint32_t)(c) & 0xFFu))
#define LOTUS_COLOR_A(c) ((uint8_t)(((uint32_t)(c) >> 24) & 0xFFu))

/* Semantic --lk-* design tokens resolved for a given theme + accent + surface style */
typedef struct LotusThemeTokens {
    uint32_t bg_window;          /* 0x00RRGGBB (--lk-bg-window) */
    uint32_t bg_surface;         /* 0x00RRGGBB (--lk-bg-surface) */
    uint32_t bg_elevated;        /* 0x00RRGGBB (--lk-bg-elevated) */
    uint32_t bg_input;           /* 0x00RRGGBB (--lk-bg-input) */
    uint32_t bg_hover;           /* 0x00RRGGBB (--lk-bg-hover) */
    uint32_t text_primary;       /* 0x00RRGGBB (--lk-text-primary) */
    uint32_t text_secondary;     /* 0x00RRGGBB (--lk-text-secondary) */
    uint32_t border_rgba;        /* 0xAARRGGBB (--lk-border) */
    uint32_t border_strong_rgba; /* 0xAARRGGBB (--lk-border-strong) */
    uint32_t switch_off;         /* 0x00RRGGBB (--lk-switch-off) */
    uint32_t accent_solid;       /* 0x00RRGGBB (--lk-accent-solid) */
    uint32_t accent_fg;          /* 0x00RRGGBB (--lk-accent-fg) */
    uint32_t accent_text;        /* 0x00RRGGBB (--lk-accent-text) */
    uint32_t accent_subtle_rgba; /* 0xAARRGGBB (--lk-accent-subtle) */
    uint32_t accent_border_rgba; /* 0xAARRGGBB (--lk-accent-border) */
    uint32_t danger;             /* 0x00RRGGBB (--lk-danger) */
    bool     is_dark;            /* Effective dark mode flag */
    uint32_t base_accent;        /* 0x00RRGGBB source accent before WCAG adjustments */
} LotusThemeTokens;

typedef enum LotusThemeMode {
    LOTUS_THEME_AUTO  = 0,
    LOTUS_THEME_DARK  = 1,
    LOTUS_THEME_LIGHT = 2
} LotusThemeMode;

typedef enum LotusAccentSource {
    LOTUS_ACCENT_SYSTEM = 0,
    LOTUS_ACCENT_LOTUS  = 1,
    LOTUS_ACCENT_CUSTOM = 2
} LotusAccentSource;

typedef enum LotusSurfaceStyle {
    LOTUS_SURFACE_ADAPTIVE = 0,
    LOTUS_SURFACE_SOLID    = 1
} LotusSurfaceStyle;

/* Lightweight C config view for theme-related fields in config.env / config.json */
typedef struct LotusThemeConfig {
    LotusThemeMode    theme;
    LotusAccentSource accent_source;
    uint32_t          accent_custom_rgb;
    LotusSurfaceStyle surface_style;
    bool              tint_badge_icon;
} LotusThemeConfig;

/* WCAG 2.1 sRGB Relative Luminance and Contrast Ratio */
double lotus_theme_rel_luminance(uint32_t rgb);
double lotus_theme_contrast_ratio(uint32_t rgb1, uint32_t rgb2);

/* Compute all semantic tokens with WCAG AA (>= 4.5:1) accent adaptation */
void lotus_theme_compute_tokens(
    bool is_dark,
    uint32_t base_accent_rgb,
    bool surface_adaptive,
    LotusThemeTokens *out_tokens
);

/* Alpha-blend 0xAARRGGBB foreground over 0x00RRGGBB background (returns 0x00RRGGBB) */
uint32_t lotus_theme_alpha_blend(uint32_t fg_rgba, uint32_t bg_rgb);

/* Hex parsing & formatting helpers (#RGB, #RRGGBB, 0xRRGGBB -> #RRGGBB) */
bool lotus_theme_parse_hex(const char *hex_str, uint32_t *out_rgb);
bool lotus_theme_format_hex(uint32_t rgb, char *out_buf, size_t buf_size);
bool lotus_theme_format_rgba(uint32_t rgba, char *out_buf, size_t buf_size);

/* Lightweight C config reader helpers */
void lotus_theme_config_defaults(LotusThemeConfig *out_cfg);
bool lotus_theme_config_parse_env_line(const char *line, LotusThemeConfig *cfg);
bool lotus_theme_config_load_env_file(const char *path, LotusThemeConfig *out_cfg);
bool lotus_theme_config_load_json_file(const char *path, LotusThemeConfig *out_cfg);

/* Resolve OS theme/accent + user theme config into computed LotusThemeTokens */
void lotus_theme_resolve_from_config(
    const LotusThemeConfig *cfg,
    bool for_system_tray,
    LotusThemeTokens *out_tokens
);

/* Apply OS High Contrast palette with WCAG AA contrast guarantees (>= 4.5:1) */
void lotus_theme_apply_high_contrast_palette(
    uint32_t hc_bg,
    uint32_t hc_fg,
    uint32_t hc_hi,
    uint32_t hc_hi_fg,
    uint32_t hc_btn_bg,
    uint32_t hc_btn_fg,
    uint32_t hc_muted,
    uint32_t hc_border,
    LotusThemeTokens *out_tokens
);

#ifdef _WIN32
typedef struct LotusWinOsTheme {
    uint32_t accent_rgb;         /* 0x00RRGGBB from DWM AccentColor, fallback 0xD81B60 */
    bool     apps_dark;          /* true when AppsUseLightTheme == 0 */
    bool     system_dark;        /* true when SystemUsesLightTheme == 0 */
    bool     accent_found;       /* true if DWM AccentColor read succeeded */
    bool     apps_theme_found;   /* true if AppsUseLightTheme read succeeded */
    bool     system_theme_found; /* true if SystemUsesLightTheme read succeeded */
} LotusWinOsTheme;

static inline COLORREF lotus_theme_to_colorref(uint32_t rgb) {
    return RGB(LOTUS_COLOR_R(rgb), LOTUS_COLOR_G(rgb), LOTUS_COLOR_B(rgb));
}

static inline uint32_t lotus_theme_abgr_to_rgb(uint32_t abgr) {
    return LOTUS_RGB(abgr & 0xFFu, (abgr >> 8) & 0xFFu, (abgr >> 16) & 0xFFu);
}

bool     lotus_theme_read_win_os(LotusWinOsTheme *out_info);
uint32_t lotus_theme_read_win_accent(void);
bool     lotus_theme_read_win_apps_dark(bool fallback_dark);
bool     lotus_theme_read_win_system_dark(bool fallback_dark);
bool     lotus_theme_is_immersive_color_change(UINT msg, LPARAM lParam);
void     lotus_theme_invalidate_win_os_cache(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* LOTUS_THEME_H */
