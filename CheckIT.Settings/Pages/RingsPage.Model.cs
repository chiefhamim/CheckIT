using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;

// Page-private model of the "Rings & layout" page: the ring list of CheckIT's modern taskbar styles as config.ini
// stores it ([rings], see TrafficMonitor\CheckitRings.h), the sensor data the running CheckIT hands over in
// settings_context.ini, and the value formatting of CRingEngine.
namespace CheckIT.Settings.Pages;

internal enum RingKind { Cpu, Gpu, Ram, Board, Net, Disk, Today, Fan, Sensor }

internal enum RingFanMode { Speed, Duty, None }

// OpenHardwareMonitorApi::SensorKind / HardwareKind (the names are the settings_context.ini values)
internal enum RingSensorKind
{
    Voltage, Current, Power, Clock, Temperature, Load, Frequency, Fan, Flow, Control, Level, Factor,
    Data, SmallData, Throughput, TimeSpan, Timing, Energy, Noise, Conductivity, Humidity, Other,
}

internal enum RingHardwareKind
{
    Motherboard, SuperIO, Cpu, Memory, GpuNvidia, GpuAmd, GpuIntel, Storage, Network, Cooler,
    EmbeddedController, Psu, Battery, PowerMonitor, Other,
}

internal enum RingSensorState { NotInBuild, MonitoringOff, Unknown, NotFound, Found }

/// <summary>One ring (RingGroupConfig).</summary>
internal sealed class RingGroup
{
    public RingKind Kind;
    public bool Enabled = true;
    public string Label = "";
    public bool CustomColor;
    public uint Color;                  // 0x00RRGGBB
    public List<string> Sources = new();
    public string Source2 = "";         // "" built-in, "none" hidden, else a sensor identifier
    public bool CustomRange;
    public double RangeMin;
    public double RangeMax = 100;
    public int Decimals = -1;
    public bool Reactive = true;
    public RingFanMode FanMode = RingFanMode.Speed;
    public double MaxSeen;

    public RingGroup Clone()
    {
        var g = (RingGroup)MemberwiseClone();
        g.Sources = new List<string>(Sources);
        return g;
    }

    public bool IsBuiltin => Kind != RingKind.Fan && Kind != RingKind.Sensor;
}

internal sealed class RingSensor
{
    public string Identifier = "";
    public string Name = "";
    public RingSensorKind Type = RingSensorKind.Other;
    public RingHardwareKind Hardware = RingHardwareKind.Other;
    public string HardwareName = "";
    public double? Value;
}

internal sealed class RingFan
{
    public string Identifier = "";
    public string ControlIdentifier = "";
    public string Name = "";
    public string HardwareName = "";
    public RingHardwareKind Hardware = RingHardwareKind.Other;
    public double? Rpm;
    public double? Duty;
    public double MaxRpm;
    public bool Gpu, IdleStop, Stopped;
}

/// <summary>
/// What only the running CheckIT knows, from settings_context.ini:
/// <code>
/// [ring_sensors]  state = found|not_found|scanning|monitoring_off|not_in_build, count = N,
///                 itemK = identifier|type|hardware type|value|name|hardware name
/// [ring_fans]     state = ..., count = N,
///                 itemK = identifier|control identifier|hardware type|rpm|duty|max rpm|flags|name|hardware name
/// [ring_live]     link_rx_bps = N, link_tx_bps = N, taskbar_light = 0|1
/// </code>
/// </summary>
internal sealed class RingContext
{
    public RingSensorState CatalogState = RingSensorState.Unknown;
    public List<RingSensor> Catalog = new();
    public RingSensorState FanState = RingSensorState.Unknown;
    public List<RingFan> Fans = new();
    public ulong LinkRxBps, LinkTxBps;
    public bool? TaskbarLight;

    public static string FilePath => Path.Combine(CheckitHost.ConfigDir, "settings_context.ini");

