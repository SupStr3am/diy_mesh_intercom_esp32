#include <algorithm>
#include <cassert>
#include <cstdint>
#include "HardwareControls.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"

SerialType Serial;
static unsigned long now = 0;
static int pins[64];
static int leds[64];
unsigned long millis() { return now; }
void pinMode(int, int) {}
int digitalRead(int pin) { return pins[pin]; }
void analogWrite(int pin, int value) { leds[pin] = value; }
int adc1_config_width(int) { return ESP_OK; }
int adc1_config_channel_atten(int, int) { return ESP_OK; }
int adc1_get_raw(int) { return -1; }
int esp_adc_cal_characterize(int, int, int, int, esp_adc_cal_characteristics_t*) { return 1; }
uint32_t esp_adc_cal_raw_to_voltage(uint32_t raw, const esp_adc_cal_characteristics_t*) { return raw; }

static void advance(HardwareControls& controls, unsigned long ms) {
    now += ms;
    controls.update();
}

static void button(HardwareControls& controls, int level) {
    pins[PIN_ENCODER_SW] = level;
    controls.update();
    advance(controls, BUTTON_DEBOUNCE_MS);
}

static void click(HardwareControls& controls) {
    button(controls, LOW);
    advance(controls, 10);
    button(controls, HIGH);
    advance(controls, 20);
}

static void groupMode(HardwareControls& controls) {
    advance(controls, MULTI_PRESS_WINDOW_MS + 1);
    for (int i = 0; i < 4; ++i) click(controls);
}

static void turn(HardwareControls& controls, bool forward) {
    const int statesForward[] = {1, 0, 2, 3};
    const int statesBackward[] = {2, 0, 1, 3};
    const int* states = forward ? statesForward : statesBackward;
    for (int i = 0; i < 4; ++i) {
        pins[PIN_ENCODER_CLK] = (states[i] >> 1) & 1;
        pins[PIN_ENCODER_DT] = states[i] & 1;
        controls.update();
    }
}

int main() {
    std::fill(pins, pins + 64, HIGH);
    Preferences::values().clear();
    Preferences::values()["talk-group"] = 9;
    HardwareControls invalid;
    invalid.init();
    assert(invalid.getTalkGroup() == DEFAULT_TALK_GROUP);
    Preferences::values().clear();
    HardwareControls controls;
    controls.init();
    assert(controls.getTalkGroup() == 1);
    groupMode(controls);
    assert(leds[PIN_LED_1] == MAX_LED_BRIGHTNESS && leds[PIN_LED_2] == 0);
    advance(controls, TALK_GROUP_BLINK_MS);
    assert(leds[PIN_LED_1] == 0);
    turn(controls, true);
    assert(controls.getTalkGroup() == 1);
    assert(leds[PIN_LED_2] == MAX_LED_BRIGHTNESS);
    advance(controls, VOLUME_ACTIVE_MS - 1);
    assert(controls.getTalkGroup() == 1);
    advance(controls, 1);
    assert(controls.getTalkGroup() == 2);
    HardwareControls restored;
    restored.init();
    assert(restored.getTalkGroup() == 2);

    groupMode(controls);
    turn(controls, true);
    turn(controls, true);
    assert(leds[PIN_LED_1] == MAX_LED_BRIGHTNESS);
    turn(controls, false);
    assert(leds[PIN_LED_3] == MAX_LED_BRIGHTNESS);
    assert(controls.requestTalkGroupFromWeb(1));
    controls.update();
    assert(controls.getTalkGroup() == 1);
    advance(controls, VOLUME_VIEW_MS);
    assert(controls.getTalkGroup() == 1);
    assert(!controls.requestTalkGroupFromWeb(0));
    assert(!controls.requestTalkGroupFromWeb(4));

    advance(controls, MULTI_PRESS_WINDOW_MS + 1);
    button(controls, LOW);
    advance(controls, SETTINGS_RESET_HOLD_MS - 1);
    assert(controls.takeWebToggleRequest());
    button(controls, HIGH);
    assert(!controls.takeWebToggleRequest());
    assert(controls.getTalkGroup() == 1);

    assert(controls.requestOutputVolumeFromWeb(42));
    assert(controls.requestMicVolumeFromWeb(43));
    assert(controls.requestTalkGroupFromWeb(3));
    controls.update();
    button(controls, LOW);
    advance(controls, WEB_TOGGLE_HOLD_MS);
    assert(controls.takeWebToggleRequest());
    controls.showWebStatus(true);
    advance(controls, SETTINGS_RESET_HOLD_MS - WEB_TOGGLE_HOLD_MS);
    assert(!controls.takeWebToggleRequest());
    assert(controls.getOutputVolume() == DEFAULT_VOLUME);
    assert(controls.getMicVolume() == DEFAULT_VOLUME);
    assert(controls.getTalkGroup() == DEFAULT_TALK_GROUP);
    assert(leds[PIN_LED_1] == MAX_LED_BRIGHTNESS &&
           leds[PIN_LED_2] == MAX_LED_BRIGHTNESS && leds[PIN_LED_3] == MAX_LED_BRIGHTNESS);
    assert(!controls.resetRestartDue());
    assert(!controls.requestOutputVolumeFromWeb(42));
    assert(!controls.requestMicVolumeFromWeb(43));
    assert(!controls.requestTalkGroupFromWeb(3));
    controls.showWebStatus(false);
    for (unsigned long elapsed = RESET_LED_HALF_PERIOD_MS;
         elapsed < RESET_LED_DURATION_MS; elapsed += RESET_LED_HALF_PERIOD_MS) {
        advance(controls, RESET_LED_HALF_PERIOD_MS - 1);
        assert(!controls.resetRestartDue());
        advance(controls, 1);
        const int expected = (elapsed / RESET_LED_HALF_PERIOD_MS) % 2 == 0 ? MAX_LED_BRIGHTNESS : 0;
        assert(leds[PIN_LED_1] == expected && leds[PIN_LED_2] == expected && leds[PIN_LED_3] == expected);
        assert(!controls.resetRestartDue());
    }
    advance(controls, RESET_LED_HALF_PERIOD_MS - 1);
    assert(!controls.resetRestartDue());
    advance(controls, 1);
    assert(controls.resetRestartDue());
    assert(leds[PIN_LED_1] == 0 && leds[PIN_LED_2] == 0 && leds[PIN_LED_3] == 0);
    assert(!controls.takeWebToggleRequest());
    pins[PIN_ENCODER_SW] = HIGH;
    HardwareControls afterReset;
    afterReset.init();
    assert(afterReset.getTalkGroup() == DEFAULT_TALK_GROUP);
    assert(afterReset.getOutputVolume() == DEFAULT_VOLUME);
    assert(afterReset.getMicVolume() == DEFAULT_VOLUME);

    advance(afterReset, MULTI_PRESS_WINDOW_MS + 1);
    button(afterReset, LOW);
    advance(afterReset, SETTINGS_RESET_HOLD_MS);
    assert(afterReset.takeWebToggleRequest());
    assert(!afterReset.takeWebToggleRequest());
    assert(!afterReset.resetRestartDue());
}
