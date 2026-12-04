// BluetoothInfo.cpp: the Win32 parts of the Bluetooth tab (see BluetoothInfo.h): adapter, paired devices, battery and its
// history, audio connect / disconnect / sound output, the threads. The WinRT parts are in BluetoothWinRT.cpp.
// No MFC, no precompiled header.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <SetupAPI.h>
#include <devpropdef.h>
#include <cfgmgr32.h>
#include <bluetoothapis.h>
#include <mmdeviceapi.h>
#include <devicetopology.h>
#include <wrl/client.h>
#include "BluetoothInfo.h"
#include "BluetoothWinRT.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "bthprops.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace
{
    // Keys defined here so that no INITGUID translation unit is needed
    const DEVPROPKEY KEY_BLUETOOTH_BATTERY{ { 0x104EA319, 0x6EE2, 0x4701, { 0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5 } }, 2 };
    const DEVPROPKEY KEY_BLUETOOTH_ADDRESS{ { 0x2BD67D8B, 0x8BEB, 0x48D5, { 0x87, 0xE0, 0x6C, 0xDA, 0x34, 0x28, 0x04, 0x0A } }, 1 };
    const DEVPROPKEY KEY_BLUETOOTH_CLASS{ { 0x2BD67D8B, 0x8BEB, 0x48D5, { 0x87, 0xE0, 0x6C, 0xDA, 0x34, 0x28, 0x04, 0x0A } }, 10 };
    const DEVPROPKEY KEY_LMP_VERSION{ { 0xA92F26CA, 0xEDA7, 0x4B1D, { 0x9D, 0xB2, 0x27, 0xB6, 0x8A, 0xA5, 0xA2, 0xEB } }, 4 };
    const DEVPROPKEY KEY_FRIENDLY_NAME{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
    const DEVPROPKEY KEY_DEVICE_DESC{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
    // DEVPKEY_Bluetooth_LastConnectedTime: a FILETIME that holds local time (like stLastUsed), verified on Windows 11
    const DEVPROPKEY KEY_LAST_CONNECTED{ { 0x2BD67D8B, 0x8BEB, 0x48D5, { 0x87, 0xE0, 0x6C, 0xDA, 0x34, 0x28, 0x04, 0x0A } }, 11 };
    const GUID CLASS_BLUETOOTH{ 0xe0cbf06c, 0xcd8b, 0x4647, { 0xbb, 0x8a, 0x26, 0x3b, 0x43, 0xf0, 0xf9, 0x74 } };
    const PROPERTYKEY PKEY_CONTAINER_ID{ { 0x8c7ed206, 0x3f8a, 0x4827, { 0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c } }, 2 };
#ifndef DN_DEVICE_DISCONNECTED
    constexpr ULONG DN_DEVICE_DISCONNECTED = 0x02000000;
#endif

    // KS property for Bluetooth audio (what ToothTray sends): reconnect / disconnect the device's audio profiles
    const GUID KSPROPSETID_BT_AUDIO{ 0x7FA06C40, 0xB8F6, 0x4C7E, { 0x85, 0x56, 0xE8, 0xC3, 0x3A, 0x12, 0xE5, 0x4D } };
    constexpr ULONG BT_ONESHOT_RECONNECT = 0;
    constexpr ULONG BT_ONESHOT_DISCONNECT = 1;
    constexpr ULONG KSPROPERTY_TYPE_GET_ = 0x00000001;
    struct KsIdentifier { GUID Set; ULONG Id; ULONG Flags; };     // KSPROPERTY

    MIDL_INTERFACE("28F54685-06FD-11D2-B27A-00A0C9223196") IKsControlBt : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE KsProperty(KsIdentifier* property, ULONG property_length, void* data, ULONG data_length, ULONG* bytes_returned) = 0;
        virtual HRESULT STDMETHODCALLTYPE KsMethod(KsIdentifier* method, ULONG method_length, void* data, ULONG data_length, ULONG* bytes_returned) = 0;
        virtual HRESULT STDMETHODCALLTYPE KsEvent(KsIdentifier* event, ULONG event_length, void* data, ULONG data_length, ULONG* bytes_returned) = 0;
    };

    // The undocumented IPolicyConfig (Windows 7 and later) that sets the default endpoint, as Sound settings do
    MIDL_INTERFACE("f8679f50-850a-41cf-9c72-430f290290c8") IPolicyConfigBt : public IUnknown
    {
        virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, void**) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, void**) = 0;
        virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, void*, void*) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR device_id, ERole role) = 0;
        virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
    };
    const CLSID CLSID_POLICY_CONFIG_CLIENT{ 0x870af99c, 0x171d, 0x4f9e, { 0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9 } };

    constexpr int64_t FT_SECOND = 10'000'000;
    constexpr int64_t FT_MINUTE = 60 * FT_SECOND;
    constexpr int64_t HISTORY_KEEP = 7 * 24 * 60 * FT_MINUTE;

    int64_t NowFileTime()
    {
        FILETIME ft{};
        GetSystemTimeAsFileTime(&ft);
        return (static_cast<int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    }

    std::wstring AddressString(uint64_t address)
    {
        wchar_t text[16]{};
        swprintf_s(text, L"%012llX", static_cast<unsigned long long>(address & 0xFFFFFFFFFFFFull));
        return text;
    }

    bool ParseAddress(const std::wstring& text, BLUETOOTH_ADDRESS& address)
    {
        if (text.size() != 12)
            return false;
        wchar_t* end = nullptr;
        address.ullLong = wcstoull(text.c_str(), &end, 16);
        return end == text.c_str() + 12;
    }

    std::wstring Lower(std::wstring text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
        return text;
    }

    // stLastUsed of BLUETOOTH_DEVICE_INFO is local time (not UTC as documented): to a UTC FILETIME
    int64_t LocalSystemTimeToUtc(const SYSTEMTIME& local)
    {
        if (local.wYear < 1990)
            return 0;
        SYSTEMTIME utc{};
        FILETIME ft{};
        if (!TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc) || !SystemTimeToFileTime(&utc, &ft))
            return 0;
        return (static_cast<int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    }

    std::wstring StringProperty(HDEVINFO set, SP_DEVINFO_DATA& data, const DEVPROPKEY& key)
    {
        DEVPROPTYPE type{};
        wchar_t buffer[256]{};
        if (!SetupDiGetDevicePropertyW(set, &data, &key, &type, reinterpret_cast<PBYTE>(buffer), sizeof(buffer) - sizeof(wchar_t), nullptr, 0)
            || type != DEVPROP_TYPE_STRING)
            return std::wstring();
        return buffer;
    }

    // An integer property of any width; -1: missing
    int64_t IntProperty(HDEVINFO set, SP_DEVINFO_DATA& data, const DEVPROPKEY& key)
    {
        DEVPROPTYPE type{};
        BYTE buffer[8]{};
        DWORD size{};
        if (!SetupDiGetDevicePropertyW(set, &data, &key, &type, buffer, sizeof(buffer), &size, 0))
            return -1;
        switch (type)
        {
        case DEVPROP_TYPE_BYTE: case DEVPROP_TYPE_SBYTE: return buffer[0];
        case DEVPROP_TYPE_UINT16: case DEVPROP_TYPE_INT16: return *reinterpret_cast<uint16_t*>(buffer);
        case DEVPROP_TYPE_UINT32: case DEVPROP_TYPE_INT32: return *reinterpret_cast<uint32_t*>(buffer);
        case DEVPROP_TYPE_UINT64: case DEVPROP_TYPE_INT64: case DEVPROP_TYPE_FILETIME: return *reinterpret_cast<int64_t*>(buffer);
        default: return -1;
        }
    }

    int64_t NodeLastConnected(HDEVINFO set, SP_DEVINFO_DATA& data)
    {
        const int64_t local = IntProperty(set, data, KEY_LAST_CONNECTED);
        if (local <= 0)
            return 0;
        const FILETIME ft{ static_cast<DWORD>(local), static_cast<DWORD>(local >> 32) };
        SYSTEMTIME st{};
        return FileTimeToSystemTime(&ft, &st) ? LocalSystemTimeToUtc(st) : 0;
    }

    std::wstring InstanceId(HDEVINFO set, SP_DEVINFO_DATA& data)
    {
        wchar_t id[512]{};
        if (!SetupDiGetDeviceInstanceIdW(set, &data, id, static_cast<DWORD>(std::size(id)), nullptr))
            return std::wstring();
        return id;
    }

    std::wstring LmpToVersion(int64_t lmp)
    {
        switch (lmp)
        {
        case 0: return L"1.0b"; case 1: return L"1.1"; case 2: return L"1.2"; case 3: return L"2.0"; case 4: return L"2.1";
        case 5: return L"3.0"; case 6: return L"4.0"; case 7: return L"4.1"; case 8: return L"4.2"; case 9: return L"5.0";
        case 10: return L"5.1"; case 11: return L"5.2"; case 12: return L"5.3"; case 13: return L"5.4"; case 14: return L"6.0";
        case 15: return L"6.1";
        default: return std::wstring();
        }
    }

    // ---- Reading the system ---------------------------------------------------------------------------------------
    struct RawDevice
    {
        Bt::Device device;
        bool classic{};
    };

    // A phone sends its level to a PC through the hands-free audio gateway service (UUID 0x111F) as the "battchg"
    // indicator, 0-5: Windows shows it as 0 / 20 / ... / 100 %. Every other source (headsets, LE Battery Service) is exact.
    int BatteryStep(const std::wstring& instance_id)
    {
        std::wstring id = instance_id;
        for (auto& ch : id)
            ch = static_cast<wchar_t>(towupper(ch));
        return id.find(L"{0000111F-0000-1000-8000-00805F9B34FB}") != std::wstring::npos ? 20 : 0;
    }

    struct NodeInfo         // what the device nodes add: battery (connected only), BLE devices
    {
        std::map<std::wstring, int> battery;            // address -> level (connected devices only)
        std::map<std::wstring, int> battery_step;       // address -> 0 (exact) or 20 (BatteryStep)
        std::vector<Bt::Device> le_devices;              // BTHLE\DEV_ nodes (paired Bluetooth LE devices)
        std::map<std::wstring, Bt::Device> classic_nodes; // BTHENUM\DEV_ nodes (paired classic devices, also while the radio is off)
    };

    void ReadAdapter(Bt::Adapter& adapter)
    {
        BLUETOOTH_FIND_RADIO_PARAMS params{ sizeof(BLUETOOTH_FIND_RADIO_PARAMS) };
        HANDLE radio = nullptr;
        HBLUETOOTH_RADIO_FIND find = BluetoothFindFirstRadio(&params, &radio);
        if (find != nullptr)
        {
            BLUETOOTH_RADIO_INFO info{ sizeof(BLUETOOTH_RADIO_INFO) };
            if (BluetoothGetRadioInfo(radio, &info) == ERROR_SUCCESS)
            {
                adapter.present = true;
                adapter.radio_on = true;
                adapter.computer_name = info.szName;
                adapter.address = AddressString(info.address.ullLong);
            }
            CloseHandle(radio);
            BluetoothFindRadioClose(find);
        }

        //The adapter's device node: its name and the LMP version
        HDEVINFO set = SetupDiGetClassDevsW(&CLASS_BLUETOOTH, nullptr, nullptr, DIGCF_PRESENT);
        if (set != INVALID_HANDLE_VALUE)
        {
            SP_DEVINFO_DATA data{ sizeof(SP_DEVINFO_DATA) };
            for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
            {
                const int64_t lmp = IntProperty(set, data, KEY_LMP_VERSION);
                if (lmp < 0)
                    continue;
                adapter.present = true;
                adapter.version = LmpToVersion(lmp);
                adapter.name = StringProperty(set, data, KEY_FRIENDLY_NAME);
                if (adapter.name.empty())
                    adapter.name = StringProperty(set, data, KEY_DEVICE_DESC);
                break;
            }
            SetupDiDestroyDeviceInfoList(set);
        }
        if (adapter.computer_name.empty())
        {
            wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
            DWORD size = static_cast<DWORD>(std::size(name));
            if (GetComputerNameW(name, &size))
                adapter.computer_name = name;
        }
    }

    std::vector<RawDevice> ReadClassicDevices()
    {
        std::vector<RawDevice> result;
        BLUETOOTH_DEVICE_SEARCH_PARAMS params{ sizeof(BLUETOOTH_DEVICE_SEARCH_PARAMS) };
        params.fReturnAuthenticated = TRUE;
        params.fReturnRemembered = TRUE;
        params.fReturnConnected = TRUE;
        params.fIssueInquiry = FALSE;
        BLUETOOTH_DEVICE_INFO info{ sizeof(BLUETOOTH_DEVICE_INFO) };
        HBLUETOOTH_DEVICE_FIND find = BluetoothFindFirstDevice(&params, &info);
        if (find == nullptr)
            return result;
        do
        {
            if (info.fAuthenticated || info.fRemembered)
            {
                RawDevice raw;
                raw.classic = true;
                raw.device.address = AddressString(info.Address.ullLong);
                raw.device.name = info.szName;
                raw.device.kind = Bt::KindFromClass(info.ulClassofDevice);
                raw.device.connected = info.fConnected != FALSE;
                raw.device.last_used = LocalSystemTimeToUtc(info.stLastUsed);
                if (raw.device.name.empty())
                    raw.device.name = raw.device.address;
                result.push_back(std::move(raw));
            }
            info = BLUETOOTH_DEVICE_INFO{ sizeof(BLUETOOTH_DEVICE_INFO) };
        } while (BluetoothFindNextDevice(find, &info));
        BluetoothFindDeviceClose(find);
        return result;
    }

    bool IsClassicConnected(const std::wstring& address)
    {
        BLUETOOTH_ADDRESS wanted{};
        if (!ParseAddress(address, wanted))
            return false;
        bool connected = false;
        BLUETOOTH_DEVICE_SEARCH_PARAMS params{ sizeof(BLUETOOTH_DEVICE_SEARCH_PARAMS) };
        params.fReturnAuthenticated = TRUE;
        params.fReturnRemembered = TRUE;
        params.fReturnConnected = TRUE;
        BLUETOOTH_DEVICE_INFO info{ sizeof(BLUETOOTH_DEVICE_INFO) };
        HBLUETOOTH_DEVICE_FIND find = BluetoothFindFirstDevice(&params, &info);
        if (find == nullptr)
            return false;
        do
        {
            if (info.Address.ullLong == wanted.ullLong)
            {
                connected = info.fConnected != FALSE;
                break;
            }
            info = BLUETOOTH_DEVICE_INFO{ sizeof(BLUETOOTH_DEVICE_INFO) };
        } while (BluetoothFindNextDevice(find, &info));
        BluetoothFindDeviceClose(find);
        return connected;
    }

    NodeInfo ReadNodes(const std::set<std::wstring>& classic_connected)
    {
        NodeInfo result;
        HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        if (set == INVALID_HANDLE_VALUE)
            return result;
        SP_DEVINFO_DATA data{ sizeof(SP_DEVINFO_DATA) };
        for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
        {
            const std::wstring id = InstanceId(set, data);
            const bool classic = _wcsnicmp(id.c_str(), L"BTHENUM\\", 8) == 0;
            const bool le = _wcsnicmp(id.c_str(), L"BTHLE\\", 6) == 0 || _wcsnicmp(id.c_str(), L"BTHLEDEVICE\\", 12) == 0;
            if (!classic && !le)
                continue;
            std::wstring address = StringProperty(set, data, KEY_BLUETOOTH_ADDRESS);
            if (address.size() != 12)
                continue;
            std::transform(address.begin(), address.end(), address.begin(), [](wchar_t c) { return static_cast<wchar_t>(towupper(c)); });

            bool connected = false;
            if (classic)
                connected = classic_connected.count(address) != 0;
            else
            {
                ULONG status{}, problem{};
                connected = CM_Get_DevNode_Status(&status, &problem, data.DevInst, 0) == CR_SUCCESS && (status & DN_DEVICE_DISCONNECTED) == 0;
            }

            //The device node itself (not a service of it): the paired device
            if (_wcsnicmp(id.c_str(), L"BTHLE\\DEV_", 10) == 0 || _wcsnicmp(id.c_str(), L"BTHENUM\\DEV_", 12) == 0)
            {
                Bt::Device device;
                device.address = address;
                device.name = StringProperty(set, data, KEY_FRIENDLY_NAME);
                if (device.name.empty())
                    device.name = StringProperty(set, data, KEY_DEVICE_DESC);
                if (device.name.empty())
                    device.name = address;
                device.connected = connected;
                device.last_used = NodeLastConnected(set, data);
                if (classic)
                {
                    const int64_t cod = IntProperty(set, data, KEY_BLUETOOTH_CLASS);
                    if (cod >= 0)
                        device.kind = Bt::KindFromClass(static_cast<uint32_t>(cod));
                    result.classic_nodes[address] = device;
                }
                else
                    result.le_devices.push_back(device);
            }

            DEVPROPTYPE type{};
            BYTE level{};
            if (connected && SetupDiGetDevicePropertyW(set, &data, &KEY_BLUETOOTH_BATTERY, &type, &level, sizeof(level), nullptr, 0) && type == DEVPROP_TYPE_BYTE)
            {
                const int percent = (std::min)(100, static_cast<int>(level));
                const int step = BatteryStep(id);
                //An exact level wins over a stepped one; else the highest
                auto it = result.battery.find(address);
                const bool better = it == result.battery.end()
                    || (step == 0 && result.battery_step[address] != 0)
                    || (step == result.battery_step[address] && percent > it->second);
                if (better)
                {
                    result.battery[address] = percent;
                    result.battery_step[address] = step;
                }
            }
        }
        SetupDiDestroyDeviceInfoList(set);
        return result;
    }

    // The paired devices from their device nodes in any state (BTHENUM\DEV_ / BTHLE\DEV_): for when the radio is off
    std::vector<Bt::Device> PairedNodesAnyState()
    {
        std::vector<Bt::Device> result;
        for (const wchar_t* enumerator : { L"BTHENUM", L"BTHLE" })
        {
            HDEVINFO set = SetupDiGetClassDevsW(nullptr, enumerator, nullptr, DIGCF_ALLCLASSES);
            if (set == INVALID_HANDLE_VALUE)
                continue;
            SP_DEVINFO_DATA data{ sizeof(SP_DEVINFO_DATA) };
            for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
            {
                const std::wstring id = InstanceId(set, data);
                if (id.find(L"\\DEV_") == std::wstring::npos)
                    continue;
                Bt::Device device;
                device.address = StringProperty(set, data, KEY_BLUETOOTH_ADDRESS);
                if (device.address.size() != 12)
                    continue;
                std::transform(device.address.begin(), device.address.end(), device.address.begin(), [](wchar_t c) { return static_cast<wchar_t>(towupper(c)); });
                if (std::any_of(result.begin(), result.end(), [&](const Bt::Device& d) { return d.address == device.address; }))
                    continue;       // a dual-mode device has both nodes
                device.name = StringProperty(set, data, KEY_FRIENDLY_NAME);
                if (device.name.empty())
                    device.name = StringProperty(set, data, KEY_DEVICE_DESC);
                if (device.name.empty())
                    device.name = device.address;
                const int64_t cod = IntProperty(set, data, KEY_BLUETOOTH_CLASS);
                if (cod >= 0)
                    device.kind = Bt::KindFromClass(static_cast<uint32_t>(cod));
                device.last_used = NodeLastConnected(set, data);
                result.push_back(device);
            }
            SetupDiDestroyDeviceInfoList(set);
        }
        return result;
    }

    // ---- Audio endpoints --------------------------------------------------------------------------------------------
    struct Endpoint
    {
        std::wstring id;
        EDataFlow flow{ eRender };
        DWORD state{};
        std::vector<std::wstring> filters;      // KS filter device ids ("{2}.\\?\bthenum#...7ce91397a212_c00000000#...")
        std::wstring container;                 // PKEY_Device_ContainerId
    };

    std::wstring GuidString(const GUID& guid)
    {
        wchar_t text[64]{};
        StringFromGUID2(guid, text, static_cast<int>(std::size(text)));
        return Lower(text);
    }

    // The KS filters an endpoint is wired to (the ToothTray way: endpoint topology -> connector -> connected part)
    std::vector<std::wstring> EndpointFilters(IMMDevice* endpoint)
    {
        std::vector<std::wstring> result;
        ComPtr<IDeviceTopology> topology;
        if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(topology.GetAddressOf()))))
            return result;
        UINT count{};
        if (FAILED(topology->GetConnectorCount(&count)))
            return result;
        for (UINT i = 0; i < count; i++)
        {
            ComPtr<IConnector> connector, other;
            if (FAILED(topology->GetConnector(i, &connector)) || FAILED(connector->GetConnectedTo(&other)))
                continue;
            ComPtr<IPart> part;
            ComPtr<IDeviceTopology> filter;
            LPWSTR id = nullptr;
            if (FAILED(other.As(&part)) || FAILED(part->GetTopologyObject(&filter)) || FAILED(filter->GetDeviceId(&id)))
                continue;
            result.push_back(Lower(id));
            CoTaskMemFree(id);
        }
        return result;
    }

    std::mutex g_filter_cache_lock;
    std::map<std::wstring, std::vector<std::wstring>> g_filter_cache;      // endpoint id -> filters (the wiring doesn't change)

    std::vector<Endpoint> ReadEndpoints(IMMDeviceEnumerator* enumerator)
    {
        std::vector<Endpoint> result;
        ComPtr<IMMDeviceCollection> collection;
        if (FAILED(enumerator->EnumAudioEndpoints(eAll, DEVICE_STATEMASK_ALL, &collection)))
            return result;
        UINT count{};
        collection->GetCount(&count);
        for (UINT i = 0; i < count; i++)
        {
            ComPtr<IMMDevice> device;
            LPWSTR id = nullptr;
            if (FAILED(collection->Item(i, &device)) || FAILED(device->GetId(&id)))
                continue;
            Endpoint endpoint;
            endpoint.id = id;
            CoTaskMemFree(id);
            device->GetState(&endpoint.state);
            ComPtr<IMMEndpoint> mm;
            if (SUCCEEDED(device.As(&mm)))
                mm->GetDataFlow(&endpoint.flow);
            ComPtr<IPropertyStore> store;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)))
            {
                PROPVARIANT value;
                PropVariantInit(&value);
                if (SUCCEEDED(store->GetValue(PKEY_CONTAINER_ID, &value)) && value.vt == VT_CLSID && value.puuid != nullptr)
                    endpoint.container = GuidString(*value.puuid);
                PropVariantClear(&value);
            }
            {
                std::lock_guard<std::mutex> lock(g_filter_cache_lock);
                auto it = g_filter_cache.find(endpoint.id);
                if (it != g_filter_cache.end())
                    endpoint.filters = it->second;
            }
            if (endpoint.filters.empty())
            {
                endpoint.filters = EndpointFilters(device.Get());
                if (!endpoint.filters.empty())
                {
                    std::lock_guard<std::mutex> lock(g_filter_cache_lock);
                    g_filter_cache[endpoint.id] = endpoint.filters;
                }
            }
            result.push_back(std::move(endpoint));
        }
        return result;
    }

    // A Bluetooth KS filter of this device: "bthenum#" (A2DP) or "bthhfenum#" (hands-free) with the address in it
    bool IsDeviceFilter(const std::wstring& filter, const std::wstring& lower_address)
    {
        if (filter.find(L"bthenum#") == std::wstring::npos && filter.find(L"bthhfenum#") == std::wstring::npos && filter.find(L"bthledevice#") == std::wstring::npos)
            return false;
        return filter.find(lower_address) != std::wstring::npos;
    }

    // The endpoints that belong to the device: by the address in a KS filter id; else by the container id
    std::vector<const Endpoint*> DeviceEndpoints(const std::vector<Endpoint>& endpoints, const std::wstring& address, const std::wstring& container)
    {
        std::vector<const Endpoint*> result;
        const std::wstring lower = Lower(address);
        for (const Endpoint& endpoint : endpoints)
        {
            const bool by_filter = std::any_of(endpoint.filters.begin(), endpoint.filters.end(), [&](const std::wstring& f) { return IsDeviceFilter(f, lower); });
            const bool by_container = !container.empty() && endpoint.container == container;
            if (by_filter || by_container)
                result.push_back(&endpoint);
        }
        return result;
    }

    // Container ids of the paired devices (BTHENUM\DEV_ / BTHLE\DEV_ nodes): address -> "{...}" (lower case)
    std::map<std::wstring, std::wstring> DeviceContainers()
    {
        std::map<std::wstring, std::wstring> result;
        const DEVPROPKEY key_container{ { 0x8c7ed206, 0x3f8a, 0x4827, { 0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c } }, 2 };
        for (const wchar_t* enumerator : { L"BTHENUM", L"BTHLE" })
        {
            HDEVINFO set = SetupDiGetClassDevsW(nullptr, enumerator, nullptr, DIGCF_ALLCLASSES);
            if (set == INVALID_HANDLE_VALUE)
                continue;
            SP_DEVINFO_DATA data{ sizeof(SP_DEVINFO_DATA) };
            for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
            {
                const std::wstring id = InstanceId(set, data);
                if (id.find(L"\\DEV_") == std::wstring::npos)
                    continue;
                std::wstring address = StringProperty(set, data, KEY_BLUETOOTH_ADDRESS);
                DEVPROPTYPE type{};
                GUID guid{};
                if (address.size() == 12 && SetupDiGetDevicePropertyW(set, &data, &key_container, &type, reinterpret_cast<PBYTE>(&guid), sizeof(guid), nullptr, 0) && type == DEVPROP_TYPE_GUID)
                {
                    std::transform(address.begin(), address.end(), address.begin(), [](wchar_t c) { return static_cast<wchar_t>(towupper(c)); });
                    result[address] = GuidString(guid);
                }
            }
            SetupDiDestroyDeviceInfoList(set);
        }
        return result;
    }

    std::wstring DefaultOutputId(IMMDeviceEnumerator* enumerator)
    {
        ComPtr<IMMDevice> device;
        LPWSTR id = nullptr;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || FAILED(device->GetId(&id)))
            return std::wstring();
        std::wstring result = id;
        CoTaskMemFree(id);
        return result;
    }

    // Sends the one-shot reconnect / disconnect to every Bluetooth KS filter of the device. True: at least one accepted it.
    bool SendOneShot(IMMDeviceEnumerator* enumerator, const std::vector<const Endpoint*>& endpoints, const std::wstring& address, ULONG property, HRESULT& last)
    {
        std::set<std::wstring> filters;
        const std::wstring lower = Lower(address);
        for (const Endpoint* endpoint : endpoints)
            for (const std::wstring& f : endpoint->filters)
                if (IsDeviceFilter(f, lower))
                    filters.insert(f);
        bool any = false;
        last = E_FAIL;
        for (const std::wstring& f : filters)
        {
            ComPtr<IMMDevice> device;
            ComPtr<IKsControlBt> control;
            HRESULT hr = enumerator->GetDevice(f.c_str(), &device);
            if (SUCCEEDED(hr))
                hr = device->Activate(__uuidof(IKsControlBt), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(control.GetAddressOf()));
            if (SUCCEEDED(hr))
            {
                KsIdentifier ks{ KSPROPSETID_BT_AUDIO, property, KSPROPERTY_TYPE_GET_ };
                ULONG returned{};
                hr = control->KsProperty(&ks, sizeof(ks), nullptr, 0, &returned);
            }
            last = hr;
            if (SUCCEEDED(hr))
                any = true;
        }
        return any;
    }

    struct ComScope
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComScope()
        {
            CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(enumerator.GetAddressOf()));
        }
    };

    std::wstring HistoryLine(const std::wstring& address, const Bt::BatterySample& s)
    {
        wchar_t line[64]{};
        swprintf_s(line, L"%s %lld %d\n", address.c_str(), static_cast<long long>(s.time), s.percent);
        return line;
    }
}

