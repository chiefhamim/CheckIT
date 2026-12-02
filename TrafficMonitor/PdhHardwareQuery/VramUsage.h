#pragma once
#include "PdhQuery.h"

// Video memory in use: "\GPU Adapter Memory(*)\Dedicated Usage" (any vendor, no admin rights, the number Task Manager
// shows as "Dedicated GPU memory"), and the adapter's dedicated memory from DXGI as the total. With more than one GPU
// the one using the most video memory is reported (on hybrid laptops: the GPU doing the work).
class CPdhVramUsage : public CPdhQuery
{
public:
    CPdhVramUsage();

    // used / total in bytes; percent 0-100. false: no reading (counter missing, no hardware GPU)
    bool GetVramUsage(unsigned long long& used, unsigned long long& total, int& percent);

private:
    void ReadTotals();
    std::map<std::wstring, unsigned long long> m_totals;    // "luid_0xHHHHHHHH_0xLLLLLLLL" -> dedicated video memory
    bool m_totals_read{};
    unsigned long long m_largest_total{};
};
