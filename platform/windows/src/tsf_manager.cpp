#include "tsf_manager.h"

#include <sddl.h>
#include <shellapi.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <new>

#include "hook_engine.h"

#ifndef PIPE_REJECT_REMOTE_CLIENTS
#define PIPE_REJECT_REMOTE_CLIENTS 0x00000008u
#endif

namespace lotus::win {

namespace {

std::wstring utf8_to_wide_local(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), &wide[0], needed);
    return wide;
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

std::string wide_buf_to_utf8_safe(const wchar_t* wstr, size_t max_wchars) {
    if (!wstr || max_wchars == 0 || wstr[0] == L'\0') return {};
    size_t bounded = ::wcsnlen(wstr, max_wchars);
    if (bounded == 0) return {};
    return wide_to_utf8_local(wstr, static_cast<int>(bounded));
}

std::string normalize_exe_lower(const std::string& raw) {
    size_t slash = raw.find_last_of("\\/");
    std::string base = (slash != std::string::npos) ? raw.substr(slash + 1) : raw;
    return WinConfigManager::to_lower_ascii(base);
}

std::string query_process_basename_lower_by_pid(uint32_t pid) {
    if (pid == 0) return {};
    HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hproc) return {};
    FILETIME ft_create{}, ft_exit{}, ft_kern{}, ft_user{};
    const bool has_time = (GetProcessTimes(hproc, &ft_create, &ft_exit, &ft_kern, &ft_user) != FALSE);
    const uint64_t create_ts = has_time
        ? (static_cast<uint64_t>(ft_create.dwHighDateTime) << 32) | static_cast<uint64_t>(ft_create.dwLowDateTime)
        : 0u;

    struct PidCacheEntry {
        uint32_t pid = 0;
        uint64_t create_ts = 0;
        uint64_t last_seq = 0;
        std::string exe_lower;
    };
    static std::mutex s_pid_cache_mu;
    static std::array<PidCacheEntry, 32> s_pid_cache{};
    static uint64_t s_pid_cache_seq = 0;

    if (has_time) {
        std::lock_guard<std::mutex> g(s_pid_cache_mu);
        for (auto& e : s_pid_cache) {
            if (e.pid == pid && e.create_ts == create_ts && !e.exe_lower.empty()) {
                e.last_seq = ++s_pid_cache_seq;
                CloseHandle(hproc);
                return e.exe_lower;
            }
        }
    }

    wchar_t stack_path[MAX_PATH]{};
    DWORD cap = MAX_PATH;
    std::string out;
    if (QueryFullProcessImageNameW(hproc, 0, stack_path, &cap) && cap > 0 && cap < MAX_PATH) {
        out = normalize_exe_lower(wide_to_utf8_local(stack_path, static_cast<int>(cap)));
    } else if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<wchar_t> path(1024, L'\0');
        cap = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(hproc, 0, path.data(), &cap) && cap > 0 && cap < path.size()) {
            out = normalize_exe_lower(wide_to_utf8_local(path.data(), static_cast<int>(cap)));
        }
    }
    CloseHandle(hproc);

    if (has_time && !out.empty()) {
        std::lock_guard<std::mutex> g(s_pid_cache_mu);
        size_t slot = 0;
        for (size_t i = 0; i < s_pid_cache.size(); ++i) {
            if (s_pid_cache[i].pid == 0 || s_pid_cache[i].pid == pid) {
                slot = i;
                break;
            }
            if (s_pid_cache[i].last_seq < s_pid_cache[slot].last_seq) {
                slot = i;
            }
        }
        s_pid_cache[slot].pid = pid;
        s_pid_cache[slot].create_ts = create_ts;
        s_pid_cache[slot].last_seq = ++s_pid_cache_seq;
        s_pid_cache[slot].exe_lower = out;
    }
    return out;
}

bool contains_ci_local(const std::string& haystack, const char* needle) {
    if (!needle || needle[0] == '\0') return false;
    std::string h = WinConfigManager::to_lower_ascii(haystack);
    std::string n = WinConfigManager::to_lower_ascii(needle);
    return h.find(n) != std::string::npos;
}

bool is_navigation_or_action_vk_local(uint32_t vk) {
    if (vk == VK_RETURN || vk == VK_TAB || vk == VK_DELETE || vk == VK_ESCAPE) {
        return true;
    }
    if (vk >= VK_PRIOR && vk <= VK_DOWN) {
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

void write_utf16_response(const std::string& utf8, wchar_t* dst, size_t dst_cap, uint32_t& out_len) {
    out_len = 0;
    if (!dst || dst_cap == 0) return;
    dst[0] = L'\0';
    if (utf8.empty()) return;

    std::vector<uint16_t> units = InputSender::utf8_to_utf16(utf8);
    size_t copy_n = units.size();
    if (copy_n + 1 > dst_cap) {
        copy_n = dst_cap - 1;
    }
    for (size_t i = 0; i < copy_n; ++i) {
        dst[i] = static_cast<wchar_t>(units[i]);
    }
    dst[copy_n] = L'\0';
    out_len = static_cast<uint32_t>(copy_n);
}

bool file_exists_utf8(const std::string& path_utf8) {
    std::wstring wp = utf8_to_wide_local(path_utf8);
    if (wp.empty()) return false;
    DWORD attrs = GetFileAttributesW(wp.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) &&
           ((attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0);
}

bool check_clsid_reg_key(HKEY root, const wchar_t* subkey, REGSAM extra_flags = 0) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ | extra_flags, &hk) == ERROR_SUCCESS && hk) {
        wchar_t val[MAX_PATH * 2]{};
        DWORD type = 0;
        DWORD bytes = sizeof(val);
        LONG rc = RegQueryValueExW(hk, nullptr, nullptr, &type, reinterpret_cast<LPBYTE>(val), &bytes);
        RegCloseKey(hk);
        if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && val[0] != L'\0') {
            wchar_t expanded[MAX_PATH * 2]{};
            const wchar_t* path_w = val;
            if (type == REG_EXPAND_SZ &&
                ExpandEnvironmentStringsW(val, expanded, static_cast<DWORD>(sizeof(expanded) / sizeof(expanded[0]))) > 0) {
                path_w = expanded;
            }
            DWORD attrs = GetFileAttributesW(path_w);
            return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
        }
        return false;
    }
    return false;
}

std::wstring current_user_sid_string_w() {
    std::wstring sid_str;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) || !token) {
        return sid_str;
    }
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (needed > 0) {
        std::vector<uint8_t> buf(needed);
        if (GetTokenInformation(token, TokenUser, buf.data(), needed, &needed)) {
            const auto* tu = reinterpret_cast<const TOKEN_USER*>(buf.data());
            LPWSTR raw_sid = nullptr;
            if (tu->User.Sid && ConvertSidToStringSidW(tu->User.Sid, &raw_sid) && raw_sid) {
                sid_str = raw_sid;
                LocalFree(raw_sid);
            }
        }
    }
    CloseHandle(token);
    return sid_str;
}

// Object-type-specific SDDL builders (never grant AU broad access or pipe 0x4 FILE_CREATE_PIPE_INSTANCE):
// - Named Pipe: 0x0012019b grants R/W pipe I/O without bit 0x4 (FILE_CREATE_PIPE_INSTANCE).
// - RW SHM / Mutex / Event: GA for SY/BA/UserSID, 0x0012019f for AC/S-1-15-2-2.
// - Fast-State RO SHM: 0x00020005 (READ_CONTROL | SECTION_QUERY | SECTION_MAP_READ) for UserSID/AC/S-1-15-2-2.
enum class IpcSdKind {
    SharedRwObjects,
    FastReadOnlySection,
    NamedPipe
};

PSECURITY_DESCRIPTOR create_ipc_security_descriptor(IpcSdKind kind) {
    const std::wstring user_sid = current_user_sid_string_w();
    if (user_sid.empty()) {
        return nullptr;
    }

    std::wstring sddl;
    switch (kind) {
        case IpcSdKind::NamedPipe:
            sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x0012019b;;;" + user_sid +
                   L")(A;;0x0012019b;;;AC)(A;;0x0012019b;;;S-1-15-2-2)S:(ML;;NW;;;LW)";
            break;
        case IpcSdKind::FastReadOnlySection:
            sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00020005;;;" + user_sid +
                   L")(A;;0x00020005;;;AC)(A;;0x00020005;;;S-1-15-2-2)S:(ML;;NW;;;LW)";
            break;
        case IpcSdKind::SharedRwObjects:
        default:
            // Shared RW memory, mutex, and events are restricted to Medium IL and the current user SID (never Low-IL or AppContainer).
            sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;" + user_sid + L")S:(ML;;NW;;;ME)";
            break;
    }

    PSECURITY_DESCRIPTOR p_sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.c_str(), SDDL_REVISION_1, &p_sd, nullptr)) {
        return nullptr;
    }
    return p_sd;
}

} // namespace

// ============================================================================
// Command Runners for regsvr32
// ============================================================================

bool Win32TsfCommandRunner::run(
    const std::string& executable_utf8,
    const std::string& args_utf8,
    int& out_exit_code
) {
    out_exit_code = -1;
    std::wstring exe_w = utf8_to_wide_local(executable_utf8);
    std::wstring args_w = utf8_to_wide_local(args_utf8);
    if (exe_w.empty()) return false;

    std::wstring cmdline = L"\"" + exe_w + L"\"";
    if (!args_w.empty()) {
        cmdline += L" " + args_w;
    }

    std::vector<wchar_t> cmd_buf(cmdline.begin(), cmdline.end());
    cmd_buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    BOOL created = CreateProcessW(
        exe_w.c_str(),
        cmd_buf.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi
    );
    if (!created) {
        return false;
    }

    DWORD w = WaitForSingleObject(pi.hProcess, 5000);
    if (w != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        out_exit_code = -1;
        return false;
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (allow_uac_elevation_ && exit_code == 5u) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
        sei.lpVerb = L"runas";
        sei.lpFile = exe_w.c_str();
        sei.lpParameters = args_w.c_str();
        sei.nShow = SW_HIDE;
        if (ShellExecuteExW(&sei) && sei.hProcess) {
            DWORD uw = WaitForSingleObject(sei.hProcess, 15000);
            if (uw != WAIT_OBJECT_0) {
                TerminateProcess(sei.hProcess, 1);
                CloseHandle(sei.hProcess);
                out_exit_code = -1;
                return false;
            }
            DWORD u_exit = 1;
            GetExitCodeProcess(sei.hProcess, &u_exit);
            CloseHandle(sei.hProcess);
            out_exit_code = static_cast<int>(u_exit);
            return true;
        }
    }

    out_exit_code = static_cast<int>(exit_code);
    return true;
}

