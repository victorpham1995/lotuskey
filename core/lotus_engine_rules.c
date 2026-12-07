/*
 * LotusKey Shared Typing & Rules Engine (Pure ISO C99)
 * Zero IBus, GLib, or platform-UI dependencies.
 */

#include "lotus_engine_rules.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct {
    const char *lower_utf8;
    const char *upper_utf8;
    char lower_base;
    char upper_base;
    uint8_t mod;
    uint8_t tone;
} LotusVnUtf8CharMap;

static const LotusVnUtf8CharMap kLotusVnUtf8Map[] = {
    { "đ", "Đ", 'd', 'D', 1, 0 },
    { "à", "À", 'a', 'A', 0, 1 }, { "á", "Á", 'a', 'A', 0, 2 }, { "ả", "Ả", 'a', 'A', 0, 3 }, { "ã", "Ã", 'a', 'A', 0, 4 }, { "ạ", "Ạ", 'a', 'A', 0, 5 },
    { "ă", "Ă", 'a', 'A', 3, 0 }, { "ằ", "Ằ", 'a', 'A', 3, 1 }, { "ắ", "Ắ", 'a', 'A', 3, 2 }, { "ẳ", "Ẳ", 'a', 'A', 3, 3 }, { "ẵ", "Ẵ", 'a', 'A', 3, 4 }, { "ặ", "Ặ", 'a', 'A', 3, 5 },
    { "â", "Â", 'a', 'A', 2, 0 }, { "ầ", "Ầ", 'a', 'A', 2, 1 }, { "ấ", "Ấ", 'a', 'A', 2, 2 }, { "ẩ", "Ẩ", 'a', 'A', 2, 3 }, { "ẫ", "Ẫ", 'a', 'A', 2, 4 }, { "ậ", "Ậ", 'a', 'A', 2, 5 },
    { "è", "È", 'e', 'E', 0, 1 }, { "é", "É", 'e', 'E', 0, 2 }, { "ẻ", "Ẻ", 'e', 'E', 0, 3 }, { "ẽ", "Ẽ", 'e', 'E', 0, 4 }, { "ẹ", "Ẹ", 'e', 'E', 0, 5 },
    { "ê", "Ê", 'e', 'E', 2, 0 }, { "ề", "Ề", 'e', 'E', 2, 1 }, { "ế", "Ế", 'e', 'E', 2, 2 }, { "ể", "Ể", 'e', 'E', 2, 3 }, { "ễ", "Ễ", 'e', 'E', 2, 4 }, { "ệ", "Ệ", 'e', 'E', 2, 5 },
    { "ì", "Ì", 'i', 'I', 0, 1 }, { "í", "Í", 'i', 'I', 0, 2 }, { "ỉ", "Ỉ", 'i', 'I', 0, 3 }, { "ĩ", "Ĩ", 'i', 'I', 0, 4 }, { "ị", "Ị", 'i', 'I', 0, 5 },
    { "ò", "Ò", 'o', 'O', 0, 1 }, { "ó", "Ó", 'o', 'O', 0, 2 }, { "ỏ", "Ỏ", 'o', 'O', 0, 3 }, { "õ", "Õ", 'o', 'O', 0, 4 }, { "ọ", "Ọ", 'o', 'O', 0, 5 },
    { "ô", "Ô", 'o', 'O', 2, 0 }, { "ồ", "Ồ", 'o', 'O', 2, 1 }, { "ố", "Ố", 'o', 'O', 2, 2 }, { "ổ", "Ổ", 'o', 'O', 2, 3 }, { "ỗ", "Ỗ", 'o', 'O', 2, 4 }, { "ộ", "Ộ", 'o', 'O', 2, 5 },
    { "ơ", "Ơ", 'o', 'O', 4, 0 }, { "ờ", "Ờ", 'o', 'O', 4, 1 }, { "ớ", "Ớ", 'o', 'O', 4, 2 }, { "ở", "Ở", 'o', 'O', 4, 3 }, { "ỡ", "Ỡ", 'o', 'O', 4, 4 }, { "ợ", "Ợ", 'o', 'O', 4, 5 },
    { "ù", "Ù", 'u', 'U', 0, 1 }, { "ú", "Ú", 'u', 'U', 0, 2 }, { "ủ", "Ủ", 'u', 'U', 0, 3 }, { "ũ", "Ũ", 'u', 'U', 0, 4 }, { "ụ", "Ụ", 'u', 'U', 0, 5 },
    { "ư", "Ư", 'u', 'U', 4, 0 }, { "ừ", "Ừ", 'u', 'U', 4, 1 }, { "ứ", "Ứ", 'u', 'U', 4, 2 }, { "ử", "Ử", 'u', 'U', 4, 3 }, { "ữ", "Ữ", 'u', 'U', 4, 4 }, { "ự", "Ự", 'u', 'U', 4, 5 },
    { "ỳ", "Ỳ", 'y', 'Y', 0, 1 }, { "ý", "Ý", 'y', 'Y', 0, 2 }, { "ỷ", "Ỷ", 'y', 'Y', 0, 3 }, { "ỹ", "Ỹ", 'y', 'Y', 0, 4 }, { "ỵ", "Ỵ", 'y', 'Y', 0, 5 },
};

static bool lotus_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || needle[0] == '\0') return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               lotus_ascii_tolower(p[i]) == lotus_ascii_tolower(needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static bool lotus_vn_map_lookup_cp(uint32_t cp, size_t *out_idx, bool *out_is_upper) {
    static const uint8_t kVnIdx00C0[241] = {
        129,130,140,132,255,255,255,255,146,147,151,255,157,158,255,255,
        255,255,162,163,167,165,255,255,255,179,180,255,255,191,255,255,
          1,  2, 12,  4,255,255,255,255, 18, 19, 23,255, 29, 30,255,255,
        255,255, 34, 35, 39, 37,255,255,255, 51, 52,255,255, 63,255,255,
        255,255,134,  6,255,255,255,255,255,255,255,255,255,255,255,255,
        128,  0,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,160, 32,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,182, 54,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        173, 45,255,255,255,255,255,255,255,255,255,255,255,255,255,184,
         56
    };
    static const uint8_t kVnIdx1EA0[90] = {
        133,  5,131,  3,142, 14,141, 13,143, 15,144, 16,145, 17,136,  8,
        135,  7,137,  9,138, 10,139, 11,150, 22,148, 20,149, 21,153, 25,
        152, 24,154, 26,155, 27,156, 28,159, 31,161, 33,166, 38,164, 36,
        169, 41,168, 40,170, 42,171, 43,172, 44,175, 47,174, 46,176, 48,
        177, 49,178, 50,183, 55,181, 53,186, 58,185, 57,187, 59,188, 60,
        189, 61,190, 62,194, 66,192, 64,193, 65
    };
    uint8_t packed = 255;
    if (cp >= 0x00C0u && cp <= 0x01B0u) {
        packed = kVnIdx00C0[cp - 0x00C0u];
    } else if (cp >= 0x1EA0u && cp <= 0x1EF9u) {
        packed = kVnIdx1EA0[cp - 0x1EA0u];
    }
    if (packed == 255) return false;
    size_t idx = (size_t)(packed & 0x7Fu);
    const size_t map_len = sizeof(kLotusVnUtf8Map) / sizeof(kLotusVnUtf8Map[0]);
    if (idx >= map_len) return false;
    if (out_idx) *out_idx = idx;
    if (out_is_upper) *out_is_upper = (packed & 0x80u) != 0;
    return true;
}

lotuskey_input_method_t lotus_resolve_effective_input_method(int input_method_mode) {
    return (input_method_mode == LOTUS_IM_VNI) ? LOTUSKEY_INPUT_VNI : LOTUSKEY_INPUT_TELEX;
}

bool lotus_is_vni_input_method(int input_method_mode) {
    return input_method_mode == LOTUS_IM_VNI;
}

int lotus_parse_input_method_mode(const char *str) {
    if (!str) return LOTUS_IM_TELEX;
    if (lotus_contains_ci(str, "telex_vni") || lotus_contains_ci(str, "telex+vni")) {
        return LOTUS_IM_TELEX_VNI;
    }
    if (lotus_contains_ci(str, "vni")) {
        return LOTUS_IM_VNI;
    }
    return LOTUS_IM_TELEX;
}

const char *lotus_input_method_label(int input_method_mode) {
    if (input_method_mode == LOTUS_IM_VNI) return "VNI";
    if (input_method_mode == LOTUS_IM_TELEX_VNI) return "Telex+VNI";
    return "Telex";
}

const char *lotus_input_method_config_value(int input_method_mode) {
    if (input_method_mode == LOTUS_IM_VNI) return "vni";
    if (input_method_mode == LOTUS_IM_TELEX_VNI) return "telex_vni";
    return "telex";
}

static bool lotus_is_ascii_consonant_ch(char c) {
    char lc = lotus_ascii_tolower(c);
    return lotus_ascii_isalpha(c) &&
           lc != 'a' && lc != 'e' && lc != 'i' && lc != 'o' && lc != 'u' && lc != 'y';
}

static bool lotus_is_ascii_consonant_only(const char *s) {
    if (!s || s[0] == '\0') return false;
    for (const char *p = s; *p; ++p) {
        if (!lotus_is_ascii_consonant_ch(*p)) return false;
    }
    return true;
}

static bool lotus_is_valid_vn_onset_ci(const char *onset, size_t len, bool allow_k_gh_ngh_p) {
    if (len == 0u) return true;
    if (!onset) return false;

    /* UTF-8 'đ' (C4 91) / 'Đ' (C4 90) */
    if (len == 2u && (unsigned char)onset[0] == 0xC4u &&
        ((unsigned char)onset[1] == 0x90u || (unsigned char)onset[1] == 0x91u)) {
        return true;
    }

    if (len > 3u) return false;
    char low[4];
    for (size_t i = 0u; i < len; ++i) {
        if (!lotus_ascii_isalpha(onset[i])) return false;
        low[i] = lotus_ascii_tolower(onset[i]);
    }
    low[len] = '\0';

    if (len == 1u) {
        switch (low[0]) {
            case 'b': case 'c': case 'd': case 'g': case 'h': case 'l':
            case 'm': case 'n': case 'r': case 's': case 't': case 'v': case 'x':
                return true;
            case 'k': case 'p': case 'q':
                return allow_k_gh_ngh_p;
            default:
                return false;
        }
    }
    if (len == 2u) {
        if (strcmp(low, "ch") == 0 || strcmp(low, "gi") == 0 || strcmp(low, "kh") == 0 ||
            strcmp(low, "ng") == 0 || strcmp(low, "nh") == 0 || strcmp(low, "ph") == 0 ||
            strcmp(low, "qu") == 0 || strcmp(low, "th") == 0 || strcmp(low, "tr") == 0) {
            return true;
        }
        return allow_k_gh_ngh_p && strcmp(low, "gh") == 0;
    }
    return allow_k_gh_ngh_p && strcmp(low, "ngh") == 0;
}

static bool lotus_is_plausible_vn_syllable_for_vni(const char *comp) {
    if (!comp || comp[0] == '\0') return false;

    char bases[64];
    bool is_d_bar[64];
    bool is_vowel[64];
    size_t n = 0u;
    for (const char *p = comp; *p && n < 63u; ) {
        size_t clen = 0u;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0u) break;
        if (clen == 1u && cp < 0x80u) {
            if (!lotus_ascii_isalpha((char)cp)) return false;
            char lc = lotus_ascii_tolower((char)cp);
            bases[n] = lc;
            is_d_bar[n] = false;
            is_vowel[n] = (lc == 'a' || lc == 'e' || lc == 'i' || lc == 'o' || lc == 'u' || lc == 'y');
        } else {
            size_t idx = 0u;
            if (!lotus_vn_map_lookup_cp(cp, &idx, NULL)) return false;
            char lc = kLotusVnUtf8Map[idx].lower_base;
            bases[n] = lc;
            is_d_bar[n] = (lc == 'd' && kLotusVnUtf8Map[idx].mod == 1u);
            is_vowel[n] = (lc != 'd');
        }
        n++;
        p += clen;
    }
    if (n == 0u) return false;
    bases[n] = '\0';

    /* Find first vowel nucleus (treating 'qu'+V and 'gi'+V onsets carefully) */
    size_t onset_end = 0u;
    while (onset_end < n && !is_vowel[onset_end]) {
        onset_end++;
    }
    if (onset_end >= n) return false; /* No vowel at all (e.g. k8s) */

    if (onset_end == 1u &&
        ((bases[0] == 'q' && bases[1] == 'u' && onset_end + 1u < n && is_vowel[onset_end + 1u]) ||
         (bases[0] == 'g' && bases[1] == 'i' && onset_end + 1u < n && is_vowel[onset_end + 1u]))) {
        onset_end = 2u;
    }

    if (onset_end == 1u && is_d_bar[0]) {
        /* Valid 'đ' onset */
    } else if (!is_d_bar[0]) {
        for (size_t i = 0u; i < onset_end; ++i) {
            if (is_d_bar[i]) return false;
        }
        if (!lotus_is_valid_vn_onset_ci(bases, onset_end, true)) {
            return false;
        }
    } else {
        return false;
    }

    size_t v_start = onset_end;
    size_t v_end = v_start;
    while (v_end < n && is_vowel[v_end]) {
        v_end++;
    }
    if (v_end == v_start || (v_end - v_start) > 3u) return false;

    /* Must be no vowel after coda (rejects e.g. 'base', 'useEffect') */
    for (size_t i = v_end; i < n; ++i) {
        if (is_vowel[i] || is_d_bar[i]) return false;
    }

    size_t coda_len = n - v_end;
    if (coda_len == 0u) return true;
    const char *coda = bases + v_end;
    if (coda_len == 1u) {
        return coda[0] == 'c' || coda[0] == 'm' || coda[0] == 'n' || coda[0] == 'p' || coda[0] == 't';
    }
    if (coda_len == 2u) {
        return strcmp(coda, "ch") == 0 || strcmp(coda, "ng") == 0 || strcmp(coda, "nh") == 0;
    }
    return false;
}

