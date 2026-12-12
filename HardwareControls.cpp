#include "HardwareControls.h"
#include "Config.h"
#include <Arduino.h>
#include "driver/adc.h"
#include "esp_adc_cal.h"

// Index: (lastState << 2) | state with state = (CLK << 1) | DT
static const int8_t ENCODER_LOOKUP[] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

namespace {
constexpr unsigned long WEB_LED_STEP_MS = 200;
constexpr uint8_t WEB_LED_ON[] = {1, 3, 7, 0, 7, 0, 7, 0, 7, 0};
constexpr uint8_t WEB_LED_OFF[] = {7, 0, 7, 0, 7, 0, 7, 3, 1, 0};
static_assert(sizeof(WEB_LED_ON) == sizeof(WEB_LED_OFF), "Web LED sequences must have the same length");
}

static_assert(PIN_BATTERY_ADC == 39, "ADC1_CHANNEL_3 maps to GPIO39");
static_assert(MIN_VOLUME >= 0 && MAX_VOLUME <= 255, "Volume settings must fit in one byte");

void HardwareControls::init() {
    loadVolumes();
    pinMode(PIN_LED_1, OUTPUT);
    pinMode(PIN_LED_2, OUTPUT);
    pinMode(PIN_LED_3, OUTPUT);
    setLeds(0, 0, 0);

    // The encoder module has its own pull-ups. GPIO34/35 are input only.
    pinMode(PIN_ENCODER_CLK, INPUT);
    pinMode(PIN_ENCODER_DT, INPUT);
    pinMode(PIN_ENCODER_SW, INPUT_PULLUP);
    lastEncoderState = (digitalRead(PIN_ENCODER_CLK) << 1) | digitalRead(PIN_ENCODER_DT);
    lastEncoderButton = digitalRead(PIN_ENCODER_SW);

    // The muted switch position reads HIGH.
    pinMode(PIN_MUTE_BUTTON, INPUT_PULLUP);
    lastMuteButton = digitalRead(PIN_MUTE_BUTTON);
    micMuted = (lastMuteButton == HIGH);

    pinMode(PIN_BATTERY_ADC, INPUT);
    updateBatteryReading();
    enterMode(DisplayMode::Battery);
}

void HardwareControls::showBattery() {
    enterMode(DisplayMode::Battery);
}

void HardwareControls::updateBatteryReading() {
    batterySampleTime = millis();
    const int percentage = getBatteryPercentage();
    if (percentage < 0) {
        return;
    }

    batteryReadingTime = batterySampleTime;
    batterySamples[batterySampleIndex] = percentage;
    batterySampleIndex = (batterySampleIndex + 1) % BATTERY_SAMPLE_COUNT;
    if (batterySampleIndex == 0) batteryBufferFull = true;

    if (cachedBatteryPercentage < 0 || !batteryBufferFull) {
        cachedBatteryPercentage = percentage;
    } else {
        bool allLower = true;
        for (int i = 0; i < BATTERY_SAMPLE_COUNT; ++i) {
            if (batterySamples[i] >= cachedBatteryPercentage) {
                allLower = false;
                break;
            }
        }
        if (allLower) --cachedBatteryPercentage;
        if (percentage > cachedBatteryPercentage + 3) {
            cachedBatteryPercentage = percentage;
        }
    }
    if (displayMode == DisplayMode::Battery) showBatteryOnLeds();
}

void HardwareControls::showBatteryOnLeds() {
    // LED3 lights from 25%, LED2 from 50%, LED1 from 75%.
    const int percentage = cachedBatteryPercentage;
    setLeds(percentage >= 75 ? MAX_LED_BRIGHTNESS : 0,
            percentage >= 50 ? MAX_LED_BRIGHTNESS : 0,
            percentage >= 25 ? MAX_LED_BRIGHTNESS : 0);
}

