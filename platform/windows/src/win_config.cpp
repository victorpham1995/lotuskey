#include "win_config.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace lotus::win {

namespace {

std::wstring utf8_to_wide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), &wide[0], needed);
    return wide;
}

std::string wide_to_utf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string utf8(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), &utf8[0], needed, nullptr, nullptr);
    return utf8;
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

bool parse_bool_str(const std::string& val, bool fallback) {
    std::string low = WinConfigManager::to_lower_ascii(strip_quotes_copy(val));
    if (low == "true" || low == "1" || low == "yes" || low == "on") return true;
    if (low == "false" || low == "0" || low == "no" || low == "off") return false;
    return fallback;
}

bool file_exists_utf8(const std::string& path_utf8) {
    std::wstring wp = utf8_to_wide(path_utf8);
    if (wp.empty()) return false;
    DWORD attrs = GetFileAttributesW(wp.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

std::string read_text_file_utf8(const std::string& path_utf8, bool* out_ok = nullptr) {
    if (out_ok) *out_ok = false;
    FILE* fp = lotus_fopen_utf8(path_utf8.c_str(), "rb");
    if (!fp) return {};

    constexpr size_t kMaxConfigBytes = 1048576u; // 1 MiB cap
    std::string out;
    char buf[4096];
    bool truncated = false;
    while (out.size() < kMaxConfigBytes) {
        size_t want = std::min<size_t>(sizeof(buf), kMaxConfigBytes - out.size());
        size_t n = std::fread(buf, 1, want, fp);
        if (n > 0) out.append(buf, n);
        if (n < want) break;
        if (out.size() >= kMaxConfigBytes) {
            int extra = std::fgetc(fp);
            if (extra != EOF) truncated = true;
            break;
        }
    }
    std::fclose(fp);
    (void)truncated;

    // Strip UTF-8 BOM if an external editor saved one
    if (out.size() >= 3 &&
        static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB &&
        static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    if (out_ok) *out_ok = true;
    return out;
}

bool is_safe_directory_no_reparse(const std::wstring& dir_w) {
    if (dir_w.empty()) return false;
    HANDLE hdir = CreateFileW(
        dir_w.c_str(),
        FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr
    );
    if (hdir == INVALID_HANDLE_VALUE) {
        return false;
    }
    BY_HANDLE_FILE_INFORMATION bhfi{};
    const BOOL ok = GetFileInformationByHandle(hdir, &bhfi);
    CloseHandle(hdir);
    if (!ok) return false;
    return (bhfi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
           (bhfi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

std::string sanitize_conf_value(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == '\r' || ch == '\n' || ch == '"' || ch == '\0') continue;
        out.push_back(ch);
    }
    return out;
}

bool write_text_file_utf8(const std::string& path_utf8, const std::string& content) {
    std::wstring dst_w = utf8_to_wide(path_utf8);
    if (dst_w.empty()) return false;

    const size_t slash_pos = dst_w.find_last_of(L"\\/");
    if (slash_pos != std::wstring::npos && slash_pos > 0) {
        std::wstring parent_w = dst_w.substr(0, slash_pos);
        if (parent_w.size() == 2 && parent_w[1] == L':') {
            parent_w.push_back(L'\\');
        }
        if (!is_safe_directory_no_reparse(parent_w)) {
            return false;
        }
    }

    DWORD dst_attrs = GetFileAttributesW(dst_w.c_str());
    if (dst_attrs != INVALID_FILE_ATTRIBUTES &&
        (dst_attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
        return false;
    }

    static std::atomic<uint32_t> s_tmp_seq{ 0 };
    HANDLE hfile = INVALID_HANDLE_VALUE;
    std::wstring tmp_w;
    for (int attempt = 0; attempt < 8; ++attempt) {
        uint32_t seq = s_tmp_seq.fetch_add(1, std::memory_order_relaxed);
        wchar_t suffix[64]{};
        std::swprintf(
            suffix,
            sizeof(suffix) / sizeof(suffix[0]),
            L".tmp.%lu.%llu.%u",
            static_cast<unsigned long>(GetCurrentProcessId()),
            static_cast<unsigned long long>(GetTickCount64()),
            static_cast<unsigned int>(seq)
        );
        tmp_w = dst_w + suffix;
        hfile = CreateFileW(
            tmp_w.c_str(),
            GENERIC_WRITE,
            0,
            nullptr,
            CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr
        );
        if (hfile != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() != ERROR_FILE_EXISTS) {
            return false;
        }
    }
    if (hfile == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool ok = true;
    const char* ptr = content.data();
    size_t remaining = content.size();
    while (remaining > 0) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(remaining, 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(hfile, ptr, chunk, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        ptr += written;
        remaining -= written;
    }
    if (ok && !FlushFileBuffers(hfile)) {
        ok = false;
    }
    CloseHandle(hfile);

    if (!ok) {
        DeleteFileW(tmp_w.c_str());
        return false;
    }

    if (!MoveFileExW(tmp_w.c_str(), dst_w.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp_w.c_str());
        return false;
    }
    return true;
}

std::vector<std::string> split_delim(const std::string& s, char delim) {
    std::vector<std::string> items;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, delim)) {
        std::string trimmed = trim_copy(item);
        if (!trimmed.empty()) {
            items.push_back(trimmed);
        }
    }
    return items;
}

std::string basename_lower_exe(const std::string& name) {
    std::string clean = trim_copy(name);
    size_t slash = clean.find_last_of("\\/");
    if (slash != std::string::npos) {
        clean = clean.substr(slash + 1);
    }
    return WinConfigManager::to_lower_ascii(clean);
}

std::string normalize_flag_variant_value(const std::string& raw) {
    std::string fv = WinConfigManager::to_lower_ascii(raw);
    if (fv == "uk") return "uk";
    if (fv == "e" || fv == "mono-e" || fv == "mono_e" || fv == "neutral-e" || fv == "flag-e") {
        return "e";
    }
    return "us";
}

bool apply_icon_style_token(const std::string& raw, WinConfig& cfg, bool fallback_to_flag) {
    std::string s = WinConfigManager::to_lower_ascii(raw);
    if (s == "flag" || s == "vn-flag" || s == "vn_flag" || s == "keycap-vn") {
        cfg.icon_style = "flag";
        return true;
    }
    if (s == "flag-us" || s == "flag_us") {
        cfg.icon_style = "flag";
        cfg.flag_variant = "us";
        return true;
    }
    if (s == "flag-uk" || s == "flag_uk") {
        cfg.icon_style = "flag";
        cfg.flag_variant = "uk";
        return true;
    }
    if (s == "flag-e" || s == "flag_e" || s == "flag-mono-e" || s == "mono-e") {
        cfg.icon_style = "flag";
        cfg.flag_variant = "e";
        return true;
    }
    if (s == "monogram" || s == "monogram-lk" || s == "monogram_lk" || s == "lk") {
        cfg.icon_style = "monogram";
        return true;
    }
    if (s == "symbolic" || s == "minimal" || s == "hollow") {
        cfg.icon_style = "symbolic";
        return true;
    }
    if (s == "badge" || s == "lotus" || s == "shield") {
        cfg.icon_style = s;
        return true;
    }
    if (fallback_to_flag) {
        cfg.icon_style = "flag";
    }
    return false;
}

void seed_default_macros(LotusMacroTable& tbl) {
    static const struct {
        const char* key;
        const char* val;
    } kDefaults[] = {
        { "vn", "Vi\xe1\xbb\x87" "t Nam" },
        { "hcm", "TP. H\xe1\xbb\x93 Ch\xc3\xad Minh" },
        { "hn", "H\xc3\xa0 N\xe1\xbb\x99" "i" },
        { "ko", "kh\xc3\xb4" "ng" },
        { "dc", "\xc4\x91\xc6\xb0\xe1\xbb\xa3" "c" },
        { "ng", "ng\xc6\xb0\xe1\xbb\x9d" "i" }
    };
    tbl.count = 0;
    for (const auto& item : kDefaults) {
        if (tbl.count >= LOTUS_MAX_MACROS) break;
        std::snprintf(tbl.entries[tbl.count].key, LOTUS_MACRO_KEY_MAX, "%s", item.key);
        std::snprintf(tbl.entries[tbl.count].val, LOTUS_MACRO_VAL_MAX, "%s", item.val);
        tbl.count++;
    }
}

} // namespace

std::string WinConfigManager::to_lower_ascii(const std::string& value) {
    std::string out = value;
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

std::string WinConfigManager::join_path(const std::string& base, const std::string& child) {
    if (base.empty()) return child;
    if (child.empty()) return base;
    char last = base.back();
    if (last == '\\' || last == '/') {
        return base + child;
    }
    return base + "\\" + child;
}

std::string WinConfigManager::default_config_dir() {
    PWSTR roaming = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming)) && roaming) {
        std::string base = wide_to_utf8(roaming);
        CoTaskMemFree(roaming);
        if (!base.empty()) {
            return join_path(base, "LotusKey");
        }
    }

    const wchar_t* appdata = _wgetenv(L"APPDATA");
    if (appdata && appdata[0] != L'\0') {
        std::string base = wide_to_utf8(appdata);
        if (!base.empty()) {
            return join_path(base, "LotusKey");
        }
    }

    const wchar_t* userprofile = _wgetenv(L"USERPROFILE");
    if (userprofile && userprofile[0] != L'\0') {
        std::string base = wide_to_utf8(userprofile);
        if (!base.empty()) {
            return join_path(join_path(base, "AppData\\Roaming"), "LotusKey");
        }
    }

    PWSTR local_app = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &local_app)) && local_app) {
        std::string base = wide_to_utf8(local_app);
        CoTaskMemFree(local_app);
        if (!base.empty()) {
            return join_path(base, "LotusKey");
        }
    }

    return {};
}

