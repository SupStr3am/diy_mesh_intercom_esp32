const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

test("battery thresholds, LED arbitration and queued warning sounds", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-battery-"));
  const root = path.resolve(__dirname, "..");
  try {
    const headers = {
      "Arduino.h": `#pragma once
#include <cstddef>
#include <cstdint>
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
constexpr int HIGH = 1, LOW = 0, INPUT = 0, OUTPUT = 1, INPUT_PULLUP = 2;
unsigned long millis();
void pinMode(int, int);
int digitalRead(int);
void analogWrite(int, int);
template<class T> T constrain(T value, T low, T high) {
    return value < low ? low : value > high ? high : value;
}
struct SerialType {
    void println(const char*) {}
    template<class... T> void printf(const char*, T...) {}
};
extern SerialType Serial;
`,
      "Wire.h": "#pragma once\n",
      "driver/i2s.h": "#pragma once\nusing i2s_port_t = int;\nconstexpr int I2S_NUM_0 = 0;\n",
      "driver/adc.h": `#pragma once
using esp_err_t = int;
constexpr int ESP_OK = 0, ADC_WIDTH_BIT_12 = 0, ADC1_CHANNEL_3 = 3, ADC_ATTEN_DB_11 = 0, ADC_UNIT_1 = 0;
int adc1_config_width(int);
int adc1_config_channel_atten(int, int);
int adc1_get_raw(int);
`,
      "esp_adc_cal.h": `#pragma once
#include <cstdint>
struct esp_adc_cal_characteristics_t {};
using esp_adc_cal_value_t = int;
constexpr int ESP_ADC_CAL_VAL_DEFAULT_VREF = 0;
int esp_adc_cal_characterize(int, int, int, int, esp_adc_cal_characteristics_t*);
uint32_t esp_adc_cal_raw_to_voltage(uint32_t, const esp_adc_cal_characteristics_t*);
`,
      "Preferences.h": `#pragma once
#include <cstdint>
#include <cstddef>
#ifdef CONTROL_SETTINGS_TEST
#include <map>
#include <string>
#endif
class Preferences {
public:
    bool begin(const char*, bool) { return true; }
#ifdef CONTROL_SETTINGS_TEST
    static std::map<std::string, uint32_t>& values() {
        static std::map<std::string, uint32_t> stored;
        return stored;
    }
    bool isKey(const char* key) { return values().count(key) != 0; }
    uint32_t getUInt(const char* key, uint32_t fallback) {
        return isKey(key) ? values()[key] : fallback;
    }
    size_t putUInt(const char* key, uint32_t value) {
        values()[key] = value;
        return sizeof(uint32_t);
    }
#else
    bool isKey(const char*) { return false; }
    uint32_t getUInt(const char*, uint32_t fallback) { return fallback; }
    size_t putUInt(const char*, uint32_t) { return sizeof(uint32_t); }
#endif
};
`
    };
    for (const [name, content] of Object.entries(headers)) {
      const file = path.join(dir, name);
      fs.mkdirSync(path.dirname(file), { recursive: true });
      fs.writeFileSync(file, content);
    }
    for (const [source, implementation] of [
      ["battery_warnings.cpp", "HardwareControls.cpp"],
      ["talk_groups.cpp", "HardwareControls.cpp"],
      ["battery_sounds.cpp", "SoundEffects.cpp"]
    ]) {
      const exe = path.join(dir, `${source}.exe`);
      const defines = source === "talk_groups.cpp" ? ["-DCONTROL_SETTINGS_TEST"] : [];
      const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
        ...defines, "-I", dir, "-I", root, path.join(root, implementation),
        path.join(__dirname, source), "-o", exe], { encoding: "utf8" });
      assert.equal(build.status, 0, build.stderr || build.error?.message);
      const run = spawnSync(exe, [], { encoding: "utf8" });
      assert.equal(run.status, 0, run.stderr || run.error?.message);
    }
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
