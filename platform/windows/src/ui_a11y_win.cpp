#include "ui_a11y_win.h"

#include <objbase.h>
#include <oleauto.h>

#include <new>
#include <utility>

namespace lotus::win {

namespace {

HRESULT alloc_bstr_copy(const std::wstring& s, BSTR* out) {
    if (!out) return E_INVALIDARG;
    *out = SysAllocStringLen(s.data(), static_cast<UINT>(s.size()));
    return *out ? S_OK : E_OUTOFMEMORY;
}

} // namespace

LotusAccessibleProvider::LotusAccessibleProvider(HWND hwnd, AccessibleWindowHost host)
    : hwnd_(hwnd), host_(std::move(host)) {}

LotusAccessibleProvider::~LotusAccessibleProvider() {
    if (std_acc_) {
        std_acc_->Release();
        std_acc_ = nullptr;
    }
}

void LotusAccessibleProvider::update_host(AccessibleWindowHost host) {
    if (detached_.load(std::memory_order_acquire)) {
        return;
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (!detached_.load(std::memory_order_acquire)) {
        host_ = std::move(host);
    }
}

void LotusAccessibleProvider::detach() {
    if (detached_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    hwnd_.store(nullptr, std::memory_order_release);
    IAccessible* old_std = nullptr;
    {
        std::lock_guard<std::mutex> lock(mu_);
        host_.on_do_default_action = nullptr;
        host_.items.clear();
        old_std = std_acc_;
        std_acc_ = nullptr;
    }
    if (old_std) {
        old_std->Release();
    }
    CoDisconnectObject(static_cast<IAccessible*>(this), 0);
}

bool LotusAccessibleProvider::is_live_window(HWND* out_hwnd) const {
    if (detached_.load(std::memory_order_acquire)) {
        return false;
    }
    HWND hw = hwnd_.load(std::memory_order_acquire);
    if (!hw || !IsWindow(hw)) {
        return false;
    }
    if (out_hwnd) {
        *out_hwnd = hw;
    }
    return true;
}

IAccessible* LotusAccessibleProvider::std_acc() {
    HWND hw = nullptr;
    if (!is_live_window(&hw)) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (detached_.load(std::memory_order_acquire)) {
        return nullptr;
    }
    if (!std_acc_) {
        CreateStdAccessibleObject(hw, OBJID_CLIENT, IID_IAccessible, reinterpret_cast<void**>(&std_acc_));
    }
    if (std_acc_) {
        std_acc_->AddRef();
    }
    return std_acc_;
}

const AccessibleItemInfo* LotusAccessibleProvider::item_for_var(
    const VARIANT& varChild,
    const AccessibleWindowHost& snap,
    int* out_zero_idx
) const {
    if (varChild.vt != VT_I4) return nullptr;
    LONG id = varChild.lVal;
    if (id <= 0) return nullptr;
    size_t idx = static_cast<size_t>(id - 1);
    if (idx >= snap.items.size()) return nullptr;
    if (out_zero_idx) *out_zero_idx = static_cast<int>(idx);
    return &snap.items[idx];
}

STDMETHODIMP LotusAccessibleProvider::QueryInterface(REFIID riid, void** ppvObject) {
    if (!ppvObject) return E_INVALIDARG;
    *ppvObject = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, IID_IAccessible)) {
        *ppvObject = static_cast<IAccessible*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) LotusAccessibleProvider::AddRef() {
    return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
}

STDMETHODIMP_(ULONG) LotusAccessibleProvider::Release() {
    LONG next = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
        delete this;
    }
    return static_cast<ULONG>(next);
}

STDMETHODIMP LotusAccessibleProvider::GetTypeInfoCount(UINT* pctinfo) {
    if (pctinfo) *pctinfo = 0;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::GetTypeInfo(UINT iTInfo, LCID lcid, ITypeInfo** ppTInfo) {
    (void)iTInfo;
    (void)lcid;
    if (ppTInfo) *ppTInfo = nullptr;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::GetIDsOfNames(REFIID riid, LPOLESTR* rgszNames, UINT cNames, LCID lcid, DISPID* rgDispId) {
    (void)riid;
    (void)rgszNames;
    (void)cNames;
    (void)lcid;
    (void)rgDispId;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::Invoke(
    DISPID dispIdMember,
    REFIID riid,
    LCID lcid,
    WORD wFlags,
    DISPPARAMS* pDispParams,
    VARIANT* pVarResult,
    EXCEPINFO* pExcepInfo,
    UINT* puArgErr
) {
    (void)dispIdMember;
    (void)riid;
    (void)lcid;
    (void)wFlags;
    (void)pDispParams;
    (void)pVarResult;
    (void)pExcepInfo;
    (void)puArgErr;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::get_accParent(IDispatch** ppdispParent) {
    if (!ppdispParent) return E_INVALIDARG;
    *ppdispParent = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (IAccessible* s = std_acc()) {
        HRESULT hr = s->get_accParent(ppdispParent);
        s->Release();
        return hr;
    }
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accChildCount(LONG* pcountChildren) {
    if (!pcountChildren) return E_INVALIDARG;
    *pcountChildren = 0;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    std::lock_guard<std::mutex> lock(mu_);
    *pcountChildren = static_cast<LONG>(host_.items.size());
    return S_OK;
}

STDMETHODIMP LotusAccessibleProvider::get_accChild(VARIANT varChild, IDispatch** ppdispChild) {
    if (!ppdispChild) return E_INVALIDARG;
    *ppdispChild = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) {
        return E_INVALIDARG;
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (item_for_var(varChild, host_) != nullptr) {
        return S_FALSE; // Simple element handled by this provider
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::get_accName(VARIANT varChild, BSTR* pszName) {
    if (!pszName) return E_INVALIDARG;
    *pszName = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) {
        std::wstring win_name;
        {
            std::lock_guard<std::mutex> lock(mu_);
            win_name = host_.window_name;
        }
        if (!win_name.empty()) {
            return alloc_bstr_copy(win_name, pszName);
        }
        if (IAccessible* s = std_acc()) {
            HRESULT hr = s->get_accName(varChild, pszName);
            s->Release();
            return hr;
        }
        return alloc_bstr_copy(L"Lotus Key", pszName);
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (const AccessibleItemInfo* it = item_for_var(varChild, host_)) {
        return alloc_bstr_copy(it->name, pszName);
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::get_accValue(VARIANT varChild, BSTR* pszValue) {
    if (!pszValue) return E_INVALIDARG;
    *pszValue = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) return S_FALSE;
    std::lock_guard<std::mutex> lock(mu_);
    if (const AccessibleItemInfo* it = item_for_var(varChild, host_)) {
        if (it->value.empty()) return S_FALSE;
        return alloc_bstr_copy(it->value, pszValue);
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::get_accDescription(VARIANT varChild, BSTR* pszDescription) {
    if (!pszDescription) return E_INVALIDARG;
    *pszDescription = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accRole(VARIANT varChild, VARIANT* pvarRole) {
    if (!pvarRole) return E_INVALIDARG;
    VariantInit(pvarRole);
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) {
        pvarRole->vt = VT_I4;
        pvarRole->lVal = ROLE_SYSTEM_CLIENT;
        return S_OK;
    }
    std::lock_guard<std::mutex> lock(mu_);
    if (const AccessibleItemInfo* it = item_for_var(varChild, host_)) {
        pvarRole->vt = VT_I4;
        pvarRole->lVal = it->role;
        return S_OK;
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::get_accState(VARIANT varChild, VARIANT* pvarState) {
    if (!pvarState) return E_INVALIDARG;
    VariantInit(pvarState);
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) {
        if (IAccessible* s = std_acc()) {
            HRESULT hr = s->get_accState(varChild, pvarState);
            s->Release();
            return hr;
        }
        pvarState->vt = VT_I4;
        pvarState->lVal = STATE_SYSTEM_FOCUSABLE;
        return S_OK;
    }
    std::lock_guard<std::mutex> lock(mu_);
    int idx = -1;
    if (const AccessibleItemInfo* it = item_for_var(varChild, host_, &idx)) {
        DWORD st = it->state;
        if (idx == host_.focused_child_index) {
            st |= STATE_SYSTEM_FOCUSED;
        }
        pvarState->vt = VT_I4;
        pvarState->lVal = static_cast<LONG>(st);
        return S_OK;
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::get_accHelp(VARIANT varChild, BSTR* pszHelp) {
    (void)varChild;
    if (!pszHelp) return E_INVALIDARG;
    *pszHelp = nullptr;
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accHelpTopic(BSTR* pszHelpFile, VARIANT varChild, LONG* pidTopic) {
    (void)varChild;
    if (pszHelpFile) *pszHelpFile = nullptr;
    if (pidTopic) *pidTopic = 0;
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accKeyboardShortcut(VARIANT varChild, BSTR* pszKeyboardShortcut) {
    (void)varChild;
    if (!pszKeyboardShortcut) return E_INVALIDARG;
    *pszKeyboardShortcut = nullptr;
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accFocus(VARIANT* pvarChild) {
    if (!pvarChild) return E_INVALIDARG;
    VariantInit(pvarChild);
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (host_.focused_child_index >= 0 &&
            static_cast<size_t>(host_.focused_child_index) < host_.items.size()) {
            pvarChild->vt = VT_I4;
            pvarChild->lVal = static_cast<LONG>(host_.focused_child_index + 1);
            return S_OK;
        }
    }
    if (IAccessible* s = std_acc()) {
        HRESULT hr = s->get_accFocus(pvarChild);
        s->Release();
        return hr;
    }
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accSelection(VARIANT* pvarChildren) {
    if (!pvarChildren) return E_INVALIDARG;
    VariantInit(pvarChildren);
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::get_accDefaultAction(VARIANT varChild, BSTR* pszDefaultAction) {
    if (!pszDefaultAction) return E_INVALIDARG;
    *pszDefaultAction = nullptr;
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) return S_FALSE;
    std::lock_guard<std::mutex> lock(mu_);
    if (const AccessibleItemInfo* it = item_for_var(varChild, host_)) {
        if (!it->has_default_action || (it->state & STATE_SYSTEM_UNAVAILABLE) != 0u) {
            return S_FALSE;
        }
        return alloc_bstr_copy(L"Press", pszDefaultAction);
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::accSelect(LONG flagsSelect, VARIANT varChild) {
    (void)flagsSelect;
    (void)varChild;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::accLocation(
    LONG* pxLeft,
    LONG* pyTop,
    LONG* pcxWidth,
    LONG* pcyHeight,
    VARIANT varChild
) {
    if (!pxLeft || !pyTop || !pcxWidth || !pcyHeight) return E_INVALIDARG;
    *pxLeft = 0;
    *pyTop = 0;
    *pcxWidth = 0;
    *pcyHeight = 0;
    HWND hw = nullptr;
    if (!is_live_window(&hw)) return CO_E_OBJNOTCONNECTED;
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    if (varChild.lVal == CHILDID_SELF) {
        if (IAccessible* s = std_acc()) {
            HRESULT hr = s->accLocation(pxLeft, pyTop, pcxWidth, pcyHeight, varChild);
            s->Release();
            return hr;
        }
        RECT wr{};
        if (GetWindowRect(hw, &wr)) {
            *pxLeft = wr.left;
            *pyTop = wr.top;
            *pcxWidth = wr.right - wr.left;
            *pcyHeight = wr.bottom - wr.top;
            return S_OK;
        }
        return S_FALSE;
    }
    RECT item_rc{};
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (const AccessibleItemInfo* it = item_for_var(varChild, host_)) {
            item_rc = it->client_rect;
            found = true;
        }
    }
    if (found) {
        POINT tl{ item_rc.left, item_rc.top };
        ClientToScreen(hw, &tl);
        *pxLeft = tl.x;
        *pyTop = tl.y;
        *pcxWidth = item_rc.right - item_rc.left;
        *pcyHeight = item_rc.bottom - item_rc.top;
        return S_OK;
    }
    return E_INVALIDARG;
}

STDMETHODIMP LotusAccessibleProvider::accNavigate(LONG navDir, VARIANT varStart, VARIANT* pvarEndUpAt) {
    if (!pvarEndUpAt) return E_INVALIDARG;
    VariantInit(pvarEndUpAt);
    if (!is_live_window()) return CO_E_OBJNOTCONNECTED;
    if (varStart.vt != VT_I4) return E_INVALIDARG;
    LONG total = 0;
    {
        std::lock_guard<std::mutex> lock(mu_);
        total = static_cast<LONG>(host_.items.size());
    }
    if (total <= 0) return S_FALSE;

    if (varStart.lVal == CHILDID_SELF) {
        if (navDir == NAVDIR_FIRSTCHILD) {
            pvarEndUpAt->vt = VT_I4;
            pvarEndUpAt->lVal = 1;
            return S_OK;
        }
        if (navDir == NAVDIR_LASTCHILD) {
            pvarEndUpAt->vt = VT_I4;
            pvarEndUpAt->lVal = total;
            return S_OK;
        }
        if (IAccessible* s = std_acc()) {
            HRESULT hr = s->accNavigate(navDir, varStart, pvarEndUpAt);
            s->Release();
            return hr;
        }
        return S_FALSE;
    }

    LONG id = varStart.lVal;
    if (id < 1 || id > total) return E_INVALIDARG;
    if (navDir == NAVDIR_NEXT && id < total) {
        pvarEndUpAt->vt = VT_I4;
        pvarEndUpAt->lVal = id + 1;
        return S_OK;
    }
    if (navDir == NAVDIR_PREVIOUS && id > 1) {
        pvarEndUpAt->vt = VT_I4;
        pvarEndUpAt->lVal = id - 1;
        return S_OK;
    }
    return S_FALSE;
}

STDMETHODIMP LotusAccessibleProvider::accHitTest(LONG xLeft, LONG yTop, VARIANT* pvarChild) {
    if (!pvarChild) return E_INVALIDARG;
    VariantInit(pvarChild);
    HWND hw = nullptr;
    if (!is_live_window(&hw)) return CO_E_OBJNOTCONNECTED;
    POINT pt{ xLeft, yTop };
    ScreenToClient(hw, &pt);
    {
        std::lock_guard<std::mutex> lock(mu_);
        for (size_t i = 0; i < host_.items.size(); ++i) {
            const RECT& rc = host_.items[i].client_rect;
            if (pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom) {
                pvarChild->vt = VT_I4;
                pvarChild->lVal = static_cast<LONG>(i + 1);
                return S_OK;
            }
        }
    }
    pvarChild->vt = VT_I4;
    pvarChild->lVal = CHILDID_SELF;
    return S_OK;
}

STDMETHODIMP LotusAccessibleProvider::accDoDefaultAction(VARIANT varChild) {
    if (varChild.vt != VT_I4) return E_INVALIDARG;
    HWND hw = nullptr;
    if (!is_live_window(&hw) || !IsWindowVisible(hw)) {
        return CO_E_OBJNOTCONNECTED;
    }
    std::function<void(int)> action_cb;
    int idx = -1;
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (detached_.load(std::memory_order_acquire)) {
            return CO_E_OBJNOTCONNECTED;
        }
        const AccessibleItemInfo* it = item_for_var(varChild, host_, &idx);
        if (!it) return E_INVALIDARG;
        if (!it->has_default_action || (it->state & STATE_SYSTEM_UNAVAILABLE) != 0u || !host_.on_do_default_action) {
            return S_FALSE;
        }
        action_cb = host_.on_do_default_action;
    }
    if (!is_live_window(&hw) || !IsWindowVisible(hw)) {
        return CO_E_OBJNOTCONNECTED;
    }
    action_cb(idx);
    return S_OK;
}

STDMETHODIMP LotusAccessibleProvider::put_accName(VARIANT varChild, BSTR szName) {
    (void)varChild;
    (void)szName;
    return E_NOTIMPL;
}

STDMETHODIMP LotusAccessibleProvider::put_accValue(VARIANT varChild, BSTR szValue) {
    (void)varChild;
    (void)szValue;
    return E_NOTIMPL;
}

LotusAccessibleWindowSlot::~LotusAccessibleWindowSlot() {
    detach();
}

LRESULT LotusAccessibleWindowSlot::handle_wm_getobject(
    HWND hwnd,
    WPARAM wParam,
    LPARAM lParam,
    const std::function<AccessibleWindowHost()>& build_host
) {
    if (!hwnd || !IsWindow(hwnd) || static_cast<LONG>(lParam) != OBJID_CLIENT) {
        return DefWindowProcW(hwnd, WM_GETOBJECT, wParam, lParam);
    }
    AccessibleWindowHost host = build_host ? build_host() : AccessibleWindowHost{};
    if (provider_ && !provider_->is_detached() && provider_->hwnd() == hwnd) {
        provider_->update_host(std::move(host));
    } else {
        detach();
        provider_ = new (std::nothrow) LotusAccessibleProvider(hwnd, std::move(host));
    }
    if (!provider_) {
        return 0;
    }
    return LresultFromObject(IID_IAccessible, wParam, static_cast<IAccessible*>(provider_));
}

void LotusAccessibleWindowSlot::detach() {
    if (provider_) {
        provider_->detach();
        provider_->Release();
        provider_ = nullptr;
    }
}

LRESULT handle_accessible_wm_getobject(
    HWND hwnd,
    WPARAM wParam,
    LPARAM lParam,
    const std::function<AccessibleWindowHost()>& build_host
) {
    if (!hwnd || !IsWindow(hwnd) || static_cast<LONG>(lParam) != OBJID_CLIENT) {
        return DefWindowProcW(hwnd, WM_GETOBJECT, wParam, lParam);
    }
    auto* provider = new (std::nothrow) LotusAccessibleProvider(
        hwnd,
        build_host ? build_host() : AccessibleWindowHost{}
    );
    if (!provider) {
        return 0;
    }
    LRESULT lr = LresultFromObject(IID_IAccessible, wParam, static_cast<IAccessible*>(provider));
    provider->Release();
    return lr;
}

} // namespace lotus::win
