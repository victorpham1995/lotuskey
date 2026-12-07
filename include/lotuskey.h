#ifndef LOTUSKEY_H
#define LOTUSKEY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef LOTUSKEY_STATIC
    #define LOTUSKEY_API
#elif defined(_WIN32)
    #ifdef LOTUSKEY_BUILDING_DLL
        #define LOTUSKEY_API __declspec(dllexport)
    #else
        #define LOTUSKEY_API __declspec(dllimport)
    #endif
#elif defined(__GNUC__) && __GNUC__ >= 4
    #define LOTUSKEY_API __attribute__((visibility("default")))
#else
    #define LOTUSKEY_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque pointer to a typing session instance
typedef void* lotuskey_session_t;

/// Input method layout type
typedef enum {
    LOTUSKEY_INPUT_TELEX = 0,
    LOTUSKEY_INPUT_VNI = 1
} lotuskey_input_method_t;

/// Input grammar profile (0 = Classic Telex/VNI, 1 = SEN Flex free-order)
typedef enum {
    LOTUSKEY_GRAMMAR_CLASSIC = 0,
    LOTUSKEY_GRAMMAR_SEN_FLEX = 1
} lotuskey_grammar_profile_t;

/// Modifier bitmask flags for lotuskey_feed_key().
/// SHIFT and CAPSLOCK are non-blocking; CTRL, ALT, and SUPER cause passthrough.
typedef enum {
    LOTUSKEY_MOD_NONE     = 0u,
    LOTUSKEY_MOD_SHIFT    = 1u << 0,
    LOTUSKEY_MOD_CTRL     = 1u << 1,
    LOTUSKEY_MOD_ALT      = 1u << 2,
    LOTUSKEY_MOD_SUPER    = 1u << 3,
    LOTUSKEY_MOD_CAPSLOCK = 1u << 4
} lotuskey_modifier_flags_t;

/// Result action returned after feeding a keystroke to the session
typedef enum {
    LOTUSKEY_ACTION_PASSTHROUGH = 0, // Key not handled; let host application process it
    LOTUSKEY_ACTION_CONSUMED    = 1, // Key consumed internally; update composing text
    LOTUSKEY_ACTION_REPLACE     = 2, // Host should delete backspaces and insert text
    LOTUSKEY_ACTION_COMMIT      = 3, // Word committed to host application
    LOTUSKEY_ACTION_RESET       = 4  // Composition cancelled or cleared
} lotuskey_action_t;

// ============================================================================
// Lifecycle Management
// ============================================================================

/// Creates a new typing session with default Telex settings.
LOTUSKEY_API lotuskey_session_t lotuskey_create_session(void);

/// Destroys a typing session and frees all allocated memory.
LOTUSKEY_API void lotuskey_destroy_session(lotuskey_session_t session);

/// Resets session composition state (clears active buffer).
LOTUSKEY_API void lotuskey_reset_session(lotuskey_session_t session);

// ============================================================================
// Configuration
// ============================================================================

/// Sets the input method (0 = Telex, 1 = VNI).
LOTUSKEY_API void lotuskey_set_input_method(lotuskey_session_t session, lotuskey_input_method_t method);

/// Sets the grammar profile (0 = Classic, 1 = SEN Flex).
LOTUSKEY_API void lotuskey_set_grammar_profile(lotuskey_session_t session, int32_t profile);

/// Returns the active grammar profile (0 = Classic, 1 = SEN Flex).
LOTUSKEY_API int32_t lotuskey_get_grammar_profile(lotuskey_session_t session);

/// Enables or disables smart bilingual auto-restore.
LOTUSKEY_API void lotuskey_set_smart_bilingual(lotuskey_session_t session, bool enabled);

/// Enables or disables modern diacritic orthography (òa/òe vs oà/oè).
LOTUSKEY_API void lotuskey_set_modern_orthography(lotuskey_session_t session, bool enabled);

/// Enables or disables Quick Telex shorthand.
LOTUSKEY_API void lotuskey_set_quick_telex(lotuskey_session_t session, bool enabled);

// ============================================================================
// Keystroke Processing
// ============================================================================

/// Feeds a single UTF-8 codepoint into the session.
/// Returns the resulting action code (0..4).
LOTUSKEY_API int32_t lotuskey_feed_char(lotuskey_session_t session, uint32_t codepoint);

/// Feeds a backspace keystroke into the session.
/// Returns the resulting action code (0..4).
LOTUSKEY_API int32_t lotuskey_feed_backspace(lotuskey_session_t session);

/// Feeds a full key event with platform key code, ASCII char, and lotuskey_modifier_flags_t mask.
/// Keys with LOTUSKEY_MOD_SHIFT or LOTUSKEY_MOD_CAPSLOCK are processed normally;
/// keys with CTRL/ALT/SUPER or any unknown high modifier bit return LOTUSKEY_ACTION_PASSTHROUGH.
/// Recognizes Backspace across Win32 (0x08), X11 (0xFF08), Linux evdev (14), and macOS (0x33).
/// Returns the resulting action code (0..4).
LOTUSKEY_API int32_t lotuskey_feed_key(
    lotuskey_session_t session,
    uint32_t key_code,
    char char_code,
    uint32_t modifiers
);

/// Explicitly commits the current composing word (triggers Smart Bilingual and macro resolution).
/// Returns the resulting action code (0..4).
LOTUSKEY_API int32_t lotuskey_commit_word(lotuskey_session_t session);

/// Convenience function feeding character and extracting backspaces and replacement text directly.
LOTUSKEY_API int32_t lotuskey_feed_char_ex(
    lotuskey_session_t session,
    uint32_t codepoint,
    int32_t* out_backspaces,
    const char** out_text
);

/// Returns the action from the most recent feed call.
LOTUSKEY_API int32_t lotuskey_get_last_action(lotuskey_session_t session);

/// Returns the number of trailing UTF-16 code units to delete from the most recent feed call.
LOTUSKEY_API int32_t lotuskey_get_last_backspaces(lotuskey_session_t session);

/// Returns the replacement string to insert from the most recent feed call (valid until next feed).
LOTUSKEY_API const char* lotuskey_get_last_text(lotuskey_session_t session);

/// Returns true if the most recent commit action replaced the composed word (e.g. Smart Bilingual restore or Macro).
LOTUSKEY_API bool lotuskey_get_last_is_override(lotuskey_session_t session);

// ============================================================================
// Buffer & State Inspection
// ============================================================================

/// Checks whether the session is currently composing a syllable.
LOTUSKEY_API bool lotuskey_is_composing(lotuskey_session_t session);

/// Returns the current composing string (UTF-8 encoded, valid until next call).
LOTUSKEY_API const char* lotuskey_get_composing_text(lotuskey_session_t session);

/// Returns the raw typed ASCII string before Vietnamese transformation.
LOTUSKEY_API const char* lotuskey_get_raw_text(lotuskey_session_t session);

/// Appends preceding text into the session's context window for bilingual detection.
LOTUSKEY_API void lotuskey_append_context(lotuskey_session_t session, const char* context_word);

/// Synchronizes and arms the word immediately preceding the cursor when idle, enabling seamless post-commit tone edits and backspacing.
LOTUSKEY_API void lotuskey_sync_armed_word(lotuskey_session_t session, const char* before_context_utf8);

// ============================================================================
// Version & Metadata
// ============================================================================

/// Returns the SemVer string of the LotusKey Core engine (e.g. "1.0.0").
LOTUSKEY_API const char* lotuskey_get_version(void);

#ifdef __cplusplus
}
#endif

#endif // LOTUSKEY_H
