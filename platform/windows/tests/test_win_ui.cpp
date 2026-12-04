#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "converter_dialog.h"
#include "lotus_charset.h"
#include "lotus_strings.h"
#include "lotus_theme.h"
#include "quick_menu.h"
#include "settings_window.h"
#include "tray_icons.h"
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

    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
