// 这是主 DLL 文件。

#include "stdafx.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "OpenHardwareMonitorImp.h"
#include <vector>
#include <algorithm>
#include <cmath>

namespace OpenHardwareMonitorApi
{
    static std::wstring error_message;
    static DriverStatus driver_status{ DriverStatus::Unknown };

    // Resolves assemblies the CLR cannot bind on its own by simple name from this DLL's folder,
    // ignoring the requested version. CheckIT.exe is a native host without an .exe.config,
    // so binding redirects are not available and a version skew between LibreHardwareMonitorLib's
    // dependencies (System.Memory / System.Buffers / System.Runtime.CompilerServices.Unsafe, or a
    // hand-copied newer LHM) would otherwise fail with FileLoadException.
    private ref class AssemblyResolver abstract sealed
    {
    public:
        static void Install()
        {
            if (installed)
                return;
            installed = true;
            AppDomain::CurrentDomain->AssemblyResolve += gcnew ResolveEventHandler(&AssemblyResolver::OnAssemblyResolve);
        }

    private:
        static bool installed{};

        static Reflection::Assembly^ OnAssemblyResolve(Object^ sender, ResolveEventArgs^ args)
        {
            try
            {
                String^ simple_name = (gcnew Reflection::AssemblyName(args->Name))->Name;
                if (String::IsNullOrEmpty(simple_name) || simple_name->EndsWith(L".resources", StringComparison::OrdinalIgnoreCase))
                    return nullptr;
                //Reuse an already loaded copy, so that the same assembly is not loaded twice in different contexts
                for each (Reflection::Assembly^ assembly in AppDomain::CurrentDomain->GetAssemblies())
                {
                    if (String::Equals(assembly->GetName()->Name, simple_name, StringComparison::OrdinalIgnoreCase))
                        return assembly;
                }
                String^ dir = IO::Path::GetDirectoryName(AssemblyResolver::typeid->Assembly->Location);
                String^ path = IO::Path::Combine(dir, simple_name + L".dll");
                if (IO::File::Exists(path))
                    return Reflection::Assembly::LoadFrom(path);
            }
            catch (Exception^)
            {
            }
            return nullptr;
        }
    };

    //将CRL的String类型转换成C++的std::wstring类型
    static std::wstring ClrStringToStdWstring(System::String^ str)
    {
        if (str == nullptr)
        {
            return std::wstring();
        }
        else
        {
            const wchar_t* chars = (const wchar_t*)(Runtime::InteropServices::Marshal::StringToHGlobalUni(str)).ToPointer();
            std::wstring os = chars;
            Runtime::InteropServices::Marshal::FreeHGlobal(IntPtr((void*)chars));
            return os;
        }
    }


    // Everything that touches LibreHardwareMonitor types lives here, in a separate non-inlined
    // function, so that the JIT does not load LibreHardwareMonitorLib (and its dependencies)
    // before CreateInstance has installed the assembly resolver.
    [Runtime::CompilerServices::MethodImpl(Runtime::CompilerServices::MethodImplOptions::NoInlining)]
    static std::shared_ptr<IOpenHardwareMonitor> CreateInstanceImpl()
    {
        MonitorGlobal::Instance()->Init();
        return std::make_shared<COpenHardwareMonitor>();
    }

    std::shared_ptr<IOpenHardwareMonitor> CreateInstance()
    {
        std::shared_ptr<IOpenHardwareMonitor> pMonitor;
        try
        {
            AssemblyResolver::Install();
            pMonitor = CreateInstanceImpl();
        }
        catch (System::Exception^ e)
        {
            error_message = ClrStringToStdWstring(e->Message);
        }
        return pMonitor;
    }

    std::wstring GetErrorMessage()
    {
        return error_message;
    }

    DriverStatus GetDriverStatus()
    {
        return driver_status;
    }

    // LibreHardwareMonitor 0.9.5+ reaches MSRs, SMBus and Super-I/O chips only through the PawnIO driver,
    // which it does not install. Open the device the same way LHM does (PawnIo.LoadModuleFromResource):
    // if that works, the driver is usable; otherwise use LHM's own registry check (PawnIo.IsInstalled)
    // to tell "not installed" from "installed but not accessible".
    [Runtime::CompilerServices::MethodImpl(Runtime::CompilerServices::MethodImplOptions::NoInlining)]
    static DriverStatus CheckPawnIoDriver()
    {
        HANDLE handle = CreateFileW(L"\\\\?\\GLOBALROOT\\Device\\PawnIO", FILE_READ_DATA | FILE_WRITE_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(handle);
            return DriverStatus::Available;
        }
        if (LibreHardwareMonitor::PawnIo::PawnIo::IsInstalled)
            return DriverStatus::NotAccessible;
        return DriverStatus::NotInstalled;
    }

    float COpenHardwareMonitor::CpuTemperature()
    {
        return m_cpu_temperature;
    }

    float COpenHardwareMonitor::GpuTemperature()
    {
        if (m_gpu_nvidia_temperature >= 0)
            return m_gpu_nvidia_temperature;
        else if (m_gpu_ati_temperature >= 0)
            return m_gpu_ati_temperature;
        else
            return m_gpu_intel_temperature;
    }

    float COpenHardwareMonitor::HDDTemperature()
    {
        return m_hdd_temperature;
    }

    float COpenHardwareMonitor::MainboardTemperature()
    {
        return m_main_board_temperature;
    }

    float COpenHardwareMonitor::MemoryTemperature()
    {
        return m_memory_temperature;
    }

    float COpenHardwareMonitor::GpuUsage()
    {
        if (m_gpu_nvidia_usage >= 0)
            return m_gpu_nvidia_usage;
        else if (m_gpu_ati_usage >= 0)
            return m_gpu_ati_usage;
        else
            return m_gpu_intel_usage;
    }

    float COpenHardwareMonitor::CpuFreq()
    {
            return m_cpu_freq;
    }

    float COpenHardwareMonitor::CpuUsage()
    {
        return m_cpu_usage;
    }

    const std::map<std::wstring, float>& COpenHardwareMonitor::AllHDDTemperature()
    {
        return m_all_hdd_temperature;
    }

    const std::map<std::wstring, float>& COpenHardwareMonitor::AllCpuTemperature()
    {
        return m_all_cpu_temperature;
    }

