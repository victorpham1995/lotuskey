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

static const double kSrgbLinearLut[256] = {
    0,     0.00030352698354883752,     0.00060705396709767503,     0.00091058095064651249,
    0.0012141079341953501,     0.0015176349177441874,     0.001821161901293025,     0.0021246888848418626,
    0.0024282158683907001,     0.0027317428519395373,     0.0030352698354883748,     0.0033465357638991608,
    0.0036765073240474359,     0.0040247170184963066,     0.0043914420374102934,     0.0047769534806937292,
    0.005181516702338386,     0.0056053916242027229,     0.0060488330228570539,     0.0065120907925944752,
    0.0069954101872653869,     0.0074990320432261753,     0.0080231929853849943,     0.0085681256180693069,
    0.0091340587022207872,     0.0097212173202378491,     0.010329823029626936,     0.010960094006488246,
    0.011612245179743885,     0.012286488356915872,     0.012983032342173012,     0.013702083047289686,
    0.014443843596092545,     0.015208514422912709,     0.015996293365509631,     0.016807375752887384,
    0.017641954488384078,     0.018500220128379697,     0.019382360956935723,     0.020288563056652401,
    0.021219010376003555,     0.022173884793387385,     0.02315336617811041,     0.024157632448504756,
    0.02518685962736163,     0.026241221894849898,     0.027320891639074894,     0.028426039504420793,
    0.0295568344378088,     0.030713443732993635,     0.031896033073011532,     0.033104766570885055,
    0.03433980680868217,     0.035601314875020343,     0.036889450401100039,     0.038204371595346502,
    0.039546235276732837,     0.040915196906853191,     0.042311410620809675,     0.043735029256973465,
    0.045186204385675541,     0.046665086336880095,     0.048171824226889419,     0.049706565984127232,
    0.051269458374043238,     0.052860647023180246,     0.054480276442442369,     0.056128490049600091,
    0.057805430191067229,     0.059511238162981199,     0.061246054231617608,     0.063010017653167674,
    0.064803266692905773,     0.066625938643772892,     0.068478169844400166,     0.070360095696595876,
    0.072271850682317479,     0.074213568380149628,     0.076185381481307851,     0.078187421805186327,
    0.080219820314468324,     0.082282707129814794,     0.084376211544148816,     0.086500462036549763,
    0.088655586285772942,     0.090841711183407683,     0.093058962846687451,     0.095307466630964705,
    0.097587347141862457,     0.099898728247113891,     0.10224173308810132,     0.10461648409110419,
    0.10702310297826761,     0.10946171077829933,     0.1119324278369056,     0.11443537382697373,
    0.11697066775851084,     0.11953842798834562,     0.12213877222960187,     0.12477181756095049,
    0.12743768043564743,     0.13013647669036429,     0.13286832155381798,     0.13563332965520566,
    0.13843161503245183,     0.14126329114027164,     0.14412847085805777,     0.14702726649759498,
    0.14995978981060856,     0.15292615199615017,     0.1559264637078274,     0.15896083506088041,
    0.16202937563911099,     0.16513219450166761,     0.16826940018969075,     0.17144110073282259,
    0.17464740365558504,     0.17788841598362912,     0.18116424424986022,     0.184474994500441,
    0.18782077230067787,     0.19120168274079138,     0.1946178304415758,     0.19806931955994886,
    0.20155625379439707,     0.20507873639031693,     0.20863687014525575,     0.21223075741405523,
    0.21586050011389926,     0.21952619972926921,     0.2232279573168085,     0.22696587351009836,
    0.23074004852434915,     0.23455058216100522,     0.238397573812271,     0.24228112246555486,
    0.24620132670783548,     0.25015828472995344,     0.25415209433082675,     0.25818285292159582,
    0.26225065752969623,     0.26635560480286247,     0.27049779101306581,     0.27467731206038465,
    0.2788942634768104,     0.28314874042999211,     0.28744083772691748,     0.29177064981753587,
    0.29613827079832111,     0.3005437944157765,     0.30498731406988627,     0.30946892281750854,
    0.31398871337571754,     0.31854677812509186,     0.32314320911295075,     0.32777809805654218,
    0.33245153634617935,     0.33716361504833037,     0.34191442490866092,     0.3467040563550296,
    0.35153259950043936,     0.35640014414594351,     0.3613067797835095,     0.36625259559883949,
    0.37123768047414912,     0.3762621229909065,     0.38132601143253014,     0.38642943378704903,
    0.39157247774972326,     0.39675523072562685,     0.40197777983219579,     0.4072402119017367,
    0.41254261348390375,     0.41788507084813747,     0.42326766998607168,     0.42869049661390662,
    0.43415363617474895,     0.43965717384091879,     0.44520119451622786,     0.45078578283822346,
    0.45641102318040466,     0.46207699965440707,     0.46778379611215898,     0.47353149614800955,
    0.4793201831008268,     0.48514994005607037,     0.49102084984783562,     0.49693299506087041,
    0.50288645803256871,     0.50888132085493376,     0.51491766537652139,     0.5209955732043543,
    0.52711512570581309,     0.53327640401050524,     0.53947948901210718,     0.5457244613701866,
    0.55201140151200012,     0.55834038963426791,     0.56471150570492923,     0.57112482946487308,
    0.57758044042965062,     0.5840784178911641,     0.59061884091933692,     0.59720178836376336,
    0.60382733885533779,     0.61049557080786476,     0.61720656241965111,     0.62396039167507611,
    0.63075713634614683,     0.63759687399403264,     0.64447968197058214,     0.65140563741982416,
    0.65837481727944847,     0.66538729828227205,     0.67244315695768753,     0.67954246963309384,
    0.6866853124353135,     0.69387176129198991,     0.70110189193297312,     0.70837577989168676,
    0.71569350050648073,     0.72305512892196933,     0.73046074009035367,     0.73791040877273084,
    0.74540420954038744,     0.75294221677607787,     0.76052450467529242,     0.76815114724750699,
    0.7758222183174236,     0.78353779152619352,     0.79129794033263023,     0.79910273801440901,
    0.8069522576692516,     0.81484657221610124,     0.82278575439628354,     0.83076987677465464,
    0.83879901174074001,     0.84687323150985805,     0.85499260812423383,     0.86315721345410235,
    0.87136711919879717,     0.87962239688783173,     0.88792311788196632,     0.89626935337426639,
    0.90466117439114957,     0.9130986517934192,     0.92158185627729461,     0.93011085837542373,
    0.938685728457888,     0.94730653673319987,     0.95597335324928612,     0.96468624789446511,
    0.97344529039841254,     0.98225055033311715,     0.99110209711382979,     1
};

