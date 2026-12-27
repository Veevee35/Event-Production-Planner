'use strict';
const test=require('node:test');
const assert=require('node:assert/strict');
const {liveGate,rulePreview,roomReview,mediaConcerns,fileDigest,deckInfo,switchLabels,movieTracks}=require('../ShowPlanner/live-ui.js');

test('Readiness tracks online targeted roles and a dry run cannot mutate live choices',()=>{
 const rules={gate:'Video',source:'Player',fallback:'Backup',over:30,armed:true};
 const c={phase:'Standby',departments:['Stage','Video'],answers:{}};
 const b={current:c,rules};
 const video={id:'v',department:'Video',name:'Vera'};
 assert.match(liveGate(b,[]),/offline/);
 assert.match(liveGate(b,[video]),/Vera/);
 c.answers.v={answer:'Ready'};
 assert.equal(liveGate(b,[video]),'');
 assert.equal(rulePreview(rules,{missing:true,failed:true,seconds:45}).length,3);
 assert.equal(b.route,undefined);
 assert.equal(rules.armed,true);
});
test('Projected movement and overlapping calendars warn independently',()=>{
 const make=(id,at)=>({id,route:'Main',cues:[
  {title:'Opening',speaker:'Jamie lee',seconds:120,fixed:at},
  {path:'B',title:'Not selected',speaker:'Jamie lee',seconds:3600}
 ]});
 const plan=(id,start,end)=>({id,name:'Room '+id,start,end,items:[{key:'a',qty:4}]});
 const pack={now:10,rooms:[make('a',1000),make('b',180000)],
  plan:[plan('a','11','13'),plan('b','12','14')],stock:[{key:'a',name:'PTZ',owned:5}]};
 let result=roomReview(pack,5);
 assert.equal(result.conflicts[0].need,3);
 assert.equal(result.hops[0].short,5);
 pack.plan[0].end='12';
 result=roomReview(pack,0);
 assert.equal(result.conflicts.length,0);
 assert.equal(result.hops.length,0);
});
test('Playback checks catch dimensions, durations and unresolved sound layouts and compare bytes',async()=>{
 const target={width:1920,height:1080,seconds:20,channels:2};
 assert.equal(mediaConcerns(target,target).length,0);
 assert.equal(mediaConcerns({width:1280,height:960,seconds:24},target).length,4);
 assert.equal(mediaConcerns({ratio:16/9},{width:1920,height:1080}).length,0);
 assert.equal(mediaConcerns({ratio:4/3},{width:1920,height:1080}).length,1);
 const a=await fileDigest(new Blob(['media']));
 assert.equal(a,await fileDigest(new Blob(['media'])));
 assert.notEqual(a,await fileDigest(new Blob(['variant'])));
 await assert.rejects(fileDigest(new Blob([])));
});
test('PPTX metadata reads only a bounded presentation part',async()=>{
 const zip=(slides=3)=>{
  const chunks=[],entries=[];
  let offset=0;
  const add=(name,text)=>{
   const header=Buffer.alloc(30),meta=Buffer.alloc(46),value=Buffer.from(text),path=Buffer.from(name);
   header.writeUInt32LE(0x04034b50);header.writeUInt16LE(path.length,26);
   meta.writeUInt32LE(0x02014b50);meta.writeUInt32LE(value.length,20);meta.writeUInt16LE(path.length,28);
   meta.writeUInt32LE(offset,42);offset+=header.length+value.length+path.length;
   chunks.push(header,path,value);entries.push(meta,path);
  };
  add('ppt/presentation.xml','<p:sldSz cy="6858000" cx="12192000"/>');
  for(let i=1;i<=slides;i++)add('ppt/slides/slide'+i+'.xml','<p:sld/>');
  add('ppt/media/opener.mp4','');
  const end=Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50);end.writeUInt16LE(entries.length/2,10);
  end.writeUInt32LE(Buffer.concat(entries).length,12);end.writeUInt32LE(offset,16);
  return new Blob([...chunks,...entries,end]);
 };
 const info=await deckInfo(zip());
 assert.equal(info.slides,3);assert.equal(info.embedded,1);assert.equal(info.ratio,16/9);
 await assert.rejects(deckInfo(zip(0)));
 await assert.rejects(deckInfo(new Blob(['broken'])));
});
test('First switcher bus labels ignore other switchers and aux returns',()=>{
 assert.deepEqual(switchLabels({video:['Switcher 1 Program = Camera 4','Switcher 1 Preview = No source',
 'Switcher 1 Aux 1 = Slides','Switcher 2 Program = Camera 2']}),{program:'Camera 4',preview:''});
});


test('Long-file MP4 audio checks skip media and reject truncated track headers',async()=>{
 const box=(name,...parts)=>{
  const buffer=Buffer.concat([Buffer.alloc(4),Buffer.from(name),...parts]);buffer.writeUInt32BE(buffer.length);return buffer;
 };
 const sample=Buffer.alloc(24);sample.writeUInt16BE(6,16);
 const stsd=box('stsd',Buffer.alloc(4),Buffer.from([0,0,0,1]),box('lpcm',sample));
 const hdlr=box('hdlr',Buffer.alloc(8),Buffer.from('soun'));
 const track=box('trak',box('mdia',hdlr,box('minf',box('stbl',stsd))));
 const file=new File([box('mdat',Buffer.alloc(1200000)),box('moov',track)],'Clip.mov');
 assert.deepEqual(await movieTracks(file),[6]);
 assert.deepEqual(await movieTracks(new File([box('moov',track,track)],'Dual.mov')),[6,6]);
 assert.equal(await movieTracks(new File([file.slice(0,-1)],'Broken.mov')),null);
});
