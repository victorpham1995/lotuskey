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
        if (extra == LOTUSKEY_INJECTED_TAG || (flags & LLKHF_INJECTED) != 0u) {
            return res;
        }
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
        const auto& evs = transport.events;
        for (size_t i = 0; i < evs.size(); ++i) {
            const auto& ev = evs[i];
            if (ev.type != INPUT_KEYBOARD) continue;
            bool is_up = (ev.ki.dwFlags & KEYEVENTF_KEYUP) != 0;
            if (is_up) continue;
            if ((ev.ki.dwFlags & KEYEVENTF_UNICODE) != 0) {
                uint32_t cp = ev.ki.wScan;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    for (size_t j = i + 1; j < evs.size(); ++j) {
                        if (evs[j].type == INPUT_KEYBOARD &&
                            (evs[j].ki.dwFlags & KEYEVENTF_UNICODE) != 0 &&
                            (evs[j].ki.dwFlags & KEYEVENTF_KEYUP) == 0) {
                            uint16_t lo = evs[j].ki.wScan;
                            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                                i = j;
                            }
                            break;
                        }
                    }
                }
                if (cp <= 0x7Fu) {
                    screen.push_back(static_cast<char>(cp));
                } else if (cp <= 0x7FFu) {
                    screen.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                    screen.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else if (cp <= 0xFFFFu) {
                    screen.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                    screen.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    screen.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else {
                    screen.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                    screen.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
                    screen.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                    screen.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                }
            } else if (ev.ki.wVk == VK_BACK) {
                pop_last_utf8_codepoint(screen);
            } else if (ev.ki.wVk == VK_SPACE) {
                screen.push_back(' ');
            } else if (ev.ki.wVk == VK_RETURN) {
                screen.push_back('\n');
            }
        }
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

    // Delayed Telex 'd' -> 'đ'
    cfg.input_method = LOTUS_IM_TELEX;
    ed.engine.apply_config(cfg);
    ed.reset_screen();
    ed.type_ascii("duocwjd");
    expect_eq_str("Telex delayed 'duocwjd' -> 'được'", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", ed.screen);

    ed.reset_screen();
    ed.type_ascii("duocdwj");
    expect_eq_str("Telex delayed 'duocdwj' -> 'được'", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c", ed.screen);

    ed.reset_screen();
    ed.type_ascii("Duocwjd");
    expect_eq_str("Telex delayed 'Duocwjd' -> 'Được'", "\xc4\x90\xc6\xb0\xe1\xbb\xa3" "c", ed.screen);

    ed.reset_screen();
    ed.type_ascii("dandy");
    expect_eq_str("English 'dandy' stays 'dandy'", "dandy", ed.screen);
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
    cfg.auto_disable_url_bar = false;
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

class FailingInputTransport final : public IInputTransport {
public:
    bool send_inputs(const std::vector<INPUT>&) override { return false; }
};

void test_fast_typing_fifo_and_electron_safety() {
    std::printf("\n--- Test 8: Fast-Typing FIFO Serialization, Electron Safety & UIPI Fallback ---\n");

    // 1. FIFO Serialization while SendInput is in flight
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        auto send_fast = [&](uint32_t vk, char ch, uint64_t delta_ms = 10) -> KeyProcessResult {
            ed.now_ms += delta_ms;
            KeyProcessResult r = ed.send_key(vk, ch, true);
            ed.send_key(vk, ch, false);
            return r;
        };

        send_fast('T', 't');
        send_fast('I', 'i');
        send_fast('E', 'e');
        KeyProcessResult r_e2 = send_fast('E', 'e');
        expect_true("Second 'e' replaces via SendInput", r_e2.consume && r_e2.action == HookAction::Replaced);
        expect_true("Pending injected count > 0 after 'tiee'", ed.engine.pending_injected_events() > 0);

        ed.now_ms += 10;
        KeyProcessResult r_n = ed.send_key('N', 'n', true);
        expect_true("Fast 'n' while SendInput in-flight is serialized (consume==true)",
                    r_n.consume && r_n.action == HookAction::Replaced);
        expect_eq_str("Serialized 'n' emits unicode 'n'", "n", ed.transport.decode_unicode_utf8());
        ed.send_key('N', 'n', false);

        send_fast('G', 'g');
        send_fast('S', 's');

        KeyProcessResult r_sp = send_fast(VK_SPACE, ' ');
        expect_true("Fast Space while SendInput in-flight is serialized (consume==true)", r_sp.consume);
        expect_eq_str("Fast 'tieengs ' produces 'tiếng ' without dropped/swapped space",
                      "ti\xe1\xba\xbf" "ng ", ed.screen);

        KeyProcessResult r_v = send_fast('V', 'v');
        expect_true("First letter 'v' of next word while in-flight is serialized", r_v.consume);
        expect_eq_str("Screen == 'tiếng v'", "ti\xe1\xba\xbf" "ng v", ed.screen);

        // Drain all injected events as Windows loops them back through WH_KEYBOARD_LL
        size_t drain_n = ed.engine.pending_injected_events();
        for (size_t k = 0; k < drain_n; ++k) {
            ed.send_key('A', 0, true, false, false, false, false, 0, LOTUSKEY_INJECTED_TAG);
        }
        expect_eq_size("Pending injected count == 0 after OS loopback drains",
                       0, ed.engine.pending_injected_events());

        KeyProcessResult r_i = send_fast('I', 'i');
        expect_true("Once drained, 'i' returns to normal Passthrough",
                    !r_i.consume && r_i.action == HookAction::Passthrough);
        expect_eq_str("Screen == 'tiếng vi'", "ti\xe1\xba\xbf" "ng vi", ed.screen);
    }

    // 2. Chat Enter serialization while in flight + watchdog recovery
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("chaof");
        expect_true("Pending injected count > 0 after 'chaof'", ed.engine.pending_injected_events() > 0);
        ed.now_ms += 10;
        KeyProcessResult r_ret = ed.send_key(VK_RETURN, '\r', true);
        expect_true("Fast Enter while SendInput in-flight is serialized behind 'chào'", r_ret.consume);
        bool saw_vk_return = false;
        for (const auto& inp : ed.transport.events) {
            if (inp.type == INPUT_KEYBOARD && inp.ki.wVk == VK_RETURN &&
                (inp.ki.dwFlags & KEYEVENTF_KEYUP) == 0) {
                saw_vk_return = true;
            }
        }
        expect_true("Serialized Enter emitted VK_RETURN via SendInput", saw_vk_return);
        expect_eq_str("Screen == 'chào\\n'", "ch\xc3\xa0" "o\n", ed.screen);

        // After watchdog (>250ms) expires without loopback, normal typing resumes Passthrough
        ed.now_ms += 300;
        KeyProcessResult r_after = ed.send_key('A', 'a', true);
        expect_true("After watchdog timeout, 'a' uses normal Passthrough",
                    !r_after.consume && r_after.action == HookAction::Passthrough);
        expect_eq_str("Typing 'a' after Enter preserves 'chào\\na' (no stale-word deletion)",
                      "ch\xc3\xa0" "o\na", ed.screen);
    }

    // 3. Electron & normal browser webpage safety (no bogus Space + N+1 backspaces)
    {
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        cfg.ime_browser = true;

        auto verify_single_bs_no_space = [&](const char* label, const char* exe, const char* wcls, const char* fcls) {
            SimulatedEditor ed;
            ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x5050));
            ed.fg.current.exe_name = exe;
            ed.fg.current.window_class = wcls;
            ed.fg.current.focus_class = fcls;
            ed.engine.apply_config(cfg);

            ed.type_ascii("vie");
            ed.transport.clear();
            ed.send_key('E', 'e', true);
            expect_eq_size((std::string(label) + " sends 1 VK_BACK (no extra browser backspace)").c_str(),
                           1, ed.transport.backspace_press_count());
            expect_eq_str((std::string(label) + " emits 'ê' with no leading space").c_str(),
                          "\xc3\xaa", ed.transport.decode_unicode_utf8());
        };

        verify_single_bs_no_space("Electron antigravity.exe", "antigravity.exe",
                                  "Chrome_WidgetWin_1", "Chrome_RenderWidgetHostHWND");
        verify_single_bs_no_space("Electron zalo.exe", "zalo.exe",
                                  "Chrome_WidgetWin_1", "");
        verify_single_bs_no_space("Edge webpage msedge.exe", "msedge.exe",
                                  "Chrome_WidgetWin_1", "Chrome_RenderWidgetHostHWND");
    }

    // 4. UIPI / failed SendInput transport never swallows keystrokes
    {
        FailingInputTransport fail_transport;
        StaticForegroundProvider fg;
        fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x6060));
        fg.current.exe_name = "regedit.exe";
        fg.current.window_class = "RegEdit_RegEdit";

        HookEngine eng(&fail_transport, &fg);
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        eng.apply_config(cfg);

        auto send_char = [&](uint32_t vk, char c, uint64_t ts) {
            KeyEvent ev;
            ev.vk_code = vk;
            ev.char_code = static_cast<uint32_t>(c);
            ev.is_key_down = true;
            ev.timestamp_ms = ts;
            return eng.process_key_event(ev);
        };
        send_char('V', 'v', 100);
        send_char('I', 'i', 120);
        send_char('E', 'e', 140);
        KeyProcessResult r_fail = send_char('E', 'e', 160);
        expect_true("Failed SendInput (UIPI) does not swallow keystroke (consume==false)", !r_fail.consume);
        expect_eq_size("Failed SendInput keeps pending_injected_events == 0",
                       0, eng.pending_injected_events());
    }
}

