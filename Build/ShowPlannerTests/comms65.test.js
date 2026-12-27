'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
require('../ShowPlanner/channel-audio.js');
require('../ShowPlanner/stations63.js');
const Mixer=globalThis.TSAVRadioAudio,{testPath,pair,connect}=globalThis.TSAVStations;
function audio(level=10000){return new Int16Array(320).fill(level).buffer}
function packet(id){
 const bytes=new ArrayBuffer(644);
 new DataView(bytes).setUint32(0,id,true);new Int16Array(bytes,4).fill(1000);
 return bytes;
}
function render(m,level){
 const out=new Float32Array(320);
 m.process(level==null?null:new Float32Array(320).fill(level/32768),out);
 return out;
}
test('speaker paths adapt independently and relax after continuous stable delivery',()=>{
 const m=new Mixer(16000,assert.fail),mix=[1,2].map(id=>({id,left:.1,right:.1}));
 m.receive({mix,dynamic:true,minimum:2,buffer:2});
 for(let tick=0;tick<=4;tick++){
  m.receive(packet(1));if(tick===0||tick===4)m.receive(packet(2));render(m);
 }
 assert.equal(m.timings.get(1).target,2);
 assert.equal(m.timings.get(2).target,4);
 for(let i=0;i<300;i++){m.receive(packet(1));m.receive(packet(2));render(m)}
 assert.equal(m.timings.get(2).target,2);
 m.receive({mix:[mix[0]],dynamic:true,minimum:2});
 assert(!m.timings.has(2));assert(!m.streams.has(2));
 m.receive({mix,dynamic:false,buffer:3});assert.equal(m.timings.size,0);
});
test('the same gain, gate, compression and limiter operate on browser and native frames',()=>{
 function frame(native,level,settings){
  const sent=[],m=new Mixer(16000,(pcm)=>sent.push(new Int16Array(pcm)));
  m.receive({strip65:{gate:-72,...settings}});
  if(native){m.receive({nativeOptions:{}});m.receive({nativePCM:audio(level),token:1})}
  else {m.receive({token:1});render(m,level)}
  assert.equal(sent.length,1);return sent[0][0];
 }
 for(const native of [true,false]){
  assert.equal(frame(native,100,{gate:-44}),0);
  assert.equal(frame(native,4000,{gain:6}),7981);
  assert(frame(native,30000,{ratio:4,threshold:-24})<4500);
  assert.equal(frame(native,27000,{gain:18,limit:-6}),Math.floor(32767*10**(-6/20)));
 }
});
test('local side signal never feeds back to a sender or survives mute and solo testing',()=>{
 const sent=[],m=new Mixer(16000,(pcm)=>sent.push(new Int16Array(pcm)[0]));
 m.receive({strip65:{side:20}});m.receive({nativeOptions:{}});
 m.receive({nativePCM:audio(),token:7});
 assert(Math.abs(render(m)[0]-(2000/32768))<.0001);
 m.receive({nativePCM:audio(),token:7});m.receive({token:0});
 assert(render(m).every(v=>v===0));
 m.receive({nativePCM:audio(),token:-1});
 assert(render(m).every(v=>v===0));
 assert.deepEqual(sent,[10000,10000,10000]);
});
test('station report distinguishes a missed request from separate uplink and downlink probes',async()=>{
 let sent;
 await testPath(async req=>{
  if(req.op==='report'){sent=req;return}
  if(req.seq===3&&!req.direction)throw Error('Simulated missing reply');
  return {seq:req.seq,data:'p'.repeat(32768),accepted:req.data?.length};
 },'rehearsal','view');
 assert.equal(sent.missed,1);assert(sent.up>0&&sent.down>0&&sent.rtt>=0);
});
test('paired gateways compare service and account, switch once, and never replay a live command',async()=>{
 const a='http://127.0.0.1:8100',b='http://127.0.0.1:9100',old=globalThis.fetch;
 const s={origin:a,user:{id:'u'},key:'isolated'};
 let mismatch=true;
 globalThis.fetch=async url=>({ok:true,json:async()=>({scope:mismatch&&url.startsWith(b)?'other':'one',user:'u'})});
 try{
  await assert.rejects(()=>pair(s,b),/different/);
  mismatch=false;await pair(s,b);
  const requests=[];
  async function perform(base){requests.push(base);if(base===a)throw Object.assign(Error('Lost'),{network:true});return 5}
  assert.equal(await connect(s,{action:'poll'},perform),5);assert.deepEqual(requests,[a,b]);
  await pair(s,b);requests.length=0;
  await assert.rejects(()=>connect(s,{action:'live',op:'call',phase:'Go'},perform),/Gateway changed/);
  assert.deepEqual(requests,[a]);
  assert.equal(s.route65.active,b);
 }finally{globalThis.fetch=old}
});
