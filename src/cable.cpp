#include "cable.h"
#include <functiondiscoverykeys_devpkey.h>
#include <algorithm>
namespace rt {
using Microsoft::WRL::ComPtr;
namespace {
bool matches(IMMDevice* d,const wchar_t* wanted){
    if(!d)return false;
    ComPtr<IPropertyStore> properties;
    if(FAILED(d->OpenPropertyStore(STGM_READ,&properties)))return false;
    PROPVARIANT v{};
    bool ok=SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName,&v))&&v.vt==VT_LPWSTR&&v.pwszVal&&_wcsicmp(v.pwszVal,wanted)==0;
    PropVariantClear(&v);return ok;
}
ComPtr<IMMDevice> findEndpoint(IMMDeviceEnumerator* e,EDataFlow flow,const wchar_t* wanted){
    ComPtr<IMMDeviceCollection> items;
    if(FAILED(e->EnumAudioEndpoints(flow,DEVICE_STATE_ACTIVE,&items)))return {};
    UINT n=0;items->GetCount(&n);
    ComPtr<IMMDevice> one;
    for(UINT i=0;i<n;++i){
        ComPtr<IMMDevice> dev;
        if(FAILED(items->Item(i,&dev))||!matches(dev.Get(),wanted))continue;
        if(one)return {};
        one=dev;
    }
    return one;
}
}
CableStatus Cable::open(){
    close();
    CableStatus s;
    ComPtr<IMMDeviceEnumerator> e;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&e))))return s;
    const wchar_t* out=L"CABLE Output (VB-Audio Virtual Cable)";
    auto sink=findEndpoint(e.Get(),eRender,L"CABLE Input (VB-Audio Virtual Cable)");
    auto source=findEndpoint(e.Get(),eCapture,out);
    s.input=sink!=nullptr;s.output=source!=nullptr;
    ComPtr<IMMDevice> current;
    if(SUCCEEDED(e->GetDefaultAudioEndpoint(eCapture,eConsole,&current)))s.systemDefault=matches(current.Get(),out);
    if(!sink||!source)return s;
    s.initialization=sink->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,reinterpret_cast<void**>(client.GetAddressOf()));
    if(FAILED(s.initialization))return s;
    WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,16000,32000,2,16,0};
    s.initialization=client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|AUDCLNT_STREAMFLAGS_NOPERSIST,
        1800000,0,&fmt,nullptr);
    if(SUCCEEDED(s.initialization))s.initialization=client->GetBufferSize(&buffer);
    if(SUCCEEDED(s.initialization))s.initialization=client->GetService(IID_PPV_ARGS(&renderer));
    if(FAILED(s.initialization))close();
    return s;
}
void Cable::close() noexcept {
    if(client&&playing)client->Stop();
    playing=false;renderer.Reset();client.Reset();buffer=0;
}
bool Cable::pump(const PCM& data,size_t& pos,bool finished,bool& drained){
    drained=false;
    UINT32 queued=0;
    if(!client||!renderer||FAILED(client->GetCurrentPadding(&queued))||queued>buffer||pos>data.size())return false;
    UINT32 n=static_cast<UINT32>(std::min<size_t>(buffer-queued,data.size()-pos));
    if(!n){
        drained=finished&&queued==0&&pos==data.size();
        return true;
    }
    BYTE* dst=nullptr;
    if(FAILED(renderer->GetBuffer(n,&dst)))return false;
    memcpy(dst,data.data()+pos,n*2);
    if(FAILED(renderer->ReleaseBuffer(n,0)))return false;
    pos+=n;
    if(!playing){
        if(FAILED(client->Start()))return false;
        playing=true;
    }
    return true;
}
}