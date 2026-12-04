// DetailFlyoutWireless.cpp: the 1.0.5 wireless tabs of the details flyout. Board > Bluetooth (the adapter switch, the
// paired devices with Connect / Disconnect / Remove / sound output, a device's battery history, pairing a new device,
// adapter details), Network > Wi-Fi (switch, connection, signal history, nearby networks, channel use, saved networks)
// and Network > Devices (devices on the local network, an opt-in scan, Mobile hotspot). The data comes from the
// background managers (BluetoothInfo.h, WifiInfo.h, LanDevices.h); buttons carry command strings run here.
#include "stdafx.h"
#include "DetailFlyoutModel.h"
#include "TrafficMonitor.h"
#include "BluetoothInfo.h"
#include "WifiInfo.h"
#include "LanDevices.h"
#include <shellapi.h>
#include <algorithm>
#include <map>
#include <mutex>
#include <cmath>

namespace DetailFly
{
    namespace
    {
        /////////////////////////////////////////////////////////////////////
        // UI state shared by the builders and the commands (UI thread only)

        struct WirelessUi
        {
            std::wstring bt_selected;           // the device whose battery history shows (empty: the first with a battery)
            int bt_range{ 1 };                  // 0: 6 h, 1: 24 h, 2: 7 days
            std::wstring confirm;               // a two-step action waiting for its second click ("bt.remove:<address>")
            std::wstring dismissed_bt_error, dismissed_wifi_error, dismissed_lan_error;
            int wifi_band{ -1 };                // channel chart: 0: 2.4, 1: 5, 2: 6 GHz; -1: the connected band (else 2.4)
            bool wifi_all_nearby{};
            bool lan_all{};
        };
        WirelessUi& Ui()
        {
            static WirelessUi ui;
            return ui;
        }

        constexpr wchar_t G_BLUETOOTH = 0xE702, G_PHONE = 0xE8EA, G_HEADPHONES = 0xE7F6, G_HEADSET = 0xE95B, G_SPEAKER = 0xE7F5,
            G_TV = 0xE7F4, G_MOUSE = 0xE962, G_KEYBOARD = 0xE765, G_GAMEPAD = 0xE7FC, G_CAR = 0xE804, G_PC = 0xE977, G_LAPTOP = 0xE7F8,
            G_WIFI = 0xE701, G_ROUTER = 0xE968, G_PRINTER = 0xE749, G_HOTSPOT = 0xE704, G_ADD = 0xE710, G_LOCATION = 0xE81D,
            G_VOLUME = 0xE767, G_WARNING = 0xE7BA, G_REFRESH = 0xE72C, G_LOCK = 0xE72E, G_WATCH = 0xE916, G_DEVICE = 0xE772;

