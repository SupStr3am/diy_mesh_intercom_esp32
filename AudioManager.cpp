#include "AudioManager.h"
#include "driver/i2s.h"
#include <Wire.h>
#include "Config.h"

int16_t AudioManager::inputAudioBuffer[AUDIO_BUFFER_SAMPLES] = {};
int16_t AudioManager::reducedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2] = {};
uint8_t AudioManager::compressedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2] = {};
int16_t AudioManager::decompressedAudioBuffer[AUDIO_BUFFER_SAMPLES / 2] = {};
int16_t AudioManager::expandedAudioBuffer[AUDIO_BUFFER_SAMPLES] = {};

AudioManager::AudioManager() {}

uint8_t AudioManager::es8388Read(uint8_t reg){
    Wire.beginTransmission(ES8388_ADDRESS);
    Wire.write(reg);

    uint8_t err = Wire.endTransmission(false);

    if (err != 0)
    {
        Serial.printf("[AudioManager] READ ERROR reg 0x%02X err=%d\n", reg, err);
        return 0xFF;
    }

    uint8_t received = Wire.requestFrom(ES8388_ADDRESS, (uint8_t)1);

    if (received != 1)
    {
        Serial.printf("[AudioManager] READ FAILED reg 0x%02X\n", reg);
        return 0xFF;
    }

    return Wire.read();
}

bool AudioManager::es8388Write(uint8_t reg, uint8_t value){
    // Your ES8388 module occasionally showed I2C errors,
    // so retry writes and verify them by reading the register.

    constexpr int MAX_ATTEMPTS = 10;

    for (int attempt = 1; attempt <= MAX_ATTEMPTS; attempt++)
    {
        Wire.beginTransmission(ES8388_ADDRESS);
        Wire.write(reg);
        Wire.write(value);

        bool writeSuccessful =
            (Wire.endTransmission() == 0);

        delay(10);

        uint8_t readback = es8388Read(reg);

        if (writeSuccessful && readback == value)
        {
            Serial.printf("[AudioManager] REG 0x%02X <- 0x%02X | readback 0x%02X | OK\n",reg,value,readback);
            return true;
        }

        Serial.printf("[AudioManager] ES8388 register 0x%02X retry %d\n", reg, attempt);

        delay(100);
    }

    Serial.printf("[AudioManager] ES8388 register 0x%02X failed\n", reg);

    return false;
}

