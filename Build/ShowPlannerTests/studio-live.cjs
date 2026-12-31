// Use only with the packaged Development -TSAVPlannerQA -TSAVPlannerBridge test room.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {spawn}=require('node:child_process'),{once}=require('node:events'),{chromium}=require('playwright');
const dir=process.argv[2],url=new URL(fs.readFileSync(path.join(dir,'PlannerLocal.txt'),'utf8').trim());
assert.equal(url.hostname,'127.0.0.1');
const script=`
import server,tempfile,threading
from pathlib import Path
with tempfile.TemporaryDirectory() as d, server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
    host.database=Path(d)/'local.db'
    key=server.init(host.database,'Production lead')
    print(host.server_port,key,flush=True)
    t=threading.Thread(target=host.serve_forever)
    t.start()
    try: input()
    finally: host.shutdown(); t.join()
`;
const host=spawn('python',['-B','-u','-c',script],{cwd:process.env.PLANNER_TEST_KIT||path.join(__dirname,'../ShowServer'),windowsHide:true,stdio:['pipe','pipe','inherit']});
const errors=[];
let browser,desk,field,office;
async function native(route,options,code=200){
 const r=await fetch(url.origin+'/api/'+route,{method:options?'POST':'GET',headers:{'X-TSAV':url.hash.slice(1),'Content-Type':'application/json'},body:options&&JSON.stringify(options)});
 assert.equal(r.status,code,route);return r.json();
}
async function test(){
 const [line]=await once(host.stdout,'data'),[port,key]=String(line).trim().split(' ');
 const origin='http://127.0.0.1:'+port;
 const api=async(action,body)=>{
  const r=await fetch(origin+'/api',{method:'POST',headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},body:JSON.stringify({action,...body})});
  const answer=await r.json();assert.equal(r.status,200,answer.error);return answer;
 };
 const station=await native('station');
 assert.equal(station.build,fs.readFileSync(path.join(__dirname,'../Installer/version.txt'),'utf8').trim());
 for(const key of ['cpu','ram','free'])assert(Number.isFinite(station[key])&&station[key]>=0,key);
 assert(station.ram>0&&station.processor&&typeof station.gpu==='string');
 for(const key of ['fps','gpuMs'])if(key in station)assert(Number.isFinite(station[key])&&station[key]>=0,key);
 console.log('Packaged station telemetry passed.');
 const load=await native('load'),{session,revision}=load;
 assert.equal(load.scene.name,'Production check');
 const preview=await native('build65',{session,name:'Rehearsal preview',preset:'Conference',guests:96,widthCm:3000,depthCm:4000,cameras:2,video:true,lighting:true,audio:true,preview:true});
 assert(preview.ok&&preview.stageWidthCm>0&&preview.stageDepthCm>0,preview.message);
 const still=await native('load');
 assert.equal(still.revision,revision);
 assert.equal(still.scene.name,load.scene.name);
 console.log('Event builder preview left the open project unchanged.');

 const snap=await native('variant',{op:'studioCapture',session,revision});
 assert(snap.ok&&snap.objects.length,JSON.stringify(snap.error));
 const again=async()=>native('variant',{op:'studioCapture',session,revision});
 const first=snap.objects.find(x=>x.family.includes('Projection'))||snap.objects[0];
 const apply=async (shot,objects)=>{
  const result=await native('variant',{op:'studioApply',basis:shot.basis,session,revision,objects});assert(result.ok,result.error);return again();
 };
 const left=await apply(snap,snap.objects.filter(x=>x!==first));assert.equal(left.objects.length,snap.objects.length-1);
 const restored=await apply(left,snap.objects);assert.equal(restored.objects.length,snap.objects.length);
 const stale=await native('variant',{op:'studioApply',basis:left.basis,session,revision,objects:snap.objects});assert(!stale.ok);
 const telemetry=await native('live-snapshot');assert.equal(telemetry.project,load.scene.id);
 const show={id:'northstar',name:'Leadership Summit',start:'2027-03-09T09:00',end:'2027-03-09T18:00',venue:'Ballroom',events:[],items:[],
   loadPlan:{start:'2027-03-09T09:00',crew:6,unload:4,steps:['Stage decks','Stage wash','LED backdrop','FOH audio'].map((name,i)=>({id:'s'+i,label:name,who:['Alex','Sam','Jules','Taylor'][i],minutes:[60,30,45,25][i],people:[4,2,3,2][i],caseId:'',area:'',dept:'Stage',ready:'',after:i===1||i===2?['s0']:[]}))}};
 const {tag}=await api('seed',{db:{stock:[],shows:[show]},tag:'0'});
 const user=await api('grant',{name:'Jules',role:'technician',days:1,show:show.id});
 await api('publish',{tag,show:show.id,audience:'field',details:{version:1,id:show.id,show:show.name,venue:show.venue,warehouse:'Shop',tasks:[],cables:[],units:[],events:[],trips:[]}});
 browser=await chromium.launch({headless:true});
 const make=async(width,height)=>{
  const p=await browser.newPage({viewport:{width,height}});
  p.setDefaultTimeout(6500);p.on('pageerror',e=>errors.push(e.message));p.on('dialog',d=>d.accept());
  return p;
 };
 desk=await make(1480,960);field=await make(430,910);
 const shot=async(p,n)=>{if(process.env.PLANNER_SCREENS)await p.screenshot({path:path.join(process.env.PLANNER_SCREENS,n+'.png')})};
 const sd=k=>'[data-sd="'+k+'"]';
 const wait=(p,selector,value)=>p.waitForFunction(([s,v])=>document.querySelector(s)?.textContent.includes(v),[selector,value]);
 await desk.goto(url.href);await desk.click('#sd-launch');await desk.waitForSelector('#sd-room svg');await shot(desk,'Drawing62');
 await desk.click(sd('close'));await desk.click('#co-launch');
 await desk.fill('#co-panel [name=origin]',origin);await desk.fill('#co-panel [name=key]',key);await desk.click('[data-co=login] button');await desk.click('[data-co=booking] button');
 await desk.click('[data-sd-open]');await desk.waitForSelector('[data-i]');await shot(desk,'Revisions62');
 await desk.check(sd('all'));await desk.fill(sd('reason'),'Original rehearsal setup');await desk.click(sd('publish'));await wait(desk,sd('status'),'Published');
 await desk.fill(sd('reason'),'Show in progress');await desk.click(sd('lock'));await wait(desk,sd('status'),'Show locked');
 assert((await native('load')).showLocked);
 await native('save',{session,revision,plan:{state:{}}},423);
 await desk.fill(sd('reason'),'Rehearsal ended');await desk.click(sd('lock'));await wait(desk,sd('status'),'Editing enabled');
 assert(!(await native('load')).showLocked);
 await desk.click(sd('go-history'));await desk.waitForSelector('[data-sd^="undo-"]');await shot(desk,'History62');
 const raw=Buffer.from('{"sample":1}'),digest=b=>require('node:crypto').createHash('sha256').update(b).digest('hex');
 const media=req=>api('studio',{show:show.id,project:load.scene.id,...req});
 await media({op:'upload',data:raw.toString('base64'),digest:digest(raw)});
 const file=await media({op:'file',name:'Sample.json',chunks:[digest(raw)],size:raw.length});
 await desk.click(sd('go-media'));await desk.click(sd('verify'));
 await wait(desk,sd('files'),'Verified');await shot(desk,'Media62');
 const block=await native('asset',{session,op:'read',name:file.name,id:file.id,index:0});assert.equal(block.data,raw.toString('base64'));
 await desk.click(sd('go-review'));await wait(desk,sd('notes'),'No responses');
 await desk.click(sd('issue'));await wait(desk,sd('status'),'issued');
 await field.goto(origin);await field.fill('#key',user.key);await field.click('#login button');await field.click('#drawings summary');
 await field.selectOption('#drawings [name=view]','3D');await field.selectOption('#drawings [name=target]',{index:1});
 await field.fill('#drawings textarea','Relocated stand behind drape.');await shot(field,'Field62');await field.click('#drawings button');await wait(field,'#drawings output','Submitted');
 await desk.click(sd('reload'));await wait(desk,sd('notes'),'Relocated stand');await desk.click(sd('pin-0'));await desk.waitForSelector(sd('notes')+' svg');await shot(desk,'Review62');
 await desk.fill(sd('reply-0'),'Location confirmed');await desk.selectOption(sd('state-0'),'Accepted');await desk.click(sd('answer-0'));await wait(desk,sd('status'),'Response recorded');
 office=await make(1450,900);
 // The unattended planner bridge does not construct the native Schedule SWindow.
 // Supply only its empty local store. All shared Operations requests use the server.
 await office.route('**/api/desk/**',route=>route.fulfill({json:(route.request().postData()&&route.request().postDataJSON()?.action)==='draft'?{}:{db:{shows:[],stock:[]},projects:[],tag:'1'}}));
 await office.goto(url.origin+'/desk.html'+url.hash+'!calendar');
 await office.click('[data-tabs^=server]');await office.click('#server');await office.fill('.sv-login [name=origin]',origin);await office.fill('.sv-login [name=key]',key);await office.click('.sv-login button');await office.waitForSelector('.rc-launch',{state:'attached'});
 await office.click('[data-tabs^=fleet]');await office.click('#strike');await office.waitForSelector('.st-plan tbody tr');await office.click('[data-strike=settings]');await office.fill('#modal [name=crew]','5');await office.click('#modal [type=submit]');await wait(office,'.st-plan','5 crew');await shot(office,'Strike62');
 assert.deepEqual(errors,[]);
 console.log('Packaged test room:',snap.objects.length,'actors, removal, restore, stale guard, telemetry, lock, media, markup, crew review and reload scheduling passed.');
}
test().catch(async e=>{
 console.error(e.stack,errors);
 for(const p of [desk,field,office])if(p)console.error((await p.locator('body').innerText()).slice(-1300));
 process.exitCode=1;
}).finally(async()=>{await browser?.close();host.stdin.end('\n');fs.writeFileSync(path.join(dir,'StopPlanner.txt'),'stop')});
