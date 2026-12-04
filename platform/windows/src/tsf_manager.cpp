#include "tsf_manager.h"

#include <sddl.h>

#include <cstdio>
#include <cstring>
#include <new>

#include "hook_engine.h"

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

std::string normalize_exe_lower(const std::string& raw) {
    size_t slash = raw.find_last_of("\\/");
    std::string base = (slash != std::string::npos) ? raw.substr(slash + 1) : raw;
    return WinConfigManager::to_lower_ascii(base);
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
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

bool check_clsid_reg_key(HKEY root, const wchar_t* subkey) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) == ERROR_SUCCESS && hk) {
        RegCloseKey(hk);
        return true;
    }
    return false;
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

    WaitForSingleObject(pi.hProcess, 5000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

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
    session_ = lotuskey_create_session();
    sync_session_settings_locked();
}

TsfManager::~TsfManager() {
    stop();
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (session_) {
        lotuskey_destroy_session(session_);
        session_ = nullptr;
    }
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

void TsfManager::apply_config(const WinConfig& cfg) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    cfg_ = cfg;
    WinConfigManager::normalize(cfg_);
    sync_session_settings_locked();
}

void TsfManager::set_macros(const LotusMacroTable& macros) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    macros_ = macros;
}

void TsfManager::sync_session_settings_locked() {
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

void TsfManager::reset_session() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    reset_session_locked();
}

void TsfManager::reset_session_locked() {
    if (session_) {
        lotuskey_reset_session(session_);
    }
    prev_composed_.clear();
    raw_typed_[0] = '\0';
    raw_typed_len_ = 0;
    last_bracket_key_ = 0;
    replayed_after_backspace_ = false;
}

bool TsfManager::is_composing_locked() const {
    return session_ ? lotuskey_is_composing(session_) : false;
}

std::string TsfManager::convert_to_target_charset_locked(const char* utf8) const {
    if (!utf8 || utf8[0] == '\0') return {};
    char buf[1024]{};
    lotus_convert_charset(utf8, cfg_.charset, buf, sizeof(buf));
    return std::string(buf);
}

std::string TsfManager::finalize_commit_utf8_locked(bool apply_macro) {
    char raw_copy[512]{};
    if (raw_typed_len_ > 0) {
        std::snprintf(raw_copy, sizeof(raw_copy), "%s", raw_typed_);
    } else if (session_) {
        const char* r = lotuskey_get_raw_text(session_);
        if (r) std::snprintf(raw_copy, sizeof(raw_copy), "%s", r);
    }

    lotuskey_commit_word(session_);
    const char* committed = lotuskey_get_last_text(session_);
    std::string final_utf8 = committed ? committed : prev_composed_;

    if (apply_macro) {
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

    bool excluded = false;
    for (const auto& ex : cfg_.excluded_apps) {
        if (!ex.empty() && ex == exe_lower) {
            excluded = true;
            break;
        }
    }

    int sc_enabled_override = -1;
    bool sc_browser_fix = false;
    bool sc_force_direct = false;
    auto sc_it = cfg_.special_cases.find(exe_lower);
    if (sc_it != cfg_.special_cases.end()) {
        sc_enabled_override = sc_it->second.enabled_override;
        sc_browser_fix = sc_it->second.browser_fix;
        sc_force_direct = sc_it->second.force_direct;
    }
    if (sc_enabled_override == 0) {
        excluded = true;
    }
    pol.excluded = excluded;

    pol.is_browser = sc_browser_fix ||
                     InputSender::is_browser_process_name(exe_lower) ||
                     InputSender::is_browser_window_class(window_class) ||
                     InputSender::is_browser_window_class(focus_class);

    pol.is_uwp = sc_force_direct ||
                 is_uwp_process_or_class(exe_lower, window_class, focus_class);

    pol.policy_active = cfg_.use_ime &&
                        !excluded &&
                        (sc_force_direct ||
                         (cfg_.ime_browser && pol.is_browser) ||
                         (cfg_.ime_uwp && pol.is_uwp));

    if (excluded) {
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
    if (running_) {
        return true;
    }

    names_ = names;

    PSECURITY_DESCRIPTOR p_sd = nullptr;
    SECURITY_ATTRIBUTES sa{};
    SECURITY_ATTRIBUTES* sa_ptr = nullptr;
    // Allow desktop + AppContainer (UWP) clients in the current session to open shared IPC objects
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;AU)(A;;GA;;;AC)",
            SDDL_REVISION_1,
            &p_sd,
            nullptr) && p_sd) {
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = p_sd;
        sa.bInheritHandle = FALSE;
        sa_ptr = &sa;
    }

    auto cleanup_handles = [&]() {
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
        sa_ptr,
        PAGE_READWRITE,
        0,
        static_cast<DWORD>(sizeof(TsfIpcSharedMemory)),
        names_.memory_name.c_str()
    );
    if (!map_handle_) {
        if (p_sd) LocalFree(p_sd);
        cleanup_handles();
        return false;
    }

    view_ = static_cast<TsfIpcSharedMemory*>(
        MapViewOfFile(map_handle_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(TsfIpcSharedMemory))
    );
    if (!view_) {
        if (p_sd) LocalFree(p_sd);
        cleanup_handles();
        return false;
    }

    mutex_handle_ = CreateMutexW(sa_ptr, FALSE, names_.mutex_name.c_str());
    req_event_ = CreateEventW(sa_ptr, FALSE, FALSE, names_.req_event_name.c_str());
    resp_event_ = CreateEventW(sa_ptr, TRUE, FALSE, names_.resp_event_name.c_str());
    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    if (p_sd) {
        LocalFree(p_sd);
        p_sd = nullptr;
    }

    if (!mutex_handle_ || !req_event_ || !resp_event_ || !stop_event_) {
        cleanup_handles();
        return false;
    }

    new (view_) TsfIpcSharedMemory{};
    view_->magic = kTsfIpcMagic;
    view_->version = kTsfIpcVersion;
    InterlockedExchange(&view_->slot_state, TSF_IPC_SLOT_IDLE);
    view_->server_pid = static_cast<uint32_t>(GetCurrentProcessId());
    view_->server_heartbeat_ms = static_cast<uint64_t>(GetTickCount64());
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&view_->server_alive), 1);

    running_ = true;
    server_thread_ = std::thread(&TsfManager::server_thread_proc, this);
    return true;
}

