// Run after build.mjs with the dependencies installed under Build/QA.
// All page traffic stays in an isolated Chromium context.
'use strict';
const assert=require('node:assert/strict');
const {join,resolve}=require('node:path'),{readFileSync}=require('node:fs');
const root=resolve(__dirname,'../..'),site=join(root,'Saved/TutorialSite');
const {chromium}=require(require.resolve('playwright',{paths:[join(root,'Build/QA'),__dirname]}));
const version=readFileSync(join(root,'Build/Installer/version.txt'),'utf8').trim();
const files=new Set(JSON.parse(readFileSync(join(root,'Saved/TutorialFiles.json'),'utf8')));
const origin='http://127.0.0.1:18366',url=origin+'/pre-show.html';

async function run(){
  const browser=await chromium.launch();
  try{
    const page=await browser.newPage({viewport:{width:1366,height:864}});
    page.setDefaultTimeout(5000);
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    await page.route('**/*',route=>{
      const address=new URL(route.request().url()),name=address.pathname.slice(1)||'index.html';
      if(address.origin===origin&&files.has(name))return route.fulfill({path:join(site,name)});
      return route.abort();
    });
    await page.goto(origin);
    await page.click('.headline .newchecks');
    await page.waitForURL(url);
    assert.equal(await page.getAttribute('[data-checks]','data-checks'),version);
    assert.match(await page.innerText('#setup'),/runs on its own/);
    assert.match(await page.getAttribute('#setup [data-release]','href'),/\/releases$/);
    assert.equal(await page.locator('#setup [data-sha]').isVisible(),false);
    assert.equal(await page.locator('.checknav a').count(),6);
    assert.equal(await page.locator('.showchecks section .shot').count(),6);
    const boxes=page.locator('.showchecks input');
    assert.equal(await boxes.count(),6);
    await boxes.first().focus();
    await page.keyboard.press('Space');
    await boxes.last().check();
    await page.reload();
    assert.equal(await page.innerText('[data-total]'),'2 of 6 checked');
    await page.click('#recovery nav a:first-child');
    await page.waitForURL(origin+'/history.html');
    await page.click('article .newchecks');
    await page.waitForURL(url+'#recovery');
    assert.equal(await boxes.first().isChecked(),true);
    await page.click('[data-clear]');
    await page.reload();
    assert.equal(await page.innerText('[data-total]'),'0 of 6 checked');
    assert.equal(await page.locator('[data-clear]').isDisabled(),true);
    assert.deepEqual(await page.evaluate(()=>JSON.parse(localStorage.getItem('event-planner-tutorial.v1')).done),[]);
    for(const term of ['SuperStage',version,'pre-show checks']){
      await page.keyboard.press('/');
      await page.fill('#query',term);
      assert.equal(await page.getAttribute('#hits a','href'),'pre-show.html');
      await page.click('#search [aria-label="Close search"]');
    }
    for(const width of [1440,1024,768,375,320]){
      await page.setViewportSize({width,height:800});
      assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),'Overflow at '+width);
    }
    await page.click('.checknav a[href="#crew"]');
    await page.waitForURL(url+'#crew');
    await page.click('#crew .shot');
    await page.locator('#zoom[open] img').evaluate(img=>img.decode());
    await page.keyboard.press('Escape');
    await page.emulateMedia({media:'print'});
    assert.equal(await page.locator('.showchecks section label:visible').count(),6);
    assert.equal(await page.locator('.showchecks .shot:visible').count(),0);
    assert.deepEqual(errors,[]);
    console.log('Operator guide passed navigation, search, tab storage, reset, keyboard, zoom, print and five window widths.');
  }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
