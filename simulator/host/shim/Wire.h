// Fake I2C bus with a single ES8388-like register file.
#pragma once

#include "Arduino.h"

class TwoWire {
public:
    void begin(int, int) {}
    void setClock(uint32_t) {}

    void beginTransmission(uint8_t) { writeCount = 0; }
    size_t write(uint8_t value) {
        if (writeCount == 0) {
            pointer = value;
        } else if (writeCount == 1) {
            regs[pointer] = value;
        }
        writeCount++;
        return 1;
    }
    uint8_t endTransmission(bool = true) { return 0; }
    uint8_t requestFrom(uint8_t, uint8_t) { return 1; }
    int available() { return 1; }
    int read() { return regs[pointer]; }

private:
    uint8_t regs[256] = {};
    uint8_t pointer = 0;
    int writeCount = 0;
};

extern TwoWire Wire;