bool WinConfigManager::ensure_directory_recursive(const std::string& dir_utf8) {
    if (dir_utf8.empty()) return false;
    std::wstring path = utf8_to_wide(dir_utf8);
    if (path.empty()) return false;

    for (wchar_t& ch : path) {
        if (ch == L'/') ch = L'\\';
    }
    while (path.size() > 3 && path.back() == L'\\') {
        path.pop_back();
    }

    DWORD existing = GetFileAttributesW(path.c_str());
    if (existing != INVALID_FILE_ATTRIBUTES) {
        return is_safe_directory_no_reparse(path);
    }

    size_t start = 0;
    if (path.size() >= 2 && path[1] == L':') {
        start = 3; // Skip "C:\"
    } else if (path.rfind(L"\\\\", 0) == 0) {
        start = 2;
    }

    for (size_t i = start; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == L'\\') {
            std::wstring sub = path.substr(0, i);
            if (!sub.empty()) {
                if (!CreateDirectoryW(sub.c_str(), nullptr)) {
                    DWORD err = GetLastError();
                    if (err != ERROR_ALREADY_EXISTS) {
                        DWORD attrs = GetFileAttributesW(sub.c_str());
                        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                            return false;
                        }
                    }
                }
            }
        }
    }

    return is_safe_directory_no_reparse(path);
}

