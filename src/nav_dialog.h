#pragma once
#include "navigation.h"
#include <commctrl.h>
namespace rt {
struct NavDialog{
    HWND window{},parent{},which{};
    std::array<HWND,3> fields{};
    int dpi=96;
    HFONT font{};
    Host host=Host::Codex;
    bool saved=false;
    int px(int n)const{return MulDiv(n,dpi,96);}
    HWND add(const wchar_t* type,const wchar_t* caption,DWORD flags,int x,int y,int w,int h,int id=0){
        HWND c=CreateWindowExW(0,type,caption,WS_VISIBLE|WS_CHILD|flags,px(x),px(y),px(w),px(h),window,
            reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        return c;
    }
    void fill(Bindings keys){
        for(int i=0;i<3;i++){
            const auto k=keys[i];
            BYTE m=BYTE(k.mods);
            if(k.key>=VK_PRIOR&&k.key<=VK_DOWN)m|=HOTKEYF_EXT;
            SendMessageW(fields[i],HKM_SETHOTKEY,MAKEWORD(k.key,m),0);
        }
    }
    Bindings read(){
        Bindings keys{};
        for(int i=0;i<3;++i){
            auto value=SendMessageW(fields[i],HKM_GETHOTKEY,0,0);
            keys[i]={unsigned(LOBYTE(value)),HIBYTE(value)&7u};
        }
        return keys;
    }
    void create(){
        font=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        add(L"STATIC",L"前台应用",0,20,24,126,28);
        which=add(WC_COMBOBOXW,L"",WS_TABSTOP|CBS_DROPDOWNLIST,181,20,242,140,10);
        for(auto s:{L"Codex",L"Antigravity",L"Agent QQ 群"})SendMessageW(which,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
        SendMessageW(which,CB_SETCURSEL,0,0);
        const wchar_t* labels[]={L"主页 · 项目列表",L"YouTube · 上一对话",L"Netflix · 下一对话"};
        for(int i=0;i<3;++i){
            add(L"STATIC",labels[i],0,20,76+44*i,162,28);
            fields[i]=add(HOTKEY_CLASSW,L"",WS_TABSTOP|WS_BORDER,181,72+44*i,242,30,20+i);
        }
        fill(bindings(host));
        add(L"STATIC",L"点右边的框后按组合键。这里仅修改遥控器发出的快捷键，需与应用内的快捷键一致。请逐个应用保存。",SS_LEFT,20,207,407,54);
        add(L"BUTTON",L"恢复默认",WS_TABSTOP,20,269,102,34,32);
        add(L"BUTTON",L"取消",WS_TABSTOP,236,269,87,34,IDCANCEL);
        add(L"BUTTON",L"保存",WS_TABSTOP|BS_DEFPUSHBUTTON,333,269,90,34,IDOK);
    }
    static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
        auto* d=reinterpret_cast<NavDialog*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(m==WM_NCCREATE){
            d=static_cast<NavDialog*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            d->window=w;
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(d));
        }
        if(d&&m==WM_CREATE){d->create();return 0;}
        if(d&&m==WM_COMMAND){
            int id=LOWORD(wp);
            if(id==10&&HIWORD(wp)==CBN_SELCHANGE){
                auto sel=SendMessageW(d->which,CB_GETCURSEL,0,0);
                d->host=sel==1?Host::Antigravity:sel==2?Host::AgentGroup:Host::Codex;
                d->fill(bindings(d->host));return 0;
            }
            if(id==32){d->fill(defaults(d->host));return 0;}
            if(id==IDOK){
                auto keys=d->read();
                if(!validBindings(keys)){
                    MessageBoxW(w,L"请设置三组不同的组合键，带 Ctrl 或 Alt。请避免关闭窗口、语音或输入框记忆快捷键。",L"无法保存",MB_ICONINFORMATION);return 0;
                }
                if(!saveBindings(d->host,keys)){MessageBoxW(w,L"无法保存本机快捷键。",L"保存失败",MB_ICONWARNING);return 0;}
                d->saved=true;DestroyWindow(w);return 0;
            }
            if(id==IDCANCEL){DestroyWindow(w);return 0;}
        }
        return DefWindowProcW(w,m,wp,lp);
    }
    bool open(HWND owner){
        parent=owner;dpi=GetDpiForWindow(owner);
        INITCOMMONCONTROLSEX c{sizeof(c),ICC_HOTKEY_CLASS};
        if(!InitCommonControlsEx(&c))return false;
        WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=proc;wc.lpszClassName=L"RemoteTalk.Navigation";
        wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
        RegisterClassW(&wc);
        RECT p{},r{0,0,px(443),px(323)};GetWindowRect(parent,&p);
        DWORD style=WS_POPUP|WS_CAPTION|WS_SYSMENU;
        AdjustWindowRectExForDpi(&r,style,FALSE,WS_EX_DLGMODALFRAME,dpi);
        HWND h=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,L"项目与对话 · 组合键",style,
            (p.left+p.right-r.right+r.left)/2,(p.top+p.bottom-r.bottom+r.top)/2,r.right-r.left,r.bottom-r.top,parent,nullptr,wc.hInstance,this);
        if(!h)return false;
        EnableWindow(parent,FALSE);ShowWindow(h,SW_SHOW);SetFocus(which);
        MSG msg{};
        while(IsWindow(h)){
            auto ok=GetMessageW(&msg,nullptr,0,0);
            if(ok<=0){if(!ok)PostQuitMessage(static_cast<int>(msg.wParam));break;}
            if(!IsDialogMessageW(h,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
        }
        EnableWindow(parent,TRUE);SetActiveWindow(parent);
        if(font)DeleteObject(font);
        return saved;
    }
};
}