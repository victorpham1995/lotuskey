#ifndef LOTUSKEY_WIN_AUTOSTART_H
#define LOTUSKEY_WIN_AUTOSTART_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <utility>
#include <vector>

namespace lotus::win {

struct AutostartOptions {
    std::string exe_path; // Defaults to current executable path when empty
    std::string reg_subkey = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    std::string reg_value_name = "LotusKey";
    std::string task_name = "LotusKey_Autostart";
    bool minimized = true;
    bool cleanup_legacy_task = false;
};

struct AutostartResult {
    bool ok = false;
    bool registry_active = false;
    bool task_scheduler_active = false;
    int command_exit_code = 0;
    std::string command_executed;
    std::string error_message;
};

class ICommandRunner {
public:
    virtual ~ICommandRunner() = default;
    virtual bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) = 0;
};

class Win32CommandRunner final : public ICommandRunner {
public:
    bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) override;
};

class RecordingCommandRunner final : public ICommandRunner {
public:
    struct Call {
        std::string executable;
        std::string args;
    };

    std::vector<Call> calls;
    bool next_run_ok = true;
    int next_exit_code = 0;
    int query_exit_code = 1; // 0 = task exists, 1 = not found

    void clear() { calls.clear(); }

    bool run(
        const std::string& executable_utf8,
        const std::string& args_utf8,
        int& out_exit_code
    ) override;
};

class AutostartWin {
public:
    static constexpr const char* kDefaultRunSubkey = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static constexpr const char* kDefaultRunValueName = "LotusKey";
    static constexpr const char* kDefaultTaskName = "LotusKey_Autostart";

    explicit AutostartWin(ICommandRunner* runner = nullptr);

    void set_command_runner(ICommandRunner* runner);
    ICommandRunner* command_runner() const { return runner_; }

    /// Synchronizes autostart registration:
    /// - autostart_enabled == false: removes both HKCU Run value and Task Scheduler entry.
    /// - autostart_enabled == true && run_as_admin == false: writes HKCU Run with --minimized and removes Task Scheduler entry.
    /// - autostart_enabled == true && run_as_admin == true: creates Highest Privilege ONLOGON task via SCHTASKS and removes HKCU Run entry.
    AutostartResult sync(
        bool autostart_enabled,
        bool run_as_admin,
        const AutostartOptions& opts = AutostartOptions{}
    ) const;

    bool is_task_scheduled(const AutostartOptions& opts = AutostartOptions{}) const;
    bool is_any_autostart_configured(const AutostartOptions& opts = AutostartOptions{}) const;

    // Static privilege & builder helpers
    static bool is_running_as_admin();
    static bool relaunch_elevated_uac(
        const std::string& exe_path,
        const std::string& args = "--minimized",
        HWND owner_hwnd = nullptr
    );
    static std::string current_exe_path();
    static std::string user_scoped_task_name(const std::string& base_name = kDefaultTaskName);
    static std::string build_run_command(const std::string& exe_path, bool minimized = true);
    static std::string build_task_xml(
        const std::string& exe_path,
        bool run_as_admin,
        bool minimized = true,
        const std::string& user_id_utf8 = std::string{}
    );
    static std::string build_schtasks_create_args(
        const std::string& exe_path,
        const std::string& task_name = kDefaultTaskName,
        bool minimized = true
    );
    static std::string build_schtasks_delete_args(
        const std::string& task_name = kDefaultTaskName
    );
    static std::string build_schtasks_query_args(
        const std::string& task_name = kDefaultTaskName
    );

    // HKCU Registry Run helpers (customizable subkey for isolated unit tests)
    static bool write_registry_run(
        const std::string& command_utf8,
        const AutostartOptions& opts = AutostartOptions{}
    );
    static bool remove_registry_run(const AutostartOptions& opts = AutostartOptions{});
    static bool is_registry_run_enabled(
        const AutostartOptions& opts = AutostartOptions{},
        std::string* out_command = nullptr
    );
    static bool delete_hkcu_test_key(const std::string& subkey_utf8);

private:
    static std::string resolve_schtasks_exe();

    Win32CommandRunner default_runner_;
    ICommandRunner* runner_ = nullptr;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_AUTOSTART_H
