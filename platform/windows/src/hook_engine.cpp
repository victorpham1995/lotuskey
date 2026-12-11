#include "hook_engine.h"
#include "tsf_manager.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace lotus::win {

HookEngine* HookEngine::s_active_instance_ = nullptr;

namespace {

std::atomic<HWND> g_uia_pwd_hwnd{ nullptr };
std::atomic<bool> g_uia_pwd_flag{ false };
std::atomic<HWND> g_uia_url_hwnd{ nullptr };
std::atomic<bool> g_uia_url_flag{ false };

std::string stem_if_exe_lower(const std::string& exe_lower) {
    if (exe_lower.size() > 4 && exe_lower.compare(exe_lower.size() - 4, 4, ".exe") == 0) {
        return exe_lower.substr(0, exe_lower.size() - 4);
    }
    return exe_lower;
}

bool matches_exe_or_stem(const std::string& pattern_raw, const std::string& exe_lower) {
    if (pattern_raw.empty() || exe_lower.empty()) return false;
    std::string p = WinConfigManager::to_lower_ascii(pattern_raw);
    return p == exe_lower || stem_if_exe_lower(p) == stem_if_exe_lower(exe_lower);
}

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

struct HookUwpChildSearch {
    DWORD parent_pid = 0;
    DWORD fallback_pid = 0;
    std::string fallback_exe;
    std::string fallback_class;
    DWORD child_pid = 0;
    std::string child_exe;
    std::string child_class;
};

BOOL CALLBACK hook_enum_uwp_child_proc(HWND child, LPARAM lParam) {
    auto* ctx = reinterpret_cast<HookUwpChildSearch*>(lParam);
    if (!ctx) return FALSE;
    DWORD child_pid = 0;
    GetWindowThreadProcessId(child, &child_pid);
    if (child_pid != 0 && child_pid != ctx->parent_pid) {
        std::string cls = query_window_class_utf8(child);
        std::string exe = query_process_basename_lower(child_pid);
        if (!exe.empty()) {
            if (cls == "Windows.UI.Core.CoreWindow") {
                ctx->child_pid = child_pid;
                ctx->child_exe = std::move(exe);
                ctx->child_class = std::move(cls);
                return FALSE;
            }
            if (ctx->fallback_pid == 0) {
                ctx->fallback_pid = child_pid;
                ctx->fallback_exe = std::move(exe);
                ctx->fallback_class = std::move(cls);
            }
        }
    }
    return TRUE;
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

bool is_browser_content_focus_class(const std::string& focus_class) {
    return focus_class == "Chrome_RenderWidgetHostHWND" ||
           focus_class == "MozillaContentWindowClass" ||
           focus_class == "MozillaCompositorWindowClass";
}

} // namespace

void record_cached_uia_password_state(HWND root_hwnd, bool is_password) {
    g_uia_pwd_flag.store(is_password, std::memory_order_release);
    g_uia_pwd_hwnd.store(root_hwnd, std::memory_order_release);
}

bool query_cached_uia_password_state(HWND root_hwnd) {
    if (!root_hwnd) return false;
    return g_uia_pwd_hwnd.load(std::memory_order_acquire) == root_hwnd &&
           g_uia_pwd_flag.load(std::memory_order_acquire);
}

void record_cached_uia_url_bar_state(HWND root_hwnd, bool is_url_bar) {
    g_uia_url_flag.store(is_url_bar, std::memory_order_release);
    g_uia_url_hwnd.store(root_hwnd, std::memory_order_release);
}

bool query_cached_uia_url_bar_state(HWND root_hwnd) {
    if (!root_hwnd) return false;
    return g_uia_url_hwnd.load(std::memory_order_acquire) == root_hwnd &&
           g_uia_url_flag.load(std::memory_order_acquire);
}

void clear_cached_uia_states() {
    g_uia_pwd_flag.store(false, std::memory_order_release);
    g_uia_pwd_hwnd.store(nullptr, std::memory_order_release);
    g_uia_url_flag.store(false, std::memory_order_release);
    g_uia_url_hwnd.store(nullptr, std::memory_order_release);
}

void clear_cached_uia_url_bar_state() {
    g_uia_url_flag.store(false, std::memory_order_release);
    g_uia_url_hwnd.store(nullptr, std::memory_order_release);
}

void Win32ForegroundProvider::sync_external_foreground(const ForegroundInfo& fg) {
    if (!fg.hwnd) return;
    cached_hwnd_ = fg.hwnd;
    cached_info_ = fg;
    cached_info_.exe_name = WinConfigManager::to_lower_ascii(fg.exe_name);
    has_cache_ = true;
    last_probe_ms_ = GetTickCount64();
    DWORD tid = GetWindowThreadProcessId(fg.hwnd, nullptr);
    cached_focus_hwnd_ = nullptr;
    cached_focus_is_es_pwd_ = false;
    if (tid != 0) {
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) {
            cached_focus_hwnd_ = gti.hwndFocus;
            LONG_PTR style = GetWindowLongPtrW(gti.hwndFocus, GWL_STYLE);
            cached_focus_is_es_pwd_ = ((style & ES_PASSWORD) != 0);
        }
    }
}

