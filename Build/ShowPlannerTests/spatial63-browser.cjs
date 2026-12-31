// Synthetic ballroom and a simulated file bridge. No hardware or existing shows.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {chromium}=require('playwright');
const base=path.join(__dirname,'../ShowPlanner'),origin='http://127.0.0.1:18363';
const wall={id:'main',category:'Video',key:'panel:main',model:'500 mm',name:'Center LED',x:9,y:0,z:3,yaw:0,columns:16,rows:8,qty:128,
  width:8,depth:.1,height:4,tileWidth:192,tileHeight:192,cabinetWidth:.5,cabinetDepth:.1,cabinetHeight:.5,tilePixels:36864,panelGrid:Array.from({length:128},(_,i)=>[i%16,Math.floor(i/16)])};
wall.cabinetMap=wall.panelGrid.flatMap(([x,y])=>[x*192,y*192,9-.02*(x-7.5)**2,(x-7.5)*.5,4.75-y*.5,(x-7.5)*3,0,0,0]);
const camera=(name,x,y)=>({id:name,name,key:'camera',category:'Video',model:'Camera',x,y,z:2,qty:1});
const lights=Array.from({length:11},(_,i)=>({id:'light'+i,name:'Key '+(i+1),model:'Profile',mode:'Standard',key:'light:profile',category:'Lighting',qty:1,
  x:6.8,y:i-5,z:5.6,beamAngle:36,beamLevel:.8,beamYaw:180,beamPitch:-19}));
const seats={id:'row',key:'seat',category:'Furniture',name:'Orchestra',seatsPerRow:18,qty:198,seats:[]};
for(let i=0;i<11;i++)for(let j=0;j<18;j++)seats.seats.push(3-i*.95,(j-8.5)*.62+(j>=9?.45:-.45),0);
const devices=[wall,camera('Camera 1 • FOH',-8,.1),camera('Camera 2 • stage left',-5,6),camera('Camera 3 • stage right',-4,-6),...lights,seats,
  {id:'stage',category:'Stage',key:'stage:main',name:'Main deck',width:13,depth:4.5,height:.85,x:7.5,y:0,z:0},
  {id:'rig',category:'Truss',key:'truss:main',name:'Front truss',width:14,depth:.3,height:.3,x:6.8,y:0,z:6.1,rig:{start:{x:6.8,y:-7,z:6.1},end:{x:6.8,y:7,z:6.1}}},
  {id:'motor',category:'Hoist',name:'Stage right hoist',part:true,x:6.8,y:5.2,z:6.45},
  {id:'lectern',category:'Stage asset',key:'set:podium',name:'Lectern',x:6,y:-2,z:.85,depth:.55,width:.8,height:1.25},
  ...[-1,1].map((k,i)=>({id:'pa'+i,speaker:true,key:'pa:main',name:'Main PA '+(i+1),audioKind:'Array',category:'Audio',x:6.5,y:k*5.9,z:5,cabinetWidth:.9,cabinetDepth:.55,cabinetHeight:.38,
    cabinets:Array.from({length:5},(_,j)=>({x:6.35,y:k*5.9,z:5.7-j*.38,tilt:5+j*4,yaw:k*12}))}))];
const scene={id:'spatial',name:'Northstar Leadership Summit',devices,room:{width:20,depth:24}};
const file=['v -12 -10 0','v 12 -10 0','v -12 10 0','v 12 10 0','vt 1 1'];
for(let i=0;i<60;i++)for(let j=0;j<16;j++){
  const x=.4*i-12,y=20*i/60-10,z=j*.4;
  file.push('v '+x+' -10 '+z,'v '+x+' 10 '+z,'v 12 '+y+' '+z,'v -12 '+y+' '+z);
  if(j===0)for(let k=0;k<50;k++)file.push('v '+x+' '+(k*.4-10)+' 0');
}
let plan={state:{cable:{runs:[{id:'r',name:'FOH video',from:{x:-8,y:8,z:1},to:{x:8,y:8,z:1},via:[],height:0,direct:false,cables:[{profile:'cat6',qty:1,crewIds:['VID-001']}]}]},
  engineering:{zones:[{name:'Venue column',type:'Obstacle',id:'pier',x:0,y:8,z:2,dx:.7,dy:.7,dz:4,loss:2}],
    speakers:devices.filter(d=>d.speaker).map(d=>({id:d.id,key:d.key,on:true,kind:'Estimated',response:'1000 94 90 20 0 0',delay:0,gain:0,reference:1})),
    listening:{hz:1000,speed:343,eye:1.2,threshold:75,venue:0,scenic:0,coherent:false}}}};
