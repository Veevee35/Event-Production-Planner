// Local workspace preferences contain only UI keys, sizes and roles.
(function(root){
'use strict';
const modes={
 Design:['builder65 tour64 venues64 rider64 book65','floor inventory overview impact analysis'],
 Engineering:['trace network comms lipsync ndi65 outputs65','engineering power rigging coverage cable pa'],
 Management:['calendar critical65 roster budget predict65 margin64','impact inventory crew overview'],
 Deployment:['ready picking fleet loadin labels mobile','truck cable crew inventory floor'],
 Live:['caller comms director65 graphics65 outputs65 server','crew engineering cable impact']
};
const roles={
 'All departments':['Management','',''],
 'Director':['Live','caller director65 comms roster critical65','crew overview'],
 'Lighting designer':['Engineering','network trace labels caller','engineering power rigging'],
 'Audio engineer':['Engineering','trace comms returns lipsync','coverage pa cable'],
 'Video engineer':['Engineering','ndi65 outputs65 graphics65 stream65 network','engineering cable power'],
 'Project manager':['Management','critical65 tour64 predict65 roster proposals','impact inventory crew'],
 'Warehouse technician':['Deployment','inventory picking assets kits seals','truck inventory cable']
};
function rank(rows,q){
 const terms=q.toLowerCase().trim().split(/\s+/);
 return rows.map(r=>{const a=r.name.toLowerCase(),b=a+' '+r.type.toLowerCase()+' '+(r.hint||'').toLowerCase();return {r,s:terms.every(t=>b.includes(t))?terms.reduce((n,t)=>n+(a.startsWith(t)?8:a.includes(t)?4:1),0):0}})
 .filter(x=>x.s).sort((a,b)=>b.s-a.s).slice(0,60).map(x=>x.r);
}
function shifted(keys,index,position){
 const out=keys.slice();if(index>=0&&position>=0&&index<keys.length&&position<keys.length)out.splice(position,0,out.splice(index,1)[0]);return out
}
let view,active,ctx,tools,bar,def,prefs={mode:'Management',role:'All departments',layouts:{}},dlg,coach,spot,ro,channel,disconnect=false;
const esc=x=>ctx.esc(String(x??'')),d=root.document,button=(id,text)=>'<button type="button" data-w65="'+esc(id)+'">'+esc(text)+'</button>';
function native(data){return view==='desk'?ctx.call('studio65',data):ctx.studio65(data)}
const all=()=>Object.keys(tools);
function keys(){
 const from=modes[prefs.mode][view==='desk'?0:1], role=roles[prefs.role][view==='desk'?1:2];
 return [...new Set((role+' '+from).split(' ').filter(k=>tools[k]))]
}
function chosen(){return view+'-'+prefs.role+'-'+prefs.mode}
function layout(){
 const key=chosen();
 if(!prefs.layouts[key])prefs.layouts[key]={cards:keys(),sizes:{}};
 return prefs.layouts[key];
}
async function remember(){
 const data=JSON.stringify(prefs);
 try{localStorage.setItem('planner-workspace65',data)}catch{}
 try{const r=await native({op:'remember',data});if(r.ok===false)ctx.toast(r.message)}catch{}
 channel?.postMessage({preferences:prefs})
}
function read(p){
 if(p&&Object.hasOwn(modes,p.mode)&&Object.hasOwn(roles,p.role)&&typeof p.layouts==='object'&&p.layouts){
  prefs=p;renderBar()
 }
}
function renderBar(){
 const pills=keys().slice(0,3).map(k=>button('go-'+k,tools[k])).join('');
 bar.innerHTML='<div class="w65modes">'+Object.keys(modes).map(k=>'<button type="button" data-w65="mode-'+k+'" aria-pressed="'+(k===prefs.mode)+'">'+k+'</button>').join('')+'</div><div class="w65pins">'+pills+'</div><div class="w65links">'+button('home',prefs.role==='All departments'?'Dashboard':prefs.role)+' '+button('find','Search · Ctrl K')+(view==='planner'?button('studio','Design studio'):'')+button('help','Guide')+button('library','Lessons')+'</div>';
}
function close(){
 ro?.disconnect();ro=null;
 if(dlg){dlg.close();dlg.remove();dlg=null}
}
function dialog(title,kind=''){
 close();endGuide();dlg=d.createElement('dialog');dlg.className='workspace65 '+kind;
 dlg.setAttribute('aria-label',title);
 dlg.innerHTML='<header><div><small>EVENT PRODUCTION PLANNER</small><h2>'+esc(title)+'</h2></div>'+button('close','Close')+'</header><div class="w65body"></div>';
 d.body.append(dlg);dlg.querySelector('button').onclick=close;dlg.oncancel=e=>{e.preventDefault();close()};dlg.showModal();
 return dlg.querySelector('.w65body');
}
function jump(k){close();endGuide();ctx.go(k)}
function records(){
 const rows=all().map(k=>({name:tools[k],type:view==='desk'?'Operations':'Show Planner',key:k,hint:k.replace(/\d+$/,'')}));
 const add=(name,type,key,show='',hint='')=>{if(name&&typeof name==='string')rows.push({name:name.slice(0,150),type,key,show,hint:String(hint).slice(0,150)})};
 if(view==='desk'){
  for(const s of ctx.db.shows){
   add(s.name,'Booking','calendar',s.id,s.venue);
   for(const t of s.events||[])add(t.title,'Event · '+s.name,'calendar',s.id);
   for(const r of [s.roster,s.crew,s.production?.crew,s.roster?.members])if(Array.isArray(r))for(const person of r)add(person?.name||person?.person,'Crew · '+s.name,'roster',s.id,person?.role);
   for(const c of [s.production?.cables,s.fleet?.lines,s.lines,s.cable?.runs,s.cable?.lines])if(Array.isArray(c))for(const line of c)add(line?.label||line?.name||line?.id,'Cable · '+s.name,'trace',s.id,[line.id,line.media,line.from,line.to].filter(Boolean).join(' '));
  }
  for(const t of ctx.db.stock)add(t.name,'Stock · '+t.category,'inventory','',t.key);
  for(const t of ctx.db.venues64||[])add(t.name,'Venue','venues64');
  for(const r of [ctx.db.people,ctx.db.roster,ctx.db.crew])if(Array.isArray(r))for(const person of r)add(person?.name,'Crew','roster','',person?.role);
 }else{
  for(const t of ctx.scene.devices)add(t.name,'Room equipment','inventory','',t.model);
  const c=ctx.state.cable;
  for(const t of c?.runs||[])add(t.label||t.name||t.id,'Cable','cable','',t.type);
 }
 for(const [id,l] of Object.entries(root.TSAVGuide65||{}))add(l.title,'Lesson','lesson:'+id,'',l.hint);
 return rows;
}
function openRecord(r){
 close();if(r.key.startsWith('lesson:'))return guide(r.key.slice(7));
 if(r.show&&view==='desk')ctx.select(r.show);
 if(r.key==='trace'&&r.show&&ctx.trace)ctx.trace(r.hint.split(' ')[0]||r.name);else ctx.go(r.key);
 requestAnimationFrame(()=>{
  const target=[...d.querySelectorAll('main tr,main article, main li, #desk tr, #desk article, #desk li')].find(el=>el.textContent.toLowerCase().includes(r.name.toLowerCase()));
  if(target){target.scrollIntoView({block:'center'});target.classList.add('w65spot');setTimeout(()=>target.classList.remove('w65spot'),2400)}
 })
}
function search(){
 const el=dialog('Search this production','w65find');
 el.innerHTML='<input type="search" placeholder="Try a crew member, cable, tool or booking" aria-label="Find a tool or record"><div class="w65results"></div><footer>'+button('other',view==='desk'?'Open Show Planner':'Search Operations')+' '+button('settings','Workspace settings')+'</footer>';
 const field=el.querySelector('input'),results=el.querySelector('.w65results');
 let i=0,current=[],cached=records(),remote=[];
 const show=()=>{
   i=0;current=rank(cached.concat(remote),field.value);
   results.innerHTML=current.map((r,n)=>'<button type="button" data-index="'+n+'"><span>'+esc(r.name)+'</span><small>'+esc(r.type)+'</small></button>').join('')||'<p>No matches. Try a shorter search or open the other window.</p>';
   mark()
 };
 function mark(){[...results.children].forEach((b,n)=>b.classList.toggle('w65sel',n===i));results.children[i]?.scrollIntoView({block:'nearest'})}
 function pick(){const r=current[i];if(!r)return;if(!r.remote)return openRecord(r);close();channel.postMessage({open:r,to:r.remote})}
 results.onclick=e=>{const b=e.target.closest('button');if(b){i=Number(b.dataset.index);pick()}};
 field.oninput=()=>{remote=[];show();channel?.postMessage({q:field.value,from:view})};
 field.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();pick()}else if(e.key==='ArrowDown'||e.key==='ArrowUp'){e.preventDefault();i=Math.max(0,Math.min(current.length-1,i+(e.key==='ArrowUp'?-1:1)));mark()}};
 el.querySelector('[data-w65=other]').onclick=()=>{close();native({op:view==='desk'?'planner':'operations'}).catch(e=>ctx.toast(e.message))};
 el.querySelector('[data-w65=settings]').onclick=home;
 el.answer=m=>{if(m.q===field.value){remote=m.rows;show()}};
 show();field.focus();
}
function summary(k){
 const s=ctx.show;
 const rows={calendar:[ctx.db?.shows.length,'bookings'],inventory:[ctx.db?.stock.length??ctx.scene?.devices?.length,'products'],crew:[ctx.state?.crew?.length,'crew'],roster:[ctx.db?.people?.length,'people'],ready:[s?.production?.tasks?.filter(t=>!t.done).length,'tasks open'],rider64:[s?.rider64?.length,'requirements'],tour64:[ctx.db?.tours64?.length,'tours'],venues64:[ctx.db?.venues64?.length,'venues'],caller:[s?.events?.length,'events'],critical65:[s?.critical65?.tasks?.length,'activities'],margin64:[s?.scenarios64?.length,'options'],cable:[ctx.state?.cable?.runs?.length,'runs'],server:[ctx.session?'Online':'Local','workspace']};
 return rows[k]&&rows[k][0]!=null?rows[k].join(' '):(root.TSAVGuide65?.[alias(k)]?.title||'Open tool')
}
function home(){
 const el=dialog(prefs.mode+' dashboard');
 function draw(){
  ro?.disconnect();const l=layout(),cards=l.cards.filter(x=>tools[x]);
  el.innerHTML='<div class="w65controls"><label>Role <select aria-label="Workspace role">'+Object.keys(roles).map(x=>'<option '+(prefs.role===x?'selected':'')+'>'+x+'</option>').join('')+'</select></label><select aria-label="Add tool"><option value="">Add a widget…</option>'+all().filter(k=>!cards.includes(k)).map(k=>'<option value="'+k+'">'+esc(tools[k])+'</option>').join('')+'</select>'+button('reset','Reset widgets')+'</div><p>Drag a card to reorder it. Resize from the lower corner. Each role and mode has its own layout.</p><div class="w65cards">'+cards.map((k,i)=>{
   const z=l.sizes[k]||[235,119];
   return '<article draggable="true" data-card="'+i+'" style="width:'+Number(z[0])+'px;height:'+Number(z[1])+'px"><div>'+button('remove','×')+'<small>&#x283f; &nbsp; '+String(i+1).padStart(2,'0')+'</small></div><button data-w65="open">'+esc(tools[k])+'</button><p>'+esc(summary(k))+'</p></article>'
  }).join('')+'</div><footer>'+button('saveLayout','Save desk layout')+button('restoreLayout','Restore desk layout')+'<span role="status"></span></footer>';
  const [role,more]=el.querySelectorAll('select');
  role.onchange=()=>{prefs.role=role.value;prefs.mode=roles[prefs.role][0];remember();renderBar();home()};
  more.onchange=()=>{if(more.value){l.cards.push(more.value);remember();draw()}};
  let drag,timer;
  ro=new ResizeObserver(entries=>{for(const {target:t} of entries)if(t.isConnected&&t.offsetWidth)l.sizes[cards[+t.dataset.card]]=[t.offsetWidth,t.offsetHeight];clearTimeout(timer);timer=setTimeout(remember,300)});
  el.querySelectorAll('article').forEach((a,i)=>{
   a.ondragstart=e=>{drag=i;e.dataTransfer.setData('text/plain',cards[i])};
   a.ondragover=e=>e.preventDefault();
   a.ondrop=e=>{e.preventDefault();if(drag!=null){l.cards=shifted(cards,drag,i);remember();draw()}};
   ro.observe(a);
   a.querySelector('[data-w65=open]').onclick=()=>jump(cards[i]);
   a.querySelector('[data-w65=remove]').onclick=()=>{l.cards=cards.filter(k=>k!==cards[i]);remember();draw()}
  });
  el.querySelector('[data-w65=reset]').onclick=()=>{delete prefs.layouts[chosen()];remember();draw()};
  for(const op of ['saveLayout','restoreLayout'])el.querySelector('[data-w65='+op+']').onclick=async()=>{
    const msg=el.querySelector('[role=status]');try{const result=await native({op});msg.textContent=result.message||'Use the packaged Windows desk.'}catch{msg.textContent='Open the Windows desk to store native windows.'}
  }
 }
 draw()
}
function alias(k){return view==='planner'?({overview:'inventory',cable:'cables',pa:'audio',analysis:'checks'}[k]||k):(k==='inventory'?'stock':k==='join69'?'crew69':k)}
function endGuide(){spot?.classList.remove('w65spot');spot=null;coach?.remove();coach=null}
function library(){
 const list=root.TSAVGuide65,dir=root.TSAVLibrary66;
 if(!dir||!list)return search();
 const el=dialog('Tutorial library','w65find w65library');
 el.innerHTML='<div class="w65first"><small>FIRST EVENT &nbsp; / &nbsp; 500 SEATS</small><h3>Build a corporate opening</h3><p>Choose <b>Build &gt; First event</b> in the Windows app. Follow the highlights in Advanced start, Light Show and the video switcher.</p>'+button('read-opening66','Opening walkthrough')+button('read-patterns66','Test screens & LED ports')+'</div>'+
  '<div class="w65controls">'+button('topics','All topics')+button('paths','Guided paths')+'<input type="search" aria-label="Find lessons" placeholder="Search every lesson" autocomplete="off"></div><p role="status"></p><div class="w65shelf"></div>';
 const field=el.querySelector('input'),shelf=el.querySelector('.w65shelf'),status=el.querySelector('[role=status]');
 const index=new Map(Object.entries(list).map(([id,l])=>[id,[l.hint,l.check,...l.steps.map(s=>s.title+' '+s.body)].join(' ').toLowerCase()]));
 const bestFirst=(a,b)=>b.score-a.score;
 let paths=false;
 function draw(){
  const words=field.value.toLowerCase().trim().replace(/^lessons?\s+/,'').split(/\s+/).filter(Boolean);
  field.placeholder=paths?'Filter guided paths':'Search every lesson';
  field.setAttribute('aria-label',field.placeholder);
  const groups=paths?dir.routes.map(([name,ids,key])=>({name,ids,key})):dir.topics;
  let found=0;
  for(const k of ['topics','paths'])el.querySelector('[data-w65='+k+']').setAttribute('aria-pressed',(k==='paths')===paths);
  shelf.innerHTML=groups.map(({name,ids,key})=>{
   const rows=ids.map((id,i)=>{
    const l=list[id],title=l.title.toLowerCase();
    const text=name.toLowerCase()+' '+index.get(id);
    if(!words.every(w=>title.includes(w)||text.includes(w)))return null;
    found++;
    const score=words.filter(w=>title.includes(w)).length+(words.length&&title.includes(words.join(' '))?2:0);
    const html=button('read-'+id+(paths?'-'+key:''),(paths?(i+1)+'. ':'')+l.title);
    return {score,html}
   }).filter(Boolean);
   if(!rows.length)return null;
   if(!paths)rows.sort(bestFirst);
   const html='<details'+(words.length?' open':'')+'><summary>'+esc(name)+' <small>'+rows.length+'</small></summary>'+rows.map(r=>r.html).join('')+'</details>';
   return {score:Math.max(...rows.map(r=>r.score)),html}
  }).filter(Boolean).sort(bestFirst).map(g=>g.html).join('');
  status.textContent=found?(paths?'Choose a task and start at any lesson.':'Browse '+found+(found===1?' lesson':' lessons')+' by topic.'):'No matches. Try a shorter search.';
 }
 el.onclick=e=>{
  const key=e.target.dataset.w65;
  if(key==='topics'||key==='paths'){paths=key==='paths';draw()}
  if(key?.startsWith('read-')){
   const [,id,path]=key.split('-');
   guide(id,dir.routes.find(r=>r[2]===path))
  }
 };
 field.oninput=draw;
 field.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();shelf.querySelector('button')?.click()}};
 draw();field.focus({preventScroll:true})
}
function guide(id,path,fromEnd=false){
 const lessons=root.TSAVGuide65||{},l=lessons[id]||lessons.workspace;
 if(!l)return ctx.toast('The guide did not load. Reopen the application.');
 close();endGuide();let n=fromEnd?l.steps.length-1:0;
 const route=path?.[1]||[],position=route.indexOf(id),prior=route[position-1],after=route[position+1];
 coach=d.createElement('aside');coach.className='w65coach';coach.tabIndex=-1;coach.setAttribute('aria-live','polite');coach.setAttribute('aria-label','Interactive lesson');
 d.body.append(coach);
 function step(){
  spot?.classList.remove('w65spot');
  const row=l.steps[n],phrases=Array.from(row.body.matchAll(/\*\*([^*]+)\*\*/g),m=>m[1]).flatMap(x=>x.split(' > '));
  const labels=[...d.querySelectorAll('button,summary,label,th,h2,h3')].filter(x=>!coach.contains(x)&&x.offsetWidth);
  const match=(a,b)=>a.trim().toLowerCase()===b.trim().toLowerCase();
  spot=phrases.map(p=>labels.find(x=>match(x.textContent,p))).find(Boolean)||
    labels.find(x=>match(x.textContent,tools[active]||''))||bar;
  spot.classList.add('w65spot');spot.scrollIntoView({block:'nearest'});
  coach.innerHTML='<div><small>STEP '+(n+1)+' / '+l.steps.length+'</small>'+button('end','Close')+'</div>'+(path?'<small>'+esc(path[0])+' · '+(position+1)+' / '+route.length+'</small>':'')+'<h3>'+esc(l.title)+'</h3><h4>'+esc(row.title)+'</h4><p>'+esc(row.body).replace(/\*\*([^*]+)\*\*/g,'<b>$1</b>').replace(new RegExp('\u0060([^\u0060]+)\u0060','g'),'<code>$1</code>')+'</p>'+(n+1===l.steps.length?'<p>'+esc(l.check)+'</p>':'')+'<div>'+button('back','Back')+button('more','All lessons')+button('next',n+1===l.steps.length?(after?'Next lesson':'Finish'):'Next')+'</div>';
  coach.querySelector('[data-w65=back]').disabled=!n&&!prior;
  coach.scrollTop=0;coach.focus({preventScroll:true});
  const pos=spot.getBoundingClientRect();coach.classList.toggle('left',pos.right>innerWidth-395&&pos.top>innerHeight-490)
 }
 coach.onclick=e=>{
  switch(e.target.dataset.w65){
   case 'end':endGuide();break;
   case 'more':library();break;
   case 'next':if(++n<l.steps.length)step();else if(after)guide(after,path);else endGuide();break;
   case 'back':if(n){n--;step()}else if(prior)guide(prior,path,true);break;
  }
 };
 step();
}
function mount(c,v,k,t){
 ctx=c;active=k;view=v;
 if(bar)return;
 tools=t||Object.fromEntries([...d.querySelectorAll('.ops-pages button[id]')].map(b=>[b.id==='openTeam'?'team':b.id,b.textContent.trim()]));
 if(v==='desk')Object.assign(tools,{team:'Team sync',crew69:'Crew',join69:'Join crew server'});
 if(v==='planner')prefs.mode='Design';
 bar=d.createElement('div');bar.className='workbar65';
 d.querySelector(v==='planner'?'#mast':'.ops-bar').after(bar);
 bar.onclick=e=>{
  const id=e.target.closest('button')?.dataset.w65||'';
  if(id.startsWith('mode-')){prefs.mode=id.slice(5);remember();renderBar();home()}
  if(id.startsWith('go-'))jump(id.slice(3));
  if(id==='find')search();if(id==='library')library();if(id==='help')guide(alias(active));if(id==='home')home();
  if(id==='studio'){endGuide();root.TSAVStudio65?.open(ctx,guide)}
 };
 renderBar();
 try{read(JSON.parse(localStorage.getItem('planner-workspace65')))}catch{}
 native({op:'profile'}).then(r=>{if(r.data)read(JSON.parse(r.data))}).catch(()=>{});
 d.addEventListener('keydown',e=>{if(e.ctrlKey&&e.key.toLowerCase()==='k'&&!d.querySelector('dialog[open]:not(.workspace65)')){e.preventDefault();search()}if(e.key==='Escape')endGuide()});
 if(root.BroadcastChannel)try{
   channel=new BroadcastChannel('workspace65-'+location.hash.slice(1).split('!')[0]);
   channel.onmessage=({data:m})=>{
    if(m.preferences)return read(m.preferences);
    if(m.q!=null&&m.from!==view&&!m.rows&&m.q.trim())return channel.postMessage({q:m.q,rows:rank(records().filter(x=>!x.key.startsWith('lesson:')),m.q).map(x=>({...x,remote:view}))});
    if(m.rows)dlg?.querySelector('.w65body')?.answer?.(m);
    if(m.open&&m.to===view){openRecord(m.open);window.focus()}
   }
 }catch{}
 if(v==='desk'&&location.hash.endsWith('!search65'))search();
}
root.TSAVWorkspace65={mount,search,rank,shifted,guide,roles,modes};
if(typeof module!=='undefined')module.exports=root.TSAVWorkspace65;
})(globalThis);
