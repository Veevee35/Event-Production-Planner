// Launch the real Operations desk with synthetic warehouse data and a local save adapter.
'use strict';
const {chromium}=require('playwright');
const {once}=require('node:events'),http=require('node:http'),fs=require('node:fs'),path=require('node:path');
const assert=require('node:assert/strict');
const day=n=>new Date(Date.now()+n*86400000).toISOString().slice(0,10);
const product=(key,name,owned,capital,cost)=>({key,name,category:'Video',owned,spec:{family:'Video',io:'SDI',capital,cost}});
const stock=[product('led','500 mm LED cabinet',48,435,12),product('switch','Presentation switcher',1,6700,175),
 product('cam','Studio camera chain',3,4900,75),product('scaler','Legacy scaler',2,560,35)];
const create=(id,name,days,items)=>({id,name,items:Object.entries(items).map(([key,qty])=>({key,qty,ordered:0})),events:[],
 start:day(days)+'T07:30',end:day(days+3)+'T20:00'});
const shows=[create('Summit','Executive summit',30,{led:72,switch:1,cam:3}),
  create('archive','Televised panel',-640,{scaler:2}),
  ...[1,2,3,4,5,6].map(i=>create('tour'+i,'Tour date '+i,-36*i,{led:60,switch:1,cam:2}))];
for(const s of shows.slice(2))s.rentals=[{id:'order'+s.id,qty:12,key:'led',pickup:s.start,due:s.end,pickedAt:s.start,returnedAt:s.end,
 status:'returned',notes:'',quoteId:'quote',quotes:[{id:'quote',unit:85,vendor:'Regional supplier',fees:175,notes:''}]}];
let tag=1,db={stock,shows};
const server=http.createServer(async(req,res)=>{
 const url=new URL(req.url,'http://127.0.0.1');
 if(url.pathname.startsWith('/api/')){
  let raw='';for await(const part of req)raw+=part;
  if(url.pathname==='/api/desk/save'){db=JSON.parse(raw).db;tag++}
  res.setHeader('Content-Type','application/json');
  return res.end(JSON.stringify({db,tag:String(tag),projects:[]}));
 }
 const file=path.join(__dirname,'../ShowPlanner',url.pathname.slice(1));
 if(!/^\/[\w.-]+\.(js|html|css)$/.test(url.pathname)||!fs.existsSync(file))return res.writeHead(404).end();
 res.setHeader('Content-Type',file.endsWith('.js')?'text/javascript':file.endsWith('.css')?'text/css':'text/html');
 res.end(fs.readFileSync(file));
});
async function run(browser){
 const p=await browser.newPage({viewport:{width:1430,height:940}}),errors=[];
 p.setDefaultTimeout(6000);p.on('pageerror',e=>{errors.push(e.message);console.error(e.message)});
 await p.goto('http://127.0.0.1:'+server.address().port+'/desk.html#mock!calendar');
 const tab=async()=>{
  await p.click('[data-tabs^=budget]');await p.click('#purchasing');await p.waitForSelector('[data-purchasing]');
 };
 await tab();
 const save=async()=>{
  await p.click('#modal [type=submit]');await p.waitForSelector('#modal',{state:'hidden'});
  await p.waitForSelector('#toast',{state:'hidden'});
 };
 await p.click('[data-buy=inputs]');
 await p.fill('#modal [name=qty]','12');await p.fill('#modal [name=repeat]','80');
 await p.fill('#modal [name=overhead]','35');await save();
 assert.equal(db.stock[0].sourcing.qty,12);
 await p.click('[data-buy=lead]');
 await p.fill('#modal [name=label]','Annual dealer meeting');
 await p.fill('#modal [name=date]',day(45));await p.fill('#modal [name=qty]','14');
 await p.fill('#modal [name=margin]','80');await save();
 assert.equal(db.stock[0].sourcing.opportunities.length,1);
 await p.reload();await tab();
 const data=await p.innerText('[data-purchasing]');
 assert.match(data,/Buy 12/);assert.match(data,/Retire review/);assert.match(data,/Annual dealer meeting/);
 assert.equal(await p.evaluate(()=>document.documentElement.scrollWidth>innerWidth),false);
 if(process.env.PURCHASING_IMAGE)await p.screenshot({path:process.env.PURCHASING_IMAGE});
 await p.click('[data-buy=edit0]');
 await p.selectOption('#modal [name=kind]','Closed');await save();
 assert.equal(db.stock[0].sourcing.opportunities[0].kind,'Closed');
 assert.equal(db.stock[0].owned,48);
 assert.deepEqual(errors,[]);
 console.log('Purchase model and opportunity saved, reopened and closed with no change to physical stock.');
}
(async()=>{
 const browser=await chromium.launch({headless:true});
 try{server.listen(0,'127.0.0.1');await once(server,'listening');await run(browser)}
 finally{await browser.close();server.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
