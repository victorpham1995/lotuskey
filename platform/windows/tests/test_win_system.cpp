#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "app_tracker.h"
#include "autostart_win.h"
#include "hook_engine.h"
#include "ime_conflict_win.h"
#include "input_sender.h"
#include "win_config.h"
#include "win_sound.h"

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

void append_utf8_codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

class IntegratedHarness {
public:
    RecordingInputTransport transport;
    StaticForegroundProvider fg;
    HookEngine engine;
    AppTracker tracker;
    WinConfig base_cfg;
    std::string screen;

    IntegratedHarness() : engine(&transport, &fg) {
        base_cfg = WinConfigManager::default_config();
        base_cfg.smart_bilingual = false;
        tracker.apply_config(base_cfg);
        sync_engine();
    }

    void sync_engine() {
        WinConfig eff = tracker.build_effective_config(base_cfg);
        engine.apply_config(eff);
        if (tracker.has_foreground()) {
            engine.notify_focus_changed(tracker.current_state().foreground);
        }
    }

    void switch_app(const std::string& exe, const std::string& wclass = "Edit", const std::string& fclass = "") {
        screen.clear();
        transport.clear();
        fg.current.hwnd = reinterpret_cast<HWND>(
            static_cast<ULONG_PTR>(0x1000u + std::hash<std::string>{}(exe) % 0x7FFFu)
        );
        fg.current.exe_name = exe;
        fg.current.window_class = wclass;
        fg.current.focus_class = fclass;
        tracker.on_foreground_changed(fg.current);
        sync_engine();
    }

    void type_ascii(const std::string& text) {
        for (size_t i = 0; i < text.size(); ++i) {
            transport.clear();
            char c = text[i];
            uint32_t vk = static_cast<uint32_t>(
                (c >= 'a' && c <= 'z') ? (c - 'a' + 'A') : static_cast<unsigned char>(c)
            );
            KeyEvent ev;
            ev.vk_code = vk;
            ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(c));
            ev.is_key_down = true;
            ev.timestamp_ms = 2000 + i * 20;

            KeyProcessResult res = engine.process_key_event(ev);
            if (!res.consume) {
                screen.push_back(c);
            } else {
                uint16_t pending_hi = 0;
                for (const auto& out_ev : transport.events) {
                    if (out_ev.type != INPUT_KEYBOARD) continue;
                    if ((out_ev.ki.dwFlags & KEYEVENTF_KEYUP) != 0) continue;
                    if ((out_ev.ki.dwFlags & KEYEVENTF_UNICODE) != 0) {
                        uint16_t u = out_ev.ki.wScan;
                        if (u >= 0xD800u && u <= 0xDBFFu) {
                            pending_hi = u;
                        } else {
                            uint32_t cp = u;
                            if (pending_hi != 0 && u >= 0xDC00u && u <= 0xDFFFu) {
                                cp = 0x10000u + (((pending_hi - 0xD800u) << 10) | (u - 0xDC00u));
                            }
                            pending_hi = 0;
                            append_utf8_codepoint(screen, cp);
                        }
                    } else if (out_ev.ki.wVk == VK_BACK) {
                        pop_last_utf8_codepoint(screen);
                    }
                }
            }
        }
    }
};

uint16_t read_u16_le(const std::vector<uint8_t>& b, size_t off) {
    return static_cast<uint16_t>(b[off]) | (static_cast<uint16_t>(b[off + 1]) << 8);
}

uint32_t read_u32_le(const std::vector<uint8_t>& b, size_t off) {
    return static_cast<uint32_t>(b[off]) |
           (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) |
           (static_cast<uint32_t>(b[off + 3]) << 24);
}

void test_shell_hook_and_normalization() {
    std::printf("\n--- Test 1: ShellHook Events, Normalization & Window Registration ---\n");

    expect_true("HSHELL_WINDOWACTIVATED is activation event",
                AppTracker::is_window_activation_event(HSHELL_WINDOWACTIVATED));
    expect_true("HSHELL_RUDEAPPACTIVATED (0x8004) is activation event",
                AppTracker::is_window_activation_event(0x8004u));
    expect_true("HSHELL_WINDOWCREATED is not activation event",
                !AppTracker::is_window_activation_event(HSHELL_WINDOWCREATED));
    expect_true("HSHELL_REDRAW is not activation event",
                !AppTracker::is_window_activation_event(HSHELL_REDRAW));

    expect_eq_str("Normalize full Windows path",
                  "code.exe",
                  AppTracker::normalize_exe_name("C:\\Program Files\\Microsoft VS Code\\Code.exe"));
    expect_eq_str("Normalize quoted path with spaces",
                  "alacritty.exe",
                  AppTracker::normalize_exe_name("  \"D:/Tools/ALACRITTY.EXE\"  "));

    // RegisterShellHookWindow live test on a temporary hidden window
    const wchar_t* cls_name = L"LotusKeyShellHookTestWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = cls_name;
    ATOM atom = RegisterClassExW(&wc);
    HWND test_hwnd = CreateWindowExW(
        0, cls_name, L"Test", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr
    );
    expect_true("Created temporary message window for ShellHook", test_hwnd != nullptr);

    if (test_hwnd) {
        AppTracker tracker;
        bool reg_ok = tracker.register_shell_hook(test_hwnd);
        expect_true("RegisterShellHookWindow succeeds", reg_ok);
        expect_true("SHELLHOOK message ID registered", tracker.shell_hook_message() != 0);
        expect_true("is_shell_hook_registered() is true", tracker.is_shell_hook_registered());
        tracker.unregister_shell_hook();
        expect_true("unregister_shell_hook() clears registration", !tracker.is_shell_hook_registered());
        DestroyWindow(test_hwnd);
    }
    if (atom != 0) {
        UnregisterClassW(cls_name, wc.hInstance);
    }
}

