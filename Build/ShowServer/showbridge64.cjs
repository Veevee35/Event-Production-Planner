#!/usr/bin/env node
// Optional edge adapter. Run on a control station, never in the Production Server process.
'use strict';
const fs=require('node:fs'),http=require('node:http'),udp=require('node:dgram');
const {randomUUID,randomBytes}=require('node:crypto');
const {isIPv4}=require('node:net');
const buttons={standby:'Standby',go:'Go',hold:'Hold',cancel:'Cancel',mute:'Mute',activity:'Activity'};
function endpoint(value,field,withPort=true){
 const [ip,p,...extra]=String(value).split(':');
 if(!isIPv4(ip)||extra.length||(withPort?!/^\d{1,5}$/.test(p)||!+p||+p>65535:p!==undefined))throw Error('Invalid '+field);
 return {ip,port:+p};
}
function config(argv){
 const opts={};
 const flags=['write','simulate','osc-input'];
 const strings=['server','key-file','show','atem','me','osc-peer','osc-listen','companion','map'];
 while(argv.length){
  const raw=argv.shift(),k=raw.slice(2);
  if(!raw.startsWith('--')||Object.hasOwn(opts,k))throw Error('Check bridge arguments.');
  if(flags.includes(k))opts[k]=true;
  else if(strings.includes(k)&&argv[0]&&!argv[0].startsWith('--'))opts[k]=argv.shift();
  else throw Error('Unknown option or missing value: '+raw);
 }
 const url=new URL(opts.server);
 if((url.protocol!=='https:'&&!(url.hostname==='127.0.0.1'&&url.protocol==='http:'))||
    url.pathname!=='/'||url.search||url.hash||url.username||url.password)throw Error('Use the HTTPS Production Server origin.');
 if(!opts['key-file']||!opts.show)throw Error('Provide --key-file and --show.');
 if(!!opts.simulate===!!opts.atem)throw Error('Choose --simulate or --atem with the switcher IPv4 address.');
 if(opts.atem)endpoint(opts.atem,'ATEM',false);
 const me=+(opts.me||1);
 if(!Number.isInteger(me)||me<1||me>16)throw Error('Check --me.');
 if(opts['osc-input']&&!opts['osc-listen'])throw Error('Choose --osc-listen before enabling input.');
 if(!!opts['osc-listen']!==!!opts['osc-peer'])throw Error('Provide both OSC endpoints.');
 const map=opts.map?JSON.parse(fs.readFileSync(opts.map,'utf8')):{};
 if(!map||typeof map!=='object'||Array.isArray(map)||Object.entries(map).some(([k,v])=>
  !Object.hasOwn(buttons,k)||typeof v!=='string'||!/^\/[A-Za-z0-9_./-]{1,127}$/.test(v)))throw Error('Check the OSC input address map.');
 const addresses=Object.fromEntries(Object.entries(buttons).map(([k,v])=>[map[k]||'/epp/'+k,v]));
 if(Object.keys(addresses).length!==Object.keys(buttons).length)throw Error('Use distinct OSC addresses.');
 return {...opts,me:me-1,addresses,url:url.origin+'/api',
  in:opts['osc-listen']&&endpoint(opts['osc-listen'],'OSC listener'),
  out:opts['osc-peer']&&endpoint(opts['osc-peer'],'OSC peer'),
  local:opts.companion&&endpoint('127.0.0.1:'+opts.companion,'Companion port')};
}
function stringOSC(s){
 const t=Buffer.from(String(s).split('\0')[0]),out=Buffer.alloc((t.length+4)&~3);
 t.copy(out);return out;
}
const feedback=(address,value)=>Buffer.concat([stringOSC(address),stringOSC(',s'),stringOSC(value)]);
function buttonOSC(packet,addresses){
 if(!Buffer.isBuffer(packet)||packet.length>160||packet.length%4)return;
 const end=packet.indexOf(0);
 if(end<1)return;
 const path=packet.toString('utf8',0,end);
 if(!Object.hasOwn(addresses,path)||!packet.subarray(0,(end+4)&~3).equals(stringOSC(path)))return;
 const off=(end+4)&~3;
 if(off+8!==packet.length)return;
 const tag=packet.toString('ascii',off,off+4);
 if((tag===',i\0\0'&&packet.readInt32BE(off+4)===1)||(tag===',f\0\0'&&packet.readFloatBE(off+4)===1))
  return {button:addresses[path],path};
}
function snapshot(atem,opts,simulation){
 const inputs=atem?.state?.inputs||{},me=atem?.state?.video?.mixEffects?.[opts.me];
 const name=n=>String(inputs[n]?.longName||inputs[n]?.shortName||'Input '+n).slice(0,64);
 const pgm=me?.programInput??0,pvw=me?.previewInput??0;
 const remaining=me?.transitionPosition?.remainingFrames;
 const style=['Mix','Dip','Wipe','DVE','Sting'][me?.transitionProperties?.style]||'Transition';
 return opts.simulate?{...simulation,program:'Camera '+simulation.pgm,preview:'Camera '+simulation.pvw,simulated:true,connected:true,writable:!!opts.write,info:'Simulated ATEM'}:
  {program:me?name(pgm):'',preview:me?name(pvw):'',pgm,pvw,simulated:false,connected:!!me,writable:!!me&&!!opts.write,
   transition:me?.transitionPosition?.inTransition?style+' · '+remaining+' frames left':'Idle · '+style,
   info:me?'ATEM M/E '+(opts.me+1):'Waiting for ATEM M/E '+(opts.me+1)};
}
async function switchCommand(device,opts,sim,cmd){
 const s=snapshot(device,opts,sim);
 if(!s.writable||s.pgm!==cmd.pgm||s.pvw!==cmd.pvw||!s.connected)throw Error('Inputs changed or controls disabled');
 if(!['Program','Preview','Cut','Auto'].includes(cmd.button))throw Error('Unknown switcher button');
 if(cmd.button==='Program'||cmd.button==='Preview'){
  if(!Number.isInteger(cmd.input)||cmd.input<0||cmd.input>65535)throw Error('Invalid input');
  if(opts.simulate)sim[cmd.button==='Preview'?'pvw':'pgm']=cmd.input;
  else{
   if(!device.state?.inputs?.[cmd.input])throw Error('Input unavailable');
   await device['change'+cmd.button+'Input'](cmd.input,opts.me);
  }
 }else if(opts.simulate)[sim.pgm,sim.pvw]=[sim.pvw,sim.pgm];
 else await device[cmd.button==='Cut'?'cut':'autoTransition'](opts.me);
}
function statusForCompanion(reply){
 const {Surface,Bridge,A,B}=reply.slots||{};
 return {phase:reply.phase,cue:reply.cue,armed:!!Surface,mic:!!Surface?.mic,code:Surface?.timecode||'',last:Surface?.result||'',
  program:Bridge?.program||'',preview:Bridge?.preview||'',simulation:!!Bridge?.simulated,paired:!!(A&&B&&A.digest===B.digest)};
}
function localServer(token,state,send){
 return http.createServer(async(req,res)=>{
  res.setHeader('Content-Type','application/json');res.setHeader('Cache-Control','no-store');
  const out=(code,row)=>res.writeHead(code).end(JSON.stringify(row));
  if(req.headers.origin||req.headers.authorization!=='Bearer '+token)return out(403,{error:'Unpaired controller.'});
  const latest=state();
  if(!latest)return out(503,{error:'Bridge offline.'});
  if(req.method==='GET'&&req.url==='/status')return out(200,statusForCompanion(latest));
  const key=req.url.match(/^\/press\/([a-z]+)$/)?.[1];
  if(req.method!=='POST'||!Object.hasOwn(buttons,key))return out(404,{error:'Unknown button.'});
  try{await send(buttons[key]);out(200,{queued:true})}
  catch(e){out(409,{error:e.message})}
 });
}

