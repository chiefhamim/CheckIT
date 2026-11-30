using System;
using System.IO;
using System.Runtime.InteropServices;

namespace CheckIT.Settings;

/// <summary>
/// Where CheckIT lives and keeps its files, and the channel to the running CheckIT.exe.
/// The settings app sits in "&lt;CheckIT folder&gt;\Settings\"; --checkit-dir overrides that.
/// </summary>
public static class CheckitHost
{
    public static string AppDir { get; private set; } = "";
    public static string ConfigDir { get; private set; } = "";
    public static string ConfigPath => System.IO.Path.Combine(ConfigDir, "config.ini");
    public static string GlobalConfigPath => System.IO.Path.Combine(AppDir, "global_cfg.ini");
    public static string LanguageDir => System.IO.Path.Combine(AppDir, "language");
    public static string AppDataDir => System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "CheckIT");
    public static bool PortableMode { get; private set; }

    public static void Resolve(string[] args)
    {
        string? dir = null;
        for (int i = 0; i + 1 < args.Length; i++)
            if (args[i] == "--checkit-dir")
                dir = args[i + 1];
        if (dir == null)
        {
            var baseDir = AppContext.BaseDirectory.TrimEnd('\\');
            var parent = Directory.GetParent(baseDir)?.FullName;
            dir = parent != null && File.Exists(System.IO.Path.Combine(parent, "CheckIT.exe")) ? parent : baseDir;
        }
        AppDir = dir;

        // Same rule as CheckIT: global_cfg.ini [config] portable_mode; without the file, AppData wins when it has a config.ini
        bool portableDefault = !File.Exists(System.IO.Path.Combine(AppDataDir, "config.ini"));
        PortableMode = File.Exists(GlobalConfigPath)
            ? new IniFile(GlobalConfigPath).GetBool("config", "portable_mode", portableDefault)
            : portableDefault;
        ConfigDir = PortableMode ? AppDir : AppDataDir;
    }

    public static void SetPortableMode(bool portable)
    {
        var ini = new IniFile(GlobalConfigPath);
        ini.Set("config", "portable_mode", portable);
        ini.Save();
    }

    // ---- Commands to the running CheckIT: WM_COPYDATA, dwData 'CKIT', UTF-16 text ----
    private const int WM_COPYDATA = 0x004A;
    private const uint CopyDataId = 0x434B4954;

    [StructLayout(LayoutKind.Sequential)]
    private struct COPYDATASTRUCT { public IntPtr dwData; public int cbData; public IntPtr lpData; }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowW(string? cls, string? title);

    [DllImport("user32.dll")]
    private static extern bool AllowSetForegroundWindow(int processId);
    [DllImport("user32.dll")]
    private static extern IntPtr SendMessageTimeoutW(IntPtr hwnd, int msg, IntPtr wParam, ref COPYDATASTRUCT lParam, uint flags, uint timeout, out IntPtr result);

    /// <summary>"reload", "autorun:1", "autorun:0", "autorun:repair"</summary>
    public static bool Send(string command)
    {
        IntPtr hwnd = FindWindowW("CheckIT_prDCPu62EzpB9pxI", null);
        AllowSetForegroundWindow(-1);   // ASFW_ANY: CheckIT may bring up its own dialog for the command
        if (hwnd == IntPtr.Zero)
            return false;
        IntPtr text = Marshal.StringToHGlobalUni(command);
        try
        {
            var cds = new COPYDATASTRUCT { dwData = (IntPtr)CopyDataId, cbData = (command.Length + 1) * 2, lpData = text };
            return SendMessageTimeoutW(hwnd, WM_COPYDATA, IntPtr.Zero, ref cds, 0x0002 /*SMTO_ABORTIFHUNG*/, 5000, out var result) != IntPtr.Zero
                && result != IntPtr.Zero;
        }
        finally
        {
            Marshal.FreeHGlobal(text);
        }
    }

    /// <summary>Whether Windows starts this CheckIT at sign-in (the registry entry CheckIT writes).</summary>
    public static bool IsAutoRunRegistered()
    {
        var exe = System.IO.Path.Combine(AppDir, "CheckIT.exe");
        using var key = Microsoft.Win32.Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run");
        var value = key?.GetValue("CheckIT") as string;
        if (!string.IsNullOrEmpty(value) && value.Trim('"').Equals(exe, StringComparison.OrdinalIgnoreCase))
            return true;
        // CheckIT running as administrator starts through Task Scheduler instead (auto_start_helper.cpp)
        return AutoRunTaskCommand()?.Equals(exe, StringComparison.OrdinalIgnoreCase) == true;
    }

    /// <summary>The program of the "\CheckIT\Autorun for &lt;user&gt;" scheduled task, or null when there is none.</summary>
    private static string? AutoRunTaskCommand()
    {
        try
        {
            var psi = new System.Diagnostics.ProcessStartInfo("schtasks.exe",
                $"/query /tn \"\\CheckIT\\Autorun for {Environment.UserName}\" /xml")
            {
                UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true,
            };
            using var p = System.Diagnostics.Process.Start(psi);
            if (p == null)
                return null;
            var xml = p.StandardOutput.ReadToEnd();
            p.WaitForExit(3000);
            if (p.ExitCode != 0)
                return null;
            var m = System.Text.RegularExpressions.Regex.Match(xml, @"<Command>\s*""?([^<""]+)""?\s*</Command>");
            return m.Success ? m.Groups[1].Value.Trim() : null;
        }
        catch
        {
            return null;
        }
    }
}
