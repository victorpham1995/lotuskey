#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "hook_engine.h"
#include "input_sender.h"
#include "tsf_guids.h"
#include "tsf_ipc.h"
#include "tsf_manager.h"
#include "win_config.h"

namespace {

using namespace lotus::win;
using namespace lotus::tsf;

int g_pass = 0;
int g_fail = 0;

void expect_true(const char* name, bool cond) {
    if (cond) {
        std::printf("  [PASS] %s\n", name);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s (expected true)\n", name);
        ++g_fail;
    }
}

void expect_eq_size(const char* name, size_t expected, size_t actual) {
    if (expected == actual) {
        std::printf("  [PASS] %s (%zu)\n", name, actual);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: expected=%zu actual=%zu\n", name, expected, actual);
        ++g_fail;
    }
}

void expect_eq_wstr(const char* name, const std::wstring& expected, const wchar_t* actual_ptr, uint32_t actual_len) {
    std::wstring actual = (actual_ptr && actual_len > 0) ? std::wstring(actual_ptr, actual_len) : std::wstring{};
    if (expected == actual) {
        std::printf("  [PASS] %s (len=%u)\n", name, actual_len);
        ++g_pass;
    } else {
        std::printf("  [FAIL] %s: len expected=%zu actual=%u\n", name, expected.size(), actual_len);
        ++g_fail;
    }
}

std::wstring adjacent_tsf_dll_path() {
    wchar_t exe_path[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L"";
    std::wstring full(exe_path, len);
    size_t slash = full.find_last_of(L"\\/");
    std::wstring dir = (slash != std::wstring::npos) ? full.substr(0, slash) : L".";
    const wchar_t* dll_name = (sizeof(void*) == 8) ? L"\\lotuskey_tsf64.dll" : L"\\lotuskey_tsf32.dll";
    return dir + dll_name;
}

std::wstring make_unique_test_suffix() {
    wchar_t buf[64]{};
    std::swprintf(
        buf,
        sizeof(buf) / sizeof(buf[0]),
        L"_test_%lu_%llu",
        static_cast<unsigned long>(GetCurrentProcessId()),
        static_cast<unsigned long long>(GetTickCount64())
    );
    return std::wstring(buf);
}

using FnDllCanUnloadNow = HRESULT(STDAPICALLTYPE*)(void);
using FnDllGetClassObject = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, LPVOID*);
using FnDllRegisterServer = HRESULT(STDAPICALLTYPE*)(void);
using FnDllUnregisterServer = HRESULT(STDAPICALLTYPE*)(void);

void test_com_dll_exports_and_lifecycle() {
    std::printf("[Suite] COM TSF DLL Exports & Refcounting\n");
    std::wstring dll_path = adjacent_tsf_dll_path();
    HMODULE mod = LoadLibraryW(dll_path.c_str());
    expect_true("LoadLibraryW(lotuskey_tsf64/32.dll) succeeds", mod != nullptr);
    if (!mod) return;

    auto p_can_unload = reinterpret_cast<FnDllCanUnloadNow>(
        reinterpret_cast<void*>(GetProcAddress(mod, "DllCanUnloadNow"))
    );
    auto p_get_class_obj = reinterpret_cast<FnDllGetClassObject>(
        reinterpret_cast<void*>(GetProcAddress(mod, "DllGetClassObject"))
    );
    auto p_reg = reinterpret_cast<FnDllRegisterServer>(
        reinterpret_cast<void*>(GetProcAddress(mod, "DllRegisterServer"))
    );
    auto p_unreg = reinterpret_cast<FnDllUnregisterServer>(
        reinterpret_cast<void*>(GetProcAddress(mod, "DllUnregisterServer"))
    );

    expect_true("Export DllCanUnloadNow resolved", p_can_unload != nullptr);
    expect_true("Export DllGetClassObject resolved", p_get_class_obj != nullptr);
    expect_true("Export DllRegisterServer resolved", p_reg != nullptr);
    expect_true("Export DllUnregisterServer resolved", p_unreg != nullptr);
    if (!p_can_unload || !p_get_class_obj) {
        FreeLibrary(mod);
        return;
    }

    expect_true("Initial DllCanUnloadNow() == S_OK", p_can_unload() == S_OK);

    IClassFactory* bad_factory = nullptr;
    HRESULT hr_bad = p_get_class_obj(
        CLSID_TF_CategoryMgr,
        IID_IClassFactory,
        reinterpret_cast<void**>(&bad_factory)
    );
    expect_true("Unknown CLSID returns CLASS_E_CLASSNOTAVAILABLE", hr_bad == CLASS_E_CLASSNOTAVAILABLE && bad_factory == nullptr);

    IClassFactory* factory = nullptr;
    HRESULT hr_cf = p_get_class_obj(
        CLSID_LotusKeyTsfTip,
        IID_IClassFactory,
        reinterpret_cast<void**>(&factory)
    );
    expect_true("DllGetClassObject(CLSID_LotusKeyTsfTip, IID_IClassFactory) == S_OK", SUCCEEDED(hr_cf) && factory != nullptr);
    if (!factory) {
        FreeLibrary(mod);
        return;
    }

    expect_true("DllCanUnloadNow() == S_FALSE while factory alive", p_can_unload() == S_FALSE);

    ITfTextInputProcessorEx* tip_ex = nullptr;
    HRESULT hr_agg = factory->CreateInstance(
        reinterpret_cast<IUnknown*>(factory),
        IID_ITfTextInputProcessorEx,
        reinterpret_cast<void**>(&tip_ex)
    );
    expect_true("CreateInstance with pUnkOuter rejects aggregation", hr_agg == CLASS_E_NOAGGREGATION && tip_ex == nullptr);

    HRESULT hr_tip = factory->CreateInstance(
        nullptr,
        IID_ITfTextInputProcessorEx,
        reinterpret_cast<void**>(&tip_ex)
    );
    expect_true("CreateInstance -> IID_ITfTextInputProcessorEx succeeds", SUCCEEDED(hr_tip) && tip_ex != nullptr);

    if (tip_ex) {
        ITfTextInputProcessor* tip_base = nullptr;
        ITfThreadMgrEventSink* tm_sink = nullptr;
        ITfKeyEventSink* key_sink = nullptr;
        ITfCompositionSink* comp_sink = nullptr;

        expect_true("QI IID_ITfTextInputProcessor", SUCCEEDED(tip_ex->QueryInterface(IID_ITfTextInputProcessor, reinterpret_cast<void**>(&tip_base))) && tip_base);
        expect_true("QI IID_ITfThreadMgrEventSink", SUCCEEDED(tip_ex->QueryInterface(IID_ITfThreadMgrEventSink, reinterpret_cast<void**>(&tm_sink))) && tm_sink);
        expect_true("QI IID_ITfKeyEventSink", SUCCEEDED(tip_ex->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&key_sink))) && key_sink);
        expect_true("QI IID_ITfCompositionSink", SUCCEEDED(tip_ex->QueryInterface(IID_ITfCompositionSink, reinterpret_cast<void**>(&comp_sink))) && comp_sink);

