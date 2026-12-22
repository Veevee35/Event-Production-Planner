'use strict';
(()=>{
const Units=globalThis.TSAVUnits || require("./units.js");
const kind=k=>k.startsWith('share:')?'share':k==='density'?'density':['jump','tail'].includes(k)?'length':'mass';
const joints=d=>Array.isArray(d.jointAnglesDeg)?d.jointAnglesDeg.map(x=>+x):Array(Math.max(0,d.qty-1)).fill(+d.splay||0);
function schedule(ctx){
 const u=Units.forScene(ctx);
 const rows=[['Location','Deployment','Model','Units','Boxes kg','Hardware kg','Cable m','Cable kg','Estimated kg','Estimated lb','Limit kg','Missing data','Motors','Bracket pick','Yaw (deg)','Tilt (deg)','Adjacent cabinet splays (deg)'],
   ...loads(ctx).map(r=>[r.d.name,r.d.flown?'Flown':r.d.sideways?'Ground, 90 deg':'Ground',r.d.brand+' '+r.d.model,r.d.qty,r.cabinet,r.c.hardware??'',r.meters,r.cable,r.total,+(r.total*2.204623).toFixed(2),r.limit||'',r.missing.join(', '),r.d.motors??'',r.d.pickPoint||'',r.d.yaw??'',r.d.tilt??r.d.tiltDeg??'',joints(r.d).join(' / ')])];
 return u.columns(rows,{4:'mass',5:'mass',6:'length',7:'mass',8:'mass',10:'mass'},[9]);
}
const value=(v,d=0)=>v==null||v===''?d:Math.max(0,Number(v)||0);
function cfg(ctx,d){return ctx.state.pa?.find(c=>c.id===d.id)||{}}
function loads(ctx){
 const all=ctx.baseItems(),routes=TSAVCable.paths(ctx);
 return ctx.scene.devices.filter(d=>d.speaker).map(d=>{
  const c=cfg(ctx,d), mass=value(all.find(i=>i.key===d.key)?.massKg), cabinet=mass*d.qty;
  const attached=routes.filter(p=>p.fromId===d.id||p.toId===d.id);
  const density=value(c.density,.16), jumps=value(c.jump,Math.max(0,d.qty-1)),loose=value(c.tail,attached.length?0:Math.max(0,d.z)+1);
  const hardware=value(c.hardware), limit=value(c.limit);
  let cable=(jumps+loose)*density,meters=jumps+loose,estimated=false;const parts=[];
  for(const p of attached){
   const share=value(c.shares?.[p.id],100)/100;
   for(const wire of p.cables){
    const length=wire.qty*p.requiredM*share, load=length*(wire.kgPerM||density);
    meters+=length;cable+=load;
    if(!wire.kgPerM)estimated=true;
    parts.push({name:p.name,media:wire.media,qty:wire.qty,length,load});
   }
  }
  const total=cabinet+hardware+cable;
  const missing=[];if(!mass)missing.push('cabinet mass');
  if(c.hardware==null||c.hardware==='')missing.push(d.flown?'bumper / rigging mass':'support mass');
  if(!density&&meters>0)missing.push('cable mass');
  if(!attached.length&&c.tail==null)missing.push('actual cable length');
  return {d,c,mass,cabinet,cable,hardware,limit,total,missing,parts,attached,estimated,meters,density,jumps,loose};
 });
}
function issues(ctx){
 const result=[];
 for(const r of loads(ctx)){
  if(r.limit&&r.total>r.limit)result.push({level:'error',message:r.d.name+' exceeds its entered limit by '+Units.forScene(ctx).fmt(r.total-r.limit,'mass')});
  if(r.missing.length)result.push({level:'warn',message:r.d.name+' needs '+r.missing.join(', ')});
  if(r.d.flown&&!r.limit)result.push({level:'warn',message:r.d.name+' has no comparison limit.'});
 }
 return result
}
function render(el,ctx){
 const {esc:e}=ctx,u=Units.forScene(ctx);
 const kg=n=>u.fmt(n,'mass'),lengthOf=n=>u.fmt(n,'length');
 const note=d=>{
   const values=joints(d);
   if(!values.length && d.tilt==null)return '';
   const mount=d.motors?e(d.motors)+(d.motors===1?' motor':' motors')+(d.pickPoint?' &middot; Pick '+e(d.pickPoint):'')+'<br>':d.sideways?'Rotated 90&deg;<br>':'';
   return '<p class="muted">'+mount+'Yaw '+e(d.yaw??0)+'&deg; &middot; Tilt '+e(d.tilt??d.tiltDeg??0)+'&deg;'+(values.length?' &middot; Splay, top to bottom<br>'+values.map((a,i)=>(i+1)+'&ndash;'+(i+2)+' '+e(a)+'&deg;').join(' &middot; '):'')+'</p>';
 };
 function paint(){
  const rows=loads(ctx);
  el.innerHTML='<div class="spread"><h1>PA loads</h1><button id="paExport">Load schedule CSV</button></div><p class="muted">Review each hang or ground stack separately. Set the bumper and hardware mass, then adjust the share of each route supported by this group.</p>'+
   '<div class="card"><strong>Planning estimates only</strong><p>Equipment mass excludes hardware unless supplied with the selected model. Enter only additional mass. Compare to a limit supplied for this exact assembly. Calculations exclude dynamic forces, load sharing between picks, bridle angles, floor pressure and stability. Confirm the design with a qualified rigger and the manufacturer’s tools.</p>'+
   '<small>When no route is attached, the initial tail uses reference height plus '+lengthOf(1)+'. Jumpers start at '+lengthOf(1)+' per gap. The editable example of '+u.fmt(.16,'density',4)+' is based on <a target="_blank" rel="noopener" href="https://www.canare.com/speakercable">Canare 4S11</a>. Replace it with the actual cable data. Routed runs use required length with slack, before stock rounding. <a href="https://docs.meyersound.com/pdf/900-lfc_oi_c.pdf" target="_blank" rel="noopener">Meyer</a> · <a href="https://www.l-acoustics.com/documentation/LOUDSPEAKERS/KS28/EN/Owner%27s%20Manual/KS28_OM_EN.pdf" target="_blank" rel="noopener">L-Acoustics</a></small></div>'+
   '<div class="grid2 space" id="paRows"></div>';
  const body=el.querySelector('#paRows');
  if(!rows.length)body.innerHTML='<p>Use Audio in Event Production Planner to place a speaker or choose a PA in Advanced Start. Generic stacks have no cabinet schedule.</p>';
  for(const r of rows){
   const {d,c}=r;
   const x=document.createElement('div');x.className='card';
   const field=(label,k,v,max=100000)=>'<label class="field">'+label+'<input type="number" min="0" max="'+u.to(max,kind(k))+'" step="any" data-k="'+e(k)+'" value="'+u.to(v,kind(k),7)+'" placeholder="Unknown"></label>';
   const label=r.limit&&r.total>r.limit?'Over limit':r.missing.length?'Partial weight':r.limit?'Estimated':'Limit unknown';
   x.innerHTML='<div class="spread"><span class="eyebrow">'+(d.flown?'FLOWN':'GROUND STACK')+'</span><span class="pill '+(label==='Over limit'?'bad':'warn')+'">'+label+'</span></div>'+
     '<h2 class="wrap">'+e(d.name)+'</h2><p>'+d.qty+' × '+e(d.brand)+' '+e(d.model)+' · '+(r.mass?kg(r.mass):'Unknown mass')+' each '+(d.estimated?'(estimate)':'')+'</p>'+
     note(d)+'<div class="grid2">'+field('Additional hardware ('+u.suffix('mass')+')','hardware',c.hardware)+field('Comparison limit ('+u.suffix('mass')+')','limit',c.limit)+field('Jumpers total ('+u.suffix('length')+')','jump',r.jumps)+field('Extra cable tail ('+u.suffix('length')+')','tail',r.loose)+field('Default cable '+u.suffix('density'),'density',r.density)+'</div>'+
     (r.attached.length?'<h3 class="space">Route share on this support</h3>'+r.attached.map(p=>field(e(p.name)+' · '+lengthOf(p.requiredM)+' each (%)','share:'+p.id,c.shares?.[p.id]??100,100)).join('')+'<small>Defaults to 100% per endpoint. Adjust shared runs to avoid counting the same length twice.</small>':'<p class="warn">No linked path. Enter cable length or add a route.</p>')+
     '<table><tbody><tr><td>Boxes</td><td>'+kg(r.cabinet)+'</td></tr><tr><td>Hardware</td><td>'+(c.hardware==null||c.hardware===''?'Unknown':kg(r.hardware))+'</td></tr><tr><td>Cables · '+lengthOf(r.meters)+'</td><td>'+kg(r.cable)+'</td></tr><tr><td><strong>Estimated total</strong></td><td><strong>'+kg(r.total)+'</strong></td></tr></tbody></table>'+
     (r.limit?'<p class="'+(r.total>r.limit?'bad':'muted')+'">'+kg(Math.abs(r.total-r.limit))+(r.total>r.limit?' over':' below')+' entered limit based on current values.</p>':'')+
     (r.missing.length?'<p class="warn">Verify '+e(r.missing.join(', '))+'.</p>':'')+
     '<div class="row"><button class="primary">Update load</button><button data-route>Plan cables</button>'+(d.cabinets?.length?'<button data-check-aim>Check aim</button>':'')+(d.source&&/^https?:/.test(d.source)?'<a href="'+e(d.source)+'" rel="noopener" target="_blank">Model source</a>':'')+'</div>';
   const checkAim=x.querySelector('[data-check-aim]');
   if(checkAim)checkAim.onclick=()=>{ctx.coverageFocus=d.id;ctx.go('coverage')};
   x.querySelector('[data-route]').onclick=()=>ctx.go('cable');
   function record(){
    const inputs=[...x.querySelectorAll('input')];if(!inputs.every(i=>i.reportValidity()))return false;
    const next={...c,id:d.id,shares:{...c.shares}};
    for(const i of inputs){
     if(!i.dataset.changed)continue;
     const k=i.dataset.k;
     if(k.startsWith('share:'))next.shares[k.slice(6)]=i.value;
     else next[k]=u.from(i.value,kind(k));
    }
    ctx.state.pa=[...(ctx.state.pa||[]).filter(v=>v.id!==d.id),next];ctx.save();return true
   }
   x.querySelectorAll('input').forEach(i=>i.oninput=()=>{i.dataset.changed='1';if(i.validity.valid&&record())x.querySelector('.pill').textContent='Update load to recalculate'});
   x.querySelector('button.primary').onclick=()=>{if(record()){paint();ctx.toast('Load updated')}};
   body.append(x)
  }
  el.querySelector('#paExport').onclick=()=>ctx.csv('PA-loads.csv',schedule(ctx));
 }
 paint();
}
const api={loads,issues,render,schedule};if(typeof window!=='undefined')window.TSAVPA=api;if(typeof module!=='undefined')module.exports=api;
})();
