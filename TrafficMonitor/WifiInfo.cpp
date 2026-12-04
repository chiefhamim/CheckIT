// WifiInfo.cpp: see WifiInfo.h. Native Wifi API (wlanapi) + GetAdaptersAddresses for the IPv4 address.
// No MFC and no precompiled header: this file stands alone (the console test builds it as is).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <wlanapi.h>
#include <iphlpapi.h>

#include "WifiInfo.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cwchar>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <tuple>

#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace Wifi
{
namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr int64_t kHistoryWindow = 10LL * 60 * 10000000;   // 10 minutes in FILETIME units

    // ---------------------------------------------------------------- small helpers

    std::wstring Utf8OrAnsi(const char* p, int n)
    {
        if (n <= 0)
            return {};
        UINT cp = CP_UTF8;
        int len = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, p, n, nullptr, 0);
        if (len <= 0)
        {
            cp = CP_ACP;
            len = MultiByteToWideChar(cp, 0, p, n, nullptr, 0);
            if (len <= 0)
                return {};
        }
        std::wstring w(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(cp, cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0, p, n, w.data(), len);
        return w;
    }

    std::wstring SsidText(const DOT11_SSID& s)
    {
        // Cut at the first NUL like netsh does: hidden networks send zero length or zero bytes (five NULs + "Rasel" seen here too).
        ULONG n = std::min<ULONG>(s.uSSIDLength, DOT11_SSID_MAX_LENGTH);
        for (ULONG i = 0; i < n; ++i)
            if (s.ucSSID[i] == 0) { n = i; break; }
        if (n == 0)
            return {};                                     // hidden network
        return Utf8OrAnsi(reinterpret_cast<const char*>(s.ucSSID), static_cast<int>(n));
    }

    std::wstring MacText(const UCHAR* m)
    {
        wchar_t buf[24];
        swprintf_s(buf, L"%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
        return buf;
    }

    std::wstring GuidText(const GUID& g)                  // "{7AA05AA7-9174-4E67-BF61-397B50725FBD}"
    {
        wchar_t buf[48];
        swprintf_s(buf, L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g.Data1, g.Data2, g.Data3,
            g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
        return buf;
    }

    int64_t NowFileTime()
    {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        return (static_cast<int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    }

    // Center frequency (MHz) -> channel and band.
    int ChannelFromMhz(ULONG mhz, float& band)
    {
        if (mhz >= 2401 && mhz <= 2495)
        {
            band = 2.4f;
            return mhz == 2484 ? 14 : static_cast<int>((mhz - 2407) / 5);
        }
        if (mhz >= 5925 && mhz <= 7125)                   // 6 GHz: 5950 + 5n (channel 2 is 5935)
        {
            band = 6.f;
            return mhz == 5935 ? 2 : (static_cast<int>(mhz) - 5950) / 5;
        }
        if (mhz >= 4900 && mhz < 5925)
        {
            band = 5.f;
            return mhz < 5000 ? (static_cast<int>(mhz) - 4000) / 5 : (static_cast<int>(mhz) - 5000) / 5;    // 4.9 GHz: Japan channels 184-196
        }
        band = 0.f;
        return 0;
    }

    std::wstring StandardText(bool eht, bool he, bool vht, bool ht, DOT11_PHY_TYPE phy, float band)
    {
        if (eht || phy == dot11_phy_type_eht)
            return L"Wi-Fi 7 (802.11be)";
        if (he || phy == dot11_phy_type_he)
            return band == 6.f ? L"Wi-Fi 6E (802.11ax)" : L"Wi-Fi 6 (802.11ax)";
        if (vht || phy == dot11_phy_type_vht)              // 2.4 GHz too (vendor "256-QAM"), as netsh reports it
            return L"Wi-Fi 5 (802.11ac)";
        if (ht || phy == dot11_phy_type_ht)
            return L"Wi-Fi 4 (802.11n)";
        switch (phy)
        {
        case dot11_phy_type_ofdm: return band == 2.4f ? L"802.11g" : L"802.11a";
        case dot11_phy_type_erp: return L"802.11g";
        case dot11_phy_type_hrdsss: return L"802.11b";
        case dot11_phy_type_dsss: return L"802.11";
        case dot11_phy_type_dmg: return L"802.11ad";
        default: return {};
        }
    }

    // AKM suites of an RSN / WPA element body. `off` points at the version field.
    struct Akms { bool psk{}, sae{}, ent{}, ent3{}, owe{}, any{}; };

    Akms ParseAkms(const BYTE* b, size_t len, size_t off)
    {
        Akms a;
        off += 2 + 4;                                     // version, group cipher
        if (off + 2 > len) return a;
        const size_t pc = b[off] | (b[off + 1] << 8);
        off += 2 + 4 * pc;
        if (off + 2 > len) return a;
        const size_t ac = b[off] | (b[off + 1] << 8);
        off += 2;
        for (size_t i = 0; i < ac && off + 4 <= len; ++i, off += 4)
        {
            a.any = true;
            switch (b[off + 3])
            {
            case 1: case 3: case 5: a.ent = true; break;               // 802.1X, FT-802.1X, 802.1X-SHA256
            case 2: case 4: case 6: a.psk = true; break;               // PSK, FT-PSK, PSK-SHA256
            case 8: case 9: case 24: case 25: a.sae = true; break;     // SAE, FT-SAE, SAE-EXT, FT-SAE-EXT
            case 11: case 12: case 13: a.ent3 = true; break;           // Suite B / 192-bit
            case 18: a.owe = true; break;                              // OWE
            default: break;
            }
        }
        return a;
    }

    struct BssInfo
    {
        std::wstring security, standard;
        int channel_use{ -1 };
    };

    BssInfo ParseIes(const BYTE* ie, ULONG size, USHORT capability, DOT11_PHY_TYPE phy, float band)
    {
        BssInfo r;
        bool ht{}, vht{}, he{}, eht{}, rsn{}, wpa{};
        Akms rsn_akm, wpa_akm;
        for (ULONG off = 0; off + 2 <= size;)
        {
            const BYTE id = ie[off];
            const BYTE len = ie[off + 1];
            if (off + 2 + len > size)
                break;
            const BYTE* body = ie + off + 2;
            switch (id)
            {
            case 11:                                       // BSS Load: stations(2) utilization(1) capacity(2)
                if (len >= 3)
                    r.channel_use = body[2] * 100 / 255;   // truncated like netsh: 38 -> 14 %
                break;
            case 45: ht = true; break;
            case 191: vht = true; break;
            case 48:
                rsn = true;
                rsn_akm = ParseAkms(body, len, 0);
                break;
            case 221:                                      // vendor: WPA1 = 00:50:F2 type 1
                if (len >= 4 && body[0] == 0x00 && body[1] == 0x50 && body[2] == 0xF2 && body[3] == 1)
                {
                    wpa = true;
                    wpa_akm = ParseAkms(body, len, 4);
                }
                break;
            case 255:                                      // element id extension
                if (len >= 1)
                {
                    if (body[0] == 35) he = true;
                    else if (body[0] == 108) eht = true;
                }
                break;
            default: break;
            }
            off += 2 + len;
        }

        if (rsn)
        {
            const Akms& a = rsn_akm;
            if (a.sae) r.security = L"WPA3-Personal";      // also WPA2/WPA3 transition, as netsh and Settings show it
            else if (a.psk) r.security = L"WPA2-Personal";
            else if (a.ent3) r.security = L"WPA3-Enterprise";
            else if (a.ent) r.security = L"WPA2-Enterprise";
            else if (a.owe) r.security = L"Enhanced Open";
            else r.security = L"WPA2";
        }
        else if (wpa)
            r.security = wpa_akm.ent && !wpa_akm.psk ? L"WPA-Enterprise" : L"WPA-Personal";
        else if (capability & 0x0010)                      // privacy bit without RSN/WPA
            r.security = L"WEP";
        else
            r.security = L"Open";

        r.standard = StandardText(eht, he, vht, ht, phy, band);
        return r;
    }

    std::wstring ConnectionSecurity(const WLAN_SECURITY_ATTRIBUTES& sa)
    {
        if (!sa.bSecurityEnabled && sa.dot11AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN)
            return L"Open";
        switch (sa.dot11AuthAlgorithm)
        {
        case DOT11_AUTH_ALGO_80211_OPEN:
            return (sa.dot11CipherAlgorithm == DOT11_CIPHER_ALGO_WEP || sa.dot11CipherAlgorithm == DOT11_CIPHER_ALGO_WEP40
                || sa.dot11CipherAlgorithm == DOT11_CIPHER_ALGO_WEP104) ? L"WEP" : L"Open";
        case DOT11_AUTH_ALGO_80211_SHARED_KEY: return L"WEP";
        case DOT11_AUTH_ALGO_WPA: return L"WPA-Enterprise";
        case DOT11_AUTH_ALGO_WPA_PSK: return L"WPA-Personal";
        case DOT11_AUTH_ALGO_RSNA: return L"WPA2-Enterprise";
        case DOT11_AUTH_ALGO_RSNA_PSK: return L"WPA2-Personal";
        case DOT11_AUTH_ALGO_WPA3: return L"WPA3-Enterprise";       // also WPA3_ENT_192
        case DOT11_AUTH_ALGO_WPA3_SAE: return L"WPA3-Personal";
        case DOT11_AUTH_ALGO_OWE: return L"Enhanced Open";
        case DOT11_AUTH_ALGO_WPA3_ENT: return L"WPA3-Enterprise";
        default: return L"Secured";
        }
    }

    std::wstring TrimSentence(std::wstring s)
    {
        while (!s.empty() && (s.back() == L'.' || s.back() == L' ' || s.back() == L'\r' || s.back() == L'\n'))
            s.pop_back();
        if (!s.empty() && iswupper(s[0]) && !(s.size() > 1 && iswupper(s[1])))
            s[0] = static_cast<wchar_t>(towlower(s[0]));
        return s;
    }

    std::wstring Win32Text(DWORD e)
    {
        switch (e)
        {
        case ERROR_ACCESS_DENIED: return L"Windows needs administrator rights for that";
        case ERROR_NOT_FOUND: return L"no saved network has that name";
        case ERROR_INVALID_STATE: return L"the Wi-Fi adapter isn't ready";
        case ERROR_NDIS_DOT11_POWER_STATE_INVALID: return L"Wi-Fi is turned off";
        case ERROR_SERVICE_NOT_ACTIVE: return L"the WLAN AutoConfig service isn't running";
        case ERROR_BAD_PROFILE: return L"the saved network's settings are invalid";
        case ERROR_NOT_SUPPORTED: return L"the Wi-Fi adapter doesn't support that";
        case ERROR_DEVICE_NOT_AVAILABLE:
        case ERROR_NDIS_INTERFACE_NOT_FOUND: return L"the Wi-Fi adapter isn't available";
        default: break;
        }
        wchar_t* msg = nullptr;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, e, 0, reinterpret_cast<LPWSTR>(&msg), 0, nullptr);
        std::wstring s;
        if (msg)
        {
            s = TrimSentence(msg);
            LocalFree(msg);
        }
        if (s.empty())
        {
            wchar_t buf[48];
            swprintf_s(buf, L"error 0x%08lX", e);
            s = buf;
        }
        return s;
    }

    std::wstring ReasonText(DWORD reason)
    {
        switch (reason)
        {
        case WLAN_REASON_CODE_NETWORK_NOT_AVAILABLE:
        case WLAN_REASON_CODE_NOT_VISIBLE:
        case WLAN_REASON_CODE_NO_VISIBLE_AP: return L"the network is not in range";
        case WLAN_REASON_CODE_KEY_MISMATCH:
        case WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED: return L"the password seems to be wrong";
        case WLAN_REASON_CODE_ASSOCIATION_FAILURE: return L"the network refused the connection";
        default: break;
        }
        wchar_t buf[512]{};
        if (WlanReasonCodeToString(reason, 512, buf, nullptr) == ERROR_SUCCESS && buf[0])
            return TrimSentence(buf);
        wchar_t code[48];
        swprintf_s(code, L"reason 0x%08lX", reason);
        return code;
    }

    // ---------------------------------------------------------------- profile XML

    std::wstring Between(const std::wstring& s, const wchar_t* open, const wchar_t* close, size_t from = 0, size_t to = std::wstring::npos)
    {
        const size_t a = s.find(open, from);
        if (a == std::wstring::npos || a >= to)
            return {};
        const size_t b = a + wcslen(open);
        const size_t c = s.find(close, b);
        if (c == std::wstring::npos || c > to)
            return {};
        return s.substr(b, c - b);
    }

    std::wstring XmlUnescape(std::wstring s)
    {
        static const std::pair<const wchar_t*, wchar_t> ents[] = {
            { L"&lt;", L'<' }, { L"&gt;", L'>' }, { L"&quot;", L'"' }, { L"&apos;", L'\'' }, { L"&amp;", L'&' } };
        for (const auto& [ent, ch] : ents)
            for (size_t p; (p = s.find(ent)) != std::wstring::npos;)
                s.replace(p, wcslen(ent), 1, ch);
        return s;
    }

    std::wstring HexSsid(const std::wstring& hex)
    {
        std::string bytes;
        for (size_t i = 0; i + 1 < hex.size(); i += 2)
        {
            const unsigned v = static_cast<unsigned>(wcstoul(hex.substr(i, 2).c_str(), nullptr, 16));
            bytes.push_back(static_cast<char>(v));
        }
        return Utf8OrAnsi(bytes.data(), static_cast<int>(bytes.size()));
    }

    std::wstring ProfileSecurity(const std::wstring& auth, const std::wstring& enc)
    {
        if (_wcsicmp(auth.c_str(), L"open") == 0) return _wcsicmp(enc.c_str(), L"WEP") == 0 ? L"WEP" : L"Open";
        if (_wcsicmp(auth.c_str(), L"shared") == 0) return L"WEP";
        if (_wcsicmp(auth.c_str(), L"WPA") == 0) return L"WPA-Enterprise";
        if (_wcsicmp(auth.c_str(), L"WPAPSK") == 0) return L"WPA-Personal";
        if (_wcsicmp(auth.c_str(), L"WPA2") == 0) return L"WPA2-Enterprise";
        if (_wcsicmp(auth.c_str(), L"WPA2PSK") == 0) return L"WPA2-Personal";
        if (_wcsicmp(auth.c_str(), L"WPA3SAE") == 0) return L"WPA3-Personal";
        if (_wcsnicmp(auth.c_str(), L"WPA3", 4) == 0) return L"WPA3-Enterprise";
        if (_wcsicmp(auth.c_str(), L"OWE") == 0) return L"Enhanced Open";
        return auth;
    }

    // ---------------------------------------------------------------- location consent

    std::wstring RegString(HKEY root, const wchar_t* path, const wchar_t* name)
    {
        wchar_t buf[64]{};
        DWORD size = sizeof(buf);
        if (RegGetValueW(root, path, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS)
            return {};
        return buf;
    }

    // Since build 26100 (24H2) the Native Wifi API hides SSIDs/BSS lists from desktop apps when Location is denied:
    // device-wide (HKLM), for this user (HKCU) or for desktop apps (HKCU ...\NonPackaged).
    bool LocationConsentDenied()
    {
        static const wchar_t* key = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\location";
        static const wchar_t* key_np = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\location\\NonPackaged";
        const auto denied = [](const std::wstring& v) { return _wcsicmp(v.c_str(), L"Deny") == 0; };
        return denied(RegString(HKEY_LOCAL_MACHINE, key, L"Value")) || denied(RegString(HKEY_CURRENT_USER, key, L"Value"))
            || denied(RegString(HKEY_CURRENT_USER, key_np, L"Value"));
    }

    int WindowsBuild()
    {
        static const int build = [] {
            const std::wstring s = RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
            return s.empty() ? 0 : _wtoi(s.c_str());
        }();
        return build;
    }

    // ---------------------------------------------------------------- snapshot comparison

    bool Same(const Network& a, const Network& b)
    {
        return std::tie(a.ssid, a.bssid, a.quality, a.rssi, a.channel, a.band_ghz, a.security, a.standard, a.channel_use, a.connected, a.saved)
            == std::tie(b.ssid, b.bssid, b.quality, b.rssi, b.channel, b.band_ghz, b.security, b.standard, b.channel_use, b.connected, b.saved);
    }
    bool Same(const Profile& a, const Profile& b)
    {
        return std::tie(a.name, a.ssid, a.auto_connect, a.in_range, a.connected, a.security)
            == std::tie(b.name, b.ssid, b.auto_connect, b.in_range, b.connected, b.security);
    }
    bool Same(const Connection& a, const Connection& b)
    {
        return std::tie(a.connected, a.ssid, a.bssid, a.profile, a.security, a.standard, a.quality, a.rssi, a.channel, a.band_ghz,
                   a.channel_use, a.rx_mbps, a.tx_mbps, a.ipv4)
            == std::tie(b.connected, b.ssid, b.bssid, b.profile, b.security, b.standard, b.quality, b.rssi, b.channel, b.band_ghz,
                   b.channel_use, b.rx_mbps, b.tx_mbps, b.ipv4);
    }
    bool Same(const SignalSample& a, const SignalSample& b)
    {
        return a.time == b.time && a.rssi == b.rssi && a.quality == b.quality;
    }
    template <class T>
    bool SameList(const std::vector<T>& a, const std::vector<T>& b)
    {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i)
            if (!Same(a[i], b[i])) return false;
        return true;
    }
    bool Same(const Snapshot& a, const Snapshot& b)
    {
        return a.present == b.present && a.adapter == b.adapter && a.radio_on == b.radio_on && a.hardware_off == b.hardware_off
            && a.location_blocked == b.location_blocked && a.last_error == b.last_error && a.busy == b.busy
            && Same(a.connection, b.connection) && SameList(a.nearby, b.nearby) && SameList(a.saved, b.saved)
            && SameList(a.signal, b.signal);
    }

    struct WlanMem                                         // frees WlanXxx allocations
    {
        void* p{};
        ~WlanMem() { if (p) WlanFreeMemory(p); }
    };
}

// ==================================================================== Impl

struct CWifi::Impl
{
    // Shared state (m)
    mutable std::mutex m;
    std::condition_variable cv;
    Snapshot snap;
    bool test_mode{};
    bool running{}, stop{}, wake{}, fast{};
    std::deque<std::function<void()>> actions;
    std::wstring last_error;
    std::wstring connecting;                               // profile of a pending WlanConnect
    Clock::time_point connect_deadline{};
    bool profiles_dirty{ true };
    std::thread thread;

    // Poll-thread state
    HANDLE h{};
    bool notifications{};
    bool have_guid{};
    GUID guid{};
    Clock::time_point last_scan{}, last_profiles{};
    bool scanned_once{};
    std::vector<Profile> profiles;                         // cached saved profiles
    std::vector<SignalSample> history;

    // ------------------------------------------------------------ thread

    void Start()
    {
        std::lock_guard<std::mutex> lk(m);
        if (running)
            return;
        running = true;
        stop = false;
        thread = std::thread([this] { Run(); });
    }

    void Stop()
    {
        std::thread t;
        {
            std::lock_guard<std::mutex> lk(m);
            if (!running)
                return;
            stop = true;
            cv.notify_all();
            t = std::move(thread);
        }
        if (t.joinable())
            t.join();
        std::lock_guard<std::mutex> lk(m);
        running = false;
        actions.clear();
        connecting.clear();
    }

    void Wake()
    {
        std::lock_guard<std::mutex> lk(m);
        wake = true;
        cv.notify_all();
    }

    void Enqueue(std::function<void()> fn)
    {
        Start();
        std::lock_guard<std::mutex> lk(m);
        actions.push_back(std::move(fn));
        last_error.clear();
        if (!test_mode)
        {
            snap.busy = true;
            snap.last_error.clear();
            ++snap.version;
        }
        cv.notify_all();
    }

    void SetError(const std::wstring& e)
    {
        std::lock_guard<std::mutex> lk(m);
        last_error = e;
    }

    bool OpenHandle()
    {
        if (h)
            return true;
        DWORD negotiated = 0;
        if (WlanOpenHandle(2, nullptr, &negotiated, &h) != ERROR_SUCCESS)
        {
            h = nullptr;
            return false;
        }
        notifications = WlanRegisterNotification(h, WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM, TRUE,
            &Impl::OnNotification, this, nullptr, nullptr) == ERROR_SUCCESS;
        return true;
    }

    void CloseHandle()
    {
        if (!h)
            return;
        if (notifications)                                 // waits for callbacks in flight; we hold no lock here
            WlanRegisterNotification(h, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, nullptr, nullptr, nullptr, nullptr);
        WlanCloseHandle(h, nullptr);
        h = nullptr;
        notifications = false;
    }

    void Run()
    {
        for (;;)
        {
            // 1. actions
            for (;;)
            {
                std::function<void()> fn;
                {
                    std::lock_guard<std::mutex> lk(m);
                    if (stop || actions.empty())
                        break;
                    fn = std::move(actions.front());
                    actions.pop_front();
                }
                if (OpenHandle())
                    fn();
                else
                    SetError(L"Couldn't reach the Wi-Fi service: the WLAN AutoConfig service isn't running.");
            }

            bool is_fast, want_scan;
            {
                std::lock_guard<std::mutex> lk(m);
                if (stop)
                    break;
                is_fast = fast;
                want_scan = fast && (!scanned_once || Clock::now() - last_scan >= std::chrono::seconds(30));
                wake = false;
                if (!connecting.empty() && Clock::now() >= connect_deadline)
                {
                    last_error = L"Couldn't connect to " + connecting + L": the network didn't answer.";
                    connecting.clear();
                }
            }

            // 2. scan (results arrive with wlan_notification_acm_scan_complete, which wakes us)
            if (want_scan && OpenHandle() && have_guid)
            {
                WlanScan(h, &guid, nullptr, nullptr, nullptr);
                last_scan = Clock::now();
                scanned_once = true;
            }

            // 3. poll and publish
            Poll(is_fast);

            // 4. wait
            std::unique_lock<std::mutex> lk(m);
            auto until = Clock::now() + (is_fast ? std::chrono::seconds(2) : std::chrono::seconds(30));
            if (is_fast)
                until = std::min(until, last_scan + std::chrono::seconds(30));
            if (!connecting.empty())
                until = std::min(until, connect_deadline);
            cv.wait_until(lk, until, [this] { return stop || wake || !actions.empty(); });
            if (stop)
                break;
        }
        CloseHandle();
    }

    static void WINAPI OnNotification(PWLAN_NOTIFICATION_DATA data, PVOID ctx)
    {
        if (!data || !ctx)
            return;
        static_cast<Impl*>(ctx)->Notify(*data);
    }

    void Notify(const WLAN_NOTIFICATION_DATA& d)
    {
        bool repoll = false;
        std::lock_guard<std::mutex> lk(m);
        if (d.NotificationSource == WLAN_NOTIFICATION_SOURCE_ACM)
        {
            switch (d.NotificationCode)
            {
            case wlan_notification_acm_connection_complete:
            case wlan_notification_acm_connection_attempt_fail:
                if (d.pData && d.dwDataSize >= sizeof(WLAN_CONNECTION_NOTIFICATION_DATA))
                {
                    const auto* c = static_cast<const WLAN_CONNECTION_NOTIFICATION_DATA*>(d.pData);
                    if (!connecting.empty() && _wcsicmp(connecting.c_str(), c->strProfileName) == 0)
                    {
                        if (c->wlanReasonCode != WLAN_REASON_CODE_SUCCESS)
                            last_error = L"Couldn't connect to " + connecting + L": " + ReasonText(c->wlanReasonCode) + L".";
                        if (c->wlanReasonCode != WLAN_REASON_CODE_SUCCESS || d.NotificationCode == wlan_notification_acm_connection_complete)
                            connecting.clear();
                    }
                }
                repoll = true;
                break;
            case wlan_notification_acm_profile_change:
            case wlan_notification_acm_profile_name_change:
                profiles_dirty = true;
                repoll = true;
                break;
            case wlan_notification_acm_scan_complete:
            case wlan_notification_acm_scan_fail:
            case wlan_notification_acm_scan_list_refresh:
            case wlan_notification_acm_disconnected:
            case wlan_notification_acm_interface_arrival:
            case wlan_notification_acm_interface_removal:
                repoll = true;
                break;
            default: break;
            }
        }
        else if (d.NotificationSource == WLAN_NOTIFICATION_SOURCE_MSM)
        {
            switch (d.NotificationCode)
            {
            case wlan_notification_msm_connected:
            case wlan_notification_msm_disconnected:
            case wlan_notification_msm_radio_state_change:
            case wlan_notification_msm_roaming_end:
            case wlan_notification_msm_adapter_removal:
                repoll = true;
                break;
            default: break;
            }
        }
        if (repoll)
        {
            wake = true;
            cv.notify_all();
        }
    }

    // ------------------------------------------------------------ polling

    void Publish(Snapshot s)
    {
        std::lock_guard<std::mutex> lk(m);
        if (test_mode)
            return;
        s.last_error = last_error;
        s.busy = !actions.empty() || !connecting.empty();
        s.version = snap.version;
        if (!Same(s, snap) || s.version == 0)     //the first read always counts: the tab stops saying "Checking"
            ++s.version;
        snap = std::move(s);
    }

    bool PickInterface(Snapshot& s)
    {
        WlanMem mem;
        PWLAN_INTERFACE_INFO_LIST list = nullptr;
        if (WlanEnumInterfaces(h, nullptr, &list) != ERROR_SUCCESS || !list)
            return false;
        mem.p = list;
        if (list->dwNumberOfItems == 0)
            return false;
        const WLAN_INTERFACE_INFO* pick = &list->InterfaceInfo[0];
        for (DWORD i = 0; i < list->dwNumberOfItems; ++i)
            if (list->InterfaceInfo[i].isState == wlan_interface_state_connected) { pick = &list->InterfaceInfo[i]; break; }
        s.present = true;
        s.adapter = pick->strInterfaceDescription;
        guid = pick->InterfaceGuid;
        have_guid = true;
        s.connection.connected = pick->isState == wlan_interface_state_connected;
        return true;
    }

    void ReadRadio(Snapshot& s)
    {
        DWORD size = 0;
        void* data = nullptr;
        if (WlanQueryInterface(h, &guid, wlan_intf_opcode_radio_state, nullptr, &size, &data, nullptr) != ERROR_SUCCESS || !data)
            return;
        WlanMem mem{ data };
        const auto* rs = static_cast<const WLAN_RADIO_STATE*>(data);
        bool any_on = false, hw_off = false;
        for (DWORD i = 0; i < rs->dwNumberOfPhys && i < WLAN_MAX_PHY_INDEX; ++i)
        {
            const auto& p = rs->PhyRadioState[i];
            if (p.dot11HardwareRadioState == dot11_radio_state_off)
                hw_off = true;
            if (p.dot11SoftwareRadioState == dot11_radio_state_on && p.dot11HardwareRadioState == dot11_radio_state_on)
                any_on = true;
        }
        s.radio_on = any_on;
        s.hardware_off = hw_off;
    }

    void ReadProfiles()
    {
        std::vector<Profile> out;
        WlanMem mem;
        PWLAN_PROFILE_INFO_LIST list = nullptr;
        if (WlanGetProfileList(h, &guid, nullptr, &list) != ERROR_SUCCESS || !list)
            return;
        mem.p = list;
        for (DWORD i = 0; i < list->dwNumberOfItems; ++i)
        {
            Profile p;
            p.name = list->ProfileInfo[i].strProfileName;
            LPWSTR xml = nullptr;
            DWORD flags = 0, access = 0;
            if (WlanGetProfile(h, &guid, p.name.c_str(), nullptr, &xml, &flags, &access) == ERROR_SUCCESS && xml)
            {
                const std::wstring x = xml;
                WlanFreeMemory(xml);
                const size_t ssid_at = x.find(L"<SSID>");
                const size_t ssid_end = ssid_at == std::wstring::npos ? std::wstring::npos : x.find(L"</SSID>", ssid_at);
                if (ssid_at != std::wstring::npos)
                {
                    const std::wstring hex = Between(x, L"<hex>", L"</hex>", ssid_at, ssid_end);
                    p.ssid = !hex.empty() ? HexSsid(hex) : XmlUnescape(Between(x, L"<name>", L"</name>", ssid_at, ssid_end));
                }
                if (p.ssid.empty())
                    p.ssid = p.name;
                p.auto_connect = _wcsicmp(Between(x, L"<connectionMode>", L"</connectionMode>").c_str(), L"manual") != 0;
                p.security = ProfileSecurity(Between(x, L"<authentication>", L"</authentication>"),
                    Between(x, L"<encryption>", L"</encryption>"));
            }
            else
                p.ssid = p.name;
            out.push_back(std::move(p));
        }
        profiles = std::move(out);
    }

    // Returns false when Windows refused the list (Location).
    bool ReadNearby(Snapshot& s)
    {
        PWLAN_BSS_LIST bss = nullptr;
        const DWORD e = WlanGetNetworkBssList(h, &guid, nullptr, dot11_BSS_type_any, FALSE, nullptr, &bss);
        if (e == ERROR_ACCESS_DENIED)
            return false;
        if (e != ERROR_SUCCESS || !bss)
            return true;
        WlanMem mem{ bss };
        for (DWORD i = 0; i < bss->dwNumberOfItems; ++i)
        {
            const WLAN_BSS_ENTRY& b = bss->wlanBssEntries[i];
            Network n;
            n.ssid = SsidText(b.dot11Ssid);
            n.bssid = MacText(b.dot11Bssid);
            n.quality = static_cast<int>(b.uLinkQuality);
            n.rssi = b.lRssi;
            n.channel = ChannelFromMhz(b.ulChCenterFrequency / 1000, n.band_ghz);
            const BYTE* ies = reinterpret_cast<const BYTE*>(&b) + b.ulIeOffset;
            const BssInfo info = ParseIes(ies, b.ulIeSize, b.usCapabilityInformation, b.dot11BssPhyType, n.band_ghz);
            n.security = info.security;
            n.standard = info.standard;
            n.channel_use = info.channel_use;
            s.nearby.push_back(std::move(n));
        }
        std::stable_sort(s.nearby.begin(), s.nearby.end(), [](const Network& a, const Network& b) {
            return a.rssi != b.rssi ? a.rssi > b.rssi : a.quality > b.quality;
        });
        return true;
    }

    // Returns false when Windows refused (Location).
    bool ReadConnection(Snapshot& s)
    {
        Connection& c = s.connection;
        if (!c.connected)
            return true;
        DWORD size = 0;
        void* data = nullptr;
        const DWORD e = WlanQueryInterface(h, &guid, wlan_intf_opcode_current_connection, nullptr, &size, &data, nullptr);
        if (e == ERROR_ACCESS_DENIED)
            return false;
        if (e != ERROR_SUCCESS || !data)
        {
            c.connected = false;
            return true;
        }
        {
            WlanMem mem{ data };
            const auto* a = static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
            if (a->isState != wlan_interface_state_connected)
            {
                c.connected = false;
                return true;
            }
            c.profile = a->strProfileName;
            c.ssid = SsidText(a->wlanAssociationAttributes.dot11Ssid);
            c.bssid = MacText(a->wlanAssociationAttributes.dot11Bssid);
            c.quality = static_cast<int>(a->wlanAssociationAttributes.wlanSignalQuality);
            c.rx_mbps = a->wlanAssociationAttributes.ulRxRate / 1000.0;
            c.tx_mbps = a->wlanAssociationAttributes.ulTxRate / 1000.0;
            c.security = ConnectionSecurity(a->wlanSecurityAttributes);
            c.standard = StandardText(false, false, false, false, a->wlanAssociationAttributes.dot11PhyType, 0.f);
        }
        data = nullptr;
        if (WlanQueryInterface(h, &guid, wlan_intf_opcode_rssi, nullptr, &size, &data, nullptr) == ERROR_SUCCESS && data)
        {
            WlanMem mem{ data };
            c.rssi = *static_cast<const LONG*>(data);
        }
        data = nullptr;
        if (WlanQueryInterface(h, &guid, wlan_intf_opcode_channel_number, nullptr, &size, &data, nullptr) == ERROR_SUCCESS && data)
        {
            WlanMem mem{ data };
            c.channel = static_cast<int>(*static_cast<const ULONG*>(data));
        }
        c.ipv4 = ReadIpv4();
        return true;
    }

    std::wstring ReadIpv4() const
    {
        const std::wstring want = GuidText(guid);
        ULONG size = 16 * 1024;
        std::vector<BYTE> buf;
        ULONG e = ERROR_BUFFER_OVERFLOW;
        for (int tries = 0; tries < 3 && e == ERROR_BUFFER_OVERFLOW; ++tries)
        {
            buf.resize(size);
            e = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()), &size);
        }
        if (e != NO_ERROR)
            return {};
        for (auto* a = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data()); a; a = a->Next)
        {
            const std::wstring name = Utf8OrAnsi(a->AdapterName, static_cast<int>(strlen(a->AdapterName)));
            if (_wcsicmp(name.c_str(), want.c_str()) != 0)
                continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next)
            {
                if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET)
                    continue;
                const auto* sin = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
                const BYTE* p = reinterpret_cast<const BYTE*>(&sin->sin_addr);
                wchar_t ip[20];
                swprintf_s(ip, L"%u.%u.%u.%u", p[0], p[1], p[2], p[3]);
                return ip;
            }
        }
        return {};
    }

    void Poll(bool is_fast)
    {
        Snapshot s;
        if (!OpenHandle() || !PickInterface(s))
        {
            have_guid = false;
            history.clear();
            Publish(std::move(s));
            return;
        }
        ReadRadio(s);

        bool refresh_profiles;
        {
            std::lock_guard<std::mutex> lk(m);
            refresh_profiles = profiles_dirty || Clock::now() - last_profiles >= std::chrono::seconds(is_fast ? 10 : 30);
            profiles_dirty = false;
        }
        if (refresh_profiles)
        {
            ReadProfiles();
            last_profiles = Clock::now();
        }

        bool denied = !ReadNearby(s);
        denied = !ReadConnection(s) || denied;

        // Location: an explicit refusal, the consent store (24H2+), or a list of nothing but nameless networks.
        bool nameless = s.nearby.size() >= 3;
        for (const auto& n : s.nearby)
            if (!n.ssid.empty()) { nameless = false; break; }
        s.location_blocked = denied || (WindowsBuild() >= 26100 && (LocationConsentDenied() || nameless));

        Connection& c = s.connection;
        if (c.connected)
        {
            for (auto& n : s.nearby)
            {
                if (n.bssid != c.bssid)
                    continue;
                n.connected = true;
                c.band_ghz = n.band_ghz;
                c.channel_use = n.channel_use;
                if (!c.channel)
                    c.channel = n.channel;
                if (c.ssid.empty())
                    c.ssid = n.ssid;
                if (!n.standard.empty())
                    c.standard = n.standard;                // from the IEs: tells 6 from 6E, 7 from 6
            }
            if (c.band_ghz == 6.f && c.standard == L"Wi-Fi 6 (802.11ax)")
                c.standard = L"Wi-Fi 6E (802.11ax)";

            const int64_t now = NowFileTime();
            if (c.rssi != 0 || c.quality > 0)       //Windows withheld the details (Location): no fake 0 dBm samples
                history.push_back({ now, c.rssi, c.quality });
            while (!history.empty() && now - history.front().time > kHistoryWindow)
                history.erase(history.begin());
        }
        else
            history.clear();
        s.signal = history;

        // Saved flags
        s.saved = profiles;
        for (auto& p : s.saved)
        {
            for (const auto& n : s.nearby)
                if (!n.ssid.empty() && n.ssid == p.ssid)
                {
                    p.in_range = true;
                    p.security = n.security;                // what the network uses now (profiles list WPA3 and WPA2 entries)
                    break;
                }
            p.connected = c.connected && (_wcsicmp(p.name.c_str(), c.profile.c_str()) == 0);
        }
        for (auto& n : s.nearby)
            for (const auto& p : s.saved)
                if (!n.ssid.empty() && n.ssid == p.ssid) { n.saved = true; break; }

        Publish(std::move(s));
    }

    // ------------------------------------------------------------ actions (poll thread)

    void DoSetRadio(bool on)
    {
        const std::wstring what = on ? L"Couldn't turn Wi-Fi on: " : L"Couldn't turn Wi-Fi off: ";
        Snapshot tmp;
        if (!PickInterface(tmp))
        {
            SetError(what + L"no Wi-Fi adapter was found.");
            return;
        }
        DWORD size = 0;
        void* data = nullptr;
        DWORD e = WlanQueryInterface(h, &guid, wlan_intf_opcode_radio_state, nullptr, &size, &data, nullptr);
        if (e != ERROR_SUCCESS || !data)
        {
            SetError(what + Win32Text(e) + L".");
            return;
        }
        WlanMem mem{ data };
        const auto* rs = static_cast<const WLAN_RADIO_STATE*>(data);
        if (on)
            for (DWORD i = 0; i < rs->dwNumberOfPhys && i < WLAN_MAX_PHY_INDEX; ++i)
                if (rs->PhyRadioState[i].dot11HardwareRadioState == dot11_radio_state_off)
                {
                    SetError(what + L"a hardware switch has turned it off.");
                    return;
                }
        DWORD first_error = ERROR_SUCCESS;
        for (DWORD i = 0; i < rs->dwNumberOfPhys && i < WLAN_MAX_PHY_INDEX; ++i)
        {
            WLAN_PHY_RADIO_STATE st{};
            st.dwPhyIndex = rs->PhyRadioState[i].dwPhyIndex;
            st.dot11SoftwareRadioState = on ? dot11_radio_state_on : dot11_radio_state_off;
            st.dot11HardwareRadioState = rs->PhyRadioState[i].dot11HardwareRadioState;
            e = WlanSetInterface(h, &guid, wlan_intf_opcode_radio_state, sizeof(st), &st, nullptr);
            if (e != ERROR_SUCCESS && first_error == ERROR_SUCCESS)
                first_error = e;
        }
        if (first_error != ERROR_SUCCESS)
            SetError(what + Win32Text(first_error) + L".");
    }

    bool HasProfile(const std::wstring& name)
    {
        ReadProfiles();                                   // fresh: the profile may have just been added
        last_profiles = Clock::now();
        for (const auto& p : profiles)
            if (_wcsicmp(p.name.c_str(), name.c_str()) == 0)
                return true;
        return false;
    }

    void DoConnect(const std::wstring& profile)
    {
        const std::wstring what = L"Couldn't connect to " + profile + L": ";
        Snapshot tmp;
        if (!PickInterface(tmp))
        {
            SetError(what + L"no Wi-Fi adapter was found.");
            return;
        }
        if (!HasProfile(profile))
        {
            SetError(what + L"no saved network has that name.");
            return;
        }
        WLAN_CONNECTION_PARAMETERS cp{};
        cp.wlanConnectionMode = wlan_connection_mode_profile;
        cp.strProfile = profile.c_str();
        cp.dot11BssType = dot11_BSS_type_infrastructure;
        {
            std::lock_guard<std::mutex> lk(m);
            connecting = profile;                         // before WlanConnect: the result may come back at once
            connect_deadline = Clock::now() + std::chrono::seconds(30);
        }
        const DWORD e = WlanConnect(h, &guid, &cp, nullptr);
        if (e != ERROR_SUCCESS)
        {
            std::lock_guard<std::mutex> lk(m);
            connecting.clear();
            last_error = what + Win32Text(e) + L".";
        }
    }

    void DoDisconnect()
    {
        Snapshot tmp;
        if (!PickInterface(tmp))
        {
            SetError(L"Couldn't disconnect: no Wi-Fi adapter was found.");
            return;
        }
        const DWORD e = WlanDisconnect(h, &guid, nullptr);
        if (e != ERROR_SUCCESS)
            SetError(L"Couldn't disconnect: " + Win32Text(e) + L".");
    }

    void DoForget(const std::wstring& profile)
    {
        Snapshot tmp;
        if (!PickInterface(tmp))
        {
            SetError(L"Couldn't forget " + profile + L": no Wi-Fi adapter was found.");
            return;
        }
        const DWORD e = WlanDeleteProfile(h, &guid, profile.c_str(), nullptr);
        if (e != ERROR_SUCCESS)
            SetError(L"Couldn't forget " + profile + L": " + Win32Text(e) + L".");
        std::lock_guard<std::mutex> lk(m);
        profiles_dirty = true;
    }

    void DoScan()
    {
        Snapshot tmp;
        if (!PickInterface(tmp))
            return;
        const DWORD e = WlanScan(h, &guid, nullptr, nullptr, nullptr);
        last_scan = Clock::now();
        scanned_once = true;
        if (e != ERROR_SUCCESS && e != ERROR_NDIS_DOT11_POWER_STATE_INVALID)
            SetError(L"Couldn't scan for networks: " + Win32Text(e) + L".");
    }
};

