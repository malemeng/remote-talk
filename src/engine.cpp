#include "engine.h"
#include "mic_capture.h"
#include "navigation.h"
#include <winrt/base.h>
#include <cmath>
#include <array>
#include <chrono>
namespace rt {
namespace {
struct Take {
    HWND target{};
    Ms start=0,feedFrom=0,stopAfter=0,lastPacket=0,release=0;
    bool ended=false,focusOK=false,local=false;
    std::wstring title;
    bool sameTarget() const {
        if(!target||GetForegroundWindow()!=target)return false;
        if(!local)return true;
        wchar_t buf[512]{};
        return GetWindowTextW(target,buf,512)>0&&title==buf;
    }
    Mode mode=Mode::Codex;
    PCM audio;
    size_t pos=0;
    bool routed() const {return mode==Mode::Codex||mode==Mode::CableOnly;}
    void clear(){
        if(!audio.empty())SecureZeroMemory(audio.data(),audio.size()*sizeof(int16_t));
        *this=Take{};
    }
};
}
void Engine::start(HWND h){
    window=h;
    processor=std::jthread([this]{
        try{
            winrt::init_apartment();
            work();
            winrt::uninit_apartment();
        }catch(...){
            std::scoped_lock guard(mu);
            state.phase=Phase::Idle;state.ready=false;state.paused=true;
            state.note=L"音频服务异常，请重启 Remote Talk";changed();
        }
    });
}
void Engine::work(){
    Cable sink;
    {auto s=sink.open();sink.close();auto c=checkComponents();std::scoped_lock guard(mu);state.cable=s;state.components=c;changed();}
    Chord hotkey;
    Take t;
    MicCapture mic;
    NavKeys keys;
    auto end=[&](const std::wstring& note){
        bool wasLocal=t.local;
        mic.close();hotkey.release();sink.close();t.clear();
        std::scoped_lock guard(mu);
        if(wasLocal||state.phase==Phase::Recognizing)discardMicToggles(q,micEpoch);
        state.phase=Phase::Idle;state.at=0;state.level=0;
        state.localMic=false;
        if(wasLocal)state.micNote=note;
        if(!note.empty())state.note=note;
        changed();
    };
    auto valid=[&](){
        std::scoped_lock guard(mu);return !quitting&&!reset&&!state.paused&&!state.other;
    };
    auto phase=[&](Phase p,const wchar_t* note){
        std::scoped_lock guard(mu);
        state.phase=p;state.at=t.start;state.note=note;changed();
    };
    auto start=[&](const Envelope& e){
        keys.clear();
        if(t.start)end(L"");
        if(!valid()||GetTickCount64()-e.at>1400)return;
        auto s=snapshot();
        if(!e.window||e.window!=GetForegroundWindow()||!allowed(e.window)){
            message(L"请先切到已支持的编程窗口");return;
        }
        t.start=t.lastPacket=e.at;t.target=e.window;t.mode=s.mode;
        {std::scoped_lock guard(mu);state.micNote.clear();}
        phase(Phase::Starting,L"正在定位对话框");
        t.focusOK=s.autofocus?focusComposer(t.target):focusedInput(t.target);
        if(!valid()||GetForegroundWindow()!=t.target){end(L"窗口已变化，已取消");return;}
        if(!t.focusOK&&(s.mode==Mode::Codex||s.mode==Mode::MiMo)){
            end(L"请点输入框后按 Ctrl+Alt+F8 记住位置");return;
        }
        if(t.routed()){
            auto c=sink.open();
            {std::scoped_lock guard(mu);state.cable=c;}
            if(c.initialization!=S_OK){end(L"未打开 VB-CABLE，可改用本地听写");return;}
            if(t.mode==Mode::Codex&&(!valid()||!hotkey.press(t.target))){
                end(L"听写未启动，请松开键盘上的修饰键");return;
            }
            t.feedFrom=GetTickCount64()+(t.mode==Mode::Codex?280:65);
        }
        t.audio.reserve(16000*60);
        phase(Phase::Listening,t.mode==Mode::MiMo?L"正在收音 · 松开后发送给小米 MiMo":L"正在收音 · 松开结束");
    };
    auto beginMic=[&](const Envelope& e){
        const auto s=snapshot();
        if(t.start||!valid()||s.testing||!micMode(s.mode)||GetTickCount64()-e.at>1400)return;
        keys.clear();resetNavigation();
        t.local=true;t.mode=s.mode;t.target=e.window;t.start=e.at;
        {std::scoped_lock guard(mu);state.localMic=true;state.micNote.clear();}
        phase(Phase::Starting,L"正在检查本机麦与输入框");
        wchar_t title[512]{};
        if(!e.window||GetForegroundWindow()!=e.window||!allowed(e.window)||
           GetWindowTextW(e.window,title,512)<=0){
            end(L"请先切到支持的编程窗口");return;
        }
        t.title=title;
        // K1 must not move focus out of a search field or a modal dialog.
        t.focusOK=focusedInput(t.target);
        if(!valid()||!t.sameTarget()||!t.focusOK){
            end(L"请先聚焦输入框（可按旋钮），再按语音键");return;
        }
        t.audio.reserve(MicCapture::maxSamples);
        std::wstring chosen;
        if(!mic.open(chosen)){end(L"未打开可用麦克风，请检查设备及麦克风权限");return;}
        if(!valid()||!t.sameTarget()){end(L"目标已变化，已取消录音");return;}
        t.start=t.lastPacket=GetTickCount64();
        auto note=chosen+(t.mode==Mode::MiMo?L" · 再按停止并上传 MiMo":L" · 再按停止转写");
        phase(Phase::Listening,note.c_str());
    };
    auto finalize=[&](const Envelope& e){
        if(!t.start||t.ended)return;
        if(t.local){
            mic.close();
            if(!t.sameTarget()){end(L"目标已变化，已取消本机听写");return;}
        }
        t.ended=true;t.release=e.at;
        if(t.audio.size()<2400){end(t.local?L"收音太短，请按一次说话，再按一次停止":L"收音太短，请按住麦克风说话");return;}
        if(t.local&&std::all_of(t.audio.begin(),t.audio.end(),[](int16_t v){return v==0;})){
            end(L"麦克风无声音，请检查静音和输入设备");return;
        }
        if(t.routed()){
            phase(Phase::Finishing,L"正在送出最后一段声音");
            t.audio.resize(t.audio.size()+1920,0);
            return;
        }
        if(!valid()){end(L"已取消");return;}
        phase(Phase::Recognizing,t.mode==Mode::MiMo?L"MiMo 正在转写":L"正在本机转写");
        Result r;
        if(t.mode==Mode::MiMo){
            if(!t.sameTarget()||!focusedInput(t.target)||!t.sameTarget()){end(L"输入目标已变化，未上传");return;}
            Secret current;
            {std::scoped_lock guard(mu);current.region=cloud.region;current.key=cloud.key;}
            if(!valid()){end(L"已取消");return;}
            r=requestMimo(t.audio,current.key,current.region);
        }else r=transcribe(t.audio,t.mode==Mode::English);
        if(!valid()){end(L"已取消");return;}
        if(!r.error.empty()){end(r.error);return;}
        {std::scoped_lock guard(mu);state.result=r.text;}
        bool inserted=t.focusOK&&t.sameTarget()&&insertText(t.target,r.text);
        end(inserted?L"已填入当前输入框，未发送":L"焦点已变，文字保留在这里，可点复制");
    };
    Ms lastLevel=0;
    while(!quitting){
        std::deque<Envelope> batch;bool cancelled;
        {
            std::unique_lock guard(mu);
            cv.wait_for(guard,std::chrono::milliseconds(t.start?10:keys.waiting()?20:750),[&]{return quitting||reset||!q.empty();});
            cancelled=reset;reset=false;batch.swap(q);busy=!batch.empty();
        }
        if(quitting)break;
        if(cancelled){keys.clear();resetNavigation();end(L"已停止本次输入");batch.clear();}
        for(auto& e:batch){
            if(!valid())break;
            auto& item=e.signal;
            if(e.micToggle){
                if(e.micEpoch!=micEpoch)continue;
                if(!t.start)beginMic(e);
                else if(t.local)finalize(e);
                continue;
            }
            if(isolateLocal(t.local,item.type))continue;
            if(e.saveAnchor){
                if(!t.start) message(remember(e.window)?L"已记住输入框，本次运行有效":L"请点进编程应用的输入框再按 Ctrl+Alt+F8");
                continue;
            }
            switch(item.type){
            case Type::Connected:case Type::Lost:{
                if(item.type==Type::Lost){keys.clear();resetNavigation();if(endOnBleLoss(t.start!=0,t.local))end(L"蓝牙已断开，已松开快捷键");}
                std::scoped_lock guard(mu);
                state.ready=item.type==Type::Connected;state.link=item.info;
                if(state.ready&&!t.local)state.note=L"按住麦克风键说话";changed();break;
            }
            case Type::KeyStatus:{
                std::scoped_lock guard(mu);state.link=item.info;state.note=item.info;changed();break;
            }
            case Type::KeyCancel:
                keys.cancel(item.key);resetNavigation();
                break;
            case Type::Start:start(e);break;
            case Type::Sound:{
                if(!t.start||t.ended)break;
                if(t.audio.size()+item.pcm.size()>16000*60){end(L"已达到单次输入时长上限");break;}
                int peak=0;
                for(int16_t n:item.pcm){
                    int val=std::clamp(int(n)*3,-32000,32000);
                    peak=std::max(peak,abs(val));t.audio.push_back(static_cast<int16_t>(val));
                }
                t.lastPacket=e.at;
                if(e.at-lastLevel>55){
                    std::scoped_lock guard(mu);
                    state.level=int(std::sqrt(peak/32768.0)*100);lastLevel=e.at;changed();
                }
                break;
            }
            case Type::End:finalize(e);break;
            case Type::Cancel:if(t.start)end(L"语音流超时，本次已结束");break;
            case Type::Down:case Type::Up:{
                if(item.key==Key::Unknown||unsigned(item.key)>=mappedKeyCount||t.start)break;
                auto name=std::wstring(L"「")+keyLabel(item.key)+L"」";
                if(!snapshot().nav){keys.clear();resetNavigation();message(name+L" 已收到 · 按键映射已关闭");break;}
                if(!e.window||e.window!=GetForegroundWindow()||GetTickCount64()-e.at>=700||!valid()){
                    keys.clear();resetNavigation();message(name+L" 已取消 · 窗口或输入状态变化");break;
                }
                auto g=keys.input(e.window,e.at,item.key,item.type==Type::Down);
                if(g==Gesture::None){
                    if(keys.waiting())message(L"主页 · 单按选项目，接左或右切对话");
                    else if(item.type==Type::Down)message(name+L" 按下 · "+item.info+L"通道");
                    break;
                }
                if(!allowed(e.window)){
                    resetNavigation();message(name+L" 已收到 · 切到编程窗口后执行映射");break;
                }
                auto note=handleGesture(e.window,g);
                message(name+(note.empty()?L" 已收到":L" "+note));
                break;
            }
            default:break;
            }
        }
        {std::scoped_lock guard(mu);busy=false;}
        if(!t.start){
            if(keys.waiting()){
                HWND fg=GetForegroundWindow();
                auto s=snapshot();
                if(!s.nav||s.testing||!s.ready||!valid()){keys.clear();resetNavigation();}
                else if(auto g=keys.elapsed(fg,GetTickCount64());g!=Gesture::None){
                    if(allowed(fg))message(handleGesture(fg,g));
                    else message(L"主页已收到 · 切到 Codex、Antigravity 或 Agent QQ 群再试");
                }
            }
            continue;
        }
        Ms now=GetTickCount64();
        if(t.local){
            if(!valid()||!t.sameTarget()){end(L"目标已变化，已停止本机录音");continue;}
            int peak=0;
            const auto before=t.audio.size();
            if(!mic.pump(t.audio,peak)){end(L"本机麦克风已断开，已取消录音");continue;}
            if(t.audio.size()!=before)t.lastPacket=now;
            if(now-t.lastPacket>3200){end(L"麦克风未返回音频，已取消");continue;}
            if(now-lastLevel>=60){
                std::scoped_lock guard(mu);
                state.level=int(std::sqrt(peak/32768.0)*100);lastLevel=now;changed();
            }
            if(now-t.start>=60000||t.audio.size()>=MicCapture::maxSamples)
                finalize({{Type::Info},t.target,now});
            continue;
        }
        if(!valid()||(!t.ended&&(now-t.lastPacket>3200||now-t.start>60000))||
           (t.ended&&now-t.release>5500)){end(L"本次输入已停止");continue;}
        if(t.routed()&&GetForegroundWindow()!=t.target){
            end(L"窗口已切换，已停止传声并松开快捷键");continue;
        }
        if(!t.routed()||now<t.feedFrom)continue;
        bool empty=false;
        if(!sink.pump(t.audio,t.pos,t.ended,empty)){end(L"虚拟声卡已断开");continue;}
        if(empty&&!t.stopAfter)t.stopAfter=now+160;
        if(t.stopAfter&&now>=t.stopAfter)end(L"已送至 CABLE Output · 未自动发送");
    }
    mic.close();hotkey.release();sink.close();t.clear();
}
}