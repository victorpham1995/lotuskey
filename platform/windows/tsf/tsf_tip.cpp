#include "tsf_tip.h"

#include <inputscope.h>

#include <cstring>
#include <new>
#include <oleauto.h>

namespace lotus::tsf {

namespace {

constexpr GUID kGuidPropInputScopeLocal = {
    0x1713DD5Au, 0x68E7u, 0x4A5Bu, { 0x9Au, 0xF6u, 0x59u, 0x2Au, 0x59u, 0x5Cu, 0x77u, 0x8Du }
};
constexpr GUID kIidITfInputScopeLocal = {
    0xFDE1EAEEu, 0x6924u, 0x4CDFu, { 0x91u, 0xE7u, 0xDAu, 0x38u, 0xCFu, 0xF5u, 0x55u, 0x9Du }
};
constexpr GUID kGuidCompartmentKeyboardDisabledLocal = {
    0x71A5B253u, 0x1951u, 0x466Bu, { 0x9Fu, 0xBCu, 0x9Cu, 0x88u, 0x08u, 0xFAu, 0x84u, 0xF2u }
};
constexpr GUID kGuidCompartmentEmptyContextLocal = {
    0xD74871F9u, 0xB13Cu, 0x4C3Au, { 0xACu, 0xDEu, 0x26u, 0x1Cu, 0x56u, 0x3Au, 0x71u, 0xBDu }
};

class LotusKeyInputScopeReadSession final : public ITfEditSession {
public:
    explicit LotusKeyInputScopeReadSession(ITfContext* pic) : pic_(pic) {
        if (pic_) pic_->AddRef();
    }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_INVALIDARG;
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
            *ppvObject = static_cast<ITfEditSession*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
    }
    STDMETHODIMP_(ULONG) Release() override {
        LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (next == 0) delete this;
        return static_cast<ULONG>(next);
    }
    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        if (!pic_) return E_FAIL;
        ITfReadOnlyProperty* ro_prop = nullptr;
        if (FAILED(pic_->GetAppProperty(kGuidPropInputScopeLocal, &ro_prop)) || !ro_prop) {
            return S_OK;
        }

        ITfRange* probe_range = nullptr;
        TF_SELECTION sel{};
        ULONG fetched = 0;
        if (SUCCEEDED(pic_->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
            fetched == 1 && sel.range) {
            probe_range = sel.range;
        } else if (FAILED(pic_->GetStart(ec, &probe_range)) || !probe_range) {
            pic_->GetEnd(ec, &probe_range);
        }

        if (probe_range) {
            VARIANT var{};
            VariantInit(&var);
            if (SUCCEEDED(ro_prop->GetValue(ec, probe_range, &var)) && var.vt == VT_UNKNOWN && var.punkVal) {
                ITfInputScope* iscope = nullptr;
                if (SUCCEEDED(var.punkVal->QueryInterface(kIidITfInputScopeLocal, reinterpret_cast<void**>(&iscope))) && iscope) {
                    InputScope* scopes = nullptr;
                    UINT count = 0;
                    if (SUCCEEDED(iscope->GetInputScopes(&scopes, &count)) && scopes) {
                        for (UINT i = 0; i < count; ++i) {
                            if (scopes[i] == IS_PASSWORD || scopes[i] == IS_NUMERIC_PASSWORD) {
                                is_password = true;
                                break;
                            }
                        }
                        CoTaskMemFree(scopes);
                    }
                    iscope->Release();
                }
            }
            VariantClear(&var);
            probe_range->Release();
        }
        ro_prop->Release();
        return S_OK;
    }

    bool is_password = false;

private:
    ~LotusKeyInputScopeReadSession() {
        if (pic_) pic_->Release();
    }
    std::atomic<LONG> ref_count_{ 1 };
    ITfContext* pic_ = nullptr;
};

bool is_compartment_nonzero(IUnknown* unk, REFGUID guid) {
    if (!unk) return false;
    ITfCompartmentMgr* cm = nullptr;
    if (FAILED(unk->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&cm))) || !cm) {
        return false;
    }
    bool nonzero = false;
    ITfCompartment* comp = nullptr;
    if (SUCCEEDED(cm->GetCompartment(guid, &comp)) && comp) {
        VARIANT var{};
        VariantInit(&var);
        if (SUCCEEDED(comp->GetValue(&var)) && var.vt == VT_I4 && var.lVal != 0) {
            nonzero = true;
        }
        VariantClear(&var);
        comp->Release();
    }
    cm->Release();
    return nonzero;
}

bool is_password_input_scope(ITfContext* pic, TfClientId client_id) {
    if (!pic || client_id == TF_CLIENTID_NULL) return false;
    auto* session = new (std::nothrow) LotusKeyInputScopeReadSession(pic);
    if (!session) return false;
    HRESULT hr_sess = S_OK;
    HRESULT hr = pic->RequestEditSession(client_id, session, TF_ES_SYNC | TF_ES_READ, &hr_sess);
    bool is_pwd = (SUCCEEDED(hr) && SUCCEEDED(hr_sess) && session->is_password);
    session->Release();
    return is_pwd;
}

struct ComSelfGuard {
    IUnknown* obj = nullptr;
    explicit ComSelfGuard(IUnknown* p) : obj(p) {
        if (obj) obj->AddRef();
    }
    ~ComSelfGuard() {
        if (obj) obj->Release();
    }
    ComSelfGuard(const ComSelfGuard&) = delete;
    ComSelfGuard& operator=(const ComSelfGuard&) = delete;
};

