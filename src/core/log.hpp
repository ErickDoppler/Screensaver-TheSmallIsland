// Diagnostics. Goes to the debugger and stderr, and to a file when --log asks.
#pragma once

namespace mc {

void logSetFile(const char* path);
void logMessage(const char* fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void logFlush();

}  // namespace mc