    const std::map<std::wstring, float>& COpenHardwareMonitor::AllHDDUsage()
    {
        return m_all_hdd_usage;
    }

    const std::wstring& COpenHardwareMonitor::CpuPreferredTemperatureName()
    {
        return m_cpu_preferred_temperature_name;
    }

    static HardwareKind ToHardwareKind(HardwareType type);
    static SensorKind ToSensorKind(SensorType type);
    static bool GetNullableValue(Nullable<float> nullable, float& value);

    //Hardware groups the sensor watch can switch on (COpenHardwareMonitor::m_watch_groups)
    enum WatchGroup : unsigned int
    {
        WG_CPU = 1 << 0, WG_GPU = 1 << 1, WG_MOTHERBOARD = 1 << 2, WG_MEMORY = 1 << 3, WG_STORAGE = 1 << 4,
        WG_NETWORK = 1 << 5, WG_CONTROLLER = 1 << 6, WG_PSU = 1 << 7, WG_BATTERY = 1 << 8,
    };

    //The detail snapshot and the sensor watch may keep a group switched on that the application disabled
    //(m_detail_hardware_enabled, m_watch_groups); the per-value outputs still only use the groups enabled here.
    void COpenHardwareMonitor::SetCpuEnable(bool enable)
    {
        m_app_cpu_enable = enable;
        MonitorGlobal::Instance()->computer->IsCpuEnabled = enable || m_detail_hardware_enabled || (m_watch_groups & WG_CPU) != 0;
        m_watch_resolve_needed = true;
    }

    void COpenHardwareMonitor::SetGpuEnable(bool enable)
    {
        m_app_gpu_enable = enable;
        MonitorGlobal::Instance()->computer->IsGpuEnabled = enable || m_detail_hardware_enabled || (m_watch_groups & WG_GPU) != 0;
        m_watch_resolve_needed = true;
    }

    void COpenHardwareMonitor::SetHddEnable(bool enable)
    {
        m_app_hdd_enable = enable;
        MonitorGlobal::Instance()->computer->IsStorageEnabled = enable || (m_watch_groups & WG_STORAGE) != 0;
        m_watch_resolve_needed = true;
    }

    void COpenHardwareMonitor::SetMainboardEnable(bool enable)
    {
        m_app_mainboard_enable = enable;
        MonitorGlobal::Instance()->computer->IsMotherboardEnabled = enable || m_detail_hardware_enabled || (m_watch_groups & WG_MOTHERBOARD) != 0;
        //Memory modules (DIMM temperatures via the SPD hub) are shown with the mainboard: same switch.
        //This is also the initial enable (CTrafficMonitorApp::UpdateOpenHardwareMonitorEnableState after CreateInstance).
        MonitorGlobal::Instance()->computer->IsMemoryEnabled = enable || m_detail_hardware_enabled || (m_watch_groups & WG_MEMORY) != 0;
        m_watch_resolve_needed = true;
    }

    void COpenHardwareMonitor::ApplyEnableState()
    {
        auto computer = MonitorGlobal::Instance()->computer;
        const unsigned int watch = m_watch_groups;
        //Setting a flag to its current value does nothing in LHM (Computer only adds/removes a group on a change)
        computer->IsCpuEnabled = m_app_cpu_enable || m_detail_hardware_enabled || (watch & WG_CPU) != 0;
        computer->IsGpuEnabled = m_app_gpu_enable || m_detail_hardware_enabled || (watch & WG_GPU) != 0;
        computer->IsMotherboardEnabled = m_app_mainboard_enable || m_detail_hardware_enabled || (watch & WG_MOTHERBOARD) != 0;
        computer->IsMemoryEnabled = m_app_mainboard_enable || m_detail_hardware_enabled || (watch & WG_MEMORY) != 0;
        computer->IsStorageEnabled = m_app_hdd_enable || (watch & WG_STORAGE) != 0;
        computer->IsNetworkEnabled = (watch & WG_NETWORK) != 0;
        computer->IsControllerEnabled = (watch & WG_CONTROLLER) != 0;
        computer->IsPsuEnabled = (watch & WG_PSU) != 0;
        computer->IsBatteryEnabled = (watch & WG_BATTERY) != 0;
        //The hardware list may have changed: look the watched sensors up again
        m_watch_resolve_needed = true;
    }

    void COpenHardwareMonitor::SetSensorWatch(const std::vector<std::wstring>& identifiers, unsigned int kind_mask)
    {
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockExclusive(lock);
        if (identifiers != m_watch_pending_ids || kind_mask != m_watch_pending_kinds)
        {
            m_watch_pending_ids = identifiers;
            m_watch_pending_kinds = kind_mask;
            m_watch_pending_changed = true;
        }
        ReleaseSRWLockExclusive(lock);
    }

    bool COpenHardwareMonitor::GetWatchedSensors(std::vector<WatchedSensor>& sensors, unsigned long long& generation)
    {
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockShared(lock);
        const bool has = m_watch_has_readings;
        if (!has)
        {
            sensors.clear();
            generation = 0;
        }
        else if (generation == m_watch_generation && sensors.size() == m_watch_readings.size())
        {
            //Same sensors as the caller already has: only the numbers (no string copies)
            for (size_t i = 0; i < sensors.size(); i++)
            {
                SensorReading& to = sensors[i].reading;
                const SensorReading& from = m_watch_readings[i].reading;
                to.value = from.value;
                to.min = from.min;
                to.max = from.max;
                to.has_value = from.has_value;
                to.has_min = from.has_min;
                to.has_max = from.has_max;
            }
        }
        else
        {
            sensors = m_watch_readings;
            generation = m_watch_generation;
        }
        ReleaseSRWLockShared(lock);
        return has;
    }

