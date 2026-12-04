#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "app_tracker.h"
#include "autostart_win.h"
#include "converter_dialog.h"
#include "hook_engine.h"
#include "input_sender.h"
#include "lotus_theme.h"
#include "lotuskey.h"
#include "quick_menu.h"
#include "settings_window.h"
#include "tray_flyout.h"
#include "tray_icons.h"
#include "tsf_manager.h"
#include "ui_theme_win.h"
#include "win_config.h"
#include "win_sound.h"

#ifndef LOTUSKEY_APP_VERSION
#define LOTUSKEY_APP_VERSION "2.3.0"
#endif

#ifndef MOD_NOREPEAT
#define MOD_NOREPEAT 0x4000
#endif

namespace lotus::win {

namespace {

constexpr wchar_t kSingleInstanceMutexName[] = L"Local\\LotusKey_SingleInstance_v1";
constexpr wchar_t kHiddenWindowClassName[] = L"LotusKeyHiddenMsgWnd_v1";
constexpr UINT_PTR kTimerGraveQuickMenuId = 1001;
constexpr int kHotKeyConverterId = 1;

// Custom WM_APP hooks shared across LOT-7 / LOT-8 / LOT-9 integration
constexpr UINT WM_APP_SHOW_SETTINGS     = kWmAppShowSettings;
constexpr UINT WM_APP_OPEN_QUICK_MENU   = kWmAppOpenQuickMenu;
constexpr UINT WM_APP_RELOAD_CONFIG     = kWmAppReloadConfig;
constexpr UINT WM_APP_TOGGLE_ENABLED    = kWmAppToggleEnabled;
constexpr UINT WM_APP_ACTIVATE_EXISTING = kWmAppActivateExisting;
constexpr UINT WM_APP_OPEN_CONVERTER    = kWmAppOpenConverter;
constexpr UINT WM_APP_RESTART_APP       = kWmAppRestartApp;

void write_stdout_line(const std::string& text) {
    std::string line = text + "\n";
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    bool attached = false;
    if (!h || h == INVALID_HANDLE_VALUE || GetFileType(h) == FILE_TYPE_UNKNOWN) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            attached = true;
            h = GetStdHandle(STD_OUTPUT_HANDLE);
        }
    }
    if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) {
        DWORD written = 0;
        WriteFile(h, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    }
    if (attached) {
        FreeConsole();
    }
}

void enable_per_monitor_dpi_v2() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<SetDpiCtxFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"))
    );
    if (fn) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
        fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)));
    }
}

struct AppContext {
    HWND hwnd = nullptr;
    HANDLE instance_mutex = nullptr;
    UINT taskbar_created_msg = 0;
    UINT current_dpi = 96;
    std::string config_dir;
    WinConfig config;
    LotusMacroTable macros{};
    LotusThemeTokens app_theme_tokens{};
    LotusThemeTokens tray_theme_tokens{};
    HookEngine hook_engine;
    TsfManager tsf_manager;
    AppTracker app_tracker;
    AutostartWin autostart;
    WinSound sound;
    TrayController tray;
    SettingsWindow settings_window;
    QuickMenuWindow quick_menu;
    ConverterDialog converter_dialog;
    bool start_minimized = false;
    bool quick_menu_requested = false;
    bool converter_requested = false;
    bool restart_requested = false;
    bool syncing_foreground = false;
    HICON host_icon_big = nullptr;
    HICON host_icon_small = nullptr;
};

void refresh_theme_tokens(AppContext& app) {
    lotus_theme_resolve_from_config(&app.config.theme, false, &app.app_theme_tokens);
    lotus_theme_resolve_from_config(&app.config.theme, true, &app.tray_theme_tokens);
    app.tray.refresh_theme();
    app.settings_window.refresh_theme(app.app_theme_tokens, app.tray_theme_tokens);
    app.quick_menu.refresh_theme(app.app_theme_tokens, app.tray_theme_tokens);
    app.converter_dialog.set_theme_config(app.config.theme);
    app.converter_dialog.refresh_theme(app.app_theme_tokens);
}