UINT tounicode_no_mutate_flags() {
    static const UINT cached_flags = []() -> UINT {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll) {
            using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
            auto fn = reinterpret_cast<RtlGetVersionFn>(
                reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))
            );
            if (fn) {
                OSVERSIONINFOW osvi{};
                osvi.dwOSVersionInfoSize = sizeof(osvi);
                if (fn(&osvi) == 0 &&
                    (osvi.dwMajorVersion > 10 ||
                     (osvi.dwMajorVersion == 10 && osvi.dwBuildNumber >= 14393))) {
                    return 0x4u; // Preserve keyboard state without clearing/advancing dead keys (Win10 1607+)
                }
            }
        }
        return 0u;
    }();
    return cached_flags;
}

void lowercase_wstr_ascii(wchar_t* s) {
    if (!s) return;
    for (; *s != L'\0'; ++s) {
        if (*s >= L'A' && *s <= L'Z') {
            *s = static_cast<wchar_t>(*s - L'A' + L'a');
        }
    }
}

void query_process_basename_lower(wchar_t* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';

    wchar_t full[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, full, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }

    const wchar_t* base = full;
    for (DWORD i = 0; i < len; ++i) {
        if (full[i] == L'\\' || full[i] == L'/') {
            base = &full[i + 1];
        }
    }
    lotus::win::tsf_copy_wstr(out, cap, base);
    lowercase_wstr_ascii(out);
}

bool is_pure_modifier_or_injected_vk(WPARAM vk) {
    if (vk == VK_PACKET) return true;
    switch (vk) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
        case VK_CAPITAL:
        case VK_NUMLOCK:
        case VK_SCROLL:
            return true;
        default:
            return false;
    }
}

void set_caret_at_end(ITfContext* context, TfEditCookie ec, ITfRange* range) {
    if (!context || !range) return;
    ITfRange* caret = nullptr;
    if (SUCCEEDED(range->Clone(&caret)) && caret) {
        caret->Collapse(ec, TF_ANCHOR_END);
        TF_SELECTION sel{};
        sel.range = caret;
        sel.style.ase = TF_AE_END;
        sel.style.fInterimChar = FALSE;
        context->SetSelection(ec, 1, &sel);
        caret->Release();
    }
}

} // namespace

// ============================================================================
// LotusKeyTsfTip
// ============================================================================

LotusKeyTsfTip::LotusKeyTsfTip() {
    dll_add_ref();
    query_process_basename_lower(exe_name_, sizeof(exe_name_) / sizeof(exe_name_[0]));
}

LotusKeyTsfTip::~LotusKeyTsfTip() {
    if (display_attr_info_) {
        display_attr_info_->Release();
        display_attr_info_ = nullptr;
    }
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
    if (thread_mgr_) {
        thread_mgr_->Release();
        thread_mgr_ = nullptr;
    }
    dll_release();
}

STDMETHODIMP LotusKeyTsfTip::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_INVALIDARG;
    *ppvObject = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor) ||
        IsEqualIID(riid, IID_ITfTextInputProcessorEx)) {
        *ppvObject = static_cast<ITfTextInputProcessorEx*>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
        *ppvObject = static_cast<ITfThreadMgrEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
        *ppvObject = static_cast<ITfKeyEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
        *ppvObject = static_cast<ITfCompositionSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider)) {
        *ppvObject = static_cast<ITfDisplayAttributeProvider*>(this);
    } else {
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) LotusKeyTsfTip::AddRef() {
    return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
}

STDMETHODIMP_(ULONG) LotusKeyTsfTip::Release() {
    LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return static_cast<ULONG>(next);
}

void LotusKeyTsfTip::set_active_composition(ITfComposition* comp) {
    if (composition_ == comp) return;
    if (composition_) {
        composition_->Release();
    }
    composition_ = comp;
    if (composition_) {
        composition_->AddRef();
    }
}

void LotusKeyTsfTip::clear_active_composition_ref() {
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
}

bool LotusKeyTsfTip::check_password_or_disabled_context(ITfContext* pic) const {
    if (!pic) return false;
    if (has_cached_pwd_state_ && cached_pwd_ctx_ == pic) {
        return cached_pwd_state_;
    }
    bool pwd = is_compartment_nonzero(pic, kGuidCompartmentKeyboardDisabledLocal) ||
               is_compartment_nonzero(pic, kGuidCompartmentEmptyContextLocal) ||
               is_compartment_nonzero(thread_mgr_, kGuidCompartmentKeyboardDisabledLocal) ||
               is_password_input_scope(pic, client_id_);
    cached_pwd_ctx_ = pic;
    has_cached_pwd_state_ = true;
    cached_pwd_state_ = pwd;
    return pwd;
}

