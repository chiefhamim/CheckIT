// IconFont.cpp: shared icon font detection and glyph availability checks (see IconFont.h)
#include "stdafx.h"
#include "IconFont.h"
#include "D2D1Support.h"
#include <dwrite.h>
#include <wrl/client.h>
#include <mutex>
#include <string>
#include <unordered_map>

using Microsoft::WRL::ComPtr;

namespace CheckitIconFont
{
namespace
{
    int CALLBACK EnumFontFamilyProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lParam)
    {
        *reinterpret_cast<bool*>(lParam) = true;
        return 0;
    }

    bool ForceNoIconFontEnv()
    {
        wchar_t buf[16]{};
        const DWORD len = ::GetEnvironmentVariableW(L"CHECKIT_FORCE_NO_ICON_FONT", buf, static_cast<DWORD>(_countof(buf)));
        return len > 0 && len < _countof(buf) && buf[0] != L'0' && buf[0] != L'\0';
    }

    struct State
    {
        std::mutex lock;
        bool initialized{};
        Kind kind{ Kind::None };
        std::wstring family;
        ComPtr<IDWriteFont> dwrite_font;
        std::unordered_map<wchar_t, bool> glyph_cache;
    };

    State& GetState()
    {
        static State s;
        return s;
    }

    bool TryDWriteFont(const wchar_t* family_name, ComPtr<IDWriteFont>& out_font)
    {
        out_font.Reset();
        if (!CDWriteSupport::CheckSupport())
            return false;
        try
        {
            IDWriteFactory* factory = CDWriteSupport::GetFactory();
            ComPtr<IDWriteFontCollection> collection{};
            if (factory == nullptr || FAILED(factory->GetSystemFontCollection(&collection, FALSE)))
                return false;
            UINT32 index{};
            BOOL exists{};
            if (FAILED(collection->FindFamilyName(family_name, &index, &exists)) || !exists)
                return false;
            ComPtr<IDWriteFontFamily> family{};
            if (FAILED(collection->GetFontFamily(index, &family)))
                return false;
            return SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &out_font))
                && out_font != nullptr;
        }
        catch (...)
        {
            out_font.Reset();
            return false;
        }
    }

    void EnsureInitialized(State& s)
    {
        if (s.initialized)
            return;
        s.initialized = true;
        if (ForceNoIconFontEnv())
        {
            s.kind = Kind::None;
            s.family.clear();
            return;
        }

        const wchar_t* const candidates[]{ L"Segoe Fluent Icons", L"Segoe MDL2 Assets" };
        const Kind kinds[]{ Kind::Fluent, Kind::Mdl2 };
        for (size_t i = 0; i < _countof(candidates); i++)
        {
            const bool gdi_ok = IsGdiFontInstalled(candidates[i]);
            ComPtr<IDWriteFont> dw_font;
            const bool dw_ok = TryDWriteFont(candidates[i], dw_font);
            if (gdi_ok || dw_ok)
            {
                s.kind = kinds[i];
                s.family = candidates[i];
                s.dwrite_font = dw_font;
                return;
            }
        }
    }

    bool CheckGdiGlyph(const std::wstring& family, wchar_t glyph)
    {
        if (family.empty() || glyph == 0)
            return false;
        HDC hdc = ::GetDC(nullptr);
        if (hdc == nullptr)
            return false;
        LOGFONTW lf{};
        lf.lfHeight = -16;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, family.c_str(), _TRUNCATE);
        HFONT font = ::CreateFontIndirectW(&lf);
        bool has = false;
        if (font != nullptr)
        {
            HGDIOBJ old = ::SelectObject(hdc, font);
            WORD index = 0xFFFF;
            if (::GetGlyphIndicesW(hdc, &glyph, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == 1)
                has = (index != 0xFFFF);
            ::SelectObject(hdc, old);
            ::DeleteObject(font);
        }
        ::ReleaseDC(nullptr, hdc);
        return has;
    }
}

    bool IsGdiFontInstalled(const wchar_t* family_name)
    {
        if (family_name == nullptr || family_name[0] == L'\0')
            return false;
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, family_name, _TRUNCATE);
        bool found = false;
        HDC hdc = ::GetDC(nullptr);
        if (hdc != nullptr)
        {
            ::EnumFontFamiliesExW(hdc, &lf, EnumFontFamilyProc, reinterpret_cast<LPARAM>(&found), 0);
            ::ReleaseDC(nullptr, hdc);
        }
        return found;
    }

    Kind GetKind()
    {
        State& s = GetState();
        std::lock_guard<std::mutex> guard(s.lock);
        EnsureInitialized(s);
        return s.kind;
    }

    bool HasIconFont()
    {
        return GetKind() != Kind::None;
    }

    bool IsFluent()
    {
        return GetKind() == Kind::Fluent;
    }

    const wchar_t* FamilyName()
    {
        State& s = GetState();
        std::lock_guard<std::mutex> guard(s.lock);
        EnsureInitialized(s);
        return s.family.c_str();
    }

    bool HasGlyph(wchar_t glyph)
    {
        if (glyph == 0)
            return false;
        State& s = GetState();
        std::lock_guard<std::mutex> guard(s.lock);
        EnsureInitialized(s);
        if (s.kind == Kind::None)
            return false;
        auto it = s.glyph_cache.find(glyph);
        if (it != s.glyph_cache.end())
            return it->second;
        bool has = false;
        if (s.dwrite_font != nullptr)
        {
            BOOL exists{};
            has = SUCCEEDED(s.dwrite_font->HasCharacter(glyph, &exists)) && exists != FALSE;
        }
        else
        {
            has = CheckGdiGlyph(s.family, glyph);
        }
        s.glyph_cache[glyph] = has;
        return has;
    }

    bool CreateGdiFont(CFont& out_font, int pixel_height)
    {
        if (out_font.GetSafeHandle() != nullptr)
            out_font.DeleteObject();
        const wchar_t* family = FamilyName();
        if (family == nullptr || family[0] == L'\0')
            return false;
        LOGFONTW lf{};
        lf.lfHeight = -abs(pixel_height);
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, family, _TRUNCATE);
        return out_font.CreateFontIndirectW(&lf) != FALSE && out_font.GetSafeHandle() != nullptr;
    }
}
