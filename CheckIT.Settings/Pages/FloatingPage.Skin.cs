using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Xml.Linq;

namespace CheckIT.Settings.Pages;

// The floating window keeps its font, text colours and labels per skin, in config.ini [skin_<skin name>]
// (CSkinManager::Init / Save, CSettingsHelper::LoadMainWndColors / LoadFontData / LoadDisplayStr). Without that section
// the values come from the skin itself (CSkinManager::SkinSettingDataFronSkin), which this file reads from
// skins\<name>\skin.xml or the old skins\<name>\skin.ini, as CSkinFile::Load does.

/// <summary>One item shown by a skin (CommonDisplayItem): a built-in reading or a plugin item.</summary>
internal sealed class FloatingItem
{
    public int Builtin = -1;            // DisplayItem enum value; -1 for a plugin item
    public string PluginId = "";
    public string PluginName = "";
    public string PluginLabel = "";
    public int PluginIndex;             // order of the plugin items in CheckIT (CommonDisplayItem::operator<)

    public string Key => Builtin >= 0 ? FloatingSkin.IniKeys[Builtin] : PluginId;
    public int Order => Builtin >= 0 ? Builtin : 1000 + PluginIndex;

    /// <summary>CommonDisplayItem::GetItemName</summary>
    public string Name => Builtin switch
    {
        0 => Loc.T("IDS_UPLOAD", "Upload"),
        1 => Loc.T("IDS_DOWNLOAD", "Download"),
        2 => Loc.T("IDS_CPU_USAGE", "CPU usage"),
        3 => Loc.T("IDS_MEMORY_USAGE", "Memory usage"),
        4 => Loc.T("IDS_GPU_USAGE", "GPU usage"),
        5 => Loc.T("IDS_CPU_TEMPERATURE", "CPU temperature"),
        6 => Loc.T("IDS_GPU_TEMPERATURE", "GPU temperature"),
        7 => Loc.T("IDS_HDD_TEMPERATURE", "Disk temperature"),
        8 => Loc.T("IDS_MAINBOARD_TEMPERATURE", "Motherboard temperature"),
        9 => Loc.T("IDS_HDD_USAGE", "Disk usage"),
        10 => Loc.T("IDS_TOTAL_NET_SPEED", "Total speed (up + down)"),
        11 => Loc.T("IDS_CPU_FREQ", "CPU clock"),
        12 => Loc.T("IDS_TRAFFIC_USED_TODAY", "Today's traffic"),
        _ => PluginName,
    };

    /// <summary>CommonDisplayItem::DefaultString(is_main_window = true)</summary>
    public string DefaultLabel => Builtin switch
    {
        0 => MainLabel(Loc.T("IDS_UPLOAD_DISP", "▲")),
        1 => MainLabel(Loc.T("IDS_DOWNLOAD_DISP", "▼")),
        2 or 5 => "CPU: ",
        3 => MainLabel(Loc.T("IDS_MEMORY_DISP", "RAM")),
        4 or 6 => Loc.T("IDS_GPU_DISP", "GPU") + ": ",
        7 or 9 => Loc.T("IDS_HDD_DISP", "Disk") + ": ",
        8 => Loc.T("IDS_MAINBOARD_DISP", "MB") + ": ",
        10 => "↑↓: ",
        11 => Loc.T("IDS_CPU_FREQ", "CPU clock") + ": ",
        12 => Loc.T("IDS_TRAFFIC_USED_TODAY", "Today's traffic") + ": ",
        _ => PluginLabel + " ",
    };

    /// <summary>"label: ", or "▲ " for a one-symbol label (DisplayItem.cpp main_window_label)</summary>
    private static string MainLabel(string label) =>
        label.Length == 1 && !char.IsLetterOrDigit(label[0]) ? label + " " : label + ": ";
}

/// <summary>FontInfo; font_style is a bit field: 1 bold, 2 italic, 4 underline, 8 strike-out.</summary>
internal sealed class FloatingFont
{
    public string Name = "";
    public int Size = 10;
    public bool Bold, Italic, Underline, StrikeOut;

