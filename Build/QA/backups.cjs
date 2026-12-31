// Real import and export controls, isolated in-memory host. Every case starts with a saved plan.
'use strict';
const {test, before, after} = require('node:test');
const assert = require('node:assert/strict');
const {chromium} = require('playwright');
const path = require('node:path');
const fs = require('node:fs');
const origin = 'http://127.0.0.1:19021';
const seating = () => ({places:[], next:1, scale:100, datum:''});
let browser;
before(async () => {browser = await chromium.launch()});
after(async () => {await browser?.close()});

async function open(t, saveStatus=200) {
  const page = await browser.newPage();
  const errors = [], writes = [], exports = [];
  const original = {floor:seating(), inventory:{list:[{key:'rack',name:'QA A/V – 北',owned:4,extra:2}]}};
  const model = {session:'only-room',revision:17,scene:{name:'QA',devices:[],room:{width:25,depth:20}},
    plan:{state:structuredClone(original)},initialTab:'overview',embedded:true,audio:[]};
  let answer = '', accept = true, confirmations = 0;
  page.setDefaultTimeout(3500);
  page.on('pageerror',e=>errors.push(e.message));
  page.on('dialog', async d => {confirmations++; await (accept?d.accept():d.dismiss())});
  t.after(async () => {await page.close();assert.deepEqual(errors,[])});
  await page.route('**/*', route=>{
    const req=route.request(), u=new URL(req.url());
    if (u.origin!==origin) return route.abort();
    if (!u.pathname.startsWith('/api/')) {
      if (!/^\/[\w.-]+$/.test(u.pathname)) return route.abort();
      return route.fulfill({path:path.join(__dirname,'../ShowPlanner',path.basename(u.pathname))});
    }
    const body=req.postDataJSON();
    switch (u.pathname) {
      case '/api/pick': return route.fulfill({json:{text:answer}});
      case '/api/export':
        exports.push(JSON.parse(body.text));
        return route.fulfill({json:{file:body.name}});
      case '/api/save':
        writes.push(body);
        if (saveStatus!==200) return route.fulfill({status:saveStatus,json:{}});
        model.plan=body.plan;
        model.revision++;
        model.dirty=true;
        break;
    }
    return route.fulfill({json:model});
  });
  await page.goto(origin+'/index.html#synthetic');
  await page.waitForSelector('#restore');
  const backup=async()=>{
    const request=page.waitForResponse(origin+'/api/export');
    await page.click('#backup');
    await request;
    return exports.at(-1);
  };
  async function restore(value,confirm=true) {
    accept=confirm;
    answer=typeof value==='string'?value:JSON.stringify(value);
    // Wait for the async click handler, including the picker and confirmation.
    // A previous export's success toast can otherwise look like a finished import.
    await page.locator('#restore').evaluate(button => button.onclick());
  }
  return {page,original,model,writes,backup,restore,confirmed:()=>confirmations};
}

test('Export, import, commit and reload preserve stock and exact UTF-8 text',async t=>{
  const app=await open(t);
  const saved=await app.backup();
  assert.equal(saved.format,'tsav-plan-1');
  assert.deepEqual(saved.state.inventory,app.original.inventory);
  saved.state.inventory.list[0].extra=7;
  const write=app.page.waitForResponse(origin+'/api/save');
  await app.restore(saved);
  await write;
  await app.page.waitForFunction(()=>document.querySelector('#sync').textContent.includes('Save in Event'));
  assert.equal(app.writes.length,1);
  assert.equal(app.writes[0].revision,17);
  assert.equal(app.writes[0].session,'only-room');
  await app.page.reload();
  await app.page.waitForSelector('#restore');
  assert.deepEqual((await app.backup()).state.inventory,saved.state.inventory);
});

for (const [name, input] of [['truncated','{"format":'],['unknown format',{format:'new',state:{}}],
                            ['array state',{format:'tsav-plan-1',state:[]}]]) {
  test('Reject '+name+' before confirmation and preserve existing plan',async t=>{
    const app=await open(t);
    await app.restore(input);
    assert.match(await app.page.locator('#toast').innerText(),/import failed/i);
    assert.equal(app.confirmed(),0);
    assert.deepEqual((await app.backup()).state.inventory,app.original.inventory);
    assert.equal(app.writes.length,0);
  });
}

