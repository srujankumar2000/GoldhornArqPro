#pragma once

#include <Arduino.h>
#include <cstdarg>

namespace goldhorn {

// Persistent flash logger (LittleFS /wifi.log + /wifi.prev.log rotation)
// Buffers in RAM and flushes non-blockingly so the UI/encoder loop never stalls.
class NetLog {
public:
    static bool begin();
    static void loop();          // Periodic non-blocking flash flush
    static void flushNow();      // Force flush (e.g., before opening Wi-Fi portal)

    static void logf(const char* tag, const char* fmt, ...);
    static void logLine(const char* tag, const char* msg);

    static String readAll();     // Returns previous + current log text
    static size_t totalBytes();
    static void clear();
    static void dumpToSerial();

private:
    static void rotateIfNeeded();
};

}  // namespace goldhorn
