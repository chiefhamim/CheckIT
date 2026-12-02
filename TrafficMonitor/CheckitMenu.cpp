// CheckitMenu.cpp: CheckIT's right-click menus, see CheckitMenu.h
//
// Geometry (DIP; the 4 / 8 / 12 / 16 grid): rows 34 high, a 4 DIP inset hover pill with 4 DIP corners (a plain fill, no
// accent bar), 12 DIP padding inside the pill, a 20 DIP icon column, 12 DIP gap, the text, the secondary text right
// aligned (at most 200 DIP, trimmed), a 16 DIP column for the submenu chevron (or the check of an item that has an
// icon). Separators 9 DIP (a 1 px line), the header 56 DIP. Root menus are at least 288 DIP wide, submenus 216.
#include "stdafx.h"
#include "CheckitMenu.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "TaskBarDlg.h"
#include "DetailFlyout.h"
#include "DetailFlyoutModel.h"
#include "TaskBarModernLayout.h"
#include "DetailFormat.h"
#include "ReadingsLog.h"
#include "UsageHistory.h"
#include "CheckitRings.h"
#include "DarkModeHelper.h"
#include "D2D1Support.h"
#include "IconFont.h"
#include "IniHelper.h"
#include "WIC.h"
#include "FluentControls.h"
#include "MenuIcons.inl"
#include <dwmapi.h>
#include <d2d1_3.h>         // ID2D1DeviceContext5: the colour icons are SVG documents
#include <shlwapi.h>        // SHCreateMemStream
#include <windowsx.h>
#include <memory>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <oleacc.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <map>
#include <cmath>
#include <algorithm>
#include <functional>
#include <cwctype>

#pragma comment(lib, "msimg32.lib")     // AlphaBlend (plugin icons)
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "Dwmapi.lib")
#pragma comment(lib, "Shlwapi.lib")

using Microsoft::WRL::ComPtr;

#define ID_CM_HEADER            0xC6FE      // the header row (an owner-drawn separator: never selectable)

namespace
{
    /////////////////////////////////////////////////////////////////////////
    // Geometry, DIP

    constexpr float ITEM_HEIGHT = 32.f;
    constexpr float SEPARATOR_HEIGHT = 9.f;
    constexpr float HEADER_HEIGHT = 56.f;
    constexpr float INSET = 4.f;            // the hover pill's inset from the item edges
    constexpr float PAD = 12.f;             // inside the pill
    constexpr float ICON_COLUMN = 20.f;
    constexpr float ICON_GAP = 12.f;
    constexpr float RIGHT_COLUMN = 16.f;    // submenu chevron / the check of an item with an icon
    constexpr float RIGHT_GAP = 8.f;
    constexpr float SECONDARY_GAP = 24.f;
    constexpr float SECONDARY_MAX = 200.f;
    constexpr float TEXT_MAX = 420.f;
    constexpr float ROOT_MIN_WIDTH = 288.f;
    constexpr float SUB_MIN_WIDTH = 216.f;
    constexpr float RADIUS = 6.f;            // SaaS: a softer hover pill
    constexpr float TEXT_SIZE = 13.f;
    constexpr float SECONDARY_SIZE = 12.f;
    constexpr float GLYPH_SIZE = 16.f;
    constexpr float CHEVRON_SIZE = 10.f;
    constexpr float CHECK_SIZE = 12.f;
    constexpr float LOGO_SIZE = 28.f;
    constexpr float LOGO_STROKE = 4.f;
    constexpr float FRAME_RADIUS = 10.f;    // render test: the menu frame
    constexpr float FRAME_PAD = 4.f;

    // Segoe Fluent Icons / Segoe MDL2 Assets
    constexpr wchar_t G_DETAILS = 0xE9D9;       // Diagnostic
    constexpr wchar_t G_USAGE = 0xE9D2;         // AreaChart
    constexpr wchar_t G_COPY = 0xE8C8;          // Copy
    constexpr wchar_t G_CONNECTION = 0xE839;    // Ethernet
    constexpr wchar_t G_STYLE = 0xE790;         // Color
    constexpr wchar_t G_FLOATING = 0xE8A7;      // OpenInNewWindow
    constexpr wchar_t G_TASKBAR = 0xE7C4;       // TaskView
    constexpr wchar_t G_LOGGING = 0xE9F9;       // ReportDocument
    constexpr wchar_t G_IMPORT = 0xE8B5;        // Import
    constexpr wchar_t G_TOOLS = 0xE90F;         // Repair
    constexpr wchar_t G_SETTINGS = 0xE713;      // Setting
    constexpr wchar_t G_HELP = 0xE897;          // Help
    constexpr wchar_t G_EXIT = 0xE7E8;          // PowerButton
    constexpr wchar_t G_INFO = 0xE946;          // Info
    constexpr wchar_t G_REFRESH = 0xE72C;       // Refresh
    constexpr wchar_t G_GLOBE = 0xE774;         // Globe
    constexpr wchar_t G_TAG = 0xE8EC;           // Tag (MAC address)
    constexpr wchar_t G_DOCUMENT = 0xE8A5;      // Document
    constexpr wchar_t G_PLAY = 0xE768;          // Play
    constexpr wchar_t G_FOLDER = 0xE838;        // FolderOpen
    constexpr wchar_t G_TASK_MANAGER = 0xE9F5;  // Processing
    constexpr wchar_t G_PLUGINS = 0xEA86;       // Puzzle
    constexpr wchar_t G_SPEAK = 0xE767;         // Volume
    constexpr wchar_t G_SKIN = 0xE771;          // Personalize
    constexpr wchar_t G_NOTIFY = 0xE7E7;        // Notification area... (Fluent: "ActionCenterNotification")
    constexpr wchar_t G_ITEMS = 0xE9E9;         // Equalizer
    constexpr wchar_t G_CPU = 0xE950;           // Component
    constexpr wchar_t G_GPU = 0xE7F4;           // TVMonitor
    constexpr wchar_t G_RAM = 0xEEA0;           // memory chip (Fluent only)
    constexpr wchar_t G_BOARD = 0xE964;         // Developer tools (circuit)
    constexpr wchar_t G_NET = 0xE968;           // NetworkTower
    constexpr wchar_t G_FAN = 0xEC4A;           // Speedometer (no fan glyph in either icon font; RPM reads as a gauge)
    constexpr wchar_t G_CHECK = 0xE73E;
    constexpr wchar_t G_CHEVRON = 0xE76C;

    enum class Kind { Item, Separator, Header };
    enum Role { ROLE_NONE, ROLE_CPU, ROLE_GPU, ROLE_RAM, ROLE_BOARD, ROLE_NET, ROLE_FAN };
    enum class Popup { None, Details, Copy, Connection, Style, Mode, Floating, Opacity, Logging, Tools, Help };

    // What Build() knows about an item: its icon, colour role and base text (the live secondary text is added by Prepare)
    struct Spec
    {
        wchar_t glyph{};
        int icon{ -1 };             // MenuIcons::Id: the Fluent colour icon (the glyph stays the fallback)
        int role{};
        Popup popup{ Popup::None };
        std::wstring text;
    };
    std::unordered_map<UINT, Spec> g_command_specs;
    std::unordered_map<HMENU, Spec> g_popup_specs;
    std::unordered_map<HMENU, HMENU> g_details_menus;      // root popup -> its Details submenu

    // One owner-drawn item; dwItemData points here
    struct Record
    {
        MSAAMENUINFO msaa{};        // first: screen readers read the name of an owner-drawn item from here
        std::wstring msaa_text;
        Kind kind{ Kind::Item };
        std::wstring text;          // without the '&'
        int mnemonic{ -1 };         // index of the mnemonic character in text
        std::wstring secondary;
        wchar_t glyph{};
        int icon{ -1 };
        int role{};
        bool popup{};
        bool radio{};
        float min_width{};
        HBITMAP bitmap{};           // a plugin's icon (CMenuIcon), drawn when there is no glyph
        bool toggle{};              // an on / off item drawn with a switch (the taskbar device checklist)
    };
    std::map<HMENU, std::deque<Record>> g_records;          // per root popup, rebuilt by Prepare
    std::unordered_set<const void*> g_live;

    struct Settings
    {
        bool fluent{ true };
        bool show_values{ true };
    };
    Settings g_settings;
    bool g_test_values{};

    // The menu being shown
    UINT g_dpi{ 96 };
    CPoint g_point;
    CheckitMenuSource g_source{ CheckitMenuSource::Taskbar };
    std::wstring g_header_title;
    std::wstring g_header_subtitle;

    /////////////////////////////////////////////////////////////////////////
    // Palette

    struct Theme
    {
        bool light{};
        bool high_contrast{};
        COLORREF background{}, text{}, secondary{}, glyph{}, disabled{}, accent{};
        COLORREF overlay{};             // hover and separators: white on dark, black on light
        float hover_alpha{}, separator_alpha{};
        COLORREF hot_background{}, hot_text{};      // high contrast highlight
        COLORREF border{};              // render test frame
    };
    Theme g_theme;

    Theme MakeTheme(int which)          // 0 dark, 1 light, 2 high contrast (system colours), 3 high contrast (test: black)
    {
        Theme t;
        if (which == 2 || which == 3)
        {
            t.high_contrast = true;
            if (which == 2)
            {
                t.background = ::GetSysColor(COLOR_MENU);
                t.text = ::GetSysColor(COLOR_MENUTEXT);
                t.hot_background = ::GetSysColor(COLOR_HIGHLIGHT);
                t.hot_text = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
                t.disabled = ::GetSysColor(COLOR_GRAYTEXT);
            }
            else
            {
                t.background = RGB(0, 0, 0);
                t.text = RGB(0xFF, 0xFF, 0xFF);
                t.hot_background = RGB(0x1A, 0xEB, 0xFF);
                t.hot_text = RGB(0, 0, 0);
                t.disabled = RGB(0x3F, 0xF2, 0x3F);
            }
            t.secondary = t.glyph = t.accent = t.border = t.overlay = t.text;
            t.hover_alpha = 0.f;
            t.separator_alpha = 1.f;
            const int luma = GetRValue(t.background) * 3 + GetGValue(t.background) * 6 + GetBValue(t.background);
            t.light = luma > 1275;
            return t;
        }
        t.light = (which == 1);
        if (t.light)
        {
            //SaaS look (the flyout's "CheckIT SaaS" palette): zinc neutrals, indigo checkmarks, a visible hover pill
            t.background = RGB(0xFF, 0xFF, 0xFF);
            t.text = RGB(0x18, 0x18, 0x1B);
            t.secondary = RGB(0x6B, 0x6B, 0x76);
            t.glyph = RGB(0x3F, 0x3F, 0x46);
            t.disabled = RGB(0xA1, 0xA1, 0xAA);
            t.accent = RGB(0x4F, 0x46, 0xE5);
            t.overlay = RGB(0x18, 0x18, 0x1B);
            t.hover_alpha = 0.055f;
            t.separator_alpha = 0.08f;
            t.border = RGB(0xE7, 0xE7, 0xEC);
        }
        else
        {
            t.background = RGB(0x16, 0x16, 0x1C);
            t.text = RGB(0xFA, 0xFA, 0xFA);
            t.secondary = RGB(0x8D, 0x8D, 0x99);
            t.glyph = RGB(0xD4, 0xD4, 0xD8);
            t.disabled = RGB(0x5F, 0x5F, 0x6B);
            t.accent = RGB(0x8B, 0x93, 0xFF);
            t.overlay = RGB(0xFF, 0xFF, 0xFF);
            t.hover_alpha = 0.07f;
            t.separator_alpha = 0.07f;
            t.border = RGB(0x26, 0x26, 0x2E);
        }
        return t;
    }

    COLORREF RoleColor(int role, bool light)
    {
        switch (role)
        {
        case ROLE_CPU: return CRingEngine::DefaultColor(RingKind::CPU, light);
        case ROLE_GPU: return CRingEngine::DefaultColor(RingKind::GPU, light);
        case ROLE_RAM: return CRingEngine::DefaultColor(RingKind::RAM, light);
        case ROLE_BOARD: return CRingEngine::DefaultColor(RingKind::BOARD, light);
        case ROLE_NET: return CRingEngine::DefaultColor(RingKind::NET, light);
        case ROLE_FAN: return CRingEngine::DefaultColor(RingKind::FAN, light);
        default: return 0;
        }
    }

    D2D1_COLOR_F ToColor(COLORREF color, float alpha = 1.f)
    {
        return D2D1::ColorF(GetRValue(color) / 255.f, GetGValue(color) / 255.f, GetBValue(color) / 255.f, alpha);
    }

    /////////////////////////////////////////////////////////////////////////
    // Text

    std::wstring MenuText(const wchar_t* key, const wchar_t* english)
    {
        const std::wstring& text = theApp.m_str_table.LoadMenuText(key);
        return text.empty() ? std::wstring(english) : text;
    }

    // "&Copy" -> "Copy" and the index of 'C'; "&&" is a literal '&'
    std::wstring StripMnemonic(const std::wstring& text, int& mnemonic)
    {
        std::wstring result;
        mnemonic = -1;
        for (size_t i = 0; i < text.size(); i++)
        {
            if (text[i] == L'&' && i + 1 < text.size())
            {
                i++;
                if (text[i] != L'&' && mnemonic < 0)
                    mnemonic = static_cast<int>(result.size());
            }
            result += text[i];
        }
        return result;
    }

    bool FontExists(IDWriteFontCollection* collection, const wchar_t* family)
    {
        UINT32 index{};
        BOOL exists{};
        return collection != nullptr && SUCCEEDED(collection->FindFamilyName(family, &index, &exists)) && exists;
    }

    struct Fonts
    {
        bool ok{};
        std::wstring text_family;
        std::wstring icon_family;
        std::map<int, ComPtr<IDWriteTextFormat>> formats;
        std::map<int, ComPtr<IDWriteInlineObject>> ellipsis;
    };

