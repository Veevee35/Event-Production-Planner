// Dimensioned planning views use metre coordinates from the native room snapshot.
(function(root){
'use strict';
const esc=x=>String(x??'').replace(/[<>&"']/g,c=>({'<':'&lt;','>':'&gt;','&':'&amp;','"':'&quot;',"'":'&#39;'}[c]));
const radius=d=>Math.hypot(d.width,d.depth)/2;
function objects(scene){
 return scene.devices.filter(d=>d.id&&d.category!=='Venue'&&Number.isFinite(d.x)&&Number.isFinite(d.y)).map(d=>({
   id:d.id,name:String(d.name||d.model||d.id).slice(0,200),x:d.x,y:d.y,z:d.z||0,yaw:d.yaw||0,
   width:Math.abs(d.width||0),depth:Math.abs(d.depth||0),height:Math.abs(d.height||0)
 }));
}
function geometry(o){
 const a=o.yaw*Math.PI/180,c=Math.cos(a),s=Math.sin(a),v=[];
 for(const h of [0,o.height||.08])for(const [x,y] of [[-1,-1],[-1,1],[1,1],[1,-1]]){
  const i=x*(o.depth||.08)/2,j=y*(o.width||.08)/2;
  v.push([o.x+c*i-s*j,o.y+s*i+c*j,o.z+h]);
 }
 return v;
}
function drawing(items,view='Top',section=0,target='',angle=32){
 const rad=angle*Math.PI/180;
 const project=([x,y,z])=>view==='Top'?[y,x]:view==='Side'?[x,-z]:view==='3D'?
   [y*Math.cos(rad)+x*Math.sin(rad),.48*(x*Math.cos(rad)-y*Math.sin(rad))-z*.88]:[y,-z];
 let shapes=items.map((o,i)=>({o,i,p:geometry(o)}));
 if(view==='Section')shapes=shapes.filter(({p})=>Math.min(...p.map(v=>v[0]))<=section&&Math.max(...p.map(v=>v[0]))>=section);
 let l=Infinity,r=-Infinity,t=Infinity,b=-Infinity;
 for(const s of shapes)s.p=s.p.map(v=>{const [x,y]=project(v);l=Math.min(l,x);r=Math.max(r,x);t=Math.min(t,y);b=Math.max(b,y);return [x,y]});
 if(!shapes.length)return '<p>No equipment crosses this plane.</p>';
 const scale=Math.min(830/Math.max(.5,r-l),435/Math.max(.5,b-t)),x0=490-(l+r)/2*scale,y0=245-(b+t)/2*scale;
 const xx=x=>+(x0+x*scale).toFixed(2),yy=y=>+(y0+y*scale).toFixed(2);
 let out='<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 550" class="sd-drawing" width="100%" aria-label="'+esc(view)+' drawing" role="img">'+
 '<defs><pattern id="sg" width="26" height="26" patternUnits="userSpaceOnUse"><path d="M0 26 V0 H26" stroke="#dce9f2" fill="none"/></pattern></defs><rect width="100%" height="100%" fill="url(#sg)"/>';
 const key=s=>view==='Side'?s.o.y:view==='Top'?s.o.z:s.o.x;
 for(const {p,o,i} of shapes.sort((a,b)=>key(a)-key(b))){
   const active=target===o.id;
   out+='<g data-object="'+esc(o.id)+'" cursor="pointer"><title>'+esc(o.name)+'</title>';
   const faces=view==='Top'?[[0,1,2,3]]:[[0,1,5,4],[1,2,6,5],[2,3,7,6],[3,0,4,7],[4,5,6,7]];
   for(const face of faces)out+='<polygon points="'+face.map(j=>xx(p[j][0])+','+yy(p[j][1])).join(' ')+'" stroke="'+(active?'#b33d03':'#1b516e')+'" stroke-width="'+(active?3:1.3)+'" fill="'+(active?'#ffae58':'#94c8e1')+'" fill-opacity=".54"/>';
   const center=project([o.x,o.y,o.z+o.height/2]);
   out+='<circle cx="'+xx(center[0])+'" cy="'+yy(center[1])+'" r="'+(active?12:6)+'" fill="'+(active?'#bc4a00':'#153f5d')+'"/>';
   if(active||shapes.length<=90)out+='<text x="'+xx(center[0])+'" y="'+(yy(center[1])-10)+'" text-anchor="middle" font-size="14" font-weight="bold" stroke="#fff" stroke-width="3" paint-order="stroke">'+(i+1)+'</text>';
   out+='</g>';
 }
 if(view!=='3D')out+='<path d="M'+xx(l)+' 497v16m0 -8H'+xx(r)+'m0 -8v16 M938 '+yy(t)+'h16m-8 0V'+yy(b)+'m-8 0h16" stroke="#182f46" fill="none"/><g fill="#163252" text-anchor="middle" font-size="17"><text x="490" y="532">'+(r-l).toFixed(3)+' m</text><text transform="translate(976 245) rotate(-90)">'+(b-t).toFixed(3)+' m</text></g>';
 return out+'<text x="14" y="23" font-size="15" font-weight="bold" fill="#163252">'+esc(view==='Section'?'Section at X = '+section+' m':view)+'</text></svg>';
}
function documentSet(scene,items,title,revision,author,section){
 const header='<h1>'+esc(title)+'</h1><div>'+esc(scene.name)+' &nbsp; / &nbsp; Revision '+esc(revision)+' &nbsp; / &nbsp; '+esc(author)+' &nbsp; / &nbsp; '+new Date().toISOString().slice(0,10)+'</div>';
 let html='<!doctype html><meta charset="utf-8"><title>'+esc(title)+'</title><style>body{font:13px system-ui;color:#13324b}section{break-after:page}table{border-collapse:collapse;width:100%}td,th{padding:5px;text-align:left;border-bottom:1px solid #91acbc}svg{max-height:70vh}h1{margin:0 0 5px}tr{break-inside:avoid}@page{size:A3 landscape;margin:12mm}</style>';
 for(const view of ['Top','Front','Side','Section'])html+='<section>'+header+drawing(items,view,section)+'<p>Dimensions in metres at modeled anchors. Symbolic 80 mm markers substitute for missing dimensions. Verify offsets, elevations and attachment points before building. Do not scale.</p></section>';
 html+=header+'<h2>Assembly and set-out schedule</h2><table><thead><tr><th>No.</th><th>Assembly / ID</th><th>X</th><th>Y</th><th>Z datum</th><th>Yaw</th><th>Width × depth × height (m)</th><th>Model / quantity / trim</th></tr></thead><tbody>';
 const source=new Map(scene.devices.map(o=>[o.id,o]));
 for(const [i,o] of items.entries()){
  const d=source.get(o.id)||{};
  html+='<tr><td>'+(i+1)+'</td><td>'+esc(o.name)+'<br>'+esc(o.id)+'</td>'+[o.x,o.y,o.z,o.yaw].map(v=>'<td>'+v.toFixed(3)+'</td>').join('')+
  '<td>'+[o.width,o.depth,o.height].map(v=>v?v.toFixed(3):'—').join(' × ')+'</td><td>'+esc(d.model)+' × '+esc(d.qty??1)+'<br>Trim '+esc(d.trim??d.trimHeight??'verify on site')+'</td></tr>';
 }
 return html+'</tbody></table><p>Z is the native reference point. Confirm true trim and all assembly details with the equipment documentation.</p>';
}
function field(host,user,call,bitmap){
 const stamp=host.dataset.request=crypto.randomUUID(),client=user?.role==='client';
 host.replaceChildren();host.hidden=true;
 if(!user)return;
 const error=err=>{if(host.dataset.request===stamp){host.hidden=false;host.querySelector('output')?host.querySelector('output').textContent=err.message:host.textContent=err.message}};
 return call({op:'sheet'}).then(({sheet,notes})=>{
  if(!sheet||host.dataset.request!==stamp)return;
  host.hidden=false;
  const options=xs=>xs.map(x=>'<option>'+esc(x)+'</option>').join('');
  host.innerHTML='<details class="card"><summary>'+esc(sheet.title)+' · R'+sheet.id+' · '+(client?'Design review':'As-built report')+'</summary><form>'+
  '<label>Drawing<select name="view">'+options(['Top','Front','Side','3D',...(sheet.image?['Photo']:[])])+'</select></label><label hidden>Rotate 3D<input type="range" min="0" max="360" value="32" name="angle"></label>'+
  '<div data-picture></div><small>Tap the drawing to pin a location. Choose an object to link your note.</small>'+
  '<label>Object<select name="target"><option value="@view">Entire view</option>'+sheet.objects.map((d,i)=>'<option value="'+esc(d.id)+'">'+(i+1)+' · '+esc(d.name)+'</option>').join('')+'</select></label>'+
  '<label>Action<select name="kind">'+options(client?['Comment','Approved','Revise']:['Installation','Position','Cable route','Substitution'])+'</select></label>'+
  (client?'<p>Approval applies to the selected object or view on this drawing only.</p>':'<div data-xyz hidden>'+['X','Y','Z'].map(x=>'<label>Measured '+x+' (m)<input name="'+x+'" type="number" step=".001" min="-10000" max="10000"></label>').join('')+'</div><label>Installation photo<input name="photo" type="file" accept="image/*"></label>')+
  '<label>Notes<textarea name="note" maxlength="1200"></textarea></label><button>Submit</button><output role="status"></output></form>'+
  notes.map(n=>'<p>'+esc(n.kind)+' · '+esc(n.state)+' · '+esc(n.reply)+'</p>').join('')+'</details>';
  const f=host.querySelector('form'),m=f.elements,area=f.querySelector('[data-picture]');
  let u=.5,v=.5;
  function paint(){
   m.angle.parentElement.hidden=m.view.value!=='3D';
   const photo=m.view.value==='Photo';
   area.innerHTML=(photo?'<img alt="Issued view" src="'+esc(sheet.image)+'">':drawing(sheet.objects,m.view.value,0,m.target.value,+m.angle.value))+'<span></span>';
   const pin=area.querySelector('span');pin.style.left=u*100+'%';pin.style.top=v*100+'%';
   if(!client){
    const pos=m.kind.value==='Position';
    f.querySelector('[data-xyz]').hidden=!pos;
    for(const k of ['X','Y','Z'])m[k].required=pos;
   }
  }
  area.onclick=e=>{
   const box=area.getBoundingClientRect();u=(e.clientX-box.x)/box.width;v=(e.clientY-box.y)/box.height;
   const obj=e.target.closest('[data-object]');if(obj)m.target.value=obj.dataset.object;
   paint();
  };
  m.angle.oninput=m.view.onchange=()=>{u=v=.5;paint()};m.target.onchange=m.kind.onchange=paint;paint();
  f.onsubmit=async e=>{
   e.preventDefault();const btn=f.querySelector('button');btn.disabled=true;
   try{
    const image=m.photo?.files[0]?(await bitmap(m.photo.files[0],1280)).toDataURL('image/jpeg',.74):'';
    if(host.dataset.request!==stamp)return;
    await call({op:'mark',sheet:sheet.id,view:m.view.value,angle:+m.angle.value,kind:m.kind.value,note:m.note.value,target:m.target.value,u,v,image,xyz:client?null:[+m.X.value,+m.Y.value,+m.Z.value]});
    f.querySelector('output').textContent='Submitted for review. Refresh to see replies.';m.note.value='';if(m.photo)m.photo.value='';
   }catch(err){error(err)}finally{btn.disabled=false}
  };
 }).catch(error);
}
root.TSAVSheets62={objects,drawing,documentSet,field};
if(typeof module!=='undefined')module.exports=root.TSAVSheets62;
})(globalThis);
