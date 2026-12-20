#include "navigation.h"
#include <shlobj.h>
#include <mutex>
#include <cstdio>
namespace rt {
namespace {
std::mutex guard;
std::array<std::optional<Bindings>,3> cached;
#ifdef RT_TEST
std::wstring testConfigDir;
#endif
const wchar_t* section(Host h){
    if(h==Host::Codex)return L"Codex";
    if(h==Host::Antigravity)return L"Antigravity";
    return L"AgentGroup";
}
size_t slot(Host h){
    if(h==Host::Codex)return 0;
    if(h==Host::Antigravity)return 1;
    return 2;
}
std::wstring config(bool write){
#ifdef RT_TEST
    if(!testConfigDir.empty()){
        if(write&&!CreateDirectoryW(testConfigDir.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return {};
        return testConfigDir+L"\\shortcuts.ini";
    }
#endif
    PWSTR dir=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&dir)))return {};
    std::wstring folder=std::wstring(dir)+L"\\RemoteTalk";CoTaskMemFree(dir);
    if(write&&!CreateDirectoryW(folder.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return {};
    return folder+L"\\shortcuts.ini";
}
}
std::wstring readVoiceMode(){
    std::scoped_lock lock(guard);
    auto path=config(false);
    wchar_t value[40]{};
    if(!path.empty())GetPrivateProfileStringW(L"Voice",L"Mode",L"",value,40,path.c_str());
    return value;
}
bool writeVoiceMode(const wchar_t* mode){
    std::scoped_lock lock(guard);
    auto path=config(true);
    return !path.empty()&&WritePrivateProfileStringW(L"Voice",L"Mode",mode,path.c_str());
}
Binding micBinding(){
    std::scoped_lock lock(guard);
    auto path=config(false);
    wchar_t line[48]{};
    Binding b{};
    wchar_t extra{};
    if(!path.empty()&&GetPrivateProfileStringW(L"Voice",L"LocalMic",L"",line,48,path.c_str())&&
       swscanf_s(line,L"%u,%u%c",&b.key,&b.mods,&extra,1u)==2&&usableMicKey(b))return b;
    return defaultMicKey;
}
bool saveMicBinding(Binding b){
    if(!usableMicKey(b))return false;
    std::scoped_lock lock(guard);
    auto path=config(true);
    wchar_t line[48]{};
    swprintf_s(line,L"%u,%u",b.key,b.mods);
    return !path.empty()&&WritePrivateProfileStringW(L"Voice",L"LocalMic",line,path.c_str())!=0;
}
Bindings bindings(Host app){
    if(app==Host::Other)return {};
    std::scoped_lock lock(guard);
    auto& cache=cached[slot(app)];
    if(cache)return *cache;
    auto result=defaults(app);
    auto path=config(false);
    wchar_t line[120]{};
    if(!path.empty()&&GetPrivateProfileStringW(section(app),L"Bindings",L"",line,120,path.c_str())){
        Bindings k{};
        if(swscanf_s(line,L"%u,%u,%u,%u,%u,%u",&k[0].key,&k[0].mods,&k[1].key,&k[1].mods,&k[2].key,&k[2].mods)==6&&validBindings(k))result=k;
    }
    cache=result;
    return result;
}
bool saveBindings(Host app,const Bindings& keys){
    if(app==Host::Other||!validBindings(keys))return false;
    std::scoped_lock lock(guard);
    auto path=config(true);if(path.empty())return false;
    wchar_t line[120]{};
    swprintf_s(line,L"%u,%u,%u,%u,%u,%u",keys[0].key,keys[0].mods,keys[1].key,keys[1].mods,keys[2].key,keys[2].mods);
    if(!WritePrivateProfileStringW(section(app),L"Bindings",line,path.c_str()))return false;
    cached[slot(app)]=keys;
    return true;
}
#ifdef RT_TEST
void setNavigationConfigDirForTest(const wchar_t* dir){
    std::scoped_lock lock(guard);
    testConfigDir=(dir&&*dir)?dir:L"";
    cached={};
}
void clearNavigationCacheForTest(){
    std::scoped_lock lock(guard);
    cached={};
}
#endif
}