    Fonts& GetFonts()
    {
        static Fonts fonts;
        static bool initialized{};
        if (initialized)
            return fonts;
        initialized = true;
        if (!CDWriteSupport::CheckSupport())
            return fonts;
        try
        {
            IDWriteFactory* factory = CDWriteSupport::GetFactory();
            ComPtr<IDWriteFontCollection> collection{};
            if (factory == nullptr || FAILED(factory->GetSystemFontCollection(&collection, FALSE)))
                return fonts;
            fonts.text_family = FontExists(collection.Get(), L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
            fonts.icon_family = CheckitIconFont::FamilyName();
            fonts.ok = true;
        }
        catch (...)
        {
            fonts.ok = false;
        }
        return fonts;
    }

    bool HasGlyph(wchar_t glyph)
    {
        return CheckitIconFont::HasGlyph(glyph);
    }

    IDWriteTextFormat* Format(float size, bool semibold, bool icon)
    {
        Fonts& fonts = GetFonts();
        if (!fonts.ok || (icon && fonts.icon_family.empty()))
            return nullptr;
        const int key = static_cast<int>(size * 10.f) * 4 + (semibold ? 1 : 0) + (icon ? 2 : 0);
        auto it = fonts.formats.find(key);
        if (it != fonts.formats.end())
            return it->second.Get();
        ComPtr<IDWriteTextFormat> format{};
        IDWriteFactory* factory = CDWriteSupport::GetFactory();
        if (FAILED(factory->CreateTextFormat(icon ? fonts.icon_family.c_str() : fonts.text_family.c_str(), nullptr,
            semibold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format)))
            return nullptr;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fonts.formats[key] = format;
        ComPtr<IDWriteInlineObject> sign{};
        if (!icon && SUCCEEDED(factory->CreateEllipsisTrimmingSign(format.Get(), &sign)))
            fonts.ellipsis[key] = sign;
        return format.Get();
    }

    ComPtr<IDWriteTextLayout> MakeLayout(const std::wstring& text, float size, bool semibold, bool icon, float width, float height,
        DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING)
    {
        ComPtr<IDWriteTextLayout> layout{};
        IDWriteTextFormat* format = Format(size, semibold, icon);
        if (format == nullptr)
            return layout;
        if (FAILED(CDWriteSupport::GetFactory()->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, (std::max)(width, 1.f), height, &layout)))
            return layout;
        layout->SetTextAlignment(align);
        if (!icon)
        {
            const int key = static_cast<int>(size * 10.f) * 4 + (semibold ? 1 : 0);
            auto it = GetFonts().ellipsis.find(key);
            if (it != GetFonts().ellipsis.end())
            {
                DWRITE_TRIMMING trimming{ DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
                layout->SetTrimming(&trimming, it->second.Get());
            }
        }
        return layout;
    }

    float TextWidth(const std::wstring& text, float size, bool semibold)
    {
        if (text.empty())
            return 0.f;
        ComPtr<IDWriteTextLayout> layout = MakeLayout(text, size, semibold, false, 4096.f, 32.f);
        DWRITE_TEXT_METRICS metrics{};
        if (layout == nullptr || FAILED(layout->GetMetrics(&metrics)))
            return static_cast<float>(text.size()) * size * 0.55f;
        return std::ceil(metrics.widthIncludingTrailingWhitespace);
    }

    /////////////////////////////////////////////////////////////////////////
    // Measuring and painting one item (DIP, origin at the item's top left)

    float ItemHeight(const Record& r)
    {
        switch (r.kind)
        {
        case Kind::Separator: return SEPARATOR_HEIGHT;
        case Kind::Header: return HEADER_HEIGHT;
        default: return ITEM_HEIGHT;
        }
    }

    bool IsToggleId(UINT id) { return id >= ID_CM_LAPTOP_CPU && id <= ID_CM_LAPTOP_FAN; }
    constexpr float SWITCH_W = 30.f, SWITCH_H = 18.f;

    float ItemWidth(const Record& r)
    {
        float width{};
        if (r.kind == Kind::Separator)
            width = 0.f;
        else if (r.kind == Kind::Header)
            width = INSET + 8.f + LOGO_SIZE + PAD + (std::max)(TextWidth(r.text, TEXT_SIZE, true), TextWidth(r.secondary, SECONDARY_SIZE, false)) + PAD + INSET;
        else
        {
            width = INSET + PAD + ICON_COLUMN + ICON_GAP + (std::min)(TextWidth(r.text, TEXT_SIZE, true), TEXT_MAX);
            if (!r.secondary.empty())
                width += SECONDARY_GAP + (std::min)(TextWidth(r.secondary, SECONDARY_SIZE, false), SECONDARY_MAX);
            width += RIGHT_GAP + (r.toggle ? SWITCH_W + 12.f : RIGHT_COLUMN) + PAD + INSET;
        }
        return (std::max)(width, r.min_width);
    }

    struct PaintState
    {
        bool hot{}, disabled{}, checked{}, is_default{}, cues{};
    };

    // The Fluent colour icon of an item: by its command where one glyph serves different things, else by its glyph.
    // Device items (a colour role) keep their glyph in the device colour, the colour they have everywhere in CheckIT.
    int IconFor(UINT id, wchar_t glyph, int role)
    {
        using namespace MenuIcons;
        if (role != ROLE_NONE)
            return -1;
        switch (id)
        {
        case ID_HELP: return BOOK_OPEN;
        case ID_APP_ABOUT: return CERTIFICATE;
        default: break;
        }
        switch (glyph)
        {
        case G_DETAILS: return GAUGE;
        case G_USAGE: return DATA_AREA;
        case G_COPY: return CLIPBOARD;
        case G_CONNECTION: return LINK;
        case G_STYLE: return PAINT_BRUSH;
        case G_FLOATING: return CONTENT_VIEW;
        case G_TASKBAR: return LAPTOP;
        case G_LOGGING: return CLIPBOARD_TEXT_EDIT;
        case G_IMPORT: return ARROW_SQUARE_DOWN;
        case G_TOOLS: return TOOLBOX;
        case G_SETTINGS: return SETTINGS;
        case G_HELP: return QUESTION_CIRCLE;
        case G_EXIT: return DISMISS_CIRCLE;
        case G_INFO: return LIST_BAR;
        case G_REFRESH: return ARROW_SYNC;
        case G_GLOBE: return GLOBE;
        case G_TAG: return NUMBER_SYMBOL_SQUARE;
        case G_DOCUMENT: return DOCUMENT_TEXT;
        case G_PLAY: return HISTORY;
        case G_FOLDER: return DOCUMENT_FOLDER;
        case G_TASK_MANAGER: return DATA_LINE;
        case G_PLUGINS: return PUZZLE_PIECE;
        case G_SPEAK: return MEGAPHONE_LOUD;
        case G_SKIN: return DESIGN_IDEAS;
        case G_NOTIFY: return ALERT;
        case G_ITEMS: return OPTIONS;
        default: return -1;
        }
    }

    // Parsed SVG documents belong to the device context they were made on: the cache follows the target it last drew on
    struct SvgCache
    {
        ComPtr<ID2D1DeviceContext5> dc;
        std::map<size_t, ComPtr<ID2D1SvgDocument>> docs;    // by the index into MenuIcons::SVGS
    };
    SvgCache g_svg_cache;

    // Draws colour icon `icon` (GLYPH_SIZE DIP, centred in `box`, on whole device pixels) with the variant drawn for the
    // device pixel size (16 / 20 / 24 / 32 px). False: no SVG support (before Windows 10 1703) or the icon is missing;
    // the caller draws the glyph instead.
    bool DrawColorIcon(ID2D1RenderTarget* rt, int icon, const D2D1_RECT_F& box, float px)
    {
        if (rt == nullptr || icon < 0 || icon >= MenuIcons::COUNT)
            return false;
        ComPtr<ID2D1DeviceContext5> dc;
        if (FAILED(rt->QueryInterface(IID_PPV_ARGS(&dc))) || dc == nullptr)
            return false;
        if (g_svg_cache.dc != dc)
        {
            g_svg_cache.docs.clear();
            g_svg_cache.dc = dc;
        }
        //The smallest variant at least as big as the icon's device pixels, else the biggest
        const float device = GLYPH_SIZE / (px > 0.f ? px : 1.f);
        size_t best = SIZE_MAX, biggest = SIZE_MAX;
        for (size_t i = 0; i < _countof(MenuIcons::SVGS); i++)
        {
            const MenuIcons::Svg& svg = MenuIcons::SVGS[i];
            if (svg.id != icon)
                continue;
            if (biggest == SIZE_MAX || svg.size > MenuIcons::SVGS[biggest].size)
                biggest = i;
            if (svg.size + 0.5f >= device && (best == SIZE_MAX || svg.size < MenuIcons::SVGS[best].size))
                best = i;
        }
        if (best == SIZE_MAX)
            best = biggest;
        if (best == SIZE_MAX)
            return false;
        const MenuIcons::Svg& svg = MenuIcons::SVGS[best];
        ComPtr<ID2D1SvgDocument>& doc = g_svg_cache.docs[best];
        if (doc == nullptr)
        {
            ComPtr<IStream> stream;
            stream.Attach(::SHCreateMemStream(reinterpret_cast<const BYTE*>(svg.text), static_cast<UINT>(strlen(svg.text))));
            const float size = static_cast<float>(svg.size);
            if (stream == nullptr || FAILED(dc->CreateSvgDocument(stream.Get(), D2D1::SizeF(size, size), &doc)) || doc == nullptr)
            {
                g_svg_cache.docs.erase(best);
                return false;
            }
        }
        const float left = std::floor(((box.left + box.right) / 2.f - GLYPH_SIZE / 2.f) / px + 0.5f) * px;
        const float top = std::floor(((box.top + box.bottom) / 2.f - GLYPH_SIZE / 2.f) / px + 0.5f) * px;
        const float k = GLYPH_SIZE / static_cast<float>(svg.size);
        D2D1_MATRIX_3X2_F saved{};
        rt->GetTransform(&saved);
        rt->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(left, top) * D2D1::Matrix3x2F(saved._11, saved._12, saved._21, saved._22, saved._31, saved._32));
        dc->DrawSvgDocument(doc.Get());
        rt->SetTransform(saved);
        return true;
    }