void HardwareControls::enterMode(DisplayMode mode) {
    if (displayMode == DisplayMode::TalkGroup && mode != DisplayMode::TalkGroup) {
        setTalkGroup(previewGroup);
    }
    displayMode = mode;
    accumulator = 0;

    switch (mode) {
        case DisplayMode::OutputVolume:
            showVolumeOnLeds(outVolume, false);
            displayDeadline = millis() + VOLUME_VIEW_MS;
            Serial.println("Output Volume mode");
            break;
        case DisplayMode::MicVolume:
            showVolumeOnLeds(micVolume, true);
            displayDeadline = millis() + VOLUME_VIEW_MS;
            Serial.println("Mic Volume mode");
            break;
        case DisplayMode::Battery: {
            const int percentage = cachedBatteryPercentage;
            if (percentage < 0) {
                setLeds(0, 0, 0);
                displayDeadline = millis() + BATTERY_SHOW_MS;
                Serial.println("Battery reading unavailable");
                break;
            }
            showBatteryOnLeds();
            displayDeadline = millis() + BATTERY_SHOW_MS;
            Serial.printf("Battery: %d%%\n", percentage);
            break;
        }
        case DisplayMode::TalkGroup:
            previewGroup = getTalkGroup();
            groupBlinkOn = true;
            groupBlinkTime = millis();
            showTalkGroupOnLeds();
            displayDeadline = millis() + VOLUME_VIEW_MS;
            break;
        case DisplayMode::Idle:
            setLeds(0, 0, 0);
            break;
    }
}

void HardwareControls::update() {
    if (resetFeedbackActive) {
        const unsigned long elapsed = millis() - resetFeedbackStart;
        const int brightness = elapsed < RESET_LED_DURATION_MS &&
            (elapsed / RESET_LED_HALF_PERIOD_MS) % 2 == 0 ? MAX_LED_BRIGHTNESS : 0;
        writeLeds(brightness, brightness, brightness);
        return;
    }
    if (millis() - batterySampleTime >= BATTERY_SAMPLE_INTERVAL_MS) {
        updateBatteryReading();
    }
    applyPendingWebVolumeChanges();
    updateEncoder();
    updateEncoderButton();
    if (resetFeedbackActive) return;
    updateMuteButton();
    updateLeds();
}

bool HardwareControls::requestOutputVolumeFromWeb(int volume) {
    if (volume < MIN_VOLUME || volume > MAX_VOLUME) {
        return false;
    }

    portENTER_CRITICAL(&webVolumeMux);
    if (resetFeedbackActive) {
        portEXIT_CRITICAL(&webVolumeMux);
        return false;
    }
    webOutputVolume = volume;
    webOutputVolumePending = true;
    portEXIT_CRITICAL(&webVolumeMux);
    return true;
}

bool HardwareControls::requestMicVolumeFromWeb(int volume) {
    if (volume < MIN_VOLUME || volume > MAX_VOLUME) {
        return false;
    }

    portENTER_CRITICAL(&webVolumeMux);
    if (resetFeedbackActive) {
        portEXIT_CRITICAL(&webVolumeMux);
        return false;
    }
    webMicVolume = volume;
    webMicVolumePending = true;
    portEXIT_CRITICAL(&webVolumeMux);
    return true;
}

bool HardwareControls::requestTalkGroupFromWeb(int group) {
    if (group < MIN_TALK_GROUP || group > MAX_TALK_GROUP) return false;
    portENTER_CRITICAL(&webVolumeMux);
    if (resetFeedbackActive) {
        portEXIT_CRITICAL(&webVolumeMux);
        return false;
    }
    webTalkGroup = static_cast<uint8_t>(group);
    webTalkGroupPending = true;
    portEXIT_CRITICAL(&webVolumeMux);
    return true;
}

void HardwareControls::applyPendingWebVolumeChanges() {
    bool outputPending;
    bool micPending;
    int outputVolume;
    int newMicVolume;
    bool groupPending;
    uint8_t newGroup;

    portENTER_CRITICAL(&webVolumeMux);
    outputPending = webOutputVolumePending;
    micPending = webMicVolumePending;
    outputVolume = webOutputVolume;
    newMicVolume = webMicVolume;
    groupPending = webTalkGroupPending;
    newGroup = webTalkGroup;
    webOutputVolumePending = false;
    webMicVolumePending = false;
    webTalkGroupPending = false;
    portEXIT_CRITICAL(&webVolumeMux);

    bool changed = false;
    if (outputPending && outVolume != outputVolume) {
        outVolume = outputVolume;
        if (displayMode == DisplayMode::OutputVolume) {
            showVolumeOnLeds(outVolume, false);
        }
        changed = true;
    }
    if (micPending && micVolume != newMicVolume) {
        micVolume = newMicVolume;
        if (displayMode == DisplayMode::MicVolume) {
            showVolumeOnLeds(micVolume, true);
        }
        changed = true;
    }
    if (changed) {
        saveVolumes();
    }
    if (groupPending) {
        if (displayMode == DisplayMode::TalkGroup) {
            previewGroup = newGroup;
            enterMode(DisplayMode::Idle);
        } else {
            setTalkGroup(newGroup);
        }
    }
}