// ==================================================================== CWifi

CWifi& CWifi::Instance()
{
    static CWifi instance;
    return instance;
}

CWifi::CWifi() : m_impl(new Impl) {}

CWifi::~CWifi()
{
    m_impl->Stop();
    delete m_impl;
}

void CWifi::Start() { m_impl->Start(); }
void CWifi::Stop() { m_impl->Stop(); }

void CWifi::SetFastPolling(bool fast)
{
    std::lock_guard<std::mutex> lk(m_impl->m);
    if (m_impl->fast == fast)
        return;
    m_impl->fast = fast;
    m_impl->wake = true;
    m_impl->cv.notify_all();
}

Snapshot CWifi::Get() const
{
    std::lock_guard<std::mutex> lk(m_impl->m);
    return m_impl->snap;
}

uint64_t CWifi::GetVersion() const
{
    std::lock_guard<std::mutex> lk(m_impl->m);
    return m_impl->snap.version;
}

void CWifi::SetRadio(bool on) { m_impl->Enqueue([this, on] { m_impl->DoSetRadio(on); }); }
void CWifi::Connect(const std::wstring& profile) { m_impl->Enqueue([this, profile] { m_impl->DoConnect(profile); }); }
void CWifi::Disconnect() { m_impl->Enqueue([this] { m_impl->DoDisconnect(); }); }
void CWifi::Forget(const std::wstring& profile) { m_impl->Enqueue([this, profile] { m_impl->DoForget(profile); }); }
void CWifi::ScanNow() { m_impl->Enqueue([this] { m_impl->DoScan(); }); }

void CWifi::SetForTest(const Snapshot& snapshot)
{
    std::lock_guard<std::mutex> lk(m_impl->m);
    const uint64_t old = m_impl->snap.version;
    m_impl->test_mode = true;
    m_impl->snap = snapshot;
    if (m_impl->snap.version <= old)
        m_impl->snap.version = old + 1;
}
}
