/*
 * LotusKey Shared Engine Rules Unit Tests (Pure C99)
 *
 * Build & run (Windows MinGW-w64):
 *   gcc -std=c99 -O2 -Wall -Wextra -DLOTUSKEY_STATIC -Iinclude -Icore \
 *       tests/test_engine_rules.c core/lotus_engine_rules.c src/capi/lotuskey_capi.c \
 *       -o test_engine_rules.exe && test_engine_rules.exe
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "lotuskey.h"
#include "lotus_charset.h"
#include "lotus_engine_rules.h"

static int g_pass = 0;
static int g_fail = 0;

static void expect_true(const char *name, bool cond) {
    if (cond) {
        printf("  [PASS] %s\n", name);
        g_pass++;
    } else {
        printf("  [FAIL] %s (expected true, got false)\n", name);
        g_fail++;
    }
}

static void expect_int_eq(const char *name, int expected, int actual) {
    if (expected == actual) {
        printf("  [PASS] %s (%d)\n", name, actual);
        g_pass++;
    } else {
        printf("  [FAIL] %s: expected=%d got=%d\n", name, expected, actual);
        g_fail++;
    }
}

static void expect_char_eq(const char *name, char expected, char actual) {
    if (expected == actual) {
        printf("  [PASS] %s ('%c')\n", name, actual ? actual : '0');
        g_pass++;
    } else {
        printf("  [FAIL] %s: expected=0x%02x('%c') got=0x%02x('%c')\n",
               name, (unsigned char)expected, expected ? expected : '0',
               (unsigned char)actual, actual ? actual : '0');
        g_fail++;
    }
}

static void expect_str_eq(const char *name, const char *expected, const char *actual) {
    const char *e = expected ? expected : "(null)";
    const char *a = actual ? actual : "(null)";
    if (strcmp(e, a) == 0) {
        printf("  [PASS] %s => '%s'\n", name, a);
        g_pass++;
    } else {
        printf("  [FAIL] %s: expected='%s' got='%s'\n", name, e, a);
        g_fail++;
    }
}

static void feed_typing_sequence_ex(
    lotuskey_session_t session,
    int input_method_mode,
    bool w2u_enabled,
    bool bracket_enabled,
    bool quick_telex_enabled,
    const char *keys,
    char *raw_typed_out,
    size_t raw_cap,
    char *committed_out,
    size_t committed_cap
) {
    size_t raw_len = 0;
    char last_bracket = 0;
    bool replayed = false;
    if (raw_typed_out && raw_cap > 0) raw_typed_out[0] = '\0';
    if (committed_out && committed_cap > 0) committed_out[0] = '\0';

    lotuskey_reset_session(session);
    lotuskey_set_input_method(session, lotus_resolve_effective_input_method(input_method_mode));

    for (size_t i = 0; keys[i] != '\0'; i++) {
        char ch = keys[i];
        LotusBracketAction br = lotus_apply_bracket_transform(
            session, input_method_mode, bracket_enabled, ch, &last_bracket, &replayed
        );
        if (br == LOTUS_BRACKET_REVERT_COMMIT) {
            lotus_raw_buffer_pop(raw_typed_out, &raw_len);
            const char *rem = lotuskey_get_composing_text(session);
            if (committed_out && committed_cap > 0) {
                snprintf(committed_out, committed_cap, "%s%c", rem ? rem : "", ch);
            }
            lotuskey_reset_session(session);
            continue;
        }
        if (br == LOTUS_BRACKET_TRANSFORMED) {
            lotus_raw_buffer_append(raw_typed_out, &raw_len, raw_cap, ch);
            continue;
        }

        if (lotus_apply_initial_w_rule(session, input_method_mode, w2u_enabled, ch)) {
            lotus_raw_buffer_append(raw_typed_out, &raw_len, raw_cap, ch);
            continue;
        }

        bool hybrid_commit = false;
        if (lotus_apply_hybrid_vni_digit(session, input_method_mode, ch, &hybrid_commit)) {
            if (hybrid_commit) {
                const char *rem = lotuskey_get_composing_text(session);
                if (committed_out && committed_cap > 0) {
                    snprintf(committed_out, committed_cap, "%s%c", rem ? rem : "", ch);
                }
                lotuskey_reset_session(session);
                raw_len = 0;
                if (raw_typed_out && raw_cap > 0) raw_typed_out[0] = '\0';
            } else {
                lotus_raw_buffer_append(raw_typed_out, &raw_len, raw_cap, ch);
            }
            replayed = false;
            continue;
        }

        char eff = ch;
        bool is_word = false;
        lotus_prepare_typing_key(
            input_method_mode,
            lotuskey_get_composing_text(session),
            lotuskey_is_composing(session),
            ch,
            &eff,
            &is_word
        );

        if (!is_word) {
            if (lotuskey_is_composing(session)) {
                lotuskey_commit_word(session);
                const char *last = lotuskey_get_last_text(session);
                if (committed_out && committed_cap > 0) {
                    snprintf(committed_out, committed_cap, "%s%c", last ? last : "", eff);
                }
                lotuskey_reset_session(session);
            } else if (committed_out && committed_cap > 0) {
                size_t clen = strlen(committed_out);
                if (clen + 1 < committed_cap) {
                    committed_out[clen] = eff;
                    committed_out[clen + 1] = '\0';
                }
            }
            continue;
        }

        char raw_before[512];
        if (raw_typed_out && raw_len < sizeof(raw_before)) {
            memcpy(raw_before, raw_typed_out, raw_len);
            raw_before[raw_len] = '\0';
        } else {
            raw_before[0] = '\0';
        }
        lotus_raw_buffer_append(raw_typed_out, &raw_len, raw_cap, ch);
        if (!lotus_apply_quick_telex(session, input_method_mode, quick_telex_enabled, raw_before, eff) &&
            !lotus_apply_telex_pre_feed_correction(session, input_method_mode, replayed, eff)) {
            lotuskey_feed_char(session, (uint32_t)(unsigned char)eff);
            lotus_apply_telex_post_feed_correction(session, input_method_mode, eff);
        }
        replayed = false;
    }
}

static void feed_typing_sequence(
    lotuskey_session_t session,
    int input_method_mode,
    bool w2u_enabled,
    bool bracket_enabled,
    const char *keys,
    char *raw_typed_out,
    size_t raw_cap,
    char *committed_out,
    size_t committed_cap
) {
    feed_typing_sequence_ex(
        session, input_method_mode, w2u_enabled, bracket_enabled, false,
        keys, raw_typed_out, raw_cap, committed_out, committed_cap
    );
}

static void test_input_methods_and_hybrid(void) {
    printf("\n--- Input Method Modes & Telex+VNI Hybrid ---\n");
    expect_int_eq("LOTUS_IM_TELEX == 0", 0, LOTUS_IM_TELEX);
    expect_int_eq("LOTUS_IM_VNI == 1", 1, LOTUS_IM_VNI);
    expect_int_eq("LOTUS_IM_TELEX_VNI == 2", 2, LOTUS_IM_TELEX_VNI);

    expect_int_eq("resolve(TELEX)", LOTUSKEY_INPUT_TELEX, (int)lotus_resolve_effective_input_method(LOTUS_IM_TELEX));
    expect_int_eq("resolve(VNI)", LOTUSKEY_INPUT_VNI, (int)lotus_resolve_effective_input_method(LOTUS_IM_VNI));
    expect_int_eq("resolve(TELEX_VNI)", LOTUSKEY_INPUT_TELEX, (int)lotus_resolve_effective_input_method(LOTUS_IM_TELEX_VNI));

    expect_int_eq("parse('telex_vni')", LOTUS_IM_TELEX_VNI, lotus_parse_input_method_mode("INPUT_METHOD=\"telex_vni\""));
    expect_int_eq("parse('TELEX+VNI')", LOTUS_IM_TELEX_VNI, lotus_parse_input_method_mode("Telex+VNI"));
    expect_int_eq("parse('vni')", LOTUS_IM_VNI, lotus_parse_input_method_mode("INPUT_METHOD=\"VNI\""));
    expect_int_eq("parse('telex')", LOTUS_IM_TELEX, lotus_parse_input_method_mode("INPUT_METHOD=\"telex\""));

    expect_str_eq("label(TELEX)", "Telex", lotus_input_method_label(LOTUS_IM_TELEX));
    expect_str_eq("label(VNI)", "VNI", lotus_input_method_label(LOTUS_IM_VNI));
    expect_str_eq("label(TELEX_VNI)", "Telex+VNI", lotus_input_method_label(LOTUS_IM_TELEX_VNI));

    expect_char_eq("hybrid '1' -> 's'", 's', lotus_translate_vni_digit_for_hybrid("ta", '1'));
    expect_char_eq("hybrid '2' -> 'f'", 'f', lotus_translate_vni_digit_for_hybrid("ta", '2'));
    expect_char_eq("hybrid '3' -> 'r'", 'r', lotus_translate_vni_digit_for_hybrid("ta", '3'));
    expect_char_eq("hybrid '4' -> 'x'", 'x', lotus_translate_vni_digit_for_hybrid("ta", '4'));
    expect_char_eq("hybrid '5' -> 'j'", 'j', lotus_translate_vni_digit_for_hybrid("ta", '5'));
    expect_char_eq("hybrid '7' -> 'w'", 'w', lotus_translate_vni_digit_for_hybrid("uo", '7'));
    expect_char_eq("hybrid '8' -> 'w'", 'w', lotus_translate_vni_digit_for_hybrid("a", '8'));
    expect_char_eq("hybrid '9' -> 'd'", 'd', lotus_translate_vni_digit_for_hybrid("d", '9'));
    expect_char_eq("hybrid '0' -> 'z'", 'z', lotus_translate_vni_digit_for_hybrid("tá", '0'));
    expect_char_eq("hybrid '6' on 'tie' -> 'e'", 'e', lotus_translate_vni_digit_for_hybrid("tie", '6'));
    expect_char_eq("hybrid '6' on 'cô' -> 'o'", 'o', lotus_translate_vni_digit_for_hybrid("c\xc3\xb4", '6'));
    expect_char_eq("hybrid '6' on 'bi' -> 0", 0, lotus_translate_vni_digit_for_hybrid("bi", '6'));

    lotuskey_session_t s = lotuskey_create_session();
    lotuskey_set_grammar_profile(s, LOTUSKEY_GRAMMAR_SEN_FLEX);
    lotuskey_set_smart_bilingual(s, false);
    lotuskey_set_modern_orthography(s, true);

    char raw[128], comm[128];

    /* Telex session */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "tieengs", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'tieengs' -> tiếng", "ti\xe1\xba\xbf" "ng", lotuskey_get_composing_text(s));

    /* VNI session */
    feed_typing_sequence(s, LOTUS_IM_VNI, true, true, "vie65t", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("VNI 'vie65t' -> việt", "vi\xe1\xbb\x87" "t", lotuskey_get_composing_text(s));

    /* Telex+VNI Hybrid: VNI digits inside Telex session */
    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "tie61ng", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid 'tie61ng' -> tiếng", "ti\xe1\xba\xbf" "ng", lotuskey_get_composing_text(s));
    expect_str_eq("Hybrid raw_typed 'tie61ng'", "tie61ng", raw);

    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "d9uwowc5", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid mixed 'd9uwowc5' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    /* Non-vowel '6' in Telex+VNI should NOT turn into word char */
    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "b6", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid 'b6' commits 'b6'", "b6", comm);

    /* Delayed Telex/Hybrid trailing 'd' -> 'đ' */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "duocwjd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'duocwjd' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "duocwdj", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'duocwdj' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "duocjdw", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'duocjdw' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "duocdwj", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'duocdwj' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "duongwfd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'duongwfd' -> đường", "\xc4\x91\xc6\xb0\xe1\xbb\x9d" "ng", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dangfd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'dangfd' -> đàng", "\xc4\x91\xc3\xa0" "ng", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dinhsd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'dinhsd' -> đính", "\xc4\x91\xc3\xad" "nh", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "deensd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'deensd' -> đến", "\xc4\x91\xe1\xba\xbf" "n", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dungsd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'dungsd' -> đúng", "\xc4\x91\xc3\xba" "ng", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dasd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'dasd' -> đá", "\xc4\x91\xc3\xa1", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "Duocwjd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'Duocwjd' -> Được", "\xc4\x90\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "DUOCWJD", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'DUOCWJD' -> ĐƯỢC", "\xc4\x90\xc6\xaf\xe1\xbb\xa2" "C", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "duocw59", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid 'duocw59' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "duocwj9", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid 'duocwj9' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX_VNI, true, true, "duoc75d", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Hybrid 'duoc75d' -> được", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", lotuskey_get_composing_text(s));

    /* English words and 'ddd' undo must remain intact */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dad", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("English 'dad' preserved", "dad", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "did", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("English 'did' preserved", "did", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dead", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("English 'dead' preserved", "dead", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "dandy", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("English 'dandy' preserved", "dandy", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "depend", raw, sizeof(raw), comm, sizeof(comm));
    expect_true("Non-syllable 'depend' trailing 'd' does NOT convert 'd' to 'đ'",
                strncmp(lotuskey_get_composing_text(s), "\xc4\x91", 2) != 0);

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "diamond", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("English 'diamond' preserved", "diamond", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "download", raw, sizeof(raw), comm, sizeof(comm));
    expect_true("Non-syllable 'download' trailing 'd' does NOT convert 'd' to 'đ'",
                strncmp(lotuskey_get_composing_text(s), "\xc4\x91", 2) != 0);

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "ddd", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("Telex 'ddd' undo -> 'dd'", "dd", lotuskey_get_composing_text(s));

    lotuskey_destroy_session(s);
}

static void test_w2u_and_brackets(void) {
    printf("\n--- Shorthand: w -> ư & [ ] -> ơ ư ---\n");
    lotuskey_session_t s = lotuskey_create_session();
    lotuskey_set_grammar_profile(s, LOTUSKEY_GRAMMAR_SEN_FLEX);
    lotuskey_set_smart_bilingual(s, false);

    char raw[128], comm[128];

    /* w2u enabled */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "w", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("w2u=true 'w' -> ư", "\xc6\xb0", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "W", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("w2u=true 'W' -> Ư", "\xc6\xaf", lotuskey_get_composing_text(s));

    /* w2u disabled */
    feed_typing_sequence(s, LOTUS_IM_TELEX, false, true, "water", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("w2u=false 'water' -> water", "water", lotuskey_get_composing_text(s));
    expect_str_eq("w2u=false raw_typed 'water'", "water", raw);

    feed_typing_sequence(s, LOTUS_IM_TELEX, false, true, "Window", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("w2u=false 'Window' -> Window", "Window", lotuskey_get_composing_text(s));

    /* Bracket transforms: [ -> ơ, ] -> ư, { -> Ơ, } -> Ư */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "[", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket '[' -> ơ", "\xc6\xa1", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "]", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket ']' -> ư", "\xc6\xb0", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "{", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket '{' -> Ơ", "\xc6\xa0", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "}", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket '}' -> Ư", "\xc6\xaf", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "h[n", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket 'h[n' -> hơn", "h\xc6\xa1" "n", lotuskey_get_composing_text(s));

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "t]s", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket 't]s' -> tứ", "t\xe1\xbb\xa9", lotuskey_get_composing_text(s));

    /* Double bracket revert: [[ -> [ and h[[ -> h[ */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "[[", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("double bracket '[[' -> '['", "[", comm);

    feed_typing_sequence(s, LOTUS_IM_TELEX, true, true, "h[[", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("double bracket 'h[[' -> 'h['", "h[", comm);

    /* Disabled bracket_transform treats '[' as punctuation commit */
    feed_typing_sequence(s, LOTUS_IM_TELEX, true, false, "a[", raw, sizeof(raw), comm, sizeof(comm));
    expect_str_eq("bracket_transform=false 'a[' -> 'a['", "a[", comm);

    lotuskey_destroy_session(s);
}

static void test_raw_keys_and_utf8_helpers(void) {
    printf("\n--- lotus_raw_keys_for_utf8 & lotus_has_non_ascii ---\n");
    expect_true("has_non_ascii('hello') == false", !lotus_has_non_ascii("hello"));
    expect_true("has_non_ascii('') == false", !lotus_has_non_ascii(""));
    expect_true("has_non_ascii(NULL) == false", !lotus_has_non_ascii(NULL));
    expect_true("has_non_ascii('tiếng') == true", lotus_has_non_ascii("ti\xe1\xba\xbf" "ng"));
    expect_true("has_non_ascii('đ') == true", lotus_has_non_ascii("\xc4\x91"));

    expect_int_eq("codepoint_count('tiếng')", 5, (int)lotus_utf8_codepoint_count("ti\xe1\xba\xbf" "ng"));
    expect_int_eq("active_tone('tiếng') == 2 (sắc)", 2, (int)lotus_active_tone_of_utf8("ti\xe1\xba\xbf" "ng"));
    expect_int_eq("active_tone('việt') == 5 (nặng)", 5, (int)lotus_active_tone_of_utf8("vi\xe1\xbb\x87" "t"));
    expect_int_eq("active_tone('abc') == 0", 0, (int)lotus_active_tone_of_utf8("abc"));

    char raw[256];
    lotus_raw_keys_for_utf8("ti\xe1\xba\xbf" "ng", false, raw, sizeof(raw));
    expect_str_eq("raw_keys Telex 'tiếng'", "tieengs", raw);

    lotus_raw_keys_for_utf8("ti\xe1\xba\xbf" "ng", true, raw, sizeof(raw));
    expect_str_eq("raw_keys VNI 'tiếng'", "tie6ng1", raw);

    lotus_raw_keys_for_utf8("\xc6\xb0\xe1\xbb\x9b" "c", false, raw, sizeof(raw));
    expect_str_eq("raw_keys Telex 'ước'", "uowcs", raw);

    lotus_raw_keys_for_utf8("\xc6\xb0\xe1\xbb\x9b" "c", true, raw, sizeof(raw));
    expect_str_eq("raw_keys VNI 'ước'", "uo7c1", raw);

    lotus_raw_keys_for_utf8("\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", false, raw, sizeof(raw));
    expect_str_eq("raw_keys Telex 'được'", "dduowcj", raw);

    lotus_raw_keys_for_utf8("ascii", false, raw, sizeof(raw));
    expect_str_eq("raw_keys ASCII 'ascii'", "ascii", raw);

    /* 't'(1) + 'i'(1) + 'ế'(3) + 'n'(1) = 6 shared bytes */
    expect_int_eq("common_prefix_bytes('tiếng','tiến')", 6,
                  (int)lotus_utf8_common_prefix_bytes("ti\xe1\xba\xbf" "ng", "ti\xe1\xba\xbf" "n"));
    /* 'á' (C3 A1) vs 'à' (C3 A0) shares byte 0xC3 only -> must align back to 0! */
    expect_int_eq("common_prefix_bytes UTF-8 boundary ('á','à') == 0", 0,
                  (int)lotus_utf8_common_prefix_bytes("\xc3\xa1", "\xc3\xa0"));

    /* Backspace session helper on 'hơ' reverts back to 'h', and 'tiếng' -> 'tiến' */
    {
        lotuskey_session_t s = lotuskey_create_session();
        bool replayed = false;
        lotuskey_feed_char(s, 'h');
        lotuskey_feed_char(s, 'o');
        lotuskey_feed_char(s, 'w');
        expect_true("backspace_composing_session('hơ') still composing",
                    lotus_backspace_composing_session(s, false, &replayed));
        expect_str_eq("after BS on 'hơ' -> 'h'", "h", lotuskey_get_composing_text(s));
        expect_true("after BS on 'hơ' triggers replay", replayed);

        lotuskey_reset_session(s);
        const char *tieengs = "tieengs";
        for (size_t i = 0; tieengs[i]; i++) {
            lotuskey_feed_char(s, (uint32_t)(unsigned char)tieengs[i]);
        }
        expect_true("backspace_composing_session('tiếng') still composing",
                    lotus_backspace_composing_session(s, false, &replayed));
        expect_int_eq("after BS on 'tiếng' codepoint count == 4", 4,
                      (int)lotus_utf8_codepoint_count(lotuskey_get_composing_text(s)));
        lotuskey_destroy_session(s);
    }
}

static void test_word_restore_policy(void) {
    printf("\n--- Word Restore Policy (Esc / Shift+Backspace / None) ---\n");
    expect_int_eq("parse_restore('esc')", LOTUS_RESTORE_KEY_ESC, lotus_parse_restore_key_mode("esc"));
    expect_int_eq("parse_restore('shift_backspace')", LOTUS_RESTORE_KEY_SHIFT_BACKSPACE,
                  lotus_parse_restore_key_mode("RESTORE_KEY=\"shift_backspace\""));
    expect_int_eq("parse_restore('None')", LOTUS_RESTORE_KEY_NONE, lotus_parse_restore_key_mode("None"));

    expect_true("ESC mode + composing + esc -> true",
                lotus_should_restore_word(LOTUS_RESTORE_KEY_ESC, true, true, false, false));
    expect_true("ESC mode + NOT composing + esc -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_ESC, false, true, false, false));
    expect_true("ESC mode + composing + Shift+BS -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_ESC, true, false, true, true));

    expect_true("Shift+BS mode + composing + Shift+BS -> true",
                lotus_should_restore_word(LOTUS_RESTORE_KEY_SHIFT_BACKSPACE, true, false, true, true));
    expect_true("Shift+BS mode + composing + plain BS -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_SHIFT_BACKSPACE, true, false, true, false));
    expect_true("Shift+BS mode + composing + esc -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_SHIFT_BACKSPACE, true, true, false, false));

    expect_true("None mode + esc -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_NONE, true, true, false, false));
    expect_true("None mode + Shift+BS -> false",
                !lotus_should_restore_word(LOTUS_RESTORE_KEY_NONE, true, false, true, true));

    lotuskey_session_t s = lotuskey_create_session();
    lotuskey_feed_char(s, 'w');
    lotuskey_feed_char(s, 'w');
    lotuskey_feed_char(s, 'a');
    char restored[128];
    expect_true("resolve_restore prefers raw_typed ('wa' over 'wwa')",
                lotus_resolve_restore_raw_word(s, "wa", restored, sizeof(restored)));
    expect_str_eq("restored raw_typed == 'wa'", "wa", restored);

    expect_true("resolve_restore falls back to session raw",
                lotus_resolve_restore_raw_word(s, "", restored, sizeof(restored)));
    expect_str_eq("restored fallback == 'wwa'", "wwa", restored);
    lotuskey_destroy_session(s);
}

static void test_macro_lookup(void) {
    printf("\n--- Macro Lookup (exact, ALL CAPS, Title Case, disabled auto-cap) ---\n");
    LotusMacroTable tbl;
    memset(&tbl, 0, sizeof(tbl));
    snprintf(tbl.entries[0].key, sizeof(tbl.entries[0].key), "vn");
    snprintf(tbl.entries[0].val, sizeof(tbl.entries[0].val), "Vi\xe1\xbb\x87" "t Nam");
    snprintf(tbl.entries[1].key, sizeof(tbl.entries[1].key), "chxh");
    snprintf(tbl.entries[1].val, sizeof(tbl.entries[1].val), "c\xe1\xbb\x99" "ng h\xc3\xb2" "a x\xc3\xa3" " h\xe1\xbb\x99" "i");
    snprintf(tbl.entries[2].key, sizeof(tbl.entries[2].key), "tphcm");
    snprintf(tbl.entries[2].val, sizeof(tbl.entries[2].val), "Th\xc3\xa0" "nh ph\xe1\xbb\x91 H\xe1\xbb\x93 Ch\xc3\xad Minh");
    tbl.count = 3;

    char out[256];
    expect_true("exact match 'vn'", lotus_rules_macro_lookup(&tbl, "vn", true, out, sizeof(out)));
    expect_str_eq("exact 'vn' -> 'Việt Nam'", "Vi\xe1\xbb\x87" "t Nam", out);

    expect_true("ALL CAPS match 'VN'", lotus_rules_macro_lookup(&tbl, "VN", true, out, sizeof(out)));
    expect_str_eq("ALL CAPS 'VN' -> 'VIỆT NAM'", "VI\xe1\xbb\x86" "T NAM", out);

    expect_true("Title Case match 'Chxh'", lotus_rules_macro_lookup(&tbl, "Chxh", true, out, sizeof(out)));
    expect_str_eq("Title Case 'Chxh' -> 'Cộng hòa xã hội'", "C\xe1\xbb\x99" "ng h\xc3\xb2" "a x\xc3\xa3" " h\xe1\xbb\x99" "i", out);

    expect_true("disabled auto_capitalize rejects 'VN'",
                !lotus_rules_macro_lookup(&tbl, "VN", false, out, sizeof(out)));
    expect_true("disabled auto_capitalize rejects 'Chxh'",
                !lotus_rules_macro_lookup(&tbl, "Chxh", false, out, sizeof(out)));
    expect_true("disabled auto_capitalize accepts exact 'vn'",
                lotus_rules_macro_lookup(&tbl, "vn", false, out, sizeof(out)));
    expect_str_eq("disabled auto_cap exact 'vn'", "Vi\xe1\xbb\x87" "t Nam", out);

    /* Expand helper with raw_word fallback and macro_enabled=false */
    expect_true("expand_word disabled returns false",
                !lotus_rules_macro_expand_word(&tbl, false, true, "tphcm", "tphcm", out, sizeof(out)));
    expect_true("expand_word raw_word fallback ('tphcm')",
                lotus_rules_macro_expand_word(&tbl, true, true, "mangled", "tphcm", out, sizeof(out)));
    expect_str_eq("expand_word 'tphcm'", "Th\xc3\xa0" "nh ph\xe1\xbb\x91 H\xe1\xbb\x93 Ch\xc3\xad Minh", out);

    /* Macro trigger mode & custom hotkey parse / format / validate / match */
    expect_int_eq("parse_macro_trigger_mode('auto')", LOTUS_MACRO_TRIGGER_AUTO,
                  lotus_parse_macro_trigger_mode("auto"));
    expect_int_eq("parse_macro_trigger_mode('HOTKEY')", LOTUS_MACRO_TRIGGER_HOTKEY,
                  lotus_parse_macro_trigger_mode("HOTKEY"));
    expect_str_eq("macro_trigger_mode_name(HOTKEY)", "hotkey",
                  lotus_macro_trigger_mode_name(LOTUS_MACRO_TRIGGER_HOTKEY));

    LotusMacroHotkey hk = {0};
    expect_true("parse 'Tab'", lotus_macro_hotkey_parse("Tab", &hk));
    expect_int_eq("Tab mods == 0", 0, (int)hk.mods);
    expect_int_eq("Tab vk == 0x09", 0x09, (int)hk.vk_code);
    expect_str_eq("Tab canonical", "Tab", hk.canonical);
    expect_true("matches Tab", lotus_macro_hotkey_matches(&hk, 0x09u, false, false, false, false));
    expect_true("Tab rejects Ctrl+Tab", !lotus_macro_hotkey_matches(&hk, 0x09u, true, false, false, false));

    expect_true("parse 'ctrl + space'", lotus_macro_hotkey_parse("ctrl + space", &hk));
    expect_str_eq("Ctrl+Space canonical", "Ctrl+Space", hk.canonical);
    expect_true("matches Ctrl+Space", lotus_macro_hotkey_matches(&hk, 0x20u, true, false, false, false));

    expect_true("parse 'Alt+e'", lotus_macro_hotkey_parse("Alt+e", &hk));
    expect_str_eq("Alt+E canonical", "Alt+E", hk.canonical);
    expect_true("matches Alt+E", lotus_macro_hotkey_matches(&hk, 'E', false, true, false, false));

    expect_true("parse 'shift + ctrl + m'", lotus_macro_hotkey_parse("shift + ctrl + m", &hk));
    expect_str_eq("Ctrl+Shift+M canonical", "Ctrl+Shift+M", hk.canonical);
    lotus_macro_hotkey_format_display(hk.mods, hk.vk_code, out, sizeof(out));
    expect_str_eq("Ctrl+Shift+M display", "Ctrl + Shift + M", out);

    expect_true("parse 'F2'", lotus_macro_hotkey_parse("F2", &hk));
    expect_str_eq("F2 canonical", "F2", hk.canonical);
    expect_true("parse ';'", lotus_macro_hotkey_parse(";", &hk));
    expect_str_eq("; canonical", ";", hk.canonical);

    /* Validation checks */
    expect_int_eq("reject plain 'A'", LOTUS_HOTKEY_ERR_PLAIN_ALNUM,
                  (int)lotus_macro_hotkey_validate(0u, 'A', false));
    expect_int_eq("reject Shift+'1'", LOTUS_HOTKEY_ERR_PLAIN_ALNUM,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_SHIFT, '1', false));
    expect_int_eq("reject Backspace", LOTUS_HOTKEY_ERR_EDIT_NAV,
                  (int)lotus_macro_hotkey_validate(0u, 0x08u, false));
    expect_int_eq("reject Win held", LOTUS_HOTKEY_ERR_OS_RESERVED,
                  (int)lotus_macro_hotkey_validate(0u, 0x20u, true));
    expect_int_eq("reject Alt+Tab", LOTUS_HOTKEY_ERR_OS_RESERVED,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_ALT, 0x09u, false));
    expect_int_eq("reject Alt+F4", LOTUS_HOTKEY_ERR_OS_RESERVED,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_ALT, 0x73u, false));
    expect_int_eq("warn Ctrl+C", LOTUS_HOTKEY_WARN,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_CTRL, 'C', false));
    expect_int_eq("warn Shift+Space", LOTUS_HOTKEY_WARN,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_SHIFT, 0x20u, false));
    expect_int_eq("warn Alt+Z", LOTUS_HOTKEY_WARN,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_ALT, 'Z', false));
    expect_int_eq("ok Alt+E", LOTUS_HOTKEY_OK,
                  (int)lotus_macro_hotkey_validate(LOTUS_MOD_ALT, 'E', false));
    expect_true("parse rejects OS-reserved Alt+Tab", !lotus_macro_hotkey_parse("Alt+Tab", &hk));
}

static void test_bidirectional_charset_conversion(void) {
    printf("\n--- Bidirectional Charset Conversion ---\n");
    const char *nfc_sample = "Ti\xe1\xba\xbf" "ng Vi\xe1\xbb\x87" "t \xc4\x90\xe1\xba\xaf" "k L\xe1\xba\xaf" "k";
    char nfd_buf[512];
    char tcvn3_buf[512];
    char vni_buf[512];
    char ascii_buf[512];
    char roundtrip[512];
    char cased[512];

    /* Unicode NFC -> NFD -> NFC */
    lotus_convert_text_bidirectional(nfc_sample, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_COMBINING_CFG,
                                     LOTUS_CASE_NONE, nfd_buf, sizeof(nfd_buf));
    expect_true("NFC -> NFD differs in byte representation", strcmp(nfc_sample, nfd_buf) != 0);
    lotus_convert_text_bidirectional(nfd_buf, LOTUS_CHARSET_COMBINING_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, roundtrip, sizeof(roundtrip));
    expect_str_eq("NFD -> NFC roundtrip", nfc_sample, roundtrip);

    /* Unicode NFC -> TCVN3 -> NFC */
    lotus_convert_text_bidirectional(nfc_sample, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_TCVN3_CFG,
                                     LOTUS_CASE_NONE, tcvn3_buf, sizeof(tcvn3_buf));
    expect_true("NFC -> TCVN3 non-empty and differs", tcvn3_buf[0] != '\0' && strcmp(nfc_sample, tcvn3_buf) != 0);
    lotus_convert_text_bidirectional(tcvn3_buf, LOTUS_CHARSET_TCVN3_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, roundtrip, sizeof(roundtrip));
    expect_str_eq("TCVN3 -> NFC roundtrip", nfc_sample, roundtrip);

    /* Unicode NFC -> VNI Windows -> NFC */
    lotus_convert_text_bidirectional(nfc_sample, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_VNI_WIN_CFG,
                                     LOTUS_CASE_NONE, vni_buf, sizeof(vni_buf));
    expect_true("NFC -> VNI Windows non-empty and differs", vni_buf[0] != '\0' && strcmp(nfc_sample, vni_buf) != 0);
    lotus_convert_text_bidirectional(vni_buf, LOTUS_CHARSET_VNI_WIN_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, roundtrip, sizeof(roundtrip));
    expect_str_eq("VNI Windows -> NFC roundtrip", nfc_sample, roundtrip);

    /* Cross-encoding: TCVN3 -> VNI Windows -> NFD -> ASCII */
    lotus_convert_text_bidirectional(tcvn3_buf, LOTUS_CHARSET_TCVN3_CFG, LOTUS_CHARSET_VNI_WIN_CFG,
                                     LOTUS_CASE_NONE, roundtrip, sizeof(roundtrip));
    expect_str_eq("TCVN3 -> VNI Windows matches direct NFC -> VNI", vni_buf, roundtrip);

    lotus_convert_text_bidirectional(vni_buf, LOTUS_CHARSET_VNI_WIN_CFG, LOTUS_CHARSET_ASCII_STRIP,
                                     LOTUS_CASE_NONE, ascii_buf, sizeof(ascii_buf));
    expect_str_eq("VNI Windows -> ASCII strip", "Tieng Viet Dak Lak", ascii_buf);

    /* Unicode NFC -> ASCII strip */
    lotus_convert_text_bidirectional(nfc_sample, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_ASCII_STRIP,
                                     LOTUS_CASE_NONE, ascii_buf, sizeof(ascii_buf));
    expect_str_eq("NFC -> ASCII strip", "Tieng Viet Dak Lak", ascii_buf);

    /* Case transformations during conversion */
    lotus_convert_text_bidirectional(nfc_sample, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_UPPER, cased, sizeof(cased));
    expect_str_eq("CASE_UPPER Vietnamese UTF-8",
                  "TI\xe1\xba\xbe" "NG VI\xe1\xbb\x86" "T \xc4\x90\xe1\xba\xae" "K L\xe1\xba\xae" "K", cased);

    lotus_convert_text_bidirectional(cased, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_LOWER, roundtrip, sizeof(roundtrip));
    expect_str_eq("CASE_LOWER Vietnamese UTF-8",
                  "ti\xe1\xba\xbf" "ng vi\xe1\xbb\x87" "t \xc4\x91\xe1\xba\xaf" "k l\xe1\xba\xaf" "k", roundtrip);

    lotus_convert_text_bidirectional(cased, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_TITLE, roundtrip, sizeof(roundtrip));
    expect_str_eq("CASE_TITLE Vietnamese UTF-8", nfc_sample, roundtrip);

    lotus_convert_text_bidirectional("vi\xe1\xbb\x87" "t nam", LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_CAPITALIZE_FIRST, roundtrip, sizeof(roundtrip));
    expect_str_eq("CASE_CAPITALIZE_FIRST Vietnamese UTF-8", "Vi\xe1\xbb\x87" "t nam", roundtrip);
}

static void test_quick_telex(void) {
    printf("\n--- Quick Telex & O(1) Lookup Helpers ---\n");
    lotuskey_session_t s = lotuskey_create_session();
    expect_true("lotuskey_create_session succeeds for Quick Telex", s != NULL);
    lotuskey_set_input_method(s, LOTUSKEY_INPUT_TELEX);

    /* Disabled flag rejects transform */
    lotuskey_feed_key(s, 'c', 'c', 0);
    expect_true("quick_telex=false leaves 'cc' untransformed",
                !lotus_apply_quick_telex(s, LOTUS_IM_TELEX, false, "cc", 'c'));
    lotuskey_reset_session(s);

    /* Basic pairs: cc=ch, gg=gi, kk=kh, nn=ng, pp=ph, qq=qu, tt=th */
    struct {
        char first;
        const char *expected;
        const char *label;
    } cases[] = {
        { 'c', "ch", "Quick Telex cc -> ch" },
        { 'g', "gi", "Quick Telex gg -> gi" },
        { 'k', "kh", "Quick Telex kk -> kh" },
        { 'n', "ng", "Quick Telex nn -> ng" },
        { 'p', "ph", "Quick Telex pp -> ph" },
        { 'q', "qu", "Quick Telex qq -> qu" },
        { 't', "th", "Quick Telex tt -> th" },
        { 'C', "CH", "Quick Telex uppercase CC -> CH" }
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char raw[8] = { cases[i].first, cases[i].first, '\0' };
        lotuskey_reset_session(s);
        lotuskey_feed_key(s, (uint32_t)(unsigned char)cases[i].first, cases[i].first, 0);
        expect_true(cases[i].label,
                    lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, raw, cases[i].first));
        const char *buf = lotuskey_get_composing_text(s);
        expect_str_eq(cases[i].label, cases[i].expected, buf ? buf : "");
    }

    /* Mixed case N + n -> Ng */
    lotuskey_reset_session(s);
    lotuskey_feed_key(s, 'N', 'N', 0);
    expect_true("Quick Telex mixed Nn -> Ng",
                lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "N", 'n'));
    {
        const char *buf = lotuskey_get_composing_text(s);
        expect_str_eq("Quick Telex Nn output", "Ng", buf ? buf : "");
    }

    /* 3rd-key undo: raw_typed BEFORE incoming 3rd 'c' is "cc" -> cc */
    lotuskey_reset_session(s);
    lotuskey_feed_key(s, 'c', 'c', 0);
    lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "c", 'c');
    expect_true("Quick Telex 3rd key ccc -> cc undo returns true",
                lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "cc", 'c'));
    {
        const char *buf = lotuskey_get_composing_text(s);
        expect_str_eq("Quick Telex ccc undo output", "cc", buf ? buf : "");
    }

    /* gg + i (via lotus_apply_quick_telex) + a -> gia and qq + u + a -> qua */
    lotuskey_reset_session(s);
    lotuskey_feed_key(s, 'g', 'g', 0);
    lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "g", 'g');
    expect_true("Quick Telex gg consumes redundant 'i'",
                lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "gg", 'i'));
    lotuskey_feed_key(s, 'a', 'a', 0);
    {
        const char *buf = lotuskey_get_composing_text(s);
        expect_str_eq("Quick Telex gg + i + a -> gia (no double i)", "gia", buf ? buf : "");
    }

    lotuskey_reset_session(s);
    lotuskey_feed_key(s, 'q', 'q', 0);
    lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "q", 'q');
    expect_true("Quick Telex qq consumes redundant 'u'",
                lotus_apply_quick_telex(s, LOTUS_IM_TELEX, true, "qq", 'u'));
    lotuskey_feed_key(s, 'a', 'a', 0);
    {
        const char *buf = lotuskey_get_composing_text(s);
        expect_str_eq("Quick Telex qq + u + a -> qua (no double u)", "qua", buf ? buf : "");
    }

    lotuskey_destroy_session(s);
}