void test_goi_a_b_d_engine_features() {
    std::printf("\n--- Test 9: Quick Telex, URL Bar Auto-Disable, No-Shift-Injection & Non-US Char ---\n");

    // 1. Quick Telex in HookEngine (cc->ch, ggia->gia, qqua->qua, tt->th, ccc->cc)
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.quick_telex = true;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("cco ");
        expect_eq_str("Quick Telex 'cco ' -> 'cho '", "cho ", ed.screen);

        ed.reset_screen();
        ed.type_ascii("ggia ");
        expect_eq_str("Quick Telex 'ggia ' -> 'gia '", "gia ", ed.screen);

        ed.reset_screen();
        ed.type_ascii("qqua ");
        expect_eq_str("Quick Telex 'qqua ' -> 'qua '", "qua ", ed.screen);

        ed.reset_screen();
        ed.type_ascii("ttamj ");
        expect_eq_str("Quick Telex 'ttamj ' -> 'thạm '", "th\xe1\xba\xa1" "m ", ed.screen);

        ed.reset_screen();
        ed.type_ascii("ccc ");
        expect_eq_str("Quick Telex 3rd key 'ccc ' -> 'cc '", "cc ", ed.screen);
    }

    // 2. auto_disable_url_bar=true bypasses URL bars & password fields cleanly
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        cfg.auto_disable_url_bar = true;
        ed.engine.apply_config(cfg);

        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x7100));
        ed.fg.current.exe_name = "chrome.exe";
        ed.fg.current.window_class = "Chrome_WidgetWin_1";
        ed.fg.current.focus_class = "Chrome_OmniboxView";
        ed.type_ascii("vieetj");
        expect_eq_str("auto_disable_url_bar bypasses Chrome_OmniboxView", "vieetj", ed.screen);

        ed.reset_screen();
        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x7101));
        ed.fg.current.exe_name = "notepad.exe";
        ed.fg.current.window_class = "Notepad";
        ed.fg.current.focus_class = "Edit";
        ed.fg.current.is_url_or_password_field = true;
        ed.type_ascii("vieetj");
        expect_eq_str("auto_disable_url_bar bypasses ES_PASSWORD field", "vieetj", ed.screen);

        ed.reset_screen();
        ed.fg.current.is_url_or_password_field = false;
        ed.type_ascii("vieetj");
        expect_eq_str("Normal field resumes 'việt' when flag clears", "vi\xe1\xbb\x87" "t", ed.screen);
    }

    // 3. No synthetic Shift UP/DOWN injected around VK_BACK during Shift-held uppercase
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        bool saw_synthetic_shift = false;
        ed.send_key(VK_LSHIFT, 0, true);
        auto check_shift = [&]() {
            for (const auto& ev : ed.transport.events) {
                if (ev.type == INPUT_KEYBOARD && (ev.ki.dwFlags & KEYEVENTF_UNICODE) == 0 &&
                    (ev.ki.wVk == VK_LSHIFT || ev.ki.wVk == VK_RSHIFT || ev.ki.wVk == VK_SHIFT)) {
                    saw_synthetic_shift = true;
                }
            }
        };
        ed.send_key('V', 'V', true, true); check_shift();
        ed.send_key('I', 'I', true, true); check_shift();
        ed.send_key('E', 'E', true, true); check_shift();
        ed.send_key('E', 'E', true, true); check_shift();
        ed.send_key('T', 'T', true, true); check_shift();
        ed.send_key('J', 'J', true, true); check_shift();
        ed.send_key(VK_LSHIFT, 0, false);

        expect_true("Zero synthetic Shift UP/DOWN around VK_BACK", !saw_synthetic_shift);
        expect_eq_str("Shift-held 'VIEETJ' without synthetic Shift still -> 'VIỆT'", "VI\xe1\xbb\x86" "T", ed.screen);
    }

    // 4. Non-US keyboard layout: explicit char_code overrides VK letter lookup
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        // Simulate AZERTY where physical VK='Q' emits 'a', physical VK='A' emits 'q'
        ed.send_key('Q', 'a', true);
        ed.send_key('Q', 'a', false);
        ed.send_key('S', 's', true);
        ed.send_key('S', 's', false);
        expect_eq_str("Explicit char_code ('Q'->'a') + 's' produces 'á'", "\xc3\xa1", ed.screen);
    }
}

