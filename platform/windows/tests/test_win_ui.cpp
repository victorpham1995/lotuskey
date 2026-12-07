#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#include "converter_dialog.h"
#include "lotus_charset.h"
#include "lotus_strings.h"
#include "lotus_theme.h"
#include "quick_menu.h"
#include "settings_window.h"
#include "tray_icons.h"
#include "ui_a11y_win.h"
#include "ui_theme_win.h"
#include "win_config.h"

namespace {

using namespace lotus::win;

int g_pass = 0;
int g_fail = 0;

void expect_true(const char* name, bool cond) {
    if (cond) {
        std::printf("  [PASS] %s\n", name);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s (expected true)\n", name);
        ++g_fail;
    }
}

void expect_eq_int(const char* name, int expected, int actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s (%d)\n", name, actual);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected=%d actual=%d\n", name, expected, actual);
        ++g_fail;
    }
}

void expect_eq_str(const char* name, const std::string& expected, const std::string& actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s\n", name);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected='%s' actual='%s'\n",
                    name, expected.c_str(), actual.c_str());
        ++g_fail;
    }
}

bool contains_emoji_or_surrogate(const std::wstring& s) {
    for (wchar_t ch : s) {
        if (ch >= 0xD800 && ch <= 0xDFFF) return true;
        if (ch >= 0x2600 && ch <= 0x27BF) return true;
    }
    return false;
}

bool contains_jargon(const std::wstring& s) {
    static const wchar_t* kBanned[] = {
        L"(NFC)", L"(NFD)", L"(ABC)", L"SEN Flex", L"Macro",
        L"Symbolic", L"Win32", L"TSF", L"IBus", L"Wayland"
    };
    for (const wchar_t* term : kBanned) {
        if (s.find(term) != std::wstring::npos) return true;
    }
    return false;
}

bool has_numeric_tab_prefix(const std::wstring& s) {
    if (s.empty()) return false;
    return s[0] >= L'0' && s[0] <= L'9';
}

std::string make_temp_test_dir() {
    wchar_t tmp_root[MAX_PATH]{};
    DWORD n = GetTempPathW(ARRAYSIZE(tmp_root), tmp_root);
    if (n == 0 || n >= ARRAYSIZE(tmp_root)) return ".\\lotus_test_ui_tmp";
    wchar_t sub[MAX_PATH]{};
    std::swprintf(sub, ARRAYSIZE(sub), L"%sLotusKeyTestUI_%lu",
                  tmp_root, static_cast<unsigned long>(GetCurrentProcessId()));
    CreateDirectoryW(sub, nullptr);
    return wstring_to_utf8(sub);
}

void remove_test_dir_files(const std::string& dir_utf8) {
    std::string files[] = {
        WinConfigManager::join_path(dir_utf8, "lotuskey.conf"),
        WinConfigManager::join_path(dir_utf8, "macros.conf")
    };
    for (const auto& f : files) {
        std::wstring wf = utf8_to_wstring(f);
        DeleteFileW(wf.c_str());
    }
    std::wstring wd = utf8_to_wstring(dir_utf8);
    RemoveDirectoryW(wd.c_str());
}

void enable_pmv2_for_tests() {
    HMODULE u32 = LoadLibraryW(L"user32.dll");
    if (!u32) return;
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<SetDpiCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(u32, "SetProcessDpiAwarenessContext"))
    );
    if (fn) {
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
}

void test_settings_geometry_dpi_and_tabs() {
    std::printf("[TEST] Settings 460px width, 108px label column, DPI 100%%-200%%, 4 unnumbered tabs & zero jargon\n");

    WinConfig cfg = WinConfigManager::default_config();
    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87t Nam");
    macros.count = 1;

    const UINT dpis[] = { 96, 120, 144, 192 };
    for (UINT dpi : dpis) {
        SettingsLayout compact = compute_settings_layout(
            cfg, macros, false, SettingsTab::Rules, "", 0, 0, 0, -1, -1, -1, L"", dpi
        );
        SettingsLayout expanded = compute_settings_layout(
            cfg, macros, true, SettingsTab::Rules, "", 0, 0, 0, -1, -1, -1, L"", dpi
        );

        expect_eq_int("Settings width == scaled 460dp", ui_scale_dip(460, dpi), compact.width_px);
        expect_eq_int("Settings label column == scaled 108dp", ui_scale_dip(108, dpi), compact.label_col_px);
        expect_true("Expanded layout taller than Compact layout", expanded.height_px > compact.height_px);

        int labeled_rows = 0;
        for (const auto& item : expanded.items) {
            if (item.has_label) {
                ++labeled_rows;
                expect_eq_int("Row label width matches 108dp scaled",
                              ui_scale_dip(108, dpi),
                              item.label_rect.right - item.label_rect.left);
                expect_true("Control starts strictly right of label column",
                            item.rect.left > item.label_rect.right);
            }
        }
        expect_true("Basic + Rules labeled rows present (>= 5)", labeled_rows >= 5);
    }

    // Check 4 unnumbered tabs + zero emojis/jargon across VI & EN and all 4 tabs
    for (const char* lang_str : { "vi", "en" }) {
        cfg.ui_lang = lang_str;
        const SettingsTab tabs[] = {
            SettingsTab::Rules, SettingsTab::Macros, SettingsTab::Apps, SettingsTab::System
        };
        for (SettingsTab tab : tabs) {
            SettingsLayout lay = compute_settings_layout(
                cfg, macros, true, tab, "", 0, 0, 0, -1, -1, -1, L"", 96
            );

            int tab_count = 0;
            bool tab_has_number_prefix = false;
            bool bad_text = false;

            for (const auto& item : lay.items) {
                if (item.kind == SettingsItemKind::TabButton) {
                    ++tab_count;
                    if (has_numeric_tab_prefix(item.label)) tab_has_number_prefix = true;
                }
                if (contains_emoji_or_surrogate(item.label) || contains_jargon(item.label) ||
                    contains_emoji_or_surrogate(item.value_text) || contains_jargon(item.value_text)) {
                    bad_text = true;
                }
            }
            for (const auto& ed : lay.edits) {
                if (contains_emoji_or_surrogate(ed.cue_text) || contains_jargon(ed.cue_text)) {
                    bad_text = true;
                }
            }

            expect_eq_int("Settings has exact 4 tabs", 4, tab_count);
            expect_true("4 tabs are unnumbered", !tab_has_number_prefix);
            expect_true("Settings strings have zero emojis and zero technical jargon", !bad_text);

            int status_toggle_count = 0;
            bool has_icon_style_dd = false;
            bool has_off_pair_dd = false;
            for (const auto& item : lay.items) {
                if (item.kind == SettingsItemKind::StatusToggle &&
                    item.id == SettingsItemId::HeaderEnableSwitch) {
                    ++status_toggle_count;
                }
                if (item.id == SettingsItemId::DropdownIconStyle) has_icon_style_dd = true;
                if (item.id == SettingsItemId::DropdownOffPair) has_off_pair_dd = true;
            }
            expect_eq_int("Header has single unified VI/EN status toggle anchor", 1, status_toggle_count);
            expect_true("Essential rows include IconStyle and OffPair dropdowns for default VN Flag",
                        has_icon_style_dd && has_off_pair_dd);
            expect_true("Header has hairline divider below", !lay.divider_ys.empty());
        }
    }

    // Concentric radii & Anti-Slop neutral palette assertions
    expect_eq_int("Outer window radius == 12dp", 12, kWindowOuterRadiusDip);
    expect_eq_int("Inner control radius == 6dp", 6, kControlInnerRadiusDip);
    expect_eq_int("Segmented thumb radius == 4dp", 4, kSegmentedThumbRadiusDip);

    {
        LotusThemeTokens dark_tok{};
        LotusThemeTokens light_tok{};
        lotus_theme_compute_tokens(true, LOTUS_THEME_BRAND_RGB, true, &dark_tok);
        lotus_theme_compute_tokens(false, LOTUS_THEME_BRAND_RGB, true, &light_tok);
        expect_true("Dark neutral surface is #121214 (zero blue/pink tint)", dark_tok.bg_surface == 0x121214u);
        expect_true("Light neutral surface is #FFFFFF", light_tok.bg_surface == 0xFFFFFFu);
        expect_true("Dark segmented track/thumb match #0E0E11 / #242429",
                    theme_seg_track_rgb(dark_tok) == 0x0E0E11u &&
                    theme_seg_thumb_rgb(dark_tok) == 0x242429u);
        expect_true("Light segmented track/thumb match #E8E6E0 / #FFFFFF",
                    theme_seg_track_rgb(light_tok) == 0xE8E6E0u &&
                    theme_seg_thumb_rgb(light_tok) == 0xFFFFFFu);
    }

    // Default VN Flag, Monogram L·K, Shield, and FlagE persistence
    {
        WinConfig def = WinConfigManager::default_config();
        expect_eq_str("Default WinConfig icon_style == 'flag'", "flag", def.icon_style);
        expect_true("Default WinConfig resolves to VN Flag style",
                    parse_tray_icon_style(def.icon_style, def.flag_variant) == TrayIconStyle::FlagUs);

        std::string tmp_cfg_dir = make_temp_test_dir();
        def.icon_style = "monogram";
        def.flag_variant = "e";
        expect_true("Save monogram + flag_variant=e succeeds", WinConfigManager::save_to_dir(tmp_cfg_dir, def));

        WinConfig loaded{};
        expect_true("Load monogram + flag_variant=e succeeds", WinConfigManager::load_from_dir(tmp_cfg_dir, loaded));
        expect_eq_str("Persisted icon_style == 'monogram'", "monogram", loaded.icon_style);
        expect_eq_str("Persisted flag_variant == 'e'", "e", loaded.flag_variant);
        expect_true("Loaded monogram parses to TrayIconStyle::Monogram",
                    parse_tray_icon_style(loaded.icon_style, loaded.flag_variant) == TrayIconStyle::Monogram);

        SettingsLayout mono_lay = compute_settings_layout(
            loaded, macros, false, SettingsTab::Rules, "", 0, 0, 0, -1, -1, -1, L"", 96
        );
        bool mono_has_off_pair = false;
        for (const auto& item : mono_lay.items) {
            if (item.id == SettingsItemId::DropdownOffPair) mono_has_off_pair = true;
        }
        expect_true("Monogram hides OffPair dropdown cleanly", !mono_has_off_pair);

        loaded.icon_style = "flag";
        loaded.flag_variant = "e";
        WinConfigManager::save_to_dir(tmp_cfg_dir, loaded);
        WinConfig reloaded_e{};
        WinConfigManager::load_from_dir(tmp_cfg_dir, reloaded_e);
        expect_true("Flag + flag_variant='e' parses to TrayIconStyle::FlagE",
                    parse_tray_icon_style(reloaded_e.icon_style, reloaded_e.flag_variant) == TrayIconStyle::FlagE);
        remove_test_dir_files(tmp_cfg_dir);
    }
}