void LotusKeyTsfTip::populate_request_context(ITfContext* pic, lotus::win::TsfIpcRequest& req) const {
    req.client_pid = static_cast<uint32_t>(GetCurrentProcessId());
    req.timestamp_ms = static_cast<uint64_t>(GetTickCount64());
    lotus::win::tsf_copy_wstr(req.exe_name, sizeof(req.exe_name) / sizeof(req.exe_name[0]), exe_name_);

    HWND ctx_hwnd = nullptr;
    if (pic) {
        ITfContextView* view = nullptr;
        if (SUCCEEDED(pic->GetActiveView(&view)) && view) {
            view->GetWnd(&ctx_hwnd);
            view->Release();
        }
    }
    if (!ctx_hwnd) {
        ctx_hwnd = GetFocus();
    }
    if (!ctx_hwnd) {
        ctx_hwnd = GetForegroundWindow();
    }

    if (ctx_hwnd) {
        req.hwnd_low32 = static_cast<uint32_t>(reinterpret_cast<ULONG_PTR>(ctx_hwnd) & 0xFFFFFFFFu);
        GetClassNameW(ctx_hwnd, req.focus_class, static_cast<int>(sizeof(req.focus_class) / sizeof(req.focus_class[0])));
        if ((GetWindowLongPtrW(ctx_hwnd, GWL_STYLE) & ES_PASSWORD) != 0) {
            req.flags |= lotus::win::TSF_IPC_FLAG_PASSWORD;
        }
        HWND root_hwnd = GetAncestor(ctx_hwnd, GA_ROOT);
        if (!root_hwnd) root_hwnd = ctx_hwnd;
        GetClassNameW(root_hwnd, req.window_class, static_cast<int>(sizeof(req.window_class) / sizeof(req.window_class[0])));
    } else {
        req.hwnd_low32 = 0;
        req.focus_class[0] = L'\0';
        req.window_class[0] = L'\0';
    }

    if (pic) {
        TF_STATUS st{};
        if (SUCCEEDED(pic->GetStatus(&st))) {
            if ((st.dwDynamicFlags & TF_SD_READONLY) != 0u) {
                req.flags |= lotus::win::TSF_IPC_FLAG_PASSWORD;
            }
        }
        if ((req.flags & lotus::win::TSF_IPC_FLAG_PASSWORD) == 0u && check_password_or_disabled_context(pic)) {
            req.flags |= lotus::win::TSF_IPC_FLAG_PASSWORD;
        }
    }

    if (composition_) {
        req.flags |= lotus::win::TSF_IPC_FLAG_COMPOSING_ACTIVE;
    }
}

void LotusKeyTsfTip::populate_modifiers(lotus::win::TsfIpcRequest& req) const {
    uint32_t mods = 0;
    if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_SHIFT;
    if ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_CTRL;
    if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_ALT;
    if (((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) || ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0)) {
        mods |= lotus::win::TSF_IPC_MOD_WIN;
    }
    if ((GetKeyState(VK_CAPITAL) & 0x0001) != 0) mods |= lotus::win::TSF_IPC_MOD_CAPSLOCK;
    req.modifiers = mods;

    if ((mods & (lotus::win::TSF_IPC_MOD_CTRL | lotus::win::TSF_IPC_MOD_ALT | lotus::win::TSF_IPC_MOD_WIN)) == 0u &&
        req.vk_code != VK_RETURN && req.vk_code != VK_TAB && req.vk_code != VK_BACK && req.vk_code != VK_ESCAPE) {
        BYTE kbd_state[256]{};
        if ((mods & lotus::win::TSF_IPC_MOD_SHIFT) != 0u) kbd_state[VK_SHIFT] = 0x80u;
        if ((mods & lotus::win::TSF_IPC_MOD_CAPSLOCK) != 0u) kbd_state[VK_CAPITAL] = 0x01u;
        if ((GetKeyState(VK_NUMLOCK) & 0x0001) != 0) kbd_state[VK_NUMLOCK] = 0x01u;
        wchar_t buf[8]{};
        const UINT tu_flags = tounicode_no_mutate_flags();
        int rc = ToUnicodeEx(req.vk_code, req.scan_code, kbd_state, buf, 8, tu_flags, GetKeyboardLayout(0));
        if (rc < 0) {
            req.flags |= lotus::win::TSF_IPC_FLAG_NON_ASCII_OR_DEAD;
            if (tu_flags == 0u) {
                // Flush the dead-key state left in older Windows versions (< Win10 1607)
                ToUnicodeEx(VK_SPACE, 0, kbd_state, buf, 8, 0u, GetKeyboardLayout(0));
            }
        } else if (rc >= 1) {
            if (rc == 1 && buf[0] >= 32 && buf[0] < 127) {
                req.char_code = static_cast<uint32_t>(buf[0]);
            } else {
                req.flags |= lotus::win::TSF_IPC_FLAG_NON_ASCII_OR_DEAD;
            }
        }
    }
}

void LotusKeyTsfTip::invalidate_policy_cache() {
    has_neg_policy_cache_ = false;
    cached_neg_hwnd_low32_ = 0;
    cached_neg_config_gen_ = 0;
    has_cached_pwd_state_ = false;
    cached_pwd_ctx_ = nullptr;
    cached_pwd_state_ = false;
}

void LotusKeyTsfTip::notify_focus_state(ITfContext* pic, bool focused) {
    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_FOCUS;
    if (focused) {
        req.flags |= lotus::win::TSF_IPC_FLAG_FOCUSED;
    }
    populate_request_context(pic, req);
    lotus::win::TsfIpcResponse resp{};
    ipc_client_.send_request(req, resp);
}

void LotusKeyTsfTip::notify_reset_to_host(ITfContext* pic, bool clear_focus) {
    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_RESET;
    if (!clear_focus) {
        req.flags |= lotus::win::TSF_IPC_FLAG_FOCUSED;
    }
    populate_request_context(pic, req);
    lotus::win::TsfIpcResponse resp{};
    ipc_client_.send_request(req, resp);
}

