// UiaMetricsProvider.cpp
// UI Automation provider for the main window and the taskbar window, see UiaMetricsProvider.h
#include "stdafx.h"
#include "UiaMetricsProvider.h"
#include <UIAutomationClient.h>     // property and control type ids
#include <algorithm>

#pragma comment(lib, "uiautomationcore.lib")

namespace
{
    // RAII lock helpers
    class CSharedLock
    {
    public:
        explicit CSharedLock(SRWLOCK& lock) : m_lock(lock) { AcquireSRWLockShared(&m_lock); }
        ~CSharedLock() { ReleaseSRWLockShared(&m_lock); }
    private:
        SRWLOCK& m_lock;
    };

    class CExclusiveLock
    {
    public:
        explicit CExclusiveLock(SRWLOCK& lock) : m_lock(lock) { AcquireSRWLockExclusive(&m_lock); }
        ~CExclusiveLock() { ReleaseSRWLockExclusive(&m_lock); }
    private:
        SRWLOCK& m_lock;
    };

    // Functions that do not exist on every supported Windows version are resolved at run time.
    typedef HRESULT(WINAPI* PFN_UiaRaiseNotificationEvent)(IRawElementProviderSimple*, NotificationKind, NotificationProcessing, BSTR, BSTR);
    typedef HRESULT(WINAPI* PFN_UiaDisconnectProvider)(IRawElementProviderSimple*);

    HMODULE GetUiaCoreModule()
    {
        static HMODULE module = ::GetModuleHandleW(L"uiautomationcore.dll");
        return module;
    }

    PFN_UiaRaiseNotificationEvent GetRaiseNotificationEvent()
    {
        static PFN_UiaRaiseNotificationEvent fn = (GetUiaCoreModule() != NULL)
            ? reinterpret_cast<PFN_UiaRaiseNotificationEvent>(::GetProcAddress(GetUiaCoreModule(), "UiaRaiseNotificationEvent")) : nullptr;
        return fn;
    }

    PFN_UiaDisconnectProvider GetDisconnectProvider()
    {
        static PFN_UiaDisconnectProvider fn = (GetUiaCoreModule() != NULL)
            ? reinterpret_cast<PFN_UiaDisconnectProvider>(::GetProcAddress(GetUiaCoreModule(), "UiaDisconnectProvider")) : nullptr;
        return fn;
    }

    // Stable, non-zero 31-bit hash used as the runtime id of a child element.
    int HashId(const std::wstring& id)
    {
        unsigned int hash = 2166136261u;
        for (wchar_t ch : id)
        {
            hash ^= static_cast<unsigned int>(ch);
            hash *= 16777619u;
        }
        int result = static_cast<int>(hash & 0x7fffffff);
        return result == 0 ? 1 : result;
    }

    std::wstring ItemDisplayName(const UiaMetricItem& item)
    {
        if (item.value.empty())
            return item.name;
        if (item.name.empty())
            return item.value;
        return item.name + L": " + item.value;
    }

    HRESULT SetBstrVariant(VARIANT* pVar, const std::wstring& str)
    {
        pVar->bstrVal = ::SysAllocString(str.c_str());
        if (pVar->bstrVal == nullptr)
            return E_OUTOFMEMORY;
        pVar->vt = VT_BSTR;
        return S_OK;
    }
}

