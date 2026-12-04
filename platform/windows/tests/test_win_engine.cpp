#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "hook_engine.h"
#include "input_sender.h"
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

void expect_eq_size(const char* name, size_t expected, size_t actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s (%zu)\n", name, actual);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected=%zu actual=%zu\n", name, expected, actual);
        ++g_fail;
    }
}

void expect_eq_str(const char* name, const std::string& expected, const std::string& actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s => '%s'\n", name, actual.c_str());
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected='%s' actual='%s'\n",
                    name, expected.c_str(), actual.c_str());
        ++g_fail;
    }
}

void pop_last_utf8_codepoint(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0u) == 0x80u) {
        s.pop_back();
    }
    if (!s.empty()) {
        s.pop_back();
    }
}

class SimulatedEditor {
public:
    RecordingInputTransport transport;
    StaticForegroundProvider fg;
    HookEngine engine;
    std::string screen;
    uint64_t now_ms = 1000;

    SimulatedEditor() : engine(&transport, &fg) {
        fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x1001));
        fg.current.exe_name = "notepad.exe";
        fg.current.window_class = "Notepad";
    }

    void reset_screen() {
        screen.clear();
        transport.clear();
        engine.reset_word_state();
    }

    KeyProcessResult send_key(
        uint32_t vk,
        char ascii = 0,
        bool down = true,
        bool shift = false,
        bool ctrl = false,
        bool alt = false,
        bool win = false,
        uint32_t flags = 0,
        ULONG_PTR extra = 0
    ) {
        transport.clear();
        KeyEvent ev;
        ev.vk_code = vk;
        ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(ascii));
        ev.is_key_down = down;
        ev.is_key_up = !down;
        ev.shift_down = shift;
        ev.ctrl_down = ctrl;
        ev.alt_down = alt;
        ev.win_down = win;
        ev.flags = flags;
        ev.extra_info = extra;
        ev.timestamp_ms = now_ms;
        now_ms += 20;

        KeyProcessResult res = engine.process_key_event(ev);
        if (!transport.events.empty()) {
            apply_recorded_events();
        }
        if (!res.consume && down && !ctrl && !alt && !win) {
            if (vk == VK_BACK) {
                pop_last_utf8_codepoint(screen);
            } else if (ascii >= 32 && ascii < 127) {
                screen.push_back(ascii);
            } else {
                char mapped = HookEngine::vk_to_ascii(vk, shift, false);
                if (mapped != 0) screen.push_back(mapped);
            }
        }
        return res;
    }

    void type_ascii(const std::string& text) {
        for (char c : text) {
            uint32_t vk = 0;
            bool shift = false;
            if (c >= 'a' && c <= 'z') {
                vk = static_cast<uint32_t>(c - 'a' + 'A');
            } else if (c >= 'A' && c <= 'Z') {
                vk = static_cast<uint32_t>(c);
                shift = true;
            } else if (c >= '0' && c <= '9') {
                vk = static_cast<uint32_t>(c);
            } else if (c == ' ') {
                vk = VK_SPACE;
            } else if (c == '[') {
                vk = VK_OEM_4;
            } else if (c == ']') {
                vk = VK_OEM_6;
            } else if (c == '`') {
                vk = VK_OEM_3;
            }
            send_key(vk, c, true, shift);
            send_key(vk, c, false, shift);
        }
    }

private:
    void apply_recorded_events() {
        for (const auto& ev : transport.events) {
            if (ev.type != INPUT_KEYBOARD) continue;
            bool is_up = (ev.ki.dwFlags & KEYEVENTF_KEYUP) != 0;
            if (is_up) continue;
            if ((ev.ki.dwFlags & KEYEVENTF_UNICODE) == 0 && ev.ki.wVk == VK_BACK) {
                pop_last_utf8_codepoint(screen);
            }
        }
        screen += transport.decode_unicode_utf8();
    }
};