namespace Bt
{
    Kind KindFromClass(uint32_t cod)
    {
        const uint32_t major = (cod >> 8) & 0x1F;
        const uint32_t minor = (cod >> 2) & 0x3F;
        switch (major)
        {
        case 0x01: return Kind::Computer;
        case 0x02: return Kind::Phone;
        case 0x04:      // audio / video
            switch (minor)
            {
            case 0x01: case 0x02: return Kind::Headset;         // wearable headset, hands-free
            case 0x06: return Kind::Headphones;
            case 0x05: case 0x07: case 0x0A: return Kind::Speaker;  // loudspeaker, portable audio, HiFi
            case 0x08: return Kind::CarAudio;
            case 0x09: case 0x0E: case 0x0F: case 0x10: case 0x11: return Kind::TV;  // set-top box, monitor, display (+ speaker)
            case 0x12: return Kind::Gamepad;                     // gaming toy
            default: return Kind::Other;
            }
        case 0x05:      // peripheral
        {
            const uint32_t type = minor & 0x0F;
            if (type == 0x01 || type == 0x02)
                return Kind::Gamepad;                            // joystick, gamepad
            const uint32_t input = (minor >> 4) & 0x03;
            if (input == 0x01 || input == 0x03)
                return Kind::Keyboard;                           // keyboard, combo
            if (input == 0x02)
                return Kind::Mouse;
            return Kind::Other;
        }
        case 0x07:      // wearable
            return minor == 0x01 ? Kind::Watch : Kind::Other;
        default:
            return Kind::Other;
        }
    }

