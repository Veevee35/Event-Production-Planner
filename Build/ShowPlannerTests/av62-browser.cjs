// Exercise the actual desk and planner pages with synthetic room data and a simulated host bridge.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {chromium}=require('playwright'),net=require('../ShowPlanner/network.js');
const base=path.join(__dirname,'../ShowPlanner');
const origin='http://127.0.0.1:18261',exportsSeen={},errors=[];
const wall={id:'main',category:'Video',key:'panel:main',model:'500 mm',name:'Upstage wall',x:0,y:0,z:2,yaw:0,columns:12,rows:6,qty:72,
  tileWidth:192,tileHeight:192,cabinetWidth:.5,cabinetHeight:.5,tilePixels:36864,panelGrid:Array.from({length:72},(_,i)=>[i%12,Math.floor(i/12)])};
const camera=(name,x,y)=>({id:name,name,key:'camera',category:'Video',model:'Camera',x,y,z:2,qty:1});
const lights=Array.from({length:8},(_,i)=>({id:'light'+i,name:'Key '+(i+1),model:'Profile',mode:'Standard',key:'light:profile',category:'Lighting',address:1+16*i,span:16,universe:1,qty:1,x:2,y:i,z:6}));
const scene={id:'example',name:'Northstar Leadership Summit',devices:[wall,camera('FOH',17,0),camera('Stage left',8,5),camera('Stage right',6,-8),...lights],room:{width:24,depth:32}};
const network=net.empty();
const show={id:'test',identity:'example',name:scene.name,start:'2027-01-14T08:00',end:'2027-01-14T21:00',venue:'Grand Ballroom',events:[],items:[],network,
  production:{cases:[],tasks:[],routes:[],power:[],checks:{},cables:['Playback','Camera 1','Camera 2','Switcher','Intercom','Stage'].map((name,i)=>({id:'c'+i,from:name,to:'FOH switch',media:'Cat6 RJ45'}))}};
