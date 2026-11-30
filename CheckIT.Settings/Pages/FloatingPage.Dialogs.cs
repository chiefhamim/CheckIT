using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;
using Windows.UI.Text;

namespace CheckIT.Settings.Pages;

// The MFC sub-dialogs as WinUI surfaces: the font dialog (CFontDialog), the per-item colours (CMainWndColorDlg) and the
// labels (CDisplayTextSettingDlg). The single text colour is a Flyout with a ColorPicker (FloatingPage.xaml).
public sealed partial class FloatingPage
{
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

    private static string Plain(string text) => text.TrimEnd('…', '.', ':', ' ');

    // ---------------------------------------------------------------- Font
    private static List<string>? _fontFamilies;

    /// <summary>Installed font families: the value names of the Fonts registry keys without the file type and weight words.</summary>
    private static List<string> FontFamilies()
    {
        if (_fontFamilies != null)
            return _fontFamilies;
        var set = new SortedSet<string>(StringComparer.CurrentCultureIgnoreCase);
        var weight = new Regex(@"([\s\-]+(Thin|Hairline|Extra|Ultra|Semi|Demi|Light|Regular|Normal|Book|Medium|Bold|Black|Heavy|Italic|Oblique)+)+$",
            RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        void Read(Microsoft.Win32.RegistryKey root)
        {
            try
            {
                using var key = root.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts");
                if (key == null)
                    return;
                foreach (var value in key.GetValueNames())
                {
                    var name = Regex.Replace(value, @"\s*\((TrueType|OpenType|All res|VGA res|[0-9, /]+)\)\s*$", "", RegexOptions.IgnoreCase);
                    foreach (var part in name.Split(" & "))
                    {
                        var family = weight.Replace(part.Trim(), "").Trim();
                        if (family.Length > 0 && family[0] != '@')
                            set.Add(family);
                    }
                }
            }
            catch { }
        }
        Read(Microsoft.Win32.Registry.LocalMachine);
        Read(Microsoft.Win32.Registry.CurrentUser);
        _fontFamilies = set.ToList();
        return _fontFamilies;
    }

    private async Task<FloatingFont?> ShowFontDialogAsync(FloatingFont current)
    {
        var (panel, result) = BuildFontEditor(current);
        var dialog = NewDialog(Plain(Loc.T("TXT_SET_FONT_BUTTON", "Choose font")), panel);
        return await dialog.ShowAsync() == ContentDialogResult.Primary ? result() : null;
    }

    private (FrameworkElement Panel, Func<FloatingFont> Result) BuildFontEditor(FloatingFont current)
    {
        var families = FontFamilies().ToList();
        if (current.Name.Length > 0 && !families.Contains(current.Name, StringComparer.CurrentCultureIgnoreCase))
            families.Insert(0, current.Name);

        var family = new ComboBox
        {
            Header = Plain(Loc.T("TXT_FONT", "Font")),
            IsEditable = true,
            ItemsSource = families,
            HorizontalAlignment = HorizontalAlignment.Stretch,
            MaxDropDownHeight = 320,
        };
        family.SelectedItem = families.FirstOrDefault(f => string.Equals(f, current.Name, StringComparison.CurrentCultureIgnoreCase));
        if (family.SelectedItem == null)
            family.Text = current.Name;

        var size = new NumberBox
        {
            Header = Plain(Loc.T("TXT_FONT_SIZE", "Size")),
            Minimum = 5,
            Maximum = 72,
            Value = current.Size,
            SmallChange = 1,
            LargeChange = 2,
            SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Inline,
            Width = 120,
            HorizontalAlignment = HorizontalAlignment.Left,
        };
        var bold = new CheckBox { Content = Loc.T("TXT_WUI_FONT_BOLD", "Bold"), IsChecked = current.Bold, MinWidth = 0 };
        var italic = new CheckBox { Content = Loc.T("TXT_WUI_FONT_ITALIC", "Italic"), IsChecked = current.Italic, MinWidth = 0 };
        var underline = new CheckBox { Content = Loc.T("TXT_WUI_FONT_UNDERLINE", "Underline"), IsChecked = current.Underline, MinWidth = 0 };
        var strike = new CheckBox { Content = Loc.T("TXT_WUI_FONT_STRIKEOUT", "Strikethrough"), IsChecked = current.StrikeOut, MinWidth = 0 };

        var preview = new TextBlock
        {
            Text = Loc.T("TXT_WUI_FONT_PREVIEW", "CPU 23%   ↓ 1.25 MB/s   ↑ 86 KB/s"),
            VerticalAlignment = VerticalAlignment.Center,
            HorizontalAlignment = HorizontalAlignment.Center,
            TextTrimming = TextTrimming.CharacterEllipsis,
        };
        var previewBox = new Border
        {
            Height = 72,
            CornerRadius = new CornerRadius(4),
            BorderThickness = new Thickness(1),
            Padding = new Thickness(12, 0, 12, 0),
            Child = preview,
        };
        previewBox.SetValue(Border.BorderBrushProperty, Application.Current.Resources["CardStrokeColorDefaultBrush"]);
        previewBox.SetValue(Border.BackgroundProperty, Application.Current.Resources["CardBackgroundFillColorSecondaryBrush"]);

        string FamilyText() => (family.SelectedItem as string) is { } s && s == family.Text ? s : (family.Text ?? "").Trim();
        void UpdatePreview()
        {
            var name = FamilyText();
            try
            {
                preview.FontFamily = new FontFamily(name.Length > 0 ? name : "Segoe UI");
            }
            catch { }
            double pt = double.IsNaN(size.Value) ? current.Size : Math.Clamp(size.Value, 5, 72);
            preview.FontSize = pt * 96.0 / 72.0;
            preview.FontWeight = bold.IsChecked == true ? FontWeights.Bold : FontWeights.Normal;
            preview.FontStyle = italic.IsChecked == true ? FontStyle.Italic : FontStyle.Normal;
            preview.TextDecorations = (underline.IsChecked == true ? TextDecorations.Underline : TextDecorations.None)
                                    | (strike.IsChecked == true ? TextDecorations.Strikethrough : TextDecorations.None);
        }
        family.SelectionChanged += (s, e) => UpdatePreview();
        family.TextSubmitted += (s, e) => UpdatePreview();
        size.ValueChanged += (s, e) => UpdatePreview();
        foreach (var cb in new[] { bold, italic, underline, strike })
            cb.Click += (s, e) => UpdatePreview();
        UpdatePreview();

        var styles = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 20, Children = { bold, italic, underline, strike } };
        var panel = new StackPanel { Spacing = 16, Width = 400, Children = { family, size, styles, previewBox } };

        FloatingFont Result()
        {
            var name = FamilyText();
            return new FloatingFont
            {
                Name = name.Length > 0 ? name : current.Name,
                Size = double.IsNaN(size.Value) ? current.Size : Math.Clamp((int)Math.Round(size.Value), 5, 72),
                Bold = bold.IsChecked == true,
                Italic = italic.IsChecked == true,
                Underline = underline.IsChecked == true,
                StrikeOut = strike.IsChecked == true,
            };
        }
        return (panel, Result);
    }