ForegroundInfo Win32ForegroundProvider::query_foreground() {
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) {
        cached_hwnd_ = nullptr;
        cached_focus_hwnd_ = nullptr;
        cached_focus_is_es_pwd_ = false;
        cached_info_ = ForegroundInfo{};
        has_cache_ = false;
        return cached_info_;
    }

    const uint64_t now = GetTickCount64();
    if (has_cache_ && hwnd == cached_hwnd_) {
        const uint64_t min_interval = 250u;
        if (now >= last_probe_ms_ && (now - last_probe_ms_) < min_interval) {
            const bool uia_pwd = query_cached_uia_password_state(hwnd);
            const bool uia_url = !is_browser_content_focus_class(cached_info_.focus_class) &&
                                 query_cached_uia_url_bar_state(hwnd);
            const bool pwd_now = cached_focus_is_es_pwd_ || uia_pwd;
            cached_info_.is_password_field = pwd_now;
            cached_info_.is_url_or_password_field =
                pwd_now || uia_url || InputSender::is_url_bar_focus_class(cached_info_.focus_class);
            return cached_info_;
        }
        last_probe_ms_ = now;
        if (cached_info_.exe_name != "applicationframehost.exe") {
            DWORD tid = GetWindowThreadProcessId(hwnd, nullptr);
            if (tid != 0) {
                GUITHREADINFO gti{};
                gti.cbSize = sizeof(gti);
                if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus != cached_focus_hwnd_) {
                    cached_focus_hwnd_ = gti.hwndFocus;
                    if (gti.hwndFocus) {
                        cached_info_.focus_class = query_window_class_utf8(gti.hwndFocus);
                        LONG_PTR style = GetWindowLongPtrW(gti.hwndFocus, GWL_STYLE);
                        cached_focus_is_es_pwd_ = ((style & ES_PASSWORD) != 0);
                    } else {
                        cached_info_.focus_class.clear();
                        cached_focus_is_es_pwd_ = false;
                    }
                }
            }
            const bool uia_pwd = query_cached_uia_password_state(hwnd);
            const bool uia_url = !is_browser_content_focus_class(cached_info_.focus_class) &&
                                 query_cached_uia_url_bar_state(hwnd);
            const bool pwd_now = cached_focus_is_es_pwd_ || uia_pwd;
            cached_info_.is_password_field = pwd_now;
            cached_info_.is_url_or_password_field =
                pwd_now || uia_url || InputSender::is_url_bar_focus_class(cached_info_.focus_class);
            return cached_info_;
        }
    }
    last_probe_ms_ = now;

    ForegroundInfo info;
    info.hwnd = hwnd;
    info.window_class = query_window_class_utf8(hwnd);

    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    info.pid = static_cast<uint32_t>(pid);
    info.exe_name = query_process_basename_lower(pid);

    HWND focus_hwnd = nullptr;
    bool es_pwd = false;
    if (tid != 0) {
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) {
            focus_hwnd = gti.hwndFocus;
            info.focus_class = query_window_class_utf8(gti.hwndFocus);
            LONG_PTR style = GetWindowLongPtrW(gti.hwndFocus, GWL_STYLE);
            es_pwd = ((style & ES_PASSWORD) != 0);
        }
    }
    if (info.exe_name == "applicationframehost.exe") {
        resolve_uwp_child_foreground(hwnd, pid, focus_hwnd, info);
    }
    const bool uia_pwd = query_cached_uia_password_state(hwnd);
    const bool uia_url = !is_browser_content_focus_class(info.focus_class) &&
                         query_cached_uia_url_bar_state(hwnd);
    info.is_password_field = es_pwd || uia_pwd;
    info.is_url_or_password_field =
        info.is_password_field || uia_url || InputSender::is_url_bar_focus_class(info.focus_class);

    cached_hwnd_ = hwnd;
    cached_focus_hwnd_ = focus_hwnd;
    cached_focus_is_es_pwd_ = es_pwd;
    cached_info_ = info;
    has_cache_ = true;
    return cached_info_;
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
    SecureZeroMemory(raw_typed_, sizeof(raw_typed_));
    raw_typed_len_ = 0;
    SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
    off_mode_raw_len_ = 0;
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
    lotus_macro_table_rebuild_index(&macros_);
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
    effective_input_method_ = cfg_.input_method;
    lotuskey_set_input_method(session_, lotus_resolve_effective_input_method(effective_input_method_));
    lotuskey_set_grammar_profile(
        session_,
        cfg_.free_tone_marking ? LOTUSKEY_GRAMMAR_SEN_FLEX : LOTUSKEY_GRAMMAR_CLASSIC
    );
    lotuskey_set_smart_bilingual(session_, cfg_.smart_bilingual);
    lotuskey_set_modern_orthography(session_, cfg_.modern_orthography);
    // Quick Telex is handled deterministically by lotus_apply_quick_telex() in core/lotus_engine_rules.c
    lotuskey_set_quick_telex(session_, false);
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

void HookEngine::set_macro_recording_paused(bool paused) {
    macro_recording_paused_.store(paused, std::memory_order_release);
}

bool HookEngine::is_macro_recording_paused() const {
    return macro_recording_paused_.load(std::memory_order_acquire);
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
    SecureZeroMemory(raw_typed_, sizeof(raw_typed_));
    raw_typed_len_ = 0;
    SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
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
        if (matches_exe_or_stem(ex, foreground_.exe_name)) {
            foreground_excluded_ = true;
            break;
        }
    }

    bool sc_browser_fix = false;
    int sc_enabled_override = -1;
    int sc_im_override = -1;
    auto find_sc = [&](const std::string& exe_lower) -> const AppSpecialCase* {
        if (exe_lower.empty()) return nullptr;
        auto it = cfg_.special_cases.find(exe_lower);
        if (it != cfg_.special_cases.end()) return &it->second;
        std::string stem = stem_if_exe_lower(exe_lower);
        if (stem != exe_lower) {
            it = cfg_.special_cases.find(stem);
            if (it != cfg_.special_cases.end()) return &it->second;
        } else {
            it = cfg_.special_cases.find(stem + ".exe");
            if (it != cfg_.special_cases.end()) return &it->second;
        }
        return nullptr;
    };
    if (const AppSpecialCase* sc = find_sc(foreground_.exe_name)) {
        sc_enabled_override = sc->enabled_override;
        sc_browser_fix = sc->browser_fix;
        sc_im_override = sc->input_method_override;
    }

    int target_im = (sc_im_override >= LOTUS_IM_TELEX && sc_im_override <= LOTUS_IM_TELEX_VNI)
        ? sc_im_override
        : cfg_.input_method;
    if (target_im != effective_input_method_) {
        effective_input_method_ = target_im;
        if (session_) {
            lotuskey_set_input_method(session_, lotus_resolve_effective_input_method(effective_input_method_));
        }
    }

    if (sc_enabled_override == 0) {
        foreground_excluded_ = true;
    }

    const bool is_content_focus = is_browser_content_focus_class(foreground_.focus_class);
    if (is_content_focus && foreground_.hwnd && query_cached_uia_url_bar_state(foreground_.hwnd)) {
        clear_cached_uia_url_bar_state();
    }
    const bool uia_url_bar = !is_content_focus && foreground_.hwnd && query_cached_uia_url_bar_state(foreground_.hwnd);
    bool is_browser_focus = sc_browser_fix ||
                            InputSender::is_browser_window_class(foreground_.focus_class) ||
                            (!is_content_focus &&
                             (uia_url_bar || InputSender::is_browser_window_class(foreground_.window_class)));
    foreground_browser_fix_ = is_browser_focus && (sc_browser_fix || cfg_.ime_browser);

    const bool password_bypass = foreground_.is_password_field;
    const bool url_bar_bypass = cfg_.auto_disable_url_bar &&
                                !is_content_focus &&
                                (foreground_.is_url_or_password_field ||
                                 uia_url_bar ||
                                 InputSender::is_url_bar_focus_class(foreground_.focus_class));

    if (foreground_excluded_) {
        effective_enabled_ = false;
    } else if (password_bypass) {
        effective_enabled_ = false;
    } else if (url_bar_bypass && sc_enabled_override != 1) {
        effective_enabled_ = false;
    } else if (sc_enabled_override == 1) {
        effective_enabled_ = true;
    } else if (sc_enabled_override == 0) {
        effective_enabled_ = false;
    } else if (cfg_.per_app_remember && !foreground_.exe_name.empty()) {
        auto pa_it = cfg_.per_app_states.find(foreground_.exe_name);
        if (pa_it == cfg_.per_app_states.end()) {
            std::string stem = stem_if_exe_lower(foreground_.exe_name);
            if (stem != foreground_.exe_name) {
                pa_it = cfg_.per_app_states.find(stem);
            } else {
                pa_it = cfg_.per_app_states.find(stem + ".exe");
            }
        }
        effective_enabled_ = (pa_it != cfg_.per_app_states.end()) ? pa_it->second : cfg_.enabled;
    } else {
        effective_enabled_ = cfg_.enabled;
    }
}

