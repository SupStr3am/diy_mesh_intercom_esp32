#ifndef HARDWARECONTROLS_H
#define HARDWARECONTROLS_H

#include "Config.h"
#include <Arduino.h>
#include <Preferences.h>

// Rotary encoder (volume), encoder push button (1 press: output volume, 2 presses: mic volume,
// 3 presses: battery level, 5-second hold: toggle web access point), mute button and 3 status LEDs.
// The encoder only changes a volume while its mode is active (see DisplayMode).
// Call init() once in setup() and update() as often as possible from loop().
class HardwareControls {
    private:
        enum class DisplayMode { Idle, OutputVolume, MicVolume, Battery };

        volatile int outVolume = DEFAULT_VOLUME;
        volatile int micVolume = DEFAULT_VOLUME;
        volatile bool micMuted = false;

        DisplayMode displayMode = DisplayMode::Idle;
        unsigned long displayDeadline = 0;
        static constexpr int BATTERY_SAMPLE_COUNT = 10;
        int cachedBatteryPercentage = -1;
        unsigned long batteryReadingTime = 0;
        unsigned long batterySampleTime = 0;
        int batterySamples[BATTERY_SAMPLE_COUNT] = {};
        int batterySampleIndex = 0;
        bool batteryBufferFull = false;
        bool batteryWarningInitialized = false;
        bool batteryWarningArmed = false;
        bool webToggleRequested = false;
        bool webLedAnimating = false;
        bool webLedEnabled = false;
        unsigned long webLedStepTime = 0;
        uint8_t webLedPhase = 0;
        bool criticalBlinkVisible = false;
        bool criticalBlinkOn = false;
        unsigned long criticalBlinkStepTime = 0;
        int ledLevels[3] = {0, 0, 0};
        Preferences preferences;
        bool preferencesOpen = false;
        portMUX_TYPE webVolumeMux = portMUX_INITIALIZER_UNLOCKED;
        bool webOutputVolumePending = false;
        bool webMicVolumePending = false;
        int webOutputVolume = DEFAULT_VOLUME;
        int webMicVolume = DEFAULT_VOLUME;
        int pressCount = 0;
        unsigned long lastPressTime = 0;

        int lastEncoderState = 0;
        int accumulator = 0;

        bool lastEncoderButton = HIGH;
        bool encoderButtonChanging = false;
        unsigned long encoderButtonChangeTime = 0;
        bool encoderHoldArmed = false;
        unsigned long encoderHoldStart = 0;

        bool lastMuteButton = HIGH;
        bool muteButtonChanging = false;
        unsigned long muteButtonChangeTime = 0;

        void enterMode(DisplayMode mode);
        void updateEncoder();
        void updateEncoderButton();
        void updateMuteButton();
        void updateLeds();
        void showWebLedPhase();
        void applyPendingWebVolumeChanges();
        void setLeds(int led1, int led2, int led3);
        void writeLeds(int led1, int led2, int led3);
        void ledsTurnOff();
        void showVolumeOnLeds(int volume, bool mirrored);
        void updateBatteryReading();
        void showBatteryOnLeds();
        int getBatteryPercentage();
        void loadVolumes();
        void saveVolumes();
    public:
        void init();
        void update();
        void showBattery();
        void showUpdateLed(uint8_t index);
        void restoreLeds();
        bool takeWebToggleRequest();
        bool takeLowBatteryWarning();
        void showWebStatus(bool enabled);
        bool requestOutputVolumeFromWeb(int volume);
        bool requestMicVolumeFromWeb(int volume);

        int getOutputVolume() const { return outVolume; }
        int getMicVolume() const { return micVolume; }
        bool isMicMuted() const { return micMuted; }
        int getCachedBatteryPercentage() const { return cachedBatteryPercentage; }
        unsigned long getBatteryReadingTime() const { return batteryReadingTime; }
};

#endif
