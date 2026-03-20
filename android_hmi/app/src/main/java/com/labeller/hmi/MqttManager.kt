package com.labeller.hmi

import android.content.Context
import android.util.Log
import org.eclipse.paho.android.service.MqttAndroidClient
import org.eclipse.paho.client.mqttv3.*
import org.json.JSONObject

object MqttTopics {
    const val STATUS  = "labeller/status"
    const val ALERT   = "labeller/alert"
    const val COMMAND = "labeller/command"
}

data class LabellerStatus(
    val state         : String  = "UNKNOWN",
    val beltSpeed     : Float   = 0f,      // mm/s
    val positionMm    : Float   = 0f,
    val encoderCount  : Long    = 0L,
    val labelCount    : Int     = 0,
    val faultCount    : Int     = 0,
    val inhibited     : Boolean = false,
    val estop         : Boolean = false,
    val productSensor : Boolean = false,
    val timestamp     : String  = "",
    // Config
    val labelOffsetMm   : Float = 0f,
    val solenoidDwellMs : Int   = 0,
    val stepsPerLabel   : Int   = 0
)

class MqttManager(
    private val context: Context,
    private val brokerIp: String,
    private val port: Int = 1883,
    private val onStatus : (LabellerStatus) -> Unit,
    private val onAlert  : (level: String, message: String) -> Unit,
    private val onConnectionChanged: (connected: Boolean) -> Unit
) {
    private val tag    = "MqttManager"
    private val uri    = "tcp://$brokerIp:$port"
    private val id     = "android_hmi_${System.currentTimeMillis()}"
    private lateinit var client: MqttAndroidClient

    // ── Connect ────────────────────────────────────────────────────────

    fun connect() {
        client = MqttAndroidClient(context, uri, id)
        client.setCallback(object : MqttCallback {
            override fun connectionLost(cause: Throwable?) {
                Log.w(tag, "Connection lost: ${cause?.message}")
                onConnectionChanged(false)
            }
            override fun messageArrived(topic: String, msg: MqttMessage) {
                handleMessage(topic, msg.toString())
            }
            override fun deliveryComplete(token: IMqttDeliveryToken?) {}
        })

        val options = MqttConnectOptions().apply {
            isCleanSession    = true
            isAutomaticReconnect = true
            connectionTimeout = 10
            keepAliveInterval = 30
        }

        client.connect(options, null, object : IMqttActionListener {
            override fun onSuccess(token: IMqttToken?) {
                Log.i(tag, "Connected to $uri")
                onConnectionChanged(true)
                subscribe()
            }
            override fun onFailure(token: IMqttToken?, ex: Throwable?) {
                Log.e(tag, "Connect failed: ${ex?.message}")
                onConnectionChanged(false)
            }
        })
    }

    // ── Subscribe ──────────────────────────────────────────────────────

    private fun subscribe() {
        val topics = arrayOf(MqttTopics.STATUS, MqttTopics.ALERT)
        val qos    = intArrayOf(0, 1)
        client.subscribe(topics, qos, null, object : IMqttActionListener {
            override fun onSuccess(token: IMqttToken?) {
                Log.i(tag, "Subscribed to ${topics.joinToString()}")
            }
            override fun onFailure(token: IMqttToken?, ex: Throwable?) {
                Log.e(tag, "Subscribe failed: ${ex?.message}")
            }
        })
    }

    // ── Message Parsing ────────────────────────────────────────────────

    private fun handleMessage(topic: String, payload: String) {
        try {
            val json = JSONObject(payload)
            when (topic) {
                MqttTopics.STATUS -> {
                    val cfg = json.optJSONObject("config")
                    onStatus(LabellerStatus(
                        state         = json.optString("state", "UNKNOWN"),
                        beltSpeed     = json.optDouble("belt_speed", 0.0).toFloat(),
                        positionMm    = json.optDouble("position_mm", 0.0).toFloat(),
                        encoderCount  = json.optLong("encoder_count", 0L),
                        labelCount    = json.optInt("label_count", 0),
                        faultCount    = json.optInt("fault_count", 0),
                        inhibited     = json.optBoolean("inhibited", false),
                        estop         = json.optBoolean("estop", false),
                        productSensor = json.optBoolean("product_sensor", false),
                        timestamp     = json.optString("ts", ""),
                        labelOffsetMm   = cfg?.optDouble("label_offset_mm",   80.0)?.toFloat() ?: 80f,
                        solenoidDwellMs = cfg?.optInt("solenoid_dwell_ms",     80)  ?: 80,
                        stepsPerLabel   = cfg?.optInt("steps_per_label",      200)  ?: 200
                    ))
                }
                MqttTopics.ALERT -> {
                    onAlert(
                        json.optString("level",   "info"),
                        json.optString("message", "")
                    )
                }
            }
        } catch (e: Exception) {
            Log.e(tag, "Parse error on $topic: ${e.message}")
        }
    }

    // ── Publish Commands ───────────────────────────────────────────────

    fun sendCommand(command: String, extras: Map<String, Any> = emptyMap()) {
        val json = JSONObject().apply {
            put("command", command)
            extras.forEach { (k, v) -> put(k, v) }
        }
        publish(MqttTopics.COMMAND, json.toString(), qos = 1)
        Log.i(tag, "Command sent: $command")
    }

    fun sendConfig(labelOffsetMm: Float? = null,
                   solenoidDwellMs: Int? = null,
                   stepsPerLabel: Int?   = null) {
        val json = JSONObject().apply {
            put("command", "set_config")
            labelOffsetMm?.let   { put("label_offset_mm",   it) }
            solenoidDwellMs?.let { put("solenoid_dwell_ms", it) }
            stepsPerLabel?.let   { put("steps_per_label",   it) }
        }
        publish(MqttTopics.COMMAND, json.toString(), qos = 1)
    }

    private fun publish(topic: String, payload: String, qos: Int = 0) {
        if (!::client.isInitialized || !client.isConnected) {
            Log.w(tag, "Not connected — cannot publish")
            return
        }
        client.publish(topic, payload.toByteArray(), qos, false)
    }

    // ── Disconnect ─────────────────────────────────────────────────────

    fun disconnect() {
        if (::client.isInitialized && client.isConnected) {
            client.disconnect()
        }
    }

    val isConnected: Boolean
        get() = ::client.isInitialized && client.isConnected
}
