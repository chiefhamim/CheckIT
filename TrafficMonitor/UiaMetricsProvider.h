// UiaMetricsProvider.h
// A light-weight UI Automation provider for the custom-drawn main window and taskbar window.
// The owner window answers WM_GETOBJECT(UiaRootObjectId) with the root provider. The root is a
// Pane whose children are one Text element per displayed item ("Upload: 1.2 MB/s"), with bounding
// rectangles that match the drawn layout so a screen reader's highlight lands on the item.
//
// Threading: UI Automation may call the provider on any thread. All provider methods only read a
// snapshot (protected by an SRW lock) that the owner window rebuilds on its own UI thread, so they
// never touch MFC objects or theApp state.
#pragma once
#include <UIAutomationCore.h>
#include <UIAutomationCoreApi.h>
#include <string>
#include <vector>

// One displayed item, captured on the UI thread.
struct UiaMetricItem
{
    std::wstring id;        // stable id, used as AutomationId (the ini key name of the item)
    std::wstring name;      // display item name, e.g. "Upload"
    std::wstring value;     // value text, e.g. "1.2 MB/s"
    RECT rect{};            // item rectangle in client coordinates of the owner window
    bool link{};            // a hyperlink the keyboard can focus (details flyout footer); otherwise a Text element
    bool focused{};         // the item has the keyboard focus (only one item; links and focusable items)
    bool focusable{};       // the keyboard can focus it (details flyout: copyable rows, tabs, buttons)
    long control_type{};    // a UIA_*ControlTypeId (tab item, button...); 0: Hyperlink for links, else Text
};

class CUiaMetricsRoot : public IRawElementProviderSimple,
                        public IRawElementProviderFragment,
                        public IRawElementProviderFragmentRoot
{
public:
    // Create a root provider for hwnd. The returned object has a reference count of 1,
    // which belongs to the caller (release it with Release() after Disconnect()).
    static CUiaMetricsRoot* Create(HWND hwnd, const wchar_t* name);

    // Replace the snapshot (UI thread). Raises structure/property events when a UIA client
    // is listening; property-change events are throttled to at most one batch per second.
    void UpdateItems(std::vector<UiaMetricItem>&& items);

    // Name of the root element (the window), and a long description of its whole content
    // (UIA FullDescription and HelpText of the root; empty: none). Raises a name-changed event.
    void SetName(const std::wstring& name);
    void SetDescription(const std::wstring& description);

    // Raise a focus-changed event for the item with this id (it must have focused == true in the snapshot).
    void RaiseFocusChanged(const std::wstring& id);

    // Speak a message through UiaRaiseNotificationEvent (Windows 10 1709+; no-op before).
    // important_all: true for alerts that should all be spoken, false for "most recent wins".
    void Announce(const wchar_t* text, const wchar_t* activity_id, bool important_all);

    // Answer WM_GETOBJECT. Returns true and sets result if the request was for this provider.
    bool HandleGetObject(WPARAM wParam, LPARAM lParam, LRESULT& result);

    // Call from WM_DESTROY of the owner window, before releasing the object.
    void Disconnect();

    // Build a concise sentence ("Upload 1.2 MB/s, Download 3.4 MB/s, CPU 12 %") from items.
    static std::wstring BuildSummary(const std::vector<UiaMetricItem>& items);

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IRawElementProviderSimple
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* pRetVal) override;
    IFACEMETHODIMP GetPatternProvider(PATTERNID patternId, IUnknown** pRetVal) override;
    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override;
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override;

    // IRawElementProviderFragment
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** pRetVal) override;
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* pRetVal) override;
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override;
    IFACEMETHODIMP SetFocus() override;
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override;

    // IRawElementProviderFragmentRoot
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal) override;
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** pRetVal) override;

    // Used by the child elements (thread safe).
    HWND GetHwnd() const;
    bool GetItem(const std::wstring& id, UiaMetricItem& item) const;
    bool GetSiblingId(const std::wstring& id, int offset, std::wstring& sibling_id) const;
    bool ItemToScreenRect(const RECT& client_rect, UiaRect& screen_rect) const;

private:
    CUiaMetricsRoot(HWND hwnd, const wchar_t* name);
    ~CUiaMetricsRoot() = default;

    IRawElementProviderFragment* CreateItemProvider(const std::wstring& id);

    LONG m_ref{ 1 };
    mutable SRWLOCK m_lock = SRWLOCK_INIT;
    HWND m_hwnd{};
    std::wstring m_name;
    std::wstring m_description;
    std::vector<UiaMetricItem> m_items;
    ULONGLONG m_last_property_event_tick{};
};
