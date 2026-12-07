#ifndef LOTUSKEY_WIN_CONVERTER_DIALOG_H
#define LOTUSKEY_WIN_CONVERTER_DIALOG_H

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

#include "lotus_charset.h"
#include "lotus_engine_rules.h"
#include "lotus_strings.h"
#include "lotus_theme.h"
#include "ui_a11y_win.h"
#include "ui_theme_win.h"
#include "win_config.h"

namespace lotus::win {

constexpr int kConverterWidthDip = 460;

/// Supported charsets in Converter (5 charsets: NFC, NFD, TCVN3, VNI Windows, ASCII/Không dấu).
struct ConverterCharsetOption {
    int charset_id;
    LotusStringId label_id;
};

const std::vector<ConverterCharsetOption>& converter_supported_charsets();
std::wstring converter_charset_label(int charset_id, LotusLang lang);

/// Abstract clipboard transport (Win32 implementation + memory mock for unit tests).
class IClipboardBackend {
public:
    virtual ~IClipboardBackend() = default;
    virtual bool read_text_utf8(std::string& out_utf8) = 0;
    virtual bool write_text_utf8(const std::string& utf8) = 0;
};

class Win32ClipboardBackend final : public IClipboardBackend {
public:
    explicit Win32ClipboardBackend(HWND owner = nullptr) : owner_hwnd_(owner) {}
    void set_owner(HWND owner) { owner_hwnd_ = owner; }

    bool read_text_utf8(std::string& out_utf8) override;
    bool write_text_utf8(const std::string& utf8) override;

private:
    HWND owner_hwnd_ = nullptr;
};

class MemoryClipboardBackend final : public IClipboardBackend {
public:
    bool read_text_utf8(std::string& out_utf8) override {
        out_utf8 = text_utf8;
        return true;
    }
    bool write_text_utf8(const std::string& utf8) override {
        text_utf8 = utf8;
        return true;
    }
    std::string text_utf8;
};

struct ClipboardConversionResult {
    bool ok = false;
    bool empty_clipboard = false;
    std::string source_utf8;
    std::string result_utf8;
    std::wstring status_message;
};

/// Pure testable conversion + Undo snapshot model.
class ClipboardConverterModel {
public:
    ClipboardConverterModel() = default;

    int src_charset() const { return src_charset_; }
    int dst_charset() const { return dst_charset_; }
    int case_transform() const { return case_transform_; }

    void set_src_charset(int charset_id);
    void set_dst_charset(int charset_id);
    void set_case_transform(int case_transform);
    void swap_charsets();

    bool can_undo() const { return has_undo_snapshot_; }
    const std::string& undo_snapshot_utf8() const { return undo_snapshot_utf8_; }

    /// Bidirectional conversion helper wrapping lotus_convert_text_bidirectional.
    std::string convert_text(const std::string& src_utf8) const;

    /// Reads clipboard via `clipboard`, saves original snapshot for Undo, converts, and writes back.
    ClipboardConversionResult convert_clipboard(IClipboardBackend& clipboard, LotusLang lang);

    /// Restores previous clipboard snapshot saved before the last convert_clipboard().
    ClipboardConversionResult undo_clipboard(IClipboardBackend& clipboard, LotusLang lang);

private:
    int src_charset_ = LOTUS_CHARSET_UNICODE;
    int dst_charset_ = LOTUS_CHARSET_TCVN3_CFG;
    int case_transform_ = LOTUS_CASE_NONE;
    bool has_undo_snapshot_ = false;
    std::string undo_snapshot_utf8_;
};

enum class ConverterItemId {
    None = 0,
    SrcCharsetDropdown,
    BtnSwapCharsets,
    DstCharsetDropdown,
    CaseTransformDropdown,
    BtnConvertClipboard,
    BtnUndoClipboard,
    BtnConvertText,
    BtnCopyResult
};

struct ConverterItemRect {
    ConverterItemId id = ConverterItemId::None;
    RECT rect{};
    bool interactive = true;
    bool primary_accent = false;
    bool enabled = true;
    std::wstring label;
};

struct ConverterLayout {
    int width_px = 460;
    int height_px = 0;
    int label_col_px = 108;
    UINT dpi = 96;
    RECT header_rect{};
    RECT hotkey_badge_rect{};
    RECT src_label_rect{};
    RECT dst_label_rect{};
    RECT case_label_rect{};
    RECT src_edit_frame_rect{};
    RECT src_edit_rect{};
    RECT dst_edit_frame_rect{};
    RECT dst_edit_rect{};
    RECT status_rect{};
    std::vector<int> divider_ys;
    std::vector<ConverterItemRect> items;
};

ConverterLayout compute_converter_layout(
    const ClipboardConverterModel& model,
    LotusLang lang,
    UINT dpi
);

int hit_test_converter(const ConverterLayout& layout, POINT client_pt);

/// Adaptive Win32 Clipboard & Text Charset Converter Dialog (Ctrl+Shift+F6).
class ConverterDialog {
public:
    ConverterDialog() = default;
    ~ConverterDialog();