void sync_ui_windows_state(AppContext& app, bool update_settings_win) {
    WinConfig effective_cfg = app.app_tracker.build_effective_config(app.config);
    if (update_settings_win && app.settings_window.hwnd()) {
        app.settings_window.update_state(app.config, app.macros, app.app_theme_tokens, app.tray_theme_tokens);
    }
    if (app.quick_menu.hwnd()) {
        app.quick_menu.update_state(effective_cfg, app.app_theme_tokens, app.tray_theme_tokens);
    }
    if (app.converter_dialog.hwnd()) {
        app.converter_dialog.set_language(lotus_lang_from_str(app.config.ui_lang.c_str()));
        app.converter_dialog.set_theme_config(app.config.theme);
        app.converter_dialog.refresh_theme(app.app_theme_tokens);
    }
}

void apply_effective_app_state_to_engine(AppContext& app) {
    app.syncing_foreground = true;
    WinConfig effective_cfg = app.app_tracker.build_effective_config(app.config);
    app.hook_engine.apply_config(effective_cfg);
    app.tsf_manager.apply_config(app.config);
    if (app.app_tracker.has_foreground()) {
        app.hook_engine.notify_focus_changed(app.app_tracker.current_state().foreground);
    }
    app.tray.sync_config(effective_cfg);
    if (app.quick_menu.is_visible()) {
        app.quick_menu.update_state(effective_cfg, app.app_theme_tokens, app.tray_theme_tokens);
    }
    app.syncing_foreground = false;
}

void sync_tsf_registration(AppContext& app, bool force_sync) {
    if (force_sync) {
        if (app.config.use_ime) {
            app.tsf_manager.register_tsf_dlls();
        } else {
            app.tsf_manager.unregister_tsf_dlls();
        }
        return;
    }

    if (app.config.use_ime && !TsfManager::is_tsf_registered_in_registry()) {
        app.tsf_manager.register_tsf_dlls();
    }
}

void sync_system_preferences(AppContext& app, bool force_autostart_sync) {
    app.sound.set_enabled(app.config.sound_enabled);

    if (force_autostart_sync) {
        app.autostart.sync(app.config.autostart, app.config.run_as_admin);
        return;
    }

    const std::string expected_cmd =
        AutostartWin::build_run_command(AutostartWin::current_exe_path(), true);
    std::string actual_cmd;
    const bool reg_on = AutostartWin::is_registry_run_enabled(AutostartOptions{}, &actual_cmd);

    if (app.config.autostart) {
        if (app.config.run_as_admin) {
            if (reg_on || !app.autostart.is_task_scheduled()) {
                app.autostart.sync(true, true);
            }
        } else if (!reg_on || actual_cmd != expected_cmd) {
            app.autostart.sync(true, false);
        }
    } else if (app.autostart.is_any_autostart_configured()) {
        app.autostart.sync(false, app.config.run_as_admin);
    }
}

void reload_app_configuration(AppContext& app, bool force_autostart_sync) {
    const bool prev_use_ime = app.config.use_ime;
    WinConfigManager::load_from_dir(app.config_dir, app.config, &app.macros);
    app.app_tracker.apply_config(app.config);
    app.hook_engine.set_macros(app.macros);
    app.tsf_manager.set_macros(app.macros);
    apply_effective_app_state_to_engine(app);
    refresh_theme_tokens(app);
    sync_system_preferences(app, force_autostart_sync);
    sync_tsf_registration(app, force_autostart_sync && (app.config.use_ime != prev_use_ime));
    sync_ui_windows_state(app, true);
}

