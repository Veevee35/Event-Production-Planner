// Run against real planner scripts using disposable room and simulated native file bridge.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {chromium}=require('playwright');
const base=path.join(__dirname,'../ShowPlanner'),origin='http://127.0.0.1:18364';
const wall={id:'center',name:'LED backdrop',key:'panel:test',category:'Video',model:'500 mm panel',x:10,y:0,z:3,yaw:0,
  width:7,depth:.1,height:3,watts:175,qty:84,rows:6,columns:14,panelGrid:Array.from({length:84},(_,i)=>[i%14,Math.floor(i/14)]),
  tileWidth:192,tileHeight:192,tilePixels:36864,cabinetWidth:.5,cabinetHeight:.5,cabinetDepth:.1};
const item=(id,name,key,qty,watts)=>({id,name,key,category:'Video',x:0,y:2,z:2,yaw:0,qty,watts});
const scene={id:'rehearsal',name:'Riverfront ballroom',room:{width:35,depth:26},devices:[
  wall,{...item('b','Panoramic screen','screen:main',1,0),powered:false,width:12,height:3.75},
  item('b / lens','Projector','projector:standard',2,1320),
  item('cam','Camera 1','camera',1,100),item('sw','Vision mixer','switcher',1,240),
  item('srv','Playback workstation','rack:server',2,660),item('monitor','Program monitor','monitor',3,85)]};
let revision=1,plan={state:{cable:{runs:[{id:'r',name:'FOH trunk to stage',from:{x:-9,y:-6,z:1},to:{x:8,y:-6,z:1},via:[],height:0,
  direct:false,cables:[{profile:'opt',qty:1,crewIds:['VID-001']}]}]}}};
(async()=>{
 const browser=await chromium.launch({headless:true});
 const page=await browser.newPage({viewport:{width:1560,height:1210}});
 const errors=[],files={};page.setDefaultTimeout(5000);
 page.on('pageerror',e=>errors.push(e.message));
 await page.route('**/*',async route=>{
   const req=route.request(),u=new URL(req.url());
   if(u.origin!==origin)return route.abort();
   if(u.pathname.startsWith('/api/')){
     const data=req.postDataJSON()||{};
     if(u.pathname==='/api/export'){files[data.name]=data.text;return route.fulfill({json:{file:data.name}})}
     if(u.pathname==='/api/save'){plan=data.plan;revision++}
     return route.fulfill({json:{scene,plan,revision,initialTab:'engineering',session:'rehearsal',embedded:true}});
   }
   const file=path.join(base,path.basename(u.pathname));
   if(!fs.existsSync(file))return route.abort();
   return route.fulfill({path:file});
 });
 const field=k=>page.locator('.eng-body [name="'+k+'"]'),set=(k,v)=>field(k).fill(String(v));
 const view=k=>page.locator('[data-view="'+k+'"]').click(),act=k=>page.locator('[data-eng="'+k+'"]').click();
 const has=(selector,v)=>page.waitForFunction(([s,v])=>document.querySelector(s)?.textContent.includes(v),[selector,v]);
 const result=v=>has('.eng-result',v),save=async()=>{await act('save');await has('.eng-status','saved');await has('#sync','Synced')};
 const shot=async id=>{
   if(!process.env.PLANNER_AV64_SHOTS)return;
   await page.locator('#toast').waitFor({state:'hidden',timeout:6000});
   await page.mouse.move(0,0);await page.evaluate(()=>window.scrollTo(0,0));
   await page.screenshot({fullPage:true,path:path.join(process.env.PLANNER_AV64_SHOTS,id+'64.png')});
 };
 try{
   await page.goto(origin+'/index.html#demo');await view('receivers64');await act('wall');
   await field('backup').selectOption('dual');await act('save');await has('.eng-status','Processor study saved');
   await view('receivers64');await set('model','House card · demo');await set('across',2);await set('lost','1.1.3');
   await set('serials','RX-0001, WM-5620\nRX-0002, WM-5621');await save();await result('On return');
   await shot('Receivers');await page.locator('[data-receiver]').fill('wm-5621');await act('find');
   await has('.av64-inspect output','WM-5621');await act('export');await act('config');
   await view('blend64');await set('seam',384);await set('trims','98, 91');await set('lumens',14500);
   await save();await result('Active raster');await shot('Blend');await page.locator('[data-keep-result] select').selectOption('2');
   await act('grid');await act('mask');await act('export');
   await view('fiber64');await field('run').selectOption('r');await set('distance',80);await field('moduleGrade').selectOption('OS2');await set('tx','FOH LX');await set('rx','Stage LX');
   await set('links','Main switch,1,2\nStandby,3,4\nMedia,5,6\nCamera return,7,-');await save();await result('Spare strands');
   await shot('Fiber');await act('export');
   await view('sync64');await field('device').selectOption('monitor');await act('append');await save();await result('Program monitor');
   await shot('Timing');await act('export');
   await view('heat64');await set('cool',3.5);await set('air',775);
   for(const [k,n,duty] of [['rack:server',2,75],['switcher',1,90],['monitor',3,100]]){
     await field('product').selectOption(k);await set('qty',n);await set('factor',duty);await act('add');
   }
   await set('custom','Capture rack,1,230,85');await save();await result('With reserve');await shot('Thermal');
   await Promise.all([page.waitForResponse(r=>r.url()===origin+'/api/export'&&r.request().postDataJSON().name==='Thermal-zone.csv'),act('export')]);
   await page.reload();
   for(const [k,value] of [['receivers64','WM-5620'],['blend64','98, 91'],['fiber64','Main switch'],['sync64','Program monitor'],['heat64','Capture rack']]){
     await view(k);
     if(!['receivers64','blend64'].includes(k))await field('selection').selectOption({index:1});
     assert.equal(plan.state.engineering[k].length,1);assert(JSON.stringify(plan.state.engineering[k][0]).includes(value));
     assert(await page.locator('[data-eng=export]').isVisible(),k);
   }
   assert.equal(Object.keys(files).length,8);
   const saved=JSON.parse(files['Tessera-receivers.json']);
   assert.equal(saved.cards.length,168);assert.equal(saved.cards[0].serial,'WM-5620');
   for(const type of ['grid','mask']){
     const png=Buffer.from(files['Blend-P2-'+type+'.png'],'base64');
     assert.equal(png.readUInt32BE(16),1920);assert.equal(png.readUInt32BE(20),1080);
   }
   assert.match(files['Tessera-receivers.csv'],/XD trunk/);assert.match(files['Thermal-zone.csv'],/Capture rack/);
   await act('remove');await act('confirm');await has('#sync','Synced');assert.equal(plan.state.engineering.heat64.length,0);
   await page.evaluate(()=>window.TSAVEngineering.review(document.querySelector('#page')));
   assert.deepEqual(errors,[]);console.log('Passed AV64 room-linked studies, eight exports, reload and removal.');
 }catch(e){console.log((await page.locator('body').innerText()).slice(-1800),errors,Object.keys(files));throw e}
 finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
