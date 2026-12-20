#pragma once
#include "protocol.h"
#include <charconv>
#include <string_view>
#include <array>
namespace rt {
enum class Notice {None,Key,Detached,Unavailable,Cancel};
inline Key selector(unsigned);
struct Reading {
    Notice kind{};
    unsigned channel=0;
    unsigned code=0;
    unsigned length=0,second=0;
};
// Diagnostics only: strict accept/reject semantics of parseNotice stay unchanged.
struct KeyDiagnostics {
    unsigned reports=0;          // total `report ...` lines seen
    unsigned ignoredHandle=0;    // report rejected because handle != 0x29
    unsigned badShape=0;         // malformed length/hex/selector/padding
    unsigned truncated=0;        // `truncated` lines (sensitive logging missing)
    unsigned detached=0;         // `unbound` lines
    unsigned accepted=0;         // valid Key/Cancel reports after the 0x29 filter
    unsigned lastHandle=0;       // hex handle of the last report line
    unsigned lastLen=0;          // payload byte length of the last report
    unsigned lastCode=0, second=0; // selector values of the last accepted report
};
inline Reading parseNotice(std::string_view line,KeyDiagnostics* diag){
    if(line=="truncated"){if(diag)++diag->truncated;return {Notice::Unavailable};}
    if(line=="unbound"){if(diag)++diag->detached;return {Notice::Detached};}
    if(!line.starts_with("report "))return {};
    if(diag)++diag->reports;
    line.remove_prefix(7);
    auto split=line.find(' ');
    if(split==line.npos||!split||split>4){if(diag)++diag->badShape;return {};}
    unsigned handle=0;
    const char* end=line.data()+split;
    auto result=std::from_chars(line.data(),end,handle,16);
    if(result.ptr!=end||result.ec!=std::errc{}){if(diag)++diag->badShape;return {};}
    if(diag)diag->lastHandle=handle;
    // 18D1:9450 A0 26.2, report 1 at ATT 0x29. 0x1D is battery, not a key.
    if(handle!=0x29){if(diag)++diag->ignoredHandle;return {};}
    line.remove_prefix(split+1);
    if(line.empty()||line.size()%2||line.size()>16){if(diag){++diag->badShape;diag->lastLen=unsigned((line.size()+1)/2);}return {};}
    std::array<uint8_t,8> bytes{};
    unsigned size=unsigned(line.size()/2);
    if(diag)diag->lastLen=size;
    for(unsigned i=0;i<size;i++){
        auto p=line.data()+i*2;
        auto conv=std::from_chars(p,p+2,bytes[i],16);
        if(conv.ptr!=p+2||conv.ec!=std::errc{}){if(diag)++diag->badShape;return {};}
    }
    // HOGP characteristic values have no leading report ID. The Windows sample
    // for A0 26.2 has the selector in slot 0, followed by seven padding bytes.
    if(size!=1&&size!=2&&size!=8){if(diag)++diag->badShape;return {};}
    if(bytes[0]>17||bytes[1]>17){if(diag)++diag->badShape;return {};}
    for(unsigned j=2;j<size;++j)if(bytes[j]){if(diag)++diag->badShape;return {};}
    // Only Home + left/right is allowed to consume two simultaneous slots.
    // A release of an unrelated chord must never be interpreted as Send.
    if(bytes[1]){
        if(!projectPair(selector(bytes[0]),selector(bytes[1]))){if(diag){++diag->accepted;diag->lastCode=bytes[0];diag->second=bytes[1];}return {Notice::Cancel,handle};}
        if(bytes[1]==10)std::swap(bytes[0],bytes[1]);
    }
    if(diag){++diag->accepted;diag->lastCode=bytes[0];diag->second=bytes[1];}
    return {Notice::Key,handle,bytes[0],size,bytes[1]};
}
inline Reading parseNotice(std::string_view line){return parseNotice(line,nullptr);}
// This remote uses a selector array, not a bit mask. Zero releases the held key.
inline Key selector(unsigned n){
    constexpr Key entries[]={Key::Unknown,Key::Unknown,Key::Unknown,Key::Up,Key::Down,
        Key::Left,Key::Right,Key::Ok,Key::Mute,Key::Voice,Key::Home,Key::Back,
        Key::VolumeUp,Key::VolumeDown,Key::YouTube,Key::Netflix};
    return n<std::size(entries)?entries[n]:Key::Unknown;
}

// One source owns each physical key until a connection reset. In particular
// a second, delayed representation of the same OK press cannot send twice.
enum class Route : uint8_t { None, Native, Service };
struct KeyMux {
    struct Slot { Route route=Route::None; bool down=false; };
    std::array<Slot,mappedKeyCount> slots{};
    std::array<Key,2> held{};
    bool waitRelease=false;
    void clear(){slots={};held={};waitRelease=false;}
    template<class Send> void edge(Key k,bool down,Route r,Send send){
        const unsigned i=unsigned(k);
        if(!i||i>=slots.size())return;
        auto& state=slots[i];
        if(state.route==Route::None&&down)state.route=r;
        if(state.route!=r||state.down==down)return;
        state.down=down;
        send(k,down);
    }
    template<class Send,class Cancel> void report(Reading msg,Send send,Cancel cancel){
        if(msg.channel!=0x29)return;
        if(msg.kind==Notice::Cancel){
            for(Key k:held)if(k!=Key::Unknown&&slots[unsigned(k)].route==Route::Service){
                slots[unsigned(k)].down=false;cancel(k);
            }
            held={};waitRelease=true;return;
        }
        if(msg.kind!=Notice::Key)return;
        if(waitRelease){if(!msg.code&&!msg.second)waitRelease=false;return;}
        auto mapped=[](unsigned code){
            Key key=selector(code);
            return unsigned(key)<mappedKeyCount?key:Key::Unknown;
        };
        std::array<Key,2> now={mapped(msg.code),mapped(msg.second)};
        const bool pair=held[1]!=Key::Unknown;
        // No zero between Home and a direction: treat the second selector as
        // an overlapping press, preserving the first until a release arrives.
        if(!pair&&now[1]==Key::Unknown&&held[0]==Key::Home&&horizontal(now[0])){
            now[1]=now[0];now[0]=Key::Home;
        }
        for(Key old:held){
            if(old==Key::Unknown||old==now[0]||old==now[1])continue;
            if(!msg.code||(pair&&(now[0]==held[0]||now[0]==held[1]))){
                edge(old,false,Route::Service,send);
            }else if(slots[unsigned(old)].route==Route::Service){
                slots[unsigned(old)].down=false;cancel(old);
            }
        }
        for(Key k:now)if(k!=Key::Unknown&&k!=held[0]&&k!=held[1])
            edge(k,true,Route::Service,send);
        held=now;
    }
};
}