    public static RingContext Read()
    {
        var ctx = new RingContext();
        try
        {
            if (!File.Exists(FilePath))
                return ctx;
            var sections = ParseIni(FilePath);
            if (sections.TryGetValue("ring_sensors", out var s))
            {
                ctx.CatalogState = ParseState(s);
                foreach (var item in Items(s))
                {
                    var f = item.Split('|');
                    if (f.Length < 5 || f[0].Length == 0)
                        continue;
                    ctx.Catalog.Add(new RingSensor
                    {
                        Identifier = f[0],
                        Type = ParseEnum(f[1], RingSensorKind.Other),
                        Hardware = ParseEnum(f[2], RingHardwareKind.Other),
                        Value = ParseNumber(f[3]),
                        Name = f[4],
                        HardwareName = f.Length > 5 ? string.Join("|", f.Skip(5)) : "",
                    });
                }
                if (ctx.CatalogState == RingSensorState.Found && ctx.Catalog.Count == 0)
                    ctx.CatalogState = RingSensorState.NotFound;
            }
            if (sections.TryGetValue("ring_fans", out var fs))
            {
                ctx.FanState = ParseState(fs);
                foreach (var item in Items(fs))
                {
                    var f = item.Split('|');
                    if (f.Length < 8 || f[0].Length == 0)
                        continue;
                    ctx.Fans.Add(new RingFan
                    {
                        Identifier = f[0],
                        ControlIdentifier = f[1],
                        Hardware = ParseEnum(f[2], RingHardwareKind.Other),
                        Rpm = ParseNumber(f[3]),
                        Duty = ParseNumber(f[4]),
                        MaxRpm = ParseNumber(f[5]) ?? 0,
                        Gpu = f[6].Contains('g'),
                        IdleStop = f[6].Contains('i'),
                        Stopped = f[6].Contains('s'),
                        Name = f[7],
                        HardwareName = f.Length > 8 ? string.Join("|", f.Skip(8)) : "",
                    });
                }
            }
            if (sections.TryGetValue("ring_live", out var live))
            {
                if (live.TryGetValue("link_rx_bps", out var rx))
                    ulong.TryParse(rx, out ctx.LinkRxBps);
                if (live.TryGetValue("link_tx_bps", out var tx))
                    ulong.TryParse(tx, out ctx.LinkTxBps);
                if (live.TryGetValue("taskbar_light", out var light) && light.Length > 0)
                    ctx.TaskbarLight = light == "1" || light.Equals("true", StringComparison.OrdinalIgnoreCase);
            }
        }
        catch
        {
            // A half-written file: keep what was read
        }
        return ctx;
    }

    private static IEnumerable<string> Items(Dictionary<string, string> section)
    {
        int count = section.TryGetValue("count", out var c) && int.TryParse(c, out var n) ? n : 0;
        for (int i = 0; i < count; i++)
            if (section.TryGetValue($"item{i}", out var v) && v.Length > 0)
                yield return v;
    }

    private static RingSensorState ParseState(Dictionary<string, string> section)
    {
        section.TryGetValue("state", out var s);
        return (s ?? "").ToLowerInvariant() switch
        {
            "found" => RingSensorState.Found,
            "not_found" => RingSensorState.NotFound,
            "monitoring_off" => RingSensorState.MonitoringOff,
            "not_in_build" => RingSensorState.NotInBuild,
            _ => RingSensorState.Unknown,
        };
    }

    private static T ParseEnum<T>(string text, T fallback) where T : struct =>
        Enum.TryParse<T>(text.Trim(), true, out var v) ? v : fallback;

    private static double? ParseNumber(string text) =>
        double.TryParse(text.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out var v) && double.IsFinite(v) ? v : null;

