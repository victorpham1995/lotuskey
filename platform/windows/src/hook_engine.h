#ifndef LOTUSKEY_WIN_HOOK_ENGINE_H
#define LOTUSKEY_WIN_HOOK_ENGINE_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "input_sender.h"
#include "lotuskey.h"
#include "lotus_charset.h"
#include "lotus_engine_rules.h"
#include "win_config.h"

namespace lotus::win {

class TsfManager;

struct ForegroundInfo {
    HWND hwnd = nullptr;
    std::string exe_name;     // Lowercase executable basename, e.g. "chrome.exe"
    std::string window_class; // Top-level foreground window class
    std::string focus_class;  // Focused child/edit control class (if available)
    uint32_t pid = 0;         // Foreground window process ID (0 if unavailable)
    bool is_url_or_password_field = false; // URL bar / ES_PASSWORD edit control focused
    bool is_password_field = false;        // Unconditional password field (never bypassed by settings/overrides)
};

void resolve_uwp_child_foreground(HWND hwnd, DWORD host_pid, HWND focus_hwnd, ForegroundInfo& inout_info);

class IForegroundProvider {
public:
    virtual ~IForegroundProvider() = default;
    virtual ForegroundInfo query_foreground() = 0;
};

class Win32ForegroundProvider final : public IForegroundProvider {
public:
    ForegroundInfo query_foreground() override;
    void sync_external_foreground(const ForegroundInfo& fg);

private:
    HWND cached_hwnd_ = nullptr;
    HWND cached_focus_hwnd_ = nullptr;
    bool cached_focus_is_es_pwd_ = false;
    ForegroundInfo cached_info_{};
    bool has_cache_ = false;
    uint64_t last_probe_ms_ = 0;
};

class StaticForegroundProvider final : public IForegroundProvider {
public:
    ForegroundInfo current;
    ForegroundInfo query_foreground() override { return current; }
};

void record_cached_uia_password_state(HWND root_hwnd, bool is_password);
bool query_cached_uia_password_state(HWND root_hwnd);
void record_cached_uia_url_bar_state(HWND root_hwnd, bool is_url_bar);
bool query_cached_uia_url_bar_state(HWND root_hwnd);
void clear_cached_uia_states();
void clear_cached_uia_url_bar_state();

struct KeyEvent {
    uint32_t vk_code = 0;
    uint32_t scan_code = 0;
    uint32_t flags = 0;
    ULONG_PTR extra_info = 0;
    bool is_key_down = true;
    bool is_key_up = false;
    bool shift_down = false;
    bool ctrl_down = false;
    bool alt_down = false;
    bool win_down = false;
    bool capslock_on = false;
    bool layout_non_ascii_or_dead = false; // Dead key or non-ASCII layout output (skip US-QWERTY fallback)
    bool skip_fg_refresh = false;          // True when caller already refreshed foreground on this event
    int8_t tsf_active_hint = -1; // Prechecked TSF ownership in LL hook (-1 = unset, 0 = inactive, 1 = active)
    uint32_t char_code = 0; // Optional explicit ASCII char for headless testing
    uint64_t timestamp_ms = 0;
};

enum class LayoutResolveResult {
    MappedAscii = 0,
    DeadOrNonAscii = 1,
    Unmapped = 2
};

enum class HookAction {
    Passthrough = 0,
    Consumed = 1,
    Replaced = 2,
    RestoredRaw = 3,
    ToggledEnabled = 4,
    OpenedQuickMenu = 5
};

struct KeyProcessResult {
    bool consume = false;
    HookAction action = HookAction::Passthrough;
};

struct HookCallbacks {
    std::function<void(bool enabled)> on_toggle_enabled;
    std::function<void()> on_open_quick_menu;
    std::function<void(uint32_t delay_ms)> on_schedule_grave_timer;
    std::function<void()> on_cancel_grave_timer;
    std::function<void(const ForegroundInfo& fg)> on_foreground_changed;
};

class HookEngine {
public:
    static constexpr uint64_t kGraveDebounceMs = 220;
    static constexpr uint64_t kInjectedWatchdogMs = 250;
    static constexpr uint64_t kInjectedMaxSpanMs = 400;
    static constexpr uint64_t kHookSilentAfterOsInputMs = 2500;
    static constexpr uint64_t kOsRecentInputWindowMs = 2000;
    static constexpr uint64_t kPeriodicIdleRefreshIntervalMs = 600000;
    static constexpr uint64_t kPeriodicIdleMinUserIdleMs = 3000;
    static constexpr uint64_t kHookReinstallCooldownMs = 3000;

