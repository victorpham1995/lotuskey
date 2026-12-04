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

        lotus_raw_buffer_append(raw_typed_out, &raw_len, raw_cap, ch);
        if (!lotus_apply_telex_pre_feed_correction(session, input_method_mode, replayed, eff)) {
            lotuskey_feed_char(session, (uint32_t)(unsigned char)eff);
            lotus_apply_telex_post_feed_correction(session, input_method_mode, eff);
        }
        replayed = false;
    }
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

    printf("\n=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
