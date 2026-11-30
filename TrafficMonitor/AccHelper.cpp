// AccHelper.cpp
// MSAA Dynamic Annotation helpers, see AccHelper.h
#include "stdafx.h"
#include "AccHelper.h"
#include <oleacc.h>

#pragma comment(lib, "oleacc.lib")
#pragma comment(lib, "comctl32.lib")

namespace
{
    // Local copies of the oleacc GUIDs. Whether oleacc.h defines or only declares them depends
    // on INITGUID at the point of its first inclusion (stdafx.h), so we keep our own definitions.
    const CLSID kClsidAccPropServices = { 0xb5f8350b, 0x0548, 0x48b1, { 0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7 } };
    const IID kIidAccPropServices = { 0x6e26e776, 0x04f0, 0x495d, { 0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69 } };
    const MSAAPROPID kPropName = { 0x608d3df8, 0x8128, 0x4aa7, { 0xa4, 0x28, 0xf5, 0x5e, 0x49, 0x26, 0x72, 0x91 } };
    const MSAAPROPID kPropValue = { 0x123fe443, 0x211a, 0x4615, { 0x95, 0x27, 0xc4, 0x5a, 0x7e, 0x93, 0x71, 0x7a } };
    const MSAAPROPID kPropDescription = { 0x4d48dfe4, 0xbd3f, 0x491f, { 0xa6, 0x48, 0x49, 0x2d, 0x6f, 0x20, 0xc5, 0x88 } };
    const MSAAPROPID kPropRole = { 0xcb905ff2, 0x7bd1, 0x4c05, { 0xb3, 0xc8, 0xe6, 0xc2, 0x41, 0x36, 0x4d, 0x70 } };
    const MSAAPROPID kPropDefaultAction = { 0x180c072b, 0xc27f, 0x43c7, { 0x99, 0x22, 0xf6, 0x35, 0x62, 0xa4, 0x63, 0x2b } };

    // RAII wrapper that creates the annotation service on demand.
    // Annotation calls are rare (dialog initialisation), so no caching is needed.
    class CAccPropServicesPtr
    {
    public:
        CAccPropServicesPtr()
        {
            HRESULT hr = ::CoCreateInstance(kClsidAccPropServices, nullptr, CLSCTX_INPROC_SERVER, kIidAccPropServices, reinterpret_cast<void**>(&m_p));
            if (FAILED(hr))
                m_p = nullptr;
        }
        ~CAccPropServicesPtr()
        {
            if (m_p != nullptr)
                m_p->Release();
        }
        IAccPropServices* operator->() const { return m_p; }
        explicit operator bool() const { return m_p != nullptr; }

    private:
        IAccPropServices* m_p{};
    };

    CString GetWndClassName(HWND hWnd)
    {
        wchar_t buff[64]{};
        ::GetClassNameW(hWnd, buff, 64);
        return CString(buff);
    }

    bool IsCheckBox(HWND hWnd)
    {
        if (GetWndClassName(hWnd).CompareNoCase(_T("Button")) != 0)
            return false;
        LONG type = ::GetWindowLong(hWnd, GWL_STYLE) & BS_TYPEMASK;
        return type == BS_CHECKBOX || type == BS_AUTOCHECKBOX || type == BS_3STATE || type == BS_AUTO3STATE;
    }

    bool IsStaticText(HWND hWnd)
    {
        if (GetWndClassName(hWnd).CompareNoCase(_T("Static")) != 0)
            return false;
        LONG type = ::GetWindowLong(hWnd, GWL_STYLE) & SS_TYPEMASK;
        return type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT || type == SS_LEFTNOWORDWRAP || type == SS_SIMPLE;
    }

    bool IsEditOrCombo(HWND hWnd)
    {
        CString class_name = GetWndClassName(hWnd);
        return class_name.CompareNoCase(_T("Edit")) == 0 || class_name.CompareNoCase(_T("ComboBox")) == 0;
    }

    // Window subclass that removes the annotations when the window is destroyed,
    // so a recycled HWND never inherits a stale name.
    const UINT_PTR kClearSubclassId = 0x41434348;   // 'ACCH'
    LRESULT CALLBACK ClearOnDestroyProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR /*ref_data*/)
    {
        if (msg == WM_NCDESTROY)
        {
            CAccHelper::ClearProps(hWnd);
            ::RemoveWindowSubclass(hWnd, ClearOnDestroyProc, id);
        }
        return ::DefSubclassProc(hWnd, msg, wParam, lParam);
    }

    void ClearPropsOnDestroy(HWND hWnd)
    {
        // Only possible from the thread that owns the window; elsewhere the caller cleans up itself
        if (::GetWindowThreadProcessId(hWnd, nullptr) == ::GetCurrentThreadId())
            ::SetWindowSubclass(hWnd, ClearOnDestroyProc, kClearSubclassId, 0);
    }
}

bool CAccHelper::SetPropStr(HWND hWnd, const MSAAPROPID& prop, LPCWSTR str)
{
    if (hWnd == NULL || !::IsWindow(hWnd) || str == nullptr)
        return false;
    CAccPropServicesPtr services;
    if (!services)
        return false;
    if (FAILED(services->SetHwndPropStr(hWnd, OBJID_CLIENT, CHILDID_SELF, prop, str)))
        return false;
    ClearPropsOnDestroy(hWnd);
    return true;
}

