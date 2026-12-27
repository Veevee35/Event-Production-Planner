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
  const a=await grant('Technician','technician'),b=await grant('Warehouse','warehouse');
  await api('publish',{show:show.id,tag,audience:'field',details:{version:1,id:show.id,
    show:show.name,venue:'Hall',warehouse:'Shop',tasks:[],events:[],cables:[],trips:[],units:[]}});
  const errors=[];
  async function join(account,width){
    const page=await browser.newPage({viewport:{width,height:770}});
    page.setDefaultTimeout(8000);
    page.on('pageerror',err=>errors.push(err.message));
    // Measure both the frames reaching the browser and decoded audio energy.
    await page.addInitScript(()=>{
      window.framesIn=window.peak=0;
      window.WebSocket=class extends WebSocket {
        constructor(...args){
          super(...args);
          window.radioSocket=this;
          this.addEventListener('message',e=>{
            if(e.data instanceof ArrayBuffer&&e.data.byteLength===640)framesIn++;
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
  await waitText(lead,'summary','2 online');
  await lead.fill('.rc-text','<b>Clear stage</b>');
  await lead.click('.rc-send');
  await waitText(crew,'.rc-log','<b>Clear stage</b>');
  assert.equal(await crew.locator('.rc-log b').count(),0);
  await crew.fill('.rc-text','Keep this draft');
  await crew.selectOption('.rc-channel','Audio');
  await waitText(crew,'.rc-state','Connected');
  assert.equal(await crew.inputValue('.rc-text'),'');
  assert.equal(await crew.innerText('.rc-log'),'');
  await crew.selectOption('.rc-channel','Production');
  await waitText(crew,'.rc-state','Connected');
  assert.equal(await crew.inputValue('.rc-text'),'Keep this draft');
  await Promise.all([crew.click('.rc-listen'),lead.click('.rc-listen')]);
  await waitText(lead,'summary','2 in voice');
  await lead.click('.rc-mic');
  await waitText(lead,'.rc-mic','Disable mic');
  assert.equal(await crew.evaluate(()=>framesIn),0);
  const button=await lead.locator('.rc-ptt').boundingBox();
  await lead.mouse.move(button.x+5,button.y+5);await lead.mouse.down();
  await waitText(crew,'.rc-floor','Technician is speaking');
  await crew.waitForFunction(()=>framesIn>=40&&peak>.001);
  await lead.mouse.up();
  await waitText(crew,'.rc-floor','Enable your mic');
  const [frames,peak]=await crew.evaluate(()=>[framesIn,window.peak]);
  console.log('Synthetic mic to browser receiver:',frames,'PCM frames, decoded peak',peak);
  await lead.waitForTimeout(200);
  assert.equal(await crew.evaluate(()=>framesIn),frames);
  assert.equal(await crew.evaluate(()=>document.querySelector('#rc-panel').scrollWidth>document.querySelector('#rc-panel').clientWidth),false);
  if(process.env.RADIO_SCREENSHOT)await crew.screenshot({path:process.env.RADIO_SCREENSHOT});
  await lead.focus('.rc-ptt');
  await lead.keyboard.down('Space');
  await waitText(crew,'.rc-floor','Technician is speaking');
  await lead.evaluate(()=>window.dispatchEvent(new Event('blur')));
  await lead.keyboard.up('Space');
  await waitText(crew,'.rc-floor','Enable your mic');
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
  await api('revoke',{id:a.id});
  await waitText(other,'.rc-state','Access ended');
  await desktop(browser,origin,key,crew,errors);
  await crew.click('#exit');
  assert.equal(await crew.locator('#crew-radio').count(),0);
  assert.deepEqual(errors,[]);
  console.log('Passed channel chat, switching, voice, release, reconnect, draft, replacement, revocation and sign-out checks.');
}
// Serve the actual Operations scripts. Substitute only the local Unreal HTTP
// bridge and its capture callbacks. The shared database and voice relay are real.
async function desktop(browser,origin,key,crew,errors){
  const page=await browser.newPage({viewport:{width:1440,height:900}});
  page.setDefaultTimeout(8000);
  page.on('pageerror',err=>errors.push(err.message));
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
  page.on('console',event=>{if(event.type()==='error')console.error(event.text())});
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
  await page.click('.rc-listen');
  await page.click('.rc-mic');
  await waitText(page,'.rc-mic','Disable mic');
  await page.focus('.rc-ptt');
  await page.keyboard.down('Space');
  await waitText(crew,'.rc-floor','Desk is speaking');
  await waitText(page,'.rc-ptt','On air');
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
  await waitText(crew,'.rc-floor','Enable your mic');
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