test('Declining replacement retains edits and sends no save',async t=>{
  const app=await open(t);
  const copy=await app.backup();
  copy.state.inventory.list=[];
  await app.restore(copy,false);
  assert.equal(app.confirmed(),1);
  assert.deepEqual((await app.backup()).state.inventory,app.original.inventory);
  assert.equal(app.writes.length,0);
});

for (const status of [409,423,500]) {
  test('A failed restore ('+status+') preserves the server record and exportable working copy',async t=>{
    const app=await open(t,status);
    const copy=await app.backup();
    copy.state.inventory.list[0].extra=19;
    await app.restore(copy);
    await app.page.waitForFunction(()=>document.querySelector('#sync').textContent.includes('not synced'));
    assert.equal(app.writes.length,1);
    assert.deepEqual(app.model.plan.state,app.original);
    assert.deepEqual((await app.backup()).state.inventory,copy.state.inventory);
  });
}

test('A damaged nested seating register cannot overwrite a valid plan',async t=>{
  const app=await open(t);
  const copy=await app.backup();
  copy.state.floor.places='truncated';
  await app.restore(copy);
  await app.page.waitForFunction(()=>/import failed/i.test(document.querySelector('#toast').textContent) ||
    document.querySelector('#sync').textContent.includes('Save in Event'));
  if (app.writes.length) {
    await app.page.click('[data-tab=floor]');
    assert.match(await app.page.locator('#page').innerText(),/Invalid seating register/);
  }
  assert.equal(app.writes.length,0,'The planner saved a register the floor plan cannot open');
  assert.equal(app.confirmed(),0);
  assert.deepEqual((await app.backup()).state.floor,app.original.floor);
});

test('Bad department records never reach confirmation, save, or the working copy',async t=>{
  const app=await open(t), before=await app.backup();
  for(const patch of [
    {inventory:{list:[{key:'cam'},{key:'cam'}]}},
    {inventory:{list:[{key:'cam',owned:3,reserved:2,service:2}]}},
    {pa:[{id:'speaker',shares:[]}]}, {coverage:{beams:3}},
    {rigging:{links:[],points:[null]}},
    {cable:{runs:[{id:'run',from:{},to:{},cables:'bad'}]}},
    {power:{panels:[{branches:'bad'}]}}, {power:{led:[{panels:{}}]}},
    {truck:{cases:[{contents:2}]}}, {crew:{versions:[{tasks:'bad'}]}},
    {crew:{tasks:[{id:'a',requires:['b']},{id:'b',requires:['a']}]}},
    {engineering:{routes:[3]}}, {studio65:{looks:[],queue:[{}],audienceCues:[]}},
    {impact:{reference:{power:{rev:3}}}}
  ]){
    await app.restore({...before,state:{...before.state,...patch}});
    assert.match(await app.page.innerText('#toast'),/import failed/i,Object.keys(patch)[0]);
    assert.equal(app.confirmed(),0);
    assert.equal(app.writes.length,0);
    assert.deepEqual(await app.backup(),before);
  }
});

test('Restoring an older export keeps unsupported extension data and the real sample cable schedule',async t=>{
  const app=await open(t);
  const room=JSON.parse(fs.readFileSync(path.join(__dirname,'../../Docs/Guide/FOH-Cable-Practice.tsav'),'utf8').replace(/^\uFEFF/,''));
  const state=JSON.parse(room.showPlan).state;
  state.customExtension={title:'Balcony – entrée α',marks:[2,4]};
  const write=app.page.waitForResponse(origin+'/api/save');
  await app.restore({format:'tsav-plan-1',name:'Practice',state});
  await write;
  await app.page.reload();
  await app.page.waitForSelector('#restore');
  const saved=(await app.backup()).state;
  assert.deepEqual(saved.customExtension,state.customExtension);
  assert.ok(saved.cable.runs.length>10);
  assert.deepEqual(saved.cable.runs,state.cable.runs);
});

