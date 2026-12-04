#pragma once
// BluetoothWinRT.h: private to BluetoothInfo.cpp / BluetoothWinRT.cpp. The C++/WinRT parts of the Bluetooth tab (radio
// on/off through Windows.Devices.Radios, pairing through Windows.Devices.Enumeration) behind a plain C++ interface, so
// BluetoothInfo.cpp needs no WinRT headers. Every function here runs on CheckIT's own worker threads, which call
// InitThread first (multi-threaded apartment); none of them is called on the UI thread.
#include "BluetoothInfo.h"
#include <atomic>
#include <functional>

namespace Bt
{
    Kind KindFromClass(uint32_t class_of_device);       // BluetoothInfo.cpp

    namespace Rt
    {
        void SetStopping(bool stopping);                // CBluetooth::Stop: every pending WinRT wait gives up at once
        void InitThread();                              // winrt::init_apartment(multi_threaded) (also COM for this thread)
        void UninitThread();

        struct RadioInfo
        {
            bool found{};                               // Windows.Devices.Radios has a Bluetooth radio
            bool on{};
            bool allowed{};                             // access Allowed: SetRadio can switch it
        };
        RadioInfo GetRadio();                           // cached Radio object; looked up again when missing (throttled)
        std::wstring SetRadio(bool on);                 // empty: done; else a readable error
        void ReleaseRadio();                            // drops the cached Radio (a thread calls it before UninitThread)

        // Pairing ("Add device"). Callbacks may come from WinRT thread-pool threads.
        struct PairSink
        {
            std::function<void(std::vector<Found>)> found;      // the named, present, unpaired devices, strongest first
            std::function<void(PairStage stage, const std::wstring& pin, const std::wstring& message)> stage;
        };
        void StartWatcher(const PairSink& sink);        // (re)starts the device watcher
        void StopWatcher();
        // Blocks until the pairing ends, `cancel` turns true or 90 s pass. Reports stages through the sink.
        void PairDevice(const std::wstring& id, const std::wstring& name, const PairSink& sink, const std::atomic<bool>& cancel);
        void AnswerPin(bool accept);                    // any thread (no WinRT call): ends the ConfirmPin wait
        void CancelPin();                               // any thread: a pending ConfirmPin wait declines now
    }
}
