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
// Arithmetic always uses the value in the displayed units. No identifiers,
// property access, functions or other JavaScript syntax are part of the grammar.
function calculate(source,current){
  if(typeof source!=='string'||source.length>256)return null;
  let text=source.trim().replaceAll('×','*').replaceAll('÷','/').replaceAll('−','-');
  const prefix=text.match(/^([+*/-]=|[+*/=])/u)?.[0]||'';
  text=text.slice(prefix.length);
  let at=0;
  function peek(){
    while(/\s/.test(text[at]||''))at++;
    return text[at];
  }
  function factor(depth){
    if(depth>24)return NaN;
    const sign=peek();
    if(sign==='+'||sign==='-')at++;
    let n;
    if(peek()==='('){
      at++;
      n=sum(depth+1);
      if(peek()!==')')return NaN;
      at++;
    }else{
      const match=text.slice(at).match(/^(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?/);
      if(!match)return NaN;
      at+=match[0].length;
      n=Number(match[0]);
      if(!Number.isFinite(n))return NaN;
    }
    return sign==='-'?-n:n;
  }
  function product(depth){
    let n=factor(depth);
    while(peek()==='*'||peek()==='/'){
      const op=text[at++],v=factor(depth);
      n=op==='*'?n*v:n/v;
      if(!Number.isFinite(n))return NaN;
    }
    return n;
  }
  function sum(depth){
    let n=product(depth);
    while(peek()==='+'||peek()==='-'){
      const op=text[at++],v=product(depth);
      n=op==='+'?n+v:n-v;
      if(!Number.isFinite(n))return NaN;
    }
    return n;
  }
  let value=sum(0);
  if(at!==text.length||!Number.isFinite(value))return null;
  if(prefix&&prefix!=='='){
    if(current==null||current===''||!Number.isFinite(+current))return null;
    const n=+current;
    switch(prefix[0]){
      case '+': value=n+value;break;
      case '-': value=n-value;break;
      case '*': value=n*value;break;
      case '/': value=n/value;break;
    }
  }
  // Suppress machine epsilon in e.g. 0.1 + 0.2 and stepped count fields.
  const rounded=Number(value.toPrecision(15));
  return Number.isFinite(rounded)?rounded:null;
}
// Keep number controls (including their steppers) until an operator starts
// typing. Buffer the whole expression so a prefix such as "20" in "20/0"
// never enters a live cable edit, sends an autosave, or changes a preview.
function enableMath(doc,notify){
  const edits=new WeakMap();
  function hint({target}){
    if(target.matches?.('input[type=number]:enabled')&&!target.title)
      target.title='Try (12 + 4) / 2 or adjust the current value with +=, -=, *= or /=. Enter applies. Esc cancels.';
  }
  doc.addEventListener('pointerover',hint);
  doc.addEventListener('focusin',hint);
  function start(field){
    if(!field.matches?.('input[type=number]')||field.disabled||field.readOnly)return;
    const value=field.value, selection=doc.getSelection();
    const selected=field===doc.activeElement?selection?.toString()||'':'';
    const direction=selection?.direction;
    let index=selected?value.indexOf(selected):value.length;
    // Number controls don't expose selectionStart. Blink can select the
    // prefix to the left of the caret before changing the editor type.
    if(field===doc.activeElement&&selection?.modify&&selected.length<value.length){
      if(selected)selection.modify('move','backward','character');
      selection.modify('extend','backward','lineboundary');
      const prefix=selection.toString();
      if(value.startsWith(prefix+selected))index=prefix.length;
    }
    const width=field.getBoundingClientRect().width;
    edits.set(field,{value,width:field.style.width});
    field.style.width=width+'px';
    field.type='text';
    if(index<0)index=value.length;
    field.setSelectionRange(index,index+selected.length,direction);
  }
  function commit(field,cancel=false){
    const edit=edits.get(field);
    if(!edit)return true;
    edits.delete(field);
    const text=field.value.trim();
    const unchanged=cancel||text===edit.value;
    const result=unchanged?edit.value:text===''?'':calculate(text,edit.value);
    field.style.width=edit.width;
    field.value='';
    field.type='number';
    field.value=result==null?'':result;
    if(unchanged)return true;
    // Let the original browser control enforce the department's constraints.
    // Coverage may have a previous custom error cleared by its next input.
    const v=field.validity;
    if(result==null||v.valueMissing||v.rangeOverflow||v.rangeUnderflow||v.stepMismatch||v.badInput){
      const warning=result==null?'Check the calculation and avoid dividing by zero.':field.validationMessage;
      field.value=edit.value;
      notify(warning+' Previous value kept.',field);
      return false;
    }
    if(field.value!==edit.value){
      field.dispatchEvent(new Event('input',{bubbles:true}));
      field.dispatchEvent(new Event('change',{bubbles:true}));
    }
    return true;
  }
  doc.addEventListener('keydown',e=>{
    if(e.isComposing||e.ctrlKey||e.metaKey||e.altKey)return;
    const field=e.target;
    if(e.key.length===1||['Backspace','Delete','ArrowLeft','ArrowRight','Home','End'].includes(e.key))start(field);
    if(!edits.has(field))return;
    if(e.key==='Escape'){
      e.preventDefault();e.stopPropagation();commit(field,true);field.select();
    }else if(['Enter','ArrowUp','ArrowDown'].includes(e.key)){
      if(!commit(field))e.preventDefault();
    }
  },true);
  for(const name of ['paste','cut','drop'])doc.addEventListener(name,e=>start(e.target),true);
  doc.addEventListener('beforeinput',e=>{
    if(e.inputType==='insertText'||e.inputType==='insertCompositionText')start(e.target);
  },true);
  doc.addEventListener('input',e=>{if(edits.has(e.target))e.stopImmediatePropagation()},true);
  doc.addEventListener('change',e=>{
    if(!edits.has(e.target))return;
    e.stopImmediatePropagation();
    commit(e.target);
  },true);
  doc.addEventListener('blur',e=>commit(e.target),true);
}
const api={forScene,calculate,enableMath};
if(typeof module!=='undefined')module.exports=api;
else global.TSAVUnits=api;
})(globalThis);