    void FillRounded(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const D2D1_RECT_F& rect, float radius, const D2D1_COLOR_F& color)
    {
        brush->SetColor(color);
        rt->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), brush);
    }

    void DrawGlyph(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, wchar_t glyph, float size, const D2D1_RECT_F& box, const D2D1_COLOR_F& color)
    {
        if (!HasGlyph(glyph))
            return;
        ComPtr<IDWriteTextLayout> layout = MakeLayout(std::wstring(1, glyph), size, false, true, box.right - box.left, box.bottom - box.top, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (layout == nullptr)
            return;
        brush->SetColor(color);
        rt->DrawTextLayout(D2D1::Point2F(box.left, box.top), layout.Get(), brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
    }

    // Crisp vector fallbacks for structural UI marks (check, submenu chevron) when no icon font is installed
    void DrawVectorCheck(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const D2D1_RECT_F& box, const D2D1_COLOR_F& color)
    {
        const float cx = (box.left + box.right) / 2.f;
        const float cy = (box.top + box.bottom) / 2.f;
        brush->SetColor(color);
        rt->DrawLine(D2D1::Point2F(cx - 4.2f, cy + 0.2f), D2D1::Point2F(cx - 1.2f, cy + 3.4f), brush, 1.5f);
        rt->DrawLine(D2D1::Point2F(cx - 1.2f, cy + 3.4f), D2D1::Point2F(cx + 4.5f, cy - 3.2f), brush, 1.5f);
    }

    void DrawVectorChevron(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const D2D1_RECT_F& box, const D2D1_COLOR_F& color)
    {
        const float cx = (box.left + box.right) / 2.f;
        const float cy = (box.top + box.bottom) / 2.f;
        brush->SetColor(color);
        rt->DrawLine(D2D1::Point2F(cx - 2.2f, cy - 3.6f), D2D1::Point2F(cx + 2.0f, cy), brush, 1.3f);
        rt->DrawLine(D2D1::Point2F(cx + 2.0f, cy), D2D1::Point2F(cx - 2.2f, cy + 3.6f), brush, 1.3f);
    }

    void DrawLogo(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, float cx, float cy, const Theme& t)
    {
        //The CheckIT app icon, 256 grid: tile r56 #005FB8; ring centre (128,128) r76 stroke 24, 300 deg arc with the gap
        //centred at -45 deg; tick 86,132 > 114,160 > 181.74,74.26; round caps and joins
        ID2D1Factory* factory = nullptr;
        rt->GetFactory(&factory);
        if (factory == nullptr)
            return;
        const float size = LOGO_SIZE;
        const float k = size / 256.f;
        const float left = cx - size / 2.f, top = cy - size / 2.f;
        auto P = [&](float x, float y) { return D2D1::Point2F(left + x * k, top + y * k); };
        brush->SetColor(t.high_contrast ? ToColor(t.text) : ToColor(RGB(0x00, 0x5F, 0xB8)));
        rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top, left + size, top + size), 56.f * k, 56.f * k), brush);
        ComPtr<ID2D1StrokeStyle> round{};
        factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
        brush->SetColor(t.high_contrast ? ToColor(t.background) : D2D1::ColorF(1.f, 1.f, 1.f, 1.f));
        ComPtr<ID2D1PathGeometry> ring{};
        ComPtr<ID2D1GeometrySink> sink{};
        if (SUCCEEDED(factory->CreatePathGeometry(&ring)) && SUCCEEDED(ring->Open(&sink)))
        {
            sink->BeginFigure(P(201.41f, 108.33f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddArc(D2D1::ArcSegment(P(147.67f, 54.59f), D2D1::SizeF(76.f * k, 76.f * k), 0.f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(ring.Get(), brush, 24.f * k, round.Get());
        }
        ComPtr<ID2D1PathGeometry> tick{};
        sink.Reset();
        if (SUCCEEDED(factory->CreatePathGeometry(&tick)) && SUCCEEDED(tick->Open(&sink)))
        {
            sink->BeginFigure(P(86.f, 132.f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(P(114.f, 160.f));
            sink->AddLine(P(181.74f, 74.26f));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            rt->DrawGeometry(tick.Get(), brush, 24.f * k, round.Get());
        }
        factory->Release();
    }

    //Set while CheckIT's own popup paints: the acrylic backdrop shows through, items do not fill their background
    bool g_paint_transparent{};

    void PaintItem(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, const Record& r, float w, float h, float px, const PaintState& s, const Theme& t,
        bool* draw_bitmap_at = nullptr, D2D1_RECT_F* bitmap_box = nullptr)
    {
        if (!g_paint_transparent)
        {
            brush->SetColor(ToColor(t.background));
            rt->FillRectangle(D2D1::RectF(0.f, 0.f, w, h), brush);
        }

        if (r.kind == Kind::Separator)
        {
            //A 1 px line on a whole pixel
            const float y = std::floor(h / 2.f / px) * px;
            brush->SetColor(ToColor(t.overlay, t.separator_alpha));
            rt->FillRectangle(D2D1::RectF(INSET + 8.f, y, w - INSET - 8.f, y + px), brush);
            return;
        }
        if (r.kind == Kind::Header)
        {
            const float logo_left = INSET + 8.f;
            DrawLogo(rt, brush, logo_left + LOGO_SIZE / 2.f, h / 2.f, t);
            const float text_left = logo_left + LOGO_SIZE + PAD;
            const float text_width = w - text_left - PAD - INSET;
            const float block = 20.f + 16.f;
            const float top = (h - block) / 2.f;
            ComPtr<IDWriteTextLayout> title = MakeLayout(r.text, TEXT_SIZE, true, false, text_width, 20.f);
            ComPtr<IDWriteTextLayout> sub = MakeLayout(r.secondary, SECONDARY_SIZE, false, false, text_width, 16.f);
            brush->SetColor(ToColor(t.text));
            if (title != nullptr)
                rt->DrawTextLayout(D2D1::Point2F(text_left, top), title.Get(), brush);
            brush->SetColor(ToColor(t.secondary));
            //The live summary's parts in the colours of their taskbar rings: CPU / GPU / RAM in the device colours,
            //"▼ 377 KB/s" / "▲ 21.0 KB/s" in the speed ring's download / upload colours (text-safe on this surface)
            std::vector<ComPtr<ID2D1SolidColorBrush>> part_brushes;
            if (sub != nullptr && !t.high_contrast)
            {
                const std::wstring& s = r.secondary;
                const std::wstring separator = L" \x00B7 ";
                size_t start = 0;
                while (start < s.size())
                {
                    size_t end = s.find(separator, start);
                    if (end == std::wstring::npos)
                        end = s.size();
                    const std::wstring part = s.substr(start, end - start);
                    COLORREF color{};
                    bool colored = true;
                    if (part.rfind(L"CPU ", 0) == 0)
                        color = DetailFly::DeviceColor(DetailDevice::CPU, t.light);
                    else if (part.rfind(L"GPU ", 0) == 0)
                        color = DetailFly::DeviceColor(DetailDevice::GPU, t.light);
                    else if (part.rfind(L"RAM ", 0) == 0)
                        color = DetailFly::DeviceColor(DetailDevice::RAM, t.light);
                    else if (!part.empty() && (part[0] == L'\x2193' || part[0] == L'\x25BC'))
                        color = DetailFly::NetColor(false, t.light);
                    else if (!part.empty() && (part[0] == L'\x2191' || part[0] == L'\x25B2'))
                        color = DetailFly::NetColor(true, t.light);
                    else
                        colored = false;
                    if (colored)
                    {
                        color = CTaskBarModernLayout::ReadableColor(color, t.light, CTaskBarModernLayout::TEXT_CONTRAST);
                        ComPtr<ID2D1SolidColorBrush> part_brush{};
                        if (SUCCEEDED(rt->CreateSolidColorBrush(ToColor(color), &part_brush)))
                        {
                            sub->SetDrawingEffect(part_brush.Get(), DWRITE_TEXT_RANGE{ static_cast<UINT32>(start), static_cast<UINT32>(part.size()) });
                            part_brushes.push_back(part_brush);
                        }
                    }
                    start = end + separator.size();
                }
            }
            if (sub != nullptr)
                rt->DrawTextLayout(D2D1::Point2F(text_left, top + 20.f), sub.Get(), brush);
            return;
        }

        //The hover pill (high contrast: the system highlight)
        const D2D1_RECT_F pill = D2D1::RectF(INSET, 1.f, w - INSET, h - 1.f);
        //SaaS: Exit is the one destructive item, in the danger red (its hover pill a soft red)
        const bool danger = (r.glyph == G_EXIT) && !t.high_contrast && !s.disabled;
        const COLORREF danger_color = t.light ? RGB(0xDC, 0x26, 0x26) : RGB(0xF8, 0x71, 0x71);
        if (s.hot)
        {
            if (t.high_contrast)
                FillRounded(rt, brush, pill, RADIUS, ToColor(t.hot_background));
            else if (danger)
                FillRounded(rt, brush, pill, RADIUS, ToColor(danger_color, 0.12f));
            else
                FillRounded(rt, brush, pill, RADIUS, ToColor(t.overlay, t.hover_alpha));
        }
        const bool hc_hot = t.high_contrast && s.hot;
        //A switch row: the last device that stays on is locked, not greyed (it reads as on, the switch is dimmed)
        const bool locked = r.toggle && s.disabled && s.checked;
        const bool off_toggle = r.toggle && !s.checked;
        const COLORREF text_color = (s.disabled && !locked) ? t.disabled : (hc_hot ? t.hot_text : (danger ? danger_color : t.text));
        const COLORREF secondary_color = (s.disabled && !locked) ? t.disabled : (hc_hot ? t.hot_text : t.secondary);
        const COLORREF accent_color = s.disabled ? t.disabled : (hc_hot ? t.hot_text : t.accent);

        const float icon_left = INSET + PAD;
        const D2D1_RECT_F icon_box = D2D1::RectF(icon_left, 0.f, icon_left + ICON_COLUMN, h);
        const float right = w - INSET - PAD;
        const D2D1_RECT_F right_box = D2D1::RectF(right - RIGHT_COLUMN, 0.f, right, h);
        const bool glyph = HasGlyph(r.glyph);
        //Colour icons except for disabled items and in high contrast (there the glyph in the system colours)
        //SaaS: monochrome line icons (the glyph); the colour icon only for an item without a glyph
        const bool color_icon = r.icon >= 0 && !HasGlyph(r.glyph) && !(s.disabled && !locked) && !off_toggle && !t.high_contrast && DrawColorIcon(rt, r.icon, icon_box, px);
        const bool has_icon = color_icon || glyph || r.bitmap != nullptr;

        if (color_icon)
        {
        }
        else if (glyph)
        {
            //Device items: the glyph in the device's colour (its ring colour everywhere in CheckIT), text-safe on this surface
            COLORREF color = (r.role != ROLE_NONE && !t.high_contrast)
                ? CTaskBarModernLayout::ReadableColor(RoleColor(r.role, t.light), t.light, CTaskBarModernLayout::TEXT_CONTRAST)
                : (danger ? danger_color : (s.hot ? t.text : t.secondary));      //muted, brightening on hover
            if (off_toggle && !t.high_contrast)
                color = s.hot ? t.secondary : t.disabled;                         //an off device: its icon fades
            if (s.disabled && !locked)
                color = t.disabled;
            else if (hc_hot)
                color = t.hot_text;
            DrawGlyph(rt, brush, r.glyph, GLYPH_SIZE, icon_box, ToColor(color));
        }
        else if (r.bitmap != nullptr && draw_bitmap_at != nullptr && bitmap_box != nullptr)
        {
            *draw_bitmap_at = true;
            *bitmap_box = icon_box;
        }

        //Switch rows: an on / off switch in the right column (on: accent track, white knob right; off: outlined, knob left)
        if (r.toggle && !t.high_contrast)
        {
            const float sx = right - SWITCH_W, sy = (h - SWITCH_H) / 2.f, rad = SWITCH_H / 2.f;
            const D2D1_RECT_F track = D2D1::RectF(sx, sy, sx + SWITCH_W, sy + SWITCH_H);
            const float alpha = 1.f;     //locked reads as plainly on (it just cannot be switched off)
            if (s.checked)
            {
                FillRounded(rt, brush, track, rad, ToColor(t.accent, alpha));
                brush->SetColor(D2D1::ColorF(1.f, 1.f, 1.f, alpha));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + SWITCH_W - rad, sy + rad), rad - 3.f, rad - 3.f), brush);
            }
            else
            {
                FillRounded(rt, brush, track, rad, ToColor(t.overlay, t.light ? 0.06f : 0.08f));
                brush->SetColor(ToColor(t.overlay, s.hot ? 0.45f : 0.3f));
                rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(track.left + 0.5f, track.top + 0.5f, track.right - 0.5f, track.bottom - 0.5f), rad - 0.5f, rad - 0.5f), brush, 1.f);
                brush->SetColor(ToColor(t.overlay, s.hot ? 0.75f : 0.55f));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(sx + rad, sy + rad), rad - 4.f, rad - 4.f), brush);
            }
        }
        //Check: in the icon column, or in the right column when the item has an icon
        else if (s.checked)
        {
            const D2D1_RECT_F box = has_icon ? right_box : icon_box;
            if (r.radio)
            {
                const float cx = (box.left + box.right) / 2.f;
                brush->SetColor(ToColor(accent_color));
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, h / 2.f), 3.5f, 3.5f), brush);
            }
            else if (HasGlyph(G_CHECK))
                DrawGlyph(rt, brush, G_CHECK, CHECK_SIZE, box, ToColor(accent_color));
            else
                DrawVectorCheck(rt, brush, box, ToColor(accent_color));
        }
        if (r.popup && !(s.checked && has_icon))
        {
            if (HasGlyph(G_CHEVRON))
                DrawGlyph(rt, brush, G_CHEVRON, CHEVRON_SIZE, right_box, ToColor(secondary_color));
            else
                DrawVectorChevron(rt, brush, right_box, ToColor(secondary_color));
        }

        //Secondary text, right aligned before the right column
        const float text_left = icon_left + ICON_COLUMN + ICON_GAP;
        float text_right = right - (r.toggle ? SWITCH_W + 12.f : RIGHT_COLUMN) - RIGHT_GAP;
        if (!r.secondary.empty())
        {
            const float sec_width = (std::min)(TextWidth(r.secondary, SECONDARY_SIZE, false), SECONDARY_MAX);
            const float sec_left = (std::max)(text_left + 48.f, text_right - sec_width);
            ComPtr<IDWriteTextLayout> sec = MakeLayout(r.secondary, SECONDARY_SIZE, false, false, text_right - sec_left, h, DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (sec != nullptr && !t.high_contrast)
            {
                //SaaS: the current value sits in a small badge
                const float bh = 20.f;
                FillRounded(rt, brush, D2D1::RectF(sec_left - 8.f, (h - bh) / 2.f, text_right + 8.f, (h + bh) / 2.f), 6.f, ToColor(t.overlay, t.light ? 0.05f : 0.07f));
            }
            if (sec != nullptr)
            {
                brush->SetColor(ToColor(secondary_color));
                rt->DrawTextLayout(D2D1::Point2F(sec_left, 0.f), sec.Get(), brush);
            }
            text_right = sec_left - 24.f;
        }
        ComPtr<IDWriteTextLayout> text = MakeLayout(r.text, TEXT_SIZE, s.is_default, false, text_right - text_left, h);
        if (text != nullptr)
        {
            //SaaS: no underlined access keys (they still work from the keyboard)
            brush->SetColor(ToColor(text_color));
            rt->DrawTextLayout(D2D1::Point2F(text_left, 0.f), text.Get(), brush);
        }
    }

    /////////////////////////////////////////////////////////////////////////
    // The DC render target of the live menus

    ComPtr<ID2D1DCRenderTarget> g_dc_target;
    ComPtr<ID2D1SolidColorBrush> g_dc_brush;

    bool EnsureDcTarget()
    {
        if (g_dc_target != nullptr)
            return true;
        if (!CD2D1Support::CheckSupport())
            return false;
        try
        {
            const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.f, 96.f);
            if (FAILED(CD2D1Support::GetFactory()->CreateDCRenderTarget(&properties, &g_dc_target)))
                return false;
            if (FAILED(g_dc_target->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &g_dc_brush)))
            {
                g_dc_target.Reset();
                return false;
            }
        }
        catch (...)
        {
            g_dc_target.Reset();
            return false;
        }
        return true;
    }

    bool FluentAvailable()
    {
        return g_settings.fluent && GetFonts().ok && CD2D1Support::CheckSupport();
    }

    Record* FindRecord(ULONG_PTR data)
    {
        const void* pointer = reinterpret_cast<const void*>(data);
        if (pointer == nullptr || g_live.find(pointer) == g_live.end())
            return nullptr;
        return reinterpret_cast<Record*>(data);
    }

    bool IsRealBitmap(HBITMAP bitmap)
    {
        const ULONG_PTR value = reinterpret_cast<ULONG_PTR>(bitmap);
        return bitmap != nullptr && value > 16 && bitmap != HBMMENU_CALLBACK;
    }

    void DrawBitmap(HDC hdc, HBITMAP bitmap, const RECT& box)
    {
        BITMAP info{};
        if (::GetObject(bitmap, sizeof(info), &info) == 0)
            return;
        HDC mem = ::CreateCompatibleDC(hdc);
        HGDIOBJ old = ::SelectObject(mem, bitmap);
        const int x = (box.left + box.right - info.bmWidth) / 2;
        const int y = (box.top + box.bottom - info.bmHeight) / 2;
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        ::AlphaBlend(hdc, x, y, info.bmWidth, info.bmHeight, mem, 0, 0, info.bmWidth, info.bmHeight, blend);
        ::SelectObject(mem, old);
        ::DeleteDC(mem);
    }

    /////////////////////////////////////////////////////////////////////////
    // Live values

    struct Addresses
    {
        std::wstring ipv4, ipv6, mac;
    };

    Addresses LookupAddresses()
    {
        Addresses result;
        if (g_test_values)
        {
            result.ipv4 = L"192.168.0.20";
            result.ipv6 = L"fd00:1a2b::5e6f:7a8b";
            result.mac = L"D8-43-AE-12-34-56";
            return result;
        }
        NET_LUID luid{};
        CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
        if (dlg != nullptr)
            luid = dlg->GetMonitoredLuid();
        if (luid.Value == 0)
        {
            //All connections (or none found): the adapter of the default route. A route table lookup, nothing is sent.
            sockaddr_in destination{};
            destination.sin_family = AF_INET;
            destination.sin_addr.s_addr = htonl(0x08080808);
            DWORD index{};
            if (::GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination), &index) == NO_ERROR)
                ::ConvertInterfaceIndexToLuid(index, &luid);
        }
        if (luid.Value == 0)
            return result;
        ULONG size = 16 * 1024;
        std::vector<BYTE> buffer;
        ULONG rtn = ERROR_BUFFER_OVERFLOW;
        for (int attempt = 0; attempt < 3 && rtn == ERROR_BUFFER_OVERFLOW; attempt++)
        {
            buffer.resize(size);
            rtn = ::GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME,
                nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
        }
        if (rtn != NO_ERROR)
            return result;
        for (auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()); adapter != nullptr; adapter = adapter->Next)
        {
            if (adapter->Luid.Value != luid.Value)
                continue;
            for (ULONG i = 0; i < adapter->PhysicalAddressLength; i++)
            {
                wchar_t part[4]{};
                swprintf_s(part, L"%02X", adapter->PhysicalAddress[i]);
                if (i > 0)
                    result.mac += L'-';
                result.mac += part;
            }
            std::wstring ipv4_apipa, ipv6_temporary;
            for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next)
            {
                const sockaddr* address = unicast->Address.lpSockaddr;
                wchar_t text[INET6_ADDRSTRLEN]{};
                if (address->sa_family == AF_INET)
                {
                    const auto* v4 = reinterpret_cast<const sockaddr_in*>(address);
                    if (::InetNtopW(AF_INET, &v4->sin_addr, text, INET6_ADDRSTRLEN) == nullptr)
                        continue;
                    const bool apipa = (v4->sin_addr.S_un.S_un_b.s_b1 == 169 && v4->sin_addr.S_un.S_un_b.s_b2 == 254);
                    if (apipa)
                    {
                        if (ipv4_apipa.empty())
                            ipv4_apipa = text;
                    }
                    else if (result.ipv4.empty())
                        result.ipv4 = text;
                }
                else if (address->sa_family == AF_INET6)
                {
                    const auto* v6 = reinterpret_cast<const sockaddr_in6*>(address);
                    if (IN6_IS_ADDR_LINKLOCAL(&v6->sin6_addr) || IN6_IS_ADDR_LOOPBACK(&v6->sin6_addr))
                        continue;
                    if (::InetNtopW(AF_INET6, &v6->sin6_addr, text, INET6_ADDRSTRLEN) == nullptr)
                        continue;
                    //The stable address rather than a temporary (privacy) one
                    if (unicast->SuffixOrigin == IpSuffixOriginRandom)
                    {
                        if (ipv6_temporary.empty())
                            ipv6_temporary = text;
                    }
                    else if (result.ipv6.empty())
                        result.ipv6 = text;
                }
            }
            if (result.ipv4.empty())
                result.ipv4 = ipv4_apipa;
            if (result.ipv6.empty())
                result.ipv6 = ipv6_temporary;
            break;
        }
        return result;
    }

    int FirstFanGroup()
    {
        CRingEngine& engine = CRingEngine::Instance();
        const int count = engine.GetGroupCount();
        for (int i = 0; i < count; i++)
        {
            RingGroupConfig group;
            if (engine.GetGroup(i, group) && group.kind == RingKind::FAN && group.enabled)
                return i;
        }
        return -1;
    }

    std::wstring Percent(int value)
    {
        return value >= 0 ? DetailFormat::Fmt(L"%d%%", value) : std::wstring();
    }

    std::wstring WithTemperature(std::wstring text, float celsius)
    {
        if (celsius > 0.f)
            text += (text.empty() ? L"" : L" · ") + DetailFormat::Temperature(celsius);
        return text;
    }

    struct LiveValues
    {
        std::wstring summary;
        std::wstring cpu, gpu, ram, board, net, fan;
        int fan_group{ -1 };
        std::wstring connection, style, mode, opacity, logging, today;
        std::wstring auto_adapter;      // in automatic mode: the adapter it picked (secondary text of "Automatic")
        bool logging_on{};
        Addresses addresses;
    };

    std::wstring StyleName(int style)
    {
        switch (style)
        {
        case TASKBAR_STYLE_TILES: return MenuText(L"TXT_CM_STYLE_TILES", L"&Tiles");
        case TASKBAR_STYLE_RINGS: return MenuText(L"TXT_CM_STYLE_RINGS", L"&Rings");
        case TASKBAR_STYLE_CAPSULE: return MenuText(L"TXT_CM_STYLE_CAPSULE", L"C&apsule");
        case TASKBAR_STYLE_BARS: return MenuText(L"TXT_CM_STYLE_BARS", L"&Bars");
        case TASKBAR_STYLE_SPARKLINE: return MenuText(L"TXT_CM_STYLE_SPARKLINE", L"&Sparkline");
        case TASKBAR_STYLE_MINIMAL: return MenuText(L"TXT_CM_STYLE_MINIMAL", L"&Minimal");
        case TASKBAR_STYLE_GAUGE: return MenuText(L"TXT_CM_STYLE_GAUGE", L"&Gauge");
        case TASKBAR_STYLE_METER: return MenuText(L"TXT_CM_STYLE_METER", L"M&eter");
        case TASKBAR_STYLE_COLUMNS: return MenuText(L"TXT_CM_STYLE_COLUMNS", L"Col&umns");
        default: return MenuText(L"TXT_CM_STYLE_CLASSIC", L"&Classic");
        }
    }

    std::wstring TodayUsageText(bool long_form)
    {
        const unsigned long long up = g_test_values ? 1288490188ull : theApp.m_today_up_traffic;
        const unsigned long long down = g_test_values ? 5690831667ull : theApp.m_today_down_traffic;
        if (!long_form)
            return DetailFormat::Bytes(up + down);
        return MenuText(L"TXT_CM_TODAY_REPORT", L"Today's usage") + L" (" + DetailFormat::NowText().substr(0, 10) + L"): "
            + DetailFormat::Bytes(up + down) + L" (\x2191 " + DetailFormat::Bytes(up) + L", \x2193 " + DetailFormat::Bytes(down) + L")";
    }

    LiveValues GatherValues(bool with_addresses)
    {
        LiveValues v;
        int cpu = theApp.m_cpu_usage, gpu = theApp.m_gpu_usage, ram = theApp.m_memory_usage;
        float cpu_temp = theApp.m_cpu_temperature, gpu_temp = theApp.m_gpu_temperature, board_temp = theApp.m_main_board_temperature;
        unsigned long long down = theApp.m_in_speed, up = theApp.m_out_speed;
        if (g_test_values)
        {
            cpu = 12, gpu = 3, ram = 41, cpu_temp = 52.f, gpu_temp = 36.f, board_temp = 44.f, down = 386048, up = 21504;
#ifdef WITHOUT_TEMPERATURE
            cpu_temp = gpu_temp = board_temp = -1.f;    //the lite build reads no temperatures
#endif
        }
        if (g_settings.show_values)
        {
            std::wstring summary;
            auto add = [&](const std::wstring& part)
            {
                if (!part.empty())
                    summary += (summary.empty() ? L"" : L" \x00B7 ") + part;
            };
            if (cpu >= 0)
                add(L"CPU " + Percent(cpu));
            if (gpu >= 0)
                add(L"GPU " + Percent(gpu));
            if (ram >= 0)
                add(L"RAM " + Percent(ram));
            add(L"\x25BC " + DetailFormat::Speed(down));
            add(L"\x25B2 " + DetailFormat::Speed(up));
            v.summary = summary;
            v.cpu = WithTemperature(Percent(cpu), cpu_temp);
            v.gpu = WithTemperature(Percent(gpu), gpu_temp);
            v.ram = Percent(ram);
            v.board = board_temp > 0.f ? DetailFormat::Temperature(board_temp) : std::wstring();
            v.net = L"\x25BC " + DetailFormat::Speed(down);
        }
        else
        {
            v.summary = MenuText(L"TXT_CM_TAGLINE", L"Hardware and network monitor");
        }
        v.fan_group = g_test_values ? 0 : FirstFanGroup();
        if (g_settings.show_values && v.fan_group >= 0)
        {
            RingGroupValue value;
            if (g_test_values)
                v.fan = DetailFormat::Rpm(1040.f);
            else if (CRingEngine::Instance().GetGroupValue(v.fan_group, value) && value.valid)
                v.fan = value.type == RingSensorKind::Fan ? DetailFormat::Rpm(value.value) : value.number + L" " + value.unit;
        }

        //Connection: Automatic / All / the adapter
        if (theApp.m_cfg_data.m_select_all)
            v.connection = MenuText(L"TXT_CM_ALL_SHORT", L"All");
        else if (theApp.m_cfg_data.m_auto_select)
        {
            v.connection = MenuText(L"TXT_CM_AUTOMATIC_SHORT", L"Automatic");
            v.auto_adapter = g_test_values ? std::wstring(L"Realtek Gaming 5GbE Family Controller")
                : std::wstring(CCommon::StrToUnicode(theApp.m_cfg_data.m_connection_name.c_str()).c_str());
        }
        else
            v.connection = g_test_values ? std::wstring(L"Realtek Gaming 5GbE Family Controller")
                : std::wstring(CCommon::StrToUnicode(theApp.m_cfg_data.m_connection_name.c_str()).c_str());
        int mnemonic{};
        v.style = StripMnemonic(StyleName(theApp.m_taskbar_data.taskbar_style), mnemonic);
        v.mode = theApp.m_taskbar_data.laptop_mode
            ? MenuText(L"TXT_CM_MODE_LAPTOP_SHORT", L"Laptop")
            : MenuText(L"TXT_CM_MODE_DESKTOP_SHORT", L"Desktop");
        v.opacity = std::to_wstring(theApp.m_cfg_data.m_transparency) + L"%";
        v.logging_on = CReadingsLogger::Instance().IsEnabled();
        v.logging = v.logging_on ? MenuText(L"TXT_CM_ON", L"On") : MenuText(L"TXT_CM_OFF", L"Off");
        v.today = TodayUsageText(false);
        if (with_addresses)
            v.addresses = LookupAddresses();
        return v;
    }

    /////////////////////////////////////////////////////////////////////////
    // Building

    struct Builder
    {
        HMENU menu;

        void Item(UINT id, const wchar_t* key, const wchar_t* english, wchar_t glyph = 0, int role = ROLE_NONE)
        {
            Spec spec;
            spec.glyph = glyph;
            spec.icon = IconFor(id, glyph, role);
            spec.role = role;
            spec.text = MenuText(key, english);
            ::AppendMenuW(menu, MF_STRING, id, spec.text.c_str());
            g_command_specs[id] = spec;
        }
        void Separator()
        {
            ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        HMENU Sub(Popup popup, const wchar_t* key, const wchar_t* english, wchar_t glyph)
        {
            HMENU sub = ::CreatePopupMenu();
            Spec spec;
            spec.glyph = glyph;
            spec.icon = IconFor(0, glyph, ROLE_NONE);
            spec.popup = popup;
            spec.text = MenuText(key, english);
            ::AppendMenuW(menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(sub), spec.text.c_str());
            g_popup_specs[sub] = spec;
            return sub;
        }
    };

    void AddFanItem(HMENU details)
    {
        Builder b{ details };
        b.Item(ID_CM_DETAILS_FAN, L"TXT_CM_FANS", L"&Fans", G_FAN, ROLE_FAN);
    }

    // The secondary text of an item for this menu opening; false: the item has no live text
    bool LiveSecondary(UINT id, Popup popup, const LiveValues& v, std::wstring& secondary, std::wstring* text, bool& enabled)
    {
        enabled = true;
        switch (popup)
        {
        case Popup::Connection: secondary = v.connection; return true;
        case Popup::Style: secondary = v.style; return true;
        case Popup::Mode: secondary = v.mode; return true;
        case Popup::Opacity: secondary = v.opacity; return true;
        case Popup::Logging: secondary = v.logging; return true;
        default: break;
        }
        if (popup != Popup::None)
            return false;
        switch (id)
        {
        case ID_CM_DETAILS_CPU:
        case ID_CM_LAPTOP_CPU: secondary = v.cpu; return true;
        case ID_CM_DETAILS_GPU:
        case ID_CM_LAPTOP_GPU: secondary = v.gpu; return true;
        case ID_CM_DETAILS_RAM:
        case ID_CM_LAPTOP_RAM: secondary = v.ram; return true;
        case ID_CM_DETAILS_BOARD:
        case ID_CM_LAPTOP_BOARD: secondary = v.board; return true;
        case ID_CM_DETAILS_NET:
        case ID_CM_LAPTOP_NET: secondary = v.net; return true;
        case ID_CM_DETAILS_FAN: secondary = v.fan; return true;
        case ID_CM_COPY_IPV4: secondary = v.addresses.ipv4; enabled = !secondary.empty(); return true;
        case ID_CM_COPY_IPV6: secondary = v.addresses.ipv6; enabled = !secondary.empty(); return true;
        case ID_CM_COPY_MAC: secondary = v.addresses.mac; enabled = !secondary.empty(); return true;
        case ID_CM_COPY_TODAY: secondary = v.today; return true;
        case ID_SELETE_CONNECTION: secondary = v.auto_adapter; return true;
        case ID_CM_COPY_INCLUDE_IDS: secondary.clear(); return true;
        case ID_CM_LOG_TOGGLE:
            if (text != nullptr)
                *text = v.logging_on ? MenuText(L"TXT_CM_LOG_STOP", L"&Stop logging") : MenuText(L"TXT_CM_LOG_START", L"&Start logging");
            secondary.clear();
            return true;
        default: return false;
        }
    }

    // Records (and, live, the owner-draw type and the live texts) for every item of `menu` and its submenus
    void Walk(HMENU menu, std::deque<Record>& pool, const LiveValues* values, bool owner_draw, bool root, bool apply)
    {
        const int count = ::GetMenuItemCount(menu);
        for (int i = 0; i < count; i++)
        {
            wchar_t buffer[512]{};
            MENUITEMINFOW mii{ sizeof(mii) };
            mii.fMask = MIIM_FTYPE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_STATE;
            mii.dwTypeData = buffer;
            mii.cch = _countof(buffer);
            if (!::GetMenuItemInfoW(menu, i, TRUE, &mii))
                continue;
            Record r;
            const bool separator = (mii.fType & MFT_SEPARATOR) != 0;
            const Spec* spec = nullptr;
            Popup popup = Popup::None;
            if (mii.hSubMenu != nullptr)
            {
                auto it = g_popup_specs.find(mii.hSubMenu);
                if (it != g_popup_specs.end())
                    spec = &it->second, popup = it->second.popup;
            }
            else if (!separator)
            {
                auto it = g_command_specs.find(mii.wID);
                if (it != g_command_specs.end())
                    spec = &it->second;
            }
            std::wstring full = buffer;
            if (values != nullptr && spec != nullptr)
            {
                std::wstring secondary, text = spec->text;
                bool enabled = true;
                if (LiveSecondary(mii.wID, popup, *values, secondary, &text, enabled))
                {
                    full = secondary.empty() ? text : text + L"\t" + secondary;
                    if (apply)
                    {
                        MENUITEMINFOW set{ sizeof(set) };
                        set.fMask = MIIM_STRING;
                        set.dwTypeData = const_cast<wchar_t*>(full.c_str());
                        ::SetMenuItemInfoW(menu, i, TRUE, &set);
                        if (mii.hSubMenu == nullptr)
                            ::EnableMenuItem(menu, i, MF_BYPOSITION | (enabled ? MF_ENABLED : MF_GRAYED));
                    }
                }
            }
            if (separator)
            {
                r.kind = (root && i == 0) ? Kind::Header : Kind::Separator;
                if (r.kind == Kind::Header)
                {
                    r.text = g_header_title;
                    r.secondary = g_header_subtitle;
                }
            }
            else
            {
                const size_t tab = full.find(L'\t');
                r.text = StripMnemonic(full.substr(0, tab), r.mnemonic);
                if (tab != std::wstring::npos)
                    r.secondary = full.substr(tab + 1);
            }
            if (spec != nullptr)
            {
                r.glyph = spec->glyph;
                r.icon = spec->icon;
                r.role = spec->role;
            }
            r.popup = (mii.hSubMenu != nullptr);
            r.radio = (mii.fType & MFT_RADIOCHECK) != 0;
            r.toggle = IsToggleId(mii.wID);
            r.min_width = root ? ROOT_MIN_WIDTH : SUB_MIN_WIDTH;
            if (IsRealBitmap(mii.hbmpItem))
                r.bitmap = mii.hbmpItem;
            pool.push_back(r);
            Record& record = pool.back();
            record.msaa_text = (r.kind == Kind::Header) ? (r.text + L", " + r.secondary) : full;
            record.msaa.dwMSAASignature = MSAA_MENU_SIG;
            record.msaa.cchWText = static_cast<DWORD>(record.msaa_text.size());
            record.msaa.pszWText = &record.msaa_text[0];
            if (apply)
            {
                MENUITEMINFOW set{ sizeof(set) };
                set.fMask = MIIM_FTYPE | MIIM_DATA;
                set.fType = owner_draw ? (mii.fType | MFT_OWNERDRAW) : (mii.fType & ~static_cast<UINT>(MFT_OWNERDRAW));
                set.dwItemData = owner_draw ? reinterpret_cast<ULONG_PTR>(&record) : 0;
                ::SetMenuItemInfoW(menu, i, TRUE, &set);
            }
            if (mii.hSubMenu != nullptr)
                Walk(mii.hSubMenu, pool, values, owner_draw, false, apply);
        }
    }

    HBRUSH MenuBrush(const Theme& theme)
    {
        static HBRUSH brushes[2]{};
        static COLORREF colors[2]{};
        const int index = theme.light ? 1 : 0;
        if (brushes[index] == nullptr || colors[index] != theme.background)
        {
            if (brushes[index] != nullptr)
                ::DeleteObject(brushes[index]);
            brushes[index] = ::CreateSolidBrush(theme.background);
            colors[index] = theme.background;
        }
        return brushes[index];
    }

    /////////////////////////////////////////////////////////////////////////
    // Commands

    // Details: open the flyout of `device` from the menu that was just closed
    void OpenDetails(DetailDevice device)
    {
        int group = -1;
        if (device == DetailDevice::FAN)
        {
            group = FirstFanGroup();
            if (group < 0)
                return;
        }
        CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
        CTaskBarDlg* taskbar = dlg != nullptr ? dlg->GetTaskbarWindow() : nullptr;
        const bool taskbar_shown = taskbar != nullptr && ::IsWindow(taskbar->GetSafeHwnd()) && ::IsWindowVisible(taskbar->GetSafeHwnd());
        switch (g_source)
        {
        case CheckitMenuSource::Taskbar:
            if (taskbar_shown)
                taskbar->OpenDetailsFromMenu(device, group, g_point);
            return;
        case CheckitMenuSource::Main:
            if (dlg != nullptr && ::IsWindowVisible(dlg->GetSafeHwnd()))
            {
                //Next to the floating window, centred where it was right-clicked
                CDetailFlyout::Open(device, dlg->GetSafeHwnd(), g_point, group);
                return;
            }
            break;
        default:
            break;
        }
        //Notification area icon (or the floating window is hidden): at the taskbar widget's ring, else at the icon
        if (taskbar_shown)
        {
            taskbar->OpenDetailsFromMenu(device, group, g_point);
            return;
        }
        HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr);
        if (tray != nullptr)
            CDetailFlyout::Open(device, tray, g_point, group);
    }

    HWND DialogOwner(HWND owner)
    {
        //The taskbar window is a child of the taskbar: dialogs belong to the main window
        if (theApp.m_pMainWnd != nullptr && ::IsWindow(theApp.m_pMainWnd->GetSafeHwnd()))
            return theApp.m_pMainWnd->GetSafeHwnd();
        return owner;
    }

    /////////////////////////////////////////////////////////////////////////
    // Render test

    struct TestItem
    {
        Record record;
        PaintState state;
        float top{}, height{};
        HMENU sub{};
    };

    void CollectForTest(HMENU menu, bool root, std::vector<TestItem>& items, bool cues)
    {
        //Records from the menu as it stands after Prepare (no live changes)
        const int count = ::GetMenuItemCount(menu);
        for (int i = 0; i < count; i++)
        {
            wchar_t buffer[512]{};
            MENUITEMINFOW mii{ sizeof(mii) };
            mii.fMask = MIIM_FTYPE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING | MIIM_BITMAP | MIIM_STATE | MIIM_DATA;
            mii.dwTypeData = buffer;
            mii.cch = _countof(buffer);
            if (!::GetMenuItemInfoW(menu, i, TRUE, &mii))
                continue;
            TestItem item;
            Record* live = FindRecord(mii.dwItemData);
            if (live != nullptr)
                item.record = *live;
            else
            {
                item.record.kind = (mii.fType & MFT_SEPARATOR) ? Kind::Separator : Kind::Item;
                std::wstring full = buffer;
                const size_t tab = full.find(L'\t');
                item.record.text = StripMnemonic(full.substr(0, tab), item.record.mnemonic);
                if (tab != std::wstring::npos)
                    item.record.secondary = full.substr(tab + 1);
                item.record.popup = mii.hSubMenu != nullptr;
                item.record.radio = (mii.fType & MFT_RADIOCHECK) != 0;
            }
            item.record.toggle = IsToggleId(mii.wID);
            item.record.min_width = root ? ROOT_MIN_WIDTH : SUB_MIN_WIDTH;
            item.state.disabled = (mii.fState & MFS_DISABLED) != 0;
            item.state.checked = (mii.fState & MFS_CHECKED) != 0;
            item.state.is_default = (mii.fState & MFS_DEFAULT) != 0;
            item.state.cues = cues;
            item.sub = mii.hSubMenu;
            items.push_back(item);
        }
    }

    // Draws one popup (frame and items) at (x, y) DIP; returns its size in DIP
    D2D1_SIZE_F DrawPopupForTest(ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brush, std::vector<TestItem>& items, float x, float y, int hover,
        const Theme& t, float px, bool measure_only)
    {
        float width = 0.f;
        float height = FRAME_PAD;
        for (auto& item : items)
        {
            //Item widths in whole pixels, as WM_MEASUREITEM gives them
            const float w = std::ceil(ItemWidth(item.record) / px) * px;
            width = (std::max)(width, w);
            item.top = height;
            item.height = std::ceil(ItemHeight(item.record) / px) * px;
            height += item.height;
        }
        height += FRAME_PAD;
        const float frame_w = width + 2.f * px;
        if (measure_only)
            return D2D1::SizeF(frame_w, height);
        //Shadow hint, frame, background
        const D2D1_RECT_F frame = D2D1::RectF(x, y, x + frame_w, y + height);
        FillRounded(rt, brush, D2D1::RectF(frame.left + 1.f, frame.top + 3.f, frame.right + 1.f, frame.bottom + 4.f), FRAME_RADIUS, D2D1::ColorF(0, 0, 0, t.light ? 0.10f : 0.35f));
        FillRounded(rt, brush, frame, FRAME_RADIUS, ToColor(t.background));
        brush->SetColor(ToColor(t.border));
        rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(frame.left + px / 2.f, frame.top + px / 2.f, frame.right - px / 2.f, frame.bottom - px / 2.f),
            FRAME_RADIUS, FRAME_RADIUS), brush, px);
        for (size_t i = 0; i < items.size(); i++)
        {
            TestItem& item = items[i];
            PaintState state = item.state;
            state.hot = (static_cast<int>(i) == hover);
            rt->SetTransform(D2D1::Matrix3x2F::Translation(x + px, y + item.top));
            PaintItem(rt, brush, item.record, width, item.height, px, state, t);
            rt->SetTransform(D2D1::Matrix3x2F::Identity());
        }
        return D2D1::SizeF(frame_w, height);
    }
}

