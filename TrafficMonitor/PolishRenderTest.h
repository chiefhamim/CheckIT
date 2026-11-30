#pragma once
#include <string>

// Hidden visual render harness for the restyled dialogs (AboutDlg and NetworkInfoDlg):
//   CheckIT.exe --render-polish-test <outdir>
// Creates the dialogs hidden, renders them at 96 and 144 DPI in light and dark themes (including a long IPv6 and
// long adapter name stress dataset for NetworkInfoDlg), writes PNGs + dialogs_index.html, and returns exit code 0.
class CPolishRenderTest
{
public:
    static bool ParseCommandLine(std::wstring& out_dir);
    static int Run(const std::wstring& out_dir);
};
