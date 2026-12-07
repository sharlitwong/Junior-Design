#pragma once
#include <Arduino.h>
#include <stdarg.h>

// Run log: keeps text lines in RAM during a run, so the bot can drive without the USB cable.
// Plug in afterward and type  d  (then Enter) in the serial monitor to print it.
//
// Usage:  runLog().clear();                    at the start of a run
//         runLog().add("step %d", n);          anywhere; each line gets the time since clear()
//         runLog().dump();                     print everything over Serial
//
// The log lives in RAM: it survives unplugging and replugging the cable,
// but NOT a reset or power-off.
class RunLog {
public:
    void clear() {
        begin();
        used_ = 0;
        dropped_ = 0;
        start_ = millis();
    }

    void add(const char* fmt, ...) {
        begin();
        if (!buf_) return;
        char line[200];
        int n = snprintf(line, sizeof(line), "%7.3f ", (millis() - start_) / 1000.0f);
        va_list args;
        va_start(args, fmt);
        n += vsnprintf(line + n, sizeof(line) - n, fmt, args);
        va_end(args);
        if (n > (int)sizeof(line) - 2) n = sizeof(line) - 2;
        line[n++] = '\n';
        if (used_ + n > size_) { dropped_++; return; }   // full: keep the start of the run
        memcpy(buf_ + used_, line, n);
        used_ += n;
    }

    void dump() {
        // main_rx sets the USB timeout to 0 so prints never stall a run; while dumping we
        // want the opposite (wait for the computer, drop nothing), then put it back
        Serial.setTxTimeoutMs(250);
        Serial.printf("\n===== RUN LOG: %u bytes, %u lines dropped (log full), buffer %u bytes =====\n",
                      (unsigned)used_, (unsigned)dropped_, (unsigned)size_);
        for (size_t i = 0; i < used_; i += 256) {   // small chunks so the USB buffer keeps up
            Serial.write((const uint8_t*)buf_ + i, min((size_t)256, used_ - i));
            Serial.flush();
        }
        Serial.println("===== END RUN LOG =====");
        Serial.flush();
        Serial.setTxTimeoutMs(0);
    }

private:
    char*  buf_ = nullptr;
    size_t size_ = 0;
    size_t used_ = 0;
    size_t dropped_ = 0;
    unsigned long start_ = 0;

    void begin() {
        if (buf_) return;
        // PSRAM if the board has it turned on (room for many runs), otherwise normal RAM
        if (psramFound()) { size_ = 1024 * 1024; buf_ = (char*)ps_malloc(size_); }
        if (!buf_)        { size_ = 96 * 1024;   buf_ = (char*)malloc(size_); }
        if (!buf_) size_ = 0;
    }
};

// one shared log for main_rx.cpp and SoloNav
inline RunLog& runLog() {
    static RunLog log;
    return log;
}
