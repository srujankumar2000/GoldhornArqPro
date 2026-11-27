#include "net_log.h"

#include <LittleFS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <cstdio>

namespace goldhorn {

namespace {

constexpr const char* kCurPath  = "/wifi.log";
constexpr const char* kPrevPath = "/wifi.prev.log";
constexpr size_t kMaxFileBytes  = 48 * 1024;  // 48 KB current + 48 KB previous = 96 KB max
constexpr size_t kRamFlushThreshold = 512;
constexpr uint32_t kFlushIntervalMs = 3000;

bool gMounted = false;
volatile bool gHasPendingLog = false;
String gRamBuf;
uint32_t gLastFlushMs = 0;
SemaphoreHandle_t gBufMutex = nullptr;

bool lockBuf(TickType_t ticks = pdMS_TO_TICKS(15)) {
    return gBufMutex && xSemaphoreTake(gBufMutex, ticks) == pdTRUE;
}

void unlockBuf() {
    if (gBufMutex) xSemaphoreGive(gBufMutex);
}

}  // namespace

bool NetLog::begin() {
    if (gMounted) return true;
    if (!gBufMutex) {
        gBufMutex = xSemaphoreCreateMutex();
    }
    gRamBuf.reserve(1024);

    if (!LittleFS.begin(true /* formatOnFail */)) {
        Serial.println("[LOG] ERROR: LittleFS mount failed!");
        return false;
    }
    gMounted = true;
    gLastFlushMs = millis();
    // Ensure both files exist so Arduino-ESP32 VFS never prints harmless open() errors
    if (!LittleFS.exists(kPrevPath)) {
        File f = LittleFS.open(kPrevPath, "w");
        if (f) f.close();
    }
    if (!LittleFS.exists(kCurPath)) {
        File f = LittleFS.open(kCurPath, "w");
        if (f) f.close();
    }
    Serial.printf("[LOG] LittleFS mounted (stored logs: %u bytes)\n", static_cast<unsigned>(totalBytes()));
    return true;
}

void NetLog::logLine(const char* tag, const char* msg) {
    char prefix[32];
    const uint32_t ms = millis();
    const uint32_t sec = ms / 1000;
    const uint32_t rem = ms % 1000;
    snprintf(prefix, sizeof(prefix), "[%lu.%03lu][%s] ",
             static_cast<unsigned long>(sec),
             static_cast<unsigned long>(rem),
             tag ? tag : "SYS");

    Serial.print(prefix);
    Serial.println(msg ? msg : "");

    if (!gMounted) return;

    // Thread-safe RAM append (safe from Wi-Fi sys_evt on Core 0 and main loop on Core 1; never stalls on flash!)
    if (lockBuf()) {
        if (gRamBuf.length() > 4096) {
            gRamBuf.remove(0, 1024);
        }
        gRamBuf += prefix;
        if (msg) gRamBuf += msg;
        gRamBuf += '\n';
        gHasPendingLog = true;
        unlockBuf();
    }
}

void NetLog::logf(const char* tag, const char* fmt, ...) {
    char line[224];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    logLine(tag, line);
}

void NetLog::loop() {
    if (!gMounted || !gHasPendingLog) return;
    size_t pending = 0;
    if (lockBuf(0)) {
        pending = gRamBuf.length();
        gHasPendingLog = (pending > 0);
        unlockBuf();
    }
    if (pending == 0) return;
    if (pending >= kRamFlushThreshold || static_cast<uint32_t>(millis() - gLastFlushMs) >= kFlushIntervalMs) {
        flushNow();
    }
}

void NetLog::rotateIfNeeded() {
    if (!LittleFS.exists(kCurPath)) return;
    File f = LittleFS.open(kCurPath, "r");
    if (!f) return;
    const size_t sz = f.size();
    f.close();
    if (sz >= kMaxFileBytes) {
        if (LittleFS.exists(kPrevPath)) {
            LittleFS.remove(kPrevPath);
        }
        LittleFS.rename(kCurPath, kPrevPath);
    }
}

void NetLog::flushNow() {
    if (!gMounted) return;
    String batch;
    if (lockBuf(pdMS_TO_TICKS(50))) {
        if (gRamBuf.length() > 0) {
            batch = gRamBuf;
            gRamBuf.clear();
        }
        gHasPendingLog = false;
        unlockBuf();
    }
    if (batch.length() == 0) return;

    gLastFlushMs = millis();

    rotateIfNeeded();
    File f = LittleFS.open(kCurPath, "a");
    if (!f) {
        Serial.println("[LOG] WARN: Failed to open /wifi.log for append");
        return;
    }
    f.print(batch);
    f.close();
}

size_t NetLog::totalBytes() {
    if (!gMounted) return 0;
    size_t total = 0;
    if (lockBuf()) {
        total = gRamBuf.length();
        unlockBuf();
    }
    if (LittleFS.exists(kPrevPath)) {
        File f = LittleFS.open(kPrevPath, "r");
        if (f) { total += f.size(); f.close(); }
    }
    if (LittleFS.exists(kCurPath)) {
        File f = LittleFS.open(kCurPath, "r");
        if (f) { total += f.size(); f.close(); }
    }
    return total;
}

String NetLog::readAll() {
    flushNow();
    String out;
    if (!gMounted) return String("(LittleFS not mounted)\n");

    const size_t sz = totalBytes();
    // Cap returned string to last ~28 KB so mobile browser loads fast
    constexpr size_t kMaxReturnBytes = 28 * 1024;
    out.reserve(min(sz + 64, kMaxReturnBytes + 64));

    auto appendFileChunked = [&](File& f) {
        char buf[512];
        while (f.available()) {
            const size_t n = f.readBytes(buf, sizeof(buf) - 1);
            if (n == 0) break;
            buf[n] = '\0';
            out += buf;
        }
    };

    if (LittleFS.exists(kPrevPath) && sz <= kMaxReturnBytes) {
        File f = LittleFS.open(kPrevPath, "r");
        if (f) {
            appendFileChunked(f);
            f.close();
        }
    }

    if (LittleFS.exists(kCurPath)) {
        File f = LittleFS.open(kCurPath, "r");
        if (f) {
            const size_t fsz = f.size();
            if (fsz > kMaxReturnBytes) {
                f.seek(fsz - kMaxReturnBytes);
                out += "...(older lines trimmed)...\n";
            }
            appendFileChunked(f);
            f.close();
        }
    }

    if (out.length() == 0) {
        out = "(No Wi-Fi logs recorded yet)\n";
    }
    return out;
}

void NetLog::clear() {
    if (lockBuf()) {
        gRamBuf.clear();
        unlockBuf();
    }
    if (!gMounted) return;
    if (LittleFS.exists(kCurPath)) LittleFS.remove(kCurPath);
    if (LittleFS.exists(kPrevPath)) LittleFS.remove(kPrevPath);
    logLine("LOG", "Logs cleared by user");
    flushNow();
}

void NetLog::dumpToSerial() {
    Serial.println("\n===== STORED WIFI & DSP LOGS =====");
    Serial.print(readAll());
    Serial.println("==================================\n");
}

}  // namespace goldhorn
