// AccHelper.h
// Small helpers around MSAA Dynamic Annotation (IAccPropServices).
// They let a plain Win32 control (static, button, combo ...) expose a better
// accessible name, role, value, description or default action to screen readers
// (Narrator, NVDA, JAWS) without implementing IAccessible ourselves.
// The MSAA-to-UIA proxy forwards these properties to UI Automation clients too.
#pragma once
#include <oleacc.h>

class CAccHelper
{
public:
    // Set the accessible name of a window (OBJID_CLIENT, CHILDID_SELF).
    static bool SetName(HWND hWnd, LPCWSTR name);
    // Set the accessible description (read after name/role/value).
    static bool SetDescription(HWND hWnd, LPCWSTR description);
    // Set the accessible value (e.g. a colour "#RRGGBB").
    static bool SetValue(HWND hWnd, LPCWSTR value);
    // Set the default action name (e.g. "Open").
    static bool SetDefaultAction(HWND hWnd, LPCWSTR action);
    // Set the MSAA role (ROLE_SYSTEM_LINK, ROLE_SYSTEM_PUSHBUTTON ...).
    static bool SetRole(HWND hWnd, long role);
    // Remove every annotation previously set on the window. The setters above also install a
    // window subclass that does this automatically on WM_NCDESTROY; calling it from WM_DESTROY is harmless.
    static void ClearProps(HWND hWnd);

    // Return the window text with '&' mnemonics removed and a trailing ':' trimmed,
    // so that a label like "&Font:" becomes "Font".
    static CString GetLabelText(HWND hWnd);

    // Give accessible names to the unlabelled edit/combo boxes of a dialog:
    // - an edit/combo that directly follows a check box takes the check box text as its name;
    // - an edit/combo that directly follows a labelled edit/combo (a "unit" combo) takes
    //   "<label> <unit_word>" as its name;
    // - a static text directly following the edit/combo (e.g. "ms", "pixels") becomes its description.
    // Returns the list of annotated windows, so the caller can clear them later.
    static void AutoLabelControls(HWND hDlg, LPCWSTR unit_word, std::vector<HWND>& annotated);

    // Message helpers for custom-drawn controls that act like buttons:
    // returns true if a WM_GETDLGCODE request (lParam = MSG*) is for Enter or Space.
    static bool IsActivationKeyMsg(LPARAM lParam);

private:
    static bool SetPropStr(HWND hWnd, const MSAAPROPID& prop, LPCWSTR str);
};
