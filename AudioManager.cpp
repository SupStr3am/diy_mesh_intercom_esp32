#include "AudioManager.h"
#include "SoundEffects.h"
#include "driver/i2s.h"
#include <Wire.h>
#include "Config.h"
#include <PCMFlowOpus.h>
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <new>

int16_t AudioManager::txAudioBuffer[AUDIO_BUFFER_SAMPLES];
int16_t AudioManager::rxAudioBuffer[AUDIO_BUFFER_SAMPLES];
int16_t AudioManager::monoInputBuffer[OPUS_FRAME_SAMPLES];
int16_t AudioManager::monoDecodedBuffer[OPUS_FRAME_SAMPLES];
int32_t AudioManager::mixBuffer[OPUS_FRAME_SAMPLES];
uint8_t AudioManager::opusPacket[OPUS_PACKET_CAPACITY];
extern volatile uint32_t g_decoderFailures;

struct_message AudioManager::txMessage = {};
struct_message AudioManager::rxWorkMessage = {};

OpusEncoder AudioManager::enc;
MicExpander AudioManager::micExpander(
    MIC_EXPANDER_OPEN_LEVEL, MIC_EXPANDER_CLOSE_LEVEL,
    SAMPLE_RATE * MIC_EXPANDER_HOLD_MS / 1000,
    SAMPLE_RATE * MIC_EXPANDER_ATTACK_MS / 1000,
    SAMPLE_RATE * MIC_EXPANDER_RELEASE_MS / 1000,
    MIC_EXPANDER_MIN_GAIN_Q15);

AudioManager::AudioManager(MeshManager &meshMgr) : meshManager(meshMgr) {}

uint8_t AudioManager::es8388Read(uint8_t reg) {
    Wire.beginTransmission(ES8388_ADDRESS);
    Wire.write(reg);

    if (Wire.endTransmission(false) != 0) {
        return 0xFF;
    }

    Wire.requestFrom(ES8388_ADDRESS, (uint8_t)1);

    if (!Wire.available()) {
        return 0xFF;
    }

    return Wire.read();
}

bool AudioManager::es8388Write(uint8_t reg, uint8_t value) {
    constexpr int MAX_ATTEMPTS = 10;

    for (int attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
        Wire.beginTransmission(ES8388_ADDRESS);
        Wire.write(reg);
        Wire.write(value);

        bool writeSuccessful = (Wire.endTransmission() == 0);

        delay(10);

        uint8_t readback = es8388Read(reg);

        if (writeSuccessful && readback == value) {
            return true;
        }

        Serial.printf("ES8388 register 0x%02X retry %d\n", reg, attempt);
        delay(100);
    }

    Serial.printf("ES8388 register 0x%02X failed\n", reg);

    return false;
}

bool AudioManager::initES8388() {
    bool success = true;

    // --------------------------------------------------------
    // CHIP CONTROL
    // --------------------------------------------------------

    success &= es8388Write(0x02, 0xF3);

    // ES8388 is an I2S slave.
    // ESP32 generates MCLK, BCLK and LRCLK.

    success &= es8388Write(0x08, 0x00);

    // ADC and DAC use the same LRCLK.

    success &= es8388Write(0x2B, 0x80);

    // Start internal reference circuitry.

    success &= es8388Write(0x00, 0x05);
    success &= es8388Write(0x01, 0x40);


    // --------------------------------------------------------
    // ADC CONFIGURATION
    // --------------------------------------------------------

    // Power on ADC and analog inputs.

    success &= es8388Write(0x03, 0x00);

    // ADC PGA gain: +15 dB on each channel.

    success &= es8388Write(0x09, 0x55);

    // Differential analog input configuration.

    success &= es8388Write(0x0A, 0x00);

    // Select LIN2 and RIN2. = 0x82
    // 0x02 = onboard 3,5mm jack

    success &= es8388Write(0x0B, 0x82);

    // ADC I2S format: 16-bit.

    success &= es8388Write(0x0C, 0x18);

    // MCLK / LRCLK ratio = 256.

    success &= es8388Write(0x0D, 0x02);

    // ADC digital volume: 0 dB.

    success &= es8388Write(0x10, 0x00);
    success &= es8388Write(0x11, 0x00);

    // Disable automatic level control.

    success &= es8388Write(0x12, 0x00);


    // --------------------------------------------------------
    // DAC CONFIGURATION
    // --------------------------------------------------------

    // Power configuration used by the working playback test.

    success &= es8388Write(0x04, 0x3C);

    // Disable low-power modes.

    success &= es8388Write(0x05, 0x00);
    success &= es8388Write(0x06, 0x00);

    // DAC I2S format: 16-bit.

    success &= es8388Write(0x17, 0x18);

    // MCLK / LRCLK ratio = 256.

    success &= es8388Write(0x18, 0x02);

    // DAC digital volume: 0 dB.

    success &= es8388Write(0x1A, 0x00);
    success &= es8388Write(0x1B, 0x00);


    // --------------------------------------------------------
    // OUTPUT MIXER
    // --------------------------------------------------------

    success &= es8388Write(0x26, 0x00);

    // Left DAC -> left output mixer.

    success &= es8388Write(0x27, 0xB8);

    // Right DAC -> right output mixer.

    success &= es8388Write(0x2A, 0xB8);


    // --------------------------------------------------------
    // ANALOG OUTPUT VOLUME
    // --------------------------------------------------------

    success &= es8388Write(0x2E, 0x1E);
    success &= es8388Write(0x2F, 0x1E);

    success &= es8388Write(0x30, 0x1E);
    success &= es8388Write(0x31, 0x1E);


    // --------------------------------------------------------
    // START CODEC
    // --------------------------------------------------------

    // This value is important.
    //
    // 0x00 is the value that restored the working DAC output
    // while keeping the ADC operational.

    success &= es8388Write(0x02, 0x00);


    return success;
}

