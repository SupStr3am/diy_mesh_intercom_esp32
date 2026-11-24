#ifndef AUDIOMANAGER_H
#define AUDIOMANAGER_H

#include "Config.h"
#include <PCMFlowOpus.h>
#include "MeshManager.h"
#include "HardwareControls.h"
#include "MicExpander.h"
#include <Arduino.h>

class AudioManager {
    private:
        static int16_t txAudioBuffer[AUDIO_BUFFER_SAMPLES];
        static int16_t rxAudioBuffer[AUDIO_BUFFER_SAMPLES];
        static int16_t monoInputBuffer[OPUS_FRAME_SAMPLES];
        static int16_t monoDecodedBuffer[OPUS_FRAME_SAMPLES];
        static int32_t mixBuffer[OPUS_FRAME_SAMPLES];
        static uint8_t opusPacket[OPUS_PACKET_CAPACITY];
        static OpusEncoder enc;
        static MicExpander micExpander;
        static struct_message txMessage;
        static struct_message rxWorkMessage;
        MeshManager& meshManager;
        HardwareControls* controls = nullptr;
        uint8_t es8388Read(uint8_t reg);
        bool es8388Write(uint8_t reg, uint8_t value);
        bool initES8388();
        bool initI2S();
    public:
        bool init();
        explicit AudioManager(MeshManager &meshMgr);
        void setHardwareControls(HardwareControls* hardwareControls) { controls = hardwareControls; }
        void processTxAudio();
        void processRxAudio();
};

#endif