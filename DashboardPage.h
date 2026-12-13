#ifndef DASHBOARDPAGE_H
#define DASHBOARDPAGE_H

static constexpr char DASHBOARD_PAGE[] = R"HTML(<!doctype html>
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
[hidden]{display:none!important}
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
.group-buttons{display:flex;gap:8px;margin-top:14px}
.group-buttons button{flex:1;padding:10px;border:1px solid #63676b;border-radius:12px;background:#25282a;color:#f5f5f5;font:inherit;cursor:pointer}
.group-buttons button[aria-pressed="true"]{background:#405e4c;border-color:#9fe5ba}
.group-buttons button:focus-visible{outline:2px solid #9fe5ba;outline-offset:2px}
.row{display:flex;justify-content:space-between;gap:16px;align-items:center}
.row+.row{border-top:1px solid #303236;margin-top:16px;padding-top:16px}
.reading{font-size:.95rem;font-weight:600;text-align:right;overflow-wrap:anywhere}
.green{color:#9fe5ba}.red{color:#ffb1a6}
.header-actions{display:flex;flex-direction:column;align-items:flex-end;gap:12px}
.view-switch{position:relative;display:grid;grid-template-columns:repeat(2,1fr);padding:3px;background:#25282a;border:1px solid #383b3e;border-radius:20px;font-size:.75rem;font-weight:600}
.view-switch input{position:absolute;opacity:0;width:1px;height:1px}
.view-switch label{position:relative;z-index:1;min-width:72px;padding:7px 10px;text-align:center;color:#a7a9ae;cursor:pointer}
.view-switch input:checked+label{color:#f5f5f5}
.view-switch input:focus-visible+label{outline:2px solid #9fe5ba;outline-offset:-2px;border-radius:16px}
.switch-indicator{position:absolute;top:3px;bottom:3px;left:3px;width:calc(50% - 3px);border-radius:16px;background:#405e4c;transition:transform .2s}
#networkViewTab:checked~.switch-indicator{transform:translateX(100%)}
.network-grid{grid-template-columns:repeat(auto-fit,minmax(min(100%,240px),1fr));margin-bottom:12px}
#localView{margin-bottom:12px}
.node-card .row+.row{margin-top:10px;padding-top:10px}
.node-card .reading{font-size:.85rem}
.node-heading{display:flex;justify-content:space-between;align-items:center;gap:6px;margin-bottom:14px}
.node-heading .label{font-size:.68rem;white-space:nowrap}
.node-card .node-mac{font-size:.72rem;white-space:nowrap}
.node-card .node-status{margin-bottom:14px}
.volume-reading{display:flex;align-items:center;justify-content:flex-end;gap:8px}
.volume-meter{width:60px;height:6px;overflow:hidden;border-radius:4px;background:#383b3e}
.volume-fill{display:block;width:0;height:100%;background:#9fe5ba;border-radius:inherit}
.network-note{margin:0 0 12px}
.map-scroll{overflow:auto;margin:14px -8px 0}
.map-scroll svg{display:block;width:100%;min-width:480px}
.link{stroke:#6b6f75;stroke-width:1.8;opacity:.75}.link.local{stroke:#9fe5ba;stroke-width:2.2;opacity:.9}
.link.dim{opacity:.12}.link.active{opacity:1;stroke-width:3}
.node-group{cursor:pointer;outline:none}.node-group.dim{opacity:.35}
.node{fill:#292c2f;stroke:#63676b;stroke-width:2}.node.self{fill:#24362d;stroke:#9fe5ba}
.node.stale{fill:#4a2622;stroke:#ffb1a6}.node.selected{stroke-width:4}
.node-group:focus-visible .node{stroke:#fff}
.node-label{fill:#e2e4e6;font:600 10.5px system-ui,sans-serif}.node-label.stale{fill:#ffb1a6}
.card.stale{border-color:#ffb1a6}
.links-list{display:flex;flex-direction:column;align-items:flex-end;gap:3px;font-size:.78rem;font-weight:600;overflow-wrap:anywhere}
footer{color:#85898e;font-size:.75rem;line-height:1.6;margin-top:24px}
@media(max-width:480px){header{display:grid;grid-template-columns:minmax(0,1fr) auto}.header-actions{display:contents}.view-switch{grid-column:1/-1;justify-self:end}}
@media(max-width:340px){.grid{grid-template-columns:1fr}.wide{grid-column:auto}.card{padding:16px}}
</style>
</head>
<body><main>
<header><div><div class="eyebrow">DIY intercom</div><h1 id="pageTitle">Device status</h1>
<div class="sub" id="pageSubtitle">Local device controls &amp; status</div></div>
<div class="header-actions"><div id="connection" class="badge"><span class="dot"></span>Connecting</div>
<div class="view-switch" role="group" aria-label="Dashboard view">
<input id="localViewTab" type="radio" name="dashboardView" value="local" checked><label for="localViewTab">Local</label>
<input id="networkViewTab" type="radio" name="dashboardView" value="network"><label for="networkViewTab">Network</label>
<span class="switch-indicator" aria-hidden="true"></span></div></div></header>
<div class="grid" id="localView">
<section class="card wide"><div class="label">Talk group</div><div class="group-buttons" role="group" aria-label="Talk group">
<button id="group1" type="button" aria-pressed="false">Group 1</button><button id="group2" type="button" aria-pressed="false">Group 2</button><button id="group3" type="button" aria-pressed="false">Group 3</button></div><div class="note volume-status" id="groupStatus" role="status" aria-live="polite"></div></section>
<section class="card"><div class="label">Output volume</div><div class="value"><span id="output">--</span> <span class="unit" id="outputMax"></span></div><input id="outputSlider" class="volume-slider" type="range" min="1" max="50" step="1" value="25" aria-label="Output volume"><div class="note volume-status" id="outputStatus" role="status" aria-live="polite"></div></section>
<section class="card"><div class="label">Microphone gain</div><div class="value"><span id="mic">--</span> <span class="unit" id="micMax"></span></div><input id="micSlider" class="volume-slider" type="range" min="1" max="50" step="1" value="25" aria-label="Microphone gain"><div class="note volume-status" id="micStatus" role="status" aria-live="polite"></div></section>
<section class="card"><div class="label">Microphone</div><div id="mute" class="value small-value">--</div><div class="note">Physical mute switch</div></section>
<section class="card"><div class="label">Battery</div><div id="battery" class="value">--</div></section>
<section class="card wide"><div class="row"><span class="label">Device MAC</span><span class="reading" id="mac">--</span></div>
<div class="row"><span class="label">Wi-Fi channel</span><span class="reading" id="channel">--</span></div>
<div class="row"><span class="label">Uptime</span><span class="reading" id="uptime">--</span></div>
<div class="row"><span class="label">Firmware</span><span class="reading" id="firmware">--</span></div></section>
<section class="card wide"><div class="label">Memory &amp; audio diagnostics</div>
<div class="note">Local device only; stack values are minimum free space since boot.</div>
<div class="row"><span class="label">Free heap</span><span class="reading" id="heapFree">--</span></div>
<div class="row"><span class="label">Largest free block</span><span class="reading" id="heapLargest">--</span></div>
<div class="row"><span class="label">Minimum free heap</span><span class="reading" id="heapMinFree">--</span></div>
<div class="row"><span class="label">TX stack headroom</span><span class="reading" id="txStackFree">--</span></div>
<div class="row"><span class="label">RX stack headroom</span><span class="reading" id="rxStackFree">--</span></div>
<div class="row"><span class="label">Known peers</span><span class="reading" id="peers">--</span></div>
<div class="row"><span class="label">Decoder initialization failures</span><span class="reading" id="decoderFailures">--</span></div>
<div class="note">Decoder failures are counted since boot; zero does not rule out other errors.</div></section>
</div>
<div id="networkView" hidden>
<div class="note network-note" id="networkNote" role="status">Loading network status...</div>
<div class="grid network-grid" id="networkGrid"></div>
</div>
<div class="grid">
<section class="card wide"><div class="row"><span class="label">Mesh topology</span><span class="reading" id="mapCount">--</span></div>
<div class="map-scroll"><svg id="map" role="img" aria-label="Known mesh nodes and their direct links"></svg></div>
<div class="note" id="mapNote">Loading topology...</div></section>
</div>
</main>
<script>
const $=id=>document.getElementById(id);
function duration(seconds){const h=Math.floor(seconds/3600),m=Math.floor(seconds%3600/60),s=seconds%60;return h?h+"h "+m+"m":m?m+"m "+s+"s":s+"s"}
let localMac="";
let localData=null,topologyData=null,topologyAt=0,localError=false,topologyError=false;
const lastVolumes={output:null,mic:null};
function showGroup(group){for(const n of [1,2,3])$("group"+n).setAttribute("aria-pressed",String(n===group))}
async function submitGroup(group){
 const status=$("groupStatus");status.textContent="Saving...";
 try{
  const response=await fetch("/api/talk-group",{method:"POST",headers:{"Content-Type":"application/x-www-form-urlencoded"},body:"group="+group});
  if(!response.ok)throw new Error("group");
  showGroup(group);status.textContent="Updated";
 }catch(e){status.textContent="Update failed"}
}
for(const n of [1,2,3])$("group"+n).addEventListener("click",()=>submitGroup(n));
const ns="http://www.w3.org/2000/svg";
function svgElement(name,attrs){const element=document.createElementNS(ns,name);for(const [key,value] of Object.entries(attrs))element.setAttribute(key,value);return element}
for(const id of ["localViewTab","networkViewTab"])$(id).addEventListener("change",()=>{
 const network=$("networkViewTab").checked;
 $("localView").hidden=network;$("networkView").hidden=!network;
 $("pageTitle").textContent=network?"Network status":"Device status";
 $("pageSubtitle").textContent=network?"Read-only mesh device status":"Local device controls & status";
 if(network)renderNetwork();
});
function cardElement(tag,className,text){
 const element=document.createElement(tag);element.className=className;element.textContent=text;return element;
}
function renderNetwork(){
 if(!$("networkViewTab").checked)return;
 const grid=$("networkGrid");grid.replaceChildren();
 const nodes=new Map();
 if(topologyData){
  for(const node of topologyData.nodes)nodes.set(node.mac,node);
  for(const node of topologyData.nodes)for(const mac of node.neighbors)if(mac!==localMac&&!nodes.has(mac))nodes.set(mac,{mac,age:null});
 }
 if(localMac)nodes.delete(localMac);
 const entries=[{...(localData||{}),mac:localMac||"--",self:true},...[...nodes.values()].sort((a,b)=>a.mac.localeCompare(b.mac))];
 const graph=buildGraph(topologyData);
 const elapsed=topologyData?Math.floor((performance.now()-topologyAt)/1000):0;
 for(const node of entries){
  const card=cardElement("section","card node-card","");
  const heading=cardElement("div","node-heading","");
  heading.append(cardElement("span","label",node.self?"THIS DEVICE":"MESH NODE"),cardElement("span","reading node-mac",node.mac));card.append(heading);
  let state;
  if(node.self)state=localError?"Local status unavailable; showing last known values":localData?"Local status":"Waiting for local status";
  else if(node.age===null||node.age===undefined)state="Status unavailable";
  else{
   const age=node.age+elapsed,stale=age>=topologyData.staleAfter;
   state=(topologyError?"Updates unavailable; ":stale?"Stale; ":"Updated ")+(topologyError||stale?"last update ":"")+duration(age)+" ago";
  }
  const links=graph?[...graph.adj.get(node.mac)||[]].sort():null;
  const stale=links!==null&&links.length===0;
  if(stale){card.classList.add("stale");state="No direct connections (stale). "+state}
  const status=cardElement("div","note node-status",state);
  if(stale)status.classList.add("red");
  card.append(status);
  const linkRow=cardElement("div","row","");
  linkRow.append(cardElement("span","label","Direct links"));
  const linkList=cardElement("span","links-list","");
  if(links===null)linkList.textContent="--";
  else if(!links.length){linkList.textContent="None";linkList.classList.add("red")}
  else for(const mac of links)linkList.append(cardElement("span","",mac));
  linkRow.append(linkList);card.append(linkRow);
  const rows=[
   ["Battery",node.battery==null||node.battery<0?"--":node.battery+"%",null],
   ["Output volume",node.output==null?"--":String(node.output),node.output],
   ["Microphone gain",node.mic==null?"--":String(node.mic),node.mic],
   ["Microphone",node.muted==null?"--":node.muted?"Muted":"Live",null],
   ["Talk group",node.talkGroup==null?"--":String(node.talkGroup),null]
  ];
  for(const [label,value,volume] of rows){
   const row=cardElement("div","row","");
   const reading=cardElement("span","reading"+(label==="Microphone"&&node.muted!=null?(node.muted?" red":" green"):""),value);
   row.append(cardElement("span","label",label));
   if(label==="Output volume"||label==="Microphone gain"){
    const container=cardElement("span","volume-reading",""),meter=cardElement("span","volume-meter","");
    meter.setAttribute("aria-hidden","true");
    const fill=cardElement("span","volume-fill","");
    if(volume!=null&&localData&&localData.maxVolume>0)fill.style.width=Math.max(0,Math.min(100,volume/localData.maxVolume*100))+"%";
    meter.append(fill);container.append(meter,reading);row.append(container);
   }else row.append(reading);
   card.append(row);
  }
  grid.append(card);
 }
 let note=topologyData?"Remote status comes from periodic mesh updates.":"Waiting for mesh status.";
 if(topologyData&&topologyData.incomplete)note+=" Some devices may be missing because mesh discovery failed or the snapshot is full.";
 if(topologyError)note+=" Network updates unavailable; showing last known data.";
 $("networkNote").textContent=note;
}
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
function buildGraph(data){
 if(!localMac||!data)return null;
 const adj=new Map([[localMac,new Set()]]),edges=new Map();
 const touch=id=>{if(!adj.has(id))adj.set(id,new Set())};
 function link(a,b){
  if(a===b)return;
  touch(a);touch(b);adj.get(a).add(b);adj.get(b).add(a);
  const key=[a,b].sort().join("|");
  if(!edges.has(key))edges.set(key,{a,b,local:a===localMac||b===localMac});
 }
 for(const node of data.nodes){
  touch(node.mac);
  if(node.direct)link(localMac,node.mac);
  for(const neighbor of node.neighbors)link(node.mac,neighbor);
 }
 return{adj,edges:[...edges.values()]};
}
// Nodes sit on a circle so a link can never pass behind another node; the order is
// optimised to cut link crossings and keep connected nodes (clusters) next to each other.
function circleOrder(graph){
 const ids=[...graph.adj.keys()].filter(id=>id!==localMac).sort();
 const seen=new Set([localMac]),order=[localMac];
 for(const start of [localMac,...ids]){
  if(seen.has(start))continue;
  seen.add(start);order.push(start);
  for(let i=order.indexOf(start);i<order.length;i++)
   for(const n of [...graph.adj.get(order[i])].sort())if(!seen.has(n)){seen.add(n);order.push(n)}
 }
 const n=order.length;
 if(n<4)return order;
 const pairs=graph.edges.map(e=>[e.a,e.b]);
 function cost(o){
  const pos=new Map(o.map((id,i)=>[id,i]));
  const ch=pairs.map(([a,b])=>{const p=pos.get(a),q=pos.get(b);return p<q?[p,q]:[q,p]});
  let crossings=0,length=0;
  for(let i=0;i<ch.length;i++){
   const d=ch[i][1]-ch[i][0];length+=Math.min(d,n-d);
   for(let j=i+1;j<ch.length;j++){
    const [a,b]=ch[i],[c,d2]=ch[j];
    if(a!==c&&a!==d2&&b!==c&&b!==d2&&((a<c&&c<b)!==(a<d2&&d2<b)))crossings++;
   }
  }
  return crossings*1000+length;
 }
 let best=cost(order);
 for(let pass=0;pass<8;pass++){
  let improved=false;
  for(let i=1;i<n;i++)for(let j=1;j<n;j++){
   if(i===j)continue;
   const moved=order.slice();moved.splice(j,0,moved.splice(i,1)[0]);
   const c=cost(moved);
   if(c<best){best=c;order.splice(0,n,...moved);improved=true}
  }
  for(let i=1;i<n;i++)for(let j=i+1;j<n;j++){
   const swapped=order.slice();[swapped[i],swapped[j]]=[swapped[j],swapped[i]];
   const c=cost(swapped);
   if(c<best){best=c;order.splice(0,n,...swapped);improved=true}
  }
  if(!improved)break;
 }
 return order;
}
let layoutKey="",layoutOrder=[],selectedNode=null,lastGraph=null;
function drawTopology(data){
 const graph=buildGraph(data);
 if(!graph)return;
 lastGraph=graph;
 const key=graph.edges.map(e=>[e.a,e.b].sort().join("|")).sort().join(",")+"#"+[...graph.adj.keys()].sort().join(",");
 if(key!==layoutKey){layoutKey=key;layoutOrder=circleOrder(graph)}
 const ordered=layoutOrder,n=ordered.length;
 if(selectedNode&&!graph.adj.has(selectedNode))selectedNode=null;
 const radius=n<2?0:Math.max(110,Math.min(210,n*16)),cx=330,cy=radius+60,width=660,height=cy+radius+60;
 const positions=new Map(ordered.map((id,i)=>{
  const angle=-Math.PI/2+2*Math.PI*i/n;
  return[id,{x:cx+radius*Math.cos(angle),y:cy+radius*Math.sin(angle),cos:Math.cos(angle)}];
 }));
 const svg=$("map");svg.replaceChildren();svg.setAttribute("viewBox",`0 0 ${width} ${height}`);
 const linked=id=>selectedNode&&(id===selectedNode||graph.adj.get(selectedNode).has(id));
 const sorted=[...graph.edges].sort((x,y)=>(x.local?1:0)-(y.local?1:0)).reverse();
 for(const edge of sorted){
  const a=positions.get(edge.a),b=positions.get(edge.b);
  const active=selectedNode&&(edge.a===selectedNode||edge.b===selectedNode);
  svg.append(svgElement("line",{x1:a.x,y1:a.y,x2:b.x,y2:b.y,class:"link"+(edge.local?" local":"")+(active?" active":selectedNode?" dim":"")}));
 }
 for(const id of ordered){
  const p=positions.get(id),self=id===localMac,stale=graph.adj.get(id).size===0;
  const g=svgElement("g",{class:"node-group"+(selectedNode&&!linked(id)?" dim":""),tabindex:"0",role:"button","aria-label":id+", "+graph.adj.get(id).size+" direct links"});
  const title=svgElement("title",{});title.textContent=id+(stale?" - no direct connections (stale)":"");g.append(title);
  g.append(svgElement("circle",{cx:p.x,cy:p.y,r:9,class:"node"+(self?" self":"")+(stale?" stale":"")+(id===selectedNode?" selected":"")}));
  const side=Math.abs(p.cos)<.2?"middle":p.cos>0?"start":"end";
  const dx=side==="middle"?0:p.cos>0?15:-15,dy=side==="middle"?(p.y<cy?-16:24):4;
  const label=svgElement("text",{x:p.x+dx,y:p.y+dy,class:"node-label"+(stale?" stale":""),"text-anchor":side});
  label.textContent=id+(self?" (this)":"");g.append(label);
  const toggle=()=>{selectedNode=selectedNode===id?null:id;drawTopology(topologyData)};
  g.addEventListener("click",toggle);
  g.addEventListener("keydown",e=>{if(e.key==="Enter"||e.key===" "){e.preventDefault();toggle()}});
  svg.append(g);
 }
 $("mapCount").textContent=n+" "+(n===1?"node":"nodes")+", "+graph.edges.length+" "+(graph.edges.length===1?"link":"links");
 $("mapNote").textContent="Every line is a direct link. Green: to this device; grey: between other nodes. Red node: no direct connections (stale). Tap a node to highlight its links.";
}
async function refreshTopology(){
 try{const response=await fetch("/api/topology",{cache:"no-store"});if(!response.ok)throw new Error("topology");topologyData=await response.json();topologyAt=performance.now();topologyError=false;drawTopology(topologyData)}
 catch(e){topologyError=true;$("mapNote").textContent="Topology unavailable; showing last known map."}
 renderNetwork();
 setTimeout(refreshTopology,5000);
}
async function refresh(){
 try{
  const response=await fetch("/api/status",{cache:"no-store"});
  if(!response.ok)throw new Error("status");
  const d=await response.json();
  localData=d;localError=false;
  showGroup(d.talkGroup);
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
  $("mac").textContent=d.mac; localMac=d.mac; $("channel").textContent=d.channel; $("uptime").textContent=duration(d.uptime);
  $("firmware").textContent=d.firmware??"--";
  for(const key of ["heapFree","heapLargest","heapMinFree","txStackFree","rxStackFree"])
   $(key).textContent=Number.isFinite(d[key])?d[key]+" B":"--";
  for(const key of ["peers","decoderFailures"])$(key).textContent=Number.isFinite(d[key])?String(d[key]):"--";
  $("connection").className="badge live"; $("connection").innerHTML='<span class="dot"></span>Live';
 }catch(e){localError=true;$("connection").className="badge offline";$("connection").innerHTML='<span class="dot"></span>Disconnected'}
 renderNetwork();
 setTimeout(refresh,2000);
}
refresh();
refreshTopology();
setInterval(renderNetwork,1000);
</script></body></html>)HTML";

#endif
