// LanHotspotWinRT.cpp: the Windows Mobile hotspot part of LanDevices (C++/WinRT, NetworkOperatorTetheringManager).
// Called only from CLanDevices' own hotspot worker thread, which initialises a multi-threaded apartment first
// (Lan::detail::HotspotThreadInit). Built without the precompiled header.
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Networking.NetworkOperators.h>
#include "LanDevices.h"

#pragma comment(lib, "windowsapp.lib")

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Networking::Connectivity;
using namespace winrt::Windows::Networking::NetworkOperators;

namespace Lan::detail
{
    static thread_local bool t_apartment = false;

    void HotspotThreadInit()
    {
        try
        {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            t_apartment = true;
        }
        catch (...) {}   // already initialised on this thread: leave it as it is
    }

    void HotspotThreadUninit()
    {
        if (t_apartment) winrt::uninit_apartment();
        t_apartment = false;
    }

    static std::wstring CapabilityText(TetheringCapability c)
    {
        switch (c)
        {
        case TetheringCapability::Enabled: return L"";
        case TetheringCapability::DisabledByGroupPolicy: return L"Mobile hotspot is turned off by group policy";
        case TetheringCapability::DisabledByHardwareLimitation: return L"Mobile hotspot needs a Wi-Fi adapter that can share";
        case TetheringCapability::DisabledByOperator: return L"Mobile hotspot is blocked by the mobile operator";
        case TetheringCapability::DisabledBySku: return L"Mobile hotspot is not available in this edition of Windows";
        case TetheringCapability::DisabledByRequiredAppNotInstalled: return L"Mobile hotspot needs an operator app that is not installed";
        case TetheringCapability::DisabledBySystemCapability: return L"Mobile hotspot is not allowed for this app";
        default: return L"Mobile hotspot is not available";
        }
    }

    static std::wstring StatusText(TetheringOperationStatus s)
    {
        switch (s)
        {
        case TetheringOperationStatus::Success: return L"";
        case TetheringOperationStatus::MobileBroadbandDeviceOff: return L"The mobile broadband adapter is off";
        case TetheringOperationStatus::WiFiDeviceOff: return L"Wi-Fi is off: turn it on to share the connection";
        case TetheringOperationStatus::EntitlementCheckTimeout: return L"The mobile operator did not answer in time";
        case TetheringOperationStatus::EntitlementCheckFailure: return L"The mobile operator does not allow sharing";
        case TetheringOperationStatus::OperationInProgress: return L"Another hotspot change is in progress";
        case TetheringOperationStatus::BluetoothDeviceOff: return L"Bluetooth is off";
        case TetheringOperationStatus::NetworkLimitedConnectivity: return L"The connection to share has limited connectivity";
        case TetheringOperationStatus::AlreadyOn: return L"";
        case TetheringOperationStatus::RadioRestriction: return L"A radio restriction (airplane mode?) blocks the hotspot";
        case TetheringOperationStatus::BandInterference: return L"The Wi-Fi band in use cannot host a hotspot";
        default: return L"Mobile hotspot could not be changed (unknown reason)";
        }
    }

    static std::wstring HresultText(const winrt::hresult_error& e)
    {
        std::wstring msg = e.message().c_str();
        while (!msg.empty() && (msg.back() == L'\n' || msg.back() == L'\r' || msg.back() == L' ' || msg.back() == L'.'))
            msg.pop_back();
        wchar_t buf[32];
        swprintf_s(buf, L" (0x%08X)", static_cast<unsigned>(e.code().value));
        return msg + buf;
    }