        int64_t NowFiletime()
        {
            FILETIME ft{};
            ::GetSystemTimeAsFileTime(&ft);
            return static_cast<int64_t>((static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime);
        }
        constexpr int64_t FT_SECOND = 10'000'000LL;
        constexpr int64_t FT_MINUTE = 60 * FT_SECOND;
        constexpr int64_t FT_HOUR = 60 * FT_MINUTE;
        constexpr int64_t FT_DAY = 24 * FT_HOUR;

        // "just now", "5 min", "3 h", "2 days" (no "ago": the caller's sentence has it)
        std::wstring Span(int64_t ft_span)
        {
            const int64_t s = (std::max)(0LL, ft_span / FT_SECOND);
            if (s < 60)
                return Tx(L"IDS_WL_SPAN_NOW", L"under a minute");
            if (s < 3600)
                return TxFormat(L"IDS_WL_SPAN_MIN", L"<%1%> min", { std::to_wstring(s / 60) });
            if (s < 86400)
                return TxFormat(L"IDS_WL_SPAN_HOURS", L"<%1%> h", { std::to_wstring(s / 3600) });
            const long long days = s / 86400;
            if (days < 60)
                return days == 1 ? Tx(L"IDS_WL_SPAN_DAY", L"1 day") : TxFormat(L"IDS_WL_SPAN_DAYS", L"<%1%> days", { std::to_wstring(days) });
            return TxFormat(L"IDS_WL_SPAN_MONTHS", L"<%1%> months", { std::to_wstring(days / 30) });
        }

        std::wstring Ago(int64_t when)
        {
            if (when <= 0)
                return {};
            const int64_t span = NowFiletime() - when;
            if (span < FT_MINUTE)
                return Tx(L"IDS_WL_JUST_NOW", L"just now");
            return TxFormat(L"IDS_WL_AGO", L"<%1%> ago", { Span(span) });
        }

        Block List(const std::wstring& caption, const std::wstring& note = {})
        {
            Block b;
            b.kind = BlockKind::List;
            b.caption = caption;
            b.note = note;
            return b;
        }

        Block Banner(Tone tone, ListItem&& item)
        {
            Block b;
            b.kind = BlockKind::Banner;
            b.tone = tone;
            b.items.push_back(std::move(item));
            return b;
        }

        ItemButton Button(const std::wstring& label, const std::wstring& command, ItemButton::Style style = ItemButton::Style::Secondary,
            Tone tone = Tone::Accent, bool enabled = true)
        {
            ItemButton b;
            b.label = label;
            b.command = command;
            b.style = style;
            b.tone = tone;
            b.enabled = enabled;
            return b;
        }

        // A button that asks for a second click: "Remove" -> "Remove?" in red
        ItemButton ConfirmButton(const std::wstring& label, const std::wstring& confirm_label, const std::wstring& command)
        {
            if (Ui().confirm == command)
                return Button(confirm_label, L"do:" + command, ItemButton::Style::Primary, Tone::Danger);
            return Button(label, L"ask:" + command, ItemButton::Style::Ghost);
        }

        Row KeyValue(const std::wstring& key, const std::wstring& value, COLORREF color)
        {
            Row row;
            row.key = key;
            row.value = value;
            row.color = color;
            return row;
        }

        Row Hint(const std::wstring& text)
        {
            Row row;
            row.key = text;
            row.hint = true;
            return row;
        }

        // An error banner (a failed action) the user can dismiss
        void ErrorBanner(Model& m, const std::wstring& error, const std::wstring& dismissed, const wchar_t* dismiss_command)
        {
            if (error.empty() || error == dismissed)
                return;
            ListItem it;
            it.id = L"err";
            it.glyph = G_WARNING;
            it.glyph_tone = Tone::Danger;
            it.title = error;
            it.buttons.push_back(Button(Tx(L"IDS_WL_DISMISS", L"Dismiss"), dismiss_command, ItemButton::Style::Ghost));
            it.copy = error;
            m.top.push_back(Banner(Tone::Danger, std::move(it)));
        }

        /////////////////////////////////////////////////////////////////////
        // Bluetooth

        wchar_t KindGlyph(Bt::Kind kind)
        {
            switch (kind)
            {
            case Bt::Kind::Phone: return G_PHONE;
            case Bt::Kind::Computer: return G_LAPTOP;
            case Bt::Kind::Headset: return G_HEADSET;
            case Bt::Kind::Headphones: return G_HEADPHONES;
            case Bt::Kind::Speaker: return G_SPEAKER;
            case Bt::Kind::CarAudio: return G_CAR;
            case Bt::Kind::TV: return G_TV;
            case Bt::Kind::Mouse: return G_MOUSE;
            case Bt::Kind::Keyboard: return G_KEYBOARD;
            case Bt::Kind::Gamepad: return G_GAMEPAD;
            case Bt::Kind::Watch: return G_WATCH;
            default: return G_BLUETOOTH;
            }
        }

        std::wstring KindText(Bt::Kind kind)
        {
            const wchar_t* english = Bt::CBluetooth::KindName(kind);
            return Tx((L"IDS_WL_BT_KIND_" + std::wstring(english)).c_str(), english);
        }

        Tone BatteryTone(int percent)
        {
            const int limit = theApp.m_general_data.device_battery_tip.enable ? theApp.m_general_data.device_battery_tip.tip_value : 20;
            return percent <= limit ? Tone::Danger : (percent <= 40 ? Tone::Warn : Tone::Success);
        }

        // "64%"; "~80%" when the device reports in steps (Bt::Device::battery_step)
        std::wstring BatteryText(const Bt::Device& d)
        {
            return Fmt(d.battery_step > 0 ? L"~%d%%" : L"%d%%", d.battery);
        }

        void PairingBlocks(Model& m, const Bt::Snapshot& s)
        {
            const Bt::PairState& p = s.pairing;
            if (p.stage == Bt::PairStage::None)
                return;
            if (p.stage == Bt::PairStage::ConfirmPin || p.stage == Bt::PairStage::ShowPin)
            {
                ListItem it;
                it.id = L"pin";
                it.glyph = G_LOCK;
                it.glyph_tone = Tone::Accent;
                it.title = p.stage == Bt::PairStage::ConfirmPin
                    ? TxFormat(L"IDS_WL_BT_CONFIRM_PIN", L"Does <%1%> show <%2%>?", { p.device_name, p.pin })
                    : TxFormat(L"IDS_WL_BT_ENTER_PIN", L"Enter <%1%> on <%2%>", { p.pin, p.device_name });
                it.detail = Tx(L"IDS_WL_BT_PIN_DETAIL", L"The code makes sure you pair the right device");
                if (p.stage == Bt::PairStage::ConfirmPin)
                {
                    it.buttons.push_back(Button(Tx(L"IDS_WL_NO", L"No"), L"bt.pin:0"));
                    it.buttons.push_back(Button(Tx(L"IDS_WL_YES_CONNECT", L"Yes, pair"), L"bt.pin:1", ItemButton::Style::Primary));
                }
                m.top.push_back(Banner(Tone::Accent, std::move(it)));
                return;
            }
            if (p.stage == Bt::PairStage::Done || p.stage == Bt::PairStage::Failed)
            {
                ListItem it;
                it.id = L"pairdone";
                const bool ok = p.stage == Bt::PairStage::Done;
                it.glyph = ok ? KindGlyph(Bt::Kind::Other) : G_WARNING;
                it.glyph_tone = ok ? Tone::Success : Tone::Danger;
                it.title = !p.message.empty() ? p.message
                    : (ok ? TxFormat(L"IDS_WL_BT_PAIRED", L"<%1%> is paired", { p.device_name })
                          : TxFormat(L"IDS_WL_BT_PAIR_FAILED", L"Couldn't pair <%1%>", { p.device_name }));
                it.buttons.push_back(Button(Tx(L"IDS_WL_DONE", L"Done"), L"bt.pairstop", ItemButton::Style::Ghost));
                m.top.push_back(Banner(ok ? Tone::Success : Tone::Danger, std::move(it)));
                return;
            }
            Block b = List(Tx(L"IDS_WL_BT_ADD_DEVICE", L"Add a device"),
                p.stage == Bt::PairStage::Pairing ? TxFormat(L"IDS_WL_BT_PAIRING", L"Pairing <%1%>...", { p.device_name })
                                                  : Tx(L"IDS_WL_BT_SEARCHING", L"Looking for devices..."));
            b.busy = true;
            b.header_button = Button(Tx(L"IDS_WL_STOP", L"Stop"), L"bt.pairstop", ItemButton::Style::Ghost);
            for (const Bt::Found& f : p.found)
            {
                ListItem it;
                it.id = L"found:" + f.id;
                it.glyph = KindGlyph(f.kind);
                it.title = f.name;
                it.detail = KindText(f.kind);
                if (f.signal >= 0)
                    it.detail += L" · " + TxFormat(L"IDS_WL_SIGNAL_PCT", L"signal <%1%>%", { std::to_wstring(f.signal) });
                it.buttons.push_back(Button(Tx(L"IDS_WL_BT_PAIR", L"Pair"), L"bt.pair:" + f.id, ItemButton::Style::Primary,
                    Tone::Accent, p.stage == Bt::PairStage::Searching));
                it.copy = f.name;
                b.items.push_back(std::move(it));
            }
            b.footnote = Tx(L"IDS_WL_BT_PAIR_HINT", L"Put the device in pairing mode: it shows up here when it is close by and discoverable.");
            m.top.push_back(std::move(b));
        }

        void BatteryHistoryBlock(Model& m, const Bt::Snapshot& s)
        {
            //The device: the one picked, else the first connected one with a battery level
            const Bt::Device* device = nullptr;
            for (const Bt::Device& d : s.devices)
            {
                if (!Ui().bt_selected.empty() && d.address == Ui().bt_selected)
                    device = &d;
            }
            if (device == nullptr)
            {
                for (const Bt::Device& d : s.devices)
                {
                    if (d.connected && d.battery >= 0)
                    {
                        device = &d;
                        break;
                    }
                }
            }
            if (device == nullptr)
                return;
            static const int64_t RANGE[]{ 6 * FT_HOUR, 24 * FT_HOUR, 7 * FT_DAY };
            const int range = (std::max)(0, (std::min)(2, Ui().bt_range));
            const int64_t now = NowFiletime();
            const int64_t since = now - RANGE[range];
            const std::vector<Bt::BatterySample> samples = Bt::CBluetooth::Instance().BatteryHistory(device->address, since);

            Block b;
            b.kind = BlockKind::Spark;
            b.caption = TxFormat(L"IDS_WL_BT_BATTERY_OF", L"<%1%> battery", { device->name });
            b.switch_labels = { L"6 h", L"24 h", Tx(L"IDS_WL_7_DAYS", L"7 d") };
            b.switch_commands = { L"ui.bt.range:0", L"ui.bt.range:1", L"ui.bt.range:2" };
            b.switch_index = range;
            //One point per bucket (60 across the range); a bucket without a sample is a gap unless a sample spans it
            constexpr int BUCKETS = 60;
            b.spark.assign(BUCKETS, -1.f);
            const int64_t bucket = RANGE[range] / BUCKETS;
            for (const Bt::BatterySample& sample : samples)
            {
                const int64_t i = (sample.time - since) / bucket;
                if (i >= 0 && i < BUCKETS)
                    b.spark[static_cast<size_t>(i)] = static_cast<float>(sample.percent) / 100.f;
            }
            //Fill holes between samples taken while it stayed connected (no sample is written while the level holds)
            for (int i = 1; i < BUCKETS; i++)
            {
                if (b.spark[i] < 0.f && b.spark[i - 1] >= 0.f)
                {
                    int next = i;
                    while (next < BUCKETS && b.spark[next] < 0.f)
                        next++;
                    const bool holds = (next < BUCKETS) ? (next - i) * bucket <= 15 * FT_MINUTE + bucket : device->connected;
                    if (holds)
                        b.spark[i] = b.spark[i - 1];
                }
            }
            if (device->connected && device->battery >= 0)
                b.spark.back() = static_cast<float>(device->battery) / 100.f;
            b.spark_tone = device->battery >= 0 ? BatteryTone(device->battery) : Tone::Success;
            if (theApp.m_general_data.device_battery_tip.enable)
            {
                b.threshold = static_cast<float>(theApp.m_general_data.device_battery_tip.tip_value) / 100.f;
                b.spark_axis[1] = TxFormat(L"IDS_WL_LOW_ALERT", L"Low alert <%1%>%", { std::to_wstring(theApp.m_general_data.device_battery_tip.tip_value) });
                b.axis_mid_tone = Tone::Danger;
            }
            b.spark_axis[0] = range == 0 ? L"−6 h" : (range == 1 ? L"−24 h" : L"−7 d");
            b.spark_axis[2] = Tx(L"IDS_WL_NOW", L"Now");
            //Stats: now, the drain rate over the range's last discharge, the time left at that rate
            const bool stepped = device->battery >= 0 && device->battery_step > 0;
            b.stats.push_back({ Tx(L"IDS_WL_NOW", L"Now"), device->battery >= 0 ? BatteryText(*device) : Tx(L"IDS_WL_NOT_CONNECTED", L"Not connected"),
                device->battery >= 0 ? BatteryTone(device->battery) : Tone::Muted });
            double rate = 0.0;      // % per hour
            //A level in steps of 20 jumps 80 -> 60 at some unknown point between: a rate or time left from it would look
            //precise and be wrong, so neither is shown, and the note says why
            if (stepped)
                b.footnote = TxFormat(L"IDS_WL_BT_BATTERY_STEPS", L"This device reports its battery to Windows in <%1%>% steps, so the level is approximate and there is no drain estimate.",
                    { std::to_wstring(device->battery_step) });
            else if (samples.size() >= 2)
            {
                //From the last charge peak to the newest sample
                size_t peak = samples.size() - 1;
                for (size_t i = samples.size() - 1; i-- > 0;)
                {
                    if (samples[i].percent < samples[i + 1].percent)
                        break;
                    peak = i;
                }
                const Bt::BatterySample& a = samples[peak];
                const Bt::BatterySample& z = samples.back();
                const double hours = static_cast<double>(z.time - a.time) / static_cast<double>(FT_HOUR);
                if (hours >= 0.25 && a.percent > z.percent)
                    rate = (a.percent - z.percent) / hours;
            }
            b.stats.push_back({ Tx(L"IDS_WL_DRAIN", L"Drain"), rate > 0.0 ? Fmt(L"%.1f%% / h", rate) : L"—" });
            std::wstring left = L"—";
            if (rate > 0.0 && device->battery > 0 && device->connected)
            {
                const long long minutes = std::llround(device->battery / rate * 60.0);     //rounded once, then split
                if (minutes >= 600)
                    left = TxFormat(L"IDS_WL_LEFT_H", L"~<%1%> h", { std::to_wstring(minutes / 60) });
                else if (minutes >= 60)
                    left = TxFormat(L"IDS_WL_LEFT_HM", L"~<%1%> h <%2%> min", { std::to_wstring(minutes / 60), Fmt(L"%02lld", minutes % 60) });
                else
                    left = TxFormat(L"IDS_WL_LEFT_M", L"~<%1%> min", { std::to_wstring(minutes) });
            }
            b.stats.push_back({ Tx(L"IDS_WL_TIME_LEFT", L"Time left"), left });
            m.top.push_back(std::move(b));
        }

        void AdapterBlock(Model& m, const Bt::Snapshot& s, COLORREF primary)
        {
            Block b;
            b.kind = BlockKind::Section;
            b.caption = Tx(L"IDS_WL_ADAPTER", L"Adapter");
            auto row = [&](const wchar_t* id, const wchar_t* key, const std::wstring& v)
            {
                if (!v.empty())
                    b.rows.push_back(KeyValue(Tx(id, key), v, primary));
            };
            row(L"IDS_WL_NAME", L"Name", s.adapter.name);
            row(L"IDS_WL_BT_VERSION", L"Bluetooth version", s.adapter.version);
            std::wstring address;
            for (size_t i = 0; i < s.adapter.address.size(); i++)
            {
                if (i > 0 && i % 2 == 0)
                    address += L':';
                address += s.adapter.address[i];
            }
            row(L"IDS_WL_ADDRESS", L"Address", address);
            row(L"IDS_WL_BT_VISIBLE_AS", L"Visible as", s.adapter.computer_name);
            if (!b.rows.empty())
                m.top.push_back(std::move(b));
        }
    }

