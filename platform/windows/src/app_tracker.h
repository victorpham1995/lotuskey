#ifndef LOTUSKEY_WIN_APP_TRACKER_H
#define LOTUSKEY_WIN_APP_TRACKER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "hook_engine.h"
#include "lotus_engine_rules.h"
#include "win_config.h"

namespace lotus::win {

struct AppRule {
    bool force_off = false;
    bool force_vi = false;
    int input_method_override = -1; // -1 = inherit global; else LOTUS_IM_TELEX / VNI / TELEX_VNI
    bool browser_mitigation = false;
    bool uwp_mode = false;

    bool operator==(const AppRule& other) const {
        return force_off == other.force_off &&
               force_vi == other.force_vi &&
               input_method_override == other.input_method_override &&
               browser_mitigation == other.browser_mitigation &&
               uwp_mode == other.uwp_mode;
    }

    bool operator!=(const AppRule& other) const {
        return !(*this == other);
    }
};

struct AppEffectiveState {
    ForegroundInfo foreground;
    bool enabled = true;
    bool excluded = false;
    bool force_off = false;
    bool force_vi = false;
    int input_method = LOTUS_IM_TELEX;
    bool browser_mitigation = false;
    bool uwp_mode = false;
    bool from_memory = false;
    bool has_special_rule = false;
};

class AppTracker {
public:
    static constexpr size_t kDefaultMaxAppMemory = 128;

    explicit AppTracker(size_t max_app_memory = kDefaultMaxAppMemory);
    ~AppTracker();

    AppTracker(const AppTracker&) = delete;
    AppTracker& operator=(const AppTracker&) = delete;

    /// Synchronizes exclusions, special rules, per-app memory, and global defaults from WinConfig.
    void apply_config(const WinConfig& cfg);

    /// Parses and replaces special rules from a structured rule string
    /// (e.g. "discord.exe:no_telex,slack.exe:force_vi,cmd.exe:off").
    void set_special_cases_string(const std::string& spec);
    void set_special_rules(std::map<std::string, AppRule> rules);
    const std::map<std::string, AppRule>& special_rules() const { return special_rules_; }

    void set_excluded_apps(const std::vector<std::string>& apps);
    void set_per_app_remember(bool remember);
    void set_default_enabled(bool enabled);
    bool default_enabled() const { return default_enabled_; }

    void set_max_app_memory(size_t max_entries);
    size_t max_app_memory() const { return max_app_memory_; }
    size_t memory_size() const { return lru_list_.size(); }

    /// Registers/unregisters RegisterShellHookWindow(hwnd) and caches WM_SHELLHOOK.
    bool register_shell_hook(HWND hwnd);
    void unregister_shell_hook();
    bool is_shell_hook_registered() const { return registered_hwnd_ != nullptr; }
    UINT shell_hook_message() const { return shell_hook_msg_; }

    /// Registers/unregisters SetWinEventHook(EVENT_SYSTEM_FOREGROUND / EVENT_OBJECT_FOCUS / EVENT_SYSTEM_DESKTOPSWITCH) alongside SHELLHOOK.
    bool register_win_event_hook(HWND hwnd, UINT notify_msg, UINT uia_notify_msg = 0, UINT desktop_switch_notify_msg = 0);
    void unregister_win_event_hook();
    bool is_win_event_hook_registered() const { return win_event_hook_ != nullptr; }
    static constexpr UINT_PTR kFocusCoalesceTimerId = 1099;
    bool flush_pending_focus_event();
    void schedule_uia_probe(HWND root_hwnd, DWORD pid, const std::string& exe_lower);

    static bool is_window_activation_event(WPARAM wParam);

    /// Handles a WM_SHELLHOOK message; returns true if foreground/effective state updated.
    bool handle_shell_hook_message(WPARAM wParam, LPARAM lParam);

    /// Queries GetForegroundWindow() + QueryFullProcessImageNameW directly.
    bool refresh_from_os();
    static ForegroundInfo query_window_info(HWND candidate_hwnd);

    /// Deterministic foreground transition handlers (testable without live OS windows).
    bool on_foreground_changed(const ForegroundInfo& fg);
    bool on_foreground_changed(
        const std::string& exe_name,
        const std::string& window_class = std::string{},
        const std::string& focus_class = std::string{}
    );

