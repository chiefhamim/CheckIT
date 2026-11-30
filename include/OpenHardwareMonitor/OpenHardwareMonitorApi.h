#pragma once
#include <memory>
#include "OpenHardwareMonitorGlobal.h"
#include <map>
#include <string>
#include <vector>

namespace OpenHardwareMonitorApi
{
    // ---- Generic sensor snapshot (see IOpenHardwareMonitor::SetDetailSnapshotWanted) ----------------

    // LibreHardwareMonitor's HardwareType, mapped by name (Other: a type this wrapper does not know).
    enum class HardwareKind
    {
        Motherboard, SuperIO, Cpu, Memory, GpuNvidia, GpuAmd, GpuIntel, Storage, Network, Cooler,
        EmbeddedController, Psu, Battery, PowerMonitor, Other
    };

    // LibreHardwareMonitor's SensorType, mapped by name (Other: a type this wrapper does not know).
    // Units as LHM reports them: Voltage V, Current A, Power W, Clock MHz, Temperature degrees Celsius,
    // Load/Control/Level %, Frequency Hz, Fan RPM, Flow L/h, Data GB, SmallData MB, Throughput B/s,
    // TimeSpan s, Energy mWh, Noise dBA, Humidity %.
    enum class SensorKind
    {
        Voltage, Current, Power, Clock, Temperature, Load, Frequency, Fan, Flow, Control, Level, Factor,
        Data, SmallData, Throughput, TimeSpan, Timing, Energy, Noise, Conductivity, Humidity, Other
    };

    struct SensorReading
    {
        SensorKind type{ SensorKind::Other };
        std::wstring name;          // e.g. "CPU Core #1 Thread #2", "GPU Hot Spot", "Vcore"
        std::wstring identifier;    // LHM identifier, e.g. "/amdcpu/0/load/3" (stable while the hardware exists)
        int index{};                // LHM sensor index within its hardware and type
        float value{};              // valid only if has_value (null, NaN and infinite readings are has_value = false)
        float min{};                // lowest value LHM has seen since the sensor was created, if has_min
        float max{};                // highest value LHM has seen since the sensor was created, if has_max
        bool has_value{};
        bool has_min{};
        bool has_max{};
    };

    struct HardwareItem
    {
        HardwareKind type{ HardwareKind::Other };
        std::wstring name;          // e.g. "AMD Ryzen 5 9600X", "Nuvoton NCT6687D", "MSI B850M GAMING PLUS WIFI (MS-7E66)"
        std::wstring identifier;    // LHM identifier, e.g. "/amdcpu/0", "/lpc/nct6687d/0"
        int parent{ -1 };           // index of the parent item in SensorSnapshot::hardware, -1 for a top-level item
        std::vector<SensorReading> sensors;
    };

    // Bit of a SensorKind in a kind mask (IOpenHardwareMonitor::SetSensorWatch)
    inline unsigned int SensorKindBit(SensorKind kind) { return 1u << static_cast<unsigned int>(kind); }

    // One sensor with the hardware it belongs to: a flat catalog entry (IOpenHardwareMonitor::GetWatchedSensors)
    struct WatchedSensor
    {
        SensorReading reading;
        HardwareKind hardware_type{ HardwareKind::Other };
        std::wstring hardware_name;         // e.g. "Nuvoton NCT6687D", "NVIDIA GeForce RTX 5060 Ti"
        std::wstring hardware_identifier;   // e.g. "/lpc/nct6687d/0"
    };

    struct SensorSnapshot
    {
        // Every hardware item LHM currently has open, depth first: a parent always comes before its sub hardware
        // (e.g. Motherboard, then its SuperIO / EmbeddedController items).
        std::vector<HardwareItem> hardware;
        unsigned long long sequence{};  // 1, 2, 3... for each snapshot taken; 0 = no snapshot yet
        unsigned long long tick{};      // GetTickCount64() when the snapshot was taken
    };

    class IOpenHardwareMonitor
    {
    public:
        virtual void GetHardwareInfo() = 0;     //获取一次硬件信息
        virtual float CpuTemperature() = 0;     //返回获取到的CPU温度
        virtual float GpuTemperature() = 0;     //返回获取到的GPU温度
        virtual float HDDTemperature() = 0;     //返回获取到的硬盘温度
        virtual float MainboardTemperature() = 0;   //返回获取到的主板温度
        virtual float GpuUsage() = 0;           //返回获取到的GPU利用率
        virtual float CpuFreq() = 0;            //返回获取到的CPU频率
        virtual float CpuUsage() = 0;           //返回获取的CPU利用率
        virtual const std::map<std::wstring, float>& AllHDDTemperature() = 0;   //返回所有硬盘的温度。map的key是硬盘的名称，value是硬盘的温度
        virtual const std::map<std::wstring, float>& AllCpuTemperature() = 0;   //返回所有CPU（核心）的温度。map的key是CPU的名称，value是硬盘的温度
        virtual const std::map<std::wstring, float>& AllHDDUsage() = 0;         //返回所有硬盘的使用率

