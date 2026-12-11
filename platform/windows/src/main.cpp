#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app_tracker.h"
#include "autostart_win.h"
#include "converter_dialog.h"
#include "hook_engine.h"
#include "ime_conflict_win.h"
#include "input_sender.h"
#include "lotus_strings.h"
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
#define LOTUSKEY_APP_VERSION "2.5.1"
#endif

#ifndef WM_WTSSESSION_CHANGE
#define WM_WTSSESSION_CHANGE 0x02B1
#endif
#ifndef WTS_CONSOLE_CONNECT
#define WTS_CONSOLE_CONNECT 0x1
#endif
#ifndef WTS_REMOTE_CONNECT
#define WTS_REMOTE_CONNECT 0x3
#endif
#ifndef WTS_SESSION_LOCK
#define WTS_SESSION_LOCK 0x7
#endif
#ifndef WTS_SESSION_UNLOCK
#define WTS_SESSION_UNLOCK 0x8
#endif
#ifndef WTS_SESSION_LOGON
#define WTS_SESSION_LOGON 0x5
#endif
#ifndef WM_THEMECHANGED
#define WM_THEMECHANGED 0x031A
#endif
#ifndef PBT_APMRESUMEAUTOMATIC
#define PBT_APMRESUMEAUTOMATIC 0x0012
#endif
#ifndef PBT_APMRESUMESUSPEND
#define PBT_APMRESUMESUSPEND 0x0007
#endif
#ifndef PBT_POWERSETTINGCHANGE
#define PBT_POWERSETTINGCHANGE 0x8013
#endif

#ifndef MOD_NOREPEAT
#define MOD_NOREPEAT 0x4000
#endif

#ifndef LOAD_LIBRARY_SEARCH_SYSTEM32
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800u
#endif

namespace lotus::win {

namespace {

void harden_dll_search_order() {
    if (HMODULE k32 = GetModuleHandleW(L"kernel32.dll")) {
        using SetDefaultDllDirsFn = BOOL(WINAPI*)(DWORD);
        auto fn = reinterpret_cast<SetDefaultDllDirsFn>(
            reinterpret_cast<void*>(GetProcAddress(k32, "SetDefaultDllDirectories"))
        );
        if (fn) {
            fn(LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
    }
}

HMODULE load_system32_dll(const wchar_t* dll_name) {
    if (!dll_name || dll_name[0] == L'\0') return nullptr;
    if (HMODULE loaded = GetModuleHandleW(dll_name)) return loaded;
    if (HMODULE mod = LoadLibraryExW(dll_name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        return mod;
    }
    wchar_t sys_dir[MAX_PATH]{};
    UINT len = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::wstring full = std::wstring(sys_dir, len) + L"\\" + dll_name;
        return LoadLibraryW(full.c_str());
    }
    return nullptr;
}

constexpr wchar_t kSingleInstanceMutexPrefix[] = L"Local\\LotusKey_SingleInstance_v1";
constexpr wchar_t kHiddenWindowClassName[] = L"LotusKeyHiddenMsgWnd_v1";
constexpr UINT_PTR kTimerGraveQuickMenuId = 1001;
constexpr UINT_PTR kTimerSaveConfigId = 1002;
constexpr UINT_PTR kTimerHookHealthId = 1003;
constexpr UINT_PTR kTimerDesktopSwitchId = 1004;
constexpr UINT_PTR kTimerConflictCheckId = 1005;
constexpr int kHotKeyConverterId = 1;

// Custom WM_APP hooks shared across LOT-7 / LOT-8 / LOT-9 integration
constexpr UINT WM_APP_SHOW_SETTINGS     = kWmAppShowSettings;
constexpr UINT WM_APP_OPEN_QUICK_MENU   = kWmAppOpenQuickMenu;
constexpr UINT WM_APP_RELOAD_CONFIG     = kWmAppReloadConfig;
constexpr UINT WM_APP_TOGGLE_ENABLED    = kWmAppToggleEnabled;
constexpr UINT WM_APP_ACTIVATE_EXISTING = kWmAppActivateExisting;
constexpr UINT WM_APP_OPEN_CONVERTER    = kWmAppOpenConverter;
constexpr UINT WM_APP_RESTART_APP       = kWmAppRestartApp;
constexpr UINT WM_APP_HOOK_TOGGLED      = WM_APP + 0x50;
constexpr UINT WM_APP_FOREGROUND_SYNC   = WM_APP + 0x51;
constexpr UINT WM_APP_WIN_EVENT_FG      = WM_APP + 0x52;
constexpr UINT WM_APP_TSF_REG_FAILED    = WM_APP + 0x53;
constexpr UINT WM_APP_UIA_STATE_UPDATED = WM_APP + 0x54;
constexpr UINT WM_APP_DESKTOP_SWITCH    = WM_APP + 0x55;

constexpr GUID kGuidConsoleDisplayState = {
    0x6FE69556u, 0x704Au, 0x47A0u, { 0x8Fu, 0x24u, 0xC2u, 0x8Du, 0x93u, 0x6Fu, 0xDAu, 0x47u }
};

struct LotusPowerBroadcastSetting {
    GUID PowerSetting;
    DWORD DataLength;
    UCHAR Data[1];
};

void diag_log(const wchar_t* event_tag, DWORD code = 0) {
    static std::mutex s_diag_mu;
    static std::wstring s_diag_ring[32];
    static size_t s_diag_head = 0;

    wchar_t line[192]{};
    _snwprintf_s(
        line,
        _countof(line),
        _TRUNCATE,
        L"[LotusKey] %ls code=0x%08lX t=%llu\n",
        event_tag ? event_tag : L"(null)",
        static_cast<unsigned long>(code),
        static_cast<unsigned long long>(GetTickCount64())
    );
    OutputDebugStringW(line);
    std::lock_guard<std::mutex> lock(s_diag_mu);
    s_diag_ring[s_diag_head] = line;
    s_diag_head = (s_diag_head + 1u) % 32u;
}

uint32_t generate_inproc_token() {
    LARGE_INTEGER qpc{};
    QueryPerformanceCounter(&qpc);
    uint64_t seed = static_cast<uint64_t>(GetTickCount64()) ^
                    static_cast<uint64_t>(qpc.QuadPart) ^
                    (static_cast<uint64_t>(GetCurrentProcessId()) * 0x9E3779B97F4A7C15ULL);
    uint32_t tok = static_cast<uint32_t>(seed ^ (seed >> 32));
    return tok != 0u ? tok : 0x4C54534Bu;
}

void allow_uipi_window_message(HWND hwnd, UINT msg) {
    if (!hwnd || msg == 0) return;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    struct ChangeFilterStruct { DWORD cbSize; DWORD ExtStatus; };
    using ChangeFilterFn = BOOL(WINAPI*)(HWND, UINT, DWORD, ChangeFilterStruct*);
    auto fn = reinterpret_cast<ChangeFilterFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "ChangeWindowMessageFilterEx"))
    );
    if (fn) {
        ChangeFilterStruct cfs{ sizeof(ChangeFilterStruct), 0 };
        // MSGFLT_ALLOW == 1
        fn(hwnd, msg, 1u, &cfs);
    }
}

UINT query_dpi_for_point_or_fallback(POINT pt, UINT fallback_dpi) {
    HMODULE shcore = load_system32_dll(L"shcore.dll");
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        if (mon && shcore) {
            using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
            auto fn = reinterpret_cast<GetDpiForMonitorFn>(
                reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))
            );
            UINT dx = 0, dy = 0;
            if (fn && SUCCEEDED(fn(mon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 96) {
                return dx;
            }
        }
    }
    return (fallback_dpi >= 96) ? fallback_dpi : 96;
}

