// Exercise the native capture adapter without a physical audio device.
'use strict';
const {test}=require('node:test'),assert=require('node:assert/strict');
const {readFileSync}=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const script=readFileSync(path.join(__dirname,'../ShowPlanner/desktop-mic.js'),'utf8');
const tick=()=>new Promise(resolve=>setImmediate(resolve));
function bridge(){
  const timers=new Set(),calls=[],audio=[],failures=[];
  const window={};
  vm.runInNewContext(script,{window,atob,Uint8Array,setInterval(fn){timers.add(fn);return fn},clearInterval(fn){timers.delete(fn)}});
  const mic=window.TSAVNativeMic;
  let generation=0,request;
  mic.init(async(path,payload)=>{
    assert.equal(path,'microphone');
    calls.push({...payload});
    if(payload.action==='open')return {id:'mic'+(++generation)};
    return request?.(payload)||{};
  });
  const open=()=>mic.open(frame=>audio.push(frame),()=>failures.push('unavailable'));
  return {mic,open,audio,calls,failures,timers,handler(fn){request=fn}};
}
const frames=[Buffer.alloc(640,17).toString('base64')];
test('adapter accepts only matching stream, press and live session',async()=>{
  const {mic,open,audio,calls,timers}=bridge();
  const a=await open();
  assert.equal(a.native,true);assert.equal(a.enabled,false);
  await assert.rejects(open(),/busy/);
  mic.receive('mic1',0,frames);
  a.enabled=true;a.enabled=true;
  mic.receive('mic2',1,frames);
  mic.receive('mic1',1,frames);
  a.enabled=false;
  mic.receive('mic1',1,frames);
  a.enabled=true;
  mic.receive('mic1',1,frames);
  mic.receive('mic1',2,frames);
  a.stop();a.stop();
  mic.receive('mic1',2,frames);
  const b=await open();
  b.enabled=true;
  mic.receive('mic1',1,frames);mic.receive('mic2',1,frames);
  b.stop();await tick();
  assert.equal(timers.size,0);
  assert.deepEqual(calls.map(c=>c.action==='state'?c.press:c.action),['open',1,0,2,'close','open',1,'close']);
  assert.equal(audio.length,3);
  assert.ok(audio.every(f=>Buffer.from(f).equals(Buffer.alloc(640,17))));
});
test('closing during a state request serializes reopen and ignores a late error',async()=>{
  const {mic,open,audio,handler,calls,failures,timers}=bridge();
  const a=await open();
  let reject;
  handler(p=>p.action==='state'?new Promise((_,r)=>{reject=r}):null);
  a.enabled=true;await tick();
  a.stop();
  const next=open();await tick();
  assert.deepEqual(calls.map(c=>c.action),['open','state']);
  mic.receive('mic1',1,frames);
  reject(Error('Device removed'));
  const b=await next;
  assert.deepEqual(calls.map(c=>c.action),['open','state','close','open']);
  assert.equal(failures.length,0);
  assert.equal(audio.length,0);
  b.stop();await tick();assert.equal(timers.size,0);
});
test('failure of a live native heartbeat stops capture and reports once',async()=>{
  const {mic,open,audio,handler,calls,failures,timers}=bridge();
  const a=await open();
  a.enabled=true;await tick();
  handler(p=>{if(p.action==='state')throw Error('No input')});
  for(const refresh of timers)refresh();
  await tick();
  mic.receive('mic1',1,frames);
  assert.equal(a.enabled,false);
  assert.equal(timers.size,0);
  assert.equal(audio.length,0);
  assert.equal(failures.length,1);
  assert.equal(calls.at(-1).action,'close');
});
test('device index and OS label are carried together with no command override',async()=>{
  const {mic,calls,handler}=bridge();
  handler(p=>p.action==='devices'?{devices:[{index:2,label:'Headset'}]}:{});
  const [device]=await mic.devices();
  const capture=await mic.open(assert.fail,assert.fail,{...device,action:'close'});
  assert.deepEqual(calls,[{action:'devices'},{action:'open',index:2,label:'Headset'}]);
  capture.stop();
});