void test_per_app_memory_and_lru() {
    std::printf("\n--- Test 2: Smart Per-App State & Bounded LRU Eviction ---\n");

    IntegratedHarness h;
    h.switch_app("winword.exe", "OpusApp");
    expect_true("winword.exe defaults to VI enabled", h.tracker.current_state().enabled);
    h.type_ascii("vieetj");
    expect_eq_str("winword.exe types Vietnamese 'việt'", "vi\xe1\xbb\x87" "t", h.screen);

    // Switch to notepad.exe and toggle OFF
    h.switch_app("notepad.exe", "Notepad");
    expect_true("notepad.exe starts ON by default", h.tracker.current_state().enabled);
    h.tracker.apply_manual_toggle("notepad.exe", false);
    h.sync_engine();
    h.screen.clear();
    h.type_ascii("vieetj");
    expect_eq_str("notepad.exe toggled OFF types raw 'vieetj'", "vieetj", h.screen);

    // Switch back to winword.exe -> must restore ON!
    h.switch_app("winword.exe", "OpusApp");
    expect_true("Returning to winword.exe restores VI ON", h.tracker.current_state().enabled);
    expect_true("winword.exe restored from memory", h.tracker.current_state().from_memory);
    h.type_ascii("tieengs");
    expect_eq_str("winword.exe resumes Vietnamese 'tiếng'", "ti\xe1\xba\xbfng", h.screen);

    // Switch back to notepad.exe -> must restore OFF!
    h.switch_app("NOTEPAD.EXE", "Notepad");
    expect_true("Returning to NOTEPAD.EXE restores OFF", !h.tracker.current_state().enabled);
    h.type_ascii("vieetj");
    expect_eq_str("NOTEPAD.EXE still types raw 'vieetj'", "vieetj", h.screen);

    // Test bounded LRU eviction with capacity = 3
    AppTracker small_lru(3);
    small_lru.set_default_enabled(true);
    small_lru.set_per_app_remember(true);
    small_lru.on_foreground_changed("app1.exe");
    small_lru.apply_manual_toggle("app1.exe", false);
    small_lru.on_foreground_changed("app2.exe");
    small_lru.on_foreground_changed("app3.exe");
    small_lru.on_foreground_changed("app4.exe"); // evicts app1.exe
    expect_eq_size("LRU memory bounded to max 3 entries", 3, small_lru.memory_size());
    bool dummy = false;
    expect_true("Least-recently-used app1.exe evicted", !small_lru.try_get_remembered_state("app1.exe", dummy));
    small_lru.on_foreground_changed("app1.exe");
    expect_true("Evicted app1.exe reverts to global default (true)", small_lru.current_state().enabled);

    // Test per_app_remember == false
    AppTracker global_only;
    global_only.set_per_app_remember(false);
    global_only.on_foreground_changed("a.exe");
    global_only.apply_manual_toggle("a.exe", false);
    global_only.on_foreground_changed("b.exe");
    expect_true("With per_app_remember=false, toggle propagates to b.exe", !global_only.current_state().enabled);
}

