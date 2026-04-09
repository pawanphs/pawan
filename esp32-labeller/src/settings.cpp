#include "settings.h"
#include "config.h"
#include <Preferences.h>

static Preferences prefs;

void settings_reset(Settings &s) {
    s.mode             = Mode::FIXED;
    s.fixedDelayMs     = DEF_FIXED_DELAY_MS;
    s.labelSteps       = DEF_LABEL_STEPS;
    s.motorFreqHz      = DEF_MOTOR_FREQ_HZ;
    s.encTriggerCounts = DEF_ENC_TRIGGER_COUNTS;
    s.speedRatio       = DEF_SPEED_RATIO;
    s.motorDir         = true;
    s.labelCount       = 0;
}

void settings_load(Settings &s) {
    settings_reset(s);   // start with defaults, overwrite with stored values
    prefs.begin(NVS_NAMESPACE, true);   // read-only
    s.mode             = (Mode)prefs.getUChar("mode",       (uint8_t)s.mode);
    s.fixedDelayMs     = prefs.getUInt ("fixedDelay",       s.fixedDelayMs);
    s.labelSteps       = prefs.getUInt ("labelSteps",       s.labelSteps);
    s.motorFreqHz      = prefs.getUInt ("motorFreq",        s.motorFreqHz);
    s.encTriggerCounts = prefs.getInt  ("encTrigger",       s.encTriggerCounts);
    s.speedRatio       = prefs.getUInt ("speedRatio",       s.speedRatio);
    s.motorDir         = prefs.getBool ("motorDir",         s.motorDir);
    s.labelCount       = prefs.getUInt ("labelCount",       s.labelCount);
    prefs.end();
}

void settings_save(const Settings &s) {
    prefs.begin(NVS_NAMESPACE, false);  // read-write
    prefs.putUChar("mode",       (uint8_t)s.mode);
    prefs.putUInt ("fixedDelay", s.fixedDelayMs);
    prefs.putUInt ("labelSteps", s.labelSteps);
    prefs.putUInt ("motorFreq",  s.motorFreqHz);
    prefs.putInt  ("encTrigger", s.encTriggerCounts);
    prefs.putUInt ("speedRatio", s.speedRatio);
    prefs.putBool ("motorDir",   s.motorDir);
    prefs.putUInt ("labelCount", s.labelCount);
    prefs.end();
}

const char *mode_name(Mode m) {
    return (m == Mode::ENCODER) ? "ENCODER" : "FIXED  ";
}
