// Coordinates in the room snapshot are metres. Store persistent place IDs in
// the show plan, independent of guest order or the order of the scene array.
(function(root){
'use strict';
const Inventory=root.TSAVInventory||require('./inventory.js');
const Units=root.TSAVUnits||require('./units.js');
const e=s=>String(s??'').replace(/[<>&"']/g,c=>({'<':'&lt;','>':'&gt;','&':'&amp;','"':'&quot;',"'":'&#39;'}[c]));
const check=(ok,message)=>{if(!ok)throw Error(message)};
const value=x=>Number.isFinite(x)?x:0;
const mm=n=>Math.round(value(n)*1000);
const key=(zone,x,y,z)=>JSON.stringify([zone,mm(x),mm(y),mm(z)]);
const string=s=>typeof s==='string'&&s.length<=180;
function point(d,x,y,z){
  const a=value(d.yaw)*Math.PI/180,c=Math.cos(a),s=Math.sin(a),dx=x-d.x,dy=y-d.y;
  return {zone:d.id,local:key(d.id,c*dx+s*dy,-s*dx+c*dy,z-value(d.z)),world:key(d.id,x,y,z),x,y,z};
}
function validate(data){
  check(data && Array.isArray(data.places)&&data.places.length<=80000&&Number.isSafeInteger(data.next)&&data.next>0,'Invalid seating register.');
  const seen=new Set();
  for(const p of data.places){
    check(p&&/^[ST]\d{4,10}$/.test(p.id)&&!seen.has(p.id)&&string(p.local)&&string(p.world)&&string(p.guest),'Invalid or duplicate seat.');
    seen.add(p.id);
  }
  check([20,25,48,50,75,96,100,150,200,250,500].includes(data.scale),'Select a print scale.');
}
function reconcile(scene,prior){
  const data=prior||{places:[],next:1,scale:100,datum:''};
  validate(data);
  const slots=[],tables=[];
  for(const d of scene.devices){
    if(!Array.isArray(d.seats)||d.part)continue;
    const n=Math.max(0,Math.floor(+d.seatsPerTable||0));
    let table;
    for(let i=0;i+2<d.seats.length;i+=3){
      const [x,y,z]=d.seats.slice(i,i+3);
      check([x,y,z].every(Number.isFinite),'Check chair coordinates.');
      if(n&&(i/3)%n===0){table={d,items:[]};tables.push(table)}
      const slot={...point(d,x,y,z),type:'S',section:d.name,table};
      slots.push(slot);table?.items.push(slot);
    }
  }
  for(const t of tables){
    const mean=k=>t.items.reduce((a,r)=>a+r[k],0)/t.items.length;
    const table={...point(t.d,mean('x'),mean('y'),mean('z')),type:'T',section:t.d.name};
    slots.push(table);
    for(const item of t.items)item.table=table;
  }
  const seen=new Set(),used=new Set(),old=new Map(data.places.map(p=>[p.id,p]));
  // Match rigid moves first. Ambiguous or missing locations stay unassigned.
  for(const field of ['local','world']){
    const byPosition=new Map(),counts=new Map();
    for(const p of data.places)if(!used.has(p.id)){
      const k=p.id[0]+p[field];byPosition.set(k,byPosition.has(k)?null:p);
    }
    for(const s of slots)if(!s.id){const k=s.type+s[field];counts.set(k,(counts.get(k)||0)+1)}
    for(const s of slots)if(!s.id){
      const k=s.type+s[field],p=byPosition.get(k);
      if(counts.get(k)===1&&p){s.id=p.id;s.guest=p.guest;used.add(p.id)}
    }
  }
  // Rebuilding a seating block may replace the actor and its ID. Recover a
  // place only if that section is gone and the exact point is unambiguous.
  const zones=new Set(slots.map(s=>s.zone)), orphaned=new Map(), remaining=new Map();
  function absolute(type,world){
    const coords=JSON.parse(world);
    check(Array.isArray(coords)&&coords.length===4&&coords.slice(1).every(Number.isFinite),'Invalid place coordinates.');
    return [coords[0],type+JSON.stringify(coords.slice(1))];
  }
  for(const p of data.places)if(!used.has(p.id)){
    const [zone,k]=absolute(p.id[0],p.world);
    if(!zones.has(zone))orphaned.set(k,orphaned.has(k)?null:p);
  }
  if(orphaned.size){
    for(const s of slots){
      const [,k]=absolute(s.type,s.world);
      remaining.set(k,remaining.has(k)?null:s);
    }
    for(const [k,p] of orphaned){
      const s=remaining.get(k);
      if(s&&!s.id&&p){s.id=p.id;s.guest=p.guest;used.add(p.id)}
    }
  }
  let next=data.next;
  for(const s of slots)if(!s.id){
    do{s.id=s.type+String(next++).padStart(4,'0')}while(old.has(s.id)||seen.has(s.id));
    seen.add(s.id);s.guest='';
  }
  const exceptions=data.places.filter(p=>p.guest&&!used.has(p.id));
  const places=[...slots.map(({id,guest,world,local})=>({id,guest,world,local})),...exceptions];
  const state={places,next,datum:typeof data.datum==='string'?data.datum:'',scale:data.scale};
  validate(state);
  return {state,slots,exceptions};
}
function importAssignments(model,text){
  const [header,...rows]=Inventory.parse(text);
  check(header&&rows.length&&rows.length<=80000,'Choose a seat CSV with a header and at least one row.');
  const columns=header.map(v=>v.trim().toLowerCase()),id=columns.findIndex(v=>['id','place','seat id','seat'].includes(v));
  const name=columns.findIndex(v=>['guest','name','assignment'].includes(v));
  check(id>=0&&name>=0,'Use Place and Guest columns. Export the template for current IDs.');
  const available=new Set(model.slots.map(s=>s.id)),updates=new Map();
  for(const row of rows){
    const k=(row[id]||'').trim().toUpperCase(),guest=row[name]?.trim();
    check(available.has(k)&&!updates.has(k),'Unknown or repeated place '+k+'. No assignments changed.');
    check(string(guest),'Include a guest column, with up to 180 characters per row.');
    updates.set(k,guest);
  }
  return {...model.state,places:model.state.places.map(p=>updates.has(p.id)?{...p,guest:updates.get(p.id)}:p)};
}
function assign(model,id,name,from=''){
  check(string(name),'Guest names may contain up to 180 characters.');
  check(model.slots.some(s=>s.id===id),'Select a current seat or table.');
  if(from){
    check(model.exceptions.some(p=>p.id===from)&&from[0]===id[0],'Choose a matching seat or table for this exception.');
    check(!model.slots.find(s=>s.id===id)?.guest,'That place is occupied. Pick an empty one.');
  }
  return {...model.state,places:model.state.places.filter(p=>p.id!==from).map(p=>p.id===id?{...p,guest:name.trim()}:p)};
}
function geometry(scene,model){
  const u=Units.forScene({scene}),r=scene.room||{},w=r.width>0?r.width:20,d=r.depth>0?r.depth:30;
  const room={id:'',name:'Room center',x:value(r.cx),y:value(r.cy),z:0,width:w,depth:d};
  const equipment=scene.devices.filter(p=>!p.part&&p.key!=='venue'&&p.category!=='Audience'&&!p.seats&&!String(p.id||'').endsWith(' / tables')&&
    [p.x,p.y].every(Number.isFinite)).map(p=>({...p,z:value(p.z)}));
  const stage=equipment.find(p=>p.key==='stage:assembly');
  const datum=equipment.find(p=>p.id===model.state.datum)||room;
  const dimension=(v)=>u.fmt(v,'length',3);
  const offset=p=>[dimension(p.y-datum.y),dimension(p.x-datum.x),dimension(p.z-datum.z)];
  const items=equipment.map((p,i)=>({...p,ref:String(i+1).padStart(2,'0')}));
  return {room,items,stage,datum,offset,dimension};
}
function drawing(scene,model,{selected='',print=false,labels=true}={}){
  const {room:r,items,datum,dimension}=geometry(scene,model);
  const scale=model.state.scale,k=1000/scale;
  // Page and viewBox use the same numerical millimetres. Labels and strokes
  // are paper dimensions, with a physical calibration line at the bottom.
  let left=r.y-r.width/2,right=r.y+r.width/2,top=r.x-r.depth/2,bottom=r.x+r.depth/2;
  for(const p of [...items,...model.slots]){
    const radius=Math.hypot(value(p.width),value(p.depth))/2;
    left=Math.min(left,p.y-radius);right=Math.max(right,p.y+radius);
    top=Math.min(top,p.x-radius);bottom=Math.max(bottom,p.x+radius);
  }
  const X=y=>+(22+(y-left)*k).toFixed(3),Y=x=>+(27+(x-top)*k).toFixed(3);
  const width=Math.ceil(Math.max(155,X(right)+22)),height=Math.ceil(Y(bottom)+37);
  const a=X(r.y-r.width/2),b=Y(r.x-r.depth/2),W=r.width*k,H=r.depth*k;
  const line=(x,y,x2,y2,extra='')=>'<path d="M'+x+' '+y+'L'+x2+' '+y2+'" stroke="#557289" stroke-width=".23" '+extra+'/>';
  const label=(x,y,t,size=3)=>'<text x="'+x+'" y="'+y+'" font-size="'+size+'" fill="#133950" text-anchor="middle">'+e(t)+'</text>';
  let svg='<svg xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Scaled plan" width="'+width+'mm" height="'+height+'mm" viewBox="0 0 '+width+' '+height+'" font-family="Segoe UI, sans-serif">'+
    '<rect width="100%" height="100%" fill="white"/>'+label(width/2,9,String(scene.name||'Room').slice(0,34)+'   /   1:'+scale,4)+
    '<rect x="'+a+'" y="'+b+'" width="'+W+'" height="'+H+'" fill="#f3f7f9" stroke="#355571" stroke-width=".5"/>'+
    line(a,b-5,a+W,b-5)+line(a,b-7,a,b-1)+line(a+W,b-7,a+W,b-1)+label(a+W/2,b-7,dimension(r.width))+
    line(a-5,b,a-5,b+H)+line(a-7,b,a-1,b)+line(a-7,b+H,a-1,b+H)+'<g transform="translate('+(a-7)+' '+(b+H/2)+') rotate(-90)">'+label(0,0,dimension(r.depth))+'</g>';
  for(const p of items){
    const x=X(p.y),y=Y(p.x),w=value(p.width)*k,h=value(p.depth)*k;
    svg+='<g><title>'+e(p.name)+'</title>';
    if(w>0&&h>0)svg+='<rect data-ref="'+p.ref+'" x="'+(x-w/2)+'" y="'+(y-h/2)+'" width="'+w+'" height="'+h+'" transform="rotate('+(-value(p.yaw))+' '+x+' '+y+')" fill="#c6dceb" fill-opacity=".65" stroke="#22648b" stroke-width=".28"/>';
    else svg+='<circle cx="'+x+'" cy="'+y+'" r=".8" fill="#225579"/>';
    if(labels)svg+=label(x,y+(w&&h?1:-1.5),p.ref,2.65);
    svg+='</g>';
  }
  for(const p of model.slots){
    const t=p.type==='T',radius=(t?.59:.21)*k;
    svg+='<g'+(print?'':' data-place="'+p.id+'"')+'><title>'+e(p.id+' '+p.section+(p.guest?' · '+p.guest:''))+'</title>'+
      '<circle cx="'+X(p.y)+'" cy="'+Y(p.x)+'" r="'+radius+'" fill="'+(selected===p.id?'#ff912b':p.guest?'#168868':t?'#aac8d7':'#dae4ea')+'" stroke="#486880" stroke-width=".17"/>'+
      (labels&&radius>=3?label(X(p.y),Y(p.x)+.6,p.id,Math.min(2,radius*.5)):'')+'</g>';
  }
  const x=X(datum.y),y=Y(datum.x);
  svg+=line(x,17,x,height-27,'stroke-dasharray="2 1"')+line(15,y,width-15,y,'stroke-dasharray="2 1"')+
    '<circle cx="'+x+'" cy="'+y+'" r="1.8" fill="none" stroke="#c6650e" stroke-width=".6"/>'+
    label(width/2,height-21,'Datum · '+String(datum.name).slice(0,40)+'   /   right +Y, down +X')+
    line(15,height-12,115,height-12)+line(15,height-14,15,height-10)+line(115,height-14,115,height-10)+label(65,height-14,'100 mm print check · use actual size')+'</svg>';
  return {svg,width,height};
}
function seatRows(model,scene){
  const g=geometry(scene,model);
  return [['Place','Guest','Table','Section','Right (+Y)','Down (+X)','Elevation (+Z)'],
    ...model.slots.map(p=>[p.id,p.guest,p.table?.id||'',p.section,...g.offset(p)])];
}
function exportPlan(scene,m,labels){
  const {svg,width,height}=drawing(scene,m,{labels,print:true});
  return '<title>Installation plan</title><style>@page{size:'+width+'mm '+height+'mm;margin:0}body{margin:0}svg{display:block}</style>'+svg;
}
function exceptionSheet(scene,m){
  return '<title>Guest seating exceptions</title><style>body{font:14px system-ui;color:#153351}td,th{text-align:left;padding:8px;border-bottom:1px solid #d0deea}table{width:100%}</style>'+
    '<h1>'+e(scene.name)+' · Seating exceptions</h1><p>'+m.exceptions.length+' placements to review</p><table><thead><tr><th>Former place</th><th>Guest / group</th><th>New place</th></tr></thead><tbody>'+
    m.exceptions.map(p=>'<tr><td>'+p.id+'</td><td>'+e(p.guest)+'</td><td></td></tr>').join('')+'</tbody></table>';
}
function render(el,ctx){
  const scene=ctx.scene;
  let selected='',from='',filter='',labels=true,zoom=1;
  const $=q=>el.querySelector(q);
  let m;
  try{m=reconcile(scene,ctx.state.floor)}
  catch(err){el.textContent=err.message;return}
  if(!ctx.state.floor)m.state.datum=scene.devices.find(p=>p.key==='stage:assembly')?.id||'';
  function persist(next=m.state){
    validate(next);ctx.state.floor=next;ctx.save();m=reconcile(scene,next);
  }
  function tag(k,name,tone=''){return '<button type="button" class="'+tone+'" data-floor="'+k+'">'+name+'</button>'}
  const html=(name,s)=>ctx.download(name+'.html',new Blob([s],{type:'text/html'}));
  const table=rows=>'<div class="fp-scroll"><table><thead><tr>'+rows[0].map(c=>'<th>'+e(c)+'</th>').join('')+'</tr></thead><tbody>'+
    rows.slice(1).map(r=>'<tr>'+r.map(c=>'<td>'+e(c)+'</td>').join('')+'</tr>').join('')+'</tbody></table></div>';
  const option=(id,name,value)=>'<option value="'+e(id)+'"'+(id===value?' selected':'')+'>'+e(name)+'</option>';
  const find=()=>m.slots.find(p=>p.id===selected);
  function draw(){
    const g=geometry(scene,m),plan=drawing(scene,m,{selected,labels}),chosen=find(),waiting=m.exceptions.find(p=>p.id===from);
    const tally=m.slots.filter(s=>s.type==='S').length;
    const positions=[['Ref','Object','Right (+Y)','Down (+X)','Elevation','Width','Depth','Yaw'],
      ...g.items.map(p=>[p.ref,p.name,...g.offset(p),p.width?g.dimension(p.width):'Point',p.depth?g.dimension(p.depth):'Point',value(p.yaw).toFixed(1)+'°'])];
    el.innerHTML='<div class="fp"><header><div><h1>Floor plan</h1><p class="muted">'+tally+' seats · '+(m.slots.length-tally)+' tables · '+
      m.slots.filter(p=>p.guest).length+' assignments · '+m.exceptions.length+' exceptions</p></div><div class="row">'+
      tag('coords','Set-out CSV')+tag('print','Export scaled plan','primary')+'</div></header>'+
      '<div class="fp-grid"><article class="card"><div class="row"><label>Datum<select name="datum">'+option('','Room center',g.datum.id)+
      g.items.map(p=>option(p.id,p.ref+'  '+p.name,g.datum.id)).join('')+'</select></label><label>Scale<select name="scale">'+
      [20,25,48,50,75,96,100,150,200,250,500].map(n=>option(n,'1:'+n,m.state.scale)).join('')+'</select></label>'+
      tag('out','−')+tag('in','+')+tag('toggle',labels?'Hide references':'Show references')+'</div>'+
      (scene.room?.estimated?'<p class="fp-alert">Room bounds are estimated. Verify the venue before set-out.</p>':'')+
      (m.state.datum!==g.datum.id?'<p class="fp-alert">Previous datum missing. Room center shown. Confirm a datum before export.</p>':'')+
      '<div class="fp-plan"><div style="width:'+zoom*100+'%">'+plan.svg+'</div></div>'+
      '<p class="muted">Sheet '+plan.width+' × '+plan.height+' mm. Print the exported HTML at 100% with no margins. Verify the 100 mm line. Dimensions use object origins. Points show unmeasured footprints.</p>'+
      '<h3>Set-out from '+e(g.datum.name)+'</h3>'+table(positions)+'</article>'+
      '<article class="card"><h2>Guest seating</h2><p>Select a place on the drawing or search below. Green places are assigned.</p>'+
      '<div class="row">'+tag('template','Seating CSV')+tag('import','Import CSV')+tag('exceptions','Print exceptions')+'</div>'+
      '<p class="muted">Use the Place and Guest columns. S identifies seats and T identifies tables. A blank Guest clears that place.</p>'+
      (m.exceptions.length?'<details class="fp-alert" open><summary>'+m.exceptions.length+' to reassign</summary><div class="fp-scroll">'+m.exceptions.map(p=>
       '<div class="row"><button data-ex="'+p.id+'">'+e(p.id+' · '+p.guest)+'</button><button data-drop="'+p.id+'" class="small">Dismiss</button></div>').join('')+'</div></details>':'')+
      (waiting?'<p class="fp-alert">Choose an empty '+(from[0]==='S'?'seat':'table')+' for '+e(waiting.guest)+'. '+tag('cancel','Cancel move')+'</p>':'')+
      (chosen?'<form class="fp-edit"><label>'+e([chosen.id,chosen.table?.id,chosen.section].filter(Boolean).join(' · '))+
       '<input name="guest" autocomplete="off" maxlength="180" placeholder="Guest or group" value="'+e(waiting?.guest||chosen.guest)+'"'+(waiting?' readonly':'')+'></label>'+
       '<button class="primary">'+(waiting?'Move here':'Save place')+'</button></form>':'')+
      '<input type="search" aria-label="Search places" placeholder="Find a seat, table, guest or section" value="'+e(filter)+'">'+
      '<div class="fp-list fp-scroll"></div></article></div></div>';
    function list(){
      const q=filter.toLowerCase().trim();
      const found=m.slots.filter(p=>[p.id,p.guest,p.section,p.table?.id].join(' ').toLowerCase().includes(q));
      $('.fp-list').innerHTML='<p class="muted">'+found.length+' matches'+(found.length>100?' · first 100':'')+'</p>'+found.slice(0,100).map(p=>'<button data-place="'+p.id+'" aria-pressed="'+(selected===p.id)+'"><strong>'+e(p.id)+'</strong><span>'+e(p.guest||'Unassigned')+'</span><small>'+e(p.table?.id||p.section)+'</small></button>').join('');
    }
    list();
    $('input[type=search]').oninput=ev=>{filter=ev.target.value;list()};
    const redraw=()=>{
      const positions=['.fp-plan','.fp-list'].map(sel=>[$(sel).scrollLeft,$(sel).scrollTop]);
      draw();
      ['.fp-plan','.fp-list'].forEach((sel,i)=>{$(sel).scrollLeft=positions[i][0];$(sel).scrollTop=positions[i][1]});
    };
    const edit=$('.fp-edit');
    if(edit)edit.onsubmit=ev=>{
      ev.preventDefault();
      try{persist(assign(m,selected,edit.elements.guest.value,from));from='';redraw();ctx.toast('Place saved in the plan. Save the room to keep it.')}
      catch(err){ctx.toast(err.message)}
    };
    el.onchange=ev=>{
      if(!ev.target.matches('select'))return;
      const {name,value}=ev.target;
      persist({...m.state,[name]:name==='datum'?value:Number(value)});redraw();
    };
    el.onclick=async ev=>{
      try{
        const b=ev.target.closest('[data-floor],[data-place],[data-ex],[data-drop]');if(!b)return;
        const a=b.dataset.floor;
        if(b.dataset.place){selected=b.dataset.place;redraw();$('.fp-edit input')?.focus({preventScroll:true});return}
        if(b.dataset.ex){from=b.dataset.ex;selected='';redraw();return}
        if(b.dataset.drop){
          persist({...m.state,places:m.state.places.filter(p=>p.id!==b.dataset.drop)});
          if(from===b.dataset.drop)from='';redraw();return;
        }
        if(a==='cancel'){from='';redraw();return}
        if(a==='in'||a==='out'){zoom=Math.max(1,Math.min(12,zoom*(a==='in'?1.5:1/1.5)));redraw();return}
        if(a==='toggle'){labels=!labels;redraw();return}
        if(['print','coords','template'].includes(a))check(m.state.datum===g.datum.id,'Choose a new datum before exporting.');
        if(a==='coords')return ctx.csv('Set-out.csv',[['Datum',g.datum.name],...positions]);
        if(a==='print')return html('Floor-plan',exportPlan(scene,m,labels));
        if(a==='template'){persist();return ctx.csv('Guest-seating.csv',seatRows(m,scene))}
        if(a==='exceptions')return html('Guest-exceptions',exceptionSheet(scene,m));
        if(a==='import'){
          const prior=ctx.state.floor,file=await ctx.pick('csv');
          if(!file)return;
          check(file.size<16000000,'Choose a CSV under 16 MB.');
          const s=await file.text();
          check(el.isConnected&&ctx.scene===scene&&ctx.state.floor===prior,'The plan changed. Open Floor plan and import again.');
          persist(importAssignments(m,s));selected=from='';redraw();ctx.toast('Guest list imported. Save the room to keep changes.');
        }
      }catch(err){ctx.toast(err.message)}
    };
  }
  draw();
}
function review(page){
  check(page.querySelector('.fp-plan svg')&&page.querySelector('[data-floor="print"]'),'Floor plan did not render.');
  const scene={devices:[{id:'deck',key:'stage:assembly',name:'Stage',width:5,depth:2,x:0,y:0},{id:'A',name:'Row',x:0,y:0,seats:[1,1,0,1,2,0]}]};
  const m=reconcile(scene);m.state.scale=50;
  check(drawing(scene,m).svg.includes('width="100" height="40"'),'Floor plan scale failed.');
  const prior=importAssignments(m,'Place,Guest\nS0001,Test');
  scene.devices[1].seats=[1,2,0];
  check(reconcile(scene,prior).exceptions.length===1,'Invalid seat reconciliation.');
  console.log('TSAV_FLOOR_PASS set-out, scale and guest exception');
}
const api={reconcile,assign,importAssignments,geometry,drawing,seatRows,exportPlan,exceptionSheet,render,review};
root.TSAVFloor=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
