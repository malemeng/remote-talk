#include "view.h"
#include "cloud_dialog.h"
#include "nav_dialog.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <string>
#include <memory>
#include <cwchar>
#include <winrt/base.h>
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace rt {
namespace {
constexpr UINT trayMsg=WM_APP+21;
const wchar_t* className=L"RemoteTalk.Desktop.v1";
enum class HubCheck { Clear, Running, SnapshotFailed };
HubCheck checkHub(){
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(h==INVALID_HANDLE_VALUE)return HubCheck::SnapshotFailed;
    PROCESSENTRY32W p{};p.dwSize=sizeof(p);
    bool found=false;
    if(Process32FirstW(h,&p))do{if(!_wcsicmp(p.szExeFile,L"10RemoteHub.exe")){found=true;break;}}while(Process32NextW(h,&p));
    CloseHandle(h);return found?HubCheck::Running:HubCheck::Clear;
}
const wchar_t* hubReason(HubCheck c){
    return c==HubCheck::Running?L"检测到 10RemoteHub.exe 正在运行，请先从托盘退出"
        :c==HubCheck::SnapshotFailed?L"进程快照失败，已保守暂停检测"
        :nullptr;
}
void copyResult(const std::wstring& s,HWND w){
    if(s.empty())return;
    auto size=(s.size()+1)*sizeof(wchar_t);auto buf=GlobalAlloc(GMEM_MOVEABLE,size);if(!buf)return;
    if(auto p=GlobalLock(buf)){
        memcpy(p,s.c_str(),size);GlobalUnlock(buf);
        if(OpenClipboard(w)){EmptyClipboard();if(SetClipboardData(CF_UNICODETEXT,buf))buf=nullptr;CloseClipboard();}
    }
    if(buf)GlobalFree(buf);
}
HICON micIcon(UINT color){
    Gdiplus::Bitmap bm(64,64,PixelFormat32bppARGB);
    {Gdiplus::Graphics g(&bm);view::Draw d(g);d.mark(0,0,1.6f,color);}
    HICON out=nullptr;bm.GetHICON(&out);return out;
}
struct App{
    Engine engine;
    NOTIFYICONDATAW tray{};
    HICON icons[3]{};
    HWND hwnd=nullptr;
    int scale=96,hover=0,iconState=-1;
    int panel=0;
    bool pin=false,preview=false,trayReady=false;
    std::wstring lastHint;
    bool micRegistered=false;
    Binding currentMic{};
    void unregisterMic(){
        if(micRegistered)UnregisterHotKey(hwnd,9);
        micRegistered=false;
    }
    void registerMic(){
        currentMic=micBinding();
        auto attempt=[&](){
            if(!usableMicKey(currentMic)||currentMic==newProjectChatShortcut(Host::AgentGroup))return false;
            for(auto h:{Host::Codex,Host::Antigravity,Host::AgentGroup})
                for(auto key:bindings(h))if(key==currentMic)return false;
            return RegisterHotKey(hwnd,9,micModifiers(currentMic),currentMic.key)!=0;
        };
        micRegistered=attempt();
        bool fallback=false;
        if(!micRegistered&&currentMic!=Binding{VK_F13,0}){
            currentMic={VK_F13,0};
            fallback=micRegistered=attempt();
        }
        std::scoped_lock guard(engine.mu);
        engine.state.micBinding=micRegistered?
            (fallback?L"原键占用 · 改用 ":L"本机麦 · ")+shortcutText(currentMic):L"语音键占用 · 请改绑";
        engine.changed();
    }
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    int px(int n)const{return MulDiv(n,scale,96);}
    void installTray(){
        tray.cbSize=sizeof(tray);tray.hWnd=hwnd;tray.uID=1;tray.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
        tray.hIcon=icons[0];tray.uCallbackMessage=trayMsg;
        wcscpy_s(tray.szTip,L"Remote Talk");
        trayReady=Shell_NotifyIconW(NIM_ADD,&tray)!=FALSE;iconState=-1;
    }
    void refresh(){
        auto s=engine.snapshot();
        int i=s.localMic?2:!s.ready||s.paused?0:s.phase==Phase::Idle?1:2;
        if(iconState!=i&&trayReady){
            iconState=i;tray.hIcon=icons[i];
            std::wstring text=L"Remote Talk · "+(i==0?s.link:i==1?std::wstring(modeLabel(s.mode)):s.note);
            wcsncpy_s(tray.szTip,text.c_str(),_TRUNCATE);Shell_NotifyIconW(NIM_MODIFY,&tray);
        }
        const auto& hint=s.micNote.empty()?s.note:s.micNote;
        if(!IsWindowVisible(hwnd)&&trayReady&&hint!=lastHint&&!s.testing&&s.phase==Phase::Idle&&
           (hint.find(L"输入框")!=std::wstring::npos||hint.find(L"失败")!=std::wstring::npos||
            hint.find(L"请先")!=std::wstring::npos||hint.find(L"HTTP")!=std::wstring::npos||
            hint.find(L"焦点已变")!=std::wstring::npos||hint.find(L"未打开")!=std::wstring::npos||
            hint.find(L"麦克风")!=std::wstring::npos||hint.find(L"收音太短")!=std::wstring::npos)){
            NOTIFYICONDATAW tip=tray;tip.uFlags=NIF_INFO;
            wcscpy_s(tip.szInfoTitle,L"Remote Talk");wcsncpy_s(tip.szInfo,hint.c_str(),_TRUNCATE);
            tip.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
            Shell_NotifyIconW(NIM_MODIFY,&tip);
        }
        lastHint=hint;
        if(IsWindowVisible(hwnd)&&!IsIconic(hwnd))InvalidateRect(hwnd,nullptr,FALSE);
    }
    void show(){ShowWindow(hwnd,SW_RESTORE);SetForegroundWindow(hwnd);refresh();}
    void hide(){if(trayReady)ShowWindow(hwnd,SW_HIDE);else ShowWindow(hwnd,SW_MINIMIZE);}
    void pause(){
        if(engine.snapshot().testing){engine.finishTest();refresh();return;}
        bool pausing=false;
        {std::scoped_lock guard(engine.mu);pausing=engine.state.paused=!engine.state.paused;
         if(!pausing){engine.state.micNote.clear();engine.state.tested=false;engine.state.abortReason.clear();engine.state.testDiagnostic.clear();}}
        if(pausing)engine.stopLink();
        auto hub=checkHub();
        engine.updateLink(hub!=HubCheck::Clear,hubReason(hub));refresh();
    }
    void menu(POINT p,bool modes){
        auto s=engine.snapshot();
        HMENU m=CreatePopupMenu();
        if(modes){
            for(unsigned i=0;i<5;++i){
                auto mode=static_cast<Mode>(i);
                AppendMenuW(m,MF_STRING|(mode==s.mode?MF_CHECKED:0),40+i,modeLabel(mode));
            }
        }else{
            AppendMenuW(m,MF_STRING,1,L"打开 Remote Talk");
            AppendMenuW(m,MF_STRING,2,s.paused?L"恢复":L"暂停");
            AppendMenuW(m,MF_STRING,4,L"忘记输入框位置");
            AppendMenuW(m,MF_SEPARATOR,0,nullptr);
            AppendMenuW(m,MF_STRING,3,L"退出");
        }
        SetForegroundWindow(hwnd);
        int id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,p.x,p.y,0,hwnd,nullptr);
        DestroyMenu(m);
        if(!id)return;
        if(modes&&id>=40&&id<=44){
            auto mode=static_cast<Mode>(id-40);
            if(mode==Mode::MiMo){
                SetupDialog dialog;
                if(!dialog.open(hwnd,engine))return;
                if(!engine.enableCloud(dialog.value))engine.message(L"当前正在收音，请稍后再切换");
                refresh();return;
            }
            engine.settings(mode,s.autofocus,s.nav);
        }
        if(!modes)switch(id){
            case 1:show();break;
            case 2:pause();break;
            case 3:DestroyWindow(hwnd);return;
            case 4:forget(nullptr);engine.message(L"已清除本次记忆的位置");break;
        }
        refresh();
    }
    void checkPanel(){
        auto s=engine.snapshot();
        if(s.phase!=Phase::Idle||s.testing)return;
        Cable device;
        auto cable=device.open();
        auto extras=checkComponents();
        std::scoped_lock guard(engine.mu);
        engine.state.cable=cable;engine.state.components=extras;
        if(engine.state.ready)engine.state.note=L"已更新声卡和补键服务状态";
    }
    int hit(LPARAM lp){
        int x=MulDiv(GET_X_LPARAM(lp),96,scale),y=MulDiv(GET_Y_LPARAM(lp),96,scale);
        if(x<22||x>442)return 0;
        if(y>=246&&y<=287)return x<128?1:x<232?2:x<336?11:13;
        if(panel==3&&y>=305&&y<=524){
            if(x>=310&&x<=428&&y>310&&y<349)return 14;
            if(x>=38&&x<=426&&y>=462&&y<517)return 15;
            return 0;
        }
        if(panel==2&&y>=305&&y<524)return x>=305&&y<=350?12:0;
        if(y>=311&&y<370)return panel==1?5:3;
        if(panel==0&&y>=384&&y<442)return 4;
        if(panel==0&&y>=462&&y<=512&&x>=347)return 6;
        if(y>=561&&y<=599)return x<102?7:x>=322?9:x>=220?8:10;
        return 0;
    }
    void click(int i){
        auto s=engine.snapshot();
        if(s.testing&&i!=7&&i!=10)return;
        if(i==10){
            if(s.testing){engine.finishTest();refresh();return;}
            auto hub=checkHub();
            if(hub==HubCheck::Running){MessageBoxW(hwnd,L"请先右键托盘中的 10RemoteHub 图标，选择退出。",L"遥控器被其他程序占用",MB_ICONINFORMATION);return;}
            if(hub==HubCheck::SnapshotFailed){MessageBoxW(hwnd,L"无法读取系统进程列表，已保守阻止检测，请稍后重试。",L"检测前环境检查失败",MB_ICONWARNING);return;}
            if(s.phase!=Phase::Idle)return;
            if(MessageBoxW(hwnd,L"现在开始检测这只谷歌遥控器？\n\n最多 90 秒。下排的主页、YouTube 和 Netflix 也可以试按。只在内存中处理按键与音频，不上传、不保存，不触发快捷键。结束后暂停。",L"安全检测",MB_OKCANCEL|MB_ICONINFORMATION)!=IDOK)return;
            hub=checkHub();
            engine.updateLink(hub!=HubCheck::Clear,hubReason(hub));
            if(hub!=HubCheck::Clear){
                MessageBoxW(hwnd,hubReason(hub),hub==HubCheck::Running?L"遥控器被其他程序占用":L"检测前环境检查失败",MB_ICONWARNING);
                refresh();return;
            }
            if(engine.beginTest()){
                if(SetTimer(hwnd,2,300,nullptr))engine.updateLink(false);
                else engine.finishTest(L"检测定时器启动失败");
            }else{
                MessageBoxW(hwnd,L"当前无法开始安全检测，请先等待语音结束或确认空闲。",L"安全检测",MB_ICONINFORMATION);
            }
            refresh();return;
        }
        if(i==1||i==2||i==11){panel=i==11?2:i-1;refresh();return;}
        if(i==13||i==14){panel=3;checkPanel();refresh();return;}
        if(i==15){
            if(!showComponentFolder())MessageBoxW(hwnd,L"未找到随包组件。请解压完整版 ZIP，保留 components 文件夹与主程序的相对位置。",L"Remote Talk",MB_OK|MB_ICONINFORMATION);
            return;
        }
        if(i==12&&s.phase==Phase::Idle){
            unregisterMic();
            NavDialog d;
            if(d.open(hwnd))engine.message(L"已保存本机组合键，切换应用时自动匹配");
            if(IsWindow(hwnd))registerMic();
            refresh();return;
        }
        if(i>=3&&i<=5&&s.phase!=Phase::Idle)return;
        switch(i){
            case 3:{POINT p{px(185),px(344)};ClientToScreen(hwnd,&p);menu(p,true);return;}
            case 4:engine.settings(s.mode,!s.autofocus,s.nav);break;
            case 5:engine.settings(s.mode,s.autofocus,!s.nav);break;
            case 6:if(s.mode==Mode::MiMo||s.mode==Mode::Offline||s.mode==Mode::English)copyResult(s.result,hwnd);break;
            case 7:DestroyWindow(hwnd);return;
            case 8:pause();return;
            case 9:hide();return;
        }
        refresh();
    }
    void resize(int x,int y){
        RECT r{0,0,px(width),px(height)};
        AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(hwnd,GWL_STYLE)),FALSE,0,scale);
        SetWindowPos(hwnd,nullptr,x,y,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
    }
    LRESULT dispatch(UINT msg,WPARAM wp,LPARAM lp){
        if(msg==taskbar){installTray();refresh();return 0;}
        switch(msg){
            case WM_CREATE:{
                scale=GetDpiForWindow(hwnd);
                icons[0]=micIcon(0x778995);icons[1]=micIcon(view::brand);icons[2]=micIcon(0xe3513c);
                SendMessageW(hwnd,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(icons[1]));
                SendMessageW(hwnd,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(icons[1]));
                COLORREF bg=RGB(242,245,247);DwmSetWindowAttribute(hwnd,35,&bg,sizeof(bg));
                installTray();
                pin=RegisterHotKey(hwnd,8,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_F8)!=0;
                if(!preview)restoreVoice(KeyStore{},engine.state,engine.cloud);
                registerMic();
                engine.start(hwnd);
                {std::scoped_lock guard(engine.mu);engine.state.paused=preview;}
                auto hub=checkHub();
                engine.updateLink(hub!=HubCheck::Clear,hubReason(hub));
                SetTimer(hwnd,1,2800,nullptr);return 0;
            }
            case WM_TIMER:{
                if(wp==1){
                    auto hub=checkHub();
                    engine.updateLink(hub!=HubCheck::Clear,hubReason(hub));
                }
                if(wp==2){
                    auto s=engine.snapshot();
                    if(!s.testing||GetTickCount64()-s.testStart>=85500||(testPassed(s)&&s.spoke)){
                        KillTimer(hwnd,2);engine.finishTest();
                    }
                }
                refresh();return 0;
            }
            case WM_HOTKEY:
                if(wp==8)engine.push({Type::Info},true);
                else if(wp==9&&micRegistered&&IsWindowEnabled(hwnd)&&HIWORD(lp)==currentMic.key)
                    engine.localHotkey(GetForegroundWindow());
                return 0;
            case WM_DPICHANGED:{scale=HIWORD(wp);auto b=reinterpret_cast<RECT*>(lp);resize(b->left,b->top);return 0;}
            case WM_MOUSEMOVE:{
                int next=hit(lp);if(hover!=next){hover=next;InvalidateRect(hwnd,nullptr,FALSE);}
                SetCursor(LoadCursorW(nullptr,hover?IDC_HAND:IDC_ARROW));
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};TrackMouseEvent(&track);return 0;
            }
            case WM_MOUSELEAVE:hover=0;InvalidateRect(hwnd,nullptr,FALSE);return 0;
            case WM_LBUTTONUP:click(hit(lp));return 0;
            case WM_ERASEBKGND:return 1;
            case WM_PAINT:{
                PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);
                RECT r{};GetClientRect(hwnd,&r);
                if(r.right>0&&r.bottom>0){
                    Gdiplus::Bitmap frame(int(r.right),int(r.bottom),PixelFormat32bppPARGB);
                    {
                        Gdiplus::Graphics g(&frame);g.ScaleTransform(scale/96.f,scale/96.f);
                        view::render(g,engine.snapshot(),panel,hover,pin);
                    }
                    Gdiplus::Graphics screen(dc);screen.DrawImage(&frame,0,0);
                }
                EndPaint(hwnd,&ps);return 0;
            }
            case WM_KEYDOWN:if(wp==VK_ESCAPE)hide();return 0;
            case WM_SIZE:if(wp==SIZE_MINIMIZED&&trayReady)hide();return 0;
            case Engine::update:refresh();return 0;
            case trayMsg:
                if(lp==WM_LBUTTONUP)show();
                if(lp==WM_RBUTTONUP){POINT p{};GetCursorPos(&p);menu(p,false);}
                return 0;
            case WM_CLOSE:hide();return 0;
            case WM_QUERYENDSESSION:engine.stopLink();return TRUE;
            case WM_DESTROY:
                unregisterMic();
                KillTimer(hwnd,1);KillTimer(hwnd,2);if(pin)UnregisterHotKey(hwnd,8);
                if(trayReady)Shell_NotifyIconW(NIM_DELETE,&tray);
                engine.quitting=true;engine.link.stop();engine.cv.notify_all();
                for(auto i:icons)if(i)DestroyIcon(i);
                PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(hwnd,msg,wp,lp);
    }
    static LRESULT CALLBACK wnd(HWND w,UINT m,WPARAM wp,LPARAM lp){
        auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            self=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        return self?self->dispatch(m,wp,lp):DefWindowProcW(w,m,wp,lp);
    }
};
int renderPreview(int panel){
    State s;s.link=L"语音已连接 · 补键服务已连接";s.note=L"按住麦克风键说话";s.ready=true;s.cable.initialization=S_OK;
    s.cable.input=s.cable.output=true;s.cable.systemDefault=true;
    s.components={true,true,true,true};
    Gdiplus::Bitmap frame(width,height,PixelFormat32bppPARGB);
    {Gdiplus::Graphics g(&frame);view::render(g,s,panel,0,true);}
    const CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    return frame.Save(panel==3?L"build\\components.png":panel==2?L"build\\projects.png":panel==1?L"build\\buttons.png":L"build\\voice.png",&png,nullptr)==Gdiplus::Ok?0:1;
}
int run(HINSTANCE h,const std::wstring& arg){
    if(arg==L"--render")return renderPreview(0)|renderPreview(1)|renderPreview(2)|renderPreview(3);
    winrt::handle mutex{CreateMutexW(nullptr,FALSE,L"Local\\RemoteTalk.Chromecast.v1")};
    if(!mutex||GetLastError()==ERROR_ALREADY_EXISTS){
        if(HWND old=FindWindowW(className,nullptr)){ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);}
        return 0;
    }
    App app;app.preview=arg==L"--paused";
    WNDCLASSW wc{};wc.hInstance=h;wc.lpszClassName=className;wc.lpfnWndProc=App::wnd;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    RegisterClassW(&wc);
    RECT desktop{};SystemParametersInfoW(SPI_GETWORKAREA,0,&desktop,0);
    HWND w=CreateWindowExW(0,className,L"Remote Talk",WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,width,height,nullptr,nullptr,h,&app);
    if(!w)return 1;
    app.resize((desktop.right+desktop.left-app.px(width))/2,std::max(0,int(desktop.top+desktop.bottom-app.px(height+42))/2));
    ShowWindow(w,SW_SHOW);UpdateWindow(w);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return 0;
}
}
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR,int){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Gdiplus::GdiplusStartupInput info;ULONG_PTR cookie=0;
    if(Gdiplus::GdiplusStartup(&cookie,&info,nullptr)!=Gdiplus::Ok)return 2;
    const auto apartment=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    int code=0;
    try{
        // PowerShell may append whitespace. Never let an option typo start a live session.
        int argc=0;
        auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
        if(argv){
            const std::wstring option=argc==2?argv[1]:L"";
            LocalFree(argv);
            if(argc==1||(argc==2&&(option==L"--render"||option==L"--paused")))
                code=rt::run(h,option);
        }
    }catch(...){code=3;}
    if(SUCCEEDED(apartment))CoUninitialize();
    Gdiplus::GdiplusShutdown(cookie);return code;
}
