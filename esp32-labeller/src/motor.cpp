#include "motor.h"
#include "config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// ─────────────────────────────────────────────────────────────────────────────
// Internal state
// ─────────────────────────────────────────────────────────────────────────────
static hw_timer_t       *g_timer      = nullptr;
static volatile bool     g_running    = false;
static volatile bool     g_step_high  = false;
static volatile int32_t  g_steps_done = 0;
static volatile int32_t  g_steps_target = -1;  // -1 = run until stopped
static void             (*g_cb)()     = nullptr;

static portMUX_TYPE      g_mux        = portMUX_INITIALIZER_UNLOCKED;

// ─────────────────────────────────────────────────────────────────────────────
// Timer ISR – toggles STEP pin; counts complete step cycles
// ─────────────────────────────────────────────────────────────────────────────
static void IRAM_ATTR timer_isr() {
    portENTER_CRITICAL_ISR(&g_mux);
    if (!g_running) {
        portEXIT_CRITICAL_ISR(&g_mux);
        return;
    }

    if (!g_step_high) {
        // Rising edge
        GPIO.out_w1ts = (1UL << PIN_STEP);
        g_step_high   = true;
    } else {
        // Falling edge – one step complete
        GPIO.out_w1tc = (1UL << PIN_STEP);
        g_step_high   = false;
        g_steps_done++;

        if (g_steps_target > 0 && g_steps_done >= g_steps_target) {
            g_running = false;
            timerAlarmDisable(g_timer);
            if (g_cb) g_cb();
        }
    }
    portEXIT_CRITICAL_ISR(&g_mux);
}

// ─────────────────────────────────────────────────────────────────────────────
void motor_init() {
    pinMode(PIN_STEP,   OUTPUT);
    pinMode(PIN_DIR,    OUTPUT);
    pinMode(PIN_ENABLE, OUTPUT);

    digitalWrite(PIN_STEP,   LOW);
    digitalWrite(PIN_DIR,    HIGH);
    digitalWrite(PIN_ENABLE, HIGH);   // Disable on startup

    // Timer 0, divider 80 → 1 MHz tick (1 µs resolution)
    g_timer = timerBegin(0, 80, true);
    timerAttachInterrupt(g_timer, timer_isr, true);
    // Alarm set when motor_set_freq / motor_run_steps is called
}

void motor_enable(bool en) {
    // Most drivers: active-LOW enable
    digitalWrite(PIN_ENABLE, en ? LOW : HIGH);
    if (en) delay(MOTOR_ENABLE_DELAY);
}

void motor_set_dir(bool forward) {
    digitalWrite(PIN_DIR, forward ? HIGH : LOW);
    delayMicroseconds(5);   // Direction setup time
}

bool motor_get_dir() {
    return (digitalRead(PIN_DIR) == HIGH);
}

// Internal: program timer for a step frequency
// Each complete step = 2 timer ticks (high half + low half)
static void _set_timer_freq(uint32_t freq_hz) {
    if (freq_hz < STEP_FREQ_MIN) freq_hz = STEP_FREQ_MIN;
    if (freq_hz > STEP_FREQ_MAX) freq_hz = STEP_FREQ_MAX;

    // Half-period in µs (timer ticks at 1 MHz)
    uint64_t half_period = 500000UL / freq_hz;
    if (half_period < STEP_PULSE_US) half_period = STEP_PULSE_US;

    timerAlarmWrite(g_timer, half_period, true);
}

void motor_set_freq(uint32_t freq_hz) {
    portENTER_CRITICAL(&g_mux);
    if (freq_hz == 0) {
        g_running = false;
        timerAlarmDisable(g_timer);
        GPIO.out_w1tc = (1UL << PIN_STEP);
        g_step_high   = false;
    } else {
        _set_timer_freq(freq_hz);
        g_steps_target = -1;
        g_running      = true;
        timerAlarmEnable(g_timer);
    }
    portEXIT_CRITICAL(&g_mux);
}

void motor_run_steps(uint32_t steps, uint32_t freq_hz, void (*completion_cb)()) {
    portENTER_CRITICAL(&g_mux);
    g_steps_done   = 0;
    g_steps_target = (int32_t)steps;
    g_cb           = completion_cb;
    _set_timer_freq(freq_hz);
    g_running      = true;
    timerAlarmEnable(g_timer);
    portEXIT_CRITICAL(&g_mux);
}

void motor_stop() {
    portENTER_CRITICAL(&g_mux);
    g_running = false;
    timerAlarmDisable(g_timer);
    GPIO.out_w1tc = (1UL << PIN_STEP);
    g_step_high   = false;
    portEXIT_CRITICAL(&g_mux);
}

bool motor_is_running() {
    return g_running;
}

int32_t motor_steps_done() {
    return g_steps_done;
}

void motor_steps_reset() {
    portENTER_CRITICAL(&g_mux);
    g_steps_done = 0;
    portEXIT_CRITICAL(&g_mux);
}
