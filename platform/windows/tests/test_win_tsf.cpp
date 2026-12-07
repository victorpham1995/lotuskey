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
    expect_eq_size("sizeof(TsfIpcResponse) == 1576", 1576, sizeof(TsfIpcResponse));
    expect_eq_size("sizeof(TsfIpcSharedMemory) == 2328", 2328, sizeof(TsfIpcSharedMemory));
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

void test_ipc_fast_state_and_multi_session() {
    std::printf("[Suite] TSF Fast-State Header, Version 2 & Multi-Session Isolation\n");
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_ms");

    TsfManager mgr;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.smart_bilingual = false;
    cfg.use_ime = true;
    cfg.enabled = true;
    mgr.apply_config(cfg);
    expect_true("TsfManager::start succeeds for multi-session", mgr.start(names));

    TsfIpcClient client(names, 50);
    uint32_t use_ime = 0;
    uint32_t enabled = 0;
    uint32_t gen1 = 0;
    expect_true("read_fast_state succeeds while server running",
                client.read_fast_state(use_ime, enabled, gen1));
    expect_true("read_fast_state reports use_ime=1, enabled=1",
                use_ime == 1u && enabled == 1u && gen1 >= 1u);

    cfg.enabled = false;
    mgr.apply_config(cfg);
    uint32_t gen2 = 0;
    expect_true("read_fast_state reflects live enabled=0 toggle",
                client.read_fast_state(use_ime, enabled, gen2) && enabled == 0u && gen2 > gen1);

    cfg.enabled = true;
    mgr.apply_config(cfg);

    // Concurrent browser clients A (pid=4242, hwnd=0x1111) and B (pid=4243, hwnd=0x2222) interleave composition cleanly
    auto send_key = [&](uint32_t pid, uint32_t hwnd, char c, uint64_t ts) {
        TsfIpcRequest req = make_client_key_req(
            TSF_IPC_KEY_DOWN, pid, L"chrome.exe", L"Chrome_WidgetWin_1",
            static_cast<uint32_t>(c - 'a' + 'A'),
            static_cast<uint32_t>(static_cast<unsigned char>(c)), 0, ts
        );
        req.hwnd_low32 = hwnd;
        TsfIpcResponse resp{};
        client.send_request(req, resp);
        return resp;
    };

    send_key(4242, 0x1111u, 'v', 100);
    send_key(4242, 0x1111u, 'i', 120);
    send_key(4242, 0x1111u, 'e', 140);

    // Interleave completely different word from client B
    send_key(4243, 0x2222u, 'n', 150);
    send_key(4243, 0x2222u, 'a', 160);
    TsfIpcResponse r_b = send_key(4243, 0x2222u, 'm', 170);
    expect_eq_wstr("Client B independent composing == L\"nam\"",
                   L"nam", r_b.composing_utf16, r_b.composing_len);

    // Resume client A to complete "việt"
    send_key(4242, 0x1111u, 'e', 180);
    send_key(4242, 0x1111u, 't', 200);
    TsfIpcResponse r_a = send_key(4242, 0x1111u, 'j', 220);
    expect_true("Client A interleaved 'vieetj' returns UPDATE_COMPOSING",
                r_a.consumed == 1 && r_a.action == TSF_IPC_ACTION_UPDATE_COMPOSING);
    expect_eq_wstr("Client A interleaved 'vieetj' composing == L\"vi\\x1ec7t\"",
                   L"vi\x1ec7t", r_a.composing_utf16, r_a.composing_len);

    mgr.stop();
}