bool RecordingTsfCommandRunner::run(
    const std::string& executable_utf8,
    const std::string& args_utf8,
    int& out_exit_code
) {
    calls.push_back(Call{ executable_utf8, args_utf8 });
    out_exit_code = next_exit_code;
    return next_run_ok;
}

// ============================================================================
// TsfManager
// ============================================================================

TsfManager::TsfManager(ITsfCommandRunner* cmd_runner)
    : cmd_runner_(cmd_runner ? cmd_runner : &default_cmd_runner_) {
    cfg_ = WinConfigManager::default_config();
}

TsfManager::~TsfManager() {
    stop();
    std::lock_guard<std::mutex> lock(state_mutex_);
    destroy_all_sessions_locked();
}

void TsfManager::set_command_runner(ITsfCommandRunner* runner) {
    cmd_runner_ = runner ? runner : &default_cmd_runner_;
}

void TsfManager::set_freshness_window_ms(uint64_t window_ms) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    freshness_window_ms_ = window_ms;
}

uint64_t TsfManager::freshness_window_ms() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return freshness_window_ms_;
}

uint64_t TsfManager::make_client_key(uint32_t pid, uint32_t hwnd_low32) {
    return (static_cast<uint64_t>(pid) << 32) | static_cast<uint64_t>(hwnd_low32);
}

void TsfManager::publish_shared_config_state_locked() {
    if (view_) {
        view_->global_use_ime = cfg_.use_ime ? 1u : 0u;
        view_->global_enabled = cfg_.enabled ? 1u : 0u;
        view_->server_config_gen = config_gen_;
    }
    if (fast_view_) {
        InterlockedExchange(&fast_view_->global_use_ime, cfg_.use_ime ? 1L : 0L);
        InterlockedExchange(&fast_view_->global_enabled, cfg_.enabled ? 1L : 0L);
        InterlockedExchange(&fast_view_->server_config_gen, static_cast<LONG>(config_gen_));
    }
}

void TsfManager::publish_fast_snapshot_locked() {
    fast_active_pid_.store(active_client_.pid, std::memory_order_relaxed);
    fast_active_hwnd_low32_.store(active_client_.hwnd_low32, std::memory_order_relaxed);
    fast_heartbeat_ms_.store(active_client_.heartbeat_ms, std::memory_order_relaxed);
    uint32_t flags = 0u;
    if (running_.load(std::memory_order_relaxed)) flags |= 1u;
    if (cfg_.use_ime) flags |= 2u;
    if (active_client_.focused && active_client_.pid != 0) flags |= 4u;
    if (is_uwp_process_or_class(active_client_.exe_name, active_client_.window_class, active_client_.focus_class)) {
        flags |= 8u;
    }
    if (active_client_.focused && active_client_.pid != 0) {
        ClientPolicy pol = evaluate_policy_locked(
            active_client_.exe_name,
            active_client_.window_class,
            active_client_.focus_class
        );
        if (pol.policy_active) {
            flags |= 16u;
        }
    }
    fast_flags_.store(flags, std::memory_order_release);

    uint32_t cur_seq = fg_snap_.seq.load(std::memory_order_relaxed);
    fg_snap_.seq.store(cur_seq + 1u, std::memory_order_release);
    fg_snap_.pid = active_client_.pid;
    fg_snap_.hwnd_low32 = active_client_.hwnd_low32;
    fg_snap_.heartbeat_ms = active_client_.heartbeat_ms;
    fg_snap_.freshness_window_ms = freshness_window_ms_;
    fg_snap_.running = running_.load(std::memory_order_relaxed);
    fg_snap_.use_ime = cfg_.use_ime;
    fg_snap_.ime_browser = cfg_.ime_browser;
    fg_snap_.ime_uwp = cfg_.ime_uwp;
    fg_snap_.focused = active_client_.focused;
    fg_snap_.is_uwp = is_uwp_process_or_class(
        active_client_.exe_name, active_client_.window_class, active_client_.focus_class
    );
    fg_snap_.policy_active = ((flags & 16u) != 0u);
    std::snprintf(fg_snap_.exe_name, sizeof(fg_snap_.exe_name), "%s", active_client_.exe_name.c_str());
    std::snprintf(fg_snap_.window_class, sizeof(fg_snap_.window_class), "%s", active_client_.window_class.c_str());
    std::snprintf(fg_snap_.focus_class, sizeof(fg_snap_.focus_class), "%s", active_client_.focus_class.c_str());
    fg_snap_.seq.store(cur_seq + 2u, std::memory_order_release);
}

void TsfManager::apply_config(const WinConfig& cfg) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    ++config_gen_;
    sync_session_settings_locked();
    publish_shared_config_state_locked();
    publish_fast_snapshot_locked();
}

void TsfManager::set_macros(const LotusMacroTable& macros) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    macros_ = macros;
    lotus_macro_table_rebuild_index(&macros_);
}

void TsfManager::sync_entry_settings_locked(TsfSessionEntry& entry, int input_method_override) {
    if (!entry.session) return;
    int eff_im = (input_method_override >= 0) ? input_method_override : cfg_.input_method;
    entry.effective_input_method = eff_im;
    lotuskey_set_input_method(entry.session, lotus_resolve_effective_input_method(eff_im));
    lotuskey_set_grammar_profile(
        entry.session,
        cfg_.free_tone_marking ? LOTUSKEY_GRAMMAR_SEN_FLEX : LOTUSKEY_GRAMMAR_CLASSIC
    );
    lotuskey_set_smart_bilingual(entry.session, cfg_.smart_bilingual);
    lotuskey_set_modern_orthography(entry.session, cfg_.modern_orthography);
    lotuskey_set_quick_telex(entry.session, false);
}

void TsfManager::sync_session_settings_locked() {
    for (auto& entry : sessions_) {
        sync_entry_settings_locked(entry, -1);
    }
}

void TsfManager::reset_entry_locked(TsfSessionEntry& entry) {
    if (entry.session) {
        lotuskey_reset_session(entry.session);
    }
    entry.prev_composed.clear();
    SecureZeroMemory(entry.raw_typed, sizeof(entry.raw_typed));
    entry.raw_typed_len = 0;
    SecureZeroMemory(entry.off_mode_raw, sizeof(entry.off_mode_raw));
    entry.off_mode_raw_len = 0;
    entry.last_off_test_vk = 0;
    entry.last_off_test_ts = 0;
    entry.last_bracket_key = 0;
    entry.replayed_after_backspace = false;
}

void TsfManager::reset_session() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    reset_session_locked();
}

void TsfManager::reset_session_locked() {
    for (auto& entry : sessions_) {
        reset_entry_locked(entry);
    }
}

void TsfManager::destroy_all_sessions_locked() {
    for (auto& entry : sessions_) {
        SecureZeroMemory(entry.raw_typed, sizeof(entry.raw_typed));
        SecureZeroMemory(entry.off_mode_raw, sizeof(entry.off_mode_raw));
        if (entry.session) {
            lotuskey_destroy_session(entry.session);
            entry.session = nullptr;
        }
    }
    sessions_.clear();
}

TsfManager::TsfSessionEntry* TsfManager::find_session_locked(uint32_t pid, uint32_t hwnd_low32) {
    uint64_t key = make_client_key(pid, hwnd_low32);
    for (auto& entry : sessions_) {
        if (entry.client_key == key) {
            return &entry;
        }
    }
    return nullptr;
}

TsfManager::TsfSessionEntry& TsfManager::acquire_session_locked(
    uint32_t pid,
    uint32_t hwnd_low32,
    int input_method_override
) {
    uint64_t key = make_client_key(pid, hwnd_low32);
    const int wanted_im = (input_method_override >= 0) ? input_method_override : cfg_.input_method;
    for (auto& entry : sessions_) {
        if (entry.client_key == key) {
            entry.last_used_seq = ++session_lru_seq_;
            if (entry.effective_input_method != wanted_im) {
                sync_entry_settings_locked(entry, input_method_override);
            }
            return entry;
        }
    }

    if (sessions_.size() >= kMaxClientSessions) {
        size_t victim = 0;
        for (size_t i = 1; i < sessions_.size(); ++i) {
            if (sessions_[i].last_used_seq < sessions_[victim].last_used_seq) {
                victim = i;
            }
        }
        if (sessions_[victim].session) {
            lotuskey_destroy_session(sessions_[victim].session);
            sessions_[victim].session = nullptr;
        }
        sessions_.erase(sessions_.begin() + static_cast<ptrdiff_t>(victim));
    }

    TsfSessionEntry created{};
    created.client_key = key;
    created.client_pid = pid;
    created.hwnd_low32 = hwnd_low32;
    created.last_used_seq = ++session_lru_seq_;
    created.session = lotuskey_create_session();
    sync_entry_settings_locked(created, input_method_override);
    sessions_.push_back(std::move(created));
    return sessions_.back();
}

bool TsfManager::is_composing_locked(const TsfSessionEntry* entry) const {
    return (entry && entry->session) ? lotuskey_is_composing(entry->session) : false;
}

