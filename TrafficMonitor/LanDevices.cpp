// LanDevices.cpp: the devices on the local network (IPv4 neighbour table, names, makers) and the opt-in ping scan.
// The Mobile hotspot part lives in LanHotspotWinRT.cpp (C++/WinRT); it is called only from the hotspot thread here.
//
// Threads (all owned here, joined by Stop):
//   poll     - reads the routing/neighbour tables every 5 s (fast) / 60 s (slow); sends nothing on the network
//   names    - reverse DNS, NetBIOS node status and mDNS PTR lookups for new IPs (cached 10 min)
//   hotspot  - WinRT queries and Start/StopTethering (multi-threaded apartment on this thread only)
//   scan     - only after StartScan: one ICMP echo to every host of the subnet (max /24), 32 at a time
// Built without the precompiled header and without MFC.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <icmpapi.h>
#include <windns.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

#include "LanDevices.h"

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "dnsapi.lib")

namespace Lan::detail
{
    // LanHotspotWinRT.cpp
    void HotspotThreadInit();
    void HotspotThreadUninit();
    void HotspotQuery(Hotspot& out, bool with_clients);
    bool HotspotSet(bool on, const std::atomic<bool>& stop, std::wstring& error);
}

namespace Lan
{
namespace
{
    using Clock = std::chrono::steady_clock;

