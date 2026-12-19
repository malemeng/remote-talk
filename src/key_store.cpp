#include "key_store.h"
#include <windows.h>
#include <wincrypt.h>
#include <dpapi.h>
#include <shlobj.h>
#include <winrt/base.h>
#include <array>
#include <vector>

namespace rt {
namespace {
struct LocalBlob {
    DATA_BLOB blob{};
    LocalBlob()=default;
    LocalBlob(const LocalBlob&)=delete;
    ~LocalBlob(){
        if(blob.pbData){SecureZeroMemory(blob.pbData,blob.cbData);LocalFree(blob.pbData);}
    }
};
DATA_BLOB domain(Region r){
    // Public context, not a secret. Bind a saved value to its original service.
    const auto* host=hostname(r);
    return {DWORD(wcslen(host)*sizeof(wchar_t)),reinterpret_cast<BYTE*>(const_cast<wchar_t*>(host))};
}
bool regular(const std::wstring& path,WIN32_FILE_ATTRIBUTE_DATA* dst=nullptr){
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&a)||
       (a.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))return false;
    if(dst)*dst=a;
    return true;
}
}
#ifndef RT_TEST
KeyStore::KeyStore(){
    PWSTR p=nullptr;
    if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&p))){
        folder=std::wstring(p)+L"\\RemoteTalk";
        CoTaskMemFree(p);
    }
}
#endif
std::wstring KeyStore::filename(Region region) const{
    constexpr const wchar_t* names[]={L"mimo-cn.dpapi",L"mimo-sgp.dpapi",L"mimo-ams.dpapi",L"mimo-standard.dpapi"};
    if(folder.empty()||unsigned(region)>=std::size(names))return {};
    return folder+L"\\"+names[unsigned(region)];
}
bool KeyStore::exists(Region r) const{return regular(filename(r));}
Region KeyStore::recent() const{
    Region picked=Region::China;
    FILETIME newest{};
    for(auto r:{Region::China,Region::Singapore,Region::Europe,Region::Standard}){
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if(regular(filename(r),&a)&&CompareFileTime(&a.ftLastWriteTime,&newest)>0){
            newest=a.ftLastWriteTime;picked=r;
        }
    }
    return picked;
}
bool KeyStore::save(Region r,std::wstring_view key) const{
    auto path=filename(r);
    if(path.empty()||!validKey(key,r))return false;
    if(!CreateDirectoryW(folder.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    DWORD a=GetFileAttributesW(folder.c_str());
    if(a==INVALID_FILE_ATTRIBUTES||(a&FILE_ATTRIBUTE_REPARSE_POINT)||!(a&FILE_ATTRIBUTE_DIRECTORY))return false;
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES&&!regular(path))return false;
    DATA_BLOB input{DWORD(key.size()*sizeof(wchar_t)),reinterpret_cast<BYTE*>(const_cast<wchar_t*>(key.data()))};
    LocalBlob protectedData;auto context=domain(r);
    if(!CryptProtectData(&input,L"Remote Talk / MiMo",&context,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&protectedData.blob))return false;
    GUID id{};wchar_t uuid[48]{};
    if(FAILED(CoCreateGuid(&id))||!StringFromGUID2(id,uuid,48))return false;
    const auto tmp=path+L"."+uuid;
    bool ok=false;
    {
        winrt::handle h{CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if(!h)return false;
        DWORD count=0;
        ok=WriteFile(h.get(),protectedData.blob.pbData,protectedData.blob.cbData,&count,nullptr)&&
            count==protectedData.blob.cbData&&FlushFileBuffers(h.get());
    }
    if(ok&&MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    DeleteFileW(tmp.c_str());return false;
}
bool KeyStore::load(Region r,std::wstring& key) const{
    if(!key.empty())SecureZeroMemory(key.data(),key.size()*sizeof(wchar_t));
    key.clear();
    auto path=filename(r);
    if(path.empty()||!regular(path))return false;
    winrt::handle h{CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    if(!h)return false;
    LARGE_INTEGER length{};
    if(!GetFileSizeEx(h.get(),&length)||length.QuadPart<1||length.QuadPart>16384)return false;
    std::vector<BYTE> buffer(length.LowPart);
    DWORD count=0;
    if(!ReadFile(h.get(),buffer.data(),length.LowPart,&count,nullptr)||count!=length.LowPart)return false;
    DATA_BLOB input{count,buffer.data()};auto context=domain(r);LocalBlob plain;
    if(!CryptUnprotectData(&input,nullptr,&context,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain.blob)||
       !plain.blob.cbData||plain.blob.cbData%sizeof(wchar_t)||plain.blob.cbData>480*sizeof(wchar_t))return false;
    std::wstring_view text(reinterpret_cast<const wchar_t*>(plain.blob.pbData),plain.blob.cbData/sizeof(wchar_t));
    if(!validKey(text,r))return false;
    key.assign(text);return true;
}
bool KeyStore::forget(Region r) const{
    auto path=filename(r);
    return !path.empty()&&regular(path)&&DeleteFileW(path.c_str());
}
}