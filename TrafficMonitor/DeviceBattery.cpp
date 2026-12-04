#include "stdafx.h"
#include "DeviceBattery.h"
#include <SetupAPI.h>
#include <devpropdef.h>
#include <cfgmgr32.h>
#include <bluetoothapis.h>
#include <algorithm>
#include <set>
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "bthprops.lib")
#pragma comment(lib, "cfgmgr32.lib")

namespace
{
    // DEVPKEY_Bluetooth_Battery (DEVPROP_TYPE_BYTE, 0-100), defined here so that no INITGUID translation unit is needed
    const DEVPROPKEY KEY_BLUETOOTH_BATTERY{ { 0x104EA319, 0x6EE2, 0x4701, { 0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5 } }, 2 };
    const DEVPROPKEY KEY_FRIENDLY_NAME{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
    const DEVPROPKEY KEY_DEVICE_DESC{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
    const DEVPROPKEY KEY_BLUETOOTH_ADDRESS{ { 0x2BD67D8B, 0x8BEB, 0x48D5, { 0x87, 0xE0, 0x6C, 0xDA, 0x34, 0x28, 0x04, 0x0A } }, 1 };   // "7CE91397A212"
    constexpr auto READ_INTERVAL = std::chrono::seconds(60);
#ifndef DN_DEVICE_DISCONNECTED
    constexpr ULONG DN_DEVICE_DISCONNECTED = 0x02000000;
#endif

    // Addresses ("7CE91397A212") of the classic Bluetooth devices connected right now. A paired device keeps its device
    // nodes and its last DEVPKEY_Bluetooth_Battery value while it is away, so the battery alone would show a stale level.
    // Uses the cached device list (no inquiry): fast. Radio off or no radio: the set is empty, so nothing counts as connected.
    std::set<std::wstring> ConnectedClassicAddresses()
    {
        std::set<std::wstring> result;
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
            if (info.fConnected)
            {
                wchar_t address[16]{};
                swprintf_s(address, L"%012llX", info.Address.ullLong);
                result.insert(address);
            }
            info.dwSize = sizeof(BLUETOOTH_DEVICE_INFO);
        } while (BluetoothFindNextDevice(find, &info));
        BluetoothFindDeviceClose(find);
        return result;
    }

    // Whether the device that owns this node is connected now. Classic (BTHENUM): its address is in the connected list.
    // Bluetooth LE (BTHLE): the node is flagged DN_DEVICE_DISCONNECTED while the device is away. Other buses: assume yes.
    bool IsConnected(HDEVINFO set, SP_DEVINFO_DATA& data, const std::wstring& instance_id, const std::set<std::wstring>& classic_connected)
    {
        if (_wcsnicmp(instance_id.c_str(), L"BTHENUM\\", 8) == 0)
        {
            DEVPROPTYPE type{};
            wchar_t address[32]{};
            if (!SetupDiGetDevicePropertyW(set, &data, &KEY_BLUETOOTH_ADDRESS, &type, reinterpret_cast<PBYTE>(address), sizeof(address) - sizeof(wchar_t), nullptr, 0)
                || type != DEVPROP_TYPE_STRING)
                return false;
            _wcsupr_s(address);
            return classic_connected.count(address) != 0;
        }
        if (_wcsnicmp(instance_id.c_str(), L"BTHLE", 5) == 0)
        {
            ULONG status{}, problem{};
            if (CM_Get_DevNode_Status(&status, &problem, data.DevInst, 0) != CR_SUCCESS)
                return false;
            return (status & DN_DEVICE_DISCONNECTED) == 0;
        }
        return true;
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
}

CDeviceBattery& CDeviceBattery::Instance()
{
    static CDeviceBattery s_instance;
    return s_instance;
}

CDeviceBattery::~CDeviceBattery()
{
    Stop();
}

std::vector<DeviceBatteryInfo> CDeviceBattery::ReadDevices()
{
    std::vector<DeviceBatteryInfo> result;
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return result;
    const std::set<std::wstring> classic_connected = ConnectedClassicAddresses();
    SP_DEVINFO_DATA data{ sizeof(SP_DEVINFO_DATA) };
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &data); i++)
    {
        DEVPROPTYPE type{};
        BYTE level{};
        if (!SetupDiGetDevicePropertyW(set, &data, &KEY_BLUETOOTH_BATTERY, &type, &level, sizeof(level), nullptr, 0) || type != DEVPROP_TYPE_BYTE)
            continue;
        DeviceBatteryInfo info;
        info.percent = (std::min)(100, static_cast<int>(level));
        info.name = StringProperty(set, data, KEY_FRIENDLY_NAME);
        if (info.name.empty())
            info.name = StringProperty(set, data, KEY_DEVICE_DESC);
        wchar_t id[512]{};
        if (SetupDiGetDeviceInstanceIdW(set, &data, id, static_cast<DWORD>(std::size(id)), nullptr))
            info.id = id;
        //A phone's level through its hands-free audio gateway (UUID 0x111F): the "battchg" indicator, 0-5 = 0 / 20 / ... / 100 %
        {
            std::wstring upper = info.id;
            for (auto& ch : upper)
                ch = static_cast<wchar_t>(towupper(ch));
            if (upper.find(L"{0000111F-0000-1000-8000-00805F9B34FB}") != std::wstring::npos)
                info.step = 20;
        }
        if (info.name.empty())
            continue;
        //A paired device that is not connected still holds the last level it reported: leave it out (no stale %, no alert)
        if (!IsConnected(set, data, info.id, classic_connected))
            continue;
        //One device can expose the property on several of its nodes (a headset: hands-free and audio): keep one per name
        auto same = std::find_if(result.begin(), result.end(), [&](const DeviceBatteryInfo& d) { return d.name == info.name; });
        if (same == result.end())
            result.push_back(std::move(info));
        else if ((info.step == 0 && same->step != 0) || (info.step == same->step && info.percent > same->percent))
        {
            same->percent = info.percent;   //an exact level wins over a stepped one; else the highest
            same->step = info.step;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    std::sort(result.begin(), result.end(), [](const DeviceBatteryInfo& a, const DeviceBatteryInfo& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
    return result;
}

void CDeviceBattery::Start()
{
    std::lock_guard<std::mutex> lock(m_lock);
    if (m_thread.joinable())
        return;
    m_stop = false;
    m_thread = std::thread([this] { Run(); });
}

void CDeviceBattery::Stop()
{
    {
        std::lock_guard<std::mutex> lock(m_lock);
        m_stop = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable())
        m_thread.join();
}

void CDeviceBattery::Run()
{
    for (;;)
    {
        std::vector<DeviceBatteryInfo> devices = ReadDevices();
        std::unique_lock<std::mutex> lock(m_lock);
        auto same = [](const DeviceBatteryInfo& a, const DeviceBatteryInfo& b) { return a.name == b.name && a.percent == b.percent && a.step == b.step; };
        if (devices.size() != m_devices.size() || !std::equal(devices.begin(), devices.end(), m_devices.begin(), same))
        {
            m_devices.swap(devices);
            m_version++;
        }
        if (m_wake.wait_for(lock, READ_INTERVAL, [this] { return m_stop; }))
            return;
    }
}

std::vector<DeviceBatteryInfo> CDeviceBattery::GetDevices() const
{
    std::lock_guard<std::mutex> lock(m_lock);
    return m_devices;
}

unsigned long long CDeviceBattery::GetVersion() const
{
    std::lock_guard<std::mutex> lock(m_lock);
    return m_version;
}

void CDeviceBattery::SetDevicesForTest(const std::vector<DeviceBatteryInfo>& devices)
{
    std::lock_guard<std::mutex> lock(m_lock);
    m_devices = devices;
    m_version++;
}
