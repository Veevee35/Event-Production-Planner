// Project-linked routing, optics, clock and heat estimates. These studies never issue hardware commands.
(function(root){
'use strict';
const get=(n,f)=>root['TSAV'+n]||require('./'+f+'.js');
const arr=x=>Array.isArray(x)?x:[];
const req=(ok,msg)=>{if(!ok)throw Error(msg)};
function num(n,lo,hi,label,whole=false){
  req(Number.isFinite(n)&&n>=lo&&n<=hi&&(!whole||Number.isInteger(n)),'Check '+label+' ('+lo+' to '+hi+(whole?', whole numbers':'')+').');
  return n;
}
const int=(...p)=>num(...p,true);
function parse(n,k,lo,hi,whole=false){
  req(typeof n==='string'&&n.trim().length&&/^[+-]?(?:\d+\.?\d*|\.\d+)$/.test(n),'Enter a number for '+k+'.');
  return num(Number(n),lo,hi,k,whole);
}
function name(n,label='name'){
  req(typeof n==='string'&&n.trim().length&&n.length<=160&&!/[\n\r]/.test(n),'Enter a '+label+' (1 to 160 characters).');
  return n.trim();
}
function rows(s,limit,cols,title){
  req(typeof s==='string'&&s.length<=12000,'Check '+title+'.');
  const lines=s.trim().split(/\r?\n/).filter(l=>l.trim());
  req(lines.length<=limit,'Use at most '+limit+' rows in '+title+'.');
  return lines.map((l,i)=>{
    const row=l.split(',').map(v=>v.trim());
    req(row.length===cols,title+' row '+(i+1)+' needs '+cols+' comma-separated fields.');
    return row;
  });
}
const fmt=(n,d=2)=>Number(n.toFixed(d));
const counts=n=>n.toLocaleString('en-US');
const pct=n=>fmt(n,1)+'%';
const devices=ctx=>arr(ctx.scene?.devices);
const db=ctx=>ctx.state.engineering||{};
const title=d=>d.name||d.model||d.key||d.id;
const active=(ctx,id)=>arr(db(ctx).videoPlans).find(s=>s.id===id);
const roomWalls=ctx=>devices(ctx).filter(d=>!d.part&&arr(d.panelGrid).length);
const screens=ctx=>devices(ctx).filter(d=>d.key?.startsWith('screen:'));
function signature(v){
  const s=JSON.stringify(v);let h=17;
  for(let i=0;i<s.length;i++)h=(Math.imul(h,31)+s.charCodeAt(i))|0;
  return s.length+'-'+h;
}
function receivers(d,processor,p){
  req(d&&processor,'Save a processor study for this wall first.');
  const family=processor.model.startsWith('Brompton ')?'Tessera':processor.model.startsWith('NovaStar ')?'NovaStar':'Custom';
  req(['none','dual','loop'].includes(p.redundancy),'Choose the return path.');
  const limits={...processor,backup:p.redundancy};
  const plan=get('AV62','av62').route(d,limits);
  const nx=int(p.across,1,16,'cards across'),ny=int(p.down,1,16,'cards down'),per=nx*ny;
  const width=plan.w/nx,height=plan.h/ny;
  req(Number.isInteger(width)&&Number.isInteger(height),'Split each cabinet into equal, whole-pixel rectangles.');
  req(width<=int(p.maxW,1,16384,'card width')&&height<=int(p.maxH,1,16384,'card height')&&
    width*height<=int(p.maxPx,1,1e8,'card pixel limit'),'Receiving card capacity exceeded. Check limits or split the cabinet.');
  const max=int(p.perPort,1,20000,'receivers per port');
  req(plan.tiles.length*per<=50000,'Split a study larger than 50,000 receivers into separate walls.');
  req(['Across','Down'].includes(p.order),'Choose the card order.');
  const model=name(p.model,'receiver model'),prefix=name(p.prefix,'label prefix');
  req(prefix.length<=24,'Use a label prefix of up to 24 characters.');
  const first=int(p.first,0,9999999,'first ID');
  const warnings=plan.notices.slice();
  if(processor.backup!==p.redundancy)warnings.push('This return path differs from the saved LED processor study. Reconcile both plans before wiring.');
  if(p.redundancy==='none')warnings.push('Single path. Losing a primary output disconnects its receivers.');
  if(p.redundancy==='loop')warnings.push('Loop returns use another group on the same chassis. Chassis loss still interrupts that chain.');
  const byIndex=new Map(),seen=new Set();
  for(const [id,serial] of rows(p.serials,500,2,'Card assignments')){
    req(!seen.has(serial.toUpperCase())&&!byIndex.has(id),'Each label and serial must be unique.');
    byIndex.set(id,name(serial,'serial number'));seen.add(serial.toUpperCase());
  }
  const cards=[],chains=[];
  const lost=(p.lost||'').trim();
  let matched=!lost;
  for(const l of plan.lines){
    const count=l.tiles.length*per;
    req(count<=max,'Port '+l.primary+' has '+count+' receivers. Lower the pixel limit in LED processor to split this chain or revise the receiver plan.');
    const [unit,group,port]=l.primary.split('.');
    const hit=lost===unit||lost===unit+'.'+group||lost===l.primary;
    const protectedPath=!!l.backup&&l.backup.split('.')[0]!==lost;
    const status=!hit?'Primary':protectedPath?'Return':'Offline';
    if(hit)matched=true;
    const start=cards.length;
    for(const t of l.tiles){
      for(let i=0;i<per;i++){
        const col=p.order==='Across'?i%nx:Math.floor(i/ny),row=p.order==='Across'?Math.floor(i/nx):i%ny;
        const id=prefix+String(first+cards.length).padStart(4,'0'),step=cards.length-start+1;
        cards.push({id,serial:byIndex.get(id)||'',label:t.label,model,unit,group,port,step,backup:l.backup,
          reverse:l.backup?count-step+1:'',column:t.c+1,row:t.r+1,region:t.region,x:t.x+col*width,y:t.y+row*height,width,height,status});
        byIndex.delete(id);
      }
    }
    chains.push({primary:l.primary,backup:l.backup,count,status,load:l.pixels/plan.limit,start:cards[start].id,end:cards.at(-1).id});
  }
  req(!byIndex.size,'Unknown card label '+byIndex.keys().next().value+'. Preview the generated range before assigning serials.');
  req(matched,'Enter one existing primary chassis, group or port, e.g. 1, 1.1 or 1.1.1.');
  const offline=cards.filter(c=>c.status==='Offline').length;
  if(offline)warnings.push(counts(offline)+' receivers lose their feed in the selected outage.');
  const headers=['Processor',family==='Tessera'?'XD trunk':family==='NovaStar'?'Sending card':'Output group',
    family==='NovaStar'?'Ethernet port':'Port','Chain order','Return port','Return order','Region','Cabinet','Card ID','Serial','Receiver model','X px','Y px','Width px','Height px','Controller','Hz','Bits','Outage test'];
  const table=cards.map(t=>[t.unit,t.group,t.port,t.step,t.backup,t.reverse,t.region,t.label,t.id,t.serial,t.model,t.x,t.y,t.width,t.height,processor.model,processor.fps,processor.bits,t.status]);
  if(family==='Tessera'){
    headers.push('Fixture column','Fixture row','XD output group','Sub-area X px','Sub-area Y px');
    // Offsets are local to the cabinet, including any region crop.
    let origin;
    table.forEach((line,i)=>{const c=cards[i];if(i%per===0)origin=c;line.push(c.column,c.row,c.unit+'.'+c.group,c.x-origin.x,c.y-origin.y)});
  }else if(family==='NovaStar'){
    headers.push('Cabinet column','Cabinet row','Sending card port','Receiving card index','Backup sending card','Backup port');
    table.forEach((line,i)=>{
      const c=cards[i],returnPath=c.backup.split('.');
      line.push(c.column,c.row,c.group+'.'+c.port,c.step,returnPath[1]||'',returnPath[2]||'');
    });
  }
  return {family,plan,cards,chains,offline,warnings,headers,table,width,height};
}

// Fit a common rectangular canvas to the active screen. Each projector has a
// complementary, linear-light mask across the same set of shared pixels.
const edge=(e,size)=>e?Math.hypot(e.x,e.y,e.z):size;
function blend(d,p){
  req(d,'Choose a projection screen.');
  const width=num(edge(d.rightEdge,d.width),.01,500,'screen width'),height=num(edge(d.upEdge,d.height),.01,500,'screen height');
  const n=int(p.count,2,8,'projectors'),w=int(p.px,64,8192,'projector width'),h=int(p.py,64,8192,'projector height');
  const seam=int(p.seam,2,Math.floor(w/2),'overlap in pixels'),gamma=num(p.gamma,1,4,'gamma');
  const gain=num(p.gain,.01,10,'screen gain'),lumens=num(p.lumens,1,1e6,'lumens');
  const efficiency=num(p.efficiency,.01,100,'delivered light')/100;
  const levels=(p.trims||'').trim()?p.trims.split(',').map(v=>parse(v.trim(),'light level',1,100)):Array(n).fill(100);
  req(levels.length===n,'Specify one measured percentage per projector, or leave all levels blank.');
  const ceiling=Math.min(...levels);
  const raster=n*w-(n-1)*seam,ppm=Math.min(raster/width,h/height);
  const activeW=Math.floor(width*ppm+1e-6),activeH=Math.floor(height*ppm+1e-6);
  const left=Math.floor((raster-activeW)/2),top=Math.floor((h-activeH)/2);
  req(activeW>0&&activeH>0&&left<w-seam,'Raster would hide a projector. Match the projector count and overlap to the screen aspect.');
  const nits=lumens*efficiency*gain/(Math.PI*w*h)*ppm*ppm;
  const light=levels.map(v=>nits*(p.match?ceiling:v)/100);
  const tiles=levels.map((level,i)=>{
    const x=i*(w-seam);
    return {index:i+1,x,level,trim:p.match?ceiling/level:1,brightness:light[i],
      from:Math.max(x,left)-left,to:Math.min(x+w,left+activeW)-left-1};
  });
  const warnings=[];
  if(left||top)warnings.push('Centered mask starts at X '+left+', Y '+top+' px. Check spill outside the screen.');
  if(!p.match&&Math.max(...levels)>ceiling)warnings.push('Unequal levels can leave visible seams. Use measured trims or match the dimmest projector.');
  const rows=tiles.map(t=>[t.index,t.x,t.from,t.to,pct(t.level),pct(t.trim*100),fmt(t.brightness,1)]);
  return {tiles,w,h,n,seam,ppm,raster,activeW,activeH,left,top,gamma,light,levels,warnings,
    headers:['Unit','Canvas X','Active first X','Active last X','Measured','Linear trim','Est. cd/m²'],table:rows};
}
function ramp(x){return (1-Math.cos(Math.PI*x))/2}
function maskValue(b,i,x){
  const t=b.tiles[i],u=t.x+x;
  if(u<b.left||u>=b.left+b.activeW)return 0;
  let v=t.trim;
  if(i&&x<b.seam)v*=ramp((x+.5)/b.seam);
  if(i<b.n-1&&x>=b.w-b.seam)v*=1-ramp((x-b.w+b.seam+.5)/b.seam);
  return Math.round(255*Math.pow(v,1/b.gamma));
}

const fiberGrades=['OS2','OM1','OM2','OM3','OM4','OM5','Other'];
function fiber(p,run){
  const length=num(p.length,.01,500000,'cable length'),capacity=int(p.strands,1,288,'strand count');
  const loss=num(p.loss,0,25,'loss per km')*length/1000+
    int(p.pairs,0,200,'mated pairs')*num(p.pairDb,0,10,'loss per pair')+
    int(p.splices,0,500,'splices')*num(p.spliceDb,0,10,'loss per splice')+num(p.extra,0,100,'other loss');
  const margin=num(p.reserve,0,50,'reserve');
  const lo=num(p.low,-90,40,'minimum Tx'),hi=num(p.high,lo,40,'maximum Tx');
  const min=num(p.sensitivity,-100,40,'Rx sensitivity'),max=num(p.overload,min,40,'Rx overload');
  const wavelength=int(p.wave,250,3000,'wavelength'),reach=num(p.reach,.01,500000,'rated reach');
  const budget=lo-min,remaining=budget-loss-margin,warnings=[];
  req(fiberGrades.includes(p.grade),'Choose the fiber grade.');
  for(const f of ['tx','rx','a','b'])name(p[f],'connector or module');
  if(p.moduleGrade&&p.moduleGrade!=='Unspecified'&&p.grade!==p.moduleGrade)warnings.push('The specified optic grade and cable grade differ. Verify the module requirements.');
  if(p.rxWave!=null&&int(p.rxWave,250,3000,'receiver wavelength')!==wavelength)warnings.push('The transmitter and receiver wavelengths differ. Verify the supported band.');
  if(run){
    const grades=run.cables.map(c=>({om3:'OM3',om4:'OM4',sm:'OS2'})[c.profile]).filter(Boolean);
    if(grades.length&&!grades.includes(p.grade))warnings.push('The cable profile differs from the selected fiber grade.');
  }
  if(remaining<0)warnings.push('Path exceeds the optical budget after reserve by '+fmt(-remaining)+' dB.');
  if(hi-loss>max)warnings.push('Estimated strongest receive power exceeds the overload limit.');
  else if(hi>max)warnings.push('Check overload at minimum actual loss. The estimated loss can be higher than measured.');
  if(length>reach)warnings.push('Route exceeds rated reach for this optic and fiber grade.');
  const map=new Map(),services=new Set();
  const links=rows(p.links,288,3,'Strand assignments');
  for(const [service,tx,rx] of links){
    const key=name(service,'service').toLowerCase();
    req(!services.has(key),'Duplicate service name '+service+'.');
    services.add(key);
    for(const [strand,way] of [[tx,'A → B'],[rx,'B → A']]){
      if(strand==='-'&&way==='B → A')continue;
      const k=parse(strand,'strand',1,capacity,true);
      req(!map.has(k),'Strand '+k+' has two services or directions.');
      map.set(k,{service,way});
    }
  }
  const table=Array.from({length:capacity},(_,i)=>{
    const s=map.get(i+1);
    return [i+1,s?.service||'Spare',s?.way||'',p.a,p.b,p.grade,length,wavelength,p.tx,p.rx,fmt(loss,3),fmt(remaining,3),fmt(lo-loss,3),fmt(hi-loss,3),p.rxWave??'',p.moduleGrade||'',warnings.join(' / ')];
  });
  return {warnings,loss,budget,remaining,lo:lo-loss,hi:hi-loss,spares:capacity-map.size,size:map.size,services:services.size,
    headers:['Strand','Service','Direction','A end','B end','Grade','m','nm','Tx','Rx','Loss dB','Spare dB after reserve','Min Rx dBm','Max Rx dBm','Rx nm','Optic grade','Review'],table};
}
function routes(ctx){
  if(!ctx.state.cable?.runs?.length)return [];
  return get('Cable','cable').paths(ctx).filter(r=>r.cables.some(c=>['om3','om4','sm','opt'].includes(c.profile)));
}

const types=['Source','Pass','Sync','Convert','Display'];
function clocks(p){
  const target=name(p.master,'master reference'),hz=num(p.hz,1,500,'show frame rate'),max=num(p.maxMs,0,60000,'delay threshold');
  const nodes=new Map(),warnings=[],references=new Map();
  for(const [id,source,capacity] of rows(p.dist||'',64,3,'Reference distribution')){
    name(id,'reference ID');name(source,'distribution source');
    req(id!=='Free'&&!references.has(id),'Reserve Free for unlocked devices and use each reference ID once.');
    references.set(id,{id,source,capacity:parse(capacity,'reference outputs',1,2048,true),devices:[]});
  }
  for(const [id,parent,kind,reference,rate,frames,extra] of rows(p.graph,150,7,'Signal map')){
    name(id,'device name');name(reference,'reference');
    req(!nodes.has(id)&&id!=='-','Use a unique device label for '+id+'.');
    req(types.includes(kind),'Check the role of '+id+'.');
    req((kind==='Source')===(parent==='-'),'Sources use - for input. Other stages need an upstream device.');
    nodes.set(id,{id,parent,kind,reference,hz:parse(rate,id+' output fps',1,500),frames:parse(frames,id+' delay frames',0,999),
      ms:parse(extra,id+' extra ms',0,60000),issues:[],children:[]});
  }
  req(nodes.size,'Enter a signal path.');
  const ordered=[];
  function resolve(n){
    if(n.done)return;
    req(!n.busy,'Circular path at '+n.id+'.');n.busy=true;
    const pre=nodes.get(n.parent);
    if(n.kind!=='Source'){
      req(pre,'Unknown input '+n.parent+' for '+n.id+'.');
      resolve(pre);pre.children.push(n);
      const change=Math.abs(n.hz-pre.hz)>.0001;
      if(change&&n.kind!=='Convert')n.issues.push('Unplanned rate conversion');
      if(n.kind!=='Sync'&&n.kind!=='Convert'&&n.reference!==pre.reference)n.issues.push('Reference domain crossing');
    }
    if(n.reference==='Free')n.issues.push('Free-running');
    if(n.kind==='Display'){
      if(n.reference!==target)n.issues.push('Check display lock');
      if(Math.abs(n.hz-hz)>.0001)n.issues.push('Check output rate');
    }
    n.own=1000*n.frames/n.hz+n.ms;n.total=(pre?.total||0)+n.own;
    if(n.kind==='Display'&&n.total>max)n.issues.push('Over delay target');
    for(const msg of n.issues)warnings.push(n.id+' · '+msg);
    n.done=true;ordered.push(n);
  }
  for(const n of nodes.values())resolve(n);
  const displays=ordered.filter(n=>n.kind==='Display');
  req(displays.length,'Include a Display destination.');
  req(displays.every(n=>!n.children.length),'Use a distribution stage before each display.');
  const high=Math.max(...displays.map(n=>n.total)),low=Math.min(...displays.map(n=>n.total));
  for(const n of ordered){
    if(!n.children.length&&n.kind!=='Display')warnings.push(n.id+' · No destination');
    if(n.kind==='Display')n.align=high-n.total;
  }
  for(const n of ordered){
    if(n.reference==='Free')continue;
    const group=references.get(n.reference);
    if(group){group.devices.push(n.id);n.jack=group.devices.length;n.clock=group.source}
    else if(references.size){
      n.issues.push('Missing clock source');warnings.push(n.id+' · Missing clock source');
    }
  }
  for(const group of references.values())if(group.devices.length>group.capacity)
    warnings.push(group.id+' · '+group.devices.length+' reference feeds requested for '+group.capacity+' outputs.');
  const table=ordered.map(n=>[n.id,n.parent,n.kind,n.reference,n.hz,fmt(n.own,3),fmt(n.total,3),n.align==null?'':fmt(n.align,3),n.issues.join(' / '),n.clock||'',n.jack??'']);
  return {ordered,high,low,displays,distribution:[...references.values()],warnings,headers:['Stage','Input','Role','Ref','FPS','Stage ms','Path ms','Align +ms','Review','Reference source','DA port'],table};
}

function products(ctx){
  // Inventory can initialize a list. Keep read-only previews side-effect free.
  return get('Inventory','inventory').collect({...ctx,state:{...ctx.state}},false)
    .filter(d=>d.required>0&&d.powered!==false).map(d=>({id:d.key,name:title(d),qty:d.required,watts:d.watts,category:d.category}));
}
const heatKey='heat64';
function available(items,studies,id){
  const map=new Map(items.map(d=>[d.id,{...d,room:d.qty}]));
  for(const z of studies)if(z.id!==id)for(const row of arr(z.loads)){
    const d=map.get(row.key);
    if(d)d.qty-=int(row.qty,1,1e6,'installed quantity');
  }
  return [...map.values()];
}
function heat(p,items){
  const rise=num(p.rise,.1,100,'allowed temperature rise'),headroom=num(p.reserve,0,200,'cooling reserve');
  const airflow=num(p.air,0,1e7,'available air delivery'),capacity=num(p.cool,0,1e6,'available cooling');
  const inventory=new Map(items.map(d=>[d.id,d])),warnings=[];
  req(Array.isArray(p.loads)&&p.loads.length<=1000,'Use up to 1,000 equipment lines per zone.');
  const records=[],used=new Map();
  for(const load of p.loads){
    const entry=inventory.get(load.key);
    req(entry,'Removed inventory. Remove or replace the missing product.');
    const qty=int(load.qty,1,1e6,'installed quantity');
    used.set(load.key,(used.get(load.key)||0)+qty);
    req(used.get(load.key)<=entry.qty,entry.name+' exceeds available room quantity after other zones.');
    const watts=num(load.watts===null?entry.watts:load.watts,.01,1e7,'unit watts for '+entry.name);
    records.push({name:entry.name,key:entry.id,qty,watts,duty:num(load.duty,0,100,'duty factor'),source:load.watts===null?'Inventory':'Entered'});
  }
  for(const [item,count,rating,factor] of rows(p.custom,160,4,'Additional heat loads')){
    records.push({name:name(item),key:'',qty:parse(count,'unit count',1,1e6,true),watts:parse(rating,'watts',.01,1e7),duty:parse(factor,'duty',0,100),source:'Additional'});
  }
  req(records.length,'Add a room product or enter an additional load.');
  let peak=0,expected=0;
  for(const r of records){
    peak+=r.watts*r.qty;
    r.load=r.watts*r.qty*r.duty/100;
    expected+=r.load;
  }
  records.sort((a,b)=>b.load-a.load);
  const load=(p.full?peak:expected)*(1+headroom/100);
  // Sensible heat balance with assumed air density 1.2 kg/m³ and cp 1005 J/(kg K).
  const required=load*3600/(1.2*1005*rise),btu=load*3.412141633;
  if(!capacity)warnings.push('Cooling capacity unconfirmed.');
  else if(capacity*1000<load)warnings.push('Cooling shortfall of '+fmt((load-capacity*1000)/1000,3)+' kW at this load.');
  if(!airflow)warnings.push('Delivered airflow unconfirmed.');
  else if(airflow<required)warnings.push('Airflow shortfall of '+Math.ceil(required-airflow)+' m³/h at this load.');
  const table=records.map(r=>[r.name,r.qty,r.watts,r.duty,fmt(r.load),fmt(r.load*3.412141633),r.source,r.key]);
  return {records,peak,expected,load,btu,required,warnings,
    headers:['Equipment','Count','W each','Duty %','Average W','Avg BTU/h','Source','Product ID'],table};
}

const labels={receivers64:'Receiving cards',blend64:'Edge blend',fiber64:'Fiber',sync64:'Video sync',heat64:'Thermal'};
function fingerprint(ctx,k,p){
  const d=devices(ctx).find(x=>x.id===p.id);
  if(k==='receivers64')return signature([d?.panelGrid,d?.cabinetMap,d?.tileWidth,d?.tileHeight,active(ctx,p.id)]);
  if(k==='blend64')return signature([d?.rightEdge,d?.upEdge,d?.width,d?.height,d?.x,d?.y,d?.z,d?.yaw,arr(db(ctx).projection).find(a=>a.id===p.id)]);
  if(k==='fiber64')return signature(p.run?routes(ctx).find(x=>x.id===p.run)||null:null);
  if(k==='sync64')return signature(arr(p.references).map(r=>{
    const d=devices(ctx).find(a=>a.id===r.id);
    return d?[d.id,d.key,d.name,d.model]:null;
  }));
  if(k===heatKey){
    const list=new Map(products(ctx).map(x=>[x.id,x]));
    return signature(arr(p.loads).map(l=>list.get(l.key)||null));
  }
}
function review(ctx,warn){
  for(const k of Object.keys(labels)){
    const studies=arr(db(ctx)[k]);
    for(const p of studies){
      const prefix=labels[k]+' · '+p.name+' · ';
      try{
        if(p.basis!==fingerprint(ctx,k,p))warn(prefix+'Linked room data changed. Check the saved study.');
        let result;
        if(k==='receivers64')result=receivers(roomWalls(ctx).find(x=>x.id===p.id),active(ctx,p.id),p);
        else if(k==='blend64')result=blend(screens(ctx).find(x=>x.id===p.id),p);
        else if(k==='fiber64'){
          const run=p.run&&routes(ctx).find(x=>x.id===p.run);
          if(p.run&&!run)warn(prefix+'Missing cable run.');
          if(run&&run.requiredM>p.length+.001)warn(prefix+'The selected fiber falls short of the new route.');
          result=fiber(p,run);
        }
        else if(k==='sync64')result=clocks(p);
        else result=heat(p,available(products(ctx),studies,p.id));
        for(const msg of result.warnings.slice(0,4))warn(prefix+msg);
      }catch(err){warn(prefix+err.message,'error')}
    }
  }
}

// Consistent save, reset and export behavior across the five worksheets.
const row=(...items)=>'<div class="row">'+items.join('')+'</div>';
function controls(ui,old,caption){
  return row(ui.button('run','Preview','primary'),ui.button('save',caption),old?ui.button('remove','Remove','small'):'');
}
function clear(ui,old){
  if(!old)return;
  ui.act.remove=()=>{
    ui.out(ui.note('Remove this saved study? The equipment and cable plan stay unchanged.')+row(ui.button('confirm','Remove study'),ui.button('cancel','Cancel')));
    ui.act.confirm=()=>{ui.write({[ui.mode]:ui.saved(ui.mode).filter(x=>x.id!==old.id)});ui.focus('')};
    ui.act.cancel=ui.draw;
  };
}
function linked(ui,items,label,empty){
  const saved=ui.saved(ui.mode),options=items.map(d=>[d.id,title(d)]);
  for(const p of saved)if(!items.some(d=>d.id===p.id))options.push([p.id,'Missing · '+p.name]);
  const id=options.some(([id])=>id===ui.selected)?ui.selected:options[0]?.[0];
  const d=items.find(d=>d.id===id),old=saved.find(x=>x.id===id);
  const chooser=options.length?ui.select('selection',label,options,id):'';
  if(!d){
    clear(ui,old);
    ui.body.innerHTML=ui.panel(label,chooser+ui.note(empty)+(old?ui.button('remove','Remove missing study'):'')+'<div class="eng-result"></div>');
    return {};
  }
  return {chooser,old,d};
}
function records(ui,label){
  const list=ui.saved(ui.mode),old=list.find(x=>x.id===ui.selected);
  return {list,old,chooser:ui.select('selection',label,[['','+ New study'],...list.map(x=>[x.id,x.name])],old?.id||'')};
}
function save(ui,p){
  p.name=name(p.name);p.basis=fingerprint(ui.ctx,ui.mode,p);
  const studies=ui.saved(ui.mode).filter(r=>r.id!==p.id);
  req(studies.length<200,'Use up to 200 saved studies per tool.');
  req(!studies.some(r=>r.name===p.name)||['receivers64','blend64'].includes(ui.mode),'Use a distinct study name.');
  const size=new Blob([JSON.stringify({...ui.ctx.state,engineering:{...ui.db(),[ui.mode]:studies.concat(p)}})]).size;
  req(size<35000000,'Export a backup and remove older studies before saving.');
  ui.save(ui.mode,p);ui.focus(p.id);ui.message(labels[ui.mode]+' saved. Check the new study in Design checks.');
}
function study(ui,old,fn,run=true){
  clear(ui,old);
  const go=commit=>{
    ui.notice('');
    try{
      const {p,result,html,after,file}=fn();
      if(commit){save(ui,p);return}
      const snapshot=JSON.stringify(ui.read());
      ui.out(html);
      const guard=()=>req(snapshot===JSON.stringify(ui.read()),'Refresh the preview before exporting.');
      ui.act.export=()=>{guard();ui.ctx.csv(file+'.csv',[result.headers,...result.table])};
      if(after)after(guard);
    }catch(err){ui.out(ui.alert([err.message]));if(commit)ui.notice('Check the inputs before saving.')}
  };
  ui.act.run=()=>go(false);ui.act.save=()=>go(true);
  if(run)go(false);
  if(old&&old.basis!==fingerprint(ui.ctx,ui.mode,old))ui.notice('Linked room data changed. Review the preview before saving.');
}
const table=(ui,r,cols=100,limit=150)=>ui.details(r.headers.slice(0,cols),r.table.slice(0,limit).map(row=>row.slice(0,cols)))+
  (r.table.length>limit?ui.note('Showing '+limit+' lines. The CSV includes all '+counts(r.table.length)+'.'):'');
const warnings=(ui,r)=>ui.alert(r.warnings.slice(0,6))+(r.warnings.length>6?ui.note((r.warnings.length-6)+' more warnings. Resolve these and preview again.'):'');
const chart=(title,width=920,height=280)=>'<canvas class="av64-chart" aria-label="'+title+'" width="'+width+'" height="'+height+'"></canvas>';
function bars(canvas,data,unit,limit=8){
  const c=canvas.getContext('2d'),scale=canvas.width-390,max=Math.max(.001,...data.map(r=>r[1]));
  const items=data.slice(0,limit);canvas.height=items.length*38+16;
  c.font='19px Segoe UI, sans-serif';c.textBaseline='middle';
  for(const [i,[label,value,bad]] of items.entries()){
    const y=i*38+27;
    c.fillStyle='#deeafb';c.fillText(label,16,y,208);
    c.fillStyle='#192e43';c.fillRect(238,y-9,scale,18);
    c.fillStyle=bad?'#ff9c5a':'#45cabc';c.fillRect(238,y-9,scale*value/max,18);
    c.fillStyle='#bed6eb';c.fillText(fmt(value)+' '+unit,250+scale,y,130);
  }
}

function wallDiagram(canvas,b,current){
  const c=canvas.getContext('2d'),s=Math.min((canvas.width-48)/b.plan.width,(canvas.height-48)/b.plan.height);
  const ox=(canvas.width-b.plan.width*s)/2,oy=(canvas.height-b.plan.height*s)/2;
  const palette=['#146087','#1c7667','#584999','#2a6274','#375397','#237f80'];
  c.font='16px Segoe UI, sans-serif';c.textAlign='center';c.textBaseline='middle';
  let last='';
  for(const card of b.cards){
    const x=ox+s*card.x,y=oy+s*card.y,w=s*card.width,h=s*card.height;
    c.fillStyle=card.status==='Offline'?'#b63e4a':card.status==='Return'?'#ad5519':palette[(Number(card.port)-1)%palette.length];
    c.fillRect(x,y,Math.max(1,w-1.5),Math.max(1,h-1.5));
    c.fillStyle='#fff';
    if(w>38&&h>22)c.fillText(card.id,x+w/2,y+h/2,Math.max(30,w-4));
    if(card.label!==last&&w>14&&h>14){
      c.fillStyle='#a7e6fe';c.fillRect(x,y,5,5);
    }
    last=card.label;
  }
  if(current){
    c.lineWidth=3;c.strokeStyle='#ffdc82';
    c.strokeRect(ox+current.x*s,oy+current.y*s,current.width*s,current.height*s);
  }
  return {ox,oy,s};
}
function receiverUI(ui){
  const {ctx,act,read,q,select,note,panel,stats,group,text,number:val,multi,button}=ui;
  const {chooser,d,old}=linked(ui,roomWalls(ctx),'Room wall','Add an LED wall and save its LED processor study.');
  if(!d)return;
  const base=active(ctx,d.id);
  act.wall=()=>{ui.change('walllab');ui.focus(d.id)};
  if(!base){
    clear(ui,old);
    ui.body.innerHTML=panel('Link the output groups',chooser+note('Set up the canvas, ports and return path in LED processor and save that study first.')+
      row(button('wall','Open LED processor','primary'),old?button('remove','Remove saved receivers'):'')+'<div class="eng-result"></div>');
    return;
  }
  const v=old||{across:1,down:1,model:'Example receiver',prefix:'RX-',first:1,maxW:d.tileWidth,maxH:d.tileHeight,maxPx:d.tilePixels,perPort:64,redundancy:base.backup};
  ui.split(panel('Receiver patch',chooser+note(base.model+' · '+base.fps+' Hz · '+base.bits+' bpc · '+d.tileWidth+' × '+d.tileHeight+' px per cabinet')+
    group(text('model','Receiver model',v.model),text('prefix','Label prefix',v.prefix,24),val('first','First ID',v.first))+
    group(val('across','Cards across',v.across),val('down','Cards down',v.down),select('order','Inside each cabinet',['Across','Down'],v.order))+
    group(val('maxW','Card width limit (px)',v.maxW),val('maxH','Card height limit (px)',v.maxH),val('maxPx','Pixels per card',v.maxPx),val('perPort','Card limit per port',v.perPort))+
    group(select('redundancy','Return plan',[['none','Single feed'],['loop','Separate group'],['dual','Mirror chassis']],v.redundancy),
      text('lost','Simulate lost output',v.lost||'',20))+
    note('Test a primary chassis (1), group (1.1) or port (1.1.1). Clear the field for normal operation. Confirm the example limits at the actual refresh rate.')+
    multi('serials','Card ID, serial (optional)',v.serials||'','RX-0001, 024695')+
    controls(ui,old,'Save receivers')+row(button('wall','Edit processor'))),
    panel('Distribution and return paths','<div class="eng-result"></div>'));
  study(ui,old,()=>{
    const {selection,...form}=read();
    const p={...form,id:d.id,name:title(d)};
    const r=receivers(d,base,p);
    const file=r.family+'-receivers';
    const html=stats(['Receivers',counts(r.cards.length)],['Card raster',r.width+' × '+r.height],
      ['On return',counts(r.cards.filter(x=>x.status==='Return').length)],['Offline',counts(r.offline)])+
      warnings(ui,r)+chart('Primary output colors with return paths in orange and offline cards in red',920,350)+
      '<div class="av64-inspect" data-keep-result><label class="field">Card ID or serial<input maxlength="160" autocomplete="off" data-receiver></label>'+button('find','Find card')+
        '<output aria-live="polite"></output></div>'+
      note('Select a card in the map or search by ID. Orange indicates return feed. Red indicates signal loss.')+
      row(button('export',r.family+' worksheet CSV'),button('config','Planner configuration JSON'))+
      note('These are planning exports for manual entry and comparison. Do not load them as processor firmware or native mapping files.')+
      ui.details(['Primary','Return','Cards','Pixel load','First','Last','Test'],r.chains.slice(0,120).map(c=>[c.primary,c.backup||'—',c.count,pct(100*c.load),c.start,c.end,c.status]))+
      (r.chains.length>120?note('Showing the first 120 chains. The worksheet includes every receiver.'):'');
    return {p,result:r,html,file,after:guard=>{
      const canvas=q('.av64-chart'),query=q('[data-receiver]'),detail=q('.av64-inspect output');
      function inspect(c){
        wallDiagram(canvas,r,c);
        if(!c){detail.textContent='No matching receiver in this study.';return}
        query.value=c.id;
        detail.textContent=c.label+' · '+c.status+' · '+c.unit+'.'+c.group+'.'+c.port+' #'+c.step+
          (c.backup?' · return '+c.backup+' #'+c.reverse:' · no return')+' · '+(c.serial||'Serial unassigned');
      }
      let {ox,oy,s}=wallDiagram(canvas,r);
      canvas.classList.add('av64-pick');
      canvas.onclick=event=>{
        const rect=canvas.getBoundingClientRect(),x=((event.clientX-rect.left)*canvas.width/rect.width-ox)/s,y=((event.clientY-rect.top)*canvas.height/rect.height-oy)/s;
        inspect(r.cards.find(c=>x>=c.x&&x<c.x+c.width&&y>=c.y&&y<c.y+c.height));
      };
      act.find=()=>{const value=query.value.trim().toUpperCase();inspect(value&&r.cards.find(c=>c.id.toUpperCase()===value||c.serial.toUpperCase()===value))};
      inspect(r.cards.find(c=>c.status!=='Primary')||r.cards[0]);
      act.config=()=>{
        guard();
        const {basis,...controller}=base;
        const blob=new Blob([JSON.stringify({format:'epp-receiver-plan-1',family:r.family,controller:{...controller,backup:p.redundancy},receiver:p,
          capacities:{port:r.plan.limit,group:r.plan.card,chassis:r.plan.processor},chains:r.chains,cards:r.cards})],{type:'application/json'});
        req(blob.size<22000000,'Split the wall into smaller studies for JSON export.');
        return ctx.download(file+'.json',blob);
      };
    }};
  });
}
function blendPlot(canvas,b){
  const c=canvas.getContext('2d'),s=(canvas.width-48)/b.raster,ox=24,oy=58,H=148;
  c.font='17px Segoe UI, sans-serif';c.textBaseline='middle';c.textAlign='center';
  const palette=['#44c3e6','#ffab61','#52d7b2','#ad9efa'];
  for(const [i,t] of b.tiles.entries()){
    const x=ox+t.x*s,w=b.w*s,h=b.seam*s;
    const color=palette[i%palette.length];
    c.fillStyle=color;c.globalAlpha=.2;c.fillRect(x,oy,w,H);c.globalAlpha=1;
    c.strokeStyle=color;c.lineWidth=2;c.strokeRect(x,oy,w,H);
    c.fillStyle=color;c.fillText('P'+t.index+'   '+fmt(t.brightness,1)+' nits',x+w/2,30,(b.w-b.seam)*s-4);
    c.fillStyle='#cce2fa';c.fillText(t.from+' – '+t.to,x+w/2,236,(b.w-b.seam)*s-4);
    c.beginPath();
    const steps=Math.max(100,Math.ceil(w));
    for(let j=0;j<=steps;j++){
      const px=Math.min(b.w-1,Math.floor(j*b.w/steps));
      const y=oy+H-10-(H-20)*maskValue(b,i,px)/255;
      c.lineTo(x+j*w/steps,y);
    }
    c.lineWidth=3;c.stroke();
    if(i){c.fillStyle='#e4f2ff';c.fillText(b.seam+' px',x+h/2,oy+H-24,h+26)}
  }
}
function pattern(b,i,mask){
  req(b.w*b.h<=34000000,'Use a raster of 34 megapixels or less.');
  const cv=document.createElement('canvas');cv.width=b.w;cv.height=b.h;
  const c=cv.getContext('2d');
  req(c,'Cannot allocate a canvas on this station.');
  c.fillStyle='black';c.fillRect(0,0,b.w,b.h);
  const offset=b.tiles[i].x,bottom=b.top+b.activeH;
  if(mask){
    for(let x=0;x<b.w;x++){
      const v=maskValue(b,i,x);
      c.fillStyle='rgb('+[v,v,v].join(',')+')';c.fillRect(x,b.top,1,b.activeH);
    }
  }else{
    const first=Math.max(0,b.left-offset),last=Math.min(b.w,b.left+b.activeW-offset);
    c.save();c.beginPath();c.rect(first,b.top,last-first,b.activeH);c.clip();
    const step=Math.max(8,Math.round(Math.min(b.h,b.w)/10));
    c.fillStyle='#163250';c.fillRect(0,0,b.w,b.h);
    c.fillStyle='#3875a3';
    for(let x=first;x<last;x++)if((x+offset-b.left)%step===0)c.fillRect(x,b.top,1,b.activeH);
    for(let y=b.top;y<bottom;y+=step)c.fillRect(first,y,last-first,1);
    c.fillStyle='#48e3ff';c.fillRect(first,b.top,last-first,2);c.fillRect(first,bottom-2,last-first,2);
    if(!i)c.fillRect(first,b.top,2,b.activeH);
    if(i===b.n-1)c.fillRect(last-2,b.top,2,b.activeH);
    for(const seam of [i?0:null,i<b.n-1?b.w-b.seam:null].filter(x=>x!==null)){
      c.fillStyle='#ffad48';c.fillRect(seam,b.top,2,b.activeH);c.fillRect(seam+b.seam-2,b.top,2,b.activeH);
      const mid=seam+Math.floor(b.seam/2);
      c.fillStyle='white';c.fillRect(mid,b.top,1,b.activeH);
      for(const part of [.2,.5,.8])c.fillRect(seam,b.top+Math.floor(part*b.activeH),b.seam,1);
    }
    c.fillStyle='white';c.textAlign='center';c.textBaseline='middle';c.font='bold '+step+'px sans-serif';
    c.fillText('P'+(i+1),(first+last)/2,b.h/2,Math.max(1,last-first-(i?b.seam:0)-(i<b.n-1?b.seam:0)));
    c.restore();
  }
  return cv;
}
function savePNG(ctx,canvas,name){
  const url=canvas.toDataURL('image/png');
  req(url.startsWith('data:image/png;base64,')&&url.length<24000000,'Use a smaller raster for PNG export.');
  if(ctx.embedded)return ctx.download(name,new Blob([url.split(',')[1]]));
  const a=document.createElement('a');a.download=name;a.href=url;a.click();
}

function blendUI(ui){
  const {ctx,act,read,q,panel,button,u,group,number:v,toggle,text,note,select,stats}=ui;
  const {d,old,chooser}=linked(ui,screens(ctx),'Projection surface','Add a projection screen in the room first.');
  if(!d)return;
  const s=arr(db(ctx).projection).find(p=>p.id===d.id);
  const setup={count:Math.max(2,s?.count||2),px:1920,py:Math.round(1920/(s?.aspect||16/9)),seam:Math.round(1920*(s?.overlap||15)/100),
    lumens:s?.lumens||8000,efficiency:s?.efficiency||75,gain:s?.gain||1,gamma:2.2,match:true};
  const p=old||setup;
  ui.split(panel('Projector array',chooser+note(u.fmt(edge(d.rightEdge,d.width),'length')+' × '+u.fmt(edge(d.upEdge,d.height),'length')+
    (s?' · New arrays start from the saved lens study. Confirm the raster and shared pixels.':' · Use Projection to check physical placement, throw and shadows.'))+
    group(v('count','Across',p.count),v('px','Width per output (px)',p.px),v('py','Height per output (px)',p.py),v('seam','Shared pixels',p.seam))+
    group(v('lumens','Source lumens',p.lumens),v('efficiency','Delivery (%)',p.efficiency),v('gain','Screen gain',p.gain),v('gamma','Display gamma',p.gamma))+
    text('trims','Relative light per projector (%), left to right',p.trims||'')+toggle('match','Trim to the dimmest unit',p.match)+
    note('Optional example for two projectors — 100, 90. Verify uniformity with the actual surfaces and optics.')+
    controls(ui,old,'Save blend')+row(button('optics','Check lenses'),s?button('use','Load lens study'):'')
    ),panel('Composite image and ramp levels','<div class="eng-result"></div>'));
  act.optics=()=>{ui.change('projection');ui.focus(d.id)};
  act.use=()=>{
    for(const k of ['count','px','py','seam','lumens','efficiency','gain'])q('[name='+k+']').value=setup[k];
    q('[name=trims]').value='';act.run();
  };
  study(ui,old,()=>{
    const {selection,...form}=read();
    const p={...form,id:d.id,name:title(d)},b=blend(d,p);
    const html=stats(['Active raster',b.activeW+' × '+b.activeH],['Density',fmt(b.ppm,1)+' px/m'],
      ['Overlap width',u.fmt(b.seam/b.ppm,'length')],['Peak estimate',fmt(Math.max(...b.light),1)+' nits'])+
      warnings(ui,b)+chart('Output mask values with shared pixel strips',920,260)+
      note('Output ramp values above the active X ranges. Use the same gamma for every projector. Check black levels and blend alignment on site.')+
      table(ui,b)+row('<span data-keep-result>'+select('output','Output',b.tiles.map(t=>[t.index,'Projector '+t.index]),1)+'</span>',
        button('grid','Grid PNG'),button('mask','Mask PNG'),button('export','Layout CSV'))+
      note('Export one output at a time. Use the grid for alignment and the grayscale mask for compensation. Avoid a second blend in the projector.');
    return {p,result:b,html,file:'Projection-blend',after:()=>{
      q('[name=output]').removeAttribute('name');
      blendPlot(q('.av64-chart'),b);
      for(const actName of ['grid','mask']){
        act[actName]=()=>{
          const i=int(Number(q('[data-keep-result] select').value),1,b.n,'projector')-1;
          return savePNG(ctx,pattern(b,i,actName==='mask'),'Blend-P'+(i+1)+'-'+actName+'.png');
        };
      }
    }};
  });
}
function strandDiagram(canvas,r){
  const c=canvas.getContext('2d'),cols=Math.min(r.table.length,12);
  const w=(canvas.width-24)/cols;canvas.height=20+54*Math.ceil(r.table.length/cols);
  c.font='18px Segoe UI, sans-serif';c.textBaseline='middle';c.textAlign='center';
  for(const [i,[index,,way]] of r.table.entries()){
    const x=12+i%cols*w,y=10+Math.floor(i/cols)*54;
    c.fillStyle=way==='A → B'?'#176595':way?'#1a7260':'#293d53';
    c.fillRect(x+2,y+2,w-4,50);
    c.fillStyle='#f1fafc';c.fillText(String(index).padStart(2,'0'),x+w/2,y+16);
    c.fillStyle='#b4deef';c.fillText(way||'Spare',x+w/2,y+36);
  }
}
function fiberUI(ui){
  const {ctx,act,q,read,number:v,text,length,u,group,note,multi,button,select,panel,stats}=ui;
  const {chooser,old,list}=records(ui,'Saved trunks'),runs=routes(ctx);
  const options=[['','Standalone trunk'],...runs.map(r=>[r.id,r.name+' · '+u.fmt(r.requiredM,'length')])];
  if(old?.run&&!runs.some(r=>r.id===old.run))options.push([old.run,'Missing cable run']);
  const p=old||{name:'FOH to stage',grade:'OS2',strands:12,length:100,tx:'A optic',rx:'B optic',a:'LC/UPC',b:'LC/UPC',
    wave:1310,reach:10000,low:-8,high:-1,sensitivity:-15,overload:0,loss:.4,pairs:2,pairDb:.5,splices:0,spliceDb:.1,extra:0,reserve:3,links:''};
  ui.split(panel('Fiber assignment',chooser+text('name','Trunk name',p.name)+select('run','Cable path',options,p.run||'')+
    group(length('distance','Installed length',p.length),select('grade','Grade',fiberGrades,p.grade),v('strands','Strands',p.strands))+
    group(text('a','A connector',p.a),text('b','B connector',p.b))+
    multi('links','Service, A to B strand, B to A strand',p.links,'Primary,1,2\nBackup,3,4')+
    note('One service per row. Use a dash for an unused return. A duplex pair uses one strand each way. Use matching optics for the two directions.')+
    controls(ui,old,'Save trunk')),
    panel('Optical power budget',group(text('tx','Tx optic',p.tx),text('rx','Rx optic',p.rx),v('wave','Tx (nm)',p.wave),v('rxWave','Rx (nm)',p.rxWave??p.wave),
        select('moduleGrade','Rated grade',['Unspecified',...fiberGrades],p.moduleGrade),length('reach','Rated reach',p.reach))+
      group(v('low','Min Tx (dBm)',p.low),v('high','Max Tx (dBm)',p.high),v('sensitivity','Sensitivity (dBm)',p.sensitivity),v('overload','Overload (dBm)',p.overload))+
      group(v('loss','Fiber dB/km',p.loss),v('pairs','Mated pairs',p.pairs),v('pairDb','dB per pair',p.pairDb),v('splices','Splices',p.splices),v('spliceDb','dB per splice',p.spliceDb),v('extra','Extra loss (dB)',p.extra),v('reserve','Reserve (dB)',p.reserve))+
      note('Inputs are examples. Enter the actual module and wavelength limits. Verify connector polish, protocol, polarity and measured receive level at both ends.')+
      '<div class="eng-result"></div>'));
  q('[name=run]').onchange=()=>{
    const r=runs.find(x=>x.id===read().run);
    if(!r)return;
    const wire=r.cables.find(c=>['om3','om4','sm','opt'].includes(c.profile));
    q('[name=distance]').value=u.to(r.requiredM,'length',6);
    q('[name=name]').value=r.name;
    if(['om3','om4'].includes(wire.profile))q('[name=grade]').value=wire.profile.toUpperCase();
    ui.notice('Route length loaded. Confirm actual patch length, strand count, grade and transceivers.');
  };
  study(ui,old,()=>{
    const {selection,distance,...form}=read(),run=runs.find(r=>r.id===form.run);
    const p={...form,id:old?.id||ctx.uid(),length:u.from(distance,'length'),reach:u.from(form.reach,'length')};
    req(!p.run||run,'Choose another cable run or switch to a standalone trunk.');
    req(!p.run||!list.some(x=>x.id!==p.id&&x.run===p.run),'This run already has a strand schedule. Select that study or use a standalone trunk.');
    req(!run||p.length+.001>=run.requiredM,'The installed length cannot be shorter than the required route.');
    const r=fiber(p,run);
    const html=stats(['Estimated loss',fmt(r.loss,3)+' dB'],['Remaining',fmt(r.remaining,3)+' dB'],['Spare strands',r.spares+' / '+p.strands],['Services',r.services])+
      warnings(ui,r)+row(button('export','Strand sheet CSV'))+
      chart('Numbered fiber strands by direction')+note('Estimated Rx '+fmt(r.lo,3)+' to '+fmt(r.hi,3)+' dBm · raw budget '+fmt(r.budget,3)+' dB before path loss and reserve.')+
      table(ui,r,6,288);
    return {p,result:r,html,file:'Fiber-strands',after:()=>strandDiagram(q('.av64-chart'),r)};
  });
}

function clockUI(ui){
  const {ctx,act,q,read,text,group,number:v,note,multi,button,select,panel,stats}=ui;
  const {chooser,old}=records(ui,'Saved signal maps');
  const nodes=devices(ctx).filter(x=>!x.part&&(x.category==='Video'||/^(ptz-camera|camera|panel:|screen:|projector:|switcher)/.test(x.key)));
  const p=old||{name:'Main stage',master:'REF-A',hz:59.94,maxMs:75,dist:'REF-A,House generator,8\nWEB,Stream clock,2',graph:'Camera A,-,Source,REF-A,59.94,1,0\nSwitcher,Camera A,Pass,REF-A,59.94,0,2\nLED,Switcher,Display,REF-A,59.94,2,0\nStream,Switcher,Convert,WEB,30,1,3\nEncoder preview,Stream,Display,WEB,30,0,5'};
  let references=arr(p.references).slice();
  ui.split(panel('Reference distribution',chooser+text('name','Map title',p.name)+
      group(text('master','Show reference',p.master),v('hz','Show rate (fps)',p.hz),v('maxMs','Target max (ms)',p.maxMs))+
      multi('dist','Optional reference ID, source, output count',p.dist||'','REF-A,House generator,8')+
      note('One reference feed per locked stage. Confirm shared, embedded and loop-through feeds separately.')+
      note('One stage per line. Repeat the upstream label to branch a signal. Sources start with a dash. Use a reference ID or Free for an unlocked device.')+
      multi('graph','Label, input, role, reference, fps, frames, extra ms',p.graph,'Camera,-,Source,REF-A,59.94,1,0')+
      note('Roles — Source, Pass, Sync, Convert and Display. Enter frame delays in output frames. Sync can change references. Convert can change rate and reference.')+
      controls(ui,old,'Save map')+row(button('reset','Clear draft'))),
    panel('Timing to each destination',group(select('device','Room equipment',[['','Manual stage'],...nodes.map(d=>[d.id,title(d)])],''),
      select('role','Role',types,'Display'),text('input','Input label','Switcher'))+
      row(button('append','Add stage'))+note('Review the generated line for the actual reference, rate and processing delay. Select Preview to recalculate.')+
      '<div class="eng-result"></div>'));
  const input=q('[name=graph]');input.rows=8;q('[name=dist]').rows=2;
  const edit=s=>{input.value=s;input.dispatchEvent(new Event('input',{bubbles:true}))};
  act.reset=()=>{references=[];q('[name=dist]').value='';edit('')};
  act.append=()=>{
    const form=read(),node=nodes.find(d=>d.id===form.device),raw=node?title(node):'Stage';
    const clean=t=>t.replace(/[,\r\n]+/g,' ').trim();
    const base=clean(raw).slice(0,150)||'Stage';
    let label=base,i=1;
    const used=new Set(form.graph.split(/\r?\n/).map(l=>l.split(',')[0].trim()));
    while(used.has(label))label=base+' '+(++i);
    const parent=form.role==='Source'?'-':clean(name(form.input,'parent stage'));
    const line=[label,parent,form.role,clean(name(form.master,'reference')),num(form.hz,1,500,'rate'),0,0].join(',');
    req(form.graph.length+line.length+1<=12000,'Shorten this map before adding another stage.');
    if(node)references.push({id:node.id,label});
    edit(form.graph?form.graph+'\n'+line:line);
  };
  study(ui,old,()=>{
    const {selection,device,role,input,...fields}=read();
    const p={...fields,id:old?.id||ctx.uid()},r=clocks(p);
    const labels=new Set(r.ordered.map(n=>n.id));
    p.references=references.filter(ref=>labels.has(ref.label));
    for(const ref of p.references)if(!nodes.some(d=>d.id===ref.id))r.warnings.push(ref.label+' · Room source removed');
    const html=stats(['Destinations',r.displays.length],['Slowest',fmt(r.high)+' ms'],['Spread',fmt(r.high-r.low)+' ms'],['Show frames',fmt(r.high*p.hz/1000)])+
      warnings(ui,r)+chart('Estimated latency per destination')+
      note('Align +ms is the extra delay to match the slowest path. The model cannot confirm physical lock, phase, clock drift or measured latency.')+
      (r.distribution.length?ui.details(['Reference','Source','Used / ports','Proposed feed order'],r.distribution.map(g=>[g.id,g.source,g.devices.length+' / '+g.capacity,g.devices.join(' → ')])):'')+
      row(button('export','Timing CSV'))+table(ui,r);
    return {p,result:r,html,file:'Video-timing',after:()=>bars(q('.av64-chart'),r.displays.slice().sort((a,b)=>b.total-a.total).map(n=>[n.id,n.total,n.issues.length]),'ms')};
  });
}
function heatUI(ui){
  const {ctx,act,q,read,text,group,number:v,toggle,note,multi,button,select,panel,stats,e}=ui;
  const {chooser,old,list}=records(ui,'Saved thermal zones');
  const stock=available(products(ctx),list,old?.id),opts=stock.filter(x=>x.qty>0);
  const p=old||{name:'Video village',reserve:20,rise:10,cool:0,air:0,full:true,custom:''};
  let loads=arr(p.loads).map(l=>({...l}));
  function label(d){return d.name+' · '+d.qty+' available'+(d.watts?' · '+d.watts+' W':' · watts needed')}
  ui.split(panel('Rack or room',chooser+text('name','Zone',p.name)+
      group(v('rise','Allowed rise (°C)',p.rise),v('reserve','Reserve (%)',p.reserve),v('cool','Cooling (kW)',p.cool),v('air','Airflow (m³/h)',p.air))+
      toggle('full','Size for full input power',p.full)+
      note('Enter zero if delivery figures are unavailable. Check all heat and ventilation inputs with the venue engineer.')+
      multi('custom','Additional loads · name, quantity, watts, duty %',p.custom,'Patch monitor,2,120,100\nUtility rack,1,600,70')+
      controls(ui,old,'Save zone')),
    panel('Equipment allocation',
      select('product','Products in the room',[['','Select a product'],...opts.map(d=>[d.id,label(d)])],'')+
      group(v('qty','Count',1),v('unit','W each (override)',''),v('factor','Duty (%)',100))+
      row(button('add','Add product'),button('all','Add remaining rated products'))+
      note('Leave the override blank to follow inventory watts. Additional loads are entered separately. Unallocated equipment stays outside the estimate.')+
      '<div class="av64-loads"></div><div class="eng-result"></div>'));
  function update(){
    const html=loads.map((l,i)=>{
      const d=stock.find(x=>x.id===l.key);
      return '<li><span>'+e((d?.name||'Missing item')+' × '+l.qty+' · '+(l.watts??d?.watts??'?')+' W · '+l.duty+'%')+'</span>'+
        button('edit'+i,'Edit','small')+button('drop'+i,'Remove','small')+'</li>';
    }).join('');
    q('.av64-loads').innerHTML=html?'<ul>'+html+'</ul>':'';
    loads.forEach((l,i)=>{
      act['edit'+i]=()=>{
        q('[name=product]').value=l.key;q('[name=qty]').value=l.qty;q('[name=unit]').value=l.watts??'';
        q('[name=factor]').value=l.duty;
        ui.notice('Edit the allocation, then choose Add product to replace this row.');
      };
      act['drop'+i]=()=>{loads.splice(i,1);update();act.run()};
    });
  }
  update();
  act.add=()=>{
    const {product:key,qty,unit:watts,factor:duty}=read();
    const d=opts.find(x=>x.id===key);req(d,'Choose a room product first.');
    int(qty,1,d.qty,'zone count');num(watts??d.watts,.01,1e7,'unit watts');num(duty,0,100,'duty');
    loads=loads.filter(l=>l.key!==key).concat({key,qty,watts,duty});update();act.run();
  };
  act.all=()=>{
    const used=new Set(loads.map(l=>l.key));
    loads.push(...opts.filter(d=>!used.has(d.id)&&d.watts>0).map(d=>({key:d.id,qty:d.qty,watts:null,duty:100})));
    update();act.run();
    ui.notice('Added rated products without an allocation in this zone. Review duty and remove gear outside the space.');
  };
  study(ui,old,()=>{
    const {selection,product,qty,unit,factor,...form}=read();
    const p={...form,id:old?.id||ctx.uid(),loads};
    const r=heat(p,stock);
    const unassigned=stock.filter(d=>d.qty>0&&!d.watts&&!loads.some(l=>l.key===d.id&&l.qty===d.qty));
    const summary=[['Expected watts',fmt(r.expected)],['Full input W',fmt(r.peak)],['Cooling target kW',fmt(r.load/1000,3)],
      ['Required m³/h',Math.ceil(r.required)],['Required CFM',Math.ceil(r.required/1.699010795)],['Target BTU/h',Math.ceil(r.btu)],['Δ°C',p.rise],['Reserve %',p.reserve]];
    const site=[];
    for(const z of list.filter(z=>z.id!==p.id).concat(p)){
      try{
        const q=z===p?r:heat(z,available(products(ctx),list.filter(x=>x.id!==p.id).concat(p),z.id));
        site.push([z.name,fmt(q.expected/1000,3),fmt(q.load/1000,3),Math.ceil(q.required),q.warnings.length]);
      }catch{site.push([z.name,'—','—','—','Review inventory'])}
    }
    const totals=site.length>1?ui.details(['Zone','Average kW','Target kW','m³/h','Warnings'],site):'';
    const html=stats(['Expected',fmt(r.expected/1000,3)+' kW'],['Full input',fmt(r.peak/1000,3)+' kW'],['With reserve',fmt(r.load/1000,3)+' kW'],['Airflow',counts(Math.ceil(r.required))+' m³/h'])+
      warnings(ui,r)+note(counts(Math.ceil(r.btu))+' BTU/h · '+counts(Math.ceil(r.required/1.699010795))+' CFM including reserve. '+
       (unassigned.length?unassigned.length+' unallocated product types have no inventory watts. Review powered devices.':''))+
      chart('Average heat by equipment')+row(button('export','Thermal CSV'))+table(ui,r,7)+totals;
    return {p,result:{...r,table:[...r.table,[],['Zone',p.name],...summary,[],['Zone','Average kW','Target kW','m³/h','Warnings'],...site]},html,file:'Thermal-zone',after:()=>bars(q('.av64-chart'),r.records.map(t=>[t.name,t.load]),'W')};
  },!!old);
  if(!old)ui.out(note('Add a product above or enter additional loads, then choose Preview.'));
}
const renders={receivers64:receiverUI,blend64:blendUI,fiber64:fiberUI,sync64:clockUI,heat64:heatUI};
const api={labels,receivers,blend,maskValue,fiber,clocks,heat,available,review,products,fingerprint,render:ui=>renders[ui.mode](ui)};
root.TSAVAV64=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
