#pragma once
#include "speech.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
namespace rt {
using Bytes = std::vector<uint8_t>;
using Ms = unsigned long long;
// IMA ADPCM, continuous high nibble first for Chromecast Remote, ATV Voice v1.
struct Decoder {
    int pred=0, index=0;
    int16_t step(unsigned n) {
        constexpr int quant[] = {
            7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,
            60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,
            337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,
            1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,
            4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,
            15289,16818,18500,20350,22385,24623,27086,29794,32767
        };
        constexpr int delta[]={-1,-1,-1,-1,2,4,6,8};
        int s=quant[index];
        int diff=(s>>3)+((n&4)?s:0)+((n&2)?(s>>1):0)+((n&1)?(s>>2):0);
        pred=std::clamp(pred+((n&8)?-diff:diff),-32768,32767);
        index=std::clamp(index+delta[n&7],0,88);
        return static_cast<int16_t>(pred);
    }
    PCM decode(std::span<const uint8_t> packet,bool halfRate){
        PCM out;out.reserve(packet.size()*(halfRate?4:2));
        for(uint8_t b:packet)for(unsigned n:{unsigned(b>>4),unsigned(b&15)}){
            int old=pred;
            int16_t val=step(n);
            if(halfRate)out.push_back(static_cast<int16_t>((old+val)/2));
            out.push_back(val);
        }
        return out;
    }
};
struct Edge {
    bool begin=false,end=false;
    Bytes command;
};
// Diagnostics only: wire/protocol behaviour of Voice is unchanged.
struct VoiceDiagnostics {
    bool controlSeen=false;
    unsigned controlCount=0;
    uint8_t lastOpcode=0,lastVersion=0,lastCodec=0,lastStream=0; // bytes of latest control packet
    unsigned unsupportedCodecCount=0; // control 0x04 with codec other than 1/2
    uint8_t lastRejectedCodec=0;      // codec byte of the most recent rejected 0x04 control
    bool rejectedCodecSeen=false;     // true once any control 0x04 codec has been rejected
    unsigned droppedAudioCount=0;     // audio packet empty or >512 bytes
    unsigned lastAudioLen=0;          // byte length of latest audio notification
    unsigned lastDroppedLen=0;        // byte length of the most recent dropped audio notification
    uint8_t expireReason=0;           // 0 none, 1 total>=58.5s, 2 gap>2.4s
};
struct Voice {
    Decoder dec;
    bool live=false,halfRate=false;
    std::optional<uint8_t> stream;
    Ms began=0,last=0;
    mutable VoiceDiagnostics diag;
    static Bytes caps(){return {0x0a,1,0,0,3,3};}
    Edge stop(){
        Edge e{false,live,{}};
        if(stream)e.command={0x0d,*stream};
        // Reset protocol state only; diagnostic counters survive across stops.
        live=false;halfRate=false;stream.reset();began=last=0;dec={};
        return e;
    }
    Edge control(std::span<const uint8_t> d,Ms now){
        if(d.empty())return {};
        diag.controlSeen=true;
        ++diag.controlCount;
        diag.lastOpcode=d[0];
        diag.lastVersion=d.size()>1?d[1]:0;
        diag.lastCodec=d.size()>2?d[2]:0;
        diag.lastStream=d.size()>3?d[3]:0;
        switch(d[0]){
        case 0x0b: // capabilities, no audio input until a physical press
            return {};
        case 0x08:case 0x0c:
            if(live)return {};
            live=true;began=last=now;diag.expireReason=0;
            return {true,false,{0x0c,0}};
        case 0x04:{
            if(d.size()<4)return {};
            if(d[2]!=1 && d[2]!=2){++diag.unsupportedCodecCount;diag.lastRejectedCodec=d[2];diag.rejectedCodecSeen=true;return {false,false,{0x0d,d[3]}};}
            if(live && stream==d[3])return {};
            Edge e;
            if(stream)e=stop();
            e.begin=!live;
            if(e.begin)began=now;
            last=now;live=true;halfRate=d[2]==1;stream=d[3];dec={};diag.expireReason=0;
            return e;
        }
        case 0x0a:
            if(live && d.size()>=7){
                dec.pred=static_cast<int16_t>((int(d[4])<<8)|d[5]);
                dec.index=std::min(88,int(d[6]));
            }
            return {};
        case 0:return stop();
        default:return {};
        }
    }
    PCM audio(std::span<const uint8_t> d,Ms now){
        diag.lastAudioLen=unsigned(d.size());
        if(!live)return {};
        if(d.empty()||d.size()>512){++diag.droppedAudioCount;diag.lastDroppedLen=unsigned(d.size());return {};}
        last=now;return dec.decode(d,halfRate);
    }
    bool expired(Ms t) const {
        if(!live)return false;
        if(t-began>=58500){diag.expireReason=1;return true;}
        if(t-last>2400){diag.expireReason=2;return true;}
        return false;
    }
};
enum class Key {Unknown,Up,Down,Left,Right,Ok,Back,Home,YouTube,Netflix,VolumeUp,VolumeDown,Mute,Voice};
inline constexpr size_t mappedKeyCount=size_t(Key::Netflix)+1;
inline bool horizontal(Key k){return k==Key::Left||k==Key::Right;}
inline bool projectPair(Key a,Key b){return (a==Key::Home&&horizontal(b))||(b==Key::Home&&horizontal(a));}
inline const wchar_t* keyLabel(Key k){
    switch(k){
        case Key::Up:return L"上";case Key::Down:return L"下";
        case Key::Left:return L"左";case Key::Right:return L"右";
        case Key::Ok:return L"OK";case Key::Back:return L"返回";
        case Key::Home:return L"主页";case Key::YouTube:return L"YouTube";case Key::Netflix:return L"Netflix";
        case Key::VolumeUp:return L"音量 +";
        case Key::VolumeDown:return L"音量 −";case Key::Mute:return L"静音";
        case Key::Voice:return L"语音";default:return L"其他按键";
    }
}
inline Key consumer(unsigned u){
    switch(u){
        case 0x41:return Key::Ok;case 0x42:return Key::Up;case 0x43:return Key::Down;
        case 0x44:return Key::Left;case 0x45:return Key::Right;
        case 0x224:return Key::Back;case 0x223:return Key::Home;
        case 0x77:return Key::YouTube;case 0x78:return Key::Netflix;
        case 0xe9:return Key::VolumeUp;case 0xea:return Key::VolumeDown;
        case 0xe2:return Key::Mute;case 0xcf:case 0x221:return Key::Voice;
        default:return Key::Unknown;
    }
}
}