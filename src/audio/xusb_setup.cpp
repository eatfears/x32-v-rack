#include "xusb_registration.h"
#include <shlobj.h>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace {
void check(LONG status) {
    if (status != ERROR_SUCCESS) throw std::system_error(status, std::system_category());
}
void setValue(const std::wstring& key, const wchar_t* name, const wchar_t* value) {
    check(RegSetKeyValueW(HKEY_LOCAL_MACHINE,key.c_str(),name,REG_SZ,value,DWORD((wcslen(value)+1)*sizeof(wchar_t))));
}
std::wstring readValue(const std::wstring& key, const wchar_t* name) {
    wchar_t text[32768];
    DWORD bytes = sizeof(text);
    LONG status = RegGetValueW(HKEY_LOCAL_MACHINE,key.c_str(),name,RRF_RT_REG_SZ,nullptr,text,&bytes);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) return {};
    check(status);
    return text;
}
void eraseKey(const wchar_t* key) {
    LONG result = RegDeleteTreeW(HKEY_LOCAL_MACHINE,key);
    if (result != ERROR_FILE_NOT_FOUND && result != ERROR_PATH_NOT_FOUND) check(result);
}
void setup(bool remove) {
    wchar_t path[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr,CSIDL_PROGRAM_FILES,nullptr,SHGFP_TYPE_CURRENT,path)))
        throw std::runtime_error("Program Files");
    const auto folder = fs::path(path) / L"X32 Rack Virtual ASIO";
    const auto destination = folder / L"X32UsbAsio.dll";
    const auto server = std::wstring(xusb::classKey) + L"\\InprocServer32";
    auto registeredId = readValue(xusb::asioKey,L"CLSID");
    auto registeredPath = readValue(server,nullptr);
    if ((!registeredId.empty() && _wcsicmp(registeredId.c_str(),xusb::classId)) ||
        (!registeredPath.empty() && _wcsicmp(registeredPath.c_str(),destination.c_str())))
        throw std::runtime_error("Registry entry already belongs to another installation.");
    if (remove) {
        fs::remove(destination);
        eraseKey(xusb::asioKey);
        eraseKey(xusb::classKey);
        if (fs::exists(folder) && fs::is_empty(folder)) fs::remove(folder);
    } else {
        wchar_t module[32768];
        if (!GetModuleFileNameW(nullptr,module,32768)) check(GetLastError());
        fs::create_directories(folder);
        auto source = fs::path(module).parent_path() / destination.filename();
        fs::copy_file(source,destination,fs::copy_options::overwrite_existing);
        setValue(server,nullptr,destination.c_str());
        setValue(server,L"ThreadingModel",L"Both");
        setValue(xusb::asioKey,L"Description",xusb::name);
        setValue(xusb::asioKey,L"CLSID",xusb::classId);
    }
}
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR command,int) {
    bool remove = wcscmp(command,L"/uninstall") == 0;
    if (!remove && wcscmp(command,L"/install")) return 2;
    try { setup(remove); }
    catch (const std::exception& e) {
        wchar_t detail[512]{};
        MultiByteToWideChar(CP_ACP,0,e.what(),-1,detail,512);
        auto msg = std::wstring(L"Close applications using the virtual driver and try again.\n\n") + detail;
        MessageBoxW(nullptr,msg.c_str(),xusb::name,MB_ICONERROR);
        return 1;
    }
    MessageBoxW(nullptr,remove ? L"Virtual driver removed." :
        L"Virtual driver installed. Connect the rear USB cable and select the driver in your DAW's ASIO settings.",
        xusb::name,MB_ICONINFORMATION);
    return 0;
}
