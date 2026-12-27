// Chromium with the actual Operations pages, a test booking and a simulated native room.
'use strict';
const {chromium}=require('playwright'),http=require('node:http'),assert=require('node:assert/strict');
const path=require('node:path'),fs=require('node:fs'),{once}=require('node:events');
const out=process.env.PLANNER_BROADCAST_IMAGES;
const cast={id:'person',name:'Jordan • Host',feet:[1650,0,0]};
const camera={id:'A',name:'1 • Wide',eye:[0,0,100],forward:[1,0,0],up:[0,0,1],right:[0,1,0],fov:40};
const room={room:'Main stage',session:'room',locked:false,router:'r',routers:[{id:'r',name:'FOH video switcher'}],
 program:'A',preview:'C',sending:false,sender:'',status:'',position:33.8,people:[cast],senders:['Playback A (Main)','Playback B (Backup)','Stage left (Robot)'],
 cameras:[camera,{...camera,id:'B',name:'2 • Center',fov:16},{...camera,id:'C',name:'3 • House right',fov:30,eye:[0,195,80]},
 {...camera,id:'D',name:'4 • Reverse',forward:[-1,0,0]}],
 screens:['Center LED','Side screen','Stage monitor'].map((name,i)=>({id:'s'+i,name,kind:['LED','Projection','Confidence'][i],route:['Program','Aux 1','Preview'][i],locked:false,mapped:true,expected:'p'+i}))};
const booking={id:'general',name:'Leadership Forum',venue:'Grand ballroom',items:[],events:[
 {id:'speech',type:'call',title:'Keynote',start:'2027-01-10T08:30',end:'2027-01-10T09:15'}]};
