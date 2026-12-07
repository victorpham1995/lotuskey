#ifndef LOTUSKEY_WIN_UI_THEME_WIN_H
#define LOTUSKEY_WIN_UI_THEME_WIN_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "lotus_strings.h"
#include "lotus_theme.h"
#include "tray_icons.h"
#include "ui_a11y_win.h"
#include "win_config.h"

namespace Gdiplus {
class Font;
class FontFamily;
class Graphics;
class GraphicsPath;
}

namespace lotus::win {

/// Concentric Anti-Slop geometry constants (R_outer = 12dp, R_inner = 6dp, R_thumb = 4dp).
inline constexpr int kWindowOuterRadiusDip = 12;
inline constexpr int kControlInnerRadiusDip = 6;
inline constexpr int kSegmentedThumbRadiusDip = 4;

/// Preferred DWM System Backdrop Type (Windows 11 22H2+ attribute 38).
enum class WindowBackdropKind {
    MainWindowMica = 0,   ///< DWMSBT_MAINWINDOW (2)
    TransientAcrylic = 1, ///< DWMSBT_TRANSIENTWINDOW (3)
    None = 2              ///< DWMSBT_NONE (1)
};

/// Result flags reporting which dynamic DWM / UxTheme attributes were supported by the host OS.
struct DwmApplyResult {
    bool dark_mode_applied = false;
    bool corner_applied = false;
    bool border_applied = false;
    bool backdrop_applied = false;
    bool uxtheme_applied = false;
};

/// Scales logical 96-DPI DIP units to physical pixels cleanly.
int ui_scale_dip(int px, UINT dpi);
float ui_scale_dip_f(float px, UINT dpi);

/// Queries effective DPI for a window or screen point (Win7..Win11 safe via dynamic lookup).
UINT query_window_dpi(HWND hwnd);
UINT query_point_dpi(POINT pt);

/// Queries monitor work area and clamps window bounds cleanly inside screen work area.
RECT get_monitor_work_area_for_point(POINT pt);
RECT get_monitor_work_area_for_window(HWND hwnd);
RECT clamp_rect_to_work_area(int x, int y, int width, int height, const RECT& work_area);

/// Converts desired logical client dimensions at `dpi` into outer non-client window dimensions.
bool adjust_client_window_size(HWND hwnd, int client_w, int client_h, UINT dpi, int& out_win_w, int& out_win_h);

/// Returns true on WM_SETTINGCHANGE ("ImmersiveColorSet" / "WindowsThemeElement").
bool is_system_theme_change_msg(UINT msg, LPARAM lParam);

/// Safely enables dynamic dark mode support in uxtheme.dll (ordinals 135/133) if available.
void init_uxtheme_dark_support(bool allow_dark);

/// Dynamically applies DWM dark mode, rounded corners, border color, and Mica/Acrylic backdrop.
/// Automatically falls back to solid (DWMSBT_NONE) when `theme_cfg.surface_style == LOTUS_SURFACE_SOLID`.
DwmApplyResult apply_adaptive_window_chrome(
    HWND hwnd,
    const LotusThemeTokens& tokens,
    const LotusThemeConfig& theme_cfg,
    WindowBackdropKind preferred_backdrop,
    int fallback_corner_radius_px = 0
);

/// Applies DarkMode_Explorer / default theme and AllowDarkModeForWindow to native child controls (e.g. EDIT).
void apply_dark_mode_to_child_control(HWND child, bool is_dark);

/// Loads kIdAppIcon (IDI_APP_ICON = 101) via LoadImageW and sets ICON_BIG & ICON_SMALL on `hwnd`.
bool apply_window_app_icon(HWND hwnd, HINSTANCE hinstance, UINT dpi, HICON& inout_big, HICON& inout_small);
void destroy_window_app_icons(HICON& inout_big, HICON& inout_small);

/// Anti-Slop neutral surface helpers derived from resolved LotusThemeTokens.
uint32_t theme_muted_text_rgb(const LotusThemeTokens& tokens);
uint32_t theme_seg_track_rgb(const LotusThemeTokens& tokens);
uint32_t theme_seg_thumb_rgb(const LotusThemeTokens& tokens);

/// String & UTF-8 <-> UTF-16 helpers (all UI copy pulled via lotus_str_w).
std::wstring utf8_to_wstring(const std::string& utf8);
std::string wstring_to_utf8(const std::wstring& wide);
std::wstring ui_str(LotusLang lang, LotusStringId id);
std::wstring ui_str_clean(LotusLang lang, LotusStringId id);
std::wstring format_shortcut_label(ToggleShortcut shortcut, LotusLang lang);
std::wstring format_hotkey_badge(ToggleShortcut shortcut);

/// Creates a solid COLORREF brush matching an 0x00RRGGBB token.
HBRUSH create_theme_brush(uint32_t rgb);

/// Shared GDI+ adaptive drawing primitives (zero emoji / crisp vector paths).
void add_rounded_rect_path(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r);

void draw_rounded_card(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    uint32_t fill_rgb,
    uint32_t border_rgba,
    float border_w = 1.0f
);

void draw_hairline_divider(
    Gdiplus::Graphics& g,
    float x1,
    float y,
    float x2,
    const LotusThemeTokens& tokens
);

void draw_segmented_track(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens
);

void draw_status_toggle_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused
);

