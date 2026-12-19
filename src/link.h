#pragma once
#include "protocol.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>
namespace rt {
enum class Type {Info,Connected,Lost,Start,Sound,End,Cancel,Down,Up,Caps,KeyCancel,KeyStatus};
struct Signal {
    Type type;
    Key key=Key::Unknown;
    PCM pcm{};
    std::wstring info{};
};
using Callback=std::function<void(Signal)>;
struct Link {
    std::jthread thread;
    void start(Callback fn,bool keysOnly=false);
    void stop(){thread.request_stop();}
};
struct DeviceInfo { unsigned matches=0;bool hidReadable=false; };
DeviceInfo probeDevice();
int checkGatt();
}