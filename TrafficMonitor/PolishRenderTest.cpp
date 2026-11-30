#include "stdafx.h"
#include "PolishRenderTest.h"
#include "TrafficMonitor.h"
#include "AboutDlg.h"
#include "NetworkInfoDlg.h"
#include "PolishDialogStyle.h"
#include "IconFont.h"
#include "WindowsSettingHelper.h"
#include "DarkModeHelper.h"
#include "WIC.h"
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
    bool SaveBitmapToPng(HBITMAP hBmp, int width, int height, const std::wstring& path)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || hBmp == nullptr || width <= 0 || height <= 0)
            return false;

        ComPtr<IWICBitmap> wic_bmp;
        if (FAILED(wic->CreateBitmapFromHBITMAP(hBmp, nullptr, WICBitmapIgnoreAlpha, &wic_bmp)))
            return false;

        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateFormatConverter(&converter))
            || FAILED(converter->Initialize(wic_bmp.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return false;

        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapEncoder> encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        if (FAILED(wic->CreateStream(&stream))
            || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
            || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder))
            || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
            || FAILED(encoder->CreateNewFrame(&frame, nullptr))
            || FAILED(frame->Initialize(nullptr))
            || FAILED(frame->SetSize(static_cast<UINT>(width), static_cast<UINT>(height))))
            return false;

        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt))
            || FAILED(frame->WriteSource(converter.Get(), nullptr))
            || FAILED(frame->Commit())
            || FAILED(encoder->Commit()))
            return false;
        return true;
    }

    // Captures a hidden dialog (client area + all visible child controls via WM_PRINTCLIENT) wrapped in a clean
    // Windows 11 rounded window frame at the target DPI so screenshots show titlebar + client area accurately.
    bool CaptureHiddenDialogPng(CWnd& dlg, int dpi, bool dark, const std::wstring& path, int& out_w, int& out_h)
    {
        CRect rc_client;
        dlg.GetClientRect(&rc_client);
        const int cw = rc_client.Width();
        const int ch = rc_client.Height();
        if (cw <= 0 || ch <= 0)
            return false;

        auto sc = [dpi](int px) { return MulDiv(px, dpi, 96); };
        const int pad = sc(16);
        const int title_h = sc(34);
        const int win_w = cw + 2;
        const int win_h = title_h + ch + 1;
        out_w = win_w + pad * 2;
        out_h = win_h + pad * 2;

        HDC screen_dc = ::GetDC(nullptr);
        HDC mem_dc = ::CreateCompatibleDC(screen_dc);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = out_w;
        bmi.bmiHeader.biHeight = -out_h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP hDib = ::CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        ::ReleaseDC(nullptr, screen_dc);
        if (hDib == nullptr || mem_dc == nullptr)
        {
            if (hDib) ::DeleteObject(hDib);
            if (mem_dc) ::DeleteDC(mem_dc);
            return false;
        }

        HGDIOBJ old_bmp = ::SelectObject(mem_dc, hDib);

        // Backdrop canvas
        const COLORREF backdrop = dark ? RGB(0x11, 0x13, 0x18) : RGB(0xE2, 0xE5, 0xEE);
        CRect rc_all(0, 0, out_w, out_h);
        ::SetBkColor(mem_dc, backdrop);
        ::ExtTextOutW(mem_dc, 0, 0, ETO_OPAQUE, &rc_all, nullptr, 0, nullptr);

        // Render client + visible child controls into an exact client-sized bitmap via WM_PRINTCLIENT
        HDC client_dc = ::CreateCompatibleDC(mem_dc);
        HBITMAP client_bmp = ::CreateCompatibleBitmap(mem_dc, cw, ch);
        HGDIOBJ old_cbmp = ::SelectObject(client_dc, client_bmp);

        dlg.SendMessage(WM_PRINTCLIENT, reinterpret_cast<WPARAM>(client_dc), PRF_CLIENT | PRF_ERASEBKGND);
        for (CWnd* pChild = dlg.GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
        {
            if ((pChild->GetStyle() & WS_VISIBLE) == 0)
                continue;
            CRect rc_child;
            pChild->GetWindowRect(&rc_child);
            dlg.ScreenToClient(&rc_child);
            if (rc_child.IsRectEmpty())
                continue;

            const int saved = ::SaveDC(client_dc);
            ::IntersectClipRect(client_dc, rc_child.left, rc_child.top, rc_child.right, rc_child.bottom);
            ::SetViewportOrgEx(client_dc, rc_child.left, rc_child.top, nullptr);
            pChild->SendMessage(WM_PRINTCLIENT, reinterpret_cast<WPARAM>(client_dc), PRF_CLIENT | PRF_ERASEBKGND);
            ::RestoreDC(client_dc, saved);
        }

        // Draw Win11 window frame (rounded 8 DIP corners, caption bar, close glyph)
        const Win11DialogTheme theme = Win11DialogTheme::Resolve(dark, false);
        const COLORREF frame_border = dark ? RGB(0x3D, 0x40, 0x4E) : RGB(0xC6, 0xCA, 0xD6);
        const CRect rc_win(pad, pad, pad + win_w, pad + win_h);
        Win11DialogDraw::DrawRoundRect(mem_dc, rc_win, sc(8), theme.window_bg, 255, frame_border, 255, static_cast<float>((std::max)(1, sc(1))));

        // Title bar text and close icon
        CFont cap_font, close_font;
        Win11DialogDraw::CreateUiFont(cap_font, 90, FW_NORMAL, dpi, false);
        Win11DialogDraw::CreateFluentIconFont(close_font, sc(10));
        ::SetBkMode(mem_dc, TRANSPARENT);
        ::SetTextColor(mem_dc, theme.text_primary);

        CString title;
        dlg.GetWindowTextW(title);
        HGDIOBJ old_f = ::SelectObject(mem_dc, cap_font.GetSafeHandle());
        CRect rc_cap(rc_win.left + sc(14), rc_win.top, rc_win.right - sc(46), rc_win.top + title_h);
        ::DrawTextW(mem_dc, title, title.GetLength(), &rc_cap, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        CRect rc_x(rc_win.right - sc(44), rc_win.top, rc_win.right - sc(2), rc_win.top + title_h);
        if (close_font.GetSafeHandle() != nullptr && CheckitIconFont::HasGlyph(L'\xE8BB'))
        {
            ::SelectObject(mem_dc, close_font.GetSafeHandle());
            wchar_t close_glyph[2]{ L'\xE8BB', 0 };
            ::DrawTextW(mem_dc, close_glyph, 1, &rc_x, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        else
        {
            wchar_t close_fallback[2]{ L'\x00D7', 0 };
            ::DrawTextW(mem_dc, close_fallback, 1, &rc_x, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        ::SelectObject(mem_dc, old_f);

        // Blit client area clipped cleanly inside the rounded window frame
        {
            Gdiplus::Graphics g(mem_dc);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

            Gdiplus::GraphicsPath clip_path;
            Gdiplus::RectF rf(static_cast<float>(rc_win.left) + 0.5f, static_cast<float>(rc_win.top) + 0.5f,
                static_cast<float>(rc_win.Width()) - 1.0f, static_cast<float>(rc_win.Height()) - 1.0f);
            const float d = static_cast<float>(sc(16));
            clip_path.AddArc(rf.X, rf.Y, d, d, 180.f, 90.f);
            clip_path.AddArc(rf.GetRight() - d, rf.Y, d, d, 270.f, 90.f);
            clip_path.AddArc(rf.GetRight() - d, rf.GetBottom() - d, d, d, 0.f, 90.f);
            clip_path.AddArc(rf.X, rf.GetBottom() - d, d, d, 90.f, 90.f);
            clip_path.CloseFigure();

            g.SetClip(&clip_path, Gdiplus::CombineModeReplace);
            Gdiplus::Bitmap cbmp(client_bmp, nullptr);
            g.DrawImage(&cbmp, rc_win.left + 1, rc_win.top + title_h, cw, ch);
            g.ResetClip();
        }
        // Re-stroke outer window frame border so all four rounded corners stay crisp
        Win11DialogDraw::DrawRoundRect(mem_dc, rc_win, sc(8), 0, 0, frame_border, 255, static_cast<float>((std::max)(1, sc(1))));

        ::SelectObject(client_dc, old_cbmp);
        ::DeleteObject(client_bmp);
        ::DeleteDC(client_dc);

        ::GdiFlush();
        const bool saved_ok = SaveBitmapToPng(hDib, out_w, out_h, path);

        ::SelectObject(mem_dc, old_bmp);
        ::DeleteObject(hDib);
        ::DeleteDC(mem_dc);
        return saved_ok;
    }

    vector<CNetworkInfoDlg::TestAdapterData> BuildSampleAdapters(bool long_stress)
    {
        vector<CNetworkInfoDlg::TestAdapterData> list;
        if (!long_stress)
        {
            CNetworkInfoDlg::TestAdapterData a;
            a.alias = L"Ethernet";
            a.description = L"Realtek PCIe 5GbE Family Controller";
            a.if_type = IF_TYPE_ETHERNET_CSMACD;
            a.oper_status = IfOperStatusUp;
            a.rx_link_bps = 1000000000ULL;
            a.tx_link_bps = 1000000000ULL;
            a.mac = L"3C-7C-3F-1A-2B-4D";
            a.ipv4 = L"192.168.1.20";
            a.ipv6 = L"2001:db8:85a3::4c1:9a2e/64";
            a.subnet_mask = L"255.255.255.0";
            a.default_gateway = L"192.168.1.1";
            a.in_octets = 18452910336ULL;
            a.out_octets = 2418003968ULL;
            a.in_since_start = 1288490188ULL;
            a.out_since_start = 214748364ULL;
            a.elapsed_text = L"2 hours 14 minutes 38 seconds";

            CNetworkInfoDlg::TestAdapterData b = a;
            b.alias = L"Wi-Fi";
            b.description = L"MediaTek Wi-Fi 7 MT7925 Wireless LAN Card";
            b.if_type = IF_TYPE_IEEE80211;
            list.push_back(a);
            list.push_back(b);
            list.push_back(b);
        }
        else
        {
            CNetworkInfoDlg::TestAdapterData a;
            a.alias = L"vEthernet (WSL - Hyper-V Virtual Ethernet)";
            a.description = L"Intel(R) Wi-Fi 7 BE200 320MHz #2 - Virtual Switch Extension Miniport Adapter";
            a.if_type = IF_TYPE_IEEE80211;
            a.oper_status = IfOperStatusUp;
            a.rx_link_bps = 2402000000ULL;
            a.tx_link_bps = 1201000000ULL;
            a.mac = L"A4-B1-C2-D3-E4-F5";
            a.ipv4 = L"172.28.144.219";
            a.ipv6 = L"2001:0db8:85a3:0042:1000:8a2e:0370:7334/64\r\nfe80::a6b1:c2ff:fed3:e4f5%14/64";
            a.subnet_mask = L"255.255.240.0";
            a.default_gateway = L"fe80::1%14 (172.28.144.1)";
            a.in_octets = 1099511627776ULL;
            a.out_octets = 274877906944ULL;
            a.in_since_start = 42949672960ULL;
            a.out_since_start = 8589934592ULL;
            a.elapsed_text = L"48 hours 59 minutes 59 seconds";
            a.public_ipv4 = L"198.51.100.42 (Example ISP, Frankfurt)";
            a.public_ipv6 = L"2001:0db8:85a3:08d3:1319:8a2e:0370:7348 (Example ISP, Frankfurt)";
            list.push_back(a);
        }
        return list;
    }
}

bool CPolishRenderTest::ParseCommandLine(std::wstring& out_dir)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"--render-polish-test") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                out_dir = argv[++i];
        }
    }
    ::LocalFree(argv);
    if (found && out_dir.empty())
        out_dir = L"render-polish-test";
    return found;
}

int CPolishRenderTest::Run(const std::wstring& out_dir)
{
    wchar_t full[MAX_PATH]{};
    if (::GetFullPathNameW(out_dir.c_str(), MAX_PATH, full, nullptr) == 0)
        return 2;
    std::wstring dir = full;
    if (!dir.empty() && dir.back() != L'\\')
        dir += L'\\';
    const int created = ::SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
        return 2;

    int failures = 0;
    std::wstring html = L"<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>CheckIT Dialog Render Test</title>"
        L"<style>body{margin:20px;background:#14151a;color:#eef0f6;font:13px/1.5 'Segoe UI',sans-serif}"
        L".grid{display:flex;flex-wrap:wrap;gap:20px;align-items:flex-start}figure{margin:0}figcaption{margin-top:6px;color:#9aa0b2;font-family:Consolas,monospace}</style></head><body>"
        L"<h1>Restyled Dialogs (AboutDlg &amp; NetworkInfoDlg)</h1><div class=\"grid\">";

    auto add_fig = [&](const std::wstring& file, int w, int h, bool ok)
    {
        if (!ok)
            failures++;
        html += L"<figure><img src=\"" + file + L"\" width=\"" + std::to_wstring(w) + L"\" height=\"" + std::to_wstring(h)
            + L"\"><figcaption>" + file + L" (" + std::to_wstring(w) + L"&times;" + std::to_wstring(h) + (ok ? L")" : L" FAILED)") + L"</figcaption></figure>";
    };

    for (int dpi : { 96, 144 })
    {
        for (bool light : { false, true })
        {
            const bool dark = !light;
            const std::wstring theme_str = light ? L"light" : L"dark";
            CWindowsSettingHelper::SetLightThemeForTest(light);
            CDarkModeHelper::Update();

            // 1. AboutDlg
            {
                CAboutDlg dlg;
                dlg.SetTestDpi(dpi);
                if (dlg.Create(IDD_ABOUTBOX, nullptr))
                {
                    dlg.ApplyTheme(true);
                    dlg.RefreshForTestDpi();
                    int w = 0, h = 0;
                    const std::wstring file = L"dialog_about_" + theme_str + L"_" + std::to_wstring(dpi) + L".png";
                    const bool ok = CaptureHiddenDialogPng(dlg, dpi, dark, dir + file, w, h);
                    add_fig(file, w, h, ok);
                    dlg.DestroyWindow();
                }
                else
                {
                    failures++;
                }
            }

            // 2. NetworkInfoDlg (typical + long IPv6/adapter stress)
            for (bool long_stress : { false, true })
            {
                vector<NetWorkConection> dummy;
                CNetworkInfoDlg dlg(dummy, 0, nullptr);
                dlg.SetTestMode(dpi, BuildSampleAdapters(long_stress), 0);
                if (dlg.Create(IDD_NETWORK_INFO_DIALOG, nullptr))
                {
                    dlg.ApplyTheme(true);
                    dlg.RefreshForTestDpi();
                    int w = 0, h = 0;
                    const std::wstring prefix = long_stress ? L"dialog_network_info_long_" : L"dialog_network_info_";
                    const std::wstring file = prefix + theme_str + L"_" + std::to_wstring(dpi) + L".png";
                    const bool ok = CaptureHiddenDialogPng(dlg, dpi, dark, dir + file, w, h);
                    add_fig(file, w, h, ok);
                    dlg.DestroyWindow();
                }
                else
                {
                    failures++;
                }
            }
        }
    }

    html += L"</div></body></html>\n";
    const int utf8_len = ::WideCharToMultiByte(CP_UTF8, 0, html.c_str(), static_cast<int>(html.size()), nullptr, 0, nullptr, nullptr);
    if (utf8_len > 0)
    {
        std::string utf8(static_cast<size_t>(utf8_len), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, html.c_str(), static_cast<int>(html.size()), &utf8[0], utf8_len, nullptr, nullptr);
        HANDLE hf = ::CreateFileW((dir + L"dialogs_index.html").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            ::WriteFile(hf, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
            ::CloseHandle(hf);
        }
    }

    return failures == 0 ? 0 : 1;
}
