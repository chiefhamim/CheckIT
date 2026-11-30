using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace CheckIT.Settings.Pages;

/// <summary>Pages that are not rebuilt yet.</summary>
public sealed class PlaceholderPage : Page
{
    public PlaceholderPage(string tag)
    {
        Content = new StackPanel
        {
            Margin = new Thickness(24, 20, 24, 0),
            Children =
            {
                new TextBlock { Text = tag, Style = (Style)Application.Current.Resources["PageTitleStyle"] },
                new TextBlock { Text = "Not rebuilt yet", Style = (Style)Application.Current.Resources["PageDescriptionStyle"] },
            },
        };
    }
}