        virtual void SetCpuEnable(bool enable) = 0;
        virtual void SetGpuEnable(bool enable) = 0;
        virtual void SetHddEnable(bool enable) = 0;
        virtual void SetMainboardEnable(bool enable) = 0;

        // Name (a key of AllCpuTemperature()) of the CPU temperature sensor to use when the
        // configured sensor is not available: package / Tctl / Tdie first. Empty if there is none.
        virtual const std::wstring& CpuPreferredTemperatureName() = 0;

        // Hottest memory module temperature (DIMM SPD sensor), -1 if no module reports one.
        // Read together with the mainboard (SetMainboardEnable also enables the memory hardware).
        virtual float MemoryTemperature() = 0;

        // ---- Detail snapshot (CheckIT flyouts). New virtuals go at the end of this interface. ----
        //
        // While wanted, every GetHardwareInfo() call also copies all hardware items and sensors into a
        // SensorSnapshot (see above). The flag only takes effect at the next GetHardwareInfo(), which also:
        //   - enables the CPU, GPU, motherboard (with its SuperIO / embedded controller) and memory hardware
        //     groups the application has not enabled, so the snapshot has them. They are disabled again
        //     30 s after the flag is cleared (so that switching between flyouts does not re-detect the hardware).
        //   - leaves every existing per-value output unchanged: the values above only ever come from the
        //     hardware the application enabled with SetCpuEnable / SetGpuEnable / SetHddEnable / SetMainboardEnable.
        // When the flag is cleared, the stored snapshot is dropped at the next GetHardwareInfo().
        // Thread safety: SetDetailSnapshotWanted / IsDetailSnapshotWanted / GetDetailSnapshot may be called from
        // any thread (GetDetailSnapshot copies under the wrapper's own lock, held only for the copy and for the
        // swap at the end of GetHardwareInfo). GetHardwareInfo and the Set*Enable calls still need the caller's
        // serialisation (CTrafficMonitorApp::m_minitor_lib_critical).
        virtual void SetDetailSnapshotWanted(bool wanted) = 0;
        virtual bool IsDetailSnapshotWanted() = 0;
        // Copies the latest snapshot into 'snapshot'. Returns false (and an empty snapshot with sequence 0)
        // if none has been taken since the flag was set.
        virtual bool GetDetailSnapshot(SensorSnapshot& snapshot) = 0;

        // ---- Sensor watch (CheckIT rings fed by any sensor, FAN rings). New virtuals go at the end. ----
        //
        // The sensors to read at every GetHardwareInfo(): the sensors whose LHM identifier is in `identifiers`, plus every
        // sensor whose kind is in `kind_mask` (SensorKindBit; e.g. Fan | Control for "every fan"). Empty list and 0 mask:
        // no watch, nothing extra is read. The request takes effect at the next GetHardwareInfo(), which also switches on
        // the hardware groups the watched sensors belong to (by the identifier's first segment: cpu, gpu, lpc /
        // motherboard / ec, ram / memory, storage, nic, psu, battery, others = controllers; a kind mask with Fan or Control
        // = motherboard + GPU), like the detail snapshot does. Those groups never change the per-value outputs above.
        // The sensors are looked up (identifier strings compared) only when the request or the enabled hardware changes,
        // every 10 s while a requested identifier is missing and every 30 s for a kind mask (hardware that appears later);
        // each tick then only reads the values of the sensors found.
        // Thread safety: both calls may be made from any thread (copies under the wrapper's lock).
        virtual void SetSensorWatch(const std::vector<std::wstring>& identifiers, unsigned int kind_mask) = 0;
        // The watched sensors found, in catalog order (hardware depth first, LHM sensor order). `generation` is in/out:
        // when it equals the current lookup generation and `sensors` has the same size, only the numeric fields are copied
        // (no string work); otherwise everything is copied and `generation` updated. Returns false while there is no watch
        // or no GetHardwareInfo() has run since the request (sensors then empty, generation 0).
        virtual bool GetWatchedSensors(std::vector<WatchedSensor>& sensors, unsigned long long& generation) = 0;
    };

    OPENHARDWAREMONITOR_API std::shared_ptr<IOpenHardwareMonitor> CreateInstance();
    OPENHARDWAREMONITOR_API std::wstring GetErrorMessage();

    // State of the PawnIO kernel driver (https://pawnio.eu). LibreHardwareMonitor 0.9.5+ needs it for
    // CPU (MSR), SMBus and Super-I/O access, i.e. CPU temperatures/clocks and mainboard temperatures.
    // GPU and disk sensors work without it. Neither LHM nor CheckIT installs it.
    enum class DriverStatus
    {
        Unknown,        // not checked (CreateInstance not called or failed)
        Available,      // the PawnIO device could be opened
        NotInstalled,   // PawnIO is not installed
        NotAccessible,  // installed, but the device could not be opened (not elevated, or the driver is not running)
    };
    // Checked once by CreateInstance().
    OPENHARDWAREMONITOR_API DriverStatus GetDriverStatus();
}