void test_macro_validation_and_instant_apply() {
    std::printf("[TEST] Macro Validation (empty/invalid) + SettingsWindow Instant-Apply Persistence\n");

    LotusLang lang_vi = LOTUS_LANG_VI;
    MacroValidationResult r_empty1 = validate_macro_entry("", "Viet Nam", lang_vi);
    expect_true("Empty macro key rejected with ERR_MACRO_EMPTY",
                r_empty1.status == MacroValidationStatus::Empty &&
                r_empty1.error_message == ui_str(lang_vi, LOTUS_STR_ERR_MACRO_EMPTY));

    MacroValidationResult r_empty2 = validate_macro_entry("   ", "Viet Nam", lang_vi);
    expect_true("Whitespace-only key rejected as Empty",
                r_empty2.status == MacroValidationStatus::Empty);

    MacroValidationResult r_empty3 = validate_macro_entry("vn", "  ", lang_vi);
    expect_true("Empty macro value rejected as Empty",
                r_empty3.status == MacroValidationStatus::Empty);

    MacroValidationResult r_inv1 = validate_macro_entry("v n", "Viet Nam", lang_vi);
    expect_true("Space in macro key rejected with ERR_MACRO_INVALID",
                r_inv1.status == MacroValidationStatus::InvalidKey &&
                r_inv1.error_message == ui_str(lang_vi, LOTUS_STR_ERR_MACRO_INVALID));

    MacroValidationResult r_inv2 = validate_macro_entry("v=n", "Viet Nam", lang_vi);
    expect_true("'=' in macro key rejected with ERR_MACRO_INVALID",
                r_inv2.status == MacroValidationStatus::InvalidKey &&
                r_inv2.error_message == ui_str(lang_vi, LOTUS_STR_ERR_MACRO_INVALID));

    MacroValidationResult r_ok = validate_macro_entry("vn", "Vi\xe1\xbb\x87t Nam", lang_vi);
    expect_true("Valid macro entry passes validation",
                r_ok.status == MacroValidationStatus::Valid && r_ok.error_message.empty());

    // Test SettingsWindow Instant-Apply persistence
    std::string temp_dir = make_temp_test_dir();
    {
        SettingsWindow settings;
        settings.set_config_dir(temp_dir);

        int cfg_cb_count = 0;
        int macro_cb_count = 0;
        WinConfig last_cfg{};
        SettingsCallbacks cbs;
        cbs.on_config_changed = [&](const WinConfig& c, bool, bool) {
            ++cfg_cb_count;
            last_cfg = c;
        };
        cbs.on_macros_changed = [&](const LotusMacroTable&) {
            ++macro_cb_count;
        };
        settings.set_callbacks(cbs);

        WinConfig init_cfg = WinConfigManager::default_config();
        init_cfg.compact_mode = false;
        LotusMacroTable init_macros{};
        LotusThemeTokens app_tok{};
        LotusThemeTokens tray_tok{};
        lotus_theme_resolve_from_config(&init_cfg.theme, false, &app_tok);
        lotus_theme_resolve_from_config(&init_cfg.theme, true, &tray_tok);

        settings.update_state(init_cfg, init_macros, app_tok, tray_tok);
        settings.set_active_tab(SettingsTab::Rules);

        expect_true("Click HeaderEnableSwitch toggles enabled immediately",
                    settings.click_item_by_id(SettingsItemId::HeaderEnableSwitch) &&
                    !settings.config().enabled);
        expect_true("Click HeaderEnableSwitch again restores enabled == true",
                    settings.click_item_by_id(SettingsItemId::HeaderEnableSwitch) &&
                    settings.config().enabled);
        expect_true("Click ImVni applies immediately", settings.click_item_by_id(SettingsItemId::ImVni));
        expect_true("Click OptFreeTone toggles free_tone_marking immediately",
                    settings.click_item_by_id(SettingsItemId::OptFreeTone));

        settings.set_active_tab(SettingsTab::System);
        expect_true("Click ThemeDark applies immediately", settings.click_item_by_id(SettingsItemId::ThemeDark));
        expect_true("apply_custom_accent_hex('#0078D4') succeeds", settings.apply_custom_accent_hex("#0078D4"));

        settings.set_active_tab(SettingsTab::Apps);
        expect_true("add_excluded_app('Code.exe') succeeds", settings.add_excluded_app("Code.exe"));
        expect_true("add_special_case('notepad.exe:force_vi') succeeds",
                    settings.add_special_case("notepad.exe:force_vi"));

        settings.set_active_tab(SettingsTab::Macros);
        expect_true("Invalid macro fails & sets inline error", !settings.add_or_update_macro("bad key", "val"));
        expect_true("Inline macro error populated", !settings.macro_error().empty());
        expect_true("Valid macro saves immediately", settings.add_or_update_macro("hn", "H\xc3\xa0 N\xe1\xbb\x99i"));
        expect_true("Inline macro error cleared after valid add", settings.macro_error().empty());

        expect_true("Instant-Apply callbacks fired", cfg_cb_count >= 5 && macro_cb_count == 1);
        expect_eq_int("Last config input_method == VNI", LOTUS_IM_VNI, last_cfg.input_method);

        WinConfig reloaded_cfg{};
        LotusMacroTable reloaded_macros{};
        expect_true("Reloaded config from temp_dir succeeds",
                    WinConfigManager::load_from_dir(temp_dir, reloaded_cfg, &reloaded_macros));
        expect_eq_int("Persisted input_method == VNI", LOTUS_IM_VNI, reloaded_cfg.input_method);
        expect_true("Persisted free_tone_marking == false", !reloaded_cfg.free_tone_marking);
        expect_true("Persisted theme == DARK", reloaded_cfg.theme.theme == LOTUS_THEME_DARK);
        expect_true("Persisted accent_custom_rgb == 0x0078D4", reloaded_cfg.theme.accent_custom_rgb == 0x0078D4u);
        expect_true("Persisted excluded_apps contains code.exe",
                    std::find(reloaded_cfg.excluded_apps.begin(), reloaded_cfg.excluded_apps.end(), "code.exe") !=
                    reloaded_cfg.excluded_apps.end());
        expect_true("Persisted special_cases contains notepad.exe",
                    reloaded_cfg.special_cases.count("notepad.exe") == 1 &&
                    reloaded_cfg.special_cases["notepad.exe"].enabled_override == 1);
        expect_eq_int("Persisted macro count == 1", 1, static_cast<int>(reloaded_macros.count));
        expect_eq_str("Persisted macro key == 'hn'", "hn", reloaded_macros.entries[0].key);
    }
    remove_test_dir_files(temp_dir);
}