ToggleShortcut WinConfigManager::parse_toggle_shortcut(const std::string& value) {
    std::string low = to_lower_ascii(strip_quotes_copy(value));
    if (low == "control+shift" || low == "ctrl+shift" || low == "ctrl_shift") {
        return ToggleShortcut::CtrlShift;
    }
    if (low == "alt+z" || low == "alt_z") {
        return ToggleShortcut::AltZ;
    }
    if (low == "shift+space" || low == "shift_space") {
        return ToggleShortcut::ShiftSpace;
    }
    if (low == "none" || low == "off" || low == "disabled") {
        return ToggleShortcut::None;
    }
    return ToggleShortcut::Both;
}

std::string WinConfigManager::format_toggle_shortcut(ToggleShortcut shortcut) {
    switch (shortcut) {
        case ToggleShortcut::CtrlShift: return "Control+Shift";
        case ToggleShortcut::AltZ: return "Alt+Z";
        case ToggleShortcut::ShiftSpace: return "Shift+Space";
        case ToggleShortcut::None: return "None";
        case ToggleShortcut::Both:
        default:
            return "Both";
    }
}

WinConfig WinConfigManager::default_config() {
    WinConfig cfg;
    lotus_theme_config_defaults(&cfg.theme);
    cfg.excluded_apps = { "alacritty.exe", "wezterm-gui.exe", "kitty.exe" };
    return cfg;
}