void test_telex_and_vni_typing() {
    std::printf("\n--- Test 1: Telex & VNI Typing + Minimal UTF-8 Diff ---\n");

    SimulatedEditor ed;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.smart_bilingual = false;
    ed.engine.apply_config(cfg);

    ed.type_ascii("vieetj");
    expect_eq_str("Telex 'vieetj' -> 'việt'", "vi\xe1\xbb\x87" "t", ed.screen);

    // Check minimal diff directly for "viêt" -> "việt"
    TextDiff d = InputSender::compute_diff("vi\xc3\xaa" "t", "vi\xe1\xbb\x87" "t");
    expect_eq_size("minimal diff common_prefix_bytes('viêt','việt') == 2", 2, d.common_prefix_bytes);
    expect_eq_size("minimal diff backspace_count('viêt','việt') == 2", 2, d.backspace_count);
    expect_eq_str("minimal diff append_utf8 == 'ệt'", "\xe1\xbb\x87" "t", d.append_utf8);

    // VNI typing
    ed.reset_screen();
    cfg.input_method = LOTUS_IM_VNI;
    ed.engine.apply_config(cfg);
    ed.type_ascii("vie65t");
    expect_eq_str("VNI 'vie65t' -> 'việt'", "vi\xe1\xbb\x87" "t", ed.screen);

    // Hybrid Telex+VNI
    ed.reset_screen();
    cfg.input_method = LOTUS_IM_TELEX_VNI;
    ed.engine.apply_config(cfg);
    ed.type_ascii("d9uwowc5");
    expect_eq_str("Hybrid 'd9uwowc5' -> 'được'", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", ed.screen);
}

void test_modifiers_and_injected_bypass() {
    std::printf("\n--- Test 2: Modifier Bypass & Injected Event Tag Ignore ---\n");

    SimulatedEditor ed;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.smart_bilingual = false;
    ed.engine.apply_config(cfg);

    // Type "vi" then Ctrl+C -> must passthrough and reset composing cleanly without touching screen
    ed.type_ascii("vi");
    KeyProcessResult ctrl_c = ed.send_key('C', 'c', true, false, true, false, false);
    expect_true("Ctrl+C passes through", !ctrl_c.consume);
    expect_true("Ctrl+C resets composing buffer", !ed.engine.is_composing());
    expect_eq_str("Ctrl+C preserves screen 'vi'", "vi", ed.screen);

    // Alt+F4 / Alt+key bypass
    ed.type_ascii("ta");
    KeyProcessResult alt_f = ed.send_key('F', 'f', true, false, false, true, false);
    expect_true("Alt+F passes through", !alt_f.consume);
    expect_true("Alt+F resets composing buffer", !ed.engine.is_composing());

    // Win+R bypass
    ed.type_ascii("ab");
    KeyProcessResult win_r = ed.send_key('R', 'r', true, false, false, false, true);
    expect_true("Win+R passes through", !win_r.consume);
    expect_true("Win+R resets composing buffer", !ed.engine.is_composing());

    // LLKHF_INJECTED and LOTUSKEY_INJECTED_TAG must be immediately ignored
    ed.reset_screen();
    KeyProcessResult inj_tag = ed.send_key('W', 'w', true, false, false, false, false, 0, LOTUSKEY_INJECTED_TAG);
    expect_true("LOTUSKEY_INJECTED_TAG key ignored (passthrough)", !inj_tag.consume);
    expect_true("LOTUSKEY_INJECTED_TAG does not mutate composing", !ed.engine.is_composing());

    KeyProcessResult inj_flag = ed.send_key('W', 'w', true, false, false, false, false, LLKHF_INJECTED, 0);
    expect_true("LLKHF_INJECTED key ignored (passthrough)", !inj_flag.consume);
    expect_true("LLKHF_INJECTED does not mutate composing", !ed.engine.is_composing());

    // Ctrl+Shift release toggle shortcut
    ed.reset_screen();
    expect_true("Engine starts enabled", ed.engine.is_enabled());
    ed.send_key(VK_LCONTROL, 0, true);
    ed.send_key(VK_LSHIFT, 0, true);
    ed.send_key(VK_LSHIFT, 0, false);
    ed.send_key(VK_LCONTROL, 0, false);
    expect_true("Ctrl+Shift chord toggles engine OFF", !ed.engine.is_enabled());

    // Alt+Z toggle back ON
    ed.send_key(VK_LMENU, 0, true);
    KeyProcessResult alt_z = ed.send_key('Z', 'z', true);
    ed.send_key(VK_LMENU, 0, false);
    expect_true("Alt+Z consumes Z", alt_z.consume);
    expect_true("Alt+Z toggles engine back ON", ed.engine.is_enabled());
}

void test_utf16_surrogate_and_browser_mitigation() {
    std::printf("\n--- Test 3: UTF-16 Surrogate Pairs & Browser Omnibox Mitigation ---\n");

    RecordingInputTransport rec;
    InputSender sender(&rec);

    // U+1F600 GRINNING FACE ("😀") -> UTF-16 surrogate pair 0xD83D 0xDE00
    const std::string emoji_utf8 = "\xF0\x9F\x98\x80";
    std::vector<uint16_t> units = InputSender::utf8_to_utf16(emoji_utf8);
    expect_eq_size("U+1F600 produces 2 UTF-16 code units", 2, units.size());
    expect_true("High surrogate == 0xD83D", units.size() == 2 && units[0] == 0xD83Du);
    expect_true("Low surrogate == 0xDE00", units.size() == 2 && units[1] == 0xDE00u);

    sender.send_utf8_text(emoji_utf8);
    expect_true("All surrogate INPUT events carry LOTUSKEY_INJECTED_TAG", rec.all_events_tagged());
    expect_eq_str("Roundtrip decode of recorded UTF-16 surrogates", emoji_utf8, rec.decode_unicode_utf8());

    // Browser omnibox mitigation: space + (N + 1) backspaces clears Chrome inline autocomplete selection
    rec.clear();
    SendOptions browser_opts;
    browser_opts.browser_mitigation = true;
    sender.apply_diff("viet", "vi\xe1\xbb\x87" "t", browser_opts);
    // "viet" -> "việt" deletes 2 ("et"), browser mitigation adds 1 unicode space + 3 VK_BACKs
    expect_eq_size("Browser mitigation sends N+1 (3) VK_BACKs", 3, rec.backspace_press_count());
    expect_true("Browser mitigation tags every INPUT event", rec.all_events_tagged());
    expect_eq_str("Browser mitigation emits space + 'ệt'", " \xe1\xbb\x87" "t", rec.decode_unicode_utf8());

    // HookEngine auto-detects Chrome Omnibox foreground
    SimulatedEditor chrome_ed;
    chrome_ed.fg.current.exe_name = "chrome.exe";
    chrome_ed.fg.current.window_class = "Chrome_WidgetWin_1";
    chrome_ed.fg.current.focus_class = "Chrome_OmniboxView";
    WinConfig cfg = WinConfigManager::default_config();
    cfg.smart_bilingual = false;
    cfg.ime_browser = true;
    chrome_ed.engine.apply_config(cfg);

    chrome_ed.type_ascii("vie");
    chrome_ed.transport.clear();
    // Next 'e' replaces 'e' -> 'ê' (1 backspace + 1 browser mitigation backspace = 2 VK_BACKs)
    chrome_ed.send_key('E', 'e', true);
    expect_eq_size("Chrome Omnibox 'vie'+'e' sends 2 VK_BACKs (space+bs)", 2, chrome_ed.transport.backspace_press_count());
}

void test_esc_raw_restore() {
    std::printf("\n--- Test 4: Esc & Shift+Backspace Raw Word Restore ---\n");

    SimulatedEditor ed;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.smart_bilingual = false;
    cfg.restore_key_mode = LOTUS_RESTORE_KEY_ESC;
    ed.engine.apply_config(cfg);

    ed.type_ascii("vieetj");
    expect_eq_str("Before Esc: 'việt'", "vi\xe1\xbb\x87" "t", ed.screen);

    KeyProcessResult esc_res = ed.send_key(VK_ESCAPE, 0x1B, true);
    expect_true("Esc consumed during composing", esc_res.consume);
    expect_true("Esc action is RestoredRaw", esc_res.action == HookAction::RestoredRaw);
    expect_eq_str("After Esc: restored raw 'vieetj'", "vieetj", ed.screen);
    expect_true("Session no longer composing after Esc restore", !ed.engine.is_composing());
}

void test_grave_debounce_and_double_tap() {
    std::printf("\n--- Test 5: Backtick (`) 220ms Quick Menu vs Double-Tap Literal ---\n");

    SimulatedEditor ed;
    int quick_menu_calls = 0;
    int scheduled_timers = 0;
    int cancelled_timers = 0;

    HookCallbacks cbs;
    cbs.on_open_quick_menu = [&]() { ++quick_menu_calls; };
    cbs.on_schedule_grave_timer = [&](uint32_t) { ++scheduled_timers; };
    cbs.on_cancel_grave_timer = [&]() { ++cancelled_timers; };
    ed.engine.set_callbacks(cbs);

    // Case A: Single ` tap + 220ms elapsed -> opens Quick Menu
    ed.now_ms = 5000;
    KeyProcessResult g1 = ed.send_key(VK_OEM_3, '`', true);
    expect_true("First ` is consumed pending 220ms debounce", g1.consume);
    expect_true("Timer scheduled on first `", scheduled_timers == 1);
    expect_true("Quick Menu NOT opened at +100ms", !ed.engine.check_grave_timeout(5100) && quick_menu_calls == 0);
    expect_true("Quick Menu opens at +220ms", ed.engine.check_grave_timeout(5220) && quick_menu_calls == 1);
    expect_eq_str("Screen remains empty when Quick Menu opens", "", ed.screen);

    // Case B: Double-tap `` within 220ms -> cancels Quick Menu and emits literal `
    ed.reset_screen();
    quick_menu_calls = 0;
    ed.now_ms = 6000;
    KeyProcessResult d1 = ed.send_key(VK_OEM_3, '`', true);
    expect_true("Double-tap first ` consumed", d1.consume);
    ed.now_ms = 6100; // 100ms later (< 220ms)
    KeyProcessResult d2 = ed.send_key(VK_OEM_3, '`', true);
    expect_true("Double-tap second ` passes through as literal", !d2.consume);
    expect_true("Timer cancelled on double-tap", cancelled_timers >= 2);
    expect_true("Timeout after double-tap does NOT open Quick Menu", !ed.engine.check_grave_timeout(6500) && quick_menu_calls == 0);
    expect_eq_str("Double-tap `` produces single literal '`'", "`", ed.screen);

    // Case C: ` followed immediately by 'code' -> flushes ` then types 'code' cleanly
    ed.reset_screen();
    quick_menu_calls = 0;
    ed.now_ms = 7000;
    ed.send_key(VK_OEM_3, '`', true);
    ed.now_ms = 7040;
    ed.type_ascii("code");
    expect_true("Quick Menu NOT opened when typing `code", !ed.engine.check_grave_timeout(7300) && quick_menu_calls == 0);
    expect_eq_str("` followed by code produces '`code'", "`code", ed.screen);

    // Bracket transforms, w->ư, Shift+Backspace restore, and uppercase with Shift held
    ed.reset_screen();
    WinConfig br_cfg = WinConfigManager::default_config();
    br_cfg.smart_bilingual = false;
    br_cfg.w2u = true;
    br_cfg.bracket_transform = true;
    br_cfg.restore_key_mode = LOTUS_RESTORE_KEY_SHIFT_BACKSPACE;
    ed.engine.apply_config(br_cfg);

    ed.type_ascii("h[n ");
    expect_eq_str("Bracket transform 'h[n ' -> 'hơn '", "h\xc6\xa1" "n ", ed.screen);

    ed.reset_screen();
    ed.type_ascii("w");
    expect_eq_str("Initial w2u 'w' -> 'ư'", "\xc6\xb0", ed.screen);

    // Shift+Backspace restore
    ed.reset_screen();
    ed.type_ascii("vieetj");
    KeyProcessResult sbs = ed.send_key(VK_BACK, '\b', true, true);
    expect_true("Shift+Backspace restores raw word", sbs.consume && sbs.action == HookAction::RestoredRaw);
    expect_eq_str("Shift+Backspace restores 'vieetj'", "vieetj", ed.screen);

    // Typing uppercase with physical LShift held must temporarily lift & restore LShift tagged
    ed.reset_screen();
    ed.send_key(VK_LSHIFT, 0, true);
    ed.send_key('V', 'V', true, true);
    ed.send_key('I', 'I', true, true);
    ed.send_key('E', 'E', true, true);
    ed.send_key('E', 'E', true, true);
    expect_true("Shift-held replacement tags all Shift UP/DOWN + BS events", ed.transport.all_events_tagged());
    ed.send_key('T', 'T', true, true);
    ed.send_key('J', 'J', true, true);
    ed.send_key(VK_LSHIFT, 0, false);
    expect_eq_str("Shift-held 'VIEETJ' -> 'VIỆT'", "VI\xe1\xbb\x86" "T", ed.screen);
}

void test_excluded_apps_and_focus_reset() {
    std::printf("\n--- Test 6: Excluded App Bypass & Focus/Click Reset ---\n");

    SimulatedEditor ed;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.smart_bilingual = false;
    cfg.excluded_apps = { "alacritty.exe", "cmd.exe" };
    ed.engine.apply_config(cfg);

    // Switch foreground to excluded app (case-insensitive normalization check)
    ForegroundInfo cmd_fg;
    cmd_fg.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x2002));
    cmd_fg.exe_name = "CMD.EXE";
    cmd_fg.window_class = "ConsoleWindowClass";
    ed.fg.current = cmd_fg;

    ed.type_ascii("vieetj");
    expect_eq_str("Excluded app 'CMD.EXE' leaves 'vieetj' raw", "vieetj", ed.screen);
    expect_true("Excluded app does not start composing", !ed.engine.is_composing());

    // Switch back to normal app -> Vietnamese resumes
    ForegroundInfo np_fg;
    np_fg.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x3003));
    np_fg.exe_name = "notepad.exe";
    np_fg.window_class = "Notepad";
    ed.fg.current = np_fg;
    ed.reset_screen();

    ed.type_ascii("vi");
    expect_true("Typing in notepad starts composing", ed.engine.is_composing());
    ed.engine.notify_mouse_click();
    expect_true("Mouse click resets composing state", !ed.engine.is_composing());
}