void test_goi_e_tsf_edge_cases() {
    std::printf("\n--- Test 6: Password Bypass, Non-ASCII/Dead Guard, Non-Mutating KEY_TEST, Macro Off & Stem Exclusion ---\n");
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_ge");
    TsfManager mgr;
    WinConfig cfg = WinConfigManager::default_config();
    cfg.enabled = true;
    cfg.use_ime = true;
    cfg.ime_browser = true;
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.charset = LOTUS_CHARSET_UNICODE;
    cfg.smart_bilingual = false;
    cfg.auto_disable_url_bar = true;
    cfg.macro_enabled = true;
    cfg.macro_in_off_mode = true;
    cfg.excluded_apps = { "msedge.exe" };
    mgr.apply_config(cfg);

    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87t Nam");
    macros.count = 1;
    mgr.set_macros(macros);

    expect_true("TsfManager::start succeeds for Test 6", mgr.start(names));
    TsfIpcClient client(names, 50);

    // 1. TSF_IPC_FLAG_PASSWORD bypasses even with TSF-active browser class
    {
        TsfIpcRequest req = make_client_key_req(
            TSF_IPC_KEY_DOWN, 7777, L"chrome.exe", L"Chrome_WidgetWin_1", 'A', 'a', 0, 100
        );
        req.hwnd_low32 = 0x1001u;
        req.flags |= TSF_IPC_FLAG_PASSWORD;
        TsfIpcResponse resp{};
        expect_true("Password flag IPC succeeds", client.send_request(req, resp));
        expect_true("TSF_IPC_FLAG_PASSWORD bypasses IME (consumed==0)", resp.consumed == 0);
    }

    // 2. TSF_IPC_FLAG_NON_ASCII_OR_DEAD with char_code==0 skips US fallback
    {
        TsfIpcRequest req = make_client_key_req(
            TSF_IPC_KEY_DOWN, 7778, L"chrome.exe", L"Chrome_WidgetWin_1", 'A', 0, 0, 110
        );
        req.hwnd_low32 = 0x1002u;
        req.flags |= TSF_IPC_FLAG_NON_ASCII_OR_DEAD;
        TsfIpcResponse resp{};
        expect_true("Non-ASCII/dead flag IPC succeeds", client.send_request(req, resp));
        expect_true("TSF_IPC_FLAG_NON_ASCII_OR_DEAD does not fall back to 'a' (consumed==0)", resp.consumed == 0);
    }

    // 3. TSF_IPC_KEY_TEST during composing must NOT mutate composing state
    {
        auto send_k = [&](TsfIpcOp op, uint32_t vk, uint32_t ch, uint64_t ts) {
            TsfIpcRequest req = make_client_key_req(op, 7779, L"chrome.exe", L"Chrome_WidgetWin_1", vk, ch, 0, ts);
            req.hwnd_low32 = 0x3333u;
            TsfIpcResponse resp{};
            client.send_request(req, resp);
            return resp;
        };
        send_k(TSF_IPC_KEY_DOWN, 'V', 'v', 200);
        send_k(TSF_IPC_KEY_DOWN, 'I', 'i', 210);
        send_k(TSF_IPC_KEY_DOWN, 'E', 'e', 220);
        send_k(TSF_IPC_KEY_DOWN, 'E', 'e', 230);
        send_k(TSF_IPC_KEY_DOWN, 'T', 't', 240);
        TsfIpcResponse r_test = send_k(TSF_IPC_KEY_TEST, 'J', 'j', 250);
        expect_true("TSF_IPC_KEY_TEST predicts consumed==1", r_test.consumed == 1);
        TsfIpcResponse r_real = send_k(TSF_IPC_KEY_DOWN, 'J', 'j', 260);
        expect_true("TSF_IPC_KEY_DOWN 'j' still completes composing cleanly",
                    r_real.consumed == 1 && r_real.action == TSF_IPC_ACTION_UPDATE_COMPOSING);
        expect_eq_wstr("Non-mutated composing == L\"vi\\x1ec7t\"", L"vi\x1ec7t", r_real.composing_utf16, r_real.composing_len);
    }

    // 4. .exe-stem matching: msedge excluded, msedge_helper (browser class) NOT excluded
    {
        TsfIpcRequest req_edge = make_client_key_req(TSF_IPC_KEY_DOWN, 7780, L"msedge", L"MozillaWindowClass", 'A', 'a', 0, 300);
        req_edge.hwnd_low32 = 0x4001u;
        TsfIpcResponse r_p{};
        client.send_request(req_edge, r_p);
        expect_true("Stem 'msedge' matches excluded 'msedge.exe' (consumed==0)", r_p.consumed == 0);

        TsfIpcRequest req_other = make_client_key_req(TSF_IPC_KEY_DOWN, 7781, L"msedge_helper.exe", L"MozillaWindowClass", 'W', 'w', 0, 310);
        req_other.hwnd_low32 = 0x4002u;
        TsfIpcResponse r_o{};
        client.send_request(req_other, r_o);
        expect_true("Unrelated 'msedge_helper.exe' is NOT falsely excluded (consumed==1)", r_o.consumed == 1);
    }

    // 5. macro_in_off_mode on Space sets replace_before_chars
    {
        cfg.enabled = false;
        mgr.apply_config(cfg);
        auto send_off = [&](uint32_t vk, uint32_t ch, uint64_t ts) {
            TsfIpcRequest req = make_client_key_req(TSF_IPC_KEY_DOWN, 7782, L"chrome.exe", L"Chrome_WidgetWin_1", vk, ch, 0, ts);
            req.hwnd_low32 = 0x4444u;
            TsfIpcResponse resp{};
            client.send_request(req, resp);
            return resp;
        };
        send_off('V', 'v', 400);
        send_off('N', 'n', 410);
        TsfIpcResponse r_sp = send_off(VK_SPACE, ' ', 420);
        expect_true("Off-mode macro Space commits expansion", r_sp.consumed == 1 && r_sp.action == TSF_IPC_ACTION_COMMIT);
        expect_true("Off-mode macro Space replace_before_chars == 2", r_sp.replace_before_chars == 2);
        expect_eq_wstr("Off-mode macro 'vn ' commits L\"Vi\\x1ec7t Nam \"",
                       L"Vi\x1ec7t Nam ", r_sp.commit_utf16, r_sp.commit_len);
    }

    mgr.stop();
}

