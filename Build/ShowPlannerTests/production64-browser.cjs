// Chromium against the actual desk markup and an isolated production service.
'use strict';
const {chromium}=require('playwright'),http=require('node:http'),assert=require('node:assert/strict');
const path=require('node:path'),fs=require('node:fs'),{once}=require('node:events'),{spawn}=require('node:child_process');
const script=`
import server, tempfile, threading
from pathlib import Path
with tempfile.TemporaryDirectory() as d, server.ProductionServer(('127.0.0.1',0),server.Handler) as h:
    h.database=Path(d)/'book.db'
    key=server.init(h.database,'Director')
    server.upgrade(h.database)
    t=threading.Thread(target=h.serve_forever)
    t.start()
    print(h.server_port,key,flush=True)
    try:input()
    finally:h.shutdown();t.join()
`;
const labels=['Upstage LED','Stage left camera','Stage right camera','Lectern','Confidence monitor','Playback rack','Audio desk','Front fill','Display stand','Backstage console'];
const stock=labels.map((name,i)=>({key:'s'+i,name,category:i===6||i===7?'Audio':'Video',location:'Zone '+(i+1),owned:6}));
const shows=['General session','Awards dinner','Leadership panel'].map((name,i)=>({
 id:'room'+i,name,venue:'Grand Ballroom',items:stock.map(x=>({key:x.key,qty:i+1,ordered:0})),
 events:['Crew call','Playback check','Doors','Opening film','Keynote','Audience questions'].map((title,j)=>({
  title,id:'e'+j,type:'call',start:'2027-05-07T'+(10+j)+':00',end:'2027-05-07T'+(10+j)+':25',location:'Main stage'})),
 start:'2027-05-0'+(7+i)+'T09:00',end:'2027-05-0'+(7+i)+'T21:00',
 budget:{revenue:8900+i*800,lines:[{id:'crew',category:'Labor',name:'Event crew',qty:7,hours:8+i,rate:62,ot:0,factor:1.5}]},
 result63:{plan:150,setup:145+i*12,late:i*5,incidents:2-i},
 production:{tasks:[],routes:[],power:[],cases:[],cables:[],checks:{},placement:stock.slice(i,9+i).map((p,j)=>({
  id:p.key,name:p.name,key:p.key,x:+p.key.slice(1),y:j<5?i*4:2,z:0,yaw:0,qty:1}))}
}));
const assets=stock.map((p,i)=>({id:p.key,key:p.key,barcode:'EPP-10'+i,serial:'X'+i,condition:'ready',location:'Shop',home:'Shop',showId:'',history:[],
 life63:{bought:'2024-02-01',hours:1000+i*1000,maxHours:10000,rate:110,value:1100+i*200,life:7}}));
