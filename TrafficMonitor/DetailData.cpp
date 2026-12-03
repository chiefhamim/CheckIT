// DetailData.cpp: see DetailData.h for the threading rules and the source of every field.
#include "stdafx.h"
#include "DetailData.h"
#include "OpenHardwareMonitor/OpenHardwareMonitorApi.h"
#include "ReadingsLog.h"

// CheckitRings.cpp: the ring model wants the sensor snapshot (its settings page lists the sensor catalog)
bool CheckitRingsSnapshotWanted();
bool CheckitHoverCardSensorsWanted();     //HoverCard.cpp: the tray card shows fan speeds
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <Psapi.h>
#include <Pdh.h>
#include <PdhMsg.h>
#include <dxgi.h>
#include <Wbemidl.h>
#include <atlbase.h>
#include <SetupAPI.h>
#include <cfgmgr32.h>
#include <devpropdef.h>
#include <wlanapi.h>
#include <winioctl.h>
#include <thread>
#include <bitset>
#include <unordered_map>
#include <cwctype>
#include <condition_variable>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "version.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
//wlanapi.dll is loaded on first use (NET flyout open with a Wi-Fi adapter), never linked

// NetAppTracker.cpp (NetAppTracker.h is not included: its headers clash with the OpenHardwareMonitorApi names used here)
std::wstring CheckitShortAppName(const std::wstring& description, const std::wstring& exe_path, const std::wstring& product_name = std::wstring());
void CheckitReadVersionNames(const std::wstring& path, std::wstring& description, std::wstring& product_name);

namespace
{
    ///////////////////////////////////////////////////////////////////////////////////////////////
    // String helpers

    std::wstring Trim(const std::wstring& str)
    {
        const wchar_t* spaces = L" \t\r\n";
        size_t first = str.find_first_not_of(spaces);
        if (first == std::wstring::npos)
            return std::wstring();
        size_t last = str.find_last_not_of(spaces);
        return str.substr(first, last - first + 1);
    }

    std::wstring ToLower(std::wstring str)
    {
        for (auto& ch : str)
            ch = static_cast<wchar_t>(std::towlower(ch));
        return str;
    }

    bool StartsWithNoCase(const std::wstring& str, const wchar_t* prefix)
    {
        size_t len = wcslen(prefix);
        return str.size() >= len && _wcsnicmp(str.c_str(), prefix, len) == 0;
    }

    void ReplaceAll(std::wstring& str, const std::wstring& from, const std::wstring& to)
    {
        if (from.empty())
            return;
        size_t pos = 0;
        while ((pos = str.find(from, pos)) != std::wstring::npos)
        {
            str.replace(pos, from.size(), to);
            pos += to.size();
        }
    }

    std::wstring CollapseSpaces(const std::wstring& str)
    {
        std::wstring result;
        bool space = false;
        for (wchar_t ch : str)
        {
            if (ch == L' ' || ch == L'\t')
            {
                space = true;
                continue;
            }
            if (space && !result.empty())
                result += L' ';
            space = false;
            result += ch;
        }
        return result;
    }

    // "AMD Ryzen 5 9600X 6-Core Processor" -> "AMD Ryzen 5 9600X"
    // "Intel(R) Core(TM) i7-8700 CPU @ 3.20GHz" -> "Intel Core i7-8700"
    std::wstring CleanCpuName(std::wstring name)
    {
        for (const wchar_t* mark : { L"(R)", L"(r)", L"(TM)", L"(tm)", L"(C)" })
            ReplaceAll(name, mark, L"");
        for (const wchar_t* tail : { L" @ ", L" w/ ", L" with " })
        {
            size_t pos = name.find(tail);
            if (pos != std::wstring::npos)
                name.erase(pos);
        }
        size_t pos = name.find(L"-Core Processor");
        if (pos != std::wstring::npos)
        {
            size_t start = pos;
            while (start > 0 && (std::iswdigit(name[start - 1]) || std::iswalpha(name[start - 1])))
                start--;
            name.erase(start);
        }
        name = CollapseSpaces(Trim(name));
        for (const wchar_t* suffix : { L" Processor", L" CPU" })
        {
            size_t len = wcslen(suffix);
            if (name.size() > len && name.compare(name.size() - len, len, suffix) == 0)
                name.erase(name.size() - len);
        }
        return Trim(name);
    }

    // Short vendor name for a board/system manufacturer string
    std::wstring ShortVendorName(const std::wstring& manufacturer)
    {
        static const struct { const wchar_t* match; const wchar_t* name; } VENDORS[] =
        {
            { L"micro-star", L"MSI" }, { L"asustek", L"ASUS" }, { L"gigabyte", L"Gigabyte" }, { L"asrock", L"ASRock" },
            { L"biostar", L"Biostar" }, { L"evga", L"EVGA" }, { L"nzxt", L"NZXT" }, { L"dell", L"Dell" },
            { L"hewlett", L"HP" }, { L"lenovo", L"Lenovo" }, { L"acer", L"Acer" }, { L"intel", L"Intel" },
            { L"supermicro", L"Supermicro" }, { L"microsoft", L"Microsoft" },
        };
        std::wstring lower = ToLower(manufacturer);
        for (const auto& vendor : VENDORS)
        {
            if (lower.find(vendor.match) != std::wstring::npos)
                return vendor.name;
        }
        std::wstring name = Trim(manufacturer);
        for (const wchar_t* suffix : { L" Co., Ltd.", L" Co.,Ltd.", L", Inc.", L" Inc.", L" Corporation", L" Corp.", L" Ltd." })
        {
            size_t len = wcslen(suffix);
            if (name.size() > len && name.compare(name.size() - len, len, suffix) == 0)
                name.erase(name.size() - len);
        }
        return Trim(name);
    }

    std::wstring FormatGiB(unsigned long long bytes)
    {
        double gib = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
        wchar_t buff[32];
        if (std::fabs(gib - std::round(gib)) < 0.05)
            swprintf_s(buff, L"%.0f GB", std::round(gib));
        else
            swprintf_s(buff, L"%.1f GB", gib);
        return buff;
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // Memory module brand

    struct BrandInfo
    {
        std::wstring brand;     // what to show
        std::wstring company;   // to compare a manufacturer with a part-number hint
    };

    // A manufacturer string that does not name anyone: "Unknown", "Undefined", JEDEC hex codes...
    bool IsUselessManufacturer(const std::wstring& manufacturer)
    {
        std::wstring lower = ToLower(Trim(manufacturer));
        if (lower.empty() || lower == L"unknown" || lower == L"undefined" || lower == L"not specified"
            || lower == L"to be filled by o.e.m." || lower.compare(0, 12, L"manufacturer") == 0)
            return true;
        bool hex = true;
        for (wchar_t ch : lower)
        {
            if (!std::iswxdigit(ch) && ch != L'x')
            {
                hex = false;
                break;
            }
        }
        return hex;
    }

    // Normalise a memory manufacturer (WMI, or the start of an LHM DIMM name). Empty if it names nobody.
    BrandInfo MemoryManufacturerBrand(const std::wstring& manufacturer)
    {
        static const struct { const wchar_t* match; const wchar_t* brand; const wchar_t* company; } KNOWN[] =
        {
            { L"team", L"TEAMGROUP", L"teamgroup" }, { L"g.skill", L"G.Skill", L"gskill" }, { L"g skill", L"G.Skill", L"gskill" },
            { L"corsair", L"Corsair", L"corsair" }, { L"kingston", L"Kingston", L"kingston" }, { L"crucial", L"Crucial", L"micron" },
            { L"micron", L"Micron", L"micron" }, { L"samsung", L"Samsung", L"samsung" }, { L"hynix", L"SK hynix", L"skhynix" },
            { L"adata", L"ADATA", L"adata" }, { L"patriot", L"Patriot", L"patriot" }, { L"klevv", L"KLEVV", L"klevv" },
            { L"lexar", L"Lexar", L"lexar" },
        };
        BrandInfo info;
        if (IsUselessManufacturer(manufacturer))
            return info;
        std::wstring lower = ToLower(manufacturer);
        for (const auto& item : KNOWN)
        {
            if (lower.find(item.match) != std::wstring::npos)
            {
                info.brand = item.brand;
                info.company = item.company;
                return info;
            }
        }
        info.brand = ShortVendorName(manufacturer);
        info.company = ToLower(info.brand);
        return info;
    }

    // Brand from the module part number, for modules whose SMBIOS manufacturer is "Unknown".
    BrandInfo MemoryPartNumberBrand(const std::wstring& part_number)
    {
        static const struct { const wchar_t* prefix; const wchar_t* brand; const wchar_t* company; } KNOWN[] =
        {
            { L"UD5-", L"T-FORCE", L"teamgroup" }, { L"FF", L"T-FORCE", L"teamgroup" }, { L"TF", L"T-FORCE", L"teamgroup" },
            { L"TED", L"TEAMGROUP", L"teamgroup" }, { L"F5-", L"G.Skill", L"gskill" }, { L"F4-", L"G.Skill", L"gskill" },
            { L"CMK", L"Corsair", L"corsair" }, { L"CMH", L"Corsair", L"corsair" }, { L"CMT", L"Corsair", L"corsair" },
            { L"CMW", L"Corsair", L"corsair" }, { L"CMP", L"Corsair", L"corsair" }, { L"KF", L"Kingston FURY", L"kingston" },
            { L"KVR", L"Kingston", L"kingston" }, { L"KHX", L"Kingston HyperX", L"kingston" }, { L"CT", L"Crucial", L"micron" },
            { L"BL", L"Crucial Ballistix", L"micron" }, { L"MTC", L"Micron", L"micron" }, { L"HMC", L"SK hynix", L"skhynix" },
            { L"HMA", L"SK hynix", L"skhynix" }, { L"M321", L"Samsung", L"samsung" }, { L"M323", L"Samsung", L"samsung" },
            { L"M378", L"Samsung", L"samsung" }, { L"M425", L"Samsung", L"samsung" }, { L"AX5U", L"ADATA XPG", L"adata" },
            { L"AX4U", L"ADATA XPG", L"adata" }, { L"AD5U", L"ADATA", L"adata" }, { L"AD4U", L"ADATA", L"adata" },
            { L"PVV", L"Patriot Viper", L"patriot" }, { L"PSD", L"Patriot", L"patriot" },
        };
        BrandInfo info;
        std::wstring part = Trim(part_number);
        for (const auto& item : KNOWN)
        {
            if (StartsWithNoCase(part, item.prefix))
            {
                info.brand = item.brand;
                info.company = item.company;
                break;
            }
        }
        return info;
    }

    const wchar_t* SmbiosMemoryTypeName(int type)
    {
        switch (type)
        {
        case 20: return L"DDR";
        case 21: return L"DDR2";
        case 24: return L"DDR3";
        case 26: return L"DDR4";
        case 27: return L"LPDDR";
        case 28: return L"LPDDR2";
        case 29: return L"LPDDR3";
        case 30: return L"LPDDR4";
        case 34: return L"DDR5";
        case 35: return L"LPDDR5";
        default: return nullptr;
        }
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // Static information (background thread)

    struct StaticInfo
    {
        std::wstring cpu_name_raw;              // registry ProcessorNameString
        int cpu_cores{};
        int cpu_threads{};
        int cpu_packages{};
        std::wstring cpu_vendor_raw;            // registry VendorIdentifier ("AuthenticAMD")
        std::wstring cpu_identifier;            // registry Identifier
        std::wstring cpu_architecture;          // GetNativeSystemInfo
        std::wstring cpu_socket;                // WMI Win32_Processor.SocketDesignation
        int cpu_base_mhz{};                     // registry ~MHz, else WMI MaxClockSpeed
        DetailValue<DetailCache> caches[4];     // L1d, L1i, L2, L3
        std::wstring dxgi_gpu_name;             // adapter with the most dedicated memory
        unsigned long long dxgi_gpu_vram{};
        unsigned long long dxgi_gpu_shared{};
        unsigned int dxgi_vendor_id{};
        unsigned int dxgi_device_id{};
        std::wstring dxgi_umd_version;          // "32.0.15.7680" (CheckInterfaceSupport)
        std::wstring gpu_driver_version;        // SetupAPI
        std::wstring gpu_driver_date;           // ISO
        std::wstring gpu_instance_id;           // device instance id, for the PCIe link (CM_Locate_DevNodeW)
        int gpu_pcie_max_gen{};
        int gpu_pcie_max_width{};
        std::vector<DetailMemoryModule> modules;    // Win32_PhysicalMemory
        unsigned long long installed_memory{};  // GetPhysicallyInstalledSystemMemory
        std::wstring board_manufacturer;        // registry / Win32_BaseBoard
        std::wstring board_product;
        std::wstring board_version;
        std::wstring system_manufacturer;       // registry
        std::wstring system_product;
        std::wstring bios_vendor;               // registry / Win32_BIOS
        std::wstring bios_version;
        std::wstring bios_date;                 // ISO
    };

    struct StaticShared
    {
        std::mutex lock;
        StaticInfo info;
        std::atomic<bool> ready{ false };
        std::condition_variable ready_changed;  // WaitStaticInfo
    };

    std::wstring ReadRegistryString(HKEY root, const wchar_t* key, const wchar_t* value)
    {
        wchar_t buff[512]{};
        DWORD size = sizeof(buff);
        if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, buff, &size) == ERROR_SUCCESS)
            return Trim(buff);
        return std::wstring();
    }

    DWORD ReadRegistryDword(HKEY root, const wchar_t* key, const wchar_t* value)
    {
        DWORD data = 0;
        DWORD size = sizeof(data);
        if (RegGetValueW(root, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) == ERROR_SUCCESS)
            return data;
        return 0;
    }

    // SMBIOS placeholder strings ("To Be Filled By O.E.M.", "Default string", "System Product Name") name nothing
    bool IsPlaceholderText(const std::wstring& text)
    {
        std::wstring lower = ToLower(Trim(text));
        return lower.empty() || lower == L"to be filled by o.e.m." || lower == L"default string" || lower == L"system product name"
            || lower == L"system manufacturer" || lower == L"not applicable" || lower == L"none" || lower == L"n/a" || lower == L"x.x";
    }

    // "06/04/2025" (registry BIOSReleaseDate, mm/dd/yyyy) or "20250604000000.000000+000" (WMI) -> "2025-06-04"
    std::wstring IsoDateFromBiosDate(const std::wstring& text)
    {
        int year = 0, month = 0, day = 0;
        if (swscanf_s(text.c_str(), L"%d/%d/%d", &month, &day, &year) == 3)
        {
            if (year < 100)
                year += 2000;
        }
        else if (text.size() >= 8 && std::iswdigit(text[0]))
        {
            year = _wtoi(text.substr(0, 4).c_str());
            month = _wtoi(text.substr(4, 2).c_str());
            day = _wtoi(text.substr(6, 2).c_str());
        }
        if (year < 1980 || month < 1 || month > 12 || day < 1 || day > 31)
            return std::wstring();
        wchar_t buff[16];
        swprintf_s(buff, L"%04d-%02d-%02d", year, month, day);
        return buff;
    }

    // NVIDIA's own driver number from the Windows driver version: "32.0.15.7680" -> "576.80"
    std::wstring NvidiaDriverVersion(const std::wstring& version)
    {
        unsigned int parts[4]{};
        if (swscanf_s(version.c_str(), L"%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]) != 4)
            return std::wstring();
        unsigned int number = (parts[2] % 10) * 10000 + parts[3];
        wchar_t buff[16];
        swprintf_s(buff, L"%u.%02u", number / 100, number % 100);
        return buff;
    }

    const wchar_t* GpuVendorName(unsigned int vendor_id)
    {
        switch (vendor_id)
        {
        case 0x10DE: return L"NVIDIA";
        case 0x1002: case 0x1022: return L"AMD";
        case 0x8086: return L"Intel";
        case 0x5143: return L"Qualcomm";
        case 0x13B5: return L"Arm";
        case 0x1AE0: return L"Google";
        case 0x15AD: return L"VMware";
        case 0x80EE: return L"VirtualBox";
        default: return nullptr;
        }
    }

    std::wstring CpuVendorName(const std::wstring& vendor_id)
    {
        if (vendor_id == L"AuthenticAMD" || vendor_id == L"AMDisbetter!")
            return L"AMD";
        if (vendor_id == L"GenuineIntel")
            return L"Intel";
        if (vendor_id == L"CentaurHauls")
            return L"Centaur";
        if (vendor_id == L"HygonGenuine")
            return L"Hygon";
        if (vendor_id == L"  Shanghai  ")
            return L"Zhaoxin";
        std::wstring lower = ToLower(vendor_id);
        if (lower.find(L"qualcomm") != std::wstring::npos)
            return L"Qualcomm";
        return Trim(vendor_id);
    }

    std::wstring ReadCpuNameFromRegistry()
    {
        wchar_t buff[256]{};
        DWORD size = sizeof(buff);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
            RRF_RT_REG_SZ, nullptr, buff, &size) == ERROR_SUCCESS)
            return Trim(buff);
        return std::wstring();
    }

