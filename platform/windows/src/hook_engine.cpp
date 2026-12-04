#include "hook_engine.h"
#include "tsf_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace lotus::win {

HookEngine* HookEngine::s_active_instance_ = nullptr;

namespace {

std::string wide_to_utf8_local(const wchar_t* wstr, int len = -1) {
    if (!wstr || (len == 0) || (len < 0 && wstr[0] == L'\0')) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, len, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, len, &out[0], needed, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::string query_window_class_utf8(HWND hwnd) {
    if (!hwnd) return {};
    wchar_t buf[256]{};
    int len = GetClassNameW(hwnd, buf, static_cast<int>(sizeof(buf) / sizeof(buf[0])));
    if (len <= 0) return {};
    return wide_to_utf8_local(buf, len);
}

std::string query_process_basename_lower(DWORD pid) {
    if (pid == 0) return {};
    HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hproc) return {};

    wchar_t path[1024]{};
    DWORD cap = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
    std::string result;
    if (QueryFullProcessImageNameW(hproc, 0, path, &cap) && cap > 0) {
        std::string full = wide_to_utf8_local(path, static_cast<int>(cap));
        size_t slash = full.find_last_of("\\/");
        std::string base = (slash != std::string::npos) ? full.substr(slash + 1) : full;
        result = WinConfigManager::to_lower_ascii(base);
    }
    CloseHandle(hproc);
    return result;
}

bool is_pure_modifier_vk(uint32_t vk) {
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
        case VK_CAPITAL:
        case VK_NUMLOCK:
        case VK_SCROLL:
            return true;
        default:
            return false;
    }
}

bool is_navigation_or_action_vk(uint32_t vk) {
    if (vk == VK_RETURN || vk == VK_TAB || vk == VK_DELETE || vk == VK_ESCAPE) {
        return true;
    }
    if (vk >= VK_PRIOR && vk <= VK_DOWN) { // PageUp, PageDown, End, Home, Left, Up, Right, Down
        return true;
    }
    if (vk == VK_INSERT || vk == VK_SELECT || vk == VK_EXECUTE || vk == VK_SNAPSHOT) {
        return true;
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return true;
    }
    return false;
}

bool ends_with_single_trailing_codepoint(const std::string& older, const std::string& newer) {
    if (newer.size() >= older.size()) return false;
    if (older.compare(0, newer.size(), newer) != 0) return false;
    return lotus_utf8_codepoint_count(older.c_str() + newer.size()) == 1;
}

} // namespace

ForegroundInfo Win32ForegroundProvider::query_foreground() {
    ForegroundInfo info;
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) return info;

    info.hwnd = hwnd;
    info.window_class = query_window_class_utf8(hwnd);

    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    info.pid = static_cast<uint32_t>(pid);
    info.exe_name = query_process_basename_lower(pid);

    if (tid != 0) {
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) {
            info.focus_class = query_window_class_utf8(gti.hwndFocus);
            if (info.exe_name == "applicationframehost.exe") {
                DWORD focus_pid = 0;
                GetWindowThreadProcessId(gti.hwndFocus, &focus_pid);
                if (focus_pid != 0 && focus_pid != pid) {
                    info.pid = static_cast<uint32_t>(focus_pid);
                    std::string focus_exe = query_process_basename_lower(focus_pid);
                    if (!focus_exe.empty()) {
                        info.exe_name = std::move(focus_exe);
                    }
                }
            }
        }
    }
    return info;
}

HookEngine::HookEngine(IInputTransport* transport, IForegroundProvider* fg_provider)
    : sender_(transport),
      fg_provider_(fg_provider ? fg_provider : &default_fg_provider_) {
    cfg_ = WinConfigManager::default_config();
    effective_enabled_ = cfg_.enabled;
    session_ = lotuskey_create_session();
    sync_session_settings();
}

HookEngine::~HookEngine() {
    uninstall_hooks();
    if (session_) {
        lotuskey_destroy_session(session_);
        session_ = nullptr;
    }
}

void HookEngine::apply_config(const WinConfig& cfg) {
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    effective_enabled_ = cfg_.enabled;
    sync_session_settings();
    if (has_foreground_) {
        apply_foreground_context(foreground_, false);
    }
}

void HookEngine::set_macros(const LotusMacroTable& macros) {
    macros_ = macros;
}

