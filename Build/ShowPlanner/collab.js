// Share positions and rotations only. The native editor still owns the room,
// asset content, undo transactions and project saves.
(function(root){
'use strict';
const same=(a,b)=>!!a&&!!b&&a.every((x,i)=>Math.abs(x-b[i])<.0001);
const hue=id=>['#ffbf66','#68d3ff','#a2e28a','#f191ce','#b0a6ff','#60e4cb'][[...id].reduce((a,x)=>a+x.charCodeAt(0),0)%6];
function reconcile(local,shared,seen,locks){
 const edits=[],conflicts=new Set(),send=[];
 for(const x of local){
  const y=shared.get(x.id);if(!y)continue;
  const before=seen.get(x.id)||y.base,mine=locks[x.id]?.[2];
  if(same(x.pose,y.pose)){seen.set(x.id,x.pose);continue}
  if(x.locked){conflicts.add(x.id);continue}
  if(same(x.pose,before))edits.push({id:x.id,before:x.pose,pose:y.pose});
  else if(mine&&same(y.pose,before))send.push(x);
  else conflicts.add(x.id);
 }
 return {edits,conflicts,send};
}
function mount(ctx,native){
 const mast=document.getElementById('mast');if(!mast||!ctx.scene.id)return;
 const esc=ctx.esc,b=document.createElement('button'),panel=document.createElement('aside');
 b.textContent='Share layout';b.setAttribute('aria-expanded','false');b.id='co-launch';
 mast.querySelector('.row').prepend(b);panel.id='co-panel';panel.hidden=true;document.body.append(panel);
 const $=k=>panel.querySelector('[data-co="'+k+'"]');
 panel.innerHTML='<header><strong>Shared 3D layout</strong><button data-co="hide">Minimize</button></header>'+
 '<p>Use the same saved room on each design desk. Claim an object before moving it. Shared moves are undoable. Save the room to keep the result.</p>'+
 '<form data-co="login"><label>Production server<input name="origin" type="url" value="http://127.0.0.1:8791" required></label><label>Backup gateway (optional, receives the same key)<input name="backup" type="url" placeholder="Trusted listener only"></label>'+
 '<label>Planner key<input type="password" name="key" required autocomplete="off"></label><button>Sign in</button></form>'+
 '<form hidden data-co="booking"><label>Booking<select name="show" required></select></label><button>Join room</button></form>'+
 '<div data-co="room" hidden><small data-co="who"></small><input data-co="filter" placeholder="Filter objects" aria-label="Filter shared objects">'+
 '<div data-co="items"></div><div data-co="links"></div></div><output role="status" data-co="status"></output><button hidden data-co="leave">Disconnect</button>';
 let session,show,version=0,working=false,manual=false,local=[],locks={},conflicts=new Set(),lastRenewal=0,rendered='';
 const studio=root.TSAVStudio?.mount(ctx,panel,native);
 let endpoint='';
 const shared=new Map(),seen=new Map(),stuck=new Set(),windowId=crypto.randomUUID();
 const status=t=>$('status').textContent=t;
 const display=visible=>{b.setAttribute('aria-expanded',String(visible));panel.hidden=!visible};
 b.onclick=()=>display(panel.hidden);$('hide').onclick=()=>display(false);
 const api=data=>root.TSAVServer.live(session.id,{project:ctx.scene.id,window:windowId,show,...data});
 const markers=()=>Object.fromEntries(Object.entries(locks).map(([id,v])=>[id,hue(v[1])]));
 const merge=data=>{
  shared.set(data.id,data);
  if(data.owner)locks[data.id]=[data.owner,data.ownerId,data.mine];else delete locks[data.id];
 };
 function draw(){
  const q=$('filter').value.trim().toLowerCase();
  const sorted=local.filter(x=>[x.name,x.id].join(' ').toLowerCase().includes(q)).sort((a,b)=>
   (conflicts.has(b.id)-conflicts.has(a.id))||(Number(!!locks[b.id])-Number(!!locks[a.id]))||(b.selected-a.selected)||a.name.localeCompare(b.name));
  const html=sorted.slice(0,150).map(x=>{
   const lock=locks[x.id],mine=lock?.[2],conflict=conflicts.has(x.id);
   const act=(k,title)=>'<button data-act="'+k+'" data-id="'+esc(x.id)+'">'+title+'</button>';
   return '<article><div><b>'+esc(x.name||'Object')+' · '+esc(x.id.slice(-6))+'</b>'+
    (x.selected?' · selected':'')+'<small>'+x.pose.slice(0,3).map(n=>(n/100).toFixed(2)).join(' / ')+' m</small>'+
    (lock?'<strong style="color:'+hue(lock[1])+'">'+esc(lock[0])+(mine?' · you':'')+'</strong>':'')+
    (conflict?'<small class="co-warn">Local and shared positions differ. '+esc(shared.get(x.id)?.author)+' moved to '+shared.get(x.id).pose.slice(0,3).map(n=>(n/100).toFixed(2)).join(' / ')+' m</small>':'')+'</div><div>'+
    (x.locked?'Locked':(mine?act('release','Release'):lock?'In use':act('claim','Claim'))+
    (conflict?act('take','Use shared')+(mine?act('publish','Send local'):''):''))+'</div></article>';
  }).join('');
  if(html!==rendered){$('items').innerHTML=rendered=html}
  $('links').textContent='Showing '+Math.min(150,sorted.length)+' of '+sorted.length+' objects · '+conflicts.size+' differences';
  b.textContent=conflicts.size?'Layout · '+conflicts.size+' to review':'Layout · connected';
 }
 $('filter').oninput=draw;
 function applySnapshot(result){
  if(result.busy)return false;
  if(!result.items)throw Error('Update the native planner and reopen this room.');
  local=result.items;
  for(const x of local)if(result.applied.includes(x.id)){seen.set(x.id,x.pose);stuck.delete(x.id)}
  return true;
 }
 async function edit(op,obj){
  const y=shared.get(obj.id);
  const data=await api({op,id:obj.id,version:y?.version||0,pose:obj.pose});
  if(!show)return;
  merge(data.object);
  if(op==='move'||!y)seen.set(obj.id,obj.pose);
 }
 async function poll(){
  if(!show||working||manual)return;
  const epoch=version;working=true;
  try{
   const known=Object.fromEntries([...shared].map(([id,x])=>[id,x.version]));
   const data=await api({op:'layout',known});
   if(epoch!==version)return;
   locks=data.locks;
   for(const id of data.removed||[]){shared.delete(id);stuck.delete(id);seen.delete(id)}
   for(const y of data.edits){shared.set(y.id,y);stuck.delete(y.id)}
   const result=await native({edits:[],markers:markers()});
   if(epoch!==version||!applySnapshot(result))return;
   const diff=reconcile(local,shared,seen,locks);
   conflicts=diff.conflicts;
   const batch=diff.edits.filter(x=>!stuck.has(x.id)).slice(0,32);
   if(batch.length){
    const r=await native({edits:batch});
    if(epoch!==version)return;
    if(applySnapshot(r))for(const x of batch)if(!r.applied.includes(x.id))stuck.add(x.id);
   }
   for(const x of stuck)conflicts.add(x);
   for(const x of diff.send){
    if(epoch!==version)return;
    await edit('move',x);
   }
   if(Date.now()-lastRenewal>5000){
    for(const x of local.filter(x=>locks[x.id]?.[2])){
     if(epoch!==version)return;
     await edit('claim',x);
    }
    lastRenewal=Date.now();
   }
   if(epoch!==version)return;
   draw();
   const missing=[...shared.keys()].filter(id=>!local.some(x=>x.id===id)).length;
   status('Synced · '+Object.keys(locks).length+' claims'+(missing?' · '+missing+' objects missing locally':''));
  }catch(e){
   if(epoch===version){status(e.message+' Local edits stay on this PC until reconciled.');b.textContent='Layout · check sync'}
  }finally{working=false}
 }
 $('items').onclick=async e=>{
  const el=e.target.closest('[data-act]');if(!el||manual||!show)return;
  const {act,id}=el.dataset;
  manual=true;
  try{
   while(working&&show)await new Promise(resolve=>setTimeout(resolve,40));
   if(!show)return;
   const x=local.find(x=>x.id===id);if(!x)return;
   if(act==='take'){
    const res=await native({edits:[{id,before:x.pose,pose:shared.get(id).pose}]});
    if(!applySnapshot(res)||!res.applied.includes(id))throw Error('Finish moving or unlock this object before applying.');
   }else if(act==='publish'){
    if(confirm('Replace the shared transform with the local position and rotation?'))await edit('move',x);
   }else{
    if(act==='release'&&!same(x.pose,shared.get(id)?.pose)&&!confirm('Release without publishing the divergent local position?'))return;
    await edit(act,x);
   }
   status('Updated '+x.name);draw();
  }catch(error){status(error.message)}finally{manual=false}
 };
 $('login').onsubmit=async e=>{
  e.preventDefault();const form=e.target,data=new FormData(form);
  form.querySelector('button').disabled=true;
  try{
   endpoint=new URL(data.get('origin')).origin;
   session=await root.TSAVServer.signIn(data.get('origin'),data.get('key'),data.get('backup'));
   form.elements.key.value='';$('leave').hidden=false;
   const {shows}=await api({op:'list'});
   if(!shows.length)throw Error('Create a booking in Show Operations first.');
   $('booking').elements.show.innerHTML=shows.map(s=>'<option value="'+esc(s.id)+'">'+esc(s.name)+'</option>').join('');
   form.hidden=true;$('booking').hidden=false;status('Choose the matching booking for '+ctx.scene.name+'.');
  }catch(error){status(error.message);if(session)await disconnect(false)}
  finally{form.querySelector('button').disabled=false}
 };
 $('booking').onsubmit=e=>{
  e.preventDefault();show=e.target.elements.show.value;
  if(!show)return;
  studio?.connect(session,show,endpoint);
  $('who').textContent=session.user.name+' · '+e.target.elements.show.selectedOptions[0].textContent+' · '+ctx.scene.name;
  e.target.hidden=true;$('room').hidden=false;status('Connecting');poll();
 };
 async function disconnect(clear=true){
  const s=session;
  ++version;
  const release=show?api({op:'leave'}).catch(()=>{}):Promise.resolve();
  studio?.leave();session=show=null;locks={};shared.clear();seen.clear();stuck.clear();conflicts.clear();local=[];rendered='';
  $('items').replaceChildren();$('leave').hidden=$('room').hidden=$('booking').hidden=true;$('login').hidden=false;
  b.textContent='Share layout';if(clear)status('Disconnected. Save the room to retain accepted moves.');
  await release;if(s)await root.TSAVServer.job({action:'close',id:s.id});
 }
 $('leave').onclick=()=>disconnect();
 const handle=setInterval(poll,650);
 root.addEventListener('pagehide',()=>{clearInterval(handle);disconnect()},{once:true});
}
root.TSAVCollab={mount,reconcile};
if(typeof module!=='undefined')module.exports=root.TSAVCollab;
})(globalThis);