void test_goi_j_tsf_fixes() {
    std::printf("\n--- Test 7: Package J (Pipe IPC, IM Override, KEY_TEST Enter/Macro, 48-char, UWP Exe Match) ---\n");

    WinConfig cfg = WinConfigManager::default_config();
    cfg.enabled = true;
    cfg.use_ime = true;
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.charset = LOTUS_CHARSET_UNICODE;
    cfg.smart_bilingual = false;
    cfg.macro_enabled = true;
    cfg.macro_in_off_mode = true;
    cfg.special_cases["vniapp.exe"] = AppSpecialCase{ 1, true, false, LOTUS_IM_VNI };

    TsfManager mgr;
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_goij");
    mgr.set_freshness_window_ms(30000);
    mgr.apply_config(cfg);

    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, sizeof(macros.entries[0].key), "vn");
    std::snprintf(macros.entries[0].val, sizeof(macros.entries[0].val), "Vi\xe1\xbb\x87" "t Nam");
    macros.count = 1;
    mgr.set_macros(macros);

    expect_true("TsfManager::start succeeds for Test 7", mgr.start(names));

    // 1. Named Pipe AppContainer fallback mode
    {
        TsfIpcClient pipe_client(names, 50);
        pipe_client.set_force_pipe_mode(true);
        const char* seq = "vieetj";
        TsfIpcResponse last{};
        for (int i = 0; seq[i]; ++i) {
            uint32_t vk = static_cast<uint32_t>(seq[i] - 'a' + 'A');
            TsfIpcRequest req = make_client_key_req(
                TSF_IPC_KEY_DOWN, 8801, L"chrome.exe", L"Chrome_WidgetWin_1",
                vk, static_cast<uint32_t>(seq[i]), 0, 100 + i * 10
            );
            req.hwnd_low32 = 0x5101u;
            expect_true("Pipe IPC KEY_DOWN succeeds", pipe_client.send_request(req, last));
        }
        expect_eq_wstr("Pipe IPC 'vieetj' -> L\"vi\\x1ec7t\"", L"vi\x1ec7t", last.composing_utf16, last.composing_len);
    }

    TsfIpcClient client(names, 50);

    // 2. Per-app input_method_override (global Telex, vniapp.exe -> VNI)
    {
        TsfIpcRequest r1 = make_client_key_req(TSF_IPC_KEY_DOWN, 8802, L"vniapp.exe", L"Chrome_WidgetWin_1", 'A', 'a', 0, 200);
        r1.hwnd_low32 = 0x5201u;
        TsfIpcResponse p1{};
        client.send_request(r1, p1);

        TsfIpcRequest r2 = make_client_key_req(TSF_IPC_KEY_DOWN, 8802, L"vniapp.exe", L"Chrome_WidgetWin_1", '1', '1', 0, 210);
        r2.hwnd_low32 = 0x5201u;
        TsfIpcResponse p2{};
        client.send_request(r2, p2);
        expect_true("Per-app VNI override consumes '1'", p2.consumed == 1);
        expect_eq_wstr("Per-app VNI override 'a1' -> L\"\\x00e1\"", L"\x00e1", p2.composing_utf16, p2.composing_len);
    }

    // 3. TSF_IPC_KEY_TEST with VK_RETURN commits macro cleanly
    {
        auto kd = [&](uint32_t vk, uint32_t ch, uint64_t ts) {
            TsfIpcRequest req = make_client_key_req(TSF_IPC_KEY_DOWN, 8803, L"chrome.exe", L"Chrome_WidgetWin_1", vk, ch, 0, ts);
            req.hwnd_low32 = 0x5301u;
            TsfIpcResponse resp{};
            client.send_request(req, resp);
            return resp;
        };
        kd('V', 'v', 300);
        kd('N', 'n', 310);

        TsfIpcRequest kt = make_client_key_req(TSF_IPC_KEY_TEST, 8803, L"chrome.exe", L"Chrome_WidgetWin_1", VK_RETURN, 0, 0, 320);
        kt.hwnd_low32 = 0x5301u;
        TsfIpcResponse rt{};
        client.send_request(kt, rt);
        expect_true("KEY_TEST VK_RETURN returns COMMIT_AND_PASSTHROUGH & consumed==0",
                    rt.consumed == 0 && rt.action == TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH);
        expect_eq_wstr("KEY_TEST VK_RETURN expands 'vn' -> L\"Vi\\x1ec7t Nam\"",
                       L"Vi\x1ec7t Nam", rt.commit_utf16, rt.commit_len);
    }

    // 4. 48-char preedit guard commits cleanly (does NOT drop text)
    {
        TsfIpcResponse resp{};
        for (int i = 0; i < 48; ++i) {
            TsfIpcRequest r = make_client_key_req(TSF_IPC_KEY_DOWN, 8804, L"chrome.exe", L"Chrome_WidgetWin_1", 'B', 'b', 0, 400 + i);
            r.hwnd_low32 = 0x5401u;
            client.send_request(r, resp);
        }
        TsfIpcRequest r49 = make_client_key_req(TSF_IPC_KEY_DOWN, 8804, L"chrome.exe", L"Chrome_WidgetWin_1", 'B', 'b', 0, 450);
        r49.hwnd_low32 = 0x5401u;
        TsfIpcResponse resp49{};
        client.send_request(r49, resp49);
        expect_true("49th char triggers clean COMMIT_AND_PASSTHROUGH (consumed==0)",
                    resp49.action == TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH && resp49.consumed == 0);
    }

    // 5. Realistic TSF KEY_TEST flow for macro_in_off_mode
    {
        cfg.enabled = false;
        mgr.apply_config(cfg);
        auto kt_off = [&](uint32_t vk, uint32_t ch, uint64_t ts) {
            TsfIpcRequest r = make_client_key_req(TSF_IPC_KEY_TEST, 8805, L"chrome.exe", L"Chrome_WidgetWin_1", vk, ch, 0, ts);
            r.hwnd_low32 = 0x5501u;
            TsfIpcResponse resp{};
            client.send_request(r, resp);
            return resp;
        };
        expect_true("Off-mode KEY_TEST 'v' -> consumed==0", kt_off('V', 'v', 500).consumed == 0);
        expect_true("Off-mode KEY_TEST 'n' -> consumed==0", kt_off('N', 'n', 510).consumed == 0);
        expect_true("Off-mode KEY_TEST Space predicts consumed==1", kt_off(VK_SPACE, ' ', 520).consumed == 1);
        TsfIpcRequest kd_sp = make_client_key_req(TSF_IPC_KEY_DOWN, 8805, L"chrome.exe", L"Chrome_WidgetWin_1", VK_SPACE, ' ', 0, 530);
        kd_sp.hwnd_low32 = 0x5501u;
        TsfIpcResponse rd_sp{};
        client.send_request(kd_sp, rd_sp);
        expect_true("Off-mode KEY_DOWN Space commits macro", rd_sp.consumed == 1 && rd_sp.replace_before_chars == 2);
    }

    // 6. UWP child exe_name match when fg_pid != active_client.pid
    {
        cfg.enabled = true;
        cfg.ime_uwp = true;
        mgr.apply_config(cfg);
        TsfIpcRequest focus_uwp = make_client_key_req(
            TSF_IPC_FOCUS, 8806, L"windowsterminal.exe", L"ApplicationFrameWindow", 0, 0, 0, 600
        );
        focus_uwp.hwnd_low32 = 0x5601u;
        TsfIpcResponse rf{};
        client.send_request(focus_uwp, rf);
        expect_true("UWP child exe_name matches in is_tsf_active_for_foreground",
                    mgr.is_tsf_active_for_foreground(99999u, "WindowsTerminal.exe", "ApplicationFrameWindow", "", 650, 0x9999u));
    }

    mgr.stop();
}