void test_goi_e_hook_edge_cases() {
    std::printf("\n--- Package E: SpecialCase IM Override, Shift+Enter/Tab, Chord Click & QuickTelex Glide ---\n");

    // 1. AppSpecialCase input_method_override round-trip
    {
        WinConfig cfg = WinConfigManager::default_config();
        cfg.special_cases["game.exe"] = AppSpecialCase{ 1, false, true, LOTUS_IM_VNI };
        std::filesystem::path tmp_path = std::filesystem::temp_directory_path() / "lotuskey_test_goi_e";
        std::error_code ec;
        std::filesystem::create_directories(tmp_path, ec);
        std::string tmp_dir = tmp_path.string();
        expect_true("Save AppSpecialCase with im= override", WinConfigManager::save_to_dir(tmp_dir, cfg));
        WinConfig loaded;
        expect_true("Load AppSpecialCase with im= override", WinConfigManager::load_from_dir(tmp_dir, loaded));
        expect_true("game.exe special case loaded", loaded.special_cases.count("game.exe") == 1);
        expect_true("game.exe input_method_override == LOTUS_IM_VNI",
                    loaded.special_cases["game.exe"].input_method_override == LOTUS_IM_VNI);
        std::filesystem::remove_all(tmp_path, ec);
    }

    // 2. Shift+Enter serialization while in-flight
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("chaof");
        expect_true("Pending injected > 0 before Shift+Enter", ed.engine.pending_injected_events() > 0);
        ed.now_ms += 10;
        ed.send_key(VK_LSHIFT, 0, true);
        KeyProcessResult r_sret = ed.send_key(VK_RETURN, 0, true, true);
        ed.send_key(VK_LSHIFT, 0, false);
        expect_true("Shift+Enter while in-flight is serialized (consume==true)", r_sret.consume);
    }

    // 3. Mouse click during Ctrl+Shift chord cancels chord toggle
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.toggle_shortcut = ToggleShortcut::CtrlShift;
        cfg.enabled = true;
        ed.engine.apply_config(cfg);

        ed.send_key(VK_LCONTROL, 0, true);
        ed.send_key(VK_LSHIFT, 0, true, true, true);
        ed.engine.notify_mouse_click();
        ed.send_key(VK_LSHIFT, 0, false, false, true);
        ed.send_key(VK_LCONTROL, 0, false);
        expect_true("Ctrl+Shift+Click does NOT toggle engine OFF", ed.engine.is_enabled());
    }

    // 4. Quick Telex gg+i Backspace leaves clean state (no redundant 'i' stuck)
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.quick_telex = true;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("ggia");
        expect_eq_str("Quick Telex 'ggia' -> 'gia'", "gia", ed.screen);
        ed.send_key(VK_BACK, '\b', true);
        ed.send_key(VK_BACK, '\b', false);
        expect_eq_str("After BS on 'gia' -> 'gi'", "gi", ed.screen);
    }
}

