const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

test("local provisioning persists through a release and reports storage errors", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-settings-"));
  const root = path.resolve(__dirname, "..");
  try {
    fs.writeFileSync(path.join(dir, "Arduino.h"), `#pragma once
struct SerialType { void println(const char*) {} };
extern SerialType Serial;
`);
    fs.writeFileSync(path.join(dir, "Preferences.h"), `#pragma once
#include <cstddef>
class Preferences {
public:
    bool begin(const char*, bool);
    void end();
    bool isKey(const char*);
    size_t getString(const char*, char*, size_t);
    size_t putString(const char*, const char*);
};
`);
    const objects = [];
    for (const [name, localConfig, release] of [
      ["LocalSettings", '#define LOCAL_DASHBOARD_AP_PASSWORD "local-password"\n', false],
      ["ReleaseSettings", '#define LOCAL_DASHBOARD_AP_PASSWORD "must-not-be-used"\n', true],
      ["InvalidSettings", '#define LOCAL_DASHBOARD_AP_PASSWORD "bad"\n', false]
    ]) {
      const include = path.join(dir, name);
      fs.mkdirSync(include);
      fs.writeFileSync(path.join(include, "LocalConfig.h"), localConfig);
      if (release) fs.writeFileSync(path.join(include, "FirmwareBuildVersion.h"),
        '#define FIRMWARE_VERSION "release-v1.2.3"\n');
      const object = path.join(dir, `${name}.o`);
      const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
        "-I", include, "-I", dir, `-DDeviceSettings=${name}`, "-c",
        path.join(root, "DeviceSettings.cpp"), "-o", object], { encoding: "utf8" });
      assert.equal(build.status, 0, build.stderr || build.error?.message);
      objects.push(object);
    }
    const exe = path.join(dir, "settings.exe");
    const link = spawnSync("g++", ["-std=c++11", "-I", dir,
      path.join(__dirname, "device_settings.cpp"), ...objects, "-o", exe], { encoding: "utf8" });
    assert.equal(link.status, 0, link.stderr || link.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