void test_mnop_tsf_security_and_perf() {
    std::printf("\n--- Packages M/N/O/P TSF Security, Fast Section & Session Hardening ---\n");

    // 1. Default IPC names include session/SID suffix for isolation; non-empty custom suffix stays exact
    {
        std::wstring sfx = TsfIpcNames::default_user_session_suffix();
        expect_true("default_user_session_suffix starts with '_s'", sfx.rfind(L"_s", 0) == 0 && sfx.size() > 6);

        TsfIpcNames def_names = TsfIpcNames::with_suffix(L"");
        expect_true("with_suffix(L\"\") isolates pipe & fast section names",
                    def_names.pipe_name.find(sfx) != std::wstring::npos &&
                    def_names.fast_memory_name.find(sfx) != std::wstring::npos);

        TsfIpcNames cust = TsfIpcNames::with_suffix(L"_custom");
        expect_true("with_suffix(L\"_custom\") appends exact custom suffix",
                    cust.fast_memory_name == L"Local\\LotusKey_TsfFast_v1_custom");
    }

    // 2. Read-only fast state section sync + KEY_TEST dedup + disallowed policy does not evict sessions
    {
        TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_mnop");
        TsfManager mgr;
        mgr.set_freshness_window_ms(30000);
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.use_ime = true;
        cfg.ime_browser = true;
        cfg.excluded_apps = { "blocked_tsf.exe" };
        mgr.apply_config(cfg);
        expect_true("TsfManager::start for MNOP security tests", mgr.start(names));

        TsfIpcClient ro_client(names, 50);
        uint32_t g_use = 0, g_en = 0, g_gen = 0;
        expect_true("read_fast_state succeeds from read-only section", ro_client.read_fast_state(g_use, g_en, g_gen));
        expect_true("fast state reflects use_ime=1 enabled=1", g_use == 1u && g_en == 1u);

        // Register legitimate active client
        TsfIpcRequest f_ok = make_client_key_req(TSF_IPC_FOCUS, 9101, L"msedge.exe", L"Chrome_WidgetWin_1", 0, 0, 0, 1000);
        f_ok.hwnd_low32 = 0x7101u;
        TsfIpcResponse rf{};
        expect_true("Legitimate client focus succeeds", ro_client.send_request(f_ok, rf));
        expect_true("Fast flag bit 16 set for active policy window",
                    mgr.is_tsf_active_for_foreground(9101, "msedge.exe", "Chrome_WidgetWin_1", "", 1050, 0x7101u));

        // Request from excluded app (!pol.policy_active) must fail gracefully WITHOUT creating/evicting active session
        TsfIpcRequest f_blk = make_client_key_req(TSF_IPC_KEY_DOWN, 9999, L"blocked_tsf.exe", L"BlockedWnd", 'A', 'a', 0, 1060);
        f_blk.hwnd_low32 = 0x7999u;
        TsfIpcResponse rblk{};
        expect_true("Disallowed client request gets IPC response", ro_client.send_request(f_blk, rblk));
        expect_true("Disallowed client returns passthrough consumed=0", rblk.consumed == 0);

        mgr.stop();
    }
}