let exported,opened,compete=false,shared;
let db={shows,stock,assets,selected:'room1'},tag=1;
const server=http.createServer(async(req,res)=>{
 const url=new URL(req.url,'http://127.0.0.1');
 if(url.pathname.startsWith('/api/')){
  let raw='';for await(const part of req)raw+=part;
  if(url.pathname==='/api/desk/team'){
   const command=JSON.parse(raw);
   if(command.action==='choose'){
    shared=structuredClone(db);
    shared.selected='room0';compete=true;
    return res.end(JSON.stringify({id:'shop',path:'Rehearsal'}));
   }
   if(command.action==='save'){
    if(compete){
     compete=false;
     shared.shows[0].venue='South hall';shared.shows[0].notes='Load at 07:30';tag++;
     return res.writeHead(409).end('{}');
    }
    assert.equal(command.tag,String(tag));
    shared=command.db;tag++;
   }
   return res.end(JSON.stringify({db:shared,tag:String(tag)}));
  }
  if(url.pathname==='/api/export'){exported=JSON.parse(JSON.parse(raw).text);return res.end(JSON.stringify({file:'Production-transfer.json'}))}
  if(url.pathname==='/api/pick')return res.end(JSON.stringify({text:JSON.stringify(exported)}));
  if(url.pathname==='/api/package'){opened=JSON.parse(raw).name;return res.end('{}')}
  if(url.pathname==='/api/desk/save'){db=JSON.parse(raw).db;tag++}
  res.setHeader('Content-Type','application/json');return res.end(JSON.stringify({db,tag:String(tag),projects:[]}));
 }
 const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
 if(!/^\/[\w.-]+\.(js|html|css)$/.test(url.pathname)||!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
const out=process.env.PLANNER64_IMAGES;
async function screen(p,name){
 if(out){await p.locator('#toast').waitFor({state:'hidden'});await p.screenshot({path:path.join(out,name+'64.png')})}
}
async function run(){
 const host=spawn('python',['-B','-u','-c',script],{cwd:process.env.PLANNER_TEST_KIT||path.join(__dirname,'../ShowServer'),windowsHide:true,stdio:['pipe','pipe','inherit']});
 let browser;
 try{
  const [raw]=await once(host.stdout,'data'),[port,key]=String(raw).trim().split(' ');
  const url='http://127.0.0.1:'+port;
  const post=async body=>{
   const res=await fetch(url+'/api',{method:'POST',headers:{'Authorization':'Bearer '+key,'Content-Type':'application/json'},body:JSON.stringify(body)});
   const data=await res.json();assert.equal(res.status,200,data.error);return data;
  };
  await post({action:'seed',tag:'0',db});
  await post({action:'studio',op:'issue',audience:'field',show:'room0',project:'A',title:'Plan A',sheet:{objects:[{name:'Riser',id:'r1',x:0,y:0,z:0,width:4,depth:3,height:1,yaw:0}]}});
  const errors=[];
  browser=await chromium.launch({headless:true});
  server.listen(0,'127.0.0.1');await once(server,'listening');
  const p=await browser.newPage({viewport:{width:1440,height:910}}),m=await browser.newPage({viewport:{width:430,height:860}});
  for(const page of [p,m]){page.setDefaultTimeout(6000);page.on('pageerror',e=>{console.error(e);errors.push(e.message)})}
  const q=await browser.newPage({viewport:{width:1430,height:940}});
  const backup=await post({action:'grant',name:'Standby director',role:'planner',days:1});
  for(const [client,secret] of [[m,key],[q,backup.key]]){
   client.setDefaultTimeout(14000);
   client.on('dialog',d=>d.accept());
   await client.goto(url);await client.fill('#key',secret);await client.click('#login button');
   await client.waitForSelector('.cp-list time');await client.click('[data-page="Show caller"]');
   await client.waitForSelector('[data-lv=add] input[name=title]');
  }
  await m.setViewportSize({width:1430,height:940});
  await m.fill('[data-lv=add] input[name=title]','Roll opening film');
  await m.click('[data-lv=add] .lv-row > button:first-of-type');
  await q.locator('[data-lv=upcoming]').getByText(/Roll opening film/).first().waitFor();
  await m.click('[data-live="caller64:pair"]');
  await q.waitForSelector('[data-live="caller64:take"]');
  await screen(q,'Standby');
  await q.click('[data-live="caller64:take"]');
  await m.waitForSelector('[data-live="caller64:take"]');
  assert.equal(await m.locator('[data-live=Standby]:visible').count(),0);
  await q.click('[data-live=Standby]');
  await q.click('[data-live=Go]');
  await m.locator('[data-lv=call]').getByText(/Roll opening film/).first().waitFor();
  for(let i=0;i<4;i++)await post({action:'station',station:{id:String(i).repeat(36),build:'6.4.0',kind:['Design','Operations','Design','Operations'][i],cpu:[11,6,24,5][i],ram:1100+i*345,free:17000-i*101,processor:'Demo workstation',gpu:'Display adapter',fps:60,rtt:8+i,missing:i===2?1:0,files:4,scope:i%2?'Workspace':'Stage A',revision:[24,1,22,1][i],pending:i===2?1:0,sync:'Connected',gpuMs:7+i,...(i===2?{direction:'Download',progress:62}:{})}});
  await m.click('[data-page="Workstations"]');await m.waitForSelector('#companion table tbody tr');
  assert.match(await m.innerText('#companion'),/Mismatch/);await screen(m,'Inspector');
  console.log('Checked takeover and station mismatch.');
  await p.goto('http://127.0.0.1:'+server.address().port+'/desk.html#mock!calendar');
  const tab=async(group,id)=>{await p.click('[data-tabs^="'+group+'"]');await p.click('#'+id);await p.waitForSelector('.tour64')};
  const cmd=k=>p.locator('.tour64').getByRole('button',{name:k,exact:true}).first().click();
  const fill=async data=>{for(const [k,v] of Object.entries(data))await p.fill('#modal [name='+k+']',String(v))};
  const save=async()=>{await p.click('#modal [type=submit]');await p.waitForSelector('#modal',{state:'hidden'});await p.waitForSelector('#sync:has-text("Saved locally")')};
  await tab('calendar','tour64');await cmd('New tour');await fill({name:'Leadership forum'});await save();
  await cmd('Add stop');await fill({route:'Minneapolis to Madison',travel:260,notes:'Ground support at this stop'});await save();
  await cmd('Add stop');await fill({route:'Madison to Chicago',travel:170,notes:'Reduce apron depth'});await save();
  await screen(p,'Tour');await cmd('Review gear');await save();
  await tab('calendar','venues64');await cmd('Register venue');await fill({name:'Grand Ballroom',room:'120 × 80 ft · 22 ft ceiling',power:'Company switch by stage left',loading:'Dock 2 · use service corridor',rigging:'House plot / issue 03',notes:'Allow 40 minutes to reset tables.',contacts:'Event services · front desk'});await save();
  await cmd('Link booking');await save();await screen(p,'Venues');
  await tab('calendar','rider64');await cmd('Paste rider');
  await fill({text:'Video | Stage monitors | 3 | Confidence monitor\nAudio | Delay speaker | 2 | Front fill\n[Stage]\nProvide lectern light\n[Lighting]\nTwo warm side lights'});await save();
  await cmd('Assign task');await fill({who:'Video lead'});await save();await screen(p,'Rider');
  await tab('budget','margin64');
  for(const option of [{name:'Extra day',daily:650,days:1},{name:'Ground support',equipment:1450,transport:240},{name:'Extended call',people:8,ot:2,rate:62}]){
   await cmd('New scenario');await fill(option);await save();
  }
  await screen(p,'Margin');await tab('server','package64');await screen(p,'Package');
  await cmd('Create package');await p.waitForTimeout(250);
  assert.equal(opened,'Production-transfer.json');await cmd('Import booking');await save();
  await p.reload();await tab('budget','margin64');assert.match(await p.innerText('.tour64'),/Extended call/);
  assert.equal(db.shows.length,4);assert.equal(db.shows[3].start,'');assert.equal(db.venues64.length,1);assert.equal(db.tours64[0].stops.length,3);
  await p.click('[data-tabs^="server"]');await p.click('#openTeam');
  await p.click('[data-team=choose]');await p.click('#modal [type=submit]');
  await p.waitForSelector('[data-team=leave]');
  await p.click('#edit');await fill({venue:'North hall',notes:'Load at 07:00'});await p.click('#modal [type=submit]');
  await p.getByRole('button',{name:'Resolve fields'}).click();
  await p.check('[name=v0][value=local]');await p.check('[name=v1][value=shared]');await screen(p,'Resolve');
  await p.click('#modal [type=submit]');
  await p.waitForSelector('#problem',{state:'hidden'});
  await p.waitForFunction(()=>document.querySelector('#sync').textContent==='Shared / saved');
  assert.equal(shared.shows[0].notes,'Load at 07:30');assert.equal(shared.shows[0].venue,'North hall');
  assert.deepEqual(errors,[]);console.log('All five Operations tools, import, save, reopen and resolution passed.');
 }finally{await browser?.close();host.stdin.end('\n');server.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
