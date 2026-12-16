#pragma once

#include <3ds.h>
#include <cstdio>

namespace pwx::platform {
// Transfer screens use the bottom text console. Flush and wait for an LCD
// refresh before doing synchronous SD I/O; otherwise the prompt can remain
// visible for the entire operation and look like a hang.
inline void showTransferProgress(const char* heading, const char* detail) {
    consoleClear();
    std::printf("OpenWalker\n\n%s\n\n%s\n\nThis may take a minute.\nPlease do not power off the system.\n", heading, detail);
    std::fflush(stdout);
    gfxFlushBuffers();
    gspWaitForVBlank();
}
}
