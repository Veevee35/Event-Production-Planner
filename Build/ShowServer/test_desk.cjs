// Integration smoke test. Run with Node 22+, jsdom and Python 3.10+.
// Real local HTTP server and temporary SQLite. Emulate the native room host
// and IndexedDB storage since jsdom has neither.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawn}=require('node:child_process'),{once}=require('node:events');
const {JSDOM}=require('jsdom');
const load=name=>fs.readFileSync(path.join(__dirname,name),'utf8');
const script=[
  'import server,tempfile,threading',
  'from pathlib import Path',
  'with tempfile.TemporaryDirectory() as td:',
  '  with server.ProductionServer(("127.0.0.1",0),server.Handler) as srv:',
  '    srv.database=Path(td)/"desk.db"',
  '    print(srv.server_port,server.init(srv.database,"Admin"),flush=True)',
  '    thread=threading.Thread(target=srv.serve_forever)',
  '    thread.start()',
  '    input()',
  '    srv.shutdown()',
  '    thread.join()'
].join('\n');
const windows=[];
function makeWindow(html,origin){
  const w=new JSDOM(load(html),{runScripts:'outside-only',url:origin}).window;
  windows.push(w);
  w.HTMLDialogElement.prototype.showModal=function(){this.setAttribute('open','')};
  w.HTMLDialogElement.prototype.close=function(){this.removeAttribute('open')};
  w.scrollTo=()=>{};w.TextEncoder=TextEncoder;w.structuredClone=structuredClone;w.confirm=()=>true;w.AbortController=AbortController;
  return w;
}
function deviceStore(rows){
  const write=value=>{rows.set(value.id,structuredClone(value));return {}};
  const data={index:()=>({getAll:id=>({result:[...rows.values()].filter(x=>x.owner===id)})}),
    add:write,put:write,delete:id=>{rows.delete(id);return {}}};
  const db={close(){},transaction(){const t={objectStore:()=>data};queueMicrotask(()=>t.oncomplete());return t}};
  return {open(){const r={result:db};queueMicrotask(()=>r.onsuccess());return r}};
}
const wait=async (fn,label)=>{
  for(let i=0;i<320;i++){
    if(fn())return;
    await new Promise(resolve=>setTimeout(resolve,25));
  }
  throw Error('Timeout waiting for '+label+' / '+windows.map(w=>[...w.document.querySelectorAll('output,#status,.sv-status,#problem,#toast')].map(e=>e.textContent).join('/')).join(' '));
};
const modal=(d)=>d.querySelector('dialog[open] form');
const ready=(d)=>d.getElementById('sync').textContent.includes('saved')&&!d.querySelector('dialog[open]');
async function run(server){
  const [first]=await once(server.stdout,'data');
  const [port,key]=String(first).trim().split(' '),origin='http://127.0.0.1:'+port;
  const api=async(token,action,p={})=>{
    const response=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+token,'Content-Type':'application/json'},body:JSON.stringify({action,...p})});
    const body=await response.json();
    assert.equal(response.status,200,body.error);return body;
  };
  const w=makeWindow('../ShowPlanner/desk.html','http://127.0.0.1:44081/desk.html#test!calendar');
  const d=w.document,q=sel=>d.querySelector(sel),click=k=>q('[data-sv="'+k+'"]').click();
  const show={id:'demo',name:'Studio rehearsal',venue:'Hall',start:'2030-06-01T08:00',end:'2030-06-05T00:00',
    items:[],events:[],production:{cases:[],cables:[],routes:[],power:[],tasks:[{id:'prep',name:'Set stage',done:false,requires:[]}]}};
  const db={selected:'demo',shows:[show,{...structuredClone(show),id:'satellite',name:'Satellite'}],
    stock:[{key:'cam',name:'Last camera',category:'Video',owned:1,reserved:0,service:0}],warehouseZone:'America/Chicago'};
  w.fetch=(url,opts)=>{
    if(url===origin+'/api')return fetch(url,opts).catch(err=>{console.error(err.message);throw err});
    if(url==='/api/desk/load'||url==='/api/desk/list')return Promise.resolve({ok:true,json:async()=>structuredClone({tag:'1',db,projects:[]})});
    throw Error('Unexpected native call '+url);
  };
  for(const el of d.scripts){
    if(el.src.endsWith('desk.js'))show.proposal={...w.TSAVBusiness.blankQuote(),client:'Demo venue',
      lines:[{id:'one',name:'Stage',detail:'One deck',qty:1,price:100,option:'included',tier:-1}]};
    w.eval(load('../ShowPlanner'+new URL(el.src).pathname));
  }
  await wait(()=>!q('#desk').hidden,'desk');
  q('#server').click();
  const form=q('form.sv-login');
  form.elements.origin.value=origin;form.elements.key.value=key;form.elements.seed.checked=true;
  form.requestSubmit();
  await wait(()=>q('[data-sv="field"]'),'server');
  const health=q('.sv-health');
  health.open=true;
  await wait(()=>q('.sv-health-grid'),'administrator dashboard');
  assert.ok(health.textContent.includes('Server CPU'));
  assert.ok(health.textContent.includes('Admin'));
  assert.ok(!health.textContent.includes(key));
  health.open=false;
  const grant=async role=>{
    click('add');
    const f=modal(d);f.elements.name.value='Test '+role;f.elements.role.value=role;f.requestSubmit();
    await wait(()=>d.querySelector('input[readonly]'),'new key');
    const secret=q('input[readonly]').value;
    q('#cancel').click();return secret;
  };
  const tech=await grant('technician'),client=await grant('client'),office=await grant('planner');
  click('field');modal(d).requestSubmit();
  await wait(()=>ready(d)&&q('[data-sv="field"]').textContent.includes('Update'),'field publishing');
  const field=(await api(tech,'packet')).packet;
  const mobile=makeWindow('portal.html',origin),phone=mobile.document,stored=new Map();
  let offline=false;
  mobile.indexedDB=deviceStore(stored);
  mobile.fetch=(url,opts)=>offline?Promise.reject(Error('Offline')):fetch(new URL(url,origin),opts);
  mobile.eval(load('../ShowPlanner/stations63.js'));
  mobile.eval(load('portal.js'));phone.getElementById('key').value=tech;phone.querySelector('form').requestSubmit();
  await wait(()=>phone.querySelector('[data-index]'),'phone login');
  offline=true;
  phone.querySelector('[data-index]').click();modal(phone).requestSubmit();
  await wait(()=>phone.getElementById('queue').textContent.includes('unavailable'),'pending report');
  assert.equal(stored.size,1);
  assert.equal((await api(key,'status',{show:'demo'})).inbox.length,0);
  // The server recovers without an OS network change. A field page
  // must retry even when the browser never sends an online event.
  offline=false;
  await wait(()=>stored.size===0,'delayed upload');
  click('reload');await wait(()=>q('[data-sv="review0"]'),'inbox');
  click('review0');assert.equal(modal(d).elements.action.value,'Applied');modal(d).requestSubmit();
  await wait(()=>ready(d)&&q('[data-sv="client"]'),'review');
  const checked=await api(key,'load');assert.equal(checked.db.shows[0].production.tasks[0].done,true);
  click('client');modal(d).elements.design.value='A rehearsal room';modal(d).requestSubmit();
  await wait(()=>ready(d)&&d.querySelector('.sv-inbox')?.textContent.includes('Pending'),'review publishing');
  const p=makeWindow('portal.html',origin);
  p.fetch=(url,opts)=>fetch(new URL(url,origin),opts);
  p.eval(load('../ShowPlanner/stations63.js'));
  p.eval(load('portal.js'));
  p.document.getElementById('key').value=client;
  p.document.querySelector('form').requestSubmit();
  await wait(()=>p.document.querySelector('[data-decision=Approved]'),'portal recipient');
  assert.equal(p.document.querySelector('.total').textContent,'$100.00');
  p.document.querySelector('[data-decision=Approved]').click();
  await wait(()=>p.document.getElementById('panel').textContent.includes('Approved'),'approval');
  click('reload');
  await wait(()=>d.querySelector('.sv-inbox')?.textContent.includes('Approved'),'decision');
  const updated=(await api(key,'load')).db.shows[0];
  assert.equal(w.TSAVServer.approved(updated).amount,100);
  const snapshot=(await api(key,'load')).db;
  assert.ok(w.TSAVImpact.review(snapshot,snapshot.shows[0]).roots.some(r=>r.key==='approval'));
  updated.proposal.lines[0].price=125;
  assert.equal(w.TSAVServer.approved(updated),null);
  assert.equal(w.TSAVServer.pending(updated),true);
  const desk2=makeWindow('../ShowPlanner/desk.html','http://127.0.0.1:44082/desk.html#test!calendar');
  desk2.fetch=w.fetch;
  const d2=desk2.document;
  for(const el of d2.scripts)desk2.eval(load('../ShowPlanner'+new URL(el.src).pathname));
  await wait(()=>!d2.getElementById('desk').hidden,'second desk');
  d2.getElementById('server').click();
  const login=d2.querySelector('.sv-login');
  login.elements.origin.value=origin;login.elements.key.value=office;login.requestSubmit();
  await wait(()=>d2.querySelector('[data-sv="field"]'),'planner role');
  assert.equal(d2.querySelector('[data-sv="add"]'),null);
  d2.getElementById('show').value='satellite';d2.getElementById('show').dispatchEvent(new desk2.Event('change'));
  for(const doc of [d,d2]){
    doc.getElementById('inventory').click();
    doc.querySelector('button[data-item]').click();
    modal(doc).elements.qty.value='1';
  }
  modal(d).requestSubmit();
  await wait(()=>ready(d),'first equipment save');
  modal(d2).requestSubmit();
  await wait(()=>!d2.getElementById('problem').hidden,'second desk reservation conflict');
  assert.match(d2.getElementById('problem').textContent,/Shared stock changed/);
  assert.equal((await api(key,'load')).db.shows.filter(row=>row.items.some(i=>i.qty===1)).length,1);
  q('#server').click();
  click('leave');await wait(()=>q('.sv-login'),'return local');
  assert.equal(db.shows[0].production.tasks[0].done,false);
  console.log('Two conflicting desks, role keys, offline report retry, task receipt, publication, approval, invalidation and isolation passed.');
}
const child=spawn('python',['-B','-c',script],{cwd:__dirname,windowsHide:true,stdio:['pipe','pipe','inherit']});
run(child).catch(error=>{console.error(error);process.exitCode=1}).finally(()=>{
  windows.forEach(w=>w.close());child.stdin.end('\n');
});
