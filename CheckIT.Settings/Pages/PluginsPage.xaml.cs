using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;

namespace CheckIT.Settings.Pages;

/// <summary>
/// "Plugins": the plugins in CheckIT's plugins folder (name, version, status, file), enable/disable per plugin
/// (config.ini [config] plugin_disabled, a comma-separated list of DLL file names, exactly as CheckIT stores it),
/// plugin details and options, the plugin manager and the plugins folder.
/// </summary>
public sealed partial class PluginsPage : Page, ISettingsPage, IPageAction
{
    // Load state as CheckIT reports it in settings_context.ini [plugins] (3rd field); Unknown: no context file
    private enum PluginState { Disabled, Loaded, Failed, VersionTooLow, Unknown }

    private sealed class PluginEntry
    {
        public string Name = "";
        public string File = "";
        public PluginState State;
        public string Version = "";
        public string Author = "";
        public string Description = "";
        public CheckBox? Box;
    }

    private readonly List<PluginEntry> _plugins = new();
    private HashSet<string> _disabled = new(StringComparer.Ordinal);       // what the page shows
    private HashSet<string> _disabledSaved = new(StringComparer.Ordinal);  // what config.ini holds
    private HashSet<string> _disabledAtStart = new(StringComparer.Ordinal); // what the running CheckIT loaded with
    private bool _loading;

    public event EventHandler? Changed;

