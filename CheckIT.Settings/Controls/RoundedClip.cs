using System.Numerics;
using Microsoft.UI.Composition;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Hosting;

namespace CheckIT.Settings.Controls;

/// <summary>
/// Clips an element to a rounded rectangle. NumberBox with inline spin buttons draws its right side square;
/// this gives it the same 4 px corners as the ComboBox and TextBox around it.
/// </summary>
public static class RoundedClip
{
    public static readonly DependencyProperty RadiusProperty = DependencyProperty.RegisterAttached(
        "Radius", typeof(double), typeof(RoundedClip), new PropertyMetadata(0.0, OnRadiusChanged));

    public static double GetRadius(DependencyObject o) => (double)o.GetValue(RadiusProperty);
    public static void SetRadius(DependencyObject o, double value) => o.SetValue(RadiusProperty, value);

    private static void OnRadiusChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
    {
        if (d is not FrameworkElement fe) return;
        fe.SizeChanged -= OnSizeChanged;
        fe.SizeChanged += OnSizeChanged;
        Apply(fe);
    }

    private static void OnSizeChanged(object sender, SizeChangedEventArgs e) => Apply((FrameworkElement)sender);

    private static void Apply(FrameworkElement fe)
    {
        double r = GetRadius(fe);
        var visual = ElementCompositionPreview.GetElementVisual(fe);
        if (r <= 0 || fe.ActualWidth <= 0 || fe.ActualHeight <= 0)
        {
            if (r <= 0) visual.Clip = null;
            return;
        }
        var c = visual.Compositor;
        var geometry = c.CreateRoundedRectangleGeometry();
        geometry.Size = new Vector2((float)fe.ActualWidth, (float)fe.ActualHeight);
        geometry.CornerRadius = new Vector2((float)r, (float)r);
        visual.Clip = c.CreateGeometricClip(geometry);
    }
}
