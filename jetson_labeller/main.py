#!/usr/bin/env python3
"""
main.py — Self-Adhesive Labeller Controller for Jetson Nano
============================================================
System state machine:

    IDLE ──start──► RUNNING ──estop──► FAULT
                        │                 │
                        └──────reset──────┘

Run:
    sudo python3 main.py [--no-camera] [--debug]

Android HMI (MQTT):
    Broker runs on Jetson:  mosquitto -c /etc/mosquitto/mosquitto.conf
    Status topic  : labeller/status   (Jetson → Android, every 500 ms)
    Command topic : labeller/command  (Android → Jetson)
    Alert topic   : labeller/alert    (Jetson → Android, on events)
"""

import sys
import time
import signal
import logging
import argparse
import json
from enum import Enum, auto

# ── Allow running from project root ──────────────────────────────────────
import os
sys.path.insert(0, os.path.dirname(__file__))

from config import SystemConfig, CameraConfig, ConveyorConfig, PinConfig
from hardware.encoder import ConveyorEncoder
from hardware.gpio_io  import GpioIO
from control.dispenser import LabelDispenser
from vision.product_detector import ProductDetector
from utils.stats import StatsLogger
from comms.mqtt_bridge import MqttBridge

# ── Logging setup ─────────────────────────────────────────────────────────
logging.basicConfig(
    level=logging.DEBUG,
    format="%(asctime)s  %(levelname)-8s  %(name)s — %(message)s",
    handlers=[
        logging.StreamHandler(sys.stdout),
        logging.FileHandler(SystemConfig.LOG_FILE, mode='a'),
    ]
)
log = logging.getLogger("labeller.main")


# ─────────────────────────────────────────────
#  STATE MACHINE
# ─────────────────────────────────────────────
class MachineState(Enum):
    IDLE    = auto()
    RUNNING = auto()
    FAULT   = auto()
    SHUTDOWN= auto()


