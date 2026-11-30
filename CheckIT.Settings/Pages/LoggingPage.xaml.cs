using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace CheckIT.Settings.Pages;

/// <summary>
/// Logging: the readings logger's [logging] keys (ReadingsLog.h / LoggingSettingsDlg.h): enabled, interval_s (1..3600),
/// max_days (0..3650), columns ("all" or a comma separated list of column keys), folder ("" = &lt;config folder&gt;\logs).
/// </summary>
public sealed partial class LoggingPage : Page, ISettingsPage
{
    private const int IntervalMin = 1, IntervalMax = 3600, MaxDaysMin = 0, MaxDaysMax = 3650;

    // CReadingsLogger::AllColumns, in order; texts TXT_LOG_COL_<KEY>
    private static readonly (string Key, string Text)[] Columns =
    {
        ("up", "Upload speed"), ("down", "Download speed"), ("today_up", "Sent today"), ("today_down", "Received today"),
        ("cpu", "CPU usage"), ("cpu_clock", "CPU clock"), ("cpu_temp", "CPU temperature"),
        ("gpu", "GPU usage"), ("gpu_temp", "GPU temperature"),
        ("ram", "Memory usage"), ("ram_used", "Memory in use"), ("ram_temp", "Memory temperature"),
        ("disk", "Disk usage"), ("disk_temp", "Disk temperature"), ("board_temp", "Board temperature"),
        ("fans", "Fan speeds"),
    };

    private readonly List<(string Key, CheckBox Box)> _columnChecks = new();
    private bool _loading;

    public event EventHandler? Changed;

