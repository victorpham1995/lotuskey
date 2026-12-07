#ifndef LOTUSKEY_TSF_GUIDS_H
#define LOTUSKEY_TSF_GUIDS_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <unknwn.h>
#include <msctf.h>

namespace lotus::tsf {

// LotusKey TSF Text Input Processor CLSID: {7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}
inline constexpr GUID CLSID_LotusKeyTsfTip = {
    0x7a3e4c10, 0x9f2b, 0x4b8e, { 0xa1, 0xd5, 0x6c, 0x8f, 0x42, 0xe9, 0x0b, 0x11 }
};

// LotusKey TSF Vietnamese Language Profile GUID: {7A3E4C11-9F2B-4B8E-A1D5-6C8F42E90B12}
inline constexpr GUID GUID_LotusKeyTsfProfile = {
    0x7a3e4c11, 0x9f2b, 0x4b8e, { 0xa1, 0xd5, 0x6c, 0x8f, 0x42, 0xe9, 0x0b, 0x12 }
};

// LotusKey TSF Preedit Display Attribute GUID: {7A3E4C12-9F2B-4B8E-A1D5-6C8F42E90B13}
inline constexpr GUID GUID_LotusKeyTsfDisplayAttr = {
    0x7a3e4c12, 0x9f2b, 0x4b8e, { 0xa1, 0xd5, 0x6c, 0x8f, 0x42, 0xe9, 0x0b, 0x13 }
};

inline constexpr wchar_t kLotusKeyTsfClsidStr[] = L"{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}";
inline constexpr wchar_t kLotusKeyTsfDesc[] = L"LotusKey Vietnamese (TSF)";
inline constexpr LANGID kLotusKeyTsfLangId = MAKELANGID(LANG_VIETNAMESE, SUBLANG_DEFAULT); // 0x042A

} // namespace lotus::tsf

// ---------------------------------------------------------------------------
// MinGW compatibility definitions for Win8+ TSF interfaces & capability GUIDs
// (Present in Windows SDK msctf.h + uuid.lib, missing in MinGW-w64 headers)
// ---------------------------------------------------------------------------

#ifndef TF_INVALID_GUIDATOM
#define TF_INVALID_GUIDATOM ((TfGuidAtom)0)
#endif

#ifndef __ITfDisplayAttributeProvider_INTERFACE_DEFINED__
#define __ITfDisplayAttributeProvider_INTERFACE_DEFINED__

EXTERN_C __declspec(selectany) const IID IID_ITfDisplayAttributeProvider = {
    0xfee47777, 0x163c, 0x4769, { 0x99, 0x6a, 0x6e, 0x9c, 0x50, 0xad, 0x8f, 0x54 }
};

struct ITfDisplayAttributeProvider : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) = 0;
};

#ifdef __CRT_UUID_DECL
__CRT_UUID_DECL(ITfDisplayAttributeProvider, 0xfee47777, 0x163c, 0x4769, 0x99, 0x6a, 0x6e, 0x9c, 0x50, 0xad, 0x8f, 0x54)
#endif

#endif // __ITfDisplayAttributeProvider_INTERFACE_DEFINED__

#ifndef __ITfTextInputProcessorEx_INTERFACE_DEFINED__
#define __ITfTextInputProcessorEx_INTERFACE_DEFINED__

EXTERN_C __declspec(selectany) const IID IID_ITfTextInputProcessorEx = {
    0x6e4e2102, 0xf9cd, 0x433d, { 0xb4, 0x96, 0x30, 0x3c, 0xe0, 0x3a, 0x65, 0x07 }
};

struct ITfTextInputProcessorEx : public ITfTextInputProcessor {
    virtual HRESULT STDMETHODCALLTYPE ActivateEx(
        ITfThreadMgr* ptim,
        TfClientId tid,
        DWORD dwFlags) = 0;
};

#ifdef __CRT_UUID_DECL
__CRT_UUID_DECL(ITfTextInputProcessorEx, 0x6e4e2102, 0xf9cd, 0x433d, 0xb4, 0x96, 0x30, 0x3c, 0xe0, 0x3a, 0x65, 0x07)
#endif

#endif // __ITfTextInputProcessorEx_INTERFACE_DEFINED__

#ifndef TF_CLIENTID_NULL
#define TF_CLIENTID_NULL ((TfClientId)0)
#endif

#ifndef TF_IPP_CAPS_IMMERSIVESUPPORT

#define TF_TMF_IMMERSIVEMODE                0x40000000
#define TF_TMF_ACTIVATED                    0x80000000

#define TF_IPP_CAPS_DISABLEONTRANSITORY       0x00000001
#define TF_IPP_CAPS_SECUREMODESUPPORT         0x00000002
#define TF_IPP_CAPS_UIELEMENTENABLED          0x00000004
#define TF_IPP_CAPS_COMLESSSUPPORT            0x00000008
#define TF_IPP_CAPS_WOW16SUPPORT              0x00000010
#define TF_IPP_CAPS_IMMERSIVESUPPORT          0x00010000
#define TF_IPP_CAPS_SYSTRAYSUPPORT            0x00020000

#define TF_RP_HIDDENINSETTINGUI               0x00000002
#define TF_RP_LOCALPROCESS                    0x00000004
#define TF_RP_LOCALTHREAD                     0x00000008
#define TF_RP_SUBITEMINSETTINGUI              0x00000010
#define TF_URP_ALLPROFILES                    0x00000002
#define TF_URP_LOCALPROCESS                   0x00000004
#define TF_URP_LOCALTHREAD                    0x00000008

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_SECUREMODE = {
    0x49d2f9ce, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_UIELEMENTENABLED = {
    0x49d2f9cf, 0x1f5e, 0x11d7, { 0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT = {
    0xccf05dd7, 0x4a87, 0x11d7, { 0xa6, 0xe2, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_COMLESS = {
    0x364215d9, 0x75bc, 0x11d7, { 0xa6, 0xef, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c }
};

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT = {
    0x13a016df, 0x560b, 0x46cd, { 0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d }
};

EXTERN_C __declspec(selectany) const GUID GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT = {
    0x25504fb4, 0x7bab, 0x4bc1, { 0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5 }
};

#endif // TF_IPP_CAPS_IMMERSIVESUPPORT

#endif // LOTUSKEY_TSF_GUIDS_H
