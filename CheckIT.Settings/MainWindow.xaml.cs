using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using CheckIT.Settings.Pages;
using Microsoft.UI;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace CheckIT.Settings;

public sealed partial class MainWindow : Window
{
    private readonly IniFile _ini;
    private readonly Dictionary<string, Page> _pages = new();
    private bool _closing;      // set when the window starts closing: no more work queued against its XAML tree
    private readonly List<(string Text, string Page, string? Anchor)> _searchIndex = new();
    private bool _dirty;

    private SettingsRequest? _request;

    public MainWindow(string startPage, string? startAction = null)
    {
        InitializeComponent();
        _ini = new IniFile(CheckitHost.ConfigPath);

        Title = Loc.T("TXT_SETTINGS_TITLE", "CheckIT Settings");
        TitleText.Text = Title;
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(AppTitleBar);
        SystemBackdrop = new MicaBackdrop();
        AppWindow.SetIcon(System.IO.Path.Combine(AppContext.BaseDirectory, "Assets", "CheckIT.ico"));
        AppWindow.TitleBar.PreferredHeightOption = TitleBarHeightOption.Standard;
        AppWindow.TitleBar.ButtonBackgroundColor = Colors.Transparent;
        AppWindow.TitleBar.ButtonInactiveBackgroundColor = Colors.Transparent;

        // Figma frame: 926 x 714 DIP, centred on the work area
        uint dpi = GetDpiForWindow(WinRT.Interop.WindowNative.GetWindowHandle(this));
        double scale = dpi / 96.0;
        var size = new Windows.Graphics.SizeInt32((int)(926 * scale), (int)(714 * scale));
        var area = DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary).WorkArea;
        AppWindow.MoveAndResize(new Windows.Graphics.RectInt32(area.X + (area.Width - size.Width) / 2, area.Y + (area.Height - size.Height) / 2, size.Width, size.Height));
        if (AppWindow.Presenter is OverlappedPresenter presenter)
            presenter.IsMinimizable = presenter.IsMaximizable = true;

        LocalizeChrome();
        BuildSearchIndex();

        var item = NavItem(startPage) ?? NavGeneral;
        Nav.SelectedItem = item;
        if (!string.IsNullOrEmpty(startAction))
            RunPageAction((string)item.Tag, startAction);

        // While the window is open, CheckIT sends further requests through settings_request.ini
        _request = new SettingsRequest(DispatcherQueue, OnRequest);
        AppWindow.Closing += (s, e) => _closing = true;
        Closed += (s, e) => { _closing = true; _request?.Dispose(); _request = null; };

