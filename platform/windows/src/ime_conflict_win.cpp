#include "ime_conflict_win.h"

#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>

#include "win_config.h"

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

std::string trim_copy_local(const std::string& s) {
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

std::string strip_quotes_and_extract_exe_base(const std::string& raw) {
    std::string t = trim_copy_local(raw);
    if (t.empty()) return {};
    if (t.front() == '"' || t.front() == '\'') {
        char q = t.front();
        size_t end_q = t.find(q, 1);
        t = (end_q != std::string::npos) ? t.substr(1, end_q - 1) : t.substr(1);
    } else {
        std::string low = WinConfigManager::to_lower_ascii(t);
        size_t exe_pos = low.find(".exe");
        if (exe_pos != std::string::npos) {
            size_t after = exe_pos + 4;
            if (after == t.size() || std::isspace(static_cast<unsigned char>(t[after]))) {
                t = t.substr(0, after);
            }
        }
    }
    size_t slash = t.find_last_of("\\/");
    std::string base = (slash != std::string::npos) ? t.substr(slash + 1) : t;
    return WinConfigManager::to_lower_ascii(trim_copy_local(base));
}

bool contains_lotuskey_ci(const std::string& lower_str) {
    return lower_str.find("lotuskey") != std::string::npos ||
           lower_str.find("lotus key") != std::string::npos;
}

struct EnumCloseCtx {
    DWORD pid = 0;
};

BOOL CALLBACK enum_close_pid_windows_proc(HWND hwnd, LPARAM lParam) {
    const auto* ctx = reinterpret_cast<const EnumCloseCtx*>(lParam);
    if (!ctx || ctx->pid == 0) return FALSE;
    DWORD win_pid = 0;
    GetWindowThreadProcessId(hwnd, &win_pid);
    if (win_pid == ctx->pid) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

bool stop_process_by_pid(uint32_t pid) {
    if (pid == 0 || pid == static_cast<uint32_t>(GetCurrentProcessId())) {
        return false;
    }

    EnumCloseCtx ctx{ static_cast<DWORD>(pid) };
    EnumWindows(enum_close_pid_windows_proc, reinterpret_cast<LPARAM>(&ctx));

    HANDLE hproc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!hproc) {
        HANDLE hcheck = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
        if (!hcheck) {
            // Process already exited after WM_CLOSE or access denied (elevated)
            return GetLastError() != ERROR_ACCESS_DENIED;
        }
        DWORD code = 0;
        bool exited = (GetExitCodeProcess(hcheck, &code) && code != STILL_ACTIVE);
        CloseHandle(hcheck);
        return exited;
    }

    DWORD wait = WaitForSingleObject(hproc, 400);
    if (wait == WAIT_OBJECT_0) {
        CloseHandle(hproc);
        return true;
    }

    bool ok = (TerminateProcess(hproc, 0) != FALSE);
    if (ok) {
        WaitForSingleObject(hproc, 400);
    }
    CloseHandle(hproc);
    return ok;
}

} // namespace

std::string ImeConflictWin::match_competing_ime_exe(const std::string& exe_or_path_utf8) {
    const std::string base = strip_quotes_and_extract_exe_base(exe_or_path_utf8);
    if (base.empty() || contains_lotuskey_ci(base)) {
        return {};
    }

    struct ExeEntry {
        const char* exe;
        const char* display_name;
    };
    static const ExeEntry kKnownExes[] = {
        { "evkey64.exe", "EVKey" },
        { "evkey32.exe", "EVKey" },
        { "evkey.exe", "EVKey" },
        { "unikeynt.exe", "UniKey" },
        { "unikey.exe", "UniKey" },
        { "unikey32.exe", "UniKey" },
        { "unikey64.exe", "UniKey" },
        { "openkey64.exe", "OpenKey" },
        { "openkey32.exe", "OpenKey" },
        { "openkey.exe", "OpenKey" },
        { "gotiengviet.exe", "GoTiengViet" },
        { "gotiengviet64.exe", "GoTiengViet" },
        { "gotiengviet32.exe", "GoTiengViet" },
        { "vietkey.exe", "VietKey" },
        { "vknt.exe", "VietKey" }
    };
    for (const auto& entry : kKnownExes) {
        if (base == entry.exe) {
            return entry.display_name;
        }
    }
    return {};
}

