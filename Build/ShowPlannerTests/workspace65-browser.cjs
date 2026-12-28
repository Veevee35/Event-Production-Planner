// Real Show Operations and Show Planner in a disposable browser profile. The Windows host is simulated.
'use strict';
const {chromium}=require('playwright'),path=require('node:path'),assert=require('node:assert/strict'),fs=require('node:fs');
const planner=require('../ShowPlanner/planning65');
const origin='http://127.0.0.1:18365',out=process.env.PLANNER65_WORKSPACE_IMAGES;
const stock=[{key:'wash',name:'Summit LED wash',category:'Lighting',owned:27}];
const shows=['Summit at the Harbor','Leadership forum'].map((name,i)=>{
 const brief={...planner.defaults({}),name,venue:'Exhibit Hall',start:'2027-03-0'+(i+2)+'T08:00',guests:200,lead:'Event producer'};
 const show=planner.draft({shows:[],stock},brief,()=>crypto.randomUUID()).show;
 show.id='show'+i;
 show.items=[{key:'wash',qty:10,ordered:0}];
 show.roster.forEach((p,j)=>{p.name=j?'Operator '+j:i?'Crew lead':'Jordan Lake';p.status='accepted'});
 return show;
});
const db={stock,shows,selected:'show1'};
const trunk={id:'trunk01',name:'House fiber trunk',from:{x:-9,y:-6,z:1},to:{x:8,y:-6,z:1},via:[],height:0,
 direct:false,cables:[{profile:'opt',qty:1,crewIds:[]}]};
