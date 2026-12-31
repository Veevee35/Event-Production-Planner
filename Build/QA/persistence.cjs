// Exercise real Operations forms with keyboard activation on a small high-DPI display.
// Only the Windows file/HTTP bridge is replaced. Every restore uses a UI-exported backup.
'use strict';
const registry = require('./coverage.cjs').operations;
// Route, edit action, invalid field, corrected values and expected readback.
const cases = [
  ["calendar", "[data-cal=add].primary", "start",{"title": "Video test call"},"Video test call"],
  ["ready", "[data-op=add].primary", "name",{"name": "Review monitors"},"Review monitors"],
  ["impact", "Record review", "by",{"by": "QA lead", "note": "Budget accepted"},"Budget accepted"],
  ["roster", "+ Crew member", "name",{"name": "Jordan Reed", "role": "Utility"},"Jordan Reed"],
  ["inventory", "[data-item=\"0\"]", "qty",{"qty": "12"},"short"],
  ["swaps", "Edit requested profile", "weight",{"family": "Broadcast optics", "io": "SDI", "weight": "8"},"Broadcast optics"],
  ["tiles", "[data-prod=pos0]", "code",{"code": "CAM-1", "batch": "Blue lot"},"Blue lot"],
  ["assets", "+ Register unit", "barcode",{"key": "cam", "barcode": "CAM-2", "home": "Shop"},"CAM-2"],
  ["kits", "From this pull", "name",{"name": "Camera system"},"Camera system"],
  ["maintenance", "+ Ticket", "title",{"title": "Lens motor"},"Lens motor"],
  ["rentals", "+ Request", "qty",{"key": "cam", "qty": "3", "notes": "Rental test"},"Rental test"],
  ["holds", "Make tentative", "owner",{"owner": "Stage lead"},"Stage lead"],
  ["counts", "Start count", "by",{"by": "Warehouse lead"},"Warehouse lead"],
  ["supplies", "Add supply", "name",{"name": "Cable ties", "qty": "40", "cost": "2"},"Cable ties"],
  ["fleet", "Add case", "name",{"name": "B camera case", "mass": "40"},"B camera case"],
  ["loadin", "Add task", "label",{"label": "Check generator"},"Check generator"],
  ["picking", "Location", "aisle",{"aisle": "Warehouse A", "shelf": "West"},"Warehouse A"],
  ["transfers", "New transfer", "from",{"from": "Ballroom lobby", "to": "Stage right", "releaseBy": "B", "receiveBy": "C"},"Ballroom lobby"],
  ["docks", "Book bay", "driver",{"vehicle": "Sprinter", "driver": "Camera truck"},"Camera truck"],
  ["access", "New route", "name",{"name": "Lobby access"},"Lobby access"],
  ["labels", "Add cable", "from",{"id": "CAM-2", "from": "IMAG", "to": "Return", "signal": "SDI"},"IMAG"],
  ["looms", "New loom", "ids",{"name": "Camera loom", "ids": "V1"},"Camera loom"],
  ["printers", "New profile", "device",{"device": "Bench printer"},"Bench printer"],
  ["racks", "New rack", "name",{"name": "Flypack rack"},"Flypack rack"],
  ["network", "+ Device", "name",{"name": "Remote switcher"},"Remote switcher"],
  ["outage", "Add dependency", "name",{"name": "Standby power", "fromText": "A", "toText": "B"},"Standby power"],
  ["returns", "Add guest", "name",{"name": "Guest audio"},"Guest audio"],
  ["comms", "Add station", "name",{"name": "Camera station", "role": "Camera"},"Camera station"],
  ["lipsync", "Log measurement", "name",{"name": "Return timing", "video": "80", "audio": "45"},"Return timing"],
  ["budget", "Set revenue", "amount",{"amount": "24680"},"24,680"],
  ["forecast", "Add allocation", "name",{"name": "Stage overtime", "cost": "321"},"Stage overtime"],
  ["contacts", "+ Organization", "company",{"company": "Media Depot"},"Media Depot"],
  ["proposals", "+ Package", "label",{"label": "Remote production", "price": "440"},"Remote production"],
  ["invoices", "+ Bill", "amount",{"amount": "90", "number": "Vendor-001"},"Vendor-001"],
  ["timecards", "Enter shift", "person",{"person": "Video lead", "start": "2031-03-08T07:00", "end": "2031-03-08T10:00", "rate": "120"},"Video lead"],
  ["changes", "+ Request", "label",{"label": "Extra projection", "client": "Venue", "other": "20", "price": "180"},"Extra projection"],
  ["report", "+ Issue", "label",{"label": "Stage markings"},"Stage markings"],
  ["rates", "Apply daily rate", "rate",{"rate": "215"},"215"],
  ["builder65", "Edit brief", "name",{"name": "Forum plan", "guests": "420"},"Forum plan"],
  ["critical65", "Simulate delay", "delay",{"delay": "45"},"+45 min"],
  ["book65", "Edit issue details", "issue",{"issue": "Crew issue 03", "address": "West loading entrance"},"Crew issue 03"],
  ["optimize65", "Edit profile", "family",{"family": "QA Lens", "io": "SDI", "cost": "199", "setup": "12", "power": "230", "weight": "12", "width": "450", "height": "260", "depth": "520", "output": "84"},"QA Lens"],
  ["tour64", "New tour", "name",{"name": "Midwest tour"},"Midwest tour"],
  ["venues64", "Register venue", "name",{"name": "Lakefront hall", "loading": "Dock 2"},"Lakefront hall"],
  ["rider64", "Paste rider", "text",{"text": "Video | Stage monitors | 3 | Confidence monitor"},"Stage monitors"],
  ["margin64", "New scenario", "name",{"name": "B crew", "daily": "125", "days": "2"},"B crew"],
  ["handoff", "Review replacement", "when",{"when": "2031-03-08T07:45"},"07:45"],
  ["lifecycle63", "Update meter", "hours",{"bought": "2025-02-14", "hours": "153", "value": "1200"},"153"],
  ["scores63", "Record results", "setup",{"plan": "140", "setup": "167", "late": "5"},"167"],
  ["standards63", "Create standard", "name",{"name": "Conference standard"},"Conference standard"],
  ["analytics", "Profile", "weight",{"family": "Camera type", "io": "HDMI", "weight": "12", "capital": "2456", "hire": "160"},"Camera type"],
  ["strike", "Add task", "label",{"label": "Count cases"},"Count cases"],
  ["purchasing", "Add opportunity", "label",{"label": "Awards booking", "margin": "380"},"Awards booking"],
  ["graphics65", "New graphic", "name",{"name": "Closing card"},"Closing card"],
  ["stream65", "Add encode", "name",{"name": "ISO record"},"ISO record"],
  ["outputs65", "Frame", "name",{"name": "House feed"},"House feed"],
  ["trace", "Log fault", "tech",{"tech": "JP", "notes": "Damaged jacket"},"Damaged jacket"],
  ["sheets", "[data-sheet=receipt]", "by",{"by": "Audio lead"},"Audio lead"],
  ["seals", "[data-seal=pack]", "tags",{"tags":"CAM-1","by":"TS","code":"SC-4126"},"SC-4126"],
  ["orders","Create PO","buyer",{"number":"PO-A003","buyer":"Box Co"},"PO-A003"],
  ["claims","Add claim","cost",{"cost":"541","evidence":"Inspection report","billed":"360","paid":"42"},"541"],
  ["flip63","Crew & timing","window",{"window":"126"},"126 min"],
  ["package64","Import booking"],
  ["mobile","Import field results"],
  ["predict65","[data-wf=result1]","setup",{"plan":"140","setup":"183","late":"6"},"183 min"]
];
// Controls backed by room files, hardware or sessions have separate tests.
// Do not count them as schedule database edits.
const separate=['history','messages','team','caller','server','crew69','join69','ndi65','director65'];
assertRegistry();
function assertRegistry() {
  const ids = new Set(cases.map(c=>c[0]));
  if (ids.size!==cases.length || ids.size<65) throw Error('Duplicate or missing edit scenarios');
  const all=[...ids,...separate].sort();
  if (all.join()!==Object.keys(registry).sort().join()) throw Error('Assign every Operations route to a workflow');
}
const rows=[], sessions=[], errors=[];
let current='startup';
const fail = message => errors.push([current,String(message).slice(0,450)]);
const {chromium}=require('playwright'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const src=path.join(__dirname,'../ShowPlanner');
const origin='http://127.0.0.1:51623';
const planning=require(path.join(src,'planning65'));
const stock=[{key:'cam',name:'Camera',category:'Video',owned:8,location:'Shelf 1',service:0,reserved:0}];
const brief={...planning.defaults({}),name:'Ballroom A',venue:'Exhibit Hall',guests:500,lead:'QA',start:'2031-03-08T07:00'};
const {show}=planning.draft({shows:[],stock},brief,()=>crypto.randomUUID());
show.items=[{key:'cam',qty:2,ordered:0}];
show.production.cables=[{id:'V1',from:'Playback',to:'Switcher',signal:'3G SDI',media:'SDI',fingerprint:'v1',department:'Video'}];
show.production.walls=[{key:'cam',name:'Main',id:'wall',rows:2,columns:2,panelGrid:[[0,0],[0,1],[1,0]]}];
const clean={contacts:[{id:'vendor',company:'Vendor',kind:'vendor',contact:'',email:'',phone:'',days:30,address:'',rate:0,ot:1.5,rates:[],terms:'',notes:''}],stock,shows:[show],selected:show.id,warehouseZone:'America/Chicago',assets:[{id:'x',key:'cam',barcode:'CAM-1',serial:'C1',showId:'',condition:'ready',history:[],location:'Shop',home:'Shop'}]};
require('../ShowPlanner/impact').track(clean);
let db=structuredClone(clean),tag=1,pick='',backup='';
const revisionFiles=new Map([['Hall.tsav',{
  current:{objects:[{id:'1',kind:'Video',name:'Screen',move:'stage'}],sections:{}},
  previous:{objects:[{id:'1',kind:'Video',name:'Screen',move:'lobby'}],sections:{}}
}]]);
function history(data){
  if(data.action==='projects')return {names:[...revisionFiles.keys()]};
  const versions=revisionFiles.get(data.name);
  if(data.action==='list')return {versions:Object.keys(versions).map(id=>({id,saved:'2026-01-01T12:00Z',bytes:500}))};
  if(data.action==='read')return versions[data.id];
  if(data.action==='restore'){
    revisionFiles.set('Recovered.tsav',{current:structuredClone(versions[data.id])});
    return {file:'Recovered.tsav'};
  }
  throw Error('Unexpected history action '+data.action);
}
const bridgeActions=[];
let roomAvailable=false;
async function host(route){
 const request=route.request(),url=new URL(request.url());
 if(url.origin!==origin) {fail('Unexpected external request '+url.origin);return route.abort()}
 if(url.pathname.startsWith('/api/')){
   const data=request.postDataJSON()||{};
   if(url.pathname==='/api/desk/history')return route.fulfill({json:history(data)});
   if(url.pathname==='/api/crew-host'){
     if(data.op!=='status')fail('Unexpected host action '+data.op);
     return route.fulfill({json:{state:'stopped',addresses:['127.0.0.1','192.0.2.1']}});
   }
   if(url.pathname==='/api/desk/team'){
     if(data.action!=='choose')fail('Unexpected team action '+data.action);
     return route.fulfill({json:{}});
   }
   if(url.pathname==='/api/broadcast65'){
     bridgeActions.push(data.op);
     if(!roomAvailable)return route.fulfill({json:{issue:'No rehearsal room'}});
     return route.fulfill({json:{
       room:'QA stage',session:'room',router:'r',routers:[{id:'r',name:'QA switcher'}],
       locked:true,people:[],program:'',preview:'',cameras:[],buses:[],senders:['Backup','Program'],
       screens:[{name:'Projector',kind:'Projection',route:'Program',mapped:true}]
     }});
   }
   if(url.pathname==='/api/desk/save'){
     if(String(tag)!==data.tag)return route.fulfill({status:409,json:{error:'stale'}});
     db=data.db;tag++;
   }
   if(url.pathname==='/api/pick')return route.fulfill({json:{text:pick}});
   if(url.pathname==='/api/export'){backup=data.text;return route.fulfill({json:{file:data.name}})}
   return route.fulfill({json:{db,tag:String(tag),projects:[],ok:true,state:'stopped'}});
 }
 const file=path.join(src,path.basename(url.pathname));
 if(!/^\/[\w.-]+$/.test(url.pathname)||!fs.existsSync(file))return route.fulfill({status:404});
 return route.fulfill({path:file});
}
(async()=>{
 const b=await chromium.launch({headless:true});
 const p=await b.newPage({viewport:{width:800,height:640},deviceScaleFactor:2});
 await p.route('**/*',host);p.setDefaultTimeout(6000);
 p.on('pageerror',e=>fail(e.message));
 p.on('console',entry=>{if (entry.type()==='error') fail(entry.text())});
 try{
   await p.goto(origin+'/desk.html#test!calendar');
   await p.waitForSelector('#calendar[aria-current=page]');
   const go=async key=>{
     const group=p.locator('button[data-tabs~="'+key+'"]');
     await group.press('Enter');await p.locator('#'+key).press('Enter');
     await p.waitForSelector('#'+key+'[aria-current=page]');
   };

   const modal=p.locator('dialog[open]');
   const submit=modal.locator('button.primary');
   const input=name=>modal.locator('[name="'+name+'"]');
   const reload=async(id=show.id)=>{
     await p.reload();
     await p.waitForSelector('#calendar[aria-current=page]');
     assert.equal(await p.inputValue('#show'),id);
   };
   const save=async(control=submit)=>{
     const before=tag;
     const [response]=await Promise.all([p.waitForResponse(origin+'/api/desk/save'),control.press('Enter')]);
     assert.equal(response.status(),200);
     await p.waitForFunction(()=>document.getElementById('sync').textContent==='Saved locally');
     assert.equal(tag,before+1,'Exactly one revision per save');
     assert.equal(await p.locator('#problem:visible').count(),0);
   };
   async function takeBackup(){
     await p.locator('#files').press('Enter');
     await Promise.all([p.waitForResponse(origin+'/api/export'),p.locator('#backupDb').press('Enter')]);
     const baseline=JSON.parse(backup);
     assert.equal(baseline.format,'tsav-operations-1');
     assert.equal(baseline.db.shows[0].id,show.id);
     return baseline;
   }
   let baseline=await takeBackup();
   async function warehouseSetup(){
     const assets=require('../ShowPlanner/assets');
     const s=db.shows[0];
     s.fleet={extras:[{key:'rk',id:'K-0001',name:'Camera case',mass:20,dimensions:[64,50,55],contents:[{key:'cam',qty:1}]}]};
     const r=assets.request(db,s,{key:'cam',qty:1,pickup:s.start,due:s.end,notes:''});
     const quote=assets.quote(r,{vendor:'Camera Depot',unit:32,fees:8,notes:''});
     assets.transition(s,r,'confirm',quote.id);
     assets.register(db,{key:'cam',barcode:'C-4'});
     assets.scan(db,s,'C-4','checkout');assets.scan(db,s,'C-4','damaged');
     db.shows.push({id:'prior',name:'Earlier room',venue:s.venue,start:'',end:'',items:[],events:[]});
     require('../ShowPlanner/impact').track(db);
     tag++;
     await reload();
     baseline=await takeBackup();
   }

   async function exercise(key,label,bad,fields,marker){
     // Predictions are read-only. Record an earlier show's score, then verify the current forecast.
     await go(key==='predict65'?'scores63':key);
     if(key==='sheets')await save(p.locator('[data-sheet=issue]'));
     const start=tag;
     const action=label.startsWith('[')?p.locator(label):p.locator('#work').getByRole('button',{name:label,exact:true});
     const button=key==='outputs65'?action.first():action;
     if(key==='mobile'){
       await Promise.all([p.waitForResponse(origin+'/api/export'),p.locator('#work [data-op=export]').press('Enter')]);
       const packet=JSON.parse(backup),cable=packet.cables[0];
       assert.equal(packet.id,show.id);
       const result={format:'planner-field-1',initials:'TP',tasks:[],
         lines:[{before:cable.at,code:cable.code,end:cable.qrB,status:'Pass',notes:'Field inspection'}]};
       pick=JSON.stringify({...result,id:'another-booking'});
       await button.press('Enter');
       await p.locator('#toast').filter({hasText:'Choose results for this booking'}).waitFor();
       assert.equal(tag,start);
       pick=JSON.stringify({...result,id:packet.id});
       await button.press('Enter');
       await save();
       await reload();
       await go('trace');
       assert.match(await p.locator('#work').textContent(),/Field inspection/);
       assert.equal(tag,start+1);
       return recover();
     }
     if(key==='package64'){
       pick=JSON.stringify({format:'invalid'});
       await button.press('Enter');
       await p.locator('#toast').filter({hasText:'Booking.json'}).waitFor();
       assert.equal(tag,start);
       pick=JSON.stringify(require('../ShowPlanner/tour64').bundle(db,db.shows[0],null));
       await button.press('Enter');
       await save();
       const imported=db.shows.at(-1);
       assert.notEqual(imported.id,show.id);
       assert.equal(imported.start,'');
       assert.equal(imported.items[0].ordered,0);
       await reload(imported.id);
       assert.match(await p.locator('#show option:checked').textContent(),/restored/);
       return recover();
     }
     if(key==='tiles'){
       assert.equal(await p.locator('#work button:disabled').filter({hasText:'No panel'}).count(),1);
       assert.equal(await p.locator('[data-prod=pos3]').count(),0,'No action for missing panel');
     }
     const inline=key==='trace';
     const editor=inline?p.locator('form.ct-test'):modal;
     const argument=name=>editor.locator('[name="'+name+'"]');
     const commit=inline?button:submit;
     if(!inline)await button.press('Enter');
     if(key==='critical65')await input('step').selectOption({index:1});
     for(const [name,value] of Object.entries(fields)){
       if(await argument(name).evaluate(n=>n.tagName==='SELECT'))await argument(name).selectOption(value);
       else await argument(name).fill(value);
     }
     const field=argument(bad), valid=await field.inputValue();
     if(await field.evaluate(n=>n.type==='text' && n.hasAttribute('min'))){
       // The arithmetic editor restores type=number when leaving a valid edit.
       await field.press('Tab');
     }
     if(key==='picking'||key==='book65'){
       const max=key==='picking'?180:500;
       await field.fill('x'.repeat(max+1));
       assert.equal((await field.inputValue()).length,max,'The editor should limit input length');
     }else if(key==='rider64'){
       await field.fill('');
       await submit.press('Enter');
       assert((await modal.locator('output').innerText()).trim());
     }else if(key==='tiles'){
       await field.fill('UNKNOWN');
       await submit.press('Enter');
       assert.match(await modal.locator('output').innerText(),/Scan a matching/);
     }else if(await field.evaluate(n=>n.type==='number')){
       await field.press('Control+a');
       await p.keyboard.type('-1');
       await field.press('Enter');
       assert.match(await p.locator('#toast').textContent(),/Previous value kept/);
       assert.equal(await field.inputValue(),valid,'Out-of-range value replaced the current amount');
     }else{
       await field.fill('');
       assert.equal(await field.evaluate(node=>node.matches(':invalid')),true,'Invalid '+bad+' accepted');
       await commit.press('Enter');
     }
     assert(await editor.isVisible(),'Invalid input closed the editor');
     assert.equal(tag,start,'Invalid input changed persistent data');
     await field.fill(valid);
     if(key==='builder65'){
       await submit.press('Enter');
       assert.equal(tag,start,'A preview created a booking');
       await p.locator('#work').getByRole('button',{name:'Create booking',exact:true}).press('Enter');
     }
     await save(commit);
     assert.notDeepEqual(db,baseline.db);
     await reload(key==='builder65'?db.shows.at(-1).id:show.id);
     await go(key);
     if(key==='sheets'){
       assert.equal(db.shows[0].sheets[0].by,marker);
       await p.locator('[data-sheet=pick]').filter({hasText:'Acknowledged'}).press('Enter');
     }
     if(['swaps','analytics','optimize65'].includes(key)){
       await button.press('Enter');
       assert.equal(await input('family').inputValue(),marker);
       assert.equal(await input('weight').inputValue(),fields.weight);
       await p.keyboard.press('Escape');
     }else{
       assert((await p.locator('#work').textContent()).includes(marker),'Saved value missing after reload: '+marker);
     }
     if(key==='inventory'){
       assert.equal(db.shows[0].items[0].qty,12);
       assert.match(await p.innerText('#stockCount'),/1 gear shortage/);
     }
     if(key==='comms')assert.equal(db.shows[0].headsetPull,1);
     if(key==='tiles')assert.equal(db.shows[0].tileMap[0].asset,'x');
     if(key==='predict65'){
       assert.equal(db.shows[1].result63.setup,183);
       assert.equal(db.shows[0].result63,undefined);
       await Promise.all([p.waitForResponse(origin+'/api/export'),
         p.locator('#work').getByRole('button',{name:'Export CSV'}).press('Enter')]);
       assert.match(backup,/Earlier room/);
       assert.match(backup,/183 min/);
     }
     assert.equal(tag,start+1,'Reload triggered a write');
     await recover();
   }
   async function recover(){
     await p.locator('#files').press('Enter');
     pick=JSON.stringify(baseline);
     await p.locator('#restoreDb').press('Enter');
     await p.getByRole('heading',{name:'Restore schedule backup?'}).waitFor();
     await save();
     assert.deepEqual(db,baseline.db,'Restore must exactly recover the original booking and warehouse');
   }
   for(const scenario of cases){
     current=scenario[0];
     const before=errors.length;
     if(current==='seals')await warehouseSetup();
     try{await exercise(...scenario)}catch(error){
       fail(error.message);
       // Isolate failures. Never use this reset as the successful recovery path.
       db=structuredClone(baseline.db);tag++;
       await reload();
     }
     rows.push({key:current,ok:errors.length===before});
   }
   const press=selector=>p.locator(selector).press('Enter');
   const wait=(selector,hasText)=>p.locator(selector).filter({hasText}).waitFor();
   // Keep these checks separate from booking edits. They exercise the genuine
   // controls against local bridge fixtures without starting external services.
   async function integration(key){
     const start=tag;
     if(key==='history'){
       await go(key);
       await wait('[data-results]','Moved or resized');
       await p.locator('[data-before]').selectOption('current');
       await wait('[data-results]','Choose two different saves');
       await p.locator('[data-before]').selectOption('previous');
       await wait('[data-results]','Moved or resized');
       await press('[data-op=restore]');
       await submit.press('Enter');
       await wait('[data-results]','Recovered.tsav');
       assert.equal(revisionFiles.get('Hall.tsav').current.objects[0].move,'stage');
       assert.equal(revisionFiles.get('Recovered.tsav').current.objects[0].move,'lobby');
       await reload();await go(key);
       await p.locator('[data-project]').selectOption('Recovered.tsav');
       await wait('[data-results]','Save this room again');
     }else if(key==='messages'){
       await go(key);await press('[data-msg=setup]');
       await input('from').fill('crew@example.invalid');
       await input('host').fill('invalid host');
       await submit.press('Enter');
       assert.match(await modal.locator('output').innerText(),/Check server/);
       await input('host').fill('mail.example.invalid');
       await submit.press('Enter');
       await wait('#work','mail.example.invalid');
       await reload();await go(key);
       assert.doesNotMatch(await p.innerText('#work'),/mail\.example\.invalid/);
       assert(!JSON.stringify(db).includes('crew@example.invalid'));
     }else if(key==='team'){
       await press('[data-tabs~=team]');await press('#openTeam');
       await press('[data-team=new]');await p.keyboard.press('Escape');
       await press('[data-team=choose]');
       await submit.press('Enter');
       await modal.waitFor({state:'hidden'});
       assert.equal(await p.locator('[data-team=leave]').count(),0,'Cancellation should keep the local workspace');
     }else if(key==='caller'){
       await go(key);
       await press('[data-live=connect]');
       await p.waitForSelector('#server[aria-current=page]');
     }else if(key==='server'){
       await go(key);
       const address=p.locator('#work [name=origin]');
       await address.fill('invalid address');await address.press('Enter');
       assert(await address.evaluate(el=>el.validity.typeMismatch));
       await address.fill('http://127.0.0.1:8791');await address.press('Enter');
       assert(await p.locator('#work [name=key]').evaluate(el=>el.validity.valueMissing));
     }else if(key==='crew69'){
       await press('#crew69');
       await p.locator('[data-crew=bind]').selectOption('192.0.2.1');
       await Promise.all([p.waitForResponse(origin+'/api/crew-host'),press('[data-crew=refresh]')]);
       assert(await p.locator('[data-crew=video]').isDisabled());
       await press('#operations69');
     }else if(key==='join69'){
       await press('#join69');
       const invite=p.locator('[data-crew=invite]'),join=p.locator('[data-crew=join]');
       await invite.fill('partial invitation');
       assert(await join.isDisabled());
       await invite.fill(JSON.stringify({crew:1,key:'a'.repeat(43),origin:'http://127.0.0.1:8793'}));
       assert(await join.isEnabled());
       await wait('[data-crew=target]','127.0.0.1');
       await reload();await press('#join69');
       assert.equal(await invite.inputValue(),'');
       await press('#operations69');
     }else{
       roomAvailable=false;
       await go(key);
       await wait('[data-bc=notice]','No rehearsal room');
       roomAvailable=true;
       await p.locator('[data-bc=controls] button').first().press('Enter');
       await wait('[data-bc=notice]','Read-only');
       if(key==='ndi65'){
         await p.locator('[data-bc=sender]').selectOption('Program');
         await wait('[data-bc=results]','Locked');
       }else{
         await p.locator('[data-bc=frame]').selectOption('Wide');
         assert((await p.locator('[data-bc=results]').innerText()).trim());
       }
       assert(bridgeActions.every(op=>op==='track'||op==='scan'),'A locked room received an action');
     }
     assert.equal(tag,start,'Session controls wrote to the schedule database');
   }
   for(const key of separate){
     current=key;
     const before=errors.length;
     try{await integration(key)}catch(error){fail(error.message);await reload()}
     sessions.push({key,ok:errors.length===before});
   }
 }finally{
   await b.close();
   if(process.env.EPP_QA_OUTPUT)fs.writeFileSync(path.join(process.env.EPP_QA_OUTPUT,'persistence.json'),
     JSON.stringify({rows,errors,sessions},null,2));
 }
 for(const e of errors)console.error(...e);
 console.log(rows.filter(r=>r.ok).length,'successful Operations edit, validation, reload and recovery checks of',cases.length);
 console.log(sessions.filter(r=>r.ok).length,'separate session, room and integration checks of',separate.length);
 assert.equal(sessions.length,separate.length);
 assert.equal(rows.length,cases.length);
 assert.deepEqual(errors,[]);
})().catch(e=>{console.error(e);process.exitCode=1});