/////////////////////////////////////////////////////////////////////////////
// CCheckitMenu

void CCheckitMenu::Build(CMenu& menu, CheckitMenuKind kind)
{
    menu.CreateMenu();
    HMENU popup = ::CreatePopupMenu();
    ::AppendMenuW(menu.GetSafeHmenu(), MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(popup), L"Menu");
    Builder b{ popup };

    //Header: an owner-drawn separator (never selectable, skipped by the keyboard)
    MENUITEMINFOW header{ sizeof(header) };
    header.fMask = MIIM_FTYPE | MIIM_ID;
    header.fType = MFT_SEPARATOR;
    header.wID = ID_CM_HEADER;
    ::InsertMenuItemW(popup, 0, TRUE, &header);
    b.Separator();

    HMENU details = b.Sub(Popup::Details, L"TXT_CM_DETAILS", L"&Details", G_DETAILS);
    {
        Builder d{ details };
        d.Item(ID_CM_DETAILS_CPU, L"TXT_CM_CPU", L"&CPU", G_CPU, ROLE_CPU);
        d.Item(ID_CM_DETAILS_GPU, L"TXT_CM_GPU", L"&GPU", G_GPU, ROLE_GPU);
        d.Item(ID_CM_DETAILS_RAM, L"TXT_CM_MEMORY", L"&Memory", G_RAM, ROLE_RAM);
        d.Item(ID_CM_DETAILS_BOARD, L"TXT_CM_MAINBOARD", L"Main&board", G_BOARD, ROLE_BOARD);
        d.Item(ID_CM_DETAILS_NET, L"TXT_CM_NETWORK", L"&Network", G_NET, ROLE_NET);
        AddFanItem(details);
        g_details_menus[popup] = details;
    }
    b.Item(ID_TRAFFIC_HISTORY, L"TXT_CM_NETWORK_USAGE", L"Network &usage\x2026", G_USAGE);
    HMENU copy = b.Sub(Popup::Copy, L"TXT_CM_COPY", L"&Copy", G_COPY);
    {
        Builder c{ copy };
        c.Item(ID_CM_COPY_IPV4, L"TXT_CM_COPY_IPV4", L"&IPv4 address", G_GLOBE);
        c.Item(ID_CM_COPY_IPV6, L"TXT_CM_COPY_IPV6", L"IPv&6 address", G_GLOBE);
        c.Item(ID_CM_COPY_MAC, L"TXT_CM_COPY_MAC", L"&MAC address", G_TAG);
        c.Separator();
        c.Item(ID_CM_COPY_TODAY, L"TXT_CM_COPY_TODAY", L"&Today's usage", G_USAGE);
        c.Item(ID_CM_COPY_ALL, L"TXT_CM_COPY_ALL", L"&All readings as text", G_DOCUMENT);
        c.Item(ID_CM_COPY_INCLUDE_IDS, L"TXT_CM_COPY_INCLUDE_IDS", L"Include &network identifiers in reports");
    }
    b.Separator();

    HMENU connection = b.Sub(Popup::Connection, L"TXT_CM_CONNECTION", L"C&onnection", G_CONNECTION);
    {
        Builder c{ connection };
        c.Item(ID_NETWORK_INFO, L"TXT_CM_CONNECTION_DETAILS", L"Connection &details\x2026", G_INFO);
        c.Separator();
        //CTrafficMonitorDlg::IniConnectionMenu appends the adapters and "Refresh list" after "All connections"
        c.Item(ID_SELETE_CONNECTION, L"TXT_CM_AUTOMATIC", L"&Automatic");
        c.Item(ID_SELECT_ALL_CONNECTION, L"TXT_CM_ALL_CONNECTIONS", L"A&ll connections");
        Spec refresh;
        refresh.glyph = G_REFRESH;
        refresh.icon = IconFor(ID_REFRESH_CONNECTION_LIST, G_REFRESH, ROLE_NONE);
        g_command_specs[ID_REFRESH_CONNECTION_LIST] = refresh;
    }
    HMENU style = b.Sub(Popup::Style, L"TXT_CM_TASKBAR_STYLE", L"Taskbar &style", G_STYLE);
    {
        Builder s{ style };
        s.Item(ID_TASKBAR_STYLE_CLASSIC, L"TXT_CM_STYLE_CLASSIC", L"&Classic");
        s.Item(ID_TASKBAR_STYLE_TILES, L"TXT_CM_STYLE_TILES", L"&Tiles");
        s.Item(ID_TASKBAR_STYLE_RINGS, L"TXT_CM_STYLE_RINGS", L"&Rings");
        s.Item(ID_TASKBAR_STYLE_CAPSULE, L"TXT_CM_STYLE_CAPSULE", L"C&apsule");
        s.Item(ID_TASKBAR_STYLE_BARS, L"TXT_CM_STYLE_BARS", L"&Bars");
        s.Item(ID_TASKBAR_STYLE_SPARKLINE, L"TXT_CM_STYLE_SPARKLINE", L"&Sparkline");
        s.Item(ID_TASKBAR_STYLE_MINIMAL, L"TXT_CM_STYLE_MINIMAL", L"&Minimal");
        s.Item(ID_TASKBAR_STYLE_GAUGE, L"TXT_CM_STYLE_GAUGE", L"&Gauge");
        s.Item(ID_TASKBAR_STYLE_METER, L"TXT_CM_STYLE_METER", L"M&eter");
        s.Item(ID_TASKBAR_STYLE_COLUMNS, L"TXT_CM_STYLE_COLUMNS", L"Col&umns");
        if (kind == CheckitMenuKind::Taskbar)
        {
            s.Separator();
            s.Item(ID_DISPLAY_SETTINGS, L"TXT_CM_DISPLAY_ITEMS", L"&Displayed items\x2026", G_ITEMS);
        }
    }
    HMENU mode = b.Sub(Popup::Mode, L"TXT_CM_TASKBAR_MODE", L"Taskbar &mode", G_ITEMS);
    {
        Builder m{ mode };
        m.Item(ID_CM_MODE_DESKTOP, L"TXT_CM_MODE_DESKTOP", L"&Desktop mode");
        m.Item(ID_CM_MODE_LAPTOP, L"TXT_CM_MODE_LAPTOP", L"&Laptop mode");
        m.Separator();
        m.Item(ID_CM_LAPTOP_CPU, L"TXT_CM_CPU", L"&CPU", G_CPU, ROLE_CPU);
        m.Item(ID_CM_LAPTOP_GPU, L"TXT_CM_GPU", L"&GPU", G_GPU, ROLE_GPU);
        m.Item(ID_CM_LAPTOP_RAM, L"TXT_CM_MEMORY", L"&Memory", G_RAM, ROLE_RAM);
        m.Item(ID_CM_LAPTOP_BOARD, L"TXT_CM_MAINBOARD", L"Main&board", G_BOARD, ROLE_BOARD);
        m.Item(ID_CM_LAPTOP_NET, L"TXT_CM_LAPTOP_NET", L"&Network speed", G_NET, ROLE_NET);
#ifndef WITHOUT_TEMPERATURE
        //Fans were only reachable through Settings > Readings (the ring is opt-in), so many never found them
        m.Item(ID_CM_LAPTOP_FAN, L"TXT_CM_FANS", L"&Fans", G_FAN, ROLE_FAN);
#endif
    }
    HMENU floating = b.Sub(Popup::Floating, L"TXT_CM_FLOATING", L"&Floating window", G_FLOATING);
    {
        Builder f{ floating };
        f.Item(ID_SHOW_MAIN_WND, L"TXT_CM_SHOW_FLOATING", L"&Show floating window");
        f.Item(ID_ALWAYS_ON_TOP, L"TXT_CM_ON_TOP", L"Always on &top");
        f.Item(ID_MOUSE_PENETRATE, L"TXT_CM_CLICK_THROUGH", L"&Click-through");
        f.Item(ID_LOCK_WINDOW_POS, L"TXT_CM_LOCK", L"&Lock position");
        f.Item(ID_SHOW_CPU_MEMORY, L"TXT_CM_MORE_INFO", L"Show CPU and &memory");
        f.Item(ID_ALOW_OUT_OF_BORDER, L"TXT_CM_OFF_SCREEN", L"Allow &off-screen");
        f.Separator();
        HMENU opacity = f.Sub(Popup::Opacity, L"TXT_CM_OPACITY", L"O&pacity", 0);
        {
            ::AppendMenuW(opacity, MF_STRING, ID_TRANSPARENCY_100, L"100%");
            ::AppendMenuW(opacity, MF_STRING, ID_TRANSPARENCY_80, L"80%");
            ::AppendMenuW(opacity, MF_STRING, ID_TRANSPARENCY_60, L"60%");
            ::AppendMenuW(opacity, MF_STRING, ID_TRANSPARENCY_40, L"40%");
        }
        f.Item(ID_CHANGE_SKIN, L"TXT_CM_SKIN", L"Change s&kin\x2026", G_SKIN);
        f.Item(ID_CHANGE_NOTIFY_ICON, L"TXT_CM_NOTIFY_ICON", L"&Notification area icon\x2026", G_NOTIFY);
    }
    b.Item(ID_SHOW_TASK_BAR_WND, L"TXT_CM_SHOW_TASKBAR", L"Show task&bar widget", G_TASKBAR);
    b.Separator();

    HMENU logging = b.Sub(Popup::Logging, L"TXT_CM_LOGGING", L"&Logging", G_LOGGING);
    {
        Builder l{ logging };
        l.Item(ID_CM_LOG_TOGGLE, L"TXT_CM_LOG_START", L"&Start logging", G_PLAY);
        l.Item(ID_CM_LOG_FOLDER, L"TXT_CM_LOG_FOLDER", L"&Open log folder", G_FOLDER);
        l.Separator();
        l.Item(ID_CM_LOG_SETTINGS, L"TXT_CM_LOG_SETTINGS", L"&Logging settings\x2026", G_SETTINGS);
    }
    HMENU tools = b.Sub(Popup::Tools, L"TXT_CM_TOOLS", L"&Tools", G_TOOLS);
    {
        Builder t{ tools };
        t.Item(ID_OPEN_TASK_MANAGER, L"TXT_CM_TASK_MANAGER", L"Task &Manager", G_TASK_MANAGER);
        //No "Plugins..." entry: CheckIT ships no plugins (the plugin loading code stays)
        t.Item(ID_ANNOUNCE_READINGS, L"TXT_CM_ANNOUNCE", L"&Announce readings", G_SPEAK);
        t.Separator();
        t.Item(ID_CM_IMPORT_TM, L"TXT_CM_IMPORT", L"&Import usage history\x2026", G_IMPORT);
    }
    b.Separator();

    b.Item(kind == CheckitMenuKind::Taskbar ? ID_OPTIONS2 : ID_OPTIONS, L"TXT_CM_SETTINGS", L"Settin&gs\x2026", G_SETTINGS);
    HMENU help = b.Sub(Popup::Help, L"TXT_CM_HELP_MENU", L"&Help", G_HELP);
    {
        Builder h{ help };
        h.Item(ID_HELP, L"TXT_CM_HELP", L"&User guide", G_HELP);
        h.Item(ID_APP_ABOUT, L"TXT_CM_ABOUT", L"&About CheckIT", G_INFO);
    }
    b.Item(ID_APP_EXIT, L"TXT_CM_EXIT", L"E&xit", G_EXIT);

    //The plugin popup (added by InitMenuResourse) and the plugin's own commands
    Spec plugin_options;
    plugin_options.glyph = G_SETTINGS;
    plugin_options.icon = IconFor(ID_PLUGIN_OPTIONS, G_SETTINGS, ROLE_NONE);
    g_command_specs[ID_PLUGIN_OPTIONS] = plugin_options;
    g_command_specs[ID_PLUGIN_OPTIONS_TASKBAR] = plugin_options;
    Spec plugin_detail;
    plugin_detail.glyph = G_INFO;
    plugin_detail.icon = IconFor(ID_PLUGIN_DETAIL, G_INFO, ROLE_NONE);
    g_command_specs[ID_PLUGIN_DETAIL] = plugin_detail;
    g_command_specs[ID_PLUGIN_DETAIL_TASKBAR] = plugin_detail;
}