    public int Style => (Bold ? 1 : 0) | (Italic ? 2 : 0) | (Underline ? 4 : 0) | (StrikeOut ? 8 : 0);

    public void SetStyle(int style)
    {
        Bold = (style & 1) != 0;
        Italic = (style & 2) != 0;
        Underline = (style & 4) != 0;
        StrikeOut = (style & 8) != 0;
    }

    public FloatingFont Clone() => (FloatingFont)MemberwiseClone();

    public bool SameAs(FloatingFont o) => Name == o.Name && Size == o.Size && Style == o.Style;
}

/// <summary>SkinSettingData: what the floating window stores per skin.</summary>
internal sealed class FloatingLook
{
    public FloatingFont Font = new();
    public Dictionary<string, string> Labels = new(StringComparer.Ordinal);     // DispStrings, by ini key
    public List<int> Colors = new();        // one COLORREF per skin item (FloatingSkin.Items order)
    public List<int> ExtraColors = new();   // stored colours of plugin items this app does not know; written back unchanged
    public bool EachItemColor;

    public FloatingLook Clone() => new()
    {
        Font = Font.Clone(),
        Labels = new Dictionary<string, string>(Labels, StringComparer.Ordinal),
        Colors = new List<int>(Colors),
        ExtraColors = new List<int>(ExtraColors),
        EachItemColor = EachItemColor,
    };

    public bool SameAs(FloatingLook o) =>
        Font.SameAs(o.Font) && EachItemColor == o.EachItemColor && Colors.SequenceEqual(o.Colors)
        && Labels.Count == o.Labels.Count && Labels.All(kv => o.Labels.TryGetValue(kv.Key, out var v) && v == kv.Value);
}

internal sealed class FloatingSkin
{
    // DisplayItem enum order: TDI_UP .. TDI_TODAY_TRAFFIC
    public static readonly string[] IniKeys =
    {
        "up_string", "down_string", "cpu_string", "memory_string", "gpu_string", "cpu_temp_string", "gpu_temp_string",
        "hdd_temp_string", "main_board_temp_string", "hdd_string", "total_speed_string", "cpu_freq_string", "today_traffic_string",
    };
    private static readonly string[] XmlNames =
    {
        "up", "down", "cpu", "memory", "gpu", "cpu_temperature", "gpu_temperature",
        "hdd_temperature", "main_board_temperature", "hdd", "total_speed", "cpu_freq", "today_traffic",
    };
    private const int DefaultStoredColor = 16384;     // CSkinManager::Init: LoadMainWndColors(..., 16384)

    public string Name = "";
    public bool Found;                  // the skin folder has a skin.xml / skin.ini
    public bool NoLabel;                // <layout no_label="1"> / [layout] no_text: labels and swapping are not offered
    public List<FloatingItem> Items = new();

    // The skin's own values (CSkinFile::SkinInfo)
    private readonly List<int> _skinColors = new();
    private bool _skinEachItemColor;
    private readonly FloatingFont _skinFont = new() { Size = 0 };
    private readonly Dictionary<string, string> _skinTexts = new(StringComparer.Ordinal);

    public string Section => "skin_" + Name;