    //Hardware group of an LHM identifier, by its first segment ("/lpc/nct6687d/0/fan/1" -> "lpc")
    static unsigned int WatchGroupOfIdentifier(const std::wstring& identifier)
    {
        size_t start = (identifier.empty() || identifier[0] != L'/') ? 0 : 1;
        size_t end = identifier.find(L'/', start);
        std::wstring segment = identifier.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        for (auto& ch : segment)
            ch = static_cast<wchar_t>(towlower(ch));
        if (segment.empty())
            return 0;
        if (segment.find(L"cpu") != std::wstring::npos)
            return WG_CPU;
        if (segment.compare(0, 3, L"gpu") == 0)
            return WG_GPU;
        if (segment == L"lpc" || segment == L"motherboard" || segment == L"mainboard" || segment == L"ec")
            return WG_MOTHERBOARD;
        if (segment == L"ram" || segment == L"memory" || segment == L"dimm" || segment == L"spd" || segment == L"vram")
            return WG_MEMORY;
        if (segment == L"hdd" || segment == L"ssd" || segment == L"nvme" || segment == L"storage" || segment == L"ata" || segment == L"scsi" || segment == L"usb")
            return WG_STORAGE;
        if (segment == L"nic" || segment == L"network")
            return WG_NETWORK;
        if (segment == L"psu")
            return WG_PSU;
        if (segment == L"battery")
            return WG_BATTERY;
        return WG_CONTROLLER;       //coolers, pumps, fan hubs ("nzxt", "aquacomputer", "corsair...")
    }

    void COpenHardwareMonitor::UpdateWatchRequest()
    {
        bool changed = false;
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockExclusive(lock);
        if (m_watch_pending_changed)
        {
            m_watch_pending_changed = false;
            m_watch_ids = m_watch_pending_ids;
            m_watch_kinds = m_watch_pending_kinds;
            changed = true;
        }
        ReleaseSRWLockExclusive(lock);
        if (!changed)
            return;
        unsigned int groups = 0;
        for (const auto& id : m_watch_ids)
            groups |= WatchGroupOfIdentifier(id);
        if (m_watch_kinds & (SensorKindBit(SensorKind::Fan) | SensorKindBit(SensorKind::Control)))
            groups |= WG_MOTHERBOARD | WG_GPU;
        m_watch_resolve_needed = true;
        if (groups != m_watch_groups)
        {
            m_watch_groups = groups;
            ApplyEnableState();
        }
    }

    void COpenHardwareMonitor::ResolveHardware(IHardware^ hardware, std::vector<WatchedSensor>& found)
    {
        if (hardware == nullptr)
            return;
        array<ISensor^>^ sensors = hardware->Sensors;
        if (sensors != nullptr)
        {
            std::wstring hardware_name, hardware_id;
            bool hardware_named = false;
            for (int i = 0; i < sensors->Length; i++)
            {
                ISensor^ sensor = sensors[i];
                if (sensor == nullptr)
                    continue;
                const SensorKind kind = ToSensorKind(sensor->SensorType);
                bool wanted = (m_watch_kinds & SensorKindBit(kind)) != 0;
                std::wstring id;
                if (sensor->Identifier != nullptr)
                    id = ClrStringToStdWstring(sensor->Identifier->ToString());
                if (!wanted && !id.empty())
                    wanted = std::find(m_watch_ids.begin(), m_watch_ids.end(), id) != m_watch_ids.end();
                if (!wanted)
                    continue;
                if (!hardware_named)
                {
                    hardware_named = true;
                    hardware_name = ClrStringToStdWstring(hardware->Name);
                    if (hardware->Identifier != nullptr)
                        hardware_id = ClrStringToStdWstring(hardware->Identifier->ToString());
                }
                WatchedSensor item;
                item.reading.type = kind;
                item.reading.name = ClrStringToStdWstring(sensor->Name);
                item.reading.identifier = std::move(id);
                item.reading.index = sensor->Index;
                item.hardware_type = ToHardwareKind(hardware->HardwareType);
                item.hardware_name = hardware_name;
                item.hardware_identifier = hardware_id;
                found.push_back(std::move(item));
                MonitorGlobal::Instance()->watchedSensors->Add(sensor);
            }
        }
        array<IHardware^>^ sub_hardware = hardware->SubHardware;
        if (sub_hardware != nullptr)
        {
            for (int i = 0; i < sub_hardware->Length; i++)
                ResolveHardware(sub_hardware[i], found);
        }
    }

    //Watched sensors missing (not found yet) are looked for again every 10 s; a kind mask every 30 s (hardware that appears later)
    static const unsigned long long WATCH_RETRY_MISSING_MS = 10 * 1000;
    static const unsigned long long WATCH_RETRY_KINDS_MS = 30 * 1000;

    void COpenHardwareMonitor::ResolveWatchedSensors()
    {
        auto global = MonitorGlobal::Instance();
        auto computer = global->computer;
        const bool watching = !m_watch_ids.empty() || m_watch_kinds != 0;
        const unsigned long long now = GetTickCount64();
        const int hardware_count = computer->Hardware->Count;
        bool resolve = m_watch_resolve_needed || hardware_count != m_watch_hardware_count;
        if (!resolve && watching)
        {
            if (m_watch_missing > 0 && now - m_watch_resolve_tick >= WATCH_RETRY_MISSING_MS)
                resolve = true;
            else if (m_watch_kinds != 0 && now - m_watch_resolve_tick >= WATCH_RETRY_KINDS_MS)
                resolve = true;
        }
        if (!resolve)
            return;
        m_watch_resolve_needed = false;
        m_watch_resolve_tick = now;
        m_watch_hardware_count = hardware_count;
        if (global->watchedSensors == nullptr)
            global->watchedSensors = gcnew System::Collections::Generic::List<ISensor^>();
        global->watchedSensors->Clear();
        std::vector<WatchedSensor> found;
        if (watching)
        {
            for (int i = 0; i < computer->Hardware->Count; i++)
                ResolveHardware(computer->Hardware[i], found);
        }
        //Requested identifiers that were not found
        m_watch_missing = 0;
        for (const auto& id : m_watch_ids)
        {
            if (std::find_if(found.begin(), found.end(), [&id](const WatchedSensor& s) { return s.reading.identifier == id; }) == found.end())
                m_watch_missing++;
        }
        //Same sensors as before: keep the generation, so readers keep copying only the numbers
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockExclusive(lock);
        bool same = (found.size() == m_watch_readings.size());
        for (size_t i = 0; same && i < found.size(); i++)
        {
            same = found[i].reading.identifier == m_watch_readings[i].reading.identifier && found[i].reading.name == m_watch_readings[i].reading.name
                && found[i].hardware_name == m_watch_readings[i].hardware_name;
        }
        if (!same)
        {
            m_watch_readings.swap(found);
            m_watch_generation++;
        }
        m_watch_has_readings = watching;
        ReleaseSRWLockExclusive(lock);
    }

