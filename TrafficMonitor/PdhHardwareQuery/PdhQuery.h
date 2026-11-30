#pragma once
#include <Pdh.h>
#include <PdhMsg.h>

class CPdhQuery
{
public:
    CPdhQuery(LPCTSTR _fullCounterPath);
    virtual ~CPdhQuery();

protected:
    bool Initialize();
    bool QueryValue(double& value);
    struct CounterValueItem
    {
        std::wstring name;
        double value{};
        bool valid{ true };     //false if PDH reported no valid data for this instance (value is 0 then)
    };
    bool QueryValues(std::vector<CounterValueItem>& values);
    //true if a PDH_FMT_COUNTERVALUE::CStatus holds valid data
    static bool IsValidCStatus(DWORD cstatus);

protected:
    HQUERY query = nullptr;
    HCOUNTER counter = nullptr;
    bool isInitialized = false;
    CString fullCounterPath;
};
