"""
stats.py — Production statistics logger.
Saves session data to JSON for HMI / SCADA integration.
"""

import json
import time
import logging
from config import SystemConfig

log = logging.getLogger(__name__)


class StatsLogger:
    def __init__(self):
        self._products = []
        self._start_time = time.time()

    def record_product(self, position_mm: float, velocity_mm_s: float,
                       product_width_mm: float = 0.0):
        self._products.append({
            "timestamp"        : time.strftime("%Y-%m-%dT%H:%M:%S"),
            "position_mm"      : round(position_mm, 2),
            "velocity_mm_s"    : round(velocity_mm_s, 2),
            "product_width_mm" : round(product_width_mm, 2),
        })

    def save(self):
        data = {
            "session_start"  : time.strftime("%Y-%m-%dT%H:%M:%S",
                                             time.localtime(self._start_time)),
            "session_end"    : time.strftime("%Y-%m-%dT%H:%M:%S"),
            "total_products" : len(self._products),
            "products"       : self._products,
        }
        try:
            with open(SystemConfig.STATS_FILE, "w") as f:
                json.dump(data, f, indent=2)
            log.info("Stats saved to %s", SystemConfig.STATS_FILE)
        except IOError as e:
            log.warning("Could not save stats: %s", e)
