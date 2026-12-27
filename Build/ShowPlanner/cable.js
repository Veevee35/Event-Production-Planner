(function TSAVCablePlanner(){
'use strict';
const Units=globalThis.TSAVUnits || require("./units.js");
const FT = .3048;
const BE = 'https://www.belden.com/blog/smart-building/think-12g-sdi-over-coax-isn-t-possible-think-again';
const CISCO = 'https://www.cisco.com/c/en/us/products/collateral/interfaces-modules/transceiver-modules/data_sheet_c78-455693.html';
const YAMAHA = 'https://uk.yamaha.com/en/business/audio/resources/self-training/dante-network-design-guide/101-cables.html';
const ETC = 'https://support.etcconnect.com/ETC/Getting_Started_with_ETC_and_FAQ/Data_Cable_Specs,_Substitutions_and_Maximum_Wire_Lengths';
const measured = 'Calculated coax reach. Verify the receiver, cable assembly, terminations and patch points.';
const fiber = 'Check transceiver compatibility, loss budget, patching and fiber grade.';
const network = 'Per link including patch leads. Flexible touring cables may support shorter runs.';
const profiles = [
  ['cat6','Ethernet','1 GbE / Dante / sACN','Cat6 RJ45',100,YAMAHA,network],
  ['cat5','Ethernet','1 GbE / Dante / sACN','Cat5e RJ45',100,YAMAHA,network],
  ['aes50','Audio','AES50 M32 to DL16','Shielded Cat5e etherCON',100,'https://mediadl.musictribe.com/media/sys_master/h83/h5d/8847628337182.pdf#page=5','Use this example only for the named combination. Check your console and stage box.'],
  ['xlr','Audio','Balanced analog','XLR 3-pin',0],
  ['aes3','Audio','AES3','110 Ω XLR',0],
  ['nl4','Audio','Speaker','NL4',0],
  ['nl8','Audio','Speaker','NL8',0],
  ['dmx','Lighting','DMX512 · ETC','DMX 5-pin',500,ETC,'ETC limit for approved cable. Confirm fixture limits and the entire terminated chain.'],
  ['dmx3','Lighting','DMX512','DMX 3-pin',0],
  ['sdihd','Video','HD-SDI','Belden 1694A BNC',113,BE,measured],
  ['sdi3','Video','3G-SDI','Belden 1694A BNC',78,BE,measured],
  ['sdi3b','Video','3G-SDI ST 424','Belden 4794R BNC',100,BE,measured],
  ['sdi6','Video','6G-SDI','Belden 4794R BNC',137,BE,measured],
  ['sdi12','Video','12G-SDI','Belden 4794R BNC',93,BE,measured],
  ['can12','Video','12G-SDI to EE12G-100','Canare L-5.5CUHD BNC',100,'https://www.canare.co.jp/en/products/other_transmission_devices/index.php?tid=6_002','Typical reach into the named receiver. Verify the actual installation.'],
  ['hdmi','Video','HDMI','HDMI Type A',0,'https://hdmi.org/spec/hdmi2_1','Enter the length tested for this assembly and bandwidth.'],
  ['dp','Video','DisplayPort','DisplayPort',0],
  ['om3','Fiber','Cisco 10GBASE-SR','OM3 duplex LC',300,CISCO,fiber],
  ['om4','Fiber','Cisco 10GBASE-SR','OM4 duplex LC',400,CISCO,fiber],
  ['sm','Fiber','Cisco 10GBASE-LR','G.652 single-mode LC',10000,CISCO,fiber],
  ['usb','Data','USB','USB-C',0],
  ['ac','Power','AC extension','Edison',0],
  ['pc','Power','AC extension','powerCON',0],
  ['true1','Power','AC extension','TRUE1',0],
  ['soc','Power','Multicable','Socapex 19-pin',0],
  ['nova','Data','LED panel 1G','etherCON Cat6',100,YAMAHA,network],
  ['nova5','Data','LED panel 5G','Cat6A S/FTP',0],
  ['opt','Fiber','LED / optical transport','Fiber trunk',0],
  ['loom','Data','Parallel Ethernet','Multi-Cat trunk',100,YAMAHA,network],
  ['custom','Other','Custom signal','Custom cable',0]
].map(([id,group,signal,media,limit,url,detail])=>({id,group,signal,media,limit,url,detail}));
const stockFt = [3,6,10,15,25,35,50,75,100,125,150,200,250,300,400,500,1000];
const colors = ['#55E3CE','#F6B65A','#71B2FF','#DB9BFF','#FF8293','#A5DB7B'];
const text = x=>String(x??'').trim().slice(0,160);
const num=(n,fallback=0)=> n===null || n==='' || !Number.isFinite(+n) ? fallback : +n;
const clamp=(n,min,max,fallback=min)=>Math.max(min,Math.min(max,num(n,fallback)));
const list=v=>Array.isArray(v) ? v.filter(x=>x && typeof x==='object') : [];
const coord=(n,fallback=0)=>clamp(n,-100000,100000,fallback);
const pt = (p,z=0)=>({x:coord(p?.x),y:coord(p?.y),z:coord(p?.z,z)});
const rgb=(value,index=0)=>/^#[a-f0-9]{6}$/i.test(value) ? value : colors[index%colors.length];
const groups = new Map();
for (const p of profiles) { if (!groups.has(p.group)) groups.set(p.group,[]); groups.get(p.group).push(p); }
const getProfile = c=>profiles.find(p=>p.id===c.profile) || profiles.at(-1);
const cleanStock = a=> Array.isArray(a)? [...new Set(a.map(Number).filter(n=>Number.isFinite(n)&&n>0&&n<=100000))].sort((a,b)=>a-b) : [];
const read = ctx=>{
  const s=ctx.state.cable || {};
  const stock=cleanStock(s.stock);
  const devices=list(ctx.scene?.devices).filter(d=>(!d.part||d.powered===true)&&d.id&&Number.isFinite(d.x)&&Number.isFinite(d.y));
  const room=ctx.scene?.room || {};
  const width=clamp(room.width,.1,100000,18),depth=clamp(room.depth,.1,100000,24);
  return {unit:Units.forScene(ctx,s.unit!=='m').suffix('length'),stock:stock.length?stock:stockFt.map(n=>n*FT),runs:list(s.runs),ports:list(s.ports),
    devices,lookup:new Map(devices.map(d=>[d.id,d])),room:{cx:coord(room.cx),cy:coord(room.cy),width,depth,known:room.width>0&&room.depth>0}};
};
const label=r=>text(r.name)||'Untitled route';
const distance=(a,b)=>Math.hypot(a.x-b.x,a.y-b.y,a.z-b.z);
const length=points=>points.reduce((sum,p,i)=>sum+(i?distance(p,points[i-1]):0),0);
function endpoint(d,e) {
  const actor=d.lookup.get(e?.id);
  if(actor){
    const dx=coord(e.dx),dy=coord(e.dy),a=num(actor.yaw)*Math.PI/180;
    return {x:coord(actor.x+dx*Math.cos(a)-dy*Math.sin(a)),y:coord(actor.y+dy*Math.cos(a)+dx*Math.sin(a)),
      z:coord(num(actor.z)+coord(e.dz)),name:text(actor.name)||text(actor.category),linked:true};
  }
  return {...pt(e),name:text(e?.name)||'Custom point',missing:Boolean(e?.id)||!Number.isFinite(e?.x)||!Number.isFinite(e?.y)};
}
function setPort(d,r,c,side,port){
  const e=r[side],k=side+'Port';
  const previous=d.ports.find(p=>p.deviceId===e.id&&p.id===c[k+'Id']);
  delete c[k+'Id'];delete c[k];
  if(port){c[k+'Id']=port.id;c[k]=text(port.name);}
  // A bundle shares one geometric endpoint. Keep a picked surface if
  // the port has no location. Prefer the first located socket on a bundle.
  const anchors=new Set(r.cables.map(t=>t[k+'Id']).filter(Boolean));
  const positioned=p=>p&&['dx','dy','dz'].some(axis=>Number.isFinite(p[axis]));
  const sockets=d.ports.filter(p=>p.deviceId===e.id&&anchors.has(p.id)&&positioned(p));
  const anchor=r.cables.map(t=>sockets.find(p=>p.id===t[k+'Id'])).find(Boolean);
  if(anchor||positioned(previous)){
    e.dx=coord(anchor?.dx);e.dy=coord(anchor?.dy);
    e.dz=coord(anchor?.dz,d.lookup.get(e.id)?.category==='FOH'?.76:0);
    Object.assign(e,pt(endpoint(d,e)));
  }
}
function geometry(d,r) {
  const a=endpoint(d,r.from),b=endpoint(d,r.to);
  const h=coord(r.height);
  // Match the 3D camera/monitor drops. Only the marked axes follow the
  // socket, so the floor height and the stage-right wall stay fixed.
  const bends=list(r.via).map(p=>{
    const result=pt(p,h);
    const anchor=p.follow&&(p.follow===r.from?.id?a:p.follow===r.to?.id?b:null);
    if(anchor)for(const k of ['x','y','z']){
      if(Number.isFinite(p['d'+k]))result[k]=coord(anchor[k]+p['d'+k]);
    }
    return result;
  });
  const vertices=[a,...bends,b];
  const chain=r.direct? vertices:[a,{...a,z:h},...bends,{...b,z:h},b];
  const points=chain.map(p=>pt(p)).filter((p,i,all)=>!i||distance(all[i-1],p)>1e-7);
  const route=length(points);
  const need=route*(1+clamp(r.slack,0,500)/100)+2*clamp(r.loop,0,10000);
  const invalid=(a.missing||b.missing) ? 'Reconnect missing endpoint' : length(vertices)<=1e-6 ? 'Set distinct route points' : '';
  const {cx,cy,width,depth,known}=d.room;
  const outside=known&&points.some(p=>Math.abs(p.x-cx)>depth/2+.005||Math.abs(p.y-cy)>width/2+.005);
  const provisional=!!(r.from?.provisional||r.to?.provisional);
  return {a,b,vertices,points,route,need,invalid,outside,provisional};
}
function evaluate(d,g,c) {
  const p=getProfile(c), amount=Math.trunc(clamp(c.qty,1,10000));
  const media=['loom','opt'].includes(p.id)&&text(c.media)?text(c.media):p.id==='custom' ? text(c.media)||'Custom cable' : p.media;
  const signal=p.id==='custom' ? text(c.signal)||'Custom signal' : p.signal;
  const manual=clamp(c.packed,0,100000);
  const stock=manual||d.stock.find(n=>n+1e-8>=g.need)||0;
  const packed=stock || Math.ceil(g.need*100-1e-7)/100;
  const extra=clamp(c.extra,0,100000);
  const link=packed+extra,limit=clamp(c.limit,0,100000,p.limit);
  const errors=[],warnings=[];
  if(!g.invalid) {
    if(manual>0 && manual+1e-8<g.need) errors.push('Cable too short');
    if(!stock) warnings.push('Source custom length');
    if(p.id==='custom' && !text(c.media)) warnings.push('Name the cable');
    if(!limit) warnings.push(p.group==='Power'?'Check electrical design':'Set signal limit');
    else if(Math.max(g.need,packed)+extra>limit+1e-8) errors.push('Over length limit');
    else if(link>=limit*.9-1e-8) warnings.push('Near length limit');
  }
  const status=g.invalid||[...errors,...warnings].join(' · ')||'Within length';
  const level=errors.length||g.invalid?'error':warnings.length?'warn':'';
  const kgPerM=clamp(c.kgPerM,0,1000);
  const basis=!limit?'Unrated':limit===p.limit?'Reference':'User limit';
  return {p,media,signal,qty:amount,packed,extra,limit,basis,link,status,level,manual,stock,kgPerM,
    channel:text(c.channel),effectiveLimit:limit,minimumLink:Math.max(packed,g.need)+extra};
}
const acProfiles=new Set(['ac','pc','true1']);
// The preset names match the native 3D picker. Arbitrary adapters and
// custom assemblies remain editable even if the operator needs a reminder.
const connectorTypes=new Map(Object.entries({
  nova:'etherCON',nova5:'Cat6A S/FTP',opt:'Optical trunk',loom:'Multi-Cat',cat6:'RJ45',cat5:'RJ45',aes50:'etherCON',xlr:'XLR 3',aes3:'XLR 3',nl4:'NL4',nl8:'NL8',dmx:'XLR 5',dmx3:'XLR 3',
  sdihd:'BNC',sdi3:'BNC',sdi3b:'BNC',sdi6:'BNC',sdi12:'BNC',can12:'BNC',hdmi:'HDMI A',dp:'DisplayPort',
  om3:'LC duplex',om4:'LC duplex',sm:'LC duplex',usb:'USB-C',ac:'Edison',pc:'powerCON',true1:'TRUE1',soc:'Socapex 19'
}));
const connectorKey=v=>text(v).toLowerCase().replace(/[\s-]+/g,'').replace(/^((?:xlr|socapex)\d+)pin$/,'$1').replace(/^hdmitypea$/,'hdmia');

const portKey=(device,id)=>JSON.stringify([device,id]);
const ends=['from','to'];
const portLabel=p=>[text(p?.name),text(p?.type)].filter(Boolean).join(' · ');
function flag(line,message,level='warn'){
  line.status=[line.level?line.status:'',message].filter(Boolean).join(' · ');
  if(line.level!=='error')line.level=level;
}
function checkConnectors(d,runs){
  const ports=new Map(d.ports.map(p=>[portKey(p.deviceId,p.id),p]));
  const used=new Map();
  for(const {r,lines} of runs){
    const raw=list(r.cables);
    for(const [i,line] of lines.entries()){
      const c=raw[i];
      for(const side of ends){
        const key=side+'Port',id=text(c[key+'Id']),deviceId=r[side]?.id;
        line[key]=text(c[key]);
        if(!id)continue;
        const k=portKey(deviceId,id),port=ports.get(k);
        line[key+'Id']=id;
        if(!port) {flag(line,'Reconnect '+side+' port','error');continue;}
        line[key]=text(port.name);
        line[key+'Type']=text(port.type);
        if(['dx','dy','dz'].some(axis=>Number.isFinite(port[axis])&&Math.abs(coord(port[axis])-coord(r[side][axis]))>.002))
          flag(line,'Check '+side+' socket position or split bundle');
        if(port.direction===(side==='from'?'in':'out'))flag(line,port.name+' has the wrong direction','error');
        if(!used.has(k))used.set(k,{port,lines:new Set(),count:0});
        const slot=used.get(k);slot.lines.add(line);// Each optical group has one named socket and may use multiple physical fibers.
        slot.count+=r.ledWall&&c.profile==='opt'?1:line.qty;
      }
      const expected=connectorTypes.get(c.profile);
      const sockets=[line.fromPortType,line.toPortType].filter(Boolean).map(connectorKey);
      if(expected&&sockets.some(type=>type!==connectorKey(expected)))
        flag(line,'Check '+expected+' cable ends and any adapters');
      else if(new Set(sockets).size>1)flag(line,'Check different end types and adapters');
      if(acProfiles.has(c.profile))line.maxAmps=clamp(c.maxAmps,0,100000);
    }
  }
  for(const slot of used.values())if(slot.count>1)
    for(const line of slot.lines)flag(line,text(slot.port.name)+' assigned '+slot.count+' times','error');
}
function compute(d) {
  const channels=new Map();
  const runs=d.runs.map((r,i)=>{
    const g=geometry(d,r);
    const lines=list(r.cables).map(c=>evaluate(d,g,c));
    for(const c of lines)if(c.channel){
      const key=c.channel.toLowerCase();
      if(!channels.has(key))channels.set(key,[]);
      channels.get(key).push(c);
    }
    return {r,i,g,lines};
  });
  // A named passive link may span several physical runs. Count parallel
  // copies separately in inventory, but test one path's entire signal length.
  for(const parts of channels.values()) {
    if(parts.length<2)continue;
    const link=parts.reduce((n,c)=>n+c.link,0);
    const minLink=parts.reduce((n,c)=>n+c.minimumLink,0);
    const limit=parts.reduce((n,c)=>c.limit?Math.min(n,c.limit):n,Infinity);
    const unknown=parts.some(c=>!c.limit);
    const mixed=parts.some(c=>c.signal!==parts[0].signal||c.media!==parts[0].media||c.qty!==parts[0].qty);
    const failed=parts.some(c=>c.level==='error');
    for(const c of parts) {
      c.link=link;c.effectiveLimit=Number.isFinite(limit)?limit:0;
      const reasons=c.level?[c.status]:[];
      if(minLink>limit+1e-8)reasons.push('Combined link over limit');
      else if(failed&&c.level!=='error')reasons.push('Check linked segment');
      else if(link>=limit*.9-1e-8&&!c.level)reasons.push('Combined link near limit');
      if(unknown&&c.limit)reasons.push('Missing link limit');
      if(mixed)reasons.push('Verify mixed link');
      c.level=failed||minLink>limit+1e-8?'error':reasons.length?'warn':'';
      c.status=reasons.join(' · ')||'Within combined length';
    }
  }
  checkConnectors(d,runs);
  return runs;
}
function paths(ctx){
  return compute(read(ctx)).filter(t=>!t.g.invalid).map(({r,i,g,lines})=>({
    id:text(r.id),name:label(r),points:g.points,color:rgb(r.color,i),
    fromId:text(r.from?.id),toId:text(r.to?.id),routeM:g.route,requiredM:g.need,
    cables:lines.map(c=>({media:c.media,signal:c.signal,qty:c.qty,orderedM:c.packed,kgPerM:c.kgPerM,
      profile:c.p.id,fromPort:c.fromPort,toPort:c.toPort,fromPortId:c.fromPortId??null,toPortId:c.toPortId??null,
      fromPortType:c.fromPortType??null,toPortType:c.toPortType??null,maxAmps:c.maxAmps??null,channel:c.channel}))
  }));
}
const rounded=(n,d=2)=>Number(n.toFixed(d));
function stockLabel(ctx,m) {
  const u=Units.forScene(ctx);
  if(u.active)return u.fmt(m,'length',4);
  const f=m/FT;
  if(Math.abs(Math.round(f)-f)<1e-6)return `${Math.round(f)} ft`;
  return `${rounded(m,4)} m`;
}
const stockKey=c=>'cable|'+c.media.toLowerCase()+'|'+Math.round(c.packed*1000000);
function requirements(ctx) {
  // Group by physical medium and ordered length. A different signal on the
  // same BNC assembly does not consume a second inventory SKU.
  const totals=new Map();
  for(const {r,g,lines} of compute(read(ctx))) if(!g.invalid) for (const c of lines) {
    const key=stockKey(c);
    if(!totals.has(key)) totals.set(key,{key,category:'Cable',name:`${c.media} · ${stockLabel(ctx,c.packed)}`,qty:0,uses:[]});
    const row=totals.get(key);
    row.qty+=c.qty;
    if(c.kgPerM>0)row.massKg=Math.max(row.massKg||0,c.packed*c.kgPerM);
    row.uses.push(`${label(r)} × ${c.qty}`);
  }
  return [...totals.values()].map(({uses,...row})=>({...row,notes:uses.join(', ')}));
}
function issues(ctx){
  const results=[];
  for (const {r,g,lines} of compute(read(ctx))) {
    const warn=(message,level='warn')=>results.push({level,message:`${label(r)} · ${message}`});
    if(g.invalid) {warn(`${g.invalid}. Omitted from the pull list.`,'error'); continue;}
    if(g.provisional) warn('Confirm the example endpoint locations.');
    if(g.outside) warn('Path extends outside the room.');
    if(!lines.length) warn('Add a cable to this route.');
    for(const c of lines) if (c.level) warn(`${c.signal} (${c.media}) · ${c.status}`,c.level);
  }
  return results;
}
function fmt(m,unit,precision=2){return rounded(m/(unit==='m'?1:FT),precision);}
function csvRows(ctx){
  const d=read(ctx),u=Units.forScene(ctx);
  const numbered=d.runs.some(r=>list(r.cables).some(c=>Array.isArray(c.crewIds)));
  const rows=[['Route','From','To','From port','To port','Signal','Cable','Qty','Path (m)','Slack (%)','Loop each end (m)','Minimum each (m)','Pull each (m)','Pull each (ft)','Extra in link (m)','Link (m)','Limit (m)','Result','Source','Waypoints X Y Z (m)','Crew notes','Mass (kg/m)','Total pull mass (kg)','Passive link ID','Link limit (m)','Limit basis','From connector','To connector','Max current (A)','Route ID','From device ID','To device ID','From port ID','To port ID']];
  if(numbered)rows[0].push('Cable IDs','Bundle ID');
  for(const {r,g,lines} of compute(d)) {
    const raw=list(r.cables);
    for (const [i,c] of (lines.length?lines:[{}]).entries()) {
      const lengthCell=(n)=>g.invalid||n===undefined?'':u.active?n:rounded(n,4);
      const routeCell=g.points.map(p=>[p.x,p.y,p.z].map(n=>u.to(n,'length',3)).join(' ')).join(' / ');
      rows.push([label(r),g.a.name,g.b.name,c.fromPort||'',c.toPort||'',c.signal||'',c.media||'',c.qty||'',
        lengthCell(g.route),clamp(r.slack,0,500),clamp(r.loop,0,10000),lengthCell(g.need),lengthCell(c.packed),c.packed?lengthCell(c.packed/FT):'',
        c.extra??'',lengthCell(c.link),c.limit||'',[g.invalid||c.status||'No cables',g.provisional?'Example location':'',g.outside?'Outside room':''].filter(Boolean).join(' · '),c.p?.url||'',g.invalid?'':routeCell,text(r.notes),
        c.kgPerM||'',c.kgPerM?lengthCell(c.packed*c.kgPerM*c.qty):'',c.channel||'',c.effectiveLimit||'',c.basis||'',c.fromPortType||'',c.toPortType||'',c.maxAmps||'',
        text(r.id),text(r.from?.id),text(r.to?.id),c.fromPortId||'',c.toPortId||'']);
      if(numbered)rows.at(-1).push(Array.isArray(raw[i]?.crewIds)?raw[i].crewIds.slice(0,c.qty).join(', '):'',text(r.crewBundle));
    }
  }
  if(u.active)rows[0][19]='Waypoints X Y Z ('+u.suffix('length')+')';
  const report=u.columns(rows,{8:'length',10:'length',11:'length',12:'length',14:'length',15:'length',16:'length',21:'density',22:'mass',24:'length'},[13]);
  return report.map(row=>row.map(v=>typeof v==='string'&&/^[\s\uFEFF]*[=+\-@]/.test(v)?"'"+v:v));
}
function attach(d,id,old={}) {
  const actor=d.lookup.get(id);
  if(!actor) return {...pt(old),name:text(old.name)||'Custom point'};
  const dz=actor.category==='FOH'?.76:0;
  return {id,name:text(actor.name),...pt(actor),dz,z:num(actor.z)+dz};
}
function aisle(d,r,side) {
  const {a,b}=geometry(d,r),{cy,width}=d.room;
  const y=cy+side*(width/2-Math.min(.45,width*.1));
  r.via=[{x:a.x,y},{x:b.x,y}];
}
function newCable(profile='cat6',qty=1) {
  return {profile,qty};
}
function newRun(ctx,d,template) {
  const {cx,cy,depth}=d.room;
  const foh=d.devices.find(a=>a.category==='FOH') || d.devices.find(a=>/\bFOH\b/i.test(a.name));
  const stage=d.devices.find(a=>a.category==='Stage'&&/main stage/i.test(a.name))||d.devices.find(a=>a.category==='Stage');
  const r={id:ctx.uid(),color:swatch('cat6'),name:template?'FOH to stage':`Route ${d.runs.length+1}`,
    from:attach(d,foh?.id,{x:cx-depth*.38,y:cy,z:.76,name:'FOH point'}),
    to:attach(d,stage?.id,{x:cx+depth*.32,y:cy,z:0,name:'Stage point'}),
    via:[],height:0,slack:10,loop:1,
    cables:template?[newCable('cat6',2),newCable('sdi3',2),newCable('dmx')]:[newCable()]};
  if(!foh)r.from.provisional=true;
  if(!stage)r.to.provisional=true;
  if(template) aisle(d,r,(r.from.y+r.to.y)>2*cy?1:-1);
  return r;
}
const categoryColor = category=>({
  FOH:'#ffbf69',Stage:'#5adeca',Lighting:'#f0adff',Video:'#73b8ff',Audio:'#7dd3fc'
}[category]||'#94b2c4');
function makeFrame(d,rows){
  const {width,depth,cx,cy}=d.room;
  let x0=cx-depth/2,x1=cx+depth/2,y0=cy-width/2,y1=cy+width/2;
  for(const p of d.devices) {
    x0=Math.min(x0,p.x);x1=Math.max(x1,p.x);
    y0=Math.min(y0,p.y);y1=Math.max(y1,p.y);
  }
  for(const {g} of rows) for(const p of g.points){
    x0=Math.min(x0,p.x);x1=Math.max(x1,p.x);
    y0=Math.min(y0,p.y);y1=Math.max(y1,p.y);
  }
  const k=Math.min(660/(y1-y0),430/(x1-x0));
  const ox=(x0+x1)/2, oy=(y0+y1)/2;
  return {
    k,
    xy:p=>[380+(p.y-oy)*k,250-(p.x-ox)*k],
    world:(u,v)=>({x:rounded(ox-(v-250)/k,4),y:rounded(oy+(u-380)/k,4)})
  };
}
function draw(d,all,current,frame,pick,esc,showDevices) {
  const {width,depth,cx,cy,known}=d.room,{xy,k}=frame;
  const {g,r,i}=current||{};
  const [u,v]=xy({x:cx,y:cy}),w=width*k,h=depth*k;
  const floorX=u-w/2,floorY=v-h/2;
  const color=r?rgb(r.color,i):colors[0];
  const step=[.01,.1,.25,.5,1,2,5,10,20,50,100,200,500,1000,2000,5000,10000,20000,50000].find(t=>t*(d.unit==='ft'?FT:1)*k>=32)||100000;
  const span=step*(d.unit==='ft'?FT:1)*k;
  let svg=`<defs>
    <marker id="cb-direction" viewBox="0 0 12 12" markerUnits="userSpaceOnUse" markerWidth="14" markerHeight="14" refX="6" refY="6" orient="auto">
      <path fill="#f7ffff" stroke="#071a23" d="M1 1L11 6L1 11L4 6Z"/></marker>
    <pattern id="cb-grid" x="${u}" y="${v}" width="${span}" height="${span}" patternUnits="userSpaceOnUse">
    <path d="M0 ${span} V0 H${span}" fill="none" stroke="#2a445d" stroke-width="1.3"/></pattern>
    </defs>
    <rect width="760" height="500" fill="#09121e"/>
    <rect x="${floorX}" y="${floorY}" width="${w}" height="${h}" fill="#102233" stroke="#6a8197" stroke-width="1.5" ${known?'':'stroke-dasharray="5 5"'}/>
    <rect x="${floorX}" y="${floorY}" width="${w}" height="${h}" fill="url(#cb-grid)"/>
    <path d="M${u} ${floorY}v${h}M${floorX} ${v}h${w}" stroke="#49768b" stroke-dasharray="5 6" fill="none" opacity=".65"/>`;
  for (const a of d.devices) {
    const [x,y]=xy(a);
    const box=a.width>0&&a.depth>0&&a.category!=='Venue';
    const key=a.category==='FOH'||a.category==='Stage';
    if(!key&&!showDevices)continue;
    if(box && x>=0 && y>=0 && x<=760 && y<=500) {
      const W=Math.min(1400,a.width*k),D=Math.min(900,a.depth*k);
      const ink=categoryColor(a.category);
      svg+=`<rect data-device="${esc(a.id)}" x="${x-W/2}" y="${y-D/2}" width="${W}" height="${D}"
        transform="rotate(${num(a.yaw)} ${x} ${y})" fill="${ink}" fill-opacity="${key?.12:.035}" stroke="${ink}" stroke-opacity="${key?.7:.20}" rx="2">
        <title>${esc(a.name)}</title></rect>`;
      if(key && W>45) svg+=`<text x="${x}" y="${y-D/2-6}" text-anchor="middle" fill="${ink}">${esc(a.category==='FOH'?'FOH':text(a.name).slice(0,18).toUpperCase())}</text>`;
    }
  }
  const line=t=>t.g.vertices.map(p=>xy(p).join(',')).join(' ');
  for (const t of all) if(t.r!==r&&!t.g.invalid){
    svg+=`<polyline points="${line(t)}" data-select="${t.i}" stroke="${rgb(t.r.color,t.i)}" stroke-width="4" fill="none" opacity=".46" stroke-linejoin="round"><title>${esc(label(t.r))}</title></polyline>`;
  }
  if (r) svg+=`<polyline points="${line(current)}" stroke="#020918" stroke-width="8" fill="none" stroke-linejoin="round"/>
    <polyline points="${line(current)}" stroke="${color}" stroke-width="4" fill="none" stroke-linejoin="round" ${g.invalid?'stroke-dasharray="6 7"':''}/>`;
  for (const a of d.devices){
    const [x,y]=xy(a), key=a.category==='FOH'||a.category==='Stage';
    if(!showDevices&&!key)continue;
    if(x<2||x>758||y<2||y>498)continue;
    svg+=`<circle data-device="${esc(a.id)}" cx="${x}" cy="${y}" r="${pick?7:key?5.5:4}" fill="${categoryColor(a.category)}" stroke="#061522" stroke-width="1.5"><title>${esc(a.name)} · ${fmt(num(a.z),d.unit)} ${d.unit}</title></circle>`;
  }
  if(r) {
    // Direction markers and an explicit port key stay legible even when
    // several cable types follow the same corridor.
    for(let j=1;j<g.vertices.length;j++){
      const [x0,y0]=xy(g.vertices[j-1]),[x1,y1]=xy(g.vertices[j]);
      if(Math.hypot(x1-x0,y1-y0)<45)continue;
      svg+=`<path d="M${x0} ${y0} L${(x0+x1)/2} ${(y0+y1)/2}" marker-end="url(#cb-direction)" fill="none" pointer-events="none"/>`;
    }
    for(let j=0;j<g.vertices.length;j++) {
      const p=g.vertices[j],[x,y]=xy(p);
      const key=j===0?'from':j===g.vertices.length-1?'to':'';
      const code=key==='from'?'A':key==='to'?'B':String(j);
      const title=key?[p.name,...current.lines.map(t=>portLabel({name:t[key+'Port'],type:t[key+'PortType']}))].filter(Boolean).join(' · '):`Bend ${j}`;
      const hit=key||String(j-1);
      svg+=`<g data-drag="${hit}" transform="translate(${x},${y})">
        <title>${esc(title)} · ${fmt(p.z,d.unit)} ${d.unit}</title>
        <circle r="${key?13:10.5}" stroke="${key?'#09131f':color}" stroke-width="2.5" fill="${key?color:'#0a1d2c'}"/>
        <text y="4.7" text-anchor="middle" fill="${key?'#08141d':color}">${code}</text></g>`;
    }
  }
  svg+=`<text x="17" y="23" fill="#93acbf">+X ↑</text><text x="746" y="23" text-anchor="end" fill="#93acbf">+Y →</text>
    <path stroke="#b1cdde" stroke-width="2" fill="none" d="M17 468v8h${span}v-8"/>
    <text x="17" y="461" fill="#c0d4e4">${step} ${d.unit}</text>
    <text x="746" y="482" text-anchor="end" fill="#93acbf">${known?`${fmt(width,d.unit,1)} × ${fmt(depth,d.unit,1)} ${d.unit}`:'REFERENCE GRID'}</text>`;
  return svg;
}
function insert(r,g,p) {
  let best=Infinity,at=0;
  for(let i=1;i<g.vertices.length;i++){
    const a=g.vertices[i-1],b=g.vertices[i],dx=b.x-a.x,dy=b.y-a.y;
    const t=clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/(dx*dx+dy*dy||1),0,1);
    const delta=Math.hypot(a.x+t*dx-p.x,a.y+t*dy-p.y);
    if(delta<best){best=delta;at=i-1;}
  }
  r.via.splice(at,0,p);
}
function nextRun(ctx,d,prior,actor){
  const from=d.lookup.get(prior.to?.id);
  if(!from||!actor||from.id===actor.id)return;
  const r={id:ctx.uid(),name:text(from.name+' → '+actor.name),color:rgb(prior.color),height:prior.height,
    direct:true,slack:num(prior.slack),loop:num(prior.loop),via:[],
    from:attach(d,from.id),to:attach(d,actor.id),cables:[]};
  // Each inter-object leg has its own ports and measured length. Preserve
  // manual passive-link IDs. DMX defaults to a single continuous link.
  for(const c of prior.cables){
    const next={...c};
    for(const k of ['fromPort','toPort','fromPortId','toPortId','packed','extra','maxAmps','crewIds'])delete next[k];
    if(!text(c.channel)&&['dmx','dmx3'].includes(c.profile))next.channel=c.channel='DMX-'+ctx.uid();
    r.cables.push(next);
  }
  return r;
}
const departments=['Audio','Video','Lighting','Rigging','General'];
const typeColors={'Power':'#ffd358','DMX':'#ce91ff','SDI':'#75b7ff','Display':'#75b7ff','Audio cable':'#6fdf95','Fiber':'#56e1ff','Data':'#45d9c7','Custom':'#ff92ca'};
function kind(id=''){
  if(['pc','true1','ac','soc'].includes(id))return 'Power';
  if(id.startsWith('dmx'))return 'DMX';
  if(id==='can12'||id.startsWith('sdi'))return 'SDI';
  if(id==='dp'||id==='hdmi')return 'Display';
  if(['om3','om4','sm','opt'].includes(id))return 'Fiber';
  if(/^(xlr|aes|nl)/.test(id))return 'Audio cable';
  return id==='custom'?'Custom':'Data';
}
const swatch=id=>({pc:'#ff9955',true1:'#ffb253',soc:'#f78838',dmx3:'#c88bff',loom:'#00b5a5',nova:'#36dcca',nova5:'#36dcca'}[id]||typeColors[kind(id)]);
function area(r,id){
  if(r.department)return r.department;
  const name=label(r)+' '+text(r.to?.name),type=kind(id);
  if(type==='DMX'||/light|dmx/i.test(name))return 'Lighting';
  if(type==='Audio cable'||/speaker|audio/i.test(name))return 'Audio';
  if(type==='SDI'||type==='Display'||/camera|led|video/i.test(name))return 'Video';
  return /hoist/i.test(name)?'Rigging':'General';
}
function visible(r,hidden){
  if(!hidden?.length)return true;
  const cables=list(r.cables);
  return !cables.length?!hidden.includes('General'):cables.some(c=>![kind(c.profile),area(r,c.profile),'profile:'+c.profile].some(key=>hidden.includes(key)));
}
// Distance in the map plane includes vertical drops, even when the projection is a single point.
function hits(rows,p,tolerance){
  const found=[];
  for(const row of rows){
    const v=row.g.vertices;
    if(row.g.invalid)continue;
    let best=Infinity;
    for(let i=1;i<v.length;i++){
      const a=v[i-1],b=v[i],dx=b.x-a.x,dy=b.y-a.y;
      const u=clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/(dx*dx+dy*dy||1),0,1);
      best=Math.min(best,Math.hypot(a.x+dx*u-p.x,a.y+dy*u-p.y));
    }
    if(best<=tolerance)found.push({row,best});
  }
  return found.sort((a,b)=>a.best-b.best).map(h=>h.row);
}
// Existing shows can acquire new camera heads after the initial room build.
// Patch only missing services. Never overwrite a hand-routed lead.
function patchCameras(ctx,d){
  const desk=d.devices.find(a=>a.category==='FOH');
  const vision=d.devices.find(a=>a.key==='switcher');
  const newPorts=[],newRuns=[],missing=[];
  const port=(end,name,type,direction)=>{
    const used=new Set([...d.ports,...newPorts].filter(p=>p.deviceId===end.id).map(p=>p.name));
    let label=name,n=1;
    while(used.has(label))label=name+' '+(++n);
    const record={id:ctx.uid(),name:label,deviceId:end.id,direction,type,dx:0,dy:0,dz:end.dz};
    newPorts.push(record);return record;
  };
  for(const camera of d.devices.filter(a=>['camera','ptz-camera'].includes(a.key))){
    for(const power of [false,true]){
      if(d.runs.some(r=>(power?r.to:r.from)?.id===camera.id&&list(r.cables).some(c=>power?['ac','true1','pc'].includes(c.profile):kind(c.profile)==='SDI')))continue;
      const target=power?desk:vision;
      if(!target){missing.push(power?'FOH desk':'video switcher');continue;}
      const head=attach(d,camera.id),other=attach(d,target.id);
      if(camera.key==='ptz-camera'){head.dz=-.2;head.z-=.2;}
      const [from,to]=power?[other,head]:[head,other];
      const profile=power?'ac':'sdi3',type=power?'Edison':'BNC';
      const a=port(from,power?camera.name+' AC':'SDI out',type,'out');
      const b=port(to,power?'Power in':camera.name+' SDI',type,'in');
      const via=[{x:head.x,y:head.y,z:0,follow:head.id,dx:0,dy:0},
        {x:other.x,y:head.y,z:0,follow:head.id,dy:0},{x:other.x,y:other.y,z:0}];
      newRuns.push({id:ctx.uid(),name:camera.name+(power?' | power':' | SDI'),color:swatch(profile),department:'Video',
        direct:true,height:0,from,to,via:power?via.reverse():via,slack:10,loop:.5,
        cables:[{profile,qty:1,fromPortId:a.id,fromPort:a.name,toPortId:b.id,toPort:b.name}]});
    }
  }
  return {newPorts,newRuns,missing:[...new Set(missing)]};
}
function replaceWall(s,id,reply){
  // Preserve manually patched leads and any sockets they reference.
  const legacy=new Set();
  const keep=s.runs.filter(run=>{
    if(run.ledWall===id)return false;
    // Only migrate the three untagged wall drops generated by earlier releases.
    const c=run.cables?.[0];
    if(!run.ledWall&&run.to?.id===id&&run.notes?.startsWith('Pre-run.')&&run.cables?.length===1&&
       ['Processor SDI','Processor LAN','Wall distribution'].includes(c?.toPort)){
      legacy.add(c.fromPortId);legacy.add(c.toPortId);return false;
    }
    return true;
  });
  const used=new Set(keep.flatMap(r=>list(r.cables).flatMap(c=>[c.fromPortId,c.toPortId])).filter(Boolean));
  s.ports=s.ports.filter(port=>(port.ledWall!==id&&!legacy.has(port.id))||used.has(port.id)).concat(reply.ports);
  s.runs=keep.concat(reply.runs);
  return keep.length;
}
function trunk(ctx,d,mode,ways){
  const r=newRun(ctx,d,false),{cx,cy,width,depth}=d.room;
  const rear=cx-depth/2+.08,up=cx+depth/2-.08;
  const start=endpoint(d,r.from);
  r.to={name:'Backstage patch',x:up,y:cy,z:0,provisional:true};
  const y=cy+(start.y>cy?1:-1)*(width/2-.08);
  r.via=[{x:rear,y:start.y},{x:rear,y},{x:up,y}];
  r.department='Video';
  const wire=mode==='opt'?'opt':'loom';
  const title=wire==='opt'?'Fiber trunk':clamp(Math.trunc(ways),1,48,8)+'-way Cat trunk';
  r.name='FOH to backstage | '+title;
  r.cables=[{profile:wire,media:title,qty:1,fromPort:'FOH trunk',toPort:'Backstage patch'}];
  r.color=swatch(wire);
  return r;
}