HRESULT LotusKeyTsfTip::apply_edit_session(ITfContext* pic, const lotus::win::TsfIpcResponse& resp, bool prefer_sync) {
    if (!pic || client_id_ == TF_CLIENTID_NULL) {
        return E_FAIL;
    }
    ComSelfGuard self_guard(static_cast<ITfTextInputProcessorEx*>(this));

    auto* session = new (std::nothrow) LotusKeyEditSession(this, pic, resp);
    if (!session) {
        return E_OUTOFMEMORY;
    }

    HRESULT hr_session = S_OK;
    DWORD flags = prefer_sync ? (TF_ES_SYNC | TF_ES_READWRITE) : (TF_ES_ASYNCDONTCARE | TF_ES_READWRITE);
    HRESULT hr = pic->RequestEditSession(client_id_, session, flags, &hr_session);
    if (prefer_sync && hr == TF_E_SYNCHRONOUS) {
        hr = pic->RequestEditSession(client_id_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr_session);
    }
    session->Release();
    return SUCCEEDED(hr) ? hr_session : hr;
}

STDMETHODIMP LotusKeyTsfTip::Activate(ITfThreadMgr* ptim, TfClientId tid) {
    return ActivateEx(ptim, tid, 0);
}

STDMETHODIMP LotusKeyTsfTip::ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) {
    if (!ptim || tid == TF_CLIENTID_NULL) {
        return E_INVALIDARG;
    }

    if (thread_mgr_) {
        Deactivate();
    }

    thread_mgr_ = ptim;
    thread_mgr_->AddRef();
    client_id_ = tid;
    activate_flags_ = dwFlags;
    ipc_client_.set_force_pipe_mode((dwFlags & TF_TMF_IMMERSIVEMODE) != 0u);

    ITfSource* src = nullptr;
    if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&src))) && src) {
        HRESULT hr = src->AdviseSink(
            IID_ITfThreadMgrEventSink,
            static_cast<ITfThreadMgrEventSink*>(this),
            &thread_mgr_sink_cookie_
        );
        src->Release();
        if (FAILED(hr)) {
            thread_mgr_sink_cookie_ = TF_INVALID_COOKIE;
            Deactivate();
            return hr;
        }
    }

    ITfKeystrokeMgr* km = nullptr;
    if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&km))) && km) {
        HRESULT hr = km->AdviseKeyEventSink(client_id_, static_cast<ITfKeyEventSink*>(this), TRUE);
        km->Release();
        if (FAILED(hr)) {
            Deactivate();
            return hr;
        }
        key_sink_advised_ = true;
    } else {
        Deactivate();
        return E_FAIL;
    }

    ITfCategoryMgr* cat_mgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                   reinterpret_cast<void**>(&cat_mgr))) && cat_mgr) {
        cat_mgr->RegisterGUID(GUID_LotusKeyTsfDisplayAttr, &display_attr_atom_);
        cat_mgr->Release();
    }

    ITfDocumentMgr* doc = nullptr;
    if (SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc) {
        ITfContext* top_ctx = nullptr;
        if (SUCCEEDED(doc->GetTop(&top_ctx)) && top_ctx) {
            notify_focus_state(top_ctx, true);
            top_ctx->Release();
        } else {
            notify_focus_state(nullptr, true);
        }
        doc->Release();
    }

    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::Deactivate() {
    invalidate_policy_cache();
    if (composition_ && thread_mgr_) {
        ITfDocumentMgr* doc = nullptr;
        if (SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc) {
            ITfContext* top_ctx = nullptr;
            if (SUCCEEDED(doc->GetTop(&top_ctx)) && top_ctx) {
                lotus::win::TsfIpcResponse end_resp{};
                end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                if (FAILED(apply_edit_session(top_ctx, end_resp, true))) {
                    clear_active_composition_ref();
                }
                top_ctx->Release();
            } else {
                clear_active_composition_ref();
            }
            doc->Release();
        } else {
            clear_active_composition_ref();
        }
    } else {
        clear_active_composition_ref();
    }
    display_attr_atom_ = TF_INVALID_GUIDATOM;
    notify_reset_to_host(nullptr, true);

    if (thread_mgr_) {
        if (key_sink_advised_ && client_id_ != TF_CLIENTID_NULL) {
            ITfKeystrokeMgr* km = nullptr;
            if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&km))) && km) {
                km->UnadviseKeyEventSink(client_id_);
                km->Release();
            }
        }
        key_sink_advised_ = false;

        if (thread_mgr_sink_cookie_ != TF_INVALID_COOKIE) {
            ITfSource* src = nullptr;
            if (SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&src))) && src) {
                src->UnadviseSink(thread_mgr_sink_cookie_);
                src->Release();
            }
            thread_mgr_sink_cookie_ = TF_INVALID_COOKIE;
        }

        thread_mgr_->Release();
        thread_mgr_ = nullptr;
    }

    client_id_ = TF_CLIENTID_NULL;
    activate_flags_ = 0;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnInitDocumentMgr(ITfDocumentMgr* pdim) {
    (void)pdim;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnUninitDocumentMgr(ITfDocumentMgr* pdim) {
    (void)pdim;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrevFocus) {
    ComSelfGuard self_guard(static_cast<ITfTextInputProcessorEx*>(this));
    invalidate_policy_cache();

    if (composition_) {
        bool cleared_by_session = false;
        if (pdimPrevFocus && pdimPrevFocus != pdimFocus) {
            ITfContext* prev_ctx = nullptr;
            if (SUCCEEDED(pdimPrevFocus->GetTop(&prev_ctx)) && prev_ctx) {
                lotus::win::TsfIpcResponse end_resp{};
                end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                if (SUCCEEDED(apply_edit_session(prev_ctx, end_resp, true))) {
                    cleared_by_session = true;
                }
                prev_ctx->Release();
            }
        }
        if (!cleared_by_session) {
            clear_active_composition_ref();
        }
        notify_reset_to_host(nullptr, pdimFocus == nullptr);
    }

    ITfContext* top_ctx = nullptr;
    if (pdimFocus && SUCCEEDED(pdimFocus->GetTop(&top_ctx)) && top_ctx) {
        notify_focus_state(top_ctx, true);
        top_ctx->Release();
    } else {
        notify_focus_state(nullptr, pdimFocus != nullptr);
    }
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnPushContext(ITfContext* pic) {
    (void)pic;
    invalidate_policy_cache();
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnPopContext(ITfContext* pic) {
    invalidate_policy_cache();
    if (composition_) {
        bool cleared_by_session = false;
        if (pic) {
            lotus::win::TsfIpcResponse end_resp{};
            end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            if (SUCCEEDED(apply_edit_session(pic, end_resp, true))) {
                cleared_by_session = true;
            }
        }
        if (!cleared_by_session) {
            clear_active_composition_ref();
        }
        notify_reset_to_host(pic, false);
    }
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnSetFocus(BOOL fForeground) {
    ComSelfGuard self_guard(static_cast<ITfTextInputProcessorEx*>(this));
    invalidate_policy_cache();
    if (!fForeground) {
        bool cleared_by_session = false;
        if (composition_ && thread_mgr_) {
            ITfDocumentMgr* doc = nullptr;
            if (SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc) {
                ITfContext* top_ctx = nullptr;
                if (SUCCEEDED(doc->GetTop(&top_ctx)) && top_ctx) {
                    lotus::win::TsfIpcResponse end_resp{};
                    end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
                    if (SUCCEEDED(apply_edit_session(top_ctx, end_resp, true))) {
                        cleared_by_session = true;
                    }
                    top_ctx->Release();
                }
                doc->Release();
            }
        }
        if (!cleared_by_session) {
            clear_active_composition_ref();
        }
        notify_reset_to_host(nullptr, true);
    } else {
        ITfContext* top_ctx = nullptr;
        if (thread_mgr_) {
            if (display_attr_atom_ == TF_INVALID_GUIDATOM) {
                ITfCategoryMgr* cat_mgr = nullptr;
                if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr,
                                               reinterpret_cast<void**>(&cat_mgr))) && cat_mgr) {
                    cat_mgr->RegisterGUID(GUID_LotusKeyTsfDisplayAttr, &display_attr_atom_);
                    cat_mgr->Release();
                }
            }

            ITfDocumentMgr* doc = nullptr;
            if (SUCCEEDED(thread_mgr_->GetFocus(&doc)) && doc) {
                doc->GetTop(&top_ctx);
                doc->Release();
            }
        }
        notify_focus_state(top_ctx, true);
        if (top_ctx) top_ctx->Release();
    }
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    ComSelfGuard self_guard(static_cast<ITfTextInputProcessorEx*>(this));

    if (is_pure_modifier_or_injected_vk(wParam)) {
        return S_OK;
    }

    uint32_t fast_use_ime = 1u;
    uint32_t fast_enabled = 1u;
    uint32_t fast_gen = 0u;
    const bool have_fast_state = !composition_ && ipc_client_.read_fast_state(fast_use_ime, fast_enabled, fast_gen);
    if (have_fast_state && fast_use_ime == 0u) {
        *pfEaten = FALSE;
        return S_OK;
    }

    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_KEY_TEST;
    req.vk_code = static_cast<uint32_t>(wParam);
    req.scan_code = static_cast<uint32_t>((lParam >> 16) & 0xFF);
    req.flags = lotus::win::TSF_IPC_FLAG_FOCUSED;
    req.timestamp_ms = static_cast<uint64_t>(GetTickCount64());
    populate_request_context(pic, req);

    if (have_fast_state && fast_gen != 0u &&
        has_neg_policy_cache_ &&
        cached_neg_hwnd_low32_ == req.hwnd_low32 &&
        cached_neg_config_gen_ == fast_gen &&
        wcscmp(cached_neg_focus_class_, req.focus_class) == 0) {
        *pfEaten = FALSE;
        return S_OK;
    }

    populate_modifiers(req);

    lotus::win::TsfIpcResponse resp{};
    if (!ipc_client_.send_request(req, resp)) {
        if (composition_) {
            lotus::win::TsfIpcResponse end_resp{};
            end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            apply_edit_session(pic, end_resp, true);
        }
        *pfEaten = FALSE;
        return S_OK;
    }

    if (!resp.policy_active) {
        if (fast_gen != 0u) {
            has_neg_policy_cache_ = true;
            cached_neg_hwnd_low32_ = req.hwnd_low32;
            cached_neg_config_gen_ = fast_gen;
            lotus::win::tsf_copy_wstr(
                cached_neg_focus_class_,
                sizeof(cached_neg_focus_class_) / sizeof(cached_neg_focus_class_[0]),
                req.focus_class
            );
        }
        if (composition_) {
            lotus::win::TsfIpcResponse end_resp{};
            end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            apply_edit_session(pic, end_resp, true);
            notify_reset_to_host(pic, false);
        }
        *pfEaten = FALSE;
        return S_OK;
    }
    has_neg_policy_cache_ = false;

    if (resp.action == lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH && composition_) {
        apply_edit_session(pic, resp, true);
        *pfEaten = FALSE;
        return S_OK;
    }

    *pfEaten = (resp.consumed != 0) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    (void)pic;
    (void)wParam;
    (void)lParam;
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    ComSelfGuard self_guard(static_cast<ITfTextInputProcessorEx*>(this));

    if (is_pure_modifier_or_injected_vk(wParam)) {
        return S_OK;
    }

    uint32_t fast_use_ime = 1u;
    uint32_t fast_enabled = 1u;
    uint32_t fast_gen = 0u;
    if (!composition_ && ipc_client_.read_fast_state(fast_use_ime, fast_enabled, fast_gen) && fast_use_ime == 0u) {
        *pfEaten = FALSE;
        return S_OK;
    }

    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_KEY_DOWN;
    req.vk_code = static_cast<uint32_t>(wParam);
    req.scan_code = static_cast<uint32_t>((lParam >> 16) & 0xFF);
    req.flags = lotus::win::TSF_IPC_FLAG_FOCUSED;
    req.timestamp_ms = static_cast<uint64_t>(GetTickCount64());
    populate_modifiers(req);
    populate_request_context(pic, req);

    lotus::win::TsfIpcResponse resp{};
    if (!ipc_client_.send_request(req, resp)) {
        if (composition_) {
            lotus::win::TsfIpcResponse end_resp{};
            end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            apply_edit_session(pic, end_resp, true);
        }
        *pfEaten = FALSE;
        return S_OK;
    }

    if (!resp.policy_active || resp.consumed == 0) {
        if (resp.action == lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH && composition_) {
            apply_edit_session(pic, resp, true);
        }
        *pfEaten = FALSE;
        return S_OK;
    }

    if (pic && resp.action != lotus::win::TSF_IPC_ACTION_PASSTHROUGH) {
        apply_edit_session(pic, resp, true);
    }

    *pfEaten = TRUE;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    (void)pic;
    (void)wParam;
    (void)lParam;
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) {
    (void)pic;
    (void)rguid;
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) {
    (void)ecWrite;
    if (!pComposition || pComposition == composition_) {
        clear_active_composition_ref();
        notify_reset_to_host(nullptr, false);
    }
    return S_OK;
}

namespace {

class LotusKeyDisplayAttributeInfo final : public ITfDisplayAttributeInfo {
public:
    LotusKeyDisplayAttributeInfo() { dll_add_ref(); }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_INVALIDARG;
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDisplayAttributeInfo)) {
            *ppvObject = static_cast<ITfDisplayAttributeInfo*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
    }
    STDMETHODIMP_(ULONG) Release() override {
        LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (next == 0) delete this;
        return static_cast<ULONG>(next);
    }
    STDMETHODIMP GetGUID(GUID* pguid) override {
        if (!pguid) return E_INVALIDARG;
        *pguid = GUID_LotusKeyTsfDisplayAttr;
        return S_OK;
    }
    STDMETHODIMP GetDescription(BSTR* pbstrDesc) override {
        if (!pbstrDesc) return E_INVALIDARG;
        *pbstrDesc = SysAllocString(L"LotusKey Input");
        return *pbstrDesc ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* pda) override {
        if (!pda) return E_INVALIDARG;
        *pda = attr_;
        return S_OK;
    }
    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE* pda) override {
        if (!pda) return E_INVALIDARG;
        attr_ = *pda;
        return S_OK;
    }
    STDMETHODIMP Reset() override {
        attr_ = default_attr();
        return S_OK;
    }