    // Cores, threads, packages and caches (one GetLogicalProcessorInformationEx(RelationAll) pass)
    void ReadProcessorTopology(StaticInfo& info)
    {
        DWORD length = 0;
        GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
        if (length == 0)
            return;
        std::vector<BYTE> buffer(length);
        if (!GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
            return;
        DetailCache caches[4];      // L1d, L1i, L2, L3
        for (DWORD offset = 0; offset < length;)
        {
            auto item = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
            if (item->Size == 0)
                break;
            if (item->Relationship == RelationProcessorCore)
            {
                info.cpu_cores++;
                for (WORD group = 0; group < item->Processor.GroupCount; group++)
                    info.cpu_threads += static_cast<int>(std::bitset<64>(static_cast<unsigned long long>(item->Processor.GroupMask[group].Mask)).count());
            }
            else if (item->Relationship == RelationProcessorPackage)
            {
                info.cpu_packages++;
            }
            else if (item->Relationship == RelationCache)
            {
                const CACHE_RELATIONSHIP& cache = item->Cache;
                int index = -1;
                if (cache.Level == 1)
                    index = (cache.Type == CacheInstruction ? 1 : (cache.Type == CacheData || cache.Type == CacheUnified ? 0 : -1));
                else if (cache.Level == 2 && cache.Type != CacheTrace)
                    index = 2;
                else if (cache.Level == 3 && cache.Type != CacheTrace)
                    index = 3;
                if (index >= 0)
                {
                    DetailCache& target = caches[index];
                    const unsigned long long size = cache.CacheSize;
                    if (target.instances > 0 && size != target.size)
                        target.uniform = false;
                    if (size > target.size)
                    {
                        target.size = size;
                        target.associativity = cache.Associativity;
                        target.line_size = cache.LineSize;
                    }
                    target.total += size;
                    target.instances++;
                }
            }
            offset += item->Size;
        }
        for (int i = 0; i < 4; i++)
        {
            if (caches[i].instances > 0 && caches[i].total > 0)
                info.caches[i].Set(caches[i]);
        }
    }

    void ReadCpuRegistry(StaticInfo& info)
    {
        const wchar_t* key = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
        info.cpu_vendor_raw = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"VendorIdentifier");
        info.cpu_identifier = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"Identifier");
        info.cpu_base_mhz = static_cast<int>(ReadRegistryDword(HKEY_LOCAL_MACHINE, key, L"~MHz"));
        SYSTEM_INFO system{};
        GetNativeSystemInfo(&system);
        switch (system.wProcessorArchitecture)
        {
        case PROCESSOR_ARCHITECTURE_AMD64: info.cpu_architecture = L"x64"; break;
        case PROCESSOR_ARCHITECTURE_ARM64: info.cpu_architecture = L"ARM64"; break;
        case PROCESSOR_ARCHITECTURE_INTEL: info.cpu_architecture = L"x86"; break;
        case PROCESSOR_ARCHITECTURE_ARM: info.cpu_architecture = L"ARM"; break;
        default: break;
        }
    }

    void ReadSystemRegistry(StaticInfo& info)
    {
        const wchar_t* key = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
        info.bios_vendor = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BIOSVendor");
        info.bios_version = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BIOSVersion");
        info.bios_date = IsoDateFromBiosDate(ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BIOSReleaseDate"));
        info.board_manufacturer = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BaseBoardManufacturer");
        info.board_product = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BaseBoardProduct");
        info.board_version = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"BaseBoardVersion");
        info.system_manufacturer = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"SystemManufacturer");
        info.system_product = ReadRegistryString(HKEY_LOCAL_MACHINE, key, L"SystemProductName");
        for (std::wstring* text : { &info.bios_vendor, &info.bios_version, &info.board_manufacturer, &info.board_product, &info.board_version,
            &info.system_manufacturer, &info.system_product })
        {
            if (IsPlaceholderText(*text))
                text->clear();
        }
        ULONGLONG installed_kb = 0;
        if (GetPhysicallyInstalledSystemMemory(&installed_kb) && installed_kb > 0)
            info.installed_memory = installed_kb * 1024ULL;
    }

    std::wstring FormatUmdVersion(const LARGE_INTEGER& version)
    {
        wchar_t buff[64];
        swprintf_s(buff, L"%u.%u.%u.%u", HIWORD(version.HighPart), LOWORD(version.HighPart), HIWORD(version.LowPart), LOWORD(version.LowPart));
        return buff;
    }

    void ReadDxgiAdapter(StaticInfo& info)
    {
        CComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || factory == nullptr)
            return;
        for (UINT i = 0;; i++)
        {
            CComPtr<IDXGIAdapter1> adapter;
            if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND || adapter == nullptr)
                break;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc)))
                continue;
            if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || desc.VendorId == 0x1414)     //Microsoft Basic Render Driver
                continue;
            unsigned long long dedicated = static_cast<unsigned long long>(desc.DedicatedVideoMemory);
            if (info.dxgi_gpu_name.empty() || dedicated > info.dxgi_gpu_vram)
            {
                info.dxgi_gpu_name = Trim(desc.Description);
                info.dxgi_gpu_vram = dedicated;
                info.dxgi_gpu_shared = static_cast<unsigned long long>(desc.SharedSystemMemory);
                info.dxgi_vendor_id = desc.VendorId;
                info.dxgi_device_id = desc.DeviceId;
                LARGE_INTEGER umd{};
                info.dxgi_umd_version = SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd)) ? FormatUmdVersion(umd) : std::wstring();
            }
        }
    }

    // DEVPROPKEYs (devpkey.h / pciprop.h values), defined here so that no INITGUID translation unit is needed
    const DEVPROPKEY KEY_DRIVER_DATE{ { 0xa8b865dd, 0x2e3d, 0x4094, { 0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd6 } }, 2 };
    const DEVPROPKEY KEY_DRIVER_VERSION{ { 0xa8b865dd, 0x2e3d, 0x4094, { 0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd6 } }, 3 };
    const DEVPROPKEY KEY_PCI_CURRENT_LINK_SPEED{ { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 9 };
    const DEVPROPKEY KEY_PCI_CURRENT_LINK_WIDTH{ { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 10 };
    const DEVPROPKEY KEY_PCI_MAX_LINK_SPEED{ { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 11 };
    const DEVPROPKEY KEY_PCI_MAX_LINK_WIDTH{ { 0x3ab22e31, 0x8264, 0x4b4e, { 0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62 } }, 12 };
    const GUID DISPLAY_CLASS_GUID{ 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

    // A UINT32 PCI property of a device node; 0 if it has none
    unsigned int ReadDevNodeUint(DEVINST node, const DEVPROPKEY& key)
    {
        DEVPROPTYPE type = 0;
        UINT32 value = 0;
        ULONG size = sizeof(value);
        if (CM_Get_DevNode_PropertyW(node, &key, &type, reinterpret_cast<PBYTE>(&value), &size, 0) == CR_SUCCESS && type == DEVPROP_TYPE_UINT32)
            return value;
        return 0;
    }

    // Current PCIe link of a device (by its instance id). False if the device or the properties are missing.
    bool ReadPcieLink(const std::wstring& instance_id, int& gen, int& width, bool current)
    {
        DEVINST node = 0;
        if (instance_id.empty() || CM_Locate_DevNodeW(&node, const_cast<DEVINSTID_W>(instance_id.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
            return false;
        gen = static_cast<int>(ReadDevNodeUint(node, current ? KEY_PCI_CURRENT_LINK_SPEED : KEY_PCI_MAX_LINK_SPEED));
        width = static_cast<int>(ReadDevNodeUint(node, current ? KEY_PCI_CURRENT_LINK_WIDTH : KEY_PCI_MAX_LINK_WIDTH));
        return gen > 0 && width > 0;
    }

    // Driver version / date and the device instance id of the display adapter DXGI chose (matched by PCI vendor/device id)
    void ReadGpuDriver(StaticInfo& info)
    {
        if (info.dxgi_vendor_id == 0)
            return;
        HDEVINFO devices = SetupDiGetClassDevsW(&DISPLAY_CLASS_GUID, nullptr, nullptr, DIGCF_PRESENT);
        if (devices == INVALID_HANDLE_VALUE)
            return;
        wchar_t match[32];
        swprintf_s(match, L"VEN_%04X&DEV_%04X", info.dxgi_vendor_id, info.dxgi_device_id);
        for (DWORD i = 0;; i++)
        {
            SP_DEVINFO_DATA data{};
            data.cbSize = sizeof(data);
            if (!SetupDiEnumDeviceInfo(devices, i, &data))
                break;
            wchar_t hardware_ids[2048]{};
            if (!SetupDiGetDeviceRegistryPropertyW(devices, &data, SPDRP_HARDWAREID, nullptr, reinterpret_cast<PBYTE>(hardware_ids), sizeof(hardware_ids) - 2 * sizeof(wchar_t), nullptr))
                continue;
            std::wstring upper(hardware_ids);
            for (auto& ch : upper)
                ch = static_cast<wchar_t>(std::towupper(ch));
            if (upper.find(match) == std::wstring::npos)
                continue;
            DEVPROPTYPE type = 0;
            wchar_t version[128]{};
            if (SetupDiGetDevicePropertyW(devices, &data, &KEY_DRIVER_VERSION, &type, reinterpret_cast<PBYTE>(version), sizeof(version) - sizeof(wchar_t), nullptr, 0) && type == DEVPROP_TYPE_STRING)
                info.gpu_driver_version = Trim(version);
            FILETIME date{};
            if (SetupDiGetDevicePropertyW(devices, &data, &KEY_DRIVER_DATE, &type, reinterpret_cast<PBYTE>(&date), sizeof(date), nullptr, 0) && type == DEVPROP_TYPE_FILETIME)
            {
                SYSTEMTIME time{};
                if (FileTimeToSystemTime(&date, &time))
                {
                    wchar_t buff[16];
                    swprintf_s(buff, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
                    info.gpu_driver_date = buff;
                }
            }
            wchar_t instance_id[MAX_DEVICE_ID_LEN]{};
            if (SetupDiGetDeviceInstanceIdW(devices, &data, instance_id, MAX_DEVICE_ID_LEN, nullptr))
            {
                info.gpu_instance_id = instance_id;
                ReadPcieLink(info.gpu_instance_id, info.gpu_pcie_max_gen, info.gpu_pcie_max_width, false);
            }
            break;
        }
        SetupDiDestroyDeviceInfoList(devices);
    }

    std::wstring WmiString(IWbemClassObject* object, const wchar_t* property)
    {
        CComVariant value;
        if (FAILED(object->Get(property, 0, &value, nullptr, nullptr)))
            return std::wstring();
        if (value.vt == VT_NULL || value.vt == VT_EMPTY)
            return std::wstring();
        if (FAILED(value.ChangeType(VT_BSTR)) || value.bstrVal == nullptr)
            return std::wstring();
        return Trim(value.bstrVal);
    }

    unsigned long long WmiNumber(IWbemClassObject* object, const wchar_t* property)
    {
        std::wstring str = WmiString(object, property);
        return str.empty() ? 0 : _wcstoui64(str.c_str(), nullptr, 10);
    }

    template <class Func>
    void WmiForEach(IWbemServices* services, const wchar_t* query, Func func)
    {
        CComPtr<IEnumWbemClassObject> enumerator;
        if (FAILED(services->ExecQuery(CComBSTR(L"WQL"), CComBSTR(query), WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &enumerator)) || enumerator == nullptr)
            return;
        while (true)
        {
            CComPtr<IWbemClassObject> object;
            ULONG returned = 0;
            HRESULT hr = enumerator->Next(10000, 1, &object, &returned);
            if (FAILED(hr) || returned == 0 || object == nullptr)
                break;
            func(object.p);
        }
    }

    void ReadWmi(StaticInfo& info)
    {
        HRESULT hr_init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            CComPtr<IWbemLocator> locator;
            if (SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, reinterpret_cast<void**>(&locator))) && locator != nullptr)
            {
                CComPtr<IWbemServices> services;
                if (SUCCEEDED(locator->ConnectServer(CComBSTR(L"ROOT\\CIMV2"), nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services)) && services != nullptr)
                {
                    CoSetProxyBlanket(services, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                        RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
                    WmiForEach(services, L"SELECT * FROM Win32_PhysicalMemory", [&](IWbemClassObject* object) {
                        DetailMemoryModule module;
                        module.locator = WmiString(object, L"DeviceLocator");
                        module.manufacturer = WmiString(object, L"Manufacturer");
                        module.part_number = WmiString(object, L"PartNumber");
                        module.capacity = WmiNumber(object, L"Capacity");
                        module.speed_mts = static_cast<int>(WmiNumber(object, L"Speed"));
                        module.configured_speed_mts = static_cast<int>(WmiNumber(object, L"ConfiguredClockSpeed"));
                        module.smbios_type = static_cast<int>(WmiNumber(object, L"SMBIOSMemoryType"));
                        module.bank = WmiString(object, L"BankLabel");
                        module.configured_voltage = static_cast<float>(WmiNumber(object, L"ConfiguredVoltage")) / 1000.f;
                        if (module.capacity > 0)
                            info.modules.push_back(module);
                    });
                    //The registry (ReadSystemRegistry) is read first; WMI only fills what it did not have
                    WmiForEach(services, L"SELECT Manufacturer, Product, Version FROM Win32_BaseBoard", [&](IWbemClassObject* object) {
                        if (info.board_product.empty())
                        {
                            info.board_manufacturer = WmiString(object, L"Manufacturer");
                            info.board_product = WmiString(object, L"Product");
                        }
                        if (info.board_version.empty())
                        {
                            info.board_version = WmiString(object, L"Version");
                            if (IsPlaceholderText(info.board_version))
                                info.board_version.clear();
                        }
                    });
                    WmiForEach(services, L"SELECT SocketDesignation, MaxClockSpeed FROM Win32_Processor", [&](IWbemClassObject* object) {
                        if (info.cpu_socket.empty())
                        {
                            info.cpu_socket = WmiString(object, L"SocketDesignation");
                            if (IsPlaceholderText(info.cpu_socket))
                                info.cpu_socket.clear();
                        }
                        if (info.cpu_base_mhz <= 0)
                            info.cpu_base_mhz = static_cast<int>(WmiNumber(object, L"MaxClockSpeed"));
                    });
                    if (info.bios_version.empty() || info.bios_vendor.empty() || info.bios_date.empty())
                    {
                        WmiForEach(services, L"SELECT Manufacturer, SMBIOSBIOSVersion, ReleaseDate FROM Win32_BIOS", [&](IWbemClassObject* object) {
                            if (info.bios_vendor.empty())
                                info.bios_vendor = WmiString(object, L"Manufacturer");
                            if (info.bios_version.empty())
                                info.bios_version = WmiString(object, L"SMBIOSBIOSVersion");
                            if (info.bios_date.empty())
                                info.bios_date = IsoDateFromBiosDate(WmiString(object, L"ReleaseDate"));
                        });
                    }
                }
            }
        }
        if (SUCCEEDED(hr_init))
            CoUninitialize();
    }

    void GatherStaticInfo(StaticShared& shared)
    {
        StaticInfo info;
        try
        {
            info.cpu_name_raw = ReadCpuNameFromRegistry();
            ReadCpuRegistry(info);
            ReadProcessorTopology(info);
            ReadSystemRegistry(info);
            ReadDxgiAdapter(info);
            ReadGpuDriver(info);
            ReadWmi(info);
        }
        catch (...)
        {
        }
        {
            std::lock_guard<std::mutex> lock(shared.lock);
            shared.info = std::move(info);
            shared.ready = true;
        }
        shared.ready_changed.notify_all();
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // NtQuerySystemInformation

    typedef LONG(NTAPI* NtQuerySystemInformationFunc)(ULONG, PVOID, ULONG, PULONG);
    const ULONG SYSTEM_PROCESS_INFORMATION_CLASS = 5;
    const ULONG SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION_CLASS = 8;
    const LONG STATUS_INFO_LENGTH_MISMATCH_VALUE = static_cast<LONG>(0xC0000004L);

    NtQuerySystemInformationFunc GetNtQuerySystemInformation()
    {
        static NtQuerySystemInformationFunc func = []() {
            HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            return ntdll != nullptr ? reinterpret_cast<NtQuerySystemInformationFunc>(GetProcAddress(ntdll, "NtQuerySystemInformation")) : nullptr;
        }();
        return func;
    }

    struct ProcessorPerformanceInfo        //SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION
    {
        LARGE_INTEGER IdleTime;
        LARGE_INTEGER KernelTime;           //includes the idle time
        LARGE_INTEGER UserTime;
        LARGE_INTEGER DpcTime;
        LARGE_INTEGER InterruptTime;
        ULONG InterruptCount;
    };

    struct NtUnicodeString
    {
        USHORT Length;          //bytes
        USHORT MaximumLength;
        PWSTR Buffer;
    };

    struct NtProcessInformation            //SYSTEM_PROCESS_INFORMATION (Vista+ layout), the fields used here
    {
        ULONG NextEntryOffset;
        ULONG NumberOfThreads;
        LARGE_INTEGER WorkingSetPrivateSize;
        ULONG HardFaultCount;
        ULONG NumberOfThreadsHighWatermark;
        ULONGLONG CycleTime;
        LARGE_INTEGER CreateTime;
        LARGE_INTEGER UserTime;
        LARGE_INTEGER KernelTime;
        NtUnicodeString ImageName;
        LONG BasePriority;
        HANDLE UniqueProcessId;
        HANDLE InheritedFromUniqueProcessId;
        ULONG HandleCount;
        ULONG SessionId;
        ULONG_PTR UniqueProcessKey;
        SIZE_T PeakVirtualSize;
        SIZE_T VirtualSize;
        ULONG PageFaultCount;
        SIZE_T PeakWorkingSetSize;
        SIZE_T WorkingSetSize;
        SIZE_T QuotaPeakPagedPoolUsage;
        SIZE_T QuotaPagedPoolUsage;
        SIZE_T QuotaPeakNonPagedPoolUsage;
        SIZE_T QuotaNonPagedPoolUsage;
        SIZE_T PagefileUsage;
        SIZE_T PeakPagefileUsage;
        SIZE_T PrivatePageCount;
    };

    const ULONG SYSTEM_PAGEFILE_INFORMATION_CLASS = 18;
    struct NtPageFileInformation           //SYSTEM_PAGEFILE_INFORMATION
    {
        ULONG NextEntryOffset;
        ULONG TotalSize;        //pages
        ULONG TotalInUse;
        ULONG PeakUsage;
        NtUnicodeString PageFileName;
    };

    double QpcSeconds(LONGLONG from, LONGLONG to)
    {
        static const LONGLONG frequency = []() {
            LARGE_INTEGER value{};
            QueryPerformanceFrequency(&value);
            return value.QuadPart;
        }();
        return frequency > 0 ? static_cast<double>(to - from) / static_cast<double>(frequency) : 0.0;
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // History and peaks

    void ResetHistory(DetailHistory& history, int interval_ms)
    {
        history.values.clear();
        history.interval_ms = interval_ms;
        history.capacity = (std::max)(1, 60000 / (std::max)(1, interval_ms));
    }

    void PushHistory(DetailHistory& history, bool valid, double value)
    {
        history.values.push_back(valid ? static_cast<float>((std::max)(0.0, value)) : DetailHistory::GAP);
        if (static_cast<int>(history.values.size()) > history.capacity)
            history.values.erase(history.values.begin(), history.values.begin() + (history.values.size() - history.capacity));
    }

    void UpdatePeak(DetailPeak& peak, bool valid, double value, const SYSTEMTIME& now)
    {
        if (!valid)
            return;
        if (!peak.valid || value > peak.value)
        {
            peak.value = static_cast<float>(value);
            peak.valid = true;
            peak.hour = now.wHour;
            peak.minute = now.wMinute;
        }
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // Network adapters

    DetailAdapterKind AdapterKind(ULONG if_type, bool hardware)
    {
        if (if_type == IF_TYPE_TUNNEL || if_type == IF_TYPE_PROP_VIRTUAL || if_type == IF_TYPE_PPP)
            return DetailAdapterKind::Virtual;
        if (!hardware && (if_type == IF_TYPE_ETHERNET_CSMACD || if_type == IF_TYPE_IEEE80211))
            return DetailAdapterKind::Virtual;
        if (if_type == IF_TYPE_IEEE80211)
            return DetailAdapterKind::WiFi;
        if (if_type == IF_TYPE_ETHERNET_CSMACD)
            return DetailAdapterKind::Ethernet;
        return DetailAdapterKind::Other;
    }

    bool IsValidLinkSpeed(ULONG64 speed)
    {
        return speed != 0 && speed != static_cast<ULONG64>(-1);
    }

    // Link speeds and byte counters from GetIfEntry2. Returns false if the interface is gone.
    bool ReadIfRow(DetailAdapter& adapter, bool* hardware)
    {
        MIB_IF_ROW2 row{};
        row.InterfaceLuid.Value = adapter.luid;
        if (GetIfEntry2(&row) != NO_ERROR)
            return false;
        if (IsValidLinkSpeed(row.ReceiveLinkSpeed))
            adapter.receive_link_bps.Set(row.ReceiveLinkSpeed);
        if (IsValidLinkSpeed(row.TransmitLinkSpeed))
            adapter.transmit_link_bps.Set(row.TransmitLinkSpeed);
        adapter.bytes_received.Set(row.InOctets);
        adapter.bytes_sent.Set(row.OutOctets);
        if (hardware != nullptr)
            *hardware = row.InterfaceAndOperStatusFlags.HardwareInterface != FALSE;
        return true;
    }

    const wchar_t* MediaTypeName(ULONG if_type)
    {
        switch (if_type)
        {
        case IF_TYPE_ETHERNET_CSMACD: return L"Ethernet";
        case IF_TYPE_IEEE80211: return L"Wi-Fi";
        case IF_TYPE_TUNNEL: return L"Tunnel";
        case IF_TYPE_PPP: return L"PPP";
        case IF_TYPE_PROP_VIRTUAL: return L"Virtual";
        case IF_TYPE_SOFTWARE_LOOPBACK: return L"Loopback";
        case IF_TYPE_IEEE1394: return L"FireWire";
        case 243: case 244: return L"Mobile broadband";     //IF_TYPE_WWANPP, IF_TYPE_WWANPP2
        case IF_TYPE_IEEE80216_WMAN: return L"WiMAX";
        default: return nullptr;
        }
    }

    std::wstring SocketAddressText(const SOCKET_ADDRESS& address)
    {
        if (address.lpSockaddr == nullptr)
            return std::wstring();
        wchar_t text[INET6_ADDRSTRLEN]{};
        if (address.lpSockaddr->sa_family == AF_INET)
        {
            if (InetNtopW(AF_INET, &reinterpret_cast<const sockaddr_in*>(address.lpSockaddr)->sin_addr, text, INET6_ADDRSTRLEN) != nullptr)
                return text;
        }
        else if (address.lpSockaddr->sa_family == AF_INET6)
        {
            if (InetNtopW(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(address.lpSockaddr)->sin6_addr, text, INET6_ADDRSTRLEN) != nullptr)
                return text;
        }
        return std::wstring();
    }

    // All adapters that are up, except loopback
    std::vector<DetailAdapter> EnumerateUpAdapters()
    {
        std::vector<DetailAdapter> adapters;
        ULONG size = 48 * 1024;
        std::vector<BYTE> buffer;
        ULONG result = ERROR_BUFFER_OVERFLOW;
        for (int attempt = 0; attempt < 4 && result == ERROR_BUFFER_OVERFLOW; attempt++)
        {
            buffer.resize(size);
            result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_INCLUDE_GATEWAYS,
                nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
        }
        if (result != NO_ERROR)
            return adapters;
        for (auto p = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()); p != nullptr; p = p->Next)
        {
            if (p->OperStatus != IfOperStatusUp || p->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                continue;
            DetailAdapter adapter;
            adapter.luid = p->Luid.Value;
            adapter.friendly_name = p->FriendlyName != nullptr ? p->FriendlyName : L"";
            adapter.description = p->Description != nullptr ? p->Description : L"";
            if (p->AdapterName != nullptr)
            {
                wchar_t guid[64]{};
                if (MultiByteToWideChar(CP_ACP, 0, p->AdapterName, -1, guid, static_cast<int>(std::size(guid))) > 0)
                    adapter.guid = guid;
            }
            if (p->IfIndex != 0)
                adapter.if_index.Set(static_cast<int>(p->IfIndex));
            if (const wchar_t* media = MediaTypeName(p->IfType))
                adapter.media_type.Set(media);
            else
                adapter.media_type.Set(L"Other (type " + std::to_wstring(p->IfType) + L")");
            if (p->PhysicalAddressLength > 0)
            {
                std::wstring mac;
                for (ULONG i = 0; i < p->PhysicalAddressLength && i < MAX_ADAPTER_ADDRESS_LENGTH; i++)
                {
                    wchar_t part[4];
                    swprintf_s(part, i == 0 ? L"%02X" : L"-%02X", p->PhysicalAddress[i]);
                    mac += part;
                }
                adapter.mac.Set(mac);
            }
            if (p->Mtu != 0 && p->Mtu != static_cast<ULONG>(-1))
                adapter.mtu.Set(static_cast<int>(p->Mtu));
            if (p->DnsSuffix != nullptr && p->DnsSuffix[0] != L'\0')
                adapter.dns_suffix.Set(p->DnsSuffix);
            adapter.dhcp_enabled.Set(p->Dhcpv4Enabled != 0);
            if (p->Dhcpv4Enabled != 0)
            {
                std::wstring server = SocketAddressText(p->Dhcpv4Server);
                if (!server.empty() && server != L"0.0.0.0" && server != L"255.255.255.255")
                    adapter.dhcp_server.Set(server);
            }
            std::wstring link_local;
            int link_local_prefix = 0;
            for (auto address = p->FirstUnicastAddress; address != nullptr; address = address->Next)
            {
                if (address->Address.lpSockaddr == nullptr)
                    continue;
                const int prefix = static_cast<int>(address->OnLinkPrefixLength);
                if (address->Address.lpSockaddr->sa_family == AF_INET6)
                {
                    const sockaddr_in6* ipv6 = reinterpret_cast<const sockaddr_in6*>(address->Address.lpSockaddr);
                    std::wstring text = SocketAddressText(address->Address);
                    if (text.empty())
                        continue;
                    if (IN6_IS_ADDR_LINKLOCAL(&ipv6->sin6_addr))
                    {
                        if (!adapter.ipv6_link_local.valid)
                            adapter.ipv6_link_local.Set(text);
                    }
                    else
                        adapter.ipv6_addresses.push_back(text + L"/" + std::to_wstring(prefix));
                    continue;
                }
                if (address->Address.lpSockaddr->sa_family != AF_INET)
                    continue;
                const sockaddr_in* ipv4 = reinterpret_cast<const sockaddr_in*>(address->Address.lpSockaddr);
                std::wstring text = SocketAddressText(address->Address);
                if (text.empty())
                    continue;
                adapter.ipv4_addresses.push_back(text + L"/" + std::to_wstring(prefix));
                if (ipv4->sin_addr.S_un.S_un_b.s_b1 == 169 && ipv4->sin_addr.S_un.S_un_b.s_b2 == 254)
                {
                    if (link_local.empty())
                    {
                        link_local = text;
                        link_local_prefix = prefix;
                    }
                    continue;
                }
                if (!adapter.ipv4.valid)
                {
                    adapter.ipv4.Set(text);
                    adapter.ipv4_prefix.Set(prefix);
                }
            }
            if (!adapter.ipv4.valid && !link_local.empty())
            {
                adapter.ipv4.Set(link_local);
                adapter.ipv4_prefix.Set(link_local_prefix);
            }
            if (adapter.ipv4_prefix.valid && adapter.ipv4_prefix.value >= 0 && adapter.ipv4_prefix.value <= 32)
            {
                ULONG mask = 0;
                if (ConvertLengthToIpv4Mask(static_cast<ULONG>(adapter.ipv4_prefix.value), &mask) == NO_ERROR)
                {
                    in_addr addr{};
                    addr.S_un.S_addr = mask;
                    wchar_t text[INET_ADDRSTRLEN]{};
                    if (InetNtopW(AF_INET, &addr, text, INET_ADDRSTRLEN) != nullptr)
                        adapter.subnet_mask.Set(text);
                }
            }
            //Gateways: IPv4 first, then IPv6
            std::vector<std::wstring> gateways_v6;
            for (auto gateway = p->FirstGatewayAddress; gateway != nullptr; gateway = gateway->Next)
            {
                std::wstring text = SocketAddressText(gateway->Address);
                if (text.empty())
                    continue;
                (gateway->Address.lpSockaddr->sa_family == AF_INET ? adapter.gateways : gateways_v6).push_back(text);
            }
            adapter.gateways.insert(adapter.gateways.end(), gateways_v6.begin(), gateways_v6.end());
            for (auto dns = p->FirstDnsServerAddress; dns != nullptr; dns = dns->Next)
            {
                std::wstring text = SocketAddressText(dns->Address);
                //fec0:0:0:ffff::1..3: the obsolete site-local placeholders Windows lists when IPv6 has no DNS server
                if (!text.empty() && text.compare(0, 15, L"fec0:0:0:ffff::") != 0)
                    adapter.dns_servers.push_back(text);
            }
            bool hardware = true;
            if (!ReadIfRow(adapter, &hardware))
            {
                if (IsValidLinkSpeed(p->ReceiveLinkSpeed))
                    adapter.receive_link_bps.Set(p->ReceiveLinkSpeed);
                if (IsValidLinkSpeed(p->TransmitLinkSpeed))
                    adapter.transmit_link_bps.Set(p->TransmitLinkSpeed);
            }
            adapter.kind = AdapterKind(p->IfType, hardware);
            adapters.push_back(std::move(adapter));
        }
        return adapters;
    }

    // The interface Windows would use to reach the internet (no traffic is sent)
    unsigned long long GetDefaultRouteLuid()
    {
        sockaddr_in destination{};
        destination.sin_family = AF_INET;
        if (InetPtonW(AF_INET, L"8.8.8.8", &destination.sin_addr) != 1)
            return 0;
        DWORD index = 0;
        if (GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination), &index) != NO_ERROR)
            return 0;
        NET_LUID luid{};
        if (ConvertInterfaceIndexToLuid(index, &luid) != NO_ERROR)
            return 0;
        return luid.Value;
    }

    ///////////////////////////////////////////////////////////////////////////////////////////////
    // Wi-Fi (wlanapi.dll, loaded on first use; monitor thread only)

    const wchar_t* WifiPhyName(int phy, int frequency_mhz)
    {
        switch (phy)
        {
        case 4: return L"802.11a";
        case 5: return L"802.11b";
        case 6: return L"802.11g";
        case 7: return L"802.11n (Wi-Fi 4)";
        case 8: return L"802.11ac (Wi-Fi 5)";
        case 9: return L"802.11ad (WiGig)";
        case 10: return frequency_mhz >= 5925 ? L"802.11ax (Wi-Fi 6E)" : L"802.11ax (Wi-Fi 6)";
        case 11: return L"802.11be (Wi-Fi 7)";
        default: return nullptr;
        }
    }

    const wchar_t* WifiAuthName(int algorithm)
    {
        switch (algorithm)
        {
        case 1: return L"Open";
        case 2: return L"WEP (shared key)";
        case 3: return L"WPA-Enterprise";
        case 4: return L"WPA-Personal";
        case 6: return L"WPA2-Enterprise";
        case 7: return L"WPA2-Personal";
        case 8: return L"WPA3-Enterprise 192-bit";
        case 9: return L"WPA3-Personal";
        case 10: return L"Enhanced Open (OWE)";
        case 11: return L"WPA3-Enterprise";
        default: return nullptr;
        }
    }

    class WlanClient
    {
    public:
        WlanClient() = default;
        WlanClient(const WlanClient&) = delete;
        WlanClient& operator=(const WlanClient&) = delete;
        ~WlanClient()
        {
            Close();
            if (m_module != nullptr)
                FreeLibrary(m_module);
        }

        // Fills DetailAdapter::wifi of every connected Wi-Fi adapter in the list (matched by the interface GUID)
        void Query(std::vector<DetailAdapter>& adapters)
        {
            bool any_wifi = false;
            for (const auto& adapter : adapters)
                any_wifi |= (adapter.kind == DetailAdapterKind::WiFi);
            if (!any_wifi || !Open())
                return;
            PWLAN_INTERFACE_INFO_LIST list = nullptr;
            if (m_enum(m_handle, nullptr, &list) != ERROR_SUCCESS || list == nullptr)
                return;
            for (DWORD i = 0; i < list->dwNumberOfItems; i++)
            {
                const WLAN_INTERFACE_INFO& item = list->InterfaceInfo[i];
                if (item.isState != wlan_interface_state_connected)
                    continue;
                wchar_t guid[64]{};
                if (StringFromGUID2(item.InterfaceGuid, guid, static_cast<int>(std::size(guid))) == 0)
                    continue;
                auto iter = std::find_if(adapters.begin(), adapters.end(), [&](const DetailAdapter& adapter) { return _wcsicmp(adapter.guid.c_str(), guid) == 0; });
                if (iter == adapters.end())
                    continue;
                DetailWifi wifi = QueryInterface(item.InterfaceGuid);
                if (wifi.ssid.valid || wifi.signal_percent.valid || wifi.channel.valid || wifi.rssi_dbm.valid)
                    iter->wifi.Set(wifi);
            }
            m_free(list);
        }

        void Close()
        {
            if (m_handle != nullptr && m_close != nullptr)
                m_close(m_handle, nullptr);
            m_handle = nullptr;
        }

    private:
        bool Open()
        {
            if (m_handle != nullptr)
                return true;
            if (m_load_failed)
                return false;
            if (m_module == nullptr)
            {
                m_module = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
                if (m_module != nullptr)
                {
                    m_open = reinterpret_cast<decltype(m_open)>(GetProcAddress(m_module, "WlanOpenHandle"));
                    m_close = reinterpret_cast<decltype(m_close)>(GetProcAddress(m_module, "WlanCloseHandle"));
                    m_enum = reinterpret_cast<decltype(m_enum)>(GetProcAddress(m_module, "WlanEnumInterfaces"));
                    m_query = reinterpret_cast<decltype(m_query)>(GetProcAddress(m_module, "WlanQueryInterface"));
                    m_bss = reinterpret_cast<decltype(m_bss)>(GetProcAddress(m_module, "WlanGetNetworkBssList"));
                    m_free = reinterpret_cast<decltype(m_free)>(GetProcAddress(m_module, "WlanFreeMemory"));
                }
                if (m_module == nullptr || m_open == nullptr || m_close == nullptr || m_enum == nullptr || m_query == nullptr || m_free == nullptr)
                {
                    m_load_failed = true;       //no WLAN service on this PC (e.g. Windows Server without the feature)
                    return false;
                }
            }
            DWORD version = 0;
            HANDLE handle = nullptr;
            if (m_open(2, nullptr, &version, &handle) != ERROR_SUCCESS)
                return false;
            m_handle = handle;
            return true;
        }

        DetailWifi QueryInterface(const GUID& guid)
        {
            DetailWifi wifi;
            DOT11_MAC_ADDRESS bssid{};
            bool has_bssid = false;
            int phy = 0;
            DWORD size = 0;
            PWLAN_CONNECTION_ATTRIBUTES connection = nullptr;
            if (m_query(m_handle, &guid, wlan_intf_opcode_current_connection, nullptr, &size, reinterpret_cast<PVOID*>(&connection), nullptr) == ERROR_SUCCESS
                && connection != nullptr)
            {
                const WLAN_ASSOCIATION_ATTRIBUTES& association = connection->wlanAssociationAttributes;
                const ULONG length = (std::min)(association.dot11Ssid.uSSIDLength, static_cast<ULONG>(DOT11_SSID_MAX_LENGTH));
                if (length > 0)
                {
                    wchar_t ssid[DOT11_SSID_MAX_LENGTH + 1]{};
                    const char* bytes = reinterpret_cast<const char*>(association.dot11Ssid.ucSSID);
                    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, static_cast<int>(length), ssid, DOT11_SSID_MAX_LENGTH);
                    if (count <= 0)
                        count = MultiByteToWideChar(CP_ACP, 0, bytes, static_cast<int>(length), ssid, DOT11_SSID_MAX_LENGTH);
                    if (count > 0)
                        wifi.ssid.Set(std::wstring(ssid, count));
                }
                if (connection->strProfileName[0] != L'\0')
                    wifi.profile.Set(connection->strProfileName);
                for (int i = 0; i < 6; i++)
                    has_bssid |= (association.dot11Bssid[i] != 0);
                if (has_bssid)
                {
                    memcpy(bssid, association.dot11Bssid, sizeof(bssid));
                    wchar_t text[24];
                    swprintf_s(text, L"%02X:%02X:%02X:%02X:%02X:%02X", bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5]);
                    wifi.bssid.Set(text);
                }
                wifi.signal_percent.Set(static_cast<int>((std::min)(100UL, association.wlanSignalQuality)));
                phy = static_cast<int>(association.dot11PhyType);
                if (association.ulRxRate > 0)
                    wifi.rx_rate_bps.Set(static_cast<unsigned long long>(association.ulRxRate) * 1000ULL);
                if (association.ulTxRate > 0)
                    wifi.tx_rate_bps.Set(static_cast<unsigned long long>(association.ulTxRate) * 1000ULL);
                const WLAN_SECURITY_ATTRIBUTES& security = connection->wlanSecurityAttributes;
                const wchar_t* auth = security.bSecurityEnabled ? WifiAuthName(static_cast<int>(security.dot11AuthAlgorithm)) : L"Open";
                if (auth != nullptr)
                    wifi.security.Set(auth);
                m_free(connection);
            }
            PULONG channel = nullptr;
            size = 0;
            if (m_query(m_handle, &guid, wlan_intf_opcode_channel_number, nullptr, &size, reinterpret_cast<PVOID*>(&channel), nullptr) == ERROR_SUCCESS && channel != nullptr)
            {
                if (*channel > 0 && *channel < 256)
                    wifi.channel.Set(static_cast<int>(*channel));
                m_free(channel);
            }
            PLONG rssi = nullptr;
            size = 0;
            if (m_query(m_handle, &guid, wlan_intf_opcode_rssi, nullptr, &size, reinterpret_cast<PVOID*>(&rssi), nullptr) == ERROR_SUCCESS && rssi != nullptr)
            {
                if (*rssi < 0 && *rssi > -128)
                    wifi.rssi_dbm.Set(static_cast<int>(*rssi));
                m_free(rssi);
            }
            //The connected access point in the BSS list: its centre frequency (band) and RSSI
            PWLAN_BSS_LIST bss_list = nullptr;
            if (has_bssid && m_bss != nullptr && m_bss(m_handle, &guid, nullptr, dot11_BSS_type_infrastructure, FALSE, nullptr, &bss_list) == ERROR_SUCCESS && bss_list != nullptr)
            {
                for (DWORD i = 0; i < bss_list->dwNumberOfItems; i++)
                {
                    const WLAN_BSS_ENTRY& entry = bss_list->wlanBssEntries[i];
                    if (memcmp(entry.dot11Bssid, bssid, sizeof(bssid)) != 0)
                        continue;
                    if (entry.ulChCenterFrequency > 0)
                        wifi.frequency_mhz.Set(static_cast<int>(entry.ulChCenterFrequency / 1000));
                    if (!wifi.rssi_dbm.valid && entry.lRssi < 0)
                        wifi.rssi_dbm.Set(static_cast<int>(entry.lRssi));
                    break;
                }
                m_free(bss_list);
            }
            if (wifi.frequency_mhz.valid)
            {
                const int mhz = wifi.frequency_mhz.value;
                wifi.band.Set(mhz < 3000 ? L"2.4 GHz" : (mhz < 5925 ? L"5 GHz" : (mhz < 7200 ? L"6 GHz" : L"60 GHz")));
            }
            if (const wchar_t* name = WifiPhyName(phy, wifi.frequency_mhz.valid ? wifi.frequency_mhz.value : 0))
                wifi.phy.Set(name);
            return wifi;
        }

        HMODULE m_module{};
        bool m_load_failed{};
        HANDLE m_handle{};
        decltype(&::WlanOpenHandle) m_open{};
        decltype(&::WlanCloseHandle) m_close{};
        decltype(&::WlanEnumInterfaces) m_enum{};
        decltype(&::WlanQueryInterface) m_query{};
        decltype(&::WlanGetNetworkBssList) m_bss{};
        decltype(&::WlanFreeMemory) m_free{};
    };

#ifndef WITHOUT_TEMPERATURE
    ///////////////////////////////////////////////////////////////////////////////////////////////
    // LibreHardwareMonitor snapshot helpers

    using OpenHardwareMonitorApi::HardwareItem;
    using OpenHardwareMonitorApi::HardwareKind;
    using OpenHardwareMonitorApi::SensorKind;
    using OpenHardwareMonitorApi::SensorReading;
    using OpenHardwareMonitorApi::SensorSnapshot;

    // First sensor of the given type whose name equals one of the names (in the order of the names), with a value
    const SensorReading* FindSensor(const HardwareItem& hardware, SensorKind type, std::initializer_list<const wchar_t*> names)
    {
        for (const wchar_t* name : names)
        {
            for (const auto& sensor : hardware.sensors)
            {
                if (sensor.type == type && sensor.has_value && _wcsicmp(sensor.name.c_str(), name) == 0)
                    return &sensor;
            }
        }
        return nullptr;
    }

    bool IsDescendant(const SensorSnapshot& snapshot, int index, int ancestor)
    {
        int parent = snapshot.hardware[index].parent;
        for (int depth = 0; parent >= 0 && depth < 16; depth++)
        {
            if (parent == ancestor)
                return true;
            parent = snapshot.hardware[parent].parent;
        }
        return false;
    }

    bool IsPlausibleTemperature(float value)
    {
        return value > 0.f && value < 125.f;
    }

    // "Temperature #3", "Fan #2", "Voltage #7": channels LHM has no name for
    bool IsGenericChannelName(const std::wstring& name)
    {
        for (const wchar_t* prefix : { L"Temperature #", L"Fan #", L"Voltage #" })
        {
            if (StartsWithNoCase(name, prefix))
                return true;
        }
        return false;
    }

    DetailSensorValue MakeSensorValue(const SensorReading& sensor, const wchar_t* label = nullptr)
    {
        DetailSensorValue value;
        value.source_name = sensor.name;
        value.name = label != nullptr ? label : sensor.name;
        value.value = sensor.value;
        if (sensor.has_min)
            value.min.Set(sensor.min);
        if (sensor.has_max)
            value.max.Set(sensor.max);
        return value;
    }

    const wchar_t* const CPU_TEMPERATURE_NAMES[] = { L"CPU Package", L"Core (Tctl/Tdie)", L"Core (Tdie)", L"Core (Tctl)", L"Package" };

    // "Core #3", "CPU Core #3", "P-Core #3", "E-Core #3" exactly (no suffix): the core number, else 0
    int CoreNumber(const std::wstring& name)
    {
        int core = 0;
        wchar_t tail = 0;
        for (const wchar_t* format : { L"Core #%d%lc", L"CPU Core #%d%lc", L"P-Core #%d%lc", L"E-Core #%d%lc" })
        {
            if (swscanf_s(name.c_str(), format, &core, &tail, 1) == 1 && core > 0)
                return core;
        }
        return 0;
    }

    bool ContainsNoCase(const std::wstring& str, const wchar_t* part)
    {
        return ToLower(str).find(ToLower(part)) != std::wstring::npos;
    }

    // Every sensor of a kind with a value (in LHM order), optionally filtered
    template <class Filter>
    std::vector<DetailSensorValue> CollectSensors(const HardwareItem& item, SensorKind type, Filter filter)
    {
        std::vector<DetailSensorValue> values;
        for (const auto& sensor : item.sensors)
        {
            if (sensor.type == type && sensor.has_value && filter(sensor))
                values.push_back(MakeSensorValue(sensor));
        }
        return values;
    }

    // The duty % of a fan: the Control sensor of the same hardware with the same name, else with the same index
    void SetFanDuty(const HardwareItem& item, const SensorReading& fan, DetailSensorValue& value)
    {
        const SensorReading* by_index = nullptr;
        for (const auto& sensor : item.sensors)
        {
            if (sensor.type != SensorKind::Control || !sensor.has_value)
                continue;
            if (_wcsicmp(sensor.name.c_str(), fan.name.c_str()) == 0)
            {
                value.percent.Set((std::max)(0.f, (std::min)(100.f, sensor.value)));
                return;
            }
            if (sensor.index == fan.index && by_index == nullptr)
                by_index = &sensor;
        }
        if (by_index != nullptr)
            value.percent.Set((std::max)(0.f, (std::min)(100.f, by_index->value)));
    }

    // The highest value of the sensors of a kind whose name starts with the prefix (D3D engines may come in instances)
    bool MaxSensorWithPrefix(const HardwareItem& item, SensorKind type, const wchar_t* prefix, float& result)
    {
        bool found = false;
        for (const auto& sensor : item.sensors)
        {
            if (sensor.type == type && sensor.has_value && StartsWithNoCase(sensor.name, prefix) && (!found || sensor.value > result))
            {
                result = sensor.value;
                found = true;
            }
        }
        return found;
    }

    // cpu_driver false: only clocks and temperatures (LHM reports 0 W and a fixed VID without the PawnIO driver)
    void ApplyCpuDetails(const HardwareItem& item, CpuDetail& cpu, bool cpu_driver)
    {
        float max_clock = 0.f;
        for (const auto& sensor : item.sensors)
        {
            if (sensor.type != SensorKind::Clock || !sensor.has_value)
                continue;
            if (CoreNumber(sensor.name) > 0)
            {
                cpu.core_clocks.push_back(MakeSensorValue(sensor));
                max_clock = (std::max)(max_clock, sensor.has_max ? sensor.max : sensor.value);
            }
            else if (_wcsicmp(sensor.name.c_str(), L"Bus Speed") == 0 && sensor.value > 0.f)
                cpu.bus_clock_mhz.Set(sensor.value);
        }
        if (max_clock > 0.f)
            cpu.max_clock_seen_mhz.Set(max_clock);
        cpu.temperatures = CollectSensors(item, SensorKind::Temperature, [](const SensorReading& sensor) {
            return IsPlausibleTemperature(sensor.value) && !ContainsNoCase(sensor.name, L"TjMax") && !ContainsNoCase(sensor.name, L"Distance");
        });
        if (!cpu_driver)
            return;
        cpu.voltages = CollectSensors(item, SensorKind::Voltage, [](const SensorReading& sensor) { return sensor.value > 0.f; });
        cpu.powers = CollectSensors(item, SensorKind::Power, [](const SensorReading& sensor) { return sensor.value >= 0.f; });

        if (const SensorReading* voltage = FindSensor(item, SensorKind::Voltage, { L"Core (SVI3 TFN)", L"Core (SVI2 TFN)", L"CPU Core", L"Core VID", L"Core (VID)" }))
        {
            if (voltage->value > 0.f)
                cpu.core_voltage.Set(voltage->value);
        }
        if (!cpu.core_voltage.valid)
        {
            double sum = 0.0;
            int count = 0;
            for (const auto& sensor : item.sensors)
            {
                int core = 0;
                wchar_t tail = 0;
                if (sensor.type == SensorKind::Voltage && sensor.has_value && sensor.value > 0.f && swscanf_s(sensor.name.c_str(), L"Core #%d VID%lc", &core, &tail, 1) == 1)
                {
                    sum += sensor.value;
                    count++;
                }
            }
            if (count > 0)
                cpu.core_voltage.Set(static_cast<float>(sum / count));
        }
        if (const SensorReading* power = FindSensor(item, SensorKind::Power, { L"Core (SVI3 TFN)", L"Core (SVI2 TFN)", L"CPU Cores", L"Cores" }))
            cpu.cores_power.Set((std::max)(0.f, power->value));
        else
        {
            double sum = 0.0;
            int count = 0;
            for (const auto& sensor : item.sensors)
            {
                int core = 0;
                wchar_t tail = 0;
                if (sensor.type == SensorKind::Power && sensor.has_value && sensor.value >= 0.f
                    && (swscanf_s(sensor.name.c_str(), L"Core #%d (SMU)%lc", &core, &tail, 1) == 1 || CoreNumber(sensor.name) > 0))
                {
                    sum += sensor.value;
                    count++;
                }
            }
            if (count > 0)
                cpu.cores_power.Set(static_cast<float>(sum));
        }
        if (const SensorReading* power = FindSensor(item, SensorKind::Power, { L"SoC (SVI3 TFN)", L"SoC (SVI2 TFN)", L"SoC", L"CPU SoC" }))
            cpu.soc_power.Set((std::max)(0.f, power->value));
    }

    void ApplyGpuDetails(const HardwareItem& item, GpuDetail& gpu)
    {
        const double MB = 1024.0 * 1024.0;
        if (const SensorReading* junction = FindSensor(item, SensorKind::Temperature, { L"GPU Memory Junction", L"GPU Memory" }))
        {
            if (IsPlausibleTemperature(junction->value))
                gpu.memory_junction.Set(junction->value);
        }
        if (const SensorReading* shared = FindSensor(item, SensorKind::SmallData, { L"D3D Shared Memory Used" }))
        {
            if (shared->value >= 0.f)
                gpu.shared_memory_used.Set(static_cast<unsigned long long>(shared->value * MB));
        }
        for (const auto& sensor : item.sensors)
        {
            if (!sensor.has_value)
                continue;
            if (sensor.type == SensorKind::Fan && sensor.value >= 0.f)
            {
                DetailSensorValue fan = MakeSensorValue(sensor);
                SetFanDuty(item, sensor, fan);
                gpu.fans.push_back(fan);
            }
            else if (sensor.type == SensorKind::Control && ContainsNoCase(sensor.name, L"Fan"))
            {
                const float duty = (std::max)(0.f, (std::min)(100.f, sensor.value));
                if (!gpu.fan_percent.valid || duty > gpu.fan_percent.value)
                    gpu.fan_percent.Set(duty);
            }
            else if (sensor.type == SensorKind::Power && ContainsNoCase(sensor.name, L"Limit") && sensor.value > 0.f && !gpu.power_limit.valid)
                gpu.power_limit.Set(sensor.value);
        }
        gpu.temperatures = CollectSensors(item, SensorKind::Temperature, [](const SensorReading& sensor) { return IsPlausibleTemperature(sensor.value); });
        gpu.clocks = CollectSensors(item, SensorKind::Clock, [](const SensorReading& sensor) { return sensor.value >= 0.f; });
        gpu.loads = CollectSensors(item, SensorKind::Load, [](const SensorReading& sensor) { return sensor.value >= 0.f; });
        gpu.powers = CollectSensors(item, SensorKind::Power, [](const SensorReading& sensor) { return sensor.value >= 0.f && !ContainsNoCase(sensor.name, L"Limit"); });
        float value = 0.f;
        if (MaxSensorWithPrefix(item, SensorKind::Load, L"D3D 3D", value))
            gpu.load_3d.Set((std::min)(100.f, value));
        if (MaxSensorWithPrefix(item, SensorKind::Load, L"D3D Copy", value))
            gpu.load_copy.Set((std::min)(100.f, value));
        if (MaxSensorWithPrefix(item, SensorKind::Load, L"D3D Video Decode", value))
            gpu.load_video_decode.Set((std::min)(100.f, value));
        if (MaxSensorWithPrefix(item, SensorKind::Load, L"D3D Video Encode", value))
            gpu.load_video_encode.Set((std::min)(100.f, value));
        if (const SensorReading* load = FindSensor(item, SensorKind::Load, { L"GPU Memory Controller" }))
            gpu.load_memory_controller.Set(load->value);
        if (const SensorReading* load = FindSensor(item, SensorKind::Load, { L"GPU Video Engine" }))
            gpu.load_video_engine.Set(load->value);
        if (const SensorReading* load = FindSensor(item, SensorKind::Load, { L"GPU Bus" }))
            gpu.load_bus.Set(load->value);
        if (const SensorReading* rx = FindSensor(item, SensorKind::Throughput, { L"GPU PCIe Rx" }))
        {
            if (rx->value >= 0.f)
                gpu.pcie_rx.Set(static_cast<unsigned long long>(rx->value));
        }
        if (const SensorReading* tx = FindSensor(item, SensorKind::Throughput, { L"GPU PCIe Tx" }))
        {
            if (tx->value >= 0.f)
                gpu.pcie_tx.Set(static_cast<unsigned long long>(tx->value));
        }
    }

    // Index of the GPU to show: NVIDIA, then AMD, then Intel (the order the taskbar values use); within a vendor
    // the one with the most memory (a discrete card before the integrated one). -1 if none.
    int SelectGpu(const SensorSnapshot& snapshot)
    {
        int best = -1;
        int best_rank = 100;
        float best_memory = -1.f;
        for (int i = 0; i < static_cast<int>(snapshot.hardware.size()); i++)
        {
            const auto& item = snapshot.hardware[i];
            int rank = item.type == HardwareKind::GpuNvidia ? 0 : item.type == HardwareKind::GpuAmd ? 1 : item.type == HardwareKind::GpuIntel ? 2 : -1;
            if (rank < 0)
                continue;
            const SensorReading* total = FindSensor(item, SensorKind::SmallData, { L"GPU Memory Total", L"D3D Dedicated Memory Total" });
            float memory = total != nullptr ? total->value : 0.f;
            if (rank < best_rank || (rank == best_rank && memory > best_memory))
            {
                best = i;
                best_rank = rank;
                best_memory = memory;
            }
        }
        return best;
    }
#endif
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// CDetailData::Impl

struct CDetailData::Impl
{
    // Shared with the UI side (guarded by 'lock')
    mutable std::mutex lock;
    CpuDetail cpu;
    GpuDetail gpu;
    unsigned long long pdh_vram_used{}, pdh_vram_total{};     // SetPdhVram: the taskbar item's counter (fallback)
    int pdh_vram_percent{ -1 };
    RamDetail ram;
    BoardDetail board;
    NetDetail net;
    unsigned long long tick_sequence{};
    DetailSensorState sensor_state{ DetailSensorState::Idle };
    DetailDriverState driver_state{ DetailDriverState::Unknown };
    StaticInfo published_static;            // published once when static_shared becomes ready (copied only in getters)
    bool published_static_ready{};

    std::atomic<unsigned int> open_flyouts{};      // bit per DetailDevice

    // Static information
    std::shared_ptr<StaticShared> static_shared{ std::make_shared<StaticShared>() };
    std::atomic<bool> static_started{ false };

    // ---- Monitor thread only ----
    StaticInfo static_info;                 // copy of static_shared->info once it is ready
    bool static_copied{};
    int interval_ms{};
    WORD peak_year{}, peak_month{}, peak_day{};
    DetailHistory cpu_history, gpu_history, ram_history, up_history, down_history;
    DetailPeak peak_cpu_usage, peak_cpu_temperature, peak_gpu_usage, peak_gpu_temperature;
    DetailPeak peak_ram_usage, peak_ram_temperature, peak_board_temperature, peak_up, peak_down;

    // Per-processor load (NtQuerySystemInformation)
    std::vector<ProcessorPerformanceInfo> last_processor_times;

    // Processes
    struct ProcessEntry
    {
        unsigned long long cpu_time{};      // 100 ns
        std::wstring exe_name;
        std::wstring key;                   // lower-case exe name
        unsigned int generation{};
    };
    std::map<std::pair<unsigned long, long long>, ProcessEntry> processes;     // (pid, create time)
    std::vector<BYTE> process_buffer;
    LONGLONG last_process_qpc{};
    unsigned int process_generation{};
    bool processes_sampled_last_tick{};
    std::map<std::wstring, std::wstring> display_names;     // lower-case exe name -> display name
    std::map<std::wstring, std::wstring> image_paths;       // lower-case exe name -> full path of its image (empty: unknown)

    // Memory (PDH cached bytes)
    PDH_HQUERY cache_query{};
    std::vector<PDH_HCOUNTER> cache_counters;
    bool cache_query_failed{};

    // Network
    std::vector<DetailAdapter> adapters;
    ULONGLONG adapters_tick{};
    unsigned long long adapters_selected_luid{};
    bool net_open_last_tick{};
    WlanClient wlan;

    // Session traffic (since the first tick)
    bool session_started{};
    ULONGLONG session_start_tick{};
    unsigned long long session_up{}, session_down{};
    unsigned long long last_today_up{}, last_today_down{};
    std::atomic<bool> today_counter_changed{ false };

    // GPU PCIe link (GPU flyout open)
    ULONGLONG pcie_tick{};
    int pcie_gen{}, pcie_width{};
    bool gpu_open_last_tick{};

    // Names LHM reported (kept after the flyout closes)
    std::wstring lhm_cpu_name;
    std::wstring lhm_gpu_name;
    std::wstring lhm_board_name;
    std::vector<std::wstring> lhm_dimm_names;

    ~Impl()
    {
        if (cache_query != nullptr)
            PdhCloseQuery(cache_query);
    }

    bool IsOpen(DetailDevice device) const
    {
        return (open_flyouts.load() & (1u << static_cast<unsigned int>(device))) != 0;
    }

    void ResetHistories(int interval)
    {
        interval_ms = interval;
        for (DetailHistory* history : { &cpu_history, &gpu_history, &ram_history, &up_history, &down_history })
            ResetHistory(*history, interval);
    }

    void ResetPeaks(const SYSTEMTIME& now)
    {
        for (DetailPeak* peak : { &peak_cpu_usage, &peak_cpu_temperature, &peak_gpu_usage, &peak_gpu_temperature, &peak_ram_usage,
            &peak_ram_temperature, &peak_board_temperature, &peak_up, &peak_down })
            *peak = DetailPeak();
        peak_year = now.wYear;
        peak_month = now.wMonth;
        peak_day = now.wDay;
    }

    std::vector<float> SampleProcessorLoads()
    {
        std::vector<float> loads;
        auto query = GetNtQuerySystemInformation();
        if (query == nullptr)
            return loads;
        std::vector<ProcessorPerformanceInfo> times(256);
        ULONG returned = 0;
        if (query(SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION_CLASS, times.data(), static_cast<ULONG>(times.size() * sizeof(ProcessorPerformanceInfo)), &returned) < 0)
            return loads;
        times.resize(returned / sizeof(ProcessorPerformanceInfo));
        if (times.size() == last_processor_times.size())
        {
            for (size_t i = 0; i < times.size(); i++)
            {
                long long idle = times[i].IdleTime.QuadPart - last_processor_times[i].IdleTime.QuadPart;
                long long total = (times[i].KernelTime.QuadPart - last_processor_times[i].KernelTime.QuadPart)
                    + (times[i].UserTime.QuadPart - last_processor_times[i].UserTime.QuadPart);
                double load = total > 0 ? 100.0 * (1.0 - static_cast<double>(idle) / static_cast<double>(total)) : 0.0;
                loads.push_back(static_cast<float>((std::min)(100.0, (std::max)(0.0, load))));
            }
        }
        last_processor_times.swap(times);
        return loads;
    }

    // The display name of an exe and the full path of its image (the flyout draws the app's icon from it), resolved
    // once per exe name (and cached)
    std::wstring ResolveDisplayName(unsigned long pid, const std::wstring& exe_name, const std::wstring& key, std::wstring& image_path)
    {
        auto iter = display_names.find(key);
        if (iter != display_names.end())
        {
            const auto path_iter = image_paths.find(key);
            image_path = path_iter != image_paths.end() ? path_iter->second : std::wstring();
            return iter->second;
        }
        std::wstring name = exe_name;
        image_path.clear();
        if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0)
            name.erase(name.size() - 4);
        if (pid > 4)
        {
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (process != nullptr)
            {
                wchar_t path[MAX_PATH * 2]{};
                DWORD size = static_cast<DWORD>(std::size(path));
                if (QueryFullProcessImageNameW(process, 0, path, &size))
                {
                    image_path.assign(path, size);
                    //The FileDescription, shortened like the network Top apps ("Host Process for Windows Services" -> "Windows services")
                    std::wstring description, product;
                    CheckitReadVersionNames(image_path, description, product);
                    if (!description.empty())
                        name = CheckitShortAppName(description, image_path, product);
                }
                CloseHandle(process);
            }
        }
        if (display_names.size() > 1024)
        {
            display_names.clear();
            image_paths.clear();
        }
        display_names[key] = name;
        image_paths[key] = image_path;
        return name;
    }

    // Top processes by CPU and by private working set, grouped by exe name; compressed: the working set of the
    // "Memory Compression" process (0 if there is none)
    void SampleProcesses(std::vector<DetailProcess>& top_cpu, std::vector<DetailProcess>& top_memory, unsigned long long& compressed)
    {
        compressed = 0;
        auto query = GetNtQuerySystemInformation();
        if (query == nullptr)
            return;
        if (process_buffer.empty())
            process_buffer.resize(512 * 1024);
        LONG status = STATUS_INFO_LENGTH_MISMATCH_VALUE;
        for (int attempt = 0; attempt < 5; attempt++)
        {
            ULONG needed = 0;
            status = query(SYSTEM_PROCESS_INFORMATION_CLASS, process_buffer.data(), static_cast<ULONG>(process_buffer.size()), &needed);
            if (status != STATUS_INFO_LENGTH_MISMATCH_VALUE)
                break;
            process_buffer.resize((std::max)(static_cast<size_t>(needed), process_buffer.size()) + 64 * 1024);
        }
        if (status < 0)
            return;

        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        double elapsed_100ns = last_process_qpc != 0 ? QpcSeconds(last_process_qpc, now.QuadPart) * 1e7 : 0.0;
        last_process_qpc = now.QuadPart;
        static const int processor_count = (std::max)(1, static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
        const bool cpu_valid = elapsed_100ns > 0.0;
        process_generation++;

        struct Group
        {
            std::wstring exe_name;
            double cpu_percent{};
            unsigned long long private_bytes{};
            int count{};
            unsigned long pid_cpu{};
            double max_cpu{ -1.0 };
            unsigned long pid_memory{};
            unsigned long long max_memory{};
            int threads{};
            unsigned long handles{};
            unsigned long long working_set{};
            unsigned long long commit{};
        };
        std::unordered_map<std::wstring, Group> groups;

        for (size_t offset = 0; offset + sizeof(NtProcessInformation) <= process_buffer.size();)
        {
            const auto* info = reinterpret_cast<const NtProcessInformation*>(process_buffer.data() + offset);
            unsigned long pid = static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(info->UniqueProcessId));
            if (pid != 0)       //System Idle Process
            {
                auto key = std::make_pair(pid, static_cast<long long>(info->CreateTime.QuadPart));
                unsigned long long cpu_time = static_cast<unsigned long long>(info->KernelTime.QuadPart + info->UserTime.QuadPart);
                auto iter = processes.find(key);
                double cpu_percent = 0.0;
                if (iter == processes.end())
                {
                    ProcessEntry entry;
                    if (info->ImageName.Buffer != nullptr && info->ImageName.Length > 0)
                        entry.exe_name.assign(info->ImageName.Buffer, info->ImageName.Length / sizeof(wchar_t));
                    else
                        entry.exe_name = (pid == 4 ? L"System" : L"PID " + std::to_wstring(pid));
                    entry.key = ToLower(entry.exe_name);
                    entry.cpu_time = cpu_time;
                    iter = processes.emplace(key, std::move(entry)).first;
                }
                else if (cpu_valid && cpu_time >= iter->second.cpu_time)
                {
                    cpu_percent = static_cast<double>(cpu_time - iter->second.cpu_time) * 100.0 / (elapsed_100ns * processor_count);
                }
                iter->second.cpu_time = cpu_time;
                iter->second.generation = process_generation;

                Group& group = groups[iter->second.key];
                if (group.count == 0)
                    group.exe_name = iter->second.exe_name;
                group.count++;
                group.cpu_percent += cpu_percent;
                group.threads += static_cast<int>(info->NumberOfThreads);
                group.handles += info->HandleCount;
                group.working_set += static_cast<unsigned long long>(info->WorkingSetSize);
                group.commit += static_cast<unsigned long long>(info->PrivatePageCount);
                if (iter->second.key == L"memory compression")
                    compressed += static_cast<unsigned long long>(info->WorkingSetSize);
                unsigned long long private_bytes = static_cast<unsigned long long>((std::max)(0LL, static_cast<long long>(info->WorkingSetPrivateSize.QuadPart)));
                group.private_bytes += private_bytes;
                if (cpu_percent > group.max_cpu)
                {
                    group.max_cpu = cpu_percent;
                    group.pid_cpu = pid;
                }
                if (private_bytes >= group.max_memory)
                {
                    group.max_memory = private_bytes;
                    group.pid_memory = pid;
                }
            }
            if (info->NextEntryOffset == 0)
                break;
            offset += info->NextEntryOffset;
        }

        //Forget processes that have exited
        for (auto iter = processes.begin(); iter != processes.end();)
        {
            if (iter->second.generation != process_generation)
                iter = processes.erase(iter);
            else
                ++iter;
        }

        std::vector<std::pair<std::wstring, const Group*>> sorted;
        sorted.reserve(groups.size());
        for (const auto& item : groups)
            sorted.emplace_back(item.first, &item.second);
        auto make_process = [&](const std::wstring& key, const Group& group, unsigned long pid) {
            DetailProcess process;
            process.exe_name = group.exe_name;
            process.pid = pid;
            process.instance_count = group.count;
            process.cpu_percent = static_cast<float>((std::min)(100.0, group.cpu_percent));
            process.private_bytes = group.private_bytes;
            process.thread_count = group.threads;
            process.handle_count = group.handles;
            process.working_set = group.working_set;
            process.commit_bytes = group.commit;
            process.name = ResolveDisplayName(pid, group.exe_name, key, process.image_path);
            return process;
        };
        const size_t TOP_COUNT = 10;
        if (cpu_valid)
        {
            size_t count = (std::min)(TOP_COUNT, sorted.size());
            std::partial_sort(sorted.begin(), sorted.begin() + count, sorted.end(), [](const auto& a, const auto& b) {
                return a.second->cpu_percent > b.second->cpu_percent;
            });
            for (size_t i = 0; i < count; i++)
                top_cpu.push_back(make_process(sorted[i].first, *sorted[i].second, sorted[i].second->pid_cpu));
        }
        {
            size_t count = (std::min)(TOP_COUNT, sorted.size());
            std::partial_sort(sorted.begin(), sorted.begin() + count, sorted.end(), [](const auto& a, const auto& b) {
                return a.second->private_bytes > b.second->private_bytes;
            });
            for (size_t i = 0; i < count; i++)
                top_memory.push_back(make_process(sorted[i].first, *sorted[i].second, sorted[i].second->pid_memory));
        }
    }

    // The memory lists (bytes): standby (core + normal + reserve), modified, free + zero
    bool ReadMemoryLists(unsigned long long& standby, unsigned long long& modified, unsigned long long& free_bytes)
    {
        if (cache_query_failed)
            return false;
        if (cache_query == nullptr)
        {
            if (PdhOpenQueryW(nullptr, 0, &cache_query) != ERROR_SUCCESS)
            {
                cache_query = nullptr;
                cache_query_failed = true;
                return false;
            }
            for (const wchar_t* path : { L"\\Memory\\Standby Cache Core Bytes", L"\\Memory\\Standby Cache Normal Priority Bytes",
                L"\\Memory\\Standby Cache Reserve Bytes", L"\\Memory\\Modified Page List Bytes", L"\\Memory\\Free & Zero Page List Bytes" })
            {
                PDH_HCOUNTER counter{};
                if (PdhAddEnglishCounterW(cache_query, path, 0, &counter) != ERROR_SUCCESS)
                {
                    PdhCloseQuery(cache_query);
                    cache_query = nullptr;
                    cache_counters.clear();
                    cache_query_failed = true;
                    return false;
                }
                cache_counters.push_back(counter);
            }
        }
        if (PdhCollectQueryData(cache_query) != ERROR_SUCCESS)
            return false;
        unsigned long long values[5]{};
        for (size_t i = 0; i < cache_counters.size() && i < 5; i++)
        {
            PDH_FMT_COUNTERVALUE value{};
            if (PdhGetFormattedCounterValue(cache_counters[i], PDH_FMT_LARGE, nullptr, &value) != ERROR_SUCCESS)
                return false;
            values[i] = static_cast<unsigned long long>((std::max)(0LL, value.largeValue));
        }
        standby = values[0] + values[1] + values[2];
        modified = values[3];
        free_bytes = values[4];
        return true;
    }

    // All page files (NtQuerySystemInformation(SystemPageFileInformation)); count 0 = no page file
    bool ReadPageFiles(unsigned long long& total, unsigned long long& used, unsigned long long& peak, int& count)
    {
        total = used = peak = 0;
        count = 0;
        auto query = GetNtQuerySystemInformation();
        if (query == nullptr)
            return false;
        static const unsigned long long page_size = []() {
            SYSTEM_INFO system{};
            GetSystemInfo(&system);
            return static_cast<unsigned long long>(system.dwPageSize > 0 ? system.dwPageSize : 4096);
        }();
        alignas(8) BYTE buffer[4096];
        ULONG returned = 0;
        if (query(SYSTEM_PAGEFILE_INFORMATION_CLASS, buffer, sizeof(buffer), &returned) < 0)
            return false;
        for (size_t offset = 0; returned >= sizeof(NtPageFileInformation) && offset + sizeof(NtPageFileInformation) <= returned;)
        {
            const auto* info = reinterpret_cast<const NtPageFileInformation*>(buffer + offset);
            total += static_cast<unsigned long long>(info->TotalSize) * page_size;
            used += static_cast<unsigned long long>(info->TotalInUse) * page_size;
            peak += static_cast<unsigned long long>(info->PeakUsage) * page_size;
            count++;
            if (info->NextEntryOffset == 0)
                break;
            offset += info->NextEntryOffset;
        }
        return true;
    }

    // Memory module description from the static info and the LHM DIMM names
    void FillMemoryModules(RamDetail& ram, const StaticInfo& info) const
    {
        ram.modules = info.modules;
        if (info.modules.empty())
            return;
        const DetailMemoryModule& first = info.modules.front();
        ram.module_count.Set(static_cast<int>(info.modules.size()));
        bool same_size = true;
        for (const auto& module : info.modules)
            same_size &= (module.capacity == first.capacity);
        if (same_size)
            ram.module_size.Set(first.capacity);
        int speed = first.configured_speed_mts > 0 ? first.configured_speed_mts : first.speed_mts;
        if (speed > 0)
            ram.configured_speed_mts.Set(speed);
        const wchar_t* type_name = SmbiosMemoryTypeName(first.smbios_type);
        if (type_name != nullptr)
            ram.memory_type.Set(type_name);

        //Brand: the SMBIOS manufacturer; a part-number hint of the same company is more specific (TEAMGROUP -> T-FORCE);
        //with no manufacturer: the part-number hint, then the LHM DIMM name.
        BrandInfo brand = MemoryManufacturerBrand(first.manufacturer);
        BrandInfo part_brand = MemoryPartNumberBrand(first.part_number);
        if (brand.brand.empty() || (!part_brand.brand.empty() && part_brand.company == brand.company))
        {
            if (!part_brand.brand.empty())
                brand = part_brand;
        }
        if (brand.brand.empty())
        {
            for (const auto& dimm_name : lhm_dimm_names)
            {
                std::wstring manufacturer = dimm_name;
                size_t pos = manufacturer.find(L" - ");
                if (pos != std::wstring::npos)
                    manufacturer.erase(pos);
                brand = MemoryManufacturerBrand(manufacturer);
                if (!brand.brand.empty())
                    break;
            }
        }
        if (!brand.brand.empty())
            ram.brand.Set(brand.brand);

        // "T-FORCE DDR5-6000 · 2 × 16 GB"
        std::wstring description;
        if (ram.brand.valid)
            description = ram.brand.value;
        if (ram.memory_type.valid)
        {
            if (!description.empty())
                description += L' ';
            description += ram.memory_type.value;
            if (speed > 0)
                description += L'-' + std::to_wstring(speed);
        }
        else if (speed > 0)
        {
            if (!description.empty())
                description += L' ';
            description += std::to_wstring(speed) + L" MT/s";
        }
        std::wstring size_text;
        if (same_size)
            size_text = std::to_wstring(info.modules.size()) + L" × " + FormatGiB(first.capacity);
        else
        {
            unsigned long long total = 0;
            for (const auto& module : info.modules)
                total += module.capacity;
            size_text = std::to_wstring(info.modules.size()) + L" modules, " + FormatGiB(total);
        }
        if (!description.empty())
            description += L" · ";
        description += size_text;
        ram.description.Set(description);
    }

#ifndef WITHOUT_TEMPERATURE
    // Fill the LHM-based fields. Fields the app already set (usage, temperature, clock) are only filled if still invalid.
    // cpu_driver: false when the PawnIO driver is missing or not accessible (CPU power / voltage readings are then left out)
    void ApplySensors(const SensorSnapshot& snapshot, CpuDetail& cpu, GpuDetail& gpu, RamDetail& ram, BoardDetail& board, const StaticInfo& info,
        bool cpu_driver)
    {
        int motherboard = -1;
        bool cpu_found = false;
        std::vector<std::wstring> dimm_names;
        for (int i = 0; i < static_cast<int>(snapshot.hardware.size()); i++)
        {
            const HardwareItem& item = snapshot.hardware[i];
            switch (item.type)
            {
            case HardwareKind::Cpu:
            {
                if (cpu_found)
                    break;
                cpu_found = true;
                lhm_cpu_name = item.name;
                //Per-thread load: "CPU Core #n Thread #m" (SMT) or "CPU Core #n"
                std::vector<std::pair<std::pair<int, int>, float>> threads;
                for (const auto& sensor : item.sensors)
                {
                    if (sensor.type != SensorKind::Load || !sensor.has_value)
                        continue;
                    int core = 0, thread = 0;
                    wchar_t tail = 0;
                    if (swscanf_s(sensor.name.c_str(), L"CPU Core #%d Thread #%d%lc", &core, &thread, &tail, 1) == 2)
                        threads.push_back({ { core, thread }, sensor.value });
                    else if (swscanf_s(sensor.name.c_str(), L"CPU Core #%d%lc", &core, &tail, 1) == 1)
                        threads.push_back({ { core, 0 }, sensor.value });
                }
                std::sort(threads.begin(), threads.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                if (!threads.empty() && (info.cpu_threads <= 0 || static_cast<int>(threads.size()) == info.cpu_threads))
                {
                    cpu.thread_loads.clear();
                    for (const auto& thread : threads)
                        cpu.thread_loads.push_back((std::min)(100.f, (std::max)(0.f, thread.second)));
                    cpu.thread_loads_from_lhm = true;
                }
                if (const SensorReading* power = FindSensor(item, SensorKind::Power, { L"Package", L"CPU Package" }))
                {
                    if (power->value > 0.f)
                        cpu.package_power.Set(power->value);
                }
                ApplyCpuDetails(item, cpu, cpu_driver);
                if (!cpu.temperature.valid)
                {
                    for (const wchar_t* name : CPU_TEMPERATURE_NAMES)
                    {
                        const SensorReading* temperature = FindSensor(item, SensorKind::Temperature, { name });
                        if (temperature != nullptr && IsPlausibleTemperature(temperature->value))
                        {
                            cpu.temperature.Set(temperature->value);
                            break;
                        }
                    }
                }
                if (!cpu.clock_ghz.valid)
                {
                    if (const SensorReading* clock = FindSensor(item, SensorKind::Clock, { L"Cores (Average)" }))
                    {
                        if (clock->value > 0.f)
                            cpu.clock_ghz.Set(clock->value / 1000.f);
                    }
                }
                if (!cpu.usage.valid)
                {
                    if (const SensorReading* load = FindSensor(item, SensorKind::Load, { L"CPU Total" }))
                        cpu.usage.Set(load->value);
                }
                break;
            }
            case HardwareKind::Memory:
            {
                if (!(item.name == L"Total Memory" || item.name == L"Virtual Memory" || item.name == L"Generic Memory"))
                    dimm_names.push_back(item.name);
                for (const auto& sensor : item.sensors)
                {
                    if (sensor.type != SensorKind::Temperature || !sensor.has_value || sensor.name.find(L"Limit") != std::wstring::npos
                        || !IsPlausibleTemperature(sensor.value))
                        continue;
                    ram.dimm_temperatures.push_back(MakeSensorValue(sensor));
                }
                break;
            }
            case HardwareKind::Storage:
            {
                DetailDrive drive;
                drive.model = item.name;
                for (const auto& sensor : item.sensors)
                {
                    if (!sensor.has_value)
                        continue;
                    if (sensor.type == SensorKind::Temperature && !drive.temperature.valid && IsPlausibleTemperature(sensor.value))
                        drive.temperature.Set(sensor.value);
                    else if (sensor.type == SensorKind::Level && sensor.name == L"Percentage Used")
                        drive.life.Set((std::max)(0.f, 100.f - sensor.value));
                    else if (sensor.type == SensorKind::Level && sensor.name == L"Remaining Life" && !drive.life.valid)
                        drive.life.Set(sensor.value);
                    else if (sensor.type == SensorKind::Throughput && sensor.name == L"Read Rate")
                        drive.read_rate.Set(sensor.value);
                    else if (sensor.type == SensorKind::Throughput && sensor.name == L"Write Rate")
                        drive.write_rate.Set(sensor.value);
                    else if (sensor.type == SensorKind::Load && sensor.name == L"Total Activity")
                        drive.activity.Set(sensor.value);
                }
                board.storage_sensors.push_back(std::move(drive));
                break;
            }
            case HardwareKind::Motherboard:
                if (motherboard < 0)
                {
                    motherboard = i;
                    lhm_board_name = item.name;
                }
                break;
            default:
                break;
            }
        }
        if (!dimm_names.empty())
            lhm_dimm_names = dimm_names;

        //GPU
        int gpu_index = SelectGpu(snapshot);
        if (gpu_index >= 0)
        {
            const HardwareItem& item = snapshot.hardware[gpu_index];
            lhm_gpu_name = item.name;
            if (!gpu.usage.valid)
            {
                if (const SensorReading* load = FindSensor(item, SensorKind::Load, { L"GPU Core" }))
                    gpu.usage.Set(load->value);
            }
            if (!gpu.temperature.valid)
            {
                if (const SensorReading* temperature = FindSensor(item, SensorKind::Temperature, { L"GPU Core" }))
                {
                    if (temperature->value > 0.f)
                        gpu.temperature.Set(temperature->value);
                }
            }
            if (const SensorReading* hot_spot = FindSensor(item, SensorKind::Temperature, { L"GPU Hot Spot", L"GPU Hotspot" }))
            {
                if (hot_spot->value > 0.f)
                    gpu.hot_spot.Set(hot_spot->value);
            }
            if (const SensorReading* power = FindSensor(item, SensorKind::Power, { L"GPU Package", L"GPU Power", L"GPU Board Power", L"GPU Core" }))
                gpu.power.Set(power->value);
            const SensorReading* used = FindSensor(item, SensorKind::SmallData, { L"GPU Memory Used", L"D3D Dedicated Memory Used" });
            const SensorReading* total = FindSensor(item, SensorKind::SmallData, { L"GPU Memory Total" });
            const double MB = 1024.0 * 1024.0;
            if (used != nullptr && used->value >= 0.f)
            {
                gpu.vram_used.Set(static_cast<unsigned long long>(used->value * MB));
                double total_mb = (total != nullptr && total->value > 0.f) ? total->value : (gpu.vram_total.valid ? gpu.vram_total.value / MB : 0.0);
                if (total_mb > 0.0)
                    gpu.vram_used_percent.Set(static_cast<float>((std::min)(100.0, used->value * 100.0 / total_mb)));
            }
            if (!gpu.vram_total.valid && total != nullptr && total->value > 0.f)
                gpu.vram_total.Set(static_cast<unsigned long long>(total->value * MB));
            if (const SensorReading* clock = FindSensor(item, SensorKind::Clock, { L"GPU Core" }))
            {
                if (clock->value > 0.f)
                    gpu.core_clock_mhz.Set(clock->value);
            }
            if (const SensorReading* clock = FindSensor(item, SensorKind::Clock, { L"GPU Memory" }))
            {
                if (clock->value > 0.f)
                    gpu.memory_clock_mhz.Set(clock->value);
            }
            for (const auto& sensor : item.sensors)
            {
                if (sensor.type == SensorKind::Fan && sensor.has_value && sensor.value >= 0.f && (!gpu.fan_rpm.valid || sensor.value > gpu.fan_rpm.value))
                    gpu.fan_rpm.Set(sensor.value);
            }
            ApplyGpuDetails(item, gpu);
        }

        //Board: the sensors of the SuperIO / embedded controller items under the motherboard
        if (motherboard >= 0)
        {
            std::vector<DetailSensorValue> named_temperatures, generic_temperatures, fans;
            std::vector<const SensorReading*> voltages;
            for (int i = 0; i < static_cast<int>(snapshot.hardware.size()); i++)
            {
                if (!IsDescendant(snapshot, i, motherboard))
                    continue;
                const HardwareItem& item = snapshot.hardware[i];
                if (item.type == HardwareKind::SuperIO && !board.chip.valid)
                    board.chip.Set(item.name);
                for (const auto& sensor : item.sensors)
                {
                    if (!sensor.has_value)
                        continue;
                    if (sensor.type == SensorKind::Temperature && IsPlausibleTemperature(sensor.value))
                        (IsGenericChannelName(sensor.name) ? generic_temperatures : named_temperatures).push_back(MakeSensorValue(sensor));
                    else if (sensor.type == SensorKind::Fan && sensor.value >= 0.f)
                    {
                        DetailSensorValue fan = MakeSensorValue(sensor);
                        SetFanDuty(item, sensor, fan);
                        fans.push_back(fan);
                    }
                    else if (sensor.type == SensorKind::Voltage)
                        voltages.push_back(&sensor);
                }
            }
            board.temperatures = named_temperatures.empty() ? generic_temperatures : named_temperatures;
            for (const auto& fan : fans)
            {
                if (fan.value > 0.f)
                    board.fans.push_back(fan);
            }
            if (board.fans.empty() && !fans.empty())
                board.fans.push_back(fans.front());

            //LHM channel names of each key voltage (board configurations differ), most specific first
            static const struct { const wchar_t* label; const wchar_t* names[8]; } KEY_VOLTAGES[] =
            {
                { L"CPU core", { L"Vcore", L"CPU Vcore", L"CPU Core", L"CPU VCore" } },
                { L"CPU SoC", { L"CPU SoC", L"VSOC", L"Vcore SoC", L"CPU Vcore SoC", L"SoC", L"VDDCR SoC", L"CPU NB/SoC" } },
                { L"DRAM", { L"DRAM", L"VDIMM", L"DIMM" } },
                { L"+12V", { L"+12V", L"12V", L"+12V Voltage" } },
                { L"+5V", { L"+5V", L"5V", L"+5V Voltage" } },
                { L"+3.3V", { L"+3.3V", L"3.3V", L"3VCC", L"VCC3V", L"+3.3V Voltage" } },
            };
            std::vector<const SensorReading*> key_sensors;
            for (const auto& key : KEY_VOLTAGES)
            {
                const SensorReading* found = nullptr;
                for (const wchar_t* name : key.names)
                {
                    if (name == nullptr)
                        break;
                    for (const SensorReading* sensor : voltages)
                    {
                        if (_wcsicmp(sensor->name.c_str(), name) == 0 && sensor->value > 0.f)
                        {
                            found = sensor;
                            break;
                        }
                    }
                    if (found != nullptr)
                        break;
                }
                //CPU core voltage from the CPU's own sensor (AMD SVI telemetry) if the board has no Vcore channel
                if (found == nullptr && wcscmp(key.label, L"CPU core") == 0)
                {
                    for (const auto& item : snapshot.hardware)
                    {
                        if (item.type == HardwareKind::Cpu)
                        {
                            found = FindSensor(item, SensorKind::Voltage, { L"Core (SVI3 TFN)", L"Core (SVI2 TFN)", L"CPU Core" });
                            break;
                        }
                    }
                }
                if (found != nullptr)
                {
                    board.voltages.push_back(MakeSensorValue(*found, key.label));
                    key_sensors.push_back(found);
                }
            }
            for (const SensorReading* sensor : voltages)
            {
                if (!sensor->has_value || sensor->value <= 0.f)
                    continue;
                DetailSensorValue value = MakeSensorValue(*sensor);
                value.key = std::find(key_sensors.begin(), key_sensors.end(), sensor) != key_sensors.end();
                board.all_voltages.push_back(value);
            }
            if (!board.temperature.valid)
            {
                for (const wchar_t* name : { L"System", L"Motherboard", L"System #1", L"PCH", L"Chipset" })
                {
                    auto iter = std::find_if(board.temperatures.begin(), board.temperatures.end(), [&](const DetailSensorValue& value) {
                        return _wcsicmp(value.name.c_str(), name) == 0;
                    });
                    if (iter != board.temperatures.end())
                    {
                        board.temperature.Set(iter->value);
                        break;
                    }
                }
            }
        }
    }
#endif
    void ApplyStaticCpu(CpuDetail& cpu, const StaticInfo& info) const
    {
        if (info.cpu_cores > 0)
            cpu.cores.Set(info.cpu_cores);
        if (info.cpu_threads > 0)
            cpu.threads.Set(info.cpu_threads);
        if (info.cpu_packages > 0)
            cpu.packages.Set(info.cpu_packages);
        if (!info.cpu_vendor_raw.empty())
            cpu.vendor.Set(CpuVendorName(info.cpu_vendor_raw));
        if (!info.cpu_architecture.empty())
            cpu.architecture.Set(info.cpu_architecture);
        if (!info.cpu_identifier.empty())
            cpu.identifier.Set(info.cpu_identifier);
        if (!info.cpu_socket.empty())
            cpu.socket.Set(info.cpu_socket);
        if (info.cpu_base_mhz > 0)
            cpu.base_clock_mhz.Set(static_cast<float>(info.cpu_base_mhz));
        cpu.l1_data_cache = info.caches[0];
        cpu.l1_instruction_cache = info.caches[1];
        cpu.l2_cache = info.caches[2];
        cpu.l3_cache = info.caches[3];
        if (!info.cpu_name_raw.empty())
        {
            cpu.full_name.Set(info.cpu_name_raw);
            cpu.name.Set(CleanCpuName(info.cpu_name_raw));
        }
    }

    void ApplyStaticGpu(GpuDetail& gpu, const StaticInfo& info) const
    {
        if (!gpu.name.valid && !info.dxgi_gpu_name.empty())
            gpu.name.Set(info.dxgi_gpu_name);
        if (!gpu.vram_total.valid && info.dxgi_gpu_vram > 0)
            gpu.vram_total.Set(info.dxgi_gpu_vram);
        if (info.dxgi_gpu_shared > 0)
            gpu.shared_memory_total.Set(info.dxgi_gpu_shared);
        if (const wchar_t* vendor = GpuVendorName(info.dxgi_vendor_id))
            gpu.vendor.Set(vendor);
        if (!info.dxgi_gpu_name.empty())
            gpu.integrated = info.dxgi_gpu_vram <= 512ULL * 1024 * 1024 && info.dxgi_gpu_shared > 0;
        const std::wstring& version = !info.gpu_driver_version.empty() ? info.gpu_driver_version : info.dxgi_umd_version;
        if (!version.empty())
        {
            gpu.driver_version.Set(version);
            if (info.dxgi_vendor_id == 0x10DE)
            {
                std::wstring nvidia = NvidiaDriverVersion(version);
                if (!nvidia.empty())
                    gpu.driver_version_vendor.Set(nvidia);
            }
        }
        if (!info.gpu_driver_date.empty())
            gpu.driver_date.Set(info.gpu_driver_date);
        if (info.gpu_pcie_max_gen > 0 && info.gpu_pcie_max_width > 0)
        {
            gpu.pcie_max_gen.Set(info.gpu_pcie_max_gen);
            gpu.pcie_max_width.Set(info.gpu_pcie_max_width);
        }
    }

    void ApplyStaticRam(RamDetail& ram, const StaticInfo& info) const
    {
        FillMemoryModules(ram, info);
        if (info.installed_memory > 0)
            ram.installed.Set(info.installed_memory);
    }

    void ApplyStaticBoard(BoardDetail& board, const StaticInfo& info) const
    {
        if (!info.board_manufacturer.empty())
            board.manufacturer.Set(info.board_manufacturer);
        if (!info.board_product.empty())
        {
            board.product.Set(info.board_product);
            std::wstring vendor = ShortVendorName(info.board_manufacturer);
            std::wstring name = info.board_product;
            if (!vendor.empty() && !StartsWithNoCase(name, vendor.c_str()))
                name = vendor + L' ' + name;
            board.name.Set(name);
        }
        if (!info.board_version.empty())
            board.version.Set(info.board_version);
        if (!info.system_manufacturer.empty())
            board.system_manufacturer.Set(info.system_manufacturer);
        if (!info.system_product.empty())
            board.system_product.Set(info.system_product);
        if (!info.bios_vendor.empty())
            board.bios_vendor.Set(info.bios_vendor);
        if (!info.bios_version.empty())
            board.bios_version.Set(info.bios_version);
        if (!info.bios_date.empty())
            board.bios_date.Set(info.bios_date);
    }
};

///////////////////////////////////////////////////////////////////////////////////////////////////
// CDetailData

CDetailData& CDetailData::Instance()
{
    static CDetailData instance;
    return instance;
}

CDetailData::CDetailData()
    : m_impl(std::make_unique<Impl>())
{
    m_impl->ResetHistories(1000);
}

CDetailData::~CDetailData()
{
}

void CDetailData::SetFlyoutOpen(DetailDevice device, bool open)
{
    unsigned int bit = 1u << static_cast<unsigned int>(device);
    if (open)
        m_impl->open_flyouts.fetch_or(bit);
    else
        m_impl->open_flyouts.fetch_and(~bit);
}

bool CDetailData::IsFlyoutOpen(DetailDevice device) const
{
    return m_impl->IsOpen(device);
}

CpuDetail CDetailData::GetCpu() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    CpuDetail result = m_impl->cpu;
    if (m_impl->published_static_ready)
        m_impl->ApplyStaticCpu(result, m_impl->published_static);
    return result;
}

void CDetailData::SetPdhVram(unsigned long long used, unsigned long long total, int percent)
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    m_impl->pdh_vram_used = used;
    m_impl->pdh_vram_total = total;
    m_impl->pdh_vram_percent = percent;
}

GpuDetail CDetailData::GetGpu() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    GpuDetail result = m_impl->gpu;
    if (m_impl->published_static_ready)
        m_impl->ApplyStaticGpu(result, m_impl->published_static);
    //No sensor library (lite build, LHM off): the video memory counter of the taskbar item (PDH, any vendor)
    if (!result.vram_used && m_impl->pdh_vram_percent >= 0)
    {
        result.vram_used.Set(m_impl->pdh_vram_used);
        if (!result.vram_total && m_impl->pdh_vram_total > 0)
            result.vram_total.Set(m_impl->pdh_vram_total);
        result.vram_used_percent.Set(static_cast<float>(m_impl->pdh_vram_percent));
    }
    return result;
}

RamDetail CDetailData::GetRam() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    RamDetail result = m_impl->ram;
    if (m_impl->published_static_ready)
        m_impl->ApplyStaticRam(result, m_impl->published_static);
    return result;
}


namespace
{
    std::wstring TrimAscii(const char* text)
    {
        std::string a = text != nullptr ? text : "";
        while (!a.empty() && (a.back() == ' ' || a.back() == '\t'))
            a.pop_back();
        size_t start = 0;
        while (start < a.size() && a[start] == ' ')
            start++;
        a = a.substr(start);
        std::wstring w;
        for (char ch : a)
            w += static_cast<wchar_t>(static_cast<unsigned char>(ch));
        return w;
    }

    std::wstring BusName(STORAGE_BUS_TYPE bus)
    {
        switch (bus)
        {
        case BusTypeNvme: return L"NVMe";
        case BusTypeSata: return L"SATA";
        case BusTypeAta: return L"ATA";
        case BusTypeUsb: return L"USB";
        case BusTypeSas: return L"SAS";
        case BusTypeScsi: return L"SCSI";
        case BusTypeRAID: return L"RAID";
        case BusTypeSd: return L"SD";
        case BusTypeMmc: return L"MMC";
        case BusType1394: return L"FireWire";
        case BusTypeVirtual:
        case BusTypeFileBackedVirtual: return L"Virtual";
        case BusTypeSpaces: return L"Storage Spaces";
        case BusTypeUfs: return L"UFS";
        default: return L"";
        }
    }

    // Physical drives and their volumes; no administrator rights needed (FILE_ANY_ACCESS queries only)
    std::vector<DetailDrive> EnumerateDrives()
    {
        std::vector<DetailDrive> drives;
        const UINT old_mode = ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
        for (int n = 0; n < 32; n++)
        {
            wchar_t path[64];
            swprintf_s(path, L"\\\\.\\PhysicalDrive%d", n);
            HANDLE h = ::CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                continue;
            DetailDrive d;
            d.number = n;
            STORAGE_PROPERTY_QUERY query{};
            query.PropertyId = StorageDeviceProperty;
            query.QueryType = PropertyStandardQuery;
            BYTE buffer[1024]{};
            DWORD bytes = 0;
            if (::DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), buffer, sizeof(buffer) - 1, &bytes, nullptr)
                && bytes >= sizeof(STORAGE_DEVICE_DESCRIPTOR))
            {
                const auto* desc = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buffer);
                auto text = [&](DWORD offset) { return (offset != 0 && offset < bytes) ? TrimAscii(reinterpret_cast<const char*>(buffer) + offset) : std::wstring(); };
                const std::wstring vendor = text(desc->VendorIdOffset);
                const std::wstring product = text(desc->ProductIdOffset);
                d.model = (vendor.empty() || product.rfind(vendor, 0) == 0) ? product : vendor + L" " + product;
                d.removable = desc->RemovableMedia != FALSE;
                d.bus = BusName(desc->BusType);
            }
            query.PropertyId = StorageDeviceSeekPenaltyProperty;
            DEVICE_SEEK_PENALTY_DESCRIPTOR seek{};
            if (::DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &seek, sizeof(seek), &bytes, nullptr) && bytes >= sizeof(seek))
            {
                d.media_known = true;
                d.ssd = seek.IncursSeekPenalty == FALSE;
            }
            BYTE geometry[256]{};
            if (::DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, geometry, sizeof(geometry), &bytes, nullptr) && bytes >= sizeof(DISK_GEOMETRY_EX) - 1)
                d.size = static_cast<unsigned long long>(reinterpret_cast<const DISK_GEOMETRY_EX*>(geometry)->DiskSize.QuadPart);
            ::CloseHandle(h);
            if (d.model.empty())
                d.model = L"Drive " + std::to_wstring(n);
            drives.push_back(std::move(d));
        }
        wchar_t roots[512]{};
        if (::GetLogicalDriveStringsW(511, roots) > 0)
        {
            for (const wchar_t* root = roots; *root != L'\0'; root += wcslen(root) + 1)
            {
                const UINT type = ::GetDriveTypeW(root);
                if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
                    continue;
                wchar_t volume_path[16];
                swprintf_s(volume_path, L"\\\\.\\%c:", root[0]);
                HANDLE h = ::CreateFileW(volume_path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
                if (h == INVALID_HANDLE_VALUE)
                    continue;
                BYTE buffer[512]{};
                DWORD bytes = 0;
                int disk = -1;
                if (::DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buffer, sizeof(buffer), &bytes, nullptr))
                {
                    const auto* extents = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buffer);
                    if (extents->NumberOfDiskExtents >= 1)
                        disk = static_cast<int>(extents->Extents[0].DiskNumber);
                }
                ::CloseHandle(h);
                DetailVolume v;
                v.root = std::wstring(1, root[0]) + L":";
                wchar_t label[MAX_PATH + 1]{};
                if (::GetVolumeInformationW(root, label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0))
                    v.label = label;
                ULARGE_INTEGER available{}, total{};
                if (::GetDiskFreeSpaceExW(root, &available, &total, nullptr))
                {
                    v.total = total.QuadPart;
                    v.free = available.QuadPart;
                }
                for (auto& d : drives)
                {
                    if (d.number == disk)
                    {
                        d.volumes.push_back(v);
                        break;
                    }
                }
            }
        }
        ::SetErrorMode(old_mode);
        return drives;
    }

    std::wstring ModelKey(const std::wstring& text)
    {
        std::wstring key;
        for (wchar_t ch : text)
        {
            if (std::iswalnum(ch))
                key += static_cast<wchar_t>(std::towlower(ch));
        }
        return key;
    }

    // Windows' drive list, cached for a few seconds (free space changes slowly; an idle HDD is not woken every tick)
    std::vector<DetailDrive> CachedDrives()
    {
        static std::mutex lock;
        static std::vector<DetailDrive> cache;
        static ULONGLONG when = 0;
        std::lock_guard<std::mutex> guard(lock);
        const ULONGLONG now = ::GetTickCount64();
        if (when == 0 || now - when > 5000)
        {
            cache = EnumerateDrives();
            when = now;
        }
        return cache;
    }
}

