#include "mimo.h"
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <stdexcept>
namespace rt {
const wchar_t* hostname(Region r){
    switch(r){
        case Region::China:return L"token-plan-cn.xiaomimimo.com";
        case Region::Singapore:return L"token-plan-sgp.xiaomimimo.com";
        case Region::Europe:return L"token-plan-ams.xiaomimimo.com";
        case Region::Standard:return L"api.xiaomimimo.com";
    }
    return nullptr;
}
bool validKey(std::wstring_view key,Region r){
    if(!hostname(r)||key.size()<10||key.size()>480)return false;
    if(!std::all_of(key.begin(),key.end(),[](wchar_t c){return c>32&&c<127;}))return false;
    return r==Region::Standard?key.starts_with(L"sk-"):key.starts_with(L"tp-")||key.starts_with(L"ttp-");
}
std::string audioBody(const PCM& data){
    if(data.size()<2400||data.size()>960000)throw std::invalid_argument("Invalid audio length");
    auto bytes=static_cast<uint32_t>(data.size()*sizeof(int16_t));
    std::vector<uint8_t> wav(44+bytes);
    auto u32=[&](int off,uint32_t n){memcpy(wav.data()+off,&n,4);};
    memcpy(wav.data(),"RIFF",4);u32(4,bytes+36);
    memcpy(wav.data()+8,"WAVEfmt ",8);
    u32(16,16);u32(20,0x10001);u32(24,16000);u32(28,32000);u32(32,0x00100002);
    memcpy(wav.data()+36,"data",4);u32(40,bytes);
    memcpy(wav.data()+44,data.data(),bytes);
    DWORD count=0;
    constexpr DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    if(!CryptBinaryToStringA(wav.data(),bytes+44,flags,nullptr,&count))throw std::runtime_error("WAV encoding");
    std::string body=R"({"model":"mimo-v2.5-asr","stream":false,"asr_options":{"language":"auto"},"messages":[{"role":"user","content":[{"type":"input_audio","input_audio":{"data":"data:audio/wav;base64,)";
    auto offset=body.size();
    body.resize(offset+count);
    if(!CryptBinaryToStringA(wav.data(),bytes+44,flags,body.data()+offset,&count))throw std::runtime_error("WAV encoding");
    SecureZeroMemory(wav.data(),wav.size());
    body.resize(offset+count);
    while(body.back()==0)body.pop_back();
    body+=R"("}}]}]})";
    return body;
}
Result decodeReply(std::string_view data){
    using namespace winrt::Windows::Data::Json;
    try{
        auto json=JsonObject::Parse(winrt::to_hstring(data));
        auto response=json.GetNamedArray(L"choices").GetObjectAt(0);
        auto words=response.GetNamedObject(L"message").GetNamedString(L"content");
        if(words.empty()||words.size()>8192)return {L"",L"MiMo 没有返回可用文字"};
        return {std::wstring(words),L""};
    }catch(...){return {L"",L"MiMo 返回格式异常，未输入文字"};}
}
namespace {
struct Internet {
    HINTERNET h;
    explicit Internet(HINTERNET v):h(v){if(!v)throw std::runtime_error("HTTPS");}
    ~Internet(){WinHttpCloseHandle(h);}
    Internet(const Internet&)=delete;
};
}
Result requestMimo(const PCM& data,std::wstring_view key,Region region){
    if(!validKey(key,region))return {L"",L"请检查 MiMo 密钥类型与服务区域"};
    try{
        auto body=audioBody(data);
        Internet session(WinHttpOpen(L"RemoteTalk/1.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0));
        WinHttpSetTimeouts(session.h,4000,6000,10000,15000);
        Internet host(WinHttpConnect(session.h,hostname(region),INTERNET_DEFAULT_HTTPS_PORT,0));
        Internet req(WinHttpOpenRequest(host.h,L"POST",L"/v1/chat/completions",nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE));
        DWORD noRedirect=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if(!WinHttpSetOption(req.h,WINHTTP_OPTION_REDIRECT_POLICY,&noRedirect,sizeof(noRedirect)))
            return {L"",L"HTTPS 设置异常，未上传"};
        std::wstring headers=L"Content-Type: application/json\r\napi-key: ";
        headers.append(key);
        BOOL ok=WinHttpSendRequest(req.h,headers.c_str(),static_cast<DWORD>(headers.size()),body.data(),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0);
        SecureZeroMemory(headers.data(),headers.size()*sizeof(wchar_t));
        if(!ok||!WinHttpReceiveResponse(req.h,nullptr))return {L"",L"MiMo 请求失败，未重试"};
        SecureZeroMemory(body.data(),body.size());
        DWORD status=0,size=sizeof(status);
        if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr)||status!=200){
            return {L"",L"MiMo 请求未通过 · HTTP "+std::to_wstring(status)+L"。请检查授权和额度"};
        }
        std::string response;char chunk[8192];DWORD n=0;
        while(true){
            if(!WinHttpReadData(req.h,chunk,sizeof(chunk),&n))return {L"",L"网络读取失败"};
            if(!n)break;
            if(response.size()+n>262144)return {L"",L"MiMo 返回内容过大"};
            response.append(chunk,n);
        }
        return decodeReply(response);
    }catch(...){return {L"",L"MiMo 请求失败，未重试"};}
}
}