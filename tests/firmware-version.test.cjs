const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

test("release versions are validated and compared numerically", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-version-test-"));
  try {
    const exe = path.join(dir, "firmware-version.exe");
    const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
      path.join(__dirname, "firmware_version.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("startup updater handles network, version and download outcomes", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-update-test-"));
  try {
    for (const header of ["Arduino.h", "Wire.h", "List.hpp", "HTTPClient.h",
      "NetworkClientSecure.h", "Update.h", "WiFi.h", "esp_ota_ops.h", "esp_wifi.h"]) {
      fs.writeFileSync(path.join(dir, header), "#pragma once\n");
    }
    fs.mkdirSync(path.join(dir, "driver"));
    fs.writeFileSync(path.join(dir, "driver", "i2s.h"),
      "#pragma once\nusing i2s_port_t = int;\nconstexpr int I2S_NUM_0 = 0;\n");
    fs.mkdirSync(path.join(dir, "freertos"));
    for (const header of ["FreeRTOS.h", "semphr.h", "task.h"]) {
      fs.writeFileSync(path.join(dir, "freertos", header), "#pragma once\n");
    }
    for (const version of ["local", "release", "both", "invalid", "unversioned"]) {
      if (version === "local" || version === "both") fs.writeFileSync(path.join(dir, "LocalConfig.h"),
        '#define LOCAL_FIRMWARE_VERSION "release-v1.0.4"\n');
      else if (fs.existsSync(path.join(dir, "LocalConfig.h"))) fs.unlinkSync(path.join(dir, "LocalConfig.h"));
      if (version !== "local") fs.writeFileSync(path.join(dir, "FirmwareBuildVersion.h"),
        `#define FIRMWARE_VERSION "${version === "release" || version === "both" ? "release-v1.2.3" : "invalid"}"\n`);
      if (version === "unversioned") fs.unlinkSync(path.join(dir, "FirmwareBuildVersion.h"));
      const exe = path.join(dir, `firmware-update-${version}.exe`);
      const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror", "-pthread",
        ...(["invalid", "unversioned"].includes(version) ? ["-DTEST_INVALID_VERSION"] : []),
        "-I", dir, path.join(__dirname, "firmware_update.cpp"), "-o", exe], { encoding: "utf8" });
      assert.equal(build.status, 0, build.stderr || build.error?.message);
      const run = spawnSync(exe, [], { encoding: "utf8" });
      assert.equal(run.status, 0, run.stderr || run.error?.message);
    }
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
