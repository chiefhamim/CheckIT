using System;
using System.Collections.Generic;
using System.Linq;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Pages;

/// <summary>
/// Taskbar window settings ([task_bar] of config.ini; colour presets in [taskbar_default_style]; plugin labels in
/// [plugin_display_str_taskbar_window]). Port of CTaskBarSettingsDlg and the dialogs it opens.
/// </summary>
public sealed partial class TaskbarPage : Page, ISettingsPage
{
    private const string S = "task_bar";
    private const int DoubleClickSpecificApp = 5;

    private bool _loading;
    private bool _refillingUnits;
    private IniFile? _ini;

    // Display items (built-in + plugin items of the running CheckIT)
    private List<TaskbarData.Item> _items = new();
    private int _hardwareMonitorItem;

    // Colours (decimal COLORREF as stored)
    private List<(int Label, int Value)> _textColors = new();
    private int _backColor, _transparentColor, _statusBarColor;
    private bool _transparentKeyIsBack;         // Windows 11 / light taskbar: transparent when transparent colour == background
    private bool _styleModified;                // a colour was picked (m_style_modified)
    private string _savedStyle = "";            // colours as last saved, for the auto-save to the preset
    private bool _autoSaveToPresetStored;       // auto_save_taskbar_color_settings_to_preset as stored (theApp value)

    // Font
    private string _fontName = "";
    private bool _fontBold, _fontItalic, _fontUnderline, _fontStrikeOut;

    // Items, order and labels
    private int _displayItemMask;
    private int _displayItemMaskLoaded;
    private SortedSet<string> _pluginDisplayItems = new(StringComparer.Ordinal);
    private List<int> _itemOrder = new();
    private readonly Dictionary<int, string> _labels = new();

    // "Colors per mode" and the presets
    private int _darkPreset, _lightPreset;
    private bool _autoSaveToPreset;
    private TaskbarData.Preset[] _presets = Array.Empty<TaskbarData.Preset>();
    private readonly HashSet<int> _modifiedPresets = new();

    // Windows 11 taskbar dialog
    private bool _snap, _avoidOverlap;
    private int _offsetTop, _offsetLeft, _widgetsWidth;

    private bool _win11Taskbar;

    public event EventHandler? Changed;

    public TaskbarPage()
    {
        InitializeComponent();
        CheckIT.Settings.Controls.Motion.AnimateVisibility(AdvancedPanel, RowExePath, RowLaptopItems);
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
        if (App.Args.Contains("--advanced"))
            SetAdvancedVisible(true);
    }

