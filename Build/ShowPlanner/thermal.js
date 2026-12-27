// Cable-end tape and line tests. Each QR identifies a booking and a physical
// route revision, so a re-patch cannot inherit a previous test result.
(function(root){
'use strict';
const QR=root.TSAVCrewQR||require('./crew-qr.js');
const Units=root.TSAVUnits||require('./units.js');
const e=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const endpoint=(r,k)=>[r[k],r[k+'Port']].filter(Boolean).join(' / ');
const defaultProfile={width:18,length:76,margin:1,copies:1};
function profile(p={}){
  const value={...defaultProfile,...p};
  const {width,length,margin,copies}=value;
  if(![width,length,margin,copies].every(Number.isFinite)||width<12||width>110||length<40||length>300||
    margin<0||margin>10||width-2*margin<10||length-2*margin<40||!Number.isInteger(copies)||copies<1||copies>20)
    throw Error('Use 12–110 mm tape, 40–300 mm cuts, 0–10 mm margins and 1–20 copies. Allow at least 40 × 10 mm after margins.');
  if(value.measured!=null){
    if(!Number.isFinite(value.measured)||value.measured<80||value.measured>120)
      throw Error('Measure the 100 mm reference at actual size. Check printer scaling for readings outside 80–120 mm.');
    if(cut(value)<40||cut(value)>300)throw Error('The corrected page falls outside the 40–300 mm cut range.');
  }
  return value;
}
// Only correct the feed axis. Tape width and label layout stay in physical units.
function cut(p){return +(p.length*100/(p.measured??100)).toFixed(4)}
function code(show,r){
  // Two independent 32-bit check values fit the short version 1 case printer.
  const value=JSON.stringify([show.id,show.identity,r.id,r.fingerprint,endpoint(r,'from'),endpoint(r,'to'),r.media,r.signal,r.channel,r.packed]);
  let a=0x811c9dc5,b=0x1505;
  for(let i=0;i<value.length;i++){
    const c=value.charCodeAt(i);
    a=Math.imul(a^c,16777619);b=(Math.imul(b,33)^c)>>>0;
  }
  return [a,b].map(n=>(n>>>0).toString(36).toUpperCase().padStart(7,'0')).join('');
}
function rows(show){
  const checks=new Map((show.fleet?.checks||[]).map(c=>[c.code,c]));
  return [...(show.production?.cables||show.production?.runs||[]),...(show.fleet?.lines||[])].map(r=>{
    const key=code(show,r),check=checks.get(key);
    return {id:r.id,from:endpoint(r,'from'),to:endpoint(r,'to'),signal:r.signal||r.media||'',media:r.media||'',
      department:r.department||'General',caseId:r.caseId||'',route:r.route||'',flag:r.flag||'',packed:r.packed,
      status:check?.status||'Pending',notes:check?.notes||'',initials:check?.initials||'',at:check?.at||'',
      end:check?.end||'',code:key,qrA:key+'-A',qrB:key+'-B'};
  });
}
function resolve(list,input){
  const s=String(input).trim().toUpperCase(),found=list.filter(r=>r.qrA===s||r.qrB===s||r.id.toUpperCase()===s);
  if(found.length!==1)throw Error('Unknown or ambiguous code. Check the booking and use the latest label.');
  const line=found[0];
  return {line,end:line.qrA===s?'A':line.qrB===s?'B':''};
}
function recordBatch(show,updates){
  // Index one revision once, even when thousands of checks come back from a
  // phone. Apply the entire batch only after every line has been validated.
  const index=new Map(),seen=new Set();
  for(const line of rows(show)){
    for(const key of [line.id.toUpperCase(),line.qrA,line.qrB])index.set(key,index.has(key)?null:line);
  }
  const result=updates.map(item=>{
    const key=String(item.input).trim().toUpperCase(),line=index.get(key);
    if(!line||seen.has(line.code))throw Error('Check for unknown, ambiguous or repeated cables.');
    seen.add(line.code);
    const {status,at=new Date().toISOString()}=item;
    const initials=String(item.initials||'').trim(),notes=String(item.notes||'').trim();
    if(!initials||initials.length>24)throw Error('Enter technician initials or a short name.');
    if(!['Pass','Fault','Pending'].includes(status))throw Error('Choose a test result.');
    if(notes.length>400)throw Error('Use 400 characters or fewer.');
    return {code:line.code,id:line.id,status,initials,notes,at,end:line.qrA===key?'A':line.qrB===key?'B':''};
  });
  const fleet=show.fleet??={};
  fleet.checks=(fleet.checks||[]).filter(c=>!seen.has(c.code)).concat(result);
  return result;
}
function record(show,input,status,initials,notes,at){
  return recordBatch(show,[{input,status,initials,notes,at}])[0];
}
function validate(show){
  const f=show.fleet||{};
  profile(f.printer);
  for(const key of ['checks','lines'])if(f[key]!=null&&!Array.isArray(f[key]))throw Error('Invalid cable records.');
  const ids=new Set(),checks=new Set();
  for(const line of [...(show.production?.cables||show.production?.runs||[]),...(f.lines||[])]){
    if(!line||typeof line.id!=='string'||!line.id||ids.has(line.id.toUpperCase()))throw Error('Missing or duplicate cable ID.');
    ids.add(line.id.toUpperCase());
  }
  for(const c of f.checks||[]){
    if(!c||!/^[A-Z0-9]{14}$/.test(c.code)||!['Pending','Pass','Fault'].includes(c.status)||
       typeof c.initials!=='string'||typeof c.notes!=='string'||typeof c.at!=='string'||checks.has(c.code))
      throw Error('Invalid cable test.');
    checks.add(c.code);
  }
}
function label(show,line,side,p){
  const u=Units.forScene({scene:{imperial:show.production?.imperial!==false}});
  const w=p.length-2*p.margin,h=p.width-2*p.margin,qr=Math.min(h,w*.34,26);
  const t=Math.min(h/4.4,(w-qr-2)/10,7),x=qr+1,available=w-x;
  const here=side==='A'?line.from:line.to,there=side==='A'?line.to:line.from;
  const row=(text,y,size,weight=500)=>{
    const fit=String(text).length*size*.57>available?' textLength="'+available+'" lengthAdjust="spacingAndGlyphs"':'';
    return '<text x="'+x+'" y="'+y+'" font-family="Arial,sans-serif" font-weight="'+weight+'" font-size="'+size+'"'+fit+'>'+e(text)+'</text>';
  };
  const sub=[line.signal,line.packed>0?u.fmt(line.packed,'length'):'',line.caseId].filter(Boolean).join('  ');
  const image=QR.svg(line['qr'+side]).replace('<svg ','<svg width="'+qr+'" height="'+qr+'" y="'+((h-qr)/2)+'" ');
  return '<svg class="fl-label" xmlns="http://www.w3.org/2000/svg" width="'+cut(p)+'mm" height="'+p.width+'mm" preserveAspectRatio="none" viewBox="0 0 '+p.length+' '+p.width+'">'+
    '<rect height="100%" width="100%" fill="white"/><g fill="black" transform="translate('+p.margin+' '+p.margin+')">'+image+
    row(line.id+'  /  '+side+'    '+sub,h*.25,t*1.12,800)+row(here||'Unpatched',h*.51,t,700)+
    row((side==='A'?'To  ':'From  ')+(there||'Unpatched'),h*.74,t*.87)+row(show.name,h*.965,t*.8)+'</g></svg>';
}
function print(show,list,p){
  p=profile(p);
  if(!list.length)throw Error('Select cables to print.');
  if(list.length*p.copies>500)throw Error('Print at most 500 pairs in one batch. Reduce copies or narrow the filter.');
  return '<title>Cable ends</title><style>@page{size:'+cut(p)+'mm '+p.width+'mm;margin:0}html,body{padding:0;margin:0}'+
    '.fl-label{display:block;break-inside:avoid;break-after:page}.fl-label:last-child{break-after:auto}'+
    '@media screen{body{background:#dae0e7;padding:12px}.fl-label{margin-bottom:8px}}</style>'+
    list.map(r=>(label(show,r,'A',p)+label(show,r,'B',p)).repeat(p.copies)).join('');
}
function report(list){
  return [['Cable','Dept','A','B','Signal','Case','QR end A','QR end B','Test','Scanned end','Initials','UTC','Notes','Review'],
    ...list.map(r=>[r.id,r.department,r.from,r.to,r.signal,r.caseId,r.qrA,r.qrB,r.status,r.end,r.initials,r.at,r.notes,r.flag])];
}
function issues(show){
  const data=rows(show),bad=data.filter(r=>r.status==='Fault').length,pending=data.filter(r=>r.status==='Pending').length;
  return [bad&&bad+' cable faults need repair and retest.',pending&&pending+' cables still need a line check.'].filter(Boolean);
}
function render(ctx,work,kit){
  const {show}=ctx,{button,field,select,dialog,mutate}=kit;
  const list=rows(show),ui=ctx.ui.lines??={};
  const p=profile(show.fleet?.printer);
  const departments=[...new Set(list.map(r=>r.department))].sort();
  if(!departments.includes(ui.dep))ui.dep='';
  const count=s=>list.filter(r=>r.status===s).length;
  const pane=work.querySelector('.fl');
  pane.innerHTML=`<div class="fl-head"><div><h2>Cable labels &amp; line checks</h2>
    <p>Scan either end with a keyboard scanner, or type the cable ID. Re-patched runs need a fresh test.</p></div>
    <div class="row">${button('line','Add cable')}${button('csv','Checks CSV')}</div></div>
    <form class="fl-scan fl-card"><strong>Line check</strong>
      <input type="text" name="scan" aria-label="Scan or type cable ID" placeholder="Scan end A or B, or enter an ID" autocomplete="off" required>
      <button class="primary">Open test</button>
      <span class="fl-pass">${count('Pass')} passed</span><span class="fl-warn">${count('Fault')} faults</span>
      <span>${count('Pending')} pending</span><output role="alert"></output></form>
    <div class="fl-grid"><section class="fl-card"><h3>Patch list</h3>
      <div class="fl-filters"><input name="search" aria-label="Search cables" placeholder="ID, endpoint, signal or case" value="${e(ui.q)}">
        ${select('dep','Department',[['','All departments'],...departments.map(d=>[d,d])],ui.dep)}
        ${select('status','Result',[['','All tests'],['Pending','Pending'],['Fault','Fault'],['Pass','Pass']],ui.status)}</div>
      <div class="fl-scroll"><table><thead><tr><th>ID</th><th>End A / End B</th><th>Test</th><th></th></tr></thead><tbody></tbody></table></div>
      <div class="fl-head">${button('prev','Previous')}<span data-range></span>${button('next','Next')}</div></section>
      <section class="fl-card fl-profile"><h3>Thermal printer</h3>
      <p>Each cut is one end. Choose custom paper matching the cut length and tape width. Print at 100% with margins and headers off.</p>
      <form class="fl-paper">
        ${select('preset','Tape preset',[['','Custom'],['12','12 mm × 60 mm'],['18','18 mm × 76 mm'],['24','24 mm × 90 mm'],['25.4','1 × 3 inches'],['50.8','2 × 4 inches']],'')}
        <div class="fl-pair">${field('width','Tape width · mm',p.width,'number','required step="any" min="12" max="110"')}${field('length','Cut length · mm',p.length,'number','required step="any" min="40" max="300"')}
        ${field('margin','Edge inset · mm',p.margin,'number','required step="any" min="0" max="10"')}${field('copies','Copies per pair',p.copies,'number','required min="1" max="20"')}</div>
        <div data-preview></div><output role="alert"></output><div class="row"><button>Save settings</button></div>
      </form><div class="row">${button('print','Export pairs','primary')}${button('single','One pair')}</div>
      <p data-batch></p></section></div>`;
  const scan=pane.querySelector('.fl-scan'),paper=pane.querySelector('.fl-paper');
  if(root.TSAVFieldTools){
    const bar=document.createElement('div');bar.className='row';
    bar.innerHTML=button('calibrate','Printer calibration')+'<small>'+e(p.device?p.device+' · Feed ×'+(100/(p.measured??100)).toFixed(4):'Standard feed')+'</small>';
    paper.before(bar);
  }
  const $=sel=>pane.querySelector(sel);
  let batch=[],filtered=[],chosen;
  function settings(){
    const v=paper.elements,width=+v.width.value,length=+v.namedItem('length').value,margin=+v.margin.value;
    const same=width===p.width&&length===p.length&&margin===p.margin;
    return profile({...(same?p:{}),width,length,margin,copies:+v.copies.value});
  }
  function preview(){
    const out=paper.querySelector('output');
    try{
      const config=settings();
      out.textContent=p.device&&!config.device?'Tape size or margins changed. This uses standard feed until you select a matching calibration.':'';
      $('[data-preview]').innerHTML=chosen?label(show,chosen,'A',config)+label(show,chosen,'B',config):'<p>No cable selected</p>';
      $('[data-batch]').textContent=batch.length?'Export pairs prints these '+batch.length+' visible rows ('+batch.length*2*config.copies+' cuts). One pair uses the highlighted row.':'';
    }catch(err){out.textContent=err.message;$('[data-preview]').replaceChildren()}
  }
  function draw(){
    filtered=list.filter(r=>(!ui.dep||ui.dep===r.department)&&(!ui.status||ui.status===r.status)&&
      [r.id,r.from,r.to,r.signal,r.caseId,r.route].join(' ').toLowerCase().includes((ui.q||'').trim().toLowerCase()));
    const size=100;
    ui.offset=Math.max(0,Math.min(ui.offset||0,Math.floor((filtered.length-1)/size)*size));
    batch=filtered.slice(ui.offset,ui.offset+size);chosen=batch.find(r=>r.id===ui.chosen)||batch[0];
    const local=new Set((show.fleet?.lines||[]).map(x=>x.id));
    $('tbody').innerHTML=batch.map((r,i)=>`<tr class="${r===chosen?'fl-active':''}">
      <td><button type="button" class="small" data-fl="choose" data-i="${i}">${e(r.id)}</button><small>${e([r.department,r.signal,r.caseId].filter(Boolean).join(' · '))}</small></td>
      <td>${e(r.from)}<small>${e(r.to)}</small>${r.flag?'<small class="fl-warn">'+e(r.flag)+'</small>':''}</td>
      <td><strong class="${r.status==='Fault'?'fl-warn':r.status==='Pass'?'fl-pass':''}">${r.status}</strong>
        <small>${e([r.initials,r.notes].filter(Boolean).join(' · '))}</small></td>
      <td><button type="button" class="small" data-fl="test" data-i="${i}">Test</button>
       <button type="button" class="small" data-fl="trace" data-i="${i}">Trace</button>
       ${local.has(r.id)?'<button type="button" class="small" data-fl="edit" data-i="'+i+'">Edit</button>':''}</td></tr>`).join('')||
       '<tr><td colspan="4">'+(list.length?'No matches.':'Add a cable or refresh a linked design to import its physical runs.')+'</td></tr>';
    $('[data-range]').textContent=filtered.length?(ui.offset+1)+'–'+(ui.offset+batch.length)+' of '+filtered.length:'0 cables';
    $('[data-fl=next]').disabled=ui.offset+size>=filtered.length;$('[data-fl=prev]').disabled=ui.offset===0;
    $('[data-fl=print]').disabled=$('[data-fl=single]').disabled=!batch.length;
    $('[data-fl=csv]').disabled=!filtered.length;
    preview();
  }
  function edit(rec){
    const old=show.fleet?.lines?.find(x=>x.id===rec?.id);
    const suggested='AUX-'+String(show.fleet?.nextLine||1).padStart(3,'0');
    dialog(old?'Edit cable':'Add cable',`<div class="fl-pair">
      ${field('id','Cable ID',old?.id||suggested,'text','required maxlength="24" '+(old?'readonly':''))}
      ${field('department','Department',old?.department||'Video','text','required maxlength="60"')}
      ${field('from','End A',old?.from,'text','required maxlength="100"')}${field('to','End B',old?.to,'text','required maxlength="100"')}
      ${field('signal','Signal / type',old?.signal,'text','required maxlength="80"')}${field('caseId','Case ID',old?.caseId,'text','maxlength="36"')}</div>
      ${old?'<p>Changing the patch resets this line to Pending. Print new labels after a change.</p><label><input type="checkbox" name="remove"> Remove this cable and its checks</label>':''}`,
    'Save cable',v=>{
      const id=v.id.trim().toUpperCase();
      if(!/^[A-Z0-9][A-Z0-9_.-]{0,23}$/.test(id)||(!old&&list.some(x=>[x.id.toUpperCase(),x.qrA,x.qrB].includes(id))))throw Error('Use a unique ID with letters, digits, hyphens, periods or underscores.');
      if(!v.from.trim()||!v.to.trim()||!v.signal.trim()||!v.department.trim())throw Error('Enter both ends, department and signal.');
      mutate(f=>{
        f.lines=(f.lines||[]).filter(x=>x!==old);
        if(v.remove){f.checks=(f.checks||[]).filter(x=>x.id!==id);return}
        f.lines.push({id,from:v.from.trim(),to:v.to.trim(),signal:v.signal.trim(),department:v.department.trim(),caseId:v.caseId.trim(),fingerprint:old?.fingerprint||ctx.uid()});
        if(!old)f.nextLine=(f.nextLine||1)+1;
        Object.assign(ui,{q:'',dep:'',status:'',chosen:id,offset:Math.floor((list.length-(old?1:0))/100)*100});
      },v.remove?'Cable removed.':'Cable saved.');
    });
  }
  function test(input){
    const {line:r,end}=resolve(list,input);
    ui.chosen=r.id;
    const form=dialog('Test '+r.id+(end?' · End '+end:''),`<p>${e(r.from)} → ${e(r.to)}</p><p>${e(r.signal)} ${e(r.flag)}</p>
      ${r.at?'<p>Last check · '+e(r.status)+' · '+e(r.initials)+' · '+e(new Date(r.at).toLocaleString())+'</p>':''}
      <div class="fl-pair">${field('initials','Technician',ui.initials||'','text','required maxlength="24"')}
      ${select('status','Result',[['','Choose result'],['Pass','Pass'],['Fault','Fault'],['Pending','Reset to pending']],'')}</div>
      ${field('notes','Notes / replacement',r.notes,'text','maxlength="400"')}`,'Save test',v=>{
        record(show,input,v.status,v.initials,v.notes);
        ui.initials=v.initials;ui.resume=true;
        ctx.save('Test saved for '+r.id+'.');
      });
    form.elements.status.required=true;
  }
  scan.onsubmit=ev=>{ev.preventDefault();try{test(scan.elements.scan.value)}catch(err){scan.querySelector('output').textContent=err.message}};
  if(ui.resume){ui.resume=false;scan.elements.scan.focus({preventScroll:true})}
  paper.onsubmit=ev=>{ev.preventDefault();try{const config=settings();mutate(f=>f.printer=config,'Printer settings saved.')}catch(err){paper.querySelector('output').textContent=err.message}};
  paper.oninput=ev=>{
    const el=paper.elements;
    if(ev.target===el.preset&&el.preset.value){
      const w=+el.preset.value;
      el.width.value=w;el.namedItem('length').value=({12:60,18:76,24:90,25.4:76.2,50.8:101.6})[w];el.margin.value=1;
    }else el.preset.value='';
    preview();
  };
  pane.querySelector('.fl-filters').oninput=ev=>{
    const input=ev.target;ui[input.name==='search'?'q':input.name]=input.value;ui.offset=0;draw();
  };
  pane.onclick=ev=>{
    const b=ev.target.closest('[data-fl]');if(!b)return;
    const a=b.dataset.fl,i=+b.dataset.i;
    if(a==='calibrate')ctx.go('printers');
    if(a==='line'||a==='edit')edit(batch[i]);
    if(a==='test')test(batch[i].id);
    if(a==='trace')ctx.trace(batch[i].id);
    if(a==='choose'){ui.chosen=batch[i].id;draw()}
    if(a==='csv')ctx.csv('Line-checks.csv',report(filtered));
    if(a==='prev'||a==='next'){ui.offset+=(a==='prev'?-100:100);draw()}
    if(a==='print'||a==='single')try{
      const html=print(show,a==='print'?batch:[chosen],settings());
      ctx.download('Thermal-labels.html',new Blob([html],{type:'text/html'}));
    }catch(err){paper.querySelector('output').textContent=err.message}
  };
  draw();
}
const api={profile,cut,rows,resolve,record,recordBatch,validate,label,print,report,render,issues};
root.TSAVThermal=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);