bool AudioManager::initI2S() {
    i2s_config_t config = {};

    // ESP32 generates the clocks and both receives and
    // transmits audio.

    config.mode = (i2s_mode_t)(
        I2S_MODE_MASTER |
        I2S_MODE_RX |
        I2S_MODE_TX
    );

    config.sample_rate = SAMPLE_RATE;

    config.bits_per_sample =
        I2S_BITS_PER_SAMPLE_16BIT;

    config.channel_format =
        I2S_CHANNEL_FMT_RIGHT_LEFT;

    config.communication_format =
        I2S_COMM_FORMAT_STAND_I2S;

    config.intr_alloc_flags =
        ESP_INTR_FLAG_LEVEL1;

    config.dma_buf_count = 8;

    config.dma_buf_len = 256;

    config.use_apll = false;

    config.tx_desc_auto_clear = true;

    // SAMPLE_RATE × 256

    config.fixed_mclk = SAMPLE_RATE * 256;


    // --------------------------------------------------------
    // I2S PINS
    // --------------------------------------------------------

    i2s_pin_config_t pins = {};

    pins.mck_io_num = PIN_MCLK;
    pins.bck_io_num = PIN_BCLK;
    pins.ws_io_num = PIN_LRCLK;

    pins.data_out_num = PIN_I2S_OUT;
    pins.data_in_num = PIN_I2S_IN;


    // --------------------------------------------------------
    // INSTALL DRIVER
    // --------------------------------------------------------

    if (
        i2s_driver_install(
            I2S_PORT,
            &config,
            0,
            nullptr
        )
        != ESP_OK
    )
    {
        return false;
    }


    // --------------------------------------------------------
    // CONNECT PINS
    // --------------------------------------------------------

    if (
        i2s_set_pin(
            I2S_PORT,
            &pins
        )
        != ESP_OK
    )
    {
        return false;
    }


    // --------------------------------------------------------
    // SET CLOCK
    // --------------------------------------------------------

    if (
        i2s_set_clk(
            I2S_PORT,
            SAMPLE_RATE,
            I2S_BITS_PER_SAMPLE_16BIT,
            I2S_CHANNEL_STEREO
        )
        != ESP_OK
    )
    {
        return false;
    }


    i2s_zero_dma_buffer(I2S_PORT);

    return true;
}

bool AudioManager::init() {
    // --------------------------------------------------------
    // START I2C
    // --------------------------------------------------------

    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(50000);

    // --------------------------------------------------------
    // START I2S
    // --------------------------------------------------------

    if (!initI2S()) {
        Serial.println("I2S initialization failed.");
        return false;
    }

    // --------------------------------------------------------
    // START ES8388
    // --------------------------------------------------------

    if (!initES8388()) {
        Serial.println("ES8388 initialization failed.");
        return false;
    }

    // --------------------------------------------------------
    // START OPUS ENCODER / DECODER
    // --------------------------------------------------------

    PCMFormat opusFormat = {
        SAMPLE_RATE,
        OPUS_CHANNELS,
        16
    };

    if (!enc.begin(opusFormat, OpusApplication::Audio, OPUS_BITRATE)) {
        Serial.println("Opus encoder initialization failed.");
        return false;
    }

    enc.setFrameDuration(OPUS_FRAME_DURATION_MS);
    enc.setComplexity(5);

    txMessage.sequence = 0;
    txMessage.ttl = TTL;

    return true;
}

