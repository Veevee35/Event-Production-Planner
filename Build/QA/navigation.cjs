// Inventory all top-level tools through the actual markup and click each one.
// Pin the expected IDs so deleting a tool cannot reduce the number of tests silently.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const {chromium} = require('playwright');
const planning = require('../ShowPlanner/planning65');
const origin = 'http://127.0.0.1:19137';
const registry = require('./coverage.cjs');
const tools = Object.fromEntries(Object.entries(registry).map(([area,ids])=>[area,Object.keys(ids)]));
const rows = [], errors = [];
async function exercise(browser, populated, width, height, deviceScaleFactor=1, keyboard=false) {
  const stock = [{key:'cam',name:'FOH <camera> & lens',owned:4,category:'Video'}];
  const brief = {...planning.defaults({}),name:'Ballroom A & B',venue:'Test hall',guests:500,
    start:'2031-03-08T07:00',lead:'QA'};
  const {show} = planning.draft({shows:[],stock}, brief, () => crypto.randomUUID());
  show.items = [{key:'cam',qty:2,ordered:0}];
  const db = populated ? {stock, shows:[show], selected:show.id} : {stock:[],shows:[]};
  const scene = {id:'test',name:'Practice space',imperial:populated,room:{width:25,depth:30,cx:0,cy:0},
    devices:populated ? [{id:'tripod',name:'Camera A',category:'Video',model:'Camera',key:'cam',
      x:7,y:-4,z:1.8,watts:90,va:100,qty:1,massKg:5}] : []};
  const ctx = await browser.newContext({viewport:{width,height},deviceScaleFactor,serviceWorkers:'block'});
  const activate = control => keyboard ? control.press('Enter') : control.click();
  let current = 'startup';
  const fail = msg => errors.push([width,current,String(msg).slice(0,270)]);
  ctx.setDefaultTimeout(2700);
  ctx.on('page', p => {
    p.on('pageerror', error => fail(error.message));
    p.on('console', entry => {if (entry.type()==='error') fail(entry.text())});
  });
  await ctx.route('**/*', route => {
    const u = new URL(route.request().url());
    if (u.origin !== origin) {fail('Unexpected external request: '+u.origin);return route.abort()}
    if (u.pathname.startsWith('/api/')) {
      if (['/api/save','/api/desk/save'].includes(u.pathname)) fail('Navigation wrote to '+u.pathname);
      const reply = {ok:true,session:'audit',revision:1,tag:'1',db,projects:[],scene,plan:{state:{}},
        audio:[],initialTab:'overview',state:'stopped'};
      return route.fulfill({json:reply});
    }
    const f = path.join(__dirname,'../ShowPlanner',path.basename(u.pathname));
    if (!/^\/[\w.-]+$/.test(u.pathname) || !fs.existsSync(f)) return route.fulfill({status:404});
    return route.fulfill({path:f});
  });
  function inventory(kind, ids) {
    try {assert.deepEqual(ids.slice().sort(), tools[kind].slice().sort(),kind+' inventory changed')}
    catch (e) {fail(e.message+' '+ids.join(' '))}
  }
  async function visit(p,kind,key,button,content,selected) {
    current = kind+'/'+key;
    const before = errors.length;
    let label = '';
    try {
      const control = p.locator(button);
      label = (await control.innerText()).trim();
      assert(label,'Empty button label');
      await activate(control);
      await p.locator(selected).waitFor({state:'attached'});
      const area = p.locator(content);
      await area.waitFor({state:'visible'});
      assert((await area.innerText()).trim().length>5,'Blank tool');
      assert.equal(await p.locator('#problem:visible').count(),0,'Operations error');
      if (kind==='engineering') assert.equal((await p.locator('.eng-status').innerText()).trim(),'');
    } catch (e) {fail(e.message)}
    rows.push({width,height,deviceScaleFactor,keyboard,populated,kind,key,label,ok:errors.length===before,relatedTests:registry[kind][key]});
  }
  try {
    const p = await ctx.newPage();
    await p.goto(origin+'/desk.html#test');
    await p.waitForSelector('#calendar[aria-current=page]');
    const groups = await p.locator('button[data-tabs]').evaluateAll(nodes => nodes.map(n=>n.dataset.tabs.split(' ')));
    inventory('operations',[...groups.flat(),'crew69','join69']);
    const ids = await p.locator('.ops-pages button').evaluateAll(nodes => nodes.map(n => n.id==='openTeam'?'team':n.id));
    assert.deepEqual(ids.sort(), groups.flat().sort(), 'Every operations button needs a department');
    for (const [index, group] of groups.entries()) {
      await activate(p.locator('button[data-tabs]').nth(index));
      for (const key of group) {
        const button = '#'+(key==='team'?'openTeam':key);
        await visit(p,'operations',key,button,'#work',button+'[aria-current=page]');
      }
    }
    for (const key of ['crew69','join69']) {
      await visit(p,'operations',key,'#'+key,'#work','#'+key+'[aria-current=page]');
      await activate(p.locator('#operations69'));
    }
    if (populated) assert.equal(await p.inputValue('#show'),show.id);
    await p.goto(origin+'/index.html#test');
    await p.waitForSelector('[data-tab="overview"]');
    const tabs = await p.locator('#sections [data-tab]').evaluateAll(nodes => nodes.map(n=>n.dataset.tab));
    inventory('planner',tabs);
    for (const key of tabs) {
      const button = '#sections [data-tab="'+key+'"]';
      await visit(p,'planner',key,button,'#page>section',button+'[aria-current=page]');
      if (key==='engineering') {
        const views = await p.locator('.eng-nav [data-view]').evaluateAll(nodes => nodes.map(n=>n.dataset.view));
        inventory('engineering',views);
        for (const key of views) {
          const button = '.eng-nav [data-view="'+key+'"]';
          await visit(p,'engineering',key,button,'.eng-body',button+'[aria-pressed=true]');
        }
      }
    }
    await activate(p.locator('[data-tab="overview"]'));
    await p.waitForSelector('#pull');
  } catch (e) {fail(e.message)} finally {await ctx.close()}
}

(async () => {
  const browser = await chromium.launch();
  const profiles = [[true,1536,960],[false,800,640],[true,800,640,2,true]];
  try {
    for (const dims of profiles) await exercise(browser,...dims);
  } finally {await browser.close()}
  if (process.env.EPP_QA_OUTPUT) fs.writeFileSync(path.join(process.env.EPP_QA_OUTPUT,'navigation.json'),
    JSON.stringify({rows,errors},null,2));
  for (const e of errors) console.error(...e);
  console.log(rows.filter(r=>r.ok).length,'successful renders of',rows.length,'visits;',errors.length,'issues');
  assert.equal(rows.length,Object.values(tools).flat().length*profiles.length,'Incomplete routes');
  assert.equal(errors.length,0,'Tool navigation failed');
})().catch(e => {console.error(e); process.exitCode=1});
