"""
encoder.py — Quadrature encoder reader using Jetson Nano GPIO interrupts.
Tracks conveyor belt position and velocity in real time.
"""

import threading
import time
import math
import Jetson.GPIO as GPIO

from config import PinConfig, ConveyorConfig


class ConveyorEncoder:
    """
    Reads a quadrature (A/B) encoder on Jetson Nano GPIO.
    Provides position (mm) and velocity (mm/s) of the conveyor belt.
    """

    def __init__(self):
        self._count      = 0          # Raw pulse count (thread-safe via lock)
        self._prev_count = 0
        self._prev_time  = time.monotonic()
        self._velocity   = 0.0        # mm/s
        self._lock       = threading.Lock()

        # Precompute mm per pulse
        circumference_mm     = math.pi * ConveyorConfig.PULLEY_DIAMETER_MM
        pulses_per_rev       = PinConfig.ENCODER_PPR * 4   # 4× quadrature
        self._mm_per_pulse   = (circumference_mm / pulses_per_rev) / ConveyorConfig.GEAR_RATIO

        self._setup_gpio()
        self._start_velocity_thread()

    # ── Setup ────────────────────────────────────────────────────────────

    def _setup_gpio(self):
        GPIO.setmode(GPIO.BOARD)
        GPIO.setup(PinConfig.ENCODER_A, GPIO.IN)
        GPIO.setup(PinConfig.ENCODER_B, GPIO.IN)

        # Interrupt on every edge of Phase A for 2× counting
        # Add both edges for 4× (quadrature) counting
        GPIO.add_event_detect(PinConfig.ENCODER_A, GPIO.BOTH,
                              callback=self._on_encoder_edge)
        GPIO.add_event_detect(PinConfig.ENCODER_B, GPIO.BOTH,
                              callback=self._on_encoder_edge)

    def _on_encoder_edge(self, channel):
        """ISR — called on each encoder edge. Determines direction via A/B phase."""
        a = GPIO.input(PinConfig.ENCODER_A)
        b = GPIO.input(PinConfig.ENCODER_B)

        # Standard quadrature decode table
        if channel == PinConfig.ENCODER_A:
            direction = 1 if (a != b) else -1
        else:
            direction = 1 if (a == b) else -1

        with self._lock:
            self._count += direction

    # ── Velocity Thread ──────────────────────────────────────────────────

    def _start_velocity_thread(self):
        t = threading.Thread(target=self._velocity_loop, daemon=True)
        t.start()

    def _velocity_loop(self):
        """Recalculate velocity every 50 ms."""
        interval = 0.05
        while True:
            time.sleep(interval)
            with self._lock:
                delta_count = self._count - self._prev_count
                self._prev_count = self._count

            delta_mm        = delta_count * self._mm_per_pulse
            self._velocity  = delta_mm / interval   # mm/s

    # ── Public API ────────────────────────────────────────────────────────

    @property
    def position_mm(self) -> float:
        """Current conveyor position in mm since last reset."""
        with self._lock:
            return self._count * self._mm_per_pulse

    @property
    def velocity_mm_s(self) -> float:
        """Conveyor belt speed in mm/s (positive = forward)."""
        return self._velocity

    @property
    def raw_count(self) -> int:
        with self._lock:
            return self._count

    def reset(self):
        """Reset position counter to zero."""
        with self._lock:
            self._count      = 0
            self._prev_count = 0

    def cleanup(self):
        GPIO.remove_event_detect(PinConfig.ENCODER_A)
        GPIO.remove_event_detect(PinConfig.ENCODER_B)
