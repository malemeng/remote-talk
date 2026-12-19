#include "speech.h"
#include <windows.h>
#include <sapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace rt {
using Microsoft::WRL::ComPtr;
namespace {
struct Failure { HRESULT status; const wchar_t* at; };
void verify(HRESULT hr,const wchar_t* at) {
    if(FAILED(hr)) throw Failure{hr,at};
}
template<class T> ComPtr<T> object(REFCLSID id) {
    ComPtr<T> p;
    verify(CoCreateInstance(id,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&p)),L"创建语音组件");
    return p;
}
ComPtr<ISpObjectToken> language(bool en, bool voice=false) {
    auto cat=object<ISpObjectTokenCategory>(CLSID_SpObjectTokenCategory);
    verify(cat->SetId(voice ? SPCAT_VOICES : SPCAT_RECOGNIZERS,FALSE),L"查询 Windows 语音包");
    ComPtr<IEnumSpObjectTokens> list;
    verify(cat->EnumTokens(en?L"Language=409":L"Language=804",nullptr,&list),L"查询本地语言");
    ComPtr<ISpObjectToken> token;
    if(list->Next(1,&token,nullptr)!=S_OK || !token)
        throw Failure{HRESULT_FROM_WIN32(ERROR_NOT_FOUND),en?L"缺少英语语音包":L"缺少简体中文语音包"};
    return token;
}
struct Stream {
    ComPtr<IStream> mem;
    ComPtr<ISpStream> speech;
    Stream(){
        verify(CreateStreamOnHGlobal(nullptr,TRUE,&mem),L"分配音频内存");
        speech=object<ISpStream>(CLSID_SpStream);
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,16000,32000,2,16,0};
        verify(speech->SetBaseStream(mem.Get(),SPDFID_WaveFormatEx,&fmt),L"设置录音格式");
    }
    void rewind(){verify(mem->Seek({},STREAM_SEEK_SET,nullptr),L"复位内存流");}
    void write(const int16_t* ptr,size_t samples){
        ULONG bytes=static_cast<ULONG>(samples*2),done=0;
        verify(mem->Write(ptr,bytes,&done),L"准备音频");
        if(done!=bytes)throw Failure{STG_E_MEDIUMFULL,L"准备音频"};
    }
};
struct Event : SPEVENT {
    Event():SPEVENT{}{}
    ~Event(){
        if(elParamType==SPET_LPARAM_IS_POINTER || elParamType==SPET_LPARAM_IS_STRING)
            CoTaskMemFree(reinterpret_cast<void*>(lParam));
        else if((elParamType==SPET_LPARAM_IS_TOKEN||elParamType==SPET_LPARAM_IS_OBJECT)&&lParam)
            reinterpret_cast<IUnknown*>(lParam)->Release();
    }
};
}
bool available(bool en) {
    try{return !!language(en);}catch(...){return false;}
}
Result transcribe(const PCM& mono, bool en){
    Result result;
    if(mono.size()<2400 || mono.size()>16000*60)return {L"",L"请按住语音键说完一句话再松开"};
    try {
        Stream s;
        int16_t zeros[16000]={};
        s.write(zeros,3200);
        s.write(mono.data(),mono.size());
        s.write(zeros,16000);
        s.rewind();
        auto engine=object<ISpRecognizer>(CLSID_SpInprocRecognizer);
        auto token=language(en);
        verify(engine->SetRecognizer(token.Get()),L"启动离线识别");
        verify(engine->SetInput(s.speech.Get(),TRUE),L"读取遥控器音频");
        ComPtr<ISpRecoContext> ctx;
        verify(engine->CreateRecoContext(&ctx),L"创建识别会话");
        verify(ctx->SetNotifyWin32Event(),L"注册识别通知");
        const ULONGLONG mask=SPFEI(SPEI_RECOGNITION)|SPFEI(SPEI_END_SR_STREAM)|SPFEI(SPEI_FALSE_RECOGNITION);
        verify(ctx->SetInterest(mask,mask),L"订阅识别结果");
        ComPtr<ISpRecoGrammar> grammar;
        verify(ctx->CreateGrammar(1,&grammar),L"创建听写会话");
        verify(grammar->LoadDictation(nullptr,SPLO_STATIC),L"加载离线听写语言包");
        verify(grammar->SetDictationState(SPRS_ACTIVE),L"启动听写");
        const auto limit=GetTickCount64()+6000+mono.size()/12;
        bool done=false;
        while(!done && GetTickCount64()<limit){
            HRESULT wait=ctx->WaitForNotifyEvent(250);
            verify(wait,L"等待识别结果");
            if(wait!=S_OK)continue;
            for(;;){
                Event event;
                ULONG count=0;
                verify(ctx->GetEvents(1,&event,&count),L"读取识别事件");
                if(!count)break;
                if(event.eEventId==SPEI_END_SR_STREAM)done=true;
                if(event.eEventId!=SPEI_RECOGNITION || !event.lParam)continue;
                auto* rec=reinterpret_cast<ISpRecoResult*>(event.lParam);
                wchar_t* raw=nullptr;
                if(SUCCEEDED(rec->GetText(0,static_cast<ULONG>(SP_GETWHOLEPHRASE),TRUE,&raw,nullptr)) && raw){
                    if(en && !result.text.empty())result.text+=L' ';
                    result.text+=raw;
                    CoTaskMemFree(raw);
                }
            }
        }
        grammar->SetDictationState(SPRS_INACTIVE);
        engine->SetRecoState(SPRST_INACTIVE_WITH_PURGE);
        if(!done)return {L"",L"本地识别超时，请缩短这一句"};
        if(result.text.empty())result.error=L"没听清，请靠近遥控器再说一次";
    } catch(const Failure& x){
        wchar_t msg[144]{};
        swprintf_s(msg,L"%s · 0x%08X",x.at,static_cast<unsigned>(x.status));
        result.error=msg;
    } catch(...){result.error=L"本地识别不可用";}
    return result;
}
#ifdef RT_TEST
PCM synth(const std::wstring& text,bool en) {
    try {
        Stream s;
        {
            auto voice=object<ISpVoice>(CLSID_SpVoice);
            auto token=language(en,true);
            verify(voice->SetVoice(token.Get()),L"test voice");
            verify(voice->SetOutput(s.speech.Get(),FALSE),L"test stream");
            verify(voice->Speak(text.c_str(),SPF_IS_NOT_XML,nullptr),L"test speak");
        }
        STATSTG info{};
        verify(s.mem->Stat(&info,STATFLAG_NONAME),L"stream size");
        s.rewind();
        PCM samples(info.cbSize.LowPart/2);
        verify(s.mem->Read(samples.data(),info.cbSize.LowPart,nullptr),L"read test stream");
        return samples;
    }catch(const Failure& x){wprintf(L"Synthesis failed: %s %08X\n",x.at,(unsigned)x.status);return {};}
}
#endif
}