private:
    ~LotusKeyDisplayAttributeInfo() { dll_release(); }
    static TF_DISPLAYATTRIBUTE default_attr() {
        TF_DISPLAYATTRIBUTE da{};
        da.crText.type = TF_CT_NONE;
        da.crBk.type = TF_CT_NONE;
        da.lsStyle = TF_LS_SOLID;
        da.fBoldLine = FALSE;
        da.crLine.type = TF_CT_NONE;
        da.bAttr = TF_ATTR_INPUT;
        return da;
    }
    std::atomic<LONG> ref_count_{ 1 };
    TF_DISPLAYATTRIBUTE attr_ = default_attr();
};

class LotusKeyEnumDisplayAttributeInfo final : public IEnumTfDisplayAttributeInfo {
public:
    LotusKeyEnumDisplayAttributeInfo() { dll_add_ref(); }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_INVALIDARG;
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumTfDisplayAttributeInfo)) {
            *ppvObject = static_cast<IEnumTfDisplayAttributeInfo*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
    }
    STDMETHODIMP_(ULONG) Release() override {
        LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (next == 0) delete this;
        return static_cast<ULONG>(next);
    }
    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo** ppEnum) override {
        if (!ppEnum) return E_INVALIDARG;
        auto* clone = new (std::nothrow) LotusKeyEnumDisplayAttributeInfo();
        if (!clone) return E_OUTOFMEMORY;
        clone->index_ = index_;
        *ppEnum = clone;
        return S_OK;
    }
    STDMETHODIMP Next(ULONG ulCount, ITfDisplayAttributeInfo** rgInfo, ULONG* pcFetched) override {
        if (!rgInfo) return E_INVALIDARG;
        ULONG fetched = 0;
        if (ulCount > 0 && index_ == 0) {
            auto* info = new (std::nothrow) LotusKeyDisplayAttributeInfo();
            if (!info) return E_OUTOFMEMORY;
            rgInfo[0] = info;
            index_ = 1;
            fetched = 1;
        }
        if (pcFetched) *pcFetched = fetched;
        return (fetched == ulCount) ? S_OK : S_FALSE;
    }
    STDMETHODIMP Reset() override {
        index_ = 0;
        return S_OK;
    }
    STDMETHODIMP Skip(ULONG ulCount) override {
        if (ulCount > 0 && index_ == 0) {
            index_ = 1;
            return (ulCount == 1) ? S_OK : S_FALSE;
        }
        return (ulCount == 0) ? S_OK : S_FALSE;
    }

