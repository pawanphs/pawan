# ESP32 Sticker Labelling Machine

A full-featured sticker/label dispensing machine controller for ESP32, built with PlatformIO / Arduino framework.

## Features

| Feature | Detail |
|---|---|
| **Fixed mode** | Dispense after a configurable time delay; run motor a fixed number of steps |
| **Encoder mode** | Track conveyor via quadrature encoder; synchronise label-motor speed to conveyor speed |
| **Gap sensor** | Fibre-optic or photoelectric sensor detects gap between labels on backing liner – ends dispense precisely |
| **Product sensor** | NPN inductive / photoelectric detector triggers label cycle |
| **Pulse-direction output** | Step/Dir/Enable interface; compatible with any servo or stepper driver |
| **OLED display** | 128×64 SSD1306; status + settings pages |
| **Button interface** | Start/Stop, Mode, Up, Down |
| **Serial CLI** | Full parameter control at 115200 baud |
| **NVS persistence** | All settings survive power cycle |
| **Jam detection** | Motor watchdog; fault latch with retry count |
| **Stuck-product alarm** | Detects product sensor held too long |
| **FreeRTOS** | Sensor, control, display, and UI tasks on separate cores |

## Hardware Wiring

```
ESP32 GPIO  │ Function
────────────┼──────────────────────────────────
34          │ Product sensor  (NPN; add 10 kΩ pull-up to 3.3 V)
35          │ Gap sensor      (NPN; add 10 kΩ pull-up to 3.3 V)
32          │ Encoder A
33          │ Encoder B
25          │ STEP  → servo/stepper driver
26          │ DIR   → servo/stepper driver
27          │ ENABLE→ servo/stepper driver (active LOW)
4           │ BTN_START (to GND)
5           │ BTN_MODE  (to GND)
18          │ BTN_UP    (to GND)
19          │ BTN_DOWN  (to GND)
21          │ OLED SDA
22          │ OLED SCL
2           │ Status LED (on-board)
```

> **Note:** GPIO 34–39 are input-only and have no internal pull-up.  
> Add a 10 kΩ resistor from the sensor output to 3.3 V.

## Operating Modes

### Fixed Mode
1. Wait for rising edge on product sensor
2. Delay `fixedDelayMs` milliseconds
3. Run label motor for `labelSteps` steps at `motorFreqHz` Hz
4. Stop earlier if gap sensor fires (label precisely measured)
5. Wait for product to clear, repeat

### Encoder Mode
1. Wait for rising edge on product sensor; snapshot encoder count
2. Wait until encoder has advanced `encTriggerCounts` pulses
3. Start label motor; set speed = `conveyorHz × speedRatio / 1000`
4. Continuously re-adjust motor speed to track conveyor
5. Stop when gap sensor fires
6. Wait for product to clear, repeat

## Serial Commands (115200 baud)

```
?              Print all current settings
start          Start machine
stop           Stop machine
ack            Acknowledge / clear fault
mode F         Fixed mode
mode E         Encoder mode
delay <ms>     Set fixed delay (ms)
steps <n>      Set label steps
freq  <hz>     Set motor frequency (Hz)
trig  <n>      Set encoder trigger count
ratio <n>      Set speed ratio (integer, e.g. 1500 = 1.500 steps/pulse)
dir   F|R      Motor direction Forward / Reverse
reset          Reset label counter to 0
save           Save settings to flash
factory        Restore factory defaults
```

## Button Interface

| Button | Short press (Status page) | Short press (Settings page) |
|---|---|---|
| START | Start / Stop / Ack fault | — |
| MODE | Enter settings page | Cycle to next parameter (exits + saves on last) |
| UP | — | Increment selected parameter |
| DOWN | — | Decrement selected parameter |

## Building

```bash
# Install PlatformIO CLI
pip install platformio

# Build
cd esp32-labeller
pio run

# Upload
pio run -t upload

# Monitor serial
pio device monitor
```

## Tuning Guide

### Steps per label (Fixed mode)
1. Set `steps` to a large value (e.g. 99999)
2. Use gap sensor to stop motor automatically
3. Note `steps_done` from serial output – use that as `labelSteps`

### Speed ratio (Encoder mode)
```
speedRatio = (label_motor_steps_per_label / conveyor_pulses_per_label) × 1000
```
Example: 3200 steps per label, 400 encoder pulses per label → ratio = 8000

### Encoder counts per label
Measure by running the conveyor one label-pitch distance and reading encoder count.

## File Structure

```
esp32-labeller/
├── platformio.ini
└── src/
    ├── config.h        – Pin assignments, timing constants
    ├── settings.h/cpp  – NVS-backed parameter store
    ├── motor.h/cpp     – Hardware-timer step-pulse generator
    ├── encoder.h/cpp   – PCNT-based quadrature decoder
    ├── sensors.h/cpp   – Debounced digital sensor abstraction
    ├── display.h/cpp   – SSD1306 OLED driver + FreeRTOS task
    └── main.cpp        – State machine, tasks, serial CLI
```
