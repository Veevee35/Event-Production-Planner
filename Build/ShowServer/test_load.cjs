// Mixed real HTTP and WebSocket rehearsal. Node 22+, ws and Python 3.10+.
// Always runs locally against a disposable database. Optional test cert/key
// environment variables use the same verified TLS setup as test_channels.py.
'use strict';
const assert=require('node:assert/strict');
const {spawn}=require('node:child_process');
const {once}=require('node:events');
const {setTimeout:pause}=require('node:timers/promises');
const {randomUUID}=require('node:crypto');
const WS=require('ws');
const script=`
import server, threading, tempfile, os, ssl
from pathlib import Path
with tempfile.TemporaryDirectory() as d:
    db=Path(d)/'load.sqlite3'
    key=server.init(db,'Show caller')
    server.upgrade(db)
    with server.connection(db) as conn, server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
        conn.execute("SELECT 1 FROM account").fetchone()
        host.database=db
        if os.environ.get('PLANNER_TEST_CERT'):
            ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(os.environ['PLANNER_TEST_CERT'],os.environ['PLANNER_TEST_KEY'])
            host.socket=ctx.wrap_socket(host.socket,server_side=True,do_handshake_on_connect=False)
        print(host.server_port,key,flush=True)
        t=threading.Thread(target=host.serve_forever)
        t.start()
        input_counts=''
        try: input_counts=input()
        finally:
            host.shutdown()
            t.join()
            expected=input_counts
            if expected:
                assert conn.execute('SELECT count(*) FROM reply').fetchone()[0]==int(expected)
                assert conn.execute('SELECT count(*) FROM report_summary').fetchone()[0]==int(expected)
            assert conn.execute('PRAGMA integrity_check').fetchone()[0]=='ok'
`;
const n=Number(process.env.PLANNER_USERS||15), rounds=Number(process.env.PLANNER_ROUNDS||24);
assert([3,6,9,12,15,25,50].includes(n));
const desks=Math.ceil(n/3);
const matrix=process.env.PLANNER_MATRIX||'all';
assert(['all','split','whisper','departments'].includes(matrix));
const all=matrix!=='split', whisper=matrix==='whisper', paired=whisper?n-n%2:0;
// Every person transmits. The director always calls all three channels.
// Each other person either listens and talks on all three, or listens on
// two and speaks on one. Overlapping routes must not duplicate any audio.
const routes=['Production','Audio','Lighting'];
const groups=['Production','Audio','Lighting','Video','Stage','Warehouse'];
// Everyone speaks in the department test. A director monitors and calls
// all departments. Each other operator talks and listens on their own bus.
const bus=i=>matrix==='departments'?
  {listen:i?[groups[i%groups.length]]:groups,talk:i?[groups[i%groups.length]]:groups}:!i||all?{listen:routes,talk:routes}:
  {listen:[routes[(i+1)%3],routes[i%3]],talk:[routes[i%3]]};