void WinConfigManager::normalize(WinConfig& cfg) {
    if (cfg.ui_lang != "en" && cfg.ui_lang != "vi") {
        cfg.ui_lang = "vi";
    }
    if (cfg.input_method < LOTUS_IM_TELEX || cfg.input_method > LOTUS_IM_TELEX_VNI) {
        cfg.input_method = LOTUS_IM_TELEX;
    }
    cfg.charset = lotus_normalize_charset_id(cfg.charset);

    if (cfg.restore_key_mode < LOTUS_RESTORE_KEY_ESC || cfg.restore_key_mode > LOTUS_RESTORE_KEY_NONE) {
        cfg.restore_key_mode = LOTUS_RESTORE_KEY_ESC;
    }
    cfg.macro_trigger_mode = (cfg.macro_trigger_mode == LOTUS_MACRO_TRIGGER_HOTKEY)
        ? LOTUS_MACRO_TRIGGER_HOTKEY
        : LOTUS_MACRO_TRIGGER_AUTO;
    {
        LotusMacroHotkey parsed{};
        if (lotus_macro_hotkey_parse(cfg.macro_trigger_key.c_str(), &parsed)) {
            cfg.macro_trigger_hotkey = parsed;
            cfg.macro_trigger_key = parsed.canonical;
        } else {
            lotus_macro_hotkey_parse("Tab", &cfg.macro_trigger_hotkey);
            cfg.macro_trigger_key = "Tab";
        }
    }
    if (to_lower_ascii(cfg.mode_menu_key) == "none") {
        cfg.mode_menu_key = "None";
    } else {
        cfg.mode_menu_key = "grave";
    }

    apply_icon_style_token(cfg.icon_style, cfg, /*fallback_to_flag=*/true);
    cfg.flag_variant = normalize_flag_variant_value(cfg.flag_variant);

    for (std::string& app : cfg.excluded_apps) {
        app = basename_lower_exe(app);
    }
    cfg.excluded_apps.erase(
        std::remove_if(cfg.excluded_apps.begin(), cfg.excluded_apps.end(),
                       [](const std::string& s) { return s.empty(); }),
        cfg.excluded_apps.end());
    std::sort(cfg.excluded_apps.begin(), cfg.excluded_apps.end());
    cfg.excluded_apps.erase(
        std::unique(cfg.excluded_apps.begin(), cfg.excluded_apps.end()),
        cfg.excluded_apps.end());

    for (auto& kv : cfg.special_cases) {
        if (kv.second.enabled_override < -1) kv.second.enabled_override = -1;
        if (kv.second.enabled_override > 1) kv.second.enabled_override = 1;
        if (kv.second.input_method_override < -1 || kv.second.input_method_override > LOTUS_IM_TELEX_VNI) {
            kv.second.input_method_override = -1;
        }
    }
}