        ShotMode.Setup(this, Root);
    }

    private NavigationViewItem? NavItem(string tag) =>
        Nav.MenuItems.OfType<NavigationViewItem>().FirstOrDefault(i => string.Equals((string)i.Tag, tag, StringComparison.OrdinalIgnoreCase));

    // ---- Requests from CheckIT: open a page, and optionally point at something on it ----

    private void OnRequest(string page, string? action)
    {
        BringToFront();
        var item = NavItem(page);
        if (item == null)
            return;     // unknown page: the window just comes to the front
        Nav.SelectedItem = item;
        if (!string.IsNullOrEmpty(action))
            RunPageAction((string)item.Tag, action);
    }

    /// <summary>Runs a page action once the page is on screen and laid out (dialogs need its XamlRoot).</summary>
    private void RunPageAction(string tag, string action)
    {
        if (GetPage(tag) is not IPageAction target)
            return;
        var page = (Page)target;
        void Run()
        {
            DispatcherQueue.TryEnqueue(Microsoft.UI.Dispatching.DispatcherQueuePriority.Low, () =>
            {
                if (!ReferenceEquals(ContentFrame.Content, page))
                    return;     // another page was chosen meanwhile
                CloseOpenDialogs();
                try
                {
                    target.RunAction(action);
                }
                catch (Exception)
                {
                    // a malformed action is ignored; the page is shown
                }
            });
        }
        if (page.IsLoaded && page.XamlRoot != null)
            Run();
        else
        {
            void OnLoaded(object s, RoutedEventArgs e)
            {
                page.Loaded -= OnLoaded;
                Run();
            }
            page.Loaded += OnLoaded;
        }
    }

    /// <summary>Only one ContentDialog can be open at a time: one left open is closed before a request opens another.</summary>
    private void CloseOpenDialogs()
    {
        if (Root.XamlRoot == null)
            return;
        foreach (var popup in VisualTreeHelper.GetOpenPopupsForXamlRoot(Root.XamlRoot))
            if (popup.Child is ContentDialog dialog)
                dialog.Hide();
    }

    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(IntPtr hwnd);

    private void BringToFront()
    {
        if (AppWindow.Presenter is OverlappedPresenter { State: OverlappedPresenterState.Minimized } presenter)
            presenter.Restore();
        Activate();
        SetForegroundWindow(WinRT.Interop.WindowNative.GetWindowHandle(this));     // CheckIT allows it (AllowSetForegroundWindow)
    }

    internal Page? CurrentPage => ContentFrame.Content as Page;

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(IntPtr hwnd);

    private void LocalizeChrome()
    {
        NavGeneral.Content = Loc.T("TXT_SETTINGS_PAGE_GENERAL", "General");
        NavTaskbar.Content = Loc.T("TXT_SETTINGS_PAGE_TASKBAR", "Taskbar");
        NavRings.Content = Loc.T("TXT_SETTINGS_PAGE_RINGS", "Readings");
        NavFloating.Content = Loc.T("TXT_SETTINGS_PAGE_FLOATING", "Floating window");
        NavNetwork.Content = Loc.T("TXT_SETTINGS_PAGE_NETWORK", "Network & usage");
        NavLogging.Content = Loc.T("TXT_SETTINGS_PAGE_LOGGING", "Logging");
        NavPlugins.Content = Loc.T("TXT_SETTINGS_PAGE_PLUGINS", "Plugins");
        NavAbout.Content = Loc.T("TXT_SETTINGS_PAGE_ABOUT", "About");
        SearchBox.PlaceholderText = Loc.T("TXT_SETTINGS_SEARCH", "Find a setting");
        OkButton.Content = Loc.T("TXT_OK", "OK");
        CancelButton.Content = Loc.T("TXT_CANCEL", "Cancel");
        ApplyButton.Content = Loc.T("TXT_APPLY", "Apply");
    }

    private Page GetPage(string tag)
    {
        if (_pages.TryGetValue(tag, out var page))
            return page;
        page = CreatePage(tag);
        if (page is ISettingsPage sp)
        {
            sp.Load(_ini);
            sp.Changed += (s, e) => SetDirty(true);
        }
        _pages[tag] = page;
        return page;
    }

    // Page classes by navigation tag (CheckIT.Settings.Pages.<Name>Page); a page not written yet shows a placeholder
    private static readonly Dictionary<string, string> PageTypes = new()
    {
        ["general"] = "GeneralPage", ["taskbar"] = "TaskbarPage", ["rings"] = "RingsPage", ["floating"] = "FloatingPage",
        ["network"] = "NetworkPage", ["logging"] = "LoggingPage", ["plugins"] = "PluginsPage", ["about"] = "AboutPage",
    };

    private static Type? PageType(string tag) =>
        PageTypes.TryGetValue(tag, out var name) ? Type.GetType("CheckIT.Settings.Pages." + name) : null;

    private Page CreatePage(string tag)
    {
        var type = PageType(tag);
        var page = type != null ? (Page)Activator.CreateInstance(type)! : new PlaceholderPage(tag);
        // Rows with switches / number boxes / drop-downs but no accessible name: name them after the row title.
        // Never while the window closes: a pass queued then runs against a XAML tree that is being torn down, and
        // WinUI ends the process (RPC_E_WRONG_THREAD in CoreMessagingXP), which crashed Settings on almost every close.
        page.Loaded += (s, e) =>
        {
            if (!_closing)
                AccessibleNames.Apply(page);
        };
        // Rows shown later (advanced options, lists filled on demand): name them too, at most once per layout burst
        bool queued = false;
        long last = 0;
        page.LayoutUpdated += (s, e) =>
        {
            if (_closing || queued || Environment.TickCount64 - last < 500)
                return;
            queued = true;
            page.DispatcherQueue.TryEnqueue(Microsoft.UI.Dispatching.DispatcherQueuePriority.Low, () =>
            {
                queued = false;
                last = Environment.TickCount64;
                if (!_closing && page.XamlRoot != null)
                    AccessibleNames.Apply(page);
            });
        };
        return page;
    }

    private void Nav_SelectionChanged(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (args.SelectedItem is not NavigationViewItem item)
            return;
        var page = GetPage((string)item.Tag);
        if (ReferenceEquals(ContentFrame.Content, page))
            return;
        ContentFrame.Content = page;
        Controls.Motion.PageEntrance(page);
        PrewarmPages();
    }

    // The other pages are built at idle priority after the first one shows, so switching to one for the first time
    // only has to lay it out, not construct it and read the config on the click.
    private bool _prewarmQueued;
    private void PrewarmPages()
    {
        if (_prewarmQueued)
            return;
        _prewarmQueued = true;
        var queue = Microsoft.UI.Dispatching.DispatcherQueue.GetForCurrentThread();
        var pending = new Queue<string>(PageTypes.Keys.Where(tag => !_pages.ContainsKey(tag)));
        void Next()
        {
            if (pending.Count == 0)
                return;
            GetPage(pending.Dequeue());
            queue.TryEnqueue(Microsoft.UI.Dispatching.DispatcherQueuePriority.Low, Next);
        }
        queue.TryEnqueue(Microsoft.UI.Dispatching.DispatcherQueuePriority.Low, Next);
    }

    private void SetDirty(bool dirty)
    {
        _dirty = dirty;
        ApplyButton.IsEnabled = dirty;
    }

    private bool Apply()
    {
        foreach (var page in _pages.Values.OfType<ISettingsPage>())
            page.Save(_ini);
        try
        {
            _ini.Save();
        }
        catch (Exception ex)
        {
            _ = new ContentDialog
            {
                XamlRoot = Root.XamlRoot,
                Title = Loc.T("TXT_SETTINGS_SAVE_FAILED", "The settings could not be saved"),
                Content = ex.Message,
                CloseButtonText = Loc.T("TXT_OK", "OK"),
            }.ShowAsync();
            return false;
        }
        CheckitHost.Send("reload");
        foreach (var page in _pages.Values.OfType<ISettingsPage>())
            page.AfterApply();
        SetDirty(false);
        return true;
    }

    private void Ok_Click(object sender, RoutedEventArgs e)
    {
        if (!_dirty || Apply())
            Close();
    }

    private void Cancel_Click(object sender, RoutedEventArgs e) => Close();

    private void Apply_Click(object sender, RoutedEventArgs e) => Apply();

    // ---- Search: page names and every row title ----
    private void BuildSearchIndex()
    {
        foreach (var item in Nav.MenuItems.OfType<NavigationViewItem>())
            _searchIndex.Add(((string)item.Content, (string)item.Tag, null));
        // Every page lists its rows: public static IEnumerable<(string Text, string Anchor)> SearchEntries()
        foreach (var tag in PageTypes.Keys)
        {
            var method = PageType(tag)?.GetMethod("SearchEntries", System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static);
            if (method?.Invoke(null, null) is IEnumerable<(string, string)> entries)
                foreach (var (text, anchor) in entries)
                    _searchIndex.Add((text, tag, anchor));
        }
    }

    private void SearchBox_TextChanged(AutoSuggestBox sender, AutoSuggestBoxTextChangedEventArgs args)
    {
        if (args.Reason != AutoSuggestionBoxTextChangeReason.UserInput)
            return;
        var q = sender.Text.Trim();
        sender.ItemsSource = q.Length == 0 ? null
            : _searchIndex.Where(e => e.Text.Contains(q, StringComparison.CurrentCultureIgnoreCase)).Select(e => e.Text).Distinct().Take(8).ToList();
    }

    private void SearchBox_SuggestionChosen(AutoSuggestBox sender, AutoSuggestBoxSuggestionChosenEventArgs args) => GoTo((string)args.SelectedItem);

    private void SearchBox_QuerySubmitted(AutoSuggestBox sender, AutoSuggestBoxQuerySubmittedEventArgs args)
    {
        var text = args.ChosenSuggestion as string
            ?? _searchIndex.FirstOrDefault(e => e.Text.Contains(args.QueryText.Trim(), StringComparison.CurrentCultureIgnoreCase)).Text;
        if (text != null)
            GoTo(text);
    }

    private void GoTo(string text)
    {
        var entry = _searchIndex.FirstOrDefault(e => e.Text == text);
        if (entry.Page == null)
            return;
        Nav.SelectedItem = Nav.MenuItems.OfType<NavigationViewItem>().First(i => (string)i.Tag == entry.Page);
        if (entry.Anchor == null)
            return;
        var page = GetPage(entry.Page);
        var bring = page.GetType().GetMethod("BringIntoView", new[] { typeof(string) });
        if (bring != null)
            bring.Invoke(page, new object[] { entry.Anchor });
        else if (page.FindName(entry.Anchor) is FrameworkElement el)
            el.StartBringIntoView(new BringIntoViewOptions { VerticalAlignmentRatio = 0.1, AnimationDesired = true });
    }
}
