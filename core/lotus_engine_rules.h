#ifndef LOTUS_ENGINE_RULES_H
#define LOTUS_ENGINE_RULES_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "lotuskey.h"
#include "lotus_charset.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LOTUS_IM_TELEX = 0,
    LOTUS_IM_VNI = 1,
    LOTUS_IM_TELEX_VNI = 2
} LotusInputMethodMode;

typedef enum {
    LOTUS_RESTORE_KEY_ESC = 0,
    LOTUS_RESTORE_KEY_SHIFT_BACKSPACE = 1,
    LOTUS_RESTORE_KEY_NONE = 2
} LotusRestoreKeyMode;

typedef enum {
    LOTUS_BRACKET_NONE = 0,
    LOTUS_BRACKET_TRANSFORMED = 1,
    LOTUS_BRACKET_REVERT_COMMIT = 2
} LotusBracketAction;

typedef enum {
    LOTUS_CASE_NONE = 0,
    LOTUS_CASE_UPPER = 1,
    LOTUS_CASE_LOWER = 2,
    LOTUS_CASE_TITLE = 3,
    LOTUS_CASE_CAPITALIZE_FIRST = 4
} LotusCaseTransform;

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

static inline bool lotus_ascii_isalnum(char c) {
    return lotus_ascii_isalpha(c) || lotus_ascii_isdigit(c);
}

/* Input method mode resolution and hybrid Telex+VNI translation */
lotuskey_input_method_t lotus_resolve_effective_input_method(int input_method_mode);
bool lotus_is_vni_input_method(int input_method_mode);
int lotus_parse_input_method_mode(const char *str);
const char *lotus_input_method_label(int input_method_mode);
const char *lotus_input_method_config_value(int input_method_mode);

char lotus_translate_vni_digit_for_hybrid(const char *composing_utf8, char key);
bool lotus_prepare_typing_key(
    int input_method_mode,
    const char *composing_utf8,
    bool is_composing,
    char in_key,
    char *out_effective_key,
    bool *out_is_word_char
);
bool lotus_apply_hybrid_vni_digit(
    lotuskey_session_t session,
    int input_method_mode,
    char orig_digit,
    bool *out_commit_digit
);

/* UTF-8, tone inspection, raw key reconstruction, and raw buffer helpers */
size_t lotus_utf8_codepoint_count(const char *utf8_str);
size_t lotus_utf8_common_prefix_bytes(const char *a, const char *b);
bool lotus_has_non_ascii(const char *utf8_str);
uint8_t lotus_telex_tone_for_key(char key);
uint8_t lotus_active_tone_of_utf8(const char *utf8_str);
void lotus_raw_keys_for_utf8(const char *utf8_str, bool is_vni, char *out, size_t out_cap);
void lotus_replay_raw_keys(lotuskey_session_t session, const char *raw_keys);
bool lotus_backspace_composing_session(lotuskey_session_t session, bool is_vni, bool *out_replayed);

void lotus_raw_buffer_append(char *buf, size_t *len, size_t cap, char c);
void lotus_raw_buffer_pop(char *buf, size_t *len);

/* Quick shorthand rules (initial w -> ư / W -> Ư, [ ] -> ơ ư) and Telex tone corrections */
bool lotus_apply_initial_w_rule(
    lotuskey_session_t session,
    int input_method_mode,
    bool w2u_enabled,
    char key
);

bool lotus_apply_quick_telex(
    lotuskey_session_t session,
    int input_method_mode,
    bool quick_telex_enabled,
    const char *raw_typed,
    char key
);

LotusBracketAction lotus_apply_bracket_transform(
    lotuskey_session_t session,
    int input_method_mode,
    bool bracket_transform_enabled,
    char key,
    char *last_bracket_key,
    bool *out_replayed
);

bool lotus_apply_telex_pre_feed_correction(
    lotuskey_session_t session,
    int input_method_mode,
    bool replayed_after_backspace,
    char key
);

bool lotus_apply_telex_post_feed_correction(
    lotuskey_session_t session,
    int input_method_mode,
    char key
);

