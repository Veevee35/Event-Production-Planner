// Test the production host's tab events and revision handling without starting UE.
'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {readFileSync}=require('node:fs');
const {runInNewContext}=require('node:vm');
const script=readFileSync(require.resolve('../ShowPlanner/app.js'),'utf8');
const settle=()=>new Promise(resolve=>setImmediate(resolve));
function element(){
 return Object.assign(new EventTarget(),{
  style:{},classList:{toggle(){}},setAttribute(){},removeAttribute(){},append(){},remove(){},
  replaceChildren(){},querySelector(){return null},querySelectorAll(){return []},
  getBoundingClientRect(){return {left:0,right:1200,top:90,bottom:138}},
  setPointerCapture(id){this.id=id},hasPointerCapture(id){return this.id===id},
  releasePointerCapture(){this.id=null}
 });
}
function model(){
 return {embedded:true,initialTab:'inventory',scene:{devices:[]},plan:{state:{inventory:{list:[]},power:{target:80}}},
  session:'A',revision:1,detached:[]};
}
async function host(data,key=''){
 const els={},events=[],win=new EventTarget(),get=id=>els[id]??=element();
 const nav=get('sections');
 let context;
 const render=(_,ctx)=>{context=ctx};
 Object.assign(win,{TSAVInventory:{render,collect:()=>[]},TSAVPower:{render,issues:()=>[]},TSAVCable:{paths:()=>[],issues:()=>[]},
  TSAVPA:{issues:()=>[],loads:()=>[]},TSAVRigging:{issues:()=>[]},TSAVTruck:{issues:()=>[]},TSAVEngineering:{render,issues:()=>[]},TSAVImpact:{planner:{render}},scrollTo(){}});
 const emit=(name,detail)=>win.dispatchEvent(new CustomEvent(name,{detail}));
 const fetch=async(url,opts)=>{
  assert.equal(opts.headers['X-TSAV'],'session-token');
  const req=opts.body&&JSON.parse(opts.body);
  if(url==='/api/window')events.push(req);
  if(url==='/api/save'){
   if(req.revision!==data.revision||req.session!==data.session)return {ok:false,status:409};
   data.plan=req.plan;data.revision++;
  }
  return {ok:true,json:async()=>structuredClone(data)};
 };
 const document=Object.assign(element(),{getElementById:get,createElement:element,body:element(),hasFocus:()=>false});
 const location={hash:'#session-token'+(key?'!'+key:'')};
 runInNewContext(script,{location,console,document,window:win,fetch,Blob,clearTimeout,setInterval(){},
  setTimeout(fn,ms){return setTimeout(fn,ms).unref()},...win});
 await settle();
 return {nav,events,emit,get,win,ctx:context,escape:()=>win.dispatchEvent(Object.assign(new Event('keydown'),{key:'Escape'}))};
}
test('workbench planner promotes the active department and saves before the main tab closes',async()=>{
 const data={...model(),workbench:true};
 const {nav,ctx,emit,events}=await host(data);
 assert.match(nav.innerHTML,/data-host-tab/);
 assert.match(nav.innerHTML,/data-popout/);
 const click=selector=>nav.onclick({target:{closest:value=>selector===value}});
 await click('[data-host-tab]');
 assert.deepEqual(events[0],{action:'tab',tab:'inventory',session:'A'});
 await click('[data-popout]');
 assert.deepEqual(events[1],{action:'detach',tab:'inventory',session:'A'});
 ctx.state.inventory.list.push('Updated');ctx.save();
 emit('tsavdock');await settle();
 assert.deepEqual(data.plan.state.inventory.list,['Updated']);
 assert.deepEqual(events[2],{action:'close',tab:'inventory',session:'A'});
 const detached=await host(data,'power');
 assert.doesNotMatch(detached.nav.innerHTML,/data-host-tab|data-popout/);
 assert.match(detached.nav.innerHTML,/data-dock/);
});
test('planner drag preserves an off-window release point across autosave',async()=>{
 const {nav,win,ctx,events}=await host({...model(),workbench:true});
 Object.assign(win,{innerWidth:1100,innerHeight:600});
 const button=Object.assign(element(),{dataset:{tab:'inventory'},closest:()=>button});
 const ev={button:0,pointerId:3,clientX:60,clientY:110,target:button};
 nav.onpointerdown(ev);
 ev.clientX=-550;ev.clientY=-60;
 nav.onpointermove(ev);
 ctx.save();
 nav.onpointerup(ev);
 ev.clientX=0;ev.clientY=0;
 await settle();
 assert.deepEqual(events,[{action:'detach',tab:'inventory',session:'A',dropX:-.5,dropY:-.1}]);
});
test('planner drag separates only after crossing the bar and releasing, Escape cancels',async()=>{
 const {nav,events,emit,escape}=await host(model());
 const button=Object.assign(element(),{dataset:{tab:'inventory'},closest:()=>button});
 function drag(y,cancel=false){
  const ev={button:0,pointerId:3,clientX:60,clientY:110,target:button};
  nav.onpointerdown(ev);
  ev.clientX=215;ev.clientY=y;
  nav.onpointermove(ev);
  if(cancel==='escape')escape();
  else if(cancel)nav.onpointercancel(ev);
  nav.onpointerup(ev);
 }
 drag(115);
 drag(220,true);
 drag(220,'escape');
 await settle();assert.equal(events.length,0);
 drag(225);
 await settle();assert.deepEqual(events,[{action:'detach',tab:'inventory',session:'A'}]);
 emit('tsavtabout','inventory');
 assert.doesNotMatch(nav.innerHTML,/data-tab="inventory"/);
 emit('tsavtabin','inventory');await settle();
 assert.match(nav.innerHTML,/data-tab="inventory"[^>]+aria-current/);
});
test('floating tab flushes edits on close, requests a return, and focuses links in their owner',async()=>{
 const data=model();data.detached=['power'];
 const {nav,ctx,emit,events}=await host(data,'power');
 assert.match(nav.innerHTML,/data-dock/);
 assert.doesNotMatch(nav.innerHTML,/data-tab="inventory"/);
 ctx.go('inventory');await settle();
 assert.equal(events[0].action,'focus');assert.equal(events[0].tab,'inventory');
 ctx.state.power.target=74;ctx.save();
 emit('tsavdock');await settle();
 assert.equal(data.plan.state.power.target,74);
 assert.deepEqual(events[1],{action:'dock',tab:'power',session:'A'});
});
test('independent department edits survive competing saves while same-department conflicts stop',async()=>{
 const data=model();data.detached=['power'];
 const a=await host(data),b=await host(data,'power');
 a.ctx.state.inventory.list.push({key:'desk',qty:7});a.ctx.save();
 b.ctx.state.power.target=82;b.ctx.save();
 a.emit('blur');b.emit('blur');await settle();
 assert.equal(data.plan.state.power.target,82);
 assert.equal(data.plan.state.inventory.list[0].qty,7);
 a.emit('tsavwire',data.revision);await settle();
 assert.equal(a.ctx.state.power.target,82);
 b.ctx.state.power.target=80;b.ctx.save();
 data.plan.state.power.target=68;data.revision++;
 b.emit('tsavdock');await settle();
 assert.equal(b.get('sync').textContent,'Changes not synced');
 assert.equal(data.plan.state.power.target,68);
 assert.equal(b.ctx.state.power.target,80);
 assert.equal(b.events.length,0);
});
test('a session change cannot rebase edits into the next project',async()=>{
 const data=model();
 const {ctx,emit,get}=await host(data);
 ctx.state.inventory.list.push({key:'old',qty:1});ctx.save();
 data.session='B';data.revision++;
 emit('blur');await settle();
 assert.equal(get('sync').textContent,'Changes not synced');
 assert.deepEqual(data.plan.state.inventory.list,[]);
 assert.equal(ctx.state.inventory.list[0].key,'old');
});
test('planner names the desktop app when a synced event still needs saving',async()=>{
 const {get}=await host({...model(),dirty:true});
 assert.match(get('sync').textContent,/Save in Event Production Planner/);
});
