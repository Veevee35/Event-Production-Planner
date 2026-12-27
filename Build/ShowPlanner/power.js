// Event Production Planner · Show planner • Power distribution
(function(global){

  "use strict";
const Units=globalThis.TSAVUnits || require("./units.js");

  // Catalog counts refer to breaker poles. Paralleled sockets never add a circuit.
  // Rows are [case weight in lb, physical outputs, count of single, double and
  // triple pole breakers, optional double-pole breaker amps]. See source on each.
  const baseURL = "https://www.whirlwindusa.com/products/";
  const skb = [
    [72, "4 cam feeder sets • 400 A bus", 0,0,0],
    [47, "12 duplex • 3 L21-30",12,0,3],
    [48, "12 duplex • 2 SPX19",24,0,0],
    [49, "3 duplex • 6 TRUE1 and 4 SPX19 at 208 V",3,12,0],
    [46, "6 duplex • 6 TRUE1 • 4 L21-30",12,0,4],
    [49, "3 duplex • 6 powerCON • 6 L21-30",6,0,6],
    [42, "12 duplex • HBL9452C inlet",12,0,0],
    [47, "3 duplex • 3 L21-30 • 3 CS 50 A",3,3,3,50],
    [49, "24 TRUE1 • 3 L21-30",12,0,3],
    [48, "6 duplex • 6 powerCON • 2 SPX19 at 208 V",12,6,0],
    [48, "6 duplex • 6 L21-30",6,0,6],
    [55, "Cam thru • 2 each SPX19 at 120 and 208 V, parallel",0,12,0],
    [49, "3 duplex • SPX19 at 120 and 208 V • 3 L21-30",9,6,3],
    [47, "3 duplex • 4 SPX19 at 120 V",27,0,0],
    [48, "3 duplex • 2 SPX19 at 120 V • 2 at 208 V, parallel",15,6,0],
    [46, "3 duplex • 2 SPX19 at 120 V • 2 CS6369",15,2,0,50],
    [47, "6 paired powerCON • 2 SPX19 at 120 V • 3 L21-30",15,0,3],
    [44, "20 TRUE1",20,0,0],
    [44, "20 TRUE1 in 208 V pairs",0,10,0],
    [53, "Cam thru • 3 duplex • 3 L21-30",3,0,3]
  ];
  const pad = i => String(i).padStart(2,"0");
  const catalog = skb.map(([lbs,outputs,single,double,triple,dpAmps=20],i) => {
    const n=i+1, id=`PLR-SKB${pad(n)}`;
    const url = n<3 ? `power-electrical-distribution-distro-plr-skb${n===1?"":"02"}` :
      n<12 ? `plr-skb-${pad(n)}${n===5?"-":""}` : `plr-skb${n}`;
    return {id,source:baseURL+url,lbs,outputs,hub:n===1,systems:n===7?["split"]:["wye"],
      limit:n===7?50:n===1?400:0, groups:[[1,single,20],[2,double,dpAmps],[3,triple,30]].filter(g=>g[1])};
  });
  catalog.push(
    ...["PLR-PS1","PLR-PS1T"].map(id=>({id,systems:["wye","split","single"],lbs:5,limit:15,
      outputs:`5 duplex • one 15 A breaker • ${id.endsWith("T")?"TRUE1":"powerCON"}`,
      groups:[[1,1,15]], source:"https://www.whirlwindusa.com/product-subcategories/power-electrical-distribution-power-packs"})),
    ...["PLD","PLR","Custom"].map(id => ({id,custom:true,outputs:"Enter the breaker schedule from your panel",
      groups:[],source:id==="Custom"?"":`https://www.whirlwindusa.com/product-subcategories/power-electrical-distribution-distro`}))
  );
  const lookup=id => catalog.find(p=>p.id===id);
  const systems={
    wye:{name:"120/208 V • 3Φ wye",ln:120,ll:208,legs:"ABC"},
    split:{name:"120/240 V • split",ln:120,ll:240,legs:"AB"},
    single:{name:"120 V • single",ln:120,ll:0,legs:"A"},
    eu:{name:"230 V • single",ln:230,ll:0,legs:"A"},
    euy:{name:"230/400 V • 3Φ wye",ln:230,ll:400,legs:"ABC"}
  };
  const ratingTypes=[["stock","Inventory VA"],["stockW","Inventory W"],["VA","VA each"],["A","A each leg"],["W","W each"],["off","No mains"]];
  const inputs=[["","Choose input"],["120","120 V"],["208","208 V"],["208x3","208 V • 3Φ"],["230","230 V"],["240","240 V"],["400","400 V"],["400x3","400 V • 3Φ"]];
  const positive=v=>Number.isFinite(+v)&&+v>0 ? +v : 0;
  const units=v=>Number.isSafeInteger(+v) ? positive(v):0;
  const rounded=n=>+Number(n).toFixed(2);
  const format=n=>Number.isFinite(n)?n.toFixed(2):"—";
  const position=(arr,id)=>arr.find(o=>o.id===id);
  const spec=id=>Object.hasOwn(systems,id)?systems[id]:null;
  const uniqueName=(list,base)=>{
    let n=1;
    while(list.some(item=>item.name===base+n))n++;
    return base+n;
  };
  const phaseSet=(s,poles)=>poles===1 ? [...s.legs] :
    poles===2 ? (s.legs==="ABC"?["AB","BC","CA"]:s.legs==="AB"?["AB"]:[]) :
    poles===3 && s.legs==="ABC"?["ABC"]:[];
  const sourceVolts=(s,branch)=>branch.poles===1?s.ln:s.ll;
  const makeService=(uid,sys="wye")=>({id:uid(),name:"Venue",sys,cap:"",prior:[0,0,0],hub:false});
  function addPanel(data,uid,service,model) {
    const item=lookup(model), sys=spec(service.sys);
    if(!item || item.hub || !sys || (item.systems && !item.systems.includes(service.sys)))return;
    const panel={id:uid(),name:uniqueName(data.panels,model+" #"),model,service:service.id,feed:"",
      checked:false,branches:[],parent:""};
    for(const [poles,count,limit] of item.groups) {
      const choices=phaseSet(sys,poles);
      for(let i=0;i<count;i++)panel.branches.push({id:uid(),poles,limit,ceiling:limit,
        label:"C"+pad(panel.branches.length+1),phase:choices[i%choices.length]});
    }
    data.panels.push(panel);
    return panel;
  }
  function state(ctx,init=false) {
    const p=ctx.state.power||{};
    if(init)ctx.state.power=p;
    for(const k of ["services","panels","ratings","assignments","led"])if(!Array.isArray(p[k]))p[k]=[];
    for(const panel of p.panels)if(!Array.isArray(panel.branches))panel.branches=[];
    if(init&&!p.services.length)p.services.push(makeService(ctx.uid));
    if(p.target==null)p.target=80;
    return p;
  }
  function requirements(ctx) {
    const data=state(ctx), totals=new Map();
    function include(model,name) {
      const profile=lookup(model), custom=!!profile?.custom, product=custom?`${model} · ${name}`:model;
      const brand=model==="Custom"?"":"Whirlwind";
      const key="distro:"+product;
      if(!totals.has(key))totals.set(key,{key,name:[brand,product].filter(Boolean).join(" "),brand,model,
        category:"Power",qty:0,powered:false,massKg:profile?.lbs?rounded(profile.lbs*.45359237):0,
        ...(model.startsWith("PLR-SKB")?{width:.5842,depth:.4572,height:.3048}:{}),
        notes:profile?.outputs||"",source:profile?.source||""});
      totals.get(key).qty++;
    }
    for(const service of data.services)if(service.hub)include("PLR-SKB01");
    for(const panel of data.panels)include(panel.model,panel.name);
    return [...totals.values()];
  }

  // A product can appear on multiple walls with different PF and circuit maps.
  // Replace the installed inventory quantity with one indivisible load per
  // planned circuit. Leave spares / extras and inventory itself untouched.
  function showLoads(ctx) {
    const data=state(ctx), rows=ctx.baseItems().filter(i=>!i.part||i.powered===true).map(i=>({...i}));
    const byKey=new Map(rows.map(r=>[r.key,r]));
    for(const d of ctx.scene?.devices||[]){
      if(!d.id||d.part||d.panelWatts==null||!units(d.qty))continue;
      const stock=byKey.get(d.key), override=ctx.state.inventory?.list?.find(r=>r.key===d.key);
      const cfg=position(data.led,d.id)||{};
      if(stock)stock.qty=Math.max(0,stock.qty-d.qty);
      const watts=positive(cfg.watts??(positive(override?.watts)||d.panelWatts));
      const pf=positive(cfg.pf??d.panelPowerFactor);
      const volts=positive(cfg.volts??d.circuitVolts);
      const size=units(cfg.size??d.panelsPerCircuit);
      const limit=positive(cfg.limit);
      const edited=new Map((cfg.panels||[]).map(o=>[o.id,o.watts]));
      const fingerprint=JSON.stringify([d.panelWatts,d.panelPowerFactor,d.circuitVolts,d.panelsPerCircuit,d.qty,d.columns,d.rows,override?.watts,override?.va]);
      const confirmed=cfg.confirmed===true?cfg.basis===fingerprint:cfg.confirmed==null&&d.panelPowerConfirmed===true&&!positive(override?.watts);
      const wall={d,watts,pf,volts,size,limit,fingerprint,confirmed,panels:[],totals:0,
        unknown:0,stale:false,vaFloor:positive(override?.va),wFloor:positive(override?.watts)};
      const per=size&&size<=4096?size:d.qty;
      // Use the link order sent by Unreal, not the rectangular envelope.
      // Older scenes without a grid keep stable sequence numbers.
      for(let i=0;i<d.qty;i++){
        const xy=d.panelGrid?.[i];
        const id=Array.isArray(xy)&&xy.length===2&&xy.every(v=>Number.isInteger(v)&&v>=0)
          ?`C${xy[0]+1} R${xy[1]+1}`:`#${i+1}`;
        const w=edited.has(id)?positive(edited.get(id)):watts;
        wall.panels.push({id,index:i+1,w,edited:edited.has(id)});
        if(!w||w>10000)wall.unknown++;
        else wall.totals+=w;
        edited.delete(id);
      }
      wall.stale=edited.size>0;
      for(let i=0;i<d.qty;i+=per){
        const tiles=wall.panels.slice(i,i+per), n=1+i/per;
        const value=tiles.every(t=>t.w&&t.w<=10000)?tiles.reduce((v,t)=>v+t.w,0):0;
        rows.push({key:"led-run:"+d.id+":"+n,name:`${d.name} · LED ${n} (×${tiles.length})`,category:"LED",qty:1,
          powered:true,watts:value,led:{wall,tiles,n}});
      }
    }
    return rows;
  }

  // Never derive real current directly from a W figure without a true power factor.
  // For three-phase entries, the nameplate must describe a balanced device.
  function loadRecord(item,rating={}) {
    const wall=item.led?.wall;
    if(wall)rating={mode:"stockW",input:wall.volts,pf:wall.pf};
    const mode=rating.mode || (item.powered===false?"off":positive(item.va)?"stock":positive(item.watts)?"stockW":"VA");
    const input=String(rating.input||""), volts=wall?wall.volts:inputs.some(o=>o[0]===input)?parseInt(input)||0:0;
    const triple=input.endsWith("x3"), factor=triple?Math.sqrt(3):1;
    const value=positive(mode==="stock"?item.va:mode==="stockW"?item.watts:rating.value);
    const pf=positive(rating.pf), passive=mode==="off", watts=mode==="stockW"||mode==="W";
    const va=passive?0:watts?((pf&&pf<=1)?value/pf:0):
      mode==="stock"||mode==="VA"?value:mode==="A"?value*volts*factor:0;
    const amps=volts&&Number.isFinite(va)?va/volts/factor:0;
    const reason=passive?"":!value?"Missing rating":watts&&(!pf||pf>1)?"Need true PF":!volts?"Select input":wall&&(!wall.size||wall.size>4096)?"Check group size":
      !amps||!Number.isFinite(amps*item.qty)?"Check rating":"";
    return {item,key:item.key,qty:units(item.qty),name:item.name,mode,input,value,pf,watts,passive,va,volts,amps,triple,reason,assigned:0};
  }



  function compatible(unit,c) {
    return !!(unit && c && c.valid && !c.child && !unit.passive && !unit.reason &&
      unit.volts===c.volts && unit.triple===(c.ref.poles===3));
  }
  function addAtPaths(branch,amps) {
    for(const limit of branch.path)limit.amps+=amps;
  }
  function status(cell,target) {
    if(!cell.valid || !cell.limit)return "unknown";
    if(cell.amps>cell.limit+1e-8)return "over";
    if(cell.amps>cell.limit*target/100+1e-8)return "reserve";
    return "within";
  }
  function evaluate(data,items) {
    const errors=[],warnings=[],services=[],panels=[],branches=[],assignments=[],limits=[];
    const complain=(message,hard=false)=>(hard?errors:warnings).push(message);
    const target=positive(data.target)<=100 ? positive(data.target):0;
    if(!target)complain("Set the planning target from 1 to 100%.",true);
    const ratings=new Map(data.ratings.map(r=>[r.key,r]));
    const unitsByKey=new Map();
    for(const item of items) {
      if(!+item.qty)continue;
      if(!units(item.qty))complain(`${item.name} needs a whole, positive quantity.`,true);
      if(unitsByKey.has(item.key))complain(`Repeated inventory key for ${item.name}.`,true);
      unitsByKey.set(item.key,loadRecord(item,ratings.get(item.key)));
    }
    const loads=[...unitsByKey.values()];
    const walls=[...new Set(loads.filter(u=>u.item.led).map(u=>u.item.led.wall))];
    for(const wall of walls){
      const {d}=wall;
      if(!wall.confirmed)complain(d.name+" · panel ratings or grouping are estimates. Verify with the supplier.");
      if(wall.unknown)complain(d.name+" · "+wall.unknown+" panels lack valid input watts.");
      if(wall.stale)complain(d.name+" · some panel overrides no longer match this layout. Review the grid.");
      if(!wall.limit)complain(d.name+" · enter the lowest permitted current for the panel link and feed.");
      if(!inputs.some(([v])=>+v===wall.volts&&v))complain(d.name+" · no matching single-phase voltage profile. Review the supply.");
      if(wall.panels.some(p=>p.w<wall.wFloor||wall.pf&&p.w/wall.pf+1e-7<wall.vaFloor))
        complain(d.name+" · a panel is below the entered inventory W or VA rating.",true);
    }
    // Check the link independently of the breaker so unpatched, overloaded
    // groups remain visible in both the summary and the exported review.
    for(const u of loads.filter(u=>u.item.led&&!u.reason&&u.item.led.wall.limit)){
      limit(u.name+" · panel link limit",u.item.led.wall.limit,u.amps);
    }
    const refById=new Map();
    function limit(name,rating,amps=0) {
      const cell={name,limit:positive(rating),amps,valid:!!positive(rating)};
      limits.push(cell);
      return cell;
    }
    for(const service of data.services) {
      if(data.services.some(v=>v!==service&&(v.id===service.id||v.name===service.name)))complain(`Use distinct service names and IDs for ${service.name}.`,true);
      const sys=spec(service.sys), members=data.panels.filter(p=>p.service===service.id&&!p.parent);
      const validHub=!service.hub||(service.sys==="wye"&&members.length<=4);
      if(!validHub)complain(`${service.name} • SKB01 needs a 3Φ wye profile with up to four outputs in this planner.`,true);
      const cap=positive(service.cap), max=service.hub?400:Infinity;
      if(cap>max)complain(`${service.name} • available feed exceeds 400 A bus rating. Lower the entered budget.`,true);
      if(!sys)complain(`${service.name} • unknown source voltage.`,true);
      if((members.length||service.hub||service.prior?.some(positive))&&!cap)complain(`${service.name} • enter the service limit per leg.`);
      const s={ref:service,sys:sys||systems.wye,valid:!!(sys && validHub && cap && cap<=max),legs:{}};
      [...s.sys.legs].forEach((leg,i)=>{
        const existing=service.prior?.[i]??0;
        if(!Number.isFinite(+existing)||+existing<0||existing===""){
          complain(`${service.name} • check existing draw on ${leg}.`,true);
          s.valid=false;
        }
        const cell=limit(`${service.name} · ${leg}`,Math.min(max,cap),positive(existing));
        s.legs[leg]=cell;
      });
      services.push(s);
    }
    if(!data.panels.length && loads.some(u=>!u.passive))complain("Choose a service and add a power distro.");
    for(const panel of data.panels) {
      if(data.panels.some(v=>v!==panel&&(v.id===panel.id||v.name===panel.name)))complain(`Use distinct distro names and IDs for ${panel.name}.`,true);
      const s=services.find(x=>x.ref.id===panel.service);
      const model=lookup(panel.model);
      const valid=!!s && !!model && !model.hub && (!model.systems||model.systems.includes(s.ref.sys));
      const feed=positive(panel.feed),max=model?.limit||Infinity;
      const p={ref:panel,model,service:s,valid,legs:{},circuits:[],trunk:null};
      panels.push(p);
      if(!valid)complain(`${panel.name} • choose a compatible service or panel.`,true);
      if(feed>max)complain(`${panel.name} • entered feed exceeds ${max} A hardware limit.`,true);
      if(!feed)complain(`${panel.name} • enter the available feed amps per leg.`);
      if(!panel.checked)complain(`${panel.name} • verify the provisional breaker and phase map.`);
      if(!panel.branches.length)complain(`${panel.name} • add the breaker schedule.`);
      const sys=s?.sys||systems.wye;
      const stock=model?.groups.flatMap(([poles,n,a])=>Array.from({length:n},()=>({poles,a})))||[];
      if(model&&!model.custom&&stock.length!==panel.branches.length){
        p.valid=false;
        complain(`${panel.name} • breaker count differs from published schedule.`,true);
      }
      const assignedLegs=[...sys.legs].filter(leg=>panel.branches.some(b=>String(b.phase).includes(leg)));
      for(const leg of assignedLegs)p.legs[leg]=limit(`${panel.name} · ${leg}`,Math.min(feed,max));
      panel.branches.forEach((b,index)=>{
        const expected=stock[index], cap=positive(b.limit);
        const matches=!!(model?.custom||expected&&expected.poles===b.poles&&cap<=expected.a);
        const goodPhase=phaseSet(sys,b.poles).includes(b.phase);
        const name=`${panel.name} · ${b.label}`;
        if(!matches || !goodPhase || !cap || !String(b.label||"").trim())complain(`${name} • check poles, phase, label, and breaker limit.`,true);
        if(panel.branches.some(x=>x!==b&&x.label===b.label))complain(`${name} • duplicate circuit label.`,true);
        if(refById.has(b.id)) complain(`${name} • duplicate circuit identifier.`,true);
        const c=Object.assign(limit(name,Math.min(expected?.a||Infinity,cap)),{
          ref:b,panel:p,valid:p.valid&&goodPhase&&matches&&!!cap,volts:sourceVolts(sys,b),
          path:[],members:[],child:null,phase:goodPhase?b.phase:""
        });
        branches.push(c); p.circuits.push(c); refById.set(b.id,c);
      });
    }
    // One level of downstream distribution. Each subfeed consumes the parent
    // circuit exclusively. Never combine upstream legs as a single amp budget.
    for(const p of panels.filter(p=>p.ref.parent)) {
      const parent=refById.get(p.ref.parent);
      if(!parent?.valid || parent.panel===p || parent.panel.ref.parent || parent.child ||
          parent.panel.service!==p.service || Object.keys(p.legs).some(leg=>!parent.phase.includes(leg)) ||
          !parentAllowed(parent,p)) {
        p.valid=false;
        complain(`${p.ref.name} • upstream breaker is missing, shared or incompatible.`,true);
      } else {
        parent.child=p;
        p.trunk=parent;
        if(positive(p.ref.feed)>parent.limit)complain(`${p.ref.name} • feed budget is above upstream breaker rating.`,true);
      }
    }
    for(const c of branches) {
      const p=c.panel;
      c.valid=c.valid&&p.valid;
      c.path=[c];
      for(const leg of c.phase) {
        if(p.legs[leg])c.path.push(p.legs[leg]);
        if(p.service?.legs[leg])c.path.push(p.service.legs[leg]);
        if(p.trunk) {
          const upstream=p.trunk;
          // Do not double count multi-pole current on a single parent breaker.
          upstream.byLeg ||= {};
          upstream.byLeg[leg] ||= {name:upstream.name,limit:upstream.limit,valid:upstream.valid,amps:0};
          c.path.push(upstream.byLeg[leg], upstream.panel.legs[leg]);
        }
      }
    }
    for(const ref of data.assignments) {
      const unit=unitsByKey.get(ref.key), c=refById.get(ref.branch), q=units(ref.qty);
      const problem=!unit?"Product removed":!c?"Breaker missing":!q?"Invalid quantity":unit.passive?"Now passive":
        unit.reason || (c.child?"Dedicated subfeed":!compatible(unit,c)?"Voltage, phase or breaker mismatch":"");
      const a={ref,c,unit,problem};
      assignments.push(a);
      if(c)c.members.push(a);
      if(unit)unit.assigned+=q;
      if(problem) {
        complain(`${unit?.name||ref.name||"Load"} · ${c?.name||"Missing circuit"} • ${problem}.`,true);
        continue;
      }
      addAtPaths(c,unit.amps*q);
    }
    for(const c of branches.filter(c=>c.child))c.amps=Math.max(0,...Object.values(c.byLeg||{}).map(l=>l.amps));
    const over=[],reserve=[];
    for (const cell of limits) {
      const flag=status(cell,target);
      if(flag==="over")over.push(cell);
      if(flag==="reserve")reserve.push(cell);
    }
    for(const cell of over)complain(`${cell.name} • overload screen ${format(cell.amps)} A / ${cell.limit} A.`,true);
    for(const cell of reserve)complain(`${cell.name} • above ${target}% target at ${format(cell.amps)} A.`);
    let unassigned=0, missing=0,va=0,qty=0;
    for(const unit of loads) {
      const inventoryVA=Math.max(positive(unit.item.va),positive(unit.item.watts));
      if(unit.passive&&(unit.item.powered===true||inventoryVA))
        complain(`${unit.name} • excluded from power despite an active device or inventory rating. Verify the alternative supply.`);
      if(!unit.passive&&!unit.reason&&unit.va+1e-7<inventoryVA)
        complain(`${unit.name} • planned VA below inventory W or VA. Check both ratings.`,true);
      if(unit.passive)continue;
      qty+=unit.qty;
      if(unit.assigned>unit.qty)complain(`${unit.name} • ${unit.assigned} assigned, ${unit.qty} required.`,true);
      unassigned+=Math.max(0,unit.qty-unit.assigned);
      if(unit.reason)missing+=unit.qty;
      else va+=unit.qty*unit.va;
    }
    if(missing)complain(`${missing} units need a maximum input rating, power factor or voltage.`);
    if(unassigned)complain(`${unassigned} powered units are unassigned.`);
    return {target,services,panels,branches,assignments,loads,walls,errors,warnings,over,reserve,missing,unassigned,va,qty};
  }
  // A whole LED wall has one scene ID, but its TRUE1 jumpers connect distinct
  // cabinets. Validate the saved map against the current physical link order
  // before attributing any downstream demand. Keep unrelated AC runs separate.
  function panelFeeds(ctx,led,runs,problems){
    const walls=new Map(),mapped=new Map(),ports=new Map(),uses=new Map();
    for(const p of ctx.state.cable.ports||[])ports.set(p.id,p);
    for(const r of runs){
      const cables=Array.isArray(r?.cables)?r.cables:[];
      for(const c of cables)for(const key of [c?.fromPortId,c?.toPortId])if(key)uses.set(key,(uses.get(key)||0)+1);
      if(!r?.ledWall)continue;
      if(!walls.has(r.ledWall))walls.set(r.ledWall,{plans:[],legs:[]});
      const wall=walls.get(r.ledWall);
      if(r.wallPlan)wall.plans.push(r.wallPlan);
      if(/^Circuit /.test(r.chain)||cables.some(c=>['ac','pc','true1'].includes(c?.profile)))wall.legs.push(r);
    }
    for(const [id,{plans,legs}] of walls){
      const groups=led.get(id)||[],w=groups[0]?.item.led.wall,d=w?.d,plan=plans[0];
      const invalid='LED power mapping changed. Preview and apply this wall again in Cable paths.';
      const byPanel=new Map(legs.map(r=>[r.panel,r]));
      const pin=(c,end,name)=>{
        const key=c[end+'PortId'],p=ports.get(key);
        if(!key)return c[end+'Port']===name;
        return uses.get(key)===1&&p?.deviceId===id&&p.name===name&&p.type==='TRUE1'&&
          p.direction===(end==='from'?'out':'in')&&(!c[end+'Port']||c[end+'Port']===name);
      };
      const label=i=>{
        const xy=d?.panelGrid?.[i-1];
        return Array.isArray(xy)?'R'+(xy[1]+1)+' C'+(xy[0]+1):'';
      };
      let valid=plans.length===1&&w&&plan.size===w.size&&plan.panels===d.qty&&plan.circuits===groups.length&&
        d.panelGrid?.length===d.qty&&legs.length===d.qty&&byPanel.size===d.qty&&(!plan.tilePixels||plan.tilePixels===d.tilePixels);
      if(valid)for(const u of groups){
        const {tiles,n}=u.item.led,chain='Circuit '+n;
        let watts=0,unknown=0;
        for(let j=tiles.length-1;j>=0;j--){
          const tile=tiles[j],r=byPanel.get(tile.index),c=r?.cables?.[0];
          if(!r?.jumper||r.chain!==chain||r.from?.id!==id||r.to?.id!==id||r.cables?.length!==1||
            c?.profile!=='true1'||+(c.qty??1)!==1||!label(tile.index)||
            !pin(c,'from',j?label(tile.index-1)+' Power out':chain)||!pin(c,'to',label(tile.index)+' Power in')){
            valid=false;break;
          }
          if(!tile.w||tile.w>10000||tile.w<w.wFloor||tile.w/w.pf+1e-7<w.vaFloor)unknown++;
          watts+=tile.w;
          const missing=unknown||w.stale||!w.volts||!w.pf||w.pf>1||!Number.isFinite(watts/w.pf/w.volts);
          mapped.set(r,{device:d,name:d.name,volts:w.volts,amps:missing?0:watts/w.pf/w.volts,
            known:missing?0:tiles.length-j,unknown:missing?tiles.length-j:0,estimated:!w.confirmed,linkLimit:w.limit});
        }
        if(!valid)break;
      }
      if(!valid){
        problems.push((d?.name||id)+' · '+invalid);
        for(const r of legs)mapped.set(r,{device:d,name:d?.name||id,known:0,unknown:1,problem:invalid});
      }
    }
    return mapped;
  }
  // Cable direction describes physical downstream demand only. The breaker
  // schedule uses explicit assignments and is never changed by a drawn route.
  function cableLoads(ctx,loads,target,problems=[]){
    const devices=new Map((ctx.scene?.devices||[]).map(a=>[a.id,a]));
    const products=new Map(loads.map(o=>[o.key,o]));
    const led=new Map();
    for(const u of loads)if(u.item?.led){
      const key=u.item.led.wall.d.id;
      if(!led.has(key))led.set(key,[]);
      led.get(key).push(u);
    }
    const nodes=new Map(),links=[];
    function node(end){
      const id=typeof end?.id==='string'?end.id:'';
      const d=id&&devices.get(id);
      // Free points have no persistent device identity and must never join
      // unrelated home runs just because they have the same text label.
      if(id&&nodes.has(id))return nodes.get(id);
      const n={id,device:d,name:d?.name||end?.name||'Free point',incoming:[],outgoing:0,
        amps:0,known:0,volts:0,unknown:0,mixed:false,ambiguous:false,estimated:false,grouped:false};
      nodes.set(id||Symbol(),n);
      const groups=led.get(id);
      const unit=groups?.[0]||products.get(d?.key);
      if(groups?.length>1){n.grouped=true;n.unknown++;}
      else if(!d||!unit||unit.reason||unit.passive||!unit.amps||unit.triple||!units(d.qty))n.unknown++;
      else {
        n.amps=unit.amps*(groups?1:d.qty);n.volts=unit.volts;n.known=1;
        if(groups&&!unit.item.led.wall.confirmed)n.estimated=true;
      }
      return n;
    }
    const runs=ctx.state.cable?.runs;
    if(!Array.isArray(runs))return [];
    const feeds=panelFeeds(ctx,led,runs,problems);
    for(const r of runs)if(Array.isArray(r?.cables))for(const c of r.cables){
      if(!['ac','pc','true1'].includes(c?.profile))continue;
      if(feeds.has(r)){
        const b=feeds.get(r);
        links.push({a:{device:b.device,name:b.name,incoming:[]},b,c,r,panel:true});
        continue;
      }
      const a=node(r.from),b=node(r.to);
      const link={a,b,c,r};
      a.outgoing++;b.incoming.push(link);links.push(link);
      if(+c.qty>1||b.incoming.length>1)b.ambiguous=true;
    }
    // Roll up leaves first, so a long chain is linear and never recurses.
    // Unprocessed nodes lead into cycles and have no usable chain estimate.
    const ready=[...nodes.values()].filter(n=>!n.outgoing);
    for(let pos=0;pos<ready.length;pos++){
      const b=ready[pos];
      for(const {a} of b.incoming){
        if(b.ambiguous)a.ambiguous=true;
        if(b.mixed||a.volts&&b.volts&&a.volts!==b.volts)a.mixed=true;
        if(!a.volts)a.volts=b.volts;
        a.amps+=b.amps;
        a.known+=b.known;
        a.unknown+=b.unknown;
        a.estimated||=b.estimated;
        a.grouped||=b.grouped;
        if(!--a.outgoing)ready.push(a);
      }
    }
    return links.map(({a,b,c,r,panel})=>{
      const lead=positive(c.maxAmps),limit=b.linkLimit?Math.min(lead||Infinity,b.linkLimit):lead,errors=[],warnings=[];
      if(b.problem)errors.push(b.problem);
      if(b.outgoing)errors.push('Loop in power chain');
      if(b.ambiguous)errors.push('Multiple feeds or parallel leads need separate mapping');
      const mixed=b.mixed||a.incoming.length&&a.volts&&b.volts&&a.volts!==b.volts;
      if(mixed)errors.push('Conflicting equipment voltages');
      if(!a.device)warnings.push('Confirm source');
      if(!b.device)warnings.push('Connect the destination to equipment');
      if(b.grouped)warnings.push('Multiple LED groups omitted. Check each feed in LED panels');
      if(b.unknown)warnings.push(b.unknown+' downstream object(s) lack a single verified input');
      if(b.estimated)warnings.push('Estimated panel data');
      if(!lead)warnings.push('Enter a verified lead and connector limit');
      if(panel&&!b.linkLimit&&!b.problem)warnings.push('Enter the panel link limit in LED panels');
      const usable=!b.outgoing&&!b.ambiguous&&!mixed&&b.known>0;
      const amps=usable?b.amps:null;
      const over=usable&&limit>0&&amps>limit+1e-8;
      const reserve=usable&&!over&&target>0&&limit>0&&amps>limit*target/100+1e-8;
      if(over)errors.unshift('Downstream load exceeds entered limit');
      if(reserve)warnings.unshift('Above planning target');
      const name=r.name||a.name+' to '+b.name;
      return {name,routeId:r.id,from:a.name,to:b.name,fromPort:c.fromPort,toPort:c.toPort,profile:c.profile,
        volts:usable?b.volts:0,limit,amps,known:usable?b.known:0,unknown:b.unknown,over,reserve,
        result:[...errors,...warnings].join(' · ')||'Below entered threshold',level:errors.length?'error':warnings.length?'warn':''};
    });
  }
  function analysis(ctx) {
    const x=evaluate(state(ctx),showLoads(ctx));
    x.chains=cableLoads(ctx,x.loads,x.target,x.errors);
    for(const row of x.chains)if(row.level)
      (row.level==='error'?x.errors:x.warnings).push('Power cable · '+row.name+' · '+row.result);
    return x;
  }
  function issues(ctx) {
    const x=analysis(ctx);
    return [...x.errors.map(message=>({level:"error",message})),...x.warnings.map(message=>({level:"warn",message}))];
  }



  function parentAllowed(parent,p) {
    const need=p.model?.systems?.length===1 ? (p.model.systems[0]==="wye"?3:2) :
      p.model?.id.startsWith("PLR-PS")?1:0;
    if(need && parent.ref.poles!==need)return false;
    return parent.ref.poles!==2 || p.ref.branches.every(b=>b.poles===2);
  }

  // Place largest known loads first. Fill only previously unassigned quantities
  // and leave the rest on the checklist when no complete path has room.
  function balance(data,items,uid,only="",wallId="") {
    const x=evaluate(data,items);
    if(x.errors.length || !x.target)return {added:0,blocked:true};
    const candidates=x.branches.filter(c=>!c.child && c.panel.service?.valid &&
      c.path.every(cell=>cell.valid&&cell.limit));
    const pending=x.loads.filter(u=>(!only||only===u.key)&&(!wallId||u.item.led?.wall.d.id===wallId)&&!u.passive&&!u.reason&&u.qty>u.assigned);
    pending.sort((a,b)=>b.amps-a.amps||String(a.name).localeCompare(String(b.name)));
    let added=0;
    for(const u of pending) {
      const choices=candidates.filter(c=>compatible(u,c));
      for(let remaining=u.qty-u.assigned;remaining>0;remaining--) {
        let best=null,bestScore=Infinity;
        for(const c of choices) {
          // Auto-patch a dedicated breaker for each LED group. A technician
          // may explicitly share a breaker after checking the aggregate amps.
          if((u.item.led&&(c.busy||c.members.length))||c.reservedLED||c.members.some(a=>a.unit?.item.led))continue;
          let penalty=0;
          for(const cell of c.path) {
            const fraction=(cell.amps+u.amps)/cell.limit;
            if(fraction>x.target/100+1e-10){penalty=Infinity;break;}
            penalty+=fraction*fraction;
          }
          if(penalty<bestScore){ bestScore=penalty; best=c; }
        }
        if(!best)break;
        const ref=data.assignments.find(a=>a.key===u.key&&a.branch===best.ref.id);
        if(ref)ref.qty=units(ref.qty)+1;
        else data.assignments.push({id:uid(),key:u.key,name:u.name,branch:best.ref.id,qty:1});
        addAtPaths(best,u.amps);
        best.busy=true;
        if(u.item.led)best.reservedLED=true;
        added++;
        // Keep pathological imports from monopolizing the browser thread.
        if(added>=20000)return {added,limited:true};
      }
    }
    return {added};
  }

  const safeCSV=v=>typeof v==="string"&&/^[\s\u0000]*[=+\-@]/.test(v)?"'"+v:v;
  function ledCheck(x,u,patch) {
    const w=u.item.led.wall, c=patch?.c;
    const cells=c?.path||[];
    if(u.reason)return [u.reason,"warn"];
    if(u.item.led.tiles.some(p=>p.w<w.wFloor||p.w/w.pf+1e-7<w.vaFloor))return ["Below inventory rating","bad"];
    if(w.limit&&u.amps>w.limit+1e-8)return ["Over link limit","bad"];
    if(patch?.problem||u.assigned>1)return [patch?.problem||"Duplicate patch","bad"];
    if(cells.some(l=>status(l,x.target)==="over"))return ["Over breaker or feed","bad"];
    if(!c)return ["Unassigned","warn"];
    if(cells.some(l=>status(l,x.target)==="unknown"))return ["Unknown limits","warn"];
    if(w.limit&&u.amps>w.limit*x.target/100+1e-8||cells.some(l=>status(l,x.target)==="reserve"))return ["Above target","warn"];
    if(!w.limit||!w.confirmed||w.stale||!c.panel.ref.checked||!c.panel.service?.valid||c.panel.trunk&&!c.panel.trunk.panel.ref.checked)return ["Draft","warn"];
    return [c.members.length>1?"Shared circuit":"Within target",c.members.length>1?"warn":"ok"];
  }
  function ledRows(x){
    const rows=[["Wall","Device ID","Link","Grid (1-based)","W per panel","Rating","True PF","Volts","Panel A","Group","Panels in group","Group watts","Group A","Link limit A","Service","Distro","Breaker","Phase","Breaker A incl. other loads","Breaker limit A","Target %","Review"]];
    const patches=new Map(x.assignments.map(a=>[a.unit?.key,a]));
    for(const u of x.loads.filter(o=>o.item.led)){
      const {wall,tiles,n}=u.item.led, a=patches.get(u.key),c=a?.c;
      for(const tile of tiles)rows.push([wall.d.name,wall.d.id,tile.index,tile.id,tile.w||"",wall.confirmed?"User confirmed":"Estimate",wall.pf||"",wall.volts||"",
        !tile.w||tile.w>10000||!wall.volts||!wall.pf||wall.pf>1?"":format(tile.w/wall.pf/wall.volts),n,tiles.length,u.value||"",u.reason?"":format(u.amps),
        wall.limit||"",c?.panel.service?.ref.name,c?.panel.ref.name,c?.ref.label,c?.phase,c?format(c.amps):"",c?.limit||"",x.target,ledCheck(x,u,a)[0]]);
    }
    return rows.map(row=>row.map(v=>safeCSV(v??"")));
  }
  function exportRows(x) {
    const rows=[["Section","Service","Distro","Model","Breaker / Leg","Phase","Volts","A limit","A planned","Planning target %","Load","Qty","VA per unit","A per unit per line","Result","Product source","Existing A included"]];
    function result(cell) {
      return {over:"OVER LIMIT",reserve:"Above target",within:"Within target",unknown:"Unknown limit or map"}[status(cell,x.target)];
    }
    for(const s of x.services)for(const [leg,cell] of Object.entries(s.legs))
      rows.push(["Service incl. existing",s.ref.name,"",s.ref.hub?"PLR-SKB01":"",leg,"",s.sys.name,cell.limit||"",format(cell.amps),x.target,"","","","",result(cell),s.ref.hub?catalog[0].source:"",s.ref.prior?.[s.sys.legs.indexOf(leg)]??0]);
    for(const p of x.panels){
      for(const [leg,cell] of Object.entries(p.legs))rows.push(["Distro",p.service?.ref.name,p.ref.name,p.ref.model,leg,"","",cell.limit||"",format(cell.amps),x.target,p.trunk?`From ${p.trunk.name}`:"Direct","","","",result(cell),p.model?.source]);
      for(const c of p.circuits)rows.push(["Breaker",p.service?.ref.name,p.ref.name,p.ref.model,c.ref.label,c.phase,c.volts,c.limit||"",format(c.amps),x.target,c.child?`To ${c.child.ref.name}`:"","","","",result(c)+(p.ref.checked?"":" • provisional"),p.model?.source]);
    }
    for(const {ref,c,unit,problem} of x.assignments)rows.push(["Load",c?.panel.service?.ref.name,c?.panel.ref.name,c?.panel.ref.model,c?.ref.label,c?.phase,c?.volts,c?.limit||"",problem?"":format(unit.amps*ref.qty),x.target,unit?.name||ref.name,ref.qty,unit?.va?format(unit.va):"",unit?.amps?format(unit.amps):"",problem||"Included",""]);
    for(const u of x.loads.filter(u=>!u.passive && (u.assigned<u.qty||u.reason)))rows.push(["Open load","","","","","",u.volts||"","","",x.target,u.name,Math.max(0,u.qty-u.assigned),u.va?format(u.va):"",u.amps?format(u.amps):"",u.reason||"Unassigned",""]);
    for(const u of x.loads.filter(u=>u.passive))rows.push(["Excluded","","","","","","","","",u.name,u.qty,"","","No mains",""]);
    for(const leg of x.chains||[])rows.push(["Cable chain",leg.from,leg.to,leg.profile,leg.name,"",leg.volts||"",leg.limit||"",
      leg.amps===null?"":format(leg.amps),x.target,[leg.fromPort,leg.toPort].filter(Boolean).join(" to "),leg.known,"","",leg.result,"",""]);
    for(const msg of x.errors)rows.push(["ERROR",msg]);
    for(const msg of x.warnings)rows.push(["REVIEW",msg]);
    rows.push(["Scope","Conservative magnitude sums by leg. Missing, unassigned and incompatible loads omitted. Requires qualified venue and electrical review."]);
    return rows.map(row=>Array.from({length:rows[0].length},(_,i)=>safeCSV(row[i]??"")));
  }


  function render(root,ctx) {
    const displayUnits=Units.forScene(ctx);

    const data=state(ctx,true),esc=v=>ctx.esc(String(v??""));
    const uid=()=>ctx.uid();
    let view=data.panels.length?"loads":"distribution",selectedPanel=data.panels[0]?.id||"",
      selectedService=data.panels[0]?.service||data.services[0]?.id||"", modelId="PLR-SKB13",
      expanded="",filter="all",search="",showAdd=!data.panels.length,notice="",auditOpen=false;
    if(ctx.openCableLoads){view="chains";delete ctx.openCableLoads;}
    let x,p,s,wallId="",tileNumber=1,groupPage=0;
    if(ctx.openLEDWall){view="led";wallId=ctx.openLEDWall;delete ctx.openLEDWall;}
    const opt=(value,label,current)=>`<option value="${esc(value)}"${String(value)===String(current)?" selected":""}>${esc(label)}</option>`;
    const field=(label,control)=>`<label class="field"><span>${esc(label)}</span>${control}</label>`;
    const btn=(act,label,id="",cls="small",disabled=false)=>`<button type="button" class="${cls}" data-act="${act}" data-key="${esc(id)}"${disabled?" disabled":""}>${esc(label)}</button>`;
    const attrs=(field,key,aria)=>` data-pw="${field}" data-key="${esc(key)}" aria-label="${esc(aria)}"`;
    const num=(field,key,aria,value,opts="")=>`<input type="number" ${attrs(field,key,aria)} min="0" step="any" value="${esc(value)}" placeholder="?" ${opts}>`;
    const text=(field,key,aria,value)=>`<input type="text" ${attrs(field,key,aria)} value="${esc(value)}" maxlength="72">`;
    const select=(field,key,aria,current,values,opts="")=>`<select ${attrs(field,key,aria)} ${opts}>${values.map(([value,name])=>opt(value,name,current)).join("")}</select>`;
    const link=(url,label)=>url?`<a href="${esc(url)}" target="_blank" rel="noopener noreferrer">${esc(label)} ↗</a>`:"";
    const msg=(message,kind="warn")=>`<span class="pill ${kind}">${esc(message)}</span>`;
    const ratingFor=key=>data.ratings.find(r=>r.key===key);
    const loadByKey=key=>x.loads.find(r=>r.key===key);
    const modes=[["distribution","1  ·  Service & distros"],["led","LED panels"],["chains","Cable chains"],["loads","2  ·  Loads & patch"],["schedule","3  ·  Circuit schedule"]];
    function meter(cell) {
      const flag=status(cell,x.target), percent=cell.limit?cell.amps/cell.limit*100:0;
      const style=flag==="over"?"bad":flag==="within"?"":"warn";
      const detail=({over:"Over limit",reserve:"Above target",within:"Within target",unknown:"Check limit"})[flag];
      return `<div class="pw-meter ${style}" title="${detail}">
        <div><b>${format(cell.amps)}</b> / ${cell.limit||"?"} A
        ${flag==="within"?`<small>${Math.round(percent)}%</small>`:`<small>${detail}</small>`}</div>
        <progress aria-label="${esc(cell.name)} load in amps" value="${Math.min(100,percent)}" max="100"></progress></div>`;
    }
    function legMeters(node) {
      return `<div class="pw-legs">${Object.entries(node.legs).map(([leg,cell])=>`<div><strong>${leg}</strong>${meter(cell)}</div>`).join("")}</div>`;
    }
    function chainsPane(){
      return `<section class="card pw-section">
        <div class="row pw-split"><h2>Power cable chains</h2>${btn("cables","Edit cable paths")}</div>
        <p>Follow the feed from output to input. Each row counts the receiving device and its downstream equipment. The total uses the input ratings from Loads &amp; patch and LED panels.</p>
        <p class="muted">Set the lowest verified current limit for each lead and both connections in Cable paths. Missing loads make a reading incomplete. Check fixture thru limits, maximum device count, voltage drop, inrush and equipment compatibility separately. Patch the breaker under Loads &amp; patch.</p>
        ${!x.chains.length?'<p>Draw a powerCON, TRUE1 or Edison link in 3D or choose one under Cable paths.</p>':`<div class="scroll"><table>
          <thead><tr><th>Route</th><th>From</th><th>To</th><th>Input</th><th>Downstream</th><th>Limit</th><th>Check</th></tr></thead>
          <tbody>${x.chains.map(c=>`<tr><td>${esc(c.name)}</td><td>${esc(c.from)}<small>${esc(c.fromPort||'')}</small></td>
            <td>${esc(c.to)}<small>${esc(c.toPort||'')}</small></td><td>${c.volts?format(c.volts)+' V':'—'}</td>
            <td>${c.amps===null?'Unknown':(c.unknown?'At least ':'')+format(c.amps)+' A'}</td>
            <td>${c.limit?format(c.limit)+' A':'Unknown'}</td><td class="${c.level==='error'?'bad':c.level?'warn':'ok'}">${esc(c.result)}</td></tr>`).join('')}</tbody></table></div>`}
      </section>`;
    }
    function headline() {
      const bad=x.errors.length, warn=x.warnings.length;
      const kpi=(name,count,style="")=>`<div><span>${name}</span><strong class="${style}">${esc(count)}</strong></div>`;
      return `<div class="row pw-split"><div><h1>Power distribution</h1>
        <p class="muted">Plan shared feeds, enter maximum input ratings and check each breaker and line.</p></div>
        ${btn("study","Drop and surge")}${btn("csv","Export schedule CSV","","")}</div>
        <section class="card pw-summary">
          ${kpi("Known demand",format(x.va/1000)+" kVA")}
          ${kpi("Missing data",x.missing,x.missing?"warn":"")}
          ${kpi("Unassigned",x.unassigned,x.unassigned?"warn":"")}
          ${kpi("Over target",x.reserve.length+x.chains.filter(c=>c.reserve).length,x.reserve.length||x.chains.some(c=>c.reserve)?"warn":"")}
          ${kpi("Over limit",x.over.length+x.chains.filter(c=>c.over).length,x.over.length||x.chains.some(c=>c.over)?"bad":"")}
          ${field("Planning target %",num("target","","Planning target %",data.target,'max="100"'))}
        </section>
        <div class="row pw-split">
          <div class="row pw-modes">${modes.map(([id,label])=>btn("view",label,id,view===id?"primary":"")).join("")}</div>
          ${msg(bad?`${bad} errors · ${warn} open checks`:warn?`${warn} open checks`:!x.qty?"No powered loads":"Within entered limits",bad?"bad":warn||!x.qty?"warn":"ok")}
        </div>
        ${(bad||warn)?`<details class="pw-audit" ${auditOpen?"open":""}><summary class="${bad?"bad":"warn"}">${esc((x.errors[0]||x.warnings[0]))}${bad+warn>1?`  ·  View all ${bad+warn}`:""}</summary>
          <ul>${x.errors.map(e=>`<li class="bad">${esc(e)}</li>`).join("")}${x.warnings.map(w=>`<li class="warn">${esc(w)}</li>`).join("")}</ul></details>`:""}
        <div role="status" class="pw-message">${esc(notice)}</div>`;
    }
    function service() {
      if(!s)return "";
      const ref=s.ref, members=x.panels.filter(p=>p.service===s),locked=members.length>0||ref.hub;
      return `<section class="card pw-section">
        <div class="row pw-split"><h2>Venue service</h2><div class="row">
          ${x.services.length>1?select("servicePicker","","Select service",ref.id,x.services.map(v=>[v.ref.id,v.ref.name])):""}
          ${btn("addService","+ Service")}
          ${x.services.length>1&&!members.length?btn("deleteService","Remove",ref.id,"small danger"):""}
        </div></div>
        <div class="row pw-fields">
          ${field("Service name",text("serviceName",ref.id,"Service name",ref.name))}
          ${field("Supply",select("sys",ref.id,"Supply",ref.sys,Object.entries(systems).map(([k,v])=>[k,v.name]),locked?"disabled":""))}
          ${field("Limit A / leg",num("serviceCap",ref.id,"Service amperes per leg",ref.cap))}
          ${[...s.sys.legs].map((leg,i)=>field(`${leg} existing A`,num("prior",i,`Existing amps on ${leg}`,ref.prior?.[i]??0))).join("")}
        </div>
        ${legMeters(s)}
        ${ref.sys==="wye"?`<div class="row"><label class="pw-check"><input type="checkbox" ${attrs("hub",ref.id,"Include SKB01")} ${ref.hub?"checked":""}>Include Whirlwind PLR-SKB01 feeder splitter</label>
          <span class="muted">4 cam sets · 400 A shared bus · ${link(catalog[0].source,"Specs")}</span></div>`:""}
        <p class="muted">Use one service for all distros sharing a supply. Enter existing draw outside this show. ${locked?"Add a service for a different supply type.":""}</p>
      </section>`;
    }
    function panelTabs() {
      return `<div class="row pw-split"><div class="row">${x.panels.filter(v=>v.service===s||!v.service).map(v=>{
        const bad=[...v.circuits,...Object.values(v.legs)].some(cell=>status(cell,x.target)==="over");
        return btn("panel",`${v.ref.name}${bad?" · OVER":!v.ref.checked?" · draft":""}`,v.ref.id,v===p?"primary small":bad?"small danger":"small");
      }).join("")||"<h3>Add the first distro on this service</h3>"}</div>${btn("toggleAdd",showAdd?"Hide catalog":"+ Distro","","",!p)}</div>`;
    }
    function catalogCard() {
      if(!showAdd&&p)return "";
      const kits=catalog.filter(k=>!k.hub&&(!k.systems||k.systems.includes(s.ref.sys)));
      const k=kits.find(k=>k.id===modelId)||kits[0];
      modelId=k.id;
      return `<section class="card pw-catalog pw-section"><div class="row pw-fields">
        ${field("Distro profile",select("kit","","Select distro",k.id,kits.map(kit=>[kit.id,kit.id==="Custom"?"Custom panel":`Whirlwind ${kit.id}${kit.custom?" · custom":""}`])))}
        <div class="pw-fill"><strong>${esc(k.outputs)}</strong>
        <p class="muted">${k.groups.map(([p,n,a])=>`${n} × ${a} A ${p}P`).join(" · ")}${k.lbs?` · ${displayUnits.fmt(k.lbs*.45359237,"mass")} · `:""}${link(k.source,"Whirlwind specs")}</p></div>
        ${btn("addPanel","Add to service","","primary")}
      </div>
      <p class="muted">Each distro appears in inventory. Profiles match the selected supply. SKB07 appears on split phase, SKB01 under 3Φ service. Custom PLR and PLD racks use your own breaker schedule.</p></section>`;
    }



    function panelCard() {
      if(!p)return "";
      const ref=p.ref,kit=p.model;
      const possible=x.branches.filter(c=>c.panel!==p && c.panel.service===p.service && !c.panel.ref.parent && parentAllowed(c,p)
        && (!c.child||c.child===p) && !c.members.length);
      const parentChoices=[["","Service feed"],...possible.map(c=>[c.ref.id,`${c.name} (${c.phase}, ${c.limit} A)`])];
      if(ref.parent&&!possible.some(c=>c.ref.id===ref.parent))parentChoices.push([ref.parent,"Invalid upstream · change"]);
      return `<section class="card pw-section">
        <div class="row pw-split"><div><h2>${kit?.id==="Custom"?"": "Whirlwind "}${esc(ref.model)}</h2>
          <p class="muted">${esc(kit?.outputs)} ${link(kit?.source,"Specs")}</p></div>
          ${btn("deletePanel","Remove distro",ref.id,"small danger")}</div>
        <div class="row pw-fields">
          ${field("Distro name",text("panelName",ref.id,"Distro name",ref.name))}
          ${field("Feed A / leg",num("feed",ref.id,"Distro feed limit in amps per leg",ref.feed))}
          ${field("Upstream",select("trunk",ref.id,"Upstream",ref.parent,parentChoices,p.circuits.some(c=>c.child)?"disabled":""))}
          ${btn("loads","Assign equipment →","","primary")}
        </div>
        ${legMeters(p)}
        <div class="pw-note"><label class="pw-check"><input type="checkbox" ${attrs("verified",ref.id,"Verified schedule")} ${ref.checked?"checked":""}>I checked these phase assignments, outlet groups and limits against the actual hardware.</label>
          <p>Default phases and labels are placeholders. Multiple sockets can share a breaker. Enter the lowest applicable limit on each path. Subfeeds need a dedicated breaker and a verified phase and neutral map.</p></div>
        <div class="row pw-split"><h3>Breaker map · ${ref.branches.length} circuits</h3>
          ${kit?.custom?`<div class="row">${field("Count",`<input type="number" min="1" max="60" step="1" data-count value="1">`)}
           ${field("Poles",select("newPoles","","New breaker poles",1,[1,2,3].filter(n=>phaseSet(s.sys,n).length).map(n=>[n,n+"P"])))}
           ${field("Limit A",`<input type="number" min="0" step="any" placeholder="?" data-cap>`)}${btn("addCircuit","+ Breakers")}</div>`:""}
        </div>
        ${breakers(p,true)}</section>`;
    }
    function breakers(panel,edit) {
      const sys=panel.service?.sys||systems.wye;
      const raw=panel.ref, kit=panel.model;
      if(!panel.circuits.length)return `<p class="warn">Add rated breakers to this panel to assign equipment.</p>`;
      return `<div class="scroll pw-circuits" data-scroll="${esc(panel.ref.id)}"><table><thead><tr><th>Breaker</th><th>Phase</th><th>Input</th><th>Limit A</th><th>Per line</th><th>Assignments</th>${edit&&kit?.custom?"<th>Remove</th>":""}</tr></thead><tbody>
        ${panel.circuits.map(c=>{
          const b=c.ref,tag=`${raw.name} ${b.label}`;
          const display=c.child?`Feeds ${esc(c.child.ref.name)}`:c.members.map(a=>`<div class="row pw-split">
            <span class="${a.problem?"bad":""}">${esc(a.ref.qty)} × ${esc(a.unit?.name||a.ref.name||"Removed product")}${a.problem?" · "+esc(a.problem):""}</span>${btn("unassign","Unpatch",a.ref.id)}</div>`).join("")||"<span class='muted'>Open</span>";
          return `<tr><td>${edit?text("branchLabel",b.id,tag+" label",b.label):esc(b.label)}</td>
            <td>${edit?select("phase",b.id,tag+" phase",b.phase,phaseSet(sys,b.poles).map(k=>[k,k])):esc(b.phase)}</td>
            <td>${c.volts} V · ${esc(b.poles)}P</td>
            <td>${edit?num("branchLimit",b.id,tag+" amps",b.limit,kit?.custom?"":`max="${esc(b.ceiling)}"`):esc(b.limit)}</td>
            <td>${meter(c)}</td><td>${display}</td>${edit&&kit?.custom?`<td>${btn("deleteCircuit","Remove",b.id,"small danger")}</td>`:""}</tr>`;
        }).join("")}</tbody></table></div>`;
    }
    const activeWall=()=>x.walls.find(w=>w.d.id===wallId)||x.walls[0];
    const optionsFor=w=>{
      let cfg=position(data.led,w.d.id);
      if(!cfg){cfg={id:w.d.id};data.led.push(cfg);}
      return cfg;
    };
    function ledPane(){
      const w=activeWall();
      if(!w)return '<section class="card pw-section"><h2>LED panel circuits</h2><p class="muted">Place a wall or an individual LED panel in the 3D view to plan its power here.</p></section>';
      const {d,panels}=w;
      wallId=d.id;
      const groups=x.loads.filter(u=>u.item.led?.wall===w);
      tileNumber=Math.min(tileNumber,panels.length);
      const tile=panels[tileNumber-1];
      const patches=new Map(x.assignments.map(a=>[a.unit?.key,a]));
      const assigned=groups.filter(u=>u.assigned).length, overrides=panels.filter(t=>t.edited).length;
      const normal=w.watts&&w.volts&&w.pf&&w.pf<=1?w.watts/w.volts/w.pf:0;
      const fit=normal&&w.limit?Math.floor((w.limit*x.target/100+1e-8)/normal):null;
      const pageSize=30,pages=Math.ceil(groups.length/pageSize);
      groupPage=Math.max(0,Math.min(groupPage,pages-1));
      const visible=groups.slice(groupPage*pageSize,(groupPage+1)*pageSize);
      const countForLink=w.unknown?"Partial watts":"Maximum demand";
      const inputField=(key,label,current,max)=>field(label,num("led-"+key,d.id,label,current||"",'max="'+max+'"'));
      return `<section class="card pw-section">
        <div class="row pw-split"><h2>LED panel circuits</h2>${btn("ledCSV","Export all panels CSV")}</div>
        <div class="row pw-fields">
          ${field("Wall or single cabinet",select("ledWall","","Choose LED wall",d.id,x.walls.map(v=>[v.d.id,v.d.name+" · "+v.panels.length+" panels"])))}
          <span class="pill">${panels.length} installed</span><span class="pill">${countForLink} · ${format(w.totals/1000)} kW</span>
          ${w.confirmed?msg("Ratings confirmed","ok"):msg("Verify estimates")}
        </div>
        <p class="muted">Use maximum AC input per panel and true power factor at this voltage. Group size follows the wall’s installed link order. Enter the lowest current limit for the panel links, connectors and supply cable. Check manufacturer limits for inrush and maximum through-feed count.</p>
        <div class="row pw-fields">
          ${inputField("watts","Max W / panel",w.watts,10000)}
          ${inputField("pf","True PF",w.pf,1)}
          ${inputField("volts","Input V",w.volts,1000)}
          ${inputField("size","Panels / circuit",w.size,4096)}
          ${inputField("limit","Link limit A",w.limit,10000)}
          ${btn("ledDefault","Use scene & stock ratings")}
        </div>
        <div class="pw-hint">${normal?`${format(normal)} A per standard panel${fit==null?"":` · ${fit} standard panels fit the ${x.target}% link target by current alone`}`:"Enter watts, PF and voltage for amps."}
          · ${groups.length} groups · ${assigned} patched</div>
        <div class="pw-tile-editor">
          <div class="row pw-fields">
            ${inputField("tile","Panel number",tileNumber,panels.length)}
            <b>${esc(tile.id)} · group ${Math.ceil(tileNumber/(w.size||panels.length))}</b>
            ${inputField("tileW","This panel W",tile.w,10000)}
            ${btn("ledUndoTile","Use wall rating","","small",!tile.edited)}
            <span class="muted">${overrides} individual overrides</span>
          </div>
          ${w.stale?'<p class="warn">Panel positions have changed. Reset to scene and stock ratings to clear unavailable panel overrides.</p>':""}
        </div>
        <label class="pw-check"><input type="checkbox" ${attrs("led-confirm",d.id,"Confirm maximum ratings")} ${w.confirmed?"checked":""} ${!normal||w.unknown||!w.size||w.stale?"disabled":""}> I checked these panel ratings and group sizes against supplier data.</label>
        <p class="muted">Edits apply to this plan. Changing the group size remaps panel numbers onto existing circuit assignments. Review each group after any change.</p>
      </section>
      <section class="card pw-section">
        <div class="row pw-split"><h2>Assign groups to breakers</h2>
          <div class="row">${btn("view","Service & distros","distribution")}${btn("ledClear","Unpatch this wall")}${btn("ledAuto","Balance this wall",d.id,"primary")}</div>
        </div>
        <p class="muted">Balance reserves one empty compatible breaker per group and checks upstream headroom. Manual choices can share a breaker. Branch current includes every assigned load.</p>
        <div class="scroll" data-scroll="led"><table><thead><tr><th>Group</th><th>Panel links</th><th>Watts</th><th>Group A</th><th>Service · distro · breaker</th><th>Branch A / limit</th><th>Review</th></tr></thead><tbody>
        ${visible.map(u=>{
          const {tiles,n}=u.item.led,a=patches.get(u.key),c=a?.c;
          const options=x.branches.filter(v=>compatible(u,v)||v===c).map(v=>[v.ref.id,`${v.panel.service?.ref.name||"?"} · ${v.name} · ${v.phase} · ${v.limit} A`]);
          if(a&&!c)options.push([a.ref.branch,"Missing breaker"]);
          return `<tr><td>${n}</td><td>${tiles[0].index}–${tiles[tiles.length-1].index}<small>${tiles.length} panels</small></td>
            <td>${u.value||"—"}</td><td>${u.reason?"—":format(u.amps)}</td>
            <td>${select("ledPatch",u.key,"Breaker for group "+n,a?.ref.branch||"",[["",options.length?"Unassigned":"No matching breaker"],...options])}</td>
            <td>${c?format(c.amps)+" / "+c.limit:"—"}</td><td>${msg(...ledCheck(x,u,a))}</td></tr>`;
        }).join("")}</tbody></table></div>
        <div class="row">${pages>1?btn("ledPrev","Previous","","small",!groupPage)+"Page "+(groupPage+1)+" / "+pages+btn("ledNext","Next","","small",groupPage===pages-1):""}
          <span class="push">${btn("view","Review circuit schedule","schedule","primary")}</span></div>
      </section>`;
    }
    function rowPatch(u) {
      const candidates=x.branches.filter(c=>compatible(u,c));
      const remaining=Math.max(0,u.qty-u.assigned);
      const patches=x.assignments.filter(a=>a.unit===u);
      const info=c=>{
        const available=c.path.every(l=>l.valid&&l.limit)?Math.max(0,Math.min(...c.path.map(l=>l.limit*x.target/100-l.amps))):null;
        return `${c.name} · ${c.phase} · ${available==null?"Check limits":Math.floor((available+1e-8)/u.amps)+" fit target"}`;
      };
      return `<tr data-line="${esc(u.key)}" class="pw-expanded"><td colspan="7">
        <div class="pw-section"><strong>${esc(u.name)} · ${remaining} unassigned</strong>
        ${patches.map(a=>`<div class="row">
          <span class="${a.problem?"bad":""}">${esc(a.c?.name||"Missing breaker")} · ${esc(a.ref.qty)} units · ${a.problem?esc(a.problem):format(u.amps*a.ref.qty)+" A"}</span>
          ${btn("unassign","Unpatch",a.ref.id)}</div>`).join("")}
        ${remaining>0&&!u.passive&&!u.reason?candidates.length?`<div class="row pw-fields">
          ${field("Breaker",select("destination",u.key,"Destination breaker","",candidates.map(c=>[c.ref.id,info(c)])))}
          ${field("Quantity",`<input type="number" data-qty min="1" step="1" max="${remaining}" value="1">`)}
          ${btn("patch","Assign",u.key,"primary")}${btn("auto","Balance this item",u.key)}
          </div><p class="muted">Manual placement can exceed limits. Review the highlighted breakers before proceeding.</p>`:
          `<p class="warn">No compatible branch. Add a matching service or breaker on the distribution tab.</p>`:""}
        </div></td></tr>`;
    }
    function loadsPane() {
      const invalid=x.assignments.filter(a=>!a.c||!a.unit);
      return `<section class="card pw-section"><div class="row pw-split">
          <h2>Equipment ratings</h2><div class="row">${btn("inventory","Edit inventory")}${btn("auto","Balance unassigned","","primary")}</div>
        </div>
        <p class="muted">Use maximum mains input per unit at the chosen voltage. Enter true power factor for watts. Choose No mains for passive gear. Confirm every manufacturer rating. Each edit applies to this show.</p>
        <div class="row">
          <input type="search" aria-label="Find product" placeholder="Find a product or category" value="${esc(search)}" data-find>
          ${select("filter","","Rating filter",filter,[["all","All gear"],["missing","Needs ratings"],["open","Unassigned"],["active","Powered"],["off","No mains"]])}
          <span class="muted" data-count-line></span>
          <div class="row push">${select("batch","","Set missing input voltages","",[["","Missing inputs…"],...inputs.slice(1)])}
          ${btn("batch","Apply to visible")}</div>
        </div>
        <div class="scroll pw-loads" data-scroll="products"><table>
          <thead><tr><th>Product · count</th><th>Basis</th><th>Each</th><th>True PF</th><th>Input</th><th>Unit load</th><th>Patch</th></tr></thead>
          <tbody>
          ${x.loads.map(u=>{
            const stock=u.mode==="stock"||u.mode==="stockW", r=ratingFor(u.key)||{};
            if(u.item.led)return `<tr data-line="${esc(u.key)}">
              <td><b>${esc(u.name)}</b><small>LED group</small></td><td>${btn("ledEdit","Edit panels",u.item.led.wall.d.id)}</td>
              <td>${u.value||"—"} W</td><td>${u.pf||"—"}</td><td>${u.volts||"—"} V</td>
              <td>${u.reason?esc(u.reason):format(u.amps)+" A"}</td><td>${btn("ledEdit",u.assigned+" / 1",u.item.led.wall.d.id)}</td></tr>`;
            return `<tr data-line="${esc(u.key)}">
              <td><b>${esc(u.name)}</b><small>${esc(u.item.category)} · ${u.qty} required</small></td>
              <td>${select("unit",u.key,u.name+" basis",u.mode,ratingTypes)}</td>
              <td>${u.passive?"—":stock?u.value||"Unknown":num("value",u.key,u.name+" input value",r.value||"")}${stock&&u.value?"<small>"+esc(globalThis.TSAVEngineering?.evidence(ctx,u.key,u.watts?"watts":"va",u.value)||"Unclassified")+"</small>":""}</td>
              <td>${u.watts?num("pf",u.key,u.name+" true power factor",r.pf||"",'max="1"'):"—"}</td>
              <td>${u.passive?"—":select("input",u.key,u.name+" voltage",u.input,inputs)}</td>
              <td>${u.passive?"No AC":u.reason?`<span class="warn">${esc(u.reason)}</span>`:`<b>${format(u.amps)} A</b><small>${format(u.va)} VA</small>`}</td>
              <td>${u.passive&&!u.assigned?"Excluded":btn("expand",`${u.assigned} / ${u.qty} ${expanded===u.key?"▴":"▾"}`,u.key,u.assigned>u.qty?"small danger":"small",!!u.reason&&!u.assigned)}</td>
            </tr>${expanded===u.key?rowPatch(u):""}`;
          }).join("")}</tbody></table></div>
        <p class="muted">Choose a count in Patch to split a product across circuits. Balance places rated units on compatible lines within target and preserves manual assignments. It uses the current phase map, including draft values, across all distros.</p>
        ${invalid.map(a=>`<div class="row bad">${esc(a.ref.name||"Removed product")} · ${esc(a.problem)} ${btn("unassign","Unpatch",a.ref.id)}</div>`).join("")}
        <div class="row pw-split">${btn("clear","Clear all assignments","","small danger",!x.assignments.length)}
          ${btn("view","Review schedule →","schedule","primary")}</div></section>`;
    }
    function schedule() {
      return `<div class="row pw-split"><h2>Circuit schedule</h2>${btn("view","Edit assignments","loads")}</div>
        ${x.services.map(v=>`<section class="card pw-section"><div class="row pw-split">
        <h2>${esc(v.ref.name)} · ${esc(v.sys.name)}</h2>${btn("service","Edit source",v.ref.id)}</div>
        ${legMeters(v)}${x.panels.filter(panel=>panel.service===v).map(panel=>`
          <div class="row pw-split"><div class="row"><h3>${esc(panel.ref.name)}</h3>${panel.ref.checked?"":msg("Draft map")}
          <span class="muted">${panel.trunk?`From ${esc(panel.trunk.name)}`:"Direct feed"}</span></div>
          ${btn("edit","Edit breaker map",panel.ref.id)}</div>${legMeters(panel)}${breakers(panel,false)}`).join("")}</section>`).join("")}`;
    }



    function scopeInfo() {
      return `<aside class="pw-foot"><b>Planning screen only.</b> A qualified electrician must verify the supply, phase map, protection, conductor ratings, grounding, temporary installation and actual load. 
        <details><summary>How the numbers work</summary>
        <p>The editable planning percentage reserves headroom. The over-limit count uses the full entered limits. Unknown, incompatible and unassigned draws do not enter line totals. Known demand includes rated items still awaiting assignment.</p>
        <p>Use input VA = W ÷ true PF. Single-phase A = VA ÷ V. Balanced 3Φ A per line = VA ÷ (√3 × line voltage). Line-to-line loads count their current against both lines. The screen adds RMS magnitudes with no cancellation, diversity or dimmer discount. The result can overstate simultaneous current.</p>
        <p>Model each shared supply once. Use direct feeds or one dedicated upstream breaker per subfeed, with a common verified leg reference. The highest loaded leg is shown on multipole subfeeds. The map does not determine connector fit, pinout or cable rating. Verify neutral currents, inrush, harmonics, voltage drop, duty, individual sockets, through feeds and shared outlets separately.</p>
        <p>${link("https://www.whirlwindusa.com/product-subcategories/power-electrical-distribution-distro","Whirlwind")} · 
        ${link("https://www.eaton.com/us/en-us/products/backup-power-ups-surge-it-power-distribution/backup-power-ups/va-versus-watts--eaton.html","Eaton load formulas")} ·
        ${link("https://www.osha.gov/laws-regs/regulations/standardnumber/1910/1910.303","OSHA 1910.303")} ·
        ${link("https://hciapps.hubbell.com/ProductInformation/SpecSheets/3A/Live/PDF/HBL9452C.pdf","SKB07 inlet")}</p></details></aside>`;
    }
    function filterLoads() {
      let count=0;
      const needle=search.toLowerCase().trim();
      const visible=new Set();
      for(const u of x.loads) {
        if(filter==="missing"&&!u.reason||filter==="open"&&(u.assigned>=u.qty||u.passive)||
          filter==="active"&&u.passive||filter==="off"&&!u.passive)continue;
        if(needle&&!`${u.name} ${u.item.category} ${u.item.brand||""} ${u.item.model||""}`.toLowerCase().includes(needle))continue;
        visible.add(u.key);
      }
      for(const row of root.querySelectorAll("[data-line]")) {
        row.hidden=!visible.has(row.dataset.line);
        if(!row.hidden&&!row.classList.contains("pw-expanded"))count++;
      }
      const number=root.querySelector("[data-count-line]");
      if(number)number.textContent=`${count} of ${x.loads.length} products`;
    }
    function analyzeNow() {
      x=analysis(ctx);
      s=x.services.find(v=>v.ref.id===selectedService)||x.services[0];
      p=x.panels.find(v=>v.ref.id===selectedPanel&&(!v.service||v.service===s))||x.panels.find(v=>v.service===s||!v.service);
    }
    function refresh() {
      const scroll=new Map([...root.querySelectorAll("[data-scroll]")].map(el=>[el.dataset.scroll,[el.scrollTop,el.scrollLeft]]));
      const active=root.ownerDocument?.activeElement;
      const focus=active&&root.contains(active)&&active.dataset.pw?{...active.dataset}:null;
      auditOpen=!!root.querySelector(".pw-audit")?.open;
      analyzeNow();
      root.innerHTML=`<div class="pw-root">${headline()}${view==="chains"?chainsPane():view==="led"?ledPane():view==="loads"?loadsPane():view==="schedule"?schedule():
        service()+panelTabs()+catalogCard()+panelCard()}${scopeInfo()}</div>`;
      filterLoads();
      for(const el of root.querySelectorAll("[data-scroll]")) {
        const xy=scroll.get(el.dataset.scroll);
        if(xy){el.scrollTop=xy[0];el.scrollLeft=xy[1];}
      }
      if(focus)[...root.querySelectorAll("[data-pw]")].find(el=>el.dataset.pw===focus.pw&&el.dataset.key===focus.key)?.focus({preventScroll:true});
    }
    function alertUser(message) { notice=message;ctx.toast(message); }
    function invalidate(panel) {
      panel.checked=false;
      for(const child of data.panels)if(child.parent&&position(panel.branches,child.parent))child.checked=false;
    }
    function change(el) {
      const {pw:kind,key}=el.dataset;
      const value=el.value, n=positive(value), unit=loadByKey(key);
      const b=p&&position(p.ref.branches,key);
      if(!kind||kind==="newPoles"||kind==="destination")return;
      notice="";
      if(kind==="filter"){filter=value;filterLoads();return;}
      if(kind==="servicePicker"){selectedService=value;selectedPanel="";showAdd=false;return refresh();}
      if(kind==="kit"){modelId=value;return refresh();}
      if(kind==="ledWall"){wallId=value;tileNumber=1;groupPage=0;return refresh();}
      if(kind==="led-tile"){
        if(units(n)&&n<=activeWall().panels.length){
          tileNumber=n;
          groupPage=Math.floor((n-1)/((activeWall().size||activeWall().panels.length)*30));
        }else alertUser("Select an installed panel number.");
        return refresh();
      }
      switch(kind) {
        case "ledPatch":{
          if(!unit?.item.led)return;
          const c=x.branches.find(b=>b.ref.id===value);
          if(value&&!compatible(unit,c))return alertUser("Choose a compatible breaker.");
          data.assignments=data.assignments.filter(a=>a.key!==key);
          if(value)data.assignments.push({id:uid(),key,name:unit.name,qty:1,branch:value});
          break;
        }
        case "led-watts":
        case "led-size":
        case "led-pf":
        case "led-volts":
        case "led-limit":
        case "led-tileW":
        case "led-confirm":{
          const w=activeWall();if(!w||key!==w.d.id)return;
          const field=kind.slice(4), cfg=optionsFor(w);
          if(field==="confirm"){cfg.basis=w.fingerprint;cfg.confirmed=el.checked;break;}
          if(value!==""&&(!n||n>+el.max||field==="size"&&!units(n)||field==="pf"&&n<.01||["watts","tileW","volts"].includes(field)&&n<1)){
            alertUser("Check the entered range. Group sizes must be whole numbers and true PF is between 0.01 and 1.");
            return refresh();
          }
          if(field==="tileW"){
            const id=w.panels[tileNumber-1].id;
            cfg.panels=(cfg.panels||[]).filter(p=>p.id!==id);
            cfg.panels.push({id,watts:n});
          }else cfg[field]=n;
          if(field!=="limit")cfg.confirmed=false;
          if(field==="size"){
            const valid=new Set(showLoads(ctx).filter(u=>u.led?.wall.d.id===w.d.id).map(u=>u.key));
            const prior=data.assignments.length;
            data.assignments=data.assignments.filter(a=>!a.key.startsWith("led-run:"+w.d.id+":")||valid.has(a.key));
            if(data.assignments.length<prior)alertUser("Removed obsolete group assignments. Review the new circuit map.");
          }
          break;
        }
        case "target": if(n>=1&&n<=100)data.target=n;else alertUser("Use a planning target from 1 to 100%."); break;
        case "serviceName":s.ref.name=value.trim()||s.ref.name;break;
        case "sys":
          if(!x.panels.some(v=>v.service===s)&&!s.ref.hub&&spec(value)){
            s.ref.sys=value; s.ref.cap="";s.ref.prior=[0,0,0];
          }
          break;
        case "serviceCap":s.ref.cap=n||"";break;
        case "prior":s.ref.prior||=[0,0,0]; s.ref.prior[+key]=value!==""&&+value>=0?+value:"";break;
        case "hub":s.ref.hub=el.checked;break;
        case "panelName":p.ref.name=value.trim()||p.ref.name;break;
        case "feed":p.ref.feed=n||"";break;
        case "trunk":p.ref.parent=value;invalidate(p.ref);break;
        case "verified":p.ref.checked=el.checked;break;
        case "branchLabel":b.label=value.trim()||b.label;invalidate(p.ref);break;
        case "phase":b.phase=value;invalidate(p.ref);break;
        case "branchLimit":
          if(b.ceiling&&n>b.ceiling)alertUser(`This breaker is limited to ${b.ceiling} A. Reverted.`);
          else {b.limit=n||"";invalidate(p.ref);}
          break;
        case "input":
        case "unit":
        case "value":
        case "pf":{
          if(!unit)return;
          let r=ratingFor(key);
          if(!r){r={key};data.ratings.push(r);}
          if(kind==="unit"){
            if(value==="off"&&unit.assigned>0) {
              if(!global.confirm(`Remove assignments for ${unit.name} and mark as passive?`))return refresh();
              data.assignments=data.assignments.filter(a=>a.key!==key);
            }
            r.mode=value;r.value="";r.pf="";
          }
          if(kind==="input"){
            if(unit.mode==="A"&&r.input&&r.input!==value)r.value="";
            r.input=value;
          }
          if(kind==="value"){r.mode=unit.mode;r.value=n||"";}
          if(kind==="pf")r.pf=n&&n<=1?n:"";
          break;
        }
        default:return;
      }
      ctx.save();
      // A numeric edit can commit on pointer-down. Keep the target alive
      // through the click before replacing the controls.
      if(el.tagName==="INPUT"&&el.type!=="checkbox"){
        analyzeNow();
        if(!pointer)queueRefresh();
        else pendingPaint=true;
      }else refresh();
    }
    function action(button) {
      const {act,key}=button.dataset;
      notice="";
      let changed=false;
      switch(act) {
        case "study":ctx.engineeringMode="circuits";return ctx.go("engineering");
        case "csv":ctx.csv("Power-schedule.csv",exportRows(x));return;
        case "ledCSV":ctx.csv("LED-panel-circuits.csv",ledRows(x));return;
        case "ledPrev":groupPage--;break;
        case "ledNext":groupPage++;break;
        case "ledEdit":wallId=key;tileNumber=1;groupPage=0;view="led";break;
        case "ledClear":{
          const d=activeWall().d;
          if(global.confirm("Remove all circuit assignments for "+d.name+"?")){
            data.assignments=data.assignments.filter(a=>!a.key.startsWith("led-run:"+d.id+":"));
            changed=true;
          }
          break;
        }
        case "ledDefault":{
          const d=activeWall().d;
          if(global.confirm("Discard this wall’s local ratings and panel overrides? Review any existing circuit assignments after resetting.")){
            data.led=data.led.filter(o=>o.id!==d.id);
            changed=true;
          }
          break;
        }
        case "ledUndoTile":{
          const w=activeWall(),cfg=optionsFor(w),id=w.panels[tileNumber-1].id;
          cfg.panels=(cfg.panels||[]).filter(p=>p.id!==id);
          cfg.confirmed=false;changed=true;break;
        }
        case "cables":return ctx.go('cable');
        case "view":view=key;break;
        case "loads":view="loads";break;
        case "inventory":ctx.go("inventory");return;
        case "toggleAdd":showAdd=!showAdd;break;
        case "panel":
        case "edit":view="distribution";selectedPanel=key;selectedService=position(data.panels,key)?.service;showAdd=false;break;
        case "service":view="distribution";selectedService=key;selectedPanel="";showAdd=false;break;
        case "addService":{
          const o=makeService(uid);o.name=uniqueName(data.services,"Service ");
          data.services.push(o);selectedService=o.id;selectedPanel="";showAdd=true;changed=true;break;
        }
        case "deleteService":
          if(data.services.length>1&&!data.panels.some(v=>v.service===key)&&global.confirm("Remove this unused service?")){
            data.services=data.services.filter(o=>o.id!==key);selectedService=data.services[0].id;changed=true;
          }break;
        case "addPanel":{
          const panel=addPanel(data,uid,s.ref,modelId);
          if(panel){selectedPanel=panel.id;showAdd=false;changed=true;notice="Added to inventory. Enter the feed limit and check the breaker map.";}
          break;
        }
        case "deletePanel":{
          if(data.panels.some(v=>v.parent&&position(p.ref.branches,v.parent)))return alertUser("Reassign downstream distros before removing this feed.");
          if(global.confirm(`Remove ${p.ref.name} and unpatch its loads?`)){
            data.assignments=data.assignments.filter(a=>!position(p.ref.branches,a.branch));
            data.panels=data.panels.filter(o=>o.id!==key);selectedPanel="";changed=true;
          }
          break;
        }
        case "addCircuit":{
          if(!p.model?.custom)return;
          const poles=units(root.querySelector('[data-pw="newPoles"]').value);
          const choices=phaseSet(s.sys,poles), q=units(root.querySelector("[data-count]").value);
          const limit=positive(root.querySelector("[data-cap]").value);
          if(!q||q>60||!limit||!choices.length){alertUser("Enter 1–60 breakers and their amp limit.");return;}
          const arr=p.ref.branches;
          let n=arr.length+1;
          for(let i=0;i<q;i++) {
            while(arr.some(b=>b.label==="C"+pad(n)))n++;
            arr.push({id:uid(),poles,limit,label:"C"+pad(n++),phase:choices[arr.length%choices.length]});
          }
          invalidate(p.ref);changed=true;break;
        }
        case "deleteCircuit":{
          const c=p.circuits.find(v=>v.ref.id===key);
          if(!p.model?.custom||!c)return;
          if(c.child||c.members.length)return alertUser("Unpatch all loads or subfeeds before removing this circuit.");
          p.ref.branches=p.ref.branches.filter(b=>b.id!==key);
          invalidate(p.ref);changed=true;break;
        }
        case "expand":expanded=expanded===key?"":key;break;
        case "batch":{
          const input=root.querySelector('[data-pw="batch"]').value;
          const visible=new Set([...root.querySelectorAll("[data-line]")].filter(el=>!el.hidden).map(el=>el.dataset.line));
          const pending=x.loads.filter(u=>visible.has(u.key)&&!u.item.led&&!u.passive&&!u.volts);
          if(!input||!pending.length)return alertUser("Choose an input voltage and show products with missing input data.");
          const label=inputs.find(pair=>pair[0]===input)[1];
          if(!global.confirm(`Confirmed the ${pending.length} visible unrated products use ${label}? This fills only missing voltages. Review each mains rating.`))return;
          for(const u of pending){
            let r=ratingFor(u.key);
            if(!r){r={key:u.key};data.ratings.push(r);}
            r.input=input;
          }
          changed=true;notice=`Filled ${pending.length} missing inputs. Review the power basis and rating for each.`;break;
        }
        case "ledAuto":
        case "auto":{
          const result=balance(data,showLoads(ctx),uid,act==="auto"?key:"",act==="ledAuto"?key:"");
          if(result.blocked)alertUser("Resolve red errors before balancing. Manual changes are available.");
          else if(!result.added)alertUser("Nothing placed. Check required quantities, voltage, amps, service and distro limits, and remaining headroom.");
          else {changed=true;notice=`Assigned ${result.added} units. Verify all outlet groups and drafts on the schedule.`;ctx.toast(notice);}
          break;
        }
        case "patch":{
          const u=loadByKey(key), q=units(root.querySelector("[data-qty]")?.value);
          const branch=root.querySelector('[data-pw="destination"]')?.value;
          const c=x.branches.find(b=>b.ref.id===branch);
          if(!compatible(u,c)||!q||q>u.qty-u.assigned)return alertUser("Choose a matching breaker and a whole unassigned quantity.");
          const existing=data.assignments.find(a=>a.key===key&&a.branch===branch);
          if(existing)existing.qty=units(existing.qty)+q;
          else data.assignments.push({id:uid(),key,name:u.name,qty:q,branch});
          changed=true;break;
        }
        case "unassign":data.assignments=data.assignments.filter(a=>a.id!==key);changed=true;break;
        case "clear":
          if(global.confirm("Clear every power assignment for this show? Equipment, ratings and breaker maps will stay.")){
            data.assignments=[];expanded="";changed=true;
          }break;
        default:return;
      }
      if(changed)ctx.save();
      refresh();
      if(["view","loads","edit","service"].includes(act))global.scrollTo?.(0,0);
    }
    let timer=0,pointer=false,pendingPaint=false;
    function queueRefresh(){
      clearTimeout(timer);
      timer=setTimeout(()=>{pendingPaint=false;refresh();},0);
    }
    function down(){ pointer=true; }
    function up(){pointer=false;if(pendingPaint)queueRefresh();}
    function click(e){
      const button=e.target.closest("button[data-act]");
      if(!button)return;
      clearTimeout(timer);pendingPaint=false;
      action(button);
    }
    function edit(e){change(e.target);}
    function searchInput(e){
      if(e.target.matches("[data-find]")){search=e.target.value;filterLoads();}
    }
    const listeners={pointerdown:down,pointerup:up,pointercancel:up,click,change:edit,input:searchInput};
    for(const [event,fn] of Object.entries(listeners))root.addEventListener(event,fn);
    refresh();
    return ()=>{clearTimeout(timer);for(const [event,fn] of Object.entries(listeners))root.removeEventListener(event,fn);};


  }
  const api={render,requirements,issues,analysis,cableLoads,catalog,systems,makeService,addPanel,state,loadRecord,evaluate,balance,exportRows,status,showLoads,ledRows,ledCheck};
  global.TSAVPower=api;
  if(typeof module!=="undefined"&&module.exports)module.exports=api;
})(typeof window!=="undefined"?window:globalThis);