    void COpenHardwareMonitor::ReadWatchedSensors()
    {
        auto list = MonitorGlobal::Instance()->watchedSensors;
        if (list == nullptr)
            return;
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockExclusive(lock);
        const size_t count = (std::min)(m_watch_readings.size(), static_cast<size_t>(list->Count));
        for (size_t i = 0; i < count; i++)
        {
            ISensor^ sensor = list[static_cast<int>(i)];
            SensorReading& reading = m_watch_readings[i].reading;
            reading.has_value = GetNullableValue(sensor->Value, reading.value);
            reading.has_min = GetNullableValue(sensor->Min, reading.min);
            reading.has_max = GetNullableValue(sensor->Max, reading.max);
        }
        ReleaseSRWLockExclusive(lock);
    }

    void COpenHardwareMonitor::SetDetailSnapshotWanted(bool wanted)
    {
        InterlockedExchange(&m_detail_wanted, wanted ? 1 : 0);
    }

    bool COpenHardwareMonitor::IsDetailSnapshotWanted()
    {
        return InterlockedCompareExchange(&m_detail_wanted, 0, 0) != 0;
    }

    bool COpenHardwareMonitor::GetDetailSnapshot(SensorSnapshot& snapshot)
    {
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockShared(lock);
        snapshot = m_snapshot;
        ReleaseSRWLockShared(lock);
        return snapshot.sequence != 0;
    }

    //Keep the extra groups for 30 s after the last flyout closed, so that moving from one flyout to the next
    //does not remove and re-detect the hardware (SuperIO detection probes I/O ports and takes a moment).
    static const unsigned long long DETAIL_HARDWARE_LINGER_MS = 30 * 1000;

    void COpenHardwareMonitor::UpdateDetailEnableState(bool wanted)
    {
        if (wanted)
        {
            m_detail_off_tick = 0;
            if (!m_detail_hardware_enabled)
            {
                m_detail_hardware_enabled = true;
                ApplyEnableState();
            }
            return;
        }

        //Not wanted: drop the stored snapshot so stale readings are never handed out
        PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
        AcquireSRWLockExclusive(lock);
        if (m_snapshot.sequence != 0 || !m_snapshot.hardware.empty())
            m_snapshot = SensorSnapshot();
        ReleaseSRWLockExclusive(lock);

        if (m_detail_hardware_enabled)
        {
            unsigned long long now = GetTickCount64();
            if (m_detail_off_tick == 0)
                m_detail_off_tick = now;
            else if (now - m_detail_off_tick >= DETAIL_HARDWARE_LINGER_MS)
            {
                m_detail_hardware_enabled = false;
                m_detail_off_tick = 0;
                ApplyEnableState();
            }
        }
    }

    static HardwareKind ToHardwareKind(HardwareType type)
    {
        switch (type)
        {
        case HardwareType::Motherboard: return HardwareKind::Motherboard;
        case HardwareType::SuperIO: return HardwareKind::SuperIO;
        case HardwareType::Cpu: return HardwareKind::Cpu;
        case HardwareType::Memory: return HardwareKind::Memory;
        case HardwareType::GpuNvidia: return HardwareKind::GpuNvidia;
        case HardwareType::GpuAmd: return HardwareKind::GpuAmd;
        case HardwareType::GpuIntel: return HardwareKind::GpuIntel;
        case HardwareType::Storage: return HardwareKind::Storage;
        case HardwareType::Network: return HardwareKind::Network;
        case HardwareType::Cooler: return HardwareKind::Cooler;
        case HardwareType::EmbeddedController: return HardwareKind::EmbeddedController;
        case HardwareType::Psu: return HardwareKind::Psu;
        case HardwareType::Battery: return HardwareKind::Battery;
        case HardwareType::PowerMonitor: return HardwareKind::PowerMonitor;
        default: return HardwareKind::Other;
        }
    }

    static SensorKind ToSensorKind(SensorType type)
    {
        switch (type)
        {
        case SensorType::Voltage: return SensorKind::Voltage;
        case SensorType::Current: return SensorKind::Current;
        case SensorType::Power: return SensorKind::Power;
        case SensorType::Clock: return SensorKind::Clock;
        case SensorType::Temperature: return SensorKind::Temperature;
        case SensorType::Load: return SensorKind::Load;
        case SensorType::Frequency: return SensorKind::Frequency;
        case SensorType::Fan: return SensorKind::Fan;
        case SensorType::Flow: return SensorKind::Flow;
        case SensorType::Control: return SensorKind::Control;
        case SensorType::Level: return SensorKind::Level;
        case SensorType::Factor: return SensorKind::Factor;
        case SensorType::Data: return SensorKind::Data;
        case SensorType::SmallData: return SensorKind::SmallData;
        case SensorType::Throughput: return SensorKind::Throughput;
        case SensorType::TimeSpan: return SensorKind::TimeSpan;
        case SensorType::Timing: return SensorKind::Timing;
        case SensorType::Energy: return SensorKind::Energy;
        case SensorType::Noise: return SensorKind::Noise;
        case SensorType::Conductivity: return SensorKind::Conductivity;
        case SensorType::Humidity: return SensorKind::Humidity;
        default: return SensorKind::Other;
        }
    }

    static bool GetNullableValue(Nullable<float> nullable, float& value)
    {
        if (!nullable.HasValue)
            return false;
        float cur_value = nullable.Value;
        if (!std::isfinite(cur_value))
            return false;
        value = cur_value;
        return true;
    }

    // Read a sensor value. Returns false when LHM has no value (null) or the value is NaN/infinite.
    // (Convert::ToDouble on a null Nullable<float> returns 0, which used to be treated as a real reading.)
    static bool GetSensorValue(ISensor^ sensor, float& value)
    {
        if (sensor == nullptr)
            return false;
        Nullable<float> sensor_value = sensor->Value;
        if (!sensor_value.HasValue)
            return false;
        float cur_value = sensor_value.Value;
        if (!std::isfinite(cur_value))
            return false;
        value = cur_value;
        return true;
    }

    // Mainboard and storage channels outside this range are unconnected inputs or garbage
    // (typical readings: -55, 0, 127, 255 degrees Celsius).
    static bool IsPlausibleTemperature(float temperature)
    {
        return temperature > 0.f && temperature < 125.f;
    }

