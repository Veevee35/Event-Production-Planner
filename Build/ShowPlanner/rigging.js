// All forces are static vertical equivalents expressed in kg. This planner
// deliberately has no generic F34 strength curve or motor load-sharing rule.
(function(global){
"use strict";
const Units=globalThis.TSAVUnits || require("./units.js");
const known=v=>v!==""&&v!=null&&Number.isFinite(+v)&&+v>=0;
const num=v=>known(v)?+v:0;
const fmt=v=>v!=null&&Number.isFinite(+v)?(+v).toFixed(2):"—";
const config=ctx=>ctx.state.rigging||{links:[],points:[]};
const find=(rows,id)=>rows.find(r=>r.id===id);
const scope="Static planning estimates only. Have a qualified rigger verify the truss load case, joints, pickup locations, bridle angles, hoist orientation, dynamics, support structure and weather limits before use.";

// A station is chainage from the reference end, even on a curved piece.
// Only the straight projection can be inferred without an arc orientation.
function suggestStation(r,d){
  if(!r.arcDeg&&r.start&&r.end&&d){
    let dot=0,den=0;
    for(const key of ["x","y","z"]){
      const span=r.end[key]-r.start[key];
      dot+=(d[key]-r.start[key])*span;
      den+=span*span;
    }
    if(den&&Number.isFinite(dot))return +(num(r.length)*Math.max(0,Math.min(1,dot/den))).toFixed(4);
  }
  return num(r.length)/2;
}
function collect(ctx,assemblies){
  const stock=new Map(ctx.baseItems().map(d=>[d.key,d]));
  const speakers=new Map((global.TSAVPA?.loads(ctx)||[]).map(p=>[p.d.id,p]));
  const gear=[],shares=new Map();
  const parts=new Map();
  for(const d of ctx.scene.devices){
    if(!d.part||!d.parentId||d.carried===false)continue;
    if(!parts.has(d.parentId))parts.set(d.parentId,[]);
    parts.get(d.parentId).push(d);
  }
  for(const d of ctx.scene.devices){
    if(d.part||(d.rig&&!d.drape&&d.supportMode!=="flown")||d.rigId||d.speaker&&!d.flown||["Furniture","FOH","Truss","Truss Section","Hoist","Stage","Tower"].includes(d.category))continue;
    if((!d.qty&&!d.drape)||(d.drape&&!d.flown)||d.supportMode==="ground")continue;
    const pa=speakers.get(d.id),unit=num(stock.get(d.key)?.massKg??d.massKg);
    const missing=pa?[...pa.missing]:unit||d.drape?[]:["unit weight in inventory"];
    if(d.speaker&&!pa)missing.push("PA hardware and cable allowances");
    if(pa?.estimated||d.estimated)missing.push("verified weights");
    if(pa)for(const path of pa.attached){
      const share=pa.c.shares?.[path.id];
      shares.set(path.id,(shares.get(path.id)||0)+(known(share)?+share:100));
    }
    const g={id:d.id,d,name:d.name,category:d.category,qty:d.drape?1:d.qty,unit:pa?pa.mass:unit,
      body:pa?pa.cabinet:d.qty*unit,hardware:pa?pa.hardware:0,cable:pa?pa.cable:0,missing};
    if(d.drape||d.supportMode||d.useFantekTowers){
      g.parts=(parts.get(d.id)||[]).map(part=>{
        const kgEach=num(stock.get(part.key)?.massKg??part.massKg);
        if(!kgEach&&part.qty)missing.push((part.model||part.key)+" weight");
        return {name:part.model||part.key,qty:part.qty,unit:kgEach,total:part.qty*kgEach};
      });
      if(!g.parts.length)missing.push("support hardware and weights");
      if(d.review)missing.push(d.review);
      g.hardware=g.parts.reduce((w,v)=>w+v.total,0);
      g.total=g.body+g.hardware;
      g.mode=d.drape?"Flown drape":d.flown?"Flown LED":"Tower LED";
      assemblies.push(g);
      // Floor-based support hardware stays on the truck manifest, never on a motor.
      if(!d.flown)continue;
    }
    gear.push(g);
  }
  for(const path of global.TSAVCable?.paths(ctx)||[]){
    const missing=[],share=shares.get(path.id)||0;
    if(!path.cables.length||!path.requiredM||path.cables.some(c=>!num(c.kgPerM)||!num(c.qty)))missing.push("cable lengths and "+Units.forScene(ctx).suffix("density")+" in Cable");
    const cable=path.cables.reduce((m,c)=>m+num(c.qty)*num(c.kgPerM)*num(path.requiredM),0);
    gear.push({id:"route:"+path.id,name:path.name,category:"Cable",qty:path.cables.reduce((n,c)=>n+num(c.qty),0),
      body:0,hardware:0,cable,share,route:true,missing});
  }
  return gear;
}
function analyze(ctx){
  const data=config(ctx),assemblies=[],gear=collect(ctx,assemblies),issues=[],rigs=[],orphans=[];
  const issue=(message,level="warn")=>issues.push({message,level});
  const devices=new Map(gear.map(g=>[g.id,g]));
  // Integrated headers carry their own payload once. Recompute the estimated
  // load station after any cabinet, inventory weight or hardware change.
  const links=data.links.filter(l=>!devices.get(l.id)?.d?.rig);
  for(const a of assemblies.filter(g=>g.d.rig)){
    const extra=num(find(data.links,a.id)?.extra),mid=num(a.d.rig.length)/2;
    const payload=known(a.d.cabinetStationM)?a.d.cabinetStationM:mid;
    const hardware=known(a.d.hardwareStationM)?a.d.hardwareStationM:mid;
    const station=a.total+extra?(a.body*payload+a.hardware*hardware+extra*mid)/(a.total+extra):mid;
    links.push({id:a.id,rigId:a.id,station,extra,integrated:true});
  }
  const active=new Set();
  for(const d of ctx.scene.devices.filter(d=>d.rig)){
    const r=d.rig, length=num(r.length),points=r.picks||[], motor=num(r.bodyKg)+num(r.chainKg);
    const flags=[],items=[];
    const flag=(message,level="warn")=>{flags.push({message,level});issue(d.name+" · "+message,level);};
    const structure=(r.parts||[]).reduce((sum,p)=>sum+num(p.massKg)*num(p.qty),0);
    const tare=structure+num(r.extraKg), motors=points.length*motor;
    if(r.incomplete||!structure||r.parts?.some(p=>!num(p.massKg)))flag("Partial weight. Check section, hoist, chain and accessory weights.");
    if(known(r.knownKg)&&Math.abs(tare+motors-r.knownKg)>.1)flag("Component sum differs from the scene total. Check equipment weights.");
    if(!length)flag("Truss length missing.","error");
    if(r.scaled)flag("Scaled truss. Restore unit scale in 3D before using section lengths or reactions.","error");
    if(!points.length)flag("No motor points. Verify how this run is supported.");
    if(points.length&&(!num(r.bodyKg)||!num(r.chainKg)))flag("Check motor body and chain mass per pickup.");
    if(points.length&&!num(r.motorWLL))flag("Enter a motor working load limit in the 3D truss options.");
    for(const link of links.filter(l=>l.rigId===d.id)){
      const g=devices.get(link.id);
      if(!g||active.has(g.id))continue;
      active.add(g.id);
      const missing=[...g.missing];
      if(g.route&&(!known(link.share)||link.share>100))missing.push("valid cable share");
      const cable=g.cable*(g.route?num(link.share)/100:1), extra=num(link.extra);
      const mass=g.body+g.hardware+cable+extra;
      if(g.route&&num(link.share)+g.share>100.001)flag(g.name+" is counted above 100% across PA and truss assignments.","error");
      if(missing.length)flag(g.name+" needs "+missing.join(", ")+".");
      const valid=known(link.station)&&+link.station<=length+.0001;
      if(!valid)flag(g.name+" needs a station within this truss.","error");
      items.push({g,link,cable,extra,mass,missing,valid});
    }
    const load=items.reduce((m,item)=>m+item.mass,tare),total=load+motors;
    const stations=points.map(p=>+p.station);
    const legal=length&&points.every(p=>known(p.station)&&+p.station<=length+.0001);
    const straight=!num(r.arcDeg)&&points.length===2;
    const solved=!r.scaled&&straight&&legal&&Math.abs(stations[1]-stations[0])>.001&&items.every(i=>i.valid);
    if(points.length&&!legal)flag("Review pickup stations in the 3D truss settings.","error");
    if(!r.scaled&&straight&&!solved)flag("Two distinct pickup positions and valid load stations are required.");
    let estimated=[];
    if(solved){
      const [a,b]=stations;
      const center=known(r.centerM)?+r.centerM:length/2;
      const right=(structure*(center-a)+num(r.extraKg)*(length/2-a)+items.reduce((m,item)=>m+item.mass*(item.link.station-a),0))/(b-a);
      estimated=[load-right,right];
    }
    // A venue limit belongs to a location, and manual reactions belong to a
    // specific loading case. Invalidate comparisons after moves and edits.
    const positionKeys=points.map(p=>JSON.stringify([p.x,p.y,p.z,p.station].map(fmt)));
    const basis=JSON.stringify([positionKeys,length,r.arcDeg,structure,r.centerM,r.extraKg,
      items.map(i=>[i.g.id,i.mass,i.link.station])]);
    const picks=points.map((p,i)=>{
      const cfg=data.points.find(q=>q.rigId===d.id&&q.index===i)||{};
      const moved=cfg.position&&cfg.position!==positionKeys[i];
      const changed=cfg.basis&&cfg.basis!==basis;
      if(moved&&num(cfg.limit))flag("P"+(i+1)+" moved. Re-enter its venue limit.");
      if(!solved&&changed&&known(cfg.reaction))flag("P"+(i+1)+" loading changed. Request an updated reaction.");
      const reaction=solved?estimated[i]:!changed&&!r.scaled&&known(cfg.reaction)?+cfg.reaction:null;
      const support=reaction==null?null:reaction+motor;
      const limit=moved?0:num(cfg.limit), wll=num(r.motorWLL);
      // Compare the entire static mass to WLL as a conservative screen. The
      // actual suspended chain/body contribution depends on hoist orientation.
      const motorOver=wll>0&&support!=null&&support>wll+.000001;
      const pointOver=limit>0&&support!=null&&support>limit+.000001;
      if(reaction!=null&&reaction<-.000001)flag("P"+(i+1)+" has an uplift reaction. Review the supports and load locations.","error");
      if(motorOver)flag("P"+(i+1)+" including motor and chain exceeds the entered motor WLL.","error");
      if(pointOver)flag("P"+(i+1)+" exceeds its venue point limit.","error");
      return {p,cfg,position:positionKeys[i],reaction,support,limit,wll,motorOver,pointOver};
    });
    if(picks.some(p=>!p.limit))flag("Some venue point limits are missing.");
    if(!r.scaled&&!solved&&points.length){
      if(picks.some(p=>p.reaction==null))flag("Enter rigger-provided reactions. No automatic load sharing for this configuration.");
      else if(Math.abs(picks.reduce((m,p)=>m+p.reaction,0)-load)>.01*points.length)
        flag("Entered reactions do not sum to the known suspended load excluding motors.","error");
    }
    if(picks.length&&picks.every(p=>p.limit)&&picks.reduce((m,p)=>m+p.limit,0)<total-.001)
      flag("Total weight exceeds combined venue point limits.","error");
    if(points.length&&num(r.motorWLL)&&total>points.length*r.motorWLL+.001)
      flag("Total weight with motors exceeds combined motor ratings.","error");
    rigs.push({d,r,length,structure,tare,motor,motors,load,total,items,picks,solved,flags,basis});
  }
  for(const link of links){
    if(!devices.has(link.id)||!rigs.some(r=>r.d.id===link.rigId)){
      orphans.push(link);issue((link.name||"A load")+" has a missing truss or device. Its weight is excluded.","error");
    }
  }
  const unassigned=gear.filter(g=>!active.has(g.id));
  const count=unassigned.filter(g=>g.d?.flown).length;
  if(count)issue(count+" flown groups have no truss assignment. Confirm independent supports.");
  for(const a of assemblies)if(!active.has(a.id)&&a.missing.length)issue(a.name+" needs "+a.missing.join(", ")+".");
  for(const g of gear)if(g.route&&g.share>100.001)issue(g.name+" is counted above 100% across flown PA groups.","error");
  return {rigs,issues,gear,unassigned,orphans,assemblies,display:Units.forScene(ctx)};
}
function exportRows(x){
  const rows=[["Run","Line type","Name","Qty","Station m","Each kg","Hardware kg","Cable kg","Line total kg","Line total lb","Reaction kg","Motor WLL kg","Point limit kg","Review","Device ID","X m","Y m","Z m"]];
  const weight=v=>v==null?["",""]:[x.display.active?v:fmt(v),fmt(v*2.20462262)];
  for(const t of x.rigs){
    const {d,r,items,picks}=t;
    for(const p of r.parts||[])rows.push([d.name,"Section",p.sku,p.qty,"",p.massKg||"",0,0,...weight(p.massKg?p.qty*p.massKg:null),"","","",p.massKg?"":"Unknown weight",d.id]);
    rows.push([d.name,"Run hardware","Accessories",1,"","",num(r.extraKg),0,...weight(num(r.extraKg)),"","","","",d.id]);
    for(const {g,link,cable,extra,mass,missing} of items)
      rows.push([d.name,g.category,g.name,g.qty,link.station,g.unit||"",g.hardware+extra,x.display.active?cable:fmt(cable),...weight(mass),"","","",missing.join(", ")+(g.route?" · "+link.share+"% of path":""),g.id]);
    picks.forEach((pick,i)=>{
      const {p}=pick;
      rows.push([d.name,"Motor + chain",r.motor,1,p.station,r.bodyKg,r.chainKg,0,...weight(t.motor),"",pick.wll||"","","",d.id,p.x,p.y,p.z]);
      rows.push([d.name,"Point incl. motor","P"+(i+1),1,p.station,"","","",...weight(pick.support),pick.reaction==null?"":x.display.active?pick.reaction:fmt(pick.reaction),pick.wll||"",pick.limit||"",t.solved?"Static estimate":pick.reaction==null?"Missing reaction":"Manual",d.id,p.x,p.y,p.z]);
    });
    rows.push([d.name,"Run total",r.arcDeg?"Arc "+r.arcDeg+"°":"Straight",1,"","","","",...weight(t.total),"","","",t.flags.length?"Review":"Estimate",d.id]);
  }
  for(const a of x.assemblies||[]){
    rows.push([a.name,a.mode+" subtotal",a.d.model||a.name,a.qty,"",a.unit||"",a.hardware,"",...weight(a.total),"","","",a.missing.join(", ")||"Check support and cable weights",a.id]);
    for(const part of a.parts)rows.push([a.name,"Hardware detail",part.name,part.qty,"",part.unit||"","","",...weight(part.unit?part.total:null),"","","",part.unit?"Included in subtotal":"Missing weight",a.id]);
    (a.d.supportPoints||[]).forEach((p,i)=>rows.push([a.name,"Reference only","Support "+(i+1),"","","","","","","","","","","Confirm actual pickups and reactions",a.id,p.x,p.y,p.z]));
  }
  for(const g of x.unassigned)rows.push(["","Unassigned",g.name,g.qty,"",g.unit||"","","","","","","","","Excluded from rig totals",g.id]);
  for(const f of x.issues)rows.push(["",f.level.toUpperCase(),f.message]);
  rows.push(["","Scope",scope+" Point rows include motor and chain. Do not add component and summary rows together."]);
  const table=rows.map(row=>rows[0].map((_,i)=>typeof row[i]==="string"&&/^[\s\u0000]*[=+@-]/.test(row[i])?"'"+row[i]:row[i]??""));
  return x.display.columns(table,{4:"length",5:"mass",6:"mass",7:"mass",8:"mass",10:"mass",11:"mass",12:"mass",15:"length",16:"length",17:"length"},[9]);
}
function render(root,ctx){
  const e=v=>ctx.esc(String(v??""));
  const u=Units.forScene(ctx), kg=v=>u.fmt(v,"mass"), lengthOf=v=>u.fmt(v,"length");
  const station=v=>u.to(v,"length",3);
  const dimension=key=>key==="share"?"share":key==="station"?"length":"mass";
  const state=ctx.state.rigging=config(ctx);
  let current="",result,run,selected="",group="",timer,pointer=false,pending=false;
  const option=(value,label,id)=>`<option value="${e(value)}"${value===id?" selected":""}>${e(label)}</option>`;
  const button=(act,title,id="",cls="small")=>`<button class="${cls}" data-rg-act="${act}" data-rg-id="${e(id)}">${e(title)}</button>`;
  const number=(field,id,value,title,max="")=>`<input type="number" min="0" ${max!==""?'max="'+e(u.to(max,dimension(field)))+'"':""} step="any" data-rg-field="${field}" data-rg-id="${e(id)}" aria-label="${e(title)}" value="${e(u.to(value,dimension(field)))}" placeholder="?">`;
  const weight=v=>`<b>${kg(v)}</b>`;
  const metric=(label,m)=>`<section class="card"><small>${label}</small><strong>${kg(m)}</strong></section>`;
  const names=(a,b)=>a.name.localeCompare(b.name);
  const groups=gear=>[...new Set(gear.map(g=>g.category))].sort();
  const distance=g=>{
    const p=g.d;
    if(!p)return Infinity;
    const r=run.r;
    let c=run.d;
    if(!r.arcDeg&&r.length&&r.start&&r.end){
      const ratio=suggestStation(r,p)/r.length;
      c={};for(const k of ["x","y","z"])c[k]=r.start[k]+ratio*(r.end[k]-r.start[k]);
    }
    const dist=Math.hypot(p.x-c.x,p.y-c.y,p.z-c.z);
    return Number.isFinite(dist)?dist:Infinity;
  };
  function profile(){
    const {r,picks,items,length}=run;
    const plot=v=>Math.max(0,Math.min(100,num(v)/(length||1)*100));
    const marks=picks.map(({p,support,motorOver,pointOver},i)=>
      `<span class="rg-point ${pointOver||motorOver?"bad":""}" style="left:${plot(p.station)}%" title="P${i+1} · ${kg(support)}">P${i+1}</span>`);
    const loads=items.map(({g,link,mass})=>
      `<span class="rg-tag" style="left:${plot(link.station)}%" title="${e(g.name)} · ${kg(mass)} · ${lengthOf(link.station)}"></span>`);
    return `<div class="rg-profile" aria-label="Distance along centerline"><div>${marks.join("")}${loads.join("")}</div>
      <div class="spread"><small>0 ${u.suffix("length")}</small><small>${r.arcDeg?"Arc unrolled · ":""}<span class="good">Pickups</span> above · <span class="warn">Loads</span> below</small><small>${lengthOf(length)}</small></div></div>`;
  }
  function picker(){
    const choices=result.unassigned.filter(g=>!group||group===g.category)
      .map(g=>({g,dist:distance(g)})).sort((a,b)=>a.dist-b.dist||names(a.g,b.g));
    if(!choices.some(c=>c.g.id===selected))selected=choices[0]?.g.id||"";
    return `<div class="row rg-picker">
      <label class="field">Department<select data-rg-field="group">${option("","All gear",group)}${groups(result.gear).map(c=>option(c,c,group)).join("")}</select></label>
      <label class="field">Unassigned items · nearest first<select data-rg-field="selected" ${choices.length?"":"disabled"}>
      ${choices.map(({g,dist})=>option(g.id,`${g.name} × ${g.qty}${Number.isFinite(dist)?" · "+lengthOf(dist)+" away":""}${g.route&&g.share?" · "+g.share+"% on PA":""}`,selected)).join("")||"<option>All assigned</option>"}</select></label>
      ${selected?button("attach","Add to this run","","primary"):""}
    </div>`;
  }
  function equipment(){
    const {items,r}=run;
    return `<section class="card"><div class="spread"><h2>Suspended equipment</h2>
      <div class="row">${button("study","Beam study")}${button("inventory","Inventory weights")}${button("pa","PA loads")}${button("cable","Cable routes")}</div></div>
      <p class="muted">Select each group or route once. Enter its center of mass in ${u.imperial?"feet":"meters"} along this run. ${r.arcDeg?"Arc positions start at the midpoint. Adjust each station.":"Initial positions project onto the straight run. Check each one."} PA includes its own cable and hardware. For routes, enter only the additional share supported here.</p>
      ${picker()}
      ${items.length?`<div class="scroll"><table><thead><tr><th>Item</th><th>Station (${u.suffix("length")})</th><th>Equipment</th><th>Cable</th><th>Extra hardware (${u.suffix("mass")})</th><th>Known weight</th><th></th></tr></thead>
        <tbody>${items.map(({g,link,cable,extra,mass,missing,valid})=>`<tr>
        <td><b>${e(g.name)}</b><small>${e(g.category)} × ${g.qty}</small>${missing.length?`<small class="warn">Review ${e(missing.join(", "))}</small>`:""}</td>
        <td class="${valid?"":"bad"}">${link.integrated?station(link.station):number("station",g.id,link.station,g.name+" station",run.length)}</td>
        <td>${kg(g.body)}${g.d?.key&&g.unit&&!g.route?"<small>"+e(global.TSAVEngineering?.evidence(ctx,g.d.key,"massKg",g.unit)||"Unclassified")+"</small>":""}${g.hardware?"<small>+ "+kg(g.hardware)+" hardware</small>":""}</td>
        <td>${kg(cable)}${g.route?`<label class="field">Route share %${number("share",g.id,link.share,g.name+" route share",100)}</label><small>${g.share}% on PA</small>`:""}</td>
        <td>${number("extra",g.id,extra,g.name+" extra hardware")}</td><td>${weight(mass)}</td><td>${link.integrated?(g.d.drape?"Drape header":"LED header"):button("remove","Remove",g.id)}</td></tr>`).join("")}</tbody></table></div>`:
        '<p class="muted">Only the truss and its own hardware are counted so far.</p>'}
    </section>`;
  }
  function supports(){
    const {picks,r,solved,motor}=run;
    return `<section class="card"><div class="spread"><h2>Hoists & venue points</h2>
      <span class="pill">${e(r.motor||"No motor")} · ${picks.length} points</span></div>
      <p class="muted">Change motors, pickups and run accessories in the ${run.d.drape?"3D drape":run.d.supportMode==="flown"?"LED backdrop":"3D truss"} options. Each point includes ${kg(r.bodyKg)} motor body and ${kg(r.chainKg)} chain. The full ${kg(motor)} is counted against both entered limits for a conservative comparison.</p>
      ${picks.length&&!r.scaled?`<p class="${solved?"muted":"warn"}">${solved?"Two-point estimate using static moments from section centers and run hardware at midspan. Reactions exclude the motor and chain.":"Ask your rigger for each static vertical reaction excluding motor and chain. Recheck after any changes. No equal sharing assumed."}</p>
      <div class="scroll"><table><thead><tr><th>Pickup</th><th>Station</th><th>Reaction (${u.suffix("mass")})</th><th>Point incl. motor</th><th>Motor WLL</th><th>Venue limit (${u.suffix("mass")})</th><th>Review</th></tr></thead>
      <tbody>${picks.map(({p,reaction,support,limit,wll,motorOver,pointOver},i)=>`<tr>
        <td>P${i+1}<small>XYZ (${u.suffix("length")}) ${[p.x,p.y,p.z].map(station).join(" / ")}</small></td><td>${lengthOf(p.station)}</td>
        <td>${solved?u.to(reaction,"mass",2):number("reaction",i,reaction,"P"+(i+1)+" reaction")}</td><td>${weight(support)}</td>
        <td class="${motorOver?"bad":""}">${kg(wll||null)}</td><td class="${pointOver?"bad":""}">${number("limit",i,limit||"","P"+(i+1)+" venue limit")}</td>
        <td>${reaction<0?'<span class="pill bad">Uplift</span>':motorOver||pointOver?'<span class="pill bad">Over limit</span>':!limit||!wll||reaction==null?'<span class="pill warn">Incomplete</span>':'<span class="pill">Estimate</span>'}</td></tr>`).join("")}</tbody></table></div>`:""}
      ${run.flags.map(f=>`<div class="${f.level==="error"?"bad":"warn"}">${e(f.message)}</div>`).join("")}</section>`;
  }
  function walls(){
    if(!result.assemblies.length)return "";
    const rows=result.assemblies.map(a=>{
      const items=a.parts.map(p=>e(p.name)+" x "+p.qty+" ("+kg(p.unit?p.total:null)+")").join(" / ");
      const picks=(a.d.supportPoints||[]).map((p,i)=>"P"+(i+1)+" ("+[p.x,p.y,p.z].map(station).join(", ")+")").join(" / ");
      const header=a.d.headerM?lengthOf(a.d.headerM)+" F34 at "+lengthOf(a.d.headerTrimM)+" center trim":"";
      const info=[header,picks?"XYZ "+u.suffix("length")+" "+picks:"",items].filter(Boolean).map(s=>"<small>"+s+"</small>").join("");
      const load=a.d.drape?"":a.qty+" cabinets / "+num(a.d.supportColumns)+" occupied columns";
      return "<tr><td><b>"+e(a.name)+"</b><small>"+a.mode+"</small>"+load+"</td><td>"+info+"</td>"+
        "<td>"+weight(a.total)+(a.missing.length?'<small class="warn">Missing or unverified<br>'+e(a.missing.join(", "))+"</small>":"")+"</td></tr>";
    });
    return '<section class="card"><div class="spread"><h2>LED headers and flown drape</h2>'+button("inventory","Inventory weights")+
      '</div><p class="muted">Integrated headers include the truss and motors in the run total. The planner estimates LED loads from cabinet counts at each sling, with drape and extra hardware at midspan. Other LED subtotals include their header. Add cables and upper rigging separately. Tower weights are on the pull list only. Verify connections and reactions.</p>'+
      '<div class="scroll"><table><thead><tr><th>Assembly</th><th>Hardware and support positions</th><th>Known subtotal</th></tr></thead><tbody>'+rows.join("")+'</tbody></table></div></section>';
  }
  function paint(){
    clearTimeout(timer);pending=false;
    const active=root.ownerDocument?.activeElement?.dataset;
    result=analyze(ctx);
    run=result.rigs.find(t=>t.d.id===current)||result.rigs[0];
    current=run?.d.id;
    root.innerHTML=`<div class="rg-main">
      <div class="spread"><h1>Rigging & point loads</h1>${button("export","Export rigging CSV","","primary")}</div>
      <div class="muted">${scope}</div>
      ${result.orphans.map(link=>`<div class="row bad">${e(link.name)} · missing device or truss. Weight excluded. ${button("remove","Clear old assignment",link.id)}</div>`).join("")}
      ${walls()}
      ${!run?'<section class="card"><h2>Start with a truss</h2>Add a straight or curved F34 run in the 3D view. Its sections, hoists and chain will appear here.</section>':`
      <section class="card"><div class="spread"><label class="field">Choose a truss run
        <select data-rg-field="run">${result.rigs.map(t=>option(t.d.id,t.d.name+" · "+kg(t.total)+(t.flags.length?" · review":""),current)).join("")}</select></label>
        <div><b>${run.r.arcDeg?e(run.r.arcDeg)+(run.r.diameter?"° arc · "+lengthOf(run.r.diameter)+" OD":"° corner"):"Straight"} · ${lengthOf(run.length)}</b>
        <div class="muted">${(run.r.parts||[]).map(p=>e(p.sku)+" × "+num(p.qty)+" ("+kg(p.massKg||null)+" each)").join(" · ")}</div></div></div>
        ${profile()}
        <div class="metrics">${metric("Sections & accessories",run.tare)}${metric("Added loads",run.load-run.tare)}${metric("Motors & chain",run.motors)}${metric("Known run total",run.total)}</div></section>
      ${equipment()}${supports()}`}
      <div class="muted">A point comparison does not establish truss capacity. Review the applicable manufacturer load table and the actual support design.</div></div>`;
    if(active?.rgField)[...root.querySelectorAll("[data-rg-field]")].find(el=>el.dataset.rgField===active.rgField&&el.dataset.rgId===active.rgId)?.focus({preventScroll:true});
  }
  function change({target:el}){
    const {rgField:key,rgId:id}=el.dataset,value=el.value;
    if(!key)return;
    if(key==="run"){current=value;return paint();}
    if(key==="group"){group=value;return paint();}
    if(key==="selected"){selected=value;return;}
    if(!known(value)&&value!==""||key==="share"&&+value>100){ctx.toast("Use a non-negative value and a share up to 100%.");return paint();}
    const n=u.from(value,dimension(key));
    if(key==="limit"||key==="reaction"){
      let cfg=state.points.find(c=>c.rigId===current&&c.index===+id);
      if(!cfg){cfg={rigId:current,index:+id};state.points.push(cfg);}
      cfg[key]=n;
      if(key==="reaction")cfg.basis=run.basis;
      if(key==="limit")cfg.position=run.picks[+id].position;
    }else if(key==="extra"&&id===current&&(run.d.drape||run.d.supportMode==="flown")){
      const item=run.items.find(i=>i.link.integrated);
      if(!item)return;
      state.links=state.links.filter(l=>l.id!==id);
      state.links.push({id,rigId:id,name:item.g.name,station:item.link.station,extra:n,share:100});
    }else if(["extra","station","share"].includes(key))find(state.links,id)[key]=n;
    else return;
    ctx.save();
    if(pointer)pending=true;else timer=setTimeout(paint,0);
  }
  function click(event){
    const el=event.target.closest("button[data-rg-act]");
    if(!el)return;
    const {rgAct:act,rgId:id}=el.dataset;
    if(act==="study"){ctx.engineeringMode="rigs";ctx.engineeringFocus=current;return ctx.go("engineering")}
    if(act==="export")return ctx.csv("Rigging-weights.csv",exportRows(analyze(ctx)));
    if(["inventory","pa","cable"].includes(act))return ctx.go(act);
    if(act==="remove")state.links=state.links.filter(l=>l.id!==id);
    else if(act==="attach"){
      const g=find(result.unassigned,selected);if(!g||!run)return;
      state.links.push({id:g.id,rigId:current,name:g.name,station:suggestStation(run.r,g.d),extra:0,share:Math.max(0,100-(g.share||0))});
    }else return;
    ctx.save();paint();
  }
  const up=()=>{pointer=false;if(pending)timer=setTimeout(paint,0);};
  const events={change,click,pointerdown:()=>{pointer=true;},pointerup:up,pointercancel:up};
  for(const [name,fn] of Object.entries(events))root.addEventListener(name,fn);
  paint();
  return ()=>{clearTimeout(timer);for(const [name,fn] of Object.entries(events))root.removeEventListener(name,fn);};
}
const api={render,analyze,issues:ctx=>analyze(ctx).issues,exportRows,suggestStation};
global.TSAVRigging=api;
if(typeof module!=="undefined"&&module.exports)module.exports=api;
})(typeof window!=="undefined"?window:globalThis);
