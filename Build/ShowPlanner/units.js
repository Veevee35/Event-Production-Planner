/* Display and report conversion only. Room coordinates, rig stations and
 * cable lengths use m, box dimensions use cm, and masses use kg in storage.
 * Native scene preferences are never saved as part of a show. */
(function (global) {
'use strict';
const FT=.3048, LB=.45359237;
const definitions={
  length:['m','ft',FT], size:['cm','in',2.54], detail:['mm','in',25.4],
  mass:['kg','lb',LB], density:['kg/m','lb/ft',LB/FT], share:['%','%',1]
};
function forScene(ctx,fallback=false){
  const active=typeof ctx?.scene?.imperial==='boolean';
  const imperial=active?ctx.scene.imperial:fallback;
  const suffix=kind=>definitions[kind][imperial?1:0];
  const scale=kind=>imperial?definitions[kind][2]:1;
  const empty=v=>v==null||v===''||!Number.isFinite(+v);
  const to=(v,kind,digits=6)=>empty(v)?'':Number((+v/scale(kind)).toFixed(digits));
  const from=(v,kind)=>empty(v)?'':+v*scale(kind);
  const fmt=(v,kind,digits=2)=>empty(v)?'Unknown':to(v,kind,digits)+' '+suffix(kind);
  // Older integrations call the raw exporters with no scene preference.
  // Keep their schema intact. Crew reports in the application contain only
  // the chosen system, including coordinates and weight-per-length columns.
  function columns(rows,map,omit=[]){
    if(!active)return rows;
    return rows.map((row,i)=>row.map((v,col)=>{
      const kind=map[col];
      if(!kind)return v;
      if(i)return to(v,kind,6);
      const [si]=definitions[kind];
      return v.endsWith('('+si+')')?v.slice(0,-si.length-1)+suffix(kind)+')':
        v.endsWith(' '+si)?v.slice(0,-si.length)+suffix(kind):v;
    }).filter((_,col)=>!omit.includes(col)));
  }
  return {active,imperial,suffix,scale,to,from,fmt,columns};
}
const api={forScene};
if(typeof module!=='undefined')module.exports=api;
else global.TSAVUnits=api;
})(globalThis);
