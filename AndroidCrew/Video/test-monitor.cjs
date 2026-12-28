// Run with Node and Playwright Chromium. All traffic stays in this isolated test.
'use strict';
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const path=require('node:path');
(async()=>{
  const browser=await chromium.launch();
  try {
    const page=await browser.newPage({viewport:{width:384,height:816},isMobile:true,hasTouch:true});
    const errors=[],network=[];
    page.setDefaultTimeout(3500);
    page.on('pageerror',e=>errors.push(e.message));
    const origin='https://appassets.androidplatform.net';
    const html='<!doctype html><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1"><link rel="stylesheet" href="monitor.css"><style>body{background:#0a101a;margin:16px}</style><div id="target"></div><script src="monitor.js"></script>';
    const encoder=await browser.newPage();
    let ended=false;
    await page.route('**/*',async r=>{
      const req=r.request(),url=new URL(req.url());
      if(url.origin===origin) {
        if(url.pathname==='/') return r.fulfill({contentType:'text/html',body:html});
        if(/^\/monitor\.(css|js)$/.test(url.pathname)) return r.fulfill({path:path.join(__dirname,'..','assets',url.pathname.slice(1))});
        return r.abort();
      }
      network.push(req.url());
      if(url.hostname==='video.invalid' && url.pathname.startsWith('/stream/whep')){
        const headers={'Access-Control-Allow-Origin':origin,'Access-Control-Expose-Headers':'Location',
          'Access-Control-Allow-Methods':'POST, DELETE, OPTIONS','Access-Control-Allow-Headers':'content-type'};
        if(req.method()==='OPTIONS')return r.fulfill({status:204,headers});
        if(url.pathname==='/stream/whep/channel' && req.method()==='DELETE'){
          ended=true;return r.fulfill({status:204,headers});
        }
        const sdp=await encoder.evaluate(async offer=>{
          const peer=window.peer=new RTCPeerConnection({iceServers:[]});
          const canvas=document.createElement('canvas');
          const ctx=canvas.getContext('2d');
          setInterval(()=>{ctx.fillStyle='#2489b4';ctx.fillRect(0,0,300,150);},100);
          await peer.setRemoteDescription({type:'offer',sdp:offer});
          const stream=canvas.captureStream(10);
          peer.addTrack(stream.getVideoTracks()[0],stream);
          await peer.setLocalDescription(await peer.createAnswer());
          if(peer.iceGatheringState!=='complete')await new Promise(resolve=>{
            const timer=setTimeout(resolve,2000);
            peer.onicegatheringstatechange=()=>{if(peer.iceGatheringState==='complete'){clearTimeout(timer);resolve();}};
          });
          return peer.localDescription.sdp;
        },req.postData());
        return r.fulfill({status:201,headers:{...headers,Location:'/stream/whep/channel'},contentType:'application/sdp',body:sdp});
      }
      if(url.href==='https://video.invalid/program.mjpg')
        return r.fulfill({contentType:'image/png',body:Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=','base64')});
      return r.abort();
    });
    await page.goto(origin);
    const click=sel=>page.locator(sel).click();
    const open=mode=>click('[data-view="'+mode+'"]');
    const start=demo=>page.evaluate(flag=>{
      window.takes=0;window.comms=0;
      CrewMonitor.mount(document.querySelector('#target'),{demo:flag,onTally:()=>takes++,onComms:()=>comms++});
      CrewMonitor.show('program');
    },demo);
    const fit=async()=>assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),'Horizontal overflow');
    await start(true);
    for(const [width,height] of [[320,600],[360,800],[412,926],[812,384]]){
      await page.setViewportSize({width,height});
      for(const mode of ['program','preview','multiview','camera']){
        await open(mode);await fit();
        assert(await page.locator('canvas').isVisible());
        assert.equal(await page.locator('canvas').evaluate(c=>c.getContext('2d').getImageData(20,20,1,1).data[3]),255);
      }
    }
    await page.setViewportSize({width:384,height:816});
    assert.equal(await page.locator('.cm-lamp').textContent(),'On air · CAM 1');
    await click('.cm-demo button');
    assert.equal(await page.locator('.cm-lamp').textContent(),'Preview · CAM 1');
    await click('.cm-demo button');
    assert.equal(await page.evaluate(()=>takes),1);
    await open('multiview');
    await page.locator('canvas').dblclick({position:{x:238,y:121}});
    assert(await page.locator('.cm-reset').isVisible());
    await click('.cm-fill');
    assert(await page.locator('.cm-exit').isVisible());
    for(const expect of [true,true,false])assert.equal(await page.evaluate(()=>CrewMonitor.back()),expect);
    await click('.cm-comms');
    assert.equal(await page.evaluate(()=>comms),1);
    assert.equal(network.length,0);
    await start(false);
    await open('camera');
    await page.evaluate(()=>CrewMonitor.update({program:'CAM 3',preview:'Camera 2'}));
    await click('.cm-usepvw');
    assert.equal(await page.locator('.cm-lamp').textContent(),'Preview · Camera 2');
    await page.evaluate(()=>CrewMonitor.update({program:'camera 2',preview:'CAM 3'}));
    assert.equal(await page.locator('.cm-lamp').textContent(),'On air · Camera 2');
    await page.evaluate(()=>CrewMonitor.update({program:'',preview:''}));
    assert.equal(await page.locator('.cm-lamp').textContent(),'No tally · Camera 2');
    await click('.cm-retry');
    const input=page.locator('.cm-fields input').first();
    for(const bad of ['http://video.invalid/x','https://a:b@video.invalid/x','javascript:alert(1)',origin+'/x']) {
      await input.fill(bad);await click('.cm-apply');
      assert(await page.locator('.cm-error').isVisible());
    }
    assert.equal(network.length,0);
    await input.fill('https://video.invalid/program.mjpg');await click('.cm-apply');
    await page.locator('.cm-fill').waitFor({state:'visible'});
    assert.equal(network[0],'https://video.invalid/program.mjpg');
    await page.evaluate(()=>CrewMonitor.show(null));
    assert.equal(await page.locator('img,video,canvas').count(),0);
    await page.evaluate(()=>CrewMonitor.show('program'));
    await page.locator('.cm-fill').waitFor({state:'visible'});
    await click('.cm-config summary');
    await input.fill('https://video.invalid/offline.mp4');await click('.cm-apply');
    await page.locator('.cm-retry').waitFor({state:'visible'});
    assert.equal(await page.locator('.cm-status').textContent(),'Video unavailable');
    await click('.cm-config summary');
    await input.fill('https://video.invalid/stream/whep');await click('.cm-apply');
    await page.locator('.cm-fill').waitFor({state:'visible',timeout:12000});
    const readLevel=()=>page.locator('video').evaluate(v=>[v.muted,v.volume]);
    assert.deepEqual(await readLevel(),[true,.5]);
    await click('.cm-sound');
    await page.evaluate(()=>CrewMonitor.update({ifb:true}));
    assert.deepEqual(await readLevel(),[false,.1]);
    await page.evaluate(()=>CrewMonitor.update({ifb:false}));
    assert.deepEqual(await readLevel(),[false,.5]);
    // The request event can fire before the mock server has processed the DELETE.
    const removed=page.waitForResponse(res=>res.request().method()==='DELETE' &&
      res.url()==='https://video.invalid/stream/whep/channel' && res.status()===204,{timeout:3000});
    await page.evaluate(()=>CrewMonitor.destroy());
    await removed;
    assert(ended);
    await encoder.close();
    assert.equal(await page.locator('.cm-panel').count(),0);
    assert.deepEqual(errors,[]);
    console.log('Monitor fit, test patterns, tally, camera, crop, controls, secure URL validation, image playback, local WHEP video, IFB ducking, recovery and cleanup passed.');
  } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
