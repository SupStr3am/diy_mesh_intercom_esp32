const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { spawnSync } = require("node:child_process");

function withMeshBinary(runTests) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-mesh-test-"));
  const headers = {
    "Arduino.h": `#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
void beforeCritical();
#define portENTER_CRITICAL(m) (beforeCritical(), (void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
unsigned long millis();
struct SerialType { int prints = 0; void println(const char*) {} template<class... T> void printf(const char*, T...) { ++prints; } };
extern SerialType Serial;`,
    "Wire.h": "#pragma once",
    "driver/i2s.h": "#pragma once\nusing i2s_port_t = int;\nconstexpr int I2S_NUM_0 = 0;",
    "PCMFlowOpus.h": "#pragma once\nclass OpusDecoder {};",
    "List.hpp": `#pragma once
#include <vector>
template<class T> class List {
    std::vector<T> values;
public:
    int getSize() const { return static_cast<int>(values.size()); }
    T get(int i) const { return values.at(i); }
    void add(T v) { values.push_back(v); }
    void remove(int i) { values.erase(values.begin() + i); }
};`,
    "esp_now.h": `#pragma once
#include <cstdint>
#include <cstddef>
using esp_err_t = int;
constexpr int ESP_OK = 0;
struct esp_now_recv_info_t { const uint8_t* src_addr; };
using esp_now_recv_cb_t = void (*)(const esp_now_recv_info_t*, const uint8_t*, int);
struct esp_now_peer_info_t { uint8_t peer_addr[6]; int channel; bool encrypt; };
esp_err_t esp_now_init();
esp_err_t esp_now_deinit();
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*);
esp_err_t esp_now_del_peer(const uint8_t*);
esp_err_t esp_now_send(const uint8_t*, const uint8_t*, size_t);
using wifi_phy_mode_t = int;
using wifi_phy_rate_t = int;
constexpr wifi_phy_mode_t WIFI_PHY_MODE_11G = 3;
constexpr wifi_phy_rate_t WIFI_PHY_RATE_12M = 0x0B;
struct esp_now_rate_config_t { wifi_phy_mode_t phymode; wifi_phy_rate_t rate; bool ersu; bool dcm; };
esp_err_t esp_now_set_peer_rate_config(const uint8_t*, esp_now_rate_config_t*);`,
    "WiFi.h": "#pragma once\nconstexpr int WIFI_STA = 1;\nstruct WiFiType { bool mode(int) { return true; } };\nextern WiFiType WiFi;",
    "esp_wifi.h": "#pragma once\n#include <esp_now.h>\nconstexpr int WIFI_IF_STA = 0;\nesp_err_t esp_wifi_get_mac(int, uint8_t*);"
  };
  try {
    for (const [name, content] of Object.entries(headers)) {
      const file = path.join(dir, name);
      fs.mkdirSync(path.dirname(file), { recursive: true });
      fs.writeFileSync(file, content);
    }
    const root = path.resolve(__dirname, "..");
    const exe = path.join(dir, "mesh-status.exe");
    const build = spawnSync("g++", ["-std=c++11", "-I", dir, "-I", root,
      path.join(__dirname, "mesh_status.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    runTests(exe);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

test("talk-group frames relay independently of group and validate at destination", () => {
  withMeshBinary(exe => {
    const result = spawnSync(exe, ["talk-group"], { encoding: "utf8" });
    assert.equal(result.status, 0, result.stderr || result.error?.message);
  });
});

test("LSA status, forwarding, sequence recovery and incomplete discovery", () => {
  withMeshBinary(exe => {
    for (const mode of ["neighbor", "jitter"]) {
      const result = spawnSync(exe, [mode], { encoding: "utf8" });
      assert.equal(result.status, 0, `${mode}: ${result.stderr || result.error?.message}`);
    }
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
    const overflow = spawnSync(exe, ["overflow"], { encoding: "utf8" });
    assert.equal(overflow.status, 0, overflow.stderr || overflow.error?.message);
    const routes = spawnSync(exe, ["routes"], { encoding: "utf8" });
    assert.equal(routes.status, 0, routes.stderr || routes.error?.message);
    const discovery = spawnSync(exe, ["discovery"], { encoding: "utf8" });
    assert.equal(discovery.status, 0, discovery.stderr || discovery.error?.message);
    const join = spawnSync(exe, ["join"], { encoding: "utf8" });
    assert.equal(join.status, 0, join.stderr || join.error?.message);
    for (const mode of ["callback-failure", "broadcast-failure"]) {
      const init = spawnSync(exe, [mode], { encoding: "utf8" });
      assert.equal(init.status, 0, init.stderr || init.error?.message);
    }
  });
});