/////////////////////////////////////////////////////////////////////////////
// Child element: one displayed item. It only keeps its id and looks the data up in the root's
// snapshot on every call, so it never becomes stale; if the item disappears it reports
// UIA_E_ELEMENTNOTAVAILABLE.
class CUiaMetricItemProvider : public IRawElementProviderSimple, public IRawElementProviderFragment
{
public:
    CUiaMetricItemProvider(CUiaMetricsRoot* root, const std::wstring& id)
        : m_root(root), m_id(id)
    {
        m_root->AddRef();
    }

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        if (ppv == nullptr)
            return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
            *ppv = static_cast<IRawElementProviderSimple*>(this);
        else if (riid == __uuidof(IRawElementProviderFragment))
            *ppv = static_cast<IRawElementProviderFragment*>(this);
        else
        {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override
    {
        return ::InterlockedIncrement(&m_ref);
    }
    IFACEMETHODIMP_(ULONG) Release() override
    {
        LONG ref = ::InterlockedDecrement(&m_ref);
        if (ref == 0)
            delete this;
        return ref;
    }

    // IRawElementProviderSimple
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = ProviderOptions_ServerSideProvider;
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID /*patternId*/, IUnknown** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        pRetVal->vt = VT_EMPTY;
        UiaMetricItem item;
        if (!m_root->GetItem(m_id, item))
            return UIA_E_ELEMENTNOTAVAILABLE;
        switch (propertyId)
        {
        case UIA_ControlTypePropertyId:
            pRetVal->vt = VT_I4;
            pRetVal->lVal = item.control_type != 0 ? item.control_type : (item.link ? UIA_HyperlinkControlTypeId : UIA_TextControlTypeId);
            break;
        case UIA_NamePropertyId:
            return SetBstrVariant(pRetVal, ItemDisplayName(item));
        case UIA_AutomationIdPropertyId:
            return SetBstrVariant(pRetVal, item.id);
        case UIA_IsKeyboardFocusablePropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = (item.link || item.focusable) ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case UIA_HasKeyboardFocusPropertyId:
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = item.focused ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case UIA_IsOffscreenPropertyId:
        {
            HWND hwnd = m_root->GetHwnd();
            pRetVal->vt = VT_BOOL;
            pRetVal->boolVal = (hwnd != NULL && ::IsWindowVisible(hwnd)) ? VARIANT_FALSE : VARIANT_TRUE;
            break;
        }
        case UIA_ProviderDescriptionPropertyId:
            return SetBstrVariant(pRetVal, L"CheckIT: display item");
        default:
            break;
        }
        return S_OK;
    }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = nullptr;     // not hosted directly by a HWND
        return S_OK;
    }

    // IRawElementProviderFragment
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = nullptr;
        std::wstring sibling_id;
        switch (direction)
        {
        case NavigateDirection_Parent:
            *pRetVal = static_cast<IRawElementProviderFragment*>(m_root);
            m_root->AddRef();
            break;
        case NavigateDirection_NextSibling:
            if (m_root->GetSiblingId(m_id, 1, sibling_id))
                *pRetVal = new CUiaMetricItemProvider(m_root, sibling_id);
            break;
        case NavigateDirection_PreviousSibling:
            if (m_root->GetSiblingId(m_id, -1, sibling_id))
                *pRetVal = new CUiaMetricItemProvider(m_root, sibling_id);
            break;
        default:
            break;
        }
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = nullptr;
        int ids[] = { UiaAppendRuntimeId, HashId(m_id) };
        SAFEARRAY* psa = ::SafeArrayCreateVector(VT_I4, 0, 2);
        if (psa == nullptr)
            return E_OUTOFMEMORY;
        for (LONG i = 0; i < 2; i++)
            ::SafeArrayPutElement(psa, &i, &ids[i]);
        *pRetVal = psa;
        return S_OK;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = UiaRect{};
        UiaMetricItem item;
        if (!m_root->GetItem(m_id, item))
            return UIA_E_ELEMENTNOTAVAILABLE;
        m_root->ItemToScreenRect(item.rect, *pRetVal);
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override
    {
        return S_OK;    // the items are not focusable
    }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal) override
    {
        if (pRetVal == nullptr)
            return E_POINTER;
        *pRetVal = static_cast<IRawElementProviderFragmentRoot*>(m_root);
        m_root->AddRef();
        return S_OK;
    }

private:
    ~CUiaMetricItemProvider()
    {
        m_root->Release();
    }

    LONG m_ref{ 1 };
    CUiaMetricsRoot* m_root;
    std::wstring m_id;
};

/////////////////////////////////////////////////////////////////////////////
// CUiaMetricsRoot

CUiaMetricsRoot::CUiaMetricsRoot(HWND hwnd, const wchar_t* name)
    : m_hwnd(hwnd), m_name(name != nullptr ? name : L"")
{
}

CUiaMetricsRoot* CUiaMetricsRoot::Create(HWND hwnd, const wchar_t* name)
{
    return new (std::nothrow) CUiaMetricsRoot(hwnd, name);
}

IRawElementProviderFragment* CUiaMetricsRoot::CreateItemProvider(const std::wstring& id)
{
    return new (std::nothrow) CUiaMetricItemProvider(this, id);
}

