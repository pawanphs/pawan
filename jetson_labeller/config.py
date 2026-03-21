"""
config.py — Central configuration for Self-Adhesive Labeller (Jetson Nano)
Adjust all hardware pin assignments and tuning parameters here.
"""

# ─────────────────────────────────────────────
#  JETSON NANO GPIO PIN MAPPING  (BOARD mode)
# ─────────────────────────────────────────────
class PinConfig:
    # ── Encoder (conveyor speed feedback) ──
    ENCODER_A           = 11   # Phase A  (BOARD pin 11)
    ENCODER_B           = 13   # Phase B  (BOARD pin 13)
    ENCODER_PPR         = 1000 # Pulses per revolution

    # ── Product Detection ──
    PRODUCT_SENSOR_PIN  = 15   # Photoelectric / inductive sensor (NPN, active-LOW)
    SENSOR_DEBOUNCE_MS  = 5    # Debounce time in milliseconds

    # ── Label Dispenser Motor (stepper via DIR/STEP driver, e.g. DRV8825) ──
    DISP_STEP_PIN       = 29   # STEP pulse
    DISP_DIR_PIN        = 31   # Direction
    DISP_ENABLE_PIN     = 33   # LOW = enabled
    DISP_STEPS_PER_LABEL= 200  # Nominal steps per label (auto-calibrated at runtime)
    DISP_STEP_DELAY_US  = 500  # Microseconds between step pulses

    # ── Label Gap Sensor (optical sensor over label liner) ──────────────────
    # Detects the transparent gap between labels on the backing paper.
    # NPN type: pulls LOW when gap is under the sensor beam.
    LABEL_GAP_PIN        = 32  # BOARD pin 32
    # Steps to give AFTER gap is detected — fixed mechanical offset
    # from gap sensor position to label peel point. Tune per machine.
    DISP_POST_GAP_STEPS  = 40
    # Max steps to search for gap before declaring a jam/label-out fault
    DISP_GAP_MAX_STEPS   = 400

    # ── Label Apply Solenoid / Tamp Pad ──
    SOLENOID_PIN        = 35   # Tamp solenoid output (active-HIGH relay)
    SOLENOID_DWELL_MS   = 80   # Time solenoid stays extended (ms)

    # ── Status LEDs ──
    LED_READY_PIN       = 37   # Green — system ready
    LED_FAULT_PIN       = 38   # Red   — fault/error
    LED_RUN_PIN         = 40   # Blue  — labelling active

    # ── Emergency Stop ──
    ESTOP_PIN           = 36   # Active-LOW E-stop input


# ─────────────────────────────────────────────
#  CONVEYOR / PROCESS PARAMETERS
# ─────────────────────────────────────────────
class ConveyorConfig:
    PULLEY_DIAMETER_MM  = 60.0     # Drive pulley diameter
    GEAR_RATIO          = 1.0      # Gearbox ratio (1.0 = direct drive)
    MAX_SPEED_MM_S      = 500.0    # Maximum conveyor speed (mm/s)
    LABEL_OFFSET_MM     = 80.0     # Distance from sensor to label apply point
    LABEL_LENGTH_MM     = 50.0     # Label length along conveyor direction
    PRODUCT_MIN_GAP_MM  = 30.0     # Minimum gap between products


# ─────────────────────────────────────────────
#  CAMERA CONFIGURATION
# ─────────────────────────────────────────────
class CameraConfig:
    ENABLED             = True     # Set False to use sensor-only mode
    SOURCE              = 0        # 0 = CSI cam, or '/dev/video0' for USB
    WIDTH               = 1280
    HEIGHT              = 720
    FPS                 = 30
    # Region of interest for product detection (x, y, w, h) in pixels
    ROI                 = (400, 200, 480, 320)
    # Minimum contour area to count as a product (pixels²)
    MIN_PRODUCT_AREA    = 5000
    # GStreamer pipeline for Jetson CSI camera
    GST_PIPELINE = (
        "nvarguscamerasrc sensor-id=0 ! "
        "video/x-raw(memory:NVMM), width=1280, height=720, framerate=30/1 ! "
        "nvvidconv flip-method=0 ! "
        "video/x-raw, width=1280, height=720, format=BGRx ! "
        "videoconvert ! video/x-raw, format=BGR ! appsink"
    )


# ─────────────────────────────────────────────
#  LABEL COUNTER / LOGGING
# ─────────────────────────────────────────────
class SystemConfig:
    LOG_FILE            = "/var/log/labeller.log"
    STATS_FILE          = "/home/user/pawan/jetson_labeller/stats.json"
    MAX_LABEL_FAULTS    = 3        # Faults before auto-stop
    WATCHDOG_TIMEOUT_S  = 5.0     # Seconds before watchdog fires
    DEBUG_DISPLAY       = True     # Show OpenCV debug window
