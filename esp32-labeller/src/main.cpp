/*
 * ═══════════════════════════════════════════════════════════════════════════
 *  ESP32 Sticker Labelling Machine  –  Main Controller
 * ═══════════════════════════════════════════════════════════════════════════
 *
 *  Architecture
 *  ─────────────
 *  ┌─────────────────────────────────────────────────┐
 *  │  FreeRTOS Tasks                                 │
 *  │  ┌──────────┐  ┌─────────┐  ┌───────────────┐  │
 *  │  │ Sensor   │  │ Control │  │    Display    │  │
 *  │  │ (4)      │──▶  (3)   │  │    (1)        │  │
 *  │  └──────────┘  └────┬────┘  └───────────────┘  │
 *  │                     │                           │
 *  │              ┌──────▼──────┐                    │
 *  │              │ Motor (ISR) │                    │
 *  │              └─────────────┘                    │
 *  └─────────────────────────────────────────────────┘
 *
 *  Modes
 *  ─────
 *  FIXED   : product detected → fixedDelayMs timer → run labelSteps at
 *            motorFreqHz → stop when gap sensor fires OR steps exhausted.
 *
 *  ENCODER : product detected → wait encTriggerCounts on conveyor encoder →
 *            start motor, speed = conveyorHz × speedRatio (fixed-point) →
 *            stop when gap sensor fires OR maxDispenseSteps exceeded.
 *
 *  Serial commands (115200 baud)
 *  ──────────────────────────────
 *  ?              – print all settings
 *  start / stop   – run / halt machine
 *  mode F         – switch to Fixed mode
 *  mode E         – switch to Encoder mode
 *  delay <ms>     – set fixedDelayMs
 *  steps <n>      – set labelSteps
 *  freq  <hz>     – set motorFreqHz
 *  trig  <n>      – set encTriggerCounts
 *  ratio <n>      – set speedRatio (integer, e.g. 1500 = 1.500 steps/pulse)
 *  dir   F|R      – motor direction Forward / Reverse
 *  reset          – reset label counter
 *  save           – save settings to flash
 *  factory        – restore factory defaults
 */

#include <Arduino.h>
#include "config.h"
#include "settings.h"
#include "motor.h"
#include "encoder.h"
#include "sensors.h"
#include "display.h"

// ─────────────────────────────────────────────────────────────────────────────
// State machine
// ─────────────────────────────────────────────────────────────────────────────
enum class State : uint8_t {
    IDLE,                   // Machine stopped
    WAIT_PRODUCT,           // Waiting for product sensor to trigger
    PRODUCT_HOLD,           // Product seen, waiting debounce / delay / enc offset
    DISPENSING,             // Label motor running
    LABEL_DONE,             // Gap detected, waiting for product to clear
    FAULT,                  // Error state – requires acknowledgement
};

// ─────────────────────────────────────────────────────────────────────────────
// Globals shared between tasks (protected by mutex where needed)
// ─────────────────────────────────────────────────────────────────────────────
static Settings          g_cfg;
static volatile State    g_state         = State::IDLE;
static volatile bool     g_running       = false;
static volatile bool     g_motor_done    = false;   // Set by motor completion callback
static char              g_fault_msg[32] = {0};
static uint8_t           g_jam_count     = 0;

// Sensors
static Sensor g_product_sensor;
static Sensor g_gap_sensor;

// Buttons (simple debounce)
struct Button {
    uint8_t  pin;
    bool     _last;
    uint32_t _lastMs;
    bool     pressed;   // true for one poll cycle on falling edge
};
static Button g_btn_start  = {PIN_BTN_START};
static Button g_btn_mode   = {PIN_BTN_MODE};
static Button g_btn_up     = {PIN_BTN_UP};
static Button g_btn_down   = {PIN_BTN_DOWN};

// ─────────────────────────────────────────────────────────────────────────────
// Motor completion callback (called from ISR – keep minimal)
// ─────────────────────────────────────────────────────────────────────────────
static void IRAM_ATTR motor_done_cb() {
    g_motor_done = true;
}