const hears=(i,j)=>whisper?i<paired&&j===(i^1):i!==j&&bus(i).listen.some(s=>bus(j).talk.includes(s));
assert(Number.isInteger(rounds)&&rounds>=6&&rounds<=600);
const now=()=>performance.now();
const latencies={api:[],chat:[],audio:[]},peers=[],sent=[],messages=new Map(),failures=[];
const direct=new Map();
if(whisper)latencies.privateText=[];
const wait=async(fn,label)=>{
  const end=now()+15000;
  while(!fn()){
    if(failures.length)throw Error(failures.join(', '));
    if(now()>end)throw Error('Timeout waiting for '+label);
    await pause(10);
  }
};
async function run(child){
  const [line]=await once(child.stdout,'data');
  const [port,key]=String(line).trim().split(' ');
  const origin=(process.env.PLANNER_TEST_CERT?'https':'http')+'://127.0.0.1:'+port;
  let live=false;
  const api=async(key,action,body={})=>{
    const start=now();
    const res=await fetch(origin+'/api',{method:'POST',signal:AbortSignal.timeout(10000),
      headers:{'Content-Type':'application/json',Authorization:'Bearer '+key},
      body:JSON.stringify({action,...body})});
    const answer=await res.json();
    assert.equal(res.status,200,action+' '+answer.error);
    if(live)latencies.api.push(now()-start);
    return answer;
  };
  const show='crew';
  const db={stock:[],shows:Array.from({length:40},(_,i)=>({id:i?'room'+i:show,name:'Rehearsal '+i,
    items:[],events:Array.from({length:30},(_,j)=>({id:'cue'+j,notes:'Stage directions. '.repeat(25)}))}))};
  let revision=await api(key,'seed',{tag:'0',db});
  const details={version:1,id:show,show:'Main room',venue:'Rehearsal',warehouse:'Shop',
    events:db.shows[0].events,trips:[],tasks:[],units:[],cables:[]};
  const {id:packet}=await api(key,'publish',{audience:'field',show,tag:revision.tag,details});
  const accounts=await Promise.all(Array.from({length:n},(_,i)=>api(key,'grant',
    {name:'Crew '+i,role:i<desks?'planner':i<2*n/3?'technician':'warehouse',days:1,show})));
  for(const [i,user] of accounts.entries()){
    const ws=new WS(origin.replace('http','ws')+'/channels',{origin,perMessageDeflate:false});
    const p={ws,send:msg=>ws.send(JSON.stringify(msg)),user,chat:[],audio:Array(n).fill(0)};
    peers.push(p);
    ws.on('error',e=>failures.push(e.message));
    ws.on('close',code=>{if(!p.leaving)failures.push('Peer '+i+' closed '+code)});
    ws.on('open',()=>p.send({type:'join',key:user.key,show,channel:'Production',direct:true}));
    ws.on('message',(data,binary)=>{
      if(binary){
        const index=data.readUInt32LE(4),j=data.readUInt32LE(8);
        assert.equal(data.length,644);
        assert.equal(data.readUInt32LE(0),peers[j].stream);
        assert(hears(i,j),'unexpected route '+j+' to '+i);
        assert.equal(index,p.audio[j]++,'gap or duplicate '+j+' to '+i+' frame '+index);
        latencies.audio.push(now()-sent[index*n+j]);return;
      }
      const m=JSON.parse(data);
      if(m.type==='ready')p.send({type:'route',...bus(i)});
      if(m.type==='error')failures.push(m.message);
      if(m.type==='roster'){
        p.stream=m.members.find(x=>x.id===user.id).stream;
        p.live=m.members.filter(x=>x.listen.length&&x.talk.length).length;
      }
      if(m.type==='message'){
        assert(messages.has(m.message.id),'private text leaked into a channel');
        p.chat.push(m.message.id);latencies.chat.push(now()-messages.get(m.message.id));
      }
      if(m.type==='whisper'){
        assert(i<paired&&m.peer===accounts[i^1].id,'call event visible outside the pair');
        if(m.state==='incoming')p.send({type:'whisper',op:'accept',call:m.call});
        if(m.state==='active')p.call=m.call;
        if(m.state==='ended'){p.ended=true;p.call=0}
      }
      if(m.type==='direct'){
        const d=direct.get(m.message.id);
        assert(d&&d.remaining.delete(i),'duplicate or wrong direct recipient');
        assert.equal(m.peer,accounts[i^1].id);
        assert.equal(m.message.user,accounts[d.sender].id);
        assert.equal(m.message.text,d.text);
        if(i!==d.sender)latencies.privateText.push(now()-d.at);
      }
    });
  }
  await wait(()=>peers.every(p=>p.live===n),'all microphones and listeners');
  // Every participant starts on the same three channels. One bystander
  // stays on all three in the 15-user case. Only a pair may hear each other.
  if(whisper){
    for(let i=0;i<paired;i+=2)peers[i].send({type:'whisper',op:'invite',peer:accounts[i+1].id});
    await wait(()=>peers.slice(0,paired).every(p=>p.call)&&peers.every(p=>p.live===n-paired),'accepted private calls');
    for(let i=0;i<paired;i+=2)assert.equal(peers[i].call,peers[i+1].call);
  }
  live=true;
  const start=now();
  let reports=0;
  const operations=async()=>{
    for(let r=0;r<rounds;r++){
      await pause(Math.max(0,start+500*r-now()));
      await Promise.all(peers.map(async(p,i)=>{
        if(i===0){
          revision=await api(p.user.key,'save',{...revision,changes:[[['shows',0,'events',0,'notes'],'Call '+r]]});
        }else if(i<desks)await api(p.user.key,(r+i)%4?'poll':'status',{show,delta:1});
        else if((r+i)%6===0){
          const report={id:randomUUID(),kind:'note',packet,note:'Standby '+r};
          await api(p.user.key,'reply',report);reports++;
          if(i===desks)await api(p.user.key,'reply',report);
        }else assert.equal((await api(p.user.key,'packet')).packet.id,packet);
        if((r+i)%4===0){
          const id=randomUUID();messages.set(id,now());
          p.send({type:'message',channel:'Production',id,text:'Ready '+r});
        }
        if(i<paired&&(r+i)%6===0){
          const id=randomUUID(),text='Private '+r+' from '+i;
          direct.set(id,{sender:i,text,remaining:new Set([i,i^1]),at:now()});
          p.send({type:'direct',peer:accounts[i^1].id,id,text});
        }
      }));
    }
  };
  const voice=async()=>{
    for(let i=0;i<25*rounds;i++){
      await pause(Math.max(0,start+20*i-now()));
      for(let j=0;j<n;j++){
        const offset=j<paired?4:0;
        const pcm=Buffer.alloc(640+offset,i%256);
        if(offset)pcm.writeUInt32LE(peers[j].call);
        pcm.writeUInt32LE(i,offset);pcm.writeUInt32LE(j,offset+4);
        sent.push(now());peers[j].ws.send(pcm);
      }
    }
  };
  await Promise.all([voice(),operations()]);
  if(whisper){
    await wait(()=>peers.slice(0,paired).every((p,i)=>p.audio[i^1]===25*rounds)&&
      [...direct.values()].every(d=>!d.remaining.size),'private audio and direct threads');
    for(let i=0;i<paired;i+=2)peers[i].send({type:'whisper',op:'end',call:peers[i].call});
    await wait(()=>peers.slice(0,paired).every(p=>p.ended),'call teardown');
  }
  // Stop sending without subscribing to extra departments while other
  // sockets are still flushing their final frames.
  for(const [i,p] of peers.entries())p.send({type:'route',listen:bus(i).listen,talk:[]});
  await wait(()=>peers.every((p,i)=>p.live===0&&p.chat.length===messages.size&&
    p.audio.every((count,j)=>count===(hears(i,j)?25*rounds:0))),'delivery');
  live=false;
  assert.deepEqual(failures,[]);
  for(const p of peers){assert.deepEqual(p.chat,peers[0].chat);assert.equal(new Set(p.chat).size,messages.size)}
  const final=await api(key,'load');
  assert.equal(final.db.shows[0].events[0].notes,'Call '+(rounds-1));
  assert.equal(Number(final.tag),rounds+1);
  const inbox=(await api(key,'status',{show})).inbox;
  assert.equal(inbox.length,Math.min(reports,100));
  child.reports=reports;
  const summary={users:n,tls:origin.startsWith('https'),durationMs:Math.round(now()-start),workspaceBytes:Buffer.byteLength(JSON.stringify(db)),
    matrix,revisions:rounds,reports,messages:messages.size,voiceFrames:sent.length,privateCalls:paired/2,directMessages:direct.size};
  for(const [name,list] of Object.entries(latencies)){
    list.sort((a,b)=>a-b);
    const ms=q=>+list[Math.ceil(q*list.length)-1].toFixed(1);
    summary[name]={count:list.length,p50ms:ms(.5),p95ms:ms(.95),p99ms:ms(.99),maxMs:ms(1)};
  }
  console.log(JSON.stringify(summary,null,2));
}
const child=spawn('python',['-B','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,windowsHide:true,stdio:['pipe','pipe','inherit']});
child.on('exit',code=>{if(code)process.exitCode=1});
run(child).catch(e=>{console.error(e);process.exitCode=1}).finally(()=>{
  peers.forEach(p=>{p.leaving=true;p.ws.close()});
  child.stdin.end(String(child.reports||'')+'\n');
});