UINT query_cursor_monitor_dpi(UINT fallback_dpi) {
    POINT pt{};
    if (GetCursorPos(&pt)) {
        return query_dpi_for_point_or_fallback(pt, fallback_dpi);
    }
    return (fallback_dpi >= 96) ? fallback_dpi : 96;
}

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

struct ScopedComApartment {
    HRESULT hr = E_FAIL;
    explicit ScopedComApartment(DWORD coinit = COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE) {
        hr = CoInitializeEx(nullptr, coinit);
    }
    ~ScopedComApartment() {
        if (SUCCEEDED(hr)) {
            CoUninitialize();
        }
    }
    ScopedComApartment(const ScopedComApartment&) = delete;
    ScopedComApartment& operator=(const ScopedComApartment&) = delete;
};

struct AppContext;
void stop_sys_sync_worker(AppContext& app);

struct AppContext {
    ~AppContext() {
        stop_sys_sync_worker(*this);
    }

    HWND hwnd = nullptr;
    std::atomic<HWND> sys_sync_notify_hwnd{nullptr};
    HANDLE instance_mutex = nullptr;
    UINT taskbar_created_msg = 0;
    UINT current_dpi = 96;
    uint32_t inproc_msg_token = generate_inproc_token();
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
    bool config_save_dirty = false;
    bool wts_registered = false;
    HANDLE suspend_notify_handle = nullptr;
    HANDLE display_power_notify_handle = nullptr;
    bool display_was_off = false;
    int desktop_switch_retries = 0;
    bool conflict_prompt_shown = false;
    ForegroundInfo pending_fg{};
    bool has_pending_fg = false;
    HICON host_icon_big = nullptr;
    HICON host_icon_small = nullptr;

    struct SysSyncTask {
        bool do_autostart = false;
        bool force_autostart = false;
        bool autostart_enabled = true;
        bool run_as_admin = false;
        bool do_tsf = false;
        bool force_tsf = false;
        bool use_ime = false;
        bool do_save_config = false;
        std::string save_config_dir;
        WinConfig save_config_snapshot;
    };
    std::mutex sys_sync_mu;
    std::condition_variable sys_sync_cv;
    std::thread sys_sync_thread;
    bool sys_sync_stop = false;
    bool sys_sync_pending = false;
    SysSyncTask pending_sys_sync{};
};

void stop_sys_sync_worker(AppContext& app) {
    {
        std::lock_guard<std::mutex> lock(app.sys_sync_mu);
        app.sys_sync_stop = true;
        app.sys_sync_cv.notify_all();
    }
    if (app.sys_sync_thread.joinable()) {
        app.sys_sync_thread.join();
    }
}