void test_excluded_apps_and_restore() {
    std::printf("\n--- Test 3: Excluded Apps Auto-Disable & Restore ---\n");

    IntegratedHarness h;
    h.base_cfg.excluded_apps = { "alacritty.exe", "cmd.exe", "pwsh" };
    h.tracker.apply_config(h.base_cfg);

    h.switch_app("notepad.exe", "Notepad");
    h.tracker.apply_manual_toggle("notepad.exe", true);
    h.switch_app("code.exe", "Chrome_WidgetWin_1");
    h.tracker.apply_manual_toggle("code.exe", false);

    // Switch to excluded CMD.EXE -> disabled
    h.switch_app("CMD.EXE", "ConsoleWindowClass");
    expect_true("CMD.EXE marked excluded", h.tracker.current_state().excluded);
    expect_true("CMD.EXE effective enabled == false", !h.tracker.current_state().enabled);
    h.type_ascii("vieetj");
    expect_eq_str("CMD.EXE leaves 'vieetj' raw", "vieetj", h.screen);

    // Manual toggle cannot force-enable excluded app
    expect_true("Manual toggle on excluded cmd.exe remains false",
                !h.tracker.apply_manual_toggle("cmd.exe", true));

    // Stem match ("pwsh" matches "pwsh.exe")
    h.switch_app("C:\\Program Files\\PowerShell\\7\\pwsh.exe", "ConsoleWindowClass");
    expect_true("pwsh.exe matched excluded stem 'pwsh'", h.tracker.current_state().excluded);
    expect_true("pwsh.exe disabled", !h.tracker.current_state().enabled);

    // Return to notepad.exe -> restores ON
    h.switch_app("notepad.exe", "Notepad");
    expect_true("Returning from excluded app to notepad restores ON",
                !h.tracker.current_state().excluded && h.tracker.current_state().enabled);
    h.type_ascii("vieetj");
    expect_eq_str("notepad.exe types 'việt' after exclusion", "vi\xe1\xbb\x87" "t", h.screen);

    // Return to code.exe -> still remembers OFF
    h.switch_app("code.exe", "Chrome_WidgetWin_1");
    expect_true("Returning from excluded app to code.exe still remembers OFF",
                !h.tracker.current_state().excluded && !h.tracker.current_state().enabled);
}

void test_special_cases_and_uwp_browser() {
    std::printf("\n--- Test 4: Special Cases Parser/Serializer, Input Method Overrides & UWP ---\n");

    const std::string spec1 = "discord.exe:no_telex,slack.exe:force_vi,cmd.exe:off";
    auto parsed1 = AppTracker::parse_special_cases(spec1);
    expect_eq_size("Parsed 3 comma-separated exe:flag rules", 3, parsed1.size());
    expect_true("discord.exe:no_telex -> force_off", parsed1["discord.exe"].force_off);
    expect_true("slack.exe:force_vi -> force_vi", parsed1["slack.exe"].force_vi);
    expect_true("cmd.exe:off -> force_off", parsed1["cmd.exe"].force_off);

    const std::string spec2 =
        "notepad.exe=vni;chrome.exe:enabled=-1,browser_fix=1,force_direct=0;wt.exe:telex_vni+uwp_mode";
    auto parsed2 = AppTracker::parse_special_cases(spec2);
    expect_eq_size("Parsed 3 mixed format special rules", 3, parsed2.size());
    expect_true("notepad.exe=vni -> input_method_override == VNI",
                parsed2["notepad.exe"].input_method_override == LOTUS_IM_VNI);
    expect_true("chrome.exe -> browser_mitigation == true", parsed2["chrome.exe"].browser_mitigation);
    expect_true("chrome.exe -> !force_off && !force_vi",
                !parsed2["chrome.exe"].force_off && !parsed2["chrome.exe"].force_vi);
    expect_true("wt.exe -> input_method_override == TELEX_VNI && uwp_mode",
                parsed2["wt.exe"].input_method_override == LOTUS_IM_TELEX_VNI &&
                parsed2["wt.exe"].uwp_mode);

    // Serializer roundtrip check
    std::string serialized = AppTracker::serialize_special_cases(parsed2);
    auto reparsed = AppTracker::parse_special_cases(serialized);
    expect_true("Special rules serialize/parse roundtrip preserves notepad.exe",
                reparsed["notepad.exe"] == parsed2["notepad.exe"]);
    expect_true("Special rules serialize/parse roundtrip preserves chrome.exe",
                reparsed["chrome.exe"] == parsed2["chrome.exe"]);
    expect_true("Special rules serialize/parse roundtrip preserves wt.exe",
                reparsed["wt.exe"] == parsed2["wt.exe"]);

    // Integrated typing test with special rules
    IntegratedHarness h;
    h.base_cfg.enabled = false; // global OFF
    h.base_cfg.input_method = LOTUS_IM_TELEX;
    h.base_cfg.excluded_apps = { "slack.exe", "discord.exe" };
    h.tracker.apply_config(h.base_cfg);
    h.tracker.set_special_cases_string("discord.exe:no_telex,slack.exe:force_vi,notepad.exe=vni");

    // slack.exe: force_vi overrides global OFF & excluded list!
    h.switch_app("slack.exe", "Chrome_WidgetWin_1");
    expect_true("slack.exe force_vi overrides global OFF/excluded",
                h.tracker.current_state().enabled && !h.tracker.current_state().excluded);
    h.type_ascii("vieetj");
    expect_eq_str("slack.exe types Telex 'việt'", "vi\xe1\xbb\x87" "t", h.screen);

    // discord.exe: no_telex keeps it disabled
    h.switch_app("discord.exe", "Chrome_WidgetWin_1");
    expect_true("discord.exe no_telex disables VI", !h.tracker.current_state().enabled);
    h.type_ascii("vieetj");
    expect_eq_str("discord.exe leaves 'vieetj' raw", "vieetj", h.screen);

    // notepad.exe=vni inherits global enabled state while overriding input method to VNI
    h.base_cfg.enabled = true;
    h.tracker.apply_config(h.base_cfg);
    h.tracker.set_special_cases_string("notepad.exe=vni,discord.exe:no_telex");
    h.switch_app("notepad.exe", "Notepad");
    expect_true("notepad.exe inherits ON with VNI override",
                h.tracker.current_state().enabled &&
                h.tracker.current_state().input_method == LOTUS_IM_VNI);
    h.type_ascii("vie65t");
    expect_eq_str("notepad.exe VNI override turns 'vie65t' into 'việt'", "vi\xe1\xbb\x87" "t", h.screen);

    // Roundtrip AppRule -> WinConfig::special_cases -> AppTracker
    WinConfig roundtrip_cfg = WinConfigManager::default_config();
    roundtrip_cfg.special_cases = AppTracker::to_win_config_special_cases(parsed2);
    AppTracker rt_tracker;
    rt_tracker.apply_config(roundtrip_cfg);
    expect_true("to_win_config_special_cases preserves chrome.exe browser_mitigation",
                rt_tracker.special_rules().at("chrome.exe").browser_mitigation);
    expect_true("to_win_config_special_cases preserves wt.exe uwp_mode",
                rt_tracker.special_rules().at("wt.exe").uwp_mode);

    // Switch to wordpad.exe -> reverts to global Telex
    h.switch_app("wordpad.exe", "WordPadClass");
    expect_true("wordpad.exe uses global Telex", h.tracker.current_state().input_method == LOTUS_IM_TELEX);
    h.type_ascii("vieetj");
    expect_eq_str("wordpad.exe types Telex 'việt'", "vi\xe1\xbb\x87" "t", h.screen);

    // Browser & UWP detection
    h.base_cfg.ime_browser = true;
    h.base_cfg.ime_uwp = true;
    h.tracker.apply_config(h.base_cfg);
    h.switch_app("msedge.exe", "Chrome_WidgetWin_1", "Chrome_OmniboxView");
    expect_true("msedge.exe detects browser_mitigation", h.tracker.current_state().browser_mitigation);

    h.switch_app("windowsterminal.exe", "ApplicationFrameWindow", "Windows.UI.Core.CoreWindow");
    expect_true("UWP window detects uwp_mode", h.tracker.current_state().uwp_mode);
}