static void test_charset_fast_lookup(void) {
    printf("\n--- O(1) Charset & Vietnamese Diacritic Table Lookup ---\n");
    /* Full 134 Vietnamese vowels + đ/Đ across lower & upper case */
    const char *all_vn_utf8 =
        "\xc4\x91\xc4\x90"
        "a\xc3\xa0\xc3\xa1\xe1\xba\xa3\xc3\xa3\xe1\xba\xa1"
        "\xc4\x83\xe1\xba\xb1\xe1\xba\xaf\xe1\xba\xb3\xe1\xba\xb5\xe1\xba\xb7"
        "\xc3\xa2\xe1\xba\xa7\xe1\xba\xa5\xe1\xba\xa9\xe1\xba\xab\xe1\xba\xad"
        "e\xc3\xa8\xc3\xa9\xe1\xba\xbb\xe1\xba\xbd\xe1\xba\xb9"
        "\xc3\xaa\xe1\xbb\x81\xe1\xba\xbf\xe1\xbb\x83\xe1\xbb\x85\xe1\xbb\x87"
        "i\xc3\xac\xc3\xad\xe1\xbb\x89\xc4\xa9\xe1\xbb\x8b"
        "o\xc3\xb2\xc3\xb3\xe1\xbb\x8f\xc3\xb5\xe1\xbb\x8d"
        "\xc3\xb4\xe1\xbb\x93\xe1\xbb\x91\xe1\xbb\x95\xe1\xbb\x97\xe1\xbb\x99"
        "\xc6\xa1\xe1\xbb\x9d\xe1\xbb\x9b\xe1\xbb\x9f\xe1\xbb\xa1\xe1\xbb\xa3"
        "u\xc3\xb9\xc3\xba\xe1\xbb\xa7\xc5\xa9\xe1\xbb\xa5"
        "\xc6\xb0\xe1\xbb\xab\xe1\xbb\xa9\xe1\xbb\xad\xe1\xbb\xaf\xe1\xbb\xb1"
        "y\xe1\xbb\xb3\xc3\xbd\xe1\xbb\xb7\xe1\xbb\xb9\xe1\xbb\xb5"
        "A\xc3\x80\xc3\x81\xe1\xba\xa2\xc3\x83\xe1\xba\xa0"
        "\xc4\x82\xe1\xba\xb0\xe1\xba\xae\xe1\xba\xb2\xe1\xba\xb4\xe1\xba\xb6"
        "\xc3\x82\xe1\xba\xa6\xe1\xba\xa4\xe1\xba\xa8\xe1\xba\xaa\xe1\xba\xac"
        "E\xc3\x88\xc3\x89\xe1\xba\xba\xe1\xba\xbc\xe1\xba\xb8"
        "\xc3\x8a\xe1\xbb\x80\xe1\xba\xbe\xe1\xbb\x82\xe1\xbb\x84\xe1\xbb\x86"
        "I\xc3\x8c\xc3\x8d\xe1\xbb\x88\xc4\xa8\xe1\xbb\x8a"
        "O\xc3\x92\xc3\x93\xe1\xbb\x8e\xc3\x95\xe1\xbb\x8c"
        "\xc3\x94\xe1\xbb\x92\xe1\xbb\x90\xe1\xbb\x94\xe1\xbb\x96\xe1\xbb\x98"
        "\xc6\xa0\xe1\xbb\x9c\xe1\xbb\x9a\xe1\xbb\x9e\xe1\xbb\xa0\xe1\xbb\xa2"
        "U\xc3\x99\xc3\x9a\xe1\xbb\xa6\xc5\xa8\xe1\xbb\xa4"
        "\xc6\xaf\xe1\xbb\xaa\xe1\xbb\xa8\xe1\xbb\xac\xe1\xbb\xae\xe1\xbb\xb0"
        "Y\xe1\xbb\xb2\xc3\x9d\xe1\xbb\xb6\xe1\xbb\xb8\xe1\xbb\xb4";

    char nfd[1024];
    char back[1024];
    char tcvn[1024];
    char vni[1024];
    char ascii[512];
    lotus_convert_text_bidirectional(all_vn_utf8, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_COMBINING_CFG,
                                     LOTUS_CASE_NONE, nfd, sizeof(nfd));
    lotus_convert_text_bidirectional(nfd, LOTUS_CHARSET_COMBINING_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, back, sizeof(back));
    expect_str_eq("Full 134-glyph NFC<->NFD roundtrip via O(1) lookup", all_vn_utf8, back);

    lotus_convert_text_bidirectional(all_vn_utf8, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_VNI_WIN_CFG,
                                     LOTUS_CASE_NONE, vni, sizeof(vni));
    lotus_convert_text_bidirectional(vni, LOTUS_CHARSET_VNI_WIN_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, back, sizeof(back));
    expect_str_eq("Full 134-glyph NFC<->VNI Windows roundtrip via O(1) lookup", all_vn_utf8, back);

    /* TCVN3 preserves lowercase distinctly + uppercase vowels via Unicode conversion */
    lotus_convert_text_bidirectional("ti\xe1\xba\xbf" "ng vi\xe1\xbb\x87" "t", LOTUS_CHARSET_UNICODE,
                                     LOTUS_CHARSET_TCVN3_CFG, LOTUS_CASE_NONE, tcvn, sizeof(tcvn));
    lotus_convert_text_bidirectional(tcvn, LOTUS_CHARSET_TCVN3_ENUM, LOTUS_CHARSET_UNICODE,
                                     LOTUS_CASE_NONE, back, sizeof(back));
    expect_str_eq("TCVN3 roundtrip via O(1) lookup", "ti\xe1\xba\xbf" "ng vi\xe1\xbb\x87" "t", back);

    lotus_convert_text_bidirectional(all_vn_utf8, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_ASCII_STRIP,
                                     LOTUS_CASE_NONE, ascii, sizeof(ascii));
    expect_int_eq("All 146 VN glyphs strip to 146 ASCII bytes", 146, (int)strlen(ascii));

    char upper_out[128];
    lotus_utf8_toupper("vi\xe1\xbb\x87" "t nam \xc4\x91\xe1\xba\xaf" "k", upper_out, sizeof(upper_out));
    expect_str_eq("lotus_utf8_toupper via O(1) lookup",
                  "VI\xe1\xbb\x86" "T NAM \xc4\x90\xe1\xba\xae" "K", upper_out);

    expect_int_eq("active tone of 'ệ' is 5 (nặng)", 5, lotus_active_tone_of_utf8("\xe1\xbb\x87"));
    expect_int_eq("active tone of 'ỹ' is 4 (ngã)", 4, lotus_active_tone_of_utf8("\xe1\xbb\xb9"));
    expect_int_eq("active tone of 'đ' is 0", 0, lotus_active_tone_of_utf8("\xc4\x91"));

    char raw_out[16];
    lotus_raw_keys_for_utf8("\xc4\x91", false, raw_out, sizeof(raw_out));
    expect_str_eq("lotus_raw_keys_for_utf8('đ') == dd", "dd", raw_out);
}

