#include <windows.h>
#include "link.h"
#include "navigation.h"
#include <tlhelp32.h>
#include <cstdio>
#include <mutex>
#include <array>
#include <atomic>
#include <cmath>
using namespace rt;
static bool remoteBusy(){
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return true;
    PROCESSENTRY32W p{};p.dwSize=sizeof(p);
    bool found=false;
    if(Process32FirstW(snapshot,&p))do{
        if(!_wcsicmp(p.szExeFile,L"RemoteTalk.exe")||!_wcsicmp(p.szExeFile,L"10RemoteHub.exe")){found=true;break;}
    }while(Process32NextW(snapshot,&p));
    CloseHandle(snapshot);return found;
}
// No microphone subscriptions or OS keyboard calls. Feed actual button edges
// through the production chord resolver with an inert window identifier.
static int verifyNavigation(){
    if(remoteBusy()){puts("App busy");return 2;}
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int ok=MessageBoxW(nullptr,L"只核对谷歌遥控器的项目键和对话键，不实际切换项目。\n\n不订阅麦克风，不发送快捷键，不保存报文。最多 86 秒。\n\n拿好遥控器后点确定，跟着右上角提示操作。",L"Remote Talk 0.3 · 项目按键验证",MB_OKCANCEL|MB_ICONINFORMATION|MB_TOPMOST);
    if(ok!=IDOK||remoteBusy()){puts("Skipped");return 0;}
    HWND h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,L"STATIC",L"正在连接…",WS_POPUP|WS_BORDER|SS_CENTER|SS_CENTERIMAGE,
         GetSystemMetrics(SM_CXSCREEN)-550,50,520,86,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!h)return 3;
    HFONT font=CreateFontW(-18,0,0,0,600,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    ShowWindow(h,SW_SHOWNOACTIVATE);
    std::mutex mu;NavKeys keys;
    int presses[5]{},seen[5]{};
    bool ready=false;
    const wchar_t* prompts[]={L"短按一次小房子（主页）",L"短按 YouTube 键",L"短按 Netflix 键",L"松开主页后立即点左（0.8 秒内）",L"松开主页后立即点右（0.8 秒内）"};
    const Ms start=GetTickCount64();
    Link link;
    link.start([&](Signal e){
        std::scoped_lock lock(mu);
        if(e.type==Type::Connected){ready=true;puts("Ready: keys only");fflush(stdout);}
        if(e.type==Type::Lost){ready=false;keys.clear();}
        if(e.type==Type::KeyCancel)keys.cancel(e.key);
        if(e.type!=Type::Up&&e.type!=Type::Down)return;
        bool down=e.type==Type::Down;
        if(down){
            int id=e.key==Key::Home?0:e.key==Key::YouTube?1:e.key==Key::Netflix?2:e.key==Key::Left?3:e.key==Key::Right?4:-1;
            if(id>=0)presses[id]++;
        }
        auto g=keys.input(h,GetTickCount64(),e.key,down);
        if(g==Gesture::Projects||g==Gesture::NewProjectChat)seen[0]++;
        if(g==Gesture::Older)seen[e.key==Key::YouTube?1:3]++;
        if(g==Gesture::Newer)seen[e.key==Key::Netflix?2:4]++;
    },true);
    std::wstring prev;Ms done=0;
    while(GetTickCount64()-start<85000){
        MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        std::wstring label;
        {
            std::scoped_lock lock(mu);
            if(keys.elapsed(h,GetTickCount64())!=Gesture::None)seen[0]++;
            int step=0;while(step<5&&seen[step])step++;
            if(step==5){label=L"5 / 5  全部按键已验证";if(!done)done=GetTickCount64()+900;}
            else if(!ready)label=L"正在连接，请短按方向键唤醒";
            else label=std::to_wstring(step+1)+L" / 5    "+prompts[step]+L"    "+std::to_wstring(86-(GetTickCount64()-start)/1000)+L"s";
        }
        if(prev!=label){SetWindowTextW(h,label.c_str());prev=label;}
        if(done&&GetTickCount64()>done)break;
        Sleep(45);
    }
    link.stop();DestroyWindow(h);DeleteObject(font);link.thread.join();
    printf("presses home/youtube/netflix/left/right: %d %d %d %d %d\n",presses[0],presses[1],presses[2],presses[3],presses[4]);
    printf("gestures project/previous/next/home-left/home-right: %d %d %d %d %d\n",seen[0],seen[1],seen[2],seen[3],seen[4]);
    return 0;
}
int wmain(int argc,wchar_t** argv) {
    auto d=probeDevice();
    printf("Only 18D1:9450 rev 0110, matched=%u HID_available=%d\n",d.matches,d.hidReadable);
    fflush(stdout);
    if(argc==2&&!wcscmp(argv[1],L"--navigation")&&d.matches==1)return verifyNavigation();
    if(argc==2&&!wcscmp(argv[1],L"--inspect")){
        const int rc=checkGatt();
        printf("GATT voice endpoint discovery without subscriptions: %s (%d)\n",rc==0?"ready":"unavailable",rc);
        return rc;
    }
    bool keysOnly=argc==2&&!wcscmp(argv[1],L"--keys");
    if(argc!=2||(!keysOnly&&wcscmp(argv[1],L"--guided"))||d.matches!=1)return d.matches==1?0:2;
    if(keysOnly){
        if(MessageBoxW(nullptr,L"验证修正后的方向键和 OK 吗？\n\n只接收这只谷歌遥控器的按键，最多 86 秒。仅显示按键名称、来源和计数，不启动麦克风、不发快捷键、不保存或上传报文。\n\n拿好遥控器后点确定，按右上角提示操作。点取消可跳过。",
            L"Remote Talk · 新版按键验证",MB_OKCANCEL|MB_ICONINFORMATION|MB_TOPMOST|MB_SETFOREGROUND)!=IDOK){
            puts("Declined: no key session started.");return 0;
        }
    }
    std::mutex mu;
    bool connected=false,caps=false,voiceDone=false;
    std::array<int,7> down{},up{};
    unsigned frames=0,peak=0;unsigned long long samples=0;
    Key last=Key::Unknown;
    unsigned tap=0,native=0;
    auto started=GetTickCount64();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int left=GetSystemMetrics(SM_CXSCREEN)-452;
    HWND prompt=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,L"STATIC",L"Remote Talk   ·   正在连接谷歌遥控器",WS_POPUP|WS_BORDER|SS_CENTER|SS_CENTERIMAGE,left,64,420,76,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HFONT font=CreateFontW(-18,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    if(prompt){SendMessageW(prompt,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE); ShowWindow(prompt,SW_SHOWNOACTIVATE);}
    Link link;
    link.start([&](Signal e){
        std::scoped_lock lock(mu);
        if(e.type==Type::Connected ||e.type==Type::KeyStatus) {connected=true;printf("Connected. Key service=%d\n",e.info.find(L"补键服务已连接")!=std::wstring::npos); }
        if(e.type==Type::Caps){caps=true;printf("Voice protocol confirmed.\n");}
        if(e.type==Type::Lost){connected=false;printf("Not connected. ");char msg[180]{};WideCharToMultiByte(CP_UTF8,0,e.info.c_str(),-1,msg,180,nullptr,nullptr);printf("%s\n",msg);}
        if(e.type==Type::Down||e.type==Type::Up){
            int k=int(e.key);
            if(k>0&&k<7)(e.type==Type::Down?down:up)[k]++;
            if(e.type==Type::Down){if(e.info==L"补键")tap++;else native++;last=e.key;char msg[52]{};WideCharToMultiByte(CP_UTF8,0,keyLabel(last),-1,msg,52,nullptr,nullptr);printf("Key %s\n",msg);}
        }
        if(e.type==Type::Sound){++frames;samples+=e.pcm.size();for(int16_t s:e.pcm)peak=std::max(peak,static_cast<unsigned>(abs(int(s))));}
        if(e.type==Type::End||e.type==Type::Cancel){voiceDone=frames>0;printf("Voice frames=%u peak=%u\n",frames,peak);}
        fflush(stdout);
    },keysOnly);
    std::wstring prev;
    while(GetTickCount64()-started<85300){
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        std::wstring todo;
        {
            std::scoped_lock lock(mu);
            if(!connected)todo=L"正在连接，短按方向键唤醒";
            else if(!keysOnly&&!voiceDone)todo=L"按住麦克风键说“测试”，然后松开";
            else for(int i:{1,5,2,3,4,6})if(!up[i]||!down[i]){todo=L"请短按一次「"+std::wstring(keyLabel(static_cast<Key>(i)))+L"」";break;}
            if(todo.empty())break;
        }
        auto label=todo+L"    "+std::to_wstring(86-(GetTickCount64()-started)/1000)+L"s";
        if(prompt&&label!=prev){SetWindowTextW(prompt,label.c_str());prev=label;}
        Sleep(60);
    }
    link.stop();
    if(prompt)DestroyWindow(prompt);
    DeleteObject(font);
    link.thread.join();
    printf("Done: caps=%d, frames=%u, pcm_ms=%llu, peak=%u; complete keys (Up Down Left Right OK Back): ",caps,frames,samples/16,peak);
    for(int i=1;i<=6;++i)printf("%d ",std::min(up[i],down[i]));
    printf("\nService key-downs=%u native=%u\n",tap,native);
    return 0;
}