char lotus_translate_vni_digit_for_hybrid(const char *composing_utf8, char key) {
    if (!composing_utf8 || composing_utf8[0] == '\0') {
        return 0;
    }
    if (key == '9' && (composing_utf8[0] == 'd' || composing_utf8[0] == 'D') &&
        composing_utf8[1] == '\0') {
        return 'd';
    }
    if (!lotus_is_plausible_vn_syllable_for_vni(composing_utf8)) {
        return 0;
    }

    bool has_any_vowel = false;
    bool has_u_or_o = false;
    bool has_a = false;
    bool has_e = false;
    bool starts_with_d = false;

    bool has_u_non_q = false;
    bool has_u_non_q_before_a = false;
    bool has_o_non_glide = false;
    bool has_o_after_a = false;
    bool has_active_tone = false;

    char prev_base = 0;
    bool prev_is_u_non_q = false;
    bool first_cp = true;

    for (const char *p = composing_utf8; *p; ) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;

        char lower = 0;
        if (clen == 1 && cp < 0x80u) {
            lower = lotus_ascii_tolower(*p);
        } else {
            size_t idx = 0;
            if (lotus_vn_map_lookup_cp(cp, &idx, NULL)) {
                lower = kLotusVnUtf8Map[idx].lower_base;
                if (kLotusVnUtf8Map[idx].tone != 0) {
                    has_active_tone = true;
                }
            }
        }

        if (first_cp && lower == 'd') {
            starts_with_d = true;
        }

        if (lower == 'a' || lower == 'e' || lower == 'i' ||
            lower == 'o' || lower == 'u' || lower == 'y') {
            has_any_vowel = true;
        }
        if (lower == 'a') {
            has_a = true;
            if (prev_is_u_non_q) has_u_non_q_before_a = true;
        }
        if (lower == 'e') has_e = true;
        if (lower == 'o') {
            if (prev_base == 'a') has_o_after_a = true;
            /* Check if 'o' is immediately followed by 'a' or 'e' (oa/oe medial) */
            const char *np = p + clen;
            size_t nlen = 0;
            uint32_t ncp = lotus_utf8_decode_cp(np, &nlen);
            char nbase = 0;
            if (nlen == 1 && ncp < 0x80u) nbase = lotus_ascii_tolower((char)ncp);
            else if (ncp >= 0x80u) {
                size_t nidx = 0;
                if (lotus_vn_map_lookup_cp(ncp, &nidx, NULL)) nbase = kLotusVnUtf8Map[nidx].lower_base;
            }
            if (nbase != 'a' && nbase != 'e') {
                has_o_non_glide = true;
            }
        }
        bool cur_u_non_q = false;
        if (lower == 'u' && !(prev_base == 'q')) {
            has_u_non_q = true;
            cur_u_non_q = true;
        }
        if (has_u_non_q || has_o_non_glide) {
            has_u_or_o = true;
        }

        prev_base = lower;
        prev_is_u_non_q = cur_u_non_q;
        first_cp = false;
        p += clen;
    }

    switch (key) {
        case '1': return has_any_vowel ? 's' : 0;
        case '2': return has_any_vowel ? 'f' : 0;
        case '3': return has_any_vowel ? 'r' : 0;
        case '4': return has_any_vowel ? 'x' : 0;
        case '5': return has_any_vowel ? 'j' : 0;
        case '0': return (has_any_vowel && has_active_tone) ? 'z' : 0;
        case '7': return has_u_or_o ? 'w' : 0;
        case '8': return (has_a && !has_u_non_q_before_a) ? 'w' : 0;
        case '9': return starts_with_d ? 'd' : 0;
        case '6':
            if (has_e) return 'e';
            if (has_o_non_glide && !has_o_after_a) return 'o';
            if (has_a && !has_o_after_a) return 'a';
            return 0;
        default: return 0;
    }
}

static void lotus_raw_keys_for_utf8_ex(
    const char *utf8_str,
    bool is_vni,
    bool strip_d_bar,
    uint8_t strip_mod,
    char *out,
    size_t out_cap
);

bool lotus_prepare_typing_key(
    int input_method_mode,
    const char *composing_utf8,
    bool is_composing,
    char in_key,
    char *out_effective_key,
    bool *out_is_word_char
) {
    char effective = in_key;
    bool is_alpha = lotus_ascii_isalpha(in_key);
    bool is_digit = lotus_ascii_isdigit(in_key);
    bool hybrid_translated = false;

    if (input_method_mode == LOTUS_IM_TELEX_VNI && is_digit && is_composing) {
        char mapped = lotus_translate_vni_digit_for_hybrid(composing_utf8, in_key);
        if (mapped != 0) {
            effective = mapped;
            is_alpha = true;
            is_digit = false;
            hybrid_translated = true;
        }
    }

    if (out_effective_key) {
        *out_effective_key = effective;
    }
    if (out_is_word_char) {
        bool is_vni = lotus_is_vni_input_method(input_method_mode);
        *out_is_word_char = is_alpha || (is_vni && is_digit && is_composing);
    }
    return hybrid_translated;
}

bool lotus_apply_hybrid_vni_digit(
    lotuskey_session_t session,
    int input_method_mode,
    char orig_digit,
    bool *out_commit_digit
) {
    if (out_commit_digit) *out_commit_digit = false;
    if (!session || input_method_mode != LOTUS_IM_TELEX_VNI ||
        orig_digit < '0' || orig_digit > '9' || !lotuskey_is_composing(session)) {
        return false;
    }

    const char *comp = lotuskey_get_composing_text(session);
    const char *raw = lotuskey_get_raw_text(session);
    if (!comp || comp[0] == '\0') return false;

    bool starts_with_plain_d = (comp[0] == 'd' || comp[0] == 'D');
    bool has_d_bar = false;
    bool has_circumflex = false;
    bool has_breve = false;
    bool has_horn = false;
    bool has_unhorned_uo = false;
    uint8_t active_tone = 0;
    bool first_cp = true;

    for (const char *p = comp; *p; ) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            char lc = lotus_ascii_tolower(*p);
            if (lc == 'u' || lc == 'o') {
                has_unhorned_uo = true;
            }
        } else if (clen > 1) {
            size_t idx = 0;
            if (lotus_vn_map_lookup_cp(cp, &idx, NULL)) {
                uint8_t mod = kLotusVnUtf8Map[idx].mod;
                uint8_t tone = kLotusVnUtf8Map[idx].tone;
                char lbase = kLotusVnUtf8Map[idx].lower_base;
                if (first_cp && lbase == 'd' && mod == 1) {
                    has_d_bar = true;
                }
                if (mod == 2) has_circumflex = true;
                if (mod == 3) has_breve = true;
                if (mod == 4) has_horn = true;
                if (mod == 0 && (lbase == 'u' || lbase == 'o')) {
                    has_unhorned_uo = true;
                }
                if (tone > 0) active_tone = tone;
            }
        }
        first_cp = false;
        p += clen;
    }

    if (orig_digit == '9') {
        if (starts_with_plain_d) {
            char raw_src[512];
            if (raw && (raw[0] == 'd' || raw[0] == 'D')) {
                snprintf(raw_src, sizeof(raw_src), "%s", raw);
            } else {
                lotus_raw_keys_for_utf8_ex(comp, false, false, 0, raw_src, sizeof(raw_src));
            }
            size_t rlen = strlen(raw_src);
            if (rlen >= 1 && rlen + 2 < sizeof(raw_src)) {
                char fixed[512];
                fixed[0] = raw_src[0];
                fixed[1] = (raw_src[0] == 'D') ? 'D' : 'd';
                memcpy(fixed + 2, raw_src + 1, rlen); /* includes NUL */
                lotus_replay_raw_keys(session, fixed);
                if (out_commit_digit) *out_commit_digit = false;
                return true;
            }
        } else if (has_d_bar) {
            char undone[512];
            lotus_raw_keys_for_utf8_ex(comp, false, true, 0, undone, sizeof(undone));
            lotus_replay_raw_keys(session, undone);
            if (out_commit_digit) *out_commit_digit = true;
            return true;
        }
        return false;
    }

    if (orig_digit >= '1' && orig_digit <= '5') {
        static const uint8_t kDigitTones[5] = { 2, 1, 3, 4, 5 };
        uint8_t dt = kDigitTones[orig_digit - '1'];
        if (active_tone == dt) {
            lotuskey_feed_char(session, (uint32_t)'z');
            if (out_commit_digit) *out_commit_digit = true;
            return true;
        }
        char mapped = lotus_translate_vni_digit_for_hybrid(comp, orig_digit);
        if (mapped != 0) {
            char snap_comp[512];
            snprintf(snap_comp, sizeof(snap_comp), "%s", comp);
            lotuskey_feed_char(session, (uint32_t)(unsigned char)mapped);
            const char *after = lotuskey_get_composing_text(session);
            if (lotus_active_tone_of_utf8(after) != dt) {
                char restore_raw[1024];
                lotus_raw_keys_for_utf8(snap_comp, false, restore_raw, sizeof(restore_raw));
                lotus_replay_raw_keys(session, restore_raw);
                if (out_commit_digit) *out_commit_digit = true;
                return true;
            }
            if (out_commit_digit) *out_commit_digit = false;
            return true;
        }
        return false;
    }

    if ((orig_digit == '6' && has_circumflex) ||
        (orig_digit == '7' && has_horn && !has_unhorned_uo) ||
        (orig_digit == '8' && has_breve)) {
        uint8_t strip_m = (orig_digit == '6') ? 2u : ((orig_digit == '7') ? 4u : 3u);
        char undone[512];
        lotus_raw_keys_for_utf8_ex(comp, false, false, strip_m, undone, sizeof(undone));
        lotus_replay_raw_keys(session, undone);
        if (out_commit_digit) *out_commit_digit = true;
        return true;
    }

    if (orig_digit == '6' || orig_digit == '7' || orig_digit == '8') {
        char mapped = lotus_translate_vni_digit_for_hybrid(comp, orig_digit);
        if (mapped != 0) {
            char snap_comp[512];
            snprintf(snap_comp, sizeof(snap_comp), "%s", comp);
            size_t snap_len = strlen(snap_comp);
            lotuskey_feed_char(session, (uint32_t)(unsigned char)mapped);
            const char *after = lotuskey_get_composing_text(session);
            if (after && strncmp(after, snap_comp, snap_len) == 0 &&
                after[snap_len] == mapped && after[snap_len + 1u] == '\0') {
                char restore_raw[1024];
                lotus_raw_keys_for_utf8(snap_comp, false, restore_raw, sizeof(restore_raw));
                lotus_replay_raw_keys(session, restore_raw);
                if (out_commit_digit) *out_commit_digit = true;
                return true;
            }
            if (out_commit_digit) *out_commit_digit = false;
            return true;
        }
    }

    return false;
}

