using System;
using System.Collections.Generic;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Pages;

/// <summary>The sub-dialogs of the taskbar page as WinUI surfaces (ContentDialog, Flyout + ColorPicker).</summary>
public sealed partial class TaskbarPage : IPageAction
{
    /// <summary>"items": the Items shown dialog opens (CheckIT's menu entry for the taskbar items lands here).</summary>
    public void RunAction(string action)
    {
        if (!action.Equals("items", StringComparison.OrdinalIgnoreCase))
            return;
        RowItems.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.1, AnimationDesired = true });
        Items_Click(ItemsButton, new RoutedEventArgs());
    }

    private ContentDialog NewDialog(string title, UIElement content) => new()
    {
        XamlRoot = XamlRoot,
        Style = (Style)Application.Current.Resources["DefaultContentDialogStyle"],
        RequestedTheme = ActualTheme,
        Title = title,
        Content = content,
        PrimaryButtonText = Loc.T("TXT_OK", "OK"),
        CloseButtonText = Loc.T("TXT_CANCEL", "Cancel"),
        DefaultButton = ContentDialogButton.Primary,
    };

    private static async System.Threading.Tasks.Task<ContentDialogResult> ShowDialogAsync(ContentDialog dialog) => await dialog.ShowAsync();

    private static TextBlock Caption(string text) => new()
    {
        Text = text,
        Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
        Foreground = (Brush)Application.Current.Resources["CheckitSecondaryTextBrush"],
        TextWrapping = TextWrapping.Wrap,
    };

    private static string NoColon(string s) => s.TrimEnd().TrimEnd(':', '：');

    // ---- Colour picker flyout (replaces CMFCColorDialogEx) ----

    private void ShowColorFlyout(FrameworkElement target, int colorref, Action<int> picked)
    {
        var picker = new ColorPicker
        {
            Color = TaskbarData.ToColor(colorref),
            IsAlphaEnabled = false,
            IsMoreButtonVisible = false,
            IsColorSliderVisible = true,
            IsColorChannelTextInputVisible = true,
            IsHexInputVisible = true,
            ColorSpectrumShape = ColorSpectrumShape.Box,
        };
        var ok = new Button { Content = Loc.T("TXT_OK", "OK"), Style = (Style)Application.Current.Resources["AccentButtonStyle"], HorizontalAlignment = HorizontalAlignment.Stretch };
        var cancel = new Button { Content = Loc.T("TXT_CANCEL", "Cancel"), HorizontalAlignment = HorizontalAlignment.Stretch };
        var buttons = new Grid { ColumnSpacing = 8, Margin = new Thickness(0, 16, 0, 0) };
        buttons.ColumnDefinitions.Add(new ColumnDefinition());
        buttons.ColumnDefinitions.Add(new ColumnDefinition());
        Grid.SetColumn(cancel, 1);
        buttons.Children.Add(ok);
        buttons.Children.Add(cancel);
        var panel = new StackPanel();
        panel.Children.Add(picker);
        panel.Children.Add(buttons);
        var flyout = new Flyout { Content = panel, Placement = FlyoutPlacementMode.BottomEdgeAlignedRight };
        ok.Click += (s, e) =>
        {
            flyout.Hide();
            picked(TaskbarData.ToColorRef(picker.Color));
        };
        cancel.Click += (s, e) => flyout.Hide();
        flyout.ShowAt(target);
    }

    private static Button SwatchButton(int colorref, string name)
    {
        var border = new Border
        {
            Width = 38, Height = 22, CornerRadius = new CornerRadius(4), BorderThickness = new Thickness(1),
            BorderBrush = (Brush)Application.Current.Resources["ControlStrokeColorDefaultBrush"],
            Background = new SolidColorBrush(TaskbarData.ToColor(colorref)),
        };
        var button = new Button { Content = border, Style = (Style)Application.Current.Resources["DefaultButtonStyle"], Padding = new Thickness(0),
            MinWidth = 0, Width = 40, Height = 24, CornerRadius = new CornerRadius(5), Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
            BorderThickness = new Thickness(0) };
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(button, name);
        return button;
    }

    // ---- Text colour of each item (CTaskbarColorDlg) ----

    private async void ShowItemColorsDialog()
    {
        var colors = new List<(int Label, int Value)>(_textColors);
        var grid = new Grid { ColumnSpacing = 24, RowSpacing = 8 };
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        void Add(FrameworkElement el, int row, int col)
        {
            Grid.SetRow(el, row);
            Grid.SetColumn(el, col);
            grid.Children.Add(el);
        }
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        Add(Caption(Loc.T("IDS_ITEM", "Item")), 0, 0);
        Add(Caption(Loc.T("IDS_COLOR_LABEL", "Label color")), 0, 1);
        Add(Caption(Loc.T("IDS_COLOR_VALUE", "Value color")), 0, 2);
        for (int i = 0; i < _items.Count && i < colors.Count; i++)
        {
            int index = i;
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            Add(new TextBlock { Text = _items[i].Name, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis }, i + 1, 0);
            var label = SwatchButton(colors[i].Label, $"{_items[i].Name}: {Loc.T("IDS_COLOR_LABEL", "Label color")}");
            var value = SwatchButton(colors[i].Value, $"{_items[i].Name}: {Loc.T("IDS_COLOR_VALUE", "Value color")}");
            label.HorizontalAlignment = value.HorizontalAlignment = HorizontalAlignment.Center;
            label.Click += (s, e) => ShowColorFlyout(label, colors[index].Label, c =>
            {
                colors[index] = (c, colors[index].Value);
                ((Border)label.Content).Background = new SolidColorBrush(TaskbarData.ToColor(c));
            });
            value.Click += (s, e) => ShowColorFlyout(value, colors[index].Value, c =>
            {
                colors[index] = (colors[index].Label, c);
                ((Border)value.Content).Background = new SolidColorBrush(TaskbarData.ToColor(c));
            });
            Add(label, i + 1, 1);
            Add(value, i + 1, 2);
        }
        var scroller = new ScrollViewer { Content = grid, MaxHeight = 420, Padding = new Thickness(0, 0, 16, 0) };
        var dialog = NewDialog(Loc.T("TXT_TITLE_TASKBAR_COLOR_DLG", "Taskbar colors"), scroller);
        if (await ShowDialogAsync(dialog) == ContentDialogResult.Primary)
        {
            _textColors = colors;
            ColorPicked();
        }
    }

    // ---- Font (CFontDialog) ----

    private async void ChooseFont_Click(object sender, RoutedEventArgs e)
    {
        var families = TaskbarData.FontFamilies();
        if (_fontName.Length > 0 && !families.Contains(_fontName, StringComparer.CurrentCultureIgnoreCase))
        {
            families.Add(_fontName);
            families.Sort(StringComparer.CurrentCultureIgnoreCase);
        }
        var familyBox = new ComboBox
        {
            ItemsSource = families, IsEditable = true, Text = _fontName, MinWidth = 280, HorizontalAlignment = HorizontalAlignment.Stretch,
            Header = NoColon(Loc.T("TXT_FONT", "Font")),
        };
        familyBox.SelectedItem = families.FirstOrDefault(f => f.Equals(_fontName, StringComparison.CurrentCultureIgnoreCase));
        var sizeBox = new NumberBox
        {
            Header = Loc.T("TXT_FONT_SIZE", "Size"), Minimum = 5, Maximum = 72, Width = 112,
            Value = double.IsNaN(FontSizeBox.Value) ? 9 : FontSizeBox.Value, SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
        };
        var bold = new CheckBox { Content = Loc.T("TXT_WUI_FONT_BOLD", "Bold"), IsChecked = _fontBold, MinWidth = 0 };
        var italic = new CheckBox { Content = Loc.T("TXT_WUI_FONT_ITALIC", "Italic"), IsChecked = _fontItalic, MinWidth = 0 };
        var underline = new CheckBox { Content = Loc.T("TXT_WUI_FONT_UNDERLINE", "Underline"), IsChecked = _fontUnderline, MinWidth = 0 };
        var strike = new CheckBox { Content = Loc.T("TXT_WUI_FONT_STRIKEOUT", "Strikethrough"), IsChecked = _fontStrikeOut, MinWidth = 0 };
        var preview = new TextBlock { Text = "↑ 88.8 KB/s   CPU 42 %   RAM 51 %", VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
        var previewBox = new Border
        {
            Child = preview, Height = 64, Padding = new Thickness(16, 0, 16, 0), CornerRadius = new CornerRadius(6), BorderThickness = new Thickness(1),
            BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
            Background = (Brush)Application.Current.Resources["CardBackgroundFillColorSecondaryBrush"],
        };
        void UpdatePreview()
        {
            var family = (familyBox.SelectedItem as string) ?? familyBox.Text;
            try { preview.FontFamily = new FontFamily(string.IsNullOrWhiteSpace(family) ? "Segoe UI" : family); } catch { }
            // The taskbar draws the size in points; preview it at the same physical size
            preview.FontSize = (double.IsNaN(sizeBox.Value) ? 9 : sizeBox.Value) * 96.0 / 72.0;
            preview.FontWeight = bold.IsChecked == true ? Microsoft.UI.Text.FontWeights.Bold : Microsoft.UI.Text.FontWeights.Normal;
            preview.FontStyle = italic.IsChecked == true ? Windows.UI.Text.FontStyle.Italic : Windows.UI.Text.FontStyle.Normal;
            preview.TextDecorations = (underline.IsChecked == true ? Windows.UI.Text.TextDecorations.Underline : 0)
                                    | (strike.IsChecked == true ? Windows.UI.Text.TextDecorations.Strikethrough : 0);
        }
        familyBox.SelectionChanged += (s, a) => UpdatePreview();
        familyBox.TextSubmitted += (s, a) => UpdatePreview();
        sizeBox.ValueChanged += (s, a) => UpdatePreview();
        foreach (var cb in new[] { bold, italic, underline, strike })
            cb.Click += (s, a) => UpdatePreview();
        UpdatePreview();

        var top = new Grid { ColumnSpacing = 12 };
        top.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        top.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        Grid.SetColumn(sizeBox, 1);
        top.Children.Add(familyBox);
        top.Children.Add(sizeBox);
        var styles = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 24 };
        foreach (var cb in new[] { bold, italic, underline, strike })
            styles.Children.Add(cb);
        var panel = new StackPanel { Spacing = 16, MinWidth = 420 };
        panel.Children.Add(top);
        panel.Children.Add(styles);
        panel.Children.Add(previewBox);

        var dialog = NewDialog(NoColon(Loc.T("TXT_FONT", "Font")), panel);
        if (await ShowDialogAsync(dialog) != ContentDialogResult.Primary)
            return;
        var name = ((familyBox.SelectedItem as string) ?? familyBox.Text ?? "").Trim();
        if (name.Length > 0)
            _fontName = name;
        if (!double.IsNaN(sizeBox.Value))
            FontSizeBox.Value = Math.Clamp(Math.Round(sizeBox.Value), 5, 72);
        _fontBold = bold.IsChecked == true;
        _fontItalic = italic.IsChecked == true;
        _fontUnderline = underline.IsChecked == true;
        _fontStrikeOut = strike.IsChecked == true;
        UpdateFontDescription();
        RaiseChanged();
    }

    // ---- Colors per mode (CAutoAdaptSettingsDlg) ----

    private async void AutoAdapt_Click(object sender, RoutedEventArgs e)
    {
        ComboBox PresetCombo(string header, int selected)
        {
            var combo = new ComboBox { Header = header, MinWidth = 240 };
            for (int i = 0; i < TaskbarData.PresetCount; i++)
                combo.Items.Add(TaskbarData.PresetName(i));
            combo.SelectedIndex = selected >= 0 && selected < TaskbarData.PresetCount ? selected : 0;
            return combo;
        }
        var dark = PresetCombo(NoColon(Loc.T("TXT_COLOR_PRESET_IN_DARK_MODE", "Color preset used in dark Windows mode")), _darkPreset);
        var light = PresetCombo(NoColon(Loc.T("TXT_COLOR_PRESET_IN_LIGHT_MODE", "Color preset used in light Windows mode")), _lightPreset);
        var autoSave = new CheckBox { Content = Loc.T("TXT_AUTO_SAVE_TO_PRESET_CHECK", "Auto-save taskbar window color settings to preset"), IsChecked = _autoSaveToPreset };
        var panel = new StackPanel { Spacing = 16, MinWidth = 380 };
        panel.Children.Add(dark);
        panel.Children.Add(light);
        panel.Children.Add(autoSave);
        var tip = Caption(Loc.T("IDS_AUTO_SAVE_TO_PRESET_TIP", "While Follow Windows light and dark mode is on, color changes are saved to the preset of the current mode.")
            .Replace("= \"\"", " \"").Replace("\"\"", "\""));
        tip.Margin = new Thickness(28, -12, 0, 0);
        panel.Children.Add(tip);
        var dialog = NewDialog(Loc.T("TXT_TITLE_AUTO_ADATP_SETTINGS", "Colors for light and dark mode"), panel);
        if (await ShowDialogAsync(dialog) != ContentDialogResult.Primary)
            return;
        _darkPreset = Math.Max(0, dark.SelectedIndex);
        _lightPreset = Math.Max(0, light.SelectedIndex);
        _autoSaveToPreset = autoSave.IsChecked == true;
        RaiseChanged();
    }

    // ---- Items shown and their order (CSetItemOrderDlg) ----

    private async void Items_Click(object sender, RoutedEventArgs e)
    {
        // Only the items CheckIT can show (temperature items need their hardware monitoring); the others keep their place at the end
        var shown = _itemOrder.Where(i => i < _items.Count && TaskbarData.IsItemDisplayed(_items[i], _hardwareMonitorItem)).ToList();
        var mask = _displayItemMask;
        var plugins = new SortedSet<string>(_pluginDisplayItems, StringComparer.Ordinal);

        var list = new ListView { SelectionMode = ListViewSelectionMode.Single, Height = 360, MinWidth = 300 };
        void Fill(int select)
        {
            list.Items.Clear();
            foreach (int index in shown)
            {
                var item = _items[index];
                var check = new CheckBox
                {
                    Content = item.Name, MinWidth = 0, Tag = index,
                    IsChecked = item.IsPlugin ? plugins.Contains(item.LabelKey) : (mask & (1 << item.Index)) != 0,
                };
                check.Click += (s, a) =>
                {
                    bool on = check.IsChecked == true;
                    if (item.IsPlugin)
                    {
                        if (on) plugins.Add(item.LabelKey); else plugins.Remove(item.LabelKey);
                    }
                    else
                        mask = on ? mask | (1 << item.Index) : mask & ~(1 << item.Index);
                };
                list.Items.Add(check);
            }
            list.SelectedIndex = select;
        }
        var up = new Button { Content = Loc.T("TXT_MOVE_UP_BUTTON", "Move up"), HorizontalAlignment = HorizontalAlignment.Stretch };
        var down = new Button { Content = Loc.T("TXT_MOVE_DOWN_BUTTON", "Move down"), HorizontalAlignment = HorizontalAlignment.Stretch };
        var reset = new Button { Content = Loc.T("TXT_WUI_RESTORE_DEFAULTS", "Restore defaults"), HorizontalAlignment = HorizontalAlignment.Stretch };
        void UpdateButtons()
        {
            int sel = list.SelectedIndex;
            up.IsEnabled = sel > 0;
            down.IsEnabled = sel >= 0 && sel < shown.Count - 1;
        }
        list.SelectionChanged += (s, a) => UpdateButtons();
        up.Click += (s, a) =>
        {
            int sel = list.SelectedIndex;
            if (sel <= 0) return;
            (shown[sel - 1], shown[sel]) = (shown[sel], shown[sel - 1]);
            Fill(sel - 1);
        };
        down.Click += (s, a) =>
        {
            int sel = list.SelectedIndex;
            if (sel < 0 || sel >= shown.Count - 1) return;
            (shown[sel + 1], shown[sel]) = (shown[sel], shown[sel + 1]);
            Fill(sel + 1);
        };
        reset.Click += (s, a) =>
        {
            shown.Sort();
            Fill(-1);
        };
        Fill(-1);
        UpdateButtons();

        var buttons = new StackPanel { Spacing = 8, MinWidth = 120 };
        buttons.Children.Add(up);
        buttons.Children.Add(down);
        buttons.Children.Add(reset);
        var grid = new Grid { ColumnSpacing = 16 };
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var listBorder = new Border
        {
            Child = list, CornerRadius = new CornerRadius(6), BorderThickness = new Thickness(1), Padding = new Thickness(0, 4, 0, 4),
            BorderBrush = (Brush)Application.Current.Resources["CardStrokeColorDefaultBrush"],
            Background = (Brush)Application.Current.Resources["CardBackgroundFillColorDefaultBrush"],
        };
        Grid.SetColumn(buttons, 1);
        grid.Children.Add(listBorder);
        grid.Children.Add(buttons);

        var dialog = NewDialog(Loc.T("TXT_ROW_ITEMS", "Items shown"), grid);
        if (await ShowDialogAsync(dialog) != ContentDialogResult.Primary)
            return;
        if ((mask & ((1 << TaskbarData.BuiltInCount) - 1)) == 0 && plugins.Count == 0)
            mask |= 1;      // at least the upload speed (CSetItemOrderDlg::OnOK)
        _itemOrder = shown.Concat(_itemOrder.Where(i => !shown.Contains(i))).ToList();
        _displayItemMask = mask;
        _pluginDisplayItems = plugins;
        RaiseChanged();
    }

    // ---- Labels (CDisplayTextSettingDlg) ----

    private async void Labels_Click(object sender, RoutedEventArgs e)
    {
        var grid = new Grid { ColumnSpacing = 16, RowSpacing = 8 };
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(180) });
        grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var h1 = Caption(Loc.T("IDS_ITEM", "Item"));
        var h2 = Caption(Loc.T("IDS_VALUE", "Value"));
        Grid.SetColumn(h2, 1);
        grid.Children.Add(h1);
        grid.Children.Add(h2);
        var boxes = new List<(TaskbarData.Item Item, TextBox Box)>();
        foreach (var item in _items)
        {
            int row = grid.RowDefinitions.Count;
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var name = new TextBlock { Text = item.Name, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
            var box = new TextBox { Text = _labels.TryGetValue(item.Index, out var l) ? l : item.DefaultLabel };
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(box, item.Name);
            Grid.SetRow(name, row);
            Grid.SetRow(box, row);
            Grid.SetColumn(box, 1);
            grid.Children.Add(name);
            grid.Children.Add(box);
            boxes.Add((item, box));
        }
        var reset = new Button { Content = Loc.T("TXT_WUI_RESTORE_DEFAULTS", "Restore defaults"), MinWidth = 96 };
        reset.Click += (s, a) =>
        {
            foreach (var (item, box) in boxes)
                box.Text = item.DefaultLabel;
        };
        var panel = new StackPanel { Spacing = 16, MinWidth = 400 };
        panel.Children.Add(new ScrollViewer { Content = grid, MaxHeight = 380, Padding = new Thickness(0, 0, 16, 0) });
        panel.Children.Add(reset);
        var dialog = NewDialog(Loc.T("TXT_ROW_LABELS", "Labels"), panel);
        if (await ShowDialogAsync(dialog) != ContentDialogResult.Primary)
            return;
        foreach (var (item, box) in boxes)
            _labels[item.Index] = box.Text;
        RaiseChanged();
    }

    // ---- Windows 11 taskbar (CWin11TaskbarSettingDlg) ----

    private async void Win11_Click(object sender, RoutedEventArgs e)
    {
        NumberBox Number(string header, int value, int min, int max) => new()
        {
            Header = NoColon(header), Value = value, Minimum = min, Maximum = max, Width = 160,
            SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
        };
        StackPanel WithUnit(NumberBox box)
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
            row.Children.Add(box);
            row.Children.Add(new TextBlock { Text = Loc.T("TXT_PIXELS", "pixels"), VerticalAlignment = VerticalAlignment.Bottom, Margin = new Thickness(0, 0, 0, 6) });
            return row;
        }
        var snap = new CheckBox
        {
            Content = new TextBlock { Text = Loc.T("TXT_TASKBAR_WINDOWS_CLOSE_TO_ICON", "Place it next to the taskbar icons"), TextWrapping = TextWrapping.Wrap },
            IsChecked = _snap,
            // Only next to centred icons, and only at the left end (CTaskBarDlg::IsTaskbarCloseToIconEnable)
            IsEnabled = TaskbarData.IsWindows11OrLater && TaskbarData.IsTaskbarCenterAlign() && OnLeftToggle.IsOn,
        };
        var top = Number(Loc.T("TXT_WINDOW_VERTICAL_OFFSET", "Vertical offset"), _offsetTop, -20, 20);
        var left = Number(Loc.T("TXT_WINDOW_HORIZONTAL_OFFSET", "Horizontal offset"), _offsetLeft, -800, 800);
        var avoid = new CheckBox
        {
            Content = new TextBlock { Text = Loc.T("TXT_AVOID_OVERLAP_RIGHT_WIDGETS_CHECK", "Leave room for Widgets on the right"), TextWrapping = TextWrapping.Wrap },
            IsChecked = _avoidOverlap,
        };
        var widgets = Number(Loc.T("TXT_WIDGETS_WIDTH", "Widgets width"), _widgetsWidth, 0, 300);
        var reset = new Button { Content = Loc.T("TXT_WUI_RESTORE_DEFAULTS", "Restore defaults"), MinWidth = 96 };
        reset.Click += (s, a) =>
        {
            top.Value = 0;
            left.Value = 0;
            widgets.Value = 160;
        };
        var panel = new StackPanel { Spacing = 16, MaxWidth = 440 };
        panel.Children.Add(snap);
        panel.Children.Add(WithUnit(top));
        panel.Children.Add(WithUnit(left));
        panel.Children.Add(avoid);
        panel.Children.Add(WithUnit(widgets));
        panel.Children.Add(reset);
        var dialog = NewDialog(Loc.T("TXT_ROW_WIN11", "Windows 11 taskbar"), panel);
        if (await ShowDialogAsync(dialog) != ContentDialogResult.Primary)
            return;
        int Value(NumberBox b, int fallback, int min, int max) => double.IsNaN(b.Value) ? fallback : Math.Clamp((int)Math.Round(b.Value), min, max);
        _snap = snap.IsChecked == true;
        _offsetTop = Value(top, 0, -20, 20);
        _offsetLeft = Value(left, 0, -800, 800);
        _avoidOverlap = avoid.IsChecked == true;
        _widgetsWidth = Value(widgets, 160, 0, 300);
        RaiseChanged();
    }

    // ---- Program for the double-click action ----

    private async void Browse_Click(object sender, RoutedEventArgs e)
    {
        var picker = new Windows.Storage.Pickers.FileOpenPicker();
        if (App.Window != null)
            WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(App.Window));
        picker.FileTypeFilter.Add(".exe");
        picker.FileTypeFilter.Add(".bat");
        var file = await picker.PickSingleFileAsync();
        if (file != null)
            ExePathBox.Text = file.Path;
    }
}
