// Run with Node 22+, Playwright Chromium and Python 3.10+. Uses a disposable
// loopback database and synthetic browser audio. Never requests a real mic.
'use strict';
const {spawn}=require('node:child_process'),{once}=require('node:events');
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const path=require('node:path');
const http=require('node:http'),fs=require('node:fs');
const script=`
import server,tempfile,threading
from pathlib import Path
with tempfile.TemporaryDirectory() as td:
    with server.ProductionServer(("127.0.0.1",0),server.Handler) as srv:
        srv.database=Path(td)/"channels.db"
        print(srv.server_port,server.init(srv.database,"Desk"),flush=True)
        thread=threading.Thread(target=srv.serve_forever)
        thread.start()
        try: input()
        finally:
            srv.shutdown()
            thread.join()
`;
const waitText=(page,selector,value)=>page.waitForFunction(([sel,v])=>document.querySelector(sel)?.textContent.includes(v),[selector,value]);
const waitRoute=(page,listen,talk)=>page.waitForFunction(([listen,talk])=>{
  const same=(a,b)=>a&&a.length===b.length&&b.every(name=>a.includes(name));
  return same(window.route?.listen,listen)&&same(window.route?.talk,talk);
},[listen,talk]);
const waitChannel=(page,name)=>page.waitForFunction(name=>window.chat===name,name);
const waitCall=(page,state)=>page.waitForFunction(state=>window.call?.state===state,state);
const waitMicOff=page=>page.waitForFunction(()=>!window.testInput||!testInput.enabled||testInput.readyState==='ended');
const frames=page=>page.evaluate(()=>framesIn);
// Instrument the test browsers at the socket and audio output. This captures
// counts and signal levels only, with no access to the operator's devices.
async function probe(page){
  await page.addInitScript(()=>{
    window.framesIn=window.peak=window.compressed=window.opusBytes=0;
    window.totals={};
    window.sentCrew=window.sentPrivate=window.directCount=window.inviteCount=0;
    const open=navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
    navigator.mediaDevices.getUserMedia=async options=>{
      const stream=await open(options);
      window.testInput=stream.getAudioTracks()[0];
      return stream;
    };
    window.WebSocket=class extends WebSocket {
      send(data){
        if(data.byteLength===640)sentCrew++;
        const encoded=data.byteLength>=5&&data.byteLength<=504;
        if(encoded&&!new DataView(data.buffer,data.byteOffset).getUint32(0,true))sentCrew++;
        else if(data.byteLength===644||encoded){
          const view=ArrayBuffer.isView(data)?new DataView(data.buffer,data.byteOffset):new DataView(data);
          const tag=view.getUint32(0,true);
          if(tag!==window.quick?.call&&(window.call?.state!=='active'||tag!==call.call))throw Error('Stale private capture');
          sentPrivate++;
        }
        return super.send(data);
      }
      constructor(...args){
        super(...args);
        window.radioSocket=this;
        window.route=window.call=window.thread=null;
        window.quick=window.quickIn=null;
        this.addEventListener('message',e=>{
          if(e.data instanceof ArrayBuffer){
            if(e.data.byteLength>=5&&e.data.byteLength<=504){compressed++;opusBytes+=e.data.byteLength}
            else if(e.data.byteLength!==644)throw Error('Malformed relay frame');
            const stream=new DataView(e.data).getUint32(0,true);
            totals[stream]=(totals[stream]||0)+1;
            framesIn++;
            return;
          }
          const msg=JSON.parse(e.data);
          if(msg.type==='roster')window.members=msg.members;
          if(msg.type==='thread')window.thread=msg.peer;
          if(msg.type==='direct')directCount++;
          if(msg.type==='quickWhisper'){
            if(msg.mode==='talk')window.quick=msg;
            if(msg.mode==='listen')window.quickIn=msg;
            if(msg.mode==='end'){
              if(window.quick?.call===msg.call)window.quick=null;
              if(window.quickIn?.call===msg.call)window.quickIn=null;
            }
          }
          if(msg.type==='whisper'){
            window.call=msg;
            if(msg.state==='incoming')inviteCount++;
          }
          if(msg.type==='routed'||msg.type==='catalog')window.route=msg;
          if(['history','catalog','ready'].includes(msg.type))window.chat=msg.channel;
        });
      }
    };
    const connect=AudioNode.prototype.connect;
    AudioNode.prototype.connect=function(dest,...args){
      if(dest===this.context.destination){
        const meter=this.context.createAnalyser(),data=new Float32Array(meter.fftSize);
        connect.call(this,meter);
        setInterval(()=>{meter.getFloatTimeDomainData(data);peak=Math.max(peak,...data)},20);
      }
      return connect.call(this,dest,...args);
    };
  });
}
async function run(host,browser){
  const [first]=await once(host.stdout,'data');
  const [port,key]=String(first).trim().split(' '),origin='http://127.0.0.1:'+port;
  const api=async(action,payload={})=>{
    const r=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},
      body:JSON.stringify({action,...payload})});
    const result=await r.json();assert.equal(r.status,200,result.error);
    return result;
  };
  const show={id:'one',name:'Rehearsal',items:[],events:[]};
  const {tag}=await api('seed',{tag:'0',db:{shows:[show],stock:[]}});
  const grant=(name,role)=>api('grant',{show:show.id,name,role,days:1});
  const a=await grant('Technician','technician'),b=await grant('Warehouse','warehouse'),c=await grant('Stage hand','technician');
  await api('publish',{show:show.id,tag,audience:'field',details:{version:1,id:show.id,
    show:show.name,venue:'Hall',warehouse:'Shop',tasks:[],events:[],cables:[],trips:[],units:[]}});
  const errors=[];
  async function join(account,width){
    const page=await browser.newPage({viewport:{width,height:770}});
    page.setDefaultTimeout(8000);
    page.on('pageerror',err=>errors.push(err.message));
    await probe(page);
    try{
      await page.goto(origin);
      await page.fill('#key',account.key);
      await page.click('#login button');
      await page.click('.rc-launch');
      await page.click('.rc-join');
      await waitText(page,'.rc-state','Connected');
    }catch(err){
      console.error(await page.locator('body').innerText(),errors);
      throw err;
    }
    return page;
  }
  // Exercise the same entry point as Crew, before opening radio or connecting a microphone.
  const operator=await grant('Floating operator','technician');
  const desk=await browser.newPage();
  desk.setDefaultTimeout(8000);
  desk.on('pageerror',err=>errors.push(err.message));
  await probe(desk);
  await desk.goto(origin);
  await desk.fill('#key',operator.key);
  await desk.click('#login button');
  await desk.waitForSelector('.rc-launch');
  const floating=desk.waitForEvent('popup');
  assert.equal(await desk.evaluate(()=>{
    window.packChanges=[];
    window.addEventListener('tsavpackchange',()=>packChanges.push(TSAVChannels.isPopped()));
    return TSAVChannels.popout();
  }),true);
  const pack=await floating;
  await waitText(pack,'#bp-state','Mic off');
  await waitRoute(desk,['Production'],[]);
  assert.equal(await desk.evaluate(()=>!!window.testInput),false);
  await pack.click('#bp-chat');
  await desk.waitForSelector('.rc-text');
  assert.deepEqual(await desk.evaluate(()=>packChanges),[true,false]);
  await desk.click('.rc-join');
  await desk.evaluate(()=>TSAVChannels.showPanel());
  await waitText(desk,'.rc-state','Connected');
  await desk.evaluate(()=>{window.open=()=>null});
  await assert.rejects(desk.evaluate(()=>TSAVChannels.popout()),/Allow pop-ups/);
  assert.equal(await desk.evaluate(()=>TSAVChannels.isPopped()),false);
  assert.equal(await desk.evaluate(()=>!!window.testInput),false);
  await desk.close();
  console.log('Passed floating comms from disconnected radio, listen-only startup, return to chat and reconnect.');
  const lead=await join(a,1100),crew=await join(b,360);
  await lead.waitForFunction(()=>window.members?.length===2);
  assert.equal(await crew.isVisible('.rc-manage'),false);
  await lead.fill('.rc-text','<b>Clear stage</b>');
  await lead.click('.rc-send');
  await waitText(crew,'.rc-log','<b>Clear stage</b>');
  assert.equal(await crew.locator('.rc-log b').count(),0);
  await crew.fill('.rc-text','Keep this draft');
  await crew.selectOption('.rc-channel','Audio');
  await waitChannel(crew,'Audio');
  assert.equal(await crew.inputValue('.rc-text'),'');
  assert.equal(await crew.innerText('.rc-log'),'');
  await crew.selectOption('.rc-channel','Production');
  await waitChannel(crew,'Production');
  assert.equal(await crew.inputValue('.rc-text'),'Keep this draft');
  await Promise.all([crew.click('.rc-listen'),lead.click('.rc-listen')]);
  await Promise.all([lead,crew].map(p=>waitRoute(p,['Production'],[])));
  await lead.click('.rc-mic');
  await waitText(lead,'.rc-mic','Disable mic');
  assert.equal(await crew.evaluate(()=>framesIn),0);
  const button=await lead.locator('.rc-ptt').boundingBox();
  await lead.mouse.move(button.x+5,button.y+5);await lead.mouse.down();
  await waitRoute(lead,['Production'],['Production']);
  await crew.waitForFunction(()=>framesIn>=40&&peak>.001);
  await lead.mouse.up();
  await waitRoute(lead,['Production'],[]);
  await crew.waitForFunction(()=>members.every(m=>!m.talk.length));
  const [frames,peak]=await crew.evaluate(()=>[framesIn,window.peak]);
  const [count,bytes]=await crew.evaluate(()=>[compressed,opusBytes]);
  assert.ok(count>=35&&bytes<count*180,'Expected transport compression');
  console.log('Synthetic microphone to receiver:',count,'Opus frames,',Math.round(bytes/count),'mean bytes including stream ID, decoded peak',peak);
  await lead.waitForTimeout(200);
  assert.equal(await crew.evaluate(()=>framesIn),frames);
  assert.equal(await crew.evaluate(()=>document.querySelector('#rc-panel').scrollWidth>document.querySelector('#rc-panel').clientWidth),false);
  await lead.focus('.rc-ptt');
  await lead.keyboard.down('Space');
  await waitRoute(lead,['Production'],['Production']);
  await lead.evaluate(()=>window.dispatchEvent(new Event('blur')));
  await lead.keyboard.up('Space');
  await waitRoute(lead,['Production'],[]);
  await packChecks(lead,crew,a,api);
  // Count only streams for the group isolation check below, excluding the closed Whisper.
  await crew.evaluate(()=>{window.totals={}});
  const stage=await join(c,720);
  await stage.click('.rc-listen');
  await stage.click('.rc-mic');
  await waitText(stage,'.rc-mic','Disable mic');
  // Two independent talk groups. The director bridges both while the
  // individual departments only hear their own caller and the director.
  const both=['Production','Audio'];
  await lead.check('[data-listen="Audio"]');
  await lead.check('[data-talk="Audio"]');
  await stage.click('.rc-listen-none');
  await stage.check('[data-listen="Audio"]');
  await stage.click('.rc-talk-none');
  await stage.check('[data-talk="Audio"]');
  await waitRoute(stage,['Audio'],[]);
  await crew.click('.rc-mic');
  await waitText(crew,'.rc-mic','Disable mic');
  await Promise.all([stage,crew,lead].map(p=>p.click('.rc-live')));
  await Promise.all([waitRoute(lead,both,both),waitRoute(crew,['Production'],['Production']),waitRoute(stage,['Audio'],['Audio'])]);
  await lead.waitForFunction(()=>Object.values(totals).filter(n=>n>=25).length===2&&peak>.001);
  await stage.waitForFunction(()=>framesIn>=25&&peak>.001);
  for(const page of [stage,crew])assert.equal(await page.evaluate(()=>Object.keys(totals).length),1);
  const received=await lead.evaluate(()=>framesIn);
  await lead.selectOption('.rc-channel','Video');
  await waitChannel(lead,'Video');
  await lead.waitForFunction(n=>framesIn>=n+15,received);
  await waitRoute(lead,both,both);
  await quickChecks(lead,crew,stage,both);
  if(process.env.RADIO_SCREENSHOT)await crew.screenshot({path:process.env.RADIO_SCREENSHOT});
  await lead.selectOption('.rc-channel','Production');
  await waitChannel(lead,'Production');
  await lead.click('.rc-collapse');
  await lead.click('.rc-silence');
  await waitRoute(lead,both,[]);
  assert.equal(await lead.evaluate(()=>testInput.enabled),false);
  await lead.click('.rc-launch');
  await lead.click('.rc-listen-all');
  await lead.click('.rc-talk-all');
  await lead.click('.rc-live');
  const all=['Production','Audio','Lighting','Video','Stage','Warehouse'];
  await waitRoute(lead,all,all);
  // Switching destinations with a hot mic must never require changing the
  // monitoring mix. Sound mute controls the return path only.
  await lead.uncheck('[data-talk="Video"]');
  const subset=all.filter(c=>c!=='Video');
  await waitRoute(lead,all,subset);
  await lead.click('.rc-mute');
  await waitRoute(lead,[],subset);
  const baseline=await stage.evaluate(()=>framesIn);
  await stage.waitForFunction(n=>framesIn>=n+5,baseline);
  await lead.click('.rc-mute');
  await waitRoute(lead,all,subset);
  await lead.evaluate(()=>{
    Object.defineProperty(document,'hidden',{value:true,configurable:true});
    document.dispatchEvent(new Event('visibilitychange'));
    delete document.hidden;
  });
  await waitRoute(lead,all,[]);
  assert.equal(await lead.evaluate(()=>testInput.enabled),false);
  await crew.click('.rc-live');
  await stage.click('.rc-live');
  await waitRoute(crew,['Production'],[]);
  await waitRoute(stage,['Audio'],[]);
  await stage.close();
  await crew.click('.rc-mic');
  await waitText(crew,'.rc-mic','Enable mic');
  console.log('Passed three-way duplex, separate routing, all-call, text independence, minimized mute and hidden-page mic safety.');
  await lead.fill('.rc-text','A draft');
  await lead.evaluate(()=>radioSocket.close());
  await waitText(lead,'.rc-state','Offline');
  await waitText(lead,'.rc-state','Connected');
  assert.equal(await lead.inputValue('.rc-text'),'A draft');
  await waitText(lead,'.rc-listen','Leave voice');
  await waitRoute(lead,all,[]);
  assert.equal(await lead.innerText('.rc-mic'),'Enable mic');
  assert.equal(await lead.isDisabled('.rc-live'),true);
  const other=await join(a,660);
  await waitText(lead,'.rc-state','another device');
  await lead.waitForTimeout(1700);
  assert.equal(await lead.innerText('.rc-join'),'Join');
  await other.click('.rc-listen');
  await other.click('.rc-mic');
  await waitText(other,'.rc-mic','Disable mic');
  await other.click('.rc-live');
  await waitRoute(other,['Production'],['Production']);
  await api('revoke',{id:a.id});
  await waitText(other,'.rc-state','Access ended');
  assert.equal(await other.isVisible('.rc-stop'),false);
  assert.equal(await other.evaluate(()=>testInput.readyState),'ended');
  await desktop(browser,origin,key,crew,errors,b,api);
  await crew.click('.rc-collapse');
  await crew.click('#exit');
  assert.equal(await crew.locator('#crew-radio').count(),0);
  await directChecks(join,grant,api);
  assert.deepEqual(errors,[]);
  console.log('Passed channel chat, switching, voice, release, reconnect, draft, replacement, revocation and sign-out checks.');
}
async function packChecks(page,crew,account,api){
  assert.equal(await page.isVisible('.rc-priority'),false);
  const config=await api('intercom',{show:'one'});
  await api('intercom',{show:'one',op:'assign',version:config.version,id:account.id,channels:null,priority:true});
  await page.waitForSelector('.rc-priority');
  await page.click('.rc-mix summary');
  await page.click('[data-solo="Production"]');
  assert.equal(await page.getAttribute('[data-solo="Production"]','aria-pressed'),'true');
  await page.click('[data-solo="Production"]');
  await page.click('[data-mute="Video"]');
  await page.focus('[data-pan="Stage"]');await page.keyboard.press('Home');
  await page.focus('[data-gain="Stage"]');await page.keyboard.press('End');
  assert.equal(await page.inputValue('[data-pan="Stage"]'),'-100');
  assert.equal(await page.inputValue('[data-gain="Stage"]'),'150');
  await page.click('.rc-mix summary');
  await page.click('.rc-setup summary');
  await page.selectOption('.rc-buffer','3');
  await waitText(page,'.rc-format','60 ms');
  await page.click('.rc-setup summary');
  const popup=page.waitForEvent('popup');
  await page.click('.rc-pack');
  const bp=await popup;
  await bp.waitForSelector('.bp-talk',{state:'visible'});
  await bp.click('#bp-mic');
  await waitText(bp,'#bp-mic','Enable mic');
  await bp.click('#bp-mic');
  await waitText(bp,'#bp-mic','Disable mic');
  const whisper=bp.getByRole('button',{name:'Whisper to Warehouse',exact:true});
  const sent=await page.evaluate(()=>sentCrew);
  await whisper.dblclick();
  await waitText(bp,'#bp-state','Latched');
  await crew.waitForFunction(()=>window.quickIn&&totals[quickIn.stream]>=5);
  assert.equal(await page.evaluate(()=>sentCrew),sent,'Private floating comms reached channel audio');
  await bp.evaluate(()=>window.dispatchEvent(new Event('blur')));
  await waitMicOff(page);
  await crew.waitForFunction(()=>!window.quickIn);
  await bp.click('#bp-mute');
  await waitText(bp,'#bp-mute','Unmute');
  await bp.click('#bp-mute');
  await waitText(bp,'#bp-mute','Mute sound');
  await bp.click('[aria-label="Listen Audio"]');
  await waitRoute(page,['Production','Audio'],[]);
  await bp.click('[aria-label="Talk Audio"]');
  await bp.focus('#bp-priority');
  await bp.keyboard.down('Space');
  await waitRoute(page,['Production','Audio'],['Production','Audio']);
  await crew.waitForFunction(()=>members.some(m=>m.priority));
  await waitText(bp,'#bp-state','PRIORITY');
  if(process.env.BELTPACK_SCREENSHOT)await bp.screenshot({path:process.env.BELTPACK_SCREENSHOT});
  await bp.keyboard.up('Space');
  await waitRoute(page,['Production','Audio'],[]);
  await bp.click('[aria-label="Listen Audio"]');
  await bp.click('[aria-label="Talk Audio"]');
  await bp.click('#bp-live');
  await waitRoute(page,['Production'],['Production']);
  await bp.close();
  await waitRoute(page,['Production'],[]);
  await waitMicOff(page);
  if(!await page.isVisible('.rc-voice'))await page.click('.rc-launch');
  console.log('Passed channel pan, volume, mute, solo, buffer, delegated priority and a real detached beltpack close with mic live.');
}
async function contact(page,id){
  if(!await page.isVisible('.rc-contact'))await page.click('.rc-direct');
  await page.waitForFunction(id=>Array.from(document.querySelectorAll('.rc-contact option')).some(x=>x.value===id),id);
  if(await page.inputValue('.rc-contact')!==id)await page.selectOption('.rc-contact',id);
  await page.waitForFunction(id=>window.thread===id&&!document.querySelector('.rc-dm-text').disabled,id);
}
async function dm(page,text){
  await page.fill('.rc-dm-text',text);
  await page.click('.rc-dm-send');
  await waitText(page,'.rc-dm-log',text);
}
async function quickChecks(lead,crew,stage,both){
  const key=lead.getByRole('button',{name:'Whisper to Warehouse',exact:true});
  await key.scrollIntoViewIfNeeded();
  const box=await key.boundingBox();
  await lead.mouse.move(box.x+10,box.y+10);await lead.mouse.down();
  await waitRoute(lead,both,[]);
  await crew.waitForFunction(()=>window.quickIn&&totals[quickIn.stream]>=5);
  const group=await lead.evaluate(()=>sentCrew),heard=await frames(lead);
  const observer=await frames(stage);
  await lead.waitForFunction(n=>framesIn>n+18,heard);
  assert.equal(await lead.evaluate(()=>sentCrew),group,'Whisper transmitted public audio');
  assert.equal(await frames(stage),observer,'Private audio reached the stage');
  assert.equal(await crew.evaluate(()=>inviteCount),0);
  await lead.mouse.up();
  await waitMicOff(lead);
  await crew.waitForFunction(()=>!window.quickIn);
  await lead.waitForTimeout(360);
  await key.dblclick();
  await waitText(lead,'.rc-guard63','Latched');
  await crew.waitForFunction(()=>window.quickIn&&totals[quickIn.stream]>=5);
  await key.click();
  await waitMicOff(lead);
  await crew.waitForFunction(()=>!window.quickIn);
  assert.equal(await lead.evaluate(()=>sentCrew),group);
  await key.press('Enter');
  await crew.waitForFunction(()=>window.quickIn&&totals[quickIn.stream]>=5);
  await crew.uncheck('.rc-receive-whispers');
  await key.waitFor({state:'hidden'});
  await waitMicOff(lead);
  await waitRoute(crew,['Production'],['Production']);
  await crew.check('.rc-receive-whispers');
  await key.waitFor();
  await lead.click('.rc-live');
  await waitRoute(lead,both,both);
  console.log('Passed hold, double-click latch, crew monitoring and Whisper isolation without a ring.');
}
async function invite(caller,callee){
  await caller.click('.rc-invite');
  await Promise.all([waitCall(caller,'outgoing'),waitCall(callee,'incoming')]);
  await waitText(callee,'.rc-call-state','Incoming');
}
async function accept(caller,callee){
  await callee.click('.rc-accept');
  await Promise.all([waitCall(caller,'active'),waitCall(callee,'active')]);
  for(const page of [caller,callee]){
    await waitText(page,'.rc-call-state','Active');
    await waitText(page,'.rc-whisper-mic','Enable mic');
  }
  assert.equal(await caller.evaluate(()=>call.call),await callee.evaluate(()=>call.call));
}
async function privateMic(page){
  await page.click('.rc-whisper-mic');
  await waitText(page,'.rc-whisper-mic','Mute mic');
}
async function crossedInvites(first,second){
  // Make both users click before either request arrives. Delay just the two
  // outgoing invite frames. The server still receives both over real sockets.
  const pair=[first,second];
  await Promise.all(pair.map(async page=>{
    await page.evaluate(()=>{
      const send=radioSocket.send.bind(radioSocket);
      radioSocket.send=data=>{
        if(typeof data==='string'&&JSON.parse(data).op==='invite'){
          radioSocket.send=send;
          window.releaseInvite=()=>send(data);
        }else send(data);
      };
    });
    await page.click('.rc-invite');
    await page.waitForFunction(()=>!!window.releaseInvite);
  }));
  await Promise.all(pair.map(p=>p.evaluate(()=>releaseInvite())));
  await Promise.all(pair.map(p=>p.waitForFunction(()=>['outgoing','incoming'].includes(window.call?.state))));
  const [outgoing,incoming]=await first.evaluate(()=>call.state==='outgoing')?pair:[second,first];
  await waitText(incoming,'.rc-call-state','Incoming');
  await accept(outgoing,incoming);
  await outgoing.click('.rc-end');
  await Promise.all(pair.map(p=>waitCall(p,'ended')));
}
async function directChecks(join,grant,api){
  const a=await grant('Director','technician'),b=await grant('A1','technician'),c=await grant('Monitor','warehouse');
  const [caller,observer]=await Promise.all([join(a,960),join(c,360)]);
  await observer.click('.rc-listen');
  await waitRoute(observer,['Production'],[]);
  await contact(caller,b.id);
  assert.equal(await caller.isDisabled('.rc-invite'),true,'Offline recipients cannot be called');
  const privateNote='<b>Check the spare lav</b>';
  await dm(caller,privateNote);
  await caller.fill('.rc-dm-text','Private draft for A1');
  await contact(caller,c.id);
  assert.equal(await caller.inputValue('.rc-dm-text'),'');
  assert.equal((await caller.innerText('.rc-dm-log')).includes(privateNote),false);
  await contact(caller,b.id);
  assert.equal(await caller.inputValue('.rc-dm-text'),'Private draft for A1');
  const callee=await join(b,360);
  await waitText(callee,'.rc-unread','1');
  await contact(callee,a.id);
  await waitText(callee,'.rc-dm-log',privateNote);
  assert.equal(await callee.locator('.rc-dm-log b').count(),0,'Direct text must be rendered literally');
  await caller.click('.rc-collapse');
  await dm(callee,'Spare lav is on deck.');
  await waitText(caller,'.rc-launch b','1');
  await caller.click('.rc-launch');
  await waitText(caller,'.rc-dm-log','Spare lav is on deck.');
  assert.equal(await caller.inputValue('.rc-dm-text'),'Private draft for A1');
  await caller.click('.rc-crew');
  assert.equal((await caller.innerText('.rc-log')).includes(privateNote),false);
  await caller.click('.rc-listen');
  await caller.click('.rc-mic');
  await waitText(caller,'.rc-mic','Disable mic');
  await caller.click('.rc-live');
  await observer.waitForFunction(()=>framesIn>=5);
  await contact(caller,b.id);
  await callee.click('.rc-collapse');
  await invite(caller,callee);
  assert.equal(await callee.isVisible('.rc-decline'),true,'A minimized panel must still allow declining');
  await waitMicOff(caller);
  await callee.click('.rc-decline');
  await Promise.all([waitCall(caller,'ended'),waitCall(callee,'ended')]);
  await observer.waitForFunction(()=>members.every(m=>!m.talk.length));
  const publicCount=await frames(observer);
  const crewFrames=await caller.evaluate(()=>sentCrew);
  await invite(caller,callee);
  await accept(caller,callee);
  await callee.click('.rc-launch');
  for(const page of [caller,callee]){
    await waitMicOff(page);
    assert.equal(await page.evaluate(()=>sentPrivate),0,'Accepting does not start capture');
    assert.equal(await page.evaluate(()=>document.querySelector('#rc-panel').scrollWidth>document.querySelector('#rc-panel').clientWidth),false);
  }
  await Promise.all([privateMic(caller),privateMic(callee)]);
  await Promise.all([caller,callee].map(p=>p.waitForFunction(()=>framesIn>=30&&sentPrivate>=30&&peak>.001)));
  await dm(callee,'Reset complete.');
  await waitText(caller,'.rc-dm-log','Reset complete.');
  assert.equal(await frames(observer),publicCount,'Private frames reached an unrelated public listener');
  // An unrelated caller on Production must not be heard in a private call.
  await observer.click('.rc-mic');
  await waitText(observer,'.rc-mic','Disable mic');
  await observer.click('.rc-live');
  await observer.waitForFunction(()=>sentCrew>=15);
  for(const page of [caller,callee])assert.equal(await page.evaluate(()=>Object.keys(totals).length),1);
  await caller.check('.rc-monitor-on');
  await waitRoute(caller,['Production'],[]);
  await caller.waitForFunction(()=>Object.values(totals).filter(x=>x>=5).length===2);
  await caller.uncheck('[aria-label="Monitor Production"]');
  await waitRoute(caller,[],[]);
  assert.equal(await callee.evaluate(()=>Object.keys(totals).length),1,'Monitor should be local to one caller');
  assert.equal(await frames(observer),publicCount,'Monitor opened a mic onto the crew channel');
  await caller.click('.rc-whisper-mic');
  await waitText(caller,'.rc-whisper-mic','Unmute mic');
  await waitMicOff(caller);
  const muted=await caller.evaluate(()=>sentPrivate);
  const heard=await frames(caller);
  await caller.waitForFunction(n=>framesIn>=n+10,heard);
  assert.equal(await caller.evaluate(()=>sentPrivate),muted,'Whisper mute still transmitted');
  await privateMic(caller);
  await caller.waitForFunction(n=>sentPrivate>=n+10,muted);
  await callee.click('.rc-collapse');
  assert.equal(await callee.isVisible('.rc-whisper-mic'),true);
  await callee.evaluate(()=>{
    Object.defineProperty(document,'hidden',{value:true,configurable:true});
    document.dispatchEvent(new Event('visibilitychange'));
    delete document.hidden;
  });
  await waitMicOff(callee);
  await waitText(callee,'.rc-whisper-mic','Unmute mic');
  await callee.click('.rc-end');
  await Promise.all([waitCall(caller,'ended'),waitCall(callee,'ended'),waitMicOff(caller),waitMicOff(callee)]);
  await callee.click('.rc-launch');
  const afterCall=await frames(caller);
  const baseline=await observer.evaluate(()=>sentCrew);
  await observer.waitForFunction(n=>sentCrew>=n+10,baseline);
  assert.equal(await frames(caller),afterCall,'Public reception resumed without a request');
  assert.equal(await caller.evaluate(()=>sentCrew),crewFrames,'Mic fell back to public routing');
  assert.equal(await callee.evaluate(()=>sentCrew),0);
  await observer.click('.rc-live');
  await invite(caller,callee);
  await accept(caller,callee);
  await Promise.all([privateMic(caller),privateMic(callee)]);
  await callee.fill('.rc-dm-text','Draft kept across reconnect');
  await callee.evaluate(()=>radioSocket.close());
  await waitCall(caller,'ended');
  await Promise.all([waitMicOff(caller),waitMicOff(callee)]);
  await waitText(callee,'.rc-state','Connected');
  await contact(callee,a.id);
  assert.equal(await callee.inputValue('.rc-dm-text'),'Draft kept across reconnect');
  assert.equal(await callee.isVisible('.rc-whisper-mic'),false);
  await waitText(callee,'.rc-dm-log','Reset complete.');
  assert.equal(await frames(observer),publicCount);
  assert.deepEqual(await observer.evaluate(()=>[directCount,inviteCount]),[0,0]);
  await contact(observer,a.id);
  assert.equal((await observer.innerText('.rc-dm-log')).includes(privateNote),false);
  await crossedInvites(caller,callee);
  // Remove the last shared channel during a live call. Permissions must
  // take effect in both windows without a page refresh or a manual hangup.
  await invite(caller,callee);
  await accept(caller,callee);
  await Promise.all([privateMic(caller),privateMic(callee)]);
  const config=await api('intercom',{show:'one'});
  await api('intercom',{show:'one',op:'assign',version:config.version,id:b.id,channels:[]});
  await Promise.all([waitCall(caller,'ended'),waitCall(callee,'ended'),waitMicOff(caller),waitMicOff(callee)]);
  await waitText(callee,'.rc-state','No channels assigned');
  await caller.waitForFunction(id=>!Array.from(document.querySelectorAll('.rc-contact option')).some(x=>x.value===id),b.id);
  assert.equal((await caller.textContent('.rc-dm-log')).includes(privateNote),false);
  assert.equal(await frames(observer),publicCount);
  await Promise.all([observer,caller,callee].map(p=>p.close()));
  console.log('Passed offline and live DMs, unread, drafts, Whisper decline, accept, two-way speech, mute, hangup, isolation, reconnect and access withdrawal.');
}
async function manage(page,crew,account,api){
  const show='one',name='Director IFB';
  // Simulate another planner committing an edit while this panel is open.
  await page.click('.rc-manage');
  await waitText(page,'.rc-note','of 32');
  const config=await api('intercom',{show});
  await api('intercom',{show,op:'assign',version:config.version,id:account.id,channels:null});
  await waitText(page,'.rc-note','Refresh');
  await page.fill('.rc-new',name);
  await page.click('.rc-add');
  await waitText(page,'.rc-note','Settings changed');
  assert.equal((await api('intercom',{show})).channels.includes(name),false);
  await page.click('.rc-refresh');
  await waitText(page,'.rc-note','of 32');
  await page.fill('.rc-new',name);
  await page.click('.rc-add');
  await waitText(page,'.rc-note','Channel added');
  await crew.waitForSelector('[data-talk="Director IFB"]');
  assert.equal(await crew.isChecked('[data-talk="Director IFB"]'),false,'New channels never become live automatically');
  await page.selectOption('.rc-account',account.id);
  await page.uncheck('.rc-auto');
  await page.uncheck('.rc-allow-whisper');
  for(const c of config.channels)if(c!=='Production')await page.uncheck('.rc-assign input[value="'+c+'"]');
  if(process.env.RADIO_MANAGE_SCREENSHOT)await page.screenshot({path:process.env.RADIO_MANAGE_SCREENSHOT});
  await page.click('.rc-save');
  await waitText(page,'.rc-note','Assignment saved');
  await waitText(crew,'.rc-quick-note','Receive only');
  await crew.waitForFunction(()=>document.querySelectorAll('.rc-channel option').length===2);
  assert.deepEqual(await crew.locator('.rc-channel option').allTextContents(),['Production',name]);
  await crew.click('.rc-listen-all');
  await crew.click('.rc-talk-all');
  await crew.click('.rc-mic');
  await waitText(crew,'.rc-mic','Disable mic');
  await crew.click('.rc-live');
  await waitRoute(crew,['Production',name],['Production',name]);
  await crew.selectOption('.rc-channel',name);
  await waitChannel(crew,name);
  await crew.fill('.rc-text','This belongs only in IFB');
  await crew.click('.rc-send');
  await waitText(crew,'.rc-log','This belongs only in IFB');
  await page.selectOption('.rc-remove-name',name);
  await page.click('.rc-remove');
  await waitText(page,'.rc-warning',name);
  await page.click('.rc-confirm');
  await waitText(page,'.rc-note','Channel removed');
  await waitChannel(crew,'Production');
  await waitText(crew,'.rc-log','Stand by');
  assert.equal((await crew.innerText('.rc-log')).includes('This belongs only in IFB'),false);
  await waitRoute(crew,['Production'],['Production']);
  assert.deepEqual(await crew.locator('.rc-channel option').allTextContents(),['Production']);
  await page.click('.rc-manage');
  console.log('Passed add, live multi-assignment, stale update rejection, confirmed removal and forced chat switch.');
}
// Serve the actual Operations scripts. Substitute only the local Unreal HTTP
// bridge and its capture callbacks. The shared database and voice relay are real.
async function desktop(browser,origin,key,crew,errors,account,api){
  const context=await browser.newContext({viewport:{width:1440,height:900}});
  const page=await context.newPage();
  page.setDefaultTimeout(8000);
  page.on('pageerror',err=>errors.push(err.message));
  await probe(page);
  const events=[];
  let opened=0,companion;
  const bridge=http.createServer(async(request,response)=>{
    const url=new URL(request.url,'http://127.0.0.1');
    response.setHeader('Content-Type','application/json');
    if(url.pathname==='/api/station')return response.end(JSON.stringify({build:'6.3.0'}));
    if(url.pathname==='/api/studio65')return response.end(JSON.stringify({ok:true,data:''}));
    if(url.pathname==='/api/desk/beltpack'){
      let raw='';
      for await(const chunk of request)raw+=chunk;
      const {action,pair}=JSON.parse(raw);
      assert.match(pair,/^[a-f0-9]{32}$/);
      if(action==='open'){
        companion=await context.newPage();
        companion.on('pageerror',err=>errors.push(err.message));
        companion.setDefaultTimeout(8000);
        await companion.goto(base+'/beltpack.html#'+pair);
      }else await companion.close();
      return response.end(JSON.stringify({opened:action==='open'}));
    }
    if(url.pathname==='/api/microphone'){
      let raw='';
      for await(const chunk of request)raw+=chunk;
      const action=JSON.parse(raw);
      events.push(action);
      if(action.action==='open')opened++;
      return response.end(JSON.stringify({id:'stream'+opened}));
    }
    // Simulate an empty, per-account native offline draft store.
    if(url.pathname==='/api/desk/team'){
      let raw='';
      for await(const chunk of request)raw+=chunk;
      const item=JSON.parse(raw);
      if(item.action==='draft'&&item.op==='load')return response.end('{}');
      return response.writeHead(422).end('{}');
    }
    if(['/api/desk/load','/api/desk/list'].includes(url.pathname))
      return response.end(JSON.stringify({tag:'1',db:{shows:[],stock:[]},projects:[]}));
    const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
    if(!/^\/[\w.-]+\.(html|js|css)$/.test(url.pathname)||!fs.existsSync(file))return response.writeHead(404).end();
    response.setHeader('Content-Type',file.endsWith('js')?'text/javascript':file.endsWith('css')?'text/css':'text/html');
    return response.end(fs.readFileSync(file));
  });
  bridge.listen(0,'127.0.0.1');
  await once(bridge,'listening');
  const base='http://127.0.0.1:'+bridge.address().port;
  page.on('close',()=>bridge.close());
  page.on('console',event=>{
    if(event.type()==='error'&&!event.text().includes('409 (Conflict)'))console.error(event.text());
  });
  await page.addInitScript(()=>{
    // Force both fallback paths used by older embedded runtimes.
    navigator.mediaDevices.getUserMedia=()=>Promise.reject(Error('Embedded'));
    Object.defineProperty(AudioContext.prototype,'audioWorklet',{value:null});
  });
  await page.goto(base+'/desk.html#test!calendar');
  await page.waitForSelector('#desk');
  await page.click('[data-tabs^=server]');
  await page.click('#server');
  await page.fill('.sv-login [name=origin]',origin);
  await page.fill('.sv-login [name=key]',key);
  await page.click('.sv-login button');
  try{await page.click('.rc-launch')}catch(err){
    console.error(await page.locator('body').innerText(),errors);throw err;
  }
  await page.click('.rc-join');
  await waitText(page,'.rc-log','Clear stage');
  await page.fill('.rc-text','Stand by');
  await page.click('.rc-send');
  await waitText(crew,'.rc-log','Stand by');
  await manage(page,crew,account,api);
  await page.click('.rc-listen');
  await page.click('.rc-mic');
  await waitText(page,'.rc-mic','Disable mic');
  await page.focus('.rc-ptt');
  await page.keyboard.down('Space');
  await waitText(crew,'.rc-floor','Desk is speaking');
  await waitText(page,'.rc-ptt','On air');
  await page.waitForFunction(()=>framesIn>=25&&peak>.001);
  assert.equal(events[0]?.action,'open','Native bridge should receive a mic request');
  const before=await crew.evaluate(()=>framesIn);
  await page.evaluate(()=>{
    const frame=btoa('X'.repeat(640));
    TSAVNativeMic.receive('stream1',1,[frame,frame,frame]);
  });
  try{await crew.waitForFunction(n=>framesIn>=n+3,before)}catch(err){
    console.error(events,errors,await page.innerText('#rc-panel'),await crew.innerText('#rc-panel'));throw err;
  }
  await page.waitForTimeout(180);
  assert.equal(await crew.evaluate(()=>framesIn),before+3,'No duplicate ScriptProcessor silence');
  if(process.env.RADIO_DESKTOP_SCREENSHOT)await page.screenshot({path:process.env.RADIO_DESKTOP_SCREENSHOT});
  await page.evaluate(()=>window.dispatchEvent(new Event('tsavclosechannels')));
  await page.keyboard.up('Space');
  await crew.waitForFunction(()=>members.every(m=>m.name!=='Desk'||!m.talk.length));
  await crew.click('.rc-live');
  await waitRoute(crew,['Production'],[]);
  await waitText(page,'.rc-listen','Join voice');
  // Start a new private session on the same native device. A delayed public
  // capture callback must be rejected even while both mic counters equal 1.
  await contact(page,account.id);
  await dm(page,'Can we check the backup pack?');
  await waitText(crew,'.rc-unread','1');
  await invite(page,crew);
  await accept(page,crew);
  await Promise.all([privateMic(page),privateMic(crew)]);
  assert.equal(opened,2);
  const previous=await frames(crew),desktopFrames=await frames(page);
  await page.evaluate(()=>{
    const frame=btoa('Y'.repeat(640));
    TSAVNativeMic.receive('stream1',1,[frame]);
    TSAVNativeMic.receive('stream2',1,[frame,frame,frame]);
  });
  await page.waitForFunction(n=>framesIn>=n+20,desktopFrames);
  await crew.waitForFunction(n=>framesIn>=n+3,previous);
  assert.equal(await frames(crew),previous+3);
  assert.deepEqual(await page.evaluate(()=>[sentCrew,sentPrivate]),[3,3]);
  await page.click('.rc-end');
  await Promise.all([waitCall(page,'ended'),waitCall(crew,'ended'),waitMicOff(crew)]);
  await page.evaluate(()=>TSAVNativeMic.receive('stream2',1,[btoa('Z'.repeat(640))]));
  assert.deepEqual(await page.evaluate(()=>[sentCrew,sentPrivate]),[3,3]);
  // A fresh detached Windows session must not request a device until Enable mic.
  const beforePack=opened;
  await page.evaluate(()=>TSAVChannels.popout());
  await waitText(companion,'#bp-state','Mic off');
  assert.equal(opened,beforePack);
  await companion.click('#bp-mic');
  await waitText(companion,'#bp-mic','Disable mic');
  assert.equal(opened,beforePack+1);
  await companion.click('#bp-live');
  await waitText(companion,'#bp-state','MIC LIVE');
  await companion.click('#bp-dock');
  await page.waitForSelector('#rc-panel');
  await waitText(page,'.rc-mic','Enable mic');
  await crew.waitForFunction(()=>members.every(m=>m.name!=='Desk'||!m.talk.length));
  await page.click('.rc-collapse');
  await page.click('[data-sv=leave]');
  await page.waitForSelector('#crew-radio',{state:'detached'});
  assert.equal(events[0].action,'open');
  assert.ok(events.some(e=>e.action==='state'&&e.press===1));
  assert.equal(events.at(-1).action,'close');
  await context.close();
  console.log('Passed Operations-to-field chat, simulated Windows crew and Whisper, and native floating mic opt-in/shutdown.');
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
  const host=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(host,browser)}
  finally{await browser.close();host.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
