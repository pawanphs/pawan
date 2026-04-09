#pragma once
#include <Arduino.h>

// ─────────────────────────────────────────────────────────────────────────────
// Quadrature encoder on the main conveyor
// Uses PCNT (Pulse Counter) hardware peripheral for zero-CPU counting.
// ─────────────────────────────────────────────────────────────────────────────

void     encoder_init(uint8_t pinA, uint8_t pinB);
void     encoder_reset();

int32_t  encoder_get();                 // Absolute count (can be negative)
int32_t  encoder_get_and_reset();       // Atomic read + reset
float    encoder_speed_hz();            // Estimated pulse rate (Hz) – updated every 100 ms

// Called internally by PCNT overflow ISR – not for external use
void IRAM_ATTR encoder_overflow_isr(void *arg);
