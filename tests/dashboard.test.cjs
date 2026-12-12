const { test } = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

class Element {
  constructor() {
    this.children = [];
    this.hidden = false;
    this.value = "";
    this.listeners = {};
    this.style = {};
  }
  append(...children) { this.children.push(...children); }
  replaceChildren(...children) { this.children = children; }
  setAttribute(name, value) { this[name] = value; }
  addEventListener(name, callback) { this.listeners[name] = callback; }
}

function text(element) {
  return [element.textContent || "", ...element.children.map(text)].join(" ");
}

async function dashboard() {
  const elements = new Map();
  const get = id => {
    if (!elements.has(id)) elements.set(id, new Element());
    return elements.get(id);
  };
  const local = {
    mac: "AA:00:00:00:00:01", channel: 1, output: 12, mic: 18,
    minVolume: 1, maxVolume: 50, muted: false, battery: 83, uptime: 42, talkGroup: 1
  };
  const remote = {
    mac: "AA:00:00:00:00:02", direct: true, neighbors: ["AA:00:00:00:00:03"],
    age: 5, output: 21, mic: 22, muted: true, battery: -1, talkGroup: 3
  };
  let now = 0, failStatus = false, failTopology = false, failGroup = false;
  const requests = [];
  const topology = { incomplete: false, staleAfter: 30, nodes: [remote] };
  const context = vm.createContext({
    document: {
      getElementById: get, createElement: () => new Element(),
      createElementNS: () => new Element(), activeElement: null
    },
    fetch: async (url, options) => {
      if (url === "/api/talk-group") {
        requests.push(options.body);
        return { ok: !failGroup };
      }
      if ((url === "/api/status" && failStatus) || (url === "/api/topology" && failTopology)) throw Error("offline");
      return { ok: true, json: async () => url === "/api/status" ? local : topology };
    },
    performance: { now: () => now },
    setTimeout: () => {}, setInterval: () => {}
  });
  const page = fs.readFileSync(path.join(__dirname, "..", "DashboardPage.h"), "utf8");
  vm.runInContext(page.match(/<script>([\s\S]*?)<\/script>/)[1], context);
  await vm.runInContext("Promise.all([refresh(), refreshTopology()])", context);
  return {
    get, local, topology, context, requests,
    failGroup() { failGroup = true; },
    showNetwork() { get("networkViewTab").checked = true; get("networkViewTab").listeners.change(); },
    advance(ms) { now += ms; vm.runInContext("renderNetwork()", context); },
    async failUpdates() {
      failStatus = true; failTopology = true;
      await vm.runInContext("Promise.all([refresh(), refreshTopology()])", context);
    }
  };
}

test("talk-group buttons reflect status and report failed updates", async () => {
  const d = await dashboard();
  assert.equal(d.get("group1")["aria-pressed"], "true");
  await d.get("group2").listeners.click();
  assert.deepEqual(d.requests, ["group=2"]);
  assert.equal(d.get("group2")["aria-pressed"], "true");
  d.failGroup();
  await d.get("group3").listeners.click();
  assert.equal(d.get("groupStatus").textContent, "Update failed");
  assert.equal(d.get("group2")["aria-pressed"], "true");
  d.local.talkGroup = 3;
  await vm.runInContext("refresh()", d.context);
  assert.equal(d.get("group3")["aria-pressed"], "true");
});