    public PluginsPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(PluginInfoBar);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
    }

    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_SETTINGS_PLUGINS_CARD", "Installed plugins"), "HdrInstalled"),
        (Loc.T("IDS_PLUGIN_INFO", "Plugin details"), "DetailsButton"),
        (Loc.T("TXT_WUI_PLUGIN_OPTIONS_SEARCH", "Plugin options"), "OptionsButton"),
        (Loc.T("TXT_SETTINGS_OPEN_PLUGIN_DIR", "Open plugins folder"), "FolderButton"),
    };

    /// <summary>"plugin:&lt;file name&gt;": that plugin is selected and its details open.</summary>
    public void RunAction(string action)
    {
        if (!action.StartsWith("plugin:", StringComparison.OrdinalIgnoreCase))
            return;
        var file = action[7..].Trim().Trim('"');
        var p = _plugins.FirstOrDefault(x => x.File.Equals(file, StringComparison.OrdinalIgnoreCase))
             ?? _plugins.FirstOrDefault(x => Path.GetFileNameWithoutExtension(x.File).Equals(Path.GetFileNameWithoutExtension(file), StringComparison.OrdinalIgnoreCase));
        if (p == null)
            return;
        var row = PluginList.Items.OfType<FrameworkElement>().FirstOrDefault(r => r.Tag == p);
        if (row != null)
        {
            PluginList.SelectedItem = row;
            PluginList.ScrollIntoView(row);
        }
        ShowDetails(p);
    }

    private static string PluginsDir => Path.Combine(CheckitHost.AppDir, "plugins");

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_PLUGINS", "Plugins");
        PageDesc.Text = Loc.T("TXT_WUI_PAGE_PLUGINS_DESC", PageDesc.Text);
        HdrInstalled.Text = Loc.T("TXT_SETTINGS_PLUGINS_CARD", HdrInstalled.Text);
        ColName.Text = Loc.T("TXT_SETTINGS_PLUGIN_COL_NAME", "Name");
        ColVersion.Text = Loc.T("TXT_SETTINGS_PLUGIN_COL_VERSION", "Version");
        ColStatus.Text = Loc.T("TXT_SETTINGS_PLUGIN_COL_STATUS", "Status");
        ColFile.Text = Loc.T("TXT_SETTINGS_PLUGIN_COL_FILE", "File");
        DetailsButton.Content = Loc.T("TXT_PLUGIN_DETAIL", "Details...");
        OptionsButton.Content = Loc.T("TXT_PLUGIN_OPTIONS", "Options...");
        EmptyText.Text = Loc.T("TXT_WUI_PLUGINS_EMPTY_HINT", "Copy plugin DLL files into the plugins folder, then restart CheckIT.");
        FolderButton.Content = Loc.T("TXT_SETTINGS_OPEN_PLUGIN_DIR", "Open plugins folder");
        NoteText.Text = Loc.T("TXT_SETTINGS_PLUGINS_NOTE", NoteText.Text);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(PluginList, HdrInstalled.Text);
    }

    public void Load(IniFile ini)
    {
        _loading = true;
        _disabledSaved = ParseSet(ini.Get("config", "plugin_disabled", ""));
        _disabled = new HashSet<string>(_disabledSaved, StringComparer.Ordinal);
        _disabledAtStart = new HashSet<string>(_disabledSaved, StringComparer.Ordinal);

        _plugins.Clear();
        bool known = ReadContext(_plugins);
        if (!known)
            ScanPluginsFolder(_plugins);
        FillList();
        SummaryText.Text = Summary(known);
        _loading = false;
    }

    public void Save(IniFile ini)
    {
        if (_disabled.SetEquals(_disabledSaved))
            return;     // untouched: leave the key as CheckIT wrote it
        ini.Set("config", "plugin_disabled", SetToString(_disabled));
        _disabledSaved = new HashSet<string>(_disabled, StringComparer.Ordinal);
    }

    // ---- Plugin list ----

    /// <summary>settings_context.ini [plugins]: count = N, itemI = name|file name|state|version|author|description.
    /// state: 0 disabled, 1 loaded, 2 failed to load, 3 plugin version not supported. False when CheckIT did not write it.</summary>
    private static bool ReadContext(List<PluginEntry> list)
    {
        var path = Path.Combine(CheckitHost.ConfigDir, "settings_context.ini");
        if (!File.Exists(path))
            return false;
        var ctx = new IniFile(path);
        var countText = ctx.Get("plugins", "count", "");
        if (!int.TryParse(countText, out int count))
            return false;
        for (int i = 0; i < count; i++)
        {
            var v = ctx.Get("plugins", $"item{i}", "");
            if (v.Length == 0)
                continue;
            var f = v.Split('|', 6);    // the description is last, so a '|' inside it stays in it
            string Field(int n) => n < f.Length ? f[n].Trim() : "";
            var file = Field(1);
            if (file.Length == 0)
                continue;
            list.Add(new PluginEntry
            {
                File = file,
                Name = Field(0).Length > 0 ? Field(0) : file,
                State = Field(2) switch { "0" => PluginState.Disabled, "1" => PluginState.Loaded, "3" => PluginState.VersionTooLow, _ => PluginState.Failed },
                Version = Field(3),
                Author = Field(4),
                Description = Field(5),
            });
        }
        return true;
    }

    /// <summary>Without the context file: the DLLs in the plugins folder, as CheckIT finds them (load state unknown).</summary>
    private static void ScanPluginsFolder(List<PluginEntry> list)
    {
        try
        {
            if (!Directory.Exists(PluginsDir))
                return;
            foreach (var file in Directory.GetFiles(PluginsDir, "*.dll").Select(Path.GetFileName).OrderBy(n => n, StringComparer.CurrentCultureIgnoreCase))
                list.Add(new PluginEntry { File = file!, Name = Path.GetFileNameWithoutExtension(file!), State = PluginState.Unknown });
        }
        catch (Exception)
        {
            // an unreadable folder shows as "no plugins"
        }
    }

    private string Summary(bool known)
    {
        if (_plugins.Count == 0)
            return Loc.T("TXT_SETTINGS_PLUGINS_NONE", "No plugins are installed.");
        if (!known)
            return Loc.Clean(Loc.T("TXT_WUI_PLUGINS_STATE_UNKNOWN", "Plugins: <%1%>. Whether they loaded is shown when CheckIT is running."),
                _plugins.Count.ToString());
        int loaded = _plugins.Count(p => p.State == PluginState.Loaded);
        int disabled = _plugins.Count(p => p.State == PluginState.Disabled);
        int failed = _plugins.Count - loaded - disabled;
        return Loc.Clean(Loc.T("TXT_SETTINGS_PLUGINS_SUMMARY", "Plugins: <%1%> (loaded: <%2%>, disabled: <%3%>, failed: <%4%>)"),
            _plugins.Count.ToString(), loaded.ToString(), disabled.ToString(), failed.ToString());
    }

    private void FillList()
    {
        PluginList.Items.Clear();
        foreach (var p in _plugins)
            PluginList.Items.Add(BuildRow(p));
        EmptyText.Visibility = _plugins.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        UpdateButtons();
    }

    private void UpdateButtons()
    {
        var p = SelectedEntry;
        DetailsButton.IsEnabled = p != null;
        OptionsButton.IsEnabled = p is { State: PluginState.Loaded };
    }

    private void PluginList_SelectionChanged(object sender, SelectionChangedEventArgs e) => UpdateButtons();

    private void Details_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedEntry is { } p)
            ShowDetails(p);
    }

    private void Options_Click(object sender, RoutedEventArgs e)
    {
        if (SelectedEntry is { } p)
            ShowOptions(p);
    }

    private Grid BuildRow(PluginEntry p)
    {
        var row = new Grid { Tag = p, MinHeight = 34 };
        foreach (var w in new[] { 200.0, 90.0, 120.0 })
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(w) });
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

        row.Children.Add(Cell(p.Name, 0));
        row.Children.Add(Cell(p.Version, 1));
        var box = new CheckBox
        {
            MinWidth = 0,
            Padding = new Thickness(6, 7, 0, 0),
            VerticalAlignment = VerticalAlignment.Center,
            IsChecked = !_disabled.Contains(p.File),
        };
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(box, p.Name);
        box.Click += (s, e) => SetEnabled(p, box.IsChecked == true);
        Grid.SetColumn(box, 2);
        row.Children.Add(box);
        p.Box = box;
        UpdateStatusText(p);
        row.Children.Add(Cell(p.File, 3));

        var tip = p.Description.Length > 0 ? $"{p.Name}\n{p.Description}" : p.Name;
        ToolTipService.SetToolTip(row, tip);
        row.ContextFlyout = BuildMenu(p);
        return row;
    }

    private static TextBlock Cell(string text, int column)
    {
        var t = new TextBlock { Text = text, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis, Margin = new Thickness(0, 0, 8, 0) };
        Grid.SetColumn(t, column);
        return t;
    }

    private MenuFlyout BuildMenu(PluginEntry p)
    {
        var menu = new MenuFlyout();
        var details = new MenuFlyoutItem { Text = Loc.T("TXT_PLUGIN_DETAIL", "Details...") };
        details.Click += (s, e) => ShowDetails(p);
        var options = new MenuFlyoutItem { Text = Loc.T("TXT_PLUGIN_OPTIONS", "Options..."), IsEnabled = p.State == PluginState.Loaded };
        options.Click += (s, e) => ShowOptions(p);
        var disable = new ToggleMenuFlyoutItem { Text = Loc.T("TXT_PLUGIN_DISABLE", "Disabled") };
        disable.Click += (s, e) => SetEnabled(p, !disable.IsChecked);
        menu.Opening += (s, e) => disable.IsChecked = _disabled.Contains(p.File);
        menu.Items.Add(details);
        menu.Items.Add(options);
        menu.Items.Add(new MenuFlyoutSeparator());
        menu.Items.Add(disable);
        return menu;
    }

    private string StatusText(PluginEntry p, bool enabled) => p.State switch
    {
        PluginState.Loaded => Loc.T("IDS_PLUGIN_LOAD_SUCCEED", "Loaded"),
        PluginState.Disabled => Loc.T("IDS_DISABLED", "Disabled"),
        PluginState.VersionTooLow => Loc.T("IDS_PLUGIN_VERSION_NOT_SUPPORT", "This plugin is too old for this version of CheckIT."),
        PluginState.Failed => Loc.T("TXT_SETTINGS_PLUGIN_FAILED", "Failed to load"),
        _ => enabled ? Loc.T("TXT_WUI_PLUGIN_ENABLED", "Enabled") : Loc.T("IDS_DISABLED", "Disabled"),
    };

    private void UpdateStatusText(PluginEntry p)
    {
        if (p.Box == null)
            return;
        bool enabled = !_disabled.Contains(p.File);
        p.Box.IsChecked = enabled;
        // The status is what the running CheckIT loaded; the box is what it loads next time
        var text = StatusText(p, enabled);
        p.Box.Content = new TextBlock { Text = text, TextTrimming = TextTrimming.CharacterEllipsis };
        ToolTipService.SetToolTip(p.Box, text);
    }

    private void SetEnabled(PluginEntry p, bool enabled)
    {
        if (enabled)
            _disabled.Remove(p.File);
        else
            _disabled.Add(p.File);
        UpdateStatusText(p);
        if (!_disabled.SetEquals(_disabledAtStart))
            ShowInfo(Loc.T("IDS_RESTART_TO_APPLY_CHANGE_INFO", "Restart CheckIT to apply this change."), InfoBarSeverity.Informational);
        else if (PluginInfoBar.IsOpen)
            PluginInfoBar.IsOpen = false;
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void ShowInfo(string message, InfoBarSeverity severity)
    {
        PluginInfoBar.Message = message;
        PluginInfoBar.Severity = severity;
        PluginInfoBar.Visibility = Visibility.Visible;
        PluginInfoBar.IsOpen = true;
    }

    private void PluginInfoBar_Closed(InfoBar sender, InfoBarClosedEventArgs args) => sender.Visibility = Visibility.Collapsed;

    // ---- Details, options, plugin manager, folder ----

    private PluginEntry? SelectedEntry => (PluginList.SelectedItem as FrameworkElement)?.Tag as PluginEntry;

    private void PluginList_DoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        var p = (e.OriginalSource as FrameworkElement) is { } fe ? FindEntry(fe) : null;
        p ??= SelectedEntry;
        if (p != null && e.OriginalSource is not CheckBox)
            ShowDetails(p);
    }

    private static PluginEntry? FindEntry(DependencyObject? d)
    {
        for (; d != null; d = Microsoft.UI.Xaml.Media.VisualTreeHelper.GetParent(d))
            if (d is FrameworkElement { Tag: PluginEntry p })
                return p;
        return null;
    }

    private async void ShowDetails(PluginEntry p)
    {
        var grid = new Grid { ColumnSpacing = 16, RowSpacing = 8, MinWidth = 360 };
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        var rows = new (string Label, string Value)[]
        {
            (Loc.T("IDS_NAME", "Name"), p.Name),
            (Loc.T("IDS_DESCRIPTION", "Description"), p.Description),
            (Loc.T("IDS_FILE_NAME", "File name"), p.File),
            (Loc.T("IDS_VERSION", "Version"), p.Version),
            (Loc.T("IDS_AUTHOR", "Author"), p.Author),
            (Loc.T("IDS_STATUS", "Status"), StatusText(p, !_disabled.Contains(p.File))),
        };
        int r = 0;
        foreach (var (label, value) in rows)
        {
            if (value.Length == 0)
                continue;
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var l = new TextBlock { Text = label, Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["CheckitSecondaryTextBrush"] };
            var v = new TextBlock { Text = value, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true };
            Grid.SetRow(l, r);
            Grid.SetRow(v, r);
            Grid.SetColumn(v, 1);
            grid.Children.Add(l);
            grid.Children.Add(v);
            r++;
        }
        var dialog = new ContentDialog
        {
            XamlRoot = XamlRoot,
            Style = (Style)Application.Current.Resources["DefaultContentDialogStyle"],
            RequestedTheme = ActualTheme,
            Title = Loc.T("IDS_PLUGIN_INFO", "Plugin details"),
            Content = grid,
            CloseButtonText = Loc.T("TXT_CLOSE", "Close"),
            DefaultButton = ContentDialogButton.Close,
        };
        if (p.State == PluginState.Loaded)
            dialog.PrimaryButtonText = Loc.T("TXT_PLUGIN_OPTIONS", "Options...");
        if (await dialog.ShowAsync() == ContentDialogResult.Primary)
            ShowOptions(p);
    }

    private void ShowOptions(PluginEntry p)
    {
        // The plugin's own options dialog belongs to the running CheckIT (the plugin draws it)
        if (!CheckitHost.Send("plugin_options:" + p.File))
            ShowInfo(Loc.T("TXT_WUI_CHECKIT_NOT_RUNNING", "CheckIT is not running. Start it and try again."), InfoBarSeverity.Warning);
    }

    private void Folder_Click(object sender, RoutedEventArgs e)
    {
        var dir = PluginsDir;
        try
        {
            Directory.CreateDirectory(dir);     // where plugins are installed; it may not exist yet (as CheckIT does)
        }
        catch (Exception)
        {
            if (!Directory.Exists(dir))
                dir = CheckitHost.AppDir;
        }
        Process.Start(new ProcessStartInfo("explorer.exe", $"\"{dir}\"") { UseShellExecute = true });
    }

    // ---- plugin_disabled: "a.dll,b.dll" (CheckIT's StringSet; a value with outer spaces is quoted) ----

    private static HashSet<string> ParseSet(string value)
    {
        if (value.Length > 0 && (value[0] == '"' || value[0] == '$'))
            value = value[1..];
        if (value.Length > 0 && (value[^1] == '"' || value[^1] == '$'))
            value = value[..^1];
        return new HashSet<string>(value.Split(',').Where(s => s.Length > 0), StringComparer.Ordinal);
    }

    private static string SetToString(HashSet<string> set)
    {
        var s = string.Join(",", set.OrderBy(x => x, StringComparer.Ordinal));     // std::set<std::wstring> order
        return s.Length > 0 && (s[0] == ' ' || s[^1] == ' ') ? $"\"{s}\"" : s;
    }
}
