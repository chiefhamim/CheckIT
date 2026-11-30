using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings.Controls;

/// <summary>A toggle switch with its "On" / "Off" state text on the left, as Windows Settings shows it.</summary>
public sealed class RowToggle : StackPanel
{
    private readonly TextBlock _state = new() { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 12, 0) };
    private readonly ToggleSwitch _switch = new();

    public event RoutedEventHandler? Toggled;

    public RowToggle()
    {
        Orientation = Orientation.Horizontal;
        VerticalAlignment = VerticalAlignment.Center;
        _switch.Style = (Style)Application.Current.Resources["BareToggleStyle"];
        _state.Style = (Style)Application.Current.Resources["RowToggleStateStyle"];
        _switch.Toggled += (s, e) => { UpdateText(); Toggled?.Invoke(this, e); };
        Children.Add(_state);
        Children.Add(_switch);
        UpdateText();
    }

    public bool IsOn
    {
        get => _switch.IsOn;
        set { _switch.IsOn = value; UpdateText(); }
    }

    /// <summary>The accessible name of the switch (the row title).</summary>
    public string Header
    {
        set => Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(_switch, value);
    }

    private void UpdateText() => _state.Text = _switch.IsOn ? Loc.T("TXT_SWITCH_ON", "On") : Loc.T("TXT_SWITCH_OFF", "Off");
}
