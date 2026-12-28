// Operations owns one local crew host and at most one outgoing switcher per window.
(function(root){
'use strict';
const roomId=s=>s?.id||'';
const same=(a,b)=>a&&b&&String(a).replace(/-/g,'').toLowerCase()===String(b).replace(/-/g,'').toLowerCase();
let local=null,stream=null,view=null,selected='',notice='',stopPending=null;
function label(){
  const b=document.getElementById('crew69');
  if(!b)return;
  b.textContent=stream?'● Rehearsal live':local?'● Crew online':'Crew server';
  b.classList.toggle('sv-on',!!(stream||local));
}
function update(text){
  notice=text;
  if(view?.panel.isConnected)view.status.textContent=text;
  label();
}
async function halt(message='Rehearsal stopped.'){
  const current=stream;
  if(!current)return stopPending;
  stream=null;
  clearTimeout(current.timer);
  update(message);
  if(view?.panel.isConnected)view.video.textContent='Link rehearsal';
  const jobs=[current.ctx.call('crew-video',{op:'stop'})];
  if(current.lease)jobs.push(current.send({op:'stop',lease:current.lease}));
  stopPending=Promise.allSettled(jobs);
  await stopPending;
}
function selection(session,show){
  selected=roomId(show);
  if(stream&&(stream.id!==selected||stream.source!==(session||local)||stream.saved!==String(show?.identity||'')))
    void halt('Booking or project changed. Re-link the rehearsal.');
  if(local&&(session||local.booking!==selected)){
    const old=local;local=null;
    void old.call('crew-host',{op:'stop'}).catch(()=>{});
    notice='Crew detached from the previous booking.';
  }
  label();
  return session||local;
}
function linked(show){
  return local&&local.booking===roomId(show)?local:null;
}
async function publish(v){
  if(stream){await halt();return}
  const {ctx,source,show,panel,video}=v;
  await stopPending;
  if(!source||selected!==show.id||!panel.isConnected)throw Error('Select a connected show first.');
  const room=await ctx.call('crew-video',{op:'status',router:v.router.value});
  if(room.status!=='Ready'||!room.router)throw Error(room.status||'Open a 3D room with a camera switcher.');
  if(show.identity&&!same(show.identity,room.project))throw Error('Open the linked design for '+show.name+' before sharing video.');
  if(stream||v.source!==source||!panel.isConnected||v!==view||selected!==show.id||room.session!==v.room?.session||
      !same(room.project,v.room?.project)||room.router!==v.router.value)
    throw Error('The project changed. Refresh the switcher before sharing.');
  const id=show.id,session=room.session,project=room.project,router=room.router;
  const s={ctx,id,source,saved:String(show.identity||''),send:data=>v.api(source,{action:'rehearsal69',show:id,...data})};
  stream=s;
  update('Linking '+show.name+'…');
  video.textContent='Stop rehearsal';
  let seq=0, last=performance.now(),frames=0;
  async function step(){
    if(stream!==s)return;
    const t=performance.now();
    try{
      const data=await ctx.call('crew-video',{op:'pull',project,router,session,after:seq});
      if(stream!==s)return;
      if(!same(data.project,project)||data.session!==session||data.router!==router||
         !['Starting video','Live','Waiting for a fresh frame'].includes(data.status))throw Error(data.status||'Switcher changed.');
      if(data.jpeg&&data.seq!==seq){
        await s.send({op:'frame',lease:s.lease,jpeg:data.jpeg,grid:data.grid,
          program:String(data.program||'').slice(0,150),preview:String(data.preview||'').slice(0,150)});
        if(stream!==s)return;
        ++frames;seq=data.seq;last=performance.now();
        update('Live • '+show.name+'  /  PGM '+(data.program||'—')+'  /  PVW '+(data.preview||'—')+'  /  '+frames+' frames');
      }else if(performance.now()-last>4200)throw Error('No new frames. Check the 3D switcher and link again.');
      s.timer=setTimeout(step,Math.max(50,155-(performance.now()-t)));
    }catch(err){if(stream===s)void halt('Rehearsal paused. '+err.message)}
  }
  try{
    const {lease}=await s.send({op:'start'});
    if(stream!==s){await s.send({op:'stop',lease});return}
    s.lease=lease;
    void step();
  }catch(err){if(stream===s)await halt('Cannot start video. '+err.message)}
}
function mount(ctx,work,network,api){
  const show=ctx.show,e=ctx.esc,section=document.createElement('article');
  section.className='op-card crew69';
  work.prepend(section);
  const v=view={ctx,show,api,panel:section,source:network||linked(show)};
  const find=id=>section.querySelector('[data-crew="'+id+'"]');
  const button=(id,title,cls='')=>'<button type="button" class="'+cls+'" data-crew="'+id+'">'+e(title)+'</button>';
  const option=(id,name)=>'<option value="'+e(id)+'">'+e(name)+'</option>';
  section.innerHTML='<div class="op-line"><div><h2>Crew server</h2><p>'+e(show?.name||'Choose a booking in Show operations')+
    '</p></div><div class="row">'+button('refresh','Refresh')+button('stop','Stop server')+'</div></div>'+
    '<div class="row" data-crew="local"><label>Phone connection <select data-crew="bind"></select></label>'+button('start','Start server','primary')+'</div>'+
    '<p data-crew="connection"></p><div data-crew="actions" hidden>'+
    '<div class="row">'+button('pair','Pair phone','primary')+button('manage','Crew access')+button('caller','Show caller')+'</div>'+
    '<div data-crew="people"></div><div class="sv-link"><div><h3>3D rehearsal</h3><p data-crew="project"></p></div>'+
    '<label>Camera switcher <select data-crew="router"></select></label>'+button('video','Link rehearsal','primary')+'</div>'+
    '<p>Open Monitor in EPP Crew for Program, Preview and Multiview. Keep Show operations open during rehearsal.</p></div>'+
    '<output role="status" data-crew="status"></output><p role="alert" data-crew="error"></p>';
  v.router=find('router');v.video=find('video');v.status=find('status');
  const current=()=>section.isConnected&&v===view&&roomId(ctx.show)===roomId(show);
  const alert=err=>{if(current())find('error').textContent=err?.message||''};
  function action(id,fn){
    const b=find(id);
    b.onclick=async ev=>{
      ev.stopPropagation();
      if(b.disabled||!current())return;
      b.disabled=true;alert(null);
      try{await fn()}catch(err){alert(err)}finally{b.disabled=false}
    };
  }
  const native=(op,more={})=>ctx.call('crew-host',{op,...more});
  const send=data=>api(v.source,data);
  v.send=send;
  async function connect(h){
    if(!show||!current()||h.booking!==show.id||network)return;
    const station={key:h.key,origin:h.origin,booking:h.booking,phone:h.phone,call:ctx.call,id:'crew:'+show.id};
    station.live=req=>api(station,{...req,action:'live',show:show.id});
    station.user=(await api(station,{action:'login'})).user;
    await api(station,{action:'crewHost69',op:'open',name:show.name,venue:show.venue||'',project:show.identity||'',show:show.id});
    if(!current())return;
    local=v.source=station;
    root.TSAVChannels?.set(station,show);label();
  }
  async function render(){
    const h=await native('status');
    if(!current())return;
    const running=h.state==='running',busy=h.state==='starting';
    if(h.state==='error')alert(Error(h.error));
    find('stop').hidden=!(running||busy);
    find('local').hidden=!!(network||running||busy||!show);
    find('bind').innerHTML=(h.addresses||[]).map(ip=>option(ip,ip==='127.0.0.1'?'USB • this PC only':'Wi-Fi / LAN • '+ip)).join('');
    if(!network&&running&&show&&show.id===h.booking){
      if(local?.key!==h.key)await connect(h);
    }else if(!network&&local){
      await halt();local=v.source=null;root.TSAVChannels?.set(null,null);label();
    }
    if(!current())return;
    find('connection').textContent=network?'Connected to '+network.origin:
      busy?'Starting the built-in crew service…':running&&show?.id!==h.booking?'Another booking is being hosted. Stop its server first.':
      running?'Hosting '+show.name+' • '+h.phone+' • Join Crew channels below for the desk intercom.':
      !show?'Create or select a show to host its crew.':
      'Choose a private network shared with the phones, or USB for one authorized device with port 8793 forwarded. Only the booking name, venue and crew service are shared.';
    find('actions').hidden=!show||!v.source;
    v.status.textContent=notice;
    if(busy){setTimeout(()=>{if(current())render().catch(alert)},450);return}
    if(!show||!v.source)return;
    find('pair').hidden=!!network;
    const room=v.room=await ctx.call('crew-video',{op:'status'});
    if(!current())return;
    v.router.innerHTML=(room.routers||[]).map(item=>option(item.id,item.name)).join('');
    if(room.router)v.router.value=room.router;
    v.video.textContent=stream?'Stop rehearsal':'Link rehearsal';
    const mismatch=show.identity&&!same(room.project,show.identity);
    v.video.disabled=!stream&&(mismatch||room.status!=='Ready');
    find('project').textContent=(room.projectName||'Open room')+' → '+show.name+' • '+
      (mismatch?'Open the saved design linked to this booking.':room.status==='Ready'?
       (show.identity?'Linked design verified':'Share the currently open 3D room with this booking'):room.status);
  }
  async function plan(){return send({action:'intercom',show:show.id})}
  function channels(names,selected){
    return '<div class="sv-channels">'+names.map((name,i)=>'<label><input type="checkbox" data-ch="'+i+'" '+
      (selected.includes(name)?'checked':'')+'>'+e(name)+'</label>').join('')+'</div>';
  }
  const checked=(node,plan)=>Array.from(node.querySelectorAll('[data-ch]:checked'),el=>plan.channels[Number(el.dataset.ch)]);
  action('pair',async()=>{
    const data=await plan();
    if(!current())return;
    const form=ctx.openDialog('Pair a phone • '+show.name,
      '<label>Crew name<input name="crewName" required maxlength="24" autocomplete="off"></label>'+
      '<label>Access in days<input name="days" type="number" required min="1" max="365" value="1"></label>'+
      '<h3>Assigned channels</h3>'+channels(data.channels,data.channels.slice(0,1))+
      '<label class="row"><input name="whisper" type="checkbox"> Allow this person to start Whispers</label>'+
      '<p>Only share the code with this operator. Each phone needs its own account.</p>',
      'Create pairing code',async values=>{
        if(!current())throw Error('Booking changed.');
        const result=await send({action:'crewHost69',show:show.id,op:'pair',name:values.crewName,
          days:Number(values.days),channels:checked(form,data),whisper:!!values.whisper});
        if(!current())return;
        const shown=ctx.openDialog('Scan in EPP Crew',
          '<p>'+e(values.crewName)+' • '+e(show.name)+' • '+e(v.source.phone)+'</p>'+
          '<img class="sv-pair" alt="Private phone pairing code" src="data:image/png;base64,'+e(result.qr)+'">'+
          '<p>Tap Scan pairing code, confirm the server and tap Connect. Close this window to hide the key.</p>');
        const modal=shown.closest('dialog');
        modal?.addEventListener('close',()=>shown.replaceChildren(),{once:true});
      });
  });
  action('manage',async()=>{
    const data=await plan();
    if(!current())return;
    const list=data.accounts.filter(a=>a.id!==v.source.user.id);
    const form=ctx.openDialog('Crew access • '+show.name,
      '<p>Hold a name to Whisper. Double-click or double-tap to latch. Disabling Whisper prevents starting a private transmission. The person can still receive one.</p>'+
      (list.length?list.map((person,i)=>'<fieldset data-person="'+i+'"><legend>'+e(person.name)+' • '+e(person.role)+'</legend>'+
      channels(data.channels,person.channels)+'<label class="row"><input type="checkbox" data-whisper '+(person.whisper?'checked':'')+
      '> Allow Whisper</label><div class="row">'+button('save','Apply')+(!network?button('revoke','Revoke access'):'')+
      '<span role="status"></span></div></fieldset>').join(''):'<p>No other crew yet. Pair a phone or create a crew key.</p>'));
    let version=data.version;
    form.querySelectorAll('[data-person]').forEach(field=>{
      const person=list[Number(field.dataset.person)],out=field.querySelector('[role=status]');
      field.onclick=async ev=>{
        const b=ev.target.closest('button');if(!b||!current())return;
        if(b.dataset.crew==='revoke'&&b.textContent!=='Confirm revoke'){b.textContent='Confirm revoke';return}
        field.disabled=true;
        try{
          if(b.dataset.crew==='revoke'){
            await send({action:'revoke',id:person.id});field.remove();return;
          }
          const next=await send({action:'intercom',show:show.id,op:'assign',id:person.id,
            channels:checked(field,data),version,whisper:field.querySelector('[data-whisper]').checked});
          version=next.version;out.textContent='Applied';
        }catch(err){out.textContent=err.message}
        finally{field.disabled=false}
      };
    });
  });
  action('caller',()=>ctx.go('caller'));
  action('refresh',render);
  action('video',()=>publish(v));
  action('start',async()=>{
    if(!ctx.idle())throw Error('Wait for the booking to finish saving.');
    const reply=await native('start',{booking:show.id,bind:find('bind').value});
    if(reply.error)throw Error(reply.error);
    await render();
  });
  action('stop',async()=>{
    await halt();
    await native('stop');
    if(!network){root.TSAVChannels?.set(null,null);local=v.source=null}
    find('people').replaceChildren();
    update('Crew server stopped.');
    await render();
  });
  for(const key of ['stop','local','actions'])find(key).hidden=true;
  render().catch(err=>{if(current())alert(Error('Open Show operations inside the Windows app to host a crew. '+err.message))});
}
root.TSAVRehearsal69={mount,selection,linked};
})(window);
