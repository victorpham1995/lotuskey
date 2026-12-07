#include "converter_dialog.h"
#include "ui_a11y_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace lotus::win {

namespace {

constexpr wchar_t kConverterClassName[] = L"LotusKeyConverterDialog_v1";
constexpr int kEditSrcId = 301;
constexpr int kEditDstId = 302;

std::wstring str_undo_label(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Undo" : L"Ho\u00e0n t\u00e1c";
}

std::wstring str_conv_done_clipboard(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"Converted clipboard text. Click Undo to restore."
        : L"\u0110\u00e3 chuy\u1ec3n m\u00e3 b\u1ea3ng t\u1ea1m. Nh\u1ea5n Ho\u00e0n t\u00e1c \u0111\u1ec3 kh\u00f4i ph\u1ee5c.";
}

std::wstring str_conv_undone(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"Restored original clipboard text."
        : L"\u0110\u00e3 kh\u00f4i ph\u1ee5c n\u1ed9i dung b\u1ea3ng t\u1ea1m ban \u0111\u1ea7u.";
}

std::wstring str_conv_done_text(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"Converted text below."
        : L"\u0110\u00e3 chuy\u1ec3n \u0111\u1ed5i v\u0103n b\u1ea3n.";
}

std::wstring str_conv_copied(LotusLang lang) {
    return (lang == LOTUS_LANG_EN)
        ? L"Copied result to clipboard."
        : L"\u0110\u00e3 sao ch\u00e9p k\u1ebft qu\u1ea3 v\u00e0o b\u1ea3ng t\u1ea1m.";
}

std::wstring str_conv_input_ph(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Source text" : L"V\u0103n b\u1ea3n ngu\u1ed3n";
}

std::wstring str_conv_output_ph(LotusLang lang) {
    return (lang == LOTUS_LANG_EN) ? L"Converted result" : L"K\u1ebft qu\u1ea3 chuy\u1ec3n m\u00e3";
}

std::string latin1_bytes_to_utf8(const char* raw) {
    if (!raw) return {};
    std::string out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(raw); *p; ++p) {
        unsigned char b = *p;
        if (b < 0x80u) {
            out.push_back(static_cast<char>(b));
        } else {
            out.push_back(static_cast<char>(0xC0u | (b >> 6)));
            out.push_back(static_cast<char>(0x80u | (b & 0x3Fu)));
        }
    }
    return out;
}

bool open_clipboard_with_retry(HWND owner) {
    for (int i = 0; i < 3; ++i) {
        if (OpenClipboard(owner)) return true;
        Sleep(2);
    }
    return false;
}

Gdiplus::Color to_gdip(uint32_t rgb, uint8_t alpha = 255) {
    return Gdiplus::Color(
        alpha,
        static_cast<BYTE>(LOTUS_COLOR_R(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_G(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_B(rgb))
    );
}

} // namespace

const std::vector<ConverterCharsetOption>& converter_supported_charsets() {
    static const std::vector<ConverterCharsetOption> kOpts = {
        { LOTUS_CHARSET_UNICODE,       LOTUS_STR_CS_UNICODE },
        { LOTUS_CHARSET_COMBINING_CFG, LOTUS_STR_CS_COMBINING },
        { LOTUS_CHARSET_TCVN3_CFG,     LOTUS_STR_CS_TCVN3 },
        { LOTUS_CHARSET_VNI_WIN_CFG,   LOTUS_STR_CS_VNI_WIN },
        { LOTUS_CHARSET_ASCII_STRIP,   LOTUS_STR_CS_ASCII }
    };
    return kOpts;
}

std::wstring converter_charset_label(int charset_id, LotusLang lang) {
    int norm = lotus_normalize_charset_id(charset_id);
    for (const auto& opt : converter_supported_charsets()) {
        if (opt.charset_id == norm) {
            return ui_str(lang, opt.label_id);
        }
    }
    return ui_str(lang, LOTUS_STR_CS_UNICODE);
}

std::wstring converter_case_label(int case_mode, LotusLang lang) {
    switch (case_mode) {
        case LOTUS_CASE_UPPER: return ui_str(lang, LOTUS_STR_CASE_UPPER);
        case LOTUS_CASE_LOWER: return ui_str(lang, LOTUS_STR_CASE_LOWER);
        case LOTUS_CASE_TITLE: return ui_str(lang, LOTUS_STR_CASE_TITLE);
        case LOTUS_CASE_CAPITALIZE_FIRST: return ui_str(lang, LOTUS_STR_CASE_CAP_FIRST);
        case LOTUS_CASE_NONE:
        default:               return ui_str(lang, LOTUS_STR_CASE_NONE);
    }
}

// ---------------------------------------------------------------------------
// Win32ClipboardBackend
// ---------------------------------------------------------------------------

bool Win32ClipboardBackend::read_text_utf8(std::string& out_utf8) {
    out_utf8.clear();
    if (!open_clipboard_with_retry(owner_hwnd_)) {
        return false;
    }

    bool ok = false;
    if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* wptr = static_cast<const wchar_t*>(GlobalLock(h));
            if (wptr) {
                out_utf8 = wstring_to_utf8(wptr);
                GlobalUnlock(h);
                ok = true;
            }
        }
    } else if (IsClipboardFormatAvailable(CF_TEXT)) {
        HANDLE h = GetClipboardData(CF_TEXT);
        if (h) {
            const char* cptr = static_cast<const char*>(GlobalLock(h));
            if (cptr) {
                out_utf8 = latin1_bytes_to_utf8(cptr);
                GlobalUnlock(h);
                ok = true;
            }
        }
    } else {
        ok = true; // Clipboard has no text -> empty string
    }

    CloseClipboard();
    return ok;
}

bool Win32ClipboardBackend::write_text_utf8(const std::string& utf8) {
    if (!open_clipboard_with_retry(owner_hwnd_)) {
        return false;
    }
    if (!EmptyClipboard()) {
        CloseClipboard();
        return false;
    }

    std::wstring wide = utf8_to_wstring(utf8);
    SIZE_T bytes = (wide.size() + 1) * sizeof(wchar_t);
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hmem) {
        CloseClipboard();
        return false;
    }

    void* dst = GlobalLock(hmem);
    if (!dst) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }
    std::memcpy(dst, wide.c_str(), bytes);
    GlobalUnlock(hmem);

    if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
        GlobalFree(hmem);
        CloseClipboard();
        return false;
    }

    auto set_zero_dword_format = [](const wchar_t* fmt_name) {
        UINT fmt = RegisterClipboardFormatW(fmt_name);
        if (fmt == 0) return;
        HGLOBAL hd = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        if (!hd) return;
        if (void* pd = GlobalLock(hd)) {
            DWORD zero = 0;
            std::memcpy(pd, &zero, sizeof(DWORD));
            GlobalUnlock(hd);
            if (!SetClipboardData(fmt, hd)) {
                GlobalFree(hd);
            }
        } else {
            GlobalFree(hd);
        }
    };
    set_zero_dword_format(L"CanIncludeInClipboardHistory");
    set_zero_dword_format(L"ExcludeClipboardContentFromMonitorProcessing");

    CloseClipboard();
    return true;
}

