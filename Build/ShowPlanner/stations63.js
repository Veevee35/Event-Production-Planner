// One random id per page. Never send local paths, project names or media content.
(function(root){
'use strict';
const id=root.crypto?.randomUUID?.();
// One bounded rehearsal per connected view. Web clients can measure request
// loss and payload goodput. Only the independent UDP echo reports datagram loss.
async function testPath(send,run,stationId,active=()=>true){
 const post=fields=>send({action:'network65',...fields}),rtts=[];
 for(let seq=0;seq<20&&active();seq++){
   const start=performance.now();
   try{
     const reply=await post({op:'ping',seq});
     if(reply?.seq===seq)rtts.push(performance.now()-start);
   }catch{}
   await new Promise(resolve=>setTimeout(resolve,35));
 }
 const block='p'.repeat(32768);
 async function measure(direction){
   let bytes=0;
   const started=performance.now();
   for(let i=0;i<8&&active();i++){
     try{
       const v=await post({op:'ping',seq:i,direction,...(direction==='up'?{data:block}:{})});
       if(v?.seq===i&&(direction==='up'?v.accepted===block.length:v.data===block))bytes+=block.length;
     }catch{}
   }
   return bytes*.008/Math.max(1,performance.now()-started);
 }
 const up=await measure('up'),down=await measure('down');
 if(!active())return;
 const diff=rtts.slice(1).map((r,i)=>Math.abs(r-rtts[i]));
 const jitter=diff.reduce((a,b)=>a+b,0)/Math.max(1,diff.length);
 const rtt=rtts.sort((a,b)=>a-b)[Math.ceil(.95*rtts.length)-1]||0;
 return post({op:'report',run,stationId,rtt,jitter,up,down,missed:20-rtts.length});
}
const retrySafe=req=>['station','health','status','poll','load','packet','companion','image'].includes(req.action)||
  req.action==='live'&&['poll','rooms','list'].includes(req.op)||
  req.action==='network65'&&['history','review'].includes(req.op);
const endpoint=s=>s?.route65?.active||s?.origin||location.origin;
async function contact(s,base,body){
 const guard=new AbortController(),timer=setTimeout(()=>guard.abort(),3200);
 try{
  const response=await fetch(base+'/api',{method:'POST',credentials:'omit',cache:'no-store',redirect:'error',
    signal:guard.signal,headers:{Authorization:'Bearer '+s.key,'Content-Type':'application/json'},body:JSON.stringify(body)});
  if(!response.ok)throw Error('Gateway is unavailable.');
  return await response.json();
 }finally{clearTimeout(timer)}
}
async function pair(s,manual,configured,preferred){
 const first=s.origin||location.origin;
 let second=manual;
 if(!second&&Array.isArray(configured)&&configured.length===2&&configured.includes(first))
   second=configured.find(x=>x!==first);
 if(!second)return;
 const url=new URL(second);
 if(url.origin!==second||url.username||url.password||second===first||
    !(url.protocol==='https:'||url.protocol==='http:'&&['127.0.0.1','localhost'].includes(url.hostname)))
    throw Error('Choose a separate trusted HTTPS gateway or a local test origin.');
 const active=preferred===second?second:first,standby=active===first?second:first;
 const who=await contact(s,active,{action:'gateway65'});
 if(!who.scope||who.user!==s.user.id)throw Error('Check the active gateway and matching server release.');
 const route={first,second,scope:who.scope,active,verified:false,status:'Checking alternate',at:0};
 try{
  const other=await contact(s,standby,{action:'gateway65'});
  if(other.scope!==who.scope||other.user!==who.user)throw Error('Mismatch');
  route.verified=true;route.status=active===second?'Backup active · primary verified':'Backup verified';
 }catch(error){
  if(error.message==='Mismatch')throw Error('The gateways lead to different servers. Check both addresses.');
  route.status=active===second?'Backup active · primary unavailable':'Backup unavailable · will verify before switching';
 }
 s.route65=route;
}
async function switchGateway(s,from){
 const route=s?.route65;
 if(!route||route.closed)return false;
 if(route.active!==from)return true;
 if(route.testing)return route.testing;
 if(Date.now()-route.at<1500)return false;
 route.at=Date.now();
 const to=route.first===from?route.second:route.first;
 route.testing=(async()=>{
   try{
     const next=await contact(s,to,{action:'gateway65'});
     if(route!==s.route65||route.closed)return false;
     if(next.scope!==route.scope||next.user!==s.user.id){
       route.status='Switch blocked · different host or account';
       return false;
     }
     route.active=to;route.verified=true;
     route.status=(to===route.first?'Primary':'Backup')+' active · check outstanding actions';
     route.change?.();
     contact(s,to,{action:'network65',op:'route'}).catch(()=>{});
     return true;
   }catch{
     route.status='Cannot reach alternate gateway';
     return false;
   }finally{route.testing=null;route.draw?.()}
 })();
 return route.testing;
}
async function connect(s,request,run){
 const from=endpoint(s);
 try{return await run(from)}
 catch(error){
   const unavailable=error.network||[502,503,504].includes(error.status);
   if(!unavailable||!s.route65||request.action==='login'||request.op==='ping')throw error;
   if(!await switchGateway(s,from))throw error;
   if(!retrySafe(request))throw Object.assign(Error('Gateway changed. Check whether the action completed before retrying.'),{network:true});
   return run(endpoint(s));
 }
}
function gatewayLabel(s,element){
 if(!element||!s?.route65)return;
 const r=s.route65;
 r.draw=()=>{element.textContent=r.status+' · '+r.active};
 r.draw();
}
function stopGateway(s){if(s?.route65){s.route65.closed=true;delete s.route65.change;delete s.route65.draw}}
function drop(s){
 if(!s.key||Date.now()-(s.lastDrop65||0)<15000)return;
 s.lastDrop65=Date.now();
 contact(s,endpoint(s),{action:'network65',op:'drop'}).catch(()=>{});
}

function mount(parent,send,e){
 const panel=document.createElement('section');
 panel.className='sv-watch65';
 panel.innerHTML='<details class="sv-test65"><summary>Network qualification</summary>'+
 '<p>Before doors, test every connected Planner view. The next heartbeat starts 20 probes and 256 KiB each way per view. Keep the windows open. Repeat outside live traffic.</p>'+
 '<div class="watch-actions65"><button type="button" data-net="start">Test connected stations</button><button type="button" data-net="refresh">Refresh</button><button type="button" data-net="export">Export results</button></div>'+
 '<p data-net="state" role="status"></p><div data-net="results"></div>'+
 '<small>Round-trip p95 and mean variation use replies. HTTP misses count failed requests. UDP misses count lost round trips. Rates measure payload over this connection. Run reliability65.py on a station for UDP.</small></details>'+
 '<details class="sv-incidents65"><summary>Incident recorder</summary><p>Server timestamps in UTC · latest 1,000 entries · no conversation content</p>'+
 '<div class="watch-actions65"><label>Category <select data-net="filter"><option>All</option><option>Network</option><option>Communications</option><option>Hardware</option><option>Operator</option><option>Sync</option></select></label>'+
 '<button type="button" data-net="list">Refresh</button><button type="button" data-net="save">Export visible events</button></div>'+
 '<p data-net="count" role="status"></p><div data-net="events"></div></details>';
 parent.append(panel);
 const q=id=>panel.querySelector('[data-net="'+id+'"]');
 const api=op=>send({action:'network65',op});
 const columns=['Station','Path','RTT p95 (ms)','Variation (ms)','Missed','Up (Mbps)','Down (Mbps)','Check','UTC'];
 const fields=['UTC','Category','Operator','Event','Ref'];
 const stamp=utc=>utc.replace('T',' ').slice(0,23);
 const table=(cols,rows)=>'<div class="watch-list65"><table><thead><tr>'+cols.map(label=>'<th>'+e(label)+'</th>').join('')+'</tr></thead><tbody>'+
  rows.map(row=>'<tr>'+row.map(cell=>'<td>'+e(String(cell))+'</td>').join('')+'</tr>').join('')+'</tbody></table></div>';
 function download(name,headers,rows){
   const quote=x=>'"'+String(x).replace(/^\s*[=+@\-\t\r]/,"'$&").replaceAll('"','""')+'"';
   const data=[headers,...rows].map(row=>row.map(quote).join(',')).join('\r\n');
   const a=document.createElement('a');
   a.href=URL.createObjectURL(new Blob([data],{type:'text/csv;charset=utf-8'}));
   a.download=name+'.csv';a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000);
 }
 let rows=[],logs=[],visible=[],testing=false,refreshing=false;
 const renderEvents=()=>{
   visible=logs.filter(r=>q('filter').value==='All'||r.category===q('filter').value)
     .map(r=>[stamp(r.at),r.category,r.actor,r.kind,r.ref]);
   q('count').textContent=visible.length+' events · newest first';
   q('save').disabled=!visible.length;
   q('events').innerHTML=visible.length?table(fields,visible):'';
 };
 async function readLog(){
   if(refreshing)return;
   refreshing=true;
   try{logs=(await api('history')).events;renderEvents()}
   catch(error){q('count').textContent=error.message}
   finally{refreshing=false}
 }
 const test=panel.querySelector('.sv-test65'),recorder=panel.querySelector('.sv-incidents65');
 let timeout;
 async function readTest(start=false){
   if(testing)return;
   testing=true;clearTimeout(timeout);q('start').disabled=true;
   try{
     if(start)await api('start');
     const r=await api('review');
     rows=r.tests.map(x=>{
       const complete=x.missed<x.count,udp=x.protocol==='UDP';
       return [x.name+' · '+x.id,x.protocol,complete?x.rtt:'—',x.count-x.missed>1?x.jitter:'—',x.missed+'/'+x.count,
         udp?'—':x.up,udp?'—':x.down,
         x.missed||x.rtt>150||x.jitter>25||!udp&&(!x.up||!x.down)?'Review':'Clear',stamp(x.at)];
     });
     q('state').textContent=rows.length+' reports · '+(r.remaining?r.remaining+' s left to join':'No active request')+
       (r.port?' · UDP '+r.port:' · UDP listener off');
     q('results').innerHTML=(rows.length?table(columns,rows):'')+
       '<small>Review any misses, RTT over 150 ms, variation over 25 ms or no HTTP transfer. Compare the list with Workstations for missing reports.</small>';
     q('export').disabled=!rows.length;
     if(r.remaining&&panel.isConnected&&test.open)timeout=setTimeout(()=>readTest(),2000);
   }catch(error){q('state').textContent=error.message}
   finally{testing=false;q('start').disabled=false}
 }
 test.ontoggle=()=>{clearTimeout(timeout);if(test.open)readTest()};
 recorder.ontoggle=()=>{if(recorder.open)readLog()};
 q('filter').onchange=renderEvents;
 q('start').onclick=()=>readTest(true);
 q('refresh').onclick=()=>readTest();
 q('export').onclick=()=>download('Network qualification',columns,rows);
 q('list').onclick=readLog;
 q('save').onclick=()=>download('Production incidents',fields,visible);
}


function start(kind,send,getState,native){
 let active=true,busy=false,run;
 async function beat(){
  if(!active||busy||!id)return;
  busy=true;
  try{
   const info=native?await native().catch(()=>({})): {};
   const fields=getState();
   if(active&&fields){
     const response=await send({action:'station',station:{...info,...fields,id,kind,build:info.build||'6.10.1'}});
     if(active&&response?.test65&&response.test65!==run){
       run=response.test65;
       const current=run;
       testPath(send,run,id,()=>active&&run===current).catch(()=>{});
     }
   }
  }catch{}finally{busy=false}
 }
 beat();const timer=setInterval(beat,6000);
 return ()=>{active=false;clearInterval(timer)};
}
function table(list,e){
 const fmt=(n,unit='')=>Number.isFinite(n)?n+unit:'—';
 const heads=new Map();
 for(const s of list||[]){
  if(s.kind==='Design'&&s.scope&&Number.isFinite(s.revision)&&s.age<=20)
   heads.set(s.scope,Math.max(s.revision,heads.get(s.scope)||0));
 }
 const rows=(list||[]).slice().sort((a,b)=>a.age-b.age).map(s=>{
  const latest=s.kind==='Design'?heads.get(s.scope):s.latest;
  const lag=Number.isFinite(latest)&&Number.isFinite(s.revision)&&s.revision!==latest;
  const revision=Number.isFinite(s.revision)?'R'+s.revision+(Number.isFinite(latest)?' / R'+latest:''):'-';
  const issue=lag||s.pending>0||s.age>20||s.build!=='6.10.1'||s.missing>0||s.rtt>250||s.cpu>85||s.free<512||/offline|waiting|error|pending|conflict/i.test(s.sync);
  return '<tr><td><b>'+e(s.name)+'</b><br>'+e(s.kind)+' · '+e(s.id)+'</td><td>'+e(s.build)+'</td><td>'+revision+(lag?'<br><strong>Mismatch</strong>':'')+'<br>'+e(s.scope||'')+'</td><td>'+fmt(s.pending)+'<br>'+e(s.direction||'')+' '+fmt(s.progress,'%')+'</td><td>'+e(s.sync)+'<br>'+fmt(s.age,' s ago')+'</td><td>'+fmt(s.rtt,' ms')+'</td><td>'+fmt(s.files==null?null:s.missing)+(s.files!=null?' / '+fmt(s.files):'')+'</td><td>'+fmt(s.cpu,'%')+'<br>'+e(s.processor||'')+'</td><td>'+fmt(s.ram)+' / '+fmt(s.free)+'</td><td>'+e(s.gpu||'—')+'<br>'+fmt(s.gpuMs,' ms')+'</td><td>'+fmt(s.fps)+'</td><td>'+(issue?'<strong class="ops-attention">Review</strong>':'Reporting')+'</td></tr>';
 });
 return '<h3>Workstation readiness</h3><div class="sv-health-users"><table><thead><tr>'+['Station','Build','Revision / latest','Pending / transfer','Sync','RTT','Unverified / shared','App CPU','App / free MiB','GPU / frame','FPS','Status'].map(t=>'<th>'+t+'</th>').join('')+'</tr></thead><tbody>'+rows.join('')+'</tbody></table></div><small>One row per connected view. Operations compares against the workspace. Design shows the last observed revision against the freshest connected peer for that room. Compare the room separately before applying. Hardware is reported by the Windows app. Dashes mean unavailable. File counts require a joined design. Stale after 20 s, removed after 90 s.</small>';
}
root.TSAVStations={start,table,mount,testPath,endpoint,pair,connect,switchGateway,stopGateway,gatewayLabel,drop};
})(globalThis);