// ─────────────────────────────────────────────────────────────────────────────
// Helpers
// ─────────────────────────────────────────────────────────────────────────────
static void set_fault(const char *msg) {
    motor_stop();
    motor_enable(false);
    strncpy(g_fault_msg, msg, sizeof(g_fault_msg) - 1);
    g_state = State::FAULT;
    Serial.print("[FAULT] ");
    Serial.println(msg);
}

static void clear_fault() {
    g_fault_msg[0] = '\0';
    g_jam_count    = 0;
    g_state        = g_running ? State::WAIT_PRODUCT : State::IDLE;
    Serial.println("[INFO] Fault cleared");
}

static void init_button(Button &b) {
    if (b.pin < 34) {
        pinMode(b.pin, INPUT_PULLUP);
    } else {
        pinMode(b.pin, INPUT);
    }
    b._last   = true;
    b._lastMs = 0;
    b.pressed = false;
}

static void update_button(Button &b) {
    bool cur = (digitalRead(b.pin) == HIGH);
    uint32_t now = millis();
    b.pressed = false;
    if (!cur && b._last && (now - b._lastMs) > 50) {
        b.pressed = true;
        b._lastMs = now;
    }
    b._last = cur;
}

// ─────────────────────────────────────────────────────────────────────────────
// Serial command handler
// ─────────────────────────────────────────────────────────────────────────────
static void print_settings() {
    Serial.println("=== Settings ===");
    Serial.print("  mode       : "); Serial.println(mode_name(g_cfg.mode));
    Serial.print("  fixedDelay : "); Serial.print(g_cfg.fixedDelayMs); Serial.println(" ms");
    Serial.print("  labelSteps : "); Serial.println(g_cfg.labelSteps);
    Serial.print("  motorFreq  : "); Serial.print(g_cfg.motorFreqHz); Serial.println(" Hz");
    Serial.print("  encTrigger : "); Serial.println(g_cfg.encTriggerCounts);
    Serial.print("  speedRatio : "); Serial.print(g_cfg.speedRatio / 1000);
    Serial.print("."); Serial.println(g_cfg.speedRatio % 1000);
    Serial.print("  motorDir   : "); Serial.println(g_cfg.motorDir ? "FWD" : "REV");
    Serial.print("  labelCount : "); Serial.println(g_cfg.labelCount);
    Serial.print("  state      : "); Serial.println((int)g_state);
}