    // Fills out (supported/on/ssid/max_clients/clients/note). Never throws.
    void HotspotQuery(Hotspot& out, bool with_clients)
    {
        out = Hotspot{};
        try
        {
            ConnectionProfile profile = NetworkInformation::GetInternetConnectionProfile();
            if (!profile)
            {
                out.note = L"No internet connection to share";
                return;
            }
            TetheringCapability cap = NetworkOperatorTetheringManager::GetTetheringCapabilityFromConnectionProfile(profile);
            if (cap != TetheringCapability::Enabled)
            {
                out.note = CapabilityText(cap);
                return;
            }
            NetworkOperatorTetheringManager mgr = NetworkOperatorTetheringManager::CreateFromConnectionProfile(profile);
            if (!mgr)
            {
                out.note = L"Mobile hotspot is not available";
                return;
            }
            out.supported = true;
            out.on = mgr.TetheringOperationalState() == TetheringOperationalState::On;
            out.max_clients = static_cast<int>(mgr.MaxClientCount());
            try
            {
                if (auto cfg = mgr.GetCurrentAccessPointConfiguration())
                    out.ssid = cfg.Ssid().c_str();
            }
            catch (...) {}
            if (with_clients && out.on)
            {
                for (auto const& c : mgr.GetTetheringClients())
                {
                    HotspotClient hc;
                    hc.mac = c.MacAddress().c_str();
                    for (wchar_t& ch : hc.mac)
                    {
                        if (ch == L'-') ch = L':';
                        ch = static_cast<wchar_t>(towlower(ch));
                    }
                    auto names = c.HostNames();
                    if (names && names.Size() > 0)
                        hc.name = names.GetAt(0).DisplayName().c_str();
                    out.clients.push_back(std::move(hc));
                }
            }
        }
        catch (const winrt::hresult_error& e)
        {
            out.supported = false;
            out.note = L"Mobile hotspot: " + HresultText(e);
        }
        catch (...)
        {
            out.supported = false;
            out.note = L"Mobile hotspot is not available";
        }
    }

    // Starts or stops the hotspot. Waits up to ~20 s, polling the stop flag every 100 ms (cancels on stop).
    // Returns true on success; error is a readable reason otherwise.
    bool HotspotSet(bool on, const std::atomic<bool>& stop, std::wstring& error)
    {
        error.clear();
        try
        {
            ConnectionProfile profile = NetworkInformation::GetInternetConnectionProfile();
            if (!profile)
            {
                error = L"No internet connection to share";
                return false;
            }
            TetheringCapability cap = NetworkOperatorTetheringManager::GetTetheringCapabilityFromConnectionProfile(profile);
            if (cap != TetheringCapability::Enabled)
            {
                error = CapabilityText(cap);
                return false;
            }
            NetworkOperatorTetheringManager mgr = NetworkOperatorTetheringManager::CreateFromConnectionProfile(profile);
            bool is_on = mgr.TetheringOperationalState() == TetheringOperationalState::On;
            if (is_on == on)
                return true;
            IAsyncOperation<NetworkOperatorTetheringOperationResult> op = on ? mgr.StartTetheringAsync() : mgr.StopTetheringAsync();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            AsyncStatus st = AsyncStatus::Started;
            // poll Status() (wait_for would assign the Completed delegate again on every call: E_ILLEGAL_DELEGATE_ASSIGNMENT)
            while ((st = op.Status()) == AsyncStatus::Started)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (stop.load() || std::chrono::steady_clock::now() > deadline)
                {
                    op.Cancel();
                    error = stop.load() ? L"Cancelled" : L"Mobile hotspot did not respond in time";
                    return false;
                }
            }
            if (st != AsyncStatus::Completed)
            {
                error = st == AsyncStatus::Canceled ? L"Cancelled" : L"Mobile hotspot could not be changed";
                if (st == AsyncStatus::Error)
                {
                    try { op.GetResults(); }
                    catch (const winrt::hresult_error& e) { error = L"Mobile hotspot: " + HresultText(e); }
                }
                return false;
            }
            NetworkOperatorTetheringOperationResult r = op.GetResults();
            TetheringOperationStatus s = r.Status();
            if (s == TetheringOperationStatus::Success || s == TetheringOperationStatus::AlreadyOn)
                return true;
            error = StatusText(s);
            std::wstring extra = r.AdditionalErrorMessage().c_str();
            if (!extra.empty())
                error += L": " + extra;
            return false;
        }
        catch (const winrt::hresult_error& e)
        {
            error = L"Mobile hotspot: " + HresultText(e);
        }
        catch (...)
        {
            error = L"Mobile hotspot could not be changed";
        }
        return false;
    }
}