void TsfManager::stop() {
    if (!running_) {
        return;
    }

    running_ = false;
    if (view_) {
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&view_->server_alive), 0);
    }
    if (stop_event_) {
        SetEvent(stop_event_);
    }
    if (server_thread_.joinable()) {
        server_thread_.join();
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
    return running_;
}

void TsfManager::server_thread_proc() {
    HANDLE handles[2] = { stop_event_, req_event_ };

    while (running_) {
        DWORD wait = WaitForMultipleObjects(2, handles, FALSE, 1000);
        if (wait == WAIT_OBJECT_0 || !running_) {
            break;
        }
        if (wait == WAIT_TIMEOUT) {
            if (view_) {
                view_->server_heartbeat_ms = static_cast<uint64_t>(GetTickCount64());
            }
            continue;
        }
        if (wait != WAIT_OBJECT_0 + 1 || !view_) {
            continue;
        }

        if (InterlockedCompareExchange(&view_->slot_state, TSF_IPC_SLOT_PROCESSING, TSF_IPC_SLOT_REQ_PENDING) !=
            TSF_IPC_SLOT_REQ_PENDING) {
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
            }
        }
    }
}

TsfIpcResponse TsfManager::handle_request(const TsfIpcRequest& req) {
    TsfIpcResponse resp{};
    std::lock_guard<std::mutex> lock(state_mutex_);

    const std::string exe = normalize_exe_lower(wide_to_utf8_local(req.exe_name));
    const std::string wclass = wide_to_utf8_local(req.window_class);
    const std::string fclass = wide_to_utf8_local(req.focus_class);
    const uint64_t req_ts = req.timestamp_ms ? req.timestamp_ms : static_cast<uint64_t>(GetTickCount64());

    ClientPolicy pol = evaluate_policy_locked(exe, wclass, fclass);
    resp.policy_active = pol.policy_active ? 1u : 0u;
    resp.engine_enabled = pol.engine_enabled ? 1u : 0u;

    const bool req_focused = (req.flags & TSF_IPC_FLAG_FOCUSED) != 0u;
    const bool req_composing_active = (req.flags & TSF_IPC_FLAG_COMPOSING_ACTIVE) != 0u;

    if (req.op == TSF_IPC_RESET) {
        reset_session_locked();
        if (!req_focused && active_client_.pid == req.client_pid) {
            active_client_.focused = false;
        }
        active_client_.composing = false;
        active_client_.heartbeat_ms = req_ts;
        return resp;
    }

    if (req.op == TSF_IPC_FOCUS && !req_focused) {
        reset_session_locked();
        if (active_client_.pid == req.client_pid) {
            active_client_.focused = false;
            active_client_.composing = false;
        }
        return resp;
    }

    if (req.client_pid != 0 && req_focused) {
        if (pol.policy_active) {
            if (active_client_.pid != req.client_pid || active_client_.hwnd_low32 != req.hwnd_low32) {
                reset_session_locked();
            }
            active_client_.pid = req.client_pid;
            active_client_.hwnd_low32 = req.hwnd_low32;
            active_client_.exe_name = exe;
            active_client_.window_class = wclass;
            active_client_.focus_class = fclass;
            active_client_.focused = true;
            active_client_.heartbeat_ms = req_ts;
        } else if (active_client_.pid == req.client_pid) {
            active_client_.focused = false;
            active_client_.composing = false;
        }
    }

    if (req.op == TSF_IPC_PING || req.op == TSF_IPC_FOCUS || req.op == TSF_IPC_KEY_UP) {
        active_client_.composing = is_composing_locked();
        return resp;
    }

    if (req.op == TSF_IPC_COMMIT) {
        if (is_composing_locked()) {
            std::string final_utf8 = finalize_commit_utf8_locked(true);
            std::string conv = convert_to_target_charset_locked(final_utf8.c_str());
            write_utf16_response(conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_session_locked();
        }
        active_client_.composing = is_composing_locked();
        return resp;
    }

    if (!pol.policy_active || !pol.engine_enabled) {
        if (req_composing_active || is_composing_locked()) {
            if (is_composing_locked()) {
                std::string prev_conv = convert_to_target_charset_locked(prev_composed_.c_str());
                std::string final_utf8 = finalize_commit_utf8_locked(false);
                std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                if (final_conv != prev_conv) {
                    write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                }
            }
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_session_locked();
        }
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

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
    } else {
        orig_ascii = HookEngine::vk_to_ascii(req.vk_code, shift_held, capslock_eff);
    }

    // Non-mutating test probe for ITfKeyEventSink::OnTestKeyDown
    if (req.op == TSF_IPC_KEY_TEST) {
        if (ctrl_held || alt_held || win_held) {
            if (is_composing_locked() || req_composing_active) {
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_session_locked();
            }
            resp.consumed = 0u;
            active_client_.composing = is_composing_locked();
            return resp;
        }

        if (lotus_should_restore_word(cfg_.restore_key_mode, is_composing_locked(), is_esc, is_bs, shift_held)) {
            resp.consumed = 1u;
            return resp;
        }

        if (is_navigation_or_action_vk_local(req.vk_code)) {
            if (is_composing_locked() || req_composing_active) {
                if ((req.vk_code == VK_RETURN || req.vk_code == VK_TAB) && is_composing_locked()) {
                    std::string prev_conv = convert_to_target_charset_locked(prev_composed_.c_str());
                    std::string final_utf8 = finalize_commit_utf8_locked(true);
                    std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                    if (final_conv != prev_conv) {
                        write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                    }
                }
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_session_locked();
                if (session_) {
                    lotuskey_append_context(session_, "");
                }
            }
            resp.consumed = 0u;
            active_client_.composing = false;
            return resp;
        }

        if (is_bs) {
            resp.consumed = is_composing_locked() ? 1u : 0u;
            return resp;
        }

        if (orig_ascii == 0) {
            if (is_composing_locked() || req_composing_active) {
                resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                reset_session_locked();
            }
            resp.consumed = 0u;
            active_client_.composing = false;
            return resp;
        }

        if (is_composing_locked()) {
            resp.consumed = 1u;
            return resp;
        }

        bool is_alpha = (orig_ascii >= 'a' && orig_ascii <= 'z') || (orig_ascii >= 'A' && orig_ascii <= 'Z');
        bool is_bracket_start = cfg_.bracket_transform &&
                                !lotus_is_vni_input_method(cfg_.input_method) &&
                                (orig_ascii == '[' || orig_ascii == ']' || orig_ascii == '{' || orig_ascii == '}');
        resp.consumed = (is_alpha || is_bracket_start) ? 1u : 0u;
        return resp;
    }

    // Mutating keystroke execution for ITfKeyEventSink::OnKeyDown
    if (req.op != TSF_IPC_KEY_DOWN) {
        return resp;
    }

    if (ctrl_held || alt_held || win_held) {
        if (is_composing_locked() || req_composing_active) {
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_session_locked();
        }
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

    // Word Restore (Esc / Shift+Backspace)
    if (lotus_should_restore_word(cfg_.restore_key_mode, is_composing_locked(), is_esc, is_bs, shift_held)) {
        char raw_buf[512]{};
        if (lotus_resolve_restore_raw_word(session_, raw_typed_, raw_buf, sizeof(raw_buf))) {
            std::string raw_conv = convert_to_target_charset_locked(raw_buf);
            write_utf16_response(raw_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        }
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_session_locked();
        active_client_.composing = false;
        return resp;
    }

    if (is_navigation_or_action_vk_local(req.vk_code)) {
        if (is_composing_locked() || req_composing_active) {
            if ((req.vk_code == VK_RETURN || req.vk_code == VK_TAB) && is_composing_locked()) {
                std::string prev_conv = convert_to_target_charset_locked(prev_composed_.c_str());
                std::string final_utf8 = finalize_commit_utf8_locked(true);
                std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
                if (final_conv != prev_conv) {
                    write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
                }
            }
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_session_locked();
            if (session_) {
                lotuskey_append_context(session_, "");
            }
        }
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

    if (is_bs) {
        if (is_composing_locked()) {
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
                reset_session_locked();
                resp.action = TSF_IPC_ACTION_CANCEL_END;
                resp.commit_len = 0;
                resp.commit_utf16[0] = L'\0';
                resp.consumed = 1u;
                active_client_.composing = false;
                return resp;
            }

            const char* curr_raw = lotuskey_get_composing_text(session_);
            std::string curr_utf8 = curr_raw ? curr_raw : "";
            prev_composed_ = curr_utf8;
            std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
            write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
            resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
            resp.consumed = 1u;
            active_client_.composing = true;
            return resp;
        }

        reset_session_locked();
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

    if (orig_ascii == 0) {
        if (is_composing_locked() || req_composing_active) {
            resp.action = TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            reset_session_locked();
        }
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

    // Typing pipeline (mirrors HookEngine using core/lotus_engine_rules.h)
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
        std::string final_conv = convert_to_target_charset_locked(rem ? rem : "");
        final_conv.push_back(orig_ascii);
        write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_session_locked();
        active_client_.composing = false;
        return resp;
    }

    if (br_act == LOTUS_BRACKET_TRANSFORMED) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        active_client_.composing = true;
        return resp;
    }

    if (lotus_apply_initial_w_rule(session_, cfg_.input_method, cfg_.w2u, orig_ascii)) {
        lotus_raw_buffer_append(raw_typed_, &raw_typed_len_, sizeof(raw_typed_), orig_ascii);
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        active_client_.composing = true;
        return resp;
    }

    char effective_key = orig_ascii;
    bool is_word_char = false;
    lotus_prepare_typing_key(
        cfg_.input_method,
        lotuskey_get_composing_text(session_),
        is_composing_locked(),
        orig_ascii,
        &effective_key,
        &is_word_char
    );

    if (!is_word_char) {
        if (is_composing_locked()) {
            std::string final_utf8;
            if (effective_key == '(' || effective_key == '[' || effective_key == '{') {
                lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
                const char* committed = lotuskey_get_last_text(session_);
                final_utf8 = committed ? committed : prev_composed_;
            } else {
                final_utf8 = finalize_commit_utf8_locked(true);
            }

            std::string final_conv = convert_to_target_charset_locked(final_utf8.c_str());
            final_conv.push_back(orig_ascii);
            write_utf16_response(final_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
            resp.action = TSF_IPC_ACTION_COMMIT;
            resp.consumed = 1u;
            reset_session_locked();
            active_client_.composing = false;
            return resp;
        }

        lotuskey_feed_char(session_, static_cast<uint32_t>(static_cast<unsigned char>(effective_key)));
        resp.action = TSF_IPC_ACTION_PASSTHROUGH;
        resp.consumed = 0u;
        active_client_.composing = false;
        return resp;
    }

    if (is_composing_locked()) {
        const char* raw_chk = lotuskey_get_raw_text(session_);
        const char* comp_chk = lotuskey_get_composing_text(session_);
        if ((raw_chk && std::strlen(raw_chk) >= 48) || (comp_chk && std::strlen(comp_chk) >= 48)) {
            reset_session_locked();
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

    if (action == LOTUSKEY_ACTION_COMMIT && !is_composing_locked()) {
        const char* committed = lotuskey_get_last_text(session_);
        std::string curr_conv = convert_to_target_charset_locked(committed ? committed : "");
        write_utf16_response(curr_conv, resp.commit_utf16, sizeof(resp.commit_utf16) / sizeof(resp.commit_utf16[0]), resp.commit_len);
        resp.action = TSF_IPC_ACTION_COMMIT;
        resp.consumed = 1u;
        reset_session_locked();
        active_client_.composing = false;
        return resp;
    }

    if (is_composing_locked() || action == LOTUSKEY_ACTION_REPLACE || action == LOTUSKEY_ACTION_CONSUMED) {
        const char* curr_raw = lotuskey_get_composing_text(session_);
        std::string curr_utf8 = curr_raw ? curr_raw : "";
        prev_composed_ = curr_utf8;
        std::string curr_conv = convert_to_target_charset_locked(curr_utf8.c_str());
        write_utf16_response(curr_conv, resp.composing_utf16, sizeof(resp.composing_utf16) / sizeof(resp.composing_utf16[0]), resp.composing_len);
        resp.action = TSF_IPC_ACTION_UPDATE_COMPOSING;
        resp.consumed = 1u;
        active_client_.composing = true;
        return resp;
    }

    resp.action = TSF_IPC_ACTION_PASSTHROUGH;
    resp.consumed = 0u;
    active_client_.composing = false;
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
    std::lock_guard<std::mutex> lock(state_mutex_);

    if (!running_ || !cfg_.use_ime) {
        return false;
    }
    if (!active_client_.focused || active_client_.pid == 0) {
        return false;
    }

    const std::string fg_exe = normalize_exe_lower(exe_name);
    ClientPolicy pol = evaluate_policy_locked(fg_exe, window_class, focus_class);
    if (!pol.policy_active) {
        return false;
    }

    uint64_t check_now = (now_ms != 0) ? now_ms : static_cast<uint64_t>(GetTickCount64());
    if (freshness_window_ms_ > 0 &&
        check_now > active_client_.heartbeat_ms &&
        (check_now - active_client_.heartbeat_ms) > freshness_window_ms_) {
        return false;
    }

    if (fg_pid != 0 && active_client_.pid == fg_pid) {
        return true;
    }

    if (fg_hwnd_low32 != 0 && active_client_.hwnd_low32 != 0 && active_client_.hwnd_low32 == fg_hwnd_low32) {
        return true;
    }

    // UWP windows are hosted inside ApplicationFrameHost.exe (different PID from child CoreWindow)
    if (pol.is_uwp && fg_exe == "applicationframehost.exe" &&
        is_uwp_process_or_class(active_client_.exe_name, active_client_.window_class, active_client_.focus_class)) {
        return true;
    }

    return false;
}

TsfClientState TsfManager::active_client_state() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return active_client_;
}

std::string TsfManager::current_exe_dir() {
    wchar_t path[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return ".";
    }
    std::string full = wide_to_utf8_local(path, static_cast<int>(len));
    size_t slash = full.find_last_of("\\/");
    return (slash != std::string::npos) ? full.substr(0, slash) : ".";
}

std::string TsfManager::build_regsvr32_args(const std::string& dll_path, bool unregister) {
    return std::string(unregister ? "/s /u \"" : "/s \"") + dll_path + "\"";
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
    return "regsvr32.exe";
}

bool TsfManager::is_tsf_registered_in_registry() {
    const wchar_t* const kClsidPath = L"CLSID\\{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}\\InprocServer32";
    const wchar_t* const kUserClsidPath = L"Software\\Classes\\CLSID\\{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}\\InprocServer32";
    return check_clsid_reg_key(HKEY_CLASSES_ROOT, kClsidPath) ||
           check_clsid_reg_key(HKEY_CURRENT_USER, kUserClsidPath);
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
        std::string dll_path = WinConfigManager::join_path(dir, cand.filename);
        if (!file_exists_utf8(dll_path)) {
            continue;
        }
        ++found;
        std::string regsvr = resolve_regsvr32_exe(cand.wow64_32bit);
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
