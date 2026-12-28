// Run after node Docs/Tutorial/build.mjs. All requests stay in the disposable browser context.
'use strict';
const {chromium}=require('playwright');
const path=require('node:path'),assert=require('node:assert/strict'),fs=require('node:fs');
const root=path.resolve(__dirname,'../..'),site=path.join(root,'Saved/TutorialSite');
const {topics,routes}=require('../../Docs/Tutorial/directory.json');
const chapters=topics.map(({ids},i)=>ids.map((id,j)=>({id,number:(i+1)+'.'+(j+1),href:id+'.html'})));
const numbers=new Map(chapters.flat().map(l=>[l.href,l.number]));
const files=new Set(JSON.parse(fs.readFileSync(path.join(root,'Saved/TutorialFiles.json'),'utf8')));
const origin='http://127.0.0.1:18366';
async function checkChapters(groups){
 const actual=await groups.evaluateAll(nodes=>nodes.map(group=>[...group.querySelectorAll('.row')].map(a=>({
  id:a.dataset.id,number:a.querySelector('span').textContent.trim(),href:a.getAttribute('href')
 }))));
 assert.equal(actual.length,topics.length);
 for(const [i,rows] of actual.entries()){
  assert.equal(rows.length,chapters[i].length,topics[i].name);
  for(const [j,row] of rows.entries())assert.deepEqual(row,chapters[i][j],topics[i].name+' / '+row.id);
 }
}
async function checkPictures(page){
 const choices=await page.locator('.slides button').all(),views=new Set();
 assert.equal(choices.length,4);
 assert.equal(choices.length,await page.locator('.heroimg').count());
 for(const button of choices){
  await button.click();
  assert.equal(await button.getAttribute('aria-pressed'),'true');
  assert.equal(await page.locator('.slides button[aria-pressed=true]').count(),1);
  const visible=page.locator('.heroimg:visible');
  await visible.waitFor();
  assert.equal(await visible.count(),1);
  const lesson=page.locator('.story figcaption a:visible');
  const number=numbers.get(await lesson.getAttribute('href'));
  assert(number);
  assert.equal((await lesson.innerText()).trim(),'Lesson '+number);
  views.add(await visible.evaluate(async img=>{await img.decode();return img.currentSrc}));
 }
 assert.equal(views.size,choices.length,'Each opening view should display a different picture');
 await choices[0].click();
 for(const summary of await page.locator('.chapter summary').all()){
  await summary.scrollIntoViewIfNeeded();
  await summary.locator('img').evaluate(img=>img.decode());
 }
}
async function run(){
 const browser=await chromium.launch();
 try{
  const p=await browser.newPage({viewport:{width:1366,height:860}}),errors=[];
  p.setDefaultTimeout(5000);
  p.on('pageerror',e=>errors.push(e.message));
  await p.route('**/*',route=>{
   const url=new URL(route.request().url());
   if(url.origin!==origin)return route.abort();
   const key=url.pathname.slice(1)||'index.html';
   if(files.has(key))return route.fulfill({path:path.join(site,key)});
   if(/^Start-Here\.html$|^Guide\/[\w.-]+\.png$/.test(key))return route.fulfill({path:path.join(root,'Docs',key)});
   return route.abort();
  });
  const open=part=>p.goto(origin+'/'+part);
  const fit=async()=>assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),p.url()+' too wide');
  async function checkCurrent(lesson){
   await p.waitForURL(origin+'/'+lesson.href);
   assert.equal(await p.getAttribute('aside .row[aria-current="step"]','data-id'),lesson.id);
   assert.equal((await p.innerText('.breadcrumbs')).match(/\b\d+\.\d+\b/)?.[0],lesson.number);
  }
  await open('');
  await checkChapters(p.locator('.chapter'));
  await checkPictures(p);
  await p.click('.hero .primary');
  assert.match(p.url(),/opening66\.html\?path=opening/);
  await p.click('#pathbar summary');
  assert.equal(await p.locator('#pathbar details a').count(),routes[0][1].length);
  await p.click('.complete');
  await open('');
  assert.equal(await p.locator('progress').evaluate(el=>el.value),1);
  assert.equal(await p.getAttribute('.chapter .row.done','data-id'),routes[0][1][0]);
  assert.equal(await p.getAttribute('#start','href'),routes[0][1][1]+'.html?path=opening');
  await p.click('#start');await p.click('.end a:first-child');
  assert.match(p.url(),/opening66\.html\?path=opening/);
  // Standard navigation crosses topic boundaries, while each topic restarts at .1.
  const last=chapters[0].at(-1),first=chapters[1][0];
  await open(last.href);await checkCurrent(last);
  await checkChapters(p.locator('aside nav details'));
  await p.click('.end a:last-child');await checkCurrent(first);
  await p.click('.end a:first-child');await checkCurrent(last);
  await p.click('.breadcrumbs a');
  await p.waitForURL(origin+'/#'+topics[0].key);
  await p.locator('#'+topics[0].key+'[open]').waitFor();
  await open('#av62');
  assert(await p.locator('#av62').evaluate(el=>el.closest('details').open));
  // 11.1 must not also select 11.10 through 11.19, or occurrences in the text.
  const topic=Math.max(0,chapters.findIndex((items,i)=>i>=9&&items.length>=10));
  const [target]=chapters[topic];
  const hits=()=>p.locator('#hits a').evaluateAll(links=>links.map(a=>a.getAttribute('href')));
  await p.keyboard.press('/');
  await p.fill('#query',topics[topic].name);
  const found=await hits();
  for(const lesson of chapters[topic])assert(found.includes(lesson.href),lesson.href);
  for(const lesson of [chapters[topic][9],target].filter(Boolean)){
   await p.fill('#query',lesson.number);
   assert.deepEqual(await hits(),[lesson.href]);
  }
  await p.keyboard.press('Enter');await checkCurrent(target);
  await p.keyboard.press('/');
  await p.fill('#query','whisper');await p.keyboard.press('Enter');
  await p.waitForURL(/whisper\.html$/);
  await open('tools.html#path-screens');
  assert.equal(await p.locator('#workflows details').count(),routes.length);
  assert(await p.locator('#path-screens[open]').count());
  const menu=await p.locator('#toolmenu a').evaluateAll(rows=>rows.map(a=>[a.getAttribute('href'),a.querySelector('span').textContent.trim()]));
  for(const [href,n] of menu)assert.equal(n,numbers.get(href),href);
  await p.fill('#filtertools',target.number);
  const matches=await p.locator('#toolmenu a:visible').evaluateAll(rows=>rows.map(a=>a.getAttribute('href')));
  assert.deepEqual([...new Set(matches)],[target.href]);
  await p.fill('#filtertools','no-such-lesson');
  assert.match(await p.innerText('#toolcount'),/No matches/);
  await p.fill('#filtertools','LED');
  assert(await p.locator('#toolmenu a[href="patterns66.html"]').isVisible());
  await p.fill('#filtertools','');
  await p.click('#path-screens a:first-of-type');
  assert.match(p.url(),/patterns66\.html\?path=screens/);
  for(const width of [1024,375]){
   await p.setViewportSize({width,height:820});
   for(const target of ['','opening66.html?path=opening','tools.html#path-screens','distributed64.html','Start-Here.html']){
    await open(target);await fit();
   }
   await p.click('.shelf details:nth-child(3) summary');
   await p.click('.shelf a[href="#patterns"]');
   assert.match(p.url(),/#patterns$/);
   await fit();
  }
  assert.deepEqual(errors,[]);
  console.log('Tutorial chapter numbering, images, routes, bookmarks, search, completion, resume and responsive layouts passed.');
 }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