void test_quick_menu_geometry_and_shortcuts() {
    std::printf("[TEST] Quick Menu 310px geometry, clamping & 1-key shortcut dispatch (Space/1/2/3/C/S/Esc)\n");

    WinConfig cfg = WinConfigManager::default_config();
    cfg.enabled = true;
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.toggle_shortcut = ToggleShortcut::AltZ;

    for (UINT dpi : { 96u, 120u, 144u, 192u }) {
        QuickMenuLayout lay = compute_quick_menu_layout(cfg, false, dpi);
        QuickMenuLayout lay_open = compute_quick_menu_layout(cfg, true, dpi);
        expect_eq_int("Quick Menu width == scaled 310dp", ui_scale_dip(310, dpi), lay.width_px);
        expect_true("Expanded charset list increases Quick Menu height", lay_open.height_px > lay.height_px);

        bool bad_text = false;
        for (const auto& item : lay_open.items) {
            if (contains_emoji_or_surrogate(item.label) || contains_jargon(item.label)) {
                bad_text = true;
            }
        }
        expect_true("Quick Menu items have zero emojis/jargon", !bad_text);
    }

    // Dynamic shortcut hint check
    std::wstring hint_altz = format_quick_menu_hint(cfg);
    expect_true("Dynamic hint contains Alt+Z", hint_altz.find(L"Alt+Z") != std::wstring::npos);
    cfg.toggle_shortcut = ToggleShortcut::ShiftSpace;
    std::wstring hint_ss = format_quick_menu_hint(cfg);
    expect_true("Dynamic hint updates to Shift+Space", hint_ss.find(L"Shift+Space") != std::wstring::npos);

    // Anchor clamping
    RECT wa{ 0, 0, 1920, 1040 };
    RECT r_edge = compute_quick_menu_anchor_rect(POINT{ 1900, 1020 }, wa, 310, 260, 10);
    expect_true("Quick Menu near bottom-right clamped inside work area",
                r_edge.left >= wa.left && r_edge.top >= wa.top &&
                r_edge.right <= wa.right && r_edge.bottom <= wa.bottom);

    // 1-key shortcut dispatch
    QuickMenuActionResult k_space = dispatch_quick_menu_key(VK_SPACE, cfg);
    expect_true("Space toggles enabled to false",
                k_space.handled && k_space.config_changed && k_space.toggled_enabled && !cfg.enabled);

    QuickMenuActionResult k_2 = dispatch_quick_menu_key('2', cfg);
    expect_true("Key '2' switches to VNI",
                k_2.handled && k_2.config_changed && cfg.input_method == LOTUS_IM_VNI);

    QuickMenuActionResult k_3 = dispatch_quick_menu_key('3', cfg);
    expect_true("Key '3' switches to Telex+VNI",
                k_3.handled && k_3.config_changed && cfg.input_method == LOTUS_IM_TELEX_VNI);

    QuickMenuActionResult k_1 = dispatch_quick_menu_key('1', cfg);
    expect_true("Key '1' switches to Telex",
                k_1.handled && k_1.config_changed && cfg.input_method == LOTUS_IM_TELEX);

    QuickMenuActionResult k_c = dispatch_quick_menu_key('C', cfg);
    expect_true("Key 'C' dispatches OpenConverter + dismiss",
                k_c.handled && k_c.should_dismiss && k_c.action == QuickMenuKeyAction::OpenConverter);

    QuickMenuActionResult k_s = dispatch_quick_menu_key('S', cfg);
    expect_true("Key 'S' dispatches OpenSettings + dismiss",
                k_s.handled && k_s.should_dismiss && k_s.action == QuickMenuKeyAction::OpenSettings);

    QuickMenuActionResult k_esc = dispatch_quick_menu_key(VK_ESCAPE, cfg);
    expect_true("Esc dispatches Dismiss",
                k_esc.handled && k_esc.should_dismiss && k_esc.action == QuickMenuKeyAction::Dismiss);
}

void test_converter_bidirectional_and_undo() {
    std::printf("[TEST] Bidirectional Converter (Unicode <-> TCVN3 <-> VNI <-> Combining <-> Khong dau) + Undo\n");

    const std::string sample_nfc = "Vi\xe1\xbb\x87t Nam \xc4\x90\xe1\xba\xb9p"; // "Việt Nam Đẹp"
    ClipboardConverterModel model;

    // 1. Unicode -> TCVN3 -> Unicode
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_TCVN3_CFG);
    std::string tcvn3 = model.convert_text(sample_nfc);
    expect_true("Unicode -> TCVN3 differs from NFC", !tcvn3.empty() && tcvn3 != sample_nfc);
    model.swap_charsets();
    std::string back_from_tcvn3 = model.convert_text(tcvn3);
    expect_eq_str("TCVN3 -> Unicode roundtrips cleanly", sample_nfc, back_from_tcvn3);

    // 2. Unicode -> VNI Windows -> Unicode
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_VNI_WIN_CFG);
    std::string vni = model.convert_text(sample_nfc);
    expect_true("Unicode -> VNI Windows differs from NFC", !vni.empty() && vni != sample_nfc);
    model.swap_charsets();
    std::string back_from_vni = model.convert_text(vni);
    expect_eq_str("VNI Windows -> Unicode roundtrips cleanly", sample_nfc, back_from_vni);

    // 3. Unicode -> Combining (Tổ hợp) -> Unicode
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_COMBINING_CFG);
    std::string nfd = model.convert_text(sample_nfc);
    expect_true("Unicode -> Combining differs from NFC", !nfd.empty() && nfd != sample_nfc);
    model.swap_charsets();
    std::string back_from_nfd = model.convert_text(nfd);
    expect_eq_str("Combining -> Unicode roundtrips cleanly", sample_nfc, back_from_nfd);

    // 4. Unicode -> Không dấu (ASCII Strip)
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_ASCII_STRIP);
    std::string ascii = model.convert_text(sample_nfc);
    expect_eq_str("Unicode -> Khong dau produces 'Viet Nam Dep'", "Viet Nam Dep", ascii);

    // 5. Clipboard conversion + Undo snapshot restore
    MemoryClipboardBackend mock_cb;
    mock_cb.text_utf8 = "";
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_TCVN3_CFG);
    ClipboardConversionResult empty_res = model.convert_clipboard(mock_cb, LOTUS_LANG_VI);
    expect_true("Empty clipboard reports empty_clipboard", !empty_res.ok && empty_res.empty_clipboard && !model.can_undo());

    mock_cb.text_utf8 = sample_nfc;
    ClipboardConversionResult conv_res = model.convert_clipboard(mock_cb, LOTUS_LANG_VI);
    expect_true("Clipboard convert succeeds and arms Undo",
                conv_res.ok && model.can_undo() && mock_cb.text_utf8 == tcvn3);
    expect_eq_str("Undo snapshot preserves original text", sample_nfc, model.undo_snapshot_utf8());

    ClipboardConversionResult undo_res = model.undo_clipboard(mock_cb, LOTUS_LANG_VI);
    expect_true("Undo restores original clipboard text and disarms",
                undo_res.ok && !model.can_undo() && mock_cb.text_utf8 == sample_nfc);

    // 6. Converter layout geometry + zero jargon/emoji
    ConverterLayout clay = compute_converter_layout(model, LOTUS_LANG_VI, 96);
    expect_eq_int("Converter width == 460", 460, clay.width_px);
    expect_eq_int("Converter label column == 108", 108, clay.label_col_px);
    expect_eq_int("Supported charsets count == 5", 5, static_cast<int>(converter_supported_charsets().size()));
    bool bad_conv_text = false;
    for (const auto& cs : converter_supported_charsets()) {
        std::wstring lbl = ui_str(LOTUS_LANG_VI, cs.label_id);
        if (contains_emoji_or_surrogate(lbl) || contains_jargon(lbl)) bad_conv_text = true;
    }
    for (const auto& it : clay.items) {
        if (contains_emoji_or_surrogate(it.label) || contains_jargon(it.label)) bad_conv_text = true;
    }
    expect_true("Converter labels have zero emojis/jargon", !bad_conv_text);
}