void CUiaMetricsRoot::UpdateItems(std::vector<UiaMetricItem>&& items)
{
    // Child elements are looked up by id, so every id must be non-empty and unique
    // (a plugin may return an empty or duplicated item id).
    for (size_t i = 0; i < items.size(); i++)
    {
        std::wstring& id = items[i].id;
        if (id.empty())
            id = L"item";
        const std::wstring base_id = id;
        for (int suffix = 2; std::any_of(items.begin(), items.begin() + i, [&](const UiaMetricItem& other) { return other.id == id; }); suffix++)
            id = base_id + L"_" + std::to_wstring(suffix);
    }

    bool structure_changed = false;
    std::vector<std::pair<std::wstring, std::pair<std::wstring, std::wstring>>> changed_names;    // id, (old name, new name)
    {
        CExclusiveLock lock(m_lock);
        if (m_hwnd == NULL)
            return;
        if (items.size() != m_items.size())
        {
            structure_changed = true;
        }
        else
        {
            for (size_t i = 0; i < items.size(); i++)
            {
                if (items[i].id != m_items[i].id)
                {
                    structure_changed = true;
                    break;
                }
                std::wstring old_name = ItemDisplayName(m_items[i]);
                std::wstring new_name = ItemDisplayName(items[i]);
                if (old_name != new_name)
                    changed_names.emplace_back(items[i].id, std::make_pair(old_name, new_name));
            }
        }
        m_items = std::move(items);
    }

    // Raise events outside the lock: UI Automation may call back into the provider.
    if (!UiaClientsAreListening())
        return;
    if (structure_changed)
    {
        UiaRaiseStructureChangedEvent(this, StructureChangeType_ChildrenInvalidated, nullptr, 0);
        return;
    }
    if (changed_names.empty())
        return;
    ULONGLONG now = ::GetTickCount64();
    if (now - m_last_property_event_tick < 1000)
        return;
    m_last_property_event_tick = now;
    for (const auto& changed : changed_names)
    {
        IRawElementProviderFragment* item = CreateItemProvider(changed.first);
        if (item == nullptr)
            continue;
        IRawElementProviderSimple* simple{};
        if (SUCCEEDED(item->QueryInterface(__uuidof(IRawElementProviderSimple), reinterpret_cast<void**>(&simple))))
        {
            VARIANT old_value, new_value;
            ::VariantInit(&old_value);
            ::VariantInit(&new_value);
            if (SUCCEEDED(SetBstrVariant(&old_value, changed.second.first)) && SUCCEEDED(SetBstrVariant(&new_value, changed.second.second)))
                UiaRaiseAutomationPropertyChangedEvent(simple, UIA_NamePropertyId, old_value, new_value);
            ::VariantClear(&old_value);
            ::VariantClear(&new_value);
            simple->Release();
        }
        item->Release();
    }
}

void CUiaMetricsRoot::Announce(const wchar_t* text, const wchar_t* activity_id, bool important_all)
{
    if (text == nullptr || text[0] == L'\0' || GetHwnd() == NULL)
        return;
    PFN_UiaRaiseNotificationEvent raise_notification = GetRaiseNotificationEvent();
    if (raise_notification == nullptr || !UiaClientsAreListening())
        return;
    BSTR bstr_text = ::SysAllocString(text);
    BSTR bstr_activity = ::SysAllocString(activity_id != nullptr ? activity_id : L"CheckIT");
    if (bstr_text != nullptr && bstr_activity != nullptr)
    {
        raise_notification(this, NotificationKind_Other,
            important_all ? NotificationProcessing_ImportantAll : NotificationProcessing_ImportantMostRecent,
            bstr_text, bstr_activity);
    }
    ::SysFreeString(bstr_text);
    ::SysFreeString(bstr_activity);
}

bool CUiaMetricsRoot::HandleGetObject(WPARAM wParam, LPARAM lParam, LRESULT& result)
{
    if (static_cast<LONG>(lParam) != static_cast<LONG>(UiaRootObjectId))
        return false;
    HWND hwnd = GetHwnd();
    if (hwnd == NULL)
        return false;
    result = UiaReturnRawElementProvider(hwnd, wParam, lParam, this);
    return true;
}

void CUiaMetricsRoot::Disconnect()
{
    HWND hwnd{};
    {
        CExclusiveLock lock(m_lock);
        hwnd = m_hwnd;
        m_hwnd = NULL;
        m_items.clear();
    }
    if (hwnd != NULL)
        UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);   // release the references UIA holds for this window
    PFN_UiaDisconnectProvider disconnect = GetDisconnectProvider();
    if (disconnect != nullptr)
        disconnect(this);
}

