#include "HardwareControls.h"
#include "Config.h"
#include <Arduino.h>

// Index: (lastState << 2) | state with state = (CLK << 1) | DT
static const int8_t ENCODER_LOOKUP[] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

static constexpr float BATTERY_DIVIDER_RATIO = (BATTERY_DIVIDER_R1_OHMS + BATTERY_DIVIDER_R2_OHMS) / BATTERY_DIVIDER_R2_OHMS;

void HardwareControls::init() {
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

    // Mute button connects the pin to GND when pressed.
    pinMode(PIN_MUTE_BUTTON, INPUT_PULLUP);
    lastMuteButton = digitalRead(PIN_MUTE_BUTTON);

    pinMode(PIN_BATTERY_ADC, INPUT);
    showBattery();
}

void HardwareControls::update() {
    updateEncoder();
    updateEncoderButton();
    updateMuteButton();
    updateLeds();
}

void HardwareControls::updateEncoder() {
    int state = (digitalRead(PIN_ENCODER_CLK) << 1) | digitalRead(PIN_ENCODER_DT);
    if (state == lastEncoderState) {
        return;
    }

    accumulator += ENCODER_LOOKUP[(lastEncoderState << 2) | state];
    lastEncoderState = state;

    if (accumulator < 4 && accumulator > -4) {
        return;
    }

    int volume = isOutputVolumeMode ? outVolume : micVolume;
    volume += (accumulator >= 4) ? 1 : -1;
    accumulator = 0;

    if (volume > MAX_VOLUME) {
        volume = MAX_VOLUME;
    } else if (volume < MIN_VOLUME) {
        volume = MIN_VOLUME;
    }

    if (isOutputVolumeMode) {
        outVolume = volume;
        Serial.printf("Out Volume: %d\n", volume);
    } else {
        micVolume = volume;
        Serial.printf("Mic Volume: %d\n", volume);
    }
    showVolumeOnLeds(volume);
}

void HardwareControls::updateEncoderButton() {
    const bool button = digitalRead(PIN_ENCODER_SW);

    if (button == lastEncoderButton) {
        encoderButtonChanging = false;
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
        isOutputVolumeMode = !isOutputVolumeMode;
        if (isOutputVolumeMode) {
            showVolumeOnLeds(outVolume);
            Serial.println("Switched to mode Output Volume Change!");
        } else {
            showVolumeOnLeds(micVolume);
            Serial.println("Switched to mode Mic Volume Change!");
        }
    }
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

    // Each press toggles the microphone mute state.
    if (button == LOW) {
        micMuted = !micMuted;
        Serial.println(micMuted ? "Mic muted!" : "Mic unmuted!");
    }
}

void HardwareControls::updateLeds() {
    const unsigned long now = millis();

    if (batteryAnimationActive) {
        if (now - batteryLastStep < BATTERY_ANIMATION_STEP_MS) {
            return;
        }
        batteryLastStep = now;

        setLeds(batteryBrightness * batteryLed[0], batteryBrightness * batteryLed[1], batteryBrightness * batteryLed[2]);
        batteryBrightness += batteryFadeAmount;

        if (batteryBrightness == MAX_LED_BRIGHTNESS) {
            batteryFadeAmount = -1;
        } else if (batteryBrightness < 0) {
            batteryFadeAmount = 1;
            batteryBrightness = 0;
            batteryCompletedCycles++;
            if (batteryCompletedCycles >= BATTERY_SHOW_CYCLES) {
                batteryAnimationActive = false;
                ledsTurnOff();
            }
        }
        return;
    }

    if (!ledsOff && now - lastLedChange > LED_TIMEOUT_MS) {
        ledsTurnOff();
    }
}

void HardwareControls::setLeds(int led1, int led2, int led3) {
    analogWrite(PIN_LED_1, led1);
    analogWrite(PIN_LED_2, led2);
    analogWrite(PIN_LED_3, led3);

    lastLedChange = millis();
    ledsOff = false;
}

void HardwareControls::ledsTurnOff() {
    setLeds(0, 0, 0);
    ledsOff = true;
}

void HardwareControls::showVolumeOnLeds(int volume) {
    // Volume input cancels a running battery animation.
    batteryAnimationActive = false;

    const int maxLedValue = MAX_LED_BRIGHTNESS * 3;
    int ledValue = maxLedValue * ((volume / (MAX_VOLUME - (float)MIN_VOLUME)) - 0.02f);
    if (ledValue < 0) {
        ledValue = 0;
    }

    const int led3 = ledValue - MAX_LED_BRIGHTNESS * 2;
    if (led3 >= 0) {
        setLeds(MAX_LED_BRIGHTNESS, MAX_LED_BRIGHTNESS, led3);
        return;
    }

    const int led2 = ledValue - MAX_LED_BRIGHTNESS;
    if (led2 >= 0) {
        setLeds(MAX_LED_BRIGHTNESS, led2, 0);
    } else {
        setLeds(ledValue, 0, 0);
    }
}

int HardwareControls::getBatteryPercentage() {
    const float pinVoltage = analogReadMilliVolts(PIN_BATTERY_ADC) / 1000.0f;
    const float batteryVoltage = pinVoltage * BATTERY_DIVIDER_RATIO;
    const float percentage = ((batteryVoltage - BATTERY_MIN_VOLTAGE) / (BATTERY_MAX_VOLTAGE - BATTERY_MIN_VOLTAGE)) * 100.0f;
    return (int)constrain(percentage, 0.0f, 100.0f);
}

// Starts a non-blocking fade animation: LED3 lights from 25%, LED2 from 50%, LED1 from 75%.
void HardwareControls::showBattery() {
    const int percentage = getBatteryPercentage();
    batteryLed[0] = percentage >= 75;
    batteryLed[1] = percentage >= 50;
    batteryLed[2] = percentage >= 25;

    batteryBrightness = 0;
    batteryFadeAmount = 1;
    batteryCompletedCycles = 0;
    batteryLastStep = 0;
    batteryAnimationActive = true;
    Serial.printf("Battery: %d%%\n", percentage);
}
