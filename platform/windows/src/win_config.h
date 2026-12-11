#ifndef LOTUSKEY_WIN_CONFIG_H
#define LOTUSKEY_WIN_CONFIG_H

#include <map>
#include <string>
#include <vector>

#include "lotus_charset.h"
#include "lotus_engine_rules.h"
#include "lotus_theme.h"

namespace lotus::win {

enum class ToggleShortcut {
    Both = 0,       // Ctrl+Shift AND Alt+Z
    CtrlShift = 1,  // Ctrl+Shift only
    AltZ = 2,       // Alt+Z only
    ShiftSpace = 3, // Shift+Space
    None = 4
};

struct AppSpecialCase {
    int enabled_override = -1;      // -1 = inherit global/per-app, 0 = force English, 1 = force Vietnamese
    bool browser_fix = false;       // Force browser autocomplete mitigation
    bool force_direct = false;      // Reserved for TSF/direct send preference
    int input_method_override = -1; // -1 = inherit global, 0=Telex, 1=VNI, 2=Telex+VNI
};

struct WinConfig {
    bool enabled = true;
    std::string ui_lang = "vi";

    int input_method = LOTUS_IM_TELEX;      // 0: Telex, 1: VNI, 2: Telex+VNI
    int charset = LOTUS_CHARSET_UNICODE;    // 0: NFC, 31: NFD, 27: TCVN3, 34: VNI Windows
    bool free_tone_marking = true;          // sen_flex vs classic
    bool modern_orthography = true;         // oa/oe/uy tone placement
    bool smart_bilingual = true;            // auto_correct / restore_invalid_word / spell_check
    bool w2u = true;
    bool bracket_transform = true;
    bool quick_telex = false;

    bool macro_enabled = true;
    int macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
    std::string macro_trigger_key = "Tab";
    LotusMacroHotkey macro_trigger_hotkey{ 0u, 0x09u, "Tab" };
    bool macro_in_off_mode = false;
    bool auto_capitalize_macro = true;

    bool per_app_remember = true;
    bool auto_disable_url_bar = true;
    bool compact_mode = true;
    bool autostart = true;

    ToggleShortcut toggle_shortcut = ToggleShortcut::Both;
    std::string mode_menu_key = "grave";    // "grave" or "None"
    int restore_key_mode = LOTUS_RESTORE_KEY_ESC;
    std::string icon_style = "flag";        // "flag" ("vn-flag"), "monogram", "lotus", "badge", "symbolic", "shield"
    std::string flag_variant = "us";        // "us", "uk", "e"

    LotusThemeConfig theme{};

    bool use_ime = false;
    bool ime_browser = true;
    bool ime_uwp = false;
    bool sound_enabled = true;
    bool run_as_admin = false;
    bool suppress_ime_conflict_prompt = false;

    std::vector<std::string> excluded_apps;
    std::map<std::string, AppSpecialCase> special_cases;
    std::map<std::string, bool> per_app_states;
};

class WinConfigManager {
public:
    static WinConfig default_config();
    static std::string default_config_dir();
    static std::string join_path(const std::string& base, const std::string& child);
    static std::string to_lower_ascii(const std::string& value);
    static bool ensure_directory_recursive(const std::string& dir_utf8);

    static ToggleShortcut parse_toggle_shortcut(const std::string& value);
    static std::string format_toggle_shortcut(ToggleShortcut shortcut);

    /// Loads config and macro table from `dir_utf8` (defaults to %APPDATA%\LotusKey when empty).
    /// Creates default config/macro files if the directory has no configuration yet.
    static bool load_from_dir(const std::string& dir_utf8, WinConfig& out_cfg, LotusMacroTable* out_macros = nullptr);

    /// Persists `cfg` to `<dir>/lotuskey.conf` (creating directories recursively).
    static bool save_to_dir(const std::string& dir_utf8, const WinConfig& cfg);

    /// Loads macro table from `<dir>/macros.conf` (fallback `<dir>/lotus_macros.conf`), seeding defaults if missing.
    static bool load_macros_from_dir(const std::string& dir_utf8, LotusMacroTable& out_macros);

    /// Saves macro table to `<dir>/macros.conf`.
    static bool save_macros_to_dir(const std::string& dir_utf8, const LotusMacroTable& macros);

    /// Applies a single `KEY=VALUE` line (supports both lotuskey.conf and config.env/DEFAULT_CONFIG keys).
    static bool apply_kv(const std::string& raw_key, const std::string& raw_val, WinConfig& cfg);

    /// Normalizes enum/range invariants after loading or editing.
    static void normalize(WinConfig& cfg);
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_CONFIG_H
