#ifndef LOTUSKEY_WIN_IME_CONFLICT_WIN_H
#define LOTUSKEY_WIN_IME_CONFLICT_WIN_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lotus_strings.h"

namespace lotus::win {

struct CompetingImeProcess {
    std::string ime_name;
    std::string exe_name;
    uint32_t pid = 0;
};

struct CompetingImeStartup {
    std::string ime_name;
    std::string source; // "startup_folder" or "hkcu_run"
    std::string label;  // Filename or Registry Run value name
    std::string target; // Full file path or HKCU Run subkey
};

struct CompetingImeReport {
    std::vector<CompetingImeProcess> running_processes;
    std::vector<CompetingImeStartup> startup_entries;

    bool has_conflicts() const {
        return !running_processes.empty() || !startup_entries.empty();
    }
};

struct CompetingImeCleanupResult {
    size_t stopped_processes = 0;
    size_t failed_processes = 0;
    size_t removed_startup_files = 0;
    size_t removed_registry_entries = 0;
    size_t failed_startup_items = 0;
};

class ImeConflictWin {
public:
    /// Matches known competing Vietnamese IME executables by basename (case-insensitive).
    static std::string match_competing_ime_exe(const std::string& exe_or_path_utf8);

    /// Matches Startup shortcut filenames or Registry Run entries (never matches LotusKey).
    static std::string match_competing_ime_startup_label(const std::string& label_or_cmd_utf8);

    /// Resolves the current user's Windows Startup folder path.
    static std::string user_startup_dir();

    static std::vector<CompetingImeProcess> scan_running_processes();
    static std::vector<CompetingImeStartup> scan_startup_dir(const std::string& dir_utf8 = std::string{});
    static std::vector<CompetingImeStartup> scan_hkcu_run(
        const std::string& subkey_utf8 = "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
    );
    static CompetingImeReport scan_all(
        const std::string& startup_dir_utf8 = std::string{},
        const std::string& run_subkey_utf8 = "Software\\Microsoft\\Windows\\CurrentVersion\\Run"
    );

    static CompetingImeCleanupResult cleanup(
        const CompetingImeReport& report,
        bool stop_processes = true,
        bool remove_startup = true
    );

    static std::wstring format_conflict_prompt_message(const CompetingImeReport& report, LotusLang lang);
    static std::wstring format_cleanup_summary_message(const CompetingImeCleanupResult& res, LotusLang lang);
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_IME_CONFLICT_WIN_H
