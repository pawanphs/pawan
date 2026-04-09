#pragma once

// ─────────────────────────────────────────────────────────────────────────────
// Hardware Pin Assignments
// ─────────────────────────────────────────────────────────────────────────────

// Sensors (active LOW, internal pull-up)
#define PIN_PRODUCT_SENSOR   34   // Product presence detector (NPN: pull-up external)
#define PIN_GAP_SENSOR       35   // Label gap / eye-mark sensor on liner

// Conveyor encoder (quadrature)
#define PIN_ENC_A            32
#define PIN_ENC_B            33

// Servo / stepper driver (pulse-direction interface)
#define PIN_STEP             25   // Step pulse  (3.3 V → opto-coupler or level-shift to 5 V)
#define PIN_DIR              26   // Direction   HIGH = forward
#define PIN_ENABLE           27   // Enable      active-LOW on most drivers

// Operator interface
#define PIN_BTN_START        4    // Start / Stop toggle
#define PIN_BTN_MODE         5    // Switch Fixed ↔ Encoder mode
#define PIN_BTN_UP           18   // Parameter increment
#define PIN_BTN_DOWN         19   // Parameter decrement

// I²C OLED (128×64, SSD1306)
#define PIN_SDA              21
#define PIN_SCL              22

// Status indicator
#define PIN_LED              2    // On-board LED – blinks while running

// ─────────────────────────────────────────────────────────────────────────────
// Motor / Driver
// ─────────────────────────────────────────────────────────────────────────────
#define STEPS_PER_REV        6400   // Micro-steps per revolution of label motor shaft
#define STEP_PULSE_US        5      // Minimum step-pulse HIGH width (µs)
#define MOTOR_ENABLE_DELAY   10     // ms to wait after enabling driver

// Frequency limits (Hz) for the step pulse generator
#define STEP_FREQ_MIN        200
#define STEP_FREQ_MAX        50000

// ─────────────────────────────────────────────────────────────────────────────
// Default operating parameters (all editable via buttons / serial)
// ─────────────────────────────────────────────────────────────────────────────

// Fixed mode
#define DEF_FIXED_DELAY_MS       200    // Delay after product detect before dispensing
#define DEF_LABEL_STEPS          3200   // Steps to dispense one label (fixed mode)
#define DEF_MOTOR_FREQ_HZ        5000   // Step frequency in fixed mode

// Encoder mode
#define DEF_ENC_TRIGGER_COUNTS   200    // Encoder counts after product detect → start dispense
#define DEF_ENC_COUNTS_PER_LABEL 400    // Encoder counts per label length (for speed sync)
#define DEF_SPEED_RATIO          1000   // Label motor steps per conveyor encoder pulse (×0.001)
                                        // e.g. 1000 → 1.000 steps/pulse

// Sensor debounce
#define PRODUCT_DEBOUNCE_MS      20
#define GAP_DEBOUNCE_MS          5

// ─────────────────────────────────────────────────────────────────────────────
// Safety & error thresholds
// ─────────────────────────────────────────────────────────────────────────────
#define MAX_DISPENSE_STEPS   50000  // If motor runs this many steps without seeing gap → jam
#define SENSOR_STUCK_MS      5000   // If product sensor held for this long → stuck product alarm
#define JAM_RETRY_COUNT      3      // Number of retries before latching fault

// ─────────────────────────────────────────────────────────────────────────────
// NVS namespace
// ─────────────────────────────────────────────────────────────────────────────
#define NVS_NAMESPACE        "labeller"

// ─────────────────────────────────────────────────────────────────────────────
// FreeRTOS priorities & stack sizes
// ─────────────────────────────────────────────────────────────────────────────
#define TASK_PRIORITY_MOTOR    5
#define TASK_PRIORITY_SENSOR   4
#define TASK_PRIORITY_CONTROL  3
#define TASK_PRIORITY_DISPLAY  1
#define TASK_PRIORITY_SERIAL   1

#define STACK_MOTOR    2048
#define STACK_SENSOR   2048
#define STACK_CONTROL  4096
#define STACK_DISPLAY  3072
#define STACK_SERIAL   3072