void test_autostart_and_admin() {
    std::printf("\n--- Test 5: AutostartWin Registry Run, SCHTASKS & Admin Check ---\n");

    expect_eq_str(
        "build_run_command quotes path and appends --minimized",
        "\"C:\\Program Files\\LotusKey\\LotusKey.exe\" --minimized",
        AutostartWin::build_run_command("C:\\Program Files\\LotusKey\\LotusKey.exe", true)
    );
    expect_eq_str(
        "build_schtasks_create_args matches elevated ONLOGON spec",
        "/Create /TN \"LotusKey_Autostart\" /TR \"\\\"C:\\LotusKey\\LotusKey.exe\\\" --minimized\" /SC ONLOGON /RL HIGHEST /F",
        AutostartWin::build_schtasks_create_args("C:\\LotusKey\\LotusKey.exe", "LotusKey_Autostart", true)
    );
    expect_eq_str(
        "build_schtasks_delete_args matches spec",
        "/Delete /TN \"LotusKey_Autostart\" /F",
        AutostartWin::build_schtasks_delete_args("LotusKey_Autostart")
    );

    // Verify is_running_as_admin() executes cleanly without error
    bool admin = AutostartWin::is_running_as_admin();
    std::printf("  [INFO] Current test process elevated: %s\n", admin ? "true" : "false");
    expect_true("current_exe_path() is non-empty", !AutostartWin::current_exe_path().empty());

    // Isolated HKCU test subkey + RecordingCommandRunner for SCHTASKS
    const DWORD pid = GetCurrentProcessId();
    AutostartOptions opts;
    opts.exe_path = "C:\\Test\\LotusKey.exe";
    opts.reg_subkey = "Software\\LotusKey_TestRun_" + std::to_string(pid);
    opts.reg_value_name = "LotusKeyTest";
    opts.task_name = "LotusKey_TestTask_" + std::to_string(pid);
    opts.minimized = true;

    // Ensure clean start
    AutostartWin::delete_hkcu_test_key(opts.reg_subkey);

    RecordingCommandRunner runner;
    AutostartWin autostart(&runner);

    // 1. Standard mode ON -> writes HKCU Run & removes any leftover task
    AutostartResult r_std = autostart.sync(true, false, opts);
    std::string reg_cmd;
    expect_true("Standard autostart sync succeeds", r_std.ok && r_std.registry_active && !r_std.task_scheduler_active);
    expect_true("HKCU test Run value is present", AutostartWin::is_registry_run_enabled(opts, &reg_cmd));
    expect_eq_str("HKCU test Run value command", "\"C:\\Test\\LotusKey.exe\" --minimized", reg_cmd);
    expect_eq_size("Standard mode issued 1 schtasks delete cleanup", 1, runner.calls.size());
    expect_eq_str("Standard mode issued /Delete",
                  AutostartWin::build_schtasks_delete_args(opts.task_name),
                  runner.calls[0].args);

    // 2. Admin mode ON -> removes HKCU Run & creates HIGHEST task
    runner.clear();
    AutostartResult r_adm = autostart.sync(true, true, opts);
    expect_true("Admin autostart sync succeeds", r_adm.ok && !r_adm.registry_active && r_adm.task_scheduler_active);
    expect_true("HKCU test Run removed when switching to admin mode",
                !AutostartWin::is_registry_run_enabled(opts));
    expect_eq_size("Admin mode issued 1 schtasks create", 1, runner.calls.size());
    expect_eq_str("Admin mode issued /Create /RL HIGHEST",
                  AutostartWin::build_schtasks_create_args(opts.exe_path, opts.task_name, true),
                  runner.calls[0].args);

    // 3. Autostart OFF -> removes HKCU Run & deletes task
    runner.clear();
    AutostartResult r_off = autostart.sync(false, true, opts);
    expect_true("Disable autostart sync succeeds", r_off.ok && !r_off.registry_active && !r_off.task_scheduler_active);
    expect_true("HKCU test Run remains absent", !AutostartWin::is_registry_run_enabled(opts));
    expect_eq_size("Disable mode issued 1 schtasks delete", 1, runner.calls.size());
    expect_eq_str("Disable mode issued /Delete",
                  AutostartWin::build_schtasks_delete_args(opts.task_name),
                  runner.calls[0].args);

    // Clean up temporary HKCU test key completely
    expect_true("Cleanup temporary HKCU test key succeeds", AutostartWin::delete_hkcu_test_key(opts.reg_subkey));
    expect_true("Temporary HKCU test key is gone after cleanup", !AutostartWin::is_registry_run_enabled(opts));
}

