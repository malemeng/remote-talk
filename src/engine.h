#pragma once
#include "controls.h"
#include "mimo.h"
#include "key_store.h"
#include "navigation.h"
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
inline bool micMode(Mode mode){
    return mode==Mode::Offline||mode==Mode::English||mode==Mode::MiMo;
}
inline bool isolateLocal(bool local,Type kind){
    return local&&kind!=Type::Connected&&kind!=Type::Lost;
}
inline bool endOnBleLoss(bool taking,bool local){return taking&&!local;}
struct State {
    bool localMic=false;
    std::wstring micBinding,micNote;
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
    std::wstring testDiagnostic,abortReason;
};
inline bool testPassed(const State& s){return testPassedCounts(s.frames,s.peak,s.seen);}
struct Envelope {Signal signal;HWND window;Ms at;bool saveAnchor=false,micToggle=false;uint64_t micEpoch=0;};
inline void discardMicToggles(std::deque<Envelope>& pending,uint64_t& generation){
    ++generation; // Invalidate commands already swapped into the worker's private batch.
    std::erase_if(pending,[](const Envelope& e){return e.micToggle;});
}
struct Secret {
    std::wstring key;
    Region region=Region::China;
    bool remembered=false;
    void leaveCloud(){if(!remembered)clear();}
    void clear(){remembered=false;if(!key.empty())SecureZeroMemory(key.data(),key.size()*sizeof(wchar_t));key.clear();}
    Secret(){key.reserve(500);}
    Secret(const Secret&)=delete;
    ~Secret(){clear();}
};
inline const wchar_t* modeToken(Mode mode){
    switch(mode){
        case Mode::Codex:return L"Codex";
        case Mode::Offline:return L"Offline";
        case Mode::English:return L"English";
        case Mode::MiMo:return L"MiMo";
        case Mode::CableOnly:return L"CableOnly";
    }
    return L"Offline";
}
inline Mode restoreMode(std::wstring_view token,bool available,bool invalid){
    if(invalid)return Mode::Offline;
    if(token.empty())return available?Mode::MiMo:Mode::Codex;
    if(token==L"MiMo")return available?Mode::MiMo:Mode::Offline;
    for(auto mode:{Mode::Offline,Mode::English,Mode::CableOnly,Mode::Codex})
        if(token==modeToken(mode))return mode;
    return Mode::Offline;
}
// Called before starting either worker. Never starts capture or makes a network request.
inline void restoreVoice(const KeyStore& store,State& state,Secret& cloud){
    const auto token=readVoiceMode();
    cloud.clear();cloud.region=store.recent();
    const bool saved=store.exists(cloud.region);
    state.keyReady=saved&&store.load(cloud.region,cloud.key)&&validKey(cloud.key,cloud.region);
    if(!state.keyReady)cloud.clear();
    cloud.remembered=state.keyReady;
    state.mode=restoreMode(token,state.keyReady,saved&&!state.keyReady);
    if(!state.keyReady&&(saved||token==L"MiMo"))
        state.micNote=L"MiMo 密钥缺失或载入失败，已切换本地听写";
    else if(state.mode==Mode::MiMo)
        state.micNote=L"已恢复 MiMo · 录音结束后上传至所选区域";
    else state.micNote.clear();
}
struct Engine {
    uint64_t micEpoch=0;
    HWND window{};
    State state;
    Secret cloud;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Envelope> q;
    bool reset=false,activeLink=false,busy=false,acceptFinalDiag=false;
    unsigned long long linkEpoch=0,diagEpoch=0;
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
        // Runtime settings cannot silently switch into cloud mode.
        if(mode==Mode::MiMo&&state.mode!=Mode::MiMo)return;
        const bool modeChanged=state.mode!=mode;
        state.micNote.clear();state.mode=mode;state.autofocus=focus;state.nav=nav;
        if(mode!=Mode::MiMo){cloud.leaveCloud();state.keyReady=cloud.remembered;}
        if(modeChanged&&!writeVoiceMode(modeToken(mode)))state.micNote=L"模式保存失败，重启前请检查设置";
        state.note=mode==Mode::MiMo?L"MiMo 仅在前台编程窗口中按住说话时使用":L"已更新 · 仅在编程窗口响应";
        changed();
    }
    void forgetCloud(Region region){
        std::scoped_lock guard(mu);
        if(!cloud.key.empty()&&cloud.region==region){
            cloud.clear();state.keyReady=false;
            if(state.mode==Mode::MiMo){
                state.mode=Mode::Offline;
                writeVoiceMode(modeToken(state.mode));
                state.note=L"已删除本机密钥，已切换为本地听写";
            }else state.note=L"已删除此区域的本机密钥";
            state.micNote=state.note;
            changed();
        }
    }
    bool enableCloud(const Secret& value){
        std::scoped_lock guard(mu);
        if(state.phase!=Phase::Idle||busy||!validKey(value.key,value.region))return false;
        cloud.clear();cloud.key=value.key;cloud.region=value.region;cloud.remembered=value.remembered;
        state.micNote.clear();state.keyReady=true;state.mode=Mode::MiMo;
        state.note=cloud.remembered?L"MiMo 已启用 · 密钥已加密保存 · 录音结束后上传":
                                    L"MiMo 已启用 · 密钥仅本次使用 · 录音结束后上传";
        // A session-only key must not restore another saved region on restart.
        if(!writeVoiceMode(modeToken(cloud.remembered?Mode::MiMo:Mode::Offline)))
            state.micNote=L"模式保存失败，请检查本机设置";
        changed();return true;
    }
    bool beginTest(){
        {
            std::scoped_lock guard(mu);
            if(state.other||state.testing||state.phase!=Phase::Idle||busy)return false;
            state.paused=false;state.testing=true;state.tested=false;state.testStart=GetTickCount64();
            state.caps=state.ready;state.spoke=false;state.frames=state.peak=state.downMask=state.seen=0;
            state.level=0;state.testDiagnostic.clear();state.abortReason.clear();
            acceptFinalDiag=false;diagEpoch=0;
            state.note=L"检测中 · 不发送快捷键";q.clear();
        }
        changed();return true;
    }
    void finishTest(const std::wstring& reason={}){
        {
            std::scoped_lock guard(mu);
            if(!state.testing)return;
            state.paused=true;state.testing=false;state.tested=true;state.level=0;
            acceptFinalDiag=activeLink;diagEpoch=linkEpoch;
            if(!reason.empty())state.abortReason=reason;
        }
        stopLink();
    }
    void stopLink(){
        link.stop();activeLink=false;
        {std::scoped_lock guard(mu);reset=true;q.clear();state.ready=false;state.link=state.other?L"请先从托盘退出 10RemoteHub":L"已暂停";}
        cv.notify_one();changed();
    }
    void updateLink(bool other,const wchar_t* otherNote=nullptr){
        bool inhibit;
        std::wstring reason=other&&otherNote?otherNote:L"请先从托盘退出 10RemoteHub";
        {std::scoped_lock guard(mu);
            state.other=other;inhibit=other||state.paused||quitting;
            if(inhibit){state.ready=false;state.link=other?reason:L"已暂停";}
        }
        if(inhibit){if(snapshot().testing)finishTest(other?reason:std::wstring());else if(activeLink)stopLink();return;}
        if(!activeLink){
            activeLink=true;
            unsigned long long epoch=0;
            {std::scoped_lock guard(mu);acceptFinalDiag=false;epoch=++linkEpoch;}
            link.start([this,epoch](Signal e){push(std::move(e),false,epoch);});
        }
    }
    void push(Signal e,bool save=false,unsigned long long epoch=0){
        HWND fg=GetForegroundWindow();Ms now=GetTickCount64();
        {std::scoped_lock guard(mu);
            if(quitting)return;
            if(allowFinalDiag(acceptFinalDiag,diagEpoch,epoch,e.type)){
                state.testDiagnostic=e.info;changed();return;
            }
            if(state.paused||state.other)return;
            if(state.testing){
                if(now-state.testStart>86000)return;
                if(e.type==Type::Connected||e.type==Type::Lost){
                    state.ready=e.type==Type::Connected;
                    state.link=e.info;state.downMask=0;
                }
                if(e.type==Type::Caps)state.caps=true;
                if(e.type==Type::KeyStatus)state.link=e.info;
                if(e.type==Type::Diag){state.testDiagnostic=e.info;changed();return;}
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
            if(e.type==Type::Diag)return;
            if(q.size()>600){q.clear();reset=true;}
            else q.push_back({std::move(e),fg,now,save});
        }
        cv.notify_one();
    }
    void localHotkey(HWND target){
        std::scoped_lock guard(mu);
        if(quitting||state.testing)return;
        if(state.paused||state.other){
            state.micNote=L"请先恢复 Remote Talk，并退出冲突程序";changed();return;
        }
        if(!micMode(state.mode)){
            state.micNote=L"请先选择本地听写或 MiMo，再按语音键";changed();return;
        }
        if(state.phase!=Phase::Idle&&!state.localMic)return;
        if(state.phase==Phase::Recognizing)return;
        q.push_back({{Type::Info},target,GetTickCount64(),false,true,micEpoch});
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