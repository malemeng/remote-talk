#pragma once
#include "engine.h"
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <bit>
namespace rt {
constexpr int width=464,height=608;
inline const wchar_t* modeLabel(Mode m){
    switch(m){
    case Mode::Codex:return L"Codex 听写";
    case Mode::Offline:return L"本地听写 · 中文";
    case Mode::English:return L"本地听写 · 英文";
    case Mode::MiMo:return L"小米 MiMo · 云端";
    default:return L"只发送到虚拟声卡";
    }
}
namespace view {
using namespace Gdiplus;
constexpr UINT navy=0x142738,slate=0x526778,muted=0x617686,brand=0x117365,green=0x69e5c7,
    surface=0xf2f5f7,white=0xffffff,rule=0xe0e7ec;
Color color(UINT rgb){return Color(static_cast<ARGB>(rgb|0xff000000));}
struct Draw{
    Graphics& g;
    FontFamily family{L"Microsoft YaHei UI"};
    explicit Draw(Graphics& src):g(src){
        g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetPixelOffsetMode(PixelOffsetModeHalf);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    }
    void box(float x,float y,float w,float h,float r,UINT bg){
        GraphicsPath p;SolidBrush ink(color(bg));float d=2*r;
        if(!r){g.FillRectangle(&ink,x,y,w,h);return;}
        p.AddArc(x,y,d,d,180,90);p.AddArc(x+w-d,y,d,d,270,90);p.AddArc(x+w-d,y+h-d,d,d,0,90);p.AddArc(x,y+h-d,d,d,90,90);
        p.CloseFigure();g.FillPath(&ink,&p);
    }
    void dot(float x,float y,float r,UINT bg){
        SolidBrush b(color(bg));g.FillEllipse(&b,x-r,y-r,2*r,2*r);
    }
    void line(float x,float y,float x2,float y2,float thick,UINT c){
        Pen pen(color(c),thick);pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);g.DrawLine(&pen,x,y,x2,y2);
    }
    void text(const std::wstring& s,float x,float y,float w,float h,float em,UINT c,bool bold=false,bool center=false,bool wrap=false){
        Font f(&family,em,bold?FontStyleBold:FontStyleRegular,UnitPixel);SolidBrush b(color(c));
        StringFormat fmt;fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);fmt.SetLineAlignment(StringAlignmentCenter);
        if(!wrap)fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(),-1,&f,RectF(x,y,w,h),&fmt,&b);
    }
    void switcher(int yy,bool on){
        float y=static_cast<float>(yy);box(375,y,43,24,12,on?brand:0xc7d1d8);dot(on?406.f:387.f,y+12,9,white);
    }
    void mark(float x,float y,float k,UINT bg){
        box(x,y,40*k,40*k,12*k,bg);
        for(int i=0;i<5;++i){
            int values[]={5,15,23,12,7};float mid=x+(10+5*i)*k;
            line(mid,y+20*k-values[i]*k/2,mid,y+20*k+values[i]*k/2,2.8f*k,white);
        }
    }
};
void render(Graphics& g,const State& s,int panel,int hover,bool pinOk){
    Draw d(g);g.Clear(color(surface));
    d.mark(22,20,1,brand);
    d.text(L"Remote Talk",72,15,230,29,19,navy,true);
    d.text(L"Chromecast Remote  ·  0.3.1",73,43,245,20,12,slate);
    bool good=s.ready&&!s.other&&!s.paused;
    auto chip=s.testing?L"检测中":s.paused?L"已暂停":s.other?L"待机":good?L"已连接":L"等待连接";
    d.box(344,24,98,30,15,good?0xd5f2e9:0xe4eaf0);
    d.dot(361,39,4,good?0x13826c:0x788d9d);
    d.text(chip,372,24,69,30,13,good?brand:slate,true);
    d.box(22,80,420,150,19,navy);
    auto active=s.phase!=Phase::Idle;
    auto primary=s.paused?L"已暂停遥控":s.other?L"等待 10RemoteHub 退出":!s.ready?L"正在连接遥控器":
        s.phase==Phase::Starting?L"正在定位输入框":s.phase==Phase::Recognizing?L"正在转写":
        s.phase==Phase::Finishing?L"正在结束听写":s.phase==Phase::Listening?L"正在收音":L"按住麦克风键说话";
    std::wstring title=primary;
    if(s.localMic)title=s.phase==Phase::Listening?L"本机麦录音中 · 再按一次停止":
        s.phase==Phase::Recognizing?L"本机麦 · 转写中":L"正在打开本机麦";
    if(s.testing){
        if(!s.ready)title=L"等待遥控器连接";
        else if((s.seen&126)==126&&!s.spoke)title=s.frames?L"请松开语音键":L"按住麦克风键说“测试”";
        else{
            title=L"输入已确认";
            for(int i=1;i<=6;i++)if(!(s.seen&(1u<<i))){title=L"短按一次「"+std::wstring(keyLabel(Key(i)))+L"」";break;}
        }
    }else if(s.tested&&s.paused)title=!s.abortReason.empty()?L"检测已中断 · 已暂停":testPassed(s)?L"收音和按键检测完成":L"检测结束 · 已暂停";
    d.text(title,34,90,396,39,20,white,true,true);
    for(int i=0;i<45;++i){
        float x=56+8.f*i;
        float f=(s.testing||s.phase==Phase::Listening)?float(s.level):0.f;
        float noise=std::abs(std::sin(i*0.46f+f*.11f)*std::sin(i*1.81f+1.0f));
        float half=std::min(24.f,1.3f+(4.f+f*0.35f)*noise);
        d.line(x,154-half,x,154+half,3.7f,i%5==0||good?green:0x5b838a);
    }
    std::wstring note=s.paused?L"首次使用可点「安全检测」，或点「恢复」启用":s.other?L"请在系统托盘右键 10RemoteHub，选择退出":!s.ready?s.link:s.note;
    if(good&&s.phase==Phase::Idle&&note==L"按住麦克风键说话")note=s.link;
    if(s.localMic)note=s.note;
    else if(!s.micNote.empty()&&!active&&!s.paused&&!s.other)note=s.micNote;
    if(active&&s.phase==Phase::Listening)note+=L"   "+std::to_wstring((GetTickCount64()-s.at)/1000)+L" s";
    if(s.testing||(s.tested&&s.paused)){
        if(!s.testing&&!s.abortReason.empty()){
            note=s.abortReason;
        }else{
            note=L"音频 "+std::to_wstring(s.frames)+L" 帧     峰值 "+std::to_wstring(s.peak)+L"     按键 "+std::to_wstring(std::popcount(s.seen&126u))+L" / 6";
            if(s.testing)note+=L"     "+std::to_wstring(std::max(0,86-int((GetTickCount64()-s.testStart)/1000)))+L" s";
            else if(!s.testDiagnostic.empty())note+=L"\n"+s.testDiagnostic;
        }
    }
    d.text(note,32,180,400,43,13,0xc1d8e2,false,true,true);
    d.box(22,246,420,41,12,0xe2e9ed);
    d.box(25.f+103.5f*panel,249,103.5f,35,9,white);
    const wchar_t* tabs[]={L"语音输入",L"遥控按键",L"项目与对话",L"组件"};
    for(int i=0;i<4;i++)d.text(tabs[i],25+103.5f*i,247,103.5f,38,14,i==panel?brand:slate,i==panel,true);
    d.box(22,302,420,222,16,white);
    auto separator=[&](float y){d.line(42,y,421,y,1,rule);};
    if(s.testing){
        d.text(L"安全检测",41,314,210,32,16,navy,true);
        d.text(s.link,41,349,380,24,13,brand);
        for(int i=1;i<=6;i++){
            float x=41+(i-1)*63.f;
            bool ok=(s.seen&(1u<<i))!=0;
            bool held=(s.downMask&(1u<<i))!=0;
            d.box(x,392,54,42,10,held?0x93e3d3:ok?0xd4f3e8:surface);
            d.text(keyLabel(Key(i)),x,392,54,42,14,ok?brand:slate,true,true);
        }
        for(int i=7;i<10;++i){
            float x=41+(i-7)*126.f;
            bool ok=(s.seen&(1u<<i))!=0;
            bool held=(s.downMask&(1u<<i))!=0;
            d.box(x,443,117,35,8,held?0x93e3d3:ok?0xd4f3e8:surface);
            d.text(keyLabel(Key(i)),x,443,117,35,13,ok?brand:slate,true,true);
        }
        d.text(s.testDiagnostic.empty()?L"下排三键可选 · 不发快捷键，不存录音，不上传":s.testDiagnostic,40,485,380,26,12,s.testDiagnostic.empty()?slate:0xb54c31,false,true);
    }else if(panel==0){
        d.text(L"识别方式",40,314,130,26,14,navy,true);
        d.box(198,313,226,32,8,hover==3?0xd2f2e9:0xecf5f3);
        d.text(modeLabel(s.mode),208,313,185,32,13,brand,true);
        d.line(399,327,404,332,1.8f,brand);d.line(404,332,409,327,1.8f,brand);
        auto detail=s.mode==Mode::Codex?L"Ctrl + M  ·  松开停止，长按 OK 才发送":
            s.mode==Mode::CableOnly?L"只传送声音，语音软件由你手动开启":
            s.mode==Mode::MiMo?L"按住收音，松开后上传至所选 MiMo 服务":L"由 Windows 在本机转成文字，不上传录音";
        std::wstring detailText=detail;
        if(micMode(s.mode)&&!s.micBinding.empty())
            detailText=s.micBinding+(s.mode==Mode::MiMo?L" · 点按开关，结束上传 MiMo":L" · 点按开关，本机转写");
        d.text(detailText,40,347,380,24,12,slate);
        separator(379);
        d.text(L"自动定位输入框",40,386,260,28,14,navy,true);
        d.switcher(394,s.autofocus);
        d.text(pinOk?L"识别不到时，点入输入框按 Ctrl + Alt + F8":L"记忆快捷键被占用，仍可自动识别",40,414,376,25,12,slate);
        separator(448);
        bool cable=s.mode==Mode::Codex||s.mode==Mode::CableOnly;
        if(cable){
            bool missing=s.cable.initialization!=S_OK;
            d.text(missing?L"虚拟声卡不可用":L"VB-CABLE 已就绪",40,455,378,28,14,missing?0xb54c31:brand,true);
            d.text(missing?L"查看「组件」或选择本地听写":s.cable.systemDefault?L"Windows 默认录音设备已是 CABLE Output":L"请在听写应用中将麦克风选为 CABLE Output",40,482,381,27,12,slate);
        }else{
            d.text(s.result.empty()?L"转写预览":s.result,40,455,300,60,13,s.result.empty()?muted:navy,false,false,true);
            d.box(349,468,74,33,8,0xecf5f3);d.text(L"复制",349,468,74,33,13,brand,true,true);
        }
    }else if(panel==3){
        auto state=audioState(s.cable);
        bool ok=state==AudioState::Ready;
        const wchar_t* label=ok?L"已就绪":state==AudioState::Missing?L"未检测到":state==AudioState::Partial?L"端点不全":L"暂不可用";
        d.text(L"VB-CABLE 虚拟声卡",40,310,178,36,15,navy,true);
        d.text(label,212,310,92,36,13,ok?brand:0xb34c31,true);
        d.box(315,313,109,31,9,hover==14?0xd2f2e9:0xecf5f3);
        d.text(L"重新检测",315,313,109,31,13,brand,true,true);
        d.text(L"VB-Audio 捐赠软件 · 欢迎支持作者",40,349,274,30,13,slate);
        d.text(s.components.cablePackage?L"原包已附":L"未附原包",322,349,100,30,12,muted,false,true);
        separator(385);
        d.text(L"10RemoteHub 补键服务",40,390,255,33,14,navy,true);
        d.text(s.components.keytapRunning?L"运行中":s.components.keytapPresent?L"未启动":L"未安装",318,390,104,33,13,s.components.keytapRunning?brand:0xb34c31,true,true);
        d.text(s.components.hubPackage?L"附官方安装包 · 安装前请阅读组件说明":L"完整包附带官方安装程序，需使用者自行授权",40,422,388,31,12,slate);
        d.box(40,465,384,40,11,hover==15?0x0b6056:brand);
        d.text(L"打开组件目录",40,465,384,40,13,white,true,true);
    }else if(panel==2){
        d.text(s.micBinding.empty()?L"项目与语音快捷键":s.micBinding,40,312,260,31,13,navy,true);
        d.box(309,312,114,31,9,hover==12?0xd2f2e9:0xecf5f3);
        d.text(L"修改组合键",309,312,114,31,13,brand,true,true);
        separator(354);
        d.text(L"短按主页",40,363,88,27,14,brand,true);
        d.text(L"打开项目列表",150,363,250,27,14,navy,true);
        d.text(L"上下选择，OK 确认，返回取消",150,389,271,22,12,slate);
        d.text(L"Codex 长按主页可新开对话再选项目",150,412,278,23,12,slate);
        separator(443);
        d.text(L"上一对话",40,450,100,29,13,navy,true);
        d.text(L"下一对话",40,482,100,29,13,navy,true);
        d.text(L"YouTube",150,450,100,29,13,brand,true);
        d.text(L"Netflix",150,482,100,29,13,brand,true);
        d.text(L"或  主页 → 左",286,450,140,29,13,slate);
        d.text(L"或  主页 → 右",286,482,140,29,13,slate);
    }else{
        d.text(L"编程窗口按键映射",40,310,292,32,14,navy,true);d.switcher(315,s.nav);
        separator(351);
        d.text(L"按键",40,354,88,26,12,muted);d.text(L"短按",148,354,130,26,12,muted);d.text(L"长按 0.72 秒",285,354,140,26,12,muted);
        const wchar_t* rows[][3]={{L"OK",L"选择选项",L"发送当前草稿"},{L"上 / 下",L"切换选项",L"上下翻页"},{L"左 / 右",L"移动焦点",L"撤销 / 重做"},{L"返回",L"回到输入框",L"Esc 取消"}};
        for(int i=0;i<4;++i){
            float y=382+33.f*i;
            d.text(rows[i][0],40,y,95,30,13,brand,true);d.text(rows[i][1],148,y,122,30,13,navy);d.text(rows[i][2],285,y,142,30,13,navy);
        }
    }
    const wchar_t* footer=panel==3?L"www.vb-cable.com  ·  不自动安装或更改默认设备":!s.nav?L"按键映射已关闭 · 可在「遥控按键」中开启":
        panel==2?L"松开主页后，0.8 秒内按左或右可切换对话":L"Codex  ·  Antigravity  ·  Qoder  ·  DeepSeek Harness";
    d.text(footer,22,535,422,24,12,muted,false,true);
    d.text(L"退出",23,565,74,31,13,hover==7?0xb54c31:slate,false,true);
    d.box(106,564,108,33,9,hover==10?0xd5eeea:0xe1eeeb);
    d.text(s.testing?L"结束检测":L"安全检测",106,564,108,33,13,brand,true,true);
    d.box(222,564,90,33,9,hover==8?0xdce6eb:0xe6ecef);
    d.text(s.testing?L"检测中":s.paused?L"恢复":L"暂停",222,564,90,33,13,slate,true,true);
    d.box(322,564,120,33,9,hover==9?0x0b6056:brand);
    d.text(L"收起到托盘",322,564,120,33,13,white,true,true);
}
}
}