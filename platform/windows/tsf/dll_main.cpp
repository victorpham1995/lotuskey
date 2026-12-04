#include "tsf_guids.h"
#include "tsf_tip.h"

#include <new>

namespace lotus::tsf {

HMODULE g_dll_hmodule = nullptr;
std::atomic<LONG> g_dll_ref_count{ 0 };

void dll_add_ref() {
    g_dll_ref_count.fetch_add(1, std::memory_order_relaxed);
}

void dll_release() {
    g_dll_ref_count.fetch_sub(1, std::memory_order_acq_rel);
}

} // namespace lotus::tsf

extern "C" BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    (void)lpReserved;
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        lotus::tsf::g_dll_hmodule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow(void) {
    return (lotus::tsf::g_dll_ref_count.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) {
        return E_INVALIDARG;
    }
    *ppv = nullptr;

    if (!IsEqualCLSID(rclsid, lotus::tsf::CLSID_LotusKeyTsfTip)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    auto* factory = new (std::nothrow) lotus::tsf::LotusKeyClassFactory();
    if (!factory) {
        return E_OUTOFMEMORY;
    }

    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}
