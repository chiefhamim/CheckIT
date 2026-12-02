using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using Windows.UI;

namespace CheckIT.Settings.Pages;

/// <summary>
/// What the taskbar page needs to know about the C++ data: the display items (built-in + plugin) in the order of
/// CPluginManager::AllDisplayItemsWithPlugins, their names, label keys and default labels, the colour lists of
/// [task_bar] task_bar_text_color and the colour presets of [taskbar_default_style].
/// </summary>
internal static class TaskbarData
{
    public const int BuiltInCount = 14;     // DisplayItem TDI_UP .. TDI_GPU_VRAM (enum order = index in the item order)
    public const int PresetCount = 6;       // TASKBAR_DEFAULT_STYLE_NUM
    public const int VividDarkPreset = 4, VividLightPreset = 5, DefaultLightPreset = 3;
    public const int White = 0x00FFFFFF;
    public const int TransparentColor1 = 52 | (28 << 8) | (41 << 16);   // TASKBAR_TRANSPARENT_COLOR1
    public const int TransparentColor2 = 38 | (67 << 8) | (55 << 16);   // TASKBAR_TRANSPARENT_COLOR2

    private const int TDI_UP = 0, TDI_DOWN = 1, TDI_CPU = 2, TDI_MEMORY = 3, TDI_GPU_USAGE = 4, TDI_CPU_TEMP = 5, TDI_GPU_TEMP = 6,
        TDI_HDD_TEMP = 7, TDI_MAIN_BOARD_TEMP = 8, TDI_HDD_USAGE = 9, TDI_TOTAL_SPEED = 10, TDI_CPU_FREQ = 11, TDI_TODAY_TRAFFIC = 12, TDI_GPU_VRAM = 13;

    /// <summary>A display item: built-in (Index &lt; 14) or a plugin item.</summary>
    public sealed record Item(int Index, string Name, string LabelKey, string DefaultLabel, bool IsPlugin);

    private static readonly string[] IniKeys =
    {
        "up_string", "down_string", "cpu_string", "memory_string", "gpu_string", "cpu_temp_string", "gpu_temp_string",
        "hdd_temp_string", "main_board_temp_string", "hdd_string", "total_speed_string", "cpu_freq_string", "today_traffic_string",
        "gpu_vram_string",
    };

    /// <summary>All display items: the 14 built-in ones, then the plugin items from settings_context.ini [plugin_items].</summary>
    public static List<Item> AllItems()
    {
        var list = new List<Item>
        {
            new(TDI_UP, Loc.T("IDS_UPLOAD", "Upload"), IniKeys[0], "↑ ", false),
            new(TDI_DOWN, Loc.T("IDS_DOWNLOAD", "Download"), IniKeys[1], "↓ ", false),
            new(TDI_CPU, Loc.T("IDS_CPU_USAGE", "CPU usage"), IniKeys[2], "CPU ", false),
            new(TDI_MEMORY, Loc.T("IDS_MEMORY_USAGE", "Memory usage"), IniKeys[3], "RAM ", false),
            new(TDI_GPU_USAGE, Loc.T("IDS_GPU_USAGE", "GPU usage"), IniKeys[4], Loc.T("IDS_GPU_DISP", "GPU") + " ", false),
            new(TDI_CPU_TEMP, Loc.T("IDS_CPU_TEMPERATURE", "CPU temperature"), IniKeys[5], "CPU ", false),
            new(TDI_GPU_TEMP, Loc.T("IDS_GPU_TEMPERATURE", "GPU temperature"), IniKeys[6], Loc.T("IDS_GPU_DISP", "GPU") + " ", false),
            new(TDI_HDD_TEMP, Loc.T("IDS_HDD_TEMPERATURE", "Disk temperature"), IniKeys[7], Loc.T("IDS_HDD_DISP", "Disk") + " ", false),
            new(TDI_MAIN_BOARD_TEMP, Loc.T("IDS_MAINBOARD_TEMPERATURE", "Motherboard temperature"), IniKeys[8], Loc.T("IDS_MAINBOARD_DISP", "MB") + " ", false),
            new(TDI_HDD_USAGE, Loc.T("IDS_HDD_USAGE", "Disk usage"), IniKeys[9], Loc.T("IDS_HDD_DISP", "Disk") + " ", false),
            new(TDI_TOTAL_SPEED, Loc.T("IDS_TOTAL_NET_SPEED", "Total speed (up + down)"), IniKeys[10], "↑↓ ", false),
            new(TDI_CPU_FREQ, Loc.T("IDS_CPU_FREQ", "CPU clock"), IniKeys[11], Loc.T("IDS_CPU_FREQ", "CPU clock") + " ", false),
            new(TDI_TODAY_TRAFFIC, Loc.T("IDS_TRAFFIC_USED_TODAY", "Today's traffic"), IniKeys[12], Loc.T("IDS_TRAFFIC_USED_TODAY", "Today's traffic") + " ", false),
            new(TDI_GPU_VRAM, Loc.T("IDS_GPU_VRAM", "Video memory"), IniKeys[13], "VRAM ", false),
        };
        // [plugin_items] itemN = "item id|item name|label text", in the plugin item order of the running CheckIT
        foreach (var line in ReadContextList("plugin_items"))
        {
            var parts = line.Split('|');
            if (parts.Length < 1 || parts[0].Length == 0)
                continue;
            string name = parts.Length > 1 && parts[1].Length > 0 ? parts[1] : parts[0];
            string label = parts.Length > 2 ? parts[2] : "";
            list.Add(new(list.Count, name, parts[0], label + " ", true));
        }
        return list;
    }

