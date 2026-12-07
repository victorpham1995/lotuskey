#include "autostart_win.h"

#include <sddl.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace lotus::win {

namespace {

std::wstring utf8_to_wide_local(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), &out[0], needed);
    return out;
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

std::string strip_outer_quotes(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    std::string t = s.substr(start, end - start);
    if (t.size() >= 2 && t.front() == '"' && t.back() == '"') {
        t = t.substr(1, t.size() - 2);
    }
    return t;
}

bool is_safe_abs_exe_path(const std::string& p) {
    if (p.size() < 3) return false;
    const bool has_drive = (std::isalpha(static_cast<unsigned char>(p[0])) != 0 && p[1] == ':' && (p[2] == '\\' || p[2] == '/'));
    const bool has_unc = (p.size() >= 5 && p[0] == '\\' && p[1] == '\\');
    if (!has_drive && !has_unc) return false;
    for (unsigned char ch : p) {
        if (ch < 0x20u || ch == '"') {
            return false;
        }
    }
    return true;
}

std::string sanitize_exe_for_args(const std::string& exe_path) {
    std::string clean = strip_outer_quotes(exe_path);
    clean.erase(
        std::remove_if(clean.begin(), clean.end(), [](unsigned char c) {
            return c < 0x20u || c == '"';
        }),
        clean.end()
    );
    return clean;
}

std::string xml_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char ch : s) {
        switch (ch) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

std::string current_user_sid_utf8() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return {};
    }
    DWORD needed = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &needed);
    if (needed == 0) {
        CloseHandle(tok);
        return {};
    }
    std::vector<BYTE> buf(needed, 0);
    std::string sid_utf8;
    if (GetTokenInformation(tok, TokenUser, buf.data(), needed, &needed)) {
        auto* tu = reinterpret_cast<const TOKEN_USER*>(buf.data());
        LPWSTR sid_w = nullptr;
        if (tu->User.Sid && ConvertSidToStringSidW(tu->User.Sid, &sid_w) && sid_w) {
            sid_utf8 = wide_to_utf8_local(sid_w);
            LocalFree(sid_w);
        }
    }
    CloseHandle(tok);
    return sid_utf8;
}

uint32_t fnv1a_32_ascii(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::string write_temp_task_xml_utf16le(const std::string& xml_utf8) {
    wchar_t temp_dir[MAX_PATH]{};
    DWORD n = GetTempPathW(MAX_PATH, temp_dir);
    if (n == 0 || n >= MAX_PATH) return {};
    wchar_t temp_file[MAX_PATH]{};
    if (GetTempFileNameW(temp_dir, L"lkx", 0, temp_file) == 0) return {};

    std::wstring wide_xml = utf8_to_wide_local(xml_utf8);
    if (wide_xml.empty()) {
        DeleteFileW(temp_file);
        return {};
    }
    HANDLE h = CreateFileW(
        temp_file,
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileW(temp_file);
        return {};
    }
    const uint16_t bom = 0xFEFFu;
    DWORD written = 0;
    BOOL ok = WriteFile(h, &bom, sizeof(bom), &written, nullptr) && written == sizeof(bom);
    if (ok) {
        const DWORD bytes = static_cast<DWORD>(wide_xml.size() * sizeof(wchar_t));
        ok = WriteFile(h, wide_xml.data(), bytes, &written, nullptr) && written == bytes;
    }
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(temp_file);
        return {};
    }
    return wide_to_utf8_local(temp_file);
}

std::string sanitize_task_name(const std::string& task_name) {
    std::string clean = strip_outer_quotes(task_name);
    if (clean.empty()) return AutostartWin::kDefaultTaskName;
    clean.erase(
        std::remove_if(clean.begin(), clean.end(), [](char c) {
            return c == '"' || c == '\r' || c == '\n' || c == '\0' ||
                   c == '&' || c == '|' || c == '<' || c == '>' || c == ';';
        }),
        clean.end()
    );
    return clean.empty() ? std::string(AutostartWin::kDefaultTaskName) : clean;
}