private:
    ~LotusKeyEnumDisplayAttributeInfo() { dll_release(); }
    std::atomic<LONG> ref_count_{ 1 };
    ULONG index_ = 0;
};

} // namespace

STDMETHODIMP LotusKeyTsfTip::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) {
    if (!ppEnum) return E_INVALIDARG;
    auto* en = new (std::nothrow) LotusKeyEnumDisplayAttributeInfo();
    if (!en) return E_OUTOFMEMORY;
    *ppEnum = en;
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) {
    if (!ppInfo) return E_INVALIDARG;
    *ppInfo = nullptr;
    if (!IsEqualGUID(guid, GUID_LotusKeyTsfDisplayAttr)) {
        return E_INVALIDARG;
    }
    if (!display_attr_info_) {
        display_attr_info_ = new (std::nothrow) LotusKeyDisplayAttributeInfo();
        if (!display_attr_info_) return E_OUTOFMEMORY;
    }
    display_attr_info_->AddRef();
    *ppInfo = display_attr_info_;
    return S_OK;
}

// ============================================================================
// LotusKeyEditSession
// ============================================================================

LotusKeyEditSession::LotusKeyEditSession(
    LotusKeyTsfTip* tip,
    ITfContext* context,
    const lotus::win::TsfIpcResponse& resp
) : tip_(tip), context_(context), target_comp_(tip ? tip->active_composition() : nullptr), resp_(resp) {
    dll_add_ref();
    if (tip_) tip_->AddRef();
    if (context_) context_->AddRef();
    if (target_comp_) target_comp_->AddRef();
}