static void feed_str_raw(lotuskey_session_t sess, const char *s) {
    char raw_buf[128] = {0};
    size_t raw_len = 0;
    for (const char *p = s; *p; p++) {
        char ch = *p;
        if (lotus_apply_telex_pre_feed_correction(sess, LOTUS_IM_TELEX, false, ch)) {
            lotus_raw_buffer_append(raw_buf, &raw_len, sizeof(raw_buf), ch);
            continue;
        }
        lotuskey_feed_char(sess, (uint32_t)(unsigned char)ch);
        lotus_apply_telex_post_feed_correction(sess, LOTUS_IM_TELEX, ch);
        lotus_raw_buffer_append(raw_buf, &raw_len, sizeof(raw_buf), ch);
    }
}

static void test_goi_f_regressions(void) {
    printf("\n--- Package F Regressions (d-stem, Hybrid Digits, NFD Orders, BOM Macros, C-ABI) ---\n");

    /* 1. English d-stems: dared / dosed / desired */
    lotuskey_session_t sess = lotuskey_create_session();
    const char *stems[] = { "dared", "dosed", "desired" };
    for (size_t i = 0; i < 3; i++) {
        lotuskey_reset_session(sess);
        feed_str_raw(sess, stems[i]);
        const char *comp = lotuskey_get_composing_text(sess);
        expect_str_eq(stems[i], stems[i], comp ? comp : "");
    }

    /* 2. Hybrid Telex+VNI digit guard */
    char eff = 0;
    bool is_word = false;
    lotus_prepare_typing_key(LOTUS_IM_TELEX_VNI, "bi", true, '6', &eff, &is_word);
    expect_char_eq("Hybrid '6' on 'bi' stays '6'", '6', eff);
    lotus_prepare_typing_key(LOTUS_IM_TELEX_VNI, "h", true, '1', &eff, &is_word);
    expect_char_eq("Hybrid '1' on consonant-only 'h' stays '1'", '1', eff);
    lotus_prepare_typing_key(LOTUS_IM_TELEX_VNI, "ba", true, '1', &eff, &is_word);
    expect_char_eq("Hybrid '1' on vowel 'ba' maps to 's'", 's', eff);

    /* 3. lotus_raw_keys_for_utf8 on 'uơ' (U+0075 U+01A1) */
    char uo_raw[32];
    lotus_raw_keys_for_utf8("u\xc6\xa1", false, uo_raw, sizeof(uo_raw));
    expect_str_eq("raw_keys('uơ') == 'uow'", "uow", uo_raw);

    /* 4. UTF-8 NFD both CCC orders: a + dot_below + circumflex AND a + circumflex + dot_below -> 'ậ' */
    char nfc_out[64];
    const char nfd_order1[] = "a\xcc\xa3\xcc\x82";
    const char nfd_order2[] = "a\xcc\x82\xcc\xa3";
    lotus_convert_text_bidirectional(nfd_order1, LOTUS_CHARSET_COMBINING_CFG, LOTUS_CHARSET_UNICODE, LOTUS_CASE_NONE, nfc_out, sizeof(nfc_out));
    expect_str_eq("NFD CCC order1 -> 'ậ'", "\xe1\xba\xad", nfc_out);
    lotus_convert_text_bidirectional(nfd_order2, LOTUS_CHARSET_COMBINING_CFG, LOTUS_CHARSET_UNICODE, LOTUS_CASE_NONE, nfc_out, sizeof(nfc_out));
    expect_str_eq("NFD CCC order2 -> 'ậ'", "\xe1\xba\xad", nfc_out);

    /* 5. UTF-8 BOM macro load + Vietnamese uppercase macro lookup */
    const char *tmp_macro = "test_tmp_bom_macros.conf";
    FILE *mfp = fopen(tmp_macro, "wb");
    expect_true("create temp BOM macro file", mfp != NULL);
    if (mfp) {
        const char bom_content[] = "\xef\xbb\xbf\xc4\x91" "c=\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c\n";
        fwrite(bom_content, 1, sizeof(bom_content) - 1, mfp);
        fclose(mfp);

        LotusMacroTable tbl;
        memset(&tbl, 0, sizeof(tbl));
        lotus_rules_macro_load(&tbl, tmp_macro);
        remove(tmp_macro);

        expect_int_eq("BOM macro count == 1", 1, (int)tbl.count);
        char m_out[64];
        bool found = lotus_rules_macro_lookup(&tbl, "\xc4\x90" "C", true, m_out, sizeof(m_out));
        expect_true("UTF-8 BOM macro lookup 'ĐC' matches", found);
        expect_str_eq("UTF-8 BOM macro 'ĐC' -> 'ĐƯỢC'", "\xc4\x90\xc6\xaf\xe1\xbb\xa2" "C", m_out);
    }

    /* 6. lotuskey_feed_key non-zero modifier bypass and 0x33 Backspace char_code guard */
    lotuskey_session_t raw_s = lotuskey_create_session();
    expect_true("lotuskey_create_session != NULL", raw_s != NULL);
    if (raw_s != NULL) {
        int32_t mod_res = lotuskey_feed_key(raw_s, 0, 'v', 1u << 2);
        expect_int_eq("lotuskey_feed_key ignores non-zero modifier", LOTUSKEY_ACTION_PASSTHROUGH, mod_res);
        lotuskey_feed_key(raw_s, 0, 'a', 0);
        /* Keycode 0x33 with non-backspace printable char_code 'n' must NOT trigger Backspace */
        lotuskey_feed_key(raw_s, 0x33u, 'n', 0);
        const char *comp_raw = lotuskey_get_composing_text(raw_s);
        expect_str_eq("0x33 with 'n' composes 'an' instead of Backspace", "an", comp_raw ? comp_raw : "");
        lotuskey_destroy_session(raw_s);
    }
    lotuskey_destroy_session(sess);
}

