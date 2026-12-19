#pragma once
#include "cable.h"
#include <shlobj.h>
#include <string>

namespace rt {
struct Components {
    bool cablePackage=false;
    bool keytapPresent=false;
    bool keytapRunning=false;
    bool hubPackage=false;
};

inline std::wstring componentFolder(){
    wchar_t name[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,name,32768);
    if(n==0||n>=32768)return {};
    std::wstring path(name,n);
    return path.substr(0,path.find_last_of(L'\\')+1)+L"components";
}
inline bool regularPackage(const std::wstring& path){
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
inline Components checkComponents(){
    Components c;
    const auto dir=componentFolder();
    if(!dir.empty()){
        c.cablePackage=regularPackage(dir+L"\\VBCABLE_Driver_Pack45.zip");
        c.hubPackage=regularPackage(dir+L"\\10RemoteHub-1.1.2-win-x64-Setup.exe");
    }
    SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    if(manager){
        auto service=OpenServiceW(manager,L"10RemoteHubKeyTap",SERVICE_QUERY_STATUS);
        if(service){
            SERVICE_STATUS s{};
            c.keytapPresent=true;
            c.keytapRunning=QueryServiceStatus(service,&s)&&s.dwCurrentState==SERVICE_RUNNING;
            CloseServiceHandle(service);
        }
        CloseServiceHandle(manager);
    }
    return c;
}
enum class AudioState { Missing, Partial, Unavailable, Ready };
inline AudioState audioState(const CableStatus& s){
    if(!s.input&&!s.output)return AudioState::Missing;
    if(!s.input||!s.output)return AudioState::Partial;
    return s.initialization==S_OK?AudioState::Ready:AudioState::Unavailable;
}
inline bool showComponentFolder(){
    // Browse the distribution directory only. No third-party program is launched.
    const auto folder=componentFolder();
    if(folder.empty())return false;
    DWORD attrs=GetFileAttributesW(folder.c_str());
    if(attrs==INVALID_FILE_ATTRIBUTES||!(attrs&FILE_ATTRIBUTE_DIRECTORY)||(attrs&FILE_ATTRIBUTE_REPARSE_POINT))return false;
    PIDLIST_ABSOLUTE path=nullptr;
    if(FAILED(SHParseDisplayName(folder.c_str(),nullptr,&path,0,nullptr)))return false;
    HRESULT hr=SHOpenFolderAndSelectItems(path,0,nullptr,0);
    CoTaskMemFree(path);
    return SUCCEEDED(hr);
}
}