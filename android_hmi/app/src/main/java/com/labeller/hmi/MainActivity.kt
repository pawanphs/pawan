package com.labeller.hmi

import android.content.SharedPreferences
import android.graphics.Color
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.widget.*
import androidx.appcompat.app.AlertDialog
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat

class MainActivity : AppCompatActivity() {

    // ── Views ──────────────────────────────────────────────────────────
    private lateinit var tvState         : TextView
    private lateinit var tvBeltSpeed     : TextView
    private lateinit var tvPosition      : TextView
    private lateinit var tvEncoderCount  : TextView
    private lateinit var tvLabelCount    : TextView
    private lateinit var tvFaultCount    : TextView
    private lateinit var tvTimestamp     : TextView
    private lateinit var ivSensor        : ImageView
    private lateinit var ivEstop         : ImageView
    private lateinit var btnStart        : Button
    private lateinit var btnStop         : Button
    private lateinit var btnReset        : Button
    private lateinit var btnResetEncoder : Button
    private lateinit var tvConnection    : TextView
    private lateinit var tvAlertLog      : TextView
    private lateinit var scrollAlerts    : ScrollView

    // ── MQTT ───────────────────────────────────────────────────────────
    private lateinit var mqtt : MqttManager
    private lateinit var prefs: SharedPreferences
    private val mainHandler   = Handler(Looper.getMainLooper())
    private val alertLog      = StringBuilder()
    private var lastStatus    = LabellerStatus()

    // ── Lifecycle ──────────────────────────────────────────────────────

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        supportActionBar?.title = "Labeller HMI"

        prefs = getSharedPreferences("labeller_hmi", MODE_PRIVATE)
        bindViews()
        setupButtons()

