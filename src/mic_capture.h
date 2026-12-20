#pragma once
#include "speech.h"
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <string_view>
namespace rt {
// All WASAPI interfaces are owned and released by the engine's COM worker.
bool eligibleMic(std::wstring_view name, bool microphone);
class MicCapture {
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Microsoft::WRL::ComPtr<IAudioCaptureClient> source;
public:
    static constexpr size_t maxSamples=16000*60;
    MicCapture()=default;
    MicCapture(const MicCapture&)=delete;
    MicCapture& operator=(const MicCapture&)=delete;
    ~MicCapture(){close();}
    bool open(std::wstring& chosen);
    bool pump(PCM& pcm,int& peak);
    void close() noexcept;
};
}
