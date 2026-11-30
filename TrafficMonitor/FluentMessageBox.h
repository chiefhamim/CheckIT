#pragma once
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

enum class CheckitDialogIcon
{
    None,
    Info,
    Warning,
    Error,
    Question
};

struct CheckitDialogAction
{
    std::wstring label;
    wchar_t glyph{ 0 };                 // Segoe Fluent Icons / MDL2 glyph (0 = none)
    bool destructive{ false };          // subtle danger tint on hover
    bool close_on_click{ false };       // true to close dialog with return_code after callback
    int return_code{ IDOK };
    std::function<void()> on_click;
};

struct CheckitDialogButton
{
    int id{ IDOK };                     // IDOK / IDCANCEL / IDYES / IDNO / IDRETRY / IDABORT / IDIGNORE
    std::wstring label;
    bool primary{ false };              // accent-filled default button
    bool is_cancel{ false };            // triggered by Esc / window close button
};

struct CheckitDialogOptions
{
    HWND owner{ nullptr };
    std::wstring window_title;          // titlebar text (defaults to "CheckIT")
    std::wstring title;                 // header row title (defaults to window_title or "CheckIT")
    std::wstring body;                  // wrapped body text
    std::wstring details;               // optional expandable/scrollable read-only text with Copy button
    bool details_expanded{ false };     // start with details expanded
    bool allow_copy_details{ true };    // show Copy button when details is non-empty
    CheckitDialogIcon icon{ CheckitDialogIcon::None };
    std::vector<CheckitDialogAction> actions;
    std::vector<CheckitDialogButton> buttons;
    bool show_dont_show_again{ false };
    std::wstring dont_show_again_label;
    bool* dont_show_again_checked{ nullptr };
    bool topmost{ false };
};

// Reusable Windows 11 Fluent message dialog.
// Supports MB_OK, MB_OKCANCEL, MB_YESNO, MB_YESNOCANCEL, MB_RETRYCANCEL, MB_ABORTRETRYIGNORE,
// MB_ICONINFORMATION/ASTERISK, MB_ICONWARNING/EXCLAMATION, MB_ICONERROR/HAND/STOP, MB_ICONQUESTION,
// MB_DEFBUTTON1/2/3, MB_SETFOREGROUND, MB_TOPMOST. Returns IDOK/IDCANCEL/IDYES/IDNO/IDRETRY/IDABORT/IDIGNORE.
// The first line of text (cut at its first sentence) becomes the heading when it is short; the rest is the body.
int CheckitMessageBox(HWND owner, const std::wstring& title, const std::wstring& text, UINT type = MB_OK, const std::wstring& details = L"");

// CWnd::MessageBox / ::MessageBox replacement: caption "CheckIT".
int CheckitMessageBox(HWND owner, LPCWSTR text, UINT type = MB_OK);

// AfxMessageBox replacement: owned by the calling thread's active window (none on worker threads).
int CheckitAfxMessageBox(LPCWSTR text, UINT type = MB_OK);

// The options CheckitMessageBox would show, to adjust before CheckitShowDialog (e.g. details_expanded).
CheckitDialogOptions CheckitMessageBoxOptions(HWND owner, const std::wstring& title, const std::wstring& text, UINT type = MB_OK, const std::wstring& details = L"");

// Fluent equivalent of SHMessageBoxCheck using the same Windows registry suppression key.
int CheckitMessageBoxCheck(HWND owner, const std::wstring& title, const std::wstring& text, UINT type, int default_result, const std::wstring& reg_value_name);

// Full-featured Fluent dialog (custom buttons, stacked action items, expandable details, checkbox).
int CheckitShowDialog(const CheckitDialogOptions& options);

// Deterministic offscreen render for RenderTest.cpp (--render-test <dir> --only dialog).
bool RenderFluentDialogToPng(const CheckitDialogOptions& options, bool dark, int dpi, const std::wstring& png_path, int& out_width, int& out_height);