test('Offline field reader decodes rendered labels, resumes edits, imports results and rejects a retired label', async t=>{
  const src=path.join(__dirname,'../ShowPlanner');
  for(const name of ['crew-qr','crew','assets','calendar','roster','thermal','fleet'])require(path.join(src,name+'.js'));
  const Ops=require('../ShowPlanner/operations.js');
  const events=TSAVCalendar.template('2031-03-22').map((e,i)=>({...e,id:'evt'+i}));
  const show={id:'tour',name:'Outdoor stage',venue:'Theatre A',items:[{key:'cam',qty:1,ordered:0}],events,
    start:events[0].start,end:events.at(-1).end,production:Ops.localProduction()};
  show.production.tasks=[{id:'t',name:'Patch camera',department:'Video',requires:[],who:'Crew',done:false}];
  show.production.cables=[{id:'CAM-1',media:'SDI',from:'Camera 1',to:'Router',fingerprint:'v1'}];
  const db={shows:[show],stock:[{key:'cam',name:'Camera',category:'Video',owned:1}],warehouseZone:'America/Chicago'};
  TSAVAssets.register(db,{key:'cam',barcode:'CAM-101',serial:'TX101',home:'Shop'},{id:'cam-1'});
  const context=await browser.newContext({viewport:{width:390,height:844},deviceScaleFactor:3,serviceWorkers:'block'});
  const page=await context.newPage(), labels=await context.newPage();
  const errors=[];
  t.after(async()=>{await context.close();assert.deepEqual(errors,[])});
  page.on('pageerror',e=>errors.push(e.message));
  page.setDefaultTimeout(4000);
  const bundle=['jsQR','field'].map(name=>fs.readFileSync(path.join(src,name+'.js'),'utf8')).join('\n;\n');
  let packet=Ops.mobileData(db,show);
  await page.route('**/*',route=>{
    if(route.request().url()!==origin+'/Field-guide.html'){
      errors.push('Unexpected network request');return route.abort();
    }
    return route.fulfill({contentType:'text/html',body:'<!doctype html><meta charset=utf-8><body>'+
      '<script type=application/json id=packet>'+JSON.stringify(packet).replaceAll('<','\\u003c')+'</script>'+
      '<main id=field></main><script>'+bundle+'</script>'});
  });
  await page.goto(origin+'/Field-guide.html');
  const tab=name=>page.getByRole('button',{name,exact:true}).press('Enter');
  const render=async html=>{
    await labels.setContent(html);
    return labels.locator('svg').first().screenshot();
  };
  const photo=buffer=>page.setInputFiles('#image',{name:'tag.png',mimeType:'image/png',buffer});
  const download=async()=>{
    const result=page.waitForEvent('download');
    await page.locator('#send').press('Enter');
    return JSON.parse(fs.readFileSync(await (await result).path(),'utf8'));
  };
  assert.equal(await page.locator('#list article').count(),13);
  await tab('Trucks');assert.equal(await page.locator('#list details').count(),2);
  await page.fill('#sign','QA');
  await tab('Tasks');await page.locator('input[data-check]').press('Space');
  const line=await render(TSAVThermal.label(show,packet.cables[0],'B',TSAVThermal.profile()));
  await photo(line);
  await page.getByText(/Cable end B found/).waitFor();
  await page.fill('#list textarea','Signal verified');
  await page.locator('button[value=Pass]').press('Enter');
  const unit=await render(Ops.tags(packet.units));
  await photo(unit);
  await page.getByText(/Equipment found/).waitFor();
  await page.locator('button[value=checkout]').press('Enter');
  await page.reload();await page.getByText(/3 pending results/).waitFor();
  const result=await download();
  assert.equal(result.lines[0].end,packet.cables[0].qrB);
  const review=Ops.reviewField(db,show,result);
  assert.deepEqual(review.changes.map(x=>x.status),['Ready','Ready','Ready']);
  const {next,assets}=Ops.reconcile(db,show,review.ok);
  assert.equal(next.production.tasks[0].done,true);
  assert.equal(next.fleet.checks[0].end,'B');
  assert.equal(next.fleet.checks[0].notes,'Signal verified');
  assert.equal(assets[0].showId,show.id);
  const current={...db,shows:[next],assets};
  next.production.cables[0].to='Router 2';
  packet=Ops.mobileData(current,next,new Date(Date.parse(packet.issued)+60000).toISOString());
  await page.reload();await page.fill('#sign','QA');
  await photo(line);await page.getByText(/No unique match/).waitFor();
  await photo(unit);await page.getByText(/Equipment found/).waitFor();
  await page.locator('button[value=return]').press('Enter');
  const returned=Ops.reconcile(current,next,await download());
  assert.equal(returned.assets[0].showId,'');
  assert.equal(returned.assets[0].history.at(-1).action,'return');
  assert.equal(TSAVThermal.rows(returned.next)[0].status,'Pending');
});