void HardwareControls::updateEncoder() {
    int state = (digitalRead(PIN_ENCODER_CLK) << 1) | digitalRead(PIN_ENCODER_DT);
    if (state == lastEncoderState) {
        return;
    }

    accumulator += ENCODER_LOOKUP[(lastEncoderState << 2) | state];
    lastEncoderState = state;

    // Turning only changes a volume while its mode is active.
    if (displayMode != DisplayMode::OutputVolume && displayMode != DisplayMode::MicVolume &&
        displayMode != DisplayMode::TalkGroup) {
        accumulator = 0;
        return;
    }

    if (accumulator < 4 && accumulator > -4) {
        return;
    }

    if (displayMode == DisplayMode::TalkGroup) {
        if (accumulator >= 4) {
            previewGroup = previewGroup == MAX_TALK_GROUP ? MIN_TALK_GROUP : previewGroup + 1;
        } else {
            previewGroup = previewGroup == MIN_TALK_GROUP ? MAX_TALK_GROUP : previewGroup - 1;
        }
        accumulator = 0;
        groupBlinkOn = true;
        groupBlinkTime = millis();
        showTalkGroupOnLeds();
        displayDeadline = millis() + VOLUME_ACTIVE_MS;
        return;
    }

    const bool isOutput = displayMode == DisplayMode::OutputVolume;
    int volume = isOutput ? outVolume : micVolume;
    volume += (accumulator >= 4) ? 1 : -1;
    accumulator = 0;

    if (volume > MAX_VOLUME) {
        volume = MAX_VOLUME;
    } else if (volume < MIN_VOLUME) {
        volume = MIN_VOLUME;
    }

    const int previousVolume = isOutput ? outVolume : micVolume;
    if (isOutput) {
        outVolume = volume;
        Serial.printf("Out Volume: %d\n", volume);
    } else {
        micVolume = volume;
        Serial.printf("Mic Volume: %d\n", volume);
    }
    if (volume != previousVolume) {
        saveVolumes();
    }
    showVolumeOnLeds(volume, !isOutput);
    displayDeadline = millis() + VOLUME_ACTIVE_MS;
}

void HardwareControls::updateEncoderButton() {
    const bool button = digitalRead(PIN_ENCODER_SW);

    if (button == lastEncoderButton) {
        encoderButtonChanging = false;
        if (button == LOW && encoderHoldArmed) updateEncoderHold(millis() - encoderHoldStart);
        return;
    }

    // The new level has to be stable for the debounce time.
    if (!encoderButtonChanging) {
        encoderButtonChanging = true;
        encoderButtonChangeTime = millis();
        return;
    }
    if (millis() - encoderButtonChangeTime < BUTTON_DEBOUNCE_MS) {
        return;
    }

    encoderButtonChanging = false;
    lastEncoderButton = button;

    if (button == LOW) {
        const unsigned long now = millis();
        encoderHoldStart = now;
        encoderHoldArmed = true;
        encoderWebTriggered = false;
        if (now - lastPressTime > MULTI_PRESS_WINDOW_MS) {
            pressCount = 0;
        }
        lastPressTime = now;
        if (pressCount < 5) {
            pressCount++;
        }

        // Each press acts immediately; presses beyond 4 are ignored.
        if (pressCount == 1) {
            enterMode(DisplayMode::OutputVolume);
        } else if (pressCount == 2) {
            enterMode(DisplayMode::MicVolume);
        } else if (pressCount == 3) {
            showBattery();
        } else if (pressCount == 4) {
            enterMode(DisplayMode::TalkGroup);
        }
    } else {
        if (encoderHoldArmed) updateEncoderHold(encoderButtonChangeTime - encoderHoldStart);
        encoderHoldArmed = false;
    }
}

