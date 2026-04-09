#pragma once
#include <Arduino.h>

// ─────────────────────────────────────────────────────────────────────────────
// Step-pulse generator for servo / stepper driver
//
// Uses ESP32 hardware timer (timerGroup 0, timer 0) to generate precise
// step pulses at a variable frequency without blocking the CPU.
// ─────────────────────────────────────────────────────────────────────────────

void motor_init();
void motor_enable(bool en);

// Start continuous motion at freq Hz (0 = stop)
void motor_set_freq(uint32_t freq_hz);

// Run exactly n steps then stop; calls completion_cb() from ISR context
void motor_run_steps(uint32_t steps, uint32_t freq_hz, void (*completion_cb)() = nullptr);

void motor_stop();                     // Immediate stop
bool motor_is_running();

int32_t motor_steps_done();            // Steps completed in current move
void    motor_steps_reset();

void motor_set_dir(bool forward);
bool motor_get_dir();
