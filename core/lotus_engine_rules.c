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

static inline char lotus_ascii_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline char lotus_ascii_toupper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
}

static inline bool lotus_ascii_isalpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static inline bool lotus_ascii_isdigit(char c) {
    return (c >= '0' && c <= '9');
}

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

static size_t lotus_safe_utf8_clen(const char *p) {
    size_t expected = lotus_utf8_seq_len((unsigned char)*p);
    size_t actual = 0;
    while (actual < expected && p[actual] != '\0') {
        actual++;
    }
    return actual > 0 ? actual : 1;
}

static size_t lotus_find_charset_table_idx(const char *utf8_ch, size_t clen) {
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    for (size_t i = 0; i < table_len; i++) {
        const char *nfc = kLotusCharsetTable[i].utf8_nfc;
        if (strlen(nfc) == clen && strncmp(utf8_ch, nfc, clen) == 0) {
            return i;
        }
    }
    return table_len;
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

char lotus_translate_vni_digit_for_hybrid(const char *composing_utf8, char key) {
    switch (key) {
        case '1': return 's';
        case '2': return 'f';
        case '3': return 'r';
        case '4': return 'x';
        case '5': return 'j';
        case '7':
        case '8': return 'w';
        case '9': return 'd';
        case '0': return 'z';
        case '6': {
            if (!composing_utf8) return 0;
            const size_t map_len = sizeof(kLotusVnUtf8Map) / sizeof(kLotusVnUtf8Map[0]);
            char chosen = 0;
            for (const char *p = composing_utf8; *p; ) {
                size_t clen = lotus_safe_utf8_clen(p);
                if (clen == 1) {
                    char lower = lotus_ascii_tolower(*p);
                    if (lower == 'a' || lower == 'e' || lower == 'o') {
                        chosen = lower;
                    }
                } else {
                    for (size_t i = 0; i < map_len; i++) {
                        if ((strlen(kLotusVnUtf8Map[i].lower_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].lower_utf8, clen) == 0) ||
                            (strlen(kLotusVnUtf8Map[i].upper_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].upper_utf8, clen) == 0)) {
                            char b = kLotusVnUtf8Map[i].lower_base;
                            if (b == 'a' || b == 'e' || b == 'o') {
                                chosen = b;
                            }
                            break;
                        }
                    }
                }
                p += clen;
            }
            return chosen;
        }
        default:
            return 0;
    }
}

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
    while (common > 0 && ((unsigned char)b[common] & 0xC0) == 0x80) {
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
    const size_t map_len = sizeof(kLotusVnUtf8Map) / sizeof(kLotusVnUtf8Map[0]);
    const char *p = utf8_str;
    while (*p) {
        size_t clen = lotus_safe_utf8_clen(p);
        if (clen > 1) {
            for (size_t i = 0; i < map_len; i++) {
                if ((strlen(kLotusVnUtf8Map[i].lower_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].lower_utf8, clen) == 0) ||
                    (strlen(kLotusVnUtf8Map[i].upper_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].upper_utf8, clen) == 0)) {
                    if (kLotusVnUtf8Map[i].tone > 0) {
                        return kLotusVnUtf8Map[i].tone;
                    }
                }
            }
        }
        p += clen;
    }
    return 0;
}

