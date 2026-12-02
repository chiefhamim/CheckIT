#include "stdafx.h"
#include "VramUsage.h"
#include <dxgi.h>
#include <atlbase.h>
#pragma comment(lib, "dxgi.lib")

CPdhVramUsage::CPdhVramUsage()
    : CPdhQuery(_T("\\GPU Adapter Memory(*)\\Dedicated Usage"))
{
}

void CPdhVramUsage::ReadTotals()
{
    m_totals_read = true;
    CComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) || factory == nullptr)
        return;
    for (UINT i = 0;; i++)
    {
        CComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND || adapter == nullptr)
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)))
            continue;
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 || desc.VendorId == 0x1414)     //Microsoft Basic Render Driver
            continue;
        wchar_t key[64]{};
        swprintf_s(key, L"luid_0x%08X_0x%08X", static_cast<unsigned int>(desc.AdapterLuid.HighPart), static_cast<unsigned int>(desc.AdapterLuid.LowPart));
        const unsigned long long dedicated = static_cast<unsigned long long>(desc.DedicatedVideoMemory);
        m_totals[key] = dedicated;
        m_largest_total = max(m_largest_total, dedicated);
    }
}

bool CPdhVramUsage::GetVramUsage(unsigned long long& used, unsigned long long& total, int& percent)
{
    if (!isInitialized)
        return false;
    if (!m_totals_read)
        ReadTotals();
    std::vector<CounterValueItem> items;
    if (!QueryValues(items) || items.empty())
        return false;
    //Instances: "luid_0x00000000_0x0000D1E2_phys_0" (one per adapter)
    bool found = false;
    double best = -1.0;
    unsigned long long best_total = 0;
    for (const auto& item : items)
    {
        if (!item.valid)
            continue;
        const size_t luid_pos = item.name.find(L"luid_");
        const size_t phys_pos = (luid_pos == std::wstring::npos ? std::wstring::npos : item.name.find(L"_phys_", luid_pos));
        std::wstring key = (phys_pos == std::wstring::npos ? std::wstring() : item.name.substr(luid_pos, phys_pos - luid_pos));
        for (auto& ch : key)
            ch = static_cast<wchar_t>(towupper(ch));
        if (key.size() > 4)
            key.replace(0, 4, L"luid");
        //"0X" -> "0x" as written by ReadTotals
        for (size_t p = key.find(L"0X"); p != std::wstring::npos; p = key.find(L"0X", p + 2))
            key[p + 1] = L'x';
        auto iter = m_totals.find(key);
        if (iter == m_totals.end() && !m_totals.empty())
            continue;       //not a hardware adapter DXGI lists (software / Basic Render)
        if (item.value > best)
        {
            best = item.value;
            best_total = (iter != m_totals.end() ? iter->second : m_largest_total);
            found = true;
        }
    }
    if (!found || best < 0.0 || best_total == 0)
        return false;
    used = static_cast<unsigned long long>(best);
    total = best_total;
    percent = static_cast<int>(min(100.0, max(0.0, best * 100.0 / static_cast<double>(best_total))) + 0.5);
    return true;
}
