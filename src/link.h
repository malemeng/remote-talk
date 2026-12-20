#pragma once
#include "keys.h"
#include "protocol.h"
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <cwchar>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
namespace rt {
// Parse 12-hex Bluetooth address strictly for Google Chromecast Remote (18D1:9450).
// Accepts arbitrary 4-hex REV (e.g. REV&0110_) while refusing other VID/PID or prefixes.
inline uint64_t parseRemoteMac(std::wstring_view rawId, std::wstring_view prefix) {
    std::wstring id(rawId);
    std::transform(id.begin(), id.end(), id.begin(), [](wchar_t c) { return wchar_t(towupper(c)); });
    if (!id.starts_with(prefix) || id.size() < prefix.size() + 17) return 0;
    auto tail = std::wstring_view(id).substr(prefix.size());
    if (tail.size() < 17 || tail[4] != L'_') return 0;
    auto rev = tail.substr(0, 4);
    auto mac = tail.substr(5, 12);
    if (rev.find_first_not_of(L"0123456789ABCDEF") != std::wstring_view::npos) return 0;
    if (mac.find_first_not_of(L"0123456789ABCDEF") != std::wstring_view::npos) return 0;
    std::wstring macStr(mac);
    return wcstoull(macStr.c_str(), nullptr, 16);
}
inline unsigned reconnectBackoffMs(unsigned failures) {
    constexpr unsigned table[] = {1000u, 2000u, 4000u, 5000u};
    return table[std::min<unsigned>(failures, 3u)];
}
// Tracks KeyTap in-place rebind attempts and deferred Voice::caps() resend.
// 10RemoteHubKeyTap binds on seeing first_write (Voice::caps()), not via a TCP "bound" line.
struct RebindState {
    static constexpr unsigned maxRetries = 3;
    static constexpr unsigned retryDelayMs = 500;
    static constexpr unsigned capsDelayMs = 225;
    unsigned tries = 0;
    unsigned long long retryAt = 0;
    unsigned long long capsAt = 0;
    bool capsPending = false;
    void clearPending() { retryAt = 0; capsAt = 0; capsPending = false; }
    void onConfirmedKey() { tries = 0; }
    bool scheduleRetry(unsigned long long now) {
        capsPending = false;
        capsAt = 0;
        if (tries >= maxRetries) { retryAt = 0; return false; }
        retryAt = now + retryDelayMs;
        return true;
    }
    bool retryDue(unsigned long long now) const { return retryAt != 0 && now >= retryAt; }
    bool beginAttempt() {
        retryAt = 0;
        if (tries >= maxRetries) return false;
        ++tries;
        return true;
    }
    void onAttached(unsigned long long now) {
        retryAt = 0;
        capsPending = true;
        capsAt = now + capsDelayMs;
    }
    bool takeCapsIfDue(unsigned long long now, bool voiceLive) {
        if (!capsPending || voiceLive || now < capsAt) return false;
        capsPending = false;
        capsAt = 0;
        return true;
    }
};
// Counters-only diagnostics formatting (never logs raw bytes, PCM, voice content, or keys).
inline std::wstring formatKeyDiag(const KeyDiagnostics& d) {
    std::wstring out;
    auto add = [&](const std::wstring& part) {
        if (part.empty()) return;
        if (!out.empty()) out += L" · ";
        out += part;
    };
    if (d.ignoredHandle) {
        wchar_t buf[64]{};
        if (d.lastHandle && d.lastHandle != 0x29)
            swprintf_s(buf, L"忽略句柄 0x%x ×%u", d.lastHandle, d.ignoredHandle);
        else
            swprintf_s(buf, L"忽略非0x29句柄 ×%u", d.ignoredHandle);
        add(buf);
    }
    if (d.badShape) {
        wchar_t buf[64]{};
        swprintf_s(buf, L"异常按键包 ×%u(len=%u)", d.badShape, d.lastLen);
        add(buf);
    }
    if (d.truncated) {
        wchar_t buf[48]{};
        swprintf_s(buf, L"ETW截断 ×%u", d.truncated);
        add(buf);
    }
    return out;
}
inline std::wstring formatVoiceDiag(const VoiceDiagnostics& d, bool includeNoControl = false) {
    std::wstring out;
    auto add = [&](const std::wstring& part) {
        if (part.empty()) return;
        if (!out.empty()) out += L" · ";
        out += part;
    };
    if (d.unsupportedCodecCount) {
        wchar_t buf[64]{};
        if (d.rejectedCodecSeen)
            swprintf_s(buf, L"拒绝codec %u ×%u", unsigned(d.lastRejectedCodec), d.unsupportedCodecCount);
        else
            swprintf_s(buf, L"拒绝未知codec ×%u", d.unsupportedCodecCount);
        add(buf);
    }
    if (d.droppedAudioCount) {
        wchar_t buf[64]{};
        swprintf_s(buf, L"丢包 ×%u(len=%u)", d.droppedAudioCount, d.lastDroppedLen);
        add(buf);
    }
    if (d.expireReason == 1) add(L"语音总长超时(58.5s)");
    else if (d.expireReason == 2) add(L"语音断流(>2.4s)");
    if (includeNoControl && !d.controlSeen) add(L"未收到语音启动指令");
    else if (includeNoControl && d.controlSeen && d.lastOpcode == 0x0b && !d.unsupportedCodecCount)
        add(L"仅收到能力包(0x0b)");
    return out;
}
inline std::wstring combineDiag(const std::wstring& keyText, const std::wstring& voiceText) {
    if (keyText.empty()) return voiceText;
    if (voiceText.empty()) return keyText;
    return keyText + L" · " + voiceText;
}
struct DiagRate {
    static constexpr unsigned long long minIntervalMs = 800;
    bool emitted = false;
    unsigned long long lastAt = 0;
    std::wstring lastText;
    bool shouldEmit(const std::wstring& text, unsigned long long now, bool force = false) {
        if (text.empty()) return false;
        if (text == lastText) return false;
        if (!force && emitted && now - lastAt < minIntervalMs) return false;
        emitted = true;
        lastAt = now;
        lastText = text;
        return true;
    }
    void reset() { emitted = false; lastAt = 0; lastText.clear(); }
};
inline bool testPassedCounts(unsigned frames, unsigned peak, unsigned seen) {
    return frames > 0 && peak > 0 && (seen & 126u) == 126u;
}
enum class Type {Info,Connected,Lost,Start,Sound,End,Cancel,Down,Up,Caps,KeyCancel,KeyStatus,Diag};
inline bool allowFinalDiag(bool accepting, unsigned long long expectedEpoch, unsigned long long epoch, Type type) {
    return accepting && type == Type::Diag && epoch == expectedEpoch;
}
struct Signal {
    Type type;
    Key key=Key::Unknown;
    PCM pcm{};
    std::wstring info{};
};
using Callback=std::function<void(Signal)>;
struct Link {
    std::jthread thread;
    void start(Callback fn,bool keysOnly=false);
    void stop(){thread.request_stop();}
};
struct DeviceInfo { unsigned matches=0;bool hidReadable=false; };
DeviceInfo probeDevice();
int checkGatt();
}