void test_goi_j_hook_fixes() {
    std::printf("\n--- Package J: Navigation Key Serialization, 400ms Injection Expiry & Hybrid VNI Parity ---\n");

    // 1. VK_LEFT / VK_DELETE while injected events are in-flight get serialized
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("chaof");
        expect_true("Pending injected > 0 before VK_LEFT", ed.engine.pending_injected_events() > 0);
        ed.now_ms += 10;
        KeyProcessResult r_left = ed.send_key(VK_LEFT, 0, true);
        expect_true("VK_LEFT while in-flight is serialized (consume==true)", r_left.consume);
    }

    // 2. Hybrid Telex+VNI 'qu7' does NOT turn 'u' into 'ư7'
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX_VNI;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("qu7a");
        expect_eq_str("Hybrid 'qu7a' stays ASCII", "qu7a", ed.screen);
    }

    // 3. Stale pending injected token expires after 400ms
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        ed.type_ascii("chaof");
        expect_true("pending_injected_events() > 0 right after diacritic edit", ed.engine.pending_injected_events() > 0);
        ed.now_ms += 450;
        KeyProcessResult r_after = ed.send_key(VK_LEFT, 0, true);
        expect_true("After 450ms, VK_LEFT is NOT serialized (400ms expiry)", !r_after.consume && ed.engine.pending_injected_events() == 0);
    }
}

class PartialInputTransport final : public IInputTransport {
public:
    size_t max_report = 2;
    size_t sent_calls = 0;
    bool send_inputs(const std::vector<INPUT>& inputs) override {
        ++sent_calls;
        return inputs.size() <= max_report;
    }
    size_t send_inputs_counted(const std::vector<INPUT>& inputs) override {
        ++sent_calls;
        return std::min(inputs.size(), max_report);
    }
};

void test_mnop_engine_fixes() {
    std::printf("\n--- Packages M/N/O/P Windows Engine Hardening & Overrides ---\n");

    // 1. Strict Password lock cannot be bypassed by auto_disable_url_bar=false OR special case force_vi
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        cfg.auto_disable_url_bar = false;
        cfg.special_cases["vault.exe"].enabled_override = 1; // force_vi
        ed.engine.apply_config(cfg);

        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x8801));
        ed.fg.current.exe_name = "vault.exe";
        ed.fg.current.window_class = "VaultWnd";
        ed.fg.current.is_password_field = true;
        ed.fg.current.is_url_or_password_field = true;

        ed.type_ascii("vieetj");
        expect_eq_str("Strict password lock suppresses Telex even with force_vi & auto_disable_url_bar=false",
                      "vieetj", ed.screen);

        ed.reset_screen();
        ed.fg.current.is_password_field = false;
        ed.fg.current.is_url_or_password_field = false;
        ed.type_ascii("vieetj");
        expect_eq_str("Non-password field in same force_vi app resumes Vietnamese",
                      "vi\xe1\xbb\x87" "t", ed.screen);
    }

    // 2. Per-app input_method_override applies immediately on foreground focus change
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.special_cases["vniapp.exe"].input_method_override = LOTUS_IM_VNI;
        ed.engine.apply_config(cfg);

        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x8802));
        ed.fg.current.exe_name = "vniapp.exe";
        ed.fg.current.window_class = "VniWnd";
        ed.type_ascii("vie65t");
        expect_eq_str("input_method_override=VNI works immediately on focus switch",
                      "vi\xe1\xbb\x87" "t", ed.screen);

        ed.reset_screen();
        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x8803));
        ed.fg.current.exe_name = "notepad.exe";
        ed.fg.current.window_class = "Notepad";
        ed.type_ascii("tieengs");
        expect_eq_str("Leaving override app restores global Telex",
                      "ti\xe1\xba\xbf" "ng", ed.screen);
    }

    // 3. Partial SendInput tracking records exact count returned by send_inputs_counted
    {
        PartialInputTransport pt;
        pt.max_report = 2;
        InputSender sender(&pt);
        bool ok = sender.send_text_replacement(3, "ab", SendOptions{});
        expect_true("Partial send returns false", !ok);
        expect_eq_size("Exact partial sent input count preserved (2)", 2, sender.last_sent_input_count());
    }
}

void test_qrst_engine_regressions() {
    std::printf("\n--- Package Q/R Password Quick-Menu, Partial-Send & Browser Class Tests ---\n");

    // 1. Grave Quick Menu shortcut must stay suppressed in password fields
    {
        SimulatedEditor ed;
        int qm_calls = 0;
        HookCallbacks cb;
        cb.on_open_quick_menu = [&]() { ++qm_calls; };
        ed.engine.set_callbacks(cb);

        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.mode_menu_key = "grave";
        ed.engine.apply_config(cfg);

        ed.fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x8901));
        ed.fg.current.exe_name = "keepass.exe";
        ed.fg.current.window_class = "Edit";
        ed.fg.current.is_password_field = true;
        ed.fg.current.is_url_or_password_field = true;

        KeyProcessResult r1 = ed.send_key(VK_OEM_3, '`', true);
        ed.send_key(VK_OEM_3, '`', false);
        expect_true("Password field passes grave through without invoking Quick Menu",
                    !r1.consume && qm_calls == 0);
    }

    // 2. Partial SendInput failure consumes triggering key instead of leaking raw ASCII
    {
        PartialInputTransport pt;
        pt.max_report = 2; // fail part-way through replacement for tieengs ('s' injects backspace + accented char + 'ng')
        StaticForegroundProvider fg;
        fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x8902));
        fg.current.exe_name = "notepad.exe";
        fg.current.window_class = "Notepad";

        HookEngine eng(&pt, &fg);
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        eng.apply_config(cfg);

        const char* seq = "vie";
        for (const char* p = seq; *p; ++p) {
            KeyEvent ev;
            ev.vk_code = static_cast<uint32_t>(*p - 'a' + 'A');
            ev.char_code = static_cast<uint32_t>(*p);
            ev.is_key_down = true;
            ev.timestamp_ms = 1000;
            eng.process_key_event(ev);
        }
        KeyEvent ev_ee;
        ev_ee.vk_code = 'E';
        ev_ee.char_code = 'e';
        ev_ee.is_key_down = true;
        ev_ee.timestamp_ms = 1020;
        KeyProcessResult res = eng.process_key_event(ev_ee);
        expect_true("Partial SendInput replacement failure consumes triggering key instead of passthrough",
                    res.consume);
    }

    // 3. Firefox top-level MozillaWindowClass no longer triggers omnibox URL mitigation; MozillaURLBar does
    expect_true("InputSender::is_browser_window_class('MozillaWindowClass') == false",
                !InputSender::is_browser_window_class("MozillaWindowClass"));
    expect_true("InputSender::is_browser_window_class('MozillaURLBar') == true",
                InputSender::is_browser_window_class("MozillaURLBar"));
}

