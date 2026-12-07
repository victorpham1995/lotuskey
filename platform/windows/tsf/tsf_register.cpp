#include "tsf_guids.h"
#include "tsf_tip.h"

#include <cwchar>
#include <objbase.h>
#include <olectl.h>
#include <string>

#include <vector>

namespace {

using namespace lotus::tsf;

const GUID* const kTipCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD,
    &GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
    &GUID_TFCAT_TIPCAP_SECUREMODE,
    &GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
    &GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER
};

bool resolve_self_module_path(std::wstring& out_path) {
    out_path.clear();
    std::vector<wchar_t> buf(512, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(g_dll_hmodule, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return false;
        if (len < buf.size() - 1) {
            out_path.assign(buf.data(), len);
            return true;
        }
        if (buf.size() >= 32768) return false;
        buf.resize(buf.size() * 2, L'\0');
    }
}

LONG write_clsid_to_root(HKEY root, const wchar_t* prefix, const wchar_t* dll_path) {
    std::wstring clsid_sub = std::wstring(prefix) + L"CLSID\\" + kLotusKeyTsfClsidStr;
    HKEY h_clsid = nullptr;
    LONG rc = RegCreateKeyExW(
        root,
        clsid_sub.c_str(),
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_WRITE,
        nullptr,
        &h_clsid,
        nullptr
    );
    if (rc != ERROR_SUCCESS) {
        return rc;
    }

    DWORD desc_bytes = static_cast<DWORD>((std::wcslen(kLotusKeyTsfDesc) + 1) * sizeof(wchar_t));
    rc = RegSetValueExW(
        h_clsid,
        nullptr,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(kLotusKeyTsfDesc),
        desc_bytes
    );
    if (rc == ERROR_SUCCESS) {
        HKEY h_inproc = nullptr;
        rc = RegCreateKeyExW(
            h_clsid,
            L"InprocServer32",
            0,
            nullptr,
            REG_OPTION_NON_VOLATILE,
            KEY_WRITE,
            nullptr,
            &h_inproc,
            nullptr
        );
        if (rc == ERROR_SUCCESS) {
            DWORD path_bytes = static_cast<DWORD>((std::wcslen(dll_path) + 1) * sizeof(wchar_t));
            rc = RegSetValueExW(
                h_inproc,
                nullptr,
                0,
                REG_SZ,
                reinterpret_cast<const BYTE*>(dll_path),
                path_bytes
            );
            if (rc == ERROR_SUCCESS) {
                const wchar_t threading[] = L"Apartment";
                rc = RegSetValueExW(
                    h_inproc,
                    L"ThreadingModel",
                    0,
                    REG_SZ,
                    reinterpret_cast<const BYTE*>(threading),
                    sizeof(threading)
                );
            }
            RegCloseKey(h_inproc);
        }
    }
    RegCloseKey(h_clsid);
    return rc;
}

LONG delete_reg_tree_recursive(HKEY root, const std::wstring& subkey) {
    HKEY h_key = nullptr;
    LONG rc = RegOpenKeyExW(root, subkey.c_str(), 0, KEY_READ | KEY_WRITE, &h_key);
    if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    if (rc != ERROR_SUCCESS) {
        return rc;
    }

    while (true) {
        wchar_t child[256]{};
        DWORD child_len = static_cast<DWORD>(sizeof(child) / sizeof(child[0]));
        LONG enum_rc = RegEnumKeyExW(h_key, 0, child, &child_len, nullptr, nullptr, nullptr, nullptr);
        if (enum_rc == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (enum_rc != ERROR_SUCCESS) {
            RegCloseKey(h_key);
            return enum_rc;
        }
        LONG child_rc = delete_reg_tree_recursive(root, subkey + L"\\" + child);
        if (child_rc != ERROR_SUCCESS) {
            RegCloseKey(h_key);
            return child_rc;
        }
    }

    RegCloseKey(h_key);
    LONG del_rc = RegDeleteKeyW(root, subkey.c_str());
    if (del_rc == ERROR_FILE_NOT_FOUND || del_rc == ERROR_PATH_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    return del_rc;
}

HRESULT register_tsf_profile(const wchar_t* dll_path) {
    ULONG desc_len = static_cast<ULONG>(std::wcslen(kLotusKeyTsfDesc));
    ULONG path_len = static_cast<ULONG>(std::wcslen(dll_path));

    ITfInputProcessorProfileMgr* mgr = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_TF_InputProcessorProfiles,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfileMgr,
        reinterpret_cast<void**>(&mgr)
    );
    if (SUCCEEDED(hr) && mgr) {
        hr = mgr->RegisterProfile(
            CLSID_LotusKeyTsfTip,
            kLotusKeyTsfLangId,
            GUID_LotusKeyTsfProfile,
            kLotusKeyTsfDesc,
            desc_len,
            dll_path,
            path_len,
            0,
            nullptr,
            0,
            TRUE,
            0
        );
        mgr->Release();
        if (SUCCEEDED(hr)) {
            return S_OK;
        }
    }

    ITfInputProcessorProfiles* profiles = nullptr;
    hr = CoCreateInstance(
        CLSID_TF_InputProcessorProfiles,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfiles,
        reinterpret_cast<void**>(&profiles)
    );
    if (FAILED(hr) || !profiles) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    hr = profiles->Register(CLSID_LotusKeyTsfTip);
    if (SUCCEEDED(hr)) {
        hr = profiles->AddLanguageProfile(
            CLSID_LotusKeyTsfTip,
            kLotusKeyTsfLangId,
            GUID_LotusKeyTsfProfile,
            kLotusKeyTsfDesc,
            desc_len,
            dll_path,
            path_len,
            0
        );
    }
    if (SUCCEEDED(hr)) {
        profiles->EnableLanguageProfileByDefault(
            CLSID_LotusKeyTsfTip,
            kLotusKeyTsfLangId,
            GUID_LotusKeyTsfProfile,
            TRUE
        );
    }
    profiles->Release();
    return hr;
}

HRESULT unregister_tsf_profile() {
    HRESULT final_hr = S_OK;

    ITfInputProcessorProfileMgr* mgr = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_TF_InputProcessorProfiles,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfileMgr,
        reinterpret_cast<void**>(&mgr)
    );
    if (SUCCEEDED(hr) && mgr) {
        HRESULT ur = mgr->UnregisterProfile(
            CLSID_LotusKeyTsfTip,
            kLotusKeyTsfLangId,
            GUID_LotusKeyTsfProfile,
            0
        );
        mgr->Release();
        if (SUCCEEDED(ur)) {
            return S_OK;
        }
        final_hr = ur;
    }

    ITfInputProcessorProfiles* profiles = nullptr;
    hr = CoCreateInstance(
        CLSID_TF_InputProcessorProfiles,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfiles,
        reinterpret_cast<void**>(&profiles)
    );
    if (SUCCEEDED(hr) && profiles) {
        HRESULT r1 = profiles->RemoveLanguageProfile(
            CLSID_LotusKeyTsfTip,
            kLotusKeyTsfLangId,
            GUID_LotusKeyTsfProfile
        );
        HRESULT r2 = profiles->Unregister(CLSID_LotusKeyTsfTip);
        profiles->Release();
        if (SUCCEEDED(r1) && SUCCEEDED(r2)) {
            return S_OK;
        }
        if (FAILED(r2)) final_hr = r2;
    }

    return final_hr;
}

HRESULT register_tsf_categories() {
    ITfCategoryMgr* cat_mgr = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_TF_CategoryMgr,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfCategoryMgr,
        reinterpret_cast<void**>(&cat_mgr)
    );
    if (FAILED(hr) || !cat_mgr) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    HRESULT final_hr = S_OK;
    for (const GUID* cat : kTipCategories) {
        HRESULT r = cat_mgr->RegisterCategory(CLSID_LotusKeyTsfTip, *cat, CLSID_LotusKeyTsfTip);
        if (FAILED(r)) {
            final_hr = r;
        }
    }
    cat_mgr->Release();
    return final_hr;
}