    /// <summary>The skin CheckIT shows: settings_context.ini [skin] current, else config.ini [config] skin_selected.</summary>
    public static string CurrentSkinName(IniFile ini, IniFile? context)
    {
        string name = context?.Get("skin", "current", "") ?? "";
        if (name.Length == 0)
        {
            name = ini.Get("config", "skin_selected", "\u0001");
            if (name == "\u0001")
            {
                // No skin chosen yet: CheckIT starts with the one for the Windows colour mode (TrafficMonitor.cpp LoadConfig)
                bool light = false;
                try
                {
                    using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
                    light = key?.GetValue("SystemUsesLightTheme") is int v && v != 0;
                }
                catch { }
                name = light ? ini.Get("skins", "skin_name_light_mode", "Daylight") : ini.Get("skins", "skin_name_dark_mode", "Aurora");
            }
        }
        if (name.StartsWith(@".\skins\", StringComparison.Ordinal))
            name = name[7..];
        if (name.Length > 0 && (name[0] == '\\' || name[0] == '/'))
            name = name[1..];
        return name;
    }

    public static FloatingSkin Load(string skinsDir, string name, IReadOnlyList<FloatingItem> pluginItems)
    {
        var skin = new FloatingSkin { Name = name };
        var builtins = new SortedSet<int>();
        var plugins = new List<FloatingItem>();
        try
        {
            // CSkinManager: an unknown skin falls back to the first skin folder
            if (name.Length == 0 || !Directory.Exists(Path.Combine(skinsDir, name)))
            {
                var first = Directory.Exists(skinsDir) ? Directory.GetDirectories(skinsDir).Select(Path.GetFileName).OrderBy(n => n, StringComparer.Ordinal).FirstOrDefault() : null;
                if (first != null)
                    skin.Name = first;
            }
            string xml = Path.Combine(skinsDir, skin.Name, "skin.xml");
            string ini = Path.Combine(skinsDir, skin.Name, "skin.ini");
            if (File.Exists(xml))
                skin.Found = skin.LoadXml(xml, builtins, plugins, pluginItems);
            else if (File.Exists(ini))
            {
                skin.LoadIni(ini);
                builtins.UnionWith(new[] { 0, 1, 2, 3 });
                skin.Found = true;
            }
        }
        catch
        {
            skin.Found = false;
        }
        if (!skin.Found)
        {
            skin._skinColors.Clear();
            skin._skinColors.Add(0xFFFFFF);
        }

        foreach (var b in builtins)
            skin.Items.Add(new FloatingItem { Builtin = b });
        skin.Items.AddRange(plugins.OrderBy(p => p.PluginIndex));
        if (skin.Items.Count == 0)
        {
            // LoadMainWndColors uses every item when the skin has none
            for (int b = 0; b < IniKeys.Length; b++)
                skin.Items.Add(new FloatingItem { Builtin = b });
            skin.Items.AddRange(pluginItems);
        }
        return skin;
    }

    private bool LoadXml(string path, SortedSet<int> builtins, List<FloatingItem> plugins, IReadOnlyList<FloatingItem> pluginItems)
    {
        XDocument doc;
        try
        {
            doc = XDocument.Load(path, LoadOptions.PreserveWhitespace);
        }
        catch
        {
            return false;
        }
        var root = doc.Root;
        if (root == null)
            return false;

        var pluginMap = new Dictionary<string, string>(StringComparer.Ordinal);   // xml node name -> plugin item id
        foreach (var pm in root.Elements("plugin_map").Elements())
            pluginMap[pm.Name.LocalName] = pm.Value.Trim();

        var displayText = new Dictionary<string, string>(StringComparer.Ordinal);
        var skinEl = root.Element("skin");
        if (skinEl != null)
        {
            foreach (var e in skinEl.Elements())
            {
                switch (e.Name.LocalName)
                {
                    case "text_color":
                        foreach (var part in e.Value.Split(',', StringSplitOptions.RemoveEmptyEntries))
                            _skinColors.Add(Atoi(part));
                        break;
                    case "specify_each_item_color":
                        _skinEachItemColor = StringToBool(e.Value);
                        break;
                    case "font":
                        _skinFont.Name = (string?)e.Attribute("name") ?? "";
                        _skinFont.Size = Atoi((string?)e.Attribute("size") ?? "");
                        _skinFont.SetStyle(Atoi((string?)e.Attribute("style") ?? ""));
                        break;
                    case "display_text":
                        foreach (var t in e.Elements())
                            displayText[t.Name.LocalName] = t.Value;
                        break;
                }
            }
        }

        var layout = root.Element("layout");
        if (layout != null)
        {
            NoLabel = StringToBool((string?)layout.Attribute("no_label") ?? "");
            foreach (var l in layout.Elements().Where(x => x.Name.LocalName is "layout_l" or "layout_s"))
            {
                foreach (var item in l.Elements())
                {
                    string n = item.Name.LocalName;
                    if (n == "gauge")
                    {
                        int g = Array.IndexOf(XmlNames, (string?)item.Attribute("item") ?? "");
                        if (g >= 0)
                            builtins.Add(g);
                        continue;
                    }
                    if (n == "sparkline")
                        continue;
                    int b = Array.IndexOf(XmlNames, n);
                    if (b >= 0)
                        builtins.Add(b);
                    if (pluginMap.TryGetValue(n, out var id) && id.Length > 0)
                    {
                        var p = pluginItems.FirstOrDefault(x => x.PluginId == id);
                        if (p != null && !plugins.Contains(p))
                            plugins.Add(p);
                    }
                }
            }
        }

        foreach (var (node, text) in displayText)
        {
            int b = Array.IndexOf(XmlNames, node);
            if (b >= 0)
                _skinTexts[IniKeys[b]] = text;
            if (pluginMap.TryGetValue(node, out var id) && id.Length > 0 && pluginItems.Any(p => p.PluginId == id))
                _skinTexts[id] = text;
        }
        return true;
    }

    private void LoadIni(string path)
    {
        var ini = new IniFile(path);
        // LoadMainWndColors("skin", "text_color", {up, down, cpu, memory}, 0)
        var raw = ParseColorList(ini.Get("skin", "text_color", "0"));
        for (int i = 0; i < 4; i++)
            _skinColors.Add(i < raw.Count ? raw[i] : raw.Count > 0 ? raw[0] : 0);
        _skinEachItemColor = IniBool(ini, "skin", "specify_each_item_color", false);
        _skinFont.Name = Unquote(ini.Get("skin", "font_name", "\u0001"));
        if (_skinFont.Name == "\u0001")
            _skinFont.Name = DefaultFontName;
        _skinFont.Size = ini.GetInt("skin", "font_size", 10);
        _skinFont.SetStyle(ini.GetInt("skin", "font_style", 0));
        for (int b = 0; b < 4; b++)
        {
            var v = ini.Get("skin", IniKeys[b], "\u0001");
            if (v != "\u0001")
                _skinTexts[IniKeys[b]] = Unquote(v);
        }
        NoLabel = IniBool(ini, "layout", "no_text", false);
    }

    /// <summary>CSkinManager::SkinSettingDataFronSkin: the skin's own font, colours and labels.</summary>
    public FloatingLook Defaults()
    {
        var look = new FloatingLook { EachItemColor = _skinEachItemColor };
        for (int i = 0; i < Items.Count; i++)
            look.Colors.Add(i < _skinColors.Count ? _skinColors[i] : _skinColors.Count > 0 ? _skinColors[0] : 0);
        if (_skinFont.Name.Length > 0)
            look.Font = _skinFont.Clone();
        else
            look.Font = new FloatingFont { Name = DefaultFontName, Size = 10 };
        if (_skinFont.Size >= 5 && _skinFont.Size <= 72)
            look.Font.Size = _skinFont.Size;
        else if (look.Font.Size < 5 || look.Font.Size > 72)
            look.Font.Size = 10;
        if (!NoLabel)
        {
            foreach (var item in Items)
                look.Labels[item.Key] = _skinTexts.Count > 0 ? _skinTexts.GetValueOrDefault(item.Key, "") : item.DefaultLabel;
        }
        return look;
    }

    /// <summary>CSkinManager::Init for this skin: the stored [skin_name] section, or null when there is none.</summary>
    public FloatingLook? Stored(IniFile ini, IReadOnlyList<FloatingItem> pluginItems)
    {
        if (!Found || !SectionExists(ini.Path, Section))
            return null;
        var look = new FloatingLook();
        var raw = ParseColorList(ini.Get(Section, "text_color", DefaultStoredColor.ToString()));
        for (int i = 0; i < Items.Count; i++)
            look.Colors.Add(i < raw.Count ? raw[i] : raw.Count > 0 ? raw[0] : DefaultStoredColor);
        look.ExtraColors.AddRange(raw.Skip(Items.Count));
        look.EachItemColor = IniBool(ini, Section, "specify_each_item_color", false);
        look.Font.Name = Unquote(ini.Get(Section, "font_name", "\u0001"));
        if (look.Font.Name == "\u0001")
            look.Font.Name = DefaultFontName;
        look.Font.Size = ini.GetInt(Section, "font_size", 10);
        look.Font.SetStyle(ini.GetInt(Section, "font_style", 0));
        // LoadDisplayStr / LoadPluginDisplayStr (main window): only the keys that exist
        foreach (var key in IniKeys.Concat(pluginItems.Select(p => p.PluginId)))
        {
            var v = ini.Get(Section, key, "\u0001");
            if (v != "\u0001")
                look.Labels[key] = Unquote(v);
        }
        return look;
    }

    /// <summary>CSkinManager::Save for this skin.</summary>
    public void Save(IniFile ini, FloatingLook look)
    {
        var sb = new StringBuilder();
        foreach (var c in look.Colors.Concat(look.ExtraColors))
            sb.Append(c).Append(',');
        ini.Set(Section, "text_color", sb.ToString());
        ini.Set(Section, "specify_each_item_color", look.EachItemColor);
        ini.Set(Section, "font_name", Quote(look.Font.Name));
        ini.Set(Section, "font_size", look.Font.Size);
        ini.Set(Section, "font_style", look.Font.Style);
        foreach (var item in Items)
            if (look.Labels.TryGetValue(item.Key, out var text))
                ini.Set(Section, item.Key, Quote(text));
    }

    // ---- helpers (CIniHelper conventions) ----

    public static string DefaultFontName
    {
        get
        {
            // StrTable: the language file's [general] DEFAULT_FONT
            try
            {
                if (Loc.LanguageFile.Length > 0)
                {
                    var v = new IniFile(Loc.LanguageFile).Get("general", "DEFAULT_FONT", "");
                    v = v.Trim('"');
                    if (v.Length > 0)
                        return v;
                }
            }
            catch { }
            return "Microsoft Sans Serif";
        }
    }

    private static bool SectionExists(string path, string section)
    {
        try
        {
            if (!File.Exists(path))
                return false;
            string header = "[" + section + "]";
            return File.ReadLines(path, Encoding.UTF8).Any(l => l.Trim() == header);
        }
        catch
        {
            return false;
        }
    }

    private static List<int> ParseColorList(string s) =>
        s.Split(',', StringSplitOptions.RemoveEmptyEntries).Select(Atoi).ToList();

    /// <summary>_wtoi / atoi: leading integer, 0 when there is none.</summary>
    private static int Atoi(string s)
    {
        s = s.Trim();
        int i = 0;
        bool neg = false;
        if (i < s.Length && (s[i] == '-' || s[i] == '+'))
            neg = s[i++] == '-';
        long v = 0;
        while (i < s.Length && char.IsAsciiDigit(s[i]) && v < int.MaxValue)
            v = v * 10 + (s[i++] - '0');
        v = neg ? -v : v;
        return (int)Math.Clamp(v, int.MinValue, int.MaxValue);
    }

    private static bool StringToBool(string s) => s.Length > 0 && s != "0";

    private static bool IniBool(IniFile ini, string section, string key, bool fallback)
    {
        var v = ini.Get(section, key, "");
        return v switch { "" => fallback, "true" => true, "false" => false, _ => Atoi(v) != 0 };
    }

    /// <summary>CIniHelper::GetString: one leading and one trailing '$' or '"' are removed.</summary>
    public static string Unquote(string s)
    {
        if (s.Length > 0 && (s[0] == '$' || s[0] == '"'))
            s = s[1..];
        if (s.Length > 0 && (s[^1] == '$' || s[^1] == '"'))
            s = s[..^1];
        return s;
    }

    /// <summary>CIniHelper::WriteString: text that starts or ends with a space is written in quotes.</summary>
    public static string Quote(string s) => s.Length > 0 && (s[0] == ' ' || s[^1] == ' ') ? "\"" + s + "\"" : s;
}
