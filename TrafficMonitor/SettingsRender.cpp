// SettingsRender.cpp: --render-settings, see SettingsRender.h

#include "stdafx.h"
#include "TrafficMonitor.h"
#include "SettingsRender.h"
#include "OptionsDlg.h"
#include "DarkModeHelper.h"
#include <atlimage.h>
#include <dwmapi.h>
#include <fstream>
#include <oleacc.h>
#pragma comment(lib, "oleacc.lib")

namespace
{
    bool s_requested{ false };

    // Process every pending message until the queue has been idle for idle_ms (at most max_ms in all)
    void PumpMessages(DWORD idle_ms = 60, DWORD max_ms = 600)
    {
        const ULONGLONG start = ::GetTickCount64();
        ULONGLONG idle_since = start;
        for (;;)
        {
            MSG msg;
            bool any = false;
            while (::PeekMessage(&msg, NULL, 0, 0, PM_REMOVE))
            {
                ::TranslateMessage(&msg);
                ::DispatchMessage(&msg);
                any = true;
            }
            const ULONGLONG now = ::GetTickCount64();
            if (any)
                idle_since = now;
            if (now - idle_since >= idle_ms || now - start >= max_ms)
                break;
            ::MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
        }
    }

    // Paint the window and every child now, so that no control is captured before it painted
    void FlushPaint(HWND hWnd)
    {
        ::RedrawWindow(hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
        PumpMessages();
        ::DwmFlush();
    }

    bool CaptureWindow(HWND hWnd, const std::wstring& path)
    {
        CRect rc;
        ::GetWindowRect(hWnd, rc);
        if (rc.IsRectEmpty())
            return false;
        // The visible frame (without the invisible resize borders)
        CRect rc_frame(rc);
        if (FAILED(::DwmGetWindowAttribute(hWnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc_frame, sizeof(RECT))) || rc_frame.IsRectEmpty())
            rc_frame = rc;
        CImage image;
        if (!image.Create(rc.Width(), rc.Height(), 32))
            return false;
        HDC hdc = image.GetDC();
        // Flag 0: the window and all its children paint into this DC during the call (synchronous). The DWM copy
        // (PW_RENDERFULLCONTENT, 2) of the off-screen window sometimes caught controls that had not painted yet
        // (empty cards, solid buttons); it is only the fallback now.
        FlushPaint(hWnd);
        BOOL ok = ::PrintWindow(hWnd, hdc, 0);
        if (!ok)
            ok = ::PrintWindow(hWnd, hdc, 2);
        image.ReleaseDC();
        if (!ok)
            return false;
        CImage cropped;
        if (!cropped.Create(rc_frame.Width(), rc_frame.Height(), 32))
            return false;
        image.BitBlt(cropped.GetDC(), 0, 0, rc_frame.Width(), rc_frame.Height(), rc_frame.left - rc.left, rc_frame.top - rc.top);
        cropped.ReleaseDC();
        return SUCCEEDED(cropped.Save(path.c_str(), Gdiplus::ImageFormatPNG));
    }

    void SetLanguage(const wchar_t* bcp_47)
    {
        theApp.m_general_data.language.fromConfigString(bcp_47);
        CCommon::SetThreadLanguage(theApp.m_general_data.language.language_id);
        theApp.m_str_table = CStrTable();
        theApp.m_str_table.Init();
    }
}

bool CSettingsRender::ParseCommandLine(std::wstring& out_dir, std::wstring& config_path)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"--render-settings") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                out_dir = argv[++i];
        }
        else if (_wcsicmp(argv[i], L"--config") == 0 && i + 1 < argc)
        {
            config_path = argv[++i];
        }
    }
    ::LocalFree(argv);
    if (found && out_dir.empty())
        out_dir = L"render-settings";
    s_requested = found;
    return found;
}

bool CSettingsRender::IsRequested()
{
    return s_requested;
}

