// Disposable Production Server, synthetic devices, isolated browser contexts, UDP loopback only.
'use strict';
const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),http=require('node:http'),udp=require('node:dgram');
const assert=require('node:assert/strict'),{once}=require('node:events'),{spawn}=require('node:child_process');
const {chromium}=require('playwright'),{stringOSC}=require('./showbridge64.cjs');
const kit=process.env.PLANNER_TEST_KIT||__dirname,images=process.env.PLANNER_HARDWARE_IMAGES;
const sample=String.raw`
import server,threading,tempfile
from pathlib import Path
with tempfile.TemporaryDirectory() as d,server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
    host.database=Path(d)/'gear.db'
    key=server.init(host.database,'Show caller')
    data={'shows':[dict(id='hall',name='Grand Ballroom',venue='Conference Center',events=[],items=[])],'stock':[]}
    server.request(host.database,key,dict(action='seed',tag='0',db=data))
    server.request(host.database,key,dict(action='live',op='add',version=0,nonce='1',show='hall',
                   cues=[dict(title='Opening remarks',departments=['Video'])]))
    others=[server.request(host.database,key,dict(action='grant',role='planner',name=name,days=1,show='hall'))['key'] for name in ('Primary','Backup','Bridge')]
    print(host.server_port,key,*others,flush=True)
    t=threading.Thread(target=host.serve_forever)
    t.start()
    try: input()
    finally: host.shutdown();t.join()
`;
const host=spawn('python',['-B','-u','-c',sample],{cwd:kit,windowsHide:true,stdio:['pipe','pipe','inherit']});
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'epp-device-test-'));
function wav(){
 const data=Buffer.alloc(44+60*16000);
 data.write('RIFF');data.writeUInt32LE(data.length-8,4);data.write('WAVEfmt ',8);
 data.writeUInt32LE(16,16);data.writeUInt16LE(1,20);data.writeUInt16LE(1,22);
 data.writeUInt32LE(8000,24);data.writeUInt32LE(16000,28);data.writeUInt16LE(2,32);data.writeUInt16LE(16,34);
 data.write('data',36);data.writeUInt32LE(data.length-44,40);return data;
}
const peer=udp.createSocket('udp4'),errors=[];
let browser,bridge,desk,port,token,origin;
const messages=[];
peer.on('message',buf=>messages.push(buf.toString().split('\0')[0]));
async function until(check){
 for(let n=0;n<90;n++){
  if(await check())return;
  await new Promise(resolve=>setTimeout(resolve,90));
 }
 throw Error('Expected device state was not reached.');
}
async function open(key,width){
 const page=await browser.newPage({viewport:{width,height:960}});
 page.setDefaultTimeout(7000);
 page.on('pageerror',err=>errors.push(err.message));
 page.on('dialog',d=>d.accept());
 await page.goto(origin);await page.fill('#key',key);await page.click('#login button');
 await page.click('[data-page="Show caller"]');
 await page.click('.hw64 > summary');
 await page.waitForFunction(()=>document.querySelector('[data-lv=signal]')?.textContent==='Connected');
 return page;
}
const field=(page,k)=>page.locator('[data-hw="'+k+'"]');
const control=k=>field(desk,k);
const press=k=>control(k).click();
const tab=name=>desk.click('[data-tab64="'+name+'"]');
const shot=async name=>{
 if(!images)return;
 const panel=desk.locator('.hw64');
 await panel.evaluate(el=>el.scrollIntoView({block:'start'}));
 await panel.screenshot({path:path.join(images,name+'64.png')});
};
const wait=async(k,v)=>desk.waitForFunction(([key,text])=>document.querySelector('[data-hw="'+key+'"]')?.textContent.includes(text),[k,v]);
async function loopback(bridgeKey){
 const keyfile=path.join(dir,'bridge.txt');fs.writeFileSync(keyfile,bridgeKey);
 const server=http.createServer().listen(0,'127.0.0.1');await once(server,'listening');
 port=server.address().port;server.close();await once(server,'close');
 peer.bind(0,'127.0.0.1');await once(peer,'listening');
 const socket=udp.createSocket('udp4');socket.bind(0,'127.0.0.1');await once(socket,'listening');
 const incoming=socket.address().port;socket.close();await once(socket,'close');
 bridge=spawn(process.execPath,['showbridge64.cjs','--server',origin,'--key-file',keyfile,'--show','hall','--simulate',
  '--write','--companion',String(port),'--osc-input','--osc-listen','127.0.0.1:'+incoming,'--osc-peer','127.0.0.1:'+peer.address().port],
  {cwd:kit,windowsHide:true,stdio:['ignore','pipe','pipe']});
 bridge.stderr.on('data',s=>console.warn(String(s).trim()));
 bridge.stdout.on('data',s=>{token=String(s).match(/[a-f0-9]{40}/)?.[0]||token});
 await until(()=>token&&messages.includes('/epp/cue'));
 return incoming;
}
async function panel(route,auth=token){
 const response=await fetch('http://127.0.0.1:'+port+route,{method:route==='/status'?'GET':'POST',headers:{Authorization:'Bearer '+auth}});
 return [response.status,await response.json()];
}
async function testModule(directory){
 const mod=require('node:child_process').fork(path.resolve(directory,'index.js'),[],{
  cwd:directory,windowsHide:true,env:{...process.env,MODULE_MANIFEST:path.resolve(directory,'companion/manifest.json'),
   CONNECTION_ID:'rehearsal',VERIFICATION_TOKEN:'local-test'}
 });
 let seq=900,ack=false,actions=[],armed=false,read=false,problem='';
 const call=(name,args)=>mod.send({direction:'call',name,callbackId:++seq,payload:JSON.stringify(args)});
 mod.on('message',msg=>{
  if(msg.direction==='response'){
   if(!msg.success)problem=msg.payload;
   else ack=true;
   return;
  }
  const content=msg.payload&&JSON.parse(msg.payload);
  if(msg.name==='register'){
   mod.send({direction:'response',callbackId:msg.callbackId,success:true,payload:'{}'});
   call('init',{label:'Planner',isFirstInit:false,config:{port},secrets:{token},lastUpgradeIndex:-1,actions:{},feedbacks:{}});
  }
  if(msg.name==='setActionDefinitions')actions=content.actions.map(a=>a.id);
  if(msg.name==='setFeedbackDefinitions')armed=content.feedbacks.some(f=>f.id==='armed');
  if(msg.name==='setVariableValues'&&msg.payload.includes('Camera 1'))read=true;
 });
 try{
  await until(()=>problem||ack&&read&&armed&&actions.includes('standby'));
  assert.equal(problem,'');
  assert.equal(actions.length,6);
  call('executeAction',{surfaceId:'practice',action:{id:'op',controlId:'desk',actionId:'standby',options:{},disabled:false,upgradeIndex:null}});
  await wait('phase','Standby');
  console.log('Companion module IPC startup, actions, variables, feedback and actual Standby request passed.');
 }finally{mod.kill()}
}
async function run(){
 const output=require('node:readline').createInterface({input:host.stdout,crlfDelay:Infinity});
 const {value:line}=await output[Symbol.asyncIterator]().next();
 output.close();
 assert(line&&line.trim().split(' ').length===5,'Expected a complete test host startup line');
 const [portNumber,lead,first,second,bridgeKey]=String(line).trim().split(' ');origin='http://127.0.0.1:'+portNumber;
 browser=await chromium.launch();desk=await open(lead,1140);
 await press('previewKey');await wait('preview','Camera 3');await press('cut');await wait('program','Camera 3');
 await press('auto');await wait('program','Camera 1');await shot('Atem');
 await tab('companion');await press('keyGo');await press('keyMute');await wait('mic','Closed');await shot('CompanionKeys');
 await tab('osc');await control('oscChoice').selectOption('/epp/go');await press('oscTest');await wait('out','Go');await shot('Osc');
 await tab('tc');await press('connect');await wait('clockState','Locked');await press('zero');await shot('Timecode');await press('stop');
 await tab('backup');await press('lag');await wait('health','Out of sync');assert.equal(await control('take').isDisabled(),true);
 await press('align');await wait('health','Matched');await shot('Pair');
 await press('fail');await press('take');await wait('msg','Backup on simulated program');
 assert.equal(await desk.locator('[data-lv=call]').innerText().then(x=>x.includes('Stand by for first call')),true);
 console.log('Five device simulations passed without calling a live cue.');
 const incoming=await loopback(bridgeKey);
 assert.equal((await panel('/status','incorrect'))[0],403);assert.equal((await panel('/press/go'))[0],409);
 await press('link');await wait('linkState','Simulated bridge');
 await tab('switch');await press('arm');await press('previewKey');await wait('preview','Camera 3');await press('cut');await wait('program','Camera 3');
 await press('auto');await wait('program','Camera 1');
 await tab('companion');await press('surface');await until(async()=>(await panel('/status'))[1].armed);
 if(process.env.PLANNER_COMPANION_MODULE)await testModule(process.env.PLANNER_COMPANION_MODULE);
 else assert.equal((await panel('/press/standby'))[0],200);
 await wait('phase','Standby');
 await until(async()=>(await panel('/status'))[1].phase==='Standby');
 peer.send(Buffer.concat([stringOSC('/epp/go'),stringOSC(',i'),Buffer.from([0,0,0,1])]),incoming,'127.0.0.1');
 await wait('phase','Go');await until(()=>messages.includes('/epp/fired'));
 await tab('osc');await wait('in','/epp/go');await wait('oscMode','Connected');
 console.log('Live loopback bridge, simulated switcher, Companion API protection, cue key and OSC round trip passed.');
 await tab('tc');await desk.click('[data-lv=recorder] summary');await desk.waitForFunction(()=>parseInt(document.querySelector('[data-lv=eventCount]').textContent)>0);
 await press('connect');await control('follow').check();await wait('clockState','Rehearsal chase');await press('stop');

 const register=async(key,slot,width)=>{
  const player=await open(key,width);
  await field(player,'link').click();
  await player.click('[data-tab64=backup]');await player.click('.hw-local > summary');
  await field(player,'slot').selectOption(slot);
  await field(player,'clip').setInputFiles({name:'Opening.wav',mimeType:'audio/wav',buffer:wav()});
  await field(player,'register').click();
  assert.ok(await player.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),'Player layout');
  return player;
 };
 const a=await register(first,'A',390),b=await register(second,'B',995);
 await tab('backup');await wait('health','Matched · paused');
 await control('limit').fill('1200');
 await press('pairPlay');await wait('health','Matched · running');
 await field(b,'video').evaluate(v=>v.currentTime+=4);await wait('health','Out of sync');
 await press('align');await wait('health','Matched · running');
 await press('take');await wait('program','Camera 2');
 await press('pairStop');await wait('health','Matched · paused');
 await field(b,'free').click();await wait('b','Offline');
 await a.close();await b.close();
 // Drop and restore the same booking between status reports. Even a bridge
 // with unchanged source IDs must require a deliberate arm at the desk.
 const operation=async body=>{
  const response=await fetch(origin+'/api',{method:'POST',signal:AbortSignal.timeout(6000),
   headers:{Authorization:'Bearer '+lead,'Content-Type':'application/json'},body:JSON.stringify(body)});
  assert.equal(response.status,200);return response.json();
 };
 const before=await operation({action:'load'});
 const removed=await operation({action:'save',tag:before.tag,db:{...before.db,shows:[]}});
 await operation({action:'save',tag:removed.tag,db:before.db});
 await tab('switch');await wait('linkState','Monitor only');
 assert.equal(await control('cut').isDisabled(),true);
 await until(async()=>!(await panel('/status'))[1].armed);
 await wait('linkState','Simulated bridge');
 await press('arm');await wait('linkState','Outputs armed');
 await press('previewKey');await wait('preview','Camera 3');
 await press('arm');
 console.log('Restoring a booking disabled live controls until the caller explicitly rearmed them.');
 await press('link');assert.deepEqual(errors,[]);
 console.log('Rehearsal chase and two live browser players passed file match, start, drift, alignment, transfer and stop.');
}
run().catch(async e=>{
 console.error(e.stack,errors);process.exitCode=1;
 if(browser)for(const ctx of browser.contexts())for(const p of ctx.pages()){
  const ui=await p.locator('.hw64').innerText({timeout:300}).catch(()=>null);console.error(ui?.slice(-700));
 }
}).finally(async()=>{
 await browser?.close();host.stdin.end('\n');
 if(bridge)bridge.kill();
 try{peer.close()}catch{}
 fs.rmSync(dir,{recursive:true,force:true});
});
