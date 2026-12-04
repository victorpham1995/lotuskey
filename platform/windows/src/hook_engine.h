#ifndef LOTUSKEY_WIN_HOOK_ENGINE_H
#define LOTUSKEY_WIN_HOOK_ENGINE_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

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
};

class IForegroundProvider {
public:
    virtual ~IForegroundProvider() = default;
    virtual ForegroundInfo query_foreground() = 0;
};

class Win32ForegroundProvider final : public IForegroundProvider {
public:
    ForegroundInfo query_foreground() override;
};

class StaticForegroundProvider final : public IForegroundProvider {
public:
    ForegroundInfo current;
    ForegroundInfo query_foreground() override { return current; }
};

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
    uint32_t char_code = 0; // Optional explicit ASCII char for headless testing
    uint64_t timestamp_ms = 0;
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

    bool is_composing() const;
    std::string composing_text() const;
    std::string raw_text() const;
    const ForegroundInfo& current_foreground() const { return foreground_; }

    /// Installs global Win32 WH_KEYBOARD_LL and WH_MOUSE_LL hooks (returns false on failure).
    bool install_hooks(HINSTANCE hinst = nullptr);
    void uninstall_hooks();
    bool hooks_installed() const { return kbd_hook_ != nullptr; }

    /// Deterministic pure key-event processor (unit-testable without real OS hooks).
    KeyProcessResult process_key_event(const KeyEvent& ev);

    /// Called by WM_TIMER (or tests) to fire Quick Menu after 220ms backtick debounce.
    bool check_grave_timeout(uint64_t now_ms);

    /// Resets composing buffer (e.g. on focus loss, mouse click, or hotkey toggle).
    void reset_word_state();
    void notify_focus_changed(const ForegroundInfo& new_fg);
    void notify_mouse_click();

    static char vk_to_ascii(uint32_t vk_code, bool shift, bool capslock);

private:
    static LRESULT CALLBACK low_level_keyboard_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK low_level_mouse_proc(int nCode, WPARAM wParam, LPARAM lParam);
    static HookEngine* s_active_instance_;

    void sync_session_settings();
    void refresh_foreground_if_needed();
    void apply_foreground_context(const ForegroundInfo& fg, bool reset_buffer);
    void sync_win32_modifiers_if_released();
    SendOptions make_send_options(bool for_backspace) const;
    std::string convert_to_target_charset(const char* utf8) const;
    KeyProcessResult emit_or_passthrough_typing(
        const std::string& prev_conv,
        const std::string& curr_conv,
        char orig_ascii,
        bool commit_reset
    );
    void cancel_grave_pending();

    InputSender sender_;
    Win32ForegroundProvider default_fg_provider_;
    IForegroundProvider* fg_provider_ = nullptr;
    TsfManager* tsf_manager_ = nullptr;

    WinConfig cfg_;
    LotusMacroTable macros_{};
    HookCallbacks callbacks_;
    lotuskey_session_t session_ = nullptr;

    ForegroundInfo foreground_{};
    bool has_foreground_ = false;
    bool foreground_excluded_ = false;
    bool foreground_browser_fix_ = false;
    bool effective_enabled_ = true;

    HHOOK kbd_hook_ = nullptr;
    HHOOK mouse_hook_ = nullptr;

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
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_HOOK_ENGINE_H