    void BuildBluetoothTab(Model& m, const BuildContext& c)
    {
        m.link = Tx(L"IDS_WL_BT_SETTINGS", L"Bluetooth settings") + L" ›";
        m.link_action = LINK_URI;
        m.link_uri = L"ms-settings:bluetooth";
        const Bt::Snapshot s = Bt::CBluetooth::Instance().Get();
        if (!s.adapter.present)
        {
            Block none;
            none.kind = BlockKind::Section;
            none.caption = Tx(L"IDS_FLY_TAB_BLUETOOTH", L"Bluetooth");
            none.rows.push_back(Hint(Tx(L"IDS_WL_BT_NONE", L"No Bluetooth adapter found (or it is turned off in Device Manager)")));
            m.top.push_back(std::move(none));
            return;
        }
        //The radio
        {
            ListItem it;
            it.id = L"bt:radio";
            it.glyph = G_BLUETOOTH;
            it.glyph_tone = s.adapter.radio_on ? Tone::Accent : Tone::Neutral;
            it.tile = 36.f;
            it.title = Tx(L"IDS_FLY_TAB_BLUETOOTH", L"Bluetooth");
            it.detail = s.adapter.radio_on ? TxFormat(L"IDS_WL_BT_DISCOVERABLE", L"Discoverable as “<%1%>”", { s.adapter.computer_name })
                                           : Tx(L"IDS_WL_BT_OFF_DETAIL", L"Off: devices can't connect");
            it.has_switch = true;
            it.switch_on = s.adapter.radio_on;
            it.switch_enabled = s.adapter.radio_controllable && !s.busy;
            it.switch_label = s.adapter.radio_on ? Tx(L"IDS_WL_ON", L"On") : Tx(L"IDS_WL_OFF", L"Off");
            it.switch_command = s.adapter.radio_on ? L"bt.radio:0" : L"bt.radio:1";
            it.copy = it.title + L": " + it.switch_label;
            Block b = List({});
            b.items.push_back(std::move(it));
            m.top.push_back(std::move(b));
        }
        ErrorBanner(m, s.last_error, Ui().dismissed_bt_error, L"ui.bt.dismiss");
        if (!s.adapter.radio_on)
        {
            AdapterBlock(m, s, c.pal.primary);
            return;
        }
        PairingBlocks(m, s);

        //The devices
        {
            int connected = 0;
            for (const Bt::Device& d : s.devices)
                connected += d.connected ? 1 : 0;
            Block b = List(Tx(L"IDS_WL_DEVICES", L"Devices"),
                TxFormat(L"IDS_WL_BT_DEVICE_COUNT", L"<%1%> paired · <%2%> connected", { std::to_wstring(s.devices.size()), std::to_wstring(connected) }));
            if (s.pairing.stage == Bt::PairStage::None)
            {
                b.header_button = Button(Tx(L"IDS_WL_BT_ADD", L"Add device"), L"bt.discover", ItemButton::Style::Secondary);
                b.header_button.glyph = G_ADD;
            }
            std::wstring selected = Ui().bt_selected;
            if (selected.empty())
            {
                for (const Bt::Device& d : s.devices)
                {
                    if (d.connected && d.battery >= 0)
                    {
                        selected = d.address;
                        break;
                    }
                }
            }
            for (const Bt::Device& d : s.devices)
            {
                ListItem it;
                it.id = L"bt:" + d.address;
                it.glyph = KindGlyph(d.kind);
                it.glyph_tone = d.connected ? Tone::Accent : Tone::Neutral;
                it.title = d.name;
                if (d.connected)
                    it.detail = d.connected_since > 0 ? TxFormat(L"IDS_WL_BT_CONNECTED_FOR", L"Connected · <%1%>", { Span(NowFiletime() - d.connected_since) })
                                                      : Tx(L"IDS_WL_CONNECTED", L"Connected");
                else
                    it.detail = d.last_used > 0 ? TxFormat(L"IDS_WL_BT_LAST_CONNECTED", L"Last connected <%1%>", { Ago(d.last_used) })
                                                : Tx(L"IDS_WL_NOT_CONNECTED", L"Not connected");
                it.detail = KindText(d.kind) + L" · " + it.detail;
                if (d.battery >= 0)
                {
                    Pill p;
                    p.text = BatteryText(d);
                    p.battery = d.battery;
                    p.tone = BatteryTone(d.battery);
                    it.pills.push_back(p);
                }
                if (d.default_output)
                {
                    Pill p;
                    p.text = Tx(L"IDS_WL_BT_SOUND_OUTPUT", L"Sound");
                    p.glyph = G_VOLUME;
                    p.tone = Tone::Accent;
                    it.pills.push_back(p);
                }
                const bool busy = s.busy;
                if (d.le_only)
                {
                    //Bluetooth LE: Windows offers no classic remove / audio reconnect for it here: Settings does both
                    it.buttons.push_back(Button(Tx(L"IDS_WL_IN_SETTINGS", L"Manage in Settings"), L"open:ms-settings:bluetooth", ItemButton::Style::Ghost));
                }
                else if (d.audio)
                {
                    if (d.connected)
                    {
                        if (!d.default_output)
                            it.buttons.push_back(Button(Tx(L"IDS_WL_BT_PLAY_HERE", L"Play here"), L"bt.output:" + d.address, ItemButton::Style::Secondary, Tone::Accent, !busy));
                        it.buttons.push_back(Button(Tx(L"IDS_WL_DISCONNECT", L"Disconnect"), L"bt.disconnect:" + d.address, ItemButton::Style::Secondary, Tone::Accent, !busy));
                    }
                    else
                        it.buttons.push_back(Button(Tx(L"IDS_WL_CONNECT", L"Connect"), L"bt.connect:" + d.address, ItemButton::Style::Primary, Tone::Accent, !busy));
                }
                if (!d.le_only)
                    it.buttons.push_back(ConfirmButton(Tx(L"IDS_WL_REMOVE", L"Remove"), Tx(L"IDS_WL_REMOVE_CONFIRM", L"Remove?"), L"bt.remove:" + d.address));
                it.command = L"ui.bt.select:" + d.address;
                it.selected = d.address == selected && s.devices.size() > 1;
                it.copy = d.name + L" (" + KindText(d.kind) + L")" + (d.battery >= 0 ? L": " + BatteryText(d) : L"");
                b.items.push_back(std::move(it));
            }
            if (s.devices.empty())
                b.footnote = Tx(L"IDS_WL_BT_NO_DEVICES", L"No paired devices. Add one with Add device.");
            m.top.push_back(std::move(b));
        }
        BatteryHistoryBlock(m, s);
        AdapterBlock(m, s, c.pal.primary);
    }