let revision=1;
(async()=>{
  const browser=await chromium.launch({headless:true});
  const page=await browser.newPage({viewport:{width:1550,height:1120}});
  page.setDefaultTimeout(3500);
  const errors=[],exportsSeen={};page.on('pageerror',e=>errors.push(e.message));
  await page.route('**/*',async route=>{
    const request=route.request(),url=new URL(request.url());
    if(url.origin!==origin)return route.abort();
    if(url.pathname.startsWith('/api/')){
      const data=request.postDataJSON()||{};
      if(url.pathname==='/api/pick')return route.fulfill({json:{text:file.join('\n')}});
      if(url.pathname==='/api/export'){exportsSeen[data.name]=data.text;return route.fulfill({json:{file:data.name}})}
      if(url.pathname==='/api/save'){plan=data.plan;revision++}
      return route.fulfill({json:{scene,plan,revision,initialTab:'engineering',session:'spatial',embedded:true}});
    }
    const filePath=path.join(base,path.basename(url.pathname));
    if(!fs.existsSync(filePath))return route.abort();
    return route.fulfill({path:filePath});
  });
  const view=k=>page.locator('[data-view="'+k+'"]').click(),act=k=>page.locator('[data-eng="'+k+'"]').click();
  const field=k=>page.locator('.eng-body [name="'+k+'"]'),set=(k,v)=>field(k).fill(String(v));
  const has=(selector,v)=>page.waitForFunction(([s,v])=>document.querySelector(s)?.textContent.includes(v),[selector,v]);
  const shot=async id=>{
    if(!process.env.PLANNER_SPATIAL_SHOTS)return;
    await page.locator('#toast').waitFor({state:'hidden',timeout:5500});
    await page.mouse.move(0,0);await page.evaluate(()=>window.scrollTo(0,0));
    await page.screenshot({path:path.join(process.env.PLANNER_SPATIAL_SHOTS,id+'63.png')});
  };
  try{
    await page.goto(origin+'/index.html#synthetic');
    await view('surveys');await field('ext').selectOption('obj');await act('load');await has('.et-info','6,844');
    await set('name','Ballroom • survey 01');await act('save');await has('.eng-status','registration saved');
    await view('tracing');
    const cloud=page.locator('canvas.sp-view'),rect=await cloud.boundingBox();
    for(const [x,y] of [[348,598],[348,50],[804,50],[804,598]])await cloud.click({position:{x:rect.width*x/1152,y:rect.height*y/648}});
    await has('.sp-trace','68 m');
    await field('closed').check();await set('height',6);await act('csv');await act('save');await has('.eng-status','Outline saved');
    await field('plane').selectOption('Orbit');await shot('ScanTrace');
    await view('seatview');await field('row').selectOption('8');await field('place').selectOption('row/135');
    await has('.eng-result','dB SPL');await act('save');await has('.eng-status','View saved');await shot('SeatView');await act('csv');
    await view('walllab');await field('backup').selectOption('loop');await act('save');
    await view('faults');
    for(const [r,c,k] of [[2,5,'primary'],[2,3,'backup'],[3,8,'tint'],[4,9,'dark'],[4,8,'level'],[6,5,'pixel']]){
      await set('col',c);await set('row',r);await field('kind').selectOption(k);await act('add');
    }
    await has('.eng-result','On return');await act('save');await shot('LedFault');await act('csv');
    await view('shotlist');await set('name','Walk-on • wide');await set('instructions','Hold until the lectern is clear.');await act('save');
    await field('selection').selectOption('');await field('camera').selectOption({index:1});await field('anchor').selectOption({label:'Lectern • presenter'});await set('name','Lectern • medium');await set('lens',48);await set('move',1.2);await set('heading',90);await set('instructions','Dolly right during the introduction.');await act('save');
    await has('.eng-status','Shot saved');await shot('ShotList');await act('csv');
    await view('clashes');await field('filter').selectOption('Cable');await act('run');await act('solve');await has('.eng-result','Proposed');await shot('Clashes');await act('csv');await act('apply');
    await has('.eng-status','Cable path updated');await has('#sync','Synced');
    assert.equal(plan.state.engineering.traces.length,1);assert.equal(plan.state.engineering.faultStudies[0].faults.length,6);
    assert.equal(plan.state.engineering.shots.length,2);assert.ok(plan.state.cable.runs[0].via.length>0);
    await page.reload();await view('seatview');await has('.eng-result','dB SPL');assert.equal(await field('place').inputValue(),'row/135');
    assert.deepEqual(errors,[]);assert.equal(Object.keys(exportsSeen).length,5);
    console.log('Spatial studies passed registration, tracing, seat view, fault simulation, shot continuity, cable reroute, 5 exports and saved-state reload.');
  }catch(err){console.log((await page.locator('body').innerText()).slice(0,1750),errors);throw err}
  finally{await browser.close()}
})().catch(err=>{console.error(err);process.exitCode=1});
