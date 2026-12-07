#ifndef LOTUSKEY_WIN_SETTINGS_WINDOW_H
#define LOTUSKEY_WIN_SETTINGS_WINDOW_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "app_tracker.h"
#include "lotus_charset.h"
#include "lotus_strings.h"
#include "lotus_theme.h"
#include "tray_icons.h"
#include "ui_a11y_win.h"
#include "ui_theme_win.h"
#include "win_config.h"

namespace lotus::win {

constexpr int kSettingsWidthDip = 460;
constexpr int kLabelColumnDip   = 108;

enum class SettingsTab {
    Rules = 0,
    Macros = 1,
    Apps = 2,
    System = 3
};

enum class MacroValidationStatus {
    Valid = 0,
    Empty = 1,
    InvalidKey = 2
};

struct MacroValidationResult {
    MacroValidationStatus status = MacroValidationStatus::Valid;
    std::wstring error_message;
};

/// Pure macro key/value validator returning localized LOTUS_STR_ERR_MACRO_* messages.
MacroValidationResult validate_macro_entry(
    const std::string& raw_key_utf8,
    const std::string& raw_val_utf8,
    LotusLang lang
);

/// Formats a single AppSpecialCase entry as a clean "exe:rule" line for the Apps tab.
std::string format_special_case_entry(const std::string& exe, const AppSpecialCase& sc);

enum class SettingsItemId {
    None = 0,

    // Header (Single Unified VI/EN Anchor)
    HeaderEnableSwitch,

    // Essential Rows
    ImTelex,
    ImVni,
    ImTelexVni,
    DropdownCharset,
    DropdownToggleKey,
    DropdownIconStyle,
    DropdownOffPair,

    // Compact <-> Expanded toggle
    BtnToggleExpand,

    // 4 Unnumbered Tabs
    TabRules,
    TabMacros,
    TabApps,
    TabSystem,

    // Tab 1: Rules
    DropdownRestoreKey,
    OptFreeTone,
    OptModern,
    OptW2u,
    OptBracket,
    OptBilingual,
    OptQuickTelex,
    OptGraveMenu,

    // Tab 2: Macros
    OptMacroEnable,
    MacroModeAuto,
    MacroModeHotkey,
    MacroHotkeyRecorder,
    BtnMacroHotkeyReset,
    MacroPresetTab,
    MacroPresetCtrlSpace,
    MacroPresetShiftSpace,
    MacroPresetAltSpace,
    MacroPresetF2,
    OptMacroCap,
    OptMacroOff,
    BtnMacroAdd,
    BtnMacroDel,
    BtnMacroImport,
    BtnMacroExport,
    MacroRow,

    // Tab 3: Apps
    OptPerApp,
    OptDisableUrl,
    BtnExcludedAdd,
    BtnExcludedDel,
    ExcludedAppRow,
    BtnSpecialAdd,
    BtnSpecialDel,
    SpecialCaseRow,

    // Tab 4: System
    SysLangVi,
    SysLangEn,
    ThemeAuto,
    ThemeDark,
    ThemeLight,
    AccentSystem,
    AccentLotus,
    AccentCustom,
    BtnAccentPicker,
    SurfaceAdaptive,
    SurfaceSolid,
    OptTintTray,
    OptAutostart,
    OptRunAdmin,
    OptSound,
    OptUseIme,
    OptImeBrowser,
    OptImeUwp,

    // Footer
    BtnOpenConverter,
    BtnResetDefaults
};

enum class SettingsItemKind {
    ToggleSwitch = 0,
    SegmentedPill = 1,
    Dropdown = 2,
    ExpandToggle = 3,
    TabButton = 4,
    Checkbox = 5,
    ActionButton = 6,
    ListRow = 7,
    ColorSwatch = 8,
    StatusToggle = 9,
    HotkeyRecorder = 10
};

enum class SettingsEditId {
    MacroSearch = 0,
    MacroKey = 1,
    MacroVal = 2,
    ExcludedAppInput = 3,
    SpecialCaseInput = 4,
    AccentHexInput = 5
};

struct SettingsItemRect {
    SettingsItemId id = SettingsItemId::None;
    SettingsItemKind kind = SettingsItemKind::ActionButton;
    RECT rect{};
    RECT label_rect{};
    bool has_label = false;
    bool interactive = true;
    bool checked = false;
    bool selected = false;
    bool enabled = true;
    bool primary_accent = false;
    bool muted = false;
    int extra_index = -1;
    std::wstring label;
    std::wstring value_text;
};

struct SettingsEditPlacement {
    SettingsEditId id = SettingsEditId::MacroSearch;
    RECT frame_rect{};
    RECT edit_rect{};
    bool visible = false;
    bool enabled = true;
    std::wstring cue_text;
};

struct SettingsLayout {
    int width_px = 460;
    int height_px = 0;
    int label_col_px = 108;
    UINT dpi = 96;
    bool expanded = false;
    SettingsTab active_tab = SettingsTab::Rules;

