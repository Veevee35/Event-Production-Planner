// Isolated Development automation scene only. Run with -TSAVPlannerQA -TSAVPlannerBridge.
'use strict';
const {readFileSync}=require('node:fs');
const assert=require('node:assert/strict');
const A=require('../ShowPlanner/coverage.js');
const dir=process.argv[2],url=new URL(readFileSync(dir+'/PlannerLocal.txt','utf8').trim());
assert.equal(url.hostname,'127.0.0.1');
const headers={'X-TSAV':url.hash.slice(1)};
async function call(path,payload){
 const r=await fetch(url.origin+'/api/'+path,payload?{method:'POST',headers:{...headers,'Content-Type':'application/json'},body:JSON.stringify(payload)}:{headers});
 assert.equal(r.status,200);return r.json();
}
function compare(native,expected){
 assert.equal(native.length,expected.length);
 for(let i=0;i<expected.length;i++)for(const k of ['x','y','z','tilt','yaw'])
  assert(Math.abs(native[i][k]-expected[i][k])<.00015,'Box '+(i+1)+' '+k+' '+native[i][k]+' vs '+expected[i][k]);
}
(async()=>{
 const api=await call('load');
 assert.equal(api.scene.name,'Production check');
 assert.equal(api.revision,0);
 for(const asset of ['/coverage.js','/coverage.css']){
  const res=await fetch(url.origin+asset,{headers});
  assert.equal(res.status,200);assert((await res.text()).length>1500);
 }
 const groups=api.scene.devices.filter(v=>v.speaker&&v.coverageEditable);
 const hang=groups.find(v=>v.flown&&v.qty>1);
 assert(hang&&groups.length>=2);
 for(const g of groups)compare(g.cabinets,A.layout(g,A.change(g)));
 const a=A.change(hang);
 const adjusted={...a,x:a.x+.25,y:a.y-.15,z:a.z+.9,yaw:-14,tilt:4.5,jointAnglesDeg:a.jointAnglesDeg.map((_,i)=>i*.5+1)};
 const send=proposal=>call('coverage',{session:api.session,revision:api.revision,...proposal});
 for(const invalid of [{coverageKey:'old'},{z:-1},{tilt:88},{jointAnglesDeg:[]},{jointAnglesDeg:[16,...a.jointAnglesDeg.slice(1)]}]){
  const reply=await send({...adjusted,...invalid});assert.equal(reply.ok,false);
 }
 const expected=A.layout(hang,adjusted),reply=await send(adjusted);
 assert.equal(reply.ok,true,reply.error);
 const after=await call('scene');
 const live=after.scene.devices.find(v=>v.id===hang.id);
 compare(live.cabinets,expected);
 assert.notEqual(live.coverageKey,a.coverageKey);
 assert.equal((await send(a)).ok,false,'Original geometry key must be stale');
 for(const g of groups.filter(v=>v!==hang))compare(after.scene.devices.find(v=>v.id===g.id).cabinets,g.cabinets);
 console.log('COVERAGE_NATIVE_PASS',groups.length,'groups,',live.cabinets.length,'adjusted, stale geometry and validation guards checked');
})().catch(e=>{console.error(e.stack);process.exitCode=1});
