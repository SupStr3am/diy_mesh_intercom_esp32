#ifndef DASHBOARDPAGE_H
#define DASHBOARDPAGE_H

static const char DASHBOARD_PAGE[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#111214">
<title>Intercom | Device status</title>
<style>
:root{color-scheme:dark;font-family:system-ui,-apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif}
*{box-sizing:border-box}
body{margin:0;background:#111214;color:#f5f5f5}
main{max-width:620px;margin:auto;padding:28px 20px 48px}
header{display:flex;justify-content:space-between;align-items:flex-start;gap:12px;margin-bottom:28px}
.eyebrow{font-size:.72rem;letter-spacing:.16em;font-weight:700;color:#9aa0a6;text-transform:uppercase}
h1{font-size:clamp(1.7rem,7vw,2.4rem);letter-spacing:-.04em;margin:8px 0 5px}
.sub,.note{color:#a7a9ae;font-size:.86rem;line-height:1.5}
.badge{white-space:nowrap;background:#25282a;color:#c5c7c9;border:1px solid #383b3e;padding:8px 11px;border-radius:20px;font-size:.75rem}
.badge.live{color:#9fe5ba}.badge.offline{color:#ffb1a6}
.dot{display:inline-block;width:7px;height:7px;border-radius:50%;background:currentColor;margin-right:6px}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
.card{background:#1d1f22;border:1px solid #303236;border-radius:18px;padding:20px;min-width:0}
.wide{grid-column:1/-1}
.label{color:#a7a9ae;font-size:.8rem;font-weight:600}
.value{font-size:2rem;font-weight:700;letter-spacing:-.04em;margin:14px 0 4px}
.small-value{font-size:1.2rem;overflow-wrap:anywhere;letter-spacing:0}
.unit{font-size:.85rem;font-weight:500;letter-spacing:0;color:#a7a9ae}
.volume-slider{display:block;width:100%;margin:16px 0 0;accent-color:#9fe5ba;cursor:pointer}
.volume-status{min-height:1.5em;margin-top:8px}
.row{display:flex;justify-content:space-between;gap:16px;align-items:center}
.row+.row{border-top:1px solid #303236;margin-top:16px;padding-top:16px}
.reading{font-size:.95rem;font-weight:600;text-align:right;overflow-wrap:anywhere}
.green{color:#9fe5ba}.red{color:#ffb1a6}
.map-scroll{overflow:auto;margin:14px -8px 0}
.map-scroll svg{display:block;width:100%;min-width:540px}
.link{stroke:#65716c;stroke-width:2}.link.remote{stroke:#505257;stroke-dasharray:5 4}
.node{fill:#292c2f;stroke:#63676b;stroke-width:1.5}.node.self{fill:#24362d;stroke:#9fe5ba}
.node-label{fill:#e2e4e6;font:600 11px system-ui,sans-serif;text-anchor:middle}
.node-kind{fill:#9aa0a6;font:10px system-ui,sans-serif;text-anchor:middle}
footer{color:#85898e;font-size:.75rem;line-height:1.6;margin-top:24px}
@media(max-width:340px){.grid{grid-template-columns:1fr}.wide{grid-column:auto}.card{padding:16px}}
</style>
</head>
<body><main>
<header><div><div class="eyebrow">DIY intercom</div><h1>Device status</h1>
<div class="sub">Local device controls &amp; status</div></div>
<div id="connection" class="badge"><span class="dot"></span>Connecting</div></header>
<div class="grid">
<section class="card"><div class="label">Output volume</div><div class="value"><span id="output">--</span> <span class="unit" id="outputMax"></span></div><input id="outputSlider" class="volume-slider" type="range" min="1" max="50" step="1" value="25" aria-label="Output volume"><div class="note volume-status" id="outputStatus" role="status" aria-live="polite"></div></section>
<section class="card"><div class="label">Microphone gain</div><div class="value"><span id="mic">--</span> <span class="unit" id="micMax"></span></div><input id="micSlider" class="volume-slider" type="range" min="1" max="50" step="1" value="25" aria-label="Microphone gain"><div class="note volume-status" id="micStatus" role="status" aria-live="polite"></div></section>
<section class="card"><div class="label">Microphone</div><div id="mute" class="value small-value">--</div><div class="note">Physical mute switch</div></section>
<section class="card"><div class="label">Battery</div><div id="battery" class="value">--</div><div id="batteryAge" class="note">Waiting for reading</div></section>
<section class="card wide"><div class="row"><span class="label">Device MAC</span><span class="reading" id="mac">--</span></div>
<div class="row"><span class="label">Wi-Fi channel</span><span class="reading" id="channel">--</span></div>
<div class="row"><span class="label">Uptime</span><span class="reading" id="uptime">--</span></div></section>
<section class="card wide"><div class="row"><span class="label">Mesh topology</span><span class="reading" id="mapCount">--</span></div>
<div class="map-scroll"><svg id="map" role="img" aria-label="Known mesh nodes and their direct links"></svg></div>
<div class="note" id="mapNote">Loading topology...</div></section>
</div><footer>Battery is the last successful reading, not necessarily live. This network has no internet connection. Four encoder presses turn the dashboard off.</footer>
</main>
<script>
const $=id=>document.getElementById(id);
function duration(seconds){const h=Math.floor(seconds/3600),m=Math.floor(seconds%3600/60),s=seconds%60;return h?h+"h "+m+"m":m?m+"m "+s+"s":s+"s"}
let localMac="";
const lastVolumes={output:null,mic:null};
const ns="http://www.w3.org/2000/svg";
function svgElement(name,attrs){const element=document.createElementNS(ns,name);for(const [key,value] of Object.entries(attrs))element.setAttribute(key,value);return element}
async function submitVolume(kind){
 const slider=$(kind+"Slider"),status=$(kind+"Status"),value=Number(slider.value);
 status.textContent="Saving...";
 try{
  const response=await fetch("/api/volume",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},body:kind+"="+value});
  if(!response.ok)throw new Error("volume");
  lastVolumes[kind]=value;status.textContent="Updated";
 }catch(e){
  status.textContent="Update failed";
  if(lastVolumes[kind]!==null){slider.value=lastVolumes[kind];$(kind).textContent=lastVolumes[kind]}
 }
}
for(const kind of ["output","mic"]){
 const slider=$(kind+"Slider");
 slider.addEventListener("input",()=>{$(kind).textContent=slider.value;$(kind+"Status").textContent=""});
 slider.addEventListener("change",()=>submitVolume(kind));
}
function drawTopology(data){
 if(!localMac)return;
 const ids=new Set([localMac]),edges=new Map();
 for(const node of data.nodes)ids.add(node.mac);
 function link(a,b,local){
  if(a===b)return;
  ids.add(a);ids.add(b);
  const key=[a,b].sort().join("|");
  if(!edges.has(key)||local)edges.set(key,{a,b,local});
 }
 for(const node of data.nodes){
  if(node.direct)link(localMac,node.mac,true);
  for(const neighbor of node.neighbors)if(neighbor!==localMac)link(node.mac,neighbor,false);
 }
 const ordered=[localMac,...[...ids].filter(id=>id!==localMac).sort()];
 const columns=3,width=600,rows=Math.ceil(ordered.length/columns),height=rows*100+20;
 const positions=new Map(ordered.map((id,i)=>[id,{x:100+(i%columns)*200,y:60+Math.floor(i/columns)*100}]));
 const svg=$("map");svg.replaceChildren();svg.setAttribute("viewBox",`0 0 ${width} ${height}`);
 for(const edge of edges.values()){
  const a=positions.get(edge.a),b=positions.get(edge.b);
  svg.append(svgElement("line",{x1:a.x,y1:a.y,x2:b.x,y2:b.y,class:edge.local?"link":"link remote"}));
 }
 for(const id of ordered){
  const p=positions.get(id),self=id===localMac,g=svgElement("g",{});
  g.append(svgElement("ellipse",{cx:p.x,cy:p.y,rx:79,ry:30,class:self?"node self":"node"}));
  const label=svgElement("text",{x:p.x,y:p.y+1,class:"node-label"});label.textContent=id;g.append(label);
  const kind=svgElement("text",{x:p.x,y:p.y+17,class:"node-kind"});kind.textContent=self?"THIS DEVICE":"MESH NODE";g.append(kind);svg.append(g);
 }
 $("mapCount").textContent=ordered.length+" "+(ordered.length===1?"node":"nodes");
 $("mapNote").textContent="Solid: direct to this device. Dashed: last reported links between other nodes. Scroll sideways to view.";
}
async function refreshTopology(){
 try{const response=await fetch("/api/topology",{cache:"no-store"});if(!response.ok)throw new Error("topology");drawTopology(await response.json())}
 catch(e){$("mapNote").textContent="Topology unavailable; showing last known map."}
 setTimeout(refreshTopology,5000);
}
async function refresh(){
 try{
  const response=await fetch("/api/status",{cache:"no-store"});
  if(!response.ok)throw new Error("status");
  const d=await response.json();
  $("outputMax").textContent="/ "+d.maxVolume; $("micMax").textContent="/ "+d.maxVolume;
  for(const kind of ["output","mic"]){
   const slider=$(kind+"Slider");
   slider.min=d.minVolume; slider.max=d.maxVolume;
   lastVolumes[kind]=d[kind];
   if(document.activeElement!==slider)slider.value=d[kind];
   $(kind).textContent=slider.value;
  }
  $("mute").textContent=d.muted?"Muted":"Live"; $("mute").className="value small-value "+(d.muted?"red":"green");
  $("battery").textContent=d.battery<0?"--":d.battery+"%";
  $("batteryAge").textContent=d.battery<0?"Reading unavailable":"Last read "+duration(d.batteryAge)+" ago";
  $("mac").textContent=d.mac; localMac=d.mac; $("channel").textContent=d.channel; $("uptime").textContent=duration(d.uptime);
  $("connection").className="badge live"; $("connection").innerHTML='<span class="dot"></span>Live';
 }catch(e){$("connection").className="badge offline";$("connection").innerHTML='<span class="dot"></span>Disconnected'}
 setTimeout(refresh,2000);
}
refresh();
refreshTopology();
</script></body></html>)HTML";

#endif