void test_explore_hook_regressions() {
    std::printf("\n--- Explore P0/P1/P2 HookEngine End-to-End Regressions ---\n");

    // 1. Default Telex + Smart Bilingual + W2U + Brackets
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = true;
        cfg.w2u = true;
        cfg.bracket_transform = true;
        ed.engine.apply_config(cfg);

        const char* telex_cases[][2] = {
            { "swwaggerAPI ", "swaggerAPI " },
            { "twwitter ", "twitter " },
            { "dodo ", "\xc4\x91\xc3\xb4 " },
            { "Dodo ", "\xc4\x90\xc3\xb4 " },
            { "dede ", "\xc4\x91\xc3\xaa " },
            { "dada ", "\xc4\x91\xc3\xa2 " },
            { "dodw ", "\xc4\x91\xc6\xa1 " },
            { "dudw ", "\xc4\x91\xc6\xb0 " },
            { "disd ", "\xc4\x91\xc3\xad " },
            { "desd ", "\xc4\x91\xc3\xa9 " },
            { "doodd ", "d\xc3\xb4" "d " },
            { "deed ", "deed " },
            { "ddns ", "ddns " },
            { "useEffect ", "useEffect " },
            { "useRef ", "useRef " },
            { "nextjs ", "nextjs " },
            { "sword ", "sword " },
            { "foo[i] ", "foo[i] " },
            { "aaa ", "aa " },
            { "ooo ", "oo " },
            { "khoefo ", "kho\xc3\xa8o " },
            { "thuowr ", "thu\xe1\xbb\x9f " },
            { "thuowng ", "th\xc6\xb0\xc6\xa1ng " },
            { "buwongw ", "b\xc6\xb0\xc6\xa1ng " },
            { "dduwocjw ", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c " },
            { "cusuw ", "c\xe1\xbb\xa9u " },
            { "nguyexne ", "nguy\xe1\xbb\x85n " },
            { "ddw ", "\xc4\x91\xc6\xb0 " },
            { "dadf ", "\xc4\x91\xc3\xa0 " },
            { "anhana ", "anhana " },
            { "anha ", "anha " },
            { "canaa ", "cana " },
            { "banana ", "banana " },
            { "canada ", "canada " },
            { "panama ", "panama " },
            { "beene ", "beene " },
            { "queene ", "queene " },
            { "aia ", "aia " },
            { "oee ", "oee " },
        };
        for (const auto& tc : telex_cases) {
            ed.reset_screen();
            ed.type_ascii(tc[0]);
            std::string label = std::string("Hook Telex '") + tc[0] + "'";
            expect_eq_str(label.c_str(), tc[1], ed.screen);
        }
    }

    // 1b. HookEngine Telex with Smart Bilingual OFF (real user config profile)
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.smart_bilingual = false;
        cfg.w2u = false;
        ed.engine.apply_config(cfg);

        const char* sboff_cases[][2] = {
            { "anhana ", "anhana " },
            { "achana ", "achana " },
            { "anha ", "anha " },
            { "anhw ", "anhw " },
            { "canaa ", "cana " },
            { "conoo ", "cono " },
            { "tenee ", "tene " },
            { "banana ", "banana " },
            { "canada ", "canada " },
            { "panama ", "panama " },
            { "protocol ", "protocol " },
            { "developer ", "developer " },
            { "beene ", "beene " },
            { "queene ", "queene " },
            { "aia ", "aia " },
            { "oee ", "oee " },
        };
        for (const auto& tc : sboff_cases) {
            ed.reset_screen();
            ed.type_ascii(tc[0]);
            std::string label = std::string("Hook Telex SB=0 '") + tc[0] + "'";
            expect_eq_str(label.c_str(), tc[1], ed.screen);
        }
    }

    // 2. w2u=false blocks consonant+w -> ư in HookEngine
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.input_method = LOTUS_IM_TELEX;
        cfg.w2u = false;
        ed.engine.apply_config(cfg);
        ed.type_ascii("sw ");
        expect_eq_str("Hook w2u=false 'sw ' -> 'sw '", "sw ", ed.screen);
    }

    // 3. Hybrid Telex+VNI code identifiers & VN words
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.input_method = LOTUS_IM_TELEX_VNI;
        cfg.smart_bilingual = true;
        ed.engine.apply_config(cfg);

        const char* hyb_cases[][2] = {
            { "sha256 ", "sha256 " },
            { "base64 ", "base64 " },
            { "i18n ", "i18n " },
            { "a11y ", "a11y " },
            { "du7o7c5 ", "d\xc6\xb0\xe1\xbb\xa3" "c " },
            { "d9u7o7c5 ", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c " },
        };
        for (const auto& tc : hyb_cases) {
            ed.reset_screen();
            ed.type_ascii(tc[0]);
            std::string label = std::string("Hook Hybrid '") + tc[0] + "'";
            expect_eq_str(label.c_str(), tc[1], ed.screen);
        }
    }
}