class SelfAdhesiveLabeller:
    """
    Top-level controller — orchestrates all subsystems via a state machine.
    """

    def __init__(self, args):
        self.state   = MachineState.IDLE
        self._args   = args
        self._stats  = StatsLogger()

        log.info("=" * 55)
        log.info("  Self-Adhesive Labeller — Jetson Nano")
        log.info("=" * 55)

        # ── Initialise hardware ──────────────────────────────────────────
        log.info("Initialising encoder…")
        self.encoder   = ConveyorEncoder()

        log.info("Initialising GPIO I/O…")
        self.gpio      = GpioIO(
            product_callback = self._on_product_sensor,
            estop_callback   = self._on_estop
        )

        log.info("Initialising label dispenser…")
        self.dispenser = LabelDispenser(self.gpio, self.encoder)

        # ── Camera / Vision ───────────────────────────────────────────────
        use_camera = CameraConfig.ENABLED and not args.no_camera
        if use_camera:
            log.info("Initialising product detector (camera)…")
            self.detector = ProductDetector(
                detection_callback = self._on_product_camera,
                velocity_getter    = lambda: self.encoder.velocity_mm_s
            )
        else:
            log.info("Camera disabled — running in photoelectric sensor mode")
            self.detector = None

        # ── MQTT bridge (Android HMI) ─────────────────────────────────────
        log.info("Initialising MQTT bridge…")
        self.mqtt = MqttBridge(self)
        self.mqtt.start()

        # ── OS signal handling ────────────────────────────────────────────
        signal.signal(signal.SIGINT,  self._signal_handler)
        signal.signal(signal.SIGTERM, self._signal_handler)

    # ── State Transitions ─────────────────────────────────────────────────

    def start(self):
        if self.state != MachineState.IDLE:
            log.warning("start() called in state %s — ignored", self.state)
            return
        log.info("Starting labeller…")
        self.encoder.reset()
        self.gpio.set_led_ready(True)
        self.gpio.set_led_run(True)
        self.gpio.set_led_fault(False)
        if self.detector:
            self.detector.start()
        self.state = MachineState.RUNNING
        log.info("State → RUNNING")

    def stop(self):
        log.info("Stopping labeller…")
        self.state = MachineState.IDLE
        self.gpio.set_led_run(False)
        if self.detector:
            self.detector.stop()
        self._print_stats()

    def fault(self, reason: str = ""):
        log.error("FAULT: %s", reason)
        self.state = MachineState.FAULT
        self.gpio.set_led_fault(True)
        self.gpio.set_led_run(False)
        if self.detector:
            self.detector.stop()
        if hasattr(self, 'mqtt'):
            self.mqtt.publish_alert("fault", reason or "Unspecified fault")

    def reset_fault(self):
        if self.gpio.reset_estop():
            self.dispenser.reset_faults()
            self.gpio.set_led_fault(False)
            self.state = MachineState.IDLE
            log.info("Fault cleared — state → IDLE")
            self.start()
        else:
            log.warning("E-stop still active — physically release before reset")

    # ── Product Detection Callbacks ───────────────────────────────────────

    def _on_product_sensor(self):
        """Called from GPIO ISR when photoelectric sensor fires."""
        if self.state != MachineState.RUNNING:
            return
        vel = self.encoder.velocity_mm_s
        pos = self.encoder.position_mm
        log.info("Sensor trigger  | belt: %.1f mm/s | pos: %.1f mm", vel, pos)
        self._stats.record_product(pos, vel)
        self.dispenser.apply_label()

    def _on_product_camera(self, width_mm: float):
        """Called from camera thread when OpenCV detects a product."""
        if self.state != MachineState.RUNNING:
            return
        vel = self.encoder.velocity_mm_s
        log.info("Camera trigger  | width: %.1f mm | belt: %.1f mm/s", width_mm, vel)
        # Camera detection supplements the sensor; dispenser fires via sensor
        # This callback can be used for logging, QC checks, or camera-only mode
        self._stats.record_product(self.encoder.position_mm, vel,
                                   product_width_mm=width_mm)

    def _on_estop(self):
        self.fault("E-STOP pressed")

    # ── Main Loop ─────────────────────────────────────────────────────────

    def run(self):
        self.start()
        log.info("Labeller running. Press Ctrl+C to stop.")
        log.info("%-20s %-10s %-12s %-10s %-8s",
                 "Time", "State", "Belt mm/s", "Pos mm", "Labels")
        try:
            while self.state not in (MachineState.SHUTDOWN,):
                self._watchdog()
                self._print_status_line()

                if self.state == MachineState.FAULT:
                    log.info("Waiting for fault reset…")
                    time.sleep(2.0)

                time.sleep(0.5)

        except KeyboardInterrupt:
            pass
        finally:
            self.shutdown()

    # ── Watchdog ──────────────────────────────────────────────────────────

    def _watchdog(self):
        if self.dispenser.is_inhibited:
            self.fault("Dispenser inhibited by repeated faults")

    # ── Utilities ─────────────────────────────────────────────────────────

    def _print_status_line(self):
        log.debug("%-20s %-10s %-12.1f %-10.1f %-8d",
                  time.strftime("%H:%M:%S"),
                  self.state.name,
                  self.encoder.velocity_mm_s,
                  self.encoder.position_mm,
                  self.dispenser.label_count)

    def _print_stats(self):
        log.info("─" * 40)
        log.info("Session summary:")
        log.info("  Labels applied : %d",  self.dispenser.label_count)
        log.info("  Faults         : %d",  self.dispenser.fault_count)
        log.info("─" * 40)
        self._stats.save()

    def shutdown(self):
        log.info("Shutting down…")
        self.state = MachineState.SHUTDOWN
        if self.detector:
            self.detector.stop()
        if hasattr(self, 'mqtt'):
            self.mqtt.stop()
        self.encoder.cleanup()
        self.gpio.cleanup()
        self._stats.save()
        log.info("Goodbye.")

    def _signal_handler(self, sig, frame):
        log.info("Signal %d received", sig)
        self.state = MachineState.SHUTDOWN


# ─────────────────────────────────────────────
#  ENTRY POINT
# ─────────────────────────────────────────────
def parse_args():
    parser = argparse.ArgumentParser(description="Self-Adhesive Labeller (Jetson Nano)")
    parser.add_argument("--no-camera", action="store_true",
                        help="Disable camera; use photoelectric sensor only")
    parser.add_argument("--debug", action="store_true",
                        help="Enable verbose debug logging")
    return parser.parse_args()


if __name__ == "__main__":
    args = parse_args()
    if args.debug:
        logging.getLogger().setLevel(logging.DEBUG)

    labeller = SelfAdhesiveLabeller(args)
    labeller.run()
