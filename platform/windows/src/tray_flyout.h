#ifndef LOTUSKEY_WIN_TRAY_FLYOUT_H
#define LOTUSKEY_WIN_TRAY_FLYOUT_H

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

#include "lotus_strings.h"
#include "lotus_theme.h"
#include "tray_icons.h"
#include "ui_a11y_win.h"
#include "ui_theme_win.h"
#include "win_config.h"

namespace lotus::win {

/// Canonical WM_APP message IDs coordinated with main.cpp (LOT-6 / LOT-7 / LOT-8 / LOT-9).
constexpr UINT kWmAppShowSettings     = WM_APP + 100;
constexpr UINT kWmAppOpenQuickMenu    = WM_APP + 101;
constexpr UINT kWmAppReloadConfig     = WM_APP + 102;
constexpr UINT kWmAppToggleEnabled    = WM_APP + 103;
constexpr UINT kWmAppActivateExisting = WM_APP + 104;
constexpr UINT kWmAppOpenConverter    = WM_APP + 105;
constexpr UINT kWmAppRestartApp       = WM_APP + 106;
constexpr UINT kWmAppTrayCallback     = WM_APP + 110;

constexpr int kTrayFlyoutWidthDip = 264;

enum class TraySubmenu {
    None = 0,
    Charset = 1,
    Options = 2,
    IconStyle = 3,
    OffPair = 4
};

enum class FlyoutItemKind {
    StatusHeader = 0,
    SectionCaption = 1,
    SegmentedRadio = 2,
    SubmenuHeader = 3,
    RadioOption = 4,
    CheckOption = 5,
    ActionRow = 6,
    DangerActionRow = 7,
    Separator = 8
};

enum class FlyoutItemId {
    None = 0,
    ToggleEnabled,

    CaptionInputMethod,
    ImTelex,
    ImVni,
    ImTelexVni,

    SubCharset,
    CsUnicode,
    CsCombining,
    CsTcvn3,
    CsVniWin,

    SubOptions,
    OptFreeTone,
    OptModern,
    OptW2u,
    OptBracket,
    OptBilingual,
    OptMacro,

    SubIconStyle,
    IcFlagVn,
    IcMonogram,
    IcBadge,
    IcLotus,
    IcSymbolic,
    IcShield,
    OptTintTray,

    SubOffPair,
    IcFlagUs,
    IcFlagUk,
    IcFlagE,

    ActionConverter,
    ActionSettings,
    ActionRestart,
    ActionQuit,

    Separator
};

struct FlyoutItemRect {
    FlyoutItemId id = FlyoutItemId::None;
    FlyoutItemKind kind = FlyoutItemKind::ActionRow;
    RECT rect{};
    bool interactive = true;
    bool checked = false;
    bool expanded = false;
    bool show_status_icon = false;
    int indent_level = 0;
    std::wstring label;
    std::wstring badge;
};

struct FlyoutLayout {
    int width_px = 264;
    int height_px = 0;
    UINT dpi = 96;
    RECT segmented_track_rect{};
    std::vector<FlyoutItemRect> items;
};

struct FlyoutActionResult {
    bool handled = false;
    bool config_changed = false;
    bool toggled_enabled = false;
    bool submenu_changed = false;
    bool should_dismiss = false;
    FlyoutItemId triggered_action = FlyoutItemId::None;
};

struct TrayCallbacks {
    std::function<void(bool new_enabled)> on_toggle_enabled;
    std::function<void(const WinConfig& updated_cfg)> on_config_changed;
    std::function<void()> on_open_settings;
    std::function<void()> on_open_converter;
    std::function<void()> on_restart;
    std::function<void()> on_quit;
};

/// Scales logical 96-DPI DIP units to physical pixels.
int scale_dip(int dip, UINT dpi);

/// Short human-readable shortcut label for the active ToggleShortcut (empty if None).
std::wstring format_toggle_shortcut_badge(ToggleShortcut shortcut);

/// Builds the localized tooltip string (< 128 wchar_t for NOTIFYICONDATAW::szTip).
std::wstring format_tray_tooltip(const WinConfig& cfg);

/// Computes the deterministic 2-tier 264dp flyout layout at the requested DPI.
FlyoutLayout compute_flyout_layout(const WinConfig& cfg, TraySubmenu expanded_submenu, UINT dpi);

/// Hit-tests a client coordinate against interactive items in `layout` (returns index or -1).
int hit_test_flyout(const FlyoutLayout& layout, POINT client_pt);

/// Computes monitor-work-area-clamped window bounds anchored cleanly near tray icon or cursor.
RECT compute_flyout_anchor_rect(
    POINT anchor_pt,
    const RECT* tray_icon_rect,
    const RECT& work_area,
    int width_px,
    int height_px,
    int gap_px
);

/// Applies a flyout item activation to `cfg` and `expanded_submenu` cleanly (unit-testable).
FlyoutActionResult apply_flyout_item_action(
    FlyoutItemId id,
    WinConfig& cfg,
    TraySubmenu& expanded_submenu
);

/// Custom 264px Adaptive Flyout popup window (Tier 1 + Tier 2 accordions + DWM rounded/acrylic styling).
class TrayFlyoutWindow {
public:
    TrayFlyoutWindow() = default;
    ~TrayFlyoutWindow();

    TrayFlyoutWindow(const TrayFlyoutWindow&) = delete;
    TrayFlyoutWindow& operator=(const TrayFlyoutWindow&) = delete;

    bool create(HINSTANCE hinstance, HWND owner_hwnd);
    void destroy();

    void show_at(
        POINT anchor_pt,
        const RECT* tray_icon_rect,
        const WinConfig& cfg,
        const LotusThemeTokens& tray_tokens,
        UINT dpi
    );
    void dismiss();
    bool is_visible() const;
    uint64_t last_dismiss_tick() const { return last_dismiss_tick_; }