std::string TsfManager::convert_to_target_charset_locked(const char* utf8) const {
    if (!utf8 || utf8[0] == '\0') return {};
    if (cfg_.charset == LOTUS_CHARSET_UNICODE) {
        return std::string(utf8);
    }
    char buf[1024]{};
    lotus_convert_charset(utf8, cfg_.charset, buf, sizeof(buf));
    return std::string(buf);
}

std::string TsfManager::finalize_commit_utf8_locked(TsfSessionEntry& entry, bool apply_macro) {
    char raw_copy[512]{};
    if (entry.raw_typed_len > 0) {
        std::snprintf(raw_copy, sizeof(raw_copy), "%s", entry.raw_typed);
    } else if (entry.session) {
        const char* r = lotuskey_get_raw_text(entry.session);
        if (r) std::snprintf(raw_copy, sizeof(raw_copy), "%s", r);
    }

    lotuskey_commit_word(entry.session);
    const char* committed = lotuskey_get_last_text(entry.session);
    std::string final_utf8 = committed ? committed : entry.prev_composed;

    if (apply_macro && cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO) {
        char expanded[512]{};
        if (lotus_rules_macro_expand_word(
                &macros_,
                cfg_.macro_enabled,
                cfg_.auto_capitalize_macro,
                final_utf8.c_str(),
                raw_copy,
                expanded,
                sizeof(expanded))) {
            final_utf8 = expanded;
        }
    }
    return final_utf8;
}

bool TsfManager::is_uwp_process_or_class(
    const std::string& exe_lower,
    const std::string& window_class,
    const std::string& focus_class
) {
    if (exe_lower == "applicationframehost.exe") {
        return true;
    }
    return contains_ci_local(window_class, "ApplicationFrameWindow") ||
           contains_ci_local(window_class, "Windows.UI.Core.CoreWindow") ||
           contains_ci_local(focus_class, "Windows.UI.Core.CoreWindow") ||
           contains_ci_local(focus_class, "ApplicationFrameInputSinkWindow");
}

TsfManager::ClientPolicy TsfManager::evaluate_policy_locked(
    const std::string& exe_lower,
    const std::string& window_class,
    const std::string& focus_class
) const {
    ClientPolicy pol;

    auto strip_exe_stem = [](const std::string& s) -> std::string {
        if (s.size() > 4 && s.compare(s.size() - 4, 4, ".exe") == 0) {
            return s.substr(0, s.size() - 4);
        }
        return s;
    };
    const std::string exe_stem = strip_exe_stem(exe_lower);

    bool excluded = false;
    if (exe_lower == "lotuskey.exe" ||
        _stricmp(window_class.c_str(), "LotusKeySettingsWindow_v1") == 0 ||
        _stricmp(focus_class.c_str(), "LotusKeySettingsWindow_v1") == 0) {
        excluded = true;
    }
    for (const auto& ex : cfg_.excluded_apps) {
        if (!ex.empty() && (ex == exe_lower || (!exe_stem.empty() && strip_exe_stem(ex) == exe_stem))) {
            excluded = true;
            break;
        }
    }

    int sc_enabled_override = -1;
    int sc_im_override = -1;
    bool sc_browser_fix = false;
    bool sc_force_direct = false;
    auto sc_it = cfg_.special_cases.find(exe_lower);
    if (sc_it != cfg_.special_cases.end()) {
        sc_enabled_override = sc_it->second.enabled_override;
        sc_im_override = sc_it->second.input_method_override;
        sc_browser_fix = sc_it->second.browser_fix;
        sc_force_direct = sc_it->second.force_direct;
    }
    if (sc_enabled_override == 0) {
        excluded = true;
    }
    pol.excluded = excluded;
    pol.input_method_override = sc_im_override;

    auto is_tsf_browser_class = [](const std::string& cls) {
        return InputSender::is_browser_window_class(cls) ||
               cls == "MozillaWindowClass" ||
               cls == "mozillawindowclass";
    };
    pol.is_browser = sc_browser_fix ||
                     InputSender::is_browser_process_name(exe_lower) ||
                     is_tsf_browser_class(window_class) ||
                     is_tsf_browser_class(focus_class);

    pol.is_uwp = sc_force_direct ||
                 is_uwp_process_or_class(exe_lower, window_class, focus_class);

    pol.policy_active = cfg_.use_ime &&
                        !excluded &&
                        (sc_force_direct ||
                         (cfg_.ime_browser && pol.is_browser) ||
                         (cfg_.ime_uwp && pol.is_uwp));

    if (excluded || (cfg_.auto_disable_url_bar && InputSender::is_url_bar_focus_class(focus_class) && sc_enabled_override != 1)) {
        pol.engine_enabled = false;
    } else if (sc_enabled_override == 1) {
        pol.engine_enabled = true;
    } else if (cfg_.per_app_remember && !exe_lower.empty()) {
        auto pa_it = cfg_.per_app_states.find(exe_lower);
        pol.engine_enabled = (pa_it != cfg_.per_app_states.end()) ? pa_it->second : cfg_.enabled;
    } else {
        pol.engine_enabled = cfg_.enabled;
    }

    return pol;
}

bool TsfManager::start(const TsfIpcNames& names) {
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }

    names_ = names;

    PSECURITY_DESCRIPTOR p_sd = create_ipc_security_descriptor(IpcSdKind::SharedRwObjects);
    PSECURITY_DESCRIPTOR p_fast_sd = create_ipc_security_descriptor(IpcSdKind::FastReadOnlySection);
    if (!p_sd || !p_fast_sd) {
        if (p_sd) LocalFree(p_sd);
        if (p_fast_sd) LocalFree(p_fast_sd);
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = p_sd;
    sa.bInheritHandle = FALSE;

    SECURITY_ATTRIBUTES fast_sa{};
    fast_sa.nLength = sizeof(fast_sa);
    fast_sa.lpSecurityDescriptor = p_fast_sd;
    fast_sa.bInheritHandle = FALSE;

    auto cleanup_handles = [&]() {
        if (fast_view_) {
            UnmapViewOfFile(fast_view_);
            fast_view_ = nullptr;
        }
        if (fast_map_handle_) {
            CloseHandle(fast_map_handle_);
            fast_map_handle_ = nullptr;
        }
        if (view_) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (map_handle_) {
            CloseHandle(map_handle_);
            map_handle_ = nullptr;
        }
        if (mutex_handle_) {
            CloseHandle(mutex_handle_);
            mutex_handle_ = nullptr;
        }
        if (req_event_) {
            CloseHandle(req_event_);
            req_event_ = nullptr;
        }
        if (resp_event_) {
            CloseHandle(resp_event_);
            resp_event_ = nullptr;
        }
        if (stop_event_) {
            CloseHandle(stop_event_);
            stop_event_ = nullptr;
        }
    };

    map_handle_ = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        &sa,
        PAGE_READWRITE,
        0,
        static_cast<DWORD>(sizeof(TsfIpcSharedMemory)),
        names_.memory_name.c_str()
    );
    const DWORD map_err = GetLastError();
    if (!map_handle_ || map_err == ERROR_ALREADY_EXISTS) {
        LocalFree(p_sd);
        LocalFree(p_fast_sd);
        cleanup_handles();
        return false;
    }

    view_ = static_cast<TsfIpcSharedMemory*>(
        MapViewOfFile(map_handle_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(TsfIpcSharedMemory))
    );
    if (!view_) {
        LocalFree(p_sd);
        LocalFree(p_fast_sd);
        cleanup_handles();
        return false;
    }

    if (!names_.fast_memory_name.empty()) {
        fast_map_handle_ = CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            &fast_sa,
            PAGE_READWRITE,
            0,
            static_cast<DWORD>(sizeof(TsfIpcFastState)),
            names_.fast_memory_name.c_str()
        );
        const DWORD fast_err = GetLastError();
        if (!fast_map_handle_ || fast_err == ERROR_ALREADY_EXISTS) {
            LocalFree(p_sd);
            LocalFree(p_fast_sd);
            cleanup_handles();
            return false;
        }
        fast_view_ = static_cast<TsfIpcFastState*>(
            MapViewOfFile(fast_map_handle_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(TsfIpcFastState))
        );
        if (!fast_view_) {
            LocalFree(p_sd);
            LocalFree(p_fast_sd);
            cleanup_handles();
            return false;
        }
    }

    mutex_handle_ = CreateMutexW(&sa, FALSE, names_.mutex_name.c_str());
    const DWORD mutex_err = GetLastError();
    req_event_ = CreateEventW(&sa, FALSE, FALSE, names_.req_event_name.c_str());
    const DWORD req_err = GetLastError();
    resp_event_ = CreateEventW(&sa, TRUE, FALSE, names_.resp_event_name.c_str());
    const DWORD resp_err = GetLastError();
    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    LocalFree(p_sd);
    LocalFree(p_fast_sd);
    p_sd = nullptr;
    p_fast_sd = nullptr;

    if (!mutex_handle_ || mutex_err == ERROR_ALREADY_EXISTS ||
        !req_event_ || req_err == ERROR_ALREADY_EXISTS ||
        !resp_event_ || resp_err == ERROR_ALREADY_EXISTS ||
        !stop_event_) {
        cleanup_handles();
        return false;
    }

    new (view_) TsfIpcSharedMemory{};
    view_->magic = kTsfIpcMagic;
    view_->version = kTsfIpcVersion;
    InterlockedExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE);
    view_->server_pid = static_cast<uint32_t>(GetCurrentProcessId());
    view_->server_heartbeat_ms = static_cast<uint64_t>(GetTickCount64());
    if (fast_view_) {
        new (fast_view_) TsfIpcFastState{};
        fast_view_->magic = kTsfIpcMagic;
        fast_view_->version = kTsfIpcVersion;
    }
    running_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        publish_shared_config_state_locked();
        publish_fast_snapshot_locked();
    }
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&view_->server_alive), 1);
    if (fast_view_) {
        InterlockedExchange(&fast_view_->server_alive, 1L);
    }

    server_thread_ = std::thread(&TsfManager::server_thread_proc, this);
    if (!names_.pipe_name.empty()) {
        pipe_thread_ = std::thread(&TsfManager::pipe_thread_proc, this);
        for (int wi = 0; wi < 50; ++wi) {
            if (WaitNamedPipeW(names_.pipe_name.c_str(), 1) || GetLastError() == ERROR_PIPE_BUSY) {
                break;
            }
            Sleep(1);
        }
    }
    return true;
}