LotusKeyEditSession::~LotusKeyEditSession() {
    if (target_comp_) {
        target_comp_->Release();
        target_comp_ = nullptr;
    }
    if (context_) {
        context_->Release();
        context_ = nullptr;
    }
    if (tip_) {
        tip_->Release();
        tip_ = nullptr;
    }
    dll_release();
}

STDMETHODIMP LotusKeyEditSession::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_INVALIDARG;
    *ppvObject = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
        *ppvObject = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) LotusKeyEditSession::AddRef() {
    return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
}

STDMETHODIMP_(ULONG) LotusKeyEditSession::Release() {
    LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return static_cast<ULONG>(next);
}

STDMETHODIMP LotusKeyEditSession::DoEditSession(TfEditCookie ec) {
    if (!tip_ || !context_) {
        return E_FAIL;
    }
    const bool is_cleanup_session =
        (target_comp_ != nullptr &&
         (resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT ||
          resp_.action == lotus::win::TSF_IPC_ACTION_CANCEL_END ||
          resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH));
    if (!tip_->is_activated() && !is_cleanup_session) {
        return E_FAIL;
    }

    // Defense-in-depth clamp on IPC lengths (protects host process memory even from tampered shared memory)
    lotus::win::sanitize_tsf_response(resp_);

    auto acquire_selection_range = [&](ITfRange** out_range) -> bool {
        if (!out_range) return false;
        *out_range = nullptr;

        TF_SELECTION sel{};
        ULONG fetched = 0;
        if (SUCCEEDED(context_->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) &&
            fetched == 1 && sel.range) {
            *out_range = sel.range;
            return true;
        }

        ITfInsertAtSelection* ias = nullptr;
        if (SUCCEEDED(context_->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&ias))) && ias) {
            HRESULT hr = ias->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, out_range);
            ias->Release();
            if (SUCCEEDED(hr) && *out_range) {
                return true;
            }
        }
        return false;
    };

    if (resp_.action == lotus::win::TSF_IPC_ACTION_UPDATE_COMPOSING) {
        const wchar_t* text = resp_.composing_utf16;
        LONG text_len = static_cast<LONG>(resp_.composing_len);

        ITfComposition* comp = tip_->active_composition();
        if (!comp) {
            ITfRange* start_range = nullptr;
            if (!acquire_selection_range(&start_range) || !start_range) {
                return E_FAIL;
            }

            ITfContextComposition* cc = nullptr;
            if (SUCCEEDED(context_->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void**>(&cc))) && cc) {
                ITfComposition* new_comp = nullptr;
                HRESULT hr = cc->StartComposition(
                    ec,
                    start_range,
                    static_cast<ITfCompositionSink*>(tip_),
                    &new_comp
                );
                cc->Release();
                if (SUCCEEDED(hr) && new_comp) {
                    tip_->set_active_composition(new_comp);
                    new_comp->Release();
                    comp = tip_->active_composition();
                }
            }
            start_range->Release();
        }

        if (!comp) {
            return E_FAIL;
        }

        ITfRange* comp_range = nullptr;
        if (SUCCEEDED(comp->GetRange(&comp_range)) && comp_range) {
            comp_range->SetText(ec, 0, text, text_len);
            if (tip_->display_attr_atom() != TF_INVALID_GUIDATOM) {
                ITfProperty* attr_prop = nullptr;
                if (SUCCEEDED(context_->GetProperty(GUID_PROP_ATTRIBUTE, &attr_prop)) && attr_prop) {
                    VARIANT var;
                    VariantInit(&var);
                    var.vt = VT_I4;
                    var.lVal = static_cast<LONG>(tip_->display_attr_atom());
                    attr_prop->SetValue(ec, comp_range, &var);
                    VariantClear(&var);
                    attr_prop->Release();
                }
            }
            set_caret_at_end(context_, ec, comp_range);
            comp_range->Release();
        }
        return S_OK;
    }

    if (resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT ||
        resp_.action == lotus::win::TSF_IPC_ACTION_CANCEL_END ||
        resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH) {
        const wchar_t* commit_text = resp_.commit_utf16;
        LONG commit_len = static_cast<LONG>(resp_.commit_len);

        ITfComposition* comp = target_comp_ ? target_comp_ : tip_->active_composition();
        if (comp) {
            ITfRange* comp_range = nullptr;
            if (SUCCEEDED(comp->GetRange(&comp_range)) && comp_range) {
                if (resp_.action != lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH || commit_len > 0) {
                    comp_range->SetText(ec, 0, commit_text, commit_len);
                }
                ITfProperty* attr_prop = nullptr;
                if (SUCCEEDED(context_->GetProperty(GUID_PROP_ATTRIBUTE, &attr_prop)) && attr_prop) {
                    attr_prop->Clear(ec, comp_range);
                    attr_prop->Release();
                }
                set_caret_at_end(context_, ec, comp_range);
                comp_range->Release();
            }
            comp->EndComposition(ec);
            if (comp == tip_->active_composition()) {
                tip_->clear_active_composition_ref();
            }
        } else if (commit_len > 0 && resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT) {
            ITfRange* ins_range = nullptr;
            if (acquire_selection_range(&ins_range) && ins_range) {
                bool safe_to_replace = true;
                if (resp_.replace_before_chars > 0) {
                    const LONG want_chars = static_cast<LONG>(resp_.replace_before_chars);
                    LONG shifted = 0;
                    if (want_chars <= 0 || want_chars >= 256 ||
                        FAILED(ins_range->ShiftStart(ec, -want_chars, &shifted, nullptr)) ||
                        shifted != -want_chars) {
                        safe_to_replace = false;
                    } else {
                        wchar_t check_buf[256]{};
                        ULONG got = 0;
                        if (FAILED(ins_range->GetText(ec, 0, check_buf, static_cast<ULONG>(want_chars), &got)) ||
                            got != static_cast<ULONG>(want_chars)) {
                            safe_to_replace = false;
                        } else {
                            for (ULONG ci = 0; ci < got; ++ci) {
                                wchar_t ch = check_buf[ci];
                                if (ch < 0x20 || ch == L' ' || ch == L'\t') {
                                    safe_to_replace = false;
                                    break;
                                }
                            }
                        }
                    }
                    if (!safe_to_replace) {
                        ins_range->Collapse(ec, TF_ANCHOR_END);
                    }
                }
                if (safe_to_replace || resp_.replace_before_chars == 0) {
                    ins_range->SetText(ec, 0, commit_text, commit_len);
                    set_caret_at_end(context_, ec, ins_range);
                } else if (commit_len > 0) {
                    // Caret moved/deleted: append only the trailing delimiter char (e.g. Space) without duplicating the macro
                    ins_range->SetText(ec, 0, commit_text + (commit_len - 1), 1);
                    set_caret_at_end(context_, ec, ins_range);
                }
                ins_range->Release();
            }
        }
        return S_OK;
    }

    return S_OK;
}

