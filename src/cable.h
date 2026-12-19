#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include "speech.h"
namespace rt {
struct CableStatus {
    bool output=false,input=false,systemDefault=false;
    HRESULT initialization=S_FALSE;
};
class Cable {
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Microsoft::WRL::ComPtr<IAudioRenderClient> renderer;
    UINT32 buffer=0;
    bool playing=false;
public:
    ~Cable(){close();}
    CableStatus open();
    void close() noexcept;
    bool pump(const PCM& data,size_t& pos,bool finished,bool& drained);
};
}