void test_qrst_tsf_regressions() {
    std::printf("\n--- Package Q/R TSF Sanitize Bounds & Firefox/UWP Policy Tests ---\n");

    // 1. sanitize_tsf_response clamps out-of-bounds lengths and ensures null termination
    {
        TsfIpcResponse resp{};
        resp.composing_len = 888888u;
        resp.commit_len = 999999u;
        for (size_t i = 0; i < sizeof(resp.composing_utf16) / sizeof(wchar_t); ++i) resp.composing_utf16[i] = L'B';
        for (size_t i = 0; i < sizeof(resp.commit_utf16) / sizeof(wchar_t); ++i) resp.commit_utf16[i] = L'A';

        sanitize_tsf_response(resp);
        constexpr uint32_t max_comp = static_cast<uint32_t>(sizeof(resp.composing_utf16) / sizeof(wchar_t) - 1);
        constexpr uint32_t max_commit = static_cast<uint32_t>(sizeof(resp.commit_utf16) / sizeof(wchar_t) - 1);
        expect_true("sanitize_tsf_response clamps composing_len & null-terminates",
                    resp.composing_len == max_comp && resp.composing_utf16[max_comp] == L'\0');
        expect_true("sanitize_tsf_response clamps commit_len & null-terminates",
                    resp.commit_len == max_commit && resp.commit_utf16[max_commit] == L'\0');
    }

    // 2. Firefox (MozillaWindowClass) TSF eligibility works with ime_browser=true & ime_uwp=false
    {
        TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_qrst");
        TsfManager mgr;
        mgr.set_freshness_window_ms(30000);
        WinConfig cfg = WinConfigManager::default_config();
        cfg.enabled = true;
        cfg.use_ime = true;
        cfg.ime_browser = true;
        cfg.ime_uwp = false;
        mgr.apply_config(cfg);
        expect_true("TsfManager::start for Firefox/UWP policy tests", mgr.start(names));

        TsfIpcClient client(names, 50);
        TsfIpcRequest ff = make_client_key_req(TSF_IPC_FOCUS, 9201, L"firefox.exe", L"MozillaWindowClass", 0, 0, 0, 2000);
        ff.hwnd_low32 = 0x7201u;
        TsfIpcResponse rff{};
        expect_true("Firefox TSF focus accepted", client.send_request(ff, rff));
        expect_true("MozillaWindowClass active in TsfManager even with ime_uwp=false",
                    mgr.is_tsf_active_for_foreground(9201, "firefox.exe", "MozillaWindowClass", "", 2050, 0x7201u));

        // UWP class should NOT report active when ime_uwp=false even with use_ime=true
        TsfIpcRequest uwp = make_client_key_req(TSF_IPC_FOCUS, 9202, L"notepad.exe", L"ApplicationFrameWindow", 0, 0, 0, 2060);
        uwp.hwnd_low32 = 0x7202u;
        TsfIpcResponse ruwp{};
        client.send_request(uwp, ruwp);
        expect_true("UWP ApplicationFrameWindow blocked when ime_uwp=false",
                    !mgr.is_tsf_active_for_foreground(9202, "notepad.exe", "ApplicationFrameWindow", "", 2080, 0x7202u));

        // 3. End-to-end TSF IPC typing check for 'swwaggerAPI' and 'dodo' -> 'đô'
        cfg.smart_bilingual = true;
        cfg.input_method = LOTUS_IM_TELEX;
        mgr.apply_config(cfg);

        auto feed_tsf_word = [&](const char* seq, wchar_t last_out[256], uint32_t& last_len) {
            TsfIpcRequest f_req = make_client_key_req(TSF_IPC_FOCUS, 9203, L"msedge.exe", L"Chrome_WidgetWin_1", 0, 0, 0, 2100);
            f_req.hwnd_low32 = 0x7203u;
            TsfIpcResponse f_resp{};
            client.send_request(f_req, f_resp);
            last_len = 0;
            last_out[0] = L'\0';
            uint64_t ts = 2110;
            for (const char* p = seq; *p; ++p) {
                char c = *p;
                uint32_t vk = (c >= 'a' && c <= 'z') ? static_cast<uint32_t>(c - 'a' + 'A') : static_cast<uint32_t>(c);
                TsfIpcRequest k_req = make_client_key_req(TSF_IPC_KEY_DOWN, 9203, L"msedge.exe", L"Chrome_WidgetWin_1", vk, static_cast<uint32_t>(c), 0, ts++);
                k_req.hwnd_low32 = 0x7203u;
                TsfIpcResponse k_resp{};
                if (client.send_request(k_req, k_resp) && k_resp.consumed) {
                    last_len = k_resp.composing_len;
                    for (uint32_t i = 0; i <= last_len && i < 255u; ++i) last_out[i] = k_resp.composing_utf16[i];
                }
            }
            TsfIpcRequest c_req = make_client_key_req(TSF_IPC_COMMIT, 9203, L"msedge.exe", L"Chrome_WidgetWin_1", 0, 0, 0, ts);
            c_req.hwnd_low32 = 0x7203u;
            TsfIpcResponse c_resp{};
            client.send_request(c_req, c_resp);
            TsfIpcRequest r_req = make_client_key_req(TSF_IPC_RESET, 9203, L"msedge.exe", L"Chrome_WidgetWin_1", 0, 0, 0, ts + 1);
            r_req.hwnd_low32 = 0x7203u;
            TsfIpcResponse r_resp{};
            client.send_request(r_req, r_resp);
        };

        wchar_t out_buf[256]{};
        uint32_t out_len = 0;
        feed_tsf_word("swwaggerAPI", out_buf, out_len);
        expect_eq_wstr("TSF IPC 'swwaggerAPI' -> 'swaggerAPI'", L"swaggerAPI", out_buf, out_len);

        feed_tsf_word("dodo", out_buf, out_len);
        expect_eq_wstr("TSF IPC 'dodo' -> 'đô'", L"\x0111\x00f4", out_buf, out_len);

        mgr.stop();
    }
}