    struct CBluetooth::Impl
    {
        mutable std::mutex lock;
        Snapshot snap;
        std::map<std::wstring, std::vector<BatterySample>> history;
        std::wstring data_file;
        bool history_dirty{};
        int64_t last_save{};
        std::map<std::wstring, int64_t> connected_since;
        std::map<std::wstring, std::wstring> containers;       // address -> container id (lower case)
        bool first_poll{ true };
        int polls{};

        bool started{};
        bool stop{};
        bool fast{};
        bool poll_wake{};
        std::thread poll_thread, action_thread, pair_thread;
        std::condition_variable poll_cv, action_cv, pair_cv, stop_cv;
        std::deque<std::function<void()>> actions, pair_tasks;
        bool action_running{};
        std::shared_ptr<std::atomic<bool>> pair_cancel = std::make_shared<std::atomic<bool>>(false);

        // ---- helpers (call without the lock unless named ...Locked) ----
        void Changed() { snap.version++; }      // with the lock

        // Waits `ms` or until Stop; true: stopping
        bool WaitStop(int ms)
        {
            std::unique_lock<std::mutex> l(lock);
            return stop_cv.wait_for(l, std::chrono::milliseconds(ms), [this] { return stop; });
        }

        void WakePoll()
        {
            {
                std::lock_guard<std::mutex> l(lock);
                poll_wake = true;
            }
            poll_cv.notify_all();
        }

