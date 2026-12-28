// Authenticated Operations server. The local desk and file-server paths continue
// to own their own copies. Access keys live only in this window's memory.
(function(root){
'use strict';
const sessions=new Map();
let next=null;
function requireThat(ok,message){if(!ok)throw Error(message)}
function address(value){
  const url=new URL(value);
  requireThat((url.protocol==='https:'||url.protocol==='http:'&&['localhost','127.0.0.1'].includes(url.hostname))&&
    !url.username&&!url.password&&!url.search&&!url.hash&&url.pathname==='/','Use an HTTPS host and port, or HTTP on this PC.');
  return url.origin;
}
async function api(session,request){
  const route=base=>requestAt(session,request,base);
  return root.TSAVStations?.connect?root.TSAVStations.connect(session,request,route):route(session.origin);
}
async function requestAt(session,request,base){
  const start=performance.now(),guard=new AbortController();
  const limit=setTimeout(()=>guard.abort(), request.op==='ping'?1100:request.action==='poll'||request.action==='station'?4500:request.action==='save'?12000:30000);
  if(session.rtt!=null)request={...request,clientRtt:session.rtt};
  let response,result;
  try{
    response=await fetch(base+'/api',{method:'POST',credentials:'omit',redirect:'error',cache:'no-store',
      signal:guard.signal,headers:{'Content-Type':'application/json','Authorization':'Bearer '+session.key},body:JSON.stringify(request)});
    result=await response.json();
  }catch{
    throw Object.assign(Error('Connection interrupted. Check the server address, trusted certificate and network. Retry or export unsaved work.'),{network:true});
  }finally{clearTimeout(limit)}
  session.rtt=Math.round(performance.now()-start);
  if(!response.ok)throw Object.assign(Error(result.error||'The server rejected that operation.'),{status:response.status});
  return result;
}
// A separate planner signs in explicitly. Only the public account and an opaque
// window-local ID cross the boundary. Never export a bearer key to a child view.
async function signIn(origin,key,backup){
  const s={origin:address(origin),key:key.trim(),id:'server:'+crypto.randomUUID()};
  const {user,tag,gateways65}=await api(s,{action:'login'});
  requireThat(['admin','planner'].includes(user.role),'Use an administrator or planner account.');
  s.user=user;
  await root.TSAVStations?.pair?.(s,backup?address(backup.trim()):'',gateways65);
  sessions.set(s.id,Object.assign(s,{tag}));
  return {id:s.id,user:{...user}};
}
async function live(id,request){
  const s=sessions.get(id);
  requireThat(s,'Sign in to the production server first.');
  return api(s,{...request,action:'live'});
}
function sessionUser(id){
  const user=sessions.get(id)?.user;
  return user?{...user}:null;
}
// Edits address positions only within one immutable, server-issued revision.
// User conflicts are resolved by record identity in TSAVTeam.merge before a
// retry is encoded against the new base. Never replay indices on a newer list.
function changes(base,db){
  const edits=[];
  function visit(old,value,path){
    if(old===value||edits.length>512)return;
    if(path.length>64){edits.length=513;return}
    if(!old||!value||typeof old!=='object'||typeof value!=='object'||Array.isArray(old)!==Array.isArray(value)){
      edits.push([path,value]);return;
    }
    if(Array.isArray(old)){
      if(value.length===old.length){
        for(let i=0;i<old.length&&edits.length<=512;i++)visit(old[i],value[i],[...path,i]);
        return;
      }
      let head=0,tail=0;
      const limit=Math.min(value.length,old.length);
      while(head<limit&&same(old[head],value[head]))head++;
      while(head+tail<limit&&same(old[old.length-1-tail],value[value.length-1-tail]))tail++;
      edits.push([path,head,old.length-head-tail,value.slice(head,value.length-tail)]);
      return;
    }
    for(const k of Object.keys(old)){
      if(edits.length>512)return;
      if(!Object.hasOwn(value,k))edits.push([[...path,k]]);
    }
    for(const k of Object.keys(value)){
      if(edits.length>512)return;
      visit(Object.hasOwn(old,k)?old[k]:undefined,value[k],[...path,k]);
    }
  }
  visit(base,db,[]);
  if(edits.length>512||new TextEncoder().encode(JSON.stringify(edits)).length>512*1024)return null;
  return edits;
}
function replay(base,groups){
  const fail='Invalid shared change. Reload this workspace.';
  function replace(node,path,op){
    if(!path.length){
      if(op.length===2)return op[1];
      const [,start,count,items]=op;
      requireThat(op.length===4&&Array.isArray(node)&&Array.isArray(items)&&
        Number.isInteger(start)&&Number.isInteger(count)&&start>=0&&count>=0&&start+count<=node.length,fail);
      return node.slice(0,start).concat(items,node.slice(start+count));
    }
    const key=path[0],array=Array.isArray(node);
    requireThat(array?Number.isInteger(key)&&key>=0&&key<node.length:
      node&&typeof node==='object'&&typeof key==='string'&&(Object.hasOwn(node,key)||path.length===1&&op.length===2),fail);
    const copy=array?node.slice():{...node};
    if(path.length===1&&op.length===1){
      requireThat(!array,fail);
      delete copy[key];
    }else{
      const value=replace(Object.hasOwn(node,key)?node[key]:undefined,path.slice(1),op);
      Object.defineProperty(copy,key,{value,writable:true,configurable:true,enumerable:true});
    }
    return copy;
  }
  let db=base;
  requireThat(Array.isArray(groups)&&groups.length<=64,fail);
  for(const group of groups){
    requireThat(Array.isArray(group)&&group.length<=512,fail);
    for(const op of group){
      requireThat(Array.isArray(op)&&[1,2,4].includes(op.length)&&Array.isArray(op[0])&&op[0].length&&op[0].length<=64,fail);
      db=replace(db,op[0],op);
    }
  }
  return db;
}
// The native desk has a different loopback port after each restart. Store
// only a sealed draft in the per-user folder, never a cleartext server key.
// One compare-and-swap slot per server and key prevents a second window
// from replacing a draft it hasn't loaded.
function b64(bytes){
  let s='';
  for(let i=0;i<bytes.length;i+=0x6000)s+=String.fromCharCode(...bytes.subarray(i,i+0x6000));
  return btoa(s);
}
function un64(s){return Uint8Array.from(atob(s),c=>c.charCodeAt(0))}
async function draftSlot(s){
  if(s.slot)return s.slot;
  requireThat(crypto?.subtle,'Restart recovery requires a secure desktop context.');
  const digest=label=>crypto.subtle.digest('SHA-256',new TextEncoder().encode(
    'EPP 6.1 '+label+'\n'+s.origin+'\n'+s.key));
  const id=Array.from(new Uint8Array(await digest('slot')).slice(0,16),n=>n.toString(16).padStart(2,'0')).join('');
  const key=await crypto.subtle.importKey('raw',await digest('draft'),'AES-GCM',false,['encrypt','decrypt']);
  return s.slot={id,key,tag:''};
}
async function draftIO(call,slot,op,db){
  const reply=await root.TSAVTeam.job(call,{action:'draft',op,id:slot.id,tag:slot.tag,db});
  slot.tag=reply.tag||'';
  return reply.db;
}
async function recover(id,call){
  const s=sessions.get(id);
  if(!s||!root.crypto?.subtle)return null;
  const slot=await draftSlot(s);
  const envelope=await draftIO(call,slot,'load');
  if(!envelope)return null;
  const raw=await crypto.subtle.decrypt({name:'AES-GCM',iv:un64(envelope.iv)},slot.key,un64(envelope.encrypted));
  const obj=JSON.parse(new TextDecoder().decode(raw));
  requireThat(obj.version===1&&obj.user===s.user.id&&obj.origin===s.origin&&obj.base&&obj.tag,
    'The offline workspace does not match this server and account.');
  if(obj.edits)obj.db=replay(obj.base,[obj.edits]);
  requireThat(obj.db,'No saved draft data.');
  return obj;
}
function cache(id,call,data){
  const s=sessions.get(id);
  if(!s||(!data&&!s.slot?.tag&&!s.staging&&!s.former))return Promise.resolve();
  s.staging=(s.staging||Promise.resolve()).catch(()=>{}).then(async()=>{
    if(!data){
      for(let old=s;old;old=old.former){
        if(old!==s)await old.staging?.catch(()=>{});
        if(old.slot?.tag)await draftIO(call,old.slot,'clear');
      }
      delete s.former;
      return;
    }
    const slot=await draftSlot(s);
    const {base,db,tag,ticket}=data;
    const edits=changes(base,db),iv=crypto.getRandomValues(new Uint8Array(12));
    const raw=new TextEncoder().encode(JSON.stringify({version:1,user:s.user.id,origin:s.origin,
      base,tag,ticket,...(edits?{edits}:{db})}));
    requireThat(raw.byteLength<=67000000,'Draft too large for automatic recovery.');
    const cipher=await crypto.subtle.encrypt({name:'AES-GCM',iv},slot.key,raw);
    await draftIO(call,slot,slot.tag?'save':'create',{iv:b64(iv),encrypted:b64(new Uint8Array(cipher))});
  });
  return s.staging;
}
// Only advance the displayed revision when the desk accepts the change.
// A response racing a newly opened editor must not authorize a stale publish.
function accepted(id,tag){
  const s=sessions.get(id);
  if(s)s.tag=tag;
}
function setChannels(id,show){
  const guest=root.TSAVRehearsal69?.visitor();
  if(guest){root.TSAVChannels?.set(guest.station,guest.show);return}
  const connected=sessions.get(id)||null;
  const active=root.TSAVRehearsal69?.selection(connected,show)||connected;
  root.TSAVChannels?.set(active,show);
}
async function renew(session,key,current){
  const original=sessions.get(session.id);
  requireThat(original,'Sign in again from Server.');
  const replacement={...original,key:key.trim()};
  const {user}=await api(replacement,{action:'login'});
  requireThat(['admin','planner'].includes(user.role),'Use a planner or administrator key for this server.');
  if(!current()||sessions.get(session.id)!==original)return false;
  // Keep the original tag, ticket and base. The ordinary retry checks for
  // competing changes even if the replacement account has broader access.
  replacement.user=user;
  if(original.route65){
    delete replacement.route65;
    await root.TSAVStations?.pair?.(replacement,original.route65.second,null,original.route65.active);
    if(!current()||sessions.get(session.id)!==original)return false;
    root.TSAVStations?.stopGateway?.(original);
  }
  delete replacement.slot;
  delete replacement.staging;
  replacement.former=original;
  sessions.set(session.id,replacement);
  session.path=replacement.origin+' / '+user.name+' / '+user.role;
  return true;
}
async function job(request){
  if(request.action==='server'){
    requireThat(next,'Sign in from Server.');
    const s=next;next=null;
    sessions.set(s.id,s);
    return {id:s.id,path:s.origin+' • '+s.user.name+' / '+s.user.role};
  }
  if(request.action==='close'){root.TSAVStations?.stopGateway?.(sessions.get(request.id));sessions.delete(request.id);return {}}
  const s=sessions.get(request.id);
  requireThat(s,'Sign in again from Server.');
  requireThat(['poll','load','save'].includes(request.action),'Unsupported workspace request.');
  const {base,ticket,...wire}=request;
  if(wire.action==='save'){
    if(ticket&&base){
      wire.ticket=ticket;
      const edits=changes(base,wire.db);
      if(edits){delete wire.db;wire.changes=edits}
    }
  }else{
    wire.delta=1;
    if(wire.action==='load'&&ticket&&base)wire.since=ticket;
  }
  const result=await api(s,wire);
  if(wire.action==='load'&&result.groups){
    requireThat(wire.since&&wire.since===result.since&&result.ticket,'Workspace identity changed. Reload to continue.');
    result.db=replay(base,result.groups);
  }
  return result;
}
function same(a,b){
  if(a===b)return true;
  if(!a||!b||typeof a!=='object'||typeof b!=='object'||Array.isArray(a)!==Array.isArray(b))return false;
  return Object.keys(a).length===Object.keys(b).length&&Object.keys(a).every(k=>Object.hasOwn(b,k)&&same(a[k],b[k]));
}
function stale(s){
  const q=s?.portal?.quote;
  return !!q&&(!q.basis||Object.keys(q.basis).some(k=>!same(q.basis[k],s[k]??null)));
}
function approved(s){
  const q=s?.portal?.quote;
  if(!q||q.stage!=='Approved'||stale(s))return null;
  return {id:q.id,client:q.client,tier:q.tier,at:q.at,amount:q.amount};
}
function pending(s){return !!s?.portal?.quote&&!approved(s)}
function validate(db){
  for(const s of db.shows){
    if(s.portal==null)continue;
    const {quote,reviews=[]}=s.portal;
    requireThat(typeof s.portal==='object'&&!Array.isArray(s.portal)&&Array.isArray(reviews)&&
      reviews.every(r=>r&&typeof r.id==='string'&&typeof r.summary==='string')&&
      new Set(reviews.map(r=>r.id)).size===reviews.length,'Invalid server review history.');
    if(quote)requireThat(typeof quote.id==='string'&&typeof quote.client==='string'&&
      ['Pending','Approved','Changes requested','Withdrawn'].includes(quote.stage)&&
      [0,1,2].includes(quote.tier)&&Number.isFinite(quote.amount)&&quote.amount>=0&&
      quote.basis&&typeof quote.basis==='object','Invalid proposal approval.');
  }
}
function record(db,s,row,action,operator){
  requireThat(!s.portal?.reviews?.some(r=>r.id===row.id),'This report was already processed.');
  if(action==='Applied'&&row.update){
    const result=root.TSAVOperations.reconcile(db,s,row.update);
    Object.assign(s,result.next);
    if(row.update.units?.length)db.assets=result.assets;
  }
  const portal=s.portal??={};
  (portal.reviews??=[]).push({id:row.id,action,author:row.author,at:new Date().toISOString(),
    operator,summary:row.summary,note:row.note,image:row.image,packet:row.packet});
}
async function scaled(file){
  requireThat(file?.type?.startsWith('image/')&&file.size<=18000000,'Choose an image under 18 MB.');
  const source=await createImageBitmap(file),c=document.createElement('canvas');
  const scale=Math.min(1,1500/Math.max(source.width,source.height));
  c.width=Math.max(1,Math.round(source.width*scale));c.height=Math.max(1,Math.round(source.height*scale));
  c.getContext('2d').drawImage(source,0,0,c.width,c.height);source.close();
  const image=c.toDataURL('image/jpeg',.8);
  requireThat(image.length<=1850000,'Choose a smaller image.');
  return image;
}
function monitor(session,element,e){
  if(!element)return;
  const content=element.querySelector('.sv-health-data');
  const number=(v,d=1)=>Number.isFinite(v)?v.toLocaleString(undefined,{maximumFractionDigits:d}):'—';
  const ms=v=>Number.isFinite(v)?number(v)+' ms':'Waiting';
  const memory=v=>Number.isFinite(v)?number(v/1048576)+' MB':'Unavailable';
  const bps=v=>number(v/1000000,2)+' Mb/s';
  const item=(k,v)=>'<div><small>'+e(k)+'</small><strong>'+e(String(v))+'</strong></div>';
  let busy=false,timer;
  const tick=async()=>{
    if(!element.isConnected||!element.open||busy)return;
    busy=true;
    try{
      const started=performance.now(),h=await api(session,{action:'health'});
      if(!element.isConnected)return;
      const rtt=performance.now()-started,c=h.cluster;
      const cluster=c?'<p><strong>'+e('Serving on '+c.node)+'</strong> · '+e('Revision '+c.sequence+
        ' · Secondary '+(c.peerOnline?c.lag+' writes behind':'offline')+
        ' · Last witness acknowledgment '+ms(c.commitMs))+'</p>':
        '<p>Standalone host · No standby configured</p>';
      const people=h.users.map(u=>'<tr><td>'+e(u.name)+'</td><td>'+e(u.role)+'</td>'+
        '<td>'+e(u.voice?'Intercom':u.age+' s ago')+'</td><td>'+e(ms(u.rttMs))+'</td>'+
        '<td>'+e(String(u.queued??'—'))+'</td></tr>').join('');
      content.innerHTML=cluster+'<div class="sv-health-grid">'+
        item('Media chunks paced',h.pacedMedia??0)+item('Active accounts',h.users.length)+item('Intercom connections',h.connected)+
        item('Server CPU',h.cpu==null?'Warming up':number(h.cpu,2)+'%')+item('Server RAM',memory(h.memory))+
        item('Inbound',bps(h.inboundBps))+item('Outbound',bps(h.outboundBps))+
        item('Desk round trip',ms(rtt))+item('API p95',ms(h.httpMs))+
        item('DB read p95',ms(h.readMs))+item('DB write p95',ms(h.writeMs))+
        item('DB / journal',memory(h.dbBytes)+' / '+memory(h.walBytes))+
        item('Waiting writers',h.waiting)+item('Queued packets',h.queued)+
        item('Dropped voice packets',h.dropped??'—')+
        '</div><div class="sv-health-users"><table><thead><tr><th>Operator</th><th>Role</th>'+
        '<th>Last active</th><th>Reported round trip</th><th>Queued</th></tr></thead><tbody>'+
        people+'</tbody></table></div>'+(root.TSAVStations?.table(h.stations,e)||'')+'<small>Updated '+e(new Date().toLocaleTimeString())+
        ' · Active within 30 seconds or connected to intercom · CPU and RAM cover this process. '+
        'Traffic excludes transport overhead. Timing covers up to 4,096 samples in the last minute. '+
        'Dropped voice packets count since startup.</small>';
    }catch(err){content.textContent='Monitor unavailable. '+err.message}
    finally{
      busy=false;
      if(element.isConnected&&element.open)timer=setTimeout(tick,2000);
    }
  };
  element.ontoggle=()=>{clearTimeout(timer);if(element.open)void tick()};
}
// Picture traffic uses the selected service directly. Never copy frames or pair credentials to a backup.
function requestAtHome(session,req){return requestAt(session,req,session.origin)}
function render(ctx,work){
  const {esc:e,show:s,db}=ctx,session=sessions.get(ctx.session?.id);
  if(ctx.page==='crew69'||ctx.page==='join69'){
    root.TSAVRehearsal69.mount(ctx,work,session,requestAtHome);
    return;
  }
  const btn=(id,title,primary=false)=>'<button type="button" data-sv="'+e(id)+'" class="'+(primary?'primary':'')+'">'+e(title)+'</button>';
  const close=()=>document.getElementById('modal').close();
  const details=(a,b)=>'<div class="op-line"><div>'+a+'</div><div class="row">'+b+'</div></div>';
  const isHere=()=>ctx.db===db&&s===ctx.show&&ctx.page==='server';
  const idle=()=>requireThat(isHere()&&ctx.idle(),'Wait for the current save or refresh this booking.');
  const box=(title,info)=>'<article class="op-card"><h3>'+e(title)+'</h3>'+info+'</article>';
  const head='<div class="op-title"><div><h2>Production server</h2><p>Shared bookings, field reports and private client reviews</p></div>';
  if(!session){
    work.innerHTML='<div class="sv">'+head+'</div><div class="op-split">'+
      box('Connect to a shared workspace',ctx.session?'<p>Return from Team sync to your local workspace before signing in.</p>'+btn('file','Team sync'):
      '<p>Use an administrator or planner key. Your local bookings stay on this PC. Check the server address before entering a key.</p>'+
      '<form class="sv-login"><label>Server address<input type="url" required name="origin" value="http://127.0.0.1:8791"></label>'+
      '<label>Backup gateway (optional)<input type="url" name="backup" placeholder="https://standby.example"></label>'+
      '<small>A second address receives the same access key. Enter only a trusted listener on the same service. Configured gateway pairs can also be discovered at sign-in.</small>'+
      '<label>Access key<input type="password" required name="key" autocomplete="off" spellcheck="false"></label>'+
      '<label class="row"><input type="checkbox" name="seed"> For a new empty server, copy all local Operations data to it</label>'+
      '<button class="primary">Sign in</button><output role="alert"></output></form>')+
      box('Shared planning','<p>Select Crew at the top for intercom and 3D rehearsal. For a separate multi-user workspace, connect to your organization’s Production server.</p>'+
      '<p>Administrators and planners can see all bookings, including finances and pay. Technicians, warehouse users and clients use a phone or browser with a booking-specific key. Reconnect after restarting Planner.</p>'+
      '<p>During an interruption you can keep editing. The desk retries automatically. Sign in with the same server address and key to recover a saved offline draft after restarting.</p><p>Keep the local copy as a backup. Room files, linked media and mail credentials stay on their source PC.</p>')+'</div></div>';
    work.onclick=event=>{if(event.target.closest('[data-sv=file]'))ctx.go('team')};

    const form=work.querySelector('form.sv-login');
    if(form)form.onsubmit=async event=>{
      event.preventDefault();
      const data=new FormData(form),button=form.querySelector('button'),error=form.querySelector('output');
      button.disabled=true;error.textContent='Connecting…';
      let id;
      try{
        idle();
        const conn={origin:address(data.get('origin').trim()),key:data.get('key').trim(),id:'server:'+ctx.uid()};
        id=conn.id;
        const {user,tag,gateways65}=await api(conn,{action:'login'});
        requireThat(['admin','planner'].includes(user.role),'Use your booking key in the browser at this server address.');
        conn.user=user;
        const backup=data.get('backup')?.trim();
        await root.TSAVStations?.pair?.(conn,backup?address(backup):'',gateways65);
        idle();
        if(tag==='0'){
          requireThat(user.role==='admin','An administrator needs to initialize this server.');
          const fresh=data.get('seed')?db:{shows:[],stock:[]};
          await api(conn,{action:'seed',tag,db:fresh});
        }
        idle();next=conn;
        await ctx.connect('server');
        ctx.toast('Connected to '+conn.origin);
      }catch(err){
        if(id&&ctx.session?.id!==id)sessions.delete(id);
        error.textContent=err.message;
      }finally{next=null;button.disabled=false}
    };
    return;
  }
  const who=session.user,admin=who.role==='admin',q=s?.portal?.quote;
  work.innerHTML='<div class="sv">'+head+'<div class="row">'+btn('reload','Refresh inbox',true)+btn('leave','Sign out')+'</div></div>'+
    details('<strong>'+e(session.origin)+'</strong><br><small>'+e(who.name)+' / '+e(who.role)+' • Workspace revision '+e(session.tag)+'</small>',
      (admin?btn('add','Create access key'):'')+btn('audit','Access & history'))+
    '<div class="gateway65" role="status"></div>'+
    (admin?'<div class="review65"></div><details class="op-card sv-health"><summary>Live server dashboard</summary>'+
      '<div class="sv-health-data" aria-label="Production server status">Collecting performance data.</div></details>':'')+
    '<p class="sv-status" role="status">Checking for replies…</p><section class="sv-inbox"></section></div>';
  root.TSAVStations?.gatewayLabel?.(session,work.querySelector('.gateway65'));
  if(admin)root.TSAVStations?.mount?.(work.querySelector('.review65'),req=>api(session,req),e);

  monitor(session,work.querySelector('.sv-health'),e);
  const panel=work.querySelector('.sv-inbox'),status=work.querySelector('.sv-status');
  let result;
  const current=()=>isHere()&&panel.isConnected;
  const tiers=()=>s?.proposal?root.TSAVBusiness.prices(s.proposal):[];
  const clients=()=>result.accounts.filter(a=>a.assignment===s?.id&&a.role==='client');
  const revision=()=>{idle();requireThat(result?.tag===session.tag,'Refresh the server before issuing this copy.')};
  async function load(){
    // The desk redraws immediately when an edit is queued. Fetch the inbox
    // after that write commits, otherwise the last reviewed report reappears.
    for(let i=0;i<200&&!ctx.idle()&&current();i++)await new Promise(resolve=>setTimeout(resolve,100));
    if(!current())return;
    const response=await api(session,{action:'status',show:s?.id});
    if(!current())return;
    result=response;
    const {packets,inbox}=result;
    const cards=inbox.map((r,i)=>'<div class="sv-review">'+details('<strong>'+e(r.summary)+'</strong> • '+e(r.author)+
      '<br><small>'+e(new Date(r.at).toLocaleString())+'</small>',(r.image?btn('photo'+r.id,'Photo'):'')+btn('review'+i,'Review',true))+
      (r.note?'<p>'+e(r.note)+'</p>':'')+'</div>').join('');
    const field=packets.find(p=>p.audience==='field');
    status.textContent=s?inbox.length+(inbox.length===100?' or more':'')+' reports awaiting review for '+s.name:'Create a booking to issue field and client copies.';
    panel.innerHTML=!s?'':'<div class="op-split">'+box('Connected field guide','<p>Share runs, cables, names, schedule, tasks and tagged gear with this booking’s field accounts. No rates or client terms.</p><p>'+
      (field?'Published '+e(new Date(field.at).toLocaleString()):'No field copy issued.')+'</p>'+btn('field',field?'Update field guide':'Publish field guide'))+
      box('Client review',q?'<p>'+e(q.recipient||q.client)+' • '+e(stale(s)?'Proposal changed • reissue required':q.stage)+' • $'+e(q.amount.toFixed(2))+'</p>'+
        '<p>'+e(q.note||'')+'</p>'+btn('client','Issue new review'): '<p>Send one selected proposal tier and a design preview to a client account. Responses are tied to that revision.</p>'+btn('client','Preview & issue'))+
      '</div>'+box('Inbox',cards||'<p>All caught up. Refresh after the next field submission.</p>')+
      '<details class="op-card"><summary>Processed field reports & decisions</summary>'+
      (s.portal?.reviews||[]).slice().reverse().map(r=>details('<b>'+e(r.action)+' • '+e(r.summary)+'</b><br>'+e(r.note||'')+'<br><small>'+e(r.author)+' / '+e(r.operator)+' • '+e(new Date(r.at).toLocaleString())+'</small>',r.image?btn('photo'+r.id,'Photo'):'')).join('')+'</details>'+
      (packets.length?btn('withdraw','Withdraw all published copies'):'');
  }
  async function changed(){
    await ctx.list();
    if(current())await load();
  }
  function add(){
    ctx.openDialog('Create access key','<label>Operator or client<input name="name" required maxlength="24"></label>'+
      '<label>Role<select name="role"><option value="technician">Technician</option><option value="warehouse">Warehouse</option><option value="client">Client</option><option value="planner">Planner • all bookings</option><option value="admin">Administrator • full access</option></select></label>'+
      '<p>Technician, warehouse and client keys only apply to '+e(s?.name||'a selected booking')+'. Planners and administrators see every booking, including pay rates. Only administrators manage accounts.</p>'+
      '<label>Valid for days<input type="number" min="1" max="365" required value="30" name="days"></label>','Create private key',async v=>{
        idle();
        const scoped=!['admin','planner'].includes(v.role);
        requireThat(!scoped||s,'Select a booking first.');
        const issued=await api(session,{action:'grant',role:v.role,days:Number(v.days),name:v.name,show:s?.id});
        ctx.openDialog('Save this key now','<p>'+e(v.name)+' / '+e(v.role)+' • '+e(scoped?s.name:'Full Operations data')+'</p>'+
          '<p>Share the server address and key privately. This key is displayed once. Revoke access if it is misplaced.</p><p>'+e(session.origin)+'</p><input readonly aria-label="Private access key" value="'+e(issued.key)+'">');
        void load().catch(err=>ctx.toast(err.message));
      });
  }
  function client(){
    requireThat(clients().length,'An administrator needs to create a client key for this booking first.');
    requireThat(tiers().length,'Build a proposal under Financials first.');
    ctx.openDialog('Review client copy','<label>Recipient<select name="client">'+clients().map(c=>'<option value="'+e(c.id)+'">'+e(c.name)+' • '+e(c.id.slice(-6))+'</option>').join('')+'</select></label>'+
      '<label>Proposal tier<select name="tier">'+tiers().map((t,i)=>'<option value="'+i+'">'+e(t.name)+' • $'+t.total.toFixed(2)+'</option>').join('')+'</select></label>'+
      '<div class="sv-tier"></div><label>Design and scope<textarea required maxlength="5000" name="design"></textarea></label>'+
      '<label>Optional rendering • choose or paste an image<input name="image" type="file" accept="image/png,image/jpeg"></label><div class="sv-image"></div>'+
      '<p>Replaces earlier client access to this proposal. Review includes the show name, venue, company, reference, terms, selected tier and its package details.</p>',
      'Issue to this client',async v=>{
        revision();
        requireThat(!busy,'Wait for the image to finish loading.');
        const index=Number(v.tier);
        const reference=!s.impact?root.TSAVImpact?.projection(db,s):undefined;
        await api(session,{action:'publish',tag:session.tag,show:s.id,audience:v.client,tier:{index,amount:tiers()[index].total},
          design:v.design,image,reference});
        close();await changed();
      });
    const form=document.querySelector('#modal form'),select=form.elements.tier;
    let image='',busy=false;
    (select.onchange=()=>{
      const t=tiers()[Number(select.value)];
      form.querySelector('.sv-tier').innerHTML='<p>Prepared for '+e(s.proposal.client||'Unnamed client')+'</p>'+t.lines.map(l=>'<p><b>'+e(l.name)+'</b> '+e(l.detail)+' • '+e(l.qty)+' × $'+e(l.price)+' '+e(l.option)+'</p>').join('')+
        '<small>'+e(s.proposal.terms)+' '+e(s.proposal.expires||'')+'</small>';
    })();
    const display=form.querySelector('.sv-image');
    async function preview(file){
      if(busy)return;
      busy=true;image='';display.textContent='Preparing image…';
      try{
        image=await scaled(file);
        display.innerHTML='<img alt="Selected rendering" src="'+image+'">';
      }catch(error){display.textContent=error.message}
      finally{busy=false}
    }
    form.elements.image.onchange=event=>preview(event.target.files[0]);
    form.onpaste=event=>{if(event.clipboardData?.files.length)preview(event.clipboardData.files[0])};
  }
  const respond=async event=>{
    const button=event.target.closest('[data-sv]'),key=button?.dataset.sv;
    if(!key)return;
    try{
      if(key==='leave')return await ctx.connect('leave');
      if(key==='reload')return await changed();
      if(key==='add')return add();
      requireThat(result,'Wait for the connection or click Refresh inbox.');
      if(key==='audit'){
        ctx.openDialog('Access & history','<p>'+e(session.origin)+'</p>'+result.accounts.map(a=>details('<b>'+e(a.name)+'</b> • '+e(a.role)+' / '+
          e(db.shows.find(x=>x.id===a.assignment)?.name||'All bookings')+' • '+e(a.id.slice(-6))+'<br>Expires '+e(new Date(a.expires*1000).toLocaleDateString()),
          admin&&a.id!==who.id?btn('revoke'+a.id,'Revoke'):'')).join('')+
          (admin?'<h3>Recent activity</h3>'+result.audit.map(a=>'<p>'+e(a.at)+' • '+e(a.name||'Setup')+' / '+e(a.action)+' • '+e(a.reference)+'</p>').join(''):''));
        document.querySelector('#modal form').onclick=respond;return;
      }
      if(key.startsWith('revoke')){
        const id=key.slice(6),a=result.accounts.find(x=>x.id===id);
        ctx.openDialog('Revoke '+a.name+'?', '<p>The key will stop working immediately.</p>','Revoke',async()=>{
          await api(session,{action:'revoke',id});close();await load();
        });return;
      }
      if(key==='client')return client();
      if(key==='field'||key==='withdraw'){
        const field=key==='field';
        ctx.openDialog(field?'Publish current field guide?':'Withdraw all published copies?',
          '<p>'+e(s.name)+' • '+(field?'Existing offline field reports remain queued for review. Only assigned technicians and warehouse accounts can read this snapshot.':'All field and client accounts will lose access to the current copies. Previously downloaded files cannot be recalled.')+'</p>',
          field?'Publish':'Withdraw',async()=>{
            revision();
            await api(session,{action:field?'publish':'withdraw',tag:session.tag,show:s.id,audience:'field',
              details:field?root.TSAVOperations.mobileData(db,s):undefined});
            close();await changed();
          });return;
      }
      if(key.startsWith('photo')){
        const {image}=await api(session,{action:'image',id:key.slice(5)});
        if(current()&&/^data:image\/jpeg;base64,[A-Za-z0-9+/=]+$/.test(image))
          ctx.openDialog('Field photo','<div class="sv-image"><img alt="Field attachment" src="'+image+'"></div>');
        return;
      }
      if(key.startsWith('review')){
        const row=result.inbox[Number(key.slice(6))];
        let error='';
        if(row.update)try{
          const {changes}=root.TSAVOperations.reviewField(db,s,row.update);
          error=changes.filter(c=>c.status!=='Ready').map(c=>c.status+' • '+c.reason).join(' / ');
          if(!error)root.TSAVOperations.reconcile(db,s,row.update);
        }catch(err){error=err.message}
        ctx.openDialog(row.summary,'<p>'+e(row.author)+' • '+e(row.at)+'</p><p>'+e(row.note||'')+'</p>'+
          (error?'<p>'+e(error)+' Cancel to leave in the inbox or mark reviewed without applying changes.</p>':'')+
          (row.update&&!error?'<label><select name="action"><option value="Applied">Apply to this booking</option><option value="Reviewed">Mark reviewed without changing the booking</option></select></label>':''),
          'Confirm review',v=>{idle();record(db,s,row,v.action||'Reviewed',who.name);close();ctx.save('Field report processed.');});
      }
    }catch(error){ctx.toast(error.message)}
  };
  work.onclick=respond;
  load().catch(error=>{status.textContent=error.message});
}
function studio(id,request){
  const s=sessions.get(id);
  requireThat(s,'Sign in to the production server first.');
  return api(s,{...request,action:'studio'});
}
function station(id,kind,info,read){
 const s=sessions.get(id);
 if(!s||!root.TSAVStations)return ()=>{};
 return root.TSAVStations.start(kind,req=>sessions.get(id)===s&&api(s,req),()=>({...info(),rtt:s.rtt}),read);
}
const apiObject={station,studio,signIn,sessionUser,live,cache,recover,job,accepted,setChannels,renew,render,address,approved,pending,record,validate};
root.TSAVServer=apiObject;
if(typeof module!=='undefined')module.exports=apiObject;
})(globalThis);