void apply_manual_toggle_from_ui(AppContext& app, bool desired_enabled, bool apply_to_hook = true) {
    const std::string exe = app.app_tracker.current_exe();
    const bool effective = app.app_tracker.apply_manual_toggle(exe, desired_enabled);
    if (!app.config.per_app_remember || exe.empty()) {
        app.config.enabled = effective;
    }
    app.config.per_app_states = app.app_tracker.export_per_app_states();
    if (apply_to_hook || effective != desired_enabled) {
        apply_effective_app_state_to_engine(app);
    } else {
        app.tray.sync_config(app.app_tracker.build_effective_config(app.config));
    }
    app.sound.play_toggle(effective);
    WinConfigManager::save_to_dir(app.config_dir, app.config);
    sync_ui_windows_state(app, true);
}

void apply_tray_config_change(AppContext& app, const WinConfig& updated_cfg) {
    const bool prev_effective = app.hook_engine.is_enabled();
    app.config.input_method = updated_cfg.input_method;
    app.config.charset = updated_cfg.charset;
    app.config.free_tone_marking = updated_cfg.free_tone_marking;
    app.config.modern_orthography = updated_cfg.modern_orthography;
    app.config.w2u = updated_cfg.w2u;
    app.config.bracket_transform = updated_cfg.bracket_transform;
    app.config.smart_bilingual = updated_cfg.smart_bilingual;
    app.config.macro_enabled = updated_cfg.macro_enabled;
    app.config.icon_style = updated_cfg.icon_style;
    app.config.flag_variant = updated_cfg.flag_variant;
    app.config.theme = updated_cfg.theme;

    if (updated_cfg.enabled != prev_effective) {
        const std::string exe = app.app_tracker.current_exe();
        const bool effective = app.app_tracker.apply_manual_toggle(exe, updated_cfg.enabled);
        if (!app.config.per_app_remember || exe.empty()) {
            app.config.enabled = effective;
        }
        app.config.per_app_states = app.app_tracker.export_per_app_states();
        app.sound.play_toggle(effective);
    }

    app.app_tracker.apply_config(app.config);
    apply_effective_app_state_to_engine(app);
    refresh_theme_tokens(app);
    sync_system_preferences(app, false);
    WinConfigManager::save_to_dir(app.config_dir, app.config);
    sync_ui_windows_state(app, true);
}

void apply_settings_config_change(
    AppContext& app,
    const WinConfig& updated_cfg,
    bool toggled_enabled,
    bool autostart_changed
) {
    const bool prev_effective = app.hook_engine.is_enabled();
    const bool prev_use_ime = app.config.use_ime;
    app.config = updated_cfg;
    WinConfigManager::normalize(app.config);

    if (toggled_enabled && updated_cfg.enabled != prev_effective) {
        const std::string exe = app.app_tracker.current_exe();
        const bool effective = app.app_tracker.apply_manual_toggle(exe, updated_cfg.enabled);
        if (!app.config.per_app_remember || exe.empty()) {
            app.config.enabled = effective;
        }
        app.config.per_app_states = app.app_tracker.export_per_app_states();
        app.sound.play_toggle(effective);
    }

    app.app_tracker.apply_config(app.config);
    apply_effective_app_state_to_engine(app);
    refresh_theme_tokens(app);
    sync_system_preferences(app, autostart_changed);
    if (app.config.use_ime != prev_use_ime) {
        sync_tsf_registration(app, /*force_sync=*/true);
    }
    WinConfigManager::save_to_dir(app.config_dir, app.config);
    sync_ui_windows_state(app, false);
}

void request_app_restart(AppContext& app) {
    app.restart_requested = true;
    if (app.hwnd) {
        DestroyWindow(app.hwnd);
    } else {
        PostQuitMessage(0);
    }
}