void HardwareControls::updateEncoderHold(unsigned long heldMs) {
    if (!encoderWebTriggered && heldMs >= WEB_TOGGLE_HOLD_MS) {
        encoderWebTriggered = true;
        pressCount = 0;
        webToggleRequested = true;
    }
    if (heldMs >= SETTINGS_RESET_HOLD_MS) {
        encoderHoldArmed = false;
        pressCount = 0;
        resetSettings();
    }
}

void HardwareControls::loadVolumes() {
    preferencesOpen = preferences.begin("intercom", false);
    if (!preferencesOpen) {
        Serial.println("Volume storage initialization failed; using defaults");
        return;
    }
    if (preferences.isKey("volumes")) {
        const uint32_t stored = preferences.getUInt("volumes", UINT32_MAX);
        const int output = stored & 0xff;
        const int mic = (stored >> 8) & 0xff;
        if ((stored >> 16) != 0 || output < MIN_VOLUME || output > MAX_VOLUME ||
            mic < MIN_VOLUME || mic > MAX_VOLUME) {
            Serial.println("Invalid saved volume settings; using defaults");
        } else {
            outVolume = output;
            micVolume = mic;
            Serial.printf("Restored volumes: output %d, mic %d\n", output, mic);
        }
    }
    if (preferences.isKey("talk-group")) {
        const uint32_t group = preferences.getUInt("talk-group", UINT32_MAX);
        if (group >= MIN_TALK_GROUP && group <= MAX_TALK_GROUP) {
            talkGroupState.store(group);
        } else {
            Serial.println("Invalid saved talk group; using default");
        }
    }
}

void HardwareControls::saveVolumes() {
    if (!preferencesOpen) {
        preferencesOpen = preferences.begin("intercom", false);
        if (!preferencesOpen) {
            Serial.println("Volume storage initialization failed; settings not saved");
            return;
        }
    }
    const uint32_t stored = static_cast<uint32_t>(outVolume) |
                            (static_cast<uint32_t>(micVolume) << 8);
    if (preferences.putUInt("volumes", stored) != sizeof(stored)) {
        Serial.println("Failed to save volume settings");
    }
}

void HardwareControls::saveTalkGroup() {
    if (!preferencesOpen) preferencesOpen = preferences.begin("intercom", false);
    if (!preferencesOpen) {
        Serial.println("Talk group storage initialization failed; setting not saved");
        return;
    }
    if (preferences.putUInt("talk-group", getTalkGroup()) != sizeof(uint32_t)) {
        Serial.println("Failed to save talk group");
    }
}

void HardwareControls::setTalkGroup(uint8_t group) {
    if (getTalkGroup() == group) return;
    const uint32_t oldState = talkGroupState.load();
    talkGroupState.store(((oldState & ~0xffu) + 0x100u) | group);
    saveTalkGroup();
    Serial.printf("Talk group: %u\n", static_cast<unsigned>(group));
}

void HardwareControls::showTalkGroupOnLeds() {
    setLeds(groupBlinkOn && previewGroup == 1 ? MAX_LED_BRIGHTNESS : 0,
            groupBlinkOn && previewGroup == 2 ? MAX_LED_BRIGHTNESS : 0,
            groupBlinkOn && previewGroup == 3 ? MAX_LED_BRIGHTNESS : 0);
}

void HardwareControls::resetSettings() {
    portENTER_CRITICAL(&webVolumeMux);
    resetFeedbackActive = true;
    webOutputVolumePending = false;
    webMicVolumePending = false;
    webTalkGroupPending = false;
    portEXIT_CRITICAL(&webVolumeMux);
    if (displayMode == DisplayMode::TalkGroup) previewGroup = DEFAULT_TALK_GROUP;
    enterMode(DisplayMode::Idle);
    outVolume = DEFAULT_VOLUME;
    micVolume = DEFAULT_VOLUME;
    setTalkGroup(DEFAULT_TALK_GROUP);
    saveVolumes();
    saveTalkGroup();
    webLedAnimating = false;
    resetFeedbackStart = millis();
    writeLeds(MAX_LED_BRIGHTNESS, MAX_LED_BRIGHTNESS, MAX_LED_BRIGHTNESS);
    Serial.println("Volumes and talk group reset");
}