bool WinConfigManager::apply_kv(const std::string& raw_key, const std::string& raw_val, WinConfig& cfg) {
    std::string key = to_lower_ascii(trim_copy(raw_key));
    std::string val = strip_quotes_copy(raw_val);
    std::string val_low = to_lower_ascii(val);

    // Delegate theme keys to shared core/lotus_theme.c parser
    std::string reconstructed = raw_key + "=" + val;
    if (lotus_theme_config_parse_env_line(reconstructed.c_str(), &cfg.theme)) {
        return true;
    }
    if (key == "theme_mode") {
        std::string theme_line = "THEME=" + val;
        return lotus_theme_config_parse_env_line(theme_line.c_str(), &cfg.theme);
    }

    if (key == "enabled") {
        cfg.enabled = parse_bool_str(val, cfg.enabled);
        return true;
    }
    if (key == "ui_lang" || key == "lang") {
        cfg.ui_lang = (val_low.rfind("en", 0) == 0) ? "en" : "vi";
        return true;
    }
    if (key == "input_method") {
        if (val == "0") cfg.input_method = LOTUS_IM_TELEX;
        else if (val == "1") cfg.input_method = LOTUS_IM_VNI;
        else if (val == "2") cfg.input_method = LOTUS_IM_TELEX_VNI;
        else cfg.input_method = lotus_parse_input_method_mode(val.c_str());
        return true;
    }
    if (key == "charset") {
        char* endp = nullptr;
        long cs = std::strtol(val.c_str(), &endp, 10);
        if (endp != val.c_str() && *endp == '\0') {
            cfg.charset = lotus_normalize_charset_id(static_cast<int>(cs));
        } else if (val_low == "combining" || val_low == "nfd") {
            cfg.charset = LOTUS_CHARSET_COMBINING_CFG;
        } else if (val_low == "tcvn3" || val_low == "abc") {
            cfg.charset = LOTUS_CHARSET_TCVN3_CFG;
        } else if (val_low == "vni" || val_low == "vni_win") {
            cfg.charset = LOTUS_CHARSET_VNI_WIN_CFG;
        } else if (val_low == "ascii") {
            cfg.charset = LOTUS_CHARSET_ASCII_STRIP;
        } else {
            cfg.charset = LOTUS_CHARSET_UNICODE;
        }
        return true;
    }
    if (key == "grammar_profile") {
        cfg.free_tone_marking = (val_low.find("classic") == std::string::npos);
        return true;
    }
    if (key == "free_tone_marking" || key == "telex_free_tone") {
        cfg.free_tone_marking = parse_bool_str(val, cfg.free_tone_marking);
        return true;
    }
    if (key == "modern_orthography" || key == "modern_tone_style") {
        cfg.modern_orthography = parse_bool_str(val, cfg.modern_orthography);
        return true;
    }
    if (key == "smart_bilingual" || key == "auto_correct" ||
        key == "restore_invalid_word" || key == "spell_check") {
        cfg.smart_bilingual = parse_bool_str(val, cfg.smart_bilingual);
        return true;
    }
    if (key == "w2u") {
        cfg.w2u = parse_bool_str(val, cfg.w2u);
        return true;
    }
    if (key == "bracket_transform") {
        cfg.bracket_transform = parse_bool_str(val, cfg.bracket_transform);
        return true;
    }
    if (key == "quick_telex") {
        cfg.quick_telex = parse_bool_str(val, cfg.quick_telex);
        return true;
    }
    if (key == "macro_enabled") {
        cfg.macro_enabled = parse_bool_str(val, cfg.macro_enabled);
        return true;
    }
    if (key == "macro_trigger_mode") {
        cfg.macro_trigger_mode = lotus_parse_macro_trigger_mode(val.c_str());
        return true;
    }
    if (key == "macro_trigger_key") {
        LotusMacroHotkey parsed{};
        if (lotus_macro_hotkey_parse(val.c_str(), &parsed)) {
            cfg.macro_trigger_hotkey = parsed;
            cfg.macro_trigger_key = parsed.canonical;
        }
        return true;
    }
    if (key == "macro_in_off_mode") {
        cfg.macro_in_off_mode = parse_bool_str(val, cfg.macro_in_off_mode);
        return true;
    }
    if (key == "auto_capitalize_macro") {
        cfg.auto_capitalize_macro = parse_bool_str(val, cfg.auto_capitalize_macro);
        return true;
    }
    if (key == "per_app_remember") {
        cfg.per_app_remember = parse_bool_str(val, cfg.per_app_remember);
        return true;
    }
    if (key == "auto_disable_url_bar") {
        cfg.auto_disable_url_bar = parse_bool_str(val, cfg.auto_disable_url_bar);
        return true;
    }
    if (key == "compact_mode") {
        cfg.compact_mode = parse_bool_str(val, cfg.compact_mode);
        return true;
    }
    if (key == "autostart") {
        cfg.autostart = parse_bool_str(val, cfg.autostart);
        return true;
    }
    if (key == "toggle_key" || key == "shortcut") {
        cfg.toggle_shortcut = parse_toggle_shortcut(val);
        return true;
    }
    if (key == "mode_menu_key") {
        cfg.mode_menu_key = (val_low == "none") ? "None" : "grave";
        return true;
    }
    if (key == "restore_key") {
        cfg.restore_key_mode = lotus_parse_restore_key_mode(val.c_str());
        return true;
    }
    if (key == "icon_style") {
        apply_icon_style_token(val, cfg, /*fallback_to_flag=*/false);
        return true;
    }
    if (key == "flag_variant") {
        cfg.flag_variant = normalize_flag_variant_value(val);
        return true;
    }
    if (key == "use_ime") {
        cfg.use_ime = parse_bool_str(val, cfg.use_ime);
        return true;
    }
    if (key == "ime_browser") {
        cfg.ime_browser = parse_bool_str(val, cfg.ime_browser);
        return true;
    }
    if (key == "ime_uwp") {
        cfg.ime_uwp = parse_bool_str(val, cfg.ime_uwp);
        return true;
    }
    if (key == "sound_enabled") {
        cfg.sound_enabled = parse_bool_str(val, cfg.sound_enabled);
        return true;
    }
    if (key == "run_as_admin") {
        cfg.run_as_admin = parse_bool_str(val, cfg.run_as_admin);
        return true;
    }
    if (key == "suppress_ime_conflict_prompt") {
        cfg.suppress_ime_conflict_prompt = parse_bool_str(val, cfg.suppress_ime_conflict_prompt);
        return true;
    }
    if (key == "excluded_apps") {
        cfg.excluded_apps.clear();
        for (const std::string& item : split_delim(val, ',')) {
            std::string exe = basename_lower_exe(item);
            if (!exe.empty()) {
                cfg.excluded_apps.push_back(exe);
            }
        }
        return true;
    }
    if (key == "special_cases") {
        // Format: "chrome.exe:enabled=-1,browser_fix=1,force_direct=0;code.exe:enabled=0,browser_fix=0,force_direct=0"
        cfg.special_cases.clear();
        for (const std::string& entry : split_delim(val, ';')) {
            size_t colon = entry.find(':');
            if (colon == std::string::npos) continue;
            std::string exe = basename_lower_exe(entry.substr(0, colon));
            if (exe.empty()) continue;
            AppSpecialCase sc;
            for (const std::string& kv : split_delim(entry.substr(colon + 1), ',')) {
                size_t eq = kv.find('=');
                if (eq == std::string::npos) continue;
                std::string sk = to_lower_ascii(trim_copy(kv.substr(0, eq)));
                std::string sv = trim_copy(kv.substr(eq + 1));
                if (sk == "enabled") {
                    std::string svl = to_lower_ascii(sv);
                    if (svl == "1" || svl == "true" || svl == "yes" || svl == "vi") {
                        sc.enabled_override = 1;
                    } else if (svl == "0" || svl == "false" || svl == "no" || svl == "en") {
                        sc.enabled_override = 0;
                    } else {
                        sc.enabled_override = -1;
                    }
                } else if (sk == "browser_fix") {
                    sc.browser_fix = parse_bool_str(sv, false);
                } else if (sk == "force_direct") {
                    sc.force_direct = parse_bool_str(sv, false);
                } else if (sk == "im") {
                    std::string svl = to_lower_ascii(sv);
                    if (svl == "vni" || svl == "1") {
                        sc.input_method_override = LOTUS_IM_VNI;
                    } else if (svl == "telex_vni" || svl == "telex+vni" || svl == "hybrid" || svl == "2") {
                        sc.input_method_override = LOTUS_IM_TELEX_VNI;
                    } else if (svl == "telex" || svl == "0") {
                        sc.input_method_override = LOTUS_IM_TELEX;
                    } else {
                        sc.input_method_override = -1;
                    }
                }
            }
            cfg.special_cases[exe] = sc;
        }
        return true;
    }
    if (key == "per_app_states") {
        // Format: "notepad.exe=1;code.exe=0"
        cfg.per_app_states.clear();
        for (const std::string& entry : split_delim(val, ';')) {
            size_t eq = entry.find('=');
            if (eq == std::string::npos) continue;
            std::string exe = basename_lower_exe(entry.substr(0, eq));
            if (!exe.empty()) {
                cfg.per_app_states[exe] = parse_bool_str(entry.substr(eq + 1), true);
            }
        }
        return true;
    }
    return false;
}

