using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace CheckIT.Settings.Pages;

/// <summary>
/// Network &amp; usage: the monitored connections ([general] show_all_interface, connections_hide), the daily usage
/// history (history_traffic.dat, [usage] last_import_*) with its import, and the network ring full scale (shown only;
/// it is edited on Rings &amp; layout).
/// </summary>
public sealed partial class NetworkPage : Page, ISettingsPage
{
    private IniFile? _ini;
    private bool _loading;
    private bool _imported;                                 // an import ran in this session: Save keeps its [usage] keys
    private readonly List<string> _hidden = new();          // [general] connections_hide (adapter descriptions)

    public event EventHandler? Changed;

    public NetworkPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(ConnEmptyText, ConnScroller, ConnWarning);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
        // The rings page may have changed the full scale (applied) meanwhile
        Loaded += (s, e) => UpdateNetScale();
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_SHOW_ALL_CONNECTION_CHECK", "Show all network connections"), "RowConnections"),
        (Loc.T("TXT_SELECT_CONNECTIONS_BUTTON", "Select the connection to monitor..."), "RowConnections"),
        (Loc.T("TXT_SETTINGS_USAGE_HISTORY", "Usage history"), "RowHistory"),
        (Loc.T("TXT_SETTINGS_IMPORT_TM", "Import usage history..."), "RowHistory"),
        (Loc.T("TXT_SETTINGS_OPEN_DATA_DIR", "Open data folder"), "RowHistory"),
        (Loc.T("TXT_SETTINGS_NET_FULL_SCALE", "Network ring full scale"), "RowNetScale"),
        (Loc.T("TXT_SETTINGS_TRACK_APP_USAGE", "Track usage per app"), "RowAppUsage"),
        (Loc.T("TXT_SETTINGS_WL_BLUETOOTH", "Bluetooth tab"), "RowWlBluetooth"),
        (Loc.T("TXT_SETTINGS_WL_WIFI", "Wi-Fi tab"), "RowWlWifi"),
        (Loc.T("TXT_SETTINGS_WL_LAN", "Devices tab"), "RowWlLan"),
    };

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_NETWORK", "Network & usage");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_NETWORK_DESC", PageDesc.Text);
        HdrConnections.Text = Loc.T("TXT_SETTINGS_NET_CONNECTIONS", HdrConnections.Text);
        HdrHistory.Text = Loc.T("TXT_SETTINGS_USAGE_HISTORY", HdrHistory.Text);
        HdrNetScale.Text = Loc.T("TXT_SETTINGS_NET_FULL_SCALE", HdrNetScale.Text);

        ShowAllCheck.Content = Loc.T("TXT_SHOW_ALL_CONNECTION_CHECK", "Show all network connections");
        // The ini text carries a stray '=' and doubled quotes: in the= ""Select Network Connections"" list
        var tip = Loc.T("IDS_SHOW_ALL_INFO_TIP", "Lists every network adapter under Connection in the right-click menu, virtual ones too.").Replace("= \"\"", " \"").Replace("\"\"", "\"");
        if (tip.Length > 0)
            ToolTipService.SetToolTip(ShowAllCheck, tip);
        SelectConnButton.Content = Loc.T("TXT_SELECT_CONNECTIONS_BUTTON", "Select the connection to monitor...");
        ImportNote.Text = Loc.T("TXT_WUI_USAGE_IMPORT_NOTE", ImportNote.Text);
        ImportButton.Content = Loc.T("TXT_SETTINGS_IMPORT_TM", "Import usage history...");
        OpenDataButton.Content = Loc.T("TXT_SETTINGS_OPEN_DATA_DIR", "Open data folder");
        OpenRingsButton.Content = Loc.T("TXT_SETTINGS_OPEN_RINGS", "Change in Readings");
        RowAppUsage.Header = Loc.T("TXT_SETTINGS_TRACK_APP_USAGE", "Track usage per app");
        RowAppUsage.Description = Loc.T("TXT_SETTINGS_TRACK_APP_USAGE_DESC", (string)RowAppUsage.Description);
        HdrWireless.Text = Loc.T("TXT_SETTINGS_WIRELESS", HdrWireless.Text);
        RowWlBluetooth.Header = Loc.T("TXT_SETTINGS_WL_BLUETOOTH", (string)RowWlBluetooth.Header);
        RowWlBluetooth.Description = Loc.T("TXT_SETTINGS_WL_BLUETOOTH_DESC", (string)RowWlBluetooth.Description);
        RowWlWifi.Header = Loc.T("TXT_SETTINGS_WL_WIFI", (string)RowWlWifi.Header);
        RowWlWifi.Description = Loc.T("TXT_SETTINGS_WL_WIFI_DESC", (string)RowWlWifi.Description);
        RowWlLan.Header = Loc.T("TXT_SETTINGS_WL_LAN", (string)RowWlLan.Header);
        RowWlLan.Description = Loc.T("TXT_SETTINGS_WL_LAN_DESC", (string)RowWlLan.Description);
        ToolTipService.SetToolTip(OpenDataButton, CheckitHost.ConfigDir);

        ConnDialog.Title = Loc.T("TXT_TITLE_SELECTION_CONNECTION", "Select the connection to monitor");
        ConnEmptyText.Text = Loc.T("TXT_WUI_CONNECTIONS_UNAVAILABLE", ConnEmptyText.Text);
        ConnWarning.Text = Loc.T("IDS_SELECT_AT_LEASE_ONE_WARNING", ConnWarning.Text);
        ImportDialog.Title = Loc.T("IDS_USAGE_IMPORT_TITLE", "Import usage history");
        ImportDialogNote.Text = ImportNote.Text;
        ImportMergeNote.Text = Loc.T("TXT_WUI_USAGE_IMPORT_MERGE", ImportMergeNote.Text);
        ImportDialog.PrimaryButtonText = Loc.T("TXT_WUI_IMPORT", "Import");
        ImportDialog.CloseButtonText = Loc.T("TXT_CANCEL", "Cancel");
        ImportBrowseButton.Content = Loc.T("TXT_BROWSE_BUTTON", "Browse...");
    }

    public void Load(IniFile ini)
    {
        _loading = true;
        _ini = ini;
        ShowAllCheck.IsChecked = ini.GetBool("general", "show_all_interface", false);
        _hidden.Clear();
        _hidden.AddRange(SplitList(ini.Get("general", "connections_hide", "")));
        SelectConnButton.IsEnabled = ShowAllCheck.IsChecked != true;
        AppUsageToggle.IsOn = ini.GetBool("network", "track_app_usage", true);
        WlBluetoothToggle.IsOn = ini.GetBool("wireless", "bluetooth", true);
        WlWifiToggle.IsOn = ini.GetBool("wireless", "wifi", true);
        WlLanToggle.IsOn = ini.GetBool("wireless", "lan_devices", true);
        UpdateHistorySummary(ini);
        UpdateNetScale();
        _loading = false;
    }

    public void Save(IniFile ini)
    {
        ini.Set("general", "show_all_interface", ShowAllCheck.IsChecked == true);
        ini.Set("general", "connections_hide", MergeList(_hidden));
        ini.Set("network", "track_app_usage", AppUsageToggle.IsOn);
        ini.Set("wireless", "bluetooth", WlBluetoothToggle.IsOn);
        ini.Set("wireless", "wifi", WlWifiToggle.IsOn);
        ini.Set("wireless", "lan_devices", WlLanToggle.IsOn);

        // CheckIT wrote [usage] last_import_* to config.ini during the import; the window's copy of the file is older,
        // so carry them over instead of writing the old values back
        if (_imported)
        {
            var fresh = new IniFile(CheckitHost.ConfigPath);
            foreach (var key in new[] { "last_import_date", "last_import_days", "last_import_added", "last_import_updated", "import_offered" })
            {
                var v = fresh.Get("usage", key, "");
                if (v.Length > 0)
                    ini.Set("usage", key, v);
            }
        }
    }

    // ---- [general] connections_hide: CIniHelper string list, "a","b" (no escaping) ----

    private static List<string> SplitList(string value)
    {
        var list = new List<string>();
        value = value.Trim();
        if (value.Length < 2 || value[0] != '"' || value[^1] != '"')
            return list;
        foreach (var item in value[1..^1].Split("\",\""))
            if (item.Length > 0 && !list.Contains(item))
                list.Add(item);
        return list;
    }

    private static string MergeList(IEnumerable<string> items) => string.Join(",", items.Select(i => $"\"{i}\""));

    // ---- Usage history ----

    private void UpdateHistorySummary(IniFile ini)
    {
        var (days, todayFromFile) = ReadHistoryFile(Path.Combine(CheckitHost.ConfigDir, "history_traffic.dat"));
        ulong today = todayFromFile;
        // The running CheckIT's live counter, when it wrote one (settings_context.ini [usage] today_bytes)
        if (NetLogHelpers.ReadContext() is IniFile ctx && ulong.TryParse(ctx.Get("usage", "today_bytes", ""), out var live))
            today = live;

        string summary = Loc.Clean(Loc.T("TXT_SETTINGS_HISTORY_SUMMARY", "<%1%> days of daily traffic are recorded. Today: <%2%>."),
            days.ToString(CultureInfo.InvariantCulture), NetLogHelpers.DataSize(today));
        string last = LastImportText(ini);
        if (last.Length > 0)
            summary += " " + last;
        HistorySummary.Text = summary;
    }

    private static string LastImportText(IniFile ini)
    {
        string date = NetLogHelpers.IniString(ini, "usage", "last_import_date", "");
        if (date.Length == 0)
            return "";
        return Loc.Clean(Loc.T("TXT_SETTINGS_LAST_IMPORT", "Last import: <%1%>, <%2%> days (<%3%> added, <%4%> updated)."),
            date, ini.GetInt("usage", "last_import_days", 0).ToString(CultureInfo.InvariantCulture),
            ini.GetInt("usage", "last_import_added", 0).ToString(CultureInfo.InvariantCulture),
            ini.GetInt("usage", "last_import_updated", 0).ToString(CultureInfo.InvariantCulture));
    }

    /// <summary>history_traffic.dat: 'lines: "N"', then "YYYY/MM/DD up/down" (kB) or "YYYY/MM/DD total"; today first.</summary>
    private static (int Days, ulong TodayBytes) ReadHistoryFile(string path)
    {
        try
        {
            if (!File.Exists(path))
                return (0, 0);
            using var reader = new StreamReader(path);
            int days = 0;
            var first = reader.ReadLine() ?? "";
            int idx = first.IndexOf("lines:", StringComparison.Ordinal);
            if (idx >= 0)
            {
                var digits = new string(first[(idx + 6)..].Where(char.IsDigit).ToArray());
                int.TryParse(digits, out days);
            }
            ulong today = 0;
            var record = (reader.ReadLine() ?? "").Trim().Split(' ', 2);
            if (record.Length == 2 && record[0] == DateTime.Now.ToString("yyyy/MM/dd", CultureInfo.InvariantCulture))
            {
                foreach (var part in record[1].Split('/'))
                    if (ulong.TryParse(part, out var kb))
                        today += kb * 1024;
            }
            return (days, today);
        }
        catch (Exception)
        {
            return (0, 0);
        }
    }

    // ---- Network ring full scale ([task_bar] net_ring_full_scale, bytes/s, 0 = the link speed) ----

    private void UpdateNetScale()
    {
        if (_ini == null)
            return;
        ulong.TryParse(_ini.Get("task_bar", "net_ring_full_scale", "0"), out var scale);
        RowNetScale.Header = scale == 0
            ? Loc.T("TXT_SETTINGS_NET_SCALE_AUTO", "Current full scale: automatic (link speed)")
            : Loc.Clean(Loc.T("TXT_SETTINGS_NET_SCALE_VALUE", "Current full scale: <%1%>"), NetLogHelpers.DataSize(scale) + "/s");
    }

    // ---- Events ----

    private void RaiseChanged()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void AppUsage_Toggled(object sender, RoutedEventArgs e) => RaiseChanged();

    private void Wireless_Toggled(object sender, RoutedEventArgs e) => RaiseChanged();

    private void ShowAll_Click(object sender, RoutedEventArgs e)
    {
        SelectConnButton.IsEnabled = ShowAllCheck.IsChecked != true;
        RaiseChanged();
    }

    private void OpenData_Click(object sender, RoutedEventArgs e) => NetLogHelpers.OpenInExplorer(CheckitHost.ConfigDir);

    private void OpenRings_Click(object sender, RoutedEventArgs e) => NetLogHelpers.GoToPage(this, "rings");

    /// <summary>The connection list: one check box per adapter (settings_context.ini [connections]); unchecked = hidden.</summary>
    private async void SelectConnections_Click(object sender, RoutedEventArgs e)
    {
        var all = NetLogHelpers.ReadContextList("connections");
        ConnList.Children.Clear();
        var checks = new List<CheckBox>();
        foreach (var name in all)
        {
            var cb = new CheckBox { Content = name, IsChecked = !_hidden.Contains(name), MinWidth = 0 };
            cb.Click += (s, a) => UpdateConnOk(checks);
            checks.Add(cb);
            ConnList.Children.Add(cb);
        }
        bool empty = all.Count == 0;
        ConnEmptyText.Visibility = empty ? Visibility.Visible : Visibility.Collapsed;
        ConnScroller.Visibility = empty ? Visibility.Collapsed : Visibility.Visible;
        ConnDialog.PrimaryButtonText = empty ? "" : Loc.T("TXT_OK", "OK");
        ConnDialog.CloseButtonText = empty ? Loc.T("TXT_OK", "OK") : Loc.T("TXT_CANCEL", "Cancel");
        ConnDialog.DefaultButton = empty ? ContentDialogButton.Close : ContentDialogButton.Primary;
        UpdateConnOk(checks);
        if (empty)
            ConnWarning.Visibility = Visibility.Collapsed;

        if (await ConnDialog.ShowAsync() != ContentDialogResult.Primary || empty)
            return;
        // Entries of adapters not present now stay as they were (StringSet::SetStrContained only for listed ones)
        bool changed = false;
        for (int i = 0; i < all.Count; i++)
        {
            bool hide = checks[i].IsChecked != true;
            if (hide && !_hidden.Contains(all[i])) { _hidden.Add(all[i]); changed = true; }
            else if (!hide && _hidden.Remove(all[i])) changed = true;
        }
        if (changed)
            RaiseChanged();
    }

    private void UpdateConnOk(List<CheckBox> checks)
    {
        bool any = checks.Any(c => c.IsChecked == true);
        ConnDialog.IsPrimaryButtonEnabled = any;
        ConnWarning.Visibility = any ? Visibility.Collapsed : Visibility.Visible;
    }

    // ---- Import: the running CheckIT merges a history_traffic.dat into its history ----

    private async void Import_Click(object sender, RoutedEventArgs e)
    {
        ImportInfo.IsOpen = false;
        ImportPathBox.Text = FindHistoryCandidates().FirstOrDefault() ?? "";
        UpdateImportOk();
        if (await ImportDialog.ShowAsync() != ContentDialogResult.Primary)
            return;
        var path = Path.GetFullPath(ImportPathBox.Text.Trim().Trim('"'));

        if (!NetLogHelpers.IsCheckitRunning())
        {
            ShowImportInfo(InfoBarSeverity.Warning, Loc.T("TXT_WUI_IMPORT_NOT_RUNNING", "CheckIT is not running. Start CheckIT, then import the usage history."));
            return;
        }
        bool ok = await Task.Run(() => CheckitHost.Send("usage:import|" + path));
        if (!ok)
        {
            ShowImportInfo(InfoBarSeverity.Error, Loc.Clean(Loc.T("TXT_WUI_IMPORT_FAILED", "The usage history could not be imported from <%1%>."), path));
            return;
        }
        _imported = true;
        var fresh = new IniFile(CheckitHost.ConfigPath);
        UpdateHistorySummary(fresh);
        var last = LastImportText(fresh);
        ShowImportInfo(InfoBarSeverity.Success, last.Length > 0 ? last : Loc.T("TXT_WUI_IMPORT_DONE", "The usage history was imported."));
    }

    private void UpdateImportOk() => ImportDialog.IsPrimaryButtonEnabled = File.Exists(ImportPathBox.Text.Trim().Trim('"'));

    private void ImportPath_TextChanged(object sender, TextChangedEventArgs e) => UpdateImportOk();

    private async void ImportBrowse_Click(object sender, RoutedEventArgs e)
    {
        var file = await PickHistoryFile();
        if (file != null)
            ImportPathBox.Text = file;
    }
    private void ShowImportInfo(InfoBarSeverity severity, string message)
    {
        ImportInfo.Severity = severity;
        ImportInfo.Message = message;
        ImportInfo.IsOpen = true;
    }

    private static async Task<string?> PickHistoryFile()
    {
        var picker = new Windows.Storage.Pickers.FileOpenPicker
        {
            SuggestedStartLocation = Windows.Storage.Pickers.PickerLocationId.ComputerFolder,
            ViewMode = Windows.Storage.Pickers.PickerViewMode.List,
        };
        picker.FileTypeFilter.Add(".dat");
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(picker, NetLogHelpers.WindowHandle());
        try
        {
            var file = await picker.PickSingleFileAsync();
            return file?.Path;
        }
        catch (Exception)
        {
            return null;
        }
    }

    /// <summary>
    /// Existing usage histories on this PC, as CUsageHistory::FindTrafficMonitorHistoryFiles finds them (the other
    /// monitor's AppData folder, a running copy's folder, its start-up entry). Only local files; never shown as a name.
    /// </summary>
    private static IEnumerable<string> FindHistoryCandidates()
    {
        const string exe = "TrafficMonitor";
        var folders = new List<string>
        {
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), exe),
        };
        try
        {
            foreach (var p in Process.GetProcessesByName(exe))
            {
                try
                {
                    if (p.MainModule?.FileName is string f)
                        folders.Add(Path.GetDirectoryName(f)!);
                }
                catch (Exception) { }
                finally { p.Dispose(); }
            }
        }
        catch (Exception) { }
        foreach (var root in new[] { Microsoft.Win32.Registry.CurrentUser, Microsoft.Win32.Registry.LocalMachine })
        {
            try
            {
                using var key = root.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run");
                if (key == null)
                    continue;
                foreach (var name in key.GetValueNames())
                {
                    if (key.GetValue(name) is string cmd && cmd.Contains(exe + ".exe", StringComparison.OrdinalIgnoreCase))
                    {
                        var file = cmd.Trim();
                        file = file.StartsWith('"') ? file[1..file.IndexOf('"', 1)] : file.Split(' ')[0];
                        if (Path.GetDirectoryName(file) is string dir)
                            folders.Add(dir);
                    }
                }
            }
            catch (Exception) { }
        }
        return folders.Select(f => Path.Combine(f, "history_traffic.dat"))
                      .Where(File.Exists)
                      .Distinct(StringComparer.OrdinalIgnoreCase);
    }
}
