// RenderTest.cpp: the deterministic visual test harness, see RenderTest.h
// Hidden environment variable: CHECKIT_FORCE_NO_ICON_FONT=1 forces CheckitIconFont into its
// Windows 7 / 8.1 "no icon font installed" path so menus, flyouts, settings and dialogs can be
// verified with zero missing-glyph boxes.
#include "stdafx.h"
#include "RenderTest.h"
#include "TrafficMonitor.h"
#include "TaskBarDlg.h"
#include "TaskBarModernLayout.h"
#include "DetailFlyout.h"
#include "HoverCard.h"
#include "DetailFlyoutModel.h"
#include "DetailData.h"
#include "CheckitRings.h"
#include "UsageHistory.h"
#include "DeviceBattery.h"
#include "BluetoothInfo.h"
#include "WifiInfo.h"
#include "LanDevices.h"
#include "WindowsSettingHelper.h"
#include "TaskbarDefaultStyle.h"
#include "D2D1Support.h"
#include "WIC.h"
#include "CheckitMenu.h"
#include "TrafficMonitorDlg.h"
#include "SkinManager.h"
#include "SkinFile.h"
#include "FluentMessageBox.h"
#include "AppAlreadyRuningDlg.h"
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdint>
#include <algorithm>

using Microsoft::WRL::ComPtr;
namespace OHM = OpenHardwareMonitorApi;

namespace
{
    /////////////////////////////////////////////////////////////////////////
    // Output

    struct Entry
    {
        std::wstring section;
        std::wstring file;
        std::wstring label;
        std::wstring note;
        int width{}, height{};
        bool ok{};
    };

    std::wstring g_out_dir;
    std::wstring g_only;            // --only: a file name prefix
    std::vector<Entry> g_entries;
    int g_failures{};

    void Log(const std::wstring& text)
    {
        CCommon::WriteLog(text.c_str(), CRenderTest::LogPath(g_out_dir).c_str());
    }

    void Fail(Entry& entry, const std::wstring& why)
    {
        entry.ok = false;
        entry.note = why;
        g_failures++;
        Log(L"Render test: " + entry.file + L" failed: " + why);
    }

    // Premultiplied BGRA pixels, top-down (byte order B, G, R, A)
    struct Image
    {
        int width{}, height{};
        std::vector<uint32_t> pixels;
    };