void test_sound_synthesis_and_guards() {
    std::printf("\n--- Test 6: WinSound Synthesized PCM WAV & Non-Blocking Headless Guards ---\n");

    std::vector<uint8_t> wav_vi = WinSound::build_toggle_wav(true);
    std::vector<uint8_t> wav_en = WinSound::build_toggle_wav(false);

    expect_true("VI WAV buffer > 44 bytes", wav_vi.size() > 44);
    expect_true("EN WAV buffer > 44 bytes", wav_en.size() > 44);
    expect_true("VI and EN chimes have distinct waveform lengths", wav_vi.size() != wav_en.size());

    expect_true("VI WAV starts with RIFF", std::memcmp(wav_vi.data(), "RIFF", 4) == 0);
    expect_true("VI WAV has WAVE header", std::memcmp(wav_vi.data() + 8, "WAVE", 4) == 0);
    expect_true("VI WAV has fmt  chunk", std::memcmp(wav_vi.data() + 12, "fmt ", 4) == 0);
    expect_true("VI WAV format == PCM (1)", read_u16_le(wav_vi, 20) == 1);
    expect_true("VI WAV channels == Mono (1)", read_u16_le(wav_vi, 22) == 1);
    expect_true("VI WAV sample rate == 22050", read_u32_le(wav_vi, 24) == 22050);
    expect_true("VI WAV bits per sample == 16", read_u16_le(wav_vi, 34) == 16);
    expect_true("VI WAV has data chunk", std::memcmp(wav_vi.data() + 36, "data", 4) == 0);

    WinSound snd;
    snd.set_headless(true);
    snd.set_enabled(false);
    snd.play_toggle(true);
    expect_true("Disabled WinSound suppresses playback", snd.played_count() == 0 && snd.suppressed_count() == 1);

    snd.set_enabled(true);
    snd.play_toggle(true);
    expect_true("Headless WinSound records VI toggle without blocking",
                snd.last_played_vietnamese() && snd.suppressed_count() == 2);

    snd.play_toggle(false);
    expect_true("Headless WinSound records EN toggle without blocking",
                !snd.last_played_vietnamese() && snd.suppressed_count() == 3);

    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; ++i) {
        snd.play_toggle((i % 2) == 0);
    }
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0
    ).count();
    expect_true("50 rapid toggles complete non-blocking (< 50ms)", elapsed_ms < 50);

    snd.shutdown();
    expect_true("WinSound shutdown completes cleanly", true);
}

