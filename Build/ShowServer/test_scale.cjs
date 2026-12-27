// Real TLS if PLANNER_TEST_CERT and PLANNER_TEST_KEY are configured.
// Run a fresh isolated server at each stage. Never target a live booking.
'use strict';
const {spawnSync}=require('node:child_process');
const path=require('node:path');
const assert=require('node:assert/strict');
const cycles=Number(process.env.PLANNER_CYCLES||1);
assert(Number.isInteger(cycles)&&cycles>0&&cycles<=10000);
for(let cycle=1;cycle<=cycles;cycle++){
  for(const users of [15,25,50]){
    const matrix=process.env.PLANNER_MATRIX||(users===15?'all':'departments');
    const result=spawnSync(process.execPath,[path.join(__dirname,'test_load.cjs')],{
      env:{...process.env,PLANNER_USERS:String(users),PLANNER_MATRIX:matrix},windowsHide:true,
      encoding:'utf8',stdio:['ignore','pipe','inherit']});
    if(result.error)throw result.error;
    if(result.status)throw Error('Load stage failed for '+users+' users in cycle '+cycle);
    const metrics=JSON.parse(result.stdout);
    assert.equal(metrics.users,users);
    assert.equal(metrics.matrix,matrix);
    console.log(JSON.stringify({cycle,...metrics}));
  }
}
