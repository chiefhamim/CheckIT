using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.UI;

namespace CheckIT.Settings.Pages;

/// <summary>A row of the ring list.</summary>
public sealed class RingRow : INotifyPropertyChanged
{
    private string _name = "", _value = "", _second = "";
    private bool _checked;
    private Brush? _swatch;

    public event PropertyChangedEventHandler? PropertyChanged;
    public int Group { get; set; }
    // Setters always notify: a click on the check box changes the box, the model may keep the old state
    public string Name { get => _name; set { _name = value; Notify(nameof(Name)); } }
    public string Value { get => _value; set { _value = value; Notify(nameof(Value)); } }
    public string Second { get => _second; set { _second = value; Notify(nameof(Second)); } }
    public bool Checked { get => _checked; set { _checked = value; Notify(nameof(Checked)); } }
    public Brush? Swatch { get => _swatch; set { _swatch = value; Notify(nameof(Swatch)); } }
    private void Notify(string name) => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}

/// <summary>A row of the fan list of a FAN ring.</summary>
public sealed class FanRow : INotifyPropertyChanged
{
    private string _speed = "";
    private bool _checked;

    public event PropertyChangedEventHandler? PropertyChanged;
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Hardware { get; set; } = "";
    public string Speed { get => _speed; set { if (_speed != value) { _speed = value; Notify(nameof(Speed)); } } }
    public bool Checked { get => _checked; set { _checked = value; Notify(nameof(Checked)); } }
    private void Notify(string name) => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}

/// <summary>
/// "Readings": the ring model of the modern taskbar styles (MFC: RingsSettingsDlg). Changes are kept on this
/// page and written on Apply ([rings], [general] temperature_unit, [task_bar] net_ring_full_scale / tbar_display_item).
/// </summary>
public sealed partial class RingsPage : Page, ISettingsPage
{
    private enum Panel { None, Sensor, Fan, Net }

    // NET ring full speed presets (bytes/s); 0 = the link speed
    private static readonly ulong[] NetPresets = { 0UL, 12_500_000UL, 125_000_000UL, 312_500_000UL, 625_000_000UL, 1_250_000_000UL };
    private static readonly string[] NetPresetText = { "", "100 Mbit/s", "1 Gbit/s", "2.5 Gbit/s", "5 Gbit/s", "10 Gbit/s" };
    private const int NetPresetCustom = 6;
    private const ulong BytesPerMB = 1_048_576UL;     // "MB/s" as the taskbar shows speeds (1024 based)
    private const ulong BytesPerMbit = 125_000UL;
    private const int NetUnitMB = 0, NetUnitMbit = 1;

    // Settings
    private List<RingGroup> _groups = new();
    private bool _configured;               // [rings] has a list (else it is derived from the taskbar items)
    private bool _ringsChanged;
    private bool _fahrenheit;
    private ulong _netFullScale, _netFullScaleSaved;
    private int _displayItems, _displayItemsSaved;
    private string _itemOrder = "";
    private string _todayLabel = "";

    // Engine data (settings_context.ini)
    private RingContext _ctx = new();
    private DateTime _ctxTime;
    private bool _ctxRead;
    private readonly DispatcherTimer _liveTimer = new() { Interval = TimeSpan.FromSeconds(1) };

    // UI state
    private readonly ObservableCollection<RingRow> _rows = new();
    private readonly ObservableCollection<FanRow> _fanRows = new();
    private List<int> _rowGroup = new();
    private int _group = -1;
    private Panel _panel = Panel.None;
    private readonly List<string> _sourceIds = new();
    private List<string> _fanIds = new();
    private int _loading;
    private bool _colorAccepted;

    public event EventHandler? Changed;