void draw_tab_underline_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float hover_radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused,
    float indicator_h = 2.0f
);

void draw_toggle_switch_row(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool checked,
    bool hovered,
    bool focused,
    bool muted = false,
    float radius = 6.0f,
    float switch_w = 34.0f,
    float switch_h = 18.0f
);

void draw_chevron_icon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    int direction_0down_1up_2right,
    uint32_t rgb,
    float stroke_w
);

void draw_checkmark_icon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    uint32_t rgb,
    float stroke_w
);

void draw_bidirectional_arrow(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float width,
    uint32_t rgb,
    float stroke_w
);

void draw_pill_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool active,
    bool hovered,
    bool focused,
    const std::wstring& keycap = L"",
    const Gdiplus::Font* keycap_font = nullptr
);

void draw_neutral_button(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool primary_accent,
    bool enabled,
    bool hovered,
    bool focused,
    const std::wstring& keycap = L"",
    const Gdiplus::Font* keycap_font = nullptr
);

void draw_toggle_switch(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    bool checked,
    bool hovered,
    bool focused
);

void draw_checkbox_row(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    const std::wstring& label,
    const Gdiplus::Font& font,
    bool checked,
    bool hovered,
    bool focused,
    bool muted = false,
    float radius = 6.0f
);

void draw_dropdown_box(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    const std::wstring& value_text,
    const Gdiplus::Font& font,
    bool open,
    bool hovered,
    bool focused
);

void draw_input_frame(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    const LotusThemeTokens& tokens,
    bool focused,
    bool error_state = false
);

void draw_status_badge(
    Gdiplus::Graphics& g,
    const RECT& rc,
    const LotusThemeTokens& tokens,
    bool active,
    const std::wstring& text,
    const Gdiplus::Font& font
);

/// Minimal proportional scrollbar thumb rendered along the right edge of scrollable lists.
void draw_list_scrollbar_thumb(
    Gdiplus::Graphics& g,
    const RECT& list_rc,
    int total_items,
    int visible_rows,
    int scroll_offset,
    const LotusThemeTokens& tokens,
    UINT dpi
);

/// Invalidates old/new item bounding rectangles (expanded by `pad_px`) on hover/focus transitions.
void invalidate_item_transition(HWND hwnd, const RECT* old_rc, const RECT* new_rc, int pad_px = 4);

/// Returns true if item `item_rc` (expanded by `pad_px`) intersects `dirty_rect` (or `dirty_rect` is null/empty).
inline bool rect_intersects_dirty(const RECT& item_rc, const RECT* dirty_rect, int pad_px = 6) {
    if (!dirty_rect || dirty_rect->right <= dirty_rect->left || dirty_rect->bottom <= dirty_rect->top) {
        return true;
    }
    return !(item_rc.right + pad_px <= dirty_rect->left ||
             item_rc.left - pad_px >= dirty_rect->right ||
             item_rc.bottom + pad_px <= dirty_rect->top ||
             item_rc.top - pad_px >= dirty_rect->bottom);
}

