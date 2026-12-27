// Run against a fresh loopback database, a simulated window bridge and two Chromium clients.
'use strict';
const fs=require('node:fs'),path=require('node:path'),http=require('node:http');
const {once}=require('node:events'),{spawn}=require('node:child_process'),{chromium}=require('playwright');
const assert=require('node:assert/strict');
const script=String.raw`
import server, threading, tempfile
from pathlib import Path
with tempfile.TemporaryDirectory() as directory:
    with server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
        host.database=Path(directory)/'trial.db'
        key=server.init(host.database,'Show caller')
        server.upgrade(host.database)
        print(host.server_port,key,flush=True)
        t=threading.Thread(target=host.serve_forever)
        t.start()
        try: input()
        finally: host.shutdown(); t.join()
`;
const host=spawn('python',['-B','-u','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,windowsHide:true,stdio:['pipe','pipe','inherit']});
let camera=1;
const bridge=http.createServer(async(req,res)=>{
 const u=new URL(req.url,'http://127.0.0.1');
 if(u.pathname==='/api/live-snapshot')return res.writeHead(200,{'Content-Type':'application/json'}).end(JSON.stringify({
  project:'hall-one',video:['Switcher 1 Program = Camera '+camera,'Switcher 1 Preview = Camera 2'],lighting:['Main = cue 8']}));
 if(u.pathname==='/api/pick')return res.writeHead(200,{'Content-Type':'application/json'}).end(JSON.stringify({
  text:'Good morning and welcome to our annual leadership summit.\n\nToday we will explore three ways to bring our teams together across the region.'}));
 if(u.pathname.startsWith('/api/')){
  let body='';for await(const c of req)body+=c;
  const json=JSON.parse(body||'{}');
  return res.writeHead(200,{'Content-Type':'application/json'}).end(JSON.stringify(json.action==='draft'?{}:{db:{shows:[],stock:[]},tag:'1',projects:[]}));
 }
 if(!/^\/[\w.-]+\.(html|js|css|png)$/.test(u.pathname))return res.writeHead(404).end();
 const file=path.join(__dirname,'../ShowPlanner',u.pathname);
 if(!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
let browser,desk,phone;
const errors=[];
async function test(){
 const [line]=await once(host.stdout,'data'),[port,key]=String(line).trim().split(' ');
 const origin='http://127.0.0.1:'+port;
 const api=async(action,body)=>{
  const r=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},body:JSON.stringify({action,...body})});
  const data=await r.json();assert.equal(r.status,200,data.error);return data;
 };
 const spec={family:'Panel',io:'SDI',power:200,weight:5,height:500,width:500,depth:100,output:1000,cost:20,capital:500,hire:45};
 const stock=['panel:A','panel:B'].map((k,i)=>({name:i?'500 mm touring cabinet':'500 mm studio cabinet',key:k,spec,category:'Video',owned:i?10:5}));
 const show={id:'hall',identity:'hall-one',name:'Northstar Leadership Summit',start:'2027-01-14T08:00',end:'2027-01-14T21:00',venue:'Grand Ballroom',events:[],
  budget:{revenue:4500,lines:[{id:'res',category:'Transportation',name:'Truck',rate:400,qty:1}]},
  items:[{key:'panel:A',qty:6,ordered:0}],production:{walls:[{name:'Main LED',id:'led',columns:3,rows:2,key:'panel:A'}],tasks:[{id:'deck',name:'Set stage',department:'Stage',who:'',due:'',done:false,requires:[]}],cables:[],routes:[],power:[],checks:{},cases:[]}};
 const asset={id:'u',key:'panel:A',barcode:'LED-101',serial:'S101',home:'Bin A',location:'Bin A',condition:'ready',showId:'',history:[]};
 stock.push({key:'ptz',name:'PTZ camera',category:'Video',owned:3});
 show.items.push({key:'ptz',qty:2,ordered:0});
 const breakout={id:'breakout',name:'Studio B',venue:'Lake Hall',start:show.start,end:show.end,events:[],items:[{key:'ptz',qty:2,ordered:0}]};
 const {tag}=await api('seed',{db:{stock,shows:[show,breakout],assets:[asset]},tag:'0'});
 await api('live',{show:'breakout',op:'add',nonce:'opening',version:0,
  cues:[{title:'Workshop',speaker:'Casey Morgan',seconds:900,departments:['Stage']}]});
 const field=await api('grant',{name:'Jules Morgan',role:'technician',days:1,show:show.id});
 await api('publish',{tag,show:show.id,audience:'field',details:{version:1,id:show.id,show:show.name,venue:show.venue,warehouse:'Shop',tasks:[{id:'deck',name:'Set stage',key:'basis',done:false}],cables:[],units:[],events:[],trips:[]}});
 bridge.listen(0,'127.0.0.1');await once(bridge,'listening');
 browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
 desk=await browser.newPage({viewport:{width:1480,height:1024}});
 phone=await browser.newPage({viewport:{width:390,height:844}});
 for(const page of [desk,phone]){page.setDefaultTimeout(7000);page.on('pageerror',err=>errors.push(err.message))}
 await desk.goto('http://127.0.0.1:'+bridge.address().port+'/desk.html#mock!calendar');
 const tab=async(group,id)=>{await desk.click('[data-tabs^="'+group+'"]');await desk.click('#'+id)};
 await tab('server','server');
 await desk.fill('.sv-login [name=origin]',origin);await desk.fill('.sv-login [name=key]',key);await desk.click('.sv-login button');
 await desk.waitForSelector('.rc-launch');await tab('calendar','caller');
 await phone.goto(origin);await phone.fill('#key',field.key);await phone.click('#login button');
 await phone.click('[data-live=toggle]');
 const wait=(p,selector,value)=>p.waitForFunction(([s,v])=>document.querySelector(s)?.textContent.includes(v),[selector,value]);
 await wait(desk,'[data-lv=crew]','Jules Morgan');
 for(const t of ['Stand by for opening video','Bring up lectern special','Camera 2 · medium shot']){
  await desk.fill('[data-lv=add] input[name=title]',t);await desk.click('[data-lv=add] button:not([type])');
  await wait(desk,'[data-lv=upcoming]',t);
 }
 await desk.click('[data-lv=timer] button:not([type])');await wait(phone,'[data-lv=mode]','Countdown');
 await desk.click('[data-live=Standby]');await wait(phone,'.lv-phase','Standby');await phone.click('[data-live=ack]');
 await wait(desk,'[data-lv=crew]','Ready');
 if(process.env.PLANNER_SCREENSHOT){await desk.waitForSelector('#toast',{state:'hidden'});await desk.screenshot({path:process.env.PLANNER_SCREENSHOT})}
 await desk.click('[data-live=Go]');await wait(phone,'.lv-phase','Go');await phone.click('[data-live=ack]');
 await wait(desk,'[data-lv=crew]','Received');
 await phone.click('[data-incident]');assert.match(await phone.inputValue('[data-lv=report] input[name=item]'),/deck/);
 await phone.fill('[data-lv=report] input[name=title]','Loose connector');await phone.click('[data-lv=report] button');
 await desk.click('[data-lv=issues] button');await desk.selectOption('[data-lv=update] select[name=assigned]',field.id);
 await desk.click('[data-lv=update] button:not([type])');await wait(phone,'[data-lv=issues]','Jules Morgan');
 await phone.click('[data-lv=issues] button');await phone.selectOption('[data-lv=update] select[name=status]','Resolved');
 await phone.fill('[data-lv=update] input','Connector replaced');await phone.click('[data-lv=update] button:not([type])');
 await wait(desk,'[data-lv=issues]','Resolved');
 assert.ok(await phone.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),'phone layout overflow');
 await desk.selectOption('[data-lv=role]','Audio');assert.ok(await desk.isHidden('[data-lv=add]'));
 const shot=async name=>{
  if(process.env.PLANNER_SCREENSHOT){
   await desk.waitForSelector('#toast',{state:'hidden'});
   await desk.screenshot({path:path.join(path.dirname(process.env.PLANNER_SCREENSHOT),name+'.png')});
  }
 };
 const save=async()=>{await desk.click('#modal [type=submit]');await desk.waitForSelector('#modal',{state:'hidden'});await wait(desk,'#sync','Shared / saved')};
 await tab('inventory','swaps');await shot('Swaps');await desk.click('[data-prod=swap0]');await save();await wait(desk,'.pt','500 mm touring cabinet');
 await desk.click('#tiles');await desk.click('[data-prod=pos0]');await desk.fill('#modal [name=code]','S101');await desk.fill('#modal [name=batch]','B12');await save();
 await wait(desk,'.pt-map','S101');await shot('Tiles');
 await tab('fleet','loadin');await shot('LoadIn');await desk.click('[data-prod=apply]');await save();
 await tab('budget','forecast');await shot('Forecast');await desk.click('[data-prod=adjust]');await desk.fill('#modal [name=reserve]','5');await save();
 await desk.click('#analytics');await wait(desk,'.pt','Company analytics');await shot('Analytics');
 const loaded=await api('load',{}),updated=loaded.db.shows[0];
 assert.equal(updated.tileMap[0].asset,'u');assert.equal(updated.substitutions[0].qty,1);
 assert.equal(updated.events[0].title,'Set stage');assert.equal(updated.forecast.reserve,5);
 await tab('calendar','caller');
 await desk.selectOption('[data-lv=role]','Director');
 await wait(desk,'[data-lv=crew]','Jules Morgan');
 await wait(desk,'[data-lv=crew]','Director');
 const cue=desk.locator('[data-lv=upcoming] .lv-line');
 async function plan(n,path,who,minutes){
  await cue.nth(n).locator('[data-live^="plan:"]').click();
  const form=desk.locator('[data-lv=plan]');
  await form.locator('[name=path]').fill(path);await form.locator('[name=speaker]').fill(who);
  await form.locator('[name=minutes]').fill(String(minutes));
  await form.locator('button:not([type])').click();await form.waitFor({state:'hidden'});
 }
 await plan(0,'Main','Opening film',3);
 await plan(1,'Interview','Casey Morgan',12);
 await desk.fill('[data-lv=add] [name=title]','Audience questions');
 await desk.click('[data-lv=add] button:not([type])');
 await wait(desk,'[data-lv=upcoming]','Audience questions');
 await plan(2,'','Jamie Lee',8);
 await desk.selectOption('[data-lv=branch] [name=route]','Interview');await desk.click('[data-lv=branch] button');
 await wait(desk,'.lv-next','Camera 2');
 await shot('Rundown62');
 desk.once('dialog',dialog=>dialog.accept());
 await desk.click('[data-live=Standby]');await desk.click('[data-live=Go]');
 await wait(phone,'[data-lv=clock]','00:11:');
 await desk.click('[data-lv=presenter] summary');
 await desk.locator('[data-lv=screens] label',{hasText:'Jules Morgan'}).check();
 await desk.fill('[data-lv=send] [name=message]','Please leave time for audience questions.');
 await desk.click('[data-live=importScript]');
 await desk.waitForFunction(()=>document.querySelector('[data-lv=send] textarea').value.includes('leadership summit'));
 await desk.click('[data-lv=send] button:not([type])');
 await wait(phone,'[data-lv=screenMessage]','Please leave time');
 await phone.setViewportSize({width:1440,height:860});
 await phone.click('[data-live=screen]');
 await phone.click('[data-live=fullscreen]');
 await phone.waitForFunction(()=>document.fullscreenElement?.dataset.lv==='surface');
 assert.ok(await phone.evaluate(()=>document.elementFromPoint(60,40)?.closest('[data-lv=surface]')!==null),'display covered by operator controls');
 await wait(phone,'[data-lv=screenNow]','Casey Morgan');await wait(phone,'[data-lv=screenNext]','Jamie Lee');
 await desk.click('[data-live=playScript]');await phone.waitForFunction(()=>document.querySelector('.lv-reading')?.textContent!=='Good');
 await desk.click('[data-live=pauseScript]');
 await phone.waitForSelector('[data-lv=copy] .lv-reading');
 if(process.env.PLANNER_SCREENSHOT)await phone.screenshot({path:path.join(path.dirname(process.env.PLANNER_SCREENSHOT),'Presenter62.png')});
 await phone.click('[data-lv=copy]');await phone.click('[data-live=mirror]');assert.ok(await phone.isVisible('.lv-mirror'));
 await phone.click('[data-live=exit]');await phone.waitForFunction(()=>!document.fullscreenElement);
 await desk.click('[data-live=rewindScript]');await wait(desk,'[data-lv=word]','0 of');
 await desk.click('[data-lv=presenter] summary');
 await desk.click('[data-lv=recorder] summary');await wait(desk,'[data-lv=eventCount]','recorded');
 await desk.click('[data-live=record]');await wait(desk,'[data-lv=captureState]','Capturing');
 camera=3;
 for(let i=0;i<50;i++){
  const entries=(await api('live',{op:'timeline',show:'hall'})).events;
  if(entries.some(e=>e.kind==='Switcher'&&e.detail.includes('Camera 3')))break;
  await new Promise(resolve=>setTimeout(resolve,100));
 }
 await desk.click('[data-live=refreshLog]');
 await wait(desk,'[data-lv=events]','Switcher 1 Program = Camera 3');
 await wait(desk,'[data-lv=events]','Main = cue 8');
 await desk.click('[data-live=record]');await desk.click('[data-live=refreshLog]');
 await wait(desk,'[data-lv=eventCount]','recorded');
 await shot('Replay62');
 await desk.click('[data-live=replay]');await wait(desk,'[data-live=replay]','Pause replay');
 await desk.click('[data-live=replay]');await wait(desk,'[data-live=replay]','Replay');
 const timeline=await api('live',{op:'timeline',show:'hall'});
 assert.ok(timeline.events.some(x=>x.kind==='Schedule'&&x.detail.includes('Set stage')));
 assert.ok(timeline.events.some(x=>x.kind==='Switcher'&&x.detail.includes('Camera 3')));
 assert.ok(timeline.events.every(x=>!x.detail.includes('audience questions.')));
 await desk.click('[data-lv=recorder] summary');
 const lv=k=>desk.locator('[data-lv="'+k+'"]');
 const action=k=>desk.locator('[data-lvop="'+k+'"]');
 const fill=(p,k,v)=>lv(p).locator('[name="'+k+'"]').fill(String(v));
 const commit=async p=>{await lv(p).locator('button:not([type])').click()};
 const toggle=p=>lv(p).locator('summary').click();
 const capture=async (k,section)=>{
  if(!process.env.PLANNER_SCREENSHOT)return;
  await desk.waitForSelector('#toast',{state:'hidden'});
  const panel=section?lv(section):desk.locator('.lv');
  await panel.evaluate(el=>el.scrollIntoView({block:'start'}));
  await desk.screenshot({path:path.join(path.dirname(process.env.PLANNER_SCREENSHOT),k+'63.png')});
 };
 // Exercise the command center, bus labels and local-only camera lifecycle.
 await desk.click('.rc-launch');await desk.click('.rc-join');await wait(desk,'.rc-state','Connected');await desk.click('.rc-collapse');
 await action('center').click();await wait(desk,'[data-lv=program]','Camera 3');
 await wait(desk,'[data-lv=preview]','Camera 2');
 await wait(desk,'[data-lv=radio]','online');
 await action('scan').click();
 await desk.selectOption('[data-camera="0"]',{index:1});
 await desk.waitForFunction(()=>document.querySelector('[data-lv=video0]').videoWidth>0);
 await action('stop').click();assert.ok(await lv('video0').isHidden());
 await capture('Command');
 await action('center').click();await toggle('guests');
 const visit=async(name,mic,stage)=>{
  await fill('visit','name',name);await fill('visit','mic',mic);
  await lv('visit').locator('select').selectOption(stage);
  await commit('visit');await wait(desk,'[data-lv=checkpoints]',name);
 };
 await visit('Casey Morgan','RF 01','On stage');
 await visit('Jamie Lee','RF 02','Slides approved');
 await action('next:1').click();
 assert.equal(await lv('visit').locator('[name=stage]').inputValue(),'Green room');
 await commit('visit');
 await desk.waitForSelector('[data-lv=checkpoints] .lv-changing:text-is("Green room")');
 await capture('Arrivals','guests');
 await toggle('guests');await toggle('media');
 const png=await desk.evaluate(()=>{
  const c=document.createElement('canvas');c.width=1920;c.height=1080;
  return c.toDataURL().split(',')[1];
 });
 const inspect=async(bytes,name)=>{
  await lv('check').locator('input[type=file]').setInputFiles({name,mimeType:'image/png',buffer:bytes});
  await commit('check');
  await wait(desk,'[data-lv=results]','1920');
 };
 const approve=()=>desk.once('dialog',d=>d.accept());
 await fill('check','station','Playback A');await fill('check','seconds',0);await fill('check','channels',0);
 await inspect(Buffer.from(png,'base64'),'Opener-approved.png');
 approve();await action('approve').click();await wait(desk,'[data-lv=baseline]','Opener-approved');
 await inspect(Buffer.from(png,'base64'),'Opener-approved.png');
 await action('report').click();await wait(desk,'[data-lv=baseline]','Same file');
 await fill('check','station','Playback B');
 await inspect(Buffer.concat([Buffer.from(png,'base64'),Buffer.from('edited')]),'Opener-local.png');
 await action('report').click();await wait(desk,'[data-lv=baseline]','Different file');
 await capture('Playback','media');
 await toggle('media');await toggle('rooms');
 await desk.check('[data-lv=choices] [value=breakout]');await commit('compare');
 await wait(desk,'[data-lv=roomSummary]','min short');await wait(desk,'[data-lv=roomSummary]','over owned');
 await capture('Rooms','rooms');
 await toggle('rooms');await toggle('conditions');
 await lv('rules').locator('select').selectOption('Stage');
 await fill('rules','source','Playback A');await fill('rules','fallback','Main');
 await lv('rules').locator('[name=armed]').check();await commit('trial');
 await wait(desk,'[data-lv=simulation]','Block GO');
 const before=await api('live',{op:'poll',show:'hall'});
 assert.ok(!before.board.rules);approve();await commit('rules');
 await wait(desk,'[data-lv=armed]','Rules armed');
 await desk.click('[data-live=Standby]');await wait(desk,'[data-lv=alerts]','GO blocked');
 await wait(phone,'[data-lv=call]','Audience questions');
 await wait(phone,'.lv-phase','Standby');
 await capture('Rules','conditions');
 await phone.click('[data-live=ack]');await wait(desk,'[data-lv=crew]','Ready');
 assert.ok(await lv('alerts').isHidden());
 await desk.click('[data-live=Go]');await wait(phone,'.lv-phase','Go');
 await action('disarm').click();await wait(desk,'[data-lv=armed]','Rules off');
 assert.ok(await desk.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),'desk layout overflow');
 console.log('Passed command center, camera monitoring, speaker handoff, preflight, multi-room checks, rule simulation and a gated GO.');

 assert.deepEqual(errors,[]);
 console.log('Passed live crew, equipment, all five production tools, conditional cue, presenter screen, script, recording and replay.');
}
test().catch(async e=>{
 console.error(e.stack,errors);
 for(const p of [desk,phone])if(p)console.error((await p.locator('body').innerText()).slice(-760));
 process.exitCode=1;
}).finally(async()=>{await browser?.close();bridge.close();host.stdin.end('\n')});
