'use strict';
(()=>{
const inventory=globalThis.TSAVInventory||require('./inventory.js');
const count=n=>Number.isSafeInteger(n)&&n>0?n:0;
const ownedDraw=line=>Math.max(0,count(line?.qty)-count(line?.ordered));
// Only confirmed lines go to the picking, seal and checkout workflows.
const demandOf=line=>line?.tentative?0:ownedDraw(line);
const available=product=>Number.isSafeInteger(product.owned)&&product.owned>=0
  ?Math.max(0,product.owned-count(product.service)-count(product.reserved)-count(product.quarantined)):null;
const validStamp=s=>typeof s==='string'&&/^\d{4}-\d\d-\d\dT\d\d:\d\d$/.test(s)&&
  Number.isFinite(Date.parse(s+'Z'))&&new Date(s+'Z').toISOString().slice(0,16)===s;
const scheduled=show=>Boolean(show&&validStamp(show.start)&&validStamp(show.end)&&show.start<show.end);
const compare=(a,b)=>a<b?-1:a>b?1:0;
function warehouseTime(db,instant=new Date()){
  const parts=Object.fromEntries(new Intl.DateTimeFormat('en-US',{timeZone:db.warehouseZone||undefined,
    year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',hourCycle:'h23'})
    .formatToParts(instant).map(p=>[p.type,p.value]));
  return parts.year+'-'+parts.month+'-'+parts.day+'T'+parts.hour+':'+parts.minute;
}
// A managed order is separate from the linked design and manually booked
// rentals. Project its quantity at read time so refreshing a room cannot
// duplicate the order or convert a linked quantity into a manual override.
function rentalCounts(show){
  const result=new Map();
  for(const order of show?.rentals||[]){
    const due=order.status==='returned'?order.returnedAt:order.due;
    if(!['confirmed','out','returned'].includes(order.status)||!scheduled(show)||
       order.pickup>show.start||!due||due<show.end)continue;
    result.set(order.key,(result.get(order.key)||0)+order.qty);
  }
  return result;
}
function linesFor(show){
  const rentals=rentalCounts(show);
  const holds=new Map((show?.logistics?.holds||[]).filter(h=>h.status!=='Confirmed').map(h=>[h.key,h]));
  return new Map((show?.items||[]).map(i=>{
    const line=rentals.has(i.key)?{...i,ordered:count(i.ordered)+rentals.get(i.key),rented:rentals.get(i.key)}:i;
    return [i.key,holds.has(i.key)?{...line,tentative:holds.get(i.key)}:line];
  }));
}
function assetTotals(db){
  const totals=new Map();
  for(const unit of db.assets||[]){
    let row=totals.get(unit.key);
    if(!row)totals.set(unit.key,row={tagged:0,quarantined:0,checkedOut:0});
    row.tagged++;
    if(unit.condition!=='ready')row.quarantined++;
    if(unit.showId)row.checkedOut++;
  }
  return totals;
}

// Sweep actual checkouts and returns for each product. Charges to other shows
// are the peak concurrent draw inside this show's window, never the sum of
// every reservation touching it. All stamps use the desk's local wall clock.
function analyze(db,selected,now){
  const totals=assetTotals(db),lines=linesFor(selected);
  const products=new Map(db.stock.map(p=>[p.key,totals.has(p.key)?{...p,...totals.get(p.key)}:p])),edges=new Map(),issues=[],peak=new Map();
  const scans=new Map();
  for(const unit of db.assets||[])if(unit.showId){
    if(!scans.has(unit.showId))scans.set(unit.showId,new Map());
    const out=scans.get(unit.showId);
    out.set(unit.key,(out.get(unit.key)||0)+1);
  }
  if(scans.size&&!now)now=warehouseTime(db);
  for(const show of db.shows){
    const scheduledNow=scheduled(show);
    const active=show===selected?lines:linesFor(show),out=scans.get(show.id);
    function reserve(key,units,start,end){
      if(!units||start>=end)return;
      if(!edges.has(key))edges.set(key,[]);
      edges.get(key).push({time:start,id:show.id,delta:units},{time:end,id:show.id,delta:-units});
    }
    for(const item of active.values()){
      const {key}=item;
      if(!products.has(key))products.set(key,{key,name:item.name||key,category:item.category||'Other',owned:null});
      const h=item.tentative;
      if(h&&!now)now=warehouseTime(db);
      if(scheduledNow&&(!h||h.status==='Held'&&h.expires>now))reserve(key,ownedDraw(item),show.start,show.end);
    }
    // Scans fulfill the scheduled pull. Only reserve physical units outside
    // that window, or the excess if the design was reduced after checkout.
    for(const [key,held] of out||[]){
      if(!scheduledNow||show.end<=now)reserve(key,held,now,'9999-12-31T23:59');
      else{
        reserve(key,held,now,show.start);
        reserve(key,Math.max(0,held-demandOf(active.get(key))),show.start>now?show.start:now,show.end);
      }
    }
  }
  const hasWindow=scheduled(selected);
  for(const [key,events] of edges){
    const product=products.get(key),capacity=available(product),active=new Map();
    events.sort((a,b)=>compare(a.time,b.time));
    let demand=0;
    for(let i=0;i<events.length;){
      const start=events[i].time;
      // Process all simultaneous changes before testing [start,end).
      while(i<events.length&&events[i].time===start){
        const {id,delta}=events[i++],next=(active.get(id)||0)+delta;
        if(next)active.set(id,next);else active.delete(id);
        demand+=delta;
      }
      const end=events[i]?.time;
      if(!end||!demand)continue;
      if(hasWindow&&start<selected.end&&end>selected.start){
        const others=demand-(active.get(selected.id)||0);
        if(others>(peak.get(key)?.qty||0))peak.set(key,{
          qty:others,at:start>selected.start?start:selected.start,ids:[...active.keys()].filter(id=>id!==selected.id)
        });
      }
      if(capacity===null||demand>capacity)issues.push({
        key,name:product.name||key,start,end,available:capacity,demand,
        shortage:capacity===null?null:demand-capacity,ids:[...active.keys()],units:[...active.values()]
      });
    }
  }
  issues.sort((a,b)=>compare(a.start,b.start)||compare(a.name,b.name));
  return {issues,peak,products,lines};
}
const conflicts=db=>analyze(db).issues;

// Only this show's confirmed rentals reduce its draw. Surplus rental units
// never become part of the common pool.
function balance(product,line,other){
  const capacity=available(product),need=demandOf(line);
  if(capacity===null)return {free:null,missing:need?null:0};
  const free=Math.max(0,capacity-other);
  return {free,missing:Math.max(0,need-free)};
}
function setReservation(show,key,qty,ordered){
  let item=show.items.find(line=>line.key===key);
  // A request belongs to its current pull. A cleared manual line and a
  // linked zero-quantity override both end that request. Do not carry an
  // expired or released request onto a later addition of the same SKU.
  if((!qty||!item?.qty)&&show.logistics?.holds?.some(h=>h.key===key))
    show.logistics.holds=show.logistics.holds.filter(h=>h.key!==key);
  if(!item){
    if(!qty&&!ordered)return;
    item={key};show.items.push(item);
  }
  if(qty===count(item.qty)&&ordered===count(item.ordered))return;
  // A refresh gives manually added extras a zero-valued source. Clearing an
  // extra must not block a future design from requesting that product.
  if(!qty&&!ordered&&!(show.project&&(count(item.sourceQty)||count(item.sourceOrdered)))){
    show.items.splice(show.items.indexOf(item),1);
  }else Object.assign(item,{qty,ordered,manual:true});
}
function followSource(item){
  item.qty=count(item.sourceQty);
  item.ordered=count(item.sourceOrdered);
  delete item.manual;
}
const stockFields=['key','name','category','owned','service','reserved','stockId','location','vendor'];
function readStock(db,text){
  const rows=inventory.importRows({state:{inventory:{list:db.stock}},items:()=>db.stock},text,{allowUncounted:true});
  const totals=assetTotals(db);
  // Discard planner-only columns. Do not let an upload modify a show's pull.
  return rows.map(r=>{
    if((totals.get(r.key)?.tagged||0)>(r.owned??Infinity))throw Error('Owned cannot be below the number of asset tags for '+r.name+'.');
    if(r.owned!=null&&count(r.reserved)+count(r.service)>r.owned)throw Error('Check outside holds and repair counts for '+r.name+'.');
    return Object.fromEntries(stockFields.map(k=>[k,r[k]??(k==='owned'?null:['reserved','service'].includes(k)?0:'')]));
  });
}
function mergeStock(db,rows){
  const stock=new Map(db.stock.map(p=>[p.key,p]));
  for(const r of rows)stock.set(r.key,{...stock.get(r.key),...r});
  db.stock=[...stock.values()];
}

const views=new WeakMap();
const dateLabel=new Intl.DateTimeFormat('en-US',{month:'short',day:'numeric',year:'numeric',timeZone:'UTC'});
// Use UTC only to format local date components without a DST conversion.
const day=s=>dateLabel.format(new Date(s.slice(0,10)+'T00:00Z'));
const stamp=s=>day(s)+' '+s.slice(11,16);
const range=(a,b)=>stamp(a)+' – '+(a.slice(0,10)===b.slice(0,10)?b.slice(11,16):stamp(b));
function render(ctx,root){
  const {db,show,esc:e}=ctx;
  const {issues,products,peak,lines}=analyze(db,show),shows=new Map(db.shows.map(s=>[s.id,s]));
  const dated=scheduled(show);
  const pulls=[...lines.values()].filter(i=>i.qty||i.ordered);
  const unplanned=db.shows.filter(s=>!scheduled(s)&&s.items.some(i=>demandOf(i)));
  const affected=new Set(issues.filter(i=>i.ids.includes(show?.id)).map(i=>i.key));
  const all=[...products.values()].sort((a,b)=>compare(a.category,b.category)||compare(a.name,b.name));
  let view=views.get(db);
  if(!view||view.show!==show?.id){
    view={show:show?.id,mode:pulls.length?'pull':'warehouse',query:'',filter:'all',page:0};
    views.set(db,view);
  }
  const quantity=product=>peak.get(product.key)?.qty||0;
  const label=id=>shows.get(id)?.name||'Show';
  const flag=(type,text)=>'<span class="pill '+type+'">'+text+'</span>';
  const productName=p=>'<strong>'+e(p.name||p.key)+'</strong><small>'+e([p.category,p.stockId,p.location].filter(Boolean).join(' · ')||p.key)+'</small>';
  const stockNote=p=>[count(p.service)?p.service+' in repair':'',count(p.reserved)?p.reserved+' held outside':'',
    p.quarantined?p.quarantined+' tagged unavailable':'',p.checkedOut?p.checkedOut+' checked out':''].filter(Boolean).join(' · ');
  const button=(key,title,style='')=>'<button type="button" class="'+style+'" data-bk="'+key+'">'+title+'</button>';
  const q=key=>root.querySelector('[data-bk="'+key+'"]');
  const stockCount=all.filter(p=>available(p)===null).length;
  const net=pulls.reduce((n,i)=>n+demandOf(i),0);
  const conflictsCount=new Set(issues.filter(i=>i.shortage!==null).map(i=>i.key)).size;
  const unknownCount=new Set(issues.filter(i=>i.shortage===null).map(i=>i.key)).size;
  const notices=[];
  if(show&&!dated)notices.push('Set the prep and return dates to reserve equipment. This show is excluded from overlap checks.');
  if(unplanned.some(s=>s.id!==show?.id))notices.push('Other undated pulls excluded — '+e(unplanned.filter(s=>s.id!==show?.id).map(s=>s.name).join(', '))+'.');
  if(show&&dated&&affected.size)notices.push(affected.size+' product'+(affected.size===1?' needs':'s need')+' attention on this show. Check quantities, book cross-rent or adjust dates.');
  root.innerHTML='<section class="bk-panel">'+
    '<div class="spread"><div class="bk-heading"><h2>'+e(show?.name||'Shared warehouse')+'</h2><div class="muted">'+
    (show?(dated?'Reserved &nbsp; '+e(range(show.start,show.end)):'Dates pending'):'Choose New show or Link saved show to reserve equipment.')+
    '</div></div><div class="row">'+(show?button('dates',dated?'Edit dates':'Set dates')+button('pullCSV','Pull list CSV'):'')+
    (ctx.go?button('assets','Asset tags')+(show?button('rentals','Cross-rentals'):''):'')+button('new','+ Product','primary')+'</div></div>'+
    (notices.length?'<div class="bk-notice">'+notices.join('<br>')+'</div>':'')+
    '<div class="bk-tabs">'+(show?button('pull','This show <strong>'+net+'</strong><small>Warehouse units · '+pulls.length+' lines</small>'):'')+
    button('warehouse','Warehouse <strong>'+all.length+'</strong><small>Products · '+stockCount+' uncounted</small>')+
    button('issues','All conflicts <strong class="'+(conflictsCount||unknownCount?'warn':'')+'">'+(conflictsCount+unknownCount)+'</strong><small>'+conflictsCount+' short · '+unknownCount+' unknown</small>')+'</div>'+
    '<div class="bk-list"><div class="row"><input data-bk="search" type="search" aria-label="Search inventory" value="'+e(view.query)+'" placeholder="Search products, keys or bins">'+
    '<select data-bk="filter" aria-label="Filter conflicts"><option value="all">All issues</option>'+
    (show?'<option value="selected">This show</option>':'')+
    '<option value="short">Confirmed shortages</option><option value="unknown">Unknown counts</option></select>'+
    '<span class="push"></span>'+button('import','Import stock')+button('export','Stock CSV')+'</div>'+
    '<div class="bk-help muted" data-bk="help"></div><div data-bk="table"></div></div></section>';
  if(show){
    q('dates').onclick=()=>ctx.editShow(show.id);
    q('pullCSV').onclick=()=>{
      if(!pulls.length)return ctx.toast('Add equipment to this show first.');
      const rows=pulls.map(item=>{
        const p=products.get(item.key),{free,missing}=balance(p,item,quantity(p));
        return [show.name,show.start,show.end,p.key,p.name,p.category,p.location,item.qty,item.ordered,demandOf(item),
          dated?quantity(p):'',dated?free??'Unknown':'Undated',dated?missing??'Unknown':'Undated',p.vendor];
      });
      ctx.csv('Show-pull.csv',[['Show','Checkout','Return','Key','Product','Department','Bin','Required','Cross-rent','Warehouse draw','Peak other shows','Free for show','Additional needed','Vendor'],...rows]);
    };
  }
  if(q('assets'))q('assets').onclick=()=>ctx.go('assets');
  if(q('rentals'))q('rentals').onclick=()=>ctx.go('rentals');
  q('new').onclick=()=>edit();
  q('import').onclick=async()=>{
    try{
      const source=q('import');
      const file=await ctx.pick('csv');
      if(!file)return;
      if(file.size>3500000)throw Error('Use a CSV smaller than 3.5 MB.');
      const rows=readStock(db,await file.text());
      if(!source.isConnected||source!==q('import'))return;
      const changed=rows.filter(p=>products.has(p.key)).length;
      const {dialog,form}=modal('<h2>Merge warehouse stock?</h2><p>'+changed+' existing products and '+(rows.length-changed)+' new products. Stock changes affect every show. Pull quantities stay unchanged.</p>'+
        '<p>Blank Owned cells keep existing counts and leave new products uncounted. Enter 0 to record no stock.</p>'+
        '<div class="scroll"><table><thead><tr><th>Product</th><th>Owned before</th><th>After</th><th>Usable</th></tr></thead><tbody>'+
        rows.map(p=>'<tr><td>'+productName(p)+'</td><td>'+e(products.get(p.key)?.owned??'-')+'</td><td>'+(p.owned??'Unknown')+'</td><td>'+(available({...products.get(p.key),...p})??'?')+'</td></tr>').join('')+'</tbody></table></div>','Merge stock');
      form.onsubmit=event=>{event.preventDefault();mergeStock(db,rows);dialog.close();openMode('warehouse');ctx.save('Stock updated for all shows.');};
    }catch(error){ctx.toast(error.message)}
  };
  q('export').onclick=()=>ctx.csv('Warehouse-stock.csv',[stockFields,...all.map(p=>stockFields.map(k=>p[k]??''))]);
  function openMode(mode){
    view.mode=mode;view.page=0;view.query='';view.filter='all';q('search').value='';
  }
  for(const mode of ['pull','warehouse','issues'])if(q(mode))q(mode).onclick=()=>{openMode(mode);refresh()};
  q('search').oninput=event=>{view.query=event.target.value;view.page=0;refresh()};
  q('filter').onchange=event=>{view.filter=event.target.value;view.page=0;refresh()};
  function refresh(){
    const {mode}=view,review=mode==='issues',pull=mode==='pull';
    for(const m of ['pull','warehouse','issues'])q(m)?.setAttribute('aria-pressed',String(m===mode));
    q('search').placeholder=review?'Find product or show':'Find product, key, bin or vendor';
    q('filter').hidden=!review;q('filter').value=view.filter;
    q('import').hidden=q('export').hidden=mode!=='warehouse';
    q('help').textContent=review?'Each row shows the exact interval of a shortage or unverified count. Select a show to review its pull.':
      pull?'Free for show deducts repairs, outside holds and the peak draw by other shows. Edit a line to enter confirmed rentals or return to the saved quantities.':
      'Stock is shared by product key. Use Edit to assign quantities to the selected show. For imports, fill in Owned and keep matching keys from Stock CSV.';
    const matches=values=>values.join(' ').toLowerCase().includes(view.query.trim().toLowerCase());
    const matchesIssue=r=>view.filter==='selected'?r.ids.includes(show?.id):view.filter==='short'?r.shortage!==null:
      view.filter==='unknown'?r.shortage===null:true;
    const rows=review?issues.filter(r=>matchesIssue(r)&&matches([r.name,r.key,...r.ids.map(label)])):
      all.filter(p=>(!pull||lines.has(p.key))&&matches([p.name,p.key,p.stockId,p.category,p.location,p.vendor]));
    const size=50,last=Math.max(0,Math.ceil(rows.length/size)-1);
    view.page=Math.min(last,view.page);
    const start=view.page*size,list=rows.slice(start,start+size);
    if(!list.length){
      q('table').innerHTML='<div class="bk-empty">'+(view.query||view.filter!=='all'?'No matches. Clear the search or change filters.':
        review?'No shortages or unknown counts on dated pulls.':
        pull?'This show has no equipment. Choose Warehouse to add a product or Refresh gear for a linked show.':
        'Add a product, import your warehouse stock or link a saved show to start.')+'</div>';
      return;
    }
    const headings=review?['Product','Affected interval','Draw / usable','Status','Shows · warehouse units']:
      pull?['Product','Required','Cross-rent','Free for show','Status','']:
      ['Product','Owned','Usable',...(show?['Other shows¹','This pull']:[]),''];
    q('table').innerHTML='<div class="scroll"><table><thead><tr>'+headings.map(h=>'<th>'+h+'</th>').join('')+
      '</tr></thead><tbody>'+list.map((r,i)=>review?issueRow(r,i):productRow(r,i,pull)).join('')+'</tbody></table></div>'+
      (mode==='warehouse'&&show?'<small class="bk-foot">¹ Peak units in use by other shows during the selected reservation.</small>':'')+
      (last?'<div class="row bk-paging">'+button('prev','Previous','small')+'<span>'+ (start+1)+'–'+(start+list.length)+' of '+rows.length+'</span>'+button('next','Next','small')+'</div>':'');
    if(last){
      q('prev').disabled=view.page===0;q('next').disabled=view.page===last;
      for(const k of ['prev','next'])q(k).onclick=()=>{view.page+=k==='prev'?-1:1;refresh();q('table').scrollIntoView({block:'start'})};
    }
    q('table').onclick=event=>{
      const target=event.target.closest('button[data-item]');
      if(!target)return;
      const row=list[+target.dataset.item];
      if(review){
        const id=row.ids[+target.dataset.show];
        if(id!==show?.id){ctx.select(id);return}
        edit(products.get(row.key));
      }else edit(row);
    };
  }
  function issueRow(issue,i){
    const buttons=issue.ids.map((id,j)=>'<button class="small" data-item="'+i+'" data-show="'+j+'">'+e(label(id))+' · '+issue.units[j]+'</button>');
    return '<tr><td>'+productName(products.get(issue.key))+'</td><td>'+e(range(issue.start,issue.end))+'</td><td>'+issue.demand+' / '+(issue.available??'?')+'</td><td>'+
      (issue.shortage===null?flag('warn','Count needed'):flag('bad','Short '+issue.shortage))+'</td><td><div class="row">'+buttons.join('')+'</div></td></tr>';
  }
  function productRow(p,i,pull){
    const line=lines.get(p.key),other=quantity(p),{free,missing}=balance(p,line,other);
    const status=line?.tentative?flag('warn',line.tentative.status==='Held'&&line.tentative.expires<=warehouseTime(db)?'Expired':line.tentative.status):!dated?flag('warn','Undated'):missing===null?flag('warn','Count needed'):
      missing?flag('bad','Need '+missing):flag('ok',line?.qty?'Covered':'Removed');
    const cols=pull?[''+count(line.qty)+(line.manual?'<small>Manual</small>':''),count(line.ordered),dated?free??'?':'—',status]:
      [e(p.owned??'Unknown'),(available(p)??'?')+'<small>'+stockNote(p)+'</small>',
       ...(show?[dated?other:'—',count(line?.qty)+(affected.has(p.key)?'<small class="warn">Review</small>':'')]:[])];
    return '<tr><td>'+productName(p)+'</td>'+cols.map(v=>'<td>'+v+'</td>').join('')+
      '<td><button class="small" data-item="'+i+'" aria-label="Edit '+e(p.name||p.key)+'">Edit</button></td></tr>';
  }
  function modal(body,action){
    const dialog=document.createElement('dialog');
    dialog.className='bk-dialog';
    dialog.innerHTML='<form>'+body+'<footer class="row"><button type="button" class="push" data-cancel>Cancel</button><button class="primary">'+action+'</button></footer></form>';
    root.append(dialog);
    dialog.onclose=()=>dialog.remove();
    dialog.querySelector('[data-cancel]').onclick=()=>dialog.close();
    dialog.showModal();
    return {dialog,form:dialog.querySelector('form')};
  }
  function edit(existing){
    const p=existing||{key:'stock:'+ctx.uid(),category:'Other',owned:null};
    const item=show?.items.find(i=>i.key===p.key),other=peak.get(p.key),linked=show?.project&&item?.manual&&item.sourceQty!=null;
    const rented=lines.get(p.key)?.rented||0;
    const unused=existing&&!db.cycleCounts?.some(c=>c.key===p.key)&&!db.rateCards?.some(c=>c.key===p.key)&&!p.tagged&&!db.kits?.some(k=>k.lines.some(line=>line.key===p.key))&&
      !db.shows.some(s=>s.items.some(i=>i.key===p.key)||s.rentals?.some(r=>r.key===p.key));
    const field=(k,title,value,num=false,optional=false)=>'<label class="field">'+title+
      '<input name="'+k+'" value="'+e(value??'')+'" '+(num?'type="number" min="0" max="10000000" step="1"':'maxlength="250"')+
      (optional?'':' required')+'></label>';
    const {dialog,form}=modal('<h2>'+e(p.name||'New product')+'</h2>'+
      (show?'<section><h3>'+e(show.name)+'</h3><small>'+(dated?e(range(show.start,show.end)):'No dates · this pull does not reserve stock yet')+'</small>'+
        '<div class="bk-fields">'+field('qty','Total required',item?.qty??0,true)+field('ordered','Cross-rent booked separately',item?.ordered??0,true)+'</div>'+
        (rented?'<p>'+rented+' more booked in Cross-rentals. Leave those out of the manual count.</p>':'')+
        (item&&(item.qty||item.ordered)?'<button type="button" class="small" data-clear>Clear this pull</button> ':'')+
        (linked?'<button type="button" class="small" data-follow>Use saved quantities ('+count(item.sourceQty)+' required, '+count(item.sourceOrdered)+' rented)</button>':'')+
        (other?'<p class="muted">'+other.qty+' units in use by '+e(other.ids.map(label).join(', '))+' at '+e(stamp(other.at))+'.</p>':'')+
        '<output data-preview aria-live="polite"></output></section>':'')+
      '<h3>Shared warehouse</h3><small>Changes below affect all shows. Leave Owned blank if uncounted.</small>'+
      (p.tagged?'<p>'+p.tagged+' units tagged, including '+p.quarantined+' unavailable. Enter only untagged repairs below.</p>':'')+
      '<div class="bk-fields">'+field('name','Product',p.name)+field('category','Department',p.category||'Other',false,true)+
       field('owned','Owned',p.owned,true,true)+field('service','Out for repair',p.service??0,true)+field('reserved','Outside holds',p.reserved??0,true)+
       field('location','Warehouse / bin',p.location,false,true)+field('stockId','Stock code',p.stockId,false,true)+field('vendor','Rental supplier',p.vendor,false,true)+'</div>'+
      (existing?'<small class="wrap">Product key · '+e(p.key)+'</small>':field('key','Product key (optional for matching a saved show)','',false,true))+
      (unused?'<div class="row space"><button type="button" class="small danger" data-remove>Remove unused product</button></div>':'')+
      '<output class="bad" role="alert"></output>','Save product');
    const el=k=>form.elements.namedItem(k);
    const error=form.querySelector('[role=alert]');
    const read=()=>({
      key:existing?p.key:el('key').value.trim()||p.key,
      name:el('name').value.trim(),category:el('category').value.trim()||'Other',
      owned:el('owned').value===''?null:+el('owned').value,
      service:+el('service').value,reserved:+el('reserved').value,stockId:el('stockId').value.trim(),
      location:el('location').value.trim(),vendor:el('vendor').value.trim()
    });
    const line=()=>({qty:+el('qty').value,ordered:+el('ordered').value});
    let useSource=false;
    function preview(){
      const stock=read();
      error.textContent=!existing&&products.has(stock.key)?'This product key exists. Edit the matching warehouse line.':
        stock.owned!==null&&p.tagged>stock.owned?'Owned cannot be below the number of registered asset tags.':
        stock.owned!==null&&stock.service+stock.reserved>stock.owned?'Repair and outside holds exceed the owned count.':'';
      if(!show||!dated)return;
      const out=form.querySelector('[data-preview]'),raw=line(),{free,missing}=balance({...stock,quarantined:p.quarantined},{...raw,ordered:raw.ordered+rented},other?.qty||0);
      out.className=missing===null?'warn':missing?'bad':'ok';
      out.textContent=missing===null?'Count stock before confirming this pull.':
        (free??'Unknown')+' free for this show · '+(missing?missing+' more needed':'Request covered');
    }
    form.oninput=event=>{
      if(['qty','ordered'].includes(event.target.name))useSource=false;
      preview();
    };
    if(linked)form.querySelector('[data-follow]').onclick=()=>{
      el('qty').value=count(item.sourceQty);el('ordered').value=count(item.sourceOrdered);
      useSource=true;preview();
    };
    const clear=form.querySelector('[data-clear]');
    if(clear)clear.onclick=()=>{
      el('qty').value=0;el('ordered').value=0;
      useSource=false;preview();
    };
    if(unused)form.querySelector('[data-remove]').onclick=()=>{
      dialog.close();
      const confirm=modal('<h2>Remove '+e(p.name)+' from the warehouse?</h2><p>No shows currently use this product. This removes its stock counts and location.</p>','Remove product');
      confirm.form.onsubmit=event=>{
        event.preventDefault();
        db.stock=db.stock.filter(row=>row.key!==p.key);
        confirm.dialog.close();
        ctx.save('Removed '+p.name+'.');
      };
    };
    form.onsubmit=event=>{
      event.preventDefault();preview();
      const record=read();
      if(!record.name)error.textContent='Enter a product name.';
      if(error.textContent)return;
      mergeStock(db,[record]);
      if(useSource)followSource(item);
      else if(show)setReservation(show,record.key,line().qty,line().ordered);
      dialog.close();
      if(!existing)openMode(show&&line().qty?'pull':'warehouse');
      ctx.save('Saved '+record.name+'.');
    };
    preview();
    (show&&existing?el('qty'):el('name')).select();
  }
  refresh();
}
// The packaged review exercises the actual dialogs without making any
// persistent changes to the warehouse or a linked show.
function review(ctx,root){
  const check=(ok,why)=>{if(!ok)throw Error('Inventory review failed — '+why)};
  const item=ctx.show?.items.find(i=>demandOf(i)>0);
  check(item&&scheduled(ctx.show),'sample pull or dates missing');
  const sample={...ctx.show,id:'primary',items:[{...item,qty:2,ordered:0}]};
  const db={stock:[{key:item.key,name:'Test gear',owned:null}],shows:[sample,
    {...sample,id:'other',name:'Other show',items:[{key:item.key,qty:1,ordered:0}]}]};
  const test={...ctx,db,show:sample,save:()=>render(test,root)};
  const tab=mode=>root.querySelector('[data-bk="'+mode+'"]').click();
  try{
    render(test,root);
    check(root.querySelector('tbody .warn')?.textContent==='Count needed','uncounted stock');
    root.querySelector('button[data-item]').click();
    const first=root.querySelector('dialog form');
    first.elements.owned.value='2';
    first.requestSubmit();
    tab('issues');
    check(root.querySelector('tbody .bad')?.textContent==='Short 1','concurrent shortage');
    check(root.querySelectorAll('button[data-show]').length===2,'both affected shows');
    root.querySelector('button[data-show="0"]').click();
    const next=root.querySelector('dialog form');
    next.elements.ordered.value='1';
    next.requestSubmit();
    check(!conflicts(db).length&&sample.items[0].manual,'cross-rental coverage');
    tab('warehouse');
    check(root.querySelector('tbody button[data-item]'),'warehouse product');
  }finally{render(ctx,root)}
  return true;
}
const api={render,review,conflicts,analyze,balance,readStock,mergeStock,setReservation,followSource,warehouseTime,assetTotals,linesFor,rentalCounts,available,demandOf};
if(typeof module!=='undefined')module.exports=api;
else globalThis.TSAVBooking=api;
})();