// ============================================================================
// LotusKeyClassFactory
// ============================================================================

LotusKeyClassFactory::LotusKeyClassFactory() {
    dll_add_ref();
}

LotusKeyClassFactory::~LotusKeyClassFactory() {
    dll_release();
}

STDMETHODIMP LotusKeyClassFactory::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_INVALIDARG;
    *ppvObject = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
        *ppvObject = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) LotusKeyClassFactory::AddRef() {
    return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
}

STDMETHODIMP_(ULONG) LotusKeyClassFactory::Release() {
    LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return static_cast<ULONG>(next);
}

STDMETHODIMP LotusKeyClassFactory::CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_INVALIDARG;
    *ppvObject = nullptr;
    if (pUnkOuter != nullptr) {
        return CLASS_E_NOAGGREGATION;
    }

    auto* tip = new (std::nothrow) LotusKeyTsfTip();
    if (!tip) {
        return E_OUTOFMEMORY;
    }

    HRESULT hr = tip->QueryInterface(riid, ppvObject);
    tip->Release();
    return hr;
}

STDMETHODIMP LotusKeyClassFactory::LockServer(BOOL fLock) {
    if (fLock) {
        dll_add_ref();
    } else {
        dll_release();
    }
    return S_OK;
}

} // namespace lotus::tsf