let db={shows:[booking],stock:[],selected:'general'},tag=1,exports65=[],cuts=0,reads=0,patches=0;
function native(q){
 if(q.op==='patch'||q.op==='follow'){
  const screen=room.screens.find(x=>x.id===q.target);assert.equal(q.expected,screen.expected);
  assert.equal(q.session,room.session);assert.equal(q.router,room.router);patches++;
  if(q.op==='patch'){screen.signal='Playing';screen.route='Independent / NDI • '+q.sender}
  else{screen.signal='';screen.route='Program'}
  screen.expected='changed'+patches;
 }else if(q.op==='cut'||q.op==='preview'){
  assert.equal(q.program,room.program);assert.equal(q.preview,room.preview);assert.equal(q.session,room.session);
  if(q.op==='preview')room.preview=q.camera;
  else{cuts++;assert.equal(room.preview,q.camera);[room.preview,room.program]=[room.program,room.preview]}
 }else if(q.op==='frame'){
  assert.equal(q.input,room.program);return {png:exports65.find(x=>x.name==='Graphic-key.png').text};
 }else assert(['scan','track'].includes(q.op));
 room.buses=['Program','Preview'].map((name,i)=>({name,id:i?room.preview:room.program,source:room.cameras.find(x=>x.id===(i?room.preview:room.program)).name}));
 reads++;return room;
}
const service=http.createServer(async(req,res)=>{
 const url=new URL(req.url,'http://127.0.0.1');
 if(url.pathname.startsWith('/api/')){
  let body='';for await(const piece of req)body+=piece;
  const q=JSON.parse(body||'{}');
  res.setHeader('Content-Type','application/json');
  if(url.pathname==='/api/broadcast65')return res.end(JSON.stringify(native(q)));
  if(url.pathname==='/api/pick'||url.pathname==='/api/asset'){
   const data=exports65.find(x=>x.name==='Graphic-key.png').text;
   if(url.pathname==='/api/pick')return res.end(JSON.stringify({token:'sample',size:Buffer.from(data,'base64').length,name:'Logo.png'}));
   assert.equal(q.op,'source');assert.equal(q.token,'sample');assert.equal(q.session,room.session);
   return res.end(JSON.stringify({data}));
  }
  if(url.pathname==='/api/export'){exports65.push(q);return res.end(JSON.stringify({file:q.name}))}
  if(url.pathname==='/api/desk/save'){db=q.db;tag++}
  return res.end(JSON.stringify({db,tag:String(tag),projects:[]}));
 }
 const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
 if(!/^\/[\w.-]+\.(js|html|css)$/.test(url.pathname)||!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
async function run(){
 let browser,p;
 const errors=[];
 try{
  browser=await chromium.launch({headless:true});
  service.listen(0,'127.0.0.1');await once(service,'listening');
  p=await browser.newPage({viewport:{width:1536,height:960}});p.setDefaultTimeout(5000);
  p.on('pageerror',err=>{console.error(err);errors.push(err)});
  const tab=async name=>{await p.click('[data-tabs^="ndi65"]');await p.click('#'+name+'65');await p.waitForSelector('.bc65')};
  const cmd=(name,idx=0)=>p.locator('.bc65').getByRole('button',{name,exact:true}).nth(idx).click();
  const fill=async data=>{for(const [k,v] of Object.entries(data))await p.fill('#modal [name='+k+']',String(v))};
  const save=async()=>{await p.click('#modal [type=submit]');await p.waitForSelector('#modal',{state:'hidden'});await p.waitForSelector('#sync:has-text("Saved locally")')};
  const picture=async name=>{
   if(!out)return;
   await p.locator('#toast').waitFor({state:'hidden'});
   await p.mouse.move(0,0);
   if(name==='Outputs')await p.waitForFunction(()=>document.querySelector('[data-screen="0"]')?.getContext('2d').getImageData(40,370,1,1).data[1]>145);
   await p.screenshot({path:path.join(out,name+'65.png'),fullPage:true});
  };
  const url='http://127.0.0.1:'+service.address().port+'/desk.html#mock!calendar';
  await p.goto(url);
  await tab('ndi');
  await cmd('Patch NDI');assert.equal(patches,0);await save();
  await p.getByText('Playing',{exact:true}).waitFor();
  await picture('Ndi');await cmd('Follow Program');await save();
  assert.equal(room.screens[0].route,'Program');assert.equal(room.program,'A');
  await tab('director');
  await p.locator('.bc-shots article').first().waitFor();
  await p.locator('[name=hold]').fill('0');await p.locator('[name=hold]').press('Tab');
  const shot=p.locator('.bc-shots article').filter({hasText:'2 • Center'});
  await shot.getByText('Preview',{exact:true}).click();await save();await shot.getByText('PVW').waitFor();assert.equal(cuts,0);
  await picture('DirectorShot');await shot.getByText('Review cut',{exact:true}).click();assert.equal(cuts,0);
  await save();await shot.getByText('PGM').waitFor();assert.equal(cuts,1);
  await tab('graphics');
  await cmd('New graphic');await fill({name:'Jordan Lee',sub:'Host   /   Leadership Forum',seconds:0});
  await p.selectOption('#modal [name=link]','event:speech');await save();await cmd('Clear');await cmd('Recall');
  await p.getByText(/Jordan Lee • /).waitFor();
  await cmd('New graphic');await p.selectOption('#modal [name=kind]','Countdown');
  await fill({name:'Session starts in',seconds:300});await save();
  await cmd('Browser source');await p.waitForSelector('#toast:not([hidden])');
  assert(exports65.at(-1).text.includes('Session starts in'));
  await verifyCountdown(browser,exports65.at(-1).text);
  await cmd('Play');await cmd('Alpha PNG');await p.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Graphic-key'));
  assert(exports65.at(-1).text.startsWith('iVBOR'));
  await cmd('Grab still');await p.waitForSelector('[data-bc=source]:has-text("Main stage")');
  await cmd('Test card');await picture('Graphics');
  await tab('outputs');await cmd('Frame',3);await fill({x:62,w:3840,h:1200});
  await p.selectOption('#modal [name=key]',db.shows[0].broadcast65.graphics[1].id);await save();
  await p.waitForSelector('.bc-info:has-text("3840 × 1200")');
  await picture('Outputs');
  await cmd('PNG',1);await p.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Canvas-2'));
  const png=Buffer.from(exports65.at(-1).text,'base64');assert.equal(png.readUInt32BE(16),1080);assert.equal(png.readUInt32BE(20),1920);
  await cmd('Export layouts');await p.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Output-canvases'));
  const plan=JSON.parse(exports65.at(-1).text);assert.equal(plan.outputs.length,4);
  await tab('stream');await cmd('Add encode');await fill({name:'Camera ISOs',video:70,count:4});await save();
  await cmd('Capacity');await fill({storage:300,encoders:2});await save();await p.getByText(/Storage short/).waitFor();
  await picture('Stream');await cmd('Export CSV');await p.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Encoding-plan'));
  assert(exports65.at(-1).text.includes('Camera ISOs'));
  await p.reload();await tab('outputs');await p.waitForSelector('.bc-info:has-text("3840 × 1200")');
  await tab('graphics');await cmd('Remove');await save();assert.equal(db.shows[0].broadcast65.graphics.length,1);
  await cmd('Load picture or clip');await p.waitForSelector('[data-bc=source]:has-text("Logo.png")');
  await cmd('New graphic');await p.selectOption('#modal [name=kind]','Sponsor');
  await fill({name:'Partner',seconds:0});
  const before=await p.locator('#modal canvas').evaluate(el=>el.toDataURL());
  await p.click('[data-load-logo]');
  await p.waitForFunction(prior=>document.querySelector('#modal canvas').toDataURL()!==prior,before);
  await save();
  assert.match(db.shows[0].broadcast65.graphics.at(-1).logo,/^data:image\/png;base64,/);
  await cmd('Browser source');await p.waitForFunction(()=>document.querySelector('#toast').textContent.includes('Graphic-browser-source'));
  assert(exports65.at(-1).text.includes('data:image/png;base64,'));
  if(process.argv.includes('--live'))await liveCaller(p);
  assert.deepEqual(errors,[]);console.log('Verified all five Broadcast tabs, edits, handoffs, exports and reload. Bridge reads',reads);
 }catch(e){
  if(p){console.error((await p.locator('body').innerText()).slice(-900));if(out)await p.screenshot({path:path.join(out,'failure.png')})}
  throw e;
 }finally{service.close();await browser?.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});


// Step through the standalone browser source without waiting five real minutes.
async function verifyCountdown(browser,html){
 const layer=await browser.newPage();
 try{
  await layer.setContent('<!doctype html><meta http-equiv="Content-Security-Policy" content="default-src \'none\'; style-src \'unsafe-inline\'; img-src data:">'+html);
  for(const [elapsed,expected] of [[.1,'0500'],[1.1,'0459'],[60.1,'0400'],[299.1,'0001'],[300.1,'0000']]){
   const display=await layer.evaluate(t=>{
    for(const a of document.getAnimations()){a.pause();a.currentTime=t*1000}
    const zero=document.querySelector('.zero');
    if(Number(getComputedStyle(zero).opacity)>.5)return zero.innerText.replaceAll(':','');
    return [...document.querySelectorAll('.digits b')].map(el=>{
     const css=getComputedStyle(el),transform=new DOMMatrixReadOnly(css.transform);
     return el.innerText.split('\n')[Math.round(-transform.m42/parseFloat(css.lineHeight))];
    }).join('');
   },elapsed);
   assert.equal(display,expected);
  }
 }finally{await layer.close()}
}

// Optional --live check against an isolated Python service. No production credentials.
async function liveCaller(page){
 const script=`
import server, tempfile, threading
from pathlib import Path
with tempfile.TemporaryDirectory() as d, server.ProductionServer(('127.0.0.1',0),server.Handler) as h:
    h.database=Path(d)/'book.db'
    key=server.init(h.database,'Director')
    server.upgrade(h.database)
    t=threading.Thread(target=h.serve_forever)
    t.start()
    print(h.server_port,key,flush=True)
    try:input()
    finally:h.shutdown();t.join()
`;
 const host=require('node:child_process').spawn('python',['-B','-u','-c',script],{cwd:process.env.PLANNER_TEST_KIT||path.join(__dirname,'../ShowServer'),windowsHide:true,stdio:['pipe','pipe','inherit']});
 try{
  const [line]=await once(host.stdout,'data'),[port,key]=String(line).trim().split(' ');
  const origin='http://127.0.0.1:'+port;
  const post=async body=>{
   const res=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},body:JSON.stringify(body)});
   const data=await res.json();assert.equal(res.status,200,data.error);return data;
  };
  await post({action:'seed',tag:'0',db});
  const job={action:'live',show:'general'};
  const {board}=await post({...job,op:'add',version:0,nonce:'start',cues:[{title:'Opening',departments:['Video']}]});
  await page.evaluate(async({origin,key,show,cue})=>{
   const session=await TSAVServer.signIn(origin,key);
   const container=document.createElement('div');document.body.replaceChildren(container);
   show.broadcast65.graphics.at(-1).link='live:'+cue;
   const ctx={ui:{},esc:String,show,db:{shows:[show]},session,toast:console.error};
   TSAVBroadcast65.render(ctx,container,'graphics65');
  },{origin,key,show:db.shows[0],cue:board.cues[0].id});
  await page.getByRole('button',{name:'Follow GO'}).click();
  const state=page.locator('[data-bc=live-status]'),preview=page.locator('[data-bc=now]');
  await state.filter({hasText:'Waiting for GO'}).waitFor();
  let version=1;
  for(const phase of ['Standby','Go','Hold']){
   await post({...job,op:'call',version:version++,nonce:phase,phase});
   await state.filter({hasText:phase+' • Opening'}).waitFor();
   assert((await preview.innerText()).includes(phase==='Go'?'Partner':'Clean preview'));
  }
  await page.getByRole('button',{name:'Stop following'}).click();
  await state.filter({hasText:'Manual rehearsal'}).waitFor();
  console.log('Verified read-only Follow GO with Standby, Go, Hold and Stop on local Show caller.');
 }finally{host.stdin.end('\n')}
}
