using System;
using System.IO;
using Microsoft.UI.Xaml.Media.Imaging;

namespace CheckIT.Settings;

/// <summary>
/// The preview pictures CheckIT renders into &lt;config dir&gt;\style_previews before it starts this app (taskbar styles,
/// skins, notification area icons) and the small data files that describe them.
/// </summary>
public static class PreviewImages
{
    public static string Dir => Path.Combine(CheckitHost.ConfigDir, "style_previews");

    /// <summary>A file in the previews folder, or null when the name is empty or tries to leave the folder.</summary>
    public static string? PathOf(string fileName)
    {
        if (string.IsNullOrWhiteSpace(fileName))
            return null;
        var name = Path.GetFileName(fileName.Trim());
        return name.Length == 0 ? null : Path.Combine(Dir, name);
    }

    /// <summary>
    /// The picture and its size in pixels. Read from the bytes, not the path: CheckIT rewrites the files every time it
    /// opens this app and the image cache would keep the old ones.
    /// </summary>
    public static (BitmapImage? Image, int Width, int Height) Load(string? path)
    {
        if (path == null)
            return (null, 0, 0);
        try
        {
            if (!File.Exists(path))
                return (null, 0, 0);
            var bytes = File.ReadAllBytes(path);
            var (w, h) = PngSize(bytes);
            var bitmap = new BitmapImage();
            using var stream = new MemoryStream(bytes);
            bitmap.SetSource(stream.AsRandomAccessStream());
            return (bitmap, w, h);
        }
        catch (Exception)
        {
            return (null, 0, 0);
        }
    }

    /// <summary>Width and height from the PNG header (IHDR); 0, 0 for anything else.</summary>
    private static (int, int) PngSize(byte[] b)
    {
        if (b.Length < 24 || b[0] != 0x89 || b[1] != (byte)'P' || b[2] != (byte)'N' || b[3] != (byte)'G')
            return (0, 0);
        int w = (b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19];
        int h = (b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23];
        return w > 0 && h > 0 && w < 100000 && h < 100000 ? (w, h) : (0, 0);
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern uint GetDpiForSystem();

    /// <summary>Pixels per DIP of the main display. Pages load before they are on screen, so XamlRoot is not there yet.</summary>
    public static double DisplayScale
    {
        get
        {
            try
            {
                uint dpi = GetDpiForSystem();
                return dpi >= 96 ? dpi / 96.0 : 1.0;
            }
            catch (Exception)
            {
                return 1.0;
            }
        }
    }

    /// <summary>Whether the taskbar (and so the notification area) is light: HKCU ...\Themes\Personalize SystemUsesLightTheme.</summary>
    public static bool TaskbarIsLight()
    {
        try
        {
            using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize");
            return key?.GetValue("SystemUsesLightTheme") is int v && v != 0;
        }
        catch (Exception)
        {
            return false;
        }
    }
}