    int64_t NowFileTime()
    {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        return (static_cast<int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    }

    // IPv4 in host byte order <-> text
    std::wstring IpText(uint32_t ip)
    {
        wchar_t buf[20];
        swprintf_s(buf, L"%u.%u.%u.%u", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
        return buf;
    }

    uint32_t HostOrder(const IN_ADDR& a) { return ntohl(a.S_un.S_addr); }

    std::wstring MacText(const UCHAR* mac, ULONG len)
    {
        std::wstring s;
        wchar_t buf[4];
        for (ULONG i = 0; i < len; i++)
        {
            swprintf_s(buf, i ? L":%02x" : L"%02x", mac[i]);
            s += buf;
        }
        return s;
    }

    std::wstring Lower(std::wstring s)
    {
        for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
        return s;
    }

    // ---------------------------------------------------------------------------------------------
    // MAC prefix (OUI) -> maker. Only prefixes registered to these makers in the IEEE registry.
    struct Oui { uint32_t prefix; const wchar_t* vendor; };
    const Oui kOuis[] = {
        // Raspberry Pi
        { 0xB827EB, L"Raspberry Pi" }, { 0xDCA632, L"Raspberry Pi" }, { 0xE45F01, L"Raspberry Pi" },
        { 0xD83ADD, L"Raspberry Pi" }, { 0x2CCF67, L"Raspberry Pi" }, { 0x28CDC1, L"Raspberry Pi" },
        // TP-Link
        { 0xB04E26, L"TP-Link" }, { 0x50C7BF, L"TP-Link" }, { 0x14CC20, L"TP-Link" }, { 0x60E327, L"TP-Link" },
        { 0x98DAC4, L"TP-Link" }, { 0xC04A00, L"TP-Link" }, { 0xF4F26D, L"TP-Link" }, { 0xEC086B, L"TP-Link" },
        { 0xA42BB0, L"TP-Link" }, { 0x18D6C7, L"TP-Link" }, { 0x30B5C2, L"TP-Link" }, { 0x647002, L"TP-Link" },
        { 0x10FEED, L"TP-Link" }, { 0x54C80F, L"TP-Link" }, { 0xE8DE27, L"TP-Link" }, { 0xF81A67, L"TP-Link" },
        { 0x90F652, L"TP-Link" }, { 0xC46E1F, L"TP-Link" }, { 0x0C8063, L"TP-Link" }, { 0x50D4F7, L"TP-Link" },
        { 0xAC84C6, L"TP-Link" }, { 0x74DA88, L"TP-Link" }, { 0x3C846A, L"TP-Link" },
        // Netgear
        { 0x00095B, L"Netgear" }, { 0x00146C, L"Netgear" }, { 0x001B2F, L"Netgear" }, { 0x001E2A, L"Netgear" },
        { 0x001F33, L"Netgear" }, { 0x00223F, L"Netgear" }, { 0x0024B2, L"Netgear" }, { 0x0026F2, L"Netgear" },
        { 0x204E7F, L"Netgear" }, { 0x28C68E, L"Netgear" }, { 0x2CB05D, L"Netgear" }, { 0x30469A, L"Netgear" },
        { 0x4494FC, L"Netgear" }, { 0x841B5E, L"Netgear" }, { 0xA040A0, L"Netgear" }, { 0xC40415, L"Netgear" },
        { 0xE0469A, L"Netgear" }, { 0x9CD36D, L"Netgear" },
        // ASUS
        { 0x000C6E, L"ASUS" }, { 0x00112F, L"ASUS" }, { 0x0015F2, L"ASUS" }, { 0x001731, L"ASUS" },
        { 0x001A92, L"ASUS" }, { 0x001D60, L"ASUS" }, { 0x001E8C, L"ASUS" }, { 0x002215, L"ASUS" },
        { 0x002354, L"ASUS" }, { 0x00248C, L"ASUS" }, { 0x002618, L"ASUS" }, { 0x04D4C4, L"ASUS" },
        { 0x08606E, L"ASUS" }, { 0x10BF48, L"ASUS" }, { 0x14DAE9, L"ASUS" }, { 0x2C56DC, L"ASUS" },
        { 0x305A3A, L"ASUS" }, { 0x38D547, L"ASUS" }, { 0x50465D, L"ASUS" }, { 0xAC220B, L"ASUS" },
        { 0xBCEE7B, L"ASUS" }, { 0xF46D04, L"ASUS" },
        // D-Link
        { 0x00055D, L"D-Link" }, { 0x000D88, L"D-Link" }, { 0x000F3D, L"D-Link" }, { 0x001195, L"D-Link" },
        { 0x001346, L"D-Link" }, { 0x0015E9, L"D-Link" }, { 0x00179A, L"D-Link" }, { 0x00195B, L"D-Link" },
        { 0x001B11, L"D-Link" }, { 0x001CF0, L"D-Link" }, { 0x001E58, L"D-Link" }, { 0x002191, L"D-Link" },
        { 0x0022B0, L"D-Link" }, { 0x002401, L"D-Link" }, { 0x1C7EE5, L"D-Link" }, { 0x28107B, L"D-Link" },
        { 0x84C9B2, L"D-Link" }, { 0xC8BE19, L"D-Link" },
        // Huawei
        { 0x00E0FC, L"Huawei" }, { 0x001882, L"Huawei" }, { 0x001E10, L"Huawei" }, { 0x00259E, L"Huawei" },
        { 0x286ED4, L"Huawei" }, { 0x70723C, L"Huawei" }, { 0xACE215, L"Huawei" }, { 0xE0247F, L"Huawei" },
        { 0x00464B, L"Huawei" },
        // Xiaomi
        { 0x640980, L"Xiaomi" }, { 0x286C07, L"Xiaomi" }, { 0x34CE00, L"Xiaomi" }, { 0x508F4C, L"Xiaomi" },
        { 0x584498, L"Xiaomi" }, { 0x64B473, L"Xiaomi" }, { 0x742344, L"Xiaomi" }, { 0x8CBEBE, L"Xiaomi" },
        { 0x98FAE3, L"Xiaomi" }, { 0xF8A45F, L"Xiaomi" }, { 0x9C99A0, L"Xiaomi" }, { 0xACF7F3, L"Xiaomi" },
        { 0xD4970B, L"Xiaomi" }, { 0xF0B429, L"Xiaomi" }, { 0x04CF8C, L"Xiaomi" }, { 0x7C49EB, L"Xiaomi" },
        // Samsung
        { 0x001632, L"Samsung" }, { 0x0012FB, L"Samsung" }, { 0x001599, L"Samsung" }, { 0x002119, L"Samsung" },
        { 0x002637, L"Samsung" }, { 0x5C0A5B, L"Samsung" }, { 0x8C7712, L"Samsung" }, { 0x94350A, L"Samsung" },
        { 0xBC72B1, L"Samsung" }, { 0xF025B7, L"Samsung" }, { 0x78521A, L"Samsung" }, { 0xE8508B, L"Samsung" },
        { 0x3423BA, L"Samsung" }, { 0xCC07AB, L"Samsung" }, { 0x8425DB, L"Samsung" }, { 0x38AA3C, L"Samsung" },
        // Apple
        { 0x000393, L"Apple" }, { 0x000A95, L"Apple" }, { 0x0017F2, L"Apple" }, { 0x001B63, L"Apple" },
        { 0x001EC2, L"Apple" }, { 0x002500, L"Apple" }, { 0x3C0754, L"Apple" }, { 0x28CFE9, L"Apple" },
        { 0xA45E60, L"Apple" }, { 0xF01898, L"Apple" }, { 0xACBC32, L"Apple" }, { 0x8C8590, L"Apple" },
        { 0x9801A7, L"Apple" }, { 0xF099BF, L"Apple" }, { 0x705681, L"Apple" }, { 0x8866A5, L"Apple" },
        { 0xD023DB, L"Apple" }, { 0x7CD1C3, L"Apple" }, { 0x406C8F, L"Apple" }, { 0xF40F24, L"Apple" },
        { 0xBC52B7, L"Apple" }, { 0xA8667F, L"Apple" }, { 0xDCA904, L"Apple" },
        // Google
        { 0x3C5AB4, L"Google" }, { 0xF4F5D8, L"Google" }, { 0xF4F5E8, L"Google" }, { 0x546009, L"Google" },
        { 0x1CF29A, L"Google" }, { 0x20DFB9, L"Google" }, { 0x48D6D5, L"Google" }, { 0x18B430, L"Google Nest" },
        // Amazon
        { 0x74C246, L"Amazon" }, { 0x44650D, L"Amazon" }, { 0xF0272D, L"Amazon" }, { 0x0C47C9, L"Amazon" },
        { 0x6837E9, L"Amazon" }, { 0xFC65DE, L"Amazon" }, { 0x84D6D0, L"Amazon" }, { 0x40B4CD, L"Amazon" },
        { 0x50F5DA, L"Amazon" }, { 0x38F73D, L"Amazon" }, { 0x6854FD, L"Amazon" }, { 0xA002DC, L"Amazon" },
        // Intel
        { 0x001B21, L"Intel" }, { 0x001517, L"Intel" }, { 0xA0369F, L"Intel" }, { 0x3CA9F4, L"Intel" },
        { 0x8086F2, L"Intel" }, { 0xF894C2, L"Intel" }, { 0x3413E8, L"Intel" }, { 0x7C5CF8, L"Intel" },
        { 0x001E67, L"Intel" }, { 0x001F3B, L"Intel" },
        // Realtek, MediaTek / Ralink
        { 0x00E04C, L"Realtek" }, { 0x000CE7, L"MediaTek" }, { 0x000C43, L"MediaTek (Ralink)" },
        // Hon Hai / Foxconn
        { 0x90CDB6, L"Hon Hai (Foxconn)" }, { 0x00016C, L"Hon Hai (Foxconn)" }, { 0x0016CF, L"Hon Hai (Foxconn)" },
        { 0x002268, L"Hon Hai (Foxconn)" }, { 0x00265E, L"Hon Hai (Foxconn)" },
        // LG
        { 0x001C62, L"LG" }, { 0x001E75, L"LG" }, { 0x001F6B, L"LG" }, { 0x001FE3, L"LG" }, { 0x0021FB, L"LG" },
        { 0x0022A9, L"LG" }, { 0x002483, L"LG" }, { 0x0025E5, L"LG" }, { 0x0026E2, L"LG" }, { 0x00AA70, L"LG" },
        { 0x10683F, L"LG" }, { 0x388C50, L"LG" }, { 0x40B0FA, L"LG" }, { 0x58A2B5, L"LG" }, { 0x64995D, L"LG" },
        { 0x6CD68A, L"LG" }, { 0x785DC8, L"LG" }, { 0x88C9D0, L"LG" }, { 0xA816B2, L"LG" }, { 0xBCF5AC, L"LG" },
        { 0xC4366C, L"LG" }, { 0xCC2D8C, L"LG" }, { 0xE85B5B, L"LG" }, { 0xF80CF3, L"LG" },
        // Sony (incl. PlayStation)
        { 0x00014A, L"Sony" }, { 0x0013A9, L"Sony" }, { 0x001963, L"Sony" }, { 0x001A80, L"Sony" },
        { 0x001DBA, L"Sony" }, { 0x0024BE, L"Sony" }, { 0x30F9ED, L"Sony" }, { 0x544249, L"Sony" },
        { 0x78843C, L"Sony" }, { 0xAC9B0A, L"Sony" }, { 0xFCF152, L"Sony" }, { 0x00041F, L"Sony" },
        { 0x001315, L"Sony" }, { 0x0015C1, L"Sony" }, { 0x0019C5, L"Sony" }, { 0x001D0D, L"Sony" },
        { 0x001FA7, L"Sony" }, { 0x00248D, L"Sony" }, { 0x280DFC, L"Sony" }, { 0x709E29, L"Sony" },
        { 0xF8461C, L"Sony" }, { 0x00D9D1, L"Sony" }, { 0xBC60A7, L"Sony" },
        // Espressif (ESP8266/ESP32 smart-home gadgets)
        { 0x240AC4, L"Espressif" }, { 0x246F28, L"Espressif" }, { 0x30AEA4, L"Espressif" }, { 0x3C71BF, L"Espressif" },
        { 0x5CCF7F, L"Espressif" }, { 0x600194, L"Espressif" }, { 0x840D8E, L"Espressif" }, { 0x84F3EB, L"Espressif" },
        { 0xA020A6, L"Espressif" }, { 0xA4CF12, L"Espressif" }, { 0xBCDDC2, L"Espressif" }, { 0xC44F33, L"Espressif" },
        { 0xCC50E3, L"Espressif" }, { 0xDC4F22, L"Espressif" }, { 0xECFABC, L"Espressif" }, { 0x18FE34, L"Espressif" },
        { 0x2C3AE8, L"Espressif" }, { 0x68C63A, L"Espressif" }, { 0x807D3A, L"Espressif" }, { 0x8CAAB5, L"Espressif" },
        { 0x94B97E, L"Espressif" }, { 0xAC67B2, L"Espressif" }, { 0xB4E62D, L"Espressif" }, { 0xC82B96, L"Espressif" },
        { 0xE8DB84, L"Espressif" }, { 0x7C9EBD, L"Espressif" }, { 0x2462AB, L"Espressif" }, { 0x083AF2, L"Espressif" },
        // HP
        { 0x0001E6, L"HP" }, { 0x000BCD, L"HP" }, { 0x000E7F, L"HP" }, { 0x001083, L"HP" }, { 0x00110A, L"HP" },
        { 0x001279, L"HP" }, { 0x001321, L"HP" }, { 0x001438, L"HP" }, { 0x001560, L"HP" }, { 0x001635, L"HP" },
        { 0x001708, L"HP" }, { 0x0018FE, L"HP" }, { 0x0019BB, L"HP" }, { 0x001A4B, L"HP" }, { 0x001B78, L"HP" },
        { 0x001CC4, L"HP" }, { 0x001E0B, L"HP" }, { 0x001F29, L"HP" }, { 0x00215A, L"HP" }, { 0x002264, L"HP" },
        { 0x00237D, L"HP" }, { 0x002481, L"HP" }, { 0x0025B3, L"HP" }, { 0x002655, L"HP" }, { 0x3CD92B, L"HP" },
        { 0x9C8E99, L"HP" }, { 0xA0D3C1, L"HP" }, { 0xB499BA, L"HP" }, { 0xD48564, L"HP" },
        // Printers
        { 0x000085, L"Canon" }, { 0x001E8F, L"Canon" }, { 0x180CAC, L"Canon" }, { 0x2C9EFC, L"Canon" },
        { 0x60128B, L"Canon" }, { 0x888717, L"Canon" }, { 0xF48139, L"Canon" },
        { 0x000048, L"Epson" }, { 0x0026AB, L"Epson" }, { 0x64EB8C, L"Epson" }, { 0x9CAED3, L"Epson" },
        { 0xA4EE57, L"Epson" }, { 0xAC1826, L"Epson" }, { 0xB0E892, L"Epson" },
        { 0x008077, L"Brother" }, { 0x001BA9, L"Brother" }, { 0x30055C, L"Brother" }, { 0x3C2AF4, L"Brother" },
        // Ubiquiti
        { 0x00156D, L"Ubiquiti" }, { 0x002722, L"Ubiquiti" }, { 0x0418D6, L"Ubiquiti" }, { 0x18E829, L"Ubiquiti" },
        { 0x24A43C, L"Ubiquiti" }, { 0x44D9E7, L"Ubiquiti" }, { 0x687251, L"Ubiquiti" }, { 0x7483C2, L"Ubiquiti" },
        { 0x788A20, L"Ubiquiti" }, { 0x802AA8, L"Ubiquiti" }, { 0xB4FBE4, L"Ubiquiti" }, { 0xDC9FDB, L"Ubiquiti" },
        { 0xE063DA, L"Ubiquiti" }, { 0xF09FC2, L"Ubiquiti" }, { 0xFCECDA, L"Ubiquiti" }, { 0x245A4C, L"Ubiquiti" },
        // MikroTik
        { 0x000C42, L"MikroTik" }, { 0x4C5E0C, L"MikroTik" }, { 0x64D154, L"MikroTik" }, { 0x6C3B6B, L"MikroTik" },
        { 0x744D28, L"MikroTik" }, { 0xB869F4, L"MikroTik" }, { 0xCC2DE0, L"MikroTik" }, { 0xD4CA6D, L"MikroTik" },
        { 0xE48D8C, L"MikroTik" }, { 0x18FD74, L"MikroTik" }, { 0x2CC81B, L"MikroTik" }, { 0x488F5A, L"MikroTik" },
        { 0xDC2C6E, L"MikroTik" }, { 0xC4AD34, L"MikroTik" },
        // Cisco / Linksys
        { 0x00000C, L"Cisco" }, { 0x001AA1, L"Cisco" }, { 0x002304, L"Cisco" }, { 0x002497, L"Cisco" },
        { 0x00260B, L"Cisco" }, { 0x004096, L"Cisco" },
        { 0x001839, L"Linksys" }, { 0x001A70, L"Linksys" }, { 0x001C10, L"Linksys" }, { 0x001D7E, L"Linksys" },
        { 0x001EE5, L"Linksys" }, { 0x002129, L"Linksys" }, { 0x00226B, L"Linksys" }, { 0x002369, L"Linksys" },
        { 0x00259C, L"Linksys" }, { 0xC0C1C0, L"Linksys" },
        // NAS
        { 0x001132, L"Synology" }, { 0x9009D0, L"Synology" }, { 0x00089B, L"QNAP" }, { 0x245EBE, L"QNAP" },
        // Roku
        { 0xB0A737, L"Roku" }, { 0xDC3A5E, L"Roku" }, { 0xCC6DA0, L"Roku" }, { 0x080581, L"Roku" },
        { 0xAC3A7A, L"Roku" }, { 0xB83E59, L"Roku" }, { 0xD83134, L"Roku" }, { 0x105932, L"Roku" },
        { 0x84EAED, L"Roku" }, { 0xC83A6B, L"Roku" },
        // Nintendo
        { 0x0009BF, L"Nintendo" }, { 0x001656, L"Nintendo" }, { 0x0017AB, L"Nintendo" }, { 0x00191D, L"Nintendo" },
        { 0x0019FD, L"Nintendo" }, { 0x001AE9, L"Nintendo" }, { 0x001B7A, L"Nintendo" }, { 0x001BEA, L"Nintendo" },
        { 0x001CBE, L"Nintendo" }, { 0x001DBC, L"Nintendo" }, { 0x001E35, L"Nintendo" }, { 0x001F32, L"Nintendo" },
        { 0x0022AA, L"Nintendo" }, { 0x002331, L"Nintendo" }, { 0x0024F3, L"Nintendo" }, { 0x002709, L"Nintendo" },
        { 0x34AF2C, L"Nintendo" }, { 0x40F407, L"Nintendo" }, { 0x58BDA3, L"Nintendo" }, { 0x7CBB8A, L"Nintendo" },
        { 0x8CCDE8, L"Nintendo" }, { 0x98B6E9, L"Nintendo" }, { 0x9CE635, L"Nintendo" }, { 0xA438CC, L"Nintendo" },
        { 0xB8AE6E, L"Nintendo" }, { 0xCCFB65, L"Nintendo" }, { 0xDC68EB, L"Nintendo" }, { 0xE00C7F, L"Nintendo" },
        { 0xE84ECE, L"Nintendo" }, { 0x0403D6, L"Nintendo" },
        // Microsoft (incl. Xbox, Surface, Hyper-V virtual NICs)
        { 0x0003FF, L"Microsoft" }, { 0x000D3A, L"Microsoft" }, { 0x00125A, L"Microsoft" }, { 0x00155D, L"Microsoft" },
        { 0x0017FA, L"Microsoft" }, { 0x001DD8, L"Microsoft" }, { 0x002248, L"Microsoft" }, { 0x0050F2, L"Microsoft" },
        { 0x281878, L"Microsoft" }, { 0x3059B7, L"Microsoft" }, { 0x501AC5, L"Microsoft" }, { 0x5882A8, L"Microsoft" },
        { 0x6045BD, L"Microsoft" }, { 0x7C1E52, L"Microsoft" }, { 0x985FD3, L"Microsoft" }, { 0xC83F26, L"Microsoft" },
        { 0xDCB4C4, L"Microsoft" }, { 0x7CED8D, L"Microsoft" },
        // OnePlus
        { 0x94652D, L"OnePlus" }, { 0xC0EEFB, L"OnePlus" }, { 0x64A2F9, L"OnePlus" },
        // Tenda
        { 0xC83A35, L"Tenda" }, { 0x502B73, L"Tenda" }, { 0xD83214, L"Tenda" }, { 0x0495E6, L"Tenda" },
        // Zyxel
        { 0x001349, L"Zyxel" }, { 0x0019CB, L"Zyxel" }, { 0x0023F8, L"Zyxel" }, { 0x00A0C5, L"Zyxel" },
        { 0x404A03, L"Zyxel" }, { 0x5CF4AB, L"Zyxel" }, { 0xB0B2DC, L"Zyxel" }, { 0xCC5D4E, L"Zyxel" },
        { 0xE4186B, L"Zyxel" }, { 0xFCF528, L"Zyxel" },
        // Dell
        { 0x001422, L"Dell" }, { 0x001AA0, L"Dell" }, { 0x002170, L"Dell" }, { 0x0024E8, L"Dell" },
        { 0x14FEB5, L"Dell" }, { 0x180373, L"Dell" }, { 0x18A99B, L"Dell" }, { 0x24B6FD, L"Dell" },
        { 0x3417EB, L"Dell" }, { 0x5C260A, L"Dell" }, { 0x74867A, L"Dell" }, { 0x782BCB, L"Dell" },
        { 0x848F69, L"Dell" }, { 0xA4BADB, L"Dell" }, { 0xB82A72, L"Dell" }, { 0xB8CA3A, L"Dell" },
        { 0xBC305B, L"Dell" }, { 0xD4AE52, L"Dell" }, { 0xD4BED9, L"Dell" }, { 0xF01FAF, L"Dell" },
        { 0xF8B156, L"Dell" }, { 0xF8DB88, L"Dell" }, { 0x00065B, L"Dell" }, { 0x000874, L"Dell" },
        // Virtual machines
        { 0x005056, L"VMware" }, { 0x000C29, L"VMware" }, { 0x000569, L"VMware" }, { 0x080027, L"VirtualBox" },
    };

    std::wstring VendorOf(const UCHAR* mac, ULONG len)
    {
        if (len < 3) return {};
        uint32_t p = (static_cast<uint32_t>(mac[0]) << 16) | (static_cast<uint32_t>(mac[1]) << 8) | mac[2];
        for (const Oui& o : kOuis)
            if (o.prefix == p) return o.vendor;
        return {};
    }

    bool Contains(const std::wstring& hay, const wchar_t* needle) { return hay.find(needle) != std::wstring::npos; }

    Kind GuessKind(const Device& d)
    {
        if (d.self) return Kind::ThisPC;
        if (d.gateway) return Kind::Router;
        const std::wstring n = Lower(d.name);
        const std::wstring host = n.substr(0, n.find(L'.'));
        const std::wstring& v = d.vendor;
        if (!n.empty())
        {
            if (Contains(n, L"iphone") || Contains(n, L"ipad") || Contains(n, L"galaxy") || Contains(n, L"pixel")
                || Contains(n, L"android") || Contains(n, L"phone") || Contains(n, L"oneplus") || Contains(n, L"redmi"))
                return Kind::Phone;
            if (Contains(n, L"printer") || Contains(n, L"laserjet") || Contains(n, L"officejet") || Contains(n, L"deskjet")
                || Contains(n, L"envy") || Contains(n, L"epson") || Contains(n, L"canon") || Contains(n, L"brother")
                || Contains(n, L"mfc-") || Contains(n, L"npi"))
                return Kind::Printer;
            if (Contains(n, L"roku") || Contains(n, L"bravia") || Contains(n, L"webos") || Contains(n, L"chromecast")
                || Contains(n, L"firetv") || Contains(n, L"fire-tv") || Contains(n, L"smarttv") || Contains(n, L"-tv")
                || host == L"tv" || Contains(n, L"appletv") || Contains(n, L"apple-tv"))
                return Kind::TV;
            if (host == L"pi" || Contains(n, L"raspberry") || Contains(n, L"nas") || Contains(n, L"diskstation")
                || Contains(n, L"synology") || Contains(n, L"qnap") || Contains(n, L"server"))
                return Kind::Server;
            if (Contains(n, L"desktop-") || Contains(n, L"laptop-") || Contains(n, L"macbook") || Contains(n, L"imac")
                || Contains(n, L"-pc") || Contains(n, L"thinkpad"))
                return Kind::Computer;
        }
        if (v == L"Raspberry Pi" || v == L"Synology" || v == L"QNAP") return Kind::Server;
        if (v == L"Canon" || v == L"Epson" || v == L"Brother") return Kind::Printer;
        if (v == L"Roku") return Kind::TV;
        if (v == L"Intel" || v == L"Dell" || v == L"VMware" || v == L"VirtualBox") return Kind::Computer;
        if (d.random_mac) return Kind::Phone;
        return Kind::Unknown;
    }

    bool SameDevice(const Device& a, const Device& b)
    {
        return a.ip == b.ip && a.mac == b.mac && a.name == b.name && a.vendor == b.vendor && a.kind == b.kind
            && a.self == b.self && a.gateway == b.gateway && a.random_mac == b.random_mac && a.last_seen == b.last_seen;
    }

    bool SameHotspot(const Hotspot& a, const Hotspot& b)
    {
        if (a.supported != b.supported || a.on != b.on || a.ssid != b.ssid || a.max_clients != b.max_clients
            || a.note != b.note || a.clients.size() != b.clients.size())
            return false;
        for (size_t i = 0; i < a.clients.size(); i++)
            if (a.clients[i].mac != b.clients[i].mac || a.clients[i].name != b.clients[i].name) return false;
        return true;
    }

    // ---------------------------------------------------------------------------------------------
    // Name lookups (run on the names thread only)

    struct DnsCtx
    {
        HANDLE done{};
        DNS_QUERY_RESULT result{};
    };

    VOID WINAPI DnsDone(PVOID ctx, PDNS_QUERY_RESULT)
    {
        SetEvent(static_cast<DnsCtx*>(ctx)->done);
    }

    // A PTR query with a timeout that can be abandoned when stop is raised. multicast: mDNS only.
    std::wstring PtrLookup(const std::wstring& arpa, bool multicast, ULONG if_index, int timeout_ms, const std::atomic<bool>& stop)
    {
        auto* ctx = new DnsCtx;
        ctx->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ctx->result.Version = DNS_QUERY_REQUEST_VERSION1;
        DNS_QUERY_REQUEST req{};
        req.Version = DNS_QUERY_REQUEST_VERSION1;
        req.QueryName = arpa.c_str();
        req.QueryType = DNS_TYPE_PTR;
        req.QueryOptions = multicast ? (DNS_QUERY_MULTICAST_ONLY | DNS_QUERY_NO_HOSTS_FILE) : DNS_QUERY_STANDARD;
        req.InterfaceIndex = multicast ? if_index : 0;
        req.pQueryCompletionCallback = DnsDone;
        req.pQueryContext = ctx;
        DNS_QUERY_CANCEL cancel{};
        DNS_STATUS st = DnsQueryEx(&req, &ctx->result, &cancel);
        if (st == DNS_REQUEST_PENDING)
        {
            bool finished = false;
            for (int waited = 0; waited < timeout_ms && !stop.load(); waited += 100)
                if (WaitForSingleObject(ctx->done, 100) == WAIT_OBJECT_0) { finished = true; break; }
            if (!finished)
            {
                DnsCancelQuery(&cancel);
                if (WaitForSingleObject(ctx->done, 2000) != WAIT_OBJECT_0)
                    return {};   // the callback may still come: leave ctx alive (a rare, tiny leak)
            }
            st = ctx->result.QueryStatus;
        }
        std::wstring name;
        if (st == ERROR_SUCCESS)
        {
            for (PDNS_RECORD r = ctx->result.pQueryRecords; r; r = r->pNext)
                if (r->wType == DNS_TYPE_PTR && r->Data.PTR.pNameHost && r->Data.PTR.pNameHost[0])
                {
                    name = r->Data.PTR.pNameHost;
                    break;
                }
        }
        if (ctx->result.pQueryRecords)
            DnsRecordListFree(ctx->result.pQueryRecords, DnsFreeRecordList);
        CloseHandle(ctx->done);
        delete ctx;
        while (!name.empty() && name.back() == L'.') name.pop_back();
        return name;
    }

    // NetBIOS node status (UDP 137): the machine's own unique name (suffix 0x00). Windows PCs, Samba servers.
    std::wstring NetbiosLookup(uint32_t ip, int timeout_ms)
    {
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return {};
        unsigned char q[50] = { 0x4C, 0x41, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 'C', 'K' };
        for (int i = 15; i < 45; i++) q[i] = 'A';
        q[45] = 0x00;                    // end of name
        q[46] = 0x00; q[47] = 0x21;      // NBSTAT
        q[48] = 0x00; q[49] = 0x01;      // IN
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(137);
        to.sin_addr.S_un.S_addr = htonl(ip);
        std::wstring result;
        if (sendto(s, reinterpret_cast<const char*>(q), sizeof(q), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == sizeof(q))
        {
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(s, &fds);
            timeval tv{ timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
            if (select(0, &fds, nullptr, nullptr, &tv) == 1)
            {
                unsigned char r[1024];
                sockaddr_in from{};
                int fromlen = sizeof(from);
                int n = recvfrom(s, reinterpret_cast<char*>(r), sizeof(r), 0, reinterpret_cast<sockaddr*>(&from), &fromlen);
                if (n > 12 && from.sin_addr.S_un.S_addr == to.sin_addr.S_un.S_addr && r[0] == q[0] && r[1] == q[1])
                {
                    int p = 12;
                    while (p < n && r[p] != 0)   // the echoed name: labels or a pointer
                    {
                        if ((r[p] & 0xC0) == 0xC0) { p += 1; break; }
                        p += r[p] + 1;
                    }
                    p += 1 + 10;                 // terminator, type, class, ttl, rdlength
                    if (p < n)
                    {
                        int count = r[p++];
                        for (int i = 0; i < count && p + 18 <= n; i++, p += 18)
                        {
                            unsigned char suffix = r[p + 15];
                            bool group = (r[p + 16] & 0x80) != 0;
                            if (suffix == 0x00 && !group)
                            {
                                std::string nm(reinterpret_cast<const char*>(r + p), 15);
                                while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\0')) nm.pop_back();
                                for (char c : nm) result += static_cast<wchar_t>(static_cast<unsigned char>(c));
                                break;
                            }
                        }
                    }
                }
            }
        }
        closesocket(s);
        return result;
    }
}

// =================================================================================================

struct CLanDevices::Impl
{
    mutable std::mutex mtx;                 // guards everything below except the atomics
    std::condition_variable cv_poll, cv_names, cv_hotspot;
    std::atomic<bool> stop{ false };
    bool started{};
    bool fast{};
    bool poll_now{}, hotspot_now{};
    int hotspot_request{ -1 };              // -1 none, 0 off, 1 on
    bool scan_requested{};
    std::thread poll_thread, names_thread, hotspot_thread, scan_thread;

    Snapshot snap;
    bool test_mode{};
    Snapshot test_snap;

    // network facts from the last poll
    ULONG if_index{};
    uint32_t self_ip{}, gateway_ip{}, mask{};
    int prefix{};

    std::unordered_map<std::wstring, int64_t> last_reachable;     // ip -> FILETIME
    struct NameEntry { std::wstring name; Clock::time_point when; };
    std::unordered_map<std::wstring, NameEntry> names;
    std::deque<uint32_t> name_queue;
    std::set<uint32_t> name_pending;

    // --- helpers (call with mtx held) -----------------------------------------------------------
    // next carries interface_name/subnet/devices; the rest is taken from the live snapshot.
    void Publish(Snapshot& next, bool net_ok)
    {
        next.scanning = snap.scanning;
        next.scan_done = snap.scan_done;
        next.scan_total = snap.scan_total;
        next.hotspot = snap.hotspot;
        next.busy = snap.busy;
        next.last_error = snap.last_error;
        static const wchar_t* kNoNet = L"No local network connection";
        if (net_ok && next.last_error == kNoNet) next.last_error.clear();
        if (!net_ok && next.last_error.empty()) next.last_error = kNoNet;
        bool changed = next.interface_name != snap.interface_name || next.subnet != snap.subnet
            || next.last_error != snap.last_error || next.devices.size() != snap.devices.size();
        for (size_t i = 0; !changed && i < next.devices.size(); i++)
            changed = !SameDevice(next.devices[i], snap.devices[i]);
        next.version = snap.version + ((changed || snap.version == 0) ? 1 : 0);  //the first read always counts
        snap = std::move(next);
    }

    void Bump() { snap.version++; }

    void ApplyNames(Snapshot& s)
    {
        for (Device& d : s.devices)
        {
            if (d.self) continue;
            auto it = names.find(d.ip);
            if (it != names.end()) d.name = it->second.name;
            d.kind = GuessKind(d);
        }
    }

    // --- poll -----------------------------------------------------------------------------------
    struct NetInfo
    {
        bool ok{};
        ULONG if_index{};
        NET_LUID luid{};
        std::wstring alias;
        std::wstring self_mac;
        UCHAR self_mac_raw[8]{};
        ULONG self_mac_len{};
        uint32_t self_ip{}, gateway_ip{}, mask{};
        int prefix{};
    };

    static NetInfo ReadNet()
    {
        NetInfo ni;
        PMIB_IPFORWARD_TABLE2 routes = nullptr;
        if (GetIpForwardTable2(AF_INET, &routes) != NO_ERROR || !routes) return ni;
        ULONG best_metric = ULONG_MAX;
        for (ULONG i = 0; i < routes->NumEntries; i++)
        {
            const MIB_IPFORWARD_ROW2& r = routes->Table[i];
            if (r.DestinationPrefix.PrefixLength != 0 || r.NextHop.si_family != AF_INET) continue;
            uint32_t hop = HostOrder(r.NextHop.Ipv4.sin_addr);
            if (hop == 0) continue;                       // on-link default (VPN style): not a LAN gateway
            MIB_IPINTERFACE_ROW ifrow{};
            ifrow.Family = AF_INET;
            ifrow.InterfaceLuid = r.InterfaceLuid;
            if (GetIpInterfaceEntry(&ifrow) != NO_ERROR || !ifrow.Connected) continue;
            ULONG metric = r.Metric + ifrow.Metric;
            if (metric < best_metric)
            {
                best_metric = metric;
                ni.if_index = r.InterfaceIndex;
                ni.luid = r.InterfaceLuid;
                ni.gateway_ip = hop;
            }
        }
        FreeMibTable(routes);
        if (!ni.if_index) return ni;

        MIB_IF_ROW2 ifr{};
        ifr.InterfaceLuid = ni.luid;
        if (GetIfEntry2(&ifr) == NO_ERROR)
        {
            ni.alias = ifr.Alias;
            ni.self_mac_len = std::min<ULONG>(ifr.PhysicalAddressLength, 8);
            memcpy(ni.self_mac_raw, ifr.PhysicalAddress, ni.self_mac_len);
            ni.self_mac = MacText(ifr.PhysicalAddress, ni.self_mac_len);
        }

        PMIB_UNICASTIPADDRESS_TABLE addrs = nullptr;
        if (GetUnicastIpAddressTable(AF_INET, &addrs) == NO_ERROR && addrs)
        {
            for (ULONG i = 0; i < addrs->NumEntries; i++)
            {
                const MIB_UNICASTIPADDRESS_ROW& a = addrs->Table[i];
                if (a.InterfaceIndex != ni.if_index) continue;
                uint32_t ip = HostOrder(a.Address.Ipv4.sin_addr);
                int pl = a.OnLinkPrefixLength;
                uint32_t m = pl <= 0 ? 0 : (pl >= 32 ? 0xFFFFFFFFu : ~((1u << (32 - pl)) - 1));
                bool same = (ip & m) == (ni.gateway_ip & m);
                if (!ni.self_ip || (same && (ni.self_ip & ni.mask) != (ni.gateway_ip & ni.mask)))
                {
                    ni.self_ip = ip;
                    ni.mask = m;
                    ni.prefix = pl;
                }
            }
            FreeMibTable(addrs);
        }
        ni.ok = ni.self_ip != 0;
        return ni;
    }

    void PollOnce()
    {
        NetInfo ni = ReadNet();
        const int64_t now = NowFileTime();
        Snapshot next;
        if (ni.ok)
        {
            next.interface_name = ni.alias;
            next.subnet = IpText(ni.self_ip & ni.mask) + L"/" + std::to_wstring(ni.prefix);

            Device self;
            self.ip = IpText(ni.self_ip);
            self.mac = ni.self_mac;
            self.vendor = VendorOf(ni.self_mac_raw, ni.self_mac_len);
            self.self = true;
            self.kind = Kind::ThisPC;
            self.last_seen = now;
            wchar_t host[256];
            DWORD hl = 256;
            if (GetComputerNameExW(ComputerNameDnsHostname, host, &hl)) self.name = host;
            next.devices.push_back(self);

            const uint32_t bcast = ni.self_ip | ~ni.mask;
            PMIB_IPNET_TABLE2 table = nullptr;
            std::vector<Device> others;
            std::lock_guard<std::mutex> lk(mtx);
            if (GetIpNetTable2(AF_INET, &table) == NO_ERROR && table)
            {
                for (ULONG i = 0; i < table->NumEntries; i++)
                {
                    const MIB_IPNET_ROW2& r = table->Table[i];
                    if (r.InterfaceIndex != ni.if_index) continue;
                    uint32_t ip = HostOrder(r.Address.Ipv4.sin_addr);
                    if (ip == ni.self_ip || (ip & ni.mask) != (ni.self_ip & ni.mask)) continue;
                    if (ip == bcast || ip == (ni.self_ip & ni.mask) || (ip >> 28) == 0xE || ip == 0xFFFFFFFFu) continue;
                    if (r.State == NlnsUnreachable || r.State == NlnsIncomplete) continue;
                    ULONG ml = std::min<ULONG>(r.PhysicalAddressLength, 8);
                    bool zero = true, ff = true;
                    for (ULONG k = 0; k < ml; k++)
                    {
                        if (r.PhysicalAddress[k]) zero = false;
                        if (r.PhysicalAddress[k] != 0xFF) ff = false;
                    }
                    if (ml == 0 || zero || ff) continue;
                    if (r.PhysicalAddress[0] & 0x01) continue;      // a multicast MAC

                    Device d;
                    d.ip = IpText(ip);
                    d.mac = MacText(r.PhysicalAddress, ml);
                    d.random_mac = (r.PhysicalAddress[0] & 0x02) != 0;
                    d.vendor = d.random_mac ? std::wstring() : VendorOf(r.PhysicalAddress, ml);
                    d.gateway = ip == ni.gateway_ip;
                    bool seen_now = r.State == NlnsReachable || r.State == NlnsDelay || r.State == NlnsProbe;
                    auto it = last_reachable.find(d.ip);
                    if (seen_now || it == last_reachable.end())
                        last_reachable[d.ip] = now;                 // first sight of a Stale entry: the poll time
                    d.last_seen = last_reachable[d.ip];
                    others.push_back(std::move(d));
                }
                FreeMibTable(table);
            }
            bool have_gw = std::any_of(others.begin(), others.end(), [](const Device& d) { return d.gateway; });
            if (!have_gw && ni.gateway_ip)
            {
                Device g;
                g.ip = IpText(ni.gateway_ip);
                g.gateway = true;
                others.push_back(std::move(g));
            }
            std::sort(others.begin(), others.end(), [](const Device& a, const Device& b) {
                if (a.gateway != b.gateway) return a.gateway;
                IN_ADDR x{}, y{};
                InetPtonW(AF_INET, a.ip.c_str(), &x);
                InetPtonW(AF_INET, b.ip.c_str(), &y);
                return HostOrder(x) < HostOrder(y);
            });
            for (Device& d : others) next.devices.push_back(std::move(d));

            if_index = ni.if_index;
            self_ip = ni.self_ip;
            gateway_ip = ni.gateway_ip;
            mask = ni.mask;
            prefix = ni.prefix;

            // names: queue what is missing or older than 10 min
            const auto tnow = Clock::now();
            for (const Device& d : next.devices)
            {
                if (d.self) continue;
                auto it = names.find(d.ip);
                if (it != names.end() && tnow - it->second.when < std::chrono::minutes(10)) continue;
                IN_ADDR a{};
                InetPtonW(AF_INET, d.ip.c_str(), &a);
                uint32_t ip = HostOrder(a);
                if (name_pending.insert(ip).second) name_queue.push_back(ip);
            }
            if (!name_queue.empty()) cv_names.notify_one();
            ApplyNames(next);
            Publish(next, true);
            return;
        }
        std::lock_guard<std::mutex> lk(mtx);
        if_index = 0;
        self_ip = gateway_ip = mask = 0;
        prefix = 0;
        Publish(next, false);
    }

    void PollThread()
    {
        while (!stop.load())
        {
            PollOnce();
            std::unique_lock<std::mutex> lk(mtx);
            auto wait = fast ? std::chrono::seconds(5) : std::chrono::seconds(60);
            cv_poll.wait_for(lk, wait, [&] { return stop.load() || poll_now; });
            poll_now = false;
        }
    }

    // --- names ----------------------------------------------------------------------------------
    void NamesThread()
    {
        WSADATA wsa{};
        bool wsa_ok = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
        while (!stop.load())
        {
            uint32_t ip = 0;
            ULONG ifx = 0;
            {
                std::unique_lock<std::mutex> lk(mtx);
                cv_names.wait(lk, [&] { return stop.load() || !name_queue.empty(); });
                if (stop.load()) break;
                ip = name_queue.front();
                name_queue.pop_front();
                ifx = if_index;
            }
            wchar_t arpa[40];
            swprintf_s(arpa, L"%u.%u.%u.%u.in-addr.arpa", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, (ip >> 24) & 255);
            std::wstring name = PtrLookup(arpa, false, ifx, 1500, stop);
            if (name.empty() && !stop.load() && wsa_ok) name = NetbiosLookup(ip, 600);
            if (name.empty() && !stop.load()) name = PtrLookup(arpa, true, ifx, 1500, stop);
            if (stop.load()) break;

            std::lock_guard<std::mutex> lk(mtx);
            name_pending.erase(ip);
            const std::wstring key = IpText(ip);
            auto old = names.find(key);
            bool changed = old == names.end() ? !name.empty() : old->second.name != name;
            names[key] = NameEntry{ name, Clock::now() };
            if (changed && !test_mode)
            {
                ApplyNames(snap);
                Bump();
            }
        }
        if (wsa_ok) WSACleanup();
    }

    // --- hotspot --------------------------------------------------------------------------------
    void HotspotThread()
    {
        detail::HotspotThreadInit();
        while (!stop.load())
        {
            int request = -1;
            bool with_clients = false;
            {
                std::lock_guard<std::mutex> lk(mtx);
                request = hotspot_request;
                hotspot_request = -1;
                with_clients = fast;
            }
            if (request >= 0)
            {
                std::wstring err;
                bool ok = detail::HotspotSet(request == 1, stop, err);
                if (stop.load()) break;
                std::lock_guard<std::mutex> lk(mtx);
                snap.busy = hotspot_request >= 0;
                snap.last_error = ok ? std::wstring() : err;
                Bump();
            }
            Hotspot h;
            detail::HotspotQuery(h, with_clients);
            {
                std::lock_guard<std::mutex> lk(mtx);
                if (!SameHotspot(h, snap.hotspot))
                {
                    snap.hotspot = std::move(h);
                    Bump();
                }
            }
            std::unique_lock<std::mutex> lk(mtx);
            auto wait = fast ? std::chrono::seconds(5) : std::chrono::seconds(60);
            cv_hotspot.wait_for(lk, wait, [&] { return stop.load() || hotspot_now || hotspot_request >= 0; });
            hotspot_now = false;
        }
        detail::HotspotThreadUninit();
    }

    // --- scan -----------------------------------------------------------------------------------
    void ScanThread()
    {
        uint32_t base = 0, first = 0, last = 0, me = 0;
        {
            std::lock_guard<std::mutex> lk(mtx);
            me = self_ip;
            if (!me)
            {
                snap.scanning = false;
                scan_requested = false;     // else every later Scan network click is ignored
                snap.last_error = L"No local network connection";
                Bump();
                return;
            }
            if (prefix >= 24 && prefix <= 30)
            {
                base = me & mask;
                first = base + 1;
                last = (base | ~mask) - 1;
            }
            else
            {
                base = me & 0xFFFFFF00u;
                first = base + 1;
                last = base + 254;
            }
        }
        std::vector<uint32_t> targets;
        for (uint32_t ip = first; ip <= last && ip >= first; ip++)
            if (ip != me) targets.push_back(ip);
        {
            std::lock_guard<std::mutex> lk(mtx);
            snap.scan_total = static_cast<int>(targets.size());
            snap.scan_done = 0;
            Bump();
        }
        std::atomic<size_t> next{ 0 };
        std::atomic<int> done{ 0 }, alive{ 0 };
        auto worker = [&] {
            struct Leave { std::atomic<int>& a; ~Leave() { a.fetch_sub(1); } } leave{ alive };
            HANDLE icmp = IcmpCreateFile();
            if (icmp == INVALID_HANDLE_VALUE) return;
            char payload[16] = "CheckIT";
            alignas(8) unsigned char reply[sizeof(ICMP_ECHO_REPLY) + sizeof(payload) + 64];
            size_t i;
            while (!stop.load() && (i = next.fetch_add(1)) < targets.size())
            {
                IcmpSendEcho(icmp, htonl(targets[i]), payload, sizeof(payload), nullptr, reply, sizeof(reply), 400);
                done.fetch_add(1);
            }
            IcmpCloseHandle(icmp);
        };
        std::vector<std::thread> pool;
        const size_t n = std::min<size_t>(32, targets.size());
        alive = static_cast<int>(n);
        for (size_t k = 0; k < n; k++) pool.emplace_back(worker);
        while (!stop.load() && alive.load() > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            std::lock_guard<std::mutex> lk(mtx);
            if (snap.scan_done != done.load())
            {
                snap.scan_done = done.load();
                Bump();
            }
        }
        for (auto& t : pool) t.join();
        std::lock_guard<std::mutex> lk(mtx);
        snap.scanning = false;
        snap.scan_done = done.load();
        scan_requested = false;
        Bump();
        poll_now = true;
        cv_poll.notify_one();
    }
};

// =================================================================================================

CLanDevices& CLanDevices::Instance()
{
    static CLanDevices instance;
    return instance;
}

CLanDevices::CLanDevices() : m_impl(new Impl) {}

CLanDevices::~CLanDevices()
{
    Stop();
    delete m_impl;
}

void CLanDevices::Start()
{
    Impl& m = *m_impl;
    std::lock_guard<std::mutex> lk(m.mtx);
    if (m.started) return;
    m.started = true;
    m.stop = false;
    m.poll_thread = std::thread([&m] { m.PollThread(); });
    m.names_thread = std::thread([&m] { m.NamesThread(); });
    m.hotspot_thread = std::thread([&m] { m.HotspotThread(); });
}

void CLanDevices::Stop()
{
    Impl& m = *m_impl;
    {
        std::lock_guard<std::mutex> lk(m.mtx);
        if (!m.started && !m.scan_thread.joinable()) return;
        m.stop = true;
    }
    m.cv_poll.notify_all();
    m.cv_names.notify_all();
    m.cv_hotspot.notify_all();
    for (std::thread* t : { &m.poll_thread, &m.names_thread, &m.hotspot_thread, &m.scan_thread })
        if (t->joinable()) t->join();
    std::lock_guard<std::mutex> lk(m.mtx);
    m.started = false;
    m.snap.scanning = false;
    m.snap.busy = false;
    m.scan_requested = false;
    m.hotspot_request = -1;
    m.name_queue.clear();
    m.name_pending.clear();
}

void CLanDevices::SetFastPolling(bool fast)
{
    Impl& m = *m_impl;
    bool wake = false;
    {
        std::lock_guard<std::mutex> lk(m.mtx);
        wake = fast && !m.fast;
        m.fast = fast;
        if (wake) m.poll_now = m.hotspot_now = true;
    }
    if (wake)
    {
        m.cv_poll.notify_one();
        m.cv_hotspot.notify_one();
    }
}

Snapshot CLanDevices::Get() const
{
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    return m_impl->test_mode ? m_impl->test_snap : m_impl->snap;
}

uint64_t CLanDevices::GetVersion() const
{
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    return m_impl->test_mode ? m_impl->test_snap.version : m_impl->snap.version;
}

void CLanDevices::StartScan()
{
    Impl& m = *m_impl;
    std::lock_guard<std::mutex> lk(m.mtx);
    if (m.scan_requested || m.stop.load()) return;
    if (m.scan_thread.joinable()) m.scan_thread.join();   // the previous scan has finished (scan_requested is false)
    m.scan_requested = true;
    m.snap.scanning = true;
    m.snap.scan_done = 0;
    m.snap.scan_total = 0;
    m.Bump();
    m.scan_thread = std::thread([&m] { m.ScanThread(); });
}

void CLanDevices::SetHotspot(bool on)
{
    Impl& m = *m_impl;
    {
        std::lock_guard<std::mutex> lk(m.mtx);
        m.hotspot_request = on ? 1 : 0;
        m.snap.busy = true;
        m.Bump();
    }
    m.cv_hotspot.notify_one();
}

void CLanDevices::SetForTest(const Snapshot& snapshot)
{
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->test_mode = true;
    m_impl->test_snap = snapshot;
}
}
