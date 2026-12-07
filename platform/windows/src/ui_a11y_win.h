#ifndef LOTUSKEY_WIN_UI_A11Y_WIN_H
#define LOTUSKEY_WIN_UI_A11Y_WIN_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <oleacc.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace lotus::win {

/// Accessibility descriptor for a single interactive element inside a custom GDI+ window.
struct AccessibleItemInfo {
    RECT client_rect{};
    std::wstring name;
    std::wstring value;
    LONG role = ROLE_SYSTEM_PUSHBUTTON;
    DWORD state = STATE_SYSTEM_FOCUSABLE;
    bool has_default_action = true;
};

/// Snapshot of a custom GDI+ window exposed to MSAA clients via IAccessible.
struct AccessibleWindowHost {
    std::wstring window_name;
    int focused_child_index = -1; // 0-based index into `items`, or -1
    std::vector<AccessibleItemInfo> items;
    std::function<void(int item_index)> on_do_default_action;
};

/// Lightweight MSAA IAccessible provider delegating CHILDID_SELF chrome to CreateStdAccessibleObject.
class LotusAccessibleProvider final : public IAccessible {
public:
    LotusAccessibleProvider(HWND hwnd, AccessibleWindowHost host);

    void update_host(AccessibleWindowHost host);
    void detach();
    bool is_detached() const { return detached_.load(std::memory_order_acquire); }
    HWND hwnd() const { return hwnd_.load(std::memory_order_acquire); }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // IDispatch
    STDMETHODIMP GetTypeInfoCount(UINT* pctinfo) override;
    STDMETHODIMP GetTypeInfo(UINT iTInfo, LCID lcid, ITypeInfo** ppTInfo) override;
    STDMETHODIMP GetIDsOfNames(REFIID riid, LPOLESTR* rgszNames, UINT cNames, LCID lcid, DISPID* rgDispId) override;
    STDMETHODIMP Invoke(
        DISPID dispIdMember,
        REFIID riid,
        LCID lcid,
        WORD wFlags,
        DISPPARAMS* pDispParams,
        VARIANT* pVarResult,
        EXCEPINFO* pExcepInfo,
        UINT* puArgErr
    ) override;

    // IAccessible
    STDMETHODIMP get_accParent(IDispatch** ppdispParent) override;
    STDMETHODIMP get_accChildCount(LONG* pcountChildren) override;
    STDMETHODIMP get_accChild(VARIANT varChild, IDispatch** ppdispChild) override;
    STDMETHODIMP get_accName(VARIANT varChild, BSTR* pszName) override;
    STDMETHODIMP get_accValue(VARIANT varChild, BSTR* pszValue) override;
    STDMETHODIMP get_accDescription(VARIANT varChild, BSTR* pszDescription) override;
    STDMETHODIMP get_accRole(VARIANT varChild, VARIANT* pvarRole) override;
    STDMETHODIMP get_accState(VARIANT varChild, VARIANT* pvarState) override;
    STDMETHODIMP get_accHelp(VARIANT varChild, BSTR* pszHelp) override;
    STDMETHODIMP get_accHelpTopic(BSTR* pszHelpFile, VARIANT varChild, LONG* pidTopic) override;
    STDMETHODIMP get_accKeyboardShortcut(VARIANT varChild, BSTR* pszKeyboardShortcut) override;
    STDMETHODIMP get_accFocus(VARIANT* pvarChild) override;
    STDMETHODIMP get_accSelection(VARIANT* pvarChildren) override;
    STDMETHODIMP get_accDefaultAction(VARIANT varChild, BSTR* pszDefaultAction) override;
    STDMETHODIMP accSelect(LONG flagsSelect, VARIANT varChild) override;
    STDMETHODIMP accLocation(LONG* pxLeft, LONG* pyTop, LONG* pcxWidth, LONG* pcyHeight, VARIANT varChild) override;
    STDMETHODIMP accNavigate(LONG navDir, VARIANT varStart, VARIANT* pvarEndUpAt) override;
    STDMETHODIMP accHitTest(LONG xLeft, LONG yTop, VARIANT* pvarChild) override;
    STDMETHODIMP accDoDefaultAction(VARIANT varChild) override;
    STDMETHODIMP put_accName(VARIANT varChild, BSTR szName) override;
    STDMETHODIMP put_accValue(VARIANT varChild, BSTR szValue) override;

private:
    ~LotusAccessibleProvider();
    bool is_live_window(HWND* out_hwnd = nullptr) const;
    IAccessible* std_acc();
    const AccessibleItemInfo* item_for_var(const VARIANT& varChild, const AccessibleWindowHost& snap, int* out_zero_idx = nullptr) const;

    std::atomic<LONG> ref_count_{ 1 };
    std::atomic<bool> detached_{ false };
    std::atomic<HWND> hwnd_{ nullptr };
    mutable std::mutex mu_;
    AccessibleWindowHost host_{};
    IAccessible* std_acc_ = nullptr;
};

/// Owns and caches a single LotusAccessibleProvider per custom GDI+ window, disconnecting safely on destroy.
class LotusAccessibleWindowSlot {
public:
    LotusAccessibleWindowSlot() = default;
    ~LotusAccessibleWindowSlot();

    LotusAccessibleWindowSlot(const LotusAccessibleWindowSlot&) = delete;
    LotusAccessibleWindowSlot& operator=(const LotusAccessibleWindowSlot&) = delete;

    LRESULT handle_wm_getobject(
        HWND hwnd,
        WPARAM wParam,
        LPARAM lParam,
        const std::function<AccessibleWindowHost()>& build_host
    );
    void detach();

private:
    LotusAccessibleProvider* provider_ = nullptr;
};

/// Handles WM_GETOBJECT for OBJID_CLIENT on custom GDI+ windows using LresultFromObject.
LRESULT handle_accessible_wm_getobject(
    HWND hwnd,
    WPARAM wParam,
    LPARAM lParam,
    const std::function<AccessibleWindowHost()>& build_host
);

} // namespace lotus::win

#endif // LOTUSKEY_WIN_UI_A11Y_WIN_H