bool WinConfigManager::load_macros_from_dir(const std::string& dir_utf8, LotusMacroTable& out_macros) {
    out_macros.count = 0;
    std::string target_dir = dir_utf8.empty() ? default_config_dir() : dir_utf8;
    ensure_directory_recursive(target_dir);

    std::string macros_conf = join_path(target_dir, "macros.conf");
    std::string alt_conf = join_path(target_dir, "lotus_macros.conf");
    if (file_exists_utf8(macros_conf)) {
        lotus_rules_macro_load(&out_macros, macros_conf.c_str());
        return true;
    }
    if (file_exists_utf8(alt_conf)) {
        lotus_rules_macro_load(&out_macros, alt_conf.c_str());
        return true;
    }

    seed_default_macros(out_macros);
    return save_macros_to_dir(target_dir, out_macros);
}

bool WinConfigManager::save_macros_to_dir(const std::string& dir_utf8, const LotusMacroTable& macros) {
    std::string target_dir = dir_utf8.empty() ? default_config_dir() : dir_utf8;
    if (!ensure_directory_recursive(target_dir)) {
        return false;
    }
    std::string macros_conf = join_path(target_dir, "macros.conf");
    std::ostringstream oss;
    oss << "# LotusKey Macros (key=value)\n";
    auto sanitize_macro = [](const char* s, bool strip_eq) {
        std::string out;
        if (!s) return out;
        for (size_t i = 0; s[i] != '\0'; ++i) {
            char ch = s[i];
            if (ch == '\r' || ch == '\n') continue;
            if (strip_eq && ch == '=') continue;
            out.push_back(ch);
        }
        return out;
    };
    for (size_t i = 0; i < macros.count && i < LOTUS_MAX_MACROS; ++i) {
        if (macros.entries[i].key[0] != '\0' && macros.entries[i].val[0] != '\0') {
            std::string k = sanitize_macro(macros.entries[i].key, true);
            std::string v = sanitize_macro(macros.entries[i].val, false);
            if (!k.empty() && !v.empty()) {
                oss << k << "=" << v << "\n";
            }
        }
    }
    return write_text_file_utf8(macros_conf, oss.str());
}

