// IconFont.h: shared Segoe Fluent Icons -> Segoe MDL2 Assets -> none detection and per-glyph checks.
//
// Windows 11 ships "Segoe Fluent Icons", Windows 10 ships "Segoe MDL2 Assets", and Windows 7 / 8 / 8.1
// ship neither. Both GDI (CreateFont) and DirectWrite silently map a missing face to another font,
// turning PUA icon code points into boxes or wrong characters. Use this helper so missing icon fonts
// and missing single glyphs draw nothing instead of a box.
//
// Testing: set environment variable CHECKIT_FORCE_NO_ICON_FONT=1 to force the "no icon font" path.
#pragma once
#include "afxwin.h"

namespace CheckitIconFont
{
    enum class Kind
    {
        None,
        Mdl2,
        Fluent
    };

    // Detects the best installed icon font once per process (Fluent -> MDL2 -> None).
    Kind GetKind();
    bool HasIconFont();
    bool IsFluent();
    // "Segoe Fluent Icons", "Segoe MDL2 Assets", or "" when none is installed.
    const wchar_t* FamilyName();

    // True only when an icon font is installed and actually contains `glyph`.
    bool HasGlyph(wchar_t glyph);

    // Creates a GDI icon font of `pixel_height` px. When no icon font is installed, leaves `out_font`
    // empty (null handle) and returns false so callers never draw with a substituted font.
    bool CreateGdiFont(CFont& out_font, int pixel_height);

    // Checks via EnumFontFamiliesExW whether a GDI font family is installed on this system.
    bool IsGdiFontInstalled(const wchar_t* family_name);
}