BoardDetail CDetailData::GetBoard() const
{
    BoardDetail result;
    {
        std::lock_guard<std::mutex> lock(m_impl->lock);
        result = m_impl->board;
        if (m_impl->published_static_ready)
            m_impl->ApplyStaticBoard(result, m_impl->published_static);
    }
    if (!result.drives.empty())
        return result;      // test data
    result.drives = CachedDrives();
    for (auto& drive : result.drives)
    {
        const std::wstring key = ModelKey(drive.model);
        for (const auto& sensors : result.storage_sensors)
        {
            const std::wstring other = ModelKey(sensors.model);
            if (key.empty() || other.empty() || (key.find(other) == std::wstring::npos && other.find(key) == std::wstring::npos))
                continue;
            drive.temperature = sensors.temperature;
            drive.life = sensors.life;
            drive.read_rate = sensors.read_rate;
            drive.write_rate = sensors.write_rate;
            drive.activity = sensors.activity;
            break;
        }
    }
    return result;
}

NetDetail CDetailData::GetNet() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->net;
}

unsigned long long CDetailData::GetTickSequence() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->tick_sequence;
}

DetailSensorState CDetailData::GetSensorState() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->sensor_state;
}

DetailDriverState CDetailData::GetDriverState() const
{
    std::lock_guard<std::mutex> lock(m_impl->lock);
    return m_impl->driver_state;
}