static void handle_serial() {
    if (!Serial.available()) return;
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) return;

    Serial.print("> "); Serial.println(line);

    if (line == "?") {
        print_settings();
    } else if (line == "start") {
        if (g_state == State::FAULT) { Serial.println("Clear fault first (ack)"); return; }
        g_running = true;
        motor_enable(true);
        motor_set_dir(g_cfg.motorDir);
        encoder_reset();
        g_state = State::WAIT_PRODUCT;
        Serial.println("Machine STARTED");
    } else if (line == "stop") {
        motor_stop();
        motor_enable(false);
        g_running = false;
        g_state   = State::IDLE;
        Serial.println("Machine STOPPED");
    } else if (line == "ack") {
        clear_fault();
    } else if (line == "save") {
        settings_save(g_cfg);
        Serial.println("Settings saved");
    } else if (line == "factory") {
        settings_reset(g_cfg);
        settings_save(g_cfg);
        Serial.println("Factory reset done");
    } else if (line == "reset") {
        g_cfg.labelCount = 0;
        Serial.println("Label counter reset");
    } else if (line.startsWith("mode ")) {
        char m = line.charAt(5);
        g_cfg.mode = (m == 'E' || m == 'e') ? Mode::ENCODER : Mode::FIXED;
        Serial.print("Mode set to "); Serial.println(mode_name(g_cfg.mode));
    } else if (line.startsWith("delay ")) {
        g_cfg.fixedDelayMs = (uint32_t)line.substring(6).toInt();
        Serial.print("fixedDelayMs = "); Serial.println(g_cfg.fixedDelayMs);
    } else if (line.startsWith("steps ")) {
        g_cfg.labelSteps = (uint32_t)line.substring(6).toInt();
        Serial.print("labelSteps = "); Serial.println(g_cfg.labelSteps);
    } else if (line.startsWith("freq ")) {
        uint32_t f = (uint32_t)line.substring(5).toInt();
        g_cfg.motorFreqHz = constrain(f, STEP_FREQ_MIN, STEP_FREQ_MAX);
        Serial.print("motorFreqHz = "); Serial.println(g_cfg.motorFreqHz);
    } else if (line.startsWith("trig ")) {
        g_cfg.encTriggerCounts = line.substring(5).toInt();
        Serial.print("encTriggerCounts = "); Serial.println(g_cfg.encTriggerCounts);
    } else if (line.startsWith("ratio ")) {
        g_cfg.speedRatio = (uint32_t)line.substring(6).toInt();
        Serial.print("speedRatio = "); Serial.println(g_cfg.speedRatio);
    } else if (line.startsWith("dir ")) {
        char d = line.charAt(4);
        g_cfg.motorDir = (d == 'F' || d == 'f');
        motor_set_dir(g_cfg.motorDir);
        Serial.print("motorDir = "); Serial.println(g_cfg.motorDir ? "FWD" : "REV");
    } else {
        Serial.println("Unknown command. Type ? for help.");
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Sensor task – polls sensors at 1 ms intervals
// ─────────────────────────────────────────────────────────────────────────────
static void sensor_task(void *pv) {
    (void)pv;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        sensor_update(g_product_sensor);
        sensor_update(g_gap_sensor);
        // Speed estimation for encoder (every call is fine)
        encoder_speed_hz();
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Control task – main state machine
// ─────────────────────────────────────────────────────────────────────────────
static void control_task(void *pv) {
    (void)pv;

    uint32_t delay_start_ms = 0;        // For FIXED mode delay
    int32_t  trigger_enc    = 0;        // Encoder snapshot at product detect
    uint32_t product_seen_ms = 0;       // Timestamp when product seen (stuck detect)
    uint32_t dispense_start_ms = 0;     // For jam watchdog

    for (;;) {
        State cur = g_state;

        switch (cur) {

        // ── IDLE ──────────────────────────────────────────────────────────
        case State::IDLE:
            // Nothing to do; await "start" command or button press
            break;

        // ── WAIT_PRODUCT ──────────────────────────────────────────────────
        case State::WAIT_PRODUCT:
            if (sensor_rose(g_product_sensor)) {
                product_seen_ms = millis();
                trigger_enc     = encoder_get();
                delay_start_ms  = millis();
                g_state         = State::PRODUCT_HOLD;
                Serial.println("[INFO] Product detected");
            }
            break;

        // ── PRODUCT_HOLD ──────────────────────────────────────────────────
        case State::PRODUCT_HOLD: {
            // Stuck-product watchdog
            if ((millis() - product_seen_ms) > SENSOR_STUCK_MS && sensor_active(g_product_sensor)) {
                set_fault("Stuck product");
                break;
            }

            bool trigger = false;

            if (g_cfg.mode == Mode::FIXED) {
                trigger = (millis() - delay_start_ms) >= g_cfg.fixedDelayMs;
            } else {
                // Encoder mode: wait for encTriggerCounts from detection point
                int32_t delta = encoder_get() - trigger_enc;
                trigger = (delta >= g_cfg.encTriggerCounts);
            }

            if (trigger) {
                // Calculate motor speed for encoder mode
                uint32_t freq_hz = g_cfg.motorFreqHz;   // default (fixed / fallback)
                if (g_cfg.mode == Mode::ENCODER) {
                    float cv_hz = encoder_speed_hz();
                    if (cv_hz < 0.5f) cv_hz = 0.5f;   // Minimum to avoid div-by-zero
                    // steps/sec = cv pulses/sec × (speedRatio / 1000)
                    freq_hz = (uint32_t)(cv_hz * (float)g_cfg.speedRatio / 1000.0f);
                    freq_hz = constrain(freq_hz, STEP_FREQ_MIN, STEP_FREQ_MAX);
                }

                g_motor_done       = false;
                dispense_start_ms  = millis();
                motor_steps_reset();

                if (g_cfg.mode == Mode::FIXED) {
                    motor_run_steps(g_cfg.labelSteps, freq_hz, motor_done_cb);
                } else {
                    motor_set_freq(freq_hz);   // Run until gap sensor
                }

                g_state = State::DISPENSING;
                Serial.print("[INFO] Dispensing  freq="); Serial.print(freq_hz); Serial.println("Hz");
            }
            break;
        }

        // ── DISPENSING ────────────────────────────────────────────────────
        case State::DISPENSING: {
            // In encoder mode: continuously update motor speed to track conveyor
            if (g_cfg.mode == Mode::ENCODER) {
                static uint32_t last_speed_update = 0;
                if ((millis() - last_speed_update) >= 50) {
                    float cv_hz  = encoder_speed_hz();
                    if (cv_hz < 0.5f) cv_hz = 0.5f;
                    uint32_t fhz = (uint32_t)(cv_hz * (float)g_cfg.speedRatio / 1000.0f);
                    fhz = constrain(fhz, STEP_FREQ_MIN, STEP_FREQ_MAX);
                    motor_set_freq(fhz);
                    last_speed_update = millis();
                }
            }

            // Jam watchdog – motor running too long
            int32_t steps_so_far = motor_steps_done();
            if (steps_so_far > (int32_t)MAX_DISPENSE_STEPS) {
                g_jam_count++;
                motor_stop();
                if (g_jam_count >= JAM_RETRY_COUNT) {
                    set_fault("Label jam / no gap");
                } else {
                    Serial.print("[WARN] Jam retry "); Serial.println(g_jam_count);
                    g_state = State::WAIT_PRODUCT;   // Retry on next product
                }
                break;
            }

            // Gap sensor fires → label dispensed
            if (sensor_rose(g_gap_sensor)) {
                motor_stop();
                g_cfg.labelCount++;
                g_jam_count = 0;
                g_state     = State::LABEL_DONE;
                Serial.print("[INFO] Label applied. Total="); Serial.println(g_cfg.labelCount);
                break;
            }

            // Fixed-mode: motor completion callback
            if (g_cfg.mode == Mode::FIXED && g_motor_done) {
                g_cfg.labelCount++;
                g_jam_count = 0;
                g_state     = State::LABEL_DONE;
                Serial.print("[INFO] Label applied (fixed). Total="); Serial.println(g_cfg.labelCount);
            }
            break;
        }

        // ── LABEL_DONE ────────────────────────────────────────────────────
        case State::LABEL_DONE:
            // Wait for product to clear sensor before accepting next one
            if (!sensor_active(g_product_sensor)) {
                g_state = State::WAIT_PRODUCT;
            }
            break;

        // ── FAULT ─────────────────────────────────────────────────────────
        case State::FAULT:
            // Await serial "ack" or button press to clear
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Button & Serial task
// ─────────────────────────────────────────────────────────────────────────────
static DisplayPage g_disp_page = DisplayPage::STATUS;
static EditParam   g_edit_p    = EditParam::NONE;

static void next_edit_param() {
    int p = (int)g_edit_p + 1;
    if (p > (int)EditParam::MOTOR_DIR) p = (int)EditParam::NONE;
    g_edit_p = (EditParam)p;
    display_set_edit_param(g_edit_p);
}

static void adjust_param(int delta) {
    switch (g_edit_p) {
        case EditParam::MODE:
            g_cfg.mode = (g_cfg.mode == Mode::FIXED) ? Mode::ENCODER : Mode::FIXED;
            break;
        case EditParam::FIXED_DELAY:
            g_cfg.fixedDelayMs = (uint32_t)max(0L, (long)g_cfg.fixedDelayMs + delta * 10);
            break;
        case EditParam::LABEL_STEPS:
            g_cfg.labelSteps = (uint32_t)max(100L, (long)g_cfg.labelSteps + delta * 100);
            break;
        case EditParam::MOTOR_FREQ:
            g_cfg.motorFreqHz = (uint32_t)constrain((long)g_cfg.motorFreqHz + delta * 100,
                                                     STEP_FREQ_MIN, STEP_FREQ_MAX);
            break;
        case EditParam::ENC_TRIGGER:
            g_cfg.encTriggerCounts = g_cfg.encTriggerCounts + delta * 10;
            break;
        case EditParam::SPEED_RATIO:
            g_cfg.speedRatio = (uint32_t)max(10L, (long)g_cfg.speedRatio + delta * 50);
            break;
        case EditParam::MOTOR_DIR:
            g_cfg.motorDir = !g_cfg.motorDir;
            motor_set_dir(g_cfg.motorDir);
            break;
        default: break;
    }
}

static void ui_task(void *pv) {
    (void)pv;
    TickType_t last = xTaskGetTickCount();

    for (;;) {
        update_button(g_btn_start);
        update_button(g_btn_mode);
        update_button(g_btn_up);
        update_button(g_btn_down);

        // Start / Stop button
        if (g_btn_start.pressed) {
            if (g_state == State::FAULT) {
                clear_fault();
            } else if (g_running) {
                motor_stop();
                motor_enable(false);
                g_running = false;
                g_state   = State::IDLE;
            } else {
                g_running = true;
                motor_enable(true);
                motor_set_dir(g_cfg.motorDir);
                encoder_reset();
                g_state = State::WAIT_PRODUCT;
            }
        }

        // Mode / settings button: cycle display page / edit param
        if (g_btn_mode.pressed) {
            if (g_disp_page == DisplayPage::STATUS) {
                g_disp_page = DisplayPage::SETTINGS;
                g_edit_p    = EditParam::MODE;
                display_set_page(DisplayPage::SETTINGS);
                display_set_edit_param(g_edit_p);
            } else {
                next_edit_param();
                if (g_edit_p == EditParam::NONE) {
                    g_disp_page = DisplayPage::STATUS;
                    display_set_page(DisplayPage::STATUS);
                    settings_save(g_cfg);   // Auto-save on exit
                }
            }
        }

        // UP / DOWN: adjust selected parameter
        if (g_btn_up.pressed   && g_disp_page == DisplayPage::SETTINGS) adjust_param(+1);
        if (g_btn_down.pressed && g_disp_page == DisplayPage::SETTINGS) adjust_param(-1);

        // Serial commands
        handle_serial();

        // LED heartbeat while running
        static uint32_t led_ts = 0;
        if (millis() - led_ts > (g_running ? 250 : 1000)) {
            led_ts = millis();
            digitalWrite(PIN_LED, !digitalRead(PIN_LED));
        }

        // Push display data
        display_update_status(g_cfg, g_running, g_cfg.labelCount,
                              encoder_get(), encoder_speed_hz(),
                              sensor_active(g_product_sensor),
                              sensor_active(g_gap_sensor),
                              (g_state == State::FAULT) ? g_fault_msg : nullptr);

        vTaskDelayUntil(&last, pdMS_TO_TICKS(20));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// Arduino entry points
// ─────────────────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    Serial.println("\n\n=== ESP32 Sticker Labelling Machine ===");
    Serial.println("Type ? for command help");

    // Load settings from NVS
    settings_load(g_cfg);
    print_settings();

    // Status LED
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, LOW);

    // Buttons
    init_button(g_btn_start);
    init_button(g_btn_mode);
    init_button(g_btn_up);
    init_button(g_btn_down);

    // Sensors
    sensor_init(g_product_sensor, PIN_PRODUCT_SENSOR, false, PRODUCT_DEBOUNCE_MS);
    sensor_init(g_gap_sensor,     PIN_GAP_SENSOR,     false, GAP_DEBOUNCE_MS);

    // Encoder
    encoder_init(PIN_ENC_A, PIN_ENC_B);

    // Motor
    motor_init();
    motor_enable(false);

    // Display
    display_init();
    display_set_page(DisplayPage::STATUS);

    // FreeRTOS tasks
    xTaskCreatePinnedToCore(sensor_task,  "sensors",  STACK_SENSOR,  nullptr, TASK_PRIORITY_SENSOR,  nullptr, 1);
    xTaskCreatePinnedToCore(control_task, "control",  STACK_CONTROL, nullptr, TASK_PRIORITY_CONTROL, nullptr, 1);
    xTaskCreatePinnedToCore(display_task, "display",  STACK_DISPLAY, nullptr, TASK_PRIORITY_DISPLAY, nullptr, 0);
    xTaskCreatePinnedToCore(ui_task,      "ui",       STACK_SERIAL,  nullptr, TASK_PRIORITY_SERIAL,  nullptr, 0);

    Serial.println("Tasks started. Press START button or type 'start'.");
}

void loop() {
    // All work is in FreeRTOS tasks
    vTaskDelay(portMAX_DELAY);
}