void ensure_sys_sync_worker_locked(AppContext& app) {
    if (app.sys_sync_thread.joinable()) {
        return;
    }
    app.sys_sync_thread = std::thread([&app]() {
        for (;;) {
            AppContext::SysSyncTask task;
            {
                std::unique_lock<std::mutex> lk(app.sys_sync_mu);
                app.sys_sync_cv.wait(lk, [&]() {
                    return app.sys_sync_stop || app.sys_sync_pending;
                });
                if (app.sys_sync_stop) break;
                task = app.pending_sys_sync;
                app.pending_sys_sync = AppContext::SysSyncTask{};
                app.sys_sync_pending = false;
            }

            if (task.do_save_config && !task.save_config_dir.empty()) {
                WinConfigManager::save_to_dir(task.save_config_dir, task.save_config_snapshot);
            }

            if (task.do_autostart) {
                AutostartOptions as_opts;
                as_opts.task_name = AutostartWin::user_scoped_task_name();
                as_opts.cleanup_legacy_task = true;
                if (task.force_autostart) {
                    app.autostart.sync(task.autostart_enabled, task.run_as_admin, as_opts);
                } else {
                    const std::string expected_cmd =
                        AutostartWin::build_run_command(AutostartWin::current_exe_path(), true);
                    std::string actual_cmd;
                    const bool reg_on = AutostartWin::is_registry_run_enabled(as_opts, &actual_cmd);
                    if (task.autostart_enabled) {
                        if (task.run_as_admin) {
                            if (reg_on || !app.autostart.is_task_scheduled(as_opts)) {
                                app.autostart.sync(true, true, as_opts);
                            }
                        } else if (!reg_on || actual_cmd != expected_cmd) {
                            app.autostart.sync(true, false, as_opts);
                        }
                    } else if (app.autostart.is_any_autostart_configured(as_opts) ||
                               app.autostart.is_task_scheduled(AutostartOptions{})) {
                        app.autostart.sync(false, task.run_as_admin, as_opts);
                    }
                }
            }

            if (task.do_tsf) {
                bool ok = true;
                if (task.force_tsf) {
                    TsfRegistrationResult r = task.use_ime
                        ? app.tsf_manager.register_tsf_dlls()
                        : app.tsf_manager.unregister_tsf_dlls();
                    ok = r.ok;
                } else if (task.use_ime && !TsfManager::is_tsf_registered_in_registry()) {
                    TsfRegistrationResult r = app.tsf_manager.register_tsf_dlls();
                    ok = r.ok;
                }
                HWND target_hwnd = app.sys_sync_notify_hwnd.load(std::memory_order_acquire);
                if (task.force_tsf && task.use_ime && !ok && target_hwnd) {
                    PostMessageW(target_hwnd, WM_APP_TSF_REG_FAILED, 0, 0);
                }
            }
        }
    });
}

void enqueue_sys_sync(
    AppContext& app,
    bool do_autostart,
    bool force_autostart,
    bool do_tsf,
    bool force_tsf
) {
    std::lock_guard<std::mutex> lock(app.sys_sync_mu);
    if (app.sys_sync_stop) return;
    ensure_sys_sync_worker_locked(app);

    app.pending_sys_sync.do_autostart = app.pending_sys_sync.do_autostart || do_autostart;
    app.pending_sys_sync.force_autostart = app.pending_sys_sync.force_autostart || force_autostart;
    app.pending_sys_sync.autostart_enabled = app.config.autostart;
    app.pending_sys_sync.run_as_admin = app.config.run_as_admin;
    app.pending_sys_sync.do_tsf = app.pending_sys_sync.do_tsf || do_tsf;
    app.pending_sys_sync.force_tsf = app.pending_sys_sync.force_tsf || force_tsf;
    app.pending_sys_sync.use_ime = app.config.use_ime;
    app.sys_sync_pending = true;
    app.sys_sync_cv.notify_one();
}

void enqueue_config_save_async(AppContext& app) {
    if (app.config_dir.empty()) return;
    std::lock_guard<std::mutex> lock(app.sys_sync_mu);
    if (app.sys_sync_stop) return;
    ensure_sys_sync_worker_locked(app);
    app.pending_sys_sync.do_save_config = true;
    app.pending_sys_sync.save_config_dir = app.config_dir;
    app.pending_sys_sync.save_config_snapshot = app.config;
    app.sys_sync_pending = true;
    app.sys_sync_cv.notify_one();
}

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
    enqueue_sys_sync(app, false, false, true, force_sync);
}

void sync_system_preferences(AppContext& app, bool do_autostart, bool force_autostart_sync) {
    app.sound.set_enabled(app.config.sound_enabled);
    if (do_autostart) {
        enqueue_sys_sync(app, true, force_autostart_sync, false, false);
    }
}

void reload_app_configuration(AppContext& app, bool force_autostart_sync, bool sync_autostart_on_reload = true) {
    const bool prev_use_ime = app.config.use_ime;
    if (!WinConfigManager::load_from_dir(app.config_dir, app.config, &app.macros)) {
        diag_log(L"config_load_warning", GetLastError());
    }
    app.app_tracker.apply_config(app.config);
    app.hook_engine.set_macros(app.macros);
    app.tsf_manager.set_macros(app.macros);
    apply_effective_app_state_to_engine(app);
    refresh_theme_tokens(app);
    sync_system_preferences(app, sync_autostart_on_reload || force_autostart_sync, force_autostart_sync);
    sync_tsf_registration(app, force_autostart_sync && (app.config.use_ime != prev_use_ime));
    sync_ui_windows_state(app, true);
}

void schedule_debounced_config_save(AppContext& app, UINT delay_ms = 500) {
    app.config_save_dirty = true;
    if (app.hwnd) {
        SetTimer(app.hwnd, kTimerSaveConfigId, delay_ms, nullptr);
    } else {
        app.config_save_dirty = false;
        WinConfigManager::save_to_dir(app.config_dir, app.config);
    }
}

