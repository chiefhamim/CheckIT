using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace CheckIT.Settings.Pages;

public sealed partial class GeneralPage : Page, ISettingsPage, IPageAction
{
    private const int HI_CPU = 1, HI_GPU = 2, HI_HDD = 4, HI_MBD = 8;

    private readonly List<string> _languageValues = new();     // config string per combo item ("bcp|name|translator")
    private bool _loading;
    private bool _autoRunAtLoad;
    private bool _portableAtLoad;

    public event EventHandler? Changed;

    public GeneralPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(AdvancedPanel);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_LANGUAGE", "Language").TrimEnd(':'), "RowLanguage"),
        (Loc.T("TXT_TIME_FORMAT", "Time format"), "RowTimeFormat"),
        (Loc.T("TXT_AUTO_RUN_CHECK", "Start CheckIT when I sign in"), "RowAutoRun"),
        (Loc.T("TXT_SHOW_NOTIFY_ICON_CHECK", "Show the icon in the notification area"), "RowNotifyIcon"),
        (Loc.T("TXT_WUI_NOTIFY_ICON_STYLE", "Notification area icon"), "RowNotifyIconStyle"),
        (Loc.T("TXT_WUI_NOTIFY_ICON_ADAPT", "Match Windows light and dark mode"), "RowNotifyIconAdapt"),
        (Loc.T("TXT_ROW_SETTINGS_LOCATION", "Keep settings and history in"), "RowConfigDir"),
        (Loc.T("TXT_TODAY_TRAFFIC_TIP_CHECK", "Today's network traffic reaches"), "RowTrafficTip"),
        (Loc.T("TXT_MEMORY_USAGE_TIP_CHECK", "Memory usage reaches"), "RowMemTip"),
        (Loc.T("TXT_CPU_TEMP_TIP_CHECK", "CPU temperature reaches"), "RowCpuTip"),
        (Loc.T("TXT_GPU_TEMP_TIP_CHECK", "GPU temperature reaches"), "RowGpuTip"),
        (Loc.T("TXT_HDD_TEMP_TIP_CHECK", "Disk temperature reaches"), "RowHddTip"),
        (Loc.T("TXT_MBD_TEMP_TIP_CHECK", "Mainboard temperature reaches"), "RowMbdTip"),
        (Loc.T("TXT_DEVICE_BATTERY_TIP_CHECK", "Bluetooth device battery at or below"), "RowBatteryTip"),
        (Loc.T("TXT_ROW_SENSORS", "Read sensors for"), "RowSensors"),
        (Loc.T("TXT_SELECT_CPU_STATIC", "CPU temperature sensor"), "RowCpuSensor"),
        (Loc.T("TXT_SELECT_HDD_STATIC", "Disk for temperature readings"), "RowDisk"),
        (Loc.T("TXT_MONITORING_INTERVALS", "Update interval"), "RowInterval"),
        (Loc.T("TXT_CPU_ACQUISITION_METHOD", "CPU usage source"), "RowCpuMethod"),
        (Loc.T("TXT_AUTO_RUN_METHOD", "Start-up method"), "RowRunMethod"),
    };

    public void BringIntoView(string anchor)
    {
        if (FindName(anchor) is FrameworkElement el)
        {
            if (AdvancedPanel.Visibility != Visibility.Visible && IsInAdvanced(el))
                SetAdvancedVisible(true);
            el.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.1, AnimationDesired = true });
        }
    }

    private bool IsInAdvanced(FrameworkElement el) => el == RowInterval || el == RowCpuMethod || el == RowRunMethod;

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_GENERAL", "General");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_GENERAL_DESC", PageDesc.Text);
        HdrStartup.Text = Loc.T("TXT_APPLICATION_SETTINGS", HdrStartup.Text);
        HdrData.Text = Loc.T("TXT_CONFIGURATION_AND_DATA_FILES", HdrData.Text);
        HdrAlerts.Text = Loc.T("TXT_NOTIFICATION_MESSAGE", HdrAlerts.Text);
        HdrHardware.Text = Loc.T("TXT_HARDWARE_MONITORING", HdrHardware.Text);
        HdrAdvanced.Text = Loc.T("TXT_ADVANCED", HdrAdvanced.Text);

        foreach (var (text, anchor) in SearchEntries())
            if (FindName(anchor) is SettingsCard card)
                card.Header = text;
        RowLanguage.Description = Loc.T("TXT_ROW_LANGUAGE_DESC", (string)RowLanguage.Description);
        RowTimeFormat.Header = Loc.T("TXT_TIME_FORMAT", "Time format");
        RowTimeFormat.Description = Loc.T("TXT_ROW_TIME_FORMAT_DESC", (string)RowTimeFormat.Description);
        TimeFormatSystem.Content = Loc.T("TXT_TIME_FORMAT_SYSTEM", "Windows default");
        TimeFormat12.Content = Loc.T("TXT_TIME_FORMAT_12", "12-hour");
        TimeFormat24.Content = Loc.T("TXT_TIME_FORMAT_24", "24-hour");
        RowAutoRun.Description = Loc.T("TXT_ROW_AUTO_RUN_DESC", (string)RowAutoRun.Description);
        RowNotifyIcon.Description = Loc.T("TXT_ROW_NOTIFY_ICON_DESC", (string)RowNotifyIcon.Description);
        RowNotifyIconStyle.Description = Loc.T("TXT_WUI_NOTIFY_ICON_STYLE_DESC", (string)RowNotifyIconStyle.Description);
        RowNotifyIconAdapt.Description = Loc.T("TXT_WUI_NOTIFY_ICON_ADAPT_DESC", (string)RowNotifyIconAdapt.Description);
        NotifyIconEmpty.Text = Loc.T("TXT_WUI_NOTIFY_ICON_EMPTY", NotifyIconEmpty.Text);
        NotifyAdaptToggle.Header = (string)RowNotifyIconAdapt.Header;
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(NotifyIconGallery, (string)RowNotifyIconStyle.Header);
        RowInterval.Description = Loc.T("TXT_ROW_INTERVAL_DESC", (string)RowInterval.Description);
        RowAdvancedToggle.Header = Loc.T("TXT_ROW_ADVANCED", "Advanced options");
        RowAdvancedToggle.Description = Loc.T("TXT_ROW_ADVANCED_DESC", (string)RowAdvancedToggle.Description);
        ConfigDirDesc.Text = Loc.T("TXT_ROW_SETTINGS_LOCATION_DESC", ConfigDirDesc.Text);
        SensorsDesc.Text = Loc.T("TXT_ROW_SENSORS_DESC", SensorsDesc.Text);
        CpuMethodDesc.Text = Loc.T("TXT_ROW_CPU_METHOD_DESC", CpuMethodDesc.Text);
        RunMethodDesc.Text = Loc.T("TXT_ROW_AUTO_RUN_METHOD_DESC", RunMethodDesc.Text);

        RepairButton.Content = Loc.Clean(Loc.T("TXT_RESET_AUTO_RUN_BUTTON", "Repair"));
        OpenFolderButton.Content = Loc.Clean(Loc.T("TXT_OPEN_CONFIG_PATH_BUTTON", "Open folder"));
        IntervalDefault.Content = Loc.Clean(Loc.T("TXT_DEFAULT", "Default"));
        AppDataRadio.Content = Loc.T("TXT_SAVE_TO_APPDATA_RADIO", "App data folder");
        PortableRadio.Content = Loc.T("TXT_SAVE_TO_PROGRAM_DIR_RADIO", "Program folder (portable)");
        HwCpu.Content = Loc.T("TXT_CPU", "CPU");
        HwGpu.Content = Loc.T("TXT_GPU", "GPU");
        HwHdd.Content = Loc.T("TXT_HARD_DISK", "Hard disk");
        HwMbd.Content = Loc.T("TXT_MAIN_BOARD", "Mainboard");
        CpuTimeRadio.Content = Loc.T("TXT_USE_CPU_TIME_RADIO", "Processor time");
        PdhRadio.Content = Loc.T("TXT_USE_PDH_RADIO", "Performance counter (matches Task Manager)");
        RegistryRadio.Content = Loc.T("TXT_AUTO_RUN_METHOD_REGESTRY", "Registry");
        TaskRadio.Content = Loc.T("TXT_AUTO_RUN_METHOD_TASK_SCHEDULE", "Task Scheduler (needs administrator rights)");
        AutoRunToggle.Header = (string)RowAutoRun.Header;
        NotifyIconToggle.Header = (string)RowNotifyIcon.Header;
    }

    public void Load(IniFile ini)
    {
        _loading = true;

        // Language: "Following system" + every language file
        LanguageCombo.Items.Clear();
        _languageValues.Clear();
        LanguageCombo.Items.Add(Loc.T("IDS_FOLLOWING_SYSTEM", "Windows default"));
        _languageValues.Add("||");
        foreach (var l in Loc.Languages(CheckitHost.LanguageDir).OrderBy(l => l.DisplayName, StringComparer.CurrentCulture))
        {
            LanguageCombo.Items.Add(l.DisplayName);
            _languageValues.Add($"{l.Bcp47}|{l.DisplayName}|");
        }
        TimeFormatCombo.SelectedIndex = Math.Clamp(ini.GetInt("general", "time_format", 0), 0, 2);
        string bcp = ini.Get("general", "language", "").Split('|')[0];
        int sel = bcp.Length == 0 ? 0 : _languageValues.FindIndex(v => v.Split('|')[0].Equals(bcp, StringComparison.OrdinalIgnoreCase));
        LanguageCombo.SelectedIndex = Math.Max(0, sel);

        _autoRunAtLoad = CheckitHost.IsAutoRunRegistered();
        AutoRunToggle.IsOn = _autoRunAtLoad;
        RepairButton.IsEnabled = _autoRunAtLoad;
        RegistryRadio.IsChecked = !ini.GetBool("general", "auto_run_by_task_scheduler", false);
        TaskRadio.IsChecked = !RegistryRadio.IsChecked;
        NotifyIconToggle.IsOn = ini.GetBool("config", "show_notify_icon", true);
        LoadNotifyIcons(ini);

        _portableAtLoad = CheckitHost.PortableMode;
        PortableRadio.IsChecked = _portableAtLoad;
        AppDataRadio.IsChecked = !_portableAtLoad;

        TrafficToggle.IsOn = ini.GetBool("notify_tip", "traffic_tip_enable", false);
        TrafficValue.Value = ini.GetInt("notify_tip", "traffic_tip_value", 200);
        TrafficUnit.SelectedIndex = Math.Clamp(ini.GetInt("notify_tip", "traffic_tip_unit", 0), 0, 1);
        MemToggle.IsOn = ini.GetBool("notify_tip", "memory_usage_tip_enable", false);
        MemValue.Value = ini.GetInt("notify_tip", "memory_tip_value", 80);
        CpuTempToggle.IsOn = ini.GetBool("notify_tip", "cpu_temperature_tip_enable", false);
        CpuTempValue.Value = ini.GetInt("notify_tip", "cpu_temperature_tip_value", 80);
        GpuTempToggle.IsOn = ini.GetBool("notify_tip", "gpu_temperature_tip_enable", false);
        GpuTempValue.Value = ini.GetInt("notify_tip", "gpu_temperature_tip_value", 80);
        HddTempToggle.IsOn = ini.GetBool("notify_tip", "hdd_temperature_tip_enable", false);
        HddTempValue.Value = ini.GetInt("notify_tip", "hdd_temperature_tip_value", 80);
        MbdTempToggle.IsOn = ini.GetBool("notify_tip", "mainboard_temperature_tip_enable", false);
        MbdTempValue.Value = ini.GetInt("notify_tip", "mainboard_temperature_tip_value", 80);
        BatteryToggle.IsOn = ini.GetBool("notify_tip", "device_battery_tip_enable", true);
        BatteryValue.Value = Math.Clamp(ini.GetInt("notify_tip", "device_battery_tip_value", 20), 1, 99);
        string unit = ini.Get("general", "temperature_unit", "C") == "F" ? "°F" : "°C";
        CpuUnit.Text = GpuUnit.Text = HddUnit.Text = MbdUnit.Text = unit;
        UpdateAlertStates();

        int hw = ini.GetInt("general", "hardware_monitor_item", 0);
        HwCpu.IsChecked = (hw & HI_CPU) != 0;
        HwGpu.IsChecked = (hw & HI_GPU) != 0;
        HwHdd.IsChecked = (hw & HI_HDD) != 0;
        HwMbd.IsChecked = (hw & HI_MBD) != 0;

        // Sensor lists come from the running CheckIT (settings_context.ini); the stored choice is always offered
        FillCombo(CpuSensorCombo, ReadContextList("cpu_sensors"), ini.Get("general", "cpu_core_name", ""));
        FillCombo(DiskCombo, ReadContextList("disks"), ini.Get("general", "hard_disk_name", ""));
        UpdateSensorStates();

        IntervalValue.Value = ini.GetInt("general", "monitor_time_span", 1000);
        bool pdh = ini.GetInt("general", "cpu_usage_acquire_method", 1) == 1;
        PdhRadio.IsChecked = pdh;
        CpuTimeRadio.IsChecked = !pdh;

        _loading = false;
    }

    public void Save(IniFile ini)
    {
        ini.Set("general", "time_format", Math.Max(0, TimeFormatCombo.SelectedIndex));
        if (LanguageCombo.SelectedIndex >= 0)
            ini.Set("general", "language", _languageValues[LanguageCombo.SelectedIndex]);
        ini.Set("config", "show_notify_icon", NotifyIconToggle.IsOn);
        SaveNotifyIcons(ini);

        ini.Set("notify_tip", "traffic_tip_enable", TrafficToggle.IsOn);
        ini.Set("notify_tip", "traffic_tip_value", Num(TrafficValue, 200));
        ini.Set("notify_tip", "traffic_tip_unit", Math.Max(0, TrafficUnit.SelectedIndex));
        ini.Set("notify_tip", "memory_usage_tip_enable", MemToggle.IsOn);
        ini.Set("notify_tip", "memory_tip_value", Num(MemValue, 80));
        ini.Set("notify_tip", "cpu_temperature_tip_enable", CpuTempToggle.IsOn);
        ini.Set("notify_tip", "cpu_temperature_tip_value", Num(CpuTempValue, 80));
        ini.Set("notify_tip", "gpu_temperature_tip_enable", GpuTempToggle.IsOn);
        ini.Set("notify_tip", "gpu_temperature_tip_value", Num(GpuTempValue, 80));
        ini.Set("notify_tip", "hdd_temperature_tip_enable", HddTempToggle.IsOn);
        ini.Set("notify_tip", "hdd_temperature_tip_value", Num(HddTempValue, 80));
        ini.Set("notify_tip", "mainboard_temperature_tip_enable", MbdTempToggle.IsOn);
        ini.Set("notify_tip", "mainboard_temperature_tip_value", Num(MbdTempValue, 80));
        ini.Set("notify_tip", "device_battery_tip_enable", BatteryToggle.IsOn);
        ini.Set("notify_tip", "device_battery_tip_value", Math.Clamp(Num(BatteryValue, 20), 1, 99));

        int hw = (HwCpu.IsChecked == true ? HI_CPU : 0) | (HwGpu.IsChecked == true ? HI_GPU : 0)
               | (HwHdd.IsChecked == true ? HI_HDD : 0) | (HwMbd.IsChecked == true ? HI_MBD : 0);
        ini.Set("general", "hardware_monitor_item", hw);
        if (CpuSensorCombo.SelectedItem is string cpu)
            ini.Set("general", "cpu_core_name", cpu);
        if (DiskCombo.SelectedItem is string disk)
            ini.Set("general", "hard_disk_name", disk);

        ini.Set("general", "monitor_time_span", Math.Clamp(Num(IntervalValue, 1000), 200, 30000));
        ini.Set("general", "cpu_usage_acquire_method", PdhRadio.IsChecked == true ? 1 : 0);
    }

    public void AfterApply()
    {
        if (AutoRunToggle.IsOn != _autoRunAtLoad)
        {
            CheckitHost.Send(AutoRunToggle.IsOn ? "autorun:1" : "autorun:0");
            _autoRunAtLoad = CheckitHost.IsAutoRunRegistered();
        }
        bool portable = PortableRadio.IsChecked == true;
        if (portable != _portableAtLoad)
        {
            CheckitHost.SetPortableMode(portable);
            _portableAtLoad = portable;
            RestartInfo.Message = Loc.T("IDS_CFG_DIR_CHANGED_INFO", "Takes effect after CheckIT restarts. Move config.ini and history_traffic.dat to the new folder yourself to keep them.");
            RestartInfo.IsOpen = true;
        }
    }

    private static int Num(NumberBox box, int fallback) => double.IsNaN(box.Value) ? fallback : (int)Math.Round(box.Value);

    private static List<string> ReadContextList(string section)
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

    private static void FillCombo(ComboBox combo, List<string> items, string current)
    {
        combo.Items.Clear();
        foreach (var i in items)
            combo.Items.Add(i);
        if (current.Length > 0 && !items.Contains(current))
            combo.Items.Add(current);
        combo.SelectedItem = current.Length > 0 ? current : (items.Count > 0 ? items[0] : null);
    }

    private void UpdateAlertStates()
    {
        TrafficValue.IsEnabled = TrafficUnit.IsEnabled = TrafficToggle.IsOn;
        MemValue.IsEnabled = MemToggle.IsOn;
        CpuTempValue.IsEnabled = CpuTempToggle.IsOn;
        GpuTempValue.IsEnabled = GpuTempToggle.IsOn;
        HddTempValue.IsEnabled = HddTempToggle.IsOn;
        MbdTempValue.IsEnabled = MbdTempToggle.IsOn;
        BatteryValue.IsEnabled = BatteryToggle.IsOn;
    }

    private void UpdateSensorStates()
    {
        CpuSensorCombo.IsEnabled = HwCpu.IsChecked == true;
        DiskCombo.IsEnabled = HwHdd.IsChecked == true;
    }

    private void SetAdvancedVisible(bool visible)
    {
        AdvancedPanel.Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
        AdvancedButton.Content = visible ? Loc.T("TXT_HIDE", "Hide") : Loc.T("TXT_SHOW", "Show");
    }

    private void RaiseChanged()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void OnChanged(object sender, RoutedEventArgs e)
    {
        UpdateSensorStates();
        RaiseChanged();
    }

    private void OnChanged(object sender, SelectionChangedEventArgs e) => RaiseChanged();

    private void OnNumberChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => RaiseChanged();

    private void OnAlertToggled(object sender, RoutedEventArgs e)
    {
        UpdateAlertStates();
        RaiseChanged();
    }

    private void OnAutoRunToggled(object sender, RoutedEventArgs e)
    {
        RepairButton.IsEnabled = AutoRunToggle.IsOn;
        RaiseChanged();
    }

    private void Repair_Click(object sender, RoutedEventArgs e) => CheckitHost.Send("autorun:repair");

    private void OpenFolder_Click(object sender, RoutedEventArgs e) =>
        Process.Start(new ProcessStartInfo("explorer.exe", $"\"{CheckitHost.ConfigDir}\"") { UseShellExecute = true });

    private void Advanced_Click(object sender, RoutedEventArgs e) => SetAdvancedVisible(AdvancedPanel.Visibility != Visibility.Visible);

    private void IntervalDefault_Click(object sender, RoutedEventArgs e) => IntervalValue.Value = 1000;
}