bool WinConfigManager::load_from_dir(const std::string& dir_utf8, WinConfig& out_cfg, LotusMacroTable* out_macros) {
    std::string target_dir = dir_utf8.empty() ? default_config_dir() : dir_utf8;
    ensure_directory_recursive(target_dir);

    out_cfg = default_config();

    std::string conf_path = join_path(target_dir, "lotuskey.conf");
    std::string env_fallback = join_path(target_dir, "config.env");
    std::string load_path;
    if (file_exists_utf8(conf_path)) {
        load_path = conf_path;
    } else if (file_exists_utf8(env_fallback)) {
        load_path = env_fallback;
    }

    if (!load_path.empty()) {
        bool read_ok = false;
        std::string text = read_text_file_utf8(load_path, &read_ok);
        if (!read_ok) {
            return false;
        }
        std::istringstream iss(text);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            std::string trimmed = trim_copy(line);
            if (trimmed.empty() || trimmed[0] == '#') continue;
            size_t eq = trimmed.find('=');
            if (eq == std::string::npos || eq == 0) continue;
            std::string k = trimmed.substr(0, eq);
            std::string v = trimmed.substr(eq + 1);
            apply_kv(k, v, out_cfg);
        }
    } else {
        save_to_dir(target_dir, out_cfg);
    }

    normalize(out_cfg);

    if (out_macros) {
        load_macros_from_dir(target_dir, *out_macros);
    }
    return true;
}

