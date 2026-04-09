#pragma once
#include <Arduino.h>

// ─────────────────────────────────────────────────────────────────────────────
// Sensor abstraction with hardware debouncing via periodic polling
// ─────────────────────────────────────────────────────────────────────────────

struct Sensor {
    uint8_t  pin;
    bool     activeHigh;    // true if HIGH = detected
    uint32_t debounceMs;

    // Internal state – do not touch
    bool     _raw;
    bool     _stable;
    bool     _last;
    bool     _risingEdge;
    bool     _fallingEdge;
    uint32_t _lastChangeMs;
};

void sensor_init(Sensor &s, uint8_t pin, bool activeHigh, uint32_t debounceMs);
void sensor_update(Sensor &s);          // Call regularly (e.g. every 1 ms)

bool sensor_active(const Sensor &s);    // Current debounced state
bool sensor_rose(Sensor &s);            // True once on rising edge (clears on read)
bool sensor_fell(Sensor &s);            // True once on falling edge (clears on read)