    /// <summary>One pass over the file (the sensor list can have thousands of lines).</summary>
    private static Dictionary<string, Dictionary<string, string>> ParseIni(string path)
    {
        var result = new Dictionary<string, Dictionary<string, string>>(StringComparer.OrdinalIgnoreCase);
        Dictionary<string, string>? current = null;
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        using var reader = new StreamReader(stream, Encoding.UTF8, true);
        string? raw;
        while ((raw = reader.ReadLine()) != null)
        {
            var line = raw.Trim();
            if (line.Length == 0 || line[0] == ';')
                continue;
            if (line[0] == '[' && line[^1] == ']')
            {
                var name = line[1..^1];
                if (!result.TryGetValue(name, out current))
                    result[name] = current = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                continue;
            }
            int eq = line.IndexOf('=');
            if (current != null && eq > 0)
                current[line[..eq].Trim()] = line[(eq + 1)..].Trim();
        }
        return result;
    }
}

/// <summary>The [rings] section and the taskbar data the ring list is derived from (CRingEngine Load / SaveTo / DeriveSettings).</summary>
internal static class RingsConfig
{
    public const string Section = "rings";
    public const string SourceNone = "none";
    public const int MaxLabelLength = 16;

    // DisplayItem (DisplayItem.h) as bits of [task_bar] tbar_display_item
    public const int TDI_UP = 0, TDI_DOWN = 1, TDI_CPU = 2, TDI_MEMORY = 3, TDI_GPU_USAGE = 4, TDI_CPU_TEMP = 5, TDI_GPU_TEMP = 6,
        TDI_HDD_TEMP = 7, TDI_MAIN_BOARD_TEMP = 8, TDI_HDD_USAGE = 9, TDI_TOTAL_SPEED = 10, TDI_CPU_FREQ = 11, TDI_TODAY_TRAFFIC = 12, TDI_GPU_VRAM = 13;
    public const int BuiltinItemCount = 14;
    public const int DefaultDisplayItems = (1 << TDI_UP) | (1 << TDI_DOWN);

    private static readonly (RingKind Kind, string Key)[] Kinds =
    {
        (RingKind.Cpu, "cpu"), (RingKind.Gpu, "gpu"), (RingKind.Ram, "ram"), (RingKind.Board, "board"), (RingKind.Net, "net"),
        (RingKind.Disk, "disk"), (RingKind.Today, "today"), (RingKind.Fan, "fan"), (RingKind.Sensor, "sensor"),
    };

    public static string KindKey(RingKind kind) => Kinds.First(k => k.Kind == kind).Key;

    public static bool KindFromKey(string key, out RingKind kind)
    {
        foreach (var k in Kinds)
            if (k.Key.Equals(key, StringComparison.OrdinalIgnoreCase))
            {
                kind = k.Kind;
                return true;
            }
        kind = RingKind.Cpu;
        return false;
    }

    /// <summary>CIniHelper::GetString: a leading / trailing '"' or '$' is removed.</summary>
    public static string GetString(IniFile ini, string section, string key, string fallback)
    {
        var s = ini.Get(section, key, fallback);
        if (s.Length > 0 && (s[0] == '"' || s[0] == '$'))
            s = s[1..];
        if (s.Length > 0 && (s[^1] == '"' || s[^1] == '$'))
            s = s[..^1];
        return s;
    }

    private static double ParseDouble(string s) =>
        double.TryParse(s.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out var v) ? v : 0;     // _wtof

    /// <summary>printf "%g"</summary>
    public static string G(double value) => value.ToString("G6", CultureInfo.InvariantCulture).ToLowerInvariant();

    public static List<string> SplitSources(string text)
    {
        var list = new List<string>();
        foreach (var part in text.Split('|'))
        {
            var item = part.Trim(' ');
            if (item.Length > 0 && !list.Contains(item))
                list.Add(item);
        }
        return list;
    }

