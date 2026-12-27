// Shared operations use optimistic revisions over a file server. Room files,
// mail settings and which show is selected remain local to each operator.
(function(root){
'use strict';
// Replayed changes share unchanged subtrees with the base. Do not serialize
// the entire booking for every comparison, especially on repeated retries.
function same(a,b){
  if(a===b)return true;
  if(!a||!b||typeof a!=='object'||typeof b!=='object'||Array.isArray(a)!==Array.isArray(b))return false;
  if(Array.isArray(a)){
    if(a.length!==b.length)return false;
    for(let i=0;i<a.length;i++)if(!same(a[i],b[i]))return false;
    return true;
  }
  const keys=Object.keys(a);
  return keys.length===Object.keys(b).length&&keys.every(k=>Object.hasOwn(b,k)&&same(a[k],b[k]));
}
const object=x=>x!=null&&typeof x==='object'&&!Array.isArray(x);
// Separate bookings merge independently, but a warehouse unit is shared.
// A shortage knowingly entered by an operator can be planned for cross-rental.
// A *new* shortage produced only by combining concurrent pulls must stop
// before writing. Check the quantities for each show, not just total demand.
function checkSharedHolds(latest,local,combined){
  if(!Array.isArray(combined.shows)||!Array.isArray(combined.stock))return;
  const claims=new Map();
  for(const s of combined.shows)for(const h of s.logistics?.holds||[]){
    if(!['Held','Confirmed'].includes(h.status))continue;
    if(!claims.has(h.key))claims.set(h.key,new Set());
    claims.get(h.key).add(s.id);
  }
  const booking=root.TSAVBooking||require('./booking.js');
  const now=booking.warehouseTime(combined);
  const relevant=db=>Array.isArray(db?.shows)&&Array.isArray(db.stock)?booking.analyze(db,undefined,now).issues:[];
  const issues=relevant(combined);
  if(!issues.length)return;
  // An unrelated edit must still be able to save when an existing shortage
  // already needs attention. Only reject a new or increased commitment.
  const prior=relevant(latest),mine=relevant(local);
  for(const c of issues){
    const covered=p=>p.key===c.key&&p.start<=c.start&&p.end>=c.end&&p.demand>=c.demand&&
        (p.available===null||c.available!==null&&p.available<=c.available)&&c.ids.every((id,i)=>p.units[p.ids.indexOf(id)]>=c.units[i]);
    if(prior.some(covered))continue;
    if(!c.ids.some(id=>claims.get(c.key)?.has(id))){
      if(mine.some(covered))continue;
      const names=combined.shows.filter(s=>c.ids.includes(s.id)).map(s=>s.name).join(', ');
      throw Object.assign(Error('Shared stock changed for '+c.name+' from '+c.start.replace('T',' ')+' to '+c.end.replace('T',' ')+
        ' ('+names+'). '+c.demand+' requested, '+(c.available??'unknown')+' available. Export your copy, reload, then adjust the pull, queue a hold or confirm a rental.'),{status:409});
    }
    throw Object.assign(Error('Shared stock changed for '+c.name+'. Export your working copy, reload and check the hold queue before retrying.'),{status:409});
  }
}
function merge(base,local,remote,path='operations',resolve){
  if(same(local,base))return remote;
  if(same(remote,base)||same(local,remote))return local;
  const conflict=(a=base,b=local,c=remote,where=path)=>{if(resolve)return resolve(a,b,c,where);throw Object.assign(Error('Both operators edited '+path+'. Export your working copy before reloading the shared version.'),{status:409})};
  if(path==='operations.selected')return local;
  if(Array.isArray(local)&&Array.isArray(remote)&&(base===undefined||Array.isArray(base))){
    const lists=[base||[],local,remote];
    // Reservation keys are product IDs. Other entity collections use their
    // record ID. Ordered primitives and transaction histories are atomic.
    const key=path.endsWith('.stock')||path.endsWith('.items')?'key':'id';
    if(!lists.every(list=>list.every(o=>object(o)&&typeof o[key]==='string'&&o[key])&&new Set(list.map(o=>o[key])).size===list.length))return conflict();
    const [b,l,r]=lists.map(list=>new Map(list.map(x=>[x[key],x])));
    if(path.endsWith('.outbox')){
      const added=new Set(local.filter(row=>!b.has(row.id)).map(row=>row.member));
      if(remote.some(row=>!b.has(row.id)&&added.has(row.member)))return conflict();
    }
    const order=m=>[...m.keys()].filter(k=>l.has(k)&&r.has(k)&&b.has(k));
    if(!same(order(b),order(l))&&!same(order(b),order(r))&&!same(order(l),order(r)))return conflict();
    const ids=new Set(same(order(b),order(l))?[...r.keys(),...l.keys()]:[...l.keys(),...r.keys()]);
    return [...ids].map(k=>{
      const old=b.get(k),a=l.get(k),other=r.get(k);
      if(same(old,a))return other;
      if(same(old,other)||same(a,other))return a;
      if(!old||!a||!other||path.endsWith('.assets')||path.endsWith('.outbox')){
        if(resolve)return resolve(old,a,other,path+' ['+k+']');
        return conflict();
      }
      return merge(old,a,other,path+' ['+(a.name||a.title||k)+']',resolve);
    }).filter(x=>x!==undefined);
  }
  if(object(local)&&object(remote)&&(base===undefined||object(base))){
    const out=[];
    for(const key of new Set([...Object.keys(local),...Object.keys(remote)])){
      const value=merge(base?.[key],local[key],remote[key],path+'.'+key,resolve);
      if(value!==undefined)out.push([key,value]);
    }
    const combined=Object.fromEntries(out);
    if(path==='operations')checkSharedHolds(remote,local,combined);
    return combined;
  }
  return conflict();
}
const delay=ms=>new Promise(r=>setTimeout(r,ms));
async function job(call,request){
  if(request.action==='server'||String(request.id||'').startsWith('server:'))return root.TSAVServer.job(request);
  const reply=await call('desk/team',request);
  if(!reply.job)return reply;
  for(let n=0;n<335;n++){
    await delay(n<5?35:200);
    const next=await call('desk/team',{action:'result',id:reply.job});
    if(!next.pending)return next.value;
  }
  throw Error('No reply from Windows. Verify the shared file or mail server before retrying.');
}
async function write(call,id,tag,db,base,validate,ticket){
  const server=id.startsWith('server:'),attempts=server?24:4;
  let merged=db,previous=base;
  for(let i=0;i<attempts;i++){
    const revision=server?{ticket,base:previous}:{};
    try{
      const result=await job(call,{action:'save',id,tag,db:validate(merged),...revision});
      return {...result,db:merged};
    }catch(error){
      if(error.status!==409||i+1===attempts)throw error;
      // Desks commonly submit on the same cue. Stagger re-reads rather than
      // repeatedly racing every other desk for the same next revision.
      if(server)await delay(10+Math.random()*Math.min(450,50*2**i));
      const latest=await job(call,{action:'load',id,...revision});
      if(server&&latest.tag===tag)throw error;
      previous=validate(latest.db);
      // Always merge against the operator's original snapshot. A competing
      // change seen on retry one is never treated as this operator's edit.
      merged=merge(base,db,previous);
      tag=latest.tag;ticket=latest.ticket;
      // Includes a save whose acknowledgment was lost in transit.
      if(server&&same(merged,previous))return {tag,ticket,db:previous};
    }
  }
}
function validate(db){
  for(const s of db.shows)if(s.outbox!=null){
    if(!Array.isArray(s.outbox)||new Set(s.outbox.map(m=>m.id)).size!==s.outbox.length||
      s.outbox.some(m=>!m.id||!['sending','sent','failed','uncertain'].includes(m.state)||!['id','at','to','member','kind','subject'].every(k=>typeof m[k]==='string')))throw Error('Invalid crew delivery history.');
  }
}
function render(ctx,work,page){
  if(page==='messages')return messages(ctx,work);
  const {esc,db,session}=ctx;
  const where=session?'Team workspace':'Local workspace';
  work.innerHTML='<div class="op-title"><div><h2>Team sync</h2><p>Share show operations across computers on the same file server.</p></div></div>'+
    '<div class="op-split"><article class="op-card"><h3>'+where+'</h3><p class="tm-path">'+esc(session?.path||'TSAV Projects / Operations on this PC')+'</p>'+
    '<p>'+db.shows.length+' bookings · '+db.stock.length+' products · '+(db.assets||[]).length+' tagged units</p>'+
    (session?'<p>Checking for changes automatically. Changes wait while you edit a form. Separate edits merge on save.</p><div class="row"><button data-team="check" class="primary">Check now</button><button data-team="leave">Return to local</button></div>':
      '<div class="row"><button class="primary" data-team="choose">Join workspace</button><button data-team="new">Create shared copy</button></div>')+
    '</article><article class="op-card"><h3>Connect your shop and office</h3><ol><li>Create a copy in a restricted shared Windows folder with read and write access for your team.</li><li>On each PC open Team sync and join the same .planner-team file. Rejoin after restarting Planner.</li><li>Use Files &amp; exports to back up shared work. Returning to local brings back this PC’s original database.</li></ol></article></div>'+
    '<article class="op-card"><h3>What your team can see</h3><p>All bookings, pay rates, contacts, stock, scans, schedules and production snapshots in this workspace are editable by everyone with folder access. Mail credentials and 3D project files stay on this PC. Refresh linked designs from the PC with the original room.</p><p>Use a Windows or SMB file server with locking. Cloud sync folders can create conflicting copies. Everyone should run the same Planner version.</p></article>';
  work.onclick=e=>{
    const action=e.target.closest('[data-team]')?.dataset.team;if(!action)return;
    if(action==='check'){ctx.list().then(()=>ctx.toast('Checked shared workspace.')).catch(e=>ctx.toast(e.message));return}
    const [title,body,button]=action==='new'?['Create shared copy?','Copy all bookings, contact information, finances and warehouse data into a new shared file. Select a trusted folder and a new filename. Your local data stays here.','Choose location']:
      action==='leave'?['Return to local?','Changes saved to the shared file stay there. You will see this PC’s own schedule and warehouse.','Return to local']:
      ['Join a workspace?','Choose a trusted .planner-team file. You will edit that database until you disconnect or restart. Your local bookings stay separate.','Choose file'];
    ctx.openDialog(title,'<p>'+esc(body)+'</p>',button,async()=>{await ctx.connect(action);document.getElementById('modal').close()});
  };
}

const email=s=>typeof s==='string'&&/^[^\s,;<>@]+@[^\s,;<>@]+$/.test(s);
let settings=null,busy=false,auto=null;
function compose(ctx,s,m,kind){
  const to=(m.contact||'').trim();
  if(!email(to))throw Error('Enter one email address in Crew for '+m.name+'.');
  if(m.status==='declined'||m.availability==='unavailable')throw Error('This member declined or is unavailable.');
  const p=root.TSAVRoster.packet(ctx.db,s,m);
  const assigned=p.events.length||p.tasks.length;
  if(kind==='Receipt'&&(!p.issued||p.acknowledged))throw Error('Issue a current packet before requesting receipt.');
  if(kind==='Schedule'&&!assigned&&!p.changed)throw Error('No assignments to issue.');
  const rev=assigned||p.changed?' R'+p.revision:'';
  const heading=kind==='Invitation'?'Crew invitation':kind==='Schedule'?'Updated schedule':'Please confirm receipt';
  const subject=(heading+' · '+s.name+rev).replace(/[\r\n]/g,' ').slice(0,235);
  const lines=['Hello '+m.name+',','',s.name,[s.venue,m.role].filter(Boolean).join(' · ')];
  if(kind==='Invitation')lines.push('Please reply with your availability and whether you accept this assignment.');
  if(kind==='Schedule')lines.push('This schedule replaces the previous version. Please reply to confirm receipt of'+rev+'.');
  if(kind==='Receipt')lines.push('Please reply to confirm you received the current schedule'+rev+'.');
  lines.push('','Warehouse time · '+p.warehouse,'Venue · '+p.venueZone);
  if(!assigned)lines.push(p.changed?'Your previous activities and tasks have been removed.':'Assignments to follow.');
  for(const e of p.events)lines.push('',[e.start.replace('T',' '),e.end!==e.start&&e.end.replace('T',' '),e.title].filter(Boolean).join(' — '),
    [e.clocks,e.location,e.destination,e.vehicle,e.reference,e.notes].filter(Boolean).join(' · '));
  if(p.tasks.length)lines.push('','Assignments',...p.tasks.map(t=>[t.name,t.department,t.due].filter(Boolean).join(' · ')));
  return {to,subject,text:lines.join('\r\n'),calendar:p.events.length?ctx.ics(root.TSAVRoster.personalCalendar(s,m,p),new Date(),ctx.db):'',
    member:m.id,kind,snapshot:p.snapshot,revision:p.revision,assigned:!!assigned};
}
function suggested(ctx,s,m){
  const p=root.TSAVRoster.packet(ctx.db,s,m);
  if(m.status==='pending')return 'Invitation';
  if(p.changed||(!p.issued&&(p.events.length||p.tasks.length)))return 'Schedule';
  if(p.issued&&!p.acknowledged)return 'Receipt';
  return '';
}
function setup(ctx){
  const a=settings||{},e=ctx.esc;
  ctx.openDialog('Outgoing mail','<p>Use a server that supports SMTP with STARTTLS. Login details stay in this window until cleared or the app exits. For a relay leave both login fields empty.</p>'+
    '<label>From address<input type="email" required name="from" value="'+e(a.from)+'"></label>'+
    '<div class="ops-two"><label>SMTP host<input name="host" required maxlength="200" value="'+e(a.host)+'"></label><label>Port<input name="port" type="number" min="1" max="65535" required value="'+(a.port||587)+'"></label></div>'+
    '<label>Login<input name="username" autocomplete="off" value="'+e(a.username)+'"></label><label>App password<input type="password" name="password" autocomplete="new-password"></label>'+
    '<p>Messages go to one address at a time. No contact list is attached. Review the recipients and schedule before sending.</p>','Use for this session',v=>{
      if(!/^[a-zA-Z0-9.-]+$/.test(v.host)||!email(v.from)||!!v.username!==!!v.password)throw Error('Check server, sender and login details.');
      auto=null;settings={...v,port:+v.port};document.getElementById('modal').close();document.getElementById('modal').replaceChildren();ctx.go('messages');
    });
}
function record(m,p,sent,at){
  if(sent.kind==='Invitation'&&m.status==='pending'){m.status='invited';m.statusAt=at}
  if(sent.kind!=='Receipt'&&p.snapshot===sent.snapshot){
    if(sent.assigned)root.TSAVRoster.issue(m,p,at);
    else if(p.changed)Object.assign(m,{revision:p.revision,issued:p.snapshot,issuedAt:at,ackAt:''});
  }
  (m.history??=[]).push({action:sent.kind+' emailed to '+sent.to,date:at});
}
async function deliver(ctx,sid,batch,progress){
  if(busy||!settings)throw Error('Check outgoing mail settings and wait for active deliveries.');
  busy=true;
  try{
    for(const [i,mail] of batch.entries()){
      progress('Preparing '+(i+1)+' of '+batch.length);
      const current=()=>ctx.db.shows.find(x=>x.id===sid);
      const person=()=>current()?.roster?.find(x=>x.id===mail.member);
      const check=()=>{
        const m=person(),v=m&&compose(ctx,current(),m,mail.kind);
        if(!v||v.to!==mail.to||v.snapshot!==mail.snapshot||v.subject!==mail.subject)throw Error('Recipient or instructions changed. Review again.');
      };
      check();
      const s=current(),row={id:ctx.uid(),member:mail.member,at:new Date().toISOString(),kind:mail.kind,to:mail.to,subject:mail.subject,state:'sending'};
      if(!ctx.idle())throw Error('Wait for shared changes to finish before sending.');
      if((s.outbox||[]).some(v=>v.member===row.member&&v.state==='sending'))throw Error('Check the outstanding delivery before sending again.');
      (s.outbox??=[]).push(row);
      await ctx.commit();
      const entry=()=>current()?.outbox?.find(x=>x.id===row.id);
      const updated=entry();
      if(!updated)throw Error('The delivery reservation changed. Check history.');
      try{check()}catch(error){updated.state='failed';await ctx.commit();throw error}
      progress('Sending '+(i+1)+' of '+batch.length+' · '+mail.to);
      let result;
      try{
        const {to,subject,text,calendar}=mail;
        result=await job(ctx.call,{action:'mail',...settings,to,subject,text,calendar});
      }catch(error){updated.state='uncertain';await ctx.commit();throw Error('Delivery uncertain. Verify the recipient before retrying.')}
      const at=new Date().toISOString();
      updated.at=at;
      updated.state=result.mailStatus===0?'sent':result.mailStatus===3?'uncertain':'failed';
      if(updated.state==='sent')record(person(),root.TSAVRoster.packet(ctx.db,current(),person()),mail,at);
      await ctx.commit();
      if(result.mailStatus)throw Error(result.mailStatus===4?'Recipient rejected. Check the email address.':result.mailStatus===3?'Could not confirm delivery. Check STARTTLS, login and the server before retrying.':'Check sender, recipient and server settings.');
    }
  }finally{busy=false}
}
function eligible(s){
  return (s.roster||[]).filter(m=>m.status!=='declined'&&m.availability!=='unavailable'&&email(m.contact));
}
// Session-only approval is bound to the exact booking, recipient and address.
// New or edited contacts need another approval. Do not automatically retry
// failed, interrupted or ambiguous deliveries.
function policy(s){
  return {id:s.id,name:s.name,people:eligible(s).map(m=>({id:m.id,name:m.name,email:m.contact})),waiting:new Map()};
}
function due(ctx,s,rule,now){
  if(!s||s.id!==rule.id||s.name!==rule.name)return [];
  const approved=new Map(rule.people.map(p=>[p.id,p])),batch=[];
  for(const m of eligible(s)){
    const p=approved.get(m.id);if(!p||p.email!==m.contact||p.name!==m.name)continue;
    const kind=suggested(ctx,s,m);
    const last=(s.outbox||[]).filter(r=>r.member===m.id).at(-1);
    if(!kind||last&&last.state!=='sent'){rule.waiting.delete(m.id);continue}
    if(kind==='Receipt'){
      const issued=Date.parse(m.issuedAt);
      if(!Number.isFinite(issued)||now-issued<86400000||last?.kind==='Receipt'&&Date.parse(last.at)>=issued)continue;
    }
    const mail=compose(ctx,s,m,kind),prior=rule.waiting.get(m.id);
    if(!prior||prior.snapshot!==mail.snapshot||prior.kind!==kind){
      rule.waiting.set(m.id,{kind,snapshot:mail.snapshot,since:now});continue;
    }
    if(now-prior.since>=60000)batch.push(mail);
  }
  return batch;
}
function automatic(ctx,s){
  if(auto){auto=null;ctx.go('messages');return}
  const rule=policy(s);
  if(!rule.people.length)return ctx.toast('Enter crew email addresses in Crew first.');
  ctx.openDialog('Enable automatic crew emails?', '<p>For '+ctx.esc(s.name)+', send invitations, personalized schedule updates and one receipt reminder after 24 hours. Messages include travel details, tasks and an individual calendar. Changes from other operators can trigger email.</p>'+
    '<p>From '+ctx.esc(settings.from)+' to these approved recipients only</p><ul>'+rule.people.map(p=>'<li>'+ctx.esc(p.name+' / '+p.email)+'</li>').join('')+'</ul>'+
    '<p>Emails send after a minute without further changes while this Planner session is open. Changing workspaces, clearing your login or restarting disables automation.</p>','Enable automatic sending',()=>{
      auto=rule;document.getElementById('modal').close();ctx.go('messages');
    });
}
async function tick(ctx){
  if(!auto||busy||!settings||!ctx.idle()||document.hidden||document.querySelector('dialog[open]')||document.activeElement?.matches('input,textarea,select,[contenteditable]'))return;
  const s=ctx.db.shows.find(row=>row.id===auto.id);
  if(!s||s.name!==auto.name){auto=null;ctx.toast('Automatic crew mail stopped. Check the booking.');return}
  try{
    const batch=due(ctx,s,auto,Date.now());if(!batch.length)return;
    const modal=document.getElementById('modal');
    ctx.openDialog('Sending approved crew email','<p>Saving delivery history.</p>');
    modal.querySelector('#cancel').disabled=true;modal.oncancel=e=>e.preventDefault();
    try{
      await deliver(ctx,s.id,batch,msg=>modal.querySelector('p').textContent=msg);
      ctx.toast('Crew email sent. Review delivery history in Crew messages.');
    }finally{modal.oncancel=null;modal.close()}
  }catch(e){auto=null;ctx.toast('Automatic email paused. '+e.message)}
}
function messages(ctx,work){
  const {show:s,esc:e}=ctx,roster=s?.roster||[],history=s?.outbox||[];
  const btn=(k,label,cls='',disable=false)=>'<button data-msg="'+k+'" class="'+cls+'" '+(disable?'disabled':'')+'>'+label+'</button>';
  work.innerHTML='<div class="op-title"><div><h2>Crew messages</h2><p>'+e(settings?'Sending from '+settings.from+' via '+settings.host:'Set up an outgoing mail account for this session.')+'</p></div><div class="row">'+
    (settings&&s?btn('auto',auto?'Stop automatic mail':'Automate messages',auto?'danger':'primary'):'')+(settings?btn('forget','Clear login'):'')+btn('setup','Mail settings')+btn('crew','Open crew')+'</div></div>'+
    (auto?'<div class="ops-note">Automatic mail enabled for '+e(auto.name)+' / '+auto.people.length+' approved recipients in this session. Stop before changing the recipient list.</div>':'')+
    '<article class="op-card"><h3>Personal deliveries</h3><p>Planner prepares individual invitations, updated schedules and receipt requests. Each message includes only this person’s assignments, shared events and their calendar attachment. Record responses in Crew.</p>'+
    (roster.length?'<div class="row">'+btn('Invitation','Preview invitations')+btn('Schedule','Preview updates')+btn('Receipt','Pending receipts')+'</div><div class="op-table"><table><thead><tr><th>Name</th><th>Email</th><th>Response</th><th>Suggested message</th></tr></thead><tbody>'+
      roster.map((m,i)=>{
        const kind=suggested(ctx,s,m),blocked=m.status==='declined'||m.availability==='unavailable';
        return '<tr><td>'+e(m.name)+'</td><td>'+e(email(m.contact)?m.contact:'Edit contact in Crew')+'</td><td>'+e(m.status)+'</td><td>'+(!blocked&&kind?btn('one'+i,'Preview '+kind.toLowerCase(),'small',!email(m.contact)):(blocked?'Unavailable':'Up to date'))+'</td></tr>';
      }).join('')+'</tbody></table></div>':'<p>Select a booking and add crew members with an email address in Contact.</p>')+'</article>'+
    '<article class="op-card"><h3>Delivery history</h3>'+([...history].reverse().map(r=>'<div class="op-line"><div>'+e(r.to)+' · '+e(r.subject)+'<br><small>'+e(new Date(r.at).toLocaleString())+'</small></div><div class="row"><strong>'+e(r.state)+'</strong>'+(r.state==='sending'&&!busy?btn('reset'+history.indexOf(r),'Mark uncertain','small'):'')+'</div></div>').join('')||'<p>No messages sent for this booking.</p>')+'</article>';
  work.onclick=event=>{
    const k=event.target.closest('[data-msg]')?.dataset.msg;if(!k)return;
    if(k==='setup')return setup(ctx);
    if(k==='auto')return automatic(ctx,s);
    if(k==='forget'){auto=null;settings=null;ctx.go('messages');return}
    if(k==='crew')return ctx.go('roster');
    if(k.startsWith('reset'))return ctx.confirmAction('Release pending delivery?','Check with the sender first. An email may already be on its way.',()=>{history[+k.slice(5)].state='uncertain';ctx.save()},'Mark uncertain');
    const batch=[],skipped=[];
    roster.forEach((m,i)=>{
      const kind=suggested(ctx,s,m);
      if(!kind||(k!==kind&&k!=='one'+i))return;
      try{batch.push(compose(ctx,s,m,kind))}catch(err){skipped.push(m.name+' · '+err.message)}
    });
    if(!batch.length){ctx.toast(skipped[0]||'No pending messages of this type.');return}
    const body='<p>'+e(settings?'From '+settings.from:'Set up Mail settings before sending.')+'</p>'+batch.map(m=>'<details><summary>'+e(m.to+' · '+m.subject)+'</summary><pre class="tm-letter">'+e(m.text)+'</pre></details>').join('')+
      skipped.map(x=>'<p>'+e(x)+'</p>').join('')+'<p>One email per listed person. The batch stops on the first error. Check delivery history before retrying.</p>';
    const form=ctx.openDialog('Review '+batch.length+' crew messages',body,settings?'Send '+batch.length+' emails':'',async()=>{
      const dialog=document.getElementById('modal');
      form.querySelector('#cancel').disabled=true;dialog.oncancel=ev=>ev.preventDefault();
      try{
        await deliver(ctx,s.id,batch,text=>form.querySelector('output').textContent=text);
        dialog.close();ctx.toast('Sent '+batch.length+' messages.');
      }catch(err){dialog.close();ctx.toast(err.message)}
      finally{dialog.oncancel=null;ctx.go('messages')}
    });
  };
}
async function review(ctx){
  const chosen=await job(ctx.call,{action:'new'}),id=chosen.id;
  const base={shows:[],stock:[]};
  const start=await job(ctx.call,{id,action:'create',db:base});
  const a={...base,shows:[{id:'a',name:'Local'}]},b={...base,stock:[{key:'b',name:'Remote'}]};
  await write(ctx.call,id,start.tag,a,base,x=>x);
  const result=await write(ctx.call,id,start.tag,b,base,x=>x);
  const read=await job(ctx.call,{action:'load',id}),poll=await job(ctx.call,{action:'poll',id});
  if(!read.db.shows.length||!read.db.stock.length||read.tag!==result.tag||poll.tag!==read.tag)throw Error('Team merge failed.');
  await job(ctx.call,{action:'close',id});
  const test=await job(ctx.call,{action:'mail',host:'127.0.0.1',port:2525,from:'sender@example.invalid',to:'crew@example.invalid',subject:'QA',text:'Offline check',check:true});
  if(test.mailStatus!==0)throw Error('Mail helper unavailable.');
  return true;
}
const api={validate,merge,write,job,render,review,compose,suggested,record,tick,policy,due,reset(){settings=null;auto=null},get busy(){return busy}};
root.TSAVTeam=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
