using System;
using Microsoft.UI.Xaml;

namespace CheckIT.Settings;

public partial class App : Application
{
    public static MainWindow? Window { get; private set; }
    public static string[] Args { get; private set; } = Array.Empty<string>();

    public App()
    {
        InitializeComponent();
        UnhandledException += (s, e) =>
        {
            try
            {
                System.IO.File.AppendAllText(System.IO.Path.Combine(System.IO.Path.GetTempPath(), "CheckIT.Settings.log"),
                    $"{DateTime.Now:s} {e.Exception}\r\n{e.Message}\r\n");
            }
            catch { }
        };
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        Args = Environment.GetCommandLineArgs()[1..];
        CheckitHost.Resolve(Args);
        var ini = new IniFile(CheckitHost.ConfigPath);
        var lang = ini.Get("general", "language", "").Split('|')[0];
        Loc.Load(CheckitHost.LanguageDir, lang);

        string page = "general";
        string? action = null;
        for (int i = 0; i + 1 < Args.Length; i++)
        {
            if (Args[i] == "--page")
                page = Args[i + 1];
            else if (Args[i] == "--action")
                action = Args[i + 1];
        }

        Window = new MainWindow(page, action);
        Window.Activate();
    }
}