bool CAccHelper::SetName(HWND hWnd, LPCWSTR name)
{
    return SetPropStr(hWnd, kPropName, name);
}

bool CAccHelper::SetDescription(HWND hWnd, LPCWSTR description)
{
    return SetPropStr(hWnd, kPropDescription, description);
}

bool CAccHelper::SetValue(HWND hWnd, LPCWSTR value)
{
    return SetPropStr(hWnd, kPropValue, value);
}

bool CAccHelper::SetDefaultAction(HWND hWnd, LPCWSTR action)
{
    return SetPropStr(hWnd, kPropDefaultAction, action);
}

bool CAccHelper::SetRole(HWND hWnd, long role)
{
    if (hWnd == NULL || !::IsWindow(hWnd))
        return false;
    CAccPropServicesPtr services;
    if (!services)
        return false;
    VARIANT var;
    ::VariantInit(&var);
    var.vt = VT_I4;
    var.lVal = role;
    if (FAILED(services->SetHwndProp(hWnd, OBJID_CLIENT, CHILDID_SELF, kPropRole, var)))
        return false;
    ClearPropsOnDestroy(hWnd);
    return true;
}

void CAccHelper::ClearProps(HWND hWnd)
{
    if (hWnd == NULL)
        return;
    CAccPropServicesPtr services;
    if (!services)
        return;
    MSAAPROPID props[] = { kPropName, kPropDescription, kPropValue, kPropDefaultAction, kPropRole };
    services->ClearHwndProps(hWnd, OBJID_CLIENT, CHILDID_SELF, props, static_cast<int>(_countof(props)));
}

CString CAccHelper::GetLabelText(HWND hWnd)
{
    CString text;
    if (hWnd == NULL)
        return text;
    int len = ::GetWindowTextLength(hWnd);
    if (len > 0)
    {
        ::GetWindowText(hWnd, text.GetBuffer(len + 1), len + 1);
        text.ReleaseBuffer();
    }
    // Remove mnemonics: "&&" stays as a literal '&'
    CString result;
    for (int i = 0; i < text.GetLength(); i++)
    {
        wchar_t ch = text[i];
        if (ch == L'&')
        {
            if (i + 1 < text.GetLength() && text[i + 1] == L'&')
            {
                result += L'&';
                i++;
            }
            continue;
        }
        result += ch;
    }
    result.Trim();
    if (!result.IsEmpty() && (result.Right(1) == L":" || result.Right(1) == L"\xff1a"))
        result = result.Left(result.GetLength() - 1);
    result.Trim();
    return result;
}

void CAccHelper::AutoLabelControls(HWND hDlg, LPCWSTR unit_word, std::vector<HWND>& annotated)
{
    if (hDlg == NULL)
        return;
    HWND hPrev = NULL;
    HWND hPrevPrev = NULL;
    for (HWND hChild = ::GetWindow(hDlg, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
    {
        if (IsEditOrCombo(hChild) && hPrev != NULL)
        {
            CString name;
            if (IsCheckBox(hPrev))
            {
                name = GetLabelText(hPrev);
            }
            else if (IsEditOrCombo(hPrev) && hPrevPrev != NULL && IsStaticText(hPrevPrev))
            {
                // e.g. "Max value:" [edit] [unit combo]
                name = GetLabelText(hPrevPrev);
                if (unit_word != nullptr && unit_word[0] != L'\0')
                {
                    name += L' ';
                    name += unit_word;
                }
            }
            if (!name.IsEmpty() && SetName(hChild, name))
                annotated.push_back(hChild);

            // A static right after the control is its unit ("ms", "pixels", "%"), unless it is the
            // label of the next control (ends with ':' or is directly followed by an edit/combo)
            HWND hNext = ::GetWindow(hChild, GW_HWNDNEXT);
            if (hNext != NULL && IsStaticText(hNext))
            {
                CString raw;
                int raw_len = ::GetWindowTextLength(hNext);
                if (raw_len > 0)
                {
                    ::GetWindowText(hNext, raw.GetBuffer(raw_len + 1), raw_len + 1);
                    raw.ReleaseBuffer();
                }
                raw.TrimRight();
                bool is_label = raw.IsEmpty() || raw.Right(1) == L":" || raw.Right(1) == L"\xff1a";
                HWND hAfter = ::GetWindow(hNext, GW_HWNDNEXT);
                if (hAfter != NULL && IsEditOrCombo(hAfter))
                    is_label = true;
                CString unit = GetLabelText(hNext);
                if (!is_label && !unit.IsEmpty() && SetDescription(hChild, unit))
                {
                    if (annotated.empty() || annotated.back() != hChild)
                        annotated.push_back(hChild);
                }
            }
        }
        hPrevPrev = hPrev;
        hPrev = hChild;
    }
}

bool CAccHelper::IsActivationKeyMsg(LPARAM lParam)
{
    const MSG* pMsg = reinterpret_cast<const MSG*>(lParam);
    if (pMsg == nullptr)
        return false;
    if (pMsg->message == WM_KEYDOWN || pMsg->message == WM_KEYUP || pMsg->message == WM_CHAR)
        return pMsg->wParam == VK_RETURN || pMsg->wParam == VK_SPACE;
    return false;
}