void TsfManager::stop() {
    if (!running_.load(std::memory_order_acquire)) {
        return;
    }

    running_.store(false, std::memory_order_release);
    fast_flags_.store(0u, std::memory_order_release);
    if (fast_view_) {
        InterlockedExchange(&fast_view_->server_alive, 0L);
    }
    if (view_) {
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&view_->server_alive), 0);
    }
    if (stop_event_) {
        SetEvent(stop_event_);
    }
    if (server_thread_.joinable()) {
        server_thread_.join();
    }
    if (pipe_thread_.joinable()) {
        pipe_thread_.join();
    }

    if (fast_view_) {
        UnmapViewOfFile(fast_view_);
        fast_view_ = nullptr;
    }
    if (fast_map_handle_) {
        CloseHandle(fast_map_handle_);
        fast_map_handle_ = nullptr;
    }
    if (view_) {
        UnmapViewOfFile(view_);
        view_ = nullptr;
    }
    if (map_handle_) {
        CloseHandle(map_handle_);
        map_handle_ = nullptr;
    }
    if (mutex_handle_) {
        CloseHandle(mutex_handle_);
        mutex_handle_ = nullptr;
    }
    if (req_event_) {
        CloseHandle(req_event_);
        req_event_ = nullptr;
    }
    if (resp_event_) {
        CloseHandle(resp_event_);
        resp_event_ = nullptr;
    }
    if (stop_event_) {
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
    }
}

bool TsfManager::is_running() const {
    return running_.load(std::memory_order_acquire);
}

void TsfManager::server_thread_proc() {
    HANDLE handles[2] = { stop_event_, req_event_ };

    while (running_.load(std::memory_order_acquire)) {
        DWORD wait = WaitForMultipleObjects(2, handles, FALSE, 1000);
        if (wait == WAIT_OBJECT_0 || !running_.load(std::memory_order_acquire)) {
            break;
        }
        if (wait == WAIT_TIMEOUT) {
            const uint64_t now = static_cast<uint64_t>(GetTickCount64());
            if (view_) {
                view_->server_heartbeat_ms = now;
            }
            // Background liveness refresh for idle focused TSF clients (never on WH_KEYBOARD_LL thread)
            uint32_t probe_pid = 0;
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                if (active_client_.focused && active_client_.pid != 0 &&
                    freshness_window_ms_ >= 5000u &&
                    now > active_client_.heartbeat_ms &&
                    (now - active_client_.heartbeat_ms) >= (freshness_window_ms_ / 2u)) {
                    probe_pid = active_client_.pid;
                }
            }
            if (probe_pid != 0) {
                bool alive = false;
                HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, probe_pid);
                if (hproc) {
                    DWORD exit_code = 0;
                    alive = (GetExitCodeProcess(hproc, &exit_code) && exit_code == STILL_ACTIVE);
                    CloseHandle(hproc);
                } else if (GetLastError() == ERROR_ACCESS_DENIED) {
                    // Protected / elevated process still exists
                    alive = true;
                }
                std::lock_guard<std::mutex> lock(state_mutex_);
                if (active_client_.pid == probe_pid) {
                    if (alive) {
                        active_client_.heartbeat_ms = now;
                    } else {
                        active_client_.focused = false;
                        active_client_.composing = false;
                    }
                    publish_fast_snapshot_locked();
                }
            }
            continue;
        }
        if (wait != WAIT_OBJECT_0 + 1 || !view_) {
            continue;
        }

        if (InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_PROCESSING, TSF_IPC_SLOT_REQ_PENDING) !=
            TSF_IPC_SLOT_REQ_PENDING) {
            InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_TIMED_OUT);
            continue;
        }

        uint32_t my_seq = view_->seq_id;
        TsfIpcRequest local_req = view_->req;

        TsfIpcResponse local_resp = handle_request(local_req);

        TsfClientState snapshot;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            snapshot = active_client_;
        }

        if (view_->slot_state == TSF_IPC_SLOT_PROCESSING && view_->seq_id == my_seq) {
            view_->resp = local_resp;
            view_->resp_seq_id = my_seq;
            view_->active_client_pid = snapshot.pid;
            view_->active_hwnd_low32 = snapshot.hwnd_low32;
            view_->active_client_focused = snapshot.focused ? 1u : 0u;
            view_->active_client_heartbeat_ms = snapshot.heartbeat_ms;
            view_->server_heartbeat_ms = static_cast<uint64_t>(GetTickCount64());

            if (InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_RESP_READY, TSF_IPC_SLOT_PROCESSING) ==
                TSF_IPC_SLOT_PROCESSING) {
                SetEvent(resp_event_);
            } else {
                InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_TIMED_OUT);
            }
        } else {
            InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE, TSF_IPC_SLOT_TIMED_OUT);
        }
    }
}

