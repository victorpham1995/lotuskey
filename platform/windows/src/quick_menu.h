#ifndef LOTUSKEY_WIN_QUICK_MENU_H
#define LOTUSKEY_WIN_QUICK_MENU_H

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
#include "ui_a11y_win.h"
#include "ui_theme_win.h"
#include "win_config.h"

namespace lotus::win {

constexpr int kQuickMenuWidthDip = 310;

enum class QuickMenuItemId {
    None = 0,
    ToggleEnabled,
    ImTelex,
    ImVni,
    ImTelexVni,
    CharsetSelector,
    CharsetUnicode,
    CharsetCombining,
    CharsetTcvn3,
    CharsetVniWin,
    OptBilingual,
    OptModern,
    OptMacro,
    ActionConverter,
    ActionSettings
};

enum class QuickMenuItemKind {
    HeaderSwitch = 0,
    ModePill = 1,
    DropdownRow = 2,
    CharsetOption = 3,
    CheckRow = 4,
    ActionButton = 5,
    StatusBanner = 6,
    HintFooter = 7,
    CardBox = 8
};

struct QuickMenuItemRect {
    QuickMenuItemId id = QuickMenuItemId::None;
    QuickMenuItemKind kind = QuickMenuItemKind::ActionButton;
    RECT rect{};
    bool interactive = true;
    bool checked = false;
    bool expanded = false;
    std::wstring label;
    std::wstring keycap;
};

struct QuickMenuLayout {
    int width_px = 310;
    int height_px = 0;
    UINT dpi = 96;
    RECT header_icon_rect{};
    RECT status_pill_rect{};
    RECT switch_rect{};
    RECT charset_label_rect{};
    RECT segmented_track_rect{};
    std::vector<int> divider_ys;
    std::vector<QuickMenuItemRect> items;
};

enum class QuickMenuKeyAction {
    None = 0,
    ToggledEnabled,
    SetInputMethod,
    OpenConverter,
    OpenSettings,
    Dismiss
};

struct QuickMenuActionResult {
    bool handled = false;
    bool config_changed = false;
    bool toggled_enabled = false;
    bool charset_list_toggled = false;
    bool should_dismiss = false;
    QuickMenuKeyAction action = QuickMenuKeyAction::None;
};

struct QuickMenuCallbacks {
    std::function<void(const WinConfig& updated_cfg, bool toggled_enabled)> on_config_changed;
    std::function<void()> on_open_converter;
    std::function<void()> on_open_settings;
};

/// Formats the dynamic bottom shortcut hint bar using active config.toggle_shortcut & mode_menu_key.
std::wstring format_quick_menu_hint(const WinConfig& cfg);

/// Computes deterministic 310dp Quick Menu HUD layout at the given DPI.
QuickMenuLayout compute_quick_menu_layout(
    const WinConfig& cfg,
    bool charset_dropdown_open,
    UINT dpi
);

/// Hit-tests a client point against interactive items in `layout` (returns index or -1).
int hit_test_quick_menu(const QuickMenuLayout& layout, POINT client_pt);

/// Computes monitor-work-area-clamped window bounds near caret/cursor anchor.
RECT compute_quick_menu_anchor_rect(
    POINT anchor_pt,
    const RECT& work_area,
    int width_px,
    int height_px,
    int offset_px = 10
);

/// Resolves active caret bottom-left screen point (if available) or falls back to cursor position.
POINT query_caret_or_cursor_anchor();

/// Pure 1-key shortcut dispatcher: Space (toggle), 1/2/3 (IM), C (Converter), S (Settings), Esc (close).
QuickMenuActionResult dispatch_quick_menu_key(WPARAM vk_code, WinConfig& cfg);

/// Pure item activation handler for click / Enter navigation.
QuickMenuActionResult apply_quick_menu_item_action(
    QuickMenuItemId id,
    WinConfig& cfg,
    bool& charset_dropdown_open
);

/// Floating 310px Adaptive Quick Menu HUD (Acrylic + rounded corners + 1-key shortcuts).
class QuickMenuWindow {
public:
    QuickMenuWindow() = default;
    ~QuickMenuWindow();

    QuickMenuWindow(const QuickMenuWindow&) = delete;
    QuickMenuWindow& operator=(const QuickMenuWindow&) = delete;

    bool create(HINSTANCE hinstance, HWND owner_hwnd);
    void destroy();

    void show_near_caret_or_cursor(
        const WinConfig& cfg,
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens,
        UINT dpi
    );
    void show_at(
        POINT anchor_pt,
        const WinConfig& cfg,
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens,
        UINT dpi
    );
    void dismiss();
    bool is_visible() const;

    void update_state(
        const WinConfig& cfg,
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens
    );
    void refresh_theme(
        const LotusThemeTokens& app_tokens,
        const LotusThemeTokens& tray_tokens
    );
    void set_dpi(UINT dpi);
    void set_callbacks(QuickMenuCallbacks callbacks);

    const QuickMenuLayout& current_layout() const { return layout_; }
    const WinConfig& config() const { return cfg_; }
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void rebuild_layout_and_resize(bool keep_current_pos);
    void apply_chrome();
    void paint(HDC target_dc, const RECT* dirty_rect = nullptr);
    void handle_action_result(const QuickMenuActionResult& res);
    void move_focus(int delta);

    GdiplusSession gdiplus_;
    UiFontCache font_cache_;
    UiOffscreenBuffer backbuffer_;
    LotusAccessibleWindowSlot a11y_slot_;
    HINSTANCE hinstance_ = nullptr;
    HWND owner_hwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    WinConfig cfg_{};
    LotusThemeTokens app_tokens_{};
    LotusThemeTokens tray_tokens_{};
    QuickMenuLayout layout_{};
    QuickMenuCallbacks callbacks_{};

    POINT last_anchor_pt_{};
    bool charset_open_ = false;
    int hovered_idx_ = -1;
    int focused_idx_ = -1;
    int pressed_idx_ = -1;
    bool has_press_down_ = false;
    bool mouse_tracking_ = false;
    bool suppressing_deactivate_ = false;
    bool corner_applied_ = false;
    uint64_t last_open_tick_ = 0;
    HICON app_icon_big_ = nullptr;
    HICON app_icon_small_ = nullptr;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_QUICK_MENU_H