    bool SaveSource(const std::wstring& path, IWICBitmapSource* source)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || source == nullptr)
            return false;
        ComPtr<IWICFormatConverter> converter{};
        if (FAILED(wic->CreateFormatConverter(&converter))
            || FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return false;
        UINT width{}, height{};
        converter->GetSize(&width, &height);
        ComPtr<IWICStream> stream{};
        ComPtr<IWICBitmapEncoder> encoder{};
        ComPtr<IWICBitmapFrameEncode> frame{};
        if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))
            || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache))
            || FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(width, height)))
            return false;
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&format)) || FAILED(frame->WriteSource(converter.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit()))
            return false;
        return true;
    }

    // An opaque image (alpha 255 everywhere)
    bool SaveImage(const std::wstring& path, const Image& image)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr || image.width <= 0 || image.height <= 0)
            return false;
        ComPtr<IWICBitmap> bitmap{};
        const UINT stride = static_cast<UINT>(image.width) * 4;
        if (FAILED(wic->CreateBitmapFromMemory(static_cast<UINT>(image.width), static_cast<UINT>(image.height), GUID_WICPixelFormat32bppPBGRA, stride,
            stride * static_cast<UINT>(image.height), reinterpret_cast<BYTE*>(const_cast<uint32_t*>(image.pixels.data())), &bitmap)))
            return false;
        return SaveSource(path, bitmap.Get());
    }

    /////////////////////////////////////////////////////////////////////////
    // Backgrounds and compositing (DWM blends the layered window's premultiplied pixels over what is behind it)

    enum class Backdrop { Dark, Light, Wallpaper };

    constexpr uint32_t TASKBAR_DARK = 0xFF1C1C1C;      // Windows 11 dark taskbar
    constexpr uint32_t TASKBAR_LIGHT = 0xFFF3F3F3;     // Windows 11 light taskbar

    uint32_t Lerp(uint32_t a, uint32_t b, float t)
    {
        auto ch = [&](int shift)
        {
            const float va = static_cast<float>((a >> shift) & 255), vb = static_cast<float>((b >> shift) & 255);
            return static_cast<uint32_t>(std::lround(va + (vb - va) * t)) << shift;
        };
        return 0xFF000000 | ch(16) | ch(8) | ch(0);
    }

    // A wallpaper-like gradient: deep blue on the left, light peach on the right (dark and light areas under the strip)
    uint32_t WallpaperColor(int x, int y, int width, int height)
    {
        const uint32_t stops[4]{ 0xFF0B1E3F, 0xFF3B6FD4, 0xFFE7A3C4, 0xFFF7E3B5 };
        const float positions[4]{ 0.f, 0.4f, 0.72f, 1.f };
        const float t = width > 1 ? static_cast<float>(x) / static_cast<float>(width - 1) : 0.f;
        int i = 0;
        while (i < 2 && t > positions[i + 1])
            i++;
        const float local = (t - positions[i]) / (positions[i + 1] - positions[i]);
        const uint32_t color = Lerp(stops[i], stops[i + 1], (std::min)(1.f, (std::max)(0.f, local)));
        const float shade = height > 1 ? 0.12f * static_cast<float>(y) / static_cast<float>(height - 1) : 0.f;
        return Lerp(color, 0xFF000000, shade);
    }

    uint32_t Over(uint32_t src, uint32_t background)
    {
        const uint32_t inverse = 255 - (src >> 24);
        auto ch = [&](int shift)
        {
            const uint32_t value = ((src >> shift) & 255) + ((((background >> shift) & 255) * inverse + 127) / 255);
            return (std::min)(value, 255u) << shift;
        };
        return 0xFF000000 | ch(16) | ch(8) | ch(0);
    }

    // The window as it sits in a taskbar of the DPI's height (vertically centred, like CWin11TaskbarDlg), with a margin
    Image ComposeStrip(const Image& window, Backdrop backdrop, UINT dpi)
    {
        const float scale = static_cast<float>(dpi) / 96.f;
        const int pad = static_cast<int>(std::lround(12.f * scale));
        Image strip;
        strip.width = window.width + 2 * pad;
        strip.height = (std::max)(window.height, static_cast<int>(std::lround(48.f * scale)));
        strip.pixels.resize(static_cast<size_t>(strip.width) * static_cast<size_t>(strip.height));
        const int top = (strip.height - window.height) / 2;
        for (int y = 0; y < strip.height; y++)
        {
            for (int x = 0; x < strip.width; x++)
            {
                uint32_t background = backdrop == Backdrop::Dark ? TASKBAR_DARK : (backdrop == Backdrop::Light ? TASKBAR_LIGHT : WallpaperColor(x, y, strip.width, strip.height));
                const int wx = x - pad, wy = y - top;
                if (wx >= 0 && wy >= 0 && wx < window.width && wy < window.height)
                    background = Over(window.pixels[static_cast<size_t>(wy) * static_cast<size_t>(window.width) + static_cast<size_t>(wx)], background);
                strip.pixels[static_cast<size_t>(y) * static_cast<size_t>(strip.width) + static_cast<size_t>(x)] = background;
            }
        }
        return strip;
    }

    // Style preview: the window over the taskbar colour, vertically centred in a taskbar of the DPI's height, no margin
    Image ComposePreview(const Image& window, COLORREF taskbar_color, UINT dpi)
    {
        const float scale = static_cast<float>(dpi) / 96.f;
        const uint32_t background = 0xFF000000 | (static_cast<uint32_t>(GetRValue(taskbar_color)) << 16)
            | (static_cast<uint32_t>(GetGValue(taskbar_color)) << 8) | static_cast<uint32_t>(GetBValue(taskbar_color));
        Image preview;
        preview.width = window.width;
        preview.height = (std::max)(window.height, static_cast<int>(std::lround(48.f * scale)));
        preview.pixels.assign(static_cast<size_t>(preview.width) * static_cast<size_t>(preview.height), background);
        const int top = (preview.height - window.height) / 2;
        for (int y = 0; y < window.height; y++)
        {
            for (int x = 0; x < window.width; x++)
            {
                uint32_t& pixel = preview.pixels[static_cast<size_t>(y + top) * static_cast<size_t>(preview.width) + static_cast<size_t>(x)];
                pixel = Over(window.pixels[static_cast<size_t>(y) * static_cast<size_t>(window.width) + static_cast<size_t>(x)], background);
            }
        }
        return preview;
    }

    /////////////////////////////////////////////////////////////////////////
    // The taskbar window, without the taskbar: a hidden CTaskBarDlg that is never embedded or shown

    class CRenderTestTaskbar : public CTaskBarDlg
    {
    public:
        // Style previews inside the running program: destroying this window must not close the live details flyout or
        // hover card (CTaskBarDlg::OnDestroy does)
        bool m_keep_globals{};

        void SetLightOverride(bool light) { m_light_override = light ? 1 : 0; }

        // The room beside the taskbar buttons (px; -1: not known, the width rule alone)
        int m_test_available{ -1 };
        int GetAvailableWidth() override { return m_test_available; }
        static bool GetFallback() { return s_modern_fallback; }
        static void SetFallback(bool fallback) { s_modern_fallback = fallback; }

        BOOL OnWndMsg(UINT message, WPARAM wParam, LPARAM lParam, LRESULT* pResult) override
        {
            if (m_keep_globals && message == WM_DESTROY)
            {
                CDialogEx::OnDestroy();
                if (pResult != nullptr)
                    *pResult = 0;
                return TRUE;
            }
            return CTaskBarDlg::OnWndMsg(message, wParam, lParam, pResult);
        }

        BOOL OnInitDialog() override
        {
            CDialogEx::OnInitDialog();      //not CTaskBarDlg::OnInitDialog: no taskbar, no SetParent, no timer, no tooltip
            m_pDC = GetDC();
            return TRUE;
        }

        void ReleaseWindowDC()
        {
            if (m_pDC != nullptr)
            {
                ReleaseDC(m_pDC);
                m_pDC = nullptr;
            }
        }

        // The recent up/down speeds of the network sparkline: `count` samples ending at the current readings
        void FillSparkline(int count)
        {
            m_sparkline_up.clear();
            m_sparkline_down.clear();
            const unsigned __int64 up = theApp.m_out_speed, down = theApp.m_in_speed;
            for (int i = 0; i < count; i++)
            {
                const double f = (i == count - 1) ? 1.0 : (std::max)(0.0, 1.0 + 0.45 * std::sin(i * 0.53) + 0.25 * std::sin(i * 1.71 + 1.0));
                const double g = (i == count - 1) ? 1.0 : (std::max)(0.0, 1.0 + 0.5 * std::sin(i * 0.37 + 2.0) + 0.3 * std::sin(i * 1.13));
                theApp.m_out_speed = static_cast<unsigned __int64>(static_cast<double>(up) * f);
                theApp.m_in_speed = static_cast<unsigned __int64>(static_cast<double>(down) * g);
                AddSparklineSample();
            }
            theApp.m_out_speed = up;
            theApp.m_in_speed = down;
        }

        // Production layout at `dpi`: the classic layout, then the style and its width rule (CalculateWindowSize)
        bool Layout(UINT dpi, std::wstring& note)
        {
            SetDPI(dpi);
            m_supported_render_enums = CSupportedRenderEnums{};
            DisableRenderFeatureIfNecessary(m_supported_render_enums);
            m_taskbar_on_top_or_bottom = true;
            SetTextFont();
            m_pDC->SelectObject(&m_font);
            CalculateWindowSize();
            m_rect.SetRect(0, 0, m_window_width, m_window_height);
            if (!IsD2DRenderer())
                note = L"GDI renderer (Direct2D off)";
            else if (theApp.m_taskbar_data.taskbar_style != TASKBAR_STYLE_CLASSIC)
            {
                if (!m_modern_style_active)
                    note = L"FELL BACK TO CLASSIC (width rule)";
                else if (m_modern_log_state >= 0 && m_modern_log_state % 10 != 9)
                    note = L"tightened to level " + std::to_wstring(m_modern_log_state % 10);
            }
            if (m_test_available > 0)
            {
                std::wstring room = L"room " + std::to_wstring(m_test_available) + L" px";
                if (m_modern_style_active)
                {
                    if (m_modern_compact)
                        room += L" · compact (usage only)";
                    if (m_modern_drop_plugins)
                        room += L" · no plugins";
                    if (m_modern_dropped > 0)
                        room += L" · " + std::to_wstring(m_modern_dropped) + L" group(s) left out";
                }
                else
                {
                    if (m_classic_compact_used)
                        room += L" · classic compact (usage only)";
                    if (m_classic_dropped > 0)
                        room += L" · classic: " + std::to_wstring(m_classic_dropped) + L" item(s) left out";
                }
                if (m_window_width > m_test_available)
                    room += L" · OVER THE BUTTONS";
                note = note.empty() ? room : note + L" · " + room;
            }
            return m_window_width > 0 && m_window_height > 0;
        }

        // Draws like ShowInfo's Direct2D path and reads back the surface UpdateLayeredWindowIndirect would get
        bool Render(Image& image, std::wstring& error)
        {
            if (!IsD2DRenderer())
            {
                error = L"Direct2D renderer not available";
                return false;
            }
            const int width = m_window_width, height = m_window_height;
            const CRect draw_rect{ 0, 0, width, height };
            const D2D1_SIZE_U size{ static_cast<UINT32>(width), static_cast<UINT32>(height) };
            try
            {
                auto& app_support = theApp.m_d2d_taskbar_draw_common_support.Get();
                m_d2d1_device_context_support.Get().SetWorkingDevice(app_support.GetD3D10Device1());
                {
                    CTaskBarDlgDrawCommon draw;
                    draw.Create(m_taskbar_draw_common_window_support.Get(), m_d2d1_device_context_support.Get(), size);
                    draw.FillRect(draw_rect, 0x00000000, 1);
                    draw.SetFont(&m_font);
                    draw.SetBackColor(theApp.m_taskbar_data.back_color);
                    DrawItems(draw);
                }       //EndDraw
                ComPtr<IDXGISurface1> surface = m_d2d1_device_context_support.Get().GetRenderTargetSurfaceWhenUseDefault();
                if (!surface)
                {
                    error = L"no render target surface";
                    return false;
                }
                HDC surface_dc{};
                if (FAILED(surface->GetDC(FALSE, &surface_dc)))
                {
                    error = L"IDXGISurface1::GetDC failed";
                    return false;
                }
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(info.bmiHeader);
                info.bmiHeader.biWidth = width;
                info.bmiHeader.biHeight = -height;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                void* bits{};
                HBITMAP dib = ::CreateDIBSection(surface_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                HDC memory_dc = ::CreateCompatibleDC(surface_dc);
                bool copied = false;
                if (dib != nullptr && memory_dc != nullptr)
                {
                    HGDIOBJ old = ::SelectObject(memory_dc, dib);
                    copied = ::BitBlt(memory_dc, 0, 0, width, height, surface_dc, 0, 0, SRCCOPY) != FALSE;
                    ::GdiFlush();
                    if (copied)
                    {
                        image.width = width;
                        image.height = height;
                        const uint32_t* source = static_cast<const uint32_t*>(bits);
                        image.pixels.assign(source, source + static_cast<size_t>(width) * static_cast<size_t>(height));
                    }
                    ::SelectObject(memory_dc, old);
                }
                if (memory_dc != nullptr)
                    ::DeleteDC(memory_dc);
                if (dib != nullptr)
                    ::DeleteObject(dib);
                RECT empty{};
                surface->ReleaseDC(&empty);
                if (!copied)
                {
                    error = L"read back failed";
                    return false;
                }
                return true;
            }
            catch (CHResultException& ex)
            {
                error = L"Direct2D error " + std::to_wstring(static_cast<long>(ex.GetHResult()));
            }
            catch (...)
            {
                error = L"exception while drawing";
            }
            return false;
        }

    protected:
        void InitTaskbarWnd() override {}
        void AdjustTaskbarWndPos(bool) override {}
        void ResetTaskbarPos() override {}
        void CheckTaskbarOnTopOrBottom() override { m_taskbar_on_top_or_bottom = true; }
        HWND GetParentHwnd() override { return nullptr; }
    };

    /////////////////////////////////////////////////////////////////////////
    // Fake readings

    constexpr bool LHM_BUILD =
#ifdef WITHOUT_TEMPERATURE
        false;
#else
        true;
#endif

    constexpr unsigned long long KB = 1024ULL, MB = KB * 1024ULL, GB = MB * 1024ULL;
    constexpr int TOTAL_MEMORY_KB = 32612000;       // 31.1 GB usable of 2 x 16 GB

    struct Readings
    {
        int cpu{ -1 }, ram{ -1 }, gpu{ -1 }, hdd{ -1 };
        float cpu_t{ -1.f }, gpu_t{ -1.f }, ram_t{ -1.f }, mb_t{ -1.f }, hdd_t{ -1.f }, freq{ -1.f };
        unsigned long long up{}, down{}, today_up{}, today_down{};
    };

    Readings IdleReadings() { return { 1, 22, 0, 0, 36.f, 33.f, 33.f, 31.f, 30.f, 3.81f, 120, 2150, 12 * MB, 85 * MB }; }
    // CHECKIT_RENDER_FRAME=<n> (website demo): frame n of a looping sequence around the typical readings; 0 or unset = typical
    int RenderFrame()
    {
        wchar_t buf[16]{};
        return ::GetEnvironmentVariableW(L"CHECKIT_RENDER_FRAME", buf, 16) ? _wtoi(buf) : 0;
    }
    Readings TypicalReadings()
    {
        Readings r{ 12, 48, 3, 3, 52.f, 42.f, 40.f, 44.f, 38.f, 4.62f,
            static_cast<unsigned long long>(std::llround(2.69 * MB)), static_cast<unsigned long long>(std::llround(377.3 * KB)), 1229 * MB, 8908 * MB };
        const int k = RenderFrame();
        if (k > 0)
        {
            const double a = k * 0.9;
            auto clampi = [](double v) { return (std::max)(1, (std::min)(99, static_cast<int>(std::lround(v)))); };
            r.cpu = clampi(12 + 9 * std::sin(a) + 5 * std::sin(a * 2.3));
            r.gpu = clampi(3 + 4 * (1 + std::sin(a * 1.7 + 1)));
            r.ram = clampi(48 + 1.5 * std::sin(a * 0.5));
            r.hdd = clampi(3 + 2 * (1 + std::sin(a * 1.3 + 2)));
            r.cpu_t = static_cast<float>(std::lround(52 + 4 * std::sin(a * 0.8)));
            r.gpu_t = static_cast<float>(std::lround(42 + 2 * std::sin(a * 0.6 + 1)));
            r.mb_t = static_cast<float>(std::lround(44 + 1 * std::sin(a * 0.4)));
            r.freq = static_cast<float>(std::lround((4.62 + 0.3 * std::sin(a * 1.1)) * 100) / 100.0);
            r.down = static_cast<unsigned long long>(std::llround((2.69 + 1.9 * std::sin(a * 1.2) + 0.8 * std::sin(a * 3.1)) * MB * 0.999 + 0.15 * MB));
            r.up = static_cast<unsigned long long>(std::llround((377.3 + 260 * std::sin(a * 1.5 + 2)) * KB));
        }
        return r;
    }
    Readings MaxReadings()
    {
        return { 100, 100, 100, 100, 95.f, 95.f, 95.f, 95.f, 95.f, 5.45f,
            static_cast<unsigned long long>(std::llround(999.9 * MB)), static_cast<unsigned long long>(std::llround(9.99 * GB)), 1011 * GB, 10106 * GB };
    }

    void ApplyReadings(Readings r)
    {
        if (!LHM_BUILD)
            r.cpu_t = r.gpu_t = r.ram_t = r.mb_t = r.hdd_t = -1.f;     //the lite build reads no temperatures
        theApp.m_cpu_usage = r.cpu;
        theApp.m_memory_usage = r.ram;
        theApp.m_total_memory = TOTAL_MEMORY_KB;
        theApp.m_used_memory = r.ram >= 0 ? static_cast<int>(static_cast<long long>(TOTAL_MEMORY_KB) * r.ram / 100) : 0;
        theApp.m_gpu_usage = r.gpu;
        theApp.m_hdd_usage = r.hdd;
        //Bluetooth devices with a battery (the summary hover card): one low
        CDeviceBattery::Instance().SetDevicesForTest({ { L"MX Master 3S", L"t1", 80 }, { L"Keyboard K380", L"t2", 15 }, { L"WH-1000XM5", L"t3", 55 } });
        //Video memory: 16 GB card, 13 % in use at idle, nearly full at 100 % GPU
        theApp.m_gpu_vram_total = 16ULL * 1024 * 1024 * 1024;
        theApp.m_gpu_vram_used = r.gpu < 0 ? 0 : static_cast<unsigned long long>(theApp.m_gpu_vram_total * (0.13 + 0.86 * r.gpu / 100.0));
        theApp.m_gpu_vram_usage = r.gpu < 0 ? -1 : static_cast<int>(std::lround(theApp.m_gpu_vram_used * 100.0 / theApp.m_gpu_vram_total));
        theApp.m_cpu_temperature = r.cpu_t;
        theApp.m_gpu_temperature = r.gpu_t;
        theApp.m_memory_temperature = r.ram_t;
        theApp.m_main_board_temperature = r.mb_t;
        theApp.m_hdd_temperature = r.hdd_t;
        theApp.m_cpu_freq = r.freq;
        theApp.m_out_speed = r.up;
        theApp.m_in_speed = r.down;
        theApp.m_today_up_traffic = r.today_up;
        theApp.m_today_down_traffic = r.today_down;
        theApp.m_link_rx_bps = theApp.m_link_tx_bps = 1000000000ULL;      //1 Gbit/s
    }

    // Deterministic variation for histories: 1 +- about 0.6, the last sample exactly 1
    double Wobble(int i, int count, int seed)
    {
        if (i == count - 1)
            return 1.0;
        return (std::max)(0.0, 1.0 + 0.35 * std::sin(i * 0.41 + seed) + 0.22 * std::sin(i * 1.13 + 2.0 * seed));
    }

    // The Sparkline style's graphs: 60 ticks of the readings, varied, the last tick exactly the current readings
    void FillStyleHistory()
    {
        CTaskBarModernLayout::ClearHistory();
        const int cpu = theApp.m_cpu_usage, gpu = theApp.m_gpu_usage, ram = theApp.m_memory_usage, hdd = theApp.m_hdd_usage;
        const float cpu_t = theApp.m_cpu_temperature, gpu_t = theApp.m_gpu_temperature, mb_t = theApp.m_main_board_temperature;
        const float hdd_t = theApp.m_hdd_temperature, freq = theApp.m_cpu_freq;
        constexpr int TICKS = 60;
        auto usage = [](int value, int t, int seed, double depth)
        {
            if (value < 0)
                return value;
            const int k = RenderFrame();     // later frames scroll the history along
            const double f = 1.0 + (Wobble(t + k, TICKS + k, seed) - 1.0) * depth;
            return (std::max)(0, (std::min)(100, static_cast<int>(std::lround(value * f))));
        };
        auto temperature = [](float value, int t, int seed)
        {
            const int k = RenderFrame();
            return value <= 0.f ? value : value * static_cast<float>(1.0 + (Wobble(t + k, TICKS + k, seed) - 1.0) * 0.08);
        };
        for (int t = 0; t < TICKS; t++)
        {
            theApp.m_cpu_usage = usage(cpu, t, 1, 1.0);
            theApp.m_gpu_usage = usage(gpu, t, 2, 1.0);
            theApp.m_memory_usage = usage(ram, t, 3, 0.06);     //memory moves slowly
            theApp.m_hdd_usage = usage(hdd, t, 7, 1.0);
            theApp.m_cpu_temperature = temperature(cpu_t, t, 4);
            theApp.m_gpu_temperature = temperature(gpu_t, t, 5);
            theApp.m_main_board_temperature = temperature(mb_t, t, 6);
            theApp.m_hdd_temperature = temperature(hdd_t, t, 8);
            CTaskBarModernLayout::RecordHistory();
        }
        theApp.m_cpu_usage = cpu;
        theApp.m_gpu_usage = gpu;
        theApp.m_memory_usage = ram;
        theApp.m_hdd_usage = hdd;
        theApp.m_cpu_temperature = cpu_t;
        theApp.m_gpu_temperature = gpu_t;
        theApp.m_main_board_temperature = mb_t;
        theApp.m_hdd_temperature = hdd_t;
        theApp.m_cpu_freq = freq;
    }

    /////////////////////////////////////////////////////////////////////////
    // Fake LibreHardwareMonitor snapshot (FAN / SENSOR rings; full build only)

    enum class Lhm { Owner, NonAdmin, None, Many, Long };

    void AddSensor(OHM::HardwareItem& hardware, OHM::SensorKind type, const wchar_t* segment, int index, const std::wstring& name, float value)
    {
        OHM::SensorReading reading;
        reading.type = type;
        reading.name = name;
        reading.identifier = hardware.identifier + L"/" + segment + L"/" + std::to_wstring(index);
        reading.index = index;
        reading.value = value;
        reading.has_value = true;
        reading.min = value * 0.8f;
        reading.has_min = true;
        reading.max = (type == OHM::SensorKind::Fan) ? (std::max)(value * 1.25f, 1500.f) : value * 1.3f;
        reading.has_max = true;
        hardware.sensors.push_back(std::move(reading));
    }

    OHM::HardwareItem Hardware(OHM::HardwareKind type, const std::wstring& name, const std::wstring& identifier, int parent = -1)
    {
        OHM::HardwareItem item;
        item.type = type;
        item.name = name;
        item.identifier = identifier;
        item.parent = parent;
        return item;
    }

    const wchar_t* const SENSOR_RING_SOURCE = L"/amdcpu/0/power/0";       //CPU package power

    OHM::SensorSnapshot FakeSnapshot(Lhm variant)
    {
        using K = OHM::SensorKind;
        OHM::SensorSnapshot snapshot;
        const bool long_names = (variant == Lhm::Long);
        const bool admin = (variant == Lhm::Owner || variant == Lhm::Many || variant == Lhm::Long);

        OHM::HardwareItem cpu = Hardware(OHM::HardwareKind::Cpu, long_names ? L"AMD Ryzen Threadripper PRO 7995WX 96-Cores" : L"AMD Ryzen 5 9600X", L"/amdcpu/0");
        if (admin)
        {
            AddSensor(cpu, K::Power, L"power", 0, long_names ? L"Package Power (SMU, Socket sTR5)" : L"Package", 45.3f);
            AddSensor(cpu, K::Temperature, L"temperature", 2, L"Core (Tctl/Tdie)", 52.f);
        }
        AddSensor(cpu, K::Load, L"load", 0, L"CPU Total", 12.f);
        snapshot.hardware.push_back(cpu);

        OHM::HardwareItem gpu = Hardware(OHM::HardwareKind::GpuNvidia,
            long_names ? L"NVIDIA GeForce RTX 5090 Laptop GPU with Max-Q Design and Dynamic Boost" : L"NVIDIA GeForce RTX 5060 Ti", L"/gpu-nvidia/0");
        AddSensor(gpu, K::Load, L"load", 0, L"GPU Core", 3.f);
        if (variant != Lhm::None)
        {
            AddSensor(gpu, K::Temperature, L"temperature", 0, L"GPU Core", 42.f);
            AddSensor(gpu, K::Temperature, L"temperature", 2, L"GPU Hot Spot", 51.2f);
            AddSensor(gpu, K::Power, L"power", 0, L"GPU Package", 18.4f);
            AddSensor(gpu, K::Fan, L"fan", 1, L"GPU Fan 1", 0.f);
            AddSensor(gpu, K::Fan, L"fan", 2, L"GPU Fan 2", 0.f);
            AddSensor(gpu, K::Control, L"control", 1, L"GPU Fan 1", 30.f);
            AddSensor(gpu, K::Control, L"control", 2, L"GPU Fan 2", 30.f);
        }
        snapshot.hardware.push_back(gpu);

        const int board_index = static_cast<int>(snapshot.hardware.size());
        snapshot.hardware.push_back(Hardware(OHM::HardwareKind::Motherboard,
            long_names ? L"MSI MAG B850M GAMING PLUS WIFI (MS-7E56) Rev 1.0" : L"MSI MAG B850M GAMING PLUS WIFI (MS-7E56)", L"/motherboard"));
        if (admin)
        {
            OHM::HardwareItem superio = Hardware(OHM::HardwareKind::SuperIO, long_names ? L"Nuvoton NCT6687D-R Super I/O Controller (Rev B)" : L"Nuvoton NCT6687D",
                L"/lpc/nct6687d/0", board_index);
            AddSensor(superio, K::Temperature, L"temperature", 0, L"CPU", 52.f);
            AddSensor(superio, K::Temperature, L"temperature", 1, L"System", 44.f);
            AddSensor(superio, K::Voltage, L"voltage", 0, L"Vcore", 1.236f);
            struct FanDef { const wchar_t* name; const wchar_t* long_name; float rpm; float duty; };
            const FanDef owner_fans[]{ { L"CPU Fan", L"CPU Fan (AIO Pump Header, Daisy-Chained)", 1040.f, 38.f }, { L"Pump Fan", L"Pump Fan", 0.f, 100.f },
                { L"System Fan #1", L"System Fan #1 (Front Intake)", 820.f, 30.f } };
            const FanDef many_fans[]{ { L"CPU Fan", L"", 1040.f, 38.f }, { L"Pump Fan", L"", 2150.f, 100.f }, { L"System Fan #1", L"", 820.f, 30.f },
                { L"System Fan #2", L"", 790.f, 30.f }, { L"System Fan #3", L"", 0.f, 0.f }, { L"System Fan #4", L"", 1105.f, 45.f },
                { L"System Fan #5", L"", 640.f, 25.f }, { L"System Fan #6", L"", 0.f, 0.f } };
            const FanDef* fans = (variant == Lhm::Many) ? many_fans : owner_fans;
            const int count = (variant == Lhm::Many) ? 8 : 3;
            for (int i = 0; i < count; i++)
            {
                const std::wstring name = (long_names && fans[i].long_name[0] != L'\0') ? fans[i].long_name : fans[i].name;
                AddSensor(superio, K::Fan, L"fan", i, name, fans[i].rpm);
                AddSensor(superio, K::Control, L"control", i, name, fans[i].duty);
            }
            snapshot.hardware.push_back(superio);
        }
        return snapshot;
    }

    // 60 monitor ticks of the ring engine with the snapshot (values varied, the last tick exact): histories, peaks, max
    void TickEngine(Lhm variant)
    {
#ifndef WITHOUT_TEMPERATURE
        const OHM::SensorSnapshot base = FakeSnapshot(variant);
        constexpr int TICKS = 60;
        for (int t = 0; t < TICKS; t++)
        {
            OHM::SensorSnapshot snapshot = base;
            snapshot.sequence = static_cast<unsigned long long>(t + 1);
            std::vector<OHM::WatchedSensor> watched;
            int seed = 0;
            for (auto& hardware : snapshot.hardware)
            {
                for (auto& reading : hardware.sensors)
                {
                    float factor = static_cast<float>(Wobble(t, TICKS, ++seed));
                    if (reading.type == OHM::SensorKind::Temperature || reading.type == OHM::SensorKind::Voltage)
                        factor = 1.f + (factor - 1.f) * 0.08f;
                    reading.value *= factor;
                    if (reading.type == OHM::SensorKind::Control)
                        reading.value = (std::min)(100.f, reading.value);
                    OHM::WatchedSensor sensor;
                    sensor.reading = reading;
                    sensor.hardware_type = hardware.type;
                    sensor.hardware_name = hardware.name;
                    sensor.hardware_identifier = hardware.identifier;
                    watched.push_back(std::move(sensor));
                }
            }
            CRingEngine::TickInput input;
            input.monitor_interval_ms = 1000;
            input.lhm_running = true;
            input.watched = &watched;
            input.watch_generation = 1;
            input.snapshot = &snapshot;
            input.gpu_temperature = 42.f;
            //A fixed clock: the peaks show 14:32 like the other fake data, so every run renders the same pixels
            SYSTEMTIME fixed{};
            fixed.wYear = 2026;
            fixed.wMonth = 11;
            fixed.wDay = 27;
            fixed.wHour = 14;
            fixed.wMinute = 32;
            input.fixed_time = &fixed;
            CRingEngine::Instance().OnMonitorTick(input);
        }
#else
        (void)variant;
#endif
    }

    // The FAN group enabled (every fan) and, optionally, a SENSOR group (CPU package power), after the derived groups
    void ConfigureCustomRings(bool sensor, int& fan_index, int& sensor_index)
    {
        RingSettings settings = CRingEngine::DeriveSettings();
        fan_index = sensor_index = -1;
        bool has_fan = false;
        for (auto& group : settings.groups)
        {
            if (group.kind == RingKind::FAN)
            {
                group.enabled = true;
                has_fan = true;
            }
        }
        if (!has_fan)
            settings.groups.push_back(CRingEngine::DefaultGroup(RingKind::FAN));
        if (sensor)
        {
            RingGroupConfig group = CRingEngine::DefaultGroup(RingKind::SENSOR);
            group.sources = { SENSOR_RING_SOURCE };
            settings.groups.push_back(group);
        }
        CRingEngine::Instance().ResetAll();
        CRingEngine::Instance().SetSettings(settings);
        for (size_t i = 0; i < settings.groups.size(); i++)
        {
            if (settings.groups[i].kind == RingKind::FAN && fan_index < 0)
                fan_index = static_cast<int>(i);
            if (settings.groups[i].kind == RingKind::SENSOR && sensor_index < 0)
                sensor_index = static_cast<int>(i);
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Settings of a case

    struct BaseSettings
    {
        TaskBarSettingData taskbar;
        bool fahrenheit{};
        bool last_light_mode{};
    };
    BaseSettings g_base;

    // The theme the case renders: what the program does when the theme is (or changes to) light / dark
    void ApplyTheme(bool light)
    {
        CWindowsSettingHelper::SetLightThemeForTest(light);
        auto& data = theApp.m_taskbar_data;
        if (light != g_base.last_light_mode && data.auto_adapt_light_theme)
            theApp.m_taskbar_default_style.ApplyDefaultStyle(light ? data.light_default_style : data.dark_default_style, data);
        //The harness always renders the transparent Direct2D window (the modern styles need it)
        if (theApp.IsWindows11Taskbar() && data.transparent_color == 0 && data.back_color == 0)
            data.transparent_color = data.back_color = 1;
        if (!data.IsTaskbarTransparent())
            data.SetTaskabrTransparent(true);
        data.disable_d2d = false;
        data.auto_set_background_color = false;
        data.update_layered_window_error_code = 0;
    }

    enum class TbData { Idle, Typical, Max, Missing, Labels, Fahrenheit, Extra, Single, All, CustomColors };
    struct TbDataset
    {
        TbData id;
        const wchar_t* name;
        const wchar_t* title;
        bool lhm_only;
    };
    const TbDataset TB_DATASETS[]{
        { TbData::Typical, L"typical", L"Typical (owner): CPU 12% 52°, GPU 3% 42°, RAM 48% 40°, MB 44°, up 2.69 MB/s, down 377.3 KB/s", false },
        { TbData::Idle, L"idle", L"Idle: low values", false },
        { TbData::Max, L"max", L"Max: 100%, 95°, up 999.9 MB/s, down 9.99 GB/s", false },
        { TbData::Missing, L"missing", L"Missing sensors: no temperatures, FAN ring with no fans (full build)", false },
        { TbData::Labels, L"labels", L"Long custom labels: Processor, Graphics, Memory, Mainboard, Network", false },
        { TbData::Fahrenheit, L"fahrenheit", L"°F: typical values, temperature unit Fahrenheit", false },
        { TbData::Extra, L"extra", L"Extra FAN + SENSOR (CPU package power) rings, typical values", true },
        { TbData::Single, L"single", L"Single group: CPU usage + temperature only", false },
        { TbData::All, L"all", L"All groups on: every built-in item", false },
        { TbData::CustomColors, L"customcolors", L"Custom colours: yellow / white / pale rings (contrast stress on the light taskbar)", false },
    };

    void SetLabels(RingSettings& settings)
    {
        for (auto& group : settings.groups)
        {
            switch (group.kind)
            {
            case RingKind::CPU: group.label = L"Processor"; break;
            case RingKind::GPU: group.label = L"Graphics"; break;
            case RingKind::RAM: group.label = L"Memory"; break;
            case RingKind::BOARD: group.label = L"Mainboard"; break;
            case RingKind::NET: group.label = L"Network"; break;
            default: break;
            }
        }
    }

    // Readings, items and ring settings of a taskbar dataset (on top of the base settings)
    void ApplyTaskbarDataset(TbData id)
    {
        theApp.m_taskbar_data = g_base.taskbar;
        theApp.m_taskbar_data.plugin_display_item = StringSet{};
        theApp.m_general_data.temperature_fahrenheit = g_base.fahrenheit;
        CRingEngine::Instance().ResetAll();
        switch (id)
        {
        case TbData::Idle: ApplyReadings(IdleReadings()); break;
        case TbData::Max: ApplyReadings(MaxReadings()); break;
        case TbData::Missing:
        {
            Readings r = TypicalReadings();
            r.cpu_t = r.gpu_t = r.ram_t = r.mb_t = r.hdd_t = -1.f;
            ApplyReadings(r);
            if (LHM_BUILD)
            {
                int fan = -1, sensor = -1;
                ConfigureCustomRings(false, fan, sensor);
                TickEngine(Lhm::None);
            }
            break;
        }
        default: ApplyReadings(TypicalReadings()); break;
        }
        auto& data = theApp.m_taskbar_data;
        switch (id)
        {
        case TbData::Labels:
        {
            data.disp_str.Get(TDI_CPU) = L"Processor ";
            data.disp_str.Get(TDI_GPU_USAGE) = L"Graphics ";
            data.disp_str.Get(TDI_MEMORY) = L"Memory ";
            data.disp_str.Get(TDI_MAIN_BOARD_TEMP) = L"Mainboard ";
            RingSettings settings = CRingEngine::DeriveSettings();
            SetLabels(settings);
            CRingEngine::Instance().SetSettings(settings);
            break;
        }
        case TbData::Fahrenheit:
            theApp.m_general_data.temperature_fahrenheit = true;
            break;
        case TbData::Extra:
        {
            int fan = -1, sensor = -1;
            ConfigureCustomRings(true, fan, sensor);
            TickEngine(Lhm::Owner);
            break;
        }
        case TbData::Single:
            data.display_item = DisplayItemSet{ TDI_CPU };
            if (LHM_BUILD)
                data.display_item.Add(TDI_CPU_TEMP);
            break;
        case TbData::All:
            data.display_item = DisplayItemSet{};
            for (DisplayItem item : AllDisplayItems)
                data.display_item.Add(item);
            break;
        case TbData::CustomColors:
        {
            RingSettings settings = CRingEngine::DeriveSettings();
            for (auto& group : settings.groups)
            {
                COLORREF color{};
                switch (group.kind)
                {
                case RingKind::CPU: color = RGB(0xFF, 0xFF, 0x00); break;      //yellow
                case RingKind::GPU: color = RGB(0xFF, 0xFF, 0xFF); break;      //white
                case RingKind::RAM: color = RGB(0xFF, 0xF5, 0x9D); break;      //pale yellow
                case RingKind::BOARD: color = RGB(0xF5, 0xF5, 0xF5); break;    //near white
                case RingKind::NET: color = RGB(0xFF, 0xEB, 0x3B); break;
                default: continue;
                }
                group.custom_color = true;
                group.color = color;
            }
            CRingEngine::Instance().SetSettings(settings);
            break;
        }
        default:
            break;
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // Fake flyout data (CDetailData)

    enum class FlyData { Full, Missing, Long, Many };
    struct FlyDataset
    {
        FlyData id;
        const wchar_t* name;
        const wchar_t* title;
    };
    const FlyDataset FLY_DATASETS[]{
        { FlyData::Full, L"full", L"Full data (elevated, every sensor)" },
        { FlyData::Missing, L"missing", L"Missing data: not elevated, PawnIO closed (no CPU / board / DIMM sensors, GPU only)" },
        { FlyData::Long, L"long", L"Long names (hardware, adapters, processes, sensors)" },
        { FlyData::Many, L"many", L"Many: 8 board fans, 8 temperatures, 4 DIMMs, 32 threads, 9 adapters" },
    };

    DetailPeak Peak(float value)
    {
        DetailPeak peak;
        peak.value = value;
        peak.valid = true;
        peak.hour = 14;
        peak.minute = 32;
        return peak;
    }

    DetailHistory History(double target, int seed, double max_value = -1.0)
    {
        DetailHistory history;
        history.interval_ms = 1000;
        history.capacity = 60;
        for (int i = 0; i < 60; i++)
        {
            double value = target * Wobble(i, 60, seed);
            if (max_value > 0.0)
                value = (std::min)(value, max_value);
            history.values.push_back(static_cast<float>(value));
        }
        return history;
    }

    DetailProcess Process(const wchar_t* name, const wchar_t* exe, float cpu, unsigned long long bytes)
    {
        DetailProcess process;
        process.name = name;
        process.exe_name = exe;
        process.pid = 4242;
        process.instance_count = 1;
        process.cpu_percent = cpu;
        process.private_bytes = bytes;
        return process;
    }

    DetailSensorValue Sensor(const std::wstring& name, float value)
    {
        DetailSensorValue sensor;
        sensor.name = sensor.source_name = name;
        sensor.value = value;
        sensor.min.Set(value * 0.8f);
        sensor.max.Set(value * 1.2f);
        return sensor;
    }

    DetailAdapter Adapter(const wchar_t* friendly, const wchar_t* description, DetailAdapterKind kind, const wchar_t* ipv4, unsigned long long link)
    {
        DetailAdapter adapter;
        adapter.luid = 1;
        adapter.friendly_name = friendly;
        adapter.description = description;
        adapter.kind = kind;
        if (ipv4 != nullptr)
            adapter.ipv4.Set(ipv4);
        if (link != 0)
        {
            adapter.receive_link_bps.Set(link);
            adapter.transmit_link_bps.Set(link);
        }
        return adapter;
    }

    DetailCache Cache(unsigned long long size, int instances, int ways, bool uniform = true)
    {
        DetailCache cache;
        cache.size = size;
        cache.instances = instances;
        cache.total = size * static_cast<unsigned long long>(instances);
        cache.uniform = uniform;
        cache.associativity = ways;
        cache.line_size = 64;
        return cache;
    }

    DetailSensorValue Fan(const std::wstring& name, float rpm, float duty)
    {
        DetailSensorValue sensor = Sensor(name, rpm);
        sensor.percent.Set(duty);
        return sensor;
    }

    DetailSensorValue KeySensor(const std::wstring& name, float value, bool key)
    {
        DetailSensorValue sensor = Sensor(name, value);
        sensor.key = key;
        return sensor;
    }

    DetailProcess FullProcess(const wchar_t* name, const wchar_t* exe, unsigned long pid, int instances, float cpu, unsigned long long bytes, int threads,
        unsigned long handles)
    {
        DetailProcess process = Process(name, exe, cpu, bytes);
        process.pid = pid;
        process.instance_count = instances;
        process.thread_count = threads;
        process.handle_count = handles;
        process.working_set = bytes + bytes / 3;
        process.commit_bytes = bytes + bytes / 5;
        return process;
    }

    //Real image paths for the processes every Windows PC has (and CheckIT itself), so the lists show real app icons;
    //the others keep no path and show the stock application icon, as a process that cannot be opened does
    std::vector<DetailProcess> WithIconPaths(std::vector<DetailProcess> list)
    {
        wchar_t windows[MAX_PATH]{};
        ::GetWindowsDirectoryW(windows, MAX_PATH);
        wchar_t self[MAX_PATH * 2]{};
        ::GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
        for (DetailProcess& process : list)
        {
            if (_wcsicmp(process.exe_name.c_str(), L"explorer.exe") == 0)
                process.image_path = std::wstring(windows) + L"\\explorer.exe";
            else if (_wcsicmp(process.exe_name.c_str(), L"dwm.exe") == 0)
                process.image_path = std::wstring(windows) + L"\\System32\\dwm.exe";
            else if (_wcsicmp(process.exe_name.c_str(), L"Taskmgr.exe") == 0)
                process.image_path = std::wstring(windows) + L"\\System32\\Taskmgr.exe";
            else if (_wcsicmp(process.exe_name.c_str(), L"CheckIT.exe") == 0)
                process.image_path = self;
        }
        return list;
    }

    //Ten processes, sorted by CPU (by_memory = false) or by private memory
    std::vector<DetailProcess> TopTen(bool by_memory, bool long_names)
    {
        std::vector<DetailProcess> list{
            FullProcess(long_names ? L"Microsoft Edge WebView2 Runtime Helper Process (Renderer)" : L"Google Chrome", L"chrome.exe", 13872, 24, 4.2f, 1350 * MB, 412, 9840),
            FullProcess(L"Visual Studio Code", L"Code.exe", 22140, 11, 2.1f, 820 * MB, 236, 5120),
            FullProcess(L"Desktop Window Manager", L"dwm.exe", 1532, 1, 0.8f, 160 * MB, 24, 3310),
            FullProcess(L"Discord", L"Discord.exe", 9020, 7, 0.6f, 540 * MB, 120, 2780),
            FullProcess(L"Windows Explorer", L"explorer.exe", 6884, 1, 0.5f, 210 * MB, 148, 4620),
            FullProcess(L"Steam Client WebHelper", L"steamwebhelper.exe", 11204, 6, 0.4f, 380 * MB, 96, 1840),
            FullProcess(L"Antimalware Service Executable", L"MsMpEng.exe", 4120, 1, 0.4f, 410 * MB, 62, 1205),
            FullProcess(L"Task Manager", L"Taskmgr.exe", 15360, 1, 0.3f, 290 * MB, 88, 1490),
            FullProcess(L"System", L"System", 4, 1, 0.2f, 12 * MB, 284, 7120),
            FullProcess(L"CheckIT", L"CheckIT.exe", 18432, 1, 0.1f, 46 * MB, 28, 612),
        };
        if (by_memory)
            std::sort(list.begin(), list.end(), [](const DetailProcess& a, const DetailProcess& b) { return a.private_bytes > b.private_bytes; });
        return WithIconPaths(std::move(list));
    }

    DetailAdapter FullAdapter(DetailAdapter adapter, int index, const std::wstring& mac, int prefix, const wchar_t* gateway, bool wifi)
    {
        adapter.guid = L"{6A1F3C2E-4B5D-4E7F-9A0B-1C2D3E4F5A6" + std::to_wstring(index % 10) + L"}";
        adapter.if_index.Set(10 + index);
        adapter.media_type.Set(wifi ? L"Wi-Fi" : (adapter.kind == DetailAdapterKind::Virtual ? L"Tunnel" : L"Ethernet"));
        adapter.mac.Set(mac);
        if (adapter.ipv4.valid)
        {
            adapter.ipv4_prefix.Set(prefix);
            adapter.subnet_mask.Set(prefix == 24 ? L"255.255.255.0" : (prefix == 20 ? L"255.255.240.0" : L"255.192.0.0"));
            adapter.ipv4_addresses.push_back(adapter.ipv4.value + L"/" + std::to_wstring(prefix));
        }
        if (gateway != nullptr)
        {
            adapter.ipv6_addresses = { L"2001:db8:4a2c:1f00::" + std::to_wstring(20 + index) + L"/64", L"2001:db8:4a2c:1f00:9c4e:2b1a:77d0:3e51/64" };
            adapter.gateways = { gateway, L"fe80::1" };
            adapter.dns_servers = { gateway, L"1.1.1.1", L"2606:4700:4700::1111" };
            adapter.dns_suffix.Set(L"lan");
            adapter.dhcp_enabled.Set(true);
            adapter.dhcp_server.Set(gateway);
        }
        else
            adapter.dhcp_enabled.Set(false);
        adapter.ipv6_link_local.Set(L"fe80::1c2b:3a4d:5e6f:70" + std::to_wstring(10 + index));
        adapter.mtu.Set(adapter.kind == DetailAdapterKind::Virtual ? 1280 : 1500);
        adapter.bytes_received.Set((48ULL + static_cast<unsigned long long>(index) * 7ULL) * GB);
        adapter.bytes_sent.Set((3ULL + static_cast<unsigned long long>(index)) * GB);
        if (wifi)
        {
            adapter.receive_link_bps.Set(2402000000ULL);
            adapter.transmit_link_bps.Set(1729000000ULL);
            DetailWifi info;
            info.ssid.Set(L"Home-6E");
            info.bssid.Set(L"A4:2B:B0:7C:11:E2");
            info.profile.Set(L"Home-6E");
            info.signal_percent.Set(86);
            info.rssi_dbm.Set(-52);
            info.channel.Set(37);
            info.frequency_mhz.Set(6135);
            info.band.Set(L"6 GHz");
            info.phy.Set(L"802.11be (Wi-Fi 7)");
            info.security.Set(L"WPA3-Personal");
            info.rx_rate_bps.Set(2402000000ULL);
            info.tx_rate_bps.Set(1729000000ULL);
            adapter.wifi.Set(info);
        }
        return adapter;
    }

    //Every field added for the wide flyouts (DetailData.h): valid in 'full' / 'long' / 'many'; 'missing' leaves them unset
    //(static information not read yet, not elevated); lite drops the LHM ones afterwards (ResetExtendedLhmFields)
    void ApplyExtendedFields(CpuDetail& cpu, GpuDetail& gpu, RamDetail& ram, BoardDetail& board, NetDetail& net, bool long_names, bool many)
    {
        const int cores = cpu.cores.value;
        cpu.vendor.Set(L"AMD");
        cpu.architecture.Set(L"x64");
        cpu.identifier.Set(long_names ? L"AMD64 Family 25 Model 24 Stepping 1" : L"AMD64 Family 26 Model 68 Stepping 0");
        cpu.socket.Set(long_names ? L"sTR5" : L"AM5");
        cpu.packages.Set(1);
        cpu.base_clock_mhz.Set(long_names ? 2500.f : (many ? 4300.f : 3900.f));
        cpu.l1_data_cache.Set(Cache(48 * KB, cores, 12));
        cpu.l1_instruction_cache.Set(Cache(32 * KB, cores, 8));
        cpu.l2_cache.Set(Cache(1 * MB, cores, 16));
        if (many)
        {
            DetailCache l3 = Cache(96 * MB, 2, 16, false);     //9950X3D: one V-cache CCD (96 MB) and one plain CCD (32 MB)
            l3.total = 128 * MB;
            cpu.l3_cache.Set(l3);
        }
        else
            cpu.l3_cache.Set(Cache(32 * MB, long_names ? 12 : 1, 16));
        cpu.uptime_seconds.Set(3ULL * 86400ULL + 7ULL * 3600ULL + 42ULL * 60ULL);
        cpu.process_count.Set(312);
        cpu.thread_count.Set(4876);
        cpu.handle_count.Set(162430);
        cpu.top_processes = TopTen(false, long_names);
        cpu.cores_power.Set(28.7f);
        cpu.soc_power.Set(9.6f);
        cpu.core_voltage.Set(1.236f);
        cpu.bus_clock_mhz.Set(100.f);
        cpu.max_clock_seen_mhz.Set(many ? 5752.f : 5450.f);
        cpu.core_clocks.clear();
        for (int i = 0; i < cores; i++)
            cpu.core_clocks.push_back(Sensor(L"Core #" + std::to_wstring(i + 1), 4200.f + static_cast<float>((i * 137) % 1100)));
        cpu.temperatures = { Sensor(L"Core (Tctl/Tdie)", 52.f), Sensor(L"CCD1 (Tdie)", 49.5f) };
        if (many)
        {
            cpu.temperatures.push_back(Sensor(L"CCD2 (Tdie)", 47.25f));
            for (int i = 0; i < cores; i++)
                cpu.temperatures.push_back(Sensor(L"Core #" + std::to_wstring(i + 1), 44.f + static_cast<float>((i * 7) % 12)));
        }
        cpu.voltages = { Sensor(L"Core (SVI3 TFN)", 1.236f), Sensor(L"SoC (SVI3 TFN)", 1.204f) };
        for (int i = 0; i < (many ? cores : 2); i++)
            cpu.voltages.push_back(Sensor(L"Core #" + std::to_wstring(i + 1) + L" VID", 1.18f + 0.01f * static_cast<float>(i % 6)));
        cpu.powers = { Sensor(L"Package", 45.3f), Sensor(L"Core (SVI3 TFN)", 28.7f), Sensor(L"SoC (SVI3 TFN)", 9.6f) };
        for (int i = 0; i < (many ? cores : 0); i++)
            cpu.powers.push_back(Sensor(L"Core #" + std::to_wstring(i + 1) + L" (SMU)", 1.2f + 0.3f * static_cast<float>(i % 5)));

        gpu.vendor.Set(L"NVIDIA");
        gpu.driver_version.Set(L"32.0.15.7680");
        gpu.driver_version_vendor.Set(L"576.80");
        gpu.driver_date.Set(L"2025-06-12");
        gpu.shared_memory_total.Set(15 * GB + 900 * MB);
        gpu.pcie_max_gen.Set(5);
        gpu.pcie_max_width.Set(long_names ? 16 : 8);
        gpu.pcie_current_gen.Set(1);
        gpu.pcie_current_width.Set(long_names ? 16 : 8);
        gpu.memory_junction.Set(56.f);
        gpu.power_limit.Set(180.f);
        gpu.shared_memory_used.Set(310 * MB);
        gpu.fan_percent.Set(30.f);
        gpu.load_3d.Set(4.f);
        gpu.load_copy.Set(0.5f);
        gpu.load_video_decode.Set(12.f);
        gpu.load_video_encode.Set(0.f);
        gpu.load_memory_controller.Set(6.f);
        gpu.load_video_engine.Set(12.f);
        gpu.load_bus.Set(1.f);
        gpu.pcie_rx.Set(42 * MB);
        gpu.pcie_tx.Set(3 * MB);
        gpu.fans = { Fan(L"GPU Fan 1", 0.f, 30.f), Fan(L"GPU Fan 2", 0.f, 30.f) };
        if (many)
            gpu.fans.push_back(Fan(L"GPU Fan 3", 1120.f, 38.f));
        gpu.temperatures = { Sensor(L"GPU Core", 42.f), Sensor(L"GPU Hot Spot", 51.2f), Sensor(L"GPU Memory Junction", 56.f) };
        gpu.clocks = { Sensor(L"GPU Core", 247.f), Sensor(L"GPU Memory", 405.f), Sensor(L"GPU Video", 555.f) };
        gpu.loads = { Sensor(L"GPU Core", 3.f), Sensor(L"GPU Memory Controller", 6.f), Sensor(L"GPU Video Engine", 12.f), Sensor(L"GPU Bus", 1.f),
            Sensor(L"D3D 3D", 4.f), Sensor(L"D3D Copy", 0.5f), Sensor(L"D3D Video Decode", 12.f), Sensor(L"D3D Video Encode", 0.f) };
        gpu.powers = { Sensor(L"GPU Package", 18.4f), Sensor(L"GPU Power Limit", 180.f) };

        const unsigned long long total = ram.total.value;
        ram.installed.Set(static_cast<unsigned long long>(ram.module_count.value) * 16ULL * GB);
        ram.hardware_reserved.Set(ram.installed.value > total ? ram.installed.value - total : 0ULL);
        ram.available.Set(total - ram.used.value);
        ram.modified.Set(180 * MB);
        ram.standby.Set(total * 27ULL / 100ULL);
        ram.free.Set(ram.available.value > ram.standby.value ? ram.available.value - ram.standby.value : 0ULL);
        ram.in_use.Set(ram.used.value > ram.modified.value ? ram.used.value - ram.modified.value : 0ULL);
        ram.compressed.Set(420 * MB);
        ram.paged_pool.Set(780 * MB);
        ram.non_paged_pool.Set(410 * MB);
        ram.page_file_total.Set(many ? 32 * GB : 4864 * MB);
        ram.page_file_used.Set(310 * MB);
        ram.page_file_peak.Set(1220 * MB);
        ram.page_file_count.Set(many ? 2 : 1);
        for (size_t i = 0; i < ram.modules.size(); i++)
        {
            ram.modules[i].bank = std::wstring(L"P0 CHANNEL ") + static_cast<wchar_t>(L'A' + static_cast<int>(i % 2));
            ram.modules[i].configured_voltage = 1.35f;
        }
        ram.top_processes = TopTen(true, long_names);

        board.manufacturer.Set(L"Micro-Star International Co., Ltd.");
        board.product.Set(long_names ? L"MAG B850M GAMING PLUS WIFI (MS-7E56) Rev 1.0" : L"MAG B850M GAMING PLUS WIFI (MS-7E56)");
        board.version.Set(L"1.0");
        board.system_manufacturer.Set(L"Micro-Star International Co., Ltd.");
        board.system_product.Set(L"MS-7E56");
        board.bios_vendor.Set(L"American Megatrends International, LLC.");
        board.bios_version.Set(L"1.A60");
        board.bios_date.Set(L"2025-06-04");
        for (size_t i = 0; i < board.fans.size(); i++)
            board.fans[i].percent.Set(board.fans[i].value > 0.f ? 30.f + static_cast<float>((i * 9) % 50) : 0.f);
        board.all_voltages = { KeySensor(L"Vcore", 1.236f, true), KeySensor(L"+5V", 5.04f, true), KeySensor(L"+12V", 12.192f, true),
            KeySensor(L"CPU SoC", 1.204f, true), KeySensor(L"DRAM", 1.35f, true), KeySensor(L"+3.3V", 3.344f, true), KeySensor(L"CPU 1P8", 1.81f, false),
            KeySensor(L"VSB", 3.36f, false), KeySensor(L"VBat", 3.12f, false), KeySensor(L"VTT", 1.012f, false) };
        if (many)
        {
            for (int i = 0; i < 8; i++)
                board.all_voltages.push_back(KeySensor(L"Voltage #" + std::to_wstring(11 + i), 0.9f + 0.05f * static_cast<float>(i), false));
        }

        net.session_up.Set(1240 * MB);
        net.session_down.Set(18 * GB + 300 * MB);
        net.session_seconds.Set(2ULL * 3600ULL + 14ULL * 60ULL);
        net.all_connections = true;
        if (net.adapter.valid)
            net.adapter.Set(FullAdapter(net.adapter.value, 0, L"D8-43-AE-12-9F-01", 24, L"192.168.1.1", false));
        for (size_t i = 0; i < net.other_adapters.size(); i++)
        {
            DetailAdapter& adapter = net.other_adapters[i];
            const bool wifi = (adapter.kind == DetailAdapterKind::WiFi);
            const int index = static_cast<int>(i) + 1;
            const std::wstring mac = L"02-15-5D-4E-0" + std::to_wstring(index % 10) + L"-A" + std::to_wstring(index % 10);
            adapter = FullAdapter(adapter, index, mac, adapter.kind == DetailAdapterKind::Virtual ? (i == 1 ? 10 : 20) : 24, wifi ? L"192.168.1.1" : nullptr, wifi);
        }
    }

    //Lite: LibreHardwareMonitor is not in the build; drop every new field that comes from it
    void ResetExtendedLhmFields(CpuDetail& cpu, GpuDetail& gpu, BoardDetail& board)
    {
        cpu.cores_power.Reset();
        cpu.soc_power.Reset();
        cpu.core_voltage.Reset();
        cpu.bus_clock_mhz.Reset();
        cpu.max_clock_seen_mhz.Reset();
        cpu.core_clocks.clear();
        cpu.temperatures.clear();
        cpu.voltages.clear();
        cpu.powers.clear();
        gpu.memory_junction.Reset();
        gpu.power_limit.Reset();
        gpu.shared_memory_used.Reset();
        gpu.fan_percent.Reset();
        gpu.load_3d.Reset();
        gpu.load_copy.Reset();
        gpu.load_video_decode.Reset();
        gpu.load_video_encode.Reset();
        gpu.load_memory_controller.Reset();
        gpu.load_video_engine.Reset();
        gpu.load_bus.Reset();
        gpu.pcie_rx.Reset();
        gpu.pcie_tx.Reset();
        gpu.fans.clear();
        gpu.temperatures.clear();
        gpu.clocks.clear();
        gpu.loads.clear();
        gpu.powers.clear();
        board.all_voltages.clear();
    }

    //A fake usage history for the render test (CUsageHistory::SetSource): 420 days, deterministic, today first in kB
    bool FakeUsageSource(std::vector<HistoryTraffic>* past_days, unsigned long long& today_up, unsigned long long& today_down)
    {
        today_up = 310ULL * MB;
        today_down = 4ULL * GB + 700ULL * MB;
        if (past_days == nullptr)
            return true;
        past_days->clear();
        const UsageDate today = CUsageHistory::Today();
        const int today_number = CUsageHistory::DayNumber(today);
        for (int i = 1; i <= 420; i++)
        {
            if (i % 37 == 0)
                continue;       //days the PC was off
            const UsageDate date = CUsageHistory::FromDayNumber(today_number - i);
            HistoryTraffic day{};
            day.year = date.year;
            day.month = date.month;
            day.day = date.day;
            day.up_kBytes = static_cast<unsigned __int64>(200 + (i * 7919) % 900) * 1024ULL;
            day.down_kBytes = static_cast<unsigned __int64>(2000 + (i * 104729) % 9000) * 1024ULL;
            day.mixed = (i > 380);      //old records without the up/down split
            past_days->push_back(day);
        }
        return true;
    }

    // 1.0.5: fixed Bluetooth / Wi-Fi / network data for the wireless tabs (the managers never start in the render test).
    // 1.0.6: every name and address here is made up (network names, hardware addresses, 192.168.1.x): keep it that way,
    // never paste values from a real network into the fixtures.
    void SetWirelessFixtures()
    {
        FILETIME ft{};
        ::GetSystemTimeAsFileTime(&ft);
        const int64_t now = static_cast<int64_t>((static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime);
        constexpr int64_t MIN = 600'000'000LL, HOUR = 60 * MIN, DAY = 24 * HOUR;

        Bt::Snapshot bt;
        bt.adapter = { true, true, true, L"MediaTek Bluetooth Adapter", L"5.4", L"PC", L"AABBCCDDEEFF" };
        bt.devices.push_back({ L"A1B2C3D4E5F6", L"soundcore Liberty 5", Bt::Kind::Headset, true, true, true, 64, now - 2 * HOUR, now - 2 * HOUR - 14 * MIN });
        bt.devices.push_back({ L"112233445566", L"Galaxy S25 Ultra", Bt::Kind::Phone, true, false, false, 80, now - 3 * HOUR, now - 3 * HOUR, false, 20 });  //a phone: its level in steps of 20
        bt.devices.push_back({ L"665544332211", L"MX Master 3S", Bt::Kind::Mouse, false, false, false, -1, now - 2 * DAY, 0 });
        bt.devices.push_back({ L"0A0B0C0D0E0F", L"Android TV", Bt::Kind::TV, false, true, false, -1, now - 211 * DAY, 0 });
        std::vector<Bt::BatterySample> history;
        for (int i = 0; i <= 24 * 6; i++)        //24 h, one sample per 10 min: charged to 100 % 9 h ago, draining since
        {
            const int64_t t = now - 24 * HOUR + i * 10 * MIN;
            const double h = static_cast<double>(t - (now - 24 * HOUR)) / static_cast<double>(HOUR);
            int p = 0;
            if (h < 6.0)
                p = static_cast<int>(70 - h * 9.0);
            else if (h < 7.0)
                continue;       //disconnected
            else if (h < 15.0)
                p = static_cast<int>((std::min)(100.0, 20 + (h - 7.0) * 30.0));
            else
                p = static_cast<int>(100 - (h - 15.0) * 4.0);
            history.push_back({ t, p });
        }
        //The phone: its level in steps of 20 (100 until 6 h ago, then 80)
        std::vector<Bt::BatterySample> phone_history;
        for (int i = 0; i <= 24 * 6; i++)
        {
            const int64_t t = now - 24 * HOUR + i * 10 * MIN;
            phone_history.push_back({ t, t < now - 6 * HOUR ? 100 : 80 });
        }
        Bt::CBluetooth::Instance().SetForTest(bt, { { L"A1B2C3D4E5F6", history }, { L"112233445566", phone_history } });

        Wifi::Snapshot w;
        w.present = true;
        w.adapter = L"MediaTek Wi-Fi 7 MT7925 Wireless LAN Card";
        w.radio_on = true;
        w.connection = { true, L"Home_5G", L"b0:4e:26:10:20:5c", L"Home_5G", L"WPA2-Personal", L"Wi-Fi 6 (802.11ax)", 78, -58, 153, 5.f, 31, 864.0, 720.6, L"192.168.1.40" };
        for (int i = 0; i < 120; i++)
            w.signal.push_back({ now - (120 - i) * 5 * 10'000'000LL, -58 - static_cast<int>(4.0 * std::sin(i * 0.21)) - (i > 70 && i < 82 ? 9 : 0), 78 });
        auto net = [&](const wchar_t* ssid, const wchar_t* bssid, int q, int rssi, int ch, float band, const wchar_t* sec, const wchar_t* std_, int use, bool conn, bool saved)
        {
            w.nearby.push_back({ ssid, bssid, q, rssi, ch, band, sec, std_, use, conn, saved });
        };
        net(L"Home_5G", L"b0:4e:26:10:20:5c", 78, -58, 153, 5.f, L"WPA2-Personal", L"Wi-Fi 6", 31, true, true);
        net(L"", L"7a:10:20:30:40:cb", 69, -62, 2, 2.4f, L"WPA2-Personal", L"Wi-Fi 4", -1, false, false);
        net(L"Lakeview", L"c4:e9:84:01:02:31", 52, -71, 36, 5.f, L"WPA2-Personal", L"Wi-Fi 5", 12, false, false);
        net(L"Home_2.4G", L"b0:4e:26:10:20:5b", 49, -73, 6, 2.4f, L"WPA2-Personal", L"Wi-Fi 4", 44, false, false);
        net(L"Blue Door", L"50:d4:f7:0a:0b:9e", 38, -79, 6, 2.4f, L"WPA3-Personal", L"Wi-Fi 6", -1, false, false);
        net(L"", L"7a:10:20:30:40:cc", 24, -86, 40, 5.f, L"WPA2-Personal", L"Wi-Fi 5", -1, false, false);
        net(L"Cafe_Free", L"18:d6:c7:0c:0d:10", 21, -88, 11, 2.4f, L"Open", L"Wi-Fi 4", -1, false, false);
        w.saved.push_back({ L"Home_5G", L"Home_5G", true, true, true, L"WPA2-Personal" });
        w.saved.push_back({ L"Alex's Phone", L"Alex's Phone", true, false, false, L"WPA3-Personal" });
        w.saved.push_back({ L"Workshop", L"Workshop", false, false, false, L"WPA2-Personal" });
        Wifi::CWifi::Instance().SetForTest(w);

        Lan::Snapshot l;
        l.interface_name = L"Ethernet";
        l.subnet = L"192.168.1.0/24";
        auto dev = [&](const wchar_t* ip, const wchar_t* mac, const wchar_t* name, const wchar_t* vendor, Lan::Kind kind, bool self, bool gw, bool rnd, int64_t seen)
        {
            l.devices.push_back({ ip, mac, name, vendor, kind, self, gw, rnd, seen });
        };
        dev(L"192.168.1.20", L"d8:43:ae:12:9f:01", L"PC", L"", Lan::Kind::ThisPC, true, false, false, now);
        dev(L"192.168.1.1", L"b0:4e:26:10:20:e0", L"", L"TP-Link", Lan::Kind::Router, false, true, false, now);
        dev(L"192.168.1.52", L"8a:01:02:03:04:01", L"android-phone.local", L"", Lan::Kind::Phone, false, false, true, now - 30 * 10'000'000LL);
        dev(L"192.168.1.30", L"dc:a6:32:01:02:03", L"raspberrypi.local", L"Raspberry Pi", Lan::Kind::Server, false, false, false, now);
        dev(L"192.168.1.61", L"90:cd:b6:0a:0b:0c", L"", L"Hon Hai (Foxconn)", Lan::Kind::Unknown, false, false, false, now - 25 * MIN);
        dev(L"192.168.1.73", L"8a:0d:0e:0f:10:32", L"", L"", Lan::Kind::Phone, false, false, true, now - 3 * MIN);
        l.hotspot = { true, false, L"DESKTOP-PC", 8, {}, L"" };
        Lan::CLanDevices::Instance().SetForTest(l);
    }

    // A fake per-app tracker for the render test (DetailFly::SetAppUsageSource): which state it reports
    enum class AppsFixture { Data, NotElevated, Collecting, Disabled, NotElevatedWithData };
    AppsFixture g_apps_fixture{ AppsFixture::Data };

    DetailFly::AppUsageSnapshot FakeAppUsageSource(CNetAppTracker::Period period, size_t n)
    {
        using App = CNetAppTracker::AppUsage;
        using Kind = CNetAppTracker::Kind;
        DetailFly::AppUsageSnapshot s;
        s.status = (g_apps_fixture == AppsFixture::NotElevated || g_apps_fixture == AppsFixture::NotElevatedWithData) ? CNetAppTracker::Status::NotElevated
            : (g_apps_fixture == AppsFixture::Disabled ? CNetAppTracker::Status::Disabled : CNetAppTracker::Status::Running);
        //Tracking began three days ago: the month (and the week) show "since <date>"
        const UsageDate today = CUsageHistory::Today();
        s.since = CUsageHistory::FromDayNumber(CUsageHistory::DayNumber(today) - 3);
        s.period_start = period == CNetAppTracker::Period::ThisMonth ? UsageDate{ today.year, today.month, 1 }
            : (period == CNetAppTracker::Period::ThisWeek ? CUsageHistory::FromDayNumber(CUsageHistory::DayNumber(today) - 5) : today);
        if (period == CNetAppTracker::Period::Today)
            s.since = today;
        if (g_apps_fixture == AppsFixture::NotElevated || g_apps_fixture == AppsFixture::Collecting || g_apps_fixture == AppsFixture::Disabled)
        {
            s.since = UsageDate{};
            return s;
        }
        wchar_t discord[MAX_PATH]{};
        ::ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Discord\\app-1.0.9270\\Discord.exe", discord, MAX_PATH);
        const unsigned long long MB = 1024ULL * 1024ULL;
        //(down, up) in MB for today; the week and the month scale it and reorder a little
        struct Def { const wchar_t* name; const wchar_t* path; Kind kind; unsigned long long down, up; };
        const Def today_apps[]{
            { L"qBittorrent", L"C:\\Program Files\\qBittorrent\\qbittorrent.exe", Kind::App, 6420, 1185 },
            { L"Google Chrome", L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe", Kind::App, 1830, 124 },
            { L"Steam", L"C:\\Program Files (x86)\\Steam\\steam.exe", Kind::App, 1104, 16 },
            { L"", L"", Kind::System, 655, 31 },      //Windows Update and the kernel
            { L"Discord", discord, Kind::App, 212, 96 },
            { L"", L"", Kind::Other, 140, 38 },
        };
        const double scale = period == CNetAppTracker::Period::Today ? 1.0 : (period == CNetAppTracker::Period::ThisWeek ? 3.4 : 3.9);
        std::vector<App> apps;
        for (size_t i = 0; i < _countof(today_apps); i++)
        {
            const Def& d = today_apps[i];
            //Over a longer period Steam's downloads (a game update) and Windows Update grow more
            const double boost = (period != CNetAppTracker::Period::Today && (d.kind == Kind::System || i == 2)) ? 2.6 : 1.0;
            App app;
            app.display_name = d.name;
            app.exe_path = d.path;
            app.kind = d.kind;
            app.down = static_cast<unsigned long long>(static_cast<double>(d.down * MB) * scale * boost);
            app.up = static_cast<unsigned long long>(static_cast<double>(d.up * MB) * scale);
            app.total = app.up + app.down;
            s.total.up += app.up;
            s.total.down += app.down;
            apps.push_back(app);
        }
        s.total.total = s.total.up + s.total.down;
        std::sort(apps.begin(), apps.end(), [](const App& a, const App& b) { return a.total > b.total; });
        if (apps.size() > n)
            apps.resize(n);
        s.top = std::move(apps);
        return s;
    }

    void ApplyFlyoutDataset(FlyData id, std::vector<float>& board_history)
    {
        const bool admin = (id != FlyData::Missing);
        const bool long_names = (id == FlyData::Long);
        const bool many = (id == FlyData::Many);
        const Readings r = TypicalReadings();
        ApplyReadings(r);

        CpuDetail cpu;
        const wchar_t* cpu_name = long_names ? L"AMD Ryzen Threadripper PRO 7995WX 96-Cores" : (many ? L"AMD Ryzen 9 9950X3D" : L"AMD Ryzen 5 9600X");
        cpu.name.Set(cpu_name);
        cpu.full_name.Set(std::wstring(cpu_name) + L" Processor");
        const int threads = long_names ? 192 : (many ? 32 : 12);
        cpu.cores.Set(threads / 2);
        cpu.threads.Set(threads);
        cpu.usage.Set(static_cast<float>(r.cpu));
        cpu.clock_ghz.Set(r.freq);
        if (admin)
        {
            cpu.temperature.Set(r.cpu_t);
            cpu.package_power.Set(45.3f);
            cpu.peak_temperature = Peak(71.f);
        }
        for (int i = 0; i < threads; i++)
            cpu.thread_loads.push_back(static_cast<float>((std::min)(100.0, 40.0 * Wobble(i, threads + 1, 3) * (i % 5 == 0 ? 1.6 : 0.25))));
        cpu.top_processes = WithIconPaths({ Process(long_names ? L"Microsoft Edge WebView2 Runtime Helper Process (Renderer)" : L"Google Chrome", L"chrome.exe", 4.2f, 1350 * MB),
            Process(L"Visual Studio Code", L"Code.exe", 2.1f, 820 * MB), Process(L"Desktop Window Manager", L"dwm.exe", 0.8f, 160 * MB) });
        cpu.usage_history = History(r.cpu, 1, 100.0);
        cpu.peak_usage = Peak(63.f);

        GpuDetail gpu;
        gpu.name.Set(long_names ? L"NVIDIA GeForce RTX 5090 Laptop GPU with Max-Q Design and Dynamic Boost" : L"NVIDIA GeForce RTX 5060 Ti");
        gpu.vram_total.Set(16 * GB);
        gpu.usage.Set(static_cast<float>(r.gpu));
        gpu.temperature.Set(r.gpu_t);
        gpu.hot_spot.Set(51.2f);
        gpu.power.Set(18.4f);
        gpu.vram_used.Set(2150 * MB);
        gpu.vram_used_percent.Set(static_cast<float>(2150.0 / (16.0 * 1024.0) * 100.0));
        gpu.core_clock_mhz.Set(247.f);
        gpu.memory_clock_mhz.Set(405.f);
        gpu.fan_rpm.Set(0.f);
        gpu.usage_history = History(r.gpu + 2, 2, 100.0);
        gpu.peak_usage = Peak(97.f);
        gpu.peak_temperature = Peak(68.f);

        RamDetail ram;
        const int modules = many ? 4 : 2;
        ram.description.Set(long_names ? L"Corsair Vengeance RGB DDR5-6000 CL30 Dual-Channel Kit · 2 × 16 GB" : (many ? L"T-FORCE DDR5-6000 · 4 × 16 GB" : L"T-FORCE DDR5-6000 · 2 × 16 GB"));
        ram.brand.Set(L"T-FORCE");
        ram.memory_type.Set(L"DDR5");
        ram.configured_speed_mts.Set(6000);
        ram.module_count.Set(modules);
        ram.module_size.Set(16 * GB);
        for (int i = 0; i < modules; i++)
        {
            DetailMemoryModule module;
            module.locator = L"DIMM" + std::to_wstring(i + 1);
            module.manufacturer = L"Team Group";
            module.part_number = L"UD5-6000";
            module.capacity = 16 * GB;
            module.speed_mts = module.configured_speed_mts = 6000;
            module.smbios_type = 34;
            ram.modules.push_back(module);
        }
        const unsigned long long total = static_cast<unsigned long long>(TOTAL_MEMORY_KB) * KB * static_cast<unsigned long long>(modules) / 2ULL;
        ram.total.Set(total);
        ram.used.Set(total * static_cast<unsigned long long>(r.ram) / 100ULL);
        ram.used_percent.Set(static_cast<float>(r.ram));
        ram.committed.Set(total * 62ULL / 100ULL);
        ram.commit_limit.Set(total * 2ULL);
        ram.cached.Set(total * 31ULL / 100ULL);
        if (admin)
        {
            for (int i = 0; i < modules; i++)
            {
                std::wstring name = L"DIMM #" + std::to_wstring(i + 1);
                if (long_names)
                    name += std::wstring(L" (Channel ") + static_cast<wchar_t>(L'A' + i % 2) + L", SPD5 Hub)";
                ram.dimm_temperatures.push_back(Sensor(name, 40.f + 1.5f * static_cast<float>(i)));
            }
            ram.peak_temperature = Peak(46.f);
        }
        ram.top_processes = { Process(L"Google Chrome", L"chrome.exe", 4.2f, 1350 * MB), Process(L"Visual Studio Code", L"Code.exe", 2.1f, 820 * MB),
            Process(long_names ? L"Microsoft Defender Antivirus Service (MsMpEng)" : L"Antimalware Service Executable", L"MsMpEng.exe", 0.4f, 410 * MB) };
        ram.usage_history = History(r.ram, 3, 100.0);
        ram.peak_usage = Peak(71.f);

        BoardDetail board;
        board.name.Set(long_names ? L"MSI MAG B850M GAMING PLUS WIFI (MS-7E56) Rev 1.0" : L"MSI MAG B850M GAMING PLUS WIFI (MS-7E56)");
        board_history.clear();
        if (admin)
        {
            board.chip.Set(long_names ? L"Nuvoton NCT6687D-R Super I/O Controller (Rev B)" : L"Nuvoton NCT6687D");
            board.temperature.Set(r.mb_t);
            board.temperatures = { Sensor(L"System", 44.f), Sensor(L"CPU", 52.f), Sensor(long_names ? L"VRM MOS (Thermistor, Rear I/O Shroud)" : L"VRM MOS", 48.f),
                Sensor(L"PCH", 50.f) };
            if (many)
            {
                board.temperatures.push_back(Sensor(L"CPU Socket", 46.f));
                board.temperatures.push_back(Sensor(L"M.2 #1", 41.f));
                board.temperatures.push_back(Sensor(L"M.2 #2", 39.f));
                board.temperatures.push_back(Sensor(L"T_Sensor", 33.f));
                const wchar_t* names[8]{ L"CPU Fan", L"Pump Fan", L"System Fan #1", L"System Fan #2", L"System Fan #3", L"System Fan #4", L"System Fan #5", L"System Fan #6" };
                const float rpms[8]{ 1040.f, 2150.f, 820.f, 790.f, 0.f, 1105.f, 640.f, 0.f };
                for (int i = 0; i < 8; i++)
                    board.fans.push_back(Sensor(names[i], rpms[i]));
            }
            else
            {
                board.fans = { Sensor(long_names ? L"CPU Fan (AIO Pump Header, Daisy-Chained)" : L"CPU Fan", 1040.f),
                    Sensor(long_names ? L"System Fan #1 (Front Intake)" : L"System Fan #1", 820.f) };
            }
            board.voltages = { Sensor(L"CPU core", 1.236f), Sensor(L"CPU SoC", 1.204f), Sensor(L"DRAM", 1.35f), Sensor(L"+12V", 12.192f), Sensor(L"+5V", 5.04f), Sensor(L"+3.3V", 3.344f) };
            board.peak_temperature = Peak(49.f);
            board_history = History(r.mb_t, 4).values;
            // Drives with their sensors (hover card: temperature, read / write speed, free space)
            auto drive = [](const wchar_t* model, float temp, float read, float write, unsigned long long size, unsigned long long free_bytes) {
                DetailDrive d;
                d.model = model;
                d.size = size;
                if (temp > 0.f)
                    d.temperature.Set(temp);
                d.read_rate.Set(read);
                d.write_rate.Set(write);
                DetailVolume v;
                v.root = L"C:";
                v.total = size;
                v.free = free_bytes;
                d.volumes.push_back(v);
                return d;
            };
            constexpr unsigned long long GB = 1000ull * 1000ull * 1000ull;
            board.drives = { drive(L"WD_BLACK SN770 500GB", 41.f, 12.4f * 1024.f * 1024.f, 860.f * 1024.f, 500 * GB, 236 * GB),
                drive(L"Samsung SSD 870 EVO 250GB", 33.f, 0.f, 64.f * 1024.f, 250 * GB, 69 * GB),
                drive(L"ST2000DM006-2DM164", 36.f, 1.8f * 1024.f * 1024.f, 0.f, 2000 * GB, 496 * GB),
                drive(L"WDC WD10EZEX-00MFCA0", 0.f, 0.f, 0.f, 1000 * GB, 613 * GB) };
        }
        else
        {
            board_history.assign(60, DetailHistory::GAP);       //the window records a gap per tick without a reading
        }

        NetDetail net;
        net.up_speed.Set(r.up);
        net.down_speed.Set(r.down);
        net.today_up.Set(r.today_up);
        net.today_down.Set(r.today_down);
        net.up_history = History(static_cast<double>(r.up), 5);
        net.down_history = History(static_cast<double>(r.down), 6);
        net.peak_up = Peak(static_cast<float>(11.8 * MB));
        net.peak_down = Peak(static_cast<float>(112.4 * MB));
        if (long_names)
            net.adapter.Set(Adapter(L"vEthernet (Default Switch) - Hyper-V Virtual Ethernet Adapter",
                L"Intel(R) Ethernet Controller I226-V #2 - Virtual Switch Extension Filter", DetailAdapterKind::Ethernet, L"192.168.100.105", 2500000000ULL));
        else
            net.adapter.Set(Adapter(L"Ethernet", L"Realtek PCIe 5GbE Family Controller", DetailAdapterKind::Ethernet, L"192.168.1.20", 1000000000ULL));
        net.other_adapters = { Adapter(long_names ? L"Wi-Fi 2 (MediaTek Wi-Fi 7 MT7925 Wireless LAN Card)" : L"Wi-Fi", L"MediaTek Wi-Fi 7 MT7925", DetailAdapterKind::WiFi, L"192.168.1.21", 0),
            Adapter(L"Tailscale", L"Tailscale Tunnel", DetailAdapterKind::Virtual, L"100.101.102.103", 0) };
        if (many)
        {
            const wchar_t* extra[7]{ L"vEthernet (WSL (Hyper-V firewall))", L"vEthernet (Default Switch)", L"VirtualBox Host-Only Network", L"Bluetooth Network Connection",
                L"ZeroTier One [8056c2e21c000001]", L"OpenVPN Data Channel Offload", L"Ethernet 2" };
            for (int i = 0; i < 7; i++)
                net.other_adapters.push_back(Adapter(extra[i], L"", i == 3 ? DetailAdapterKind::Other : DetailAdapterKind::Virtual, i % 3 == 2 ? nullptr : L"172.27.48.1", 0));
        }

        if (admin)
            ApplyExtendedFields(cpu, gpu, ram, board, net, long_names, many);
        CUsageHistory::Instance().SetSource(FakeUsageSource);
        CUsageHistory::Instance().Invalidate();
        //Per-app usage: elevated datasets have it; the not-elevated one shows why there is none
        DetailFly::SetAppUsageSource(FakeAppUsageSource);
        SetWirelessFixtures();
        g_apps_fixture = admin ? AppsFixture::Data : AppsFixture::NotElevated;

        DetailSensorState state = DetailSensorState::Ready;
        if (!LHM_BUILD)
        {
            ResetExtendedLhmFields(cpu, gpu, board);
            //Lite: no LibreHardwareMonitor fields at all
            state = DetailSensorState::NotInBuild;
            cpu.temperature.Reset();
            cpu.package_power.Reset();
            cpu.peak_temperature = DetailPeak{};
            gpu.temperature.Reset();
            gpu.hot_spot.Reset();
            gpu.power.Reset();
            gpu.vram_used.Reset();
            gpu.vram_used_percent.Reset();
            gpu.core_clock_mhz.Reset();
            gpu.memory_clock_mhz.Reset();
            gpu.fan_rpm.Reset();
            gpu.peak_temperature = DetailPeak{};
            ram.dimm_temperatures.clear();
            ram.peak_temperature = DetailPeak{};
            board.chip.Reset();
            board.temperature.Reset();
            board.temperatures.clear();
            board.fans.clear();
            board.voltages.clear();
            board.peak_temperature = DetailPeak{};
            board_history.assign(60, DetailHistory::GAP);
        }
        //Not elevated: the PawnIO driver is installed but cannot be opened
        const DetailDriverState driver = !LHM_BUILD ? DetailDriverState::Unknown : (admin ? DetailDriverState::Available : DetailDriverState::NotAccessible);
        CDetailData::Instance().SetTestData(cpu, gpu, ram, board, net, state, driver);
    }

    /////////////////////////////////////////////////////////////////////////
    // Cases

    struct StyleDef
    {
        int style;
        const wchar_t* name;
    };
    const StyleDef STYLES[]{ { TASKBAR_STYLE_RINGS, L"rings" }, { TASKBAR_STYLE_TILES, L"tiles" }, { TASKBAR_STYLE_CAPSULE, L"capsule" }, { TASKBAR_STYLE_CLASSIC, L"classic" },
        { TASKBAR_STYLE_BARS, L"bars" }, { TASKBAR_STYLE_SPARKLINE, L"sparkline" }, { TASKBAR_STYLE_MINIMAL, L"minimal" }, { TASKBAR_STYLE_GAUGE, L"gauge" },
        { TASKBAR_STYLE_METER, L"meter" }, { TASKBAR_STYLE_COLUMNS, L"columns" } };
    const UINT TASKBAR_DPIS[]{ 96, 120, 144, 192 };
    const UINT FLYOUT_DPIS[]{ 96, 144 };

    // room > 0: the room beside the taskbar buttons in DIP (taskbar-room<room>_<style>_...png)
    void RenderTaskbarCase(CRenderTestTaskbar& wnd, const std::wstring& section, const StyleDef& style, const wchar_t* theme_name, Backdrop backdrop,
        UINT dpi, const wchar_t* dataset, int room = -1)
    {
        Entry entry;
        entry.section = section;
        const std::wstring prefix = room > 0 ? L"taskbar-room" + std::to_wstring(room) + L"_" : std::wstring(L"taskbar_");
        entry.file = prefix + style.name + L"_" + theme_name + L"_" + std::to_wstring(dpi) + L"_" + dataset + L".png";
        entry.label = std::wstring(style.name) + L" · " + theme_name + L" · " + std::to_wstring(dpi) + L" dpi · " + dataset
            + (room > 0 ? L" · " + std::to_wstring(room) + L" DIP of room" : L"");
        if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
            return;
        wnd.m_test_available = room > 0 ? MulDiv(room, static_cast<int>(dpi), 96) : -1;
        theApp.m_taskbar_data.taskbar_style = style.style;
        std::wstring note, error;
        Image window;
        if (!wnd.Layout(dpi, note))
        {
            Fail(entry, L"empty layout");
        }
        else
        {
            wnd.FillSparkline(30);
            FillStyleHistory();
            if (!wnd.Render(window, error))
                Fail(entry, error);
            else
            {
                const Image strip = ComposeStrip(window, backdrop, dpi);
                entry.width = strip.width;
                entry.height = strip.height;
                entry.ok = SaveImage(g_out_dir + entry.file, strip);
                entry.note = L"window " + std::to_wstring(window.width) + L"×" + std::to_wstring(window.height) + (note.empty() ? L"" : L" · " + note);
                if (!entry.ok)
                    Fail(entry, L"PNG not written");
                if (room > 0 && window.width > wnd.m_test_available)
                    Fail(entry, L"wider than the room beside the taskbar buttons");
            }
        }
        wnd.m_test_available = -1;
        g_entries.push_back(entry);
    }

    // One flyout image: flyout_<device>[_<tab>]_<theme>_<dpi>_<dataset>[_<state>].png
    // The work area is a 2560 x 1440 display with a 48 px taskbar unless the options say otherwise; the flyout keeps
    // to 70 % of it and scrolls the rest, so the note says when (and how much) the body scrolls.
    void RenderFlyoutCase(const std::wstring& section, DetailDevice device, const wchar_t* device_name, const std::wstring& tab, int group, bool light,
        UINT dpi, const wchar_t* dataset, const std::vector<float>& board_history, FlyoutTestOptions options = {}, const std::wstring& state = L"")
    {
        Entry entry;
        entry.section = section;
        const wchar_t* theme = light ? L"light" : L"dark";
        entry.file = std::wstring(L"flyout_") + device_name + (tab.empty() ? L"" : L"_" + tab) + L"_" + theme + L"_" + std::to_wstring(dpi) + L"_" + dataset
            + (state.empty() ? L"" : L"_" + state) + L".png";
        entry.label = std::wstring(device_name) + (tab.empty() ? L"" : L" · " + tab) + L" · " + theme + L" · " + std::to_wstring(dpi) + L" dpi · " + dataset
            + (state.empty() ? L"" : L" · " + state);
        if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
            return;
        CWindowsSettingHelper::SetLightThemeForTest(light);
        ComPtr<IWICBitmap> bitmap{};
        if (!CDetailFlyout::RenderForTest(device, group, dpi, light, board_history, &bitmap, &options))
        {
            Fail(entry, L"RenderForTest failed");
        }
        else
        {
            UINT width{}, height{};
            bitmap->GetSize(&width, &height);
            entry.width = static_cast<int>(width);
            entry.height = static_cast<int>(height);
            entry.ok = SaveSource(g_out_dir + entry.file, bitmap.Get());
            if (!entry.ok)
                Fail(entry, L"PNG not written");
            if (options.content_height > options.view_height + 0.5f)
                entry.note = L"body scrolls: " + std::to_wstring(std::lround(options.view_height)) + L" of " + std::to_wstring(std::lround(options.content_height))
                    + L" DIP visible";
            //The window never exceeds the work area it was given
            const LONG work = static_cast<LONG>(options.work_height) - static_cast<LONG>(std::lround(16.f * static_cast<float>(dpi) / 96.f));
            if (static_cast<LONG>(height) > work)
            {
                entry.note = L"TALLER THAN THE WORK AREA (" + std::to_wstring(work) + L" px)";
                Fail(entry, entry.note);
            }
        }
        g_entries.push_back(entry);
    }

    // Context menus (CheckitMenu.h): the root popup, optionally with one submenu open beside its row
    void RenderMenuCase(const std::wstring& section, CMenu* popup, const wchar_t* menu_name, int theme, UINT dpi, CheckitMenuTestOptions options,
        const std::wstring& state)
    {
        Entry entry;
        entry.section = section;
        const wchar_t* theme_name = theme == 0 ? L"dark" : (theme == 1 ? L"light" : L"hc");
        entry.file = std::wstring(L"menu_") + menu_name + L"_" + theme_name + L"_" + std::to_wstring(dpi) + (state.empty() ? L"" : L"_" + state) + L".png";
        entry.label = std::wstring(menu_name) + L" · " + theme_name + L" · " + std::to_wstring(dpi) + L" dpi" + (state.empty() ? L"" : L" · " + state);
        if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
            return;
        ComPtr<IWICBitmap> bitmap{};
        if (!CCheckitMenu::RenderForTest(popup, dpi, theme, &bitmap, &options))
        {
            Fail(entry, L"RenderForTest failed");
        }
        else
        {
            entry.width = options.width;
            entry.height = options.height;
            entry.ok = SaveSource(g_out_dir + entry.file, bitmap.Get());
            if (!entry.ok)
                Fail(entry, L"PNG not written");
        }
        g_entries.push_back(entry);
    }

    void RenderGlyphSheet(bool light, UINT dpi)
    {
        Entry entry;
        entry.section = L"Menus · glyphs";
        entry.file = std::wstring(L"menu_glyphs_") + (light ? L"light_" : L"dark_") + std::to_wstring(dpi) + L".png";
        entry.label = entry.file;
        if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
            return;
        ComPtr<IWICBitmap> bitmap{};
        if (!CCheckitMenu::RenderGlyphSheetForTest(dpi, light, &bitmap))
        {
            Fail(entry, L"RenderGlyphSheetForTest failed");
        }
        else
        {
            UINT width{}, height{};
            bitmap->GetSize(&width, &height);
            entry.width = static_cast<int>(width);
            entry.height = static_cast<int>(height);
            entry.ok = SaveSource(g_out_dir + entry.file, bitmap.Get());
            if (!entry.ok)
                Fail(entry, L"PNG not written");
        }
        g_entries.push_back(entry);
    }

    // Fluent message dialogs (FluentMessageBox.h): dialog_<case>_<theme>_<dpi>.png, the real texts of the call sites
    void RenderDialogs()
    {
        struct DialogCase
        {
            const wchar_t* name;
            CheckitDialogOptions options;
        };
        std::vector<DialogCase> cases;
        auto mb = [&](const wchar_t* name, const std::wstring& title, const std::wstring& text, UINT type, const std::wstring& details = L"") {
            cases.push_back({ name, CheckitMessageBoxOptions(nullptr, title, text, type, details) });
            return &cases.back().options;
        };
        mb(L"info", APP_NAME, CCommon::LoadText(IDS_FORK_UPDATE_DISABLED).GetString(), MB_OK | MB_ICONINFORMATION);
        mb(L"info-restart", APP_NAME, CCommon::LoadText(IDS_RINGS_IMPORT_DONE).GetString(), MB_OK | MB_ICONINFORMATION);
        mb(L"warning-okcancel", APP_NAME, CCommon::LoadText(IDS_DOTNET_NOT_INSTALLED_TIP).GetString(), MB_OKCANCEL | MB_ICONWARNING);
        mb(L"warning-short", APP_NAME, CCommon::LoadText(IDS_SAME_TEXT_BACK_COLOR_WARNING).GetString(), MB_OK | MB_ICONWARNING);
        mb(L"warning-long", APP_NAME, CCommon::LoadText(IDS_CONNOT_INSERT_TO_TASKBAR, L" 5").GetString(), MB_OK | MB_ICONWARNING);
        mb(L"error", APP_NAME, CCommon::LoadText(IDS_HARDWARE_INFO_ACQUIRE_FAILED_ERROR).GetString(), MB_OK | MB_ICONERROR);
        mb(L"question-yesno", APP_NAME, CCommon::LoadText(IDS_RINGS_IMPORT_CONFIRM).GetString(), MB_YESNO | MB_ICONQUESTION);
        mb(L"question-3buttons", CCommon::LoadText(IDS_USAGE_IMPORT_TITLE).GetString(),
            CCommon::LoadTextFormat(L"TXT_USAGE_IMPORT_OFFER", { L"C:\\Users\\Public\\TrafficMonitor\\history_traffic.dat" }).GetString(), MB_YESNOCANCEL | MB_ICONQUESTION);
        mb(L"plain", APP_NAME, CCommon::LoadText(IDS_LANGUAGE_CHANGE_INFO).GetString(), MB_OK);
        CheckitDialogOptions* check = mb(L"check-long", APP_NAME, CCommon::LoadText(IDS_HARDWARE_MONITOR_WARNING).GetString(), MB_OKCANCEL | MB_ICONWARNING);
        check->show_dont_show_again = true;
        check = mb(L"check-pawnio", APP_NAME, CCommon::LoadText(IDS_PAWNIO_NOT_INSTALLED).GetString(), MB_OK | MB_ICONWARNING);
        check->show_dont_show_again = true;
        const std::wstring crash_details = L"Stack trace:\r\n0x00007FF6A1B2C3D4 CheckIT.exe CTaskBarDlg::OnTimer + 0x2c4\r\n0x00007FF6A1B0F00D CheckIT.exe CWnd::OnWndMsg + 0x88\r\n"
            L"0x00007FFB12345678 USER32.dll DispatchMessageW + 0x1d1\r\n\r\nWindows version: 10.0.26300\r\nCheckIT 1.0.0 (x64)\r\nDPI: 144\r\nHardware monitor: on (PawnIO OK)";
        CheckitDialogOptions* crash = mb(L"crash", APP_NAME,
            CCommon::LoadTextFormat(IDS_CRASH_INFO, { L"C:\\Users\\Public\\CheckIT\\CheckIT_1.0.0.dmp" }).GetString(), MB_OK | MB_ICONERROR, crash_details);
        crash->details_expanded = true;
        crash->buttons.front().label = CCommon::LoadText(L"TXT_CLOSE").GetString();
        mb(L"details-collapsed", APP_NAME, CCommon::LoadText(IDS_HARDWARE_INFO_ACQUIRE_FAILED_ERROR).GetString(), MB_OK | MB_ICONERROR, crash_details);
        cases.push_back({ L"running", CAppAlreadyRuningDlg::BuildOptions(nullptr) });
        {
            CheckitDialogOptions license;
            license.window_title = CCommon::LoadText(IDS_LICENSE).GetString();
            license.title = license.window_title;
            license.body = CCommon::LoadText(IDS_LICENSE_EXPLAIN).GetString();
            license.details = CCommon::GetTextResource(IDR_LICENSE, 1).GetString();
            license.details_expanded = true;
            license.buttons.push_back({ IDOK, CCommon::LoadText(L"TXT_CLOSE").GetString(), true, true });
            cases.push_back({ L"messagedlg-license", license });
        }

        for (const DialogCase& c : cases)
        {
            for (bool light : { false, true })
            {
                for (int dpi : { 96, 144 })
                {
                    Entry entry;
                    entry.section = L"Message dialogs";
                    entry.file = std::wstring(L"dialog_") + c.name + (light ? L"_light_" : L"_dark_") + std::to_wstring(dpi) + L".png";
                    entry.label = std::wstring(c.name) + L" · " + (light ? L"light" : L"dark") + L" · " + std::to_wstring(dpi) + L" dpi";
                    if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
                        continue;
                    entry.ok = RenderFluentDialogToPng(c.options, !light, dpi, g_out_dir + entry.file, entry.width, entry.height);
                    if (!entry.ok)
                        Fail(entry, L"RenderFluentDialogToPng failed");
                    g_entries.push_back(entry);
                }
            }
        }
    }

    // Both context menus with fake connections and fixed readings, in every theme and DPI
    void RenderMenus()
    {
        CCheckitMenu::SetTestValues(true);
        struct MenuDef
        {
            CheckitMenuKind kind;
            const wchar_t* name;
        };
        for (const MenuDef& def : { MenuDef{ CheckitMenuKind::Taskbar, L"taskbar" }, MenuDef{ CheckitMenuKind::Main, L"floating" } })
        {
            CMenu menu;
            CCheckitMenu::Build(menu, def.kind);
            CMenu* popup = menu.GetSubMenu(0);
            CMenu* connections = CCheckitMenu::GetConnectionMenu(menu);
            if (popup == nullptr || connections == nullptr)
                continue;
            //What CTrafficMonitorDlg::IniConnectionMenu adds
            connections->AppendMenu(MF_STRING, ID_SELECT_ALL_CONNECTION + 1, _T("Realtek Gaming 5GbE Family Controller"));
            connections->AppendMenu(MF_STRING, ID_SELECT_ALL_CONNECTION + 2, _T("Intel(R) Wi-Fi 7 BE200 320MHz"));
            connections->AppendMenu(MF_STRING, ID_SELECT_ALL_CONNECTION + 3, _T("Hyper-V Virtual Ethernet Adapter #2 (vEthernet Default Switch)"));
            connections->AppendMenu(MF_SEPARATOR);
            connections->AppendMenu(MF_STRING, ID_REFRESH_CONNECTION_LIST, CCommon::LoadText(IDS_REFRESH_CONNECTION_LIST));
            CCheckitMenu::UpdateStates(popup);
            const int base = CCommon::GetMenuItemPosition(connections, ID_SELETE_CONNECTION);
            connections->CheckMenuRadioItem(base, base + 4, theApp.m_cfg_data.m_select_all ? base + 1 : (theApp.m_cfg_data.m_auto_select ? base : base + 2), MF_BYPOSITION);     //as the app would: Automatic, All or the Realtek adapter
            CCheckitMenu::Prepare(popup, def.kind, def.kind == CheckitMenuKind::Taskbar ? CheckitMenuSource::Taskbar : CheckitMenuSource::Main, CPoint());
            CCheckitMenu::UpdateStates(popup);
            if (def.kind == CheckitMenuKind::Taskbar)
                popup->SetDefaultItem(ID_TRAFFIC_HISTORY);

            //Positions in the root popup (CheckitMenu.h): 2 Details, 4 Copy, 6 Connection, 7 Taskbar style, 8 Floating window
            const std::wstring section = std::wstring(L"Menus · ") + def.name;
            for (int theme : { 0, 1, 2 })
            {
                for (UINT dpi : { 96u, 144u, 192u })
                {
                    CheckitMenuTestOptions details;
                    details.open_submenu = 2;
                    RenderMenuCase(section, popup, def.name, theme, dpi, details, L"details");
                }
            }
            for (int theme : { 0, 1 })
            {
                CheckitMenuTestOptions plain;
                plain.hover = 3;
                RenderMenuCase(section, popup, def.name, theme, 96, plain, L"hover");
                CheckitMenuTestOptions cues;
                cues.hover = 9;
                cues.keyboard_cues = true;
                RenderMenuCase(section, popup, def.name, theme, 120, cues, L"keyboard");
                const std::pair<int, const wchar_t*> subs[]{ { 4, L"copy" }, { 6, L"connection" }, { 7, L"style" }, { 8, L"mode" }, { 9, L"floating" },
                    { 12, L"logging" }, { 13, L"tools" }, { 16, L"help" } };
                for (const auto& sub : subs)
                {
                    CheckitMenuTestOptions open;
                    open.open_submenu = sub.first;
                    RenderMenuCase(section, popup, def.name, theme, 96, open, sub.second);
                }
            }
        }
        for (bool light : { false, true })
        {
            RenderGlyphSheet(light, 96);
            RenderGlyphSheet(light, 192);
        }
        CCheckitMenu::SetTestValues(false);
    }

    // --only <prefix>: render only the images whose file name starts with it ("flyout", "flyout_net", "taskbar")
    std::wstring OnlyFilter()
    {
        int argc = 0;
        LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
        std::wstring only;
        if (argv == nullptr)
            return only;
        for (int i = 1; i + 1 < argc; i++)
        {
            if (_wcsicmp(argv[i], L"--only") == 0)
                only = argv[i + 1];
        }
        ::LocalFree(argv);
        return only;
    }

    /////////////////////////////////////////////////////////////////////////
    // index.html and manifest.tsv

    std::string ToUtf8(const std::wstring& text)
    {
        if (text.empty())
            return {};
        const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &result[0], size, nullptr, nullptr);
        return result;
    }

    std::wstring Html(const std::wstring& text)
    {
        std::wstring result;
        for (wchar_t c : text)
        {
            switch (c)
            {
            case L'&': result += L"&amp;"; break;
            case L'<': result += L"&lt;"; break;
            case L'>': result += L"&gt;"; break;
            case L'"': result += L"&quot;"; break;
            default: result += c; break;
            }
        }
        return result;
    }

    bool WriteTextFile(const std::wstring& path, const std::wstring& text)
    {
        const std::string data = ToUtf8(text);
        HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        DWORD written{};
        const BOOL ok = ::WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
        ::CloseHandle(file);
        return ok && written == data.size();
    }

    void WriteIndex()
    {
        std::wstring html;
        html += L"<!doctype html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
        html += L"<title>CheckIT render test</title>\n<style>\n";
        html += L":root{color-scheme:dark;--bg:#141414;--panel:#1d1d1d;--text:#e8e8e8;--muted:#9a9a9a;--bad:#ff6b6b;--warn:#ffc04d}\n";
        html += L"body{margin:0;padding:16px;background:var(--bg);color:var(--text);font:13px/1.45 'Segoe UI Variable Text','Segoe UI',sans-serif}\n";
        html += L"h1{font-size:20px;margin:0 0 4px}h2{font-size:15px;margin:28px 0 8px;padding-top:8px;border-top:1px solid #2a2a2a}\n";
        html += L".meta{color:var(--muted)}nav{margin:12px 0;display:flex;flex-wrap:wrap;gap:6px}nav a{color:#8cc8ff;text-decoration:none;background:var(--panel);padding:2px 8px;border-radius:6px}\n";
        html += L"#filter{width:min(420px,100%);padding:6px 8px;background:var(--panel);color:var(--text);border:1px solid #333;border-radius:6px}\n";
        html += L".grid{display:flex;flex-wrap:wrap;gap:14px 18px;align-items:flex-start}\n";
        html += L"figure{margin:0;max-width:100%}figure img{display:block;max-width:100%;height:auto}\n";
        html += L".flyouts figure img{background:repeating-conic-gradient(#3a3a3a 0 25%,#2c2c2c 0 50%) 0 0/16px 16px;padding:10px;border-radius:4px}\n";
        html += L"figcaption{font:12px/1.4 Consolas,monospace;color:var(--muted);margin-top:3px;overflow-wrap:anywhere}figcaption b{color:var(--text);font-weight:600}\n";
        html += L".note{color:var(--warn)}.bad{color:var(--bad)}\n";
        html += L"</style></head><body>\n<h1>CheckIT render test</h1>\n";
        int ok = 0;
        for (const auto& entry : g_entries)
            ok += entry.ok ? 1 : 0;
        html += L"<div class=\"meta\">" + std::to_wstring(ok) + L" of " + std::to_wstring(g_entries.size()) + L" images rendered"
            + (LHM_BUILD ? L" · full build" : L" · lite build (no LibreHardwareMonitor cases)")
            + L" · taskbar strips: the window at its real pixel size, composited over the taskbar colour (dark #1C1C1C, light #F3F3F3) or a wallpaper gradient"
            + L" · flyouts: the solid fallback colour instead of the acrylic, DWM corners and border drawn</div>\n";
        html += L"<p><input id=\"filter\" type=\"search\" placeholder=\"Filter by file name, e.g. rings_dark_96 or flyout_fan\" aria-label=\"Filter images\"></p>\n<nav>";
        std::vector<std::wstring> sections;
        for (const auto& entry : g_entries)
        {
            if (std::find(sections.begin(), sections.end(), entry.section) == sections.end())
                sections.push_back(entry.section);
        }
        for (size_t i = 0; i < sections.size(); i++)
            html += L"<a href=\"#s" + std::to_wstring(i) + L"\">" + Html(sections[i]) + L"</a>";
        html += L"</nav>\n";
        for (size_t i = 0; i < sections.size(); i++)
        {
            const bool flyouts = sections[i].rfind(L"Flyouts", 0) == 0 || sections[i].rfind(L"Menus", 0) == 0;
            html += L"<h2 id=\"s" + std::to_wstring(i) + L"\">" + Html(sections[i]) + L"</h2>\n<div class=\"grid" + (flyouts ? L" flyouts" : L"") + L"\">\n";
            for (const auto& entry : g_entries)
            {
                if (entry.section != sections[i])
                    continue;
                html += L"<figure data-file=\"" + Html(entry.file) + L"\">";
                if (entry.ok)
                    html += L"<img loading=\"lazy\" src=\"" + Html(entry.file) + L"\" width=\"" + std::to_wstring(entry.width) + L"\" height=\"" + std::to_wstring(entry.height)
                        + L"\" alt=\"" + Html(entry.label) + L"\">";
                html += L"<figcaption><b>" + Html(entry.file) + L"</b> " + std::to_wstring(entry.width) + L"×" + std::to_wstring(entry.height);
                if (!entry.note.empty())
                    html += std::wstring(L"<br><span class=\"") + (entry.ok ? L"note" : L"bad") + L"\">" + Html(entry.note) + L"</span>";
                html += L"</figcaption></figure>\n";
            }
            html += L"</div>\n";
        }
        html += L"<script>\ndocument.getElementById('filter').addEventListener('input',function(e){var q=e.target.value.trim().toLowerCase();"
            L"document.querySelectorAll('figure').forEach(function(f){f.style.display=(!q||f.dataset.file.toLowerCase().indexOf(q)>=0)?'':'none';});});\n</script>\n";
        html += L"</body></html>\n";
        WriteTextFile(g_out_dir + L"index.html", html);

        std::wstring tsv = L"file\tsection\twidth\theight\tok\tnote\n";
        for (const auto& entry : g_entries)
            tsv += entry.file + L"\t" + entry.section + L"\t" + std::to_wstring(entry.width) + L"\t" + std::to_wstring(entry.height) + L"\t"
                + (entry.ok ? L"1" : L"0") + L"\t" + entry.note + L"\n";
        WriteTextFile(g_out_dir + L"manifest.tsv", tsv);
    }
}

/////////////////////////////////////////////////////////////////////////////
// CRenderTest

/////////////////////////////////////////////////////////////////////////////
// Style previews (settings app)

namespace
{
    bool g_style_previews_requested{};
    int g_style_previews_theme{ -1 };       // --light 1 / --dark 0; -1: the Windows theme
}

bool RenderStylePreviews(const std::wstring& dir)
{
    constexpr UINT PREVIEW_DPI = 192;
    wchar_t full[MAX_PATH]{};
    if (dir.empty() || ::GetFullPathNameW(dir.c_str(), MAX_PATH, full, nullptr) == 0)
        return false;
    std::wstring out{ full };
    if (!out.empty() && out.back() != L'\\')
        out += L'\\';
    const int created = ::SHCreateDirectoryExW(nullptr, out.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
        return false;
    if (CWICFactory::GetWIC() == nullptr || !CD2D1Support::CheckSupport() || !CDWriteSupport::CheckSupport())
        return false;

    //The live taskbar window decides the theme, and its samples feed the Tiles network graph
    CTaskBarDlg* live = nullptr;
    if (auto* main_dlg = dynamic_cast<CTrafficMonitorDlg*>(theApp.m_pMainWnd))
        live = main_dlg->GetTaskbarWindow();
    bool light = (live != nullptr) ? live->IsTaskbarLight() : CWindowsSettingHelper::IsWindows10LightTheme();
    if (live == nullptr && g_style_previews_theme >= 0)
        light = (g_style_previews_theme != 0);

    //Everything the rendering changes is put back afterwards
    const TaskBarSettingData saved_settings = theApp.m_taskbar_data;
    const std::wstring saved_log_path = theApp.m_log_path;
    const bool saved_fallback = CRenderTestTaskbar::GetFallback();
    const COLORREF taskbar_color = saved_settings.IsTaskbarTransparent() ? (light ? RGB(0xF3, 0xF3, 0xF3) : RGB(0x1C, 0x1C, 0x1C)) : saved_settings.back_color;
    theApp.m_log_path = out + L"style-previews.log";
    ::DeleteFileW(theApp.m_log_path.c_str());
    //The transparent Direct2D window, as the render test draws it (the styles need it)
    auto& data = theApp.m_taskbar_data;
    if (theApp.IsWindows11Taskbar() && data.transparent_color == 0 && data.back_color == 0)
        data.transparent_color = data.back_color = 1;
    if (!data.IsTaskbarTransparent())
        data.SetTaskabrTransparent(true);
    data.disable_d2d = false;
    data.auto_set_background_color = false;
    data.update_layered_window_error_code = 0;

    bool ok = true;
    {
        CRenderTestTaskbar wnd;
        wnd.m_keep_globals = true;
        if (!wnd.Create(IDD_TASK_BAR_DIALOG, nullptr))
        {
            ok = false;
        }
        else
        {
            wnd.SetLightOverride(light);
            if (live != nullptr)
                wnd.CopySparklineSamples(*live);
            else
                wnd.FillSparkline(30);
            for (int style = TASKBAR_STYLE_CLASSIC; style < TASKBAR_STYLE_COUNT; style++)
            {
                data.taskbar_style = style;
                std::wstring note, error;
                Image window;
                const std::wstring file = L"style" + std::to_wstring(style) + L".png";
                if (!wnd.Layout(PREVIEW_DPI, note))
                    error = L"empty layout";
                else if (wnd.Render(window, error))
                {
                    if (!SaveImage(out + file, ComposePreview(window, taskbar_color, PREVIEW_DPI)))
                        error = L"PNG not written";
                }
                if (!error.empty())
                {
                    ok = false;
                    CCommon::WriteLog((L"Style preview " + file + L" failed: " + error).c_str(), theApp.m_log_path.c_str());
                }
                else if (!note.empty())
                {
                    CCommon::WriteLog((L"Style preview " + file + L": " + note).c_str(), theApp.m_log_path.c_str());
                }
            }
            wnd.ReleaseWindowDC();
            wnd.DestroyWindow();
        }
    }
    theApp.m_taskbar_data = saved_settings;
    theApp.m_log_path = saved_log_path;
    CRenderTestTaskbar::SetFallback(saved_fallback);
    return ok;
}

namespace
{
    // <dir> as a full path ending with '\', created; empty when it cannot be
    std::wstring PreparePreviewDir(const std::wstring& dir)
    {
        wchar_t full[MAX_PATH]{};
        if (dir.empty() || ::GetFullPathNameW(dir.c_str(), MAX_PATH, full, nullptr) == 0)
            return {};
        std::wstring out{ full };
        if (!out.empty() && out.back() != L'\\')
            out += L'\\';
        const int created = ::SHCreateDirectoryExW(nullptr, out.c_str(), nullptr);
        if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
            return {};
        return out;
    }

    // An ini value on one line
    std::wstring IniValue(std::wstring text)
    {
        for (auto& ch : text)
        {
            if (ch == L'\r' || ch == L'\n' || ch == L'\t')
                ch = L' ';
        }
        return text;
    }
}

bool RenderSkinPreviews(const std::wstring& dir)
{
    constexpr int PREVIEW_DPI = 192;
    const std::wstring out = PreparePreviewDir(dir);
    if (out.empty() || CWICFactory::GetWIC() == nullptr)
        return false;

    CSkinManager::Instance().Init();
    const std::vector<std::wstring> folders = CSkinManager::Instance().GetSkinNames();
    const bool live = !theApp.IsRenderTest() && theApp.m_pMainWnd != nullptr;

    struct SkinPreview
    {
        std::wstring folder, name, author;
        bool legacy{}, transparent{}, rendered{};
        int width{}, height{};
        std::vector<uint32_t> pixels;
    };
    std::vector<SkinPreview> skins;

    //Skins scale with the program's DPI: load and draw them at 192 DPI (2x), then put the DPI back. The floating window
    //draws its text with theApp.m_main_wnd_data (the skin in use's font, colours and labels): set it per skin, restore it.
    const int saved_dpi = theApp.GetDpi();
    const MainWndSettingData saved_main_wnd_data = theApp.m_main_wnd_data;
    theApp.SetDPI(PREVIEW_DPI);
    for (size_t i = 0; i < folders.size(); i++)
    {
        if (folders[i].empty())
            continue;
        SkinPreview preview;
        preview.folder = folders[i];
        preview.name = CSkinManager::SkinDisplayName(folders[i]);
        CSkinFile skin;
        skin.Load(folders[i]);
        //The user's font, colours and labels for this skin (else the skin's own, as CTrafficMonitorDlg::ApplySkin does);
        //the skin in use: what the floating window shows now
        SkinSettingData setting_data;
        if (live && folders[i] == theApp.m_cfg_data.m_skin_name)
        {
            setting_data = saved_main_wnd_data.ToSkinSettingData();
        }
        else
        {
            CSkinManager::SkinSettingDataFronSkin(setting_data, skin);
            CSkinManager::Instance().GetSkinSettingDataByIndex(static_cast<int>(i), setting_data);
        }
        skin.SetSettingData(setting_data);
        theApp.m_main_wnd_data = saved_main_wnd_data;
        theApp.m_main_wnd_data.FormSkinSettingData(setting_data);
        preview.author = skin.GetSkinInfo().skin_author;
        //The author of the skins CheckIT inherited is not shown (a skin a user adds from that set reads without a byline)
        if (_wcsicmp(preview.author.c_str(), L"zy") == 0 || _wcsicmp(preview.author.c_str(), L"zhongyang219") == 0)
            preview.author.clear();
        preview.legacy = !skin.IsProcedural();
        preview.transparent = skin.IsPNG();
        preview.rendered = skin.RenderWindowImage(theApp.m_cfg_data.m_show_more_info, preview.width, preview.height, preview.pixels);
        skins.push_back(std::move(preview));
    }
    theApp.SetDPI(saved_dpi);
    theApp.m_main_wnd_data = saved_main_wnd_data;

    //CheckIT's own skins first (Aurora, Daylight and any other procedural skin), bitmap skins a user added after, each in folder order
    std::stable_sort(skins.begin(), skins.end(), [](const SkinPreview& a, const SkinPreview& b) { return !a.legacy && b.legacy; });

    bool ok = true;
    std::wstring ini = L"\xFEFF[skins]\r\ncount=" + std::to_wstring(skins.size())
        + L"\r\ncurrent=" + IniValue(theApp.m_cfg_data.m_skin_name)
        + L"\r\nauto_adapt=" + (theApp.m_cfg_data.skin_auto_adapt ? L"1" : L"0")
        + L"\r\ndark=" + IniValue(theApp.m_cfg_data.skin_name_dark_mode)
        + L"\r\nlight=" + IniValue(theApp.m_cfg_data.skin_name_light_mode)
        + L"\r\nshow_more_info=" + (theApp.m_cfg_data.m_show_more_info ? L"1" : L"0")
        + L"\r\nscale=2\r\n\r\n";
    for (size_t i = 0; i < skins.size(); i++)
    {
        const SkinPreview& skin = skins[i];
        std::wstring file = L"skin" + std::to_wstring(i) + L".png";
        if (skin.rendered)
        {
            Image image;
            image.width = skin.width;
            image.height = skin.height;
            image.pixels = skin.pixels;
            if (!SaveImage(out + file, image))
                file.clear();
        }
        else
        {
            file.clear();
        }
        if (file.empty())
        {
            ok = false;
            ::DeleteFileW((out + L"skin" + std::to_wstring(i) + L".png").c_str());
        }
        ini += L"[skin" + std::to_wstring(i) + L"]\r\nfolder=" + IniValue(skin.folder)
            + L"\r\nname=" + IniValue(skin.name)
            + L"\r\nauthor=" + IniValue(skin.author)
            + L"\r\npreview=" + file
            + L"\r\nlegacy=" + (skin.legacy ? L"1" : L"0")
            + L"\r\ntransparent=" + (skin.transparent ? L"1" : L"0")
            + L"\r\nwidth=" + std::to_wstring(file.empty() ? 0 : skin.width)
            + L"\r\nheight=" + std::to_wstring(file.empty() ? 0 : skin.height) + L"\r\n\r\n";
    }
    if (!WriteTextFile(out + L"skins.ini", ini))
        ok = false;
    return ok;
}

bool RenderNotifyIconPreviews(const std::wstring& dir)
{
    constexpr int ICON_SIZE = 64;
    const std::wstring out = PreparePreviewDir(dir);
    if (out.empty() || CWICFactory::GetWIC() == nullptr)
        return false;

    //The icons offered (CTrafficMonitorApp::CheckitNotifyIcon): index = notify_icon_selected. With auto adapt, 0 and 4 swap
    //with the taskbar's colour mode (CTrafficMonitorApp::AutoSelectNotifyIcon): white on a dark taskbar, black on a light one.
    //dark / light are positions in this list.
    struct NotifyIcon { UINT id; const wchar_t* name; int index; int dark; int light; };
    static const NotifyIcon icons[]
    {
        { IDI_NOFITY_ICON, L"CheckIT (white)", 0, 0, 1 },
        { IDI_NOFITY_ICON4, L"CheckIT (black)", 4, 0, 1 },
        { IDR_MAINFRAME, L"CheckIT app icon", 3, 2, 2 },
    };
    constexpr int ICON_COUNT = static_cast<int>(std::size(icons));

    //Each icon at 64 x 64 px with its alpha channel (DrawIconEx blends into transparent black: premultiplied pixels)
    auto render_icon = [&](UINT id, const std::wstring& path) -> bool
    {
        HICON icon = static_cast<HICON>(::LoadImageW(AfxGetInstanceHandle(), MAKEINTRESOURCEW(id), IMAGE_ICON, ICON_SIZE, ICON_SIZE, LR_DEFAULTCOLOR));
        if (icon == NULL)
            return false;
        BITMAPINFO bitmap_info{};
        bitmap_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap_info.bmiHeader.biWidth = ICON_SIZE;
        bitmap_info.bmiHeader.biHeight = -ICON_SIZE;
        bitmap_info.bmiHeader.biPlanes = 1;
        bitmap_info.bmiHeader.biBitCount = 32;
        bitmap_info.bmiHeader.biCompression = BI_RGB;
        void* bits{};
        HBITMAP bitmap = ::CreateDIBSection(nullptr, &bitmap_info, DIB_RGB_COLORS, &bits, NULL, 0);
        bool ok = false;
        if (bitmap != NULL && bits != nullptr)
        {
            HDC dc = ::CreateCompatibleDC(nullptr);
            HGDIOBJ old = ::SelectObject(dc, bitmap);
            ::DrawIconEx(dc, 0, 0, icon, ICON_SIZE, ICON_SIZE, 0, NULL, DI_NORMAL);
            ::GdiFlush();
            Image image;
            image.width = image.height = ICON_SIZE;
            const uint32_t* pixels = static_cast<const uint32_t*>(bits);
            image.pixels.assign(pixels, pixels + ICON_SIZE * ICON_SIZE);
            ok = SaveImage(path, image);
            ::SelectObject(dc, old);
            ::DeleteDC(dc);
        }
        if (bitmap != NULL)
            ::DeleteObject(bitmap);
        ::DestroyIcon(icon);
        return ok;
    };

    bool ok = true;
    const int current = CTrafficMonitorApp::CheckitNotifyIcon(theApp.m_cfg_data.m_notify_icon_selected);
    std::wstring ini = L"\xFEFF[icons]\r\ncount=" + std::to_wstring(ICON_COUNT)
        + L"\r\ncurrent=" + std::to_wstring(current)
        + L"\r\nauto_adapt=" + (theApp.m_cfg_data.m_notify_icon_auto_adapt ? L"1" : L"0")
        + L"\r\nauto_adapt_available=" + (theApp.m_win_version.GetMajorVersion() >= 10 ? L"1" : L"0")
        + L"\r\nsize=" + std::to_wstring(ICON_SIZE) + L"\r\n\r\n";
    for (int i = 0; i < ICON_COUNT; i++)
    {
        const std::wstring index = std::to_wstring(i);
        const std::wstring image = L"notify" + index + L".png";
        const std::wstring light = L"notify" + index + L"_light.png";
        const std::wstring dark = L"notify" + index + L"_dark.png";
        ok = render_icon(icons[i].id, out + image) && ok;
        ok = render_icon(icons[icons[i].light].id, out + light) && ok;
        ok = render_icon(icons[icons[i].dark].id, out + dark) && ok;
        const int other = (icons[i].dark != icons[i].light) ? (icons[i].dark == i ? icons[i].light : icons[i].dark) : -1;
        const int pair = other >= 0 ? icons[other].index : -1;
        ini += L"[icon" + index + L"]\r\nname=" + icons[i].name
            + L"\r\nindex=" + std::to_wstring(icons[i].index)
            + L"\r\nimage=" + image
            + L"\r\nlight=" + light
            + L"\r\ndark=" + dark
            + L"\r\npair=" + std::to_wstring(pair) + L"\r\n\r\n";
    }
    if (!WriteTextFile(out + L"notifyicons.ini", ini))
        ok = false;
    return ok;
}

bool CRenderTest::ParseStylePreviewsCommandLine(std::wstring& out_dir, std::wstring& config_path)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        const std::wstring arg = argv[i];
        if (_wcsicmp(arg.c_str(), L"--style-previews") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                out_dir = argv[++i];
        }
        else if (_wcsicmp(arg.c_str(), L"--config") == 0 && i + 1 < argc)
        {
            config_path = argv[++i];
        }
        else if (_wcsicmp(arg.c_str(), L"--light") == 0)
        {
            g_style_previews_theme = 1;
        }
        else if (_wcsicmp(arg.c_str(), L"--dark") == 0)
        {
            g_style_previews_theme = 0;
        }
    }
    ::LocalFree(argv);
    if (found && out_dir.empty())
        out_dir = L"style-previews";
    g_style_previews_requested = found;
    return found;
}

bool CRenderTest::IsStylePreviewsRequested()
{
    return g_style_previews_requested;
}

int CRenderTest::RunStylePreviews(const std::wstring& out_dir)
{
    //No monitoring runs in this mode: the render test's typical readings and a minute of history, the user's settings
    if (g_style_previews_theme < 0)
    {
        CWindowsSettingHelper::CheckWindows10LightTheme();
    }
    else
    {
        //A forced theme: the colour preset the program switches to for it (auto-adapt), as the render test does
        const bool light = (g_style_previews_theme != 0);
        CWindowsSettingHelper::SetLightThemeForTest(light);
        auto& data = theApp.m_taskbar_data;
        if (light != theApp.m_last_light_mode && data.auto_adapt_light_theme)
            theApp.m_taskbar_default_style.ApplyDefaultStyle(light ? data.light_default_style : data.dark_default_style, data);
    }
    ApplyReadings(TypicalReadings());
    FillStyleHistory();
    //Everything OpenSettingsApp writes: the taskbar styles, the skin gallery and the notification area icons
    bool ok = RenderStylePreviews(out_dir);
    ok = RenderSkinPreviews(out_dir) && ok;
    ok = RenderNotifyIconPreviews(out_dir) && ok;
    return ok ? 0 : 1;
}

bool CRenderTest::ParseCommandLine(std::wstring& out_dir, std::wstring& config_path)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        const std::wstring arg = argv[i];
        if (_wcsicmp(arg.c_str(), L"--render-test") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                out_dir = argv[++i];
        }
        else if (_wcsicmp(arg.c_str(), L"--config") == 0 && i + 1 < argc)
        {
            config_path = argv[++i];
        }
    }
    ::LocalFree(argv);
    if (found && out_dir.empty())
        out_dir = L"render-test";
    return found;
}

bool CRenderTest::ParseHistoryCommandLine(std::wstring& out_dir, std::wstring& config_path)
{
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc; i++)
    {
        const std::wstring arg = argv[i];
        if (_wcsicmp(arg.c_str(), L"--render-history") == 0)
        {
            found = true;
            if (i + 1 < argc && argv[i + 1][0] != L'-')
                out_dir = argv[++i];
        }
        else if (_wcsicmp(arg.c_str(), L"--config") == 0 && i + 1 < argc)
        {
            config_path = argv[++i];
        }
    }
    ::LocalFree(argv);
    if (found && out_dir.empty())
        out_dir = L"render-history";
    return found;
}

std::wstring CRenderTest::LogPath(const std::wstring& out_dir)
{
    std::wstring dir = out_dir;
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
        dir += L'\\';
    return dir + L"render-test.log";
}

int CRenderTest::Run(const std::wstring& out_dir)
{
    //Absolute output folder, created if needed
    wchar_t full[MAX_PATH]{};
    if (::GetFullPathNameW(out_dir.c_str(), MAX_PATH, full, nullptr) == 0)
        return 2;
    g_out_dir = full;
    if (!g_out_dir.empty() && g_out_dir.back() != L'\\')
        g_out_dir += L'\\';
    const int created = ::SHCreateDirectoryExW(nullptr, g_out_dir.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS && created != ERROR_FILE_EXISTS)
        return 2;
    ::DeleteFileW(LogPath(g_out_dir).c_str());
    g_only = OnlyFilter();
    if (CWICFactory::GetWIC() == nullptr || !CD2D1Support::CheckSupport() || !CDWriteSupport::CheckSupport())
    {
        Log(L"Render test: Direct2D, DirectWrite or WIC is not available.");
        return 2;
    }

    g_base.taskbar = theApp.m_taskbar_data;
    g_base.fahrenheit = theApp.m_general_data.temperature_fahrenheit;
    g_base.last_light_mode = theApp.m_last_light_mode;

    CRenderTestTaskbar wnd;
    if (!wnd.Create(IDD_TASK_BAR_DIALOG, nullptr))
    {
        Log(L"Render test: the hidden taskbar window could not be created.");
        return 2;
    }

    //Taskbar: dataset x theme x style x DPI
    for (const TbDataset& dataset : TB_DATASETS)
    {
        if (dataset.lhm_only && !LHM_BUILD)
            continue;
        const std::wstring section = std::wstring(L"Taskbar · ") + dataset.title;
        ApplyTaskbarDataset(dataset.id);
        const TaskBarSettingData dataset_settings = theApp.m_taskbar_data;
        for (bool light : { false, true })
        {
            for (const StyleDef& style : STYLES)
            {
                for (UINT dpi : TASKBAR_DPIS)
                {
                    theApp.m_taskbar_data = dataset_settings;
                    ApplyTheme(light);
                    RenderTaskbarCase(wnd, section, style, light ? L"light" : L"dark", light ? Backdrop::Light : Backdrop::Dark, dpi, dataset.name);
                }
            }
        }
    }

    //The room beside centred taskbar buttons on laptops (measured in the Figma showcase): 1280 DIP with 7 apps about 131 DIP
    //free, 1366 with 8 apps about 152; every style must stay inside it (compact form, then groups left out, else Classic)
    for (TbData id : { TbData::Typical, TbData::All })
    {
        ApplyTaskbarDataset(id);
        const TaskBarSettingData dataset_settings = theApp.m_taskbar_data;
        const wchar_t* dataset_name = (id == TbData::Typical) ? L"typical" : L"all";
        for (int room : { 131, 152 })
        {
            const std::wstring section = L"Taskbar · " + std::to_wstring(room) + L" DIP beside the taskbar buttons (" + dataset_name + L")";
            for (bool light : { false, true })
            {
                for (const StyleDef& style : STYLES)
                {
                    for (UINT dpi : { 96u, 144u })
                    {
                        if (light && dpi != 96)
                            continue;
                        theApp.m_taskbar_data = dataset_settings;
                        ApplyTheme(light);
                        RenderTaskbarCase(wnd, section, style, light ? L"light" : L"dark", light ? Backdrop::Light : Backdrop::Dark, dpi, dataset_name, room);
                    }
                }
            }
        }
    }

    //Taskbar mode: Desktop vs Laptop with several laptop_items masks (taskbar-mode_<mode>_<style>_...png)
    {
        ApplyTaskbarDataset(TbData::All);
        const TaskBarSettingData dataset_settings = theApp.m_taskbar_data;
        const struct { bool laptop; unsigned int items; const wchar_t* name; } MODES[]{
            { false, 0u, L"desktop" }, { true, TaskBarSettingData::LAPTOP_ITEM_DEFAULT, L"laptop-cpu-net" },
            { true, TaskBarSettingData::LAPTOP_ITEM_ALL, L"laptop-all" }, { true, TaskBarSettingData::LAPTOP_ITEM_GPU | TaskBarSettingData::LAPTOP_ITEM_RAM, L"laptop-gpu-ram" } };
        for (const auto& mode : MODES)
        {
            for (const StyleDef& style : STYLES)
            {
                if (style.style != TASKBAR_STYLE_RINGS && style.style != TASKBAR_STYLE_CLASSIC)
                    continue;
                theApp.m_taskbar_data = dataset_settings;
                theApp.m_taskbar_data.laptop_mode = mode.laptop;
                if (mode.laptop)
                    theApp.m_taskbar_data.laptop_items = mode.items;
                ApplyTheme(false);
                RenderTaskbarCase(wnd, std::wstring(L"Taskbar · mode ") + mode.name, style, L"dark", Backdrop::Dark, 96, mode.name, -1);
            }
        }
    }

    //Wallpaper samples: the transparent window over a gradient (typical data, 96 dpi)
    ApplyTaskbarDataset(TbData::Typical);
    {
        const TaskBarSettingData dataset_settings = theApp.m_taskbar_data;
        for (bool light : { false, true })
        {
            for (const StyleDef& style : STYLES)
            {
                theApp.m_taskbar_data = dataset_settings;
                ApplyTheme(light);
                RenderTaskbarCase(wnd, L"Taskbar · Wallpaper gradient behind a transparent taskbar (typical)", style,
                    light ? L"wallpaper-light" : L"wallpaper-dark", Backdrop::Wallpaper, 96, L"typical");
            }
        }
    }
    wnd.ReleaseWindowDC();
    wnd.DestroyWindow();

    //Flyouts: dataset x device x tab x theme x DPI, then interaction states (full data)
    struct DeviceDef
    {
        DetailDevice device;
        const wchar_t* name;
        bool lhm_only;
    };
    const DeviceDef devices[]{ { DetailDevice::CPU, L"cpu", false }, { DetailDevice::GPU, L"gpu", false }, { DetailDevice::RAM, L"ram", false },
        { DetailDevice::BOARD, L"mb", false }, { DetailDevice::NET, L"net", false }, { DetailDevice::FAN, L"fan", true }, { DetailDevice::SENSOR, L"sensor", true },
        { DetailDevice::DISK, L"disk", false } };
    for (const FlyDataset& dataset : FLY_DATASETS)
    {
        theApp.m_taskbar_data = g_base.taskbar;
        theApp.m_general_data.temperature_fahrenheit = g_base.fahrenheit;
        std::vector<float> board_history;
        ApplyFlyoutDataset(dataset.id, board_history);
        int fan_group = -1, sensor_group = -1;
        if (LHM_BUILD)
        {
            ConfigureCustomRings(true, fan_group, sensor_group);
            const Lhm variant = dataset.id == FlyData::Missing ? Lhm::NonAdmin : (dataset.id == FlyData::Long ? Lhm::Long : (dataset.id == FlyData::Many ? Lhm::Many : Lhm::Owner));
            TickEngine(variant);
        }
        const std::wstring section = std::wstring(L"Flyouts · ") + dataset.title;
        for (const DeviceDef& device : devices)
        {
            if (device.lhm_only && !LHM_BUILD)
                continue;
            const int group = device.device == DetailDevice::FAN ? fan_group : (device.device == DetailDevice::SENSOR ? sensor_group : -1);
            std::vector<std::wstring> tabs = DetailFly::TabKeys(device.device);
            if (tabs.empty())
                tabs.push_back(L"");
            for (size_t tab = 0; tab < tabs.size(); tab++)
            {
                for (bool light : { false, true })
                {
                    for (UINT dpi : FLYOUT_DPIS)
                    {
                        FlyoutTestOptions options;
                        options.tab = static_cast<int>(tab);
                        RenderFlyoutCase(section, device.device, device.name, tabs[tab], group, light, dpi, dataset.name, board_history, options);
                    }
                }
            }
        }

        if (dataset.id != FlyData::Full && dataset.id != FlyData::Many)
            continue;
        //States: 192 dpi, hover / focus / copied / menu, chart ranges and their tooltips, scrolling, narrow and short work areas
        const std::wstring states = std::wstring(L"Flyouts · states · ") + dataset.title;
        auto tab_of = [](DetailDevice device, const wchar_t* key)
        {
            const std::vector<std::wstring> keys = DetailFly::TabKeys(device);
            const auto it = std::find(keys.begin(), keys.end(), key);
            return it != keys.end() ? static_cast<int>(it - keys.begin()) : 0;
        };
        auto state = [&](DetailDevice device, const wchar_t* name, const wchar_t* tab, bool light, UINT dpi, FlyoutTestOptions options, const wchar_t* label)
        {
            options.tab = tab_of(device, tab);
            RenderFlyoutCase(states, device, name, tab, -1, light, dpi, dataset.name, board_history, options, label);
        };
        if (dataset.id == FlyData::Full)
        {
            for (bool light : { false, true })
            {
                state(DetailDevice::CPU, L"cpu", L"overview", light, 192, {}, L"hidpi");
                FlyoutTestOptions laptop;
                laptop.laptop_mode = true;
                state(DetailDevice::CPU, L"cpu", L"overview", light, 144, laptop, L"laptop_mode");
                state(DetailDevice::NET, L"net", L"adapters", light, 144, laptop, L"laptop_mode");
                FlyoutTestOptions hover;
                hover.hover = 6;
                state(DetailDevice::NET, L"net", L"adapters", light, 96, hover, L"hover");
                FlyoutTestOptions focus;
                focus.focus = 4;
                state(DetailDevice::NET, L"net", L"adapters", light, 144, focus, L"focus");
                FlyoutTestOptions copied;
                copied.hover = 2;
                copied.copied = true;
                state(DetailDevice::CPU, L"cpu", L"overview", light, 96, copied, L"copied");
                FlyoutTestOptions menu;
                menu.hover = 3;
                menu.menu = true;
                state(DetailDevice::RAM, L"ram", L"overview", light, 96, menu, L"menu");
                FlyoutTestOptions table;
                table.hover = 3;
                state(DetailDevice::CPU, L"cpu", L"processes", light, 96, table, L"hover");
                FlyoutTestOptions pinned;
                pinned.pinned = true;
                state(DetailDevice::GPU, L"gpu", L"overview", light, 96, pinned, L"pinned");
                //The header's Settings (gear) button: hovered, and hovered with the keyboard focus ring
                FlyoutTestOptions gear;
                gear.hover_hot = L"settings";
                state(DetailDevice::RAM, L"ram", L"overview", light, 96, gear, L"gear-hover");
                gear.focus_hover_hot = true;
                state(DetailDevice::NET, L"net", L"adapters", light, 144, gear, L"gear-focus");
                //Segmented controls with the pointer over an unselected segment (no outline: brighter text, a faint wash)
                FlyoutTestOptions tab_hover;
                tab_hover.hover_hot = L"tab2";
                state(DetailDevice::NET, L"net", L"usage", light, 144, tab_hover, L"tab-hover");
                FlyoutTestOptions range_hover;
                range_hover.hover_hot = L"range2";
                state(DetailDevice::NET, L"net", L"usage", light, 144, range_hover, L"range-hover");
                //TOP APPS: its other states, and the Usage tab in a 1080p work area at 100 % (it must not scroll)
                const std::pair<AppsFixture, const wchar_t*> app_states[]{ { AppsFixture::Collecting, L"apps-collecting" },
                    { AppsFixture::Disabled, L"apps-off" }, { AppsFixture::NotElevatedWithData, L"apps-notadmin-saved" } };
                for (const auto& app_state : app_states)
                {
                    g_apps_fixture = app_state.first;
                    state(DetailDevice::NET, L"net", L"usage", light, 96, {}, app_state.second);
                }
                g_apps_fixture = AppsFixture::Data;
                FlyoutTestOptions hd;
                hd.work_width = 1920;
                hd.work_height = 1032;
                state(DetailDevice::NET, L"net", L"usage", light, 96, hd, L"1080p");
                FlyoutTestOptions app_hover;
                app_hover.hover_hot = L"r0:app:C:\\Program Files\\qBittorrent\\qbittorrent.exe";      //(TOP APPS: the right column's first block)
                state(DetailDevice::NET, L"net", L"usage", light, 144, app_hover, L"app-hover");
                for (int range = 0; range < 3; range++)
                {
                    FlyoutTestOptions chart;
                    chart.chart_range = range;
                    chart.chart_hover = range == 0 ? 27 : (range == 1 ? 6 : 11);
                    state(DetailDevice::NET, L"net", L"usage", light, 96, chart, range == 0 ? L"days-hover" : (range == 1 ? L"weeks-hover" : L"months-hover"));
                }
                //Segmented controls mid-spring: the thumbs on their way from the first segment (tab row: Live -> Usage, range
                //switch: Days -> Weeks), 60 ms in, and at the overshoot's peak (about 150 ms)
                for (int ms : { 60, 150 })
                {
                    FlyoutTestOptions spring;
                    spring.chart_range = 1;
                    spring.seg_anim_from = 0;
                    spring.seg_anim_ms = static_cast<float>(ms);
                    state(DetailDevice::NET, L"net", L"usage", light, light ? 96 : 144, spring, ms == 60 ? L"segment-60ms" : L"segment-150ms");
                }
                //Clock times (peaks) in 12-hour and 24-hour format ([general] time_format)
                const int saved_time_format = theApp.m_general_data.time_format;
                for (int format : { GeneralSettingData::TIME_FORMAT_12H, GeneralSettingData::TIME_FORMAT_24H })
                {
                    theApp.m_general_data.time_format = format;
                    state(DetailDevice::NET, L"net", L"live", light, 96, {}, format == GeneralSettingData::TIME_FORMAT_12H ? L"time-12h" : L"time-24h");
                }
                theApp.m_general_data.time_format = saved_time_format;
                FlyoutTestOptions narrow;
                narrow.work_width = 480;
                narrow.work_height = 1032;
                state(DetailDevice::CPU, L"cpu", L"overview", light, 96, narrow, L"narrow");
                state(DetailDevice::NET, L"net", L"adapters", light, 96, narrow, L"narrow");
            }
        }
        for (bool light : { false, true })
        {
            //A short work area (1366 x 768 at 125 %): the body scrolls; top, middle and bottom
            for (float scroll : { 0.f, 0.5f, 1.f })
            {
                FlyoutTestOptions short_area;
                short_area.work_width = 1366;
                short_area.work_height = 728;
                short_area.scroll = scroll;
                const wchar_t* label = scroll == 0.f ? L"short-top" : (scroll < 1.f ? L"short-middle" : L"short-bottom");
                state(DetailDevice::CPU, L"cpu", L"threads", light, 120, short_area, label);
                if (scroll == 1.f)
                    state(DetailDevice::NET, L"net", L"adapters", light, 120, short_area, label);
            }
            FlyoutTestOptions scrolled;
            scrolled.scroll = 1.f;
            state(DetailDevice::CPU, L"cpu", L"threads", light, 192, scrolled, L"scrolled");
            //1.0.5 wireless tabs: their lower half (history, adapter, saved networks, hotspot)
            for (int dpi : { 96, 144 })
            {
                state(DetailDevice::BOARD, L"mb", L"bluetooth", light, dpi, scrolled, L"scrolled");
                //The phone's battery history: a level in steps of 20 ("~80%", no drain estimate, the note)
                DetailFly::RunWirelessCommand(L"ui.bt.select:112233445566");
                state(DetailDevice::BOARD, L"mb", L"bluetooth", light, dpi, scrolled, L"phone");
                DetailFly::RunWirelessCommand(L"ui.bt.select:");
                state(DetailDevice::NET, L"net", L"wifi", light, dpi, scrolled, L"scrolled");
                state(DetailDevice::NET, L"net", L"devices", light, dpi, scrolled, L"scrolled");
            }
        }
    }

    //Taskbar hover cards: hovercard_<device>_<theme>_<dpi>_<dataset>.png
    {
        const struct { DetailDevice device; const wchar_t* name; } cards[]{ { DetailDevice::CPU, L"cpu" }, { DetailDevice::GPU, L"gpu" },
            { DetailDevice::RAM, L"ram" }, { DetailDevice::BOARD, L"mb" }, { DetailDevice::NET, L"net" }, { DetailDevice::DISK, L"disk" } };
        const struct { FlyData id; const wchar_t* name; } sets[]{ { FlyData::Full, L"full" }, { FlyData::Many, L"many" } };
        for (const auto& set : sets)
        {
            theApp.m_taskbar_data = g_base.taskbar;
            ApplyTaskbarDataset(TbData::Typical);
            std::vector<float> board_history;
            ApplyFlyoutDataset(set.id, board_history);
            for (int light = 0; light < 2; light++)
            {
                for (UINT dpi : { 96u, 144u, 192u })
                {
                    for (const auto& card : cards)
                    {
                        Entry entry;
                        entry.section = L"Hover card";
                        entry.file = std::wstring(L"hovercard_") + card.name + (light ? L"_light_" : L"_dark_") + std::to_wstring(dpi) + L"_" + set.name + L".png";
                        entry.label = entry.file;
                        if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
                            continue;
                        entry.ok = CheckitHoverCard::RenderToFile(CheckitHoverCard::Kind::Device, card.device, light != 0, dpi, g_out_dir + entry.file);
                        if (!entry.ok)
                            Fail(entry, L"RenderToFile failed");
                        g_entries.push_back(entry);
                    }
                    // Tray / Classic summary hover card
                    {
                        Entry entry;
                        entry.section = L"Hover card";
                        entry.file = std::wstring(L"hovercard_summary_") + (light ? L"light_" : L"dark_") + std::to_wstring(dpi) + L"_" + set.name + L".png";
                        entry.label = entry.file;
                        if (g_only.empty() || entry.file.rfind(g_only, 0) == 0)
                        {
                            entry.ok = CheckitHoverCard::RenderToFile(CheckitHoverCard::Kind::Summary, DetailDevice::CPU, light != 0, dpi, g_out_dir + entry.file);
                            if (!entry.ok)
                                Fail(entry, L"RenderToFile failed");
                            g_entries.push_back(entry);
                        }
                    }
                }
            }
        }
        //The network card's peak time in 12-hour and 24-hour format ([general] time_format)
        const int saved_time_format = theApp.m_general_data.time_format;
        for (int format : { GeneralSettingData::TIME_FORMAT_12H, GeneralSettingData::TIME_FORMAT_24H })
        {
            theApp.m_general_data.time_format = format;
            Entry entry;
            entry.section = L"Hover card";
            entry.file = std::wstring(L"hovercard_net_dark_96_many_") + (format == GeneralSettingData::TIME_FORMAT_12H ? L"12h" : L"24h") + L".png";
            entry.label = entry.file;
            if (!g_only.empty() && entry.file.rfind(g_only, 0) != 0)
                continue;
            entry.ok = CheckitHoverCard::RenderToFile(CheckitHoverCard::Kind::Device, DetailDevice::NET, false, 96, g_out_dir + entry.file);
            if (!entry.ok)
                Fail(entry, L"RenderToFile failed");
            g_entries.push_back(entry);
        }
        theApp.m_general_data.time_format = saved_time_format;
    }

    //Context menus
    RenderMenus();

    //Fluent message dialogs
    RenderDialogs();

    //Nothing is saved; leave the engine as the settings had it
    CRingEngine::Instance().ResetAll();
    WriteIndex();
    Log(L"Render test: " + std::to_wstring(g_entries.size()) + L" images, " + std::to_wstring(g_failures) + L" failed.");
    return g_failures == 0 ? 0 : 1;
}
