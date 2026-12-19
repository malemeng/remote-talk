#pragma once
#include "controls.h"
#include "mimo.h"
#include "cable.h"
#include "components.h"
#include "link.h"
#include <condition_variable>
#include <mutex>
#include <deque>
#include <algorithm>
namespace rt {
enum class Mode { Codex, Offline, English, MiMo, CableOnly };
enum class Phase { Idle,Starting,Listening,Finishing,Recognizing };
struct State {
    Mode mode=Mode::Codex;
    bool testing=false, tested=false, caps=false, spoke=false;
    unsigned frames=0, peak=0, downMask=0, seen=0;
    Ms testStart=0;
    bool ready=false,paused=false,nav=true,autofocus=true,keyReady=false,other=false;
    Phase phase=Phase::Idle;
    CableStatus cable;
    Components components;
    int level=0;
    Ms at=0;
    std::wstring link=L"正在查找谷歌遥控器",note=L"等待遥控器",result;
};
struct Envelope {Signal signal;HWND window;Ms at;bool saveAnchor=false;};
struct Secret {
    std::wstring key;
    Region region=Region::China;
    void clear(){if(!key.empty())SecureZeroMemory(key.data(),key.size()*sizeof(wchar_t));key.clear();}
    Secret(){key.reserve(500);}
    Secret(const Secret&)=delete;
    ~Secret(){clear();}
};
struct Engine {
    HWND window{};
    State state;
    Secret cloud;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Envelope> q;
    bool reset=false,activeLink=false,busy=false;
    std::atomic<bool> quitting=false;
    std::jthread processor;
    Link link;
    static constexpr UINT update=WM_APP+20;
    void changed(){PostMessageW(window,update,0,0);}
    State snapshot(){std::scoped_lock guard(mu);return state;}
    void message(const std::wstring& s){std::scoped_lock guard(mu);state.note=s;changed();}
    void settings(Mode mode,bool focus,bool nav){
        std::scoped_lock guard(mu);
        if(state.phase!=Phase::Idle||busy)return;
        state.mode=mode;state.autofocus=focus;state.nav=nav;
        if(mode!=Mode::MiMo){cloud.clear();state.keyReady=false;}
        state.note=mode==Mode::MiMo?L"MiMo 仅在前台编程窗口中按住说话时使用":L"已更新 · 仅在编程窗口响应";
        changed();
    }
    void forgetCloud(Region region){
        std::scoped_lock guard(mu);
        if(state.keyReady&&cloud.region==region){
            cloud.clear();state.keyReady=false;
            if(state.mode==Mode::MiMo)state.mode=Mode::Offline;
            state.note=L"已删除本机密钥，已切换为本地听写";
            changed();
        }
    }
    bool enableCloud(const Secret& value){
        std::scoped_lock guard(mu);
        if(state.phase!=Phase::Idle||busy||!validKey(value.key,value.region))return false;
        cloud.clear();cloud.key=value.key;cloud.region=value.region;
        state.keyReady=true;state.mode=Mode::MiMo;
        state.note=L"已启用 MiMo · 松开语音键后上传";
        changed();return true;
    }
    bool beginTest(){
        {
            std::scoped_lock guard(mu);
            if(state.other||state.testing||state.phase!=Phase::Idle||busy)return false;
            state.paused=false;state.testing=true;state.tested=false;state.testStart=GetTickCount64();
            state.caps=state.ready;state.spoke=false;state.frames=state.peak=state.downMask=state.seen=0;
            state.level=0;state.note=L"检测中 · 不发送快捷键";q.clear();
        }
        changed();return true;
    }
    void finishTest(){
        {
            std::scoped_lock guard(mu);
            if(!state.testing)return;
            state.paused=true;state.testing=false;state.tested=true;state.level=0;
        }
        stopLink();
    }
    void stopLink(){
        link.stop();activeLink=false;
        {std::scoped_lock guard(mu);reset=true;q.clear();state.ready=false;state.link=state.other?L"请先从托盘退出 10RemoteHub":L"已暂停";}
        cv.notify_one();changed();
    }
    void updateLink(bool other){
        bool inhibit;
        {std::scoped_lock guard(mu);
            state.other=other;inhibit=other||state.paused||quitting;
            if(inhibit){state.ready=false;state.link=other?L"请先从托盘退出 10RemoteHub":L"已暂停";}
        }
        if(inhibit){if(snapshot().testing)finishTest();else if(activeLink)stopLink();return;}
        if(!activeLink){
            activeLink=true;
            link.start([this](Signal e){push(std::move(e));});
        }
    }
    void push(Signal e,bool save=false){
        HWND fg=GetForegroundWindow();Ms now=GetTickCount64();
        {std::scoped_lock guard(mu);
            if(quitting||state.paused||state.other)return;
            if(state.testing){
                if(now-state.testStart>86000)return;
                if(e.type==Type::Connected||e.type==Type::Lost){
                    state.ready=e.type==Type::Connected;
                    state.link=e.info;state.downMask=0;
                }
                if(e.type==Type::Caps)state.caps=true;
                if(e.type==Type::KeyStatus)state.link=e.info;
                if(e.type==Type::KeyCancel)state.downMask=0;
                if(e.type==Type::Sound){
                    ++state.frames;
                    unsigned p=0;
                    for(auto n:e.pcm)p=std::max(p,unsigned(abs(int(n))));
                    state.peak=std::max(state.peak,p);state.level=std::min(100,int(p/140));
                    if(state.frames%4!=1)return;
                }
                if(e.type==Type::End||e.type==Type::Cancel){state.spoke=state.frames!=0;state.level=0;}
                const auto id=unsigned(e.key);
                if(id>0&&id<mappedKeyCount){
                    if(e.type==Type::Down)state.downMask|=1u<<id;
                    if(e.type==Type::Up){
                        state.seen|=state.downMask&(1u<<id);
                        state.downMask&=~(1u<<id);
                    }
                }
                changed();return;
            }
            if(q.size()>600){q.clear();reset=true;}
            else q.push_back({std::move(e),fg,now,save});
        }
        cv.notify_one();
    }
    void start(HWND h);
    void work();
    void stop(){
        quitting=true;link.stop();cv.notify_all();
        if(processor.joinable())processor.join();
        if(link.thread.joinable())link.thread.join();
    }
    ~Engine(){stop();}
};
}