        void SetError(const std::wstring& error)
        {
            std::lock_guard<std::mutex> l(lock);
            snap.last_error = error;
            Changed();
        }

        bool FindDevice(const std::wstring& address, Device& device) const
        {
            std::lock_guard<std::mutex> l(lock);
            for (const Device& d : snap.devices)
                if (d.address == address)
                {
                    device = d;
                    return true;
                }
            return false;
        }

        void Poll(IMMDeviceEnumerator* enumerator)
        {
            Snapshot fresh;
            ReadAdapter(fresh.adapter);
            const Rt::RadioInfo radio = Rt::GetRadio();
            if (radio.found)
            {
                fresh.adapter.present = true;
                fresh.adapter.radio_on = radio.on;
                fresh.adapter.radio_controllable = radio.allowed;
            }

            std::vector<RawDevice> classic = ReadClassicDevices();
            std::set<std::wstring> classic_connected;
            for (const RawDevice& r : classic)
                if (r.device.connected)
                    classic_connected.insert(r.device.address);
            NodeInfo nodes = ReadNodes(classic_connected);

            std::vector<Device> devices;
            for (RawDevice& r : classic)
                devices.push_back(r.device);
            //Paired classic devices the radio API doesn't list (radio off): from their device nodes
            for (auto& [address, node] : nodes.classic_nodes)
            {
                if (std::none_of(devices.begin(), devices.end(), [&](const Device& d) { return d.address == address; }))
                {
                    Device d = node;
                    d.connected = false;
                    devices.push_back(d);
                }
            }
            //Bluetooth LE devices (a dual-mode device already listed as classic is not added again; it counts as
            //connected when either side is)
            for (const Device& le : nodes.le_devices)
            {
                auto same = std::find_if(devices.begin(), devices.end(), [&](const Device& d) { return d.address == le.address; });
                if (same == devices.end())
                {
                    devices.push_back(le);
                    devices.back().le_only = true;
                }
            }
            if (!fresh.adapter.radio_on)
                for (Device& d : devices)
                    d.connected = false;
            //Audio
            std::vector<Endpoint> endpoints;
            std::wstring default_output;
            if (enumerator != nullptr)
            {
                bool refresh = false;
                {
                    std::lock_guard<std::mutex> l(lock);
                    refresh = containers.empty() || polls % 20 == 0;
                }
                if (refresh)
                {
                    auto fresh_containers = DeviceContainers();
                    std::lock_guard<std::mutex> l(lock);
                    containers = std::move(fresh_containers);
                }
                endpoints = ReadEndpoints(enumerator);
                default_output = DefaultOutputId(enumerator);
            }
            std::map<std::wstring, std::wstring> containers_now;
            {
                std::lock_guard<std::mutex> l(lock);
                polls++;
                containers_now = containers;    // the action thread reads (and this poll replaces) it under the lock
            }
            for (Device& d : devices)
            {
                auto battery = nodes.battery.find(d.address);
                d.battery = d.connected && battery != nodes.battery.end() ? battery->second : -1;
                auto step = nodes.battery_step.find(d.address);
                d.battery_step = d.battery >= 0 && step != nodes.battery_step.end() ? step->second : 0;
                auto container = containers_now.find(d.address);
                const auto own = DeviceEndpoints(endpoints, d.address, container == containers_now.end() ? std::wstring() : container->second);
                //Audio: the device has a Bluetooth playback or recording endpoint (kept while it is away, state "unplugged").
                //Matched by its address in the A2DP filter id or by its container id (the hands-free filter id
                //"bthhfenum#bthhfpaudio#..." has no address in it)
                d.audio = !own.empty();
                d.default_output = !default_output.empty() && std::any_of(own.begin(), own.end(), [&](const Endpoint* e) { return e->id == default_output; });
            }

            //Radio off: Windows lists no classic device and their nodes are not present (the BTHLE ones may still be, with
            //less detail). Keep the devices known (this session, else from the device nodes in any state) as they were,
            //disconnected, as Settings does; and the radio's address / name.
            if (fresh.adapter.present && !fresh.adapter.radio_on)
            {
                std::vector<Device> known;
                {
                    std::lock_guard<std::mutex> l(lock);
                    known = snap.devices;
                    if (fresh.adapter.address.empty())
                    {
                        fresh.adapter.address = snap.adapter.address;
                        if (!snap.adapter.computer_name.empty())
                            fresh.adapter.computer_name = snap.adapter.computer_name;
                    }
                }
                if (known.empty())
                    known = PairedNodesAnyState();
                for (Device& k : known)
                {
                    k.connected = false;
                    k.battery = -1;
                    k.connected_since = 0;
                    auto same = std::find_if(devices.begin(), devices.end(), [&](const Device& d) { return d.address == k.address; });
                    if (same != devices.end())
                    {
                        k.default_output = same->default_output;
                        k.audio = k.audio || same->audio;
                        *same = k;
                    }
                    else
                        devices.push_back(k);
                }
            }

            const int64_t now = NowFileTime();
            std::vector<std::pair<std::wstring, std::vector<BatterySample>>> to_save; bool save = false;
            {
                std::lock_guard<std::mutex> l(lock);
                if (stop)
                    return;
                for (Device& d : devices)
                {
                    if (d.connected)
                    {
                        auto it = connected_since.find(d.address);
                        if (it == connected_since.end())
                            it = connected_since.emplace(d.address, first_poll ? d.last_used : now).first;
                        d.connected_since = it->second;
                        if (d.battery >= 0)
                        {
                            auto& samples = history[d.address];
                            const bool add = samples.empty() || (now - samples.back().time >= FT_MINUTE
                                && (samples.back().percent != d.battery || now - samples.back().time >= 10 * FT_MINUTE));
                            if (add)
                            {
                                samples.push_back({ now, d.battery });
                                while (!samples.empty() && samples.front().time < now - HISTORY_KEEP)
                                    samples.erase(samples.begin());
                                history_dirty = true;
                            }
                        }
                    }
                    else
                        connected_since.erase(d.address);
                }
                first_poll = false;
                std::sort(devices.begin(), devices.end(), [](const Device& a, const Device& b)
                    {
                        if (a.connected != b.connected)
                            return a.connected;
                        if (a.last_used != b.last_used)
                            return a.last_used > b.last_used;
                        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
                    });
                auto same_device = [](const Device& a, const Device& b)
                    {
                        return a.address == b.address && a.name == b.name && a.kind == b.kind && a.connected == b.connected && a.audio == b.audio
                            && a.default_output == b.default_output && a.battery == b.battery && a.battery_step == b.battery_step && a.last_used == b.last_used && a.connected_since == b.connected_since;
                    };
                const Adapter& o = snap.adapter;
                const Adapter& n = fresh.adapter;
                const bool adapter_same = o.present == n.present && o.radio_on == n.radio_on && o.radio_controllable == n.radio_controllable
                    && o.name == n.name && o.version == n.version && o.computer_name == n.computer_name && o.address == n.address;
                const bool devices_same = devices.size() == snap.devices.size() && std::equal(devices.begin(), devices.end(), snap.devices.begin(), same_device);
                if (!adapter_same || !devices_same)
                {
                    snap.adapter = fresh.adapter;
                    snap.devices = std::move(devices);
                    Changed();
                }
                if (history_dirty && !data_file.empty() && now - last_save >= 5 * FT_MINUTE)
                {
                    to_save.assign(history.begin(), history.end());
                    history_dirty = false;
                    last_save = now;
                    save = true;
                }
            }
            if (save)
                SaveHistory(to_save);       //also when empty: a removed device's samples must not come back
        }