void HookEngine::set_callbacks(HookCallbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

void HookEngine::set_foreground_provider(IForegroundProvider* provider) {
    fg_provider_ = provider ? provider : &default_fg_provider_;
}

void HookEngine::set_tsf_manager(TsfManager* tsf_manager) {
    tsf_manager_ = tsf_manager;
}

bool HookEngine::is_tsf_active_for_foreground(
    uint32_t pid,
    const std::string& exe_name,
    const std::string& window_class,
    const std::string& focus_class,
    uint64_t now_ms,
    uint32_t hwnd_low32
) const {
    if (!tsf_manager_) return false;
    return tsf_manager_->is_tsf_active_for_foreground(
        pid,
        exe_name,
        window_class,
        focus_class,
        now_ms,
        hwnd_low32
    );
}

bool HookEngine::is_tsf_active_for_foreground(uint64_t now_ms) const {
    if (!tsf_manager_) return false;
    ForegroundInfo fg = foreground_;
    if (!has_foreground_) {
        if (!fg_provider_) return false;
        fg = fg_provider_->query_foreground();
        if (!fg.hwnd && fg.exe_name.empty() && fg.window_class.empty() && fg.focus_class.empty()) {
            return false;
        }
        fg.exe_name = WinConfigManager::to_lower_ascii(fg.exe_name);
    }
    uint32_t pid = fg.pid;
    if (pid == 0 && fg.hwnd && IsWindow(fg.hwnd)) {
        DWORD p = 0;
        GetWindowThreadProcessId(fg.hwnd, &p);
        pid = static_cast<uint32_t>(p);
    }
    uint32_t hwnd_low32 = static_cast<uint32_t>(reinterpret_cast<ULONG_PTR>(fg.hwnd) & 0xFFFFFFFFu);
    return tsf_manager_->is_tsf_active_for_foreground(
        pid,
        fg.exe_name,
        fg.window_class,
        fg.focus_class,
        now_ms,
        hwnd_low32
    );
}

void HookEngine::sync_session_settings() {
    if (!session_) return;
    lotuskey_set_input_method(session_, lotus_resolve_effective_input_method(cfg_.input_method));
    lotuskey_set_grammar_profile(
        session_,
        cfg_.free_tone_marking ? LOTUSKEY_GRAMMAR_SEN_FLEX : LOTUSKEY_GRAMMAR_CLASSIC
    );
    lotuskey_set_smart_bilingual(session_, cfg_.smart_bilingual);
    lotuskey_set_modern_orthography(session_, cfg_.modern_orthography);
    lotuskey_set_quick_telex(session_, cfg_.quick_telex);
}

void HookEngine::set_enabled(bool enabled) {
    cfg_.enabled = enabled;
    effective_enabled_ = enabled;
    if (cfg_.per_app_remember && !foreground_.exe_name.empty()) {
        cfg_.per_app_states[foreground_.exe_name] = enabled;
    }
    reset_word_state();
}

bool HookEngine::toggle_enabled() {
    bool next = !effective_enabled_;
    set_enabled(next);
    if (callbacks_.on_toggle_enabled) {
        callbacks_.on_toggle_enabled(next);
    }
    return next;
}

bool HookEngine::is_composing() const {
    return session_ ? lotuskey_is_composing(session_) : false;
}

std::string HookEngine::composing_text() const {
    if (!session_) return {};
    const char* s = lotuskey_get_composing_text(session_);
    return s ? std::string(s) : std::string{};
}

std::string HookEngine::raw_text() const {
    if (raw_typed_len_ > 0) return std::string(raw_typed_, raw_typed_len_);
    if (!session_) return {};
    const char* s = lotuskey_get_raw_text(session_);
    return s ? std::string(s) : std::string{};
}

void HookEngine::reset_word_state() {
    if (session_) {
        lotuskey_reset_session(session_);
    }
    prev_composed_.clear();
    raw_typed_[0] = '\0';
    raw_typed_len_ = 0;
    off_mode_raw_[0] = '\0';
    off_mode_raw_len_ = 0;
    last_bracket_key_ = 0;
    replayed_after_backspace_ = false;
}

void HookEngine::cancel_grave_pending() {
    if (grave_pending_) {
        grave_pending_ = false;
        grave_press_time_ms_ = 0;
        if (callbacks_.on_cancel_grave_timer) {
            callbacks_.on_cancel_grave_timer();
        }
    }
}

void HookEngine::apply_foreground_context(const ForegroundInfo& fg, bool reset_buffer) {
    if (reset_buffer) {
        reset_word_state();
        cancel_grave_pending();
    }

    foreground_ = fg;
    foreground_.exe_name = WinConfigManager::to_lower_ascii(fg.exe_name);
    has_foreground_ = true;

    foreground_excluded_ = false;
    for (const auto& ex : cfg_.excluded_apps) {
        if (!ex.empty() && ex == foreground_.exe_name) {
            foreground_excluded_ = true;
            break;
        }
    }

    bool sc_browser_fix = false;
    int sc_enabled_override = -1;
    auto sc_it = cfg_.special_cases.find(foreground_.exe_name);
    if (sc_it != cfg_.special_cases.end()) {
        sc_enabled_override = sc_it->second.enabled_override;
        sc_browser_fix = sc_it->second.browser_fix;
    }

    if (sc_enabled_override == 0) {
        foreground_excluded_ = true;
    }

    bool is_browser = sc_browser_fix ||
                      InputSender::is_browser_process_name(foreground_.exe_name) ||
                      InputSender::is_browser_window_class(foreground_.window_class) ||
                      InputSender::is_browser_window_class(foreground_.focus_class);
    foreground_browser_fix_ = cfg_.ime_browser && is_browser;

    if (sc_enabled_override == 1) {
        effective_enabled_ = true;
    } else if (sc_enabled_override == 0) {
        effective_enabled_ = false;
    } else if (cfg_.per_app_remember && !foreground_.exe_name.empty()) {
        auto pa_it = cfg_.per_app_states.find(foreground_.exe_name);
        effective_enabled_ = (pa_it != cfg_.per_app_states.end()) ? pa_it->second : cfg_.enabled;
    } else {
        effective_enabled_ = cfg_.enabled;
    }
}

void HookEngine::notify_focus_changed(const ForegroundInfo& new_fg) {
    bool changed = !has_foreground_ ||
                   new_fg.hwnd != foreground_.hwnd ||
                   WinConfigManager::to_lower_ascii(new_fg.exe_name) != foreground_.exe_name ||
                   new_fg.window_class != foreground_.window_class ||
                   new_fg.focus_class != foreground_.focus_class;
    if (changed) {
        apply_foreground_context(new_fg, true);
        if (callbacks_.on_foreground_changed) {
            callbacks_.on_foreground_changed(foreground_);
        }
    }
}

void HookEngine::notify_mouse_click() {
    reset_word_state();
    cancel_grave_pending();
}

void HookEngine::refresh_foreground_if_needed() {
    if (!fg_provider_) return;
    ForegroundInfo cur = fg_provider_->query_foreground();
    if (!cur.hwnd && cur.exe_name.empty() && cur.window_class.empty() && cur.focus_class.empty()) {
        return;
    }
    notify_focus_changed(cur);
}

void HookEngine::sync_win32_modifiers_if_released() {
    auto key_is_down = [](int vk) -> bool {
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    };
    if (lctrl_down_ && !key_is_down(VK_LCONTROL)) lctrl_down_ = false;
    if (rctrl_down_ && !key_is_down(VK_RCONTROL)) rctrl_down_ = false;
    if (lshift_down_ && !key_is_down(VK_LSHIFT)) lshift_down_ = false;
    if (rshift_down_ && !key_is_down(VK_RSHIFT)) rshift_down_ = false;
    if (lalt_down_ && !key_is_down(VK_LMENU)) lalt_down_ = false;
    if (ralt_down_ && !key_is_down(VK_RMENU)) ralt_down_ = false;
    if (lwin_down_ && !key_is_down(VK_LWIN)) lwin_down_ = false;
    if (rwin_down_ && !key_is_down(VK_RWIN)) rwin_down_ = false;
}

SendOptions HookEngine::make_send_options(bool for_backspace) const {
    SendOptions opts;
    opts.browser_mitigation = for_backspace && foreground_browser_fix_;
    opts.release_left_shift = for_backspace && lshift_down_;
    opts.release_right_shift = for_backspace && rshift_down_;
    return opts;
}

std::string HookEngine::convert_to_target_charset(const char* utf8) const {
    if (!utf8 || utf8[0] == '\0') return {};
    char buf[1024]{};
    lotus_convert_charset(utf8, cfg_.charset, buf, sizeof(buf));
    return std::string(buf);
}

KeyProcessResult HookEngine::emit_or_passthrough_typing(
    const std::string& prev_conv,
    const std::string& curr_conv,
    char orig_ascii,
    bool commit_reset
) {
    std::string naive = prev_conv;
    naive.push_back(orig_ascii);

    if (curr_conv == naive) {
        if (commit_reset) {
            reset_word_state();
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    sender_.apply_diff(prev_conv, curr_conv, make_send_options(true));
    if (commit_reset) {
        reset_word_state();
    }
    return KeyProcessResult{ true, HookAction::Replaced };
}

char HookEngine::vk_to_ascii(uint32_t vk_code, bool shift, bool capslock) {
    bool upper = shift ^ capslock;
    if (vk_code >= 'A' && vk_code <= 'Z') {
        char base = static_cast<char>(vk_code);
        return upper ? base : static_cast<char>(base - 'A' + 'a');
    }
    if (vk_code >= '0' && vk_code <= '9') {
        static const char kShiftedDigits[] = ")!@#$%^&*(";
        return shift ? kShiftedDigits[vk_code - '0'] : static_cast<char>(vk_code);
    }
    if (vk_code >= VK_NUMPAD0 && vk_code <= VK_NUMPAD9) {
        return shift ? 0 : static_cast<char>('0' + (vk_code - VK_NUMPAD0));
    }

    switch (vk_code) {
        case VK_SPACE: return ' ';
        case VK_OEM_4: return shift ? '{' : '[';
        case VK_OEM_6: return shift ? '}' : ']';
        case VK_OEM_3: return shift ? '~' : '`';
        case VK_OEM_1: return shift ? ':' : ';';
        case VK_OEM_7: return shift ? '"' : '\'';
        case VK_OEM_COMMA: return shift ? '<' : ',';
        case VK_OEM_PERIOD: return shift ? '>' : '.';
        case VK_OEM_2: return shift ? '?' : '/';
        case VK_OEM_MINUS: return shift ? '_' : '-';
        case VK_OEM_PLUS: return shift ? '+' : '=';
        case VK_OEM_5: return shift ? '|' : '\\';
        case VK_MULTIPLY: return '*';
        case VK_ADD: return '+';
        case VK_SUBTRACT: return '-';
        case VK_DECIMAL: return '.';
        case VK_DIVIDE: return '/';
        default: return 0;
    }
}

bool HookEngine::check_grave_timeout(uint64_t now_ms) {
    if (!grave_pending_) return false;
    if (now_ms < grave_press_time_ms_ + kGraveDebounceMs) return false;

    grave_pending_ = false;
    grave_press_time_ms_ = 0;
    if (callbacks_.on_cancel_grave_timer) {
        callbacks_.on_cancel_grave_timer();
    }
    if (callbacks_.on_open_quick_menu) {
        callbacks_.on_open_quick_menu();
    }
    return true;
}

KeyProcessResult HookEngine::process_key_event(const KeyEvent& ev) {
    // 1. Immediately ignore LotusKey's own injected events or other LLKHF_INJECTED keystrokes
    if (ev.extra_info == LOTUSKEY_INJECTED_TAG || (ev.flags & LLKHF_INJECTED) != 0u) {
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 2. Refresh active foreground window / process context (resets buffer on window switch)
    refresh_foreground_if_needed();

    // 3. Handle modifier key transitions (Ctrl, Shift, Alt, Win, CapsLock)
    const bool is_up = ev.is_key_up || !ev.is_key_down;
    if (is_pure_modifier_vk(ev.vk_code)) {
        if (ev.vk_code == VK_LCONTROL || ev.vk_code == VK_RCONTROL || ev.vk_code == VK_CONTROL ||
            ev.vk_code == VK_LSHIFT || ev.vk_code == VK_RSHIFT || ev.vk_code == VK_SHIFT) {
            bool toggled_chord = false;
            if (is_up) {
                bool any_ctrl = lctrl_down_ || rctrl_down_;
                bool any_shift = lshift_down_ || rshift_down_;
                bool any_alt = lalt_down_ || ralt_down_;
                bool any_win = lwin_down_ || rwin_down_;
                if (any_ctrl && any_shift && !other_key_in_chord_ && !any_alt && !any_win) {
                    if (cfg_.toggle_shortcut == ToggleShortcut::CtrlShift ||
                        cfg_.toggle_shortcut == ToggleShortcut::Both) {
                        toggled_chord = true;
                    }
                }
            } else {
                // Starting a fresh Ctrl/Shift chord when no modifiers are currently held
                if (!lctrl_down_ && !rctrl_down_ && !lshift_down_ && !rshift_down_ &&
                    !lalt_down_ && !ralt_down_ && !lwin_down_ && !rwin_down_) {
                    other_key_in_chord_ = false;
                }
            }

            if (ev.vk_code == VK_LCONTROL) lctrl_down_ = !is_up;
            else if (ev.vk_code == VK_RCONTROL) rctrl_down_ = !is_up;
            else if (ev.vk_code == VK_CONTROL) { lctrl_down_ = !is_up; rctrl_down_ = !is_up; }
            else if (ev.vk_code == VK_LSHIFT) lshift_down_ = !is_up;
            else if (ev.vk_code == VK_RSHIFT) rshift_down_ = !is_up;
            else if (ev.vk_code == VK_SHIFT) { lshift_down_ = !is_up; rshift_down_ = !is_up; }

            if (!lctrl_down_ && !rctrl_down_ && !lshift_down_ && !rshift_down_) {
                other_key_in_chord_ = false;
            }

            if (toggled_chord && !foreground_excluded_) {
                toggle_enabled();
                return KeyProcessResult{ false, HookAction::ToggledEnabled };
            }
            return KeyProcessResult{ false, HookAction::Passthrough };
        }

        if (ev.vk_code == VK_LMENU) lalt_down_ = !is_up;
        else if (ev.vk_code == VK_RMENU) ralt_down_ = !is_up;
        else if (ev.vk_code == VK_MENU) { lalt_down_ = !is_up; ralt_down_ = !is_up; }
        else if (ev.vk_code == VK_LWIN) lwin_down_ = !is_up;
        else if (ev.vk_code == VK_RWIN) rwin_down_ = !is_up;
        else if (ev.vk_code == VK_CAPITAL && !is_up) capslock_on_ = !capslock_on_;

        if (!is_up && (ev.vk_code == VK_LMENU || ev.vk_code == VK_RMENU || ev.vk_code == VK_MENU ||
                       ev.vk_code == VK_LWIN || ev.vk_code == VK_RWIN)) {
            other_key_in_chord_ = true;
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    if (is_up) {
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    const bool ctrl_held = ev.ctrl_down || lctrl_down_ || rctrl_down_;
    const bool shift_held = ev.shift_down || lshift_down_ || rshift_down_;
    const bool alt_held = ev.alt_down || lalt_down_ || ralt_down_ || ((ev.flags & LLKHF_ALTDOWN) != 0u);
    const bool win_held = ev.win_down || lwin_down_ || rwin_down_;
    const bool capslock_eff = ev.capslock_on || capslock_on_;

    if (ctrl_held || shift_held || alt_held || win_held) {
        other_key_in_chord_ = true;
    }

    // 4. Excluded app check: never interfere with excluded terminals/games/tools
    if (foreground_excluded_) {
        cancel_grave_pending();
        if (is_composing()) {
            reset_word_state();
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 5. Check Grave (`) debounce state before handling new keystroke
    const bool is_unmodified_grave =
        !ctrl_held && !alt_held && !win_held && !shift_held &&
        (ev.vk_code == VK_OEM_3 || ev.char_code == '`');

    bool flushed_grave_prefix = false;
    if (grave_pending_ && !is_unmodified_grave) {
        cancel_grave_pending();
        if (!ctrl_held && !alt_held && !win_held) {
            // Emit buffered literal backtick first, and ensure any subsequent passthrough
            // is also sent via SendInput so the character never overtakes '`'.
            sender_.send_utf8_text("`");
            flushed_grave_prefix = true;
        }
    }

    const bool is_esc = (ev.vk_code == VK_ESCAPE || ev.char_code == 0x1Bu);
    const bool is_bs = (ev.vk_code == VK_BACK || ev.char_code == '\b');

    auto handle_after_grave = [&]() -> KeyProcessResult {

    // 6. Toggle hotkeys (Alt+Z, Shift+Space)
    if (alt_held && !ctrl_held && !win_held && (ev.vk_code == 'Z' || ev.char_code == 'z' || ev.char_code == 'Z')) {
        if (cfg_.toggle_shortcut == ToggleShortcut::AltZ || cfg_.toggle_shortcut == ToggleShortcut::Both) {
            toggle_enabled();
            return KeyProcessResult{ true, HookAction::ToggledEnabled };
        }
    }

    if (shift_held && !ctrl_held && !alt_held && !win_held && ev.vk_code == VK_SPACE) {
        if (cfg_.toggle_shortcut == ToggleShortcut::ShiftSpace) {
            toggle_enabled();
            return KeyProcessResult{ true, HookAction::ToggledEnabled };
        }
    }

    // 6b. Hybrid TSF delegation: when TSF actively owns the foreground Browser/UWP window,
    // pass keys directly through to TSF instead of injecting duplicate SendInput events.
    if (is_tsf_active_for_foreground(0)) {
        cancel_grave_pending();
        if (is_composing()) {
            reset_word_state();
        }
        off_mode_raw_[0] = '\0';
        off_mode_raw_len_ = 0;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 7. Modifier bypass (Ctrl, Alt, AltGr, Win) - reset composing state without altering screen
    if (ctrl_held || alt_held || win_held) {
        if (is_composing()) {
            reset_word_state();
        }
        off_mode_raw_[0] = '\0';
        off_mode_raw_len_ = 0;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 8. Word Restore key (Esc or Shift+Backspace)
    if (lotus_should_restore_word(
            cfg_.restore_key_mode,
            is_composing(),
            is_esc,
            is_bs,
            shift_held)) {
        char raw_buf[512]{};
        if (lotus_resolve_restore_raw_word(session_, raw_typed_, raw_buf, sizeof(raw_buf))) {
            std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());
            if (prev_conv != raw_buf) {
                sender_.apply_diff(prev_conv, raw_buf, make_send_options(true));
            }
        }
        reset_word_state();
        return KeyProcessResult{ true, HookAction::RestoredRaw };
    }

    // 9. Navigation & action keys (Enter, Tab, Esc, Arrows, Home/End, F1..F24)
    if (is_navigation_or_action_vk(ev.vk_code)) {
        if ((ev.vk_code == VK_RETURN || ev.vk_code == VK_TAB) && is_composing()) {
            std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());
            char raw_copy[512]{};
            std::snprintf(raw_copy, sizeof(raw_copy), "%s", raw_typed_len_ > 0 ? raw_typed_ : raw_text().c_str());

            lotuskey_commit_word(session_);
            const char* committed = lotuskey_get_last_text(session_);
            bool is_override = lotuskey_get_last_is_override(session_);
            std::string final_utf8 = committed ? committed : "";

            char expanded[512]{};
            bool macro_hit = lotus_rules_macro_expand_word(
                &macros_, cfg_.macro_enabled, cfg_.auto_capitalize_macro,
                final_utf8.c_str(), raw_copy, expanded, sizeof(expanded));
            if (macro_hit) {
                final_utf8 = expanded;
            }

            std::string final_conv = convert_to_target_charset(final_utf8.c_str());
            if ((macro_hit || is_override) && final_conv != prev_conv) {
                sender_.apply_diff(prev_conv, final_conv, make_send_options(true));
                sender_.send_virtual_key(static_cast<WORD>(ev.vk_code), false);
                reset_word_state();
                return KeyProcessResult{ true, HookAction::Replaced };
            }
        }
        if (is_composing()) {
            reset_word_state();
        }
        if (session_) {
            lotuskey_append_context(session_, "");
        }
        off_mode_raw_[0] = '\0';
        off_mode_raw_len_ = 0;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 10. Backspace handling
    if (is_bs) {
        if (is_composing()) {
            std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());
            last_bracket_key_ = 0;
            lotus_raw_buffer_pop(raw_typed_, &raw_typed_len_);

            bool replayed = false;
            bool still = lotus_backspace_composing_session(
                session_,
                lotus_is_vni_input_method(cfg_.input_method),
                &replayed
            );
            replayed_after_backspace_ = replayed;

            if (!still) {
                size_t prev_cp = lotus_utf8_codepoint_count(prev_conv.c_str());
                reset_word_state();
                if (prev_cp <= 1) {
                    return KeyProcessResult{ false, HookAction::Passthrough };
                }
                sender_.apply_diff(prev_conv, std::string{}, make_send_options(true));
                return KeyProcessResult{ true, HookAction::Replaced };
            }

            const char* curr_raw = lotuskey_get_composing_text(session_);
            std::string curr_utf8 = curr_raw ? curr_raw : "";
            std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
            prev_composed_ = curr_utf8;

            if (ends_with_single_trailing_codepoint(prev_conv, curr_conv)) {
                return KeyProcessResult{ false, HookAction::Passthrough };
            }

            sender_.apply_diff(prev_conv, curr_conv, make_send_options(true));
            return KeyProcessResult{ true, HookAction::Replaced };
        }

        if (!effective_enabled_ && off_mode_raw_len_ > 0) {
            lotus_raw_buffer_pop(off_mode_raw_, &off_mode_raw_len_);
        }
        reset_word_state();
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 11. Quick Menu backtick (`) with 220ms debounce & double-tap `` literal
    if (is_unmodified_grave && cfg_.mode_menu_key == "grave" && !is_composing()) {
        if (grave_pending_) {
            uint64_t elapsed = (ev.timestamp_ms >= grave_press_time_ms_)
                ? (ev.timestamp_ms - grave_press_time_ms_)
                : 0;
            if (elapsed < kGraveDebounceMs) {
                cancel_grave_pending();
                return KeyProcessResult{ false, HookAction::Passthrough };
            }
            // Debounce window already elapsed before timer fired: treat as fresh press
            check_grave_timeout(ev.timestamp_ms);
        }
        grave_pending_ = true;
        grave_press_time_ms_ = ev.timestamp_ms;
        if (callbacks_.on_schedule_grave_timer) {
            callbacks_.on_schedule_grave_timer(static_cast<uint32_t>(kGraveDebounceMs));
        }
        return KeyProcessResult{ true, HookAction::Consumed };
    }

    // Resolve ASCII character from explicit char_code or VK code
    char orig_ascii = 0;
    if (ev.char_code >= 32 && ev.char_code < 127) {
        orig_ascii = static_cast<char>(ev.char_code);
    } else {
        orig_ascii = vk_to_ascii(ev.vk_code, shift_held, capslock_eff);
    }

    if (orig_ascii == 0) {
        if (is_composing()) {
            reset_word_state();
        }
        off_mode_raw_[0] = '\0';
        off_mode_raw_len_ = 0;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 12. English (disabled) mode: optional macro-in-off-mode, otherwise passthrough
    if (!effective_enabled_) {
        if (cfg_.macro_enabled && cfg_.macro_in_off_mode && macros_.count > 0) {
            bool is_alnum = (orig_ascii >= 'a' && orig_ascii <= 'z') ||
                            (orig_ascii >= 'A' && orig_ascii <= 'Z') ||
                            (orig_ascii >= '0' && orig_ascii <= '9');
            if (is_alnum) {
                lotus_raw_buffer_append(off_mode_raw_, &off_mode_raw_len_, sizeof(off_mode_raw_), orig_ascii);
                return KeyProcessResult{ false, HookAction::Passthrough };
            }
            if (orig_ascii == ' ' && off_mode_raw_len_ > 0) {
                char expanded[512]{};
                if (lotus_rules_macro_lookup(&macros_, off_mode_raw_, cfg_.auto_capitalize_macro,
                                             expanded, sizeof(expanded))) {
                    size_t del_n = off_mode_raw_len_;
                    off_mode_raw_[0] = '\0';
                    off_mode_raw_len_ = 0;
                    std::string conv = convert_to_target_charset(expanded);
                    conv.push_back(' ');
                    sender_.send_text_replacement(del_n, conv, make_send_options(true));
                    return KeyProcessResult{ true, HookAction::Replaced };
                }
            }
            off_mode_raw_[0] = '\0';
            off_mode_raw_len_ = 0;
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 13. Vietnamese typing pipeline (bracket transform -> w2u -> Telex/VNI/Hybrid -> diff)
    std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());

    bool bracket_replayed = false;
    LotusBracketAction br_act = lotus_apply_bracket_transform(
        session_,
        cfg_.input_method,
        cfg_.bracket_transform,
        orig_ascii,
        &last_bracket_key_,
        &bracket_replayed
    );

    if (br_act == LOTUS_BRACKET_REVERT_COMMIT) {
        lotus_raw_buffer_pop(raw_typed_, &raw_typed_len_);
        const char* rem = lotuskey_get_composing_text(session_);
        std::string final_conv = convert_to_target_charset(rem ? rem : "");
        final_conv.push_back(orig_ascii);
        return emit_or_passthrough_typing(prev_conv, final_conv, orig_ascii, true);
    }

    if (br_act == LOTUS_BRACKET_TRANSFORMED) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false);
    }

    if (lotus_apply_initial_w_rule(session_, cfg_.input_method, cfg_.w2u, orig_ascii)) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false);
    }

    char effective_key = orig_ascii;
    bool is_word_char = false;
    lotus_prepare_typing_key(
        cfg_.input_method,
        lotuskey_get_composing_text(session_),
        is_composing(),
        orig_ascii,
        &effective_key,
        &is_word_char
    );

    if (!is_word_char) {
        if (is_composing()) {
            char raw_copy[512]{};
            std::snprintf(raw_copy, sizeof(raw_copy), "%s", raw_typed_len_ > 0 ? raw_typed_ : raw_text().c_str());

            std::string final_utf8;
            if (effective_key == '(' || effective_key == '[' || effective_key == '{') {
                lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
                const char* committed = lotuskey_get_last_text(session_);
                final_utf8 = committed ? committed : prev_composed_;
            } else {
                lotuskey_commit_word(session_);
                const char* committed = lotuskey_get_last_text(session_);
                final_utf8 = committed ? committed : prev_composed_;

                char expanded[512]{};
                if (lotus_rules_macro_expand_word(&macros_, cfg_.macro_enabled, cfg_.auto_capitalize_macro,
                                                  final_utf8.c_str(), raw_copy, expanded, sizeof(expanded))) {
                    final_utf8 = expanded;
                }
            }

            std::string final_conv = convert_to_target_charset(final_utf8.c_str());
            final_conv.push_back(orig_ascii);
            return emit_or_passthrough_typing(prev_conv, final_conv, orig_ascii, true);
        }

        lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // Prevent preedit buffer overflow on sustained key-repeat
    if (is_composing()) {
        const char* raw_chk = lotuskey_get_raw_text(session_);
        const char* comp_chk = lotuskey_get_composing_text(session_);
        if ((raw_chk && std::strlen(raw_chk) >= 48) || (comp_chk && std::strlen(comp_chk) >= 48)) {
            reset_word_state();
            prev_conv.clear();
        }
    }

    lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);

    int32_t action = LOTUSKEY_ACTION_CONSUMED;
    if (!lotus_apply_telex_pre_feed_correction(
            session_, cfg_.input_method, replayed_after_backspace_, effective_key)) {
        action = lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        lotus_apply_telex_post_feed_correction(session_, cfg_.input_method, effective_key);
    }
    replayed_after_backspace_ = false;

    if (action == LOTUSKEY_ACTION_COMMIT && !is_composing()) {
        const char* committed = lotuskey_get_last_text(session_);
        std::string curr_conv = convert_to_target_charset(committed ? committed : "");
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, true);
    }

    if (is_composing() || action == LOTUSKEY_ACTION_REPLACE || action == LOTUSKEY_ACTION_CONSUMED) {
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false);
    }

    return KeyProcessResult{ false, HookAction::Passthrough };
    };

    KeyProcessResult res = handle_after_grave();
    if (flushed_grave_prefix && !res.consume) {
        char ch = (ev.char_code >= 32 && ev.char_code < 127)
            ? static_cast<char>(ev.char_code)
            : vk_to_ascii(ev.vk_code, shift_held, capslock_eff);
        if (ch != 0) {
            sender_.send_utf8_text(std::string(1, ch));
            return KeyProcessResult{ true, HookAction::Replaced };
        }
        if (is_bs || is_navigation_or_action_vk(ev.vk_code)) {
            sender_.send_virtual_key(static_cast<WORD>(ev.vk_code), false);
            return KeyProcessResult{ true, HookAction::Consumed };
        }
    }
    return res;
}

bool HookEngine::install_hooks(HINSTANCE hinst) {
    if (kbd_hook_) return true;
    HINSTANCE mod = hinst ? hinst : GetModuleHandleW(nullptr);
    s_active_instance_ = this;

    kbd_hook_ = SetWindowsHookExW(WH_KEYBOARD_LL, low_level_keyboard_proc, mod, 0);
    if (!kbd_hook_) {
        s_active_instance_ = nullptr;
        return false;
    }

    mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, low_level_mouse_proc, mod, 0);
    return true;
}

void HookEngine::uninstall_hooks() {
    if (mouse_hook_) {
        UnhookWindowsHookEx(mouse_hook_);
        mouse_hook_ = nullptr;
    }
    if (kbd_hook_) {
        UnhookWindowsHookEx(kbd_hook_);
        kbd_hook_ = nullptr;
    }
    if (s_active_instance_ == this) {
        s_active_instance_ = nullptr;
    }
}

LRESULT CALLBACK HookEngine::low_level_keyboard_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode != HC_ACTION || !s_active_instance_) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    if (!kb) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    // Immediate bypass for LotusKey's own SendInput events and external injected events
    if (kb->dwExtraInfo == LOTUSKEY_INJECTED_TAG || (kb->flags & LLKHF_INJECTED) != 0u) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    HookEngine* self = s_active_instance_;
    self->sync_win32_modifiers_if_released();

    KeyEvent ev;
    ev.vk_code = kb->vkCode;
    ev.scan_code = kb->scanCode;
    ev.flags = kb->flags;
    ev.extra_info = kb->dwExtraInfo;
    ev.is_key_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    ev.is_key_up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
    ev.capslock_on = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
    ev.timestamp_ms = kb->time ? static_cast<uint64_t>(kb->time) : GetTickCount64();

    KeyProcessResult res = self->process_key_event(ev);
    if (res.consume) {
        return 1;
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK HookEngine::low_level_mouse_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_active_instance_) {
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN) {
            s_active_instance_->notify_mouse_click();
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace lotus::win