        expect_true("Activate(nullptr, 1) returns E_INVALIDARG", tip_ex->Activate(nullptr, 1) == E_INVALIDARG);

        if (comp_sink) comp_sink->Release();
        if (key_sink) key_sink->Release();
        if (tm_sink) tm_sink->Release();
        if (tip_base) tip_base->Release();
        tip_ex->Release();
    }

    expect_true("DllCanUnloadNow() still S_FALSE before releasing factory", p_can_unload() == S_FALSE);
    factory->Release();
    expect_true("DllCanUnloadNow() == S_OK after releasing all COM objects", p_can_unload() == S_OK);

    FreeLibrary(mod);
}

void test_ipc_layout_and_offline_timeout() {
    std::printf("[Suite] IPC POD Layout & Offline Bounded Timeout\n");
    expect_eq_size("sizeof(wchar_t) == 2", 2, sizeof(wchar_t));
    expect_eq_size("sizeof(TsfIpcRequest) == 680", 680, sizeof(TsfIpcRequest));
    expect_eq_size("sizeof(TsfIpcResponse) == 1568", 1568, sizeof(TsfIpcResponse));
    expect_eq_size("sizeof(TsfIpcSharedMemory) == 2304", 2304, sizeof(TsfIpcSharedMemory));
    expect_eq_size("offsetof(req) == 56", 56, offsetof(TsfIpcSharedMemory, req));
    expect_eq_size("offsetof(resp) == 736", 736, offsetof(TsfIpcSharedMemory, resp));

    TsfIpcNames offline_names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_offline");
    TsfIpcClient client(offline_names, 50);

    TsfIpcRequest req{};
    req.op = TSF_IPC_KEY_TEST;
    req.vk_code = 'V';
    TsfIpcResponse resp{};

    auto t0 = std::chrono::steady_clock::now();
    bool ok = client.send_request(req, resp);
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0
    ).count();

    expect_true("Offline IPC send_request returns false", !ok);
    expect_true("Offline IPC fails within bounded time (< 150ms)", elapsed_ms < 150);
}