    RECT header_rect{};
    RECT header_icon_rect{};
    RECT icon_pair_basic_rect{};
    RECT tab_strip_rect{};
    RECT macro_list_rect{};
    RECT macro_error_rect{};
    RECT macro_hotkey_hint_rect{};
    RECT excluded_list_rect{};
    RECT special_list_rect{};
    RECT icon_pair_system_rect{};
    RECT accent_swatch_rect{};
    RECT footer_rect{};

    std::wstring macro_hotkey_hint_text;
    bool macro_hotkey_is_error = false;
    bool macro_hotkey_is_warn = false;
    bool macro_hotkey_recording = false;

    std::vector<int> divider_ys;
    std::vector<RECT> segmented_tracks;
    std::vector<SettingsItemRect> items;
    std::vector<SettingsEditPlacement> edits;
    std::vector<int> filtered_macro_indices;
    std::vector<std::string> special_case_keys;
};

struct SettingsCallbacks {
    std::function<void(const WinConfig& updated_cfg, bool toggled_enabled, bool autostart_changed)> on_config_changed;
    std::function<void(const LotusMacroTable& updated_macros)> on_macros_changed;
    std::function<void(bool recording)> on_macro_recording_changed;
    std::function<void()> on_open_converter;
    std::function<void(const WinConfig& reset_cfg)> on_reset_defaults;
};

/// Computes deterministic 460px-wide (108px label column) Settings UI layout at `dpi`.
SettingsLayout compute_settings_layout(
    const WinConfig& cfg,
    const LotusMacroTable& macros,
    bool expanded,
    SettingsTab active_tab,
    const std::string& macro_filter_utf8,
    int macro_scroll,
    int excluded_scroll,
    int special_scroll,
    int selected_macro_idx,
    int selected_excluded_idx,
    int selected_special_idx,
    const std::wstring& macro_error_msg,
    UINT dpi,
    bool macro_hotkey_recording = false,
    const std::wstring& macro_hotkey_preview = L"",
    const std::wstring& macro_hotkey_feedback = L"",
    bool macro_hotkey_is_error = false,
    bool macro_hotkey_is_warn = false
);

int hit_test_settings(const SettingsLayout& layout, POINT client_pt);

/// Adaptive Win32 Settings Window (460px, Compact <-> Expanded, 4 unnumbered tabs, Instant-Apply).
class SettingsWindow {
public:
    SettingsWindow() = default;
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    bool create(HINSTANCE hinstance, HWND owner_hwnd);
    void destroy();

    void show(
        const WinConfig& cfg,
        const LotusMacroTable& macros,
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens,
        UINT dpi
    );
    void hide();
    bool is_visible() const;

    void set_config_dir(const std::string& dir_utf8);
    void set_callbacks(SettingsCallbacks callbacks);

    void update_state(
        const WinConfig& cfg,
        const LotusMacroTable& macros,
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens
    );
    void refresh_theme(
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens
    );
    void set_dpi(UINT dpi, const RECT* suggested_rect = nullptr);

    // State & test helpers
    void set_expanded(bool expanded);
    void set_active_tab(SettingsTab tab);
    bool is_expanded() const { return expanded_; }
    SettingsTab active_tab() const { return active_tab_; }
    const WinConfig& config() const { return cfg_; }
    const LotusMacroTable& macros() const { return macros_; }
    const SettingsLayout& current_layout() const { return layout_; }
    const std::wstring& macro_error() const { return macro_error_; }
    bool is_macro_hotkey_recording() const { return macro_hotkey_recording_; }
    const std::wstring& macro_hotkey_preview() const { return macro_hotkey_preview_; }
    const std::wstring& macro_hotkey_feedback() const { return macro_hotkey_feedback_; }
    bool is_macro_hotkey_error() const { return macro_hotkey_is_error_; }
    bool is_macro_hotkey_warn() const { return macro_hotkey_is_warn_; }
    HWND hwnd() const { return hwnd_; }