    /// <summary>Row titles for the settings search, with the element to scroll to.</summary>
    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_TASKBAR_STYLE", "Style"), "RowStyle"),
        (Loc.T("TXT_TASKBAR_MODE", "Taskbar mode"), "RowLaptopMode"),
        (Loc.T("TXT_LAPTOP_MODE_SEARCH", "Laptop mode"), "RowLaptopMode"),
        (Loc.T("TXT_FONT", "Font").TrimEnd(':', '：'), "RowFont"),
        (Loc.T("TXT_TEXT_COLOR", "Text color"), "RowTextColor"),
        (Loc.T("TXT_BACKGROUND_COLOR", "Background color"), "RowBackColor"),
        (Loc.T("TXT_AUTO_ADAPT_LIGHT_THEME", "Follow Windows light and dark mode"), "RowAutoAdapt"),
        (Loc.T("TXT_ROW_PRESETS", "Color presets"), "RowPresets"),
        (Loc.T("TXT_ROW_ITEMS", "Items shown"), "RowItems"),
        (Loc.T("TXT_ROW_LABELS", "Labels"), "RowLabels"),
        (Loc.T("TXT_MEMORY_DISPLAY_MODE", "Show memory as"), "RowMemory"),
        (Loc.T("TXT_HORIZONTAL_ARRANGE", "Show the items in one line"), "RowHorizontal"),
        (Loc.T("TXT_SHOW_TOOL_TIP_CHK", "Show a tooltip on hover"), "RowToolTip"),
        (Loc.T("TXT_ITEM_SPACING", "Space between items"), "RowItemSpace"),
        (Loc.T("TXT_VERTICAL_MARGIN", "Vertical margin"), "RowVerticalMargin"),
        (Loc.T("TXT_NETSPEED_UNIT", "Network speed in"), "RowNetUnit"),
        (Loc.T("TXT_UNIT_SELECTION", "Speed unit"), "RowSpeedUnit"),
        (Loc.T("TXT_SPEED_SHORT_MODE_CHECK", "Short speed values"), "RowShortMode"),
        (Loc.T("TXT_SEPARATE_VALUE_UNIT_CHECK", "Space between value and unit"), "RowSeparateUnit"),
        (Loc.T("TXT_VALUE_RIGHT_ALIGN", "Align values to the right"), "RowRightAlign"),
        (Loc.T("TXT_HIDE_UNIT_CHECK", "Hide the speed unit"), "RowHideUnit"),
        (Loc.T("TXT_HIDE_PERCENTAGE_CHECK", "Hide the % sign"), "RowHidePercent"),
        (Loc.T("TXT_DISPLAY_TO_SHOW_TASKBAR_WND", "Show on display"), "RowDisplay"),
        (Loc.T("TXT_TASKBAR_WND_ON_LEFT", "Place it at the left end of the taskbar"), "RowOnLeft"),
        (Loc.T("TXT_ROW_WIN11", "Windows 11 taskbar"), "RowWin11"),
        (Loc.T("TXT_CLICK_DETAILS", "Open the details when I click a reading"), "RowClickDetails"),
        (Loc.T("TXT_DOUBLE_CLICK_ACTION", "Double-click action"), "RowDoubleClick"),
        (Loc.T("TXT_EXE_PATH_STATIC", "Program to open"), "RowExePath"),
        (Loc.T("TXT_SHOW_RESOURCE_USAGE_GRAPH", "Show a usage graph behind the values"), "RowStatusBar"),
        (Loc.T("TXT_SHOW_NET_SPEED_GRAPH", "Include the network speed"), "RowNetFigure"),
        (Loc.T("TXT_NET_SPEED_GRAPH_MAX_VALUE", "Network graph full scale"), "RowNetFigureMax"),
        (Loc.T("TXT_SHOW_NET_SPARKLINE", "Show a network sparkline"), "RowSparkline"),
        (Loc.T("TXT_GRAPH_DISPLAY_MODE", "Graph style"), "RowGraphMode"),
        (Loc.T("TXT_USAGE_GRAPH_COLOR", "Graph color"), "RowGraphColor"),
        (Loc.T("TXT_SHOW_DASHED_BOX", "Draw a dashed frame around graphs"), "RowDashedBox"),
        (Loc.T("TXT_ROW_RENDERER", "Drawing engine"), "RowRenderer"),
        (Loc.T("TXT_ENABLE_COLOR_EMOJI", "Color emoji in labels"), "RowColorEmoji"),
        (Loc.T("TXT_NET_SPEED_DATA_WIDTH", "Speed field width"), "RowDigits"),
    };

    public void BringIntoView(string anchor)
    {
        if (FindName(anchor) is FrameworkElement el)
        {
            if (AdvancedPanel.Visibility != Visibility.Visible && (el == RowRenderer || el == RowColorEmoji || el == RowDigits))
                SetAdvancedVisible(true);
            el.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.1, AnimationDesired = true });
        }
    }

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_TASKBAR", "Taskbar");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_TASKBAR_DESC", PageDesc.Text);
        HdrColors.Text = Loc.T("TXT_ROW_CARD_TEXT_COLORS", HdrColors.Text);
        HdrItems.Text = Loc.T("TXT_ROW_CARD_ITEMS", HdrItems.Text);
        HdrUnits.Text = Loc.T("TXT_UNIT_SETTINGS", HdrUnits.Text);
        HdrPosition.Text = Loc.T("TXT_TASKBAR_WINDOW", HdrPosition.Text);
        HdrGraph.Text = Loc.T("TXT_RESOURCE_USAGE_GRAPH", HdrGraph.Text);
        HdrAdvanced.Text = Loc.T("TXT_ADVANCED", HdrAdvanced.Text);

        foreach (var (text, anchor) in SearchEntries())
            if (FindName(anchor) is SettingsCard card)
                card.Header = text;
        RowLaptopMode.Header = Loc.T("TXT_TASKBAR_MODE", "Taskbar mode");
        RowLaptopMode.Description = Loc.T("TXT_ROW_TASKBAR_MODE_DESC", (string)RowLaptopMode.Description);
        DesktopModeRadio.Content = Loc.T("TXT_MODE_DESKTOP", "Desktop");
        LaptopModeRadio.Content = Loc.T("TXT_MODE_LAPTOP", "Laptop");
        LaptopItemsHeader.Text = Loc.T("TXT_LAPTOP_ITEMS_HEADER", LaptopItemsHeader.Text);
        LaptopItemsDesc.Text = Loc.T("TXT_LAPTOP_ITEMS_DESC", LaptopItemsDesc.Text);
        LaptopCpuCheck.Content = Loc.T("IDS_FLY_DEV_CPU", "CPU");
        LaptopGpuCheck.Content = Loc.T("IDS_FLY_DEV_GPU", "GPU");
        LaptopRamCheck.Content = Loc.T("TXT_LAPTOP_RAM", "Memory");
        LaptopBoardCheck.Content = Loc.T("TXT_LAPTOP_BOARD", "Mainboard");
        LaptopNetCheck.Content = Loc.T("TXT_LAPTOP_NET_SPEED", "Network speed");
        StyleHeader.Text = Loc.T("TXT_TASKBAR_STYLE", "Style");
        StyleDescription.Text = Loc.T("TXT_ROW_TASKBAR_STYLE_DESC", StyleDescription.Text);
        RowAutoAdapt.Description = Loc.T("TXT_ROW_AUTO_ADAPT_DESC", (string)RowAutoAdapt.Description);
        RowPresets.Description = Loc.T("TXT_ROW_PRESETS_DESC", (string)RowPresets.Description);
        RowItems.Description = Loc.T("TXT_ROW_ITEMS_DESC", (string)RowItems.Description);
        RowLabels.Description = Loc.T("TXT_ROW_LABELS_DESC", (string)RowLabels.Description);
        RowHorizontal.Description = Loc.T("TXT_ROW_HORIZONTAL_DESC", (string)RowHorizontal.Description);
        RowShortMode.Description = Loc.T("TXT_ROW_SHORT_MODE_DESC", (string)RowShortMode.Description);
        RowWin11.Description = Loc.T("TXT_ROW_WIN11_DESC", (string)RowWin11.Description);
        RowClickDetails.Description = Loc.T("TXT_ROW_CLICK_DETAILS_DESC", (string)RowClickDetails.Description);
        RowStatusBar.Description = Loc.T("TXT_ROW_USAGE_GRAPH_DESC", (string)RowStatusBar.Description);
        RowRenderer.Description = Loc.T("TXT_RENDERING_SETTINGS_NOTE", (string)RowRenderer.Description);
        RowDigits.Description = Loc.T("TXT_ROW_DATA_WIDTH_DESC", (string)RowDigits.Description);
        RowAdvancedToggle.Header = Loc.T("TXT_SETTINGS_ADVANCED_TITLE", "Advanced options");
        RowAdvancedToggle.Description = Loc.T("TXT_SETTINGS_ADVANCED_DESC", (string)RowAdvancedToggle.Description);

        FontSizeLabel.Text = Loc.T("TXT_FONT_SIZE", "Size");
        ChooseFontButton.Content = Loc.T("TXT_SET_FONT_BUTTON", "Choose font…");
        EachItemColorCheck.Content = Loc.T("TXT_SPECIFY_EACH_ITEM_COLOR_CHECK", "Use a different color for each item");
        TransparentCheck.Content = Loc.T("TXT_BACKGROUND_TRANSPARENT", "Transparent background");
        AutoBackColorCheck.Content = Loc.T("TXT_AUTO_SET_BACK_COLOR", "Match the taskbar color");
        AutoAdaptButton.Content = Loc.T("TXT_AUTO_ADAPT_SETTINGS_BUTTON", "Colors per mode…");
        PresetsButton.Content = Loc.T("TXT_PRESET", "Presets…");
        ItemsButton.Content = Loc.T("TXT_DISPLAY_SETTINGS_BUTTON", "Choose items…");
        LabelsButton.Content = Loc.T("TXT_DISPLAY_TEXT_SETTING_BUTTON", "Edit labels…");
        PixelsText1.Text = PixelsText2.Text = Loc.T("TXT_PIXELS", "pixels");
        UnitByteRadio.Content = Loc.T("TXT_UNIT_BYTE_RADIO", "Bytes (B)");
        UnitBitRadio.Content = Loc.T("TXT_UNIT_BIT_RADIO", "Bits (b)");
        Win11Button.Content = Loc.T("TXT_WIN11_SETTINGS_BUTTON", "Adjust…");
        BrowseButton.Content = Loc.T("TXT_BROWSE_BUTTON", "Browse…");
        RoundedBarCheck.Content = Loc.T("TXT_ROUNDED_USAGE_BAR", "Rounded bars");
        BarModeRadio.Content = Loc.T("TXT_BAR_MODE", "Bars");
        PlotModeRadio.Content = Loc.T("TXT_PLOT_MODE", "Line");
        GraphFollowSystemCheck.Content = Loc.T("TXT_USAGE_GRAPH_FOLLOW_SYSTEM_CHECK", "Use the Windows accent color");
        CharactersText.Text = Loc.T("TXT_CHARACTORS", "characters");
        SetAdvancedVisible(false);

        FillStyleCombo();
        ToolTipService.SetToolTip(StyleDescription, Loc.T("IDS_TASKBAR_STYLE_TIP", "Every style except Classic groups the items by device. They need Direct2D rendering and a horizontal taskbar, otherwise Classic is used."));
        MemoryCombo.Items.Add(Loc.T("IDS_USAGE_PERCENTAGE", "Usage"));
        MemoryCombo.Items.Add(Loc.T("IDS_MEMORY_USED", "Memory used"));
        MemoryCombo.Items.Add(Loc.T("IDS_MEMORY_AVAILABLE", "Memory available"));
        foreach (var (key, text) in new[]
        {
            ("IDS_OPEN_CONNECTION_DETIAL", "Open connection details"), ("IDS_OPEN_HISTORICAL_TRAFFIC", "Open usage history"),
            ("IDS_SHOW_HIDE_CPU_MEMORY", "Show or hide CPU and memory"), ("IDS_OPEN_OPTION_SETTINGS", "Open settings"),
            ("IDS_OPEN_TASK_MANAGER", "Open Task Manager"), ("IDS_SPECIFIC_APP", "Open a program"), ("IDS_NONE", "None"),
        })
            DoubleClickCombo.Items.Add(Loc.T(key, text));

        // Accessible names of the switches: the row titles
        foreach (var (toggle, row) in new (Controls.RowToggle, SettingsCard)[]
        {
            (AutoAdaptToggle, RowAutoAdapt), (HorizontalToggle, RowHorizontal), (ToolTipToggle, RowToolTip), (ShortModeToggle, RowShortMode),
            (SeparateUnitToggle, RowSeparateUnit), (RightAlignToggle, RowRightAlign), (HideUnitToggle, RowHideUnit), (HidePercentToggle, RowHidePercent),
            (OnLeftToggle, RowOnLeft), (ClickDetailsToggle, RowClickDetails), (StatusBarToggle, RowStatusBar), (NetFigureToggle, RowNetFigure),
            (SparklineToggle, RowSparkline), (DashedBoxToggle, RowDashedBox), (ColorEmojiToggle, RowColorEmoji),
        })
            toggle.Header = (string)row.Header;
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(TextColorButton, (string)RowTextColor.Header);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(BackColorButton, (string)RowBackColor.Header);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(GraphColorButton, (string)RowGraphColor.Header);
    }

    // =================================================================================================================
    // Load / Save
    // =================================================================================================================

    public void Load(IniFile ini)
    {
        _loading = true;
        _ini = ini;
        _items = TaskbarData.AllItems();
        _hardwareMonitorItem = ini.GetInt("general", "hardware_monitor_item", 0);
        _win11Taskbar = TaskbarData.IsWindows11Taskbar();
        bool lightTheme = TaskbarData.IsSystemLightTheme();
        _transparentKeyIsBack = lightTheme || _win11Taskbar;

        // A config without taskbar colours is new: CheckIT starts it with the "Vivid" design (LoadConfig)
        bool newConfig = !TaskbarData.HasKey(ini, S, "task_bar_back_color");

        // ---- Colours ----
        _backColor = ini.GetInt(S, "task_bar_back_color", newConfig ? TaskbarData.VividBackColor(lightTheme) : 0);
        _transparentColor = ini.GetInt(S, "transparent_color", newConfig ? TaskbarData.VividBackColor(lightTheme) : 0);
        if (IsTransparent())
        {
            _backColor = TaskbarData.TransparentColorConvert(_backColor);
            _transparentColor = TaskbarData.TransparentColorConvert(_transparentColor);
        }
        _statusBarColor = ini.GetInt(S, "status_bar_color", newConfig ? TaskbarData.VividMetricColor(_items[1], lightTheme) : 0x005A5A5A);
        string defaultText = newConfig ? TaskbarData.VividColorString(_items, lightTheme) : TaskbarData.White.ToString();
        int defaultTextColor = int.TryParse(defaultText.Split(',')[0], out var dtc) ? dtc : TaskbarData.White;
        _textColors = TaskbarData.ParseColors(TaskbarData.GetString(ini, S, "task_bar_text_color", defaultText), _items.Count, defaultTextColor);
        if (_backColor == 0 && _textColors.Count > 0 && _textColors[0].Label == 0)
            _textColors[0] = (TaskbarData.White, _textColors[0].Value);
        EachItemColorCheck.IsChecked = ini.GetBool(S, "specify_each_item_color", newConfig);
        TransparentCheck.IsChecked = IsTransparent();
        AutoBackColorCheck.IsChecked = ini.GetBool(S, "auto_set_background_color", false);
        AutoAdaptToggle.IsOn = ini.GetBool(S, "auto_adapt_light_theme", newConfig);
        _darkPreset = ini.GetInt(S, "dark_default_style", newConfig ? TaskbarData.VividDarkPreset : 0);
        _lightPreset = ini.GetInt(S, "light_default_style", newConfig ? TaskbarData.VividLightPreset : TaskbarData.DefaultLightPreset);
        _autoSaveToPreset = _autoSaveToPresetStored = ini.GetBool(S, "auto_save_taskbar_color_settings_to_preset", true);
        _presets = Enumerable.Range(0, TaskbarData.PresetCount).Select(i => TaskbarData.LoadPreset(ini, i, _items)).ToArray();
        _modifiedPresets.Clear();
        _styleModified = false;
        _savedStyle = StyleSnapshot();
        BuildPresetsMenu();

        // ---- Font ----
        _fontName = TaskbarData.GetString(ini, S, "font_name", "Segoe UI");
        FontSizeBox.Value = ini.GetInt(S, "font_size", 9);
        int style = ini.GetInt(S, "font_style", 0);
        _fontBold = (style & 1) != 0;
        _fontItalic = (style & 2) != 0;
        _fontUnderline = (style & 4) != 0;
        _fontStrikeOut = (style & 8) != 0;
        UpdateFontDescription();

        StyleGallery.SelectedIndex = Math.Clamp(ini.GetInt(S, "taskbar_style", newConfig ? 2 : 0), 0, StyleCount - 1);

        // ---- Taskbar mode (Desktop / Laptop) ----
        bool laptopMode = ini.GetBool(S, "laptop_mode", false);
        DesktopModeRadio.IsChecked = !laptopMode;
        LaptopModeRadio.IsChecked = laptopMode;
        int laptopMask = ini.GetInt(S, "laptop_items", 17) & 0x1F;
        if (laptopMask == 0) laptopMask = 16;
        LaptopCpuCheck.IsChecked = (laptopMask & 1) != 0;
        LaptopGpuCheck.IsChecked = (laptopMask & 2) != 0;
        LaptopRamCheck.IsChecked = (laptopMask & 4) != 0;
        LaptopBoardCheck.IsChecked = (laptopMask & 8) != 0;
        LaptopNetCheck.IsChecked = (laptopMask & 16) != 0;
        UpdateLaptopControls();

        // ---- Items and text ----
        _displayItemMask = ini.GetInt(S, "tbar_display_item", 3);
        _displayItemMaskLoaded = _displayItemMask;
        _pluginDisplayItems = new SortedSet<string>(
            TaskbarData.GetString(ini, S, "plugin_display_item", "").Split(',', StringSplitOptions.RemoveEmptyEntries), StringComparer.Ordinal);
        _itemOrder = NormalizeOrder(TaskbarData.ReadItemOrder(ini)
            .Split(',', StringSplitOptions.RemoveEmptyEntries).Select(s => int.TryParse(s.Trim(), out var v) ? v : -1));
        _labels.Clear();
        foreach (var item in _items)
            _labels[item.Index] = item.IsPlugin
                ? TaskbarData.GetString(ini, "plugin_display_str_taskbar_window", item.LabelKey, item.DefaultLabel[..^1])
                : TaskbarData.GetString(ini, S, item.LabelKey, item.DefaultLabel);
        MemoryCombo.SelectedIndex = Math.Clamp(ini.GetInt(S, "memory_display", 0), 0, 2);
        HorizontalToggle.IsOn = ini.GetBool(S, "horizontal_arrange", false);
        ToolTipToggle.IsOn = ini.GetBool(S, "show_tool_tip", true);
        ItemSpaceBox.Value = Math.Clamp(ini.GetInt(S, "item_space", 8), 0, 32);
        VerticalMarginBox.Value = Math.Clamp(ini.GetInt(S, "vertical_margin", 0), -10, 10);

        // ---- Units and numbers ----
        bool unitByte = ini.GetBool(S, "unit_byte", true);
        UnitByteRadio.IsChecked = unitByte;
        UnitBitRadio.IsChecked = !unitByte;
        FillSpeedUnits(Math.Clamp(ini.GetInt(S, "task_bar_speed_unit", 0), 0, 2));
        ShortModeToggle.IsOn = ini.GetBool(S, "task_bar_speed_short_mode", true);
        SeparateUnitToggle.IsOn = ini.GetBool(S, "separate_value_unit_with_space", true);
        RightAlignToggle.IsOn = ini.GetBool(S, "value_right_align", true);
        HideUnitToggle.IsOn = ini.GetBool(S, "task_bar_hide_unit", false);
        HidePercentToggle.IsOn = ini.GetBool(S, "task_bar_hide_percent", false);
        UpdateHideUnit();

        // ---- Position and clicks ----
        DisplayCombo.Items.Clear();
        DisplayCombo.Items.Add(Loc.T("IDS_PRIMARY_DISPLAY", "Primary display"));
        int secondary = TaskbarData.SecondaryTaskbarCount();
        for (int i = 0; i < secondary; i++)
            DisplayCombo.Items.Add(Loc.Clean(Loc.T("IDS_SECONDARY_DISPLAY", "Secondary display <%1%>"), (i + 1).ToString()));
        bool onSecondary = ini.GetBool(S, "show_taskbar_wnd_in_secondary_display", false);
        int displayIndex = ini.GetInt(S, "secondary_display_index", 0);
        if (onSecondary && displayIndex + 1 >= DisplayCombo.Items.Count)
            DisplayCombo.Items.Add(Loc.Clean(Loc.T("IDS_SECONDARY_DISPLAY", "Secondary display <%1%>"), (displayIndex + 1).ToString()));   // keep the stored choice
        DisplayCombo.SelectedIndex = onSecondary ? Math.Min(displayIndex + 1, DisplayCombo.Items.Count - 1) : 0;
        OnLeftToggle.IsOn = ini.GetBool(S, "task_bar_wnd_on_left", false);
        ClickDetailsToggle.IsOn = ini.GetBool(S, "click_details", true);
        DoubleClickCombo.SelectedIndex = Math.Clamp(ini.GetInt(S, "double_click_action", 0), 0, 6);
        ExePathBox.Text = TaskbarData.GetString(ini, S, "double_click_exe", System.IO.Path.Combine(Environment.SystemDirectory, "Taskmgr.exe"));
        _snap = ini.GetBool(S, "task_bar_wnd_snap", false);
        _offsetTop = Math.Clamp(ini.GetInt(S, "window_offset_top", 0), -20, 20);
        _offsetLeft = Math.Clamp(ini.GetInt(S, "window_offset_left", 0), -800, 800);
        _avoidOverlap = ini.GetBool(S, "avoid_overlap_with_widgets", false);
        _widgetsWidth = Math.Clamp(ini.GetInt(S, "taskbar_left_space_win11", 160), 0, 300);

        // ---- Usage graph ----
        StatusBarToggle.IsOn = ini.GetBool(S, "show_status_bar", true);
        NetFigureToggle.IsOn = ini.GetBool(S, "show_netspeed_figure", !newConfig);
        NetFigureMaxBox.Value = Math.Clamp(ini.GetInt(S, "netspeed_figure_max_value", 10), 1, 1024);
        NetFigureUnitCombo.SelectedIndex = Math.Clamp(ini.GetInt(S, "netspeed_figure_max_value_unit", 1), 0, 1);
        SparklineToggle.IsOn = ini.GetBool(S, "show_net_sparkline", newConfig);
        bool plot = ini.GetBool(S, "cm_graph_type", !newConfig);
        PlotModeRadio.IsChecked = plot;
        BarModeRadio.IsChecked = !plot;
        RoundedBarCheck.IsChecked = ini.GetBool(S, "rounded_usage_bar", newConfig);
        GraphFollowSystemCheck.IsChecked = ini.GetBool(S, "graph_color_following_system", true);
        DashedBoxToggle.IsOn = ini.GetBool(S, "show_graph_dashed_box", false);

        // ---- Advanced ----
        bool gdi = ini.GetBool(S, "disable_d2d", false);
        GdiRadio.IsChecked = gdi;
        D2dRadio.IsChecked = !gdi;
        ColorEmojiToggle.IsOn = ini.GetBool(S, "enable_colorful_emoji", true);
        DigitsCombo.SelectedIndex = Math.Clamp(ini.GetInt(S, "digits_number", 4) - 3, 0, 4);

        UpdateSwatches();
        UpdateStates();
        _loading = false;
    }

    public void Save(IniFile ini)
    {
        // Colours: the transparency is expressed through transparent_color (TaskBarSettingData::SetTaskabrTransparent)
        SetTransparent(TransparentCheck.IsChecked == true);
        ini.Set(S, "task_bar_back_color", _backColor);
        ini.Set(S, "transparent_color", _transparentColor);
        ini.Set(S, "status_bar_color", _statusBarColor);
        ini.Set(S, "task_bar_text_color", TaskbarData.FormatColors(_textColors));
        ini.Set(S, "specify_each_item_color", EachItemColorCheck.IsChecked == true);
        ini.Set(S, "auto_set_background_color", AutoBackColorCheck.IsChecked == true);
        ini.Set(S, "auto_adapt_light_theme", AutoAdaptToggle.IsOn);
        ini.Set(S, "dark_default_style", _darkPreset);
        ini.Set(S, "light_default_style", _lightPreset);
        ini.Set(S, "auto_save_taskbar_color_settings_to_preset", _autoSaveToPreset);

        // CTaskBarSettingsDlg::SaveColorSettingToDefaultStyle: with "follow light and dark mode" on, changed colours
        // are also kept in the preset of the current Windows mode
        string style = StyleSnapshot();
        if (_autoSaveToPresetStored && AutoAdaptToggle.IsOn && _styleModified && style != _savedStyle)
            ModifyPreset(TaskbarData.IsSystemLightTheme() ? _lightPreset : _darkPreset);
        foreach (int i in _modifiedPresets)
            if (i >= 0 && i < _presets.Length)
                TaskbarData.SavePreset(ini, i, _presets[i]);
        _modifiedPresets.Clear();
        _savedStyle = style;
        _styleModified = false;
        _autoSaveToPresetStored = _autoSaveToPreset;

        // Font
        TaskbarData.SetString(ini, S, "font_name", _fontName);
        ini.Set(S, "font_size", Math.Clamp(Num(FontSizeBox, 9), 5, 72));
        ini.Set(S, "font_style", (_fontBold ? 1 : 0) | (_fontItalic ? 2 : 0) | (_fontUnderline ? 4 : 0) | (_fontStrikeOut ? 8 : 0));
        ini.Set(S, "taskbar_style", Math.Max(0, StyleGallery.SelectedIndex));

        // Taskbar mode (Desktop / Laptop)
        int laptopMask = (LaptopCpuCheck.IsChecked == true ? 1 : 0)
            | (LaptopGpuCheck.IsChecked == true ? 2 : 0)
            | (LaptopRamCheck.IsChecked == true ? 4 : 0)
            | (LaptopBoardCheck.IsChecked == true ? 8 : 0)
            | (LaptopNetCheck.IsChecked == true ? 16 : 0);
        if (laptopMask == 0) laptopMask = 16;
        ini.Set(S, "laptop_mode", LaptopModeRadio.IsChecked == true);
        ini.Set(S, "laptop_items", laptopMask);

        // Items and text
        // Only when changed here: Rings & layout also turns items on (the last page saved must not undo it)
        if (_displayItemMask != _displayItemMaskLoaded)
        {
            ini.Set(S, "tbar_display_item", _displayItemMask);
            _displayItemMaskLoaded = _displayItemMask;
        }
        ini.Set(S, "plugin_display_item", string.Join(",", _pluginDisplayItems));
        ini.Set(S, "item_order", string.Join(",", _itemOrder));
        ini.Set(S, "item_order_version", 2);
        foreach (var item in _items)
        {
            var label = _labels.TryGetValue(item.Index, out var l) ? l : item.DefaultLabel;
            if (item.IsPlugin)
                TaskbarData.SetString(ini, "plugin_display_str_taskbar_window", item.LabelKey, label);
            else
                TaskbarData.SetString(ini, S, item.LabelKey, label);
        }
        ini.Set(S, "memory_display", Math.Max(0, MemoryCombo.SelectedIndex));
        ini.Set(S, "horizontal_arrange", HorizontalToggle.IsOn);
        ini.Set(S, "show_tool_tip", ToolTipToggle.IsOn);
        ini.Set(S, "item_space", Math.Clamp(Num(ItemSpaceBox, 8), 0, 32));
        ini.Set(S, "vertical_margin", Math.Clamp(Num(VerticalMarginBox, 0), -10, 10));

        // Units and numbers
        ini.Set(S, "unit_byte", UnitByteRadio.IsChecked == true);
        ini.Set(S, "task_bar_speed_unit", Math.Max(0, SpeedUnitCombo.SelectedIndex));
        ini.Set(S, "task_bar_speed_short_mode", ShortModeToggle.IsOn);
        ini.Set(S, "separate_value_unit_with_space", SeparateUnitToggle.IsOn);
        ini.Set(S, "value_right_align", RightAlignToggle.IsOn);
        ini.Set(S, "task_bar_hide_unit", SpeedUnitCombo.SelectedIndex > 0 && HideUnitToggle.IsOn);
        ini.Set(S, "task_bar_hide_percent", HidePercentToggle.IsOn);

        // Position and clicks
        int display = Math.Max(0, DisplayCombo.SelectedIndex);
        ini.Set(S, "show_taskbar_wnd_in_secondary_display", display > 0);
        if (display > 0)
            ini.Set(S, "secondary_display_index", display - 1);
        ini.Set(S, "task_bar_wnd_on_left", OnLeftToggle.IsOn);
        ini.Set(S, "task_bar_wnd_snap", _snap);
        ini.Set(S, "window_offset_top", _offsetTop);
        ini.Set(S, "window_offset_left", _offsetLeft);
        ini.Set(S, "avoid_overlap_with_widgets", _avoidOverlap);
        ini.Set(S, "taskbar_left_space_win11", _widgetsWidth);
        ini.Set(S, "click_details", ClickDetailsToggle.IsOn);
        ini.Set(S, "double_click_action", Math.Max(0, DoubleClickCombo.SelectedIndex));
        TaskbarData.SetString(ini, S, "double_click_exe", ExePathBox.Text.Trim());

        // Usage graph
        ini.Set(S, "show_status_bar", StatusBarToggle.IsOn);
        ini.Set(S, "show_netspeed_figure", NetFigureToggle.IsOn);
        ini.Set(S, "netspeed_figure_max_value", Math.Clamp(Num(NetFigureMaxBox, 10), 1, 1024));
        ini.Set(S, "netspeed_figure_max_value_unit", Math.Max(0, NetFigureUnitCombo.SelectedIndex));
        ini.Set(S, "show_net_sparkline", SparklineToggle.IsOn);
        ini.Set(S, "cm_graph_type", PlotModeRadio.IsChecked == true);
        ini.Set(S, "rounded_usage_bar", RoundedBarCheck.IsChecked == true);
        ini.Set(S, "graph_color_following_system", GraphFollowSystemCheck.IsChecked == true);
        ini.Set(S, "show_graph_dashed_box", DashedBoxToggle.IsOn);

        // Advanced
        ini.Set(S, "disable_d2d", GdiRadio.IsChecked == true);
        ini.Set(S, "enable_colorful_emoji", ColorEmojiToggle.IsOn);
        ini.Set(S, "digits_number", Math.Max(0, DigitsCombo.SelectedIndex) + 3);
    }

    private static int Num(NumberBox box, int fallback) => double.IsNaN(box.Value) ? fallback : (int)Math.Round(box.Value);

    /// <summary>CTaskbarItemOrderHelper::NormalizeItemOrder; indexes of plugin items this app does not know are kept.</summary>
    private List<int> NormalizeOrder(IEnumerable<int> order)
    {
        var result = new List<int>();
        bool pluginsKnown = TaskbarData.ReadContextList("plugin_items").Count > 0;
        foreach (int i in order)
            if (i >= 0 && !result.Contains(i) && (i < _items.Count || !pluginsKnown))
                result.Add(i);
        for (int i = 0; i < _items.Count; i++)
            if (!result.Contains(i))
                result.Add(i);
        return result;
    }

    // =================================================================================================================
    // Colours
    // =================================================================================================================

    private bool IsTransparent() => _transparentKeyIsBack ? _transparentColor == _backColor : _transparentColor == 0;

    private void SetTransparent(bool transparent)
    {
        if (transparent)
        {
            if (_transparentKeyIsBack)
            {
                _backColor = TaskbarData.TransparentColorConvert(_backColor);
                _transparentColor = _backColor;
            }
            else
                _transparentColor = 0;
        }
        else
            _transparentColor = _backColor != TaskbarData.TransparentColor1 ? TaskbarData.TransparentColor1 : TaskbarData.TransparentColor2;
    }

    private string StyleSnapshot() =>
        $"{TaskbarData.FormatColors(_textColors)}|{_backColor}|{_transparentColor}|{_statusBarColor}|{EachItemColorCheck.IsChecked == true}|{TransparentCheck.IsChecked == true}";

    private void UpdateSwatches()
    {
        // Text colour: one swatch, or the label / value colours of the items side by side
        if (EachItemColorCheck.IsChecked == true)
        {
            var grid = new Grid();
            var cells = _textColors.Take(_items.Count).Select(c => c.Label).Distinct().Take(8).ToList();
            for (int i = 0; i < cells.Count; i++)
            {
                grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
                var cell = new Microsoft.UI.Xaml.Shapes.Rectangle { Fill = new SolidColorBrush(TaskbarData.ToColor(cells[i])) };
                Grid.SetColumn(cell, i);
                grid.Children.Add(cell);
            }
            TextColorSwatch.Background = null;
            TextColorSwatch.Child = grid;
        }
        else
        {
            TextColorSwatch.Child = null;
            TextColorSwatch.Background = new SolidColorBrush(TaskbarData.ToColor(_textColors.Count > 0 ? _textColors[0].Label : TaskbarData.White));
        }
        BackColorSwatch.Background = new SolidColorBrush(TaskbarData.ToColor(_backColor));
        GraphColorSwatch.Background = new SolidColorBrush(GraphFollowSystemCheck.IsChecked == true
            ? TaskbarData.AccentGraphColor(TaskbarData.IsSystemLightTheme())
            : TaskbarData.ToColor(_statusBarColor));
        ToolTipService.SetToolTip(TextColorButton, EachItemColorCheck.IsChecked == true ? Loc.T("TXT_TITLE_TASKBAR_COLOR_DLG", "Taskbar colors") : null);
    }

    private void ShowColorWarning(string key, string fallback)
    {
        ColorWarning.Message = Loc.T(key, fallback);
        ColorWarning.IsOpen = true;
    }

    private void TextColor_Click(object sender, RoutedEventArgs e)
    {
        if (EachItemColorCheck.IsChecked == true)
        {
            ShowItemColorsDialog();
            return;
        }
        if (_textColors.Count == 0)
            return;
        ShowColorFlyout(TextColorButton, _textColors[0].Label, color =>
        {
            _textColors[0] = (color, _textColors[0].Value);
            if (_backColor == color)
                ShowColorWarning("IDS_SAME_TEXT_BACK_COLOR_WARNING", "Warning: The text color is the same as the background color!");
            ColorPicked();
        });
    }

    private void BackColor_Click(object sender, RoutedEventArgs e)
    {
        ShowColorFlyout(BackColorButton, _backColor, color =>
        {
            bool transparent = IsTransparent();
            _backColor = color;
            if (_textColors.Count > 0 && _backColor == _textColors[0].Label)
                ShowColorWarning("IDS_SAME_BACK_TEXT_COLOR_WARNING", "Warning: The background color is the same as the text color!");
            if (transparent)
            {
                // Keep the background transparent: the colour key follows the new background colour
                _backColor = TaskbarData.TransparentColorConvert(_backColor);
                _transparentColor = _backColor;
            }
            ColorPicked();
        });
    }

    private void GraphColor_Click(object sender, RoutedEventArgs e)
    {
        ShowColorFlyout(GraphColorButton, _statusBarColor, color =>
        {
            _statusBarColor = color;
            GraphFollowSystemCheck.IsChecked = false;     // a picked colour replaces the accent colour
            ColorPicked();
        });
    }

    private void ColorPicked()
    {
        _styleModified = true;
        UpdateSwatches();
        RaiseChanged();
    }

    private void EachItemColor_Click(object sender, RoutedEventArgs e) => ColorPicked();

    private void Transparent_Click(object sender, RoutedEventArgs e)
    {
        SetTransparent(TransparentCheck.IsChecked == true);
        ColorPicked();
    }

    private void GraphFollowSystem_Click(object sender, RoutedEventArgs e)
    {
        UpdateSwatches();
        RaiseChanged();
    }

    // ---- Presets ----

    private void BuildPresetsMenu()
    {
        PresetsMenu.Items.Clear();
        var modify = new MenuFlyoutSubItem { Text = Loc.T("IDS_MODIFY_PRESET", "Save to preset") };
        for (int i = 0; i < TaskbarData.PresetCount; i++)
        {
            int index = i;
            var apply = new MenuFlyoutItem { Text = TaskbarData.PresetName(i) };
            apply.Click += (s, e) => ApplyPreset(index);
            PresetsMenu.Items.Add(apply);
            var save = new MenuFlyoutItem { Text = TaskbarData.PresetName(i) };
            save.Click += async (s, e) =>
            {
                var question = Loc.Clean(Loc.T("IDS_SAVE_DEFAULT_STYLE_INQUIRY", "Save the current taskbar colors to Preset <%1%>?"), (index + 1).ToString());
                question = question.Replace("= \"\"", " \"").Replace("\"\"", "\"");
                var dialog = NewDialog(TaskbarData.PresetName(index), new TextBlock { Text = question, TextWrapping = TextWrapping.Wrap });
                dialog.PrimaryButtonText = Loc.T("TXT_WUI_SAVE", "Save");
                if (await dialog.ShowAsync() == ContentDialogResult.Primary)
                {
                    ModifyPreset(index);
                    RaiseChanged();
                }
            };
            modify.Items.Add(save);
        }
        PresetsMenu.Items.Add(new MenuFlyoutSeparator());
        PresetsMenu.Items.Add(modify);
    }

    /// <summary>CTaskbarDefaultStyle::ApplyDefaultStyle</summary>
    private void ApplyPreset(int index)
    {
        var p = _presets[index];
        if (!p.IsValid)
            return;
        var colors = new List<(int, int)>(p.TextColors);
        for (int i = colors.Count; i < _textColors.Count; i++)
            colors.Add(_textColors[i]);
        _textColors = colors;
        _backColor = p.BackColor;
        _transparentColor = p.TransparentColor;
        _statusBarColor = p.StatusBarColor;
        if (_transparentColor == _backColor)
        {
            _backColor = TaskbarData.TransparentColorConvert(_backColor);
            _transparentColor = TaskbarData.TransparentColorConvert(_transparentColor);
        }
        EachItemColorCheck.IsChecked = p.SpecifyEachItemColor;
        TransparentCheck.IsChecked = IsTransparent();
        UpdateSwatches();
        RaiseChanged();
    }

    /// <summary>CTaskbarDefaultStyle::ModifyDefaultStyle (written to config.ini on Apply)</summary>
    private void ModifyPreset(int index)
    {
        if (index < 0 || index >= _presets.Length)
            return;
        SetTransparent(TransparentCheck.IsChecked == true);
        _presets[index] = new TaskbarData.Preset
        {
            TextColors = new List<(int, int)>(_textColors),
            BackColor = _backColor,
            TransparentColor = _transparentColor,
            StatusBarColor = _statusBarColor,
            SpecifyEachItemColor = EachItemColorCheck.IsChecked == true,
        };
        _modifiedPresets.Add(index);
    }

    // =================================================================================================================
    // States
    // =================================================================================================================

    private void UpdateFontDescription()
    {
        var text = _fontName;
        if (_fontBold) text += ", " + Loc.T("TXT_WUI_FONT_BOLD", "Bold");
        if (_fontItalic) text += ", " + Loc.T("TXT_WUI_FONT_ITALIC", "Italic");
        RowFont.Description = string.IsNullOrEmpty(_fontName) ? Loc.T("TXT_ROW_FONT_DEFAULT", "Default font") : text;
    }

    private void FillSpeedUnits(int selected)
    {
        _refillingUnits = true;
        bool unitByte = UnitByteRadio.IsChecked == true;
        string fixedAs = Loc.T("IDS_FIXED_AS", "Fixed as");
        SpeedUnitCombo.Items.Clear();
        SpeedUnitCombo.Items.Add(Loc.T("IDS_AUTO", "Auto"));
        SpeedUnitCombo.Items.Add(fixedAs + (unitByte ? " KB/s" : " Kb/s"));
        SpeedUnitCombo.Items.Add(fixedAs + (unitByte ? " MB/s" : " Mb/s"));
        SpeedUnitCombo.SelectedIndex = selected;
        _refillingUnits = false;
    }

    private void UpdateHideUnit()
    {
        // With the automatic unit the unit cannot be hidden (OnCbnSelchangeUnitCombo)
        bool auto = SpeedUnitCombo.SelectedIndex <= 0;
        if (auto)
            HideUnitToggle.IsOn = false;
        RowHideUnit.IsEnabled = !auto;
    }

    /// <summary>CTaskBarSettingsDlg::EnableControl</summary>
    private void UpdateStates()
    {
        RowExePath.Visibility = DoubleClickCombo.SelectedIndex == DoubleClickSpecificApp ? Visibility.Visible : Visibility.Collapsed;
        AutoAdaptButton.IsEnabled = AutoAdaptToggle.IsOn;
        bool graphs = StatusBarToggle.IsOn || NetFigureToggle.IsOn;
        RowDashedBox.IsEnabled = graphs;
        GraphColorButton.IsEnabled = graphs;
        BarModeRadio.IsEnabled = PlotModeRadio.IsEnabled = graphs;
        RoundedBarCheck.IsEnabled = graphs && BarModeRadio.IsChecked == true;
        RowNetFigureMax.IsEnabled = NetFigureToggle.IsOn;
        // Windows 11: "left end" is not available when the taskbar icons are aligned to the left
        RowOnLeft.IsEnabled = !_win11Taskbar || TaskbarData.IsTaskbarCenterAlign();
        // Every style but Classic draws with Direct2D on a transparent background (CheckIT switches GDI, an opaque
        // background and "Match the taskbar color" off when such a style is chosen): show that instead of options that
        // would silently be undone
        bool modern = StyleGallery.SelectedIndex > 0;
        if (modern)
        {
            bool was_loading = _loading;
            _loading = true;
            TransparentCheck.IsChecked = true;
            AutoBackColorCheck.IsChecked = false;
            D2dRadio.IsChecked = true;
            _loading = was_loading;
        }
        TransparentCheck.IsEnabled = AutoBackColorCheck.IsEnabled = GdiRadio.IsEnabled = !modern;
        ModernBackNote.Visibility = modern ? Visibility.Visible : Visibility.Collapsed;
        RowColorEmoji.IsEnabled = D2dRadio.IsChecked == true;
        RowWin11.IsEnabled = _win11Taskbar;
        RowVerticalMargin.IsEnabled = TaskbarData.IsTaskbarHorizontal();
    }

    private void SetAdvancedVisible(bool visible)
    {
        AdvancedPanel.Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
        AdvancedButton.Content = visible ? Loc.T("TXT_SETTINGS_ADVANCED_HIDE", "Hide") : Loc.T("TXT_SETTINGS_ADVANCED_SHOW", "Show");
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(AdvancedButton, visible
            ? Loc.T("TXT_SETTINGS_ADVANCED_HIDE_ACC", "Hide advanced options")
            : Loc.T("TXT_SETTINGS_ADVANCED_SHOW_ACC", "Show advanced options"));
    }

    private void RaiseChanged()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }

    // =================================================================================================================
    // Events
    // =================================================================================================================

    private void OnChanged(object sender, RoutedEventArgs e)
    {
        UpdateStates();
        RaiseChanged();
    }

    private void OnChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateStates();
        RaiseChanged();
    }

    private void OnToggled(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        UpdateStates();
        RaiseChanged();
    }

    private void OnNumberChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => RaiseChanged();

    private void OnFontSizeChanged(NumberBox sender, NumberBoxValueChangedEventArgs args) => RaiseChanged();

    private void UnitRadio_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        FillSpeedUnits(Math.Max(0, SpeedUnitCombo.SelectedIndex));
        RaiseChanged();
    }

    private void SpeedUnit_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_refillingUnits || _loading)
            return;
        UpdateHideUnit();
        RaiseChanged();
    }

    private void DoubleClick_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_loading)
            return;
        UpdateStates();
        RaiseChanged();
    }

    private void ExePath_TextChanged(object sender, TextChangedEventArgs e) => RaiseChanged();

    private void GraphMode_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        UpdateStates();
        RaiseChanged();
    }

    private void Renderer_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        UpdateStates();
        RaiseChanged();
    }

    private void UpdateLaptopControls()
    {
        RowLaptopItems.Visibility = LaptopModeRadio.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
        var checks = new[] { LaptopCpuCheck, LaptopGpuCheck, LaptopRamCheck, LaptopBoardCheck, LaptopNetCheck };
        int count = checks.Count(c => c.IsChecked == true);
        foreach (var c in checks)
            c.IsEnabled = !(count <= 1 && c.IsChecked == true);
    }

    private void ScreenMode_Checked(object sender, RoutedEventArgs e)
    {
        if (_loading)
            return;
        UpdateLaptopControls();
        RaiseChanged();
    }

    private void LaptopItem_Click(object sender, RoutedEventArgs e)
    {
        UpdateLaptopControls();
        RaiseChanged();
    }

    private void Advanced_Click(object sender, RoutedEventArgs e) => SetAdvancedVisible(AdvancedPanel.Visibility != Visibility.Visible);
}