void test_browser_fix_decoupling_transient_and_atomic_config() {
    std::printf("\n--- Test 7: Browser Fix Decoupling, Transient Exe & Atomic Config Save ---\n");

    // 1. Auto-detected Chromium browsers without explicit rule must NOT get browser_fix=true
    IntegratedHarness h;
    h.base_cfg.ime_browser = true;
    h.base_cfg.auto_disable_url_bar = false;
    h.tracker.apply_config(h.base_cfg);
    h.switch_app("msedge.exe", "Chrome_WidgetWin_1", "Chrome_RenderWidgetHostHWND");
    WinConfig eff_edge = h.tracker.build_effective_config(h.base_cfg);
    auto it_edge = eff_edge.special_cases.find("msedge.exe");
    expect_true("Detected msedge.exe with ime_browser=true does NOT enable browser_fix",
                it_edge == eff_edge.special_cases.end() || !it_edge->second.browser_fix);

    // Explicit AppSpecialCase browser_fix=true DOES populate browser_fix=true
    h.base_cfg.special_cases["custom_browser.exe"].browser_fix = true;
    h.tracker.apply_config(h.base_cfg);
    h.switch_app("custom_browser.exe", "Chrome_WidgetWin_1", "Chrome_OmniboxView");
    WinConfig eff_custom = h.tracker.build_effective_config(h.base_cfg);
    auto it_custom = eff_custom.special_cases.find("custom_browser.exe");
    expect_true("Explicit AppSpecialCase browser_fix sets special_cases browser_fix",
                it_custom != eff_custom.special_cases.end() && it_custom->second.browser_fix);

    // 2. Transient system processes never pollute per_app_states
    expect_true("is_transient_system_process('lockapp.exe') is true",
                AppTracker::is_transient_system_process("lockapp.exe"));
    expect_true("is_transient_system_process('searchhost.exe') is true",
                AppTracker::is_transient_system_process("searchhost.exe"));
    expect_true("is_transient_system_process('lotuskey.exe') is true",
                AppTracker::is_transient_system_process("lotuskey.exe"));
    expect_true("is_transient_system_process('notepad.exe') is false",
                !AppTracker::is_transient_system_process("notepad.exe"));

    h.switch_app("LockApp.exe", "Windows.UI.Core.CoreWindow", "");
    const auto states = h.tracker.export_per_app_states();
    expect_true("Transient lockapp.exe excluded from per_app_states",
                states.find("lockapp.exe") == states.end());

    // 3. Atomic config save roundtrip leaves no .tmp file
    wchar_t tmp_root[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp_root);
    char tmp_utf8[MAX_PATH * 4]{};
    WideCharToMultiByte(CP_UTF8, 0, tmp_root, -1, tmp_utf8, sizeof(tmp_utf8), nullptr, nullptr);
    std::string dir(tmp_utf8);
    if (!dir.empty() && dir.back() != '\\') dir.push_back('\\');
    dir += "lotus_atomic_cfg_" + std::to_string(GetTickCount64());
    CreateDirectoryA(dir.c_str(), nullptr);

    WinConfig save_cfg = WinConfigManager::default_config();
    save_cfg.quick_telex = true;
    save_cfg.auto_disable_url_bar = false;
    save_cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
    save_cfg.macro_trigger_key = "Alt + e";
    WinConfigManager::normalize(save_cfg);
    expect_true("Normalized macro_trigger_key is canonical 'Alt+E'",
                save_cfg.macro_trigger_key == "Alt+E" &&
                save_cfg.macro_trigger_hotkey.mods == LOTUS_MOD_ALT &&
                save_cfg.macro_trigger_hotkey.vk_code == 'E');
    expect_true("Atomic WinConfigManager::save_to_dir succeeds",
                WinConfigManager::save_to_dir(dir, save_cfg));

    WinConfig load_cfg{};
    expect_true("Atomic WinConfigManager::load_from_dir succeeds",
                WinConfigManager::load_from_dir(dir, load_cfg));
    expect_true("Loaded quick_telex & auto_disable_url_bar match saved",
                load_cfg.quick_telex && !load_cfg.auto_disable_url_bar);
    expect_true("Loaded macro_trigger_mode=hotkey and key='Alt+E'",
                load_cfg.macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY &&
                load_cfg.macro_trigger_key == "Alt+E" &&
                load_cfg.macro_trigger_hotkey.vk_code == 'E');

    // Invalid key falls back cleanly to Tab
    load_cfg.macro_trigger_key = "Alt+F4";
    WinConfigManager::normalize(load_cfg);
    expect_true("Blocked OS hotkey falls back to 'Tab'",
                load_cfg.macro_trigger_key == "Tab" &&
                load_cfg.macro_trigger_hotkey.vk_code == 0x09u &&
                load_cfg.macro_trigger_hotkey.mods == 0u);

    std::string tmp_probe = dir + "\\lotuskey.conf.tmp";
    expect_true("No leftover lotuskey.conf.tmp after atomic save",
                GetFileAttributesA(tmp_probe.c_str()) == INVALID_FILE_ATTRIBUTES);
    DeleteFileA((dir + "\\lotuskey.conf").c_str());
    RemoveDirectoryA(dir.c_str());
}