void AudioManager::processTxAudio() {
    size_t bytesRead = 0;

    esp_err_t result = i2s_read(
        I2S_PORT,
        txAudioBuffer,
        sizeof(txAudioBuffer),
        &bytesRead,
        portMAX_DELAY
    );

    if (result != ESP_OK) {
        Serial.printf("I2S read error: %d\n", result );
        return;
    }

    const size_t frameCount = bytesRead / (sizeof(int16_t) * I2S_CHANNELS);

    if (frameCount != OPUS_FRAME_SAMPLES){
        Serial.printf("Unexpected frame size: %u\n", (unsigned)frameCount);
        return;
    }

    for (size_t i = 0; i < OPUS_FRAME_SAMPLES; i++){
        monoInputBuffer[i] = txAudioBuffer[i * 2];
    }

    if (controls != nullptr && controls->isMicMuted()) {
        micExpander.reset();
        return;
    }

    const bool idleBefore = micExpander.isIdle();
    micExpander.process(monoInputBuffer, OPUS_FRAME_SAMPLES, MIC_EXPANDER_ENABLED);
    // A frame that starts and ends in the closed state holds only background noise.
    const bool silent = TX_SILENCE_SUPPRESSION && MIC_EXPANDER_ENABLED && idleBefore && micExpander.isIdle();

    if (controls != nullptr) {
        // Mic gain in Q8: the default volume is unity gain.
        const int32_t micGain = (controls->getMicVolume() * 256) / DEFAULT_VOLUME;
        for (size_t i = 0; i < OPUS_FRAME_SAMPLES; i++){
            int32_t amplified = (monoInputBuffer[i] * micGain) >> 8;
            if (amplified > 32767) amplified = 32767;
            if (amplified < -32768) amplified = -32768;
            monoInputBuffer[i] = (int16_t)amplified;
        }
    }

    for (size_t i = 0; i < OPUS_FRAME_SAMPLES; i++){
        int32_t amplified = static_cast<int32_t>(monoInputBuffer[i]) * AUDIO_MULTIPLIER;
        if (amplified > 32767) amplified = 32767;
        if (amplified < -32768) amplified = -32768;
        monoInputBuffer[i] = static_cast<int16_t>(amplified);
    }

    // Account for capture frames even when encoding fails.
    txMessage.sequence++;
    if (silent || !meshManager.hasReachablePeers()) return;

    const size_t packetBytes = enc.encodeFrame(
        monoInputBuffer,
        frameCount,
        opusPacket,
        sizeof(opusPacket)
    );

    if (packetBytes == 0){
        Serial.println("Opus encode failed.");
        return;
    }

    if (packetBytes > sizeof(txMessage.payload)) {
        Serial.println("Packet Bytes too large.");
        return;
    }

    memset(txMessage.payload, 0, sizeof(txMessage.payload));
    memcpy(txMessage.source_mac, DEVICE_MAC.bytes, sizeof(DEVICE_MAC.bytes));
    txMessage.packetBytes = (uint8_t)packetBytes;
    txMessage.talkGroup = controls != nullptr ? controls->getTalkGroup() : DEFAULT_TALK_GROUP;
    txMessage.protocol = AUDIO_PROTOCOL_VERSION;
    memcpy(txMessage.payload, opusPacket, packetBytes);

    meshManager.publishMessage(txMessage);
}

