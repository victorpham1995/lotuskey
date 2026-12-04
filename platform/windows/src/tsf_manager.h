#ifndef LOTUSKEY_WIN_TSF_MANAGER_H
#define LOTUSKEY_WIN_TSF_MANAGER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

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
    bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) override;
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
    };

    void server_thread_proc();
    TsfIpcResponse handle_request(const TsfIpcRequest& req);
    ClientPolicy evaluate_policy_locked(
        const std::string& exe_lower,
        const std::string& window_class,
        const std::string& focus_class
    ) const;
    void sync_session_settings_locked();
    void reset_session_locked();
    bool is_composing_locked() const;
    std::string convert_to_target_charset_locked(const char* utf8) const;
    std::string finalize_commit_utf8_locked(bool apply_macro);
    TsfRegistrationResult run_regsvr32_for_dlls(const std::string& base_dir, bool unregister) const;

    mutable std::mutex state_mutex_;
    WinConfig cfg_;
    LotusMacroTable macros_{};
    lotuskey_session_t session_ = nullptr;

    std::string prev_composed_;
    char raw_typed_[512]{};
    size_t raw_typed_len_ = 0;
    char last_bracket_key_ = 0;
    bool replayed_after_backspace_ = false;

    TsfClientState active_client_{};
    uint64_t freshness_window_ms_ = kTsfIpcDefaultFreshnessMs;

    Win32TsfCommandRunner default_cmd_runner_;
    ITsfCommandRunner* cmd_runner_ = nullptr;

    TsfIpcNames names_;
    HANDLE map_handle_ = nullptr;
    TsfIpcSharedMemory* view_ = nullptr;
    HANDLE mutex_handle_ = nullptr;
    HANDLE req_event_ = nullptr;
    HANDLE resp_event_ = nullptr;
    HANDLE stop_event_ = nullptr;
    std::thread server_thread_;
    bool running_ = false;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_TSF_MANAGER_H
