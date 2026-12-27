// Real Chromium worklets and WebCodecs, synthetic microphones, one temporary
// Python host. Run with Node 22+, Playwright and its bundled Chromium.
// Optional PLANNER_TEST_KIT selects the extracted deployment kit.
'use strict';
const assert=require('node:assert/strict');
const {spawn}=require('node:child_process');
const {once}=require('node:events');
const {setTimeout:pause}=require('node:timers/promises');
const {chromium}=require('playwright');
const script=`
import server,tempfile,threading
from pathlib import Path
with tempfile.TemporaryDirectory() as td:
    with server.ProductionServer(('127.0.0.1',0),server.Handler) as srv:
        srv.database=Path(td)/'synthetic.sqlite'
        key=server.init(srv.database,'Show caller')
        print(srv.server_port,key,flush=True)
        t=threading.Thread(target=srv.serve_forever)
        t.start()
        try: input()
        finally:
            srv.shutdown()
            t.join()
`;
const n=15;
async function run(server,browser){
  const [line]=await once(server.stdout,'data');
  const [port,key]=String(line).trim().split(' ');
  const origin='http://127.0.0.1:'+port,show='test';
  async function api(action,body){
    const res=await fetch(origin+'/api',{method:'POST',
      headers:{'content-type':'application/json',Authorization:'Bearer '+key},
      body:JSON.stringify({action,...body})});
    const data=await res.json();
    assert.ok(res.ok,data.error);
    return data;
  }
  const {tag}=await api('seed',{tag:'0',db:{stock:[],shows:[{id:show,name:'Rehearsal',events:[],items:[]}]}});
  await api('publish',{tag,show,audience:'field',details:{version:1,id:show,show:'Rehearsal',venue:'Room',
    warehouse:'Warehouse',tasks:[],trips:[],events:[],units:[],cables:[]}});
  const accounts=await Promise.all(Array.from({length:n},(_,i)=>api('grant',{name:'Desk '+i,show,role:'technician',days:1})));
  const errors=[],pages=[];
  const parallel=fn=>Promise.all(pages.map(fn));
  for(let base=0;base<n;base+=3){
    const group=await Promise.all(accounts.slice(base,base+3).map(async(account,offset)=>{
      const i=base+offset;
      const page=await browser.newPage({viewport:{width:960,height:880}});
      page.setDefaultTimeout(20000);
      page.on('pageerror',e=>errors.push(e.message));
      await page.addInitScript(()=>{
        // Summaries only. Compare the complete sequence at each listener
        // with the source and discard all payload bytes immediately.
        const stats=window.testStats={tx:{},rx:{},peak:0,joined:0,open:0};
        function add(target,data,offset){
          const bytes=new Uint8Array(data.buffer||data,(data.byteOffset||0)+offset,data.byteLength-offset);
          let sum=target.sum||0;
          for(const b of bytes)sum=(Math.imul(sum,31)+b)>>>0;
          target.sum=sum;
          target.count=(target.count||0)+1;
          target.bytes=(target.bytes||0)+bytes.length;
        }
        const connect=AudioNode.prototype.connect;
        AudioNode.prototype.connect=function(dest,...args){
          if(dest===this.context.destination){
            const meter=this.context.createAnalyser(),buf=new Float32Array(256);
            connect.call(this,meter);
            setInterval(()=>{meter.getFloatTimeDomainData(buf);stats.peak=Math.max(stats.peak,...buf)},80);
          }
          return connect.call(this,dest,...args);
        };
        window.WebSocket=class extends WebSocket{
          send(data){
            if(data.byteLength)add(stats.tx,data,data.byteLength===640?0:4);
            return super.send(data);
          }
          constructor(...args){
            super(...args);
            this.addEventListener('message',e=>{
              if(e.data instanceof ArrayBuffer){
                const id=new DataView(e.data).getUint32(0,true);
                add(stats.rx[id]??={},e.data,4);
              }else{
                const msg=JSON.parse(e.data);
                if(msg.type==='roster'){
                  stats.members=msg.members;
                  stats.joined=msg.members.filter(m=>m.listen.length===2).length;
                  stats.open=msg.members.filter(m=>m.talk.length===2).length;
                }
                if(msg.type==='error')throw Error(msg.message);
              }
            });
          }
        };
      });
      await page.goto(origin);
      await page.fill('#key',account.key);
      await page.click('#login button');
      await page.click('.rc-launch');await page.click('.rc-join');
      await page.waitForSelector('.rc-listen');
      if(i%3===0){
        await page.click('.rc-setup summary');
        await page.selectOption('.rc-codec','pcm');
        await page.click('.rc-setup summary');
      }
      await page.click('.rc-listen');
      await page.check('[data-listen="Audio"]');await page.check('[data-talk="Audio"]');
      await page.click('.rc-mic');
      await page.waitForFunction(()=>!document.querySelector('.rc-live').disabled);
      return page;
    }));
    pages.push(...group);
  }
  await parallel(p=>p.waitForFunction(n=>testStats.joined===n,n));
  await parallel(p=>p.evaluate(()=>document.querySelector('.rc-live').click()));
  await parallel(p=>p.waitForFunction(n=>testStats.open===n&&testStats.tx.count>10,n));
  await pause(6000);
  await parallel(p=>p.evaluate(()=>document.querySelector('.rc-live').click()));
  await parallel(p=>p.waitForFunction(()=>testStats.open===0));
  const results=await parallel(p=>p.evaluate(()=>testStats));
  assert.deepEqual(errors,[]);
  let opus=0,pcm=0,bytes=0;
  for(const [i,source] of results.entries()){
    const stream=source.members.find(m=>m.id===accounts[i].id).stream;
    assert.ok(source.peak>.0001,'Playback silent at desk '+i);
    assert.ok(source.tx.count>=220,'Too few frames from desk '+i+' ('+source.tx.count+')');
    if(i%3===0){
      assert.equal(source.tx.count*640,source.tx.bytes);
      pcm+=source.tx.count;
    }else{
      assert.ok(source.tx.bytes/source.tx.count<180,'Not compressed '+i);
      opus+=source.tx.count;
      bytes+=source.tx.bytes;
    }
    for(const [j,dest] of results.entries()){
      if(i===j)assert.equal(dest.rx[stream],undefined,'Self echo');
      else assert.deepEqual(dest.rx[stream],source.tx,'Inconsistent frames from '+i+' to '+j);
    }
  }
  console.log(JSON.stringify({users:n,simultaneousChannels:2,activeSeconds:6,senders:{pcm:5,opus:10},
    frames:{pcm,opus},delivered:(pcm+opus)*(n-1),opusMeanBytes:Math.round(bytes/opus),audibleOutputs:n}));
}
(async()=>{
  const browser=await chromium.launch({headless:true,args:['--use-fake-device-for-media-stream',
    '--use-fake-ui-for-media-stream','--disable-background-timer-throttling','--disable-renderer-backgrounding']});
  const server=spawn(process.env.PYTHON||'python',['-B','-c',script],{cwd:process.env.PLANNER_TEST_KIT||__dirname,stdio:['pipe','pipe','inherit']});
  try{await run(server,browser)}
  finally{await browser.close();server.stdin.end('\n')}
})().catch(e=>{console.error(e);process.exitCode=1});