void AudioManager::processRxAudio() {
    // Output gain in Q8: the default volume keeps the original x2 amplification.
    const int32_t outputGain = (controls != nullptr) ? (controls->getOutputVolume() * 512) / DEFAULT_VOLUME : 512;
    const PCMFormat opusFormat = {SAMPLE_RATE, OPUS_CHANNELS, 16};

    size_t mixedFrames = 0;
    memset(mixBuffer, 0, sizeof(mixBuffer));

    for (int p = 0; p < meshManager.getPeerCount(); ++p) {
        Peer* peer = meshManager.getPeerAt(p);
        if (peer == nullptr) {
            continue;
        }

        const uint32_t groupState = controls != nullptr ? controls->getTalkGroupState() : DEFAULT_TALK_GROUP;
        uint8_t streamGroup;
        uint32_t streamRevision;
        peer->getRxStream(streamGroup, streamRevision);
        const bool localChanged = peer->playbackGroupState != UINT32_MAX &&
            peer->playbackGroupState != groupState;
        if (peer->playbackGroupState != groupState || peer->playbackStreamRevision != streamRevision) {
            if (localChanged) peer->clearRxMessages();
            delete peer->decoder;
            peer->decoder = nullptr;
            peer->decoderRetryPending = false;
            peer->rxPlaying = false;
            peer->plcFramesLeft = 0;
            peer->resetRxSequence();
            peer->playbackGroupState = groupState;
            peer->playbackStreamRevision = streamRevision;
        }
        if (streamGroup != static_cast<uint8_t>(groupState)) continue;

        if (!peer->rxPlaying) {
            if (peer->decoder != nullptr && millis() - peer->lastAudioTime >= RX_DECODER_IDLE_MS) {
                // Talkers are intermittent; give the decoder heap back until they speak again.
                delete peer->decoder;
                peer->decoder = nullptr;
            }
            if (peer->rxQueueCount() < RX_JITTER_WARMUP_PACKETS) {
                continue;
            }
            peer->rxPlaying = true;
        }

        size_t decodedFrames = 0;

        if (peer->popRxMessage(rxWorkMessage)) {
            const size_t packetBytes = rxWorkMessage.packetBytes;

            if (packetBytes > 0 && packetBytes <= sizeof(rxWorkMessage.payload)) {
                // Every talker needs its own decoder, they are stateful.
                if (peer->decoder == nullptr) {
                    if (peer->decoderRetryPending && (long)(millis() - peer->decoderRetryTime) < 0) {
                        continue;
                    }
                    peer->decoder = new (std::nothrow) RxOpusDecoder();
                    if (peer->decoder == nullptr || !peer->decoder->begin(opusFormat.sampleRate, opusFormat.channels)) {
                        Serial.printf("Opus decoder initialization failed (free=%u largest=%u bytes); retrying in 1s\n",
                                      (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT),
                                      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
                        delete peer->decoder;
                        peer->decoder = nullptr;
                        ++g_decoderFailures;
                        peer->decoderRetryPending = true;
                        peer->decoderRetryTime = millis() + 1000;
                        continue;
                    }
                    peer->decoderRetryPending = false;
                    peer->lastAudioTime = millis();
                }

                decodedFrames = peer->decoder->decodePacket(
                    rxWorkMessage.payload,
                    packetBytes,
                    monoDecodedBuffer,
                    OPUS_FRAME_SAMPLES
                );
                if (decodedFrames > 0) {
                    peer->plcFramesLeft = RX_PLC_MAX_FRAMES;
                    peer->lastAudioTime = millis();
                }
            }
        }

        if (decodedFrames == 0 || decodedFrames > OPUS_FRAME_SAMPLES) {
            if (peer->decoder == nullptr || peer->plcFramesLeft == 0) {
                // Talker stopped, wait for a new jitter warm-up.
                peer->rxPlaying = false;
                peer->resetRxSequence();
                continue;
            }

            // Packet loss / jitter concealment: synthesize one Opus frame.
            peer->plcFramesLeft--;
            decodedFrames = peer->decoder->decodePacket(
                nullptr,
                0,
                monoDecodedBuffer,
                OPUS_FRAME_SAMPLES
            );
        }

        if (decodedFrames == 0 || decodedFrames > OPUS_FRAME_SAMPLES) {
            continue;
        }

        uint8_t currentStreamGroup;
        uint32_t currentStreamRevision;
        peer->getRxStream(currentStreamGroup, currentStreamRevision);
        if (currentStreamRevision != streamRevision || currentStreamGroup != streamGroup ||
            (controls != nullptr && controls->getTalkGroupState() != groupState)) continue;

        for (size_t i = 0; i < decodedFrames; i++) {
            mixBuffer[i] += monoDecodedBuffer[i];
        }
        if (decodedFrames > mixedFrames) {
            mixedFrames = decodedFrames;
        }
    }

    const size_t effectFrames = SoundEffects::mix(mixBuffer, OPUS_FRAME_SAMPLES);
    if (effectFrames > mixedFrames) {
        mixedFrames = effectFrames;
    }

    if (mixedFrames == 0) {
        return;
    }

    for (size_t i = 0; i < mixedFrames; i++) {
        int32_t amplified = (mixBuffer[i] * outputGain) >> 8;
        if (amplified > 32767) amplified = 32767;
        if (amplified < -32768) amplified = -32768;

        rxAudioBuffer[i * 2] = (int16_t)amplified;
        rxAudioBuffer[i * 2 + 1] = (int16_t)amplified;
    }

    size_t bytesToWrite = mixedFrames * I2S_CHANNELS * sizeof(int16_t);
    size_t bytesWritten = 0;

    esp_err_t writeResult = i2s_write(
        I2S_PORT,
        rxAudioBuffer,
        bytesToWrite,
        &bytesWritten,
        portMAX_DELAY
    );

    if (writeResult != ESP_OK) {
        Serial.printf("I2S write error: %d\n", writeResult);
    } else if (bytesWritten != bytesToWrite) {
        Serial.printf("I2S short write: %u of %u bytes\n", (unsigned)bytesWritten, (unsigned)bytesToWrite);
    }
}