CMenu* CCheckitMenu::GetConnectionMenu(CMenu& menu)
{
    std::function<HMENU(HMENU)> find = [&](HMENU parent) -> HMENU
    {
        const int count = ::GetMenuItemCount(parent);
        for (int i = 0; i < count; i++)
        {
            if (::GetMenuItemID(parent, i) == ID_SELETE_CONNECTION)
                return parent;
            HMENU sub = ::GetSubMenu(parent, i);
            if (sub != nullptr)
            {
                HMENU found = find(sub);
                if (found != nullptr)
                    return found;
            }
        }
        return nullptr;
    };
    HMENU found = menu.GetSafeHmenu() != nullptr ? find(menu.GetSafeHmenu()) : nullptr;
    return found != nullptr ? CMenu::FromHandle(found) : nullptr;
}

void CCheckitMenu::Prepare(CMenu* popup, CheckitMenuKind kind, CheckitMenuSource source, CPoint point)
{
    if (popup == nullptr || popup->GetSafeHmenu() == nullptr)
        return;
    HMENU root = popup->GetSafeHmenu();
    g_source = source;
    g_point = point;
    UINT dpi_x{}, dpi_y{};
    const CRect anchor{ point, CSize(1, 1) };
    g_dpi = (!g_test_values && theApp.DPIFromRect(anchor, &dpi_x, &dpi_y) && dpi_x > 0) ? dpi_x : static_cast<UINT>((std::max)(96, theApp.GetDpi()));

    const bool high_contrast = CDarkModeHelper::QueryHighContrast();
    g_theme = MakeTheme(high_contrast ? 2 : (CDarkModeHelper::AreMenusDark() ? 0 : 1));
    const bool owner_draw = FluentAvailable();

    const LiveValues values = GatherValues(true);
#ifdef WITHOUT_TEMPERATURE
    g_header_title = L"CheckIT Lite  " + std::wstring(VERSION);
#else
    g_header_title = L"CheckIT  " + std::wstring(VERSION);
#endif
    g_header_subtitle = values.summary;

    //Details: Fans only while a FAN ring exists (the flyout belongs to a ring)
    auto details_it = g_details_menus.find(root);
    if (details_it != g_details_menus.end())
    {
        const bool present = ::GetMenuState(details_it->second, ID_CM_DETAILS_FAN, MF_BYCOMMAND) != static_cast<UINT>(-1);
        if (values.fan_group >= 0 && !present)
            AddFanItem(details_it->second);
        else if (values.fan_group < 0 && present)
            ::DeleteMenu(details_it->second, ID_CM_DETAILS_FAN, MF_BYCOMMAND);
    }

    //Rebuild this menu's records (pointers of the previous opening are dropped first)
    std::deque<Record>& pool = g_records[root];
    for (const Record& record : pool)
        g_live.erase(&record);
    pool.clear();
    Walk(root, pool, &values, owner_draw, true, true);
    if (owner_draw)
    {
        for (const Record& record : pool)
            g_live.insert(&record);
    }

    //The menu background matches the items (the frame and its padding); system colours in high contrast
    MENUINFO info{ sizeof(info) };
    info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    info.hbrBack = (owner_draw && !g_theme.high_contrast) ? MenuBrush(g_theme) : nullptr;
    ::SetMenuInfo(root, &info);
    UNREFERENCED_PARAMETER(kind);
}

namespace
{
    unsigned int ShownDevices();
}