void test_config_roundtrip_and_macros() {
    std::printf("\n--- Test 7: WinConfig UTF-8 Directory Save/Load Roundtrip + Macros ---\n");

    std::filesystem::path tmp_base = std::filesystem::temp_directory_path() / "lotuskey_win_test_cfg";
    std::error_code ec;
    std::filesystem::remove_all(tmp_base, ec);

    // Include Vietnamese Unicode directory name to verify _wfopen + CreateDirectoryW recursive UTF-8 support
    std::filesystem::path unicode_path = std::filesystem::u8path(
        tmp_base.u8string() + "\\Ng\xC6\xB0\xE1\xBB\x9DiD\xC3\xB9ng\\LotusKey"
    );
    std::string nested_dir = unicode_path.u8string();

    WinConfig cfg = WinConfigManager::default_config();
    cfg.enabled = true;
    cfg.ui_lang = "en";
    cfg.input_method = LOTUS_IM_TELEX_VNI;
    cfg.charset = LOTUS_CHARSET_VNI_WIN_CFG;
    cfg.free_tone_marking = false;
    cfg.modern_orthography = false;
    cfg.smart_bilingual = true;
    cfg.w2u = false;
    cfg.bracket_transform = false;
    cfg.quick_telex = true;
    cfg.macro_enabled = true;
    cfg.macro_in_off_mode = true;
    cfg.toggle_shortcut = ToggleShortcut::AltZ;
    cfg.restore_key_mode = LOTUS_RESTORE_KEY_SHIFT_BACKSPACE;
    cfg.theme.theme = LOTUS_THEME_DARK;
    cfg.theme.accent_source = LOTUS_ACCENT_CUSTOM;
    cfg.theme.accent_custom_rgb = 0x0078D4u;
    cfg.theme.surface_style = LOTUS_SURFACE_SOLID;
    cfg.theme.tint_badge_icon = true;
    cfg.use_ime = true;
    cfg.ime_browser = true;
    cfg.ime_uwp = true;
    cfg.sound_enabled = false;
    cfg.run_as_admin = true;
    cfg.excluded_apps = { "Code.exe", "alacritty.exe" };
    cfg.special_cases["chrome.exe"] = AppSpecialCase{ 1, true, false };

    expect_true("Save config to nested UTF-8 directory", WinConfigManager::save_to_dir(nested_dir, cfg));

    LotusMacroTable macros_out{};
    std::snprintf(macros_out.entries[0].key, LOTUS_MACRO_KEY_MAX, "lk");
    std::snprintf(macros_out.entries[0].val, LOTUS_MACRO_VAL_MAX, "LotusKey Vi\xe1\xbb\x87" "t");
    macros_out.count = 1;
    expect_true("Save macros to nested UTF-8 directory", WinConfigManager::save_macros_to_dir(nested_dir, macros_out));

    WinConfig loaded;
    LotusMacroTable loaded_macros{};
    expect_true("Load config + macros back", WinConfigManager::load_from_dir(nested_dir, loaded, &loaded_macros));

    expect_eq_str("Roundtrip ui_lang", "en", loaded.ui_lang);
    expect_true("Roundtrip input_method == LOTUS_IM_TELEX_VNI", loaded.input_method == LOTUS_IM_TELEX_VNI);
    expect_true("Roundtrip charset == LOTUS_CHARSET_VNI_WIN_CFG", loaded.charset == LOTUS_CHARSET_VNI_WIN_CFG);
    expect_true("Roundtrip free_tone_marking == false", !loaded.free_tone_marking);
    expect_true("Roundtrip modern_orthography == false", !loaded.modern_orthography);
    expect_true("Roundtrip w2u == false", !loaded.w2u);
    expect_true("Roundtrip bracket_transform == false", !loaded.bracket_transform);
    expect_true("Roundtrip quick_telex == true", loaded.quick_telex);
    expect_true("Roundtrip macro_in_off_mode == true", loaded.macro_in_off_mode);
    expect_true("Roundtrip toggle_shortcut == AltZ", loaded.toggle_shortcut == ToggleShortcut::AltZ);
    expect_true("Roundtrip restore_key_mode == SHIFT_BACKSPACE", loaded.restore_key_mode == LOTUS_RESTORE_KEY_SHIFT_BACKSPACE);
    expect_true("Roundtrip theme == DARK", loaded.theme.theme == LOTUS_THEME_DARK);
    expect_true("Roundtrip accent_source == CUSTOM", loaded.theme.accent_source == LOTUS_ACCENT_CUSTOM);
    expect_true("Roundtrip accent_custom_rgb == 0x0078D4", loaded.theme.accent_custom_rgb == 0x0078D4u);
    expect_true("Roundtrip surface_style == SOLID", loaded.theme.surface_style == LOTUS_SURFACE_SOLID);
    expect_true("Roundtrip tint_badge_icon == true", loaded.theme.tint_badge_icon);
    expect_true("Roundtrip use_ime/ime_uwp/run_as_admin", loaded.use_ime && loaded.ime_uwp && loaded.run_as_admin);
    expect_true("Roundtrip sound_enabled == false", !loaded.sound_enabled);
    expect_eq_size("Roundtrip excluded_apps size == 2", 2, loaded.excluded_apps.size());
    expect_true("Roundtrip special_cases chrome.exe", loaded.special_cases.count("chrome.exe") == 1 && loaded.special_cases["chrome.exe"].browser_fix);
    expect_eq_size("Roundtrip macro count == 1", 1, loaded_macros.count);
    expect_eq_str("Roundtrip macro key", "lk", loaded_macros.entries[0].key);

    // Macro expansion in HookEngine
    SimulatedEditor macro_ed;
    loaded.enabled = true;
    loaded.charset = LOTUS_CHARSET_UNICODE;
    loaded.smart_bilingual = false;
    macro_ed.engine.apply_config(loaded);
    macro_ed.engine.set_macros(loaded_macros);
    macro_ed.type_ascii("lk ");
    expect_eq_str("Macro 'lk ' expands to 'LotusKey Việt '", "LotusKey Vi\xe1\xbb\x87" "t ", macro_ed.screen);

    // Verify %APPDATA% default dir resolves cleanly
    std::string appdata_dir = WinConfigManager::default_config_dir();
    expect_true("default_config_dir() is non-empty and ends with LotusKey",
                !appdata_dir.empty() && appdata_dir.find("LotusKey") != std::string::npos);

    std::filesystem::remove_all(tmp_base, ec);
}

} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    std::printf("=== LotusKey Windows Core Engine Unit Tests ===\n");

    test_telex_and_vni_typing();
    test_modifiers_and_injected_bypass();
    test_utf16_surrogate_and_browser_mitigation();
    test_esc_raw_restore();
    test_grave_debounce_and_double_tap();
    test_excluded_apps_and_focus_reset();
    test_config_roundtrip_and_macros();

    std::printf("\n=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
