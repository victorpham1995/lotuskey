#ifndef LOTUSKEY_TSF_TIP_H
#define LOTUSKEY_TSF_TIP_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <msctf.h>
#include <unknwn.h>

#include <atomic>
#include <cstdint>

#include "tsf_guids.h"
#include "tsf_ipc.h"

namespace lotus::tsf {

extern HMODULE g_dll_hmodule;
extern std::atomic<LONG> g_dll_ref_count;

void dll_add_ref();
void dll_release();

class LotusKeyTsfTip final
    : public ITfTextInputProcessorEx,
      public ITfThreadMgrEventSink,
      public ITfKeyEventSink,
      public ITfCompositionSink {
public:
    LotusKeyTsfTip();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfTextInputProcessorEx
    STDMETHODIMP ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* pdim) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* pdim) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext* pic) override;
    STDMETHODIMP OnPopContext(ITfContext* pic) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) override;

    bool is_activated() const { return thread_mgr_ != nullptr && client_id_ != TF_CLIENTID_NULL; }
    ITfComposition* active_composition() const { return composition_; }
    void set_active_composition(ITfComposition* comp);
    void clear_active_composition_ref();

private:
    ~LotusKeyTsfTip();

    void populate_request_context(ITfContext* pic, lotus::win::TsfIpcRequest& req) const;
    void populate_modifiers(lotus::win::TsfIpcRequest& req) const;
    void notify_focus_state(ITfContext* pic, bool focused);
    void notify_reset_to_host(ITfContext* pic, bool clear_focus);
    HRESULT apply_edit_session(ITfContext* pic, const lotus::win::TsfIpcResponse& resp, bool prefer_sync);

    std::atomic<LONG> ref_count_{ 1 };
    ITfThreadMgr* thread_mgr_ = nullptr;
    TfClientId client_id_ = TF_CLIENTID_NULL;
    DWORD activate_flags_ = 0;
    DWORD thread_mgr_sink_cookie_ = TF_INVALID_COOKIE;
    bool key_sink_advised_ = false;
    ITfComposition* composition_ = nullptr;

    wchar_t exe_name_[64]{};
    lotus::win::TsfIpcClient ipc_client_;
};

class LotusKeyEditSession final : public ITfEditSession {
public:
    LotusKeyEditSession(
        LotusKeyTsfTip* tip,
        ITfContext* context,
        const lotus::win::TsfIpcResponse& resp
    );

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfEditSession
    STDMETHODIMP DoEditSession(TfEditCookie ec) override;

private:
    ~LotusKeyEditSession();

    std::atomic<LONG> ref_count_{ 1 };
    LotusKeyTsfTip* tip_ = nullptr;
    ITfContext* context_ = nullptr;
    lotus::win::TsfIpcResponse resp_{};
};

class LotusKeyClassFactory final : public IClassFactory {
public:
    LotusKeyClassFactory();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObject) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // IClassFactory
    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObject) override;
    STDMETHODIMP LockServer(BOOL fLock) override;

private:
    ~LotusKeyClassFactory();

    std::atomic<LONG> ref_count_{ 1 };
};

} // namespace lotus::tsf

#endif // LOTUSKEY_TSF_TIP_H
