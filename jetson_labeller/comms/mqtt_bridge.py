"""
mqtt_bridge.py — MQTT communication bridge between Jetson labeller and Android HMI.

Topics published (Jetson → Android):
  labeller/status   — machine state, speed, position, counts  (every 500 ms)
  labeller/alert    — fault / warning messages (on event)

Topics subscribed (Android → Jetson):
  labeller/command  — start | stop | reset | reset_encoder | set_config
"""

import json
import time
import threading
import logging
import paho.mqtt.client as mqtt

log = logging.getLogger(__name__)

# ── Default broker config (override in config.py or .env) ────────────────
BROKER_HOST    = "localhost"   # Mosquitto runs on same Jetson
BROKER_PORT    = 1883
KEEPALIVE_S    = 60
CLIENT_ID      = "jetson_labeller"
PUBLISH_HZ     = 2            # Status publish frequency (times/sec)

# MQTT Topics
TOPIC_STATUS   = "labeller/status"
TOPIC_ALERT    = "labeller/alert"
TOPIC_COMMAND  = "labeller/command"


class MqttBridge:
    """
    Connects to a local Mosquitto broker and:
      - Publishes live machine status to Android HMI
      - Receives control commands from Android HMI
    """

    def __init__(self, labeller):
        """
        Args:
            labeller: SelfAdhesiveLabeller instance (for state + subsystems)
        """
        self._labeller  = labeller
        self._client    = mqtt.Client(client_id=CLIENT_ID,
                                      protocol=mqtt.MQTTv311)
        self._running   = False
        self._thread    = None

        self._client.on_connect    = self._on_connect
        self._client.on_disconnect = self._on_disconnect
        self._client.on_message    = self._on_message

    # ── Connect / Disconnect ──────────────────────────────────────────────

    def start(self):
        try:
            self._client.connect(BROKER_HOST, BROKER_PORT, KEEPALIVE_S)
            self._client.loop_start()
            self._running = True
            self._thread = threading.Thread(
                target=self._publish_loop, daemon=True, name="mqtt-pub")
            self._thread.start()
            log.info("MQTT bridge started → broker %s:%d", BROKER_HOST, BROKER_PORT)
        except Exception as e:
            log.error("MQTT connect failed: %s — HMI disabled", e)

    def stop(self):
        self._running = False
        self.publish_alert("system", "Labeller shutting down")
        time.sleep(0.2)
        self._client.loop_stop()
        self._client.disconnect()
        log.info("MQTT bridge stopped")

    # ── MQTT Callbacks ────────────────────────────────────────────────────

    def _on_connect(self, client, userdata, flags, rc):
        if rc == 0:
            log.info("MQTT connected to broker")
            client.subscribe(TOPIC_COMMAND)
            log.info("Subscribed to %s", TOPIC_COMMAND)
            self.publish_alert("system", "Labeller online")
        else:
            log.error("MQTT connection refused (rc=%d)", rc)

    def _on_disconnect(self, client, userdata, rc):
        if rc != 0:
            log.warning("MQTT unexpected disconnect (rc=%d) — will auto-reconnect", rc)

    def _on_message(self, client, userdata, msg):
        """Handle incoming commands from Android HMI."""
        try:
            payload = json.loads(msg.payload.decode("utf-8"))
            cmd     = payload.get("command", "").lower()
            log.info("MQTT command received: %s", payload)

            if   cmd == "start":
                self._labeller.start()

            elif cmd == "stop":
                self._labeller.stop()

            elif cmd == "reset":
                self._labeller.reset_fault()

            elif cmd == "reset_encoder":
                self._labeller.encoder.reset()
                log.info("Encoder reset via HMI")

            elif cmd == "set_config":
                self._handle_set_config(payload)

            else:
                log.warning("Unknown command: %s", cmd)

        except json.JSONDecodeError as e:
            log.error("Bad MQTT payload: %s", e)

    # ── Config Update from HMI ─────────────────────────────────────────────

    def _handle_set_config(self, payload: dict):
        """Allow HMI to update runtime parameters."""
        from config import ConveyorConfig, PinConfig
        changed = []

        if "label_offset_mm" in payload:
            ConveyorConfig.LABEL_OFFSET_MM = float(payload["label_offset_mm"])
            changed.append(f"label_offset_mm={ConveyorConfig.LABEL_OFFSET_MM}")

        if "solenoid_dwell_ms" in payload:
            PinConfig.SOLENOID_DWELL_MS = int(payload["solenoid_dwell_ms"])
            changed.append(f"solenoid_dwell_ms={PinConfig.SOLENOID_DWELL_MS}")

        if "steps_per_label" in payload:
            PinConfig.DISP_STEPS_PER_LABEL = int(payload["steps_per_label"])
            changed.append(f"steps_per_label={PinConfig.DISP_STEPS_PER_LABEL}")

        if changed:
            log.info("Config updated via HMI: %s", ", ".join(changed))
            self.publish_alert("config", f"Updated: {', '.join(changed)}")

    # ── Status Publisher ──────────────────────────────────────────────────

    def _publish_loop(self):
        interval = 1.0 / PUBLISH_HZ
        while self._running:
            self._publish_status()
            time.sleep(interval)

    def _publish_status(self):
        try:
            d  = self._labeller.dispenser
            e  = self._labeller.encoder
            st = self._labeller.state

            payload = {
                "ts"            : time.strftime("%Y-%m-%dT%H:%M:%S"),
                "state"         : st.name,                    # IDLE/RUNNING/FAULT
                "belt_speed"    : round(e.velocity_mm_s, 1),  # mm/s
                "position_mm"   : round(e.position_mm,   1),
                "encoder_count" : e.raw_count,
                "label_count"   : d.label_count,
                "fault_count"   : d.fault_count,
                "inhibited"     : d.is_inhibited,
                "estop"         : self._labeller.gpio.estop_active,
                "product_sensor": self._labeller.gpio.product_present,
                "label_gap"     : self._labeller.gpio.label_gap_present,
                # Config snapshot so HMI can display current settings
                "config": {
                    "label_offset_mm"  : _cfg("ConveyorConfig", "LABEL_OFFSET_MM"),
                    "solenoid_dwell_ms": _cfg("PinConfig",       "SOLENOID_DWELL_MS"),
                    "steps_per_label"  : _cfg("PinConfig",       "DISP_STEPS_PER_LABEL"),
                }
            }
            self._client.publish(
                TOPIC_STATUS,
                json.dumps(payload),
                qos=0, retain=True
            )
        except Exception as e:
            log.error("Status publish error: %s", e)

    def publish_alert(self, level: str, message: str):
        """Publish a one-time alert to Android (fault, warning, info)."""
        payload = {
            "ts"      : time.strftime("%Y-%m-%dT%H:%M:%S"),
            "level"   : level,   # "fault" | "warning" | "info" | "system" | "config"
            "message" : message,
        }
        try:
            self._client.publish(TOPIC_ALERT, json.dumps(payload), qos=1)
        except Exception:
            pass


def _cfg(cls_name: str, attr: str):
    """Helper: safely read a config attribute."""
    import config as cfg_module
    cls = getattr(cfg_module, cls_name, None)
    return getattr(cls, attr, None) if cls else None