function render(root,ctx){
  const esc=ctx.esc;
  const first=read(ctx), unit=first.unit, u=Units.forScene(ctx);
  const s=ctx.state.cable={...ctx.state.cable,stock:first.stock,runs:first.runs,ports:first.ports};
  for (const r of s.runs) {
    r.via=list(r.via);
    r.cables=list(r.cables);
    if(!r.from||typeof r.from!=='object')r.from={};
    if(!r.to||typeof r.to!=='object')r.to={};
  }
  let index=Math.max(0,first.runs.findIndex(t=>t.id===s.activeId)),pick='',showDevices=true;
  let d,all,current,r,frame,view,customPoints,customLines;
  const single=(query)=>view.querySelector(query);
  const option=(value,name,selected)=>`<option value="${esc(value)}" ${selected?'selected':''}>${esc(name)}</option>`;
  const button=(action,title,css='small',extra='')=>`<button type="button" data-action="${action}" class="${css}" ${extra}>${title}</button>`;
  const field=(title,html,css='')=>`<label class="field ${css}"><span>${title}</span>${html}</label>`;
  const input=(prop,value,max=100,placeholder='')=>`<input type="text" data-prop="${prop}" value="${esc(value??'')}" maxlength="${max}" placeholder="${esc(placeholder)}">`;
  const number=(prop,value,min=0,max=100000,kind='distance',placeholder='',optional=false)=>{
    const scale=kind==='distance'&&unit==='ft'?FT:kind==='mass'?u.scale('density'):1;
    const bound=n=>rounded(n/scale,6);
    return `<input type="number" data-kind="${kind}" data-prop="${prop}" value="${value==null?'':rounded(num(value)/scale,kind==='mass'?7:4)}"
      min="${bound(min)}" max="${bound(max)}" step="${kind==='qty'?1:'any'}" placeholder="${esc(placeholder)}" ${optional?'':'required'}>`;
  };
  const measure=(v,p=2)=>`${fmt(v,unit,p)} ${unit}`;
  const metric=(title,v,css='')=>`<div><span>${title}</span><strong class="${css}">${v}</strong></div>`;
  function modal(title,content){
    const box=root.ownerDocument.createElement('dialog');
    box.className='cb-ports cb-overlay';
    box.innerHTML='<div class="spread"><h2>'+title+'</h2><button type="button" data-close>Close</button></div>'+content;
    root.append(box);
    box.querySelector('[data-close]').onclick=()=>box.close();
    box.onclose=()=>box.remove();
    box.showModal();
    return box;
  }
  function colorKey(){
    const entry=(key,title,color)=>'<label><input type="checkbox" data-filter="'+esc(key)+'" '+(s.hidden?.includes(key)?'':'checked')+'>'+
      (color?'<i style="background:'+color+'"></i>':'')+esc(title)+'</label>';
    const body=(title,items)=>'<h3>'+title+'</h3><div class="cb-legend">'+items.join('')+'</div>';
    const box=modal('Cable colors & filters','<p class="muted">Choose what appears here and in 3D. Exports and inventory keep every run. Custom route colors override the key.</p>'+
      body('Departments',departments.map(key=>entry(key,key)))+
      body('Cable types',Object.entries(typeColors).map(([k,v])=>entry(k,k,v)))+
      body('Signals and connectors',profiles.map(p=>entry('profile:'+p.id,p.signal+' / '+p.media,swatch(p.id))))+
      '<div class="row cb-key-actions"><button data-reset>Show all</button><button class="primary" data-accept>Apply filters</button></div>');
    const options=[...box.querySelectorAll('[data-filter]')];
    box.querySelector('[data-reset]').onclick=()=>options.forEach(ctrl=>ctrl.checked=true);
    box.querySelector('[data-accept]').onclick=()=>{
      s.hidden=options.filter(ctrl=>!ctrl.checked).map(ctrl=>ctrl.dataset.filter);
      box.close();ctx.save();repaint();
    };
  }
  function chooseRun(matches){
    const box=modal('Choose a cable','<p class="muted">'+matches.length+' routes share this spot</p><input type="search" placeholder="Filter by device, name or port" aria-label="Filter overlapping cables">'+
      '<div class="cb-stack">'+matches.map(({r:row,i,lines})=>'<button data-choice="'+i+'"><i style="background:'+rgb(row.color,i)+'"></i><span>'+esc(label(row))+
      '<small>'+esc(lines.map(c=>[c.media,c.fromPort,c.toPort].filter(Boolean).join(' / ')).join(' + '))+'</small></span></button>').join('')+'</div>');
    const search=box.querySelector('input');
    search.oninput=()=>box.querySelectorAll('[data-choice]').forEach(el=>el.hidden=!el.textContent.toLowerCase().includes(search.value.toLowerCase()));
    box.querySelector('.cb-stack').onclick=e=>{
      const item=e.target.closest('[data-choice]');if(!item)return;
      box.close();moveTo(+item.dataset.choice);
    };
    search.focus();
  }
  function insertTrunk(){
    const box=modal('FOH to backstage','<p>Follow the nearer side wall to a backstage patch point. Confirm its position on the plan.</p>'+
      '<div class="row"><label>Cable <select data-mode><option value="opt">Fiber trunk</option><option value="loom">Multi-Cat trunk</option></select></label>'+
      '<label hidden data-count>Ways <input type="number" min="1" max="48" step="1" value="8"></label>'+
      '<button class="primary" data-build>Add trunk</button></div>');
    const mode=box.querySelector('select'),ways=box.querySelector('input');
    mode.onchange=()=>box.querySelector('[data-count]').hidden=mode.value!=='loom';
    box.querySelector('[data-build]').onclick=()=>{
      if(mode.value==='loom'&&(!ways.value||!ways.reportValidity()))return;
      remember();s.runs.push(trunk(ctx,d,mode.value,+ways.value));index=s.runs.length-1;
      box.close();commit(false);
    };
  }
  function refresh(){
    d=read(ctx);
    d.ports=s.ports;
    const rows=compute(d);
    all=rows.filter(t=>visible(t.r,s.hidden));
    current=all.find(t=>t.i===index)||all[0];
    if(current)index=current.i;
    r=current?.r;
    frame=makeFrame(d,all);
  }
  function collectPresets(){
    const points=new Map(),types=new Map();
    for(const row of d.runs) {
      for (const e of [row.from,row.to]) if(!e.id&&!e.provisional&&text(e.name))
        points.set(JSON.stringify([e.name,e.x,e.y,e.z]),e);
      for (const c of row.cables)if(c.profile==='custom'&&text(c.media))
        types.set(JSON.stringify([c.signal,c.media,c.limit,c.kgPerM]),c);
    }
    customPoints=[...points.values()];customLines=[...types.values()];
  }
  function metrics(g) {
    if(!g)return '';
    const total=current.lines.reduce((n,c)=>n+c.qty*c.packed,0);
    return metric('Measured path',g.invalid?'—':measure(g.route))+
      metric('Each with slack',g.invalid?'—':measure(g.need),'good')+
      metric('Total pull',g.invalid?'—':measure(total,1));
  }
  function mapHelp(){
    if(!r)return 'Draw in 3D, start a route, or click any equipment marker to add a connector.';
    if(pick==='chain')return 'Click equipment to continue from B. Each click adds a leg. Press Esc to finish.';
    if(pick)return `Click a point or equipment marker to set ${pick==='from'?'A':'B'}. Press Esc to cancel.`;
    return 'Click overlapping cables to choose a run. Shift-drag to bend the selected run. Moving A or B makes it a custom point.';
  }
  function routeKey() {
    if(!r)return '';
    return ['from','to'].map((side,i)=>{
      const name=i?current.g.b.name:current.g.a.name;
      const slots=current.lines.map(t=>portLabel({name:t[side+'Port'],type:t[side+'PortType']})).filter(Boolean);
      return `<div><b>${i?'B':'A'}</b><span>${esc(name)}<small>${esc(slots.join(' / ')||'No connector assigned')}</small></span></div>`;
    }).join('');
  }
  function endpointUI(key){
    const p=key==='from'?current.g.a:current.g.b;
    const e=r[key],letter=key==='from'?'A':'B';
    const select=`<select data-prop="endpoint">
      ${p.missing?option('missing',`Missing · ${p.name}`,true):''}
      ${option('','Custom point',!p.linked&&!p.missing)}
      ${customPoints.length?`<optgroup label="Copy a custom point">${customPoints.map((a,i)=>option('point:'+i,`${a.name} · ${measure(num(a.z))}`,false)).join('')}</optgroup>`:''}
      ${d.devices.map(a=>option(a.id,`${a.category} · ${a.name}`,a.id===e.id)).join('')}</select>`;
    return `<div data-end="${key}" class="cb-point">
      <div class="cb-ends">${field(`${letter} · ${key==='from'?'From':'To'}`,select)}
        ${field(p.linked?`Z offset (${unit})`:`Height (${unit})`,number(p.linked?'dz':'z',p.linked?num(e.dz):p.z,-100000))}
        ${button('pick',pick===key?'Cancel':'Pick',pick===key?'primary small':'small')}</div>
      ${p.linked?`<div class="cb-info">${button('ports','Connectors','small',`data-port-side="${key}"`)} <span data-height>${measure(p.z)}</span> above origin</div>`:`
        <div class="cb-triple cb-labels">${field('Point label',input('name',e.name,64))}
        ${field(`X (${unit})`,number('x',p.x,-100000))}${field(`Y (${unit})`,number('y',p.y,-100000))}</div>
        ${e.provisional?button('confirm','Confirm example location'):''}`}
      </div>`;
  }
  function bends(){
    if(!r.via.length)return '';
    return `<details class="cb-bends" data-open="bends">
      <summary>Edit ${r.via.length} bend${r.via.length===1?'':'s'} · ${unit}</summary>
      <p class="cb-info">X points up the plan. Y points right. Blank Z follows the route height.</p>
      ${r.via.some(p=>p.follow)?'<p class="cb-info">The drop follows the device. Editing a bend fixes that bend in place.</p>':''}
      ${r.via.map((v,i)=>v.follow?current.g.vertices[i+1]:v).map((p,i)=>`<div class="cb-bend" data-bend="${i}"><b>${i+1}</b>
        ${field('X',number('x',p.x,-100000))}${field('Y',number('y',p.y,-100000))}
        ${field('Z',number('z',p.z,-100000,100000,'distance',String(fmt(num(r.height),unit)),true))}
        ${button('del-bend','×','small',`aria-label="Remove bend ${i+1}"`)}</div>`).join('')}
      </details>`;
  }
  function settings(){
    return `<section class="card cb-config">
      <div class="cb-title">${field('Route name',input('name',r.name,64))}
        ${field('Color',`<input type="color" data-prop="color" value="${rgb(r.color,index)}">`)}</div>
      ${field('Department',`<select data-prop="department">${option('','Automatic',!r.department)}${departments.map(k=>option(k,k,r.department===k)).join('')}</select>`)}
      ${endpointUI('from')}${endpointUI('to')}
      ${field('How the cable runs',`<select data-prop="direct">
         ${option('drop','Vertical drops to route height',!r.direct)}
         ${option('direct','Straight segments in 3D',r.direct)}</select>`)}
      <div class="cb-triple">
        ${field(`${r.direct?'Bend Z':'Route Z'} (${unit})`,number('height',num(r.height),-100000))}
        ${field('Slack (%)',number('slack',num(r.slack),0,500,'percent'))}
        ${field(`Loop / end (${unit})`,number('loop',num(r.loop),0,10000))}
      </div>
      <div class="cb-info">Add slack to the measured path, then one service loop at each end.</div>
      ${field('Crew notes',input('notes',r.notes,160,'Doorway, cable ramp, label or patch bay'))}
      <div class="row cb-actions">
         ${button('duplicate','Duplicate')}${button('swap','Reverse')}${button('delete','Delete route','danger small')}
      </div>
    </section>`;
  }
  function result(c) {
    const {g}=current;
    const custom=Boolean(!c.stock);
    const level=c.level==='error'?'bad':c.level?'warn':'ok';
    return `${g.invalid?'':`<b>${c.qty} × ${measure(c.packed,2)} ${custom?'custom':''}</b>
      <span class="cb-info">${measure(c.link)} on link · ${c.effectiveLimit?measure(c.effectiveLimit)+' limit':'limit unknown'}${c.basis==='User limit'?' · user set':''}</span>`}
      <span class="pill ${level}">${esc(c.status)}</span>`;
  }
  function routeAlert() {
    const g=current?.g;
    if(!g)return '';
    return g.invalid?`<p class="bad">${esc(g.invalid)}. This route is excluded from the pull list and 3D view.</p>`:
      (g.provisional?'<p class="warn">This route uses example locations. Pick the actual endpoints or confirm the coordinates.</p>':'')+
      (g.outside?'<p class="warn">This path extends beyond the room. Check the venue plan.</p>':'');
  }
  function routeCheck(){
    if(!current||current.g.invalid)return '';
    const lines=current.lines;
    const affected=lines.filter(c=>c.level);
    const tone=affected.some(c=>c.level==='error')?'bad':affected.length||!lines.length?'warn':'ok';
    const title=!lines.length?'No cables yet':affected.length?
      `${affected.length} of ${lines.length} lines need review`:'Within planned lengths';
    return `<span class="pill ${tone}">${title}</span>`+button('find-cables','Edit bundle ↓');
  }
  function managePorts(deviceId,side,cableIndex){
    if(!d.devices.length)return;
    if(!d.lookup.has(deviceId))deviceId=d.devices[0].id;
    const dialog=root.ownerDocument.createElement('dialog');
    dialog.className='cb-ports';
    view.append(dialog);
    const supports=[...new Set(connectorTypes.values())];
    const suggested=side?connectorTypes.get(r.cables[cableIndex].profile):'';
    const drawEditor=(prior=null)=>{
      const p=prior||{};
      const uses=prior?s.runs.reduce((n,run)=>n+run.cables.filter(c=>ends.some(k=>run[k]?.id===deviceId&&p.id===c[k+'PortId'])).length,0):0;
      const slots=d.ports.filter(port=>port.deviceId===deviceId);
      const dir=p.direction||(side?side==='from'?'out':'in':'both');
      dialog.innerHTML=`<form>
        <div class="cb-top"><h2>Object connectors</h2>${button('close-ports','Done')}</div>
        ${field('Object',`<select data-device-list ${side?'disabled':''}>${d.devices.map(a=>option(a.id,a.category+' · '+a.name,a.id===deviceId)).join('')}</select>`)}
        <div class="cb-port-list">
          ${slots.map((a,i)=>button('edit-connector',esc(portLabel(a)+' / '+a.direction),a===p?'small primary':'small',`data-slot="${i}"`)).join('')}
          ${button('new-connector','+ New connector')}
        </div>
        <div class="cb-triple">
          ${field('Unique label',`<input name="label" maxlength="96" required value="${esc(p.name||'')}" placeholder="e.g. DMX thru">`)}
          ${field('Type or custom connector',`<input name="connector" maxlength="96" required list="cb-types" value="${esc(p.type||suggested||'')}" placeholder="Choose or type"><datalist id="cb-types">${supports.map(a=>option(a,a,false)).join('')}</datalist>`)}
          ${field('Direction',`<select name="direction">${[['in','Input'],['out','Output'],['both','Either']].map(([v,n])=>option(v,n,v===dir)).join('')}</select>`)}
        </div>
        <details><summary>Attachment point · local offsets (${unit})</summary>
          <div class="cb-triple">${['dx','dy','dz'].map(k=>field(k[1].toUpperCase(),`<input type="number" step="any" name="${k}" value="${p[k]==null?'':fmt(coord(p[k]),unit,6)}" placeholder="Use pick">`)).join('')}</div>
          <p class="cb-info">Offsets rotate with the object. Leave all three empty to use the point picked in 3D.</p>
        </details>
        <p role="alert" class="warn" data-port-note>${uses?`In use by ${uses} cable line(s). Clear these assignments to remove.`:''}</p>
        <div class="row"><button type="submit" class="primary">${side?'Save and connect':prior?'Update connector':'Add connector'}</button>
          ${prior?button('remove-connector','Remove','small danger',uses?'disabled':''):''}</div>
      </form>`;
      const form=dialog.querySelector('form');
      dialog.querySelector('[data-device-list]').onchange=e=>{deviceId=e.target.value;drawEditor();};
      form.onclick=e=>{
        const el=e.target.closest('button');
        if(!el)return;
        switch(el.dataset.action){
          case 'new-connector':drawEditor();return;
          case 'edit-connector':drawEditor(slots[+el.dataset.slot]);return;
          case 'remove-connector':
            if(uses||!prior)return;
            remember();s.ports.splice(s.ports.indexOf(prior),1);ctx.save();drawEditor();return;
          case 'close-ports':dialog.close();repaint();return;
        }
      };
      form.onsubmit=e=>{
        e.preventDefault();
        const fields=new FormData(form),name=text(fields.get('label')),type=text(fields.get('connector'));
        const warn=msg=>{dialog.querySelector('[data-port-note]').textContent=msg;};
        if(!name||!type)return warn('Enter a port label and connector type.');
        if(slots.some(s=>s!==prior&&text(s.name).toLowerCase()===name.toLowerCase()))return warn('That port label is already used on this object.');
        const patch={deviceId,name,type,direction:fields.get('direction')};
        for(const k of ['dx','dy','dz'])if(fields.get(k)!==''){
          const n=Number(fields.get(k))*(unit==='ft'?FT:1);
          if(!Number.isFinite(n)||Math.abs(n)>100000)return warn('Check connector offsets.');
          patch[k]=rounded(n,7);
        }
        if(['dx','dy','dz'].some(k=>k in patch)){
          patch.dx??=0;patch.dy??=0;patch.dz??=0;
        }
        remember();
        const port=prior||{id:ctx.uid()};
        if(!prior)s.ports.push(port);
        for(const k of ['dx','dy','dz'])delete port[k];
        Object.assign(port,patch);
        for(const run of s.runs)for(const cable of run.cables)for(const end of ends){
          if(run[end]?.id===deviceId&&cable[end+'PortId']===port.id)setPort(d,run,cable,end,port);
        }
        if(side){
          setPort(d,r,r.cables[cableIndex],side,port);
          dialog.close();commit();return;
        }
        ctx.save();drawEditor(port);
      };
    };
    dialog.oncancel=()=>{dialog.close();repaint();};
    dialog.onclick=e=>e.stopPropagation();
    drawEditor();dialog.showModal();
  }
  function portUI(side,c){
    const key=side+'Port', deviceId=r[side]?.id, actor=d.lookup.get(deviceId);
    const portId=c[key+'Id'], ports=d.ports.filter(p=>p.deviceId===deviceId);
    const linked=ports.some(p=>p.id===portId);
    const options=`${portId&&!linked?option(portId,'Missing port · '+text(c[key]),true):''}
      ${option('','Manual label',!portId)}${ports.map(p=>option(p.id,portLabel(p)+' / '+text(p.direction),portId===p.id)).join('')}
      ${option('+','+ Add or edit connectors',false)}`;
    return `<div class="cb-choose">${actor?field(side==='from'?'A · Output':'B · Input',`<select data-prop="${key}Id">${options}</select>`):''}
      ${portId?'':field(actor?'Manual label':side==='from'?'A · Output':'B · Input',input(key,c[key],96,'Optional'))}</div>`;
  }
  function chainSummary(){
    if(!r?.cables.some(c=>acProfiles.has(c.profile))||!globalThis.TSAVPower?.analysis||!ctx.baseItems)return '';
    const rows=globalThis.TSAVPower.analysis(ctx).chains.filter(t=>t.routeId===r.id);
    return rows.map(row=>`<div class="cb-info ${row.level==='error'?'bad':row.level?'warn':'good'}"><strong>Downstream · ${row.amps===null?'unknown':(row.unknown?'at least ':'')+row.amps.toFixed(2)+' A'}</strong> / ${row.limit?row.limit+' A':'limit unknown'} · ${esc(row.result)}</div>`).join('');
  }
  function cableUI(c,i){
    const t=current.lines[i],p=t.p;
    const opts=Array.from(groups,([group,items])=>`<optgroup label="${group}">${
      items.map(a=>option(a.id,a.id==='custom'?'Custom cable type':`${a.signal} · ${a.media}`,a===p)).join('')}</optgroup>`).join('');
    return `<div class="cb-cable" data-cable="${i}">
      ${Array.isArray(c.crewIds)?`<div class="cb-info">${esc([r.crewBundle,...c.crewIds.slice(0,t.qty)].filter(Boolean).join(' · '))}</div>`:''}
      <div class="cb-spec">
        ${field('Signal and assembly',`<select data-prop="profile">${customLines.length?`<optgroup label="Copy a custom type">${customLines.map((line,j)=>option('type:'+j,`${line.signal||'Custom'} · ${line.media}`,false)).join('')}</optgroup>`:''}${opts}</select>`)}
        ${field('Qty',number('qty',t.qty,1,10000,'qty'))}
        ${field(`Pull each (${unit})`,number('packed',t.manual||null,0,100000,'distance','Auto',true))}
        ${field(`Limit (${unit})`,number('limit',t.limit||null,0,100000,'distance','Unknown',true))}
        <div class="cb-result" data-result>${result(t)}</div>
        ${button('del-cable','×','small',`aria-label="Remove cable line ${i+1}"`)}
      </div>
      ${p.id==='custom'?`<div class="cb-pair">${field('Signal name',input('signal',c.signal,70,'Protocol and speed'))}
        ${field('Assembly name for inventory',input('media',c.media,72,'Cable and connectors'))}</div>`:''}
      <div class="cb-port-row">${portUI('from',c)}${portUI('to',c)}</div>
      ${acProfiles.has(c.profile)?`<div class="cb-group-link">
        ${field('Limit for this segment (A)',number('maxAmps',c.maxAmps||null,0,100000,'amps','Unknown',true))}
        <div class="cb-info">Enter the lowest verified limit for this lead and both connections. ${button('power','Check chain in Power')}</div>
      </div>`:''}
      <details data-open="c${i}">
      <summary>Passive link, weight and limit source</summary>
      <div class="cb-pair">
        ${field(`Extra in link (${unit})`,number('extra',num(c.extra)))}
        ${field('Cable mass ('+u.suffix('density')+')',number('kgPerM',c.kgPerM||null,0,1000,'mass','Unknown',true))}
      </div>
      <div class="cb-group-link">
        ${field('Passive link ID',input('channel',c.channel,64,'Optional, e.g. CAM-1'))}
        <span class="cb-info">Use the same ID on consecutive leads to check their combined length against the smallest limit. Start a new ID at a repeater. Parallel copies use the same length.</span>
      </div>
      <p class="cb-info">Extra length counts toward the link limit. Add any additional leads to inventory separately.
        ${p.detail||'Enter a limit for the exact assembly and equipment pairing.'}
        ${p.group==='Power'?'Length only. Have a qualified electrician check voltage drop and ratings.':''}
        ${p.url?`<a href="${esc(p.url)}" target="_blank" rel="noopener noreferrer">Reference${p.limit?' · '+measure(p.limit):''} ↗</a>`:''}
        ${p.limit?button('reset-limit','Restore published limit','small'):''}</p>
      </details>
    </div>`;
  }
  function schedule() {
    if(!all.length)return '';
    return `<table><thead><tr><th>Route</th><th>Endpoints</th><th>Path</th><th>Each with slack</th><th>Quantity</th><th>Pull total</th><th>Check</th></tr></thead><tbody>
      ${all.map(({r:row,g,lines,i})=>{
        const errors=g.invalid||lines.some(c=>c.level==='error');
        const count=lines.filter(c=>c.level).length;
        const total=lines.reduce((n,c)=>n+c.packed*c.qty,0);
        const warn=g.outside||g.provisional||!lines.length||count;
        return `<tr class="${i===index?'cb-selected':''}"><td>${button('select',esc(label(row)),'small',`data-index="${i}"`)}</td>
          <td>${esc(g.a.name)} → ${esc(g.b.name)}${lines.map(t=>t.fromPort||t.toPort?`<small>${esc(t.fromPort||'—')} → ${esc(t.toPort||'—')}</small>`:'').join('')}</td>
          <td>${g.invalid?'—':measure(g.route)}</td><td>${g.invalid?'—':measure(g.need)}</td>
          <td>${lines.reduce((n,c)=>n+c.qty,0)}</td><td>${g.invalid?'—':measure(total,1)}</td>
          <td><span class="pill ${errors?'bad':warn?'warn':'ok'}">${errors?'Fix':warn?'Review':'Within length'}</span></td></tr>`;
      }).join('')}</tbody></table>`;
  }
  function choices(){
    return all.map(({r:row,i})=>option(i,`${i+1} · ${label(row)}`,i===index)).join('');
  }
  function updateSummary() {
    if(!r)return;
    single('[data-metrics]').innerHTML=metrics(current.g);
    single('[data-port-key]').innerHTML=routeKey();
    single('[data-chain-check]').innerHTML=chainSummary();
    single('[data-alert]').innerHTML=routeAlert();
    single('[data-check]').innerHTML=routeCheck();
    single('[data-routes]').innerHTML=schedule();
    single('[data-prop="route"]').innerHTML=choices();
    current.lines.forEach((c,i)=>{single(`[data-cable="${i}"] [data-result]`).innerHTML=result(c);});
    for (const end of ['from','to']) {
      const span=single(`[data-end="${end}"] [data-height]`);
      if(span)span.textContent=measure((end==='from'?current.g.a:current.g.b).z);
    }
    single('[data-plan]').innerHTML=draw(d,all,current,frame,pick,esc,showDevices);
  }
  function repaint(keep=true) {
    const open=keep&&view?[...view.querySelectorAll('details[open]')].map(t=>t.dataset.open):[];
    refresh();
    collectPresets();
    root.innerHTML=`<div class="cb-panel">
      <div class="cb-top">
        <div><h1>Cable paths</h1><p class="muted">Routes follow the 3D room. Set connectors and check each leg before pulling stock.</p></div>
        <div class="row">
          ${button('colors','Cable colors'+(s.hidden?.length?' ('+all.length+' / '+s.runs.length+')':''),'primary')}
          ${ctx.embedded&&ctx.field?button('network','Network','small')+button('trace','Cable trace','small'):''}
          ${button('walls','LED walls','',ctx.nova?'':'disabled')}
          ${button('csv','Export CSV','',s.runs.length?'':'disabled')}
          ${button('labels','Cable labels')}
          ${button('route-study','Route study')}
        </div>
      </div>
      <div class="row cb-bar">
        ${all.length?`<select aria-label="Selected route" data-prop="route">${choices()}</select>`:''}
        ${button('new','+ New route',r?'primary':'')}
        ${button('trunk','+ FOH to stage',r?'':'primary')}
        ${button('backstage','+ Fiber / multi-Cat')}
        ${d.devices.some(a=>['camera','ptz-camera'].includes(a.key))?button('cameras','Patch cameras'):''}
        ${s.hidden?.length?button('show-all','Show all cables'):''}
        ${button('ports','Object connectors','small',d.devices.length?'':'disabled')}
        ${button('inventory','View inventory →')}
        ${button('undo','Undo route edit','small',undo?'':'disabled')}
      </div>
      <div class="cb-grid">
        <section class="card cb-map">
          ${r?`<div class="cb-metrics" data-metrics>${metrics(current.g)}</div>
             <div class="cb-top" data-check>${routeCheck()}</div>`:'<h3>Venue plan</h3>'}
          ${r&&d.lookup.has(r.to.id)&&r.cables.length?`<div class="cb-chain">
            ${field('Continue from B',`<select data-prop="chain">${option('','Choose next object',true)}
            ${d.devices.filter(a=>a.id!==r.to.id).map(a=>option(a.id,a.category+' · '+a.name,false)).join('')}</select>`)}
            ${button('chain-map',pick==='chain'?'Finish chain':'Chain on plan',pick==='chain'?'small primary':'small')}
          </div>`:''}
          <div class="cb-surface">
            <svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 760 500" role="img" data-plan
              aria-label="Top view of venue and cable paths">${draw(d,all,current,frame,pick,esc,showDevices)}</svg>
          </div>
          ${r?`<div class="cb-port-key" data-port-key>${routeKey()}</div><div data-chain-check>${chainSummary()}</div>`:''}
          <div class="cb-help ${pick?'good':''}">${mapHelp()}</div>
          ${r?`<div class="row cb-controls">${button('left','Via left wall')}${button('right','Via right wall')}
            ${button('clear','Straight line')}${button('add-bend','+ Bend')}${button('markers',showDevices?'Hide equipment':'Show equipment')}</div>
            <div data-alert>${routeAlert()}</div>${bends()}`:''}
        </section>
        ${r?settings():`<section class="card cb-empty"><h2>${s.runs.length?'All routes hidden by filters':'Run your first trunk'}</h2>
          <p>Start at front of house, run along the left wall and finish on stage.</p>
          <p class="muted">The editable example bundles two Cat6 lines, two 3G-SDI lines and one DMX line. The path follows available scene anchors. Replace any example points with real locations.</p>
          ${button('trunk','Build FOH trunk','primary')}
          <p class="muted">Or start a new route to choose any two devices or custom locations.</p></section>`}
      </div>
      ${r?`<section class="card cb-lines">
        <div class="cb-top"><h2>Cables on this route</h2><div class="row">${button('custom','+ Custom type')}${button('add-cable','+ Add cable','primary')}</div></div>
        <p class="muted">Auto chooses the shortest listed assembly that reaches. The signal check uses its full length, including any extra leads. Enter a pull length to override.</p>
        ${r.cables.map(cableUI).join('')||'<p class="warn">No cables assigned yet.</p>'}
        <details data-open="stock" class="cb-stock"><summary>Available pull lengths · ${unit}</summary>
          <p class="cb-info">These project-wide sizes guide automatic selection. Inventory checks actual quantities separately. Verify each size is available in the chosen cable type.</p>
          <div class="row"><input data-stock type="text" aria-label="Comma separated cable lengths" maxlength="1000" value="${s.stock.map(n=>fmt(n,unit,7)).join(', ')}">
          ${button('stock','Use lengths')}${button('stock-default','Stock from '+measure(3*FT,3))}${button('stock-metric','Stock from '+measure(.5,3))}</div>
        </details>
        <p class="cb-info">Reference limits apply only to the specified combinations. Check the full channel, including adapters, patching and terminations. A length check cannot validate signal quality or electrical safety.</p>
      </section>
      <section class="card cb-list"><div class="cb-top"><h2>${all.length===s.runs.length?'All routes':'Visible routes'}</h2>${button('csv','Export cable schedule')}</div>
        <div class="scroll" data-routes>${schedule()}</div></section>`:''}
      </div>`;
    view=root.firstElementChild;
    for (const t of view.querySelectorAll('details')) if(open.includes(t.dataset.open)) t.open=true;
    bind();
  }
  function commit(keep=true,continueChain=false) {
    s.activeId=s.runs[index]?.id;
    ctx.save(); pick=continueChain?'chain':''; repaint(keep);
    if(continueChain)single('[data-action="chain-map"]').focus({preventScroll:true});
  }
  function appendLeg(id,continuous=false){
    const actor=d.lookup.get(id);
    if(!r||!actor||actor.id===r.to.id){
      if(continuous)ctx.toast('Choose a different equipment marker.');
      return;
    }
    remember();
    const leg=nextRun(ctx,d,r,actor);
    if(!leg)return;
    s.runs.push(leg);index=s.runs.length-1;
    commit(false,continuous);
    if(!continuous)ctx.toast('Leg added. Choose its connectors and verify link IDs and limits.');
  }
  function manualBend(index) {
    const bend=r.via[index];
    // Editing a tracked bend pins it where the operator sees it. Other
    // bends remain attached and undo restores the automatic drop.
    if(bend.follow)r.via[index]=pt(current.g.vertices[Number(index)+1]);
    return r.via[index];
  }
  function editRoute(event) {
    const control=event.target;
    const prop=control.dataset.prop;
    if(!r||!prop||!control.validity.valid)return;
    const end=control.closest('[data-end]')?.dataset.end;
    const bend=control.closest('[data-bend]')?.dataset.bend;
    const cable=control.closest('[data-cable]')?.dataset.cable;
    let obj=end?r[end]:bend!==undefined?r.via[bend]:cable!==undefined?r.cables[cable]:r;
    if(!obj)return;
    if(!['x','y','z','dz','name','color','notes','height','slack','loop','signal','media','packed','limit','extra','fromPort','toPort','qty','kgPerM','maxAmps','channel'].includes(prop))return;
    const kind=control.dataset.kind;
    if(undo?.control!==control)remember(control);
    if(bend!==undefined)obj=manualBend(bend);
    if(kind) {
      const n=Number(control.value);
      if(control.value==='') {
        if(prop==='limit')obj.limit=0;
        else delete obj[prop];
      } else obj[prop]=kind==='distance'?rounded(n*(unit==='ft'?FT:1),7):kind==='mass'?u.from(n,'density'):n;
    } else {
      obj[prop]=control.value;
      if(prop==='fromPort'||prop==='toPort')delete obj[prop+'Id'];
    }
    refresh(); updateSummary(); ctx.save();
  }
  function replaceEnd(side,next) {
    if(next.id!==r[side]?.id){
      r.via.forEach((p,i)=>{if(p.follow&&p.follow===r[side]?.id)manualBend(i);});
      for(const c of r.cables){
        if(c[side+'PortId']){delete c[side+'PortId'];delete c[side+'Port'];}
      }
    }
    r[side]=next;
  }
  function moveTo(i){
    if(i>=0&&i<s.runs.length){ index=i; s.activeId=s.runs[index].id; ctx.save(); pick=''; repaint(false); }
  }
  let undo=null;
  function remember(control){
    undo={runs:JSON.stringify(s.runs),ports:JSON.stringify(s.ports),index,control};
    single('[data-action="undo"]').disabled=false;
  }
  function bind(){
    view.oninput=event=>{ if(event.target.matches('input[data-prop]')) editRoute(event); };
    view.onchange=event=>{
      const target=event.target,value=target.value;
      if(target.matches('input[data-prop]')) {
        if(!target.validity.valid){ctx.toast('Invalid entry. Previous value restored.');repaint();}
        return;
      }
      if(!target.matches('select[data-prop]'))return;
      switch(target.dataset.prop) {
        case 'route': moveTo(+value); return;
        case 'chain':appendLeg(value);return;
        case 'fromPortId':case 'toPortId':{
          const side=target.dataset.prop==='fromPortId'?'from':'to';
          const i=+target.closest('[data-cable]').dataset.cable;
          if(value==='+'){target.value=r.cables[i][side+'PortId']||'';managePorts(r[side].id,side,i);return;}
          remember();
          setPort(d,r,r.cables[i],side,d.ports.find(p=>p.deviceId===r[side].id&&p.id===value));
          break;
        }
        case 'endpoint':{
          if(value==='missing')return;
          remember();
          const end=target.closest('[data-end]').dataset.end;
          const p=end==='from'?current.g.a:current.g.b;
          const existing=value.startsWith('point:')&&customPoints[+value.slice(6)];
          replaceEnd(end,existing?{...existing}:attach(d,value,p));
          break;
        }
        case 'department':remember();r.department=value;break;
        case 'direct':remember();r.direct=value==='direct';break;
        case 'profile':{
          remember();
          const line=r.cables[target.closest('[data-cable]').dataset.cable];
          if(r.cables.length===1&&!value.startsWith('type:'))r.color=swatch(value);
          delete line.maxAmps;
          const prior=value.startsWith('type:')&&customLines[+value.slice(5)];
          if(prior) Object.assign(line,{profile:'custom',media:prior.media,signal:prior.signal,limit:prior.limit,kgPerM:prior.kgPerM});
          else {line.profile=value;delete line.limit;delete line.kgPerM;}
          break;
        }
        default:return;
      }
      commit();
    };
    view.onkeydown=e=>{
      if(e.key==='Escape'&&pick){pick='';repaint();}
      if(e.key==='Enter'&&e.target.matches('input[data-stock]'))single('[data-action="stock"]').click();
    };
    view.onclick=e=>{
      const el=e.target.closest('[data-action]');
      if(!el)return;
      const action=el.dataset.action;
      if(action==='colors')return colorKey();
      if(action==='network'||action==='trace')return ctx.field(action);
      if(action==='show-all'){s.hidden=[];ctx.save();repaint();return;}
      if(action==='backstage')return insertTrunk();
      if(action==='cameras'){
        const {newRuns,newPorts,missing}=patchCameras(ctx,d);
        if(newRuns.length){
          remember();index=s.runs.length;s.runs.push(...newRuns);s.ports.push(...newPorts);commit();
        }
        return ctx.toast((newRuns.length?'Added '+newRuns.length+' camera leads. ':'No missing leads to add. ')+
          (missing.length?'Place a '+missing.join(' and ')+' to complete patching.':''));
      }
      if(action==='walls')return globalThis.TSAVLED.open(ctx,(id,reply)=>{
        if(ctx.state.cable!==s){ctx.toast('Plan changed. Reopen LED walls and preview again.');return;}
        remember();index=replaceWall(s,id,reply);commit(false);
      });
      if(action==='new'||action==='trunk'){
        remember();
        const route=newRun(ctx,d,action==='trunk');
        s.runs.push(route);index=s.runs.length-1;
        commit(false);
        if(!route.from.id||!route.to.id)ctx.toast('Missing scene anchor. Check the custom point locations.');
        return;
      }
      if(action==='ports'){managePorts(r?.[el.dataset.portSide||'from']?.id);return;}
      if(action==='route-study'){ctx.engineeringMode='routes';ctx.engineeringFocus=r?.id;return ctx.go('engineering');}
      if(action==='power'){ctx.openCableLoads=true;return ctx.go('power');}
      if(action==='inventory')return ctx.go('inventory');
      if(action==='csv')return ctx.csv('Cable-schedule.csv',csvRows(ctx));
      if(action==='labels'){ctx.crewView={tab:'patch'};return ctx.go('crew');}
      if(action==='undo'&&undo){
        s.runs=JSON.parse(undo.runs);s.ports=JSON.parse(undo.ports);index=undo.index;undo=null;commit(false);return;
      }
      if(!r)return;
      const k=el.closest('[data-cable]')?.dataset.cable;
      switch(action){
        case 'find-cables':single('.cb-lines').scrollIntoView({block:'start'});return;
        case 'confirm':remember();delete r[el.closest('[data-end]').dataset.end].provisional;break;
        case 'select':moveTo(+el.dataset.index);return;
        case 'chain-map':{
          pick=pick==='chain'?'':'chain';
          if(pick)showDevices=true;
          repaint();
          single('[data-action="chain-map"]').focus({preventScroll:true});return;
        }
        case 'pick':{
          const end=el.closest('[data-end]').dataset.end;
          pick=pick===end?'':end; repaint();
          single(`[data-end="${end}"] button`).focus({preventScroll:true});return;
        }
        case 'duplicate':{
          remember();
          const clone=JSON.parse(JSON.stringify(r));
          clone.id=ctx.uid();clone.name=`${label(r)} copy`;clone.color=rgb('',s.runs.length);
          delete clone.ledWall;delete clone.wallPlan;
          delete clone.crewBundle;
          for(const c of clone.cables){delete c.channel;delete c.crewIds;}
          s.runs.push(clone);index=s.runs.length-1;commit(false);return;
        }
        case 'delete':remember();s.runs.splice(index,1);index=Math.max(0,index-1);commit(false);return;
        case 'swap':
          remember();
          [r.from,r.to]=[r.to,r.from];r.via.reverse();
          for(const c of r.cables){
            [c.fromPort,c.toPort]=[c.toPort,c.fromPort];
            [c.fromPortId,c.toPortId]=[c.toPortId,c.fromPortId];
          }
          break;
        case 'markers':showDevices=!showDevices;repaint();return;
        case 'left':case 'right':remember();aisle(d,r,action==='left'?-1:1);break;
        case 'clear':remember();r.via=[];break;
        case 'del-bend':remember();r.via.splice(+el.closest('[data-bend]').dataset.bend,1);break;
        case 'add-bend':{
          const pts=current.g.vertices;
          let i=1;
          for(let j=2;j<pts.length;j++)if(distance(pts[j-1],pts[j])>distance(pts[i-1],pts[i]))i=j;
          const a=pts[i-1],b=pts[i];remember();
          r.via.splice(i-1,0,{x:(a.x+b.x)/2,y:(a.y+b.y)/2});
          commit();single('.cb-bends').open=true;return;
        }
        case 'del-cable':{
          remember();
          for(const side of ends)setPort(d,r,r.cables[+k],side,null);
          r.cables.splice(+k,1);break;
        }
        case 'add-cable':case 'custom':
          remember();
          r.cables.push(newCable(action==='custom'?'custom':'cat6'));commit();
          single(`[data-cable="${r.cables.length-1}"] ${action==='custom'?'input[data-prop="signal"]':'select'}`).focus();
          return;
        case 'reset-limit':remember();delete r.cables[k].limit;break;
        case 'stock-default':s.stock=stockFt.map(n=>n*FT);break;
        case 'stock-metric':s.stock=[.5,1,2,3,5,7.5,10,15,20,25,30,40,50,60,75,90,100,150,200,300];break;
        case 'stock':{
          // Keep compact whitespace lists and allow spaced arithmetic inside
          // comma-separated entries. Relative edits use the matching old size.
          const scale=unit==='ft'?FT:1;
          const values=single('[data-stock]').value.trim().split(/[,;]+/)
            .flatMap(part=>part.trim().split(/(?<=[\d)])\s+(?=[\d.(])/))
            .map((n,i)=>rounded(Units.calculate(n,s.stock[i]/scale)*scale,6));
          if(!values.length||values.some(n=>!Number.isFinite(n)||n<.001||n>100000)){
            ctx.toast('Use positive lengths, separated by commas.');return;
          }
          s.stock=cleanStock(values);break;
        }
        default:return;
      }
      commit();
    };
    const svg=single('[data-plan]');
    let drag;
    const position=event=>{
      const p=new DOMPoint(event.clientX,event.clientY).matrixTransform(svg.getScreenCTM().inverse());
      return frame.world(clamp(p.x,14,746),clamp(p.y,14,486));
    };
    svg.onpointerdown=e=>{
      if(e.button!==0||!e.isPrimary)return;
      const device=e.target.closest('[data-device]')?.dataset.device;
      if(!r){if(device)managePorts(device);return;}
      if(pick==='chain'){appendLeg(device,true);return;}
      const handle=e.target.closest('[data-drag]')?.dataset.drag;
      const select=e.target.closest('[data-select]')?.dataset.select;
      if(pick){
        const location=position(e),target=pick;
        const selected=handle==='from'||handle==='to'?r[handle]:null;
        remember();
        if(device)replaceEnd(target,attach(d,device));
        else if(selected)replaceEnd(target,{...selected});
        else {
          const p=target==='from'?current.g.a:current.g.b;
          replaceEnd(target,{...location,z:p.z,name:p.linked||p.missing?`Custom ${target==='from'?'A':'B'}`:p.name});
        }
        commit();return;
      }
      const matches=hits(all,position(e),7/frame.k);
      if(matches.length>1&&!e.shiftKey){chooseRun(matches);return;}
      if(select!==undefined){moveTo(+select);return;}
      if(matches.length===1&&matches[0].r!==r){moveTo(matches[0].i);return;}
      const p=position(e);
      // Capture on the stable SVG root. Markers update continuously during drag.
      drag={handle,start:p,old:JSON.stringify(r),moved:false,device};
      svg.setPointerCapture(e.pointerId);
    };
    svg.onpointermove=e=>{
      if(!drag||!r)return;
      const {handle,start}=drag,p=position(e);
      if(!drag.moved&&Math.hypot(start.x-p.x,start.y-p.y)*frame.k<3)return;
      if(!drag.moved)remember();
      drag.moved=true;
      if(handle==='from'||handle==='to'){
        const prev=handle==='from'?current.g.a:current.g.b;
        replaceEnd(handle,{...p,z:prev.z,name:prev.linked||prev.missing?`Custom ${handle==='from'?'A':'B'}`:prev.name});
      }else if(handle===undefined) {
        insert(r,current.g,p);
        drag.handle=String(r.via.indexOf(p));
      }else Object.assign(manualBend(+handle),p);
      const keep=frame; refresh();frame=keep;
      svg.innerHTML=draw(d,all,current,frame,pick,esc,showDevices);
      single('[data-metrics]').innerHTML=metrics(current.g);
    };
    svg.onpointerup=e=>{
      if(!drag)return;
      const {moved,handle,device,start}=drag;drag=null;
      if(svg.hasPointerCapture(e.pointerId))svg.releasePointerCapture(e.pointerId);
      if(!moved) {
        if(handle==='from'||handle==='to') {
          pick=handle;repaint();single(`[data-end="${handle}"] button`).focus({preventScroll:true});return;
        }
        if(handle!==undefined){
          const details=single('.cb-bends');
          if(details){details.open=true;single(`[data-bend="${handle}"] input`).focus({preventScroll:true});}
          return;
        }
        const a=d.lookup.get(device);remember();
        insert(r,current.g,a?{x:a.x,y:a.y}:start);
      }
      commit();
    };
    svg.onlostpointercapture=svg.onpointercancel=()=>{
      if(!drag)return;
      s.runs[index]=JSON.parse(drag.old);drag=null;repaint();
    };
  }
  repaint();
}
const api={render,requirements,paths,issues,csvRows,ports:ctx=>read(ctx).ports,
  crewRows:ctx=>compute(read(ctx)),area,stockKey};
if(typeof window!=='undefined')window.TSAVCable=api;
if(typeof module!=='undefined'&&module.exports)module.exports={...api,profiles,read,compute,newRun,insert,nextRun,setPort,visible,hits,replaceWall,trunk,patchCameras};
})();