void test_tsf_macro_trigger_modes() {
    std::printf("\n--- LOT-18: TSF Macro Trigger Modes (AUTO vs HOTKEY, Off-Mode & SettingsWindow Exclusion) ---\n");
    TsfIpcNames names = TsfIpcNames::with_suffix(make_unique_test_suffix() + L"_lot18");

    TsfManager mgr;
    mgr.set_freshness_window_ms(30000);

    LotusMacroTable macros{};
    std::snprintf(macros.entries[0].key, LOTUS_MACRO_KEY_MAX, "vn");
    std::snprintf(macros.entries[0].val, LOTUS_MACRO_VAL_MAX, "Vi\xe1\xbb\x87" "t Nam");
    std::snprintf(macros.entries[1].key, LOTUS_MACRO_KEY_MAX, "ti\xe1\xba\xbf" "ng");
    std::snprintf(macros.entries[1].val, LOTUS_MACRO_VAL_MAX, "Ti\xe1\xba\xbf" "ng Vi\xe1\xbb\x87" "t");
    macros.count = 2;
    mgr.set_macros(macros);

    WinConfig cfg = WinConfigManager::default_config();
    cfg.enabled = true;
    cfg.use_ime = true;
    cfg.ime_browser = true;
    cfg.input_method = LOTUS_IM_TELEX;
    cfg.charset = LOTUS_CHARSET_UNICODE;
    cfg.smart_bilingual = false;
    cfg.macro_enabled = true;
    cfg.macro_in_off_mode = true;
    cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_AUTO;
    cfg.macro_trigger_key = "Tab";
    mgr.apply_config(cfg);

    expect_true("TsfManager::start succeeds for LOT-18 tests", mgr.start(names));
    TsfIpcClient client(names, 50);

    uint64_t ts = 10000;
    auto send_req = [&](TsfIpcOp op, uint32_t vk, uint32_t ch, uint32_t mods, uint32_t hwnd = 0x8101u) {
        TsfIpcRequest req = make_client_key_req(op, 9501, L"chrome.exe", L"Chrome_WidgetWin_1", vk, ch, mods, ts++);
        req.hwnd_low32 = hwnd;
        TsfIpcResponse resp{};
        client.send_request(req, resp);
        return resp;
    };

    auto type_word = [&](const char* word, uint32_t hwnd = 0x8101u) {
        for (const char* p = word; *p; ++p) {
            char c = *p;
            bool up = (c >= 'A' && c <= 'Z');
            uint32_t vk = up ? static_cast<uint32_t>(c) : static_cast<uint32_t>(c - 'a' + 'A');
            uint32_t mods = up ? TSF_IPC_MOD_SHIFT : 0u;
            send_req(TSF_IPC_KEY_TEST, vk, static_cast<uint32_t>(static_cast<unsigned char>(c)), mods, hwnd);
            send_req(TSF_IPC_KEY_DOWN, vk, static_cast<uint32_t>(static_cast<unsigned char>(c)), mods, hwnd);
        }
    };

    // 1. AUTO mode unchanged: vn + Space -> "Việt Nam "
    {
        send_req(TSF_IPC_FOCUS, 0, 0, 0);
        type_word("vn");
        TsfIpcResponse kt = send_req(TSF_IPC_KEY_TEST, VK_SPACE, ' ', 0);
        TsfIpcResponse kd = send_req(TSF_IPC_KEY_DOWN, VK_SPACE, ' ', 0);
        expect_true("TSF AUTO mode 'vn' + Space consumes and commits",
                    kt.consumed == 1 && kd.consumed == 1 && kd.action == TSF_IPC_ACTION_COMMIT);
        expect_eq_wstr("TSF AUTO mode 'vn' + Space -> L\"Vi\\x1ec7t Nam \"",
                       L"Vi\x1ec7t Nam ", kd.commit_utf16, kd.commit_len);
    }

    struct HotkeyCase {
        const char* key_str;
        uint32_t vk;
        uint32_t mods;
    };
    const HotkeyCase kHotkeys[] = {
        { "Tab",        VK_TAB,   0u },
        { "Ctrl+Space", VK_SPACE, TSF_IPC_MOD_CTRL },
        { "Alt+E",      'E',      TSF_IPC_MOD_ALT },
        { "F2",         VK_F2,    0u },
    };

    // 2. HOTKEY mode (ON mode) across Tab, Ctrl+Space, Alt+E, F2
    for (const auto& hk : kHotkeys) {
        cfg.enabled = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = hk.key_str;
        mgr.apply_config(cfg);

        // vn + Space stays "vn "
        type_word("vn");
        send_req(TSF_IPC_KEY_TEST, VK_SPACE, ' ', 0);
        TsfIpcResponse sp_down = send_req(TSF_IPC_KEY_DOWN, VK_SPACE, ' ', 0);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' + Space commits").c_str(),
                    sp_down.consumed == 1 && sp_down.action == TSF_IPC_ACTION_COMMIT);
        expect_eq_wstr((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' + Space -> L\"vn \"").c_str(),
                       L"vn ", sp_down.commit_utf16, sp_down.commit_len);

        // vn + Enter does not auto-expand
        type_word("vn");
        TsfIpcResponse ret_kt = send_req(TSF_IPC_KEY_TEST, VK_RETURN, 0, 0);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' + Enter does not expand").c_str(),
                    ret_kt.consumed == 0 && ret_kt.commit_len == 0);

        // vn + <hotkey>: KEY_TEST consumes without reset, KEY_DOWN commits "Việt Nam" without trailing delimiter
        type_word("vn");
        TsfIpcResponse hk_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' KEY_TEST consumes").c_str(),
                    hk_kt.consumed == 1);
        TsfIpcResponse hk_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' KEY_DOWN commits without delimiter").c_str(),
                    hk_kd.consumed == 1 && hk_kd.action == TSF_IPC_ACTION_COMMIT);
        expect_eq_wstr((std::string("TSF HOTKEY(") + hk.key_str + ") 'vn' -> L\"Vi\\x1ec7t Nam\"").c_str(),
                       L"Vi\x1ec7t Nam", hk_kd.commit_utf16, hk_kd.commit_len);

        // VN + <hotkey> -> "VIỆT NAM"
        type_word("VN");
        TsfIpcResponse up_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods);
        TsfIpcResponse up_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'VN' + hotkey consumes & commits").c_str(),
                    up_kt.consumed == 1 && up_kd.consumed == 1 && up_kd.action == TSF_IPC_ACTION_COMMIT);
        expect_eq_wstr((std::string("TSF HOTKEY(") + hk.key_str + ") 'VN' -> L\"VI\\x1ec6T NAM\"").c_str(),
                       L"VI\x1ec6T NAM", up_kd.commit_utf16, up_kd.commit_len);

        // Vietnamese composed key ('tieengs' -> 'tiếng') + <hotkey> -> "Tiếng Việt"
        type_word("tieengs");
        TsfIpcResponse vn_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods);
        TsfIpcResponse vn_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'tieengs' + hotkey consumes & commits").c_str(),
                    vn_kt.consumed == 1 && vn_kd.consumed == 1 && vn_kd.action == TSF_IPC_ACTION_COMMIT);
        expect_eq_wstr((std::string("TSF HOTKEY(") + hk.key_str + ") 'tieengs' -> L\"Ti\\x1ebfng Vi\\x1ec7t\"").c_str(),
                       L"Ti\x1ebfng Vi\x1ec7t", vn_kd.commit_utf16, vn_kd.commit_len);

        // Non-macro "hello" + <hotkey> passes through untouched (both KEY_TEST and direct KEY_DOWN)
        type_word("hello");
        TsfIpcResponse no_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'hello' KEY_TEST passes through").c_str(),
                    no_kt.consumed == 0 && no_kt.commit_len == 0 &&
                    no_kt.action == TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH);

        type_word("hello");
        TsfIpcResponse no_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods);
        expect_true((std::string("TSF HOTKEY(") + hk.key_str + ") 'hello' KEY_DOWN passes through").c_str(),
                    no_kd.consumed == 0 && no_kd.commit_len == 0 &&
                    no_kd.action == TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH);
    }

    // 3. macro_in_off_mode in HOTKEY mode
    for (const auto& hk : kHotkeys) {
        cfg.enabled = false;
        cfg.macro_in_off_mode = true;
        cfg.macro_trigger_mode = LOTUS_MACRO_TRIGGER_HOTKEY;
        cfg.macro_trigger_key = hk.key_str;
        mgr.apply_config(cfg);

        // Space does not expand in HOTKEY off-mode
        send_req(TSF_IPC_KEY_TEST, 'V', 'v', 0, 0x8201u);
        send_req(TSF_IPC_KEY_TEST, 'N', 'n', 0, 0x8201u);
        TsfIpcResponse sp_off = send_req(TSF_IPC_KEY_TEST, VK_SPACE, ' ', 0, 0x8201u);
        expect_true((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'vn' + Space does not expand").c_str(),
                    sp_off.consumed == 0);

        // Realistic KEY_TEST flow for vn + <hotkey>
        send_req(TSF_IPC_KEY_TEST, 'V', 'v', 0, 0x8201u);
        send_req(TSF_IPC_KEY_TEST, 'N', 'n', 0, 0x8201u);
        TsfIpcResponse off_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods, 0x8201u);
        TsfIpcResponse off_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods, 0x8201u);
        expect_true((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'vn' + hotkey commits").c_str(),
                    off_kt.consumed == 1 && off_kd.consumed == 1 &&
                    off_kd.action == TSF_IPC_ACTION_COMMIT && off_kd.replace_before_chars == 2);
        expect_eq_wstr((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'vn' -> L\"Vi\\x1ec7t Nam\"").c_str(),
                       L"Vi\x1ec7t Nam", off_kd.commit_utf16, off_kd.commit_len);

        // VN + <hotkey> -> "VIỆT NAM"
        send_req(TSF_IPC_KEY_TEST, 'V', 'V', TSF_IPC_MOD_SHIFT, 0x8201u);
        send_req(TSF_IPC_KEY_TEST, 'N', 'N', TSF_IPC_MOD_SHIFT, 0x8201u);
        TsfIpcResponse off_up_kt = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods, 0x8201u);
        TsfIpcResponse off_up_kd = send_req(TSF_IPC_KEY_DOWN, hk.vk, 0, hk.mods, 0x8201u);
        expect_true((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'VN' + hotkey commits").c_str(),
                    off_up_kt.consumed == 1 && off_up_kd.consumed == 1 &&
                    off_up_kd.action == TSF_IPC_ACTION_COMMIT && off_up_kd.replace_before_chars == 2);
        expect_eq_wstr((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'VN' -> L\"VI\\x1ec6T NAM\"").c_str(),
                       L"VI\x1ec6T NAM", off_up_kd.commit_utf16, off_up_kd.commit_len);

        // hello + <hotkey> -> passthrough
        const char* hello = "hello";
        for (int i = 0; hello[i]; ++i) {
            send_req(TSF_IPC_KEY_TEST, static_cast<uint32_t>(hello[i] - 'a' + 'A'),
                     static_cast<uint32_t>(hello[i]), 0, 0x8201u);
        }
        TsfIpcResponse off_no = send_req(TSF_IPC_KEY_TEST, hk.vk, 0, hk.mods, 0x8201u);
        expect_true((std::string("TSF HOTKEY off-mode(") + hk.key_str + ") 'hello' passes through").c_str(),
                    off_no.consumed == 0);
    }

    // 4. SettingsWindow / LotusKey.exe remains excluded from TSF policy
    {
        cfg.enabled = true;
        cfg.use_ime = true;
        cfg.ime_browser = true;
        cfg.ime_uwp = true;
        mgr.apply_config(cfg);

        TsfIpcRequest sw_req = make_client_key_req(
            TSF_IPC_KEY_TEST, 9502, L"LotusKey.exe", L"LotusKeySettingsWindow_v1", 'V', 'v', 0, ts++);
        sw_req.hwnd_low32 = 0x8301u;
        TsfIpcResponse sw_resp{};
        client.send_request(sw_req, sw_resp);
        expect_true("SettingsWindow / LotusKey.exe stays excluded from TSF policy",
                    sw_resp.policy_active == 0 && sw_resp.consumed == 0);
    }

    mgr.stop();
}

} // namespace

int main() {
    std::printf("=== LotusKey Windows TSF Bridge Tests ===\n");
    test_com_dll_exports_and_lifecycle();
    test_ipc_layout_and_offline_timeout();
    test_ipc_roundtrip_typing_and_policy();
    test_hook_engine_tsf_suppression_and_regsvr32();
    test_ipc_fast_state_and_multi_session();
    test_goi_e_tsf_edge_cases();
    test_goi_j_tsf_fixes();
    test_mnop_tsf_security_and_perf();
    test_qrst_tsf_regressions();
    test_tsf_macro_trigger_modes();

    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