const scene={id:'stage',name:'Ballroom',room:{width:28,depth:26},devices:[{
 id:'cam',name:'Balcony camera',key:'camera',category:'Video',model:'Broadcast',x:9,y:4,z:1.8,yaw:0,watts:75,qty:1
}]};
let profile='';const ops=[],errors=[];
async function mock(route){
 const req=route.request(),u=new URL(req.url());
 if(u.origin!==origin)return route.abort();
 if(u.pathname.startsWith('/api/')){
  const data=req.postDataJSON()||{};
  let json={db,tag:'1',projects:[]};
  if(u.pathname==='/api/studio65'){
   ops.push(data.op);
   if(data.op==='remember')profile=data.data;
   json={ok:true,data:profile,message:({saveLayout:'Saved 4 available tabs and the viewer position.',restoreLayout:'Restored 4 available tabs and the viewer position.'})[data.op]};
  }
  if(u.pathname==='/api/load')json={session:'room',revision:1,plan:{state:{cable:{runs:[trunk]}}},scene,initialTab:'inventory'};
  if(u.pathname==='/api/scene')json={session:'room',revision:1,scene};
  return route.fulfill({json});
 }
 if(!/^\/[\w.-]+\.(html|css|js|png)$/.test(u.pathname))return route.abort();
 const file=path.join(__dirname,'../ShowPlanner',u.pathname.slice(1));
 if(!fs.existsSync(file))return route.fulfill({status:404});
 return route.fulfill({path:file});
}
async function run(){
 const browser=await chromium.launch();
 const context=await browser.newContext({viewport:{width:1450,height:926}});
 try{
  await context.route('**/*',mock);context.setDefaultTimeout(3800);
  context.on('page',q=>q.on('pageerror',e=>{console.error(e);errors.push(e.message)}));
  const p=await context.newPage();
  const hit=id=>p.click('[data-w65="'+id+'"]');
  const role=name=>p.selectOption('[aria-label="Workspace role"]',name);
  const card=p.locator('[data-card]'),dialog=p.locator('.workspace65[open]');
  const names=()=>card.locator('[data-w65=open]').allTextContents();
  async function capture(name){
   if(out){await p.mouse.move(0,0);await p.screenshot({path:path.join(out,name+'65.png')})}
  }
  await p.goto(origin+'/desk.html#token!search65');
  await p.fill('.w65find input','summit');
  await p.waitForSelector('.w65results button:nth-child(2)');
  await capture('Search');
  await p.keyboard.press('ArrowDown');assert(await p.locator('.w65results button:nth-child(2).w65sel').count());
  await p.keyboard.press('ArrowUp');await p.keyboard.press('Enter');
  assert.equal(await p.inputValue('#show'),'show0');
  await p.keyboard.press('Control+k');await p.fill('.w65find input','Jordan Lake');
  await p.keyboard.press('Enter');await p.waitForSelector('#roster[aria-current=page]');
  await hit('home');await role('Director');await dialog.getByText('Live dashboard').waitFor();
  await capture('Role');
  await hit('close');await hit('mode-Design');
  assert.equal(await p.inputValue('[aria-label="Workspace role"]'),'Director');
  await role('All departments');
  const original=await names();await p.selectOption('[aria-label="Add tool"]','builder65');
  await card.last().dragTo(card.first());
  assert.equal((await names())[0],'Show builder');
  const rect=await card.first().boundingBox();
  await p.mouse.move(rect.x+rect.width-4,rect.y+rect.height-4);await p.mouse.down();
  await p.mouse.move(rect.x+rect.width+60,rect.y+rect.height+20,{steps:8});await p.mouse.up();
  const resized=await card.first().boundingBox();assert(resized.width>rect.width);
  await card.last().locator('[data-w65=remove]').click();
  const arranged=await names();assert.equal(arranged.length,original.length);
  await capture('Dashboard');await hit('saveLayout');
  await dialog.getByText('Saved 4 available tabs and the viewer position.').waitFor();
  await hit('restoreLayout');await dialog.getByText('Restored 4 available tabs and the viewer position.').waitFor();
  assert.deepEqual(ops.filter(x=>x.endsWith('Layout')),['saveLayout','restoreLayout']);
  await p.waitForFunction(()=>JSON.parse(localStorage.getItem('planner-workspace65')).layouts['desk-All departments-Management'].sizes.builder65[0]>235);
  assert(JSON.parse(profile).layouts['desk-All departments-Management'].sizes.builder65[0]>235);
  assert.match(profile,/builder65/);assert.doesNotMatch(profile,/Jordan Lake|Summit at the Harbor/);
  await hit('close');await p.evaluate(()=>localStorage.clear());await p.goto(origin+'/desk.html#token!calendar');
  const restored=p.waitForResponse(r=>r.url().endsWith('/api/studio65')&&r.request().postDataJSON()?.op==='profile');
  await p.reload();await restored;
  await p.waitForSelector('.workbar65');await hit('home');
  assert.deepEqual(await names(),arranged);assert.equal((await card.first().boundingBox()).width,resized.width);
  await hit('reset');assert.deepEqual(await names(),original);
  await hit('close');await hit('mode-Design');await card.first().locator('[data-w65=open]').click();
  await p.waitForSelector('.plan65');await hit('help');
  await p.waitForSelector('.w65coach');assert(await p.locator('.w65spot').count());
  await capture('Guide');await hit('next');await hit('back');
  assert.match(await p.innerText('.w65coach'),/STEP 1/);
  await hit('more');
  const catalog=await p.evaluate(()=>({lessons:Object.keys(TSAVGuide65),paths:TSAVLibrary66.routes.length,steps:TSAVGuide65.opening66.steps.length}));
  assert.deepEqual((await p.locator('.w65shelf button').evaluateAll(xs=>xs.map(x=>x.dataset.w65.slice(5)))).sort(),catalog.lessons.sort());
  assert.match(await dialog.innerText(),/First event/);
  await hit('paths');assert.equal(await p.locator('.w65shelf details').count(),catalog.paths);
  await p.locator('.w65shelf summary').first().click();
  await hit('read-opening66-opening');
  for(let i=0;i<catalog.steps;i++)await hit('next');
  assert.match(await p.innerText('.w65coach'),/2 \/ 5/);
  await hit('back');assert.match(await p.innerText('.w65coach'),/Next lesson/);await hit('end');
  await hit('library');await p.fill('.w65find input','lesson Generate a show');await p.keyboard.press('Enter');
  assert.match(await p.innerText('.w65coach'),/Generate a show/);
  await p.waitForSelector('.w65coach');for(let i=0;i<12&&await p.locator('.w65coach').count();i++)await hit('next');
  assert.equal(await p.locator('.w65coach').count(),0);
  await p.keyboard.press('Control+k');await p.fill('.w65find input','no-match-zz');assert.match(await dialog.innerText(),/No matches/);
  const opened=p.waitForResponse(r=>r.url().endsWith('/api/studio65')&&r.request().postDataJSON()?.op==='planner');
  await hit('other');await opened;assert(ops.includes('planner'));
  const room=await context.newPage();await room.goto(origin+'/index.html#token');
  await room.waitForSelector('.workbar65');
  await room.click('[data-w65=mode-Engineering]');await room.click('[data-w65=saveLayout]');
  await room.getByText('Saved 4 available tabs and the viewer position.').waitFor();
  if(out){await room.mouse.move(0,0);await room.screenshot({path:path.join(out,'Layout65.png')})}
  await room.click('[data-w65=close]');await room.click('[data-tab=overview]');await room.waitForSelector('[data-tab=overview][aria-current=page]');
  await p.waitForSelector('[data-w65=mode-Engineering][aria-pressed=true]');
  await p.keyboard.press('Control+k');
  await p.fill('.w65find input','Balcony camera');await p.getByText('Room equipment',{exact:true}).click();await room.waitForSelector('[data-tab=inventory][aria-current=page]');
  await room.click('[data-w65=library]');await room.click('[data-w65=read-patterns66]');
  assert.equal(await room.innerText('.w65coach h3'),await room.evaluate(()=>TSAVGuide65.patterns66.title));
  await room.keyboard.press('Escape');
  await room.keyboard.press('Control+k');await room.fill('.w65find input','House fiber trunk');
  await room.keyboard.press('Enter');await room.waitForSelector('[data-tab=cable][aria-current=page]');
  await room.keyboard.press('Control+k');await room.fill('.w65find input','Leadership forum');
  await room.locator('.w65results').getByText('Booking',{exact:true}).click();await p.waitForFunction(()=>document.querySelector('#show').value==='show1');
  await p.keyboard.press('Control+k');await hit('settings');await role('Director');
  assert.equal((await names())[0],'Show caller');
  await hit('close');await hit('mode-Design');
  assert.equal((await names())[0],'Show caller');
  await hit('close');await hit('home');await role('All departments');await hit('close');
  await p.setViewportSize({width:375,height:740});await hit('library');
  await p.fill('.w65library input','whisper');
  assert(await p.locator('.w65shelf [data-w65=read-whisper]').isVisible());
  assert(await dialog.evaluate(el=>el.scrollWidth<=el.clientWidth+1));await hit('close');
  await p.setViewportSize({width:570,height:850});
  for(const mode of ['Design','Engineering','Management','Deployment','Live']){
   await hit('mode-'+mode);assert(await card.count()>0);
   assert(await dialog.evaluate(el=>el.scrollWidth<=el.clientWidth+1));await hit('close');
  }
  assert.deepEqual(errors,[]);
  console.log('Workspace search, cross-window navigation, role, mode, widget editing, profile restore, layout calls and guided lessons passed.');
 }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
