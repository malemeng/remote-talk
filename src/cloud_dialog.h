#pragma once
#include "engine.h"
#include "key_store.h"
#include <commctrl.h>

namespace rt {
struct SetupDialog {
    HWND parent{},box{},choice{},pass{},consent{},remember{},remove{},status{};
    KeyStore store;
    Engine* engine=nullptr;
    HFONT font=nullptr;
    int dpi=96;
    Secret value;
    bool ok=false;
    int px(int n) const {return MulDiv(n,dpi,96);}
    HWND add(const wchar_t* type,const wchar_t* text,DWORD style,int x,int y,int w,int h,int id=0){
        auto c=CreateWindowExW(id==202?WS_EX_CLIENTEDGE:0,type,text,WS_CHILD|WS_VISIBLE|style,px(x),px(y),px(w),px(h),box,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);return c;
    }
    Region region()const{
        return static_cast<Region>(SendMessageW(choice,CB_GETCURSEL,0,0));
    }
    void clearInput(){
        SetWindowTextW(pass,L"");
        SendMessageW(pass,EM_EMPTYUNDOBUFFER,0,0);
    }
    void showRegion(){
        clearInput();
        const bool saved=store.exists(region());
        SetWindowTextW(status,saved?L"已保存 · 启动自动载入，留空复用":L"未保存 · 请输入本区域密钥");
        SendMessageW(pass,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(
            saved?L"已保存（不回显）；仅更换密钥时输入":L"输入密钥"));
        SetWindowTextW(GetDlgItem(box,IDOK),saved?L"授权并启用":L"启用 MiMo");
        EnableWindow(remove,saved);
        SendMessageW(remember,BM_SETCHECK,saved?BST_CHECKED:BST_UNCHECKED,0);
        SendMessageW(consent,BM_SETCHECK,BST_UNCHECKED,0);
    }
    bool eraseSaved(){
        if(!store.exists(region()))return true;
        if(MessageBoxW(box,L"删除本机保存的这一地区密钥？如果正在使用这组密钥，程序会切回本地听写。不会注销服务商的密钥。",L"删除已保存的密钥",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return false;
        if(!store.forget(region())){
            MessageBoxW(box,L"未能删除密钥，请检查当前用户目录的权限。",L"删除失败",MB_ICONWARNING);return false;
        }
        if(engine)engine->forgetCloud(region());
        return true;
    }
    void create(){
        font=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        add(L"STATIC",L"MiMo-V2.5-ASR  ·  仅用于当前编程窗口",0,20,18,435,24);
        add(L"STATIC",L"启用后，遥控器松键或本机麦停止录音时，语音会上传到所选小米服务（含到时自动停止），可能消耗额度。",SS_LEFT,20,48,425,49);
        choice=add(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,20,105,426,210,201);
        for(auto s:{L"Token Plan  ·  中国  /  token-plan-cn.xiaomimimo.com",L"Token Plan  ·  新加坡  /  token-plan-sgp.xiaomimimo.com",L"Token Plan  ·  欧洲  /  token-plan-ams.xiaomimimo.com",L"按量付费  /  api.xiaomimimo.com（单独计费）"})
            SendMessageW(choice,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
        auto selected=store.recent();
        if(engine){
            std::scoped_lock guard(engine->mu);
            if(engine->state.keyReady||engine->cloud.remembered)selected=engine->cloud.region;
        }
        SendMessageW(choice,CB_SETCURSEL,static_cast<WPARAM>(selected),0);
        status=add(L"STATIC",L"",0,20,149,304,25);
        remove=add(L"BUTTON",L"删除已保存",WS_TABSTOP,337,142,109,30,205);
        pass=add(L"EDIT",L"",WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,20,181,426,30,202);
        SendMessageW(pass,EM_SETLIMITTEXT,480,0);
        add(L"STATIC",L"套餐专属密钥以 tp- 或 ttp- 开头，按量付费用 sk-。输入新密钥并勾选记住，可更新已保存的密钥。",0,20,220,426,48);
        remember=add(L"BUTTON",L"记住密钥（仅在当前 Windows 账户下加密保存）",WS_TABSTOP|BS_AUTOCHECKBOX,20,270,430,26,204);
        consent=add(L"BUTTON",L"我已核对使用范围，同意在此模式下上传每次语音",WS_TABSTOP|BS_AUTOCHECKBOX,20,304,430,26,203);
        add(L"STATIC",L"启动自动载入最近保存的密钥，按上次选择恢复模式。",0,20,340,426,26);
        add(L"BUTTON",L"取消",WS_TABSTOP,238,385,94,35,IDCANCEL);
        add(L"BUTTON",L"启用 MiMo",WS_TABSTOP|BS_DEFPUSHBUTTON,342,385,104,35,IDOK);
        showRegion();
    }
    void confirm(){
        if(SendMessageW(consent,BM_GETCHECK,0,0)!=BST_CHECKED){
            MessageBoxW(box,L"请先确认套餐适用范围和语音上传授权。",L"尚未启用",MB_ICONINFORMATION);return;
        }
        const auto r=region();
        if(!hostname(r))return;
        const bool persist=SendMessageW(remember,BM_GETCHECK,0,0)==BST_CHECKED;
        wchar_t entry[482]{};
        int n=GetWindowTextW(pass,entry,481);
        value.clear();value.region=r;
        if(n>0)value.key.assign(entry,static_cast<size_t>(n));
        SecureZeroMemory(entry,sizeof(entry));
        if(n==0&&!store.exists(r)){
            MessageBoxW(box,L"此区域没有已保存的密钥，请先输入。",L"尚未启用",MB_ICONINFORMATION);return;
        }
        // Revalidate the selected region on disk, even if a saved key is cached in memory.
        if(n==0&&!store.load(r,value.key)){
            MessageBoxW(box,L"此账户无法读取已保存的密钥。请重新输入，或删除后再设置。",L"尚未启用",MB_ICONWARNING);return;
        }
        if(!validKey(value.key,r)){
            value.clear();
            MessageBoxW(box,L"请检查区域与密钥类型。密钥不会跨区使用。",L"尚未启用",MB_ICONINFORMATION);return;
        }
        if(persist&&n>0&&!store.save(r,value.key)){
            value.clear();
            MessageBoxW(box,L"无法加密保存密钥。请检查用户目录的写入权限，或取消勾选后仅本次使用。",L"保存失败",MB_ICONWARNING);return;
        }
        if(!persist&&!eraseSaved()){value.clear();return;}
        value.remembered=persist;
        ok=true;clearInput();DestroyWindow(box);
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        auto* self=reinterpret_cast<SetupDialog*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            self=static_cast<SetupDialog*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->box=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(self&&msg==WM_CREATE){self->create();return 0;}
        if(self&&msg==WM_COMMAND){
            if(LOWORD(wp)==201&&HIWORD(wp)==CBN_SELCHANGE){self->showRegion();return 0;}
            if(LOWORD(wp)==205){if(self->eraseSaved())self->showRegion();return 0;}
            if(LOWORD(wp)==IDOK){self->confirm();return 0;}
            if(LOWORD(wp)==IDCANCEL){self->clearInput();DestroyWindow(w);return 0;}
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    bool open(HWND owner,Engine& target){
        engine=&target;
        parent=owner;dpi=GetDpiForWindow(owner);
        WNDCLASSW wc{};wc.lpszClassName=L"RemoteTalk.Cloud";wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=proc;
        wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&wc);
        RECT p{},r{0,0,px(466),px(441)};GetWindowRect(owner,&p);
        const DWORD style=WS_CAPTION|WS_SYSMENU|WS_POPUP;
        AdjustWindowRectExForDpi(&r,style,FALSE,WS_EX_DLGMODALFRAME,dpi);
        HWND h=CreateWindowExW(WS_EX_DLGMODALFRAME,wc.lpszClassName,L"小米 MiMo · 语音转文字",style,
            (p.left+p.right-r.right+r.left)/2,(p.top+p.bottom-r.bottom+r.top)/2,r.right-r.left,r.bottom-r.top,owner,nullptr,wc.hInstance,this);
        if(!h)return false;
        EnableWindow(owner,FALSE);ShowWindow(h,SW_SHOW);SetFocus(store.exists(region())?consent:pass);
        MSG m{};
        while(IsWindow(h)){
            auto rc=GetMessageW(&m,nullptr,0,0);
            if(rc<=0){if(!rc)PostQuitMessage(static_cast<int>(m.wParam));break;}
            if(!IsDialogMessageW(h,&m)){TranslateMessage(&m);DispatchMessageW(&m);}
        }
        EnableWindow(owner,TRUE);SetActiveWindow(owner);
        if(font)DeleteObject(font);
        return ok;
    }
};
}