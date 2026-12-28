#pragma once
// LanDevices.h: the devices on this PC's local network and the Windows Mobile hotspot, for the Network flyout's
// Devices tab. Passive by default: the IPv4 neighbour table (devices this PC has talked to or heard), names from
// reverse DNS / mDNS-style host names, the maker from the MAC address prefix. "Scan network" (opt-in) pings every
// address of the subnet once to fill the table. A background thread polls; the UI reads copies (Get).
//
// No MFC here (the file is built without the precompiled header) so the console test can use it as is.
#include <string>
#include <vector>
#include <cstdint>

namespace Lan
{
    enum class Kind { ThisPC, Router, Computer, Phone, Printer, TV, Server, Unknown };

    struct Device
    {
        std::wstring ip;                // "192.168.1.30"
        std::wstring mac;               // "b0:4e:26:0b:42:e0"; empty: unknown
        std::wstring name;              // host name ("raspberrypi.local"); empty: none found
        std::wstring vendor;            // "TP-Link" from the MAC prefix; empty: unknown
        Kind kind{ Kind::Unknown };     // a best guess (gateway, self, vendor, name)
        bool self{};                    // this PC
        bool gateway{};                 // the default gateway
        bool random_mac{};              // a private (locally administered) address: phones and tablets
        int64_t last_seen{};            // UTC FILETIME when the neighbour was last reachable
    };

    struct HotspotClient
    {
        std::wstring mac;
        std::wstring name;              // host name when known
    };

    struct Hotspot
    {
        bool supported{};               // this PC can share a connection (a profile + capable adapter)
        bool on{};
        std::wstring ssid;              // the hotspot's network name
        int max_clients{};
        std::vector<HotspotClient> clients;
        std::wstring note;              // why the hotspot is unavailable ("Turned off by group policy"); empty: none
    };

    struct Snapshot
    {
        std::wstring interface_name;    // "Ethernet"
        std::wstring subnet;            // "192.168.0.0/24"
        std::vector<Device> devices;    // self first, then the gateway, then by IP
        bool scanning{};
        int scan_done{}, scan_total{};  // progress
        Hotspot hotspot;
        std::wstring last_error;
        bool busy{};
        uint64_t version{};
    };

    class CLanDevices
    {
    public:
        static CLanDevices& Instance();

        void Start();                                   // background polling (idempotent)
        void Stop();                                    // stops and joins (on exit)
        void SetFastPolling(bool fast);                 // flyout open: every 5 s; else every 60 s (hotspot clients only on fast)

        Snapshot Get() const;
        uint64_t GetVersion() const;

        void StartScan();                               // opt-in: ping every address of the subnet once (max /24)
        void SetHotspot(bool on);

        void SetForTest(const Snapshot& snapshot);

    private:
        CLanDevices();
        ~CLanDevices();
        struct Impl;
        Impl* m_impl;
    };
}