void HardwareControls::updateMuteButton() {
    const bool button = digitalRead(PIN_MUTE_BUTTON);

    if (button == lastMuteButton) {
        muteButtonChanging = false;
        return;
    }

    if (!muteButtonChanging) {
        muteButtonChanging = true;
        muteButtonChangeTime = millis();
        return;
    }
    if (millis() - muteButtonChangeTime < BUTTON_DEBOUNCE_MS) {
        return;
    }

    muteButtonChanging = false;
    lastMuteButton = button;

    micMuted = (button == HIGH);
    Serial.println(micMuted ? "Mic muted!" : "Mic unmuted!");
}

void HardwareControls::updateLeds() {
    if (displayMode != DisplayMode::Idle && (long)(millis() - displayDeadline) >= 0) {
        enterMode(DisplayMode::Idle);
    }
    if (displayMode == DisplayMode::TalkGroup &&
        millis() - groupBlinkTime >= TALK_GROUP_BLINK_MS) {
        const unsigned long steps = (millis() - groupBlinkTime) / TALK_GROUP_BLINK_MS;
        groupBlinkTime += steps * TALK_GROUP_BLINK_MS;
        if (steps % 2 != 0) {
            groupBlinkOn = !groupBlinkOn;
            showTalkGroupOnLeds();
        }
    }
    if (webLedAnimating && millis() - webLedStepTime >= WEB_LED_STEP_MS) {
        webLedStepTime = millis();
        ++webLedPhase;
        if (webLedPhase >= sizeof(WEB_LED_ON)) {
            webLedAnimating = false;
            writeLeds(ledLevels[0], ledLevels[1], ledLevels[2]);
        } else {
            showWebLedPhase();
        }
    }

    const bool showCriticalBlink = !webLedAnimating && displayMode == DisplayMode::Idle &&
        cachedBatteryPercentage >= 0 && cachedBatteryPercentage < CRITICAL_BATTERY_PERCENT;
    if (!showCriticalBlink) {
        if (criticalBlinkVisible) {
            criticalBlinkVisible = false;
            if (!webLedAnimating) writeLeds(ledLevels[0], ledLevels[1], ledLevels[2]);
        }
        return;
    }

    const unsigned long now = millis();
    if (!criticalBlinkVisible) {
        criticalBlinkVisible = true;
        criticalBlinkOn = true;
        criticalBlinkStepTime = now;
        writeLeds(MAX_LED_BRIGHTNESS, MAX_LED_BRIGHTNESS, MAX_LED_BRIGHTNESS);
    } else {
        const unsigned long steps = (now - criticalBlinkStepTime) / CRITICAL_BATTERY_BLINK_HALF_PERIOD_MS;
        if (steps > 0) {
            criticalBlinkStepTime += steps * CRITICAL_BATTERY_BLINK_HALF_PERIOD_MS;
            if (steps % 2 != 0) {
                criticalBlinkOn = !criticalBlinkOn;
                const int brightness = criticalBlinkOn ? MAX_LED_BRIGHTNESS : 0;
                writeLeds(brightness, brightness, brightness);
            }
        }
    }
}

void HardwareControls::setLeds(int led1, int led2, int led3) {
    ledLevels[0] = led1;
    ledLevels[1] = led2;
    ledLevels[2] = led3;
    if (!webLedAnimating) writeLeds(led1, led2, led3);
}

void HardwareControls::writeLeds(int led1, int led2, int led3) {
    analogWrite(PIN_LED_1, led1);
    analogWrite(PIN_LED_2, led2);
    analogWrite(PIN_LED_3, led3);
}

void HardwareControls::showUpdateLed(uint8_t index) {
    writeLeds(index == 0 ? MAX_LED_BRIGHTNESS : 0,
              index == 1 ? MAX_LED_BRIGHTNESS : 0,
              index == 2 ? MAX_LED_BRIGHTNESS : 0);
}

void HardwareControls::restoreLeds() {
    writeLeds(ledLevels[0], ledLevels[1], ledLevels[2]);
}

bool HardwareControls::takeWebToggleRequest() {
    const bool requested = webToggleRequested;
    webToggleRequested = false;
    return requested;
}