size_t lotus_utf8_codepoint_count(const char *utf8_str) {
    if (!utf8_str) return 0;
    size_t count = 0;
    for (const unsigned char *p = (const unsigned char *)utf8_str; *p; p++) {
        if ((*p & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

size_t lotus_utf8_common_prefix_bytes(const char *a, const char *b) {
    if (!a || !b) return 0;
    size_t common = 0;
    while (a[common] != '\0' && b[common] != '\0' && a[common] == b[common]) {
        common++;
    }
    while (common > 0 &&
           ((((unsigned char)a[common] & 0xC0u) == 0x80u) ||
            (((unsigned char)b[common] & 0xC0u) == 0x80u))) {
        common--;
    }
    return common;
}

bool lotus_has_non_ascii(const char *utf8_str) {
    if (!utf8_str) return false;
    for (const unsigned char *p = (const unsigned char *)utf8_str; *p; p++) {
        if (*p >= 0x80) return true;
    }
    return false;
}

uint8_t lotus_telex_tone_for_key(char key) {
    switch (lotus_ascii_tolower(key)) {
        case 'f': return 1;
        case 's': return 2;
        case 'r': return 3;
        case 'x': return 4;
        case 'j': return 5;
        default: return 0;
    }
}

uint8_t lotus_active_tone_of_utf8(const char *utf8_str) {
    if (!utf8_str) return 0;
    const char *p = utf8_str;
    while (*p) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen > 1) {
            size_t idx = 0;
            if (lotus_vn_map_lookup_cp(cp, &idx, NULL) && kLotusVnUtf8Map[idx].tone > 0) {
                return kLotusVnUtf8Map[idx].tone;
            }
        }
        p += clen;
    }
    return 0;
}

static void lotus_raw_keys_for_utf8_ex(
    const char *utf8_str,
    bool is_vni,
    bool strip_d_bar,
    uint8_t strip_mod,
    char *out,
    size_t out_cap
) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!utf8_str) return;

    size_t len = 0;
    size_t cp_idx = 0;
    char tone_char = 0;
    char prev_plain_ascii = 0;
    bool prev_was_horn_u = false;
    bool seen_vowel = false;
    bool seen_a_o_u = false;
    const char *p = utf8_str;

    while (*p && len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            char c = *p++;
            char lc = lotus_ascii_tolower(c);
            out[len++] = c;
            /* Escape literal initial 'w', Telex double letters (oo->ooo, ee->eee, aa->aaa, onset dd->ddd),
             * and literal tone/modifier keys after vowels (trailing or mid-word coda, e.g. fast, hard, bowl, cow). */
            const bool is_trailing_ascii = (*p == '\0');
            const char next_lc = (!is_trailing_ascii) ? lotus_ascii_tolower(*p) : 0;
            bool has_following_vowel = false;
            for (const char *q = p; *q; ) {
                size_t qlen = 0;
                uint32_t qcp = lotus_utf8_decode_cp(q, &qlen);
                if (qlen == 0) break;
                if (qlen == 1 && qcp < 0x80u) {
                    char qlc = lotus_ascii_tolower(*q);
                    if (qlc == 'a' || qlc == 'e' || qlc == 'i' || qlc == 'o' || qlc == 'u' || qlc == 'y') {
                        has_following_vowel = true;
                        break;
                    }
                } else {
                    size_t qidx = 0;
                    if (lotus_vn_map_lookup_cp(qcp, &qidx, NULL) && kLotusVnUtf8Map[qidx].lower_base != 'd') {
                        has_following_vowel = true;
                        break;
                    }
                }
                q += qlen;
            }
            bool is_telex_init_w_lit = (!is_vni && cp_idx == 0u && lc == 'w' && next_lc != 'w');
            bool is_telex_tone_lit = (!is_vni && seen_vowel &&
                                      (lc == 'f' || lc == 's' || lc == 'r' || lc == 'x' || lc == 'j') &&
                                      (is_trailing_ascii || (tone_char == 0 && !has_following_vowel && next_lc != lc)));
            bool is_telex_w_lit = (!is_vni && seen_a_o_u && lc == 'w' &&
                                   (is_trailing_ascii || next_lc != 'w'));
            bool is_telex_double_lit = (!is_vni && prev_plain_ascii == lc &&
                                        (lc == 'a' || lc == 'e' || lc == 'o' || (lc == 'd' && cp_idx == 1u)));
            if (is_telex_init_w_lit || is_telex_tone_lit || is_telex_w_lit || is_telex_double_lit) {
                if (len + 1 < out_cap) {
                    out[len++] = c;
                }
                prev_plain_ascii = 0;
            } else {
                prev_plain_ascii = lc;
            }
            if (lc == 'a' || lc == 'e' || lc == 'i' || lc == 'o' || lc == 'u' || lc == 'y') {
                seen_vowel = true;
                if (lc == 'a' || lc == 'o' || lc == 'u') {
                    seen_a_o_u = true;
                }
            }
            prev_was_horn_u = false;
            cp_idx++;
            continue;
        }
        prev_plain_ascii = 0;
        size_t idx = 0;
        bool is_upper = false;
        if (lotus_vn_map_lookup_cp(cp, &idx, &is_upper)) {
            char base = is_upper ? kLotusVnUtf8Map[idx].upper_base : kLotusVnUtf8Map[idx].lower_base;
            char lbase = kLotusVnUtf8Map[idx].lower_base;
            uint8_t mod = kLotusVnUtf8Map[idx].mod;
            if ((strip_d_bar && mod == 1u) || (strip_mod != 0u && mod == strip_mod)) {
                mod = 0u;
            }
            out[len++] = base;
            if (len + 1 < out_cap) {
                switch (mod) {
                    case 1:
                        out[len++] = is_vni ? '9' : (is_upper ? 'D' : 'd');
                        break;
                    case 2:
                        out[len++] = is_vni ? '6' : kLotusVnUtf8Map[idx].lower_base;
                        break;
                    case 3:
                        out[len++] = is_vni ? '8' : 'w';
                        break;
                    case 4:
                        /* Collapse 'uw'+'ow' to single 'uow' ONLY when a coda/glide follows (e.g. 'thương', 'được'); keep 'uwow' for open 'thưở' */
                        if (prev_was_horn_u && p[clen] != '\0' &&
                            (base == 'o' || base == 'O') && len >= 3 &&
                            (out[len - 3] == 'u' || out[len - 3] == 'U') &&
                            (out[len - 2] == 'w' || out[len - 2] == '7')) {
                            out[len - 2] = base;
                            out[len - 1] = is_vni ? '7' : 'w';
                        } else {
                            out[len++] = is_vni ? '7' : 'w';
                        }
                        break;
                    default:
                        break;
                }
            }
            if (kLotusVnUtf8Map[idx].tone > 0 && kLotusVnUtf8Map[idx].tone <= 5) {
                tone_char = is_vni ? "021345"[kLotusVnUtf8Map[idx].tone] : "0fsrxj"[kLotusVnUtf8Map[idx].tone];
            }
            if (lbase != 'd') {
                seen_vowel = true;
                if (lbase == 'a' || lbase == 'o' || lbase == 'u') {
                    seen_a_o_u = true;
                }
            }
            prev_was_horn_u = (mod == 4u && lbase == 'u');
        } else {
            for (size_t k = 0; k < clen && p[k] && len + 1 < out_cap; k++) {
                out[len++] = p[k];
            }
            prev_was_horn_u = false;
        }
        cp_idx++;
        p += clen;
    }

    if (tone_char != 0 && len + 1 < out_cap) {
        out[len++] = tone_char;
    }
    out[len] = '\0';
}

void lotus_raw_keys_for_utf8(const char *utf8_str, bool is_vni, char *out, size_t out_cap) {
    lotus_raw_keys_for_utf8_ex(utf8_str, is_vni, false, 0u, out, out_cap);
}

void lotus_replay_raw_keys(lotuskey_session_t session, const char *raw_keys) {
    if (!session) return;
    lotuskey_reset_session(session);
    if (!raw_keys) return;
    for (size_t i = 0; raw_keys[i] != '\0'; i++) {
        lotuskey_feed_char(session, (uint32_t)(unsigned char)raw_keys[i]);
    }
}

bool lotus_backspace_composing_session(lotuskey_session_t session, bool is_vni, bool *out_replayed) {
    if (out_replayed) *out_replayed = false;
    if (!session) return false;

    const char *composing = lotuskey_get_composing_text(session);
    if (!composing || composing[0] == '\0') {
        lotuskey_reset_session(session);
        return false;
    }
    size_t len = strlen(composing);
    if (len >= 512) {
        lotuskey_reset_session(session);
        return false;
    }

    const size_t before_cp = lotus_utf8_codepoint_count(composing);
    char prefix[512];
    memcpy(prefix, composing, len + 1);
    size_t cut = len;
    while (cut > 0 && ((unsigned char)prefix[cut - 1] & 0xC0) == 0x80) {
        cut--;
    }
    if (cut > 0) {
        cut--;
    }
    prefix[cut] = '\0';

    lotuskey_feed_backspace(session);
    if (!lotuskey_is_composing(session)) {
        lotuskey_reset_session(session);
        return false;
    }

    const char *after = lotuskey_get_composing_text(session);
    if (after && after[0] != '\0' && lotus_utf8_codepoint_count(after) < before_cp) {
        return true;
    }

    if (cut == 0) {
        lotuskey_reset_session(session);
        return false;
    }

    char raw_keys[1024];
    lotus_raw_keys_for_utf8(prefix, is_vni, raw_keys, sizeof(raw_keys));
    lotus_replay_raw_keys(session, raw_keys);
    if (out_replayed) *out_replayed = true;

    if (!lotuskey_is_composing(session)) {
        lotuskey_reset_session(session);
        return false;
    }
    return true;
}

void lotus_raw_buffer_append(char *buf, size_t *len, size_t cap, char c) {
    if (!buf || !len || cap == 0 || c == '\0') return;
    if (*len + 1 < cap) {
        buf[(*len)++] = c;
        buf[*len] = '\0';
    }
}

void lotus_raw_buffer_pop(char *buf, size_t *len) {
    if (!buf || !len || *len == 0) return;
    buf[--(*len)] = '\0';
}

