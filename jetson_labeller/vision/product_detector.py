"""
product_detector.py — OpenCV-based product detection on Jetson Nano camera.

Runs in a background thread. Detects product leading edge entering the
camera ROI and fires a callback with the estimated product width (mm).
Falls back gracefully when camera is unavailable.
"""

import cv2
import numpy as np
import threading
import time
import logging

from config import CameraConfig, ConveyorConfig

log = logging.getLogger(__name__)


class ProductDetector:
    """
    Uses a camera + background subtraction to detect products on the conveyor.
    The callback is fired once per product, carrying the detected width in mm.
    """

    def __init__(self, detection_callback=None, velocity_getter=None):
        """
        Args:
            detection_callback : callable(width_mm: float) — fired when product detected
            velocity_getter    : callable() -> float — returns current belt speed mm/s
        """
        self._callback       = detection_callback
        self._vel_getter     = velocity_getter or (lambda: 100.0)
        self._running        = False
        self._cap            = None
        self._bg_subtractor  = cv2.createBackgroundSubtractorMOG2(
                                   history=200, varThreshold=40, detectShadows=False)
        self._last_detect_t  = 0.0
        self._min_gap_s      = ConveyorConfig.PRODUCT_MIN_GAP_MM / max(self._vel_getter(), 1)

        # Pixels-per-mm calibration (update after physical calibration)
        self._px_per_mm      = CameraConfig.WIDTH / 300.0  # assume 300mm FOV width

    # ── Camera Open ───────────────────────────────────────────────────────

    def _open_camera(self) -> bool:
        if isinstance(CameraConfig.SOURCE, int):
            # Try GStreamer CSI pipeline first, fall back to V4L2
            self._cap = cv2.VideoCapture(CameraConfig.GST_PIPELINE,
                                         cv2.CAP_GSTREAMER)
            if not self._cap.isOpened():
                log.warning("CSI camera failed, trying /dev/video0")
                self._cap = cv2.VideoCapture(0)
        else:
            self._cap = cv2.VideoCapture(CameraConfig.SOURCE)

        if not self._cap.isOpened():
            log.error("Cannot open camera — running in sensor-only mode")
            return False

        self._cap.set(cv2.CAP_PROP_FRAME_WIDTH,  CameraConfig.WIDTH)
        self._cap.set(cv2.CAP_PROP_FRAME_HEIGHT, CameraConfig.HEIGHT)
        self._cap.set(cv2.CAP_PROP_FPS,          CameraConfig.FPS)
        log.info("Camera opened: %dx%d @ %d fps",
                 CameraConfig.WIDTH, CameraConfig.HEIGHT, CameraConfig.FPS)
        return True

    # ── Detection Logic ───────────────────────────────────────────────────

    def _process_frame(self, frame: np.ndarray) -> tuple:
        """
        Returns (detected: bool, width_px: int, annotated_frame: np.ndarray).
        """
        rx, ry, rw, rh = CameraConfig.ROI
        roi = frame[ry:ry+rh, rx:rx+rw]

        # Background subtraction
        fg_mask = self._bg_subtractor.apply(roi)

        # Morphological cleanup
        kernel  = cv2.getStructuringElement(cv2.MORPH_RECT, (5, 5))
        fg_mask = cv2.morphologyEx(fg_mask, cv2.MORPH_OPEN,  kernel)
        fg_mask = cv2.morphologyEx(fg_mask, cv2.MORPH_CLOSE, kernel)

        # Find contours
        contours, _ = cv2.findContours(fg_mask, cv2.RETR_EXTERNAL,
                                        cv2.CHAIN_APPROX_SIMPLE)

        detected  = False
        width_px  = 0
        annotated = frame.copy()

        # Draw ROI
        cv2.rectangle(annotated, (rx, ry), (rx+rw, ry+rh), (0, 255, 0), 2)

        for cnt in contours:
            area = cv2.contourArea(cnt)
            if area < CameraConfig.MIN_PRODUCT_AREA:
                continue

            x, y, w, h = cv2.boundingRect(cnt)
            # Shift bounding box back to full frame coordinates
            x += rx; y += ry

            cv2.rectangle(annotated, (x, y), (x+w, y+h), (0, 0, 255), 2)
            cv2.putText(annotated, f"{w}px / {w/self._px_per_mm:.1f}mm",
                        (x, y - 8), cv2.FONT_HERSHEY_SIMPLEX, 0.6,
                        (255, 255, 0), 2)

            if w > width_px:
                width_px = w
                detected = True

        return detected, width_px, annotated

    # ── Background Thread ─────────────────────────────────────────────────

    def _capture_loop(self):
        while self._running:
            if self._cap is None or not self._cap.isOpened():
                time.sleep(0.5)
                continue

            ret, frame = self._cap.read()
            if not ret:
                log.warning("Frame read failed, retrying…")
                time.sleep(0.05)
                continue

            detected, width_px, annotated = self._process_frame(frame)

            now = time.monotonic()
            gap_ok = (now - self._last_detect_t) > (
                ConveyorConfig.PRODUCT_MIN_GAP_MM / max(self._vel_getter(), 1))

            if detected and gap_ok:
                self._last_detect_t = now
                width_mm = width_px / self._px_per_mm
                log.info("Product detected — width: %.1f mm", width_mm)
                if self._callback:
                    self._callback(width_mm)

            if CameraConfig.DEBUG_DISPLAY:
                vel = self._vel_getter()
                cv2.putText(annotated,
                            f"Belt: {vel:.1f} mm/s",
                            (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.8,
                            (0, 255, 255), 2)
                cv2.imshow("Labeller — Product Detector", annotated)
                if cv2.waitKey(1) & 0xFF == ord('q'):
                    self._running = False

    # ── Public API ────────────────────────────────────────────────────────

    def start(self):
        if not CameraConfig.ENABLED:
            log.info("Camera disabled in config — sensor-only mode active")
            return
        if not self._open_camera():
            return
        self._running = True
        t = threading.Thread(target=self._capture_loop, daemon=True, name="detector")
        t.start()
        log.info("Product detector started")

    def stop(self):
        self._running = False
        if self._cap and self._cap.isOpened():
            self._cap.release()
        cv2.destroyAllWindows()
        log.info("Product detector stopped")
