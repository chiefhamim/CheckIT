#include "stdafx.h"
#include "CpuFreq.h"
#include <powerbase.h>
#include <sysinfoapi.h>


///////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////

typedef struct _PROCESSOR_POWER_INFORMATION {
    ULONG Number;
    ULONG MaxMhz;
    ULONG CurrentMhz;
    ULONG MhzLimit;
    ULONG MaxIdleState;
    ULONG CurrentIdleState;
} PROCESSOR_POWER_INFORMATION, * PPROCESSOR_POWER_INFORMATION;

CPdhCpuFreq::CPdhCpuFreq()
    : CPdhQuery(_T("\\Processor Information(_Total)\\% Processor Performance"))
{
    //获取max_cpu_freq
    //CallNtPowerInformation returns one entry per logical processor of ALL processor groups;
    //GetSystemInfo only counts the current group, which is too small on systems with more than 64 logical processors.
    DWORD processor_count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (processor_count == 0)
    {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        processor_count = si.dwNumberOfProcessors;
    }
    auto ppInfo = std::vector<PROCESSOR_POWER_INFORMATION>(processor_count);
    auto status = CallNtPowerInformation(POWER_INFORMATION_LEVEL::ProcessorInformation,
        NULL, 0, ppInfo.data(), static_cast<ULONG>(sizeof(PROCESSOR_POWER_INFORMATION) * ppInfo.size()));
    if (status == 0)    //STATUS_SUCCESS
    {
        for (size_t i = 0; i < ppInfo.size(); i++)
        {
            max_cpu_freq = max(max_cpu_freq, ppInfo[i].MaxMhz / 1000.f);
        }
    }
    //Fallback: nominal frequency of the first processor from the registry
    if (max_cpu_freq <= 0)
    {
        DWORD mhz{};
        DWORD size = sizeof(mhz);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"~MHz",
            RRF_RT_REG_DWORD, NULL, &mhz, &size) == ERROR_SUCCESS)
        {
            max_cpu_freq = mhz / 1000.f;
        }
    }
}

bool CPdhCpuFreq::GetCpuFreq(float& freq)
{
    //Without the maximum frequency the result would always be 0; let the caller use another source
    if (max_cpu_freq <= 0)
        return false;
    double value{};
    if (QueryValue(value))
    {
        freq = static_cast<float>(value / 100 * max_cpu_freq);
        return true;
    }
    return false;
}
