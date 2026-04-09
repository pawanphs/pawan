#include "display.h"
#include "config.h"
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#define OLED_W    128
#define OLED_H    64
#define OLED_ADDR 0x3C

static Adafruit_SSD1306 oled(OLED_W, OLED_H, &Wire, -1);
static SemaphoreHandle_t g_mutex;

// ── Shared display data ──────────────────────────────────────────────────────
struct DisplayData {
    Settings    s;
    bool        running;
    uint32_t    labelCount;
    int32_t     encCount;
    float       conveyorHz;
    bool        productSensor;
    bool        gapSensor;
    char        faultMsg[32];
    DisplayPage page;
    EditParam   editParam;
};
static DisplayData g_data;

// ── Init ─────────────────────────────────────────────────────────────────────
void display_init() {
    g_mutex = xSemaphoreCreateMutex();
    Wire.begin(PIN_SDA, PIN_SCL);
    if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
        Serial.println("[DISPLAY] SSD1306 not found – continuing without display");
        return;
    }
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println("  ESP32 LABELLER");
    oled.println("   Initialising...");
    oled.display();
}

void display_set_page(DisplayPage p) {
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    g_data.page = p;
    xSemaphoreGive(g_mutex);
}

DisplayPage display_get_page() {
    return g_data.page;
}

void display_set_edit_param(EditParam p) {
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    g_data.editParam = p;
    xSemaphoreGive(g_mutex);
}

void display_update_status(const Settings &s, bool running,
                           uint32_t labelCount,
                           int32_t  encCount,
                           float    conveyorHz,
                           bool     productSensor,
                           bool     gapSensor,
                           const char *faultMsg) {
    xSemaphoreTake(g_mutex, portMAX_DELAY);
    g_data.s            = s;
    g_data.running      = running;
    g_data.labelCount   = labelCount;
    g_data.encCount     = encCount;
    g_data.conveyorHz   = conveyorHz;
    g_data.productSensor = productSensor;
    g_data.gapSensor    = gapSensor;
    strncpy(g_data.faultMsg, faultMsg ? faultMsg : "", sizeof(g_data.faultMsg) - 1);
    xSemaphoreGive(g_mutex);
}

// ── Render helpers ────────────────────────────────────────────────────────────
static void draw_status_page(const DisplayData &d) {
    oled.clearDisplay();

    // Row 0 – title bar
    oled.fillRect(0, 0, OLED_W, 10, SSD1306_WHITE);
    oled.setTextColor(SSD1306_BLACK);
    oled.setCursor(2, 1);
    oled.print("LABELLER ");
    oled.print(mode_name(d.s.mode));
    oled.print(d.running ? " RUN" : " STP");
    oled.setTextColor(SSD1306_WHITE);

    // Row 1 – label count & conveyor speed
    oled.setCursor(0, 12);
    oled.print("Labels:");
    oled.print(d.labelCount);

    oled.setCursor(72, 12);
    oled.print("Enc:");
    oled.print(d.encCount);

    // Row 2 – motor speed / ratio
    oled.setCursor(0, 22);
    if (d.s.mode == Mode::FIXED) {
        oled.print("Freq:");
        oled.print(d.s.motorFreqHz);
        oled.print("Hz");
    } else {
        oled.print("Ratio:");
        oled.print(d.s.speedRatio / 1000);
        oled.print(".");
        oled.print(d.s.speedRatio % 1000 / 10);
    }

    oled.setCursor(72, 22);
    oled.print("Cv:");
    oled.print((int)d.conveyorHz);
    oled.print("Hz");

    // Row 3 – delay / trigger
    oled.setCursor(0, 32);
    if (d.s.mode == Mode::FIXED) {
        oled.print("Dly:");
        oled.print(d.s.fixedDelayMs);
        oled.print("ms  St:");
        oled.print(d.s.labelSteps);
    } else {
        oled.print("Trg:");
        oled.print(d.s.encTriggerCounts);
        oled.print("cnt");
    }

    // Row 4 – sensor indicators
    oled.setCursor(0, 44);
    oled.print("PRD:");
    oled.print(d.productSensor ? "[ON]" : "[  ]");
    oled.print(" GAP:");
    oled.print(d.gapSensor    ? "[ON]" : "[  ]");

    // Row 5 – fault (if any)
    oled.setCursor(0, 54);
    if (d.faultMsg[0]) {
        oled.setTextColor(SSD1306_BLACK);
        oled.fillRect(0, 53, OLED_W, 11, SSD1306_WHITE);
        oled.setTextColor(SSD1306_BLACK);
        oled.setCursor(2, 55);
        oled.print("!");
        oled.print(d.faultMsg);
        oled.setTextColor(SSD1306_WHITE);
    }

    oled.display();
}

static const char *param_name(EditParam p) {
    switch (p) {
        case EditParam::MODE:        return "Mode";
        case EditParam::FIXED_DELAY: return "Fixed Delay ms";
        case EditParam::LABEL_STEPS: return "Label Steps";
        case EditParam::MOTOR_FREQ:  return "Motor Freq Hz";
        case EditParam::ENC_TRIGGER: return "Enc Trigger ct";
        case EditParam::SPEED_RATIO: return "Speed Ratio x.xx";
        default:                     return "";
    }
}

static void draw_settings_page(const DisplayData &d) {
    oled.clearDisplay();

    oled.fillRect(0, 0, OLED_W, 10, SSD1306_WHITE);
    oled.setTextColor(SSD1306_BLACK);
    oled.setCursor(20, 1);
    oled.print("-- SETTINGS --");
    oled.setTextColor(SSD1306_WHITE);

    auto row = [&](uint8_t y, EditParam p, const char *label, long val) {
        bool sel = (d.editParam == p);
        if (sel) {
            oled.fillRect(0, y - 1, OLED_W, 10, SSD1306_WHITE);
            oled.setTextColor(SSD1306_BLACK);
        }
        oled.setCursor(2, y);
        oled.print(label);
        oled.print(": ");
        oled.print(val);
        if (sel) oled.setTextColor(SSD1306_WHITE);
    };

    row(12, EditParam::MODE,        "Mode",    (long)d.s.mode);
    row(22, EditParam::FIXED_DELAY, "Dly ms",  d.s.fixedDelayMs);
    row(32, EditParam::LABEL_STEPS, "Steps",   d.s.labelSteps);
    row(42, EditParam::MOTOR_FREQ,  "Freq Hz", d.s.motorFreqHz);
    row(52, EditParam::ENC_TRIGGER, "EncTrig", d.s.encTriggerCounts);

    oled.display();
}

// ── FreeRTOS task ─────────────────────────────────────────────────────────────
void display_task(void *pv) {
    (void)pv;
    for (;;) {
        DisplayData local;
        xSemaphoreTake(g_mutex, portMAX_DELAY);
        local = g_data;
        xSemaphoreGive(g_mutex);

        switch (local.page) {
            case DisplayPage::STATUS:   draw_status_page(local);   break;
            case DisplayPage::SETTINGS: draw_settings_page(local); break;
            default: break;
        }

        vTaskDelay(pdMS_TO_TICKS(100));   // ~10 FPS is plenty for an OLED
    }
}
