using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Pages;

/// <summary>One card of the skin gallery.</summary>
public sealed class SkinOption : INotifyPropertyChanged
{
    public string Folder { get; init; } = "";
    public string Name { get; init; } = "";
    public string Author { get; init; } = "";
    public bool Legacy { get; init; }
    public ImageSource? Preview { get; init; }
    public double PreviewMaxWidth { get; init; } = double.PositiveInfinity;    // the picture's own size in DIPs: never scaled up
    public double PreviewMaxHeight { get; init; } = double.PositiveInfinity;

    // The author of the skins CheckIT inherited is not shown
    public string AuthorText => Author.Length > 0 && !Author.Equals("zy", StringComparison.OrdinalIgnoreCase)
                                && !Author.Equals("zhongyang219", StringComparison.OrdinalIgnoreCase) ? Loc.Clean(Loc.T("TXT_WUI_SKIN_BY", "by <%1%>"), Author) : "";
    public Visibility NoPreviewVisibility => Preview == null ? Visibility.Visible : Visibility.Collapsed;

    private bool _isCurrent;
    public bool IsCurrent
    {
        get => _isCurrent;
        set
        {
            if (_isCurrent == value)
                return;
            _isCurrent = value;
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(CheckOpacity)));
        }
    }
    public double CheckOpacity => _isCurrent ? 1.0 : 0.0;

    public event PropertyChangedEventHandler? PropertyChanged;
    public override string ToString() => Name;
}

// The skin of the floating window (the old "Change skin" dialog): [config] skin_selected = skin folder name, and
// [skins] skin_auto_adapt / skin_name_light_mode / skin_name_dark_mode (TrafficMonitor.cpp LoadConfig / SaveConfig).
// CheckIT lists its skins in style_previews\skins.ini: [skins] count, current; [skin<i>] folder, name, author,
// preview = skin<i>.png, legacy = 0/1 (bitmap skins a user added; listed under "More skins"), width, height.
public sealed partial class FloatingPage : IPageAction
{
    /// <summary>The font, colours and labels of a skin that is not the chosen one any more (kept until Apply).</summary>
    private sealed class SkinState
    {
        public FloatingSkin Skin = new();
        public FloatingLook Look = new();
        public FloatingLook AtLoad = new();
        public bool Stored;
    }

    private readonly Dictionary<string, SkinState> _otherSkins = new(StringComparer.OrdinalIgnoreCase);
    private IniFile? _iniForSkins;
    private readonly List<SkinOption> _skinOptions = new();
    private string _skinAtLoad = "";            // the skin in use when the page loaded
    private bool _skinChosen;                   // the user picked a skin in the gallery
    private bool _skinAutoAtLoad;
    private string _skinLightAtLoad = "", _skinDarkAtLoad = "";
    private bool _skinUi;                       // the code is moving the selection: no change events

    private static string SkinsDir => Path.Combine(CheckitHost.AppDir, "skins");