    void update_state(const WinConfig& cfg, const LotusThemeTokens& tray_tokens);
    void set_dpi(UINT dpi);
    void set_action_callback(
        std::function<void(const FlyoutActionResult& res, const WinConfig& updated_cfg)> on_action
    );

    const FlyoutLayout& current_layout() const { return layout_; }
    TraySubmenu expanded_submenu() const { return expanded_submenu_; }
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void rebuild_layout_and_resize(bool anchor_from_current);
    void apply_dwm_style();
    void paint(HDC target_dc, const RECT* dirty_rect = nullptr);
    void activate_index(int index);
    void move_focus(int delta);
    int first_interactive_index() const;

    GdiplusSession gdiplus_;
    UiFontCache font_cache_;
    UiOffscreenBuffer backbuffer_;
    LotusAccessibleWindowSlot a11y_slot_;
    HINSTANCE hinstance_ = nullptr;
    HWND owner_hwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    WinConfig cfg_{};
    LotusThemeTokens tokens_{};
    TraySubmenu expanded_submenu_ = TraySubmenu::None;
    FlyoutLayout layout_{};
    POINT last_anchor_pt_{};
    RECT last_tray_rect_{};
    bool has_last_tray_rect_ = false;
    int hovered_index_ = -1;
    int focused_index_ = -1;
    int pressed_index_ = -1;
    bool has_press_down_ = false;
    bool mouse_tracking_ = false;
    bool suppressing_deactivate_ = false;
    uint64_t last_open_tick_ = 0;
    uint64_t last_dismiss_tick_ = 0;
    HICON app_icon_big_ = nullptr;
    HICON app_icon_small_ = nullptr;
    bool dwm_rounded_ok_ = false;
    bool last_dwm_valid_ = false;
    bool last_dwm_dark_ = false;
    bool last_dwm_hc_ = false;
    DWORD last_dwm_backdrop_ = 0;
    uint32_t last_dwm_border_rgb_ = 0;
    int last_dwm_w_ = 0;
    int last_dwm_h_ = 0;
    std::function<void(const FlyoutActionResult& res, const WinConfig& updated_cfg)> on_action_;
};

/// Manages Shell_NotifyIconW, TaskbarCreated recovery, left/right/double-click routing, and flyout lifecycle.
class TrayController {
public:
    static constexpr UINT kTrayIconId = 1;

    TrayController() = default;
    ~TrayController();

    TrayController(const TrayController&) = delete;
    TrayController& operator=(const TrayController&) = delete;

    bool initialize(
        HINSTANCE hinstance,
        HWND host_hwnd,
        const WinConfig& initial_cfg,
        TrayCallbacks callbacks = {},
        UINT initial_dpi = 96,
        bool install_shell_icon = true
    );
    void shutdown();

    /// Re-adds tray icon (called automatically on TaskbarCreated when explorer.exe restarts).
    bool reinstall_tray_icon();
    void remove_tray_icon();

    /// Updates config + theme tokens + tray icon/tooltip + visible flyout.
    void sync_config(const WinConfig& cfg);
    void refresh_theme();
    void set_dpi(UINT dpi);

    /// Opens or closes the 264px adaptive flyout at `cursor_pt` / tray icon rect.
    void show_flyout();
    void dismiss_flyout();

    /// Processes host window messages (TaskbarCreated, WM_APP_TRAY_CALLBACK, WM_SETTINGCHANGE, WM_DPICHANGED).
    /// Returns true if the message was handled by TrayController.
    bool handle_host_message(UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* out_result = nullptr);

    /// Deterministic tray mouse-notification handler (public for unit testing).
    void handle_tray_notification(WPARAM wParam, LPARAM lParam, bool allow_ui_popup = true);

    const WinConfig& config() const { return cfg_; }
    const LotusThemeTokens& tray_tokens() const { return tray_tokens_; }
    UINT taskbar_created_msg() const { return taskbar_created_msg_; }
    UINT current_dpi() const { return dpi_; }
    HICON current_hicon() const { return current_hicon_; }
    bool icon_installed() const { return icon_installed_; }
    bool flyout_visible() const { return flyout_.is_visible(); }
    const TrayFlyoutWindow& flyout() const { return flyout_; }

private:
    void update_shell_icon(bool add_if_missing);
    void handle_flyout_action(const FlyoutActionResult& res, const WinConfig& updated_cfg);
    void invoke_toggle(bool toggled_from_left_click);
    void invoke_open_settings();
    void invoke_open_converter();
    void invoke_restart();
    void invoke_quit();

    GdiplusSession gdiplus_;
    HINSTANCE hinstance_ = nullptr;
    HWND host_hwnd_ = nullptr;
    UINT taskbar_created_msg_ = 0;
    UINT dpi_ = 96;
    bool initialized_ = false;
    bool shell_icon_enabled_ = true;
    bool icon_installed_ = false;

    WinConfig cfg_{};
    LotusThemeTokens tray_tokens_{};
    TrayCallbacks callbacks_{};
    TrayIconCache icon_cache_;
    HICON current_hicon_ = nullptr;
    HICON last_nid_hicon_ = nullptr;
    std::wstring last_nid_tip_;
    HICON host_icon_big_ = nullptr;
    HICON host_icon_small_ = nullptr;
    TrayFlyoutWindow flyout_;

    // Left-click vs double-click & right-click/contextmenu de-duplication state
    uint64_t last_left_click_tick_ = 0;
    bool left_click_toggled_ = false;
    bool ignore_next_lbuttonup_ = false;
    uint64_t last_right_popup_tick_ = 0;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_TRAY_FLYOUT_H