bool delete_hkcu_key_recursive(HKEY root, const std::wstring& subkey) {
    HKEY hkey = nullptr;
    LONG open_rc = RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WRITE, &hkey);
    if (open_rc == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    if (open_rc != ERROR_SUCCESS) {
        return false;
    }

    while (true) {
        wchar_t child_name[256]{};
        DWORD child_len = static_cast<DWORD>(sizeof(child_name) / sizeof(child_name[0]));
        LONG enum_rc = RegEnumKeyExW(hkey, 0, child_name, &child_len, nullptr, nullptr, nullptr, nullptr);
        if (enum_rc == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (enum_rc != ERROR_SUCCESS) {
            RegCloseKey(hkey);
            return false;
        }
        std::wstring child_path = subkey + L"\\" + std::wstring(child_name, child_len);
        if (!delete_hkcu_key_recursive(root, child_path)) {
            RegCloseKey(hkey);
            return false;
        }
    }

    RegCloseKey(hkey);
    LONG del_rc = RegDeleteKeyW(root, subkey.c_str());
    return (del_rc == ERROR_SUCCESS || del_rc == ERROR_FILE_NOT_FOUND);
}

} // namespace

bool Win32CommandRunner::run(
    const std::string& executable_utf8,
    const std::string& args_utf8,
    int& out_exit_code
) {
    out_exit_code = -1;
    std::wstring exe_w = utf8_to_wide_local(executable_utf8);
    if (exe_w.empty()) return false;

    std::string full_cmd = "\"" + executable_utf8 + "\"";
    if (!args_utf8.empty()) {
        full_cmd += " " + args_utf8;
    }
    std::wstring cmd_w = utf8_to_wide_local(full_cmd);
    if (cmd_w.empty()) return false;

    std::vector<wchar_t> cmd_buf(cmd_w.begin(), cmd_w.end());
    cmd_buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(
            exe_w.c_str(),
            cmd_buf.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &pi)) {
        return false;
    }

    DWORD wait_rc = WaitForSingleObject(pi.hProcess, 10000);
    if (wait_rc == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        out_exit_code = -1;
        return false;
    }
    DWORD code = 1;
    BOOL got_code = GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (!got_code) return false;
    out_exit_code = static_cast<int>(code);
    return true;
}

bool RecordingCommandRunner::run(
    const std::string& executable_utf8,
    const std::string& args_utf8,
    int& out_exit_code
) {
    calls.push_back(Call{ executable_utf8, args_utf8 });
    if (args_utf8.rfind("/Query", 0) == 0) {
        out_exit_code = query_exit_code;
        return next_run_ok;
    }
    out_exit_code = next_exit_code;
    return next_run_ok;
}

AutostartWin::AutostartWin(ICommandRunner* runner)
    : runner_(runner ? runner : &default_runner_) {}

void AutostartWin::set_command_runner(ICommandRunner* runner) {
    runner_ = runner ? runner : &default_runner_;
}

bool AutostartWin::is_running_as_admin() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }

    TOKEN_ELEVATION elev{};
    DWORD returned = 0;
    bool is_admin = false;
    if (GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &returned)) {
        is_admin = (elev.TokenIsElevated != 0);
    }
    CloseHandle(token);
    return is_admin;
}

bool AutostartWin::relaunch_elevated_uac(
    const std::string& exe_path,
    const std::string& args,
    HWND owner_hwnd
) {
    std::string target = exe_path.empty() ? current_exe_path() : strip_outer_quotes(exe_path);
    std::wstring exe_w = utf8_to_wide_local(target);
    std::wstring args_w = utf8_to_wide_local(args);
    if (exe_w.empty()) return false;

    HINSTANCE res = ShellExecuteW(
        owner_hwnd,
        L"runas",
        exe_w.c_str(),
        args_w.empty() ? nullptr : args_w.c_str(),
        nullptr,
        SW_SHOWNORMAL
    );
    return reinterpret_cast<INT_PTR>(res) > 32;
}

std::string AutostartWin::user_scoped_task_name(const std::string& base_name) {
    std::string clean_base = sanitize_task_name(base_name);
    std::string sid = current_user_sid_utf8();
    if (sid.empty()) return clean_base;
    char hex[16]{};
    std::snprintf(hex, sizeof(hex), "%08x", fnv1a_32_ascii(sid));
    return clean_base + "_" + hex;
}