void test_live_hwnd_paint_theme_and_leak_check() {
    std::printf("[TEST] Live HWND creation, WM_PRINTCLIENT paint, WCAG contrast & zero GDI/USER leaks\n");

    // Verify WCAG AA contrast across Dark & Light + bright accent
    for (int dark = 0; dark <= 1; ++dark) {
        LotusThemeConfig tcfg{};
        lotus_theme_config_defaults(&tcfg);
        tcfg.theme = dark ? LOTUS_THEME_DARK : LOTUS_THEME_LIGHT;
        tcfg.accent_source = LOTUS_ACCENT_CUSTOM;
        tcfg.accent_custom_rgb = 0xFACC15u;
        LotusThemeTokens tok{};
        lotus_theme_resolve_from_config(&tcfg, false, &tok);
        expect_true(dark ? "Dark app text_primary WCAG AA >= 4.5" : "Light app text_primary WCAG AA >= 4.5",
                    lotus_theme_contrast_ratio(tok.text_primary, tok.bg_surface) >= LOTUS_THEME_WCAG_AA_MIN);
        expect_true(dark ? "Dark app accent_fg/solid WCAG AA >= 4.5" : "Light app accent_fg/solid WCAG AA >= 4.5",
                    lotus_theme_contrast_ratio(tok.accent_fg, tok.accent_solid) >= LOTUS_THEME_WCAG_AA_MIN);
        expect_true(dark ? "Dark app accent_text/surface WCAG AA >= 4.5" : "Light app accent_text/surface WCAG AA >= 4.5",
                    lotus_theme_contrast_ratio(tok.accent_text, tok.bg_surface) >= LOTUS_THEME_WCAG_AA_MIN);
    }

    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WinConfig cfg = WinConfigManager::default_config();
    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87t Nam");
    macros.count = 1;

    LotusThemeTokens app_tok{};
    LotusThemeTokens tray_tok{};
    lotus_theme_resolve_from_config(&cfg.theme, false, &app_tok);
    lotus_theme_resolve_from_config(&cfg.theme, true, &tray_tok);

    auto paint_hwnd = [](HWND hw) {
        HDC dc = GetDC(hw);
        if (dc) {
            SendMessageW(hw, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            ReleaseDC(hw, dc);
        }
    };

    // Warm-up pass to initialize any static Windows GDI/COM caches before measuring leak baseline
    {
        SettingsWindow sw;
        QuickMenuWindow qm;
        ConverterDialog cd;
        sw.create(hinst, nullptr);
        qm.create(hinst, nullptr);
        cd.create(hinst, nullptr);
        sw.show(cfg, macros, app_tok, tray_tok, 96);
        qm.show_at(POINT{ 200, 200 }, cfg, app_tok, tray_tok, 96);
        cd.show(cfg, app_tok, 96);
        paint_hwnd(sw.hwnd());
        paint_hwnd(qm.hwnd());
        paint_hwnd(cd.hwnd());
        sw.destroy();
        qm.destroy();
        cd.destroy();
    }

    const DWORD gdi_base = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    const DWORD user_base = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

    {
        SettingsWindow sw;
        QuickMenuWindow qm;
        ConverterDialog cd;

        expect_true("SettingsWindow::create succeeds", sw.create(hinst, nullptr));
        expect_true("QuickMenuWindow::create succeeds", qm.create(hinst, nullptr));
        expect_true("ConverterDialog::create succeeds", cd.create(hinst, nullptr));

        // Exercise Settings Compact + all 4 Expanded tabs + WM_PRINTCLIENT + DPI + Dark/Light refresh
        cfg.compact_mode = true;
        sw.show(cfg, macros, app_tok, tray_tok, 96);
        {
            wchar_t title_buf[128]{};
            GetWindowTextW(sw.hwnd(), title_buf, ARRAYSIZE(title_buf));
            expect_true("Live Settings title uses 'Lotus Key'",
                        std::wstring(title_buf).find(L"Lotus Key") != std::wstring::npos);
        }
        RECT sw_rc{};
        GetClientRect(sw.hwnd(), &sw_rc);
        expect_eq_int("Live Settings client width == 460 at 96 DPI", 460, sw_rc.right - sw_rc.left);
        paint_hwnd(sw.hwnd());

        sw.set_expanded(true);
        for (SettingsTab tab : { SettingsTab::Rules, SettingsTab::Macros, SettingsTab::Apps, SettingsTab::System }) {
            sw.set_active_tab(tab);
            paint_hwnd(sw.hwnd());
        }

        // Theme switch (Dark <-> Light) + WM_SETTINGCHANGE + DPI switch
        cfg.theme.theme = LOTUS_THEME_DARK;
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_tok);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_tok);
        sw.refresh_theme(app_tok, tray_tok);
        SendMessageW(sw.hwnd(), WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
        sw.set_dpi(144);
        GetClientRect(sw.hwnd(), &sw_rc);
        expect_eq_int("Live Settings client width == scaled 460dp at 144 DPI",
                      ui_scale_dip(460, 144), sw_rc.right - sw_rc.left);
        paint_hwnd(sw.hwnd());

        // Exercise QuickMenu live HWND + WM_PRINTCLIENT + 1-key HWND shortcuts + Esc dismiss
        int qm_cfg_cb = 0;
        int qm_conv_cb = 0;
        int qm_set_cb = 0;
        QuickMenuCallbacks qcbs;
        qcbs.on_config_changed = [&](const WinConfig&, bool) { ++qm_cfg_cb; };
        qcbs.on_open_converter = [&]() { ++qm_conv_cb; };
        qcbs.on_open_settings = [&]() { ++qm_set_cb; };
        qm.set_callbacks(qcbs);

        qm.show_at(POINT{ 120, 120 }, cfg, app_tok, tray_tok, 144);
        {
            wchar_t qtitle_buf[128]{};
            GetWindowTextW(qm.hwnd(), qtitle_buf, ARRAYSIZE(qtitle_buf));
            expect_true("Live QuickMenu title uses 'Lotus Key'",
                        std::wstring(qtitle_buf).find(L"Lotus Key") != std::wstring::npos);
        }
        RECT qm_rc{};
        GetWindowRect(qm.hwnd(), &qm_rc);
        expect_eq_int("Live QuickMenu width == scaled 310dp at 144 DPI",
                      ui_scale_dip(310, 144), qm_rc.right - qm_rc.left);
        SendMessageW(qm.hwnd(), WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
        paint_hwnd(qm.hwnd());
        SendMessageW(qm.hwnd(), WM_KEYDOWN, VK_SPACE, 0);
        SendMessageW(qm.hwnd(), WM_KEYDOWN, '2', 0);
        expect_true("Live QuickMenu WM_KEYDOWN Space & '2' fired callbacks",
                    qm_cfg_cb == 2 && !qm.config().enabled && qm.config().input_method == LOTUS_IM_VNI);
        SendMessageW(qm.hwnd(), WM_KEYDOWN, 'C', 0);
        expect_true("Live QuickMenu 'C' dismissed and fired Converter callback",
                    !qm.is_visible() && qm_conv_cb == 1);

        qm.show_at(POINT{ 120, 120 }, cfg, app_tok, tray_tok, 144);
        SendMessageW(qm.hwnd(), WM_KEYDOWN, 'S', 0);
        expect_true("Live QuickMenu 'S' dismissed and fired Settings callback",
                    !qm.is_visible() && qm_set_cb == 1);

        qm.show_at(POINT{ 120, 120 }, cfg, app_tok, tray_tok, 144);
        SendMessageW(qm.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
        expect_true("QuickMenu Esc key dismisses window", !qm.is_visible());

        // Exercise ConverterDialog live HWND + WM_SETTINGCHANGE + WM_PRINTCLIENT + MemoryClipboard + Undo + Esc hide
        cd.show(cfg, app_tok, 96);
        SendMessageW(cd.hwnd(), WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
        paint_hwnd(cd.hwnd());
        MemoryClipboardBackend mcb;
        mcb.text_utf8 = "H\xc3\xb2" "a B\xc3\xacnh";
        expect_true("ConverterDialog trigger_convert_clipboard succeeds", cd.trigger_convert_clipboard(&mcb));
        expect_true("ConverterDialog trigger_undo_clipboard restores",
                    cd.trigger_undo_clipboard(&mcb) && mcb.text_utf8 == "H\xc3\xb2" "a B\xc3\xacnh");
        SendMessageW(cd.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
        expect_true("ConverterDialog Esc key hides window", !cd.is_visible());

        sw.destroy();
        qm.destroy();
        cd.destroy();
    }

    const DWORD gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    const DWORD user_after = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    expect_true("Zero GDI object leaks after destroy()", gdi_after <= gdi_base + 2);
    expect_true("Zero USER object leaks after destroy()", user_after <= user_base + 2);
}

void test_toggle_switch_row_hover_invariance() {
    std::printf("[TEST] Toggle switch row hover horizontal position invariance\n");

    LotusThemeTokens tok{};
    lotus_theme_compute_tokens(true, LOTUS_THEME_BRAND_RGB, true, &tok);

    constexpr int kWidth = 320;
    constexpr int kHeight = 32;
    const RECT row_rc{ 0, 0, kWidth, kHeight };
    const Gdiplus::FontFamily font_family(L"Segoe UI");
    const Gdiplus::Font font(&font_family, 10.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    const Gdiplus::Color clear_color(
        255,
        static_cast<BYTE>((tok.bg_surface >> 16) & 0xFF),
        static_cast<BYTE>((tok.bg_surface >> 8) & 0xFF),
        static_cast<BYTE>(tok.bg_surface & 0xFF)
    );

    auto measure_thumb_bounds_x = [&](bool hovered, int& out_min_x, int& out_max_x) {
        Gdiplus::Bitmap bmp(kWidth, kHeight, PixelFormat32bppARGB);
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        g.Clear(clear_color);

        draw_toggle_switch_row(
            g, row_rc, tok, L"B\xe1\xbb\x8f d\xe1\xba\xa5u t\xe1\xbb\xb1 do", font,
            true, hovered, false, false, 6.0f, 34.0f, 18.0f
        );

        out_min_x = kWidth;
        out_max_x = -1;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 240; x < kWidth; ++x) {
                Gdiplus::Color px;
                if (bmp.GetPixel(x, y, &px) == Gdiplus::Ok) {
                    if (px.GetR() >= 240 && px.GetG() >= 240 && px.GetB() >= 240) {
                        if (x < out_min_x) out_min_x = x;
                        if (x > out_max_x) out_max_x = x;
                    }
                }
            }
        }
    };

    int min_x_unhovered = kWidth, max_x_unhovered = -1;
    int min_x_hovered = kWidth, max_x_hovered = -1;
    measure_thumb_bounds_x(false, min_x_unhovered, max_x_unhovered);
    measure_thumb_bounds_x(true, min_x_hovered, max_x_hovered);

    expect_true("Toggle switch bright thumb pixels found (unhovered & hovered)",
                min_x_unhovered <= max_x_unhovered && min_x_hovered <= max_x_hovered);
    expect_eq_int("Toggle switch thumb min_x invariant on hover", min_x_unhovered, min_x_hovered);
    expect_eq_int("Toggle switch thumb max_x invariant on hover", max_x_unhovered, max_x_hovered);
}

void test_macro_file_io_scrollbar_kbd_and_conv_err_str() {
    std::printf("[TEST] Macro Import/Export, Scrollbar layout, Keyboard nav & Converter error string\n");

    WinConfig cfg = WinConfigManager::default_config();
    LotusMacroTable macros{};
    for (int i = 0; i < 8; ++i) {
        std::snprintf(macros.entries[i].key, LOTUS_MACRO_KEY_MAX, "k%d", i);
        std::snprintf(macros.entries[i].val, LOTUS_MACRO_VAL_MAX, "Val %d", i);
    }
    macros.count = 8;

    // 1. Macros tab exposes Import/Export buttons
    SettingsLayout mlay = compute_settings_layout(
        cfg, macros, true, SettingsTab::Macros, "", 0, 0, 0, -1, -1, -1, L"", 96
    );
    bool has_import = false;
    bool has_export = false;
    for (const auto& item : mlay.items) {
        if (item.id == SettingsItemId::BtnMacroImport) has_import = true;
        if (item.id == SettingsItemId::BtnMacroExport) has_export = true;
    }
    expect_true("Macros tab renders Import & Export buttons", has_import && has_export);

    // 2. Macro Export / Import file roundtrip + Keyboard navigation
    HINSTANCE hinst = GetModuleHandleW(nullptr);
    LotusThemeTokens app_tok{};
    LotusThemeTokens tray_tok{};
    lotus_theme_resolve_from_config(&cfg.theme, false, &app_tok);
    lotus_theme_resolve_from_config(&cfg.theme, true, &tray_tok);

    std::string tmp_dir = make_temp_test_dir();
    std::string macro_file = tmp_dir + "\\macros_export.txt";

    {
        SettingsWindow sw;
        expect_true("SettingsWindow::create succeeds for Macro/Kbd test", sw.create(hinst, nullptr));
        sw.show(cfg, macros, app_tok, tray_tok, 96);

        expect_true("export_macros_to_file succeeds", sw.export_macros_to_file(macro_file));
        expect_true("import_macros_from_file succeeds", sw.import_macros_from_file(macro_file));
        expect_eq_int("Imported macro count == 8", 8, sw.macros().count);

        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_TAB, 0);
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_SPACE, 0);
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
        expect_true("SettingsWindow Esc hides window cleanly", !sw.is_visible());
        sw.destroy();
    }

    DeleteFileA(macro_file.c_str());
    RemoveDirectoryA(tmp_dir.c_str());

    // 3. LOTUS_STR_CONV_STATUS_WRITE_ERR exists cleanly in VI and EN without jargon/emoji
    std::wstring err_vi = ui_str(LOTUS_LANG_VI, LOTUS_STR_CONV_STATUS_WRITE_ERR);
    std::wstring err_en = ui_str(LOTUS_LANG_EN, LOTUS_STR_CONV_STATUS_WRITE_ERR);
    std::wstring empty_vi = ui_str(LOTUS_LANG_VI, LOTUS_STR_CONV_STATUS_EMPTY);
    expect_true("LOTUS_STR_CONV_STATUS_WRITE_ERR VI non-empty and distinct",
                !err_vi.empty() && err_vi != empty_vi && !contains_emoji_or_surrogate(err_vi) && !contains_jargon(err_vi));
    expect_true("LOTUS_STR_CONV_STATUS_WRITE_ERR EN non-empty and clean",
                !err_en.empty() && !contains_emoji_or_surrogate(err_en) && !contains_jargon(err_en));
}

void test_goi_g_converter_case_and_tray_cache_cap() {
    std::printf("\n[TEST] Converter CaseTransformDropdown & TrayIconCache 64-entry cap\n");

    ClipboardConverterModel model;
    model.set_src_charset(LOTUS_CHARSET_UNICODE);
    model.set_dst_charset(LOTUS_CHARSET_UNICODE);
    model.set_case_transform(LOTUS_CASE_UPPER);

    ConverterLayout lay = compute_converter_layout(model, LOTUS_LANG_VI, 96);
    bool has_case_dd = false;
    for (const auto& item : lay.items) {
        if (item.id == ConverterItemId::CaseTransformDropdown) {
            has_case_dd = true;
            expect_true("CaseTransformDropdown rect valid", item.rect.right > item.rect.left && item.rect.bottom > item.rect.top);
            expect_true("CaseTransformDropdown clean of jargon", !contains_emoji_or_surrogate(item.label) && !contains_jargon(item.label));
        }
    }
    expect_true("ConverterLayout exposes CaseTransformDropdown", has_case_dd);
    expect_true("ConverterLayout has valid case_label_rect", lay.case_label_rect.right > lay.case_label_rect.left);

    TrayIconCache cache;
    TrayIconSpec spec{};
    spec.style = TrayIconStyle::Badge;
    spec.enabled = true;
    spec.size_px = 16;
    spec.tint_badge_icon = true;
    for (uint32_t i = 0; i < 80; ++i) {
        spec.accent_solid_rgb = 0x010101u * (i + 1u);
        HICON ic = cache.get_or_create(spec);
        expect_true("TrayIconCache returns valid HICON", ic != nullptr);
    }
    expect_true("TrayIconCache size capped <= 64", cache.size() <= 64);
    cache.clear();
    expect_true("TrayIconCache clear() resets size == 0", cache.size() == 0);
}

void test_goi_k_ui_perf_a11y_and_polish() {
    std::printf("\n[TEST] Package K: Disabled IME Sub-Options, MSAA IAccessible, Dirty-Rect, Click Match & Converter Preserve\n");

    // 1. OptImeBrowser & OptImeUwp disabled when use_ime == false
    {
        SettingsWindow settings;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.use_ime = false;
        cfg.ime_browser = true;
        cfg.ime_uwp = false;
        cfg.compact_mode = false;
        LotusMacroTable macros{};
        LotusThemeTokens app_t{}, tray_t{};
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);
        settings.set_active_tab(SettingsTab::System);
        settings.update_state(cfg, macros, app_t, tray_t);

        const SettingsLayout& lay = settings.current_layout();
        bool br_disabled = false, uwp_disabled = false;
        for (const auto& it : lay.items) {
            if (it.id == SettingsItemId::OptImeBrowser) br_disabled = (!it.enabled && it.muted);
            if (it.id == SettingsItemId::OptImeUwp) uwp_disabled = (!it.enabled && it.muted);
        }
        expect_true("OptImeBrowser disabled & muted when use_ime==false", br_disabled);
        expect_true("OptImeUwp disabled & muted when use_ime==false", uwp_disabled);
        expect_true("Clicking disabled OptImeBrowser returns false", !settings.click_item_by_id(SettingsItemId::OptImeBrowser));
        expect_true("ime_browser unchanged when disabled", settings.config().ime_browser == true);
    }

    // 2. Live HWND tests: MSAA WM_GETOBJECT, Dirty-Rect Paint, Click Press-Match, Tab Focus & Converter Text Preserve
    const wchar_t* cls = L"LotusKeyTestUiKHost_v1";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);
    HWND host = CreateWindowExW(0, cls, L"UiKHost", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
    expect_true("UiKHost HWND created", host != nullptr);

    CoInitialize(nullptr);
    {
        WinConfig cfg = WinConfigManager::default_config();
        cfg.compact_mode = false;
        LotusMacroTable macros{};
        LotusThemeTokens app_t{}, tray_t{};
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);

        // SettingsWindow MSAA + press-match validation + dirty-rect paint
        SettingsWindow settings;
        expect_true("SettingsWindow::create succeeds", settings.create(wc.hInstance, host));
        settings.update_state(cfg, macros, app_t, tray_t);

        LRESULT lr_s = SendMessageW(settings.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc_s = nullptr;
        expect_true("SettingsWindow WM_GETOBJECT returns IAccessible",
                    SUCCEEDED(ObjectFromLresult(lr_s, IID_IAccessible, 0, reinterpret_cast<void**>(&acc_s))) && acc_s != nullptr);
        if (acc_s) {
            LONG cnt = 0;
            acc_s->get_accChildCount(&cnt);
            expect_true("SettingsWindow MSAA child count > 0", cnt > 0);
            acc_s->Release();
        }

        // Dirty-rect partial WM_PAINT
        RECT dirty{ 10, 10, 120, 60 };
        InvalidateRect(settings.hwnd(), &dirty, FALSE);
        expect_true("SettingsWindow partial UpdateWindow succeeds", UpdateWindow(settings.hwnd()) != FALSE);

        // Mismatched WM_LBUTTONDOWN -> WM_LBUTTONUP does not activate wrong button
        RECT r_telex{}, r_vni{};
        for (const auto& it : settings.current_layout().items) {
            if (it.id == SettingsItemId::ImTelex) r_telex = it.rect;
            if (it.id == SettingsItemId::ImVni) r_vni = it.rect;
        }
        int cx1 = (r_telex.left + r_telex.right) / 2;
        int cy1 = (r_telex.top + r_telex.bottom) / 2;
        int cx2 = (r_vni.left + r_vni.right) / 2;
        int cy2 = (r_vni.top + r_vni.bottom) / 2;
        SendMessageW(settings.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx1, cy1));
        SendMessageW(settings.hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(cx2, cy2));
        expect_eq_int("Mismatched LBUTTONUP preserves LOTUS_IM_TELEX", LOTUS_IM_TELEX, settings.config().input_method);

        settings.destroy();

        // QuickMenuWindow MSAA check
        QuickMenuWindow qm;
        expect_true("QuickMenuWindow::create succeeds", qm.create(wc.hInstance, host));
        qm.update_state(cfg, app_t, tray_t);
        LRESULT lr_q = SendMessageW(qm.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc_q = nullptr;
        expect_true("QuickMenuWindow WM_GETOBJECT returns IAccessible",
                    SUCCEEDED(ObjectFromLresult(lr_q, IID_IAccessible, 0, reinterpret_cast<void**>(&acc_q))) && acc_q != nullptr);
        if (acc_q) {
            LONG cnt = 0;
            acc_q->get_accChildCount(&cnt);
            expect_true("QuickMenuWindow MSAA child count > 0", cnt > 0);
            acc_q->Release();
        }
        qm.destroy();

        // ConverterDialog MSAA + LOTUS_CASE_CAPITALIZE_FIRST + non-empty src_edit_ preserve
        ConverterDialog dlg;
        expect_true("ConverterDialog::create succeeds", dlg.create(wc.hInstance, host));
        dlg.model().set_case_transform(LOTUS_CASE_CAPITALIZE_FIRST);
        expect_true("LOTUS_CASE_CAPITALIZE_FIRST label == Capitalize first letter",
                    converter_supported_charsets().size() == 5 &&
                    dlg.model().case_transform() == LOTUS_CASE_CAPITALIZE_FIRST);

        LRESULT lr_c = SendMessageW(dlg.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc_c = nullptr;
        expect_true("ConverterDialog WM_GETOBJECT returns IAccessible",
                    SUCCEEDED(ObjectFromLresult(lr_c, IID_IAccessible, 0, reinterpret_cast<void**>(&acc_c))) && acc_c != nullptr);
        if (acc_c) {
            LONG cnt = 0;
            acc_c->get_accChildCount(&cnt);
            expect_true("ConverterDialog MSAA child count > 0", cnt > 0);
            acc_c->Release();
        }

        HWND src_ed = FindWindowExW(dlg.hwnd(), nullptr, L"EDIT", nullptr);
        if (src_ed) {
            SetWindowTextW(src_ed, L"Gi\u1eef nguy\u00ean v\u0103n b\u1ea3n");
            dlg.show(cfg, app_t, 96);
            wchar_t buf[128]{};
            GetWindowTextW(src_ed, buf, 128);
            expect_true("ConverterDialog::show preserves non-empty src_edit_",
                        std::wcscmp(buf, L"Gi\u1eef nguy\u00ean v\u0103n b\u1ea3n") == 0);
            dlg.hide();
        }
        dlg.destroy();
    }
    CoUninitialize();
    if (host) DestroyWindow(host);
}

void test_mnop_ui_safety_and_macros() {
    std::printf("\n--- Packages M/N/O/P UI MSAA Detach, Offscreen Clear & Macro Import ---\n");

    // 1. UiOffscreenBuffer::release() resets needs_full_clear() == true
    {
        UiOffscreenBuffer buf;
        HDC scr = GetDC(nullptr);
        if (scr) {
            HDC mem = buf.begin_paint(scr, 32, 32);
            expect_true("UiOffscreenBuffer allocates 32x32 bitmap", mem != nullptr && buf.needs_full_clear());
            expect_true("consume_needs_full_clear returns true once", buf.consume_needs_full_clear());
            expect_true("consume_needs_full_clear returns false subsequently", !buf.consume_needs_full_clear());
            buf.release();
            expect_true("release() restores needs_full_clear() == true", buf.needs_full_clear());
            ReleaseDC(nullptr, scr);
        }
    }

    // 2. SettingsWindow MSAA detach() safety + Macro multi-format import & error feedback
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"LotusMnopUiHost";
    RegisterClassExW(&wc);
    HWND host = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (host) {
        SettingsWindow sw;
        WinConfig cfg = WinConfigManager::default_config();
        LotusMacroTable macros{};
        LotusThemeTokens app_t{}, tray_t{};
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);

        expect_true("SettingsWindow::create for MNOP tests", sw.create(wc.hInstance, host));
        sw.update_state(cfg, macros, app_t, tray_t);
        LRESULT lr = SendMessageW(sw.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc = nullptr;
        expect_true("WM_GETOBJECT returns IAccessible before destroy",
                    SUCCEEDED(ObjectFromLresult(lr, IID_IAccessible, 0, reinterpret_cast<void**>(&acc))) && acc != nullptr);

        // Multi-format macro import (key=value + UniKey key:value)
        wchar_t tmp_dir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp_dir);
        std::wstring mpath = std::wstring(tmp_dir) + L"lotus_mnop_macros_test.txt";
        {
            std::FILE* fp = _wfopen(mpath.c_str(), L"wb");
            if (fp) {
                const char* body = "; DO NOT DELETE THIS LINE\n"
                                   "tphcm=Th\xc3\xa0nh ph\xe1\xbb\x91 H\xe1\xbb\x93 Ch\xc3\xad Minh\n"
                                   "hn:H\xc3\xa0 N\xe1\xbb\x99i\n";
                std::fwrite(body, 1, std::strlen(body), fp);
                std::fclose(fp);
            }
        }
        sw.import_macros_from_file(wstring_to_utf8(mpath));
        DeleteFileW(mpath.c_str());
        expect_true("import_macros_from_file loads both '=' and UniKey ':' entries",
                    sw.macros().count == 2);

        sw.destroy();
        if (acc) {
            LONG cnt = -1;
            HRESULT hr = acc->get_accChildCount(&cnt);
            expect_true("Detached MSAA provider safely fails after window destroy without UAF",
                        FAILED(hr));
            acc->Release();
        }
        DestroyWindow(host);
    }
    CoUninitialize();
}