    /////////////////////////////////////////////////////////////////////////
    // Wi-Fi

    namespace
    {
        std::wstring BandText(float ghz)
        {
            if (ghz <= 0.f)
                return {};
            return ghz < 3.f ? L"2.4 GHz" : (ghz < 5.9f ? L"5 GHz" : L"6 GHz");
        }
        int BandIndex(float ghz) { return ghz < 3.f ? 0 : (ghz < 5.9f ? 1 : 2); }

        Tone SignalTone(int quality) { return quality >= 60 ? Tone::Success : (quality >= 35 ? Tone::Warn : Tone::Danger); }

        void WifiChannels(Model& m, const Wifi::Snapshot& s)
        {
            if (s.nearby.empty())
                return;
            int band = Ui().wifi_band;
            if (band < 0)
                band = s.connection.connected ? BandIndex(s.connection.band_ghz) : 0;
            bool has[3]{};
            for (const Wifi::Network& n : s.nearby)
                has[BandIndex(n.band_ghz)] = true;
            if (!has[band])
                band = has[0] ? 0 : (has[1] ? 1 : 2);
            std::map<int, std::pair<int, int>> channels;    // channel -> networks, strongest quality
            if (band == 0)
            {
                for (int ch = 1; ch <= 13; ch++)
                    channels[ch] = { 0, 0 };
            }
            for (const Wifi::Network& n : s.nearby)
            {
                if (BandIndex(n.band_ghz) != band || n.channel <= 0)
                    continue;
                auto& e = channels[n.channel];
                e.first++;
                e.second = (std::max)(e.second, n.quality);
            }
            int most = 1;
            for (const auto& e : channels)
                most = (std::max)(most, e.second.first);
            Block b;
            b.kind = BlockKind::Bars;
            b.caption = Tx(L"IDS_WL_WIFI_CHANNELS", L"Channels");
            static const wchar_t* const BANDS[]{ L"2.4 GHz", L"5 GHz", L"6 GHz" };
            for (int i = 0; i < 3; i++)
            {
                if (has[i] || (s.connection.connected && BandIndex(s.connection.band_ghz) == i))
                {
                    b.switch_labels.push_back(BANDS[i]);
                    b.switch_commands.push_back(L"ui.wifi.band:" + std::to_wstring(i));
                    if (i == band)
                        b.switch_index = static_cast<int>(b.switch_labels.size()) - 1;
                }
            }
            int busiest = 0, busiest_n = 0;
            for (const auto& e : channels)
            {
                ColumnBar col;
                col.label = std::to_wstring(e.first);
                col.value = static_cast<float>(e.second.first) / static_cast<float>(most);
                col.highlight = s.connection.connected && s.connection.channel == e.first && s.connection.band_ghz > 0.f
                    && BandIndex(s.connection.band_ghz) == band;     //2.4 and 6 GHz share channel numbers
                col.tip = TxFormat(L"IDS_WL_WIFI_CHANNEL_TIP", L"Channel <%1%>: <%2%> networks", { col.label, std::to_wstring(e.second.first) });
                if (e.second.first > busiest_n)
                {
                    busiest_n = e.second.first;
                    busiest = e.first;
                }
                b.column_bars.push_back(std::move(col));
            }
            if (busiest_n > 1)
                b.footnote = TxFormat(L"IDS_WL_WIFI_BUSIEST", L"Busiest: channel <%1%> (<%2%> networks). Bar height: networks on the channel.",
                    { std::to_wstring(busiest), std::to_wstring(busiest_n) });
            m.top.push_back(std::move(b));
        }
    }

