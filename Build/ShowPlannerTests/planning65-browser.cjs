// Chromium with real desk modules, a disposable schedule and a simulated Windows host.
'use strict';
const {chromium}=require('playwright'),http=require('node:http'),assert=require('node:assert/strict');
const path=require('node:path'),fs=require('node:fs'),{once}=require('node:events');
const planner=require('../ShowPlanner/planning65');
const out=process.env.PLANNER65_PLANNING_IMAGES;
const uid=()=>crypto.randomUUID();
const product=(key,name,owned,cost,power,width,setup,category='Lighting')=>({key,name,category,owned,setup65:setup,
 spec:{family:category==='Lighting'?'Wash':'HD',io:category==='Lighting'?'DMX':'SDI',weight:7,power,width,depth:400,height:260,output:95,cost}});
const stock=[
 product('wash','Stage wash',25,65,230,420,10),product('spare','Compact wash',12,39,110,250,6),product('tour','Touring wash',10,48,160,300,3),
 product('cam','Studio camera',5,215,90,220,18,'Video'),product('move','Remote camera',2,145,40,190,9,'Video')
];
const shows=['Partner forum','Investor summit','Leadership day','Spring summit','General session'].map((name,i)=>{
 const day='2024-06-0'+(i+1),start=i===4?'2027-02-08T08:00':day+'T08:00';
 const b={...planner.defaults({}),name,start,venue:'Central Hall',lead:'Crew lead',guests:200+10*i};
 const s=planner.draft({stock,shows:[]},b,uid).show;
 s.id='room'+i;s.items=[{key:'wash',qty:16,ordered:i===1?2:0},{key:'cam',qty:2,ordered:0}];
 s.budget={revenue:11500,lines:[{id:'labor',category:'Labor',qty:6,rate:45,hours:8,ot:0,factor:1.5,name:'Crew'}]};
 if(i!==4){
  s.result63={plan:140,setup:[150,140,164,158][i],late:4,incidents:0};
  s.timecards=Array.from({length:6},(_,j)=>({id:'c'+j,person:'Operator '+j,role:'Crew',zone:'UTC',start:day+'T08:00',end:day+'T'+(16+i)+':00',breaks:[],deduct:0,threshold:8,factor:1.5,rate:45,note:''}));
  s.actuals={prepared:'Producer',notes:'Verified',revenue:11500,costs:{Equipment:4500+200*i,Transportation:500,Hotel:0,'Per diem':100,'Cross-rental':0,Other:160}};
  s.closeoutChecks=[{id:JSON.stringify(['Invoice','No client invoice','Issue an invoice or identify the external settlement.',11500,11500]),title:'No client invoice',by:'Producer',reason:'Paid externally',at:day+'T21:00Z'}];
 }
 for(const [k,r] of s.roster.entries()){r.name='Operator '+(k+1);r.contact='Synthetic number';r.status='accepted'}
 s.production.placement=Array.from({length:19},(_,j)=>({id:'device'+j,key:j<16?'wash':'cam',name:j<16?'Light '+(j+1):'Camera '+(j-15),x:j<16?j%8*3-10.5:(j-17)*8,y:j<16?10-Math.floor(j/8)*6:-9,z:j<16?5:1.8,yaw:0,qty:1}));
 s.production.cables=[['Camera 1','Switcher 1'],['Camera 2','Switcher 2'],['Graphics A','Switcher 3'],['Switcher PGM','Main wall'],['Switcher AUX','Confidence']].map(([from,to],j)=>({id:'S0'+(j+1),from,to,media:'SDI',signal:'Video',department:'Video'}));
 return s;
});
let db={stock,shows,selected:'room4'},revision=1,exported='',builds=[];
const server=http.createServer(async(req,res)=>{
 const url=new URL(req.url,'http://127.0.0.1');
 if(url.pathname.startsWith('/api/')){
  let raw='';for await(const part of req)raw+=part;
  const body=raw?JSON.parse(raw):{};
  if(url.pathname==='/api/export'){exported=body.text;return res.end(JSON.stringify({file:body.name}))}
  if(url.pathname==='/api/build65'){builds.push(body);return res.end(JSON.stringify({ok:true,message:'Conference layout',stageWidthCm:731.52,stageDepthCm:243.84}))}
  if(url.pathname==='/api/desk/save'){db=body.db;revision++}
  return res.end(JSON.stringify({db,tag:String(revision),projects:[]}));
 }
 const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
 if(!/^\/[\w.-]+\.(js|html|css)$/.test(url.pathname)||!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
async function run(){
 let p,browser;
 const errors=[];
 try{
  browser=await chromium.launch();
  server.listen(0,'127.0.0.1');await once(server,'listening');
  p=await browser.newPage({viewport:{width:1500,height:1040}});p.setDefaultTimeout(4500);
  p.on('pageerror',e=>{console.error(e);errors.push(e.message)});
  await p.goto('http://127.0.0.1:'+server.address().port+'/desk.html#token!calendar');
  const tab=async id=>{
   await p.click('[data-tabs~="'+id+'"]');await p.click('#'+id);await p.waitForSelector('.plan65');
  };
  const cmd=label=>p.locator('.plan65').getByRole('button',{name:label,exact:true}).first().click();
  const fill=async data=>{for(const [k,v] of Object.entries(data))await p.fill('#modal [name='+k+']',String(v))};
  const save=async()=>{await p.click('#modal [type=submit]');await p.waitForSelector('#modal',{state:'hidden'});await p.waitForSelector('#sync:has-text("Saved locally")')};
  const screen=async title=>{
   if(out){await p.waitForSelector('#toast',{state:'hidden',timeout:7000});await p.screenshot({path:path.join(out,title+'65.png')})}
   assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+2),'Desktop overflow in '+title);
  };
  await tab('builder65');await cmd('Edit brief');await fill({name:'Leadership forum',budget:13500,guests:280,start:'2027-03-04T09:00'});await save();
  await cmd('Preview native layout');await p.getByText(/Native stage/).waitFor();
  await screen('Builder');await cmd('Edit line');await fill({rate:38});await save();
  await cmd('Build 3D room');await save();assert.equal(builds.length,2);assert.equal(builds[0].preview,true);assert.equal(builds[1].preview,false);
  await cmd('Create booking');await save();assert.equal(db.shows.length,6);assert.equal(db.shows[5].name,'Leadership forum');
  await p.selectOption('#show','room4');
  await tab('critical65');await cmd('Simulate delay');await p.selectOption('#modal [name=step]',{index:1});await fill({delay:45});await save();
  await screen('Critical');await cmd('Review calendar update');await save();
  assert.equal(db.shows[4].critical65.delay,45);assert.equal(db.shows[4].events.filter(x=>x.installTask).length,db.shows[4].loadPlan.steps.length);
  await tab('book65');await cmd('Edit issue details');
  await fill({issue:'Crew issue 03',address:'West loading entrance',contact:'Duty manager · House radio 1',medical:'Main lobby',assembly:'North plaza'});await save();
  await screen('Book');await cmd('Export book');await save();assert.match(exported,/Crew issue 03/);assert.match(exported,/Switcher PGM/);
  assert.doesNotMatch(exported,/Synthetic number/);
  const book=await browser.newPage();await book.setContent(exported);assert.equal(await book.locator('svg').count(),2);assert((await book.pdf()).length>10000);await book.close();
  await tab('predict65');await screen('Predict');assert.match(await p.innerText('.plan65'),/Investor summit/);assert.doesNotMatch(await p.innerText('.plan65'),/Unavailable/);
  await tab('optimize65');await cmd('Cost');await screen('Optimize');await cmd('Edit profile');await fill({setup:11});await save();
  await cmd('Review combination');await save();assert(db.shows[4].substitutions.length>=2);
  await p.reload();await tab('book65');assert.match(await p.innerText('.plan65'),/Crew issue 03/);
  await p.setViewportSize({width:580,height:850});
  for(const k of ['builder65','book65','critical65','optimize65','predict65']){
   await tab(k);assert(await p.evaluate(()=>document.querySelector('.plan65').scrollWidth<=document.querySelector('.plan65').clientWidth+2),'Small layout overflow in '+k);
  }
  assert.deepEqual(errors,[]);console.log('Five production workflows, builder handoff, print output, calendar update, substitutions, history, reload and narrow layouts passed.');
 }catch(err){
  if(p)console.error((await p.innerText('body')).slice(-700));throw err;
 }finally{await browser?.close();server.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
