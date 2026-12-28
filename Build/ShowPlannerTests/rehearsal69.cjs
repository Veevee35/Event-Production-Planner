// node Build/ShowPlannerTests/rehearsal69.cjs (Playwright Chromium).
// Real crew control script, isolated DOM, simulated native host, API and video.
'use strict';
const {chromium}=require('playwright');
const path=require('node:path'),assert=require('node:assert/strict');

async function run(browser){
  const page=await browser.newPage();
  page.setDefaultTimeout(4500);
  const errors=[];
  page.on('pageerror',e=>errors.push(e.message));
  const origin='http://127.0.0.1:18699/';
  await page.route('**/*',route=>{
    if(route.request().url()===origin)return route.fulfill({contentType:'text/html',body:
      '<!doctype html><meta charset="utf-8"><button id="crew69"></button><main></main><dialog></dialog>'+
      '<script src="/rehearsal69.js"></script>'});
    if(route.request().url()===origin+'rehearsal69.js')return route.fulfill({
      contentType:'text/javascript',path:path.join(__dirname,'../ShowPlanner/rehearsal69.js')});
    return route.abort();
  });
  await page.goto(origin);
  await page.evaluate(()=>{
    const log=window.actions=[];
    const show=window.booking={id:'show1',identity:'AABB-CCDD',name:'Launch & Q&A',venue:'Studio'};
    const pairing=JSON.stringify({crew:1,key:'a'.repeat(43),origin:'https://192.168.1.100:8793',cert:'b'.repeat(500)});
    const pass={name:'Camera',expires:1900000000,pairing,qr:document.createElement('canvas').toDataURL().split(',')[1]};
    const host={state:'stopped',addresses:['127.0.0.1','192.0.2.1']};
    const room=window.room={status:'Ready',session:'s1',project:'aabbccdd',projectName:'Hall',
      router:'primary',routers:[{id:'primary',name:'Main'},{id:'aux',name:'Stage'}]};
    const plan={version:0,channels:['Production','Audio'],accounts:[{id:'desk',name:'Director'}]};
    const modal=document.querySelector('dialog');
    function openDialog(title,body,action,submit){
      modal.innerHTML='<form><h2></h2>'+body+'<button type="button" id="close">Close</button>'+
        (action?'<button type="submit"></button>':'')+'</form>';
      const form=modal.querySelector('form');
      form.querySelector('h2').textContent=title;
      form.querySelector('#close').onclick=()=>modal.close();
      if(submit){
        form.querySelector('button[type=submit]').textContent=action;
        form.onsubmit=async ev=>{
          ev.preventDefault();
          await submit(Object.fromEntries(new FormData(form)));
        };
      }
      if(!modal.open)modal.showModal();
      return form;
    }
    const ctx={show,idle:()=>true,esc:s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;'),
      openDialog,go:tab=>{
        ctx.page=tab;ctx.show=null;
        const main=document.querySelector('main');main.replaceChildren();
        TSAVRehearsal69.mount(ctx,main,null,api);
      },call:async(service,req)=>{
        log.push({service,...req});
        if(service==='crew-copy')return {ok:true};
        if(service==='export')return {file:req.name};
        if(service==='crew-host'){
          if(req.op==='join')return {state:'starting'};
          if(req.op==='joined')return {state:'running',origin:'http://127.0.0.1:43210'};
          if(req.op==='start')Object.assign(host,{state:'running',booking:req.booking,phone:req.bind,
            origin:'http://127.0.0.1:8793',key:'fixture'});
          if(req.op==='stop')host.state='stopped';
          return {...host};
        }
        if(service==='crew-video'){
          if(req.op==='status')return {...room,router:req.router||room.router};
          if(req.op==='stop')return {};
          if(req.op==='pull')return {...room,router:req.router,status:'Live',seq:req.after+1,
            jpeg:'test-frame',grid:2,program:'Podium',preview:'Wide'};
        }
        throw Error('Unexpected native command');
      }};
    async function api(session,req){
      if(session.key==='a'.repeat(43)&&session.origin==='http://127.0.0.1:43210'){
        if(req.action==='login')return {user:{...plan.accounts[1],assignment:show.id}};
        if(req.action==='packet')return {packet:{id:"field-guide",data:{show:show.name}}};
      }
      if(session.key!=='fixture')throw Error('Wrong crew host');
      log.push({...req});
      if(req.action==='login')return {user:plan.accounts[0]};
      if(req.action==='crewHost69'){
        if(req.op==='open')return {};
        if(['recall','reissue'].includes(req.op))return pass;
        if(req.op==='pair'){
          plan.accounts.push({id:'phone',name:req.name,role:'technician',channels:req.channels,whisper:req.whisper});
          ++plan.version;
          return pass;
        }
      }
      if(req.action==='intercom'){
        if(req.op==='assign'){
          if(req.version!==plan.version)throw Error('Stale assignment');
          ++plan.version;
          Object.assign(plan.accounts[1],{channels:req.channels,whisper:req.whisper});
        }
        return structuredClone(plan);
      }
      if(req.action==='rehearsal69')return req.op==='start'?{lease:'lease1'}:{};
      throw Error('Unexpected server command');
    }
    window.joinPage=()=>ctx.go('join69');
    window.TSAVChannels={showPanel:()=>log.push({radio:true}),popout:()=>log.push({pop:true}),set:(station,booking)=>log.push({channelSession:station?.id||null,show:booking?.id||null})};
    TSAVRehearsal69.selection(null,show);
    TSAVRehearsal69.mount(ctx,document.querySelector('main'),null,api);
  });
  const control=id=>page.locator('[data-crew="'+id+'"]');
  const click=id=>control(id).click();
  const calls=()=>page.evaluate(()=>actions);
  await control('bind').selectOption('127.0.0.1');
  await click('start');
  await control('pair').waitFor();
  assert.ok((await calls()).some(r=>r.service==='crew-host'&&r.op==='start'&&r.booking==='show1'&&r.bind==='127.0.0.1'));
  assert.ok((await calls()).some(r=>r.action==='crewHost69'&&r.op==='open'&&r.show==='show1'&&r.project==='AABB-CCDD'));
  assert.equal(await page.evaluate(()=>TSAVRehearsal69.linked(booking)?.booking),'show1');
  await click('pair');
  await page.locator('[name=crewName]').fill('A1');
  await page.locator('[name=days]').fill('2');
  await page.check('[data-ch="1"]');
  assert.equal(await page.isChecked('[name=whisper]'),false);
  await page.check('[name=whisper]');
  await page.click('dialog [type=submit]');
  await page.waitForSelector('dialog img.sv-pair');
  assert.deepEqual((await calls()).find(r=>r.op==='pair'),{action:'crewHost69',op:'pair',
    show:'show1',name:'A1',days:2,channels:['Production','Audio'],whisper:true});
  await page.click('#close');
  await page.waitForSelector('dialog img.sv-pair',{state:'detached'});
  await click('manage');await click('recall');
  await click('copy');await click('card');
  await page.waitForFunction(()=>actions.some(a=>a.service==='export'));
  const info=(await calls()).find(a=>a.service==='crew-copy').text;
  assert.match(info,/Paste pairing info/);
  assert.match((await calls()).find(a=>a.service==='export').text,/^iVBOR/);
  await page.click('#close');
  await click('manage');await click('reissue');
  await page.click('dialog button[type=submit]');await control('copy').waitFor();
  assert.ok((await calls()).some(a=>a.op==='reissue'&&a.id==='phone'&&a.days===1));
  await page.click('#close');await click('pop');
  await click('manage');
  await page.uncheck('[data-whisper]');
  await click('save');
  await page.getByText('Applied',{exact:true}).waitFor();
  await page.check('[data-whisper]');
  await click('save');
  assert.deepEqual((await calls()).filter(r=>r.op==='assign').map(r=>[r.id,r.whisper,r.version,r.channels]),
    [['phone',false,1,['Production','Audio']],['phone',true,2,['Production','Audio']]]);
  await page.click('#close');
  await control('router').selectOption('aux');
  await page.evaluate(()=>{room.project='different'});
  await click('video');
  assert.ok(await control('error').innerText());
  assert.ok(!(await calls()).some(r=>r.action==='rehearsal69'));
  await page.evaluate(()=>{room.project='aabbccdd'});
  await click('video');
  await page.waitForFunction(()=>actions.filter(r=>r.op==='frame').length>=2);
  assert.match(await control('status').innerText(),/PGM Podium.*PVW Wide/);
  assert.ok((await calls()).some(r=>r.op==='pull'&&r.router==='aux'&&r.session==='s1'&&r.after===1));
  assert.ok((await calls()).some(r=>r.op==='frame'&&r.show==='show1'&&r.lease==='lease1'&&r.jpeg==='test-frame'));
  await click('video');
  assert.equal(await control('video').getAttribute('aria-checked'),'false');
  const stopped=await calls();
  assert.ok(stopped.some(r=>r.service==='crew-video'&&r.op==='stop'));
  assert.ok(stopped.some(r=>r.action==='rehearsal69'&&r.op==='stop'&&r.lease==='lease1'));
  await page.waitForTimeout(300);
  assert.equal((await calls()).length,stopped.length,'Video continued after unlink');
  await click('video');
  await page.waitForFunction(()=>actions.filter(r=>r.op==='frame').length>=3);
  await click('stop');
  await control('start').waitFor();
  assert.equal((await calls()).filter(r=>r.op==='stop'&&r.action==='rehearsal69').length,2);
  assert.ok((await calls()).some(r=>r.service==='crew-host'&&r.op==='stop'));
  assert.equal(await page.evaluate(()=>TSAVRehearsal69.linked(booking)),null);
  assert.equal(await control('actions').isVisible(),false);
  await page.evaluate(()=>joinPage());
  for(const invalid of [info+info,info.replaceAll('192.168','203.100'),info.replaceAll('https:','http:')]){
    await control('invite').fill(invalid);assert.ok(await control('join').isDisabled());
  }
  await control('invite').fill(info);
  await click('join');await control('leave').waitFor();
  const bridge=JSON.parse((await calls()).find(a=>a.op==='join').invite);
  assert.deepEqual(Object.keys(bridge),['origin','cert']);
  assert.ok((await calls()).some(a=>a.channelSession==='guest:phone'&&a.show==='show1'));
  await click('pop');await click('open');
  assert.equal((await calls()).filter(a=>a.pop).length,2);
  await click('leave');await control('invite').waitFor();
  assert.ok((await calls()).some(a=>a.op==='leave'));
  assert.deepEqual(errors,[]);
  console.log('Passed crew host start, pairing, QR cleanup, Whisper changes, project guard, switcher link and stop.');
}

(async()=>{
  const browser=await chromium.launch();
  try{await run(browser)}finally{await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1});
