#include "AudioManager.h"
#include "driver/i2s.h"
#include <Wire.h>

int16_t AudioManager::audioBuffer[AUDIO_BUFFER_SAMPLES] = {};

AudioManager::AudioManager() {}

uint8_t AudioManager::es8388Read(uint8_t reg){
    Wire.beginTransmission(ES8388_ADDRESS);
    Wire.write(reg);

    if (Wire.endTransmission(false) != 0)
    {
        return 0xFF;
    }

    Wire.requestFrom(ES8388_ADDRESS, (uint8_t)1);

    if (!Wire.available())
    {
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

    // 44.1 kHz × 256
    config.fixed_mclk = 11289600;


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

    success &= es8388Write(0x09, 0x00);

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


    Serial.println("[AudioManager] ES8388 initialization completed");
}

void AudioManager::playAudio(int16_t *data, size_t size) {
    // ========================================================
    // WRITE AUDIO TO ES8388 DAC
    // ========================================================
    size_t bytesWritten = 0;

    esp_err_t result = i2s_write(
        I2S_PORT,
        data,
        size,
        &bytesWritten,
        portMAX_DELAY
    );


    if (result != ESP_OK)
    {
        Serial.printf("[AudioManager] I2S write error: %d\n",result);
        return;
    }

}

int16_t* AudioManager::recordAudio() {
    // ========================================================
    // READ AUDIO FROM ES8388 ADC
    // ========================================================
    size_t bytesRead = 0;

    esp_err_t result = i2s_read(
        I2S_PORT,
        audioBuffer,
        sizeof(audioBuffer),
        &bytesRead,
        portMAX_DELAY
    );

    if (result != ESP_OK)
    {
        Serial.printf("[AudioManager] I2S read error: %d\n",result);
        return nullptr;
    }

    return audioBuffer;
}