    public LoggingPage()
    {
        InitializeComponent();
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        foreach (var (key, text) in Columns)
        {
            var box = new CheckBox { Content = Loc.T("TXT_LOG_COL_" + key.ToUpperInvariant(), text), MinWidth = 0 };
            box.Click += OnChanged;
            // Three columns, filled row by row (Figma: 186 apart, rows 30 apart)
            int i = _columnChecks.Count;
            if (i % 3 == 0)
                ColumnGrid.RowDefinitions.Add(new RowDefinition { Height = new GridLength(30) });
            Grid.SetRow(box, i / 3);
            Grid.SetColumn(box, i % 3);
            _columnChecks.Add((key, box));
            ColumnGrid.Children.Add(box);
        }
        Localize();
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_SETTINGS_LOG_ENABLE", "Write the readings to log files"), "RowLogEnable"),
        (Loc.T("TXT_SETTINGS_LOG_INTERVAL", "Interval").TrimEnd(':', ' '), "RowLogInterval"),
        (Loc.T("TXT_SETTINGS_LOG_KEEP", "Keep logs for").TrimEnd(':', ' '), "RowLogKeep"),
        (Loc.T("TXT_SETTINGS_LOG_COLUMNS", "Columns"), "RowLogColumns"),
        (Loc.T("TXT_SETTINGS_LOG_FOLDER_TITLE", "Folder"), "RowLogFolder"),
    };

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_LOGGING", "Logging");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_LOGGING_DESC", PageDesc.Text);
        HdrLogging.Text = Loc.T("TXT_SETTINGS_LOGGING_CARD", HdrLogging.Text);
        HdrColumns.Text = Loc.T("TXT_SETTINGS_LOG_COLUMNS_CARD", HdrColumns.Text);
        HdrFolder.Text = Loc.T("TXT_SETTINGS_LOG_FOLDER_CARD", HdrFolder.Text);

        foreach (var (text, anchor) in SearchEntries())
            if (FindName(anchor) is SettingsCard card)
                card.Header = text;
        RowLogEnable.Description = Loc.T("TXT_SETTINGS_LOG_ENABLE_DESC", (string)RowLogEnable.Description);
        ColumnsDesc.Text = Loc.T("TXT_SETTINGS_LOG_COLUMNS_DESC", ColumnsDesc.Text);
        SecondsText.Text = Loc.T("TXT_SETTINGS_SECONDS", "seconds");
        DaysText.Text = Loc.T("TXT_SETTINGS_DAYS", "days");
        BrowseButton.Content = Loc.T("TXT_BROWSE_BUTTON", "Browse...");
        OpenFolderButton.Content = Loc.T("TXT_SETTINGS_OPEN_FOLDER", "Open folder");
        UseDefaultButton.Content = Loc.T("TXT_SETTINGS_USE_DEFAULT", "Use default");
        EnableToggle.Header = (string)RowLogEnable.Header;
        AutomationName(IntervalValue, (string)RowLogInterval.Header);
        AutomationName(KeepValue, (string)RowLogKeep.Header);
        AutomationName(FolderBox, (string)RowLogFolder.Header);
    }

    private static void AutomationName(DependencyObject o, string name) =>
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(o, name);

    /// <summary>CLoggingSettings::GetDefaultFolder: &lt;config folder&gt;\logs (follows portable / AppData).</summary>
    private static string DefaultFolder => Path.Combine(CheckitHost.ConfigDir, "logs");

    public void Load(IniFile ini)
    {
        _loading = true;
        EnableToggle.IsOn = ini.GetBool("logging", "enabled", false);
        IntervalValue.Value = Math.Clamp(ini.GetInt("logging", "interval_s", 5), IntervalMin, IntervalMax);
        KeepValue.Value = Math.Clamp(ini.GetInt("logging", "max_days", 30), MaxDaysMin, MaxDaysMax);

        var columns = NetLogHelpers.IniString(ini, "logging", "columns", "all").Trim();
        bool all = columns.Length == 0 || columns == "all";
        var set = new HashSet<string>(columns.Split(',').Select(c => c.Trim()));
        foreach (var (key, box) in _columnChecks)
            box.IsChecked = all || set.Contains(key);

        var folder = NetLogHelpers.IniString(ini, "logging", "folder", "").Trim();
        FolderBox.PlaceholderText = DefaultFolder;
        FolderBox.Text = folder.Length == 0 ? DefaultFolder : folder;
        UpdateFileInfo();
        UpdateEnabled();
        _loading = false;
    }

    public void Save(IniFile ini)
    {
        ini.Set("logging", "enabled", EnableToggle.IsOn);
        ini.Set("logging", "interval_s", Math.Clamp(NetLogHelpers.Num(IntervalValue, 5), IntervalMin, IntervalMax));
        ini.Set("logging", "max_days", Math.Clamp(NetLogHelpers.Num(KeepValue, 30), MaxDaysMin, MaxDaysMax));

        // Every column checked (or none): "all", so new columns are logged too
        var checkedKeys = _columnChecks.Where(c => c.Box.IsChecked == true).Select(c => c.Key).ToList();
        ini.Set("logging", "columns", checkedKeys.Count == 0 || checkedKeys.Count == _columnChecks.Count ? "all" : string.Join(",", checkedKeys));

        // The default folder is stored as "" so that it follows the config folder (portable / AppData)
        ini.Set("logging", "folder", NetLogHelpers.IniQuote(StoredFolder()));
    }

    private string StoredFolder()
    {
        var folder = FolderBox.Text.Trim();
        return folder.Equals(DefaultFolder, StringComparison.OrdinalIgnoreCase) || folder.Equals(DefaultFolder + "\\", StringComparison.OrdinalIgnoreCase)
            ? "" : folder;
    }

    private string ResolvedFolder()
    {
        var folder = StoredFolder();
        return folder.Length == 0 ? DefaultFolder : folder;
    }

    /// <summary>"Today's file: CheckIT-YYYY-MM-DD[-N].csv (size)" (ReadingsLog.h: one file per day, -2, -3... when the columns change).</summary>
    private void UpdateFileInfo()
    {
        string text = Loc.T("TXT_SETTINGS_LOG_FILE_NONE", "No log file has been written today.");
        try
        {
            var folder = ResolvedFolder();
            if (Directory.Exists(folder))
            {
                string stem = "CheckIT-" + DateTime.Now.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture);
                FileInfo? current = null;
                var first = new FileInfo(Path.Combine(folder, stem + ".csv"));
                if (first.Exists)
                    current = first;
                for (int n = 2; n < 1000; n++)
                {
                    var next = new FileInfo(Path.Combine(folder, $"{stem}-{n}.csv"));
                    if (!next.Exists)
                        break;
                    current = next;
                }
                if (current != null)
                    text = Loc.Clean(Loc.T("TXT_SETTINGS_LOG_FILE", "Today's file: <%1%> (<%2%>)"), current.Name, NetLogHelpers.DataSize((ulong)current.Length));
            }
        }
        catch (Exception) { }
        FileInfoText.Text = text;
    }

    private void UpdateEnabled()
    {
        // As the MFC page: only the number boxes follow the switch
        IntervalValue.IsEnabled = KeepValue.IsEnabled = EnableToggle.IsOn;
    }

    private void RaiseChanged()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void OnChanged(object sender, RoutedEventArgs e) => RaiseChanged();

    private void OnNumberChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => RaiseChanged();

    private void OnEnableToggled(object sender, RoutedEventArgs e)
    {
        UpdateEnabled();
        RaiseChanged();
    }

    private void Folder_TextChanged(object sender, TextChangedEventArgs e)
    {
        FolderInfo.IsOpen = false;
        RaiseChanged();
    }

    private async void Browse_Click(object sender, RoutedEventArgs e)
    {
        var picker = new Windows.Storage.Pickers.FolderPicker
        {
            SuggestedStartLocation = Windows.Storage.Pickers.PickerLocationId.ComputerFolder,
            ViewMode = Windows.Storage.Pickers.PickerViewMode.List,
        };
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(picker, NetLogHelpers.WindowHandle());
        try
        {
            var folder = await picker.PickSingleFolderAsync();
            if (folder != null)
            {
                FolderBox.Text = folder.Path;
                UpdateFileInfo();
            }
        }
        catch (Exception) { }
    }

    private void OpenFolder_Click(object sender, RoutedEventArgs e)
    {
        // The folder is created by the logger; open it only when it exists
        var folder = ResolvedFolder();
        if (Directory.Exists(folder))
            NetLogHelpers.OpenInExplorer(folder);
        else
        {
            FolderInfo.Message = Loc.T("TXT_SETTINGS_LOG_FOLDER_MISSING", "The log folder does not exist yet. It is created when the first log file is written.");
            FolderInfo.IsOpen = true;
        }
    }

    private void Default_Click(object sender, RoutedEventArgs e)
    {
        FolderBox.Text = DefaultFolder;
        UpdateFileInfo();
    }
}