/* Word restore policy helpers (Esc / Shift+Backspace / None) */
int lotus_parse_restore_key_mode(const char *str);
const char *lotus_restore_key_name(int restore_mode);
bool lotus_should_restore_word(
    int restore_mode,
    bool is_composing,
    bool is_esc,
    bool is_backspace,
    bool shift_held
);
bool lotus_resolve_restore_raw_word(
    lotuskey_session_t session,
    const char *raw_typed,
    char *out_raw,
    size_t out_cap
);

/* Macro table lookup and bidirectional charset conversion wrapping include/lotus_charset.h */
void lotus_rules_macro_load(LotusMacroTable *table, const char *filepath);
bool lotus_rules_macro_lookup(
    const LotusMacroTable *table,
    const char *word,
    bool auto_capitalize,
    char *out_buf,
    size_t out_cap
);
bool lotus_rules_macro_expand_word(
    const LotusMacroTable *table,
    bool macro_enabled,
    bool auto_capitalize,
    const char *composed_word,
    const char *raw_word,
    char *out_buf,
    size_t out_cap
);

int lotus_normalize_charset_id(int charset_id);
void lotus_utf8_tolower(const char *src, char *out, size_t out_cap);
void lotus_utf8_to_title_case(const char *src, char *out, size_t out_cap);
void lotus_convert_text_bidirectional(
    const char *src_text,
    int src_charset_id,
    int dst_charset_id,
    int case_transform,
    char *out_buf,
    size_t out_cap
);

/* Macro trigger mode & custom hotkey contract (shared across Windows + Linux + C99 core) */
typedef enum {
    LOTUS_MACRO_TRIGGER_AUTO = 0,
    LOTUS_MACRO_TRIGGER_HOTKEY = 1
} LotusMacroTriggerMode;

enum {
    LOTUS_MOD_CTRL  = 1u << 0,
    LOTUS_MOD_ALT   = 1u << 1,
    LOTUS_MOD_SHIFT = 1u << 2
};

typedef enum {
    LOTUS_HOTKEY_OK = 0,
    LOTUS_HOTKEY_WARN = 1,
    LOTUS_HOTKEY_ERR_INVALID = 2,
    LOTUS_HOTKEY_ERR_PLAIN_ALNUM = 3,
    LOTUS_HOTKEY_ERR_EDIT_NAV = 4,
    LOTUS_HOTKEY_ERR_OS_RESERVED = 5
} LotusHotkeyValidationStatus;

typedef struct {
    uint32_t mods;      /* LOTUS_MOD_CTRL | LOTUS_MOD_ALT | LOTUS_MOD_SHIFT */
    uint32_t vk_code;   /* Portable Win32-compatible VK code */
    char canonical[32]; /* Normalized key string, e.g. "Tab", "Ctrl+Space", "Alt+E" */
} LotusMacroHotkey;

int lotus_parse_macro_trigger_mode(const char *str);
const char *lotus_macro_trigger_mode_name(int mode);
bool lotus_macro_hotkey_parse(const char *str, LotusMacroHotkey *out);
void lotus_macro_hotkey_format(uint32_t mods, uint32_t vk_code, char *out, size_t out_cap);
void lotus_macro_hotkey_format_display(uint32_t mods, uint32_t vk_code, char *out, size_t out_cap);
LotusHotkeyValidationStatus lotus_macro_hotkey_validate(uint32_t mods, uint32_t vk_code, bool win_held);
bool lotus_macro_hotkey_matches(
    const LotusMacroHotkey *hk,
    uint32_t vk_code,
    bool ctrl_held,
    bool alt_held,
    bool shift_held,
    bool win_held
);

/* Hardened .env config line helpers (BOM strip, inline # strip, quote unwrapping) */
bool lotus_env_parse_kv_line(
    const char *line,
    char *key_out,
    size_t key_cap,
    char *val_out,
    size_t val_cap
);
bool lotus_env_parse_bool(const char *val, bool default_val);

#ifdef __cplusplus
}
#endif

#endif /* LOTUS_ENGINE_RULES_H */