async function run(opts){
 const key=fs.readFileSync(opts['key-file'],'utf8').trim();
 if(!key||/\s/.test(key))throw Error('Supply one planner key as plain text.');
 const sid=randomUUID();
 async function api(args){
  const r=await fetch(opts.url,{method:'POST',redirect:'error',signal:AbortSignal.timeout(1800),
    headers:{Authorization:'Bearer '+key,'Content-Type':'application/json'},
    body:JSON.stringify({action:'live',op:'hardware',show:opts.show,...args})});
  const data=await r.json();
  if(!r.ok)throw Error(data.error||'Server refused command');
  return data;
 }
 // Check the booking before connecting to any devices.
 await api({task:'view'});
 let last=null,when=0,pressed=0,sending=false,online=false,oscReady=false,oscIn='',oscOut='',receipt='',priorError='',exiting=false;
 const current=()=>last&&Date.now()-when<1200?last:null;
 const sim={pgm:1,pvw:2,transition:'Idle'};
 let atem,osc,panel;
 if(!opts.simulate){
  const {Atem}=require('atem-connection');
  atem=new Atem();
  atem.on('connected',()=>{online=true;receipt='';console.log('ATEM connected.')});
  atem.on('disconnected',()=>{online=false;receipt='';console.warn('ATEM disconnected.')});
  atem.on('error',()=>console.warn('ATEM connection error.'));
  await atem.connect(opts.atem);
 }
 const send=async button=>{
  const state=current(),desk=state?.slots.Surface;
  if(!desk)throw Error('No desk enabled for remote keys.');
  if(sending||Date.now()-pressed<300)throw Error('Wait before pressing another key.');
  sending=true;pressed=Date.now();
  try{
   await api({task:'send',slot:'Surface',sid:desk.sid,bridge:sid,button,nonce:randomUUID(),
    version:state.version,bookingEpoch:state.bookingEpoch});
  }finally{sending=false}
 };
 if(opts.in){
  osc=udp.createSocket('udp4');
  osc.on('error',()=>{oscReady=false;console.warn('OSC port unavailable. Check the local bind address.')});
  osc.on('message',(data,peer)=>{
   if(!opts['osc-input']||peer.address!==opts.out.ip)return;
   const press=buttonOSC(data,opts.addresses);
   if(!press)return;
   oscIn=press.path;
   send(press.button).catch(e=>{oscIn=press.path+' · refused';console.warn(e.message)});
  });
  osc.bind(opts.in.port,opts.in.ip,()=>{oscReady=true;console.log('OSC active. Input '+(opts['osc-input']?'enabled':'disabled')+'.')});
 }
 if(opts.local){
  const token=randomBytes(20).toString('hex');
  panel=localServer(token,current,send);
  panel.on('error',()=>console.warn('Companion listener unavailable.'));
  panel.listen(opts.local.port,'127.0.0.1',()=>console.log('Companion local pairing token (private, changes on restart): '+token));
 }
 const lastSent={};
 let priorSequence;
 const update=reply=>{
  const s=statusForCompanion(reply);
  for(const k of ['phase','cue','program','preview','code','last']){
   if(lastSent[k]===s[k])continue;
   lastSent[k]=s[k];
   const addr='/epp/'+k;
   osc.send(feedback(addr,s[k]),opts.out.port,opts.out.ip);
   oscOut=addr+' '+s[k];
  }
  // The first contact is a state snapshot. Never emit a stale trigger on startup.
  if(priorSequence!==undefined&&priorSequence!==reply.sequence&&reply.sequence&&reply.phase==='Go'){
   osc.send(feedback('/epp/fired',reply.cue),opts.out.port,opts.out.ip);
   oscOut='/epp/fired '+reply.cue;
  }
  priorSequence=reply.sequence;
 };
 console.log('Device adapter started. '+(opts.simulate?'Simulated switcher.':'Physical switcher.')+(opts.write?' Switch commands allowed.':' Monitor only.'));
 const cycle=async()=>{
  const start=Date.now();
  try{
   const status={...snapshot(online?atem:null,opts,sim),osc:oscReady,oscIn,oscOut,receipt};
   const reply=await api({task:'pulse',slot:'Bridge',sid,status});
   if(exiting)return;
   if(Date.now()-start>1200)throw Error('Slow reply. Discarded device actions.');
   last=reply;when=Date.now();
   if(oscReady)update(reply);
   if(reply.action){
    const action=reply.action;
    try{
     await switchCommand(online?atem:null,opts,sim,action);
     receipt=action.button+' accepted · '+action.by;
    }catch(e){receipt=action.button+' refused · '+e.message}
   }
   priorError='';
  }catch(e){
   last=null;priorSequence=undefined;
   if(e.message!==priorError)console.warn('Adapter offline:',e.message);
   priorError=e.message;
  }
  if(!exiting)setTimeout(cycle,Math.max(40,300-(Date.now()-start)));
 };
 const close=async()=>{
  if(exiting)return;
  exiting=true;
  panel?.close();if(oscReady)osc.close();
  await Promise.allSettled([api({task:'leave',slot:'Bridge',sid}),atem?.disconnect()]);
  await atem?.destroy();
 };
 process.once('SIGINT',close);process.once('SIGTERM',close);
 await cycle();
}
module.exports={endpoint,config,stringOSC,feedback,buttonOSC,snapshot,switchCommand,statusForCompanion,localServer};
if(require.main===module){
 (async()=>run(config(process.argv.slice(2))))().catch(err=>{console.error('Bridge startup failed:',err.message);process.exit(1)});
}
