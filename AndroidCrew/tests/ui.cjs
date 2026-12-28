// Run against the same local origin and Content Security Policy as the APK.
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const path=require('node:path');
const fs=require('node:fs');
const base=path.resolve(__dirname,'..'),out=process.argv[2];
(async()=>{
 const browser=await chromium.launch();
 try{
 const page=await browser.newPage({viewport:{width:412,height:892},isMobile:true,hasTouch:true,deviceScaleFactor:1});
 const origin='https://appassets.androidplatform.net',errors=[];
 page.setDefaultTimeout(2600);
 page.on('pageerror',e=>errors.push(e.message));
 page.on('console',m=>{if(m.type()==='error')errors.push(m.text())});
 await page.route('**/*',r=>{
   const u=new URL(r.request().url());
   if(u.origin!==origin)throw Error('unexpected network traffic');
   const file=u.pathname.slice(1);
   if(file==='licenses.txt')return r.fulfill({body:'Open source licenses'});
   const source=['jsQR.js','AppIcon.png'].includes(file)?path.join(base,'../Build/ShowPlanner'):path.join(base,'assets');
   return r.fulfill({path:path.join(source,file)});
 });
 await page.addInitScript(()=>{ window.commands=[];window.Epp={send(s){window.commands.push(JSON.parse(s))}}; });
 const tap=s=>page.locator(s).tap();
 const shot=async(name)=>{if(out)await page.screenshot({path:path.join(out,name+'.png')});};
 const fit=async()=>assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth && [...document.querySelectorAll('section:not([hidden]),footer,#statusbar')].every(n=>n.getBoundingClientRect().right<=innerWidth+1)));
 await page.goto(origin+'/index.html');
 await page.evaluate(()=>crew.device({bound:true,alerts:true,bluetooth:true,mic:true,battery:72}));
 await shot('pair');
 await page.fill('#address','http://10.0.0.2:8791');await page.fill('#key','x'.repeat(43));await tap('#connect');
 assert.match(await page.textContent('#problem'),/HTTPS/);
 await page.fill('#address','https://crew.example:8791'); await tap('#connect');
 assert.equal(await page.evaluate(()=>window.commands.at(-1).type),'join');
 await page.evaluate(()=>crew.receive({status:'choose',shows:[{id:'s',name:'Test show'}]}));await tap('#shows button');
 assert.equal(await page.evaluate(()=>window.commands.at(-1).id),'s');await tap('#connecting .leave');
 await tap('#demo');await fit();await shot('beltpack');
 await tap('[data-act=multiTalk]');assert.equal(await page.locator('[data-act=talk][aria-pressed=true]').count(),6);
 await tap('[data-act=multiListen]');assert.equal(await page.locator('[data-act=listen][aria-pressed=true]').count(),6);
 await tap('#mix');await page.locator('[data-gain="Production"]').fill('27');
 await tap('#latch');assert.equal(await page.textContent('#latchlabel'),'Mute');
 await tap('#latch');assert.equal(await page.textContent('#latchlabel'),'Latch');
 const hold=await page.locator('#hold').boundingBox();
 await page.mouse.move(hold.x+20,hold.y+20);await page.mouse.down();assert.equal(await page.textContent('#talklabel'),'Release to mute');
 await page.mouse.move(7,5);await page.mouse.up();assert.equal(await page.textContent('#talklabel'),'Hold to talk');
 await tap('[data-tab=messages]');await page.fill('#text','<img src=x onerror=alert(123)>');await tap('#send');
 assert.equal(await page.locator('#thread img').count(),0);assert.equal(await page.locator('.message.mine').count(),1);
 await tap('#direct');await page.selectOption('#recipient','jd');await page.fill('#text','Standing by');await tap('#send');
 await tap('#private [data-act=invite]');assert.equal(await page.textContent('#talklabel'),'Hold to whisper');
 await shot('whisper');await tap('[data-act=end]');
 await tap('[data-tab=cues]');await tap('#rundown [data-act=ack]');await tap('[data-act=advance]');
 assert.equal(await page.textContent('.phase'),'Go');await shot('cues');
 await tap('[data-tab=monitor]');await shot('monitor');
 for(const dim of [[360,740],[320,680],[812,375],[412,892]]){
  await page.setViewportSize({width:dim[0],height:dim[1]});
  for(const t of ['belt','messages','cues','monitor']){await tap('[data-tab='+t+']');await fit();}
 }
 await tap('#settings');await tap('#disconnect');await page.locator('#login').waitFor({state:'visible'});
 assert.equal(await page.inputValue('#key'),'');
 assert.equal(await page.locator('#thread *').count(),0);
 assert.deepEqual(errors,[]);
 console.log('Mobile UI passed. Pairing, channel mix, talk, whisper, direct and public chat, cues, video, offline and teardown.');
 } finally {await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