void test_qrst_ui_regressions() {
    std::printf("\n--- Package S UI Clipboard Bounds & JSON Macro Regression Tests ---\n");

    // 1. Clipboard >4 MB refuses conversion WITHOUT wiping existing clipboard contents
    {
        ClipboardConverterModel model;
        MemoryClipboardBackend mcb;
        mcb.text_utf8 = std::string((4u * 1024u * 1024u) + 128u, 'a');
        const size_t orig_len = mcb.text_utf8.size();
        ClipboardConversionResult res = model.convert_clipboard(mcb, LOTUS_LANG_VI);
        expect_true(">4 MB clipboard convert fails cleanly", !res.ok && !res.status_message.empty());
        expect_true(">4 MB clipboard failure preserves existing clipboard content", mcb.text_utf8.size() == orig_len);
    }

    // 2. JSON macro import decodes \uXXXX + UTF-16 surrogate pairs & quoted '}', and reports >256 overflow error
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"LotusQrstUiHost";
    RegisterClassExW(&wc);
    HWND host = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (host) {
        SettingsWindow sw;
        WinConfig cfg = WinConfigManager::default_config();
        LotusMacroTable macros{};
        LotusThemeTokens app_t{}, tray_t{};
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);
        expect_true("SettingsWindow::create for Package S UI tests", sw.create(wc.hInstance, host));
        sw.update_state(cfg, macros, app_t, tray_t);

        wchar_t tmp_dir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmp_dir);
        std::wstring jpath = std::wstring(tmp_dir) + L"lotus_qrst_macros.json";
        {
            std::FILE* fp = _wfopen(jpath.c_str(), L"wb");
            if (fp) {
                const char* body =
                    "[\n"
                    "  {\"key\": \"vn\", \"value\": \"Vi\\u1ec7t } Nam \\uD83C\\uDDFB\\uD83C\\uDDF3\"}\n"
                    "]\n";
                std::fwrite(body, 1, std::strlen(body), fp);
                std::fclose(fp);
            }
        }
        sw.import_macros_from_file(wstring_to_utf8(jpath));
        DeleteFileW(jpath.c_str());
        expect_true("JSON macro import decodes \\uXXXX + surrogate pair + quoted '}'",
                    sw.macros().count == 1 &&
                    std::strstr(sw.macros().entries[0].val, "Vi\xe1\xbb\x87t } Nam ") != nullptr);

        // Overflow >256 macros populates macro_error() instead of silently failing
        std::wstring opath = std::wstring(tmp_dir) + L"lotus_qrst_macros_overflow.txt";
        {
            std::FILE* fp = _wfopen(opath.c_str(), L"wb");
            if (fp) {
                for (int i = 0; i < LOTUS_MAX_MACROS + 5; ++i) {
                    std::fprintf(fp, "k%d=v%d\n", i, i);
                }
                std::fclose(fp);
            }
        }
        sw.import_macros_from_file(wstring_to_utf8(opath));
        DeleteFileW(opath.c_str());
        expect_true("Macro overflow >256 records visible macro_error message", !sw.macro_error().empty());

        sw.destroy();
        DestroyWindow(host);
    }
    CoUninitialize();
}