    /// <summary>
    /// [task_bar] item_order as CheckIT reads it (CTrafficMonitorApp::LoadConfig): a list written before 1.0.1
    /// (item_order_version &lt; 2) has no video memory item, so its plugin indices move up by one and video memory goes
    /// after GPU usage. Whoever writes item_order back also writes item_order_version = 2.
    /// </summary>
    public static string ReadItemOrder(IniFile ini)
    {
        var order = GetString(ini, "task_bar", "item_order", "");
        if (ini.GetInt("task_bar", "item_order_version", 1) >= 2 || order.Length == 0)
            return order;
        var result = new List<string>();
        foreach (var part in order.Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            if (!int.TryParse(part.Trim(), out int index))
                continue;
            if (index >= TDI_GPU_VRAM)
                index++;
            result.Add(index.ToString());
            if (index == TDI_GPU_USAGE)
                result.Add(TDI_GPU_VRAM.ToString());
        }
        return string.Join(",", result);
    }

    /// <summary>Whether CheckIT shows the item (temperature items need their hardware monitoring, as IsItemDisplayed).</summary>
    public static bool IsItemDisplayed(Item item, int hardwareMonitorItem)
    {
        if (item.IsPlugin)
            return true;
        return item.Index switch
        {
            TDI_CPU_TEMP => (hardwareMonitorItem & 1) != 0,
            TDI_GPU_TEMP => (hardwareMonitorItem & 2) != 0,
            TDI_HDD_TEMP => (hardwareMonitorItem & 4) != 0,
            TDI_MAIN_BOARD_TEMP => (hardwareMonitorItem & 8) != 0,
            _ => true,
        };
    }

    public static List<string> ReadContextList(string section)
    {
        var list = new List<string>();
        var path = Path.Combine(CheckitHost.ConfigDir, "settings_context.ini");
        if (!File.Exists(path))
            return list;
        var ini = new IniFile(path);
        int count = ini.GetInt(section, "count", 0);
        for (int i = 0; i < count; i++)
        {
            var v = ini.Get(section, $"item{i}", "");
            if (v.Length > 0)
                list.Add(v);
        }
        return list;
    }

    // ---- Strings as CIniHelper writes them: quoted when they start or end with a space ----
    public static string GetString(IniFile ini, string section, string key, string fallback)
    {
        if (!ini.Has(section, key))
            return fallback;
        var s = ini.Get(section, key, "");
        if (s.Length > 0 && (s[0] == '"' || s[0] == '$'))
            s = s[1..];
        if (s.Length > 0 && (s[^1] == '"' || s[^1] == '$'))
            s = s[..^1];
        return s;
    }

    public static void SetString(IniFile ini, string section, string key, string value)
    {
        if (value.Length > 0 && (value[0] == ' ' || value[^1] == ' '))
            value = "\"" + value + "\"";
        ini.Set(section, key, value);
    }

    private static bool Has(this IniFile ini, string section, string key) =>
        ini.Get(section, key, "\u0001") != "\u0001";

    public static bool HasKey(IniFile ini, string section, string key) => ini.Has(section, key);

    // ---- Colours: decimal COLORREF (0x00BBGGRR) ----
    public static Color ToColor(int colorref) =>
        Color.FromArgb(255, (byte)(colorref & 0xFF), (byte)((colorref >> 8) & 0xFF), (byte)((colorref >> 16) & 0xFF));

    public static int ToColorRef(Color c) => c.R | (c.G << 8) | (c.B << 16);

