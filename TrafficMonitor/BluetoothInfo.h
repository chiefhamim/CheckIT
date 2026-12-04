#pragma once
// BluetoothInfo.h: the Bluetooth adapter and the paired devices, as Settings > Bluetooth & devices shows them, plus the
// actions the Bluetooth tab of the Board flyout offers (radio on/off, connect / disconnect audio devices, remove,
// make a device the sound output, pair a new device). A background thread polls; the UI reads copies (Get) and starts
// actions that run on a worker thread. Every change (poll result, action done, pairing step) raises the version.
//
// No MFC here (the file is built without the precompiled header) so the console test can use it as is.
#include <string>
#include <vector>
#include <cstdint>

namespace Bt
{
    // From the class of device (major / minor class)
    enum class Kind { Phone, Computer, Headset, Headphones, Speaker, CarAudio, TV, Mouse, Keyboard, Gamepad, Watch, Other };

    struct Device
    {
        std::wstring address;           // 12 upper-case hex digits, "7CE91397A212": the stable key
        std::wstring name;              // "soundcore Liberty 5"
        Kind kind{ Kind::Other };
        bool connected{};
        bool audio{};                   // has an audio endpoint: Connect / Disconnect / Sound output work for it
        bool default_output{};          // its playback endpoint is Windows' default (console) output now
        int battery{ -1 };              // 0..100 while connected and reported; -1 otherwise (never a stale value)
        int64_t last_used{};            // UTC FILETIME (100 ns since 1601) of the last connection; 0: unknown
        int64_t connected_since{};      // UTC FILETIME when this connection started (seen by CheckIT, else last_used); 0: unknown
        bool le_only{};                 // a Bluetooth LE device (no classic side): Remove / Connect go through Settings
        int battery_step{};             // 0: an exact level; 20: the level only comes in steps of 20 (a phone, through its
                                        // hands-free audio gateway: 0 / 20 / ... / 100), so "80" means about 61-80
    };

    struct Adapter
    {
        bool present{};                 // a Bluetooth radio exists
        bool radio_on{};
        bool radio_controllable{};      // SetRadio can switch it (Windows.Devices.Radios access allowed)
        std::wstring name;              // "MediaTek Bluetooth Adapter"
        std::wstring version;           // "5.4" (from the LMP version); empty: unknown
        std::wstring computer_name;     // the name nearby devices see
        std::wstring address;           // the radio's address, 12 hex digits
    };

    struct Found                        // a device found while pairing ("Add device")
    {
        std::wstring id;                // DeviceInformation id (pass to Pair)
        std::wstring name;
        Kind kind{ Kind::Other };
        int signal{ -1 };               // 0..100 from the RSSI when known
    };

    enum class PairStage { None, Searching, Pairing, ConfirmPin, ShowPin, Done, Failed };

    struct PairState
    {
        PairStage stage{ PairStage::None };
        std::wstring device_name;       // the device being paired
        std::wstring pin;               // ConfirmPin / ShowPin: the code ("482913")
        std::wstring message;           // Failed / Done: a short readable result
        std::vector<Found> found;       // while searching (and after): unpaired devices nearby, strongest first
    };

    struct BatterySample
    {
        int64_t time{};                 // UTC FILETIME
        int percent{};
    };

    struct Snapshot
    {
        Adapter adapter;
        std::vector<Device> devices;    // connected first, then by last_used (newest first)
        PairState pairing;
        std::wstring last_error;        // result of the last action that failed (readable); empty: none
        bool busy{};                    // an action is running
        uint64_t version{};
    };

    class CBluetooth
    {
    public:
        static CBluetooth& Instance();

        void Start();                                   // background polling (idempotent)
        void Stop();                                    // stops and joins every thread (on exit)
        void SetFastPolling(bool fast);                 // the flyout is open: poll every 3 s; else every 30 s
        void SetDataFile(const std::wstring& path);     // where battery history persists (call before Start)

        Snapshot Get() const;
        uint64_t GetVersion() const;
        // Battery samples of one device since `since` (UTC FILETIME), oldest first (one per minute at most while connected)
        std::vector<BatterySample> BatteryHistory(const std::wstring& address, int64_t since) const;

        // Actions (asynchronous; the result shows in the snapshot: state, last_error)
        void SetRadio(bool on);
        void Connect(const std::wstring& address);      // audio devices only
        void Disconnect(const std::wstring& address);   // audio devices only
        void Remove(const std::wstring& address);       // unpair
        void SetSoundOutput(const std::wstring& address);

        // Pairing ("Add device")
        void StartDiscovery();
        void StopDiscovery();                           // also cancels a pairing in progress
        void Pair(const std::wstring& found_id);
        void AnswerPin(bool accept);                    // ConfirmPin: the codes match (true) or not

        // Render test / console test: a fixed snapshot (no thread needed)
        void SetForTest(const Snapshot& snapshot, const std::vector<std::pair<std::wstring, std::vector<BatterySample>>>& history);

        static const wchar_t* KindName(Kind kind);      // "Phone", "Headset"... (English; the UI translates)

    private:
        CBluetooth();
        ~CBluetooth();
        struct Impl;
        Impl* m_impl;
    };
}
