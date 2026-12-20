#include <windows.h>
#include <objbase.h>
#include "speech.h"
#include "cable.h"
#include "mic_capture.h"
#include "engine.h"
#include "controls.h"
#include "link.h"
#include "nav_dialog.h"
#include "keys.h"
#include "mimo.h"
#include "key_store.h"
#include "components.h"
#include <filesystem>
#include <fstream>
#include <winrt/Windows.Data.Json.h>
#include <wincrypt.h>
#include <cstdio>
#include <cassert>
static void keyCases(){
    using namespace rt;
    constexpr Key expected[]={Key::Up,Key::Down,Key::Left,Key::Right,Key::Ok,Key::Back};
    constexpr unsigned index[]={3,4,5,6,7,11};
    constexpr unsigned usages[]={0x42,0x43,0x44,0x45,0x41,0x224};
    for(int i=0;i<6;++i){
        assert(consumer(usages[i])==expected[i]);
        for(int n:{1,2,8}){
            std::string f="report 29 00"+std::string((n-1)*2,'0');
            auto released=parseNotice(f);
            f[11]="0123456789abcdef"[index[i]];
            auto pressed=parseNotice(f);
            assert(pressed.kind==Notice::Key&&pressed.code==index[i]&&int(pressed.length)==n);
            assert(selector(pressed.code)==expected[i]&&released.code==0);
            for(bool nativeFirst:{false,true}){
                int downs=0,ups=0;
                auto emit=[&](Key k,bool down){assert(k==expected[i]);if(down)++downs;else ++ups;};
                auto nope=[](Key){assert(false);};
                KeyMux m;
                auto native=[&]{m.edge(expected[i],true,Route::Native,emit);m.edge(expected[i],false,Route::Native,emit);};
                if(nativeFirst)native();
                m.report(pressed,emit,nope);m.report(pressed,emit,nope);
                m.report(released,emit,nope);m.report(released,emit,nope);
                if(!nativeFirst)native();
                assert(downs==1&&ups==1);
            }
        }
    }
    for(auto invalid:{"report 1d 64","report 1d 03","report 3c 03","report 3f 0002","report 29 0000030000000000","report 29 0300010000000000","report 29 03ff","report 29 070","report 29 18","report 29 0x","report 29 07 b","report zz 03","hello"}){
        assert(parseNotice(invalid).kind==Notice::None);
    }
    assert(parseNotice("truncated").kind==Notice::Unavailable);
    assert(parseNotice("unbound").kind==Notice::Detached);
    {
        // Verify KeyDiagnostics tracks ignored handles / bad shapes / accepted strictly without altering filter semantics.
        KeyDiagnostics kd{};
        assert(parseNotice("report 1d 64",&kd).kind==Notice::None);
        assert(kd.reports==1&&kd.ignoredHandle==1&&kd.lastHandle==0x1d&&kd.accepted==0);
        assert(formatKeyDiag(kd).find(L"0x1d")!=std::wstring::npos);
        assert(parseNotice("report 29 03ff",&kd).kind==Notice::None);
        assert(kd.badShape==1&&kd.lastLen==2);
        assert(parseNotice("report 29 000",&kd).kind==Notice::None);
        assert(kd.badShape==2&&kd.lastLen==2); // odd hex length normalized to byte count
        assert(parseNotice("report zz 03",&kd).kind==Notice::None);
        assert(kd.badShape==3);
        assert(parseNotice("truncated",&kd).kind==Notice::Unavailable&&kd.truncated==1);
        assert(parseNotice("unbound",&kd).kind==Notice::Detached&&kd.detached==1);
        assert(parseNotice("report 29 07",&kd).kind==Notice::Key&&kd.accepted==1&&kd.lastCode==7);
        auto kdText=formatKeyDiag(kd);
        assert(kdText.find(L"忽略句柄 0x29")==std::wstring::npos&&kdText.find(L"非0x29句柄 ×1")!=std::wstring::npos&&kdText.find(L"×3")!=std::wstring::npos);
        assert(kdText.find(L"ETW截断")!=std::wstring::npos);
    }
    KeyMux stream;unsigned clicks=0,cancel=0;
    for(auto text:{"report 29 0700000000000000","report 29 0300000000000000","report 29 0000000000000000"})
        stream.report(parseNotice(text),[&](Key k,bool down){if(!down){assert(k==Key::Up);++clicks;}},[&](Key k){assert(k==Key::Ok);++cancel;});
    assert(clicks==1&&cancel==1);
    puts("Google A0: six keys x 1/2/8-byte layouts; two source orders, duplicates, cancellation and non-key exclusion passed.");
}
static void navigation(){
    using namespace rt;
    assert(appFamily(L"c:\\program files\\windowsapps\\openai.codex_1\\app\\chatgpt.exe")==L"codex");
    assert(appFamily(L"c:\\apps\\chatgpt.exe").empty());
    assert(appFamily(L"c:\\example\\appdata\\local\\programs\\antigravity\\antigravity.exe")==L"antigravity");
    assert(appFamily(L"c:\\example\\antigravity\\other.exe").empty());
    assert(appFamily(L"c:\\example\\antigravity\\uninstall antigravity.exe").empty());
    for(auto name:{L"qoder.exe",L"deepseek harness.exe",L"deepseek-harness.exe"}){
        auto family=appFamily(name);
        assert(!family.empty()&&projectHost(family)==Host::Other);
    }
    auto c=defaults(Host::Codex);auto a=defaults(Host::Antigravity);auto g=defaults(Host::AgentGroup);
    assert(validBindings(c)&&validBindings(a)&&validBindings(g)&&!validBindings(defaults(Host::Other)));
    assert(appFamilyForWindow(L"c:\\program files\\microsoft\\edge\\application\\msedge.exe",L"Agent QQ 群 · 跨 Harness 协作")==L"agent-group");
    assert(appFamilyForWindow(L"c:\\program files\\google\\chrome\\application\\chrome.exe",L"Agent QQ 群 · 办公群")==L"agent-group");
    assert(appFamilyForWindow(L"c:\\tools\\agentqqgroup.exe",L"")==L"agent-group");
    // Strict prefix + fail-closed browser verification: reject lookalike/loose titles.
    assert(appFamilyForWindow(L"c:\\program files\\google\\chrome\\application\\chrome.exe",L"Agent QQ 群").empty());
    assert(appFamilyForWindow(L"c:\\program files\\microsoft\\edge\\application\\msedge.exe",L"冒牌 Agent QQ 群 · 跨 Harness 协作").empty());
    assert(appFamilyForWindow(L"c:\\program files\\microsoft\\edge\\application\\msedge.exe",L"GitHub - malemeng").empty());
    assert(appFamilyForWindow(L"c:\\program files\\google\\chrome\\application\\chrome.exe",L"").empty());
    assert(appFamilyForWindow(L"c:\\windows\\notepad.exe",L"Agent QQ 群 · fake.txt").empty());
    assert(!nonEmptyRect(0,0,0,0));
    assert(!nonEmptyRect(10,20,10,40));
    assert(!nonEmptyRect(10,20,100,20));
    assert(nonEmptyRect(10,20,100,45));
    assert(addrArrayValid(true,true,0));
    assert(addrArrayValid(true,true,2));
    assert(!addrArrayValid(true,false,0));
    assert(!addrArrayValid(false,true,1));
    assert(!addrArrayValid(true,true,-1));
    assert(verifiedBrowserApp(nonEmptyRect(0,0,0,0),true));
    assert(!verifiedBrowserApp(nonEmptyRect(10,20,100,45),true));
    assert(!verifiedBrowserApp(nonEmptyRect(0,0,0,0),false));
    assert(verifiedBrowserApp(false,true));
    assert(!verifiedBrowserApp(true,true));
    assert(!verifiedBrowserApp(false,false));
    assert(!verifiedBrowserApp(true,false));
    assert(projectHost(L"agent-group")==Host::AgentGroup);
    {
        constexpr std::wstring_view hidP=L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&";
        constexpr std::wstring_view bleP=L"BTHLEDEVICE\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&";
        assert(parseRemoteMac(L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&0110_475451787331",hidP)==0x475451787331ULL);
        assert(parseRemoteMac(L"BTHLEDEVICE\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&0205_475451787331",bleP)==0x475451787331ULL);
        assert(parseRemoteMac(L"bthledevice\\{00001812-0000-1000-8000-00805f9b34fb}_dev_vid&0118d1_pid&9450_rev&0110_475451787331",bleP)==0x475451787331ULL);
        assert(parseRemoteMac(L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9999_REV&0110_475451787331",hidP)==0);
        assert(parseRemoteMac(L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&ZZZZ_475451787331",hidP)==0);
        assert(parseRemoteMac(L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&0110_000000000000",hidP)==0);
        assert(reconnectBackoffMs(0)==1000u&&reconnectBackoffMs(1)==2000u&&reconnectBackoffMs(2)==4000u&&reconnectBackoffMs(3)==5000u&&reconnectBackoffMs(9)==5000u);
        // Verify KeyTap rebind retry exhaustion (3x @ 500ms) and deferred Voice::caps() resend.
        RebindState rb;
        assert(rb.scheduleRetry(1000)&&rb.retryAt==1500&&!rb.retryDue(1499)&&rb.retryDue(1500));
        assert(rb.beginAttempt()&&rb.tries==1&&rb.scheduleRetry(1500)&&rb.retryAt==2000);
        assert(rb.beginAttempt()&&rb.tries==2&&rb.scheduleRetry(2000)&&rb.retryAt==2500);
        assert(rb.beginAttempt()&&rb.tries==3&&!rb.scheduleRetry(2500)&&rb.retryAt==0);
        rb.onConfirmedKey();
        assert(rb.tries==0&&rb.scheduleRetry(3000));
        assert(rb.beginAttempt()&&rb.tries==1);
        rb.onAttached(3500);
        assert(rb.capsPending&&!rb.takeCapsIfDue(3724,false));
        assert(!rb.takeCapsIfDue(3725,true)&&rb.capsPending); // deferred while voice is live
        assert(rb.takeCapsIfDue(3900,false)&&!rb.capsPending);
        assert(!rb.takeCapsIfDue(4000,false));
        rb.onAttached(4100);
        rb.clearPending();
        assert(!rb.capsPending&&rb.retryAt==0&&!rb.takeCapsIfDue(5000,false));
    }
    assert(shortcutText(g[0])==L"Ctrl+Alt+Shift+O");
    assert(shortcutText(g[1])==L"Ctrl+Alt+["&&shortcutText(g[2])==L"Ctrl+Alt+]");
    assert(shortcutText(newProjectChatShortcut(Host::Codex))==L"Ctrl+N");
    assert(shortcutText(newProjectChatShortcut(Host::AgentGroup))==L"Ctrl+Alt+N");
    assert(shortcutText(c[0])==L"Ctrl+Alt+Shift+O");
    assert(shortcutText(c[1])==L"Ctrl+Alt+["&&shortcutText(c[2])==L"Ctrl+Alt+]");
    assert(shortcutText(a[0])==L"Ctrl+Shift+K");
    assert(shortcutText(a[1])==L"Alt+↑"&&shortcutText(a[2])==L"Alt+↓");
    auto [keys,n]=sequence(c[0]);assert(n==4&&keys[0]==VK_CONTROL&&keys[1]==VK_MENU&&keys[2]==VK_SHIFT&&keys[3]=='O');
    assert(!usable({VK_F4,kAlt})&&!usable({'Q',kCtrl})&&!usable({'M',kCtrl})&&!usable({VK_RETURN,kCtrl}));
    assert(!validBindings({c[0],c[0],c[1]}));
    INITCOMMONCONTROLSEX ctrls{sizeof(ctrls),ICC_HOTKEY_CLASS};
    assert(InitCommonControlsEx(&ctrls));
    HWND host=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,460,350,0,0,GetModuleHandleW(nullptr),nullptr);
    assert(host);
    NavDialog dlg;dlg.window=host;dlg.create();
    assert(SendMessageW(dlg.which,CB_GETCOUNT,0,0)==3);
    assert(dlg.micField&&IsWindowEnabled(dlg.micField));
    SendMessageW(dlg.micField,WM_KEYDOWN,VK_F13,0);
    assert((dlg.voice==Binding{VK_F13,0}));
    for(auto b:{c,a,g}){dlg.fill(b);assert(dlg.read()==b);}
    DestroyWindow(host);DeleteObject(dlg.font);
    // Test AgentGroup shortcuts.ini persistence in an isolated temp dir + real disk reload.
    {
        wchar_t tmpRoot[MAX_PATH]{};
        assert(GetTempPathW(MAX_PATH,tmpRoot)>0);
        std::wstring testDir=std::wstring(tmpRoot)+L"rt-nav-test-"+std::to_wstring(GetCurrentProcessId());
        setNavigationConfigDirForTest(testDir.c_str());
        assert(micBinding()==defaultMicKey);
        assert(readVoiceMode().empty());
        assert(writeVoiceMode(L"English")&&readVoiceMode()==L"English");
        assert(saveMicBinding({VK_F13,0}));
        clearNavigationCacheForTest();
        assert((micBinding()==Binding{VK_F13,0}));
        assert(readVoiceMode()==L"English");
        assert(!saveMicBinding({'M',kCtrl}));
        assert(bindings(Host::AgentGroup)==g);
        Bindings custom{{{'P',kCtrl|kAlt|kShift},{VK_UP,kCtrl|kAlt},{VK_DOWN,kCtrl|kAlt}}};
        assert(saveBindings(Host::AgentGroup,custom));
        clearNavigationCacheForTest();
        assert(bindings(Host::AgentGroup)==custom);
        assert(bindings(Host::Codex)==c&&bindings(Host::Antigravity)==a);
        setNavigationConfigDirForTest(nullptr);
        DeleteFileW((testDir+L"\\shortcuts.ini").c_str());
        RemoveDirectoryW(testDir.c_str());
    }
    auto x=reinterpret_cast<HWND>(INT_PTR(1)),y=reinterpret_cast<HWND>(INT_PTR(2));
    PickerSession pick;
    assert(!pick.active(x,120));pick.arm(x,400);assert(pick.active(x,401));
    assert(!pick.active(y,402)&&!pick.active(x,403));pick.arm(x,10);assert(!pick.active(x,45010));
    PopupHint h{};h.entry=true;
    assert(!inProjectList(h));h.project=true;assert(inProjectList(h));h.password=true;assert(!inProjectList(h));
    h.password=false;h.composer=true;assert(!inProjectList(h));h.composer=false;h.forbidden=true;assert(!inProjectList(h));
    h={};h.option=true;h.palette=true;assert(inProjectList(h));h={};h.entry=true;h.search=true;h.palette=true;assert(inProjectList(h));
    assert(gesture(Key::Home,719)==Gesture::Projects&&gesture(Key::Home,720)==Gesture::NewProjectChat);
    assert(gesture(Key::Netflix,124)==Gesture::Newer&&gesture(Key::YouTube,200)==Gesture::Older);
    RemoteKeys rk;
    rk.input(x,100,Key::Home,true);assert(rk.input(y,130,Key::Home,false)==Gesture::None);
    rk.input(x,200,Key::Home,true);rk.cancel(Key::Home);assert(rk.input(x,300,Key::Home,false)==Gesture::None);
    rk.input(x,450,Key::Back,true);assert(rk.input(x,550,Key::Back,false)==Gesture::Focus);
    rk.input(x,650,Key::Ok,true);assert(rk.input(x,1410,Key::Ok,false)==Gesture::Send);
    for(Key side:{Key::Left,Key::Right})for(bool homeFirst:{false,true})for(bool homeUpFirst:{false,true}){
        Key first=homeFirst?Key::Home:side,other=homeFirst?side:Key::Home;
        assert(rk.input(x,1800,first,true)==Gesture::None);
        assert(rk.input(x,1910,other,true)==Gesture::None);
        assert(rk.input(x,2070,homeUpFirst?Key::Home:side,false)==(side==Key::Left?Gesture::Older:Gesture::Newer));
        assert(rk.input(x,2600,homeUpFirst?side:Key::Home,false)==Gesture::None);
    }
    Ms now=3000;
    auto fromReports=[&](std::initializer_list<const char*> input){
        KeyMux mux;RemoteKeys state;std::vector<Gesture> out;
        for(auto d:input){
            auto evt=parseNotice(std::string("report 29 ")+d);now+=125;
            mux.report(evt,[&](Key k,bool down){auto g=state.input(x,now,k,down);if(g!=Gesture::None)out.push_back(g);},
                [&](Key k){state.cancel(k);});
        }
        return out;
    };
    using G=std::vector<Gesture>;
    assert(fromReports({"0a00000000000000","0000000000000000"})==G{Gesture::Projects});
    assert(fromReports({"0e00000000000000","0000000000000000"})==G{Gesture::Older});
    assert(fromReports({"0f","00"})==G{Gesture::Newer});
    assert(fromReports({"0a00","0a05000000000000","0a05","0a00","0000"})==G{Gesture::Older});
    assert(fromReports({"0a00","060a","0600","0000"})==G{Gesture::Newer});
    assert(fromReports({"050a","0000"})==G{Gesture::Older});
    assert((fromReports({"0a00","0a06","0a00","0a05","0a00","0000"})==G{Gesture::Newer,Gesture::Older}));
    assert(fromReports({"0700","070a","0700","0000"}).empty());
    assert(fromReports({"0a00","0a07","0a00","0000"}).empty());
    assert(fromReports({"0500","0000"})==G{Gesture::TabBack});
    NavKeys leader;
    auto step=[&](Ms ms,Key k,bool down){return leader.input(x,ms,k,down);};
    assert(step(100,Key::Home,true)==Gesture::None&&step(200,Key::Home,false)==Gesture::None);
    assert(leader.elapsed(x,999)==Gesture::None&&leader.elapsed(x,1000)==Gesture::Projects);
    assert(leader.elapsed(x,1050)==Gesture::None);
    assert(step(1200,Key::Home,true)==Gesture::None&&step(2100,Key::Home,false)==Gesture::None);
    assert(leader.elapsed(x,2901)==Gesture::NewProjectChat);
    for(Key k:{Key::Left,Key::Right}){
        leader.clear();
        step(3000,Key::Home,true);step(3080,Key::Home,false);
        assert(leader.waiting());
        assert(step(3550,k,true)==Gesture::None&&!leader.waiting());
        assert(step(3740,k,false)==(k==Key::Left?Gesture::Older:Gesture::Newer));
        step(3770,Key::Home,true);step(3888,Key::Home,false);
        assert(!leader.waiting()&&leader.elapsed(x,4800)==Gesture::None);
    }
    leader.clear();
    step(5000,Key::Home,true);step(5080,Key::Home,false);
    assert(step(5350,Key::Down,true)==Gesture::Projects);
    assert(step(5450,Key::Down,false)==Gesture::Next&&!leader.waiting());
    step(6000,Key::Home,true);step(6080,Key::Home,false);
    assert(leader.elapsed(y,7100)==Gesture::None&&!leader.waiting());
    step(7300,Key::Home,true);step(7540,Key::Home,false);
    leader.clear();assert(leader.elapsed(x,8500)==Gesture::None);
    assert(fromReports({"0a00","0500","0a00","0000"})==G{Gesture::Older});
    assert(fromReports({"0a00","0600","0000"})==G{Gesture::Newer});
    puts("Navigation: application scope, shortcuts, native edit controls, Home, dedicated keys, simultaneous reports, repeat, mixed release order, cancellation and popup guards passed.");
}
static void protocols(){
    using namespace rt;
    Voice v;
    auto ctl=[&](Bytes data){return v.control(data,1200);};
    assert(!ctl({11,1,0,2,3,0,160}).begin);
    assert(v.audio(Bytes{0,1,2},1).empty());
    auto e=ctl({4,3,2,0x42});
    assert(v.live&&e.begin&&!e.end&&e.command.empty());
    assert(!ctl({4,3,2,0x42}).begin&&ctl({8}).command.empty());
    assert(v.audio(Bytes{0x17},1210)==(PCM{1,12}));
    ctl({10,0,0,0,0xff,0xf0,0});
    assert(v.audio(Bytes{0x11},1215)==(PCM{-15,-14}));
    assert(v.audio(Bytes(160,0),1216).size()==320);
    e=ctl({0,2});
    assert(e.end&&e.command==(Bytes{13,0x42})&&!v.live);
    e=ctl({8});assert(e.begin&&e.command==(Bytes{12,0}));
    assert(!ctl({4,3,1,0x55}).begin);
    assert(v.audio(Bytes{0x01},1260).size()==4);
    assert(!v.expired(1320)&&v.expired(3800));
    assert(v.stop().command==(Bytes{13,0x55}));
    assert(!v.stop().end);
    ctl({4,3,2,0});e=ctl({4,3,2,1});
    assert(e.begin&&e.end&&e.command==(Bytes{13,0}));
    auto p=v.audio(Bytes(100,0x77),1222);assert(p.back()==32767);
    assert(v.audio(Bytes(100,0xff),1223).back()==-32768);
    assert(!v.expired(3100));
    {
        // Verify VoiceDiagnostics survives Voice::stop(), formatting & DiagRate throttling.
        Voice dv;
        assert(dv.audio(Bytes{},50).empty()&&dv.audio(Bytes(513,0),60).empty());
        assert(dv.diag.droppedAudioCount==0&&!dv.expired(9999)&&dv.diag.expireReason==0);
        auto bad=dv.control(Bytes{4,3,5,0x22},100);
        assert(!dv.live&&!bad.begin&&bad.command==(Bytes{0x0d,0x22}));
        assert(dv.diag.unsupportedCodecCount==1&&dv.diag.rejectedCodecSeen&&dv.diag.lastRejectedCodec==5&&dv.diag.controlCount==1);
        assert(formatVoiceDiag(dv.diag).find(L"拒绝codec 5 ×1")!=std::wstring::npos);
        assert(dv.control(Bytes{4,3,2,0x11},200).begin);
        assert(dv.audio(Bytes{},210).empty()&&dv.audio(Bytes(513,0),220).empty());
        assert(dv.diag.droppedAudioCount==2&&dv.diag.lastDroppedLen==513);
        assert(dv.audio(Bytes(160,0),230).size()==320);
        assert(dv.diag.lastAudioLen==160&&dv.diag.lastDroppedLen==513);
        assert(!dv.control(Bytes{0x0b,1,0,0},240).begin);
        assert(dv.diag.lastCodec==0&&dv.diag.lastRejectedCodec==5);
        assert(dv.expired(3000)&&dv.diag.expireReason==2);
        dv.stop();
        assert(!dv.expired(9999)&&dv.diag.expireReason==2);
        assert(!dv.live&&dv.diag.controlCount==3&&dv.diag.unsupportedCodecCount==1&&dv.diag.droppedAudioCount==2&&dv.diag.expireReason==2);
        Voice dv2;
        assert(dv2.control(Bytes{4,3,2,0x12},1000).begin);
        dv2.last=59400;
        assert(!dv2.expired(59499)&&dv2.diag.expireReason==0);
        assert(dv2.expired(59500)&&dv2.diag.expireReason==1);
        auto vText=formatVoiceDiag(dv.diag,true);
        assert(vText.find(L"拒绝codec 5 ×1")!=std::wstring::npos&&vText.find(L"丢包 ×2(len=513)")!=std::wstring::npos&&vText.find(L"2.4s")!=std::wstring::npos);
        assert(formatVoiceDiag(VoiceDiagnostics{},true).find(L"未收到语音启动指令")!=std::wstring::npos);
        DiagRate dr;
        assert(dr.shouldEmit(L"A",1000,false));
        assert(!dr.shouldEmit(L"A",1100,false));
        assert(!dr.shouldEmit(L"A",2000,true)); // same text is always deduplicated
        assert(!dr.shouldEmit(L"B",1200,false));
        assert(dr.shouldEmit(L"B",1800,false));
        assert(dr.shouldEmit(L"C",1850,true));
        assert(!testPassedCounts(5,0,126u)&&!testPassedCounts(0,100,126u)&&!testPassedCounts(5,100,62u)&&testPassedCounts(5,100,126u));
        assert(allowFinalDiag(true,7,7,Type::Diag));
        assert(!allowFinalDiag(false,7,7,Type::Diag));
        assert(!allowFinalDiag(true,7,6,Type::Diag));
        assert(!allowFinalDiag(true,7,7,Type::Down));
        assert(!allowFinalDiag(true,7,7,Type::Sound));
    }
    assert(gesture(Key::Ok,180)==Gesture::Choose&&gesture(Key::Ok,750)==Gesture::Send);
    assert(gesture(Key::Ok,6500)==Gesture::None&&gesture(Key::Ok,3)==Gesture::None);
    assert(gesture(Key::Home,600)==Gesture::Projects&&gesture(Key::Voice,900)==Gesture::None);
    CandidateBox b{720,630,78,970,1280,true,true,false,true,false,true,false};
    assert(score(b)>0);b.protectedField=true;assert(score(b)<0);
    b.protectedField=false;b.negative=true;assert(score(b)<0);
    b.negative=false;b.hint=false;b.multiline=false;assert(score(b)<0);
    assert(!allowed(nullptr));
    assert(!validKey(L"tp-invalidentry",Region::Standard)&&!validKey(L"sk-invalidentry",Region::China));
    assert(!validKey(L"sk-not\r\n a key",Region::Standard));
    auto json=winrt::Windows::Data::Json::JsonObject::Parse(winrt::to_hstring(audioBody(PCM(16000,7))));
    assert(json.GetNamedString(L"model")==L"mimo-v2.5-asr");
    auto data=json.GetNamedArray(L"messages").GetObjectAt(0).GetNamedArray(L"content").GetObjectAt(0).GetNamedObject(L"input_audio").GetNamedString(L"data");
    auto uri=std::wstring(data);
    assert(uri.starts_with(L"data:audio/wav;base64,"));
    DWORD sz=33000;std::vector<BYTE> wav(sz);
    assert(CryptStringToBinaryW(uri.c_str()+uri.find(L',')+1,0,CRYPT_STRING_BASE64,wav.data(),&sz,nullptr,nullptr));
    assert(sz==32044&&memcmp(wav.data(),"RIFF",4)==0&&wav[44]==7&&wav[45]==0);
    assert(decodeReply(R"({"choices":[{"message":{"content":"你好"}}]})").text==L"你好");
    assert(!decodeReply("{}").error.empty());
    puts("Protocol, decoder, gesture, focus safeguards and MiMo WAV/JSON tests passed; no network calls.");
}
static void roundTrip(const rt::PCM& words) {
    // Simulate the receiver's high-nibble-first 160-byte notifications.
    rt::Voice v;
    assert(v.control(rt::Bytes{4,3,2,0x39},100).begin);
    rt::PCM recon;
    rt::Bytes note;
    rt::Decoder enc;
    unsigned index=0;int nib=0;
    auto encode=[&](int wanted){
        int best=0,error=INT_MAX;
        for(int i=0;i<16;i++){
            auto test=enc;int err=abs(wanted-int(test.step(i)));
            if(err<error){best=i;error=err;}
        }
        enc.step(best);return best;
    };
    auto feed=[&]{
        auto dat=v.audio(note,100+index/16);
        recon.insert(recon.end(),dat.begin(),dat.end());note.clear();
    };
    for(auto s:words){
        int code=encode(s);
        if(index%2)note.push_back(uint8_t((nib<<4)|code));else nib=code;
        ++index;if(note.size()==160)feed();
    }
    if(!note.empty())feed();
    auto stop=v.control(rt::Bytes{0,2},100+index/16);
    assert(stop.end&&stop.command==rt::Bytes({13,0x39}));
    assert(recon.size()+1>=words.size());
    auto result=rt::transcribe(recon,false);
    printf("ADPCM stream to Mandarin ASR: %zu chars, no disk audio\n",result.text.size());
    assert(result.text.size()>=4);
}
static void storageAndComponents(){
    using namespace rt;
    namespace fs=std::filesystem;
    GUID gid{};wchar_t uid[48]{};
    assert(SUCCEEDED(CoCreateGuid(&gid))&&StringFromGUID2(gid,uid,48));
    auto dir=fs::temp_directory_path()/(std::wstring(L"RemoteTalk-fixture-")+uid);
    assert(fs::create_directory(dir));
    const std::wstring first=std::wstring(L"tp-")+uid;
    const std::wstring second=std::wstring(L"ttp-")+uid;
    const std::wstring third=std::wstring(L"sk-")+uid;
    auto bytesFrom=[](const fs::path& path){
        std::ifstream f(path,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f),{});
    };
    KeyStore writer(dir.wstring()); // Tests have no constructor for the live store.
    assert(!writer.exists(Region::China));
    assert(!writer.save(Region::Standard,first)&&!writer.save(Region::China,third));
    assert(writer.save(Region::China,first));
    auto blob=bytesFrom(dir/L"mimo-cn.dpapi");
    std::string ascii;
    for(auto c:first)ascii.push_back(static_cast<char>(c));
    assert(!blob.empty()&&blob.find(ascii)==std::string::npos);
    assert(blob.find(std::string(reinterpret_cast<const char*>(first.data()),first.size()*sizeof(wchar_t)))==std::string::npos);
    KeyStore reader(dir.wstring());
    std::wstring loaded;
    assert(reader.load(Region::China,loaded)&&loaded==first);
    // Isolated INI + isolated synthetic DPAPI store, including invalid ciphertext.
    setNavigationConfigDirForTest(dir.c_str());
    State restored;
    Secret saved;
    restoreVoice(reader,restored,saved);
    assert(restored.mode==Mode::MiMo&&restored.keyReady&&saved.remembered&&saved.key==first);
    assert(writeVoiceMode(L"Offline"));
    restoreVoice(reader,restored,saved);
    assert(restored.mode==Mode::Offline&&restored.keyReady&&saved.key==first);
    assert(writeVoiceMode(L"MiMo"));
    {std::ofstream bad(dir/L"mimo-cn.dpapi",std::ios::binary|std::ios::trunc);bad<<"broken";}
    restoreVoice(reader,restored,saved);
    assert(restored.mode==Mode::Offline&&!restored.keyReady&&saved.key.empty()&&!restored.micNote.empty());
    assert(writer.save(Region::China,first));
    setNavigationConfigDirForTest(nullptr);
    fs::remove(dir/L"shortcuts.ini");
    Secret cached;
    cached.key=loaded;cached.remembered=true;
    cached.leaveCloud();
    assert(cached.key==first&&cached.remembered);
    cached.clear();
    assert(!cached.remembered&&cached.key.empty());
    cached.key=first;
    cached.leaveCloud();
    assert(cached.key.empty());
    assert(!reader.load(Region::Europe,loaded)&&loaded.empty());
    fs::copy_file(dir/L"mimo-cn.dpapi",dir/L"mimo-ams.dpapi");
    assert(!reader.load(Region::Europe,loaded)&&loaded.empty());
    assert(writer.save(Region::China,second)&&reader.load(Region::China,loaded)&&loaded==second);
    assert(writer.save(Region::Standard,third)&&reader.load(Region::Standard,loaded)&&loaded==third);
    assert(reader.forget(Region::China)&&!writer.exists(Region::China));
    assert(reader.load(Region::Standard,loaded)&&loaded==third);
    assert(reader.forget(Region::Standard)&&reader.forget(Region::Europe));
    assert(fs::is_empty(dir)&&fs::remove(dir));
    CableStatus s{};
    assert(audioState(s)==AudioState::Missing);
    s.input=true;assert(audioState(s)==AudioState::Partial);
    s.output=true;s.initialization=E_FAIL;assert(audioState(s)==AudioState::Unavailable);
    s.initialization=S_OK;assert(audioState(s)==AudioState::Ready);
    puts("Passed: isolated DPAPI fixtures, saved-key reload, overwrite, endpoint separation, deletion, cable states.");
}
static void localMicCases(){
    using namespace rt;
    assert(eligibleMic(L"麦克风 (Realtek(R) Audio)",true));
    assert(eligibleMic(L"Microphone (USB Audio)",true));
    assert(!eligibleMic(L"CABLE Output (VB-Audio Virtual Cable)",true));
    assert(!eligibleMic(L"Stereo MIX",true)&&!eligibleMic(L"虚拟麦克风",true));
    assert(!eligibleMic(L"Line input",false)&&!eligibleMic(L"",true));
    assert(micMode(Mode::MiMo)&&micMode(Mode::Offline)&&micMode(Mode::English));
    assert(!micMode(Mode::Codex)&&!micMode(Mode::CableOnly));
    assert(isolateLocal(true,Type::Sound)&&isolateLocal(true,Type::Start)&&isolateLocal(true,Type::End));
    assert(!isolateLocal(false,Type::Sound)&&!isolateLocal(true,Type::Lost));
    assert(!endOnBleLoss(true,true)&&endOnBleLoss(true,false)&&!endOnBleLoss(false,false));
    assert(micModifiers({'V',kCtrl|kAlt})==(MOD_CONTROL|MOD_ALT|MOD_NOREPEAT));
    assert(restoreMode(L"",false,false)==Mode::Codex);
    assert(restoreMode(L"MiMo",false,false)==Mode::Offline);
    assert(restoreMode(L"invalid",true,false)==Mode::Offline);
    for(auto m:{Mode::Codex,Mode::MiMo,Mode::Offline,Mode::English,Mode::CableOnly})
        assert(restoreMode(modeToken(m),true,false)==m);
    assert(!usableMicKey(newProjectChatShortcut(Host::AgentGroup)));
    uint64_t generation=9;
    Envelope stale{{Type::Info},nullptr,0,false,true,generation};
    std::deque<Envelope> pending{stale,{{Type::Lost},nullptr,0},stale};
    discardMicToggles(pending,generation);
    assert(stale.micEpoch!=generation&&pending.size()==1&&pending.front().signal.type==Type::Lost);
    puts("K1 mode restore, new-group conflict and stale toggle guards OK");
    assert(usableMicKey(defaultMicKey)&&usableMicKey({VK_F24,0}));
    assert(!usableMicKey({VK_F8,kCtrl|kAlt})&&!usableMicKey({'V',0}));
    assert(!usableMicKey({'G',7})&&!usableMicKey({'N',kCtrl|kAlt}));
    assert(shortcutText({VK_F13,0})==L"F13");
    puts("K1 mic selection, routing isolation and hotkey guards OK");
}
int main(){
    localMicCases();
    SetConsoleOutputCP(CP_UTF8);
    winrt::init_apartment();
    storageAndComponents();
    keyCases();
    navigation();
    protocols();
    bool ok=true;
    for(bool en:{false,true}){
        auto pcm=rt::synth(en?L"Hello world. This is a test.":L"你好世界，今天的天气很好。",en);
        auto r=rt::transcribe(pcm,en);
        printf("SAPI %s: token=%d samples=%zu text_size=%zu\n",en?"en":"zh",(int)rt::available(en),pcm.size(),r.text.size());
        char msg[2048]{};
        WideCharToMultiByte(CP_UTF8,0,(r.text+r.error).c_str(),-1,msg,sizeof(msg),nullptr,nullptr);
        printf("Synthetic test: %s\n",msg);
        ok &= !r.text.empty();
        if(!en&&!pcm.empty())roundTrip(pcm);
    }
    {
        rt::Cable cable;auto c=cable.open();
        printf("CABLE Input %d CABLE Output %d defaultCapture=%d init=0x%08x\n",c.input,c.output,c.systemDefault,unsigned(c.initialization));
    }
    winrt::uninit_apartment();
    return ok?0:1;
}
