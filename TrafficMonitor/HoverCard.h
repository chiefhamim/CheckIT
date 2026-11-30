// HoverCard.h: the card that shows when the mouse rests on the taskbar window (a ring / tile of the modern styles,
// or anywhere on the classic layout). A live mini-dashboard on the Windows 11 acrylic: a usage ring and the device
// name, a 60 s sparkline, a grid of key readings. It never takes the focus or the mouse.
#pragma once
#include "DetailData.h"
#include <string>

namespace CheckitHoverCard
{
    enum class Kind { Device, Summary };

    // Shows (or moves) the card for `device` next to `anchor` (the hovered group, screen px).
    // Summary: the classic layout's readings (no single device).
    void Show(HWND owner, Kind kind, DetailDevice device, int group, const CRect& anchor, bool click_hint);
    void Refresh();         // after every monitor tick: records the histories it keeps, repaints when visible
    void Hide();
    bool IsVisible();

    // Test render (--render-settings): the card on a solid background, to a PNG at 96 or 144 DPI
    bool RenderToFile(Kind kind, DetailDevice device, bool light, UINT dpi, const std::wstring& path);
}
