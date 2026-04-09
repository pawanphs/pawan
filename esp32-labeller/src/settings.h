#pragma once
#include <Arduino.h>

// ─────────────────────────────────────────────────────────────────────────────
// Operating mode
// ─────────────────────────────────────────────────────────────────────────────
enum class Mode : uint8_t {
    FIXED   = 0,   // Fixed delay + fixed step count
    ENCODER = 1    // Conveyor encoder driven
};

// ─────────────────────────────────────────────────────────────────────────────
// All user-adjustable parameters (persisted in NVS)
// ─────────────────────────────────────────────────────────────────────────────
struct Settings {
    Mode    mode;

    // ── Fixed mode ──────────────────────────────────────────────
    uint32_t fixedDelayMs;      // Delay after product sense → dispense start
    uint32_t labelSteps;        // Steps to run for one label
    uint32_t motorFreqHz;       // Label motor step frequency

    // ── Encoder mode ────────────────────────────────────────────
    int32_t  encTriggerCounts;  // Encoder counts after product → start dispense
    uint32_t speedRatio;        // Steps per encoder pulse (×0.001, i.e. fixed-point)
                                // speedRatio = 1000 → 1.0 step/pulse

    // ── Direction ───────────────────────────────────────────────
    bool     motorDir;          // true = forward

    // ── Counters (not persisted automatically – save explicitly) ─
    uint32_t labelCount;        // Lifetime label count
};

// Load from / save to NVS flash
void     settings_load(Settings &s);
void     settings_save(const Settings &s);
void     settings_reset(Settings &s);   // Factory defaults

const char *mode_name(Mode m);
