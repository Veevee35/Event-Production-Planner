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
 const usb={crew:1,origin:'http://127.0.0.1:8793',key:'x'.repeat(43)};
 const wifi={...usb,origin:'https://192.168.1.2:8793',cert:'YWJj'.repeat(180),show:'set'};
 const invite=JSON.stringify(wifi).match(/.{1,38}/g).join('\r\n> ').replace('YWJj','YWJj ');
 const paste=async text=>{
   await tap('#pastePair');
   assert.equal(await page.evaluate(()=>window.commands.at(-1).type),'pastePair');
   await page.evaluate(msg=>crew.pasted(msg),text);
 };
 const joins=()=>page.evaluate(()=>window.commands.filter(c=>c.type==='join'));
 const verifyPair=async data=>{
   await page.locator('#paired').waitFor({state:'visible'});
   assert.equal(await page.textContent('#pairHost'),data.origin);
   assert.equal(await page.inputValue('#key'),'');
   assert.ok(!(await page.textContent('body')).includes(data.key));
   assert.ok(!(await page.textContent('body')).includes(wifi.cert));
   assert.ok(await page.locator('#entryMethods').isHidden());
   await fit();
 };
 // Reading the clipboard must be initiated by the operator. A pending paste
 // cannot connect or repopulate a different session after the app closes.
 assert.equal(await page.evaluate(()=>window.commands.some(c=>c.type==='pastePair')),false);
 await page.evaluate(text=>crew.pasted(text),JSON.stringify(usb));
 assert.ok(await page.locator('#paired').isHidden());
 await tap('#pastePair');
 await page.evaluate(text=>{crew.visibility(false);crew.visibility(true);crew.pasted(text)},JSON.stringify(usb));
 assert.ok(await page.locator('#paired').isHidden());
 for (const text of ['',JSON.stringify(usb)+JSON.stringify(wifi),'{"crew":1}', 'x'.repeat(33000),...[
   {crew:2},{origin:'http://192.168.1.2:8793'},{origin:'http://127.0.0.1:8080'},
   {origin:'https://crew.example/private'},{origin:'https://user@crew.example'},
   {cert:'bad!'},{cert:'x'.repeat(4100)},{key:[usb.key]},{key:'short'},{show:17}
 ].map(overrides=>JSON.stringify({...wifi,...overrides}))]){
   await paste(text);
   assert.ok(await page.locator('#paired').isHidden());
   assert.match(await page.textContent('#problem'),/one complete invitation/);
 }
 await paste('Your personal invitation\n'+invite+'\nEnd of invitation');
 await verifyPair(wifi);
 assert.deepEqual(await joins(),[]);
 await shot('pair-confirm');
 await tap('#connect');
 assert.deepEqual(await joins(),[{type:'join',origin:wifi.origin,key:wifi.key,cert:wifi.cert,show:'set'}]);
 assert.equal(await page.textContent('#pairHost'),'');
 await paste(JSON.stringify(usb));await verifyPair(usb);
 await tap('#clearPair');
 assert.equal(await page.textContent('#pairHost'),'');
 assert.ok(await page.locator('#key').isEnabled());
 // Manual paste fallback also accepts a whole email. No text ever goes
 // into a visible input or out through the native bridge before Connect.
 await page.evaluate(text=>{
   const data=new DataTransfer();data.setData('text/plain',text);
   document.querySelector('#key').dispatchEvent(new ClipboardEvent('paste',{clipboardData:data,cancelable:true}));
 },JSON.stringify(usb));
 await verifyPair(usb);await page.evaluate(()=>crew.back());
 assert.ok(await page.locator('#paired').isHidden());
 // Exercise the same review path via a synthetic camera frame.
 await page.evaluate(raw=>{
   const canvas=document.createElement('canvas');canvas.width=canvas.height=32;
   const ctx=canvas.getContext('2d');
   navigator.mediaDevices.getUserMedia=async()=>{
     const stream=canvas.captureStream(12);
     requestAnimationFrame(()=>ctx.fillRect(0,0,32,32));return stream;
   };
   window.jsQR=()=>({data:raw});
 },JSON.stringify(usb));
 await tap('#scan');await verifyPair(usb);
 assert.equal(await page.evaluate(()=>document.querySelector('#camera').srcObject),null);
 assert.equal((await joins()).length,1);
 await tap('#connect');
 assert.deepEqual((await joins()).at(-1),{type:'join',origin:usb.origin,key:usb.key,cert:'',show:''});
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
 const jd='#team [data-whisper="jd"]';
 await tap('#people');await fit();
 assert.equal(await page.locator('#team [data-whisper]').count(),2);
 const key=await page.locator(jd).boundingBox();
 await page.mouse.move(key.x+20,key.y+20);await page.mouse.down();
 assert.match(await page.textContent('#destination'),/LIVE.*Whisper only.*Jordan/);
 assert.equal(await page.locator('[data-act=talk].hot').count(),0);
 await page.mouse.move(1,1);await page.mouse.up();assert.equal(await page.textContent('#destination'),'Mic off');
 await tap('#people');await tap('#people');
 await tap(jd);await tap(jd);
 assert.equal(await page.textContent(jd),'Latched');
 await shot('whisper');await tap(jd);assert.equal(await page.textContent(jd),'Whisper');
 await tap('#team [data-act=receiveWhispers]');assert.equal(await page.locator('#team [data-whisper]').count(),0);
 await tap('#team [data-act=receiveWhispers]');await tap('#people');
 assert.equal(await page.locator('[data-act=listen][aria-pressed=true]').count(),6);
 assert.equal(await page.locator('[data-act=talk][aria-pressed=true]').count(),6);
 await tap('[data-tab=messages]');await page.fill('#text','<img src=x onerror=alert(123)>');await tap('#send');
 assert.equal(await page.locator('#thread img').count(),0);assert.equal(await page.locator('.message.mine').count(),1);
 await tap('#direct');await page.selectOption('#recipient','jd');await page.fill('#text','Standing by');await tap('#send');
 const direct='#private [data-whisper="jd"]';
 await tap(direct);await tap(direct);assert.equal(await page.textContent(direct),'Latched');
 await page.selectOption('#recipient','sk');assert.equal(await page.textContent('#talklabel'),'Hold to talk');
 await page.selectOption('#recipient','jd');
 await tap('#private [data-act=invite]');assert.equal(await page.textContent('#talklabel'),'Hold for call');
 await shot('private-call');await tap('[data-act=end]');
 await tap('[data-tab=cues]');await tap('#rundown [data-act=ack]');await tap('[data-act=advance]');
 assert.equal(await page.textContent('.phase'),'Go');await shot('cues');
 await tap('[data-tab=monitor]');await shot('monitor');
 for(const dim of [[360,740],[320,680],[812,375],[412,892]]){
  await page.setViewportSize({width:dim[0],height:dim[1]});
  for(const t of ['belt','messages','cues','monitor']){await tap('[data-tab='+t+']');await fit();}
  await tap('[data-tab=belt]');await tap('#people');await fit();await tap('#people');
 }
 await tap('#settings');await tap('#disconnect');await page.locator('#login').waitFor({state:'visible'});
 assert.equal(await page.inputValue('#key'),'');
 assert.equal(await page.locator('#thread *').count(),0);
 await page.evaluate(()=>CrewDemo(s=>crew.receive({...s,quickSupported:false})).publish());
 await tap('#people');
 assert.equal(await page.locator('#team [data-whisper]').count(),0);
 assert.equal(await page.locator('#team [data-act=invite]').first().textContent(),'Private call');
 assert.match(await page.textContent('#team'),/pause channel audio/);
 await page.evaluate(()=>CrewDemo(s=>crew.receive({...s,canWhisper:false,incoming:[{name:'Jordan'}]})).publish());
 assert.equal(await page.locator('#team [data-whisper],#team [data-act=invite]').count(),0);
 assert.match(await page.textContent('#team'),/disabled outgoing/);
 assert.match(await page.textContent('#indicators'),/Whisper from Jordan/);
 await page.evaluate(()=>crew.receive({status:'closed'}));
 assert.deepEqual(errors,[]);
 console.log('Mobile UI passed. Pairing, channel mix, talk, whisper, direct and public chat, cues, video, offline and teardown.');
 } finally {await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
