# Self-Adhesive Labeller — Jetson Nano Wiring Guide

## Jetson Nano 40-Pin GPIO Header

```
 3.3V ──[ 1][ 2]── 5V
       ──[ 3][ 4]── 5V
       ──[ 5][ 6]── GND
       ──[ 7][ 8]──
  GND ──[ 9][10]──
ENC_A ──[11][12]──
ENC_B ──[13][14]── GND
SENS  ──[15][16]──
 3.3V ──[17][18]──
       ──[19][20]── GND
       ──[21][22]──
       ──[23][24]──
  GND ──[25][26]──
       ──[27][28]──
STEP  ──[29][30]── GND
DIR   ──[31][32]──
EN    ──[33][34]── GND
SOL   ──[35][36]── ESTOP
LED_R ──[37][38]── LED_F
  GND ──[39][40]── LED_B
```

## Component Connections

### Quadrature Encoder (Conveyor)
```
Encoder +V  → Jetson 5V   (pin 4)
Encoder GND → Jetson GND  (pin 6)
Encoder A   → Jetson pin 11
Encoder B   → Jetson pin 13
Encoder Z   → (optional) Jetson pin 15 or GND
```

### Photoelectric Sensor (NPN, normally-open)
```
Sensor  +V  → 24VDC supply
Sensor  GND → GND
Sensor  OUT → Jetson pin 15  (10kΩ pull-up to 3.3V already in config)
Note: Use a voltage divider (1kΩ + 2kΩ) if sensor output is 24V
      24V ─┬─ 1kΩ ─┬─ Jetson pin 15
           │       │
           │      2kΩ
           │       │
          GND     GND
```

### Stepper Motor Driver (DRV8825 / A4988)
```
Driver STEP  → Jetson pin 29
Driver DIR   → Jetson pin 31
Driver EN    → Jetson pin 33  (active LOW)
Driver VDD   → 3.3V
Driver GND   → GND
Driver VMOT  → 12–24VDC motor supply
Driver GND(motor) → motor supply GND
Motor A1/A2/B1/B2 → stepper motor coils
```

### Solenoid / Tamp Pad (via relay module)
```
Relay VCC   → 5V
Relay GND   → GND
Relay IN    → Jetson pin 35  (active HIGH)
Relay COM   → 24VDC supply
Relay NO    → Solenoid +
Solenoid -  → GND
(Add flyback diode across solenoid coil)
```

### Status LEDs (via 330Ω resistors)
```
Jetson pin 37 ── 330Ω ── LED_GREEN (Ready)  ── GND
Jetson pin 38 ── 330Ω ── LED_RED   (Fault)  ── GND
Jetson pin 40 ── 330Ω ── LED_BLUE  (Run)    ── GND
```

### Emergency Stop (NC contact)
```
+3.3V ── 10kΩ ── Jetson pin 36 ──┬── E-STOP NC ── GND
                                  │
                              (pulled HIGH when OK, LOW when pressed)
```

## Power Supply Summary
| Rail    | Source          | Used by                        |
|---------|-----------------|--------------------------------|
| 5V      | Jetson 5V pin   | Sensor VCC, relay VCC          |
| 3.3V    | Jetson 3.3V pin | Pull-ups, driver logic         |
| 12-24V  | External PSU    | Stepper motor, solenoid        |
| 24V     | External PSU    | Photoelectric sensor           |

**Important**: Share GND between Jetson and all external supplies.