std::string ImeConflictWin::match_competing_ime_startup_label(const std::string& label_or_cmd_utf8) {
    std::string clean = trim_copy_local(label_or_cmd_utf8);
    if (clean.empty()) return {};

    std::string low = WinConfigManager::to_lower_ascii(clean);
    if (contains_lotuskey_ci(low)) {
        return {};
    }

    std::string by_exe = match_competing_ime_exe(clean);
    if (!by_exe.empty()) {
        return by_exe;
    }

    struct TokenEntry {
        const char* token;
        const char* display_name;
    };
    static const TokenEntry kKnownTokens[] = {
        { "evkey", "EVKey" },
        { "unikey", "UniKey" },
        { "openkey", "OpenKey" },
        { "gotiengviet", "GoTiengViet" },
        { "vietkey", "VietKey" }
    };
    for (const auto& entry : kKnownTokens) {
        if (low.find(entry.token) != std::string::npos) {
            return entry.display_name;
        }
    }
    return {};
}

std::string ImeConflictWin::user_startup_dir() {
    wchar_t path_w[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_STARTUP, nullptr, SHGFP_TYPE_CURRENT, path_w)) &&
        path_w[0] != L'\0') {
        return wide_to_utf8_local(path_w);
    }

    wchar_t appdata_w[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"APPDATA", appdata_w, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return WinConfigManager::join_path(
            wide_to_utf8_local(appdata_w, static_cast<int>(len)),
            "Microsoft\\Windows\\Start Menu\\Programs\\Startup"
        );
    }
    return {};
}

std::vector<CompetingImeProcess> ImeConflictWin::scan_running_processes() {
    std::vector<CompetingImeProcess> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return out;
    }

    const DWORD self_pid = GetCurrentProcessId();
    std::set<uint32_t> seen_pids;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self_pid) {
                continue;
            }
            const std::string exe = wide_to_utf8_local(pe.szExeFile);
            const std::string ime = match_competing_ime_exe(exe);
            if (!ime.empty() && seen_pids.insert(static_cast<uint32_t>(pe.th32ProcessID)).second) {
                out.push_back(CompetingImeProcess{ ime, exe, static_cast<uint32_t>(pe.th32ProcessID) });
            }
        } while (Process32NextW(snap, &pe));
    }

    CloseHandle(snap);
    return out;
}