bool HardwareControls::resetRestartDue() const {
    return resetFeedbackActive && millis() - resetFeedbackStart >= RESET_LED_DURATION_MS;
}

bool HardwareControls::takeLowBatteryWarning() {
    if (cachedBatteryPercentage < 0) return false;
    if (!batteryWarningInitialized) {
        batteryWarningInitialized = true;
        batteryWarningArmed = cachedBatteryPercentage > LOW_BATTERY_SOUND_PERCENT;
        return false;
    }
    if (cachedBatteryPercentage > LOW_BATTERY_SOUND_PERCENT) {
        batteryWarningArmed = true;
        return false;
    }
    if (!batteryWarningArmed) return false;
    batteryWarningArmed = false;
    return true;
}

void HardwareControls::showWebLedPhase() {
    const uint8_t mask = webLedEnabled ? WEB_LED_ON[webLedPhase] : WEB_LED_OFF[webLedPhase];
    writeLeds(mask & 1 ? MAX_LED_BRIGHTNESS : 0,
              mask & 2 ? MAX_LED_BRIGHTNESS : 0,
              mask & 4 ? MAX_LED_BRIGHTNESS : 0);
}

void HardwareControls::showWebStatus(bool enabled) {
    if (resetFeedbackActive) return;
    webLedAnimating = true;
    webLedEnabled = enabled;
    webLedStepTime = millis();
    webLedPhase = 0;
    showWebLedPhase();
}

// The mic bar is mirrored (fills from LED3 towards LED1) to tell it apart from the output bar.
void HardwareControls::showVolumeOnLeds(int volume, bool mirrored) {
    const int maxLedValue = MAX_LED_BRIGHTNESS * 3;
    int ledValue = maxLedValue * ((volume / (MAX_VOLUME - (float)MIN_VOLUME)) - 0.02f);
    if (ledValue < 0) {
        ledValue = 0;
    }

    int led1, led2, led3;
    const int top = ledValue - MAX_LED_BRIGHTNESS * 2;
    const int middle = ledValue - MAX_LED_BRIGHTNESS;
    if (top >= 0) {
        led1 = MAX_LED_BRIGHTNESS; led2 = MAX_LED_BRIGHTNESS; led3 = top;
    } else if (middle >= 0) {
        led1 = MAX_LED_BRIGHTNESS; led2 = middle; led3 = 0;
    } else {
        led1 = ledValue; led2 = 0; led3 = 0;
    }

    if (mirrored) {
        setLeds(led3, led2, led1);
    } else {
        setLeds(led1, led2, led3);
    }
}

int HardwareControls::getBatteryPercentage() {
    static bool initialized = false;
    static esp_adc_cal_characteristics_t characteristics;
    if (!initialized) {
        esp_err_t err = adc1_config_width(ADC_WIDTH_BIT_12);
        if (err != ESP_OK) {
            Serial.printf("Battery ADC width configuration failed: %d\n", (int)err);
            return -1;
        }
        err = adc1_config_channel_atten(ADC1_CHANNEL_3, ADC_ATTEN_DB_11);
        if (err != ESP_OK) {
            Serial.printf("Battery ADC configuration failed: %d\n", (int)err);
            return -1;
        }
        const esp_adc_cal_value_t calibration = esp_adc_cal_characterize(
            ADC_UNIT_1, ADC_ATTEN_DB_11, ADC_WIDTH_BIT_12, 1100, &characteristics);
        if (calibration == ESP_ADC_CAL_VAL_DEFAULT_VREF) {
            Serial.println("Battery ADC: using default 1100 mV reference");
        }
        initialized = true;
    }

    const int raw = adc1_get_raw(ADC1_CHANNEL_3);
    if (raw < 0) {
        Serial.printf("Battery ADC read failed: %d\n", raw);
        return -1;
    }
    const float pinVoltage = esp_adc_cal_raw_to_voltage((uint32_t)raw, &characteristics) / 1000.0f;
    const float batteryVoltage = pinVoltage * BATTERY_DIVIDER_RATIO;
    const float percentage = ((batteryVoltage - BATTERY_MIN_VOLTAGE) / (BATTERY_MAX_VOLTAGE - BATTERY_MIN_VOLTAGE)) * 100.0f;
    return (int)constrain(percentage, 0.0f, 100.0f);
}
