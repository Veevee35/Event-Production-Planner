// Interactive comparisons. Never write until both snapshots have been rechecked.
(function(root){
'use strict';
const label=v=>v===undefined?'(removed)':JSON.stringify(v,null,1);
function plan(team,base,mine,latest){
 const fields=[];
 const resolve=(a,b,c,path)=>{fields.push({path,original:a,local:b,shared:c});return c};
 team.merge(base,mine,latest,'operations',resolve);
 return {fields,apply(values){
  let next=0;
  return team.merge(base,mine,latest,'operations',(a,b,c)=>{
   const key=values['v'+next++];
   if(!['local','shared'].includes(key))throw Error('Choose a side for each field.');
   return key==='local'?b:c;
  });
 }};
}
function propertyTable(fields,e){
 return fields.map(({path,local,shared},i)=>'<fieldset class="compare64"><legend>'+e(path)+'</legend>'+
 [['local','This desk',local],['shared','Shared',shared]].map(([key,name,value])=>
  '<label><input type="radio" name="v'+i+'" value="'+key+'" required>'+name+'<pre>'+e(label(value))+'</pre></label>').join('')+'</fieldset>').join('');
}
function design(mine,shared){
 if(mine.id!==shared.id||mine.family!==shared.family||mine.kind!==shared.kind)throw Error('Choose one complete version for different object types.');
 const fields=[];
 const add=(path,local,other,put)=>{
  if(label(local)!==label(other))fields.push({path,local,shared:other,put});
 };
 for(const k of ['name','visible'])add(k,mine[k],shared[k],(out,v)=>out[k]=v);
 for(const [name,start,end] of [['Position',0,3],['Rotation',3,7],['Scale',7,10]])
  add(name,mine.pose.slice(start,end),shared.pose.slice(start,end),(out,v)=>out.pose.splice(start,end-start,...v));
 const state=s=>{try{const j=JSON.parse(s);return j&&typeof j==='object'&&!Array.isArray(j)?j:null}catch{return null}};
 const a=state(mine.state),b=state(shared.state);
 if(a&&b){
  for(const k of new Set([...Object.keys(a),...Object.keys(b)])){
   if(['__proto__','constructor','prototype'].includes(k))throw Error('Unsupported property.');
   add(k,a[k],b[k],(out,v)=>{if(v===undefined)delete out.settings[k];else out.settings[k]=v});
  }
 }else add('Equipment settings',mine.state,shared.state,(out,v)=>out.state=v);
 return {fields,apply(values){
  const out=structuredClone(mine);
  if(a&&b)out.settings=structuredClone(a);
  fields.forEach((f,i)=>{
   const key=values['v'+i];
   if(!['local','shared'].includes(key))throw Error('Select a value for every difference.');
   f.put(out,f[key]);
  });
  if(out.settings){out.state=JSON.stringify(out.settings);delete out.settings}
  return out;
 }};
}
async function review(ctx,base,pending,submit){
 const team=root.TSAVTeam,session=ctx.session;
 const next=await team.job(ctx.call,{action:'load',id:session.id});
 const p=plan(team,base,pending,next.db);
 if(!p.fields.length)throw Error('There are no longer competing values. Choose Retry.');
 const form=ctx.openDialog('Resolve shared changes','<p>Choose which value to keep. Unrelated edits merge automatically. Review whole records carefully before selecting one side.</p>'+propertyTable(p.fields,ctx.esc),
 'Save reviewed changes',async values=>submit(next,p.apply(values),session));
 form.querySelector('input')?.focus();
}
const api={review,design,propertyTable,plan};
if(typeof module!=='undefined')module.exports=api;
root.TSAVRecovery64=api;
})(globalThis);
