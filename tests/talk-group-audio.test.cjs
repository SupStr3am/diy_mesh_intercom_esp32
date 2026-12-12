const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

test("talk-group playback switches without replaying queued or concealed audio", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-group-audio-"));
  const root = path.resolve(__dirname, "..");
  try {
    const headers = {
      "Arduino.h": `#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
unsigned long millis();
struct SerialType { template<class... T> void printf(const char*, T...) {} };
extern SerialType Serial;`,
      "Wire.h": "#pragma once\n",
      "driver/i2s.h": "#pragma once\nusing i2s_port_t = int;\nconstexpr int I2S_NUM_0 = 0;\n"
    };
    for (const [name, content] of Object.entries(headers)) {
      const file = path.join(dir, name);
      fs.mkdirSync(path.dirname(file), { recursive: true });
      fs.writeFileSync(file, content);
    }
    const source = fs.readFileSync(path.join(root, "AudioManager.cpp"), "utf8");
    const start = source.indexOf("void AudioManager::processRxAudio()");
    assert.ok(start >= 0);
    fs.writeFileSync(path.join(dir, "audio_rx.inc"), source.slice(start));
    const exe = path.join(dir, "audio.exe");
    const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
      "-I", dir, "-I", root, path.join(__dirname, "talk_group_audio.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
