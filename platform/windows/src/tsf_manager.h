#ifndef LOTUSKEY_WIN_TSF_MANAGER_H
#define LOTUSKEY_WIN_TSF_MANAGER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "input_sender.h"
#include "lotus_charset.h"
#include "lotus_engine_rules.h"
#include "lotuskey.h"
#include "tsf_ipc.h"
#include "win_config.h"

namespace lotus::win {

struct TsfClientState {
    uint32_t pid = 0;
    uint32_t hwnd_low32 = 0;
    std::string exe_name;
    std::string window_class;
    std::string focus_class;
    bool focused = false;
    bool composing = false;
    uint64_t heartbeat_ms = 0;
};

struct TsfRegistrationResult {
    bool ok = false;
    int command_exit_code = 0;
    std::string command_executed;
    std::string error_message;
};

class ITsfCommandRunner {
public:
    virtual ~ITsfCommandRunner() = default;
    virtual bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) = 0;
};

class Win32TsfCommandRunner final : public ITsfCommandRunner {
public:
    void set_allow_uac_elevation(bool allow) { allow_uac_elevation_ = allow; }
    bool allow_uac_elevation() const { return allow_uac_elevation_; }

    bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) override;

private:
    bool allow_uac_elevation_ = false;
};

class RecordingTsfCommandRunner final : public ITsfCommandRunner {
public:
    struct Call {
        std::string executable;
        std::string args;
    };

    std::vector<Call> calls;
    bool next_run_ok = true;
    int next_exit_code = 0;

    void clear() { calls.clear(); }

    bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) override;
};

/// Host-side TSF IPC server and lifecycle/registration manager inside LotusKey.exe.
class TsfManager {
public:
    explicit TsfManager(ITsfCommandRunner* cmd_runner = nullptr);
    ~TsfManager();

    TsfManager(const TsfManager&) = delete;
    TsfManager& operator=(const TsfManager&) = delete;

    void apply_config(const WinConfig& cfg);
    void set_macros(const LotusMacroTable& macros);
    void set_command_runner(ITsfCommandRunner* runner);
    void set_allow_uac_elevation(bool allow) { default_cmd_runner_.set_allow_uac_elevation(allow); }

    void set_freshness_window_ms(uint64_t window_ms);
    uint64_t freshness_window_ms() const;

    bool start(const TsfIpcNames& names = TsfIpcNames::with_suffix());
    void stop();
    bool is_running() const;

    /// Evaluates whether an active TSF DLL client currently owns input for the foreground window.
    bool is_tsf_active_for_foreground(
        uint32_t fg_pid,
        const std::string& exe_name,
        const std::string& window_class,
        const std::string& focus_class = std::string{},
        uint64_t now_ms = 0,
        uint32_t fg_hwnd_low32 = 0
    ) const;

    /// Returns a snapshot of the most recently active TSF client state.
    TsfClientState active_client_state() const;

    /// Resets TSF composition state cleanly (e.g. on config change or focus loss).
    void reset_session();

    /// Registers/unregisters lotuskey_tsf64.dll and lotuskey_tsf32.dll via regsvr32.
    TsfRegistrationResult register_tsf_dlls(const std::string& base_dir = std::string{}) const;
    TsfRegistrationResult unregister_tsf_dlls(const std::string& base_dir = std::string{}) const;

    static std::string current_exe_dir();
    static std::string build_regsvr32_args(const std::string& dll_path, bool unregister);
    static std::string resolve_regsvr32_exe(bool wow64_32bit);
    static bool is_tsf_registered_in_registry();
    static bool is_uwp_process_or_class(
        const std::string& exe_lower,
        const std::string& window_class,
        const std::string& focus_class
    );

private:
    struct ClientPolicy {
        bool policy_active = false;
        bool engine_enabled = true;
        bool excluded = false;
        bool is_browser = false;
        bool is_uwp = false;
        int input_method_override = -1;
    };

