using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Rectangle = Microsoft.UI.Xaml.Shapes.Rectangle;

namespace CheckIT.Settings.Pages;

/// <summary>
/// "Floating window" (MFC CMainWndSettingsDlg). The behaviour settings are in config.ini [config]; the font, the text
/// colours and the labels belong to the current skin ([skin_&lt;name&gt;], see FloatingPage.Skin.cs).
/// </summary>
public sealed partial class FloatingPage : Page, ISettingsPage
{
    private const int ActionSpecificApp = 5;        // DoubleClickAction::SEPCIFIC_APP

    private bool _loading;
    private FloatingSkin _skin = new();
    private List<FloatingItem> _pluginItems = new();
    private FloatingLook _look = new();             // what the page shows
    private FloatingLook _lookAtLoad = new();       // what config.ini holds (or the skin's own values)
    private bool _lookStored;                       // config.ini has a [skin_<name>] section
    private string _exePath = "";
    private bool _settingPicker;

    public event EventHandler? Changed;

    public FloatingPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(RowExePath, ClassicSkinPanel, SkinModesPanel, SkinEmpty);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
        SingleColorPicker.ColorChanged += SingleColorPicker_ColorChanged;
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_WUI_SKIN", "Skin"), "RowSkin"),
        (Loc.T("TXT_WUI_SKIN_AUTO", "Switch skins with Windows light and dark mode"), "RowSkinAuto"),
        (Loc.T("TXT_WUI_SKIN_LIGHT", "Skin in light mode"), "RowSkinLight"),
        (Loc.T("TXT_WUI_SKIN_DARK", "Skin in dark mode"), "RowSkinDark"),
        (Loc.T("TXT_FONT", "Font").TrimEnd(':', ' '), "RowFont"),
        (Loc.T("TXT_TEXT_COLOR", "Text color").TrimEnd(':', ' '), "RowTextColor"),
        (Loc.T("TXT_SPECIFY_EACH_ITEM_COLOR_CHECK", "Use a different color for each item"), "RowTextColor"),
        (Loc.T("TXT_ROW_LOOK_DEFAULTS", "Default font and colors"), "RowLookDefaults"),
        (Loc.T("TXT_ROW_LABELS", "Labels"), "RowLabels"),
        (Loc.T("TXT_MEMORY_DISPLAY_MODE", "Show memory as").TrimEnd(':', ' '), "RowMemory"),
        (Loc.T("TXT_SWITCH_UP_DOWN_CHECK", "Swap upload and download"), "RowSwap"),
        (Loc.T("TXT_SHOW_TOOL_TIP_CHK", "Show a tooltip on hover"), "RowToolTip"),
        (Loc.T("TXT_NETSPEED_UNIT", "Network speed in").TrimEnd(':', ' '), "RowUnitByte"),
        (Loc.T("TXT_UNIT_SELECTION", "Speed unit").TrimEnd(':', ' '), "RowSpeedUnit"),
        (Loc.T("TXT_SPEED_SHORT_MODE_CHECK", "Short speed values"), "RowShortMode"),
        (Loc.T("TXT_SEPARATE_VALUE_UNIT_CHECK", "Space between value and unit"), "RowSeparate"),
        (Loc.T("TXT_HIDE_UNIT_CHECK", "Hide the speed unit"), "RowHideUnit"),
        (Loc.T("TXT_HIDE_PERCENTAGE_CHECK", "Hide the % sign"), "RowHidePercent"),
        (Loc.T("TXT_ALWAYS_ON_TOP_CHECK", "Always on top"), "RowAlwaysOnTop"),
        (Loc.T("TXT_LOCK_WINDOW_POS_CHECK", "Lock its position"), "RowLockPos"),
        (Loc.T("TXT_MOUSE_PENETRATE_CHECK", "Let mouse clicks pass through"), "RowClickThrough"),
        (Loc.T("TXT_ALOW_OUT_OF_BORDER_CHECK", "Allow moving it partly off screen"), "RowOutOfBorder"),
        (Loc.T("TXT_FULLSCREEN_HIDE_CHECK", "Hide it while an app runs full screen"), "RowFullscreenHide"),
        (Loc.T("TXT_DOUBLE_CLICK_ACTION", "Double-click action").TrimEnd(':', ' '), "RowDoubleClick"),
    };

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_FLOATING", "Floating window");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_FLOATING_DESC", PageDesc.Text);
        SkinHeader.Text = Loc.T("TXT_WUI_SKIN", "Skin");
        SkinDescription.Text = Loc.T("TXT_WUI_SKIN_DESC", SkinDescription.Text);
        SkinFolderButton.Content = Loc.T("TXT_WUI_SKIN_OPEN_FOLDER", "Open skins folder");
        SkinEmpty.Text = Loc.T("TXT_WUI_SKIN_NO_PREVIEWS", SkinEmpty.Text);
        ClassicSkinHeader.Text = Loc.T("TXT_WUI_SKIN_MORE", "More skins");
        RowSkinAuto.Description = Loc.T("TXT_WUI_SKIN_AUTO_DESC", (string)RowSkinAuto.Description);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(SkinGallery, SkinHeader.Text);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(ClassicSkinGallery, ClassicSkinHeader.Text);
        HdrText.Text = Loc.T("TXT_ROW_CARD_TEXT_COLORS", HdrText.Text);
        HdrItems.Text = Loc.T("TXT_ROW_CARD_ITEMS", HdrItems.Text);
        HdrUnits.Text = Loc.T("TXT_UNIT_SETTINGS", HdrUnits.Text);
        HdrWindow.Text = Loc.T("TXT_SETTINGS_CARD_WINDOW", HdrWindow.Text);

        var seen = new HashSet<string>();
        foreach (var (text, anchor) in SearchEntries())
            if (seen.Add(anchor) && FindName(anchor) is SettingsCard card)
                card.Header = text;
        RowExePath.Header = Loc.T("TXT_EXE_PATH_STATIC", "Program to open").TrimEnd(':', ' ');

        RowLookDefaults.Description = Loc.T("TXT_ROW_LOOK_DEFAULTS_DESC", (string)RowLookDefaults.Description);
        RowLabels.Description = Loc.T("TXT_ROW_LABELS_DESC", (string)RowLabels.Description);
        RowShortMode.Description = Loc.T("TXT_ROW_SHORT_MODE_DESC", (string)RowShortMode.Description);
        RowClickThrough.Description = Loc.T("TXT_ROW_CLICK_THROUGH_DESC", (string)RowClickThrough.Description);

        FontSizeLabel.Text = Loc.T("TXT_FONT_SIZE", "Size").TrimEnd(':', ' ');
        ChooseFontButton.Content = Loc.T("TXT_SET_FONT_BUTTON", "Choose font…");
        EachColorCheck.Content = Loc.T("TXT_SPECIFY_EACH_ITEM_COLOR_CHECK", "Use a different color for each item");
        RestoreButton.Content = Loc.T("TXT_RESOTRE_SKIN_DEFAULT_BUTTON", "Restore");
        EditLabelsButton.Content = Loc.T("TXT_DISPLAY_TEXT_SETTING_BUTTON", "Edit labels…");
        ByteRadio.Content = Loc.T("TXT_UNIT_BYTE_RADIO", "Bytes (B)");
        BitRadio.Content = Loc.T("TXT_UNIT_BIT_RADIO", "Bits (b)");
        BrowseButton.Content = Loc.T("TXT_BROWSE_BUTTON", "Browse...");
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(ColorButton, (string)RowTextColor.Header);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(FontSizeBox, FontSizeLabel.Text);

        MemoryCombo.Items.Add(Loc.T("IDS_USAGE_PERCENTAGE", "Usage"));
        MemoryCombo.Items.Add(Loc.T("IDS_MEMORY_USED", "Memory used"));
        MemoryCombo.Items.Add(Loc.T("IDS_MEMORY_AVAILABLE", "Memory available"));

        DoubleClickCombo.Items.Add(Loc.T("IDS_OPEN_CONNECTION_DETIAL", "Open connection details"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_OPEN_HISTORICAL_TRAFFIC", "Open usage history"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_SHOW_HIDE_MORE_INFO", "Show or hide more details"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_OPEN_OPTION_SETTINGS", "Open settings"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_OPEN_TASK_MANAGER", "Open Task Manager"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_SPECIFIC_APP", "Open a program"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_CHANGE_SKIN", "Change skin"));
        DoubleClickCombo.Items.Add(Loc.T("IDS_NONE", "None"));

        foreach (var t in new[] { SwapToggle, ToolTipToggle, ShortModeToggle, SeparateToggle, HideUnitToggle, HidePercentToggle,
                                  AlwaysOnTopToggle, LockPosToggle, ClickThroughToggle, OutOfBorderToggle, FullscreenHideToggle,
                                  SkinAutoToggle })
        {
            if (t.Parent is SettingsCard card && card.Header is string header)
                t.Header = header;
        }
    }

    public void Load(IniFile ini)
    {
        _loading = true;

        // ---- per-skin font, colours and labels ----
        IniFile? context = null;
        var contextPath = Path.Combine(CheckitHost.ConfigDir, "settings_context.ini");
        if (File.Exists(contextPath))
            context = new IniFile(contextPath);
        _pluginItems = ReadPluginItems(context);
        _skin = FloatingSkin.Load(Path.Combine(CheckitHost.AppDir, "skins"), FloatingSkin.CurrentSkinName(ini, context), _pluginItems);
        var stored = _skin.Stored(ini, _pluginItems);
        _lookStored = stored != null;
        _look = stored ?? _skin.Defaults();
        _lookAtLoad = _look.Clone();
        _otherSkins.Clear();
        _iniForSkins = ini;
        ShowLook();

        // A skin without labels: no label editing and no swapping (MFC m_text_disable)
        RowLabels.IsEnabled = !_skin.NoLabel;
        SetToggleRowEnabled(RowSwap, SwapToggle, !_skin.NoLabel);

        LoadSkinGallery(ini);

        // ---- [config] ----
        MemoryCombo.SelectedIndex = Math.Clamp(ini.GetInt("config", "memory_display", 0), 0, 2);
        SwapToggle.IsOn = !_skin.NoLabel && ini.GetBool("config", "swap_up_down", false);
        ToolTipToggle.IsOn = ini.GetBool("config", "show_tool_tip", true);

        bool unitByte = ini.GetBool("config", "unit_byte", true);
        ByteRadio.IsChecked = unitByte;
        BitRadio.IsChecked = !unitByte;
        FillSpeedUnitCombo(unitByte, Math.Clamp(ini.GetInt("config", "speed_unit", 0), 0, 2));
        ShortModeToggle.IsOn = ini.GetBool("config", "speed_short_mode", false);
        SeparateToggle.IsOn = ini.GetBool("config", "separate_value_unit_with_space", true);
        HideUnitToggle.IsOn = ini.GetBool("config", "hide_unit", false);
        HidePercentToggle.IsOn = ini.GetBool("config", "hide_percent", false);
        UpdateHideUnitState();

        AlwaysOnTopToggle.IsOn = ini.GetBool("config", "always_on_top", true);
        LockPosToggle.IsOn = ini.GetBool("config", "lock_window_pos", false);
        ClickThroughToggle.IsOn = ini.GetBool("config", "mouse_penetrate", false);
        OutOfBorderToggle.IsOn = ini.GetBool("config", "alow_out_of_border", false);
        FullscreenHideToggle.IsOn = ini.GetBool("config", "hide_main_wnd_when_fullscreen", true);
        DoubleClickCombo.SelectedIndex = Math.Clamp(ini.GetInt("config", "double_click_action", 0), 0, DoubleClickCombo.Items.Count - 1);
        _exePath = FloatingSkin.Unquote(ini.Get("config", "double_click_exe",
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.System), "Taskmgr.exe")));
        ExePathText.Text = _exePath;
        UpdateExePathRow();

        _loading = false;
    }

    public void Save(IniFile ini)
    {
        ini.Set("config", "memory_display", Math.Max(0, MemoryCombo.SelectedIndex));
        ini.Set("config", "swap_up_down", SwapToggle.IsOn && !_skin.NoLabel);
        ini.Set("config", "show_tool_tip", ToolTipToggle.IsOn);
        ini.Set("config", "unit_byte", ByteRadio.IsChecked == true);
        int unit = Math.Max(0, SpeedUnitCombo.SelectedIndex);
        ini.Set("config", "speed_unit", unit);
        ini.Set("config", "speed_short_mode", ShortModeToggle.IsOn);
        ini.Set("config", "separate_value_unit_with_space", SeparateToggle.IsOn);
        ini.Set("config", "hide_unit", unit != 0 && HideUnitToggle.IsOn);
        ini.Set("config", "hide_percent", HidePercentToggle.IsOn);
        ini.Set("config", "always_on_top", AlwaysOnTopToggle.IsOn);
        ini.Set("config", "lock_window_pos", LockPosToggle.IsOn);
        ini.Set("config", "mouse_penetrate", ClickThroughToggle.IsOn);
        ini.Set("config", "alow_out_of_border", OutOfBorderToggle.IsOn ? 1 : 0);     // CheckIT writes this one with WriteInt
        ini.Set("config", "hide_main_wnd_when_fullscreen", FullscreenHideToggle.IsOn);
        ini.Set("config", "double_click_action", Math.Max(0, DoubleClickCombo.SelectedIndex));
        ini.Set("config", "double_click_exe", FloatingSkin.Quote(_exePath));

        // The skin's section is written once something in it changed (CheckIT writes it for the current skin on OK)
        if (_skin.Found && (!_look.SameAs(_lookAtLoad) || (_lookStored && !_look.ExtraColors.SequenceEqual(_lookAtLoad.ExtraColors))))
        {
            _skin.Save(ini, _look);
            _lookAtLoad = _look.Clone();
            _lookStored = true;
        }
        // ... and the sections of skins edited earlier in this session, before another skin was chosen
        foreach (var other in _otherSkins.Values)
        {
            if (other.Skin.Found && !other.Look.SameAs(other.AtLoad))
            {
                other.Skin.Save(ini, other.Look);
                other.AtLoad = other.Look.Clone();
                other.Stored = true;
            }
        }

        SaveSkinChoice(ini);
    }

    // ---- settings_context.ini [plugin_items]: item = id|name|label, in CheckIT's plugin item order ----
    private static List<FloatingItem> ReadPluginItems(IniFile? context)
    {
        var list = new List<FloatingItem>();
        if (context == null)
            return list;
        int count = context.GetInt("plugin_items", "count", 0);
        for (int i = 0; i < count; i++)
        {
            var parts = context.Get("plugin_items", $"item{i}", "").Split('|');
            if (parts[0].Length == 0)
                continue;
            list.Add(new FloatingItem
            {
                PluginId = parts[0],
                PluginName = parts.Length > 1 ? parts[1] : parts[0],
                PluginLabel = parts.Length > 2 ? parts[2] : "",
                PluginIndex = i,
            });
        }
        return list;
    }

    // ---- font, colours ----
    private void ShowLook()
    {
        bool was = _loading;
        _loading = true;
        RowFont.Description = _look.Font.Name.Length > 0 ? _look.Font.Name : Loc.T("TXT_ROW_FONT_DEFAULT", "Default font");
        FontSizeBox.Value = _look.Font.Size;
        EachColorCheck.IsChecked = _look.EachItemColor;
        DrawSwatch();
        _loading = was;
    }

    private void DrawSwatch()
    {
        ColorSwatch.Children.Clear();
        ColorSwatch.ColumnDefinitions.Clear();
        if (_look.Colors.Count == 0)
            return;
        int n = _look.EachItemColor ? Math.Min(_look.Colors.Count, 16) : 1;
        for (int i = 0; i < n; i++)
        {
            ColorSwatch.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            var r = new Rectangle { Fill = new SolidColorBrush(ToColor(_look.Colors[i])) };
            Grid.SetColumn(r, i);
            ColorSwatch.Children.Add(r);
        }
    }

    internal static Windows.UI.Color ToColor(int colorref) =>
        Windows.UI.Color.FromArgb(255, (byte)(colorref & 0xFF), (byte)((colorref >> 8) & 0xFF), (byte)((colorref >> 16) & 0xFF));

    internal static int ToColorRef(Windows.UI.Color c) => c.R | (c.G << 8) | (c.B << 16);

    private void LookChanged()
    {
        ShowLook();
        RaiseChanged();
    }

    private void FontSize_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (_loading)
            return;
        if (double.IsNaN(sender.Value))
        {
            sender.Value = _look.Font.Size;
            return;
        }
        int size = Math.Clamp((int)Math.Round(sender.Value), 5, 72);
        if (size != _look.Font.Size)
        {
            _look.Font.Size = size;
            RaiseChanged();
        }
    }

    private async void ChooseFont_Click(object sender, RoutedEventArgs e)
    {
        var font = await ShowFontDialogAsync(_look.Font);
        if (font != null && !font.SameAs(_look.Font))
        {
            _look.Font = font;
            LookChanged();
        }
    }

    private void EachColor_Click(object sender, RoutedEventArgs e)
    {
        _look.EachItemColor = EachColorCheck.IsChecked == true;
        DrawSwatch();
        RaiseChanged();
    }

    private async void ColorButton_Click(object sender, RoutedEventArgs e)
    {
        if (_look.Colors.Count == 0)
            return;
        if (_look.EachItemColor)
        {
            var colors = await ShowItemColorsDialogAsync();
            if (colors != null && !colors.SequenceEqual(_look.Colors))
            {
                _look.Colors = colors;
                LookChanged();
            }
        }
        else
        {
            _settingPicker = true;
            SingleColorPicker.Color = ToColor(_look.Colors[0]);
            _settingPicker = false;
            FlyoutBase.ShowAttachedFlyout(ColorButton);
        }
    }

    private void SingleColorPicker_ColorChanged(ColorPicker sender, ColorChangedEventArgs args)
    {
        if (_settingPicker || _look.Colors.Count == 0)
            return;
        int c = ToColorRef(args.NewColor);
        if (c != _look.Colors[0])
        {
            _look.Colors[0] = c;      // MFC: only the first colour changes when all items share one
            DrawSwatch();
            RaiseChanged();
        }
    }

    private void ColorFlyout_Closed(object sender, object e) => ColorButton.Focus(FocusState.Programmatic);

    private void Restore_Click(object sender, RoutedEventArgs e)
    {
        // MFC OnBnClickedResotreSkinDefaultButton: font, colours and "each item" come back from the skin; labels stay
        var d = _skin.Defaults();
        _look.Font = d.Font;
        _look.Colors = d.Colors;
        _look.EachItemColor = d.EachItemColor;
        LookChanged();
    }

    private async void EditLabels_Click(object sender, RoutedEventArgs e)
    {
        var labels = await ShowLabelsDialogAsync();
        if (labels != null)
        {
            _look.Labels = labels;
            RaiseChanged();
        }
    }

    // ---- units ----
    private void FillSpeedUnitCombo(bool unitByte, int selected)
    {
        bool was = _loading;
        _loading = true;
        string fixedAs = Loc.T("IDS_FIXED_AS", "Fixed as");
        SpeedUnitCombo.Items.Clear();
        SpeedUnitCombo.Items.Add(Loc.T("IDS_AUTO", "Auto"));
        SpeedUnitCombo.Items.Add(fixedAs + (unitByte ? " KB/s" : " Kb/s"));
        SpeedUnitCombo.Items.Add(fixedAs + (unitByte ? " MB/s" : " Mb/s"));
        SpeedUnitCombo.SelectedIndex = selected;
        _loading = was;
    }

    private void Unit_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        FillSpeedUnitCombo(ByteRadio.IsChecked == true, Math.Max(0, SpeedUnitCombo.SelectedIndex));
        RaiseChanged();
    }

    private void SpeedUnit_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateHideUnitState();
        RaiseChanged();
    }

    /// <summary>MFC: with the automatic unit, the unit cannot be hidden.</summary>
    private void UpdateHideUnitState()
    {
        bool auto = SpeedUnitCombo.SelectedIndex <= 0;
        if (auto)
            HideUnitToggle.IsOn = false;
        SetToggleRowEnabled(RowHideUnit, HideUnitToggle, !auto);
    }

    /// <summary>Disables a row; the toggle's On/Off text is dimmed like the disabled header (RowToggle does not do it itself).</summary>
    private static void SetToggleRowEnabled(SettingsCard card, Controls.RowToggle toggle, bool enabled)
    {
        card.IsEnabled = enabled;
        if (toggle.Children.Count > 0 && toggle.Children[0] is TextBlock state)
            state.Opacity = enabled ? 1.0 : 0.38;      // TextFillColorDisabled is ~38 % of the primary text in both themes
    }

    // ---- double-click ----
    private void DoubleClick_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        UpdateExePathRow();
        RaiseChanged();
    }

    private void UpdateExePathRow() =>
        RowExePath.Visibility = DoubleClickCombo.SelectedIndex == ActionSpecificApp ? Visibility.Visible : Visibility.Collapsed;

    private async void Browse_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            var picker = new Windows.Storage.Pickers.FileOpenPicker();
            if (App.Window != null)
                WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(App.Window));
            picker.FileTypeFilter.Add(".exe");
            picker.FileTypeFilter.Add(".bat");
            picker.SuggestedStartLocation = Windows.Storage.Pickers.PickerLocationId.ComputerFolder;
            var file = await picker.PickSingleFileAsync();
            if (file != null && file.Path != _exePath)
            {
                _exePath = file.Path;
                ExePathText.Text = _exePath;
                RaiseChanged();
            }
        }
        catch
        {
        }
    }

    // ---- common ----
    private void RaiseChanged()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    private void OnToggled(object sender, RoutedEventArgs e) => RaiseChanged();

    private void OnSelectionChanged(object sender, SelectionChangedEventArgs e) => RaiseChanged();
}