std::string AutostartWin::build_task_xml(
    const std::string& exe_path,
    bool run_as_admin,
    bool minimized,
    const std::string& user_id_utf8
) {
    std::string clean_exe = sanitize_exe_for_args(exe_path);
    if (clean_exe.empty()) return {};
    std::string uid = user_id_utf8.empty() ? current_user_sid_utf8() : user_id_utf8;
    std::string escaped_exe = xml_escape(clean_exe);

    std::string xml =
        "<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
        "<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
        "  <Triggers>\r\n"
        "    <LogonTrigger>\r\n"
        "      <Enabled>true</Enabled>\r\n";
    if (!uid.empty()) {
        xml += "      <UserId>" + xml_escape(uid) + "</UserId>\r\n";
    }
    xml +=
        "    </LogonTrigger>\r\n"
        "  </Triggers>\r\n"
        "  <Principals>\r\n"
        "    <Principal id=\"Author\">\r\n";
    if (!uid.empty()) {
        xml += "      <UserId>" + xml_escape(uid) + "</UserId>\r\n";
    }
    xml += std::string("      <LogonType>InteractiveToken</LogonType>\r\n") +
           "      <RunLevel>" + (run_as_admin ? "HighestAvailable" : "LeastPrivilege") + "</RunLevel>\r\n"
           "    </Principal>\r\n"
           "  </Principals>\r\n"
           "  <Settings>\r\n"
           "    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\r\n"
           "    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\r\n"
           "    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\r\n"
           "    <AllowHardTerminate>true</AllowHardTerminate>\r\n"
           "    <StartWhenAvailable>true</StartWhenAvailable>\r\n"
           "    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\r\n"
           "  </Settings>\r\n"
           "  <Actions Context=\"Author\">\r\n"
           "    <Exec>\r\n"
           "      <Command>" + escaped_exe + "</Command>\r\n";
    if (minimized) {
        xml += "      <Arguments>--minimized</Arguments>\r\n";
    }
    xml +=
        "    </Exec>\r\n"
        "  </Actions>\r\n"
        "</Task>\r\n";
    return xml;
}

std::string AutostartWin::current_exe_path() {
    std::vector<wchar_t> buf(1024, L'\0');
    while (true) {
        DWORD copied = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (copied == 0) return {};
        if (copied < buf.size() - 1) {
            return wide_to_utf8_local(buf.data(), static_cast<int>(copied));
        }
        if (buf.size() >= 32768) {
            return wide_to_utf8_local(buf.data(), static_cast<int>(copied));
        }
        buf.resize(buf.size() * 2, L'\0');
    }
}

std::string AutostartWin::resolve_schtasks_exe() {
    wchar_t sys_dir[MAX_PATH]{};
    UINT len = GetSystemDirectoryW(sys_dir, static_cast<UINT>(sizeof(sys_dir) / sizeof(sys_dir[0])));
    if (len > 0 && len < MAX_PATH) {
        std::string dir = wide_to_utf8_local(sys_dir, static_cast<int>(len));
        if (!dir.empty() && dir.back() != '\\') dir.push_back('\\');
        return dir + "schtasks.exe";
    }
    return {};
}

std::string AutostartWin::build_run_command(const std::string& exe_path, bool minimized) {
    std::string clean_exe = sanitize_exe_for_args(exe_path);
    if (clean_exe.empty()) return {};
    std::string cmd = "\"" + clean_exe + "\"";
    if (minimized) {
        cmd += " --minimized";
    }
    return cmd;
}

std::string AutostartWin::build_schtasks_create_args(
    const std::string& exe_path,
    const std::string& task_name,
    bool minimized
) {
    std::string clean_exe = sanitize_exe_for_args(exe_path);
    if (clean_exe.empty()) return {};
    std::string clean_task = sanitize_task_name(task_name);
    std::string tr_inner = "\\\"" + clean_exe + "\\\"";
    if (minimized) {
        tr_inner += " --minimized";
    }
    return "/Create /TN \"" + clean_task + "\" /TR \"" + tr_inner + "\" /SC ONLOGON /RL HIGHEST /F";
}

std::string AutostartWin::build_schtasks_delete_args(const std::string& task_name) {
    std::string clean_task = sanitize_task_name(task_name);
    return "/Delete /TN \"" + clean_task + "\" /F";
}

std::string AutostartWin::build_schtasks_query_args(const std::string& task_name) {
    std::string clean_task = sanitize_task_name(task_name);
    return "/Query /TN \"" + clean_task + "\"";
}

bool AutostartWin::write_registry_run(const std::string& command_utf8, const AutostartOptions& opts) {
    std::string subkey_utf8 = opts.reg_subkey.empty() ? std::string(kDefaultRunSubkey) : opts.reg_subkey;
    std::string val_name_utf8 = opts.reg_value_name.empty() ? std::string(kDefaultRunValueName) : opts.reg_value_name;

    std::wstring subkey_w = utf8_to_wide_local(subkey_utf8);
    std::wstring val_name_w = utf8_to_wide_local(val_name_utf8);
    std::wstring cmd_w = utf8_to_wide_local(command_utf8);
    if (subkey_w.empty() || val_name_w.empty()) return false;

    HKEY hkey = nullptr;
    LONG rc = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        subkey_w.c_str(),
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_SET_VALUE,
        nullptr,
        &hkey,
        nullptr
    );
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    DWORD bytes = static_cast<DWORD>((cmd_w.size() + 1) * sizeof(wchar_t));
    rc = RegSetValueExW(
        hkey,
        val_name_w.c_str(),
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(cmd_w.c_str()),
        bytes
    );
    RegCloseKey(hkey);
    return rc == ERROR_SUCCESS;
}