    // ---------------------------------------------------------------- Colours of each item
    private Button ColorSwatchButton(Func<int> get, Action<int> set, string name)
    {
        var fill = new Rectangle { RadiusX = 1, RadiusY = 1, Fill = new SolidColorBrush(ToColor(get())) };
        var button = new Button
        {
            Width = 38,
            Height = 22,
            Padding = new Thickness(0),
            MinWidth = 0,
            MinHeight = 0,
            HorizontalContentAlignment = HorizontalAlignment.Stretch,
            VerticalContentAlignment = VerticalAlignment.Stretch,
            CornerRadius = new CornerRadius(2),
            BorderThickness = new Thickness(1),
            Background = new SolidColorBrush(Microsoft.UI.Colors.Transparent),
            Content = fill,
        };
        button.SetValue(Control.BorderBrushProperty, Application.Current.Resources["ControlStrongStrokeColorDefaultBrush"]);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(button, name);
        var picker = new ColorPicker
        {
            ColorSpectrumShape = ColorSpectrumShape.Box,
            IsAlphaEnabled = false,
            IsMoreButtonVisible = false,
            IsColorChannelTextInputVisible = false,
            IsHexInputVisible = true,
            Color = ToColor(get()),
        };
        picker.ColorChanged += (s, e) =>
        {
            set(ToColorRef(e.NewColor));
            fill.Fill = new SolidColorBrush(e.NewColor);
        };
        button.Flyout = new Flyout { Content = picker, Placement = FlyoutPlacementMode.LeftEdgeAlignedTop };
        return button;
    }

