using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Pages;

/// <summary>Helpers of the Network &amp; usage and Logging pages (page-private: not a shared service).</summary>
internal static class NetLogHelpers
{
    /// <summary>A list section of settings_context.ini (count = N, item0 = ...); empty when the file or section is missing.</summary>
    public static List<string> ReadContextList(string section)
    {
        var list = new List<string>();
        var ini = ReadContext();
        if (ini == null)
            return list;
        int count = ini.GetInt(section, "count", 0);
        for (int i = 0; i < count; i++)
        {
            var v = ini.Get(section, $"item{i}", "");
            if (v.Length > 0)
                list.Add(v);
        }
        return list;
    }

    /// <summary>settings_context.ini, or null when CheckIT has not written it.</summary>
    public static IniFile? ReadContext()
    {
        var path = Path.Combine(CheckitHost.ConfigDir, "settings_context.ini");
        return File.Exists(path) ? new IniFile(path) : null;
    }

    /// <summary>CCommon::DataSizeToString(size, with_space = true): binary multiples, KB/MB/GB/TB.</summary>
    public static string DataSize(ulong size)
    {
        var c = System.Globalization.CultureInfo.InvariantCulture;
        if (size < 1024 * 10)
            return (size / 1024.0).ToString("0.00", c) + " KB";
        if (size < 1024 * 1024)
            return (size / 1024.0).ToString("0.0", c) + " KB";
        if (size < 1024 * 1024 * 1024)
            return (size / 1024.0 / 1024.0).ToString("0.00", c) + " MB";
        if (size < 1024UL * 1024 * 1024 * 1024)
            return (size / 1024.0 / 1024.0 / 1024.0).ToString("0.00", c) + " GB";
        return (size / 1024.0 / 1024.0 / 1024.0 / 1024.0).ToString("0.00", c) + " TB";
    }

    /// <summary>A config.ini string as CIniHelper::GetString returns it (one surrounding quote or '$' removed).</summary>
    public static string IniString(IniFile ini, string section, string key, string fallback = "")
    {
        var s = ini.Get(section, key, fallback);
        if (s.Length > 0 && (s[0] == '"' || s[0] == '$'))
            s = s[1..];
        if (s.Length > 0 && (s[^1] == '"' || s[^1] == '$'))
            s = s[..^1];
        return s;
    }

    /// <summary>A string as CIniHelper::WriteString stores it (quoted when it starts or ends with a space).</summary>
    public static string IniQuote(string s) => s.Length > 0 && (s[0] == ' ' || s[^1] == ' ') ? $"\"{s}\"" : s;

    public static IntPtr WindowHandle() =>
        App.Window != null ? WinRT.Interop.WindowNative.GetWindowHandle(App.Window) : IntPtr.Zero;

    public static void OpenInExplorer(string folder) =>
        Process.Start(new ProcessStartInfo("explorer.exe", $"\"{folder}\"") { UseShellExecute = true });

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string? cls, string? title);

    /// <summary>Whether CheckIT.exe is running (its main window, the target of CheckitHost.Send).</summary>
    public static bool IsCheckitRunning() => FindWindowW("CheckIT_prDCPu62EzpB9pxI", null) != IntPtr.Zero;

    /// <summary>Selects another page in the settings window (the navigation item with that tag).</summary>
    public static void GoToPage(DependencyObject from, string tag)
    {
        for (var p = VisualTreeHelper.GetParent(from); p != null; p = VisualTreeHelper.GetParent(p))
        {
            if (p is NavigationView nav)
            {
                var item = nav.MenuItems.OfType<NavigationViewItem>().FirstOrDefault(i => (string)i.Tag == tag);
                if (item != null)
                    nav.SelectedItem = item;
                return;
            }
        }
    }

    public static int Num(NumberBox box, int fallback) => double.IsNaN(box.Value) ? fallback : (int)Math.Round(box.Value);
}
