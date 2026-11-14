#include "HardwareControls.h"
#include <cassert>

HardwareSerial Serial;
static uint32_t adcMillivolts = 1220;
static bool wifiStarted = false;
static int ledValues[64] = {};

void HardwareSerial::println(const char*) {}
void HardwareSerial::print(const char*) {}
int HardwareSerial::printf(const char*, ...) { return 0; }
uint32_t host_millis() { return 0; }
void pinMode(int, int) {}
int digitalRead(int) { return HIGH; }
void analogWrite(int pin, int value) { ledValues[pin] = value; }
uint32_t host_adc_millivolts(int) { return adcMillivolts; }
bool host_wifi_started() { return wifiStarted; }

static void checkLeds(int first, int second, int third) {
    assert(ledValues[PIN_LED_1] == first);
    assert(ledValues[PIN_LED_2] == second);
    assert(ledValues[PIN_LED_3] == third);
}

int main() {
    HardwareControls controls;
    controls.init();
    checkLeds(16, 16, 16);

    adcMillivolts = 1021;
    controls.showBattery();
    checkLeds(0, 16, 16);

    wifiStarted = true;
    adcMillivolts = 920;
    controls.showBattery();
    checkLeds(0, 16, 16);

    HardwareControls unavailable;
    unavailable.init();
    checkLeds(0, 0, 0);
    wifiStarted = false;
    adcMillivolts = 1071;
    unavailable.showBattery();
    checkLeds(16, 16, 16);
    wifiStarted = true;
    unavailable.showBattery();
    checkLeds(16, 16, 16);
}
