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
// Instrument the test browsers at the socket and audio output. This captures
// counts and signal levels only, with no access to the operator's devices.
async function probe(page){
  await page.addInitScript(()=>{
    window.framesIn=window.peak=0;
    window.totals={};
    const open=navigator.mediaDevices.getUserMedia.bind(navigator.mediaDevices);
    navigator.mediaDevices.getUserMedia=async options=>{
      const stream=await open(options);
      window.testInput=stream.getAudioTracks()[0];
      return stream;
    };
    window.WebSocket=class extends WebSocket {
      constructor(...args){
        super(...args);
        window.radioSocket=this;
        window.route=null;
        this.addEventListener('message',e=>{
          if(e.data instanceof ArrayBuffer){
            if(e.data.byteLength!==644)throw Error('Malformed relay frame');
            const stream=new DataView(e.data).getUint32(0,true);
            totals[stream]=(totals[stream]||0)+1;
            framesIn++;
            return;
          }
          const msg=JSON.parse(e.data);
          if(msg.type==='roster')window.members=msg.members;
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
  console.log('Synthetic mic to browser receiver:',frames,'PCM frames, decoded peak',peak);
  await lead.waitForTimeout(200);
  assert.equal(await crew.evaluate(()=>framesIn),frames);
  assert.equal(await crew.evaluate(()=>document.querySelector('#rc-panel').scrollWidth>document.querySelector('#rc-panel').clientWidth),false);
  await lead.focus('.rc-ptt');
  await lead.keyboard.down('Space');
  await waitRoute(lead,['Production'],['Production']);
  await lead.evaluate(()=>window.dispatchEvent(new Event('blur')));
  await lead.keyboard.up('Space');
  await waitRoute(lead,['Production'],[]);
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
  assert.equal(await lead.innerText('.rc-listen'),'Join voice');
  assert.equal(await lead.isVisible('.rc-mic'),false);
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
  assert.deepEqual(errors,[]);
  console.log('Passed channel chat, switching, voice, release, reconnect, draft, replacement, revocation and sign-out checks.');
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
  for(const c of config.channels)if(c!=='Production')await page.uncheck('.rc-assign input[value="'+c+'"]');
  if(process.env.RADIO_MANAGE_SCREENSHOT)await page.screenshot({path:process.env.RADIO_MANAGE_SCREENSHOT});
  await page.click('.rc-save');
  await waitText(page,'.rc-note','Assignment saved');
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
  const page=await browser.newPage({viewport:{width:1440,height:900}});
  page.setDefaultTimeout(8000);
  page.on('pageerror',err=>errors.push(err.message));
  await probe(page);
  const events=[];
  const bridge=http.createServer(async(request,response)=>{
    const url=new URL(request.url,'http://127.0.0.1');
    response.setHeader('Content-Type','application/json');
    if(url.pathname==='/api/microphone'){
      let raw='';
      for await(const chunk of request)raw+=chunk;
      events.push(JSON.parse(raw));
      return response.end(JSON.stringify({id:'stream'}));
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
    TSAVNativeMic.receive('stream',1,[frame,frame,frame]);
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
  await page.click('.rc-collapse');
  await page.click('[data-sv=leave]');
  await page.waitForSelector('#crew-radio',{state:'detached'});
  assert.equal(events[0].action,'open');
  assert.ok(events.some(e=>e.action==='state'&&e.press===1));
  assert.equal(events.at(-1).action,'close');
  console.log('Passed Operations-to-field chat and simulated Windows capture bridge without duplicate PCM.');
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream','--use-fake-ui-for-media-stream']});
  const host=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(host,browser)}
  finally{await browser.close();host.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