bool lotus_apply_initial_w_rule(
    lotuskey_session_t session,
    int input_method_mode,
    bool w2u_enabled,
    char key
) {
    if (!session || lotus_is_vni_input_method(input_method_mode)) return false;
    if (key != 'w' && key != 'W') return false;

    if (!lotuskey_is_composing(session)) {
        lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
        if (!w2u_enabled) {
            lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
        }
        return true;
    }

    if (w2u_enabled) {
        const char *comp = lotuskey_get_composing_text(session);
        if (comp) {
            bool is_barred_d = ((unsigned char)comp[0] == 0xC4u &&
                                ((unsigned char)comp[1] == 0x90u || (unsigned char)comp[1] == 0x91u) &&
                                comp[2] == '\0');
            bool is_gi = ((comp[0] == 'g' || comp[0] == 'G') &&
                          (comp[1] == 'i' || comp[1] == 'I') &&
                          comp[2] == '\0');
            if (is_barred_d || is_gi) {
                lotuskey_feed_char(session, (uint32_t)(unsigned char)((key == 'W') ? 'U' : 'u'));
                lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
                return true;
            }
        }
    }

    if (!w2u_enabled) {
        const char *comp = lotuskey_get_composing_text(session);
        if (lotus_is_ascii_consonant_only(comp)) {
            lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
            lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
            return true;
        }
    }
    return false;
}

static bool lotus_is_valid_bracket_context(const char *comp, char key) {
    if (!comp || comp[0] == '\0') return true;
    size_t clen = strlen(comp);
    if (lotus_is_valid_vn_onset_ci(comp, clen, false)) {
        if ((key == ']' || key == '}') && clen == 2u &&
            lotus_ascii_tolower(comp[0]) == 'q' && lotus_ascii_tolower(comp[1]) == 'u') {
            return false;
        }
        return true;
    }
    if (key == '[' || key == '{') {
        if (clen >= 1u && (comp[clen - 1u] == 'u' || comp[clen - 1u] == 'U')) {
            return lotus_is_valid_vn_onset_ci(comp, clen - 1u, false);
        }
        if (clen >= 2u && (unsigned char)comp[clen - 2u] == 0xC6u &&
            ((unsigned char)comp[clen - 1u] == 0xB0u || (unsigned char)comp[clen - 1u] == 0xAFu)) {
            return lotus_is_valid_vn_onset_ci(comp, clen - 2u, false);
        }
    }
    return false;
}

LotusBracketAction lotus_apply_bracket_transform(
    lotuskey_session_t session,
    int input_method_mode,
    bool bracket_transform_enabled,
    char key,
    char *last_bracket_key,
    bool *out_replayed
) {
    char dummy = 0;
    if (!last_bracket_key) {
        last_bracket_key = &dummy;
    }
    if (!session || !bracket_transform_enabled || lotus_is_vni_input_method(input_method_mode) ||
        (key != '[' && key != ']' && key != '{' && key != '}')) {
        *last_bracket_key = 0;
        return LOTUS_BRACKET_NONE;
    }

    const unsigned char prev_key = (unsigned char)(*last_bracket_key) & 0x7Fu;
    const bool had_plain_u_before = (((unsigned char)(*last_bracket_key) & 0x80u) != 0u);
    if (prev_key == (unsigned char)key && lotuskey_is_composing(session)) {
        *last_bracket_key = 0;
        lotus_backspace_composing_session(session, false, out_replayed);
        if (had_plain_u_before && (key == '[' || key == '{') && lotuskey_is_composing(session)) {
            const char *comp = lotuskey_get_composing_text(session);
            if (comp) {
                size_t clen = strlen(comp);
                /* Replacing 'u' + '[' promoted 'u' to 'ư' when feeding "ow"; restore trailing ư/Ư back to u/U */
                if (clen >= 2 && clen < 512 &&
                    (unsigned char)comp[clen - 2] == 0xC6u &&
                    ((unsigned char)comp[clen - 1] == 0xB0u || (unsigned char)comp[clen - 1] == 0xAFu)) {
                    char fixed_utf8[512];
                    memcpy(fixed_utf8, comp, clen - 2);
                    fixed_utf8[clen - 2] = ((unsigned char)comp[clen - 1] == 0xAFu) ? 'U' : 'u';
                    fixed_utf8[clen - 1] = '\0';
                    char fixed_raw[1024];
                    lotus_raw_keys_for_utf8(fixed_utf8, false, fixed_raw, sizeof(fixed_raw));
                    lotus_replay_raw_keys(session, fixed_raw);
                    if (out_replayed) *out_replayed = true;
                }
            }
        }
        return LOTUS_BRACKET_REVERT_COMMIT;
    }

    bool ends_plain_u = false;
    if (lotuskey_is_composing(session)) {
        const char *comp = lotuskey_get_composing_text(session);
        if (!lotus_is_valid_bracket_context(comp, key)) {
            *last_bracket_key = 0;
            return LOTUS_BRACKET_NONE;
        }
        if ((key == '[' || key == '{') && comp && comp[0] != '\0') {
            size_t clen = strlen(comp);
            char last_ch = comp[clen - 1];
            ends_plain_u = (last_ch == 'u' || last_ch == 'U');
        }
    }

    *last_bracket_key = ends_plain_u ? (char)((unsigned char)key | 0x80u) : key;
    char base_vowel = (key == '[') ? 'o' : ((key == ']') ? 'u' : ((key == '{') ? 'O' : 'U'));
    char horn_key = (key == '[' || key == ']') ? 'w' : 'W';
    lotuskey_feed_char(session, (uint32_t)(unsigned char)base_vowel);
    lotuskey_feed_char(session, (uint32_t)(unsigned char)horn_key);
    return LOTUS_BRACKET_TRANSFORMED;
}

static char lotus_quick_telex_pair_second(char lower_c) {
    switch (lower_c) {
        case 'c': return 'h';
        case 'g': return 'i';
        case 'k': return 'h';
        case 'n': return 'g';
        case 'p': return 'h';
        case 'q': return 'u';
        case 't': return 'h';
        default: return 0;
    }
}

bool lotus_apply_quick_telex(
    lotuskey_session_t session,
    int input_method_mode,
    bool quick_telex_enabled,
    const char *raw_typed,
    char key
) {
    if (!session || !quick_telex_enabled || lotus_is_vni_input_method(input_method_mode) ||
        !lotuskey_is_composing(session)) {
        return false;
    }

    const char lower_key = lotus_ascii_tolower(key);
    const char *comp = lotuskey_get_composing_text(session);
    if (!comp || comp[0] == '\0') {
        return false;
    }

    /* 1. Single initial consonant doubled: cc=ch, gg=gi, kk=kh, nn=ng, pp=ph, qq=qu, tt=th */
    if (comp[1] == '\0') {
        const char lower_c0 = lotus_ascii_tolower(comp[0]);
        if (lower_c0 == lower_key) {
            char exp2 = lotus_quick_telex_pair_second(lower_key);
            if (exp2 != 0) {
                char expanded[3];
                expanded[0] = comp[0];
                expanded[1] = (key >= 'A' && key <= 'Z') ? lotus_ascii_toupper(exp2) : exp2;
                expanded[2] = '\0';
                lotus_replay_raw_keys(session, expanded);
                return true;
            }
        }
        return false;
    }

    /* Following guards inspect the 2-char composing onset produced by Quick Telex */
    if (comp[2] != '\0') {
        return false;
    }

    const char lower_c0 = lotus_ascii_tolower(comp[0]);
    const char lower_c1 = lotus_ascii_tolower(comp[1]);
    const char exp2 = lotus_quick_telex_pair_second(lower_c0);
    if (exp2 == 0 || lower_c1 != exp2) {
        return false;
    }

    /* Verify that the preceding 2 raw keys were indeed a doubled Quick Telex onset */
    bool from_quick_telex = (raw_typed &&
                             raw_typed[0] != '\0' &&
                             raw_typed[1] != '\0' &&
                             raw_typed[2] == '\0' &&
                             lotus_ascii_tolower(raw_typed[0]) == lower_c0 &&
                             lotus_ascii_tolower(raw_typed[1]) == lower_c0);
    if (!from_quick_telex) {
        return false;
    }

    /* 2. 3rd-key undo: ccc -> cc, ggg -> gg, nnn -> nn, etc. */
    if (lower_key == lower_c0) {
        char undo[3];
        undo[0] = raw_typed[0];
        undo[1] = raw_typed[1];
        undo[2] = '\0';
        lotus_replay_raw_keys(session, undo);
        return true;
    }

    /* 3. Suppress duplicate vowel immediately after gg->gi or qq->qu (ggia->gia, qqua->qua) */
    if ((lower_c0 == 'g' && lower_key == 'i') || (lower_c0 == 'q' && lower_key == 'u')) {
        return true;
    }

    return false;
}

static inline bool lotus_ascii_is_vn_vowel(char c) {
    char lc = lotus_ascii_tolower(c);
    return lc == 'a' || lc == 'e' || lc == 'i' || lc == 'o' || lc == 'u' || lc == 'y';
}

static bool lotus_is_english_d_stem(const char *raw_before) {
    if (!raw_before) return false;
    /* Strictly sorted ASCII-lowercase English technical/common d-stems for O(log N) binary search */
    static const char *const kEnglishDStems[] = {
        "dare", "daw", "dawd", "dea", "dead", "debug", "deci", "decl",
        "dedu", "dee", "deed", "defen", "defun", "defund", "depl",
        "depr", "deriv", "desire", "dev", "deva", "devi",
        "die", "diff", "dind", "ding", "doc", "dom",
        "doo", "dood", "doom", "dooms", "dot", "dow", "down", "downd", "downg", "dri",
        "dro", "dum", "dumd", "dup", "dyn"
    };
    char low[64];
    size_t n = 0;
    while (raw_before[n] != '\0' && n + 1 < sizeof(low)) {
        low[n] = lotus_ascii_tolower(raw_before[n]);
        n++;
    }
    if (raw_before[n] != '\0') return false;
    low[n] = '\0';

    size_t lo = 0;
    size_t hi = sizeof(kEnglishDStems) / sizeof(kEnglishDStems[0]);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        int cmp = strcmp(low, kEnglishDStems[mid]);
        if (cmp == 0) return true;
        if (cmp < 0) hi = mid;
        else lo = mid + 1u;
    }
    return false;
}

static bool lotus_is_vn_d_syllable_prefix(const char *s, bool *out_has_non_ascii) {
    if (out_has_non_ascii) *out_has_non_ascii = false;
    if (!s || (s[0] != 'd' && s[0] != 'D')) {
        return false;
    }

    const char *p = s + 1;
    int vowel_count = 0;
    bool has_non_ascii = false;
    bool has_tone = false;
    bool prev_vowel_toned_non_level = false;

    while (*p != '\0') {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            if (!lotus_ascii_is_vn_vowel(*p)) {
                break;
            }
            /* Reject English verb past-participle tails like "dared" (d+ả+e) or "dosed" (d+ó+e) or "desired" (d+ẻ+i+e) */
            if (prev_vowel_toned_non_level && (*p == 'e' || *p == 'E')) {
                return false;
            }
            prev_vowel_toned_non_level = false;
            vowel_count++;
        } else {
            size_t idx = 0;
            if (!lotus_vn_map_lookup_cp(cp, &idx, NULL) || kLotusVnUtf8Map[idx].lower_base == 'd') {
                return false;
            }
            has_non_ascii = true;
            if (kLotusVnUtf8Map[idx].tone != 0) {
                has_tone = true;
                prev_vowel_toned_non_level = true;
            } else {
                prev_vowel_toned_non_level = false;
            }
            vowel_count++;
        }
        if (vowel_count > 3) {
            return false;
        }
        p += clen;
    }

    if (vowel_count == 0) {
        return false;
    }
    if (out_has_non_ascii) {
        *out_has_non_ascii = has_non_ascii;
    }

    /* Open prefix: allow toned syllables OR open diphthongs/triphthongs (e.g. "đai", "đau", "đâu", "đôi", "đuôi", "đưa") */
    if (*p == '\0') {
        return has_tone || vowel_count >= 2;
    }
    if (p[0] != '\0' && p[1] == '\0') {
        char c = lotus_ascii_tolower(p[0]);
        if (c == 'm') {
            return true;
        }
        if ((c == 'c' || c == 'p' || c == 't') && (has_non_ascii || has_tone || vowel_count >= 2)) {
            return true;
        }
        if (c == 'n' && (has_non_ascii || vowel_count >= 2)) {
            return true;
        }
        return false;
    }
    if (p[0] != '\0' && p[1] != '\0' && p[2] == '\0') {
        char c0 = lotus_ascii_tolower(p[0]);
        char c1 = lotus_ascii_tolower(p[1]);
        if (c0 == 'c' && c1 == 'h') return true;
        if (c0 == 'n' && (c1 == 'g' || c1 == 'h')) return true;
    }
    return false;
}

