// Crew packets are point-in-time projections of the real patch, inventory
// and pack. No separate quantity or load calculation lives in this tab.
(function(root){
'use strict';
const Cable=root.TSAVCable||require('./cable.js');
const Truck=root.TSAVTruck||require('./truck.js');
const Units=root.TSAVUnits||require('./units.js');
const QR=root.TSAVCrewQR||require('./crew-qr.js');
const prefixes={Video:'VID',Lighting:'LGT',Audio:'AUD',Rigging:'RIG',Power:'PWR',Truck:'TRK',General:'GEN'};
const departments=Object.keys(prefixes);
const checkpoints=['Prep','Truck load','Venue arrival','Return'];
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const str=x=>String(x??'').trim();
const list=v=>Array.isArray(v)?v.filter(x=>x&&typeof x==='object'):[];
const copy=v=>JSON.parse(JSON.stringify(v));
const same=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
const collator=new Intl.Collator('en',{numeric:true,sensitivity:'base'});
const nat=(x,y)=>collator.compare(str(x),str(y));
const pad=(n,size=2)=>String(n).padStart(size,'0');
const tag=n=>'C-'+pad(n);
const rev=n=>Number.isSafeInteger(n)&&n>0?'R'+pad(n):'Draft';
const crewLimit=39000000; // Reserve space for later planner edits.
const role=(v,fallback='General')=>departments.includes(v)?v:fallback;
function category(name){
  for(const [k,match] of Object.entries({Lighting:/light|dmx|laser|fixture/i,Audio:/audio|speaker|amplifier|subwoofer|microphone/i,
    Video:/video|\bled\b|screen|camera|projector|switcher/i,Rigging:/rig|truss|hoist|motor|drape|stage/i,Power:/power|distro/i})){
    if(match.test(name))return k;
  }
  return 'General';
}
const patches=(a,b)=>nat(a.to,b.to)||nat(a.toPort,b.toPort)||nat(a.from,b.from)||nat(a.id,b.id);
const drops=(a,b)=>(a.drop||Infinity)-(b.drop||Infinity)||nat(a.from,b.from)||nat(a.fromPort,b.fromPort)||nat(a.id,b.id);
const unloading=(a,b)=>(a.wave||Infinity)-(b.wave||Infinity)||(b.order||0)-(a.order||0)||nat(a.id,b.id);
const byID=rows=>new Map(rows.map(r=>[r.id,r]));
function state(ctx){
  const s=ctx.state.crew||{};
  return {code:/^[A-Z0-9]{8}$/.test(s.code)?s.code:ctx.uid().replace(/-/g,'').slice(0,8).toUpperCase(),
    next:{...s.next},last:+s.last||0,leads:copy(s.leads||{}),tasks:copy(list(s.tasks)),marks:copy(s.marks||{}),
    scans:list(s.scans).slice(),versions:list(s.versions).slice()};
}
// The durable ID follows the physical leg, not its name, socket or line
// index. Expanding a bundle allocates only its new leads. Never reuse retired
// numbers. Keep preview IDs on a copy until the first explicit operator edit.
function draft(ctx){
  const data=state(ctx),cable=ctx.state.cable?copy(ctx.state.cable):null;
  const used=new Set(),rows=Cable.crewRows({...ctx,state:{cable}});
  const ids=(value,prefix)=>{
    if(/^[A-Z]{3}-\d{3,9}$/.test(value)&&!used.has(value)){
      used.add(value);return value;
    }
    let seq=Math.max(0,parseInt(data.next[prefix],10)||0),result;
    do{result=prefix+'-'+pad(++seq,3);}while(used.has(result));
    data.next[prefix]=seq;used.add(result);
    return result;
  };
  const runs=[],warnings=[];
  for(const {r,lines,g} of rows){
    const count=lines.reduce((sum,l)=>sum+l.qty,0),raw=list(r.cables);
    if(!count){warnings.push((r.name||'Route')+' has no cables.');continue;}
    if(count+runs.length>25000)throw Error('More than 25,000 physical cables. Split the plan by room before issuing packets.');
    const bundled=count>1||lines.some(l=>['loom','opt','soc'].includes(l.p.id));
    if(bundled)r.crewBundle=ids(r.crewBundle,'BND');
    const route=(r.name||'Untitled route').trim();
    const path=g.points.map(p=>[p.x,p.y,p.z].map(x=>Math.round(x*1000)).join(',')).join('/');
    lines.forEach((line,i)=>{
      const prev=Array.isArray(raw[i].crewIds)?raw[i].crewIds:[];
      const inferred=role(Cable.area(r,line.p.id));
      const dep=inferred==='General'?role(line.p.group):inferred;
      const inventoryKey=Cable.stockKey(line);
      const flag=[g.invalid||line.level&&line.status,g.provisional&&'Confirm endpoints',g.outside&&'Outside room'].filter(Boolean).join(' / ');
      raw[i].crewIds=Array.from({length:line.qty},(_,j)=>{
        const id=ids(prev[j],prefixes[dep]),mark=data.marks[id]||{};
        const run={id,parent:bundled?r.crewBundle:'',route,notes:str(r.notes),from:g.a.name,to:g.b.name,
          fromId:r.from?.id||'',toId:r.to?.id||'',profile:line.p.id,fromType:line.fromPortType||'',toType:line.toPortType||'',
          fromPort:line.fromPort||'',toPort:line.toPort||'',channel:line.channel,
          media:line.media,signal:line.signal,packed:line.packed,minimum:g.need,required:g.route,
          fingerprint:JSON.stringify([r.id,r.from?.id,r.to?.id,line.fromPortId,line.toPortId,path]),
          department:role(mark.department,dep),drop:+mark.drop||0,flag,invalid:!!g.invalid,key:inventoryKey,caseId:''};
        runs.push(run);
        return id;
      });
    });
  }
  const sku=new Map();
  const gear=ctx.items().filter(i=>i.qty>0).map(i=>{
    const row={id:String(i.key),name:str(i.name),category:str(i.category),department:category(i.category),
      qty:i.qty,stockId:str(i.stockId),mass:i.massKg||0,shortage:i.shortage||0,brand:str(i.brand),model:str(i.model),cases:[]};
    sku.set(row.id,row);
    return row;
  });
  const analysis=Truck.analyze(ctx),{plan,prep}=analysis;
  const slots=new Map();
  const cases=[...plan.placed,...plan.rejected].map(c=>{
    const id=tag(c.tag),contents=c.contents.map(l=>{
      const k=sku.get(l.id);
      k?.cases.push(id+' × '+l.qty);
      if(!slots.has(l.id))slots.set(l.id,new Map());
      const bucket=slots.get(l.id);
      bucket.set(id,(bucket.get(id)||0)+l.qty);
      return {name:l.label,key:l.id,qty:l.qty,missing:l.missing};
    });
    const inferred=contents.map(l=>sku.get(l.key)?.department).find(d=>d&&d!=='General')||category(c.group+' '+c.name);
    return {id,key:c.id||id,tag:c.tag,name:str(c.name),department:role(c.department,inferred),destination:str(c.destination),wave:+c.wave||0,
      order:c.order||0,reason:c.reason||'',position:c.order?[c.x,c.y,c.z]:[],tier:c.tier||0,mass:c.mass,known:c.known,
      dimensions:[c.length,c.width,c.height],contents,blocked:plan.blocks.filter(b=>b.caseNo===c.no).map(b=>tag(prep.cases[b.blocker-1].tag)),leads:[]};
  });
  const boxes=byID(cases);
  // Reserve explicit matches first, then keep earlier assignments where stock
  // permits. The truck contents are the only source of available quantities.
  function claim(r,id){
    const pool=slots.get(r.key);
    if(!r.invalid && pool?.get(id)>0){
      pool.set(id,pool.get(id)-1);r.caseId=id;return true;
    }
    return false;
  }
  const sorted=[...runs].sort((a,b)=>nat(a.id,b.id));
  const published=byID(data.versions.at(-1)?.runs||[]);
  for(const r of sorted){
    const fixed=data.marks[r.id]?.caseId;
    if(fixed&&!claim(r,fixed))r.flag=[r.flag,'Check assignment to '+fixed].filter(Boolean).join(' / ');
  }
  for(const r of sorted)if(!r.caseId&&!data.marks[r.id]?.caseId)claim(r,published.get(r.id)?.caseId);
  for(const r of sorted){
    if(!r.caseId&&!data.marks[r.id]?.caseId)for(const id of slots.get(r.key)?.keys()||[])if(claim(r,id))break;
    if(r.caseId)boxes.get(r.caseId).leads.push(r.id);
  }
  const sortedIndex=byID(sorted);
  for(const c of cases){
    // An unclassified cable trunk inherits its first assigned lead's team.
    if(c.department==='General'&&c.leads.length)c.department=sortedIndex.get(c.leads[0]).department;
  }
  for(const w of analysis.warnings)warnings.push(w.message);
  const uncased=runs.filter(r=>!r.caseId).length;
  if(uncased)warnings.push(uncased+' physical cables need a case assignment. Add matching stock in Truck pack.');
  const review=runs.filter(r=>r.flag).length;
  if(review)warnings.push(review+' cables need review. See Patch & labels before printing.');
  const noDrop=cases.filter(c=>!c.wave||!c.destination).length;
  if(noDrop)warnings.push(noDrop+' cases need a destination or wave.');
  const sheet={show:ctx.scene.name||'Untitled',code:data.code,vehicle:analysis.v.name,number:0,imperial:!!ctx.scene.imperial,
    leads:copy(data.leads),tasks:copy(data.tasks),runs,cases,gear,warnings};
  return {sheet,data,cable};
}
function commit(ctx,model){
  const next={...ctx.state,crew:model.data};
  if(model.cable)next.cable=model.cable;
  const payload={state:next,paths:Cable.paths({...ctx,state:next})};
  if(new Blob([JSON.stringify(payload)]).size>crewLimit)throw Error('Not saved. The plan is near 40 MB. Back up and remove an older revision first.');
  ctx.state.crew=model.data;
  if(model.cable&&!same(ctx.state.cable,model.cable))ctx.state.cable=model.cable;
  ctx.save();
}
function freeze(model,note,when=new Date().toISOString()){
  const {data,sheet}=model;
  data.last=Math.max(data.last,+data.versions.at(-1)?.number||0)+1;
  const version={...copy(sheet),number:data.last,note,when};
  data.versions.push(version);
  return version;
}
function changes(before,after){
  const all=[];
  for(const type of ['runs','gear','cases','tasks','leads']){
    const records=s=>type==='leads'?Object.entries(s.leads||{}).map(([id,v])=>({id,department:id,...v})):s[type]||[];
    const a=byID(records(before)),b=byID(records(after));
    for(const id of new Set([...a.keys(),...b.keys()])){
      const old=a.get(id),now=b.get(id);
      if(same(old,now))continue;
      const fields=old&&now?Object.keys({...old,...now}).filter(k=>!same(old[k],now[k])):[];
      if(old&&now&&!fields.length)continue;
      const reprint=type==='runs'&&(!old||!now||fields.some(k=>
        ['id','from','to','fromPort','toPort','parent','department','caseId','media','route','packed','fingerprint','invalid'].includes(k)));
      all.push({type,id,old,now,fields,reprint,status:old?now?'Changed':'Removed':'Added'});
    }
  }
  return all;
}
function taskPlan(tasks){
  const by=byID(tasks),result=new Map(),pending=new Set();
  function check(t){
    if(result.has(t.id))return result.get(t.id);
    if(pending.has(t.id))throw Error('These prerequisites form a loop. Remove one before saving.');
    pending.add(t.id);
    const blocked=(t.requires||[]).map(id=>by.get(id)).filter(x=>!x||!check(x).complete).map(x=>x?.name||'Unknown prerequisite');
    pending.delete(t.id);
    const status={blocked,complete:!!t.done&&!blocked.length};
    result.set(t.id,status);
    return status;
  }
  for(const task of tasks)check(task);
  return result;
}
const scanCode=(sheet,c)=>sheet.code+'-'+pad(c.tag);
function scan(data,sheet,input,station,department,when=new Date().toISOString()){
  const text=str(input).toUpperCase();
  const box=sheet.cases.find(c=>text===scanCode(sheet,c)||text===c.id||text==='#'+pad(c.tag)||text===String(c.tag)||text===pad(c.tag));
  if(!box)throw Error('Unknown case or wrong show. Check the selected revision and case ID.');
  if(!checkpoints.includes(station))throw Error('Select a checkpoint.');
  if(data.scans.some(e=>e.key===box.key&&e.station===station))throw Error(box.id+' already scanned at '+station+'.');
  const record={id:box.id,key:box.key,station,department:role(department),when,revision:sheet.number};
  data.scans.push(record);
  return record;
}

function forDepartment(rows,dep){
  return !dep||dep==='Truck'?[...rows]:rows.filter(r=>r.department===dep);
}
const endpoint=(r,key)=>[r[key],r[key+'Port']].filter(Boolean).join(' · ');
const caseTitle=c=>c.id+' · '+c.name;
const hold=c=>c.reason||c.blocked.length&&'Move '+c.blocked.join(', ')+' first'||'';
const orderList=cases=>[...cases].sort((a,b)=>(a.order||Infinity)-(b.order||Infinity)||nat(a.id,b.id));
const asTime=t=>new Date(t).toLocaleString();
function position(c,u){
  return c.order?'Load '+c.order+' · tier '+c.tier+' · '+c.position.map(n=>u.fmt(n,'size',1)).join(' / '):'OFF TRUCK';
}
const summary=r=>r.route?endpoint(r,'from')+' → '+endpoint(r,'to')+' / '+(r.caseId||'Loose'):
  r.contents?caseTitle(r)+' / '+(r.destination||'Pending')+' / wave '+(r.wave||'?'):
  r.category?r.qty+' × '+r.name:r.name||r.lead||r.id;
function changeRows(changed){
  return changed.map(x=>{
    const row=x.now||x.old, retire=x.reprint&&x.old&&!x.old.invalid?' · Collect old pair':'';
    const detail=x.fields.map(k=>({fingerprint:'route geometry or device',key:'stock',packed:'stock length',minimum:'length with slack',required:'path length'}[k]||k));
    const item=x.type==='gear'?(row.stockId||row.name):x.type==='tasks'?row.name:x.id;
    return [esc(x.status+' '+x.type+retire),esc(item),esc(x.old?summary(x.old):'—'),esc(x.now?summary(x.now):'—'),esc([...new Set(detail)].join(', '))];
  });
}
function table(head,rows,empty='No entries for this selection.'){
  return '<table><thead><tr>'+head.map(h=>'<th>'+esc(h)+'</th>').join('')+'</tr></thead><tbody>'+
    (rows.length?rows.map(cells=>'<tr>'+cells.map(c=>'<td>'+c+'</td>').join('')+'</tr>').join(''):
      '<tr><td colspan="'+head.length+'">'+esc(empty)+'</td></tr>')+'</tbody></table>';
}
const paperCss=`
@page{margin:12mm}
*{box-sizing:border-box}body{color:#0f2235;background:white;font:10pt/1.34 "Segoe UI",Arial,sans-serif;margin:0 auto;overflow-wrap:anywhere}
h1,h2,h3,p{margin:0 0 7pt}h1{font-size:18pt;line-height:1.15}h2{font-size:13pt;margin-top:13pt}
header{border-bottom:2pt solid #173c5a;padding:0 0 5pt;margin-bottom:10pt}
header div,.caps{font-size:9pt;text-transform:uppercase;font-weight:bold;letter-spacing:.055em}
header strong{float:right;font-size:13pt}h2,header{break-after:avoid}
table{border-collapse:collapse;width:100%;text-align:left;font:9pt/1.34 "Segoe UI",Arial,sans-serif}
td,th{vertical-align:top;padding:5pt 4pt;border-bottom:.6pt solid #adbac7}th{border-top:1pt solid #12385a}
td small{display:block;color:#313f4e;font-size:8pt}tr,.pair,.card{break-inside:avoid}
.sheet+.sheet{break-before:page}.pair{display:grid;grid-template-columns:1fr 1fr}
.label{border:1pt dashed #243141;min-height:29mm;padding:2mm 3mm;font-size:9pt;margin:0 -1px -1px 0}
.label b{font-size:12pt;display:block}.label strong{font-size:10pt}.label small{display:block}
.card{margin-bottom:4mm;border:1pt solid #516575;padding:5mm}.card svg{float:right;width:32mm;height:32mm}
.card h1{font-size:24pt;margin:4pt 0}.card h2{font-size:16pt}.card p{clear:both;padding-top:6pt}
.red{color:#8d2800;font-weight:bold}.sign{min-width:33mm}
@media screen{body{max-width:1020px;padding:24px}.sheet+.sheet{margin-top:28pt;border-top:1pt solid #738394;padding-top:18pt}}
`;
function paperwork(sheet,dep='',kind='packet',before=null,single=''){
  const u=Units.forScene({scene:sheet}),num=rev(sheet.number),team=dep||'All departments';
  const leads=dep?[dep]:departments;
  const allRuns=forDepartment(sheet.runs,dep);
  const caseIds=new Set(allRuns.map(r=>r.caseId));
  const cases=sheet.cases.filter(c=>!dep||dep==='Truck'||c.department===dep||caseIds.has(c.id));
  const itemIds=new Set(allRuns.map(r=>r.key));
  for(const c of cases)for(const l of c.contents)itemIds.add(l.key);
  const gear=sheet.gear.filter(g=>!dep||dep==='Truck'||g.department===dep||itemIds.has(g.id));
  const sections=[];
  const add=(title,markup)=>sections.push('<section class="sheet"><header><strong>'+num+'</strong><div>'+esc(sheet.show)+' / '+esc(team)+'</div><h1>'+title+'</h1>'+
    esc([sheet.when?asTime(sheet.when):'Unissued',sheet.note,dep&&sheet.leads[dep]?.lead,dep&&sheet.leads[dep]?.contact].filter(Boolean).join(' · '))+'</header>'+markup+'</section>');
  const tasks=sheet.tasks.filter(t=>!dep||t.department===dep),status=taskPlan(sheet.tasks),names=byID(sheet.tasks);
  if(kind==='packet'||kind==='calls'){
    add('Crew calls and checks',table(['Department','Lead','Call','Contact'],leads.map(d=>{
      const v=sheet.leads[d]||{};return [d,esc(v.lead||'Open'),esc(v.call||'—'),esc(v.contact||'—')];
    }))+'<h2>Before rehearsal</h2>'+table(['Check','Assigned to','Due','Requires','Status'],tasks.map(t=>{
      const state=status.get(t.id);
      return [esc(t.name)+'<small>'+esc(t.department)+'</small>',esc(t.who),esc(t.due),
        t.requires.map(id=>esc(names.get(id)?.name||'Missing task')).join(', '),
        state.complete?'Done':state.blocked.length?'Waiting':'□ Ready'];
    }))+(sheet.warnings.length?'<h2>Show-wide items for review</h2>'+sheet.warnings.map(w=>'<p>'+esc(w)+'</p>').join(''):''));
  }
  if(kind==='packet'||kind==='manifest'){
    const loads=orderList(cases);
    const perCase=new Map(cases.map(c=>[c.id,[]]));
    for(const r of allRuns)perCase.get(r.caseId)?.push(r);
    add('Truck manifest · '+esc(sheet.vehicle),'<p>Load in order from the nose. Offsets are measured from the nose, left wall and floor. Check the planned position and straight pull to the rear door on site.</p>'+
      table(['Case','Department / drop','Truck position','Contents / patch','Load / return'],loads.map(c=>[
        esc(caseTitle(c))+'<small>'+esc(c.known?u.fmt(c.mass,'mass'):'Weight incomplete')+'</small>',
        esc(c.department+' / '+(c.destination||'Pending'))+'<small>Wave '+esc(c.wave||'—')+'</small>',
        esc(position(c,u))+'<small class="red">'+esc(hold(c))+'</small>',
        c.contents.map(l=>esc(l.qty+' × '+l.name)).join(', ')+perCase.get(c.id).map(r=>'<small>'+esc(r.id+' · '+endpoint(r,'from')+' → '+endpoint(r,'to'))+'</small>').join(''),
        '□ In &nbsp; □ Out'
      ]))+'<h2>Unload by wave</h2>'+table(['Wave','Destination','Case','Pull first'],[...cases].sort(unloading).map(c=>[esc(c.wave||'—'),esc(c.destination),esc(caseTitle(c)),esc(hold(c))])));
    add('Gear pull',table(['Check','Product / stock ID','Qty','Short','Cases'],gear.map(g=>['□',esc(g.name)+'<small>'+esc(g.stockId||g.category)+'</small>',esc(g.qty),esc(g.shortage),esc(g.cases.join(', ')||'Unassigned')])));
  }
  for(const stage of [false,true])if(kind==='packet'||kind===(stage?'stage':'patch')){
    const sorted=[...allRuns].sort(stage?drops:patches);
    const row=(r,side)=>esc(endpoint(r,side));
    add(stage?'Stage copy · drop order':'Rack copy · port order',table([stage?'Drop / ID':'ID / case',stage?'Source':'Destination',stage?'Destination':'Source','Pull / route','Test · initials · fault'],sorted.map(r=>[
      (stage?esc((r.drop||'—')+' / '):'')+esc(r.id)+'<small>'+esc([r.parent,r.caseId||'Loose'].filter(Boolean).join(' / '))+'</small>',
      row(r,stage?'from':'to'),row(r,stage?'to':'from'),
      esc(r.media+' · '+u.fmt(r.packed,'length'))+'<small>'+esc([r.signal,r.route,r.notes].filter(Boolean).join(' · '))+'</small><small class="red">'+esc(r.flag)+'</small>',
      '<div class="sign">□ Pass &nbsp; □ Fault<br>Initials ________<br>_________________</div>'
    ])));
  }
  const diff=before?changes(before,sheet).filter(x=>!dep||dep==='Truck'||x.now?.department===dep||x.old?.department===dep):[];
  if(kind==='changes')add('Changes since '+rev(before?.number),table(['Action','Item','Previous','Current','Changed fields'],changeRows(diff)));
  if(['labels','changes','packet'].includes(kind)){
    const replacement=new Set(diff.filter(x=>x.reprint&&x.now).map(x=>x.id));
    const printed=allRuns.filter(r=>(kind!=='changes'||replacement.has(r.id))&&(!single||r.id===single));
    const label=(r,local,far,end)=>'<div class="label"><strong>'+esc([r.id,end,num,r.department,r.parent].filter(Boolean).join(' · '))+'</strong>'+
      '<b>'+esc(endpoint(r,local))+'</b>Other end · '+esc(endpoint(r,far))+'<small>'+
      esc([r.route,r.media,u.fmt(r.packed,'length'),r.caseId||'Loose'].join(' · '))+'</small></div>';
    if(printed.length||kind==='labels')add(kind==='changes'?'Replacement pairs':'Paired labels',
      printed.sort(drops).map(r=>r.invalid?'<p class="red">'+esc(r.id+' held · '+r.flag)+'</p>':
        '<div class="pair">'+label(r,'from','to','A')+label(r,'to','from','B')+'</div>').join('')||'No cables selected.');
  }
  if(kind==='cards'||kind==='packet'){
    const boxes=cases.filter(c=>!single||c.id===single);
    if(boxes.length||kind==='cards')add('Case lid cards',boxes.sort(unloading).map(c=>'<div class="card">'+
      QR.svg(scanCode(sheet,c))+'<div class="caps">'+esc(sheet.show+' · '+num+' · '+c.department)+'</div>'+
      '<h1>'+esc(c.id+' / '+(c.destination||'Set destination'))+'</h1><h2>'+esc(c.name)+'</h2>'+
      esc(sheet.vehicle+' · wave '+(c.wave||'—')+' · '+(c.known?u.fmt(c.mass,'mass'):'Weight incomplete'))+
      '<p>'+esc(position(c,u))+' <span class="red">'+esc(hold(c))+'</span></p>'+
      c.contents.map(l=>'<div>□ '+esc(l.qty+' × '+l.name+(l.missing?' [removed]':''))+'</div>').join('')+
      (c.leads.length?'<p>'+esc(c.leads.join(' / '))+'</p>':'')+
      '<p>□ Packed &nbsp; □ Loaded &nbsp; □ Delivered &nbsp; □ Contents returned &nbsp; Initials ______</p></div>').join('')||'No cases selected.');
  }
  return '<style>'+paperCss+'</style><main>'+sections.join('')+'</main>';
}


const sections={packets:'Paperwork',tasks:'Calls & tasks',patch:'Patch & labels',cases:'Cases & scans',changes:'Changes'};
const documents={packet:'Full packet',calls:'Calls & tasks',patch:'Rack copy',stage:'Stage copy',labels:'Label pairs',manifest:'Truck manifest',cards:'Case cards',changes:'Changes & reprints'};
const buttons=(name,title,css='',disabled=false)=>'<button type="button" data-do="'+name+'" class="'+css+'"'+(disabled?' disabled':'')+'>'+esc(title)+'</button>';
const option=(value,text,current)=>'<option value="'+esc(value)+'"'+(String(value)===String(current)?' selected':'')+'>'+esc(text)+'</option>';
const select=(name,text,options,current)=>'<label class="field">'+esc(text)+'<select name="'+name+'">'+options.map(x=>Array.isArray(x)?option(x[0],x[1],current):option(x,x,current)).join('')+'</select></label>';
const field=(name,text,value='',extra='')=>'<label class="field">'+esc(text)+'<input name="'+name+'" maxlength="96" value="'+esc(value)+'" '+extra+'></label>';
const line=(title,caption,action)=>'<div class="steps spread"><div><strong>'+esc(title)+'</strong><p class="muted">'+esc(caption)+'</p></div>'+action+'</div>';
const at=(name,id,title,disabled=false)=>'<button class="small" type="button" data-do="'+name+'" data-id="'+esc(id)+'"'+(disabled?' disabled':'')+'>'+esc(title)+'</button>';
const emptyText='Start in Cable paths or Truck pack. Assign stock in Truck pack to include matching case IDs.';
function render(el,ctx){
  const view=ctx.crewView||(ctx.crewView={});
  let model,sheet,prev,dep,locked,rows,tableRoot,dialog,latest;
  const refresh=()=>{
    try{model=draft(ctx);}
    catch(e){el.innerHTML='<div class="card"><h2>Crew packets</h2><p class="bad">'+esc(e.message)+'</p>'+buttons('cable','Open Cable paths')+'</div>';return;}
    const {data}=model;
    latest=data.versions.at(-1);
    sheet=data.versions.find(s=>s.number===view.number)||model.sheet;
    locked=!!sheet.number;
    prev=locked?data.versions[data.versions.indexOf(sheet)-1]:latest;
    const key=Object.hasOwn(sections,view.tab)?view.tab:'packets';
    view.tab=key;
    dep=view.dep||'';
    const selector=select('version','Revision',[[0,'Live draft'],...[...data.versions].reverse().map(x=>[x.number,rev(x.number)+' · '+(x.note||asTime(x.when))])],sheet.number)+
      select('dep','Packet for',[['','All departments'],...departments],dep);
    const header='<div class="spread"><div><small class="eyebrow">SHOW PLANNER / '+esc(rev(sheet.number))+'</small><h1>Crew packets</h1></div>'+
      '<div class="row crew-tools">'+selector+(locked?buttons('live','Return to draft'):buttons('release','Issue '+rev(data.last+1),'primary'))+
      buttons('packet','Export packet',locked?'primary':'',!locked)+'</div></div>'+
      '<p class="muted">'+(locked?'Frozen '+esc(asTime(sheet.when))+'. The scan log stays live. Return to the draft to make changes.':
        'Issue a revision to lock the packet and print. Save the show in Event Production Planner to keep edits.')+
      (dep==='Truck'?' The truck lead receives the whole patch and manifest.':'')+'</p>'+
      '<nav class="crew-tabs" aria-label="Crew tools">'+Object.entries(sections).map(([k,title])=>
        '<button data-tab="'+k+'" aria-pressed="'+(key===k)+'">'+esc(title)+'</button>').join('')+'</nav>';
    el.className='crew';
    el.innerHTML=header+'<div data-body></div><dialog aria-label="Crew editor"></dialog>';
    dialog=el.querySelector('dialog');
    const panel=el.querySelector('[data-body]');
    if(key==='packets')panel.innerHTML=home();
    if(key==='tasks')panel.innerHTML=tasks();
    if(key==='patch'||key==='cases'||key==='changes'){
      panel.innerHTML=(key==='patch'?patch():key==='cases'?cases():delta())+
        '<div class="card"><div class="spread crew-list-head">'+field('filter','Find in this list',view.query,'type="search" placeholder="ID, port, case or task"')+
        '<span class="muted" role="status" data-count></span><div class="row">'+buttons('back','Previous','small')+buttons('next','Next','small')+'</div></div>'+
        '<div data-list class="scroll"></div></div>';
      tableRoot=panel.querySelector('[data-list]');
      drawTable();
    }
    if(key==='cases'&&view.scanFocus){
      view.scanFocus=false;
      panel.querySelector('[name=barcode]').focus({preventScroll:true});
    }
  };
  function home(){
    const diffs=prev?changes(prev,sheet).length:0;
    const tasks=taskPlan(sheet.tasks);
    const myTasks=sheet.tasks.filter(t=>!dep||t.department===dep);
    const counts=[['Physical cables',forDepartment(sheet.runs,dep).length,'Two ends per valid lead'],['Cases',teamCases().length,'In the manifest'],
      ['Checks complete',myTasks.filter(t=>tasks.get(t.id).complete).length+' / '+myTasks.length,'Including prerequisites'],
      ['Changes',prev?diffs:'—',prev?'All crews since '+rev(prev.number):'No earlier issue']];
    const act=(k,title)=>buttons(k,title,'small',!locked||k==='changes'&&!prev);
    return '<div class="metrics">'+counts.map(([t,n,c])=>'<div class="card"><small>'+t+'</small><strong>'+n+'</strong><span class="muted">'+c+'</span></div>').join('')+'</div>'+
      '<div class="grid2"><div class="card"><h2>Department paperwork</h2><p>Choose a revision and team above. Print the exported HTML in your browser or choose Save as PDF.</p>'+
      '<div class="row crew-tools">'+select('preview','Preview',Object.entries(documents).filter(([k])=>k!=='changes'||prev),view.preview||'labels')+
      buttons('preview','View sheet')+(ctx.embedded?buttons('batch','Export crew set','primary',!locked):'')+'</div>'+
      line('Crew packet','Calls, tasks, manifest, patch sheets, paired labels and cards.',act('packet','Export packet'))+
      line('Crew calls','Contacts and checks required before rehearsal.',act('calls','Export calls'))+
      line('Patch and line check','Rack ports in numeric order and stage drops in crew order.',act('patch','Rack copy')+act('stage','Stage copy'))+
      line('Paired labels','Each end shows the local port in bold.',act('labels','Export pairs'))+
      line('Truck pack','Load positions, unload waves and scannable cards.',act('manifest','Manifest')+act('cards','Case cards'))+
      line('Revisions','Collect retired labels and print only the replacements.',act('changes','Export changes'))+
      '</div><div><div class="card"><h2>Issued revisions</h2>'+
      (model.data.versions.length?[...model.data.versions].reverse().map(s=>line(rev(s.number)+' · '+(s.note||s.show),asTime(s.when)+' · '+s.runs.length+' cables · '+s.cases.length+' cases',
        at('open',s.number,'View',sheet.number===s.number)+(s!==latest?at('discard',s.number,'Remove'):'')
      )).join(''):'<p class="muted">No packet issued. Check the draft, assign the crew and issue R01 to enable exports.</p>')+
      '</div><div class="card space"><h2>Review before issue</h2>'+
      (sheet.warnings.length?sheet.warnings.map(w=>'<p class="warn">'+esc(w)+'</p>').join(''):'<p class="muted">No outstanding pack or patch flags.</p>')+
      '<div class="row">'+buttons('cable','Cable paths')+buttons('truck','Truck pack')+'</div></div></div></div>';
  }
  function tasks(){
    const contacts=(dep?[dep]:departments).map(d=>{
      const v=sheet.leads[d]||{};
      return line(d,[v.call,v.lead||'Unassigned',v.contact].filter(Boolean).join(' · '),at('lead',d,'Edit',locked));
    }).join('');
    const status=taskPlan(sheet.tasks),by=byID(sheet.tasks);
    const jobs=sheet.tasks.filter(t=>!dep||dep===t.department).map(t=>{
      const check=status.get(t.id);
      return '<div class="steps"><div class="spread"><strong>'+esc(t.name)+'</strong><span class="pill '+(check.complete?'ok':check.blocked.length?'warn':'')+'">'+
        (check.complete?'Done':check.blocked.length?'Waiting':'Ready')+'</span></div><p class="muted">'+esc([t.department,t.who||'Unassigned',t.due].filter(Boolean).join(' · '))+'</p>'+
        (t.requires.length?'<p>Requires '+esc(t.requires.map(id=>by.get(id)?.name||'Missing').join(', '))+'</p>':'')+
        (check.blocked.length?'<p class="warn">Waiting for '+esc(check.blocked.join(', '))+'</p>':'')+
        '<div class="row space">'+at('toggle',t.id,check.complete?'Reopen':'Complete',locked||!!check.blocked.length)+
          at('task',t.id,'Edit',locked)+at('remove',t.id,'Remove',locked)+'</div></div>';
    }).join('');
    return '<div class="grid2"><section class="card"><h2>Department leads</h2>'+contacts+'</section>'+
      '<section class="card"><div class="spread"><h2>Before rehearsal</h2>'+buttons('task','Add task','primary',locked)+'</div>'+
      '<p class="muted">Add prerequisite tasks first. Reopening one also reopens every dependent check.</p>'+
      (jobs||'<p>Assign a task such as checking power before switching on the wall.</p>')+'</section></div>';
  }
  function patch(){
    const sort=view.order==='stage'?drops:patches;
    const u=Units.forScene({scene:sheet});
    rows={head:['ID / team','Source','Destination','Stock / route','Drop','Case','Actions'],list:forDepartment(sheet.runs,dep).sort(sort),
      row:r=>['<strong>'+esc(r.id)+'</strong><small>'+esc([r.department,r.parent].filter(Boolean).join(' · '))+'</small>',
        esc(endpoint(r,'from')),esc(endpoint(r,'to')),esc(r.media+' · '+u.fmt(r.packed,'length'))+
        '<small>'+esc(r.route)+'</small><small class="warn">'+esc(r.flag)+'</small>',esc(r.drop||'—'),esc(r.caseId||'Loose'),
        locked?at('labels',r.id,'Print pair',r.invalid):at('mark',r.id,'Assign')]};
    return '<div class="spread crew-options"><div><h2>Patch &amp; labels</h2><p>Case assignments use matching packed stock. Edit the ports in Cable paths.</p></div>'+
      '<div class="row crew-tools">'+select('order','Order',[['rack','Rack inputs'],['stage','Stage drops']],view.order)+
      buttons('cable','Cable paths')+buttons('labels','Export pairs','primary',!locked)+buttons('patch','Rack copy','',!locked)+buttons('stage','Stage copy','',!locked)+'</div></div>';
  }
  function teamCases(){
    const assigned=new Set(forDepartment(sheet.runs,dep).map(r=>r.caseId));
    return sheet.cases.filter(c=>!dep||dep==='Truck'||c.department===dep||assigned.has(c.id));
  }
  function cases(){
    const u=Units.forScene({scene:sheet}),boxes=teamCases().sort(unloading);
    const last=new Map(),atStation=new Map();
    const stop=view.stop||checkpoints[0];
    for(const event of model.data.scans){
      last.set(event.key,event);
      if(event.station===stop)atStation.set(event.key,event);
    }
    const missing=boxes.filter(c=>!atStation.has(c.key));
    rows={head:['Case','Drop','Load position','Contents','Latest scan',stop,'Actions'],list:view.missing?missing:boxes,row:c=>{
      const event=last.get(c.key);
      return ['<strong>'+esc(caseTitle(c))+'</strong><small>'+esc(c.department)+'</small>',
        esc(c.destination||'Not set')+'<small>Wave '+esc(c.wave||'—')+'</small><small class="bad">'+esc(hold(c))+'</small>',
        esc(position(c,u))+'<small>'+esc(c.known?u.fmt(c.mass,'mass'):'Weight incomplete')+'</small>',
        esc(c.contents.map(l=>l.qty+' × '+l.name).join(', ')||'Empty')+'<small>'+esc(c.leads.join(' / '))+'</small>',
        event?esc(event.station+' · '+event.department)+'<small>'+esc(asTime(event.when))+'</small>':'—',
        atStation.has(c.key)?'<span class="good">Scanned</span>':'<span class="warn">Missing</span>',
        (locked?at('cards',c.id,'Card'):at('delivery',c.id,'Delivery'))+at('history',c.id,'History')];
    }};
    return '<div class="spread crew-options"><h2>Cases &amp; scans</h2><div class="row">'+buttons('truck','Truck pack')+
      buttons('manifest','Manifest','',!locked)+buttons('cards','Export cards','primary',!locked)+buttons('log','Scan CSV')+'</div></div>'+
      '<div class="card crew-scan"><div class="spread"><h2>'+esc(stop)+' · '+(boxes.length-missing.length)+' / '+boxes.length+'</h2>'+
      '<label><input name="missing" type="checkbox" '+(view.missing?'checked':'')+'> Only missing ('+missing.length+')</label></div>'+
      '<p class="muted">Works offline with a USB keyboard scanner. Scan a lid QR or enter C-01 and press Enter. Use the team filter above to limit the manifest.</p>'+
      '<form data-scan class="row crew-tools">'+select('stop','Checkpoint',checkpoints,stop)+select('operator','Scanning team',departments,view.operator||dep||'Truck')+
      field('barcode','Case ID','','required autocomplete="off" placeholder="Scan or type"')+'<button type="submit" class="primary">Record</button>'+
      '<output role="status" class="'+(view.failed?'bad':'good')+'">'+esc(view.scanMsg||'')+'</output></form>'+
      '<p class="muted">Use History to review or correct scans. Offsets are from the nose, left wall and floor. Wave conflicts assume a straight pull to the rear door.</p></div>';
  }
  function delta(){
    const deltas=prev?changes(prev,sheet).filter(x=>!dep||dep==='Truck'||x.now?.department===dep||x.old?.department===dep):[];
    rows={head:['Action','Item','Previous','Current','Changed fields'],list:deltas,row:x=>changeRows([x])[0]};
    return '<div class="spread crew-options"><div><h2>'+(prev?rev(prev.number)+' → '+rev(sheet.number):'Revision comparison')+'</h2>'+
      '<p>'+(prev?'Collect old pairs for changed or removed cables. Issue the updated draft to print replacements.':'Issue the first revision to compare it with the live draft.')+'</p></div>'+
      buttons('changes','Export changes & replacement pairs','primary',!locked||!prev)+'</div>';
  }
  function drawTable(){
    const q=(view.query||'').toLowerCase();
    const values=q?rows.list.filter(r=>JSON.stringify(r).toLowerCase().includes(q)):rows.list;
    const last=Math.max(0,Math.ceil(values.length/40)-1);
    view.page=Math.min(view.page||0,last);
    const start=view.page*40;
    tableRoot.innerHTML=table(rows.head,values.slice(start,start+40).map(rows.row),
      q?'No matching rows.':view.tab==='changes'?'No changes to show.':view.missing&&view.tab==='cases'?'No missing cases.':emptyText);
    el.querySelector('[data-count]').textContent=values.length?(start+1)+'–'+Math.min(start+40,values.length)+' of '+values.length:'0 rows';
    el.querySelector('[data-do=back]').disabled=!view.page;
    el.querySelector('[data-do=next]').disabled=view.page>=last;
  }


  function showError(e){
    if(dialog?.open)dialog.querySelector('output').textContent=e.message;
    else ctx.toast(e.message);
  }
  function editor(title,markup,submit,button='Save'){
    dialog.innerHTML='<form><h2>'+esc(title)+'</h2>'+markup+'<output class="bad" role="alert"></output><footer class="row">'+
      buttons('cancel','Close')+(submit?'<button class="primary" type="submit">'+esc(button)+'</button>':'')+'</footer></form>';
    dialog.querySelector('form').onsubmit=e=>{
      e.preventDefault();if(!submit)return;
      const form=new FormData(e.target);
      try{submit(k=>str(form.get(k)),form);}catch(error){showError(error);}
    };
    dialog.showModal();
  }
  function save(next){
    commit(ctx,next);
    if(dialog.open)dialog.close();
    refresh();
  }
  function editJob(id){
    const task=sheet.tasks.find(t=>t.id===id)||{id:ctx.uid(),department:dep||'Video',requires:[]};
    const choices=sheet.tasks.filter(t=>t.id!==task.id);
    editor(id?'Edit task':'Add a check',field('name','Task',task.name,'required')+
      '<div class="grid2">'+select('department','Department',departments,task.department)+field('who','Assigned to',task.who||sheet.leads[task.department]?.lead)+
        field('due','Due / cue',task.due,'placeholder="Before line check"')+'</div>'+
      '<h3>Complete these first</h3><div class="crew-checks">'+(choices.map(t=>'<label><input type="checkbox" name="requires" value="'+esc(t.id)+'" '+
        (task.requires.includes(t.id)?'checked':'')+'> '+esc(t.department+' · '+t.name)+'</label>').join('')||'Add another task to use prerequisites.')+'</div>',
      (v,form)=>{
        if(!v('name'))throw Error('Enter a task.');
        const next=draft(ctx);
        const item={id:task.id,name:v('name'),department:v('department'),who:v('who'),due:v('due'),done:false,requires:form.getAll('requires')};
        if(id)next.data.tasks=next.data.tasks.map(t=>t.id===id?item:t);else next.data.tasks.push(item);
        resetDependents(next.data.tasks);
        save(next);
      });
  }
  function resetDependents(tasks){
    const result=taskPlan(tasks);
    for(const t of tasks)if(!result.get(t.id).complete)t.done=false;
  }
  function assign(id){
    const item=byID(sheet.runs).get(id);
    const mark=model.data.marks[id]||{};
    const locations=sheet.cases.filter(c=>c.contents.some(l=>l.key===item.key)).map(c=>[c.id,caseTitle(c)]);
    editor('Assign '+id,'<p>'+esc(endpoint(item,'from')+' → '+endpoint(item,'to'))+'</p><div class="grid2">'+
      select('department','Crew',departments,item.department)+field('drop','Drop order',item.drop||'','type="number" min="1" max="99999" step="1"')+
      select('caseId','Case with matching stock',[['','Automatic'],...locations],mark.caseId)+'</div>'+
      '<p class="muted">To change available quantities, assign the cable stock in Truck pack. A fixed case takes priority over automatic assignments.</p>',v=>{
        const next=draft(ctx);
        const choice=v('caseId');
        if(choice){
          const box=sheet.cases.find(c=>c.id===choice);
          const qty=box.contents.filter(l=>l.key===item.key).reduce((n,l)=>n+l.qty,0);
          const used=sheet.runs.filter(r=>id!==r.id&&r.key===item.key&&model.data.marks[r.id]?.caseId===choice).length;
          if(used>=qty)throw Error('This case is fully assigned. Add stock or release a fixed assignment.');
        }
        next.data.marks[id]={department:v('department'),drop:+v('drop'),caseId:choice};
        save(next);
      });
  }
  function delivery(id){
    const item=byID(sheet.cases).get(id);
    editor('Delivery · '+caseTitle(item),'<div class="grid2">'+select('department','Department',departments,item.department)+
      field('wave','Unload wave',item.wave||'','type="number" min="1" max="999" step="1" required')+
      field('destination','Destination',item.destination,'required placeholder="Stage right"')+'</div>'+
      '<p>Wave 1 comes off first. Saving recalculates positions in Truck pack.</p>',v=>{
        if(!v('destination'))throw Error('Add a destination.');
        const index=Truck.analyze(ctx).prep.cases.findIndex(c=>tag(c.tag)===id);
        if(index===-1)throw Error('Refresh the room to find this case.');
        const next=copy(ctx.state.truck);
        Object.assign(next.cases[index],{destination:v('destination'),department:v('department'),wave:+v('wave')});
        const temp={...ctx,state:{...ctx.state,truck:next}};
        // Publish only the truck edit. This must not dirty the cable JSON in
        // another window which may be working on an independent department.
        if(new Blob([JSON.stringify({state:temp.state,paths:Cable.paths(temp)})]).size>crewLimit)
          throw Error('Plan too large. Back up and remove an older revision.');
        ctx.state.truck=next;ctx.save();dialog.close();refresh();
      },'Save & repack');
  }
  function history(id){
    const box=byID(sheet.cases).get(id);
    const events=model.data.scans.map((e,k)=>({...e,k})).filter(e=>e.key===box.key);
    editor(caseTitle(box),'<div class="scroll">'+table(['Checkpoint','Team','Time','Issue',''],events.map(e=>[
      esc(e.station),esc(e.department),esc(asTime(e.when)),esc(rev(e.revision)),at('undo',e.k,'Undo')
    ]),'No scans yet.')+'</div>',null);
  }
  async function exportSheet(kind,id=''){
    if(!locked)throw Error('Issue a revision first.');
    const body=paperwork(sheet,dep,kind,prev,id);
    const name=['Crew',rev(sheet.number),dep||'All',kind,id].filter(Boolean).join('-')+'.html';
    const prefix=ctx.embedded?'':'<!doctype html><meta charset="utf-8"><title>'+esc(sheet.show+' · '+documents[kind])+'</title>';
    if(new Blob([JSON.stringify({text:body})]).size>crewLimit)throw Error('Use a single department or export this packet in sections.');
    return ctx.download(name,new Blob([prefix,body],{type:'text/html;charset=utf-8'}));
  }
  function preview(){
    const kind=el.querySelector('[name=preview]').value;
    view.preview=kind;
    editor(documents[kind]+' · '+rev(sheet.number),'<div class="crew-proof"></div>',null);
    // Scope paper styles to this preview. All data in the report, including
    // user-entered names, is escaped by paperwork() before reaching the DOM.
    const proof=dialog.querySelector('.crew-proof').attachShadow({mode:'open'});
    proof.innerHTML=paperwork(sheet,dep,kind,prev)+
      '<style>:host{display:block;padding:18px;background:white;color:#0f2235;font:10pt/1.34 "Segoe UI",Arial,sans-serif;overflow-wrap:anywhere}main{min-width:590px}</style>';
  }
  function batch(){
    const current=sheet,prior=prev;
    const teams=departments.filter(d=>!['Power','General'].includes(d)||current.leads[d]||
      [current.cases,current.tasks,current.runs,current.gear].some(rows=>rows.some(t=>t.department===d)));
    editor('Export crew set','<p>Save a separate '+rev(current.number)+' packet in Exports for each of these teams.</p><p>'+
      esc(teams.join(' · '))+'</p>',async()=>{
      const button=dialog.querySelector('[type=submit]');
      button.disabled=true;
      const files=[];
      try{
        for(const d of teams){
          const body=paperwork(current,d,'packet',prior);
          const name='Crew-'+rev(current.number)+'-'+d+'-packet.html';
          if(new Blob([JSON.stringify({text:body})]).size>crewLimit)throw Error(d+' is too large. Export sections separately.');
          const saved=await ctx.download(name,new Blob([body],{type:'text/html;charset=utf-8'}));
          if(!saved)throw Error('Could not export '+d+'.');
          files.push(saved);
        }
        dialog.close();ctx.toast(files.length+' department packets saved in Exports.');
      }catch(error){
        button.disabled=false;
        showError(Error(files.length+' packets saved. '+error.message));
      }
    },'Export '+teams.length+' packets');
  }
  function handle(action,id){
    if(action==='cancel')return dialog.close();
    if(action==='preview')return preview();
    if(action==='batch'&&locked)return batch();
    if(action==='truck'||action==='cable')return ctx.go(action);
    if(action==='next'||action==='back'){view.page+=action==='next'?1:-1;drawTable();return;}
    if(Object.hasOwn(documents,action))return exportSheet(action,id).catch(showError);
    if(action==='live'||action==='open'){
      view.number=+id||0;view.page=0;view.query='';view.scanMsg='';return refresh();
    }
    if(action==='discard'){
      const value=+id;
      if(value===latest.number||!confirm('Remove '+rev(value)+' from the plan? Export a plan backup first if you need this revision.'))return;
      const next=draft(ctx);next.data.versions=next.data.versions.filter(s=>s.number!==value);
      if(view.number===value)view.number=0;
      return save(next);
    }
    if(action==='log'){
      const log=model.data.scans;
      return ctx.csv('Crew-scan-log.csv',[['Show','Case ID','Checkpoint','Team','UTC time','Revision'],
        ...log.map(e=>[sheet.show,e.id,e.station,e.department,e.when,rev(e.revision)])]);
    }
    if(action==='history')return history(id);
    if(action==='undo'){
      if(!confirm('Remove this checkpoint scan?'))return;
      const next=draft(ctx);
      next.data.scans.splice(+id,1);view.scanMsg='';return save(next);
    }
    if(locked)return;
    if(action==='release'){
      return editor('Issue '+rev(model.data.last+1),'<p>This freezes the draft for all departments. Later edits stay in the next draft.</p>'+
        field('note','Issue note','','placeholder="Technical rehearsal"')+'<p class="muted">'+sheet.runs.length+' cables · '+sheet.cases.length+' cases · '+sheet.tasks.length+' tasks</p>'+
        (sheet.warnings.length?'<p class="warn">The revision includes '+sheet.warnings.length+' items for review. Invalid routes will be withheld from label printing.</p>':''),v=>{
          const next=draft(ctx),issued=freeze(next,v('note'));
          commit(ctx,next);
          view.number=issued.number;view.query='';view.page=0;view.scanMsg='';
          dialog.close();refresh();ctx.toast(rev(issued.number)+' issued. Save the event to keep this revision.');
        },'Issue for all crews');
    }
    if(action==='lead'){
      const lead=sheet.leads[id]||{};
      return editor(id+' lead',field('lead','Name',lead.lead)+field('call','Call date / time',lead.call,'placeholder="Friday 07:30"')+
        field('contact','Contact / comms channel',lead.contact),v=>{
          const next=draft(ctx);
          next.data.leads[id]={lead:v('lead'),contact:v('contact'),call:v('call')};save(next);
        });
    }
    if(action==='task')return editJob(id);
    if(action==='remove'||action==='toggle'){
      const next=draft(ctx),jobs=next.data.tasks;
      const t=jobs.find(j=>j.id===id);
      if(action==='remove'){
        if(jobs.some(j=>j.requires.includes(id)))throw Error('Remove this prerequisite from dependent tasks first.');
        if(!confirm('Remove this task from the draft?'))return;
        next.data.tasks=jobs.filter(j=>j.id!==id);
      }else{
        if(taskPlan(jobs).get(id).blocked.length)throw Error('Complete the prerequisites first.');
        t.done=!t.done;
        resetDependents(jobs);
      }
      return save(next);
    }
    if(action==='mark')return assign(id);
    if(action==='delivery')return delivery(id);
  }
  el.onclick=e=>{
    const btn=e.target.closest('button');
    if(!btn||btn.disabled)return;
    if(btn.dataset.tab){
      view.tab=btn.dataset.tab;view.query='';view.page=0;view.scanMsg='';return refresh();
    }
    if(btn.dataset.do)try{handle(btn.dataset.do,btn.dataset.id);}catch(err){showError(err);}
  };
  el.oninput=e=>{
    if(e.target.name==='filter'){view.query=e.target.value;view.page=0;drawTable();}
  };
  el.onchange=e=>{
    const {name,value,checked}=e.target;
    if(e.target.closest('dialog'))return;
    if(name==='version')view.number=+value;
    else if(name==='missing')view.missing=checked;
    else if(['dep','order','stop','operator'].includes(name))view[name]=value;
    else return;
    view.page=0;view.query='';view.scanMsg='';refresh();
  };
  el.onsubmit=e=>{
    if(!e.target.hasAttribute('data-scan'))return;
    e.preventDefault();
    const form=new FormData(e.target);
    try{
      const next=draft(ctx);
      const result=scan(next.data,sheet,form.get('barcode'),form.get('stop'),form.get('operator'));
      if(!teamCases().some(c=>c.key===result.key))throw Error('This case is outside the current team filter.');
      commit(ctx,next);
      view.failed=false;view.scanMsg=result.id+' recorded at '+result.station;
    }catch(err){view.failed=true;view.scanMsg=err.message;}
    view.scanFocus=true;refresh();
  };
  refresh();
  return ()=>{if(dialog?.open)dialog.close();};
}
// Existing -TSAVPlannerWindowQA harness. Keep the test patch, revisions
// and scans in a disposable model separate from the native review room.
function review(page,ctx){
  if(!page.querySelector('.crew [data-do="release"]'))throw Error('Crew packets missing');
  const sample={uid:ctx.uid,scene:{devices:[],imperial:true,name:'Crew test'},save(){},toast(){},
    state:{cable:{runs:[{id:'video',from:{name:'CAM 8',x:0,y:0},to:{name:'Rack',x:2,y:0},direct:true,
      cables:[{profile:'sdi3',qty:2,fromPort:'SDI',toPort:'IN 8'}]}]},truck:{cases:[{
        ...Truck.newCase(),id:'trunk',tag:8,name:'Trunk',department:'Video',wave:1,destination:'FOH'
      }]}}};
  sample.items=()=>Cable.requirements(sample);
  const box=document.createElement('section');
  page.append(box);
  const cleanup=render(box,sample);
  try{
    const click=selector=>box.querySelector(selector).click();
    click('[data-tab=tasks]');
    click('[data-do=task]');
    box.querySelector('dialog input[name=name]').value='Check power';
    click('dialog button[type=submit]');
    if(sample.state.crew?.tasks?.length!==1)throw Error('Crew task editor failed');
    click('[data-do=release]');
    click('dialog button[type=submit]');
    click('[data-tab=patch]');
    if(box.querySelectorAll('[data-list] tbody tr').length!==2)throw Error('Physical labels missing');
    const version=sample.state.crew.versions[0];
    const html=paperwork(version,'Video');
    if(!html.includes('VID-002')||!html.includes('BND-001')||!html.includes('<svg'))throw Error('Crew packet export failed');
    click('[data-tab=cases]');
    box.querySelector('[name=barcode]').value=scanCode(version,version.cases[0]);
    click('[data-scan] button[type=submit]');
    if(sample.state.crew.scans[0]?.id!=='C-08')throw Error('QR scanner failed');
    click('[data-do=live]');
    sample.state.cable.runs[0].cables[0].toPort='IN 12';
    click('[data-tab=changes]');
    if(!box.querySelector('[data-list]').textContent.includes('IN 12'))throw Error('Crew change sheet failed');
    console.log('TSAV_CREW_REVIEW_PASS');
  }finally{cleanup();box.remove();}
}
const api={render,draft,commit,freeze,changes,scan,scanCode,taskPlan,paperwork,patches,drops,unloading,review};
root.TSAVCrew=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
