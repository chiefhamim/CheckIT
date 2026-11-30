using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.ApplicationModel.DataTransfer;

namespace CheckIT.Settings.Pages;

/// <summary>"About": CheckIT's version (from CheckIT.exe), credits and licence. It holds no settings.</summary>
public sealed partial class AboutPage : Page, ISettingsPage
{
    private string _version = "";       // "1.1.0 (x64)"
    private string _built = "";         // "28-Nov-26 13:48:39"

    // No settings on this page: nothing ever changes
    public event EventHandler? Changed { add { } remove { } }

    public AboutPage()
    {
        InitializeComponent();
        NavigationCacheMode = Microsoft.UI.Xaml.Navigation.NavigationCacheMode.Required;
        Localize();
        try
        {
            LogoImage.Source = new BitmapImage(new Uri(Path.Combine(AppContext.BaseDirectory, "Assets", "logo-128.png")));
        }
        catch (Exception)
        {
            // no logo file: the name and version still show
        }
        ReadVersion();
    }

    public static IEnumerable<(string Text, string Anchor)> SearchEntries() => new[]
    {
        (Loc.T("TXT_SETTINGS_COPY_VERSION", "Copy version info"), "RowProduct"),
        (Loc.T("TXT_SETTINGS_CREDITS", "Credits"), "HdrCredits"),
        (Loc.T("TXT_SETTINGS_LICENSE", "Licence"), "HdrLicense"),
    };

    private void Localize()
    {
        PageTitle.Text = Loc.T("TXT_SETTINGS_PAGE_ABOUT", "About");
        PageDesc.Text = Loc.T("TXT_SETTINGS_PAGE_ABOUT_DESC", PageDesc.Text);
        DescText.Text = Loc.T("TXT_SETTINGS_ABOUT_DESC", DescText.Text);
        CopyButton.Content = Loc.T("TXT_SETTINGS_COPY_VERSION", "Copy version info");
        HdrCredits.Text = Loc.T("TXT_SETTINGS_CREDITS", HdrCredits.Text);
        CreditLhm.Text = Loc.T("TXT_SETTINGS_CREDIT_LHM", CreditLhm.Text);
        CreditOther.Text = Loc.T("TXT_SETTINGS_CREDIT_OTHER", CreditOther.Text);
        LinkLhmText.Text = Loc.T("TXT_SETTINGS_LINK_LHM", LinkLhmText.Text);
        HdrLicense.Text = Loc.T("TXT_SETTINGS_LICENSE", HdrLicense.Text);
        LicenseText.Text = Loc.T("TXT_SETTINGS_LICENSE_TEXT", LicenseText.Text);
    }

    public void Load(IniFile ini) { }

    public void Save(IniFile ini) { }

    // ---- Version: CheckIT.exe's file version, its architecture and its build time ----

    private void ReadVersion()
    {
        var exe = Path.Combine(CheckitHost.AppDir, "CheckIT.exe");
        if (File.Exists(exe))
        {
            try
            {
                var info = FileVersionInfo.GetVersionInfo(exe);
                _version = $"{info.FileMajorPart}.{info.FileMinorPart}.{info.FileBuildPart}";
                if (info.FilePrivatePart != 0)
                    _version += $".{info.FilePrivatePart}";
            }
            catch (Exception)
            {
            }
            var arch = MachineName(exe);
            if (arch.Length > 0)
                _version += $" ({arch})";
            _built = CompileTime(exe);
            if (_built.Length == 0)
            {
                try { _built = File.GetLastWriteTime(exe).ToString("dd-MMM-yy HH:mm:ss", CultureInfo.InvariantCulture); }
                catch (Exception) { }
            }
        }
        if (_version.Length == 0)
            _version = "?";
        VersionText.Text = _built.Length > 0
            ? Loc.Clean(Loc.T("TXT_SETTINGS_ABOUT_VERSION", "Version <%1%>, built <%2%>"), _version, _built)
            : Loc.Clean(Loc.T("TXT_WUI_ABOUT_VERSION_ONLY", "Version <%1%>"), _version);
    }

    /// <summary>"x64" / "Arm64" / "x86" from the PE header (CheckIT shows the platform after the version).</summary>
    private static string MachineName(string exe)
    {
        try
        {
            using var fs = File.OpenRead(exe);
            using var br = new BinaryReader(fs);
            fs.Position = 0x3C;
            fs.Position = br.ReadInt32() + 4;
            return br.ReadUInt16() switch { 0x8664 => "x64", 0xAA64 => "Arm64", 0x014C => "x86", _ => "" };
        }
        catch (Exception)
        {
            return "";
        }
    }

    // The build time CheckIT shows: its TEXT resource IDR_COMPILE_TIME (329), "28-Nov-26 \r\n13:48:39 \r\n"
    private const int IDR_COMPILE_TIME = 329;
    private const uint LOAD_LIBRARY_AS_DATAFILE = 0x02, LOAD_LIBRARY_AS_IMAGE_RESOURCE = 0x20;

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr LoadLibraryExW(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll")]
    private static extern bool FreeLibrary(IntPtr module);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindResourceW(IntPtr module, IntPtr name, string type);
    [DllImport("kernel32.dll")]
    private static extern uint SizeofResource(IntPtr module, IntPtr res);
    [DllImport("kernel32.dll")]
    private static extern IntPtr LoadResource(IntPtr module, IntPtr res);
    [DllImport("kernel32.dll")]
    private static extern IntPtr LockResource(IntPtr data);

    private static string CompileTime(string exe)
    {
        IntPtr module = LoadLibraryExW(exe, IntPtr.Zero, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (module == IntPtr.Zero)
            return "";
        try
        {
            IntPtr res = FindResourceW(module, (IntPtr)IDR_COMPILE_TIME, "TEXT");
            if (res == IntPtr.Zero)
                return "";
            uint size = SizeofResource(module, res);
            IntPtr data = LockResource(LoadResource(module, res));
            if (data == IntPtr.Zero || size == 0)
                return "";
            var bytes = new byte[size];
            Marshal.Copy(data, bytes, 0, (int)size);
            // As CheckIT: line breaks removed, then the last character (the trailing space) dropped
            var s = Encoding.ASCII.GetString(bytes).TrimEnd('\0').Replace("\r\n", "");
            return s.Length > 0 ? s[..^1].Trim() : "";
        }
        catch (Exception)
        {
            return "";
        }
        finally
        {
            FreeLibrary(module);
        }
    }

    private void Copy_Click(object sender, RoutedEventArgs e)
    {
        // Same text as CheckIT: "CheckIT <version>\r\n<build time>\r\nWindows <major>.<minor>.<build>"
        var os = Environment.OSVersion.Version;
        var text = $"CheckIT {_version}\r\n{_built}\r\nWindows {os.Major}.{os.Minor}.{os.Build}";
        try
        {
            var package = new DataPackage();
            package.SetText(text);
            Clipboard.SetContent(package);
            Clipboard.Flush();
        }
        catch (Exception)
        {
            _ = new ContentDialog
            {
                XamlRoot = XamlRoot,
                Style = (Style)Application.Current.Resources["DefaultContentDialogStyle"],
                RequestedTheme = ActualTheme,
                Content = Loc.T("IDS_COPY_TO_CLIPBOARD_FAILED", "Copy to clipboard failed!"),
                CloseButtonText = Loc.T("TXT_OK", "OK"),
            }.ShowAsync();
        }
    }
}
