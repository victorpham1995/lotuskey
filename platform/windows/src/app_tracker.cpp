#include "app_tracker.h"

#include <objbase.h>
#include <oleauto.h>
#include <uiautomation.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

#include "input_sender.h"

namespace lotus::win {

namespace {

#ifdef HSHELL_RUDEAPPACTIVATED
constexpr WPARAM kShellRudeAppActivated = HSHELL_RUDEAPPACTIVATED;
#else
constexpr WPARAM kShellRudeAppActivated = (HSHELL_WINDOWACTIVATED | 0x8000u);
#endif

#ifndef EVENT_SYSTEM_DESKTOPSWITCH
#define EVENT_SYSTEM_DESKTOPSWITCH 0x0020
#endif

constexpr GUID kClsidCUIAutomationLocal = {
    0xFF48DBA4u, 0x60EFu, 0x4201u, { 0xAAu, 0x87u, 0x54u, 0x10u, 0x3Eu, 0xEFu, 0x59u, 0x4Eu }
};
constexpr GUID kIidIUIAutomationLocal = {
    0x30CBE57Du, 0xD9D0u, 0x452Au, { 0xABu, 0x13u, 0x7Au, 0xC5u, 0xACu, 0x48u, 0x25u, 0xEEu }
};

struct UiaProbeOutcome {
    bool is_password = false;
    bool is_url_bar = false;
};

bool bstr_contains_ci(BSTR bs, const char* needle_lower) {
    if (!bs || !needle_lower || needle_lower[0] == '\0') return false;
    int needed = WideCharToMultiByte(CP_UTF8, 0, bs, static_cast<int>(SysStringLen(bs)), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return false;
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, bs, static_cast<int>(SysStringLen(bs)), &utf8[0], needed, nullptr, nullptr);
    std::string low = WinConfigManager::to_lower_ascii(utf8);
    return low.find(needle_lower) != std::string::npos;
}

UiaProbeOutcome probe_uia_focus_state(IUIAutomation* uia, HWND target_root, DWORD target_pid, const std::string& exe_lower, bool* out_com_broken = nullptr) {
    UiaProbeOutcome out{};
    if (out_com_broken) *out_com_broken = false;
    if (!uia || !target_root || target_pid == 0 || target_pid == GetCurrentProcessId()) {
        return out;
    }
    if (GetForegroundWindow() != target_root) {
        return out;
    }

    IUIAutomationElement* focused = nullptr;
    HRESULT foc_hr = uia->GetFocusedElement(&focused);
    if (FAILED(foc_hr) || !focused) {
        if (out_com_broken &&
            (foc_hr == RPC_E_DISCONNECTED || foc_hr == CO_E_OBJNOTCONNECTED || foc_hr == E_UNEXPECTED)) {
            *out_com_broken = true;
        }
        return out;
    }

    BOOL is_pwd = FALSE;
    if (SUCCEEDED(focused->get_CurrentIsPassword(&is_pwd)) && is_pwd != FALSE) {
        out.is_password = true;
    }

    if (InputSender::is_browser_process_name(exe_lower)) {
        CONTROLTYPEID ct = 0;
        if (SUCCEEDED(focused->get_CurrentControlType(&ct)) &&
            (ct == UIA_EditControlTypeId || ct == UIA_ComboBoxControlTypeId)) {
            BSTR auto_id = nullptr;
            BSTR cls = nullptr;
            BSTR name = nullptr;
            if (SUCCEEDED(focused->get_CurrentAutomationId(&auto_id)) && auto_id) {
                if (bstr_contains_ci(auto_id, "urlbar") ||
                    bstr_contains_ci(auto_id, "omnibox") ||
                    bstr_contains_ci(auto_id, "address") ||
                    bstr_contains_ci(auto_id, "searchbox")) {
                    out.is_url_bar = true;
                }
                SysFreeString(auto_id);
            }
            if (!out.is_url_bar && SUCCEEDED(focused->get_CurrentClassName(&cls)) && cls) {
                if (bstr_contains_ci(cls, "omnibox") ||
                    bstr_contains_ci(cls, "addressdisplay") ||
                    bstr_contains_ci(cls, "mozillaurlbar") ||
                    bstr_contains_ci(cls, "searcheditbox")) {
                    out.is_url_bar = true;
                }
                SysFreeString(cls);
            } else if (cls) {
                SysFreeString(cls);
            }
            if (!out.is_url_bar && SUCCEEDED(focused->get_CurrentName(&name)) && name) {
                if (bstr_contains_ci(name, "address and search bar") ||
                    bstr_contains_ci(name, "search or enter address") ||
                    bstr_contains_ci(name, "enter web address") ||
                    bstr_contains_ci(name, "thanh \xc4\x91\xe1\xbb\x8b" "a ch\xe1\xbb\x89")) {
                    out.is_url_bar = true;
                }
                SysFreeString(name);
            } else if (name) {
                SysFreeString(name);
            }
        }
    }

    focused->Release();
    return out;
}

std::string trim_copy(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string strip_quotes_copy(const std::string& s) {
    std::string t = trim_copy(s);
    if (t.size() >= 2) {
        char f = t.front();
        char b = t.back();
        if ((f == '"' && b == '"') || (f == '\'' && b == '\'')) {
            return t.substr(1, t.size() - 2);
        }
    }
    return t;
}

std::string wide_to_utf8_local(const wchar_t* wstr, int len = -1) {
    if (!wstr || len == 0 || (len < 0 && wstr[0] == L'\0')) return {};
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

std::string query_process_exe_lower(DWORD pid) {
    if (pid == 0) return {};
    HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hproc) return {};

    wchar_t path[1024]{};
    DWORD cap = static_cast<DWORD>(sizeof(path) / sizeof(path[0]));
    std::string result;
    if (QueryFullProcessImageNameW(hproc, 0, path, &cap) && cap > 0) {
        std::string full = wide_to_utf8_local(path, static_cast<int>(cap));
        result = AppTracker::normalize_exe_name(full);
    }
    CloseHandle(hproc);
    return result;
}

bool parse_bool_flag(const std::string& val, bool fallback) {
    std::string low = WinConfigManager::to_lower_ascii(strip_quotes_copy(val));
    if (low == "1" || low == "true" || low == "yes" || low == "on") return true;
    if (low == "0" || low == "false" || low == "no" || low == "off") return false;
    return fallback;
}

bool ends_with_ci(const std::string& s, const char* suffix) {
    if (!suffix) return false;
    std::string low = WinConfigManager::to_lower_ascii(s);
    std::string suf = WinConfigManager::to_lower_ascii(suffix);
    if (low.size() < suf.size()) return false;
    return low.compare(low.size() - suf.size(), suf.size(), suf) == 0;
}

bool contains_ci(const std::string& haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return false;
    std::string h = WinConfigManager::to_lower_ascii(haystack);
    std::string n = WinConfigManager::to_lower_ascii(needle);
    return h.find(n) != std::string::npos;
}

std::string stem_if_exe(const std::string& exe_lower) {
    if (exe_lower.size() > 4 && exe_lower.compare(exe_lower.size() - 4, 4, ".exe") == 0) {
        return exe_lower.substr(0, exe_lower.size() - 4);
    }
    return exe_lower;
}

bool is_known_rule_attr_key(const std::string& key_lower) {
    return key_lower == "enabled" || key_lower == "force" ||
           key_lower == "force_off" || key_lower == "force_vi" ||
           key_lower == "im" || key_lower == "input_method" ||
           key_lower == "browser_fix" || key_lower == "browser_mitigation" ||
           key_lower == "browser" || key_lower == "uwp" ||
           key_lower == "uwp_mode" || key_lower == "force_direct";
}

int parse_im_token(const std::string& v_low) {
    if (v_low == "telex" || v_low == "0") return LOTUS_IM_TELEX;
    if (v_low == "vni" || v_low == "1") return LOTUS_IM_VNI;
    if (v_low == "telex_vni" || v_low == "telex+vni" || v_low == "hybrid" || v_low == "2") {
        return LOTUS_IM_TELEX_VNI;
    }
    if (v_low == "-1" || v_low == "inherit" || v_low == "default" || v_low == "none") {
        return -1;
    }
    return -1;
}

void apply_rule_token(const std::string& raw_token, AppRule& rule) {
    std::string tok = trim_copy(raw_token);
    if (tok.empty()) return;

    std::string low = WinConfigManager::to_lower_ascii(tok);

    // Support '+' or '|' inside a multi-flag token while preserving "telex+vni"
    const bool is_compound_multi_flag =
        (low.find('|') != std::string::npos) ||
        (low.find('+') != std::string::npos &&
         low != "telex+vni" &&
         low != "im=telex+vni" &&
         low != "input_method=telex+vni");
    if (is_compound_multi_flag) {
        std::string cur;
        for (size_t i = 0; i <= tok.size(); ++i) {
            char ch = (i < tok.size()) ? tok[i] : '|';
            if (ch == '|' || (ch == '+' && WinConfigManager::to_lower_ascii(cur) != "telex" &&
                              WinConfigManager::to_lower_ascii(cur) != "im=telex" &&
                              WinConfigManager::to_lower_ascii(cur) != "input_method=telex")) {
                if (cur != tok) {
                    apply_rule_token(cur, rule);
                }
                cur.clear();
            } else {
                cur.push_back(ch);
            }
        }
        return;
    }

    size_t eq = low.find('=');
    if (eq != std::string::npos) {
        std::string sk = trim_copy(low.substr(0, eq));
        std::string sv = strip_quotes_copy(low.substr(eq + 1));
        if (sk == "enabled" || sk == "force") {
            if (sv == "0" || sv == "false" || sv == "off" || sv == "no" || sv == "en") {
                rule.force_off = true;
                rule.force_vi = false;
            } else if (sv == "1" || sv == "true" || sv == "on" || sv == "vi") {
                rule.force_vi = true;
                rule.force_off = false;
            } else {
                rule.force_off = false;
                rule.force_vi = false;
            }
        } else if (sk == "force_off") {
            rule.force_off = parse_bool_flag(sv, rule.force_off);
            if (rule.force_off) rule.force_vi = false;
        } else if (sk == "force_vi") {
            rule.force_vi = parse_bool_flag(sv, rule.force_vi);
            if (rule.force_vi) rule.force_off = false;
        } else if (sk == "im" || sk == "input_method") {
            rule.input_method_override = parse_im_token(sv);
        } else if (sk == "browser_fix" || sk == "browser_mitigation" || sk == "browser") {
            rule.browser_mitigation = parse_bool_flag(sv, rule.browser_mitigation);
        } else if (sk == "uwp" || sk == "uwp_mode" || sk == "force_direct") {
            rule.uwp_mode = parse_bool_flag(sv, rule.uwp_mode);
        }
        return;
    }

    if (low == "off" || low == "force_off" || low == "disable" || low == "disabled" ||
        low == "no_telex" || low == "no_vi" || low == "en" || low == "english" || low == "raw") {
        rule.force_off = true;
        rule.force_vi = false;
    } else if (low == "force_vi" || low == "on" || low == "vi" ||
               low == "vietnamese" || low == "enable" || low == "enabled") {
        rule.force_vi = true;
        rule.force_off = false;
    } else if (low == "telex") {
        rule.input_method_override = LOTUS_IM_TELEX;
    } else if (low == "vni") {
        rule.input_method_override = LOTUS_IM_VNI;
    } else if (low == "telex_vni" || low == "telex+vni" || low == "hybrid") {
        rule.input_method_override = LOTUS_IM_TELEX_VNI;
    } else if (low == "browser" || low == "browser_fix" ||
               low == "browser_mitigation" || low == "omnibox") {
        rule.browser_mitigation = true;
    } else if (low == "uwp" || low == "uwp_mode" ||
               low == "store" || low == "force_direct") {
        rule.uwp_mode = true;
    }
}

std::vector<std::string> split_char(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string part;
    while (std::getline(ss, part, delim)) {
        std::string t = trim_copy(part);
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

} // namespace

AppTracker* AppTracker::s_win_event_instance_ = nullptr;

AppTracker::AppTracker(size_t max_app_memory)
    : max_app_memory_(max_app_memory > 0 ? max_app_memory : 1) {}

AppTracker::~AppTracker() {
    unregister_win_event_hook();
    unregister_shell_hook();
    stop_uia_worker();
}

bool AppTracker::is_transient_system_process(const std::string& exe_lower) {
    if (ends_with_ci(exe_lower, ".tmp")) {
        return true;
    }
    static const char* const kTransient[] = {
        "lockapp.exe",
        "pickerhost.exe",
        "shellexperiencehost.exe",
        "searchhost.exe",
        "searchapp.exe",
        "startmenuexperiencehost.exe",
        "taskmgr.exe",
        "credentialuibroker.exe",
        "lotuskey.exe",
        "applicationframehost.exe",
        "textinputhost.exe",
        "msiexec.exe",
        "setup.exe",
        "updater.exe",
        "chromesetup.exe",
        "vc_redist.x64.exe",
        "vc_redist.arm64.exe",
        "vc_redist.x86.exe",
        "rundll32.exe",
        "openwith.exe",
        "shellhost.exe"
    };
    for (const char* p : kTransient) {
        if (exe_lower == p) {
            return true;
        }
    }
    return false;
}

std::string AppTracker::normalize_exe_name(const std::string& raw_name) {
    std::string clean = strip_quotes_copy(raw_name);
    size_t slash = clean.find_last_of("\\/");
    if (slash != std::string::npos) {
        clean = clean.substr(slash + 1);
    }
    return WinConfigManager::to_lower_ascii(trim_copy(clean));
}

bool AppTracker::is_uwp_process_or_class(
    const std::string& exe_lower,
    const std::string& window_class,
    const std::string& focus_class
) {
    if (exe_lower == "applicationframehost.exe") {
        return true;
    }
    return contains_ci(window_class, "ApplicationFrameWindow") ||
           contains_ci(window_class, "Windows.UI.Core.CoreWindow") ||
           contains_ci(focus_class, "Windows.UI.Core.CoreWindow") ||
           contains_ci(focus_class, "ApplicationFrameInputSinkWindow");
}

AppRule AppTracker::rule_from_special_case(const AppSpecialCase& sc) {
    AppRule r;
    if (sc.enabled_override == 0) {
        r.force_off = true;
    } else if (sc.enabled_override == 1) {
        r.force_vi = true;
    }
    r.browser_mitigation = sc.browser_fix;
    r.uwp_mode = sc.force_direct;
    r.input_method_override = sc.input_method_override;
    return r;
}

AppSpecialCase AppTracker::special_case_from_rule(const AppRule& rule) {
    AppSpecialCase sc;
    if (rule.force_off) {
        sc.enabled_override = 0;
    } else if (rule.force_vi) {
        sc.enabled_override = 1;
    } else {
        sc.enabled_override = -1;
    }
    sc.browser_fix = rule.browser_mitigation;
    sc.force_direct = rule.uwp_mode;
    sc.input_method_override = rule.input_method_override;
    return sc;
}

std::map<std::string, AppSpecialCase> AppTracker::to_win_config_special_cases(
    const std::map<std::string, AppRule>& rules
) {
    std::map<std::string, AppSpecialCase> out;
    for (const auto& kv : rules) {
        std::string exe = normalize_exe_name(kv.first);
        if (!exe.empty()) {
            out[exe] = special_case_from_rule(kv.second);
        }
    }
    return out;
}

std::map<std::string, AppRule> AppTracker::parse_special_cases(const std::string& spec) {
    std::map<std::string, AppRule> rules;
    std::string normalized = spec;
    for (char& ch : normalized) {
        if (ch == '\n' || ch == '\r') ch = ';';
    }

    for (const std::string& chunk : split_char(normalized, ';')) {
        std::string active_exe;
        for (const std::string& token : split_char(chunk, ',')) {
            size_t colon = token.find(':');
            if (colon != std::string::npos) {
                std::string exe = normalize_exe_name(token.substr(0, colon));
                if (!exe.empty()) {
                    active_exe = exe;
                    AppRule& rule = rules[active_exe];
                    apply_rule_token(token.substr(colon + 1), rule);
                }
                continue;
            }

            size_t eq = token.find('=');
            if (eq != std::string::npos) {
                std::string lhs_raw = trim_copy(token.substr(0, eq));
                std::string lhs_low = WinConfigManager::to_lower_ascii(lhs_raw);
                bool looks_like_exe_lhs =
                    !is_known_rule_attr_key(lhs_low) &&
                    (ends_with_ci(lhs_low, ".exe") || active_exe.empty());
                if (looks_like_exe_lhs) {
                    std::string exe = normalize_exe_name(lhs_raw);
                    if (!exe.empty()) {
                        active_exe = exe;
                        AppRule& rule = rules[active_exe];
                        apply_rule_token(token.substr(eq + 1), rule);
                    }
                    continue;
                }
            }

            if (!active_exe.empty()) {
                apply_rule_token(token, rules[active_exe]);
            }
        }
    }

    return rules;
}

std::string AppTracker::serialize_special_cases(const std::map<std::string, AppRule>& rules) {
    std::ostringstream oss;
    bool first_entry = true;
    for (const auto& kv : rules) {
        std::string exe = normalize_exe_name(kv.first);
        if (exe.empty()) continue;

        const AppRule& r = kv.second;
        std::vector<std::string> flags;
        if (r.force_off) {
            flags.push_back("off");
        } else if (r.force_vi) {
            flags.push_back("force_vi");
        }
        if (r.input_method_override >= LOTUS_IM_TELEX &&
            r.input_method_override <= LOTUS_IM_TELEX_VNI) {
            flags.push_back(std::string("im=") + lotus_input_method_config_value(r.input_method_override));
        }
        if (r.browser_mitigation) {
            flags.push_back("browser_mitigation");
        }
        if (r.uwp_mode) {
            flags.push_back("uwp_mode");
        }
        if (flags.empty()) {
            flags.push_back("inherit");
        }

        if (!first_entry) oss << ";";
        first_entry = false;
        oss << exe << ":";
        for (size_t i = 0; i < flags.size(); ++i) {
            if (i > 0) oss << ",";
            oss << flags[i];
        }
    }
    return oss.str();
}

void AppTracker::apply_config(const WinConfig& cfg) {
    default_enabled_ = cfg.enabled;
    global_input_method_ = (cfg.input_method >= LOTUS_IM_TELEX && cfg.input_method <= LOTUS_IM_TELEX_VNI)
        ? cfg.input_method
        : LOTUS_IM_TELEX;
    per_app_remember_ = cfg.per_app_remember;
    ime_browser_ = cfg.ime_browser;
    ime_uwp_ = cfg.ime_uwp;
    auto_disable_url_bar_ = cfg.auto_disable_url_bar;

    excluded_apps_.clear();
    for (const std::string& raw : cfg.excluded_apps) {
        std::string exe = normalize_exe_name(raw);
        if (!exe.empty()) {
            excluded_apps_.insert(exe);
        }
    }

    special_rules_.clear();
    for (const auto& kv : cfg.special_cases) {
        std::string exe = normalize_exe_name(kv.first);
        if (!exe.empty()) {
            special_rules_[exe] = rule_from_special_case(kv.second);
        }
    }

    lru_list_.clear();
    lru_index_.clear();
    for (const auto& kv : cfg.per_app_states) {
        std::string exe = normalize_exe_name(kv.first);
        if (!exe.empty() && !is_excluded_exe(exe) && !is_transient_system_process(exe)) {
            record_memory(exe, kv.second);
        }
    }

    if (has_foreground_) {
        current_state_ = compute_and_touch(current_state_.foreground);
    }
}

void AppTracker::set_special_cases_string(const std::string& spec) {
    set_special_rules(parse_special_cases(spec));
}

void AppTracker::set_special_rules(std::map<std::string, AppRule> rules) {
    special_rules_.clear();
    for (const auto& kv : rules) {
        std::string exe = normalize_exe_name(kv.first);
        if (!exe.empty()) {
            special_rules_[exe] = kv.second;
        }
    }
    if (has_foreground_) {
        current_state_ = compute_and_touch(current_state_.foreground);
    }
}

void AppTracker::set_excluded_apps(const std::vector<std::string>& apps) {
    excluded_apps_.clear();
    for (const std::string& raw : apps) {
        std::string exe = normalize_exe_name(raw);
        if (!exe.empty()) {
            excluded_apps_.insert(exe);
        }
    }
    if (has_foreground_) {
        current_state_ = compute_and_touch(current_state_.foreground);
    }
}

void AppTracker::set_per_app_remember(bool remember) {
    per_app_remember_ = remember;
    if (has_foreground_) {
        current_state_ = compute_and_touch(current_state_.foreground);
    }
}

void AppTracker::set_default_enabled(bool enabled) {
    default_enabled_ = enabled;
    if (has_foreground_) {
        current_state_ = compute_and_touch(current_state_.foreground);
    }
}

void AppTracker::set_max_app_memory(size_t max_entries) {
    max_app_memory_ = max_entries > 0 ? max_entries : 1;
    evict_if_needed();
}

bool AppTracker::register_shell_hook(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return false;
    if (registered_hwnd_ == hwnd && shell_hook_msg_ != 0) return true;

    unregister_shell_hook();
    shell_hook_msg_ = RegisterWindowMessageW(L"SHELLHOOK");
    if (shell_hook_msg_ == 0) return false;

    if (!RegisterShellHookWindow(hwnd)) {
        return false;
    }
    registered_hwnd_ = hwnd;
    return true;
}

void AppTracker::unregister_shell_hook() {
    if (registered_hwnd_) {
        DeregisterShellHookWindow(registered_hwnd_);
        registered_hwnd_ = nullptr;
    }
}

void AppTracker::start_uia_worker_locked() {
    if (uia_stop_ || uia_thread_.joinable()) return;
    uia_thread_ = std::thread(&AppTracker::uia_worker_loop, this);
}

void AppTracker::stop_uia_worker() {
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lock(uia_mu_);
        uia_stop_ = true;
        uia_pending_ = false;
        uia_cv_.notify_all();
        to_join = std::move(uia_thread_);
    }
    if (to_join.joinable()) {
        to_join.join();
    }
}

void AppTracker::schedule_uia_probe(HWND root_hwnd, DWORD pid, const std::string& exe_lower) {
    if (!root_hwnd || pid == 0 || pid == GetCurrentProcessId()) return;
    std::lock_guard<std::mutex> lock(uia_mu_);
    if (uia_stop_) return;
    start_uia_worker_locked();
    uia_req_.root_hwnd = root_hwnd;
    uia_req_.pid = pid;
    uia_req_.exe_lower = exe_lower;
    uia_pending_ = true;
    uia_cv_.notify_one();
}

void AppTracker::uia_worker_loop() {
    HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE);
    IUIAutomation* uia = nullptr;
    uint64_t next_uia_retry_ms = 0;

    for (;;) {
        UiaProbeRequest req;
        {
            std::unique_lock<std::mutex> lock(uia_mu_);
            uia_cv_.wait(lock, [this]() { return uia_stop_ || uia_pending_; });
            if (uia_stop_) break;
            req = std::move(uia_req_);
            uia_pending_ = false;
        }

        if (!uia && SUCCEEDED(co_hr)) {
            const uint64_t now = GetTickCount64();
            if (now >= next_uia_retry_ms) {
                HRESULT hr = CoCreateInstance(
                    kClsidCUIAutomationLocal,
                    nullptr,
                    CLSCTX_INPROC_SERVER,
                    kIidIUIAutomationLocal,
                    reinterpret_cast<void**>(&uia)
                );
                if (FAILED(hr) || !uia) {
                    uia = nullptr;
                    next_uia_retry_ms = now + 60000u;
                } else {
                    next_uia_retry_ms = 0;
                }
            }
        }
        if (!uia) continue;

        bool com_broken = false;
        UiaProbeOutcome outcome = probe_uia_focus_state(uia, req.root_hwnd, req.pid, req.exe_lower, &com_broken);
        if (com_broken && uia) {
            uia->Release();
            uia = nullptr;
        }
        const bool prev_pwd = query_cached_uia_password_state(req.root_hwnd);
        const bool prev_url = query_cached_uia_url_bar_state(req.root_hwnd);
        record_cached_uia_password_state(req.root_hwnd, outcome.is_password);
        record_cached_uia_url_bar_state(req.root_hwnd, outcome.is_url_bar);

        if ((outcome.is_password != prev_pwd || outcome.is_url_bar != prev_url) &&
            req.root_hwnd == GetForegroundWindow()) {
            HWND target_hwnd = win_event_hwnd_;
            UINT msg = uia_notify_msg_;
            if (target_hwnd && msg != 0 && IsWindow(target_hwnd)) {
                PostMessageW(target_hwnd, msg, 0, reinterpret_cast<LPARAM>(req.root_hwnd));
            }
        }
    }

    if (uia) {
        uia->Release();
        uia = nullptr;
    }
    if (SUCCEEDED(co_hr)) {
        CoUninitialize();
    }
}

bool AppTracker::flush_pending_focus_event() {
    if (!has_pending_focus_) return false;
    has_pending_focus_ = false;
    HWND fg = pending_focus_fg_;
    pending_focus_fg_ = nullptr;
    if (win_event_hwnd_ && IsWindow(win_event_hwnd_)) {
        KillTimer(win_event_hwnd_, kFocusCoalesceTimerId);
    }
    if (!fg || !IsWindow(fg) || !win_event_hwnd_ || win_event_notify_msg_ == 0) {
        return false;
    }
    PostMessageW(win_event_hwnd_, win_event_notify_msg_, 0, reinterpret_cast<LPARAM>(fg));
    return true;
}

void CALLBACK AppTracker::win_event_proc(
    HWINEVENTHOOK /*hook*/,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG /*idChild*/,
    DWORD /*dwEventThread*/,
    DWORD /*dwmsEventTime*/
) {
    AppTracker* self = s_win_event_instance_;
    if (!self || !self->win_event_hwnd_ || self->win_event_notify_msg_ == 0 || !IsWindow(self->win_event_hwnd_)) {
        return;
    }
    if (event == EVENT_SYSTEM_DESKTOPSWITCH) {
        if (self->desktop_switch_notify_msg_ != 0) {
            PostMessageW(self->win_event_hwnd_, self->desktop_switch_notify_msg_, 0, 0);
        }
        return;
    }
    if (event == EVENT_SYSTEM_FOREGROUND) {
        if (idObject != OBJID_WINDOW || !hwnd) return;
        self->has_pending_focus_ = false;
        self->pending_focus_fg_ = nullptr;
        KillTimer(self->win_event_hwnd_, kFocusCoalesceTimerId);
        PostMessageW(self->win_event_hwnd_, self->win_event_notify_msg_, 0, reinterpret_cast<LPARAM>(hwnd));
        return;
    }
    if (event == EVENT_OBJECT_FOCUS) {
        HWND fg = GetForegroundWindow();
        if (!fg) return;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == 0 || pid == GetCurrentProcessId()) return;
        self->pending_focus_fg_ = fg;
        self->has_pending_focus_ = true;
        SetTimer(self->win_event_hwnd_, kFocusCoalesceTimerId, 40, nullptr);
    }
}

bool AppTracker::register_win_event_hook(HWND hwnd, UINT notify_msg, UINT uia_notify_msg, UINT desktop_switch_notify_msg) {
    if (!hwnd || !IsWindow(hwnd) || notify_msg == 0) return false;
    if (win_event_hook_ && win_event_hwnd_ == hwnd &&
        win_event_notify_msg_ == notify_msg && uia_notify_msg_ == uia_notify_msg &&
        desktop_switch_notify_msg_ == desktop_switch_notify_msg) {
        return true;
    }
    unregister_win_event_hook();
    s_win_event_instance_ = this;
    win_event_hwnd_ = hwnd;
    win_event_notify_msg_ = notify_msg;
    uia_notify_msg_ = uia_notify_msg;
    desktop_switch_notify_msg_ = desktop_switch_notify_msg;
    win_event_hook_ = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND,
        EVENT_SYSTEM_FOREGROUND,
        nullptr,
        win_event_proc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
    if (!win_event_hook_) {
        win_event_hwnd_ = nullptr;
        win_event_notify_msg_ = 0;
        uia_notify_msg_ = 0;
        desktop_switch_notify_msg_ = 0;
        if (s_win_event_instance_ == this) {
            s_win_event_instance_ = nullptr;
        }
        return false;
    }
    win_event_focus_hook_ = SetWinEventHook(
        EVENT_OBJECT_FOCUS,
        EVENT_OBJECT_FOCUS,
        nullptr,
        win_event_proc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );
    if (desktop_switch_notify_msg_ != 0) {
        win_event_desktop_hook_ = SetWinEventHook(
            EVENT_SYSTEM_DESKTOPSWITCH,
            EVENT_SYSTEM_DESKTOPSWITCH,
            nullptr,
            win_event_proc,
            0,
            0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
        );
    }
    return true;
}

void AppTracker::unregister_win_event_hook() {
    if (win_event_hwnd_ && IsWindow(win_event_hwnd_)) {
        KillTimer(win_event_hwnd_, kFocusCoalesceTimerId);
    }
    has_pending_focus_ = false;
    pending_focus_fg_ = nullptr;
    if (win_event_desktop_hook_) {
        UnhookWinEvent(win_event_desktop_hook_);
        win_event_desktop_hook_ = nullptr;
    }
    if (win_event_focus_hook_) {
        UnhookWinEvent(win_event_focus_hook_);
        win_event_focus_hook_ = nullptr;
    }
    if (win_event_hook_) {
        UnhookWinEvent(win_event_hook_);
        win_event_hook_ = nullptr;
    }
    win_event_hwnd_ = nullptr;
    win_event_notify_msg_ = 0;
    uia_notify_msg_ = 0;
    desktop_switch_notify_msg_ = 0;
    if (s_win_event_instance_ == this) {
        s_win_event_instance_ = nullptr;
    }
}

bool AppTracker::is_window_activation_event(WPARAM wParam) {
    return wParam == HSHELL_WINDOWACTIVATED || wParam == kShellRudeAppActivated;
}

ForegroundInfo AppTracker::query_window_info(HWND candidate_hwnd) {
    ForegroundInfo info;
    HWND hwnd = (candidate_hwnd && IsWindow(candidate_hwnd)) ? candidate_hwnd : GetForegroundWindow();
    if (!hwnd) return info;

    info.hwnd = hwnd;
    info.window_class = query_window_class_utf8(hwnd);

    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    info.pid = static_cast<uint32_t>(pid);
    info.exe_name = query_process_exe_lower(pid);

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

    // UWP Store apps often wrap their CoreWindow inside ApplicationFrameHost.exe.
    if (info.exe_name == "applicationframehost.exe") {
        resolve_uwp_child_foreground(hwnd, pid, focus_hwnd, info);
    }

    const bool uia_pwd = query_cached_uia_password_state(hwnd);
    const bool is_content_focus =
        (info.focus_class == "Chrome_RenderWidgetHostHWND") ||
        (info.focus_class == "MozillaContentWindowClass") ||
        (info.focus_class == "MozillaCompositorWindowClass");
    const bool uia_url = !is_content_focus && query_cached_uia_url_bar_state(hwnd);
    info.is_password_field = es_pwd || uia_pwd;
    info.is_url_or_password_field =
        info.is_password_field || uia_url || InputSender::is_url_bar_focus_class(info.focus_class);

    if (s_win_event_instance_) {
        s_win_event_instance_->schedule_uia_probe(hwnd, pid, info.exe_name);
    }

    return info;
}

bool AppTracker::handle_shell_hook_message(WPARAM wParam, LPARAM lParam) {
    if (!is_window_activation_event(wParam)) {
        return false;
    }
    HWND activated = reinterpret_cast<HWND>(lParam);
    ForegroundInfo fg = query_window_info(activated);
    if (!fg.hwnd && fg.exe_name.empty() && fg.window_class.empty()) {
        return false;
    }
    return on_foreground_changed(fg);
}

bool AppTracker::refresh_from_os() {
    ForegroundInfo fg = query_window_info(nullptr);
    if (!fg.hwnd && fg.exe_name.empty() && fg.window_class.empty()) {
        return false;
    }
    return on_foreground_changed(fg);
}

bool AppTracker::is_excluded_exe(const std::string& exe_lower) const {
    if (exe_lower.empty()) return false;
    if (excluded_apps_.count(exe_lower) > 0) return true;
    std::string stem = stem_if_exe(exe_lower);
    if (stem != exe_lower && excluded_apps_.count(stem) > 0) return true;
    return false;
}

const AppRule* AppTracker::find_rule(const std::string& exe_lower) const {
    if (exe_lower.empty()) return nullptr;
    auto it = special_rules_.find(exe_lower);
    if (it != special_rules_.end()) return &it->second;
    std::string stem = stem_if_exe(exe_lower);
    if (stem != exe_lower) {
        it = special_rules_.find(stem);
        if (it != special_rules_.end()) return &it->second;
    }
    return nullptr;
}

void AppTracker::evict_if_needed() {
    while (lru_list_.size() > max_app_memory_) {
        const auto& back = lru_list_.back();
        lru_index_.erase(back.first);
        lru_list_.pop_back();
    }
}

void AppTracker::record_memory(const std::string& exe_lower, bool enabled) {
    if (exe_lower.empty()) return;
    auto it = lru_index_.find(exe_lower);
    if (it != lru_index_.end()) {
        it->second->second = enabled;
        lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
    } else {
        lru_list_.emplace_front(exe_lower, enabled);
        lru_index_[exe_lower] = lru_list_.begin();
        evict_if_needed();
    }
}

bool AppTracker::try_get_remembered_state(const std::string& exe_name, bool& out_enabled) const {
    std::string exe = normalize_exe_name(exe_name);
    if (exe.empty()) return false;
    auto it = lru_index_.find(exe);
    if (it == lru_index_.end()) return false;
    out_enabled = it->second->second;
    return true;
}

std::map<std::string, bool> AppTracker::export_per_app_states() const {
    std::map<std::string, bool> out;
    for (const auto& entry : lru_list_) {
        out[entry.first] = entry.second;
    }
    return out;
}

AppEffectiveState AppTracker::evaluate(const ForegroundInfo& fg_in) const {
    ForegroundInfo fg = fg_in;
    fg.exe_name = normalize_exe_name(fg_in.exe_name);

    AppEffectiveState st;
    st.foreground = fg;

    const bool in_excluded = is_excluded_exe(fg.exe_name);
    const AppRule* rule = find_rule(fg.exe_name);
    st.has_special_rule = (rule != nullptr);

    if (rule) {
        st.force_off = rule->force_off;
        st.force_vi = rule->force_vi && !rule->force_off;
    }

    st.excluded = st.force_off || (in_excluded && !st.force_vi);

    const bool pwd_bypass = fg.is_password_field;
    const bool url_bar_bypass = auto_disable_url_bar_ &&
                                (fg.is_url_or_password_field ||
                                 InputSender::is_url_bar_focus_class(fg.focus_class));

    if (st.excluded || pwd_bypass) {
        st.enabled = false;
    } else if (url_bar_bypass && !st.force_vi) {
        st.enabled = false;
    } else if (st.force_vi) {
        st.enabled = true;
    } else if (per_app_remember_ && !fg.exe_name.empty()) {
        auto it = lru_index_.find(fg.exe_name);
        if (it != lru_index_.end()) {
            st.enabled = it->second->second;
            st.from_memory = true;
        } else {
            st.enabled = default_enabled_;
        }
    } else {
        st.enabled = default_enabled_;
    }

    if (rule && rule->input_method_override >= LOTUS_IM_TELEX &&
        rule->input_method_override <= LOTUS_IM_TELEX_VNI) {
        st.input_method = rule->input_method_override;
    } else {
        st.input_method = global_input_method_;
    }

    const bool detected_browser =
        InputSender::is_browser_process_name(fg.exe_name) ||
        InputSender::is_browser_window_class(fg.window_class) ||
        InputSender::is_browser_window_class(fg.focus_class);
    st.browser_mitigation = (rule && rule->browser_mitigation) || (ime_browser_ && detected_browser);

    const bool detected_uwp = is_uwp_process_or_class(fg.exe_name, fg.window_class, fg.focus_class);
    st.uwp_mode = (rule && rule->uwp_mode) || (ime_uwp_ && detected_uwp);

    return st;
}

AppEffectiveState AppTracker::compute_and_touch(const ForegroundInfo& fg_in) {
    AppEffectiveState st = evaluate(fg_in);
    const std::string& exe = st.foreground.exe_name;
    const bool url_bar_bypass = auto_disable_url_bar_ &&
                                (st.foreground.is_url_or_password_field ||
                                 InputSender::is_url_bar_focus_class(st.foreground.focus_class));
    if (per_app_remember_ && !exe.empty() && !st.excluded && !st.force_vi && !url_bar_bypass &&
        !is_transient_system_process(exe)) {
        auto it = lru_index_.find(exe);
        if (it != lru_index_.end()) {
            lru_list_.splice(lru_list_.begin(), lru_list_, it->second);
        } else {
            record_memory(exe, st.enabled);
        }
    }
    return st;
}

bool AppTracker::on_foreground_changed(const ForegroundInfo& fg_in) {
    ForegroundInfo normalized = fg_in;
    normalized.exe_name = normalize_exe_name(fg_in.exe_name);

    bool changed = !has_foreground_ ||
                   normalized.hwnd != current_state_.foreground.hwnd ||
                   normalized.exe_name != current_state_.foreground.exe_name ||
                   normalized.window_class != current_state_.foreground.window_class ||
                   normalized.focus_class != current_state_.foreground.focus_class ||
                   normalized.is_password_field != current_state_.foreground.is_password_field ||
                   normalized.is_url_or_password_field != current_state_.foreground.is_url_or_password_field;

    if (!changed) {
        return false;
    }

    has_foreground_ = true;
    current_state_ = compute_and_touch(normalized);
    return true;
}

bool AppTracker::on_foreground_changed(
    const std::string& exe_name,
    const std::string& window_class,
    const std::string& focus_class
) {
    ForegroundInfo fg;
    fg.exe_name = exe_name;
    fg.window_class = window_class;
    fg.focus_class = focus_class;
    return on_foreground_changed(fg);
}

bool AppTracker::apply_manual_toggle(const std::string& exe_name, bool enabled) {
    std::string exe = normalize_exe_name(exe_name);
    if (exe.empty() && has_foreground_) {
        exe = current_state_.foreground.exe_name;
    }

    const AppRule* rule = find_rule(exe);
    const bool forced_off = (rule && rule->force_off) ||
                            (is_excluded_exe(exe) && !(rule && rule->force_vi));
    if (forced_off) {
        if (has_foreground_ && exe == current_state_.foreground.exe_name) {
            current_state_.enabled = false;
        }
        return false;
    }

    if (per_app_remember_ && !exe.empty() && !is_transient_system_process(exe)) {
        record_memory(exe, enabled);
    } else {
        default_enabled_ = enabled;
    }

    if (has_foreground_ && exe == current_state_.foreground.exe_name) {
        current_state_.enabled = enabled;
        current_state_.from_memory = per_app_remember_;
    }
    return enabled;
}

WinConfig AppTracker::build_effective_config(const WinConfig& base_cfg) const {
    WinConfig out = base_cfg;
    out.per_app_remember = per_app_remember_;
    out.per_app_states = export_per_app_states();
    out.special_cases = to_win_config_special_cases(special_rules_);

    out.excluded_apps.clear();
    for (const std::string& ex : excluded_apps_) {
        const AppRule* rule = find_rule(ex);
        if (rule && rule->force_vi && !rule->force_off) {
            continue;
        }
        out.excluded_apps.push_back(ex);
    }

    if (!has_foreground_) {
        return out;
    }

    out.enabled = current_state_.enabled;
    out.input_method = current_state_.input_method;
    if (current_state_.browser_mitigation) {
        out.ime_browser = true;
    }
    if (current_state_.uwp_mode) {
        out.ime_uwp = true;
    }

    const std::string& exe = current_state_.foreground.exe_name;
    if (!exe.empty()) {
        if (current_state_.excluded) {
            out.special_cases[exe].enabled_override = 0;
        } else if (current_state_.force_vi) {
            out.special_cases[exe].enabled_override = 1;
            out.excluded_apps.erase(
                std::remove(out.excluded_apps.begin(), out.excluded_apps.end(), exe),
                out.excluded_apps.end()
            );
        }
        const AppRule* explicit_rule = find_rule(exe);
        if (explicit_rule && explicit_rule->browser_mitigation) {
            out.special_cases[exe].browser_fix = true;
        }
        if (current_state_.uwp_mode) {
            out.special_cases[exe].force_direct = true;
        }
    }
    return out;
}

} // namespace lotus::win
