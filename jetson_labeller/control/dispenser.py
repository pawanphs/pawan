"""
dispenser.py — Label dispenser and applicator control.

Responsibilities:
  1. Advance label strip (stepper motor) to peel next label
  2. Wait for product to reach apply point (encoder-tracked delay)
  3. Fire solenoid tamp to press label onto product
  4. Track fault count and inhibit on repeated failures
"""

import threading
import time
import logging

from config import PinConfig, ConveyorConfig

log = logging.getLogger(__name__)


class LabelDispenser:
    """
    Controls the label peeling motor and tamp solenoid.
    Thread-safe — apply_label() can be called from sensor ISR context.
    """

    def __init__(self, gpio_io, encoder):
        """
        Args:
            gpio_io : GpioIO instance
            encoder : ConveyorEncoder instance
        """
        self._io       = gpio_io
        self._enc      = encoder
        self._lock     = threading.Lock()
        self._busy     = False
        self._fault_count = 0
        self._label_count = 0
        self._inhibited   = False

    # ── Public API ────────────────────────────────────────────────────────

    def apply_label(self):
        """
        Called when a product is detected at the sensor.
        Calculates the encoder distance to travel before firing,
        then dispatches the sequence in a background thread.
        """
        if self._inhibited:
            log.warning("Dispenser inhibited (too many faults). Reset required.")
            return
        if self._io.estop_active:
            return

        with self._lock:
            if self._busy:
                log.warning("apply_label() called while dispenser busy — skipped")
                return
            self._busy = True

        # Capture encoder position at moment of detection
        trigger_position_mm = self._enc.position_mm

        t = threading.Thread(
            target=self._dispense_sequence,
            args=(trigger_position_mm,),
            daemon=True,
            name="dispense"
        )
        t.start()

    @property
    def label_count(self) -> int:
        return self._label_count

    @property
    def fault_count(self) -> int:
        return self._fault_count

    @property
    def is_inhibited(self) -> bool:
        return self._inhibited

    def reset_faults(self):
        self._fault_count = 0
        self._inhibited   = False
        log.info("Dispenser faults cleared")

    # ── Dispense Sequence ─────────────────────────────────────────────────

    def _dispense_sequence(self, trigger_pos_mm: float):
        """
        Full label application sequence:
          1. Advance label strip (peel label from liner)
          2. Wait for product to travel LABEL_OFFSET_MM past sensor
          3. Fire tamp solenoid to apply label
        """
        try:
            # ── Step 1: Advance label strip ──────────────────────────────
            self._advance_label_strip()

            # ── Step 2: Wait for product to reach apply point ────────────
            target_pos_mm = trigger_pos_mm + ConveyorConfig.LABEL_OFFSET_MM
            self._wait_for_position(target_pos_mm)

            if self._io.estop_active:
                return

            # ── Step 3: Apply label ───────────────────────────────────────
            log.info("Applying label #%d", self._label_count + 1)
            self._io.solenoid_pulse(PinConfig.SOLENOID_DWELL_MS)

            self._label_count += 1
            log.info("Label #%d applied. Total: %d", self._label_count, self._label_count)

        except Exception as exc:
            self._fault_count += 1
            log.error("Dispense fault #%d: %s", self._fault_count, exc)
            self._io.set_led_fault(True)
            from config import SystemConfig
            if self._fault_count >= SystemConfig.MAX_LABEL_FAULTS:
                self._inhibited = True
                log.critical("Max faults reached — dispenser inhibited!")

        finally:
            with self._lock:
                self._busy = False

    # ── Label Strip Advance (closed-loop via gap sensor) ──────────────────

    def _advance_label_strip(self):
        """
        Advance label strip using the gap sensor for closed-loop positioning.

        Sequence:
          1. Step one pulse at a time, reading gap sensor after every pulse.
          2. On gap detected  → immediately step POST_GAP_STEPS more (fixed
             mechanical offset: gap sensor position → label peel point).
          3. Stop motor — label is now correctly positioned at the peel plate.

        If the gap is not found within DISP_GAP_MAX_STEPS, a RuntimeError is
        raised which the caller converts to a dispense fault.
        """
        self._io.stepper_enable()
        self._io.stepper_set_direction(forward=True)
        try:
            # Phase 1: step until gap sensor fires
            steps_to_gap = self._io.stepper_step_until_gap(
                max_steps = PinConfig.DISP_GAP_MAX_STEPS,
                delay_us  = PinConfig.DISP_STEP_DELAY_US
            )
            log.debug("Gap detected after %d steps", steps_to_gap)

            # Phase 2: fixed remaining pulses to reach peel point
            self._io.stepper_step(
                steps    = PinConfig.DISP_POST_GAP_STEPS,
                delay_us = PinConfig.DISP_STEP_DELAY_US
            )
            log.debug("Label advanced %d post-gap steps to peel point",
                      PinConfig.DISP_POST_GAP_STEPS)
        finally:
            self._io.stepper_disable()

    # ── Position Wait (encoder-synchronised) ──────────────────────────────

    def _wait_for_position(self, target_mm: float, timeout_s: float = 5.0):
        """
        Block until conveyor encoder reports target_mm or timeout expires.
        Uses short polling (0.5 ms) for sub-mm precision.
        """
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            if self._enc.position_mm >= target_mm:
                return
            if self._io.estop_active:
                return
            time.sleep(0.0005)   # 0.5 ms poll
        log.warning("Wait-for-position timed out (target=%.1f mm, current=%.1f mm)",
                    target_mm, self._enc.position_mm)
