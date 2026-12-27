'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const B=require('../ShowPlanner/broadcast65');
const key={id:'speaker',kind:'Name key',name:'Guest presenter',sub:'Speaker',move:'Slide',anchor:'Left',seconds:15,color:'#00aeef',link:'live:opening',cue:'Opening'};
test('dual encoders, audio and independent record time are dimensionally correct',()=>{
 const plan=B.defaults();B.validatePlan(plan);
 const v=B.estimate(plan);
 assert.equal(v.minutes,140);assert.equal(v.primary,6.192);assert.equal(v.backup,v.primary);assert.equal(v.jobs,3);
 assert.equal(v.units,2);assert.equal(v.record,50.32*140*60/8000);
 assert(Math.abs(v.disk-60.7614)<.001);assert.deepEqual(v.warnings,[]);
 plan.paths[1].route='Both';plan.stream.storage=30;plan.stream.backup=5;plan.stream.encoders=1;
 const both=B.estimate(plan);assert.equal(both.record,2*v.record);
 assert.deepEqual(both.warnings,['Backup uplink short','Storage short','Encoder capacity short']);
 plan.paths[0].route='Primary';
 assert.equal(B.estimate(plan).unprotected,1);
});
test('layout uses a bounded focal point without deforming the image',()=>{
 const [wide,portrait,imag,led]=B.defaults().outputs;
 assert.deepEqual(B.layout(1920,1080,wide),{left:0,top:0,w:1920,h:1080});
 const p=B.layout(1920,1080,portrait);
 assert.equal(p.h,1920);assert(Math.abs(p.w/p.h-16/9)<.001);assert.equal(p.left,(1080-p.w)/2);
 const offset=B.layout(1920,1080,{...portrait,x:0});
 assert.equal(offset.left,0);assert.equal(B.layout(1920,1080,{...portrait,x:100}).left,offset.left*-1+1080-p.w);
 assert.equal(B.layout(1920,1080,led).left,960);assert.equal(imag.key,'clean');
 const plan=B.defaults();plan.outputs[0].w=2000;assert.throws(()=>B.validatePlan(plan));
});
test('cue tracking is read-only and uses cue IDs. Hold and Cancel clear the key',()=>{
 const graphics=[key],board={current:{id:'opening',phase:'Standby'}};
 assert.equal(B.followGraphic(graphics,board),null);
 board.current.phase='Go';assert.equal(B.followGraphic(graphics,board),key);
 board.current.id='different';assert.equal(B.followGraphic(graphics,board),null);
 for(const phase of ['Hold','Cancel','Standby'])assert.equal(B.followGraphic(graphics,{current:{id:'opening',phase}}),null);
 const b=B.defaults();b.graphics.push(key);assert.equal(B.selectedGraphic(b,b.outputs[0],'speaker'),key);
 assert.equal(B.selectedGraphic(b,b.outputs[2],'speaker'),undefined);
 b.graphics.push({...key,id:'two'});assert.throws(()=>B.validatePlan(b));
});
test('shot director respects facing, subject movement, minimum hold and shot history',()=>{
 const rig={id:'A',eye:[0,0,100],forward:[1,0,0],right:[0,1,0],up:[0,0,1],fov:40};
 const room={program:'A',cameras:[rig,{...rig,id:'B',fov:16},{...rig,id:'C',forward:[-1,0,0]}]};
 const person={feet:[1650,0,0]},history=[];
 B.noteCut(history,'A',0);B.noteCut(history,'A',10);
 assert.equal(history.length,1);
 const early=B.recommend(room,person,'Full',1100,history);
 assert.equal(early.best.id,'A');assert(early.hold);
 const later=B.recommend(room,person,'Full',16000,history);
 assert.equal(later.best.id,'B');assert.equal(later.shots[2].visible,false);
 assert.equal(B.recommend(room,{feet:[1650,1200,0]},'Full',18000,history).best,undefined);
 for(let i=0;i<60;i++)B.noteCut(history,String(i),i*1000);assert.equal(history.length,32);
});
test('animated key opacity, timer rollover and untrusted graphic names',()=>{
 assert.equal(B.timecode(3661),'01:01:01');assert.equal(B.timecode(-1),'00:00');
 assert.equal(B.animation(key,0).opacity,0);assert.equal(B.animation(key,2).opacity,1);
 assert.equal(B.animation(key,16).opacity,0);
 const plan=B.defaults();plan.graphics=[{...key,name:'<script>alert(1)</script>'}];B.validatePlan(plan);
 const text=B.browserSource(plan.graphics[0],s=>s.replaceAll('<','&lt;'));
 assert(!text.includes('<script>'));assert(text.includes('&lt;script>'));
 plan.graphics[0].color='</style>';assert.throws(()=>B.validatePlan(plan));
});
