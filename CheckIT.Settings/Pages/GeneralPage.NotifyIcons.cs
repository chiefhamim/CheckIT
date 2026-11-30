using System;
using System.Collections.Generic;
using System.Linq;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Pages;

/// <summary>One tile of the notification area icon picker.</summary>
public sealed class NotifyIconOption
{
    public int Index { get; init; }
    public string Name { get; init; } = "";
    public ImageSource? Preview { get; init; }
    public double Size { get; init; } = 24;         // never larger than the picture (crisp, like the real icon)
    public Brush? Backdrop { get; init; }           // the taskbar colour the icon sits on
    public override string ToString() => Name;
}

// The notification area icon of the old Options dialog: [config] notify_icon_selected (index of CheckIT's icon) and
// notify_icon_auto_adapt (CheckIT swaps the icon for its light / dark twin when the taskbar colour changes).
// CheckIT lists the icons in style_previews\notifyicons.ini: [icons] count, current, auto_adapt;
// [icon<i>] name, index = the notify_icon_selected value (default i), light = icon drawn for a light taskbar, dark = for a
// dark one. Only CheckIT's icons are listed (0 white, 4 black, 3 app icon); the old pulse icons 1, 2, 5 map onto them.
public sealed partial class GeneralPage
{
    private bool _notifyIconsListed;

    /// <summary>"notifyicon": the icon picker is scrolled into view.</summary>
    public void RunAction(string action)
    {
        if (!action.Equals("notifyicon", StringComparison.OrdinalIgnoreCase))
            return;
        // From the "Show the icon" row down: the switch, the icons and "Match Windows" are seen together
        RowNotifyIcon.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.0, AnimationDesired = true });
        if (NotifyIconGallery.SelectedItem != null && NotifyIconGallery.ContainerFromItem(NotifyIconGallery.SelectedItem) is GridViewItem item)
            item.Focus(FocusState.Programmatic);
    }

    private void LoadNotifyIcons(IniFile ini)
    {
        var listPath = PreviewImages.PathOf("notifyicons.ini");
        var list = listPath != null && System.IO.File.Exists(listPath) ? new IniFile(listPath) : null;

        int current = ini.GetInt("config", "notify_icon_selected", list?.GetInt("icons", "current", -1) ?? -1);
        current = current switch { 1 => 0, 2 => 3, 5 => 4, _ => current };
        NotifyAdaptToggle.IsOn = ini.GetBool("config", "notify_icon_auto_adapt", list?.GetBool("icons", "auto_adapt", true) ?? true);

        bool light = PreviewImages.TaskbarIsLight();
        // Windows 11 taskbar colours (Mica over the default wallpaper): the icon is judged on what it really sits on
        var backdrop = new SolidColorBrush(light ? ColorHelper.FromArgb(255, 0xEE, 0xEE, 0xEE) : ColorHelper.FromArgb(255, 0x1C, 0x1C, 0x1C));
        double scale = XamlRoot?.RasterizationScale ?? PreviewImages.DisplayScale;

        var options = new List<NotifyIconOption>();
        int count = list?.GetInt("icons", "count", 0) ?? 0;
        for (int i = 0; i < count; i++)
        {
            string section = $"icon{i}";
            var file = list!.Get(section, light ? "light" : "dark", "");
            if (file.Length == 0)
                file = list.Get(section, light ? "dark" : "light", "");      // only one variant: better than nothing
            var (image, w, h) = PreviewImages.Load(PreviewImages.PathOf(file));
            if (image == null)
                continue;
            double size = Math.Min(24, Math.Max(w, h) / Math.Max(1.0, scale));
            options.Add(new NotifyIconOption
            {
                Index = list.GetInt(section, "index", i),
                Name = FloatingSkin.Unquote(list.Get(section, "name", "")) is { Length: > 0 } n ? n : Loc.Clean(Loc.T("TXT_WUI_NOTIFY_ICON_N", "Icon <%1%>"), (i + 1).ToString()),
                Preview = image,
                Size = size > 0 ? size : 16,
                Backdrop = backdrop,
            });
        }

        _notifyIconsListed = options.Count > 0;
        NotifyIconGallery.ItemsSource = options;
        NotifyIconGallery.SelectedItem = options.FirstOrDefault(o => o.Index == current);
        NotifyIconGallery.Visibility = _notifyIconsListed ? Visibility.Visible : Visibility.Collapsed;
        NotifyIconEmpty.Visibility = _notifyIconsListed ? Visibility.Collapsed : Visibility.Visible;
        UpdateNotifyIconRows();
    }

    private void SaveNotifyIcons(IniFile ini)
    {
        ini.Set("config", "notify_icon_auto_adapt", NotifyAdaptToggle.IsOn);
        // Without the list (CheckIT did not write it) the stored icon is left as it is
        if (NotifyIconGallery.SelectedItem is NotifyIconOption option)
            ini.Set("config", "notify_icon_selected", option.Index);
    }

    private void NotifyIcon_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        // A tile cannot be un-chosen (Ctrl+click): the previous one stays
        if (NotifyIconGallery.SelectedItem == null && e.RemovedItems.Count > 0)
        {
            NotifyIconGallery.SelectedItem = e.RemovedItems[0];
            return;
        }
        RaiseChanged();
    }

    private void OnNotifyIconToggled(object sender, RoutedEventArgs e)
    {
        UpdateNotifyIconRows();
        RaiseChanged();
    }

    /// <summary>The icon rows have nothing to do while the icon is hidden: they show disabled.</summary>
    private void UpdateNotifyIconRows()
    {
        bool on = NotifyIconToggle.IsOn;
        RowNotifyIconStyle.IsEnabled = on;
        NotifyIconGallery.IsEnabled = on;
        RowNotifyIconAdapt.IsEnabled = on;
        if (NotifyAdaptToggle.Children.Count > 0 && NotifyAdaptToggle.Children[0] is TextBlock state)
            state.Opacity = on ? 1.0 : 0.38;      // RowToggle's On/Off text, dimmed like the disabled header
    }
}