void test_qrst_autostart_xml_and_scope() {
    std::printf("\n--- Test 8: User-Scoped Task Name & Build Task XML Security ---\n");

    std::string scoped = AutostartWin::user_scoped_task_name("LotusKey_Autostart");
    expect_true("user_scoped_task_name starts with LotusKey_Autostart_",
                scoped.rfind("LotusKey_Autostart_", 0) == 0 && scoped.size() > 20);
    expect_true("user_scoped_task_name is deterministic",
                scoped == AutostartWin::user_scoped_task_name("LotusKey_Autostart"));

    std::string xml = AutostartWin::build_task_xml(
        "C:\\Program Files\\Lotus & \"Key\"\\<LotusKey>.exe",
        true,
        true,
        "CORP\\user&<1>"
    );
    expect_true("build_task_xml sets DisallowStartIfOnBatteries=false",
                xml.find("<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>") != std::string::npos);
    expect_true("build_task_xml sets StopIfGoingOnBatteries=false",
                xml.find("<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>") != std::string::npos);
    expect_true("build_task_xml sets ExecutionTimeLimit=PT0S",
                xml.find("<ExecutionTimeLimit>PT0S</ExecutionTimeLimit>") != std::string::npos);
    expect_true("build_task_xml sets MultipleInstancesPolicy=IgnoreNew",
                xml.find("<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>") != std::string::npos);
    expect_true("build_task_xml sets HighestAvailable run level for admin",
                xml.find("<RunLevel>HighestAvailable</RunLevel>") != std::string::npos);
    expect_true("build_task_xml XML-escapes command & userId",
                xml.find("&amp;") != std::string::npos &&
                xml.find("&lt;LotusKey&gt;.exe") != std::string::npos &&
                xml.find("CORP\\user&amp;&lt;1&gt;") != std::string::npos);
}