std::vector<CompetingImeStartup> ImeConflictWin::scan_startup_dir(const std::string& dir_utf8) {
    std::vector<CompetingImeStartup> out;
    std::string target_dir = dir_utf8.empty() ? user_startup_dir() : dir_utf8;
    if (target_dir.empty()) {
        return out;
    }

    std::string pattern = WinConfigManager::join_path(target_dir, "*");
    std::wstring pattern_w = utf8_to_wide_local(pattern);
    if (pattern_w.empty()) {
        return out;
    }

    WIN32_FIND_DATAW fd{};
    HANDLE hfind = FindFirstFileW(pattern_w.c_str(), &fd);
    if (hfind == INVALID_HANDLE_VALUE) {
        return out;
    }

    do {
        if ((fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
            continue;
        }
        const std::string fname = wide_to_utf8_local(fd.cFileName);
        if (fname.empty() || fname == "." || fname == "..") {
            continue;
        }
        const std::string ime = match_competing_ime_startup_label(fname);
        if (!ime.empty()) {
            out.push_back(CompetingImeStartup{
                ime,
                "startup_folder",
                fname,
                WinConfigManager::join_path(target_dir, fname)
            });
        }
    } while (FindNextFileW(hfind, &fd));

    FindClose(hfind);
    return out;
}

std::vector<CompetingImeStartup> ImeConflictWin::scan_hkcu_run(const std::string& subkey_utf8) {
    std::vector<CompetingImeStartup> out;
    std::wstring subkey_w = utf8_to_wide_local(subkey_utf8);
    if (subkey_w.empty()) {
        return out;
    }

    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey_w.c_str(), 0, KEY_QUERY_VALUE, &hk) != ERROR_SUCCESS || !hk) {
        return out;
    }

    std::vector<wchar_t> name_buf(512, L'\0');
    std::vector<wchar_t> data_buf(1024, L'\0');
    for (DWORD idx = 0;; ++idx) {
        DWORD name_len = static_cast<DWORD>(name_buf.size());
        DWORD type = 0;
        DWORD data_bytes = static_cast<DWORD>(data_buf.size() * sizeof(wchar_t));
        LONG rc = RegEnumValueW(
            hk,
            idx,
            name_buf.data(),
            &name_len,
            nullptr,
            &type,
            reinterpret_cast<LPBYTE>(data_buf.data()),
            &data_bytes
        );
        if (rc == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (rc == ERROR_MORE_DATA) {
            if (data_bytes > data_buf.size() * sizeof(wchar_t) && data_bytes <= 65536u) {
                data_buf.resize((data_bytes / sizeof(wchar_t)) + 2u, L'\0');
            }
            if (name_len + 2u > name_buf.size() && name_len <= 4096u) {
                name_buf.resize(name_len + 2u, L'\0');
            }
            name_len = static_cast<DWORD>(name_buf.size());
            data_bytes = static_cast<DWORD>(data_buf.size() * sizeof(wchar_t));
            rc = RegEnumValueW(
                hk,
                idx,
                name_buf.data(),
                &name_len,
                nullptr,
                &type,
                reinterpret_cast<LPBYTE>(data_buf.data()),
                &data_bytes
            );
        }
        if (rc != ERROR_SUCCESS) {
            continue;
        }

        const std::string val_name = wide_to_utf8_local(name_buf.data(), static_cast<int>(name_len));
        std::string val_cmd;
        if (type == REG_SZ || type == REG_EXPAND_SZ) {
            size_t wchars = data_bytes / sizeof(wchar_t);
            if (wchars > 0 && wchars <= data_buf.size()) {
                data_buf[std::min(wchars, data_buf.size() - 1)] = L'\0';
                val_cmd = wide_to_utf8_local(data_buf.data());
            }
        }

        const std::string name_low = WinConfigManager::to_lower_ascii(val_name);
        if (contains_lotuskey_ci(name_low) ||
            contains_lotuskey_ci(WinConfigManager::to_lower_ascii(val_cmd))) {
            continue;
        }

        std::string ime = match_competing_ime_startup_label(val_name);
        if (ime.empty() && !val_cmd.empty()) {
            ime = match_competing_ime_startup_label(val_cmd);
        }
        if (!ime.empty()) {
            out.push_back(CompetingImeStartup{
                ime,
                "hkcu_run",
                val_name,
                subkey_utf8
            });
        }
    }

    RegCloseKey(hk);
    return out;
}

CompetingImeReport ImeConflictWin::scan_all(
    const std::string& startup_dir_utf8,
    const std::string& run_subkey_utf8
) {
    CompetingImeReport report;
    report.running_processes = scan_running_processes();
    report.startup_entries = scan_startup_dir(startup_dir_utf8);
    std::vector<CompetingImeStartup> run_entries = scan_hkcu_run(run_subkey_utf8);
    report.startup_entries.insert(
        report.startup_entries.end(),
        run_entries.begin(),
        run_entries.end()
    );
    return report;
}

CompetingImeCleanupResult ImeConflictWin::cleanup(
    const CompetingImeReport& report,
    bool stop_processes,
    bool remove_startup
) {
    CompetingImeCleanupResult res;

    if (stop_processes) {
        std::set<uint32_t> stopped_or_attempted;
        for (const auto& proc : report.running_processes) {
            if (!stopped_or_attempted.insert(proc.pid).second) {
                continue;
            }
            if (stop_process_by_pid(proc.pid)) {
                ++res.stopped_processes;
            } else {
                ++res.failed_processes;
            }
        }
    }

    if (remove_startup) {
        for (const auto& item : report.startup_entries) {
            if (item.source == "startup_folder") {
                std::wstring path_w = utf8_to_wide_local(item.target);
                DWORD attrs = path_w.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path_w.c_str());
                if (attrs != INVALID_FILE_ATTRIBUTES &&
                    (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0 &&
                    DeleteFileW(path_w.c_str()) != FALSE) {
                    ++res.removed_startup_files;
                } else {
                    ++res.failed_startup_items;
                }
            } else if (item.source == "hkcu_run") {
                std::wstring subkey_w = utf8_to_wide_local(item.target);
                std::wstring label_w = utf8_to_wide_local(item.label);
                HKEY hk = nullptr;
                bool ok = false;
                if (!subkey_w.empty() && !label_w.empty() &&
                    RegOpenKeyExW(HKEY_CURRENT_USER, subkey_w.c_str(), 0, KEY_SET_VALUE, &hk) == ERROR_SUCCESS &&
                    hk) {
                    LONG rc = RegDeleteValueW(hk, label_w.c_str());
                    ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
                    RegCloseKey(hk);
                }
                if (ok) {
                    ++res.removed_registry_entries;
                } else {
                    ++res.failed_startup_items;
                }
            }
        }
    }

    return res;
}