bool lotus_apply_telex_pre_feed_correction(
    lotuskey_session_t session,
    int input_method_mode,
    bool replayed_after_backspace,
    char key
) {
    if (!session || lotus_is_vni_input_method(input_method_mode) || !lotuskey_is_composing(session) ||
        lotuskey_get_grammar_profile(session) != LOTUSKEY_GRAMMAR_SEN_FLEX) {
        return false;
    }

    char lower_key = lotus_ascii_tolower(key);
    const char *raw_before = lotuskey_get_raw_text(session);
    const char *comp_before = lotuskey_get_composing_text(session);

    /* Retype 'o' immediately after Backspace back to 'ư' (e.g. thuowr + BS -> thư + o -> thươ) */
    if (replayed_after_backspace && lower_key == 'o' && comp_before) {
        size_t clen_b = strlen(comp_before);
        if (clen_b >= 2u && (unsigned char)comp_before[clen_b - 2u] == 0xC6u &&
            ((unsigned char)comp_before[clen_b - 1u] == 0xB0u || (unsigned char)comp_before[clen_b - 1u] == 0xAFu)) {
            lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
            lotuskey_feed_char(session, (uint32_t)'w');
            return true;
        }
    }

    /* Fix 'ưu' + delayed 'w' after tone (cusuw -> cứu, huxuw -> hữu, ddusuw -> đứu, dusduw -> đứu) */
    if (lower_key == 'w' && raw_before) {
        size_t rlen = strlen(raw_before);
        if (rlen >= 3u && rlen + 2u < 512u && lotus_ascii_tolower(raw_before[rlen - 1u]) == 'u') {
            /* Pattern B: d + u + tone + d + u + w (dusduw -> đứu) */
            if (rlen == 5u &&
                lotus_ascii_tolower(raw_before[0]) == 'd' &&
                lotus_ascii_tolower(raw_before[1]) == 'u' &&
                lotus_telex_tone_for_key(lotus_ascii_tolower(raw_before[2])) > 0u &&
                lotus_ascii_tolower(raw_before[3]) == 'd' &&
                lotus_ascii_tolower(raw_before[4]) == 'u') {
                char fixed_u[7] = { raw_before[0], raw_before[3], raw_before[1], key, raw_before[4], raw_before[2], '\0' };
                lotus_replay_raw_keys(session, fixed_u);
                return true;
            }
            /* Pattern A: [onset] + u + tone + u + w (cusuw, huxuw, ddusuw) */
            if (lotus_telex_tone_for_key(lotus_ascii_tolower(raw_before[rlen - 2u])) > 0u &&
                lotus_ascii_tolower(raw_before[rlen - 3u]) == 'u') {
                size_t onset_len = rlen - 3u;
                bool is_dd = (onset_len == 2u &&
                              lotus_ascii_tolower(raw_before[0]) == 'd' &&
                              lotus_ascii_tolower(raw_before[1]) == 'd');
                bool not_qu = !(onset_len >= 1u && lotus_ascii_tolower(raw_before[onset_len - 1u]) == 'q') &&
                              !(onset_len == 2u && lotus_ascii_tolower(raw_before[0]) == 'q' && lotus_ascii_tolower(raw_before[1]) == 'u');
                if (not_qu && (is_dd || lotus_is_valid_vn_onset_ci(raw_before, onset_len, true))) {
                    char fixed_u[512];
                    memcpy(fixed_u, raw_before, onset_len);
                    fixed_u[onset_len] = raw_before[rlen - 3u];
                    fixed_u[onset_len + 1u] = key;
                    fixed_u[onset_len + 2u] = raw_before[rlen - 1u];
                    fixed_u[onset_len + 3u] = raw_before[rlen - 2u];
                    fixed_u[onset_len + 4u] = '\0';
                    lotus_replay_raw_keys(session, fixed_u);
                    return true;
                }
            }
        }
    }

    if (lower_key == 'd' && raw_before && comp_before) {
        size_t rlen = strlen(raw_before);
        if (rlen >= 2 && rlen + 2 < 512 &&
            (comp_before[0] == 'd' || comp_before[0] == 'D') &&
            (raw_before[0] == 'd' || raw_before[0] == 'D') &&
            lotus_ascii_tolower(raw_before[1]) != 'd' &&
            !lotus_is_english_d_stem(raw_before) &&
            lotus_is_vn_d_syllable_prefix(comp_before, NULL)) {
            char fixed_raw[512];
            fixed_raw[0] = raw_before[0];
            fixed_raw[1] = key;
            memcpy(fixed_raw + 2, raw_before + 1, rlen - 1);
            fixed_raw[rlen + 1] = '\0';
            lotus_replay_raw_keys(session, fixed_raw);
            return true;
        }
    }

    uint8_t key_tone = lotus_telex_tone_for_key(lower_key);
    if (key_tone == 0 || !raw_before || !comp_before) {
        return false;
    }

    size_t rlen = strlen(raw_before);
    size_t clen = strlen(comp_before);
    const bool check_bs_replay = replayed_after_backspace && rlen > 0 &&
                                 lotus_ascii_tolower(raw_before[rlen - 1]) != lower_key &&
                                 lotus_has_non_ascii(comp_before);
    const bool check_stop_coda_swap = ((key_tone == 2 || key_tone == 5) && rlen >= 3 && clen >= 3 && rlen < 512);
    if (!check_bs_replay && !check_stop_coda_swap) {
        return false;
    }

    uint8_t active_tone = lotus_active_tone_of_utf8(comp_before);

    if (check_bs_replay && active_tone == key_tone) {
        char canon_raw[1024];
        lotus_raw_keys_for_utf8(comp_before, false, canon_raw, sizeof(canon_raw));
        lotus_replay_raw_keys(session, canon_raw);
        lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
        return true;
    }

    if (check_stop_coda_swap && active_tone == 0) {
        char last_r = lotus_ascii_tolower(raw_before[rlen - 1]);
        char prev_c = lotus_ascii_tolower(comp_before[clen - 2]);
        size_t coda_start = 0;
        bool is_stop_coda = false;
        if (prev_c == 't' || prev_c == 'c' || prev_c == 'p') {
            is_stop_coda = true;
            coda_start = clen - 2u;
        } else if (prev_c == 'h' && lotus_ascii_tolower(comp_before[clen - 3]) == 'c') {
            is_stop_coda = true;
            coda_start = clen - 3u;
        }
        /* Require a Vietnamese vowel immediately before the stop coda (blocks clusters like "attrs", "tmpfs", "ctrls") */
        bool has_vowel_before_coda = false;
        if (is_stop_coda && coda_start > 0u) {
            size_t vi = coda_start - 1u;
            while (vi > 0u && ((unsigned char)comp_before[vi] & 0xC0u) == 0x80u) {
                --vi;
            }
            size_t vlen = 0;
            uint32_t vcp = lotus_utf8_decode_cp(comp_before + vi, &vlen);
            if (vlen == 1u && vcp < 0x80u) {
                has_vowel_before_coda = lotus_ascii_is_vn_vowel((char)vcp);
            } else if (vlen > 1u) {
                size_t vidx = 0;
                if (lotus_vn_map_lookup_cp(vcp, &vidx, NULL)) {
                    has_vowel_before_coda = (kLotusVnUtf8Map[vidx].lower_base != 'd');
                }
            }
        }
        /* Avoid corrupting English "-fs" technical terms and non-VN "aprs"/"acrs" acronyms */
        bool is_fs_english = (last_r == 'f' && lower_key == 's' &&
                              (lotus_contains_ci(raw_before, "rootf") ||
                               lotus_contains_ci(raw_before, "bootf") ||
                               lotus_contains_ci(raw_before, "loopf") ||
                               lotus_contains_ci(raw_before, "tmpf") ||
                               lotus_contains_ci(raw_before, "sysf") ||
                               lotus_contains_ci(raw_before, "procf") ||
                               lotus_contains_ci(raw_before, "ramf") ||
                               lotus_contains_ci(raw_before, "devf") ||
                               lotus_contains_ci(raw_before, "fatf") ||
                               lotus_contains_ci(raw_before, "etf") ||
                               lotus_contains_ci(raw_before, "squashf") ||
                               lotus_contains_ci(raw_before, "overlayf") ||
                               lotus_contains_ci(raw_before, "btrf") ||
                               lotus_contains_ci(raw_before, "ntf"))) ||
                             (last_r == 'r' && lower_key == 's' &&
                              (lotus_contains_ci(raw_before, "apr") ||
                               lotus_contains_ci(raw_before, "acr")));
        if ((last_r == 'f' || last_r == 'r' || last_r == 'x') &&
            lotus_ascii_tolower(comp_before[clen - 1]) == last_r &&
            is_stop_coda && has_vowel_before_coda && !is_fs_english) {
            char fixed_raw[512];
            memcpy(fixed_raw, raw_before, rlen);
            fixed_raw[rlen - 1] = key;
            fixed_raw[rlen] = '\0';
            lotus_replay_raw_keys(session, fixed_raw);
            return true;
        }
    }

    return false;
}