void HookEngine::notify_focus_changed(const ForegroundInfo& new_fg) {
    bool focus_class_changed =
        !new_fg.focus_class.empty() &&
        !foreground_.focus_class.empty() &&
        new_fg.focus_class != foreground_.focus_class;
    bool changed = !has_foreground_ ||
                   new_fg.hwnd != foreground_.hwnd ||
                   new_fg.pid != foreground_.pid ||
                   WinConfigManager::to_lower_ascii(new_fg.exe_name) != foreground_.exe_name ||
                   new_fg.window_class != foreground_.window_class ||
                   new_fg.is_password_field != foreground_.is_password_field ||
                   new_fg.is_url_or_password_field != foreground_.is_url_or_password_field ||
                   focus_class_changed;
    if (changed) {
        apply_foreground_context(new_fg, true);
        if (fg_provider_ == &default_fg_provider_) {
            default_fg_provider_.sync_external_foreground(foreground_);
        }
        if (callbacks_.on_foreground_changed) {
            callbacks_.on_foreground_changed(foreground_);
        }
    } else if (foreground_.focus_class.empty() && !new_fg.focus_class.empty()) {
        foreground_.focus_class = new_fg.focus_class;
    }
}

void HookEngine::notify_mouse_click() {
    if (lctrl_down_ || rctrl_down_ || lshift_down_ || rshift_down_) {
        other_key_in_chord_ = true;
    }
    reset_word_state();
    cancel_grave_pending();
    clear_cached_uia_url_bar_state();
    if (has_foreground_ && !foreground_.is_password_field && foreground_.is_url_or_password_field) {
        foreground_.is_url_or_password_field = InputSender::is_url_bar_focus_class(foreground_.focus_class);
        apply_foreground_context(foreground_, false);
        if (fg_provider_ == &default_fg_provider_) {
            default_fg_provider_.sync_external_foreground(foreground_);
        }
    }
}

void HookEngine::notify_mouse_wheel() {
    if (lctrl_down_ || rctrl_down_ || lshift_down_ || rshift_down_) {
        other_key_in_chord_ = true;
    }
}

void HookEngine::refresh_foreground_if_needed() {
    if (!fg_provider_) return;
    if (fg_provider_ == &default_fg_provider_ && has_foreground_) {
        const uint64_t now = GetTickCount64();
        if (now >= last_fg_refresh_ms_ && (now - last_fg_refresh_ms_) < 150u &&
            GetForegroundWindow() == foreground_.hwnd) {
            return;
        }
        last_fg_refresh_ms_ = now;
    }
    ForegroundInfo cur = fg_provider_->query_foreground();
    if (!cur.hwnd && cur.exe_name.empty() && cur.window_class.empty() && cur.focus_class.empty()) {
        return;
    }
    notify_focus_changed(cur);
}

void HookEngine::sync_win32_modifiers_if_released(uint32_t current_vk, bool is_key_up) {
    auto key_is_down = [](int vk) -> bool {
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    };
    const bool skip_lctrl = is_key_up && (current_vk == VK_LCONTROL || current_vk == VK_CONTROL);
    const bool skip_rctrl = is_key_up && (current_vk == VK_RCONTROL || current_vk == VK_CONTROL);
    const bool skip_lshift = is_key_up && (current_vk == VK_LSHIFT || current_vk == VK_SHIFT);
    const bool skip_rshift = is_key_up && (current_vk == VK_RSHIFT || current_vk == VK_SHIFT);
    const bool skip_lalt = is_key_up && (current_vk == VK_LMENU || current_vk == VK_MENU);
    const bool skip_ralt = is_key_up && (current_vk == VK_RMENU || current_vk == VK_MENU);
    const bool skip_lwin = is_key_up && (current_vk == VK_LWIN);
    const bool skip_rwin = is_key_up && (current_vk == VK_RWIN);

    if (lctrl_down_ && !skip_lctrl && !key_is_down(VK_LCONTROL)) lctrl_down_ = false;
    if (rctrl_down_ && !skip_rctrl && !key_is_down(VK_RCONTROL)) rctrl_down_ = false;
    if (lshift_down_ && !skip_lshift && !key_is_down(VK_LSHIFT)) lshift_down_ = false;
    if (rshift_down_ && !skip_rshift && !key_is_down(VK_RSHIFT)) rshift_down_ = false;
    if (lalt_down_ && !skip_lalt && !key_is_down(VK_LMENU)) lalt_down_ = false;
    if (ralt_down_ && !skip_ralt && !key_is_down(VK_RMENU)) ralt_down_ = false;
    if (lwin_down_ && !skip_lwin && !key_is_down(VK_LWIN)) lwin_down_ = false;
    if (rwin_down_ && !skip_rwin && !key_is_down(VK_RWIN)) rwin_down_ = false;
}

bool HookEngine::has_pending_injected(uint64_t now_ms) const {
    if (pending_injected_events_ == 0) {
        return false;
    }
    if (now_ms > 0 && last_inject_time_ms_ > 0 &&
        now_ms >= last_inject_time_ms_ &&
        (now_ms - last_inject_time_ms_) >= kInjectedWatchdogMs) {
        return false;
    }
    if (now_ms > 0 && first_pending_inject_ms_ > 0 &&
        now_ms >= first_pending_inject_ms_ &&
        (now_ms - first_pending_inject_ms_) >= kInjectedMaxSpanMs) {
        return false;
    }
    return true;
}

void HookEngine::note_injected_event_observed() {
    if (pending_injected_events_ > 0) {
        --pending_injected_events_;
        if (pending_injected_events_ == 0) {
            first_pending_inject_ms_ = 0;
            last_inject_time_ms_ = 0;
        }
    }
}

static bool is_pid_elevated_uipi(DWORD target_pid, DWORD& cached_pid, bool& cached_elevated) {
    if (target_pid == 0) return false;
    if (target_pid == cached_pid) return cached_elevated;

    static DWORD s_self_il = []() -> DWORD {
        DWORD self_il = SECURITY_MANDATORY_MEDIUM_RID;
        HANDLE tok = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
            BYTE buf[128]{};
            DWORD needed = 0;
            if (GetTokenInformation(tok, TokenIntegrityLevel, buf, sizeof(buf), &needed)) {
                auto* til = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buf);
                if (til->Label.Sid) {
                    DWORD cnt = *GetSidSubAuthorityCount(til->Label.Sid);
                    if (cnt > 0) {
                        self_il = *GetSidSubAuthority(til->Label.Sid, cnt - 1);
                    }
                }
            }
            CloseHandle(tok);
        }
        return self_il;
    }();

    bool elevated = false;
    HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, target_pid);
    if (!hproc) {
        if (GetLastError() == ERROR_ACCESS_DENIED) {
            elevated = true;
        }
    } else {
        HANDLE tok = nullptr;
        if (!OpenProcessToken(hproc, TOKEN_QUERY, &tok)) {
            if (GetLastError() == ERROR_ACCESS_DENIED) {
                elevated = true;
            }
        } else {
            BYTE buf[128]{};
            DWORD needed = 0;
            if (GetTokenInformation(tok, TokenIntegrityLevel, buf, sizeof(buf), &needed)) {
                auto* til = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buf);
                if (til->Label.Sid) {
                    DWORD cnt = *GetSidSubAuthorityCount(til->Label.Sid);
                    if (cnt > 0) {
                        DWORD target_il = *GetSidSubAuthority(til->Label.Sid, cnt - 1);
                        elevated = (target_il > s_self_il);
                    }
                }
            }
            CloseHandle(tok);
        }
        CloseHandle(hproc);
    }
    cached_pid = target_pid;
    cached_elevated = elevated;
    return elevated;
}

