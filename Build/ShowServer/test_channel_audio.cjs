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
