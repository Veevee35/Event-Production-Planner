// Node 22+, jsdom, Python 3.10+. All identities, shows and storage are
// disposable. Use the actual desk forms, merge logic, HTTP and SQLite.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawn}=require('node:child_process'),{once}=require('node:events');
const {setTimeout:pause}=require('node:timers/promises');
const {JSDOM}=require('jsdom');
const start=[
  'import server,tempfile,threading',
  'from pathlib import Path',
  'with tempfile.TemporaryDirectory() as td:',
  '  with server.ProductionServer(("127.0.0.1",0),server.Handler) as srv:',
  '    srv.database=Path(td)/"rehearsal.db"',
  '    print(srv.server_port,server.init(srv.database,"Admin"),flush=True)',
  '    thread=threading.Thread(target=srv.serve_forever)',
  '    thread.start()',
  '    input()',
  '    srv.shutdown()',
  '    thread.join()'
].join('\n');
const windows=[],count=15,rows=f=>Array.from({length:count},(_,i)=>f(i));
const load=name=>fs.readFileSync(path.join(__dirname,'../ShowPlanner',name),'utf8');
const wait=async(fn,label)=>{
  for(let i=0;i<600;i++){
    if(fn())return;
    await pause(25);
  }
  throw Error('Timed out waiting for '+label+'. '+windows.map(w=>w.document.querySelector('#problem')?.textContent).filter(Boolean).join(' / '));
};
function rehearsal(){
  const stock=Array.from({length:100},(_,i)=>({key:'item'+i,name:'Fixture '+i,category:'Lighting',owned:150}));
  const shows=rows(i=>({id:'s'+i,name:'Stage '+i,venue:'Hall',notes:'',
    start:'2030-06-01T08:00',end:'2030-06-01T22:00',
    items:stock.map(p=>({key:p.key,qty:1,ordered:0})),
    events:rows(j=>({id:'call'+j,title:'Call '+j,start:'2030-06-01T09:00',end:'2030-06-01T10:00',
      type:'call',notes:'Reference for the field team. '.repeat(15)}))}));
  return {stock,shows,selected:'s0',warehouseZone:'America/Chicago'};
}
async function run(child){
  const [line]=await once(child.stdout,'data');
  const [port,key]=String(line).trim().split(' '),url='http://127.0.0.1:'+port;
  const api=async(action,data={})=>{
    const r=await fetch(url+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},
      body:JSON.stringify({action,...data})});
    const answer=await r.json();assert.ok(r.ok,answer.error);return answer;
  };
  const db=rehearsal(),size=Buffer.byteLength(JSON.stringify(db));
  await api('seed',{tag:'0',db});
  const users=await Promise.all(rows(i=>api('grant',{name:'Planner '+i,role:'planner',days:1})));
  const scripts=new Map();
  let uploads=0,bytes=0,stale=0,incremental=0,loads=0;
  const desks=rows(i=>{
    const w=new JSDOM(load('desk.html'),{runScripts:'outside-only',url:'http://127.0.0.1:'+(44080+i)+'/desk.html#test!calendar'}).window;
    windows.push(w);
    w.HTMLDialogElement.prototype.showModal=function(){this.setAttribute('open','')};
    w.HTMLDialogElement.prototype.close=function(){this.removeAttribute('open')};
    w.scrollTo=()=>{};w.TextEncoder=TextEncoder;w.structuredClone=structuredClone;w.confirm=()=>true;w.AbortController=AbortController;
    const d=w.document,q=sel=>d.querySelector(sel);
    const desk={w,q,ack:'',loseAck:false};
    w.fetch=async(uri,options)=>{
      if(['/api/desk/load','/api/desk/list'].includes(uri))return {ok:true,json:async()=>({tag:'local',projects:[],db:{shows:[],stock:[]}})};
      assert.equal(uri,url+'/api');
      const req=JSON.parse(options.body);
      const response=await fetch(uri,options);
      if(req.action==='save'){
        uploads++;bytes+=Buffer.byteLength(options.body);
        if(response.status===409)stale++;
        if(desk.loseAck&&response.ok){
          desk.loseAck=false;
          await response.text();
          throw Error('Simulated disconnect after commit');
        }
      }
      if(req.action==='load'){
        loads++;
        const result=await response.json();
        if(result.groups)incremental++;
        return {ok:response.ok,status:response.status,json:async()=>result};
      }
      return response;
    };
    for(const el of d.scripts){
      const file=new URL(el.src).pathname;
      if(!scripts.has(file))scripts.set(file,load(file));
      w.eval(scripts.get(file));
    }
    const accepted=w.TSAVServer.accepted;
    w.TSAVServer.accepted=(id,tag)=>{desk.ack=tag;accepted(id,tag)};
    desk.edit=(index,value)=>{
      q('#show').value='s'+index;q('#show').dispatchEvent(new w.Event('change'));
      q('#edit').click();
      const form=q('#modal form');
      if(value!=null)form.elements.notes.value=value;
      return form;
    };
    return desk;
  });
  await wait(()=>desks.every(({q})=>!q('#desk').hidden),'local startup');
  for(const [i,{q}] of desks.entries()){
    q('#server').click();
    const form=q('.sv-login');
    form.elements.origin.value=url;form.elements.key.value=users[i].key;form.requestSubmit();
  }
  await wait(()=>desks.every(({q})=>q('[data-sv="field"]')),'15 planner logins');
  // All forms open on precisely the same server revision before the first
  // save. No artificial client-side serialization, including across retries.
  const forms=desks.map((desk,i)=>{desk.q('#team').click();return desk.edit(i,'Setup '+i)});
  const began=performance.now();
  forms.forEach(form=>form.requestSubmit());
  await wait(()=>desks.every(({q})=>q('#sync').textContent.includes('saved')||!q('#problem').hidden),'concurrent writes');
  const elapsed=Math.round(performance.now()-began);
  for(const {q} of desks)assert.ok(q('#problem').hidden,q('#problem').textContent);
  const saved=await api('load');
  assert.equal(saved.tag,String(count+1));
  assert.equal(saved.db.selected,db.selected);
  assert.ok(saved.db.shows.every((s,i)=>s.notes==='Setup '+i));
  await wait(()=>desks.every(d=>d.ack===saved.tag),'all desks to synchronize');
  assert.ok(stale>=count-1,'The test must exercise real contention');
  assert.equal(loads-incremental,count,'Only sign-in should download complete documents');
  assert.ok(bytes<uploads*size/10,'Normal edits should use a fraction of a full upload');
  for(const [i,desk] of desks.entries()){
    const other=(i+1)%count;
    assert.equal(desk.edit(other).elements.notes.value,'Setup '+other);
    desk.q('#cancel').click();
  }
  console.log(count+' desks, '+size+' byte document, '+elapsed+' ms to save all simultaneous edits, '+stale+
    ' stale attempts merged, '+incremental+' incremental loads, '+Math.round(bytes/uploads)+' bytes per save request.');
  // The first copy has committed successfully. Lose its confirmation, then
  // retry after a reconnect without creating a duplicate revision.
  const [a,b]=desks;
  a.loseAck=true;a.edit(0,'First operator').requestSubmit();
  await wait(()=>!a.q('#problem').hidden,'lost response');
  const committed=await api('load');
  assert.equal(committed.db.shows[0].notes,'First operator');
  a.q('#retry').click();
  await wait(()=>a.ack===committed.tag&&a.q('#problem').hidden,'reconnect');
  assert.equal((await api('poll')).tag,committed.tag);
  await wait(()=>b.ack===committed.tag,'competing editor');
  const left=a.edit(1,'Left operator'),right=b.edit(1,'Right operator');
  left.requestSubmit();right.requestSubmit();
  await wait(()=>[a,b].some(d=>!d.q('#problem').hidden),'same-field conflict');
  const losing=[a,b].find(d=>!d.q('#problem').hidden);
  assert.match(losing.q('#problem').textContent,/Both operators edited .*notes/);
  assert.ok(losing.q('#recover'));
  const final=await api('load');
  assert.equal(Number(final.tag),Number(committed.tag)+1);
  assert.equal(final.db.shows[1].notes,losing===a?'Right operator':'Left operator');
  assert.equal(losing.edit(1).elements.notes.value,losing===a?'Left operator':'Right operator');
  console.log('Reconnected after a lost acknowledgment. Preserved the losing edit on a true conflict.');
  const third=desks[2];
  const edit=third.edit(2,'Replacement key edit');
  await api('revoke',{id:users[2].id});
  edit.requestSubmit();
  await wait(()=>third.q('#renew'),'expired or revoked key');
  third.q('#renew').click();
  const replacement=await api('grant',{name:'Replacement',role:'planner',days:1});
  const renew=third.q('#modal form');
  renew.elements.key.value=replacement.key;
  renew.requestSubmit();
  await wait(()=>third.q('#problem').hidden&&third.q('#sync').textContent.includes('saved'),'replacement key');
  assert.equal((await api('load')).db.shows[2].notes,'Replacement key edit');
  console.log('Recovered pending work after replacing a revoked desk key.');
}
const child=spawn('python',['-B','-c',start],{cwd:__dirname,windowsHide:true,stdio:['pipe','pipe','inherit']});
run(child).catch(e=>{console.error(e);process.exitCode=1}).finally(()=>{
  for(const w of windows)w.close();
  child.stdin.end('\n');
});
