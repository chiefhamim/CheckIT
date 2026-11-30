using System;
using System.IO;
using System.Threading.Tasks;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Graphics.Imaging;
using Windows.UI;

namespace CheckIT.Settings.Pages;

/// <summary>One card of the Style gallery: the name, a one-line description and CheckIT's own rendering of the style.</summary>
public sealed class StyleOption
{
    public int Index { get; init; }
    public string Name { get; init; } = "";
    public string Description { get; init; } = "";
    public ImageSource? Preview { get; init; }
    public Brush? Backdrop { get; init; }           // the taskbar colour the preview was drawn on (its corner pixel)
    public double FitHeight { get; init; } = 48;    // never larger than the widget really is (the PNG is 2x)
    public Visibility NoPreviewVisibility => Preview == null ? Visibility.Visible : Visibility.Collapsed;
    public override string ToString() => Name;
}

public sealed partial class TaskbarPage
{
    // Order = TaskbarStyle enum = [task_bar] taskbar_style
    private static readonly (string Key, string Name, string DescKey, string Desc)[] Styles =
    {
        ("IDS_TASKBAR_STYLE_CLASSIC", "Classic", "TXT_WUI_STYLE_DESC_CLASSIC", "Label and value columns"),
        ("IDS_TASKBAR_STYLE_TILES", "Tiles", "TXT_WUI_STYLE_DESC_TILES", "A tinted tile per device"),
        ("IDS_TASKBAR_STYLE_RINGS", "Rings", "TXT_WUI_STYLE_DESC_RINGS", "Ring gauges, value inside"),
        ("IDS_TASKBAR_STYLE_CAPSULE", "Capsule", "TXT_WUI_STYLE_DESC_CAPSULE", "One pill, an icon each"),
        ("IDS_TASKBAR_STYLE_BARS", "Bars", "TXT_WUI_STYLE_DESC_BARS", "Values over thin level bars"),
        ("IDS_TASKBAR_STYLE_SPARKLINE", "Sparkline", "TXT_WUI_STYLE_DESC_SPARKLINE", "A 60-second graph each"),
        ("IDS_TASKBAR_STYLE_MINIMAL", "Minimal", "TXT_WUI_STYLE_DESC_MINIMAL", "A colour dot and the value"),
        ("IDS_TASKBAR_STYLE_GAUGE", "Gauge", "TXT_WUI_STYLE_DESC_GAUGE", "Half-circle meters"),
        ("IDS_TASKBAR_STYLE_METER", "Meter", "TXT_WUI_STYLE_DESC_METER", "10-segment level meters"),
        ("IDS_TASKBAR_STYLE_COLUMNS", "Columns", "TXT_WUI_STYLE_DESC_COLUMNS", "Slim vertical level bars"),
    };

    private static int StyleCount => Styles.Length;

    /// <summary>Fills the gallery; CheckIT writes style&lt;N&gt;.png into &lt;config&gt;\style_previews just before it starts this app.</summary>
    private void FillStyleCombo()
    {
        string dir = Path.Combine(CheckitHost.ConfigDir, "style_previews");
        StyleGallery.Items.Clear();
        for (int i = 0; i < Styles.Length; i++)
        {
            var s = Styles[i];
            string file = Path.Combine(dir, $"style{i}.png");
            byte[]? bytes = null;
            try { if (File.Exists(file)) bytes = File.ReadAllBytes(file); } catch { }
            var (corner, height) = bytes != null ? Probe(bytes) : (null, 0);
            StyleGallery.Items.Add(new StyleOption
            {
                Index = i,
                Name = Loc.T(s.Key, s.Name),
                Description = Loc.T(s.DescKey, s.Desc),
                Preview = bytes != null ? LoadPreview(bytes) : null,
                Backdrop = corner.HasValue ? new SolidColorBrush(corner.Value) : (Brush)Application.Current.Resources["SubtleFillColorSecondaryBrush"],
                FitHeight = height > 0 ? height / 2.0 : 48,
            });
        }
    }

    // Two columns that share the card's width
    private void StyleGallery_SizeChanged(object sender, SizeChangedEventArgs e)
    {
        if (StyleGallery.ItemsPanelRoot is ItemsWrapGrid grid && e.NewSize.Width > 0)
            grid.ItemWidth = Math.Floor((e.NewSize.Width - 4) / 2);
    }

    // The corner pixel (the taskbar colour behind the widget) and the pixel height
    private static (Color?, int) Probe(byte[] bytes)
    {
        try
        {
            return Task.Run(async () =>
            {
                using var stream = new MemoryStream(bytes).AsRandomAccessStream();
                var decoder = await BitmapDecoder.CreateAsync(stream);
                var pixels = await decoder.GetPixelDataAsync(BitmapPixelFormat.Bgra8, BitmapAlphaMode.Straight,
                    new BitmapTransform(), ExifOrientationMode.IgnoreExifOrientation, ColorManagementMode.DoNotColorManage);
                var p = pixels.DetachPixelData();
                Color? c = p.Length >= 4 ? ColorHelper.FromArgb(255, p[2], p[1], p[0]) : null;
                return (c, (int)decoder.PixelHeight);
            }).GetAwaiter().GetResult();
        }
        catch
        {
            return (null, 0);
        }
    }

    private static ImageSource? LoadPreview(byte[] bytes)
    {
        try
        {
            // From the bytes: CheckIT rewrites the files on every open, and the image cache would keep the old ones
            var bitmap = new BitmapImage();
            using var stream = new MemoryStream(bytes);
            bitmap.SetSource(stream.AsRandomAccessStream());
            return bitmap;
        }
        catch
        {
            return null;
        }
    }
}
