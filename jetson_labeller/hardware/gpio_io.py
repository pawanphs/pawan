"""
gpio_io.py — GPIO I/O management for sensors, LEDs, solenoid, and E-stop.
"""

import time
import threading
import Jetson.GPIO as GPIO

from config import PinConfig


class GpioIO:
    """
    Manages all digital I/O except the encoder (handled by ConveyorEncoder).

    Inputs  : product sensor, E-stop
    Outputs : stepper STEP/DIR/EN, solenoid, status LEDs
    """

    def __init__(self, product_callback=None, estop_callback=None):
        """
        Args:
            product_callback : callable() triggered on product detection rising edge
            estop_callback   : callable() triggered when E-stop is pressed
        """
        self._product_cb = product_callback
        self._estop_cb   = estop_callback
        self._estop_active = False

        GPIO.setmode(GPIO.BOARD)
        self._setup_outputs()
        self._setup_inputs()

    # ── GPIO Setup ───────────────────────────────────────────────────────

    def _setup_outputs(self):
        outputs = [
            PinConfig.DISP_STEP_PIN,
            PinConfig.DISP_DIR_PIN,
            PinConfig.DISP_ENABLE_PIN,
            PinConfig.SOLENOID_PIN,
            PinConfig.LED_READY_PIN,
            PinConfig.LED_FAULT_PIN,
            PinConfig.LED_RUN_PIN,
        ]
        GPIO.setup(outputs, GPIO.OUT, initial=GPIO.LOW)
        # Disable stepper by default (active-LOW enable)
        GPIO.output(PinConfig.DISP_ENABLE_PIN, GPIO.HIGH)

    def _setup_inputs(self):
        GPIO.setup(PinConfig.PRODUCT_SENSOR_PIN, GPIO.IN, pull_up_down=GPIO.PUD_UP)
        GPIO.setup(PinConfig.ESTOP_PIN,          GPIO.IN, pull_up_down=GPIO.PUD_UP)
        # Label gap sensor — polled inside the step loop, no ISR needed
        GPIO.setup(PinConfig.LABEL_GAP_PIN,      GPIO.IN, pull_up_down=GPIO.PUD_UP)

        GPIO.add_event_detect(
            PinConfig.PRODUCT_SENSOR_PIN,
            GPIO.FALLING,   # NPN sensor pulls LOW when product detected
            callback=self._on_product_detected,
            bouncetime=PinConfig.SENSOR_DEBOUNCE_MS
        )
        GPIO.add_event_detect(
            PinConfig.ESTOP_PIN,
            GPIO.FALLING,
            callback=self._on_estop,
            bouncetime=20
        )

    # ── Interrupt Handlers ───────────────────────────────────────────────

    def _on_product_detected(self, channel):
        if not self._estop_active and self._product_cb:
            self._product_cb()

    def _on_estop(self, channel):
        self._estop_active = True
        self.set_led_fault(True)
        self.set_led_run(False)
        self.solenoid_retract()
        self.stepper_disable()
        if self._estop_cb:
            self._estop_cb()

    # ── Stepper Motor (Dispenser) ─────────────────────────────────────────

    def stepper_enable(self):
        GPIO.output(PinConfig.DISP_ENABLE_PIN, GPIO.LOW)

    def stepper_disable(self):
        GPIO.output(PinConfig.DISP_ENABLE_PIN, GPIO.HIGH)

    def stepper_set_direction(self, forward: bool = True):
        GPIO.output(PinConfig.DISP_DIR_PIN, GPIO.HIGH if forward else GPIO.LOW)

    def stepper_step(self, steps: int, delay_us: int = PinConfig.DISP_STEP_DELAY_US):
        """
        Generate 'steps' pulses on STEP pin.
        Each pulse advances the label strip by one micro-step.
        """
        half_delay = delay_us / 2 / 1_000_000  # convert µs to seconds
        for _ in range(steps):
            GPIO.output(PinConfig.DISP_STEP_PIN, GPIO.HIGH)
            time.sleep(half_delay)
            GPIO.output(PinConfig.DISP_STEP_PIN, GPIO.LOW)
            time.sleep(half_delay)

    def stepper_step_until_gap(self,
                               max_steps: int = PinConfig.DISP_GAP_MAX_STEPS,
                               delay_us:  int = PinConfig.DISP_STEP_DELAY_US) -> int:
        """
        Step motor one pulse at a time, checking the label gap sensor after
        every pulse.  Stops as soon as the gap sensor reads LOW (gap detected).

        Returns:
            Number of steps taken when gap was found.
        Raises:
            RuntimeError if gap not detected within max_steps (jam / label-out).
        """
        half_delay = delay_us / 2 / 1_000_000
        for n in range(1, max_steps + 1):
            GPIO.output(PinConfig.DISP_STEP_PIN, GPIO.HIGH)
            time.sleep(half_delay)
            GPIO.output(PinConfig.DISP_STEP_PIN, GPIO.LOW)
            time.sleep(half_delay)
            if GPIO.input(PinConfig.LABEL_GAP_PIN) == GPIO.LOW:  # gap detected
                return n
        raise RuntimeError(
            f"Label gap not detected within {max_steps} steps — jam or label roll empty"
        )

    # ── Solenoid (Tamp Pad) ────────────────────────────────────────────────

    def solenoid_extend(self):
        """Extend tamp pad — applies label to product."""
        GPIO.output(PinConfig.SOLENOID_PIN, GPIO.HIGH)

    def solenoid_retract(self):
        """Retract tamp pad."""
        GPIO.output(PinConfig.SOLENOID_PIN, GPIO.LOW)

    def solenoid_pulse(self, dwell_ms: int = PinConfig.SOLENOID_DWELL_MS):
        """Extend solenoid for dwell_ms then retract automatically."""
        self.solenoid_extend()
        time.sleep(dwell_ms / 1000.0)
        self.solenoid_retract()

    # ── Status LEDs ────────────────────────────────────────────────────────

    def set_led_ready(self, state: bool):
        GPIO.output(PinConfig.LED_READY_PIN, GPIO.HIGH if state else GPIO.LOW)

    def set_led_fault(self, state: bool):
        GPIO.output(PinConfig.LED_FAULT_PIN, GPIO.HIGH if state else GPIO.LOW)

    def set_led_run(self, state: bool):
        GPIO.output(PinConfig.LED_RUN_PIN, GPIO.HIGH if state else GPIO.LOW)

    # ── Sensor State ──────────────────────────────────────────────────────

    @property
    def product_present(self) -> bool:
        return GPIO.input(PinConfig.PRODUCT_SENSOR_PIN) == GPIO.LOW

    @property
    def label_gap_present(self) -> bool:
        """True when the gap between labels is currently under the sensor."""
        return GPIO.input(PinConfig.LABEL_GAP_PIN) == GPIO.LOW

    @property
    def estop_active(self) -> bool:
        return self._estop_active

    def reset_estop(self):
        if GPIO.input(PinConfig.ESTOP_PIN) == GPIO.HIGH:  # physically released
            self._estop_active = False
            self.set_led_fault(False)
            return True
        return False

    # ── Cleanup ────────────────────────────────────────────────────────────

    def cleanup(self):
        self.stepper_disable()
        self.solenoid_retract()
        self.set_led_ready(False)
        self.set_led_fault(False)
        self.set_led_run(False)
        GPIO.cleanup()
