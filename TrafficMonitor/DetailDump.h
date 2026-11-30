// DetailDump.h: a hidden diagnostic switch that checks the flyout data layer on a real PC without any UI.
//
//   CheckIT.exe --dump-details <file> [--config <config.ini>] [--history <history_traffic.dat>]
//               [--import <TrafficMonitor history_traffic.dat>] [--ticks <n>] [--log <folder>]
//
// Marks every flyout open, runs <n> (default 4) monitor ticks one second apart on this thread (its own
// LibreHardwareMonitor instance in the full build, with the detail snapshot on), waits for the static information,
// then writes <file> (UTF-8): every CDetailData field one per line ("cpu.vendor = AMD", "<invalid>" when it has no
// source), the usage summary, and the plain-text reports of every device (DetailFormat.h).
// --history  the usage history to read instead of the config folder's history_traffic.dat.
// --import   merges that TrafficMonitor file into the --history file first (CUsageHistory::ImportTrafficMonitorHistory)
//            and saves it; refused without --history, so the real history is never written by a test.
// --log      also runs the CSV readings log (ReadingsLog.h) into that folder, one line per tick, all columns, and
//            lists the file it wrote. Only theApp's readings the dump has are filled (no main window: mostly empty cells).
// No main window, tray icon, taskbar window or single-instance check; settings are read, never written.
// Exit code 0 = written, 1 = the file could not be written or the arguments are wrong.
#pragma once
#include <string>

class CDetailDump
{
public:
    struct Options
    {
        std::wstring out_file;
        std::wstring config_path;
        std::wstring history_path;
        std::wstring import_path;
        std::wstring log_folder;
        int ticks{ 4 };
    };
    // True when the command line asks for the dump
    static bool ParseCommandLine(Options& options);
    // theApp is set up (settings, language). Returns the process exit code.
    static int Run(const Options& options);
};
