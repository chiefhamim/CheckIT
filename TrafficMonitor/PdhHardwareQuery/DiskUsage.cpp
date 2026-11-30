#include "stdafx.h"
#include "DiskUsage.h"
#include <algorithm>
#include <cmath>

CPdhDiskUsage::CPdhDiskUsage()
    : CPdhQuery(_T("\\PhysicalDisk(*)\\% Idle Time"))
{
    m_isAvailable = Initialize();
    if (m_isAvailable)
    {
        // 预热：触发PDH内部初始化（首次QueryValues会填充实例列表）
        std::vector<CounterValueItem> dummy;
        QueryValues(dummy);
        ExtractDiskNames();
    }
}

CPdhDiskUsage::~CPdhDiskUsage()
{
}

void CPdhDiskUsage::ExtractDiskNames()
{
    std::vector<CounterValueItem> values;
    QueryValues(values);
    UpdateDiskNames(values);
}

void CPdhDiskUsage::UpdateDiskNames(const std::vector<CounterValueItem>& values)
{
    std::vector<CString> disk_names;
    disk_names.reserve(values.size());
    for (const auto& item : values)
        disk_names.emplace_back(item.name.c_str());

    std::lock_guard<std::mutex> lock(m_diskNamesMutex);
    if (disk_names != m_diskNames)
        m_diskNames.swap(disk_names);
}

std::vector<CString> CPdhDiskUsage::GetDiskNames() const
{
    std::lock_guard<std::mutex> lock(m_diskNamesMutex);
    return m_diskNames;
}

int CPdhDiskUsage::CalculateUtilization(double idleTime) const
{
    // 关键处理：NVMe/RAID等多队列磁盘的空闲时间可能 >100%
    // 例如: 4队列磁盘空闲时间=400% → 实际空闲=100% → 利用率=0%
    if (idleTime > 100.0)
        idleTime = 100.0;

    // 确保范围在0-100
    idleTime = (std::max)(0.0, (std::min)(100.0, idleTime));

    // 利用率 = 100% - 空闲时间
    double utilization = 100.0 - idleTime;
    return static_cast<int>(utilization + 0.5); // 四舍五入
}

bool CPdhDiskUsage::GetDiskUsage(int diskIndex, int& usage)
{
    //Resolve the index to a name first: the PDH instance order can change between queries
    std::wstring disk_name;
    {
        std::lock_guard<std::mutex> lock(m_diskNamesMutex);
        if (diskIndex >= 0 && diskIndex < static_cast<int>(m_diskNames.size()))
            disk_name = m_diskNames[diskIndex].GetString();
    }
    return GetDiskUsage(disk_name, usage);
}

bool CPdhDiskUsage::GetDiskUsage(const std::wstring& diskName, int& usage)
{
    usage = 0;
    if (!m_isAvailable)
        return false;

    std::vector<CounterValueItem> values;
    if (!QueryValues(values) || values.empty())
        return false;

    //Keep the name list current so a disk plugged in later can be found and selected
    UpdateDiskNames(values);

    if (diskName.empty())
        return false;
    for (const auto& item : values)
    {
        if (item.name == diskName)
        {
            if (!item.valid)
                return false;
            usage = CalculateUtilization(item.value);
            return true;
        }
    }
    return false;
}

int CPdhDiskUsage::FindDiskIndex(const std::wstring diskName)
{
    std::lock_guard<std::mutex> lock(m_diskNamesMutex);
    int disk_index = -1;
    for (int i = 0; i < static_cast<int>(m_diskNames.size()); i++)
    {
        if (diskName == m_diskNames[i].GetString())
        {
            disk_index = i;
            break;
        }
    }
    return disk_index;
}