// ---------------------------------------------------------------------------
// ClipboardConverterModel
// ---------------------------------------------------------------------------

void ClipboardConverterModel::set_src_charset(int charset_id) {
    src_charset_ = lotus_normalize_charset_id(charset_id);
}

void ClipboardConverterModel::set_dst_charset(int charset_id) {
    dst_charset_ = lotus_normalize_charset_id(charset_id);
}

void ClipboardConverterModel::set_case_transform(int case_transform) {
    case_transform_ = case_transform;
}

void ClipboardConverterModel::swap_charsets() {
    std::swap(src_charset_, dst_charset_);
}

std::string ClipboardConverterModel::convert_text(const std::string& src_utf8) const {
    if (src_utf8.empty()) return {};
    constexpr size_t kMaxConvertInputBytes = 4u * 1024u * 1024u;
    if (src_utf8.size() > kMaxConvertInputBytes) {
        return {};
    }
    size_t cap = std::max<size_t>(4096, src_utf8.size() * 6 + 128);
    std::vector<char> out(cap, '\0');
    lotus_convert_text_bidirectional(
        src_utf8.c_str(),
        src_charset_,
        dst_charset_,
        case_transform_,
        out.data(),
        out.size()
    );
    return std::string(out.data());
}

ClipboardConversionResult ClipboardConverterModel::convert_clipboard(
    IClipboardBackend& clipboard,
    LotusLang lang
) {
    ClipboardConversionResult res;
    std::string raw;
    if (!clipboard.read_text_utf8(raw) || raw.empty()) {
        res.empty_clipboard = true;
        res.status_message = ui_str(lang, LOTUS_STR_CONV_STATUS_EMPTY);
        return res;
    }

    constexpr size_t kMaxClipboardBytes = 4u * 1024u * 1024u;
    if (raw.size() > kMaxClipboardBytes) {
        res.ok = false;
        res.status_message = (lang == LOTUS_LANG_EN)
            ? L"Clipboard text exceeds 4 MB limit."
            : L"V\x0103n b\x1ea3n b\x1ea3ng t\x1ea1m v\x01b0\x1ee3t qu\x00e1 4 MB.";
        return res;
    }

    std::string converted = convert_text(raw);
    undo_snapshot_utf8_ = raw;
    has_undo_snapshot_ = true;

    if (!clipboard.write_text_utf8(converted)) {
        res.status_message = ui_str(lang, LOTUS_STR_CONV_STATUS_WRITE_ERR);
        return res;
    }

    res.ok = true;
    res.source_utf8 = std::move(raw);
    res.result_utf8 = std::move(converted);
    res.status_message = str_conv_done_clipboard(lang);
    return res;
}

ClipboardConversionResult ClipboardConverterModel::undo_clipboard(
    IClipboardBackend& clipboard,
    LotusLang lang
) {
    ClipboardConversionResult res;
    if (!has_undo_snapshot_) {
        res.status_message = ui_str(lang, LOTUS_STR_CONV_STATUS_READY);
        return res;
    }
    if (!clipboard.write_text_utf8(undo_snapshot_utf8_)) {
        res.status_message = ui_str(lang, LOTUS_STR_CONV_STATUS_WRITE_ERR);
        return res;
    }
    res.ok = true;
    res.result_utf8 = undo_snapshot_utf8_;
    res.status_message = str_conv_undone(lang);
    has_undo_snapshot_ = false;
    undo_snapshot_utf8_.clear();
    return res;
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

ConverterLayout compute_converter_layout(
    const ClipboardConverterModel& model,
    LotusLang lang,
    UINT dpi
) {
    if (dpi < 96) dpi = 96;

    const int width_px = ui_scale_dip(kConverterWidthDip, dpi);
    const int pad_x = ui_scale_dip(14, dpi);
    const int pad_y = ui_scale_dip(12, dpi);
    const int label_col = ui_scale_dip(108, dpi);
    const int col_gap = ui_scale_dip(12, dpi);
    const int row_gap = ui_scale_dip(8, dpi);
    const int inner_w = width_px - pad_x * 2;
    const int ctrl_x = pad_x + label_col + col_gap;
    const int ctrl_w = inner_w - label_col - col_gap;

    ConverterLayout layout;
    layout.width_px = width_px;
    layout.label_col_px = label_col;
    layout.dpi = dpi;

    int y = 0;

    // 1. Flush Header (Title + subtle shortcut keycap)
    {
        const int hdr_h = ui_scale_dip(46, dpi);
        layout.header_rect = RECT{ 0, y, width_px, y + hdr_h };
        const int badge_w = ui_scale_dip(98, dpi);
        const int badge_h = ui_scale_dip(22, dpi);
        layout.hotkey_badge_rect = RECT{
            pad_x + inner_w - badge_w,
            y + (hdr_h - badge_h) / 2,
            pad_x + inner_w,
            y + (hdr_h + badge_h) / 2
        };
        y += hdr_h;
        layout.divider_ys.push_back(y);
        y += pad_y;
    }

    // 2. Charset & Clipboard Action Section (108px label column, flush on bg_surface)
    {
        const int row_h = ui_scale_dip(28, dpi);
        const int swap_w = ui_scale_dip(90, dpi);
        const int btn_gap = ui_scale_dip(6, dpi);

        // Source row + Swap button
        layout.src_label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
        ConverterItemRect src_dd;
        src_dd.id = ConverterItemId::SrcCharsetDropdown;
        src_dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w - swap_w - btn_gap, y + row_h };
        src_dd.interactive = true;
        src_dd.label = converter_charset_label(model.src_charset(), lang);
        layout.items.push_back(std::move(src_dd));

        ConverterItemRect swap_btn;
        swap_btn.id = ConverterItemId::BtnSwapCharsets;
        swap_btn.rect = RECT{ ctrl_x + ctrl_w - swap_w, y, ctrl_x + ctrl_w, y + row_h };
        swap_btn.interactive = true;
        swap_btn.label = ui_str(lang, LOTUS_STR_CONV_SWAP);
        layout.items.push_back(std::move(swap_btn));

        y += row_h + row_gap;

        // Target row
        layout.dst_label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
        ConverterItemRect dst_dd;
        dst_dd.id = ConverterItemId::DstCharsetDropdown;
        dst_dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
        dst_dd.interactive = true;
        dst_dd.label = converter_charset_label(model.dst_charset(), lang);
        layout.items.push_back(std::move(dst_dd));

        y += row_h + row_gap;

        // Case transform row
        layout.case_label_rect = RECT{ pad_x, y, pad_x + label_col, y + row_h };
        ConverterItemRect case_dd;
        case_dd.id = ConverterItemId::CaseTransformDropdown;
        case_dd.rect = RECT{ ctrl_x, y, ctrl_x + ctrl_w, y + row_h };
        case_dd.interactive = true;
        case_dd.label = converter_case_label(model.case_transform(), lang);
        layout.items.push_back(std::move(case_dd));

        y += row_h + ui_scale_dip(10, dpi);

        // Clipboard Action Row + Undo Button
        const int act_h = ui_scale_dip(30, dpi);
        const int act_gap = ui_scale_dip(8, dpi);
        const int undo_w = ui_scale_dip(112, dpi);

        ConverterItemRect conv_clip;
        conv_clip.id = ConverterItemId::BtnConvertClipboard;
        conv_clip.rect = RECT{ pad_x, y, pad_x + inner_w - undo_w - act_gap, y + act_h };
        conv_clip.interactive = true;
        conv_clip.primary_accent = true;
        conv_clip.label = ui_str(lang, LOTUS_STR_CONV_CLIPBOARD);
        layout.items.push_back(std::move(conv_clip));

        ConverterItemRect undo_btn;
        undo_btn.id = ConverterItemId::BtnUndoClipboard;
        undo_btn.rect = RECT{ pad_x + inner_w - undo_w, y, pad_x + inner_w, y + act_h };
        undo_btn.interactive = model.can_undo();
        undo_btn.enabled = model.can_undo();
        undo_btn.label = str_undo_label(lang);
        layout.items.push_back(std::move(undo_btn));

        y += act_h + pad_y;
        layout.divider_ys.push_back(y);
        y += pad_y;
    }

    // 3. Text Boxes + Convert Text & Copy buttons (Flush on bg_surface)
    {
        const int lbl_h = ui_scale_dip(16, dpi);
        const int box_h = ui_scale_dip(76, dpi);
        const int box_pad = ui_scale_dip(7, dpi);

        y += lbl_h + ui_scale_dip(4, dpi);
        layout.src_edit_frame_rect = RECT{ pad_x, y, pad_x + inner_w, y + box_h };
        layout.src_edit_rect = RECT{
            layout.src_edit_frame_rect.left + box_pad,
            layout.src_edit_frame_rect.top + box_pad,
            layout.src_edit_frame_rect.right - box_pad,
            layout.src_edit_frame_rect.bottom - box_pad
        };
        y += box_h + ui_scale_dip(10, dpi);

        y += lbl_h + ui_scale_dip(4, dpi);
        layout.dst_edit_frame_rect = RECT{ pad_x, y, pad_x + inner_w, y + box_h };
        layout.dst_edit_rect = RECT{
            layout.dst_edit_frame_rect.left + box_pad,
            layout.dst_edit_frame_rect.top + box_pad,
            layout.dst_edit_frame_rect.right - box_pad,
            layout.dst_edit_frame_rect.bottom - box_pad
        };
        y += box_h + ui_scale_dip(10, dpi);

        const int btn_h = ui_scale_dip(28, dpi);
        const int btn_gap = ui_scale_dip(8, dpi);
        const int btn_w = (inner_w - btn_gap) / 2;

        ConverterItemRect btn_txt;
        btn_txt.id = ConverterItemId::BtnConvertText;
        btn_txt.rect = RECT{ pad_x, y, pad_x + btn_w, y + btn_h };
        btn_txt.interactive = true;
        btn_txt.label = ui_str(lang, LOTUS_STR_CONV_TEXT);
        layout.items.push_back(std::move(btn_txt));

        ConverterItemRect btn_copy;
        btn_copy.id = ConverterItemId::BtnCopyResult;
        btn_copy.rect = RECT{ pad_x + btn_w + btn_gap, y, pad_x + inner_w, y + btn_h };
        btn_copy.interactive = true;
        btn_copy.label = ui_str(lang, LOTUS_STR_CONV_COPY);
        layout.items.push_back(std::move(btn_copy));

        y += btn_h + pad_y;
        layout.divider_ys.push_back(y);
    }

    // 4. Status Footer Line
    {
        const int st_h = ui_scale_dip(32, dpi);
        layout.status_rect = RECT{ pad_x, y, pad_x + inner_w, y + st_h };
        y += st_h;
    }

    layout.height_px = y;
    return layout;
}