bool AudioManager::initI2S(){
    i2s_config_t config = {};

    // ESP32 generates the clocks and both receives and
    // transmits audio.

    config.mode = (i2s_mode_t)(
        I2S_MODE_MASTER |
        I2S_MODE_RX |
        I2S_MODE_TX
    );

    config.sample_rate = SAMPLE_RATE;
    config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    config.dma_buf_count = 8;
    config.dma_buf_len = 256;
    config.use_apll = false;
    config.tx_desc_auto_clear = true;

    // 22 kHz × 256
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

bool AudioManager::initES8388(){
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

    // ADC PGA gain: 0 dB. (0x00)
    // 0x44 

    success &= es8388Write(0x09, 0x55);

    // Differential analog input configuration.
    //0x00 or 0xF0

    success &= es8388Write(0x0A, 0x00);

    // Select LIN2 and RIN2. = 0x82
    // 0x02 = onboard 3,5mm jack

    success &= es8388Write(0x0B, 0x02);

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

void AudioManager::init() {
    Serial.println("[AudioManager] Starting AudioManager Initialization.");
    // --------------------------------------------------------
    // START I2C
    // --------------------------------------------------------

    Wire.begin(PIN_SDA, PIN_SCL);

    // Your module showed occasional I2C communication errors,
    // so keep the bus at 50 kHz for now.

    Wire.setClock(50000);


    // --------------------------------------------------------
    // START ES8388
    // --------------------------------------------------------

    if (!initES8388())
    {
        Serial.println("[AudioManager] ES8388 initialization failed.");

        while (true)
        {
            delay(1000);
        }
    }

    // --------------------------------------------------------
    // START I2S
    // --------------------------------------------------------

    // I2S starts first so that the ESP32 provides MCLK
    // to the ES8388.

    if (!initI2S())
    {
        Serial.println("[AudioManager] I2S initialization failed.");

        while (true)
        {
            delay(1000);
        }
    }
    Serial.println("[AudioManager] I2S initialization completed.");



    Serial.println("[AudioManager] ES8388 initialization completed");
}

size_t AudioManager::playAudio(int16_t *data, size_t bytes) {
    // ========================================================
    // WRITE AUDIO TO ES8388 DAC
    // ========================================================
    size_t bytesWritten = 0;

    esp_err_t result = i2s_write(
        I2S_PORT,
        data,
        bytes,
        &bytesWritten,
        portMAX_DELAY
    );


    if (result != ESP_OK)
    {
        Serial.printf("[AudioManager] I2S write error: %d\n",result);
        return 0;
    }

    return bytesWritten;
}

uint8_t* AudioManager::recordAudio(size_t &bytesRead) {
    // ========================================================
    // READ AUDIO FROM ES8388 ADC
    // ========================================================
    bytesRead = 0;

    esp_err_t result = i2s_read(
        I2S_PORT,
        inputAudioBuffer,
        sizeof(inputAudioBuffer),
        &bytesRead,
        portMAX_DELAY
    );

    if (result != ESP_OK)
    {
        Serial.printf("[AudioManager] I2S read error: %d\n",result);
        bytesRead = 0;
        return nullptr;
    }

    int16_t* increasedVolumeAudio = increaseVolume(inputAudioBuffer, bytesRead);
    int16_t* reducedAudio = stereo_to_mono(increasedVolumeAudio, bytesRead);
    uint8_t* compressedAudio = compress_audio_to_8bit(reducedAudio, bytesRead);

    return compressedAudio;
}

int16_t* AudioManager::increaseVolume(int16_t *data, size_t bytes) {
    if (data == nullptr || bytes == 0) {
        Serial.println("[AudioManager] increaseVolume called with empty buffer.");
        return nullptr;
    }

    size_t sampleCount = bytes / sizeof(int16_t);
    for (size_t i = 0; i < sampleCount; i++) {
        int32_t s = data[i];

        s *= 2;           // 2× louder

        if (s > 32767)
            s = 32767;

        if (s < -32768)
            s = -32768;

        data[i] = s;
    }

    return data;
}

int16_t* AudioManager::stereo_to_mono(const int16_t *data, size_t &bytes) {
    if (data == nullptr || bytes < (2 * sizeof(int16_t))) {
        bytes = 0;
        return nullptr;
    }

    size_t sampleCount = bytes / sizeof(int16_t);
    if (sampleCount > AUDIO_BUFFER_SAMPLES) {
        sampleCount = AUDIO_BUFFER_SAMPLES;
    }

    size_t newSampleCount = sampleCount / 2;
    for (size_t i = 0; i < newSampleCount; ++i) {
        reducedAudioBuffer[i] = data[i * 2];
    }

    bytes = newSampleCount * sizeof(int16_t);
    return reducedAudioBuffer;
}

int16_t* AudioManager::mono_to_stereo(const int16_t *data, size_t &bytes) {
    if (data == nullptr || bytes == 0) {
        bytes = 0;
        return nullptr;
    }

    size_t sampleCount = bytes / sizeof(int16_t);
    if (sampleCount > AUDIO_BUFFER_SAMPLES / 2) {
        sampleCount = AUDIO_BUFFER_SAMPLES / 2;
    }

    size_t newSampleCount = sampleCount * 2;
    for (size_t i = 0; i < sampleCount; ++i) {
        expandedAudioBuffer[i * 2] = data[i];
        expandedAudioBuffer[i * 2 + 1] = data[i]; // Duplicate the sample for stereo
    }

    bytes = newSampleCount * sizeof(int16_t);
    return expandedAudioBuffer;
}

uint8_t AudioManager::linear_to_alaw(int16_t pcm_val) {
    int mask = 0xA5;
    int sign = (pcm_val & 0x8000) >> 8;
    if (sign) pcm_val = -pcm_val;
    if (pcm_val > 32635) pcm_val = 32635;

    int exponent = 7;
    for (int segment = 0x4000; segment > 0x00FF; segment >>= 1) {
        if ((pcm_val & segment) == 0) {
            exponent--;
        } else {
            break;
        }
    }

    int mantissa;
    if (exponent == 0) {
        mantissa = (pcm_val >> 4) & 0x0F;
    } else {
        mantissa = (pcm_val >> (exponent + 3)) & 0x0F;
    }

    return (uint8_t)((sign | (exponent << 4) | mantissa) ^ mask);
}

uint8_t* AudioManager::compress_audio_to_8bit(const int16_t* data, size_t &bytes) {
    size_t sample_count = bytes / sizeof(int16_t);
    for (size_t i = 0; i < sample_count; i++) {
        compressedAudioBuffer[i] = linear_to_alaw(data[i]);
    }
    // Bei 8-Bit entspricht 1 Sample exakt 1 Byte
    bytes = sample_count;
    return compressedAudioBuffer;
}

int16_t AudioManager::alaw_to_linear(uint8_t alaw_val) {
    int mask = 0xA5;
    alaw_val ^= mask;
    
    int sign = alaw_val & 0x80;
    int exponent = (alaw_val & 0x70) >> 4;
    int mantissa = alaw_val & 0x0F;
    
    int t = (mantissa << 4) + 8;
    if (exponent > 0) {
        t += 0x100;
        t <<= (exponent - 1);
    }
    
    return (sign) ? -t : t;
}

int16_t* AudioManager::decompress_audio_from_8bit(const uint8_t* data, size_t &bytes) {
    size_t sample_count = bytes;
    for (size_t i = 0; i < sample_count; i++) {
        decompressedAudioBuffer[i] = alaw_to_linear(data[i]);
    }
    bytes = sample_count * sizeof(int16_t);
    return decompressedAudioBuffer;
}

int16_t* AudioManager::outputAudioManipulation(uint8_t *data, size_t &bytes) {
    if (data == nullptr || bytes == 0) {
        Serial.println("[AudioManager] outputAudioManipulation called with empty buffer.");
        return nullptr;
    }

    int16_t* decompressedAudio = decompress_audio_from_8bit(data, bytes);
    int16_t* expandedAudio = mono_to_stereo(decompressedAudio, bytes);
    int16_t* increasedVolumeAudio = increaseVolume(expandedAudio, bytes);

    return increasedVolumeAudio;
}

int16_t* AudioManager::getMixedAudio(PeerManager &peerManager) {
    static int16_t mixedAudioBuffer[AUDIO_BUFFER_SAMPLES] = {};
    const size_t peerCount = peerManager.getPeerCount();

    if (peerCount == 0) {
        memset(mixedAudioBuffer, 0, sizeof(mixedAudioBuffer));
        return mixedAudioBuffer;
    }

    for (size_t j = 0; j < AUDIO_BUFFER_SAMPLES; ++j) {
        int32_t sum = 0;

        for (size_t i = 0; i < peerCount; ++i) {
            Peer* peer = peerManager.get_peers()[i];
            int16_t* peerAudioBuffer = peer->getAudioBuffer();
            sum += peerAudioBuffer[j];
        }

        int32_t s = sum / static_cast<int32_t>(peerCount);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;

        mixedAudioBuffer[j] = static_cast<int16_t>(s);
    }

    return mixedAudioBuffer;
}
