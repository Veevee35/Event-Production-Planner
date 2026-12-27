// Multi-stop production planning. The booking remains authoritative for reservations and cost.
(function(root){
'use strict';
const assert=(ok,msg='Check the production details.')=>{if(!ok)throw Error(msg)};
const text=v=>typeof v==='string'&&v.length<=4000, named=v=>text(v)&&v.trim()&&v.length<=160;
const count=v=>Number.isInteger(v)&&v>=0&&v<=1000000;
const amount=n=>Number.isFinite(n)&&Math.abs(n)<=1e9;
const round=v=>Math.round(v*100)/100;
const cash=v=>v==null?'—':v.toLocaleString('en-US',{style:'currency',currency:'USD'});
const copy=x=>JSON.parse(JSON.stringify(x));
const venueFields={room:'Room / dimensions',loading:'Dock & access',power:'Power locations',rigging:'Rigging documents',contacts:'Venue contacts',notes:'Production notes'};
const models={equipment:'Equipment package change ($)',subs:'Subcontractor rate ($/h)',subHours:'Subcontract hours',people:'Extra crew',rate:'Crew rate ($/h)',regular:'Added hours per person',ot:'Added overtime per person',factor:'OT multiplier',transport:'Transport change ($)',days:'Extra days',daily:'Cost per extra day ($)',revenue:'Proposed revenue ($)'};
function list(rows,fn,limit=2000){
 assert(Array.isArray(rows)&&rows.length<=limit&&rows.every(x=>x&&named(x.id)&&fn(x))&&new Set(rows.map(x=>x.id)).size===rows.length,'Invalid or repeated record in production data.');
}
function validQueue(cues){
 const departments=['Director','Stage','Camera','Audio','Lighting','Video','Warehouse'];
 assert(Array.isArray(cues)&&cues.length<=301&&cues.every(c=>c&&named(c.title)&&c.title.length<=140&&
  Array.isArray(c.departments)&&c.departments.length>0&&c.departments.length<=departments.length&&c.departments.every(d=>departments.includes(d))&&
  (c.seconds===undefined||(count(c.seconds)&&c.seconds<=86400))&&
  (c.fixed===undefined||(Number.isSafeInteger(c.fixed)&&c.fixed>=0&&c.fixed<=4102444800000))&&
  (c.speaker===undefined||(text(c.speaker)&&c.speaker.length<=100))&&
  (c.path===undefined||(text(c.path)&&c.path.length<=48))),'Invalid archived rundown.');
}
function validate(db){
 if(db.venues64!=null)list(db.venues64,v=>named(v.name)&&Object.keys(venueFields).every(k=>text(v[k])));
 if(db.tours64!=null){
  const assigned=new Set();
  list(db.tours64,t=>{
   list(t.stops,leg=>{
    if(assigned.has(leg.id))return false;
    assigned.add(leg.id);
    return text(leg.notes)&&count(leg.travel)&&text(leg.route);
   });
   return named(t.name)&&named(t.master)&&t.stops.some(x=>x.id===t.master);
  });
 }
 for(const s of db.shows){
  if(s.queue64!=null)validQueue(s.queue64);
  if(s.rider64!=null)list(s.rider64,r=>named(r.department)&&named(r.name)&&text(r.key)&&count(r.qty)&&['Review','Accepted','Exception'].includes(r.status)&&text(r.note));
  if(s.scenarios64!=null)list(s.scenarios64,m=>named(m.name)&&Object.keys(models).every(k=>amount(m[k])&&(k==='equipment'||k==='transport'||m[k]>=0))&&m.factor>=1&&count(m.people)&&count(m.days),100);
  if(s.venue64!=null)assert(named(s.venue64));
 }
}
function route(db,t){
 const shows=new Map(db.shows.map(s=>[s.id,s]));
 const stops=t.stops.map(leg=>({leg,s:shows.get(leg.id)})).sort((a,b)=>(a.s?.start||'z').localeCompare(b.s?.start||'z'));
 const master=shows.get(t.master);
 let last=null;
 for(const item of stops){
  const {s,leg}=item;
  item.gap=last&&s?.start?Math.round((Date.parse(s.start+'Z')-Date.parse(last+'Z'))/60000)-leg.travel:null;
  last=s?.end||null;
  item.needs=master&&s?master.items.filter(x=>x.qty>(s.items.find(i=>i.key===x.key)?.qty||0)):[];
 }
 return stops;
}
function raise(stop){
 const items=copy(stop.s.items);
 for(const product of stop.needs){
  let row=items.find(i=>i.key===product.key);
  if(!row){row={key:product.key,ordered:0};items.push(row)}
  row.qty=product.qty;row.manual=true;
 }
 return items;
}
function parseRider(input,stock,uid){
 const out=[],values=String(input).replace(/^\uFEFF/,'').split(/\r?\n/);
 let department='General';
 for(let raw of values){
  raw=raw.trim();if(!raw)continue;
  if(/^\[[^\]]+\]$/.test(raw)){department=raw.slice(1,-1).trim();continue}
  const fields=raw.includes('|')?raw.split('|'):raw.includes('\t')?raw.split('\t'):[raw];
  const [dept,name,units,term]=(fields.length===1?[department,raw]:fields).map(v=>v.trim());
  const qty=units?Number(units):0;
  assert(named(dept)&&named(name)&&count(qty)&&fields.length<=4,'Use department | requirement | quantity | product and limit each requirement to 160 characters.');
  const matches=stock.filter(p=>[p.key,p.name].some(x=>x.toLowerCase()===(term||name).toLowerCase()));
  out.push({id:uid(),department:dept,name,qty,key:matches.length===1?matches[0].key:'',status:'Review',note:''});
 }
 assert(out.length>0&&out.length<=500,'Paste between 1 and 500 requirements.');
 return out;
}
function gap(show,r){
 if(!r.key||!r.qty)return null;
 return Math.max(0,r.qty-(show.items.find(x=>x.key===r.key)?.qty||0));
}
function estimate(base,m){
 const labor=m.people*m.rate*(m.regular+m.ot*m.factor);
 const costs=round(base.cost+labor+m.subs*m.subHours+m.equipment+m.transport+m.days*m.daily);
 assert(costs>=0&&Number.isSafeInteger(Math.round(costs*100)),'Review the scenario costs and reductions.');
 const profit=round(m.revenue-costs);
 return {costs,profit,labor:round(labor),change:round(profit-base.profit),margin:m.revenue?round(100*profit/m.revenue):null};
}
function bundle(db,s,board){
 const keys=new Set(s.items.map(i=>i.key));
 const show=Object.fromEntries(['name','project','identity','venue','start','end','items','events','notes','production','budget','brief65','critical65','broadcast65','loadPlan','rider64','scenarios64','network','tileMap','patch','lines','cable'].filter(k=>s[k]!=null).map(k=>[k,copy(s[k])]));
 const live=board?[...(board.current?[board.current]:[]),...board.cues]:[];
 const cues=(live.length?live:(s.queue64||[])).map(c=>Object.fromEntries(['title','departments','path','speaker','seconds','fixed'].filter(k=>c[k]!=null).map(k=>[k,copy(c[k])])));
 validQueue(cues);
 return {format:'tsav-transfer-1',show,stock:db.stock.filter(x=>keys.has(x.key)).map(({key,name,category})=>({key,name,category})),cues,venue:db.venues64?.find(v=>v.id===s.venue64)};
}
function restore(db,pack,uid,validateAll){
 assert(pack?.format==='tsav-transfer-1'&&Array.isArray(pack.stock)&&Array.isArray(pack.cues)&&named(pack.show?.name),'Choose the Booking.json from an extracted production.');
 const safe=bundle({stock:pack.stock},pack.show,null);
 const s={...safe.show,id:uid(),name:safe.show.name.slice(0,145)+' · restored',start:'',end:''};
 for(const item of s.items){
  item.ordered=0;
  if('sourceOrdered' in item)item.sourceOrdered=0;
 }
 validQueue(pack.cues);
 if(pack.cues.length)s.queue64=bundle({stock:[]},{items:[],queue64:pack.cues},null).cues;
 const stock=[...db.stock];
 for(const x of safe.stock){
  const found=stock.find(i=>i.key===x.key);
  if(found)assert(found.name===x.name&&found.category===x.category,'Product ID already refers to a different stock item. Review '+x.name);
  else stock.push(x);
 }
 const candidate={...db,stock,shows:[...db.shows,s]};
 if(pack.venue){
  const v={...pack.venue,id:uid()};
  const prior=db.venues64?.find(o=>o.name===v.name);
  if(!prior)candidate.venues64=[...db.venues64||[],v];
  s.venue64=(prior||v).id;
 }
 validateAll(candidate);
 return {candidate,s};
}

function render(ctx,work,key){
 const {show:s,db,esc:e,uid,ui}=ctx,actions=new Map();
 const confirm64=(title,body,label,fn)=>ctx.confirmAction(title,body,fn,label);
 function button(label,fn,primary=false){
  const id=String(actions.size);actions.set(id,fn);
  return '<button type="button" data-t64="'+id+'"'+(primary?' class="wf-primary"':'')+'>'+e(label)+'</button>';
 }
 const field=(name,label,v='',extra='required maxlength="160"')=>'<label>'+e(label)+'<input name="'+e(name)+'" value="'+e(v)+'" '+extra+'></label>';
 const number=(name,label,v=0,min=0,step=.01)=>field(name,label,v,'required type="number" min="'+min+'" step="'+step+'" max="1000000"');
 const area=(name,title,v='',max=4000)=>'<label class="wide64">'+e(title)+'<textarea name="'+name+'" rows="3" maxlength="'+max+'">'+e(v)+'</textarea></label>';
 const select=(name,title,rows,sel)=>'<label>'+e(title)+'<select name="'+name+'" required>'+rows.map(([id,t])=>'<option value="'+e(id)+'" '+(id===sel?'selected':'')+'>'+e(t)+'</option>').join('')+'</select></label>';
 const ask=(title,html,fn,submit='Save')=>ctx.openDialog(title,'<div class="wf-fields">'+html+'</div>',submit,v=>{
  assert(ctx.db===db&&s===ctx.show,'Reopen after the booking update.');
  fn(v);document.getElementById('modal').close();ctx.save();
 });
 const head=(title,body,buttons='')=>'<div class="wf-head"><div><h2>'+e(title)+'</h2><p>'+e(body)+'</p></div><div>'+buttons+'</div></div>';
 const cards=arr=>'<div class="wf-tiles">'+arr.map(([a,b])=>'<div><span>'+e(a)+'</span><strong>'+e(b)+'</strong></div>').join('')+'</div>';
 const table=(headers,rows,ops)=>'<div class="wf-table"><table><thead><tr>'+headers.map(h=>'<th>'+e(h)+'</th>').join('')+(ops?'<th>Actions</th>':'')+'</tr></thead><tbody>'+rows.map((r,i)=>'<tr>'+r.map(v=>'<td>'+e(v??'—')+'</td>').join('')+(ops?'<td>'+ops(i)+'</td>':'')+'</tr>').join('')+'</tbody></table></div>';
 const exportRows=(name,head,rows)=>button('Export CSV',()=>ctx.csv(name+'.csv',[head,...rows]));
 const project=db.stock.reduce((m,x)=>m.set(x.key,x.name),new Map());
 const chooseShow=()=>'<p>Create or select a booking to continue.</p>';
 let html='';
 if(key==='tour64'){
  const tours=db.tours64||[],taken=new Set(tours.flatMap(t=>t.stops.map(x=>x.id)));
  const leg=id=>({id,route:'',travel:0,notes:''});
  const create=s&&!taken.has(s.id)?button('New tour',()=>ask('Create a tour',field('name','Tour name',s.name)+'<p>The selected booking becomes the master for shared equipment minimums.</p>',v=>{
   assert(named(v.name));(db.tours64??=[]).push({name:v.name.trim(),id:uid(),master:s.id,stops:[leg(s.id)]});
  }),true):'';
  html=head('Multi-city tours','Link one booking per stop. Date changes and local equipment remain with that booking.',create);
  if(!tours.length)html+='<p>Select a master booking, then create a tour. Add each city as a separate booking in Calendar.</p>';
  const open=leg=>ctx.select(leg.id);
  for(const t of tours){
   const available=db.shows.filter(v=>!taken.has(v.id));
   const rows=route(db,t),master=db.shows.find(m=>m.id===t.master);
   const edit=a=>ask(a?'Edit stop':'Add stop',(a?'':select('id','Booking',available.map(v=>[v.id,v.name+' · '+(v.venue||'Venue pending')]),s?.id))+field('route','Incoming travel route',a?.route,'maxlength="160"')+number('travel','Travel minutes',a?.travel,0,1)+area('notes','Venue-specific changes',a?.notes),v=>{
    const value={route:v.route,travel:+v.travel,notes:v.notes};if(a)Object.assign(a,value);else t.stops.push({...value,id:v.id});
   });
   const header=['Booking','Venue','Checkout','Incoming route','Travel min','Free min after travel','Gear below master','Local changes'];
   const data=rows.map(({s:x,leg:l,gap,needs})=>[(x?.name||'Missing booking')+(t.master===l.id?' · master':''),x?.venue,x?.start,l.route,l.travel,gap,needs.length,l.notes]);
   html+='<section>'+head(t.name,master?'Minimums from '+master.name+'. Negative minutes flag an overlap. Use a common time zone for travel.':'Master missing. Select a replacement.',(available.length?button('Add stop',()=>edit(null),true):'')+exportRows('Tour',header,data)+button('Dissolve',()=>confirm64('Dissolve tour?', 'The bookings and stock reservations remain intact.','Dissolve',()=>{db.tours64=tours.filter(x=>x!==t);ctx.save()})))+
    cards([['Stops',rows.length],['Travel minutes',rows.reduce((a,r)=>a+r.leg.travel,0)],['Overlaps',rows.filter(r=>r.gap<0).length],['Stops below master',rows.filter(r=>r.needs.length).length]])+
    table(header,data,i=>{
     const row=rows[i],l=row.leg;
     return (row.s?button('Select',()=>open(l))+button('Edit',()=>edit(l)):'')+(row.s&&l.id!==t.master?button('Set master',()=>confirm64('Change tour master?',row.s.name+' will set future minimums. Existing pulls remain unchanged.','Set master',()=>{t.master=l.id;ctx.save()})):'')+
     (row.needs.length?button('Review gear',()=>confirm64('Raise minimum quantities?',row.needs.map(x=>(project.get(x.key)||x.key)+' → '+x.qty).join(' · ')+'. Review availability after applying.','Apply',()=>{row.s.items=raise(row);ctx.save()})):'')+
     (l.id!==t.master?button('Detach',()=>confirm64('Detach booking?','The booking remains on the calendar.','Detach',()=>{t.stops=t.stops.filter(x=>x!==l);ctx.save()})):'');
    })+'</section>';
  }
 }
 if(key==='venues64'){
  const venues=db.venues64||[];
  const edit=v=>ask(v?'Update venue':'Register venue',field('name','Venue name',v?.name??s?.venue??'')+Object.entries(venueFields).map(([k,t])=>area(k,t,v?.[k])).join(''),values=>{
   values.name=values.name.trim();
   assert(named(values.name)&&!venues.some(o=>o!==v&&o.name.toLowerCase()===values.name.toLowerCase()),'Choose a unique venue name.');
   if(v)Object.assign(v,values);else (db.venues64??=[]).push({...values,id:uid()});
  });
  html=head('Venue library','Keep venue facts across bookings. Link the selected booking to a site to retain its layout history.',button('Register venue',()=>edit(),true));
  if(!venues.length)html+='<p>Record room dimensions, site contacts, loading restrictions and approved document references.</p>';
  for(const v of venues){
   const past=db.shows.filter(x=>x.venue64===v.id||(!x.venue64&&x.venue===v.name)).sort((a,b)=>(b.start||'').localeCompare(a.start||''));
   html+='<section>'+head(v.name,s?.venue64===v.id?'Linked to selected booking':past.length+' booking(s)',button('Edit venue',()=>edit(v))+(s?button('Link booking',()=>confirm64('Use this venue?',s.name+' will be linked to '+v.name+'. This updates the venue name only.','Link',()=>{s.venue64=v.id;s.venue=v.name;ctx.save()})):'')+(!past.length?button('Remove',()=>confirm64('Remove venue?',v.name,'Remove',()=>{db.venues64=venues.filter(x=>x!==v);ctx.save()})):''));
   html+='<div class="venue64">'+Object.entries(venueFields).map(([k,t])=>'<div><small>'+e(t)+'</small><p>'+e(v[k]||'—')+'</p></div>').join('')+'</div>'+
    table(['Booking','Start','Layout file','Notes'],past.map(x=>[x.name,x.start,x.project,x.notes]),i=>button('Select',()=>ctx.select(past[i].id)))+'</section>';
  }
 }

 if(key==='rider64'){
  const input=txt=>ask('Import technical rider','<p>One requirement per line. Use [Audio] for a section or Department | Requirement | Quantity | Product for a stock comparison. Tab-separated rows also work.</p>'+area('text','Rider requirements',txt,65000),v=>{
   const rows=parseRider(v.text,db.stock,uid);assert((s.rider64?.length||0)+rows.length<=2000,'Split large riders.');
   (s.rider64??=[]).push(...rows);
  },'Import requirements');
  const rows=s?.rider64||[];
  const headers=['Department','Requirement','Target','Stock item','Planned','Missing','Decision','Resolution'];
  const data=rows.map(r=>[r.department,r.name,r.qty||null,project.get(r.key),r.key?s.items.find(x=>x.key===r.key)?.qty||0:null,gap(s,r),r.status,r.note]);
  html=head('Technical rider','Compare requirements against planned quantities. Confirm stock availability in Warehouse.',s?button('Open text file',async()=>{const f=await ctx.pick('txt');if(f)input(await f.text())})+button('Paste rider',()=>input(''),true)+exportRows('Rider',headers,data):'');
  if(!s)html+=chooseShow();
  else{
   html+=cards([['Requirements',rows.length],['Open',rows.filter(r=>r.status==='Review').length],['Below target',rows.filter(r=>gap(s,r)>0).length],['Exceptions',rows.filter(r=>r.status==='Exception').length]]);
   html+=table(headers,data,i=>{
    const r=rows[i],prior=s.production?.tasks.find(t=>t.id===r.task);
    return button('Review',()=>ask('Review requirement',field('department','Department',r.department)+field('name','Requirement',r.name)+
     number('qty','Required count',r.qty,0,1)+select('key','Linked stock',[['-','Manual check'],...project],project.has(r.key)?r.key:'-')+
     select('status','Decision',['Review','Accepted','Exception'].map(x=>[x,x]),r.status)+area('note','Owner / agreed alternative',r.note),v=>{
      assert(named(v.name)&&named(v.department),'Name the department and requirement.');
      const next={...r,...v,qty:+v.qty,key:v.key==='-'?'':v.key};
      assert(v.status!=='Accepted'||!(gap(s,next)>0),'Resolve the missing items or record an exception.');
      assert(v.status!=='Exception'||v.note.trim(),'Record the agreed exception.');
      Object.assign(r,next);
      if(prior){prior.name=r.name;prior.department=r.department}
     }))+(prior?button(prior.done?'Task complete':'View task',()=>ctx.go('ready')):button('Assign task',()=>ask('Create readiness task',field('who','Assign to'),v=>{
       const prod=s.production??=root.TSAVOperations.localProduction();
       r.task=uid();prod.tasks.push({id:r.task,name:r.name,department:r.department,who:v.who,due:'',requires:[],done:false,local:true});
     })))+button('Remove',()=>confirm64('Remove requirement?','Existing readiness tasks will remain.','Remove',()=>{s.rider64=rows.filter(x=>x!==r);ctx.save()}));
   });
   if(!rows.length)html+='<p>Try a line such as Video | Two stage monitors | 2 | Confidence monitor</p>';
  }
 }
 if(key==='margin64'){
  if(!s)html=chooseShow();
  else{
   const base=root.TSAVOperations.summary(db,s),plans=s.scenarios64||[];
   function edit(m){
    const initial={revenue:base.revenue,factor:1.5,...m};
    const form=ask(m?'Edit scenario':'New scenario',field('name','Option name',m?.name)+Object.entries(models).map(([k,t])=>number(k,t,initial[k]??0,['equipment','transport'].includes(k)?-1000000:k==='factor'?1:0,['people','days'].includes(k)?1:.01)).join('')+
     '<p class="wide64" data-forecast></p>',v=>{
      const n={id:m?.id||uid(),name:v.name.trim(),...Object.fromEntries(Object.keys(models).map(k=>[k,+v[k]]))};
      assert(named(n.name)&&!!(m||plans.length<100),'Name the scenario. Save up to 100 options.');
      estimate(base,n);
      if(m)Object.assign(m,n);else (s.scenarios64??=[]).push(n);
     });
    form.oninput=()=>{
     const target=form.querySelector('[data-forecast]');
     try{const v=estimate(base,Object.fromEntries([...new FormData(form)].map(([k,x])=>[k,+x])));
      target.textContent='Cost '+cash(v.costs)+' · Profit '+cash(v.profit)+' · Change '+cash(v.change);}
     catch(err){target.textContent=err.message}
    };form.oninput();
   }
   const rows=plans.map(m=>{try{const p=estimate(base,m);return [m.name,cash(m.revenue),cash(p.labor),cash(p.costs),cash(p.profit),p.margin==null?'—':p.margin+'%',cash(p.change)]}catch{return [m.name,'Review inputs','—','—','—','—','—']}});
   const h=['Option','Revenue','Added crew','Total cost','Profit','Margin','Change'];
   html=head('Profit scenarios','Compare equipment swaps, subcontractors, travel and extra time against the current budget. Enter signed changes to equipment and transport. Other costs are additions.',button('New scenario',()=>edit(),true)+exportRows('Scenarios',h,rows))+
    cards([['Current sale',cash(base.revenue)],['Current cost',cash(base.cost)],['Current profit',cash(base.profit)],['Current margin',base.margin==null?'—':round(base.margin)+'%']])+
    table(h,rows,i=>button('Edit',()=>edit(plans[i]))+button('Remove',()=>confirm64('Remove scenario?',plans[i].name,'Remove',()=>{plans.splice(i,1);ctx.save()})))+
    '<p>These comparisons recalculate when the live budget changes. A scenario leaves the signed quote, booking and original budget unchanged.</p>';
  }
 }
 if(key==='package64'){
  const online=ctx.session?.id.startsWith('server:');
  const restoreBook=async()=>{
   const file=await ctx.pick('json');if(!file)return;
   const pack=JSON.parse(await file.text());
   const next=restore(db,pack,uid,ctx.validate);
   confirm64('Import as a new booking?',next.s.name+' · '+next.s.items.length+' stock lines. Dates and ordered quantities will be cleared. Check event times, budget and room links before reserving gear.','Import',()=>{
    assert(ctx.db===db,'Reopen after the shared update.');
    Object.assign(db,next.candidate);ctx.show=next.s;ctx.save('Restored booking. Review the equipment and assign dates.');
   });
  };
  const build=async()=>{
   assert(ctx.idle(),'Finish saving first.');
   const current=online?await root.TSAVServer.live(ctx.session.id,{op:'poll',show:s.id}):null;
   assert(ctx.show===s&&ctx.idle(),'Booking changed. Try again.');
   const data=bundle(db,s,current?.board);
   const name=await ctx.download('Production-transfer.json',new Blob([JSON.stringify(data)],{type:'application/json'}));
   if(name)await ctx.call('package',{name});
  };
  const load=async()=>{
   assert(online,'Connect to the production server first.');
   const id=ctx.session.id,show=s.id;
   const poll=await root.TSAVServer.live(id,{op:'poll',show});
   assert(!poll.board.current&&!poll.board.cues.length,'Use an empty rundown. Existing calls are preserved.');
   await root.TSAVServer.live(id,{op:'add',show,version:poll.version,nonce:uid(),cues:s.queue64.slice(-300).map(c=>({...c,fixed:0}))});
   ctx.toast('Rundown restored with no live calls or protected starts.');
  };
  html=head('Portable production','Create a verified ZIP for another Windows workstation. Use only approved materials. The transfer contains internal production and budget information.')+
   '<section>'+head('1 · Create a package',s?'Save your room first. Choose its .tsav file and a dedicated folder of models, media, drawings and documentation. Review the file count.':'Select a source booking.',s?button('Create package',build,true):'')+
    cards([['Selected booking',s?.name||'—'],['Linked room',s?.project||'Choose file'],['Stock lines',s?.items.length??0],['Rundown',online?'Server snapshot':s?.queue64?.length?'Archived':'Room timeline']])+
    '<p>Includes the current and upcoming server cues when connected. Live devices, access keys, messages and other bookings remain outside the archive. The transfer JSON is also saved in Exports.</p></section>'+
    '<section>'+head('2 · Verify and restore','Select a trusted ZIP and destination. The restore utility checks each file and creates a separate folder. Copy the room to your shows folder and relink any external assets.',button('Restore package',()=>ctx.call('package',{name:'restore'})))+'</section>'+
    '<section>'+head('3 · Import the booking','Choose Booking.json in the restored folder. A new undated booking preserves existing stock counts. Review the schedule before assigning dates.',button('Import booking',restoreBook))+
    (s?.queue64?.length?head('Rundown · '+s.queue64.length+' cues','A connected desk can restore these cues into an empty rundown. Recheck fixed start times manually.',button('Restore cues',()=>confirm64('Load the rundown?',s.queue64.length===301?'All 300 upcoming cues will be loaded. The previous current cue stays in the archive. No GO will fire.':'This queues the archived cues without starting playback or sending GO.','Queue cues',()=>load().catch(e=>ctx.toast(e.message))))):'')+'</section>';
 }
 work.innerHTML='<div class="wf63 tour64">'+html+'</div>';
 work.onclick=async event=>{
  const target=event.target.closest('[data-t64]');if(!target||target.disabled)return;
  target.disabled=true;
  try{await actions.get(target.dataset.t64)()}catch(err){ctx.toast(err.message)}finally{target.disabled=false}
 };
}
const api={validate,route,parseRider,estimate,bundle,restore,raise,gap,render};
if(typeof module!=='undefined')module.exports=api;
root.TSAVTour64=api;
})(globalThis);
