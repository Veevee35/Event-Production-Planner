'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const S=require('../ShowPlanner/spatial63.js'),A=require('../ShowPlanner/analysis.js'),T=require('../ShowPlanner/engineering-tools.js');
const I=require('../ShowPlanner/inventory.js');
global.TSAVPower=require('../ShowPlanner/power.js');
global.TSAVCable=require('../ShowPlanner/cable.js');
global.TSAVPA=require('../ShowPlanner/pa.js');
function ctx(devices=[]){
  const ctx={scene:{devices,room:{width:20,depth:20}},state:{engineering:{}}};
  ctx.baseItems=()=>I.collect(ctx,false);ctx.items=()=>I.collect(ctx,true);
  return ctx;
}
function close(a,b){assert.ok(Math.abs(a-b)<1e-6,a+' vs '+b)}
const points=[[0,0,0],[10,0,0],[0,20,0],[10,20,0]];
test('OBJ vertices ignore texture coordinates, normals and face indices and retain world calibration',()=>{
  const scan=T.scan('# Auto export\nv 0 0 0\nvt .5 .2\nv 10 0 0\nv 0 20 0\nvn 1 0 0\nv 10 20 0 1 1 1\nf 1 2 3\n','obj');
  assert.deepEqual(scan.points,points);
  const p={...scan,anchors:[0,1,2],targets:[[2,0,1],[7,0,1],[2,10,1]],tolerance:.05};
  assert.deepEqual(S.fitCloud(p)[3],[7,10,1]);
  assert.throws(()=>S.fitCloud({...p,targets:[[2,0,1],[7,0,1],[2,13,1]]}),/Registration/);
  assert.throws(()=>T.scan('v NaN 0 0','obj'),/Invalid/);
});
test('Closed survey trace uses plan length and area, not differences in elevation',()=>{
  const outline={id:'walls',name:'Outline',vertices:[[0,0,2],[10,0,2],[10,20,3],[0,20,2]],closed:true,height:3,thickness:.15,base:.2};
  const {segments,total,area}=S.tracePoints(outline);
  assert.equal(segments.length,4);close(total,60);close(area,200);
  close(segments[0].lo[2],.2);close(segments[2].hi[2],3.2);
  assert.throws(()=>S.tracePoints({...outline,vertices:points.slice(0,2)}),/closed/);
  assert.throws(()=>S.tracePoints({...outline,vertices:[...outline.vertices,[0,0,1]]}),/Adjacent/);
});
test('Perspective point, clipping, inset target samples and screen aspect',()=>{
  const p=S.makeProjection([0,0,1],[2,0,1],90,1000,500);
  assert.deepEqual(p.project([2,0,1]),[500,250,2]);close(p.project([2,1,1])[0],750);
  const clipped=p.polygon([[-1,0,0],[2,1,0],[2,-1,2]]);assert.equal(clipped.length,4);
  assert.equal(p.polygon([[-2,1,0],[-2,2,1],[-1,0,1]]).length,0);
  const aim=S.sightTargets({x:8,y:1,z:2,width:4,right:[0,4,0],up:[0,0,2]});
  assert.equal(aim.length,5);close(aim[1].y,-.76);close(aim[1].z,2.88);
  assert.throws(()=>S.makeProjection([0,0,0],[0,0,0],60,100,100),/viewpoint/);
});
test('Seat lighting excludes dark fixtures and off-axis beams, sums inverse square contributions',()=>{
  const lamp={x:0,y:0,z:3,key:'light:generic',beamLevel:.8,beamAngle:20,beamYaw:90,beamPitch:-45};
  const result=S.lightEstimate([lamp,{...lamp,beamPitch:45},{...lamp,beamLevel:0}],[0,2,1]);
  assert.equal(result.hits.length,1);close(result.index,.1);assert.equal(result.count,3);
});
const wall={id:'wall',name:'LED',x:1,y:0,z:1,yaw:0,rows:1,columns:5,tileWidth:128,tileHeight:128,tilePixels:16384,cabinetWidth:.5,cabinetHeight:.5,panelGrid:[[0,0],[1,0],[2,0],[3,0],[4,0]]};
const tiles=wall.panelGrid.map(([c],i)=>({label:'R1 C'+(c+1),seq:i+1,primary:'1',backup:'2'}));
test('Primary and reverse losses isolate only the cabinets between the two breaks',()=>{
  const faults=[{kind:'primary',label:'R1 C2'},{kind:'backup',label:'R1 C3'}];
  const result=S.faultState(tiles,faults);
  assert.deepEqual(result.map(t=>t.state),['Return lost','Data lost','Data lost','On return','On return']);
  assert.deepEqual(S.faultState(tiles,faults.slice(0,1)).map(x=>x.off),Array(5).fill(false));
  const single=tiles.map(t=>({...t,backup:''}));
  assert.equal(S.faultState(single,[faults[0]]).filter(t=>t.off).length,4);
  assert.throws(()=>S.faultState(single,faults),/redundant/);
  assert.throws(()=>S.faultState(S.ledPlan(ctx(),wall),faults),/manual patch/);
});
test('Per-cabinet adjustments leave neighboring tiles unchanged and respect 3D socket position',()=>{
  const result=S.faultState(tiles,[{kind:'dark',label:'R1 C1'},{kind:'level',label:'R1 C2',value:50},{kind:'tint',label:'R1 C2',value:'Green'},{kind:'pixel',label:'R1 C2',px:1,py:5}]);
  assert.equal(result[0].off,true);assert.equal(result[1].color,'rgb(17,108,40)');assert.equal(result[1].pixels.length,1);
  assert.equal(result[2].active,false);
  const pose=S.ledQuad({...wall,cabinetMap:Array(5).fill([0,0,3,4,5,90,0,0,0]).flat()},{i:0});
  assert.deepEqual(pose.center,[3,4,5]);close(pose.at(1,0)[0],2.75);close(pose.at(1,0)[2],5.25);
});
const camera=(id,y)=>({id,key:'camera',x:0,y,z:1.5});
const shot={camera:'A',aim:[10,0,1.5],start:1,duration:10,lens:50,sensor:36,axis:0,heading:0,move:0,walk:1,speed:45};
test('Shot planner checks lens, crossings, impossible reposition, duplicate camera and missing source',()=>{
  const room=ctx([camera('A',0),camera('B',2),camera('C',-2)]);
  const f=S.frameShot(room.scene.devices[0],shot);
  close(f.width,7.2);close(f.range,10);close(f.pitch,0);
  const rows=S.shotReview(room,[{...shot,camera:'B'},{...shot,camera:'C',start:11},{...shot,camera:'B',start:12,aim:[-2,0,1]},{...shot,camera:'B',start:13},{...shot,camera:'D',start:20}]);
  assert.match(rows[1].warnings.join(' '),/axis/);
  assert.match(rows[2].warnings.join(' '),/Reset/);
  assert.match(rows[3].warnings.join(' '),/double-booked/);
  assert.match(rows[4].warnings.join(' '),/Missing/);
  assert.throws(()=>S.frameShot(room.scene.devices[0],{...shot,move:12}),/Movement crosses/);
});
test('Clash detection tests actual finite projection volume including edges and thin cable crossings',()=>{
  const beam=S.projectionPyramid('a','Film',[0,0,0],[10,0,0],[0,6,0],[0,0,4]);
  const box=A.box({id:'b'},{x:5,y:0,z:0},.2,.2,.2,35);
  assert.equal(S.inBeam(beam,box),true);
  assert.equal(S.inBeam(beam,[[5,3,0],[5,-3,0]]),true);
  assert.equal(S.inBeam(beam,[[2,2,0],[3,2,0]]),false);
  assert.equal(S.inBeam(beam,[[11,0,0],[13,0,0]]),false);
  assert.equal(S.segmentHits(box,[4,0,0],[6,0,0],0),true);
});
test('A routing preview avoids an active scan wall, requires a fresh review and leaves the original intact until applied',()=>{
  const room=ctx(),r={id:'r',name:'FOH',from:{x:-4,y:0,z:1},to:{x:4,y:0,z:1},via:[],height:0,direct:false,cables:[{profile:'cat6',qty:1,crewIds:['VID-001']}]};
  room.state.cable={runs:[r]};room.state.engineering.traces=[{id:'wall',name:'Wall',active:true,base:0,height:3,thickness:.2,vertices:[[0,-2,0],[0,2,0]]}];
  const source=JSON.stringify(room.state);
  assert.equal(S.clashStudy(room,.1).hits[0].kind,'Cable');
  const {result}=S.alternate(room,r,.1,0);
  assert.equal(JSON.stringify(room.state),source);
  assert.ok(result.preview.g.route>result.old.route);
  assert.throws(()=>S.alternate(room,r,.1,2,result),/changed/);
  S.alternate(room,r,.1,0,result);
  assert.equal(S.clashStudy(room,.1).hits.length,0);
  assert.deepEqual(room.state.cable.runs[0].cables,r.cables);
});