    HookEngine(
        IInputTransport* transport = nullptr,
        IForegroundProvider* fg_provider = nullptr
    );
    ~HookEngine();

    HookEngine(const HookEngine&) = delete;
    HookEngine& operator=(const HookEngine&) = delete;

    void apply_config(const WinConfig& cfg);
    void set_macros(const LotusMacroTable& macros);
    void set_callbacks(HookCallbacks callbacks);
    void set_foreground_provider(IForegroundProvider* provider);
    void set_tsf_manager(TsfManager* tsf_manager);
    TsfManager* tsf_manager() const { return tsf_manager_; }

    bool is_tsf_active_for_foreground(
        uint32_t pid,
        const std::string& exe_name,
        const std::string& window_class,
        const std::string& focus_class = std::string{},
        uint64_t now_ms = 0,
        uint32_t hwnd_low32 = 0
    ) const;
    bool is_tsf_active_for_foreground(uint64_t now_ms = 0) const;

    const WinConfig& config() const { return cfg_; }
    WinConfig& mutable_config() { return cfg_; }
    const LotusMacroTable& macros() const { return macros_; }
    InputSender& sender() { return sender_; }

    bool is_enabled() const { return effective_enabled_; }
    void set_enabled(bool enabled);
    bool toggle_enabled();
    void set_macro_recording_paused(bool paused);
    bool is_macro_recording_paused() const;

    bool is_composing() const;
    std::string composing_text() const;
    std::string raw_text() const;
    const ForegroundInfo& current_foreground() const { return foreground_; }
    size_t pending_injected_events() const { return pending_injected_events_; }
    bool has_pending_injected_now() const { return has_pending_injected(GetTickCount64()); }
    uint64_t last_hook_event_ms() const { return last_hook_event_ms_; }
    bool lctrl_down() const { return lctrl_down_; }
    bool lshift_down() const { return lshift_down_; }

    /// Installs global Win32 WH_KEYBOARD_LL hook (returns false on failure).
    bool install_hooks(HINSTANCE hinst = nullptr);
    void uninstall_hooks();
    bool reinstall_hooks(HINSTANCE hinst = nullptr);
    bool hooks_installed() const { return kbd_hook_ != nullptr; }
    void note_mouse_activity(uint64_t now_ms = 0);
    void note_hook_event_seen(uint64_t now_ms = 0);
    bool is_foreground_elevated_uipi() const;
    bool is_hook_silently_evicted(uint64_t now_ms, uint64_t os_idle_ms, bool fg_elevated = false) const;
    bool should_periodic_idle_refresh(uint64_t now_ms, uint64_t os_idle_ms) const;
    bool needs_hook_reinstall(uint64_t now_ms, uint64_t os_idle_ms, bool fg_elevated = false) const;

    /// Deterministic pure key-event processor (unit-testable without real OS hooks).
    KeyProcessResult process_key_event(const KeyEvent& ev);

    /// Called by WM_TIMER (or tests) to fire Quick Menu after 220ms backtick debounce.
    bool check_grave_timeout(uint64_t now_ms);

    /// Resets composing buffer (e.g. on focus loss, mouse click, or hotkey toggle).
    void reset_word_state();
    void notify_focus_changed(const ForegroundInfo& new_fg);
    void notify_mouse_click();
    void notify_mouse_wheel();

