// Calendar values are local warehouse wall times. Calendar arithmetic uses UTC
// components only, so shifting a show over a DST weekend preserves call times.
(function(root){
'use strict';
const types={
  prep:['Show prep',120,'shop'],load:['Truck loading',60,'shop'],truck:['Truck run',120,'travel'],
  flight:['Crew flight',120,'travel'],rental:['Vehicle rental',1440,'travel'],loadin:['Load-in',120,'shop'],
  call:['Crew call',0,'crew'],meal:['Meal break',45,'crew'],rehearsal:['Rehearsal',60,'live'],
  show:['Show',120,'live'],cut:['Crew cut',0,'crew'],strike:['Strike',120,'shop'],
  return:['Warehouse return',60,'shop'],custom:['Other',60,'custom']
};
const kind=t=>Object.hasOwn(types,t)?types[t]:types.custom;
const str=x=>String(x??'').trim();
const date=s=>s.slice(0,10);
const clock=s=>s.slice(11,16);
const day=s=>date(s)+'T00:00';
const iso=ms=>new Date(ms).toISOString().slice(0,16);
// Match desk validation so a partially typed year never reaches the save queue.
const valid=s=>typeof s==='string'&&/^[1-9]\d{3}-\d\d-\d\dT\d\d:\d\d$/.test(s)&&
  Number.isFinite(Date.parse(s+'Z'))&&iso(Date.parse(s+'Z'))===s;
const shift=(s,min)=>iso(Date.parse(s+'Z')+60000*min);
const moveDay=(s,n)=>date(shift(day(s),n*1440));
const today=()=>{const d=new Date();return date(iso(d.getTime()-60000*d.getTimezoneOffset()))};
const fmt=opts=>new Intl.DateTimeFormat('en-US',{...opts,timeZone:'UTC'});
const longDay=fmt({weekday:'short',month:'short',day:'numeric',year:'numeric'});
const shortDay=fmt({month:'short',day:'numeric'});
const month=fmt({month:'long',year:'numeric'});
const label=(s,f=longDay)=>f.format(Date.parse(day(s)+'Z'));
const scheduled=e=>valid(e.start)&&valid(e.end)&&e.start<e.end;
const stop=e=>e.end===e.start?shift(e.start,1):e.end;
const intersects=(e,a,b)=>e.start<b&&stop(e)>a;
function timeLabel(e){
  const last=date(shift(stop(e),-1));
  if(e.allDay)return date(e.start)===last?'All day':'Through '+label(last,shortDay);
  if(e.start===e.end)return clock(e.start);
  return clock(e.start)+' – '+(date(e.start)===date(e.end)?'':label(e.end,shortDay)+' ')+clock(e.end);
}
function entries(shows){
  const rows=[];
  for(const show of shows)for(const event of show.events||[]){
    if(scheduled(event)||valid(event.start)&&event.start===event.end)rows.push({event,show});
  }
  return rows.sort((a,b)=>a.event.start.localeCompare(b.event.start)||a.show.name.localeCompare(b.show.name));
}

// Named crew and vehicle IDs share separate ledgers. Same-show calls, breaks
// and cuts can sit inside a duty, but travel still blocks attendance.
function conflicts(db){
  const tracks=new Map(),hiresByRun=new Map(),out=[];
  function book(resource,name,row){
    if(!name)return;
    const key=resource+':'+name.replace(/\s+/g,' ').toLowerCase();
    const live=(tracks.get(key)||[]).filter(x=>stop(x.event)>row.event.start);
    for(const prior of live){
      const a=prior.event,b=row.event;
      if(prior===row)continue;
      const same=prior.show.id===row.show.id;
      if(same&&resource==='vehicle'&&((a.type==='rental')!==(b.type==='rental'))){
        const [hire,run]=a.type==='rental'?[prior,row]:[row,prior];
        if(run.event.type==='truck'){
          if(!hiresByRun.has(run))hiresByRun.set(run,[]);
          hiresByRun.get(run).push(hire);
        }
        continue;
      }
      if(same&&resource==='crew'&&a.type!==b.type&&
         [a.type,b.type].some(type=>['call','cut','meal'].includes(type))&&
         ![a.type,b.type].some(type=>['truck','flight'].includes(type)))continue;
      const ae=stop(a),be=stop(b);
      out.push({name,resource,start:b.start,end:ae<be?ae:be,
        ids:[...new Set([prior.show.id,row.show.id])],rows:[prior,row]});
    }
    if(!live.includes(row))live.push(row);
    tracks.set(key,live);
  }
  for(const row of entries(db.shows)){
    const e=row.event;
    book('vehicle',str(e.vehicle),row);
    // Rental holder is a contact, not on duty for the full hire period.
    if(e.type!=='rental'){
      const seen=new Set();
      for(const person of str(e.people).split(/[,;\n]/).map(str)){
        const key=person.replace(/\s+/g,' ').toLowerCase();
        if(!seen.has(key))book('crew',person,row);
        seen.add(key);
      }
    }
  }
  // Only runs touching a hire are known to use a rental. The sweep encounters
  // hires in start order, so adjacent renewals can cover a single overnight run.
  for(const [run,hires] of hiresByRun){
    let cursor=run.event.start,last=hires[0];
    const gap=(end,hire)=>out.push({name:str(run.event.vehicle),resource:'vehicle',outsideRental:true,
      start:cursor,end,ids:[run.show.id],rows:[run,hire]});
    for(const hire of hires){
      if(cursor<hire.event.start)gap(hire.event.start,hire);
      if(cursor<hire.event.end){cursor=hire.event.end;last=hire}
    }
    if(cursor<run.event.end)gap(run.event.end,last);
  }
  return out;
}
const conflictName=c=>c.name+(c.outsideRental?' (outside rental)':'');
function gearSpan(show,events=show.events||[]){
  let start=scheduled(show)?show.start:'',end=start?show.end:'';
  for(const e of events){
    if(['flight','rental','meal','call','cut'].includes(e.type)||!valid(e.start)||!valid(e.end)||e.end<e.start)continue;
    if(!start||start>e.start)start=e.start;
    if(end<stop(e))end=stop(e);
  }
  return start&&(start!==show.start||end!==show.end)?{start,end}:null;
}
function buildEntry(raw){
  const type=Object.hasOwn(types,raw.type)?raw.type:'custom';
  let start=raw.start,end=raw.end||start;
  const allDay=!!raw.allDay;
  if(allDay){
    start=day(start);end=day(end);
    if(valid(end))end=shift(end,1440);
  }
  if(!valid(start)||!valid(end))throw Error('Enter a valid start and end.');
  if(end<start||allDay&&end===start)throw Error('Check the end date. For overnight work, choose the following day.');
  if(end===start&&['flight','truck','rental'].includes(type))throw Error('Set an end time for this booking.');
  const result={type,title:str(raw.title)||kind(type)[0],start,end,allDay};
  for(const key of ['people','vehicle','location','destination','reference','notes'])result[key]=str(raw[key]);
  return result;
}
function timeZones(raw,db,owner,tz){
  if(raw.clockMode==='airports'&&raw.type==='flight'){
    const pair=[tz.airport(db,raw.location),tz.airport(db,raw.destination)];
    if(!pair.every(Boolean))throw Error('Enter both airport codes. Use Time zones to add unknown airports.');
    return pair;
  }
  const zone=raw.clockMode==='venue'?tz.venue(db,owner):tz.warehouse(db);
  return [zone,zone];
}
// Convert endpoints individually before comparing them. On a westbound
// flight, the arrival clock can read earlier than the departure clock.
function entryWithZone(raw,db,owner,tz=root.TSAVRoster){
  if(!tz||raw.allDay)return buildEntry(raw);
  const [a,b]=timeZones(raw,db,owner,tz);
  const local=(s,zone)=>{
    const warehouse=tz.warehouse(db);
    const result=tz.convert(s,zone,warehouse);
    if(tz.convert(result,warehouse,zone)!==s)throw Error('This moment falls in the repeated warehouse hour. Check the clocks and enter warehouse time.');
    return result;
  };
  return buildEntry({...raw,start:local(raw.start,a),end:local(raw.end||raw.start,b)});
}
const sample=[
  ['prep',-1,'09:00',180],['load',-1,'13:00',120],['truck',0,'06:00',90],
  ['call',0,'07:30',0],['loadin',0,'07:30',270],['meal',0,'12:00',60,'Lunch'],
  ['rehearsal',0,'14:00',120],['meal',0,'17:00',60,'Dinner'],['show',0,'19:00',120],
  ['strike',0,'21:00',120],['cut',0,'23:00',0],['truck',0,'23:00',90,'Return run'],
  ['return',1,'00:30',60]
];
function template(anchor,source){
  if(!valid(day(anchor)))throw Error('Choose a show day for the schedule.');
  if(!source)return sample.map(([type,offset,time,min,title])=>{
    const start=moveDay(anchor,offset)+'T'+time;
    return buildEntry({type,start,end:shift(start,min),title});
  });
  const list=entries([source]).map(row=>row.event);
  if(!list.length)return [];
  const origin=(list.find(e=>e.type==='show')||list[0]).start;
  const delta=(Date.parse(day(anchor)+'Z')-Date.parse(day(origin)+'Z'))/60000;
  return list.map(({id,...e})=>{
    const start=shift(e.start,delta),end=shift(e.end,delta);
    if(!valid(start)||!valid(end))throw Error('Choose a date that fits the entire schedule.');
    return {...e,start,end};
  });
}
function csvRows(rows,clashes,db){
  const tz=db&&root.TSAVRoster;
  return [['Show','Venue','Type','Entry','Start (warehouse)','End (exclusive, warehouse)','All day','Crew / contact',
      'Vehicle','From / location','To','Reference','Notes','Double booked',
      ...(tz?['Warehouse zone','Venue zone','Local times']:[])],
    ...rows.map(({show,event:e})=>[show.name,show.venue,kind(e.type)[0],e.title,e.start.replace('T',' '),
      e.end.replace('T',' '),e.allDay?'Yes':'No',e.people,e.vehicle,e.location,e.destination,e.reference,e.notes,
      [...new Set(clashes.filter(c=>c.rows.some(r=>r.event===e)).map(conflictName))].join(', '),
      ...(tz?[tz.warehouse(db),tz.venue(db,show),tz.clocks(db,show,e)]:[])])];
}

function render(ctx,container){
  const {db,show,esc}=ctx;
  const tz=root.TSAVRoster;
  const currentDay=()=>tz?date(tz.at(Date.now(),tz.warehouse(db))):today();
  const seed=scheduled(show||{})?date(show.start):(show&&entries([show])[0]?.event.start.slice(0,10))||currentDay();
  const ui=ctx.ui.calendar??={};
  if(!ui.day||ui.showId!==show?.id)Object.assign(ui,{showId:show?.id,day:seed,all:!show,view:'month',type:'',q:''});
  else if(!show?.events?.length&&ui.lastStart!==show?.start)ui.day=seed;
  ui.lastStart=show?.start;
  const shows=ui.all||!show?db.shows:[show];
  const clashes=conflicts(db),visible=clashes.filter(c=>shows.some(s=>c.ids.includes(s.id)));
  const rows=entries(shows),span=show&&gearSpan(show);
  const gear=(ctx.gearConflicts||[]).filter(c=>shows.some(s=>c.ids.includes(s.id)));
  const button=(id,title,cls='',attrs='')=>`<button type="button" class="${cls}" data-cal="${id}" ${attrs}>${title}</button>`;
  const option=(value,title,active)=>`<option value="${esc(value)}" ${active===value?'selected':''}>${esc(title)}</option>`;
  const options=active=>Object.keys(types).map(t=>option(t,types[t][0],active)).join('');
  const rerender=()=>render(ctx,container);
  container.innerHTML=`<section class="cal-view">
    <div class="cal-top">
      <div><h2>Event calendar</h2>
        <div class="cal-hint">${tz?'Warehouse · '+esc(tz.warehouse(db))+(show?' &nbsp; / &nbsp; Venue · '+esc(tz.venue(db,show)):''):'Use warehouse time for every entry.'}</div></div>
      <div class="cal-actions">
        ${tz?button('zones','Time zones'):''}
        ${button('export','Export CSV','','title="Export all dates matching the selected shows and filters"')}
        ${button('plan','Schedule template','',show?'':'disabled')}
        ${button('add',show?'+ Add entry':'+ New show','primary')}
      </div>
    </div>
    <div class="cal-filters">
      <div class="cal-switch">
        ${button('month','Month','',`aria-pressed="${ui.view==='month'}"`)}
        ${button('agenda','Full schedule','',`aria-pressed="${ui.view==='agenda'}"`)}
      </div>
      <select aria-label="Shows to display" data-scope>
        ${show?option('selected',show.name,ui.all?'':'selected'):''}
        ${option('all','All shows',ui.all?'all':'')}</select>
      <select aria-label="Filter entries by type" data-type>${option('','All activities',ui.type)}${options(ui.type)}</select>
      <input type="search" aria-label="Search schedule" data-search placeholder="Crew, truck, flight, show…" value="${esc(ui.q)}">
    </div>
    ${visible.length?`<details class="cal-alert"><summary>${visible.length} crew or vehicle overlap${visible.length===1?'':'s'} · Review</summary>
      ${visible.map((c,i)=>`<div class="cal-issue"><b>${esc(conflictName(c))} · ${label(c.start)} · ${timeLabel(c)}</b>
        <div>${c.rows.map((r,j)=>button('review',esc(r.show.name+' / '+r.event.title),'small',`data-pair="${i}" data-index="${j}"`)).join('')}</div></div>`).join('')}
      </details>`:''}
    ${show&&(span||!scheduled(show))?`<div class="cal-alert cal-line">
      <span>${esc(show.name)} · ${scheduled(show)?'Work falls outside the gear reservation.':'Gear dates are missing.'}
      ${span?`Cover ${esc(span.start.replace('T',' '))} – ${esc(span.end.replace('T',' '))}?`:''}</span>
      ${button('gear',span?'Cover work dates':'Edit show','small')}</div>`:''}
    <div class="cal-body"></div>
    <dialog class="cal-dialog" aria-labelledby="cal-heading"></dialog>
  </section>`;
  const $=sel=>container.querySelector(sel),panel=$('.cal-view'),body=$('.cal-body'),dialog=$('dialog.cal-dialog');
  function display(){
    for(const b of panel.querySelectorAll('.cal-switch button'))b.setAttribute('aria-pressed',b.dataset.cal===ui.view);
    const query=ui.q.trim().toLowerCase();
    const listed=rows.filter(({show:s,event:e})=>(!ui.type||e.type===ui.type)&&(!query||
      [s.name,s.venue,e.title,kind(e.type)[0],e.people,e.vehicle,e.reference,e.location,e.destination,e.notes]
        .join(' ').toLowerCase().includes(query)));
    $('[data-cal=export]').disabled=!listed.length;
    let content='';
    if(ui.view==='month'){
      const first=ui.day.slice(0,7)+'-01';
      const from=moveDay(first,-new Date(day(first)+'Z').getUTCDay());
      const count=moveDay(from,35).slice(0,7)===first.slice(0,7)?42:35;
      const now=currentDay();
      content+=`<section class="cal-month">
        <div class="cal-monthbar">
          ${button('prev','‹','','aria-label="Previous month"')}<strong>${label(ui.day,month)}</strong>
          ${button('next','›','','aria-label="Next month"')}${button('today','Today','small')}
          <input type="date" aria-label="Jump to date" data-date value="${ui.day}">
        </div>
        <div class="cal-grid">
        ${['Sun','Mon','Tue','Wed','Thu','Fri','Sat'].map(d=>`<span>${d}</span>`).join('')}
        ${Array.from({length:count},(_,i)=>{
          const d=moveDay(from,i),a=day(d),b=shift(a,1440),on=e=>intersects(e,a,b);
          const work=listed.filter(r=>on(r.event));
          const booked=shows.filter(s=>scheduled(s)&&on(s));
          const issue=visible.some(on)||gear.some(c=>scheduled(c)&&on(c));
          const description=[label(d),...booked.map(s=>'Gear · '+s.name),
            ...work.map(r=>r.show.name+' · '+r.event.title),issue?'Check conflicts':''].filter(Boolean).join('\n');
          const cells=work.slice(0,2).map(({event:e,show:s})=>
            `<span class="cal-chip cal-${kind(e.type)[2]}">${e.start>=a&&!e.allDay?clock(e.start)+' ':''}${esc(e.title)}${ui.all?' · '+esc(s.name):''}</span>`).join('');
          const cls=['cal-day',d.slice(0,7)!==first.slice(0,7)?'cal-other':'',booked.length?'cal-held':''].join(' ');
          return button('day',`<span class="cal-num">${Number(d.slice(-2))}
            ${issue?'<i aria-hidden="true">!</i>':''}${work.length>2?`<small>+${work.length-2}</small>`:''}</span>
            ${cells||booked.length&&`<span class="cal-booked">${esc(booked[0].name)}${booked.length>1?' +'+(booked.length-1):''}</span>`||''}`,
            cls,`data-day="${d}" aria-pressed="${d===ui.day}" ${d===now?'aria-current="date"':''} aria-label="${esc(description)}" title="${esc(description)}"`);
        }).join('')}
        </div>
        <div class="cal-key"><span>Gear reserved</span><span>Shop &amp; rig</span><span>Travel</span><span>Crew</span><span>Live</span><span>Check conflicts</span></div>
      </section>`;
    }
    const a=day(ui.day),b=shift(a,1440);
    const agenda=ui.view==='month'?listed.filter(r=>intersects(r.event,a,b)):listed;
    const held=shows.filter(s=>scheduled(s)&&intersects(s,a,b));
    const dayGear=gear.filter(c=>scheduled(c)&&intersects(c,a,b));
    const flags=new Map();
    for(const c of visible)for(const r of c.rows){
      if(!flags.has(r.event))flags.set(r.event,new Set());
      flags.get(r.event).add(conflictName(c));
    }
    content+=`<section class="cal-agenda">
      <div class="cal-line"><h3>${ui.view==='month'?label(ui.day):'Full schedule'}</h3>
        <span class="cal-hint">${agenda.length} entr${agenda.length===1?'y':'ies'}</span></div>
      ${ui.view==='month'&&held.length?`<div class="cal-reserved"><b>Gear reserved</b>
        ${held.map((s,i)=>{
          const count=dayGear.filter(c=>c.ids.includes(s.id)).length;
          return button('stock',esc(s.name)+(count?' · Check stock ('+count+')':''),count?'small warn':'small',
            `data-index="${i}" title="Open inventory for ${esc(s.name)}"`);
        }).join('')}</div>`:''}
      ${!agenda.length?`<div class="cal-none">
        ${!show?'Create a show to book crew, transport and work.':query||ui.type?'No matching entries. Try another activity or search.':
          ui.view==='month'?'No entries this day. Choose a date and add work, travel or a crew call.':'No entries yet. Start with a schedule template or add a single entry.'}
        <div class="cal-actions">${button('add',show?'+ Add entry':'+ New show','small')}
        ${show&&rows.length&&ui.view==='month'?button('agenda','Full schedule','small'):''}</div></div>`:''}
      <div class="cal-list">${agenda.map(({event:e,show:s},i)=>{
        const heading=ui.view==='agenda'&&(!i||date(agenda[i-1].event.start)!==date(e.start));
        const meta=[e.people,e.vehicle,e.reference,[e.location,e.destination].filter(Boolean).join(' → ')].filter(Boolean);
        const started=date(e.start)<ui.day&&ui.view==='month';
        const local=tz?.clocks(db,s,e);
        return (heading?`<h4>${label(e.start)}</h4>`:'')+button('edit',
          `<span class="cal-time">${started?label(e.start,shortDay)+' · ':''}${timeLabel(e)}</span>
          <span class="cal-title"><small>${esc(kind(e.type)[0])}${ui.all?' · '+esc(s.name):''}</small>
          ${esc(e.title)}
          ${local?`<small class="cal-local">${esc(local)}</small>`:''}
          ${meta.length?`<small>${esc(meta.join(' · '))}</small>`:''}
          ${e.notes?`<small class="cal-notes">${esc(e.notes)}</small>`:''}
          ${flags.has(e)?`<small class="cal-clash">Schedule conflict · ${esc([...flags.get(e)].join(', '))}</small>`:''}
          </span><span class="cal-open">Edit</span>`,
          'cal-entry cal-'+kind(e.type)[2],`data-index="${i}"`);
      }).join('')}</div>
      ${agenda.length&&show?button('add','+ Add entry','small'):''}
    </section>`;
    body.innerHTML=content;
    return {listed,agenda,held};
  }
  let view=display();
  $('[data-scope]').onchange=e=>{ui.all=e.target.value==='all';rerender()};
  $('[data-type]').onchange=e=>{ui.type=e.target.value;view=display()};
  $('[data-search]').oninput=e=>{ui.q=e.target.value;view=display()};
  body.onchange=e=>{
    if(e.target.matches('[data-date]')&&valid(day(e.target.value))){
      ui.day=e.target.value;view=display();
    }
  };

  panel.onclick=e=>{
    const b=e.target.closest('[data-cal]');
    if(!b||b.closest('dialog'))return;
    const action=b.dataset.cal;
    switch(action){
      case 'export':return ctx.csv('Event-schedule.csv',csvRows(view.listed,clashes,db));
      case 'zones':return editZones();
      case 'gear':
        if(!span)return ctx.editShow(show.id);
        Object.assign(show,span);return ctx.save('Gear dates updated. Review stock in Inventory.');
      case 'stock':{
        const target=view.held[b.dataset.index];
        if(target!==show)ctx.select(target.id);
        return ctx.go('inventory');
      }
      case 'add':return show?edit({show}):ctx.editShow();
      case 'edit':return edit(view.agenda[b.dataset.index]);
      case 'review':return edit(visible[b.dataset.pair].rows[b.dataset.index]);
      case 'plan':return plan();
      case 'day':ui.day=b.dataset.day;break;
      case 'prev':ui.day=moveDay(ui.day.slice(0,7)+'-01',-1).slice(0,7)+'-01';break;
      case 'next':ui.day=moveDay(ui.day.slice(0,7)+'-01',32).slice(0,7)+'-01';break;
      case 'today':ui.day=currentDay();break;
      case 'month':case 'agenda':ui.view=action;break;
      default:return;
    }
    view=display();
    if(action==='day'){
      const agenda=$('.cal-agenda');
      if(agenda.getBoundingClientRect().top>window.innerHeight-145)agenda.scrollIntoView({block:'start'});
      else $('.cal-day[aria-pressed=true]')?.focus({preventScroll:true});
    }
  };

  function modal(title,fields,primary,actions=''){
    dialog.innerHTML=`<form>
      <h2 id="cal-heading">${esc(title)}</h2>
      ${fields}
      <output role="alert"></output>
      <footer class="cal-actions">${actions}<button type="button" data-cancel>Cancel</button>
        <button type="submit" class="primary">${primary}</button>
      </footer>
    </form>`;
    dialog.querySelector('[data-cancel]').onclick=()=>dialog.close();
    dialog.showModal();
    return dialog.querySelector('form');
  }
  function editZones(){
    const current=tz.warehouse(db),overrides=Object.entries(db.airportZones||{});
    const field=(name,caption,value,extra='')=>`<label>${caption}
      <input list="tz-choices" name="${name}" placeholder="America/Chicago" value="${esc(value)}" ${extra}></label>`;
    const form=modal('Time zones',`
      <p>Gear reservations and the calendar grid use the warehouse clock. Local times follow each city’s daylight saving rules.</p>
      <div class="cal-fields">
        ${field('warehouse','Warehouse · all shows',current,'required')}
        ${show?field('venue','Venue · '+esc(show.name),show.venueZone||'') : ''}
      </div>
      <p class="cal-hint">Leave the venue blank to follow the warehouse. Changing the warehouse keeps the displayed dates and times, changing the corresponding moments worldwide.</p>
      <label class="cal-confirm" data-confirm hidden><input type="checkbox" name="confirm"> Reinterpret existing bookings with this warehouse clock</label>
      <h3>Airport directory</h3>
      <p>Common airports are recognized by three-letter code. Add or correct an airport below to update every flight using that code.</p>
      <div class="cal-fields">
        <label>Airport code<input name="code" maxlength="3" placeholder="MSP"></label>
        ${field('zone','Airport zone','')}
      </div>
      <div data-airport-hint class="cal-hint"></div>
      ${overrides.length?'<p>Check an override to remove it and use the built-in directory.</p>'+overrides.map(([code,z])=>
        `<label class="cal-confirm"><input type="checkbox" name="remove" value="${esc(code)}"> ${esc(code+' · '+z)}</label>`).join(''):''}
      ${tz.zoneList()}`,'Save zones');
    const f=form.elements,alert=form.querySelector('[data-confirm]');
    f.warehouse.oninput=()=>{
      alert.hidden=!db.shows.length||f.warehouse.value.trim()===current;
      f.confirm.checked=false;
    };
    f.code.oninput=()=>{
      const code=f.code.value.toUpperCase(),zone=tz.airport(db,code);
      form.querySelector('[data-airport-hint]').textContent=code.length!==3?'':zone?'Current zone · '+zone:'New code · select a zone';
    };
    form.onsubmit=event=>{
      event.preventDefault();
      try{
        const zone=f.warehouse.value.trim(),site=f.venue?.value.trim(),code=f.code.value.trim().toUpperCase(),custom=f.zone.value.trim();
        tz.formatter(zone);
        if(site)tz.formatter(site);
        if(db.shows.length&&zone!==current&&!f.confirm.checked){
          alert.hidden=false;
          throw Error('Confirm how to handle the current bookings.');
        }
        if((code||custom)&&(!/^[A-Z]{3}$/.test(code)||!custom))throw Error('Enter both the three-letter code and its time zone.');
        if(custom)tz.formatter(custom);
        const zones={...db.airportZones};
        for(const remove of new FormData(form).getAll('remove'))delete zones[remove];
        if(code)zones[code]=custom;
        db.airportZones=zones;db.warehouseZone=zone;
        if(show){if(site)show.venueZone=site;else delete show.venueZone}
        dialog.close();ctx.save('Time zones saved. Review affected crew packets.');
      }catch(error){form.querySelector('output').textContent=error.message}
    };
  }
  function editorSpan(form,target,list){
    const node=form.querySelector('[data-expand]'),previous=node.querySelector('input')?.checked;
    const wider=gearSpan(target,list);
    node.innerHTML=wider?`<label><input type="checkbox" name="expand" ${previous?'checked':''}>
      Reserve gear from ${esc(wider.start.replace('T',' '))} through ${esc(wider.end.replace('T',' '))}</label>`:'';
    return wider;
  }
  function edit({event:old,show:target},duplicate=false){
    const baseType=old?.type||(ui.type||'call');
    const e=old||{start:ui.day+'T08:00',end:shift(ui.day+'T08:00',kind(baseType)[1])};
    const replacing=old&&!duplicate;
    const text=(key,caption,example)=>`<label><span data-label="${key}">${caption}</span>
      <input name="${key}" type="text" value="${esc(e[key]||'')}" placeholder="${example}"></label>`;
    const actions=replacing?`<button type="button" class="danger" data-remove>Delete</button>
      <button type="button" data-copy>Duplicate</button>`:'';
    const form=modal(replacing?'Edit entry':duplicate?'Duplicate entry':'Add schedule entry',
      `<div class="cal-fields">
        <label>Show<select name="showId">${db.shows.map(s=>option(s.id,s.name,target.id)).join('')}</select></label>
        <label>Activity<select name="type">${options(baseType)}</select></label>
        <label class="cal-wide">Title<input type="text" name="title" value="${esc(e.title||'')}" placeholder="${esc(kind(baseType)[0])}"></label>
        ${tz?`<label class="cal-wide" data-mode>Enter times in
          <select name="clockMode"><option value="warehouse">Warehouse time</option>
            <option value="venue">Venue time</option><option value="airports">Airport local time at each end</option></select></label>`:''}
        <label><span data-label="start">Starts</span><input type="datetime-local" name="start" required></label>
        <label><span data-label="end">Ends</span><input type="datetime-local" name="end" required></label>
        <div class="cal-wide cal-timing">
          <label><input name="allDay" type="checkbox" ${e.allDay?'checked':''}> All day</label>
          <small data-clock></small>
        </div>
        ${text('people','Crew','Full names, comma separated')}
        ${text('vehicle','Vehicle ID','Truck 02')}
        ${text('location','Location','Shop, venue or airport')}
        ${text('destination','Destination','Room, venue or airport')}
        ${text('reference','Reference','Flight or rental number')}
        <label>Notes<textarea rows="2" name="notes" placeholder="Gate, dock, meal details…">${esc(e.notes||'')}</textarea></label>
      </div>
      <div class="cal-local" data-local></div>
      <div data-conflict></div>
      <div data-expand></div>`,replacing?'Save entry':'Add entry',actions);
    const f=form.elements,output=form.querySelector('output');
    const labels=()=>{
      const travel=f.type.value;
      const set=(k,v)=>form.querySelector(`[data-label="${k}"]`).textContent=v;
      set('start',f.allDay.checked?'First day':travel==='rental'?'Pickup':['truck','flight'].includes(travel)?'Departure':'Starts');
      set('end',f.allDay.checked?'Last day':travel==='rental'?'Return':['truck','flight'].includes(travel)?'Arrival':'Ends');
      set('people',travel==='rental'?'Rental contact':travel==='truck'?'Drivers and riders':travel==='flight'?'Passengers':'Assigned crew');
      set('location',travel==='rental'?'Pickup location':travel==='flight'?'Departure airport':travel==='truck'?'Origin':'Location');
      set('destination',travel==='rental'?'Return location':travel==='flight'?'Arrival airport':'Destination');
      set('reference',travel==='rental'?'Rental confirmation':travel==='flight'?'Flight number':'Reference');
      f.title.placeholder=kind(travel)[0];
      if(tz){
        const airports=f.clockMode.querySelector('[value=airports]');
        airports.disabled=airports.hidden=travel!=='flight';
        form.querySelector('[data-mode]').hidden=f.allDay.checked;
        if(travel!=='flight'&&f.clockMode.value==='airports')f.clockMode.value='warehouse';
        f.location.placeholder=travel==='flight'?'MSP':'Shop, venue or airport';
        f.destination.placeholder=travel==='flight'?'LAX':'Room, venue or airport';
      }
      form.querySelector('[data-clock]').textContent=f.allDay.checked?'Includes the last day.':
        tz?(travel==='flight'?'Use three-letter airport codes. ':'')+'Repeated hours use the earlier occurrence.':
        travel==='flight'?'Use warehouse time for both airports.':
        ['truck','rental'].includes(travel)?'Use warehouse time. Enter a unique vehicle ID to check overlaps.':
        'Warehouse time. Set matching times for a single cue.';
    };
    function times(start,end){
      const all=f.allDay.checked;
      f.start.type=f.end.type=all?'date':'datetime-local';
      f.start.value=all?date(start):start;
      f.end.value=all?date(shift(end>start?end:start,end>start?-1:0)):end;
      labels();
    }
    times(e.start,e.end);
    let prev=f.start.value,previousType=baseType,timed;
    let previousMode='warehouse';
    const read=owner=>entryWithZone(Object.fromEntries(new FormData(form)),db,owner);
    function preview(){
      const owner=db.shows.find(s=>s.id===f.showId.value);
      const entry=read(owner);
      if(tz&&!entry.allDay){
        const wh=tz.warehouse(db);
        const local=tz.clocks(db,owner,entry);
        form.querySelector('[data-local]').textContent='Warehouse · '+label(entry.start,shortDay)+' '+timeLabel(entry)+' '+wh+
          (local?'  /  '+local:'');
      }
      const others=s=>(s.events||[]).filter(item=>!replacing||item!==old);
      const list=[...others(owner),entry];
      const span=editorSpan(form,owner,list);
      const warnings=conflicts({shows:db.shows.map(s=>({...s,events:s===owner?list:others(s)}))})
        .filter(c=>c.rows.some(r=>r.event===entry));
      form.querySelector('[data-conflict]').textContent=warnings.map(c=>{
        const other=c.rows.find(r=>r.event!==entry);
        const issue=c.outsideRental?conflictName(c)+' · ':c.name+' overlaps ';
        return issue+other.show.name+' / '+other.event.title+' · '+label(c.start)+' '+timeLabel(c);
      }).join('\n');
      return {entry,owner,span};
    }
    function update(){
      output.textContent='';
      form.querySelector('[data-local]').textContent='';
      form.querySelector('[data-conflict]').textContent='';
      try{preview()}catch(err){output.textContent=err.message}
    }
    form.onchange=evt=>{
      if(tz&&evt.target===f.clockMode&&!f.allDay.checked){
        const owner=db.shows.find(s=>s.id===f.showId.value);
        const raw=Object.fromEntries(new FormData(form));
        try{
          const before=timeZones({...raw,clockMode:previousMode},db,owner,tz);
          const after=timeZones(raw,db,owner,tz);
          const start=tz.convert(raw.start,before[0],after[0]),end=tz.convert(raw.end,before[1],after[1]);
          f.start.value=start;f.end.value=end;
        }catch{
          // Leave incomplete values editable. Preview explains missing codes.
        }
      }
      if(evt.target===f.allDay){
        const all=f.allDay.checked;
        const start=f.start.value||ui.day,end=f.end.value||start;
        if(all){
          // Date inputs use an inclusive last day. An end exactly at midnight
          // must return to the next day when switching back to timed work.
          timed=valid(start)&&valid(end)&&end>=start?
            {start:clock(start),end:clock(end),midnight:end>start&&clock(end)==='00:00'}:null;
          times(start,end);
        }else{
          const last=timed?.midnight?moveDay(end,1):date(end);
          times(date(start)+'T'+(timed?.start||'08:00'),last+'T'+(timed?.end||'17:00'));
        }
      }
      if(evt.target===f.type){
        if(!f.allDay.checked&&valid(f.start.value)&&f.end.value===shift(f.start.value,kind(previousType)[1])){
          f.end.value=shift(f.start.value,kind(f.type.value)[1]);
        }
        if(f.title.value===kind(previousType)[0])f.title.value=kind(f.type.value)[0];
        previousType=f.type.value;
        labels();
      }
      if(evt.target===f.start&&prev&&f.start.value&&f.end.value){
        const start=f.start.value,all=f.allDay.checked;
        const ms=v=>Date.parse((all?day(v):v)+'Z');
        const d=ms(f.end.value)-ms(prev);
        if(Number.isFinite(d)&&d>=0){
          const end=iso(ms(start)+d);
          f.end.value=all?date(end):end;
        }
      }
      previousMode=f.clockMode?.value||'warehouse';
      prev=f.start.value;
      if(evt.target!==f.expand)update();
    };
    update();
    form.onsubmit=evt=>{
      evt.preventDefault();
      const widen=f.expand?.checked;
      try{
        const {entry,owner,span}=preview();
        if(tz)db.warehouseZone??=tz.warehouse(db);
        entry.id=replacing?old.id:ctx.uid();
        if(replacing)target.events=target.events.filter(item=>item!==old);
        (owner.events??=[]).push(entry);
        if(widen&&span)Object.assign(owner,span);
        ui.day=date(entry.start);ui.type='';ui.q='';
        if(owner!==show)ui.all=true;
        dialog.close();ctx.save(replacing?'Entry updated':'Entry added');
      }catch(err){output.textContent=err.message}
    };
    if(replacing){
      form.querySelector('[data-copy]').onclick=()=>{dialog.close();edit({event:old,show:target},true)};
      form.querySelector('[data-remove]').onclick=()=>{
        dialog.close();
        const del=modal('Delete entry?',`<p>${esc(target.name)} · ${esc(old.title)} · ${label(old.start)} · ${timeLabel(old)}</p>`,'Delete entry');
        del.onsubmit=evt=>{
          evt.preventDefault();target.events=target.events.filter(item=>item!==old);
          dialog.close();ctx.save('Entry deleted');
        };
      };
    }
  }

  function plan(){
    const choices=db.shows.filter(s=>entries([s]).length);
    const form=modal('Schedule template',
      `<p>Add entries to <b>${esc(show.name)}</b>. Choose a sample or reuse a schedule, including its crew, routes and references. Review each booking after copying.</p>
      <div class="cal-fields">
        <label>Start with<select name="source">${option('','Example production day','')}
          ${choices.map(s=>option(s.id,s.name)).join('')}</select></label>
        <label>Show day<input name="anchor" type="date" value="${ui.day}" required></label>
      </div>
      <p class="cal-hint">Dates follow the first show entry or the first activity if there is no show entry. Matching activities are skipped.</p>
      <div class="cal-preview"></div><div data-expand></div>`,'Add entries');
    const f=form.elements,list=form.querySelector('.cal-preview'),output=form.querySelector('output');
    let draft=[];
    const chosen=()=>[...list.querySelectorAll('input:checked')].map(b=>draft[Number(b.value)]);
    function count(){
      const checked=chosen();
      editorSpan(form,show,[...(show.events||[]),...checked]);
      const add=form.querySelector('button[type=submit]');
      add.textContent='Add '+checked.length+(checked.length===1?' entry':' entries');
      add.disabled=!checked.length;
    }
    function preview(){
      const key=e=>JSON.stringify([e.start,e.end,e.type,e.title,e.location||'',e.destination||'',e.people||'',e.vehicle||'',e.reference||'',e.notes||'']);
      const existing=new Set((show.events||[]).map(key));
      try{
        draft=template(f.anchor.value,choices.find(s=>s.id===f.source.value)).filter(e=>!existing.has(key(e)));
        list.innerHTML=draft.map((e,i)=>`<label>
          <input type="checkbox" checked value="${i}"><span>${label(e.start)} · ${timeLabel(e)}</span>
          <b>${esc(e.title)}</b></label>`).join('');
        output.textContent=draft.length?'':'Those entries already exist. Choose another date or schedule.';
      }catch(err){output.textContent=err.message;list.innerHTML='';draft=[]}
      count();
    }
    f.anchor.onchange=preview;f.source.onchange=preview;list.onchange=count;
    form.onsubmit=evt=>{
      evt.preventDefault();
      const additions=chosen();
      if(!additions.length)return;
      if(tz)db.warehouseZone??=tz.warehouse(db);
      const list=[...(show.events||[]),...additions.map(e=>({...e,id:ctx.uid()}))];
      const span=gearSpan(show,list);
      if(f.expand?.checked&&span)Object.assign(show,span);
      show.events=list;
      Object.assign(ui,{day:f.anchor.value,type:'',q:'',view:'agenda',all:false});
      dialog.close();ctx.save('Schedule added. Select an entry to edit the details.');
    };
    preview();
  }
}

// Runs against the unattended fixture only. Exercise real dialog submission,
// multi-day changes, the month grid and the full agenda in the embedded browser.
function review(ctx,container){
  const sampleShow={...ctx.show,events:[]};
  const fixture={...ctx,show:sampleShow,db:{shows:[sampleShow],stock:[]},ui:{},gearConflicts:[],
    save:()=>render(fixture,container)};
  try{
    render(fixture,container);
    return exercise(fixture,container);
  }finally{render(ctx,container)}
}
function exercise(ctx,container){
  const show=ctx.show;
  const $=selector=>{
    const found=container.querySelector(selector);
    if(!found)throw Error('Calendar missing '+selector);
    return found;
  };
  const click=sel=>$(sel).click();
  const submit=()=>click('.cal-dialog button[type=submit]');
  if(!show||show.events?.length||!scheduled(show))throw Error('Calendar QA requires an empty dated show');
  click('.cal-switch [data-cal=agenda]');
  if($('.cal-switch [aria-pressed=true]').dataset.cal!=='agenda')throw Error('Full schedule toggle failed');
  click('.cal-switch [data-cal=month]');
  if($('.cal-switch [aria-pressed=true]').dataset.cal!=='month')throw Error('Month toggle failed');
  click('[data-cal=add]');
  $('.cal-dialog [name=type]').value='truck';
  $('.cal-dialog [name=title]').value='Overnight run';
  $('.cal-dialog [name=vehicle]').value='T-01';
  $('.cal-dialog [name=start]').value=date(show.start)+'T23:30';
  for(const time of ['00:00','01:00']){
    const end=moveDay(show.start,1)+'T'+time;
    $('.cal-dialog [name=end]').value=end;
    click('.cal-dialog [name=allDay]');
    click('.cal-dialog [name=allDay]');
    if($('.cal-dialog [name=start]').value!==date(show.start)+'T23:30'||$('.cal-dialog [name=end]').value!==end)
      throw Error('All-day toggle changed the overnight run');
  }
  submit();
  if(show.events?.length!==1||show.events[0].vehicle!=='T-01')throw Error('Calendar booking failed');
  const jump=$('[data-date]');
  jump.value=moveDay(show.start,1);
  jump.dispatchEvent(new Event('change',{bubbles:true}));
  if(!$('[data-cal=edit]').textContent.includes('Overnight run'))throw Error('Calendar continuation missing');
  click('[data-cal=edit]');
  $('.cal-dialog [name=title]').value='Airport transfer';submit();
  if(show.events.length!==1||show.events[0].title!=='Airport transfer')throw Error('Calendar edit failed');
  click('[data-cal=edit]');click('[data-remove]');submit();
  if(show.events.length)throw Error('Calendar removal failed');
  click('[data-cal=plan]');submit();
  if(show.events.length!==sample.length||container.querySelectorAll('[data-cal=edit]').length!==sample.length)
    throw Error('Calendar template failed');
  click('[data-cal=month]');
  return true;
}
const api={render,review,conflicts,entries,gearSpan,buildEntry,entryWithZone,template,csvRows,intersects};
root.TSAVCalendar=api;
if(typeof module!=='undefined')module.exports=api;
})(typeof window==='undefined'?globalThis:window);

