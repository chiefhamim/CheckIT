// OpenHardwareMonitorApi.h

#pragma once
#include <string>
#include "OpenHardwareMonitor/OpenHardwareMonitorApi.h"
#include "UpdateVisitor.h"
#include <map>

using namespace System;
using namespace LibreHardwareMonitor::Hardware;

namespace OpenHardwareMonitorApi {

    public class COpenHardwareMonitor : public IOpenHardwareMonitor
	{
    public:
        COpenHardwareMonitor();
        virtual ~COpenHardwareMonitor();

        virtual void GetHardwareInfo() override;
        virtual float CpuTemperature() override;
        virtual float GpuTemperature() override;
        virtual float HDDTemperature() override;
        virtual float MainboardTemperature() override;
        virtual float GpuUsage() override;
        virtual float CpuFreq() override;
        virtual float CpuUsage() override;
        virtual const std::map<std::wstring, float>& AllHDDTemperature() override;
        virtual const std::map<std::wstring, float>& AllCpuTemperature() override;
        virtual const std::map<std::wstring, float>& AllHDDUsage() override;
        virtual const std::wstring& CpuPreferredTemperatureName() override;
        virtual float MemoryTemperature() override;

        virtual void SetCpuEnable(bool enable) override;
        virtual void SetGpuEnable(bool enable) override;
        virtual void SetHddEnable(bool enable) override;
        virtual void SetMainboardEnable(bool enable) override;

        virtual void SetDetailSnapshotWanted(bool wanted) override;
        virtual bool IsDetailSnapshotWanted() override;
        virtual bool GetDetailSnapshot(SensorSnapshot& snapshot) override;

        virtual void SetSensorWatch(const std::vector<std::wstring>& identifiers, unsigned int kind_mask) override;
        virtual bool GetWatchedSensors(std::vector<WatchedSensor>& sensors, unsigned long long& generation) override;

    private:
        //Sensor watch (called inside GetHardwareInfo only)
        void UpdateWatchRequest();
        void ResolveWatchedSensors();
        void ReadWatchedSensors();
        void ResolveHardware(IHardware^ hardware, std::vector<WatchedSensor>& found);

        //Detail snapshot: switch the extra hardware groups on/off (called inside GetHardwareInfo only)
        void UpdateDetailEnableState(bool wanted);
        void ApplyEnableState();
        static void AppendHardwareToSnapshot(IHardware^ hardware, int parent, std::vector<HardwareItem>& items);

        bool GetHardwareTemperature(IHardware^ hardware, float& temperature);
        void ReadGpu(IHardware^ hardware, float& best_memory, float& temperature, float& usage);
        bool GetCpuTemperature(IHardware^ hardware, float& temperature);
        bool GetGpuUsage(IHardware^ hardware, float& gpu_usage);
        bool GetHddUsage(IHardware^ hardware, float& hdd_usage);
        bool GetCPUFreq(IHardware^ hardware, float& freq);
        bool GetCpuUsage(IHardware^ hardware, float& cpu_usage);
        void UpdateMemoryTemperature(IHardware^ hardware);
        void ResetAllValues();
        //向map中插入一个数值，如果key已经存在，则自动对新插入的key重命名
        static void InsertValueToMap(std::map<std::wstring, float>& value_map, const std::wstring& key, float value);

    private:
        float m_cpu_temperature{};
        float m_gpu_nvidia_temperature{};
        float m_gpu_ati_temperature{};
        float m_gpu_intel_temperature{};
        float m_hdd_temperature{};
        float m_main_board_temperature{};
        float m_memory_temperature{};
        float m_gpu_nvidia_usage{};
        float m_gpu_ati_usage{};
        float m_gpu_intel_usage{};
        float m_cpu_freq{};
        float m_cpu_usage{};
        std::map<std::wstring, float> m_all_hdd_temperature;
        std::map<std::wstring, float> m_all_cpu_temperature;
        std::map<std::wstring, float> m_all_cpu_clock;
        std::map<std::wstring, float> m_all_hdd_usage;
        std::wstring m_cpu_preferred_temperature_name;  //CPU sensor to use when the configured one is not available

        //Hardware groups the application enabled (Set*Enable). The per-value outputs only use these.
        bool m_app_cpu_enable{};
        bool m_app_gpu_enable{};
        bool m_app_mainboard_enable{};      //also the memory group
        bool m_app_hdd_enable{};
        //Detail snapshot
        volatile long m_detail_wanted{};            //set from any thread (InterlockedExchange)
        bool m_detail_hardware_enabled{};           //the extra groups for the snapshot are switched on
        unsigned long long m_detail_off_tick{};     //GetTickCount64() when the flag was first seen cleared, 0 if wanted
        void* m_snapshot_lock{};                    //SRWLOCK (SRWLOCK_INIT is all zero); guards m_snapshot and m_snapshot_sequence
        SensorSnapshot m_snapshot;
        unsigned long long m_snapshot_sequence{};
        //Sensor watch. The pending request is written by any thread (under m_snapshot_lock) and taken over in GetHardwareInfo.
        std::vector<std::wstring> m_watch_pending_ids;
        unsigned int m_watch_pending_kinds{};
        bool m_watch_pending_changed{};
        //Applied request (GetHardwareInfo only)
        std::vector<std::wstring> m_watch_ids;
        unsigned int m_watch_kinds{};
        unsigned int m_watch_groups{};              //WatchGroup bits switched on for the watch
        bool m_watch_resolve_needed{};
        unsigned long long m_watch_resolve_tick{};  //GetTickCount64() of the last lookup
        size_t m_watch_missing{};                   //requested identifiers not found at the last lookup
        int m_watch_hardware_count{ -1 };           //top-level hardware count at the last lookup
        //Results (under m_snapshot_lock)
        std::vector<WatchedSensor> m_watch_readings;
        unsigned long long m_watch_generation{};
        bool m_watch_has_readings{};
    };

    //一个单实例类
    //由于COpenHardwareMonitor是非托管类，不能将托管类的对象作为成员变量，此类用于保存托管类的对象
    public ref class MonitorGlobal
    {
    public:
        MonitorGlobal();
        ~MonitorGlobal();
        static MonitorGlobal^ Instance()
        {
            if (m_instance == nullptr)
            {
                m_instance = gcnew MonitorGlobal();
            }
            return m_instance;
        }

        void Init();
        void UnInit();

        Computer^ computer;
        UpdateVisitor^ updateVisitor{};
        //Sensors found for the sensor watch, in the order of COpenHardwareMonitor::m_watch_readings
        System::Collections::Generic::List<ISensor^>^ watchedSensors{};

    private:
        static MonitorGlobal^ m_instance{};
    };
}