    ConverterDialog(const ConverterDialog&) = delete;
    ConverterDialog& operator=(const ConverterDialog&) = delete;

    bool create(HINSTANCE hinstance, HWND owner_hwnd);
    void destroy();

    void show(
        const WinConfig& cfg,
        const LotusThemeTokens& app_tokens,
        UINT dpi
    );
    void hide();
    bool is_visible() const;

    void refresh_theme(const LotusThemeTokens& app_tokens);
    void set_language(LotusLang lang);
    void set_theme_config(const LotusThemeConfig& theme_cfg);
    void set_dpi(UINT dpi, const RECT* suggested_rect = nullptr);

    ClipboardConverterModel& model() { return model_; }
    const ClipboardConverterModel& model() const { return model_; }
    const ConverterLayout& current_layout() const { return layout_; }
    const std::wstring& status_text() const { return status_text_; }
    HWND hwnd() const { return hwnd_; }

    /// Programmatic trigger helpers (also invoked by UI clicks and tests).
    bool trigger_convert_clipboard(IClipboardBackend* override_clipboard = nullptr);
    bool trigger_undo_clipboard(IClipboardBackend* override_clipboard = nullptr);
    void trigger_convert_text();
    bool trigger_copy_result(IClipboardBackend* override_clipboard = nullptr);

private:
    static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handle_message(UINT msg, WPARAM wParam, LPARAM lParam);

    void create_child_edits();
    void update_edit_styles_and_fonts();
    void position_child_edits();
    void rebuild_layout_and_resize();
    void apply_chrome();
    void paint(HDC target_dc, const RECT* dirty_rect = nullptr);
    void activate_item(ConverterItemId id);
    void open_charset_dropdown(bool is_source);
    void open_case_dropdown();
    void move_focus(int delta);
    void cycle_focus_tab(int delta);
    std::string get_edit_utf8(HWND edit) const;
    void set_edit_utf8(HWND edit, const std::string& utf8);

    GdiplusSession gdiplus_;
    UiFontCache font_cache_;
    UiOffscreenBuffer backbuffer_;
    LotusAccessibleWindowSlot a11y_slot_;
    HINSTANCE hinstance_ = nullptr;
    HWND owner_hwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND src_edit_ = nullptr;
    HWND dst_edit_ = nullptr;
    WNDPROC orig_src_edit_proc_ = nullptr;
    WNDPROC orig_dst_edit_proc_ = nullptr;
    HFONT edit_font_ = nullptr;
    HBRUSH edit_bg_brush_ = nullptr;
    UINT last_edit_font_dpi_ = 0;
    uint32_t last_edit_bg_rgb_ = 0;
    bool last_edit_dark_ = false;
    bool has_last_edit_style_ = false;

    UINT dpi_ = 96;
    LotusLang lang_ = LOTUS_LANG_VI;
    LotusThemeConfig theme_cfg_{};
    LotusThemeTokens tokens_{};
    ClipboardConverterModel model_;
    Win32ClipboardBackend win32_clipboard_;
    ThemeDropdownPopup dropdown_;
    ConverterLayout layout_{};

    std::wstring status_text_;
    bool status_is_error_ = false;
    int hovered_idx_ = -1;
    int focused_idx_ = -1;
    int pressed_idx_ = -1;
    bool has_press_down_ = false;
    int open_dropdown_kind_ = 0; // 0=none, 1=src, 2=dst, 3=case
    bool mouse_tracking_ = false;
    HICON app_icon_big_ = nullptr;
    HICON app_icon_small_ = nullptr;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_CONVERTER_DIALOG_H