bool AutostartWin::remove_registry_run(const AutostartOptions& opts) {
    std::string subkey_utf8 = opts.reg_subkey.empty() ? std::string(kDefaultRunSubkey) : opts.reg_subkey;
    std::string val_name_utf8 = opts.reg_value_name.empty() ? std::string(kDefaultRunValueName) : opts.reg_value_name;

    std::wstring subkey_w = utf8_to_wide_local(subkey_utf8);
    std::wstring val_name_w = utf8_to_wide_local(val_name_utf8);
    if (subkey_w.empty() || val_name_w.empty()) return false;

    HKEY hkey = nullptr;
    LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, subkey_w.c_str(), 0, KEY_SET_VALUE, &hkey);
    if (rc == ERROR_FILE_NOT_FOUND) {
        return true;
    }
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    rc = RegDeleteValueW(hkey, val_name_w.c_str());
    RegCloseKey(hkey);
    return (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
}

bool AutostartWin::is_registry_run_enabled(
    const AutostartOptions& opts,
    std::string* out_command
) {
    if (out_command) out_command->clear();

    std::string subkey_utf8 = opts.reg_subkey.empty() ? std::string(kDefaultRunSubkey) : opts.reg_subkey;
    std::string val_name_utf8 = opts.reg_value_name.empty() ? std::string(kDefaultRunValueName) : opts.reg_value_name;

    std::wstring subkey_w = utf8_to_wide_local(subkey_utf8);
    std::wstring val_name_w = utf8_to_wide_local(val_name_utf8);
    if (subkey_w.empty() || val_name_w.empty()) return false;

    HKEY hkey = nullptr;
    LONG rc = RegOpenKeyExW(HKEY_CURRENT_USER, subkey_w.c_str(), 0, KEY_QUERY_VALUE, &hkey);
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    DWORD type = 0;
    DWORD byte_len = 0;
    rc = RegQueryValueExW(hkey, val_name_w.c_str(), nullptr, &type, nullptr, &byte_len);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || byte_len == 0) {
        RegCloseKey(hkey);
        return false;
    }

    std::vector<wchar_t> buf(byte_len / sizeof(wchar_t) + 2, L'\0');
    DWORD read_bytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    rc = RegQueryValueExW(
        hkey,
        val_name_w.c_str(),
        nullptr,
        &type,
        reinterpret_cast<BYTE*>(buf.data()),
        &read_bytes
    );
    RegCloseKey(hkey);
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    if (out_command) {
        *out_command = wide_to_utf8_local(buf.data());
    }
    return buf[0] != L'\0';
}

bool AutostartWin::delete_hkcu_test_key(const std::string& subkey_utf8) {
    // Safety guard: only allow deleting explicit test subkeys
    if (subkey_utf8.find("LotusKey_Test") == std::string::npos) {
        return false;
    }
    std::wstring subkey_w = utf8_to_wide_local(subkey_utf8);
    if (subkey_w.empty()) return false;
    return delete_hkcu_key_recursive(HKEY_CURRENT_USER, subkey_w);
}

bool AutostartWin::is_task_scheduled(const AutostartOptions& opts) const {
    if (!runner_) return false;
    std::string schtasks_exe = resolve_schtasks_exe();
    if (schtasks_exe.empty()) return false;
    std::string task_name = opts.task_name.empty() ? std::string(kDefaultTaskName) : opts.task_name;
    int exit_code = 1;
    bool ran = runner_->run(schtasks_exe, build_schtasks_query_args(task_name), exit_code);
    return ran && exit_code == 0;
}

bool AutostartWin::is_any_autostart_configured(const AutostartOptions& opts) const {
    if (is_registry_run_enabled(opts)) {
        return true;
    }
    return is_task_scheduled(opts);
}

