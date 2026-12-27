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
const n=15, rounds=Number(process.env.PLANNER_ROUNDS||24);
assert(Number.isInteger(rounds)&&rounds>=6&&rounds<=600);
const now=()=>performance.now();
const latencies={api:[],chat:[],audio:[]},peers=[],sent=[],messages=new Map(),failures=[];
const wait=async(fn,label)=>{
  const end=now()+8000;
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
    {name:'Crew '+i,role:i<5?'planner':i<10?'technician':'warehouse',days:1,show})));
  for(const [i,user] of accounts.entries()){
    const ws=new WS(origin.replace('http','ws')+'/channels',{origin,perMessageDeflate:false});
    const p={ws,send:msg=>ws.send(JSON.stringify(msg)),user,chat:[],audio:0};
    peers.push(p);
    ws.on('error',e=>failures.push(e.message));
    ws.on('close',code=>{if(!p.leaving)failures.push('Peer '+i+' closed '+code)});
    ws.on('open',()=>p.send({type:'join',key:user.key,show,channel:'Production'}));
    ws.on('message',(data,binary)=>{
      if(binary){
        const index=data.readUInt32LE(0);
        assert.equal(data.length,640);assert.equal(index,p.audio++);assert(i!==0);
        latencies.audio.push(now()-sent[index]);return;
      }
      const m=JSON.parse(data);
      if(m.type==='ready')p.send({type:'listen',on:true});
      if(m.type==='error')failures.push(m.message);
      if(m.type==='roster'){p.listening=m.members.filter(x=>x.listening).length;p.speaker=m.speaker}
      if(m.type==='message'){
        p.chat.push(m.message.id);latencies.chat.push(now()-messages.get(m.message.id));
      }
    });
  }
  await wait(()=>peers.every(p=>p.listening===n),'15 listeners');
  peers[0].send({type:'talk',on:true});
  await wait(()=>peers.every(p=>p.speaker===accounts[0].id),'floor');
  live=true;
  const start=now();
  let reports=0;
  const operations=async()=>{
    for(let r=0;r<rounds;r++){
      await pause(Math.max(0,start+500*r-now()));
      await Promise.all(peers.map(async(p,i)=>{
        if(i===0){
          revision=await api(p.user.key,'save',{...revision,changes:[[['shows',0,'events',0,'notes'],'Call '+r]]});
        }else if(i<5)await api(p.user.key,(r+i)%4?'poll':'status',{show,delta:1});
        else if((r+i)%6===0){
          const report={id:randomUUID(),kind:'note',packet,note:'Standby '+r};
          await api(p.user.key,'reply',report);reports++;
          if(i===6)await api(p.user.key,'reply',report);
        }else assert.equal((await api(p.user.key,'packet')).packet.id,packet);
        if((r+i)%4===0){
          const id=randomUUID();messages.set(id,now());
          p.send({type:'message',id,text:'Ready '+r});
        }
      }));
    }
  };
  const voice=async()=>{
    for(let i=0;i<25*rounds;i++){
      await pause(Math.max(0,start+20*i-now()));
      const pcm=Buffer.alloc(640,i%256);pcm.writeUInt32LE(i);
      sent.push(now());peers[0].ws.send(pcm);
    }
  };
  await Promise.all([voice(),operations()]);
  peers[0].send({type:'talk',on:false});
  await wait(()=>peers.every((p,i)=>p.speaker===null&&p.chat.length===messages.size&&(!i||p.audio===sent.length)),'delivery');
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
    revisions:rounds,reports,messages:messages.size,voiceFrames:sent.length};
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
