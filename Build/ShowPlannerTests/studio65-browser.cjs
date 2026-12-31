// For -TSAVPlannerQA -TSAVPlannerBridge in an isolated rendered Development room.
// The picker alone is substituted with a test plan. All scene operations use the native bridge.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),{chromium}=require('playwright');
const dir=process.argv[2],work=process.env.STUDIO65;
const url=new URL(fs.readFileSync(path.join(dir,'PlannerLocal.txt'),'utf8').trim());
assert.equal(url.hostname,'127.0.0.1');
let browser,page;
const problems=[];
async function run(){
 const sample=path.join(work,'Plan1.jpg');
 browser=await chromium.launch();page=await browser.newPage({viewport:{width:1520,height:960}});
 const reference=fs.existsSync(sample)?sample:path.join(work,'Tmp/Reference.jpg');
 const image=fs.existsSync(reference)?fs.readFileSync(reference).toString('base64'):await page.evaluate(()=>{
  const canvas=document.createElement('canvas');canvas.width=1120;canvas.height=790;
  const pen=canvas.getContext('2d');pen.fillStyle='white';pen.fillRect(0,0,1120,790);
  pen.strokeRect(95,95,930,590);pen.fillStyle='black';pen.fillRect(95,729,930,2);
  return canvas.toDataURL('image/jpeg').split(',')[1];
 });
 page.setDefaultTimeout(8500);
 page.on('pageerror',e=>problems.push(e.message));
 await page.route('**/api/studio65',async route=>{
  const req=route.request().postDataJSON();
  if(req.op==='art')return route.fulfill({json:{ok:true,image}});
  return route.continue();
 });
 page.on('response',async r=>{
  if(r.url().endsWith('/api/studio65')){
   const res=await r.json().catch(()=>({}));
   console.log(r.request().postDataJSON().op,res.ok, res.message||'',res.views?.map(o=>o.name)||'');
  }
 });
 await page.goto(url.href);
 const box=page.locator('.studio65'),click=k=>box.locator('[data-st65="'+k+'"]').click();
 const field=k=>box.locator('[name="'+k+'"]'),fill=(k,v)=>field(k).fill(String(v));
 const status=pattern=>box.locator('footer').filter({hasText:pattern}).waitFor({timeout:28000});
 const shot=async name=>{await page.mouse.move(1,1);await box.screenshot({path:path.join(work,name+'65.png')})};
 await page.locator('[data-w65=studio]').click();await click('file');
 const canvas=box.locator('canvas');await box.locator('.st-read').filter({hasText:/two points/i}).waitFor();
 await fill('dist',2000);
 const b=await canvas.boundingBox();
 for(const [x,y] of [[95,730],[1025,730],[95,685],[95,95],[1025,95],[1025,685]])await canvas.click({position:{x:x/1120*b.width,y:y/790*b.height}});
 await shot('Drawing');
 // The bridge camera faces +X. Keep the reference perimeter clear of the sample stage.
 await fill('x',1100);
 await click('trace');await status(/Placed/);
 await click('scenic65');await field('kind').selectOption('portal');await fill('label','Entry portal');await fill('x',-470);await fill('width',450);await shot('Scenic');
 await click('place');await status(/Placed/);
 await click('audience65');for(const [pose,at] of [['Enter',0],['Sit',10],['Stand',40],['Applaud',45]]){
  await field('pose').selectOption(pose);await fill('at',at);await click('add')
 }
 await click('pose');await status(/preview changed/);await shot('Audience');await click('rest');await status(/preview changed/);
 await click('render65');await field('cam').locator('option').first().waitFor({state:'attached'});
 const cameras=await field('cam').locator('option').allTextContents();
 console.log('Cameras',cameras);assert(cameras.length);
 if(cameras.length>1)await field('cam').selectOption('1');
 await click('look');await status(/Saved|No scene lights/);
 await click('add');await fill('name','Camera move');await field('end').selectOption('0');await fill('sec',1);await click('add');
 await click('preview');await box.locator('.st-shot[src]').waitFor();await shot('Render');
 await click('run');await status(/Saved in Exports/);
 console.log(await box.locator('footer').innerText());
 await click('client65');await fill('brand','Grand Hall   /   General session');await fill('option','Opening view');
 if(cameras.length>1)await field('camera').selectOption('1');
 await click('store');await box.locator('.st-gallery img').waitFor();
 if(cameras.length>1)await field('camera').selectOption('1');
 await click('show');await box.locator('.st-big[src]').waitFor();await shot('Client');
 await page.keyboard.press('Escape');await click('drawing65');await click('file');await box.locator('.st-read').filter({hasText:/two points/i}).waitFor();
 for(const [x,y] of [[95,730],[1025,730]])await canvas.click({position:{x:x/1120*b.width,y:y/790*b.height}});
 await fill('dist',2000);await fill('x',1100);await click('floor');await status(/Placed/);await click('close');
 assert.deepEqual(problems,[]);
 console.log('Studio native checks passed.');
}
run().catch(async e=>{
 console.log(e.stack,problems);if(page)console.log(await page.locator('.studio65 footer').allTextContents(),(await page.locator('body').innerText()).slice(-550));process.exitCode=1
}).finally(async()=>{await browser?.close();fs.writeFileSync(path.join(dir,'StopPlanner.txt'),'stop')});
