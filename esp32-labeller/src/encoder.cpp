#include "encoder.h"
#include "config.h"
#include "driver/pcnt.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// PCNT unit used for the conveyor encoder
#define PCNT_UNIT   PCNT_UNIT_0
#define PCNT_LIMIT  32767   // Hardware 16-bit counter; accumulate overflow in software

static volatile int32_t  g_accum      = 0;   // Overflow accumulator
static SemaphoreHandle_t g_mutex      = nullptr;
static uint32_t          g_last_ts    = 0;
static int32_t           g_last_count = 0;
static float             g_speed_hz   = 0.0f;

void IRAM_ATTR encoder_overflow_isr(void *arg) {
    uint32_t status = 0;
    pcnt_get_event_status(PCNT_UNIT, &status);

    if (status & PCNT_EVT_H_LIM) g_accum += PCNT_LIMIT;
    if (status & PCNT_EVT_L_LIM) g_accum -= PCNT_LIMIT;
}

void encoder_init(uint8_t pinA, uint8_t pinB) {
    g_mutex = xSemaphoreCreateMutex();

    pcnt_config_t cfg = {
        .pulse_gpio_num  = pinA,
        .ctrl_gpio_num   = pinB,
        .lctrl_mode      = PCNT_MODE_REVERSE,   // B LOW  → count reverse
        .hctrl_mode      = PCNT_MODE_KEEP,       // B HIGH → count forward
        .pos_mode        = PCNT_COUNT_INC,
        .neg_mode        = PCNT_COUNT_DEC,
        .counter_h_lim   = PCNT_LIMIT,
        .counter_l_lim   = -PCNT_LIMIT,
        .unit            = PCNT_UNIT,
        .channel         = PCNT_CHANNEL_0,
    };
    pcnt_unit_config(&cfg);

    // Second channel for quadrature (swap roles of A/B)
    pcnt_config_t cfg2 = {
        .pulse_gpio_num  = pinB,
        .ctrl_gpio_num   = pinA,
        .lctrl_mode      = PCNT_MODE_KEEP,
        .hctrl_mode      = PCNT_MODE_REVERSE,
        .pos_mode        = PCNT_COUNT_INC,
        .neg_mode        = PCNT_COUNT_DEC,
        .counter_h_lim   = PCNT_LIMIT,
        .counter_l_lim   = -PCNT_LIMIT,
        .unit            = PCNT_UNIT,
        .channel         = PCNT_CHANNEL_1,
    };
    pcnt_unit_config(&cfg2);

    pcnt_set_filter_value(PCNT_UNIT, 100);   // 100 × 12.5 ns = 1.25 µs glitch filter
    pcnt_filter_enable(PCNT_UNIT);

    pcnt_event_enable(PCNT_UNIT, PCNT_EVT_H_LIM);
    pcnt_event_enable(PCNT_UNIT, PCNT_EVT_L_LIM);

    pcnt_isr_register(encoder_overflow_isr, nullptr, 0, nullptr);
    pcnt_intr_enable(PCNT_UNIT);

    pcnt_counter_pause(PCNT_UNIT);
    pcnt_counter_clear(PCNT_UNIT);
    pcnt_counter_resume(PCNT_UNIT);

    g_last_ts    = millis();
    g_last_count = 0;
}

void encoder_reset() {
    if (xSemaphoreTake(g_mutex, portMAX_DELAY)) {
        pcnt_counter_pause(PCNT_UNIT);
        pcnt_counter_clear(PCNT_UNIT);
        g_accum   = 0;
        g_last_ts = millis();
        g_last_count = 0;
        g_speed_hz   = 0.0f;
        pcnt_counter_resume(PCNT_UNIT);
        xSemaphoreGive(g_mutex);
    }
}

int32_t encoder_get() {
    int16_t hw = 0;
    pcnt_get_counter_value(PCNT_UNIT, &hw);
    return g_accum + hw;
}

int32_t encoder_get_and_reset() {
    int32_t val = 0;
    if (xSemaphoreTake(g_mutex, portMAX_DELAY)) {
        int16_t hw = 0;
        pcnt_get_counter_value(PCNT_UNIT, &hw);
        val = g_accum + hw;
        pcnt_counter_pause(PCNT_UNIT);
        pcnt_counter_clear(PCNT_UNIT);
        g_accum = 0;
        pcnt_counter_resume(PCNT_UNIT);
        xSemaphoreGive(g_mutex);
    }
    return val;
}

// Call this periodically (e.g. every 100 ms) to update speed estimate
float encoder_speed_hz() {
    uint32_t now   = millis();
    int32_t  cur   = encoder_get();
    uint32_t dt_ms = now - g_last_ts;

    if (dt_ms >= 100) {
        int32_t delta = cur - g_last_count;
        g_speed_hz    = (float)delta * 1000.0f / (float)dt_ms;
        g_last_count  = cur;
        g_last_ts     = now;
    }
    return g_speed_hz;
}