std::wstring CUiaMetricsRoot::BuildSummary(const std::vector<UiaMetricItem>& items)
{
    std::wstring summary;
    for (const auto& item : items)
    {
        if (item.value.empty())
            continue;
        if (!summary.empty())
            summary += L", ";
        if (!item.name.empty())
        {
            summary += item.name;
            summary += L' ';
        }
        summary += item.value;
    }
    return summary;
}

HWND CUiaMetricsRoot::GetHwnd() const
{
    CSharedLock lock(m_lock);
    return m_hwnd;
}

bool CUiaMetricsRoot::GetItem(const std::wstring& id, UiaMetricItem& item) const
{
    CSharedLock lock(m_lock);
    for (const auto& cur : m_items)
    {
        if (cur.id == id)
        {
            item = cur;
            return true;
        }
    }
    return false;
}

bool CUiaMetricsRoot::GetSiblingId(const std::wstring& id, int offset, std::wstring& sibling_id) const
{
    CSharedLock lock(m_lock);
    for (size_t i = 0; i < m_items.size(); i++)
    {
        if (m_items[i].id == id)
        {
            long long index = static_cast<long long>(i) + offset;
            if (index < 0 || index >= static_cast<long long>(m_items.size()))
                return false;
            sibling_id = m_items[static_cast<size_t>(index)].id;
            return true;
        }
    }
    return false;
}

bool CUiaMetricsRoot::ItemToScreenRect(const RECT& client_rect, UiaRect& screen_rect) const
{
    HWND hwnd = GetHwnd();
    if (hwnd == NULL || !::IsWindowVisible(hwnd))
        return false;
    POINT pts[2] = { { client_rect.left, client_rect.top }, { client_rect.right, client_rect.bottom } };
    ::MapWindowPoints(hwnd, NULL, pts, 2);
    screen_rect.left = pts[0].x;
    screen_rect.top = pts[0].y;
    screen_rect.width = pts[1].x - pts[0].x;
    screen_rect.height = pts[1].y - pts[0].y;
    return true;
}