TsfIpcRequest make_client_key_req(
    TsfIpcOp op,
    uint32_t pid,
    const wchar_t* exe,
    const wchar_t* wclass,
    uint32_t vk,
    uint32_t char_code,
    uint32_t mods = 0,
    uint64_t ts = 0
) {
    TsfIpcRequest req{};
    req.op = op;
    req.client_pid = pid;
    req.hwnd_low32 = 0x1234u;
    req.vk_code = vk;
    req.char_code = char_code;
    req.modifiers = mods;
    req.flags = TSF_IPC_FLAG_FOCUSED;
    req.timestamp_ms = ts ? ts : static_cast<uint64_t>(GetTickCount64());
    tsf_copy_wstr(req.exe_name, sizeof(req.exe_name) / sizeof(req.exe_name[0]), exe);
    tsf_copy_wstr(req.window_class, sizeof(req.window_class) / sizeof(req.window_class[0]), wclass);
    return req;
}

void test_ipc_roundtrip_typing_and_policy() {
    std::printf("[Suite] TsfManager <-> TsfIpcClient Round-Trip Typing & Policy\n");
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_rt");

    TsfManager mgr;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.smart_bilingual = false;
    cfg.use_ime = false;
    cfg.ime_browser = true;
    cfg.ime_uwp = false;
    mgr.apply_config(cfg);

    LotusMacroTable macros{};
    macros.count = 1;
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87" "t Nam");
    mgr.set_macros(macros);

    expect_true("TsfManager::start succeeds", mgr.start(names));

    TsfIpcClient client(names, 50);

    // 1. Policy disabled when use_ime == false
    {
        TsfIpcResponse resp{};
        bool ok = client.send_request(
            make_client_key_req(TSF_IPC_KEY_TEST, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'V', 'v'),
            resp
        );
        expect_true("IPC ping/test succeeds when server online", ok);
        expect_true("use_ime=false -> policy_active == 0 and consumed == 0", resp.policy_active == 0 && resp.consumed == 0);
    }

    // 2. Enable use_ime=true, ime_browser=true, ime_uwp=false
    cfg.use_ime = true;
    mgr.apply_config(cfg);

    {
        TsfIpcResponse resp{};
        client.send_request(
            make_client_key_req(TSF_IPC_KEY_TEST, 9001, L"notepad.exe", L"Notepad", 'V', 'v'),
            resp
        );
        expect_true("notepad.exe (non-browser/UWP) -> policy_active == 0", resp.policy_active == 0 && resp.consumed == 0);

        client.send_request(
            make_client_key_req(TSF_IPC_KEY_TEST, 9002, L"ApplicationFrameHost.exe", L"ApplicationFrameWindow", 'V', 'v'),
            resp
        );
        expect_true("UWP with ime_uwp=false -> policy_active == 0", resp.policy_active == 0 && resp.consumed == 0);
    }

    // 3. Full Telex word round-trip in chrome.exe: "vieetj" -> "việt"
    {
        TsfIpcResponse focus_resp{};
        TsfIpcRequest focus_req = make_client_key_req(TSF_IPC_FOCUS, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 0, 0);
        expect_true("TSF_IPC_FOCUS succeeds", client.send_request(focus_req, focus_resp) && focus_resp.policy_active == 1);

        const char* keys = "vieetj";
        const wchar_t* expected_stages[] = {
            L"v",
            L"vi",
            L"vie",
            L"vi\x00ea",
            L"vi\x00eat",
            L"vi\x1ec7t"
        };

        for (size_t i = 0; i < 6; ++i) {
            char c = keys[i];
            uint32_t vk = static_cast<uint32_t>(c - 'a' + 'A');
            TsfIpcResponse test_resp{};
            TsfIpcResponse down_resp{};
            expect_true(
                "KEY_TEST consumes composing key",
                client.send_request(make_client_key_req(TSF_IPC_KEY_TEST, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", vk, static_cast<uint32_t>(c)), test_resp) &&
                test_resp.consumed == 1
            );
            expect_true(
                "KEY_DOWN updates composing",
                client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", vk, static_cast<uint32_t>(c)), down_resp) &&
                down_resp.consumed == 1 &&
                down_resp.action == TSF_IPC_ACTION_UPDATE_COMPOSING
            );
            expect_eq_wstr("Preedit stage", expected_stages[i], down_resp.composing_utf16, down_resp.composing_len);
        }

        // Esc restore directly after "vieetj" => "vieetj"
        TsfIpcResponse esc_test{};
        TsfIpcResponse esc_down{};
        expect_true(
            "Esc KEY_TEST consumed while composing",
            client.send_request(make_client_key_req(TSF_IPC_KEY_TEST, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_ESCAPE, 0x1B), esc_test) &&
            esc_test.consumed == 1
        );
        expect_true(
            "Esc KEY_DOWN restores raw word and commits",
            client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_ESCAPE, 0x1B), esc_down) &&
            esc_down.consumed == 1 &&
            esc_down.action == TSF_IPC_ACTION_COMMIT
        );
        expect_eq_wstr("Esc restored raw text L\"vieetj\"", L"vieetj", esc_down.commit_utf16, esc_down.commit_len);

        // Type "vieetj" -> Backspace -> "việ" -> 't' -> "việt" -> Space -> "việt "
        TsfIpcResponse tmp_resp{};
        for (size_t i = 0; i < 6; ++i) {
            char c = keys[i];
            client.send_request(
                make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", static_cast<uint32_t>(c - 'a' + 'A'), static_cast<uint32_t>(c)),
                tmp_resp
            );
        }

        TsfIpcResponse bs_resp{};
        expect_true(
            "Backspace in composing returns UPDATE_COMPOSING",
            client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_BACK, '\b'), bs_resp) &&
            bs_resp.consumed == 1 &&
            bs_resp.action == TSF_IPC_ACTION_UPDATE_COMPOSING
        );
        expect_eq_wstr("After Backspace -> L\"vi\\x1ec7\"", L"vi\x1ec7", bs_resp.composing_utf16, bs_resp.composing_len);

        expect_true(
            "Re-typing 't' after Backspace restores L\"vi\\x1ec7t\"",
            client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'T', 't'), tmp_resp) &&
            tmp_resp.action == TSF_IPC_ACTION_UPDATE_COMPOSING
        );
        expect_eq_wstr("After re-typing 't' -> L\"vi\\x1ec7t\"", L"vi\x1ec7t", tmp_resp.composing_utf16, tmp_resp.composing_len);

        TsfIpcResponse space_resp{};
        expect_true(
            "Space commits composed word + trailing space",
            client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_SPACE, ' '), space_resp) &&
            space_resp.consumed == 1 &&
            space_resp.action == TSF_IPC_ACTION_COMMIT
        );
        expect_eq_wstr("Committed L\"vi\\x1ec7t \"", L"vi\x1ec7t ", space_resp.commit_utf16, space_resp.commit_len);

        // Macro expansion "vn" + Space -> "Việt Nam "
        client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'V', 'v'), tmp_resp);
        client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'N', 'n'), tmp_resp);
        TsfIpcResponse macro_resp{};
        expect_true(
            "Macro commit succeeds over TSF IPC",
            client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_SPACE, ' '), macro_resp) &&
            macro_resp.action == TSF_IPC_ACTION_COMMIT
        );
        expect_eq_wstr("Macro expanded L\"Vi\\x1ec7t Nam \"", L"Vi\x1ec7t Nam ", macro_resp.commit_utf16, macro_resp.commit_len);

        // Reset clears active composing state
        client.send_request(make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'A', 'a'), tmp_resp);
        TsfIpcResponse reset_resp{};
        expect_true("TSF_IPC_RESET succeeds", client.send_request(make_client_key_req(TSF_IPC_RESET, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 0, 0), reset_resp));
        TsfIpcResponse bs_after_reset{};
        client.send_request(make_client_key_req(TSF_IPC_KEY_TEST, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", VK_BACK, '\b'), bs_after_reset);
        expect_true("After TSF_IPC_RESET, Backspace is not eaten", bs_after_reset.consumed == 0);
    }

    // 4. Abrupt server stop bounds client timeout cleanly
    mgr.stop();
    expect_true("TsfManager::is_running() == false after stop", !mgr.is_running());

    TsfIpcResponse dead_resp{};
    auto t0 = std::chrono::steady_clock::now();
    bool ok_after_stop = client.send_request(
        make_client_key_req(TSF_IPC_KEY_DOWN, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 'A', 'a'),
        dead_resp
    );
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0
    ).count();
    expect_true("Client send_request returns false after server stop", !ok_after_stop);
    expect_true("Client bounds cleanly after server stop (< 150ms)", elapsed_ms < 150);
}