    public static bool ColorFromString(string text, out uint color)
    {
        color = 0;
        var hex = text.StartsWith('#') ? text[1..] : text;
        return hex.Length == 6 && uint.TryParse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out color);
    }

    public static string ColorToString(uint rgb) => $"#{rgb & 0xFFFFFF:X6}";

    /// <summary>The groups of [rings]; null when count is absent (the list is derived from the taskbar items).</summary>
    public static List<RingGroup>? Load(IniFile ini)
    {
        int count = ini.GetInt(Section, "count", -1);
        if (count < 0)
            return null;
        var groups = new List<RingGroup>();
        for (int i = 0; i < count && i < 64; i++)
        {
            string K(string name) => $"g{i}_{name}";
            if (!KindFromKey(GetString(ini, Section, K("kind"), ""), out var kind))
                continue;
            var g = new RingGroup { Kind = kind };
            g.Enabled = GetBool(ini, K("enabled"), true);
            g.Label = GetString(ini, Section, K("label"), "");
            if (ColorFromString(GetString(ini, Section, K("color"), ""), out var color))
            {
                g.CustomColor = true;
                g.Color = color;
            }
            g.Sources = SplitSources(GetString(ini, Section, K("source"), ""));
            g.Source2 = GetString(ini, Section, K("source2"), "");
            var range = GetString(ini, Section, K("range"), "auto");
            int comma = range.IndexOf(',');
            if (comma >= 0)
            {
                double min = ParseDouble(range[..comma]), max = ParseDouble(range[(comma + 1)..]);
                if (max > min)
                {
                    g.CustomRange = true;
                    g.RangeMin = min;
                    g.RangeMax = max;
                }
            }
            g.Decimals = Math.Clamp(ini.GetInt(Section, K("decimals"), -1), -1, 3);
            g.Reactive = GetBool(ini, K("reactive"), true);
            var mode = GetString(ini, Section, K("fan_mode"), "speed");
            g.FanMode = mode == "duty" ? RingFanMode.Duty : mode == "none" ? RingFanMode.None : RingFanMode.Speed;
            g.MaxSeen = Math.Max(0, ParseDouble(GetString(ini, Section, K("max_seen"), "0")));
            groups.Add(g);
        }
        return groups;
    }

    // CIniHelper::GetBool: "true" / "false", else the number
    private static bool GetBool(IniFile ini, string key, bool fallback)
    {
        var v = ini.Get(Section, key, fallback ? "true" : "false");
        if (v == "true")
            return true;
        if (v == "false")
            return false;
        return int.TryParse(v, out var n) ? n != 0 : fallback;
    }

    /// <summary>CRingEngine::SaveTo: the section is rewritten; an unconfigured list writes no section.</summary>
    public static void Save(IniFile ini, List<RingGroup>? groups)
    {
        ini.RemoveSection(Section);
        if (groups == null)
            return;
        ini.Set(Section, "version", 1);
        ini.Set(Section, "count", groups.Count);
        for (int i = 0; i < groups.Count; i++)
        {
            var g = groups[i];
            string K(string name) => $"g{i}_{name}";
            ini.Set(Section, K("kind"), KindKey(g.Kind));
            ini.Set(Section, K("enabled"), g.Enabled);
            ini.Set(Section, K("label"), $"\"{g.Label}\"");
            ini.Set(Section, K("color"), g.CustomColor ? ColorToString(g.Color) : "");
            ini.Set(Section, K("source"), $"\"{string.Join("|", g.Sources)}\"");
            ini.Set(Section, K("source2"), $"\"{g.Source2}\"");
            ini.Set(Section, K("range"), g.CustomRange ? $"{G(g.RangeMin)},{G(g.RangeMax)}" : "auto");
            ini.Set(Section, K("decimals"), g.Decimals);
            ini.Set(Section, K("reactive"), g.Reactive);
            if (g.Kind == RingKind.Fan)
                ini.Set(Section, K("fan_mode"), g.FanMode == RingFanMode.Duty ? "duty" : g.FanMode == RingFanMode.None ? "none" : "speed");
            if (g.Kind == RingKind.Fan || g.Kind == RingKind.Sensor)
                ini.Set(Section, K("max_seen"), G(Math.Round(g.MaxSeen * 10, MidpointRounding.AwayFromZero) / 10));
        }
    }

    public static RingKind? KindOfItem(int item) => item switch
    {
        TDI_CPU or TDI_CPU_TEMP or TDI_CPU_FREQ => RingKind.Cpu,
        TDI_GPU_USAGE or TDI_GPU_TEMP or TDI_GPU_VRAM => RingKind.Gpu,
        TDI_MEMORY => RingKind.Ram,
        TDI_UP or TDI_DOWN or TDI_TOTAL_SPEED => RingKind.Net,
        TDI_HDD_USAGE or TDI_HDD_TEMP => RingKind.Disk,
        TDI_MAIN_BOARD_TEMP => RingKind.Board,
        TDI_TODAY_TRAFFIC => RingKind.Today,
        _ => null,
    };

    public static int[] ItemsOfKind(RingKind kind) => kind switch
    {
        RingKind.Cpu => new[] { TDI_CPU, TDI_CPU_TEMP, TDI_CPU_FREQ },
        RingKind.Gpu => new[] { TDI_GPU_USAGE, TDI_GPU_TEMP, TDI_GPU_VRAM },
        RingKind.Ram => new[] { TDI_MEMORY },
        RingKind.Board => new[] { TDI_MAIN_BOARD_TEMP },
        RingKind.Net => new[] { TDI_UP, TDI_DOWN, TDI_TOTAL_SPEED },
        RingKind.Disk => new[] { TDI_HDD_USAGE, TDI_HDD_TEMP },
        RingKind.Today => new[] { TDI_TODAY_TRAFFIC },
        _ => Array.Empty<int>(),
    };

    /// <summary>The built-in items in [task_bar] item_order (CTaskbarItemOrderHelper: unknown / repeated indices dropped, missing ones appended).</summary>
    public static List<int> ItemOrder(string text)
    {
        var order = new List<int>();
        foreach (var part in text.Split(',', StringSplitOptions.RemoveEmptyEntries))
            if (int.TryParse(part.Trim(), out int i) && i >= 0 && i < BuiltinItemCount && !order.Contains(i))
                order.Add(i);
        for (int i = 0; i < BuiltinItemCount; i++)
            if (!order.Contains(i))
                order.Add(i);
        return order;
    }

    /// <summary>CRingEngine::DeriveSettings: the list when [rings] has none.</summary>
    public static List<RingGroup> Derive(int displayItems, string itemOrder)
    {
        var displayed = new List<RingKind>();
        var hidden = new List<RingKind>();
        foreach (int item in ItemOrder(itemOrder))
        {
            if (KindOfItem(item) is not RingKind kind)
                continue;
            var list = (displayItems & (1 << item)) != 0 ? displayed : hidden;
            if (!displayed.Contains(kind) && !list.Contains(kind))
                list.Add(kind);
        }
        foreach (var kind in hidden)
            if (!displayed.Contains(kind))
                displayed.Add(kind);
        foreach (var kind in new[] { RingKind.Cpu, RingKind.Gpu, RingKind.Ram, RingKind.Board, RingKind.Net, RingKind.Disk, RingKind.Today })
            if (!displayed.Contains(kind))
                displayed.Add(kind);
        var groups = displayed.Select(k => new RingGroup { Kind = k }).ToList();
        groups.Add(new RingGroup { Kind = RingKind.Fan, Enabled = false });
        return groups;
    }

    /// <summary>CRingEngine::DefaultColor (0x00RRGGBB)</summary>
    public static uint DefaultColor(RingKind kind, bool light) => kind switch
    {
        RingKind.Cpu => light ? 0xC0101Au : 0xED1C24u,
        RingKind.Gpu => light ? 0x4A7800u : 0x76B900u,
        RingKind.Ram => light ? 0x1D4ED8u : 0x3B82F6u,
        RingKind.Disk => light ? 0x0F766Eu : 0x2DD4BFu,
        RingKind.Today or RingKind.Net => light ? 0xC43C00u : 0xFF4200u,
        RingKind.Board => light ? 0x6D28D9u : 0xA78BFAu,
        RingKind.Fan => light ? 0x0E7490u : 0x22D3EEu,
        _ => light ? 0x005FB8u : 0x60CDFFu,
    };
}