void TsfManager::pipe_thread_proc() {
    PSECURITY_DESCRIPTOR p_sd = create_ipc_security_descriptor(IpcSdKind::NamedPipe);
    if (!p_sd) {
        return;
    }
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = p_sd;
    sa.bInheritHandle = FALSE;

    // Resolve current user SID & session ID once for per-client authentication
    DWORD self_session_id = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &self_session_id);
    std::vector<uint8_t> self_user_buf;
    PSID self_user_sid = nullptr;
    {
        HANDLE tok = nullptr;
        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok) && tok) {
            DWORD needed = 0;
            GetTokenInformation(tok, TokenUser, nullptr, 0, &needed);
            if (needed > 0) {
                self_user_buf.resize(needed);
                if (GetTokenInformation(tok, TokenUser, self_user_buf.data(), needed, &needed)) {
                    self_user_sid = reinterpret_cast<const TOKEN_USER*>(self_user_buf.data())->User.Sid;
                }
            }
            CloseHandle(tok);
        }
    }

    using FnGetPipeClientSessionId = BOOL(WINAPI*)(HANDLE, PULONG);
    auto p_get_pipe_sess = reinterpret_cast<FnGetPipeClientSessionId>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetNamedPipeClientSessionId"))
    );

    auto authenticate_pipe_client = [&](HANDLE pipe, uint32_t& out_pid) -> bool {
        out_pid = 0;
        ULONG pid = 0;
        if (!GetNamedPipeClientProcessId(pipe, &pid) || pid == 0) {
            return false;
        }
        if (p_get_pipe_sess) {
            ULONG csess = 0;
            if (!p_get_pipe_sess(pipe, &csess) || csess != self_session_id) {
                return false;
            }
        }
        if (self_user_sid) {
            if (!ImpersonateNamedPipeClient(pipe)) {
                return false;
            }
            bool sid_ok = false;
            HANDLE tok = nullptr;
            if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &tok) && tok) {
                DWORD needed = 0;
                GetTokenInformation(tok, TokenUser, nullptr, 0, &needed);
                if (needed > 0) {
                    std::vector<uint8_t> cbuf(needed);
                    if (GetTokenInformation(tok, TokenUser, cbuf.data(), needed, &needed)) {
                        PSID csid = reinterpret_cast<const TOKEN_USER*>(cbuf.data())->User.Sid;
                        if (csid && EqualSid(self_user_sid, csid)) {
                            sid_ok = true;
                        }
                    }
                }
                CloseHandle(tok);
            }
            RevertToSelf();
            if (!sid_ok) {
                return false;
            }
        }
        out_pid = static_cast<uint32_t>(pid);
        return true;
    };

    constexpr size_t kPipeInstances = 4;
    struct PipeInstance {
        HANDLE pipe = INVALID_HANDLE_VALUE;
        HANDLE ev = nullptr;
        OVERLAPPED ov{};
        bool pending_io = false;
        bool connected = false;
        bool reading = false;
        uint32_t client_pid = 0;
        std::string cached_exe;
        TsfIpcRequest req{};
    };
    std::array<PipeInstance, kPipeInstances> pool{};
    for (size_t i = 0; i < kPipeInstances; ++i) {
        pool[i].ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD open_mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (i == 0 ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0u);
        pool[i].pipe = CreateNamedPipeW(
            names_.pipe_name.c_str(),
            open_mode,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            8,
            static_cast<DWORD>(sizeof(TsfIpcResponse)),
            static_cast<DWORD>(sizeof(TsfIpcRequest)),
            50,
            &sa
        );
    }

    auto start_connect = [&](PipeInstance& inst) {
        if (inst.pipe == INVALID_HANDLE_VALUE || !inst.ev) return;
        inst.connected = false;
        inst.reading = false;
        inst.pending_io = false;
        inst.client_pid = 0;
        inst.cached_exe.clear();
        ResetEvent(inst.ev);
        inst.ov = OVERLAPPED{};
        inst.ov.hEvent = inst.ev;
        BOOL c = ConnectNamedPipe(inst.pipe, &inst.ov);
        if (c) {
            inst.connected = true;
        } else {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                inst.pending_io = true;
            } else if (err == ERROR_PIPE_CONNECTED) {
                inst.connected = true;
            } else {
                DisconnectNamedPipe(inst.pipe);
            }
        }
    };

    auto disconnect_and_rearm = [&](PipeInstance& inst) {
        if (inst.pending_io) {
            CancelIo(inst.pipe);
            DWORD dummy = 0;
            GetOverlappedResult(inst.pipe, &inst.ov, &dummy, TRUE);
            inst.pending_io = false;
        }
        DisconnectNamedPipe(inst.pipe);
        start_connect(inst);
    };

    auto authenticate_and_handle = [&](PipeInstance& inst) -> bool {
        if (inst.client_pid == 0) {
            if (!authenticate_pipe_client(inst.pipe, inst.client_pid)) {
                return false;
            }
            if (inst.client_pid != static_cast<uint32_t>(GetCurrentProcessId())) {
                inst.cached_exe = query_process_basename_lower_by_pid(inst.client_pid);
            }
        }
        TsfIpcResponse resp = handle_request(inst.req, inst.client_pid, inst.cached_exe);
        DWORD nwritten = 0;
        OVERLAPPED ov_wr{};
        HANDLE wr_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ov_wr.hEvent = wr_ev;
        BOOL wok = WriteFile(inst.pipe, &resp, static_cast<DWORD>(sizeof(resp)), &nwritten, &ov_wr);
        if (!wok && GetLastError() == ERROR_IO_PENDING && wr_ev) {
            HANDLE w2[2] = { stop_event_, wr_ev };
            if (WaitForMultipleObjects(2, w2, FALSE, 100) == WAIT_OBJECT_0 + 1) {
                wok = GetOverlappedResult(inst.pipe, &ov_wr, &nwritten, FALSE);
            } else {
                CancelIo(inst.pipe);
                DWORD dummy = 0;
                GetOverlappedResult(inst.pipe, &ov_wr, &dummy, TRUE);
                wok = FALSE;
            }
        }
        if (wr_ev) CloseHandle(wr_ev);
        return wok != FALSE;
    };

    auto start_read = [&](PipeInstance& inst) -> bool {
        while (running_.load(std::memory_order_acquire)) {
            if (!inst.connected) {
                return false;
            }
            inst.req = TsfIpcRequest{};
            DWORD nread = 0;
            ResetEvent(inst.ev);
            inst.ov = OVERLAPPED{};
            inst.ov.hEvent = inst.ev;
            BOOL rok = ReadFile(inst.pipe, &inst.req, static_cast<DWORD>(sizeof(inst.req)), &nread, &inst.ov);
            if (rok) {
                if (nread != sizeof(inst.req) || !authenticate_and_handle(inst)) {
                    disconnect_and_rearm(inst);
                    return false;
                }
                continue; // Serve next request on persistent connection cleanly
            }
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                inst.reading = true;
                inst.pending_io = true;
                return true;
            }
            disconnect_and_rearm(inst);
            return false;
        }
        return false;
    };

    for (auto& inst : pool) {
        start_connect(inst);
        if (inst.connected) {
            start_read(inst);
        }
    }

    while (running_.load(std::memory_order_acquire)) {
        HANDLE waits[1 + kPipeInstances]{};
        size_t inst_map[1 + kPipeInstances]{};
        DWORD nwait = 0;
        waits[nwait++] = stop_event_;
        for (size_t i = 0; i < kPipeInstances; ++i) {
            if (pool[i].pipe != INVALID_HANDLE_VALUE && pool[i].ev && pool[i].pending_io) {
                inst_map[nwait] = i;
                waits[nwait++] = pool[i].ev;
            }
        }
        DWORD w = WaitForMultipleObjects(nwait, waits, FALSE, nwait > 1 ? INFINITE : 50);
        if (w == WAIT_OBJECT_0 || !running_.load(std::memory_order_acquire)) {
            break;
        }
        if (w >= WAIT_OBJECT_0 + 1 && w < WAIT_OBJECT_0 + nwait) {
            PipeInstance& inst = pool[inst_map[w - WAIT_OBJECT_0]];
            DWORD xfer = 0;
            BOOL ok = GetOverlappedResult(inst.pipe, &inst.ov, &xfer, FALSE);
            inst.pending_io = false;
            if (!inst.connected) {
                if (!ok && GetLastError() != ERROR_PIPE_CONNECTED) {
                    disconnect_and_rearm(inst);
                } else {
                    inst.connected = true;
                    start_read(inst);
                }
            } else if (inst.reading) {
                inst.reading = false;
                if (!ok || xfer != sizeof(inst.req) || !authenticate_and_handle(inst)) {
                    disconnect_and_rearm(inst);
                } else {
                    start_read(inst);
                }
            }
        }
        for (auto& inst : pool) {
            if (inst.pipe != INVALID_HANDLE_VALUE && !inst.pending_io && !inst.connected) {
                start_connect(inst);
                if (inst.connected) start_read(inst);
            }
        }
    }

    for (auto& inst : pool) {
        if (inst.pipe != INVALID_HANDLE_VALUE) {
            if (inst.pending_io) {
                CancelIo(inst.pipe);
                DWORD dummy = 0;
                GetOverlappedResult(inst.pipe, &inst.ov, &dummy, TRUE);
            }
            DisconnectNamedPipe(inst.pipe);
            CloseHandle(inst.pipe);
        }
        if (inst.ev) CloseHandle(inst.ev);
    }
    if (p_sd) LocalFree(p_sd);
}

TsfIpcResponse TsfManager::handle_request(
    const TsfIpcRequest& req,
    uint32_t verified_pipe_pid,
    const std::string& pre_resolved_exe
) {
    const uint32_t self_pid = static_cast<uint32_t>(GetCurrentProcessId());
    std::string resolved_exe;
    if (verified_pipe_pid != 0u && verified_pipe_pid != self_pid) {
        resolved_exe = !pre_resolved_exe.empty()
            ? pre_resolved_exe
            : query_process_basename_lower_by_pid(verified_pipe_pid);
    }

    TsfIpcResponse resp = handle_request_locked(req, verified_pipe_pid, resolved_exe);
    sanitize_tsf_response(resp);
    return resp;
}

