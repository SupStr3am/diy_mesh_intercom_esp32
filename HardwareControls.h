#ifndef HARDWARECONTROLS_H
#define HARDWARECONTROLS_H

#include "Config.h"
#include <Arduino.h>

// Rotary encoder (volume), encoder push button (switch between output/mic volume),
// mute button, 3 status LEDs and the battery level display.
// Call init() once in setup() and update() as often as possible from loop().
class HardwareControls {
    private:
        volatile int outVolume = DEFAULT_VOLUME;
        volatile int micVolume = DEFAULT_VOLUME;
        volatile bool micMuted = false;
        bool isOutputVolumeMode = true;

        int lastEncoderState = 0;
        int accumulator = 0;

        bool lastEncoderButton = HIGH;
        bool encoderButtonChanging = false;
        unsigned long encoderButtonChangeTime = 0;

        bool lastMuteButton = HIGH;
        bool muteButtonChanging = false;
        unsigned long muteButtonChangeTime = 0;

        unsigned long lastLedChange = 0;
        bool ledsOff = true;

        bool batteryAnimationActive = false;
        bool batteryLed[3] = {false, false, false};
        int batteryBrightness = 0;
        int batteryFadeAmount = 1;
        int batteryCompletedCycles = 0;
        unsigned long batteryLastStep = 0;

        void updateEncoder();
        void updateEncoderButton();
        void updateMuteButton();
        void updateLeds();
        void setLeds(int led1, int led2, int led3);
        void ledsTurnOff();
        void showVolumeOnLeds(int volume);
        int getBatteryPercentage();
    public:
        void init();
        void update();
        void showBattery();

        int getOutputVolume() const { return outVolume; }
        int getMicVolume() const { return micVolume; }
        bool isMicMuted() const { return micMuted; }
};

#endif