void lotus_raw_keys_for_utf8(const char *utf8_str, bool is_vni, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!utf8_str) return;

    const size_t map_len = sizeof(kLotusVnUtf8Map) / sizeof(kLotusVnUtf8Map[0]);
    size_t len = 0;
    char tone_char = 0;
    const char *p = utf8_str;

    while (*p && len + 1 < out_cap) {
        size_t clen = lotus_safe_utf8_clen(p);
        if (clen == 1) {
            out[len++] = *p++;
            continue;
        }
        bool matched = false;
        for (size_t i = 0; i < map_len; i++) {
            bool is_lower = (strlen(kLotusVnUtf8Map[i].lower_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].lower_utf8, clen) == 0);
            bool is_upper = !is_lower && (strlen(kLotusVnUtf8Map[i].upper_utf8) == clen && strncmp(p, kLotusVnUtf8Map[i].upper_utf8, clen) == 0);
            if (is_lower || is_upper) {
                char base = is_upper ? kLotusVnUtf8Map[i].upper_base : kLotusVnUtf8Map[i].lower_base;
                out[len++] = base;
                if (len + 1 < out_cap) {
                    switch (kLotusVnUtf8Map[i].mod) {
                        case 1:
                            out[len++] = is_vni ? '9' : (is_upper ? 'D' : 'd');
                            break;
                        case 2:
                            out[len++] = is_vni ? '6' : kLotusVnUtf8Map[i].lower_base;
                            break;
                        case 3:
                            out[len++] = is_vni ? '8' : 'w';
                            break;
                        case 4:
                            if ((base == 'o' || base == 'O') && len >= 3 &&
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
                if (kLotusVnUtf8Map[i].tone > 0 && kLotusVnUtf8Map[i].tone <= 5) {
                    tone_char = is_vni ? "021345"[kLotusVnUtf8Map[i].tone] : "0fsrxj"[kLotusVnUtf8Map[i].tone];
                }
                matched = true;
                break;
            }
        }
        if (!matched) {
            for (size_t k = 0; k < clen && p[k] && len + 1 < out_cap; k++) {
                out[len++] = p[k];
            }
        }
        p += clen;
    }

    if (tone_char != 0 && len + 1 < out_cap) {
        out[len++] = tone_char;
    }
    out[len] = '\0';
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
    if (lotuskey_is_composing(session)) return false;
    if (key != 'w' && key != 'W') return false;

    lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
    if (!w2u_enabled) {
        lotuskey_feed_char(session, (uint32_t)(unsigned char)key);
    }
    return true;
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

    if (*last_bracket_key == key && lotuskey_is_composing(session)) {
        *last_bracket_key = 0;
        lotus_backspace_composing_session(session, false, out_replayed);
        return LOTUS_BRACKET_REVERT_COMMIT;
    }

    *last_bracket_key = key;
    char base_vowel = (key == '[') ? 'o' : ((key == ']') ? 'u' : ((key == '{') ? 'O' : 'U'));
    char horn_key = (key == '[' || key == ']') ? 'w' : 'W';
    lotuskey_feed_char(session, (uint32_t)(unsigned char)base_vowel);
    lotuskey_feed_char(session, (uint32_t)(unsigned char)horn_key);
    return LOTUS_BRACKET_TRANSFORMED;
}

bool lotus_apply_telex_pre_feed_correction(
    lotuskey_session_t session,
    int input_method_mode,
    bool replayed_after_backspace,
    char key
) {
    if (!session || lotus_is_vni_input_method(input_method_mode) || !lotuskey_is_composing(session)) {
        return false;
    }

    char lower_key = lotus_ascii_tolower(key);
    uint8_t key_tone = lotus_telex_tone_for_key(lower_key);
    const char *raw_before = lotuskey_get_raw_text(session);
    const char *comp_before = lotuskey_get_composing_text(session);
    if (key_tone == 0 || !raw_before || !comp_before || !lotus_has_non_ascii(comp_before)) {
        return false;
    }

    size_t rlen = strlen(raw_before);
    size_t clen = strlen(comp_before);
    uint8_t active_tone = lotus_active_tone_of_utf8(comp_before);

    if (replayed_after_backspace &&
        active_tone == key_tone && rlen > 0 && lotus_ascii_tolower(raw_before[rlen - 1]) != lower_key) {
        char canon_raw[1024];
        lotus_raw_keys_for_utf8(comp_before, false, canon_raw, sizeof(canon_raw));
        lotus_replay_raw_keys(session, canon_raw);
        return true;
    }

    if ((key_tone == 2 || key_tone == 5) && active_tone == 0 && rlen >= 3 && clen >= 3 && rlen < 512) {
        char last_r = lotus_ascii_tolower(raw_before[rlen - 1]);
        char prev_c = lotus_ascii_tolower(comp_before[clen - 2]);
        if ((last_r == 'f' || last_r == 'r' || last_r == 'x') &&
            lotus_ascii_tolower(comp_before[clen - 1]) == last_r &&
            (prev_c == 't' || prev_c == 'c' || prev_c == 'p' || prev_c == 'h')) {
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
    if (!session || lotus_is_vni_input_method(input_method_mode) || !lotuskey_is_composing(session)) {
        return false;
    }

    char lower_key = lotus_ascii_tolower(key);
    if (lower_key != 'a' && lower_key != 'e' && lower_key != 'o') {
        return false;
    }

    const char *raw_after = lotuskey_get_raw_text(session);
    const char *comp_after = lotuskey_get_composing_text(session);
    if (!raw_after || !comp_after) {
        return false;
    }

    size_t rlen = strlen(raw_after);
    size_t clen = strlen(comp_after);
    if (rlen >= 3 && rlen < 512 && clen >= 2 &&
        lotus_ascii_tolower(raw_after[rlen - 1]) == lower_key &&
        lotus_ascii_tolower(raw_after[rlen - 3]) == lower_key &&
        lotus_ascii_tolower(comp_after[clen - 1]) == lower_key) {
        uint8_t mid_tone = lotus_telex_tone_for_key(lotus_ascii_tolower(raw_after[rlen - 2]));
        bool allow_swap = (mid_tone == 5) ||
            (mid_tone > 0 && lower_key == 'e' && rlen >= 4 &&
             (lotus_ascii_tolower(raw_after[rlen - 4]) == 'i' || lotus_ascii_tolower(raw_after[rlen - 4]) == 'y') &&
             lotus_ascii_tolower(raw_after[0]) != 'p') ||
            (mid_tone > 0 && lower_key == 'o' && rlen >= 4 &&
             lotus_ascii_tolower(raw_after[rlen - 4]) == 'u');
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
        size_t clen = lotus_safe_utf8_clen(p);
        if (clen == 1) {
            out[len++] = lotus_ascii_tolower(*p++);
            continue;
        }
        size_t idx = lotus_find_charset_table_idx(p, clen);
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
        size_t clen = lotus_safe_utf8_clen(p);
        if (clen == 1) {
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

        size_t idx = lotus_find_charset_table_idx(p, clen);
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
            at_word_start = true;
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
    if (!src || src[0] == '\0') return;

    size_t clen = lotus_safe_utf8_clen(src);
    char first_ch[8] = {0};
    char first_up[8] = {0};
    for (size_t k = 0; k < clen && k < sizeof(first_ch) - 1; k++) {
        first_ch[k] = src[k];
    }
    lotus_utf8_toupper(first_ch, first_up, sizeof(first_up));
    snprintf(out, out_cap, "%s%s", first_up, src + clen);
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
        snprintf(out_buf, out_cap, "%s", src_text);
        return;
    }

    size_t src_len = strlen(src_text);
    size_t tmp_cap = src_len * 4 + 32;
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