        val ip = prefs.getString("broker_ip", "192.168.1.100") ?: "192.168.1.100"
        connectMqtt(ip)
    }

    override fun onDestroy() {
        super.onDestroy()
        mqtt.disconnect()
    }

    // ── Menu ───────────────────────────────────────────────────────────

    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menuInflater.inflate(R.menu.main_menu, menu)
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        return when (item.itemId) {
            R.id.menu_settings   -> { showSettingsDialog(); true }
            R.id.menu_config_plc -> { showPlcConfigDialog(); true }
            else -> super.onOptionsItemSelected(item)
        }
    }

    // ── View Binding ───────────────────────────────────────────────────

    private fun bindViews() {
        tvState         = findViewById(R.id.tv_state)
        tvBeltSpeed     = findViewById(R.id.tv_belt_speed)
        tvPosition      = findViewById(R.id.tv_position)
        tvEncoderCount  = findViewById(R.id.tv_encoder_count)
        tvLabelCount    = findViewById(R.id.tv_label_count)
        tvFaultCount    = findViewById(R.id.tv_fault_count)
        tvTimestamp     = findViewById(R.id.tv_timestamp)
        ivSensor        = findViewById(R.id.iv_sensor)
        ivEstop         = findViewById(R.id.iv_estop)
        btnStart        = findViewById(R.id.btn_start)
        btnStop         = findViewById(R.id.btn_stop)
        btnReset        = findViewById(R.id.btn_reset)
        btnResetEncoder = findViewById(R.id.btn_reset_encoder)
        tvConnection    = findViewById(R.id.tv_connection)
        tvAlertLog      = findViewById(R.id.tv_alert_log)
        scrollAlerts    = findViewById(R.id.scroll_alerts)
    }

    private fun setupButtons() {
        btnStart.setOnClickListener {
            mqtt.sendCommand("start")
            addAlert("info", "▶ Start command sent")
        }
        btnStop.setOnClickListener {
            mqtt.sendCommand("stop")
            addAlert("info", "⏹ Stop command sent")
        }
        btnReset.setOnClickListener {
            mqtt.sendCommand("reset")
            addAlert("info", "↺ Reset fault command sent")
        }
        btnResetEncoder.setOnClickListener {
            mqtt.sendCommand("reset_encoder")
            addAlert("info", "↺ Encoder reset command sent")
        }
    }

    // ── MQTT Connection ────────────────────────────────────────────────

    private fun connectMqtt(brokerIp: String) {
        mqtt = MqttManager(
            context              = this,
            brokerIp             = brokerIp,
            onStatus             = ::onStatus,
            onAlert              = ::onAlert,
            onConnectionChanged  = ::onConnectionChanged
        )
        mqtt.connect()
        addAlert("system", "Connecting to $brokerIp…")
    }

    // ── MQTT Callbacks (update UI on main thread) ──────────────────────

    private fun onConnectionChanged(connected: Boolean) {
        mainHandler.post {
            tvConnection.text = if (connected) "● Connected" else "● Disconnected"
            tvConnection.setTextColor(
                if (connected) Color.parseColor("#4CAF50") else Color.parseColor("#F44336")
            )
            btnStart.isEnabled  = connected
            btnStop.isEnabled   = connected
            btnReset.isEnabled  = connected
        }
    }

    private fun onStatus(status: LabellerStatus) {
        lastStatus = status
        mainHandler.post { updateDashboard(status) }
    }

    private fun onAlert(level: String, message: String) {
        mainHandler.post { addAlert(level, message) }
    }

    // ── Dashboard Update ───────────────────────────────────────────────

    private fun updateDashboard(s: LabellerStatus) {
        // Machine state chip
        tvState.text = s.state
        tvState.setBackgroundColor(stateColor(s.state))

        tvBeltSpeed.text    = "%.1f mm/s".format(s.beltSpeed)
        tvPosition.text     = "%.1f mm".format(s.positionMm)
        tvEncoderCount.text = s.encoderCount.toString()
        tvLabelCount.text   = s.labelCount.toString()
        tvFaultCount.text   = s.faultCount.toString()
        tvTimestamp.text    = s.timestamp

        // Sensor indicators
        ivSensor.setColorFilter(
            if (s.productSensor) Color.parseColor("#4CAF50") else Color.parseColor("#9E9E9E")
        )
        ivEstop.setColorFilter(
            if (s.estop) Color.parseColor("#F44336") else Color.parseColor("#9E9E9E")
        )

        // Inhibit warning
        if (s.inhibited) addAlert("fault", "Dispenser inhibited — too many faults!")

        // Auto-show fault count in red
        tvFaultCount.setTextColor(
            if (s.faultCount > 0) Color.parseColor("#F44336") else Color.BLACK
        )
    }

    private fun stateColor(state: String): Int = when (state) {
        "RUNNING"  -> Color.parseColor("#4CAF50")
        "FAULT"    -> Color.parseColor("#F44336")
        "IDLE"     -> Color.parseColor("#FF9800")
        "SHUTDOWN" -> Color.DKGRAY
        else       -> Color.LTGRAY
    }

    // ── Alert Log ──────────────────────────────────────────────────────

    private fun addAlert(level: String, message: String) {
        val prefix = when (level) {
            "fault"   -> "❌ FAULT"
            "warning" -> "⚠ WARN"
            "config"  -> "⚙ CFG"
            "system"  -> "ℹ SYS"
            else      -> "• INFO"
        }
        val ts   = java.text.SimpleDateFormat("HH:mm:ss",
                       java.util.Locale.getDefault()).format(java.util.Date())
        val line = "[$ts] $prefix: $message\n"
        alertLog.insert(0, line)          // newest on top
        if (alertLog.length > 4000) alertLog.delete(4000, alertLog.length)
        tvAlertLog.text = alertLog
    }

    // ── Settings Dialog (Broker IP) ─────────────────────────────────────

    private fun showSettingsDialog() {
        val input = EditText(this).apply {
            setText(prefs.getString("broker_ip", "192.168.1.100"))
            hint = "e.g. 192.168.1.100"
        }
        AlertDialog.Builder(this)
            .setTitle("MQTT Broker IP (Jetson Nano)")
            .setView(input)
            .setPositiveButton("Connect") { _, _ ->
                val ip = input.text.toString().trim()
                if (ip.isNotEmpty()) {
                    prefs.edit().putString("broker_ip", ip).apply()
                    mqtt.disconnect()
                    connectMqtt(ip)
                }
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    // ── PLC Config Dialog ───────────────────────────────────────────────

    private fun showPlcConfigDialog() {
        val view = layoutInflater.inflate(R.layout.dialog_config, null)
        val etOffset   = view.findViewById<EditText>(R.id.et_label_offset)
        val etDwell    = view.findViewById<EditText>(R.id.et_solenoid_dwell)
        val etSteps    = view.findViewById<EditText>(R.id.et_steps_per_label)

        // Pre-fill with last received config
        etOffset.setText(lastStatus.labelOffsetMm.toString())
        etDwell.setText(lastStatus.solenoidDwellMs.toString())
        etSteps.setText(lastStatus.stepsPerLabel.toString())

        AlertDialog.Builder(this)
            .setTitle("Labeller Configuration")
            .setView(view)
            .setPositiveButton("Apply") { _, _ ->
                mqtt.sendConfig(
                    labelOffsetMm   = etOffset.text.toString().toFloatOrNull(),
                    solenoidDwellMs = etDwell.text.toString().toIntOrNull(),
                    stepsPerLabel   = etSteps.text.toString().toIntOrNull()
                )
                addAlert("config", "Config applied via HMI")
            }
            .setNegativeButton("Cancel", null)
            .show()
    }
}
