#include "stdafx.h"
#include "DeviceBattery.h"
#include <SetupAPI.h>
#include <devpropdef.h>
#include <algorithm>
#pragma comment(lib, "setupapi.lib")

namespace
{
    // DEVPKEY_Bluetooth_Battery (DEVPROP_TYPE_BYTE, 0-100), defined here so that no INITGUID translation unit is needed
    const DEVPROPKEY KEY_BLUETOOTH_BATTERY{ { 0x104EA319, 0x6EE2, 0x4701, { 0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5 } }, 2 };
    const DEVPROPKEY KEY_FRIENDLY_NAME{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
    const DEVPROPKEY KEY_DEVICE_DESC{ { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
    constexpr auto READ_INTERVAL = std::chrono::seconds(60);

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
        if (info.name.empty())
            continue;
        //One device can expose the property on several of its nodes (a headset: hands-free and audio): keep one per name
        auto same = std::find_if(result.begin(), result.end(), [&](const DeviceBatteryInfo& d) { return d.name == info.name; });
        if (same == result.end())
            result.push_back(std::move(info));
        else if (info.percent > same->percent)
            same->percent = info.percent;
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
        auto same = [](const DeviceBatteryInfo& a, const DeviceBatteryInfo& b) { return a.name == b.name && a.percent == b.percent; };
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