let next=0;
net.importRuns(network,net.runs(show),()=>String(++next));
const sw=network.nodes.find(n=>n.kind==='switch');
sw.ip='10.5.1.5';
sw.ports.forEach((r,i)=>r.name='LAN '+(i+1));
let saved={},revision=1;
const sample=()=>[{address:sw.ip,timestamp:Date.now()/1000,seconds:.25,ports:sw.ports.map((p,i)=>({label:p.name,speed:1000,rx:i===5?0:20+i*45,tx:i===5?0:i===2?875:100+i*6,errors:i===3?4:0,link:i===5?2:1}))}];
function rig(type){
  const profiles=['Standard','Extended'].map((mode,i)=>({mode,name:'Example',profile:'A',span:i?20:16,functions:[{attribute:'Pan',offset:1+i,bytes:2,lsb:false}]}));
  const fixtures=type==='mvr'?lights.map((l,i)=>({...l,profile:'A',address:i===4?62:l.address})):[];
  return JSON.stringify({profiles,fixtures,warnings:[]});
}
async function run(){
  const browser=await chromium.launch({headless:true});
  const page=await browser.newPage({viewport:{width:1500,height:1060}});
  page.setDefaultTimeout(6500);
  page.on('pageerror',err=>errors.push(err.message));
  const shot=async name=>{
    if(process.env.PLANNER_AV_SHOTS){
      await page.locator('#toast').waitFor({state:'hidden'});
      await page.mouse.move(10,10);await page.evaluate(()=>scrollTo(0,0));
      await page.screenshot({path:path.join(process.env.PLANNER_AV_SHOTS,name+'.png')});
    }
  };
  try{
    await page.route('**/*',async route=>{
      const req=route.request(),url=new URL(req.url());
      if(url.origin==='http://127.0.0.1:38272'){
        assert.equal(req.headers().authorization,'Bearer '+'A'.repeat(32));
        return route.fulfill({json:sample(),headers:{'Access-Control-Allow-Origin':origin}});
      }
      if(url.origin!==origin)return route.abort();
      if(url.pathname.startsWith('/api/')){
        const data=req.postDataJSON()||{};
        if(url.pathname==='/api/export'){exportsSeen[data.name]=data.text;return route.fulfill({json:{file:data.name}})}
        if(url.pathname==='/api/pick')return route.fulfill({json:{text:data.name==='csv'?exportsSeen['MagicQ-heads.csv']:rig(data.name)}});
        if(url.pathname==='/api/save'){saved=data;revision++}
        return route.fulfill({json:{scene,initialTab:'engineering',session:'example',revision,embedded:true,plan:{state:{}},tag:'1',projects:[],db:{shows:[show],stock:[]}}});
      }
      const file=path.join(base,path.basename(url.pathname));
      if(!fs.existsSync(file))return route.fulfill({status:404,body:''});
      return route.fulfill({path:file});
    });
    const action=k=>page.locator('[data-eng="'+k+'"]').click();
    const view=k=>page.locator('[data-view="'+k+'"]').click();
    const field=k=>page.locator('.eng-body [name="'+k+'"]');
    const verify=(selector,text)=>page.waitForFunction(([sel,text])=>document.querySelector(sel)?.textContent.includes(text),[selector,text]);
    await page.goto(origin+'/index.html#test');
    await view('walllab');await field('backup').selectOption('loop');await action('run');
    await verify('.eng-result','72 active cabinets');await shot('AVWall62');
    await field('pattern').selectOption('seam');await action('png');
    await verify('#toast','LED-seam');
    const png=Buffer.from(exportsSeen['LED-seam-2304x1152.png'],'base64');
    assert.equal(png.readUInt32BE(16),2304);assert.equal(png.readUInt32BE(20),1152);
    assert.deepEqual(await page.locator('.eng-result canvas').evaluate(c=>Array.from(c.getContext('2d').getImageData(0,0,1,1).data)),[255,255,255,255]);
    await action('export');await action('save');
    assert.equal(exportsSeen['LED-study.csv'].split(/\r?\n/).length,73);
    await view('shotlab');await field('camera').selectOption('Stage right');await field('sensor').fill('24');await field('lens').fill('60');await field('fps').fill('59.94');await action('run');
    await verify('.eng-result','Stage right');await shot('AVCamera62');await action('save');await action('export');
    await view('consolelab');await field('aliases').fill('Profile | Standard = Profile_Standard');await action('save');await action('magic');
    await verify('#toast','MagicQ');await action('csv');await verify('.eng-result','Match');
    await action('mvr');await verify('.eng-result','Repatch');await shot('AVPatch62');
    await action('gdtf');await verify('[data-map]','Moved');await action('channels');
    await verify('#toast','GDTF-offsets');assert.ok(exportsSeen['GDTF-offsets.csv'].includes('Moved'));
    assert.ok(JSON.stringify(saved).includes('videoPlans'));
    await page.goto(origin+'/desk.html#test!calendar');
    await page.locator('[data-tabs^=labels]').click();await page.locator('#network').click();
    await page.locator('[data-net=tab][data-id=Monitor]').click();
    await page.locator('[data-net=mapping]').click();await verify('#toast','Switch-ports');
    assert.equal(JSON.parse(exportsSeen['Switch-ports.json']).switches[0].ports[0].index,null);
    await page.locator('[data-session-code]').fill('A'.repeat(32));await page.locator('[data-net=watch]').click();
    await verify('[data-telemetry]','High utilization');await shot('AVNetwork62');
    await page.locator('[data-net=telemetry]').click();await verify('#toast','Switch-status');
    assert.ok(exportsSeen['Switch-status.csv'].includes('New errors'));await page.locator('[data-net=stop]').click();
    assert.equal(await page.locator('[data-telemetry]').textContent(),'');
    assert.deepEqual(errors,[]);
    console.log('Passed LED raster, 72-cabinet patch, camera, MagicQ, MVR, GDTF and network monitor with a simulated local bridge.');
  }catch(e){
    console.error(await page.locator('body').innerText().then(x=>x.slice(0,1700)),errors);
    throw e;
  }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1});
