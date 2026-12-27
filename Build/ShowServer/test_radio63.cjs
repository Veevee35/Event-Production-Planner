// Chromium and a real temporary loopback server. Microphones and crew are synthetic.
'use strict';
const {spawn}=require('node:child_process'),{once}=require('node:events');
const {chromium}=require('playwright');
const assert=require('node:assert/strict'),path=require('node:path');
const script=`
import server,tempfile,threading
from pathlib import Path
with tempfile.TemporaryDirectory() as td:
    with server.ProductionServer(("127.0.0.1",0),server.Handler) as srv:
        srv.database=Path(td)/"radio.db"
        print(srv.server_port,server.init(srv.database,"Show caller"),flush=True)
        thread=threading.Thread(target=srv.serve_forever)
        thread.start()
        try: input()
        finally:
            srv.shutdown()
            thread.join()
`;
async function run(browser,host){
  const [message]=await once(host.stdout,'data');
  const [port,key]=String(message).trim().split(' '),origin='http://127.0.0.1:'+port;
  const request=async(action,body={})=>{
    const r=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},
      body:JSON.stringify({action,...body})});
    const result=await r.json();assert.equal(r.status,200,result.error);
    return result;
  };
  const show={id:'r',name:'Leadership Summit · Main ballroom',items:[],events:[]};
  const {tag}=await request('seed',{tag:'0',db:{shows:[show],stock:[]}});
  const grant=(name,role='technician')=>request('grant',{show:'r',name,role,days:1});
  const tech=await grant('Camera 2'),house=await grant('House console','planner'),video=await grant('Video lead');
  await grant('Stage manager');await grant('Lighting lead');
  await request('publish',{show:'r',tag,audience:'field',details:{version:1,id:'r',show:show.name,venue:'Hall',warehouse:'Shop',
    tasks:[],events:[],cables:[],trips:[],units:[]}});
  const errors=[];
  const wait=(p,s,t)=>p.waitForFunction(([s,t])=>document.querySelector(s)?.textContent.includes(t),[s,t]);
  const open=async(session,width=1000)=>{
    const p=await browser.newPage({viewport:{width,height:1080}});
    p.setDefaultTimeout(7500);
    p.on('pageerror',e=>{console.error(e);errors.push(e.message)});
    await p.addInitScript(()=>{
      window.framesById={};
      window.WebSocket=class extends WebSocket{
        constructor(...args){
          super(...args);window.socket=this;
          this.addEventListener('message',e=>{
            if(e.data instanceof ArrayBuffer){
              const key=new DataView(e.data).getUint32(0,true);
              framesById[key]=(framesById[key]||0)+1;return;
            }
            const msg=JSON.parse(e.data);
            if(msg.type==='roster')window.roster=msg.members;
            if(msg.type==='probe'&&window.delayProbe&&!msg.simulated){
              e.stopImmediatePropagation();
              setTimeout(()=>this.dispatchEvent(new MessageEvent('message',
                {data:JSON.stringify({...msg,simulated:true})})),450);
            }
            if(msg.type==='ifb'&&msg.mode==='listen')window.returnStream=msg.stream;
          });
        }
      };
    });
    await p.goto(origin);
    if(session.user?.role==='admin'){
      await p.evaluate(([session,show])=>window.TSAVChannels.set(session,show),[session,show]);
    }else if(session.key===house.key){
      await p.evaluate(([session,show])=>window.TSAVChannels.set(session,show),[session,show]);
    }else{
      await p.fill('#key',session.key);
      await p.click('#login button');
    }
    await p.click('.rc-launch');await p.click('.rc-join');
    await wait(p,'.rc-state','Connected');await p.click('.rc-listen');
    await wait(p,'.rc-listen','Leave voice');return p;
  };
  const capture=async(p,name)=>{
    if(process.env.INTERCOM_IMAGES){
      const viewport=p.viewportSize();
      await p.setViewportSize({...viewport,height:1660});
      await p.locator('#rc-panel').evaluate(el=>el.scrollTop=0);
      const end={Program:'.rc-program63',Tally:'.rc-tally63',Matrix:'.rc-grid63',Recovery:'.rc-health',Activity:'.rc-activity63'};
      const {x,y,width}=await p.locator('#crew-radio').boundingBox();
      const last=await p.locator(end[name]).boundingBox();
      const height=last.y+last.height+5-y;
      await p.screenshot({clip:{x,y,width,height},path:path.join(process.env.INTERCOM_IMAGES,name+'63.png')});
      await p.setViewportSize(viewport);
    }
  };
  const enable=async p=>{await p.click('.rc-mic');await wait(p,'.rc-mic','Disable mic')};
  const focus=async(p,mode)=>assert.equal(await p.evaluate(m=>TSAVChannels.open(m,'r'),mode),true);
  const desk=await open({user:(await request('login')).user,key});
  const cam=await open(tech,450),monitor=await open(video,360);
  const hostUser=(await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+house.key,'Content-Type':'application/json'},
    body:JSON.stringify({action:'login'})}).then(r=>r.json())).user;
  const hostPage=await open({key:house.key,user:hostUser});
  await desk.waitForFunction(()=>window.roster?.length===4);
  await enable(hostPage);await enable(desk);
  await focus(hostPage,'program');await hostPage.click('.rc-feed63 summary');
  await hostPage.fill('.rc-label63','House mix');await hostPage.selectOption('.rc-bus63','Audio');
  await hostPage.check('.rc-source63');await hostPage.click('.rc-live');
  await focus(cam,'program');await cam.check('[aria-label="Monitor House mix"]');
  await cam.waitForFunction(()=>Object.values(framesById).some(n=>n>10));
  assert.deepEqual(await monitor.evaluate(()=>framesById),{});
  await cam.check('.rc-accept63');await focus(desk,'program');
  await desk.waitForFunction(()=>document.querySelector('.rc-ear63').options.length===2);
  await desk.selectOption('.rc-ear63',{label:'Camera 2'});
  await desk.focus('.rc-ifb63');await desk.keyboard.down('Space');
  await wait(cam,'.rc-guard63','IFB from Show caller');
  await cam.waitForFunction(()=>framesById[window.returnStream]>10);
  await capture(cam,'Program');await desk.keyboard.up('Space');
  await cam.waitForSelector('.rc-guard63',{state:'hidden'});
  assert.deepEqual(await monitor.evaluate(()=>framesById),{});
  assert.equal(await desk.isDisabled('.rc-live'),false);
  assert.equal(await desk.evaluate(()=>TSAVChannels.snapshot('different')),null);
  assert.equal(await cam.evaluate(()=>TSAVChannels.publishTally('r','Camera 1','Camera 2')),false);
  console.log('Passed subscribed program, one-way director audio, shared-channel privacy and booking guard.');
  await desk.click('.rc-program63 summary');
  await focus(cam,'tally');await cam.fill('.rc-camera63','Camera 2');
  await cam.press('.rc-camera63','Tab');
  await desk.evaluate(()=>{window.publish=()=>TSAVChannels.publishTally('r','Camera 1','Camera 2');publish();
    window.publishTimer=setInterval(publish,1000)});
  await wait(cam,'.rc-onair63','PREVIEW');
  await cam.click('.rc-hardware summary');
  await cam.locator('.rc-padkeys button').last().click();
  await cam.selectOption('.rc-command','tally');
  await wait(cam,'.rc-padkeys button:last-child','PREVIEW');
  await cam.click('.rc-hardware summary');await cam.click('.rc-program63 summary');
  await capture(cam,'Tally');
  const popup=cam.waitForEvent('popup');await cam.click('.rc-pack');
  const bp=await popup;await wait(bp,'#bp-tally','PREVIEW');
  await desk.evaluate(()=>{clearInterval(publishTimer)});
  await focus(desk,'tally');await desk.selectOption('.rc-type63','manual');
  await desk.fill('.rc-program-label','Camera 2');await desk.fill('.rc-preview-label','Camera 1');
  await desk.click('.rc-send63');await wait(bp,'#bp-tally','PROGRAM');
  await bp.click('#bp-dock');await cam.waitForSelector('#rc-panel');
  await desk.selectOption('.rc-type63','off');
  await wait(cam,'.rc-onair63','No tally');
  console.log('Passed automatic, manual and lost tally on camera, beltpack and virtual USB key.');
  await monitor.click('.rc-direct');await monitor.selectOption('.rc-contact',{label:'Show caller · admin · Online'});
  await monitor.fill('.rc-dm-text','Check the return before doors');await monitor.click('.rc-dm-send');
  await monitor.click('.rc-invite');await wait(desk,'.rc-call-state','Incoming');
  await monitor.click('.rc-end');await desk.waitForSelector('.rc-whisper',{state:'hidden'});
  await focus(desk,'activity');await wait(desk,'.rc-inbox63','Missed');
  await desk.click('.rc-tally63 summary');
  await enable(cam);await cam.click('.rc-live');await wait(desk,'.rc-active63','Camera 2');
  await desk.click('.rc-active63');await capture(desk,'Activity');
  await desk.click('.rc-inbox63 button:text("Call back")');await wait(monitor,'.rc-call-state','Incoming');
  await monitor.click('.rc-decline');await desk.waitForSelector('.rc-whisper',{state:'hidden'});
  await desk.click('.rc-crew');
  await desk.click('.rc-listen');await wait(desk,'.rc-listen','Leave voice');
  await focus(desk,'matrix');await desk.waitForSelector('.rc-table63 button');
  await desk.locator('.rc-table63 button[aria-label^="Stage manager"][aria-label$="Warehouse"]').click();
  await capture(desk,'Matrix');await desk.click('.rc-commit63');
  await wait(desk,'.rc-note','Crew preset applied');
  const permissions=await request('intercom',{show:'r'});
  assert.equal(permissions.accounts.find(a=>a.name==='Stage manager').channels.includes('Warehouse'),false);
  await desk.click('.rc-manage');
  console.log('Passed activity, missed-call callback, direct message, and matrix access edit.');
  await desk.evaluate(()=>{window.delayProbe=true});
  await desk.click('.rc-activity63 summary');await desk.click('.rc-setup summary');await desk.click('.rc-health summary');
  await wait(desk,'.rc-quality63','Constrained');
  assert.equal(await desk.evaluate(()=>TSAVChannels.syncInterval(1000)),2000);
  await capture(desk,'Recovery');
  await desk.click('[data-listen="Video"]');await enable(desk);await desk.click('.rc-live');
  await wait(desk,'.rc-live','Mute mic');await desk.evaluate(()=>socket.close());
  await wait(desk,'.rc-state','Offline');await wait(desk,'.rc-state','Connected');
  await wait(desk,'.rc-listen','Leave voice');
  assert.equal(await desk.innerText('.rc-mic'),'Enable mic');
  assert.equal(await desk.isDisabled('.rc-live'),true);
  assert.equal(await desk.isChecked('[data-listen="Video"]'),true);
  await desk.click('.rc-listen');
  assert.equal(await desk.evaluate(()=>TSAVChannels.syncInterval(1000)),1000);
  assert.deepEqual(errors,[]);
  console.log('Passed simulated high-latency adaptation and automatic receive-only recovery.');
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
  const host=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(browser,host)}
  finally{await browser.close();host.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
