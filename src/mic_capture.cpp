#include <initguid.h>
#include "mic_capture.h"
#include <functiondiscoverykeys_devpkey.h>
#include <algorithm>
#include <cwctype>
namespace rt {
using Microsoft::WRL::ComPtr;

bool eligibleMic(std::wstring_view name,bool microphone){
    if(!microphone||name.empty())return false;
    std::wstring lower(name);
    for(auto& ch:lower)ch=static_cast<wchar_t>(towlower(ch));
    for(auto bad:{L"cable",L"virtual",L"loopback",L"stereo mix",L"what u hear",
                  L"voicemeeter",L"虚拟",L"回环",L"立体声混音"})
        if(lower.find(bad)!=std::wstring::npos)return false;
    return true;
}

static std::wstring micName(IMMDevice* dev){
    DWORD status=0;
    ComPtr<IPropertyStore> props;
    if(FAILED(dev->GetState(&status))||status!=DEVICE_STATE_ACTIVE||
       FAILED(dev->OpenPropertyStore(STGM_READ,&props)))return {};
    PROPVARIANT val{};
    if(FAILED(props->GetValue(PKEY_AudioEndpoint_FormFactor,&val)))return {};
    bool microphone=val.vt==VT_UI4&&(val.ulVal==Microphone||val.ulVal==Headset||
                                    val.ulVal==Handset);
    PropVariantClear(&val);
    if(FAILED(props->GetValue(PKEY_Device_FriendlyName,&val)))return {};
    std::wstring name;
    if(val.vt==VT_LPWSTR&&val.pwszVal&&eligibleMic(val.pwszVal,microphone))name=val.pwszVal;
    PropVariantClear(&val);
    return name;
}

bool MicCapture::open(std::wstring& chosen){
    close();
    ComPtr<IMMDeviceEnumerator> devices;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&devices))))return false;
    auto start=[&](IMMDevice* dev){
        auto name=micName(dev);
        if(name.empty())return false;
        ComPtr<IAudioClient> c;
        ComPtr<IAudioCaptureClient> capture;
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,16000,32000,2,16,0};
        if(FAILED(dev->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
                                reinterpret_cast<void**>(c.GetAddressOf())))||
           FAILED(c->Initialize(AUDCLNT_SHAREMODE_SHARED,
               AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|
               AUDCLNT_STREAMFLAGS_NOPERSIST,1500000,0,&fmt,nullptr))||
           FAILED(c->GetService(IID_PPV_ARGS(&capture)))||FAILED(c->Start()))return false;
        client=std::move(c);source=std::move(capture);chosen=std::move(name);
        return true;
    };
    ComPtr<IMMDevice> preferred;
    if(SUCCEEDED(devices->GetDefaultAudioEndpoint(eCapture,eConsole,&preferred))&&preferred&&start(preferred.Get()))
        return true;
    ComPtr<IMMDeviceCollection> list;
    UINT count=0;
    if(FAILED(devices->EnumAudioEndpoints(eCapture,DEVICE_STATE_ACTIVE,&list))||
       FAILED(list->GetCount(&count)))return false;
    for(UINT i=0;i<count;++i){
        ComPtr<IMMDevice> dev;
        if(SUCCEEDED(list->Item(i,&dev))&&dev&&start(dev.Get()))return true;
    }
    return false;
}

bool MicCapture::pump(PCM& pcm,int& peak){
    if(!source)return false;
    peak=0;
    // Bounded reads so cancellation and focus checks cannot starve.
    for(unsigned i=0;i<32&&pcm.size()<maxSamples;++i){
        UINT32 n=0;
        if(FAILED(source->GetNextPacketSize(&n)))return false;
        if(!n)break;
        BYTE* data=nullptr;
        DWORD flags=0;
        auto hr=source->GetBuffer(&data,&n,&flags,nullptr,nullptr);
        if(hr==AUDCLNT_S_BUFFER_EMPTY)break;
        if(FAILED(hr))return false;
        const bool silent=(flags&AUDCLNT_BUFFERFLAGS_SILENT)!=0;
        const auto count=std::min<size_t>(n,maxSamples-pcm.size());
        if(!silent&&!data){source->ReleaseBuffer(n);return false;}
        const auto* samples=reinterpret_cast<const int16_t*>(data);
        for(size_t j=0;j<count;++j){
            int16_t v=silent?int16_t(0):samples[j];
            pcm.push_back(v);
            peak=std::max(peak,std::abs(int(v)));
        }
        if(FAILED(source->ReleaseBuffer(n)))return false;
    }
    return true;
}

void MicCapture::close() noexcept{
    if(client)client->Stop();
    source.Reset();client.Reset();
}
}