TsfIpcResponse TsfManager::handle_request_locked(
    const TsfIpcRequest& req,
    uint32_t verified_pipe_pid,
    const std::string& resolved_exe
) {
    TsfIpcResponse resp{};
    std::lock_guard<std::mutex> lock(state_mutex_);

    resp.server_config_gen = config_gen_;
    resp.server_flags = (cfg_.use_ime ? 1u : 0u) | (cfg_.enabled ? 2u : 0u);

    const uint32_t self_pid = static_cast<uint32_t>(GetCurrentProcessId());
    const bool external_pipe_client = (verified_pipe_pid != 0u && verified_pipe_pid != self_pid);
    const uint32_t client_pid = external_pipe_client ? verified_pipe_pid : req.client_pid;

    std::string exe = !resolved_exe.empty()
        ? resolved_exe
        : normalize_exe_lower(wide_buf_to_utf8_safe(req.exe_name, sizeof(req.exe_name) / sizeof(req.exe_name[0])));
    const std::string wclass = wide_buf_to_utf8_safe(req.window_class, sizeof(req.window_class) / sizeof(req.window_class[0]));
    const std::string fclass = wide_buf_to_utf8_safe(req.focus_class, sizeof(req.focus_class) / sizeof(req.focus_class[0]));
    const uint64_t req_ts = req.timestamp_ms ? req.timestamp_ms : static_cast<uint64_t>(GetTickCount64());

    ClientPolicy pol = evaluate_policy_locked(exe, wclass, fclass);
    const bool req_password = (req.flags & TSF_IPC_FLAG_PASSWORD) != 0u;
    const bool req_non_ascii_or_dead = (req.flags & TSF_IPC_FLAG_NON_ASCII_OR_DEAD) != 0u;
    if (req_password) {
        pol.engine_enabled = false;
    }
    resp.policy_active = pol.policy_active ? 1u : 0u;
    resp.engine_enabled = pol.engine_enabled ? 1u : 0u;

    const bool req_focused = (req.flags & TSF_IPC_FLAG_FOCUSED) != 0u;
    const bool req_composing_active = (req.flags & TSF_IPC_FLAG_COMPOSING_ACTIVE) != 0u;

    // Prevent non-policy / rogue callers from evicting or allocating valid TSF session slots.
    if (!pol.policy_active) {
        TsfSessionEntry* existing = find_session_locked(client_pid, req.hwnd_low32);
        if (existing) {
            if (req.op == TSF_IPC_RESET || (req.op == TSF_IPC_FOCUS && !req_focused)) {
                reset_entry_locked(*existing);
            } else if ((req.op == TSF_IPC_KEY_TEST || req.op == TSF_IPC_KEY_DOWN || req.op == TSF_IPC_COMMIT) &&
                       (req_composing_active || is_composing_locked(existing))) {
                if (req.op == TSF_IPC_KEY_DOWN && is_composing_locked(existing)) {
                    std::string prev_conv = convert_to_target_charset_locked(existing->prev_composed.c_str());
                    std::string final_utf8 = finalize_commit_utf8_locked(*existing, false);
                    std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                    if (final_conv != prev_conv) {
                        write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                    }
                }
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_entry_locked(*existing);
            }
        } else if ((req.op == TSF_IPC_KEY_TEST || req.op == TSF_IPC_KEY_DOWN) && req_composing_active) {
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
        }

        if (client_pid != 0 && active_client_.pid == client_pid) {
            if (!req_focused || req.op == TSF_IPC_RESET || !pol.policy_active) {
                active_client_.focused = false;
            }
            active_client_.composing = false;
            active_client_.heartbeat_ms = req_ts;
            publish_fast_snapshot_locked();
        }
        resp.consumed = 0u;
        return resp;
    }

    TsfSessionEntry& entry = acquire_session_locked(client_pid, req.hwnd_low32, pol.input_method_override);

    if (req.op == TSF_IPC_RESET) {
        reset_entry_locked(entry);
        if (client_pid != 0 && active_client_.pid == client_pid) {
            if (!req_focused) {
                active_client_.focused = false;
            }
            active_client_.composing = false;
            active_client_.heartbeat_ms = req_ts;
            publish_fast_snapshot_locked();
        }
        return resp;
    }

    if (req.op == TSF_IPC_FOCUS && !req_focused) {
        reset_entry_locked(entry);
        if (client_pid != 0 && active_client_.pid == client_pid) {
            active_client_.focused = false;
            active_client_.composing = false;
            publish_fast_snapshot_locked();
        }
        return resp;
    }

    if (client_pid != 0 && req_focused) {
        active_client_.pid = client_pid;
        active_client_.hwnd_low32 = req.hwnd_low32;
        active_client_.exe_name = exe;
        active_client_.window_class = wclass;
        active_client_.focus_class = fclass;
        active_client_.focused = true;
        active_client_.heartbeat_ms = req_ts;
        publish_fast_snapshot_locked();
    }

    if (req.op == TSF_IPC_PING || req.op == TSF_IPC_FOCUS || req.op == TSF_IPC_KEY_UP) {
        if (client_pid != 0 && active_client_.pid == client_pid) {
            active_client_.composing = is_composing_locked(&entry);
            active_client_.heartbeat_ms = req_ts;
            publish_fast_snapshot_locked();
        }
        return resp;
    }

    if (req.op == TSF_IPC_COMMIT) {
        if (is_composing_locked(&entry)) {
            std::string final_utf8 = finalize_commit_utf8_locked(
                entry, cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO);
            std::string conv = convert_to_target_charset_locked(final_utf8.c_str());
            write_utf16_response(conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_entry_locked(entry);
        }
        active_client_.composing = is_composing_locked(&entry);
        return resp;
    }

    const int effective_im = (pol.input_method_override >= 0) ? pol.input_method_override : cfg_.input_method;
    auto sync_active_composing = [&](bool composing_now) {
        if (client_pid != 0 && active_client_.pid == client_pid) {
            bool prev = active_client_.composing;
            active_client_.composing = composing_now;
            active_client_.heartbeat_ms = req_ts;
            if (prev != composing_now) {
                publish_fast_snapshot_locked();
            }
        }
    };

    const bool shift_held = (req.modifiers & TSF_IPC_MOD_SHIFT) != 0u;
    const bool ctrl_held = (req.modifiers & TSF_IPC_MOD_CTRL) != 0u;
    const bool alt_held = (req.modifiers & TSF_IPC_MOD_ALT) != 0u;
    const bool win_held = (req.modifiers & TSF_IPC_MOD_WIN) != 0u;
    const bool capslock_eff = (req.modifiers & TSF_IPC_MOD_CAPSLOCK) != 0u;

    const bool is_esc = (req.vk_code == VK_ESCAPE || req.char_code == 0x1Bu);
    const bool is_bs = (req.vk_code == VK_BACK || req.char_code == '\b');

    char orig_ascii = 0;
    if (req.char_code >= 32 && req.char_code < 127) {
        orig_ascii = static_cast<char>(req.char_code);
    } else if (!req_non_ascii_or_dead) {
        orig_ascii = HookEngine::vk_to_ascii(req.vk_code, shift_held, capslock_eff);
    }

    if (!pol.engine_enabled) {
        if (req_composing_active || is_composing_locked(&entry)) {
            if (req.op == TSF_IPC_KEY_DOWN && is_composing_locked(&entry)) {
                std::string prev_conv = convert_to_target_charset_locked(entry.prev_composed.c_str());
                std::string final_utf8 = finalize_commit_utf8_locked(entry, false);
                std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                if (final_conv != prev_conv) {
                    write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                }
            }
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            if (req.op == TSF_IPC_KEY_DOWN || req.op == TSF_IPC_KEY_TEST) {
                reset_entry_locked(entry);
                sync_active_composing(false);
            }
            resp.consumed = 0u;
            return resp;
        }

        // Support macro_in_off_mode in TSF-active apps (Space in AUTO mode, configured hotkey in HOTKEY mode)
        if (pol.policy_active && !req_password && cfg_.macro_enabled && cfg_.macro_in_off_mode && macros_.count > 0) {
            const bool no_block_mods = !ctrl_held && !alt_held && !win_held;
            const bool hotkey_match =
                (cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY) &&
                lotus_macro_hotkey_matches(
                    &cfg_.macro_trigger_hotkey, req.vk_code, ctrl_held, alt_held, shift_held, win_held);
            const bool is_alnum = no_block_mods &&
                                  ((orig_ascii >= 'a' && orig_ascii <= 'z') ||
                                   (orig_ascii >= 'A' && orig_ascii <= 'Z') ||
                                   (orig_ascii >= '0' && orig_ascii <= '9'));
            const bool is_auto_space = no_block_mods &&
                                       (cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO) &&
                                       (orig_ascii == ' ' || req.vk_code == VK_SPACE);

            auto try_off_mode_expand = [&](bool append_space, bool mutate) -> bool {
                if (entry.off_mode_raw_len == 0) return false;
                char expanded[512]{};
                if (!lotus_rules_macro_lookup(&macros_, entry.off_mode_raw, cfg_.auto_capitalize_macro,
                                              expanded, sizeof(expanded))) {
                    return false;
                }
                if (mutate) {
                    uint32_t del_chars = static_cast<uint32_t>(entry.off_mode_raw_len);
                    SecureZeroMemory(entry.off_mode_raw, sizeof(entry.off_mode_raw));
                    entry.off_mode_raw_len = 0;
                    std::string conv = convert_to_target_charset_locked(expanded);
                    if (append_space) {
                        conv.push_back(' ');
                    }
                    write_utf16_response(conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                    resp.replace_before_chars = del_chars;
                    resp.action = TSF_IPC_ACTION_COMMIT;
                    sync_active_composing(false);
                }
                resp.consumed = 1u;
                return true;
            };

            if (req.op == TSF_IPC_KEY_TEST) {
                const bool is_dup_probe =
                    (req.timestamp_ms != 0 &&
                     entry.last_off_test_vk == req.vk_code &&
                     entry.last_off_test_ts == req.timestamp_ms);
                entry.last_off_test_vk = req.vk_code;
                entry.last_off_test_ts = req.timestamp_ms;
                if (hotkey_match && try_off_mode_expand(false, false)) {
                    return resp;
                }
                if (no_block_mods && is_bs) {
                    if (!is_dup_probe && entry.off_mode_raw_len > 0) {
                        lotus_raw_buffer_pop(entry.off_mode_raw, &entry.off_mode_raw_len);
                    }
                    resp.consumed = 0u;
                    return resp;
                }
                if (is_alnum) {
                    if (!is_dup_probe) {
                        lotus_raw_buffer_append(entry.off_mode_raw, &entry.off_mode_raw_len, sizeof(entry.off_mode_raw), orig_ascii);
                    }
                    resp.consumed = 0u;
                    return resp;
                }
                if (is_auto_space && try_off_mode_expand(true, false)) {
                    return resp;
                }
                SecureZeroMemory(entry.off_mode_raw, sizeof(entry.off_mode_raw));
                entry.off_mode_raw_len = 0;
                resp.consumed = 0u;
                return resp;
            }
            if (req.op == TSF_IPC_KEY_DOWN) {
                if (hotkey_match && try_off_mode_expand(false, true)) {
                    return resp;
                }
                if (no_block_mods && is_bs) {
                    if (entry.off_mode_raw_len > 0) {
                        lotus_raw_buffer_pop(entry.off_mode_raw, &entry.off_mode_raw_len);
                    }
                    resp.consumed = 0u;
                    return resp;
                }
                if (is_alnum) {
                    lotus_raw_buffer_append(entry.off_mode_raw, &entry.off_mode_raw_len, sizeof(entry.off_mode_raw), orig_ascii);
                    resp.consumed = 0u;
                    return resp;
                }
                if (is_auto_space && try_off_mode_expand(true, true)) {
                    return resp;
                }
                SecureZeroMemory(entry.off_mode_raw, sizeof(entry.off_mode_raw));
                entry.off_mode_raw_len = 0;
            }
        }

        resp.consumed = 0u;
        if (req.op == TSF_IPC_KEY_DOWN) {
            sync_active_composing(false);
        }
        return resp;
    }

    auto try_hotkey_macro_match = [&](char* expanded_out, size_t expanded_cap) -> bool {
        if (req_password ||
            !cfg_.macro_enabled ||
            cfg_.macro_trigger_mode != LOTUS_MACRO_TRIGGER_HOTKEY ||
            macros_.count == 0 ||
            !is_composing_locked(&entry) ||
            !lotus_macro_hotkey_matches(
                &cfg_.macro_trigger_hotkey, req.vk_code, ctrl_held, alt_held, shift_held, win_held)) {
            return false;
        }
        const char* comp_now = entry.prev_composed.empty()
            ? lotuskey_get_composing_text(entry.session)
            : entry.prev_composed.c_str();
        char raw_copy[512]{};
        if (entry.raw_typed_len > 0) {
            std::snprintf(raw_copy, sizeof(raw_copy), "%s", entry.raw_typed);
        } else if (entry.session) {
            const char* r = lotuskey_get_raw_text(entry.session);
            if (r) std::snprintf(raw_copy, sizeof(raw_copy), "%s", r);
        }
        return lotus_rules_macro_expand_word(
            &macros_,
            true,
            cfg_.auto_capitalize_macro,
            comp_now ? comp_now : "",
            raw_copy,
            expanded_out,
            expanded_cap
        );
    };

    // Keystroke probe for ITfKeyEventSink::OnTestKeyDown
    if (req.op == TSF_IPC_KEY_TEST) {
        char expanded[512]{};
        if (try_hotkey_macro_match(expanded, sizeof(expanded))) {
            resp.consumed = 1u;
            return resp;
        }

        if (ctrl_held || alt_held || win_held) {
            if (is_composing_locked(&entry) || req_composing_active) {
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_entry_locked(entry);
                sync_active_composing(false);
            }
            resp.consumed = 0u;
            return resp;
        }

        if (lotus_should_restore_word(cfg_.restore_key_mode, is_composing_locked(&entry), is_esc, is_bs, shift_held)) {
            resp.consumed = 1u;
            return resp;
        }

        if (is_navigation_or_action_vk_local(req.vk_code)) {
            if (is_composing_locked(&entry) || req_composing_active) {
                if ((req.vk_code == VK_RETURN || req.vk_code == VK_TAB) && is_composing_locked(&entry)) {
                    std::string prev_conv = convert_to_target_charset_locked(entry.prev_composed.c_str());
                    std::string final_utf8 = finalize_commit_utf8_locked(
                        entry, cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO);
                    std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                    if (final_conv != prev_conv) {
                        write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                    }
                }
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_entry_locked(entry);
                if (entry.session) {
                    lotuskey_append_context(entry.session, "");
                }
                sync_active_composing(false);
            }
            resp.consumed = 0u;
            return resp;
        }

        if (is_bs) {
            resp.consumed = is_composing_locked(&entry) ? 1u : 0u;
            return resp;
        }

        if (orig_ascii == 0) {
            if (is_composing_locked(&entry) || req_composing_active) {
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_entry_locked(entry);
                sync_active_composing(false);
            }
            resp.consumed = 0u;
            return resp;
        }

        if (is_composing_locked(&entry)) {
            resp.consumed = 1u;
            return resp;
        }

        bool is_alpha = (orig_ascii >= 'a' && orig_ascii <= 'z') || (orig_ascii >= 'A' && orig_ascii <= 'Z');
        bool is_bracket_start = cfg_.bracket_transform &&
                                !lotus_is_vni_input_method(effective_im) &&
                                (orig_ascii == '[' || orig_ascii == ']' || orig_ascii == '{' || orig_ascii == '}');
        resp.consumed = (is_alpha || is_bracket_start) ? 1u : 0u;
        return resp;
    }

    // Mutating keystroke execution for ITfKeyEventSink::OnKeyDown
    if (req.op != TSF_IPC_KEY_DOWN) {
        return resp;
    }

    {
        char expanded[512]{};
        if (try_hotkey_macro_match(expanded, sizeof(expanded))) {
            std::string conv = convert_to_target_charset_locked(expanded);
            write_utf16_response(conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_entry_locked(entry);
            if (entry.session) {
                lotuskey_append_context(entry.session, "");
            }
            sync_active_composing(false);
            return resp;
        }
    }

    if (ctrl_held || alt_held || win_held) {
        if (is_composing_locked(&entry) || req_composing_active) {
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_entry_locked(entry);
        }
        resp.consumed = 0u;
        sync_active_composing(false);
        return resp;
    }

    // Word Restore (Esc / Shift+Backspace)
    if (lotus_should_restore_word(cfg_.restore_key_mode, is_composing_locked(&entry), is_esc, is_bs, shift_held)) {
        char raw_buf[512]{};
        if (lotus_resolve_restore_raw_word(entry.session, entry.raw_typed, raw_buf, sizeof(raw_buf))) {
            std::string raw_conv = convert_to_target_charset_locked(raw_buf);
            write_utf16_response(raw_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        }
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_entry_locked(entry);
        sync_active_composing(false);
        return resp;
    }

    if (is_navigation_or_action_vk_local(req.vk_code)) {
        if (is_composing_locked(&entry) || req_composing_active) {
            if ((req.vk_code == VK_RETURN || req.vk_code == VK_TAB) && is_composing_locked(&entry)) {
                std::string prev_conv = convert_to_target_charset_locked(entry.prev_composed.c_str());
                std::string final_utf8 = finalize_commit_utf8_locked(
                    entry, cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO);
                std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                if (final_conv != prev_conv) {
                    write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                }
            }
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_entry_locked(entry);
            if (entry.session) {
                lotuskey_append_context(entry.session, "");
            }
        }
        resp.consumed = 0u;
        sync_active_composing(false);
        return resp;
    }

    if (is_bs) {
        if (is_composing_locked(&entry)) {
            entry.last_bracket_key = 0;
            lotus_raw_buffer_pop(entry.raw_typed, &entry.raw_typed_len);

            bool replayed = false;
            bool still = lotus_backspace_composing_session(
                entry.session,
                lotus_is_vni_input_method(effective_im),
                &replayed
            );
            entry.replayed_after_backspace = replayed;

            if (!still) {
                reset_entry_locked(entry);
                resp.action = TSF_IPC_ACTION_CANCEL_END;
                resp.commit_len = 0;
                resp.commit_utf16[0] = L'\0';
                resp.consumed = 1u;
                sync_active_composing(false);
                return resp;
            }

            const char* curr_raw = lotuskey_get_composing_text(entry.session);
            std::string curr_utf8 = curr_raw ? curr_raw : "";
            entry.prev_composed = curr_utf8;
            std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
            write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
            resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
            resp.consumed = 1u;
            sync_active_composing(true);
            return resp;
        }

        reset_entry_locked(entry);
        resp.consumed = 0u;
        sync_active_composing(false);
        return resp;
    }

    if (orig_ascii == 0) {
        if (is_composing_locked(&entry) || req_composing_active) {
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_entry_locked(entry);
        }
        resp.consumed = 0u;
        sync_active_composing(false);
        return resp;
    }

    // Typing pipeline (mirrors HookEngine using core/lotus_engine_rules.h)
    bool bracket_replayed = false;
    LotusBracketAction br_act = lotus_apply_bracket_transform(
        entry.session,
        effective_im,
        cfg_.bracket_transform,
        orig_ascii,
        &entry.last_bracket_key,
        &bracket_replayed
    );

    if (br_act == LOTUS_BRACKET_REVERT_COMMIT) {
        lotus_raw_buffer_pop(entry.raw_typed, &entry.raw_typed_len);
        const char* rem = lotuskey_get_composing_text(entry.session);
        std::string final_conv = convert_to_target_charset_locked(rem ? rem : "");
        final_conv.push_back(orig_ascii);
        write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_entry_locked(entry);
        active_client_.composing = false;
        return resp;
    }

    if (br_act == LOTUS_BRACKET_TRANSFORMED) {
        lotus_raw_buffer_append(entry.raw_typed, &entry.raw_typed_len, sizeof(entry.raw_typed), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(entry.session);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        entry.prev_composed = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        sync_active_composing(true);
        return resp;
    }

    if (lotus_apply_initial_w_rule(entry.session, effective_im, cfg_.w2u, orig_ascii)) {
        lotus_raw_buffer_append(entry.raw_typed, &entry.raw_typed_len, sizeof(entry.raw_typed), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(entry.session);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        entry.prev_composed = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        sync_active_composing(true);
        return resp;
    }

    bool hybrid_commit_digit = false;
    if (lotus_apply_hybrid_vni_digit(entry.session, effective_im, orig_ascii, &hybrid_commit_digit)) {
        const char* curr_raw = lotuskey_get_composing_text(entry.session);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        if (hybrid_commit_digit) {
            std::string final_conv = convert_to_target_charset_locked(curr_utf8.c_str());
            final_conv.push_back(orig_ascii);
            write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_entry_locked(entry);
            sync_active_composing(false);
            return resp;
        }
        lotus_raw_buffer_append(entry.raw_typed, &entry.raw_typed_len, sizeof(entry.raw_typed), orig_ascii);
        entry.replayed_after_backspace = false;
        entry.prev_composed = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        sync_active_composing(true);
        return resp;
    }

    char effective_key = orig_ascii;
    bool is_word_char = false;
    lotus_prepare_typing_key(
        effective_im,
        lotuskey_get_composing_text(entry.session),
        is_composing_locked(&entry),
        orig_ascii,
        &effective_key,
        &is_word_char
    );

    if (!is_word_char) {
        if (is_composing_locked(&entry)) {
            std::string final_utf8;
            if (effective_key == '(' || effective_key == '[' || effective_key == '{') {
                lotuskey_feed_char(entry.session, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
                const char* committed = lotuskey_get_last_text(entry.session);
                final_utf8 = committed ? committed : entry.prev_composed;
            } else {
                final_utf8 = finalize_commit_utf8_locked(
                    entry, cfg_.macro_trigger_mode == LOTUS_MACRO_TRIGGER_AUTO);
            }

            std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
            final_conv.push_back(orig_ascii);
            write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_entry_locked(entry);
            sync_active_composing(false);
            return resp;
        }

        lotuskey_feed_char(entry.session, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        resp.action = TSF_IPC_ACTION_PASSTHROUGH;
        resp.consumed = 0u;
        sync_active_composing(false);
        return resp;
    }

    if (is_composing_locked(&entry)) {
        const char* raw_chk = lotuskey_get_raw_text(entry.session);
        const char* comp_chk = lotuskey_get_composing_text(entry.session);
        if ((raw_chk && std::strlen(raw_chk) >= 48) || (comp_chk && std::strlen(comp_chk) >= 48)) {
            std::string prev_conv = convert_to_target_charset_locked(entry.prev_composed.c_str());
            std::string final_utf8 = finalize_commit_utf8_locked(entry, false);
            std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
            if (!final_conv.empty() && final_conv != prev_conv) {
                write_utf16_response(final_conv, resp.commit_utf16,
                                     sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            }
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            resp.consumed = 0u;
            reset_entry_locked(entry);
            sync_active_composing(false);
            return resp;
        }
    }

    char raw_before_key[512]{};
    if (entry.raw_typed_len > 0) {
        std::memcpy(raw_before_key, entry.raw_typed, entry.raw_typed_len);
        raw_before_key[entry.raw_typed_len] = '\0';
    }

    int32_t action = LOTUSKEY_ACTION_CONSUMED;
    bool quick_telex_handled = lotus_apply_quick_telex(
        entry.session, effective_im, cfg_.quick_telex, raw_before_key, effective_key
    );
    if (!quick_telex_handled &&
        !lotus_apply_telex_pre_feed_correction(
            entry.session, effective_im, entry.replayed_after_backspace, effective_key)) {
        action = lotuskey_feed_char(entry.session, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        lotus_apply_telex_post_feed_correction(entry.session, effective_im, effective_key);
    }

    lotus_raw_buffer_append(entry.raw_typed, &entry.raw_typed_len, sizeof(entry.raw_typed), orig_ascii);
    entry.replayed_after_backspace = false;

    if (action == LOTUSKEY_ACTION_COMMIT && !is_composing_locked(&entry)) {
        const char* committed = lotuskey_get_last_text(entry.session);
        std::string curr_conv = convert_to_target_charset_locked(committed ? committed : "");
        write_utf16_response(curr_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_entry_locked(entry);
        sync_active_composing(false);
        return resp;
    }

    if (is_composing_locked(&entry) || action == LOTUSKEY_ACTION_REPLACE || action == LOTUSKEY_ACTION_CONSUMED) {
        const char* curr_raw = lotuskey_get_composing_text(entry.session);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        entry.prev_composed = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        sync_active_composing(true);
        return resp;
    }

    resp.action = TSF_IPC_ACTION_PASSTHROUGH;
    resp.consumed = 0u;
    sync_active_composing(false);
    return resp;
}

bool TsfManager::is_tsf_active_for_foreground(
    uint32_t fg_pid,
    const std::string& exe_name,
    const std::string& window_class,
    const std::string& focus_class,
    uint64_t now_ms,
    uint32_t fg_hwnd_low32
) const {
    const uint32_t f = fast_flags_.load(std::memory_order_acquire);
    if ((f & 23u) != 23u) {
        return false;
    }

    ActiveForegroundSnapshot snap{};
    for (int retry = 0; retry < 8; ++retry) {
        uint32_t s1 = fg_snap_.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u) continue;
        snap.pid = fg_snap_.pid;
        snap.hwnd_low32 = fg_snap_.hwnd_low32;
        snap.heartbeat_ms = fg_snap_.heartbeat_ms;
        snap.freshness_window_ms = fg_snap_.freshness_window_ms;
        snap.running = fg_snap_.running;
        snap.use_ime = fg_snap_.use_ime;
        snap.ime_browser = fg_snap_.ime_browser;
        snap.ime_uwp = fg_snap_.ime_uwp;
        snap.focused = fg_snap_.focused;
        snap.is_uwp = fg_snap_.is_uwp;
        snap.policy_active = fg_snap_.policy_active;
        std::memcpy(snap.exe_name, fg_snap_.exe_name, sizeof(snap.exe_name));
        std::memcpy(snap.window_class, fg_snap_.window_class, sizeof(snap.window_class));
        std::memcpy(snap.focus_class, fg_snap_.focus_class, sizeof(snap.focus_class));
        std::atomic_thread_fence(std::memory_order_acquire);
        uint32_t s2 = fg_snap_.seq.load(std::memory_order_acquire);
        if (s1 == s2) {
            break;
        }
        if (retry == 7) return false;
    }

    if (!snap.running || !snap.use_ime || !snap.focused || snap.pid == 0 || !snap.policy_active) {
        return false;
    }

    const uint64_t check_now = (now_ms != 0) ? now_ms : static_cast<uint64_t>(GetTickCount64());
    if (snap.freshness_window_ms > 0 &&
        check_now > snap.heartbeat_ms &&
        (check_now - snap.heartbeat_ms) > snap.freshness_window_ms) {
        return false;
    }

    const std::string fg_exe = normalize_exe_lower(exe_name);
    auto is_tsf_browser_cls = [](const std::string& cls) {
        return InputSender::is_browser_window_class(cls) ||
               _stricmp(cls.c_str(), "MozillaWindowClass") == 0;
    };
    if (!((snap.ime_browser && (InputSender::is_browser_process_name(fg_exe) ||
                                is_tsf_browser_cls(window_class) ||
                                is_tsf_browser_cls(focus_class))) ||
          (snap.ime_uwp && is_uwp_process_or_class(fg_exe, window_class, focus_class)))) {
        // Also allow special_cases force_direct if same pid/hwnd matched active TSF client
        if (!((fg_pid != 0 && snap.pid == fg_pid) ||
              (fg_hwnd_low32 != 0 && snap.hwnd_low32 != 0 && snap.hwnd_low32 == fg_hwnd_low32))) {
            return false;
        }
    }

    if (fg_pid != 0 && snap.pid == fg_pid) {
        return true;
    }
    if (fg_hwnd_low32 != 0 && snap.hwnd_low32 != 0 && snap.hwnd_low32 == fg_hwnd_low32) {
        return true;
    }

    const bool fg_is_uwp = is_uwp_process_or_class(fg_exe, window_class, focus_class);
    if (fg_is_uwp && snap.is_uwp &&
        ((fg_exe == "applicationframehost.exe") ||
         (!fg_exe.empty() && std::strcmp(snap.exe_name, fg_exe.c_str()) == 0))) {
        return true;
    }

    return false;
}

TsfClientState TsfManager::active_client_state() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return active_client_;
}

std::string TsfManager::current_exe_dir() {
    std::vector<wchar_t> buf(1024, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            std::string full = wide_to_utf8_local(buf.data(), static_cast<int>(len));
            size_t slash = full.find_last_of("\\/");
            return (slash != std::string::npos) ? full.substr(0, slash) : std::string{};
        }
        if (buf.size() >= 32768) {
            return {};
        }
        buf.resize(buf.size() * 2, L'\0');
    }
}

std::string TsfManager::build_regsvr32_args(const std::string& dll_path, bool unregister) {
    std::string clean;
    clean.reserve(dll_path.size());
    for (char ch : dll_path) {
        if (ch == '"' || ch == '\r' || ch == '\n' || ch == '\0') continue;
        clean.push_back(ch);
    }
    return std::string(unregister ? "/s /u \"" : "/s \"") + clean + "\"";
}

std::string TsfManager::resolve_regsvr32_exe(bool wow64_32bit) {
    wchar_t dir[MAX_PATH]{};
    UINT len = 0;
    if (wow64_32bit) {
        len = GetSystemWow64DirectoryW(dir, MAX_PATH);
    }
    if (len == 0 || len >= MAX_PATH) {
        len = GetSystemDirectoryW(dir, MAX_PATH);
    }
    if (len > 0 && len < MAX_PATH) {
        return WinConfigManager::join_path(wide_to_utf8_local(dir, static_cast<int>(len)), "regsvr32.exe");
    }
    return {};
}

bool TsfManager::is_tsf_registered_in_registry() {
    const wchar_t* const kClsidPath = L"Software\\Classes\\CLSID\\{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}\\InprocServer32";
    const wchar_t* const kCtfProfilePath =
        L"SOFTWARE\\Microsoft\\CTF\\TIP\\{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}\\LanguageProfile\\0x0000042a\\{7A3E4C11-9F2B-4B8E-A1D5-6C8F42E90B12}";

    auto reg_key_exists = [](HKEY root, const wchar_t* subkey, REGSAM extra = 0) -> bool {
        HKEY hk = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_READ | extra, &hk) == ERROR_SUCCESS && hk) {
            RegCloseKey(hk);
            return true;
        }
        return false;
    };

    const bool reg64 = check_clsid_reg_key(HKEY_LOCAL_MACHINE, kClsidPath) &&
                       reg_key_exists(HKEY_LOCAL_MACHINE, kCtfProfilePath);
    if (!reg64) {
        return false;
    }
    const std::string dir = current_exe_dir();
    if (!dir.empty() && file_exists_utf8(WinConfigManager::join_path(dir, "lotuskey_tsf32.dll"))) {
        const bool reg32 = check_clsid_reg_key(HKEY_LOCAL_MACHINE, kClsidPath, KEY_WOW64_32KEY) &&
                           (reg_key_exists(HKEY_LOCAL_MACHINE, kCtfProfilePath, KEY_WOW64_32KEY) ||
                            reg_key_exists(HKEY_LOCAL_MACHINE, kCtfProfilePath));
        return reg32;
    }
    return true;
}

TsfRegistrationResult TsfManager::run_regsvr32_for_dlls(const std::string& base_dir, bool unregister) const {
    TsfRegistrationResult res;
    std::string dir = base_dir.empty() ? current_exe_dir() : base_dir;

    struct DllCandidate {
        const char* filename;
        bool wow64_32bit;
    };
    const DllCandidate kDlls[] = {
        { "lotuskey_tsf64.dll", false },
        { "lotuskey_tsf32.dll", true }
    };

    int found = 0;
    bool all_ok = true;
    std::string last_cmd;
    int last_exit = 0;

    for (const auto& cand : kDlls) {
        if (dir.empty()) continue;
        std::string dll_path = WinConfigManager::join_path(dir, cand.filename);
        if (!file_exists_utf8(dll_path)) {
            continue;
        }
        ++found;
        std::string regsvr = resolve_regsvr32_exe(cand.wow64_32bit);
        if (regsvr.empty()) {
            all_ok = false;
            continue;
        }
        std::string args = build_regsvr32_args(dll_path, unregister);
        last_cmd = "\"" + regsvr + "\" " + args;
        if (!res.command_executed.empty()) res.command_executed += " ; ";
        res.command_executed += last_cmd;

        int exit_code = -1;
        bool ran = cmd_runner_ ? cmd_runner_->run(regsvr, args, exit_code) : false;
        last_exit = exit_code;
        if (!ran || exit_code != 0) {
            all_ok = false;
        }
    }

    if (found == 0) {
        res.ok = false;
        res.command_exit_code = -1;
        res.error_message = "No TSF DLL (lotuskey_tsf64.dll / lotuskey_tsf32.dll) found in " + dir;
        return res;
    }

    res.ok = all_ok;
    res.command_exit_code = last_exit;
    if (!all_ok) {
        res.error_message = "regsvr32 failed";
    }
    return res;
}

TsfRegistrationResult TsfManager::register_tsf_dlls(const std::string& base_dir) const {
    return run_regsvr32_for_dlls(base_dir, false);
}

TsfRegistrationResult TsfManager::unregister_tsf_dlls(const std::string& base_dir) const {
    return run_regsvr32_for_dlls(base_dir, true);
}

} // namespace lotus::win
