using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading.Tasks;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;

namespace CheckIT.Settings;

/// <summary>
/// Review renders: --shot &lt;file.png&gt; [--theme light|dark] [--scroll N] [--advanced] [--open ComboName] renders the window's own XAML tree
/// to a PNG and exits. No screen capture involved. The Mica backdrop is replaced by its solid fallback colour.
/// </summary>
internal static class ShotMode
{
    public static void Setup(MainWindow window, Grid root)
    {
        string? path = Arg("--shot");
        if (path == null)
            return;
        string? theme = Arg("--theme");
        if (theme != null)
            root.RequestedTheme = theme == "light" ? ElementTheme.Light : ElementTheme.Dark;
        // The window draws its own solid theme surfaces (MainWindow.xaml Root), so the render needs no backdrop stand-in
        root.Loaded += async (s, e) =>
        {
            await Task.Delay(800);
            if (window.CurrentPage is Pages.GeneralPage gp && App.Args.Contains("--advanced"))
                gp.BringIntoView("RowInterval");
            // Every page names its ScrollViewer "Scroller"
            if (double.TryParse(Arg("--scroll"), out double y) && window.CurrentPage?.FindName("Scroller") is ScrollViewer sv)
                sv.ChangeView(null, y, null, true);
            // --open <ComboBox name>: open that drop-down and also render its list (popups are outside the window tree) to <shot>_list.png
            string? open = Arg("--open");
            if (open != null && window.CurrentPage?.FindName(open) is ComboBox combo)
            {
                combo.StartBringIntoView();
                await Task.Delay(300);
                combo.IsDropDownOpen = true;
            }
            await Task.Delay(900);
            try
            {
                await Render(root, path);
                if (open != null)
                {
                    foreach (var popup in VisualTreeHelper.GetOpenPopupsForXamlRoot(root.XamlRoot))
                    {
                        if (popup.Child is FrameworkElement child && child.ActualHeight > 40)
                        {
                            await Render(child, Path.ChangeExtension(path, null) + "_list.png");
                            break;
                        }
                    }
                }
            }
            catch (Exception ex)
            {
                File.WriteAllText(path + ".err.txt", ex.ToString());
            }
            Application.Current.Exit();
        };
    }

    private static string? Arg(string name)
    {
        var a = App.Args;
        for (int i = 0; i + 1 < a.Length; i++)
            if (a[i] == name)
                return a[i + 1];
        return null;
    }

    private static async Task Render(UIElement element, string path)
    {
        var rtb = new RenderTargetBitmap();
        await rtb.RenderAsync(element);
        var pixels = (await rtb.GetPixelsAsync()).ToArray();
        using var stream = new InMemoryRandomAccessStream();
        var encoder = await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, stream);
        double dpi = element.XamlRoot.RasterizationScale * 96;
        encoder.SetPixelData(BitmapPixelFormat.Bgra8, BitmapAlphaMode.Premultiplied, (uint)rtb.PixelWidth, (uint)rtb.PixelHeight, dpi, dpi, pixels);
        await encoder.FlushAsync();
        stream.Seek(0);
        var bytes = new byte[stream.Size];
        await stream.ReadAsync(bytes.AsBuffer(), (uint)stream.Size, InputStreamOptions.None);
        File.WriteAllBytes(path, bytes);
    }
}