void CCheckitMenu::UpdateStates(CMenu* menu)
{
    if (menu == nullptr || menu->GetSafeHmenu() == nullptr)
        return;
    auto check = [&](UINT id, bool on)
    {
        menu->CheckMenuItem(id, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
    };
    check(ID_SHOW_MAIN_WND, !theApp.m_cfg_data.m_hide_main_window);
    check(ID_CM_COPY_INCLUDE_IDS, DetailFormat::IncludeNetworkIdentifiers());
    check(ID_SHOW_TASK_BAR_WND, theApp.m_cfg_data.m_show_task_bar_wnd);
    check(ID_ALWAYS_ON_TOP, theApp.m_main_wnd_data.m_always_on_top);
    check(ID_LOCK_WINDOW_POS, theApp.m_main_wnd_data.m_lock_window_pos);
    check(ID_MOUSE_PENETRATE, theApp.m_main_wnd_data.m_mouse_penetrate);
    check(ID_SHOW_CPU_MEMORY, theApp.m_cfg_data.m_show_more_info);
    check(ID_ALOW_OUT_OF_BORDER, theApp.m_main_wnd_data.m_alow_out_of_border);
    UINT opacity = 0;
    switch (theApp.m_cfg_data.m_transparency)
    {
    case 100: opacity = ID_TRANSPARENCY_100; break;
    case 80: opacity = ID_TRANSPARENCY_80; break;
    case 60: opacity = ID_TRANSPARENCY_60; break;
    case 40: opacity = ID_TRANSPARENCY_40; break;
    default: break;
    }
    if (opacity != 0)
        menu->CheckMenuRadioItem(ID_TRANSPARENCY_100, ID_TRANSPARENCY_40, opacity, MF_BYCOMMAND);
    int style = theApp.m_taskbar_data.taskbar_style;
    if (style < TASKBAR_STYLE_CLASSIC || style >= TASKBAR_STYLE_COUNT)
        style = TASKBAR_STYLE_CLASSIC;
    menu->CheckMenuRadioItem(ID_TASKBAR_STYLE_CLASSIC, ID_TASKBAR_STYLE_LAST, ID_TASKBAR_STYLE_CLASSIC + style, MF_BYCOMMAND);
    menu->CheckMenuRadioItem(ID_CM_MODE_DESKTOP, ID_CM_MODE_LAPTOP,
        theApp.m_taskbar_data.laptop_mode ? ID_CM_MODE_LAPTOP : ID_CM_MODE_DESKTOP, MF_BYCOMMAND);
    {
        const unsigned int lmask = ShownDevices();
        const bool single = (lmask & (lmask - 1)) == 0;
        const std::pair<UINT, unsigned int> laptop_map[]{
            { ID_CM_LAPTOP_CPU, TaskBarSettingData::LAPTOP_ITEM_CPU },
            { ID_CM_LAPTOP_GPU, TaskBarSettingData::LAPTOP_ITEM_GPU },
            { ID_CM_LAPTOP_RAM, TaskBarSettingData::LAPTOP_ITEM_RAM },
            { ID_CM_LAPTOP_BOARD, TaskBarSettingData::LAPTOP_ITEM_BOARD },
            { ID_CM_LAPTOP_NET, TaskBarSettingData::LAPTOP_ITEM_NET },
        };
        for (const auto& entry : laptop_map)
        {
            const bool on = (lmask & entry.second) != 0;
            check(entry.first, on);
            menu->EnableMenuItem(entry.first, MF_BYCOMMAND | (!(on && single) ? MF_ENABLED : MF_GRAYED));     //both modes; the last shown device stays
        }
#ifndef WITHOUT_TEMPERATURE
        //Fans: on while an enabled FAN ring exists; offered once fans were found (or a ring exists to switch off)
        const bool fan_on = FirstFanGroup() >= 0;
        check(ID_CM_LAPTOP_FAN, fan_on);
        const RingSensorState fan_state = CRingEngine::Instance().GetFanState();
        menu->EnableMenuItem(ID_CM_LAPTOP_FAN, MF_BYCOMMAND | ((fan_on || fan_state == RingSensorState::Found || fan_state == RingSensorState::Unknown) ? MF_ENABLED : MF_GRAYED));
#endif
    }
    menu->EnableMenuItem(ID_SELECT_ALL_CONNECTION, MF_BYCOMMAND | (theApp.m_general_data.show_all_interface ? MF_GRAYED : MF_ENABLED));
}

namespace
{
    // The device checklist under Taskbar mode works in both modes: Laptop mode keeps its own subset (laptop_items);
    // Desktop mode shows / hides the device's taskbar items (the rings) in display_item. A device switched off in
    // Desktop mode remembers which of its items were on, so switching it back restores them.
    const DisplayItem* DeviceItems(unsigned int bit, size_t& count)
    {
        static const DisplayItem CPU[]{ TDI_CPU, TDI_CPU_TEMP, TDI_CPU_FREQ };
        static const DisplayItem GPU[]{ TDI_GPU_USAGE, TDI_GPU_TEMP, TDI_GPU_VRAM };
        static const DisplayItem RAM[]{ TDI_MEMORY };
        static const DisplayItem BOARD[]{ TDI_MAIN_BOARD_TEMP };
        static const DisplayItem NET[]{ TDI_UP, TDI_DOWN, TDI_TOTAL_SPEED };
        switch (bit)
        {
        case TaskBarSettingData::LAPTOP_ITEM_CPU: count = 3; return CPU;
        case TaskBarSettingData::LAPTOP_ITEM_GPU: count = 2; return GPU;
        case TaskBarSettingData::LAPTOP_ITEM_RAM: count = 1; return RAM;
        case TaskBarSettingData::LAPTOP_ITEM_BOARD: count = 1; return BOARD;
        case TaskBarSettingData::LAPTOP_ITEM_NET: count = 3; return NET;
        default: count = 0; return nullptr;
        }
    }

    // The devices shown on the taskbar in the current mode (LAPTOP_ITEM_* bits)
    unsigned int ShownDevices()
    {
        const TaskBarSettingData& tb = theApp.m_taskbar_data;
        if (tb.laptop_mode)
            return tb.EffectiveLaptopItems();
        unsigned int mask = 0;
        for (unsigned int bit = 1; bit <= TaskBarSettingData::LAPTOP_ITEM_NET; bit <<= 1)
        {
            size_t n{};
            const DisplayItem* items = DeviceItems(bit, n);
            for (size_t i = 0; i < n; i++)
                if (tb.display_item.Contains(items[i]))
                    mask |= bit;
        }
        return mask;
    }

    void ToggleDesktopDevice(unsigned int bit)
    {
        static std::map<unsigned int, std::vector<DisplayItem>> remembered;
        TaskBarSettingData& tb = theApp.m_taskbar_data;
        size_t n{};
        const DisplayItem* items = DeviceItems(bit, n);
        if (items == nullptr)
            return;
        if ((ShownDevices() & bit) != 0)
        {
            std::vector<DisplayItem>& was = remembered[bit];
            was.clear();
            for (size_t i = 0; i < n; i++)
            {
                if (tb.display_item.Contains(items[i]))
                {
                    was.push_back(items[i]);
                    tb.display_item.Remove(items[i]);
                }
            }
        }
        else
        {
            auto it = remembered.find(bit);
            if (it != remembered.end() && !it->second.empty())
            {
                for (DisplayItem item : it->second)
                    tb.display_item.Add(item);
            }
            else
            {
                //Defaults: the usage and, where there is one, the temperature (network: both speeds)
                tb.display_item.Add(items[0]);
                if (n > 1 && bit != TaskBarSettingData::LAPTOP_ITEM_NET)
                    tb.display_item.Add(items[1]);
                if (bit == TaskBarSettingData::LAPTOP_ITEM_NET)
                    tb.display_item.Add(TDI_DOWN);
            }
        }
    }
}

bool CCheckitMenu::OnMeasureItem(MEASUREITEMSTRUCT* mis)
{
    if (mis == nullptr || mis->CtlType != ODT_MENU)
        return false;
    const Record* record = FindRecord(mis->itemData);
    if (record == nullptr)
        return false;
    const float scale = static_cast<float>(g_dpi) / 96.f;
    mis->itemWidth = static_cast<UINT>(std::ceil(ItemWidth(*record) * scale));
    mis->itemHeight = static_cast<UINT>(std::ceil(ItemHeight(*record) * scale));
    return true;
}

bool CCheckitMenu::OnDrawItem(DRAWITEMSTRUCT* dis)
{
    if (dis == nullptr || dis->CtlType != ODT_MENU)
        return false;
    const Record* record = FindRecord(dis->itemData);
    if (record == nullptr)
        return false;
    const RECT rc = dis->rcItem;
    PaintState state;
    state.hot = (dis->itemState & ODS_SELECTED) != 0;
    state.disabled = (dis->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
    state.checked = (dis->itemState & ODS_CHECKED) != 0;
    state.is_default = (dis->itemState & ODS_DEFAULT) != 0;
    state.cues = (dis->itemState & ODS_NOACCEL) == 0;
    bool draw_bitmap = false;
    D2D1_RECT_F bitmap_box{};
    bool painted = false;
    if (EnsureDcTarget())
    {
        const float dpi = static_cast<float>(g_dpi);
        const float scale = dpi / 96.f;
        g_dc_target->SetDpi(dpi, dpi);
        if (SUCCEEDED(g_dc_target->BindDC(dis->hDC, &rc)))
        {
            g_dc_target->BeginDraw();
            g_dc_target->SetTransform(D2D1::Matrix3x2F::Identity());
            PaintItem(g_dc_target.Get(), g_dc_brush.Get(), *record, (rc.right - rc.left) / scale, (rc.bottom - rc.top) / scale, 1.f / scale, state, g_theme,
                &draw_bitmap, &bitmap_box);
            const HRESULT hr = g_dc_target->EndDraw();
            painted = SUCCEEDED(hr);
            if (hr == D2DERR_RECREATE_TARGET)
            {
                g_dc_brush.Reset();
                g_dc_target.Reset();
            }
            if (painted && draw_bitmap && record->bitmap != nullptr)
            {
                const RECT box{ rc.left + static_cast<LONG>(bitmap_box.left * scale), rc.top, rc.left + static_cast<LONG>(bitmap_box.right * scale), rc.bottom };
                DrawBitmap(dis->hDC, record->bitmap, box);
            }
        }
    }
    if (!painted)
    {
        //No Direct2D: plain GDI, so the item is never blank
        HBRUSH brush = ::CreateSolidBrush(state.hot ? ::GetSysColor(COLOR_HIGHLIGHT) : g_theme.background);
        ::FillRect(dis->hDC, &rc, brush);
        ::DeleteObject(brush);
        if (record->kind == Kind::Item)
        {
            ::SetBkMode(dis->hDC, TRANSPARENT);
            ::SetTextColor(dis->hDC, state.hot ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : g_theme.text);
            RECT text_rc = rc;
            text_rc.left += MulDiv(48, g_dpi, 96);
            ::DrawTextW(dis->hDC, record->text.c_str(), static_cast<int>(record->text.size()), &text_rc, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }
    //Keep the system from drawing its own submenu arrow over the item
    ::ExcludeClipRect(dis->hDC, rc.left, rc.top, rc.right, rc.bottom);
    return true;
}

LRESULT CCheckitMenu::OnMenuChar(UINT ch, HMENU menu, bool& handled)
{
    handled = false;
    if (menu == nullptr)
        return 0;
    const wchar_t key = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
    std::vector<int> matches;
    int current = -1;
    const int count = ::GetMenuItemCount(menu);
    for (int i = 0; i < count; i++)
    {
        MENUITEMINFOW mii{ sizeof(mii) };
        mii.fMask = MIIM_DATA | MIIM_STATE;
        if (!::GetMenuItemInfoW(menu, i, TRUE, &mii))
            continue;
        if (mii.fState & MFS_HILITE)
            current = i;
        const Record* record = FindRecord(mii.dwItemData);
        if (record == nullptr || record->kind != Kind::Item || record->mnemonic < 0)
            continue;
        const wchar_t c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(record->text[record->mnemonic])));
        if (c == key)
            matches.push_back(i);
    }
    if (matches.empty())
        return 0;
    handled = true;
    if (matches.size() == 1)
        return MAKELRESULT(matches.front(), MNC_EXECUTE);
    for (int index : matches)
    {
        if (index > current)
            return MAKELRESULT(index, MNC_SELECT);
    }
    return MAKELRESULT(matches.front(), MNC_SELECT);
}

bool CCheckitMenu::OnCommand(UINT id, HWND owner)
{
    if (id < ID_CM_FIRST || id > ID_CM_LAST || IsMainWindowCommand(id))
        return false;
    switch (id)
    {
    case ID_CM_DETAILS_CPU: OpenDetails(DetailDevice::CPU); break;
    case ID_CM_DETAILS_GPU: OpenDetails(DetailDevice::GPU); break;
    case ID_CM_DETAILS_RAM: OpenDetails(DetailDevice::RAM); break;
    case ID_CM_DETAILS_BOARD: OpenDetails(DetailDevice::BOARD); break;
    case ID_CM_DETAILS_NET: OpenDetails(DetailDevice::NET); break;
    case ID_CM_DETAILS_FAN: OpenDetails(DetailDevice::FAN); break;
    case ID_CM_COPY_IPV4:
    case ID_CM_COPY_IPV6:
    case ID_CM_COPY_MAC:
    {
        //Read again: the menu may have stayed open while the address changed
        const Addresses addresses = LookupAddresses();
        const std::wstring& text = id == ID_CM_COPY_IPV4 ? addresses.ipv4 : (id == ID_CM_COPY_IPV6 ? addresses.ipv6 : addresses.mac);
        if (!text.empty())
            CCommon::CopyStringToClipboard(text);
        break;
    }
    case ID_CM_COPY_TODAY:
        CCommon::CopyStringToClipboard(TodayUsageText(true));
        break;
    case ID_CM_COPY_ALL:
    {
        CWaitCursor wait;
        CCommon::CopyStringToClipboard(BuildFullReport());
        break;
    }
    case ID_CM_COPY_INCLUDE_IDS:
        DetailFormat::SetIncludeNetworkIdentifiers(!DetailFormat::IncludeNetworkIdentifiers());
        break;
    case ID_CM_LOG_TOGGLE:
    {
        CReadingsLogger& logger = CReadingsLogger::Instance();
        logger.SetEnabled(!logger.IsEnabled());
        theApp.SaveConfig();
        break;
    }
    case ID_CM_LOG_FOLDER:
        CReadingsLogger::Instance().OpenFolder();
        break;
    case ID_CM_IMPORT_TM:
        CUsageHistory::Instance().ImportTrafficMonitorHistoryInteractive(DialogOwner(owner));
        break;
    case ID_CM_MODE_DESKTOP:
    case ID_CM_MODE_LAPTOP:
    case ID_CM_LAPTOP_CPU:
    case ID_CM_LAPTOP_GPU:
    case ID_CM_LAPTOP_RAM:
    case ID_CM_LAPTOP_BOARD:
    case ID_CM_LAPTOP_NET:
    case ID_CM_LAPTOP_FAN:
    {
        if (id == ID_CM_LAPTOP_FAN)
        {
            //The FAN ring: switch the first one off / on, or add one (CRingEngine relayouts the taskbar)
            CRingEngine& engine = CRingEngine::Instance();
            const int on = FirstFanGroup();
            int off = -1;
            for (int i = 0; i < engine.GetGroupCount() && off < 0; i++)
            {
                RingGroupConfig group;
                if (engine.GetGroup(i, group) && group.kind == RingKind::FAN && !group.enabled)
                    off = i;
            }
            RingGroupConfig group;
            if (on >= 0 && engine.GetGroup(on, group))
            {
                group.enabled = false;
                engine.SetGroup(on, group);
            }
            else if (off >= 0 && engine.GetGroup(off, group))
            {
                group.enabled = true;
                engine.SetGroup(off, group);
            }
            else
                engine.AddGroup(RingKind::FAN);
            engine.Save();
            break;
        }
        if (id == ID_CM_MODE_DESKTOP || id == ID_CM_MODE_LAPTOP)
        {
            theApp.m_taskbar_data.laptop_mode = (id == ID_CM_MODE_LAPTOP);
        }
        else
        {
            unsigned int bit = 0;
            switch (id)
            {
            case ID_CM_LAPTOP_CPU: bit = TaskBarSettingData::LAPTOP_ITEM_CPU; break;
            case ID_CM_LAPTOP_GPU: bit = TaskBarSettingData::LAPTOP_ITEM_GPU; break;
            case ID_CM_LAPTOP_RAM: bit = TaskBarSettingData::LAPTOP_ITEM_RAM; break;
            case ID_CM_LAPTOP_BOARD: bit = TaskBarSettingData::LAPTOP_ITEM_BOARD; break;
            case ID_CM_LAPTOP_NET: bit = TaskBarSettingData::LAPTOP_ITEM_NET; break;
            }
            if (theApp.m_taskbar_data.laptop_mode)
            {
                const unsigned int cur = theApp.m_taskbar_data.EffectiveLaptopItems();
                const unsigned int next = cur ^ bit;
                if ((next & TaskBarSettingData::LAPTOP_ITEM_ALL) != 0)
                    theApp.m_taskbar_data.laptop_items = next;
            }
            else if ((ShownDevices() & ~bit) != 0 || (ShownDevices() & bit) == 0)
            {
                ToggleDesktopDevice(bit);
            }
        }
        if (CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance())
        {
            if (CTaskBarDlg* tb = dlg->GetTaskbarWindow(); tb != nullptr && ::IsWindow(tb->GetSafeHwnd()))
            {
                tb->ApplySettings();
                tb->WidthChanged();
                tb->AdjustWindowPos();
                tb->Invalidate(FALSE);
            }
        }
        CDetailFlyout::RefreshMode();
        theApp.SaveConfig();
        break;
    }
    default:
        break;
    }
    return true;
}

bool CCheckitMenu::IsMainWindowCommand(UINT id)
{
    switch (id)
    {
    case ID_NETWORK_INFO:
    case ID_ALWAYS_ON_TOP:
    case ID_TRANSPARENCY_100:
    case ID_TRANSPARENCY_80:
    case ID_TRANSPARENCY_60:
    case ID_TRANSPARENCY_40:
    case ID_LOCK_WINDOW_POS:
    case ID_SHOW_CPU_MEMORY:
    case ID_MOUSE_PENETRATE:
    case ID_SHOW_TASK_BAR_WND:
    case ID_SHOW_MAIN_WND:
    case ID_CHANGE_SKIN:
    case ID_TRAFFIC_HISTORY:
    case ID_OPTIONS:
    case ID_OPTIONS2:
    case ID_CHANGE_NOTIFY_ICON:
    case ID_ALOW_OUT_OF_BORDER:
    case ID_PLUGIN_MANAGE:
    case ID_OPEN_TASK_MANAGER:
    case ID_DISPLAY_SETTINGS:
    case ID_REFRESH_CONNECTION_LIST:
    case ID_APP_ABOUT:
    case ID_TASKBAR_STYLE_CLASSIC:
    case ID_TASKBAR_STYLE_TILES:
    case ID_TASKBAR_STYLE_RINGS:
    case ID_TASKBAR_STYLE_CAPSULE:
    case ID_TASKBAR_STYLE_BARS:
    case ID_TASKBAR_STYLE_SPARKLINE:
    case ID_TASKBAR_STYLE_MINIMAL:
    case ID_TASKBAR_STYLE_GAUGE:
    case ID_TASKBAR_STYLE_METER:
    case ID_TASKBAR_STYLE_COLUMNS:
    case ID_CM_LOG_SETTINGS:
        return true;
    default:
        return false;
    }
}

void CCheckitMenu::LoadSettings(const CIniHelper& ini)
{
    g_settings.fluent = ini.GetBool(L"menu", L"fluent", true);
    g_settings.show_values = ini.GetBool(L"menu", L"show_values", true);
}

void CCheckitMenu::SaveSettings(CIniHelper& ini)
{
    ini.WriteBool(L"menu", L"fluent", g_settings.fluent);
    ini.WriteBool(L"menu", L"show_values", g_settings.show_values);
}

void CCheckitMenu::SetTestValues(bool enabled)
{
    g_test_values = enabled;
}

bool CCheckitMenu::RenderForTest(CMenu* popup, UINT dpi, int theme, IWICBitmap** bitmap, CheckitMenuTestOptions* options)
{
    if (popup == nullptr || bitmap == nullptr || !GetFonts().ok || !CD2D1Support::CheckSupport())
        return false;
    IWICImagingFactory* wic = CWICFactory::GetWIC();
    if (wic == nullptr)
        return false;
    const Theme t = MakeTheme(theme == 2 ? 3 : theme);
    const float scale = static_cast<float>(dpi) / 96.f;
    const float px = 1.f / scale;
    CheckitMenuTestOptions defaults;
    CheckitMenuTestOptions& o = options != nullptr ? *options : defaults;

    std::vector<TestItem> items;
    CollectForTest(popup->GetSafeHmenu(), true, items, o.keyboard_cues);
    const int hover = o.open_submenu >= 0 ? o.open_submenu : o.hover;
    std::vector<TestItem> sub_items;
    if (o.open_submenu >= 0 && o.open_submenu < static_cast<int>(items.size()) && items[o.open_submenu].sub != nullptr)
        CollectForTest(items[o.open_submenu].sub, false, sub_items, o.keyboard_cues);

    //Sizes first, then one bitmap with a margin around (the shadow)
    const D2D1_SIZE_F root_size = DrawPopupForTest(nullptr, nullptr, items, 0.f, 0.f, -1, t, px, true);
    D2D1_SIZE_F sub_size{};
    float sub_x{}, sub_y{};
    const float margin = 12.f;
    if (!sub_items.empty())
    {
        sub_size = DrawPopupForTest(nullptr, nullptr, sub_items, 0.f, 0.f, -1, t, px, true);
        sub_x = margin + root_size.width + 6.f;
        sub_y = margin + items[o.open_submenu].top - FRAME_PAD;
    }
    const float total_w = (sub_items.empty() ? margin + root_size.width : sub_x + sub_size.width) + margin;
    const float total_h = (std::max)(margin + root_size.height, sub_y + sub_size.height) + margin;
    const UINT width = static_cast<UINT>(std::ceil(total_w * scale));
    const UINT height = static_cast<UINT>(std::ceil(total_h * scale));
    ComPtr<IWICBitmap> target{};
    if (FAILED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)))
        return false;
    const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), static_cast<float>(dpi), static_cast<float>(dpi));
    ComPtr<ID2D1RenderTarget> rt{};
    try
    {
        if (FAILED(CD2D1Support::GetFactory()->CreateWicBitmapRenderTarget(target.Get(), properties, &rt)))
            return false;
    }
    catch (...)
    {
        return false;
    }
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    ComPtr<ID2D1SolidColorBrush> brush{};
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &brush)))
        return false;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    //Whole pixels for the frames
    const float root_x = std::round(margin * scale) / scale;
    DrawPopupForTest(rt.Get(), brush.Get(), items, root_x, root_x, hover, t, px, false);
    if (!sub_items.empty())
        DrawPopupForTest(rt.Get(), brush.Get(), sub_items, std::round(sub_x * scale) / scale, std::round(sub_y * scale) / scale, 0, t, px, false);
    if (FAILED(rt->EndDraw()))
        return false;
    o.width = static_cast<int>(width);
    o.height = static_cast<int>(height);
    *bitmap = target.Detach();
    return true;
}