void flush_pending_config_save(AppContext& app) {
    if (app.hwnd) {
        KillTimer(app.hwnd, kTimerSaveConfigId);
    }
    if (app.config_save_dirty) {
        app.config_save_dirty = false;
        WinConfigManager::save_to_dir(app.config_dir, app.config);
    }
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
        app.tsf_manager.apply_config(app.config);
        app.tray.sync_config(app.app_tracker.build_effective_config(app.config));
    }
    app.sound.play_toggle(effective);
    schedule_debounced_config_save(app, 5000u);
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

    bool toggled_only = (updated_cfg.enabled != prev_effective);
    if (toggled_only) {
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
    sync_system_preferences(app, false, false);
    schedule_debounced_config_save(app, 500u);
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
    const bool prev_run_as_admin = app.config.run_as_admin;
    const bool prev_autostart = app.config.autostart;
    app.config = updated_cfg;
    WinConfigManager::normalize(app.config);

    // If the user enabled Run as Administrator while running un-elevated, trigger UAC elevation.
    bool uac_reverted = false;
    if (!prev_run_as_admin && app.config.run_as_admin && !AutostartWin::is_running_as_admin()) {
        app.config_save_dirty = false;
        if (app.hwnd) KillTimer(app.hwnd, kTimerSaveConfigId);
        stop_sys_sync_worker(app);
        WinConfigManager::save_to_dir(app.config_dir, app.config);

        HWND uac_owner = app.settings_window.hwnd();
        if (AutostartWin::relaunch_elevated_uac(AutostartWin::current_exe_path(), "--minimized", uac_owner)) {
            if (app.instance_mutex) {
                ReleaseMutex(app.instance_mutex);
                CloseHandle(app.instance_mutex);
                app.instance_mutex = nullptr;
            }
            if (app.hwnd) {
                DestroyWindow(app.hwnd);
            } else {
                PostQuitMessage(0);
            }
            return;
        }
        // User declined UAC prompt: revert cleanly
        app.config.run_as_admin = false;
        uac_reverted = true;
    }

    if (toggled_enabled && updated_cfg.enabled != prev_effective) {
        const std::string exe = app.app_tracker.current_exe();
        const bool effective = app.app_tracker.apply_manual_toggle(exe, updated_cfg.enabled);
        if (!app.config.per_app_remember || exe.empty()) {
            app.config.enabled = effective;
        }
        app.config.per_app_states = app.app_tracker.export_per_app_states();
        app.sound.play_toggle(effective);
    }

    const bool sync_autostart_needed =
        autostart_changed ||
        (app.config.autostart != prev_autostart) ||
        (app.config.run_as_admin != prev_run_as_admin);

    app.app_tracker.apply_config(app.config);
    apply_effective_app_state_to_engine(app);
    refresh_theme_tokens(app);
    sync_system_preferences(app, sync_autostart_needed, autostart_changed);
    if (app.config.use_ime != prev_use_ime) {
        sync_tsf_registration(app, /*force_sync=*/true);
    }
    // SettingsWindow defers persistence to on_config_changed when live (hwnd_ != nullptr),
    // so always schedule a debounced save here to avoid losing non-toggle edits on exit.
    schedule_debounced_config_save(app);
    sync_ui_windows_state(app, uac_reverted);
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

void register_session_and_power_notifications(HWND hwnd, AppContext& app) {
    if (!hwnd) return;
    if (HMODULE wts = load_system32_dll(L"wtsapi32.dll")) {
        using WtsRegFn = BOOL(WINAPI*)(HWND, DWORD);
        auto fn = reinterpret_cast<WtsRegFn>(
            reinterpret_cast<void*>(GetProcAddress(wts, "WTSRegisterSessionNotification"))
        );
        if (fn && fn(hwnd, 0u /*NOTIFY_FOR_THIS_SESSION*/)) {
            app.wts_registered = true;
        }
    }
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        using RegSuspFn = HANDLE(WINAPI*)(HANDLE, DWORD);
        auto fn = reinterpret_cast<RegSuspFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "RegisterSuspendResumeNotification"))
        );
        if (fn) {
            app.suspend_notify_handle = fn(reinterpret_cast<HANDLE>(hwnd), 0u /*DEVICE_NOTIFY_WINDOW_HANDLE*/);
        }
        using RegPwrFn = HANDLE(WINAPI*)(HANDLE, LPCGUID, DWORD);
        auto pwr_fn = reinterpret_cast<RegPwrFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "RegisterPowerSettingNotification"))
        );
        if (pwr_fn) {
            app.display_power_notify_handle =
                pwr_fn(reinterpret_cast<HANDLE>(hwnd), &kGuidConsoleDisplayState, 0u /*DEVICE_NOTIFY_WINDOW_HANDLE*/);
        }
    }
}

void unregister_session_and_power_notifications(HWND hwnd, AppContext& app) {
    if (app.wts_registered && hwnd) {
        if (HMODULE wts = GetModuleHandleW(L"wtsapi32.dll")) {
            using WtsUnregFn = BOOL(WINAPI*)(HWND);
            auto fn = reinterpret_cast<WtsUnregFn>(
                reinterpret_cast<void*>(GetProcAddress(wts, "WTSUnRegisterSessionNotification"))
            );
            if (fn) fn(hwnd);
        }
        app.wts_registered = false;
    }
    if (app.suspend_notify_handle) {
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            using UnregSuspFn = BOOL(WINAPI*)(HANDLE);
            auto fn = reinterpret_cast<UnregSuspFn>(
                reinterpret_cast<void*>(GetProcAddress(user32, "UnregisterSuspendResumeNotification"))
            );
            if (fn) fn(app.suspend_notify_handle);
        }
        app.suspend_notify_handle = nullptr;
    }
    if (app.display_power_notify_handle) {
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
            using UnregPwrFn = BOOL(WINAPI*)(HANDLE);
            auto pwr_fn = reinterpret_cast<UnregPwrFn>(
                reinterpret_cast<void*>(GetProcAddress(user32, "UnregisterPowerSettingNotification"))
            );
            if (pwr_fn) pwr_fn(app.display_power_notify_handle);
        }
        app.display_power_notify_handle = nullptr;
    }
}