void test_ime_conflict_and_transient_filter() {
    std::printf("\n--- Test 9: Competing IME Detection/Cleanup & Transient Installer Filter ---\n");

    // 1. Transient filter skips .tmp and common installers/setup tools
    expect_true("*.tmp installer filtered as transient",
                AppTracker::is_transient_system_process("garena_deltaforce_v1.0.4.tmp"));
    expect_true("msiexec.exe filtered as transient",
                AppTracker::is_transient_system_process("msiexec.exe"));
    expect_true("vc_redist.x64.exe filtered as transient",
                AppTracker::is_transient_system_process("vc_redist.x64.exe"));
    expect_true("chromesetup.exe filtered as transient",
                AppTracker::is_transient_system_process("chromesetup.exe"));
    expect_true("chrome.exe NOT treated as transient",
                !AppTracker::is_transient_system_process("chrome.exe"));

    // 2. Executable & Startup label matching (never matches LotusKey)
    expect_true("match EVKey64.exe -> EVKey",
                ImeConflictWin::match_competing_ime_exe("EVKey64.exe") == "EVKey");
    expect_true("match full quoted UniKeyNT.exe -> UniKey",
                ImeConflictWin::match_competing_ime_exe("\"C:\\Tools\\UniKeyNT.exe\" -silent") == "UniKey");
    expect_true("match OpenKey64.exe -> OpenKey",
                ImeConflictWin::match_competing_ime_exe("OpenKey64.exe") == "OpenKey");
    expect_true("match GoTiengViet.exe -> GoTiengViet",
                ImeConflictWin::match_competing_ime_exe("GoTiengViet.exe") == "GoTiengViet");
    expect_true("match VietKey -> VietKey",
                ImeConflictWin::match_competing_ime_startup_label("VietKey 2007.lnk") == "VietKey");
    expect_true("LotusKey.exe never flagged",
                ImeConflictWin::match_competing_ime_exe("LotusKey.exe").empty() &&
                ImeConflictWin::match_competing_ime_startup_label("LotusKey.lnk").empty());
    expect_true("notepad.exe never flagged",
                ImeConflictWin::match_competing_ime_exe("notepad.exe").empty());

    // 3. Isolated Startup folder + HKCU Run scan & selective cleanup
    char tmp_base[MAX_PATH]{};
    DWORD n = GetTempPathA(MAX_PATH, tmp_base);
    expect_true("GetTempPathA succeeded", n > 0 && n < MAX_PATH);
    std::string test_startup = WinConfigManager::join_path(
        std::string(tmp_base), "lotuskey_test_conflict_startup"
    );
    RemoveDirectoryA(test_startup.c_str());
    CreateDirectoryA(test_startup.c_str(), nullptr);

    auto write_dummy = [](const std::string& p) {
        FILE* fp = std::fopen(p.c_str(), "wb");
        if (fp) {
            std::fputs("dummy", fp);
            std::fclose(fp);
        }
    };
    const std::string evkey_lnk = WinConfigManager::join_path(test_startup, "EVKey64.lnk");
    const std::string safe_lnk = WinConfigManager::join_path(test_startup, "Notes.lnk");
    write_dummy(evkey_lnk);
    write_dummy(safe_lnk);

    const char* kTestRunSubkey = "Software\\LotusKey_UnitTest_ConflictRun";
    AutostartWin::delete_hkcu_test_key(kTestRunSubkey);
    AutostartOptions uni_opt;
    uni_opt.reg_subkey = kTestRunSubkey;
    uni_opt.reg_value_name = "UniKeyNT";
    expect_true("Seed UniKeyNT in test HKCU key",
                AutostartWin::write_registry_run("\"C:\\UniKey\\UniKeyNT.exe\"", uni_opt));

    AutostartOptions lotus_opt;
    lotus_opt.reg_subkey = kTestRunSubkey;
    lotus_opt.reg_value_name = "LotusKey";
    expect_true("Seed LotusKey in test HKCU key",
                AutostartWin::write_registry_run("\"C:\\LotusKey\\LotusKey.exe\" --minimized", lotus_opt));

    std::vector<CompetingImeStartup> dir_hits = ImeConflictWin::scan_startup_dir(test_startup);
    expect_true("Startup scan finds exactly EVKey64.lnk",
                dir_hits.size() == 1 && dir_hits[0].ime_name == "EVKey" && dir_hits[0].label == "EVKey64.lnk");

    std::vector<CompetingImeStartup> reg_hits = ImeConflictWin::scan_hkcu_run(kTestRunSubkey);
    expect_true("HKCU Run scan finds only UniKeyNT (ignores LotusKey)",
                reg_hits.size() == 1 && reg_hits[0].ime_name == "UniKey" && reg_hits[0].label == "UniKeyNT");

    CompetingImeReport report;
    report.startup_entries = dir_hits;
    report.startup_entries.insert(report.startup_entries.end(), reg_hits.begin(), reg_hits.end());
    expect_true("Report has conflicts", report.has_conflicts());

    std::wstring prompt_vi = ImeConflictWin::format_conflict_prompt_message(report, LOTUS_LANG_VI);
    std::wstring prompt_en = ImeConflictWin::format_conflict_prompt_message(report, LOTUS_LANG_EN);
    expect_true("Conflict prompts formatted for VI and EN",
                prompt_vi.find(L"EVKey") != std::wstring::npos &&
                prompt_vi.find(L"UniKey") != std::wstring::npos &&
                prompt_en.find(L"EVKey") != std::wstring::npos);

    CompetingImeCleanupResult cres = ImeConflictWin::cleanup(report, false, true);
    expect_true("Cleanup removed 1 startup file and 1 registry entry with 0 failures",
                cres.removed_startup_files == 1 &&
                cres.removed_registry_entries == 1 &&
                cres.failed_startup_items == 0);
    expect_true("EVKey64.lnk deleted while Notes.lnk preserved",
                GetFileAttributesA(evkey_lnk.c_str()) == INVALID_FILE_ATTRIBUTES &&
                GetFileAttributesA(safe_lnk.c_str()) != INVALID_FILE_ATTRIBUTES);
    expect_true("UniKeyNT reg value deleted while LotusKey preserved",
                !AutostartWin::is_registry_run_enabled(uni_opt) &&
                AutostartWin::is_registry_run_enabled(lotus_opt));

    std::wstring sum_vi = ImeConflictWin::format_cleanup_summary_message(cres, LOTUS_LANG_VI);
    std::wstring sum_en = ImeConflictWin::format_cleanup_summary_message(cres, LOTUS_LANG_EN);
    expect_true("Cleanup summaries formatted cleanly", !sum_vi.empty() && !sum_en.empty());

    DeleteFileA(safe_lnk.c_str());
    RemoveDirectoryA(test_startup.c_str());
    AutostartWin::delete_hkcu_test_key(kTestRunSubkey);

    // 4. SUPPRESS_IME_CONFLICT_PROMPT config round-trip
    std::string test_cfg_dir = WinConfigManager::join_path(
        std::string(tmp_base), "lotuskey_test_conflict_cfg"
    );
    WinConfig cfg = WinConfigManager::default_config();
    cfg.suppress_ime_conflict_prompt = true;
    expect_true("Save config with suppress_ime_conflict_prompt=true",
                WinConfigManager::save_to_dir(test_cfg_dir, cfg));
    WinConfig loaded = WinConfigManager::default_config();
    expect_true("Load config back", WinConfigManager::load_from_dir(test_cfg_dir, loaded));
    expect_true("suppress_ime_conflict_prompt persisted", loaded.suppress_ime_conflict_prompt);
    DeleteFileA(WinConfigManager::join_path(test_cfg_dir, "lotuskey.conf").c_str());
    RemoveDirectoryA(test_cfg_dir.c_str());
}

} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    std::printf("=== LotusKey Windows System Integration Unit Tests (LOT-7) ===\n");

    test_shell_hook_and_normalization();
    test_per_app_memory_and_lru();
    test_excluded_apps_and_restore();
    test_special_cases_and_uwp_browser();
    test_autostart_and_admin();
    test_sound_synthesis_and_guards();
    test_browser_fix_decoupling_transient_and_atomic_config();
    test_qrst_autostart_xml_and_scope();
    test_ime_conflict_and_transient_filter();

    std::printf("\n=== Summary: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
