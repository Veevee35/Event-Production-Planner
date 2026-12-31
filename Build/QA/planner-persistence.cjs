// Browser integration on a synthetic room. Save every planner department into one
// coherent revision history so dropped edits and broken inter-tool links are visible.
'use strict';
const registry=require('./coverage.cjs');
const results=[],errors=[];
let current='overview';
const fail=err=>errors.push([current,String(err).slice(0,450)]);
// Engineering view, input changes, storage key, expected property and value, optional action.
const cases=[
  ["sound",{"gain":"3","source":"Test amp"},"speakers","gain",3],
  ["zones",{"name":"Door","dx":"1","dy":"1","dz":"2","x":"3"},"zones","name","Door"],
  ["rigs",{"strips":"0,14,2","source":"QL"},"rigs","strips","0,14,2"],
  ["circuits",{"length":"50","resistance":"3","reactance":"0","pf":"1","limit":"18","connector":"10","maxDrop":"2.5","factor":"5","duration":"10","surge":"55"},"circuits","length",50],
  ["notes",{"kind":"Measured","source":"Field test"},"notes","source","Field test"],
  ["designs",{"name":"Design A","extra":"270"},"designs","name","Design A","capture"],
  ["surveys",{"name":"Deck"},"surveys","count",4],
  ["projection",{"lumens":"9200"},"projection","lumens",9200],
  ["radio",{"name":"Lectern RF","mhz":"534.4"},"radio","mhz",534.4],
  ["measurements",{"name":"FOH speakers","source":"box"},"measurements","name","FOH speakers"],
  ["walllab",{"backup":"dual"},"videoPlans","backup","dual"],
  ["shotlab",{"lens":"63","camera":"cam"},"cameraPlans","lens",63],
  ["consolelab",{"aliases":"Profile | Standard = Profile_Standard"},"consoleBridge","aliases","Profile | Standard = Profile_Standard"],
  ["tracing",{"height":"6","name":"Desk wall"},"traces","name","Desk wall"],
  ["seatview",{"place":"row/1","fov":"75"},"seatView","seat","row/1"],
  ["faults",{"col":"5","row":"2"},"faultStudies","faults",[{"kind":"dark","label":"R2 C5"}]],
  ["shotlist",{"name":"Walk on"},"shots","name","Walk on"],
  ["clashes",{"gap":"0.12","filter":"Cable"},"coordination","gap",0.12],
  ["receivers64",{"model":"Demo RX","serials":"RX-0001, WM-5620\nRX-0002, WM-5621"},"receivers64","model","Demo RX"],
  ["blend64",{"seam":"384","trims":"98, 91"},"blend64","seam",384],
  ["fiber64",{"run":"r","distance":"80","moduleGrade":"OS2","tx":"FOH LX","rx":"Stage LX","links":"Main switch,1,2\nStandby,3,4"},"fiber64","tx","FOH LX"],
  ["sync64",{"name":"Stage B","device":"monitor"},"sync64","name","Stage B"],
  ["heat64",{"name":"House rack","custom":"Capture rack,1,230,85"},"heat64","name","House rack"],
  ["routes",{"turn":"0.65"},"routes","turn",0.65,"apply"]
];
const {chromium}=require('playwright'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const src=path.join(__dirname,'../ShowPlanner');
const origin='http://127.0.0.1:51624';
const wall={id:'main',category:'Video',key:'panel:main',model:'500 mm',name:'Upstage wall',x:9,y:0,z:3,yaw:0,columns:12,rows:6,qty:72,
  width:6,depth:.1,height:3,tileWidth:192,tileHeight:192,cabinetWidth:.5,cabinetDepth:.1,cabinetHeight:.5,tilePixels:36864,
  panelGrid:Array.from({length:72},(_,i)=>[i%12,Math.floor(i/12)])};
const device=(id,name,key,props={})=>({id,name,key,category:'Video',x:0,y:2,z:2,yaw:0,qty:1,watts:100,...props});
const scene={id:'room',name:'Demo hall',room:{width:20,depth:24,cx:0,cy:0},devices:[
  wall,device('screen','Screen 1','screen:main',{powered:false,width:12,height:3.75}),
  device('screen / lens','Projector','projector:standard',{x:-6,qty:2,watts:1320}),
  device('cam','Camera 1','camera',{x:-8,y:0,model:'Camera'}),device('monitor','Program monitor','monitor'),
  device('desk','Playback workstation','rack:server',{qty:2,watts:660}),
  device('box','Main','pa:test',{category:'Audio',speaker:true,coverageKey:'a',jointAnglesDeg:[],tilt:0,model:'Box 8',cabinetHeight:.4,cabinetDepth:.6,cabinetWidth:.8,audioKind:'Array',x:6,y:5,z:4,
    cabinets:[{x:6,y:5,z:4,tilt:5,yaw:0}]}),
  device('row','Orchestra','seat',{category:'Furniture',seatsPerRow:2,qty:4,seats:[2,0,0,2,1,0,1,0,0,1,1,0]}),
  device('rig','Truss','truss:main',{category:'Truss',width:14,depth:.3,height:.3,x:6.8,y:0,z:6.1,
    rig:{parts:[{massKg:10,qty:4}],length:14,bodyKg:6,chainKg:4,extraKg:0,motorWLL:100,picks:[{station:0},{station:14}],start:{x:6.8,y:-7,z:6.1},end:{x:6.8,y:7,z:6.1}}}),
  device('lamp','Key','light:profile',{category:'Lighting',powered:true,va:1440,massKg:5,model:'Profile',mode:'Standard',address:1,span:16,universe:1}),
]};
const original={cable:{runs:[{id:'r',name:'FOH trunk',from:{x:-8,y:8,z:1},to:{x:8,y:8,z:1},via:[],height:0,
  direct:false,cables:[{profile:'opt',qty:1,crewIds:['VID-001']}]}]},
  engineering:{zones:[{name:'Venue column',type:'Obstacle',id:'pier',x:0,y:8,z:2,dx:.7,dy:.7,dz:4,loss:2}],
    speakers:[{id:'box',key:'pa:test',name:'Main',kind:'Measured',source:'Test',on:true,reference:1,gain:0,delay:1,response:'1000,100,90,60,0,0'}]}};
const power=require(path.join(src,'power')),uid=()=>crypto.randomUUID();
const grid=power.state({state:original,uid},true),service=grid.services[0]; service.cap=100;
const panel=power.addPanel(grid,uid,service,'PLR-SKB13'); panel.feed=60;panel.checked=true;
grid.ratings.push({key:'light:profile',mode:'stock',input:'120'});
grid.assignments.push({id:'branch',key:'light:profile',qty:1,branch:panel.branches[0].id});
let state=structuredClone(original), revision=1, pick='', output='';
async function host(route){
  const req=route.request(),url=new URL(req.url());
  if(url.origin!==origin){fail('Unexpected request '+url.origin);return route.abort()}
  if(url.pathname.startsWith('/api/')){
    const data=req.postDataJSON()||{};
    if(url.pathname==='/api/pick')return route.fulfill({json:{text:pick}});
    if(url.pathname==='/api/export'){output=data.text;return route.fulfill({json:{file:data.name}})}
    if(url.pathname==='/api/save'){
      if(data.revision!==revision)return route.fulfill({status:409,json:{error:'Stale revision'}});
      state=data.plan.state;revision++;
    }
    if(url.pathname==='/api/variant')return route.fulfill({json:{ok:true,project:scene.id,objects:scene.devices,items:scene.devices,basis:'a'}});
    return route.fulfill({json:{session:'planner',revision,scene,plan:{state},audio:[],initialTab:'overview',embedded:true}});
  }
  const file=path.join(src,path.basename(url.pathname));
  if(!/^\/[\w.-]+$/.test(url.pathname)||!fs.existsSync(file))return route.fulfill({status:404});
  return route.fulfill({path:file});
}

(async()=>{
 const browser=await chromium.launch();
 const p=await browser.newPage({viewport:{width:800,height:640},deviceScaleFactor:2});
 p.setDefaultTimeout(9000);
 p.on('pageerror',e=>fail(e.message));
 p.on('console',entry=>{if(entry.type()==='error')fail(entry.text())});
 p.on('dialog',d=>{if(!d.message().includes('Replace the planning data'))fail(d.message());return d.accept()});
 await p.route('**/*',host);
 try{
 await p.goto(origin+'/index.html#room');
 const tab=key=>p.locator('#sections [data-tab="'+key+'"]').press('Enter');
 const view=async key=>{
   await p.locator('[data-view="'+key+'"]').press('Enter');
   await p.locator('[data-view="'+key+'"][aria-pressed=true]').waitFor();
 };
 const field=key=>p.locator('.eng-body [name="'+key+'"]');
 const act=key=>p.locator('.eng-body [data-eng="'+key+'"]').press('Enter');
 const saved=async fn=>{
   const idx=revision;
   await Promise.all([fn(),p.waitForResponse(origin+'/api/save')]);
   await p.waitForFunction(()=>document.getElementById('sync').textContent.includes('Synced'));
   assert.equal(revision,idx+1);
 };

 async function exportPlan(){
   await Promise.all([p.waitForResponse(origin+'/api/export'),p.locator('#backup').press('Enter')]);
   assert.equal(JSON.parse(output).format,'tsav-plan-1');
   return JSON.parse(output).state;
 }
 async function reload(){
   await p.reload();
   await p.waitForSelector('#restore');
   return exportPlan();
 }
 async function restore(snapshot){
   pick=JSON.stringify({format:'tsav-plan-1',name:'Demo hall',state:snapshot});
   await saved(()=>p.locator('#restore').press('Enter'));
 }
 const baseline=await exportPlan();
 async function rejectMath(el){
   const old=await el.inputValue(),before=revision;
   await el.press('Control+a');
   await p.keyboard.type('1/0');
   // While typing a formula this control temporarily has type=text.
   await p.keyboard.press('Enter');
   const warning=await editor.isVisible()?editor.locator('[data-calculation-error]'):p.locator('#toast');
   assert.match(await warning.textContent(),/dividing by zero/);
   assert.equal(await el.inputValue(),old,'Invalid calculation replaced the previous value');
   assert.equal(revision,before,'Invalid calculation triggered a save');
 }
 const press=(name,area='#page')=>p.locator(area).getByRole('button',{name,exact:true}).first().press('Enter');
 const editor=p.locator('dialog[open]');
 const input=name=>editor.locator('[name="'+name+'"]');
 async function change(selector,value){
   const el=p.locator(selector);
   await el.fill(value);
   await el.press('Tab');
 }
 async function checkLimit(el,value){
   await el.fill('Y'.repeat(value+1));
   assert.equal((await el.inputValue()).length,value);
 }
 const edits={
   inventory:async()=>{
     await press('Edit');
     await rejectMath(input('owned'));
     await input('owned').fill('9');await input('vendor').fill('House Audio');
     await press('Save product','dialog[open]');
   },
   cable:async()=>{
     const name='[data-prop=name][value="FOH trunk"]';
     await rejectMath(p.locator('[data-prop=qty]').first());
     await change(name,'House trunk');
   },
   coverage:async()=>{await rejectMath(p.locator('[data-f=h]'));await change('[data-f=h]','105')},
   pa:async()=>{
     const el=p.locator('[data-k=hardware]');
     await rejectMath(el);await el.fill('12');await press('Update load');
   },
   rigging:async()=>{
     await rejectMath(p.locator('[data-rg-field=limit]').first());
     await p.locator('[data-rg-field=selected]').selectOption('lamp');
     await press('Add to this run');
   },
   power:async()=>{await rejectMath(p.locator('[data-pw=target]'));await change('[data-pw=target]','77')},
   truck:async()=>{
     await press('+ New case');
     await rejectMath(input('tare'));
     await input('name').fill('Projector cart');await input('tare').fill('10');
     await press('Add & pack','dialog[open]');
   },
   crew:async()=>{
     await press('Issue R01');await checkLimit(input('note'),96);
     await input('note').fill('Rehearsal A');await press('Issue for all crews','dialog[open]');
   },
   floor:async()=>{
     await p.locator('#page').getByRole('button',{name:/S0001/}).first().press('Enter');
     const guest=p.locator('[name=guest]');
     await checkLimit(guest,180);
     await guest.fill('QA guest');await press('Save place');
   },
   impact:()=>press('Set room reference'),
   analysis:async()=>{await rejectMath(p.locator('[data-k=eye]'));await change('[data-k=eye]','1.61')}
 };
 const sorted=keys=>[...keys].sort();
 assert.deepEqual(sorted([...Object.keys(edits),'overview','engineering']),sorted(Object.keys(registry.planner)));
 assert.deepEqual(sorted(cases.map(c=>c[0])),sorted(Object.keys(registry.engineering)));
 for(const [key,edit] of Object.entries(edits)){
   current=key;
   await tab(key);
   await saved(edit);
   results.push(key);
 }
 await tab('engineering');
async function prepare(key,fields){
 await view(key);
 if(key==='notes'){
   await field('kind').selectOption('Measured');
   await act('save');
   assert.match(await p.innerText('.eng-status'),/Identify a data sheet/);
 }else{
   await rejectMath(p.locator('.eng-body input[type=number]:enabled:visible').first());
 }
 if(key==='surveys'){
   pick='0 0 0\n24 0 0\n0 20 0\n24 20 5';
   await act('load');
   await p.locator('.eng-result').filter({hasText:'Choose landmarks'}).waitFor();
 }
 if(key==='tracing'){
   const cloud=p.locator('canvas.sp-view'),rect=await cloud.boundingBox();
   for(const [x,y] of [[348,598],[348,50],[804,50],[804,598]])await cloud.click({position:{x:rect.width*x/1152,y:rect.height*y/648}});
   await field('closed').check();
 }
 for(const [name,value] of Object.entries(fields)){
   if(await field(name).evaluate(n=>n.tagName==='SELECT'))await field(name).selectOption(value);
   else await field(name).fill(value);
 }
 if(key==='measurements'){
   pick='label,x,y,z,hz,spl,arrivalMs\nFOH,-1,0,1.2,1000,101,6';
   await act('load');
   await p.locator('.eng-result').filter({hasText:'Check the selected speaker'}).waitFor();
 }
 if(key==='faults')await act('add');
 if(key==='sync64')await act('append');
 if(key==='routes')await act('preview');
}

 for(const [key,fields,,,,action='save'] of cases){
   current=key;
   await prepare(key,fields);
   await saved(()=>act(action));
   results.push(key);
 }
 function verify(data){
   assert.equal(data.inventory.list.find(item=>item.vendor==='House Audio').owned,9);
   assert.equal(data.cable.runs[0].name,'House trunk');
   assert(data.cable.runs[0].via.length>0,'Route avoided the column');
   assert.equal(data.coverage.beams.box.h,105);
   assert.equal(data.pa[0].hardware,12);
   assert.equal(data.rigging.links[0].rigId,'rig');
   assert.equal(data.power.target,77);
   assert.equal(data.truck.cases[0].name,'Projector cart');
   const issued=data.crew.versions[0];
   assert.equal(issued.note,'Rehearsal A');
   assert(JSON.stringify(issued.cases).includes('Projector cart'),'Truck case should reach issued crew packet');
   assert(JSON.stringify(issued.runs).includes('House trunk'),'Cable name should reach issued crew packet');
   assert.equal(data.floor.places[0].guest,'QA guest');
   assert(data.impact.reference.sound.rev);
   assert.equal(data.designChecks.view.eye,1.61);
   for(const [key,,storage,property,value] of cases){
     const records=data.engineering[storage];
     const item=Array.isArray(records)?records.at(-1):records;
     assert.deepEqual(item[property],value,key+' persisted '+property);
   }
   const e=data.engineering;
   assert.equal(e.traces[0].scan,e.surveys[0].id,'Outline links to registered point cloud');
   assert.equal(e.circuits[0].id,data.power.assignments[0].branch,'Circuit study links to live power branch');
   assert.equal(e.measurements[0].rows[0].spl,101);
   assert.equal(e.measurements[0].source,e.speakers[0].id);
   assert.equal(e.fiber64[0].run,data.cable.runs[0].id);
   assert(e.sync64[0].graph.includes('Program monitor'));
 }
 current='overview';
 await tab('overview');
 const full=await exportPlan();
 verify(full);
 const afterReload=await reload();
 verify(afterReload);
 assert.deepEqual(afterReload,full,'Reload changed the exported plan');
 // The overview is the recovery control for every department, including the
 // one-click change reference that has no editable fields of its own.
 const damaged=structuredClone(full);
 damaged.impact.reference.sound.rev=null;
 pick=JSON.stringify({format:'tsav-plan-1',state:damaged});
 const before=revision;
 await p.locator('#restore').evaluate(button=>button.onclick());
 assert.match(await p.innerText('#toast'),/Plan import failed/);
 assert.equal(revision,before);
 assert.deepEqual(await exportPlan(),full);
 await restore(baseline);
 const empty=await reload();
 assert.deepEqual(empty.engineering,baseline.engineering);
 assert.equal(empty.cable.runs[0].name,'FOH trunk');
 assert.equal(empty.floor,undefined);
 await restore(full);
 const restored=await reload();
 verify(restored);
 assert.deepEqual(restored,full,'Complete recovery must preserve all departments');
 assert.deepEqual(errors,[]);
 console.log(results.length,'room edits verified, including all',cases.length,'engineering views, invalid edits, reload and recovery');
 }catch(e){
   fail(e.message);
   console.error(current,e.message,await p.locator('#page').innerText({timeout:500}).then(s=>s.slice(0,500)).catch(()=>''),await p.locator('#toast').textContent({timeout:300}).catch(()=>''));
   throw e;
 }finally{
   await browser.close();
   if(process.env.EPP_QA_OUTPUT)fs.writeFileSync(path.join(process.env.EPP_QA_OUTPUT,'planner-persistence.json'),
     JSON.stringify({saved:results,errors},null,2));
 }
})().catch(e=>{console.error(e);process.exitCode=1});
