const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

function runExpanderCases(cases) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-expander-test-"));
  try {
    fs.writeFileSync(path.join(dir, "Arduino.h"), "#pragma once\n#include <cstdint>\n#include <cstddef>\n");
    fs.writeFileSync(path.join(dir, "Wire.h"), "#pragma once\n");
    fs.writeFileSync(path.join(dir, "List.hpp"), "#pragma once\n");
    fs.mkdirSync(path.join(dir, "driver"));
    fs.writeFileSync(path.join(dir, "driver", "i2s.h"),
      "#pragma once\nusing i2s_port_t = int;\nconstexpr int I2S_NUM_0 = 0;\n");
    const root = path.resolve(__dirname, "..");
    const source = fs.readFileSync(path.join(root, "AudioManager.cpp"), "utf8");
    const start = source.indexOf("void AudioManager::processTxAudio()");
    const end = source.indexOf("void AudioManager::processRxAudio()", start);
    assert.ok(start >= 0 && end > start, "audio transmit handler not found");
    fs.writeFileSync(path.join(dir, "mic_expander_tx.inc"), source.slice(start, end));
    for (const [name, defines] of cases) {
      const exe = path.join(dir, name + defines.join("") + ".exe");
      const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror", ...defines,
        "-I", dir, path.join(root, "MicExpander.cpp"),
        path.join(__dirname, name), "-o", exe], { encoding: "utf8" });
      assert.equal(build.status, 0, build.stderr || build.error?.message);
      const run = spawnSync(exe, [], { encoding: "utf8" });
      assert.equal(run.status, 0, run.stderr || run.error?.message);
    }
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

test("transmitted audio carries the active talk group", () => {
  runExpanderCases([["mic_expander_tx.cpp", ["-DTX_SILENCE_SUPPRESSION_ENABLED=1"]]]);
});

test("microphone expander and transmit integration", () => {
  runExpanderCases([["mic_expander.cpp", []],
    ["mic_expander_tx.cpp", ["-DTX_SILENCE_SUPPRESSION_ENABLED=0"]],
    ["mic_expander_tx.cpp", ["-DTX_SILENCE_SUPPRESSION_ENABLED=1"]]]);
});
