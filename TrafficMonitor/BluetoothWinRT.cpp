// BluetoothWinRT.cpp: the C++/WinRT parts of the Bluetooth tab (see BluetoothWinRT.h). No MFC, no precompiled header.
#include "BluetoothWinRT.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#pragma comment(lib, "windowsapp.lib")

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Devices::Radios;
using namespace winrt::Windows::Devices::Enumeration;
using namespace winrt::Windows::Devices::Bluetooth;

namespace
{
    using Clock = std::chrono::steady_clock;

    // Waits for an async operation, checking its status every 50 ms (no Completed delegate: an operation takes only one,
    // and a second wait_for on it throws "A delegate was assigned when not allowed"); cancels it on timeout or when
    // `cancel` turns true. True: completed (GetResults may still throw for an error result).
    std::atomic<bool> g_stopping{ false };

    template <typename Async>
    bool WaitFor(const Async& op, std::chrono::milliseconds timeout, const std::atomic<bool>* cancel = nullptr)
    {
        const auto deadline = Clock::now() + timeout;
        for (;;)
        {
            const AsyncStatus status = op.Status();
            if (status == AsyncStatus::Completed)
                return true;
            if (status != AsyncStatus::Started)
                return false;
            if ((cancel != nullptr && cancel->load()) || g_stopping.load() || Clock::now() >= deadline)
            {
                try { op.Cancel(); } catch (...) {}
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    // ---- Radio ----------------------------------------------------------------------------------------------------
    std::mutex g_radio_lock;
    Radio g_radio{ nullptr };
    RadioAccessStatus g_access{ RadioAccessStatus::Unspecified };
    std::optional<Clock::time_point> g_last_lookup;

    void LookupRadioLocked()
    {
        if (g_radio != nullptr)
            return;
        if (g_last_lookup && Clock::now() - *g_last_lookup < std::chrono::seconds(15))
            return;
        g_last_lookup = Clock::now();
        try
        {
            auto access = Radio::RequestAccessAsync();
            if (WaitFor(access, std::chrono::seconds(5)))
                g_access = access.GetResults();
            auto radios = Radio::GetRadiosAsync();
            if (!WaitFor(radios, std::chrono::seconds(5)))
                return;
            for (const Radio& radio : radios.GetResults())
            {
                if (radio.Kind() == RadioKind::Bluetooth)
                {
                    g_radio = radio;
                    break;
                }
            }
        }
        catch (...)
        {
            g_radio = nullptr;
        }
    }

    // ---- Pairing --------------------------------------------------------------------------------------------------
    std::mutex g_pair_lock;
    DeviceWatcher g_watcher{ nullptr };
    DeviceWatcher::Added_revoker g_added;
    DeviceWatcher::Updated_revoker g_updated;
    DeviceWatcher::Removed_revoker g_removed;
    std::map<std::wstring, DeviceInformation> g_devices;
    Bt::Rt::PairSink g_sink;

    enum class PinAnswer { None, Waiting, Accept, Decline };
    std::mutex g_pin_lock;
    std::condition_variable g_pin_cv;
    PinAnswer g_pin_answer{ PinAnswer::None };

    const wchar_t* const PROP_SIGNAL = L"System.Devices.Aep.SignalStrength";
    const wchar_t* const PROP_PRESENT = L"System.Devices.Aep.IsPresent";
    const wchar_t* const PROP_COD_MAJOR = L"System.Devices.Aep.Bluetooth.Cod.Major";
    const wchar_t* const PROP_COD_MINOR = L"System.Devices.Aep.Bluetooth.Cod.Minor";

    std::optional<int64_t> IntProperty(const DeviceInformation& info, const wchar_t* key)
    {
        try
        {
            IInspectable value = info.Properties().TryLookup(key);
            if (value == nullptr)
                return std::nullopt;
            if (auto v = value.try_as<IReference<int32_t>>()) return v.Value();
            if (auto v = value.try_as<IReference<uint8_t>>()) return v.Value();
            if (auto v = value.try_as<IReference<uint16_t>>()) return v.Value();
            if (auto v = value.try_as<IReference<uint32_t>>()) return v.Value();
            if (auto v = value.try_as<IReference<int16_t>>()) return v.Value();
            if (auto v = value.try_as<IReference<bool>>()) return v.Value() ? 1 : 0;
        }
        catch (...) {}
        return std::nullopt;
    }

    // Called with g_pair_lock held
    std::vector<Bt::Found> CurrentFound()
    {
        std::vector<Bt::Found> result;
        for (const auto& [id, info] : g_devices)
        {
            Bt::Found found;
            found.id = id;
            try { found.name = info.Name().c_str(); } catch (...) {}
            if (found.name.empty())
                continue;
            const auto present = IntProperty(info, PROP_PRESENT);
            if (present && *present == 0)
                continue;
            if (const auto rssi = IntProperty(info, PROP_SIGNAL))
                found.signal = std::clamp(static_cast<int>((*rssi + 100) * 100 / 60), 0, 100);     // -100 dBm: 0, -40 dBm: 100
            const auto major = IntProperty(info, PROP_COD_MAJOR);
            const auto minor = IntProperty(info, PROP_COD_MINOR);
            if (major)
                found.kind = Bt::KindFromClass(static_cast<uint32_t>(((*major & 0x1F) << 8) | ((minor ? (*minor & 0x3F) : 0) << 2)));
            result.push_back(std::move(found));
        }
        std::sort(result.begin(), result.end(), [](const Bt::Found& a, const Bt::Found& b)
            {
                if (a.signal != b.signal)
                    return a.signal > b.signal;
                return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
            });
        return result;
    }

    void PublishLocked()
    {
        if (g_sink.found)
            g_sink.found(CurrentFound());
    }

    void StopWatcherLocked()
    {
        g_added.revoke();
        g_updated.revoke();
        g_removed.revoke();
        if (g_watcher != nullptr)
        {
            try
            {
                const DeviceWatcherStatus status = g_watcher.Status();
                if (status == DeviceWatcherStatus::Started || status == DeviceWatcherStatus::EnumerationCompleted)
                    g_watcher.Stop();
            }
            catch (...) {}
            g_watcher = nullptr;
        }
    }

    std::wstring Name(const std::wstring& name)
    {
        return name.empty() ? std::wstring(L"the device") : name;
    }

    std::wstring ResultMessage(DevicePairingResultStatus status, const std::wstring& name, bool& ok)
    {
        ok = false;
        const std::wstring n = Name(name);
        switch (status)
        {
        case DevicePairingResultStatus::Paired: ok = true; return L"Paired with " + n + L".";
        case DevicePairingResultStatus::AlreadyPaired: ok = true; return n + L" is already paired.";
        case DevicePairingResultStatus::NotReadyToPair: return n + L" isn't ready to pair. Put it in pairing mode and try again.";
        case DevicePairingResultStatus::NotPaired: return L"Couldn't pair " + n + L".";
        case DevicePairingResultStatus::ConnectionRejected: return n + L" rejected the connection.";
        case DevicePairingResultStatus::TooManyConnections: return n + L" has too many connections. Disconnect it from another device and try again.";
        case DevicePairingResultStatus::HardwareFailure: return L"The Bluetooth adapter failed while pairing " + n + L".";
        case DevicePairingResultStatus::AuthenticationTimeout: return n + L" didn't answer in time.";
        case DevicePairingResultStatus::AuthenticationNotAllowed: return n + L" doesn't allow pairing this way.";
        case DevicePairingResultStatus::AuthenticationFailure: return L"Couldn't pair " + n + L": the codes didn't match or it declined.";
        case DevicePairingResultStatus::NoSupportedProfiles: return n + L" offers nothing Windows can use.";
        case DevicePairingResultStatus::ProtectionLevelCouldNotBeMet: return L"Couldn't pair " + n + L" securely.";
        case DevicePairingResultStatus::AccessDenied: return L"Windows denied pairing " + n + L".";
        case DevicePairingResultStatus::InvalidCeremonyData: return L"Couldn't pair " + n + L": it sent invalid pairing data.";
        case DevicePairingResultStatus::PairingCanceled: return L"Pairing " + n + L" was canceled.";
        case DevicePairingResultStatus::OperationAlreadyInProgress: return L"Windows is already pairing a device. Try again in a moment.";
        case DevicePairingResultStatus::RequiredHandlerNotRegistered: return n + L" needs a pairing method CheckIT doesn't offer. Pair it in Windows Settings.";
        case DevicePairingResultStatus::RejectedByHandler: return L"Pairing " + n + L" was declined.";
        case DevicePairingResultStatus::RemoteDeviceHasAssociation: return n + L" is paired to another device. Reset it and try again.";
        default: return L"Couldn't pair " + n + L".";
        }
    }
}

namespace Bt::Rt
{
    void SetStopping(bool stopping) { g_stopping = stopping; }

    void InitThread()
    {
        try { winrt::init_apartment(winrt::apartment_type::multi_threaded); } catch (...) {}
    }

    void UninitThread()
    {
        winrt::uninit_apartment();
    }

    RadioInfo GetRadio()
    {
        RadioInfo result;
        std::lock_guard<std::mutex> lock(g_radio_lock);
        LookupRadioLocked();
        if (g_radio == nullptr)
            return result;
        try
        {
            const RadioState state = g_radio.State();
            result.found = true;
            result.on = state == RadioState::On;
            result.allowed = g_access == RadioAccessStatus::Allowed;
        }
        catch (...)
        {
            g_radio = nullptr;      // the adapter went away: look it up again next time
            g_last_lookup.reset();
        }
        return result;
    }

    void ReleaseRadio()
    {
        std::lock_guard<std::mutex> lock(g_radio_lock);
        g_radio = nullptr;
        g_last_lookup.reset();
    }

    std::wstring SetRadio(bool on)
    {
        std::lock_guard<std::mutex> lock(g_radio_lock);
        g_last_lookup.reset();
        LookupRadioLocked();
        if (g_radio == nullptr)
            return L"Windows found no Bluetooth radio to switch.";
        if (g_access != RadioAccessStatus::Allowed)
            return L"Windows doesn't let CheckIT switch Bluetooth. Allow it in Settings > Privacy & security > Radios.";
        try
        {
            auto op = g_radio.SetStateAsync(on ? RadioState::On : RadioState::Off);
            if (!WaitFor(op, std::chrono::seconds(15)))
                return on ? L"Bluetooth didn't turn on in time." : L"Bluetooth didn't turn off in time.";
            switch (op.GetResults())
            {
            case RadioAccessStatus::Allowed: return std::wstring();
            case RadioAccessStatus::DeniedByUser: return L"Bluetooth switching is turned off for apps in Settings > Privacy & security > Radios.";
            case RadioAccessStatus::DeniedBySystem: return L"Windows blocked switching Bluetooth (airplane mode or a policy).";
            default: return on ? L"Couldn't turn Bluetooth on." : L"Couldn't turn Bluetooth off.";
            }
        }
        catch (const winrt::hresult_error& e)
        {
            g_radio = nullptr;
            return (on ? L"Couldn't turn Bluetooth on: " : L"Couldn't turn Bluetooth off: ") + std::wstring(e.message().c_str());
        }
    }

    void StartWatcher(const PairSink& sink)
    {
        std::lock_guard<std::mutex> lock(g_pair_lock);
        StopWatcherLocked();
        g_devices.clear();
        g_sink = sink;
        try
        {
            const hstring selector = L"(" + BluetoothDevice::GetDeviceSelectorFromPairingState(false) + L") OR (" +
                BluetoothLEDevice::GetDeviceSelectorFromPairingState(false) + L")";
            DeviceWatcher watcher{ nullptr };
            try
            {
                watcher = DeviceInformation::CreateWatcher(selector,
                    single_threaded_vector<hstring>({ PROP_SIGNAL, PROP_PRESENT, PROP_COD_MAJOR, PROP_COD_MINOR }),
                    DeviceInformationKind::AssociationEndpoint);
            }
            catch (...)
            {
                watcher = DeviceInformation::CreateWatcher(selector, single_threaded_vector<hstring>({ PROP_SIGNAL, PROP_PRESENT }),
                    DeviceInformationKind::AssociationEndpoint);
            }
            g_watcher = watcher;
            g_added = watcher.Added(auto_revoke, [](const DeviceWatcher& sender, const DeviceInformation& info)
                {
                    std::lock_guard<std::mutex> lock(g_pair_lock);
                    if (sender != g_watcher)
                        return;
                    g_devices.insert_or_assign(std::wstring(info.Id().c_str()), info);
                    PublishLocked();
                });
            g_updated = watcher.Updated(auto_revoke, [](const DeviceWatcher& sender, const DeviceInformationUpdate& update)
                {
                    std::lock_guard<std::mutex> lock(g_pair_lock);
                    if (sender != g_watcher)
                        return;
                    auto it = g_devices.find(update.Id().c_str());
                    if (it == g_devices.end())
                        return;
                    try { it->second.Update(update); } catch (...) {}
                    PublishLocked();
                });
            g_removed = watcher.Removed(auto_revoke, [](const DeviceWatcher& sender, const DeviceInformationUpdate& update)
                {
                    std::lock_guard<std::mutex> lock(g_pair_lock);
                    if (sender != g_watcher)
                        return;
                    if (g_devices.erase(update.Id().c_str()) != 0)
                        PublishLocked();
                });
            watcher.Start();
        }
        catch (...)
        {
            StopWatcherLocked();
        }
    }

    void StopWatcher()
    {
        std::lock_guard<std::mutex> lock(g_pair_lock);
        StopWatcherLocked();
        g_devices.clear();
        g_sink = PairSink();
    }

    void PairDevice(const std::wstring& id, const std::wstring& name, const PairSink& sink, const std::atomic<bool>& cancel)
    {
        {
            //Searching slows pairing down (classic inquiry): stop the watcher, the found list stays as it was
            std::lock_guard<std::mutex> lock(g_pair_lock);
            StopWatcherLocked();
        }
        {
            std::lock_guard<std::mutex> lock(g_pin_lock);
            g_pin_answer = PinAnswer::None;
        }
        auto fail = [&](const std::wstring& message)
            {
                if (!cancel && sink.stage)
                    sink.stage(PairStage::Failed, std::wstring(), message);
            };
        try
        {
            auto info_op = DeviceInformation::CreateFromIdAsync(id);
            if (!WaitFor(info_op, std::chrono::seconds(10), &cancel))
                return fail(Name(name) + L" is no longer nearby.");
            DeviceInformation info = info_op.GetResults();
            DeviceInformationCustomPairing custom = info.Pairing().Custom();
            PairSink handler_sink = sink;       // the handler may outlive this call by a moment: it keeps its own copy
            auto revoker = custom.PairingRequested(auto_revoke, [handler_sink](const DeviceInformationCustomPairing&, const DevicePairingRequestedEventArgs& args)
                {
                    switch (args.PairingKind())
                    {
                    case DevicePairingKinds::ConfirmOnly:
                        args.Accept();
                        break;
                    case DevicePairingKinds::DisplayPin:
                        if (handler_sink.stage)
                            handler_sink.stage(PairStage::ShowPin, args.Pin().c_str(), std::wstring());
                        args.Accept();
                        break;
                    case DevicePairingKinds::ConfirmPinMatch:
                    {
                        Deferral deferral = args.GetDeferral();
                        {
                            std::lock_guard<std::mutex> lock(g_pin_lock);
                            g_pin_answer = PinAnswer::Waiting;
                        }
                        if (handler_sink.stage)
                            handler_sink.stage(PairStage::ConfirmPin, args.Pin().c_str(), std::wstring());
                        bool accept = false;
                        {
                            std::unique_lock<std::mutex> lock(g_pin_lock);
                            g_pin_cv.wait_for(lock, std::chrono::seconds(60), [] { return g_pin_answer != PinAnswer::Waiting; });
                            accept = g_pin_answer == PinAnswer::Accept;
                            g_pin_answer = PinAnswer::None;
                        }
                        if (accept)
                        {
                            args.Accept();
                            if (handler_sink.stage)
                                handler_sink.stage(PairStage::Pairing, std::wstring(), std::wstring());
                        }
                        deferral.Complete();
                        break;
                    }
                    default:
                        break;      // ProvidePin and the rest: not offered, so not accepted (the pairing fails)
                    }
                });
            auto op = custom.PairAsync(DevicePairingKinds::ConfirmOnly | DevicePairingKinds::DisplayPin | DevicePairingKinds::ConfirmPinMatch,
                DevicePairingProtectionLevel::Default);
            const bool done = WaitFor(op, std::chrono::seconds(90), &cancel);
            if (!done)
            {
                CancelPin();
                if (cancel)
                    return;
                return fail(L"Pairing " + Name(name) + L" took too long.");
            }
            bool ok = false;
            std::wstring message = ResultMessage(op.GetResults().Status(), name, ok);
            if (!cancel && sink.stage)
                sink.stage(ok ? PairStage::Done : PairStage::Failed, std::wstring(), message);
        }
        catch (const winrt::hresult_error& e)
        {
            fail(L"Couldn't pair " + Name(name) + L": " + std::wstring(e.message().c_str()));
        }
        catch (...)
        {
            fail(L"Couldn't pair " + Name(name) + L".");
        }
    }

    void AnswerPin(bool accept)
    {
        {
            std::lock_guard<std::mutex> lock(g_pin_lock);
            if (g_pin_answer != PinAnswer::Waiting)
                return;
            g_pin_answer = accept ? PinAnswer::Accept : PinAnswer::Decline;
        }
        g_pin_cv.notify_all();
    }

    void CancelPin()
    {
        AnswerPin(false);
    }
}