    static char vk_to_ascii(uint32_t vk_code, bool shift, bool capslock);
    static LayoutResolveResult resolve_vk_layout(
        uint32_t vk_code,
        uint32_t scan_code,
        bool shift,
        bool capslock,
        bool numlock,
        HWND fg_hwnd,
        char& out_ascii
    );
    static char resolve_vk_to_ascii_layout(
        uint32_t vk_code,
        uint32_t scan_code,
        bool shift,
        bool capslock,
        HWND fg_hwnd
    );

private:
    static LRESULT CALLBACK low_level_keyboard_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static HookEngine* s_active_instance_;

    void sync_session_settings();
    void refresh_foreground_if_needed();
    void apply_foreground_context(const ForegroundInfo& fg, bool reset_buffer);
    void sync_win32_modifiers_if_released(uint32_t current_vk = 0, bool is_key_up = false);
    bool has_pending_injected(uint64_t now_ms) const;
    void note_injected_event_observed();
    void record_sent_inputs(uint64_t now_ms);
    bool send_tracked_diff(
        const std::string& prev_conv,
        const std::string& curr_conv,
        const SendOptions& opts,
        uint64_t now_ms
    );
    bool send_tracked_replacement(
        size_t bs_count,
        const std::string& append_utf8,
        const SendOptions& opts,
        uint64_t now_ms
    );
    bool send_tracked_utf8(const std::string& utf8, uint64_t now_ms);
    bool send_tracked_vk(WORD vk, bool extended, uint64_t now_ms);
    SendOptions make_send_options(bool for_backspace) const;
    std::string convert_to_target_charset(const char* utf8) const;
    KeyProcessResult emit_or_passthrough_typing(
        const std::string& prev_conv,
        const std::string& curr_conv,
        char orig_ascii,
        bool commit_reset,
        uint64_t now_ms
    );
    void cancel_grave_pending();

    InputSender sender_;
    Win32ForegroundProvider default_fg_provider_;
    IForegroundProvider* fg_provider_ = nullptr;
    TsfManager* tsf_manager_ = nullptr;

    WinConfig cfg_;
    LotusMacroTable macros_{};
    std::atomic<bool> macro_recording_paused_{ false };
    HookCallbacks callbacks_;
    lotuskey_session_t session_ = nullptr;

    ForegroundInfo foreground_{};
    bool has_foreground_ = false;
    bool foreground_excluded_ = false;
    bool foreground_browser_fix_ = false;
    bool effective_enabled_ = true;
    int effective_input_method_ = LOTUS_IM_TELEX;
    mutable DWORD last_uipi_pid_ = 0;
    mutable bool last_uipi_elevated_ = false;

    HHOOK kbd_hook_ = nullptr;

    // Physical modifier tracking (independent left/right tracking prevents stuck keys)
    bool lctrl_down_ = false;
    bool rctrl_down_ = false;
    bool lshift_down_ = false;
    bool rshift_down_ = false;
    bool lalt_down_ = false;
    bool ralt_down_ = false;
    bool lwin_down_ = false;
    bool rwin_down_ = false;
    bool capslock_on_ = false;
    bool other_key_in_chord_ = false;

    // Composition tracking
    std::string prev_composed_;
    char raw_typed_[512]{};
    size_t raw_typed_len_ = 0;
    char off_mode_raw_[512]{};
    size_t off_mode_raw_len_ = 0;
    char last_bracket_key_ = 0;
    bool replayed_after_backspace_ = false;

    // Grave (`) Quick Menu debounce state
    bool grave_pending_ = false;
    uint64_t grave_press_time_ms_ = 0;

    // In-flight SendInput FIFO serialization tracking
    size_t pending_injected_events_ = 0;
    uint64_t first_pending_inject_ms_ = 0;
    uint64_t last_inject_time_ms_ = 0;
    uint64_t last_hook_event_ms_ = 0;
    uint64_t last_fg_refresh_ms_ = 0;
    uint64_t last_mouse_activity_ms_ = 0;
    uint64_t hook_installed_at_ms_ = 0;
    uint64_t last_hook_reinstall_ms_ = 0;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_HOOK_ENGINE_H
