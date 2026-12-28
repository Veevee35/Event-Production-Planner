// Run after node Docs/Tutorial/build.mjs. All requests stay in the disposable browser context.
'use strict';
const {chromium}=require('playwright');
const path=require('node:path'),assert=require('node:assert/strict'),fs=require('node:fs');
const root=path.resolve(__dirname,'../..'),site=path.join(root,'Saved/TutorialSite');
const {topics,routes}=require('../../Docs/Tutorial/directory.json');
const files=new Set(JSON.parse(fs.readFileSync(path.join(root,'Saved/TutorialFiles.json'),'utf8')));
const origin='http://127.0.0.1:18366';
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
  await open('');
  assert.equal(await p.locator('.chapter').count(),topics.length);
  assert.equal(await p.locator('.chapter .row').count(),topics.flatMap(t=>t.ids).length);
  await p.click('.hero .primary');
  assert.match(p.url(),/opening66\.html\?path=opening/);
  await p.click('#pathbar summary');
  assert.equal(await p.locator('#pathbar details a').count(),routes[0][1].length);
  await p.click('.complete');
  await open('');
  assert.equal(await p.getAttribute('#start','href'),routes[0][1][1]+'.html?path=opening');
  await p.click('#start');await p.click('.end a:first-child');
  assert.match(p.url(),/opening66\.html\?path=opening/);
  await open('#av62');
  assert(await p.locator('#av62').evaluate(el=>el.closest('details').open));
  await p.keyboard.press('/');
  await p.fill('#query','whisper');await p.keyboard.press('Enter');
  await p.waitForURL(/whisper\.html$/);
  await open('tools.html#path-screens');
  assert.equal(await p.locator('#workflows details').count(),routes.length);
  assert(await p.locator('#path-screens[open]').count());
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
  console.log('Tutorial topics, routes, bookmarks, search, completion, resume and responsive layouts passed.');
 }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