bool lotus_apply_telex_post_feed_correction(
    lotuskey_session_t session,
    int input_method_mode,
    char key
) {
    if (!session || !lotuskey_is_composing(session) ||
        lotuskey_get_grammar_profile(session) != LOTUSKEY_GRAMMAR_SEN_FLEX) {
        return false;
    }

    const char *raw_after = lotuskey_get_raw_text(session);
    const char *comp_after = lotuskey_get_composing_text(session);
    if (!raw_after || !comp_after) {
        return false;
    }

    size_t rlen = strlen(raw_after);
    size_t clen = strlen(comp_after);

    if (lotus_is_vni_input_method(input_method_mode)) {
        /* VNI deferred d->đ + circumflex: d + V + 9 + V + 6 (do9o6 -> d9o6 = đô) */
        if (key == '6' && rlen == 5u && !lotus_has_non_ascii(comp_after) &&
            lotus_ascii_tolower(raw_after[0]) == 'd' &&
            raw_after[2] == '9' && raw_after[4] == '6') {
            char v = lotus_ascii_tolower(raw_after[1]);
            if ((v == 'a' || v == 'e' || v == 'o') &&
                lotus_ascii_tolower(raw_after[3]) == v) {
                char fixed_vni[5] = { raw_after[0], '9', raw_after[1], '6', '\0' };
                lotus_replay_raw_keys(session, fixed_vni);
                return true;
            }
        }
        return false;
    }

    char lower_key = lotus_ascii_tolower(key);
    if (lower_key == 'f' || lower_key == 'r' || lower_key == 'x' || lower_key == 'j' || lower_key == 's') {
        /* Deferred d->đ + tone on short English-guarded bases (dadf->đà, dodf->đò, dudj->đụ; leaves dads/duds/dids/dods/deds) */
        if (lower_key != 's' && rlen == 4u && !lotus_has_non_ascii(comp_after) &&
            lotus_ascii_tolower(raw_after[0]) == 'd' &&
            lotus_ascii_tolower(raw_after[2]) == 'd' &&
            lotus_ascii_is_vn_vowel(raw_after[1]) &&
            lotus_ascii_tolower(raw_after[3]) == lower_key) {
            char fixed_df[5] = { raw_after[0], raw_after[2], raw_after[1], raw_after[3], '\0' };
            lotus_replay_raw_keys(session, fixed_df);
            return true;
        }
        /* Deferred d + o + d + e + tone -> đoe + tone (dodef -> đoè/đòe, dodes -> đóe/đóe) */
        if (rlen == 5u && !lotus_has_non_ascii(comp_after) &&
            lotus_ascii_tolower(raw_after[0]) == 'd' &&
            lotus_ascii_tolower(raw_after[1]) == 'o' &&
            lotus_ascii_tolower(raw_after[2]) == 'd' &&
            lotus_ascii_tolower(raw_after[3]) == 'e' &&
            lotus_ascii_tolower(raw_after[4]) == lower_key) {
            char fixed_de[6] = { raw_after[0], raw_after[2], raw_after[1], raw_after[3], raw_after[4], '\0' };
            lotus_replay_raw_keys(session, fixed_de);
            return true;
        }
    }
    if (lower_key != 'a' && lower_key != 'e' && lower_key != 'o' && lower_key != 'w' &&
        lower_key != 'y') {
        return false;
    }

    /* Telex interleaved d+V+d+V (dodo->đô, dede->đê, dada->đâ, doda->đoa, dudy->đuy, dudo->đuo, duda->đua) & d+V+d+w */
    if (rlen == 4u && !lotus_has_non_ascii(comp_after) &&
        lotus_ascii_tolower(raw_after[0]) == 'd' &&
        lotus_ascii_tolower(raw_after[2]) == 'd') {
        char v1 = lotus_ascii_tolower(raw_after[1]);
        if ((((lower_key == 'a' || lower_key == 'e' || lower_key == 'o') && v1 == lower_key) ||
             (v1 == 'o' && lower_key == 'a') ||
             (v1 == 'u' && (lower_key == 'y' || lower_key == 'o' || lower_key == 'a'))) &&
            lotus_ascii_tolower(raw_after[3]) == lower_key) {
            char fixed_d[5] = { raw_after[0], raw_after[2], raw_after[1], raw_after[3], '\0' };
            lotus_replay_raw_keys(session, fixed_d);
            return true;
        }
        if (lower_key == 'w' && (v1 == 'a' || v1 == 'o' || v1 == 'u') &&
            lotus_ascii_tolower(raw_after[3]) == 'w') {
            char fixed_w[5] = { raw_after[0], raw_after[2], raw_after[1], raw_after[3], '\0' };
            lotus_replay_raw_keys(session, fixed_w);
            return true;
        }
    }

    if (lower_key == 'w' || lower_key == 'y') {
        return false;
    }

    /* Fix Smart Bilingual premature restore when tone precedes deferred circumflex across coda (nguyexne->nguyễn, biexnge->biễng, buoxngo->buỗng) */
    if ((lower_key == 'e' || lower_key == 'o') && rlen >= 5u && rlen < 512u && !lotus_has_non_ascii(comp_after) &&
        lotus_ascii_tolower(raw_after[rlen - 1u]) == lower_key) {
        static const char *const kCodas[] = { "ng", "nh", "ch", "n", "m", "p", "t", "c", "i", "u" };
        for (size_t ci = 0u; ci < sizeof(kCodas) / sizeof(kCodas[0]); ++ci) {
            size_t cl = strlen(kCodas[ci]);
            if (rlen < cl + 4u) continue;
            size_t coda_pos = rlen - 1u - cl;
            bool coda_match = true;
            for (size_t j = 0u; j < cl; ++j) {
                if (lotus_ascii_tolower(raw_after[coda_pos + j]) != kCodas[ci][j]) {
                    coda_match = false;
                    break;
                }
            }
            if (!coda_match || coda_pos < 3u) continue;
            size_t tone_pos = coda_pos - 1u;
            if (lotus_telex_tone_for_key(lotus_ascii_tolower(raw_after[tone_pos])) == 0u) continue;

            size_t v_len = 0u;
            if (lower_key == 'e') {
                if (tone_pos >= 3u &&
                    lotus_ascii_tolower(raw_after[tone_pos - 3u]) == 'u' &&
                    lotus_ascii_tolower(raw_after[tone_pos - 2u]) == 'y' &&
                    lotus_ascii_tolower(raw_after[tone_pos - 1u]) == 'e') {
                    v_len = 3u;
                } else if (tone_pos >= 2u &&
                           (lotus_ascii_tolower(raw_after[tone_pos - 2u]) == 'i' ||
                            lotus_ascii_tolower(raw_after[tone_pos - 2u]) == 'y') &&
                           lotus_ascii_tolower(raw_after[tone_pos - 1u]) == 'e') {
                    v_len = 2u;
                }
            } else {
                if (tone_pos >= 2u &&
                    lotus_ascii_tolower(raw_after[tone_pos - 2u]) == 'u' &&
                    lotus_ascii_tolower(raw_after[tone_pos - 1u]) == 'o') {
                    v_len = 2u;
                }
            }
            if (v_len == 0u) continue;

            size_t onset_len = tone_pos - v_len;
            bool is_dd = (onset_len == 2u &&
                          lotus_ascii_tolower(raw_after[0]) == 'd' &&
                          lotus_ascii_tolower(raw_after[1]) == 'd');
            if (is_dd || lotus_is_valid_vn_onset_ci(raw_after, onset_len, true)) {
                char fixed_raw[512];
                size_t fi = 0u;
                for (size_t k = 0u; k < tone_pos; ++k) fixed_raw[fi++] = raw_after[k];
                fixed_raw[fi++] = raw_after[rlen - 1u];
                for (size_t k = 0u; k < cl; ++k) fixed_raw[fi++] = raw_after[coda_pos + k];
                fixed_raw[fi++] = raw_after[tone_pos];
                fixed_raw[fi] = '\0';
                lotus_replay_raw_keys(session, fixed_raw);
                return true;
            }
        }
    }

    if (rlen >= 3 && rlen < 512 && clen >= 2 &&
        lotus_ascii_tolower(raw_after[rlen - 1]) == lower_key &&
        lotus_ascii_tolower(raw_after[rlen - 3]) == lower_key &&
        lotus_ascii_tolower(comp_after[clen - 1]) == lower_key) {
        uint8_t mid_tone = lotus_telex_tone_for_key(lotus_ascii_tolower(raw_after[rlen - 2]));
        char first_l = lotus_ascii_tolower(raw_after[0]);
        bool is_non_vn_onset = ((first_l == 'p' && lotus_ascii_tolower(raw_after[1]) != 'h') ||
                                first_l == 'f' || first_l == 'j' || first_l == 'w' || first_l == 'z');
        bool has_vn_cluster =
            (lower_key == 'e' && rlen >= 4 &&
             (lotus_ascii_tolower(raw_after[rlen - 4]) == 'i' || lotus_ascii_tolower(raw_after[rlen - 4]) == 'y' ||
              (rlen >= 5 && lotus_ascii_tolower(raw_after[0]) == 'g' && lotus_ascii_tolower(raw_after[1]) == 'i') ||
              (rlen >= 5 && lotus_ascii_tolower(raw_after[0]) == 'q' && lotus_ascii_tolower(raw_after[1]) == 'u'))) ||
            (lower_key == 'o' && rlen >= 4 &&
             (lotus_ascii_tolower(raw_after[rlen - 4]) == 'u' ||
              (rlen >= 5 && lotus_ascii_tolower(raw_after[0]) == 'q' && lotus_ascii_tolower(raw_after[1]) == 'u')));
        bool is_loanword_aja_ojo = (rlen == 4 && !has_vn_cluster &&
                                    (first_l == 'm' || first_l == 'd' || first_l == 'b' ||
                                     first_l == 'r' || first_l == 's' || first_l == 'y') &&
                                    (lower_key == 'a' || lower_key == 'o'));
        bool allow_swap = !is_non_vn_onset && (
            (mid_tone == 5 && !is_loanword_aja_ojo) ||
            (mid_tone > 0 && has_vn_cluster)
        );
        if (allow_swap && lotus_active_tone_of_utf8(comp_after) == mid_tone) {
            char swapped_raw[512];
            memcpy(swapped_raw, raw_after, rlen + 1);
            char tmp = swapped_raw[rlen - 2];
            swapped_raw[rlen - 2] = swapped_raw[rlen - 1];
            swapped_raw[rlen - 1] = tmp;
            lotus_replay_raw_keys(session, swapped_raw);
            return true;
        }
    }

    return false;
}

int lotus_parse_restore_key_mode(const char *str) {
    if (!str) return LOTUS_RESTORE_KEY_ESC;
    if (lotus_contains_ci(str, "shift_backspace")) {
        return LOTUS_RESTORE_KEY_SHIFT_BACKSPACE;
    }
    if (lotus_contains_ci(str, "none")) {
        return LOTUS_RESTORE_KEY_NONE;
    }
    return LOTUS_RESTORE_KEY_ESC;
}

const char *lotus_restore_key_name(int restore_mode) {
    if (restore_mode == LOTUS_RESTORE_KEY_SHIFT_BACKSPACE) return "shift_backspace";
    if (restore_mode == LOTUS_RESTORE_KEY_NONE) return "none";
    return "esc";
}

bool lotus_should_restore_word(
    int restore_mode,
    bool is_composing,
    bool is_esc,
    bool is_backspace,
    bool shift_held
) {
    if (!is_composing) return false;
    if (restore_mode == LOTUS_RESTORE_KEY_ESC && is_esc) return true;
    if (restore_mode == LOTUS_RESTORE_KEY_SHIFT_BACKSPACE && is_backspace && shift_held) return true;
    return false;
}

bool lotus_resolve_restore_raw_word(
    lotuskey_session_t session,
    const char *raw_typed,
    char *out_raw,
    size_t out_cap
) {
    if (!out_raw || out_cap == 0) return false;
    out_raw[0] = '\0';

    const char *raw = (raw_typed && raw_typed[0] != '\0')
        ? raw_typed
        : (session ? lotuskey_get_raw_text(session) : NULL);
    if (!raw || raw[0] == '\0') return false;

    snprintf(out_raw, out_cap, "%s", raw);
    return out_raw[0] != '\0';
}

void lotus_rules_macro_load(LotusMacroTable *table, const char *filepath) {
    lotus_macro_table_load(table, filepath);
}

bool lotus_rules_macro_lookup(
    const LotusMacroTable *table,
    const char *word,
    bool auto_capitalize,
    char *out_buf,
    size_t out_cap
) {
    return lotus_macro_lookup_ex(table, word, auto_capitalize ? 1 : 0, out_buf, out_cap) != 0;
}

bool lotus_rules_macro_expand_word(
    const LotusMacroTable *table,
    bool macro_enabled,
    bool auto_capitalize,
    const char *composed_word,
    const char *raw_word,
    char *out_buf,
    size_t out_cap
) {
    if (!out_buf || out_cap == 0) return false;
    out_buf[0] = '\0';
    if (!macro_enabled || !table || table->count == 0) return false;

    int auto_cap = auto_capitalize ? 1 : 0;
    if (composed_word && composed_word[0] != '\0' &&
        lotus_macro_lookup_ex(table, composed_word, auto_cap, out_buf, out_cap)) {
        return true;
    }
    if (raw_word && raw_word[0] != '\0' &&
        (!composed_word || strcmp(composed_word, raw_word) != 0) &&
        lotus_macro_lookup_ex(table, raw_word, auto_cap, out_buf, out_cap)) {
        return true;
    }
    return false;
}

int lotus_normalize_charset_id(int charset_id) {
    switch (charset_id) {
        case LOTUS_CHARSET_TCVN3_ENUM:
        case LOTUS_CHARSET_TCVN3_CFG:
            return LOTUS_CHARSET_TCVN3_CFG;
        case LOTUS_CHARSET_COMBINING_ENUM:
        case LOTUS_CHARSET_COMBINING_CFG:
            return LOTUS_CHARSET_COMBINING_CFG;
        case LOTUS_CHARSET_VNI_WIN_ENUM:
        case LOTUS_CHARSET_VNI_WIN_CFG:
            return LOTUS_CHARSET_VNI_WIN_CFG;
        case LOTUS_CHARSET_ASCII_STRIP:
            return LOTUS_CHARSET_ASCII_STRIP;
        case LOTUS_CHARSET_UNICODE:
        default:
            return LOTUS_CHARSET_UNICODE;
    }
}

