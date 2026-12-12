#ifndef HARDWARECONTROLS_H
#define HARDWARECONTROLS_H

#include "Config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <atomic>

// Rotary encoder: 1/2 presses adjust volumes, 3 shows battery, 4 selects a talk group.
// A 5-second hold toggles the dashboard; a 10-second hold resets settings and restarts.
// The encoder only changes a volume while its mode is active (see DisplayMode).
// Call init() once in setup() and update() as often as possible from loop().
class HardwareControls {
    private:
        enum class DisplayMode { Idle, OutputVolume, MicVolume, Battery, TalkGroup };

        volatile int outVolume = DEFAULT_VOLUME;
        volatile int micVolume = DEFAULT_VOLUME;
        volatile bool micMuted = false;
        std::atomic<uint32_t> talkGroupState{DEFAULT_TALK_GROUP};
        uint8_t previewGroup = DEFAULT_TALK_GROUP;
        unsigned long groupBlinkTime = 0;
        bool groupBlinkOn = false;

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
        bool webTalkGroupPending = false;
        uint8_t webTalkGroup = DEFAULT_TALK_GROUP;
        int pressCount = 0;
        unsigned long lastPressTime = 0;

        int lastEncoderState = 0;
        int accumulator = 0;

        bool lastEncoderButton = HIGH;
        bool encoderButtonChanging = false;
        unsigned long encoderButtonChangeTime = 0;
        bool encoderHoldArmed = false;
        bool encoderWebTriggered = false;
        unsigned long encoderHoldStart = 0;
        bool resetFeedbackActive = false;
        unsigned long resetFeedbackStart = 0;

        bool lastMuteButton = HIGH;
        bool muteButtonChanging = false;
        unsigned long muteButtonChangeTime = 0;

        void enterMode(DisplayMode mode);
        void updateEncoder();
        void updateEncoderButton();
        void updateEncoderHold(unsigned long heldMs);
        void updateMuteButton();
        void updateLeds();
        void showWebLedPhase();
        void applyPendingWebVolumeChanges();
        void setTalkGroup(uint8_t group);
        void showTalkGroupOnLeds();
        void resetSettings();
        void setLeds(int led1, int led2, int led3);
        void writeLeds(int led1, int led2, int led3);
        void ledsTurnOff();
        void showVolumeOnLeds(int volume, bool mirrored);
        void updateBatteryReading();
        void showBatteryOnLeds();
        int getBatteryPercentage();
        void loadVolumes();
        void saveVolumes();
        void saveTalkGroup();
    public:
        void init();
        void update();
        void showBattery();
        void showUpdateLed(uint8_t index);
        void restoreLeds();
        bool takeWebToggleRequest();
        bool resetRestartDue() const;
        bool takeLowBatteryWarning();
        void showWebStatus(bool enabled);
        bool requestOutputVolumeFromWeb(int volume);
        bool requestMicVolumeFromWeb(int volume);
        bool requestTalkGroupFromWeb(int group);

        int getOutputVolume() const { return outVolume; }
        int getMicVolume() const { return micVolume; }
        bool isMicMuted() const { return micMuted; }
        uint32_t getTalkGroupState() const { return talkGroupState.load(); }
        uint8_t getTalkGroup() const { return static_cast<uint8_t>(getTalkGroupState()); }
        int getCachedBatteryPercentage() const { return cachedBatteryPercentage; }
        unsigned long getBatteryReadingTime() const { return batteryReadingTime; }
};

#endif
