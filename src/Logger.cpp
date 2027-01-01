#include "Logger.h"

#include <Arduino.h>
#include <stdio.h>

#include <mutex>

static std::mutex gLogMutex;

void logLine(const char* format, ...) {
  char message[160];
  va_list args;
  va_start(args, format);
  vsnprintf(message, sizeof(message), format, args);
  va_end(args);

  std::lock_guard<std::mutex> lock(gLogMutex);
  Serial.printf("[%7lu] %s\n", (unsigned long)millis(), message);
}
