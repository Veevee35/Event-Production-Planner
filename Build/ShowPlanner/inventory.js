'use strict';
(()=>{
const Units=globalThis.TSAVUnits || require("./units.js");
const fields={key:'Product key',name:'Display name',category:'Department',brand:'Manufacturer',model:'Model',stockId:'Stock code',owned:'Owned',reserved:'Reserved elsewhere',service:'Out for repair',extra:'Extra required',ordered:'Cross-rent booked',massKg:'Unit weight (kg)',va:'Input VA per unit',watts:'Watts per unit',serial:'Serial numbers',assetTag:'Asset tags',barcode:'Barcode',owner:'Owner',location:'Warehouse / bin',vendor:'Supplier or subrental',connectorA:'Input connector',connectorB:'Output connector',bandwidth:'Signal / bandwidth',resolution:'Resolution / frame rate',tested:'Last tested',purchaseDate:'Purchased',price:'Purchase price',warranty:'Warranty end',rate:'Cross-rent unit rate',notes:'Notes'};
const integers=['owned','reserved','service','extra','ordered'],numbers=[...integers,'massKg','va','watts','price','rate'],dates=['tested','purchaseDate','warranty'];
function data(ctx){return ctx.state.inventory??={list:[]}}
function num(v){return Math.max(0,Number(v)||0)}
function collect(ctx,all=true){
 const merged=new Map(),records=data(ctx).list;
 const add=i=>{
 if(!i?.key)return;
 if(!merged.has(i.key)) merged.set(i.key,{...i,required:0});
 const row=merged.get(i.key);
 // A shared SKU can occur on both a measured and an estimated assembly.
 // Neither source order nor a stock count verifies a loaded case.
 if(i.estimated||i.massEstimated)row.massEstimated=true;
 row.required+=num(i.qty);
 };
 for(const d of ctx.scene.devices){
  if(d.qty===0)continue;
  const name=d.model?((d.brand&&!d.model.toLowerCase().startsWith(d.brand.toLowerCase())?d.brand+' ':'')+d.model):d.name;
  add({...d,name})
 }
 for(const run of ctx.state.cable?.runs||[]){
  const plan=run?.wallPlan;
  if(!plan)continue;
  for(const [model,qty] of [[plan.model,plan.units],[plan.extender,plan.extenders]]){
   if(model&&qty>0)add({key:'novastar:'+model,name:'NovaStar '+model,category:'Video',brand:'NovaStar',model,qty});
  }
 }
 if(all){for(const item of [...TSAVCable.requirements(ctx),...TSAVPower.requirements(ctx)])add(item)}
 const existing=all?new Set():new Set(records.filter(r=>r.generated).map(r=>r.key));
 const index=new Map(records.map(s=>[s.key,s]));
 for(const s of records)if(!merged.has(s.key)&&!existing.has(s.key))merged.set(s.key,{...(ctx.audio||[]).find(p=>p.key===s.key),key:s.key,required:0});
 return [...merged.values()].map(base=>{
  const r=index.get(base.key)||{},out={...base};
  for(const k of Object.keys(fields)) if(r[k]!==undefined&&r[k]!==''&&r[k]!==null)out[k]=r[k];
  for(const k of numbers)out[k]=num(out[k]);
  out.massKg=Math.round(out.massKg*10000)/10000;
  out.qty=base.required+out.extra;out.available=Math.max(0,out.owned-out.reserved-out.service);
  out.shortage=Math.max(0,out.qty-out.available-out.ordered);out.toRent=Math.max(0,out.qty-out.available);
  out.name=out.name||out.key;out.category=out.category||'Other';
  out.generated=!!r.generated||['Power','Cable'].includes(base.category)&&base.required>0;
  if(out.source&&!/^https?:\/\//i.test(out.source))delete out.source;
  return out;
 }).sort((a,b)=>a.category.localeCompare(b.category)||a.name.localeCompare(b.name));
}
const heading=(k,u)=>k==='massKg'&&u.imperial?'massLb':k;
function exportItems(ctx,stock=false){
 const u=Units.forScene(ctx);
 const cols=Object.keys(fields).filter(k=>!stock||!['extra','ordered'].includes(k));
 const header=stock?cols:[...cols,'required','qty','available','toRent','shortage','rentalEstimate'];
 const products=ctx.items().filter(p=>stock?p.owned||data(ctx).list.some(r=>r.key===p.key):p.qty);
 ctx.csv(stock?'Warehouse-stock.csv':'Event-pull-list.csv',[header.map(k=>heading(k,u)),...products.map(i=>header.map(k=>k==='massKg'?u.to(i.massKg,'mass',8):k==='rentalEstimate'?(i.rate?Math.round(i.rate*i.toRent*100)/100:''):i[k]??''))])
}
function parse(s){
 const rows=[];let cell='',row=[],quote=false;
 s=s.replace(/^\uFEFF/,'').replace(/\r\n?/g,'\n');
 for(let i=0;i<s.length;i++){
  if(s[i]==='"'){if(quote&&s[i+1]==='"'){cell+='"';i++}else quote=!quote}
  else if(!quote&&(s[i]===','||s[i]==='\n')){row.push(cell);cell='';if(s[i]==='\n'){rows.push(row);row=[]}}
  else cell+=s[i]
 }
 if(quote)throw Error('Unclosed quote.');
 if(row.length||cell)rows.push([...row,cell]);
 return rows.filter(r=>r.some(c=>c.trim()));
}
function importRows(ctx,text,{allowUncounted=false}={}){
 const [header,...rows]=parse(text);if(!rows.length||rows.length>5000)throw Error('Provide 1–5,000 product rows.');
 const norm=x=>String(x??'').normalize('NFC').toLowerCase().replace(/[^\p{L}\p{N}]/gu,'');
 const aliases={quantity:'owned',qty:'owned',stock:'owned',manufacturer:'brand',description:'name',weightkg:'massKg',sku:'stockId',assetid:'assetTag',powerwatts:'watts',weight:'massKg'};
 const pounds=header.map(c=>/^(?:unit)?(?:mass|weight)(?:lbs?|pounds?)$/.test(norm(c)));
 // The event pull CSV has both owned stock and the quantity for the show.
 // Accept quantity aliases only when no explicit Owned column exists.
 const hasOwned=header.some(c=>norm(c)==='owned');
 const keys=header.map((c,j)=>{
  const name=norm(c);
  if(hasOwned&&aliases[name]==='owned')return;
  return pounds[j]?'massKg':Object.keys(fields).find(k=>norm(k)===name||norm(fields[k])===name)||aliases[name];
 });
 if(keys.filter(k=>k==='massKg').length>1)throw Error('Choose one mass column, massKg or massLb.');
 for(const key of ['key','stockId','owned','service','reserved']){
  if(keys.filter(k=>k===key).length>1)throw Error('Use one '+fields[key]+' column.');
 }
 if(!keys.includes('owned')||!keys.some(k=>['name','model','key','stockId'].includes(k)))throw Error('Use name or key plus owned. Download the template for column names.');
 const existing=ctx.items(),changes=new Map(),ownedColumn=keys.indexOf('owned');
 const byKey=new Map(existing.map(i=>[i.key,i])),saved=new Map(data(ctx).list.map(i=>[i.key,i]));
 function groupBy(field,normalize=x=>x){
  const groups=new Map();
  for(const product of existing){
   const value=normalize(product[field]);
   if(!value)continue;
   if(!groups.has(value))groups.set(value,[]);
   groups.get(value).push(product);
  }
  return groups;
 }
 const codes=groupBy('stockId'),names=groupBy('name',norm),models=groupBy('model',norm);
 for(const [n,cells] of rows.entries()){
  if(cells.length>keys.length)throw Error('Row '+(n+2)+' has more columns than the header. Quote fields containing commas.');
  const record={};
  keys.forEach((k,j)=>{
   if(!k||['extra','ordered'].includes(k)||!Object.hasOwn(fields,k))return;
   const v=cells[j]?.trim();if(!v)return;
   if(numbers.includes(k)&&(!Number.isFinite(+v)||+v<0||+v>1e7||integers.includes(k)&&!Number.isInteger(+v)))throw Error('Row '+(n+2)+' has invalid '+k);
   record[k]=pounds[j]?+v*.45359237:numbers.includes(k)?+v:v.slice(0,2000);
  });
  if(record.owned===undefined&&(!allowUncounted||ownedColumn>=cells.length))throw Error('Row '+(n+2)+' needs a quantity.');
  if(!record.name&&!record.model&&!record.key&&!record.stockId)throw Error('Row '+(n+2)+' needs a key or name.');
  // Prefer explicit identifiers. A shared display name must never cause one
  // stock code to take over another product's reservations.
  let match=[];
  if(record.key){
   if(byKey.has(record.key))match=[byKey.get(record.key)];
  }else{
   match=codes.get(record.stockId)||[];
   if(!match.length){
    const sameName=names.get(norm(record.name))||[],brand=norm(record.brand);
    const sameModel=(models.get(norm(record.model))||[]).filter(i=>!brand||brand===norm(i.brand));
    match=[...new Set([...sameName,...sameModel])].filter(i=>!record.stockId||!i.stockId);
   }
  }
  if(match.length>1)throw Error('Multiple matches for row '+(n+2)+'. Use a product key.');
  const prior=match[0],key=prior?.key||record.key||'stock:'+norm(record.stockId||record.name||record.model);
  if(!prior&&!record.key&&(key==='stock:'||byKey.has(key)||saved.has(key)))throw Error('Use a unique product key for row '+(n+2)+'.');
  if(changes.has(key))throw Error('Use one row per product. Duplicate at row '+(n+2)+'.');
  const next={...saved.get(key),...record,key,name:record.name||prior?.name||record.model||record.stockId||key,generated:prior?.generated||/^(?:cable\||power\||distro:)/.test(key)};
  changes.set(key,next);
 }
 const result=[...changes.values()];
 for(const [n,next] of result.entries()){
  if(next.owned!=null&&num(next.reserved)+num(next.service)>next.owned)
   throw Error('Row '+(n+2)+' ('+next.name+'): outside holds and repair counts exceed owned.');
 }
 return result;
}
function render(el,ctx){
 const {esc:e}=ctx,u=Units.forScene(ctx);
 const caption=k=>k==='massKg'?'Unit weight ('+u.suffix('mass')+')':fields[k];
 let filter='',mode='all';
 function store(record){const inv=data(ctx);inv.list=inv.list.filter(r=>r.key!==record.key);inv.list.push(record);ctx.save()}
 function edit(it){
  const dialog=document.createElement('dialog');
  const old=data(ctx).list.find(x=>x.key===it.key);
  const ui=k=>'<label class="field">'+caption(k)+'<input name="'+k+'" type="'+(numbers.includes(k)?'number':dates.includes(k)?'date':'text')+'" value="'+e(k==='massKg'?u.to(it[k],'mass',7):it[k]??'')+'" '+(numbers.includes(k)?'min="0" max="10000000" step="'+(integers.includes(k)?1:'any')+'"':'maxlength="2000"')+(k==='name'?' required':'')+'></label>';
  const group=ks=>'<div class="grid3">'+ks.split(' ').map(ui).join('')+'</div>';
  dialog.innerHTML='<form><small class="eyebrow">INVENTORY &nbsp; / &nbsp; '+(it.key?e(it.category):'NEW PRODUCT')+'</small><h2 class="wrap">'+e(it.name||'Add equipment')+'</h2><p class="muted">Room and plan require '+(it.required||0)+'. Enter extra quantities for spares and gear without a model.</p>'+
   group('name category stockId brand model vendor')+'<hr>'+group('owned reserved service extra ordered rate')+'<hr>'+(it.panelWatts?'<p class="muted">The room supplies per-wall ratings, including '+e(it.panelWatts)+' W per cabinet on the first matching wall. Set inventory watts to 0 to use each wall rating. Review individual cabinets in Power.</p>':'')+group('massKg watts va')+
   '<p class="muted">Unit ratings are for one device. Use the intended operating voltage in Power. Blank or zero ratings stay unverified.</p>'+
   '<details><summary>Assets, connectors and maintenance</summary>'+group('serial assetTag barcode owner location connectorA connectorB bandwidth resolution tested purchaseDate price warranty')+'</details><label class="field space">Notes<textarea name="notes" maxlength="2000">'+e(it.notes||'')+'</textarea></label>'+
   '<footer class="row">'+(old?'<button type="button" class="danger" data-remove>'+(it.required?'Clear overrides':'Delete product')+'</button>':'')+'<button type="button" class="push" data-cancel>Cancel</button><button class="primary">Save product</button></footer></form>';
  document.body.append(dialog);dialog.onclose=()=>dialog.remove();
  dialog.querySelector('[data-cancel]').onclick=()=>dialog.close();
  const del=dialog.querySelector('[data-remove]');if(del)del.onclick=()=>{if(confirm('Remove this inventory entry? Scene items will still appear.')){data(ctx).list=data(ctx).list.filter(r=>r.key!==it.key);dialog.close();ctx.save();update()}};
  const form=dialog.querySelector('form');form.onsubmit=evt=>{
   evt.preventDefault();const rec={key:it.key||'manual:'+ctx.uid(),generated:it.generated||false};
   for(const [k,v] of new FormData(form))rec[k]=numbers.includes(k)?num(v):v.trim();
   rec.massKg=rec.massKg===u.to(it.massKg,'mass',7)?it.massKg:u.from(rec.massKg,'mass');
   if(!rec.name||rec.reserved+rec.service>rec.owned){ctx.toast('Enter a product name and check reserved + repair against owned.');return}
   // Keep computed labels tied to the room when only stock was edited.
   if(it.required && !old?.name && rec.name===it.name)delete rec.name;
   if(it.required && !old?.model && rec.model===it.model)delete rec.model;
   store(rec);dialog.close();mode='all';filter='';el.querySelector('#findStock').value='';el.querySelector('#visibility').value=mode;update()
  };dialog.showModal()
 }

 el.innerHTML='<div class="spread"><h1>Equipment & inventory</h1><div class="row"><button id="audioStore">Audio catalog</button><button id="references">Rating sources</button><button id="stockExport">Export stock</button><button id="stockImport">Import stock</button><button id="pullCSV">Pull list CSV</button><button id="newStock" class="primary">+ Product</button></div></div><p class="muted">Select a product to record stock, spares, serial numbers and ratings. Export stock once and import it into your next event. Scene quantities follow the open room.</p>'+
 '<div id="stockTotals" class="metrics"></div><div class="card"><div class="row"><input type="search" id="findStock" placeholder="Find model, asset or serial…" aria-label="Search stock"><select id="visibility"><option value="all">All equipment</option><option value="needed">Show requirements</option><option value="short">To cross-rent</option><option value="owned">Warehouse</option></select><button class="small push" id="sampleCSV">Blank CSV template</button></div>'+
 '<div class="scroll space"><table><thead><tr><th>Product / department</th><th>Required</th><th>Owned</th><th>Available</th><th>Booked in</th><th>Still needed</th><th>Unit mass</th><th></th></tr></thead><tbody id="lines"></tbody></table></div></div>';
 const q=k=>el.querySelector('#'+k);
 q('audioStore').onclick=()=>{
   const dialog=document.createElement('dialog'),models=ctx.audio||[];
   dialog.style.width='min(1030px,96vw)';
   dialog.innerHTML='<div class="spread"><h2>Audio catalog · '+models.length+'</h2><button data-close>Close</button></div><p class="muted">Dimensions are cabinet envelopes. Weigh the packed case separately. Use Audio in the room to place a model.</p><div class="row"><input type="search" placeholder="Brand, model or type…" aria-label="Filter audio models"><button data-csv class="push">Catalog CSV</button></div><div class="scroll space" style="max-height:55vh"><table><thead><tr><th>Product</th><th>Type</th><th>W × H × D '+u.suffix('detail')+'</th><th>Unit mass</th><th>In stock</th><th></th></tr></thead><tbody></tbody></table></div>';
   document.body.append(dialog);dialog.onclose=()=>dialog.remove();dialog.querySelector('[data-close]').onclick=()=>dialog.close();
   const current=ctx.items(),find=dialog.querySelector('input'),table=dialog.querySelector('tbody');
   function list(){
    const words=find.value.trim().toLowerCase().split(/\s+/);
    const rows=models.filter(d=>words.every(w=>(d.name+' '+d.kind).toLowerCase().includes(w)));
    table.innerHTML=rows.map((d,n)=>{
     const entry=current.find(i=>i.key===d.key);
     return '<tr><td><strong>'+e(d.name)+'</strong><small>'+(d.remoteDC?'Remote DC':d.powered?'Powered':'Passive')+(d.estimated?' · Estimated':'')+' · '+(/^https:\/\//.test(d.source)?'<a href="'+e(d.source)+'" target="_blank" rel="noopener">Reference</a>':'')+'</small></td><td>'+e(d.kind)+'</td><td>'+[d.widthMm,d.heightMm,d.depthMm].map(v=>e(u.to(v,'detail',2))).join(' × ')+'</td><td>'+u.fmt(d.massKg,'mass',3)+'</td><td>'+(entry?.owned||0)+'</td><td><button data-i="'+n+'" class="small">Edit stock</button></td></tr>'
    }).join('')||'<tr><td colspan="6">No matching products</td></tr>';
    table.querySelectorAll('button').forEach(b=>b.onclick=()=>{const d=rows[b.dataset.i];dialog.close();edit(current.find(i=>i.key===d.key)||{...d,massKg:+d.massKg.toFixed(3),extra:0})});
   }
   dialog.querySelector('[data-csv]').onclick=()=>{const keys=['key','name','kind','widthMm','heightMm','depthMm','massKg','powered','remoteDC','estimated','source'];ctx.csv('Audio-catalog.csv',[keys.map(k=>heading(k,u).replace(/Mm$/,u.imperial?'In':'Mm')),...models.map(d=>keys.map(k=>k==='massKg'?u.to(d[k],'mass'):k.endsWith('Mm')?u.to(d[k],'detail'):d[k]))])};
   find.oninput=list;list();dialog.showModal();find.focus();
 };
 q('references').onclick=()=>{ctx.engineeringMode='notes';ctx.go('engineering')};
 q('newStock').onclick=()=>edit({category:'Other',extra:1});
 q('pullCSV').onclick=()=>exportItems(ctx);q('stockExport').onclick=()=>exportItems(ctx,true);
 q('sampleCSV').onclick=()=>ctx.csv('Stock-template.csv',[Object.keys(fields).filter(k=>!['extra','ordered'].includes(k)).map(k=>heading(k,u))]);
 q('stockImport').onclick=async()=>{
  try{const f=await ctx.pick('csv');if(!f)return;if(f.size>3500000)throw Error('Limit uploads to 3.5 MB.');
   const changes=importRows(ctx,await f.text());
   if(!confirm('Merge '+changes.length+' products by key, stock code, name or model? Stock values for matching products will be replaced.'))return;
   const map=new Map(data(ctx).list.map(r=>[r.key,r]));for(const s of changes)map.set(s.key,s);
   data(ctx).list=[...map.values()];ctx.save();update();ctx.toast('Imported '+changes.length+' products')
  }catch(err){alert(err.message)}
 };
 q('findStock').oninput=evt=>{filter=evt.target.value.toLowerCase().trim();update()};q('visibility').onchange=evt=>{mode=evt.target.value;update()};
 function update(){
 const all=ctx.items(), need=all.filter(r=>r.qty), open=need.filter(i=>i.shortage);
 const sum=k=>need.reduce((s,i)=>s+(i[k]||0),0);
 const money=need.reduce((s,i)=>s+i.rate*i.toRent,0);
 q('stockTotals').innerHTML=[['Products',need.length,'On the pull list'],['Units required',sum('qty'),'Including spares'],['Cross-rent open',sum('shortage'),open.length+' product lines'],['Rental estimate','$'+money.toLocaleString('en-US',{maximumFractionDigits:2}),need.filter(i=>i.toRent&&!i.rate).length+' unpriced lines']].map(([title,n,sub])=>'<div class="card"><small>'+title+'</small><strong>'+n+'</strong><small>'+sub+'</small></div>').join('');
 const rows=all.filter(r=>(mode==='all'||mode==='needed'&&r.qty||mode==='owned'&&r.owned||mode==='short'&&r.shortage)&&Object.keys(fields).some(k=>String(r[k]??'').toLowerCase().includes(filter)));
 q('lines').innerHTML=rows.map((r,n)=>'<tr><td class="wrap"><strong>'+e(r.name)+'</strong><small>'+e([r.category,r.stockId,r.location].filter(Boolean).join(' · '))+'</small></td><td>'+r.qty+(r.extra?'<small>incl. '+r.extra+' extra</small>':'')+'</td><td>'+r.owned+'</td><td>'+r.available+'</td><td>'+r.ordered+'</td><td><span class="pill '+(r.shortage?'warn':'ok')+'">'+(r.shortage||'Covered')+'</span></td><td>'+(r.massKg?u.fmt(r.massKg,'mass',3)+'<small>'+e(globalThis.TSAVEngineering?.evidence(ctx,r.key,'massKg',r.massKg)||'Unclassified')+'</small>':'—')+'</td><td><button class="small" data-edit="'+n+'">Edit</button></td></tr>').join('')||'<tr><td colspan="8">No matching products. Add an item, import a stock CSV or build an event.</td></tr>';
 q('lines').querySelectorAll('[data-edit]').forEach(b=>b.onclick=()=>edit(rows[b.dataset.edit]))
 }
 update()
}
const api={collect,render,importRows,exportItems,parse};
if(typeof module!=='undefined')module.exports=api;
if(typeof window!=='undefined')window.TSAVInventory=api;
})();
