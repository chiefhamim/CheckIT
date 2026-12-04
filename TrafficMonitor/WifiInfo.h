#pragma once
// WifiInfo.h: the Wi-Fi adapter, its connection, nearby networks and saved networks (Native Wifi API, wlanapi), plus
// the actions of the Network flyout's Wi-Fi tab (radio on/off, connect a saved network, disconnect, forget). A
// background thread polls; the UI reads copies (Get). Every change raises the version.
//
// Since Windows 11 24H2 the Native Wifi API hides network names (and BSS lists) from apps unless Location is on:
// location_blocked tells the UI to show its banner.
//
// No MFC here (the file is built without the precompiled header) so the console test can use it as is.
#include <string>
#include <vector>
#include <cstdint>

namespace Wifi
{
    struct Network                      // one access point (BSS) nearby
    {
        std::wstring ssid;              // empty: a hidden network
        std::wstring bssid;             // "7a:20:51:2e:bc:cb"
        int quality{};                  // 0..100 (link quality)
        int rssi{};                     // dBm
        int channel{};
        float band_ghz{};               // 2.4, 5 or 6
        std::wstring security;          // "WPA2-Personal", "WPA3-Personal", "Open"
        std::wstring standard;          // "Wi-Fi 6" (802.11ax), "Wi-Fi 5", "Wi-Fi 4", "Wi-Fi 7"...
        int channel_use{ -1 };          // 0..100 from the BSS Load element; -1: not advertised
        bool connected{};               // the BSS this PC is connected to
        bool saved{};                   // a saved profile has this SSID
    };

    struct Profile                      // a saved network
    {
        std::wstring name;              // profile name (usually the SSID)
        std::wstring ssid;
        bool auto_connect{};
        bool in_range{};                // seen in the last scan
        bool connected{};
        std::wstring security;
    };

    struct Connection
    {
        bool connected{};
        std::wstring ssid, bssid, profile;
        std::wstring security;          // "WPA3-Personal"
        std::wstring standard;          // "Wi-Fi 6 (802.11ax)"
        int quality{};                  // 0..100
        int rssi{};                     // dBm (0: unknown)
        int channel{};
        float band_ghz{};
        int channel_use{ -1 };          // 0..100; -1 unknown
        double rx_mbps{}, tx_mbps{};    // link rates
        std::wstring ipv4;              // the adapter's IPv4 address
    };

    struct SignalSample
    {
        int64_t time{};                 // UTC FILETIME
        int rssi{};                     // dBm
        int quality{};                  // 0..100
    };

    struct Snapshot
    {
        bool present{};                 // a Wi-Fi adapter exists
        std::wstring adapter;           // "MediaTek Wi-Fi 7 MT7925 Wireless LAN Card"
        bool radio_on{};                // software radio state (hardware off also counts as off)
        bool hardware_off{};            // a hardware switch turned it off: the UI cannot switch it on
        bool location_blocked{};        // Windows hides names until Location is on
        Connection connection;
        std::vector<Network> nearby;    // strongest first; one entry per BSS
        std::vector<Profile> saved;
        std::vector<SignalSample> signal;  // the last 10 minutes while connected (one per poll), oldest first
        std::wstring last_error;        // the last failed action, readable; empty: none
        bool busy{};
        uint64_t version{};
    };

    class CWifi
    {
    public:
        static CWifi& Instance();

        void Start();                                   // background polling (idempotent)
        void Stop();                                    // stops and joins (on exit)
        void SetFastPolling(bool fast);                 // flyout open: connection every 2 s, scan every 30 s; else connection every 30 s, no scans

        Snapshot Get() const;
        uint64_t GetVersion() const;

        // Actions (asynchronous)
        void SetRadio(bool on);
        void Connect(const std::wstring& profile);
        void Disconnect();
        void Forget(const std::wstring& profile);
        void ScanNow();

        void SetForTest(const Snapshot& snapshot);      // render / console test

    private:
        CWifi();
        ~CWifi();
        struct Impl;
        Impl* m_impl;
    };
}
