// Field planning, bench documents and measured rehearsal checks in Show Operations.
// The simulation is derived from a read-only snapshot. It never writes to live outputs.
(function(root){
'use strict';
const Thermal=root.TSAVThermal||require('./thermal.js');
const Booking=root.TSAVBooking||require('./booking.js');
const Units=root.TSAVUnits||require('./units.js');
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const names={looms:'Cable looms',printers:'Printer calibration',access:'Venue access',racks:'Rack elevations',
  outage:'Power loss',returns:'Mix-minus',comms:'Intercom',lipsync:'Lip-sync'};
const kinds=['Door','Turn','Elevator'],sides=['Both','Front','Rear'],groups=['looms','access','racks','outage','returns','comms','lipsync'];
const find=(arr,id)=>arr.find(r=>r.id===id);
const records=(s,k)=>s.fieldbook?.[k]||[];
const rawLines=s=>[...(s.production?.cables||s.production?.runs||[]),...(s.fleet?.lines||[])];
const boxes=s=>[...(s.production?.cases||[]),...(s.fleet?.extras||[])];
const ok=(pass,msg)=>{if(!pass)throw Error(msg)};
const text=(v,n=160)=>typeof v==='string'&&v.trim().length>0&&v.length<=n&&!/[\u0000-\u001f]/.test(v);
const num=(v,lo=0,hi=100000)=>Number.isFinite(v)&&v>=lo&&v<=hi;
const integer=(v,hi=1000)=>Number.isSafeInteger(v)&&num(v,1,hi);
const norm=v=>v.trim().toLowerCase();
function list(rows,limit,key=x=>x.id){
  ok(Array.isArray(rows)&&rows.length<=limit&&rows.every(r=>r!=null&&text(key(r),256))&&
     new Set(rows.map(key)).size===rows.length,'Check for duplicate or invalid field records.');
}
function snapshot(ctx){
  const devices=(ctx.scene?.devices||[]).filter(d=>d.id&&d.name&&!d.part).map(d=>({id:String(d.id),name:d.name,key:d.key||''}));
  const power=ctx.state?.power||{};
  return {devices,
    services:(power.services||[]).filter(r=>r?.id).map(r=>({id:String(r.id),name:r.name})),
    panels:(power.panels||[]).filter(r=>r?.id).map(r=>({id:String(r.id),name:r.name,service:r.service,parent:r.parent||'',
      branches:(r.branches||[]).filter(b=>b?.id).map(b=>({id:String(b.id),label:b.label||b.id}))})),
    loads:(power.assignments||[]).filter(r=>r?.branch&&r?.key).map((r,i)=>({id:String(r.id||'legacy-'+i),branch:r.branch,key:r.key,name:r.name||r.key,qty:r.qty}))};
}
function validate(db){
  if(db.tapeProfiles!=null){
    list(db.tapeProfiles,250);
    const seen=new Set();
    for(const p of db.tapeProfiles){
      Thermal.profile(p);
      ok(text(p.device)&&num(p.measured,80,120),'Enter a printer name and measured feed.');
      const key=JSON.stringify([norm(p.device),p.width,p.length]);
      ok(!seen.has(key),'Edit the existing profile for this printer and stock size.');seen.add(key);
    }
  }
  for(const s of db.shows){
    const f=s.production?.field;
    if(f!=null){
      for(const key of ['devices','services','panels','loads'])ok(Array.isArray(f[key])&&f[key].every(r=>r&&typeof r.id==='string'),'Invalid design snapshot.');
      for(const p of f.panels)ok(Array.isArray(p.branches)&&p.branches.every(b=>b&&typeof b.id==='string'),'Invalid breaker snapshot.');
    }
    if(s.headsetPull!=null)ok(Number.isSafeInteger(s.headsetPull)&&num(s.headsetPull,0,2000),'Invalid intercom pull.');
    if(s.fieldbook==null)continue;
    ok(typeof s.fieldbook==='object'&&!Array.isArray(s.fieldbook),'Invalid field planning data.');
    for(const k of groups)if(s.fieldbook[k]!=null){
      list(s.fieldbook[k],k==='returns'?80:k==='lipsync'?10000:2000);
      for(const r of s.fieldbook[k])ok(text(r.name),'Name the field record.');
    }
    const used=new Set(),equipment=new Set();
    for(const r of records(s,'looms')){
      list(r.legs,250);
      ok(r.legs.length&&num(r.trunk,0.001,10000),'Enter a positive trunk length and select at least one cable.');
      const slots=new Set();
      for(const l of r.legs){
        ok(text(l.code)&&text(l.plugA)&&text(l.plugB)&&num(l.a,0,1000)&&num(l.b,0,1000)&&integer(l.slot,r.legs.length)&&!slots.has(l.slot),
          'Use distinct B positions, two connectors and nonnegative tail lengths.');
        ok(!used.has(l.id),'Cable '+l.id+' is already in a loom.');slots.add(l.slot);used.add(l.id);
      }
    }
    for(const r of records(s,'access')){
      list(r.steps,150);
      ok(typeof r.tip==='boolean','Select a case handling rule.');
      for(const v of r.steps)ok(text(v.name)&&kinds.includes(v.kind)&&[v.width,v.depth,v.height].every(x=>x===null||num(x,.1,100000)),
        'Use positive clearance measurements or leave them blank.');
    }
    for(const rack of records(s,'racks')){
      list(rack.items,200);
      ok(integer(rack.units,100),'Use 1 to 100 rack units.');
      const used=new Set();
      for(const r of rack.items){
        ok(text(r.name)&&integer(r.start)&&integer(r.size)&&r.start+r.size-1<=rack.units&&sides.includes(r.side)&&typeof r.device==='string',
          'Choose a device and a valid rack unit range.');
        if(r.device){
          ok(!equipment.has(r.device),'That patch device is already mounted.');equipment.add(r.device);
        }
        for(const face of ['Front','Rear'])if(r.side==='Both'||r.side===face)
          for(let u=r.start;u<r.start+r.size;u++){
            ok(!used.has(face+u),rack.name+' / '+face+' U'+u+' is occupied.');used.add(face+u);
          }
      }
    }
    for(const r of records(s,'outage'))ok(text(r.from,300)&&text(r.to,300)&&r.from!==r.to&&['Power','Signal'].includes(r.kind),
      'Connect two different feed or service nodes.');
    const guests=records(s,'returns');
    list(guests,80,r=>norm(r.name));
    for(const r of guests){
      list(r.heard,80,x=>x);
      ok(typeof r.room==='boolean'&&r.heard.every(id=>find(guests,id)),'The guest return references a missing source.');
    }
    for(const r of records(s,'comms')){
      ok(text(r.role)&&typeof r.headset==='boolean','Enter the station role.');
      list(r.rights,64,a=>text(a.channel)?norm(a.channel):'');
      for(const a of r.rights)ok([a.talk,a.listen,a.call].every(v=>typeof v==='boolean')&&(a.talk||a.listen||a.call),'Select a permission for each channel.');
    }
    for(const r of records(s,'lipsync'))ok(num(r.audio,0,86400000)&&num(r.video,0,86400000)&&
      typeof r.notes==='string'&&r.notes.length<=400&&text(r.at)&&Number.isFinite(Date.parse(r.at)),'Enter valid arrival readings in milliseconds.');
  }
}
function loomRows(s,loom,byId=new Map(Thermal.rows(s).map(r=>[r.id,r]))){
  return loom.legs.map((l,i)=>{
    const row=byId.get(l.id),needed=+(loom.trunk+l.a+l.b).toFixed(6);
    const problem=!row?'Missing cable':row.code!==l.code?'Re-patched cable':row.packed>0&&row.packed+1e-6<needed?'Short cable':'';
    return {...l,no:i+1,needed,row,problem};
  });
}
function swap(loom,legId,slot){
  const a=find(loom.legs,legId),b=loom.legs.find(l=>l.slot===slot);
  ok(a&&b,'Choose another destination slot.');
  [a.slot,b.slot]=[b.slot,a.slot];
}
function fit(dimensions,step,tip=false){
  const [a,b,h]=dimensions||[];
  if(![a,b,h].every(x=>Number.isFinite(x)&&x>0))return 'Measure case';
  // Each orientation is checked at a single opening. Turns require the full
  // rotation envelope. Crossing multiple stops may require reorientation.
  const variants=[[a,b,h],[b,a,h]];
  if(tip)variants.push([a,h,b],[h,a,b],[b,h,a],[h,b,a]);
  const fits=variants.find(([length,width,height])=>{
    const turn=step.kind==='Turn',diagonal=Math.hypot(width,length);
    return (!step.width||(turn?diagonal:width)<=step.width)&&(!step.height||height<=step.height)&&
      (step.kind==='Door'||!step.depth||(turn?diagonal:length)<=step.depth);
  });
  if(!fits)return step.kind==='Turn'?'Check turn envelope':'Blocked';
  if(!step.width||!step.height||(step.kind!=='Door'&&!step.depth))return 'Site check';
  return fits[2]!==h?'Tip required':'Fits';
}
function accessRows(s,limit){
  return boxes(s).slice(0,limit).map(box=>({box,routes:records(s,'access').map(route=>{
    const steps=route.steps.map(r=>({...r,result:fit(box.dimensions,r,route.tip)}));
    return {route,steps,clear:steps.length>0&&steps.every(r=>r.result==='Fits')};
  })}));
}
function rackRows(rack,face,devices){
  const out=[];
  for(let u=rack.units;u>0;u--){
    const item=rack.items.find(i=>(i.side===face||i.side==='Both')&&u>=i.start&&u<i.start+i.size);
    const device=devices.get(item?.device);
    out.push({u,item,device,first:item&&u===item.start+item.size-1});
  }
  return out;
}
function graph(s){
  const f=s.production?.field||{devices:[],panels:[],loads:[],services:[]};
  const nodes=new Map(),edges=[],byProduct=new Map();
  function node(id,name,kind='Device'){
    if(!nodes.has(id))nodes.set(id,{id,name:String(name||id),kind,cables:[]});
    return nodes.get(id);
  }
  function edge(from,to,kind,name){
    if(nodes.has(from)&&nodes.has(to)&&from!==to)edges.push({from,to,kind,name});
  }
  for(const d of f.devices){
    const n=node('d:'+d.id,d.name);
    if(!byProduct.has(d.key))byProduct.set(d.key,[]);
    byProduct.get(d.key).push(n.id);
  }
  for(const line of rawLines(s)){
    let source=line.fromId,target=line.toId;
    if(source==null&&target==null&&typeof line.fingerprint==='string'&&line.fingerprint.startsWith('[')){
      // Prior design snapshots stored endpoint IDs inside the route fingerprint.
      try{
        const keys=JSON.parse(line.fingerprint);
        if(Array.isArray(keys)&&keys.length===6&&text(keys[1])&&text(keys[2]))[source,target]=keys.slice(1,3);
      }catch{/* Free lines and custom fingerprints are independent endpoints. */}
    }
    const ends=['from','to'].map(k=>{
      const linked=k==='from'?source:target;
      // A free patch point has no persistent device ID. Scope its identity to
      // this end's device and port, so a re-patch suspends stale references
      // without disturbing a rack or dependency at the untouched end.
      const id=linked?'d:'+linked:'end:'+JSON.stringify([line.id,k,line[k]||'',line[k+'Port']||'']);
      const n=node(id,line[k]||line.id);
      n.cables.push(line.id+(line[k+'Port']?' / '+line[k+'Port']:''));
      return n;
    });
    if(!line.invalid&&source&&target){
      const power=['ac','pc','soc','true1'].includes(line.profile)||
        (!line.profile&&['Edison','powerCON','TRUE1','Socapex 19-pin'].includes(line.media));
      edge(ends[0].id,ends[1].id,power?'Power':'Signal',line.id);
    }
  }
  for(const service of f.services)node('service:'+service.id,service.name,'Service');
  for(const p of f.panels){
    node('panel:'+p.id,p.name,'Distro');
    for(const b of p.branches){
      node('branch:'+b.id,p.name+' / '+b.label,'Circuit');
      edge('panel:'+p.id,'branch:'+b.id,'Power',b.label);
    }
  }
  for(const p of f.panels)edge(p.parent?'branch:'+p.parent:'service:'+p.service,'panel:'+p.id,'Power',p.name);
  for(const a of f.loads){
    const match=byProduct.get(a.key)||[];
    // A product-level allocation cannot identify one of several identical fixtures.
    const target=match.length===1?match[0]:node('load:'+a.id,a.name+' × '+a.qty,'Load group').id;
    edge('branch:'+a.branch,target,'Power',a.name);
  }
  for(const e of records(s,'outage')){
    for(const id of [e.from,e.to])if(id.startsWith('custom:'))node(id,id.slice(7),'Manual');
    edge(e.from,e.to,e.kind,e.name);
  }
  return {nodes,edges};
}
function impact(model,source){
  const {nodes,edges}=model;
  if(!nodes.has(source))return [];
  const outgoing=new Map();
  for(const e of edges){
    if(!outgoing.has(e.from))outgoing.set(e.from,[]);
    outgoing.get(e.from).push(e);
  }
  const result=new Map([[source,{node:nodes.get(source),effect:'Offline',via:'Simulated outage'}]]),queue=[source];
  for(let i=0;i<queue.length;i++){
    const prev=result.get(queue[i]);
    for(const e of outgoing.get(queue[i])||[]){
      // A service lost its signal only. Its AC pass-through remains available.
      if(prev.effect==='Signal lost'&&e.kind==='Power')continue;
      const effect=e.kind==='Power'?'Power lost':'Signal lost',old=result.get(e.to);
      if(old&&(old.effect!=='Signal lost'||effect==='Signal lost'))continue;
      result.set(e.to,{node:nodes.get(e.to),effect,via:prev.node.name+' / '+e.name});
      queue.push(e.to);
    }
  }
  return [...result.values()];
}
function guest(rows,id,name){
  for(const r of rows)r.heard.push(id);
  rows.push({id,name,heard:rows.map(r=>r.id),room:true});
}
function headsetPull(db,s){
  const qty=records(s,'comms').filter(r=>r.headset).length,key='field:intercom-headset';
  if(qty&&!db.stock.some(p=>p.key===key))db.stock.push({key,name:'Intercom headset',category:'Audio',owned:null});
  const old=s.items.find(i=>i.key===key);
  Booking.setReservation(s,key,Math.max(0,(old?.qty||0)-(s.headsetPull||0))+qty,old?.ordered||0);
  s.headsetPull=qty;
}
function syncRow(r){
  const delta=+(r.audio-r.video).toFixed(3),ms=Math.abs(delta);
  return {delta,reading:delta<0?ms+' ms early':delta>0?ms+' ms late':'Aligned',
    correction:delta<0?'Delay audio by '+ms+' ms':delta>0?'Delay picture by '+ms+' ms':'No adjustment'};
}
function issues(db,s,page){
  const out=[],on=k=>!page||page===k;
  if(on('looms')&&records(s,'looms').length){
    const index=new Map(Thermal.rows(s).map(r=>[r.id,r]));
    for(const l of records(s,'looms'))for(const leg of loomRows(s,l,index))if(leg.problem)out.push(l.name+' / '+leg.id+' · '+leg.problem);
  }
  if(on('access')&&records(s,'access').length){
    const routes=records(s,'access');
    for(const box of boxes(s))if(!routes.some(r=>r.steps.length&&r.steps.every(st=>fit(box.dimensions,st,r.tip)==='Fits')))
      out.push(box.id+' · Verify venue access before dispatch.');
  }
  if(on('racks')||on('outage')){
    const racks=records(s,'racks'),deps=records(s,'outage');
    if(racks.length||deps.length){
      const {nodes}=graph(s);
      if(on('racks'))for(const rack of racks)for(const r of rack.items)if(r.device&&!nodes.has(r.device))out.push(rack.name+' / '+r.name+' · Patch device missing.');
      if(on('outage'))for(const e of deps)if(!nodes.has(e.from)||!nodes.has(e.to))out.push(e.name+' · Reconnect missing service dependency.');
    }
  }
  if(on('returns'))for(const r of records(s,'returns'))if(r.heard.includes(r.id))out.push(r.name+' · Own microphone in return.');
  if(on('comms')){
    for(const r of records(s,'comms'))if(!r.rights.length)out.push(r.name+' · Intercom has no assigned channels.');
    const need=records(s,'comms').filter(r=>r.headset).length;
    if(need>(s.items?.find(i=>i.key==='field:intercom-headset')?.qty||0))out.push('Intercom headset pull below station count.');
  }
  if(on('lipsync'))for(const r of new Map(records(s,'lipsync').map(r=>[norm(r.name),r])).values()){
    if(syncRow(r).delta!==0)out.push(r.name+' · Audio '+syncRow(r).reading+'. Retest after correction.');
  }
  return out;
}

// Print files contain static, escaped HTML with all dimensions in millimeters.
const box=(title,body,actions='')=>'<article><header><h3>'+esc(title)+'</h3><div class="row">'+actions+'</div></header>'+body+'</article>';
const btn=(k,title,i='',primary=false,disabled=false)=>'<button type="button" class="'+(primary?'primary':'small')+'" data-ft="'+k+'" data-i="'+esc(i)+'" '+(disabled?'disabled':'')+'>'+esc(title)+'</button>';
const hint=v=>'<p>'+esc(v)+'</p>';
const strong=v=>'<strong>'+esc(v)+'</strong>';
const warn=v=>'<strong class="ft-warn">'+esc(v)+'</strong>';
const field=(name,title,value='',attrs='required maxlength="160"')=>'<label>'+esc(title)+'<input name="'+name+'" value="'+esc(value)+'" '+attrs+'></label>';
const number=(name,title,value,min=0,max=100000,step='any',optional=false)=>field(name,title,value,
  'type="number" min="'+min+'" max="'+max+'" step="'+step+'" '+(optional?'':'required'));
const toggle=(name,title,checked)=>'<label class="ops-check"><input type="checkbox" name="'+name+'" '+(checked?'checked':'')+'>'+esc(title)+'</label>';
const options=(rows,current)=>rows.map(opt=>{
  const [v,t]=Array.isArray(opt)?opt:[opt,opt];
  return '<option value="'+esc(v)+'" '+(String(v)===String(current)?'selected':'')+'>'+esc(t)+'</option>';
}).join('');
const select=(name,title,rows,current)=>'<label>'+esc(title)+'<select name="'+name+'">'+options(rows,current)+'</select></label>';
const namesList=(id,values)=>'<datalist id="'+id+'">'+options([...new Set(values)].filter(Boolean))+'</datalist>';
const pair=(a,b)=>'<div class="ops-two">'+a+b+'</div>';
const table=(head,rows,empty='No records yet.')=>'<div class="ft-scroll"><table><thead><tr>'+head.map(v=>'<th>'+esc(v)+'</th>').join('')+
  '</tr></thead><tbody>'+(rows.length?rows.map(row=>'<tr>'+row.map(c=>'<td>'+c+'</td>').join('')+'</tr>').join(''):
    '<tr><td colspan="'+head.length+'">'+esc(empty)+'</td></tr>')+'</tbody></table></div>';
function documentFor(s,title,body){
  return '<!doctype html><html lang="en"><meta charset="utf-8"><title>'+esc(title)+'</title><style>'+
    '@page{margin:12mm}body{font:10pt system-ui;color:#192d46;margin:0}h1{font-size:16pt}h2,h3{break-after:avoid}table{width:100%;border-collapse:collapse}'+
    'td,th{padding:1.5mm;border:1px solid #a9bed2;text-align:left;overflow-wrap:anywhere}th{background:#eef4fa}tr,.card,svg{break-inside:avoid}'+
    '.ft-warn{color:#a43c00}.card{border:1px dashed #789;padding:4mm;margin:3mm;display:inline-block;vertical-align:top;width:76mm}'+
    '.ft-face{display:grid;grid-template-columns:1fr 1fr;gap:4mm}.ft-rack td{font-size:8pt;padding:.8mm}.ft-rack td:first-child{width:10mm}'+
    '.ft-wire{width:100%;max-height:150mm}.ft-pad{break-before:page}.ft-end{max-width:34mm}.ft-end svg{display:block;width:14mm}'+
    '</style><body><h1>'+esc(s.name)+' / '+esc(title)+'</h1>'+hint([s.venue,s.project,new Date().toLocaleString()].filter(Boolean).join(' · '))+body+'</body></html>';
}
function reference(raw,corrected=false){
  const p=Thermal.profile(raw),m=p.margin+2,length=100+m*2,cut=corrected?Thermal.cut({...p,length}):length;
  const h=p.width,mark=(x,w,y,z)=>'<path d="M'+(m+x)+' '+y+' V'+z+'" stroke-width="'+w+'" stroke="black"/>';
  return '<title>100 mm reference</title><style>@page{size:'+cut+'mm '+h+'mm;margin:0}body{margin:0}svg{display:block}</style>'+
    '<svg xmlns="http://www.w3.org/2000/svg" width="'+cut+'mm" height="'+h+'mm" viewBox="0 0 '+length+' '+h+'" preserveAspectRatio="none">'+
    '<path d="M'+m+' '+h/2+' h100" stroke-width=".2" stroke="black"/>'+
    Array.from({length:11},(_,i)=>mark(i*10,.2,h/2-(i===0||i===10?4:1),h/2+3)).join('')+
    '<text x="'+(m+50)+'" y="'+(h/2-1.5)+'" font-size="2.6" text-anchor="middle">100 mm / '+(corrected?'corrected':'standard')+'</text></svg>';
}
function loomDiagram(loom,rows,u){
  const size=v=>esc(u.fmt(v,'length'));
  const chunk=(legs,offset)=>{
    const h=78+legs.length*29,cy=h/2;
    const label=(x,y,s,anchor='start')=>'<text x="'+x+'" y="'+y+'" text-anchor="'+anchor+'" font-size="12" fill="#17354d">'+esc(s)+'</text>';
    const cap=(x,y)=>'<circle cx="'+x+'" cy="'+y+'" r="3" fill="#dc7931"/>';
    return '<svg class="ft-wire" viewBox="0 0 700 '+h+'" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Loom breakout drawing">'+
      label(12,19,'END A')+label(688,19,'END B','end')+
      '<rect x="273" y="'+(cy-15)+'" rx="5" width="154" height="30" fill="#174f76"/>'+
      '<text font-size="14" x="350" y="'+(cy+5)+'" text-anchor="middle" fill="white">'+size(loom.trunk)+' trunk</text>'+
      legs.map((l,i)=>{
        const y=46+i*29;
        // On paginated looms, order each page by its physical end A.
        const yb=46+(offset?i:legs.length===rows.length?l.slot-1:i)*29;
        return '<path d="M158 '+y+' H193 L273 '+cy+' M427 '+cy+' L507 '+yb+' H542" stroke="#315b7a" stroke-width="2" fill="none"/>'+
          cap(158,y)+cap(542,yb)+label(12,y+4,'A'+l.no+' / '+l.id.slice(0,14))+label(688,yb+4,'B'+l.slot+' / '+l.id.slice(0,14),'end')+
          '<text font-size="10" fill="#315b7a" x="164" y="'+(y-4)+'">'+size(l.a)+'</text><text font-size="10" fill="#315b7a" x="536" y="'+(yb-4)+'" text-anchor="end">'+size(l.b)+'</text>';
      }).join('')+'</svg>';
  };
  return Array.from({length:Math.ceil(rows.length/16)},(_,i)=>chunk(rows.slice(i*16,i*16+16),i*16)).join('');
}
function loomDocument(s,loom,u){
  const rows=loomRows(s,loom),fmt=v=>u.fmt(v,'length');
  return documentFor(s,loom.name,loomDiagram(loom,rows,u)+hint('Use the dimensions below. Labels follow the current cable IDs and patch revision.')+
    table(['Cable','End A','Tail / connector','End B','Tail / connector','Total'],
      rows.map(l=>[strong(l.id),esc('A'+l.no+' · '+l.row.from),esc(fmt(l.a)+' / '+l.plugA),esc('B'+l.slot+' · '+l.row.to),esc(fmt(l.b)+' / '+l.plugB),esc(fmt(l.needed))]))+
      '<h2>Branch labels</h2>'+rows.flatMap(l=>['A','B'].map(side=>'<div class="card"><div class="ft-end">'+root.TSAVCrewQR.svg(l.row['qr'+side])+'</div>'+
        strong(l.id+' · '+side+(side==='A'?l.no:l.slot))+hint(l.row[side==='A'?'from':'to'])+esc(l['plug'+side])+'</div>')).join(''));
}
function elevations(rack,nodes){
  return '<div class="ft-face">'+['Front','Rear'].map(face=>'<div class="ft-rack">'+
    table(['U',face],rackRows(rack,face,nodes).map(({u,item,device,first})=>[esc(u),
      !item?'—':(first?strong(item.name):esc(item.name))+
        (first&&item.device?(device?hint([device.name,device.id,...device.cables].join(' · ')):warn('Missing device')):'')]))+'</div>').join('')+'</div>';
}
function roleCards(stations){
  return stations.map(r=>'<div class="card">'+strong(r.name)+hint(r.role+(r.headset?' · Headset':''))+
    table(['Channel','Talk','Listen','Call'],r.rights.map(a=>[esc(a.channel),a.talk?'Yes':'–',a.listen?'Yes':'–',a.call?'Yes':'–']))+'</div>').join('');
}
function render(ctx,work,page){
  const {db,show:s,uid}=ctx;
  const title=names[page];
  work.innerHTML='<section class="ft"></section>';
  const pane=work.firstElementChild;
  if(!s){pane.innerHTML=box(title,hint('Select or create a show to start.'));return}
  const rootUI=ctx.ui.fieldtools??={};
  const ui=rootUI[page]??={};
  if(ui.show!==s.id)Object.assign(ui,{show:s.id,active:'',off:'',sample:'',query:''});
  const next=()=>render(ctx,work,page);
  const listOf=k=>records(s,k),all=page==='printers'?(db.tapeProfiles||[]):listOf(page);
  const selected=find(all,ui.active)||(page==='printers'&&find(all,s.fleet?.printer?.id))||all[0],u=Units.forScene(null,s.production?.imperial!==false);
  const $=q=>pane.querySelector(q);
  const value=(n,k='length')=>u.to(n,k,5),input=(n,k='length')=>u.from(+n,k,6);
  const fail=err=>{const out=$('output');if(out)out.textContent=err.message;ctx.toast(err.message)};
  const act={},toggles={};
  const saveFile=(name,doc)=>ctx.download(name+'.html',new Blob([doc],{type:'text/html'}));
  const print=(file,body,heading=title)=>saveFile(file,documentFor(s,heading,body));
  function show(note,buttons,body){
    const alerts=issues(db,s,page);
    pane.innerHTML='<header><div><h2>'+esc(title)+'</h2>'+hint(note)+'</div><div class="row">'+buttons+'</div></header>'+
      '<output role="alert"></output>'+(alerts.length?'<details class="ops-note"><summary>'+alerts.length+' checks need attention</summary>'+
      alerts.slice(0,100).map(hint).join('')+'</details>':'')+body;
  }
  function mutate(change,message){
    ok(ctx.db===db&&ctx.show===s,'The booking changed. Reopen this editor.');
    const t={...s,fieldbook:structuredClone(s.fieldbook||{}),fleet:{...s.fleet},items:s.items.map(i=>({...i}))};
    const copy={shows:[t],tapeProfiles:[...(db.tapeProfiles||[])],stock:db.stock.slice()};
    const rows=page==='printers'?copy.tapeProfiles:(t.fieldbook[page]??=[]);
    change(rows,t,copy);
    validate(copy);
    if(page==='comms')headsetPull(copy,t);
    s.fieldbook=t.fieldbook;
    if(page==='comms'){db.stock=copy.stock;s.items=t.items;s.headsetPull=t.headsetPull}
    if(page==='printers'){db.tapeProfiles=copy.tapeProfiles;s.fleet=t.fleet}
    document.getElementById('modal')?.close();
    ctx.save(message||title+' saved.');
  }
  function edit(label,body,fn,action='Save'){
    return ctx.openDialog(label,body,action,v=>mutate((rows,t,copy)=>fn(v,rows,t,copy)));
  }
  function remove(task,label){
    ctx.confirmAction('Remove '+label+'?', 'This removes the selected record from '+title+'.',()=>{
      try{mutate(task,'Removed '+label+'.')}catch(e){fail(e)}
    },'Remove');
  }
  function set(rows,data){
    const i=rows.findIndex(r=>r.id===data.id);
    if(i<0)rows.push(data);else rows[i]=data;
  }
  function chooser(label){
    return all.length?'<div class="ft-choose">'+select('active',label,all.map(r=>[r.id,r.name]),selected.id)+
      btn('edit','Edit',selected.id)+btn('remove','Remove',selected.id)+'</div>':'';
  }
  const controls=r=>'<div class="row">'+btn('edit','Edit',r.id)+btn('remove','Remove',r.id)+'</div>';
  act.remove=id=>remove(rows=>{rows.splice(rows.findIndex(r=>r.id===id),1);
    if(page==='returns')for(const r of rows)r.heard=r.heard.filter(g=>g!==id);
  },find(all,id)?.name||'record');
  pane.onclick=ev=>{
    const b=ev.target.closest('[data-ft]');if(!b||b.disabled)return;
    try{act[b.dataset.ft]?.(b.dataset.i,b)}catch(err){fail(err)}
  };
  pane.onchange=ev=>{
    const el=ev.target;
    try{
      if(el.name==='active'){ui.active=el.value;next()}
      else toggles[el.name]?.(el);
    }catch(err){next();ctx.toast(err.message)}
  };
  if(page==='looms'){
    const raw=rawLines(s),lookup=new Map(raw.map(r=>[r.id,r]));
    const lines=Thermal.rows(s),byId=new Map(lines.map(r=>[r.id,r]));
    const taken=new Set(all.flatMap(m=>m.legs.map(l=>l.id)));
    const bundles=new Map();
    for(const r of raw)if(r.parent&&!taken.has(r.id)){
      if(!bundles.has(r.parent))bundles.set(r.parent,[]);
      bundles.get(r.parent).push(r.id);
    }
    const unit=u.suffix('length'),legs=selected?loomRows(s,selected,byId):[];
    const blocked=legs.some(l=>l.problem);
    show('Set the common trunk and individual tails. End B positions can be swapped without renumbering cables.',
      btn('edit','New loom','',true)+btn('lines','Cable labels'),
      chooser('Loom')+(selected?
        box(selected.name+' · '+u.fmt(selected.trunk,'length')+' trunk',loomDiagram(selected,legs,u)+
          table(['Cable','A tail / connector','B tail / connector','Total / stock',''],legs.map(l=>[
            strong(l.id)+(l.problem?hint(l.problem):''),esc('A'+l.no+' · '+u.fmt(l.a,'length')+' · '+l.plugA)+hint(l.row?.from),
            esc('B'+l.slot+' · '+u.fmt(l.b,'length')+' · '+l.plugB)+hint(l.row?.to),
            esc(u.fmt(l.needed,'length')+' / '+(l.row?.packed?u.fmt(l.row.packed,'length'):'Unverified')),
            btn('tail','Edit tails',l.id)
          ]))+(blocked?hint('Resolve short or changed lines before printing. Edit the loom to confirm the new patch.'):''),
          btn('card','Bench card','',false,blocked)+btn('labels','Branch labels','',false,blocked)+btn('csv','CSV')):
        box('Assemble a loom',hint('Start with a saved cable bundle or add individual lines using Cable labels.'))));
    act.lines=()=>ctx.go('labels');
    act.edit=id=>{
      const old=find(all,id);
      ok(lines.length,'Add a cable or refresh the saved design first.');
      const allowed=lines.filter(l=>!taken.has(l.id)||old?.legs.some(x=>x.id===l.id));
      const sample=[...bundles.keys()][0];
      const form=edit(old?'Edit loom':'New loom',
        field('name','Loom name',old?.name||sample||'')+
        pair(number('trunk','Trunk · '+unit,value(old?.trunk??5),.001),number('tail','New tails · '+unit,value(.5)))+
        (bundles.size?select('bundle','Fill from bundle',[['','Manual cable selection'],...[...bundles].map(([name,ids])=>[name,name+' · '+ids.length+' lines'])],old?'':sample):'')+
        '<label>Cable IDs · one per line or comma separated<textarea name="ids" rows="4" required>'+esc((old?.legs.map(r=>r.id)||bundles.get(sample)||[]).join(', '))+'</textarea></label>'+
        '<p>Retained IDs keep their tail settings. Saving confirms the current patch for each selected end.</p>'+
        '<input name="filter" type="search" placeholder="Find a cable or port" aria-label="Search available cables"><div class="ft-picks"></div>',
      (v,rows)=>{
        const ids=v.ids.split(/[,\n]/).map(x=>x.trim()).filter(Boolean);
        const oldMap=new Map((old?.legs||[]).map(r=>[r.id,r]));
        ok(ids.length<=250,'Use at most 250 lines per loom.');
        const legs=ids.map(id=>{
          const r=byId.get(id)||Thermal.resolve(lines,id).line,src=lookup.get(r.id),prior=oldMap.get(r.id);
          return {a:input(v.tail),b:input(v.tail),plugA:src.fromType||r.media||r.signal||'Verify',
            plugB:src.toType||r.media||r.signal||'Verify',slot:Infinity,...prior,id:r.id,code:r.code};
        });
        const order=[...legs].sort((a,b)=>a.slot-b.slot);
        order.forEach((r,i)=>r.slot=i+1);
        ui.active=id||uid();
        set(rows,{id:ui.active,name:v.name.trim(),trunk:input(v.trunk),legs});
      });
      const el=form.elements,area=form.querySelector('.ft-picks');
      const refresh=()=>{
        const q=el.filter.value.toLowerCase();
        area.innerHTML=allowed.filter(r=>[r.id,r.from,r.to].join(' ').toLowerCase().includes(q)).slice(0,75).map(r=>
          '<button type="button" data-pick="'+esc(r.id)+'">'+esc(r.id+' / '+r.from+' → '+r.to)+'</button>').join('');
      };
      area.onclick=ev=>{
        const id=ev.target.dataset.pick;
        if(!id)return;
        const ids=new Set(el.ids.value.split(/[,\n]/).map(v=>v.trim()).filter(Boolean));
        if(ids.has(id))ids.delete(id);else ids.add(id);
        el.ids.value=[...ids].join(', ');
      };
      el.filter.oninput=refresh;
      if(el.bundle)el.bundle.onchange=()=>{if(el.bundle.value)el.ids.value=bundles.get(el.bundle.value).join(', ')};
      refresh();
    };
    act.tail=id=>{
      const l=find(selected.legs,id);
      edit('Tail settings / '+id,pair(number('a','A length · '+unit,value(l.a)),number('b','B length · '+unit,value(l.b)))+
        pair(field('plugA','A connector and orientation',l.plugA),field('plugB','B connector and orientation',l.plugB))+
        select('slot','Destination position',selected.legs.slice().sort((a,b)=>a.slot-b.slot).map(t=>[t.slot,'B'+t.slot+' · '+t.id]),l.slot)+
        hint('Changing the position exchanges the two B slots. Each cable keeps its patch and connector.'),
      (v,rows)=>{
        const dest=find(rows,selected.id);
        Object.assign(find(dest.legs,id),{a:input(v.a),b:input(v.b),plugA:v.plugA.trim(),plugB:v.plugB.trim()});
        swap(dest,id,+v.slot);
      });
    };
    act.card=()=>saveFile('Loom-card',loomDocument(s,selected,u));
    act.labels=()=>saveFile('Loom-labels',Thermal.print(s,legs.map(l=>({...l.row,
      from:'A'+l.no+' · '+l.row.from+' / '+l.plugA,to:'B'+l.slot+' · '+l.row.to+' / '+l.plugB})),s.fleet?.printer));
    act.csv=()=>ctx.csv('Loom-assembly.csv',[['Loom','Trunk m','Cable','A slot','A length m','A connector','A endpoint','B slot','B length m','B connector','B endpoint','Total m','Check'],
      ...legs.map(l=>[selected.name,selected.trunk,l.id,l.no,l.a,l.plugA,l.row?.from,l.slot,l.b,l.plugB,l.row?.to,l.needed,l.problem])]);
    return;
  }
  if(page==='printers'){
    const active=Thermal.profile(s.fleet?.printer),samples=Thermal.rows(s);
    const p=selected||active;
    const sample=find(samples,ui.sample)||samples[0];
    const label=p=>p.device+' / '+p.width+' × '+p.length+' mm';
    const standard=(active.measured??100);
    show('Profiles belong to the warehouse. Applying one copies its settings to the selected booking. Use actual size with no browser headers or added margins.',
      btn('edit','New profile','',true)+btn('lines','Cable labels'),
      box('Current booking',hint(active.device?label(active)+' · Feed ×'+(100/standard).toFixed(4):'Standard feed · '+active.width+' × '+active.length+' mm'),
        btn('reset','Use standard feed'))+
      box('Printer and tape',table(['Printer / tape','Inset','100 mm measured','Adjusted cut',''],all.map(r=>[
        btn('pick',label(r),r.id,r===selected),esc(r.margin+' mm'),esc(r.measured+' mm'),esc(Thermal.cut(r)+' mm'),
        '<div class="row">'+btn('apply','Apply',r.id)+btn('edit','Edit',r.id)+btn('remove','Remove',r.id)+'</div>'
      ]),'Add a profile for each printer and tape size. Start with 100 mm as the measurement.'))+
      box(selected?label(selected):'Reference strip',
        hint('1. Print the standard strip. Measure between the centers of the two long marks. Edit the profile with the measured distance.')+
        hint('2. Print the corrected strip and confirm it measures 100 mm. Choose the indicated page size in the driver.')+
        hint('3. Apply the profile, export a sample pair and scan both ends before printing a batch. This check leaves line-test status unchanged.')+
        (sample?select('sample','Sample cable',samples.slice(0,500).map(r=>[r.id,r.id+' · '+r.from]),sample.id)+
          '<div class="ft-proof">'+Thermal.label(s,sample,'A',p)+Thermal.label(s,sample,'B',p)+'</div>'+
          '<form class="ft-verify">'+pair(field('a','Scan end A'),field('b','Scan end B'))+
          '<button>Verify pair</button><strong aria-live="polite"></strong></form>':hint('Add a cable to verify the printed codes.')),
        btn('strip','Standard strip')+btn('recheck','Corrected strip')+btn('sample','Sample labels','',false,!sample)));
    act.pick=id=>{ui.active=id;next()};
    act.lines=()=>ctx.go('labels');
    act.edit=id=>{
      const old=find(all,id),r=old||active;
      edit(old?'Edit calibration':'New calibration',field('device','Printer / model',old?.device||'')+
        pair(number('width','Tape width · mm',r.width,12,110),number('length','Nominal cut · mm',r.length,40,300))+
        pair(number('margin','Printable inset · mm',r.margin,0,10),number('measured','Measured standard · mm',old?.measured??100,80,120))+
        hint('Print the uncorrected strip first. Label text and QR must fit within the printable inset.'),
      (v,rows)=>{
        const profile=Thermal.profile({device:v.device.trim(),width:+v.width,length:+v.length,margin:+v.margin,measured:+v.measured,id:id||uid()});
        ui.active=profile.id;set(rows,profile);
      });
    };
    act.apply=id=>mutate((rows,t)=>{ui.active=id;t.fleet.printer={...find(rows,id),copies:active.copies}},'Calibration applied to cable labels.');
    act.reset=()=>mutate((rows,t)=>{const {width,length,copies,margin}=active;t.fleet.printer={width,length,copies,margin}});
    act.strip=()=>saveFile('Printer-standard',reference(p));
    act.recheck=()=>saveFile('Printer-proof',reference(p,true));
    act.sample=()=>saveFile('Printer-labels',Thermal.print(s,[sample],{...p,copies:1}));
    toggles.sample=el=>{ui.sample=el.value;next()};
    if(sample){
      const form=$('.ft-verify');
      form.onsubmit=ev=>{
        ev.preventDefault();
        const msg=form.querySelector('strong');
        const a=form.elements.a.value.trim().toUpperCase(),b=form.elements.b.value.trim().toUpperCase();
        msg.textContent=a===sample.qrA&&b===sample.qrB?'Both ends match '+sample.id+'.':'Check the cable, orientation and printed QR size.';
      };
      form.onkeydown=ev=>{if(ev.key==='Enter'&&ev.target===form.elements.a){ev.preventDefault();form.elements.b.focus()}};
    }
    return;
  }
  if(page==='access'){
    const unit=u.suffix('size'),fitCount=boxes(s).length,fits=accessRows(s,250);
    const size=n=>n?u.fmt(n,'size',2):'Unmeasured';
    const entry=(v)=>v===''?null:input(v,'size');
    const report=()=>[['Case','Description','Route','Handling','Step','Type','Width cm','Depth cm','Height cm','Check'],
      ...accessRows(s).flatMap(({box,routes})=>routes.flatMap(({route,steps})=>steps.map(r=>[
        box.id,box.name,route.name,route.tip?'Tip allowed':'Upright',r.name,r.kind,r.width,r.depth,r.height,r.result])))];
    const routeTable=(results)=>table(['Case','Outside dimensions',...all.map(r=>r.name)],results.map(({box,routes})=>[
      strong(box.id)+hint(box.name),esc(box.dimensions.map(size).join(' × ')),
      ...routes.map(({steps,clear})=>clear?strong('Fits'):steps.length?
        steps.filter(r=>r.result!=='Fits').map(r=>hint(r.name+' · '+r.result)).join(''):warn('Add steps'))
    ]),'No cases. Link a design or add cases to a truck.');
    show('Check each opening from truck to room using clear dimensions. Turns assume a complete rotation within a rectangle. Confirm tipping, handling space and elevator capacity on site.',
      btn('edit','New route','',true)+btn('truck','Truck cases')+btn('csv','Route CSV','',false,!fits.length||!all.length)+btn('print','Print report','',false,!fits.length||!all.length),
      chooser('Access route')+
      (selected?box(selected.name+(selected.tip?' · Tipping permitted':' · Upright only'),
        table(['Step','Type','Width','Depth','Height',''],selected.steps.map((r,i)=>[strong((i+1)+' · '+r.name),esc(r.kind),esc(size(r.width)),r.kind==='Door'?'—':esc(size(r.depth)),esc(size(r.height)),
          '<div class="row">'+btn('step','Edit',r.id)+btn('up','Earlier',r.id,false,!i)+btn('drop','Remove',r.id)+'</div>']),
        'Add a door, turn or elevator. Leave unknown measurements blank.'),btn('step','Add step')):'')+
      box('Case comparison',routeTable(fits)+(fitCount>250?hint('Showing the first 250 cases. Export the full report for every case.'):'')+
        hint('One clear route is enough. A turn-envelope warning calls for an on-site path check. Measurements exclude crew and safety clearance.')));
    act.truck=()=>ctx.go('fleet');
    act.csv=()=>ctx.csv('Case-access.csv',report());
    act.print=()=>print('Case-access',hint('Check handling clearance, turn space, load limits and elevator capacity in person.')+routeTable(accessRows(s)));
    act.edit=id=>{
      const r=find(all,id);
      edit(r?'Edit route':'New route',field('name','Truck-to-room route',r?.name||'')+toggle('tip','Tipping is permitted on this route',r?.tip),
      (v,rows)=>{ui.active=id||uid();set(rows,{id:ui.active,name:v.name.trim(),tip:!!v.tip,steps:r?.steps||[]})});
    };
    act.step=id=>{
      const r=find(selected.steps,id);
      const measure=k=>r?.[k]?value(r[k],'size'):'';
      edit(r?'Edit clearance':'Add clearance',
        pair(field('name','Landmark',r?.name||''),select('kind','Opening',kinds,r?.kind))+
        pair(number('width','Clear width · '+unit,measure('width'),.01,100000,'any',true),
          number('height','Clear height · '+unit,measure('height'),.01,100000,'any',true))+
        number('depth','Depth for turn or elevator · '+unit,measure('depth'),.01,100000,'any',true)+
        hint('Use the tightest dimensions. Model elevator doors separately from the car.'),
      (v,rows)=>set(find(rows,selected.id).steps,{id:id||uid(),name:v.name.trim(),kind:v.kind,width:entry(v.width),
        height:entry(v.height),depth:v.kind==='Door'?null:entry(v.depth)}));
    };
    act.up=id=>mutate(rows=>{
      const steps=find(rows,selected.id).steps,i=steps.findIndex(t=>t.id===id);
      if(i>0)[steps[i-1],steps[i]]=[steps[i],steps[i-1]];
    });
    act.drop=id=>remove(rows=>{
      const route=find(rows,selected.id);route.steps=route.steps.filter(r=>r.id!==id);
    },find(selected.steps,id).name);
    return;
  }
  if(page==='racks'){
    const {nodes}=graph(s);
    const devices=[...nodes.values()].filter(n=>n.kind==='Device').sort((a,b)=>a.name.localeCompare(b.name));
    const slots=selected?.items.slice().sort((a,b)=>b.start-a.start)||[];
    const range=r=>'U'+r.start+(r.size>1?'–'+(r.start+r.size-1):'');
    show('Mount a patched device or add a drawer or blank. U1 is at the bottom. Reserve both sides for full-depth equipment.',
      btn('edit','New rack','',true)+btn('trace','Cable trace')+btn('csv','CSV','',false,!all.length)+btn('print','Print rack','',false,!selected),
      chooser('Rack')+(selected?
        box(selected.name+' · '+selected.units+'U',table(['Position','Device','Face','Cable IDs and ports',''],slots.map(r=>{
          const d=nodes.get(r.device);
          return [strong(range(r)),esc(r.name)+(r.device?(d?hint(d.name+' / '+r.device):warn('Missing device')):''),esc(r.side),
            esc(d?.cables.join(' · ')),btn('unit','Edit / move',r.id)+btn('drop','Remove',r.id)];
        }),'Choose Add device to mount equipment, a drawer or a blank panel.'),btn('unit','Add device'))+
        box('Front and rear',elevations(selected,nodes)):box('Rack plan',hint('Add a rack and choose its height in U.'))));
    act.trace=()=>ctx.go('trace');
    act.csv=()=>ctx.csv('Rack-elevations.csv',[['Rack','Rack U','Face','Start U','Height U','Device','Patch ID','Cable IDs and ports'],
      ...all.flatMap(r=>r.items.map(i=>[r.name,r.units,i.side,i.start,i.size,i.name,i.device,nodes.get(i.device)?.cables.join(' · ')]))]);
    act.print=()=>print('Rack-elevations',elevations(selected,nodes),selected.name+' · '+selected.units+'U');
    act.edit=id=>{
      const r=find(all,id);
      edit(r?'Edit rack':'New rack',pair(field('name','Rack name',r?.name||''),number('units','Capacity · U',r?.units||12,1,100,1)),
        (v,rows)=>{ui.active=id||uid();set(rows,{id:ui.active,name:v.name.trim(),units:+v.units,items:r?.items||[]})});
    };
    act.unit=id=>{
      const r=find(selected.items,id);
      const form=edit(r?'Edit rack device':'Mount device',
        select('device','Patch device',[['','Unlinked equipment, drawer or blank'],...devices.map(d=>[d.id,d.name+' · '+d.id])],r?.device)+
        field('name','Device or panel label',r?.name||'')+
        pair(number('start','Bottom U',r?.start||1,1,selected.units,1),number('size','Height · U',r?.size||1,1,selected.units,1))+
        select('side','Reserve',sides,r?.side)+hint('Single-face mounting assumes sufficient rear clearance. Confirm device depth manually.'),
      (v,rows)=>set(find(rows,selected.id).items,{id:id||uid(),device:v.device,name:v.name.trim(),side:v.side,start:+v.start,size:+v.size}));
      form.elements.device.onchange=()=>{const dev=nodes.get(form.elements.device.value);if(dev)form.elements.name.value=dev.name};
    };
    act.drop=id=>remove(rows=>{const r=find(rows,selected.id);r.items=r.items.filter(t=>t.id!==id)},find(selected.items,id).name);
    return;
  }
  if(page==='outage'){
    const model=graph(s),{nodes,edges}=model;
    if(!nodes.has(ui.off))ui.off='';
    const sort={Service:1,Distro:2,Circuit:3,Manual:4,'Load group':5,Device:6};
    const options=[...nodes.values()].sort((a,b)=>sort[a.kind]-sort[b.kind]||a.name.localeCompare(b.name))
      .map(n=>[n.id,n.kind+' · '+n.name+' / '+n.id]);
    const name=id=>nodes.get(id)?.name||'Unavailable · '+id;
    const outage=impact(model,ui.off);
    const detail=table(['Equipment or service','Impact','Dependency'],outage.map(({node,effect,via})=>[
      strong(node.name)+hint(node.id),warn(effect),esc(via)]),'Choose a source above to simulate a loss.');
    show('Offline scenario. Loaded from saved services, breaker assignments and directed device cables. Model unpatched links explicitly. This preview assumes each dependency is required and ignores failover.',
      btn('edit','Add dependency','',true)+btn('net','Network')+btn('csv','Scenario CSV','',false,!ui.off)+btn('print','Print scenario','',false,!ui.off),
      box('Simulate one outage',select('off','Unavailable source',[['','All sources restored'],...options],ui.off)+hint(
        'Grouped assignments do not identify individual units. Unlinked cable ends are listed separately. Confirm cable direction before relying on a result.')+detail,
        btn('restore','Restore source','',false,!ui.off))+
      box('Additional dependencies',table(['Description','From','To','Service',''],all.map(e=>[
        strong(e.name),esc(name(e.from)),esc(name(e.to)),esc(e.kind),controls(e)
      ]),'Example · Add a signal dependency from the LED processor to the wall.'))+
      box('Mapped links · '+edges.length,table(['From','To','Service','Reference'],edges.slice(0,200).map(e=>[
        esc(name(e.from)),esc(name(e.to)),esc(e.kind),esc(e.name)
      ]),'Link a saved design or add a dependency above.')+(edges.length>200?hint('Showing the first 200 mapped links.') :'')));
    toggles.off=el=>{ui.off=el.value;next()};
    act.restore=()=>{ui.off='';next()};
    act.net=()=>ctx.go('network');
    act.csv=()=>ctx.csv('Power-scenario.csv',[['Source','Affected','ID','Impact','Via'],...outage.map(r=>[name(ui.off),r.node.name,r.node.id,r.effect,r.via])]);
    act.print=()=>print('Power-scenario',hint('Offline estimate with every link required. No failover assumed.')+detail,name(ui.off)+' unavailable');
    act.edit=id=>{
      const r=find(all,id);
      const end=(k,label)=>select(k,label,[['','Enter a new endpoint'],...options],r?.[k])+
        field(k+'Text','New name','','maxlength="160"');
      edit(r?'Edit dependency':'Add dependency',pair(field('name','Label',r?.name||''),select('kind','Service',['Signal','Power'],r?.kind))+
        pair(end('from','From / provider'),end('to','To / dependent'))+
        hint('Choose an existing device to preserve its patch identity. Identically named manual endpoints share a node.'),
      (v,rows)=>{
        const endpoint=k=>{
          if(v[k])return v[k];
          const t=v[k+'Text'].trim();ok(t,'Enter both names or choose existing endpoints.');
          return 'custom:'+t;
        };
        set(rows,{id:id||uid(),name:v.name.trim(),kind:v.kind,from:endpoint('from'),to:endpoint('to')});
      });
    };
    return;
  }
  const roster=(s.roster||[]).map(m=>m.name);
  if(page==='returns'){
    const sources=[{id:'',name:'Room mix'},...all];
    const has=(r,id)=>id?r.heard.includes(id):r.room;
    const heading=['To guest ↓ / Source →',...sources.map(g=>g.name)];
    const matrix=editable=>table([...heading,...(editable?['']:[])],all.map(r=>[strong(r.name),...sources.map(g=>{
      const checked=has(r,g.id),own=r.id===g.id;
      const state=checked?(own?warn('Own mic'):'On'):'Off';
      return editable?'<label class="ft-check'+(own?' ft-self':'')+'"><input type="checkbox" name="feed" data-target="'+esc(r.id)+'" data-from="'+esc(g.id)+
        '" aria-label="'+esc(g.name+' into '+r.name)+'" '+(checked?'checked':'')+'>'+state+'</label>':state;
    }),...(editable?[controls(r)]:[])]),'Add remote guests to build the return matrix.');
    show('Each row is a guest’s earpiece. Start with a room bus that excludes all guest microphones. New guests hear the room and each other. Confirm console routing separately.',
      btn('edit','Add guest','',true)+btn('clear','Remove own mics','',false,!all.some(r=>r.heard.includes(r.id)))+
      btn('csv','CSV','',false,!all.length)+btn('print','Print grid','',false,!all.length),
      box('Guest returns',matrix(true)));
    act.edit=id=>{
      const r=find(all,id);
      edit(r?'Rename guest':'Add remote guest',
        field('name','Guest or remote site',r?.name||'','required maxlength="160" list="ft-crew"')+namesList('ft-crew',roster),
        (v,rows)=>{if(r)find(rows,id).name=v.name.trim();else guest(rows,uid(),v.name.trim())});
    };
    toggles.feed=el=>mutate(rows=>{
      const r=find(rows,el.dataset.target),source=el.dataset.from;
      if(!source)r.room=el.checked;
      else if(el.checked)r.heard.push(source);
      else r.heard=r.heard.filter(t=>t!==source);
    });
    act.clear=()=>mutate(rows=>{for(const r of rows)r.heard=r.heard.filter(id=>id!==r.id)});
    act.print=()=>print('Audio-returns',hint('Room mix excludes all remote guest microphones.')+matrix(false));
    act.csv=()=>ctx.csv('Audio-returns.csv',[heading,...all.map(r=>[r.name,...sources.map(g=>has(r,g.id)?g.id===r.id?'Own mic':'On':'Off')])]);
    return;
  }
  if(page==='comms'){
    const count=all.filter(r=>r.headset).length;
    const channels=[...new Map(['Production',...all.flatMap(r=>r.rights.map(a=>a.channel))].map(t=>[norm(t),t])).values()];
    const permissions=['talk','listen','call'];
    const channelList=(r,k)=>r.rights.filter(a=>a[k]).map(a=>a.channel).join(', ');
    show('Assign channels per station and role. A headset reservation is added to the show pull for each checked station. Set warehouse stock in Inventory.',
      btn('edit','Add station','',true)+btn('pull','Inventory')+btn('csv','CSV','',false,!all.length)+btn('cards','Print beltpack cards','',false,!all.length),
      box(all.length+' stations · '+count+' headsets',table(['Station','Role','Talk','Listen','Call','Headset',''],
        all.map(r=>[strong(r.name),esc(r.role),...permissions.map(k=>esc(channelList(r,k)||'—')),r.headset?'Yes':'No',
          controls(r)+btn('copy','Copy role',r.id)]),'Add a crew member or station to assign permissions.')));
    act.pull=()=>ctx.go('inventory');
    act.cards=()=>print('Intercom-cards',roleCards(all));
    act.csv=()=>ctx.csv('Intercom.csv',[['Station','Role','Talk','Listen','Call','Headset'],...all.map(r=>[r.name,r.role,...permissions.map(k=>channelList(r,k)),r.headset?1:0])]);
    act.copy=id=>act.edit('',find(all,id));
    act.edit=(id,template)=>{
      // The click dispatcher also supplies the button. Only use records as templates.
      const original=find(all,id),r=original||(template?.rights?template:null);
      const rows=[...channels,''].map((channel,i)=>{
        const a=r?r.rights.find(t=>norm(t.channel)===norm(channel)):i===0?{talk:true,listen:true,call:true}:null;
        return [channel?esc(channel):field('channel','New channel','','maxlength="140"'),...permissions.map(k=>'<input type="checkbox" name="'+k+i+
          '" aria-label="'+esc((channel||'New channel')+' '+k)+'" '+(a?.[k]?'checked':'')+'>')];
      });
      const form=edit(original?'Edit station':'New station',pair(field('name','Station / crew',original?.name||'','required maxlength="160" list="ft-crew"'),
        field('role','Role',r?.role||''))+namesList('ft-crew',roster)+toggle('headset','Reserve one headset',r?.headset!==false)+
        hint('Unchecked channels stay off the card. Enter a private channel and choose permissions to add it.')+
        table(['Channel','Talk','Listen','Call'],rows),
      (v,stations)=>{
        const rights=[];
        [...channels,v.channel.trim()].forEach((channel,i)=>{
          const entry={channel};
          for(const k of permissions)entry[k]=!!v[k+i];
          if(permissions.some(k=>entry[k])){
            ok(channel,'Name the new channel or clear its permissions.');rights.push(entry);
          }else if(i===channels.length)ok(!channel,'Assign at least one permission to the new channel.');
        });
        set(stations,{id:id||uid(),name:v.name.trim(),role:v.role.trim(),headset:!!v.headset,rights});
      });
      form.elements.name.onchange=()=>{
        const person=(s.roster||[]).find(t=>t.name===form.elements.name.value);
        if(person?.role&&!form.elements.role.value)form.elements.role.value=person.role;
      };
    };
    return;
  }
  if(page==='lipsync'){
    const recent=new Map(all.map(r=>[norm(r.name),r.id])),head=['Destination','Captured','Picture ms','Audio ms','Audio timing','Recommended change','Notes'];
    const rows=[...all].reverse(),cells=r=>{
      const result=syncRow(r);
      return [r.name,new Date(r.at).toLocaleString(),r.video,r.audio,result.reading,result.correction,r.notes];
    };
    const grid=(subset,editable)=>table([...head,...(editable?['']:[])],subset.map(r=>[...cells(r).map(esc),...(editable?[btn('retest','Retest',r.id)]:[])]),
      'Record a flash and click from the same reference to compare arrival times.');
    show('Use a common time origin and enter measured arrivals. Corrections are relative to the current settings. Adjust downstream equipment separately and retest each destination.',
      btn('reading','Log measurement','',true)+btn('csv','Readings CSV','',false,!all.length)+btn('print','Print worksheet','',false,!all.length),
      box('Latest readings',grid(rows.filter(r=>recent.get(norm(r.name))===r.id),true))+
      box('Measurement history · '+all.length,grid(rows.slice(0,250),false)+(all.length>250?hint('Showing the latest 250 readings. Export the complete CSV for earlier tests.') :'')));
    act.csv=()=>ctx.csv('Lip-sync.csv',[head,...rows.map(r=>{const cellsRow=cells(r);cellsRow[1]=r.at;return cellsRow})]);
    act.print=()=>print('Lip-sync',hint('Apply the latest change only, relative to the measured settings. Verify before going live.')+
      '<h2>Latest readings</h2>'+grid(rows.filter(r=>recent.get(norm(r.name))===r.id),false)+'<h2>History</h2>'+grid(rows,false));
    act.retest=id=>act.reading(id);
    act.reading=id=>{
      const previous=find(all,id);
      const devices=[...graph(s).nodes.values()].filter(n=>n.kind==='Device').map(n=>n.name);
      edit(previous?'Retest '+previous.name:'Log a measurement',
        field('name','Destination',previous?.name||'','required maxlength="160" list="ft-destinations" '+(previous?'readonly':''))+
        namesList('ft-destinations',[...all.map(r=>r.name),...devices,'Main screen','Stream'])+
        pair(number('video','Picture arrival · ms','',0,86400000),number('audio','Audio arrival · ms','',0,86400000))+
        hint('For audio 80 ms early enter picture 80 and audio 0. For audio 20 ms late enter picture 0 and audio 20.')+
        field('notes','Meter, source, operator or delay settings','','maxlength="400"'),
      (v,rows)=>rows.push({id:uid(),name:v.name.trim(),audio:+v.audio,video:+v.video,at:new Date().toISOString(),notes:v.notes.trim()}),'Add reading');
    };
  }
}
function review(ctx,work){
  const s={id:'test',name:'Field test',items:[],fieldbook:{returns:[],lipsync:[{id:'v',name:'Screen',video:80,audio:0,at:new Date().toISOString(),notes:''}]}};
  const db={shows:[s],stock:[]},isolated={...ctx,db,show:s,ui:{}};
  guest(s.fieldbook.returns,'a','Guest A');guest(s.fieldbook.returns,'b','Guest B');validate(db);
  const pane=document.createElement('section');
  for(const page of Object.keys(names)){
    render(isolated,pane,page);
    ok(pane.querySelector('h2')?.textContent===names[page],'Field page did not render.');
  }
  ok(pane.textContent.includes('Delay audio by 80 ms')&&s.fieldbook.returns[0].heard[0]==='b','Signal setup review failed.');
  return true;
}
const api={validate,render,review,snapshot,issues,loomRows,swap,fit,accessRows,rackRows,graph,impact,guest,headsetPull,syncRow,reference,roleCards,loomDocument};
root.TSAVFieldTools=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