/// <summary>CRingEngine value formatting.</summary>
internal static class RingsFormat
{
    // The order the type filter and the Add menu list the types in (SmallData goes with Data)
    public static readonly RingSensorKind[] TypeOrder =
    {
        RingSensorKind.Temperature, RingSensorKind.Load, RingSensorKind.Clock, RingSensorKind.Power, RingSensorKind.Voltage,
        RingSensorKind.Current, RingSensorKind.Fan, RingSensorKind.Control, RingSensorKind.Data, RingSensorKind.Throughput,
        RingSensorKind.Level, RingSensorKind.Frequency, RingSensorKind.Flow, RingSensorKind.Energy, RingSensorKind.Factor,
        RingSensorKind.Humidity, RingSensorKind.Noise, RingSensorKind.TimeSpan, RingSensorKind.Timing, RingSensorKind.Conductivity,
        RingSensorKind.Other,
    };

    public static bool TypeMatches(RingSensorKind type, int filter)
    {
        if (filter < 0)
            return true;
        if ((RingSensorKind)filter == RingSensorKind.Data)
            return type == RingSensorKind.Data || type == RingSensorKind.SmallData;
        return (int)type == filter;
    }

    public static string KindDisplayName(RingSensorKind type) => type switch
    {
        RingSensorKind.Temperature => Loc.T("IDS_SENSOR_TYPE_TEMPERATURE", "Temperature"),
        RingSensorKind.Load => Loc.T("IDS_SENSOR_TYPE_LOAD", "Load"),
        RingSensorKind.Clock => Loc.T("IDS_SENSOR_TYPE_CLOCK", "Clock"),
        RingSensorKind.Power => Loc.T("IDS_SENSOR_TYPE_POWER", "Power"),
        RingSensorKind.Voltage => Loc.T("IDS_SENSOR_TYPE_VOLTAGE", "Voltage"),
        RingSensorKind.Current => Loc.T("IDS_SENSOR_TYPE_CURRENT", "Current"),
        RingSensorKind.Fan => Loc.T("IDS_SENSOR_TYPE_FAN", "Fan speed"),
        RingSensorKind.Control => Loc.T("IDS_SENSOR_TYPE_CONTROL", "Fan duty"),
        RingSensorKind.Data or RingSensorKind.SmallData => Loc.T("IDS_SENSOR_TYPE_DATA", "Data"),
        RingSensorKind.Throughput => Loc.T("IDS_SENSOR_TYPE_THROUGHPUT", "Throughput"),
        RingSensorKind.Level => Loc.T("IDS_SENSOR_TYPE_LEVEL", "Level"),
        RingSensorKind.Frequency => Loc.T("IDS_SENSOR_TYPE_FREQUENCY", "Frequency"),
        _ => Loc.T("IDS_SENSOR_TYPE_OTHER", "Other"),
    };

