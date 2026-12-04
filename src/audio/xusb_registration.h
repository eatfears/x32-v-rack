#pragma once
#include <windows.h>
namespace xusb {
inline constexpr wchar_t asioKey[] = L"SOFTWARE\\ASIO\\X-USB ASIO Driver (Virtual)";
inline constexpr wchar_t classKey[] = L"SOFTWARE\\Classes\\CLSID\\{AEEAF803-6974-40B8-AB49-3695CB56BFE7}";
inline constexpr wchar_t classId[] = L"{AEEAF803-6974-40B8-AB49-3695CB56BFE7}";
inline constexpr wchar_t name[] = L"X-USB ASIO Driver (Virtual)";
inline bool installed() {
    wchar_t value[64]{};
    DWORD size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE,asioKey,L"CLSID",RRF_RT_REG_SZ,nullptr,value,&size) == ERROR_SUCCESS &&
           _wcsicmp(value,classId) == 0;
}
}