bool run_headless_smoke_check() {
    RecordingInputTransport recorder;
    StaticForegroundProvider fg;
    fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x1234));
    fg.current.exe_name = "notepad.exe";
    fg.current.window_class = "Notepad";

    HookEngine engine(&recorder, &fg);
    WinConfig cfg = WinConfigManager::default_config();
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.smart_bilingual = false;
    engine.apply_config(cfg);

    std::string screen;
    auto push_utf8_backspace = [](std::string& s) {
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0u) == 0x80u) {
            s.pop_back();
        }
        if (!s.empty()) s.pop_back();
    };

    const char* keys = "vieetj";
    for (size_t i = 0; keys[i] != '\0'; ++i) {
        recorder.clear();
        KeyEvent ev;
        char c = keys[i];
        ev.vk_code = static_cast<uint32_t>(c >= 'a' && c <= 'z' ? (c - 'a' + 'A') : c);
        ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(c));
        ev.is_key_down = true;
        ev.timestamp_ms = 1000 + i * 20;

        KeyProcessResult res = engine.process_key_event(ev);
        if (!res.consume) {
            screen.push_back(c);
        } else {
            size_t bs = recorder.backspace_press_count();
            for (size_t b = 0; b < bs; ++b) {
                push_utf8_backspace(screen);
            }
            screen += recorder.decode_unicode_utf8();
        }
    }

    const std::string expected = "vi\xe1\xbb\x87" "t";
    if (screen != expected) {
        write_stdout_line("FAIL: Headless smoke Telex 'vieetj' produced '" + screen + "'");
        return false;
    }

    write_stdout_line(
        std::string("OK: LotusKey Windows core engine v") + LOTUSKEY_APP_VERSION +
        " (core " + lotuskey_get_version() + ") smoke check passed."
    );
    return true;
}

