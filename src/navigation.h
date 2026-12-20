#pragma once
#include "controls.h"
#include <array>
#include <string_view>

namespace rt {
enum class Host {Other, Codex, Antigravity, AgentGroup};
inline Host projectHost(std::wstring_view name) {
    if(name==L"codex")return Host::Codex;
    if(name==L"antigravity")return Host::Antigravity;
    if(name==L"agent-group")return Host::AgentGroup;
    return Host::Other;
}
inline std::wstring_view appFamily(std::wstring_view lowerPath) {
    auto exe=lowerPath.substr(lowerPath.find_last_of(L"\\/")+1);
    if(exe==L"codex.exe"||(exe==L"chatgpt.exe"&&lowerPath.find(L"openai.codex_")!=lowerPath.npos))return L"codex";
    if(exe==L"antigravity.exe")return L"antigravity";
    if(exe==L"qoder.exe")return L"qoder";
    if(exe==L"deepseek harness.exe"||exe==L"deepseek-harness.exe")return L"deepseek";
    return {};
}
inline std::wstring_view appFamilyForWindow(std::wstring_view lowerPath, std::wstring_view title) {
    if(auto f=appFamily(lowerPath);!f.empty())return f;
    auto exe=lowerPath.substr(lowerPath.find_last_of(L"\\/")+1);
    if(exe==L"agentqqgroup.exe")return L"agent-group";
    if((exe==L"msedge.exe"||exe==L"chrome.exe")&&title.starts_with(L"Agent QQ 群 · "))return L"agent-group";
    return {};
}
inline constexpr bool nonEmptyRect(long left, long top, long right, long bottom) {
    return right > left && bottom > top;
}
inline constexpr bool addrArrayValid(bool succeeded, bool nonNull, int length) {
    return succeeded && nonNull && length >= 0;
}
inline constexpr bool verifiedBrowserApp(bool hasBrowserChrome, bool hasWorkspaceMarker) {
    return !hasBrowserChrome && hasWorkspaceMarker;
}
inline bool navigationAction(Gesture g){
    return g==Gesture::Projects||g==Gesture::NewProjectChat||g==Gesture::Older||g==Gesture::Newer;
}
// All entries are local to our app. No OS-wide registration. Modifier bit
// layout matches Win32's hot-key control (Shift=1, Ctrl=2, Alt=4).
struct Binding {
    unsigned key{},mods{};
    bool operator==(const Binding&) const=default;
};
inline constexpr unsigned kShift=1,kCtrl=2,kAlt=4;
using Bindings=std::array<Binding,3>;
inline constexpr Bindings defaults(Host app){
    if(app==Host::Codex||app==Host::AgentGroup)return {{{'O',kCtrl|kAlt|kShift},{VK_OEM_4,kCtrl|kAlt},{VK_OEM_6,kCtrl|kAlt}}};
    if(app==Host::Antigravity)return {{{'K',kCtrl|kShift},{VK_UP,kAlt},{VK_DOWN,kAlt}}};
    return {};
}
inline constexpr Binding newProjectChatShortcut(Host app){
    if(app==Host::Codex)return {'N',kCtrl};
    if(app==Host::AgentGroup)return {'N',kCtrl|kAlt};
    return {};
}
inline bool usable(Binding b){
    if(!b.mods||b.mods>7)return false;
    if((b.mods&kAlt)&&(b.key==VK_F4||b.key==VK_TAB))return false;
    if((b.mods==kCtrl||b.mods==(kCtrl|kShift))&&(b.key=='W'||b.key=='Q'||b.key=='M'))return false;
    if(b.mods==(kCtrl|kAlt)&&b.key==VK_F8)return false;
    if(b.mods==kShift&&(b.key<VK_F1||b.key>VK_F12))return false;
    return (b.key>='A'&&b.key<='Z')||(b.key>='0'&&b.key<='9')||
        (b.key>=VK_F1&&b.key<=VK_F12)||(b.key>=VK_PRIOR&&b.key<=VK_DOWN)||
        b.key==VK_TAB||b.key==VK_OEM_4||b.key==VK_OEM_6||b.key==VK_OEM_1||
        b.key==VK_OEM_PERIOD||b.key==VK_OEM_COMMA||b.key==VK_OEM_2;
}
inline bool validBindings(const Bindings& keys){
    return usable(keys[0])&&usable(keys[1])&&usable(keys[2])&&
           keys[0]!=keys[1]&&keys[1]!=keys[2]&&keys[0]!=keys[2];
}
inline auto sequence(Binding b){
    std::array<WORD,4> keys{};size_t n=0;
    if(b.mods&kCtrl)keys[n++]=VK_CONTROL;
    if(b.mods&kAlt)keys[n++]=VK_MENU;
    if(b.mods&kShift)keys[n++]=VK_SHIFT;
    keys[n++]=static_cast<WORD>(b.key);
    return std::pair{keys,n};
}
inline Binding bindingFor(const Bindings& b,Gesture g){
    return b[g==Gesture::Older?1:g==Gesture::Newer?2:0];
}
inline constexpr Binding defaultMicKey{'V',kCtrl|kAlt|kShift};
inline bool usableMicKey(Binding b){
    if(b.mods==0)return b.key>=VK_F13&&b.key<=VK_F24;
    if(!usable(b)||(b.mods&(kCtrl|kAlt))!=(kCtrl|kAlt))return false;
    if(b.mods==7&&(b.key=='I'||b.key=='G'||b.key=='O'))return false;
    return b!=newProjectChatShortcut(Host::AgentGroup);
}
inline UINT micModifiers(Binding b){
    // HOTKEYF_SHIFT/ALT and RegisterHotKey's MOD_SHIFT/ALT use opposite bits.
    return MOD_NOREPEAT|((b.mods&kCtrl)?MOD_CONTROL:0u)|
           ((b.mods&kAlt)?MOD_ALT:0u)|((b.mods&kShift)?MOD_SHIFT:0u);
}
std::wstring readVoiceMode();
bool writeVoiceMode(const wchar_t* mode);
Binding micBinding();
bool saveMicBinding(Binding b);
inline std::wstring shortcutText(Binding b){
    std::wstring s;
    if(b.mods&kCtrl)s+=L"Ctrl+";
    if(b.mods&kAlt)s+=L"Alt+";
    if(b.mods&kShift)s+=L"Shift+";
    if(b.key>=VK_F13&&b.key<=VK_F24)return s+L"F"+std::to_wstring(b.key-VK_F1+1);
    switch(b.key){
        case VK_OEM_4:return s+L"[";
        case VK_OEM_6:return s+L"]";
        case VK_UP:return s+L"↑";
        case VK_DOWN:return s+L"↓";
        case VK_LEFT:return s+L"←";
        case VK_RIGHT:return s+L"→";
        case VK_TAB:return s+L"Tab";
        case VK_PRIOR:return s+L"PgUp";
        case VK_NEXT:return s+L"PgDn";
        default:break;
    }
    if((b.key>='A'&&b.key<='Z')||(b.key>='0'&&b.key<='9'))return s+wchar_t(b.key);
    wchar_t name[48]{};
    if(GetKeyNameTextW(LONG(MapVirtualKeyW(b.key,MAPVK_VK_TO_VSC)<<16),name,48)>0)return s+name;
    return s+L"?";
}
// Resolve simultaneous reports before releasing the ordinary Home/Tab actions.
// Nothing is sent while a chord is held. The first release commits it once.
class RemoteKeys {
    struct Press {HWND w{};Ms at{};bool consumed=false;};
    std::array<Press,mappedKeyCount> pressed{};
    Key pair=Key::Unknown;
    bool blocked=false;
public:
    void clear(){pressed={};pair=Key::Unknown;blocked=false;}
    void cancel(Key k){
        if(k==Key::Unknown){clear();return;}
        if(unsigned(k)<pressed.size())pressed[unsigned(k)]={};
        pair=Key::Unknown;
        for(auto& p:pressed)if(p.at)p.consumed=true;
    }
    Gesture input(HWND w,Ms at,Key k,bool down){
        auto i=unsigned(k);
        if(!i||i>=pressed.size()||!w)return Gesture::None;
        if(down){
            for(auto& p:pressed)if(p.at&&(p.w!=w||at-p.at>6000)){clear();break;}
            if(pressed[i].at)return Gesture::None;
            pressed[i]={w,at,false};
            unsigned count=0;Key other=Key::Unknown;
            for(unsigned j=1;j<pressed.size();++j)if(pressed[j].at){++count;if(j!=i)other=Key(j);}
            if(count>1){
                for(auto& p:pressed)if(p.at)p.consumed=true;
                if(!blocked&&count==2&&projectPair(k,other))pair=horizontal(k)?k:other;
                else {blocked=true;pair=Key::Unknown;}
            }
            return Gesture::None;
        }
        auto old=pressed[i];pressed[i]={};
        if(!old.at)return Gesture::None;
        const Ms held=at-old.at;
        if(old.w!=w||held>6000){clear();return Gesture::None;}
        if(blocked){
            if(std::none_of(pressed.begin(),pressed.end(),[](auto& p){return p.at!=0;}))clear();
            return Gesture::None;
        }
        if(pair!=Key::Unknown&&(k==Key::Home||k==pair)){
            auto g=pair==Key::Left?Gesture::Older:Gesture::Newer;pair=Key::Unknown;
            return g;
        }
        return old.consumed?Gesture::None:gesture(k,std::max<Ms>(20,held));
    }
};
// Some 26.2 remotes send Home, release, then a direction, even when the user
// held both. Delay Home once; consume a following left/right as a prefix.
struct NavKeys {
    RemoteKeys held;
    static constexpr Ms gap=800;
    HWND owner=nullptr;
    Ms dueAt=0,echoUntil=0;
    Gesture pending=Gesture::None;
    Key prefixed=Key::Unknown;
    bool suppressHome=false;
    bool waiting()const{return pending!=Gesture::None;}
    void clear(){*this=NavKeys{};}
    void cancel(Key k){
        if(k==Key::Unknown){clear();return;}
        held.cancel(k);pending=Gesture::None;prefixed=Key::Unknown;suppressHome=false;
    }
    Gesture elapsed(HWND w,Ms t){
        if(!w||w!=owner){clear();return Gesture::None;}
        if(!waiting()||t<dueAt)return Gesture::None;
        auto g=pending;pending=Gesture::None;
        return t-dueAt<700?g:Gesture::None;
    }
    // Returns a single action for the current edge. If a non-direction key
    // arrives early, open the picker on its DOWN edge, before processing its UP.
    Gesture input(HWND w,Ms t,Key k,bool down){
        if(!w){clear();return Gesture::None;}
        if(w!=owner){clear();owner=w;}
        Gesture early=Gesture::None;
        if(down&&waiting()){
            if(horizontal(k)&&t<=dueAt)prefixed=k;
            else if(k!=Key::Home&&k!=Key::YouTube&&k!=Key::Netflix&&t<dueAt+700)early=pending;
            pending=Gesture::None;
        }
        if(down&&k==Key::Home)suppressHome=t<=echoUntil&&echoUntil!=0;
        auto g=held.input(w,t,k,down);
        if(down)return early;
        if(g==Gesture::Projects||g==Gesture::NewProjectChat){
            if(!suppressHome){pending=g;dueAt=t+gap;}
            suppressHome=false;return Gesture::None;
        }
        if(k==prefixed){
            prefixed=Key::Unknown;
            if(g!=Gesture::None)g=k==Key::Left?Gesture::Older:Gesture::Newer;
        }
        if((horizontal(k)||k==Key::Home)&&(g==Gesture::Older||g==Gesture::Newer)){
            pending=Gesture::None;echoUntil=t+gap;
        }
        return g;
    }
};
struct PickerSession{
    HWND owner{};
    Ms expires{};
    void clear(){owner=nullptr;expires=0;}
    void arm(HWND w,Ms now){owner=w;expires=now+45000;}
    bool active(HWND w,Ms now){
        if(!w||owner!=w||now>=expires)clear();
        return owner!=nullptr;
    }
};
struct PopupHint {
    bool password=false,forbidden=false,composer=false;
    bool entry=false,search=false,project=false,option=false,palette=false;
};
inline bool inProjectList(PopupHint h){
    if(h.password||h.forbidden||h.composer)return false;
    return h.option&&(h.palette||h.project) ||
           h.entry&&(h.project||(h.search&&h.palette));
}
Bindings bindings(Host app);
bool saveBindings(Host app,const Bindings& keys);
void resetNavigation();
#ifdef RT_TEST
void setNavigationConfigDirForTest(const wchar_t* dir);
void clearNavigationCacheForTest();
#endif
}