    public static int Rgb(int r, int g, int b) => r | (g << 8) | (b << 16);

    /// <summary>CCommon::TransparentColorConvert: a grey colour key gets its blue channel moved by one.</summary>
    public static int TransparentColorConvert(int color)
    {
        if (color == 0)
            return 0;
        int r = color & 0xFF, g = (color >> 8) & 0xFF, b = (color >> 16) & 0xFF;
        if (r == b)
        {
            b = b >= 255 ? b - 1 : b + 1;
            return Rgb(r, g, b);
        }
        return color;
    }

    /// <summary>"label,value," per item (CSettingsHelper::LoadTaskbarWndColors); missing entries get the default colour.</summary>
    public static List<(int Label, int Value)> ParseColors(string str, int count, int defaultColor)
    {
        var numbers = str.Split(',', StringSplitOptions.RemoveEmptyEntries).Select(s => int.TryParse(s.Trim(), out var v) ? v : 0).ToList();
        var list = new List<(int, int)>();
        int pairs = Math.Max(count, (numbers.Count + 1) / 2);   // keep colours of items this app does not know
        for (int i = 0; i < pairs; i++)
        {
            int label = 2 * i < numbers.Count ? numbers[2 * i] : defaultColor;
            int value = 2 * i + 1 < numbers.Count ? numbers[2 * i + 1] : defaultColor;
            list.Add((label, value));
        }
        return list;
    }

    public static string FormatColors(IEnumerable<(int Label, int Value)> colors) =>
        string.Concat(colors.Select(c => $"{c.Label},{c.Value},"));

    // ---- "Vivid" colour style (CTaskbarDefaultStyle::GetVividMetricColor) ----
    public static int VividMetricColor(Item item, bool light)
    {
        int upload = light ? Rgb(0xA1, 0x62, 0x07) : Rgb(0xFF, 0xC0, 0x00);
        int download = light ? Rgb(0xC4, 0x3C, 0x00) : Rgb(0xFF, 0x42, 0x00);
        int cpu = light ? Rgb(0xC0, 0x10, 0x1A) : Rgb(0xED, 0x1C, 0x24);
        int memory = light ? Rgb(0x1D, 0x4E, 0xD8) : Rgb(0x3B, 0x82, 0xF6);
        int temperature = light ? Rgb(0xC2, 0x41, 0x0C) : Rgb(0xFB, 0x92, 0x3C);
        int gpu = light ? Rgb(0x4A, 0x78, 0x00) : Rgb(0x76, 0xB9, 0x00);
        int disk = light ? Rgb(0x0F, 0x76, 0x6E) : Rgb(0x2D, 0xD4, 0xBF);
        if (item.IsPlugin)
            return cpu;
        return item.Index switch
        {
            TDI_UP => upload,
            TDI_DOWN or TDI_TOTAL_SPEED or TDI_TODAY_TRAFFIC => download,
            TDI_CPU or TDI_CPU_FREQ => cpu,
            TDI_MEMORY => memory,
            TDI_GPU_USAGE => gpu,
            TDI_HDD_USAGE => disk,
            TDI_CPU_TEMP or TDI_GPU_TEMP or TDI_HDD_TEMP or TDI_MAIN_BOARD_TEMP => temperature,
            _ => cpu,
        };
    }

    public static int VividValueColor(bool light) => light ? Rgb(0x16, 0x16, 0x1D) : White;

    public static int VividBackColor(bool light) => light ? Rgb(243, 243, 244) : 0;

    public static string VividColorString(List<Item> items, bool light) =>
        FormatColors(items.Select(i => (VividMetricColor(i, light), VividValueColor(light))));

    /// <summary>One colour preset ([taskbar_default_style] default&lt;N&gt;_*).</summary>
    public sealed class Preset
    {
        public List<(int Label, int Value)> TextColors = new();
        public int BackColor, TransparentColor, StatusBarColor;
        public bool SpecifyEachItemColor;

        /// <summary>CTaskbarDefaultStyle::IsTaskBarStyleDataValid: not every text colour equals the background.</summary>
        public bool IsValid => TextColors.Any(c => c.Label != BackColor || c.Value != BackColor);
    }

    private static bool IsLightPreset(int i) => i == 2 || i == 3 || i == 5;     // TASKBAR_DEFAULT_LIGHT_STYLE

