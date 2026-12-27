const {test}=require('node:test');
const assert=require('node:assert/strict');
const hw=require('../ShowPlanner/hardware64.js');
const bridge=require('../ShowServer/showbridge64.cjs');

test('MTC quarter frames accept complete forward packets only and compensate two frames',()=>{
 const found=[],decode=hw.mtc(x=>found.push(x));
 const values=[0x02,0x11,0x23,0x31,0x44,0x52,0x61,0x72];
 for(const n of values.slice(3))decode([0xf1,n]);
 assert.equal(found.length,0);
 for(const n of values)decode([0xf1,n]);
 assert.equal(found[0].time,'01:36:19:18');
 assert.equal(found[0].ms,((3600+36*60+19)*1000+800));
 assert.equal(hw.stamp(0,1,0,1,2),null);
 assert.equal(Math.round(hw.stamp(0,10,0,0,2).ms),599999);
 assert.equal(hw.stamp(0,0,0,25,1),null);
 assert.equal(hw.training(60100,2).time,'01:01:00;03');
 assert.equal(hw.training(600000,1).time,'01:10:00:00');
 assert.equal(hw.training(1001,4).time,'01:00:01:00');
});
test('LTC decodes streaming 48 kHz audio, rejects malformed BCD, tolerates packet boundaries',()=>{
 const frames=[],decode=hw.ltc(48000,1,x=>frames.push(x));
 const bits='1100000000000000'+'1000000001000000'+'0100000010000000'+'1000000000000000'+'0011111111111101';
 let polarity=1,signal=[];
 for(const frame of [bits,bits,'1111'+bits.slice(4),bits]){
  for(const bit of frame){
   polarity=-polarity;signal.push(...Array(12).fill(polarity));
   if(bit==='1')polarity=-polarity;
   signal.push(...Array(12).fill(polarity));
  }
 }
 signal.push(-polarity);
 for(let i=0;i<signal.length;i+=347)decode(signal.slice(i,i+347));
 assert.equal(frames.length,3);
 assert.equal(frames[0].time,'01:12:21:03');
});
test('drift comparison compensates for staggered status reports and rejects mismatched content',()=>{
 const player={playing:true,position:3,duration:12,digest:'x',age:80};
 const pair={A:player,B:{...player,position:3.05,age:30}};
 assert.equal(hw.players(pair,50).ready,true);
 pair.B.position+=.2;assert.equal(hw.players(pair,50).ready,false);
 pair.B.digest='other';assert.equal(hw.players(pair,500).match,false);
});
test('OSC accepts only mapped single presses and emits aligned OSC strings',()=>{
 const s=bridge.stringOSC,packet=n=>Buffer.concat([s('/epp/go'),s(',i'),Buffer.from([0,0,0,n])]);
 assert.equal(bridge.buttonOSC(packet(0),{'/epp/go':'Go'}),undefined);
 assert.equal(bridge.buttonOSC(packet(1),{}),undefined);
 assert.equal(bridge.buttonOSC(packet(1),{'/epp/go':'Go'}).button,'Go');
 assert.equal(bridge.feedback('/epp/phase','Go').length,20);
 const opts=bridge.config(['--simulate','--server','http://127.0.0.1:8100','--show','a','--key-file','fixture']);
 assert.equal(!!opts.write,false);
 assert.throws(()=>bridge.config(['--simulate','--server','http://example.invalid','--show','a','--key-file','fixture']));
});
test('physical adapter fences stale switch requests and maps actions to the configured M/E',async()=>{
 const calls=[],me={programInput:1,previewInput:2,transitionPosition:{inTransition:true,remainingFrames:7},transitionProperties:{style:0}};
 const fake={state:{video:{mixEffects:[null,me]},inputs:{1:{longName:'Wide'},2:{longName:'Close'},4:{longName:'Spare'}}}};
 for(const name of ['changePreviewInput','changeProgramInput','autoTransition','cut'])fake[name]=async(...args)=>calls.push([name,...args]);
 const cmd={pgm:1,pvw:2,button:'Cut',input:4},opts={write:true,me:1};
 const s=bridge.snapshot(fake,opts);
 assert.equal(s.program,'Wide');assert.match(s.transition,/7 frames/);
 await assert.rejects(bridge.switchCommand(fake,{...opts,write:false},null,cmd));
 await assert.rejects(bridge.switchCommand(fake,opts,null,{...cmd,pvw:7}));
 for(const button of ['Preview','Auto','Cut','Program'])await bridge.switchCommand(fake,opts,null,{...cmd,button});
 assert.deepEqual(calls,[['changePreviewInput',4,1],['autoTransition',1],['cut',1],['changeProgramInput',4,1]]);
});