test("local diagnostics show byte values and missing data without inventing zeroes", async () => {
  const d = await dashboard();
  assert.equal(d.get("heapFree").textContent, "--");
  assert.equal(d.get("decoderFailures").textContent, "--");
  Object.assign(d.local, {
    firmware: "release-v1.2.3", heapFree: 100000, heapLargest: 30000,
    heapMinFree: 80000, txStackFree: 2048, rxStackFree: 4096,
    peers: 4, decoderFailures: 0
  });
  await vm.runInContext("refresh()", d.context);
  assert.equal(d.get("firmware").textContent, "release-v1.2.3");
  assert.equal(d.get("heapFree").textContent, "100000 B");
  assert.equal(d.get("heapLargest").textContent, "30000 B");
  assert.equal(d.get("heapMinFree").textContent, "80000 B");
  assert.equal(d.get("txStackFree").textContent, "2048 B");
  assert.equal(d.get("rxStackFree").textContent, "4096 B");
  assert.equal(d.get("peers").textContent, "4");
  assert.equal(d.get("decoderFailures").textContent, "0");
});

test("network switch shows read-only local, remote and discovered-neighbor cards", async () => {
  const d = await dashboard();
  d.showNetwork();
  assert.equal(d.get("localView").hidden, true);
  assert.equal(d.get("networkView").hidden, false);
  const cards = d.get("networkGrid").children;
  assert.equal(cards.length, 3);
  assert.match(text(cards[0]), /THIS DEVICE.*AA:00:00:00:00:01.*83%.*12.*18.*Live/);
  assert.match(text(cards[1]), /AA:00:00:00:00:02.*Updated 5s ago.*--.*21.*22.*Muted/);
  assert.match(text(cards[2]), /AA:00:00:00:00:03.*Status unavailable/);
  assert.equal(cards.some(card => card.children.some(child => child.listeners.change)), false);
  assert.ok(d.get("map").children.length > 0);
  d.get("networkViewTab").checked = false;
  d.get("localViewTab").listeners.change();
  assert.equal(d.get("localView").hidden, false);
  assert.equal(d.get("networkView").hidden, true);
  assert.ok(d.get("map").children.length > 0);
});

test("network cards display volume bars, mute colors and a shared heading", async () => {
  const d = await dashboard();
  d.showNetwork();
  const [local, remote, unknown] = d.get("networkGrid").children;
  assert.equal(local.children[0].className, "node-heading");
  assert.match(text(local.children[0]), /THIS DEVICE.*AA:00:00:00:00:01/);
  assert.match(text(remote.children[0]), /MESH NODE.*AA:00:00:00:00:02/);
  const volumeFill = (card, rowIndex) => card.children[rowIndex].children[1].children[0].children[0];
  assert.equal(volumeFill(local, 3).style.width, "24%");
  assert.equal(volumeFill(local, 4).style.width, "36%");
  assert.equal(volumeFill(remote, 3).style.width, "42%");
  assert.equal(volumeFill(remote, 4).style.width, "44%");
  assert.equal(volumeFill(unknown, 3).style.width, undefined);
  assert.equal(local.children[5].children[1].className, "reading green");
  assert.equal(remote.children[5].children[1].className, "reading red");
  assert.equal(unknown.children[5].children[1].className, "reading");
  assert.equal(local.children[6].children[1].textContent, "1");
  assert.equal(remote.children[6].children[1].textContent, "3");
  assert.equal(unknown.children[6].children[1].textContent, "--");
  d.topology.nodes[0].talkGroup = 2;
  d.advance(0);
  assert.equal(d.get("networkGrid").children[1].children[6].children[1].textContent, "2");
});

test("stale, incomplete and failed updates are visible without hiding last values", async () => {
  const d = await dashboard();
  d.topology.incomplete = true;
  d.showNetwork();
  d.advance(25000);
  assert.match(text(d.get("networkGrid").children[1]), /Stale; last update 30s ago/);
  assert.match(d.get("networkNote").textContent, /Some devices may be missing/);
  await d.failUpdates();
  assert.match(text(d.get("networkGrid").children[0]), /Local status unavailable/);
  assert.match(text(d.get("networkGrid").children[1]), /Updates unavailable; last update 30s ago.*21.*22.*Muted/);
  assert.match(d.get("networkNote").textContent, /Network updates unavailable/);
  assert.match(d.get("mapNote").textContent, /Topology unavailable/);
});