    private async Task<List<int>?> ShowItemColorsDialogAsync()
    {
        var colors = new List<int>(_look.Colors);
        var dialog = NewDialog(Loc.T("TXT_WUI_ITEM_COLORS", "Color of each item"), BuildColorsEditor(colors));
        return await dialog.ShowAsync() == ContentDialogResult.Primary ? colors : null;
    }

    private FrameworkElement BuildColorsEditor(List<int> colors)
    {
        var list = new StackPanel { Spacing = 4 };
        for (int i = 0; i < _skin.Items.Count && i < colors.Count; i++)
        {
            int index = i;
            var name = _skin.Items[i].Name;
            if (name.Length == 0)
                continue;
            var row = new Grid { MinHeight = 40, Padding = new Thickness(12, 0, 12, 0), CornerRadius = new CornerRadius(4) };
            row.SetValue(Panel.BackgroundProperty, Application.Current.Resources["CardBackgroundFillColorDefaultBrush"]);
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            row.Children.Add(new TextBlock { Text = name, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis });
            var swatch = ColorSwatchButton(() => colors[index], c => colors[index] = c, name);
            swatch.VerticalAlignment = VerticalAlignment.Center;
            Grid.SetColumn(swatch, 1);
            row.Children.Add(swatch);
            list.Children.Add(row);
        }
        return new ScrollViewer { Content = list, MaxHeight = 380, Width = 360, Padding = new Thickness(0, 0, 12, 0) };
    }

    // ---------------------------------------------------------------- Labels
    private async Task<Dictionary<string, string>?> ShowLabelsDialogAsync()
    {
        var (content, result, restore) = BuildLabelsEditor();
        var dialog = NewDialog(Loc.T("TXT_ROW_LABELS", "Labels"), content);
        dialog.SecondaryButtonText = Loc.T("TXT_WUI_RESTORE_DEFAULTS", "Restore defaults");
        dialog.SecondaryButtonClick += (s, e) =>
        {
            e.Cancel = true;
            restore();
        };
        return await dialog.ShowAsync() == ContentDialogResult.Primary ? result() : null;
    }

    private (FrameworkElement Panel, Func<Dictionary<string, string>> Result, Action Restore) BuildLabelsEditor()
    {
        // As in CDisplayTextSettingDlg for the main window: one row per item of the current skin
        var boxes = new List<(FloatingItem Item, TextBox Box)>();
        var list = new StackPanel { Spacing = 4 };
        foreach (var item in _skin.Items)
        {
            var name = item.Name;
            if (name.Length == 0)
                continue;
            var row = new Grid { MinHeight = 48, Padding = new Thickness(12, 0, 12, 0), CornerRadius = new CornerRadius(4), ColumnSpacing = 12 };
            row.SetValue(Panel.BackgroundProperty, Application.Current.Resources["CardBackgroundFillColorDefaultBrush"]);
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(180) });
            row.Children.Add(new TextBlock { Text = name, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis });
            var box = new TextBox { Text = _look.Labels.GetValueOrDefault(item.Key, ""), VerticalAlignment = VerticalAlignment.Center };
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(box, name);
            Grid.SetColumn(box, 1);
            row.Children.Add(box);
            list.Children.Add(row);
            boxes.Add((item, box));
        }
        var content = new ScrollViewer { Content = list, MaxHeight = 380, Width = 400, Padding = new Thickness(0, 0, 12, 0) };
        Dictionary<string, string> Result()
        {
            var labels = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (var (item, box) in boxes)
                labels[item.Key] = box.Text;
            return labels;
        }
        void Restore()
        {
            // The skin's own labels (MFC: for the main window the defaults come from the skin)
            var defaults = _skin.Defaults().Labels;
            foreach (var (item, box) in boxes)
                box.Text = defaults.GetValueOrDefault(item.Key, "");
        }
        return (content, Result, Restore);
    }
}