void resolve_uwp_child_foreground(HWND hwnd, DWORD host_pid, HWND focus_hwnd, ForegroundInfo& inout_info) {
    if (!hwnd || inout_info.exe_name != "applicationframehost.exe") {
        return;
    }
    if (focus_hwnd && IsWindow(focus_hwnd)) {
        DWORD focus_pid = 0;
        GetWindowThreadProcessId(focus_hwnd, &focus_pid);
        if (focus_pid != 0 && focus_pid != host_pid) {
            std::string focus_exe = query_process_basename_lower(focus_pid);
            if (!focus_exe.empty()) {
                inout_info.pid = static_cast<uint32_t>(focus_pid);
                inout_info.exe_name = std::move(focus_exe);
                if (inout_info.focus_class.empty()) {
                    inout_info.focus_class = query_window_class_utf8(focus_hwnd);
                }
                return;
            }
        }
    }
    HookUwpChildSearch search;
    search.parent_pid = host_pid;
    EnumChildWindows(hwnd, hook_enum_uwp_child_proc, reinterpret_cast<LPARAM>(&search));
    DWORD chosen_pid = search.child_pid != 0 ? search.child_pid : search.fallback_pid;
    std::string& chosen_exe = !search.child_exe.empty() ? search.child_exe : search.fallback_exe;
    std::string& chosen_cls = !search.child_class.empty() ? search.child_class : search.fallback_class;
    if (chosen_pid != 0) {
        inout_info.pid = static_cast<uint32_t>(chosen_pid);
    }
    if (!chosen_exe.empty()) {
        inout_info.exe_name = std::move(chosen_exe);
    }
    if (inout_info.focus_class.empty() && !chosen_cls.empty()) {
        inout_info.focus_class = std::move(chosen_cls);
    }
}

void HookEngine::record_sent_inputs(uint64_t now_ms) {
    size_t sent = sender_.last_sent_input_count();
    if (sent == 0) return;

    uint64_t ts = (now_ms != 0) ? now_ms : GetTickCount64();
    if (pending_injected_events_ == 0 || !has_pending_injected(ts)) {
        pending_injected_events_ = 0;
        first_pending_inject_ms_ = ts;
    }
    pending_injected_events_ += sent;
    last_inject_time_ms_ = ts;
}

bool HookEngine::send_tracked_diff(
    const std::string& prev_conv,
    const std::string& curr_conv,
    const SendOptions& opts,
    uint64_t now_ms
) {
    bool ok = sender_.apply_diff(prev_conv, curr_conv, opts);
    if (sender_.last_sent_input_count() > 0 &&
        (ok || !is_pid_elevated_uipi(foreground_.pid, last_uipi_pid_, last_uipi_elevated_))) {
        record_sent_inputs(now_ms);
    }
    return ok;
}

bool HookEngine::send_tracked_replacement(
    size_t bs_count,
    const std::string& append_utf8,
    const SendOptions& opts,
    uint64_t now_ms
) {
    bool ok = sender_.send_text_replacement(bs_count, append_utf8, opts);
    if (sender_.last_sent_input_count() > 0 &&
        (ok || !is_pid_elevated_uipi(foreground_.pid, last_uipi_pid_, last_uipi_elevated_))) {
        record_sent_inputs(now_ms);
    }
    return ok;
}

bool HookEngine::send_tracked_utf8(const std::string& utf8, uint64_t now_ms) {
    bool ok = sender_.send_utf8_text(utf8);
    if (sender_.last_sent_input_count() > 0 &&
        (ok || !is_pid_elevated_uipi(foreground_.pid, last_uipi_pid_, last_uipi_elevated_))) {
        record_sent_inputs(now_ms);
    }
    return ok;
}

bool HookEngine::send_tracked_vk(WORD vk, bool extended, uint64_t now_ms) {
    bool ok = sender_.send_virtual_key(vk, extended);
    if (sender_.last_sent_input_count() > 0 &&
        (ok || !is_pid_elevated_uipi(foreground_.pid, last_uipi_pid_, last_uipi_elevated_))) {
        record_sent_inputs(now_ms);
    }
    return ok;
}

SendOptions HookEngine::make_send_options(bool for_backspace) const {
    SendOptions opts;
    opts.browser_mitigation = for_backspace && foreground_browser_fix_;
    // Do not inject synthetic Shift UP/DOWN around VK_BACK during fast uppercase typing:
    // KEYEVENTF_UNICODE ignores physical Shift, and toggling Shift state via SendInput
    // risks leaving Shift logically stuck if physical Shift releases mid-batch.
    opts.release_left_shift = false;
    opts.release_right_shift = false;
    return opts;
}

std::string HookEngine::convert_to_target_charset(const char* utf8) const {
    if (!utf8 || utf8[0] == '\0') return {};
    if (cfg_.charset == LOTUS_CHARSET_UNICODE) {
        return std::string(utf8);
    }
    char buf[1024]{};
    lotus_convert_charset(utf8, cfg_.charset, buf, sizeof(buf));
    return std::string(buf);
}

