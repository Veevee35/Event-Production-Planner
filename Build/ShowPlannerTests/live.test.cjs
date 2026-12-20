// Run only against the isolated Development automation scene with -TSAVPlannerQA -TSAVPlannerBridge.
'use strict';
const {readFileSync,writeFileSync}=require('node:fs');
const assert=require('node:assert/strict');
const dir=process.argv[2],url=new URL(readFileSync(dir+'/PlannerLocal.txt','utf8').trim());
const headers={'X-TSAV':url.hash.slice(1)};
const base=url.origin;
if(url.hostname!=='127.0.0.1')throw Error('Expected loopback test connection');
const get=route=>fetch(base+'/api/'+route,{headers}).then(r=>r.json());
const post=payload=>fetch(base+'/api/save',{method:'POST',headers:{...headers,'Content-Type':'application/json'},body:JSON.stringify(payload)});
const assets=['/','/units.js','/app.js','/app.css','/power.js','/rigging.js','/rigging.css','/inventory.js','/cable.js','/truck.js','/pa.js'];
(async()=>{
 for (const p of assets){const res=await fetch(base+p);assert.equal(res.status,200,p);assert((await res.text()).length>100)}
 const first=await get('load');
 assert.equal(first.scene.name,'Production check');assert.equal(first.revision,0);assert.equal(first.audio.length,175);
 const device=first.scene.devices.find(d=>d.category==='Audio'&&d.flown);
 const foh=first.scene.devices.find(d=>d.category==='FOH');
 assert(foh&&device);assert(first.scene.devices.some(d=>d.throw>5.4));
 assert.equal(first.scene.devices.filter(d=>d.key.startsWith('panel:')).reduce((n,d)=>n+d.qty,0),80);
 assert.equal(typeof first.scene.imperial,'boolean');
 if(process.argv[3])assert.equal(first.scene.imperial,process.argv[3]==='-TSAVFeet');
 assert.equal(device.jointAnglesDeg.length,device.qty-1);
 assert(device.jointAnglesDeg.every(Number.isFinite) && Number.isFinite(device.tilt));
 const C=global.TSAVCable=require('../ShowPlanner/cable.js'), P=global.TSAVPower=require('../ShowPlanner/power.js');
 const I=require('../ShowPlanner/inventory.js'),PA=require('../ShowPlanner/pa.js'),T=require('../ShowPlanner/truck.js');
 const ctx={state:first.plan.state,scene:first.scene,uid:()=>crypto.randomUUID()};
 ctx.items=()=>I.collect(ctx,true);ctx.baseItems=()=>I.collect(ctx,false);
 ctx.state.inventory.list=[{key:device.key,owned:4,service:1,assetTag:'Å-001',massKg:30}];
 const walls=ctx.scene.devices.filter(d=>d.key.startsWith('panel:'));
 assert(walls.every(d=>d.model.includes(first.scene.imperial?' in / ':' mm / ')));
 assert(walls.every(d=>d.key.includes(' mm / ')));
 assert(walls.every(d=>d.panelWatts>0&&d.panelPowerFactor>0&&d.circuitVolts>0&&d.panelGrid.length===d.qty));
 const equipment=ctx.baseItems();
 const qty=key=>equipment.find(d=>d.key===key)?.qty??0;
 assert.equal(qty('prox:xtf-ft8045'),4);
 // Check real Unreal assembly IDs against the same keys used by the pull list.
 assert.equal(walls.length,2);
 for(const wall of walls){
   assert.equal(wall.supportMode,'towers');
   assert.equal(wall.supportPoints.length,2);
   assert.equal(wall.supportColumns,new Set(wall.panelGrid.map(p=>p[0])).size);
   const parts=ctx.scene.devices.filter(d=>d.parentId===wall.id && d.part);
   for(const key of ['rig:shackle-5-8','rig:gac-flex-3','led:flybar:']){
     const part=parts.find(d=>d.key.startsWith(key));
     assert.equal(part?.qty,wall.supportColumns,key);
     assert(part.carried);
   }
   assert.equal(parts.filter(d=>d.key.startsWith('f34:')&&d.carried).length,2);
   assert.equal(parts.find(d=>d.key==='prox:xtf-ft8045')?.carried,false);
 }
 assert.equal(qty('rig:shackle-5-8'),16);
 assert.equal(qty('rig:gac-flex-3'),16);
 assert.equal(qty('seat'),96);
 assert.equal(equipment.find(d=>d.key.startsWith('stage-leg-')).qty,qty('stage-deck-4x8ft')*6+qty('stage-deck-4x4ft')*4);
 assert(ctx.scene.devices.some(d=>d.rig&&d.rig.parts.length>0));
 assert(!equipment.some(d=>d.key==='stage:assembly'));
 assert(C.read(ctx).devices.every(d=>!d.part||d.powered===true));
 const cab=ctx.state.cable={unit:'ft',runs:[],stock:[25,50,100,200]};
 cab.runs.push(C.newRun(ctx,C.read(ctx),true));
 const s=P.state(ctx,true);s.services[0].cap=100;P.addPanel(s,ctx.uid,s.services[0],'PLR-SKB13');
 const paths=C.paths(ctx);assert.equal(paths.length,1);
 const output={id:ctx.uid(),deviceId:foh.id,name:'FOH custom out',type:'etherCON',direction:'out',dx:.1,dy:.2,dz:.3};
 const input={id:ctx.uid(),deviceId:walls[0].id,name:'Receive A',type:'RJ45',direction:'in'};
 const lead={id:ctx.uid(),name:'Video control',from:{id:foh.id},to:{id:walls[0].id},via:[],direct:true,
  slack:5,loop:.5,cables:[{profile:'cat6',qty:1}]};
 cab.ports=[output,input];cab.runs.push(lead);
 C.setPort(C.read(ctx),lead,lead.cables[0],'from',output);
 C.setPort(C.read(ctx),lead,lead.cables[0],'to',input);
 const map=C.paths(ctx);assert.equal(map.length,2);
 assert.equal(map[1].cables[0].fromPortId,output.id);
 assert.equal(map[1].cables[0].toPortId,input.id);
 assert.equal(map[1].cables[0].fromPortType,output.type);
 assert.equal(map[1].cables[0].toPortType,input.type);
 assert(Math.abs(map[1].points[0].z-foh.z-.3)<1e-5);
 const box={...T.newCase(),id:ctx.uid(),name:'Audio case',tare:15,length:120,width:60,height:72,contents:[{id:device.key,label:'Cabinet',qty:1}]};
 ctx.state.truck={cases:[box],unit:'cm',vehicle:{length:450,width:220,height:200,payload:40}};
 ctx.state.pa=[{id:device.id,hardware:12,limit:100}];
 assert(ctx.items().some(d=>d.category==='Power')); assert(ctx.items().some(d=>d.category==='Cable'));
 assert(PA.issues(ctx).some(d=>d.level==='error'));
 console.log('Live scene',ctx.items().length,'product rows',paths[0].routeM,'m',T.issues(ctx).length,'truck flags',P.issues(ctx).length,'power flags');
 const payload={session:first.session,revision:first.revision,plan:{state:ctx.state,paths:map}};
 const r=await post(payload);assert.equal(r.status,200);const out=await r.json();assert(out.dirty);
 assert.equal((await post(payload)).status,409);
 const last=await get('load');assert.deepEqual(last.plan,payload.plan);assert.equal(last.revision,1);
 writeFileSync(dir+'/snapshot.json',JSON.stringify(last));
 console.log('PLANNER_HTTP_PASS');
})().catch(e=>{console.error(e.message.slice(0,600),e.stack.split('\n').slice(-3));process.exitCode=1});