LRESULT CALLBACK hidden_window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* app = reinterpret_cast<AppContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* ctx = static_cast<AppContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        if (ctx) {
            ctx->hwnd = hwnd;
            ctx->sys_sync_notify_hwnd.store(hwnd, std::memory_order_release);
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
        app->app_tracker.register_shell_hook(hwnd);
        app->app_tracker.register_win_event_hook(hwnd, WM_APP_WIN_EVENT_FG, WM_APP_UIA_STATE_UPDATED, WM_APP_DESKTOP_SWITCH);
        if (!app->hook_engine.has_pending_injected_now()) {
            app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
        }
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
        case WM_INPUT: {
            RAWINPUT ri{};
            UINT sz = sizeof(ri);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1) &&
                ri.header.dwType == RIM_TYPEMOUSE) {
                app->hook_engine.note_mouse_activity(GetTickCount64());
                const USHORT bf = ri.data.mouse.usButtonFlags;
                if ((bf & (RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN)) != 0u) {
                    app->hook_engine.notify_mouse_click();
                    if (app->app_tracker.has_foreground()) {
                        const ForegroundInfo& fg = app->app_tracker.current_state().foreground;
                        if (fg.hwnd && InputSender::is_browser_process_name(fg.exe_name)) {
                            app->app_tracker.schedule_uia_probe(fg.hwnd, fg.pid, fg.exe_name);
                            if (fg.is_url_or_password_field && !fg.is_password_field &&
                                app->app_tracker.refresh_from_os()) {
                                apply_effective_app_state_to_engine(*app);
                            }
                        }
                    }
                } else if ((bf & (RI_MOUSE_WHEEL | RI_MOUSE_HWHEEL)) != 0u) {
                    app->hook_engine.notify_mouse_wheel();
                }
            }
            return 0;
        }

        case WM_TIMER:
            if (wParam == AppTracker::kFocusCoalesceTimerId) {
                app->app_tracker.flush_pending_focus_event();
                return 0;
            }
            if (wParam == kTimerGraveQuickMenuId) {
                KillTimer(hwnd, kTimerGraveQuickMenuId);
                app->hook_engine.check_grave_timeout(GetTickCount64());
                return 0;
            }
            if (wParam == kTimerSaveConfigId) {
                KillTimer(hwnd, kTimerSaveConfigId);
                if (app->config_save_dirty) {
                    app->config_save_dirty = false;
                    enqueue_config_save_async(*app);
                }
                return 0;
            }
            if (wParam == kTimerHookHealthId) {
                const uint64_t now_ms = GetTickCount64();
                LASTINPUTINFO lii{};
                lii.cbSize = sizeof(lii);
                const uint64_t os_idle_ms = GetLastInputInfo(&lii)
                    ? static_cast<uint64_t>(static_cast<uint32_t>(GetTickCount()) - lii.dwTime)
                    : 0u;
                const bool fg_elevated = app->hook_engine.is_foreground_elevated_uipi();
                if (app->hook_engine.needs_hook_reinstall(now_ms, os_idle_ms, fg_elevated)) {
                    diag_log(L"hook_health_reinstall", static_cast<DWORD>(os_idle_ms));
                    app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                }
                return 0;
            }
            if (wParam == kTimerDesktopSwitchId) {
                KillTimer(hwnd, kTimerDesktopSwitchId);
                HDESK hdesk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
                if (hdesk) {
                    CloseDesktop(hdesk);
                    app->desktop_switch_retries = 0;
                    if (!app->hook_engine.has_pending_injected_now()) {
                        diag_log(L"desktop_switch_reinstall");
                        app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                    }
                    if (app->app_tracker.refresh_from_os()) {
                        apply_effective_app_state_to_engine(*app);
                    }
                } else if (app->desktop_switch_retries < 10) {
                    ++app->desktop_switch_retries;
                    SetTimer(hwnd, kTimerDesktopSwitchId, 500, nullptr);
                }
                return 0;
            }
            if (wParam == kTimerConflictCheckId) {
                KillTimer(hwnd, kTimerConflictCheckId);
                if (app->conflict_prompt_shown || app->config.suppress_ime_conflict_prompt) {
                    return 0;
                }
                app->conflict_prompt_shown = true;

                CompetingImeReport report = ImeConflictWin::scan_all();
                if (!report.has_conflicts()) {
                    return 0;
                }

                const LotusLang lang = lotus_lang_from_str(app->config.ui_lang.c_str());
                const std::wstring body = ImeConflictWin::format_conflict_prompt_message(report, lang);
                HWND owner = (app->settings_window.hwnd() && IsWindowVisible(app->settings_window.hwnd()))
                    ? app->settings_window.hwnd()
                    : nullptr;
                const int choice = MessageBoxW(
                    owner,
                    body.c_str(),
                    L"Lotus Key",
                    MB_YESNOCANCEL | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST
                );
                if (choice == IDYES) {
                    CompetingImeCleanupResult res = ImeConflictWin::cleanup(report);
                    const std::wstring summary = ImeConflictWin::format_cleanup_summary_message(res, lang);
                    MessageBoxW(
                        owner,
                        summary.c_str(),
                        L"Lotus Key",
                        MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST
                    );
                    app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                } else if (choice == IDCANCEL) {
                    app->config.suppress_ime_conflict_prompt = true;
                    schedule_debounced_config_save(*app, 500u);
                    if (!app->hook_engine.has_pending_injected_now()) {
                        app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                    }
                } else if (!app->hook_engine.has_pending_injected_now()) {
                    app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                }
                return 0;
            }
            break;

        case WM_HOTKEY:
            if (static_cast<int>(wParam) == kHotKeyConverterId) {
                PostMessageW(hwnd, WM_APP_OPEN_CONVERTER, 0, 0);
                return 0;
            }
            break;

        case WM_THEMECHANGED:
            lotus_theme_invalidate_win_os_cache();
            refresh_theme_tokens(*app);
            return 0;

        case WM_SETTINGCHANGE: {
            const wchar_t* area = reinterpret_cast<const wchar_t*>(lParam);
            if (is_system_theme_change_msg(msg, lParam) ||
                (area && (_wcsicmp(area, L"Accessibility") == 0 ||
                          _wcsicmp(area, L"HighContrast") == 0))) {
                lotus_theme_invalidate_win_os_cache();
                refresh_theme_tokens(*app);
            }
            return 0;
        }

        case WM_DPICHANGED:
            app->current_dpi = HIWORD(wParam);
            apply_window_app_icon(hwnd, GetModuleHandleW(nullptr), app->current_dpi, app->host_icon_big, app->host_icon_small);
            app->tray.set_dpi(app->current_dpi);
            return 0;

        case WM_APP_OPEN_QUICK_MENU: {
            app->quick_menu_requested = true;
            WinConfig effective_cfg = app->app_tracker.build_effective_config(app->config);
            app->quick_menu.show_near_caret_or_cursor(
                effective_cfg,
                app->app_theme_tokens,
                app->tray_theme_tokens,
                query_cursor_monitor_dpi(app->current_dpi)
            );
            return 0;
        }

        case WM_APP_OPEN_CONVERTER:
            app->converter_requested = true;
            app->converter_dialog.show(app->config, app->app_theme_tokens, query_cursor_monitor_dpi(app->current_dpi));
            return 0;

        case WM_APP_TSF_REG_FAILED:
            if (app->config.use_ime) {
                app->config.use_ime = false;
                app->app_tracker.apply_config(app->config);
                apply_effective_app_state_to_engine(*app);
                schedule_debounced_config_save(*app);
                sync_ui_windows_state(*app, true);
                const bool is_en = (lotus_lang_from_str(app->config.ui_lang.c_str()) == LOTUS_LANG_EN);
                const wchar_t* title = L"Lotus Key";
                const wchar_t* body = is_en
                    ? L"Could not register TSF IME (Administrator privileges may be required). Reverted to Hook mode."
                    : L"Kh\x00f4ng \x0111\x0103ng k\x00fd \x0111\x01b0\x1ee3" L"c TSF IME (c\x1ea7n quy\x1ec1n Admin). \x0110\x00e3 quay v\x1ec1 ch\x1ebf \x0111\x1ed9 Hook.";
                HWND owner = app->settings_window.hwnd();
                if (owner && IsWindowVisible(owner)) {
                    MessageBoxW(owner, body, title, MB_OK | MB_ICONWARNING);
                }
            }
            return 0;

        case WM_APP_RESTART_APP:
            if (app->inproc_msg_token == 0u || static_cast<uint32_t>(wParam) != app->inproc_msg_token) {
                return 0;
            }
            request_app_restart(*app);
            return 0;

        case WM_APP_RELOAD_CONFIG:
            if (app->inproc_msg_token == 0u || static_cast<uint32_t>(wParam) != app->inproc_msg_token) {
                return 0;
            }
            reload_app_configuration(*app, /*force_autostart_sync=*/true);
            return 0;

        case WM_APP_TOGGLE_ENABLED:
            if (app->inproc_msg_token == 0u || static_cast<uint32_t>(wParam) != app->inproc_msg_token) {
                return 0;
            }
            if (!app->app_tracker.current_state().excluded) {
                app->hook_engine.toggle_enabled();
            }
            return 0;

        case WM_APP_HOOK_TOGGLED:
            apply_manual_toggle_from_ui(*app, wParam != 0, /*apply_to_hook=*/false);
            return 0;

        case WM_APP_FOREGROUND_SYNC:
            if (app->has_pending_fg) {
                ForegroundInfo fg = std::move(app->pending_fg);
                app->has_pending_fg = false;
                if (app->app_tracker.on_foreground_changed(fg)) {
                    apply_effective_app_state_to_engine(*app);
                }
            }
            return 0;

        case WM_APP_WIN_EVENT_FG: {
            HWND target = reinterpret_cast<HWND>(lParam);
            ForegroundInfo fg = AppTracker::query_window_info(target);
            if ((fg.hwnd || !fg.exe_name.empty() || !fg.window_class.empty()) &&
                app->app_tracker.on_foreground_changed(fg)) {
                apply_effective_app_state_to_engine(*app);
            }
            return 0;
        }

        case WM_APP_UIA_STATE_UPDATED:
            if (app->app_tracker.refresh_from_os()) {
                apply_effective_app_state_to_engine(*app);
            }
            return 0;

        case WM_APP_DESKTOP_SWITCH:
            app->hook_engine.reset_word_state();
            clear_cached_uia_states();
            app->desktop_switch_retries = 0;
            SetTimer(hwnd, kTimerDesktopSwitchId, 200, nullptr);
            return 0;

        case WM_WTSSESSION_CHANGE:
            if (wParam == WTS_SESSION_LOCK) {
                app->hook_engine.reset_word_state();
                clear_cached_uia_states();
            } else if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_SESSION_LOGON ||
                       wParam == WTS_CONSOLE_CONNECT || wParam == WTS_REMOTE_CONNECT) {
                app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                app->tray.reinstall_tray_icon();
                if (app->app_tracker.refresh_from_os()) {
                    apply_effective_app_state_to_engine(*app);
                }
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                app->tray.reinstall_tray_icon();
                if (app->app_tracker.refresh_from_os()) {
                    apply_effective_app_state_to_engine(*app);
                }
            } else if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
                const auto* pbs = reinterpret_cast<const LotusPowerBroadcastSetting*>(lParam);
                if (pbs->DataLength >= sizeof(DWORD) &&
                    std::memcmp(&pbs->PowerSetting, &kGuidConsoleDisplayState, sizeof(GUID)) == 0) {
                    DWORD state = 0;
                    std::memcpy(&state, pbs->Data, sizeof(DWORD));
                    if (state == 0u) {
                        app->display_was_off = true;
                        app->hook_engine.reset_word_state();
                        clear_cached_uia_states();
                    } else if (state == 1u && app->display_was_off) {
                        app->display_was_off = false;
                        diag_log(L"display_resume_reinstall");
                        app->hook_engine.reinstall_hooks(GetModuleHandleW(nullptr));
                        app->tray.reinstall_tray_icon();
                        if (app->app_tracker.refresh_from_os()) {
                            apply_effective_app_state_to_engine(*app);
                        }
                    }
                }
            }
            return TRUE;

        case WM_APP_SHOW_SETTINGS:
        case WM_APP_ACTIVATE_EXISTING:
            app->settings_window.show(
                app->config,
                app->macros,
                app->app_theme_tokens,
                app->tray_theme_tokens,
                query_cursor_monitor_dpi(app->current_dpi)
            );
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam != FALSE) {
                app->sys_sync_notify_hwnd.store(nullptr, std::memory_order_release);
                KillTimer(hwnd, kTimerGraveQuickMenuId);
                KillTimer(hwnd, kTimerSaveConfigId);
                KillTimer(hwnd, kTimerHookHealthId);
                KillTimer(hwnd, kTimerDesktopSwitchId);
                KillTimer(hwnd, kTimerConflictCheckId);
                unregister_session_and_power_notifications(hwnd, *app);
                UnregisterHotKey(hwnd, kHotKeyConverterId);
                app->settings_window.destroy();
                app->quick_menu.destroy();
                app->converter_dialog.destroy();
                app->tray.shutdown();
                destroy_window_app_icons(app->host_icon_big, app->host_icon_small);
                app->app_tracker.unregister_win_event_hook();
                app->app_tracker.unregister_shell_hook();
                app->hook_engine.set_tsf_manager(nullptr);
                app->hook_engine.uninstall_hooks();
                app->tsf_manager.stop();
                stop_sys_sync_worker(*app);
                flush_pending_config_save(*app);
                app->sound.shutdown();
                PostQuitMessage(0);
            }
            return 0;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            app->sys_sync_notify_hwnd.store(nullptr, std::memory_order_release);
            app->hwnd = nullptr;
            KillTimer(hwnd, kTimerGraveQuickMenuId);
            KillTimer(hwnd, kTimerSaveConfigId);
            KillTimer(hwnd, kTimerHookHealthId);
            KillTimer(hwnd, kTimerDesktopSwitchId);
            KillTimer(hwnd, kTimerConflictCheckId);
            unregister_session_and_power_notifications(hwnd, *app);
            UnregisterHotKey(hwnd, kHotKeyConverterId);
            app->settings_window.destroy();
            app->quick_menu.destroy();
            app->converter_dialog.destroy();
            app->tray.shutdown();
            destroy_window_app_icons(app->host_icon_big, app->host_icon_small);
            app->app_tracker.unregister_win_event_hook();
            app->app_tracker.unregister_shell_hook();
            app->hook_engine.set_tsf_manager(nullptr);
            app->hook_engine.uninstall_hooks();
            app->tsf_manager.stop();
            stop_sys_sync_worker(*app);
            flush_pending_config_save(*app);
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

    harden_dll_search_order();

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

    ScopedComApartment com_apartment(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    enable_per_monitor_dpi_v2();
    {
        INITCOMMONCONTROLSEX icc{};
        icc.dwSize = sizeof(icc);
        icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
        InitCommonControlsEx(&icc);
    }
    init_uxtheme_dark_support(true);

    // Enforce single-instance via per-session + per-user-SID named mutex
    const std::wstring mutex_name =
        std::wstring(kSingleInstanceMutexPrefix) + TsfIpcNames::default_user_session_suffix();
    HANDLE instance_mutex = CreateMutexW(nullptr, TRUE, mutex_name.c_str());
    DWORD mutex_err = GetLastError();
    auto is_mutex_contended = [](HANDLE h, DWORD err) -> bool {
        return (h && err == ERROR_ALREADY_EXISTS) || (!h && err == ERROR_ACCESS_DENIED);
    };
    if (is_mutex_contended(instance_mutex, mutex_err) && AutostartWin::is_running_as_admin()) {
        for (int attempt = 0; attempt < 15; ++attempt) {
            if (instance_mutex) {
                CloseHandle(instance_mutex);
            }
            Sleep(100);
            instance_mutex = CreateMutexW(nullptr, TRUE, mutex_name.c_str());
            mutex_err = GetLastError();
            if (!is_mutex_contended(instance_mutex, mutex_err)) {
                break;
            }
        }
    }
    if (is_mutex_contended(instance_mutex, mutex_err)) {
        HWND existing = FindWindowW(kHiddenWindowClassName, nullptr);
        if (!existing) {
            // Brief retry in case window creation is still completing, or mutex held by elevated instance
            for (int w = 0; w < 5 && !existing; ++w) {
                Sleep(40);
                existing = FindWindowW(kHiddenWindowClassName, nullptr);
            }
        }
        if (existing) {
            if (!flag_minimized) {
                PostMessageW(existing, WM_APP_ACTIVATE_EXISTING, 0, 0);
            }
            if (instance_mutex) {
                CloseHandle(instance_mutex);
            }
            return 0;
        }
        if (mutex_err == ERROR_ACCESS_DENIED) {
            diag_log(L"single_instance_access_denied", mutex_err);
            return 0;
        }
        // If no LotusKey hidden window exists, do not let an orphan/squatted mutex block startup.
    }

    GdiplusSession gdiplus_session;

    AppContext app;
    app.instance_mutex = instance_mutex;
    app.start_minimized = flag_minimized;
    app.config_dir = WinConfigManager::default_config_dir();
    reload_app_configuration(app, /*force_autostart_sync=*/false, /*sync_autostart_on_reload=*/true);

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

    // Permit un-elevated Explorer restarts (TaskbarCreated) and second-instance activation under Admin UIPI
    allow_uipi_window_message(hwnd, WM_APP_ACTIVATE_EXISTING);
    if (app.taskbar_created_msg != 0) {
        allow_uipi_window_message(hwnd, app.taskbar_created_msg);
    }

    {
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01u; // Generic Desktop Controls
        rid.usUsage = 0x02u;     // Mouse
        rid.dwFlags = RIDEV_INPUTSINK;
        rid.hwndTarget = hwnd;
        if (!RegisterRawInputDevices(&rid, 1u, sizeof(rid))) {
            diag_log(L"raw_input_reg_failed", GetLastError());
        }
    }

    {
        UINT d = query_window_dpi(hwnd);
        if (d >= 96) app.current_dpi = d;
    }
    apply_window_app_icon(hwnd, hInstance, app.current_dpi, app.host_icon_big, app.host_icon_small);
    register_session_and_power_notifications(hwnd, app);
    SetTimer(hwnd, kTimerHookHealthId, 5000, nullptr);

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
        };
        scbs.on_macro_recording_changed = [&app](bool recording) {
            app.hook_engine.set_macro_recording_paused(recording);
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
    cbs.on_toggle_enabled = [hwnd](bool enabled) {
        PostMessageW(hwnd, WM_APP_HOOK_TOGGLED, enabled ? 1 : 0, 0);
    };
    cbs.on_foreground_changed = [&app, hwnd](const ForegroundInfo& fg) {
        if (app.syncing_foreground) return;
        app.pending_fg = fg;
        if (!app.has_pending_fg) {
            app.has_pending_fg = true;
            PostMessageW(hwnd, WM_APP_FOREGROUND_SYNC, 0, 0);
        }
    };
    app.hook_engine.set_callbacks(std::move(cbs));

    app.app_tracker.register_shell_hook(hwnd);
    app.app_tracker.register_win_event_hook(hwnd, WM_APP_WIN_EVENT_FG, WM_APP_UIA_STATE_UPDATED, WM_APP_DESKTOP_SWITCH);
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
    if (!app.tsf_manager.start()) {
        diag_log(L"tsf_manager_start_failed", GetLastError());
    }
    app.hook_engine.set_tsf_manager(&app.tsf_manager);

    if (!app.hook_engine.install_hooks(hInstance)) {
        diag_log(L"install_hooks_failed", GetLastError());
        app.hook_engine.set_tsf_manager(nullptr);
        app.tsf_manager.stop();
        UnregisterHotKey(hwnd, kHotKeyConverterId);
        app.settings_window.destroy();
        app.quick_menu.destroy();
        app.converter_dialog.destroy();
        app.tray.shutdown();
        app.app_tracker.unregister_win_event_hook();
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

    if (!app.config.suppress_ime_conflict_prompt) {
        SetTimer(hwnd, kTimerConflictCheckId, 1500, nullptr);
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
    app.app_tracker.unregister_win_event_hook();
    app.app_tracker.unregister_shell_hook();
    app.hook_engine.set_tsf_manager(nullptr);
    app.hook_engine.uninstall_hooks();
    app.tsf_manager.stop();
    stop_sys_sync_worker(app);
    app.sound.shutdown();
    if (app.instance_mutex) {
        ReleaseMutex(app.instance_mutex);
        CloseHandle(app.instance_mutex);
        app.instance_mutex = nullptr;
    }

    if (app.restart_requested) {
        std::vector<wchar_t> exe_path(MAX_PATH, L'\0');
        DWORD len = 0;
        for (;;) {
            len = GetModuleFileNameW(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));
            if (len == 0 || (len < exe_path.size() && GetLastError() != ERROR_INSUFFICIENT_BUFFER) || exe_path.size() >= 32768) {
                break;
            }
            exe_path.resize(exe_path.size() * 2, L'\0');
        }
        if (len > 0 && len < exe_path.size()) {
            std::wstring cmd = std::wstring(L"\"") + exe_path.data() + L"\" --minimized";
            std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
            cmd_buf.push_back(L'\0');
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe_path.data(), cmd_buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }

    return static_cast<int>(msg.wParam);
}