    // Intel exposes "CPU Core #N Distance to TjMax" as a temperature sensor, but the value is
    // a distance (TjMax - temperature), not a temperature.
    static bool IsDistanceToTjMaxSensor(String^ name)
    {
        return name != nullptr && name->Contains(L"Distance to TjMax");
    }

    // Per-core temperature sensors of LibreHardwareMonitor 0.9.6 (0.9.4 names still accepted):
    //   Intel: "CPU Core #N"; hybrid parts (Alder Lake and later): "P-Core #N" / "E-Core #N"
    //   AMD Zen: "CCDn (Tdie)" (one per chiplet, the finest granularity LHM reports)
    //   older AMD: "Core #1 - #N"
    // Aggregates ("Core Max", "Core Average", "CCDs Max (Tdie)", "CCDs Average (Tdie)"),
    // package sensors and "Distance to TjMax" are not per-core sensors.
    static bool IsPerCoreTemperatureSensor(String^ name)
    {
        if (name == nullptr || IsDistanceToTjMaxSensor(name))
            return false;
        if (name->StartsWith(L"CPU Core #", StringComparison::Ordinal) || name->StartsWith(L"Core #", StringComparison::Ordinal)
            || name->StartsWith(L"P-Core #", StringComparison::Ordinal) || name->StartsWith(L"E-Core #", StringComparison::Ordinal))
            return true;
        if (name->StartsWith(L"CCD", StringComparison::Ordinal) && !name->StartsWith(L"CCDs", StringComparison::Ordinal)
            && name->EndsWith(L"(Tdie)", StringComparison::Ordinal))
            return true;
        return false;
    }

    // CPU temperature sensors in order of preference, used when the sensor configured by the user
    // is not available. Package-level sensors first (what most tools show as "CPU temperature"),
    // Tdie before Tctl because Tctl may include an offset on some AMD parts.
    static const wchar_t* const PREFERRED_CPU_TEMPERATURE_NAMES[] =
    {
        L"CPU Package",         // Intel
        L"Core (Tctl/Tdie)",    // AMD Zen, Tctl without offset
        L"Core (Tdie)",         // AMD Zen, Tctl with offset
        L"Core (Tctl)",
        L"Package",
        L"Core Average",
        L"CCDs Average (Tdie)",
        L"Core Max",
        L"CCDs Max (Tdie)",
    };

