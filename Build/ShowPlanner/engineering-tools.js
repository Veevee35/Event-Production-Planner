// Supplemental room studies. Geometry stays in metres. Only an explicit
// alternative recall edits native actors. No network or equipment output.
(function(root){
'use strict';
const modes=['designs','surveys','projection','radio','measurements'];
const lib=(name,file)=>root['TSAV'+name]||require('./'+file+'.js');
const arr=a=>Array.isArray(a)?a:[];
const requireValue=(ok,message)=>{if(!ok)throw Error(message)};
const binary=(a,b,f)=>a.map((v,i)=>f(v,b[i]));
const sub=(a,b)=>binary(a,b,(x,y)=>x-y),add=(a,b)=>binary(a,b,(x,y)=>x+y);
const mul=(a,k)=>a.map(v=>v*k),dot=(a,b)=>a.reduce((n,x,i)=>n+x*b[i],0);
const cross=([a,b,c],[x,y,z])=>[b*z-c*y,c*x-a*z,a*y-b*x];
const norm=a=>Math.hypot(...a);
function unit(a){const n=norm(a);requireValue(n>1e-8,'Use distinct points on two different axes.');return mul(a,1/n)}
const vec=p=>[p.x,p.y,p.z],obj=([x,y,z])=>({x,y,z});
const idOf=d=>d.id.split(' / ')[0];
const num=(v,min,max,label)=>{
  const n=typeof v==='number'?v:typeof v==='string'&&v.trim()?Number(v):NaN;
  requireValue(Number.isFinite(n)&&n>=min&&n<=max,'Check '+label+' ('+min+' to '+max+').');return n;
};
const int=(v,min,max,label)=>{const n=num(v,min,max,label);requireValue(Number.isInteger(n),label+' must be a whole number.');return n};
const money=n=>n.toLocaleString('en-US',{style:'currency',currency:'USD'});
const uniqueText=(s,desc,max=160)=>{const name=String(s??'').trim();requireValue(name&&name.length<=max,'Provide '+desc+' up to '+max+' characters.');return name};
const date=()=>new Date().toISOString().slice(0,10);
const units=(u,p,digits=3)=>p.map(v=>u.to(v,'length',digits));
const compact=v=>Number(v.toFixed(6));
const allFinite=a=>a.length===3&&a.every(Number.isFinite);
function csvRecords(s,limit){
  requireValue(typeof s==='string'&&s.length<=8000000,'Use a CSV file up to 8 MB.');
  const raw=lib('Inventory','inventory').parse(s);
  const names=arr(raw.shift()).map(x=>x.trim().toLowerCase().replace(/[^a-z0-9]/g,''));
  requireValue(raw.length>=1&&raw.length<=limit&&names.length>1&&names.every(Boolean)&&new Set(names).size===names.length,
    'Use a header with unique column names and 1 to '+limit+' data records.');
  return raw.map((values,i)=>{
    requireValue(values.length<=names.length,'Extra data on CSV row '+(i+2)+'. Quote embedded commas.');
    return Object.fromEntries(names.map((key,j)=>[key,(values[j]||'').trim()]));
  });
}
function report(issues,warn){for(const w of issues.slice(0,8))warn(w);if(issues.length>8)warn((issues.length-8)+' additional findings. Review this study.')}
function review(ctx,warn){
  const db=ctx.state.engineering||{};
  if(arr(db.radio).length)report(radioStudy(db.radio,db.rfSettings||{}).warnings.map(x=>'RF · '+x),warn);
  for(const p of arr(db.projection)){
    const pair=screenPair(ctx,p.id);
    if(!pair || p.basis!==projectionBasis(ctx,pair))warn(p.name+' · review the projection design after room changes.');
    else report(arr(p.warnings).map(x=>p.name+' · '+x),warn);
  }
  for(const m of arr(db.measurements))if(m.basis!==audioBasis(ctx))warn(m.name+' · PA configuration changed. Compare field readings again.');
  for(const s of arr(db.surveys))if(s.error>s.tolerance)warn(s.name+' · check survey residual against tolerance.');
  for(const d of arr(db.designs))if(d.project!==ctx.scene.id)warn(d.name+' · saved for another project. Capture a local option before recall.');
}
function saveList(ui,key,items,patch={}){
  const next={...ui.db(),...patch,[key]:items};
  const bytes=new Blob([JSON.stringify({...ui.ctx.state,engineering:next})]).size;
  requireValue(bytes<=35000000,'Large room plan. Export a backup and remove unneeded studies before adding another.');
  ui.write({[key]:items,...patch});
}
function upsert(ui,key,record,patch={}){
  const items=ui.saved(key).slice(),i=items.findIndex(x=>x.id===record.id);
  if(i===-1)items.push(record);else items[i]=record;
  saveList(ui,key,items,patch);
}
function remove(ui,key,item){
  ui.act.remove=()=>{
    ui.out(ui.alert(['Remove “'+item.name+'” from these studies? The rest of the room is unchanged.'])+
      '<div class="row">'+ui.button('confirmRemove','Confirm removal')+ui.button('cancel','Keep')+'</div>');
    ui.act.confirmRemove=()=>{
      ui.write({[key]:ui.saved(key).filter(x=>x.id!==item.id)});ui.focus('');ui.message('Study removed.');
    };
    ui.act.cancel=ui.draw;
  };
  return ui.button('remove','Remove','small');
}
function picker(ui,key,label){
  const rows=ui.saved(key),old=rows.find(c=>c.id===ui.selected);
  return {old,rows,select:ui.select('selection',label,[['','+ New'],...rows.map(p=>[p.id,p.name])],old?.id||'')};
}
async function readFile(ui,ext){
  const file=await ui.ctx.pick(ext);
  if(!file)return null;
  requireValue(file.size<=(['xyz','pts','ply','obj'].includes(ext)?32000000:8000000),'Choose a smaller point set or table.');
  const value=await file.text();
  return ui.current()?value:null;
}

// Linked alternatives store only unlocked production equipment. Venue geometry,
// rates and available stock are deliberately evaluated against the active room.
function budget(items,inventory,extra=0){
  const records=new Map(inventory.map(item=>[item.key,item]));
  const products=new Map(),missing=[];
  for(const item of items){
    if(!(item.qty>0)||!item.key)continue;
    const current=products.get(item.key)||{key:item.key,name:item.model||item.name||item.key,qty:0};
    current.qty+=item.qty;
    products.set(item.key,current);
  }
  let total=num(extra,0,1e9,'additional cost'),count=0;
  for(const p of products.values()){
    const stock=records.get(p.key);
    p.rate=Number(stock?.rate||0);
    p.rent=Math.max(0,p.qty-(stock?.available||0));
    p.cost=Number((p.rate*p.rent).toFixed(2));
    if(p.rent&&!p.rate)missing.push(p.name);
    count+=p.qty;total+=p.cost;
  }
  return {products,missing,count,total:Number(total.toFixed(2))};
}
function compare(a,b){
  return [...new Set([...a.products.keys(),...b.products.keys()])].map(k=>{
    const x=a.products.get(k),y=b.products.get(k);
    return [(y||x).name,x?.qty||0,y?.qty||0,(y?.qty||0)-(x?.qty||0),y?.rent||0,y?.cost||0,Number(((y?.cost||0)-(x?.cost||0)).toFixed(2)),k];
  }).sort((x,y)=>Math.abs(y[3])-Math.abs(x[3])||x[0].localeCompare(y[0]));
}
function planPlot(ui,items){
  const r=ui.ctx.scene.room||{},w=r.width||20,d=r.depth||30;
  const scale=Math.min(560/w,280/d),px=y=>310+(y-(r.cy||0))*scale,py=x=>160-(x-(r.cx||0))*scale;
  const inside=new Set(),colors={Lighting:'#ffd65d',Stage:'#72cadf',Video:'#ffad67',Audio:'#3ddab8'};
  const shapes=[];
  for(const v of items){
    if(!Number.isFinite(v.x)||!Number.isFinite(v.y)||inside.has(idOf(v)))continue;
    inside.add(idOf(v));
    const x=px(v.y),y=py(v.x),w=Math.max(4,(v.width||0)*scale),h=Math.max(4,(v.depth||0)*scale);
    shapes.push('<rect transform="translate('+x+' '+y+') rotate('+Number(v.yaw||0)+')" x="'+(-w/2)+'" y="'+(-h/2)+'" width="'+w+'" height="'+h+'" fill="'+(Object.hasOwn(colors,v.category)?colors[v.category]:'#b6abc9')+'" opacity=".8"><title>'+ui.e(v.model||v.key)+'</title></rect>');
  }
  return '<svg viewBox="0 0 620 320" aria-label="Top view inside current venue"><rect x="'+(310-w*scale/2)+'" y="'+(160-d*scale/2)+'" width="'+w*scale+'" height="'+d*scale+'" fill="#13263b" stroke="#71879e"/>'+shapes.join('')+'</svg>';
}
function designs(ui){
  const {ctx,act,group,button,note,text,number,panel,details,select,split,out,stats,alert,read}=ui;
  const {old,rows,select:chooser}=picker(ui,'designs','Select an alternative');
  const inventory=ctx.baseItems();
  const summary=rows.map(x=>{
    const b=budget(x.items,inventory,x.extra);
    return [x.name,x.objects.length,b.count,money(b.total),b.missing.length];
  });
  split(panel('Design library',chooser+group(text('name','Option name',old?.name),number('extra','Other costs ($)',old?.extra??0))+
    text('notes','Labor, labor rates or exclusions',old?.notes,320)+
    '<div class="row">'+button('capture',old?'Capture as new':'Capture current design','primary')+(old?button('replace','Update from room')+remove(ui,'designs',old):'')+'</div>'+
    note('Capture the current arrangement, edit the 3D room, then capture another option. Each option stores unlocked stage decks, truss, drape, lighting fixtures, PA, LED walls, projection and confidence monitors.')+
    note('Venue, seating, locked objects, cameras, cues, event builder defaults and cable assignments stay shared. Review dependencies after a switch.'))+
    panel('Compare options',select('baseline','Baseline',[['','Current room'],...rows.filter(x=>x!==old).map(x=>[x.id,x.name])],'')+
      '<div class="row">'+(old?button('compare','Compare selected'):'')+button('inventory','Edit inventory rates')+'</div>'+
      note('Uses current Inventory to price shortages at cross-rent rates plus the option costs. Shared equipment, taxes and pre-booked rental charges are excluded. Missing prices count as zero.')),
    panel('Alternatives in this room',summary.length?details(['Option','Objects','Quantity','Estimate','Missing rates'],summary):note('No saved options yet.')+
      stats(['Room width',ui.u.fmt(ctx.scene.room?.width,'length')],['Room depth',ui.u.fmt(ctx.scene.room?.depth,'length')]))+
    panel(old?old.name:'Working layout','<div class="eng-result">'+planPlot(ui,old?.items||ctx.scene.devices)+
      note('Top view of the shared venue. Stage in blue, video in orange, audio in green and lighting in yellow.')+'</div>'));
  act.inventory=()=>ctx.go('inventory');
  async function capture(){
    requireValue(ctx.variant,'Open a room in the current Windows application.');
    const design=await ctx.variant({op:'capture'});
    requireValue(ui.current()&&design.project===ctx.scene.id,'The room changed. Capture again.');
    return design;
  }
  async function store(replace){
    const v=read(),name=uniqueText(v.name,'an option name'),extra=num(v.extra,0,1e9,'other costs');
    requireValue(!rows.some(x=>(!replace||x!==old)&&x.name.toLowerCase()===name.toLowerCase()),'Use a different option name or choose Update from room.');
    const {project,basis,objects,items}=await capture();
    requireValue(objects.length,'Add an unlocked stage, audio, lighting or video object before saving an option.');
    const id=replace?old.id:ctx.uid();
    upsert(ui,'designs',{id,project,basis,objects,items,name,extra,notes:v.notes});
    ui.focus(id);ui.message('Option captured. Save the event to keep the design library.');
  }
  act.capture=()=>store(false);
  if(!old)return;
  act.replace=()=>{
    out(alert(['Replace this saved option with the current room equipment?'])+button('overwrite','Replace '+old.name));
    act.overwrite=()=>store(true);
  };
  act.compare=async()=>{
    const v=read(),live=await capture(),base=rows.find(x=>x.id===v.baseline)||{...live,name:'Working layout',extra:0};
    const a=budget(base.items,inventory,base.extra),b=budget(old.items,inventory,old.extra);
    const columns=['Product',base.name,old.name,'Change','To rent','Cost $','Change $','Product key'],data=compare(a,b);
    const missing=[...new Set([...a.missing,...b.missing])];
    const replace=live.objects.filter(x=>!old.objects.some(y=>x.id===y.id)).length;
    out(stats(['Baseline',money(a.total)],['Selected',money(b.total)],['Difference',money(b.total-a.total)])+
      (missing.length?alert(['Incomplete estimate. Add rates for '+missing.slice(0,8).join(', ')+(missing.length>8?' and '+(missing.length-8)+' more.':'.')]):'')+
      note(old.notes||'No option notes.')+'<div class="et-pair"><div><h3>'+ui.e(base.name)+'</h3>'+planPlot(ui,base.items)+'</div><div><h3>'+ui.e(old.name)+'</h3>'+planPlot(ui,old.items)+'</div></div>'+
      details(columns,data)+button('export','Export comparison CSV')+
      alert(['Recall replaces '+live.objects.length+' unlocked production objects with '+old.objects.length+' saved objects. '+replace+' current IDs will be removed. Pause playback and disarm Art-Net. Keep a copy of your current design.'])+
      '<div data-keep-result>'+ui.toggle('armed','I reviewed the replacement and shared data',false)+'</div>'+button('apply','Recall '+old.name+' in 3D'));
    act.export=()=>ctx.csv('Design-comparison.csv',[['Option',base.name,old.name],['Other costs',base.extra,old.extra],['Estimated total',a.total,b.total],['Unpriced',...missing],columns,...data]);
    act.apply=async()=>{
      requireValue(read().armed,'Review the replacement and confirm before recall.');
      await ctx.variant({op:'apply',id:old.id,basis:live.basis});
      ctx.toast('Design recalled. Undo in the room to restore the previous equipment. Review patch, cable endpoints and cues.');
    };
  };
}

// A deterministic bounded sample keeps scans out of recurring planner autosaves.
// Always retain the first three landmarks and extrema. Parse by line so large
// text scans do not create millions of retained string objects.
function scan(text,ext,limit=18000){
  requireValue(typeof text==='string'&&text.length<=32000000&&!text.includes('\0'),'Export the scan as plain ASCII.');
  requireValue(['csv','xyz','ply','pts','obj'].includes(ext),'Choose CSV, XYZ, PTS, ASCII PLY or OBJ.');
  const lines=text.replace(/^\uFEFF/,'').matchAll(/[^\r\n]+/g),points=[],extrema=[];
  let ply=ext==='ply',header=ply,columns=[0,1,2],fields=[],declared=null,count=0,started=false,line=0,firstElement=true,inVertex=false,seed=104729;
  for(const [src] of lines){
    let row=src.trim();
    if(ext==='obj'){
      if(!/^v\s/.test(row))continue;
      row=row.slice(1).trim();
    }
    line++;
    if(!row||row.startsWith('#')||row.startsWith('//'))continue;
    if(header){
      if(line===1)requireValue(row==='ply','Choose an ASCII PLY file.');
      const tokens=row.split(/\s+/);
      if(tokens[0]==='format')requireValue(tokens[1]==='ascii','Binary PLY is unsupported. Export ASCII vertices.');
      if(tokens[0]==='element'){
        if(firstElement)requireValue(tokens[1]==='vertex','Place vertices before faces.');
        firstElement=false;inVertex=tokens[1]==='vertex';
        if(inVertex)declared=int(tokens[2],3,5000000,'vertex count');
      }else if(tokens[0]==='property'&&inVertex){
        requireValue(tokens[1]!=='list','Use scalar vertex coordinates.');
        fields.push(tokens.at(-1).toLowerCase());
      }
      if(row==='end_header'){
        columns=['x','y','z'].map(k=>fields.indexOf(k));
        requireValue(declared&&columns.every(n=>n>=0),'PLY needs x, y and z vertex properties.');
        header=false;
      }
      continue;
    }
    if(ply&&count===declared)break;
    const cells=(row.includes(',')?row.split(','):row.split(/\s+/)).map(s=>s.trim().replace(/^"|"$/g,''));
    if(!started){
      started=true;
      if(ext==='pts'&&cells.length===1){declared=int(cells[0],3,5000000,'point count');continue}
      if(!ply&&cells.some(x=>x.toLowerCase()==='x')){
        columns=['x','y','z'].map(k=>cells.findIndex(x=>x.toLowerCase()===k));
        requireValue(columns.every(i=>i!==-1),'Include all three headers x, y and z.');
        continue;
      }
    }
    const point=columns.map(i=>cells[i]?Number(cells[i]):NaN);
    requireValue(allFinite(point)&&point.every(x=>Math.abs(x)<=1e10),'Invalid XYZ coordinates at data line '+line+'.');
    for(let i=0;i<3;i++){
      if(!extrema[i]||point[i]<extrema[i][i])extrema[i]=point;
      if(!extrema[i+3]||point[i]>extrema[i+3][i])extrema[i+3]=point;
    }
    if(count<limit-6)points.push(point);
    else{
      seed=(Math.imul(seed,1664525)+1013904223)>>>0;
      const replace=3+Math.floor(seed/4294967296*(count-2));
      if(replace<limit-6)points[replace]=point;
    }
    count++;
  }
  requireValue(!header&&count>=3&&(!declared||declared===count),'Expected at least three points and the declared point count.');
  for(const p of extrema)if(!points.includes(p))points.push(p);
  return {points,count};
}
function axes([a,b,c]){
  const x=unit(sub(b,a)),z=unit(cross(x,unit(sub(c,a))));
  return [x,cross(z,x),z];
}
function calibration(scanPoints,worldPoints,mirror=false){
  requireValue([scanPoints,worldPoints].every(row=>row.length===3&&row.every(allFinite)),'Pick three scan points and enter all three room positions.');
  const local=axes(scanPoints),room=axes(worldPoints);
  const scale=num(norm(sub(worldPoints[1],worldPoints[0]))/norm(sub(scanPoints[1],scanPoints[0])),1e-9,1e6,'scale');
  if(mirror)room[2]=mul(room[2],-1);
  function apply(p){
    const v=sub(p,scanPoints[0]);
    return local.reduce((t,a,i)=>add(t,mul(room[i],dot(v,a)*scale)),worldPoints[0]);
  }
  const error=norm(sub(apply(scanPoints[2]),worldPoints[2]));
  return {apply,error,scale};
}
function limits(points){
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(const point of points)point.forEach((v,j)=>{lo[j]=Math.min(v,lo[j]);hi[j]=Math.max(v,hi[j])});
  return {lo,hi,size:sub(hi,lo),center:mul(add(hi,lo),.5)};
}
function cloudPlot(canvas,points,anchors,view,r,select){
  const c=canvas.getContext('2d');
  if(!c)return;
  const [h,v,k]=({plan:[1,0,2],front:[1,2,0],end:[0,2,1]})[view];
  const {size,lo,center}=limits(points),s=Math.min(860/Math.max(size[h],.001),430/Math.max(size[v],.001));
  const project=p=>[460+(p[h]-center[h])*s,245-(p[v]-center[v])*s];
  c.fillStyle='#081522';c.fillRect(0,0,920,490);
  for(const p of points){
    const [x,y]=project(p);
    c.fillStyle='hsl('+(196-34*(p[k]-lo[k])/Math.max(size[k],.001))+',76%,65%)';
    const t=points.length<200?5:2;c.fillRect(x-t/2,y-t/2,t,t);
  }
  if(r&&view==='plan'){
    c.strokeStyle='#ffaf59';c.lineWidth=2;c.setLineDash([7,5]);
    const [x,y]=project([r.cx||0,r.cy||0,0]);c.strokeRect(x-r.width*s/2,y-r.depth*s/2,r.width*s,r.depth*s);c.setLineDash([]);
  }
  c.font='bold 18px sans-serif';c.fillStyle='#ffc37d';c.strokeStyle='#ffffff';
  for(const [i,a] of anchors.entries()){
    if(!points[a])continue;
    const [x,y]=project(points[a]);
    c.beginPath();c.arc(x,y,7,0,Math.PI*2);c.stroke();c.fillText('ABC'[i],x+9,y-4);
  }
  canvas.onclick=select?(ev)=>{
    const box=canvas.getBoundingClientRect(),x=(ev.clientX-box.left)/box.width*920,y=(ev.clientY-box.top)/box.height*490;
    let nearest=Infinity,pick=0;
    points.forEach((p,i)=>{const [a,b]=project(p),d=(x-a)**2+(y-b)**2;if(d<nearest){nearest=d;pick=i}});
    select(pick);
  }:null;
}
function surveys(ui){
  const {ctx,q,act,u,lu,group,button,note,text,number,panel,details,select,split,out,stats,alert,length,toggle,read}=ui;
  const {old,select:chooser}=picker(ui,'surveys','Calibrated scan');
  let points=old?.points||[],count=old?.count||0,ids=old?.anchors||[0,1,2];
  const r=ctx.scene.room||{},a=r.depth||10,b=r.width||10,x=r.cx||0,y=r.cy||0;
  const target=old?.targets||[[x-a/2,y-b/2,0],[x+a/2,y-b/2,0],[x-a/2,y+b/2,0]];
  const marker=(k,j)=>group(number('i'+j,k+' · point #',ids[j]+1),...['X','Y','Z'].map((label,i)=>length('w'+j+i,k+' '+label,target[j][i])));
  split(panel('Register a point cloud',chooser+text('name','Survey name / date',old?.name||date())+
    group(select('ext','ASCII file type',['xyz','pts','ply','csv','obj'],old?.ext||'xyz'),button('load','Load point cloud','primary'))+
    note('Export a LiDAR scan or photogrammetry model as XYZ, PTS, CSV, OBJ or ASCII PLY vertices. Textures and faces are excluded. Use up to 32 MB for scan files or 8 MB for CSV. Up to 18,000 reference points are kept. Save a registration, then open Scan tracing.')+
    group(select('view','View',[['plan','Plan · Y / X'],['front','Front · Y / Z'],['end','End · X / Z']],'plan'),
      select('pick','Click to set',['A','B','C'],'A'))+
    '<p class="et-info" role="status"></p><canvas class="eng-map et-scan" width="920" height="490" aria-label="Pick landmarks in scan"></canvas>'+
    '<div class="et-coords"></div>'),
    panel('Match three landmarks',note('Pick A and B on a measured line. C defines the plane and checks scale. Enter room coordinates in '+lu+'. The defaults use three corners of the current room. Confirm each reference.')+
      ['A','B','C'].map(marker).join('')+
      group(length('tolerance','Maximum error at C',old?.tolerance??.05),toggle('mirror','Reflect across ABC',old?.mirror))+
      '<div class="row">'+button('preview','Check fit','primary')+button('save','Save registration')+(old?remove(ui,'surveys',old):'')+'</div>'+
      '<div class="eng-result"></div>'));
  function plot(){
    q('.et-info').textContent=points.length?(points.length.toLocaleString()+' of '+count.toLocaleString()+' points · source units'):'Load a point cloud to start.';
    q('.et-scan').hidden=!points.length;
    if(!points.length)return;
    const v=read(),ids=[0,1,2].map(i=>v['i'+i]-1);
    q('.et-coords').innerHTML=details(['Reference','X','Y','Z'],ids.map((i,j)=>['ABC'[j],...(points[i]||[])]));
    cloudPlot(q('.et-scan'),points,ids,v.view,null,i=>{
      const pick=q('[name=pick]'),which=pick.selectedIndex;
      q('[name=i'+which+']').value=i+1;
      pick.selectedIndex=(which+1)%3;
      out(note('Landmark updated. Check the fit.'));plot();
    });
  }
  q('[name=view]').onchange=plot;
  for(let i=0;i<3;i++)q('[name=i'+i+']').onchange=plot;
  let format=old?.ext;
  act.load=async()=>{
    const ext=read().ext,source=await readFile(ui,ext);if(source==null)return;
    const parsed=scan(source,ext);
    points=parsed.points;count=parsed.count;format=ext;
    for(let j=0;j<3;j++)q('[name=i'+j+']').value=j+1;
    plot();out(note('Choose landmarks on the map, or enter their sample numbers.'));
  };
  function run(commit){
    const v=read(),anchors=[0,1,2].map(j=>int(v['i'+j],1,points.length,'landmark number')-1);
    const targets=anchors.map((_,i)=>[0,1,2].map(j=>num(u.from(v['w'+i+j],'length'),-50000,50000,'landmark position')));
    const tolerance=num(u.from(v.tolerance,'length'),0,1000,'tolerance'),mirror=v.mirror;
    const fit=calibration(anchors.map(i=>points[i]),targets,mirror),cloud=points.map(fit.apply);
    requireValue(cloud.every(p=>p.every(value=>Math.abs(value)<100000)),'Survey extends beyond room limits. Check landmark units.');
    const {size}=limits(cloud);
    const name=uniqueText(v.name,'a survey name'),error=fit.error;
    const matches=()=>{
      const fresh=read();
      return ui.current()&&Object.keys(v).filter(k=>!k.startsWith('corner')).every(k=>fresh[k]===v[k]);
    };
    out(stats(['Distance scale',compact(fit.scale)+' m / unit'],['C residual',u.fmt(error,'length',4)],['Points',count])+
      (error>tolerance?alert(['Outside tolerance. Review landmark numbers and coordinates before saving.']):note('Within tolerance. Verify dimensions against independent field measurements.'))+
      note('Calibrated X / Y / Z extents · '+units(u,size).join(' × ')+' '+lu+'. In plan view the dashed line marks the current room.')+
      '<canvas class="eng-map et-fit" width="920" height="490" aria-label="Transformed survey"></canvas>'+
      button('export','Export registered sample CSV')+
      (error<=tolerance?'<div data-keep-result>'+note('Click opposite corners of a measured obstruction on the registered plot or enter two sample numbers. This creates an axis-aligned box for routing and sound studies. Review dimensions and loss in Obstacles.')+
        group(number('corner1','First sample',''),number('corner2','Second sample',''))+text('cornerName','Obstacle name',name+' obstacle')+'<p class="et-measure"></p>'+button('zone','Add measured obstacle')+'</div>':''));
    const map=q('.et-fit');
    let next=1;
    const refresh=()=>{
      const {corner1,corner2}=read(),picked=[corner1-1,corner2-1];
      cloudPlot(map,cloud,error<=tolerance?picked:anchors,v.view,r,error<=tolerance?i=>{
        q('[name=corner'+next+']').value=i+1;
        next=3-next;refresh();
      }:null);
      if(error>tolerance)return;
      const pair=picked.map(i=>cloud[i]);
      q('.et-measure').textContent=pair.every(Boolean)?'Distance '+u.fmt(norm(sub(...pair)),'length',3)+' · spans '+units(u,limits(pair).size).join(' / ')+' '+lu:'Pick two valid samples.';
    };
    if(error<=tolerance){
      map.style.cursor='crosshair';
      for(const key of ['corner1','corner2'])q('[name='+key+']').onchange=refresh;
    }
    refresh();
    act.export=()=>{requireValue(matches(),'Check the fit again.');ctx.csv('Survey-sample.csv',[['Sample','X '+lu,'Y '+lu,'Z '+lu,'Reference'],...cloud.map((p,i)=>[i+1,...units(u,p,6),'ABC'[anchors.indexOf(i)]||''])])};
    act.zone=()=>{
      requireValue(matches()&&error<=tolerance,'Check the fit before adding a zone.');
      const {corner1,corner2,cornerName}=read();
      const pair=[corner1,corner2].map(i=>cloud[int(i,1,cloud.length,'sample number')-1]);
      requireValue(norm(sub(...pair))>.001,'Use two distinct samples.');
      const {center,size}=limits(pair);
      const result={...obj(center),type:'Obstacle',dx:Math.max(.05,size[0]),dy:Math.max(.05,size[1]),dz:Math.max(.05,size[2]),loss:0,name:uniqueText(cornerName,'an obstacle name'),kind:'Measured',source:name,id:ctx.uid()};
      lib('Engineering','engineering').validZone(result);
      saveList(ui,'zones',[...ui.saved('zones'),result]);ui.message('Measured box added. Verify height and loss in Obstacles.');
    };
    if(commit){
      requireValue(error<=tolerance,'C is outside the specified tolerance.');
      const id=old?.id||ctx.uid();
      upsert(ui,'surveys',{id,name,points,count,ext:format,anchors,targets,tolerance,mirror,error});
      ui.focus(id);ui.message('Survey registration saved. Keep the original high-resolution scan separately.');
    }
  }
  act.save=()=>run(true);act.preview=()=>run(false);
  plot();if(old)run(false);
}

// Lens tables are body-dependent. Numeric sources are linked in EngineeringTools.md.
// No shift limits are inferred for bodies with only a throw range on file.
const lenses=[
  {id:'ep08',name:'Epson ELPLM08 · ≤8,500 lm WUXGA/WXGA',min:1.42,max:2.28,h:30,v:67},
  {id:'epw8',name:'Epson ELPLW08 · ≤8,500 lm WUXGA/WXGA',min:1.18,max:1.66,h:30,v:67},
  {id:'epw8b',name:'Epson ELPLW08 · 9,000–20,000 lm WUXGA',min:.86,max:1.21,h:18,v:60},
  {id:'dle150',name:'Panasonic PT-RZ120 / ET-DLE150 · WUXGA',min:1.30,max:1.89},
  {id:'dle250',name:'Panasonic PT-RZ120 / ET-DLE250 · WUXGA',min:2.27,max:3.62}
];
function screenPair(ctx,id){
  const screen=ctx.scene.devices.find(d=>d.id===id&&d.key?.startsWith('screen:'));
  const lens=ctx.scene.devices.find(d=>idOf(d)===id&&d.key?.startsWith('projector:'));
  return screen&&lens?{screen,lens}:null;
}
function projectionBasis(ctx,pair){
  // Keep a compact change detector instead of copying venue data into studies.
  const refs=ctx.scene.devices.filter(d=>!d.part&&!d.seats).map(d=>[d.id,d.key,d.x,d.y,d.z,d.width,d.height,d.depth,d.yaw,d.scenicBounds,d.movingBody]);
  return fingerprint([pair,refs,ctx.state.engineering?.zones]);
}
function fingerprint(parts){
  let code=0;const s=JSON.stringify(parts);
  for(let i=0;i<s.length;i++)code=(Math.imul(code,31)+s.charCodeAt(i))|0;
  return s.length+':'+code;
}
function optics({screen,lens},p){
  const rad=(screen.yaw||0)*Math.PI/180;
  const right=screen.rightEdge?vec(screen.rightEdge):mul([-Math.sin(rad),Math.cos(rad),0],screen.width);
  const up=screen.upEdge?vec(screen.upEdge):[0,0,screen.height];
  const width=num(norm(right),.01,500,'screen width'),height=num(norm(up),.01,500,'screen height');
  const U=unit(right),V=unit(up),N=unit(cross(U,V));
  const count=int(p.count,1,8,'projectors'),overlap=count===1?0:num(p.overlap,0,50,'overlap')/100;
  const tile=width/(count-(count-1)*overlap);
  const imageW=Math.max(tile,height*num(p.aspect,.2,8,'raster aspect ratio'));
  const imageH=imageW/p.aspect;
  const lumens=num(p.lumens,1,1000000,'source lumens'),throughput=num(p.efficiency,.1,100,'throughput')/100;
  const gain=num(p.gain,.05,10,'screen gain'),min=num(p.min,.01,100,'minimum throw'),max=num(p.max,min,100,'maximum throw');
  const lux=lumens*throughput/(imageW*imageH),nits=lux*gain/Math.PI;
  const warnings=[],tiles=[];
  const offsets=String(p.positions||'').trim();
  const positions=offsets?offsets.split(/\r?\n/).map(s=>s.trim().split(/[\s,]+/).map(v=>num(v,-50000,50000,'lens coordinate'))):null;
  requireValue(!positions||positions.length===count&&positions.every(allFinite),'Use one X Y Z lens position per projector.');
  const h=p.h!=null?num(p.h,0,300,'horizontal shift'):null,v=p.v!=null?num(p.v,0,300,'vertical shift'):null;
  if(h==null||v==null)warnings.push('Missing shift data. Verify both axes with the projector and lens chart.');
  if(imageW-tile>.005||imageH-height>.005)warnings.push('Raster extends beyond the active area. Mask unused pixels and check spill.');
  for(let i=0;i<count;i++){
    const centerX=-width/2+tile*(.5+i*(1-overlap));
    const center=add(vec(screen),mul(U,centerX));
    const source=positions?positions[i]:add(vec(lens),mul(U,centerX));
    const delta=sub(source,center);
    const axis=dot(delta,N),distance=num(Math.abs(axis),.01,50000,'perpendicular lens distance');
    const ratio=distance/imageW;
    const horizontal=-100*dot(delta,U)/imageW,vertical=-100*dot(delta,V)/imageH;
    if(ratio<min-1e-6||ratio>max+1e-6)warnings.push('Unit '+(i+1)+' · throw is outside the lens range.');
    if(h!=null&&Math.abs(horizontal)>h+.001||v!=null&&Math.abs(vertical)>v+.001)warnings.push('Unit '+(i+1)+' · shift exceeds an axis limit.');
    else if(Math.abs(horizontal)>.001&&Math.abs(vertical)>.001)warnings.push('Unit '+(i+1)+' · check combined lens shift against the body chart.');
    tiles.push({source,center,centerX,distance,ratio,horizontal,vertical,rear:axis>0});
  }
  return {tiles,warnings,U,V,width,height,tile,overlap:tile*overlap,imageW,imageH,lux,nits,min:min*imageW,max:max*imageW};
}
async function projectionMap(ctx,pair,cfg){
  const output=optics(pair,cfg),A=lib('Analysis','analysis'),E=lib('Engineering','engineering');
  const devices=ctx.scene.devices.filter(d=>idOf(d)!==pair.screen.id);
  const shapes=A.shapes(devices),zones=arr(ctx.state.engineering?.zones).filter(z=>['Obstacle','Wall','Balcony'].includes(z.type)).map(z=>({...z,bounds:E.bounds(z)}));
  const cols=32,rows=16;
  for(const [i,t] of output.tiles.entries()){
    const points=Array.from({length:cols*rows},(_,j)=>obj(add(add(t.center,mul(output.U,output.tile*((j%cols+.5)/cols-.5))),
      mul(output.V,output.height*(.5-(Math.floor(j/cols)+.5)/rows)))));
    const source=obj(t.source);
    let mesh=[];
    if(cfg.mesh){
      const result=await ctx.venueTrace({...source,eyes:points});
      requireValue(result.parts&&result.hits?.length===points.length,'No imported venue collision mesh could be traced. Clear the mesh check or import a room.');
      mesh=result.hits;
    }
    t.grid=A.sightlines(points,source,shapes,0,mesh).map(hit=>hit.blocker||zones.find(z=>E.crosses(hit,source,z.bounds))?.name||'');
    const blocked=t.grid.filter(Boolean);
    t.blocked=100*blocked.length/(cols*rows);t.obstacles=[...new Set(blocked)];
    if(blocked.length)output.warnings.push('Unit '+(i+1)+' · projected shadow from '+t.obstacles.slice(0,5).join(', ')+'.');
  }
  return {...output,cols,rows};
}
function gridPlot(ui,o){
  const width=840,height=280;
  const x=k=>width*(k/o.width+.5);
  return '<svg viewBox="0 0 840 310" aria-label="Projection overlap and sampled shadow map">'+o.tiles.map((t,i)=>{
    const left=x(t.centerX-o.tile/2),w=width*o.tile/o.width;
    const tiles=t.grid.map((v,j)=>!v?'':'<rect x="'+(left+j%o.cols*w/o.cols)+'" y="'+(Math.floor(j/o.cols)*height/o.rows)+'" width="'+w/o.cols+'" height="'+height/o.rows+'" fill="#f78255"><title>'+ui.e(v)+'</title></rect>').join('');
    return '<rect x="'+left+'" width="'+w+'" height="'+height+'" stroke="#a3e6ff" fill="#1c8aac" opacity=".6"/>'+tiles+
      '<text x="'+x(t.centerX)+'" y="302" text-anchor="middle" fill="white" font-size="16">'+(i+1)+'</text>';
  }).join('')+'</svg>';
}
function projection(ui){
  const {ctx,q,act,u,lu,e,group,button,note,text,number,panel,details,select,split,out,stats,alert,multi,toggle,read}=ui;
  const screens=ctx.scene.devices.filter(d=>d.key?.startsWith('screen:'));
  const opts=screens.map(d=>[d.id,d.name]);
  for(const p of ui.saved('projection'))if(!opts.some(([id])=>id===p.id))opts.push([p.id,'Missing · '+p.name]);
  const id=opts.some(([id])=>id===ui.selected)?ui.selected:opts[0]?.[0],old=ui.saved('projection').find(p=>p.id===id);
  const pair=screenPair(ctx,id),chooser=select('selection','Screen',opts,id);
  if(!pair){
    ui.setEmpty(panel('Projection study',(opts.length?chooser:'')+note('Add a projection screen and lens in the room to calculate its throw and shadows.')+(old?remove(ui,'projection',old):'')));
    return;
  }
  const p=old||{...lenses[0],lens:lenses[0].id,profile:lenses[0].name};
  const existing=ui.saved('projection').filter(x=>x.lens==='custom');
  const profiles=lenses.concat(existing.map(x=>({...x,id:'saved-'+x.id,name:x.profile})));
  const locations=(p.positions||'').split('\n').filter(Boolean).map(line=>units(u,line.split(' ').map(Number),6).join(' ')).join('\n');
  split(panel('Screen and optics',chooser+note('Current projector · '+pair.lens.model)+
    select('lens','Lens profile',[...profiles.map(x=>[x.id,x.name]),['custom','Custom lens']],p.lens)+text('profile','Projector / lens reference',p.profile)+
    group(number('min','Minimum throw ratio',p.min),number('max','Maximum throw ratio',p.max),number('h','Horizontal ± (%)',p.h??''),number('v','Vertical ± (%)',p.v??''))+
    group(number('aspect','Raster width / height',p.aspect??1.6),number('count','Projectors across',p.count??1),
      number('overlap','Overlap (% of active tile)',p.overlap??15),number('lumens','Lumens each',p.lumens??8000),
      number('efficiency','Delivered light (%)',p.efficiency??75),number('gain','Screen gain',p.gain??1))+
    multi('positions','Lens X Y Z ('+lu+') · optional, one row per projector',locations,'Blank uses room lens offset at each tile center')+
    toggle('mesh','Trace imported venue collision mesh too',!!p.mesh)+
    '<div class="row">'+button('preview','Trace projection','primary')+button('save','Save study')+(old?remove(ui,'projection',old):'')+'</div>'),
    panel('Throw, shift and uniformity',stats(['Image width',u.fmt(pair.screen.width,'length')],['Image height',u.fmt(pair.screen.height,'length')])+
      note('Parallel optical axes. The app covers the tile with a full raster, then masks overspill. Expected brightness assumes a uniform field and complementary blending. Set measured light output and gain. Check actual optical limits with the manufacturer.')+
      note('Screen-right and up shifts use the full raster width and height. Shadow estimates sample 512 rays per tile against room equipment and wall, balcony and obstacle zones. Audience members and moving people are excluded.')+
      '<div class="eng-result">'+(old?note('Run Trace projection to update the shadow map.'):'')+'</div>'));
  const custom=()=>{q('[name=lens]').value='custom'};
  q('[name=lens]').onchange=()=>{
    const profile=profiles.find(x=>x.id===read().lens);if(!profile)return;
    for(const key of ['min','max','h','v'])q('[name='+key+']').value=profile[key]??'';
    q('[name=profile]').value=profile.name;
    if(profile.id.startsWith('saved-'))custom();
  };
  for(const key of ['profile','min','max','h','v'])q('[name='+key+']').oninput=custom;
  async function run(commit){
    const v=read(),positions=v.positions?v.positions.split(/\r?\n/).map(s=>s.trim().split(/[\s,]+/).map(x=>u.from(num(x,-1e6,1e6,'lens position'),'length')).join(' ')).join('\n'):'';
    const cfg={...v,id,name:pair.screen.name,profile:uniqueText(v.profile,'a lens designation'),positions,basis:projectionBasis(ctx,pair)};
    delete cfg.selection;
    const o=await projectionMap(ctx,pair,cfg);
    if(!ui.current()||JSON.stringify(read())!==JSON.stringify(v))return;
    const columns=['Unit','Side','Throw '+lu,'Ratio','H %','V %','Shadow %','Obstructions','Lens X '+lu,'Y '+lu,'Z '+lu];
    const data=o.tiles.map((t,i)=>[i+1,t.rear?'Rear':'Front',u.to(t.distance,'length',3),ui.fmt(t.ratio,3),ui.fmt(t.horizontal),ui.fmt(t.vertical),ui.fmt(t.blocked),t.obstacles.join(', '),...units(u,t.source)]);
    out(stats(['Valid throw range',u.to(o.min,'length',2)+' – '+u.fmt(o.max,'length')],['Overlap',u.fmt(o.overlap,'length')],['Illuminance',ui.fmt(o.lux,0)+' lx'],['Luminance',ui.fmt(o.nits,1)+' cd/m²'])+
      note('Active tile '+u.fmt(o.tile,'length')+' · full raster '+u.fmt(o.imageW,'length')+' × '+u.fmt(o.imageH,'length'))+
      gridPlot(ui,o)+note('Light blue shows overlap. Orange cells show a ray blocked on at least one projector.')+alert(o.warnings)+details(columns,data)+button('export','Export projection CSV'));
    act.export=()=>ctx.csv('Projection-study.csv',[[cfg.name,cfg.profile],['Illuminance lx',o.lux,'Luminance cd/m²',o.nits],['Blend '+lu,u.to(o.overlap,'length')],columns,...data,...o.warnings.map(w=>[w])]);
    if(commit){upsert(ui,'projection',{...cfg,warnings:o.warnings});ui.message('Projection study saved for '+cfg.name+'.')}
  }
  act.preview=()=>run(false);act.save=()=>run(true);
}

// RF coordination uses kHz integers for spacing. Tests cover pair spacing and
// both 2f1-f2 products. The operator imports coordinated values from a survey.
const kinds=['Mic','IEM','Intercom'];
const radioFields=['name','type','mhz','model','tx','rx','antenna','port','path','battery','start','minutes','note'];
function rfTime(s){
  const m=/^(\d{1,2}):(\d{2})$/.exec(s);
  requireValue(m,'Use HH:MM for the battery start.');
  return int(m[1],0,23,'start hour')*60+int(m[2],0,59,'start minute');
}
function clock(minutes){
  const day=Math.floor(minutes/1440);
  return String(Math.floor(minutes/60)%24).padStart(2,'0')+':'+String(minutes%60).padStart(2,'0')+(day?' +'+day+'d':'');
}
function validatedRF(row){
  const name=uniqueText(row.name,'an RF name',96);
  const type=kinds.find(x=>x.toLowerCase()===String(row.type||'Mic').toLowerCase());
  requireValue(type,'Choose Mic, IEM or Intercom for '+name+'.');
  const mhz=num(row.mhz,1,100000,name+' frequency in MHz');
  requireValue(Math.abs(mhz*1000-Math.round(mhz*1000))<1e-6,'Use at most three decimals for frequency in MHz.');
  const out={id:row.id,name,type,mhz};
  for(const k of radioFields.slice(3))out[k]=String(row[k]??'').trim().slice(0,160);
  if(out.start||out.minutes){
    out.start=clock(rfTime(out.start));
    out.minutes=int(out.minutes,1,10080,'battery runtime in minutes');
  }
  return out;
}
function importRF(text,uid){
  const data=csvRecords(text,256);
  return data.map((r,i)=>{
    const value=r.mhz||r.frequencymhz||r.frequency||r.freq||'';
    const standard=value.replace(/\s*mhz$/i,'');
    try{
      return validatedRF({...r,id:uid(),name:r.name||r.channelname||r.channel||r.label,type:r.type||r.kind,
        mhz:standard,model:r.model||r.devicemodel,tx:r.tx||r.transmitter,rx:r.rx||r.receiver,antenna:r.antenna||r.distribution,
        minutes:r.minutes||r.runtimemin});
    }catch(err){throw Error('CSV row '+(i+2)+' · '+err.message)}
  });
}
function radioStudy(rows,options={}){
  const spacing=num(options.spacing??350,1,10000,'minimum spacing in kHz');
  const guard=num(options.guard??100,0,10000,'intermod guard in kHz');
  const reserve=int(options.reserve??30,0,1440,'battery reserve');
  const exclude=String(options.exclude||'').trim();
  const bands=!exclude?[]:exclude.split(/\r?\n/).filter(s=>s.trim()).map(s=>{
    const r=s.trim().split(/\s*[-,]\s*/);
    requireValue(r.length===2,'Enter one excluded start-end range in MHz per line.');
    const a=num(r[0],0,100000,'excluded start');
    return [a,num(r[1],a,100000,'excluded end')];
  });
  requireValue(rows.length<=256&&bands.length<=512,'Limit the plan to 256 RF links and 512 exclusion bands.');
  const sorted=rows.map(validatedRF).sort((a,b)=>a.mhz-b.mhz);
  const warnings=[],notes=new Map(),ports=new Map(),names=new Set(),changes=[];
  const flag=(p,text)=>{if(!notes.has(p.id))notes.set(p.id,new Set());notes.get(p.id).add(text)};
  for(const p of sorted){
    requireValue(!names.has(p.name.toLowerCase()),'Use unique RF channel names. Duplicate · '+p.name);names.add(p.name.toLowerCase());
    if(bands.some(([a,b])=>p.mhz>=a&&p.mhz<=b))flag(p,'In an exclusion range');
    if(p.antenna&&p.port){
      const key=JSON.stringify([p.antenna.toLowerCase(),p.port.toLowerCase()]);
      const prior=ports.get(key);
      if(prior){flag(p,'Shares port with '+prior.name);flag(prior,'Shares port with '+p.name)}
      ports.set(key,p);
    }
    if(p.start){
      const start=rfTime(p.start);
      if(reserve>=p.minutes)flag(p,'Runtime does not cover reserve');
      const due=start+Math.max(0,p.minutes-reserve);
      changes.push({name:p.name,due,battery:p.battery,swap:clock(due),stop:clock(start+p.minutes)});
    }
  }
  const f=sorted.map(p=>Math.round(1000*p.mhz));
  for(let i=0;i<sorted.length;i++)for(let j=0;j<sorted.length;j++){
    if(i===j)continue;
    if(Math.abs(f[i]-f[j])<spacing)flag(sorted[i],'Too near '+sorted[j].name);
    if(!guard)continue;
    const im=2*f[i]-f[j];
    let low=0,high=sorted.length;
    while(low<high){const mid=(low+high)>>1;if(f[mid]<im-guard)low=mid+1;else high=mid}
    for(let k=low;k<sorted.length&&f[k]<=im+guard;k++)if(k!==i&&k!==j&&(!notes.has(sorted[k].id)||notes.get(sorted[k].id).size<8))
      flag(sorted[k],'IM3 '+(im/1000).toFixed(3)+' from '+sorted[i].name+' × 2 − '+sorted[j].name);
  }
  for(const p of sorted)if(notes.has(p.id))warnings.push(p.name+' · '+[...notes.get(p.id)].slice(0,8).join(', '));
  return {warnings,notes,sorted,changes:changes.sort((a,b)=>a.due-b.due)};
}
function radio(ui){
  const {ctx,q,act,group,button,note,text,number,panel,details,select,split,out,stats,alert,multi,read}=ui;
  const {old,rows,select:chooser}=picker(ui,'radio','Assigned link'),p=old||{},s=ui.db().rfSettings||{};
  const section=panel('Channel assignment',chooser+
    group(text('name','Channel / operator',p.name,96),select('type','Service',kinds,p.type),number('mhz','Frequency (MHz)',p.mhz??''))+
    group(text('model','System model',p.model),text('tx','Transmitter / serial',p.tx),text('rx','Receiver / serial',p.rx))+
    group(text('antenna','Distribution / combiner',p.antenna),text('port','Port',p.port),text('path','Antenna / feed',p.path))+
    group(text('battery','Pack / battery',p.battery),text('start','Fresh at HH:MM',p.start),number('minutes','Runtime (min)',p.minutes??''))+
    text('note','Notes',p.note)+'<div class="row">'+button('save','Save link','primary')+(old?remove(ui,'radio',old):'')+'</div>');
  split(section+panel('Coordination file',note('Import a CSV with name, type, mhz and optional model, tx, rx, antenna, port, path, battery, start, minutes, note. Review before appending. Existing channels stay intact.')+
    '<div class="row">'+button('load','Import coordination CSV')+button('blank','CSV template')+'</div>'),
    panel('Review the RF plan',group(number('spacing','Spacing (kHz)',s.spacing??350),number('guard','IM3 guard (kHz)',s.guard??100),number('reserve','Battery reserve (min)',s.reserve??30))+
      multi('exclude','Exclude frequencies (MHz)',s.exclude,'One range per line, e.g. 500-503')+
      note('Set criteria from your external coordination plan. These example values are editable. Screens same-room carrier spacing, distribution port reuse, excluded ranges and two-transmitter 2f₁−f₂ products only. Verify local permissions, receiver limits, antenna coverage and spectrum on site. No radios are tuned.')+
      button('check','Save criteria and check all')+'<div class="eng-result"></div>'));
  function settings(){const {spacing,guard,reserve,exclude}=read();return {spacing,guard,reserve,exclude}}
  function show(items,preview=false){
    const result=radioStudy(items,settings());
    const {warnings,changes,sorted,notes}=result;
    const battery=[['Channel','Pack','Swap by','Estimated end'],...changes.map(c=>[c.name,c.battery,c.swap,c.stop])];
    const columns=['Channel','Type','MHz','TX','RX','Distribution','Port','Path','Findings'];
    const list=sorted.map(p=>[p.name,p.type,p.mhz.toFixed(3),p.tx,p.rx,p.antenna,p.port,p.path,[...(notes.get(p.id)||[])].slice(0,8).join(' · ')]);
    out((preview?alert(['Preview includes '+(items.length-rows.length)+' incoming links. Check all assignments.'])+button('commit','Append imported links','primary'):'')+
      stats(['Links',sorted.length],['Flagged channels',warnings.length],['Battery calls',battery.length-1])+
      details(columns,list)+'<h3>Battery changes</h3>'+details(battery[0],battery.slice(1))+
      '<div class="row">'+button('export','Export links CSV')+button('report','Export field list')+'</div>');
    act.export=()=>ctx.csv('RF-links.csv',[radioFields,...sorted.map(p=>radioFields.map(k=>p[k]))]);
    act.report=()=>ctx.csv('RF-cards.csv',[columns,...list,[],...battery]);
  }
  act.blank=()=>ctx.csv('RF-template.csv',[radioFields]);
  act.load=async()=>{
    const file=await readFile(ui,'csv');if(file==null)return;
    const incoming=importRF(file,()=>ctx.uid()),items=[...rows,...incoming];
    show(items,true);
    act.commit=()=>{
      radioStudy(items,settings());saveList(ui,'radio',items,{rfSettings:settings()});
      ui.focus(incoming[0].id);ui.message('Appended '+incoming.length+' RF links.');
    };
  };
  act.check=()=>{show(rows);ui.write({rfSettings:settings()});ui.message('Coordination criteria saved.')};
  act.save=()=>{
    const rec=validatedRF({...read(),id:old?.id||ctx.uid()});
    radioStudy([...rows.filter(x=>x!==old),rec],settings());
    upsert(ui,'radio',rec,{rfSettings:settings()});ui.focus(rec.id);ui.message('RF assignment saved.');
  };
  show(rows);
}

function audioBasis(ctx){
  const s=ctx.state.engineering||{};
  return fingerprint([s.speakers,s.zones,s.listening,ctx.scene.devices.map(d=>[d.id,d.key,d.x,d.y,d.z,d.yaw,d.cabinets,d.width,d.height,d.depth,d.scenicBounds])]);
}
function readings(source){
  return csvRecords(source,2048).map((r,i)=>{
    const row=' at row '+(i+2);
    const coordinates=['x','y','z'].every(k=>r[k]!==undefined&&r[k]!=='');
    const chair=int(r.seat||0,0,50000,'seat'+row);
    requireValue(coordinates!==!!chair,'Supply either XYZ or a listener number'+row+'.');
    const id=i+1;
    const label=String(r.label||r.name||r.position||'Point '+id).slice(0,100);
    const hz=num(r.hz||r.frequency,10,40000,'frequency'+row);
    const spl=num(r.spl||r.dbspl||r.level,-100,220,'SPL'+row);
    const arrival=num(r.arrivalms||r.firstms||r.time,0,120000,'arrival in ms'+row);
    const coords=chair?{}:obj(['x','y','z'].map(k=>num(r[k],-50000,50000,k+row)));
    return {id,label,seat:chair,...coords,hz,spl,arrival};
  });
}
const median=values=>{
  const a=values.slice().sort((x,y)=>x-y);
  return (a[Math.floor((a.length-1)/2)]+a[Math.floor(a.length/2)])/2;
};
async function measure(ctx,rows,settings){
  requireValue(rows.length>0&&rows.length<=2048,'Load a CSV with 1 to 2,048 measurement records.');
  const E=lib('Engineering','engineering'),db=ctx.state.engineering||{};
  const active=arr(db.speakers).filter(s=>s.on&&(!settings.source||s.id===settings.source));
  requireValue(active.length,'Enable and save a speaker profile in Sound first.');
  const study={...ctx,state:{...ctx.state,engineering:{...db,speakers:active}}};
  const options={eye:1.2,speed:343,threshold:70,scenic:0,venue:0,coherent:false,...db.listening};
  const positions=rows.some(r=>r.seat)?E.listeners(ctx,options.eye):[];
  const hz=new Set(rows.map(r=>r.hz));
  requireValue(hz.size<=64,'Use up to 64 bands per comparison.');
  const result=[];
  for(const f of hz){
    const samples=rows.filter(r=>r.hz===f).map(r=>{
      if(!r.seat)return r;
      const seat=positions[r.seat-1];
      requireValue(seat,'Listener '+r.seat+' is missing from this room.');
      return {...r,...obj(vec(seat)),label:r.label+' · '+seat.label};
    });
    const model=E.modelSound(study,f,options);
    const predictions=await E.sound(study,model,options.venue>0,()=>{},samples);
    for(const p of predictions)result.push({...p,error:p.spl-p.level,late:p.arrival-p.first});
  }
  result.sort((a,b)=>a.id-b.id);
  const bias=median(result.map(p=>p.error)),late=median(result.map(p=>p.late));
  const miss=median(result.map(p=>Math.abs(p.error))),drift=median(result.map(p=>Math.abs(p.late)));
  return {result,bias,late,miss,drift,options,source:settings.source?active[0]:null};
}
function measurements(ui){
  const {ctx,q,act,group,button,note,text,number,panel,details,select,split,out,stats,alert,read}=ui;
  const {old,select:chooser}=picker(ui,'measurements','Measurement set');
  const sources=ui.saved('speakers').filter(x=>x.on);
  let input=old?.rows||[];
  const sourceOptions=[['','All enabled speaker groups'],...sources.map(s=>[s.id,s.name])];
  if(old?.source&&!sources.some(s=>s.id===old.source))sourceOptions.push([old.source,'Missing or disabled group']);
  split(panel('Field comparison',chooser+text('name','Site, instrument and date',old?.name||date())+
    select('source','Measured source',sourceOptions,old?.source)+
    group(number('splTolerance','Level tolerance (dB)',old?.splTolerance??3),number('timeTolerance','Arrival tolerance (ms)',old?.timeTolerance??1))+
    note('CSV columns · label, x, y, z, seat, hz, spl, arrivalMs. Use microphone XYZ in metres, or a listener number from the template. Use one frequency per row. First arrival needs the same time reference as the model.')+
    '<div class="row">'+button('template','Listener template')+button('load','Load measurements')+'</div><div class="et-info"></div>'+
    '<div class="row">'+button('run','Compare','primary')+button('save','Save comparison')+button('sound','Sound profiles')+(old?remove(ui,'measurements',old):'')+'</div>'),
    panel('Measured minus predicted',note('Uses the current speaker responses, aiming, delays, phase mode, air speed and path losses from Sound. Check your measurement timing and gain reference. Review relative speaker timing under Design checks.')+
      (old&&old.basis!==audioBasis(ctx)?alert(['Model changed since this set was saved. Run a fresh comparison.']):'')+
      '<div class="eng-result"></div>')+
    panel('Model adjustment history',ui.saved('adjustments').length?details(['When','Study','Group','Gain before / after (dB)','Delay before / after (ms)'],ui.saved('adjustments').slice(-30).reverse().map(row=>[row.date,row.name,row.group,row.gain.join(' / '),row.delay.join(' / ')])):note('Approved changes to a single model source appear here.')));
  function status(){q('.et-info').textContent=input.length+' readings ready'}
  status();
  act.sound=()=>ui.change('sound');
  act.template=()=>{
    const p=ui.db().listening||{},E=lib('Engineering','engineering');
    const cols=['label','x','y','z','seat','hz','spl','arrivalMs'];
    const seats=E.listeners(ctx,p.eye??1.2);
    ctx.csv('Measurement-template.csv',[cols,...seats.slice(0,2048).map((s,i)=>[s.label,'','','',i+1,p.hz||1000,'',''])]);
    if(seats.length>2048)ui.message('Template includes the first 2,048 listeners. Use XYZ or edit listener numbers for additional positions.');
  };
  act.load=async()=>{
    const src=await readFile(ui,'csv');if(src==null)return;
    input=readings(src);status();out(note('Check the selected speaker and compare the readings.'));
  };
  let token=0;
  async function run(commit){
    const pending=++token,selected=input,basis=audioBasis(ctx),v=read();
    const name=uniqueText(v.name,'the site and measurement reference');
    const splTolerance=num(v.splTolerance,0,200,'level tolerance'),timeTolerance=num(v.timeTolerance,0,60000,'arrival tolerance');
    const {result,bias,late,miss,drift,options,source}=await measure(ctx,selected,v);
    if(pending!==token||!ui.current()||selected!==input||JSON.stringify(read())!==JSON.stringify(v))return;
    requireValue(basis===audioBasis(ctx),'The PA changed. Compare the new configuration.');
    const outside=p=>Math.abs(p.error)>splTolerance||Math.abs(p.late)>timeTolerance;
    const columns=['Position','Hz','Model dB','Meter dB','Δ dB','First ms','Arrival ms','Δ ms','Review','X m','Y m','Z m'];
    const data=result.map(p=>[p.label,p.hz,ui.fmt(p.level),p.spl,ui.fmt(p.error),ui.fmt(p.first),p.arrival,ui.fmt(p.late),outside(p)?'Outside tolerance':'',...vec(p).map(compact)]);
    const flagged=result.filter(outside).length;
    const response=stats(['Readings',data.length],['Outside tolerance',flagged],['Median absolute level error',ui.fmt(miss)+' dB'],['Median absolute timing error',ui.fmt(drift)+' ms'])+
      note((options.coherent?'Coherent tones':'Independent sources')+' · median signed offsets '+ui.fmt(bias)+' dB / '+ui.fmt(late)+' ms')+
      details(columns,data)+button('export','Export comparison CSV');
    const correction=source?'<div class="et-adjust" data-keep-result><h3>Calibrate '+ui.e(source.name)+'</h3>'+
      note('Suggested model changes add the median observed offsets to the saved gain and delay. Review the values before applying. This calibrates the estimate only. It does not tune speakers.')+
      group(number('adjustGain','New model gain (dB)',ui.fmt(source.gain+bias,3)),number('adjustDelay','New delay (ms)',ui.fmt(source.delay+late,3)))+
      ui.toggle('approve','I reviewed the measurement reference and values',false)+button('apply','Apply to this model')+'</div>':
      note('Select one source group to review a gain and delay adjustment for that group.');
    out(response+correction);
    act.export=()=>ctx.csv('Measured-audio.csv',[[name,source?.name||'All enabled'],columns,...data]);
    act.apply=()=>{
      const change=read();
      requireValue(change.approve&&source&&audioBasis(ctx)===basis&&selected===input,'Review the selected measurement and coefficients again.');
      const gain=num(change.adjustGain,-120,60,'gain'),delay=num(change.adjustDelay,0,60000,'delay');
      const next={...source,gain,delay};
      lib('Engineering','engineering').sourceProfile(next);
      const log={date:new Date().toISOString(),name,group:source.name,gain:[source.gain,gain],delay:[source.delay,delay]};
      saveList(ui,'speakers',ui.saved('speakers').map(s=>s.id===source.id?next:s),{adjustments:[...ui.saved('adjustments'),log].slice(-200)});
      ui.draw();ui.message('Model updated. Recheck the saved readings and listen on site.');
    };
    if(commit){
      const id=old?.id||ctx.uid();
      upsert(ui,'measurements',{id,name,source:v.source,splTolerance,timeTolerance,rows:input,basis,bias,late,miss,drift,flagged});
      ui.focus(id);ui.message('Readings and comparison saved. Compare again to recalculate against the current room.');
    }
  }
  act.run=()=>run(false);act.save=()=>run(true);
  if(old)out(stats(['Saved readings',old.rows.length],['Outside tolerance',old.flagged],['Level error',ui.fmt(old.miss)+' dB'],['Timing error',ui.fmt(old.drift)+' ms']));
}
function render(ui){
  ui.setEmpty=body=>{ui.body.innerHTML=body};
  ({designs,surveys,projection,radio,measurements})[ui.mode](ui);
}
const api={modes,render,review,budget,compare,scan,calibration,limits,screenPair,lenses,optics,projectionMap,radioStudy,importRF,readings,measure,audioBasis};
root.TSAVEngineeringTools=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
