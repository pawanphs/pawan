(* ===========================================================
   PLC PROGRAM: Encoder Reader
   Language   : IEC 61131-3 Structured Text (ST)
   Description: Reads incremental/absolute encoder values,
                calculates position and velocity, supports
                reset and direction detection.
   =========================================================== *)

(* -----------------------------------------------------------
   FUNCTION BLOCK: FB_EncoderReader
   ----------------------------------------------------------- *)
FUNCTION_BLOCK FB_EncoderReader

VAR_INPUT
    Enable          : BOOL;         (* Enable the encoder reader *)
    Reset           : BOOL;         (* Reset position to zero *)
    CountsPerRev    : DINT := 1000; (* Encoder pulses per revolution *)
    GearRatio       : REAL := 1.0;  (* Mechanical gear ratio *)
    SampleTime_ms   : REAL := 10.0; (* Scan cycle time in milliseconds *)
END_VAR

VAR_OUTPUT
    RawCount        : DINT;         (* Raw encoder count from HSC module *)
    Position_Rev    : REAL;         (* Position in revolutions *)
    Position_Deg    : REAL;         (* Position in degrees *)
    Position_mm     : REAL;         (* Position in millimeters (if linear) *)
    Velocity_RPM    : REAL;         (* Velocity in RPM *)
    Direction       : INT;          (* +1 = Forward, -1 = Reverse, 0 = Stop *)
    Overflow        : BOOL;         (* Counter overflow flag *)
    Error           : BOOL;         (* General error flag *)
    ErrorCode       : INT;          (* Error code (0 = No error) *)
END_VAR

