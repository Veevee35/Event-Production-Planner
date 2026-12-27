// Design review, selective room exchange and content-verified media downloads.
// Credentials stay inside the authenticated session manager.
(function(root){
'use strict';
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
const block=1048576;
const hash=async bytes=>Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',bytes)),b=>b.toString(16).padStart(2,'0')).join('');
const digest=s=>hash(Uint8Array.from(atob(s),c=>c.charCodeAt(0)));
const manifest=async chunks=>hash(new TextEncoder().encode(chunks.join('')));
const same=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
function records(snapshot,cable){
 const items=new Map(snapshot.objects.map(x=>[x.id,x]));
 if(cable)items.set('@cable',cable);
 return items;
}
function compare(local,remote){
 const changed=[];
 for(const key of new Set([...local.keys(),...Object.keys(remote)])){
  const mine=local.get(key)??null,theirs=remote[key]?.value??null;
  if(same(mine,theirs))continue;
  const name=key==='@cable'?'Cable routing and port assignments':(mine||theirs).name;
  changed.push({item:key,name,mine,theirs,rev:remote[key]?.rev||0,
    diff:!mine?'Shared only':!theirs?(remote[key]?'Removed on server':'Local only'):key==='@cable'?'Routing changed':
    ['family','state','name','pose','visible','kind'].filter(k=>!same(mine[k],theirs[k])).map(k=>k==='state'?'settings':k).join(', ')||'Record'});
 }
 return changed;
}
async function upload(pick,local,api,prior,progress,report=()=>{}){
 const chunks=[];
 for(let index=0;index<Math.ceil(pick.size/block);index++){
  report('Upload',index,Math.ceil(pick.size/block));
  progress('Sending '+pick.name+' · '+(index+1)+' / '+Math.ceil(pick.size/block));
  const {data}=await local({op:'source',token:pick.token,index});
  const id=await digest(data);
  check((await api({op:'upload',data,digest:id})).digest===id,'The server could not verify this chunk.');
  chunks.push(id);
 }
 const file=await api({op:'file',name:pick.name,size:pick.size,chunks,prior});
 check(file.id===await manifest(chunks),'Manifest mismatch. Verify media again.');
 return file;
}
async function transfer(file,local,api,progress,report=()=>{}){
 const {name,id,chunks,size}=file;
 check(Number.isInteger(size)&&size>0&&size<=2147483648&&Array.isArray(chunks)&&chunks.length===Math.ceil(size/block)&&id===await manifest(chunks),'Invalid media manifest.');
 const job=(op,more={})=>local({op,id,name,...more});
 const verified=async()=>{
  if((await job('stat')).size!==size)return false;
  for(let index=0;index<chunks.length;index++){
   report('Verify',index,chunks.length);
   progress('Checking '+name+' · '+(index+1)+' / '+chunks.length);
   if(await digest((await job('read',{index})).data)!==chunks[index])return false;
  }
  return true;
 };
 if(await verified())return;
 for(const [index,d] of chunks.entries()){
  report('Download',index,chunks.length);
  progress('Receiving '+name+' · '+(index+1)+' / '+chunks.length);
  const {data}=await api({op:'download',digest:d});
  check(await digest(data)===d,'Damaged media block. Retry to download this file again.');
  await job('write',{index,data});
 }
 await job('finish');
 check(await verified(),'Disk verification failed for '+name);
}
function mount(ctx,panel,native){
 const e=ctx.esc,svg=root.TSAVSheets62;
 const dialog=document.createElement('dialog');dialog.id='sd-room';document.body.append(dialog);
 const launch=document.createElement('button');launch.textContent='Drawing set';launch.title='Generate dimensioned plans and elevations';launch.id='sd-launch';
 document.querySelector('#mast .row').prepend(launch);
 panel.querySelector('[data-co="room"]').insertAdjacentHTML('afterbegin','<div class="sd-bar"><button data-sd-open>Design revisions</button><button data-sd-media>Media</button><button data-sd-review>Review</button><output data-sd-health></output></div>');
 const health=panel.querySelector('[data-sd-health]');
 let session=null,show='',state={},scope='',epoch=0,busy=false,syncing=false,auto=true,verified=new Set(),checked=false,preview,locked=false,tab,autoHint='',syncTick=0;
 const api=async r=>{
  const before=epoch;
  check(session,'Sign into Share layout and join a booking first.');
  const result=await root.TSAVServer.studio(session.id,{...r,show,project:ctx.scene.id});
  check(before===epoch,'Booking changed.');return result;
 };
 const file=r=>ctx.studioCall('asset',r);
 const $=k=>dialog.querySelector('[data-sd="'+k+'"]');
 const btn=(k,label,extra='')=>'<button type="button" data-sd="'+k+'" '+extra+'>'+label+'</button>';
 const say=t=>{if($('status'))$('status').textContent=t};
 const step=async fn=>{
  if(busy)return;busy=true;dialog.setAttribute('aria-busy','true');
  try{await fn()}catch(err){say(err.message)}finally{busy=false;dialog.removeAttribute('aria-busy')}
 };
 function status(){
  const count=state.files?.filter(x=>verified.has(x.name+x.id)).length||0;
  health.textContent=(locked?'Show locked · ':'')+'R'+(state.rev||0)+' · '+count+'/'+(state.files?.length||0)+' files checked '+autoHint;
  health.classList.toggle('warning',locked||!!autoHint);
  if($('lockstate'))$('lockstate').textContent=state.lock?'Locked by '+state.lock.who+' · '+state.lock.reason:'Design edits enabled';
  if($('lock'))$('lock').textContent=locked?'Unlock show':'Lock show';
 }
 async function sync(){
  if(syncing||!session)return;
  const key=epoch;syncing=true;
  try{
   for(const f of state.files||[]){
    if(!session||epoch!==key||!auto)return;
    if(verified.has(f.name+f.id))continue;
    await transfer(f,file,api,t=>{autoHint=t;status();if(tab==='media')say(t)},progress);
    verified.add(f.name+f.id);
   }
   autoHint='';if(tab==='media')listFiles();
  }catch(err){autoHint=err.message;auto=false;if(tab==='media')say(autoHint)}
  finally{progress();syncing=false;status()}
 }
 async function update(){
  const next=await api({op:'status'});
  const lock=!!next.lock;
  if(!checked||locked!==lock){
   await ctx.studioCall('showlock',{scope,locked:lock});
   ctx.setLock(lock);locked=lock;checked=true;
  }
  state=next;status();
  if(auto&&!busy&&!locked)sync();
 }
 let stopBeat,progress64=null;
 const progress=(direction,index,count)=>{
  progress64=direction?{direction,progress:Math.round(100*index/count)}:null;
 };
 function connect(user,key,host){
  stopBeat?.();
  ++epoch;session=user;show=key;scope=host+'|'+show;
  state={};checked=false;verified.clear();autoHint='';auto=true;
  if(dialog.open)dialog.close();
  if(ctx.readStation)stopBeat=root.TSAVServer.station?.(user.id,'Design',()=>({
   scope:show+' / '+ctx.scene.id,revision:checked?state.rev:undefined,pending:busy?1:0,...progress64,
   sync:checked?(locked?'Show locked':'Revision '+(state.rev||0)):'Pending',
   files:state.files?.length,missing:state.files?.filter(f=>!verified.has(f.name+f.id)).length
  }),ctx.readStation);
  update().catch(err=>health.textContent=err.message);
 }
 function leave(){
  stopBeat?.();
  ++epoch;session=null;checked=false;verified.clear();if(dialog.open)dialog.close();
 }
 setInterval(()=>{if(session&&!syncTick){syncTick=1;update().catch(err=>health.textContent=err.message).finally(()=>syncTick=0)}},2800);
 function frame(page,html){
  tab=page;
  dialog.innerHTML='<div class="sd-head"><strong>'+e(ctx.scene.name)+'</strong>'+btn('close','Close')+'</div><div class="sd-tabs">'+
    Object.entries({draw:'Drawings',change:'Design revisions',history:'History',media:'Media',review:'Review & as-built'}).map(([k,t])=>btn('go-'+k,t,(k===page?'class="sd-on" ':'')+(k!=='draw'&&!session?'disabled':''))).join('')+'</div><main>'+html+'</main><output role="status" data-sd="status"></output>';
  $('close').onclick=()=>dialog.close();
  dialog.querySelectorAll('[data-sd^="go-"]').forEach(b=>b.onclick=()=>{if(!busy)open(b.dataset.sd.slice(3))});
  if(!dialog.open)dialog.showModal();
  status();
 }
 const views=['Top','Front','Side','Section','3D'];
 const opts=xs=>xs.map(x=>'<option>'+e(x)+'</option>').join('');
 function draw(){
  const items=svg.objects(ctx.scene);
  frame('draw','<div class="sd-grid"><label>Sheet title<input data-sd="title" maxlength="120" value="'+e(ctx.scene.name)+'"></label><label>Revision<input data-sd="rev" value="A"></label><label>Prepared by<input data-sd="by" value="'+e(session?.user.name||'')+'"></label><label>View<select data-sd="view">'+opts(views)+'</select></label><label>Section X (m)<input data-sd="x" type="number" step=".1" value="0"></label>'+btn('print','Export drawing set')+'</div><div data-sd="preview"></div><p>Room axes in metres. Heights use object reference points. Verify physical trim and dimensions on site. Export includes four printable views and an assembly schedule.</p>');
  const render=()=>$('preview').innerHTML=svg.drawing(items,$('view').value,+$('x').value);
  $('x').onchange=$('view').onchange=render;render();
  $('print').onclick=()=>step(async()=>{
   check(items.length,'Add equipment to the room first.');
   const html=svg.documentSet(ctx.scene,items,$('title').value,$('rev').value,$('by').value,+$('x').value);
   const path=await ctx.download('Construction-drawings.html',new Blob([html],{type:'text/html'}));
   say(path?'Saved '+path:'Check the Exports folder or browser downloads.');
  });
 }
 async function compareRoom(){
  const shot=await ctx.variant({op:'studioCapture'});
  const local=records(shot,ctx.state.cable);
  const {items}=await api({op:'fetch'});
  const rows=compare(local,items);
  preview={shot,local,rows,cable:JSON.stringify(ctx.state.cable)};
  $('diff').innerHTML='<label><input data-sd="all" type="checkbox"> Select all '+rows.length+' differences</label>'+
    rows.map((x,i)=>'<label class="sd-row"><input type="checkbox" data-i="'+i+'"><b>'+e(x.name)+'</b><span>'+e(x.diff)+' · R'+x.rev+'</span><small>'+e(x.item.slice(-8))+'</small></label>').join('');
  if(root.TSAVRecovery64){
   const labels=$('diff').querySelectorAll('.sd-row');
   rows.forEach((x,i)=>{
    if(!x.mine||!x.theirs||x.item==='@cable'||x.mine.family!==x.theirs.family)return;
    const details=document.createElement('details');
    const summary=document.createElement('summary');
    summary.textContent='Compare properties · '+x.name;
    details.append(summary);labels[i].after(details);
    details.ontoggle=()=>{
     if(!details.open||details.querySelector('form'))return;
     try{
      const plan=root.TSAVRecovery64.design(x.mine,x.theirs);
      const form=document.createElement('form');
      form.innerHTML='<p>Build a local version. Publish after reviewing the result.</p>'+root.TSAVRecovery64.propertyTable(plan.fields,e)+'<button type="submit">Apply reviewed properties to room</button>';
      form.onsubmit=evt=>{
       evt.preventDefault();
       step(async()=>{
        check(!locked&&preview?.shot===shot,'Compare the unlocked room again.');
        const merged=plan.apply(Object.fromEntries(new FormData(form)));
        const fresh=await ctx.variant({op:'studioCapture'});
        const remote=await api({op:'fetch'});
        check(shot.basis===fresh.basis&&remote.items[x.item]?.rev===x.rev,'The room changed. Compare again.');
        await ctx.variant({op:'studioApply',basis:shot.basis,objects:shot.objects.map(o=>o.id===x.item?merged:o)});
        await compareRoom();say('Properties combined locally. Review before publishing and saving the room.');
       });
      };
      details.append(form);
     }catch(error){say(error.message)}
    };
   });
  }
  $('all').onchange=()=>dialog.querySelectorAll('[data-i]').forEach(b=>b.checked=$('all').checked);
  say(rows.length?'Choose the changes to exchange. A missing item on the source side removes it on the destination.':'The native equipment, lighting program and cable plan match.');
 }
 async function useChanges(send){
  check(!locked&&preview,'Unlock the show and compare first.');
  const {shot,local,rows,cable}=preview;
  const diff=[...dialog.querySelectorAll('[data-i]:checked')].map(b=>rows[+b.dataset.i]);
  check(diff.length,'Choose at least one change.');
  const gone=diff.filter(x=>!(send?x.mine:x.theirs)).length;
  check(!gone||$('delete').checked,'Review the '+gone+' removal(s) and check Allow removals.');
  const fresh=await ctx.variant({op:'studioCapture'});
  check(shot.basis===fresh.basis&&cable===JSON.stringify(ctx.state.cable),'Local design changed. Compare again.');
  if(send){
   await api({op:'commit',reason:$('reason').value,changes:diff.map(({item,rev,mine})=>({item,rev,value:mine}))});
   $('reason').value='';
  }else{
   const remote=await api({op:'fetch'});
   const after=new Map(local);
   for(const d of diff){
    check((remote.items[d.item]?.rev||0)===d.rev,'Shared design changed. Compare again.');
    if(d.theirs)after.set(d.item,d.theirs);else after.delete(d.item);
   }
   if(diff.some(d=>d.item!=='@cable'))await ctx.variant({op:'studioApply',basis:shot.basis,objects:[...after].filter(([k])=>k!=='@cable').map(([,v])=>v)});
   if(diff.some(d=>d.item==='@cable'))await ctx.setStudioCable(after.get('@cable'));
  }
  $('delete').checked=false;await update();await compareRoom();
  say((send?'Published ':'Applied ')+diff.length+' change(s). Check patch and routes, then save the room.');
 }
 function changes(){
  frame('change','<div class="sd-actions"><b data-sd="lockstate"></b>'+(session.user.role==='admin'?btn('lock','Lock show'):'')+btn('compare','Compare again')+'</div>'+
   '<p>Compare unlocked stage, truss, drape, lighting, PA, video and cable changes. Stop playback and disarm Art-Net before applying. Use the same saved room on each desk.</p>'+
   '<label>Reason for publication or lock<input data-sd="reason" maxlength="300" placeholder="e.g. Director approved revised stage left trim"></label>'+
   '<div class="sd-actions">'+btn('publish','Publish selected → server')+btn('take','Apply selected → room')+'<label><input data-sd="delete" type="checkbox"> Allow removals</label></div><div data-sd="diff"></div>');
  if($('lock'))$('lock').onclick=()=>step(async()=>{await api({op:'lock',locked:!locked,reason:$('reason').value});await update();say(locked?'Show locked. Confirm all design desks are connected.':'Editing enabled.');});
  $('compare').onclick=()=>step(compareRoom);$('publish').onclick=()=>step(()=>useChanges(true));$('take').onclick=()=>step(()=>useChanges(false));
  step(async()=>{await update();await compareRoom()});
 }
 function history(){
  frame('history','<div class="sd-actions"><input data-sd="query" placeholder="Name, ID, person or reason">'+btn('search','Search')+'</div><p>Undo a shared item’s latest change. Other items stay as they are. Apply the restored record from Design revisions on each desk.</p><label>Reason for rollback<input data-sd="why" maxlength="300"></label><div data-sd="log"></div>');
  const search=async()=>{
   const {rows}=await api({op:'history',q:$('query').value});
   $('log').innerHTML=rows.map(r=>'<article><strong>R'+r.rev+' · '+e(r.label)+'</strong> · '+e(r.who)+' · '+e(new Date(r.at).toLocaleString())+'<p>'+e(r.reason)+'</p>'+(r.item==='@lock'?'':btn('undo-'+r.rev,'Revert this change'))+'</article>').join('')||'No matching revisions.';
   for(const b of dialog.querySelectorAll('[data-sd^="undo-"]'))b.onclick=()=>step(async()=>{await api({op:'restore',rev:+b.dataset.sd.split('-')[1],reason:$('why').value});await search();say('Shared version restored. Compare it with your room.')});
  };
  $('search').onclick=()=>step(search);step(search);
 }
 function listFiles(){
  if(!$('files'))return;
  $('files').innerHTML=(state.files||[]).map(f=>'<article><b>'+e(f.name)+'</b> · '+(f.size/1048576).toFixed(2)+' MiB · '+e(f.who)+' · '+(verified.has(f.name+f.id)?'Verified':'Pending')+'<small>'+e(f.id)+'</small></article>').join('')||'No shared files.';
  $('auto').checked=auto;status();
 }
 function media(){
  frame('media','<p>Files published here download automatically on connected design PCs before Show Lock. Choose only material cleared for this booking. Re-link the downloaded copies in the local project.</p><div class="sd-actions">'+btn('send','Choose and publish file')+btn('verify','Verify and repair')+btn('folder','Open media folder')+'<label><input type="checkbox" data-sd="auto"> Auto receive</label></div><div data-sd="files"></div>');
  listFiles();
  $('folder').onclick=()=>step(()=>file({op:'folder'}));
  $('auto').onchange=()=>{auto=$('auto').checked;if(auto)sync()};
  $('verify').onclick=()=>{if(!syncing){verified.clear();auto=true;sync()}};
  $('send').onclick=()=>step(async()=>{
   check(!locked,'Unlock the show before publishing.');
   const pick=await ctx.studioCall('pick',{name:'media'});
   if(pick.issue)throw Error(pick.issue);
   if(!pick.token)return;
   pick.name=pick.name.replace(/[^a-zA-Z0-9_. -]/g,'_');
   check(pick.name.length<=100,'Shorten this filename to 100 characters.');
   const old=state.files?.find(x=>x.name.toLowerCase()===pick.name.toLowerCase());
   if(old&&!confirm('Replace the published file '+pick.name+'?'))return;
   try{await upload(pick,file,api,old?.id,say,progress)}finally{progress()}
   await update();listFiles();say('File published. Verifying local copy.');
  });
 }
 function review(){
  frame('review','<h3>Issue a design for review</h3><p>One current drawing per audience. Issue a field guide or client proposal in Show Operations first. The selected recipient will see equipment names and geometry but no pricing from this drawing.</p>'+
  '<div class="sd-grid"><label>Recipient<select data-sd="to"><option value="field">Assigned field crew</option></select></label><label>Drawing name<input data-sd="title" maxlength="120" value="'+e(ctx.scene.name)+'"></label>'+btn('photo','Attach saved view (JPEG)')+'</div><div class="sd-actions">'+btn('issue','Issue current geometry')+btn('withdraw','Withdraw drawing')+btn('reload','Refresh reports')+btn('export','Export as-built CSV')+'</div><div data-sd="notes"></div>');
  let image='',notes=[];
  async function refresh(){
   ({notes}=await api({op:'notes'}));
   $('notes').innerHTML=notes.map((n,i)=>{
    const d=n.data,p=d.planned;
    return '<article><b>'+e(n.kind)+' · '+e(p?.name||'Entire view')+'</b> · R'+n.sheet+' '+e(n.title)+' · '+e(n.who)+' · '+e(n.state)+'<p>'+e(d.note)+'</p>'+
     '<small>'+e(d.view)+' · '+(d.u*100).toFixed(1)+'% across, '+(d.v*100).toFixed(1)+'% down · '+e(new Date(n.at).toLocaleString())+'</small>'+
     (d.xyz?'<p>Plan → measured (m) &nbsp; '+['x','y','z'].map((k,j)=>k.toUpperCase()+' '+p[k].toFixed(3)+' → '+d.xyz[j].toFixed(3)).join(' · ')+'</p>':'')+
     '<div class="sd-actions">'+btn('pin-'+i,'Show pin')+(d.image?btn('view-'+i,'Photo'):'')+(d.xyz?btn('position-'+i,'Use measured position'):'')+
     '<select data-sd="state-'+i+'">'+['Open','Accepted','Addressed','Needs work'].map(x=>'<option '+(n.state===x?'selected':'')+'>'+x+'</option>').join('')+'</select>'+
     '<input data-sd="reply-'+i+'" placeholder="Review note" maxlength="500" value="'+e(n.reply)+'">'+btn('answer-'+i,'Record review')+'</div><div data-sd="detail-'+i+'"></div></article>';
   }).join('')||'<p>No responses for this room yet.</p>';
   notes.forEach((n,i)=>{
    const d=n.data;
    $('answer-'+i).onclick=()=>step(async()=>{await api({op:'resolve',id:n.id,state:$('state-'+i).value,reply:$('reply-'+i).value});await refresh();say('Response recorded.')});
    $('pin-'+i).onclick=()=>step(async()=>{
     const box=$('detail-'+i);
     if(box.innerHTML){box.replaceChildren();return}
     const {sheet}=await api({op:'drawing',id:n.sheet});
     box.innerHTML='<div style="position:relative">'+(d.view==='Photo'?'<img src="'+e(sheet.image)+'" alt="Design" style="width:100%;display:block">':svg.drawing(sheet.objects,d.view,0,n.target,d.angle))+
      '<span style="position:absolute;left:'+d.u*100+'%;top:'+d.v*100+'%;transform:translate(-50%,-50%);background:#ef6600;width:14px;height:14px;border:2px solid white;border-radius:100%"></span></div>';
    });
    if(d.image)$('view-'+i).onclick=()=>step(async()=>{const {image}=await api({op:'photo',id:n.id});$('detail-'+i).innerHTML='<img alt="Installation" src="'+e(image)+'" style="max-width:100%">'});
    if(d.xyz)$('position-'+i).onclick=()=>step(async()=>{
     await update();check(!locked,'Show locked.');
     const snap=await native({edits:[]}),obj=snap.items?.find(o=>o.id===n.target);
     check(obj&&!obj.locked,'No matching movable parent in the current room. Review the report manually.');
     check(['x','y','z'].every((k,j)=>Math.abs(d.planned[k]*100-obj.pose[j])<.15),'This object moved since issue. Reconcile the two positions manually.');
     check(confirm('Move '+obj.name+' to measured XYZ in your local room? Review and publish separately.'),'No move applied.');
     const result=await native({edits:[{id:obj.id,before:obj.pose,pose:[...d.xyz.map(v=>v*100),...obj.pose.slice(3)]}]});
     check(result.applied?.includes(obj.id),'Move rejected. Check object locks and placement.');
     say('Local position updated. Check cables and clearances before publishing.');
    });
   });
  }
  $('photo').onclick=()=>step(async()=>{
   const pick=await ctx.studioCall('pick',{name:'media'});
   if(!pick.token)return;
   check(/\.jpe?g$/i.test(pick.name)&&pick.size<=block,'Choose a saved JPEG view up to 1 MiB.');
   image='data:image/jpeg;base64,'+(await file({op:'source',token:pick.token,index:0})).data;
   $('photo').textContent=pick.name;say('Attached. Check the recipient before issuing.');
  });
  $('export').onclick=()=>ctx.csv('As-built.csv',[['Revision','Title','Who','Date','Item','Name','Category','Notes','Plan X m','Y','Z','Actual X m','Y','Z','Status','Response'],...notes.map(n=>{
   const p=n.data.planned;
   return [n.sheet,n.title,n.who,n.at,n.target,p?.name,n.kind,n.data.note,p?.x,p?.y,p?.z,...(n.data.xyz||['','','']),n.state,n.reply];
  })]);
  $('issue').onclick=()=>step(async()=>{
   const audience=$('to').value;const recipient=$('to').selectedOptions[0].textContent;
   if(!confirm('Issue this room geometry and any attached photo to '+recipient+'? The previous drawing for that recipient will be superseded.'))return;
   const result=await api({op:'issue',audience,title:$('title').value,sheet:{objects:svg.objects(ctx.scene),image}});
   say('Drawing R'+result.id+' issued. Refresh the recipient’s field page.');
  });
  $('withdraw').onclick=()=>step(async()=>{await api({op:'withdrawSheet',audience:$('to').value});say('Drawing withdrawn.')});
  $('reload').onclick=()=>step(refresh);
  step(async()=>{const {clients}=await api({op:'list'});$('to').insertAdjacentHTML('beforeend',clients.map(c=>'<option value="'+e(c.id)+'">'+e(c.name)+'</option>').join(''));await refresh()});
 }
 function open(page){({draw,change:changes,history,media,review})[page]()}
 launch.onclick=draw;
 for(const [k,page] of Object.entries({open:'change',media:'media',review:'review'}))panel.querySelector('[data-sd-'+k+']').onclick=()=>open(page);
 return {connect,leave};
}
root.TSAVStudio={mount,compare,records,upload,transfer,manifest,digest};
if(typeof module!=='undefined')module.exports=root.TSAVStudio;
})(globalThis);
