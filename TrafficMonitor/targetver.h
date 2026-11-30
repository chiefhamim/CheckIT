#pragma once

// 包括 SDKDDKVer.h 将定义可用的最高版本的 Windows 平台。

// 如果要为以前的 Windows 平台生成应用程序，请包括 WinSDKVer.h，并将
// 将 _WIN32_WINNT 宏设置为要支持的平台，然后再包括 SDKDDKVer.h。

// Build against the Windows 10 API set (this is what SDKDDKVer.h selected implicitly before;
// it is spelled out so the target does not drift with the SDK). APIs newer than Windows 10 1507
// are still guarded by runtime version checks or loaded dynamically.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00     // _WIN32_WINNT_WIN10
#endif
#ifndef WINVER
#define WINVER _WIN32_WINNT
#endif

#include <SDKDDKVer.h>