bool CCheckitMenu::RenderGlyphSheetForTest(UINT dpi, bool light, IWICBitmap** bitmap)
{
    const wchar_t glyphs[]{ G_DETAILS, G_USAGE, G_COPY, G_CONNECTION, G_STYLE, G_FLOATING, G_TASKBAR, G_LOGGING, G_IMPORT, G_TOOLS, G_SETTINGS, G_HELP,
        G_EXIT, G_INFO, G_REFRESH, G_GLOBE, G_TAG, G_DOCUMENT, G_PLAY, G_FOLDER, G_TASK_MANAGER, G_PLUGINS, G_SPEAK, G_SKIN, G_NOTIFY, G_ITEMS,
        G_CPU, G_GPU, G_RAM, G_BOARD, G_NET, G_FAN, G_CHECK, G_CHEVRON,
        //candidates
        0xE7F8, 0xE977, 0xE9F5, 0xE950, 0xE956, 0xE957, 0xEEA1, 0xE958, 0xEEA3, 0xE9CA, 0xEC4A, 0xE945, 0xE90F, 0xEA80, 0xE8CB, 0xE8F1, 0xE91B, 0xE9A1,
        0xEC32, 0xE703, 0xE75B, 0xE737, 0xE78B, 0xE7EF, 0xE81E, 0xEBE8, 0xF0E3, 0xE8D7, 0xE7E7, 0xEA8F, 0xE91C, 0xE7C3, 0xE8A1, 0xE9E9, 0xE8EC, 0xE8FD,
        0xE71A, 0xE768, 0xE769, 0xE7B8, 0xEC05, 0xE88A, 0xF16A, 0xF16B, 0xE95A, 0xE7F1, 0xEDA2, 0xE964, 0xE968, 0xE7F4, 0xE8EA, 0xE909, 0xE12B, 0xF6FA,
        0xE9D5, 0xEA37, 0xE9F3, 0xE8B7, 0xEC27, 0xE8A7, 0xE8EF, 0xE8E5, 0xEBC3, 0xE8B9, 0xE771, 0xE790, 0xE767, 0xE7C4, 0xE80F, 0xE8D2, 0xE81C, 0xEB51 };
    if (bitmap == nullptr || !GetFonts().ok)
        return false;
    IWICImagingFactory* wic = CWICFactory::GetWIC();
    if (wic == nullptr)
        return false;
    const Theme t = MakeTheme(light ? 1 : 0);
    const int columns = 10;
    const int count = static_cast<int>(_countof(glyphs));
    const int rows = (count + columns - 1) / columns;
    const float cell_w = 72.f, cell_h = 56.f;
    const UINT width = static_cast<UINT>(std::ceil(columns * cell_w * dpi / 96.f));
    const UINT height = static_cast<UINT>(std::ceil((rows * cell_h + 24.f) * dpi / 96.f));
    ComPtr<IWICBitmap> target{};
    if (FAILED(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)))
        return false;
    const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), static_cast<float>(dpi), static_cast<float>(dpi));
    ComPtr<ID2D1RenderTarget> rt{};
    if (FAILED(CD2D1Support::GetFactory()->CreateWicBitmapRenderTarget(target.Get(), properties, &rt)))
        return false;
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    ComPtr<ID2D1SolidColorBrush> brush{};
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &brush)))
        return false;
    rt->BeginDraw();
    rt->Clear(ToColor(t.background));
    const std::wstring font_label = GetFonts().icon_family.empty() ? L"none" : GetFonts().icon_family;
    ComPtr<IDWriteTextLayout> title = MakeLayout(L"Icon font: " + font_label + L" (red code: missing)", 12.f, true, false, columns * cell_w, 24.f);
    brush->SetColor(ToColor(t.text));
    if (title != nullptr)
        rt->DrawTextLayout(D2D1::Point2F(8.f, 0.f), title.Get(), brush.Get());
    for (int i = 0; i < count; i++)
    {
        const float x = (i % columns) * cell_w;
        const float y = 24.f + (i / columns) * cell_h;
        const bool has = HasGlyph(glyphs[i]);
        if (has)
            DrawGlyph(rt.Get(), brush.Get(), glyphs[i], 20.f, D2D1::RectF(x, y, x + cell_w, y + 34.f), ToColor(t.text));
        wchar_t code[16]{};
        swprintf_s(code, L"%04X", static_cast<unsigned>(glyphs[i]));
        ComPtr<IDWriteTextLayout> label = MakeLayout(code, 11.f, false, false, cell_w, 18.f, DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(has ? ToColor(t.secondary) : D2D1::ColorF(0.9f, 0.2f, 0.2f, 1.f));
        if (label != nullptr)
            rt->DrawTextLayout(D2D1::Point2F(x, y + 34.f), label.Get(), brush.Get());
    }
    if (FAILED(rt->EndDraw()))
        return false;
    *bitmap = target.Detach();
    return true;
}

/////////////////////////////////////////////////////////////////////////
// CheckIT's own popup (instead of a Win32 menu): one window per level, DWM acrylic (transient backdrop), rounded
// corners, a fade-in, hover-opened submenus and the full keyboard (arrows, Home/End, Enter/Space, Esc, mnemonics).
// The HMENU stays the model: the same items, ids, check states and texts; the chosen command is posted to the owner as
// WM_COMMAND, so every existing handler runs unchanged.

namespace
{
    constexpr wchar_t POPUP_CLASS[] = L"CheckIT.Menu";
    constexpr UINT_PTR TIMER_SUB = 1, TIMER_ANIM = 2, TIMER_POLL = 3;
    constexpr UINT SUB_DELAY_MS = 250;
    constexpr double POPUP_ANIM_MS = 150.0;
    constexpr float TINT_DARK = 0.88f, TINT_LIGHT = 0.84f;

    struct PopupRow
    {
        Record record;
        UINT id{};
        HMENU sub{};
        bool disabled{}, checked{}, is_default{}, selectable{};
        float top{}, height{};
    };

    struct PopupLevel
    {
        HMENU menu{};
        HWND hwnd{};
        std::vector<PopupRow> rows;
        float width{}, height{};
        int hot{ -1 };
        int child_row{ -1 };
        bool tracking{};
        bool animating{};
        ULONGLONG anim_start{};
        float slide{};                  // DIP the content starts away from its place (+ above, - below)
        bool backdrop{};
        ComPtr<ID2D1HwndRenderTarget> rt;
        ComPtr<ID2D1SolidColorBrush> brush;
    };

    struct PopupState
    {
        bool active{}, done{}, cues{}, had_focus{};
        UINT result{};
        HWND owner{};
        UINT dpi{ 96 };
        std::vector<std::unique_ptr<PopupLevel>> levels;
    };
    PopupState g_pm;

    float PopupScale() { return static_cast<float>(g_pm.dpi) / 96.f; }

    int LevelOf(HWND hwnd)
    {
        for (size_t i = 0; i < g_pm.levels.size(); i++)
            if (g_pm.levels[i]->hwnd == hwnd)
                return static_cast<int>(i);
        return -1;
    }

    void BuildRows(PopupLevel& level, bool root)
    {
        level.rows.clear();     //rebuilt in place after a switch is flipped: never stack a second set of rows
        const int count = ::GetMenuItemCount(level.menu);
        float y = FRAME_PAD;
        float width = root ? ROOT_MIN_WIDTH : SUB_MIN_WIDTH;
        bool last_separator = true;
        for (int i = 0; i < count; i++)
        {
            wchar_t buffer[512]{};
            MENUITEMINFOW mii{ sizeof(mii) };
            mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_DATA | MIIM_STRING | MIIM_BITMAP;
            mii.dwTypeData = buffer;
            mii.cch = _countof(buffer) - 1;
            if (!::GetMenuItemInfoW(level.menu, i, TRUE, &mii))
                continue;
            PopupRow row;
            if (const Record* r = FindRecord(mii.dwItemData))
                row.record = *r;
            else if ((mii.fType & MFT_SEPARATOR) != 0)
                row.record.kind = (mii.wID == ID_CM_HEADER) ? Kind::Header : Kind::Separator;
            else
            {
                std::wstring text = buffer;
                const size_t tab = text.find(L'\t');
                if (tab != std::wstring::npos)
                {
                    row.record.secondary = text.substr(tab + 1);
                    text.resize(tab);
                }
                row.record.text = StripMnemonic(text, row.record.mnemonic);
                row.record.radio = (mii.fType & MFT_RADIOCHECK) != 0;
            }
            if (row.record.kind == Kind::Header && row.record.text.empty())
            {
                row.record.text = g_header_title;
                row.record.secondary = g_header_subtitle;
            }
            if (row.record.kind == Kind::Separator)
            {
                if (last_separator)
                    continue;           // no separator at the top or twice in a row
                last_separator = true;
            }
            else
                last_separator = false;
            row.id = mii.wID;
            row.sub = mii.hSubMenu;
            row.record.popup = row.sub != nullptr;
            row.disabled = (mii.fState & MFS_DISABLED) != 0;
            row.checked = (mii.fState & MFS_CHECKED) != 0;
            row.record.radio = (mii.fType & MFT_RADIOCHECK) != 0;
            row.record.toggle = IsToggleId(mii.wID);
            row.is_default = (mii.fState & MFS_DEFAULT) != 0;
            if (row.record.bitmap == nullptr && IsRealBitmap(mii.hbmpItem))
                row.record.bitmap = mii.hbmpItem;
            row.selectable = row.record.kind == Kind::Item;
            row.top = y;
            row.height = ItemHeight(row.record);
            y += row.height;
            width = (std::max)(width, ItemWidth(row.record));
            level.rows.push_back(std::move(row));
        }
        while (!level.rows.empty() && level.rows.back().record.kind == Kind::Separator)
        {
            y -= level.rows.back().height;
            level.rows.pop_back();
        }
        level.height = y + FRAME_PAD;
        level.width = std::ceil(width);
    }

