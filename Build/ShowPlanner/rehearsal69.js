// Operations owns one local crew host and at most one outgoing switcher per window.
(function(root){
'use strict';
const roomId=s=>s?.id||'';
const same=(a,b)=>a&&b&&String(a).replace(/-/g,'').toLowerCase()===String(b).replace(/-/g,'').toLowerCase();
let guest=null,local=null,stream=null,view=null,selected='',notice='',stopPending=null;
function label(){
  const b=document.getElementById('crew69');
  if(!b)return;
  b.textContent=stream?'Crew • Live':local||guest?'Crew • Online':'Crew';
  b.classList.toggle('sv-on',!!(stream||local||guest));
}
function update(text){
  notice=text;
  if(view?.panel.isConnected&&view.status)view.status.textContent=text;
  label();
}
async function halt(message='Rehearsal stopped.'){
  const current=stream;
  if(!current)return stopPending;
  stream=null;
  clearTimeout(current.timer);
  update(message);
  switchState(view);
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
  const s={ctx,id,router,source,saved:String(show.identity||''),send:data=>v.api(source,{action:'rehearsal69',show:id,...data})};
  stream=s;
  update('Linking '+show.name+'…');
  switchState(v);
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
function switchState(v){
  if(!v?.video)return;
  v.video.setAttribute('aria-checked',String(!!stream));
  v.video.textContent=stream?'On':'Off';
  v.router.disabled=!!stream||!v.ready;
  v.video.disabled=!stream&&!v.ready;
}
function parseInvite(text){
  const fail=()=>{throw Error('Paste one complete invitation from Copy info.')};
  if(!text||text.length>16384)fail();
  const blocks=text.replace(/\r?\n[ \t>]*|[\u200b\ufeff]/g,'').match(/\{[^{}]+\}/g);
  if(blocks?.length!==1)fail();
  let data;
  try{data=JSON.parse(blocks[0])}catch{fail()}
  if(data.crew!==1||typeof data.key!=='string'||!/^[A-Za-z0-9_-]{43}$/.test(data.key))fail();
  const {origin,cert,key}=data;
  if(origin==='http://127.0.0.1:8793'&&!cert)return {origin,key};
  const m=typeof origin==='string'&&/^https:\/\/(\d{1,3}(?:\.\d{1,3}){3}):8793$/.exec(origin);
  if(!m||typeof cert!=='string'||!/^[a-zA-Z0-9+/]{100,8192}={0,2}$/.test(cert))fail();
  const ip=m[1].split('.').map(Number),[a,b]=ip;
  if(ip.join('.')!==m[1]||ip.some(n=>n>255)||!(a===10||a===192&&b===168||a===172&&b>=16&&b<=31))fail();
  return {origin,cert,key};
}
let joining=null;
async function disconnect(){
  const prev=guest;
  if(!prev)return;
  guest=null;
  root.TSAVChannels.set(null,null);label();
  if(prev.relay)await prev.ctx.call('crew-host',{op:'leave'});
}
root.addEventListener('tsavclosechannels',()=>{
  if(joining)joining.cancel=true;
  if(view?.panel.isConnected){
    const input=view.panel.querySelector('[data-crew=invite]');
    if(input)input.value='';
    document.querySelector('dialog[open] .sv-pair')?.closest('dialog')?.close();
  }
  const ctx=guest?.ctx;
  if(ctx)void disconnect().catch(()=>{}).finally(()=>ctx.go(ctx.page));
  void halt();
});
function packLabel(){
  const btn=view?.panel.querySelector('[data-crew=pop]');
  if(btn)btn.textContent=root.TSAVChannels?.isPopped?.()?'Dock comms':'Pop out comms';
}
root.addEventListener('tsavpackchange',packLabel);
async function enter(v,invite,current){
  if(joining||guest||local||stream)throw Error('Disconnect first.');
  const attempt=joining={};
  function check(){if(attempt.cancel||!current())throw Error('Connection cancelled.')}
  const native=(op,extra)=>v.ctx.call('crew-host',{op,...extra});
  const {origin,cert,key}=invite;
  let relay=false;
  try{
    const host=await native('status');check();
    if(host.state==='running'||host.state==='starting')throw Error('Stop the server on the Crew page before joining another one.');
    let url=origin;
    if(cert){
      relay=true;
      let bridge=await native('join',{invite:JSON.stringify({origin,cert})});
      const deadline=performance.now()+30000;
      while(bridge.state==='starting'&&performance.now()<deadline){
        await new Promise(resolve=>setTimeout(resolve,300));check();
        bridge=await native('joined');
      }
      check();
      if(bridge.state!=='running'||!/^http:\/\/127\.0\.0\.1:[0-9]{1,5}$/.test(bridge.origin))throw Error(bridge.error||'Could not connect to the crew server.');
      url=bridge.origin;
    }
    const station={origin:url,key};
    const {user}=await v.api(station,{action:'login'});check();
    if(!['technician','warehouse'].includes(user?.role)||!user.assignment)throw Error('Use a crew invitation with an assigned show.');
    const {packet}=await v.api(station,{action:'packet'});check();
    // The server scopes field packets to the login assignment and omits the booking ID.
    if(typeof packet?.data?.show!=='string'||!packet.data.show)throw Error('The server has no matching crew booking. Ask your lead to open it.');
    const show={id:user.assignment,name:packet.data.show};
    station.user=user;station.id='guest:'+user.id;
    root.TSAVChannels.set(station,show);
    guest={ctx:v.ctx,origin,relay,station,show};
  }catch(err){
    if(relay)await native('leave').catch(()=>{});
    throw err;
  }finally{joining=null}
  label();v.ctx.go('join69');
  root.TSAVChannels.showPanel();
}
function mount(ctx,work,network,api){
  const show=ctx.show,e=ctx.esc,section=document.createElement('article');
  section.className='crew69';
  work.prepend(section);
  const v=view={ctx,show,api,panel:section,source:network||linked(show)};
  const find=id=>section.querySelector('[data-crew="'+id+'"]');
  const button=(id,title,cls='')=>'<button type="button" class="'+cls+'" data-crew="'+id+'">'+e(title)+'</button>';
  const option=(id,name)=>'<option value="'+e(id)+'">'+e(name)+'</option>';
  const current=()=>section.isConnected&&v===view&&roomId(ctx.show)===roomId(show);
  const alert=err=>{if(current())find('error').textContent=err?.message||''};
  function action(id,fn){
    const b=find(id);
    if(!b)return;
    b.onclick=async ev=>{
      ev.stopPropagation();
      if(b.disabled||!current())return;
      b.disabled=true;alert(null);
      try{await fn()}catch(err){alert(err)}finally{
        b.disabled=false;
        if(b===v.video)switchState(v);
        if(id==='join'&&current())find('invite').oninput();
      }
    };
  }
  const error='<p role="alert" data-crew="error"></p>';
  const comms='<div class="row">'+button('open','Open comms')+button('pop','Pop out comms','primary')+'</div>';
  function wireComms(){
    packLabel();
    action('open',()=>root.TSAVChannels.showPanel());
    action('pop',()=>root.TSAVChannels.popout());
  }
  if(guest||ctx.page==='join69'){
    section.classList.add('sv-entry');
    const conflict=local||stream||network;
    section.innerHTML='<div class="op-card sv-box"><span class="eyebrow">Crew</span>'+
      (guest?'<h2>'+e(guest.show.name)+'</h2><p>Signed in as '+e(guest.station.user.name)+' · '+e(guest.origin)+'</p>'+
        comms+'<p>Choose your listen and talk channels in comms. Enable the mic when you’re ready.</p>'+button('leave','Disconnect'):
        '<h2>Join crew server</h2>'+(conflict?'<p>Stop hosting or disconnect from the production server before joining another crew.</p>'+button('back','Go to '+(network?'Production server':'Crew')):
        '<p>Use the same network as the host. Paste the full invitation from your crew lead, including the code.</p>'+
        '<label>Private invitation<input type="password" maxlength="16384" data-crew="invite" autocomplete="off" placeholder="Paste pairing info"></label>'+
        '<p data-crew="target" role="status"></p><div class="row">'+button('join','Connect','primary')+'</div>'))+error+'</div>';
    wireComms();
    action('back',()=>ctx.go(network?'server':'crew69'));
    action('leave',async()=>{try{await disconnect()}finally{ctx.go(ctx.page)}});
    const input=find('invite');
    if(input){
      const target=find('target'),btn=find('join');
      input.oninput=()=>{
        btn.disabled=true;
        try{const info=parseInvite(input.value);target.textContent='Confirm this address with your lead · '+info.origin;btn.disabled=false}
        catch(err){target.textContent=input.value?err.message:''}
      };
      input.oninput();
      input.onkeydown=ev=>{if(ev.key==='Enter'){ev.preventDefault();btn.click()}};
      action('join',async()=>{
        const invite=parseInvite(input.value);
        target.textContent='Connecting to '+invite.origin+'…';input.value='';input.disabled=true;
        try{await enter(v,invite,current)}
        finally{input.disabled=false;target.textContent=''}
      });
    }
    return;
  }
  section.innerHTML='<div class="sv-layout"><div class="op-card sv-box"><div class="op-line"><div><span class="eyebrow">Crew server</span>'+
    '<h2>'+e(show?.name||'Select a show')+'</h2></div><div class="row">'+button('refresh','Refresh')+button('stop','Stop server')+'</div></div>'+
    '<div class="row" data-crew="local"><label>Server address <select data-crew="bind"></select></label>'+button('start','Start server','primary')+'</div>'+
    '<p data-crew="connection"></p><div data-crew="actions" hidden><div class="row">'+button('pair','Pair phone','primary')+button('manage','Crew access')+'</div>'+
    '<p>Print a QR card or copy a private email invitation for each phone or Windows desk.</p></div></div>'+
    '<div class="op-card sv-box"><div class="op-line"><div><span class="eyebrow">3D viewer</span><h2>Rehearsal mode</h2></div>'+
    '<button type="button" data-crew="video" role="switch" aria-label="Rehearsal mode" aria-checked="false" disabled>Off</button></div>'+
    '<p>Send Program, Preview and Multiview to Monitor in EPP Crew. Turning this off leaves comms connected.</p>'+
    '<label>Camera switcher <select data-crew="router" disabled></select></label>'+
    '<p data-crew="project">Start the crew server to share your open 3D room.</p><output data-crew="status"></output></div></div>'+
    '<div class="op-card sv-box" data-crew="radio" hidden><div class="op-line"><div><span class="eyebrow">Intercom</span><h2>Your comms</h2></div>'+comms+'</div>'+
    '<p>Open channels and chat here, or keep just your radio controls in a floating window.</p></div>'+error;
  wireComms();
  v.router=find('router');v.video=find('video');v.status=find('status');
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
    notice='';local=v.source=station;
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
      running?'Hosting '+show.name+' • '+h.phone:
      !show?'Create or select a show to host its crew.':
      'Choose a private network shared with the phones, or USB for one authorized device with port 8793 forwarded. Only the booking name, venue and crew service are shared.';
    find('radio').hidden=find('actions').hidden=!show||!v.source;
    v.ready=false;switchState(v);
    if(!v.source){v.router.replaceChildren();find('project').textContent='Start the crew server to share your open 3D room.'}
    v.status.textContent=notice;
    if(busy){setTimeout(()=>{if(current())render().catch(alert)},450);return}
    if(!show||!v.source)return;
    find('pair').hidden=!!network;
    const room=v.room=await ctx.call('crew-video',{op:'status',router:stream?.router});
    if(!current())return;
    v.router.innerHTML=(room.routers||[]).map(item=>option(item.id,item.name)).join('');
    if(room.router)v.router.value=stream?.router||room.router;

    const mismatch=show.identity&&!same(room.project,show.identity);
    v.ready=!mismatch&&room.status==='Ready'&&!!v.router.value;switchState(v);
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
  function card(result){
    if(!current())return;
    const {name,expires,pairing}=result,origin=JSON.parse(pairing).origin;
    const expiry=new Date(expires*1000).toISOString().slice(0,16).replace('T',' ')+' UTC';
    const clean=t=>String(t).replace(/[{}\r\n]/g,' ');
    const info=['EPP Crew · '+clean(show.name),'For '+clean(name)+' · Expires '+expiry,
      'Server '+origin+' · Connect on the same private network. Keep this code private.',
      'Copy this invitation. On Android choose Paste pairing info. On Windows choose Join crew server and paste.',
      'Check the address and choose Connect.','',pairing].join('\n');
    const form=ctx.openDialog('Crew pass · '+name,
      '<p>'+e(show.name)+' · '+e(origin)+' · Expires '+e(expiry)+'</p>'+
      '<div class="row">'+button('copy','Copy info','primary')+button('card','Save QR card')+'</div>'+
      '<p role="status">Copy the invitation for a private email, or save a PNG to print.</p>'+
      '<img class="sv-pair" alt="Private phone pairing code" src="data:image/png;base64,'+e(result.qr)+'">'+
      '<p>Scan in EPP Crew. Keep this pass private. Restart the same show on the same PC, Windows account and server address to reuse it.</p>');
    const modal=form.closest('dialog');
    modal?.addEventListener('close',()=>form.replaceChildren(),{once:true});
    const status=form.querySelector('[role=status]');
    form.onclick=async ev=>{
      const btn=ev.target.closest('[data-crew]');
      if(!btn||!current())return;
      btn.disabled=true;
      try{
        if(btn.dataset.crew==='copy'){
          const copied=await ctx.call('crew-copy',{text:info});
          if(!copied?.ok)throw Error('Windows clipboard is busy. Try Copy info again.');
          status.textContent='Invitation copied. Paste into a private email to '+name+'.';
        }else if(btn.dataset.crew==='card'){
          const image=form.querySelector('img');
          await image.decode();
          const canvas=document.createElement('canvas'),g=canvas.getContext('2d');
          const side=image.naturalWidth*Math.max(1,Math.ceil(1000/image.naturalWidth));
          canvas.width=side+120;canvas.height=side+380;
          g.fillStyle='white';g.fillRect(0,0,canvas.width,canvas.height);
          g.fillStyle='#0c2846';g.textAlign='center';
          function line(text,y,size){g.font='bold '+size+'px sans-serif';g.fillText(text,canvas.width/2,y,side)}
          line('EPP CREW   /   '+show.name,80,44);line(name,150,56);
          g.imageSmoothingEnabled=false;g.drawImage(image,60,180,side,side);
          line('Expires '+expiry,side+235,40);line(origin,side+282,34);
          line('Scan in EPP Crew  •  Keep private',side+332,31);
          const png=canvas.toDataURL('image/png').split(',')[1];
          const saved=await ctx.call('export',{name:'Crew-'+name.replace(/[^A-Za-z0-9_-]/g,'_')+'.png',text:png});
          status.textContent='Saved to '+saved.file;
        }
      }catch(err){status.textContent=err.message}
      finally{btn.disabled=false}
    };
  }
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
        if(form.isConnected&&form.closest('dialog')?.open)card(result);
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
      '> Allow Whisper</label><div class="row">'+button('save','Apply')+(!network?button('recall','Show code')+button('reissue','Replace code')+button('revoke','Revoke access'):'')+
      '<span role="status"></span></div></fieldset>').join(''):'<p>No other crew yet. Pair a phone or create a crew key.</p>'));
    let version=data.version;
    form.querySelectorAll('[data-person]').forEach(field=>{
      const person=list[Number(field.dataset.person)],out=field.querySelector('[role=status]');
      field.onclick=async ev=>{
        const b=ev.target.closest('button');if(!b||!current())return;
        if(b.dataset.crew==='revoke'&&b.textContent!=='Confirm revoke'){b.textContent='Confirm revoke';return}
        field.disabled=true;
        try{
          if(b.dataset.crew==='recall'){
            const result=await send({action:'crewHost69',op:'recall',show:show.id,id:person.id});
            if(field.isConnected&&field.closest('dialog')?.open)card(result);
            return;
          }
          if(b.dataset.crew==='reissue'){
            const replace=ctx.openDialog('Replace code · '+person.name,
              '<p>This invalidates the previous pass, including printed copies.</p>'+
              '<label>Access in days<input name="days" type="number" required min="1" max="365" value="1"></label>',
              'Replace code',async values=>{
                if(!current())throw Error('Booking changed.');
                const result=await send({action:'crewHost69',op:'reissue',show:show.id,id:person.id,days:Number(values.days)});
                if(replace.isConnected&&replace.closest('dialog')?.open)card(result);
              });
            return;
          }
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
  action('refresh',render);
  action('video',()=>publish(v));
  action('start',async()=>{
    if(joining||guest)throw Error('Disconnect first.');
    if(!ctx.idle())throw Error('Wait for the booking to finish saving.');
    const reply=await native('start',{booking:show.id,bind:find('bind').value});
    if(reply.error)throw Error(reply.error);
    await render();
  });
  action('stop',async()=>{
    await halt();
    await native('stop');
    if(!network){root.TSAVChannels?.set(null,null);local=v.source=null}
    update('Crew server stopped.');
    await render();
  });
  for(const key of ['stop','local','actions','radio'])find(key).hidden=true;
  render().catch(err=>{if(current())alert(Error('Open Crew inside the Windows app to host a crew. '+err.message))});
}
root.TSAVRehearsal69={mount,selection,linked,visitor:()=>guest};
})(window);