void test_hook_engine_tsf_suppression_and_regsvr32() {
    std::printf("[Suite] HookEngine TSF Ownership Suppression & regsvr32 Commands\n");
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_hook");

    RecordingTsfCommandRunner cmd_runner;
    TsfManager mgr(&cmd_runner);
    mgr.set_freshness_window_ms(500);

    WinConfig cfg = WinConfigManager::default_config();
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.smart_bilingual = false;
    cfg.use_ime = true;
    cfg.ime_browser = true;
    cfg.ime_uwp = true;
    mgr.apply_config(cfg);
    expect_true("TsfManager::start for HookEngine test", mgr.start(names));

    TsfIpcClient client(names, 50);
    uint64_t hb_ts = 10000;
    TsfIpcResponse resp{};
    expect_true(
        "Client registers focus heartbeat in chrome.exe",
        client.send_request(make_client_key_req(TSF_IPC_FOCUS, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 0, 0, 0, hb_ts), resp)
    );

    expect_true(
        "Fresh heartbeat active within window",
        mgr.is_tsf_active_for_foreground(4242, "chrome.exe", "Chrome_WidgetWin_1", "", hb_ts + 200)
    );
    expect_true(
        "Stale heartbeat expires outside freshness window",
        !mgr.is_tsf_active_for_foreground(4242, "chrome.exe", "Chrome_WidgetWin_1", "", hb_ts + 700)
    );

    // Refresh heartbeat with real GetTickCount64() so HookEngine::process_key_event matches
    client.send_request(make_client_key_req(TSF_IPC_FOCUS, 4242, L"chrome.exe", L"Chrome_WidgetWin_1", 0, 0, 0, 0), resp);

    RecordingInputTransport transport;
    StaticForegroundProvider fg;
    fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x1234));
    fg.current.pid = 4242;
    fg.current.exe_name = "chrome.exe";
    fg.current.window_class = "Chrome_WidgetWin_1";

    HookEngine engine(&transport, &fg);
    engine.apply_config(cfg);
    engine.set_tsf_manager(&mgr);

    expect_true("HookEngine detects TSF owns foreground chrome.exe", engine.is_tsf_active_for_foreground());

    const char* word = "vieetj";
    bool any_consumed = false;
    for (size_t i = 0; word[i] != '\0'; ++i) {
        KeyEvent ev;
        ev.vk_code = static_cast<uint32_t>(word[i] - 'a' + 'A');
        ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(word[i]));
        ev.is_key_down = true;
        ev.timestamp_ms = 5000 + i * 20;
        KeyProcessResult r = engine.process_key_event(ev);
        if (r.consume) any_consumed = true;
    }
    expect_true("HookEngine suppresses LL hook consumption when TSF owns chrome.exe", !any_consumed);
    expect_eq_size("HookEngine emits zero SendInput events when TSF active", 0, transport.events.size());

    // Switch foreground to notepad.exe (pid 5555) -> LL hook takes over normally
    fg.current.hwnd = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(0x5678));
    fg.current.pid = 5555;
    fg.current.exe_name = "notepad.exe";
    fg.current.window_class = "Notepad";
    engine.notify_focus_changed(fg.current);
    expect_true("HookEngine does NOT suppress notepad.exe", !engine.is_tsf_active_for_foreground());

    transport.clear();
    for (size_t i = 0; word[i] != '\0'; ++i) {
        KeyEvent ev;
        ev.vk_code = static_cast<uint32_t>(word[i] - 'a' + 'A');
        ev.char_code = static_cast<uint32_t>(static_cast<unsigned char>(word[i]));
        ev.is_key_down = true;
        ev.timestamp_ms = 6000 + i * 20;
        engine.process_key_event(ev);
    }
    expect_true("HookEngine injects SendInput normally in notepad.exe", !transport.events.empty());

    // Verify regsvr32 command builder and register/unregister calls
    std::string reg_args = TsfManager::build_regsvr32_args("C:\\LotusKey\\lotuskey_tsf64.dll", false);
    std::string unreg_args = TsfManager::build_regsvr32_args("C:\\LotusKey\\lotuskey_tsf64.dll", true);
    expect_true("build_regsvr32_args register", reg_args == "/s \"C:\\LotusKey\\lotuskey_tsf64.dll\"");
    expect_true("build_regsvr32_args unregister", unreg_args == "/s /u \"C:\\LotusKey\\lotuskey_tsf64.dll\"");

    std::string build_dir = TsfManager::current_exe_dir();
    TsfRegistrationResult reg_res = mgr.register_tsf_dlls(build_dir);
    expect_true("register_tsf_dlls finds DLL and invokes runner", reg_res.ok && !cmd_runner.calls.empty());
    expect_true("register invokes regsvr32 with /s", cmd_runner.calls[0].args.rfind("/s \"", 0) == 0);

    cmd_runner.clear();
    TsfRegistrationResult unreg_res = mgr.unregister_tsf_dlls(build_dir);
    expect_true("unregister_tsf_dlls invokes runner", unreg_res.ok && !cmd_runner.calls.empty());
    expect_true("unregister invokes regsvr32 with /s /u", cmd_runner.calls[0].args.rfind("/s /u \"", 0) == 0);

    engine.set_tsf_manager(nullptr);
    mgr.stop();
}

} // namespace

int main() {
    std::printf("=== LotusKey Windows TSF Bridge Tests ===\n");
    test_com_dll_exports_and_lifecycle();
    test_ipc_layout_and_offline_timeout();
    test_ipc_roundtrip_typing_and_policy();
    test_hook_engine_tsf_suppression_and_regsvr32();

    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
