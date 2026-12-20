#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <cstdio>
#include <algorithm>
#include "keys.h"
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")
namespace rt {
// Use only the installed, running 10RemoteHub service. Never start a trace or change settings.
class KeyTap {
    SOCKET sock=INVALID_SOCKET;
    WSAEVENT notify=WSA_INVALID_EVENT;
    bool winsock=false;
    unsigned audio=0,control=0;
    std::string pending;
    std::wstring error_;
    KeyDiagnostics diag_{};
    static DWORD service(){
        SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
        if(!manager)return 0;
        auto key=OpenServiceW(manager,L"10RemoteHubKeyTap",SERVICE_QUERY_STATUS);
        CloseServiceHandle(manager);if(!key)return 0;
        SERVICE_STATUS_PROCESS s{};DWORD needed=0;
        bool ok=QueryServiceStatusEx(key,SC_STATUS_PROCESS_INFO,reinterpret_cast<BYTE*>(&s),sizeof(s),&needed)!=0;
        CloseServiceHandle(key);
        return ok&&s.dwCurrentState==SERVICE_RUNNING?s.dwProcessId:0;
    }
    static unsigned port(){
        PWSTR dir=nullptr;
        if(FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData,KF_FLAG_DEFAULT,nullptr,&dir)))return 0;
        auto path=std::wstring(dir)+L"\\10RemoteHub\\keytap.port";
        CoTaskMemFree(dir);
        HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(f==INVALID_HANDLE_VALUE)return 0;
        char buf[16]{};DWORD n=0;
        bool ok=ReadFile(f,buf,15,&n,nullptr)!=0;
        CloseHandle(f);if(!ok||n==0||n>8)return 0;
        unsigned value=0;
        auto c=std::from_chars(buf,buf+n,value,10);
        if(c.ec!=std::errc{}||std::any_of(c.ptr,static_cast<const char*>(buf+n),[](char b){return b!='\r'&&b!='\n';}))return 0;
        return value>=1024&&value<=65535?value:0;
    }
    static bool trusted(unsigned p,DWORD pid,unsigned peerPort=0){
        DWORD length=0;
        auto type=peerPort?TCP_TABLE_OWNER_PID_CONNECTIONS:TCP_TABLE_OWNER_PID_LISTENER;
        if(GetExtendedTcpTable(nullptr,&length,FALSE,AF_INET,type,0)!=ERROR_INSUFFICIENT_BUFFER||length>16*1024*1024)return false;
        std::vector<BYTE> buf(length+2048);length=DWORD(buf.size());
        if(GetExtendedTcpTable(buf.data(),&length,FALSE,AF_INET,type,0)!=NO_ERROR)return false;
        auto* t=reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(buf.data());
        for(DWORD i=0;i<t->dwNumEntries;i++){
            const auto& row=t->table[i];
            if(row.dwOwningPid!=pid||row.dwLocalAddr!=htonl(INADDR_LOOPBACK)||ntohs(u_short(row.dwLocalPort))!=p)continue;
            if(!peerPort|| (row.dwState==MIB_TCP_STATE_ESTAB&&row.dwRemoteAddr==htonl(INADDR_LOOPBACK)&&ntohs(u_short(row.dwRemotePort))==peerPort))return true;
        }
        return false;
    }
public:
    KeyTap()=default;
    KeyTap(const KeyTap&)=delete;
    ~KeyTap(){close();if(winsock)WSACleanup();}
    void close(){
        if(sock!=INVALID_SOCKET){closesocket(sock);sock=INVALID_SOCKET;}
        if(notify!=WSA_INVALID_EVENT){WSACloseEvent(notify);notify=WSA_INVALID_EVENT;}
        pending.clear();
    }
    bool live()const{return sock!=INVALID_SOCKET&&notify!=WSA_INVALID_EVENT;}
    const std::wstring& lastError()const{return error_;}
    const KeyDiagnostics& diagnostics()const{return diag_;}
    HANDLE event()const{return notify;}
    bool attach(unsigned txDecl,unsigned audioDecl,unsigned controlDecl){
        close();
        error_.clear();
        diag_={};
        auto failMsg=[&](const wchar_t* msg){error_=msg;close();return false;};
        // The 26.2 key channel is valid only for this verified service layout.
        if(txDecl!=0x39||audioDecl!=0x3b||controlDecl!=0x3e)return failMsg(L"补键服务句柄布局不匹配");
        auto pid=service();
        if(!pid)return failMsg(L"补键服务未运行");
        auto p=static_cast<DWORD>(port());
        if(!p)return failMsg(L"补键端口文件缺失或无效");
        WSADATA data{};
        if(!winsock){if(WSAStartup(MAKEWORD(2,2),&data)!=0)return failMsg(L"补键网络初始化失败");winsock=true;}
        if(!trusted(p,pid))return failMsg(L"补键端口 PID 校验失败");
        sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(sock==INVALID_SOCKET)return failMsg(L"补键套接字创建失败");
        sockaddr_in address{};address.sin_family=AF_INET;address.sin_port=htons(u_short(p));address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        if(connect(sock,reinterpret_cast<sockaddr*>(&address),sizeof(address))!=0)return failMsg(L"补键服务连接失败");
        sockaddr_in me{};int len=sizeof(me);
        if(getsockname(sock,reinterpret_cast<sockaddr*>(&me),&len)!=0||!trusted(p,pid,ntohs(me.sin_port)))return failMsg(L"补键连接 PID 校验失败");
        // WinRT exposes declaration handles; the ATT value follows the declaration.
        audio=audioDecl+1;control=controlDecl+1;
        char request[96]{};
        int size=sprintf_s(request,"target %x 0a0100000303 %x,%x\n",txDecl+1,audio,control);
        if(size<=0||send(sock,request,size,0)!=size)return failMsg(L"补键绑定请求发送失败");
        notify=WSACreateEvent();
        if(!notify||WSAEventSelect(sock,notify,FD_READ|FD_CLOSE)!=0)return failMsg(L"补键事件监听失败");
        return true;
    }
    template<class Handler> void drain(Handler emit){
        if(!live())return;
        WSANETWORKEVENTS events{};
        if(WSAEnumNetworkEvents(sock,notify,&events)!=0){close();return;}
        char bytes[512]{};
        for(int j=0;j<8;j++){
            int n=recv(sock,bytes,sizeof(bytes),0);
            if(n<0&&WSAGetLastError()==WSAEWOULDBLOCK)break;
            if(n<=0){close();return;}
            for(int i=0;i<n;++i){
                if(bytes[i]=='\n'){
                    Reading val=parseNotice(pending,&diag_);pending.clear();
                    if(val.kind!=Notice::None&&val.channel!=audio&&val.channel!=control)emit(val);
                }else if(bytes[i]!='\r'){
                    if(pending.size()>=96){close();return;}
                    pending+=bytes[i];
                }
            }
        }
        if(events.lNetworkEvents&FD_CLOSE)close();
    }
};
}