    struct TsfSessionEntry {
        uint64_t client_key = 0;
        uint32_t client_pid = 0;
        uint32_t hwnd_low32 = 0;
        uint64_t last_used_seq = 0;
        lotuskey_session_t session = nullptr;
        int effective_input_method = -1;
        std::string prev_composed;
        char raw_typed[512]{};
        size_t raw_typed_len = 0;
        char off_mode_raw[512]{};
        size_t off_mode_raw_len = 0;
        uint32_t last_off_test_vk = 0;
        uint64_t last_off_test_ts = 0;
        char last_bracket_key = 0;
        bool replayed_after_backspace = false;
    };
    static constexpr size_t kMaxClientSessions = 8;

    static uint64_t make_client_key(uint32_t pid, uint32_t hwnd_low32);
    void server_thread_proc();
    void pipe_thread_proc();
    TsfIpcResponse handle_request(const TsfIpcRequest& req, uint32_t verified_pipe_pid = 0, const std::string& pre_resolved_exe = std::string{});
    TsfIpcResponse handle_request_locked(const TsfIpcRequest& req, uint32_t verified_pipe_pid, const std::string& resolved_exe);
    ClientPolicy evaluate_policy_locked(
        const std::string& exe_lower,
        const std::string& window_class,
        const std::string& focus_class
    ) const;
    TsfSessionEntry& acquire_session_locked(uint32_t pid, uint32_t hwnd_low32, int input_method_override = -1);
    TsfSessionEntry* find_session_locked(uint32_t pid, uint32_t hwnd_low32);
    void sync_entry_settings_locked(TsfSessionEntry& entry, int input_method_override = -1);
    void sync_session_settings_locked();
    void reset_entry_locked(TsfSessionEntry& entry);
    void reset_session_locked();
    void destroy_all_sessions_locked();
    bool is_composing_locked(const TsfSessionEntry* entry) const;
    std::string convert_to_target_charset_locked(const char* utf8) const;
    std::string finalize_commit_utf8_locked(TsfSessionEntry& entry, bool apply_macro);
    void publish_shared_config_state_locked();
    void publish_fast_snapshot_locked();
    TsfRegistrationResult run_regsvr32_for_dlls(const std::string& base_dir, bool unregister) const;

    mutable std::mutex state_mutex_;
    WinConfig cfg_;
    LotusMacroTable macros_{};
    std::vector<TsfSessionEntry> sessions_;
    uint64_t session_lru_seq_ = 0;
    uint32_t config_gen_ = 1;

    TsfClientState active_client_{};
    uint64_t freshness_window_ms_ = kTsfIpcDefaultFreshnessMs;

    struct ActiveForegroundSnapshot {
        std::atomic<uint32_t> seq{0};
        uint32_t pid = 0;
        uint32_t hwnd_low32 = 0;
        uint64_t heartbeat_ms = 0;
        uint64_t freshness_window_ms = kTsfIpcDefaultFreshnessMs;
        bool running = false;
        bool use_ime = false;
        bool ime_browser = true;
        bool ime_uwp = true;
        bool focused = false;
        bool is_uwp = false;
        bool policy_active = false;
        char exe_name[64]{};
        char window_class[128]{};
        char focus_class[128]{};
    };
    mutable ActiveForegroundSnapshot fg_snap_{};

    std::atomic<uint32_t> fast_active_pid_{0};
    std::atomic<uint32_t> fast_active_hwnd_low32_{0};
    std::atomic<uint32_t> fast_flags_{0};
    std::atomic<uint64_t> fast_heartbeat_ms_{0};

    Win32TsfCommandRunner default_cmd_runner_;
    ITsfCommandRunner* cmd_runner_ = nullptr;

    TsfIpcNames names_;
    HANDLE map_handle_ = nullptr;
    TsfIpcSharedMemory* view_ = nullptr;
    HANDLE fast_map_handle_ = nullptr;
    TsfIpcFastState* fast_view_ = nullptr;
    HANDLE mutex_handle_ = nullptr;
    HANDLE req_event_ = nullptr;
    HANDLE resp_event_ = nullptr;
    HANDLE stop_event_ = nullptr;
    std::thread server_thread_;
    std::thread pipe_thread_;
    std::atomic<bool> running_{false};
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_TSF_MANAGER_H
