const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const zlib = require("node:zlib");
const { spawnSync } = require("node:child_process");

test("compressed dashboard matches the complete source and fits the transfer budget", () => {
  const root = path.resolve(__dirname, "..");
  const source = fs.readFileSync(path.join(root, "DashboardPage.h"), "utf8").replace(/\r\n/g, "\n");
  const page = Buffer.from(source.match(/R"HTML\(([\s\S]*?)\)HTML"/)[1], "utf8");
  const header = fs.readFileSync(path.join(root, "DashboardPageCompressed.h"), "utf8");
  const bytes = header.match(/DASHBOARD_PAGE_GZIP\[\] = \{([\s\S]*?)\};/)[1];
  const compressed = Buffer.from([...bytes.matchAll(/0x([0-9a-f]{2})/g)].map(match => parseInt(match[1], 16)));
  assert.deepEqual(zlib.gunzipSync(compressed), page);
  // The talk-group controls add to the existing page; keep a bounded transfer size.
  assert.ok(compressed.length <= 6000, `compressed page exceeds transfer budget: ${compressed.length} bytes`);
  let hash = 2166136261;
  for (const byte of page) hash = Math.imul(hash ^ byte, 16777619) >>> 0;
  assert.equal(parseInt(header.match(/DASHBOARD_PAGE_HASH = 0x([0-9a-f]+)/)[1], 16), hash);
});

test("gzip negotiation handles supported, rejected and malformed encodings", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-encoding-test-"));
  try {
    const exe = path.join(dir, "encoding-test.exe");
    const build = spawnSync("g++", ["-std=c++11", path.join(__dirname, "dashboard_encoding.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("HTTP page handler serves gzip or the complete uncompressed fallback", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-http-test-"));
  try {
    const source = fs.readFileSync(path.join(__dirname, "..", "WebDashboard.cpp"), "utf8");
    const start = source.indexOf("esp_err_t WebDashboard::servePage(httpd_req_t* request)");
    const end = source.indexOf("esp_err_t WebDashboard::redirectToPortal(", start);
    assert.ok(start >= 0 && end > start, "dashboard page handler not found");
    fs.writeFileSync(path.join(dir, "dashboard_serve_page.inc"), source.slice(start, end));
    const exe = path.join(dir, "http-test.exe");
    const build = spawnSync("g++", ["-std=c++11", "-I", dir, path.join(__dirname, "dashboard_http.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test("talk-group controls and topology status serialize correctly", () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "intercom-group-http-"));
  try {
    const source = fs.readFileSync(path.join(__dirname, "..", "WebDashboard.cpp"), "utf8");
    const start = source.indexOf("esp_err_t WebDashboard::serveTalkGroup(httpd_req_t* request)");
    const end = source.indexOf("esp_err_t WebDashboard::serveVolume(", start);
    assert.ok(start >= 0 && end > start);
    fs.writeFileSync(path.join(dir, "talk_group_http.inc"), source.slice(start, end));
    const topologyStart = source.indexOf("esp_err_t WebDashboard::serveTopology(httpd_req_t* request)");
    assert.ok(topologyStart >= 0);
    fs.writeFileSync(path.join(dir, "topology_http.inc"), source.slice(topologyStart));
    const exe = path.join(dir, "group-http.exe");
    const build = spawnSync("g++", ["-std=c++11", "-Wall", "-Wextra", "-Werror",
      "-I", dir, path.join(__dirname, "talk_group_http.cpp"), "-o", exe], { encoding: "utf8" });
    assert.equal(build.status, 0, build.stderr || build.error?.message);
    const run = spawnSync(exe, [], { encoding: "utf8" });
    assert.equal(run.status, 0, run.stderr || run.error?.message);
    const topology = JSON.parse(run.stdout);
    assert.equal(topology.nodes[0].talkGroup, 3);
    assert.equal(topology.nodes[1].talkGroup, null);
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
