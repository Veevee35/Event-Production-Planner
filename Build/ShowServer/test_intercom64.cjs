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
  const show={id:'r',name:'Midwest Summit · Main ballroom',items:[],events:[]};
  const {tag}=await request('seed',{tag:'0',db:{shows:[show],stock:[]}});
  const grant=(name,role='technician')=>request('grant',{show:'r',name,role,days:1});
  const tech=await grant('Morgan Reed'),house=await grant('Riley Chen','planner'),video=await grant('Jo Ellis');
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
  const capture=async(p,name,selector)=>{
    if(!process.env.INTERCOM_IMAGES)return;
    const prior=p.viewportSize();
    await p.setViewportSize({...prior,height:1800});
    await p.locator('#rc-panel').evaluate(el=>el.scrollTop=0);
    const target=p.locator(selector),outer=p.locator('#crew-radio');
    const {x,y,width}=await outer.boundingBox(),last=await target.boundingBox();
    const height=last.y+last.height+7-y;
    assert(height<=1800&&height>90);
    await p.screenshot({clip:{x,y,width,height},path:path.join(process.env.INTERCOM_IMAGES,name+'64.png')});
    await p.setViewportSize(prior);
  };
  const desk=await open({user:(await request('login')).user,key});
  const cam=await open(tech,450),monitor=await open(video,365);
  const login=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+house.key,'Content-Type':'application/json'},
    body:JSON.stringify({action:'login'})});
  const replacement=await open({key:house.key,user:(await login.json()).user});
  await desk.waitForFunction(()=>window.roster?.length===4);
  await desk.click('.rc-manage');
  await desk.selectOption('.rc-account',tech.id);
  await desk.click('.rc-assign64 summary');
  await desk.fill('.rc-role64','Camera 1');
  await desk.click('.rc-savepost64');await wait(desk,'.rc-result64','Post saved');
  await wait(cam,'.rc-post64','Camera 1');
  await desk.click('.rc-manage');
  await desk.click('.rc-direct');
  await desk.selectOption('.rc-position64',tech.id);
  assert.equal(await desk.inputValue('.rc-contact'),tech.id);
  await desk.fill('.rc-dm-text','Camera 1, confirm your opening shot.');
  await desk.click('.rc-dm-send');
  await wait(desk,'.rc-dm-log','opening shot');
  await capture(desk,'Roles','.rc-compose');
  await desk.click('.rc-invite');await cam.click('.rc-accept');
  await wait(cam,'.rc-call-state','Active');
  await desk.click('.rc-end');
  await desk.waitForSelector('.rc-whisper',{state:'hidden'});
  await cam.waitForSelector('.rc-whisper',{state:'hidden'});
  console.log('Passed role assignment, direct text and Whisper to a named post.');
  await desk.click('.rc-huddle64 summary');
  for(const id of [tech.id,video.id])await desk.check('.rc-candidates64 input[value="'+id+'"]');
  await desk.click('.rc-groupcall64');
  await wait(cam,'.rc-call-state','Group invitation');
  await wait(monitor,'.rc-call-state','Group invitation');
  await cam.click('.rc-accept');
  await monitor.click('.rc-accept');
  await wait(desk,'.rc-call-state','Private group');
  await desk.waitForFunction(()=>!document.querySelector('.rc-call-state').textContent.includes('Invited'));
  await desk.fill('.rc-groupinput64','Camera 1 and video, stay wide through the entrance.');
  await desk.click('.rc-groupform64 button');
  for(const p of [desk,cam,monitor]){
    await wait(p,'.rc-grouplog64','entrance');
    await p.click('.rc-whisper-mic');await wait(p,'.rc-call-state','Mic live');
  }
  for(const p of [desk,cam,monitor])await p.waitForFunction(()=>Object.values(framesById).filter(n=>n>4).length===2);
  assert.deepEqual(await replacement.evaluate(()=>framesById),{});
  assert.equal(await replacement.textContent('.rc-grouplog64'),'');
  await capture(desk,'Huddle','.rc-huddle64');
  await desk.click('.rc-end');
  for(const p of [desk,cam,monitor]){
    await p.waitForSelector('.rc-whisper',{state:'hidden'});
    assert.equal(await p.textContent('.rc-grouplog64'),'');
    await p.click('.rc-crew');
    await p.click('.rc-listen');
    await wait(p,'.rc-listen','Leave voice');
  }
  console.log('Passed opt-in temporary voice and text, three simultaneous microphones and isolated observer.');
  await desk.click('.rc-console64 summary');
  await desk.click('.rc-mic64');await wait(desk,'.rc-mic64','Disable mic');
  await desk.click('[aria-label="Select talk Video"]');
  await desk.click('[aria-label="Select talk Stage"]');
  await desk.click('[aria-label="Console listen Video"]');
  await desk.locator('[aria-label="Console volume Video"]').fill('70');
  await desk.fill('.rc-groupname64','Camera team');
  await desk.click('.rc-savegroup64');
  await desk.click('.rc-none64');
  await desk.click('.rc-chip64 button:first-child');
  await wait(desk,'.rc-selection64','Production, Video, Stage');
  await desk.click('.rc-live64');
  await wait(desk,'.rc-selection64','On air');
  await replacement.waitForFunction(()=>Object.values(framesById).some(n=>n>5));
  await capture(desk,'Director','.rc-console64');
  assert.equal(await desk.evaluate(()=>TSAVChannels.muteMic('wrong')),false);
  assert.equal(await desk.evaluate(()=>TSAVChannels.muteMic('r')),true);
  assert.equal(await desk.evaluate(()=>TSAVChannels.muteMic('r')),false);
  await desk.click('.rc-console64 summary');
  console.log('Passed director console, simultaneous destinations, monitor gain, saved selection and scoped hardware mute.');
  await desk.fill('.rc-text','Hold walk-in until the stage manager confirms the lectern is clear.');
  await desk.click('.rc-send');
  await desk.click('.rc-pinbar64 button:last-child');
  for(const p of [cam,desk,monitor]){
    await wait(p,'.rc-notices64','lectern');
    await p.click('.rc-notices64 .rc-positive64');
  }
  await wait(desk,'.rc-notices64','3 acknowledged');
  await desk.click('.rc-notices64 summary');
  await capture(desk,'Pins','.rc-pins64');
  await desk.click('.rc-pins64>summary');
  console.log('Passed pinning, remote delivery and explicit acknowledgment by distinct accounts.');
  await cam.click('.rc-handoff64 summary');
  await cam.check('input[data-listen="Video"]');
  await cam.check('input[data-talk="Video"]');
  await cam.fill('.rc-duties64','Cover the lectern from stage left. Confirm the walk-on with Video before cue 14.');
  await cam.click('.rc-share64');await wait(cam,'.rc-shiftmsg64','Shared');
  await desk.click('.rc-manage');
  await desk.selectOption('.rc-account',tech.id);
  await wait(desk,'.rc-summary64','cue 14');
  await desk.selectOption('.rc-relief64',house.id);
  await desk.check('.rc-review64');
  await capture(desk,'Handoff','.rc-assign64');
  await desk.click('.rc-transfer64');await wait(desk,'.rc-result64','Operator changed');
  await wait(cam,'.rc-state','No channels assigned');
  await wait(replacement,'.rc-incoming64','cue 14');
  await replacement.click('.rc-incoming64 .rc-positive64');
  await wait(replacement,'.rc-shiftmsg64','Mix applied');
  assert.equal(await replacement.isChecked('input[data-talk="Video"]'),true);
  assert.equal(await replacement.isChecked('input[data-listen="Video"]'),true);
  assert.equal(await replacement.evaluate(()=>TSAVChannels.snapshot('r').live),false);
  await desk.click('.rc-manage');
  await desk.click('.rc-direct');
  await desk.selectOption('.rc-position64',house.id);
  assert.equal(await desk.inputValue('.rc-contact'),house.id);
  assert.equal(await desk.textContent('.rc-dm-log'),'');
  console.log('Passed shift handoff, current role resolution, microphone off and private message separation.');
  assert.deepEqual(errors,[]);
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
  const host=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(browser,host)}
  finally{await browser.close();host.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