void test_macro_trigger_modes() {
    std::printf("\n--- LOT-18: Macro Trigger Modes (AUTO vs HOTKEY, Off-Mode & Recording Pause) ---\n");

    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87" "t Nam");
    std::snprintf(macros.entries[1].key, LOTUS_MACRO_KEY_MAX, "ti\xe1\xba\xbf" "ng");
    std::snprintf(macros.entries[1].val, LOTUS_MACRO_VAL_MAX, "Ti\xe1\xba\xbf" "ng Vi\xe1\xbb\x87" "t");
    std::snprintf(macros.entries[2].key, LOTUS_MACRO_KEY_MAX, "as");
    std::snprintf(macros.entries[2].val, LOTUS_MACRO_VAL_MAX, "as soon as");
    macros.count = 3;

    // 1. AUTO mode unchanged (vn + Space -> Việt Nam , vn + Tab expands)
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        cfg.macro_enabled = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
        cfg.macro_trigger_key = "Tab";
        cfg.macro_in_off_mode = true;
        ed.engine.apply_config(cfg);
        ed.engine.set_macros(macros);

        ed.type_ascii("vn ");
        expect_eq_str("AUTO mode 'vn ' -> 'Việt Nam '", "Vi\xe1\xbb\x87" "t Nam ", ed.screen);

        ed.reset_screen();
        ed.type_ascii("vn");
        KeyProcessResult tab_res = ed.send_key(VK_TAB, 0, true);
        ed.send_key(VK_TAB, 0, false);
        expect_true("AUTO mode 'vn' + Tab expands", tab_res.consume && tab_res.action == HookAction::Replaced);
        expect_eq_str("AUTO mode 'vn' + Tab -> 'Việt Nam'", "Vi\xe1\xbb\x87" "t Nam", ed.screen);

        ed.reset_screen();
        cfg.enabled = false;
        ed.engine.apply_config(cfg);
        ed.type_ascii("vn ");
        expect_eq_str("AUTO off-mode 'vn ' -> 'Việt Nam '", "Vi\xe1\xbb\x87" "t Nam ", ed.screen);
    }

    struct HotkeyCase {
        const char* key_str;
        uint32_t vk;
        bool ctrl;
        bool alt;
        bool shift;
    };
    const HotkeyCase kHotkeys[] = {
        { "Tab",        VK_TAB,   false, false, false },
        { "Ctrl+Space", VK_SPACE, true,  false, false },
        { "Alt+E",      'E',      false, true,  false },
        { "F2",         VK_F2,    false, false, false },
    };

    auto drain_injected = [](SimulatedEditor& ed) {
        size_t n = ed.engine.pending_injected_events();
        for (size_t k = 0; k < n; ++k) {
            ed.send_key('A', 0, true, false, false, false, false, 0, LOTUSKEY_INJECTED_TAG);
        }
    };

    auto trigger_hk = [](SimulatedEditor& ed, const HotkeyCase& hk, bool* out_saw_noname = nullptr) -> KeyProcessResult {
        KeyProcessResult r = ed.send_key(hk.vk, 0, true, hk.shift, hk.ctrl, hk.alt, false);
        if (out_saw_noname) {
            *out_saw_noname = false;
            for (const auto& inp : ed.transport.events) {
                if (inp.type == INPUT_KEYBOARD && inp.ki.wVk == 0xFCu) {
                    *out_saw_noname = true;
                    break;
                }
            }
        }
        ed.send_key(hk.vk, 0, false, hk.shift, hk.ctrl, hk.alt, false);
        return r;
    };

    // 2. HOTKEY mode (ON mode): Space/punct/Enter/non-hotkey do not expand; <hotkey> expands & swallows
    for (const auto& hk : kHotkeys) {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        cfg.macro_enabled = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = hk.key_str;
        cfg.auto_capitalize_macro = true;
        ed.engine.apply_config(cfg);
        ed.engine.set_macros(macros);

        // vn + Space stays "vn "
        ed.type_ascii("vn ");
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'vn ' stays 'vn '").c_str(), "vn ", ed.screen);

        // vn + '.' stays "vn."
        ed.reset_screen();
        ed.type_ascii("vn");
        ed.send_key(VK_OEM_PERIOD, '.', true);
        ed.send_key(VK_OEM_PERIOD, '.', false);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'vn.' stays 'vn.'").c_str(), "vn.", ed.screen);

        // vn + Enter does not expand
        ed.reset_screen();
        ed.type_ascii("vn");
        KeyProcessResult ret_r = ed.send_key(VK_RETURN, 0, true);
        ed.send_key(VK_RETURN, 0, false);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'vn' + Enter passes through").c_str(),
                    !ret_r.consume && ret_r.action == HookAction::Passthrough);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'vn' + Enter does not expand").c_str(),
                      "vn", ed.screen);

        // vn + <hotkey> expands to "Việt Nam" without trailing delimiter
        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("vn");
        bool saw_noname = false;
        KeyProcessResult hk_r = trigger_hk(ed, hk, &saw_noname);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'vn' + hotkey replaces & consumes").c_str(),
                    hk_r.consume && hk_r.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'vn' + hotkey -> 'Việt Nam'").c_str(),
                      "Vi\xe1\xbb\x87" "t Nam", ed.screen);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") resets composing after expand").c_str(),
                    !ed.engine.is_composing());
        if (hk.alt) {
            expect_true("HOTKEY(Alt+E) emits VK_NONAME (0xFC) to suppress Alt menu bar", saw_noname);
        }

        // VN + <hotkey> -> "VIỆT NAM"
        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("VN");
        KeyProcessResult up_r = trigger_hk(ed, hk);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'VN' + hotkey consumes").c_str(),
                    up_r.consume && up_r.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'VN' + hotkey -> 'VIỆT NAM'").c_str(),
                      "VI\xe1\xbb\x86" "T NAM", ed.screen);

        // Composed Vietnamese key ('tieengs' -> 'tiếng') + <hotkey> -> 'Tiếng Việt'
        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("tieengs");
        KeyProcessResult vn_r = trigger_hk(ed, hk);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'tieengs' + hotkey consumes").c_str(),
                    vn_r.consume && vn_r.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'tieengs' + hotkey -> 'Tiếng Việt'").c_str(),
                      "Ti\xe1\xba\xbf" "ng Vi\xe1\xbb\x87" "t", ed.screen);

        // Raw ASCII key matching ('as' -> screen 'á') + <hotkey> -> 'as soon as'
        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("as");
        KeyProcessResult raw_r = trigger_hk(ed, hk);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'as' + hotkey consumes").c_str(),
                    raw_r.consume && raw_r.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'as' + hotkey -> 'as soon as'").c_str(),
                      "as soon as", ed.screen);

        // Non-macro "hello" + <hotkey> passes through untouched
        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("hello");
        bool saw_noname_miss = false;
        KeyProcessResult no_r = trigger_hk(ed, hk, &saw_noname_miss);
        expect_true((std::string("HOTKEY(") + hk.key_str + ") 'hello' + hotkey passes through").c_str(),
                    !no_r.consume && no_r.action == HookAction::Passthrough && !saw_noname_miss);
        expect_eq_str((std::string("HOTKEY(") + hk.key_str + ") 'hello' stays 'hello'").c_str(),
                      "hello", ed.screen);
    }

    // 3. macro_in_off_mode in HOTKEY mode
    for (const auto& hk : kHotkeys) {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = false;
        cfg.smart_bilingual = false;
        cfg.macro_enabled = true;
        cfg.macro_in_off_mode = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = hk.key_str;
        cfg.auto_capitalize_macro = true;
        ed.engine.apply_config(cfg);
        ed.engine.set_macros(macros);

        ed.type_ascii("vn ");
        expect_eq_str((std::string("HOTKEY off-mode(") + hk.key_str + ") 'vn ' stays 'vn '").c_str(),
                      "vn ", ed.screen);

        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("vn");
        bool saw_noname_off = false;
        KeyProcessResult off_r = trigger_hk(ed, hk, &saw_noname_off);
        expect_true((std::string("HOTKEY off-mode(") + hk.key_str + ") 'vn' + hotkey consumes").c_str(),
                    off_r.consume && off_r.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY off-mode(") + hk.key_str + ") 'vn' -> 'Việt Nam'").c_str(),
                      "Vi\xe1\xbb\x87" "t Nam", ed.screen);
        if (hk.alt) {
            expect_true("HOTKEY off-mode(Alt+E) emits VK_NONAME (0xFC)", saw_noname_off);
        }

        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("VN");
        KeyProcessResult off_up = trigger_hk(ed, hk);
        expect_true((std::string("HOTKEY off-mode(") + hk.key_str + ") 'VN' + hotkey consumes").c_str(),
                    off_up.consume && off_up.action == HookAction::Replaced);
        expect_eq_str((std::string("HOTKEY off-mode(") + hk.key_str + ") 'VN' -> 'VIỆT NAM'").c_str(),
                      "VI\xe1\xbb\x86" "T NAM", ed.screen);

        ed.reset_screen();
        drain_injected(ed);
        ed.type_ascii("hello");
        KeyProcessResult off_no = trigger_hk(ed, hk);
        expect_true((std::string("HOTKEY off-mode(") + hk.key_str + ") 'hello' passes through").c_str(),
                    !off_no.consume && off_no.action == HookAction::Passthrough);
        expect_eq_str((std::string("HOTKEY off-mode(") + hk.key_str + ") 'hello' stays 'hello'").c_str(),
                      "hello", ed.screen);
    }

    // 4. set_macro_recording_paused(true) suppresses expansion in both ON and off-mode, then resumes
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.smart_bilingual = false;
        cfg.macro_enabled = true;
        cfg.macro_in_off_mode = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = "Tab";
        ed.engine.apply_config(cfg);
        ed.engine.set_macros(macros);

        expect_true("Default is_macro_recording_paused() == false", !ed.engine.is_macro_recording_paused());
        ed.engine.set_macro_recording_paused(true);
        expect_true("is_macro_recording_paused() == true after pause", ed.engine.is_macro_recording_paused());

        ed.type_ascii("vn");
        KeyProcessResult p_on = ed.send_key(VK_TAB, 0, true);
        ed.send_key(VK_TAB, 0, false);
        expect_true("Paused HOTKEY ON-mode 'vn' + Tab passes through",
                    !p_on.consume && p_on.action == HookAction::Passthrough);
        expect_eq_str("Paused HOTKEY ON-mode screen stays 'vn'", "vn", ed.screen);

        ed.reset_screen();
        cfg.enabled = false;
        ed.engine.apply_config(cfg);
        ed.type_ascii("vn");
        KeyProcessResult p_off = ed.send_key(VK_TAB, 0, true);
        ed.send_key(VK_TAB, 0, false);
        expect_true("Paused HOTKEY off-mode 'vn' + Tab passes through",
                    !p_off.consume && p_off.action == HookAction::Passthrough);
        expect_eq_str("Paused HOTKEY off-mode screen stays 'vn'", "vn", ed.screen);

        ed.engine.set_macro_recording_paused(false);
        expect_true("is_macro_recording_paused() == false after unpause", !ed.engine.is_macro_recording_paused());
        ed.reset_screen();
        cfg.enabled = true;
        ed.engine.apply_config(cfg);
        ed.type_ascii("vn");
        KeyProcessResult res_unpaused = ed.send_key(VK_TAB, 0, true);
        ed.send_key(VK_TAB, 0, false);
        expect_true("Unpaused HOTKEY 'vn' + Tab expands again",
                    res_unpaused.consume && res_unpaused.action == HookAction::Replaced);
        expect_eq_str("Unpaused HOTKEY 'vn' + Tab -> 'Việt Nam'", "Vi\xe1\xbb\x87" "t Nam", ed.screen);
    }

    // 5. Password fields never trigger hotkey macro expansion
    {
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.macro_enabled = true;
        cfg.macro_in_off_mode = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = "Tab";
        ed.engine.apply_config(cfg);
        ed.engine.set_macros(macros);

        ed.fg.current.is_password_field = true;
        ed.fg.current.is_url_or_password_field = true;
        ed.type_ascii("vn");
        KeyProcessResult pwd_r = ed.send_key(VK_TAB, 0, true);
        expect_true("Password field suppresses HOTKEY macro", !pwd_r.consume && pwd_r.action == HookAction::Passthrough);
        expect_eq_str("Password field keeps 'vn'", "vn", ed.screen);
    }
}