    void BuildWifiTab(Model& m, const BuildContext& c)
    {
        (void)c;
        m.link = Tx(L"IDS_WL_WIFI_SETTINGS", L"Wi-Fi settings") + L" ›";
        m.link_action = LINK_URI;
        m.link_uri = L"ms-settings:network-wifi";
        const Wifi::Snapshot s = Wifi::CWifi::Instance().Get();
        if (!s.present)
        {
            Block none;
            none.kind = BlockKind::Section;
            none.caption = Tx(L"IDS_FLY_TAB_WIFI", L"Wi-Fi");
            //version 0: the first read (started when this tab first showed) has not finished yet
            none.rows.push_back(Hint(s.version == 0 ? Tx(L"IDS_WL_CHECKING", L"Checking…") : Tx(L"IDS_WL_WIFI_NONE", L"No Wi-Fi adapter found")));
            m.top.push_back(std::move(none));
            return;
        }
        {
            ListItem it;
            it.id = L"wifi:radio";
            it.glyph = G_WIFI;
            it.glyph_tone = s.radio_on ? Tone::Accent : Tone::Neutral;
            it.tile = 36.f;
            it.title = Tx(L"IDS_FLY_TAB_WIFI", L"Wi-Fi");
            it.detail = s.adapter;
            if (s.hardware_off)
                it.detail = Tx(L"IDS_WL_WIFI_HW_OFF", L"Turned off by a hardware switch or airplane mode");
            it.has_switch = true;
            it.switch_on = s.radio_on;
            it.switch_enabled = !s.hardware_off && !s.busy;
            it.switch_label = s.radio_on ? Tx(L"IDS_WL_ON", L"On") : Tx(L"IDS_WL_OFF", L"Off");
            it.switch_command = s.radio_on ? L"wifi.radio:0" : L"wifi.radio:1";
            it.copy = it.title + L": " + it.switch_label;
            Block b = List({});
            b.items.push_back(std::move(it));
            m.top.push_back(std::move(b));
        }
        ErrorBanner(m, s.last_error, Ui().dismissed_wifi_error, L"ui.wifi.dismiss");
        if (s.location_blocked)
        {
            ListItem it;
            it.id = L"wifi:location";
            it.glyph = G_LOCATION;
            it.glyph_tone = Tone::Warn;
            it.title = Tx(L"IDS_WL_WIFI_LOCATION", L"Windows hides network names");
            it.detail = Tx(L"IDS_WL_WIFI_LOCATION_DETAIL", L"Turn on Location (and “Let desktop apps access”) to list them");
            it.buttons.push_back(Button(Tx(L"IDS_WL_OPEN_SETTINGS", L"Open settings"), L"open:ms-settings:privacy-location", ItemButton::Style::Primary, Tone::Warn));
            m.top.push_back(Banner(Tone::Warn, std::move(it)));
        }
        if (!s.radio_on)
            return;

        const COLORREF primary = c.pal.primary;
        const Wifi::Connection& cn = s.connection;
        if (cn.connected)
        {
            Block b = List(Tx(L"IDS_WL_CONNECTION", L"Connection"));
            ListItem it;
            it.id = L"wifi:current";
            it.glyph = G_WIFI;
            it.glyph_tone = SignalTone(cn.quality);
            const bool withheld = s.location_blocked && cn.ssid.empty() && cn.quality <= 0;    //Windows hides the details
            it.title = withheld ? Tx(L"IDS_WL_CONNECTED", L"Connected") : (cn.ssid.empty() ? Tx(L"IDS_WL_WIFI_HIDDEN", L"Hidden network") : cn.ssid);
            it.detail = withheld ? Tx(L"IDS_WL_WIFI_WITHHELD", L"Network details need Location (see above)") : Tx(L"IDS_WL_CONNECTED", L"Connected");
            if (!cn.ipv4.empty())
                it.detail += L" · " + cn.ipv4;
            if (!withheld)
            {
                it.right = Fmt(L"%d%%", cn.quality);
                it.right_sub = cn.rssi != 0 ? Fmt(L"%d dBm", cn.rssi) : std::wstring{};
            }
            it.right_tone = SignalTone(cn.quality);
            it.buttons.push_back(Button(Tx(L"IDS_WL_DISCONNECT", L"Disconnect"), L"wifi.disconnect", ItemButton::Style::Secondary, Tone::Accent, !s.busy));
            it.copy = it.title;
            b.items.push_back(std::move(it));
            m.top.push_back(std::move(b));

            Block d;
            d.kind = BlockKind::Section;
            d.caption = Tx(L"IDS_WL_DETAILS", L"Details");
            auto row = [&](const wchar_t* id, const wchar_t* key, const std::wstring& v)
            {
                if (!v.empty())
                    d.rows.push_back(KeyValue(Tx(id, key), v, primary));
            };
            {
                std::wstring band = BandText(cn.band_ghz);
                if (cn.channel > 0)
                    band += (band.empty() ? L"" : L" · ") + TxFormat(L"IDS_WL_WIFI_CHANNEL_N", L"channel <%1%>", { std::to_wstring(cn.channel) });
                row(L"IDS_WL_WIFI_BAND", L"Band", band);
            }
            row(L"IDS_WL_WIFI_STANDARD", L"Standard", cn.standard);
            row(L"IDS_WL_WIFI_SECURITY", L"Security", cn.security);
            if (cn.rx_mbps > 0.0 || cn.tx_mbps > 0.0)
                row(L"IDS_WL_WIFI_LINK", L"Link speed", Fmt(L"↓ %.0f / ↑ %.0f Mbps", cn.rx_mbps, cn.tx_mbps));
            if (cn.channel_use >= 0)
                row(L"IDS_WL_WIFI_CHANNEL_USE", L"Channel use", Fmt(L"%d%%", cn.channel_use));
            row(L"IDS_WL_WIFI_BSSID", L"BSSID", cn.bssid);
            m.top.push_back(std::move(d));

            if (s.signal.size() >= 2)
            {
                Block g;
                g.kind = BlockKind::Spark;
                g.caption = Tx(L"IDS_WL_WIFI_SIGNAL", L"Signal");
                g.note = Tx(L"IDS_WL_LAST_10_MIN", L"last 10 min");
                int lo = 0, sum = 0;
                for (size_t i = 0; i < s.signal.size(); i++)
                {
                    const int r = s.signal[i].rssi;
                    g.spark.push_back((std::max)(0.f, (std::min)(1.f, static_cast<float>(r + 90) / 60.f)));    // -90..-30 dBm
                    lo = i == 0 ? r : (std::min)(lo, r);
                    sum += r;
                }
                g.spark_tone = SignalTone(cn.quality);
                g.spark_axis[0] = L"−10 min";
                g.spark_axis[2] = Tx(L"IDS_WL_NOW", L"Now");
                g.stats.push_back({ Tx(L"IDS_WL_NOW", L"Now"), Fmt(L"%d dBm", s.signal.back().rssi), SignalTone(cn.quality) });
                g.stats.push_back({ Tx(L"IDS_WL_AVERAGE", L"Average"), Fmt(L"%d dBm", sum / static_cast<int>(s.signal.size())) });
                g.stats.push_back({ Tx(L"IDS_WL_WEAKEST", L"Weakest"), Fmt(L"%d dBm", lo) });
                m.top.push_back(std::move(g));
            }
        }
        else
        {
            Block b = List(Tx(L"IDS_WL_CONNECTION", L"Connection"));
            ListItem it;
            it.id = L"wifi:none";
            it.glyph = G_WIFI;
            it.title = Tx(L"IDS_WL_NOT_CONNECTED", L"Not connected");
            it.detail = Tx(L"IDS_WL_WIFI_PICK", L"Connect a saved network below, or pick one in Wi-Fi settings");
            b.items.push_back(std::move(it));
            m.top.push_back(std::move(b));
        }

        //Nearby
        if (!s.nearby.empty())
        {
            Block b = List(Tx(L"IDS_WL_WIFI_NEARBY", L"Nearby networks"), TxFormat(L"IDS_WL_WIFI_NEARBY_COUNT", L"<%1%> access points", { std::to_wstring(s.nearby.size()) }));
            b.header_button = Button(Tx(L"IDS_WL_RESCAN", L"Scan"), L"wifi.scan", ItemButton::Style::Ghost, Tone::Accent, !s.busy);
            b.header_button.glyph = G_REFRESH;
            const size_t limit = Ui().wifi_all_nearby ? s.nearby.size() : (std::min)(static_cast<size_t>(6), s.nearby.size());
            for (size_t i = 0; i < limit; i++)
            {
                const Wifi::Network& n = s.nearby[i];
                ListItem it;
                it.id = L"wifi:n:" + n.bssid;
                it.glyph = G_WIFI;
                it.glyph_tone = n.connected ? Tone::Accent : Tone::Neutral;
                it.tile = 28.f;
                it.title = n.ssid.empty() ? Tx(L"IDS_WL_WIFI_HIDDEN", L"Hidden network") : n.ssid;
                std::wstring detail = TxFormat(L"IDS_WL_WIFI_CH_N", L"Ch <%1%>", { std::to_wstring(n.channel) }) + L" · " + BandText(n.band_ghz);
                if (!n.security.empty())
                    detail += L" · " + n.security;
                if (n.channel_use >= 0)
                    detail += L" · " + TxFormat(L"IDS_WL_WIFI_USE_PCT", L"<%1%>% busy", { std::to_wstring(n.channel_use) });
                it.detail = detail;
                if (n.connected)
                    it.pills.push_back({ Tx(L"IDS_WL_CONNECTED", L"Connected"), Tone::Accent });
                else if (n.saved)
                    it.pills.push_back({ Tx(L"IDS_WL_SAVED", L"Saved"), Tone::Neutral });
                it.right = Fmt(L"%d%%", n.quality);
                it.right_sub = Fmt(L"%d dBm", n.rssi);
                it.right_tone = SignalTone(n.quality);
                it.copy = it.title + L" (" + n.bssid + L"): " + it.detail;
                b.items.push_back(std::move(it));
            }
            if (s.nearby.size() > 6)
            {
                ListItem more;
                more.id = L"wifi:more";
                more.title = Ui().wifi_all_nearby ? Tx(L"IDS_WL_SHOW_FEWER", L"Show fewer")
                                                  : TxFormat(L"IDS_WL_SHOW_ALL_N", L"Show all <%1%>", { std::to_wstring(s.nearby.size()) });
                more.command = L"ui.wifi.all";
                b.items.push_back(std::move(more));
            }
            m.top.push_back(std::move(b));
            WifiChannels(m, s);
        }

        //Saved
        if (!s.saved.empty())
        {
            Block b = List(Tx(L"IDS_WL_WIFI_SAVED", L"Saved networks"), std::to_wstring(s.saved.size()));
            for (const Wifi::Profile& p : s.saved)
            {
                ListItem it;
                it.id = L"wifi:p:" + p.name;
                it.glyph = G_WIFI;
                it.glyph_tone = p.connected ? Tone::Accent : Tone::Neutral;
                it.tile = 28.f;
                it.title = p.name;
                std::wstring detail = p.security;
                const std::wstring mode = p.auto_connect ? Tx(L"IDS_WL_WIFI_AUTO", L"Connects automatically") : Tx(L"IDS_WL_WIFI_MANUAL", L"Manual");
                detail += (detail.empty() ? L"" : L" · ") + mode;
                it.detail = detail;
                if (p.connected)
                    it.pills.push_back({ Tx(L"IDS_WL_CONNECTED", L"Connected"), Tone::Accent });
                else if (p.in_range)
                {
                    it.pills.push_back({ Tx(L"IDS_WL_IN_RANGE", L"In range"), Tone::Success });
                    it.buttons.push_back(Button(Tx(L"IDS_WL_CONNECT", L"Connect"), L"wifi.connect:" + p.name, ItemButton::Style::Primary, Tone::Accent, !s.busy));
                }
                else
                    it.status = Tx(L"IDS_WL_OUT_OF_RANGE", L"Not in range");
                it.buttons.push_back(ConfirmButton(Tx(L"IDS_WL_FORGET", L"Forget"), Tx(L"IDS_WL_FORGET_CONFIRM", L"Forget?"), L"wifi.forget:" + p.name));
                it.copy = p.name;
                b.items.push_back(std::move(it));
            }
            m.top.push_back(std::move(b));
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Devices on the network

    namespace
    {
        wchar_t LanGlyph(Lan::Kind kind)
        {
            switch (kind)
            {
            case Lan::Kind::ThisPC: return G_PC;
            case Lan::Kind::Router: return G_ROUTER;
            case Lan::Kind::Computer: return G_LAPTOP;
            case Lan::Kind::Phone: return G_PHONE;
            case Lan::Kind::Printer: return G_PRINTER;
            case Lan::Kind::TV: return G_TV;
            case Lan::Kind::Server: return G_PC;
            default: return G_DEVICE;
            }
        }
    }

    void BuildDevicesTab(Model& m, const BuildContext& c)
    {
        (void)c;
        const Lan::Snapshot s = Lan::CLanDevices::Instance().Get();
        ErrorBanner(m, s.last_error, Ui().dismissed_lan_error, L"ui.lan.dismiss");
        {
            std::wstring note = s.subnet;
            if (!s.interface_name.empty())
                note = s.interface_name + (note.empty() ? L"" : L" · " + note);
            Block b = List(Tx(L"IDS_WL_LAN_ON_NETWORK", L"On this network"), note);
            if (s.scanning)
            {
                b.busy = true;
                b.header_button = Button(Fmt(L"%d / %d", s.scan_done, s.scan_total), {}, ItemButton::Style::Ghost, Tone::Accent, false);
            }
            else
            {
                b.header_button = Button(Tx(L"IDS_WL_LAN_SCAN", L"Scan network"), L"lan.scan", ItemButton::Style::Secondary);
                b.header_button.glyph = G_REFRESH;
            }
            const int64_t now = NowFiletime();
            const size_t limit = Ui().lan_all ? s.devices.size() : (std::min)(static_cast<size_t>(8), s.devices.size());
            for (size_t i = 0; i < limit; i++)
            {
                const Lan::Device& d = s.devices[i];
                ListItem it;
                it.id = L"lan:" + d.ip;
                it.glyph = LanGlyph(d.kind);
                it.glyph_tone = d.self || d.gateway ? Tone::Accent : Tone::Neutral;
                it.tile = 30.f;
                it.title = !d.name.empty() ? d.name : (!d.vendor.empty() ? d.vendor + L" " + Tx(L"IDS_WL_LAN_DEVICE", L"device")
                                                                          : Tx(L"IDS_WL_LAN_UNKNOWN", L"Unknown device"));
                std::wstring detail = d.ip;
                if (!d.vendor.empty() && !d.name.empty())
                    detail += L" · " + d.vendor;
                if (!d.mac.empty())
                    detail += L" · " + d.mac;
                it.detail = detail;
                if (d.self)
                    it.pills.push_back({ Tx(L"IDS_WL_LAN_THIS_PC", L"This PC"), Tone::Accent });
                else if (d.gateway)
                    it.pills.push_back({ Tx(L"IDS_WL_LAN_ROUTER", L"Router"), Tone::Accent });
                else if (d.random_mac)
                    it.pills.push_back({ Tx(L"IDS_WL_LAN_PRIVATE", L"Private MAC"), Tone::Neutral });
                if (!d.self && d.last_seen > 0)
                {
                    const int64_t age = now - d.last_seen;
                    it.right = age < 2 * FT_MINUTE ? Tx(L"IDS_WL_LAN_ACTIVE", L"Active") : Ago(d.last_seen);
                    it.right_tone = age < 2 * FT_MINUTE ? Tone::Success : Tone::Muted;
                }
                it.copy = it.title + L" " + d.ip + (d.mac.empty() ? L"" : L" " + d.mac);
                b.items.push_back(std::move(it));
            }
            if (s.devices.size() > 8)
            {
                ListItem more;
                more.id = L"lan:more";
                more.title = Ui().lan_all ? Tx(L"IDS_WL_SHOW_FEWER", L"Show fewer")
                                          : TxFormat(L"IDS_WL_SHOW_ALL_N", L"Show all <%1%>", { std::to_wstring(s.devices.size()) });
                more.command = L"ui.lan.all";
                b.items.push_back(std::move(more));
            }
            if (s.version == 0 && s.devices.empty())
            {
                ListItem wait;
                wait.id = L"lan:checking";
                wait.title = Tx(L"IDS_WL_CHECKING", L"Checking…");
                b.items.push_back(std::move(wait));
            }
            b.footnote = Tx(L"IDS_WL_LAN_NOTE", L"Devices this PC has seen recently. Scan network pings every address once to find the quiet ones.");
            m.top.push_back(std::move(b));
        }
        //Mobile hotspot
        {
            const Lan::Hotspot& h = s.hotspot;
            Block b = List(Tx(L"IDS_WL_HOTSPOT", L"Mobile hotspot"));
            ListItem it;
            it.id = L"lan:hotspot";
            it.glyph = G_HOTSPOT;
            it.glyph_tone = h.on ? Tone::Accent : Tone::Neutral;
            it.title = h.ssid.empty() ? Tx(L"IDS_WL_HOTSPOT", L"Mobile hotspot") : h.ssid;
            if (!h.supported)
                it.detail = !h.note.empty() ? h.note : Tx(L"IDS_WL_HOTSPOT_NA", L"Not available on this PC");
            else if (h.on)
                it.detail = TxFormat(L"IDS_WL_HOTSPOT_CLIENTS", L"<%1%> of <%2%> devices connected", { std::to_wstring(h.clients.size()), std::to_wstring(h.max_clients) });
            else
                it.detail = Tx(L"IDS_WL_HOTSPOT_OFF", L"Share this PC's internet connection over Wi-Fi");
            it.has_switch = true;
            it.switch_on = h.on;
            it.switch_enabled = h.supported && !s.busy;
            it.switch_label = h.on ? Tx(L"IDS_WL_ON", L"On") : Tx(L"IDS_WL_OFF", L"Off");
            it.switch_command = h.on ? L"lan.hotspot:0" : L"lan.hotspot:1";
            it.copy = it.title;
            b.items.push_back(std::move(it));
            for (const Lan::HotspotClient& cl : h.clients)
            {
                ListItem ci;
                ci.id = L"lan:hc:" + cl.mac;
                ci.glyph = G_DEVICE;
                ci.tile = 28.f;
                ci.title = cl.name.empty() ? cl.mac : cl.name;
                ci.detail = cl.name.empty() ? std::wstring{} : cl.mac;
                ci.copy = ci.title;
                b.items.push_back(std::move(ci));
            }
            m.top.push_back(std::move(b));
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Plumbing

    bool IsWirelessTab(DetailDevice device, int tab)
    {
        tab = LogicalTab(device, tab);
        return (device == DetailDevice::BOARD && tab == BOARD_TAB_BLUETOOTH) || (device == DetailDevice::NET && (tab == NET_TAB_WIFI || tab == NET_TAB_DEVICES));
    }

    uint64_t WirelessVersion(DetailDevice device, int tab)
    {
        tab = LogicalTab(device, tab);
        if (device == DetailDevice::BOARD && tab == BOARD_TAB_BLUETOOTH)
            return Bt::CBluetooth::Instance().GetVersion();
        if (device == DetailDevice::NET && tab == NET_TAB_WIFI)
            return Wifi::CWifi::Instance().GetVersion();
        if (device == DetailDevice::NET && tab == NET_TAB_DEVICES)
            return Lan::CLanDevices::Instance().GetVersion();
        return 0;
    }

    void WirelessFastPolling(DetailDevice device, int tab, bool open)
    {
        tab = LogicalTab(device, tab);
        const GeneralSettingData& g = theApp.m_general_data;
        const bool bt = open && g.wireless_bluetooth && device == DetailDevice::BOARD && tab == BOARD_TAB_BLUETOOTH;
        const bool wifi = open && g.wireless_wifi && device == DetailDevice::NET && tab == NET_TAB_WIFI;
        const bool lan = open && g.wireless_lan && device == DetailDevice::NET && tab == NET_TAB_DEVICES;
        //Wi-Fi and the network's devices are read only for their tabs: they start the first time one is shown and
        //then keep a slow poll, so the tab is current the next time it opens. Start is a no-op once running.
        if (wifi)
            Wifi::CWifi::Instance().Start();
        if (lan)
            Lan::CLanDevices::Instance().Start();
        Bt::CBluetooth::Instance().SetFastPolling(bt);
        Wifi::CWifi::Instance().SetFastPolling(wifi);
        Lan::CLanDevices::Instance().SetFastPolling(lan);
        if (!open && Bt::CBluetooth::Instance().Get().pairing.stage == Bt::PairStage::Searching)
            Bt::CBluetooth::Instance().StopDiscovery();
        if (!open)
            Ui().confirm.clear();
    }

    void RunWirelessCommand(const std::wstring& command_in)
    {
        std::wstring command = command_in;
        WirelessUi& ui = Ui();
        //Two-step actions: the first click arms, the second runs
        if (command.rfind(L"ask:", 0) == 0)
        {
            ui.confirm = command.substr(4);
            return;
        }
        if (command.rfind(L"do:", 0) == 0)
            command = command.substr(3);
        ui.confirm.clear();
        //A new action: its error shows even when it reads like the one dismissed before
        if (command.rfind(L"bt.", 0) == 0)
            ui.dismissed_bt_error.clear();
        else if (command.rfind(L"wifi.", 0) == 0)
            ui.dismissed_wifi_error.clear();
        else if (command.rfind(L"lan.", 0) == 0)
            ui.dismissed_lan_error.clear();
        const size_t colon = command.find(L':');
        const std::wstring verb = command.substr(0, colon);
        const std::wstring arg = colon == std::wstring::npos ? std::wstring{} : command.substr(colon + 1);
        auto& bt = Bt::CBluetooth::Instance();
        auto& wifi = Wifi::CWifi::Instance();
        auto& lan = Lan::CLanDevices::Instance();
        if (verb == L"open")
            ::ShellExecuteW(nullptr, L"open", arg.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        else if (verb == L"bt.radio")
            bt.SetRadio(arg == L"1");
        else if (verb == L"bt.connect")
            bt.Connect(arg);
        else if (verb == L"bt.disconnect")
            bt.Disconnect(arg);
        else if (verb == L"bt.remove")
        {
            if (ui.bt_selected == arg)
                ui.bt_selected.clear();
            bt.Remove(arg);
        }
        else if (verb == L"bt.output")
            bt.SetSoundOutput(arg);
        else if (verb == L"bt.discover")
            bt.StartDiscovery();
        else if (verb == L"bt.pairstop")
            bt.StopDiscovery();
        else if (verb == L"bt.pair")
            bt.Pair(arg);
        else if (verb == L"bt.pin")
            bt.AnswerPin(arg == L"1");
        else if (verb == L"ui.bt.select")
            ui.bt_selected = arg;
        else if (verb == L"ui.bt.range")
            ui.bt_range = _wtoi(arg.c_str());
        else if (verb == L"ui.bt.dismiss")
            ui.dismissed_bt_error = bt.Get().last_error;
        else if (verb == L"wifi.radio")
            wifi.SetRadio(arg == L"1");
        else if (verb == L"wifi.connect")
            wifi.Connect(arg);
        else if (verb == L"wifi.disconnect")
            wifi.Disconnect();
        else if (verb == L"wifi.forget")
            wifi.Forget(arg);
        else if (verb == L"wifi.scan")
            wifi.ScanNow();
        else if (verb == L"ui.wifi.band")
            ui.wifi_band = _wtoi(arg.c_str());
        else if (verb == L"ui.wifi.all")
            ui.wifi_all_nearby = !ui.wifi_all_nearby;
        else if (verb == L"ui.wifi.dismiss")
            ui.dismissed_wifi_error = wifi.Get().last_error;
        else if (verb == L"lan.scan")
            lan.StartScan();
        else if (verb == L"lan.hotspot")
            lan.SetHotspot(arg == L"1");
        else if (verb == L"ui.lan.all")
            ui.lan_all = !ui.lan_all;
        else if (verb == L"ui.lan.dismiss")
            ui.dismissed_lan_error = lan.Get().last_error;
    }
}
