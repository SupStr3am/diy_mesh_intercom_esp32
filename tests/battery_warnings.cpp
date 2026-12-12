#include <cassert>
#include <climits>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "HardwareControls.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"

SerialType Serial;
static unsigned long clockMs = 0;
static int batteryMv = -1;
static int inputs[64];
static int outputs[64];

unsigned long millis() { return clockMs; }
void pinMode(int, int) {}
int digitalRead(int pin) { return inputs[pin]; }
void analogWrite(int pin, int value) { outputs[pin] = value; }
int adc1_config_width(int) { return ESP_OK; }
int adc1_config_channel_atten(int, int) { return ESP_OK; }
int adc1_get_raw(int) { return batteryMv; }
int esp_adc_cal_characterize(int, int, int, int, esp_adc_cal_characteristics_t*) { return 1; }
uint32_t esp_adc_cal_raw_to_voltage(uint32_t raw, const esp_adc_cal_characteristics_t*) { return raw; }

static void reset(int percentage, unsigned long now = 0) {
    clockMs = now;
    std::fill(inputs, inputs + 64, HIGH);
    std::fill(outputs, outputs + 64, 0);
    batteryMv = percentage < 0 ? -1 : static_cast<int>(
        std::ceil((BATTERY_MIN_VOLTAGE +
                   (percentage + 0.25f) * (BATTERY_MAX_VOLTAGE - BATTERY_MIN_VOLTAGE) / 100.0f) /
                  BATTERY_DIVIDER_RATIO * 1000.0f));
}

static void sample(HardwareControls& controls, int percentage, unsigned long now) {
    clockMs = now;
    batteryMv = percentage < 0 ? -1 : static_cast<int>(
        std::ceil((BATTERY_MIN_VOLTAGE +
                   (percentage + 0.25f) * (BATTERY_MAX_VOLTAGE - BATTERY_MIN_VOLTAGE) / 100.0f) /
                  BATTERY_DIVIDER_RATIO * 1000.0f));
    controls.update();
    if (percentage >= 0) assert(controls.getCachedBatteryPercentage() == percentage);
}

static void leds(int level) {
    assert(outputs[PIN_LED_1] == level);
    assert(outputs[PIN_LED_2] == level);
    assert(outputs[PIN_LED_3] == level);
}

static void ledMask(int mask) {
    assert(outputs[PIN_LED_1] == (mask & 1 ? MAX_LED_BRIGHTNESS : 0));
    assert(outputs[PIN_LED_2] == (mask & 2 ? MAX_LED_BRIGHTNESS : 0));
    assert(outputs[PIN_LED_3] == (mask & 4 ? MAX_LED_BRIGHTNESS : 0));
}

