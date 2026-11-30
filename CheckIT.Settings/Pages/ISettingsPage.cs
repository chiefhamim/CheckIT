using System;

namespace CheckIT.Settings.Pages;

/// <summary>A settings page: reads its values from config.ini, writes them back on Apply.</summary>
public interface ISettingsPage
{
    void Load(IniFile ini);
    void Save(IniFile ini);
    /// <summary>Runs after config.ini is saved (commands that are not settings, such as the start-up entry).</summary>
    void AfterApply() { }
    event EventHandler? Changed;
}

/// <summary>
/// A page that CheckIT can point at something on it: "CheckIT.Settings.exe --page &lt;tag&gt; --action &lt;action&gt;", or
/// settings_request.ini while the window is open. Called on the UI thread once the page is loaded.
/// </summary>
public interface IPageAction
{
    void RunAction(string action);
}