void test_hook_stability_and_uia_recovery() {
    std::printf("\n[Test] Safe Mouse/Idle Dead-Hook Detection & UIA URL Cache Recovery\n");

    // 1. Safe Mouse-vs-OS-Input + UIPI + Periodic Idle Refresh watchdog
    {
        HookEngine eng;
        eng.note_hook_event_seen(10000);
        eng.note_mouse_activity(10200);

        // Recent hook activity -> never evicted
        expect_true("Healthy hook activity inside window does not trigger eviction",
                    !eng.is_hook_silently_evicted(11000, 500, false));

        // Recent mouse activity explains silent hook -> never evicted
        eng.note_mouse_activity(13200);
        expect_true("Recent mouse movement explains silent keyboard hook",
                    !eng.is_hook_silently_evicted(13500, 300, false));

        // Elevated Admin foreground window (UIPI) blocks LL hook -> never trigger false eviction
        expect_true("Elevated UIPI foreground suppresses false hook eviction",
                    !eng.is_hook_silently_evicted(20000, 300, true));

        // No OS input recently -> idle computer should not trigger silent eviction
        expect_true("Idle OS input does not trigger silent eviction",
                    !eng.is_hook_silently_evicted(20000, 5000, false));

        // Recent OS input (500ms ago), silent mouse (>2.5s), silent hook (>2.5s), non-elevated -> evicted!
        expect_true("Unexplained recent OS input with silent hook & mouse triggers eviction",
                    eng.is_hook_silently_evicted(20000, 500, false) &&
                    eng.needs_hook_reinstall(20000, 500, false));

        // Periodic idle refresh: only when idle >= 3s and >= 10 minutes elapsed
        expect_true("Periodic refresh does not fire during active typing",
                    !eng.should_periodic_idle_refresh(700000, 500));

        // Hook event seen restores healthy hook state
        eng.note_hook_event_seen(19800);
        expect_true("Hook event seen clears eviction state",
                    !eng.is_hook_silently_evicted(20000, 500, false));
    }

    // 2. Stale UIA URL bar cache never permanently disables Vietnamese inside browser page content
    {
        clear_cached_uia_states();
        SimulatedEditor ed;
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.auto_disable_url_bar = true;
        cfg.smart_bilingual = false;
        ed.engine.apply_config(cfg);

        HWND chrome_hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x5678));
        record_cached_uia_url_bar_state(chrome_hwnd, true);
        ed.fg.current.hwnd = chrome_hwnd;
        ed.fg.current.exe_name = "chrome.exe";
        ed.fg.current.window_class = "Chrome_WidgetWin_1";
        ed.fg.current.focus_class = "Chrome_RenderWidgetHostHWND";
        ed.fg.current.is_password_field = false;
        ed.fg.current.is_url_or_password_field = true; // Simulate stale carried flag
        ed.engine.notify_focus_changed(ed.fg.current);

        ed.type_ascii("vieejt");
        expect_eq_str("Stale URL flag ignored in Chrome_RenderWidgetHostHWND",
                      "vi\xe1\xbb\x87" "t", ed.screen);

        // Mouse click clears stale UIA URL cache and re-enables engine when focus isn't an Omnibox class
        ed.reset_screen();
        record_cached_uia_url_bar_state(chrome_hwnd, true);
        ed.fg.current.focus_class = "Intermediate D3D Window";
        ed.fg.current.is_url_or_password_field = query_cached_uia_url_bar_state(chrome_hwnd);
        ed.engine.notify_focus_changed(ed.fg.current);
        expect_true("Before click, UIA URL cache disables engine", !ed.engine.is_enabled());
        ed.engine.notify_mouse_click();
        expect_true("Mouse click clears UIA URL cache and re-enables engine",
                    !query_cached_uia_url_bar_state(chrome_hwnd) && ed.engine.is_enabled());
        ed.fg.current.is_url_or_password_field = query_cached_uia_url_bar_state(chrome_hwnd);
        ed.type_ascii("vieejt");
        expect_eq_str("Mouse click clears stale UIA URL cache",
                      "vi\xe1\xbb\x87" "t", ed.screen);

        // Password fields remain strictly bypassed unconditionally
        ed.reset_screen();
        ed.fg.current.focus_class = "Chrome_RenderWidgetHostHWND";
        ed.fg.current.is_password_field = true;
        ed.fg.current.is_url_or_password_field = true;
        ed.engine.notify_focus_changed(ed.fg.current);
        ed.type_ascii("vieejt");
        expect_eq_str("Password field still stays raw English", "vieejt", ed.screen);

        clear_cached_uia_states();
    }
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
    test_fast_typing_fifo_and_electron_safety();
    test_goi_a_b_d_engine_features();
    test_goi_e_hook_edge_cases();
    test_goi_j_hook_fixes();
    test_mnop_engine_fixes();
    test_qrst_engine_regressions();
    test_explore_hook_regressions();
    test_macro_trigger_modes();
    test_hook_stability_and_uia_recovery();

    std::printf("\n=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
