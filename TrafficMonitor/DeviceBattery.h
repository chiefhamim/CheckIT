#pragma once
// DeviceBattery.h: the battery level of Bluetooth devices (mice, keyboards, headsets, controllers), as Windows shows it
// in Settings > Bluetooth & devices. Read from the device property DEVPKEY_Bluetooth_Battery on a background thread
// once a minute (enumerating every device node takes 50-300 ms, too slow for the monitor tick). Only devices connected
// right now are listed: Windows keeps a paired device's last level after it disconnects.
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <condition_variable>

struct DeviceBatteryInfo
{
    std::wstring name;      // the device's friendly name ("MX Master 3S")
    std::wstring id;        // device instance id (stable key for the low-battery alert)
    int percent{ -1 };      // 0-100
    int step{};             // 0: exact; 20: the level comes in steps of 20 (a phone over hands-free), "80" means about 61-80
};

class CDeviceBattery
{
public:
    static CDeviceBattery& Instance();

    void Start();           // starts the background reader (idempotent)
    void Stop();            // stops it and waits for it (on exit)

    std::vector<DeviceBatteryInfo> GetDevices() const;     // sorted by name; empty: none report a battery
    unsigned long long GetVersion() const;                  // goes up when the list or a level changes

    // Reads the devices now, on the calling thread (also used by the render test with no thread running)
    static std::vector<DeviceBatteryInfo> ReadDevices();
    void SetDevicesForTest(const std::vector<DeviceBatteryInfo>& devices);

private:
    CDeviceBattery() = default;
    ~CDeviceBattery();
    void Run();

    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::thread m_thread;
    bool m_stop{};
    std::vector<DeviceBatteryInfo> m_devices;
    unsigned long long m_version{};
};