AutostartResult AutostartWin::sync(
    bool autostart_enabled,
    bool run_as_admin,
    const AutostartOptions& opts
) const {
    AutostartResult res;
    std::string exe_path = opts.exe_path.empty() ? current_exe_path() : opts.exe_path;
    std::string task_name = opts.task_name.empty() ? std::string(kDefaultTaskName) : opts.task_name;
    std::string schtasks_exe = resolve_schtasks_exe();

    if (!autostart_enabled) {
        bool reg_removed = remove_registry_run(opts);
        int del_code = 0;
        bool del_ran = true;
        std::string del_args = build_schtasks_delete_args(task_name);
        if (runner_ && !schtasks_exe.empty()) {
            del_ran = runner_->run(schtasks_exe, del_args, del_code);
            if (opts.cleanup_legacy_task && task_name != kDefaultTaskName) {
                int legacy_code = 0;
                runner_->run(schtasks_exe, build_schtasks_delete_args(kDefaultTaskName), legacy_code);
            }
        }
        bool task_still_exists = false;
        if (runner_ == &default_runner_ && (!del_ran || del_code != 0)) {
            task_still_exists = is_task_scheduled(opts);
        } else if (runner_ != &default_runner_ && (!del_ran || (del_code != 0 && del_code != 1))) {
            task_still_exists = true;
        }
        res.command_executed = del_args;
        res.command_exit_code = del_code;
        res.registry_active = false;
        res.task_scheduler_active = task_still_exists;
        res.ok = reg_removed && !task_still_exists;
        if (!reg_removed) {
            res.error_message = "Failed to remove HKCU Run entry";
        } else if (task_still_exists) {
            res.error_message = "Failed to remove scheduled task (elevation may be required)";
        }
        return res;
    }

    if (exe_path.empty() || !is_safe_abs_exe_path(exe_path)) {
        res.error_message = "Executable path is empty or unsafe";
        return res;
    }

    if (run_as_admin) {
        // Admin mode: Task Scheduler Highest Privilege, remove HKCU Run to prevent duplicate launch
        remove_registry_run(opts);
        if (schtasks_exe.empty()) {
            res.error_message = "Failed to resolve System32 schtasks.exe";
            return res;
        }
        if (opts.cleanup_legacy_task && runner_ && task_name != kDefaultTaskName) {
            int legacy_code = 0;
            runner_->run(schtasks_exe, build_schtasks_delete_args(kDefaultTaskName), legacy_code);
        }

        std::string create_args = build_schtasks_create_args(exe_path, task_name, opts.minimized);
        int exit_code = -1;
        bool ran = false;

        if (runner_ == &default_runner_) {
            std::string xml_utf8 = build_task_xml(exe_path, true, opts.minimized);
            std::string xml_path = xml_utf8.empty() ? std::string{} : write_temp_task_xml_utf16le(xml_utf8);
            if (!xml_path.empty()) {
                std::string clean_task = sanitize_task_name(task_name);
                std::string xml_args = "/Create /TN \"" + clean_task + "\" /XML \"" + xml_path + "\" /F";
                ran = runner_->run(schtasks_exe, xml_args, exit_code);
                DeleteFileW(utf8_to_wide_local(xml_path).c_str());
                if (ran && exit_code == 0) {
                    create_args = xml_args;
                }
            }
        }
        if (!(ran && exit_code == 0)) {
            ran = (runner_ && !create_args.empty()) ? runner_->run(schtasks_exe, create_args, exit_code) : false;
        }

        res.command_executed = create_args;
        res.command_exit_code = exit_code;
        res.registry_active = false;
        res.task_scheduler_active = (ran && exit_code == 0);
        res.ok = res.task_scheduler_active;
        if (!res.ok) {
            res.error_message = "SCHTASKS /Create failed (may require administrator elevation)";
        }
        return res;
    }

    // Standard mode: write HKCU Run and remove any leftover elevated Task Scheduler task
    std::string run_cmd = build_run_command(exe_path, opts.minimized);
    bool reg_written = !run_cmd.empty() && write_registry_run(run_cmd, opts);

    int del_code = 0;
    std::string del_args = build_schtasks_delete_args(task_name);
    if (runner_ && !schtasks_exe.empty()) {
        runner_->run(schtasks_exe, del_args, del_code);
        if (opts.cleanup_legacy_task && task_name != kDefaultTaskName) {
            int legacy_code = 0;
            runner_->run(schtasks_exe, build_schtasks_delete_args(kDefaultTaskName), legacy_code);
        }
    }

    res.command_executed = run_cmd;
    res.command_exit_code = del_code;
    res.registry_active = reg_written;
    res.task_scheduler_active = false;
    res.ok = reg_written;
    if (!reg_written) {
        res.error_message = "Failed to write HKCU Run entry";
    }
    return res;
}

} // namespace lotus::win