bool CDetailData::IsStaticInfoReady() const
{
    return m_impl->static_shared->ready.load();
}

bool CDetailData::WaitStaticInfo(unsigned int timeout_ms)
{
    StartStaticInfo();
    std::shared_ptr<StaticShared> shared = m_impl->static_shared;
    std::unique_lock<std::mutex> lock(shared->lock);
    return shared->ready_changed.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&]() { return shared->ready.load(); });
}

void CDetailData::OnTodayCounterChanged()
{
    m_impl->today_counter_changed = true;
}

bool CDetailData::IsSensorSnapshotWanted() const
{
#ifdef WITHOUT_TEMPERATURE
    return false;
#else
    return m_impl->IsOpen(DetailDevice::CPU) || m_impl->IsOpen(DetailDevice::GPU) || m_impl->IsOpen(DetailDevice::RAM) || m_impl->IsOpen(DetailDevice::BOARD)
        || m_impl->IsOpen(DetailDevice::FAN) || m_impl->IsOpen(DetailDevice::SENSOR) || m_impl->IsOpen(DetailDevice::DISK) || CheckitRingsSnapshotWanted()
        || CheckitHoverCardSensorsWanted() || CReadingsLogger::Instance().WantsSensorSnapshot();
#endif
}

void CDetailData::StartStaticInfo()
{
    bool expected = false;
    if (!m_impl->static_started.compare_exchange_strong(expected, true))
        return;
    std::shared_ptr<StaticShared> shared = m_impl->static_shared;
    try
    {
        //Detached: it only touches 'shared', which it co-owns, so it may outlive CDetailData at exit
        std::thread([shared]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            GatherStaticInfo(*shared);
        }).detach();
    }
    catch (...)
    {
        {
            std::lock_guard<std::mutex> lock(shared->lock);
            shared->ready = true;       //no thread: everything static stays invalid
        }
        shared->ready_changed.notify_all();
    }
}

