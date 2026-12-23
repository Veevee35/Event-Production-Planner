// The native panel router owns cabinet order, card boundaries, and converter limits.
// A preview stays local to the dialog until the operator applies that exact result.
(function(global){
'use strict';
const list=value=>Array.isArray(value)?value:[];
const whole=value=>Number.isSafeInteger(value)&&value>0;
const fmt=value=>Number(value).toLocaleString('en-US');
const modes={stage:'Processor backstage',multi:'FOH to backstage · multi-Cat',fiber:'FOH to backstage · fiber'};
const devices=ctx=>list(ctx.scene?.devices).filter(d=>d.id&&!d.part&&Array.isArray(d.panelGrid));
const plan=(runs,id)=>list(runs).find(r=>r.ledWall===id && r.wallPlan)?.wallPlan;
const power=(ctx,d)=>list(ctx.state.power?.led).find(x=>x.id===d.id);
const groupSize=(ctx,d)=>Number(power(ctx,d)?.size??d.panelsPerCircuit);
const options=(ctx,p)=>list(ctx.nova?.extenders).filter(e=>list(p.compatible).includes(e.model));

function settings(ctx,d){
  const prior=plan(ctx.state.cable?.runs,d.id);
  const models=list(ctx.nova?.processors);
  const p=models.find(o=>o.model===prior?.model)||models[0];
  if(!p)throw Error('Refresh the room to load the NovaStar catalog.');
  const converters=options(ctx,p);
  const mode=p.fiberOnly?'fiber':prior?.mode==='fiber'&&converters.length?'fiber':prior?.mode==='multi'?'multi':'stage';
  return {model:p.model,mode,extender:converters.find(e=>e.model===prior?.extender)?.model||converters[0]?.model||'',
    limit:prior?.limit||'',loomSize:prior?.loomSize||8};
}

function request(ctx,d,values){
  const p=list(ctx.nova?.processors).find(o=>o.model===values.model);
  const size=groupSize(ctx,d), mode=values.mode, limit=Number(values.limit||0);
  const loomSize=mode==='multi'?Number(values.loomSize):8;
  if(!p)throw Error('Select a NovaStar processor.');
  if(!d.panelGrid.length)throw Error('Enable at least one panel on this wall.');
  if(d.panelGrid.length!==d.qty||!whole(d.tilePixels))throw Error('The cabinet map has changed. Refresh the room.');
  if(!whole(size)||size>4096)throw Error('Set panels per circuit in Power under LED panels.');
  if(!Object.hasOwn(modes,mode)||p.fiberOnly&&mode!=='fiber')throw Error('This output requires a fiber extender.');
  if(mode==='fiber'&&!options(ctx,p).some(e=>e.model===values.extender))throw Error('Select a compatible extender.');
  if(!whole(loomSize)||loomSize>48)throw Error('Choose 1–48 data lines per trunk.');
  if(values.limit!==''&&(!whole(limit)||limit>p.limit))throw Error('Enter a whole pixel limit up to '+fmt(p.limit)+' or leave it blank.');
  if(d.tilePixels>Math.min(limit||p.limit,p.total))throw Error('A single panel exceeds this limit. Use a higher-capacity output.');
  return {wall:d.id,model:p.model,mode,extender:mode==='fiber'?values.extender:'',size,limit,loomSize};
}

function verify(ctx,d,req,reply){
  if(reply?.error)throw Error(reply.error);
  const info=plan(reply?.runs,d.id);
  const p=ctx.nova.processors.find(o=>o.model===req.model);
  if(!info||!Array.isArray(reply.ports)||!p||info.model!==req.model||info.mode!==req.mode||
     info.extender!==req.extender||info.limit!==req.limit||info.size!==groupSize(ctx,d)||info.size!==req.size||
     info.panels!==d.panelGrid.length||info.tilePixels!==d.tilePixels||info.circuits!==Math.ceil(info.panels/req.size)||
     (req.mode==='multi'&&info.loomSize!==req.loomSize)||reply.runs.some(r=>r.ledWall!==d.id))
    throw Error('The wall or Power settings changed. Refresh the room and preview again.');
  const ids=new Set(), totals=new Map();
  let count=0;
  const cabinet=index=>{
    const xy=d.panelGrid[index];
    return xy?'R'+(xy[1]+1)+' C'+(xy[0]+1):'';
  };
  if(!whole(info.capacity)||info.capacity>(req.limit||p.limit)||!whole(info.ports)||list(info.loads).length!==info.ports)
    throw Error('The processor returned an invalid output capacity.');
  for(const line of info.loads){
    const id=line.unit+'/'+line.port, panels=line.pixels/info.tilePixels;
    const total=(totals.get(line.unit)||0)+line.pixels;
    if(!whole(line.unit)||!whole(line.port)||line.port>p.ports||ids.has(id)||!whole(panels)||
       line.pixels>info.capacity||total>p.total)throw Error('Check the load on processor '+id+'.');
    if(cabinet(count)!==line.first||cabinet(count+panels-1)!==line.last)
      throw Error('Panel order changed. Refresh the room and preview again.');
    ids.add(id);totals.set(line.unit,total);count+=panels;
  }
  if(count!==info.panels||totals.size!==info.units)throw Error('The port map does not cover every active panel.');
  return info;
}

function open(ctx,apply){
  const walls=devices(ctx), models=list(ctx.nova?.processors), esc=ctx.esc;
  if(!walls.length)return ctx.toast('Add an LED wall in the 3D room, then refresh the room.');
  if(!models.length||!ctx.planWall)return ctx.toast('Refresh the room to load the NovaStar catalog.');
  const dialog=document.createElement('dialog');
  dialog.setAttribute('aria-labelledby','led-title');
  dialog.style.width='min(960px, 95vw)';
  const opt=(value,label)=>`<option value="${esc(value)}">${esc(label)}</option>`;
  const item=(title,body)=>`<label class="field"><span>${title}</span>${body}</label>`;
  const existing=d=>plan(ctx.state.cable?.runs,d.id);
  const wallName=d=>d.name||d.model||'LED wall';
  dialog.innerHTML=`
    <div class="spread"><h2 id="led-title">LED wall routing</h2><span class="pill">${walls.length} wall${walls.length===1?'':'s'}</span></div>
    <form>
      <div class="grid2">
        ${item('LED wall',`<select name="wall">${walls.map((d,i)=>opt(d.id,`${i+1} · ${wallName(d)} · ${fmt(d.panelGrid.length)} panels`)).join('')}</select>`)}
        ${item('NovaStar processor',`<select name="model">${models.map(p=>opt(p.model,p.model+' · '+p.ports+' ports')).join('')}</select>`)}
      </div>
      <p data-profile class="muted wrap"></p>
      <div class="grid3">
        ${item('Transport','<select name="mode"></select>')}
        <div data-transport></div>
        ${item('Lower pixel limit per port (optional)','<input name="limit" type="number" min="1" step="1">')}
      </div>
      <p class="muted wrap" data-notes></p>
      <div class="spread">
        <div data-power></div><button class="small" type="button" data-power-tab>Open Power</button>
      </div>
      <p class="warn" data-warning></p>
      <div data-result></div>
      <footer>
        <p role="status" data-status></p>
        <div class="row">
          <button type="button" data-close>Cancel</button>
          <button type="submit" class="push primary" data-preview>Preview routing</button>
          <button type="button" disabled data-apply>Apply to this wall</button>
        </div>
      </footer>
    </form>`;
  const find=s=>dialog.querySelector(s), form=find('form'), field=name=>form.elements.namedItem(name);
  const commit=find('[data-apply]'), preview=find('[data-preview]'), result=find('[data-result]');
  const status=(message,error=false)=>{
    const target=find('[data-status]');
    target.textContent=message;target.className=error?'bad':'muted';
  };
  const drafts=new Map();
  let d, values, ready, revision=0;
  const active=()=>models.find(p=>p.model===values.model);
  function reset(){
    revision++;ready=null;commit.disabled=true;preview.disabled=false;
    preview.classList.add('primary');commit.classList.remove('primary');
    result.replaceChildren();
    status('Preview the new runs before replacing the selected wall’s routing.');
  }
  function describe(){
    const p=active(), ext=options(ctx,p).find(e=>e.model===values.extender);
    const max=Math.min(Number(values.limit)||p.limit,p.limit);
    const tiles=Math.floor(max/d.tilePixels);
    const constraints=whole(tiles)?`Up to ${fmt(tiles)} panels per port before card and converter limits.`:'Check the panel resolution and port limit.';
    find('[data-notes]').textContent=[values.mode==='fiber'?ext?.notes:'',constraints].filter(Boolean).join(' ');
  }
  function transport(){
    const converters=options(ctx,active());
    if(!converters.some(e=>e.model===values.extender))values.extender=converters[0]?.model||'';
    const box=find('[data-transport]');
    if(values.mode==='fiber'){
      box.innerHTML=item('Fiber extender',`<select name="extender">${converters.map(e=>opt(e.model,e.model+' · '+e.ports+' ports')).join('')}</select>`);
      field('extender').value=values.extender;
    } else if(values.mode==='multi'){
      box.innerHTML=item('Data lines per trunk','<input type="number" name="loomSize" required min="1" max="48" step="1">');
      field('loomSize').value=values.loomSize;
    } else box.innerHTML='<small>Local panel feeds with the processor at the wall.</small>';
    describe();
  }
  function profile(){
    const p=active();
    field('model').value=p.model;
    field('limit').max=p.limit;
    field('limit').placeholder=fmt(p.limit)+' px';
    field('limit').value=values.limit;
    find('[data-profile]').textContent=`${fmt(d.tilePixels)} px per panel · ${fmt(p.limit)} px per output · ${fmt(p.total)} px per processor. ${p.notes||''}`;
    const transports=p.fiberOnly?['fiber']:options(ctx,p).length?['stage','multi','fiber']:['stage','multi'];
    if(!transports.includes(values.mode))values.mode=transports[0];
    field('mode').innerHTML=transports.map(m=>opt(m,modes[m])).join('');
    field('mode').value=values.mode;
    transport();
  }
  function show(info,saved,runs){
    const inventory=[`${info.units} × ${info.model}`];
    if(info.extenders)inventory.push(`${info.extenders} × ${info.extender} (${info.native?'RX':'TX + RX'})`);
    if(info.mode==='fiber'){
      const links=list(runs).filter(r=>r.ledWall===d.id).reduce((sum,r)=>
        sum+list(r.cables).reduce((n,c)=>n+(c.profile==='opt'?(Number(c.qty)||1):0),0),0);
      inventory.push(`${fmt(info.bundles)} fiber trunk${info.bundles===1?'':'s'} · ${fmt(links)} optical link${links===1?'':'s'}`);
    }
    if(info.mode==='multi')inventory.push(`${info.bundles} × ${info.loomSize}-way Cat trunk`);
    const rows=info.loads.map(l=>{
      const percent=100*l.pixels/info.capacity;
      return `<tr><td>${esc(l.unit)} / ${esc(l.port)}</td><td>${esc(l.first)} → ${esc(l.last)}</td>
        <td class="numeric">${fmt(l.pixels/info.tilePixels)}</td><td class="numeric">${fmt(l.pixels)}</td>
        <td class="numeric"><meter aria-label="Port load" value="${percent}" max="100" style="width:4rem"></meter> ${percent.toFixed(1)}%</td></tr>`;
    }).join('');
    result.innerHTML=`
      <hr><div class="spread"><h3>${saved?'Saved routing':'Preview'} · ${esc(wallName(d))}</h3>
        <span class="pill">${fmt(info.ports)} data chains · ${fmt(info.circuits)} power chains</span></div>
      <p class="wrap"><strong>${inventory.map(esc).join(' · ')}</strong><br>
      <small>${fmt(info.panels)} active panels · ${fmt(info.panels*info.tilePixels)} total pixels · ${fmt(info.capacity)} px per output</small></p>
      <div class="scroll" style="max-height:28vh">
        <table aria-label="NovaStar port assignments">
        <thead style="position:sticky;top:0;background:var(--card)"><tr>
          <th>Unit / port</th><th>First → last panel</th><th class="numeric">Panels</th>
          <th class="numeric">Pixels</th><th class="numeric">Load</th>
        </tr></thead><tbody>${rows}</tbody></table>
      </div>
      <small>Each chain follows the wall’s panel order. The last panel keeps an unused output.</small>`;
  }
  function select(){
    reset();d=walls.find(w=>w.id===field('wall').value);
    const prior=existing(d);
    if(!drafts.has(d.id))drafts.set(d.id,settings(ctx,d));
    values=drafts.get(d.id);
    profile();
    const size=groupSize(ctx,d), valid=whole(size)&&size<=4096, messages=[];
    find('[data-power]').textContent=valid?
      `Power · ${size} panels per circuit · ${fmt(Math.ceil(d.panelGrid.length/size))} chains`:
      'Power · set panels per circuit in LED panels';
    if(prior&&(prior.size!==size||prior.panels!==d.panelGrid.length||prior.tilePixels!==d.tilePixels))
      messages.push('Saved cabling differs from the current wall or Power settings. Preview to update it.');
    if(prior&&prior.model!==values.model)messages.push('The previous model is unavailable. Review the replacement processor.');
    messages.push('Confirm ratings, link limits and breaker assignments in Power under LED panels.');
    find('[data-warning]').textContent=messages.join(' ');
    if(prior&&list(prior.loads).length&&prior.loads.every(l=>l&&whole(l.pixels)))show(prior,true,ctx.state.cable.runs);
  }
  form.oninput=event=>{
    const el=event.target;
    if(el.tagName!=='INPUT')return;
    values[el.name]=el.value;reset();describe();
  };
  form.onchange=event=>{
    const el=event.target;
    if(el.tagName!=='SELECT')return;
    if(el.name==='wall')return select();
    values[el.name]=el.value;reset();
    if(el.name==='model')profile();
    else if(el.name==='mode')transport();
    else describe();
  };
  form.onsubmit=async event=>{
    event.preventDefault();
    if(preview.disabled)return;
    reset();
    const ticket=revision;
    try{
      const req=request(ctx,d,values);
      preview.disabled=true;status('Routing panel data, power and trunks…');
      const reply=await ctx.planWall(req);
      if(ticket!==revision||!dialog.open)return;
      const info=verify(ctx,d,req,reply);
      show(info,false,reply.runs);
      ready={req,reply};commit.disabled=false;commit.classList.add('primary');preview.classList.remove('primary');
      status(`Apply ${fmt(reply.runs.length)} run${reply.runs.length===1?'':'s'} to ${wallName(d)}. Other walls keep their routing.`);
      result.scrollIntoView({block:'nearest'});
    } catch(error){if(ticket===revision)status(error.message,true);}
    finally{if(ticket===revision)preview.disabled=false;}
  };
  commit.onclick=()=>{
    if(!ready)return;
    try{
      verify(ctx,d,ready.req,ready.reply);
      apply(d.id,ready.reply);
      dialog.close();
    } catch(error){reset();status(error.message,true);}
  };
  find('[data-close]').onclick=()=>dialog.close();
  find('[data-power-tab]').onclick=()=>{ctx.openLEDWall=d.id;dialog.close();ctx.go('power');};
  dialog.onclose=()=>{revision++;dialog.remove();};
  document.body.append(dialog);
  select();dialog.showModal();
  return dialog;
}
const api={open,devices,settings,request,verify};
global.TSAVLED=api;
if(typeof module!=='undefined'&&module.exports)module.exports=api;
})(typeof window==='undefined'?globalThis:window);