int main() {
    {
        reset(11);
        HardwareControls controls;
        controls.init();
        assert(controls.getCachedBatteryPercentage() == 11);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 10, 5000);
        assert(controls.takeLowBatteryWarning());
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 9, 10000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 11, 15000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 10, 20000);
        assert(controls.takeLowBatteryWarning());
    }
    {
        reset(10);
        HardwareControls controls;
        controls.init();
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 9, 5000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 11, 10000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 10, 15000);
        assert(controls.takeLowBatteryWarning());
    }
    {
        reset(-1);
        HardwareControls controls;
        controls.init();
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 9, 5000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 11, 10000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, -1, 15000);
        assert(!controls.takeLowBatteryWarning());
        sample(controls, 10, 20000);
        assert(controls.takeLowBatteryWarning());
    }
    {
        reset(-1);
        HardwareControls controls;
        controls.init();
        clockMs = 5000; controls.update(); leds(0);
        sample(controls, 4, 10000);
        leds(MAX_LED_BRIGHTNESS);
        assert(!controls.takeLowBatteryWarning());
    }
    {
        reset(5);
        HardwareControls controls;
        controls.init();
        sample(controls, 5, 5000);
        leds(0);
        sample(controls, 4, 10000);
        leds(MAX_LED_BRIGHTNESS);
        clockMs = 10499; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = 10500; controls.update(); leds(0);
        clockMs = 11000; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = 11001;
        controls.showBattery();
        controls.update();
        leds(0);
        clockMs = 16001; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = 16002;
        controls.showWebStatus(true);
        clockMs = 16202; controls.update(); ledMask(3);
        for (int step = 2; step <= 10; ++step) {
            clockMs = 16002 + step * 200;
            controls.update();
        }
        leds(MAX_LED_BRIGHTNESS);
        sample(controls, 5, 21001);
        leds(0);
    }
    {
        reset(4);
        HardwareControls controls;
        controls.init();
        clockMs = 5000; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = 6500; controls.update(); leds(0);
        clockMs = 7500; controls.update(); leds(0);
        clockMs = 8000; controls.update(); leds(MAX_LED_BRIGHTNESS);
    }
    {
        reset(4);
        HardwareControls controls;
        controls.init();
        clockMs = 5000; controls.update(); leds(MAX_LED_BRIGHTNESS);
        inputs[PIN_ENCODER_SW] = LOW;
        clockMs = 5001; controls.update();
        clockMs = 5006; controls.update();
        assert(outputs[PIN_LED_1] > outputs[PIN_LED_3]);
        inputs[PIN_ENCODER_SW] = HIGH;
        clockMs = 5007; controls.update();
        clockMs = 5012; controls.update();
        clockMs = 10006; controls.update(); leds(MAX_LED_BRIGHTNESS);
    }
    {
        const unsigned long start = ULONG_MAX - 5300;
        reset(4, start);
        HardwareControls controls;
        controls.init();
        clockMs = start + 5000; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = start + 5499; controls.update(); leds(MAX_LED_BRIGHTNESS);
        clockMs = start + 5500; controls.update(); leds(0);
        clockMs = start + 6000; controls.update(); leds(MAX_LED_BRIGHTNESS);
    }
    {
        reset(80);
        HardwareControls controls;
        controls.init();
        for (int i = 0; i < 4; ++i) {
            inputs[PIN_ENCODER_SW] = LOW;
            clockMs = 100 + i * 100; controls.update();
            clockMs += BUTTON_DEBOUNCE_MS; controls.update();
            if (i == 0) assert(outputs[PIN_LED_1] > outputs[PIN_LED_3]);
            if (i == 1) assert(outputs[PIN_LED_3] > outputs[PIN_LED_1]);
            if (i == 2) leds(MAX_LED_BRIGHTNESS);
            assert(!controls.takeWebToggleRequest());
            inputs[PIN_ENCODER_SW] = HIGH;
            clockMs += 20; controls.update();
            clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        }
        clockMs += MULTI_PRESS_WINDOW_MS + 1;
        inputs[PIN_ENCODER_SW] = LOW; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        const unsigned long pressedAt = clockMs;
        clockMs = pressedAt + WEB_TOGGLE_HOLD_MS - 1; controls.update();
        assert(!controls.takeWebToggleRequest());
        clockMs++; controls.update();
        assert(controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = HIGH; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        assert(!controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = LOW; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        clockMs += WEB_TOGGLE_HOLD_MS; controls.update();
        assert(controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = HIGH; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        assert(!controls.takeWebToggleRequest());
    }
    {
        reset(80, ULONG_MAX - 3000);
        HardwareControls controls;
        controls.init();
        inputs[PIN_ENCODER_SW] = LOW; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        clockMs += WEB_TOGGLE_HOLD_MS - 1; controls.update();
        assert(!controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = HIGH;
        controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        assert(!controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = LOW; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        clockMs += WEB_TOGGLE_HOLD_MS; controls.update();
        assert(controls.takeWebToggleRequest());
        inputs[PIN_ENCODER_SW] = HIGH; controls.update();
        clockMs += BUTTON_DEBOUNCE_MS; controls.update();
        assert(!controls.takeWebToggleRequest());
    }
    {
        reset(80);
        inputs[PIN_ENCODER_SW] = LOW;
        HardwareControls controls;
        controls.init();
        clockMs = WEB_TOGGLE_HOLD_MS + 100; controls.update();
        assert(!controls.takeWebToggleRequest());
    }
    {
        reset(80);
        HardwareControls controls;
        controls.init();
        clockMs = 5000; controls.update(); leds(0);
        const int activation[] = {1, 3, 7, 0, 7, 0, 7, 0, 7, 0};
        const int deactivation[] = {7, 0, 7, 0, 7, 0, 7, 3, 1, 0};
        for (int mode = 0; mode < 2; ++mode) {
            const int* sequence = mode == 0 ? activation : deactivation;
            controls.showWebStatus(mode == 0);
            ledMask(sequence[0]);
            clockMs += 199; controls.update(); ledMask(sequence[0]);
            for (int step = 1; step < 10; ++step) {
                clockMs += step == 1 ? 1 : 200;
                controls.update();
                ledMask(sequence[step]);
                if (step == 4) {
                    controls.showBattery();
                    ledMask(sequence[step]);
                }
            }
            clockMs += 200; controls.update();
            leds(MAX_LED_BRIGHTNESS);
        }
    }
}
