// Builds tools/dashboard-preview.html: the real dashboard page with mocked /api responses.
// Usage: node tools/preview-dashboard.cjs [scenario]   (scenarios: two-groups, full, chain, stale)
const fs = require("node:fs");
const path = require("node:path");

const root = path.resolve(__dirname, "..");
const source = fs.readFileSync(path.join(root, "DashboardPage.h"), "utf8").replace(/\r\n/g, "\n");
const match = source.match(/R"HTML\(([\s\S]*?)\)HTML"/);
if (!match) throw new Error("Dashboard HTML raw string not found");

const mac = n => (n === 0 ? "AA:00:00:00:00:00" : `AA:00:00:00:00:${n.toString(16).toUpperCase().padStart(2, "0")}`);
const scenarios = {
  // Two fully connected groups with a single link between them; this device is in group A.
  "two-groups": { n: 10, edges: [...clique([0, 1, 2, 3, 4]), ...clique([5, 6, 7, 8, 9]), [4, 5]] },
  full: { n: 8, edges: clique([0, 1, 2, 3, 4, 5, 6, 7]) },
  chain: { n: 6, edges: [[0, 1], [1, 2], [2, 3], [3, 4], [4, 5]] },
  // Node 6 has no links at all and must show as stale.
  stale: { n: 7, edges: [[0, 1], [0, 2], [1, 2], [2, 3], [3, 4], [4, 5]] }
};
function clique(ids) {
  const out = [];
  for (let i = 0; i < ids.length; i++) for (let j = i + 1; j < ids.length; j++) out.push([ids[i], ids[j]]);
  return out;
}

const name = process.argv[2] || "two-groups";
const scenario = scenarios[name];
if (!scenario) throw new Error("Unknown scenario " + name + "; use " + Object.keys(scenarios).join(", "));

const nodes = [];
for (let i = 1; i < scenario.n; i++) {
  const neighbors = [];
  let direct = false;
  for (const [a, b] of scenario.edges) {
    if (a === i) neighbors.push(b);
    if (b === i) neighbors.push(a);
  }
  direct = neighbors.includes(0);
  nodes.push({ mac: mac(i), age: 3 + i, direct, neighbors: neighbors.map(mac) });
}
const topology = { incomplete: false, staleAfter: 30, nodes };
const status = {
  talkGroup: 1, output: 25, mic: 20, minVolume: 1, maxVolume: 50, muted: false, battery: 80,
  mac: mac(0), channel: 1, uptime: 3600, firmware: "preview",
  heapFree: 100000, heapLargest: 60000, heapMinFree: 80000, txStackFree: 1000, rxStackFree: 1000,
  peers: scenario.n - 1, decoderFailures: 0
};

const mock = `<script>
const realFetch=window.fetch;
window.fetch=async(url,opts)=>{
 const body=url==="/api/topology"?${JSON.stringify(topology)}:url==="/api/status"?${JSON.stringify(status)}:{};
 return new Response(JSON.stringify(body),{status:200,headers:{"Content-Type":"application/json"}});
};
document.addEventListener("DOMContentLoaded",()=>{const t=document.getElementById("networkViewTab");if(location.hash==="#network"){t.checked=true;t.dispatchEvent(new Event("change"))}});
</script>`;
const html = match[1].replace("<script>", mock + "\n<script>");
const out = path.join(__dirname, "dashboard-preview.html");
fs.writeFileSync(out, html);
console.log(`Scenario "${name}" written to ${out}`);