LRESULT CALLBACK hidden_window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* app = reinterpret_cast<AppContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<AppContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) {
            ctx->hwnd = hwnd;
        }
        return TRUE;
    }

    if (!app) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    LRESULT tray_result = 0;
    if (app->tray.handle_host_message(msg, wParam, lParam, &tray_result)) {
        return tray_result;
    }

    if (app->taskbar_created_msg != 0 && msg == app->taskbar_created_msg) {
        app->tray.reinstall_tray_icon();
        return 0;
    }

    if (app->app_tracker.shell_hook_message() != 0 &&
        msg == app->app_tracker.shell_hook_message()) {
        if (app->app_tracker.handle_shell_hook_message(wParam, lParam)) {
            apply_effective_app_state_to_engine(*app);
        }
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimerGraveQuickMenuId) {
                KillTimer(hwnd, kTimerGraveQuickMenuId);
                app->hook_engine.check_grave_timeout(GetTickCount64());
                return 0;
            }
            break;

        case WM_HOTKEY:
            if (static_cast<int>(wParam) == kHotKeyConverterId) {
                PostMessageW(hwnd, WM_APP_OPEN_CONVERTER, 0, 0);
                return 0;
            }
            break;

        case WM_SETTINGCHANGE:
            if (is_system_theme_change_msg(msg, lParam)) {
                refresh_theme_tokens(*app);
            }
            return 0;

        case WM_DPICHANGED:
            app->current_dpi = HIWORD(wParam);
            apply_window_app_icon(hwnd, GetModuleHandleW(nullptr), app->current_dpi, app->host_icon_big, app->host_icon_small);
            app->tray.set_dpi(app->current_dpi);
            app->settings_window.set_dpi(app->current_dpi);
            app->quick_menu.set_dpi(app->current_dpi);
            app->converter_dialog.set_dpi(app->current_dpi);
            return 0;

        case WM_APP_OPEN_QUICK_MENU: {
            app->quick_menu_requested = true;
            WinConfig effective_cfg = app->app_tracker.build_effective_config(app->config);
            app->quick_menu.show_near_caret_or_cursor(
                effective_cfg,
                app->app_theme_tokens,
                app->tray_theme_tokens,
                app->current_dpi
            );
            return 0;
        }

        case WM_APP_OPEN_CONVERTER:
            app->converter_requested = true;
            app->converter_dialog.show(app->config, app->app_theme_tokens, app->current_dpi);
            return 0;

        case WM_APP_RESTART_APP:
            request_app_restart(*app);
            return 0;

        case WM_APP_RELOAD_CONFIG:
            reload_app_configuration(*app, /*force_autostart_sync=*/true);
            return 0;

        case WM_APP_TOGGLE_ENABLED:
            if (!app->app_tracker.current_state().excluded) {
                app->hook_engine.toggle_enabled();
            }
            return 0;

        case WM_APP_SHOW_SETTINGS:
        case WM_APP_ACTIVATE_EXISTING:
            app->settings_window.show(
                app->config,
                app->macros,
                app->app_theme_tokens,
                app->tray_theme_tokens,
                app->current_dpi
            );
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam != FALSE) {
                UnregisterHotKey(hwnd, kHotKeyConverterId);
                app->settings_window.destroy();
                app->quick_menu.destroy();
                app->converter_dialog.destroy();
                app->tray.shutdown();
                destroy_window_app_icons(app->host_icon_big, app->host_icon_small);
                app->app_tracker.unregister_shell_hook();
                app->hook_engine.set_tsf_manager(nullptr);
                app->hook_engine.uninstall_hooks();
                app->tsf_manager.stop();
                app->sound.shutdown();
                PostQuitMessage(0);
            }
            return 0;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, kTimerGraveQuickMenuId);
            UnregisterHotKey(hwnd, kHotKeyConverterId);
            app->settings_window.destroy();
            app->quick_menu.destroy();
            app->converter_dialog.destroy();
            app->tray.shutdown();
            destroy_window_app_icons(app->host_icon_big, app->host_icon_small);
            app->app_tracker.unregister_shell_hook();
            app->hook_engine.set_tsf_manager(nullptr);
            app->hook_engine.uninstall_hooks();
            app->tsf_manager.stop();
            app->sound.shutdown();
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

} // namespace lotus::win

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int) {
    using namespace lotus::win;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool flag_version = false;
    bool flag_help = false;
    bool flag_check = false;
    bool flag_minimized = false;

    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--version") == 0 || wcscmp(argv[i], L"-v") == 0) {
                flag_version = true;
            } else if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0) {
                flag_help = true;
            } else if (wcscmp(argv[i], L"--check") == 0 || wcscmp(argv[i], L"--headless-smoke") == 0) {
                flag_check = true;
            } else if (wcscmp(argv[i], L"--minimized") == 0 || wcscmp(argv[i], L"--silent") == 0) {
                flag_minimized = true;
            }
        }
        LocalFree(argv);
    }

    if (flag_version) {
        write_stdout_line(
            std::string("LotusKey ") + LOTUSKEY_APP_VERSION +
            " (Windows Core Engine, C-ABI " + lotuskey_get_version() + ")"
        );
        return 0;
    }

    if (flag_help) {
        write_stdout_line("LotusKey Windows Vietnamese Input Method");
        write_stdout_line("Usage: LotusKey.exe [--version] [--check|--headless-smoke] [--minimized|--silent]");
        return 0;
    }

    if (flag_check) {
        return run_headless_smoke_check() ? 0 : 1;
    }

    enable_per_monitor_dpi_v2();
    {
        INITCOMMONCONTROLSEX icc{};
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
        InitCommonControlsEx(&icc);
    }
    init_uxtheme_dark_support(true);

    // Enforce single-instance via named local mutex
    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, kSingleInstanceMutexName);
    if (instance_mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!flag_minimized) {
            HWND existing = FindWindowW(kHiddenWindowClassName, nullptr);
            if (existing) {
                PostMessageW(existing, WM_APP_ACTIVATE_EXISTING, 0, 0);
            }
        }
        CloseHandle(instance_mutex);
        return 0;
    }

    GdiplusSession gdiplus_session;

    AppContext app;
    app.instance_mutex = instance_mutex;
    app.start_minimized = flag_minimized;
    app.config_dir = WinConfigManager::default_config_dir();
    reload_app_configuration(app, /*force_autostart_sync=*/false);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = hidden_window_proc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kHiddenWindowClassName;

    if (!RegisterClassExW(&wc)) {
        if (app.instance_mutex) CloseHandle(app.instance_mutex);
        return 1;
    }

    app.taskbar_created_msg = RegisterWindowMessageW(L"TaskbarCreated");

    // Top-level hidden message window (receives WM_SETTINGCHANGE, WM_HOTKEY, WM_ENDSESSION, SHELLHOOK, and tray messages)
    HWND hwnd = CreateWindowExW(
        0,
        kHiddenWindowClassName,
        L"Lotus Key",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance,
        &app
    );

    if (!hwnd) {
        if (app.instance_mutex) CloseHandle(app.instance_mutex);
        return 1;
    }

    {
        UINT d = query_window_dpi(hwnd);
        if (d >= 96) app.current_dpi = d;
    }
    apply_window_app_icon(hwnd, hInstance, app.current_dpi, app.host_icon_big, app.host_icon_small);

    // Global hotkey Ctrl+Shift+F6 for Clipboard Converter
    if (!RegisterHotKey(hwnd, kHotKeyConverterId, MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, VK_F6)) {
        RegisterHotKey(hwnd, kHotKeyConverterId, MOD_CONTROL | MOD_SHIFT, VK_F6);
    }

    // Configure SettingsWindow, QuickMenuWindow, and ConverterDialog
    app.settings_window.set_config_dir(app.config_dir);
    app.settings_window.create(hInstance, hwnd);
    app.quick_menu.create(hInstance, hwnd);
    app.converter_dialog.create(hInstance, hwnd);

    {
        SettingsCallbacks scbs;
        scbs.on_config_changed = [&app](const WinConfig& updated_cfg, bool toggled_enabled, bool autostart_changed) {
            apply_settings_config_change(app, updated_cfg, toggled_enabled, autostart_changed);
        };
        scbs.on_macros_changed = [&app](const LotusMacroTable& updated_macros) {
            app.macros = updated_macros;
            app.hook_engine.set_macros(app.macros);
            app.tsf_manager.set_macros(app.macros);
            WinConfigManager::save_macros_to_dir(app.config_dir, app.macros);
        };
        scbs.on_open_converter = [hwnd]() {
            PostMessageW(hwnd, WM_APP_OPEN_CONVERTER, 0, 0);
        };
        scbs.on_reset_defaults = [&app](const WinConfig& reset_cfg) {
            apply_settings_config_change(app, reset_cfg, true, true);
        };
        app.settings_window.set_callbacks(std::move(scbs));
    }

    {
        QuickMenuCallbacks qcbs;
        qcbs.on_config_changed = [&app](const WinConfig& updated_cfg, bool /*toggled*/) {
            apply_tray_config_change(app, updated_cfg);
        };
        qcbs.on_open_converter = [hwnd]() {
            PostMessageW(hwnd, WM_APP_OPEN_CONVERTER, 0, 0);
        };
        qcbs.on_open_settings = [hwnd]() {
            PostMessageW(hwnd, WM_APP_SHOW_SETTINGS, 0, 0);
        };
        app.quick_menu.set_callbacks(std::move(qcbs));
    }

    HookCallbacks cbs;
    cbs.on_schedule_grave_timer = [hwnd](uint32_t delay_ms) {
        SetTimer(hwnd, kTimerGraveQuickMenuId, delay_ms, nullptr);
    };
    cbs.on_cancel_grave_timer = [hwnd]() {
        KillTimer(hwnd, kTimerGraveQuickMenuId);
    };
    cbs.on_open_quick_menu = [hwnd]() {
        PostMessageW(hwnd, WM_APP_OPEN_QUICK_MENU, 0, 0);
    };
    cbs.on_toggle_enabled = [&app](bool enabled) {
        apply_manual_toggle_from_ui(app, enabled, /*apply_to_hook=*/false);
    };
    cbs.on_foreground_changed = [&app](const ForegroundInfo& fg) {
        if (app.syncing_foreground) return;
        if (app.app_tracker.on_foreground_changed(fg)) {
            apply_effective_app_state_to_engine(app);
        }
    };
    app.hook_engine.set_callbacks(std::move(cbs));

    app.app_tracker.register_shell_hook(hwnd);
    if (app.app_tracker.refresh_from_os()) {
        apply_effective_app_state_to_engine(app);
    }

    TrayCallbacks tray_cbs;
    tray_cbs.on_toggle_enabled = [&app](bool new_enabled) {
        apply_manual_toggle_from_ui(app, new_enabled, /*apply_to_hook=*/true);
    };
    tray_cbs.on_config_changed = [&app](const WinConfig& updated_cfg) {
        apply_tray_config_change(app, updated_cfg);
    };
    tray_cbs.on_open_settings = [hwnd]() {
        PostMessageW(hwnd, WM_APP_SHOW_SETTINGS, 0, 0);
    };
    tray_cbs.on_open_converter = [hwnd]() {
        PostMessageW(hwnd, WM_APP_OPEN_CONVERTER, 0, 0);
    };
    tray_cbs.on_restart = [&app]() {
        request_app_restart(app);
    };
    tray_cbs.on_quit = [hwnd]() {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    };

    const WinConfig initial_tray_cfg = app.app_tracker.build_effective_config(app.config);
    app.tray.initialize(hInstance, hwnd, initial_tray_cfg, std::move(tray_cbs), app.current_dpi, true);

    app.tsf_manager.apply_config(app.config);
    app.tsf_manager.set_macros(app.macros);
    app.tsf_manager.start();
    app.hook_engine.set_tsf_manager(&app.tsf_manager);

    if (!app.hook_engine.install_hooks(hInstance)) {
        app.hook_engine.set_tsf_manager(nullptr);
        app.tsf_manager.stop();
        UnregisterHotKey(hwnd, kHotKeyConverterId);
        app.settings_window.destroy();
        app.quick_menu.destroy();
        app.converter_dialog.destroy();
        app.tray.shutdown();
        app.app_tracker.unregister_shell_hook();
        DestroyWindow(hwnd);
        if (app.instance_mutex) {
            ReleaseMutex(app.instance_mutex);
            CloseHandle(app.instance_mutex);
        }
        return 1;
    }

    if (!app.start_minimized) {
        PostMessageW(hwnd, WM_APP_SHOW_SETTINGS, 0, 0);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    app.settings_window.destroy();
    app.quick_menu.destroy();
    app.converter_dialog.destroy();
    app.tray.shutdown();
    destroy_window_app_icons(app.host_icon_big, app.host_icon_small);
    app.app_tracker.unregister_shell_hook();
    app.hook_engine.set_tsf_manager(nullptr);
    app.hook_engine.uninstall_hooks();
    app.tsf_manager.stop();
    app.sound.shutdown();
    if (app.instance_mutex) {
        ReleaseMutex(app.instance_mutex);
        CloseHandle(app.instance_mutex);
        app.instance_mutex = nullptr;
    }

    if (app.restart_requested) {
        wchar_t exe_path[MAX_PATH] = {};
        DWORD len = GetModuleFileNameW(nullptr, exe_path, ARRAYSIZE(exe_path));
        if (len > 0 && len < ARRAYSIZE(exe_path)) {
            std::wstring cmd = std::wstring(L"\"") + exe_path + L"\" --minimized";
            std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
            cmd_buf.push_back(L'\0');
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe_path, cmd_buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }

    return static_cast<int>(msg.wParam);
}