void lotus_utf8_tolower(const char *src, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!src) return;

    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    size_t len = 0;
    const char *p = src;

    while (*p && len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            out[len++] = lotus_ascii_tolower(*p++);
            continue;
        }
        size_t idx = lotus_charset_table_index_cp(cp);
        const char *rep = p;
        size_t rep_len = clen;
        if (idx < table_len) {
            size_t low_idx = idx;
            if (idx < 16) {
                low_idx = idx + 16;
            } else if (idx >= 32 && (idx % 2 == 0) && idx + 1 < table_len) {
                low_idx = idx + 1;
            }
            rep = kLotusCharsetTable[low_idx].utf8_nfc;
            rep_len = strlen(rep);
        }
        if (len + rep_len >= out_cap) break;
        memcpy(out + len, rep, rep_len);
        len += rep_len;
        p += clen;
    }
    out[len] = '\0';
}

void lotus_utf8_to_title_case(const char *src, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!src) return;

    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    size_t len = 0;
    const char *p = src;
    bool at_word_start = true;

    while (*p && len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            char c = *p++;
            if (lotus_ascii_isalpha(c)) {
                out[len++] = at_word_start ? lotus_ascii_toupper(c) : lotus_ascii_tolower(c);
                at_word_start = false;
            } else if (lotus_ascii_isdigit(c)) {
                out[len++] = c;
                at_word_start = false;
            } else {
                out[len++] = c;
                at_word_start = true;
            }
            continue;
        }

        size_t idx = lotus_charset_table_index_cp(cp);
        const char *rep = p;
        size_t rep_len = clen;
        if (idx < table_len) {
            size_t chosen = idx;
            if (at_word_start) {
                if (idx >= 16 && idx < 32) {
                    chosen = idx - 16;
                } else if (idx >= 32 && (idx % 2 == 1)) {
                    chosen = idx - 1;
                }
            } else {
                if (idx < 16) {
                    chosen = idx + 16;
                } else if (idx >= 32 && (idx % 2 == 0) && idx + 1 < table_len) {
                    chosen = idx + 1;
                }
            }
            rep = kLotusCharsetTable[chosen].utf8_nfc;
            rep_len = strlen(rep);
            at_word_start = false;
        } else {
            /* Non-ASCII Latin/Unicode letters (e.g. ï in "naïve") stay mid-word; Unicode punctuation/space breaks words */
            bool is_non_ascii_letter = (cp >= 0x00C0u && cp <= 0x02AFu && cp != 0x00D7u && cp != 0x00F7u) ||
                                       (cp >= 0x0370u && cp <= 0x1FFFu);
            at_word_start = !is_non_ascii_letter;
        }

        if (len + rep_len >= out_cap) break;
        memcpy(out + len, rep, rep_len);
        len += rep_len;
        p += clen;
    }
    out[len] = '\0';
}

static void lotus_utf8_capitalize_first_safe(const char *src, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!src || !*src) return;

    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    char stack_low[4096];
    char *heap_low = NULL;
    size_t src_len = strlen(src);
    size_t est_low = (src_len <= (SIZE_MAX - 32u) / 4u) ? (src_len * 4u + 32u) : out_cap;
    size_t low_cap = (est_low < out_cap) ? est_low : out_cap;
    char *low_buf = stack_low;
    if (low_cap > sizeof(stack_low)) {
        heap_low = (char *)malloc(low_cap);
        if (heap_low) low_buf = heap_low;
        else low_cap = sizeof(stack_low);
    }

    lotus_utf8_tolower(src, low_buf, low_cap);

    const char *p = low_buf;
    size_t len = 0;
    bool cap_next = true;

    while (*p && len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;

        if (clen == 1 && cp < 0x80u) {
            char c = *p;
            if (cap_next && c >= 'a' && c <= 'z') {
                c = lotus_ascii_toupper(c);
                cap_next = false;
            } else if (c == '.' || c == '!' || c == '?' || c == '\n' || c == '\r') {
                cap_next = true;
            } else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                cap_next = false;
            } else if (c != ' ' && c != '\t' && c != '"' && c != '\'' && c != '(' && c != '[') {
                cap_next = false;
            }
            out[len++] = c;
            p++;
            continue;
        }

        size_t cp_idx = lotus_charset_table_index_cp(cp);
        bool is_vn_letter = (cp_idx < table_len);
        bool is_unicode_letter = is_vn_letter ||
                                 (cp >= 0x00C0u && cp <= 0x02AFu && cp != 0x00D7u && cp != 0x00F7u) ||
                                 (cp >= 0x0370u && cp <= 0x1FFFu && (cp < 0x1E00u || cp <= 0x1EFFu));
        bool is_opening_punct_or_ws = (cp == 0x00A0u || cp == 0x00ABu ||
                                       (cp >= 0x2000u && cp <= 0x201Fu) ||
                                       cp == 0x2039u || cp == 0x300Cu);

        if (cap_next && is_unicode_letter) {
            char tmp_in[8] = {0};
            char tmp_up[8] = {0};
            size_t actual = 0;
            for (size_t k = 0; k < clen && p[k] && k < 7u; ++k) {
                tmp_in[k] = p[k];
                actual++;
            }
            lotus_utf8_toupper(tmp_in, tmp_up, sizeof(tmp_up));
            size_t ulen = strlen(tmp_up);
            if (ulen > 0 && len + ulen < out_cap) {
                memcpy(out + len, tmp_up, ulen);
                len += ulen;
                cap_next = false;
                p += actual;
                continue;
            }
        }

        if (len + clen >= out_cap) break;
        for (size_t k = 0; k < clen && p[k] && len + 1 < out_cap; ++k) {
            out[len++] = p[k];
        }
        if (is_unicode_letter) {
            cap_next = false;
        } else if (!is_opening_punct_or_ws) {
            cap_next = false;
        }
        p += clen;
    }
    out[len] = '\0';
    free(heap_low);
}

void lotus_convert_text_bidirectional(
    const char *src_text,
    int src_charset_id,
    int dst_charset_id,
    int case_transform,
    char *out_buf,
    size_t out_cap
) {
    if (!out_buf || out_cap == 0) return;
    out_buf[0] = '\0';
    if (!src_text || src_text[0] == '\0') return;

    int norm_src = lotus_normalize_charset_id(src_charset_id);
    int norm_dst = lotus_normalize_charset_id(dst_charset_id);

    if (norm_src == norm_dst && case_transform == LOTUS_CASE_NONE) {
        lotus_utf8_copy_safe(out_buf, out_cap, src_text, strlen(src_text));
        return;
    }

    size_t src_len = strlen(src_text);
    const size_t kMaxBidirectionalSrcBytes = 4u * 1024u * 1024u;
    if (src_len > kMaxBidirectionalSrcBytes || src_len > (SIZE_MAX - 32u) / 4u) {
        src_len = kMaxBidirectionalSrcBytes;
    }
    size_t tmp_cap = src_len * 4u + 32u;
    if (tmp_cap > 16u * 1024u * 1024u) {
        tmp_cap = 16u * 1024u * 1024u;
    }
    char stack_nfc[4096];
    char stack_cased[4096];
    char *heap_nfc = NULL;
    char *heap_cased = NULL;
    char *nfc_buf = stack_nfc;
    char *cased_buf = stack_cased;

    if (tmp_cap > sizeof(stack_nfc)) {
        heap_nfc = (char *)malloc(tmp_cap);
        if (!heap_nfc) {
            tmp_cap = sizeof(stack_nfc);
        } else {
            nfc_buf = heap_nfc;
        }
    } else {
        tmp_cap = sizeof(stack_nfc);
    }

    lotus_decode_to_unicode_nfc(src_text, norm_src, nfc_buf, tmp_cap);

    const char *final_nfc = nfc_buf;
    if (case_transform != LOTUS_CASE_NONE) {
        if (tmp_cap > sizeof(stack_cased)) {
            heap_cased = (char *)malloc(tmp_cap);
            if (heap_cased) {
                cased_buf = heap_cased;
            }
        }
        size_t cased_cap = heap_cased ? tmp_cap : sizeof(stack_cased);
        switch (case_transform) {
            case LOTUS_CASE_UPPER:
                lotus_utf8_toupper(nfc_buf, cased_buf, cased_cap);
                final_nfc = cased_buf;
                break;
            case LOTUS_CASE_LOWER:
                lotus_utf8_tolower(nfc_buf, cased_buf, cased_cap);
                final_nfc = cased_buf;
                break;
            case LOTUS_CASE_TITLE:
                lotus_utf8_to_title_case(nfc_buf, cased_buf, cased_cap);
                final_nfc = cased_buf;
                break;
            case LOTUS_CASE_CAPITALIZE_FIRST:
                lotus_utf8_capitalize_first_safe(nfc_buf, cased_buf, cased_cap);
                final_nfc = cased_buf;
                break;
            default:
                break;
        }
    }

    lotus_convert_charset(final_nfc, norm_dst, out_buf, out_cap);

    free(heap_nfc);
    free(heap_cased);
}

static bool lotus_env_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

bool lotus_env_parse_kv_line(
    const char *line,
    char *key_out,
    size_t key_cap,
    char *val_out,
    size_t val_cap
) {
    if (key_out && key_cap > 0) key_out[0] = '\0';
    if (val_out && val_cap > 0) val_out[0] = '\0';
    if (!line || !key_out || key_cap == 0 || !val_out || val_cap == 0) return false;

    const unsigned char *u = (const unsigned char *)line;
    if (u[0] == 0xEFu && u[1] == 0xBBu && u[2] == 0xBFu) {
        line += 3;
    }

    while (*line && lotus_env_is_space(*line)) {
        line++;
    }
    if (*line == '\0' || *line == '#') return false;

    const char *eq = strchr(line, '=');
    if (!eq) return false;

    const char *key_end = eq;
    while (key_end > line && lotus_env_is_space(key_end[-1])) {
        key_end--;
    }
    size_t klen = (size_t)(key_end - line);
    if (klen == 0) return false;
    if (klen >= key_cap) klen = key_cap - 1u;
    memcpy(key_out, line, klen);
    key_out[klen] = '\0';

    const char *vstart = eq + 1;
    while (*vstart && lotus_env_is_space(*vstart)) {
        vstart++;
    }
    const char *vend = vstart + strlen(vstart);
    while (vend > vstart && lotus_env_is_space(vend[-1])) {
        vend--;
    }

    if (vend - vstart >= 2 &&
        ((vstart[0] == '"' && vend[-1] == '"') ||
         (vstart[0] == '\'' && vend[-1] == '\''))) {
        char quote = vstart[0];
        vstart++;
        vend--;
        const char *qclose = NULL;
        for (const char *p = vstart; p < vend; p++) {
            if (*p == quote) {
                qclose = p;
                break;
            }
        }
        if (qclose) vend = qclose;
    } else if (vstart < vend && (vstart[0] == '"' || vstart[0] == '\'')) {
        char quote = vstart[0];
        vstart++;
        for (const char *p = vstart; p < vend; p++) {
            if (*p == quote) {
                vend = p;
                break;
            }
        }
    } else {
        for (const char *p = vstart; p < vend; p++) {
            if (*p == '#' && p > vstart && lotus_env_is_space(p[-1])) {
                vend = p;
                break;
            }
        }
        while (vend > vstart && lotus_env_is_space(vend[-1])) {
            vend--;
        }
    }

    size_t vlen = (size_t)(vend - vstart);
    if (vlen >= val_cap) vlen = val_cap - 1u;
    memcpy(val_out, vstart, vlen);
    val_out[vlen] = '\0';
    return true;
}