        void SaveHistory(const std::vector<std::pair<std::wstring, std::vector<BatterySample>>>& data)
        {
            std::wstring path;
            {
                std::lock_guard<std::mutex> l(lock);
                path = data_file;
            }
            if (path.empty())
                return;
            const std::wstring temp = path + L".tmp";
            FILE* file = nullptr;
            if (_wfopen_s(&file, temp.c_str(), L"w, ccs=UTF-8") != 0 || file == nullptr)
                return;
            fputws(L"CheckIT Bluetooth battery history 1\n", file);
            for (const auto& [address, samples] : data)
                for (const BatterySample& s : samples)
                    fputws(HistoryLine(address, s).c_str(), file);
            fclose(file);
            MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        }

        void LoadHistory()
        {
            std::wstring path;
            {
                std::lock_guard<std::mutex> l(lock);
                path = data_file;
            }
            if (path.empty())
                return;
            FILE* file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"r, ccs=UTF-8") != 0 || file == nullptr)
                return;
            std::map<std::wstring, std::vector<BatterySample>> loaded;
            const int64_t oldest = NowFileTime() - HISTORY_KEEP;
            wchar_t line[128]{};
            while (fgetws(line, static_cast<int>(std::size(line)), file) != nullptr)
            {
                wchar_t address[16]{};
                long long time{};
                int percent{};
                if (swscanf_s(line, L"%12s %lld %d", address, static_cast<unsigned>(std::size(address)), &time, &percent) == 3
                    && wcslen(address) == 12 && time >= oldest && percent >= 0 && percent <= 100)
                    loaded[address].push_back({ time, percent });
            }
            fclose(file);
            for (auto& [address, samples] : loaded)
                std::sort(samples.begin(), samples.end(), [](const BatterySample& a, const BatterySample& b) { return a.time < b.time; });
            std::lock_guard<std::mutex> l(lock);
            for (auto& [address, samples] : loaded)
            {
                auto& mine = history[address];
                mine.insert(mine.begin(), samples.begin(), samples.end());
            }
        }

        void PollThread()
        {
            Rt::InitThread();
            {
                ComScope com;
                for (;;)
                {
                    Poll(com.enumerator.Get());
                    std::unique_lock<std::mutex> l(lock);
                    const auto interval = fast ? std::chrono::seconds(3) : std::chrono::seconds(30);
                    poll_cv.wait_for(l, interval, [this] { return stop || poll_wake; });
                    poll_wake = false;
                    if (stop)
                        break;
                }
            }
            Rt::ReleaseRadio();     // before the apartment goes (a global WinRT object released after it crashes at exit)
            Rt::UninitThread();
        }

        void ActionThread()
        {
            Rt::InitThread();
            for (;;)
            {
                std::function<void()> action;
                {
                    std::unique_lock<std::mutex> l(lock);
                    action_cv.wait(l, [this] { return stop || !actions.empty(); });
                    if (stop)
                        break;
                    action = std::move(actions.front());
                    actions.pop_front();
                    action_running = true;
                    snap.busy = true;
                    snap.last_error.clear();
                    Changed();
                }
                try { action(); } catch (...) {}
                {
                    std::lock_guard<std::mutex> l(lock);
                    action_running = false;
                    snap.busy = !actions.empty();
                    Changed();
                }
                WakePoll();
            }
            Rt::ReleaseRadio();
            Rt::UninitThread();
        }

        void PairThread()
        {
            Rt::InitThread();
            for (;;)
            {
                std::function<void()> task;
                {
                    std::unique_lock<std::mutex> l(lock);
                    pair_cv.wait(l, [this] { return stop || !pair_tasks.empty(); });
                    if (stop)
                        break;
                    task = std::move(pair_tasks.front());
                    pair_tasks.pop_front();
                }
                try { task(); } catch (...) {}
            }
            try { Rt::StopWatcher(); } catch (...) {}
            Rt::UninitThread();
        }

        void QueueAction(std::function<void()> action)
        {
            {
                std::lock_guard<std::mutex> l(lock);
                if (stop)
                    return;
                actions.push_back(std::move(action));
                snap.busy = true;
                Changed();
            }
            action_cv.notify_all();
        }

        void QueuePair(std::function<void()> task)
        {
            {
                std::lock_guard<std::mutex> l(lock);
                if (stop)
                    return;
                pair_tasks.push_back(std::move(task));
            }
            pair_cv.notify_all();
        }

        Rt::PairSink MakeSink(std::shared_ptr<std::atomic<bool>> cancel)
        {
            Rt::PairSink sink;
            sink.found = [this, cancel](std::vector<Found> found)
                {
                    if (*cancel)
                        return;
                    std::lock_guard<std::mutex> l(lock);
                    if (snap.pairing.stage == PairStage::None)
                        return;
                    snap.pairing.found = std::move(found);
                    Changed();
                };
            sink.stage = [this, cancel](PairStage stage, const std::wstring& pin, const std::wstring& message)
                {
                    if (*cancel)
                        return;
                    {
                        std::lock_guard<std::mutex> l(lock);
                        snap.pairing.stage = stage;
                        snap.pairing.pin = pin;
                        snap.pairing.message = message;
                        Changed();
                    }
                    if (stage == PairStage::Done)
                        WakePoll();
                };
            return sink;
        }

        // ---- actions (on the action thread) ----
        void DoSetRadio(bool on)
        {
            const std::wstring error = Rt::SetRadio(on);
            if (!error.empty())
                SetError(error);
        }

        void DoConnect(const std::wstring& address, bool connect)
        {
            Device device;
            if (!FindDevice(address, device))
                return SetError(L"That device is no longer paired.");
            const std::wstring verb = connect ? L"connect " : L"disconnect ";
            {
                std::lock_guard<std::mutex> l(lock);
                if (!snap.adapter.radio_on)
                {
                    snap.last_error = L"Turn Bluetooth on to " + verb + device.name + L".";
                    Changed();
                    return;
                }
            }
            if (!connect && !IsClassicConnected(address))
                return;     // already disconnected
            ComScope com;
            if (com.enumerator == nullptr)
                return SetError(L"Couldn't " + verb + device.name + L": Windows audio isn't available.");
            const std::vector<Endpoint> endpoints = ReadEndpoints(com.enumerator.Get());
            std::wstring container;
            {
                std::lock_guard<std::mutex> l(lock);
                auto it = containers.find(address);
                if (it != containers.end())
                    container = it->second;
            }
            const auto own = DeviceEndpoints(endpoints, address, container);
            HRESULT hr{};
            if (own.empty() || !SendOneShot(com.enumerator.Get(), own, address, connect ? BT_ONESHOT_RECONNECT : BT_ONESHOT_DISCONNECT, hr))
            {
                if (own.empty())
                    return SetError(L"Couldn't " + verb + device.name + L": CheckIT can connect and disconnect only audio devices.");
                return SetError(connect ? L"Couldn't connect " + device.name + L": it is out of range or off."
                    : L"Couldn't disconnect " + device.name + L".");
            }
            //The request only starts the (dis)connection: wait for it (20 s to connect, 10 s to disconnect)
            const int steps = connect ? 40 : 20;
            for (int i = 0; i < steps; i++)
            {
                if (WaitStop(500))
                    return;
                if (IsClassicConnected(address) == connect)
                    return;
            }
            SetError(connect ? L"Couldn't connect " + device.name + L": it is out of range or off." : L"Couldn't disconnect " + device.name + L".");
        }

        void DoRemove(const std::wstring& address)
        {
            Device device;
            const bool known = FindDevice(address, device);
            BLUETOOTH_ADDRESS bt{};
            if (!ParseAddress(address, bt))
                return SetError(L"That device address isn't valid.");
            const DWORD result = BluetoothRemoveDevice(&bt);
            if (result != ERROR_SUCCESS)
            {
                const std::wstring name = known ? device.name : address;
                SetError(result == ERROR_NOT_FOUND ? name + L" is no longer paired." : L"Couldn't remove " + name + L" (error " + std::to_wstring(result) + L").");
                return;
            }
            std::lock_guard<std::mutex> l(lock);
            history.erase(address);
            history_dirty = true;
        }

        void DoSetSoundOutput(const std::wstring& address)
        {
            Device device;
            if (!FindDevice(address, device))
                return SetError(L"That device is no longer paired.");
            ComScope com;
            if (com.enumerator == nullptr)
                return SetError(L"Couldn't make " + device.name + L" the sound output: Windows audio isn't available.");
            const std::vector<Endpoint> endpoints = ReadEndpoints(com.enumerator.Get());
            std::wstring container;
            {
                std::lock_guard<std::mutex> l(lock);
                auto it = containers.find(address);
                if (it != containers.end())
                    container = it->second;
            }
            const auto own = DeviceEndpoints(endpoints, address, container);
            //An active playback endpoint; the stereo one (A2DP, "bthenum#") before the hands-free one
            const Endpoint* best = nullptr;
            for (const Endpoint* e : own)
            {
                if (e->flow != eRender || e->state != DEVICE_STATE_ACTIVE)
                    continue;
                const bool stereo = std::any_of(e->filters.begin(), e->filters.end(), [](const std::wstring& f) { return f.find(L"bthenum#") != std::wstring::npos; });
                if (best == nullptr || stereo)
                    best = e;
                if (stereo)
                    break;
            }
            if (best == nullptr)
                return SetError(L"Connect " + device.name + L" first to play sound on it.");
            ComPtr<IPolicyConfigBt> policy;
            HRESULT hr = CoCreateInstance(CLSID_POLICY_CONFIG_CLIENT, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfigBt), reinterpret_cast<void**>(policy.GetAddressOf()));
            if (SUCCEEDED(hr))
                for (ERole role : { eConsole, eMultimedia, eCommunications })
                {
                    const HRESULT r = policy->SetDefaultEndpoint(best->id.c_str(), role);
                    if (FAILED(r))
                        hr = r;
                }
            if (FAILED(hr))
                SetError(L"Couldn't make " + device.name + L" the sound output.");
        }
    };

    CBluetooth& CBluetooth::Instance()
    {
        static CBluetooth s_instance;
        return s_instance;
    }

    CBluetooth::CBluetooth()
        : m_impl(new Impl)
    {
    }

    CBluetooth::~CBluetooth()
    {
        Stop();
        delete m_impl;
    }

    void CBluetooth::Start()
    {
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            if (m_impl->started)
                return;
            m_impl->started = true;
            m_impl->stop = false;
        }
        Rt::SetStopping(false);
        m_impl->LoadHistory();
        m_impl->poll_thread = std::thread([this] { m_impl->PollThread(); });
        m_impl->action_thread = std::thread([this] { m_impl->ActionThread(); });
        m_impl->pair_thread = std::thread([this] { m_impl->PairThread(); });
    }

    void CBluetooth::Stop()
    {
        std::vector<std::pair<std::wstring, std::vector<BatterySample>>> to_save; bool save = false;
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            if (!m_impl->started)
                return;
            m_impl->stop = true;
            m_impl->actions.clear();
            m_impl->pair_tasks.clear();
            *m_impl->pair_cancel = true;
        }
        Rt::CancelPin();
        Rt::SetStopping(true);      // a radio switch / lookup in progress gives up now (no long wait on exit)
        m_impl->poll_cv.notify_all();
        m_impl->action_cv.notify_all();
        m_impl->pair_cv.notify_all();
        m_impl->stop_cv.notify_all();
        for (std::thread* t : { &m_impl->poll_thread, &m_impl->action_thread, &m_impl->pair_thread })
            if (t->joinable())
                t->join();
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            m_impl->started = false;
            m_impl->snap.busy = false;
            m_impl->snap.pairing = PairState();
            save = !m_impl->data_file.empty() && (m_impl->history_dirty || m_impl->last_save != 0);
            if (save)
                to_save.assign(m_impl->history.begin(), m_impl->history.end());
            m_impl->history_dirty = false;
        }
        if (save)
            m_impl->SaveHistory(to_save);
    }

    void CBluetooth::SetFastPolling(bool fast)
    {
        bool wake = false;
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            wake = fast && !m_impl->fast;
            m_impl->fast = fast;
            if (wake)
                m_impl->poll_wake = true;
        }
        if (wake)
            m_impl->poll_cv.notify_all();
    }

    void CBluetooth::SetDataFile(const std::wstring& path)
    {
        std::lock_guard<std::mutex> l(m_impl->lock);
        m_impl->data_file = path;
    }

    Snapshot CBluetooth::Get() const
    {
        std::lock_guard<std::mutex> l(m_impl->lock);
        return m_impl->snap;
    }

    uint64_t CBluetooth::GetVersion() const
    {
        std::lock_guard<std::mutex> l(m_impl->lock);
        return m_impl->snap.version;
    }

    std::vector<BatterySample> CBluetooth::BatteryHistory(const std::wstring& address, int64_t since) const
    {
        std::vector<BatterySample> result;
        std::lock_guard<std::mutex> l(m_impl->lock);
        auto it = m_impl->history.find(address);
        if (it == m_impl->history.end())
            return result;
        for (const BatterySample& s : it->second)
            if (s.time >= since)
                result.push_back(s);
        return result;
    }

    void CBluetooth::SetRadio(bool on)
    {
        Start();
        m_impl->QueueAction([this, on] { m_impl->DoSetRadio(on); });
    }

    void CBluetooth::Connect(const std::wstring& address)
    {
        Start();
        m_impl->QueueAction([this, address] { m_impl->DoConnect(address, true); });
    }

    void CBluetooth::Disconnect(const std::wstring& address)
    {
        Start();
        m_impl->QueueAction([this, address] { m_impl->DoConnect(address, false); });
    }

    void CBluetooth::Remove(const std::wstring& address)
    {
        Start();
        m_impl->QueueAction([this, address] { m_impl->DoRemove(address); });
    }

    void CBluetooth::SetSoundOutput(const std::wstring& address)
    {
        Start();
        m_impl->QueueAction([this, address] { m_impl->DoSetSoundOutput(address); });
    }

    void CBluetooth::StartDiscovery()
    {
        Start();
        std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            *m_impl->pair_cancel = true;        // a previous search / pairing reports nothing more
            m_impl->pair_cancel = cancel;
            m_impl->snap.pairing = PairState();
            m_impl->snap.pairing.stage = PairStage::Searching;
            m_impl->Changed();
        }
        Rt::CancelPin();
        Rt::PairSink sink = m_impl->MakeSink(cancel);
        m_impl->QueuePair([sink] { Rt::StartWatcher(sink); });
    }

    void CBluetooth::StopDiscovery()
    {
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            *m_impl->pair_cancel = true;
            m_impl->snap.pairing = PairState();
            m_impl->Changed();
            if (!m_impl->started)
                return;
        }
        Rt::CancelPin();
        m_impl->QueuePair([] { Rt::StopWatcher(); });
    }

    void CBluetooth::Pair(const std::wstring& found_id)
    {
        Start();
        std::shared_ptr<std::atomic<bool>> cancel;
        std::wstring name;
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            cancel = m_impl->pair_cancel;
            if (*cancel)        // no search running: a fresh session for this pairing
            {
                cancel = std::make_shared<std::atomic<bool>>(false);
                m_impl->pair_cancel = cancel;
            }
            for (const Found& f : m_impl->snap.pairing.found)
                if (f.id == found_id)
                    name = f.name;
            m_impl->snap.pairing.stage = PairStage::Pairing;
            m_impl->snap.pairing.device_name = name;
            m_impl->snap.pairing.pin.clear();
            m_impl->snap.pairing.message.clear();
            m_impl->Changed();
        }
        Rt::PairSink sink = m_impl->MakeSink(cancel);
        m_impl->QueuePair([sink, cancel, found_id, name] { Rt::PairDevice(found_id, name, sink, *cancel); });
    }

    void CBluetooth::AnswerPin(bool accept)
    {
        {
            std::lock_guard<std::mutex> l(m_impl->lock);
            if (m_impl->snap.pairing.stage != PairStage::ConfirmPin)
                return;
            m_impl->snap.pairing.stage = PairStage::Pairing;
            m_impl->Changed();
        }
        Rt::AnswerPin(accept);
    }

    void CBluetooth::SetForTest(const Snapshot& snapshot, const std::vector<std::pair<std::wstring, std::vector<BatterySample>>>& history)
    {
        std::lock_guard<std::mutex> l(m_impl->lock);
        const uint64_t version = m_impl->snap.version;
        m_impl->snap = snapshot;
        m_impl->snap.version = (std::max)(version, snapshot.version) + 1;
        m_impl->history.clear();
        for (const auto& [address, samples] : history)
            m_impl->history[address] = samples;
    }

    const wchar_t* CBluetooth::KindName(Kind kind)
    {
        switch (kind)
        {
        case Kind::Phone: return L"Phone";
        case Kind::Computer: return L"Computer";
        case Kind::Headset: return L"Headset";
        case Kind::Headphones: return L"Headphones";
        case Kind::Speaker: return L"Speaker";
        case Kind::CarAudio: return L"Car audio";
        case Kind::TV: return L"TV";
        case Kind::Mouse: return L"Mouse";
        case Kind::Keyboard: return L"Keyboard";
        case Kind::Gamepad: return L"Gamepad";
        case Kind::Watch: return L"Watch";
        default: return L"Other";
        }
    }
}