int CSettingsRender::Run(const std::wstring& out_dir_arg)
{
    wchar_t full_path[MAX_PATH]{};
    ::GetFullPathNameW(out_dir_arg.c_str(), MAX_PATH, full_path, nullptr);
    std::wstring out_dir = full_path;
    if (!out_dir.empty() && out_dir.back() != L'\\')
        out_dir += L'\\';
    ::SHCreateDirectoryExW(NULL, out_dir.c_str(), nullptr);
    std::wofstream log(out_dir + L"settings-render.log");

    static const wchar_t* page_names[COptionsDlg::PAGE_COUNT]{ L"floating", L"taskbar", L"rings", L"general", L"network", L"logging", L"plugins", L"about" };
    struct Language { const wchar_t* bcp_47; const wchar_t* name; };
    static const Language languages[]{ { L"en-US", L"en" }, { L"zh-CN", L"zh" } };
    const int base_dpi = theApp.GetDpi() > 0 ? theApp.GetDpi() : 96;
    int failures = 0, written = 0;

    for (int theme = 0; theme <= 1; theme++)
    {
        CDarkModeHelper::SetTestTheme(theme);
        for (const Language& language : languages)
        {
            SetLanguage(language.bcp_47);
            for (int target_dpi : { 96, 144 })
            {
                CBaseDialog::SetTestScale(MulDiv(target_dpi, 100, base_dpi));
                theApp.SetDPI(target_dpi);

                for (int full = 0; full <= 1; full++)
                {
                    COptionsDlg dlg(COptionsDlg::PAGE_GENERAL);
                    dlg.SetRenderTestMode(true);
                    if (!dlg.Create(IDD_OPTIONS_DIALOG, nullptr))
                    {
                        log << L"FAIL create " << language.name << L" " << target_dpi << std::endl;
                        failures++;
                        continue;
                    }
                    // Off-screen, left of the virtual screen
                    CRect rc;
                    dlg.GetWindowRect(rc);
                    const int x = ::GetSystemMetrics(SM_XVIRTUALSCREEN) - rc.Width() - 200;
                    dlg.SetWindowPos(nullptr, x, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    dlg.ShowWindow(SW_SHOWNOACTIVATE);
                    PumpMessages();

                    // Keyboard self-check (once): Ctrl+Tab / Ctrl+Shift+Tab / Ctrl+PgDn switch pages in the navigation order
                    if (theme == 0 && full == 0 && target_dpi == 96 && language.name == languages[0].name)
                    {
                        auto send_key = [&](UINT vk, bool shift) {
                            BYTE keys[256]{};
                            ::GetKeyboardState(keys);
                            keys[VK_CONTROL] = 0x80;
                            keys[VK_SHIFT] = shift ? 0x80 : 0;
                            ::SetKeyboardState(keys);
                            MSG msg{ dlg.GetDlgItem(IDC_SETTINGS_NAV_LIST)->GetSafeHwnd(), WM_KEYDOWN, vk, 0 };
                            const BOOL handled = dlg.PreTranslateMessage(&msg);
                            keys[VK_CONTROL] = 0;
                            keys[VK_SHIFT] = 0;
                            ::SetKeyboardState(keys);
                            return handled;
                        };
                        const int start = dlg.GetCurrentPage();
                        send_key(VK_TAB, false);
                        const int after_tab = dlg.GetCurrentPage();
                        send_key(VK_TAB, true);
                        const int after_shift_tab = dlg.GetCurrentPage();
                        send_key(VK_NEXT, false);
                        const int after_pgdn = dlg.GetCurrentPage();
                        send_key(VK_PRIOR, false);
                        const int after_pgup = dlg.GetCurrentPage();
                        const bool ok = (start == COptionsDlg::PAGE_GENERAL && after_tab == COptionsDlg::PAGE_TASKBAR && after_shift_tab == COptionsDlg::PAGE_GENERAL
                            && after_pgdn == COptionsDlg::PAGE_TASKBAR && after_pgup == COptionsDlg::PAGE_GENERAL);
                        log << (ok ? L"ok   " : L"FAIL ") << L"keyboard Ctrl+Tab/Ctrl+Shift+Tab/Ctrl+PgDn/Ctrl+PgUp: " << start << L" " << after_tab << L" "
                            << after_shift_tab << L" " << after_pgdn << L" " << after_pgup << std::endl;
                        if (!ok)
                            failures++;
                        // Ctrl+Tab from a control on the page (the page forwards it to the window)
                        dlg.SelectPage(COptionsDlg::PAGE_LOGGING);
                        {
                            BYTE keys[256]{};
                            ::GetKeyboardState(keys);
                            keys[VK_CONTROL] = 0x80;
                            ::SetKeyboardState(keys);
                            CWnd* pCheck = dlg.GetPage(COptionsDlg::PAGE_LOGGING)->GetDlgItem(IDC_SETTINGS_LOG_ENABLE_CHECK);
                            MSG msg{ pCheck->GetSafeHwnd(), WM_KEYDOWN, VK_TAB, 0 };
                            dlg.GetPage(COptionsDlg::PAGE_LOGGING)->PreTranslateMessage(&msg);
                            PumpMessages();
                            keys[VK_CONTROL] = 0;
                            ::SetKeyboardState(keys);
                        }
                        const bool page_ok = (dlg.GetCurrentPage() == COptionsDlg::PAGE_PLUGINS);
                        log << (page_ok ? L"ok   " : L"FAIL ") << L"keyboard Ctrl+Tab on a page control: logging -> " << dlg.GetCurrentPage() << std::endl;
                        if (!page_ok)
                            failures++;
                        dlg.SelectPage(COptionsDlg::PAGE_GENERAL);
                        // Accessible name of the navigation pane and the search box
                        CComPtr<IAccessible> acc;
                        CComBSTR name;
                        if (SUCCEEDED(::AccessibleObjectFromWindow(dlg.GetDlgItem(IDC_SETTINGS_NAV_LIST)->GetSafeHwnd(), static_cast<DWORD>(OBJID_CLIENT), IID_IAccessible, reinterpret_cast<void**>(&acc)))
                            && acc != nullptr && SUCCEEDED(acc->get_accName(CComVariant(CHILDID_SELF), &name)))
                            log << L"msaa nav name: " << (name ? static_cast<const wchar_t*>(name) : L"(null)") << std::endl;
                        long count = 0;
                        if (acc != nullptr && SUCCEEDED(acc->get_accChildCount(&count)))
                            log << L"msaa nav items: " << count << std::endl;
                        CComBSTR item_name;
                        if (acc != nullptr && SUCCEEDED(acc->get_accName(CComVariant(1), &item_name)))
                            log << L"msaa nav item 1: " << (item_name ? static_cast<const wchar_t*>(item_name) : L"(null)") << std::endl;
                    }

                    for (int page = 0; page < COptionsDlg::PAGE_COUNT; page++)
                    {
                        dlg.SelectPage(page);
                        if (full != 0)
                        {
                            // Window tall enough for the whole page, with the advanced options expanded
                            CTabDlg* pPage = dlg.GetPage(page);
                            pPage->SetAdvancedExpanded(true);
                            CRect rc_page, rc_wnd;
                            pPage->GetWindowRect(rc_page);
                            dlg.GetWindowRect(rc_wnd);
                            const int extra = pPage->GetContentHeight() - rc_page.Height();
                            if (extra > 0)
                                dlg.SetWindowPos(nullptr, 0, 0, rc_wnd.Width(), min(rc_wnd.Height() + extra, 6000), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                        }
                        dlg.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
                        PumpMessages();
                        std::wstring file = std::wstring(L"settings_") + page_names[page] + (theme ? L"_dark_" : L"_light_")
                            + std::to_wstring(target_dpi) + L"_" + language.name + (full ? L"_full" : L"") + L".png";
                        // A page taller than the window can get (the window is limited to the screen): capture the
                        // page alone, sized to its content
                        HWND hCapture = dlg.GetSafeHwnd();
                        if (full != 0)
                        {
                            CTabDlg* pPage = dlg.GetPage(page);
                            CRect rc_page;
                            pPage->GetClientRect(rc_page);
                            int content = pPage->GetContentHeight();
                            if (content > rc_page.Height())
                            {
                                for (int pass = 0; pass < 2; pass++)
                                {
                                    pPage->SetWindowPos(nullptr, 0, 0, rc_page.Width(), content, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                                    pPage->SetScrollbarInfo(content, content - 1);
                                    const int now = pPage->GetContentHeight();
                                    if (now == content)
                                        break;
                                    content = now;
                                }
                                hCapture = pPage->GetSafeHwnd();
                                file.insert(file.size() - 4, L"_page");
                            }
                        }
                        if (CaptureWindow(hCapture, out_dir + file))
                        {
                            written++;
                            CRect rc_now;
                            dlg.GetWindowRect(rc_now);
                            log << L"ok   " << file << L" " << rc_now.Width() << L"x" << rc_now.Height() << std::endl;
                        }
                        else
                        {
                            failures++;
                            log << L"FAIL " << file << std::endl;
                        }
                        if (full != 0)
                        {
                            dlg.SetWindowPos(nullptr, 0, 0, rc.Width(), rc.Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                        }
                    }

                    // The search box: "conn" filters the navigation pane (normal size only)
                    if (full == 0)
                    {
                        dlg.SetSearchText(L"conn");
                        dlg.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                        PumpMessages();
                        std::wstring file = std::wstring(L"settings_search") + (theme ? L"_dark_" : L"_light_") + std::to_wstring(target_dpi) + L"_" + language.name + L".png";
                        if (CaptureWindow(dlg.GetSafeHwnd(), out_dir + file))
                            written++;
                        else
                            failures++;
                        dlg.SetSearchText(L"zzzz");
                        dlg.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                        PumpMessages();
                        file = std::wstring(L"settings_noresults") + (theme ? L"_dark_" : L"_light_") + std::to_wstring(target_dpi) + L"_" + language.name + L".png";
                        if (CaptureWindow(dlg.GetSafeHwnd(), out_dir + file))
                            written++;
                        else
                            failures++;
                    }
                    dlg.DestroyWindow();
                    PumpMessages();
                }
            }
        }
    }
    CBaseDialog::SetTestScale(100);
    theApp.SetDPI(base_dpi);
    CDarkModeHelper::SetTestTheme(-1);
    log << L"written " << written << L", failed " << failures << std::endl;
    return failures == 0 ? 0 : 1;
}
