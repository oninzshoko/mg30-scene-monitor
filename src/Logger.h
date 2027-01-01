#pragma once
#include <stdarg.h>

// Prints one line to serial, prefixed with the current time in ms.
// Safe to call from more than one task.
void logLine(const char* format, ...);
