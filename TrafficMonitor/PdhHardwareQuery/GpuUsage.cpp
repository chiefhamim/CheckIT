#include "stdafx.h"
#include "GpuUsage.h"

///////////////////////////////////////////////////////////////////////////////////////////
// CPdhGPUUsage 实现
///////////////////////////////////////////////////////////////////////////////////////////
CPdhGPUUsage::CPdhGPUUsage()
: CPdhQuery(_T("\\GPU Engine(*)\\Utilization Percentage"))
{
}

CPdhGPUUsage::~CPdhGPUUsage()
{
}

bool CPdhGPUUsage::GetGpuUsage(int& usage)
{
    if (isInitialized)
    {
        std::vector<CounterValueItem> valueItems;
        if (QueryValues(valueItems))
        {
            if (!valueItems.empty())
            {
                //Instance names look like "pid_1234_luid_0x00000000_0x0000D1E2_phys_0_eng_3_engtype_VideoDecode".
                //Like Task Manager: sum each engine over all processes, a GPU's usage is the busiest of its
                //engines, and engines of different GPUs (e.g. iGPU + dGPU) are never added together.
                std::map<std::wstring, double> engine_usage_map;            //key: "luid_..._phys_N_eng_M"
                std::map<std::wstring, std::wstring> engine_adapter_map;    //engine key -> adapter key "luid_..._phys_N"
                for (const auto& item : valueItems)
                {
                    if (!item.valid)
                        continue;
                    std::wstring engine_key, adapter_key;
                    size_t luid_pos = item.name.find(L"luid_");
                    size_t eng_pos = (luid_pos == std::wstring::npos ? std::wstring::npos : item.name.find(L"_eng_", luid_pos));
                    size_t engtype_pos = (eng_pos == std::wstring::npos ? std::wstring::npos : item.name.find(L"_engtype_", eng_pos));
                    if (engtype_pos != std::wstring::npos)
                    {
                        engine_key = item.name.substr(luid_pos, engtype_pos - luid_pos);
                        adapter_key = item.name.substr(luid_pos, eng_pos - luid_pos);
                    }
                    else
                    {
                        //Unknown name format: group by engine type as before
                        size_t index = item.name.rfind(L'_');
                        engine_key = (index != std::wstring::npos ? item.name.substr(index + 1) : item.name);
                    }
                    engine_usage_map[engine_key] += item.value;
                    engine_adapter_map[engine_key] = adapter_key;
                }
                //Usage of each GPU = its busiest engine
                std::map<std::wstring, double> adapter_usage_map;
                for (const auto& item : engine_usage_map)
                {
                    double& adapter_usage = adapter_usage_map[engine_adapter_map[item.first]];
                    if (item.second > adapter_usage)
                        adapter_usage = item.second;
                }
                //No GPU selection exists in the settings, so report the busiest GPU
                //(on hybrid laptops this is the GPU that is actually doing the work).
                double max_value = 0;
                for (const auto& item : adapter_usage_map)
                {
                    if (item.second > max_value)
                        max_value = item.second;
                }

                usage = static_cast<int>(max_value + 0.5);  // 四舍五入
                usage = min(max(usage, 0), 100);        // 限制在0-100范围
                return true;
            }
        }
    }

    return false;
}
