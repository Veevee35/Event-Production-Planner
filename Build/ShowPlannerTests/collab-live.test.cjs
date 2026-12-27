// Run only with a fresh Development automation scene using
// -TSAVPlannerQA -TSAVPlannerBridge -Unattended and a disposable user folder.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const dir=process.argv[2],url=new URL(fs.readFileSync(dir+'/PlannerLocal.txt','utf8').trim());
assert.equal(url.hostname,'127.0.0.1');
const headers={'X-TSAV':url.hash.slice(1),'Content-Type':'application/json'};
const scene=async()=>{const result=await fetch(url.origin+'/api/load',{headers});assert.equal(result.status,200);return result.json()};
async function exchange(session,edits=[],status=200,markers={}){
  const result=await fetch(url.origin+'/api/collab',{method:'POST',headers,body:JSON.stringify({session,edits,markers})});
  assert.equal(result.status,status,'Unexpected collaboration response');
  return result.json();
}
function same(actual,expected){
  assert.equal(actual.length,6);assert.equal(expected.length,6);
  for(const [i,n] of actual.entries())assert.ok(Math.abs(n-expected[i])<.0001,'Pose coefficient '+i+' mismatch, actual '+n+' expected '+expected[i]);
}
async function run(){
  const original=await scene();
  assert.equal(original.scene.name,'Production check');assert.equal(original.revision,0);
  const session=original.session;
  const target=original.scene.devices.find(d=>d.key.startsWith('screen:')&&d.name==='Projection test');
  assert(target,'Expected synthetic projection screen');
  const {id}=target;
  const read=reply=>{
    const found=reply.items.find(d=>d.id===id);
    assert(found&&!found.locked&&typeof found.selected==='boolean');
    return found.pose;
  };
  const initial=await exchange(session);
  assert.equal(initial.applied.length,0);const before=read(initial);
  same(before,[target.x*100,target.y*100,target.z*100,0,target.yaw,0]);
  const pose=[before[0]+12,before[1]-6,before[2]+10,before[3],before[4]+5,before[5]];
  const edit={id,before,pose};
  await exchange('different-room-session',[edit],409);
  same(read(await exchange(session)),before);
  const malformed=await exchange(session,[{...edit,id:'foreign'},{...edit,pose:[1,2,3]},
    {...edit,pose:[...pose.slice(0,5),361]},{...edit,pose:[...pose.slice(0,5),null]}]);
  assert.deepEqual(malformed.applied,[]);same(read(malformed),before);
  const changed=await exchange(session,[edit],200,{[id]:'#ffba70'});
  assert.deepEqual(changed.applied,[id]);same(read(changed),pose);
  const moved=(await scene()).scene.devices.find(d=>d.id===id);
  same([moved.x*100,moved.y*100,moved.z*100,0,moved.yaw,0],pose);
  const stale=await exchange(session,[{id,before,pose:[pose[0]+99,...pose.slice(1)]}]);
  assert.deepEqual(stale.applied,[]);same(read(stale),pose);
  const restored=await exchange(session,[{id,before:pose,pose:before}]);
  assert.deepEqual(restored.applied,[id]);same(read(restored),before);
  const final=await scene();
  const again=final.scene.devices.find(d=>d.id===id);
  same([again.x*100,again.y*100,again.z*100,0,again.yaw,0],before);
  assert.deepEqual(final.scene.room,original.scene.room);assert.equal(final.session,session);
  console.log('Shared layout moved and rotated a projected screen in the native room and restored its original pose. Stale room and object edits were refused.');
}
run().catch(e=>{console.error(e);process.exitCode=1}).finally(()=>fs.writeFileSync(dir+'/StopPlanner.txt','stop'));
