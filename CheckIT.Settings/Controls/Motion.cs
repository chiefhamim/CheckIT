using System;
using System.Numerics;
using Microsoft.UI.Composition;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Hosting;
using Microsoft.UI.Xaml.Media.Animation;

namespace CheckIT.Settings.Controls;

/// <summary>
/// Windows 11 motion for the settings window, run on the compositor thread so it stays smooth while XAML lays out:
/// the page entrance (fade + rise, like Settings' "drill in"), and show/hide of rows that appear on demand (fade +
/// small rise in, quick fade out) with the cards below gliding to their new place instead of jumping.
/// Everything is skipped when Windows' "Animation effects" is off.
/// </summary>
public static class Motion
{
    // Fluent "decelerate" (fast out of the gate, long soft landing) and the standard fade timings
    private static readonly Vector2 DecelerateA = new(0.1f, 0.9f), DecelerateB = new(0.2f, 1f);
    private static readonly TimeSpan EntranceDuration = TimeSpan.FromMilliseconds(360);
    private static readonly TimeSpan FadeInDuration = TimeSpan.FromMilliseconds(180);
    private static readonly TimeSpan FadeOutDuration = TimeSpan.FromMilliseconds(110);

    private static readonly Windows.UI.ViewManagement.UISettings Ui = new();
    public static bool Enabled => Ui.AnimationsEnabled;

    /// <summary>The newly shown page fades in and rises into place.</summary>
    public static void PageEntrance(UIElement page)
    {
        var visual = ElementCompositionPreview.GetElementVisual(page);
        var compositor = visual.Compositor;
        if (!Enabled)
        {
            visual.Opacity = 1f;
            return;
        }
        ElementCompositionPreview.SetIsTranslationEnabled(page, true);
        var ease = compositor.CreateCubicBezierEasingFunction(DecelerateA, DecelerateB);

        var rise = compositor.CreateVector3KeyFrameAnimation();
        rise.InsertKeyFrame(0f, new Vector3(0f, 28f, 0f));
        rise.InsertKeyFrame(1f, Vector3.Zero, ease);
        rise.Duration = EntranceDuration;

        var fade = compositor.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0f, 0f);
        fade.InsertKeyFrame(1f, 1f, compositor.CreateLinearEasingFunction());
        fade.Duration = FadeInDuration;

        visual.StartAnimation("Translation", rise);
        visual.StartAnimation("Opacity", fade);
    }

    /// <summary>
    /// Rows that are shown or hidden by code (Visibility) animate in and out, and their siblings slide to the new
    /// layout. Call once per element after InitializeComponent.
    /// </summary>
    public static void AnimateVisibility(params UIElement[] elements)
    {
        foreach (var element in elements)
        {
            if (element == null)
                continue;
            var compositor = ElementCompositionPreview.GetElementVisual(element).Compositor;
            ElementCompositionPreview.SetIsTranslationEnabled(element, true);
            var ease = compositor.CreateCubicBezierEasingFunction(DecelerateA, DecelerateB);

            var show = compositor.CreateAnimationGroup();
            var showFade = compositor.CreateScalarKeyFrameAnimation();
            showFade.Target = "Opacity";
            showFade.InsertKeyFrame(0f, 0f);
            showFade.InsertKeyFrame(1f, 1f, compositor.CreateLinearEasingFunction());
            showFade.DelayTime = TimeSpan.FromMilliseconds(60);   // let the rows below make room first
            showFade.DelayBehavior = AnimationDelayBehavior.SetInitialValueBeforeDelay;
            showFade.Duration = FadeInDuration;
            var showRise = compositor.CreateVector3KeyFrameAnimation();
            showRise.Target = "Translation";
            showRise.InsertKeyFrame(0f, new Vector3(0f, -8f, 0f));
            showRise.InsertKeyFrame(1f, Vector3.Zero, ease);
            showRise.Duration = EntranceDuration;
            show.Add(showFade);
            show.Add(showRise);

            var hide = compositor.CreateScalarKeyFrameAnimation();
            hide.Target = "Opacity";
            hide.InsertKeyFrame(1f, 0f, compositor.CreateLinearEasingFunction());
            hide.Duration = FadeOutDuration;

            if (Enabled)
            {
                ElementCompositionPreview.SetImplicitShowAnimation(element, show);
                ElementCompositionPreview.SetImplicitHideAnimation(element, hide);
            }

            if (element is FrameworkElement fe && fe.Parent is Panel parent)
                GlideChildren(parent);
        }
    }

    /// <summary>The panel's children move to their new place smoothly when a sibling appears or disappears.</summary>
    public static void GlideChildren(Panel panel)
    {
        if (!Enabled)
            return;
        panel.ChildrenTransitions ??= new TransitionCollection();
        foreach (var t in panel.ChildrenTransitions)
            if (t is RepositionThemeTransition)
                return;
        panel.ChildrenTransitions.Add(new RepositionThemeTransition { IsStaggeringEnabled = false });
    }
}
