using System.Collections.Generic;
using CommunityToolkit.WinUI.Controls;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings;

/// <summary>
/// Gives an accessible name to the controls of a settings row that have none (switches, number boxes, drop-downs,
/// sliders, text boxes): the row's title. Screen readers otherwise announce only "toggle switch" or "edit".
/// Controls that already have a name, or text of their own (check boxes, radio buttons, buttons), are left alone.
/// </summary>
internal static class AccessibleNames
{
    public static void Apply(DependencyObject root)
    {
        foreach (var card in Descendants<SettingsCard>(root))
        {
            if (card.Header is not string header || string.IsNullOrWhiteSpace(header))
                continue;
            foreach (var control in Descendants<Control>(card, stopAt: c => c is SettingsCard && !ReferenceEquals(c, card)))
            {
                if (control is not (ToggleSwitch or NumberBox or ComboBox or Slider or TextBox or AutoSuggestBox))
                    continue;
                if (!string.IsNullOrEmpty(AutomationProperties.GetName(control)))
                    continue;
                if (control is ToggleSwitch { Header: string h } && !string.IsNullOrEmpty(h))
                    continue;
                AutomationProperties.SetName(control, header);
            }
        }
    }

    private static IEnumerable<T> Descendants<T>(DependencyObject root, System.Func<DependencyObject, bool>? stopAt = null) where T : DependencyObject
    {
        var stack = new Stack<DependencyObject>();
        stack.Push(root);
        while (stack.Count > 0)
        {
            var node = stack.Pop();
            int count = VisualTreeHelper.GetChildrenCount(node);
            for (int i = 0; i < count; i++)
            {
                var child = VisualTreeHelper.GetChild(node, i);
                if (child is T match)
                    yield return match;
                if (stopAt == null || !stopAt(child))
                    stack.Push(child);
            }
        }
    }
}