    void DrawHBitmap(ID2D1RenderTarget* rt, HBITMAP hbmp, const D2D1_RECT_F& box, float scale)
    {
        IWICImagingFactory* wic = CWICFactory::GetWIC();
        if (wic == nullptr)
            return;
        ComPtr<IWICBitmap> src{};
        if (FAILED(wic->CreateBitmapFromHBITMAP(hbmp, nullptr, WICBitmapUsePremultipliedAlpha, &src)))
            return;
        ComPtr<IWICFormatConverter> conv{};
        if (FAILED(wic->CreateFormatConverter(&conv)) ||
            FAILED(conv->Initialize(src.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
            return;
        ComPtr<ID2D1Bitmap> bmp{};
        if (FAILED(rt->CreateBitmapFromWicBitmap(conv.Get(), &bmp)))
            return;
        UINT w{}, h{};
        src->GetSize(&w, &h);
        const float dw = w / scale, dh = h / scale;
        const float x = (box.left + box.right - dw) / 2.f, y = (box.top + box.bottom - dh) / 2.f;
        rt->DrawBitmap(bmp.Get(), D2D1::RectF(x, y, x + dw, y + dh));
    }

    float LevelProgress(const PopupLevel& L)
    {
        if (!L.animating)
            return 1.f;
        const double t = (std::min)(1.0, static_cast<double>(::GetTickCount64() - L.anim_start) / POPUP_ANIM_MS);
        return static_cast<float>(1.0 - std::pow(1.0 - t, 3.0));
    }

    void PaintLevel(PopupLevel& L)
    {
        RECT rc{};
        ::GetClientRect(L.hwnd, &rc);
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT32>((std::max)(1L, rc.right)), static_cast<UINT32>((std::max)(1L, rc.bottom)));
        const float dpi = static_cast<float>(g_pm.dpi);
        if (!L.rt)
        {
            const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, L.backdrop ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE), dpi, dpi);
            ID2D1Factory* factory = CD2D1Support::GetFactory();
            if (factory == nullptr || FAILED(factory->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(L.hwnd, size), &L.rt)))
                return;
            L.rt->SetTextAntialiasMode(L.backdrop ? D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE : D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
            L.brush.Reset();
            L.rt->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &L.brush);
        }
        else
            L.rt->Resize(size);
        if (!L.brush)
            return;
        const Theme& t = g_theme;
        const float scale = PopupScale();
        const float p = LevelProgress(L);
        L.rt->BeginDraw();
        L.rt->SetTransform(D2D1::Matrix3x2F::Identity());
        L.rt->Clear(L.backdrop ? ToColor(t.background, t.light ? TINT_LIGHT : TINT_DARK) : ToColor(t.background));
        const bool fade = p < 1.f;
        if (fade)
            L.rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), p), nullptr);
        const float offset = -(1.f - p) * L.slide;
        g_paint_transparent = true;
        for (size_t i = 0; i < L.rows.size(); i++)
        {
            const PopupRow& row = L.rows[i];
            L.rt->SetTransform(D2D1::Matrix3x2F::Translation(0.f, row.top + offset));
            PaintState st;
            st.hot = row.selectable && (static_cast<int>(i) == L.hot || static_cast<int>(i) == L.child_row);
            st.disabled = row.disabled;
            st.checked = row.checked;
            st.is_default = row.is_default;
            st.cues = g_pm.cues;
            bool draw_bitmap = false;
            D2D1_RECT_F box{};
            PaintItem(L.rt.Get(), L.brush.Get(), row.record, L.width, row.height, 1.f / scale, st, t, &draw_bitmap, &box);
            if (draw_bitmap && row.record.bitmap != nullptr)
                DrawHBitmap(L.rt.Get(), row.record.bitmap, box, scale);
        }
        g_paint_transparent = false;
        L.rt->SetTransform(D2D1::Matrix3x2F::Identity());
        if (fade)
            L.rt->PopLayer();
        if (L.rt->EndDraw() == D2DERR_RECREATE_TARGET)
        {
            L.rt.Reset();
            L.brush.Reset();
        }
    }

    void Invalidate(PopupLevel& L)
    {
        if (L.hwnd != nullptr)
            ::InvalidateRect(L.hwnd, nullptr, FALSE);
    }

    void InvalidateAll()
    {
        for (auto& L : g_pm.levels)
            Invalidate(*L);
    }

    LRESULT CALLBACK PopupProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void ApplyPopupAppearance(PopupLevel& L)
    {
        const BOOL dark = g_theme.light ? FALSE : TRUE;
        ::DwmSetWindowAttribute(L.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
        ::DwmSetWindowAttribute(L.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
        const COLORREF border = g_theme.border;
        ::DwmSetWindowAttribute(L.hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border));
        const DWM_SYSTEMBACKDROP_TYPE type = DWMSBT_TRANSIENTWINDOW;
        L.backdrop = SUCCEEDED(::DwmSetWindowAttribute(L.hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &type, sizeof(type)));
        const MARGINS margins = L.backdrop ? MARGINS{ -1, -1, -1, -1 } : MARGINS{ 0, 0, 0, 0 };
        ::DwmExtendFrameIntoClientArea(L.hwnd, &margins);
    }

    PopupLevel* CreateLevel(HMENU menu, bool root, int index_in_parent)
    {
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.style = CS_DROPSHADOW;
            wc.lpfnWndProc = PopupProc;
            wc.hInstance = AfxGetInstanceHandle();
            wc.hCursor = ::LoadCursor(nullptr, IDC_ARROW);
            wc.lpszClassName = POPUP_CLASS;
            ::RegisterClassExW(&wc);
            registered = true;
        }
        //Check states and dynamic items (the owner's WM_INITMENUPOPUP) before the rows are read
        ::SendMessageW(g_pm.owner, WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(menu), MAKELPARAM(index_in_parent, FALSE));
        auto level = std::make_unique<PopupLevel>();
        level->menu = menu;
        BuildRows(*level, root);
        const DWORD ex = WS_EX_TOOLWINDOW | WS_EX_TOPMOST | (root ? 0 : WS_EX_NOACTIVATE);
        level->hwnd = ::CreateWindowExW(ex, POPUP_CLASS, L"CheckIT", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, AfxGetInstanceHandle(), nullptr);
        if (level->hwnd == nullptr)
            return nullptr;
        ApplyPopupAppearance(*level);
        g_pm.levels.push_back(std::move(level));
        return g_pm.levels.back().get();
    }

    void ShowLevel(PopupLevel& L, int x, int y, int cx, int cy, bool root)
    {
        if (Fluent::AnimationsEnabled())
        {
            L.animating = true;
            L.anim_start = ::GetTickCount64();
            ::SetTimer(L.hwnd, TIMER_ANIM, 10, nullptr);
        }
        ::SetWindowPos(L.hwnd, HWND_TOPMOST, x, y, cx, cy, SWP_SHOWWINDOW | (root ? 0 : SWP_NOACTIVATE));
        if (root)
        {
            ::SetForegroundWindow(L.hwnd);
            ::SetFocus(L.hwnd);
            g_pm.had_focus = (::GetForegroundWindow() == L.hwnd);
            ::SetTimer(L.hwnd, TIMER_POLL, 50, nullptr);
        }
    }

    void CloseFrom(size_t index)
    {
        while (g_pm.levels.size() > index)
        {
            HWND hwnd = g_pm.levels.back()->hwnd;
            g_pm.levels.pop_back();
            if (hwnd != nullptr)
                ::DestroyWindow(hwnd);
        }
        if (index > 0 && index - 1 < g_pm.levels.size())
        {
            g_pm.levels[index - 1]->child_row = -1;
            Invalidate(*g_pm.levels[index - 1]);
        }
    }

    int FirstSelectable(const PopupLevel& L, int from, int dir)
    {
        const int n = static_cast<int>(L.rows.size());
        for (int k = 1; k <= n; k++)
        {
            const int i = ((from + dir * k) % n + n) % n;
            if (L.rows[i].selectable)
                return i;
        }
        return -1;
    }

    void OpenChild(size_t li, int row, bool keyboard)
    {
        PopupLevel& P = *g_pm.levels[li];
        HMENU sub = P.rows[row].sub;
        int pos = 0;
        for (int i = 0, n = ::GetMenuItemCount(P.menu); i < n; i++)
            if (::GetSubMenu(P.menu, i) == sub)
                pos = i;
        P.child_row = row;
        RECT pr{};
        ::GetWindowRect(P.hwnd, &pr);
        PopupLevel* C = CreateLevel(sub, false, pos);
        if (C == nullptr)
            return;
        const float s = PopupScale();
        const int cx = static_cast<int>(std::ceil(C->width * s)), cy = static_cast<int>(std::ceil(C->height * s));
        MONITORINFO mi{ sizeof(mi) };
        ::GetMonitorInfoW(::MonitorFromRect(&pr, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT work = mi.rcWork;
        const int gap = static_cast<int>(std::round(6.f * s));
        int x = pr.right + gap;
        if (x + cx > work.right)
            x = pr.left - cx - gap;
        int y = pr.top + static_cast<int>(std::round(P.rows[row].top * s)) - static_cast<int>(std::round(FRAME_PAD * s));
        y = (std::max)(static_cast<int>(work.top), (std::min)(y, static_cast<int>(work.bottom) - cy));
        x = (std::max)(static_cast<int>(work.left), (std::min)(x, static_cast<int>(work.right) - cx));
        C->slide = 0.f;
        if (keyboard)
            C->hot = FirstSelectable(*C, -1, 1);
        ShowLevel(*C, x, y, cx, cy, false);
        Invalidate(P);
    }

    void Activate(size_t li, int row, bool keyboard)
    {
        PopupLevel& L = *g_pm.levels[li];
        if (row < 0 || row >= static_cast<int>(L.rows.size()) || !L.rows[row].selectable || L.rows[row].disabled)
            return;
        if (L.rows[row].sub != nullptr)
        {
            if (L.child_row != row)
            {
                CloseFrom(li + 1);
                OpenChild(li, row, keyboard);
            }
            else if (keyboard && li + 1 < g_pm.levels.size())
            {
                PopupLevel& C = *g_pm.levels[li + 1];
                C.hot = FirstSelectable(C, -1, 1);
                Invalidate(C);
            }
            return;
        }
        const UINT cmd_id = L.rows[row].id;
        if (cmd_id >= ID_CM_MODE_DESKTOP && cmd_id <= ID_CM_LAPTOP_FAN)
        {
            CCheckitMenu::OnCommand(cmd_id, g_pm.owner);
            if (!g_pm.levels.empty())
            {
                CMenu* root_menu = CMenu::FromHandle(g_pm.levels[0]->menu);
                CCheckitMenu::UpdateStates(root_menu);
                const int parent_row = g_pm.levels[0]->child_row;
                if (parent_row >= 0 && parent_row < static_cast<int>(g_pm.levels[0]->rows.size()))
                {
                    g_pm.levels[0]->rows[parent_row].record.secondary = theApp.m_taskbar_data.laptop_mode
                        ? MenuText(L"TXT_CM_MODE_LAPTOP_SHORT", L"Laptop")
                        : MenuText(L"TXT_CM_MODE_DESKTOP_SHORT", L"Desktop");
                }
                const int saved_hot = L.hot;
                BuildRows(L, false);
                L.hot = saved_hot;
                InvalidateAll();
            }
            return;
        }
        g_pm.result = cmd_id;
        g_pm.done = true;
    }

    int HitRow(const PopupLevel& L, LPARAM lp)
    {
        const float y = GET_Y_LPARAM(lp) / PopupScale();
        for (size_t i = 0; i < L.rows.size(); i++)
            if (y >= L.rows[i].top && y < L.rows[i].top + L.rows[i].height)
                return L.rows[i].selectable ? static_cast<int>(i) : -1;
        return -1;
    }

    void HandleKey(UINT vk)
    {
        if (g_pm.levels.empty())
            return;
        const size_t li = g_pm.levels.size() - 1;
        PopupLevel& L = *g_pm.levels[li];
        if (!g_pm.cues)
        {
            g_pm.cues = true;
            InvalidateAll();
        }
        switch (vk)
        {
        case VK_DOWN: L.hot = FirstSelectable(L, L.hot < 0 ? -1 : L.hot, 1); break;
        case VK_UP: L.hot = FirstSelectable(L, L.hot < 0 ? static_cast<int>(L.rows.size()) : L.hot, -1); break;
        case VK_HOME: L.hot = FirstSelectable(L, -1, 1); break;
        case VK_END: L.hot = FirstSelectable(L, static_cast<int>(L.rows.size()), -1); break;
        case VK_RIGHT:
            if (L.hot >= 0 && L.rows[L.hot].sub != nullptr)
                Activate(li, L.hot, true);
            break;
        case VK_LEFT:
            if (li > 0)
                CloseFrom(li);
            break;
        case VK_ESCAPE:
            if (li > 0)
                CloseFrom(li);
            else
                g_pm.done = true;
            break;
        case VK_RETURN:
        case VK_SPACE:
            if (L.hot >= 0)
                Activate(li, L.hot, true);
            break;
        case VK_MENU:
        case VK_F10:
        case VK_APPS:
            g_pm.done = true;
            break;
        default:
            break;
        }
        if (!g_pm.done && li < g_pm.levels.size())
            Invalidate(*g_pm.levels[li]);
    }

    void HandleChar(wchar_t ch)
    {
        if (g_pm.levels.empty() || ch < L' ')
            return;
        const size_t li = g_pm.levels.size() - 1;
        PopupLevel& L = *g_pm.levels[li];
        const wchar_t want = static_cast<wchar_t>(std::towlower(ch));
        std::vector<int> matches;
        for (size_t i = 0; i < L.rows.size(); i++)
        {
            const Record& r = L.rows[i].record;
            if (L.rows[i].selectable && !L.rows[i].disabled && r.mnemonic >= 0 && r.mnemonic < static_cast<int>(r.text.size())
                && static_cast<wchar_t>(std::towlower(r.text[r.mnemonic])) == want)
                matches.push_back(static_cast<int>(i));
        }
        if (matches.size() == 1)
            Activate(li, matches[0], true);
        else if (!matches.empty())
        {
            auto next = std::upper_bound(matches.begin(), matches.end(), L.hot);
            L.hot = next != matches.end() ? *next : matches[0];
            Invalidate(L);
        }
    }

    bool CursorOverPopup()
    {
        POINT pt{};
        ::GetCursorPos(&pt);
        HWND hwnd = ::WindowFromPoint(pt);
        return hwnd != nullptr && LevelOf(::GetAncestor(hwnd, GA_ROOT)) >= 0;
    }

    LRESULT CALLBACK PopupProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        const int li = LevelOf(hwnd);
        PopupLevel* L = li >= 0 ? g_pm.levels[li].get() : nullptr;
        switch (msg)
        {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT:
        {
            PAINTSTRUCT ps{};
            ::BeginPaint(hwnd, &ps);
            if (L != nullptr)
                PaintLevel(*L);
            ::EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && li == 0 && g_pm.active && LevelOf(reinterpret_cast<HWND>(lp)) < 0)
                g_pm.done = true;
            return 0;
        case WM_CANCELMODE:
        case WM_CLOSE:
            g_pm.done = true;
            return 0;
        case WM_TIMER:
            if (L == nullptr)
                break;
            if (wp == TIMER_ANIM)
            {
                if (LevelProgress(*L) >= 1.f)
                {
                    L->animating = false;
                    ::KillTimer(hwnd, TIMER_ANIM);
                }
                Invalidate(*L);
            }
            else if (wp == TIMER_SUB)
            {
                ::KillTimer(hwnd, TIMER_SUB);
                const int hot = L->hot;
                if (hot >= 0 && L->rows[hot].sub != nullptr && !L->rows[hot].disabled)
                {
                    if (L->child_row != hot)
                    {
                        CloseFrom(li + 1);
                        OpenChild(li, hot, false);
                    }
                }
                else if (hot >= 0 && L->child_row >= 0)
                    CloseFrom(li + 1);
            }
            else if (wp == TIMER_POLL)
            {
                //A click anywhere outside the popup closes it (also when CheckIT could not take the foreground)
                const bool button = (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (::GetAsyncKeyState(VK_RBUTTON) & 0x8000)
                    || (::GetAsyncKeyState(VK_MBUTTON) & 0x8000);
                if (button && !CursorOverPopup())
                    g_pm.done = true;
                if (g_pm.had_focus && LevelOf(::GetForegroundWindow()) < 0)
                    g_pm.done = true;
            }
            return 0;
        case WM_MOUSEMOVE:
            if (L != nullptr)
            {
                if (!L->tracking)
                {
                    TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                    ::TrackMouseEvent(&tme);
                    L->tracking = true;
                }
                const int row = HitRow(*L, lp);
                if (row != L->hot)
                {
                    L->hot = row;
                    Invalidate(*L);
                    ::KillTimer(hwnd, TIMER_SUB);
                    ::SetTimer(hwnd, TIMER_SUB, SUB_DELAY_MS, nullptr);
                }
                if (li > 0)
                {
                    PopupLevel& P = *g_pm.levels[li - 1];
                    if (P.hot != P.child_row)
                    {
                        P.hot = P.child_row;
                        ::KillTimer(P.hwnd, TIMER_SUB);
                        Invalidate(P);
                    }
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (L != nullptr)
            {
                L->tracking = false;
                L->hot = L->child_row;
                ::KillTimer(hwnd, TIMER_SUB);
                Invalidate(*L);
            }
            return 0;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            if (L != nullptr)
                Activate(li, HitRow(*L, lp), false);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
            return 0;
        case WM_NCDESTROY:
            if (L != nullptr)
            {
                L->rt.Reset();
                L->brush.Reset();
                L->hwnd = nullptr;
            }
            break;
        }
        return ::DefWindowProcW(hwnd, msg, wp, lp);
    }
}

bool CCheckitMenu::Track(CMenu* popup, UINT flags, CPoint point, CWnd* owner, const RECT* exclude)
{
    if (popup == nullptr || popup->GetSafeHmenu() == nullptr || owner == nullptr || g_pm.active || !FluentAvailable() || g_theme.high_contrast)
        return false;
    g_pm = PopupState{};
    g_pm.active = true;
    g_pm.owner = owner->GetSafeHwnd();
    g_pm.dpi = g_dpi;
    g_pm.cues = (flags & TPM_RIGHTBUTTON) == 0;     // opened with the keyboard (Shift+F10 / the menu key)
    HMENU menu = popup->GetSafeHmenu();
    ::SendMessageW(g_pm.owner, WM_ENTERMENULOOP, TRUE, 0);
    ::SendMessageW(g_pm.owner, WM_INITMENU, reinterpret_cast<WPARAM>(menu), 0);

    PopupLevel* R = CreateLevel(menu, true, 0);
    if (R == nullptr)
    {
        CloseFrom(0);
        g_pm.active = false;
        ::SendMessageW(g_pm.owner, WM_EXITMENULOOP, TRUE, 0);
        return false;
    }
    const float s = PopupScale();
    const int cx = static_cast<int>(std::ceil(R->width * s)), cy = static_cast<int>(std::ceil(R->height * s));
    MONITORINFO mi{ sizeof(mi) };
    ::GetMonitorInfoW(::MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT work = mi.rcWork, mon = mi.rcMonitor;
    int x = (flags & TPM_RIGHTALIGN) ? point.x - cx : point.x;
    int y = point.y;
    bool up = false;
    if (exclude != nullptr && (flags & TPM_VERTICAL))
    {
        if (y < exclude->bottom && y + cy > exclude->top)
        {
            if (exclude->bottom + cy <= mon.bottom && exclude->bottom >= point.y)
                y = exclude->bottom;
            else
            {
                y = exclude->top - cy;
                up = true;
            }
        }
    }
    else if (exclude != nullptr && (flags & TPM_HORIZONTAL))
    {
        if (x < exclude->right && x + cx > exclude->left)
            x = (exclude->right + cx <= mon.right) ? exclude->right : exclude->left - cx;
    }
    if (y + cy > work.bottom && !up)
    {
        y = point.y - cy;
        up = true;
    }
    y = (std::max)(static_cast<int>(work.top), (std::min)(y, static_cast<int>(work.bottom) - cy));
    x = (std::max)(static_cast<int>(work.left), (std::min)(x, static_cast<int>(work.right) - cx));
    R->slide = up ? -8.f : 8.f;
    if (g_pm.cues)
        R->hot = FirstSelectable(*R, -1, 1);
    ShowLevel(*R, x, y, cx, cy, true);

    //The menu's own modal loop (as TrackPopupMenu runs one): keys go to the popup, a click elsewhere in CheckIT closes it
    MSG msg{};
    while (!g_pm.done)
    {
        const BOOL got = ::GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0)
        {
            ::PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (got < 0)
            break;
        switch (msg.message)
        {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            HandleKey(static_cast<UINT>(msg.wParam));
            continue;
        case WM_CHAR:
        case WM_SYSCHAR:
            HandleChar(static_cast<wchar_t>(msg.wParam));
            continue;
        case WM_KEYUP:
        case WM_SYSKEYUP:
        case WM_SYSDEADCHAR:
        case WM_DEADCHAR:
            continue;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_NCLBUTTONDOWN:
        case WM_NCRBUTTONDOWN:
            if (LevelOf(msg.hwnd) < 0)
            {
                g_pm.done = true;
                continue;
            }
            break;
        default:
            break;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    CloseFrom(0);
    const UINT result = g_pm.result;
    HWND owner_hwnd = g_pm.owner;
    g_pm.active = false;
    ::SendMessageW(owner_hwnd, WM_EXITMENULOOP, TRUE, 0);
    if (result != 0 && ::IsWindow(owner_hwnd))
        ::PostMessageW(owner_hwnd, WM_COMMAND, MAKEWPARAM(result, 0), 0);
    return true;
}