    bool COpenHardwareMonitor::GetCPUFreq(IHardware^ hardware, float& freq) {
        //Clear the previous values, otherwise cores that disappeared would be averaged forever
        m_all_cpu_clock.clear();
        std::map<std::wstring, float> effective_clock;
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            if (hardware->Sensors[i]->SensorType == SensorType::Clock)
            {
                String^ name = hardware->Sensors[i]->Name;
                float value{};
                if (name == L"Bus Speed" || !GetSensorValue(hardware->Sensors[i], value) || value <= 0)
                    continue;
                //LHM 0.9.6 (AMD Zen) has its own average of the core clocks: use it directly
                if (name == L"Cores (Average)")
                {
                    freq = value / 1000.0f;
                    return true;
                }
                //Other aggregates ("Cores (Average Effective)") are not per-core clocks
                if (name->StartsWith(L"Cores (", StringComparison::Ordinal))
                    continue;
                //"Core #N (Effective)" clocks (AMD) are a different measurement; don't mix them with the core clocks
                if (name->EndsWith(L"(Effective)", StringComparison::Ordinal))
                    effective_clock[ClrStringToStdWstring(name)] = value;
                else
                    m_all_cpu_clock[ClrStringToStdWstring(name)] = value;
            }
        }
        const auto& clocks = m_all_cpu_clock.empty() ? effective_clock : m_all_cpu_clock;
        if (clocks.empty())
            return false;
        float sum{};
        for (const auto& i : clocks)
            sum += i.second;
        freq = sum / clocks.size() / 1000.0f;
        return true;
    }

    bool COpenHardwareMonitor::GetCpuUsage(IHardware^ hardware, float& cpu_usage)
    {
        //Prefer the "CPU Total" load sensor, fall back to the first valid load sensor
        bool found{ false };
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            if (hardware->Sensors[i]->SensorType == SensorType::Load)
            {
                float value{};
                if (!GetSensorValue(hardware->Sensors[i], value))
                    continue;
                if (hardware->Sensors[i]->Name == L"CPU Total")
                {
                    cpu_usage = value;
                    return true;
                }
                if (!found)
                {
                    cpu_usage = value;
                    found = true;
                }
            }
        }
        return found;
    }

    //Collect the valid temperature sensors of a hardware item. If it has none (for example the
    //mainboard node, whose sensors belong to the SuperIO chip / embedded controller), collect them
    //from all of its sub hardware instead. The first sensor with a given name wins.
    static void CollectTemperatureSensors(IHardware^ hardware, std::vector<std::pair<std::wstring, float>>& sensors)
    {
        size_t count_before = sensors.size();
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            if (hardware->Sensors[i]->SensorType == SensorType::Temperature)
            {
                //LHM 0.9.6 NVMe drives report their "Warning Temperature" / "Critical Temperature" thresholds
                //as temperature sensors; they are limits, not readings
                String^ name = hardware->Sensors[i]->Name;
                if (name == L"Warning Temperature" || name == L"Critical Temperature")
                    continue;
                float value{};
                if (!GetSensorValue(hardware->Sensors[i], value))
                    continue;
                sensors.emplace_back(ClrStringToStdWstring(hardware->Sensors[i]->Name), value);
            }
        }
        if (sensors.size() == count_before)
        {
            for (int i = 0; i < hardware->SubHardware->Length; i++)
                CollectTemperatureSensors(hardware->SubHardware[i], sensors);
        }
    }

    bool COpenHardwareMonitor::GetHardwareTemperature(IHardware^ hardware, float& temperature)
    {
        temperature = -1;
        //Preferred sensor names, most specific first
        std::vector<std::wstring> preferred_names;
        bool plausible_only{ false };       //ignore implausible channels (<=0 or >=125 degrees)
        bool fallback_max{ false };         //if no preferred sensor exists, use the maximum instead of the mean
        bool fallback_skip_cpu{ false };    //if no preferred sensor exists, leave out the "CPU..." channels of the mainboard
        switch (hardware->HardwareType)
        {
        case HardwareType::GpuNvidia: case HardwareType::GpuAmd: case HardwareType::GpuIntel:
            preferred_names = { L"GPU Core" };
            break;
        case HardwareType::Storage:
            //LHM 0.9.6: NVMe "Composite Temperature" (+ sub sensors "Temperature #N"), other drives "Temperature".
            //LHM 0.9.4: NVMe "Temperature" + "Temperature 1/2", ATA "Temperature" or "Drive Temperature".
            preferred_names = { L"Composite Temperature", L"Temperature", L"Drive Temperature" };
            plausible_only = true;
            fallback_max = true;
            break;
        case HardwareType::Motherboard: case HardwareType::SuperIO: case HardwareType::EmbeddedController:
            //SuperIO / EC channel names used by LHM board configurations
            preferred_names = { L"System", L"Motherboard", L"System #1", L"PCH", L"Chipset" };
            plausible_only = true;
            fallback_skip_cpu = true;
            break;
        default:
            break;
        }

        std::vector<std::pair<std::wstring, float>> sensors;
        CollectTemperatureSensors(hardware, sensors);
        if (plausible_only)
        {
            sensors.erase(std::remove_if(sensors.begin(), sensors.end(), [](const std::pair<std::wstring, float>& item) {
                return !IsPlausibleTemperature(item.second);
            }), sensors.end());
        }
        if (sensors.empty())
            return false;

        //Use the first preferred sensor that exists
        for (const auto& name : preferred_names)
        {
            for (const auto& item : sensors)
            {
                if (item.first == name)
                {
                    temperature = item.second;
                    return true;
                }
            }
        }

        //No preferred sensor: on the mainboard leave out the CPU channels if other channels exist
        if (fallback_skip_cpu)
        {
            std::vector<std::pair<std::wstring, float>> non_cpu_sensors;
            for (const auto& item : sensors)
            {
                if (item.first.compare(0, 3, L"CPU") != 0)
                    non_cpu_sensors.push_back(item);
            }
            if (!non_cpu_sensors.empty())
                sensors.swap(non_cpu_sensors);
        }

        if (fallback_max)
        {
            float max_value = sensors.front().second;
            for (const auto& item : sensors)
                max_value = (std::max)(max_value, item.second);
            temperature = max_value;
        }
        else
        {
            //如果有多个温度传感器，则取平均值
            float sum{};
            for (const auto& item : sensors)
                sum += item.second;
            temperature = sum / sensors.size();
        }
        return true;
    }

    bool COpenHardwareMonitor::GetCpuTemperature(IHardware^ hardware, float& temperature)
    {
        temperature = -1;
        m_all_cpu_temperature.clear();
        m_cpu_preferred_temperature_name.clear();
        float core_sum{};
        int core_count{};
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            //找到温度传感器
            if (hardware->Sensors[i]->SensorType == SensorType::Temperature)
            {
                String^ name = hardware->Sensors[i]->Name;
                //"Distance to TjMax" is not a temperature, and null/NaN sensors have no reading.
                //LHM 0.9.6 reports 0 for AMD Tctl/Tdie when the PawnIO driver is not accessible: not a reading either.
                float value{};
                if (IsDistanceToTjMaxSensor(name) || !GetSensorValue(hardware->Sensors[i], value) || value <= 0)
                    continue;
                //保存每个CPU传感器的温度
                m_all_cpu_temperature[ClrStringToStdWstring(name)] = value;
                if (IsPerCoreTemperatureSensor(name) && value > 0)
                {
                    core_sum += value;
                    core_count++;
                }
            }
        }
        if (m_all_cpu_temperature.empty())
            return false;

        //Sensor to use when the configured one is not available
        for (const wchar_t* name : PREFERRED_CPU_TEMPERATURE_NAMES)
        {
            if (m_all_cpu_temperature.find(name) != m_all_cpu_temperature.end())
            {
                m_cpu_preferred_temperature_name = name;
                break;
            }
        }
        if (m_cpu_preferred_temperature_name.empty())
        {
            //Unknown naming: use the hottest sensor rather than an alphabetical pick
            auto hottest = m_all_cpu_temperature.begin();
            for (auto iter = m_all_cpu_temperature.begin(); iter != m_all_cpu_temperature.end(); ++iter)
            {
                if (iter->second > hottest->second)
                    hottest = iter;
            }
            m_cpu_preferred_temperature_name = hottest->first;
        }

        //"Average temperature": mean of the per-core sensors only (no aggregates, no distances)
        if (core_count > 0)
        {
            temperature = core_sum / core_count;
        }
        else
        {
            const wchar_t* average_names[] = { L"Core Average", L"CCDs Average (Tdie)" };
            for (const wchar_t* name : average_names)
            {
                auto iter = m_all_cpu_temperature.find(name);
                if (iter != m_all_cpu_temperature.end())
                {
                    temperature = iter->second;
                    break;
                }
            }
            if (temperature <= 0)
                temperature = m_all_cpu_temperature[m_cpu_preferred_temperature_name];
        }
        return temperature > 0;
    }

    // One GPU of a vendor: its values replace the vendor's when it has more video memory than the GPUs read before
    // (LHM lists GPUs in no fixed order). Memory: "GPU Memory Total" (NVIDIA / AMD), else the D3D dedicated memory.
    void COpenHardwareMonitor::ReadGpu(IHardware^ hardware, float& best_memory, float& temperature, float& usage)
    {
        float memory = 0.f;
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            ISensor^ sensor = hardware->Sensors[i];
            if (sensor->SensorType != SensorType::SmallData)
                continue;
            float value{};
            if ((sensor->Name == L"GPU Memory Total" || sensor->Name == L"D3D Dedicated Memory Total") && GetSensorValue(sensor, value) && value > memory)
                memory = value;
        }
        if (memory <= best_memory)
            return;
        best_memory = memory;
        float t = -1.f, u = -1.f;
        temperature = GetHardwareTemperature(hardware, t) ? t : -1.f;
        usage = GetGpuUsage(hardware, u) ? u : -1.f;
    }

    bool COpenHardwareMonitor::GetGpuUsage(IHardware^ hardware, float& gpu_usage)
    {
        //Task Manager's GPU %: the busiest engine of the GPU ("D3D 3D", "D3D Copy", "D3D Video Decode"..., from the D3DKMT
        //engine running times). The driver's own "GPU Core" load (NVAPI, a whole number) is the fallback: it reads 1-2 points
        //lower than Task Manager under load and misses video/copy engine work.
        bool have_d3d = false, have_core = false, have_other = false;
        float d3d_max = 0, core = 0, other_max = 0;
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            ISensor^ sensor = hardware->Sensors[i];
            if (sensor->SensorType != SensorType::Load)
                continue;
            float value{};
            if (!GetSensorValue(sensor, value))
                continue;
            String^ name = sensor->Name;
            if (name->StartsWith(L"D3D "))
            {
                have_d3d = true;
                if (value > d3d_max)
                    d3d_max = value;
            }
            else if (name == L"GPU Core")
            {
                have_core = true;
                core = value;
            }
            //Last resort: any other load except the ones that are not GPU activity (bus, memory, power, fans)
            else if (name->IndexOf(L"Bus") < 0 && name->IndexOf(L"Memory") < 0 && name->IndexOf(L"Power") < 0 && name->IndexOf(L"Fan") < 0)
            {
                have_other = true;
                if (value > other_max)
                    other_max = value;
            }
        }
        if (!have_d3d && !have_core && !have_other)
            return false;       //no load sensor at all: unknown, not 0 %
        gpu_usage = have_d3d ? d3d_max : (have_core ? core : other_max);
        if (gpu_usage > 100.f)
            gpu_usage = 100.f;
        return true;
    }

    bool COpenHardwareMonitor::GetHddUsage(IHardware^ hardware, float& hdd_usage)
    {
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            //找到负载
            if (hardware->Sensors[i]->SensorType == SensorType::Load)
            {
                if (hardware->Sensors[i]->Name == L"Total Activity")
                {
                    return GetSensorValue(hardware->Sensors[i], hdd_usage);
                }
            }
        }
        return false;
    }

    //LHM 0.9.6 reports each memory module (read through RAMSPDToolkit, needs the PawnIO driver) as Memory hardware
    //with a "DIMM #N" temperature sensor; it also lists the SPD thermal limits ("Thermal Sensor ... Limit") as
    //temperature sensors, which are thresholds, not readings. "Total Memory" / "Virtual Memory" have no temperature.
    //Keeps the hottest plausible module temperature across all memory hardware and its sub hardware.
    void COpenHardwareMonitor::UpdateMemoryTemperature(IHardware^ hardware)
    {
        for (int i = 0; i < hardware->Sensors->Length; i++)
        {
            ISensor^ sensor = hardware->Sensors[i];
            if (sensor->SensorType != SensorType::Temperature)
                continue;
            String^ name = sensor->Name;
            if (name != nullptr && name->Contains(L"Limit"))
                continue;
            float value{};
            if (!GetSensorValue(sensor, value) || !IsPlausibleTemperature(value))
                continue;
            if (value > m_memory_temperature)
                m_memory_temperature = value;
        }
        for (int i = 0; i < hardware->SubHardware->Length; i++)
            UpdateMemoryTemperature(hardware->SubHardware[i]);
    }

    COpenHardwareMonitor::COpenHardwareMonitor()
    {
        ResetAllValues();
    }

    COpenHardwareMonitor::~COpenHardwareMonitor()
    {
        MonitorGlobal::Instance()->UnInit();
    }

    void COpenHardwareMonitor::ResetAllValues()
    {
        m_cpu_temperature = -1;
        m_gpu_nvidia_temperature = -1;
        m_gpu_ati_temperature = -1;
        m_gpu_intel_temperature = -1;
        m_hdd_temperature = -1;
        m_main_board_temperature = -1;
        m_memory_temperature = -1;
        m_gpu_nvidia_usage = -1;
        m_gpu_ati_usage = -1;
        m_gpu_intel_usage = -1;
        m_all_hdd_temperature.clear();
        m_all_hdd_usage.clear();
        //Also drop the CPU sensor lists, so a disabled or vanished CPU does not keep stale values
        m_all_cpu_temperature.clear();
        m_all_cpu_clock.clear();
        m_cpu_preferred_temperature_name.clear();
        m_cpu_freq = -1;
        m_cpu_usage = -1;
    }

    void COpenHardwareMonitor::InsertValueToMap(std::map<std::wstring, float>& value_map, const std::wstring& key, float value)
    {
        auto iter = value_map.find(key);
        if (iter == value_map.end())
        {
            value_map[key] = value;
        }
        else
        {
            std::wstring key_exist = iter->first;
            size_t index = key_exist.rfind(L'#');   //查找字符串是否含有#号
            if (index != std::wstring::npos)
            {
                //取到#号后面的数字，将其加1
                int num = _wtoi(key_exist.substr(index + 1).c_str());
                num++;
                key_exist = key_exist.substr(0, index + 1);
                key_exist += std::to_wstring(num);
            }
            else //没有#号则在末尾添加" #1"
            {
                key_exist += L" #1";
            }
            value_map[key_exist] = value;
        }
    }

    void COpenHardwareMonitor::AppendHardwareToSnapshot(IHardware^ hardware, int parent, std::vector<HardwareItem>& items)
    {
        if (hardware == nullptr)
            return;
        HardwareItem item;
        item.type = ToHardwareKind(hardware->HardwareType);
        item.name = ClrStringToStdWstring(hardware->Name);
        if (hardware->Identifier != nullptr)
            item.identifier = ClrStringToStdWstring(hardware->Identifier->ToString());
        item.parent = parent;
        array<ISensor^>^ sensors = hardware->Sensors;
        if (sensors != nullptr)
        {
            item.sensors.reserve(sensors->Length);
            for (int i = 0; i < sensors->Length; i++)
            {
                ISensor^ sensor = sensors[i];
                if (sensor == nullptr)
                    continue;
                SensorReading reading;
                reading.type = ToSensorKind(sensor->SensorType);
                reading.name = ClrStringToStdWstring(sensor->Name);
                if (sensor->Identifier != nullptr)
                    reading.identifier = ClrStringToStdWstring(sensor->Identifier->ToString());
                reading.index = sensor->Index;
                reading.has_value = GetNullableValue(sensor->Value, reading.value);
                reading.has_min = GetNullableValue(sensor->Min, reading.min);
                reading.has_max = GetNullableValue(sensor->Max, reading.max);
                item.sensors.push_back(std::move(reading));
            }
        }
        int index = static_cast<int>(items.size());
        items.push_back(std::move(item));
        array<IHardware^>^ sub_hardware = hardware->SubHardware;
        if (sub_hardware != nullptr)
        {
            for (int i = 0; i < sub_hardware->Length; i++)
                AppendHardwareToSnapshot(sub_hardware[i], index, items);
        }
    }

    void COpenHardwareMonitor::GetHardwareInfo()
    {
        ResetAllValues();
        error_message.clear();
        try
        {
            //Detail snapshot: switch the extra hardware groups on/off before the update
            const bool detail_wanted = IsDetailSnapshotWanted();
            UpdateDetailEnableState(detail_wanted);
            //Sensor watch: take over a new request (may switch hardware groups on or off)
            UpdateWatchRequest();

            auto computer = MonitorGlobal::Instance()->computer;
            computer->Accept(MonitorGlobal::Instance()->updateVisitor);
            ResolveWatchedSensors();
            if (!m_watch_ids.empty() || m_watch_kinds != 0)
                ReadWatchedSensors();
            //Per vendor the GPU with the most video memory: the discrete card, not the integrated one of the CPU (a
            //Ryzen 7000/9000 with a Radeon card has two AMD GPUs; the first listed, often the idle iGPU, read 0 %)
            float gpu_memory[3]{ -1.f, -1.f, -1.f };
            for (int i = 0; i < computer->Hardware->Count; i++)
            {
                //The per-value outputs only come from the hardware groups the application enabled: a group that is
                //only open for the detail snapshot must not change them.
                HardwareType hardware_type = computer->Hardware[i]->HardwareType;
                if (((hardware_type == HardwareType::Cpu) && !m_app_cpu_enable)
                    || ((hardware_type == HardwareType::GpuNvidia || hardware_type == HardwareType::GpuAmd || hardware_type == HardwareType::GpuIntel) && !m_app_gpu_enable)
                    || ((hardware_type == HardwareType::Motherboard || hardware_type == HardwareType::Memory) && !m_app_mainboard_enable)
                    || (hardware_type == HardwareType::Storage && !m_app_hdd_enable))
                    continue;
                //查找硬件类型
                switch (hardware_type)
                {
                case HardwareType::Cpu:
                    if (m_cpu_temperature < 0)
                        GetCpuTemperature(computer->Hardware[i], m_cpu_temperature);
                    if (m_cpu_freq < 0)
                        GetCPUFreq(computer->Hardware[i], m_cpu_freq);
                    if (m_cpu_usage < 0)
                        GetCpuUsage(computer->Hardware[i], m_cpu_usage);
                    break;
                case HardwareType::GpuNvidia:
                    ReadGpu(computer->Hardware[i], gpu_memory[0], m_gpu_nvidia_temperature, m_gpu_nvidia_usage);
                    break;
                case HardwareType::GpuAmd:
                    ReadGpu(computer->Hardware[i], gpu_memory[1], m_gpu_ati_temperature, m_gpu_ati_usage);
                    break;
                case HardwareType::GpuIntel:
                    ReadGpu(computer->Hardware[i], gpu_memory[2], m_gpu_intel_temperature, m_gpu_intel_usage);
                    break;
                case HardwareType::Storage:
                {
                    float cur_hdd_temperature = -1;
                    GetHardwareTemperature(computer->Hardware[i], cur_hdd_temperature);
                    //m_all_hdd_temperature[ClrStringToStdWstring(computer->Hardware[i]->Name)] = cur_hdd_temperature;
                    InsertValueToMap(m_all_hdd_temperature, ClrStringToStdWstring(computer->Hardware[i]->Name), cur_hdd_temperature);
                    float cur_hdd_usage = -1;
                    GetHddUsage(computer->Hardware[i], cur_hdd_usage);
                    //m_all_hdd_usage[ClrStringToStdWstring(computer->Hardware[i]->Name)] = cur_hdd_usage;
                    InsertValueToMap(m_all_hdd_usage, ClrStringToStdWstring(computer->Hardware[i]->Name), cur_hdd_usage);
                    if (m_hdd_temperature < 0)
                        m_hdd_temperature = cur_hdd_temperature;
                }
                break;
                case HardwareType::Motherboard:
                    if (m_main_board_temperature < 0)
                        GetHardwareTemperature(computer->Hardware[i], m_main_board_temperature);
                    break;
                case HardwareType::Memory:
                    UpdateMemoryTemperature(computer->Hardware[i]);
                    break;
                default:
                    break;
                }
            }

            //Generic copy of every hardware item and sensor, built outside the lock and swapped in
            if (detail_wanted)
            {
                SensorSnapshot snapshot;
                for (int i = 0; i < computer->Hardware->Count; i++)
                    AppendHardwareToSnapshot(computer->Hardware[i], -1, snapshot.hardware);
                snapshot.tick = GetTickCount64();
                PSRWLOCK lock = reinterpret_cast<PSRWLOCK>(&m_snapshot_lock);
                AcquireSRWLockExclusive(lock);
                snapshot.sequence = ++m_snapshot_sequence;
                m_snapshot.hardware.swap(snapshot.hardware);
                m_snapshot.sequence = snapshot.sequence;
                m_snapshot.tick = snapshot.tick;
                ReleaseSRWLockExclusive(lock);
            }
        }
        catch (System::Exception^ e)
        {
            error_message = ClrStringToStdWstring(e->Message);
        }
    }

    ////////////////////////////////////////////////////////////////////////////////////
    MonitorGlobal::MonitorGlobal()
    {

    }

    MonitorGlobal::~MonitorGlobal()
    {

    }

    void MonitorGlobal::Init()
    {
        updateVisitor = gcnew UpdateVisitor();
        computer = gcnew Computer();
        computer->Open();
        //Only informational: a failed check must not make CreateInstance fail
        try
        {
            driver_status = CheckPawnIoDriver();
        }
        catch (Exception^)
        {
            driver_status = DriverStatus::Unknown;
        }
    }

    void MonitorGlobal::UnInit()
    {
        computer->Close();
    }

}
