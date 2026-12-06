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
    for (const header of ["Arduino.h", "HTTPClient.h", "NetworkClientSecure.h",
      "Update.h", "WiFi.h", "esp_ota_ops.h", "esp_wifi.h"]) {
      fs.writeFileSync(path.join(dir, header), "#pragma once\n");
    }
    const exe = path.join(dir, "firmware-update.exe");
    const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
      "-I", dir, path.join(__dirname, "firmware_update.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
