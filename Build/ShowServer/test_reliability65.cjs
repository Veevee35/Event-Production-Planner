// Real HTTP and WebSocket through two local TCP gateways, with synthetic microphones.
'use strict';
const {spawn}=require('node:child_process'),{once}=require('node:events'),assert=require('node:assert/strict');
const path=require('node:path'),{chromium}=require('playwright');
const kit=process.env.PLANNER_TEST_KIT||__dirname;
const sample=String.raw`
import server,cluster,threading,tempfile,json,sys
from pathlib import Path
class Route:
    active=True
    def current(self):
        return ('a',) if self.active else None
with tempfile.TemporaryDirectory() as d,server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
    host.database=Path(d)/'demo.db'
    key=server.init(host.database,'Show caller')
    payload={'shows':[dict(id='hall',name='Grand Ballroom',venue='Conference Center',events=[],items=[])],'stock':[]}
    server.request(host.database,key,dict(action='seed',tag='0',db=payload))
    second=server.request(host.database,key,dict(action='grant',name='Video engineer',role='planner',days=1,show='hall'))['key']
    a,b=Route(),Route()
    a.nodes=b.nodes={'a':host.server_address}
    with cluster.Gateway(('127.0.0.1',0),a) as front,cluster.Gateway(('127.0.0.1',0),b) as back:
        origins=['http://127.0.0.1:'+str(p.server_address[1]) for p in (front,back)]
        host.monitor.recorder.gateways=origins
        for service in (front,back,host):
            threading.Thread(target=service.serve_forever,daemon=True).start()
        print(json.dumps([origins,key,second]),flush=True)
        try:
            for line in sys.stdin:
                if line.strip()=='cut':
                    a.active=False
                    front.shutdown()
                    front.server_close()
                if line.strip()=='end':
                    break
        finally:
            for service in (front,back,host):
                service.shutdown()
`;
async function run(browser,host){
 const lines=require('node:readline').createInterface({input:host.stdout,crlfDelay:Infinity});
 const {value}=await lines[Symbol.asyncIterator]().next();
 lines.close();
 const [[origin,alternate],first,second]=JSON.parse(value);
 const errors=[];
 const wait=(p,q,text)=>p.waitForFunction(([q,t])=>document.querySelector(q)?.textContent.includes(t),[q,text]);
 const open=async(key,name)=>{
  const p=await browser.newPage({viewport:{width:1420,height:1070}});
  p.setDefaultTimeout(18000);
  p.on('pageerror',err=>errors.push(err.message));
  await p.goto(origin);
  await p.fill('#key',key);await p.click('#login button');
  await wait(p,'#who',name);await wait(p,'#gateway65','Backup verified');
  await p.waitForSelector('.rc-launch');return p;
 };
 const desk=await open(first,'Show caller'),video=await open(second,'Video engineer');
 const shoot=async(name,q)=>{
  if(!process.env.COMMS65_IMAGES)return;
  const el=desk.locator(q);await el.scrollIntoViewIfNeeded();
  await el.screenshot({path:path.join(process.env.COMMS65_IMAGES,name+'65.png')});
 };
 await desk.click('[data-page="Workstations"]');
 await desk.click('.sv-test65 summary');await desk.click('[data-net=start]');
 await wait(desk,'[data-net=state]','2 reports');
 assert.equal(await desk.locator('[data-net=results] tbody tr').count(),2);
 await shoot('Qualify','.sv-test65');
 const saved=desk.waitForEvent('download');await desk.click('[data-net=export]');assert.match((await saved).suggestedFilename(),/\.csv$/);
 console.log('Two workstations completed individual RTT, variation, uplink and downlink checks.');
 for(const p of [video,desk]){
  await p.click('.rc-launch');await p.click('.rc-join');await wait(p,'.rc-state','Connected');
  await p.click('.rc-listen');await wait(p,'.rc-listen','Leave voice');
  await p.click('.rc-mic');await wait(p,'.rc-mic','Disable mic');
 }
 await video.click('.rc-live');await wait(video,'.rc-live','Mute mic');
 await desk.click('.rc-setup summary');
 await wait(desk,'.rc-targets65','1 active');
 await desk.selectOption('.rc-buffer','3');await wait(desk,'.rc-targets65','60');
 await wait(desk,'.rc-targets65','1 active');
 await shoot('Jitter','.rc-setup');
 await desk.click('.rc-setup summary');
 await desk.click('.rc-strip65 summary');await desk.click('.rc-speech65');
 assert.equal(await desk.inputValue('.rc-strip65-gate'),'-48');
 await desk.locator('.rc-strip65-side').press('ArrowRight');
 await wait(desk,'.rc-stripnote65','Local sidetone');
 await shoot('Processing','.rc-strip65');
 console.log('AudioWorklet playback targets, speech settings and local monitoring controls passed.');
 await desk.click('.rc-strip65 summary');
 await desk.click('.rc-live');await wait(desk,'.rc-live','Mute mic');
 host.stdin.write('cut\n');
 await wait(desk,'#gateway65','Backup active');
 await wait(desk,'.rc-listen','Leave voice');
 await wait(desk,'.rc-state','Connected');
 assert.equal(await desk.innerText('.rc-mic'),'Enable mic');
 assert.equal(await desk.isDisabled('.rc-live'),true);
 assert((await desk.innerText('#gateway65')).includes(alternate));
 await desk.click('.rc-collapse');
 const room=desk.locator('[data-room]');
 await room.waitFor();await desk.click('[data-sync]');await wait(desk,'[data-cp-info]','Conference Center');
 await desk.waitForSelector('.sv-incidents65');
 if(process.env.COMMS65_IMAGES){
   await desk.evaluate(()=>window.scrollTo(0,0));
   const header=await desk.locator('.cp-tabs').boundingBox();
   await desk.screenshot({clip:{x:0,y:0,width:1420,height:header.y+header.height+15},path:path.join(process.env.COMMS65_IMAGES,'Gateway65.png')});
 }
 await desk.click('.sv-incidents65 summary');await wait(desk,'[data-net=events]','Desk changed gateway');
 await wait(desk,'[data-net=events]','Intercom disconnected');
 await shoot('Incident','.sv-incidents65');
 await desk.selectOption('[data-net=filter]','Communications');
 assert(!(await desk.innerText('[data-net=events]')).includes('Desk changed gateway'));
 const download=desk.waitForEvent('download');await desk.click('[data-net=save]');assert.match((await download).suggestedFilename(),/\.csv$/);
 console.log('Primary TCP gateway interruption, automatic endpoint change, monitoring recovery with mic off and filtered event exports passed.');
 assert.deepEqual(errors,[]);
}
(async()=>{
 const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
 const host=spawn('python',['-B','-u','-c',sample],{cwd:kit,windowsHide:true,stdio:['pipe','pipe','inherit']});
 try{await run(browser,host)}
 finally{await browser.close();host.stdin.end('end\n');await once(host,'exit')}
})().catch(error=>{console.error(error);process.exitCode=1});