// IUnknown
IFACEMETHODIMP CUiaMetricsRoot::QueryInterface(REFIID riid, void** ppv)
{
    if (ppv == nullptr)
        return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
        *ppv = static_cast<IRawElementProviderSimple*>(this);
    else if (riid == __uuidof(IRawElementProviderFragment))
        *ppv = static_cast<IRawElementProviderFragment*>(this);
    else if (riid == __uuidof(IRawElementProviderFragmentRoot))
        *ppv = static_cast<IRawElementProviderFragmentRoot*>(this);
    else
    {
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

IFACEMETHODIMP_(ULONG) CUiaMetricsRoot::AddRef()
{
    return ::InterlockedIncrement(&m_ref);
}

IFACEMETHODIMP_(ULONG) CUiaMetricsRoot::Release()
{
    LONG ref = ::InterlockedDecrement(&m_ref);
    if (ref == 0)
        delete this;
    return ref;
}

// IRawElementProviderSimple
IFACEMETHODIMP CUiaMetricsRoot::get_ProviderOptions(ProviderOptions* pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = ProviderOptions_ServerSideProvider;
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::GetPatternProvider(PATTERNID /*patternId*/, IUnknown** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::GetPropertyValue(PROPERTYID propertyId, VARIANT* pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    pRetVal->vt = VT_EMPTY;
    if (GetHwnd() == NULL)
        return UIA_E_ELEMENTNOTAVAILABLE;
    switch (propertyId)
    {
    case UIA_ControlTypePropertyId:
        pRetVal->vt = VT_I4;
        pRetVal->lVal = UIA_PaneControlTypeId;
        break;
    case UIA_NamePropertyId:
    {
        std::wstring name;
        {
            CSharedLock lock(m_lock);
            name = m_name;
        }
        return SetBstrVariant(pRetVal, name);
    }
    case UIA_FullDescriptionPropertyId:
    case UIA_HelpTextPropertyId:
    {
        std::wstring description;
        {
            CSharedLock lock(m_lock);
            description = m_description;
        }
        if (description.empty())
            break;
        return SetBstrVariant(pRetVal, description);
    }
    case UIA_ProviderDescriptionPropertyId:
        return SetBstrVariant(pRetVal, L"CheckIT: metrics window");
    default:
        break;
    }
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::get_HostRawElementProvider(IRawElementProviderSimple** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    HWND hwnd = GetHwnd();
    if (hwnd == NULL)
        return UIA_E_ELEMENTNOTAVAILABLE;
    return UiaHostProviderFromHwnd(hwnd, pRetVal);
}

// IRawElementProviderFragment
IFACEMETHODIMP CUiaMetricsRoot::Navigate(NavigateDirection direction, IRawElementProviderFragment** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    std::wstring id;
    {
        CSharedLock lock(m_lock);
        if (m_items.empty())
            return S_OK;
        if (direction == NavigateDirection_FirstChild)
            id = m_items.front().id;
        else if (direction == NavigateDirection_LastChild)
            id = m_items.back().id;
    }
    // The parent and siblings of the root are supplied by the host HWND provider.
    if (!id.empty())
        *pRetVal = CreateItemProvider(id);
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::GetRuntimeId(SAFEARRAY** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;     // the host HWND provides the runtime id of the root
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::get_BoundingRectangle(UiaRect* pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = UiaRect{};   // the host HWND provides the bounding rectangle of the root
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::GetEmbeddedFragmentRoots(SAFEARRAY** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::SetFocus()
{
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::get_FragmentRoot(IRawElementProviderFragmentRoot** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = static_cast<IRawElementProviderFragmentRoot*>(this);
    AddRef();
    return S_OK;
}

// IRawElementProviderFragmentRoot
IFACEMETHODIMP CUiaMetricsRoot::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    HWND hwnd = GetHwnd();
    if (hwnd == NULL)
        return UIA_E_ELEMENTNOTAVAILABLE;
    POINT pt{ static_cast<LONG>(x), static_cast<LONG>(y) };
    ::ScreenToClient(hwnd, &pt);
    std::wstring id;
    {
        CSharedLock lock(m_lock);
        for (const auto& item : m_items)
        {
            if (::PtInRect(&item.rect, pt))
            {
                id = item.id;
                break;
            }
        }
    }
    if (!id.empty())
        *pRetVal = CreateItemProvider(id);
    return S_OK;
}

IFACEMETHODIMP CUiaMetricsRoot::GetFocus(IRawElementProviderFragment** pRetVal)
{
    if (pRetVal == nullptr)
        return E_POINTER;
    *pRetVal = nullptr;
    std::wstring id;
    {
        CSharedLock lock(m_lock);
        for (const auto& item : m_items)
        {
            if (item.focused)
            {
                id = item.id;
                break;
            }
        }
    }
    if (!id.empty())
        *pRetVal = CreateItemProvider(id);
    return S_OK;
}

void CUiaMetricsRoot::SetName(const std::wstring& name)
{
    std::wstring old_name;
    {
        CExclusiveLock lock(m_lock);
        if (m_hwnd == NULL || m_name == name)
            return;
        old_name = m_name;
        m_name = name;
    }
    if (!UiaClientsAreListening())
        return;
    VARIANT old_value, new_value;
    ::VariantInit(&old_value);
    ::VariantInit(&new_value);
    if (SUCCEEDED(SetBstrVariant(&old_value, old_name)) && SUCCEEDED(SetBstrVariant(&new_value, name)))
        UiaRaiseAutomationPropertyChangedEvent(this, UIA_NamePropertyId, old_value, new_value);
    ::VariantClear(&old_value);
    ::VariantClear(&new_value);
}

void CUiaMetricsRoot::SetDescription(const std::wstring& description)
{
    CExclusiveLock lock(m_lock);
    m_description = description;
}

void CUiaMetricsRoot::RaiseFocusChanged(const std::wstring& id)
{
    if (GetHwnd() == NULL || !UiaClientsAreListening())
        return;
    IRawElementProviderFragment* item = CreateItemProvider(id);
    if (item == nullptr)
        return;
    IRawElementProviderSimple* simple{};
    if (SUCCEEDED(item->QueryInterface(__uuidof(IRawElementProviderSimple), reinterpret_cast<void**>(&simple))))
    {
        UiaRaiseAutomationEvent(simple, UIA_AutomationFocusChangedEventId);
        simple->Release();
    }
    item->Release();
}
