#pragma once

#include <Arduino.h>

// IR distance sensor with an LED we switch on and off. Reads the voltage with
// the LED off (ambient light) and on (ambient + reflection); the difference is
// the reflection alone, which grows as an obstacle gets closer.
// Non-blocking: call update() every loop()
//
// Against the other bot's blinking IR LED (12/14: false walls when the bots face each other):
//  - the LED-off wait is random (SETTLE_MS..+JITTER_MS), so our blinking can't stay in step
//    with the other bot's, which blinks at almost the same rate
//  - delta() is the smaller of the last 2 readings, so a wall only counts when 2 readings
//    in a row are above the threshold. A real wall reads high every time; the other bot's
//    blink rarely lines up twice in a row. Costs one reading (~100 ms) before a wall counts.
class Distance {
public:
    Distance(uint8_t adcPin, uint8_t ledPin) : adcPin_(adcPin), ledPin_(ledPin) {}

    void begin() {
        pinMode(ledPin_, OUTPUT);
        digitalWrite(ledPin_, LOW);
        analogReadResolution(12);
        analogSetPinAttenuation(adcPin_, ADC_2_5db);   // ~0-1.25 V range: 0 dB topped out near 0.95 V, too close to the wall threshold
    }

    // off: the IR LED stays dark and delta() reads 0, so we don't blink into another bot's
    // distance sensor. Turning it back on starts a fresh measurement (first reading ~100 ms later).
    void setEnabled(bool on) {
        if (on == enabled_) return;
        enabled_ = on;
        digitalWrite(ledPin_, LOW);
        step_ = 0;
        delta_ = 0;
        lastRaw_ = 0;
    }
    bool enabled() const { return enabled_; }

    // advances the measurement; returns true when a new reading is ready (~every 100 ms)
    bool update() {
        if (!enabled_) return false;
        switch (step_) {
        case 0:                                   // start: LED off, let the reading settle
            digitalWrite(ledPin_, LOW);
            stepStart_ = millis();
            offWaitMs_ = SETTLE_MS + random(0, JITTER_MS + 1);
            step_ = 1;
            break;
        case 1:                                   // after 50 ms: read ambient light, LED on
            if (millis() - stepStart_ >= offWaitMs_) {
                off_ = readVoltage();
                digitalWrite(ledPin_, HIGH);
                stepStart_ = millis();
                step_ = 2;
            }
            break;
        case 2:                                   // after 50 ms: read with LED on
            if (millis() - stepStart_ >= SETTLE_MS) {
                float raw = readVoltage() - off_;
                delta_ = min(raw, lastRaw_);   // 2 in a row (see top)
                lastRaw_ = raw;
                digitalWrite(ledPin_, LOW);
                step_ = 0;
                return true;
            }
            break;
        }
        return false;
    }

    // on - off voltage, in volts (bigger = closer): the smaller of the last 2 readings
    float delta() const { return delta_; }
    // the latest single reading, unfiltered (for debugging)
    float rawDelta() const { return lastRaw_; }

private:
    static constexpr unsigned long SETTLE_MS = 50;
    static constexpr unsigned long JITTER_MS = 30;   // LED-off wait is SETTLE_MS + 0..JITTER_MS
    static constexpr int SAMPLES = 12;

    // averaged input voltage in volts
    float readVoltage() {
        uint32_t sum = 0;
        for (int i = 0; i < SAMPLES; i++) sum += analogReadMilliVolts(adcPin_);
        return sum / (float)SAMPLES / 1000.0f;
    }

    uint8_t adcPin_;
    uint8_t ledPin_;
    bool enabled_ = true;
    int step_ = 0;               // 0 = start, 1 = LED off and settling, 2 = LED on and settling
    unsigned long stepStart_ = 0;
    float off_ = 0;
    float delta_ = 0;
    float lastRaw_ = 0;
    unsigned long offWaitMs_ = SETTLE_MS;
};