bool lotus_env_parse_bool(const char *val, bool default_val) {
    if (!val || val[0] == '\0') return default_val;
    if (strcmp(val, "1") == 0 || lotus_contains_ci(val, "true") || lotus_contains_ci(val, "yes") ||
        (val[0] == 'o' && (val[1] == 'n' || val[1] == 'N') && val[2] == '\0') ||
        (val[0] == 'O' && (val[1] == 'n' || val[1] == 'N') && val[2] == '\0')) {
        return true;
    }
    if (strcmp(val, "0") == 0 || lotus_contains_ci(val, "false") || lotus_contains_ci(val, "no") ||
        (lotus_ascii_tolower(val[0]) == 'o' && lotus_ascii_tolower(val[1]) == 'f' &&
         lotus_ascii_tolower(val[2]) == 'f' && val[3] == '\0')) {
        return false;
    }
    return default_val;
}

static bool lotus_ascii_streq_ci(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (lotus_ascii_tolower(*a) != lotus_ascii_tolower(*b)) return false;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static const char *lotus_hotkey_vk_name(uint32_t vk_code) {
    static char single_buf[2];
    static char fn_buf[8];
    switch (vk_code) {
        case 0x09u: return "Tab";
        case 0x0Du: return "Enter";
        case 0x20u: return "Space";
        case 0x2Du: return "Insert";
        case 0x13u: return "Pause";
        case 0xC0u: return "`";
        case 0xBAu: return ";";
        case 0xDEu: return "'";
        case 0xBFu: return "/";
        case 0xDCu: return "\\";
        case 0xDBu: return "[";
        case 0xDDu: return "]";
        case 0xBCu: return ",";
        case 0xBEu: return ".";
        case 0xBDu: return "-";
        case 0xBBu: return "=";
        default: break;
    }
    if ((vk_code >= 'A' && vk_code <= 'Z') || (vk_code >= '0' && vk_code <= '9')) {
        single_buf[0] = (char)vk_code;
        single_buf[1] = '\0';
        return single_buf;
    }
    if (vk_code >= 0x70u && vk_code <= 0x7Bu) {
        snprintf(fn_buf, sizeof(fn_buf), "F%u", (unsigned)(vk_code - 0x70u + 1u));
        return fn_buf;
    }
    return NULL;
}

static uint32_t lotus_hotkey_parse_key_token(const char *tok) {
    if (!tok || tok[0] == '\0') return 0u;
    if (lotus_ascii_streq_ci(tok, "tab")) return 0x09u;
    if (lotus_ascii_streq_ci(tok, "enter") || lotus_ascii_streq_ci(tok, "return")) return 0x0Du;
    if (lotus_ascii_streq_ci(tok, "space") || lotus_ascii_streq_ci(tok, "spc")) return 0x20u;
    if (lotus_ascii_streq_ci(tok, "insert") || lotus_ascii_streq_ci(tok, "ins")) return 0x2Du;
    if (lotus_ascii_streq_ci(tok, "pause") || lotus_ascii_streq_ci(tok, "break")) return 0x13u;

    if ((tok[0] == 'f' || tok[0] == 'F') && tok[1] >= '1' && tok[1] <= '9') {
        if (tok[2] == '\0') {
            return 0x70u + (uint32_t)(tok[1] - '1');
        }
        if (tok[1] == '1' && tok[2] >= '0' && tok[2] <= '2' && tok[3] == '\0') {
            return 0x70u + 9u + (uint32_t)(tok[2] - '0');
        }
    }

    if (tok[1] == '\0') {
        char c = tok[0];
        if (c >= 'a' && c <= 'z') return (uint32_t)lotus_ascii_toupper(c);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return (uint32_t)(unsigned char)c;
        switch (c) {
            case '`':  return 0xC0u;
            case ';':  return 0xBAu;
            case '\'': return 0xDEu;
            case '/':  return 0xBFu;
            case '\\': return 0xDCu;
            case '[':  return 0xDBu;
            case ']':  return 0xDDu;
            case ',':  return 0xBCu;
            case '.':  return 0xBEu;
            case '-':  return 0xBDu;
            case '=':  return 0xBBu;
            default:   break;
        }
    }
    return 0u;
}

static void lotus_hotkey_format_impl(uint32_t mods, uint32_t vk_code, const char *sep, char *out, size_t out_cap) {
    if (!out || out_cap == 0u) return;
    out[0] = '\0';
    const char *key_name = lotus_hotkey_vk_name(vk_code);
    if (!key_name) return;

    char buf[64];
    buf[0] = '\0';
    const char *parts[4];
    size_t count = 0u;
    if (mods & LOTUS_MOD_CTRL)  parts[count++] = "Ctrl";
    if (mods & LOTUS_MOD_ALT)   parts[count++] = "Alt";
    if (mods & LOTUS_MOD_SHIFT) parts[count++] = "Shift";
    parts[count++] = key_name;

    size_t pos = 0u;
    for (size_t i = 0u; i < count; ++i) {
        if (i > 0u) {
            int n = snprintf(buf + pos, sizeof(buf) - pos, "%s", sep);
            if (n > 0) pos += (size_t)n;
        }
        if (pos < sizeof(buf)) {
            int n = snprintf(buf + pos, sizeof(buf) - pos, "%s", parts[i]);
            if (n > 0) pos += (size_t)n;
        }
    }
    snprintf(out, out_cap, "%s", buf);
}

int lotus_parse_macro_trigger_mode(const char *str) {
    if (!str) return LOTUS_MACRO_TRIGGER_AUTO;
    if (lotus_contains_ci(str, "hotkey")) return LOTUS_MACRO_TRIGGER_HOTKEY;
    return LOTUS_MACRO_TRIGGER_AUTO;
}

const char *lotus_macro_trigger_mode_name(int mode) {
    return (mode == LOTUS_MACRO_TRIGGER_HOTKEY) ? "hotkey" : "auto";
}

void lotus_macro_hotkey_format(uint32_t mods, uint32_t vk_code, char *out, size_t out_cap) {
    lotus_hotkey_format_impl(mods & (LOTUS_MOD_CTRL | LOTUS_MOD_ALT | LOTUS_MOD_SHIFT), vk_code, "+", out, out_cap);
}

void lotus_macro_hotkey_format_display(uint32_t mods, uint32_t vk_code, char *out, size_t out_cap) {
    lotus_hotkey_format_impl(mods & (LOTUS_MOD_CTRL | LOTUS_MOD_ALT | LOTUS_MOD_SHIFT), vk_code, " + ", out, out_cap);
}

LotusHotkeyValidationStatus lotus_macro_hotkey_validate(uint32_t mods, uint32_t vk_code, bool win_held) {
    if (win_held || vk_code == 0x5Bu || vk_code == 0x5Cu) {
        return LOTUS_HOTKEY_ERR_OS_RESERVED;
    }
    if ((mods & LOTUS_MOD_ALT) && (vk_code == 0x09u || vk_code == 0x73u)) {
        return LOTUS_HOTKEY_ERR_OS_RESERVED;
    }
    if (vk_code == 0x08u || vk_code == 0x2Eu || vk_code == 0x1Bu ||
        (vk_code >= 0x21u && vk_code <= 0x28u) ||
        vk_code == 0x14u || vk_code == 0x90u || vk_code == 0x91u) {
        return LOTUS_HOTKEY_ERR_EDIT_NAV;
    }

    const uint32_t norm_mods = mods & (LOTUS_MOD_CTRL | LOTUS_MOD_ALT | LOTUS_MOD_SHIFT);
    const bool has_ctrl_or_alt = (norm_mods & (LOTUS_MOD_CTRL | LOTUS_MOD_ALT)) != 0u;
    const bool is_alnum = (vk_code >= 'A' && vk_code <= 'Z') || (vk_code >= '0' && vk_code <= '9');

    if (!has_ctrl_or_alt && is_alnum) {
        return LOTUS_HOTKEY_ERR_PLAIN_ALNUM;
    }

    const bool is_fn = (vk_code >= 0x70u && vk_code <= 0x7Bu);
    const bool is_safe_single =
        vk_code == 0x09u || vk_code == 0x0Du || vk_code == 0x20u ||
        vk_code == 0x2Du || vk_code == 0x13u || is_fn ||
        vk_code == 0xC0u || vk_code == 0xBAu || vk_code == 0xDEu ||
        vk_code == 0xBFu || vk_code == 0xDCu || vk_code == 0xDBu || vk_code == 0xDDu;

    if (!has_ctrl_or_alt && !is_safe_single) {
        return LOTUS_HOTKEY_ERR_INVALID;
    }

    if (lotus_hotkey_vk_name(vk_code) == NULL) {
        return LOTUS_HOTKEY_ERR_INVALID;
    }

    if (norm_mods == LOTUS_MOD_CTRL &&
        (vk_code == 'C' || vk_code == 'V' || vk_code == 'X' || vk_code == 'Z' || vk_code == 'A')) {
        return LOTUS_HOTKEY_WARN;
    }
    if ((norm_mods == LOTUS_MOD_SHIFT && vk_code == 0x20u) ||
        (norm_mods == LOTUS_MOD_ALT && vk_code == 'Z') ||
        (norm_mods == 0u && vk_code == 0x20u)) {
        return LOTUS_HOTKEY_WARN;
    }
    return LOTUS_HOTKEY_OK;
}

bool lotus_macro_hotkey_parse(const char *str, LotusMacroHotkey *out) {
    if (!str || !out) return false;
    uint32_t mods = 0u;
    uint32_t vk = 0u;

    char copy[96];
    snprintf(copy, sizeof(copy), "%s", str);

    size_t i = 0u;
    while (copy[i] != '\0') {
        while (copy[i] != '\0' && (copy[i] == ' ' || copy[i] == '\t' || copy[i] == '+')) i++;
        if (copy[i] == '\0') break;
        size_t start = i;
        while (copy[i] != '\0' && copy[i] != '+') i++;
        size_t end = i;
        while (end > start && (copy[end - 1u] == ' ' || copy[end - 1u] == '\t')) end--;

        char tok[32];
        size_t tlen = end - start;
        if (tlen >= sizeof(tok)) tlen = sizeof(tok) - 1u;
        memcpy(tok, copy + start, tlen);
        tok[tlen] = '\0';

        if (lotus_ascii_streq_ci(tok, "ctrl") || lotus_ascii_streq_ci(tok, "control")) {
            mods |= LOTUS_MOD_CTRL;
        } else if (lotus_ascii_streq_ci(tok, "alt")) {
            mods |= LOTUS_MOD_ALT;
        } else if (lotus_ascii_streq_ci(tok, "shift")) {
            mods |= LOTUS_MOD_SHIFT;
        } else if (lotus_ascii_streq_ci(tok, "win") || lotus_ascii_streq_ci(tok, "meta") || lotus_ascii_streq_ci(tok, "super")) {
            return false;
        } else {
            uint32_t parsed_vk = lotus_hotkey_parse_key_token(tok);
            if (parsed_vk == 0u || vk != 0u) return false;
            vk = parsed_vk;
        }
    }

    if (vk == 0u) return false;
    LotusHotkeyValidationStatus st = lotus_macro_hotkey_validate(mods, vk, false);
    if (st != LOTUS_HOTKEY_OK && st != LOTUS_HOTKEY_WARN) return false;

    out->mods = mods;
    out->vk_code = vk;
    lotus_macro_hotkey_format(mods, vk, out->canonical, sizeof(out->canonical));
    return out->canonical[0] != '\0';
}

bool lotus_macro_hotkey_matches(
    const LotusMacroHotkey *hk,
    uint32_t vk_code,
    bool ctrl_held,
    bool alt_held,
    bool shift_held,
    bool win_held
) {
    if (!hk || hk->vk_code == 0u || win_held) return false;
    uint32_t ev_mods = 0u;
    if (ctrl_held)  ev_mods |= LOTUS_MOD_CTRL;
    if (alt_held)   ev_mods |= LOTUS_MOD_ALT;
    if (shift_held) ev_mods |= LOTUS_MOD_SHIFT;
    return hk->mods == ev_mods && hk->vk_code == vk_code;
}
