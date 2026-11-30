#pragma once
#include <string>

// Hidden test switch: CheckIT.exe --render-settings <outdir> [--config <config.ini>]
// Renders every page of the settings window off-screen (PrintWindow) at 96 and 144 DPI, light and dark, English and
// Simplified Chinese, and writes <outdir>\settings_<page>_<theme>_<dpi>_<lang>[_full].png plus settings-render.log.
// The "_full" images are taken with a window tall enough for the whole page (no scrolling). Nothing is written to the
// settings (the window is never closed with OK / Apply) and no main window, tray icon or hardware library is created
// (the same start-up as --render-test, see CTrafficMonitorApp::RunRenderTest).
class CSettingsRender
{
public:
    static bool ParseCommandLine(std::wstring& out_dir, std::wstring& config_path);
    static bool IsRequested();
    static int Run(const std::wstring& out_dir);
};
