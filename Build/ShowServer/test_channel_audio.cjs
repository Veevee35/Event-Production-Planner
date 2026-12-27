// No audio devices, browser permissions or third-party packages are required.
'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
require('../ShowPlanner/channel-audio.js');
const Mixer=globalThis.TSAVRadioAudio;
function packet(stream,level){
  const buf=new ArrayBuffer(644),view=new DataView(buf);
  view.setUint32(0,stream,true);
  for(let i=0;i<320;i++)view.setInt16(4+2*i,level,true);
  return buf;
}
function render(mixer,length=320,input=null){
  const output=new Float32Array(length);
  mixer.process(input,output);
  return output;
}
function queue(mixer,id,a,b=a){
  mixer.receive(packet(id,a));
  mixer.receive(packet(id,b));
}
test('interleaved senders play simultaneously and retain independent positions',()=>{
  const m=new Mixer(16000,assert.fail);
  m.receive(packet(5,4096));
  m.receive(packet(0xF0000005,8192));
  m.receive(packet(0xF0000005,-8192));
  m.receive(packet(5,4096));
  assert.ok(render(m).every(s=>s===.375));
  assert.ok(render(m,160).every(s=>s===-.125));
  m.receive({drop:[0xF0000005]});
  assert.ok(render(m,160).every(s=>s===.125));
  assert.equal(m.streams.size,0);
});
test('fourteen remote microphones mix while local capture remains isolated',()=>{
  const sent=[],m=new Mixer(48000,(pcm,token)=>sent.push({pcm,token}));
  for(let id=0;id<14;id++)queue(m,id,24000);
  m.receive({token:123});
  const output=render(m,1920,new Float32Array(1920).fill(-.5));
  assert.ok(output.every(sample=>sample>.9&&sample<1));
  assert.equal(sent.length,2);
  for(const {token,pcm} of sent){
    assert.equal(token,123);
    assert.equal(pcm.byteLength,640);
    assert.ok(new Int16Array(pcm).every(v=>v===-16384));
  }
  assert.equal(m.streams.size,0);
  m.receive({token:0});
  render(m,1920,new Float32Array(1920).fill(1));
  assert.equal(sent.length,2);
});
test('silent open mics leave speech audible, a slow sender does not block the others',()=>{
  const m=new Mixer(16000,assert.fail);
  for(let id=0;id<12;id++)queue(m,id,0);
  queue(m,12,8192);
  m.receive(packet(13,2048));
  assert.ok(render(m).every(v=>v===.25));
  assert.ok(render(m).every(v=>v===.25));
  assert.ok(render(m).every(v=>v===.0625));
  assert.ok(render(m).every(v=>v===0));
  assert.equal(m.streams.size,0);
});
test('malformed frames are ignored, stale audio is bounded and clearing cannot unmute capture',()=>{
  const m=new Mixer(16000,assert.fail);
  m.receive(new ArrayBuffer(640));
  m.receive(new ArrayBuffer(645));
  assert.equal(m.streams.size,0);
  queue(m,1,1024);
  for(let i=0;i<10;i++)m.receive(packet(2,16384));
  queue(m,2,2048);
  assert.ok(render(m).every(v=>v===.09375));
  m.receive({clear:true});
  assert.ok(render(m,960,new Float32Array(960)).every(v=>v===0));
  assert.equal(m.streams.size,0);
});
test('one second of duplex audio has exactly 50 packets at each device rate',()=>{
  for(const rate of [8000,16000,44100,48000,96000]){
    let count=0;
    const m=new Mixer(rate,()=>count++);
    m.receive({token:1});
    m.receive(packet(1,-4096));
    for(let i=0;i<50;i++){
      m.receive(packet(1,-4096));
      const len=rate/50;
      const output=render(m,len,new Float32Array(len).fill(.5));
      assert.ok(output.every(s=>s===-.125));
      assert.equal(count,i+1);
    }
    assert.ok(render(m,rate/50).every(s=>s===-.125));
    assert.equal(m.streams.size,0);
  }
});
test('stereo gains, pan, a private return and a variable playback queue',()=>{
  const m=new Mixer(16000,assert.fail),l=new Float32Array(320),r=new Float32Array(320);
  m.receive({mix:[{id:1,left:1,right:0},{id:2,left:0,right:.25},{id:3,left:1,right:1,whisper:true}],buffer:3});
  for(let id=1;id<=4;id++)queue(m,id,8192);
  m.process(null,l,r);
  assert.equal(m.streams.size,3,'A muted source must not enter the playback queue');
  assert.ok(l.every(v=>v===0)&&r.every(v=>v===0));
  for(let id=1;id<=3;id++)m.receive(packet(id,8192));
  m.process(null,l,r);
  assert.ok(l.every(v=>v===.5)&&r.every(v=>v===.3125));
  m.receive({mix:[],buffer:1});
  assert.equal(m.streams.size,0);
  m.receive({mix:[{id:1,left:1,right:1}],buffer:1});
  m.receive(packet(1,8192));m.process(null,l,r);
  assert.ok(l.every(v=>v===.25)&&r.every(v=>v===.25));
});
test('priority ducks ordinary speakers, leaves Whisper dry and releases smoothly',()=>{
  const m=new Mixer(16000,assert.fail),l=new Float32Array(320),r=new Float32Array(320);
  m.receive({mix:[{id:1,left:1,right:0},{id:2,left:0,right:1,priority:true},{id:3,left:1,right:1,whisper:true}],buffer:1});
  for(let i=0;i<5;i++){
    for(let id=1;id<=3;id++)m.receive(packet(id,8192));
    m.process(null,l,r);
  }
  assert.ok(l.every(v=>v>.299&&v<.301)&&r.every(v=>v===.5));
  for(let i=0;i<40;i++){
    m.receive(packet(1,8192));m.process(null,l,r);
  }
  assert.ok(l.at(-1)>.248);
  assert.ok(r.every(v=>v===0));
});
test('IFB attenuates program audio only and recovers after the interruption',()=>{
  const m=new Mixer(16000,assert.fail);
  const l=new Float32Array(320),r=new Float32Array(320);
  m.receive({buffer:1,mix:[
    {id:1,program:true,left:1,right:0},{id:2,left:0,right:1},{id:3,ifb:true,left:0,right:1}
  ]});
  for(let i=0;i<10;i++){
    m.receive(packet(1,8192));m.receive(packet(2,8192));m.receive(packet(3,8192));m.process(null,l,r);
  }
  assert.ok(l.at(-1)>.049&&l.at(-1)<.051);
  assert.ok(r.every(v=>v===.5));
  for(let i=0;i<48;i++){
    m.receive(packet(1,8192));m.receive(packet(2,8192));m.process(null,l,r);
  }
  assert.ok(l.at(-1)>.249&&r.every(v=>v===.25));
});

test('native mic processing uses the correct press token, reduces echo and lifts quiet speech',()=>{
  const sent=[],m=new Mixer(16000,(pcm,id)=>sent.push([new Int16Array(pcm),id]));
  const l=new Float32Array(320),r=new Float32Array(320);
  const frame=(level,id=41)=>m.receive({nativePCM:new Int16Array(320).fill(level).buffer,token:id});
  m.receive({nativeOptions:{echo:true}});
  queue(m,1,12288);m.process(null,l,r);
  frame(6144);frame(8192,0);
  assert.equal(sent.length,1);
  assert.equal(sent[0][1],41);
  assert.ok(sent[0][0].every(v=>v===0));
  m.receive({nativeOptions:{noise:true}});frame(12);
  assert.ok(sent.at(-1)[0].every(v=>v<12));
  m.receive({nativeOptions:{agc:true}});
  for(let i=0;i<25;i++)frame(1024);
  assert.ok(sent.at(-1)[0].every(v=>v>2048&&v<=4096));
});