KeyProcessResult HookEngine::emit_or_passthrough_typing(
    const std::string& prev_conv,
    const std::string& curr_conv,
    char orig_ascii,
    bool commit_reset,
    uint64_t now_ms
) {
    std::string naive = prev_conv;
    naive.push_back(orig_ascii);

    if (curr_conv == naive) {
        if (commit_reset) {
            reset_word_state();
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    if (!send_tracked_diff(prev_conv, curr_conv, make_send_options(true), now_ms)) {
        const size_t sent = sender_.last_sent_input_count();
        reset_word_state();
        if (sent > 0) {
            return KeyProcessResult{ true, HookAction::Consumed };
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }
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

LayoutResolveResult HookEngine::resolve_vk_layout(
    uint32_t vk_code,
    uint32_t scan_code,
    bool shift,
    bool capslock,
    bool numlock,
    HWND fg_hwnd,
    char& out_ascii
) {
    out_ascii = 0;
    if (vk_code == VK_RETURN || vk_code == VK_TAB || vk_code == VK_BACK || vk_code == VK_ESCAPE) {
        return LayoutResolveResult::Unmapped;
    }
    HWND target = (fg_hwnd && IsWindow(fg_hwnd)) ? fg_hwnd : GetForegroundWindow();
    DWORD tid = target ? GetWindowThreadProcessId(target, nullptr) : 0;
    if (tid != 0) {
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) {
            DWORD focus_tid = GetWindowThreadProcessId(gti.hwndFocus, nullptr);
            if (focus_tid != 0) {
                tid = focus_tid;
            }
        }
    }
    HKL hkl = GetKeyboardLayout(tid);

    BYTE kbd_state[256]{};
    if (shift) kbd_state[VK_SHIFT] = 0x80u;
    if (capslock) kbd_state[VK_CAPITAL] = 0x01u;
    if (numlock) kbd_state[VK_NUMLOCK] = 0x01u;

    static const bool kSupportsNoStateFlag = []() -> bool {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return false;
        using RtlGetVerFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto fn = reinterpret_cast<RtlGetVerFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
        if (!fn) return false;
        OSVERSIONINFOW vi{};
        vi.dwOSVersionInfoSize = sizeof(vi);
        if (fn(&vi) != 0) return false;
        return (vi.dwMajorVersion > 10u) || (vi.dwMajorVersion == 10u && vi.dwBuildNumber >= 14393u);
    }();
    if (!kSupportsNoStateFlag) {
        return LayoutResolveResult::Unmapped;
    }

    wchar_t buf[8]{};
    // Flag bit 2 (0x4): Windows 10 1607+ preserves kernel dead-key state without mutating it.
    int rc = ToUnicodeEx(vk_code, scan_code, kbd_state, buf, 8, 0x4u, hkl);
    if (rc < 0) {
        return LayoutResolveResult::DeadOrNonAscii;
    }
    if (rc >= 1) {
        if (rc == 1 && buf[0] >= 32 && buf[0] < 127) {
            out_ascii = static_cast<char>(buf[0]);
            return LayoutResolveResult::MappedAscii;
        }
        return LayoutResolveResult::DeadOrNonAscii;
    }
    return LayoutResolveResult::Unmapped;
}

char HookEngine::resolve_vk_to_ascii_layout(
    uint32_t vk_code,
    uint32_t scan_code,
    bool shift,
    bool capslock,
    HWND fg_hwnd
) {
    char ch = 0;
    if (resolve_vk_layout(vk_code, scan_code, shift, capslock, true, fg_hwnd, ch) ==
        LayoutResolveResult::MappedAscii) {
        return ch;
    }
    return 0;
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
    if (ev.extra_info == LOTUSKEY_INJECTED_TAG) {
        note_injected_event_observed();
        return KeyProcessResult{ false, HookAction::Passthrough };
    }
    if ((ev.flags & LLKHF_INJECTED) != 0u) {
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    const uint64_t now_prune_ms = (ev.timestamp_ms != 0) ? ev.timestamp_ms : static_cast<uint64_t>(GetTickCount64());
    if (pending_injected_events_ > 0 && !has_pending_injected(now_prune_ms)) {
        pending_injected_events_ = 0;
        first_pending_inject_ms_ = 0;
        last_inject_time_ms_ = 0;
    }

    // 2. Handle modifier key transitions (Ctrl, Shift, Alt, Win, CapsLock)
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

            if (toggled_chord) {
                if (lctrl_down_ || rctrl_down_ || lshift_down_ || rshift_down_) {
                    other_key_in_chord_ = true;
                }
                if (!ev.skip_fg_refresh) {
                    refresh_foreground_if_needed();
                }
                if (!foreground_excluded_) {
                    toggle_enabled();
                    return KeyProcessResult{ false, HookAction::ToggledEnabled };
                }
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

    // 3. Refresh active foreground window / process context on non-modifier keydown
    if (!ev.skip_fg_refresh) {
        refresh_foreground_if_needed();
    }

    const uint64_t now_ms = ev.timestamp_ms ? ev.timestamp_ms : GetTickCount64();
    const bool had_pending_before = has_pending_injected(now_ms);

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
        if (is_composing() || !prev_composed_.empty() || raw_typed_len_ > 0) {
            reset_word_state();
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 5. Check Grave (`) debounce state before handling new keystroke
    const bool is_unmodified_grave =
        !ctrl_held && !alt_held && !win_held && !shift_held && !ev.layout_non_ascii_or_dead &&
        (ev.char_code == '`' || (ev.char_code == 0 && ev.vk_code == VK_OEM_3));

    bool flushed_grave_prefix = false;
    bool tsf_delegated = false;
    if (grave_pending_ && !is_unmodified_grave) {
        cancel_grave_pending();
        if (!ctrl_held && !alt_held && !win_held) {
            // Emit buffered literal backtick first, and ensure any subsequent passthrough
            // is also sent via SendInput so the character never overtakes '`'.
            if (send_tracked_utf8("`", now_ms)) {
                flushed_grave_prefix = true;
            }
        }
    }

    const bool is_esc = (ev.vk_code == VK_ESCAPE || ev.char_code == 0x1Bu);
    const bool is_bs = (ev.vk_code == VK_BACK || ev.char_code == '\b');

    auto handle_after_grave = [&]() -> KeyProcessResult {

    // 6. Toggle hotkeys (Alt+Z, Shift+Space) & Quick Menu backtick (even over TSF windows)
    if (alt_held && !shift_held && !ctrl_held && !win_held &&
        (ev.vk_code == 'Z' || ev.char_code == 'z' || ev.char_code == 'Z')) {
        if (cfg_.toggle_shortcut == ToggleShortcut::AltZ || cfg_.toggle_shortcut == ToggleShortcut::Both) {
            // Suppress Alt menu-bar focus activation in foreground Win32/Office/Chromium apps
            send_tracked_vk(0xFCu /*VK_NONAME*/, false, now_ms);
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

    if (is_unmodified_grave && cfg_.mode_menu_key == "grave" && !is_composing() && !foreground_.is_password_field) {
        if (grave_pending_) {
            uint64_t elapsed = (ev.timestamp_ms >= grave_press_time_ms_)
                ? (ev.timestamp_ms - grave_press_time_ms_)
                : 0;
            if (elapsed < kGraveDebounceMs) {
                cancel_grave_pending();
                return KeyProcessResult{ false, HookAction::Passthrough };
            }
            check_grave_timeout(ev.timestamp_ms);
        }
        grave_pending_ = true;
        grave_press_time_ms_ = ev.timestamp_ms;
        if (callbacks_.on_schedule_grave_timer) {
            callbacks_.on_schedule_grave_timer(static_cast<uint32_t>(kGraveDebounceMs));
        }
        return KeyProcessResult{ true, HookAction::Consumed };
    }

    // 6b. Hybrid TSF delegation: when TSF actively owns the foreground Browser/UWP window,
    // pass keys directly through to TSF instead of injecting duplicate SendInput events.
    const bool tsf_active = (ev.tsf_active_hint >= 0)
        ? (ev.tsf_active_hint != 0)
        : is_tsf_active_for_foreground(now_ms);
    if (tsf_active) {
        cancel_grave_pending();
        if (is_composing() || !prev_composed_.empty() || raw_typed_len_ > 0) {
            reset_word_state();
        }
        SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
        off_mode_raw_len_ = 0;
        tsf_delegated = true;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 6c. Custom hotkey macro trigger (when macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY)
    const bool macro_paused = macro_recording_paused_.load(std::memory_order_acquire);
    const bool auto_macro_enabled =
        cfg_.macro_enabled && !macro_paused && cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO;
    if (!macro_paused &&
        !foreground_.is_password_field &&
        cfg_.macro_enabled &&
        cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY &&
        macros_.count > 0 &&
        lotus_macro_hotkey_matches(&cfg_.macro_trigger_hotkey, ev.vk_code, ctrl_held, alt_held, shift_held, win_held)) {
        char expanded[512]{};
        if (effective_enabled_ && is_composing()) {
            char raw_copy[512]{};
            std::snprintf(raw_copy, sizeof(raw_copy), "%s", raw_typed_len_ > 0 ? raw_typed_ : raw_text().c_str());
            const char* comp_now = prev_composed_.empty()
                ? lotuskey_get_composing_text(session_)
                : prev_composed_.c_str();
            if (lotus_rules_macro_expand_word(
                    &macros_, true, cfg_.auto_capitalize_macro,
                    comp_now ? comp_now : "", raw_copy, expanded, sizeof(expanded))) {
                std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());
                std::string expanded_conv = convert_to_target_charset(expanded);
                if (!send_tracked_diff(prev_conv, expanded_conv, make_send_options(true), now_ms)) {
                    const size_t sent = sender_.last_sent_input_count();
                    reset_word_state();
                    if (sent > 0) {
                        return KeyProcessResult{ true, HookAction::Consumed };
                    }
                    return KeyProcessResult{ false, HookAction::Passthrough };
                }
                reset_word_state();
                if (session_) {
                    lotuskey_append_context(session_, "");
                }
                if (alt_held) {
                    send_tracked_vk(0xFCu /*VK_NONAME*/, false, now_ms);
                }
                return KeyProcessResult{ true, HookAction::Replaced };
            }
        } else if (!effective_enabled_ && cfg_.macro_in_off_mode && off_mode_raw_len_ > 0) {
            if (lotus_rules_macro_lookup(&macros_, off_mode_raw_, cfg_.auto_capitalize_macro,
                                         expanded, sizeof(expanded))) {
                size_t del_n = off_mode_raw_len_;
                SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
                off_mode_raw_len_ = 0;
                std::string conv = convert_to_target_charset(expanded);
                if (!send_tracked_replacement(del_n, conv, make_send_options(true), now_ms)) {
                    const size_t sent = sender_.last_sent_input_count();
                    if (sent > 0) {
                        return KeyProcessResult{ true, HookAction::Consumed };
                    }
                    return KeyProcessResult{ false, HookAction::Passthrough };
                }
                if (alt_held) {
                    send_tracked_vk(0xFCu /*VK_NONAME*/, false, now_ms);
                }
                return KeyProcessResult{ true, HookAction::Replaced };
            }
        }
    }

    // 7. Modifier bypass (Ctrl, Alt, AltGr, Win) - reset composing state without altering screen
    if (ctrl_held || alt_held || win_held) {
        if (is_composing() || !prev_composed_.empty() || raw_typed_len_ > 0) {
            reset_word_state();
        }
        SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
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
        bool sent_ok = true;
        if (lotus_resolve_restore_raw_word(session_, raw_typed_, raw_buf, sizeof(raw_buf))) {
            std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());
            if (prev_conv != raw_buf) {
                sent_ok = send_tracked_diff(prev_conv, raw_buf, make_send_options(true), now_ms);
            }
        }
        reset_word_state();
        if (!sent_ok) {
            return KeyProcessResult{ false, HookAction::Passthrough };
        }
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
                &macros_, auto_macro_enabled, cfg_.auto_capitalize_macro,
                final_utf8.c_str(), raw_copy, expanded, sizeof(expanded));
            if (macro_hit) {
                final_utf8 = expanded;
            }

            std::string final_conv = convert_to_target_charset(final_utf8.c_str());
            if ((macro_hit || is_override) && final_conv != prev_conv) {
                if (send_tracked_diff(prev_conv, final_conv, make_send_options(true), now_ms)) {
                    send_tracked_vk(static_cast<WORD>(ev.vk_code), false, now_ms);
                    reset_word_state();
                    return KeyProcessResult{ true, HookAction::Replaced };
                }
                reset_word_state();
                return KeyProcessResult{ false, HookAction::Passthrough };
            }
        }
        reset_word_state();
        if (session_) {
            lotuskey_append_context(session_, "");
        }
        SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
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
                lotus_is_vni_input_method(effective_input_method_),
                &replayed
            );
            replayed_after_backspace_ = replayed;

            if (!still) {
                size_t prev_cp = lotus_utf8_codepoint_count(prev_conv.c_str());
                reset_word_state();
                if (prev_cp <= 1) {
                    return KeyProcessResult{ false, HookAction::Passthrough };
                }
                if (send_tracked_diff(prev_conv, std::string{}, make_send_options(true), now_ms)) {
                    return KeyProcessResult{ true, HookAction::Replaced };
                }
                return KeyProcessResult{ false, HookAction::Passthrough };
            }

            const char* curr_raw = lotuskey_get_composing_text(session_);
            std::string curr_utf8 = curr_raw ? curr_raw : "";
            std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
            prev_composed_ = curr_utf8;

            if (ends_with_single_trailing_codepoint(prev_conv, curr_conv)) {
                return KeyProcessResult{ false, HookAction::Passthrough };
            }

            if (send_tracked_diff(prev_conv, curr_conv, make_send_options(true), now_ms)) {
                return KeyProcessResult{ true, HookAction::Replaced };
            }
            reset_word_state();
            return KeyProcessResult{ false, HookAction::Passthrough };
        }

        if (!effective_enabled_ && off_mode_raw_len_ > 0) {
            lotus_raw_buffer_pop(off_mode_raw_, &off_mode_raw_len_);
        }
        reset_word_state();
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // Resolve ASCII character from explicit char_code or VK code (never fall back on dead/non-ASCII keys)
    char orig_ascii = 0;
    if (ev.char_code >= 32 && ev.char_code < 127) {
        orig_ascii = static_cast<char>(ev.char_code);
    } else if (!ev.layout_non_ascii_or_dead) {
        orig_ascii = vk_to_ascii(ev.vk_code, shift_held, capslock_eff);
    }

    if (orig_ascii == 0) {
        if (is_composing() || !prev_composed_.empty() || raw_typed_len_ > 0) {
            reset_word_state();
        }
        SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
        off_mode_raw_len_ = 0;
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 12. English (disabled) mode: optional macro-in-off-mode (never in password fields), otherwise passthrough
    if (!effective_enabled_) {
        if (!foreground_.is_password_field && cfg_.macro_enabled && cfg_.macro_in_off_mode && macros_.count > 0) {
            bool is_alnum = (orig_ascii >= 'a' && orig_ascii <= 'z') ||
                            (orig_ascii >= 'A' && orig_ascii <= 'Z') ||
                            (orig_ascii >= '0' && orig_ascii <= '9');
            if (is_alnum) {
                lotus_raw_buffer_append(off_mode_raw_, &off_mode_raw_len_, sizeof(off_mode_raw_), orig_ascii);
                return KeyProcessResult{ false, HookAction::Passthrough };
            }
            if (auto_macro_enabled && orig_ascii == ' ' && off_mode_raw_len_ > 0) {
                char expanded[512]{};
                if (lotus_rules_macro_lookup(&macros_, off_mode_raw_, cfg_.auto_capitalize_macro,
                                             expanded, sizeof(expanded))) {
                    size_t del_n = off_mode_raw_len_;
                    SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
                    off_mode_raw_len_ = 0;
                    std::string conv = convert_to_target_charset(expanded);
                    conv.push_back(' ');
                    if (send_tracked_replacement(del_n, conv, make_send_options(true), now_ms)) {
                        return KeyProcessResult{ true, HookAction::Replaced };
                    }
                    return KeyProcessResult{ false, HookAction::Passthrough };
                }
            }
            SecureZeroMemory(off_mode_raw_, sizeof(off_mode_raw_));
            off_mode_raw_len_ = 0;
        }
        return KeyProcessResult{ false, HookAction::Passthrough };
    }

    // 13. Vietnamese typing pipeline (bracket transform -> w2u -> Telex/VNI/Hybrid -> diff)
    if (!is_composing() && (!prev_composed_.empty() || raw_typed_len_ > 0)) {
        prev_composed_.clear();
        SecureZeroMemory(raw_typed_, sizeof(raw_typed_));
        raw_typed_len_ = 0;
        last_bracket_key_ = 0;
        replayed_after_backspace_ = false;
    }
    std::string prev_conv = convert_to_target_charset(prev_composed_.c_str());

    bool bracket_replayed = false;
    LotusBracketAction br_act = lotus_apply_bracket_transform(
        session_,
        effective_input_method_,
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
        return emit_or_passthrough_typing(prev_conv, final_conv, orig_ascii, true, now_ms);
    }

    if (br_act == LOTUS_BRACKET_TRANSFORMED) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false, now_ms);
    }

    if (lotus_apply_initial_w_rule(session_, effective_input_method_, cfg_.w2u, orig_ascii)) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false, now_ms);
    }

    bool hybrid_commit_digit = false;
    if (lotus_apply_hybrid_vni_digit(session_, effective_input_method_, orig_ascii, &hybrid_commit_digit)) {
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        if (hybrid_commit_digit) {
            std::string final_conv = convert_to_target_charset(curr_utf8.c_str());
            final_conv.push_back(orig_ascii);
            return emit_or_passthrough_typing(prev_conv, final_conv, orig_ascii, true, now_ms);
        }
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        replayed_after_backspace_ = false;
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false, now_ms);
    }

    char effective_key = orig_ascii;
    bool is_word_char = false;
    lotus_prepare_typing_key(
        effective_input_method_,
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
                if (lotus_rules_macro_expand_word(&macros_, auto_macro_enabled, cfg_.auto_capitalize_macro,
                                                  final_utf8.c_str(), raw_copy, expanded, sizeof(expanded))) {
                    final_utf8 = expanded;
                }
            }

            std::string final_conv = convert_to_target_charset(final_utf8.c_str());
            final_conv.push_back(orig_ascii);
            return emit_or_passthrough_typing(prev_conv, final_conv, orig_ascii, true, now_ms);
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

    char raw_before_key[512]{};
    if (raw_typed_len_ > 0) {
        std::memcpy(raw_before_key, raw_typed_, raw_typed_len_);
        raw_before_key[raw_typed_len_] = '\0';
    }

    int32_t action = LOTUSKEY_ACTION_CONSUMED;
    bool quick_telex_handled = lotus_apply_quick_telex(
        session_, effective_input_method_, cfg_.quick_telex, raw_before_key, effective_key
    );
    if (!quick_telex_handled &&
        !lotus_apply_telex_pre_feed_correction(
            session_, effective_input_method_, replayed_after_backspace_, effective_key)) {
        action = lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        lotus_apply_telex_post_feed_correction(session_, effective_input_method_, effective_key);
    }

    lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
    replayed_after_backspace_ = false;

    if (action == LOTUSKEY_ACTION_COMMIT && !is_composing()) {
        const char* committed = lotuskey_get_last_text(session_);
        std::string curr_conv = convert_to_target_charset(committed ? committed : "");
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, true, now_ms);
    }

    if (is_composing() || action == LOTUSKEY_ACTION_REPLACE || action == LOTUSKEY_ACTION_CONSUMED) {
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset(curr_utf8.c_str());
        return emit_or_passthrough_typing(prev_conv, curr_conv, orig_ascii, false, now_ms);
    }

    return KeyProcessResult{ false, HookAction::Passthrough };
    };

    KeyProcessResult res = handle_after_grave();
    const bool must_serialize =
        (flushed_grave_prefix || had_pending_before || has_pending_injected(now_ms)) &&
        !res.consume &&
        res.action == HookAction::Passthrough &&
        !tsf_delegated &&
        !ctrl_held && !alt_held && !win_held &&
        !foreground_excluded_;

    if (must_serialize) {
        char ch = 0;
        if (ev.char_code >= 32 && ev.char_code < 127) {
            ch = static_cast<char>(ev.char_code);
        } else if (!ev.layout_non_ascii_or_dead) {
            ch = vk_to_ascii(ev.vk_code, shift_held, capslock_eff);
        }
        if (ev.vk_code == VK_SPACE) {
            if (send_tracked_vk(VK_SPACE, false, now_ms)) {
                return KeyProcessResult{ true, HookAction::Replaced };
            }
        } else if (ch != 0) {
            if (send_tracked_utf8(std::string(1, ch), now_ms)) {
                return KeyProcessResult{ true, HookAction::Replaced };
            }
        } else if (is_bs || ev.vk_code == VK_RETURN || ev.vk_code == VK_TAB ||
                   ev.vk_code == VK_DELETE || ev.vk_code == VK_ESCAPE ||
                   (ev.vk_code >= VK_PRIOR && ev.vk_code <= VK_DOWN)) {
            const bool is_ext = ((ev.flags & LLKHF_EXTENDED) != 0u);
            if (send_tracked_vk(static_cast<WORD>(ev.vk_code), is_ext, now_ms)) {
                return KeyProcessResult{ true, HookAction::Consumed };
            }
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

    hook_installed_at_ms_ = GetTickCount64();
    return true;
}

void HookEngine::uninstall_hooks() {
    if (kbd_hook_) {
        UnhookWindowsHookEx(kbd_hook_);
        kbd_hook_ = nullptr;
    }
    pending_injected_events_ = 0;
    first_pending_inject_ms_ = 0;
    last_inject_time_ms_ = 0;
    if (s_active_instance_ == this) {
        s_active_instance_ = nullptr;
    }
}

void HookEngine::note_hook_event_seen(uint64_t now_ms) {
    last_hook_event_ms_ = (now_ms != 0) ? now_ms : GetTickCount64();
}

void HookEngine::note_mouse_activity(uint64_t now_ms) {
    last_mouse_activity_ms_ = (now_ms != 0) ? now_ms : GetTickCount64();
}

bool HookEngine::is_foreground_elevated_uipi() const {
    DWORD pid = has_foreground_ ? foreground_.pid : 0u;
    if (pid == 0u) {
        HWND fg = GetForegroundWindow();
        if (fg && IsWindow(fg)) {
            GetWindowThreadProcessId(fg, &pid);
        }
    }
    return is_pid_elevated_uipi(pid, last_uipi_pid_, last_uipi_elevated_);
}

bool HookEngine::is_hook_silently_evicted(uint64_t now_ms, uint64_t os_idle_ms, bool fg_elevated) const {
    const uint64_t ts = (now_ms != 0) ? now_ms : GetTickCount64();
    if (fg_elevated || foreground_excluded_ || has_pending_injected(ts)) {
        return false;
    }
    if (last_hook_reinstall_ms_ != 0 && ts >= last_hook_reinstall_ms_ &&
        (ts - last_hook_reinstall_ms_) < kHookReinstallCooldownMs) {
        return false;
    }
    if (os_idle_ms >= kOsRecentInputWindowMs) {
        return false;
    }
    const bool mouse_was_recent =
        (last_mouse_activity_ms_ != 0 && ts >= last_mouse_activity_ms_ &&
         (ts - last_mouse_activity_ms_) < kHookSilentAfterOsInputMs);
    const bool hook_was_recent =
        (last_hook_event_ms_ != 0 && ts >= last_hook_event_ms_ &&
         (ts - last_hook_event_ms_) < kHookSilentAfterOsInputMs);
    return !mouse_was_recent && !hook_was_recent;
}

bool HookEngine::should_periodic_idle_refresh(uint64_t now_ms, uint64_t os_idle_ms) const {
    const uint64_t ts = (now_ms != 0) ? now_ms : GetTickCount64();
    if (os_idle_ms < kPeriodicIdleMinUserIdleMs || is_composing() || has_pending_injected(ts)) {
        return false;
    }
    if (lctrl_down_ || rctrl_down_ || lshift_down_ || rshift_down_ ||
        lalt_down_ || ralt_down_ || lwin_down_ || rwin_down_) {
        return false;
    }
    const uint64_t ref_ms = (last_hook_reinstall_ms_ != 0) ? last_hook_reinstall_ms_ : hook_installed_at_ms_;
    return ref_ms != 0 && ts >= ref_ms && (ts - ref_ms) >= kPeriodicIdleRefreshIntervalMs;
}

bool HookEngine::needs_hook_reinstall(uint64_t now_ms, uint64_t os_idle_ms, bool fg_elevated) const {
    const uint64_t ts = (now_ms != 0) ? now_ms : GetTickCount64();
    if (has_pending_injected(ts)) {
        return false;
    }
    if (last_hook_reinstall_ms_ != 0 && ts >= last_hook_reinstall_ms_ &&
        (ts - last_hook_reinstall_ms_) < kHookReinstallCooldownMs) {
        return false;
    }
    if (!kbd_hook_) {
        return true;
    }
    return is_hook_silently_evicted(ts, os_idle_ms, fg_elevated) ||
           should_periodic_idle_refresh(ts, os_idle_ms);
}

bool HookEngine::reinstall_hooks(HINSTANCE hinst) {
    uninstall_hooks();
    last_hook_reinstall_ms_ = GetTickCount64();
    last_uipi_pid_ = 0;
    last_uipi_elevated_ = false;
    clear_cached_uia_states();
    auto key_down_now = [](int vk) -> bool {
        return (GetAsyncKeyState(vk) & 0x8000) != 0;
    };
    lshift_down_ = key_down_now(VK_LSHIFT);
    rshift_down_ = key_down_now(VK_RSHIFT);
    lctrl_down_ = key_down_now(VK_LCONTROL);
    rctrl_down_ = key_down_now(VK_RCONTROL);
    lalt_down_ = key_down_now(VK_LMENU);
    ralt_down_ = key_down_now(VK_RMENU);
    lwin_down_ = key_down_now(VK_LWIN);
    rwin_down_ = key_down_now(VK_RWIN);
    capslock_on_ = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
    other_key_in_chord_ = (lctrl_down_ || rctrl_down_ || lshift_down_ || rshift_down_ ||
                           lalt_down_ || ralt_down_ || lwin_down_ || rwin_down_);
    reset_word_state();
    cancel_grave_pending();
    return install_hooks(hinst);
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
    if (kb->dwExtraInfo == LOTUSKEY_INJECTED_TAG) {
        s_active_instance_->note_injected_event_observed();
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }
    if ((kb->flags & LLKHF_INJECTED) != 0u) {
        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    HookEngine* self = s_active_instance_;
    // Use 64-bit GetTickCount64() consistently everywhere to avoid 32-bit kb->time wrap mismatch
    const uint64_t ts = GetTickCount64();
    self->note_hook_event_seen(ts);
    const bool is_key_up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);
    if (!self->has_pending_injected(ts)) {
        self->sync_win32_modifiers_if_released(kb->vkCode, is_key_up);
    }

    const bool shift_now = self->lshift_down_ || self->rshift_down_ || ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
    const bool ctrl_now = self->lctrl_down_ || self->rctrl_down_ || ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
    const bool alt_now = self->lalt_down_ || self->ralt_down_ || ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);
    const bool win_now = self->lwin_down_ || self->rwin_down_ ||
                         ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                         ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);

    KeyEvent ev;
    ev.vk_code = kb->vkCode;
    ev.scan_code = kb->scanCode;
    ev.flags = kb->flags;
    ev.extra_info = kb->dwExtraInfo;
    ev.is_key_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    ev.is_key_up = is_key_up;
    ev.shift_down = shift_now;
    ev.ctrl_down = ctrl_now;
    ev.alt_down = alt_now;
    ev.win_down = win_now;
    self->capslock_on_ = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
    ev.capslock_on = self->capslock_on_;
    ev.timestamp_ms = ts;

    self->refresh_foreground_if_needed();
    ev.skip_fg_refresh = true;
    const bool tsf_active_now = self->is_tsf_active_for_foreground(ts);
    ev.tsf_active_hint = tsf_active_now ? 1 : 0;

    const bool password_now = self->has_foreground_ && self->foreground_.is_password_field;
    const bool grave_probe_only =
        !password_now && self->cfg_.mode_menu_key == "grave" &&
        (ev.vk_code == VK_OEM_3 || self->grave_pending_);
    const bool active_typing_mode =
        !password_now &&
        (self->effective_enabled_ || (self->cfg_.macro_enabled && self->cfg_.macro_in_off_mode));

    const bool need_layout_probe =
        ev.is_key_down &&
        !is_pure_modifier_vk(ev.vk_code) &&
        !ctrl_now && !alt_now && !win_now &&
        (!self->has_foreground_ || !self->foreground_excluded_) &&
        (active_typing_mode || grave_probe_only) &&
        !tsf_active_now;

    if (need_layout_probe) {
        const bool numlock_now = (GetKeyState(VK_NUMLOCK) & 0x0001) != 0;
        char layout_ch = 0;
        LayoutResolveResult lres = resolve_vk_layout(
            ev.vk_code,
            ev.scan_code,
            shift_now,
            ev.capslock_on,
            numlock_now,
            self->has_foreground_ ? self->foreground_.hwnd : GetForegroundWindow(),
            layout_ch
        );
        if (lres == LayoutResolveResult::MappedAscii && layout_ch != 0) {
            ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(layout_ch));
        } else if (lres == LayoutResolveResult::DeadOrNonAscii) {
            ev.layout_non_ascii_or_dead = true;
        }
    }

    KeyProcessResult res = self->process_key_event(ev);
    if (res.consume) {
        return 1;
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace lotus::win
