#include "tsf_tip.h"

#include <cstring>
#include <new>

namespace lotus::tsf {

namespace {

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
        HWND root_hwnd = GetAncestor(ctx_hwnd, GA_ROOT);
        if (!root_hwnd) root_hwnd = ctx_hwnd;
        GetClassNameW(root_hwnd, req.window_class, static_cast<int>(sizeof(req.window_class) / sizeof(req.window_class[0])));
    } else {
        req.hwnd_low32 = 0;
        req.focus_class[0] = L'\0';
        req.window_class[0] = L'\0';
    }

    if (composition_) {
        req.flags |= lotus::win::TSF_IPC_FLAG_COMPOSING_ACTIVE;
    }
}

void LotusKeyTsfTip::populate_modifiers(lotus::win::TsfIpcRequest& req) const {
    uint32_t mods = 0;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_SHIFT;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_CTRL;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods |= lotus::win::TSF_IPC_MOD_ALT;
    if (((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0)) {
        mods |= lotus::win::TSF_IPC_MOD_WIN;
    }
    if ((GetKeyState(VK_CAPITAL) & 0x0001) != 0) mods |= lotus::win::TSF_IPC_MOD_CAPSLOCK;
    req.modifiers = mods;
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
    clear_active_composition_ref();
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
    (void)pdimPrevFocus;

    if (composition_) {
        clear_active_composition_ref();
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
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnPopContext(ITfContext* pic) {
    if (composition_) {
        clear_active_composition_ref();
        notify_reset_to_host(pic, false);
    }
    return S_OK;
}

STDMETHODIMP LotusKeyTsfTip::OnSetFocus(BOOL fForeground) {
    if (!fForeground) {
        clear_active_composition_ref();
        notify_reset_to_host(nullptr, true);
    } else {
        ITfContext* top_ctx = nullptr;
        if (thread_mgr_) {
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

    if (is_pure_modifier_or_injected_vk(wParam)) {
        return S_OK;
    }

    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_KEY_TEST;
    req.vk_code = static_cast<uint32_t>(wParam);
    req.scan_code = static_cast<uint32_t>((lParam >> 16) & 0xFF);
    req.flags = lotus::win::TSF_IPC_FLAG_FOCUSED;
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

    if (!resp.policy_active) {
        if (composition_) {
            lotus::win::TsfIpcResponse end_resp{};
            end_resp.action = lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH;
            apply_edit_session(pic, end_resp, true);
        }
        *pfEaten = FALSE;
        return S_OK;
    }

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

    if (is_pure_modifier_or_injected_vk(wParam)) {
        return S_OK;
    }

    lotus::win::TsfIpcRequest req{};
    req.op = lotus::win::TSF_IPC_KEY_DOWN;
    req.vk_code = static_cast<uint32_t>(wParam);
    req.scan_code = static_cast<uint32_t>((lParam >> 16) & 0xFF);
    req.flags = lotus::win::TSF_IPC_FLAG_FOCUSED;
    populate_modifiers(req);
    populate_request_context(pic, req);

    lotus::win::TsfIpcResponse resp{};
    if (!ipc_client_.send_request(req, resp)) {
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
        apply_edit_session(pic, resp, false);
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

// ============================================================================
// LotusKeyEditSession
// ============================================================================

LotusKeyEditSession::LotusKeyEditSession(
    LotusKeyTsfTip* tip,
    ITfContext* context,
    const lotus::win::TsfIpcResponse& resp
) : tip_(tip), context_(context), resp_(resp) {
    dll_add_ref();
    if (tip_) tip_->AddRef();
    if (context_) context_->AddRef();
}

LotusKeyEditSession::~LotusKeyEditSession() {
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
    if (!tip_ || !context_ || !tip_->is_activated()) {
        return E_FAIL;
    }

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
            // Clear any currently selected text before starting composition
            start_range->SetText(ec, 0, L"", 0);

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

        ITfComposition* comp = tip_->active_composition();
        if (comp) {
            ITfRange* comp_range = nullptr;
            if (SUCCEEDED(comp->GetRange(&comp_range)) && comp_range) {
                if (resp_.action != lotus::win::TSF_IPC_ACTION_COMMIT_AND_PASSTHROUGH || commit_len > 0) {
                    comp_range->SetText(ec, 0, commit_text, commit_len);
                }
                set_caret_at_end(context_, ec, comp_range);
                comp_range->Release();
            }
            comp->EndComposition(ec);
            tip_->clear_active_composition_ref();
        } else if (commit_len > 0 && resp_.action == lotus::win::TSF_IPC_ACTION_COMMIT) {
            ITfRange* ins_range = nullptr;
            if (acquire_selection_range(&ins_range) && ins_range) {
                ins_range->SetText(ec, 0, commit_text, commit_len);
                set_caret_at_end(context_, ec, ins_range);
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