void CDetailData::SetTestData(const CpuDetail& cpu, const GpuDetail& gpu, const RamDetail& ram, const BoardDetail& board,
    const NetDetail& net, DetailSensorState state, DetailDriverState driver)
{
    m_impl->static_started = true;      //no WMI thread: the test data has its own names
    std::lock_guard<std::mutex> lock(m_impl->lock);
    m_impl->cpu = cpu;
    m_impl->gpu = gpu;
    m_impl->ram = ram;
    m_impl->board = board;
    m_impl->net = net;
    m_impl->sensor_state = state;
    m_impl->driver_state = driver;
    m_impl->published_static_ready = false;
    m_impl->tick_sequence++;
}

void CDetailData::OnMonitorTick(const TickInput& input)
{
    Impl& impl = *m_impl;
    StartStaticInfo();

    SYSTEMTIME now{};
    GetLocalTime(&now);
    const int interval = (std::max)(1, input.monitor_interval_ms);
    if (interval != impl.interval_ms)
        impl.ResetHistories(interval);
    if (now.wYear != impl.peak_year || now.wMonth != impl.peak_month || now.wDay != impl.peak_day)
        impl.ResetPeaks(now);

    const bool cpu_open = impl.IsOpen(DetailDevice::CPU);
    const bool gpu_open = impl.IsOpen(DetailDevice::GPU);
    const bool ram_open = impl.IsOpen(DetailDevice::RAM);
    const bool net_open = impl.IsOpen(DetailDevice::NET);

    //The static information never changes once it is in: copied and published once, merged in getters
    bool static_just_ready = false;
    if (!impl.static_copied && impl.static_shared->ready.load())
    {
        std::lock_guard<std::mutex> lock(impl.static_shared->lock);
        impl.static_info = impl.static_shared->info;
        impl.static_copied = true;
        static_just_ready = true;
    }
    const StaticInfo& info = impl.static_info;

    CpuDetail cpu;
    GpuDetail gpu;
    RamDetail ram;
    BoardDetail board;
    NetDetail net;

    // ---- Values the app already has ----
    if (input.cpu_usage >= 0)
        cpu.usage.Set(static_cast<float>(input.cpu_usage));
    if (input.cpu_freq_ghz > 0.f)
        cpu.clock_ghz.Set(input.cpu_freq_ghz);
    if (input.cpu_temperature > 0.f)
        cpu.temperature.Set(input.cpu_temperature);
    if (input.gpu_usage >= 0)
        gpu.usage.Set(static_cast<float>(input.gpu_usage));
    if (input.gpu_temperature > 0.f)
        gpu.temperature.Set(input.gpu_temperature);
    if (input.board_temperature > 0.f)
        board.temperature.Set(input.board_temperature);
    cpu.thread_loads = impl.SampleProcessorLoads();
    cpu.uptime_seconds.Set(GetTickCount64() / 1000ULL);

    // ---- GPU PCIe link (GPU flyout open, every 5 s) ----
    if (gpu_open && !info.gpu_instance_id.empty())
    {
        ULONGLONG tick = GetTickCount64();
        if (!impl.gpu_open_last_tick || tick - impl.pcie_tick >= 5000)
        {
            impl.pcie_tick = tick;
            if (!ReadPcieLink(info.gpu_instance_id, impl.pcie_gen, impl.pcie_width, true))
                impl.pcie_gen = impl.pcie_width = 0;
        }
        if (impl.pcie_gen > 0 && impl.pcie_width > 0)
        {
            gpu.pcie_current_gen.Set(impl.pcie_gen);
            gpu.pcie_current_width.Set(impl.pcie_width);
        }
    }
    impl.gpu_open_last_tick = gpu_open;

    // ---- LibreHardwareMonitor snapshot ----
    DetailSensorState sensor_state = DetailSensorState::NotInBuild;
    DetailDriverState driver_state = DetailDriverState::Unknown;
#ifndef WITHOUT_TEMPERATURE
    if (input.lhm_running)
    {
        //A static read (checked once when LibreHardwareMonitor starts)
        switch (OpenHardwareMonitorApi::GetDriverStatus())
        {
        case OpenHardwareMonitorApi::DriverStatus::Available: driver_state = DetailDriverState::Available; break;
        case OpenHardwareMonitorApi::DriverStatus::NotInstalled: driver_state = DetailDriverState::NotInstalled; break;
        case OpenHardwareMonitorApi::DriverStatus::NotAccessible: driver_state = DetailDriverState::NotAccessible; break;
        default: break;
        }
    }
    if (!input.lhm_running)
        sensor_state = DetailSensorState::NotRunning;
    else if (!IsSensorSnapshotWanted())
        sensor_state = DetailSensorState::Idle;
    else if (input.sensors == nullptr || input.sensors->sequence == 0)
        sensor_state = DetailSensorState::Waiting;
    else
    {
        sensor_state = DetailSensorState::Ready;
        //Without the PawnIO driver LHM still lists the CPU's SMU / MSR power and VID sensors, but with 0 W and a fixed VID
        const bool cpu_driver = (driver_state != DetailDriverState::NotInstalled && driver_state != DetailDriverState::NotAccessible);
        impl.ApplySensors(*input.sensors, cpu, gpu, ram, board, info, cpu_driver);
    }
    if (!impl.lhm_gpu_name.empty())
        gpu.name.Set(impl.lhm_gpu_name);
#endif

    // LHM fallback names (ApplyStaticCpu / ApplyStaticBoard override with registry/WMI names when present)
    if (!impl.lhm_cpu_name.empty())
    {
        cpu.full_name.Set(impl.lhm_cpu_name);
        cpu.name.Set(CleanCpuName(impl.lhm_cpu_name));
    }
    if (!impl.lhm_board_name.empty())
        board.name.Set(impl.lhm_board_name);

    // ---- Memory ----
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory) && memory.ullTotalPhys > 0)
    {
        ram.total.Set(memory.ullTotalPhys);
        ram.used.Set(memory.ullTotalPhys - memory.ullAvailPhys);
        ram.available.Set(memory.ullAvailPhys);
        ram.used_percent.Set(static_cast<float>(static_cast<double>(ram.used.value) * 100.0 / static_cast<double>(memory.ullTotalPhys)));
        if (info.installed_memory > 0 && info.installed_memory >= memory.ullTotalPhys)
            ram.hardware_reserved.Set(info.installed_memory - memory.ullTotalPhys);
    }
    PERFORMANCE_INFORMATION performance{};
    performance.cb = sizeof(performance);
    const bool performance_valid = (cpu_open || ram_open) && GetPerformanceInfo(&performance, sizeof(performance)) && performance.PageSize != 0;
    if (performance_valid)
    {
        cpu.process_count.Set(static_cast<int>(performance.ProcessCount));
        cpu.thread_count.Set(static_cast<int>(performance.ThreadCount));
        cpu.handle_count.Set(static_cast<int>(performance.HandleCount));
    }
    if (ram_open)
    {
        if (performance_valid)
        {
            const unsigned long long page = performance.PageSize;
            ram.committed.Set(static_cast<unsigned long long>(performance.CommitTotal) * page);
            ram.commit_limit.Set(static_cast<unsigned long long>(performance.CommitLimit) * page);
            ram.paged_pool.Set(static_cast<unsigned long long>(performance.KernelPaged) * page);
            ram.non_paged_pool.Set(static_cast<unsigned long long>(performance.KernelNonpaged) * page);
        }
        unsigned long long standby = 0, modified = 0, free_bytes = 0;
        if (impl.ReadMemoryLists(standby, modified, free_bytes))
        {
            ram.cached.Set(standby + modified);
            ram.standby.Set(standby);
            ram.modified.Set(modified);
            ram.free.Set(free_bytes);
            if (ram.total.valid && ram.available.valid && ram.total.value >= ram.available.value + modified)
                ram.in_use.Set(ram.total.value - ram.available.value - modified);
        }
        else if (performance_valid)
            ram.cached.Set(static_cast<unsigned long long>(performance.SystemCache) * performance.PageSize);
        unsigned long long page_total = 0, page_used = 0, page_peak = 0;
        int page_count = 0;
        if (impl.ReadPageFiles(page_total, page_used, page_peak, page_count))
        {
            ram.page_file_count.Set(page_count);
            ram.page_file_total.Set(page_total);
            ram.page_file_used.Set(page_used);
            ram.page_file_peak.Set(page_peak);
        }
    }

    // ---- Top processes (only while the CPU or RAM flyout is open) ----
    if (cpu_open || ram_open)
    {
        if (!impl.processes_sampled_last_tick)
        {
            //Start over: CPU times from before the pause would average over the whole pause
            impl.processes.clear();
            impl.last_process_qpc = 0;
        }
        std::vector<DetailProcess> top_cpu, top_memory;
        unsigned long long compressed = 0;
        impl.SampleProcesses(top_cpu, top_memory, compressed);
        if (cpu_open)
            cpu.top_processes = std::move(top_cpu);
        if (ram_open)
        {
            ram.top_processes = std::move(top_memory);
            if (compressed > 0)
                ram.compressed.Set(compressed);
        }
        impl.processes_sampled_last_tick = true;
    }
    else if (impl.processes_sampled_last_tick)
    {
        impl.processes.clear();
        impl.process_buffer.clear();
        impl.process_buffer.shrink_to_fit();
        impl.last_process_qpc = 0;
        impl.processes_sampled_last_tick = false;
    }

    // ---- Network ----
    net.up_speed.Set(input.out_speed);
    net.down_speed.Set(input.in_speed);
    net.today_up.Set(input.today_up);
    net.today_down.Set(input.today_down);
    {
        //Session: what the app's today counter grew by since the last tick (a new day starts it at 0 again)
        const ULONGLONG tick = GetTickCount64();
        const bool rebase = impl.today_counter_changed.exchange(false);
        if (!impl.session_started)
        {
            impl.session_started = true;
            impl.session_start_tick = tick;
        }
        else if (!rebase)
        {
            impl.session_up += input.today_up >= impl.last_today_up ? input.today_up - impl.last_today_up : input.today_up;
            impl.session_down += input.today_down >= impl.last_today_down ? input.today_down - impl.last_today_down : input.today_down;
        }
        impl.last_today_up = input.today_up;
        impl.last_today_down = input.today_down;
        net.session_up.Set(impl.session_up);
        net.session_down.Set(impl.session_down);
        net.session_seconds.Set((tick - impl.session_start_tick) / 1000ULL);
    }
    net.all_connections = input.select_all_connections;
    if (net_open)
    {
        unsigned long long selected = input.select_all_connections ? 0 : input.selected_luid;
        if (selected == 0)
            selected = GetDefaultRouteLuid();
        ULONGLONG tick = GetTickCount64();
        if (!impl.net_open_last_tick || selected != impl.adapters_selected_luid || tick - impl.adapters_tick >= 5000)
        {
            impl.adapters = EnumerateUpAdapters();
            impl.wlan.Query(impl.adapters);
            impl.adapters_tick = tick;
            impl.adapters_selected_luid = selected;
        }
        for (const auto& adapter : impl.adapters)
        {
            if (selected != 0 && adapter.luid == selected)
            {
                DetailAdapter current = adapter;
                current.receive_link_bps.Reset();
                current.transmit_link_bps.Reset();
                if (!ReadIfRow(current, nullptr))
                    current = adapter;
                net.adapter.Set(current);
            }
            else
                net.other_adapters.push_back(adapter);
        }
        //The monitored adapter may be down (not in the "up" list): still name it
        if (!net.adapter.valid && selected != 0)
        {
            DetailAdapter adapter;
            adapter.luid = selected;
            MIB_IF_ROW2 row{};
            row.InterfaceLuid.Value = selected;
            if (GetIfEntry2(&row) == NO_ERROR)
            {
                adapter.friendly_name = row.Alias;
                adapter.description = row.Description;
                adapter.kind = AdapterKind(row.Type, row.InterfaceAndOperStatusFlags.HardwareInterface != FALSE);
                if (IsValidLinkSpeed(row.ReceiveLinkSpeed))
                    adapter.receive_link_bps.Set(row.ReceiveLinkSpeed);
                if (IsValidLinkSpeed(row.TransmitLinkSpeed))
                    adapter.transmit_link_bps.Set(row.TransmitLinkSpeed);
                net.adapter.Set(adapter);
            }
        }
    }
    else if (impl.net_open_last_tick)
    {
        impl.adapters.clear();
        impl.wlan.Close();      //the DLL stays loaded; the WLAN handle is not kept while nobody looks
    }
    impl.net_open_last_tick = net_open;

    // ---- Histories (every tick) ----
    PushHistory(impl.cpu_history, cpu.usage.valid, cpu.usage.value);
    PushHistory(impl.gpu_history, gpu.usage.valid, gpu.usage.value);
    PushHistory(impl.ram_history, ram.used_percent.valid, ram.used_percent.value);
    PushHistory(impl.up_history, true, static_cast<double>(input.out_speed));
    PushHistory(impl.down_history, true, static_cast<double>(input.in_speed));

    // ---- Peaks today ----
    UpdatePeak(impl.peak_cpu_usage, cpu.usage.valid, cpu.usage.value, now);
    UpdatePeak(impl.peak_cpu_temperature, cpu.temperature.valid, cpu.temperature.value, now);
    UpdatePeak(impl.peak_gpu_usage, gpu.usage.valid, gpu.usage.value, now);
    UpdatePeak(impl.peak_gpu_temperature, gpu.temperature.valid, gpu.temperature.value, now);
    UpdatePeak(impl.peak_ram_usage, ram.used_percent.valid, ram.used_percent.value, now);
    {
        //Hottest DIMM: the app's value, or the hottest module of the snapshot
        bool valid = input.memory_temperature > 0.f;
        float value = input.memory_temperature;
        for (const auto& dimm : ram.dimm_temperatures)
        {
            if (!valid || dimm.value > value)
            {
                value = dimm.value;
                valid = true;
            }
        }
        UpdatePeak(impl.peak_ram_temperature, valid, value, now);
    }
    UpdatePeak(impl.peak_board_temperature, board.temperature.valid, board.temperature.value, now);
    UpdatePeak(impl.peak_up, true, static_cast<double>(input.out_speed), now);
    UpdatePeak(impl.peak_down, true, static_cast<double>(input.in_speed), now);

    cpu.usage_history = impl.cpu_history;
    cpu.peak_usage = impl.peak_cpu_usage;
    cpu.peak_temperature = impl.peak_cpu_temperature;
    gpu.usage_history = impl.gpu_history;
    gpu.peak_usage = impl.peak_gpu_usage;
    gpu.peak_temperature = impl.peak_gpu_temperature;
    ram.usage_history = impl.ram_history;
    ram.peak_usage = impl.peak_ram_usage;
    ram.peak_temperature = impl.peak_ram_temperature;
    board.peak_temperature = impl.peak_board_temperature;
    net.up_history = impl.up_history;
    net.down_history = impl.down_history;
    net.peak_up = impl.peak_up;
    net.peak_down = impl.peak_down;

    // ---- Publish ----
    {
        std::lock_guard<std::mutex> lock(impl.lock);
        impl.cpu = std::move(cpu);
        impl.gpu = std::move(gpu);
        impl.ram = std::move(ram);
        impl.board = std::move(board);
        impl.net = std::move(net);
        impl.sensor_state = sensor_state;
        impl.driver_state = driver_state;
        if (static_just_ready)
        {
            impl.published_static = impl.static_info;
            impl.published_static_ready = true;
        }
        impl.tick_sequence++;
    }
}