int hit_test_converter(const ConverterLayout& layout, POINT client_pt) {
    for (size_t i = 0; i < layout.items.size(); ++i) {
        const auto& item = layout.items[i];
        if (!item.interactive || !item.enabled) continue;
        if (PtInRect(&item.rect, client_pt) != FALSE) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// ConverterDialog
// ---------------------------------------------------------------------------

ConverterDialog::~ConverterDialog() {
    destroy();
}

bool ConverterDialog::create(HINSTANCE hinstance, HWND owner_hwnd) {
    if (hwnd_) return true;
    hinstance_ = hinstance ? hinstance : GetModuleHandleW(nullptr);
    owner_hwnd_ = owner_hwnd;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = ConverterDialog::window_proc;
    wc.hInstance = hinstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kConverterClassName;
    RegisterClassExW(&wc);

    if (status_text_.empty()) {
        status_text_ = ui_str(lang_, LOTUS_STR_CONV_STATUS_READY);
    }

    hwnd_ = CreateWindowExW(
        0,
        kConverterClassName,
        ui_str(lang_, LOTUS_STR_CONV_TITLE).c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, kConverterWidthDip, 460,
        owner_hwnd_,
        nullptr,
        hinstance_,
        this
    );
    if (!hwnd_) return false;

    win32_clipboard_.set_owner(hwnd_);
    create_child_edits();
    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    apply_chrome();
    return true;
}

void ConverterDialog::destroy() {
    a11y_slot_.detach();
    dropdown_.dismiss();
    if (hwnd_) {
        HWND w = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(w);
    }
    backbuffer_.release();
    font_cache_.release();
    destroy_window_app_icons(app_icon_big_, app_icon_small_);
    if (edit_font_) {
        DeleteObject(edit_font_);
        edit_font_ = nullptr;
    }
    if (edit_bg_brush_) {
        DeleteObject(edit_bg_brush_);
        edit_bg_brush_ = nullptr;
    }
    src_edit_ = nullptr;
    dst_edit_ = nullptr;
}

void ConverterDialog::create_child_edits() {
    if (!hwnd_) return;
    DWORD base_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                       ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
    src_edit_ = CreateWindowExW(
        0, L"EDIT", L"", base_style,
        0, 0, 100, 60,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditSrcId)), hinstance_, nullptr
    );
    dst_edit_ = CreateWindowExW(
        0, L"EDIT", L"", base_style | ES_READONLY,
        0, 0, 100, 60,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditDstId)), hinstance_, nullptr
    );

    if (src_edit_) {
        SendMessageW(src_edit_, EM_SETLIMITTEXT, static_cast<WPARAM>(2u * 1024u * 1024u), 0);
        SetPropW(src_edit_, L"LotusConvDlg", this);
        orig_src_edit_proc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(src_edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_subclass_proc))
        );
    }
    if (dst_edit_) {
        SendMessageW(dst_edit_, EM_SETLIMITTEXT, static_cast<WPARAM>(2u * 1024u * 1024u), 0);
        SetPropW(dst_edit_, L"LotusConvDlg", this);
        orig_dst_edit_proc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(dst_edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(edit_subclass_proc))
        );
    }
    update_edit_styles_and_fonts();
}

