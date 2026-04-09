#include "sensors.h"

void sensor_init(Sensor &s, uint8_t pin, bool activeHigh, uint32_t debounceMs) {
    s.pin           = pin;
    s.activeHigh    = activeHigh;
    s.debounceMs    = debounceMs;
    s._raw          = false;
    s._stable       = false;
    s._last         = false;
    s._risingEdge   = false;
    s._fallingEdge  = false;
    s._lastChangeMs = 0;

    // GPIO 34/35/36/39 are input-only, no internal pull-up
    if (pin >= 34 && pin <= 39) {
        pinMode(pin, INPUT);
    } else {
        pinMode(pin, activeHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
    }
}

void sensor_update(Sensor &s) {
    bool raw = (digitalRead(s.pin) == HIGH);
    bool active = s.activeHigh ? raw : !raw;

    uint32_t now = millis();

    if (active != s._last) {
        s._last         = active;
        s._lastChangeMs = now;
    }

    if ((now - s._lastChangeMs) >= s.debounceMs) {
        bool prev   = s._stable;
        s._stable   = active;

        if (!prev && s._stable)  s._risingEdge  = true;
        if (prev  && !s._stable) s._fallingEdge = true;
    }
}

bool sensor_active(const Sensor &s) {
    return s._stable;
}

bool sensor_rose(Sensor &s) {
    if (s._risingEdge) { s._risingEdge = false; return true; }
    return false;
}

bool sensor_fell(Sensor &s) {
    if (s._fallingEdge) { s._fallingEdge = false; return true; }
    return false;
}
