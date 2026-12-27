// Room studies. Planning projections never drive processors, consoles or cameras.
(function(root){
'use strict';
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
function number(v,min,max,name,integer=false){
  check(typeof v==='number'&&Number.isFinite(v)&&v>=min&&v<=max&&(!integer||Number.isInteger(v)),
    'Check '+name+' ('+min+' to '+max+(integer?', whole numbers':'')+').');
  return v;
}
const whole=(...args)=>number(...args,true);
const array=v=>Array.isArray(v)?v:[];
const walls=ctx=>array(ctx.scene?.devices).filter(d=>d.id&&!d.part&&array(d.panelGrid).length);
const counts=n=>n.toLocaleString('en-US');
const row=(...items)=>'<div class="row">'+items.join('')+'</div>';
const sx='Brompton Tessera SX40 + XD';
const pose=d=>d?[d.id,d.x,d.y,d.z,d.yaw]:null;
const cabinetBasis=(d,p)=>JSON.stringify([d.columns,d.rows,d.tileWidth,d.tileHeight,d.panelGrid,
  p.native&&!p.regions?[d.canvasWidth,d.canvasHeight,d.canvasMapped,d.canvasValid,d.cabinetMap?.filter((_,i)=>i%9<2)]:null]);
const cameraBasis=(ctx,d,p)=>JSON.stringify([pose(d),d.cabinetWidth,d.tileWidth,pose(ctx.scene.devices.find(c=>c.id===p.camera))]);
function review(ctx,warn){
  const db=ctx.state.engineering||{};
  for(const p of array(db.videoPlans)){
    const d=walls(ctx).find(w=>w.id===p.id);
    if(!d||p.basis!==cabinetBasis(d,p))warn(p.name+' · Wall changed. Recheck the LED processor layout and test frames.');
  }
  for(const p of array(db.cameraPlans)){
    const d=walls(ctx).find(w=>w.id===p.id);
    if(!d||p.basis!==cameraBasis(ctx,d,p))warn(p.name+' · Camera or wall changed. Verify the camera study.');
  }
}
function saveStudy(ui,key,item){
  const data=ui.saved(key).filter(x=>x.id!==item.id).concat(item);
  const bytes=new Blob([JSON.stringify({...ui.ctx.state,engineering:{...ui.db(),[key]:data}})]).size;
  check(bytes<=35000000,'Export a backup and remove older studies before saving to this large room.');
  ui.save(key,item);
}
function removeStudy(ui,key,id){
  ui.act.remove=()=>{
    ui.out(ui.note('Remove this saved study and reset its inputs? The room and cabling are unchanged.')+row(ui.button('confirm','Remove study'),ui.button('cancel','Keep')));
    ui.act.confirm=()=>{ui.write({[key]:ui.saved(key).filter(item=>item.id!==id)});ui.draw()};
    ui.act.cancel=ui.draw;
  };
  return ui.button('remove','Reset study','small');
}
function profiles(ctx){
  const list=[{model:sx,groups:4,ports:10,limit:525000,card:5250000,total:9000000}];
  for(const p of array(ctx.nova?.processors)){
    list.push({model:'NovaStar '+p.model,groups:1,ports:p.ports,limit:p.limit,card:p.total,total:p.total});
  }
  list.push({model:'Custom processor',groups:1,ports:8,limit:500000,card:4000000,total:4000000});
  return list;
}
function regions(source,d){
  const result=[];
  for(const line of String(source||'').trim().split(/\r?\n/).filter(v=>v.trim())){
    const [name,...cells]=line.split(',').map(v=>v.trim());
    check(name&&cells.length===6&&cells.every(v=>/^\d+$/.test(v)),'Each region needs a name, first column, first row, last column, last row, X and Y.');
    const [left,top,right,bottom,x,y]=cells.map(Number);
    check(result.length<128&&left>=1&&top>=1&&right<=d.columns&&bottom<=d.rows&&right>=left&&bottom>=top&&
      !result.some(r=>r.name===name),'Use up to 128 distinct region names and valid wall coordinates.');
    result.push({name,left,top,right,bottom,x,y});
  }
  return result;
}
function route(d,v){
  const cells=array(d?.panelGrid),w=whole(d?.tileWidth,1,16384,'cabinet width'),h=whole(d.tileHeight,1,16384,'cabinet height');
  check(cells.length>0&&cells.length<=20000&&d.tilePixels===w*h,'Refresh the room and select a wall with 1 to 20,000 valid cabinets.');
  const width=whole(v.width,1,65536,'canvas width'),height=whole(v.height,1,65536,'canvas height');
  const ports=whole(v.ports,1,1024,'ports per group'),groups=whole(v.groups,1,128,'group count');
  const fps=number(v.fps,1,250,'frame rate'),bits=whole(+v.bits,8,16,'bit depth');
  const total=whole(v.total,1,1e9,'processor pixel limit'),capacity=whole(v.card,1,1e9,'group pixel limit');
  const base=whole(v.limit,1,1e8,'port limit'),brompton=v.model===sx;
  const notices=[];
  if(brompton)check(ports<=10&&groups<=4&&[8,10,12].includes(bits)&&fps>=24&&fps<=144&&base<=525000&&capacity<=5250000&&total<=9000000,'SX40 limits exceeded. Check the 24–144 Hz study range, 8/10/12 bpc and output groups.');
  const factor=(v.rated?1:(8/bits)*60/fps)/(v.ull?2:1);
  const ceiling=brompton?525000*8/bits*60/fps/(v.ull?2:1):base;
  const limit=Math.floor(Math.min(ceiling,base*factor));
  const card=Math.floor(Math.min(capacity*factor,ports*limit));
  const processor=Math.floor(total*(v.rated?1:Math.min(1,60/fps)));
  const pair=v.backup==='loop';
  const active=pair?Math.floor(groups/2):groups;
  check(active,'A return on a separate card or trunk requires two groups.');
  check(Math.min(processor,card,limit)>=w*h,'One cabinet exceeds the available output capacity.');
  if(!brompton&&!v.rated&&(fps!==60||bits!==8))notices.push('Generic rate and depth scaling is an estimate. Enter the actual derated limits and select rated values for verified hardware.');
  if(v.ull&&!brompton)notices.push('The 50% reserve models Tessera ULL. Confirm its applicability to this processor.');
  if(pair&&groups%2)notices.push('One output group is unused to keep return paths on separate groups.');
  if(!v.rated&&brompton&&fps>60)notices.push('Confirm the high-frame-rate input raster in Tessera. The chassis estimate scales from 60 Hz.');
  const rects=regions(v.regions,d),bins=new Map(),seen=new Set();
  const native=v.native&&!rects.length;
  if(native)check(d.canvasMapped&&d.canvasValid&&d.cabinetMap?.length===cells.length*9,'Enable a valid cabinet canvas in the room or turn off room mapping.');
  if(rects.length&&v.native)notices.push('The listed regions replace the room canvas in this study.');
  const tiles=cells.map(([c,r],i)=>{
    check(Number.isInteger(c)&&Number.isInteger(r)&&c>=0&&r>=0&&c<d.columns&&r<d.rows&&!seen.has(c+','+r),'Invalid or duplicate wall position.');
    seen.add(c+','+r);
    const matches=rects.filter(a=>c>=a.left-1&&c<a.right&&r>=a.top-1&&r<a.bottom);
    check(!rects.length||matches.length===1,'Cover each active cabinet exactly once. Check R'+(r+1)+' C'+(c+1)+'.');
    const t=matches[0],x=native?d.cabinetMap[i*9]:t?t.x+w*(c-t.left+1):c*w,y=native?d.cabinetMap[i*9+1]:t?t.y+h*(r-t.top+1):r*h;
    check(Number.isSafeInteger(x)&&Number.isSafeInteger(y)&&x>=0&&y>=0&&x+w<=width&&y+h<=height,'Cabinet R'+(r+1)+' C'+(c+1)+' exceeds the canvas.');
    const bx=Math.floor(x/w),by=Math.floor(y/h);
    for(let ix=bx-1;ix<=bx+1;ix++)for(let iy=by-1;iy<=by+1;iy++){
      const old=bins.get(ix+','+iy);
      check(!old||Math.abs(old.x-x)>=w||Math.abs(old.y-y)>=h,'Two cabinet images overlap on this canvas.');
    }
    bins.set(bx+','+by,{x,y});
    return {r,c,x,y,label:'R'+(r+1)+' C'+(c+1),region:t?.name||'Wall'};
  });
  if(rects.length)check(rects.every(a=>tiles.some(t=>t.region===a.name)),'Remove regions containing no active cabinets.');
  tiles.sort((a,b)=>a.region.localeCompare(b.region)||a.r-b.r||(a.c-b.c)*(a.r%2?-1:1));
  const lines=[];
  let unit=1,group=1,port=0,unitLoad=0,groupLoad=0,line;
  for(const t of tiles){
    const px=w*h;
    if(!line||line.region!==t.region||line.pixels+px>limit||groupLoad+px>card||unitLoad+px>processor){
      if(port>=ports||groupLoad+px>card){group++;port=0;groupLoad=0}
      if(group>active||unitLoad+px>processor){unit++;group=1;port=groupLoad=unitLoad=0}
      port++;
      const route=(u,g)=>u+'.'+g+'.'+port;
      line={primary:route(unit,group),backup:pair?route(unit,group+active):v.backup==='dual'?route('B'+unit,group):'',region:t.region,pixels:0,tiles:[],index:lines.length};
      lines.push(line);
    }
    t.primary=line.primary;t.backup=line.backup;t.seq=line.tiles.length+1;t.color=line.index;
    line.tiles.push(t);line.pixels+=px;unitLoad+=px;groupLoad+=px;
  }
  for(const l of lines)l.tiles.forEach(t=>t.returnSeq=t.backup?l.tiles.length-t.seq+1:'');
  if(unit>1)notices.push('Split the source across '+unit+' primary processors and verify input sync and crop settings.');
  return {lines,tiles,unit,units:v.backup==='dual'?unit*2:unit,limit,card,processor,width,height,w,h,notices};
}
function draw(canvas,plan,kind){
  const {tiles,width,height,w,h}=plan;
  check(width<=16384&&height<=16384&&width*height<=33554432,'PNG output is limited to 16,384 per edge and 32 megapixels. Split the canvas.');
  canvas.width=width;canvas.height=height;
  const g=canvas.getContext('2d',{alpha:false});
  check(g,'The browser cannot allocate this raster.');
  g.fillStyle='#000';g.fillRect(0,0,width,height);
  g.textAlign='center';g.textBaseline='middle';
  for(const t of tiles){
    const {x,y}=t;
    if(kind==='ramp'||kind==='steps'){
      for(let i=0;i<w;i++){
        const val=(x+i)/Math.max(1,width-1),n=kind==='steps'?Math.min(15,Math.floor(val*16))*17:Math.round(255*val);
        g.fillStyle='rgb('+n+','+n+','+n+')';g.fillRect(x+i,y,1,h);
      }
    }else if(['red','green','blue','white'].includes(kind)){
      g.fillStyle=kind==='green'?'#00ff00':kind;g.fillRect(x,y,w,h);
    }else if(kind==='seam'){
      g.fillStyle='#fff';g.fillRect(x,y,w,1);g.fillRect(x,y,1,h);
      g.fillStyle='#00baff';g.fillRect(x+w-1,y,1,h);g.fillRect(x,y+h-1,w,1);
      g.fillStyle='#ff8512';g.fillRect(x+Math.floor(w/2),y,1,h);g.fillRect(x,y+Math.floor(h/2),w,1);
    }else{
      g.fillStyle=kind==='ports'?'hsl('+Math.round(t.color*137.508%360)+'deg 78% 31%)':((t.r+t.c)%2?'#254163':'#12334a');
      g.fillRect(x,y,w,h);g.fillStyle='#fff';g.fillRect(x,y,w,1);g.fillRect(x,y,1,h);
      const n=Math.max(1,Math.floor(Math.min(w/6,h/4)));
      g.font='bold '+n+'px sans-serif';g.fillText(t.label,x+w/2,y+h*.4,Math.max(1,w-3));
      g.font=Math.max(1,Math.floor(n*.7))+'px monospace';g.fillText(t.primary+' / '+t.seq,x+w/2,y+h*.68,Math.max(1,w-3));
    }
  }
}
function saveImage(ctx,canvas,kind){
  const url=canvas.toDataURL('image/png');
  check(url.startsWith('data:image/png;base64,')&&url.length<24000000,'The PNG is too large. Split the canvas.');
  const name='LED-'+kind+'-'+canvas.width+'x'+canvas.height+'.png';
  if(ctx.embedded)return ctx.download(name,new Blob([url.split(',')[1]]));
  const a=document.createElement('a');a.download=name;a.href=url;a.click();
}
const patterns=[['ports','Port colors'],['cabinets','Cabinet IDs'],['seam','1 px seam alignment'],['ramp','Grayscale gradient'],['steps','16 gray steps'],['red','Red'],['green','Green'],['blue','Blue'],['white','White']];
function pickWall(ui,key){
  const items=walls(ui.ctx),d=items.find(d=>d.id===ui.selected)||items[0];
  if(!d){ui.body.innerHTML=ui.panel('LED wall required',ui.note('Add a wall in the room, then refresh.'));return {}}
  return {d,old:ui.saved(key).find(v=>v.id===d.id),chooser:ui.select('selection','Room wall',items.map(x=>[x.id,x.name]),d.id)};
}
function wallUI(ui){
  const {ctx,q,number:num,button,group,panel,select,toggle,note,act,read,split,out,stats,details,fmt}=ui;
  const {d,old,chooser}=pickWall(ui,'videoPlans');if(!d)return;
  const models=profiles(ctx),v=old||{...models[0],bits:'8',fps:60,width:d.canvasValid?d.canvasWidth:d.tileWidth*d.columns,
    height:d.canvasValid?d.canvasHeight:d.tileHeight*d.rows,native:d.canvasMapped&&d.canvasValid};
  split(panel('Processor and output groups',chooser+select('model','Reference profile',models.map(m=>m.model),v.model)+
    group(num('groups','Cards / XD trunks',v.groups),num('ports','Ports per group',v.ports),num('limit','Pixels per port',v.limit),
      num('card','Pixels per group',v.card),num('total','Pixels per chassis',v.total),num('fps','Video rate (Hz)',v.fps),
      select('bits','Network bits / color',['8','10','12','16'],v.bits),select('backup','Redundancy',[['none','Single path'],['loop','Return on second group'],['dual','Mirror chassis']],v.backup))+
    toggle('rated','Use entered limits at target rate and depth',v.rated)+toggle('ull','Reserve half for ultra-low latency',v.ull)+
    note('Defaults reference 60 Hz and 8 bpc. NovaStar profiles start as one output bank. Enter the fitted card count, port count and card limits.')+
    group(num('width','Canvas width (px)',v.width),num('height','Canvas height (px)',v.height))+
    toggle('native','Use room canvas offsets',v.native)+ui.multi('regions','Optional regions, one per line',v.regions||'','Left,1,1,4,3,0,0')+
    note('Name, first column, first row, last column, last row, X px, Y px. Start row and column at 1. Each region starts a new output chain.')+
    row(button('run','Preview','primary'),button('save','Save study'),old?removeStudy(ui,'videoPlans',d.id):'')),
    panel('Output map and test patterns',select('pattern','Test frame',patterns,v.pattern)+
    '<div class="eng-result"></div>'));
  q('[name=model]').onchange=()=>{
    const p=models.find(m=>m.model===read().model);
    for(const k of ['limit','total','ports','groups','card'])q('[name='+k+']').value=p[k];
    q('[name=rated]').checked=false;
  };
  const run=commit=>{
    const raw=read(),reference=models.find(m=>m.model===raw.model);
    check(reference,'Choose a current processor profile.');
    if(raw.model.startsWith('NovaStar ')){
      check(raw.groups*raw.ports<=reference.ports&&raw.limit<=reference.limit&&raw.total<=reference.total,
        'This proposal exceeds the catalog port count or pixel limit. Verify the fitted cards or choose Custom processor.');
    }
    const plan=route(d,raw);
    const {tiles,lines,width,height,limit,notices}=plan;
    const rows=lines.map(l=>[l.primary,l.region,l.tiles.length,counts(l.pixels),fmt(100*l.pixels/limit,1)+'%',l.tiles[0].label,l.tiles.at(-1).label,l.backup||'—']);
    const peak=Math.max(...lines.map(l=>l.pixels));
    out(stats(['Chassis incl. backup',plan.units],['Active ports',lines.length],['Pixels / port',counts(limit)],['Peak port',fmt(100*peak/limit,1)+'%'])+
      ui.alert(notices)+note(counts(tiles.length)+' active cabinets · '+width+' × '+height+' px · Processor.group.port / cabinet step')+
      '<canvas style="width:100%;max-height:390px;object-fit:contain" aria-label="Full raster preview"></canvas>'+
      row(button('png','Save PNG','primary'),button('export','Patch CSV'))+
      note('Proposed serpentine wiring. Compare against Cable paths before use. Confirm limits, return paths and operating modes with the vendor.')+
      details(['Output','Region','Tiles','Pixels','Load','Start','End','Backup'],rows.slice(0,250))+(lines.length>250?note('Previewing the first 250 ports. Export the full patch for all outputs.'):''));
    const confirm=()=>check(JSON.stringify(raw)===JSON.stringify(read()),'Preview again after changing inputs.');
    act.export=()=>{confirm();ctx.csv('LED-study.csv',[['Processor','Region','Cabinet','X px','Y px','Width','Height','Primary','Step','Return','Return step','Hz','Bits','Pixels per port'],...tiles.map(t=>[raw.model,t.region,t.label,t.x,t.y,plan.w,plan.h,t.primary,t.seq,t.backup,t.returnSeq,raw.fps,raw.bits,limit])])};
    const canvas=q('canvas');
    try{draw(canvas,plan,raw.pattern);act.png=()=>{confirm();return saveImage(ctx,canvas,raw.pattern)}}
    catch(err){canvas.replaceWith(document.createTextNode(err.message));q('[data-eng=png]').disabled=true}
    if(commit){saveStudy(ui,'videoPlans',{...raw,id:d.id,name:d.name,basis:cabinetBasis(d,raw)});ui.message('Processor study saved. Refresh the room after a wall edit.')}
  };
  act.run=()=>run(false);act.save=()=>run(true);
  q('[name=pattern]').onchange=()=>{try{run(false)}catch(err){ui.notice(err.message)}};
  try{run(false)}catch(err){out(ui.alert([err.message]))}
}

function angle(d,c){
  const x=c.x-d.x,y=c.y-d.y,z=c.z-d.z;
  const distance=Math.hypot(x,y,z);
  check(distance>0,'Move the camera clear of the wall origin.');
  const yaw=(d.yaw||0)*Math.PI/180;
  const facing=Math.abs(x*Math.cos(yaw)+y*Math.sin(yaw));
  return {distance,angle:Math.acos(Math.min(1,facing/distance))*180/Math.PI};
}
function camera(v){
  const lens=number(v.lens,1,2000,'focal length'),sensor=number(v.sensor,1,150,'active sensor width');
  const samples=whole(v.samples,1,100000,'sensor samples'),pitch=number(v.pitch,.01,1000,'pixel pitch');
  const distance=number(v.distance,.01,100000,'distance');
  const a=number(v.angle,0,89.99,'viewing angle')*Math.PI/180;
  const hz=number(v.hz,1,1e6,'LED refresh'),fps=number(v.fps,.1,2000,'camera rate');
  const timing=number(v.video,.1,2000,'video rate'),shutter=number(v.shutter,.1,360,'shutter angle');
  const width=distance*sensor/lens,spacing=pitch*samples/1000/width,edge=spacing*Math.cos(a);
  const beat=n=>Math.abs(n-Math.round(n/fps)*fps);
  const cycles=hz*shutter/(360*fps),nearest=Math.max(1,Math.round(cycles));
  const phase=360*fps*nearest/hz;
  const warnings=[];
  if(edge<2)warnings.push('LED spacing falls below two sensor samples. Check for fine detail aliasing, especially on sharp edges.');
  if(spacing>=2)warnings.push('Pixel structure may resolve on camera. Inspect the shot at final focus and delivery resolution.');
  if(v.angle>v.maxAngle)warnings.push('The viewing angle exceeds the specified off-axis limit.');
  if(beat(timing)>.01||beat(hz)>.01)warnings.push('Frame or refresh cadence drifts relative to the camera. Test sync and shutter phase.');
  if(Math.abs(nearest-cycles)>.01)warnings.push('The shutter does not span a whole refresh count. Test for banding on a gray frame.');
  return {width,spacing,edge,cycles,phase:phase<=360&&phase>=.1?phase:null,beat:beat(hz),frameBeat:beat(timing),warnings,
    threshold:pitch*samples*lens*Math.cos(a)/(2000*sensor)};
}
function cameraUI(ui){
  const {ctx,number:num,button,group,panel,select,note,act,read,split,out,stats,details,fmt,u,lu}=ui;
  const {d,old,chooser}=pickWall(ui,'cameraPlans');if(!d)return;
  const cameras=ctx.scene.devices.filter(c=>['camera','ptz-camera'].includes(c.key));
  const defaults={lens:50,sensor:24.9,samples:3840,pitch:d.cabinetWidth?Number((1000*d.cabinetWidth/d.tileWidth).toFixed(5)):2.6,distance:12,angle:0,maxAngle:65,hz:3840,fps:60,video:60,shutter:180};
  const v={...defaults,...old};
  split(panel('Camera and panel geometry',chooser+select('camera','Camera position',[['','Manual'],...cameras.map(c=>[c.id,c.name])],v.camera)+
    group(num('distance','Distance ('+lu+')',u.to(v.distance,'length',4)),num('angle','Angle off normal (°)',v.angle),
      num('maxAngle','Off-axis limit (°)',v.maxAngle),num('pitch','Panel pitch (mm)',v.pitch),num('lens','Focal length (mm)',v.lens),
      num('sensor','Sensor width (mm)',v.sensor),num('samples','Horizontal samples',v.samples),
      num('fps','Camera (fps)',v.fps),num('shutter','Shutter angle (°)',v.shutter),num('hz','Panel refresh (Hz)',v.hz),num('video','Processor (fps)',v.video))+
    note('Selecting a room camera replaces distance and angle with estimates to the wall origin. Verify the viewing side and use manual values for a curved wall or an off-center shot.')+
    row(button('run','Check shot','primary'),button('save','Save study'),old?removeStudy(ui,'cameraPlans',d.id):'')),
    panel('Sampling and synchronization','<div class="eng-result"></div>'));
  const position=()=>{
    const c=cameras.find(c=>c.id===read().camera);
    for(const k of ['distance','angle'])ui.q('[name='+k+']').readOnly=!!c;
    if(!c)return null;
    const p=angle(d,c);
    ui.q('[name=distance]').value=u.to(p.distance,'length',4);ui.q('[name=angle]').value=fmt(p.angle,3);
    return p;
  };
  const run=commit=>{
    const p=position(),cfg=read();
    cfg.distance=p?.distance??u.from(number(cfg.distance,.001,1e7,'distance'),'length');
    if(p)cfg.angle=p.angle;
    number(cfg.maxAngle,0,90,'viewing limit');
    const r=camera(cfg),rows=[];
    for(const c of [null,...cameras]){
      try{
        const x=c?angle(d,c):cfg,a=c?camera({...cfg,...x}):r;
        rows.push([c?.name||'Selected shot',fmt(u.to(x.distance,'length',3),3),fmt(x.angle,1),fmt(a.spacing,3),fmt(a.edge,3),fmt(a.cycles,3),fmt(a.beat,3),fmt(a.frameBeat,3),a.warnings.join(' ')]);
      }catch{rows.push([c?.name||'Camera','Check position'])}
    }
    const columns=['Position','Distance '+lu,'Angle °','Samples / LED','Foreshortened','Refreshes / exposure','Refresh drift Hz','Frame drift Hz','Review'];
    out(stats(['Samples per LED',fmt(r.spacing,3)],['Projected minimum',fmt(r.edge,3)],['Frame width at center',u.fmt(r.width,'length')],['Two-sample distance',u.fmt(r.threshold,'length')])+
      '<canvas width="660" height="104" style="width:100%;image-rendering:pixelated" aria-label="Lattice sampling sketch"></canvas>'+
      note('Synthetic sample strip. Left shows the front view and right shows the compressed pitch. The two-sample threshold screens for potential moiré.')+
      stats(['Refreshes / exposure',fmt(r.cycles,3)],['Whole-cycle shutter',r.phase?fmt(r.phase,3)+'°':'Unavailable'],['Refresh drift',fmt(r.beat,3)+' Hz'],['Video drift',fmt(r.frameBeat,3)+' Hz'])+
      ui.alert(r.warnings)+note('A zero drift estimate cannot establish genlock. Test the actual receiver scan, lens, aperture, focus, rolling shutter and signal path.')+
      details(columns,rows)+button('export','Camera checks CSV'));
    const canvas=ui.q('canvas'),g=canvas.getContext('2d');
    if(g){
      const pixels=g.createImageData(canvas.width,canvas.height);
      for(let y=0;y<canvas.height;y++)for(let x=0;x<canvas.width;x++){
        const phase=(x<330?r.spacing:r.edge),i=(y*canvas.width+x)*4;
        const level=(.65+.35*Math.cos(y*2*Math.PI/r.spacing))*(.65+.35*Math.cos((x%330)*2*Math.PI/phase));
        pixels.data.set([level*180,level*224,level*252,255],i);
      }
      g.putImageData(pixels,0,0);g.fillStyle='#ff9d40';g.fillRect(329,0,2,104);
    }
    act.export=()=>ctx.csv('Camera-LED-checks.csv',[['Wall',d.name,'Pitch mm',cfg.pitch,'Sensor mm',cfg.sensor,'Lens mm',cfg.lens,'Samples',cfg.samples],['Camera fps',cfg.fps,'Processor fps',cfg.video,'Hz',cfg.hz,'Shutter',cfg.shutter],columns,...rows]);
    if(commit){saveStudy(ui,'cameraPlans',{...cfg,id:d.id,name:d.name,basis:cameraBasis(ctx,d,cfg)});ui.message('Camera study saved. Select another wall or change the lens to compare.')}
  };
  ui.q('[name=camera]').onchange=()=>{try{run(false)}catch(err){ui.notice(err.message)}};
  act.run=()=>run(false);act.save=()=>run(true);
  try{run(false)}catch(err){out(ui.alert([err.message]))}
}

const key=v=>String(v??'').trim().toLowerCase(),guid=v=>key(v).replace(/[{}-]/g,'');
const at=f=>f?f.universe+'.'+String(f.address).padStart(3,'0'):'—';
function patchRows(text){
  const raw=(root.TSAVInventory||require('./inventory.js')).parse(text);
  const columns=raw.shift()?.map(x=>key(x).replace(/[^a-z0-9]/g,''));
  check(columns?.length&&new Set(columns).size===columns.length&&raw.length>0&&raw.length<=10000,'Provide a unique CSV header and 1 to 10,000 fixtures.');
  return raw.map((row,i)=>{
    const v=Object.fromEntries(columns.map((k,j)=>[k,(row[j]||'').trim()]));
    const id=v.id||v.uuid||'',name=v.name||v.headname||v.label||'';
    const address=v.address||v.dmxno||v.dmxaddress;
    const pair=String(address).match(/^(\d+)[./:-](\d+)$/);
    const universe=+(v.universe||pair?.[1]||0);
    check((name||id)&&address&&!(v.universe&&pair&&+v.universe!==+pair[1]),'Check fixture identity and address on line '+(i+2)+'.');
    return {id,name,mode:v.mode||v.headtype||v.personality||'',universe,address:+(pair?.[2]||address),span:v.span?+v.span:null};
  });
}
function validateFixture(f){
  whole(f.universe,1,63999,'universe for '+f.name);
  whole(f.address,1,512,'address for '+f.name);
  if(f.span!=null)whole(f.span,1,512,'footprint for '+f.name);
  check(f.address+(f.span??1)<=513,f.name+' crosses a universe.');
}
function mappings(text){
  const entries=new Map();
  for(const line of String(text||'').split(/\r?\n/).filter(x=>x.trim())){
    const [from,to,...extra]=line.split('=').map(s=>s.trim());
    check(from&&to&&!extra.length&&!entries.has(key(from))&&!/[,\r\n]/.test(to),'Enter one unique Room mode = Console personality per line.');
    entries.set(key(from),to);
  }
  return entries;
}
const qualified=f=>[f.model,f.mode].filter(Boolean).join(' | ');
const personality=(alias,f)=>alias.get(key(qualified(f)))||alias.get(key(f.mode));
function compare(room,other,alias=new Map()){
  const result=[],seen=new Set(),names=new Map(),ids=new Map(),matches=new Map();
  for(const f of room){
    ids.set(guid(f.id),f);
    names.set(key(f.name),names.has(key(f.name))?null:f);
  }
  const incoming=other.map(f=>{
    const old=f.id?ids.get(guid(f.id)):names.get(key(f.name));
    if(old){
      check(!seen.has(old),'More than one row matches '+old.name+'. Use unique IDs.');
      seen.add(old);
    }
    const next={...f,span:f.span??old?.span??null};
    matches.set(next,old);return next;
  });
  const clashes=new Set();
  for(const list of [room,incoming]){
    let last=null;
    for(const f of list.slice().sort((a,b)=>a.universe-b.universe||a.address-b.address)){
      validateFixture(f);
      if(last&&f.universe===last.universe&&f.address<last.address+(last.span??1)){
        clashes.add(last);clashes.add(f);
        if(f.address+(f.span??1)<=last.address+(last.span??1))continue;
      }
      last=f;
    }
  }
  for(const f of incoming){
    const old=matches.get(f),notes=[];
    if(!old)notes.push(!f.id&&names.has(key(f.name))?'Ambiguous name':'Incoming only');
    else{
      if(at(old)!==at(f))notes.push('Repatch');
      if(!f.mode)notes.push('Mode unknown');else if(![key(old.mode),key(personality(alias,old))].includes(key(f.mode)))notes.push('Mode change');
      if(f.span&&old.span&&f.span!==old.span)notes.push('Footprint change');
    }
    if(clashes.has(f))notes.push('Incoming overlap');
    if(clashes.has(old))notes.push('Room overlap');
    if(!f.span)notes.push('Unknown footprint');
    result.push([old?.name||f.name,at(old),at(f),old?.mode||'',f.mode||'',f.span||'',notes.join(' · ')||'Match',old?.id||f.id]);
  }
  for(const x of room)if(!seen.has(x))result.push([x.name,at(x),'—',x.mode,'',x.span,clashes.has(x)?'Room only · Room overlap':'Room only',x.id]);
  return result;
}
function magic(room,alias,first){
  check(room.length>0,'Place and patch lights first.');
  whole(first,1,999999,'first head number');
  check(!compare(room,room).some(r=>r[6]!=='Match'),'Resolve overlapping room addresses and unknown footprints before transferring the patch.');
  const families=new Map();
  for(const f of room){
    const k=key(f.mode),familial=families.get(k)||new Set();
    familial.add(f.model);families.set(k,familial);
  }
  return [['Headno','Headname','Dmxno','Headtype','Gel','Pinv','Tinv','Swap'],...room.map((f,i)=>{
    const type=personality(alias,f);
    if(families.get(key(f.mode)).size>1)check(alias.has(key(qualified(f))),'Different lights share this mode. Specify '+qualified(f)+' = head type.');
    check(type,'Map the room mode '+f.mode+' to its exact MagicQ head type before export.');
    return [first+i,f.name,at(f).replace('.','-'),type,'No col','no','no','no'];
  })];
}
function rigRows(data){
  const lookup=new Map(data.profiles.map(m=>[JSON.stringify([m.profile,m.mode]),m]));
  return data.fixtures.map(f=>{
    const m=lookup.get(JSON.stringify([f.profile,f.mode]));
    check(m,'Missing GDTF mode for '+f.name+'.');
    return {...f,span:m.span};
  });
}
function translate(a,b){
  const group=(m)=>new Map(m.functions.map(f=>[key(f.attribute),f]));
  const x=group(a),y=group(b);
  return [...new Set([...x.keys(),...y.keys()])].map(k=>{
    const l=x.get(k),r=y.get(k);
    const offset=f=>f?[...Array(f.bytes)].map((_,i)=>f.offset+(f.lsb?f.bytes-1-i:i)).join(' / '):'—';
    return [(l||r).attribute,offset(l),offset(r),!r?'Removed':!l?'Added':l.bytes!==r.bytes?'Resolution':l.lsb!==r.lsb?'Byte order':l.offset!==r.offset?'Moved':'Same'];
  });
}
function patchUI(ui){
  const {ctx,act,button,panel,group,number:num,note,multi,read,stats,details,split,out,select}=ui;
  const lights=ctx.scene.devices.filter(d=>!d.part&&(d.category==='Lighting'||d.key?.startsWith('light:')));
  const room=lights.filter(d=>d.universe&&d.address&&d.span).sort((a,b)=>a.universe-b.universe||a.address-b.address||a.id.localeCompare(b.id));
  const old=ui.db().consoleBridge||{},modes=[...new Set(room.map(qualified))].sort();
  const embedded=ctx.embedded;
  const aliases=old.aliases??'';
  const cols=['Fixture','Room','Incoming','Room mode','Incoming mode','Span','Review','ID'];
  split(panel('Rig comparison',note('Refresh room first. Match incoming fixtures by ID or by a unique room name when no ID is supplied.')+
    row(button('csv','Compare CSV','primary'),...(embedded?[button('mvr','Inspect MVR'),button('gdtf','Inspect GDTF')]:[]))+
    note('CSV accepts ID or Name, Universe, Address, Mode and Span. MagicQ head lists can also use Headname, Dmxno and Headtype. Missing spans use the current room footprint where available.')+
    (!embedded?note('Use the Windows planner to inspect GDTF and MVR files.'):'')+
    '<h3>MagicQ head list</h3>'+multi('aliases','Model | Mode = exact MagicQ head type',aliases,'Example profile | Standard 16 = MyFixture_Standard')+
    num('first','First head number',old.first??1)+
    note('Match the head type in your console library. Head numbers follow ascending DMX address. Check multi-part fixtures, gel, inversion and swap before importing.')+
    row(button('save','Save mapping'),button('magic','MagicQ CSV'),button('room','Room CSV'))),
    panel('DMX patch',stats(['Patched',room.length],['Without active patch',lights.length-room.length],['Modes',modes.length])+
    details(['Model | Mode','Fixtures'],modes.map(m=>[m,room.filter(f=>qualified(f)===m).length]))+'<div class="eng-result"></div>'));
  const show=(other,info=[])=>{
    const rows=compare(room,other,mappings(read().aliases)),review=rows.filter(r=>r[6]!=='Match');
    out(stats(['Compared',rows.length],['Review',review.length])+ui.alert(info.slice(0,6))+button('export','Patch review CSV')+
      details(cols,[...review,...rows.filter(r=>r[6]==='Match')].slice(0,250))+note('Showing up to 250 fixtures. The comparison never changes your live patch.'));
    act.export=()=>ctx.csv('Patch-review.csv',[cols,...rows]);
  };
  const inspect=async ext=>{
    const file=await ctx.pick(ext);
    if(!file||!ui.current())return;
    check(file.size<=16000000,'Split the report into smaller groups.');
    const input=await file.text();
    if(!ui.current())return;
    if(ext==='csv')return show(patchRows(input));
    const rig=JSON.parse(input);
    if(ext==='mvr')return show(rigRows(rig),rig.warnings);
    const list=rig.profiles.map((m,i)=>[i,m.mode+' · '+m.span+' ch']);
    out(ui.alert(rig.warnings.slice(0,6))+note(rig.profiles[0].name)+'<div data-keep-result>'+
      group(select('fromMode','From mode',list,0),select('toMode','Target mode',list,list.length>1?1:0))+
      row(button('translate','Compare offsets'),button('channels','Map CSV'))+'<div data-map></div></div>');
    const labels=['Attribute','Source slots MSB first','Target slots MSB first','Review'];
    const table=()=>translate(rig.profiles[+read().fromMode],rig.profiles[+read().toMode]);
    act.translate=()=>ui.q('[data-map]').innerHTML=details(labels,table());
    act.channels=()=>ctx.csv('GDTF-offsets.csv',[labels,...table()]);
    ui.q('[name=fromMode]').onchange=ui.q('[name=toMode]').onchange=act.translate;
    act.translate();
  };
  act.csv=()=>inspect('csv');act.mvr=()=>inspect('mvr');act.gdtf=()=>inspect('gdtf');
  act.save=()=>{
    const {first,aliases}=read();mappings(aliases);whole(first,1,999999,'first head number');
    ui.write({consoleBridge:{first,aliases}});ui.message('Console mapping saved in this room.');
  };
  act.room=()=>ctx.csv('Room-patch.csv',[['ID','Name','Universe','Address','Mode','Span'],...room.map(f=>[f.id,f.name,f.universe,f.address,f.mode,f.span])]);
  act.magic=()=>{
    check(room.length===lights.length,'Review lights without an active patch before exporting.');
    ctx.csv('MagicQ-heads.csv',magic(room,mappings(read().aliases),read().first));
  };
  try{show(room)}catch(e){out(ui.alert([e.message]))}
}
const labels={walllab:'LED processor',shotlab:'Camera & LED',consolelab:'Console exchange'};
const api={labels,review,profiles,route,draw,angle,camera,patchRows,mappings,compare,magic,rigRows,translate,
  render:ui=>({walllab:wallUI,shotlab:cameraUI,consolelab:patchUI})[ui.mode](ui)};
root.TSAVAV62=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