HRESULT unregister_tsf_categories() {
    ITfCategoryMgr* cat_mgr = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_TF_CategoryMgr,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITfCategoryMgr,
        reinterpret_cast<void**>(&cat_mgr)
    );
    if (FAILED(hr) || !cat_mgr) {
        return FAILED(hr) ? hr : E_FAIL;
    }

    HRESULT final_hr = S_OK;
    for (const GUID* cat : kTipCategories) {
        HRESULT r = cat_mgr->UnregisterCategory(CLSID_LotusKeyTsfTip, *cat, CLSID_LotusKeyTsfTip);
        if (FAILED(r) && final_hr == S_OK) {
            final_hr = r;
        }
    }
    cat_mgr->Release();
    return final_hr;
}

} // namespace

STDAPI DllRegisterServer(void) {
    std::wstring dll_path_w;
    if (!resolve_self_module_path(dll_path_w) || dll_path_w.empty()) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    const wchar_t* dll_path = dll_path_w.c_str();

    // Write COM server explicitly under HKLM\Software\Classes (avoid HKEY_CLASSES_ROOT HKCU hijacking)
    LONG reg_rc = write_clsid_to_root(HKEY_LOCAL_MACHINE, L"Software\\Classes\\", dll_path);
    if (reg_rc != ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(reg_rc);
    }

    HRESULT co_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool should_uninit = (co_hr == S_OK || co_hr == S_FALSE);

    bool prof_registered = false;
    HRESULT hr = register_tsf_profile(dll_path);
    if (SUCCEEDED(hr)) {
        prof_registered = true;
        hr = register_tsf_categories();
    }

    if (FAILED(hr) && prof_registered) {
        unregister_tsf_profile();
    }

    if (should_uninit) {
        CoUninitialize();
    }

    if (FAILED(hr)) {
        delete_reg_tree_recursive(HKEY_LOCAL_MACHINE, std::wstring(L"Software\\Classes\\CLSID\\") + kLotusKeyTsfClsidStr);
        return (hr == E_ACCESSDENIED) ? E_ACCESSDENIED : SELFREG_E_CLASS;
    }
    return S_OK;
}

STDAPI DllUnregisterServer(void) {
    HRESULT co_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool should_uninit = (co_hr == S_OK || co_hr == S_FALSE);

    HRESULT cat_hr = unregister_tsf_categories();
    HRESULT prof_hr = unregister_tsf_profile();

    if (should_uninit) {
        CoUninitialize();
    }

    std::wstring classes_clsid_key = std::wstring(L"Software\\Classes\\CLSID\\") + kLotusKeyTsfClsidStr;
    LONG rc_hklm = delete_reg_tree_recursive(HKEY_LOCAL_MACHINE, classes_clsid_key);
    LONG rc_hkcu = delete_reg_tree_recursive(HKEY_CURRENT_USER, classes_clsid_key);

    if (rc_hklm == ERROR_ACCESS_DENIED && rc_hkcu == ERROR_ACCESS_DENIED) {
        return HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED);
    }

    // Idempotent: if CTF profile/categories were already removed by the x64/WOW64 peer and HKLM CLSID is gone, succeed.
    (void)cat_hr;
    (void)prof_hr;
    return (rc_hklm == ERROR_SUCCESS || rc_hklm == ERROR_FILE_NOT_FOUND)
        ? S_OK
        : HRESULT_FROM_WIN32(rc_hklm);
}