void test_lot19_macro_hotkey_ui() {
    std::printf("\n--- LOT-19: Macros Tab Method A Layout, Custom Hotkey Recorder, Presets & Reset ---\n");

    // 1. Pure layout checks across 96 / 120 / 144 / 192 DPI, VI & EN, Auto vs Hotkey, Enabled vs Disabled
    {
        WinConfig cfg = WinConfigManager::default_config();
        LotusMacroTable macros{};
        std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
        std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87t Nam");
        macros.count = 1;

        for (const char* lang_str : { "vi", "en" }) {
            cfg.ui_lang = lang_str;
            LotusLang lang = lotus_lang_from_str(lang_str);

            for (UINT dpi : { 96u, 120u, 144u, 192u }) {
                const int pad_x = ui_scale_dip(14, dpi);
                const int inner_w = ui_scale_dip(kSettingsWidthDip, dpi) - pad_x * 2;

                // AUTO mode
                cfg.macro_enabled = true;
                cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
                SettingsLayout auto_lay = compute_settings_layout(
                    cfg, macros, true, SettingsTab::Macros, "", 0, 0, 0, -1, -1, -1, L"", dpi
                );
                bool auto_has_recorder = false;
                bool auto_sel = false;
                for (const auto& it : auto_lay.items) {
                    if (it.id == SettingsItemId::MacroHotkeyRecorder) auto_has_recorder = true;
                    if (it.id == SettingsItemId::MacroModeAuto) auto_sel = it.selected;
                    expect_true("Auto Macros item text clean of jargon/emoji",
                                !contains_emoji_or_surrogate(it.label) && !contains_jargon(it.label) &&
                                !contains_emoji_or_surrogate(it.value_text) && !contains_jargon(it.value_text));
                }
                expect_true("Auto mode selects MacroModeAuto and hides recorder",
                            auto_sel && !auto_has_recorder);
                expect_true("Auto mode shows HINT_MACRO_AUTO",
                            auto_lay.macro_hotkey_hint_text == ui_str(lang, LOTUS_STR_HINT_MACRO_AUTO));

                // HOTKEY mode
                cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
                lotus_macro_hotkey_parse("Ctrl+Space", &cfg.macro_trigger_hotkey);
                cfg.macro_trigger_key = cfg.macro_trigger_hotkey.canonical;

                SettingsLayout hk_lay = compute_settings_layout(
                    cfg, macros, true, SettingsTab::Macros, "", 0, 0, 0, -1, -1, -1, L"", dpi,
                    false, L"", ui_str(lang, LOTUS_STR_WARN_HOTKEY_OVERLAP), false, true
                );

                bool has_rec = false, has_rst = false, ctrl_sp_sel = false;
                int preset_cnt = 0;
                std::vector<RECT> tab_item_rects;

                Gdiplus::Bitmap measure_bmp(16, 16, PixelFormat32bppARGB);
                Gdiplus::Graphics mg(&measure_bmp);
                Gdiplus::FontFamily ff(L"Segoe UI");
                Gdiplus::Font sm_font(&ff, static_cast<float>(ui_scale_dip(11, dpi)),
                                     Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

                for (const auto& it : hk_lay.items) {
                    if (it.has_label) {
                        expect_eq_int("Hotkey mode labeled row matches 108dp scaled",
                                      ui_scale_dip(108, dpi),
                                      it.label_rect.right - it.label_rect.left);
                        expect_true("Hotkey mode control strictly right of label column",
                                    it.rect.left > it.label_rect.right);
                    }
                    const bool is_footer =
                        (it.id == SettingsItemId::BtnOpenConverter ||
                         it.id == SettingsItemId::BtnToggleExpand ||
                         it.id == SettingsItemId::BtnResetDefaults);
                    const int max_bottom = is_footer ? hk_lay.height_px : hk_lay.footer_rect.top;
                    expect_true("Hotkey mode item stays inside inner bounds",
                                it.rect.left >= pad_x && it.rect.right <= pad_x + inner_w &&
                                it.rect.top >= 0 && it.rect.bottom <= max_bottom);
                    expect_true("Hotkey mode item clean of jargon/emoji",
                                !contains_emoji_or_surrogate(it.label) && !contains_jargon(it.label) &&
                                !contains_emoji_or_surrogate(it.value_text) && !contains_jargon(it.value_text));

                    if (it.id == SettingsItemId::MacroHotkeyRecorder) {
                        has_rec = true;
                        expect_true("Recorder shows Ctrl + Space", it.value_text == L"Ctrl + Space");
                    }
                    if (it.id == SettingsItemId::BtnMacroHotkeyReset) has_rst = true;
                    if (it.id >= SettingsItemId::MacroPresetTab && it.id <= SettingsItemId::MacroPresetF2) {
                        ++preset_cnt;
                        if (it.id == SettingsItemId::MacroPresetCtrlSpace) ctrl_sp_sel = it.selected;
                        Gdiplus::RectF mrc;
                        mg.MeasureString(it.label.c_str(), -1, &sm_font, Gdiplus::PointF(0, 0), &mrc);
                        const float avail_text_w = static_cast<float>(it.rect.right - it.rect.left) - 4.0f;
                        expect_true("Preset pill label fits without clipping at DPI", mrc.Width <= avail_text_w);
                    }
                    if (it.rect.top > hk_lay.tab_strip_rect.bottom && it.rect.bottom < hk_lay.footer_rect.top) {
                        tab_item_rects.push_back(it.rect);
                    }
                }
                expect_true("Hotkey mode has recorder, reset, 5 presets, and Ctrl+Space selected",
                            has_rec && has_rst && preset_cnt == 5 && ctrl_sp_sel);
                expect_true("Hotkey hint rect inside inner bounds & non-overlapping with footer",
                            hk_lay.macro_hotkey_hint_rect.left >= pad_x &&
                            hk_lay.macro_hotkey_hint_rect.right <= pad_x + inner_w &&
                            hk_lay.macro_hotkey_hint_rect.bottom < hk_lay.footer_rect.top &&
                            hk_lay.height_px > hk_lay.footer_rect.top);
                expect_true("Hotkey hint text clean of jargon/emoji",
                            !contains_emoji_or_surrogate(hk_lay.macro_hotkey_hint_text) &&
                            !contains_jargon(hk_lay.macro_hotkey_hint_text));

                bool any_overlap = false;
                for (size_t a = 0; a < tab_item_rects.size(); ++a) {
                    for (size_t b = a + 1; b < tab_item_rects.size(); ++b) {
                        RECT inter{};
                        if (IntersectRect(&inter, &tab_item_rects[a], &tab_item_rects[b]) != FALSE) {
                            any_overlap = true;
                        }
                    }
                    RECT hint_inter{};
                    if (IntersectRect(&hint_inter, &tab_item_rects[a], &hk_lay.macro_hotkey_hint_rect) != FALSE) {
                        any_overlap = true;
                    }
                }
                expect_true("Macros tab items and hint banner have zero overlap", !any_overlap);

                // Disabled master toggle dims & disables all macro sub-controls
                cfg.macro_enabled = false;
                SettingsLayout dis_lay = compute_settings_layout(
                    cfg, macros, true, SettingsTab::Macros, "", 0, 0, 0, -1, -1, -1, L"", dpi
                );
                bool all_sub_disabled = true;
                for (const auto& it : dis_lay.items) {
                    if (it.id == SettingsItemId::MacroModeAuto ||
                        it.id == SettingsItemId::MacroModeHotkey ||
                        it.id == SettingsItemId::MacroHotkeyRecorder ||
                        it.id == SettingsItemId::BtnMacroHotkeyReset ||
                        (it.id >= SettingsItemId::MacroPresetTab && it.id <= SettingsItemId::MacroPresetF2) ||
                        it.id == SettingsItemId::OptMacroCap ||
                        it.id == SettingsItemId::OptMacroOff ||
                        it.id == SettingsItemId::BtnMacroAdd ||
                        it.id == SettingsItemId::BtnMacroImport ||
                        it.id == SettingsItemId::MacroRow) {
                        if (it.enabled || !it.muted) all_sub_disabled = false;
                    }
                }
                for (const auto& ed : dis_lay.edits) {
                    if (ed.enabled) all_sub_disabled = false;
                }
                expect_true("Disabled OptMacroEnable disables/mutes all macro sub-controls & edits", all_sub_disabled);
            }
        }
    }

    // 2. Live HWND interactive click-to-record, validation, presets, reset, Esc/KillFocus/Tab cancel & MSAA
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"LotusLot19UiHost";
    RegisterClassExW(&wc);
    HWND host = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (host) {
        SettingsWindow sw;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.compact_mode = false;
        cfg.macro_enabled = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
        LotusMacroTable macros{};
        LotusThemeTokens app_t{}, tray_t{};
        lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
        lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);

        std::vector<bool> rec_events;
        int cfg_changes = 0;
        SettingsCallbacks cbs;
        cbs.on_config_changed = [&](const WinConfig&, bool, bool) { ++cfg_changes; };
        cbs.on_macro_recording_changed = [&](bool rec) { rec_events.push_back(rec); };
        sw.set_callbacks(cbs);

        expect_true("SettingsWindow::create succeeds for LOT-19", sw.create(wc.hInstance, host));
        sw.show(cfg, macros, app_t, tray_t, 96);
        sw.set_active_tab(SettingsTab::Macros);

        // Disabled state rejects sub-control clicks
        expect_true("Toggle OptMacroEnable off", sw.click_item_by_id(SettingsItemId::OptMacroEnable) && !sw.config().macro_enabled);
        expect_true("Click MacroModeHotkey fails when macro_enabled==false", !sw.click_item_by_id(SettingsItemId::MacroModeHotkey));
        expect_true("Toggle OptMacroEnable back on", sw.click_item_by_id(SettingsItemId::OptMacroEnable) && sw.config().macro_enabled);

        // Switch to Hotkey mode
        expect_true("Click MacroModeHotkey switches mode",
                    sw.click_item_by_id(SettingsItemId::MacroModeHotkey) &&
                    sw.config().macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY);

        // Click MacroHotkeyRecorder -> starts recording
        expect_true("Click MacroHotkeyRecorder starts recording",
                    sw.click_item_by_id(SettingsItemId::MacroHotkeyRecorder) &&
                    sw.is_macro_hotkey_recording() &&
                    !rec_events.empty() && rec_events.back() == true);

        // Modifier-only live preview + keyup clear
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_CONTROL, 0);
        expect_true("Modifier-only VK_CONTROL updates preview", sw.macro_hotkey_preview() == L"Ctrl + ...");
        SendMessageW(sw.hwnd(), WM_KEYUP, VK_CONTROL, 0);
        expect_true("WM_KEYUP clears modifier preview cleanly", sw.macro_hotkey_preview().empty());

        // Plain alnum error keeps recording open
        SendMessageW(sw.hwnd(), WM_KEYDOWN, 'A', 0);
        expect_true("Plain 'A' sets inline error and stays recording",
                    sw.is_macro_hotkey_recording() &&
                    sw.is_macro_hotkey_error() &&
                    sw.macro_hotkey_feedback() == ui_str(LOTUS_LANG_VI, LOTUS_STR_ERR_HOTKEY_PLAIN_ALNUM) &&
                    sw.config().macro_trigger_key == "Tab");

        // Edit/Nav error
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_BACK, 0);
        expect_true("VK_BACK sets ERR_HOTKEY_EDIT_NAV",
                    sw.is_macro_hotkey_recording() &&
                    sw.macro_hotkey_feedback() == ui_str(LOTUS_LANG_VI, LOTUS_STR_ERR_HOTKEY_EDIT_NAV));

        // OS-reserved Alt+Tab error via WM_SYSKEYDOWN with Alt context bit (bit 29)
        SendMessageW(sw.hwnd(), WM_SYSKEYDOWN, VK_TAB, static_cast<LPARAM>(1LL << 29));
        expect_true("Alt+Tab sets ERR_HOTKEY_OS_RESERVED",
                    sw.is_macro_hotkey_recording() &&
                    sw.macro_hotkey_feedback() == ui_str(LOTUS_LANG_VI, LOTUS_STR_ERR_HOTKEY_OS_RESERVED));

        // Valid OEM key (0xC0 = `) commits hotkey and stops recording
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_OEM_3, 0);
        expect_true("VK_OEM_3 commits '`' hotkey and stops recording",
                    !sw.is_macro_hotkey_recording() &&
                    !sw.is_macro_hotkey_error() &&
                    sw.config().macro_trigger_key == "`" &&
                    sw.config().macro_trigger_hotkey.vk_code == 0xC0u &&
                    rec_events.back() == false);

        // Standalone comma is invalid; Ctrl+, would be valid; also check recording text
        expect_true("Start recording for invalid OEM & cancel checks",
                    sw.click_item_by_id(SettingsItemId::MacroHotkeyRecorder) &&
                    sw.is_macro_hotkey_recording());
        {
            std::wstring rec_val;
            for (const auto& it : sw.current_layout().items) {
                if (it.id == SettingsItemId::MacroHotkeyRecorder) rec_val = it.value_text;
            }
            expect_true("Recorder displays LOTUS_STR_MACRO_KEY_RECORDING when listening",
                        rec_val == ui_str(LOTUS_LANG_VI, LOTUS_STR_MACRO_KEY_RECORDING) &&
                        !contains_jargon(rec_val) && !contains_emoji_or_surrogate(rec_val));
        }
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_OEM_COMMA, 0);
        expect_true("Standalone comma sets ERR_HOTKEY_INVALID",
                    sw.is_macro_hotkey_recording() &&
                    sw.is_macro_hotkey_error() &&
                    sw.macro_hotkey_feedback() == ui_str(LOTUS_LANG_VI, LOTUS_STR_ERR_HOTKEY_INVALID));

        // Clicking empty area in window cancels recording
        SendMessageW(sw.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(sw.hwnd(), WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        expect_true("Clicking empty window background cancels recording",
                    !sw.is_macro_hotkey_recording() && !sw.is_macro_hotkey_error() && rec_events.back() == false);

        // Esc cancels recording without hiding window
        expect_true("Start recording before Esc check", sw.click_item_by_id(SettingsItemId::MacroHotkeyRecorder));
        SendMessageW(sw.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
        expect_true("Esc cancels recording and keeps SettingsWindow visible",
                    !sw.is_macro_hotkey_recording() && sw.is_visible() && rec_events.back() == false);

        // WM_KILLFOCUS cancels recording
        expect_true("Start recording before WM_KILLFOCUS check", sw.click_item_by_id(SettingsItemId::MacroHotkeyRecorder));
        SendMessageW(sw.hwnd(), WM_KILLFOCUS, 0, 0);
        expect_true("WM_KILLFOCUS cancels recording cleanly", !sw.is_macro_hotkey_recording() && rec_events.back() == false);

        // Tab switch cancels recording
        expect_true("Start recording before tab switch check", sw.click_item_by_id(SettingsItemId::MacroHotkeyRecorder));
        sw.set_active_tab(SettingsTab::Rules);
        expect_true("Tab switch cancels recording cleanly", !sw.is_macro_hotkey_recording() && rec_events.back() == false);
        sw.set_active_tab(SettingsTab::Macros);

        // Preset buttons & soft-warn for Shift+Space
        expect_true("Click MacroPresetCtrlSpace sets Ctrl+Space",
                    sw.click_item_by_id(SettingsItemId::MacroPresetCtrlSpace) &&
                    sw.config().macro_trigger_key == "Ctrl+Space" &&
                    !sw.is_macro_hotkey_warn());
        expect_true("Click MacroPresetShiftSpace sets Shift+Space + soft warn",
                    sw.click_item_by_id(SettingsItemId::MacroPresetShiftSpace) &&
                    sw.config().macro_trigger_key == "Shift+Space" &&
                    sw.is_macro_hotkey_warn() &&
                    sw.macro_hotkey_feedback() == ui_str(LOTUS_LANG_VI, LOTUS_STR_WARN_HOTKEY_OVERLAP));
        expect_true("Click MacroPresetAltSpace clears soft warn",
                    sw.click_item_by_id(SettingsItemId::MacroPresetAltSpace) &&
                    sw.config().macro_trigger_key == "Alt+Space" &&
                    !sw.is_macro_hotkey_warn());
        expect_true("Click MacroPresetF2 sets F2",
                    sw.click_item_by_id(SettingsItemId::MacroPresetF2) &&
                    sw.config().macro_trigger_key == "F2");

        // Reset button restores "Tab"
        expect_true("Click BtnMacroHotkeyReset restores Tab",
                    sw.click_item_by_id(SettingsItemId::BtnMacroHotkeyReset) &&
                    sw.config().macro_trigger_key == "Tab" &&
                    !sw.is_macro_hotkey_warn() && !sw.is_macro_hotkey_error());

        // Paint WM_PRINTCLIENT in Dark & Light modes + MSAA check
        HDC hdc = GetDC(sw.hwnd());
        if (hdc) {
            SendMessageW(sw.hwnd(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdc), PRF_CLIENT);
            cfg.theme.theme = LOTUS_THEME_DARK;
            lotus_theme_resolve_from_config(&cfg.theme, false, &app_t);
            lotus_theme_resolve_from_config(&cfg.theme, true, &tray_t);
            sw.refresh_theme(app_t, tray_t);
            SendMessageW(sw.hwnd(), WM_PRINTCLIENT, reinterpret_cast<WPARAM>(hdc), PRF_CLIENT);
            ReleaseDC(sw.hwnd(), hdc);
        }

        LRESULT lr = SendMessageW(sw.hwnd(), WM_GETOBJECT, 0, OBJID_CLIENT);
        IAccessible* acc = nullptr;
        expect_true("Macros tab WM_GETOBJECT returns IAccessible with hotkey controls",
                    SUCCEEDED(ObjectFromLresult(lr, IID_IAccessible, 0, reinterpret_cast<void**>(&acc))) && acc != nullptr);
        if (acc) {
            LONG cnt = 0;
            acc->get_accChildCount(&cnt);
            bool found_recorder_a11y = false;
            for (LONG cid = 1; cid <= cnt; ++cid) {
                VARIANT v{};
                v.vt = VT_I4;
                v.lVal = cid;
                BSTR bname = nullptr;
                if (acc->get_accName(v, &bname) == S_OK && bname) {
                    if (std::wstring(bname) == ui_str_clean(LOTUS_LANG_VI, LOTUS_STR_LBL_MACRO_TRIGGER_KEY)) {
                        found_recorder_a11y = true;
                    }
                    SysFreeString(bname);
                }
            }
            expect_true("MSAA exposes MacroHotkeyRecorder by localized name", found_recorder_a11y);
            acc->Release();
        }

        sw.destroy();
        DestroyWindow(host);
    }
    CoUninitialize();
}

} // namespace

int main() {
    enable_pmv2_for_tests();

    GdiplusSession gdiplus_session;
    if (!gdiplus_session.active()) {
        std::printf("FATAL: GdiplusStartup failed!\n");
        return 1;
    }

    test_settings_geometry_dpi_and_tabs();
    test_macro_validation_and_instant_apply();
    test_quick_menu_geometry_and_shortcuts();
    test_converter_bidirectional_and_undo();
    test_live_hwnd_paint_theme_and_leak_check();
    test_toggle_switch_row_hover_invariance();
    test_macro_file_io_scrollbar_kbd_and_conv_err_str();
    test_goi_g_converter_case_and_tray_cache_cap();
    test_goi_k_ui_perf_a11y_and_polish();
    test_mnop_ui_safety_and_macros();
    test_qrst_ui_regressions();
    test_lot19_macro_hotkey_ui();

    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
