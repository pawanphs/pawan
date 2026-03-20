# PLC Encoder Reader — Ladder Logic Reference

This document describes the equivalent Ladder Logic (LD) rung structure for
reading an encoder, for platforms where Structured Text is not available.

---

## Hardware Setup

### Encoder Wiring (Incremental, Quadrature)

```
Encoder Pin   →  PLC Terminal
─────────────────────────────
A  (Phase A)  →  HSC Input A (e.g. I0.0 / IN0)
B  (Phase B)  →  HSC Input B (e.g. I0.1 / IN1)  ← for direction detection
Z  (Index)    →  HSC Reset input (optional, e.g. I0.2)
+V (Power)    →  +24VDC
0V (GND)      →  0VDC / Common
Shield        →  PE (Protective Earth)
```

### Supported Counting Modes

| Mode          | Counts/Rev  | Notes                     |
|---------------|-------------|---------------------------|
| 1x (A only)   | = PPR       | Simple, noise-prone       |
| 2x (A+B edge) | = PPR × 2   | Better resolution         |
| 4x (Quad)     | = PPR × 4   | Best resolution (default) |

---

## Ladder Logic Rungs

### Rung 1 — Enable HSC Module
```
  HMI_Enable          HSC_Enable_Coil
──┤  ├──────────────────( )──
```

### Rung 2 — Read HSC Value into Working Register
```
  HSC_Enable_Coil
──┤  ├──── [MOV  HSC_ACC → RawCount_Register] ────
```

### Rung 3 — Reset on Rising Edge of Reset Button
```
  HMI_Reset     Reset_Prev_NOT     Reset_OneShot
──┤  ├──────────┤ /├────────────────( )──────────
                                        │
                              [MOV 0 → AccumCount]
                              [MOV RawCount → PrevCount]
```

### Rung 4 — Calculate Count Delta
```
Always ON (power rail)
────────────────────── [SUB  RawCount - PrevCount → CountDelta] ──
                       [ADD  AccumCount + CountDelta → AccumCount]
                       [MOV  RawCount → PrevCount]
```

### Rung 5 — Calculate Position (Revolutions)
```
Always ON
────── [DIV  AccumCount ÷ CountsPerRev → Position_Rev_INT]
       [INT_TO_REAL Position_Rev_INT → Position_Rev]
```

### Rung 6 — Calculate Position in Degrees
```
Always ON
────── [MUL  Position_Rev × 360.0 → Position_Deg]
```

### Rung 7 — Velocity (RPM)
```
Always ON
────── [MUL  CountDelta × (60000 ÷ SampleTime_ms) → Vel_Temp]
       [DIV  Vel_Temp ÷ CountsPerRev → Velocity_RPM]
```

### Rung 8 — Direction Detection
```
  CountDelta > 0                  Direction_Forward
──┤  GT CountDelta, 0 ├───────────( S )──

  CountDelta < 0                  Direction_Reverse
──┤  LT CountDelta, 0 ├───────────( S )──

  CountDelta = 0                  Direction_Stop
──┤  EQ CountDelta, 0 ├───────────( S )──
```

---

## Platform-Specific HSC Configuration

### Siemens S7-1200 / S7-1500
- Configure HSC in Device Configuration → Technology Objects → Counter
- Function: `CTRL_HSC` (FB)
- Access value: `"HSC_DB".CurrentValue` (DINT)
- Set counting mode: Quadrature (A/B) or Single (A only)

### Allen-Bradley (Rockwell) CompactLogix / ControlLogix
- Add HSC module in I/O tree
- Access: `HSC[0].ACC` (accumulated count, DINT)
- Configure via HSC Properties → Count Mode

### Beckhoff TwinCAT 3
- Use EL5101 (incremental encoder) or EL5151 terminal
- Access: `GVL.EL5101_Channel1_Value` (mapped I/O variable)
- Function block: `MC_ReadActualPosition` (for MC axis)

### Mitsubishi iQ-R / FX5U
- HIOEN instruction for high-speed input
- `D[n]` register holds accumulated count
- Use `DHSZ` / `DCNT` instructions

### Omron NX/NJ Series
- High-speed counter unit: NX-PG0122 or similar
- Access via `_EC_InSync` and counter present value PV
- Use `PulseInput` function block

---

## Variable Reference Table

| Variable        | Type | Description                        | Example Value |
|-----------------|------|------------------------------------|---------------|
| HSC_RawValue    | DINT | Raw count from HSC hardware        | 25000         |
| RawCount        | DINT | Current encoder count              | 25000         |
| AccumCount      | DINT | Accumulated count since last reset | 25000         |
| CountDelta      | DINT | Count change this scan             | 10            |
| CountsPerRev    | DINT | Encoder PPR × counting mode        | 4000          |
| Position_Rev    | REAL | Position in revolutions            | 6.25          |
| Position_Deg    | REAL | Position in degrees                | 2250.0        |
| Position_mm     | REAL | Linear position in mm              | 31.25         |
| Velocity_RPM    | REAL | Filtered velocity in RPM           | 300.0         |
| Direction       | INT  | +1=FWD, -1=REV, 0=STOP            | 1             |

---

## Tuning Notes

- **CountsPerRev**: Set to `PPR × counting_mode_multiplier`
  - 1000 PPR encoder in 4× quad mode → `CountsPerRev = 4000`
- **SampleTime_ms**: Match to your actual PLC scan cycle time
- **FilterCoeff (0.0–1.0)**: Lower = smoother velocity, higher = faster response
  - Typical: 0.05–0.2 for most applications
- **MM_PER_REV**: Set to lead screw pitch for linear axis applications