static double lotus_linearize_channel(uint8_t ch) {
    return kSrgbLinearLut[ch];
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

    uint8_t br = LOTUS_COLOR_R(accent_solid);
    uint8_t bg = LOTUS_COLOR_G(accent_solid);
    uint8_t bb = LOTUS_COLOR_B(accent_solid);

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
    unsigned alpha_pct = (unsigned)(((uint32_t)LOTUS_COLOR_A(rgba) * 100u + 127u) / 255u);
    int written = snprintf(
        out_buf, buf_size, "rgba(%u, %u, %u, %u.%02u)",
        (unsigned)LOTUS_COLOR_R(rgba),
        (unsigned)LOTUS_COLOR_G(rgba),
        (unsigned)LOTUS_COLOR_B(rgba),
        alpha_pct / 100u,
        alpha_pct % 100u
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

    if (lotus_ascii_ieq(key, "THEME")) {
        if (lotus_ascii_ieq(val, "dark")) cfg->theme = LOTUS_THEME_DARK;
        else if (lotus_ascii_ieq(val, "light")) cfg->theme = LOTUS_THEME_LIGHT;
        else cfg->theme = LOTUS_THEME_AUTO;
        return true;
    }
    if (lotus_ascii_ieq(key, "ACCENT_SOURCE")) {
        if (lotus_ascii_ieq(val, "lotus")) cfg->accent_source = LOTUS_ACCENT_LOTUS;
        else if (lotus_ascii_ieq(val, "custom")) cfg->accent_source = LOTUS_ACCENT_CUSTOM;
        else cfg->accent_source = LOTUS_ACCENT_SYSTEM;
        return true;
    }
    if (lotus_ascii_ieq(key, "ACCENT_CUSTOM_HEX")) {
        uint32_t parsed = 0;
        if (lotus_theme_parse_hex(val, &parsed)) {
            cfg->accent_custom_rgb = parsed;
        }
        return true;
    }
    if (lotus_ascii_ieq(key, "SURFACE_STYLE")) {
        if (lotus_ascii_ieq(val, "solid")) cfg->surface_style = LOTUS_SURFACE_SOLID;
        else cfg->surface_style = LOTUS_SURFACE_ADAPTIVE;
        return true;
    }
    if (lotus_ascii_ieq(key, "TINT_BADGE_ICON")) {
        cfg->tint_badge_icon = lotus_ascii_ieq(val, "true") || strcmp(val, "1") == 0;
        return true;
    }
    return false;
}

static size_t lotus_strip_unquoted_comment_len(const char *s) {
    if (!s) return 0;
    char quote = '\0';
    bool saw_non_ws = false;
    size_t i = 0;
    for (; s[i] != '\0'; i++) {
        char c = s[i];
        if (quote != '\0') {
            if (c == quote) quote = '\0';
        } else {
            if (c == '"' || c == '\'') {
                saw_non_ws = true;
                quote = c;
            } else if (c == '#' && saw_non_ws && i > 0 && isspace((unsigned char)s[i - 1])) {
                break;
            } else if (!isspace((unsigned char)c)) {
                saw_non_ws = true;
            }
        }
    }
    return i;
}

bool lotus_theme_config_parse_env_line(const char *line, LotusThemeConfig *cfg) {
    if (!line || !cfg) return false;
    while (*line && isspace((unsigned char)*line)) line++;
    if (*line == '\0' || *line == '#') return false;

    const char *eq = strchr(line, '=');
    if (!eq) return false;

    char key[64];
    char val[128];
    size_t val_raw_len = lotus_strip_unquoted_comment_len(eq + 1);
    lotus_trim_copy(line, (size_t)(eq - line), key, sizeof(key));
    lotus_trim_copy(eq + 1, val_raw_len, val, sizeof(val));
    return lotus_apply_theme_kv(key, val, cfg);
}

static FILE *lotus_theme_fopen_utf8(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
#ifdef _WIN32
    int wplen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    int wmlen = MultiByteToWideChar(CP_UTF8, 0, mode, -1, NULL, 0);
    if (wplen <= 0 || wmlen <= 0) return NULL;
    wchar_t wpath_stack[512];
    wchar_t wmode_stack[16];
    wchar_t *wpath = wpath_stack;
    wchar_t *wmode = wmode_stack;
    if (wplen > (int)(sizeof(wpath_stack) / sizeof(wpath_stack[0]))) {
        wpath = (wchar_t *)malloc((size_t)wplen * sizeof(wchar_t));
        if (!wpath) return NULL;
    }
    if (wmlen > (int)(sizeof(wmode_stack) / sizeof(wmode_stack[0]))) {
        wmode = (wchar_t *)malloc((size_t)wmlen * sizeof(wchar_t));
        if (!wmode) {
            if (wpath != wpath_stack) free(wpath);
            return NULL;
        }
    }
    FILE *fp = NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, wplen) > 0 &&
        MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, wmlen) > 0) {
        fp = _wfopen(wpath, wmode);
    }
    if (wpath != wpath_stack) free(wpath);
    if (wmode != wmode_stack) free(wmode);
    return fp;