std::wstring ImeConflictWin::format_conflict_prompt_message(const CompetingImeReport& report, LotusLang lang) {
    const bool is_en = (lang == LOTUS_LANG_EN);

    struct Agg {
        bool running = false;
        std::vector<std::string> startup_labels;
    };
    std::map<std::string, Agg> grouped;
    for (const auto& p : report.running_processes) {
        grouped[p.ime_name].running = true;
    }
    for (const auto& s : report.startup_entries) {
        auto& labels = grouped[s.ime_name].startup_labels;
        if (std::find(labels.begin(), labels.end(), s.label) == labels.end()) {
            labels.push_back(s.label);
        }
    }

    std::ostringstream oss;
    if (is_en) {
        oss << "Another Vietnamese input method was detected and may conflict with Lotus Key "
               "(causing dropped tones or duplicated characters):\n\n";
    } else {
        oss << "Phát hiện bộ gõ tiếng Việt khác có thể xung đột với Lotus Key "
               "(gây mất dấu hoặc nhảy chữ):\n\n";
    }

    for (const auto& kv : grouped) {
        oss << "• " << kv.first << " (";
        bool need_comma = false;
        if (kv.second.running) {
            oss << (is_en ? "running" : "đang chạy");
            need_comma = true;
        }
        if (!kv.second.startup_labels.empty()) {
            if (need_comma) oss << ", ";
            oss << (is_en ? "autostart: " : "tự khởi động: ");
            for (size_t i = 0; i < kv.second.startup_labels.size(); ++i) {
                if (i > 0) oss << ", ";
                oss << kv.second.startup_labels[i];
            }
        }
        oss << ")\n";
    }

    if (is_en) {
        oss << "\nDo you want Lotus Key to stop and remove its autostart entry?\n\n"
            << "Yes: Clean up now\n"
            << "No: Keep as is (ask again next launch)\n"
            << "Cancel: Do not ask again";
    } else {
        oss << "\nBạn có muốn Lotus Key tắt và gỡ tự khởi động bộ gõ trên không?\n\n"
            << "Yes: Tắt và gỡ tự khởi động ngay\n"
            << "No: Giữ nguyên (hỏi lại lần sau)\n"
            << "Cancel: Không nhắc lại nữa";
    }

    return utf8_to_wide_local(oss.str());
}

std::wstring ImeConflictWin::format_cleanup_summary_message(const CompetingImeCleanupResult& res, LotusLang lang) {
    const bool is_en = (lang == LOTUS_LANG_EN);
    const size_t removed_startup = res.removed_startup_files + res.removed_registry_entries;

    std::ostringstream oss;
    if (is_en) {
        oss << "Cleanup completed:\n"
            << "• Stopped processes: " << res.stopped_processes << "\n"
            << "• Removed autostart entries: " << removed_startup;
        if (res.failed_processes > 0 || res.failed_startup_items > 0) {
            oss << "\n\nSome items could not be removed ("
                << (res.failed_processes + res.failed_startup_items)
                << "). Administrator privileges may be required.";
        }
    } else {
        oss << "Đã dọn dẹp xong:\n"
            << "• Đã tắt tiến trình: " << res.stopped_processes << "\n"
            << "• Đã gỡ mục tự khởi động: " << removed_startup;
        if (res.failed_processes > 0 || res.failed_startup_items > 0) {
            oss << "\n\nMột số mục chưa tắt hoặc chưa gỡ được ("
                << (res.failed_processes + res.failed_startup_items)
                << "), có thể do đang chạy bằng quyền Admin.";
        }
    }

    return utf8_to_wide_local(oss.str());
}

} // namespace lotus::win
