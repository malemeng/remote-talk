#include "keytap.h"
#include "link.h"
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
#include <hidpi.h>
}
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Storage.Streams.h>
#include <chrono>
#include <deque>
#include <mutex>
#include <memory>
#include <set>
#include <cwctype>
#include <stdexcept>
namespace rt {
using namespace std::chrono_literals;
using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
using namespace winrt::Windows::Storage::Streams;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Devices::Enumeration;
namespace {
struct Problem{std::wstring note;};
constexpr winrt::guid uuid(unsigned short id){
    return {0xab5e0000u+id,0x5a21,0x4f05,{0xbc,0x7d,0xaf,1,0xf6,0x17,0xb6,0x64}};
}
struct Candidate {std::wstring path;uint64_t address;bool hasHid=true;};
std::vector<Candidate> targets(){
    constexpr std::wstring_view hidPrefix=L"HID\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&";
    constexpr std::wstring_view blePrefix=L"BTHLEDEVICE\\{00001812-0000-1000-8000-00805F9B34FB}_DEV_VID&0118D1_PID&9450_REV&";
    std::vector<Candidate> out;
    std::set<uint64_t> seen;
    GUID hid{};HidD_GetHidGuid(&hid);
    HDEVINFO devices=SetupDiGetClassDevsW(&hid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(devices!=INVALID_HANDLE_VALUE){
        struct Guard {HDEVINFO d;~Guard(){SetupDiDestroyDeviceInfoList(d);}} guard{devices};
        SP_DEVICE_INTERFACE_DATA item{};item.cbSize=sizeof(item);
        for(DWORD i=0;SetupDiEnumDeviceInterfaces(devices,nullptr,&hid,i,&item);++i){
            DWORD needed=0;
            SetupDiGetDeviceInterfaceDetailW(devices,&item,nullptr,0,&needed,nullptr);
            if(needed<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)||needed>65536)continue;
            std::vector<BYTE> buf(needed);auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
            detail->cbSize=sizeof(*detail);
            SP_DEVINFO_DATA node{};node.cbSize=sizeof(node);
            if(!SetupDiGetDeviceInterfaceDetailW(devices,&item,detail,needed,nullptr,&node))continue;
            wchar_t name[512]{};
            if(!SetupDiGetDeviceInstanceIdW(devices,&node,name,static_cast<DWORD>(std::size(name)),nullptr))continue;
            auto addr=parseRemoteMac(name,hidPrefix);
            if(addr&&seen.insert(addr).second)out.push_back({detail->DevicePath,addr,true});
        }
    }
    // Fallback: if the HOGP HID child disappeared while the paired BTHLEDEVICE node is still present,
    // keep the 18D1:9450 MAC so connect() can still attempt GATT voice + KeyTap and report exact state.
    if(out.empty()){
        HDEVINFO ble=SetupDiGetClassDevsW(nullptr,L"BTHLEDEVICE",nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT);
        if(ble!=INVALID_HANDLE_VALUE){
            struct Guard {HDEVINFO d;~Guard(){SetupDiDestroyDeviceInfoList(d);}} guard{ble};
            SP_DEVINFO_DATA node{};node.cbSize=sizeof(node);
            for(DWORD i=0;SetupDiEnumDeviceInfo(ble,i,&node);++i){
                wchar_t name[512]{};
                if(!SetupDiGetDeviceInstanceIdW(ble,&node,name,static_cast<DWORD>(std::size(name)),nullptr))continue;
                auto addr=parseRemoteMac(name,blePrefix);
                if(addr&&seen.insert(addr).second)out.push_back({{},addr,false});
            }
        }
    }
    return out;
}
struct Hid {
    winrt::handle file,complete{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    PHIDP_PREPARSED_DATA pp=nullptr;OVERLAPPED ol{};Bytes bytes;
    bool pending=false;
    std::set<USAGE> held;
    Hid()=default; Hid(const Hid&)=delete;
    ~Hid(){
        if(pending){CancelIoEx(file.get(),&ol);DWORD dummy;GetOverlappedResult(file.get(),&ol,&dummy,TRUE);}
        if(pp)HidD_FreePreparsedData(pp);
    }
    bool open(const Candidate& c){
        HANDLE h=CreateFileW(c.path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        file.attach(h);
        HIDP_CAPS caps{};
        if(!complete || !HidD_GetPreparsedData(h,&pp) || HidP_GetCaps(pp,&caps)!=HIDP_STATUS_SUCCESS ||
            caps.UsagePage!=12 || caps.Usage!=1 || !caps.InputReportByteLength || caps.InputReportByteLength>512)return false;
        bytes.resize(caps.InputReportByteLength);
        return true;
    }
    bool begin(){
        ResetEvent(complete.get());ol={};ol.hEvent=complete.get();
        DWORD n=0;
        if(!ReadFile(file.get(),bytes.data(),static_cast<DWORD>(bytes.size()),&n,&ol)){
            if(GetLastError()!=ERROR_IO_PENDING)return false;
        }
        return pending=true;
    }
    bool poll(const Callback& fn){
        DWORD n=0; pending=false;
        if(!GetOverlappedResult(file.get(),&ol,&n,FALSE)||!n)return false;
        std::set<USAGE> next;
        USAGE usages[64]{}; ULONG count=64;
        auto st=HidP_GetUsages(HidP_Input,0x0c,0,usages,&count,pp,reinterpret_cast<PCHAR>(bytes.data()),n);
        if(st==HIDP_STATUS_SUCCESS){
            for(ULONG j=0;j<count;++j)if(usages[j])next.insert(usages[j]);
        } else if(n==2||n==3){
            USAGE u=static_cast<USAGE>(bytes[n-2]|(bytes[n-1]<<8));if(u)next.insert(u);
        } else return begin();
        for(auto u:held)if(!next.contains(u))fn({Type::Up,consumer(u)});
        for(auto u:next)if(!held.contains(u))fn({Type::Down,consumer(u)});
        held.swap(next);return begin();
    }
};
template<class Op,class Rep,class Period>auto wait(const Op& op,std::chrono::duration<Rep,Period> timeout,const wchar_t* stage){
    if(op.wait_for(timeout)==AsyncStatus::Started){op.Cancel();throw Problem{stage};}
    return op.GetResults();
}
struct Note{bool audio;Bytes data;};
struct Inbox {
    std::mutex mu;std::deque<Note> q;
    winrt::handle ready{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::atomic<bool> overflow=false;
    void push(bool audio,const GattValueChangedEventArgs& e) noexcept {
        try{
            auto buf=e.CharacteristicValue();if(!buf || !buf.Length()||buf.Length()>512)return;
            Bytes d(buf.Length());DataReader::FromBuffer(buf).ReadBytes(d);
            std::scoped_lock lock(mu);
            if(q.size()>=256)overflow=true;
            else q.push_back({audio,std::move(d)});
            SetEvent(ready.get());
        }catch(...){overflow=true;}
    }
    std::deque<Note> drain(){
        std::scoped_lock lock(mu);ResetEvent(ready.get());
        std::deque<Note> r;r.swap(q);return r;
    }
};
struct Subscription {
    BluetoothLEDevice dev{nullptr};
    GattCharacteristic ch{nullptr};
    winrt::event_token event{};
    bool subscribed=false;
    void listen(BluetoothLEDevice d,GattCharacteristic c,const std::shared_ptr<Inbox>& q,bool audio){
        dev=d;ch=c;
        event=ch.ValueChanged([q,audio](auto&&,const GattValueChangedEventArgs& arg){q->push(audio,arg);});
        auto mode=(uint32_t(ch.CharacteristicProperties())&uint32_t(GattCharacteristicProperties::Notify))?
            GattClientCharacteristicConfigurationDescriptorValue::Notify:GattClientCharacteristicConfigurationDescriptorValue::Indicate;
        if(wait(ch.WriteClientCharacteristicConfigurationDescriptorAsync(mode),4s,L"订阅语音通知超时")!=GattCommunicationStatus::Success)
            throw Problem{L"语音通知被拒绝，请检查其他遥控器程序"};
        subscribed=true;
    }
    ~Subscription(){
        if(ch)try{
            ch.ValueChanged(event);
            // Skip 650ms CCCD unsubscribe write when the BLE link is already gone.
            if(subscribed&&dev&&dev.ConnectionStatus()==BluetoothConnectionStatus::Connected){
                auto op=ch.WriteClientCharacteristicConfigurationDescriptorAsync(GattClientCharacteristicConfigurationDescriptorValue::None);
                if(op.wait_for(650ms)==AsyncStatus::Started)op.Cancel();
            }
        }catch(...){}
    }
};
void connect(std::stop_token stop,const Callback& fn,bool inspectOnly=false,bool keysOnly=false){
    auto unit=targets();
    if(unit.empty())throw Problem{L"请在 Windows 蓝牙中连接 Chromecast Remote"};
    if(unit.size()!=1)throw Problem{L"有多只同型号设备，已暂停连接"};
    auto& target=unit.front();
    auto dev=wait(BluetoothLEDevice::FromBluetoothAddressAsync(target.address),12s,L"打开蓝牙设备超时");
    if(!dev || dev.BluetoothAddress()!=target.address || !dev.DeviceInformation().Pairing().IsPaired())
        throw Problem{L"请确认遥控器已配对"};
    if(dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected)throw Problem{L"等待遥控器唤醒"};
    auto services=wait(dev.GetGattServicesForUuidAsync(uuid(1),BluetoothCacheMode::Uncached),12s,L"发现语音服务超时");
    if(services.Status()!=GattCommunicationStatus::Success||services.Services().Size()!=1)throw Problem{L"语音服务暂不可用，请唤醒遥控器"};
    auto svc=services.Services().GetAt(0);
    auto characteristic=[&](unsigned short id){
        auto chars=wait(svc.GetCharacteristicsForUuidAsync(uuid(id),BluetoothCacheMode::Uncached),12s,L"读取语音特征超时");
        if(chars.Status()==GattCommunicationStatus::AccessDenied)
            throw Problem{L"语音接口被占用或访问被拒绝"};
        if(chars.Status()==GattCommunicationStatus::Unreachable)
            throw Problem{L"遥控器已休眠，请短按方向键"};
        if(chars.Status()!=GattCommunicationStatus::Success||chars.Characteristics().Size()!=1)
            throw Problem{L"无法读取语音特征"};
        return chars.Characteristics().GetAt(0);
    };
    auto tx=characteristic(2);
    auto audio=characteristic(3);
    auto control=characteristic(4);
    if(!tx||!audio||!control)throw Problem{L"语音接口不完整"};
    if(inspectOnly||stop.stop_requested())return;
    auto q=std::make_shared<Inbox>();
    Subscription a,b;
    if(!keysOnly){a.listen(dev,audio,q,true);b.listen(dev,control,q,false);}
    auto send=[&](const Bytes& d){
        if(d.empty())return;
        DataWriter writer;writer.WriteBytes(d);
        auto mode=(uint32_t(tx.CharacteristicProperties())&uint32_t(GattCharacteristicProperties::WriteWithoutResponse))?
            GattWriteOption::WriteWithoutResponse:GattWriteOption::WriteWithResponse;
        if(wait(tx.WriteValueAsync(writer.DetachBuffer(),mode),4s,L"发送语音命令超时")!=GattCommunicationStatus::Success)
            throw Problem{L"遥控器拒绝语音命令"};
    };
    Hid hid;bool hasKeys=target.hasHid&&hid.open(target)&&hid.begin();
    KeyTap tap;
    KeyMux mux;
    bool usingTap=tap.attach(tx.AttributeHandle(),audio.AttributeHandle(),control.AttributeHandle());
    if(!hasKeys&&!usingTap){
        std::wstring reason=target.hasHid?L"按键接口均不可用":L"已配对但 HID 子节点离线，请短按方向键唤醒";
        if(!tap.lastError().empty())reason+=L" · "+tap.lastError();
        throw Problem{std::move(reason)};
    }
    // Let the service register this exact connection before the matching
    // capability request goes out. Windows' standard HID path remains active.
    if(usingTap)std::this_thread::sleep_for(225ms);
    if(stop.stop_requested())return;
    send(Voice::caps());
    std::wstring statusText;
    if(usingTap){
        if(!target.hasHid)statusText=L"HID 子节点离线 · 已发起补键绑定请求（等待首条补键报告）";
        else if(keysOnly)statusText=L"已发起补键绑定请求（等待首条补键报告）";
        else statusText=L"语音已连接 · 已发起补键绑定请求（等待首条补键报告）";
    }else{
        statusText=L"仅标准按键通道";
        if(!tap.lastError().empty())statusText+=L" · "+tap.lastError();
    }
    fn({Type::Connected,Key::Unknown,{},statusText});
    bool sawTapKey=false,detached=false;
    RebindState rebind;
    auto native=[&](Signal e){
        if(e.type!=Type::Up&&e.type!=Type::Down)return;
        mux.edge(e.key,e.type==Type::Down,Route::Native,[&](Key k,bool down){fn({down?Type::Down:Type::Up,k,{},L"标准"});});
    };
    auto recovered=[&](Reading msg){
        if(msg.kind==Notice::Detached||msg.kind==Notice::Unavailable){
            mux.clear();fn({Type::KeyCancel});
            if(msg.kind==Notice::Detached){
                sawTapKey=false;detached=true;rebind.clearPending();
                fn({Type::KeyStatus,Key::Unknown,{},hasKeys?L"补键已解绑，保留标准按键并尝试重绑":L"补键已解绑，正在原位重绑"});
                return;
            }
            sawTapKey=false;
            fn({Type::KeyStatus,Key::Unknown,{},L"补键服务未提供按键"});
            return;
        }
        if(msg.kind==Notice::Key&&!sawTapKey){
            sawTapKey=true;
            rebind.onConfirmedKey();
            fn({Type::KeyStatus,Key::Unknown,{},L"已收到有效补键报告（通道已确认）"});
        }
        mux.report(msg,[&](Key k,bool down){fn({down?Type::Down:Type::Up,k,{},L"补键"});},
                        [&](Key k){fn({Type::KeyCancel,k});});
    };
    Voice voice;
    DiagRate diagRate;
    KeyDiagnostics lastKeyDiag{};
    auto emitDiag=[&](Ms now,bool force,bool includeNoControl){
        const KeyDiagnostics& kd=usingTap?tap.diagnostics():lastKeyDiag;
        if(usingTap)lastKeyDiag=kd;
        auto combined=combineDiag(formatKeyDiag(kd),formatVoiceDiag(voice.diag,includeNoControl));
        if(diagRate.shouldEmit(combined,now,force))fn({Type::Diag,Key::Unknown,{},combined});
    };
    auto edge=[&](Edge e){
        if(e.end)fn({Type::End});
        if(e.begin)fn({Type::Start});
        send(e.command);
    };
    HANDLE waits[3]={};
    DWORD nwait=0,hidIndex=MAXDWORD,tapIndex=MAXDWORD;
    auto rebuildWaits=[&](){
        nwait=0;waits[nwait++]=q->ready.get();
        hidIndex=hasKeys?nwait:MAXDWORD;
        if(hasKeys)waits[nwait++]=hid.complete.get();
        tapIndex=usingTap?nwait:MAXDWORD;
        if(usingTap)waits[nwait++]=tap.event();
    };
    rebuildWaits();
    Ms inspect=0;
    try {
        while(!stop.stop_requested()){
            DWORD waitMs=voice.live?45:175;
            auto shrinkWait=[&](Ms targetTime){
                auto cur=GetTickCount64();
                Ms diff=targetTime>cur?targetTime-cur:0;
                if(diff<waitMs)waitMs=static_cast<DWORD>(diff);
            };
            if(!usingTap&&rebind.retryAt)shrinkWait(rebind.retryAt);
            if(usingTap&&rebind.capsPending&&!voice.live)shrinkWait(rebind.capsAt);
            auto result=WaitForMultipleObjects(nwait,waits,FALSE,waitMs);
            if(result==WAIT_FAILED)throw Problem{L"蓝牙通知中断"};
            if(result==WAIT_OBJECT_0+hidIndex&&!hid.poll(native))throw Problem{L"按键接口断开"};
            if(result==WAIT_OBJECT_0+tapIndex){
                tap.drain(recovered);
                lastKeyDiag=tap.diagnostics();
                emitDiag(GetTickCount64(),false,false);
                if(detached||!tap.live()){
                    emitDiag(GetTickCount64(),true,false);
                    if(!detached){mux.clear();fn({Type::KeyCancel});}
                    detached=false;tap.close();usingTap=false;sawTapKey=false;
                    rebuildWaits();
                    if(dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected)
                        throw Problem{L"蓝牙链路已断开，正在重连"};
                    if(!rebind.scheduleRetry(GetTickCount64())){
                        if(!hasKeys)throw Problem{L"补键重绑次数已达上限，正在重连"};
                        fn({Type::KeyStatus,Key::Unknown,{},L"补键已停止，仅保留标准按键通道"});
                    }
                }
            }
            if(q->overflow)throw Problem{L"音频队列超时"};
            if(result==WAIT_OBJECT_0){
                for(const auto& e:q->drain()){
                    if(e.audio){
                        auto pcm=voice.audio(e.data,GetTickCount64());
                        if(!pcm.empty())fn({Type::Sound,Key::Unknown,std::move(pcm)});
                    }else{
                        if(e.data.size()>=7&&e.data[0]==11){
                            if(e.data[1]!=1)throw Problem{L"当前语音协议版本尚未支持"};
                            fn({Type::Caps});
                        }
                        edge(voice.control(e.data,GetTickCount64()));
                    }
                }
                emitDiag(GetTickCount64(),false,false);
            }
            auto now=GetTickCount64();
            if(!usingTap&&rebind.retryDue(now)&&rebind.beginAttempt()){
                if(dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected)
                    throw Problem{L"蓝牙链路已断开，正在重连"};
                if(tap.attach(tx.AttributeHandle(),audio.AttributeHandle(),control.AttributeHandle())){
                    usingTap=true;sawTapKey=false;rebuildWaits();
                    rebind.onAttached(GetTickCount64());
                    fn({Type::KeyStatus,Key::Unknown,{},voice.live?L"补键重绑已发起，待语音结束后补发绑定请求":L"补键重绑已发起，等待补发绑定请求"});
                }else if(rebind.scheduleRetry(GetTickCount64())){
                    wchar_t hdr[64]{};
                    swprintf_s(hdr,L"补键重绑第 %u/%u 次失败，%ums 后重试",rebind.tries,RebindState::maxRetries,RebindState::retryDelayMs);
                    std::wstring msg=hdr;
                    if(!tap.lastError().empty())msg+=L" · "+tap.lastError();
                    fn({Type::KeyStatus,Key::Unknown,{},msg});
                }else if(!hasKeys){
                    std::wstring msg=L"补键重绑失败（已达上限）";
                    if(!tap.lastError().empty())msg+=L" · "+tap.lastError();
                    throw Problem{std::move(msg)};
                }else{
                    std::wstring msg=L"补键重绑失败（已达上限），保留标准按键";
                    if(!tap.lastError().empty())msg+=L" · "+tap.lastError();
                    fn({Type::KeyStatus,Key::Unknown,{},msg});
                }
            }
            if(voice.expired(now)){
                auto close=voice.stop();fn({Type::Cancel});send(close.command);
                emitDiag(now,true,false);
            }
            if(usingTap&&rebind.takeCapsIfDue(now,voice.live)){
                if(dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected)
                    throw Problem{L"蓝牙链路已断开，正在重连"};
                send(Voice::caps());
                fn({Type::KeyStatus,Key::Unknown,{},L"已补发绑定请求（等待首条补键报告）"});
            }
            if(now-inspect>1000){
                inspect=now;
                if(dev.ConnectionStatus()!=BluetoothConnectionStatus::Connected)break;
            }
        }
    }catch(...){
        emitDiag(GetTickCount64(),true,true);
        if(voice.live)try{send(voice.stop().command);}catch(...){}
        throw;
    }
    emitDiag(GetTickCount64(),true,true);
    if(voice.live)try{send(voice.stop().command);}catch(...){}
}
}
DeviceInfo probeDevice(){
    auto d=targets();Hid h;
    return {static_cast<unsigned>(d.size()),d.size()==1&&d[0].hasHid&&h.open(d[0])};
}
int checkGatt(){
    int rc=0;
    try{
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        connect({},[](Signal){},true);
        winrt::uninit_apartment();
    }catch(const Problem& p){
        char msg[240]{};WideCharToMultiByte(CP_UTF8,0,p.note.c_str(),-1,msg,sizeof(msg),nullptr,nullptr);
        printf("Probe state: %s\n",msg);rc=2;
    }catch(const winrt::hresult_error& e){printf("Probe HRESULT=%08X\n",unsigned(e.code().value));rc=3;}catch(...){rc=4;}
    return rc;
}
void Link::start(Callback fn,bool keysOnly){
    thread=std::jthread([fn=std::move(fn),keysOnly](std::stop_token stop){
        try{
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            unsigned failures=0;
            auto wrapped=[&](Signal s){
                if(s.type==Type::Connected)failures=0;
                fn(std::move(s));
            };
            while(!stop.stop_requested()){
                std::wstring msg=L"蓝牙连接断开";
                try{connect(stop,wrapped,false,keysOnly);}
                catch(const Problem& p){msg=p.note;}
                catch(const winrt::hresult_error& e){wchar_t code[48]{};swprintf_s(code,L"蓝牙等待重连 · %08X",unsigned(e.code().value));msg=code;}
                catch(...){msg=L"请检查遥控器状态";}
                if(stop.stop_requested())break;
                fn({Type::Lost,Key::Unknown,{},msg});
                unsigned waitMs=reconnectBackoffMs(failures++);
                for(unsigned elapsed=0;elapsed<waitMs&&!stop.stop_requested();elapsed+=100)
                    std::this_thread::sleep_for(100ms);
            }
            winrt::uninit_apartment();
        }catch(...){fn({Type::Lost,Key::Unknown,{},L"无法启动蓝牙服务"});}
    });
}
}