// Follow explicitly patched ends, never guess continuity from matching device names.
(function(root){
'use strict';
const thermal=root.TSAVThermal||require('./thermal.js');
const booking=root.TSAVBooking||require('./booking.js');
const units=root.TSAVUnits||require('./units.js');
const network=root.TSAVNetwork||require('./network.js');
const check=(v,m)=>{if(!v)throw Error(m)};
const ports=s=>s.trace?.patches||[];
const history=s=>s.trace?.log||[];
const valid=v=>typeof v==='string'&&v.length>0&&v.length<=160;
function validate(db){
  for(const s of db.shows){
    if(s.trace==null)continue;
    const {patches,log}=s.trace;
    for(const [rows,max] of [[patches,25000],[log,5000]])check(Array.isArray(rows)&&rows.length<=max&&
      rows.every(r=>valid(r?.id))&&new Set(rows.map(r=>r.id)).size===rows.length,'Invalid cable trace records.');
    const pairs=new Set();
    for(const p of patches){
      const key=JSON.stringify([p.a,p.b]);
      check([p.a,p.b,p.name,p.first,p.last].every(valid)&&p.a!==p.b&&!pairs.has(key),'Invalid or repeated port connection.');
      pairs.add(key);
    }
    for(const row of log)check(valid(row.code)&&valid(row.initials)&&valid(row.at)&&valid(row.cable)&&
      ['Pass','Pending','Fault'].includes(row.status)&&typeof row.notes==='string'&&row.notes.length<=400,'Invalid trace check.');
  }
}
function connect(s,id,first,last,name){
  const lines=thermal.rows(s);
  const a=thermal.resolve(lines,first).line,b=thermal.resolve(lines,last).line;
  const next={patches:ports(s).concat({id,a:a.code,b:b.code,first:a.id,last:b.id,name:name.trim()}),log:history(s)};
  validate({shows:[{trace:next}]});
  s.trace=next;
}
function test(s,id,input,status,initials,notes){
  const copy={...s,fleet:{...s.fleet}};
  const result=thermal.record(copy,input,status,initials,notes);
  const next={patches:ports(s),log:history(s).slice(-4999).concat({...result,id,cable:result.id})};
  validate({shows:[{trace:next}]});
  s.trace=next;s.fleet=copy.fleet;
}
function build(s){
  const lines=thermal.rows(s),index=new Map(),edges=new Map(),stale=[];
  for(const r of lines){
    index.set(r.code,index.has(r.code)?null:r);
    edges.set(r.code,[]);
  }
  for(const p of ports(s)){
    if(!index.get(p.a)||!index.get(p.b)){stale.push(p);continue}
    edges.get(p.a).push(p);edges.get(p.b).push(p);
  }
  return {lines,index,edges,stale};
}
function chain(model,code){
  const {edges,index}=model;
  check(index.get(code),'Select a current cable.');
  const queue=[code],seen=new Set(queue),links=new Map();
  for(let i=0;i<queue.length;i++)for(const p of edges.get(queue[i])){
    links.set(p.id,p);
    for(const c of [p.a,p.b])if(!seen.has(c)){seen.add(c);queue.push(c)}
  }
  // Topological order handles splitters and merges. Retain loops for inspection.
  const incoming=new Map(queue.map(c=>[c,0]));
  for(const p of links.values())incoming.set(p.b,incoming.get(p.b)+1);
  const order=queue.filter(c=>!incoming.get(c));
  for(let i=0;i<order.length;i++)for(const p of edges.get(order[i]))if(p.a===order[i]){
    incoming.set(p.b,incoming.get(p.b)-1);
    if(!incoming.get(p.b))order.push(p.b);
  }
  const loop=order.length<queue.length;
  return {lines:order.concat(queue.filter(c=>incoming.get(c))).map(c=>index.get(c)),links:[...links.values()],loop};
}
function routes(s,code){
  if(!s.network?.links?.some(l=>l.code===code))return [];
  // Show planned paths through a failed link even after live routing fails over.
  // The hypothetical pass never changes stored line tests or reserved traffic.
  const now=network.graph(s),live=new Map(now.flows.map(f=>[f.id,f]));
  const plan=network.graph({...s,fleet:{...s.fleet,checks:(s.fleet?.checks||[]).filter(c=>c.status!=='Fault')}});
  const links=new Map(now.links.map(l=>[l.id,l]));
  const out=[],seen=new Set();
  for(const view of [now,plan])for(const flow of view.flows)for(const key of ['path','backup']){
    const path=flow[key].map(id=>links.get(id)),uid=JSON.stringify([flow.id,flow[key]]);
    if(seen.has(uid)||!path.some(l=>!l.stale&&l.code===code))continue;
    seen.add(uid);
    const actual=live.get(flow.id);
    out.push({name:flow.name,protocol:flow.protocol,vlan:flow.vlan,path,
      state:view===now?(key==='path'?'Current':'Alternate'):actual.path.length?'Re-routed':'Interrupted'});
  }
  return out;
}
function issues(db,s){
  const list=[];
  if(ports(s).length){
    const m=build(s),done=new Set();
    for(const p of m.stale)list.push(p.name+' changed. Verify both ports and re-link.');
    for(const key of m.index.keys())if(m.index.get(key)&&!done.has(key)&&m.edges.get(key).length){
      const c=chain(m,key);
      if(c.loop)list.push('Check patch loop at '+c.lines[0].id+'.');
      for(const line of c.lines)done.add(line.code);
    }
  }
  return list;
}
function spares(db,s,selected){
  const all=[...(s.production?.cables||[]),...(s.fleet?.lines||[])];
  const raw=all.find(r=>r.id===selected.id);
  const need=Math.max(raw?.minimum||raw?.required||selected.packed||0,0);
  if(!need||!selected.media)return [];
  const {products,lines,peak}=booking.analyze(db,s);
  const used=new Map(),assigned=new Map(),bins=new Map(),tags=new Map();
  const add=(map,k,n)=>map.set(k,(map.get(k)||0)+n);
  for(const r of all){
    const k=r.key||'cable|'+String(r.media).toLowerCase()+'|'+Math.round(r.packed*1e6);
    add(used,k,1);
    if(r.caseId)add(assigned,JSON.stringify([r.caseId,k]),1);
  }
  for(const box of s.production?.cases||[])for(const item of box.contents||[]){
    const qty=item.qty-(item.missing||0)-(assigned.get(JSON.stringify([box.id,item.key]))||0);
    if(qty>0){
      if(!bins.has(item.key))bins.set(item.key,[]);
      bins.get(item.key).push(box.id+' × '+qty);
    }
  }
  for(const a of db.assets||[])if(a.condition==='ready'&&!a.showId&&!a.sealId){
    if(!tags.has(a.key))tags.set(a.key,[]);
    tags.get(a.key).push([a.barcode,a.location].filter(Boolean).join(' · '));
  }
  const prefix='cable|'+selected.media.toLowerCase()+'|',out=[];
  for(const [key,p] of products){
    if(!key.startsWith(prefix))continue;
    const length=Number(key.slice(prefix.length))/1e6;
    if(!Number.isFinite(length)||length+1e-6<need)continue;
    const available=booking.available(p);
    if(available==null)continue;
    const count=Math.max(0,available-(peak.get(key)?.qty||0));
    const pull=booking.demandOf(lines.get(key)),reserved=Math.max(0,Math.min(count,pull)-(used.get(key)||0));
    // Never present a unit already out, in service or locked inside a seal as loose stock.
    const free=Math.min(Math.max(0,count-Math.max(pull,used.get(key)||0)),
      Math.max(0,available-(p.tagged||0)+(tags.get(key)?.length||0)));
    if(free||reserved)out.push({key,name:p.name,length,free,reserved,cases:bins.get(key)||[],
      location:p.location||'',units:free?(tags.get(key)||[]).slice(0,Math.min(free,10)):[]});
  }
  return out.sort((a,b)=>Number(!a.reserved)-Number(!b.reserved)||a.length-b.length);
}
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
function render(ctx,work){
  const {db,show:s,ui}=ctx;
  work.innerHTML='<section class="ct"></section>';
  const pane=work.firstElementChild;
  if(!s){pane.textContent='Select or create a booking to trace its cable paths.';return}
  const model=build(s),{lines,index,stale}=model;
  const $=q=>pane.querySelector(q),btn=(k,label,v='')=>'<button type="button" class="small" data-ct="'+k+'" data-val="'+esc(v)+'">'+esc(label)+'</button>';
  const faults=lines.filter(r=>r.status==='Fault');
  const head='<header><div><h2>Cable trace</h2><p>'+esc(s.name)+' · '+lines.length+' runs · '+faults.length+
    ' faults. Save the room and refresh gear here after re-patching.</p></div><div class="row">'+btn('labels','Line checks')+
    (s.project?btn('refresh','Refresh gear'):btn('link','Link saved show'))+'</div></header>';
  const chosen=lines.find(r=>r.id===ui.traceCable)||faults[0]||lines[0];
  const unlink=p=>'<div class="ct-join">'+esc(p.first+' B → '+p.name+' → '+p.last+' A')+btn('unlink','Unlink',p.id)+'</div>';
  pane.innerHTML=head+'<output role="alert"></output>'+
    (stale.length?'<article><h3>Verify changed routes</h3><p>These connections are suspended until you unlink and verify their new ends.</p>'+stale.map(unlink).join('')+'</article>':'');
  const error=e=>$('output').textContent=e.message;
  const open=(r,end)=>{ui.traceCable=r.id;ui.traceEnd=end;render(ctx,work)};
  pane.onclick=e=>{
    const b=e.target.closest('[data-ct]');if(!b)return;
    const {ct:k,val:v}=b.dataset;
    try{
      if(k==='link')ctx.link();
      if(k==='refresh')ctx.refresh(s);
      if(k==='labels')ctx.go('labels');
      if(k==='network')ctx.network(chosen.id);
      if(k==='open')open(index.get(v),'');
      if(k==='unlink')ctx.confirmAction('Unlink ports','Remove this connection from the trace? Cable runs and their tests stay in place.',()=>{
        s.trace.patches=ports(s).filter(p=>p.id!==v);ctx.save('Connection removed.');
      },'Unlink');
      if(k==='export')ctx.csv('Cable-trace.csv',report());
    }catch(e){error(e)}
  };
  if(!chosen){pane.insertAdjacentHTML('beforeend','<p>Add a cable under Line checks or refresh gear from a saved design.</p>');return}
  const current=chosen.id===ui.traceCable?ui.traceEnd:'';
  const c=chain(model,chosen.code),paths=routes(s,chosen.code),options=spares(db,s,chosen);
  const u=units.forScene(null,!!s.production?.imperial);
  const patch=new Map();
  for(const p of c.links){if(!patch.has(p.a))patch.set(p.a,[]);patch.get(p.a).push(p)}
  const log=history(s).filter(h=>h.code===chosen.code).reverse();
  const joinName=l=>l.caption+' · '+(l.cable||'Unassigned');
  function report(){
    return [['Show',s.name,'Trace',chosen.id],['Run','A','B','Media','Case','Test','Tech','Notes','Continue via'],
      ...c.lines.map(r=>[r.id,r.from,r.to,r.media,r.caseId,r.status,r.initials,r.notes,(patch.get(r.code)||[]).map(p=>p.name+' → '+p.last).join(', ')]),
      ['Flow','Protocol','VLAN','Route','Ports'],...paths.map(f=>[f.name,f.protocol,f.vlan,f.state,f.path.map(joinName).join(' | ')]),
      ['Stock','Length','Booking spare','Warehouse free','Cases','Location'],...options.map(o=>[o.name,u.fmt(o.length,'length'),o.reserved,o.free,o.cases.join(', '),o.location]),
      ['When','Tech','Result','Notes'],...log.map(h=>[h.at,h.initials,h.status,h.notes])];
  }
  function row(r){
    return '<div class="ct-run'+(r===chosen?' ct-active':'')+'"><div class="ct-id">'+btn('open',r.id,r.code)+'<strong class="ct-'+r.status+'">'+esc(r.status)+'</strong></div>'+
      '<div class="ct-ends"><span><b>A</b> '+esc(r.from)+'</span><span><b>B</b> '+esc(r.to)+'</span></div><small>'+
      esc([r.media,r.signal,r.caseId,r.route,r.flag,r.notes].filter(Boolean).join(' · '))+'</small></div>'+(patch.get(r.code)||[]).map(unlink).join('');
  }
  pane.insertAdjacentHTML('beforeend','<form class="ct-scan"><input aria-label="Cable ID or QR code" name="scan" required placeholder="Scan end A or B, or type an ID"><button class="primary">Trace</button>'+
    btn('export','Trace CSV')+btn('network','Network')+'</form>'+
    (faults.length?'<details open><summary>Failed lines ('+faults.length+')</summary><div class="ct-scroll row">'+faults.map(r=>btn('open',r.id,r.code)).join('')+'</div></details>':'')+
    '<div class="ct-grid"><div><article><header><h3>Signal path</h3><span>'+c.lines.length+' segments</span></header>'+
    (c.loop?'<p class="ct-Fault">Patch loop detected. Check the connections below.</p>':'')+
    '<div class="ct-scroll">'+c.lines.map(row).join('')+'</div>'+
    '<details><summary>Connect through a patch, device or adapter</summary>'+
    '<p>Verify the receiving port and the outgoing port. Matching equipment names alone do not establish continuity.</p>'+
    '<form class="ct-link"><select name="direction" aria-label="Signal direction"><option value="after">After '+esc(chosen.id)+' B</option><option value="before">Before '+esc(chosen.id)+' A</option></select>'+
    '<input name="other" placeholder="Other cable ID or QR" aria-label="Other cable" required>'+
    '<input name="patch" maxlength="160" placeholder="Rack / port in → port out" aria-label="Patch ports" required><button>Connect ports</button></form></details></article>'+
    (paths.length?'<article><h3>Network paths</h3><p>Includes planned routes with faults cleared for diagnosis.</p><div class="ct-scroll">'+paths.map(f=>
      '<h4>'+esc(f.name+' · '+f.protocol+' · VLAN '+f.vlan+' · '+f.state)+'</h4>'+f.path.map(l=>'<p>'+
      (l.code&&index.has(l.code)?btn('open',l.cable,l.code):'Unassigned')+' '+esc(l.caption)+' <strong class="ct-Fault">'+esc(l.detail.join(', '))+'</strong></p>').join('')).join('')+'</div></article>':'')+
    '<article><h3>Find a run</h3><input type="search" placeholder="ID, port, case or equipment" aria-label="Find a run"><div class="ct-search ct-scroll"></div></article></div>'+
    '<div><article><h3>'+esc(chosen.id)+(current?' · End '+esc(current):'')+' / '+esc(chosen.status)+'</h3>'+
    '<p>'+esc([chosen.initials,chosen.notes,chosen.at].filter(Boolean).join(' · '))+'</p>'+
    '<form class="ct-test"><input name="tech" maxlength="24" aria-label="Technician" placeholder="Technician initials" value="'+esc(ui.traceTech)+'" required>'+
    '<input name="notes" maxlength="400" aria-label="Finding" placeholder="Fault, port or replacement tag"><div class="row">'+
    '<button name="result" value="Fault">Log fault</button><button name="result" value="Pending">Retest due</button><button class="primary" name="result" value="Pass">Pass</button></div></form>'+
    '<details><summary>Trace history ('+log.length+')</summary><div class="ct-scroll">'+log.map(h=>'<p>'+esc([h.at,h.initials,h.status,h.notes].filter(Boolean).join(' · '))+'</p>').join('')+'</div></details></article>'+
    '<article><h3>Find a replacement</h3><p>Same cable type, long enough for this route. Confirm connectors and bandwidth before swapping.</p>'+
    (!s.start?'<p class="ct-Fault">No hold dates. Warehouse availability is unconfirmed.</p>':'')+
    (options.map(o=>'<div class="ct-stock"><strong>'+esc(o.name+' · '+u.fmt(o.length,'length'))+'</strong><p>'+
      esc([o.reserved?o.reserved+' reserved spares':'',o.free?o.free+' warehouse candidates':'',o.location,...o.cases,...o.units].filter(Boolean).join(' · '))+'</p></div>').join('')||
    '<p>No verified match. Check stock counts and route lengths, or arrange a rental.</p>')+
    '<small>Use Assets &amp; returns to check out a replacement. A test does not change inventory.</small></article></div></div>');
  const find=$('[type=search]');
  find.oninput=()=>{
    const q=find.value.toLowerCase(),result=lines.filter(r=>[r.id,r.from,r.to,r.caseId,r.media].join(' ').toLowerCase().includes(q));
    $('.ct-search').innerHTML='<p>'+result.length+' matches'+(result.length>100?' · first 100':'')+'</p>'+result.slice(0,100).map(r=>'<div>'+btn('open',r.id,r.code)+' '+esc(r.from+' → '+r.to)+'</div>').join('');
  };
  find.oninput();
  for(const form of pane.querySelectorAll('form'))form.onsubmit=e=>{
    e.preventDefault();
    const values=Object.fromEntries(new FormData(form));
    try{
      if(form.matches('.ct-scan')){
        const {line,end}=thermal.resolve(lines,values.scan);open(line,end);return;
      }
      if(form.matches('.ct-link')){
        const ids=[chosen.id,values.other];
        if(values.direction==='before')ids.reverse();
        connect(s,ctx.uid(),...ids,values.patch);
      }else{
        const code=current==='A'?chosen.qrA:current==='B'?chosen.qrB:chosen.id;
        check(e.submitter?.value,'Choose a line check result.');
        test(s,ctx.uid(),code,e.submitter.value,values.tech,values.notes);
        ui.traceTech=values.tech;
      }
      ui.traceCable=chosen.id;ctx.save('Cable trace updated.');
    }catch(err){error(err)}
  };
}
function review(ctx,work){
  const line=id=>({id,media:'SDI',from:'Stage',fromPort:'Out',to:'Patch',toPort:'In'});
  const s={id:'room',items:[],production:{cables:[line('A1'),line('A2')]}},db={shows:[s],stock:[]};
  const code=build(s).lines[0].qrB;
  connect(s,'x',code,'A2','Patch 1 → 2');
  test(s,'y',code,'Fault','QA','No signal');
  validate(db);
  render({...ctx,show:s,db,ui:{}},work);
  check(work.querySelectorAll('.ct-run').length===2&&work.querySelector('.ct-Fault'),'Cable trace review failed.');
  return true;
}
const api={validate,render,review,issues,build,connect,chain,test,spares,routes};
root.TSAVTrace=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
