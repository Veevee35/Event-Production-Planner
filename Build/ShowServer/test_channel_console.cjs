// Real isolated loopback server with synthetic audio, a test HID device,
// and Chromium. No hardware access or changes to an existing booking.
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
  const tech=await request('grant',{show:'r',name:'Video lead',role:'technician',days:1});
  await request('publish',{show:'r',tag,audience:'field',details:{version:1,id:'r',show:show.name,venue:'Hall',warehouse:'Shop',
    tasks:[],events:[],cables:[],trips:[],units:[]}});
  const errors=[];
  const wait=(p,s,t)=>p.waitForFunction(([s,t])=>document.querySelector(s)?.textContent.includes(t),[s,t]);
  const open=async(session,width)=>{
    const p=await browser.newPage({viewport:{width,height:1030}});
    p.setDefaultTimeout(7000);
    p.on('pageerror',e=>{console.error(e);errors.push(e.message)});
    await p.addInitScript(()=>{
      const hid=new EventTarget(),device=window.device=new EventTarget();
      Object.defineProperty(navigator,'hid',{value:hid});
      hid.requestDevice=async({filters})=>filters.some(v=>v.productId===0x80&&v.vendorId===0x0fd9)?[device]:[];
      device.open=async()=>device.opened=true;
      device.close=async()=>device.opened=false;
      device.sendFeatureReport=async()=>{};
      window.pages=[];window.images={};
      device.sendReport=async(id,data)=>{
        if(id!==2||data.length!==1023||data[0]!==7)throw Error('Bad report');
        const index=data[1],len=data[3]+256*data[4],page=data[5]+256*data[6];
        if(page===0)images[index]=[];
        if(images[index].length!==1016*page)throw Error('Bad JPEG order');
        images[index].push(...data.slice(7,7+len));
        if(data[2]){
          if(images[index][0]!==255||images[index][1]!==216||images[index].at(-1)!==217)throw Error('Bad JPEG');
          pages.push(index);
        }
      };
      window.pressKeys=(...buttons)=>{
        const bytes=new Uint8Array(18);bytes[1]=15;
        buttons.forEach(i=>bytes[i+3]=1);
        device.dispatchEvent(Object.assign(new Event('inputreport'),{reportId:1,data:new DataView(bytes.buffer)}));
      };
      window.incoming=window.outgoing=0;
      window.WebSocket=class extends WebSocket {
        constructor(...args){
          super(...args);
          this.addEventListener('message',event=>{
            if(event.data instanceof ArrayBuffer)incoming++;
            else{
              const body=JSON.parse(event.data);
              if(body.type==='roster')window.roster=body.members;
            }
          });
        }
        send(data){if(typeof data!=='string')outgoing++;super.send(data)}
      };
    });
    await p.goto(origin);
    if(session){
      await p.evaluate(([session,show])=>window.TSAVChannels.set(session,show),[session,show]);
    }else{
      await p.fill('#key',tech.key);
      await p.click('#login button');
    }
    await p.click('.rc-launch');
    await p.click('.rc-join');
    await wait(p,'.rc-state','Connected');
    return p;
  };
  const desk=await open({user:(await request('login')).user,key},1120);
  const field=await open(null,350);
  const capture=async(name)=>{
    if(process.env.RADIO_CONSOLE_IMAGES){
      await desk.locator('#rc-panel').evaluate(el=>el.scrollTop=0);
      await desk.locator('#rc-panel').screenshot({path:path.join(process.env.RADIO_CONSOLE_IMAGES,name+'.png')});
    }
  };
  await desk.waitForFunction(()=>window.roster?.length===2);
  await desk.click('.rc-direct');
  await desk.waitForSelector('.rc-beacon:enabled');
  await field.click('.rc-collapse');
  await desk.click('.rc-beacon');
  await wait(field,'.rc-lamp','Show caller');
  await field.click('.rc-lamp button');
  await wait(desk,'.rc-signal-note','Acknowledged');
  await field.click('.rc-launch');
  await desk.click('.rc-crew');
  await desk.click('.rc-health summary');
  await desk.click('.rc-roll');
  await wait(field,'.rc-lamp','Line check');
  await field.getByRole('button',{name:'I hear you',exact:true}).click();
  await wait(desk,'.rc-replies','Hearing');
  await wait(desk,'.rc-rtt','ms');
  for(const p of [desk,field]){
    await p.click('.rc-listen');
    await p.click('.rc-mic');
    await wait(p,'.rc-mic','Disable mic');
  }
  await desk.click('.rc-loop');
  await wait(desk,'.rc-db','dBFS');
  assert.equal(await desk.isDisabled('.rc-ptt'),true);
  assert.deepEqual(await desk.evaluate(()=>[incoming,outgoing]),[0,0]);
  await desk.click('.rc-loop');
  await field.click('.rc-live');
  await desk.waitForFunction(()=>incoming>20);
  await wait(desk,'.rc-jitter','ms');
  await wait(desk,'.rc-loss','0.00%');
  await desk.click('.rc-live');
  await wait(desk,'.rc-db','dBFS');
  await capture('ConsoleCheck62');
  await field.click('.rc-live');
  await desk.click('.rc-live');
  await desk.click('.rc-health summary');
  console.log('Passed call light, line check, isolated loopback, live meter, relay drop counts and jitter.');
  await desk.click('.rc-mypreset summary');
  await desk.check('[data-talk="Video"]');
  await desk.check('[data-listen="Lighting"]');
  await desk.evaluate(()=>{
    const gain=document.querySelector('[data-gain="Lighting"]');
    gain.value=55;gain.dispatchEvent(new Event('input'));
  });
  await desk.fill('.rc-mypreset input','Rehearsal');
  await desk.click('.rc-mypreset .rc-store');
  await desk.click('.rc-talk-all');
  await desk.click('.rc-listen-all');
  await desk.click('.rc-live');
  await wait(desk,'.rc-stop','Mute mic');
  await desk.click('.rc-mypreset .rc-recall');
  await capture('ConsolePresets62');
  await desk.click('.rc-mypreset .rc-apply');
  assert.equal(await desk.getAttribute('.rc-live','aria-pressed'),'false');
  assert.equal(await desk.locator('[data-talk]:checked').count(),2);
  assert.equal(await desk.locator('[data-listen]:checked').count(),2);
  assert.equal(await desk.inputValue('[data-gain="Lighting"]'),'55');
  await desk.click('.rc-mypreset summary');
  await desk.click('.rc-manage');
  await wait(desk,'.rc-note','of 32');
  await desk.click('.rc-planpreset summary');
  await desk.fill('.rc-planpreset input','Doors');
  await desk.click('.rc-planpreset .rc-store');
  await desk.selectOption('.rc-account',tech.id);
  await desk.check('.rc-authorize');
  await desk.click('.rc-save');
  await wait(desk,'.rc-note','Assignment saved.');
  await desk.click('.rc-planpreset .rc-recall');
  await wait(desk,'.rc-planpreset [role=status]','Video lead');
  await desk.click('.rc-planpreset .rc-apply');
  await wait(desk,'.rc-note','Crew preset applied.');
  assert.equal((await request('intercom',{show:'r'})).accounts.find(a=>a.id===tech.id).priority,false);
  await desk.click('.rc-manage');
  console.log('Passed personal mixer and booking-wide permission recall.');
  await desk.click('.rc-hardware summary');
  await desk.locator('.rc-padkeys button').nth(9).click();
  await desk.selectOption('.rc-command','listen:Video');
  await desk.locator('.rc-padkeys button').nth(10).click();
  await desk.selectOption('.rc-command','talk:Lighting');
  await desk.check('.rc-keys');
  await capture('ConsoleKeys62');
  await desk.click('.rc-pair');
  await desk.waitForFunction(()=>new Set(pages).size===15);
  await desk.evaluate(()=>pressKeys(0));
  await desk.waitForFunction(()=>pages.length>15&&document.querySelector('.rc-stop').hidden===false);
  await field.waitForFunction(()=>incoming>=10);
  await desk.evaluate(()=>pressKeys());
  await desk.waitForSelector('.rc-stop',{state:'hidden'});
  await desk.evaluate(()=>{pressKeys(9);pressKeys();pressKeys(10);pressKeys()});
  assert.ok(await desk.isChecked('[data-listen="Video"]'));
  assert.ok(await desk.isChecked('[data-talk="Lighting"]'));
  await desk.focus('.rc-ptt');
  await desk.keyboard.down('Control');
  await desk.keyboard.down('Alt');
  await desk.keyboard.down('Shift');
  await desk.keyboard.down('Digit2');
  await wait(desk,'.rc-priority','Priority live');
  for(const c of ['Digit2','Shift','Alt','Control'])await desk.keyboard.up(c);
  await desk.waitForSelector('.rc-stop',{state:'hidden'});
  await desk.evaluate(()=>pressKeys(8));
  await desk.waitForSelector('.rc-stop');
  await desk.evaluate(()=>navigator.hid.dispatchEvent(Object.assign(new Event('disconnect'),{device})));
  await desk.waitForSelector('.rc-stop',{state:'hidden'});
  await desk.click('.rc-hardware summary');
  console.log('Passed simulated 15-key HID input, JPEG feedback, shortcut priority, assignments and USB loss.');
  await desk.click('.rc-listen');
  await desk.click('.rc-bridge summary');
  await desk.check('.rc-linked');
  assert.equal(await desk.isDisabled('.rc-listen'),true);
  await desk.click('.rc-discover');
  await desk.waitForFunction(()=>document.querySelector('.rc-in').options.length>1);
  await desk.selectOption('.rc-in',{index:1});
  await desk.selectOption('.rc-out',{index:1});
  await capture('ConsoleBridge62');
  await desk.click('.rc-listen');
  await wait(desk,'.rc-listen','Leave voice');
  await desk.click('.rc-direct');
  assert.ok(await desk.isDisabled('.rc-invite'));
  await desk.click('.rc-crew');
  await desk.evaluate(()=>navigator.mediaDevices.dispatchEvent(new Event('devicechange')));
  await wait(desk,'.rc-listen','Join voice');
  await wait(desk,'.rc-error','Bridge disconnected');
  assert.equal(await field.evaluate(()=>document.querySelector('#rc-panel').scrollWidth>document.querySelector('#rc-panel').clientWidth),false);
  assert.deepEqual(errors,[]);
  console.log('Passed simulated bridge endpoint checks, Whisper exclusion, device loss and narrow crew panel.');
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
  const host=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(browser,host)}
  finally{await browser.close();host.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