static void test_package_i_regressions(void) {
    printf("\n--- Package I Regressions (Hybrid Telex+VNI, Replay, Brackets, ASCII Coda, Charset, C-ABI) ---\n");
    lotuskey_session_t sess = lotuskey_create_session();
    lotuskey_set_grammar_profile(sess, LOTUSKEY_GRAMMAR_SEN_FLEX);
    lotuskey_set_smart_bilingual(sess, false);
    lotuskey_set_modern_orthography(sess, true);
    lotuskey_set_quick_telex(sess, false);

    char raw_out[128], comm_out[128];

    /* 1. Hybrid Telex+VNI delayed '9' on open syllables & single-vowel -n words */
    static const struct { const char *keys; const char *expected; } kHybrid9[] = {
        { "di9",  "\xc4\x91" "i" },
        { "da9",  "\xc4\x91" "a" },
        { "do9",  "\xc4\x91" "o" },
        { "du9",  "\xc4\x91" "u" },
        { "de69", "\xc4\x91\xc3\xaa" },
        { "da89", "\xc4\x91\xc4\x83" },
        { "do79", "\xc4\x91\xc6\xa1" },
        { "du79", "\xc4\x91\xc6\xb0" },
        { "dai9", "\xc4\x91" "ai" },
        { "dau9", "\xc4\x91" "au" },
        { "dan9", "\xc4\x91" "an" },
        { "den9", "\xc4\x91" "en" },
        { "don9", "\xc4\x91" "on" }
    };
    for (size_t i = 0; i < sizeof(kHybrid9) / sizeof(kHybrid9[0]); i++) {
        feed_typing_sequence(sess, LOTUS_IM_TELEX_VNI, false, false, kHybrid9[i].keys, raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
        expect_str_eq(kHybrid9[i].keys, kHybrid9[i].expected, lotuskey_get_composing_text(sess));
    }

    /* 2. Hybrid VNI digit undo -> digit preserved + 7/8/6 collision fixes */
    static const struct { const char *keys; const char *expected; } kHybridUndo[] = {
        { "a11", "a1" },
        { "d99", "d9" },
        { "e66", "e6" },
        { "a88", "a8" },
        { "o77", "o7" },
        { "quan7", "quan7" },
        { "cua8", "cua8" },
        { "chao6", "chao6" }
    };
    for (size_t i = 0; i < sizeof(kHybridUndo) / sizeof(kHybridUndo[0]); i++) {
        feed_typing_sequence(sess, LOTUS_IM_TELEX_VNI, false, false, kHybridUndo[i].keys, raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
        expect_str_eq(kHybridUndo[i].keys, kHybridUndo[i].expected, comm_out);
    }
    feed_typing_sequence(sess, LOTUS_IM_TELEX_VNI, false, false, "quan8", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Hybrid 'quan8' -> quăn", "qu\xc4\x83" "n", lotuskey_get_composing_text(sess));

    /* 3. Double-bracket revert u[[, cu[[, tu[[ -> u[, cu[, tu[ (while uw[[ -> ư[) */
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, true, "u[[", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Double bracket 'u[[' -> 'u['", "u[", comm_out);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, true, "cu[[", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Double bracket 'cu[[' -> 'cu['", "cu[", comm_out);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, true, "tu[[", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Double bracket 'tu[[' -> 'tu['", "tu[", comm_out);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, true, "uw[[", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Double bracket 'uw[[' -> 'ư['", "\xc6\xb0[", comm_out);

    /* 4. Replay escaping of literal ASCII double letters ("goo", "nee", "dd") */
    char rk[64];
    lotus_raw_keys_for_utf8("goo", false, rk, sizeof(rk));
    expect_str_eq("raw_keys('goo') == 'gooo'", "gooo", rk);
    lotus_replay_raw_keys(sess, rk);
    expect_str_eq("replay('gooo') == 'goo'", "goo", lotuskey_get_composing_text(sess));
    lotus_raw_keys_for_utf8("nee", false, rk, sizeof(rk));
    lotus_replay_raw_keys(sess, rk);
    expect_str_eq("replay('neee') == 'nee'", "nee", lotuskey_get_composing_text(sess));

    /* 5. Stop-coda ASCII tone correction + English d-stems & open diphthongs + post-feed j guard */
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "hocfj", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("hocfj -> học", "h\xe1\xbb\x8d" "c", lotuskey_get_composing_text(sess));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "matfj", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("matfj -> mạt", "m\xe1\xba\xa1" "t", lotuskey_get_composing_text(sess));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "sachfs", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("sachfs -> sách", "s\xc3\xa1" "ch", lotuskey_get_composing_text(sess));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "capfj", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("capfj -> cạp", "c\xe1\xba\xa1" "p", lotuskey_get_composing_text(sess));
    lotuskey_set_smart_bilingual(sess, true);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "rootfs ", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("rootfs preserved", "rootfs ", comm_out);

    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "doomsday ", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("doomsday preserved", "doomsday ", comm_out);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "defund ", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("defund preserved", "defund ", comm_out);
    lotuskey_set_smart_bilingual(sess, false);
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "docdir", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("docdir preserved", "docdir", lotuskey_get_composing_text(sess));

    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "daid", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("daid -> đai", "\xc4\x91" "ai", lotuskey_get_composing_text(sess));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "daud", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("daud -> đau", "\xc4\x91" "au", lotuskey_get_composing_text(sess));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "duooi", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    feed_typing_sequence(sess, LOTUS_IM_TELEX, false, false, "duooid", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("duooid -> đuôi", "\xc4\x91" "u\xc3\xb4" "i", lotuskey_get_composing_text(sess));

    /* 6. Quick Telex ggia / ggii / ggig through typing pipeline */
    feed_typing_sequence_ex(sess, LOTUS_IM_TELEX, false, false, true, "ggia", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Quick Telex pipeline 'ggia' -> 'gia'", "gia", lotuskey_get_composing_text(sess));
    feed_typing_sequence_ex(sess, LOTUS_IM_TELEX, false, false, true, "ggii", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Quick Telex pipeline 'ggii' -> 'gii'", "gii", lotuskey_get_composing_text(sess));
    feed_typing_sequence_ex(sess, LOTUS_IM_TELEX, false, false, true, "ggig", raw_out, sizeof(raw_out), comm_out, sizeof(comm_out));
    expect_str_eq("Quick Telex pipeline 'ggig' -> 'gig'", "gig", lotuskey_get_composing_text(sess));

    /* 7. lotuskey_feed_key SHIFT/CAPSLOCK + Linux Backspace 0xFF08 & 14 */
    lotuskey_reset_session(sess);
    lotuskey_feed_key(sess, 0, 'V', LOTUSKEY_MOD_SHIFT);
    lotuskey_feed_key(sess, 0, 'N', LOTUSKEY_MOD_CAPSLOCK);
    expect_str_eq("feed_key SHIFT|CAPSLOCK composes VN", "VN", lotuskey_get_composing_text(sess));
    lotuskey_feed_key(sess, 0xFF08u, '\0', LOTUSKEY_MOD_NONE);
    expect_str_eq("feed_key X11 XK_BackSpace deletes 1 char", "V", lotuskey_get_composing_text(sess));
    lotuskey_feed_key(sess, 14u, '\0', LOTUSKEY_MOD_NONE);
    expect_true("feed_key evdev KEY_BACKSPACE empties session", !lotuskey_is_composing(sess));

    /* 8. Macro D1 -> Điều 1 (not ALL CAPS) + dedup last-wins + O(1) lookup */
    const char *tmp_macro2 = "test_tmp_i_macros.conf";
    FILE *fp2 = fopen(tmp_macro2, "wb");
    expect_true("create temp package I macro file", fp2 != NULL);
    if (fp2) {
        fprintf(fp2, "d1 = Sai\nd1=\xc4\x91" "i\xe1\xbb\x81" "u 1\nvn=Vi\xe1\xbb\x87" "t Nam\n");
        fclose(fp2);
        LotusMacroTable tbl2;
        memset(&tbl2, 0, sizeof(tbl2));
        lotus_rules_macro_load(&tbl2, tmp_macro2);
        remove(tmp_macro2);
        expect_int_eq("Duplicate macro key deduplicated (count == 2)", 2, (int)tbl2.count);
        expect_true("Hash index built on load", tbl2.index_magic == LOTUS_MACRO_INDEX_MAGIC);
        char m_out[64];
        expect_true("Macro D1 lookup succeeds", lotus_rules_macro_lookup(&tbl2, "D1", true, m_out, sizeof(m_out)));
        expect_str_eq("Macro D1 -> Điều 1 (not ĐIỀU 1)", "\xc4\x90" "i\xe1\xbb\x81" "u 1", m_out);
    }

    /* 9. Charset TCVN3 mixed-case, VNI Title-Case, Title Case naive, >5000-byte transcode */
    char title_out[64];
    lotus_utf8_to_title_case("na\xc3\xaf" "ve", title_out, sizeof(title_out));
    expect_str_eq("Title Case 'naïve' == 'Naïve'", "Na\xc3\xaf" "ve", title_out);

    const char *mixed_allcaps = "T\xc3\xb4" "i \xe1\xbb\x9f H\xc3\x80 N\xe1\xbb\x98" "I";
    char tcvn_buf[256], tcvn_back[256];
    lotus_convert_charset(mixed_allcaps, LOTUS_CHARSET_TCVN3_CFG, tcvn_buf, sizeof(tcvn_buf));
    lotus_decode_to_unicode_nfc(tcvn_buf, LOTUS_CHARSET_TCVN3_CFG, tcvn_back, sizeof(tcvn_back));
    expect_str_eq("TCVN3 mixed ALL-CAPS roundtrip 'Tôi ở HÀ NỘI'", mixed_allcaps, tcvn_back);

    char vni_title_back[64];
    lotus_decode_to_unicode_nfc("A\xc3\xb9" "o O\xc3\xa2" "ng", LOTUS_CHARSET_VNI_WIN_CFG, vni_title_back, sizeof(vni_title_back));
    expect_str_eq("VNI Title-Case 'Aùo Oâng' -> 'Áo Ông'", "\xc3\x81" "o \xc3\x94" "ng", vni_title_back);

    /* > 5000 byte bidirectional transcode (verify no 4096-byte truncation) */
    char *big_src = (char *)malloc(6000);
    char *big_mid = (char *)malloc(6000);
    char *big_dst = (char *)malloc(6000);
    expect_true("allocate 6KB transcode buffers", big_src && big_mid && big_dst);
    if (big_src && big_mid && big_dst) {
        size_t pos = 0;
        const char *unit = "ti\xe1\xba\xbf" "ng ";
        size_t ulen = strlen(unit);
        while (pos + ulen < 5100) {
            memcpy(big_src + pos, unit, ulen);
            pos += ulen;
        }
        big_src[pos] = '\0';
        lotus_transcode_charset(big_src, LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_TCVN3_ENUM, big_mid, 6000);
        lotus_transcode_charset(big_mid, LOTUS_CHARSET_TCVN3_CFG, LOTUS_CHARSET_UNICODE, big_dst, 6000);
        expect_true(">5KB transcode roundtrip preserves full length", strlen(big_dst) > 4900 && strcmp(big_src, big_dst) == 0);
    }
    free(big_src);
    free(big_mid);
    free(big_dst);

    lotuskey_destroy_session(sess);
}

static void test_mnop_regressions(void) {
    printf("\n--- Packages M/N/O/P Engine & Charset Regressions ---\n");

    /* 1. Hybrid '0' requires active tone; '6' skips glide 'o' before 'a' */
    expect_true("Hybrid '0' on plain 'ba' returns 0",
                lotus_translate_vni_digit_for_hybrid("ba", '0') == 0);
    expect_true("Hybrid '0' on toned 'bá' returns 'z'",
                lotus_translate_vni_digit_for_hybrid("b\xc3\xa1", '0') == 'z');
    expect_true("Hybrid '6' on glide 'hoa' does not return 'o'",
                lotus_translate_vni_digit_for_hybrid("hoa", '6') != 'o');
    expect_true("Hybrid '6' on 'ho' returns 'o'",
                lotus_translate_vni_digit_for_hybrid("ho", '6') == 'o');
    expect_true("Hybrid '6' on 'bao' returns 0",
                lotus_translate_vni_digit_for_hybrid("bao", '6') == 0);

    /* 2. Sentence-case LOTUS_CASE_CAPITALIZE_FIRST */
    char sent_out[256];
    lotus_convert_text_bidirectional(
        "VI\xe1\xbb\x86" "T NAM. \xc4\x90\xe1\xba\xb8" "P L\xe1\xba\xae" "M!",
        LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE, LOTUS_CASE_CAPITALIZE_FIRST,
        sent_out, sizeof(sent_out)
    );
    expect_str_eq("CASE_CAPITALIZE_FIRST multi-sentence lowercase + caps",
                  "Vi\xe1\xbb\x87" "t nam. \xc4\x90\xe1\xba\xb9" "p l\xe1\xba\xaf" "m!", sent_out);

    /* 3. TCVN3 pure ALL-CAPS word-initial accented vowel roundtrip */
    const char *allcaps_tcvn_src = "T\xc3\x94" "I \xe1\xbb\x9e" " H\xc3\x80" " N\xe1\xbb\x98" "I";
    char tcvn_enc[256], tcvn_dec[256];
    lotus_convert_charset(allcaps_tcvn_src, LOTUS_CHARSET_TCVN3_CFG, tcvn_enc, sizeof(tcvn_enc));
    lotus_decode_to_unicode_nfc(tcvn_enc, LOTUS_CHARSET_TCVN3_CFG, tcvn_dec, sizeof(tcvn_dec));
    expect_str_eq("TCVN3 ALL-CAPS word-initial 'Ở' roundtrip", allcaps_tcvn_src, tcvn_dec);

    /* 4. Stop-coda cluster guards + sorted kEnglishDStems + raw-key escaping */
    lotuskey_session_t sess = lotuskey_create_session();
    lotuskey_set_input_method(sess, LOTUSKEY_INPUT_TELEX);
    expect_true("Session created for MNOP tests", sess != NULL);

    const char *attrs_raw = "attrs";
    for (const char *p = attrs_raw; *p; ++p) {
        if (!lotus_apply_telex_pre_feed_correction(sess, LOTUS_IM_TELEX, false, *p)) {
            lotuskey_feed_char(sess, (unsigned char)*p);
        }
    }
    expect_str_eq("'attrs' preserved without false stop-coda tone", "attrs", lotuskey_get_composing_text(sess));
    lotuskey_reset_session(sess);

    const char *tmpfs_raw = "tmpfs";
    for (const char *p = tmpfs_raw; *p; ++p) {
        if (!lotus_apply_telex_pre_feed_correction(sess, LOTUS_IM_TELEX, false, *p)) {
            lotuskey_feed_char(sess, (unsigned char)*p);
        }
    }
    expect_str_eq("'tmpfs' preserved without false -fs tone", "tmpfs", lotuskey_get_composing_text(sess));
    lotuskey_reset_session(sess);

    const char *dbg_raw = "debugd";
    for (const char *p = dbg_raw; *p; ++p) {
        if (!lotus_apply_telex_pre_feed_correction(sess, LOTUS_IM_TELEX, false, *p)) {
            lotuskey_feed_char(sess, (unsigned char)*p);
        }
    }
    expect_str_eq("'debugd' preserved by sorted kEnglishDStems", "debugd", lotuskey_get_composing_text(sess));
    lotuskey_reset_session(sess);

    char box_raw[64];
    lotus_raw_keys_for_utf8("box", false, box_raw, sizeof(box_raw));
    expect_str_eq("raw_keys('box') escapes trailing 'x' -> 'boxx'", "boxx", box_raw);

    char thuow_raw[64];
    lotus_raw_keys_for_utf8("th\xc6\xb0\xe1\xbb\x9f", false, thuow_raw, sizeof(thuow_raw));
    expect_str_eq("raw_keys('thưở') -> 'thuwowr'", "thuwowr", thuow_raw);

    /* 5. lotuskey_feed_key Backspace gating & whitespace commit */
    lotuskey_reset_session(sess);
    lotuskey_feed_key(sess, 0x08u, 'a', 0);
    expect_str_eq("feed_key(0x08, 'a') inserts 'a' instead of Backspace", "a", lotuskey_get_composing_text(sess));
    lotuskey_feed_key(sess, 0x08u, 'n', 0);
    expect_str_eq("feed_key(0x08, 'n') forms 'an'", "an", lotuskey_get_composing_text(sess));
    lotuskey_feed_key(sess, 0x00u, 0x7Fu, 0);
    expect_str_eq("feed_key(0, 0x7F) deletes 1 char -> 'a'", "a", lotuskey_get_composing_text(sess));
    int32_t ret_act = lotuskey_feed_key(sess, '\r', '\r', 0);
    expect_true("feed_key('\\r') commits composing word",
                ret_act == LOTUSKEY_ACTION_COMMIT && !lotuskey_is_composing(sess));

    lotuskey_destroy_session(sess);
}

static void feed_str_with_telex_prefeed(lotuskey_session_t sess, int im_mode, const char *s) {
    for (const char *p = s; *p; ++p) {
        if (!lotus_apply_telex_pre_feed_correction(sess, im_mode, false, *p)) {
            lotuskey_feed_char(sess, (unsigned char)*p);
        }
    }
}

static void test_qrst_regressions(void) {
    printf("\n--- Package Q/R Shared Rules, Smart Bilingual & Env Parser Tests ---\n");

    /* 1. Hybrid VNI 'u7o7' -> 'ươ', plus 'thuở'/'thưở' raw replay */
    lotuskey_session_t hyb = lotuskey_create_session();
    lotuskey_set_smart_bilingual(hyb, false);
    feed_typing_sequence_ex(hyb, LOTUS_IM_TELEX_VNI, false, false, false, "u7o7", NULL, 0, NULL, 0);
    expect_str_eq("Hybrid VNI u7o7 produces 'ươ'", "\xc6\xb0\xc6\xa1", lotuskey_get_composing_text(hyb));
    lotuskey_destroy_session(hyb);

    char raw_buf[64];
    lotus_raw_keys_for_utf8("thu\xe1\xbb\x9f", false, raw_buf, sizeof(raw_buf));
    expect_str_eq("raw_keys('thuở') emits 'thuowr'", "thuowr", raw_buf);

    lotuskey_session_t rep = lotuskey_create_session();
    lotuskey_set_input_method(rep, LOTUSKEY_INPUT_TELEX);
    lotuskey_set_smart_bilingual(rep, false);
    lotus_raw_keys_for_utf8("th\xc6\xb0\xe1\xbb\x9f", false, raw_buf, sizeof(raw_buf));
    lotus_replay_raw_keys(rep, raw_buf);
    expect_str_eq("Replay raw_keys('thưở') reproduces 'thưở'", "th\xc6\xb0\xe1\xbb\x9f", lotuskey_get_composing_text(rep));

    /* 2. Grammar profile Classic vs SEN Flex roundtrip */
    lotuskey_set_grammar_profile(rep, LOTUSKEY_GRAMMAR_CLASSIC);
    expect_int_eq("Grammar profile switches to Classic (0)", LOTUSKEY_GRAMMAR_CLASSIC, lotuskey_get_grammar_profile(rep));
    lotuskey_set_grammar_profile(rep, LOTUSKEY_GRAMMAR_SEN_FLEX);
    expect_int_eq("Grammar profile switches to SEN Flex (1)", LOTUSKEY_GRAMMAR_SEN_FLEX, lotuskey_get_grammar_profile(rep));

    /* 3. Smart bilingual English preservation & sorted kEnglishDStems guard */
    lotuskey_set_smart_bilingual(rep, true);
    lotuskey_reset_session(rep);
    feed_str_with_telex_prefeed(rep, LOTUS_IM_TELEX, "downd");
    expect_str_eq("kEnglishDStems['down'] + smart bilingual preserves 'downd'", "downd", lotuskey_get_composing_text(rep));

    const char *en_words[] = { "doom", "fatf", "etf", "apr", "acr" };
    for (size_t i = 0; i < sizeof(en_words) / sizeof(en_words[0]); ++i) {
        lotuskey_reset_session(rep);
        feed_str_with_telex_prefeed(rep, LOTUS_IM_TELEX, en_words[i]);
        char label[96];
        snprintf(label, sizeof(label), "Smart bilingual preserves '%s'", en_words[i]);
        expect_str_eq(label, en_words[i], lotuskey_get_composing_text(rep));
    }
    lotuskey_destroy_session(rep);

    /* 4. LOTUS_CASE_CAPITALIZE_FIRST with UTF-8 accented start */
    char cap_out[128];
    lotus_convert_text_bidirectional(
        "\xc4\x91\xe1\xba\xb9p l\xe1\xba\xafm",
        LOTUS_CHARSET_UNICODE, LOTUS_CHARSET_UNICODE, LOTUS_CASE_CAPITALIZE_FIRST,
        cap_out, sizeof(cap_out)
    );
    expect_str_eq("CASE_CAPITALIZE_FIRST capitalizes leading UTF-8 'đẹp lắm'", "\xc4\x90\xe1\xba\xb9p l\xe1\xba\xafm", cap_out);

    /* 5. lotus_env_parse_kv_line & lotus_env_parse_bool */
    char ek[64], ev[128];
    expect_true("lotus_env_parse_kv_line parses BOM + quoted value",
                lotus_env_parse_kv_line("\xef\xbb\xbfTHEME=\"dark\" # comment", ek, sizeof(ek), ev, sizeof(ev)));
    expect_str_eq("Parsed env key == THEME", "THEME", ek);
    expect_str_eq("Parsed env val == dark", "dark", ev);

    expect_true("lotus_env_parse_kv_line preserves value starting with '#' after whitespace",
                lotus_env_parse_kv_line("ACCENT_CUSTOM_HEX= #123456 # hex", ek, sizeof(ek), ev, sizeof(ev)));
    expect_str_eq("Parsed env hex == #123456", "#123456", ev);
    expect_true("lotus_env_parse_bool('true', false) == true", lotus_env_parse_bool("true", false));
    expect_true("lotus_env_parse_bool('off', true) == false", !lotus_env_parse_bool("off", true));
}

static void sim_explore_type(
    int im_mode,
    bool w2u,
    bool bracket,
    bool smart_bi,
    const char *keys,
    char *out_buf,
    size_t out_cap
) {
    lotuskey_session_t s = lotuskey_create_session();
    lotuskey_set_input_method(s, lotus_resolve_effective_input_method(im_mode));
    lotuskey_set_grammar_profile(s, LOTUSKEY_GRAMMAR_SEN_FLEX);
    lotuskey_set_smart_bilingual(s, smart_bi);
    lotuskey_set_modern_orthography(s, true);

    char raw_typed[512] = {0};
    size_t raw_len = 0;
    char last_bracket = 0;
    bool replayed = false;
    char committed[1024] = {0};

    for (size_t i = 0; keys[i] != '\0'; ++i) {
        char ch = keys[i];
        if (ch == '\b') {
            if (lotuskey_is_composing(s)) {
                lotus_backspace_composing_session(s, lotus_is_vni_input_method(im_mode), &replayed);
                lotus_raw_buffer_pop(raw_typed, &raw_len);
                last_bracket = 0;
            }
            continue;
        }
        LotusBracketAction br = lotus_apply_bracket_transform(s, im_mode, bracket, ch, &last_bracket, &replayed);
        if (br == LOTUS_BRACKET_REVERT_COMMIT) {
            lotus_raw_buffer_pop(raw_typed, &raw_len);
            const char *rem = lotuskey_get_composing_text(s);
            strncat(committed, rem ? rem : "", sizeof(committed) - strlen(committed) - 1u);
            size_t cl = strlen(committed);
            if (cl + 1u < sizeof(committed)) { committed[cl] = ch; committed[cl + 1u] = '\0'; }
            lotuskey_reset_session(s);
            raw_len = 0; raw_typed[0] = '\0'; replayed = false;
            continue;
        }
        if (br == LOTUS_BRACKET_TRANSFORMED) {
            lotus_raw_buffer_append(raw_typed, &raw_len, sizeof(raw_typed), ch);
            continue;
        }
        if (lotus_apply_initial_w_rule(s, im_mode, w2u, ch)) {
            lotus_raw_buffer_append(raw_typed, &raw_len, sizeof(raw_typed), ch);
            continue;
        }
        bool hyb_commit = false;
        if (lotus_apply_hybrid_vni_digit(s, im_mode, ch, &hyb_commit)) {
            if (hyb_commit) {
                const char *rem = lotuskey_get_composing_text(s);
                strncat(committed, rem ? rem : "", sizeof(committed) - strlen(committed) - 1u);
                size_t cl = strlen(committed);
                if (cl + 1u < sizeof(committed)) { committed[cl] = ch; committed[cl + 1u] = '\0'; }
                lotuskey_reset_session(s);
                raw_len = 0; raw_typed[0] = '\0'; replayed = false;
            } else {
                lotus_raw_buffer_append(raw_typed, &raw_len, sizeof(raw_typed), ch);
                replayed = false;
            }
            continue;
        }
        char eff = ch;
        bool is_word = false;
        lotus_prepare_typing_key(im_mode, lotuskey_get_composing_text(s), lotuskey_is_composing(s), ch, &eff, &is_word);
        if (!is_word) {
            if (lotuskey_is_composing(s)) {
                lotuskey_commit_word(s);
                const char *c = lotuskey_get_last_text(s);
                strncat(committed, c ? c : "", sizeof(committed) - strlen(committed) - 1u);
            }
            size_t cl = strlen(committed);
            if (cl + 1u < sizeof(committed)) { committed[cl] = ch; committed[cl + 1u] = '\0'; }
            raw_len = 0; raw_typed[0] = '\0'; replayed = false; last_bracket = 0;
            continue;
        }
        if (!lotus_apply_telex_pre_feed_correction(s, im_mode, replayed, eff)) {
            lotuskey_feed_char(s, (uint32_t)(unsigned char)eff);
            lotus_apply_telex_post_feed_correction(s, im_mode, eff);
        }
        lotus_raw_buffer_append(raw_typed, &raw_len, sizeof(raw_typed), ch);
        replayed = false;
    }

    const char *comp = lotuskey_is_composing(s) ? lotuskey_get_composing_text(s) : "";
    snprintf(out_buf, out_cap, "%s%s", committed, comp ? comp : "");
    lotuskey_destroy_session(s);
}

static void test_explore_p0_p1_p2_regressions(void) {
    printf("\n--- Explore P0/P1/P2 Shared Rules & C-ABI Regressions ---\n");
    char out[256];

    /* 1. W / w2u=false / double-W undo family */
    const char *w_cases[][2] = {
        { "ww", "w" }, { "sww", "sw" }, { "Sww", "Sw" }, { "SWW", "SW" },
        { "pww", "pw" }, { "chww", "chw" }, { "thww", "thw" }, { "nghww", "nghw" },
        { "swwaggerAPI", "swaggerAPI" }, { "twwitter", "twitter" },
        { "swsw", "sws" }, { "twsw", "tws" }, { "wsw", "ws" },
        { "suww", "suw" }, { "sword", "sword" }, { "sww\b", "s" },
    };
    for (size_t i = 0; i < sizeof(w_cases) / sizeof(w_cases[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX, true, true, true, w_cases[i][0], out, sizeof(out));
        expect_str_eq(w_cases[i][0], w_cases[i][1], out);
    }

    sim_explore_type(LOTUS_IM_TELEX, false, true, true, "sw", out, sizeof(out));
    expect_str_eq("w2u=false 'sw' -> 'sw'", "sw", out);
    sim_explore_type(LOTUS_IM_TELEX, false, true, true, "thw", out, sizeof(out));
    expect_str_eq("w2u=false 'thw' -> 'thw'", "thw", out);
    sim_explore_type(LOTUS_IM_TELEX, false, true, true, "uw", out, sizeof(out));
    expect_str_eq("w2u=false 'uw' -> 'ư'", "\xc6\xb0", out);

    /* 2. Deferred d->đ & interleaved d+V+d / VNI / undo / English guards */
    const char *d_cases[][2] = {
        { "dodo", "\xc4\x91\xc3\xb4" },
        { "Dodo", "\xc4\x90\xc3\xb4" },
        { "DODO", "\xc4\x90\xc3\x94" },
        { "dodos", "\xc4\x91\xe1\xbb\x91" },
        { "dodon", "\xc4\x91\xc3\xb4n" },
        { "dodong", "\xc4\x91\xc3\xb4ng" },
        { "dodocj", "\xc4\x91\xe1\xbb\x99" "c" },
        { "dede", "\xc4\x91\xc3\xaa" },
        { "dedem", "\xc4\x91\xc3\xaa" "m" },
        { "dada", "\xc4\x91\xc3\xa2" },
        { "dadau", "\xc4\x91\xc3\xa2u" },
        { "dodw", "\xc4\x91\xc6\xa1" },
        { "dudw", "\xc4\x91\xc6\xb0" },
        { "dadw", "\xc4\x91\xc4\x83" },
        { "disd", "\xc4\x91\xc3\xad" },
        { "desd", "\xc4\x91\xc3\xa9" },
        { "desde", "\xc4\x91\xe1\xba\xbf" },
        { "doodd", "d\xc3\xb4" "d" },
        { "deed", "deed" },
        { "ddns", "ddns" },
        { "ddos", "\xc4\x91\xc3\xb3" },
    };
    for (size_t i = 0; i < sizeof(d_cases) / sizeof(d_cases[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX, true, true, true, d_cases[i][0], out, sizeof(out));
        expect_str_eq(d_cases[i][0], d_cases[i][1], out);
    }
    sim_explore_type(LOTUS_IM_VNI, true, true, true, "do9o6", out, sizeof(out));
    expect_str_eq("VNI 'do9o6' -> 'đô'", "\xc4\x91\xc3\xb4", out);

    /* 3. CamelCase, developer identifiers & Smart Bilingual circumflex undo */
    const char *id_cases[][2] = {
        { "useEffect", "useEffect" },
        { "useRef", "useRef" },
        { "swaggerAPI", "swaggerAPI" },
        { "nextjs", "nextjs" },
        { "useEffect\b", "useEffec" },
        { "aaa", "aa" },
        { "ooo", "oo" },
        { "eee", "ee" },
        { "bass", "bass" },
        { "diff", "diff" },
        { "buff", "buff" },
    };
    for (size_t i = 0; i < sizeof(id_cases) / sizeof(id_cases[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX, true, true, true, id_cases[i][0], out, sizeof(out));
        expect_str_eq(id_cases[i][0], id_cases[i][1], out);
    }

    /* 4. Hybrid Telex+VNI technical codes vs Vietnamese words */
    const char *hyb_cases[][2] = {
        { "sha256", "sha256" },
        { "base64", "base64" },
        { "ipv6", "ipv6" },
        { "k8s", "k8s" },
        { "i18n", "i18n" },
        { "a11y", "a11y" },
        { "utf8", "utf8" },
        { "oauth2", "oauth2" },
        { "ba11", "ba1" },
        { "bas1", "ba1" },
        { "to1s", "tos" },
        { "a6a", "aa" },
        { "du7o7c5", "d\xc6\xb0\xe1\xbb\xa3" "c" },
        { "d9u7o7c5", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "u7ow", "\xc6\xb0\xc6\xa1" },
        { "uwo7", "\xc6\xb0\xc6\xa1" },
    };
    for (size_t i = 0; i < sizeof(hyb_cases) / sizeof(hyb_cases[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX_VNI, true, true, true, hyb_cases[i][0], out, sizeof(out));
        expect_str_eq(hyb_cases[i][0], hyb_cases[i][1], out);
    }

    /* 5. Brackets in code expressions vs valid Vietnamese + Backspace retype 'o' after 'ư' */
    sim_explore_type(LOTUS_IM_TELEX, true, true, true, "foo[i]", out, sizeof(out));
    expect_str_eq("Bracket code 'foo[i]'", "foo[i]", out);
    sim_explore_type(LOTUS_IM_TELEX, true, true, true, "map[k]", out, sizeof(out));
    expect_str_eq("Bracket code 'map[k]'", "map[k]", out);
    sim_explore_type(LOTUS_IM_TELEX, true, true, true, "tr]ng", out, sizeof(out));
    expect_str_eq("Bracket VN 'tr]ng'", "tr\xc6\xb0ng", out);
    sim_explore_type(LOTUS_IM_TELEX, true, true, true, "thuwowr\bo", out, sizeof(out));
    expect_str_eq("BS retype 'thuwowr\\bo' -> 'thươ'", "th\xc6\xb0\xc6\xa1", out);

    /* 6. Exhaustive Vietnamese Telex audit P0/P1/P2 fixes + safety checks */
    const char *exhaust_sb_on[][2] = {
        /* P0: oao / oeo rhymes */
        { "ngoao", "ngoao" },
        { "ngoaof", "ngo\xc3\xa0o" },
        { "ngoafo", "ngo\xc3\xa0o" },
        { "khoeo", "khoeo" },
        { "khoefo", "kho\xc3\xa8o" },
        { "ngoejo", "ngo\xe1\xba\xb9o" },
        { "ddoao", "\xc4\x91oao" },
        { "ddoafo", "\xc4\x91o\xc3\xa0o" },
        /* P0: open uơ vs closed ươ */
        { "uow", "u\xc6\xa1" },
        { "huow", "hu\xc6\xa1" },
        { "thuowr", "thu\xe1\xbb\x9f" },
        { "quow", "qu\xc6\xa1" },
        { "thuwowr", "th\xc6\xb0\xe1\xbb\x9f" },
        { "thuowng", "th\xc6\xb0\xc6\xa1ng" },
        /* P1 + P2: early-w ươ & delayed 2nd w */
        { "thuwong", "th\xc6\xb0\xc6\xa1ng" },
        { "thuwongw", "th\xc6\xb0\xc6\xa1ng" },
        { "buwongw", "b\xc6\xb0\xc6\xa1ng" },
        { "dduwocj", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "dduwocjw", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "dduwocwj", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "dduwojcw", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "uwocs", "\xc6\xb0\xe1\xbb\x9b" "c" },
        { "ruwouj", "r\xc6\xb0\xe1\xbb\xa3u" },
        { "thuwongww", "thuongw" },
        /* P1: ưu + delayed w */
        { "cusuw", "c\xe1\xbb\xa9u" },
        { "huxuw", "h\xe1\xbb\xafu" },
        { "ddusuw", "\xc4\x91\xe1\xbb\xa9u" },
        { "dusduw", "\xc4\x91\xe1\xbb\xa9u" },
        /* P1: Smart Bilingual mid-word restore on deferred circumflex across coda */
        { "nguyexne", "nguy\xe1\xbb\x85n" },
        { "quyexne", "quy\xe1\xbb\x85n" },
        { "biexnge", "bi\xe1\xbb\x85ng" },
        { "biexneg", "bi\xe1\xbb\x85ng" },
        { "buoxngo", "bu\xe1\xbb\x97ng" },
        /* P1: w2u after đ / gi */
        { "ddw", "\xc4\x91\xc6\xb0" },
        { "ddws", "\xc4\x91\xe1\xbb\xa9" },
        { "giw", "gi\xc6\xb0" },
        { "giwax", "gi\xe1\xbb\xaf" "a" },
        /* P2: Safe deferred d->đ & d-stems */
        { "defd", "\xc4\x91\xc3\xa8" },
        { "derd", "\xc4\x91\xe1\xba\xbb" },
        { "dird", "\xc4\x91\xe1\xbb\x89" },
        { "durd", "\xc4\x91\xe1\xbb\xa7" },
        { "dadf", "\xc4\x91\xc3\xa0" },
        { "dodf", "\xc4\x91\xc3\xb2" },
        { "dudj", "\xc4\x91\xe1\xbb\xa5" },
        { "dodaf", "\xc4\x91o\xc3\xa0" },
        { "dodef", "\xc4\x91o\xc3\xa8" },
        { "dudocjw", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        /* English & safety guards must stay intact */
        { "wwas", "was" },
        { "with", "with" },
        { "dads", "dads" },
        { "duds", "duds" },
        { "dead", "dead" },
        { "beef", "beef" },
        { "door", "door" },
        { "does", "does" },
        { "goes", "goes" },
        { "guys", "guys" },
        { "downd", "downd" },
        /* Step 3: Non-adjacent / intervening undo & illegal rhyme guards (SB=1) */
        { "anhana", "anhana" },
        { "achana", "achana" },
        { "anha", "anha" },
        { "anhw", "anhw" },
        { "achw", "achw" },
        { "anaa", "ana" },
        { "canaa", "cana" },
        { "conoo", "cono" },
        { "tenee", "tene" },
        { "bangww", "bangw" },
        { "tanss", "tans" },
        { "banana", "banana" },
        { "canada", "canada" },
        { "panama", "panama" },
        { "protocol", "protocol" },
        { "economy", "economy" },
        { "database", "database" },
        { "developer", "developer" },
        { "parameter", "parameter" },
        { "aia", "aia" },
        { "aoo", "aoo" },
        { "eoe", "eoe" },
        { "oee", "oee" },
        { "ayw", "ayw" },
        { "auw", "auw" },
        { "iuw", "iuw" },
        { "beene", "beene" },
        { "queene", "queene" },
        { "mamaa", "mamaa" },
        { "comoo", "comoo" },
        { "themee", "themee" },
        { "giuw", "gi\xc6\xb0" },
        { "giuwx", "gi\xe1\xbb\xaf" },
    };
    for (size_t i = 0; i < sizeof(exhaust_sb_on) / sizeof(exhaust_sb_on[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX, true, true, true, exhaust_sb_on[i][0], out, sizeof(out));
        expect_str_eq(exhaust_sb_on[i][0], exhaust_sb_on[i][1], out);
    }

    /* Verify Smart Bilingual OFF + w2u OFF also passes oao/oeo/uơ/ươ/ưu/dd & non-adjacent undo + illegal rhymes */
    const char *exhaust_sb_off[][2] = {
        { "khoefo", "kho\xc3\xa8o" },
        { "thuowr", "thu\xe1\xbb\x9f" },
        { "buwongw", "b\xc6\xb0\xc6\xa1ng" },
        { "dduwocjw", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "cusuw", "c\xe1\xbb\xa9u" },
        { "nguyexne", "nguy\xe1\xbb\x85n" },
        { "dadf", "\xc4\x91\xc3\xa0" },
        { "was", "was" },
        { "anhana", "anhana" },
        { "achana", "achana" },
        { "anha", "anha" },
        { "anhw", "anhw" },
        { "achw", "achw" },
        { "anaa", "ana" },
        { "canaa", "cana" },
        { "conoo", "cono" },
        { "tenee", "tene" },
        { "bangww", "bangw" },
        { "tanss", "tans" },
        { "banana", "banana" },
        { "canada", "canada" },
        { "panama", "panama" },
        { "protocol", "protocol" },
        { "economy", "economy" },
        { "database", "database" },
        { "developer", "developer" },
        { "parameter", "parameter" },
        { "aia", "aia" },
        { "aoo", "aoo" },
        { "eoe", "eoe" },
        { "oee", "oee" },
        { "ayw", "ayw" },
        { "auw", "auw" },
        { "iuw", "iuw" },
        { "beene", "beene" },
        { "queene", "queene" },
        { "mamaa", "mamaa" },
        { "comoo", "comoo" },
        { "themee", "themee" },
    };
    for (size_t i = 0; i < sizeof(exhaust_sb_off) / sizeof(exhaust_sb_off[0]); ++i) {
        sim_explore_type(LOTUS_IM_TELEX, false, false, false, exhaust_sb_off[i][0], out, sizeof(out));
        expect_str_eq(exhaust_sb_off[i][0], exhaust_sb_off[i][1], out);
    }
}

int main(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    printf("=== LotusKey Shared Engine Rules Unit Tests ===\n");
    test_input_methods_and_hybrid();
    test_w2u_and_brackets();
    test_raw_keys_and_utf8_helpers();
    test_word_restore_policy();
    test_macro_lookup();
    test_bidirectional_charset_conversion();
    test_quick_telex();
    test_charset_fast_lookup();
    test_goi_f_regressions();
    test_package_i_regressions();
    test_mnop_regressions();
    test_qrst_regressions();
    test_explore_p0_p1_p2_regressions();

    printf("\n=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