void ConverterDialog::update_edit_styles_and_fonts() {
    if (has_last_edit_style_ &&
        last_edit_font_dpi_ == dpi_ &&
        last_edit_bg_rgb_ == tokens_.bg_input &&
        last_edit_dark_ == tokens_.is_dark) {
        return;
    }

    if (!has_last_edit_style_ || last_edit_font_dpi_ != dpi_ || !edit_font_) {
        if (edit_font_) {
            DeleteObject(edit_font_);
            edit_font_ = nullptr;
        }
        int font_px = -ui_scale_dip(12, dpi_);
        edit_font_ = CreateFontW(
            font_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI"
        );
    }
    if (!has_last_edit_style_ || last_edit_bg_rgb_ != tokens_.bg_input || !edit_bg_brush_) {
        if (edit_bg_brush_) {
            DeleteObject(edit_bg_brush_);
        }
        edit_bg_brush_ = create_theme_brush(tokens_.bg_input);
    }

    for (HWND ed : { src_edit_, dst_edit_ }) {
        if (!ed) continue;
        if (edit_font_ && (!has_last_edit_style_ || last_edit_font_dpi_ != dpi_)) {
            SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(edit_font_), TRUE);
        }
        if (!has_last_edit_style_ || last_edit_dark_ != tokens_.is_dark) {
            apply_dark_mode_to_child_control(ed, tokens_.is_dark);
        }
        InvalidateRect(ed, nullptr, TRUE);
    }

    last_edit_font_dpi_ = dpi_;
    last_edit_bg_rgb_ = tokens_.bg_input;
    last_edit_dark_ = tokens_.is_dark;
    has_last_edit_style_ = true;
}