    /// <summary>CRingEngine::SensorLabel: the default label of a SENSOR ring</summary>
    public static string SensorLabel(RingSensorKind type) => type switch
    {
        RingSensorKind.Temperature => "TEMP",
        RingSensorKind.Power => "PWR",
        RingSensorKind.Clock or RingSensorKind.Frequency => "CLK",
        RingSensorKind.Voltage => "VOLT",
        RingSensorKind.Current => "AMP",
        RingSensorKind.Load => "LOAD",
        RingSensorKind.Fan => "FAN",
        RingSensorKind.Control => "DUTY",
        RingSensorKind.Data or RingSensorKind.SmallData => "DATA",
        RingSensorKind.Throughput => "I/O",
        RingSensorKind.Flow => "FLOW",
        RingSensorKind.Level => "LVL",
        _ => "SENS",
    };

    /// <summary>The unit a custom ring range is typed in (LHM units; temperatures stay in °C)</summary>
    public static string RangeUnit(RingSensorKind type) => type switch
    {
        RingSensorKind.Temperature => "°C",
        RingSensorKind.Load or RingSensorKind.Control or RingSensorKind.Level or RingSensorKind.Humidity => "%",
        RingSensorKind.Clock => "MHz",
        RingSensorKind.Frequency => "Hz",
        RingSensorKind.Power => "W",
        RingSensorKind.Voltage => "V",
        RingSensorKind.Current => "A",
        RingSensorKind.Fan => "RPM",
        RingSensorKind.Data => "GB",
        RingSensorKind.SmallData => "MB",
        RingSensorKind.Throughput => "B/s",
        RingSensorKind.Flow => "L/h",
        _ => "",
    };