    public RingsPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(RowFilter, RowSource, RowSource2, RowRange, RowDecimals, RowFans, RowFanMode, RowFanFull, RowNetFull, RowNetCustom, RowNetLink, NoteText, FansTable, FansEmptyText);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        RingsList.ItemsSource = _rows;
        FansList.ItemsSource = _fanRows;
        Localize();
        _liveTimer.Tick += (s, e) => OnLiveTimer();
        Loaded += (s, e) => _liveTimer.Start();
        Unloaded += (s, e) => _liveTimer.Stop();
    }

    private static string Field(string key, string fallback) => Loc.T(key, fallback).Trim().TrimEnd(':', '：').Trim();

    private static string Fmt(string key, string fallback, params string[] args)
    {
        var s = Loc.T(key, fallback);
        for (int i = 0; i < args.Length; i++)
            s = s.Replace($"<%{i + 1}%>", args[i]);
        return s;
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_RINGS_GROUP", "Rings on the taskbar"), "RowRings"),
        (Loc.T("TXT_RING_ADD", "Add ring...").TrimEnd('.', '…'), "RowRings"),
        (Loc.T("TXT_RING_DETAILS", "Selected ring"), "RowDetail"),
        (Field("TXT_RING_LABEL", "Label"), "RowLabel"),
        (Loc.T("TXT_RING_CUSTOM_COLOR", "Custom color"), "RowLabel"),
        (Field("TXT_RING_SOURCE2", "Second line"), "RowSource2"),
        (Field("TXT_RING_RANGE", "Ring range"), "RowRange"),
        (Field("TXT_RING_DECIMALS", "Decimals"), "RowDecimals"),
        (Loc.T("TXT_RING_REACTIVE", "Reactive colors"), "RowDecimals"),
        (Field("TXT_TEMP_UNIT", "Temperature unit"), "RowTempUnit"),
        (Loc.T("TXT_RINGS_EXPORT", "Export settings...").TrimEnd('.', '…'), "RowBackup"),
        (Loc.T("TXT_RINGS_IMPORT", "Import settings...").TrimEnd('.', '…'), "RowBackup"),
        (Loc.T("TXT_RINGS_RESET_ALL", "Reset all...").TrimEnd('.', '…'), "RowBackup"),
    };

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_RINGS", "Readings");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_RINGS_DESC", PageDesc.Text);
        HdrRings.Text = Loc.T("TXT_RINGS_GROUP", HdrRings.Text);
        RingsHint.Text = Loc.T("TXT_RINGS_HINT", RingsHint.Text);
        ColRing.Text = Loc.T("IDS_RINGS_COL_RING", "Ring");
        ColValue.Text = Loc.T("IDS_RINGS_COL_VALUE", "Value");
        ColSecond.Text = Loc.T("IDS_RINGS_COL_SECOND", "Second line");
        MoveUpButton.Content = Loc.T("TXT_RING_MOVE_UP", "Move up");
        MoveDownButton.Content = Loc.T("TXT_RING_MOVE_DOWN", "Move down");
        AddButton.Content = Loc.T("TXT_RING_ADD", "Add ring...");
        RemoveButton.Content = Loc.T("TXT_RING_REMOVE", "Remove");
        ResetButton.Content = Loc.T("TXT_RING_RESET", "Reset");
        HdrDetail.Text = Loc.T("TXT_RING_DETAILS", "Selected ring");

        LabelText.Text = Field("TXT_RING_LABEL", "Label");
        ColorText.Text = Field("TXT_RING_COLOR", "Color");
        CustomColorCheck.Content = Loc.T("TXT_RING_CUSTOM_COLOR", "Custom color");
        FilterText.Text = Field("TXT_RING_FILTER", "Show");
        SourceText.Text = Field("TXT_RING_SOURCE", "Value");
        Source2Text.Text = Field("TXT_RING_SOURCE2", "Second line");
        RangeText.Text = Field("TXT_RING_RANGE", "Ring range");
        RangeAutoRadio.Content = FanAutoRadio.Content = Loc.T("TXT_WUI_RING_AUTOMATIC", "Automatic");
        RangeCustomRadio.Content = FanCustomRadio.Content = Loc.T("TXT_RING_CUSTOM", "Custom");
        RangeToText.Text = Loc.T("TXT_RING_RANGE_TO", "to");
        DecimalsText.Text = Field("TXT_RING_DECIMALS", "Decimals");
        ReactiveCheck.Content = Loc.T("TXT_RING_REACTIVE", "Reactive colors");
        FansText.Text = Loc.T("IDS_RINGS_ACC_FANS", "Fans to show");
        ColFan.Text = Loc.T("IDS_RINGS_COL_FAN", "Fan");
        ColHardware.Text = Loc.T("IDS_RING_HARDWARE", "Hardware");
        ColSpeed.Text = Loc.T("IDS_RING_SPEED", "Speed");
        FanModeText.Text = Field("TXT_RING_FAN_MODE", "Ring shows");
        FanFullText.Text = Field("TXT_RING_FAN_FULL", "Full at");
        NetFullText.Text = Field("TXT_RING_NET_FULL", "Full speed");
        NetCustomText.Text = Field("TXT_RING_NET_CUSTOM", "Custom value");
        ColorOkButton.Content = Loc.T("TXT_OK", "OK");
        ColorCancelButton.Content = Loc.T("TXT_CANCEL", "Cancel");

        HdrGeneral.Text = Loc.T("TXT_RINGS_GENERAL", "General");
        RowTempUnit.Header = Field("TXT_TEMP_UNIT", "Temperature unit");
        ExportButton.Content = Loc.T("TXT_RINGS_EXPORT", "Export settings...");
        ImportButton.Content = Loc.T("TXT_RINGS_IMPORT", "Import settings...");
        ResetAllButton.Content = Loc.T("TXT_RINGS_RESET_ALL", "Reset all...");

        DecimalsCombo.Items.Add(Loc.T("IDS_RINGS_DEFAULT", "Default"));
        for (int i = 0; i <= 3; i++)
            DecimalsCombo.Items.Add(i.ToString());
        FanModeCombo.Items.Add(Loc.T("IDS_RINGS_FAN_MODE_SPEED", "Speed vs max"));
        FanModeCombo.Items.Add(Loc.T("IDS_RINGS_FAN_MODE_DUTY", "Duty %"));
        FanModeCombo.Items.Add(Loc.T("IDS_RINGS_FAN_MODE_NONE", "No ring"));
        NetPresetCombo.Items.Add(Loc.T("IDS_RINGS_NET_AUTO", "Auto (link speed)"));
        for (int i = 1; i < NetPresets.Length; i++)
            NetPresetCombo.Items.Add(NetPresetText[i]);
        NetPresetCombo.Items.Add(Loc.T("IDS_RINGS_CUSTOM", "Custom"));

        // Screen reader names of the controls without a label right before them
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(RingsList, Loc.T("IDS_RINGS_ACC_LIST", "Rings"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(FansList, Loc.T("IDS_RINGS_ACC_FANS", "Fans to show"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(RangeMinBox, Loc.T("IDS_RINGS_ACC_MIN", "Ring range from"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(RangeMaxBox, Loc.T("IDS_RINGS_ACC_MAX", "Ring range to"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(FanMaxBox, Loc.T("IDS_RINGS_ACC_FAN_MAX", "Full at, RPM"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(NetUnitCombo, Loc.T("IDS_RINGS_ACC_NET_UNIT", "Custom value unit"));
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(SwatchButton, ColorText.Text);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(LabelBox, LabelText.Text);
    }

    // ===================================================================================== Load / save

    public void Load(IniFile ini)
    {
        _loading++;
        _displayItems = _displayItemsSaved = ini.GetInt("task_bar", "tbar_display_item", RingsConfig.DefaultDisplayItems);
        _autoAddedItems.Clear();
        _itemOrder = ini.Get("task_bar", "item_order", "");
        _todayLabel = RingsConfig.GetString(ini, "task_bar", "today_traffic_string", Loc.T("IDS_TRAFFIC_USED_TODAY", "Today's traffic") + " ");
        _netFullScale = _netFullScaleSaved = ulong.TryParse(RingsConfig.GetString(ini, "task_bar", "net_ring_full_scale", "0"), out var net) ? net : 0;
        var unit = RingsConfig.GetString(ini, "general", "temperature_unit", "C");
        _fahrenheit = unit.StartsWith('F') || unit.StartsWith('f');

        var groups = RingsConfig.Load(ini);
        _configured = groups != null;
        _groups = groups ?? RingsConfig.Derive(_displayItems, _itemOrder);
        _ringsChanged = false;

        ReadContext();
        CelsiusRadio.IsChecked = !_fahrenheit;
        FahrenheitRadio.IsChecked = _fahrenheit;
        AddButton.IsEnabled = _ctx.CatalogState != RingSensorState.NotInBuild;     // FAN / SENSOR rings need the full build
        _group = -1;
        RefreshList(0);
        _loading--;
    }

    public void Save(IniFile ini)
    {
        if (_ringsChanged)
            RingsConfig.Save(ini, _configured ? _groups : null);
        _ringsChanged = false;
        ini.Set("general", "temperature_unit", _fahrenheit ? "F" : "C");
        // Values the taskbar page also shows: written only when this page changed them
        if (_netFullScale != _netFullScaleSaved)
            ini.Set("task_bar", "net_ring_full_scale", _netFullScale.ToString());
        if (_displayItems != _displayItemsSaved)
            ini.Set("task_bar", "tbar_display_item", _displayItems);
        _netFullScaleSaved = _netFullScale;
        _displayItemsSaved = _displayItems;
    }

    private void RaiseChanged()
    {
        if (_loading == 0)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void MarkRingsChanged()
    {
        _configured = true;         // the first change writes the list (CRingEngine::SetSettings)
        _ringsChanged = true;
        RaiseChanged();
    }

    private bool ReadContext()
    {
        DateTime time = File.Exists(RingContext.FilePath) ? File.GetLastWriteTimeUtc(RingContext.FilePath) : DateTime.MinValue;
        if (_ctxRead && time == _ctxTime)
            return false;
        _ctxRead = true;
        _ctxTime = time;
        _ctx = RingContext.Read();
        return true;
    }

    // ===================================================================================== Helpers

    private bool IsLight()
    {
        if (_ctx.TaskbarLight is bool light)
            return light;
        try
        {
            using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
            return key?.GetValue("SystemUsesLightTheme") is int v && v != 0;
        }
        catch
        {
            return false;
        }
    }

    private uint EffectiveColor(RingGroup g) => g.CustomColor ? g.Color : RingsConfig.DefaultColor(g.Kind, IsLight());

    private static Color ToColor(uint rgb) => Color.FromArgb(255, (byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb);

    private static bool UsesSensorPanel(RingKind kind) =>
        kind is RingKind.Cpu or RingKind.Gpu or RingKind.Ram or RingKind.Board or RingKind.Disk or RingKind.Sensor;

    // Taskbar items a ring tick turned on in this session (taken back when the same ring is unticked)
    private readonly Dictionary<RingKind, int> _autoAddedItems = new();

    private bool HasDisplayedItem(RingKind kind)
    {
        if (kind is RingKind.Fan or RingKind.Sensor)
            return true;
        return RingsConfig.ItemsOfKind(kind).Any(i => (_displayItems & (1 << i)) != 0);
    }

    private static bool InSourceMask(RingKind kind, RingSensorKind type)
    {
        RingSensorKind[] types = kind switch
        {
            RingKind.Cpu or RingKind.Gpu => new[] { RingSensorKind.Load, RingSensorKind.Temperature, RingSensorKind.Clock, RingSensorKind.Power,
                RingSensorKind.Voltage, RingSensorKind.Current, RingSensorKind.Fan, RingSensorKind.Control, RingSensorKind.Frequency,
                RingSensorKind.Data, RingSensorKind.SmallData },
            RingKind.Ram => new[] { RingSensorKind.Load, RingSensorKind.Data, RingSensorKind.SmallData, RingSensorKind.Temperature,
                RingSensorKind.Clock, RingSensorKind.Voltage, RingSensorKind.Power },
            RingKind.Board => new[] { RingSensorKind.Temperature, RingSensorKind.Fan, RingSensorKind.Control, RingSensorKind.Voltage,
                RingSensorKind.Power, RingSensorKind.Current },
            RingKind.Disk => new[] { RingSensorKind.Load, RingSensorKind.Temperature, RingSensorKind.Throughput, RingSensorKind.Data,
                RingSensorKind.Level },
            _ => Array.Empty<RingSensorKind>(),
        };
        return types.Length == 0 || types.Contains(type);
    }

    private static bool HardwareMatches(RingKind kind, RingHardwareKind hw) => kind switch
    {
        RingKind.Cpu => hw == RingHardwareKind.Cpu,
        RingKind.Gpu => hw is RingHardwareKind.GpuNvidia or RingHardwareKind.GpuAmd or RingHardwareKind.GpuIntel,
        RingKind.Ram => hw == RingHardwareKind.Memory,
        RingKind.Board => hw is RingHardwareKind.Motherboard or RingHardwareKind.SuperIO or RingHardwareKind.EmbeddedController,
        RingKind.Disk => hw == RingHardwareKind.Storage,
        RingKind.Net => hw == RingHardwareKind.Network,
        _ => false,
    };

    private string SensorText(RingSensor s, bool withValue)
    {
        var text = s.Name;
        if (s.HardwareName.Length > 0)
            text += " — " + s.HardwareName;
        if (withValue && s.Value is double v)
            text += "  (" + RingsFormat.ValueText(s.Type, v, -1, _fahrenheit) + ")";
        return text;
    }

    private string FindSensorName(string id)
    {
        var s = _ctx.Catalog.FirstOrDefault(c => c.Identifier == id);
        if (s != null)
            return SensorText(s, false);
        var fan = _ctx.Fans.FirstOrDefault(f => f.Identifier == id);
        return fan != null ? fan.Name : id;
    }

    private string DefaultLabel(int index)
    {
        if (index < 0 || index >= _groups.Count)
            return "";
        var g = _groups[index];
        switch (g.Kind)
        {
            case RingKind.Cpu: return "CPU";
            case RingKind.Gpu: return "GPU";
            case RingKind.Ram: return "RAM";
            case RingKind.Board: return "MB";
            case RingKind.Net: return "NET";
            case RingKind.Disk: return "DISK";
            case RingKind.Fan: return "FAN";
            case RingKind.Today: return _todayLabel.TrimEnd(' ', ':', '：');
            default:
                var type = RingSensorKind.Other;
                if (g.Sources.Count > 0 && _ctx.Catalog.FirstOrDefault(c => c.Identifier == g.Sources[0]) is RingSensor s)
                    type = s.Type;
                return RingsFormat.SensorLabel(type);
        }
    }

    /// <summary>What a built-in ring shows by default: its first displayed item ("Usage", "Temperature", "Clock")</summary>
    private string DefaultValueName(RingKind kind)
    {
        (RingKind Kind, int Item)[] items =
        {
            (RingKind.Cpu, RingsConfig.TDI_CPU), (RingKind.Cpu, RingsConfig.TDI_CPU_TEMP), (RingKind.Cpu, RingsConfig.TDI_CPU_FREQ),
            (RingKind.Gpu, RingsConfig.TDI_GPU_USAGE), (RingKind.Gpu, RingsConfig.TDI_GPU_TEMP), (RingKind.Ram, RingsConfig.TDI_MEMORY),
            (RingKind.Board, RingsConfig.TDI_MAIN_BOARD_TEMP), (RingKind.Disk, RingsConfig.TDI_HDD_USAGE), (RingKind.Disk, RingsConfig.TDI_HDD_TEMP),
        };
        int shown = RingsConfig.TDI_CPU;
        var match = items.Where(i => i.Kind == kind).ToList();
        if (match.Count > 0)
            shown = match.FirstOrDefault(i => (_displayItems & (1 << i.Item)) != 0, match[0]).Item;
        return shown switch
        {
            RingsConfig.TDI_CPU_TEMP or RingsConfig.TDI_GPU_TEMP or RingsConfig.TDI_MAIN_BOARD_TEMP or RingsConfig.TDI_HDD_TEMP
                => Loc.T("IDS_SENSOR_TYPE_TEMPERATURE", "Temperature"),
            RingsConfig.TDI_CPU_FREQ => Loc.T("IDS_SENSOR_TYPE_CLOCK", "Clock"),
            _ => Loc.T("IDS_RINGS_USAGE", "Usage"),
        };
    }

    private string NetFullScaleText(ulong bytes)
    {
        if (bytes == 0)
            return Loc.T("IDS_RINGS_LINK_SPEED", "link speed");
        for (int i = 1; i < NetPresets.Length; i++)
            if (NetPresets[i] == bytes)
                return NetPresetText[i];
        if (bytes % BytesPerMB == 0 || bytes % BytesPerMbit != 0)
            return RingsFormat.NumberText((double)bytes / BytesPerMB, 2) + " MB/s";
        return RingsFormat.NumberText((double)bytes / BytesPerMbit, 2) + " Mbit/s";
    }

    private string PrimaryText(RingGroup g)
    {
        switch (g.Kind)
        {
            case RingKind.Fan:
                if (g.Sources.Count == 0)
                    return Loc.T("IDS_RINGS_EVERY_FAN", "Every fan");
                return g.Sources.Count == 1 ? FindSensorName(g.Sources[0]) : Fmt("IDS_RINGS_N_FANS", "<%1%> fans", g.Sources.Count.ToString());
            case RingKind.Sensor:
                return g.Sources.Count == 0 ? Loc.T("IDS_RINGS_NOT_SET", "Not set") : FindSensorName(g.Sources[0]);
            case RingKind.Net:
                return Fmt("IDS_RINGS_FULL_AT", "Full at <%1%>", NetFullScaleText(_netFullScale));
            case RingKind.Today:
                return Loc.T("IDS_RINGS_TODAY", "Today's traffic");
            default:
                if (!HasDisplayedItem(g.Kind))
                    return Loc.T("IDS_RINGS_NOT_SHOWN", "Not on the taskbar");
                if (g.Sources.Count > 0 && _ctx.CatalogState != RingSensorState.NotInBuild)
                    return FindSensorName(g.Sources[0]);
                return DefaultValueName(g.Kind);
        }
    }

    private string SecondText(RingGroup g)
    {
        switch (g.Kind)
        {
            case RingKind.Fan:
                string mode = g.FanMode == RingFanMode.Duty ? Loc.T("IDS_RINGS_FAN_MODE_DUTY", "Duty %")
                    : g.FanMode == RingFanMode.None ? Loc.T("IDS_RINGS_FAN_MODE_NONE", "No ring") : Loc.T("IDS_RINGS_FAN_MODE_SPEED", "Speed vs max");
                return Fmt("IDS_RINGS_RING_FMT", "Ring: <%1%>", mode);
            case RingKind.Net:
                return Loc.T("IDS_RINGS_UP_DOWN", "Upload and download");
            case RingKind.Today:
            case RingKind.Sensor:
                return "—";
            default:
                if (g.Source2.Length == 0)
                    return Loc.T("IDS_RINGS_DEFAULT", "Default");
                if (g.Source2 == RingsConfig.SourceNone)
                    return Loc.T("IDS_RINGS_HIDDEN", "Hidden");
                return FindSensorName(g.Source2);
        }
    }

    private static string StateText(RingSensorState state, bool fans) => state switch
    {
        RingSensorState.NotInBuild => Loc.T("IDS_RING_NOT_IN_BUILD", "Sensors need the full version of CheckIT"),
        RingSensorState.MonitoringOff => Loc.T("IDS_RING_MONITORING_OFF", "Turn on sensor reading in Settings > General > Read sensors for"),
        RingSensorState.Unknown => Loc.T("IDS_RING_SCANNING", "Looking for sensors…"),
        RingSensorState.NotFound => fans ? Loc.T("IDS_RING_NO_FANS", "No fan sensors found") : Loc.T("IDS_RING_NO_SENSORS", "No sensors found"),
        _ => "",
    };

    private RingGroup? CurrentGroup() => _group >= 0 && _group < _groups.Count ? _groups[_group].Clone() : null;

    private static int ComboTag(ComboBox combo) => combo.SelectedItem is ComboBoxItem { Tag: int t } ? t : -1;

    private static double Num(NumberBox box) => box.Value;

    // ===================================================================================== Ring list

    private void RefreshList(int selectGroup = -2)
    {
        var rows = new List<int>();
        for (int i = 0; i < _groups.Count; i++)
        {
            if (_ctx.CatalogState == RingSensorState.NotInBuild && !_groups[i].IsBuiltin)
                continue;       // FAN / SENSOR rings are not drawn by the lite build
            rows.Add(i);
        }
        int selected = selectGroup == -2 ? _group : selectGroup;
        if (!rows.Contains(selected))
            selected = rows.Count == 0 ? -1 : rows[0];

        _loading++;
        if (_rows.Count != rows.Count)
        {
            _rows.Clear();
            foreach (var _ in rows)
                _rows.Add(new RingRow());
        }
        for (int r = 0; r < rows.Count; r++)
        {
            var g = _groups[rows[r]];
            var row = _rows[r];
            row.Group = rows[r];
            row.Name = g.Label.Length == 0 ? DefaultLabel(rows[r]) : g.Label;
            row.Value = PrimaryText(g);
            row.Second = SecondText(g);
            row.Checked = g.Enabled && HasDisplayedItem(g.Kind);
            row.Swatch = new SolidColorBrush(ToColor(EffectiveColor(g)));
        }
        _rowGroup = rows;
        RingsList.SelectedIndex = rows.IndexOf(selected);
        _loading--;

        if (selected != _group)
        {
            _group = selected;
            LoadDetail();
        }
        UpdateButtons();
    }

    private void UpdateButtons()
    {
        int row = _rowGroup.IndexOf(_group);
        var g = CurrentGroup();
        MoveUpButton.IsEnabled = row > 0;
        MoveDownButton.IsEnabled = row >= 0 && row + 1 < _rowGroup.Count;
        RemoveButton.IsEnabled = g != null && !g.IsBuiltin;
        ResetButton.IsEnabled = g != null;
    }

    private void RingsList_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0)
            return;
        int row = RingsList.SelectedIndex;
        if (row < 0 || row >= _rowGroup.Count)
        {
            // Keep a ring selected (Ctrl+click deselects)
            int keep = _rowGroup.IndexOf(_group);
            if (keep >= 0)
            {
                _loading++;
                RingsList.SelectedIndex = keep;
                _loading--;
            }
            return;
        }
        if (_rowGroup[row] != _group)
        {
            _group = _rowGroup[row];
            LoadDetail();
            UpdateButtons();
        }
    }

    private void RingCheck_Click(object sender, RoutedEventArgs e)
    {
        if (sender is CheckBox { Tag: RingRow row } box)
            SetGroupEnabled(row.Group, box.IsChecked == true);
    }

    private void SetGroupEnabled(int index, bool enabled)
    {
        if (index < 0 || index >= _groups.Count)
            return;
        var g = _groups[index];
        g.Enabled = enabled;
        if (enabled && !HasDisplayedItem(g.Kind))
        {
            // A device ring with nothing on the taskbar: turn on its main item(s), so ticking it shows it
            int[] items = RingsConfig.ItemsOfKind(g.Kind);
            int[] turnOn = g.Kind == RingKind.Net ? new[] { RingsConfig.TDI_UP, RingsConfig.TDI_DOWN } : items.Take(1).ToArray();
            int added = 0;
            foreach (int item in turnOn)
                added |= (1 << item) & ~_displayItems;
            _displayItems |= added;
            _autoAddedItems[g.Kind] = added;
        }
        else if (!enabled && _autoAddedItems.TryGetValue(g.Kind, out int added))
        {
            // Unticking right after ticking: take back the item(s) the tick turned on, so on -> off leaves the
            // settings as they were (before, the taskbar item stayed on and only the ring group was disabled)
            _displayItems &= ~added;
            _autoAddedItems.Remove(g.Kind);
        }
        MarkRingsChanged();
        RefreshList();
        if (index == _group && CurrentGroup() is RingGroup current)
            UpdateNote(current);
    }

    private void MoveGroup(int from, int to)
    {
        var g = _groups[from];
        _groups.RemoveAt(from);
        _groups.Insert(to, g);
        MarkRingsChanged();
        _group = to;
        RefreshList(to);
        RingsList.Focus(FocusState.Programmatic);
    }

    private void MoveUp_Click(object sender, RoutedEventArgs e)
    {
        int row = _rowGroup.IndexOf(_group);
        if (row > 0)
            MoveGroup(_group, _rowGroup[row - 1]);
    }

    private void MoveDown_Click(object sender, RoutedEventArgs e)
    {
        int row = _rowGroup.IndexOf(_group);
        if (row >= 0 && row + 1 < _rowGroup.Count)
            MoveGroup(_group, _rowGroup[row + 1]);
    }

    private void Add_Click(object sender, RoutedEventArgs e)
    {
        var menu = new MenuFlyout { Placement = FlyoutPlacementMode.BottomEdgeAlignedLeft };
        var fan = new MenuFlyoutItem { Text = Loc.T("IDS_RINGS_ADD_FAN", "Fan ring (the fastest of the fans you choose)") };
        fan.Click += (s, a) => AddGroup(RingKind.Fan, new List<string>());
        menu.Items.Add(fan);
        menu.Items.Add(new MenuFlyoutSeparator());
        var catalog = _ctx.Catalog;
        if (_ctx.CatalogState == RingSensorState.Found && catalog.Count > 0)
        {
            menu.Items.Add(new MenuFlyoutItem { Text = Loc.T("IDS_RINGS_ADD_SENSOR", "Sensor ring:").TrimEnd(':', '：'), IsEnabled = false });
            foreach (var type in RingsFormat.TypeOrder)
            {
                var sub = new MenuFlyoutSubItem { Text = RingsFormat.KindDisplayName(type) };
                foreach (var sensor in catalog.Take(4000).Where(c => RingsFormat.TypeMatches(c.Type, (int)type)))
                {
                    var item = new MenuFlyoutItem { Text = SensorText(sensor, false) };
                    if (sensor.Value is double v)
                        item.KeyboardAcceleratorTextOverride = RingsFormat.ValueText(sensor.Type, v, -1, _fahrenheit);
                    string id = sensor.Identifier;
                    item.Click += (s, a) => AddGroup(RingKind.Sensor, new List<string> { id });
                    sub.Items.Add(item);
                }
                if (sub.Items.Count > 0)
                    menu.Items.Add(sub);
            }
        }
        else
        {
            var state = _ctx.CatalogState == RingSensorState.Found ? RingSensorState.NotFound : _ctx.CatalogState;
            menu.Items.Add(new MenuFlyoutItem { Text = StateText(state, false), IsEnabled = false });
        }
        menu.ShowAt(AddButton);
    }

    private void AddGroup(RingKind kind, List<string> sources)
    {
        _groups.Add(new RingGroup { Kind = kind, Sources = sources });
        MarkRingsChanged();
        _group = -1;
        RefreshList(_groups.Count - 1);
        RingsList.Focus(FocusState.Programmatic);
    }

    private void Remove_Click(object sender, RoutedEventArgs e)
    {
        var g = CurrentGroup();
        if (g == null || g.IsBuiltin)
            return;
        int row = Math.Max(0, _rowGroup.IndexOf(_group));
        _groups.RemoveAt(_group);
        MarkRingsChanged();
        // Select the row that takes its place (or the one before it)
        int select = -1;
        if (row + 1 < _rowGroup.Count)
            select = _rowGroup[row + 1] - 1;
        else if (row > 0)
            select = _rowGroup[row - 1];
        _group = -1;
        RefreshList(select);
        RingsList.Focus(FocusState.Programmatic);
    }

    private void Reset_Click(object sender, RoutedEventArgs e)
    {
        var g = CurrentGroup();
        if (g == null)
            return;
        var reset = new RingGroup { Kind = g.Kind, Enabled = g.Enabled };
        if (!g.IsBuiltin)
        {
            reset.Sources = g.Sources;
            reset.MaxSeen = g.MaxSeen;
        }
        _groups[_group] = reset;
        MarkRingsChanged();
        RefreshList();
        LoadDetail();
    }

    // ===================================================================================== Detail editor

    private void ShowPanel(Panel panel)
    {
        _panel = panel;
        var sensor = panel == Panel.Sensor ? Visibility.Visible : Visibility.Collapsed;
        var fan = panel == Panel.Fan ? Visibility.Visible : Visibility.Collapsed;
        var net = panel == Panel.Net ? Visibility.Visible : Visibility.Collapsed;
        RowFilter.Visibility = RowSource.Visibility = RowSource2.Visibility = RowRange.Visibility = RowDecimals.Visibility = sensor;
        RowFans.Visibility = RowFanMode.Visibility = RowFanFull.Visibility = fan;
        RowNetFull.Visibility = RowNetCustom.Visibility = RowNetLink.Visibility = net;
    }

    private void SetDetailHeader(RingGroup g)
    {
        var name = g.Label.Length == 0 ? DefaultLabel(_group) : g.Label;
        HdrDetail.Text = Fmt("IDS_RINGS_DETAILS_FMT", "Selected ring: <%1%>", name);
    }

    private void LoadDetail()
    {
        var g = CurrentGroup();
        LabelBox.IsEnabled = SwatchButton.IsEnabled = CustomColorCheck.IsEnabled = g != null;
        if (g == null)
        {
            ShowPanel(Panel.None);
            HdrDetail.Text = Loc.T("TXT_RING_DETAILS", "Selected ring");
            NoteText.Text = "";
            NoteText.Visibility = Visibility.Collapsed;
            return;
        }
        _loading++;
        SetDetailHeader(g);
        LabelBox.Text = g.Label;
        LabelBox.PlaceholderText = DefaultLabel(_group);
        SwatchFill.Background = new SolidColorBrush(ToColor(EffectiveColor(g)));
        CustomColorCheck.IsChecked = g.CustomColor;

        if (UsesSensorPanel(g.Kind))
        {
            ShowPanel(Panel.Sensor);
            FilterCombo.SelectedIndex = -1;
            FillFilterCombo(g);
            FillSourceCombos(g);
            UpdateRangeControls(g);
            DecimalsCombo.SelectedIndex = Math.Clamp(g.Decimals + 1, 0, 4);
            ReactiveCheck.IsChecked = g.Reactive;
        }
        else if (g.Kind == RingKind.Fan)
        {
            ShowPanel(Panel.Fan);
            FillFansList(g, true);
            FanModeCombo.SelectedIndex = g.FanMode == RingFanMode.Duty ? 1 : g.FanMode == RingFanMode.None ? 2 : 0;
            FanCustomRadio.IsChecked = g.CustomRange;
            FanAutoRadio.IsChecked = !g.CustomRange;
            UpdateFanTexts(g);
        }
        else if (g.Kind == RingKind.Net)
        {
            ShowPanel(Panel.Net);
            UpdateNetControls();
        }
        else
        {
            ShowPanel(Panel.None);
        }
        UpdateNote(g);
        _loading--;
    }

    private void FillFilterCombo(RingGroup g)
    {
        int previous = ComboTag(FilterCombo);
        var catalog = _ctx.Catalog.Where(c => InSourceMask(g.Kind, c.Type)).ToList();
        _loading++;
        FilterCombo.Items.Clear();
        FilterCombo.Items.Add(new ComboBoxItem { Content = Loc.T("IDS_RINGS_ALL_TYPES", "All types"), Tag = -1 });
        int select = 0;
        foreach (var type in RingsFormat.TypeOrder)
        {
            if (!catalog.Any(c => RingsFormat.TypeMatches(c.Type, (int)type)))
                continue;
            FilterCombo.Items.Add(new ComboBoxItem { Content = RingsFormat.KindDisplayName(type), Tag = (int)type });
            if ((int)type == previous)
                select = FilterCombo.Items.Count - 1;
        }
        FilterCombo.SelectedIndex = select;
        _loading--;
    }

    private void FillSourceCombos(RingGroup g)
    {
        int filter = ComboTag(FilterCombo);
        var all = _ctx.Catalog;
        var catalog = all.Where(c => InSourceMask(g.Kind, c.Type)).ToList();
        // The device's own sensors first
        catalog = catalog.Where(c => HardwareMatches(g.Kind, c.Hardware)).Concat(catalog.Where(c => !HardwareMatches(g.Kind, c.Hardware))).ToList();
        bool sensorKind = g.Kind == RingKind.Sensor;
        _loading++;
        _sourceIds.Clear();
        SourceCombo.Items.Clear();
        Source2Combo.Items.Clear();
        var defaultText = sensorKind ? Loc.T("IDS_RINGS_NOT_SET", "Not set") : Fmt("IDS_RINGS_DEFAULT_FMT", "Default (<%1%>)", DefaultValueName(g.Kind));
        SourceCombo.Items.Add(new ComboBoxItem { Content = defaultText, Tag = -1 });
        Source2Combo.Items.Add(new ComboBoxItem { Content = Loc.T("IDS_RINGS_DEFAULT", "Default"), Tag = -1 });
        Source2Combo.Items.Add(new ComboBoxItem { Content = Loc.T("IDS_RINGS_HIDDEN", "Hidden"), Tag = -2 });
        if (_ctx.CatalogState != RingSensorState.NotInBuild)
        {
            foreach (var sensor in catalog)
            {
                if (!RingsFormat.TypeMatches(sensor.Type, filter))
                    continue;
                int data = _sourceIds.Count;
                _sourceIds.Add(sensor.Identifier);
                var text = SensorText(sensor, true);
                SourceCombo.Items.Add(new ComboBoxItem { Content = text, Tag = data });
                Source2Combo.Items.Add(new ComboBoxItem { Content = text, Tag = data });
            }
        }

        // Select the current sources (a sensor that is not there right now, or filtered out, keeps an entry of its own)
        void Select(ComboBox combo, string id, int fallback)
        {
            if (id.Length == 0)
            {
                combo.SelectedItem = combo.Items.OfType<ComboBoxItem>().FirstOrDefault(i => (int)i.Tag == fallback);
                return;
            }
            var found = combo.Items.OfType<ComboBoxItem>().FirstOrDefault(i => (int)i.Tag >= 0 && _sourceIds[(int)i.Tag] == id);
            if (found != null)
            {
                combo.SelectedItem = found;
                return;
            }
            int data = _sourceIds.Count;
            _sourceIds.Add(id);
            var known = all.FirstOrDefault(c => c.Identifier == id);
            var text = known != null ? SensorText(known, true) : Fmt("IDS_RINGS_UNAVAILABLE", "<%1%> (not available)", id);
            var item = new ComboBoxItem { Content = text, Tag = data };
            combo.Items.Add(item);
            combo.SelectedItem = item;
        }
        Select(SourceCombo, g.Sources.Count > 0 ? g.Sources[0] : "", -1);
        if (g.Source2 == RingsConfig.SourceNone)
            Select(Source2Combo, "", -2);
        else
            Select(Source2Combo, g.Source2, -1);

        // A SENSOR ring has one value: no second line
        Source2Combo.IsEnabled = !sensorKind;
        FilterCombo.IsEnabled = _ctx.CatalogState == RingSensorState.Found;
        _loading--;
    }

    private void UpdateRangeControls(RingGroup g)
    {
        // The range and the decimals format a sensor value (the built-in usage rings keep their own 0-100 % scale)
        bool sensorValue = g.Sources.Count > 0;
        var type = RingSensorKind.Other;
        if (sensorValue && _ctx.Catalog.FirstOrDefault(c => c.Identifier == g.Sources[0]) is RingSensor s)
            type = s.Type;
        _loading++;
        RangeCustomRadio.IsChecked = g.CustomRange;
        RangeAutoRadio.IsChecked = !g.CustomRange;
        double shownMin = g.RangeMin, shownMax = g.RangeMax;
        if (!g.CustomRange)
        {
            // Show what Auto means for this value
            bool percentLike = type is RingSensorKind.Load or RingSensorKind.Control or RingSensorKind.Level or RingSensorKind.Humidity
                or RingSensorKind.Temperature;
            shownMin = 0;
            shownMax = percentLike ? 100 : g.MaxSeen;
        }
        RangeMinBox.Value = Math.Round(shownMin, 2);
        RangeMaxBox.Value = shownMax > 0 || g.CustomRange ? Math.Round(shownMax, 2) : double.NaN;
        RangeUnitText.Text = RingsFormat.RangeUnit(type);
        RangeAutoRadio.IsEnabled = RangeCustomRadio.IsEnabled = sensorValue;
        RangeMinBox.IsEnabled = RangeMaxBox.IsEnabled = sensorValue && g.CustomRange;
        DecimalsCombo.IsEnabled = sensorValue;
        _loading--;
    }

    private void FillFansList(RingGroup g, bool rebuild)
    {
        var fans = _ctx.Fans;
        bool any = fans.Count > 0;
        FansTable.Visibility = any ? Visibility.Visible : Visibility.Collapsed;
        FansEmptyText.Visibility = any ? Visibility.Collapsed : Visibility.Visible;
        if (!any)
        {
            // "No fan sensors found" (or why there is no list yet), plus the laptop note
            var state = _ctx.FanState;
            var text = StateText(state == RingSensorState.Found ? RingSensorState.NotFound : state, true);
            if (state is RingSensorState.NotFound or RingSensorState.Found)
                text += "\n\n" + Loc.T("IDS_RINGS_FAN_LAPTOP_NOTE", "Laptops: fan speeds only show when the laptop shares them with Windows.");
            FansEmptyText.Text = text;
            _fanRows.Clear();
            _fanIds.Clear();
            return;
        }
        var ids = fans.Select(f => f.Identifier).ToList();
        _loading++;
        if (rebuild || !ids.SequenceEqual(_fanIds))
        {
            _fanRows.Clear();
            foreach (var f in fans)
                _fanRows.Add(new FanRow { Id = f.Identifier, Name = f.Name, Hardware = f.HardwareName });
            _fanIds = ids;
        }
        foreach (var row in _fanRows)
            row.Checked = g.Sources.Count == 0 || g.Sources.Contains(row.Id);
        _loading--;
    }

    private void UpdateFanTexts(RingGroup g)
    {
        var fans = _ctx.Fans;
        double maxRpm = g.MaxSeen;
        for (int i = 0; i < fans.Count && i < _fanRows.Count; i++)
        {
            var f = fans[i];
            string text;
            if (f.Stopped)
                text = Loc.T("IDS_RING_STOPPED", "Stopped");
            else if (f.Rpm is double rpm)
            {
                text = Math.Round(rpm, MidpointRounding.AwayFromZero).ToString("N0") + " RPM";
                if (f.IdleStop)
                    text += " · " + Loc.T("IDS_RING_IDLE_STOP", "idle stop");
            }
            else
                text = "—";
            if (f.Duty is double duty && !f.Stopped)
                text += " · " + RingsFormat.NumberText(duty, 0) + " %";
            _fanRows[i].Speed = text;
            if (g.Sources.Count == 0 || g.Sources.Contains(f.Identifier))
                maxRpm = Math.Max(maxRpm, f.MaxRpm);
        }
        FanSeenText.Text = maxRpm > 0
            ? Fmt("IDS_RINGS_HIGHEST_SEEN_FMT", "Highest seen: <%1%> RPM", Math.Round(maxRpm, MidpointRounding.AwayFromZero).ToString("N0"))
            : "";
        // Full at: the custom RPM, else the highest seen (Auto)
        bool speedRing = g.FanMode == RingFanMode.Speed;
        if (!HasFocus(FanMaxBox))
        {
            _loading++;
            double full = Math.Round(g.CustomRange ? g.RangeMax : maxRpm, MidpointRounding.AwayFromZero);
            FanMaxBox.Value = full > 0 ? full : double.NaN;
            _loading--;
        }
        FanAutoRadio.IsEnabled = FanCustomRadio.IsEnabled = speedRing;
        FanMaxBox.IsEnabled = speedRing && g.CustomRange;
    }

    private bool HasFocus(DependencyObject control) =>
        XamlRoot != null && FocusManager.GetFocusedElement(XamlRoot) is DependencyObject focused && IsInside(focused, control);

    private static bool IsInside(DependencyObject element, DependencyObject container)
    {
        for (var e = element; e != null; e = VisualTreeHelper.GetParent(e))
            if (e == container)
                return true;
        return false;
    }

    private void UpdateNetControls()
    {
        ulong bytes = _netFullScale;
        int preset = NetPresetCustom;
        for (int i = 0; i < NetPresets.Length; i++)
            if (NetPresets[i] == bytes)
                preset = i;
        if (NetPresetCombo.SelectedIndex == NetPresetCustom && bytes != 0)
            preset = NetPresetCustom;       // keep "Custom" while a custom value happens to equal a preset
        _loading++;
        NetPresetCombo.SelectedIndex = preset;
        if (!HasFocus(NetValueBox))
        {
            // MB/s when it is a whole number of MB/s (or not a whole number of Mbit/s), else Mbit/s
            bool mbit = bytes != 0 && bytes % BytesPerMB != 0 && bytes % BytesPerMbit == 0;
            NetUnitCombo.SelectedIndex = mbit ? NetUnitMbit : NetUnitMB;
            NetValueBox.Value = bytes == 0 ? double.NaN : Math.Round((double)bytes / (mbit ? BytesPerMbit : BytesPerMB), 2);
        }
        bool custom = preset == NetPresetCustom;
        NetValueBox.IsEnabled = NetUnitCombo.IsEnabled = custom;
        _loading--;
        // The link speed Auto uses
        NetLinkText.Text = _ctx.LinkRxBps > 0 || _ctx.LinkTxBps > 0
            ? Fmt("IDS_RINGS_LINK_NOW", "Link speed now: ↓ <%1%>   ↑ <%2%>", RingsFormat.BitsText(_ctx.LinkRxBps), RingsFormat.BitsText(_ctx.LinkTxBps))
            : Loc.T("IDS_RINGS_LINK_UNKNOWN", "Link speed unknown: Auto uses 1 Gbit/s");
    }

    private void UpdateNote(RingGroup g)
    {
        string note = "";
        if (g.IsBuiltin && !HasDisplayedItem(g.Kind))
            note = Loc.T("IDS_RINGS_NOTE_NO_ITEMS", "None of its items are on the taskbar. Tick the ring to show its main item.");
        else if (g.Kind == RingKind.Today)
            note = Loc.T("IDS_RINGS_NOTE_TODAY", "Today's traffic is shown as a number, without a ring.");
        else if (_panel == Panel.Sensor)
        {
            if (_ctx.CatalogState != RingSensorState.Found)
                note = StateText(_ctx.CatalogState, false);
            else if (g.Kind != RingKind.Sensor && g.Sources.Count == 0)
                note = Loc.T("IDS_RINGS_NOTE_SENSOR_ONLY", "Range and decimals apply when the value comes from a sensor.");
        }
        else if (_panel == Panel.Fan)
        {
            // Fans were found, but none on the mainboard: its SuperIO chip needs the driver
            var fans = _ctx.Fans;
            bool boardFan = fans.Any(f => f.Hardware is RingHardwareKind.SuperIO or RingHardwareKind.Motherboard or RingHardwareKind.EmbeddedController);
            if (fans.Count > 0 && !boardFan)
                note = Loc.T("IDS_RING_FANS_NEED_DRIVER", "Mainboard fans need PawnIO and admin rights");
        }
        NoteText.Text = note;
        NoteText.Visibility = note.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private void ApplyGroup(RingGroup g, bool refreshDetail = false)
    {
        if (_group < 0)
            return;
        _groups[_group] = g;
        MarkRingsChanged();
        RefreshList();
        if (refreshDetail)
            LoadDetail();
    }

    private void LabelBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        var text = LabelBox.Text.Trim();
        if (g.Label == text)
            return;
        g.Label = text;
        ApplyGroup(g);
        SetDetailHeader(g);
    }

    // ---- Colour (a flyout with the WinUI colour picker) ----

    private void PickColor()
    {
        if (CurrentGroup() is not RingGroup g)
            return;
        _colorAccepted = false;
        RingColorPicker.Color = ToColor(EffectiveColor(g));
        FlyoutBase.ShowAttachedFlyout(SwatchButton);
    }

    private void Swatch_Click(object sender, RoutedEventArgs e) => PickColor();

    private void ColorOk_Click(object sender, RoutedEventArgs e)
    {
        if (CurrentGroup() is RingGroup g)
        {
            var c = RingColorPicker.Color;
            g.CustomColor = true;
            g.Color = ((uint)c.R << 16) | ((uint)c.G << 8) | c.B;
            _colorAccepted = true;
            ApplyGroup(g);
            SwatchFill.Background = new SolidColorBrush(ToColor(g.Color));
            CustomColorCheck.IsChecked = true;
        }
        ColorFlyout.Hide();
    }

    private void ColorCancel_Click(object sender, RoutedEventArgs e) => ColorFlyout.Hide();

    private void ColorFlyout_Closed(object sender, object e)
    {
        // Cancelled: the check box shows the stored state again
        if (!_colorAccepted && CurrentGroup() is RingGroup g)
            CustomColorCheck.IsChecked = g.CustomColor;
    }

    private void CustomColor_Click(object sender, RoutedEventArgs e)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        if (CustomColorCheck.IsChecked == true)
            PickColor();
        else if (g.CustomColor)
        {
            g.CustomColor = false;
            ApplyGroup(g);
            SwatchFill.Background = new SolidColorBrush(ToColor(EffectiveColor(g)));
        }
    }

    // ---- Sensor panel ----

    private void FilterCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading == 0 && CurrentGroup() is RingGroup g)
            FillSourceCombos(g);
    }

    private void SourceCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0 || SourceCombo.SelectedIndex < 0 || CurrentGroup() is not RingGroup g)
            return;
        int data = ComboTag(SourceCombo);
        g.Sources.Clear();
        if (data >= 0 && data < _sourceIds.Count)
            g.Sources.Add(_sourceIds[data]);
        g.CustomRange = false;      // a range typed for another value would not fit
        ApplyGroup(g);
        UpdateRangeControls(g);
        UpdateNote(g);
        LabelBox.PlaceholderText = DefaultLabel(_group);
        SetDetailHeader(g);
    }

    private void Source2Combo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0 || Source2Combo.SelectedIndex < 0 || CurrentGroup() is not RingGroup g)
            return;
        int data = ComboTag(Source2Combo);
        g.Source2 = data == -2 ? RingsConfig.SourceNone : data >= 0 && data < _sourceIds.Count ? _sourceIds[data] : "";
        ApplyGroup(g);
    }

    private void Range_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        bool custom = RangeCustomRadio.IsChecked == true;
        if (custom == g.CustomRange)
            return;
        if (custom)
        {
            // Start from what Auto showed
            double min = double.IsNaN(Num(RangeMinBox)) ? 0 : Num(RangeMinBox);
            double max = double.IsNaN(Num(RangeMaxBox)) ? 0 : Num(RangeMaxBox);
            if (max <= min)
                max = min + 100;
            g.RangeMin = min;
            g.RangeMax = max;
        }
        g.CustomRange = custom;
        ApplyGroup(g);
        UpdateRangeControls(g);
        if (custom)
            RangeMaxBox.Focus(FocusState.Programmatic);
    }

    private void RangeBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        double min = Num(RangeMinBox), max = Num(RangeMaxBox);
        if (double.IsNaN(min) || double.IsNaN(max))
            return;
        if (max > min && (!g.CustomRange || g.RangeMin != min || g.RangeMax != max))
        {
            g.CustomRange = true;
            g.RangeMin = min;
            g.RangeMax = max;
            ApplyGroup(g);
        }
    }

    private void DecimalsCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0 || DecimalsCombo.SelectedIndex < 0 || CurrentGroup() is not RingGroup g)
            return;
        g.Decimals = DecimalsCombo.SelectedIndex - 1;
        ApplyGroup(g);
    }

    private void Reactive_Click(object sender, RoutedEventArgs e)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        g.Reactive = ReactiveCheck.IsChecked == true;
        ApplyGroup(g);
    }

    // ---- Fan panel ----

    private void FanCheck_Click(object sender, RoutedEventArgs e)
    {
        if (_loading > 0 || sender is not CheckBox { Tag: FanRow clicked } box || CurrentGroup() is not RingGroup g)
            return;
        clicked.Checked = box.IsChecked == true;
        // The ticked fans; fans chosen before that are not there right now stay chosen
        var sources = _fanRows.Where(r => r.Checked).Select(r => r.Id).ToList();
        bool all = _fanRows.All(r => r.Checked);
        var missing = g.Sources.Where(id => !_fanIds.Contains(id)).ToList();
        if (sources.Count == 0 && missing.Count == 0)
        {
            // At least one fan: a FAN ring without fans is removed instead
            clicked.Checked = true;
            return;
        }
        if (all && missing.Count == 0)
            sources.Clear();        // every fan (also fans found later)
        else
            sources.AddRange(missing);
        g.Sources = sources;
        ApplyGroup(g);
        UpdateFanTexts(g);
    }

    private void FanModeCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0 || FanModeCombo.SelectedIndex < 0 || CurrentGroup() is not RingGroup g)
            return;
        int sel = FanModeCombo.SelectedIndex;
        g.FanMode = sel == 1 ? RingFanMode.Duty : sel == 2 ? RingFanMode.None : RingFanMode.Speed;
        ApplyGroup(g);
        UpdateFanTexts(g);
    }

    private void FanRange_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading > 0 || CurrentGroup() is not RingGroup g)
            return;
        bool custom = FanCustomRadio.IsChecked == true;
        if (custom == g.CustomRange)
            return;
        g.CustomRange = custom;
        if (custom)
        {
            int rpm = double.IsNaN(Num(FanMaxBox)) ? 0 : (int)Math.Round(Num(FanMaxBox));
            if (rpm <= 0)
                rpm = 2000;
            g.RangeMin = 0;
            g.RangeMax = rpm;
        }
        ApplyGroup(g);
        UpdateFanTexts(g);
        if (custom)
            FanMaxBox.Focus(FocusState.Programmatic);
    }

    private void FanMaxBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading > 0 || !FanMaxBox.IsEnabled || CurrentGroup() is not RingGroup g || double.IsNaN(Num(FanMaxBox)))
            return;
        int rpm = (int)Math.Round(Num(FanMaxBox));
        if (rpm > 0 && (!g.CustomRange || g.RangeMax != rpm || g.RangeMin != 0))
        {
            g.CustomRange = true;
            g.RangeMin = 0;
            g.RangeMax = rpm;
            ApplyGroup(g);
        }
    }

    // ---- Network panel ----

    private void SetNetFullScale(ulong bytes)
    {
        if (_netFullScale == bytes)
            return;
        _netFullScale = bytes;
        RaiseChanged();
        RefreshList();
    }

    private void NetPresetCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0)
            return;
        int sel = NetPresetCombo.SelectedIndex;
        if (sel >= 0 && sel < NetPresets.Length)
        {
            SetNetFullScale(NetPresets[sel]);
            UpdateNetControls();
        }
        else if (sel == NetPresetCustom)
        {
            // Custom: start from the current full speed (Auto: the link speed, else 1 Gbit/s)
            ulong bytes = _netFullScale;
            if (bytes == 0)
                bytes = _ctx.LinkRxBps > 0 ? _ctx.LinkRxBps / 8 : NetPresets[2];
            SetNetFullScale(bytes);
            UpdateNetControls();
            NetValueBox.Focus(FocusState.Programmatic);
        }
    }

    private void NetValueBox_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading > 0)
            return;
        double value = Num(NetValueBox);
        if (value > 0 && value < 1e7)
        {
            ulong unit = NetUnitCombo.SelectedIndex == NetUnitMbit ? BytesPerMbit : BytesPerMB;
            SetNetFullScale((ulong)Math.Round(value * unit, MidpointRounding.AwayFromZero));
        }
    }

    private void NetUnitCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading > 0)
            return;
        // Same speed in the other unit
        bool mbit = NetUnitCombo.SelectedIndex == NetUnitMbit;
        _loading++;
        NetValueBox.Value = _netFullScale == 0 ? double.NaN : Math.Round((double)_netFullScale / (mbit ? BytesPerMbit : BytesPerMB), 2);
        _loading--;
    }

    // ===================================================================================== General

    private void SetFahrenheit(bool fahrenheit)
    {
        if (_fahrenheit == fahrenheit)
            return;
        _fahrenheit = fahrenheit;
        RaiseChanged();
        RefreshList();
        LoadDetail();       // the sensor lists show temperatures in the unit
    }

    private void TempUnit_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading == 0)
            SetFahrenheit(FahrenheitRadio.IsChecked == true);
    }

    private ContentDialog Dialog(string title, string content, string? primary, string close) => new()
    {
        XamlRoot = XamlRoot,
        Style = (Style)Application.Current.Resources["DefaultContentDialogStyle"],
        RequestedTheme = ActualTheme,
        Title = title,
        Content = new TextBlock { Text = content, TextWrapping = TextWrapping.Wrap },
        PrimaryButtonText = primary ?? "",
        CloseButtonText = close,
        DefaultButton = primary != null ? ContentDialogButton.Primary : ContentDialogButton.Close,
    };

    private Task<ContentDialogResult> Message(string text) =>
        Dialog(Loc.T("TXT_SETTINGS_TITLE", "CheckIT Settings"), text, null, Loc.T("TXT_OK", "OK")).ShowAsync().AsTask();

    private static string FileFilterName() => Loc.T("IDS_RINGS_FILE_FILTER", "CheckIT settings (*.ini)|*.ini|All files (*.*)|*.*||").Split('|')[0];

    private static IntPtr WindowHandle() => App.Window != null ? WinRT.Interop.WindowNative.GetWindowHandle(App.Window) : IntPtr.Zero;

    private async void Export_Click(object sender, RoutedEventArgs e)
    {
        // config.ini as it was last applied
        try
        {
            var picker = new Windows.Storage.Pickers.FileSavePicker { SuggestedFileName = "CheckIT settings" };
            WinRT.Interop.InitializeWithWindow.Initialize(picker, WindowHandle());
            picker.FileTypeChoices.Add(FileFilterName(), new List<string> { ".ini" });
            var file = await picker.PickSaveFileAsync();
            if (file == null)
                return;
            File.Copy(CheckitHost.ConfigPath, file.Path, true);
        }
        catch
        {
            await Message(Loc.T("IDS_RINGS_EXPORT_FAILED", "The settings could not be exported."));
        }
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string? cls, string? title);

    private async void Import_Click(object sender, RoutedEventArgs e)
    {
        string path;
        try
        {
            var picker = new Windows.Storage.Pickers.FileOpenPicker();
            WinRT.Interop.InitializeWithWindow.Initialize(picker, WindowHandle());
            picker.FileTypeFilter.Add(".ini");
            picker.FileTypeFilter.Add("*");
            var file = await picker.PickSingleFileAsync();
            if (file == null)
                return;
            path = file.Path;
        }
        catch
        {
            return;
        }
        var confirm = Dialog(Loc.T("TXT_RINGS_IMPORT", "Import settings...").TrimEnd('.', '…'),
            Loc.T("IDS_RINGS_IMPORT_CONFIRM", "Importing replaces all CheckIT settings with the ones in this file. The current settings are kept as config.ini.bak. Continue?"),
            Loc.T("TXT_WUI_RINGS_IMPORT_BUTTON", "Import"), Loc.T("TXT_CANCEL", "Cancel"));
        if (await confirm.ShowAsync() != ContentDialogResult.Primary)
            return;

        bool ok = false;
        try
        {
            // It must look like a CheckIT settings file: keys in [task_bar] or [general]

            bool looksRight = File.ReadLines(path).Select(l => l.Trim())
                .Any(l => l.Equals("[task_bar]", StringComparison.OrdinalIgnoreCase) || l.Equals("[general]", StringComparison.OrdinalIgnoreCase));
            if (looksRight)
            {
                if (FindWindowW("CheckIT.Main", null) != IntPtr.Zero)
                    ok = CheckitHost.Send("import:" + path);        // CheckIT copies it over config.ini (config.ini.bak) and reloads
                else
                {
                    var config = CheckitHost.ConfigPath;
                    if (File.Exists(config))
                        File.Copy(config, config + ".bak", true);
                    File.Copy(path, config, true);
                    ok = true;
                }
            }
        }
        catch
        {
            ok = false;
        }
        if (!ok)
        {
            await Message(Loc.T("IDS_RINGS_IMPORT_FAILED", "The settings could not be imported. Choose a CheckIT settings file (config.ini)."));
            return;
        }
        // config.ini was replaced: this window's copies are out of date, close it without applying them
        await Message(Loc.T("IDS_RINGS_IMPORT_DONE", "Settings imported. Restart CheckIT to apply all of them."));
        App.Window?.Close();
    }

    private async void ResetAll_Click(object sender, RoutedEventArgs e)
    {
        var confirm = Dialog(Loc.T("TXT_RINGS_RESET_ALL", "Reset all...").TrimEnd('.', '…'),
            Loc.T("IDS_RINGS_RESET_ALL_CONFIRM", "Reset every ring, the temperature unit and the network full speed to their defaults?"),
            Loc.T("TXT_RING_RESET", "Reset"), Loc.T("TXT_CANCEL", "Cancel"));
        if (await confirm.ShowAsync() != ContentDialogResult.Primary)
            return;
        // Forget the list: derived from the item order again
        _configured = false;
        _ringsChanged = true;
        _groups = RingsConfig.Derive(_displayItems, _itemOrder);
        _netFullScale = 0;
        _fahrenheit = false;
        _loading++;
        CelsiusRadio.IsChecked = true;
        _loading--;
        RaiseChanged();
        _group = -1;
        RefreshList(0);
    }

    // ===================================================================================== Live values

    private void OnLiveTimer()
    {
        if (!ReadContext())
            return;
        AddButton.IsEnabled = _ctx.CatalogState != RingSensorState.NotInBuild;
        RefreshList();      // sensor names, default labels
        if (CurrentGroup() is not RingGroup g)
            return;
        if (_panel == Panel.Sensor && !SourceCombo.IsDropDownOpen && !Source2Combo.IsDropDownOpen && !FilterCombo.IsDropDownOpen)
        {
            _loading++;
            FillFilterCombo(g);
            FillSourceCombos(g);
            UpdateRangeControls(g);
            _loading--;
        }
        else if (_panel == Panel.Fan)
        {
            FillFansList(g, false);
            UpdateFanTexts(g);
        }
        else if (_panel == Panel.Net && !NetPresetCombo.IsDropDownOpen && !NetUnitCombo.IsDropDownOpen)
        {
            UpdateNetControls();
        }
        if (_group >= 0)
            LabelBox.PlaceholderText = DefaultLabel(_group);
        UpdateNote(g);
    }
}