    /// Applies an explicit user toggle (hotkey or tray) for `exe_name` (or active foreground if empty).
    /// Returns the resulting effective enabled state for that app.
    bool apply_manual_toggle(const std::string& exe_name, bool enabled);

    bool try_get_remembered_state(const std::string& exe_name, bool& out_enabled) const;
    std::map<std::string, bool> export_per_app_states() const;

    /// Pure side-effect-free evaluation of effective rules for `fg`.
    AppEffectiveState evaluate(const ForegroundInfo& fg) const;

    const AppEffectiveState& current_state() const { return current_state_; }
    const std::string& current_exe() const { return current_state_.foreground.exe_name; }
    bool has_foreground() const { return has_foreground_; }

    /// Produces a per-app-resolved WinConfig snapshot suitable for HookEngine::apply_config().
    WinConfig build_effective_config(const WinConfig& base_cfg) const;

    // Static normalization, UWP detection, and rule parsing/serialization helpers
    static std::string normalize_exe_name(const std::string& raw_name);
    static bool is_uwp_process_or_class(
        const std::string& exe_lower,
        const std::string& window_class,
        const std::string& focus_class
    );
    static bool is_transient_system_process(const std::string& exe_lower);
    static std::map<std::string, AppRule> parse_special_cases(const std::string& spec);
    static std::string serialize_special_cases(const std::map<std::string, AppRule>& rules);
    static AppRule rule_from_special_case(const AppSpecialCase& sc);
    static AppSpecialCase special_case_from_rule(const AppRule& rule);
    static std::map<std::string, AppSpecialCase> to_win_config_special_cases(
        const std::map<std::string, AppRule>& rules
    );

private:
    using LruList = std::list<std::pair<std::string, bool>>;
    using LruMap = std::unordered_map<std::string, LruList::iterator>;

    bool is_excluded_exe(const std::string& exe_lower) const;
    const AppRule* find_rule(const std::string& exe_lower) const;
    void record_memory(const std::string& exe_lower, bool enabled);
    void evict_if_needed();
    AppEffectiveState compute_and_touch(const ForegroundInfo& fg);

    size_t max_app_memory_ = kDefaultMaxAppMemory;
    bool default_enabled_ = true;
    int global_input_method_ = LOTUS_IM_TELEX;
    bool per_app_remember_ = true;
    bool ime_browser_ = true;
    bool ime_uwp_ = false;
    bool auto_disable_url_bar_ = true;

    std::unordered_set<std::string> excluded_apps_;
    std::map<std::string, AppRule> special_rules_;

    LruList lru_list_;
    LruMap lru_index_;

    bool has_foreground_ = false;
    AppEffectiveState current_state_{};

    HWND registered_hwnd_ = nullptr;
    UINT shell_hook_msg_ = 0;

    HWINEVENTHOOK win_event_hook_ = nullptr;
    HWINEVENTHOOK win_event_focus_hook_ = nullptr;
    HWINEVENTHOOK win_event_desktop_hook_ = nullptr;
    HWND win_event_hwnd_ = nullptr;
    UINT win_event_notify_msg_ = 0;
    UINT uia_notify_msg_ = 0;
    UINT desktop_switch_notify_msg_ = 0;
    HWND pending_focus_fg_ = nullptr;
    bool has_pending_focus_ = false;

    // Dedicated MTA background worker for non-blocking IUIAutomation password / URL-bar probes
    struct UiaProbeRequest {
        HWND root_hwnd = nullptr;
        DWORD pid = 0;
        std::string exe_lower;
    };
    void start_uia_worker_locked();
    void stop_uia_worker();
    void uia_worker_loop();
    std::mutex uia_mu_;
    std::condition_variable uia_cv_;
    std::thread uia_thread_;
    bool uia_stop_ = false;
    bool uia_pending_ = false;
    UiaProbeRequest uia_req_{};

    static void CALLBACK win_event_proc(
        HWINEVENTHOOK hook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD dwEventThread,
        DWORD dwmsEventTime
    );
    static AppTracker* s_win_event_instance_;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_APP_TRACKER_H
