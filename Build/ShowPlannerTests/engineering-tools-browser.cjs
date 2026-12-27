// Synthetic local test of Engineering controls. Use Playwright Chromium.
'use strict';
const {chromium}=require('playwright');
const path=require('node:path'),assert=require('node:assert/strict');
const folder=path.join(__dirname,'..','ShowPlanner');
async function run(){
  const browser=await chromium.launch({headless:true});
  const page=await browser.newPage({viewport:{width:1540,height:990}});
  const errors=[];
  page.on('pageerror',e=>errors.push(e.message));
  page.setDefaultTimeout(3500);
  try{
    await page.setContent('<main id="page"></main>');
    for(const style of ['app','engineering','engineering-tools'])await page.addStyleTag({path:path.join(folder,style+'.css')});
    for(const script of ['units','inventory','analysis','engineering-tools','engineering'])await page.addScriptTag({path:path.join(folder,script+'.js')});
    await page.evaluate(()=>{
      const screen={id:'Screen',name:'Screen 1',key:'screen:Example',x:0,y:0,z:2,width:4,height:2.5,qty:1};
      const lens={id:'Screen / lens',name:'PJ',model:'Example projector',key:'projector:Example',x:-6,y:0,z:2,qty:1};
      const speaker={id:'box',name:'Main',key:'pa:test',qty:1,speaker:true,cabinets:[{x:0,y:0,z:1.2}]};
      const pa={id:'box',key:'pa:test',name:'Main',kind:'Measured',source:'Test',on:true,reference:1,gain:0,delay:1,response:'1000,100,90,60,0,0'};
      let n=0;
      window.results={calls:0,saves:0,files:[]};
      const devices=[screen,lens,speaker];
      const ctx=window.fixture={state:{engineering:{speakers:[pa]}},scene:{id:'test',name:'Town Hall',room:{width:20,depth:30},devices},
        uid:()=>String(++n),toast:()=>{},baseItems:()=>devices.map(d=>({...d,rate:10})),
        save:()=>results.saves++,csv:(name,rows)=>results.files.push([name,rows.length]),
        pick:async()=>new Blob([window.sample]),
        variant:async req=>{if(req.op==='apply'){results.calls++;return {}}
          return {project:'test',objects:devices,items:devices,basis:'a'}}};
      TSAVEngineering.render(document.querySelector('main'),ctx);
    });
    const view=key=>page.locator('[data-view="'+key+'"]').click();
    const action=key=>page.locator('[data-eng="'+key+'"]').click();
    const f=name=>page.locator('[name="'+name+'"]');
    const set=(name,value)=>f(name).fill(value);
    const pick=async sample=>{await page.evaluate(s=>window.sample=s,sample);await action('load')};
    const verify=async (selector,s)=>page.waitForFunction(([sel,s])=>document.querySelector(sel)?.textContent.includes(s),[selector,s]);
    const saved=key=>page.evaluate(k=>window.fixture.state.engineering[k],key);
    await view('designs');await set('name','Option A');await action('capture');
    await verify('.eng-status','captured');
    await set('name','Option B');await set('extra','500');await action('capture');
    await f('baseline').selectOption({label:'Option A'});await action('compare');await verify('.eng-result','$500.00');
    await action('export');await action('apply');assert.equal(await page.evaluate(()=>results.calls),0);
    await f('armed').check();await action('apply');assert.equal(await page.evaluate(()=>results.calls),1);
    await view('surveys');
    await pick('0 0 0\n30 0 0\n0 20 0\n30 20 5');await action('preview');await verify('.eng-result','Within tolerance');
    await action('export');await set('corner1','2');await set('corner2','4');await action('zone');
    assert.equal((await saved('zones'))[0].dz,5);
    await action('save');assert.equal((await saved('surveys'))[0].count,4);
    await view('projection');await f('lens').selectOption('epw8');await action('preview');await verify('.eng-result','Illuminance');
    await action('save');await verify('.eng-status','saved');await action('export');
    assert.equal((await saved('projection'))[0].min,1.18);
    await view('radio');await pick('name,type,mhz\nOperator,Intercom,530\nCaller,Mic,530.2');
    await verify('.eng-result','Preview');await action('commit');await verify('.eng-result','Too near');
    await action('report');await action('export');assert.equal((await saved('radio')).length,2);
    await view('measurements');await f('source').selectOption('box');
    await pick('label,x,y,z,hz,spl,arrivalMs\nFOH,-1,0,1.2,1000,101,6');
    await action('save');await verify('.eng-status','saved');await action('run');await verify('.eng-result','Calibrate Main');
    await action('export');await f('approve').check();await action('apply');
    assert.equal((await saved('speakers'))[0].gain,1);
    assert.equal((await saved('adjustments')).length,1);
    for(const size of [1024,1440]){
      await page.setViewportSize({width:size,height:900});
      for(const mode of ['designs','surveys','projection','radio','measurements']){
        await view(mode);
        assert.equal(await page.locator('.eng-status').innerText(),'',mode);
        assert(await page.evaluate(()=>document.documentElement.scrollWidth<=window.innerWidth),mode+' horizontal overflow');
      }
    }
    const results=await page.evaluate(()=>window.results);
    assert.equal(results.files.length,6);assert.deepEqual(errors,[]);
    console.log('All five workspaces passed. Saves, simulated recalls and exports',results);
  }catch(err){
    console.error('Current status',await page.locator('.eng-status').textContent().catch(()=>''),errors);throw err;
  }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