VAR
    (* Internal variables *)
    PrevCount       : DINT;         (* Previous scan count *)
    CountDelta      : DINT;         (* Count change per scan *)
    AccumCount      : DINT;         (* Accumulated count since reset *)
    VelocityFilter  : REAL;         (* Low-pass filter for velocity *)
    FilterCoeff     : REAL := 0.1;  (* Velocity filter coefficient (0-1) *)

    (* HSC (High Speed Counter) - mapped to hardware input *)
    (* Map this address to your PLC's HSC module *)
    (* Siemens S7  : HSC_Value (e.g. IW64 or DB block)   *)
    (* Allen-Bradley: HSC.ACC (e.g. HSC:0.ACC)           *)
    (* Beckhoff     : EL5101 terminal channel value       *)
    HSC_RawValue    : DINT;         (* Raw HSC register value *)
    HSC_Overflow    : BOOL;         (* HSC overflow bit *)

    (* Conversion constants *)
    MM_PER_REV      : REAL := 5.0;  (* Lead screw pitch (mm per rev), adjust as needed *)
    MS_TO_MIN       : REAL := 60000.0; (* ms per minute for RPM calc *)

    (* Reset edge detection *)
    Reset_Prev      : BOOL;
    Reset_Rising    : BOOL;
END_VAR

(* ---- Main Logic ---- *)

IF NOT Enable THEN
    (* Outputs hold last value when disabled *)
    Error     := FALSE;
    ErrorCode := 0;
    RETURN;
END_IF;

(* --- Input Validation --- *)
IF CountsPerRev <= 0 THEN
    Error     := TRUE;
    ErrorCode := 1; (* Invalid CountsPerRev *)
    RETURN;
END_IF;

IF SampleTime_ms <= 0.0 THEN
    Error     := TRUE;
    ErrorCode := 2; (* Invalid SampleTime *)
    RETURN;
END_IF;

Error     := FALSE;
ErrorCode := 0;

(* --- Read Raw Encoder Count from HSC Module ---
   Replace HSC_RawValue with your actual hardware address.
   Examples:
     Siemens S7-1200/1500 : HSC_RawValue := "HSC_DB".CurrentValue;
     Allen-Bradley         : HSC_RawValue := HSC[0].ACC;
     Beckhoff TwinCAT      : HSC_RawValue := GVL.EncoderChannel1;
*)
RawCount    := HSC_RawValue;
Overflow    := HSC_Overflow;

(* --- Reset Logic (Rising Edge) --- *)
Reset_Rising := Reset AND NOT Reset_Prev;
Reset_Prev   := Reset;

IF Reset_Rising THEN
    AccumCount := 0;
    PrevCount  := RawCount;
    VelocityFilter := 0.0;
END_IF;

(* --- Count Delta (handles 32-bit rollover) --- *)
CountDelta := RawCount - PrevCount;

(* Handle counter rollover (for 16-bit HSC modules, adjust limits) *)
IF CountDelta > 2147483000 THEN
    CountDelta := CountDelta - 4294967296;  (* Underflow correction *)
ELSIF CountDelta < -2147483000 THEN
    CountDelta := CountDelta + 4294967296;  (* Overflow correction *)
END_IF;

AccumCount := AccumCount + CountDelta;
PrevCount  := RawCount;

(* --- Position Calculation --- *)
Position_Rev := DINT_TO_REAL(AccumCount)
                / DINT_TO_REAL(CountsPerRev)
                / GearRatio;

Position_Deg := Position_Rev * 360.0;

Position_mm  := Position_Rev * MM_PER_REV;

(* --- Velocity Calculation (counts/scan -> RPM) --- *)
(* Raw velocity in RPM *)
VAR_TEMP
    RawVelocity_RPM : REAL;
END_VAR

RawVelocity_RPM := (DINT_TO_REAL(CountDelta)
                    / DINT_TO_REAL(CountsPerRev))
                   * (MS_TO_MIN / SampleTime_ms)
                   / GearRatio;

(* Low-pass filter to smooth velocity noise *)
VelocityFilter := VelocityFilter
                  + FilterCoeff * (RawVelocity_RPM - VelocityFilter);
Velocity_RPM   := VelocityFilter;

(* --- Direction Detection --- *)
IF CountDelta > 0 THEN
    Direction := 1;    (* Forward / CW *)
ELSIF CountDelta < 0 THEN
    Direction := -1;   (* Reverse / CCW *)
ELSE
    Direction := 0;    (* Stopped *)
END_IF;

END_FUNCTION_BLOCK


(* ===========================================================
   PROGRAM: MAIN
   Instantiates FB_EncoderReader and maps to HMI / controller
   =========================================================== *)
PROGRAM MAIN

VAR
    (* Encoder instance *)
    Encoder1    : FB_EncoderReader;

    (* HMI / Operator inputs *)
    HMI_Enable  : BOOL := TRUE;
    HMI_Reset   : BOOL := FALSE;

    (* Configuration (set via HMI or engineering tool) *)
    CFG_CountsPerRev : DINT := 1000;  (* e.g. 1000 PPR encoder *)
    CFG_GearRatio    : REAL := 1.0;
    CFG_SampleTime   : REAL := 10.0;  (* 10 ms scan cycle *)

    (* Process outputs for HMI / SCADA *)
    OUT_RawCount     : DINT;
    OUT_Position_Rev : REAL;
    OUT_Position_Deg : REAL;
    OUT_Position_mm  : REAL;
    OUT_Velocity_RPM : REAL;
    OUT_Direction    : INT;
    OUT_Overflow     : BOOL;
    OUT_Error        : BOOL;
    OUT_ErrorCode    : INT;
END_VAR

(* --- Call Encoder Function Block --- *)
Encoder1(
    Enable       := HMI_Enable,
    Reset        := HMI_Reset,
    CountsPerRev := CFG_CountsPerRev,
    GearRatio    := CFG_GearRatio,
    SampleTime_ms:= CFG_SampleTime
);

(* --- Map outputs to process variables --- *)
OUT_RawCount     := Encoder1.RawCount;
OUT_Position_Rev := Encoder1.Position_Rev;
OUT_Position_Deg := Encoder1.Position_Deg;
OUT_Position_mm  := Encoder1.Position_mm;
OUT_Velocity_RPM := Encoder1.Velocity_RPM;
OUT_Direction    := Encoder1.Direction;
OUT_Overflow     := Encoder1.Overflow;
OUT_Error        := Encoder1.Error;
OUT_ErrorCode    := Encoder1.ErrorCode;

END_PROGRAM