    /// <summary>CTaskbarDefaultStyle::LoadConfig, with its defaults for presets that were never saved.</summary>
    public static Preset LoadPreset(IniFile ini, int i, List<Item> items)
    {
        const string S = "taskbar_default_style";
        string key = $"default{i + 1}_";
        bool light = IsLightPreset(i);
        int defaultBack = light ? Rgb(210, 210, 211) : 0;
        int defaultTransparent = defaultBack;
        int defaultStatus = light ? Rgb(165, 165, 165) : 0x005A5A5A;
        bool defaultSpecify = false;
        string defaultText;
        if (i == 1)
        {
            defaultText = "4574711,16777215,5107653,16777215,16632499,16777215,16494036,16777215,14601983,16777215,16760992,10221779,13425662,16777215,4574711,16777215,";
            defaultSpecify = true;
        }
        else if (i == 2)
        {
            defaultText = "31957,0,2533120,0,13857281,0,14354551,0,1145775,0,4328380,0,167504,0,31957,0,";
            defaultSpecify = true;
        }
        else if (i == VividDarkPreset || i == VividLightPreset)
        {
            bool vividLight = i == VividLightPreset;
            defaultText = VividColorString(items, vividLight);
            defaultBack = defaultTransparent = VividBackColor(vividLight);
            defaultStatus = VividMetricColor(items[TDI_DOWN], vividLight);
            defaultSpecify = true;
        }
        else
            defaultText = (light ? 0 : White).ToString();

        var str = GetString(ini, S, key + "text_color", defaultText);
        int defaultColor = int.TryParse(defaultText.Split(',')[0], out var d) ? d : 0;
        return new Preset
        {
            TextColors = ParseColors(str, items.Count, defaultColor),
            BackColor = ini.GetInt(S, key + "back_color", defaultBack),
            TransparentColor = ini.GetInt(S, key + "transparent_color", defaultTransparent),
            StatusBarColor = ini.GetInt(S, key + "status_bar_color", defaultStatus),
            SpecifyEachItemColor = ini.GetBool(S, key + "specify_each_item_color", defaultSpecify),
        };
    }

    public static void SavePreset(IniFile ini, int i, Preset p)
    {
        if (!p.IsValid)
            return;
        const string S = "taskbar_default_style";
        string key = $"default{i + 1}_";
        ini.Set(S, key + "text_color", FormatColors(p.TextColors));
        ini.Set(S, key + "back_color", p.BackColor);
        ini.Set(S, key + "transparent_color", p.TransparentColor);
        ini.Set(S, key + "status_bar_color", p.StatusBarColor);
        ini.Set(S, key + "specify_each_item_color", p.SpecifyEachItemColor);
    }

    public static string PresetName(int i)
    {
        var name = $"{Loc.T("IDS_PRESET", "Preset")} {i + 1}";
        if (i == VividDarkPreset)
            name += ": " + Loc.T("TXT_PRESET_VIVID_DARK", "Vivid (dark)");
        else if (i == VividLightPreset)
            name += ": " + Loc.T("TXT_PRESET_VIVID_LIGHT", "Vivid (light)");
        return name;
    }