#else
    return fopen(path, mode);
#endif
}

bool lotus_theme_config_load_env_file(const char *path, LotusThemeConfig *out_cfg) {
    if (!path || !out_cfg) return false;
    FILE *fp = lotus_theme_fopen_utf8(path, "r");
    if (!fp) return false;

    char line[512];
    bool first_line = true;
    while (memset(line, 0, sizeof(line)), fgets(line, sizeof(line), fp)) {
        if (memchr(line, '\n', sizeof(line)) == NULL && !feof(fp)) {
            int ch_drain;
            while ((ch_drain = fgetc(fp)) != EOF && ch_drain != '\n') {}
        }
        const char *start = line;
        if (first_line) {
            first_line = false;
            if ((unsigned char)start[0] == 0xEFu &&
                (unsigned char)start[1] == 0xBBu &&
                (unsigned char)start[2] == 0xBFu) {
                start += 3;
            }
        }
        lotus_theme_config_parse_env_line(start, out_cfg);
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
    FILE *fp = lotus_theme_fopen_utf8(path, "rb");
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
                if (!lotus_ascii_ieq(val, "null")) {
                    lotus_apply_theme_kv(key, val, out_cfg);
                }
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

#ifdef _WIN32
static SRWLOCK g_win_os_cache_lock = SRWLOCK_INIT;
static bool g_win_os_cache_valid = false;
static uint64_t g_win_os_cache_gen = 0;
static LotusWinOsTheme g_win_os_cache = {0};

static uint32_t lotus_win_sys_color_rgb(int idx) {
    COLORREF c = GetSysColor(idx);
    return ((uint32_t)GetRValue(c) << 16) |
           ((uint32_t)GetGValue(c) << 8) |
           (uint32_t)GetBValue(c);
}

void lotus_theme_invalidate_win_os_cache(void) {
    AcquireSRWLockExclusive(&g_win_os_cache_lock);
    g_win_os_cache_valid = false;
    g_win_os_cache_gen++;
    ReleaseSRWLockExclusive(&g_win_os_cache_lock);
}
#endif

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
) {
    if (!out_tokens) return;
    if (hc_border == hc_bg) hc_border = hc_fg;

    const bool hc_dark = (lotus_theme_rel_luminance(hc_bg) < 0.25);
    out_tokens->is_dark = hc_dark;
    out_tokens->bg_window = hc_bg;
    out_tokens->bg_surface = hc_bg;
    out_tokens->bg_elevated = hc_btn_bg;
    out_tokens->bg_input = hc_bg;
    /* Keep text_primary (hc_fg) strictly >= 4.5:1 readable against bg_hover (never overwrite with hc_hi!) */
    if (lotus_theme_contrast_ratio(hc_fg, hc_btn_bg) >= LOTUS_THEME_WCAG_AA_MIN && hc_btn_bg != hc_bg) {
        out_tokens->bg_hover = hc_btn_bg;
    } else {
        out_tokens->bg_hover = hc_bg;
    }
    out_tokens->text_primary = hc_fg;
    out_tokens->text_secondary = hc_btn_fg;
    out_tokens->switch_off = hc_muted;
    out_tokens->accent_solid = hc_hi;
    out_tokens->accent_fg = hc_hi_fg;
    out_tokens->accent_text = (lotus_theme_contrast_ratio(hc_hi, hc_bg) >= LOTUS_THEME_WCAG_AA_MIN)
        ? hc_hi
        : lotus_derive_accent_text(hc_hi, hc_bg, hc_dark);
    out_tokens->base_accent = hc_hi;
    out_tokens->danger = lotus_derive_accent_text(hc_dark ? 0xFF6B6Bu : 0xB00020u, hc_bg, hc_dark);
    if (lotus_theme_contrast_ratio(out_tokens->danger, hc_bg) < LOTUS_THEME_WCAG_AA_MIN) {
        out_tokens->danger = hc_fg;
    }
    out_tokens->border_rgba = LOTUS_RGBA(
        LOTUS_COLOR_R(hc_border), LOTUS_COLOR_G(hc_border), LOTUS_COLOR_B(hc_border), 255);
    out_tokens->border_strong_rgba = LOTUS_RGBA(
        LOTUS_COLOR_R(hc_hi), LOTUS_COLOR_G(hc_hi), LOTUS_COLOR_B(hc_hi), 255);
    out_tokens->accent_subtle_rgba = LOTUS_RGBA(
        LOTUS_COLOR_R(hc_hi), LOTUS_COLOR_G(hc_hi), LOTUS_COLOR_B(hc_hi), 72);
    out_tokens->accent_border_rgba = LOTUS_RGBA(
        LOTUS_COLOR_R(hc_hi), LOTUS_COLOR_G(hc_hi), LOTUS_COLOR_B(hc_hi), 220);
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
    bool need_os = (local_cfg.theme == LOTUS_THEME_AUTO) || (local_cfg.accent_source == LOTUS_ACCENT_SYSTEM);

#ifdef _WIN32
    bool os_dark = false;
    uint32_t os_accent = LOTUS_THEME_BRAND_RGB;
    if (need_os) {
        LotusWinOsTheme snap;
        bool valid = false;
        uint64_t captured_gen = 0;
        AcquireSRWLockShared(&g_win_os_cache_lock);
        captured_gen = g_win_os_cache_gen;
        if (g_win_os_cache_valid) {
            snap = g_win_os_cache;
            valid = true;
        }
        ReleaseSRWLockShared(&g_win_os_cache_lock);

        if (!valid) {
            LotusWinOsTheme fresh;
            lotus_theme_read_win_os(&fresh);
            AcquireSRWLockExclusive(&g_win_os_cache_lock);
            if (g_win_os_cache_gen == captured_gen) {
                g_win_os_cache = fresh;
                g_win_os_cache_valid = true;
            }
            snap = fresh;
            ReleaseSRWLockExclusive(&g_win_os_cache_lock);
        }
        os_dark = for_system_tray ? snap.system_dark : snap.apps_dark;
        os_accent = snap.accent_rgb;
    }
#else
    (void)for_system_tray;
    (void)need_os;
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

#ifdef _WIN32
    HIGHCONTRASTW hc;
    memset(&hc, 0, sizeof(hc));
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
        (hc.dwFlags & HCF_HIGHCONTRASTON) != 0) {
        lotus_theme_apply_high_contrast_palette(
            lotus_win_sys_color_rgb(COLOR_WINDOW),
            lotus_win_sys_color_rgb(COLOR_WINDOWTEXT),
            lotus_win_sys_color_rgb(COLOR_HIGHLIGHT),
            lotus_win_sys_color_rgb(COLOR_HIGHLIGHTTEXT),
            lotus_win_sys_color_rgb(COLOR_BTNFACE),
            lotus_win_sys_color_rgb(COLOR_BTNTEXT),
            lotus_win_sys_color_rgb(COLOR_GRAYTEXT),
            lotus_win_sys_color_rgb(COLOR_WINDOWFRAME),
            out_tokens
        );
    }
#endif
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

    out_info->apps_theme_found = false;
    out_info->apps_dark = false;
    out_info->system_theme_found = false;
    out_info->system_dark = false;

    HKEY hpers = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kPersonalizeSubkey, 0, KEY_READ, &hpers) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD size = sizeof(raw_dw);
        if (RegQueryValueExW(hpers, L"AppsUseLightTheme", NULL, &type, (LPBYTE)&raw_dw, &size) == ERROR_SUCCESS &&
            type == REG_DWORD && size == sizeof(DWORD)) {
            out_info->apps_theme_found = true;
            out_info->apps_dark = (raw_dw == 0);
        }
        size = sizeof(raw_dw);
        if (RegQueryValueExW(hpers, L"SystemUsesLightTheme", NULL, &type, (LPBYTE)&raw_dw, &size) == ERROR_SUCCESS &&
            type == REG_DWORD && size == sizeof(DWORD)) {
            out_info->system_theme_found = true;
            out_info->system_dark = (raw_dw == 0);
        }
        RegCloseKey(hpers);
    }
    if (!out_info->system_theme_found && out_info->apps_theme_found) {
        out_info->system_dark = out_info->apps_dark;
    }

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
