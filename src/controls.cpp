#include "navigation.h"
#include <ole2.h>
#include <oleacc.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include <memory>
#include <algorithm>
#include <cwctype>
#include <initializer_list>
#include <map>
#include <mutex>
#include <array>
namespace rt {
using Microsoft::WRL::ComPtr;
namespace {
using Node=ComPtr<IUIAutomationElement>;
using Filter=ComPtr<IUIAutomationCondition>;
using Automation=ComPtr<IUIAutomation>;
struct Anchor {double x;int bottom;};
std::mutex anchorsMu;
std::map<std::wstring, Anchor> anchors;
bool isAgentGroupBrowserWindow(HWND w);
std::wstring family(HWND w){
    if(!w||!IsWindowVisible(w)||IsIconic(w))return {};
    DWORD pid=0;GetWindowThreadProcessId(w,&pid);
    if(!pid||pid==GetCurrentProcessId())return {};
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!h)return {};
    wchar_t buf[2048];DWORD n=2048;
    BOOL valid=QueryFullProcessImageNameW(h,0,buf,&n);CloseHandle(h);
    if(!valid)return {};
    std::wstring path(buf,n);CharLowerBuffW(path.data(),n);
    wchar_t title[512]{};
    int tlen=GetWindowTextW(w,title,512);
    auto fam=appFamilyForWindow(path,std::wstring_view(title,tlen>0?size_t(tlen):0));
    if(fam==L"agent-group"){
        auto exe=std::wstring_view(path).substr(std::wstring_view(path).find_last_of(L"\\/")+1);
        if((exe==L"msedge.exe"||exe==L"chrome.exe")&&!isAgentGroupBrowserWindow(w))return {};
    }
    return std::wstring(fam);
}
bool same(HWND h){return h&&h==GetForegroundWindow()&&allowed(h);}
bool modifiersFree(){
    for(int k:{VK_CONTROL,VK_SHIFT,VK_MENU,VK_LWIN,VK_RWIN})if(GetAsyncKeyState(k)&0x8000)return false;
    return true;
}
INPUT key(WORD vk,bool up=false){
    INPUT i{};i.type=INPUT_KEYBOARD;i.ki.wVk=vk;
    i.ki.dwFlags=up?KEYEVENTF_KEYUP:0;
    if(vk>=VK_PRIOR&&vk<=VK_DOWN)i.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
    return i;
}
bool send(std::span<INPUT> events){
    return SendInput(static_cast<UINT>(events.size()),events.data(),sizeof(INPUT))==events.size();
}
bool tap(HWND w,WORD vk,WORD modifier=0){
    if(!same(w)||!modifiersFree()||(GetAsyncKeyState(vk)&0x8000))return false;
    std::array<INPUT,4> arr={key(modifier),key(vk),key(vk,true),key(modifier,true)};
    if(modifier)return send(arr);
    return send(std::span<INPUT>(arr).subspan(1,2));
}
bool shortcut(HWND w,Binding b){
    if(!usable(b)||!same(w)||!modifiersFree()||(GetAsyncKeyState(int(b.key))&0x8000))return false;
    auto [codes,n]=sequence(b);
    std::array<INPUT,8> input{};
    for(size_t i=0;i<n;i++){
        input[i]=key(codes[i]);
        input[2*n-1-i]=key(codes[i],true);
    }
    if(!same(w))return false;
    const UINT written=SendInput(UINT(n*2),input.data(),sizeof(INPUT));
    if(written==n*2)return true;
    // If Windows accepted only a prefix, release precisely the keys still held.
    UINT remaining=UINT(written>n?2*n-written:written);
    if(remaining)SendInput(remaining,input.data()+2*n-remaining,sizeof(INPUT));
    return false;
}
bool contains(const std::wstring& text,std::initializer_list<const wchar_t*> terms){
    for(auto item:terms)if(text.find(item)!=std::wstring::npos)return true;
    return false;
}
Automation make(){
    Automation a;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&a))))return {};
    ComPtr<IUIAutomation2> v2;
    if(SUCCEEDED(a.As(&v2))){v2->put_ConnectionTimeout(400);v2->put_TransactionTimeout(550);}
    return a;
}
Filter prop(const Automation& a,PROPERTYID id,int v){
    VARIANT x{};x.vt=VT_I4;x.lVal=v;
    Filter c;
    auto hr=a->CreatePropertyCondition(id,x,&c);
    return SUCCEEDED(hr)?c:Filter{};
}
Filter role(const Automation& a,const wchar_t* r){
    VARIANT x{};x.vt=VT_BSTR;x.bstrVal=SysAllocString(r);
    if(!x.bstrVal)return {};
    Filter c;
    auto hr=a->CreatePropertyCondition(UIA_AriaRolePropertyId,x,&c);
    VariantClear(&x);
    return SUCCEEDED(hr)?c:Filter{};
}
Filter strProp(const Automation& a,PROPERTYID id,const wchar_t* s){
    VARIANT x{};x.vt=VT_BSTR;x.bstrVal=SysAllocString(s);
    if(!x.bstrVal)return {};
    Filter c;
    auto hr=a->CreatePropertyCondition(id,x,&c);
    VariantClear(&x);
    return SUCCEEDED(hr)?c:Filter{};
}
bool isAgentGroupBrowserWindow(HWND w){
    auto a=make();if(!a)return false;
    Node root;if(FAILED(a->ElementFromHandle(w,&root))||!root)return false;
    // Strict fail-closed: any condition creation error or UIA query failure rejects immediately.
    auto tabCond=prop(a,UIA_ControlTypePropertyId,UIA_TabControlTypeId);
    auto editCond=prop(a,UIA_ControlTypePropertyId,UIA_EditControlTypeId);
    auto docCond=prop(a,UIA_ControlTypePropertyId,UIA_DocumentControlTypeId);
    auto addrEn=strProp(a,UIA_NamePropertyId,L"Address and search bar");
    auto addrZh=strProp(a,UIA_NamePropertyId,L"地址和搜索栏");
    auto addrZh2=strProp(a,UIA_NamePropertyId,L"地址栏");
    auto markerCond=strProp(a,UIA_NamePropertyId,L"Agent QQ 群工作台");
    if(!tabCond||!editCond||!docCond||!addrEn||!addrZh||!addrZh2||!markerCond)return false;
    Filter addrName1,addrName,addrCond;
    if(FAILED(a->CreateOrCondition(addrEn.Get(),addrZh.Get(),&addrName1))||!addrName1)return false;
    if(FAILED(a->CreateOrCondition(addrName1.Get(),addrZh2.Get(),&addrName))||!addrName)return false;
    if(FAILED(a->CreateAndCondition(editCond.Get(),addrName.Get(),&addrCond))||!addrCond)return false;

    // 1. Any TabControl means a normal tabbed browser window -> reject.
    Node tabHit;
    if(FAILED(root->FindFirst(TreeScope_Descendants,tabCond.Get(),&tabHit)))return false;
    if(tabHit)return false;
    // 2. Edge --app= retains an empty-rect address bar (even with IsOffscreen=False);
    //    only a non-empty BoundingRectangle counts as real browser chrome.
    ComPtr<IUIAutomationElementArray> addrHits;
    auto findAddrHr=root->FindAll(TreeScope_Descendants,addrCond.Get(),&addrHits);
    int len=0;
    auto lenHr=(SUCCEEDED(findAddrHr)&&addrHits)?addrHits->get_Length(&len):E_FAIL;
    if(!addrArrayValid(SUCCEEDED(findAddrHr)&&SUCCEEDED(lenHr),addrHits!=nullptr,len))return false;
    for(int i=0;i<len;++i){
        Node hit;
        if(FAILED(addrHits->GetElement(i,&hit))||!hit)return false;
        RECT b{};
        if(FAILED(hit->get_CurrentBoundingRectangle(&b)))return false;
        if(nonEmptyRect(b.left,b.top,b.right,b.bottom))return false;
    }
    // 3. Require the workspace marker inside the Document subtree (faster & stricter).
    Node docNode;
    if(FAILED(root->FindFirst(TreeScope_Descendants,docCond.Get(),&docNode))||!docNode)return false;
    Node markerHit;
    if(FAILED(docNode->FindFirst(TreeScope_Descendants,markerCond.Get(),&markerHit)))return false;
    return verifiedBrowserApp(false,markerHit!=nullptr);
}
std::wstring meta(const Node& n,PROPERTYID p,bool cache){
    VARIANT value{};std::wstring out;
    auto hr=cache?n->GetCachedPropertyValue(p,&value):n->GetCurrentPropertyValue(p,&value);
    if(SUCCEEDED(hr)&&value.vt==VT_BSTR&&value.bstrVal){
        out.assign(value.bstrVal,std::min(160u,SysStringLen(value.bstrVal)));
        CharLowerBuffW(out.data(),static_cast<DWORD>(out.size()));
    }
    VariantClear(&value);return out;
}
bool negative(const std::wstring& hint){
    return contains(hint,{L"search",L"find in",L"filter",L"rename",L"terminal",L"monaco",L"codemirror",
        L"address bar",L"password",L"api key",L"搜索",L"查找",L"筛选",L"密钥",L"终端",L"重命名",L"密码",L"文件名"});
}
bool acceptable(Node n){
    if(!n)return false;
    BOOL pwd=TRUE,off=TRUE,en=FALSE;
    n->get_CurrentIsPassword(&pwd);n->get_CurrentIsOffscreen(&off);n->get_CurrentIsEnabled(&en);
    if(pwd||off||!en)return false;
    CONTROLTYPEID t=0;n->get_CurrentControlType(&t);
    if(t!=UIA_EditControlTypeId&&meta(n,UIA_AriaRolePropertyId,false)!=L"textbox")return false;
    if(negative(meta(n,UIA_ClassNamePropertyId,false)+L" "+meta(n,UIA_NamePropertyId,false)))return false;
    ComPtr<IUIAutomationValuePattern> vp;
    if(SUCCEEDED(n->GetCurrentPatternAs(UIA_ValuePatternId,IID_PPV_ARGS(&vp)))&&vp){
        BOOL ro=FALSE;if(SUCCEEDED(vp->get_CurrentIsReadOnly(&ro))&&ro)return false;
    }
    return true;
}
bool focused(const Automation& a,const Node& n){
    Node cur;if(FAILED(a->GetFocusedElement(&cur))||!cur)return false;
    BOOL eq=FALSE;return SUCCEEDED(a->CompareElements(cur.Get(),n.Get(),&eq))&&eq;
}
bool selectNode(HWND w,const Automation& a,const Node& n){
    if(!n||!same(w))return false;
    if(focused(a,n))return true;
    if(FAILED(n->SetFocus()))return false;
    for(int i=0;i<4&&same(w);++i){if(focused(a,n))return true;Sleep(22);}
    return false;
}
struct Hit{Node node;int rank;RECT box;bool selected;};
std::vector<Hit> matches(HWND w,const Automation& a,bool choices){
    std::vector<Hit> out;
    if(!a||!same(w))return out;
    Node root;RECT frame{};
    if(!GetWindowRect(w,&frame)||FAILED(a->ElementFromHandle(w,&root))||!root)return out;
    std::vector<Filter> cond;
    if(choices){
        cond.push_back(prop(a,UIA_ControlTypePropertyId,UIA_RadioButtonControlTypeId));
        cond.push_back(role(a,L"option"));cond.push_back(role(a,L"radio"));
        cond.push_back(prop(a,UIA_ControlTypePropertyId,UIA_ButtonControlTypeId));
    }else{
        cond.push_back(prop(a,UIA_ControlTypePropertyId,UIA_EditControlTypeId));
        cond.push_back(role(a,L"textbox"));
    }
    Filter any;std::vector<IUIAutomationCondition*> ptrs;
    for(auto& p:cond)if(p)ptrs.push_back(p.Get());
    if(ptrs.empty()||FAILED(a->CreateOrConditionFromNativeArray(ptrs.data(),static_cast<int>(ptrs.size()),&any)))return out;
    ComPtr<IUIAutomationCacheRequest> cache;
    if(FAILED(a->CreateCacheRequest(&cache)))return out;
    for(auto p:{UIA_ControlTypePropertyId,UIA_BoundingRectanglePropertyId,UIA_NamePropertyId,UIA_AutomationIdPropertyId,
        UIA_AriaRolePropertyId,UIA_IsKeyboardFocusablePropertyId,UIA_HasKeyboardFocusPropertyId,UIA_IsEnabledPropertyId,
        UIA_IsPasswordPropertyId,UIA_IsOffscreenPropertyId,UIA_ClassNamePropertyId,UIA_AriaPropertiesPropertyId})
        cache->AddProperty(p);
    ComPtr<IUIAutomationElementArray> all;
    if(FAILED(root->FindAllBuildCache(TreeScope_Descendants,any.Get(),cache.Get(),&all))||!all)return out;
    int len=0;all->get_Length(&len);
    int ww=frame.right-frame.left,wh=frame.bottom-frame.top;
    if(ww<=0||wh<=0)return out;
    std::optional<Anchor> point;
    {std::scoped_lock guard(anchorsMu);auto it=anchors.find(family(w));if(it!=anchors.end())point=it->second;}
    for(int i=0;i<std::min(len,800);++i){
        Node n;all->GetElement(i,&n);if(!n)continue;
        BOOL pwd=TRUE,off=TRUE,en=FALSE,can=FALSE,on=FALSE;
        n->get_CachedIsPassword(&pwd);n->get_CachedIsOffscreen(&off);n->get_CachedIsEnabled(&en);n->get_CachedIsKeyboardFocusable(&can);n->get_CachedHasKeyboardFocus(&on);
        RECT b{};n->get_CachedBoundingRectangle(&b);
        if(pwd||off||!en||!can||b.bottom<=b.top||b.left<frame.left-10||b.right>frame.right+10||b.top<frame.top||b.bottom>frame.bottom+8)continue;
        auto name=meta(n,UIA_NamePropertyId,true);
        auto props=meta(n,UIA_AriaPropertiesPropertyId,true);
        auto id=meta(n,UIA_ClassNamePropertyId,true)+L" "+meta(n,UIA_AutomationIdPropertyId,true);
        auto info=name+L" "+id;
        if(negative(info))continue;
        if(choices){
            CONTROLTYPEID kind=0;n->get_CachedControlType(&kind);
            auto ar=meta(n,UIA_AriaRolePropertyId,true);
            bool numbered=name.size()>1&&name[0]>=L'1'&&name[0]<=L'9'&&wcschr(L".、 )：:",name[1]);
            bool recognized=kind==UIA_RadioButtonControlTypeId||ar==L"option"||ar==L"radio"||numbered||
                contains(id,{L"choice-item",L"question-option",L"request-user-input-option",L"answer-option"});
            if(!recognized||b.left<frame.left+ww/8||b.top<frame.top+wh/8)continue;
            out.push_back({n,0,b,on!=0});
        }else{
            bool hint=contains(info,{L"chat-input",L"composer",L"prosemirror",L"prompt-textarea",L"chatinput",L"agent-input",L"agentinput",L"chat-editor",L"chat-box",L"ask antigravity",L"message agent",L"ask a question",L"send message",L"ask codex",L"ask anything",L"follow-up",L"send a message",L"message input",L"tell codex",L"what should we",L"输入消息",L"输入问题",L"回复",L"发送消息",L"询问",L"后续",L"交给 codex",L"输入指令",L"描述任务",L"向智能体",L"给智能体",L"输入提示词",L"输入您的问题",L"给代理发送消息"});
            bool multi=contains(props,{L"multiline=true"})||contains(id,{L"prosemirror",L"lexical",L"contenteditable",L"tiptap"});
            bool pinned=point&&PtInRect(&b,POINT{frame.left+LONG(point->x*ww),frame.bottom-point->bottom});
            CandidateBox cb{int(b.top-frame.top),int(b.right-b.left),int(b.bottom-b.top),wh,ww,true,true,false,hint||pinned,false,multi,on!=0};
            int rank=score(cb);if(rank<0)continue;
            out.push_back({n,rank+(pinned?200:0),b,on!=0});
        }
    }
    std::sort(out.begin(),out.end(),[&](const Hit& x,const Hit& y){
        if(!choices)return x.rank>y.rank;
        return x.box.top!=y.box.top?x.box.top<y.box.top:x.box.left<y.box.left;
    });
    return out;
}
thread_local PickerSession picker;
bool pickerFocused(HWND w,const Automation& a){
    if(!a||!same(w))return false;
    Node first;if(FAILED(a->GetFocusedElement(&first))||!first)return false;
    BOOL pwd=TRUE,off=TRUE,enabled=FALSE;
    first->get_CurrentIsPassword(&pwd);first->get_CurrentIsOffscreen(&off);first->get_CurrentIsEnabled(&enabled);
    if(pwd||off||!enabled)return false;
    RECT box{},window{};
    if(FAILED(first->get_CurrentBoundingRectangle(&box))||!GetWindowRect(w,&window))return false;
    if(box.bottom<=box.top||box.right<=box.left||box.top<window.top||box.left<window.left||box.right>window.right+4||box.bottom>window.bottom+4)return false;
    PopupHint hint{};
    ComPtr<IUIAutomationTreeWalker> walker;
    if(FAILED(a->get_ControlViewWalker(&walker)))return false;
    Node cur=first;
    for(int i=0;i<7&&cur;++i){
        CONTROLTYPEID kind=0;cur->get_CurrentControlType(&kind);
        if(kind==UIA_DocumentControlTypeId&&i>0)break;
        auto ar=meta(cur,UIA_AriaRolePropertyId,false);
        auto props=meta(cur,UIA_AriaPropertiesPropertyId,false);
        auto cls=meta(cur,UIA_ClassNamePropertyId,false)+L" "+meta(cur,UIA_AutomationIdPropertyId,false);
        auto desc=cls+L" "+meta(cur,UIA_NamePropertyId,false)+L" "+meta(cur,UIA_HelpTextPropertyId,false);
        if(!i){
            hint.composer=contains(cls,{L"prosemirror",L"tiptap",L"lexical",L"contenteditable",L"prompt-textarea",L"chat-input",L"chatinput",L"monaco",L"codemirror",L"xterm"})||contains(props,{L"multiline=true"});
            hint.forbidden=contains(desc,{L"approve",L"permission",L"password",L"terminal",L"confirm payment",L"批准",L"授权",L"密码",L"终端"});
            hint.entry=kind==UIA_EditControlTypeId||kind==UIA_ComboBoxControlTypeId||ar==L"textbox"||ar==L"searchbox"||ar==L"combobox";
            hint.option=kind==UIA_ListItemControlTypeId||kind==UIA_MenuItemControlTypeId||ar==L"option"||ar==L"menuitem";
            if(!hint.entry&&!hint.option)return false;
        }
        hint.project|=contains(desc,{L"project",L"workspace",L"工作区",L"项目",L"文件夹",L"folder"});
        hint.palette|=kind==UIA_ListControlTypeId||kind==UIA_MenuControlTypeId||kind==UIA_ComboBoxControlTypeId||
            ar==L"dialog"||ar==L"listbox"||ar==L"menu"||ar==L"combobox"||ar==L"searchbox"||
            contains(props,{L"autocomplete=list",L"haspopup=listbox",L"modal=true"})||
            contains(cls,{L"cmdk",L"popover",L"picker",L"palette",L"combobox"});
        hint.search|=ar==L"searchbox"||ar==L"combobox"||contains(desc,{L"search",L"filter",L"find",L"搜索",L"搜寻",L"选择",L"筛选",L"查找"});
        if(inProjectList(hint))return same(w)&&focused(a,first);
        Node parent;if(FAILED(walker->GetParentElement(cur.Get(),&parent)))break;
        cur=parent;
    }
    return false;
}
std::wstring navigate(HWND w,Host app,Gesture g){
    picker.clear();
    if(app==Host::Other)return L"项目切换仅支持 Codex、Antigravity 和 Agent QQ 群";
    auto b=bindingFor(bindings(app),g);
    const std::wstring fail=L"未触发，请松开键盘修饰键并保持原窗口";
    if(g==Gesture::NewProjectChat&&app==Host::AgentGroup){
        auto nb=newProjectChatShortcut(app);
        if(!shortcut(w,nb))return fail;
        return L"新建群聊 · "+shortcutText(nb);
    }
    if(g==Gesture::NewProjectChat&&app==Host::Codex){
        if(!shortcut(w,newProjectChatShortcut(app)))return fail;
        Sleep(360);
        if(!same(w))return L"已切换窗口，停止选择项目";
    }
    if(!shortcut(w,b))return fail;
    if(g==Gesture::Older||g==Gesture::Newer)
        return (g==Gesture::Older?L"上一对话 · ":L"下一对话 · ")+shortcutText(b);
    picker.arm(w,GetTickCount64());
    return L"选择项目 · 上下切换，OK 确认，返回取消";
}
Node composer(HWND w,const Automation& a){
    auto v=matches(w,a,false);
    if(v.empty()||(v.size()>1&&v[0].rank-v[1].rank<8))return {};
    return acceptable(v[0].node)?v[0].node:Node{};
}
}
void resetNavigation(){picker.clear();}
bool allowed(HWND w){return !family(w).empty();}
bool focusComposer(HWND w){
    auto a=make();if(!a||!same(w))return false;
    if(picker.active(w,GetTickCount64())&&pickerFocused(w,a))return false;
    picker.clear();
    auto n=composer(w,a);
    if(n&&selectNode(w,a,n)&&same(w))return true;
    if(family(w)!=L"antigravity"||!shortcut(w,{'L',kCtrl}))return false;
    // Antigravity App's Focus the message box. Learn only a verified focused
    // edit within this window so subsequent inserts/sends can re-check it.
    for(int i=0;i<6&&same(w);++i){
        Sleep(45);
        if(same(w)&&remember(w)&&focusedInput(w))return true;
    }
    return false;
}
bool focusedInput(HWND w){
    auto a=make();if(!a||!same(w))return false;
    auto n=composer(w,a);return n&&same(w)&&focused(a,n);
}
bool remember(HWND w){
    auto app=family(w);if(app.empty()||!same(w))return false;
    auto a=make();Node n;RECT f{},b{};
    if(!a||FAILED(a->GetFocusedElement(&n))||!acceptable(n)||!GetWindowRect(w,&f)||
       FAILED(n->get_CurrentBoundingRectangle(&b))||b.right<=b.left||f.right<=f.left||!same(w))return false;
    POINT p{(b.left+b.right)/2,b.bottom-std::min<LONG>(12,(b.bottom-b.top)/2)};
    if(!PtInRect(&f,p))return false;
    std::scoped_lock guard(anchorsMu);
    anchors[app]={double(p.x-f.left)/(f.right-f.left),int(f.bottom-p.y)};
    return true;
}
void forget(HWND w){std::scoped_lock guard(anchorsMu);if(!w)anchors.clear();else anchors.erase(family(w));}
bool insertText(HWND w,const std::wstring& text){
    if(text.empty()||text.size()>8192||!focusedInput(w)||!modifiersFree())return false;
    std::vector<INPUT> events;
    for(wchar_t c:text){
        if(c<32||c==127||c==0x2028||c==0x2029)c=L' ';
        auto item=key(0);item.ki.wScan=c;item.ki.dwFlags=KEYEVENTF_UNICODE;
        events.push_back(item);item.ki.dwFlags|=KEYEVENTF_KEYUP;events.push_back(item);
    }
    return same(w)&&send(events);
}
bool Chord::press(HWND w){
    if(pressed||!same(w)||!modifiersFree()||(GetAsyncKeyState('M')&0x8000))return false;
    std::array<INPUT,2> e{key(VK_CONTROL),key('M')};
    UINT n=SendInput(2,e.data(),sizeof(INPUT));
    if(n==1){INPUT up=key(VK_CONTROL,true);SendInput(1,&up,sizeof(INPUT));}
    return pressed=n==2;
}
void Chord::release(){
    if(!pressed)return;
    std::array<INPUT,2> e{key('M',true),key(VK_CONTROL,true)};
    UINT n=SendInput(2,e.data(),sizeof(INPUT));
    if(n<2)SendInput(2-n,e.data()+n,sizeof(INPUT));
    pressed=false;
}
std::wstring handleGesture(HWND w,Gesture g){
    if(!same(w)||g==Gesture::None)return {};
    if(navigationAction(g))return navigate(w,projectHost(family(w)),g);
    auto a=make();if(!a)return L"无法访问输入框";
    if(picker.active(w,GetTickCount64())){
        bool isList=pickerFocused(w,a);
        if(g==Gesture::Prev||g==Gesture::Next){
            picker.arm(w,GetTickCount64());
            return tap(w,g==Gesture::Prev?VK_UP:VK_DOWN)?L"项目列表 · 上下选择，OK 确认":L"未移动";
        }
        if(g==Gesture::Choose||g==Gesture::Send){
            if(!isList){
                picker.clear();
                return L"未确认项目列表，未按回车。可长按主页重试";
            }
            picker.clear();
            return tap(w,VK_RETURN)?L"已按下项目确认键":L"未确认项目";
        }
        picker.clear();
        if(g==Gesture::Focus||g==Gesture::Escape){
            if(!isList)return L"已退出项目导航";
            return tap(w,VK_ESCAPE)?L"已关闭项目列表":L"未关闭";
        }
        if(isList)return L"请先完成项目选择";
    }
    const std::wstring no=L"请先点一次输入框，再按 Ctrl+Alt+F8 记住位置";
    if(g==Gesture::Focus||g==Gesture::Send||g==Gesture::Undo||g==Gesture::Redo){
        if(family(w)==L"antigravity"&&!focusComposer(w))return no;
        auto n=composer(w,a);if(!selectNode(w,a,n)||!same(w))return no;
        if(g==Gesture::Focus)return L"已定位输入框";
        if(!focused(a,n))return no;
        if(g==Gesture::Send)return tap(w,VK_RETURN)?L"已按下发送键":L"未发送，请松开修饰键";
        bool redo=g==Gesture::Redo;
        return tap(w,redo?'Y':'Z',VK_CONTROL)?(redo?L"重做":L"撤销"):L"操作已取消";
    }
    if(g==Gesture::Escape)return tap(w,VK_ESCAPE)?L"取消":L"未执行";
    if(g==Gesture::PageUp||g==Gesture::PageDown)return tap(w,g==Gesture::PageUp?VK_PRIOR:VK_NEXT)?L"翻页":L"未执行";
    if(g==Gesture::TabBack||g==Gesture::TabNext)return tap(w,VK_TAB,g==Gesture::TabBack?VK_SHIFT:0)?L"已移动焦点":L"未移动";
    auto opts=matches(w,a,true);
    int cur=-1;for(size_t i=0;i<opts.size();++i)if(opts[i].selected)cur=int(i);
    if(g==Gesture::Choose){
        if(cur>=0&&focused(a,opts[cur].node)){
            auto roleName=meta(opts[cur].node,UIA_AriaRolePropertyId,false);
            return tap(w,roleName==L"option"?VK_RETURN:VK_SPACE)?L"已选择":L"未选择";
        }
        if(!opts.empty())return selectNode(w,a,opts[0].node)?L"已聚焦第一项，短按 OK 选择":L"可用左右键移动焦点";
        return focusComposer(w)?L"已聚焦，长按 OK 发送":no;
    }
    if(opts.empty())return tap(w,g==Gesture::Prev?VK_UP:VK_DOWN)?L"方向键":L"未执行";
    int count=int(opts.size());
    int at=cur<0?(g==Gesture::Prev?count-1:0):(cur+count+(g==Gesture::Prev?-1:1))%count;
    return selectNode(w,a,opts[at].node)?L"选项 "+std::to_wstring(at+1)+L" / "+std::to_wstring(count):L"可用左右键移动焦点";
}
}