const test=require('node:test'),assert=require('node:assert/strict');
const {calibration,movie,tween}=require('../ShowPlanner/studio65.js');
test('plan calibration separates dimension from trace and preserves the local floor axes',()=>{
 const pts=[{x:50,y:25},{x:150,y:25},{x:80,y:75},{x:120,y:75}];
 const scaled=calibration(pts,200,100,400,73,42,90);
 assert.deepEqual(scaled,{width:800,depth:400,x:73,y:42,yaw:90,points:[{x:100,y:-80},{x:100,y:80}]});
 assert.throws(()=>calibration(pts.slice(0,1),200,100,400),/two points/);
 assert.throws(()=>calibration([pts[0],pts[0]],200,100,400),/distinct/);
 assert.throws(()=>calibration(pts,200,100,90000),/scale/);
});
test('camera moves ease in, change focal angle and cross the yaw boundary by the shorter path',()=>{
 const a={x:0,y:100,z:200,yaw:175,pitch:10,fov:50},b={...a,x:100,yaw:-175,fov:90};
 assert.deepEqual(tween(a,b,0),a);
 assert.deepEqual(tween(a,b,.5),{...a,x:50,yaw:180,fov:70});
 assert.ok(tween(a,b,.2).x<20);
 assert.equal(tween(a,b,1).x,100);
});
test('AVI header, frame padding and seek index agree for odd and even payloads',()=>{
 const shots=[Buffer.from([1,2,3,4,5]),Buffer.from([6,7,8,9])];
 const avi=Buffer.from(movie(shots,640,360,12)),index=avi.indexOf('idx1');
 assert.equal(avi.readUInt32LE(4),avi.length-8);
 assert.equal(avi.readUInt32LE(48),2);
 assert.equal(avi.readUInt32LE(64),640);assert.equal(avi.readUInt32LE(68),360);
 assert.equal(index+8+avi.readUInt32LE(index+4),avi.length);
 shots.forEach((s,i)=>{
  const p=avi.indexOf('movi')+avi.readUInt32LE(index+16+i*16);
  assert.equal(avi.toString('ascii',p,p+4),'00dc');
  assert.deepEqual(avi.subarray(p+8,p+8+s.length),s);
  assert.equal(avi.readUInt32LE(index+20+i*16),s.length);
 });
 assert.throws(()=>movie([],640,360,12));
 assert.throws(()=>movie(shots,640,360,0));
});