    /// <summary>"skin": the skin gallery is scrolled into view with the chosen skin focused.</summary>
    public void RunAction(string action)
    {
        if (!action.Equals("skin", StringComparison.OrdinalIgnoreCase))
            return;
        RowSkin.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.0, AnimationDesired = true });
        var gallery = ClassicSkinGallery.SelectedItem != null ? ClassicSkinGallery : SkinGallery;
        if (gallery.SelectedItem != null && gallery.ContainerFromItem(gallery.SelectedItem) is GridViewItem item)
            item.Focus(FocusState.Programmatic);
    }

    /// <summary>Settings search: the light / dark skin rows are hidden while switching is off, so their switch is shown.</summary>
    public void BringIntoView(string anchor)
    {
        if (FindName(anchor) is not FrameworkElement el)
            return;
        if ((el == RowSkinLight || el == RowSkinDark) && SkinModesPanel.Visibility != Visibility.Visible)
            el = RowSkinAuto;
        el.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.1, AnimationDesired = true });
    }

    // ---- Loading ----

    private void LoadSkinGallery(IniFile ini)
    {
        _skinUi = true;
        _skinOptions.Clear();
        _skinOptions.AddRange(ReadSkinList(out bool previews));
        _skinAtLoad = _skin.Name;
        _skinChosen = false;

        var modern = _skinOptions.Where(o => !o.Legacy).ToList();
        var classic = _skinOptions.Where(o => o.Legacy).ToList();
        SkinGallery.ItemsSource = modern;
        ClassicSkinGallery.ItemsSource = classic;
        SkinGallery.Visibility = modern.Count > 0 ? Visibility.Visible : Visibility.Collapsed;

        var current = FindSkin(_skin.Name);
        foreach (var o in _skinOptions)
            o.IsCurrent = o == current;
        SkinGallery.SelectedItem = current is { Legacy: false } ? current : null;
        ClassicSkinGallery.SelectedItem = current is { Legacy: true } ? current : null;

        // CheckIT ships only its own skins; bitmap skins the user dropped into the skins folder show under "More skins"
        ClassicSkinPanel.Visibility = classic.Count > 0 ? Visibility.Visible : Visibility.Collapsed;

        if (_skinOptions.Count == 0)
            SkinEmpty.Text = Loc.T("TXT_WUI_SKIN_NONE", "No skins were found in the skins folder.");
        else
            SkinEmpty.Text = Loc.T("TXT_WUI_SKIN_NO_PREVIEWS", "Skin previews appear here when CheckIT opens this window.");
        SkinEmpty.Visibility = _skinOptions.Count == 0 || !previews ? Visibility.Visible : Visibility.Collapsed;

        // Auto switching: the same defaults as CheckIT (a configuration without a chosen skin follows Windows)
        bool noSkinYet = ini.Get("config", "skin_selected", "\u0001") == "\u0001";
        var autoText = ini.Get("skins", "skin_auto_adapt", "");
        _skinAutoAtLoad = autoText.Length == 0 ? noSkinYet : ini.GetBool("skins", "skin_auto_adapt", false);
        _skinLightAtLoad = NormalizeSkinName(ini.Get("skins", "skin_name_light_mode", "Daylight"));
        _skinDarkAtLoad = NormalizeSkinName(ini.Get("skins", "skin_name_dark_mode", "Aurora"));
        SkinAutoToggle.IsOn = _skinAutoAtLoad;
        FillSkinModeCombo(SkinLightCombo, _skinLightAtLoad);
        FillSkinModeCombo(SkinDarkCombo, _skinDarkAtLoad);
        SkinModesPanel.Visibility = _skinAutoAtLoad ? Visibility.Visible : Visibility.Collapsed;
        _skinUi = false;
    }

    /// <summary>skins.ini from CheckIT; without it, the skin folders themselves (names only, no previews).</summary>
    private List<SkinOption> ReadSkinList(out bool previews)
    {
        var list = new List<SkinOption>();
        previews = false;
        var path = PreviewImages.PathOf("skins.ini");
        if (path != null && File.Exists(path))
        {
            var ini = new IniFile(path);
            int count = ini.GetInt("skins", "count", 0);
            double scale = XamlRoot?.RasterizationScale ?? PreviewImages.DisplayScale;
            for (int i = 0; i < count; i++)
            {
                string section = $"skin{i}";
                var folder = NormalizeSkinName(FloatingSkin.Unquote(ini.Get(section, "folder", "")));
                if (folder.Length == 0 || list.Any(o => o.Folder.Equals(folder, StringComparison.OrdinalIgnoreCase)))
                    continue;
                var (image, w, h) = PreviewImages.Load(PreviewImages.PathOf(ini.Get(section, "preview", "")));
                if (w == 0 || h == 0)
                {
                    w = ini.GetInt(section, "width", 0);
                    h = ini.GetInt(section, "height", 0);
                }
                previews |= image != null;
                var name = FloatingSkin.Unquote(ini.Get(section, "name", ""));
                list.Add(new SkinOption
                {
                    Folder = folder,
                    Name = name.Length > 0 ? name : folder,
                    Author = FloatingSkin.Unquote(ini.Get(section, "author", "")),
                    Legacy = ini.GetBool(section, "legacy", false),
                    Preview = image,
                    PreviewMaxWidth = w > 0 ? w / scale : double.PositiveInfinity,
                    PreviewMaxHeight = h > 0 ? h / scale : double.PositiveInfinity,
                });
            }
            if (list.Count > 0)
                return list;
        }

        // No list from CheckIT: every folder with a skin.xml or skin.ini. CheckIT's own skins are drawn (skin.xml, no
        // background pictures); bitmap skins go under "More skins".
        try
        {
            if (Directory.Exists(SkinsDir))
            {
                foreach (var dir in Directory.GetDirectories(SkinsDir).OrderBy(d => Path.GetFileName(d), StringComparer.Ordinal))
                {
                    bool xml = File.Exists(Path.Combine(dir, "skin.xml"));
                    if (!xml && !File.Exists(Path.Combine(dir, "skin.ini")))
                        continue;
                    bool bitmaps = Directory.EnumerateFiles(dir, "background*").Any();
                    list.Add(new SkinOption { Folder = Path.GetFileName(dir), Name = Path.GetFileName(dir), Legacy = !xml || bitmaps });
                }
            }
        }
        catch (Exception)
        {
            // an unreadable skins folder shows the empty state
        }
        return list;
    }

    private static string NormalizeSkinName(string name)
    {
        if (name.StartsWith(@".\skins\", StringComparison.Ordinal))
            name = name[7..];
        if (name.Length > 0 && (name[0] == '\\' || name[0] == '/'))
            name = name[1..];
        return name.TrimEnd('\\', '/');
    }

    private SkinOption? FindSkin(string folder) =>
        _skinOptions.FirstOrDefault(o => o.Folder.Equals(folder, StringComparison.OrdinalIgnoreCase));

    private void FillSkinModeCombo(ComboBox combo, string selected)
    {
        combo.Items.Clear();
        foreach (var o in _skinOptions.OrderBy(o => o.Legacy))
            combo.Items.Add(new ComboBoxItem { Content = o.Name, Tag = o.Folder });
        if (selected.Length > 0 && FindSkin(selected) == null)
            combo.Items.Add(new ComboBoxItem { Content = selected, Tag = selected });   // a skin that is gone: the stored name stays
        combo.SelectedItem = combo.Items.OfType<ComboBoxItem>().FirstOrDefault(i => ((string)i.Tag).Equals(selected, StringComparison.OrdinalIgnoreCase));
    }

    private static string ComboSkin(ComboBox combo) => (combo.SelectedItem as ComboBoxItem)?.Tag as string ?? "";

    private static void SelectComboSkin(ComboBox combo, string folder)
    {
        var item = combo.Items.OfType<ComboBoxItem>().FirstOrDefault(i => ((string)i.Tag).Equals(folder, StringComparison.OrdinalIgnoreCase));
        if (item != null)
            combo.SelectedItem = item;
    }

    // ---- Saving ----

    private void SaveSkinChoice(IniFile ini)
    {
        string chosen = _skin.Name;
        if (_skinChosen && chosen.Length > 0 && !chosen.Equals(_skinAtLoad, StringComparison.Ordinal))
        {
            ini.Set("config", "skin_selected", chosen);
            _skinAtLoad = chosen;
        }
        // Written only when changed: CheckIT gives a new configuration its own defaults for these
        if (SkinAutoToggle.IsOn != _skinAutoAtLoad)
        {
            ini.Set("skins", "skin_auto_adapt", SkinAutoToggle.IsOn);
            _skinAutoAtLoad = SkinAutoToggle.IsOn;
        }
        var light = ComboSkin(SkinLightCombo);
        if (light.Length > 0 && light != _skinLightAtLoad)
        {
            ini.Set("skins", "skin_name_light_mode", light);
            _skinLightAtLoad = light;
        }
        var dark = ComboSkin(SkinDarkCombo);
        if (dark.Length > 0 && dark != _skinDarkAtLoad)
        {
            ini.Set("skins", "skin_name_dark_mode", dark);
            _skinDarkAtLoad = dark;
        }
    }

    // ---- Choosing a skin ----

    private void SkinGallery_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_skinUi || sender is not GridView gallery)
            return;
        if (gallery.SelectedItem is not SkinOption option)
        {
            // A card cannot be un-chosen (Ctrl+click): the chosen skin stays selected
            if (e.RemovedItems.Count > 0 && e.RemovedItems[0] is SkinOption kept && kept.IsCurrent)
            {
                _skinUi = true;
                gallery.SelectedItem = kept;
                _skinUi = false;
            }
            return;
        }
        ChooseSkin(option);

        // With automatic switching, the chosen skin becomes the skin of the current Windows mode
        if (SkinAutoToggle.IsOn)
        {
            _skinUi = true;
            SelectComboSkin(PreviewImages.TaskbarIsLight() ? SkinLightCombo : SkinDarkCombo, option.Folder);
            _skinUi = false;
        }
    }

    /// <summary>Marks the skin as chosen in both galleries and shows its own font, colours and labels below.</summary>
    private void ChooseSkin(SkinOption option)
    {
        _skinUi = true;
        foreach (var o in _skinOptions)
            o.IsCurrent = o == option;
        if (option.Legacy)
            SkinGallery.SelectedItem = null;
        else
            ClassicSkinGallery.SelectedItem = null;
        var gallery = option.Legacy ? ClassicSkinGallery : SkinGallery;
        if (gallery.SelectedItem != option)
            gallery.SelectedItem = option;
        _skinUi = false;

        if (!option.Folder.Equals(_skin.Name, StringComparison.OrdinalIgnoreCase))
        {
            SwitchLookTo(option.Folder);
            _skinChosen = true;
            RaiseChanged();
        }
    }

    /// <summary>The "Text and colors" and "Items" rows follow the chosen skin; edits of the previous one are kept.</summary>
    private void SwitchLookTo(string folder)
    {
        _otherSkins[_skin.Name] = new SkinState { Skin = _skin, Look = _look, AtLoad = _lookAtLoad, Stored = _lookStored };
        if (_otherSkins.TryGetValue(folder, out var state))
        {
            _otherSkins.Remove(folder);
            _skin = state.Skin;
            _look = state.Look;
            _lookAtLoad = state.AtLoad;
            _lookStored = state.Stored;
        }
        else
        {
            _skin = FloatingSkin.Load(SkinsDir, folder, _pluginItems);
            var stored = _iniForSkins != null ? _skin.Stored(_iniForSkins, _pluginItems) : null;
            _lookStored = stored != null;
            _look = stored ?? _skin.Defaults();
            _lookAtLoad = _look.Clone();
        }
        bool was = _loading;
        _loading = true;
        ShowLook();
        RowLabels.IsEnabled = !_skin.NoLabel;
        if (_skin.NoLabel)
            SwapToggle.IsOn = false;
        SetToggleRowEnabled(RowSwap, SwapToggle, !_skin.NoLabel);
        _loading = was;
    }

    private void SkinGallery_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        // Three cards a row (two when narrow), sharing the card's width
        if (sender is GridView { ItemsPanelRoot: ItemsWrapGrid grid } && e.NewSize.Width > 0)
        {
            int columns = e.NewSize.Width < 480 ? 2 : 3;
            grid.ItemWidth = Math.Floor((e.NewSize.Width - 4) / columns);
        }
    }

    private void SkinAuto_Toggled(object sender, RoutedEventArgs e)
    {
        if (_skinUi)
            return;
        SkinModesPanel.Visibility = SkinAutoToggle.IsOn ? Visibility.Visible : Visibility.Collapsed;
        if (SkinAutoToggle.IsOn)
        {
            // The skin in use becomes the skin of the current mode, so turning this on changes nothing on screen
            _skinUi = true;
            SelectComboSkin(PreviewImages.TaskbarIsLight() ? SkinLightCombo : SkinDarkCombo, _skin.Name);
            _skinUi = false;
        }
        RaiseChanged();
    }

    private void SkinModeCombo_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_skinUi || _loading)
            return;
        // The skin of the mode Windows is in now is the one to show
        bool currentMode = ReferenceEquals(sender, PreviewImages.TaskbarIsLight() ? SkinLightCombo : SkinDarkCombo);
        if (currentMode && SkinAutoToggle.IsOn && FindSkin(ComboSkin((ComboBox)sender)) is { } option)
            ChooseSkin(option);
        RaiseChanged();
    }

    private void SkinFolder_Click(object sender, RoutedEventArgs e)
    {
        var dir = SkinsDir;
        try
        {
            Directory.CreateDirectory(dir);
        }
        catch (Exception)
        {
            if (!Directory.Exists(dir))
                dir = CheckitHost.AppDir;
        }
        Process.Start(new ProcessStartInfo("explorer.exe", $"\"{dir}\"") { UseShellExecute = true });
    }
}