/// Reusable per-window offscreen GDI backbuffer sized to `(width, height)`.
class UiOffscreenBuffer {
public:
    UiOffscreenBuffer() = default;
    ~UiOffscreenBuffer();

    UiOffscreenBuffer(const UiOffscreenBuffer&) = delete;
    UiOffscreenBuffer& operator=(const UiOffscreenBuffer&) = delete;

    HDC begin_paint(HDC target_dc, int width, int height);
    void blit(HDC target_dc, int width, int height, const RECT* dirty_rect = nullptr) const;
    void release();
    bool needs_full_clear() const { return needs_full_clear_; }
    bool consume_needs_full_clear() {
        bool v = needs_full_clear_;
        needs_full_clear_ = false;
        return v;
    }

    int width() const { return width_; }
    int height() const { return height_; }

private:
    HDC mem_dc_ = nullptr;
    HBITMAP bmp_ = nullptr;
    HGDIOBJ old_bmp_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool needs_full_clear_ = true;
};

/// DPI-keyed GDI+ Font cache (rebuilt only when DPI changes; release before GdiplusShutdown).
class UiFontCache {
public:
    UiFontCache();
    ~UiFontCache();

    UiFontCache(const UiFontCache&) = delete;
    UiFontCache& operator=(const UiFontCache&) = delete;

    bool ensure(UINT dpi);
    void release();

    const Gdiplus::Font& title() const { return *title_; }
    const Gdiplus::Font& reg() const { return *reg_; }
    const Gdiplus::Font& bold() const { return *bold_; }
    const Gdiplus::Font& sm() const { return *sm_; }
    const Gdiplus::Font& sm_b() const { return *sm_b_; }
    const Gdiplus::Font& kbd() const { return *kbd_; }

private:
    UINT dpi_ = 0;
    std::unique_ptr<Gdiplus::FontFamily> family_;
    std::unique_ptr<Gdiplus::Font> title_;
    std::unique_ptr<Gdiplus::Font> reg_;
    std::unique_ptr<Gdiplus::Font> bold_;
    std::unique_ptr<Gdiplus::Font> sm_;
    std::unique_ptr<Gdiplus::Font> sm_b_;
    std::unique_ptr<Gdiplus::Font> kbd_;
};

/// Entry for ThemeDropdownPopup.
struct DropdownOptionItem {
    int value = 0;
    std::wstring label;
    bool selected = false;
    bool has_icon = false;
    TrayIconSpec icon_spec{};
};

/// Lightweight themed GDI+ dropdown popup window (Acrylic + rounded + keyboard nav).
class ThemeDropdownPopup {
public:
    ThemeDropdownPopup();
    ~ThemeDropdownPopup();

    ThemeDropdownPopup(const ThemeDropdownPopup&) = delete;
    ThemeDropdownPopup& operator=(const ThemeDropdownPopup&) = delete;

    void show(
        HINSTANCE hinstance,
        HWND owner_hwnd,
        const RECT& anchor_screen_rect,
        int width_px,
        const std::vector<DropdownOptionItem>& items,
        const LotusThemeTokens& tokens,
        const LotusThemeConfig& theme_cfg,
        UINT dpi,
        std::function<void(int selected_index, int selected_value)> on_select,
        std::function<void()> on_close = nullptr
    );
    void dismiss();
    bool is_visible() const;
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);
    void paint(HDC target_dc);
    void select_index(int idx);
    int hit_test_client(POINT pt) const;

    GdiplusSession gdiplus_;
    UiFontCache font_cache_;
    UiOffscreenBuffer backbuffer_;
    LotusAccessibleWindowSlot a11y_slot_;
    HWND hwnd_ = nullptr;
    HWND owner_hwnd_ = nullptr;
    UINT dpi_ = 96;
    int width_px_ = 200;
    int row_h_px_ = 28;
    int pad_px_ = 6;
    int hovered_idx_ = -1;
    int focused_idx_ = -1;
    bool mouse_tracking_ = false;
    bool suppressing_deactivate_ = false;
    uint64_t open_tick_ = 0;
    std::vector<DropdownOptionItem> items_;
    LotusThemeTokens tokens_{};
    LotusThemeConfig theme_cfg_{};
    std::function<void(int, int)> on_select_;
    std::function<void()> on_close_;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_UI_THEME_WIN_H
