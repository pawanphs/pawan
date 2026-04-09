#pragma once
#include <Arduino.h>
#include "settings.h"

// ─────────────────────────────────────────────────────────────────────────────
// 128×64 SSD1306 OLED display
// ─────────────────────────────────────────────────────────────────────────────

enum class DisplayPage : uint8_t {
    STATUS    = 0,   // Main run screen
    SETTINGS  = 1,   // Parameter editing
    FAULTS    = 2,   // Error / fault log
};

void display_init();
void display_set_page(DisplayPage p);
DisplayPage display_get_page();

// Data pushed from control task – display task reads these
void display_update_status(const Settings &s, bool running,
                           uint32_t labelCount,
                           int32_t encCount,
                           float   conveyorHz,
                           bool    productSensor,
                           bool    gapSensor,
                           const char *faultMsg);

// Settings page: which param is being edited
enum class EditParam : uint8_t {
    NONE = 0,
    MODE,
    FIXED_DELAY,
    LABEL_STEPS,
    MOTOR_FREQ,
    ENC_TRIGGER,
    SPEED_RATIO,
    MOTOR_DIR,
};

void display_set_edit_param(EditParam p);

// FreeRTOS task entry point
void display_task(void *pv);