    // ---- Windows state the C++ dialog checks ----
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string? cls, string? title);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string? cls, string? title);
    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);
    [DllImport("user32.dll")]
    private static extern bool EnumWindows(EnumWindowsProc proc, IntPtr lParam);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetClassNameW(IntPtr hwnd, char[] name, int count);
    private delegate bool EnumWindowsProc(IntPtr hwnd, IntPtr lParam);
    [StructLayout(LayoutKind.Sequential)]
    private struct RECT { public int Left, Top, Right, Bottom; }

    public static bool IsWindows11OrLater => Environment.OSVersion.Version.Build >= 22000;

    /// <summary>CTrafficMonitorApp::m_is_windows11_taskbar: the XAML taskbar of Windows 11 (not a restored Windows 10 one).</summary>
    public static bool IsWindows11Taskbar()
    {
        if (!IsWindows11OrLater)
            return false;
        IntPtr taskbar = FindWindowW("Shell_TrayWnd", null);
        return taskbar != IntPtr.Zero && FindWindowExW(taskbar, IntPtr.Zero, "Windows.UI.Composition.DesktopWindowContentBridge", null) != IntPtr.Zero;
    }

    /// <summary>CWindowsSettingHelper::IsTaskbarCenterAlign (Windows 11 "Taskbar alignment").</summary>
    public static bool IsTaskbarCenterAlign()
    {
        using var key = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced");
        return key?.GetValue("TaskbarAl") is not int v || v != 0;
    }

    /// <summary>CWindowsSettingHelper::IsWindows10LightTheme: the Windows (taskbar) mode is light.</summary>
    public static bool IsSystemLightTheme()
    {
        using var key = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
        return key?.GetValue("SystemUsesLightTheme") is int v && v != 0;
    }

    /// <summary>The taskbar is at the top or bottom of the screen (the vertical margin applies only then).</summary>
    public static bool IsTaskbarHorizontal()
    {
        IntPtr taskbar = FindWindowW("Shell_TrayWnd", null);
        if (taskbar == IntPtr.Zero || !GetWindowRect(taskbar, out var r))
            return true;
        return r.Right - r.Left >= r.Bottom - r.Top;
    }

    /// <summary>Number of secondary taskbars (CTaskbarHelper::GetAllSecondaryDisplayTaskbar).</summary>
    public static int SecondaryTaskbarCount()
    {
        int count = 0;
        var buffer = new char[64];
        EnumWindows((hwnd, _) =>
        {
            int n = GetClassNameW(hwnd, buffer, buffer.Length);
            if (n > 0 && new string(buffer, 0, n) == "Shell_SecondaryTrayWnd")
                count++;
            return true;
        }, IntPtr.Zero);
        return count;
    }

    /// <summary>TaskBarSettingData::GetUsageGraphColor when it follows the accent colour: the accent hue at lightness 0.7 / 0.4.</summary>
    public static Color AccentGraphColor(bool lightTaskbar)
    {
        var accent = new Windows.UI.ViewManagement.UISettings().GetColorValue(Windows.UI.ViewManagement.UIColorType.Accent);
        double r = accent.R / 255.0, g = accent.G / 255.0, b = accent.B / 255.0;
        double max = Math.Max(r, Math.Max(g, b)), min = Math.Min(r, Math.Min(g, b));
        double h = 0, s = 0, l = (max + min) / 2;
        if (max != min)
        {
            double dd = max - min;
            s = l > 0.5 ? dd / (2 - max - min) : dd / (max + min);
            if (max == r) h = (g - b) / dd + (g < b ? 6 : 0);
            else if (max == g) h = (b - r) / dd + 2;
            else h = (r - g) / dd + 4;
            h /= 6;
        }
        l = lightTaskbar ? 0.7 : 0.4;
        double q = l < 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
        static double Hue(double p, double q, double t)
        {
            if (t < 0) t += 1;
            if (t > 1) t -= 1;
            if (t < 1.0 / 6) return p + (q - p) * 6 * t;
            if (t < 0.5) return q;
            if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
            return p;
        }
        return Color.FromArgb(255, (byte)Math.Round(Hue(p, q, h + 1.0 / 3) * 255), (byte)Math.Round(Hue(p, q, h) * 255), (byte)Math.Round(Hue(p, q, h - 1.0 / 3) * 255));
    }

    // ---- Installed font families (registry font list, as PORTING.md describes) ----
    private static readonly string[] WeightWords =
    {
        "Bold", "Italic", "Oblique", "Light", "Semilight", "SemiLight", "Semibold", "SemiBold", "Demibold", "DemiBold", "Black",
        "Heavy", "Thin", "ExtraLight", "UltraLight", "ExtraBold", "UltraBold", "Medium", "Regular", "Book", "Normal",
    };

    public static List<string> FontFamilies()
    {
        var set = new SortedSet<string>(StringComparer.CurrentCultureIgnoreCase);
        void Read(RegistryKey root)
        {
            using var key = root.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts");
            if (key == null)
                return;
            foreach (var raw in key.GetValueNames())
            {
                var name = raw;
                int paren = name.LastIndexOf(" (", StringComparison.Ordinal);
                if (paren > 0)
                    name = name[..paren];
                foreach (var part in name.Split(" & ", StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
                {
                    var family = part;
                    bool stripped = true;
                    while (stripped)
                    {
                        stripped = false;
                        foreach (var w in WeightWords)
                            if (family.EndsWith(" " + w, StringComparison.Ordinal))
                            {
                                family = family[..^(w.Length + 1)];
                                stripped = true;
                            }
                    }
                    if (family.Length > 0 && !family.StartsWith('@'))
                        set.Add(family);
                }
            }
        }
        try { Read(Registry.LocalMachine); } catch { }
        try { Read(Registry.CurrentUser); } catch { }
        // The variable Segoe UI font is registered once but exposes these named families (GDI sees them)
        if (set.Contains("Segoe UI Variable"))
        {
            set.Add("Segoe UI Variable Text");
            set.Add("Segoe UI Variable Display");
            set.Add("Segoe UI Variable Small");
        }
        return set.ToList();
    }
}
