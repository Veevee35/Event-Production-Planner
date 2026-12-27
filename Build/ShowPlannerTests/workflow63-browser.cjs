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
let db={shows,stock,assets,selected:'room1'},tag=1;
const server=http.createServer(async(req,res)=>{
 const url=new URL(req.url,'http://127.0.0.1');
 if(url.pathname.startsWith('/api/')){
  let raw='';for await(const part of req)raw+=part;
  if(url.pathname==='/api/desk/save'){db=JSON.parse(raw).db;tag++}
  res.setHeader('Content-Type','application/json');return res.end(JSON.stringify({db,tag:String(tag),projects:[]}));
 }
 const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
 if(!/^\/[\w.-]+\.(js|html|css)$/.test(url.pathname)||!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
const out=process.env.PLANNER63_IMAGES;
async function screen(p,name){
 if(out){await p.locator('#toast').waitFor({state:'hidden'});await p.screenshot({path:path.join(out,name+'63.png')})}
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
  await m.goto(url);await m.fill('#key',key);await m.click('#login button');
  await m.waitForSelector('.cp-list time');await screen(m,'Companion');
  const page=t=>m.click('[data-page="'+t+'"]');
  await page('Inventory');await m.fill('[data-filter]','Lectern');assert.equal(await m.locator('[data-stock] article').count(),1);
  await page('Drawing');await m.click('[data-plane="3D"]');await m.waitForSelector('[data-view] svg');
  await page('Show caller');await m.waitForSelector('[data-lv=add] input[name=title]');
  await m.fill('[data-lv=add] input[name=title]','House to half');await m.click('[data-lv=add] button[type=submit], [data-lv=add] .lv-row > button:first-of-type');
  await m.locator('[data-lv=upcoming]').getByText(/House to half/).first().waitFor();
  await m.setViewportSize({width:1300,height:760});
  for(let i=0;i<4;i++)await post({action:'station',station:{id:String(i).repeat(36),build:'6.3.0',kind:['Design','Operations','Design','Operations'][i],cpu:[11,6,24,5][i],ram:1100+i*345,free:17000-i*101,processor:'Demo workstation',gpu:'Test display adapter',fps:60,rtt:8+i,missing:i===2?1:0,files:4,sync:'Connected',gpuMs:7+i}});
  await page('Workstations');await m.waitForSelector('#companion table tbody tr');await screen(m,'Stations');
  await m.selectOption('[data-room]','room1');await page('Schedule');await m.waitForSelector('.cp-list time');
  await m.click('#exit');assert.equal(await m.locator('#companion').innerHTML(),'');
  console.log('Mobile booking, schedule, filtered stock, drawing, live cue, readiness and signout passed.');
  await p.goto('http://127.0.0.1:'+server.address().port+'/desk.html#mock!calendar');
  const tab=async(group,id)=>{await p.click('[data-tabs^="'+group+'"]');await p.click('#'+id);await p.waitForSelector('.wf63')};
  const cmd=k=>p.click('[data-wf="'+k+'"]');
  const save=async()=>{await p.click('#modal [type=submit]');await p.waitForSelector('#modal',{state:'hidden'});await p.waitForSelector('#toast',{state:'hidden'})};
  await tab('fleet','flip63');await cmd('set');await save();await screen(p,'Turnaround');
  await tab('server','standards63');await cmd('new');await p.fill('#modal [name=rate]','62');await p.check('#modal [name=gear]');await save();
  await screen(p,'Standards');await cmd('apply0');await save();
  assert.equal(db.shows.filter(r=>r.spec63).length,1);
  await tab('inventory','lifecycle63');await cmd('meter0');await p.fill('#modal [name=hours]','8800');await save();await screen(p,'Lifecycle');
  await tab('budget','scores63');await cmd('result0');await p.fill('#modal [name=setup]','167');await save();
  await p.reload();await tab('budget','scores63');assert.match(await p.innerText('.wf63'),/167/);await screen(p,'Scores');
  assert.ok(db.assets.some(a=>a.life63.hours===8800));assert.ok(db.shows.some(s=>s.flip63));
  assert.deepEqual(errors,[]);console.log('All four workflow tabs passed save, changes and reopen.');
 }finally{await browser?.close();host.stdin.end('\n');server.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
