// One random id per page. Never send local paths, project names or media content.
(function(root){
'use strict';
const id=root.crypto?.randomUUID?.();
function start(kind,send,getState,native){
 let active=true,busy=false;
 async function beat(){
  if(!active||busy||!id)return;
  busy=true;
  try{
   const info=native?await native().catch(()=>({})): {};
   const fields=getState();
   if(active&&fields)await send({action:'station',station:{...info,...fields,id,kind,build:info.build||'6.3.0'}});
  }catch{}finally{busy=false}
 }
 beat();const timer=setInterval(beat,6000);
 return ()=>{active=false;clearInterval(timer)};
}
function table(list,e){
 const fmt=(n,unit='')=>Number.isFinite(n)?n+unit:'—';
 const rows=(list||[]).slice().sort((a,b)=>a.age-b.age).map(s=>{
  const issue=s.age>20||s.build!=='6.3.0'||s.missing>0||s.rtt>250||s.cpu>85||s.free<512||/offline|waiting|error|pending|conflict/i.test(s.sync);
  return '<tr><td><b>'+e(s.name)+'</b><br>'+e(s.kind)+' · '+e(s.id)+'</td><td>'+e(s.build)+'</td><td>'+e(s.sync)+'<br>'+fmt(s.age,' s ago')+'</td><td>'+fmt(s.rtt,' ms')+'</td><td>'+fmt(s.files==null?null:s.missing)+(s.files!=null?' / '+fmt(s.files):'')+'</td><td>'+fmt(s.cpu,'%')+'<br>'+e(s.processor||'')+'</td><td>'+fmt(s.ram)+' / '+fmt(s.free)+'</td><td>'+e(s.gpu||'—')+'<br>'+fmt(s.gpuMs,' ms')+'</td><td>'+fmt(s.fps)+'</td><td>'+(issue?'<strong class="ops-attention">Review</strong>':'Reporting')+'</td></tr>';
 });
 return '<h3>Workstation readiness</h3><div class="sv-health-users"><table><thead><tr>'+['Station','Build','Sync','RTT','Unverified / shared','App CPU','App / free MiB','GPU / frame','FPS','Status'].map(t=>'<th>'+t+'</th>').join('')+'</tr></thead><tbody>'+rows.join('')+'</tbody></table></div><small>One row per connected view. Hardware is reported by the Windows app. Dashes mean unavailable. File counts require a joined design. Stale after 20 s, removed after 90 s.</small>';
}
root.TSAVStations={start,table};
})(globalThis);