    /// Programmatic click / input helpers for UI actions and unit testing.
    bool click_item_by_id(SettingsItemId id);
    bool add_or_update_macro(const std::string& raw_key_utf8, const std::string& raw_val_utf8);
    bool delete_selected_macro();
    bool import_macros_from_file(const std::string& path_utf8);
    bool export_macros_to_file(const std::string& path_utf8) const;
    bool add_excluded_app(const std::string& raw_exe_utf8);
    bool delete_selected_excluded_app();
    bool add_special_case(const std::string& raw_spec_utf8);
    bool delete_selected_special_case();
    bool apply_custom_accent_hex(const std::string& hex_utf8);

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void create_child_edits();
    void update_edit_styles_and_fonts();
    void sync_edit_placements_and_cues();
    void sync_hex_edit_from_config();
    void recompute_layout_only();
    void rebuild_layout_and_resize();
    void apply_chrome();
    void paint(HDC target_dc, const RECT* dirty_rect = nullptr);

    void persist_and_notify_config(bool toggled_enabled, bool autostart_changed);
    void persist_and_notify_macros();
    void activate_item(const SettingsItemRect& item);
    void open_dropdown_for_item(SettingsItemId id);
    void open_accent_color_picker();
    void open_macro_import_dialog();
    void open_macro_export_dialog();
    void move_focus(int delta);
    void cycle_focus_tab(int delta);
    void handle_edit_change(int ctrl_id);
    std::string get_edit_utf8(HWND edit) const;
    void set_edit_utf8(HWND edit, const std::string& utf8);
    void set_macro_hotkey_recording(bool recording);
    void cancel_macro_hotkey_recording(bool sync_warning = true);
    void sync_macro_hotkey_warning_from_config();
    void apply_macro_hotkey_preset(const char* preset_canonical);
    bool handle_macro_hotkey_keydown(WPARAM wParam, LPARAM lParam);
    bool handle_macro_hotkey_keyup(WPARAM wParam, LPARAM lParam);

    GdiplusSession gdiplus_;
    UiFontCache font_cache_;
    UiOffscreenBuffer backbuffer_;
    LotusAccessibleWindowSlot a11y_slot_;
    HINSTANCE hinstance_ = nullptr;
    HWND owner_hwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT edit_font_ = nullptr;
    HBRUSH edit_bg_brush_ = nullptr;
    UINT last_edit_font_dpi_ = 0;
    uint32_t last_edit_bg_rgb_ = 0;
    bool last_edit_dark_ = false;
    bool has_last_edit_style_ = false;
    HWND edit_ctrls_[6]{};
    WNDPROC orig_edit_procs_[6]{};

    UINT dpi_ = 96;
    std::string config_dir_;
    WinConfig cfg_{};
    LotusMacroTable macros_{};
    LotusThemeTokens app_tokens_{};
    LotusThemeTokens tray_tokens_{};
    SettingsCallbacks callbacks_{};
    ThemeDropdownPopup dropdown_;
    SettingsLayout layout_{};

    bool expanded_ = false;
    SettingsTab active_tab_ = SettingsTab::Rules;
    std::string macro_filter_;
    int macro_scroll_ = 0;
    int excluded_scroll_ = 0;
    int special_scroll_ = 0;
    int selected_macro_idx_ = -1;
    int selected_excluded_idx_ = -1;
    int selected_special_idx_ = -1;
    std::wstring macro_error_;
    bool macro_hotkey_recording_ = false;
    std::wstring macro_hotkey_preview_;
    std::wstring macro_hotkey_feedback_;
    bool macro_hotkey_is_error_ = false;
    bool macro_hotkey_is_warn_ = false;

    int hovered_idx_ = -1;
    int focused_idx_ = -1;
    int pressed_idx_ = -1;
    bool has_press_down_ = false;
    int drag_scroll_target_ = 0; // 0=none, 1=macro, 2=excluded, 3=special
    SettingsItemId open_dropdown_id_ = SettingsItemId::None;
    bool mouse_tracking_ = false;
    bool suppress_edit_events_ = false;
    HICON app_icon_big_ = nullptr;
    HICON app_icon_small_ = nullptr;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_SETTINGS_WINDOW_H
