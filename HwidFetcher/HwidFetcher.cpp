// HwidFetcher.cpp
// Customer-facing tool: prints this machine's VMProtect Hardware ID.
//
// IMPORTANT: protect this EXE with VMProtect before shipping. An unprotected
// build returns the placeholder "myhwid" instead of the real hardware ID
// (VMProtect replaces the SDK call body only during protection).
//
// Build: x64 Release, links VMProtectSDK64.lib (auto-linked by VMProtectSDK.h)
#include <windows.h>
#include "VMProtectSDK.h"
#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    bool pause = true;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--no-pause")
            pause = false;
    }

    int len = VMProtectGetCurrentHWID(nullptr, 0);
    if (len <= 0) {
        std::printf("Failed to read Hardware ID (error %d).\n", len);
        return 1;
    }

    std::vector<char> buf((size_t)len + 1, 0);
    int written = VMProtectGetCurrentHWID(buf.data(), (int)buf.size());
    if (written <= 0) {
        std::printf("Failed to read Hardware ID (error %d).\n", written);
        return 1;
    }

    std::string hwid(buf.data());
    while (!hwid.empty() && (hwid.back() == '\n' || hwid.back() == '\r' || hwid.back() == ' '))
        hwid.pop_back();

    std::printf("Hardware ID (send this to the vendor to activate):\n\n%s\n\n", hwid.c_str());

    if (pause) {
        std::printf("Press Enter to exit...");
        std::getchar();
    }
    return 0;
}