    /// <summary>CRingEngine::FormatValueText: number + unit, temperatures in the user's unit</summary>
    public static string ValueText(RingSensorKind type, double value, int decimals, bool fahrenheit)
    {
        int digits;
        string unit;
        switch (type)
        {
            case RingSensorKind.Temperature:
                if (fahrenheit)
                    value = value * 9 / 5 + 32;
                unit = "°"; digits = 0; break;
            case RingSensorKind.Load: case RingSensorKind.Control: case RingSensorKind.Level: case RingSensorKind.Humidity:
                unit = "%"; digits = 0; break;
            case RingSensorKind.Clock:
                if (decimals < 0 && value >= 1000)
                {
                    value /= 1000; unit = "GHz"; digits = 2;
                }
                else
                {
                    unit = "MHz"; digits = 0;
                }
                break;
            case RingSensorKind.Frequency: unit = "Hz"; digits = 0; break;
            case RingSensorKind.Power: unit = "W"; digits = value < 10 ? 1 : 0; break;
            case RingSensorKind.Voltage: unit = "V"; digits = 3; break;
            case RingSensorKind.Current: unit = "A"; digits = 2; break;
            case RingSensorKind.Fan: unit = "RPM"; digits = 0; break;
            case RingSensorKind.Flow: unit = "L/h"; digits = 0; break;
            case RingSensorKind.Data: unit = "GB"; digits = 1; break;
            case RingSensorKind.SmallData: unit = "MB"; digits = 0; break;
            case RingSensorKind.Throughput:
            {
                string[] units = { "B/s", "KB/s", "MB/s", "GB/s" };
                int u = 0;
                while (value >= 1000 && u < 3)
                {
                    value /= 1024;
                    u++;
                }
                unit = units[u];
                digits = u == 0 ? 0 : (value < 100 ? 2 : 1);
                break;
            }
            case RingSensorKind.TimeSpan: unit = "s"; digits = 0; break;
            case RingSensorKind.Timing: unit = "ns"; digits = 1; break;
            case RingSensorKind.Energy: unit = "mWh"; digits = 0; break;
            case RingSensorKind.Noise: unit = "dBA"; digits = 0; break;
            case RingSensorKind.Conductivity: unit = "µS/cm"; digits = 0; break;
            case RingSensorKind.Factor: unit = ""; digits = 2; break;
            default: unit = ""; digits = 1; break;
        }
        if (decimals >= 0)
            digits = Math.Min(decimals, 3);
        var number = value.ToString("F" + digits, CultureInfo.InvariantCulture);
        if (number == "-0")
            number = "0";
        if (unit.Length == 0)
            return number;
        if (type == RingSensorKind.Temperature)
            return number + (fahrenheit ? "°F" : "°C");
        if (unit == "%")
            return number + unit;
        return number + " " + unit;
    }

    /// <summary>"2.5" / "117": no trailing zeros</summary>
    public static string NumberText(double value, int maxDecimals)
    {
        var text = value.ToString("F" + maxDecimals, CultureInfo.InvariantCulture);
        if (text.Contains('.'))
            text = text.TrimEnd('0').TrimEnd('.');
        return text;
    }

    public static string BitsText(ulong bits) =>
        bits >= 1_000_000_000UL ? NumberText(bits / 1e9, 1) + " Gbit/s" : NumberText(bits / 1e6, 0) + " Mbit/s";
}