bool WinConfigManager::save_to_dir(const std::string& dir_utf8, const WinConfig& cfg_in) {
    std::string target_dir = dir_utf8.empty() ? default_config_dir() : dir_utf8;
    if (!ensure_directory_recursive(target_dir)) {
        return false;
    }

    WinConfig cfg = cfg_in;
    normalize(cfg);

    char hex_buf[16] = "#D81B60";
    lotus_theme_format_hex(cfg.theme.accent_custom_rgb, hex_buf, sizeof(hex_buf));

    const char* theme_str = "auto";
    if (cfg.theme.theme == LOTUS_THEME_DARK) theme_str = "dark";
    else if (cfg.theme.theme == LOTUS_THEME_LIGHT) theme_str = "light";

    const char* accent_str = "system";
    if (cfg.theme.accent_source == LOTUS_ACCENT_LOTUS) accent_str = "lotus";
    else if (cfg.theme.accent_source == LOTUS_ACCENT_CUSTOM) accent_str = "custom";

    const char* surface_str = (cfg.theme.surface_style == LOTUS_SURFACE_SOLID) ? "solid" : "adaptive";

    std::ostringstream excluded_ss;
    for (size_t i = 0; i < cfg.excluded_apps.size(); ++i) {
        if (i > 0) excluded_ss << ",";
        excluded_ss << cfg.excluded_apps[i];
    }

    std::ostringstream special_ss;
    bool first_sc = true;
    for (const auto& kv : cfg.special_cases) {
        if (!first_sc) special_ss << ";";
        first_sc = false;
        special_ss << kv.first << ":enabled=" << kv.second.enabled_override
                   << ",browser_fix=" << (kv.second.browser_fix ? "1" : "0")
                   << ",force_direct=" << (kv.second.force_direct ? "1" : "0");
        if (kv.second.input_method_override >= 0) {
            special_ss << ",im=" << lotus_input_method_config_value(kv.second.input_method_override);
        }
    }

    std::ostringstream per_app_ss;
    bool first_pa = true;
    for (const auto& kv : cfg.per_app_states) {
        if (!first_pa) per_app_ss << ";";
        first_pa = false;
        per_app_ss << kv.first << "=" << (kv.second ? "1" : "0");
    }

    std::ostringstream oss;
    oss << "# LotusKey Windows Configuration\n";
    oss << "ENABLED=\"" << (cfg.enabled ? "true" : "false") << "\"\n";
    oss << "UI_LANG=\"" << sanitize_conf_value(cfg.ui_lang) << "\"\n";
    oss << "INPUT_METHOD=\"" << lotus_input_method_config_value(cfg.input_method) << "\"\n";
    oss << "CHARSET=\"" << cfg.charset << "\"\n";
    oss << "GRAMMAR_PROFILE=\"" << (cfg.free_tone_marking ? "sen_flex" : "classic") << "\"\n";
    oss << "FREE_TONE_MARKING=\"" << (cfg.free_tone_marking ? "true" : "false") << "\"\n";
    oss << "MODERN_ORTHOGRAPHY=\"" << (cfg.modern_orthography ? "true" : "false") << "\"\n";
    oss << "SMART_BILINGUAL=\"" << (cfg.smart_bilingual ? "true" : "false") << "\"\n";
    oss << "W2U=\"" << (cfg.w2u ? "true" : "false") << "\"\n";
    oss << "BRACKET_TRANSFORM=\"" << (cfg.bracket_transform ? "true" : "false") << "\"\n";
    oss << "QUICK_TELEX=\"" << (cfg.quick_telex ? "true" : "false") << "\"\n";
    oss << "MACRO_ENABLED=\"" << (cfg.macro_enabled ? "true" : "false") << "\"\n";
    oss << "MACRO_TRIGGER_MODE=\"" << lotus_macro_trigger_mode_name(cfg.macro_trigger_mode) << "\"\n";
    oss << "MACRO_TRIGGER_KEY=\"" << sanitize_conf_value(cfg.macro_trigger_key) << "\"\n";
    oss << "MACRO_IN_OFF_MODE=\"" << (cfg.macro_in_off_mode ? "true" : "false") << "\"\n";
    oss << "AUTO_CAPITALIZE_MACRO=\"" << (cfg.auto_capitalize_macro ? "true" : "false") << "\"\n";
    oss << "PER_APP_REMEMBER=\"" << (cfg.per_app_remember ? "true" : "false") << "\"\n";
    oss << "AUTO_DISABLE_URL_BAR=\"" << (cfg.auto_disable_url_bar ? "true" : "false") << "\"\n";
    oss << "COMPACT_MODE=\"" << (cfg.compact_mode ? "true" : "false") << "\"\n";
    oss << "AUTOSTART=\"" << (cfg.autostart ? "true" : "false") << "\"\n";
    oss << "TOGGLE_KEY=\"" << format_toggle_shortcut(cfg.toggle_shortcut) << "\"\n";
    oss << "MODE_MENU_KEY=\"" << sanitize_conf_value(cfg.mode_menu_key) << "\"\n";
    oss << "RESTORE_KEY=\"" << lotus_restore_key_name(cfg.restore_key_mode) << "\"\n";
    oss << "ICON_STYLE=\"" << sanitize_conf_value(cfg.icon_style) << "\"\n";
    oss << "FLAG_VARIANT=\"" << sanitize_conf_value(cfg.flag_variant) << "\"\n";
    oss << "THEME=\"" << theme_str << "\"\n";
    oss << "ACCENT_SOURCE=\"" << accent_str << "\"\n";
    oss << "ACCENT_CUSTOM_HEX=\"" << hex_buf << "\"\n";
    oss << "SURFACE_STYLE=\"" << surface_str << "\"\n";
    oss << "TINT_BADGE_ICON=\"" << (cfg.theme.tint_badge_icon ? "true" : "false") << "\"\n";
    oss << "USE_IME=\"" << (cfg.use_ime ? "true" : "false") << "\"\n";
    oss << "IME_BROWSER=\"" << (cfg.ime_browser ? "true" : "false") << "\"\n";
    oss << "IME_UWP=\"" << (cfg.ime_uwp ? "true" : "false") << "\"\n";
    oss << "SOUND_ENABLED=\"" << (cfg.sound_enabled ? "true" : "false") << "\"\n";
    oss << "RUN_AS_ADMIN=\"" << (cfg.run_as_admin ? "true" : "false") << "\"\n";
    oss << "SUPPRESS_IME_CONFLICT_PROMPT=\"" << (cfg.suppress_ime_conflict_prompt ? "true" : "false") << "\"\n";
    oss << "EXCLUDED_APPS=\"" << sanitize_conf_value(excluded_ss.str()) << "\"\n";
    oss << "SPECIAL_CASES=\"" << sanitize_conf_value(special_ss.str()) << "\"\n";
    oss << "PER_APP_STATES=\"" << sanitize_conf_value(per_app_ss.str()) << "\"\n";

    std::string conf_path = join_path(target_dir, "lotuskey.conf");
    return write_text_file_utf8(conf_path, oss.str());
}

} // namespace lotus::win