void ConverterDialog::position_child_edits() {
    if (src_edit_) {
        const RECT& r = layout_.src_edit_rect;
        SetWindowPos(src_edit_, nullptr, r.left, r.top,
                     std::max(10, static_cast<int>(r.right - r.left)),
                     std::max(10, static_cast<int>(r.bottom - r.top)),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (dst_edit_) {
        const RECT& r = layout_.dst_edit_rect;
        SetWindowPos(dst_edit_, nullptr, r.left, r.top,
                     std::max(10, static_cast<int>(r.right - r.left)),
                     std::max(10, static_cast<int>(r.bottom - r.top)),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void ConverterDialog::show(
    const WinConfig& cfg,
    const LotusThemeTokens& app_tokens,
    UINT dpi
) {
    lang_ = lotus_lang_from_str(cfg.ui_lang.c_str());
    theme_cfg_ = cfg.theme;
    tokens_ = app_tokens;
    dpi_ = (dpi >= 96) ? dpi : 96;

    if (!hwnd_ && !create(hinstance_, owner_hwnd_)) return;

    SetWindowTextW(hwnd_, ui_str(lang_, LOTUS_STR_CONV_TITLE).c_str());
    status_text_ = ui_str(lang_, LOTUS_STR_CONV_STATUS_READY);
    status_is_error_ = false;
    update_edit_styles_and_fonts();
    rebuild_layout_and_resize();
    apply_chrome();

    // Pre-populate source box cleanly with current clipboard text only if user input is currently empty
    if (get_edit_utf8(src_edit_).empty()) {
        std::string clip_utf8;
        constexpr size_t kMaxPreloadBytes = 4u * 1024u * 1024u;
        if (win32_clipboard_.read_text_utf8(clip_utf8) && !clip_utf8.empty() &&
            clip_utf8.size() <= kMaxPreloadBytes) {
            set_edit_utf8(src_edit_, clip_utf8);
            set_edit_utf8(dst_edit_, model_.convert_text(clip_utf8));
        }
    }

    // Center on monitor work area on first show if at CW_USEDEFAULT or offscreen
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    RECT wa = get_monitor_work_area_for_window(hwnd_);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (!IsWindowVisible(hwnd_)) {
        int cx = wa.left + ((wa.right - wa.left) - w) / 2;
        int cy = wa.top + ((wa.bottom - wa.top) - h) / 2;
        RECT clamped = clamp_rect_to_work_area(cx, cy, w, h, wa);
        SetWindowPos(hwnd_, nullptr, clamped.left, clamped.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(src_edit_ ? src_edit_ : hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ConverterDialog::hide() {
    dropdown_.dismiss();
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
    backbuffer_.release();
}

bool ConverterDialog::is_visible() const {
    return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE;
}

void ConverterDialog::refresh_theme(const LotusThemeTokens& app_tokens) {
    tokens_ = app_tokens;
    if (!hwnd_) return;
    update_edit_styles_and_fonts();
    apply_chrome();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ConverterDialog::set_language(LotusLang lang) {
    lang_ = lang;
    if (!hwnd_) return;
    SetWindowTextW(hwnd_, ui_str(lang_, LOTUS_STR_CONV_TITLE).c_str());
    status_text_ = ui_str(lang_, LOTUS_STR_CONV_STATUS_READY);
    status_is_error_ = false;
    rebuild_layout_and_resize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ConverterDialog::set_theme_config(const LotusThemeConfig& theme_cfg) {
    theme_cfg_ = theme_cfg;
    if (hwnd_) apply_chrome();
}

void ConverterDialog::set_dpi(UINT dpi, const RECT* suggested_rect) {
    if (dpi < 96) dpi = 96;
    if (dpi_ == dpi && !suggested_rect) return;
    dpi_ = dpi;
    if (!hwnd_) return;
    if (suggested_rect) {
        SetWindowPos(
            hwnd_,
            nullptr,
            suggested_rect->left,
            suggested_rect->top,
            suggested_rect->right - suggested_rect->left,
            suggested_rect->bottom - suggested_rect->top,
            SWP_NOZORDER | SWP_NOACTIVATE
        );
    }
    apply_window_app_icon(hwnd_, hinstance_, dpi_, app_icon_big_, app_icon_small_);
    update_edit_styles_and_fonts();
    rebuild_layout_and_resize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ConverterDialog::rebuild_layout_and_resize() {
    layout_ = compute_converter_layout(model_, lang_, dpi_);
    position_child_edits();
    if (!hwnd_) return;

    int win_w = 0;
    int win_h = 0;
    adjust_client_window_size(hwnd_, layout_.width_px, layout_.height_px, dpi_, win_w, win_h);
    RECT cur{};
    GetWindowRect(hwnd_, &cur);
    RECT wa = get_monitor_work_area_for_window(hwnd_);
    RECT clamped = clamp_rect_to_work_area(cur.left, cur.top, win_w, win_h, wa);
    SetWindowPos(hwnd_, nullptr, clamped.left, clamped.top,
                 clamped.right - clamped.left, clamped.bottom - clamped.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void ConverterDialog::apply_chrome() {
    if (!hwnd_) return;
    apply_adaptive_window_chrome(
        hwnd_,
        tokens_,
        theme_cfg_,
        WindowBackdropKind::MainWindowMica,
        0
    );
}

std::string ConverterDialog::get_edit_utf8(HWND edit) const {
    if (!edit) return {};
    int len = GetWindowTextLengthW(edit);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(edit, &buf[0], len + 1);
    buf.resize(static_cast<size_t>(len));
    return wstring_to_utf8(buf);
}

void ConverterDialog::set_edit_utf8(HWND edit, const std::string& utf8) {
    if (!edit) return;
    std::wstring w = utf8_to_wstring(utf8);
    SetWindowTextW(edit, w.c_str());
}

bool ConverterDialog::trigger_convert_clipboard(IClipboardBackend* override_clipboard) {
    IClipboardBackend& cb = override_clipboard ? *override_clipboard : win32_clipboard_;
    ClipboardConversionResult res = model_.convert_clipboard(cb, lang_);
    status_text_ = res.status_message;
    status_is_error_ = !res.ok;
    if (res.ok) {
        set_edit_utf8(src_edit_, res.source_utf8);
        set_edit_utf8(dst_edit_, res.result_utf8);
    }
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return res.ok;
}

bool ConverterDialog::trigger_undo_clipboard(IClipboardBackend* override_clipboard) {
    IClipboardBackend& cb = override_clipboard ? *override_clipboard : win32_clipboard_;
    ClipboardConversionResult res = model_.undo_clipboard(cb, lang_);
    status_text_ = res.status_message;
    status_is_error_ = false;
    if (res.ok) {
        set_edit_utf8(src_edit_, res.result_utf8);
        set_edit_utf8(dst_edit_, model_.convert_text(res.result_utf8));
    }
    rebuild_layout_and_resize();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return res.ok;
}

void ConverterDialog::trigger_convert_text() {
    std::string src = get_edit_utf8(src_edit_);
    std::string dst = model_.convert_text(src);
    set_edit_utf8(dst_edit_, dst);
    status_text_ = str_conv_done_text(lang_);
    status_is_error_ = false;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ConverterDialog::trigger_copy_result(IClipboardBackend* override_clipboard) {
    std::string dst = get_edit_utf8(dst_edit_);
    if (dst.empty()) {
        std::string src = get_edit_utf8(src_edit_);
        if (!src.empty()) {
            dst = model_.convert_text(src);
            set_edit_utf8(dst_edit_, dst);
        }
    }
    if (dst.empty()) {
        status_text_ = ui_str(lang_, LOTUS_STR_CONV_STATUS_EMPTY);
        status_is_error_ = true;
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return false;
    }
    IClipboardBackend& cb = override_clipboard ? *override_clipboard : win32_clipboard_;
    bool ok = cb.write_text_utf8(dst);
    status_text_ = ok ? str_conv_copied(lang_) : ui_str(lang_, LOTUS_STR_CONV_STATUS_WRITE_ERR);
    status_is_error_ = !ok;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    return ok;
}

void ConverterDialog::open_charset_dropdown(bool is_source) {
    const ConverterItemId target_id = is_source
        ? ConverterItemId::SrcCharsetDropdown
        : ConverterItemId::DstCharsetDropdown;
    RECT anchor_client{};
    bool found = false;
    for (const auto& it : layout_.items) {
        if (it.id == target_id) {
            anchor_client = it.rect;
            found = true;
            break;
        }
    }
    if (!found || !hwnd_) return;

    POINT tl{ anchor_client.left, anchor_client.top };
    POINT br{ anchor_client.right, anchor_client.bottom };
    ClientToScreen(hwnd_, &tl);
    ClientToScreen(hwnd_, &br);
    RECT anchor_screen{ tl.x, tl.y, br.x, br.y };

    const int current_val = is_source ? model_.src_charset() : model_.dst_charset();
    std::vector<DropdownOptionItem> opts;
    for (const auto& cs : converter_supported_charsets()) {
        DropdownOptionItem opt;
        opt.value = cs.charset_id;
        opt.label = ui_str(lang_, cs.label_id);
        opt.selected = (cs.charset_id == current_val);
        opts.push_back(std::move(opt));
    }

    open_dropdown_kind_ = is_source ? 1 : 2;
    InvalidateRect(hwnd_, nullptr, FALSE);

    dropdown_.show(
        hinstance_,
        hwnd_,
        anchor_screen,
        anchor_client.right - anchor_client.left,
        opts,
        tokens_,
        theme_cfg_,
        dpi_,
        [this, is_source](int /*idx*/, int val) {
            if (is_source) model_.set_src_charset(val);
            else model_.set_dst_charset(val);
            rebuild_layout_and_resize();
            std::string cur_src = get_edit_utf8(src_edit_);
            if (!cur_src.empty()) {
                set_edit_utf8(dst_edit_, model_.convert_text(cur_src));
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        },
        [this]() {
            open_dropdown_kind_ = 0;
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
    );
}

void ConverterDialog::open_case_dropdown() {
    RECT anchor_client{};
    bool found = false;
    for (const auto& item : layout_.items) {
        if (item.id == ConverterItemId::CaseTransformDropdown) {
            anchor_client = item.rect;
            found = true;
            break;
        }
    }
    if (!found || !hwnd_) return;

    POINT tl{ anchor_client.left, anchor_client.top };
    POINT br{ anchor_client.right, anchor_client.bottom };
    ClientToScreen(hwnd_, &tl);
    ClientToScreen(hwnd_, &br);
    RECT anchor_screen{ tl.x, tl.y, br.x, br.y };

    struct CaseOpt {
        int val;
        LotusStringId sid;
    };
    const CaseOpt kCases[5] = {
        { LOTUS_CASE_NONE,             LOTUS_STR_CASE_NONE },
        { LOTUS_CASE_UPPER,            LOTUS_STR_CASE_UPPER },
        { LOTUS_CASE_LOWER,            LOTUS_STR_CASE_LOWER },
        { LOTUS_CASE_TITLE,            LOTUS_STR_CASE_TITLE },
        { LOTUS_CASE_CAPITALIZE_FIRST, LOTUS_STR_CASE_CAP_FIRST }
    };
    std::vector<DropdownOptionItem> opts;
    for (const auto& c : kCases) {
        DropdownOptionItem opt;
        opt.value = c.val;
        opt.label = ui_str(lang_, c.sid);
        opt.selected = (c.val == model_.case_transform());
        opts.push_back(std::move(opt));
    }

    open_dropdown_kind_ = 3;
    InvalidateRect(hwnd_, nullptr, FALSE);

    dropdown_.show(
        hinstance_,
        hwnd_,
        anchor_screen,
        anchor_client.right - anchor_client.left,
        opts,
        tokens_,
        theme_cfg_,
        dpi_,
        [this](int /*idx*/, int val) {
            model_.set_case_transform(val);
            rebuild_layout_and_resize();
            std::string cur_src = get_edit_utf8(src_edit_);
            if (!cur_src.empty()) {
                set_edit_utf8(dst_edit_, model_.convert_text(cur_src));
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        },
        [this]() {
            open_dropdown_kind_ = 0;
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        }
    );
}

void ConverterDialog::move_focus(int delta) {
    const int n = static_cast<int>(layout_.items.size());
    if (n <= 0) return;
    int idx = (focused_idx_ >= 0 && focused_idx_ < n) ? focused_idx_ : -1;
    const int prev_focused = focused_idx_;
    for (int step = 0; step < n; ++step) {
        if (idx < 0) {
            idx = (delta >= 0) ? 0 : (n - 1);
        } else {
            idx = (idx + delta + n) % n;
        }
        const auto& it = layout_.items[static_cast<size_t>(idx)];
        if (it.interactive && it.enabled) {
            focused_idx_ = idx;
            if (hwnd_) {
                LONG child_id = 0;
                for (int k = 0; k <= idx; ++k) {
                    if (layout_.items[static_cast<size_t>(k)].interactive) ++child_id;
                }
                if (child_id > 0) {
                    NotifyWinEvent(EVENT_OBJECT_FOCUS, hwnd_, OBJID_CLIENT, child_id);
                }
            }
            const RECT* old_r = (prev_focused >= 0 && prev_focused < n) ? &layout_.items[static_cast<size_t>(prev_focused)].rect : nullptr;
            const RECT* new_r = &layout_.items[static_cast<size_t>(focused_idx_)].rect;
            invalidate_item_transition(hwnd_, old_r, new_r);
            return;
        }
    }
}

void ConverterDialog::cycle_focus_tab(int delta) {
    const int step_dir = (delta >= 0) ? 1 : -1;
    std::vector<HWND> visible_edits;
    if (src_edit_ && IsWindowVisible(src_edit_)) visible_edits.push_back(src_edit_);
    if (dst_edit_ && IsWindowVisible(dst_edit_)) visible_edits.push_back(dst_edit_);

    HWND cur_focus = GetFocus();
    for (size_t i = 0; i < visible_edits.size(); ++i) {
        if (visible_edits[i] == cur_focus) {
            int next_ei = static_cast<int>(i) + step_dir;
            if (next_ei >= 0 && next_ei < static_cast<int>(visible_edits.size())) {
                SetFocus(visible_edits[static_cast<size_t>(next_ei)]);
                if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            focused_idx_ = -1;
            if (hwnd_) SetFocus(hwnd_);
            move_focus(step_dir);
            return;
        }
    }

    std::vector<int> nav_items;
    for (size_t i = 0; i < layout_.items.size(); ++i) {
        if (layout_.items[i].interactive && layout_.items[i].enabled) {
            nav_items.push_back(static_cast<int>(i));
        }
    }
    if (nav_items.empty()) {
        if (!visible_edits.empty()) {
            SetFocus(step_dir > 0 ? visible_edits.front() : visible_edits.back());
        }
        return;
    }

    int pos = -1;
    for (size_t i = 0; i < nav_items.size(); ++i) {
        if (nav_items[i] == focused_idx_) {
            pos = static_cast<int>(i);
            break;
        }
    }
    if (!visible_edits.empty()) {
        bool enter_edits = (step_dir > 0 && pos >= 0 && pos + 1 == static_cast<int>(nav_items.size())) ||
                           (step_dir < 0 && pos <= 0);
        if (enter_edits) {
            const int prev = focused_idx_;
            focused_idx_ = -1;
            const RECT* old_r = (prev >= 0 && static_cast<size_t>(prev) < layout_.items.size())
                ? &layout_.items[static_cast<size_t>(prev)].rect : nullptr;
            invalidate_item_transition(hwnd_, old_r, nullptr);
            SetFocus(step_dir > 0 ? visible_edits.front() : visible_edits.back());
            if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
    move_focus(step_dir);
}

void ConverterDialog::activate_item(ConverterItemId id) {
    switch (id) {
        case ConverterItemId::SrcCharsetDropdown:
            open_charset_dropdown(true);
            return;
        case ConverterItemId::DstCharsetDropdown:
            open_charset_dropdown(false);
            return;
        case ConverterItemId::CaseTransformDropdown:
            open_case_dropdown();
            return;
        case ConverterItemId::BtnSwapCharsets: {
            model_.swap_charsets();
            rebuild_layout_and_resize();
            std::string cur_src = get_edit_utf8(src_edit_);
            if (!cur_src.empty()) {
                set_edit_utf8(dst_edit_, model_.convert_text(cur_src));
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        case ConverterItemId::BtnConvertClipboard:
            trigger_convert_clipboard();
            return;
        case ConverterItemId::BtnUndoClipboard:
            trigger_undo_clipboard();
            return;
        case ConverterItemId::BtnConvertText:
            trigger_convert_text();
            return;
        case ConverterItemId::BtnCopyResult:
            trigger_copy_result();
            return;
        default:
            return;
    }
}

void ConverterDialog::paint(HDC target_dc, const RECT* dirty_rect) {
    if (!hwnd_ || !target_dc) return;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC mem_dc = backbuffer_.begin_paint(target_dc, w, h);
    if (!mem_dc) return;
    font_cache_.ensure(dpi_);
    const bool need_full = backbuffer_.consume_needs_full_clear();

    {
        Gdiplus::Graphics g(mem_dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        Gdiplus::SolidBrush bg(to_gdip(tokens_.bg_surface));
        g.FillRectangle(&bg, 0, 0, w, h);

        const Gdiplus::Font& font_title = font_cache_.title();
        const Gdiplus::Font& font_reg = font_cache_.reg();
        const Gdiplus::Font& font_bold = font_cache_.bold();
        const Gdiplus::Font& font_sm = font_cache_.sm();
        const Gdiplus::Font& font_sm_b = font_cache_.sm_b();

        Gdiplus::StringFormat fmt_left;
        fmt_left.SetAlignment(Gdiplus::StringAlignmentNear);
        fmt_left.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_left.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        fmt_left.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat fmt_center;
        fmt_center.SetAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        fmt_center.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        const float rx_ctrl = static_cast<float>(ui_scale_dip(kControlInnerRadiusDip, dpi_));
        const float rx_kbd = static_cast<float>(ui_scale_dip(kSegmentedThumbRadiusDip, dpi_));
        const int pad_x = ui_scale_dip(14, dpi_);

        // 0. Edge-to-edge 1px hairline section dividers
        for (int dy : layout_.divider_ys) {
            draw_hairline_divider(g, 0.0f, static_cast<float>(dy), static_cast<float>(w), tokens_);
        }

        // 1. Flush Header (Title + neutral hotkey keycap)
        {
            Gdiplus::SolidBrush tb(to_gdip(tokens_.text_primary));
            Gdiplus::RectF trc(
                static_cast<float>(pad_x),
                static_cast<float>(layout_.header_rect.top),
                static_cast<float>(layout_.hotkey_badge_rect.left - pad_x - ui_scale_dip(10, dpi_)),
                static_cast<float>(layout_.header_rect.bottom - layout_.header_rect.top)
            );
            g.DrawString(ui_str(lang_, LOTUS_STR_CONV_TITLE).c_str(), -1, &font_title, trc, &fmt_left, &tb);

            draw_rounded_card(g, layout_.hotkey_badge_rect, rx_kbd, tokens_.bg_elevated, tokens_.border_strong_rgba, 1.0f);
            Gdiplus::SolidBrush kb(to_gdip(tokens_.text_secondary));
            g.DrawString(
                L"Ctrl+Shift+F6",
                -1,
                &font_sm_b,
                Gdiplus::RectF(
                    static_cast<float>(layout_.hotkey_badge_rect.left),
                    static_cast<float>(layout_.hotkey_badge_rect.top),
                    static_cast<float>(layout_.hotkey_badge_rect.right - layout_.hotkey_badge_rect.left),
                    static_cast<float>(layout_.hotkey_badge_rect.bottom - layout_.hotkey_badge_rect.top)
                ),
                &fmt_center,
                &kb
            );
        }

        // 2. Charset Labels
        {
            Gdiplus::SolidBrush lbl_b(to_gdip(tokens_.text_secondary));
            g.DrawString(
                ui_str_clean(lang_, LOTUS_STR_CONV_SRC).c_str(), -1, &font_reg,
                Gdiplus::RectF(static_cast<float>(layout_.src_label_rect.left),
                               static_cast<float>(layout_.src_label_rect.top),
                               static_cast<float>(layout_.src_label_rect.right - layout_.src_label_rect.left),
                               static_cast<float>(layout_.src_label_rect.bottom - layout_.src_label_rect.top)),
                &fmt_left, &lbl_b
            );
            g.DrawString(
                ui_str_clean(lang_, LOTUS_STR_CONV_DST).c_str(), -1, &font_reg,
                Gdiplus::RectF(static_cast<float>(layout_.dst_label_rect.left),
                               static_cast<float>(layout_.dst_label_rect.top),
                               static_cast<float>(layout_.dst_label_rect.right - layout_.dst_label_rect.left),
                               static_cast<float>(layout_.dst_label_rect.bottom - layout_.dst_label_rect.top)),
                &fmt_left, &lbl_b
            );
            g.DrawString(
                ui_str_clean(lang_, LOTUS_STR_CONV_CASE).c_str(), -1, &font_reg,
                Gdiplus::RectF(static_cast<float>(layout_.case_label_rect.left),
                               static_cast<float>(layout_.case_label_rect.top),
                               static_cast<float>(layout_.case_label_rect.right - layout_.case_label_rect.left),
                               static_cast<float>(layout_.case_label_rect.bottom - layout_.case_label_rect.top)),
                &fmt_left, &lbl_b
            );
        }

        // 3. Text Box Labels + EDIT frames (6px concentric)
        {
            Gdiplus::SolidBrush lbl_b(to_gdip(tokens_.text_secondary));
            const int lbl_h = ui_scale_dip(16, dpi_);
            const int lbl_gap = ui_scale_dip(4, dpi_);
            g.DrawString(
                str_conv_input_ph(lang_).c_str(), -1, &font_sm_b,
                Gdiplus::RectF(static_cast<float>(layout_.src_edit_frame_rect.left),
                               static_cast<float>(layout_.src_edit_frame_rect.top - lbl_h - lbl_gap),
                               static_cast<float>(layout_.src_edit_frame_rect.right - layout_.src_edit_frame_rect.left),
                               static_cast<float>(lbl_h)),
                &fmt_left, &lbl_b
            );
            g.DrawString(
                str_conv_output_ph(lang_).c_str(), -1, &font_sm_b,
                Gdiplus::RectF(static_cast<float>(layout_.dst_edit_frame_rect.left),
                               static_cast<float>(layout_.dst_edit_frame_rect.top - lbl_h - lbl_gap),
                               static_cast<float>(layout_.dst_edit_frame_rect.right - layout_.dst_edit_frame_rect.left),
                               static_cast<float>(lbl_h)),
                &fmt_left, &lbl_b
            );

            HWND foc = GetFocus();
            draw_input_frame(g, layout_.src_edit_frame_rect, rx_ctrl, tokens_, foc == src_edit_);
            draw_input_frame(g, layout_.dst_edit_frame_rect, rx_ctrl, tokens_, foc == dst_edit_);
        }

        // 4. Interactive Buttons & Dropdowns
        for (size_t i = 0; i < layout_.items.size(); ++i) {
            const auto& item = layout_.items[i];
            const bool hov = (static_cast<int>(i) == hovered_idx_);
            const bool foc = (static_cast<int>(i) == focused_idx_);
            if (item.id == ConverterItemId::SrcCharsetDropdown ||
                item.id == ConverterItemId::DstCharsetDropdown ||
                item.id == ConverterItemId::CaseTransformDropdown) {
                const bool is_open =
                    (item.id == ConverterItemId::SrcCharsetDropdown && open_dropdown_kind_ == 1) ||
                    (item.id == ConverterItemId::DstCharsetDropdown && open_dropdown_kind_ == 2) ||
                    (item.id == ConverterItemId::CaseTransformDropdown && open_dropdown_kind_ == 3);
                draw_dropdown_box(g, item.rect, rx_ctrl, tokens_, item.label, font_reg, is_open, hov, foc);
            } else {
                draw_neutral_button(
                    g,
                    item.rect,
                    rx_ctrl,
                    tokens_,
                    item.label,
                    item.primary_accent ? font_bold : font_reg,
                    item.primary_accent,
                    item.enabled,
                    hov,
                    foc
                );
            }
        }

        // 5. Status Line
        {
            Gdiplus::SolidBrush sb(to_gdip(status_is_error_ ? tokens_.danger : tokens_.text_secondary));
            g.DrawString(
                status_text_.c_str(), -1, &font_sm,
                Gdiplus::RectF(static_cast<float>(layout_.status_rect.left),
                               static_cast<float>(layout_.status_rect.top),
                               static_cast<float>(layout_.status_rect.right - layout_.status_rect.left),
                               static_cast<float>(layout_.status_rect.bottom - layout_.status_rect.top)),
                &fmt_left, &sb
            );
        }
    }

    backbuffer_.blit(target_dc, w, h, need_full ? nullptr : dirty_rect);
}

LRESULT CALLBACK ConverterDialog::edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* dlg = reinterpret_cast<ConverterDialog*>(GetPropW(hwnd, L"LotusConvDlg"));
    WNDPROC orig = (dlg && hwnd == dlg->dst_edit_) ? dlg->orig_dst_edit_proc_ : (dlg ? dlg->orig_src_edit_proc_ : nullptr);
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        if (dlg && dlg->hwnd_) InvalidateRect(dlg->hwnd_, nullptr, FALSE);
    } else if (msg == WM_KEYDOWN && wParam == 'A' &&
               (GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
               (GetKeyState(VK_MENU) & 0x8000) == 0) {
        SendMessageW(hwnd, EM_SETSEL, 0, -1);
        return 0;
    } else if (msg == WM_KEYDOWN && wParam == VK_TAB && dlg) {
        bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        dlg->cycle_focus_tab(shift_down ? -1 : 1);
        return 0;
    } else if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        if (dlg) dlg->hide();
        return 0;
    } else if (msg == WM_CHAR && (wParam == 0x01 || wParam == '\t' || wParam == 0x1B)) {
        return 0;
    }
    return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK ConverterDialog::window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<ConverterDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<ConverterDialog*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) ctx->hwnd_ = hwnd;
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle_message(msg, wParam, lParam);
}

LRESULT ConverterDialog::handle_message(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETOBJECT:
            return a11y_slot_.handle_wm_getobject(hwnd_, wParam, lParam, [this]() {
                if (layout_.items.empty()) {
                    layout_ = compute_converter_layout(model_, lang_, dpi_);
                }
                AccessibleWindowHost host;
                host.window_name = ui_str(lang_, LOTUS_STR_CONV_TITLE);
                std::vector<ConverterItemId> item_ids;
                for (size_t i = 0; i < layout_.items.size(); ++i) {
                    const auto& it = layout_.items[i];
                    if (!it.interactive) continue;
                    AccessibleItemInfo ai;
                    ai.client_rect = it.rect;
                    ai.name = it.label;
                    if (it.id == ConverterItemId::SrcCharsetDropdown ||
                        it.id == ConverterItemId::DstCharsetDropdown ||
                        it.id == ConverterItemId::CaseTransformDropdown) {
                        ai.role = ROLE_SYSTEM_DROPLIST;
                        ai.value = it.label;
                    } else {
                        ai.role = ROLE_SYSTEM_PUSHBUTTON;
                    }
                    if (!it.enabled) {
                        ai.state |= STATE_SYSTEM_UNAVAILABLE;
                    }
                    if (static_cast<int>(i) == focused_idx_) {
                        host.focused_child_index = static_cast<int>(host.items.size());
                    }
                    item_ids.push_back(it.id);
                    host.items.push_back(std::move(ai));
                }
                host.on_do_default_action = [this, item_ids](int child_idx) {
                    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) return;
                    if (child_idx < 0 || static_cast<size_t>(child_idx) >= item_ids.size()) return;
                    const ConverterItemId target_id = item_ids[static_cast<size_t>(child_idx)];
                    for (const auto& it : layout_.items) {
                        if (it.id == target_id && it.interactive && it.enabled) {
                            activate_item(it.id);
                            break;
                        }
                    }
                };
                return host;
            });

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, lotus_theme_to_colorref(tokens_.text_primary));
            SetBkColor(hdc, lotus_theme_to_colorref(tokens_.bg_input));
            return reinterpret_cast<LRESULT>(edit_bg_brush_);
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd_, &ps);
            paint(dc, &ps.rcPaint);
            EndPaint(hwnd_, &ps);
            return 0;
        }

        case WM_PRINTCLIENT:
            paint(reinterpret_cast<HDC>(wParam), nullptr);
            return 0;

        case WM_MOUSEMOVE: {
            if (!mouse_tracking_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd_;
                if (TrackMouseEvent(&tme)) mouse_tracking_ = true;
            }
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_converter(layout_, pt);
            if (idx != hovered_idx_) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_idx_ >= 0 && hovered_idx_ < n) ? &layout_.items[static_cast<size_t>(hovered_idx_)].rect : nullptr;
                const RECT* new_r = (idx >= 0 && idx < n) ? &layout_.items[static_cast<size_t>(idx)].rect : nullptr;
                hovered_idx_ = idx;
                invalidate_item_transition(hwnd_, old_r, new_r);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking_ = false;
            if (hovered_idx_ != -1) {
                const int n = static_cast<int>(layout_.items.size());
                const RECT* old_r = (hovered_idx_ >= 0 && hovered_idx_ < n) ? &layout_.items[static_cast<size_t>(hovered_idx_)].rect : nullptr;
                hovered_idx_ = -1;
                invalidate_item_transition(hwnd_, old_r, nullptr);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            pressed_idx_ = hit_test_converter(layout_, pt);
            has_press_down_ = true;
            if (pressed_idx_ >= 0 && IsWindowVisible(hwnd_)) {
                SetCapture(hwnd_);
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            pressed_idx_ = -1;
            has_press_down_ = false;
            return 0;

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd_) {
                ReleaseCapture();
            }
            bool had_down = has_press_down_;
            int expected = pressed_idx_;
            has_press_down_ = false;
            pressed_idx_ = -1;
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            int idx = hit_test_converter(layout_, pt);
            if (idx >= 0 && (!had_down || idx == expected)) {
                focused_idx_ = idx;
                activate_item(layout_.items[static_cast<size_t>(idx)].id);
            }
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                if (dropdown_.is_visible()) {
                    dropdown_.dismiss();
                } else {
                    hide();
                }
                return 0;
            }
            if (wParam == VK_TAB) {
                bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                cycle_focus_tab(shift_down ? -1 : 1);
                return 0;
            }
            if (wParam == VK_DOWN || wParam == VK_RIGHT) {
                move_focus(1);
                return 0;
            }
            if (wParam == VK_UP || wParam == VK_LEFT) {
                move_focus(-1);
                return 0;
            }
            if ((wParam == VK_SPACE || wParam == VK_RETURN) &&
                focused_idx_ >= 0 &&
                static_cast<size_t>(focused_idx_) < layout_.items.size()) {
                const auto& item = layout_.items[static_cast<size_t>(focused_idx_)];
                if (item.interactive && item.enabled) {
                    activate_item(item.id);
                }
                return 0;
            }
            break;

        case WM_CHAR:
            if (wParam == VK_TAB || wParam == VK_ESCAPE || wParam == VK_RETURN) {
                return 0;
            }
            break;

        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            if (msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE || is_system_theme_change_msg(msg, lParam) ||
                (lParam != 0 && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"Accessibility") == 0)) {
                lotus_theme_invalidate_win_os_cache();
                LotusThemeTokens tok{};
                lotus_theme_resolve_from_config(&theme_cfg_, false, &tok);
                refresh_theme(tok);
                return 0;
            }
            break;

        case WM_DPICHANGED:
            set_dpi(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;

        case WM_CLOSE:
            hide();
            return 0;

        case WM_DESTROY:
            a11y_slot_.detach();
            dropdown_.dismiss();
            backbuffer_.release();
            font_cache_.release();
            if (src_edit_ && orig_src_edit_proc_) {
                SetWindowLongPtrW(src_edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig_src_edit_proc_));
                RemovePropW(src_edit_, L"LotusConvDlg");
            }
            if (dst_edit_ && orig_dst_edit_proc_) {
                SetWindowLongPtrW(dst_edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig_dst_edit_proc_));
                RemovePropW(dst_edit_, L"LotusConvDlg");
            }
            src_edit_ = nullptr;
            dst_edit_ = nullptr;
            hwnd_ = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace lotus::win
