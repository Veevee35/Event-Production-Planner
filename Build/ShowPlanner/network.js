// Show-network planning with optional read-only switch observations.
(function(root){
'use strict';
const thermal=root.TSAVThermal||(typeof require==='function'?require('./thermal.js'):null);
const esc=x=>String(x??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const protocols=['Dante','NDI','Art-Net','sACN','Other'];
const media=['Copper','Fiber'];
const kinds={switch:'Managed switch',device:'Endpoint',converter:'Media converter'};
const byId=(arr,id)=>arr.find(x=>x.id===id);
const rounded=v=>+v.toFixed(3);
const slot=(node,port)=>JSON.stringify([node,port]);
function empty(){
  return {nodes:[],links:[],flows:[],vlans:[{id:'1',name:'Default'}]};
}
function check(ok,reason){
  if(!ok)throw Error('Network · '+reason);
}
const str=x=>typeof x==='string'&&x.length<=512;
const named=x=>str(x)&&x.trim()!=='';
function unique(rows,what){
  const seen=new Set();
  check(Array.isArray(rows),'Expected a list of '+what+'.');
  for(const r of rows){
    check(named(r?.id)&&!seen.has(r.id),'Missing or duplicate '+what+' ID.');
    seen.add(r.id);
  }
  return seen;
}
function validatePlan(p){
  check(p&&typeof p==='object','Missing plan.');
  const vids=unique(p.vlans,'VLAN');
  check(vids.size,'Keep at least one VLAN.');
  for(const v of p.vlans)check(/^[1-9]\d{0,3}$/.test(v.id)&&+v.id<=4094&&named(v.name),'VLANs require a name and a unique number from 1 to 4094.');
  const nodes=unique(p.nodes,'device'),ports=new Map(),names=new Set();
  for(const n of p.nodes){
    check(named(n.name)&&!names.has(n.name.trim().toLowerCase()),'Give each device a distinct name.');
    names.add(n.name.trim().toLowerCase());
    check(str(n.kind)&&Object.hasOwn(kinds,n.kind)&&str(n.location)&&str(n.ip)&&typeof n.igmp==='boolean'&&typeof n.qos==='boolean','Check the device settings.');
    check(!n.ip||(n.ip.split('.').length===4&&n.ip.split('.').every(x=>/^(0|[1-9]\d{0,2})$/.test(x)&&+x<=255)),'Enter an IPv4 address or leave it blank.');
    unique(n.ports,'port');
    check(n.ports.length&&n.ports.length<=256,'Use 1 to 256 ports per device.');
    check(n.kind!=='converter'||n.ports.length===2,'A converter connects two ports.');
    const labels=new Set();
    for(const r of n.ports){
      check(named(r.name)&&!labels.has(r.name.trim().toLowerCase()),'Use unique port labels on '+n.name+'.');
      labels.add(r.name.trim().toLowerCase());
      check(media.includes(r.medium)&&Number.isFinite(r.speed)&&r.speed>=.001&&r.speed<=800000,'Check the port medium and speed.');
      check(['Access','Trunk'].includes(r.mode)&&Array.isArray(r.vlans)&&r.vlans.length>0&&
        (r.mode==='Trunk'||r.vlans.length===1)&&new Set(r.vlans).size===r.vlans.length&&r.vlans.every(v=>Number.isInteger(v)&&vids.has(String(v))),
        'Access ports need one VLAN. Tagged trunks need one or more distinct VLANs from this plan.');
      ports.set(slot(n.id,r.id),r);
    }
    if(n.kind==='converter')check(n.ports[0].medium!==n.ports[1].medium,'Use one copper and one fiber port for a converter.');
  }
  unique(p.links,'link');
  const used=new Set(),cables=new Set();
  for(const l of p.links){
    const a=slot(l.from,l.fromPort),b=slot(l.to,l.toPort);
    check(l.from!==l.to&&ports.has(a)&&ports.has(b),'Choose two different devices and valid ports.');
    check(!used.has(a)&&!used.has(b),'A port is already patched. Choose an open port.');
    check(ports.get(a).medium===ports.get(b).medium,'Use matching media or add a converter.');
    check(l.rate==null||Number.isFinite(l.rate)&&l.rate>=.001&&l.rate<=800000,'Enter the link rate in Mbps or leave it blank.');
    check(typeof l.enabled==='boolean'&&str(l.cable)&&str(l.code)&&(!l.cable||named(l.code)&&!cables.has(l.cable)),
      'Patch each physical cable once using its current label.');
    used.add(a);used.add(b);cables.add(l.cable);
  }
  unique(p.flows,'flow');
  const streams=new Map();
  for(const f of p.flows){
    check(named(f.name)&&protocols.includes(f.protocol)&&str(f.group)&&typeof f.redundant==='boolean','Check the flow name, protocol and group.');
    check(f.from!==f.to&&nodes.has(f.from)&&nodes.has(f.to),'Choose a sender and a different receiver.');
    check(Number.isInteger(f.vlan)&&vids.has(String(f.vlan)),'Choose an existing VLAN for each flow.');
    check(Number.isFinite(f.mbps)&&f.mbps>=.001&&f.mbps<=800000,'Enter a rate of 0.001 to 800000 Mbps.');
    if(f.group){
      const key=streamKey(f);
      check(!streams.has(key)||streams.get(key)===f.mbps,'Use one rate for all receivers of the same multicast stream.');
      streams.set(key,f.mbps);
    }
  }
}
function validate(db){
  for(const s of db.shows)if(s.network!=null)validatePlan(s.network);
}
const streamKey=f=>f.group?JSON.stringify([f.from,f.protocol,f.vlan,f.group]):JSON.stringify([f.id]);

// Do not offer proprietary panel, digital audio or optical video lines just because they use Cat6 or LC.
function cableType(r){
  const tag=[r.media,r.signal].join(' ');
  if(/LED panel|AES50|SDI|HDBaseT|HDMI|DisplayPort|MADI/i.test(tag))return '';
  if(/optical transport/i.test(tag)&&!/trunk/i.test(tag))return '';
  if(/fib(?:er|re)|\bOM[1-5]\b|single.mode|multimode|base-(?:sr|lr)|duplex LC/i.test(tag))return 'Fiber';
  return /\b(?:cat[ -]?[5-8][ae]?|RJ-?45|ethernet|etherCON|Dante|sACN|Art-Net|NDI|multi-cat)\b/i.test(tag)?'Copper':'';
}
function profileRate(signal){
  const m=/\b(\d+(?:\.\d+)?)\s*([GM])(?:bE|bps|BASE)\b/i.exec(signal);
  const rate=m?Number(m[1])*(m[2].toUpperCase()==='G'?1000:1):0;
  return rate>=.001&&rate<=800000?rate:null;
}
function runs(s){
  const raw=[...(s.production?.cables||s.production?.runs||[]),...(s.fleet?.lines||[])];
  const list=thermal.rows(s);
  return list.map((r,i)=>({...r,medium:cableType(raw[i]),raw:raw[i]})).filter(r=>r.medium);
}
function newPort(uid,medium,name,vlan){
  return {id:uid(),name,medium,speed:medium==='Fiber'?10000:1000,mode:'Access',vlans:[vlan]};
}
function newNode(uid,name,kind='device'){
  return {id:uid(),name,kind,location:'',ip:'',igmp:false,qos:false,ports:[]};
}
// Resolve repeated rack names to a common device. Only infer transit for clearly named switches.
function importRuns(plan,rows,uid){
  const used=new Set(plan.links.flatMap(l=>[slot(l.from,l.fromPort),slot(l.to,l.toPort)]));
  const reserved=new Set(plan.links.map(l=>l.cable));
  const devices=new Map(plan.nodes.map(n=>[n.name.toLowerCase(),n]));
  let count=0;
  for(const r of rows){
    if(reserved.has(r.id))continue;
    const ends=['from','to'].map((side,i)=>{
      const name=String(r.raw[side]||'').trim()||r.id+(i?' B':' A'),key=name.toLowerCase();
      let n=devices.get(key);
      if(!n){
        n=newNode(uid,name,/\bswitch(?:es)?\b/i.test(name)?'switch':'device');
        devices.set(key,n);plan.nodes.push(n);
      }
      const label=String(r.raw[side+'Port']||'').trim();
      let port=n.ports.find(p=>p.medium===r.medium&&!used.has(slot(n.id,p.id))&&(!label||label.toLowerCase()===p.name.toLowerCase()));
      if(!port){
        const prefix=label||(r.medium==='Fiber'?'SFP':'LAN');
        let k=1,title=label||prefix+' 1';
        while(n.ports.some(p=>p.name.toLowerCase()===title.toLowerCase()))title=prefix+' '+(++k);
        port=newPort(uid,r.medium,title,+plan.vlans[0].id);
        n.ports.push(port);
      }
      used.add(slot(n.id,port.id));
      return [n.id,port.id];
    });
    check(ends[0][0]!==ends[1][0],r.id+' has identical endpoint names. Patch this line manually.');
    plan.links.push({id:uid(),from:ends[0][0],fromPort:ends[0][1],to:ends[1][0],toPort:ends[1][1],cable:r.id,code:r.code,enabled:true});
    reserved.add(r.id);count++;
  }
  validatePlan(plan);
  return count;
}
function graph(s){
  const p=s.network||empty();
  const warnings=[],physical=runs(s),lines=new Map(physical.map(r=>[r.id,r]));
  const nodes=new Map(p.nodes.map(n=>[n.id,n]));
  const adj=new Map(p.nodes.map(n=>[n.id,[]]));
  const ips=new Set();
  for(const n of p.nodes){
    if(n.ip&&ips.has(n.ip))warnings.push(n.ip+' is assigned to multiple devices.');
    ips.add(n.ip);
  }
  const links=p.links.map(raw=>{
    const a=nodes.get(raw.from),b=nodes.get(raw.to);
    const x=byId(a.ports,raw.fromPort),y=byId(b.ports,raw.toPort);
    const line=lines.get(raw.cable);
    const stale=!!raw.cable&&(!line||line.code!==raw.code||line.medium!==x.medium);
    const fault=line?.status==='Fault'||!!line?.raw.invalid;
    const vlans=x.mode!==y.mode?[]:x.vlans.filter(v=>y.vlans.includes(v));
    const nominal=profileRate(line?.signal);
    const speed=Math.min(x.speed,y.speed,raw.rate??nominal??Infinity);
    const caption=a.name+' / '+x.name+' ↔ '+b.name+' / '+y.name;
    const detail=[];
    if(!raw.enabled)detail.push('disabled');
    if(!raw.cable)detail.push('no cable assigned');
    else if(stale)detail.push('cable missing or changed, re-patch');
    else if(fault)detail.push('cable fault');
    else if(line.flag)detail.push(line.flag);
    if(x.mode!==y.mode)detail.push('tagging mismatch');
    else if(!vlans.length)detail.push('no common VLAN');
    if(x.speed!==y.speed)detail.push('confirm port speeds');
    if(nominal&&speed>nominal)detail.push('rate exceeds cable profile');
    if(raw.rate>speed)detail.push('rate limited by port');
    const l={...raw,caption,stale,vlans,medium:x.medium,speed,forward:0,reverse:0,detail,
      enabled:raw.enabled&&!stale&&!fault&&!!vlans.length};
    if(l.enabled){
      adj.get(a.id).push({node:b.id,l,dir:'forward'});
      adj.get(b.id).push({node:a.id,l,dir:'reverse'});
    }
    return l;
  });
  for(const n of p.nodes)if(!adj.get(n.id).length)warnings.push(n.name+' has no working link.');
  // Look for physical switch loops per VLAN, without treating multihomed endpoints as bridges.
  const groups=new Map(),loops=new Set();
  for(const l of links){
    if(!l.enabled||[l.from,l.to].some(id=>nodes.get(id).kind==='device'))continue;
    for(const vlan of l.vlans){
      if(!groups.has(vlan))groups.set(vlan,new Map());
      const group=groups.get(vlan);
      function representative(id){
        let root=id;
        while(group.has(root))root=group.get(root);
        if(id!==root)group.set(id,root);
        return root;
      }
      const a=representative(l.from),b=representative(l.to);
      if(a===b)loops.add(vlan);
      else group.set(a,b);
    }
  }
  for(const id of loops)warnings.push('VLAN '+id+' has a switch loop. Verify spanning tree or link aggregation.');
  // A converter passes tags transparently. A managed switch may add/remove tags.
  const route=(f,exclude)=>{
    const seen=new Set([f.from]),queue=[{node:f.from,hops:[]}];
    for(let i=0;i<queue.length;i++){
      const {node,hops}=queue[i],n=nodes.get(node);
      if(node===f.to)return hops;
      if(hops.length&&n.kind==='device')continue;
      for(const step of adj.get(node)){
        if(exclude?.has(step.l.id)||seen.has(step.node)||!step.l.vlans.includes(f.vlan))continue;
        if(n.kind==='converter'&&hops.length){
          const mode=l=>byId(n.ports,n.id===l.from?l.fromPort:l.toPort).mode;
          if(mode(hops[hops.length-1].l)!==mode(step.l))continue;
        }
        seen.add(step.node);queue.push({node:step.node,hops:hops.concat(step)});
      }
    }
    return [];
  };
  const active=new Set(),advice=new Set();
  const flows=p.flows.map(f=>{
    const hops=route(f);
    if(!hops.length)warnings.push(f.name+' has no working route on VLAN '+f.vlan+'.');
    for(const step of hops){
      const key=JSON.stringify([step.l.id,step.dir,streamKey(f)]);
      if(!active.has(key))step.l[step.dir]+=f.mbps;
      active.add(key);
      const n=nodes.get(step.node);
      if(n.kind==='switch'&&n.id!==f.to){
        if(f.group&&!n.igmp)advice.add(n.name+' · confirm IGMP snooping for multicast.');
        if(f.protocol==='Dante'&&!n.qos)advice.add(n.name+' · confirm QoS for Dante.');
      }
    }
    const path=hops.map(x=>x.l.id);
    const backup=path.length?route(f,new Set(path)).map(x=>x.l.id):[];
    if(f.redundant&&!backup.length)warnings.push(f.name+' needs a second path with separate links.');
    return {...f,path,backup};
  });
  for(const l of links){
    l.utilization=100*Math.max(l.forward,l.reverse)/l.speed;
    if(l.utilization>100+1e-7)l.detail.push('over capacity');
    else if(l.utilization>=80)l.detail.push('limited bandwidth headroom');
    if(l.detail.length)warnings.push((l.cable?l.cable+' · ':'')+l.caption+' — '+l.detail.join(', ')+'.');
  }
  warnings.push(...advice);
  return {nodes:p.nodes,vlans:p.vlans,links,flows,physical,warnings};
}
const issues=(db,s)=>s?.network?graph(s).warnings:[];

function portRows(g){
  const rows=[['Device','Location','IPv4','Type','Port','Media','Port Mbps','Mode','VLANs','Remote device','Remote port','Cable','Link Mbps','TX Mbps','RX Mbps','Checks']];
  const peers=new Map(),nodes=new Map(g.nodes.map(n=>[n.id,n]));
  for(const l of g.links)for(const a of ['from','to']){
    const b=a==='from'?'to':'from',other=nodes.get(l[b]);
    peers.set(slot(l[a],l[a+'Port']),[other.name,byId(other.ports,l[b+'Port']).name,l.cable||'Unassigned',l.speed,
      rounded(a==='from'?l.forward:l.reverse),rounded(a==='from'?l.reverse:l.forward),l.detail.join(', ')||'OK']);
  }
  for(const n of g.nodes)for(const r of n.ports){
    rows.push([n.name,n.location,n.ip,kinds[n.kind],r.name,r.medium,r.speed,r.mode,r.vlans.join(', '),
      ...(peers.get(slot(n.id,r.id))||['','','','','','','Open'])]);
  }
  return rows;
}
function flowRows(g){
  const links=new Map(g.links.map(l=>[l.id,l.cable||l.caption]));
  return [['Flow','Protocol','From','To','VLAN','Mbps','Multicast group','Route','Alternate path'],
    ...g.flows.map(f=>[f.name,f.protocol,byId(g.nodes,f.from).name,byId(g.nodes,f.to).name,
      f.vlan,f.mbps,f.group,f.path.map(id=>links.get(id)).join(' → ')||'Unreachable',
      f.backup.map(id=>links.get(id)).join(' → ')||'None'])];
}
function report(s,g){
  function table([headers,...rows]){
    return '<table><thead><tr>'+headers.map(x=>'<th>'+esc(x)+'</th>').join('')+'</tr></thead><tbody>'+
      rows.map(row=>'<tr>'+row.map(x=>'<td>'+esc(x)+'</td>').join('')+'</tr>').join('')+'</tbody></table>';
  }
  return '<!doctype html><html lang="en"><meta charset="utf-8"><title>'+esc(s.name)+' · Network plan</title>'+
    '<style>@page{size:landscape;margin:10mm}body{font:12px Arial;color:#132336}table{border-collapse:collapse;width:100%}th,td{border:1px solid #a5b4be;padding:4px;text-align:left;overflow-wrap:anywhere}th{background:#e9eff4}tr{break-inside:avoid}h2{break-after:avoid}@media print{body{font-size:8pt}}</style>'+
    '<h1>'+esc(s.name)+' · Network plan</h1><p>'+esc(s.venue)+' · '+new Date().toISOString().slice(0,10)+'</p>'+
    '<p>'+esc(g.vlans.map(v=>'VLAN '+v.id+' / '+v.name).join(' · '))+'</p>'+
    '<h2>Switch settings</h2>'+table([['Switch','Location','Address','QoS','IGMP snooping'],...g.nodes.filter(n=>n.kind==='switch').map(n=>[n.name,n.location,n.ip,n.qos?'Yes':'No',n.igmp?'Yes':'No'])])+
    '<h2>Port schedule</h2>'+table(portRows(g))+'<h2>Traffic</h2>'+table(flowRows(g))+
    '<p>'+esc(modelNote)+'</p><h2>Design checks</h2>'+(g.warnings.length?'<ul>'+g.warnings.map(w=>'<li>'+esc(w)+'</li>').join('')+'</ul>':'No planning warnings.')+'</html>';
}
const modelNote='Offline estimates follow the shortest working VLAN path. Each direction is limited by the slower port and the configured link rate or cable profile. Include overhead in flow rates. Multicast counts once per shared link. Alternate paths avoid all primary links and carry no modeled traffic. Verify switching, loop prevention and failover on site.';
const button=(action,label,id='',cls='',extra='')=>'<button type="button" data-net="'+action+'" data-id="'+esc(id)+'" class="'+cls+'" '+extra+'>'+esc(label)+'</button>';
const options=(rows,value)=>rows.map(([id,label])=>'<option value="'+esc(id)+'"'+(String(id)===String(value)?' selected':'')+'>'+esc(label)+'</option>').join('');
const select=(key,label,rows,value)=>'<label>'+esc(label)+'<select name="'+key+'">'+options(rows,value)+'</select></label>';
const input=(key,label,value,extra='')=>'<label>'+esc(label)+'<input name="'+key+'" value="'+esc(value)+'" maxlength="160" '+extra+'></label>';
const checkBox=(key,label,on)=>'<label class="ops-check"><input type="checkbox" name="'+key+'"'+(on?' checked':'')+'>'+esc(label)+'</label>';
const pair=(x,y)=>'<div class="ops-two">'+x+y+'</div>';
const selectList=arr=>arr.map(x=>[x,x]);
const chip=(text,issue=false)=>'<span class="op-badge '+(issue?'amber':'green')+'">'+esc(text)+'</span>';
const grid=(headers,rows)=>'<div class="op-table"><table><thead><tr>'+headers.map(x=>'<th>'+esc(x)+'</th>').join('')+'</tr></thead><tbody>'+
  rows.map(row=>'<tr>'+row.map(x=>'<td>'+x+'</td>').join('')+'</tr>').join('')+'</tbody></table></div>';
const tile=(label,value,caption,issue)=>'<div class="op-tile'+(issue?' amber':'')+'"><span>'+esc(label)+'</span><strong>'+esc(value)+'</strong><small>'+esc(caption)+'</small></div>';
const pct=l=>Math.min(1000000,Math.round(l.utilization*10)/10)+'%';
const formatSpeed=v=>v>=1000?v/1000+' Gbps':v+' Mbps';

// Use an HTML overlay so devices are keyboard navigable. Place connected components
// in separate bands, with the highest-degree switch at the root of each tree.
function topology(g,ui){
  const adj=new Map(g.nodes.map(n=>[n.id,[]]));
  for(const l of g.links){adj.get(l.from).push(l.to);adj.get(l.to).push(l.from)}
  const priority=n=>(n.kind==='switch'?1000:0)+adj.get(n.id).length;
  const sorted=g.nodes.slice().sort((a,b)=>priority(b)-priority(a)),seen=new Set(),points=new Map();
  let top=0,width=0;
  for(const rootNode of sorted){
    if(seen.has(rootNode.id))continue;
    const cols=[[rootNode.id]];
    seen.add(rootNode.id);
    for(let i=0;i<cols.length;i++){
      const next=[];
      for(const key of cols[i])for(const other of adj.get(key)){
        if(!seen.has(other)){seen.add(other);next.push(other)}
      }
      if(next.length)cols.push(next);
    }
    const count=cols.reduce((max,col)=>Math.max(max,col.length),1);
    cols.forEach((col,i)=>col.forEach((id,j)=>points.set(id,{x:24+i*288,y:top+18+(j+(count-col.length)/2)*94})));
    width=Math.max(width,cols.length*288-58);top+=count*94+18;
  }
  const multi=new Map();
  const lines=g.links.map(l=>{
    let a=points.get(l.from),b=points.get(l.to);
    if(a.x>b.x)[a,b]=[b,a];
    const key=JSON.stringify([l.from,l.to].sort()),rank=multi.get(key)||0;
    multi.set(key,rank+1);
    const mid=(a.x+b.x+180)/2,offset=rank%2?12*Math.ceil(rank/2):-12*rank/2;
    const d=a.x===b.x?'M '+(a.x+180)+' '+(a.y+36)+' C '+(a.x+245+offset)+' '+(a.y+36)+' '+(b.x+245+offset)+' '+(b.y+36)+' '+(b.x+180)+' '+(b.y+36):
      'M '+(a.x+180)+' '+(a.y+36+offset)+' C '+mid+' '+(a.y+36+offset)+' '+mid+' '+(b.y+36+offset)+' '+b.x+' '+(b.y+36+offset);
    return '<g class="'+(ui.link===l.id?'chosen':!l.enabled?'down':l.utilization>=80?'warn':l.medium==='Fiber'?'fiber':'copper')+'" data-net="editLink" data-id="'+esc(l.id)+'">'+
      '<title>'+esc(l.caption+' · '+(l.cable||'Manual')+' · '+pct(l))+'</title><path d="'+d+'"/><path class="net-hit" d="'+d+'"/></g>';
  }).join('');
  return '<div class="net-scroll"><div class="net-canvas" style="width:'+width+'px;height:'+top+'px">'+
    '<svg width="'+width+'" height="'+top+'" aria-hidden="true">'+lines+'</svg>'+
    g.nodes.map(n=>{
      const {x,y}=points.get(n.id);
      return '<button type="button" style="left:'+x+'px;top:'+y+'px" data-net="focus" data-id="'+esc(n.id)+'" aria-pressed="'+(ui.node===n.id)+'">'+
        '<span>'+esc(kinds[n.kind])+' · '+adj.get(n.id).length+'/'+n.ports.length+'</span><strong>'+esc(n.name)+'</strong><span>'+esc(n.ip||n.location||'No address set')+'</span></button>';
    }).join('')+'</div></div>';
}
function rack(g,n,ui){
  const byPort=new Map();
  for(const l of g.links){
    if(l.from===n.id)byPort.set(l.fromPort,l);
    if(l.to===n.id)byPort.set(l.toPort,l);
  }
  return '<div class="op-card"><div class="op-line"><div><h3>'+esc(n.name)+'</h3><p>'+
    esc([kinds[n.kind],n.location,n.ip,n.kind==='switch'?(n.igmp?'IGMP on':'IGMP off')+' · '+(n.qos?'QoS on':'QoS off'):''].filter(Boolean).join(' · '))+
    '</p></div><div class="row">'+button('editNode','Edit device',n.id)+button('deleteNode','Remove',n.id,'danger')+'</div></div>'+
    '<div class="net-ports">'+n.ports.map(r=>{
      const l=byPort.get(r.id),peer=l&&byId(g.nodes,l.from===n.id?l.to:l.from);
      return '<article class="'+(l?(ui.link===l.id?'chosen':!l.enabled?'down':l.utilization>=80?'warn':r.medium==='Fiber'?'fiber':'copper'):'free')+'">'+
        '<div class="op-line">'+button('port',r.name,r.id,'net-port-name')+'<small>'+esc(formatSpeed(r.speed))+'</small></div>'+
        '<small>'+esc(r.medium+' · '+r.mode+' '+r.vlans.join(', '))+'</small>'+
        (l?'<strong>'+esc(peer.name)+'</strong><small>'+esc(l.cable||'No cable')+' · '+(l.enabled?pct(l):'Down')+'</small>'+
          '<div class="row">'+button('editLink','Patch',l.id)+button('focus','Peer',peer.id)+'</div>':
          '<strong>Open</strong>'+button('patch','Connect',r.id))+'</article>';
    }).join('')+'</div><small>Select a port name to adjust its label, speed and VLANs.</small></div>';
}
function linkTable(g,links,canTrace,ui){
  return grid(['Connections','Physical line','VLANs','Load · A → B / B → A','Checks','Actions'],links.map(l=>[
    '<strong class="'+(ui.link===l.id?'net-focus':'')+'">'+esc(l.caption)+'</strong>',
    esc(l.cable||'Unassigned')+'<br><small>'+esc(l.medium+' · '+formatSpeed(l.speed))+'</small>',esc(l.vlans.join(', ')||'—'),
    '<div class="net-bar"><i style="width:'+Math.min(100,l.utilization)+'%"></i></div>'+rounded(l.forward)+' / '+rounded(l.reverse)+' Mbps · '+pct(l),
    chip(l.enabled?'Up':'Down',!l.enabled)+(l.detail.length?'<p>'+esc(l.detail.join(' · '))+'</p>':''),
    '<div class="row">'+button('editLink','Edit',l.id)+(canTrace&&l.cable&&!l.stale?button('trace','Trace',l.cable):'')+
      button('deleteLink','Unpatch',l.id,'danger')+'</div>'
  ]));
}
function traffic(g,canTrace){
  const rows=flowRows(g);
  const linkMap=new Map(g.links.map(l=>[l.id,l]));
  const line=f=>[...f.path,...f.backup].map(id=>linkMap.get(id)).find(l=>l.cable&&!l.stale);
  return '<div class="op-card"><h3>Traffic model</h3><p>'+esc(modelNote)+'</p><p>Enter one receiver per flow. For multicast, reuse a group label for the same sender, protocol, VLAN and bitrate.</p></div>'+
    (g.flows.length?grid(['Flow','Source → receiver','Demand','Primary / alternate','Actions'],g.flows.map((f,i)=>[
      '<strong>'+esc(f.name)+'</strong><br>'+esc(f.protocol+' · VLAN '+f.vlan),esc(rows[i+1][2]+' → '+rows[i+1][3]),
      f.mbps+' Mbps<br>'+esc(f.group||'Unicast'),esc(rows[i+1][7])+'<br><small>'+esc(rows[i+1][8])+'</small>',
      '<div class="row">'+button('editFlow','Edit',f.id)+(canTrace&&line(f)?button('trace','Trace',line(f).cable):'')+
        button('deleteFlow','Remove',f.id,'danger')+'</div>'
    ])):'<div class="op-empty">Add a flow to test a route and calculate bandwidth.</div>');
}

// Read-only sidecar. A network plan can never direct the adapter to a switch.
function monitorMap(g){
  const nodes=g.nodes.filter(n=>n.kind==='switch'&&n.ip);
  check(nodes.length&&nodes.length<=16,'Enter private management IP addresses on 1 to 16 switches.');
  check(nodes.every(n=>/^(?:10\.|192\.168\.|172\.(?:1[6-9]|2\d|3[01])\.)/.test(n.ip)),'Use private IPv4 addresses for the monitor.');
  check(new Set(nodes.map(n=>n.ip)).size===nodes.length,'Assign distinct switch management addresses.');
  return {switches:nodes.map(n=>({address:n.ip,ports:n.ports.map(r=>({label:r.name,index:null}))}))};
}
function observed(g,data,now=Date.now()/1000){
  check(Array.isArray(data)&&data.length<=16,'The adapter returned an invalid response.');
  const states=['Unknown','Up','Down','Testing','Unknown','Dormant','Absent','Lower layer down'];
  const results=[],map=new Map(data.map(s=>[s.address,s]));
  for(const n of g.nodes.filter(x=>x.kind==='switch')){
    const match=map.get(n.ip),age=match?Math.round(now-match.timestamp):null;
    const stale=match&&(!Number.isFinite(age)||age<0||age+Number(match.seconds||0)>20);
    const missing=!n.ip?'Missing switch IP':!match?'Awaiting sample':stale?'Stale sample':match.error?'Poll failed':'';
    for(const r of n.ports){
      const found=!missing&&Array.isArray(match.ports)&&match.ports.find(v=>v.label===r.name);
      const l=g.links.find(t=>t.from===n.id&&t.fromPort===r.id||t.to===n.id&&t.toPort===r.id);
      const health=missing||(!found?'No mapped port':states[found.link]||'Unknown');
      const warnings=[];
      const speed=found&&Number.isFinite(found.speed)?found.speed:0;
      const expected=l?.enabled?Math.max(l.forward,l.reverse):0;
      const known=found&&Number.isFinite(found.rx)&&Number.isFinite(found.tx);
      const level=known&&speed?100*Math.max(found.rx,found.tx)/speed:null;
      if(!found)warnings.push(health);
      else{
        if(l?.enabled&&found.link!==1)warnings.push('Planned link offline');
        if(!l?.enabled&&found.link===1)warnings.push('Unplanned link');
        if(found.link===1&&speed<(l?.speed||r.speed))warnings.push('Lower link rate');
        if(found.errors>0)warnings.push('New errors');
        if(level>=80)warnings.push('High utilization');
        if(!known)warnings.push('Collecting baseline');
      }
      results.push([n.name,r.name,health,age==null?'-':age+' s',l?.speed||r.speed,speed||'-',rounded(expected),
        known?found.rx:'-',known?found.tx:'-',level==null?'-':rounded(level)+'%',found?found.errors??'-':'-',warnings.join(' - ')||'OK']);
    }
  }
  return results;
}
const monitorColumns=['Switch','Port','Status','Age','Plan Mbps','Link Mbps','Plan peak','In Mbps','Out Mbps','Busy','Delta Errors','Check'];
function monitorPanel(){
  return '<section class="op-card"><h3>Managed switch monitor</h3>'+
    '<p>Export the plan, fill in each ifIndex and run switchwatch.py from the server kit on this desk. The adapter reads only those ports. Its session code is discarded when you leave this view.</p>'+
    '<div class="row">'+button('mapping','Port map JSON')+
    '<label>Local session code<input type="password" spellcheck="false" autocomplete="off" data-session-code maxlength="32"></label>'+
    button('watch','Connect','','primary')+button('stop','Disconnect')+button('telemetry','Status CSV')+'</div>'+
    '<p data-poll role="status">Disconnected. Monitoring requires a local adapter with a read-only Net-SNMP profile.</p><div data-telemetry></div></section>';
}
function monitor(ctx,work,g){
  let generation=0,job=null,timer=null,rows=null;
  const poll=work.querySelector('[data-poll]'),field=work.querySelector('[data-session-code]'),output=work.querySelector('[data-telemetry]');
  const stop=()=>{
    generation++;clearTimeout(timer);job?.abort();job=null;rows=null;
    field.value='';poll.textContent='Disconnected from the local adapter.';output.replaceChildren();
  };
  function start(){
    monitorMap(g);
    const token=field.value.trim();
    check(/^[\w-]{32}$/.test(token),'Enter the 32-character session code printed by switchwatch.py.');
    stop();
    const serial=generation;
    const current=()=>serial===generation&&poll.isConnected&&work.contains(poll);
    poll.textContent='Reading the local switch adapter...';
    async function update(){
      if(!current())return;
      job=new AbortController();
      const pending=job,abort=setTimeout(()=>pending.abort(),4000);
      try{
        const res=await fetch('http://127.0.0.1:38272/v1/switches',{headers:{Authorization:'Bearer '+token},
          cache:'no-store',credentials:'omit',redirect:'error',referrerPolicy:'no-referrer',signal:job.signal});
        if(!current())return;
        if(res.status===403){stop();poll.textContent='Session rejected. Enter the current adapter code.';return}
        if(!res.ok)throw Error('Unavailable');
        const sample=await res.json();
        if(!current())return;
        rows=observed(g,sample);
        const warnings=rows.filter(r=>r.at(-1)!=='OK').length;
        poll.textContent='Local adapter connected - '+rows.length+' planned ports - '+warnings+' to review - '+new Date().toLocaleTimeString()+' - Refreshes every five seconds';
        output.innerHTML=grid(monitorColumns,rows.map(r=>[...r.slice(0,-1).map(esc),chip(r.at(-1),r.at(-1)!=='OK')]));
      }catch{
        if(!current())return;
        rows=null;output.replaceChildren();
        poll.textContent='No live data. Check the local adapter and session code. Retrying in five seconds.';
      }finally{
        clearTimeout(abort);
        if(current())timer=setTimeout(update,5000);
      }
    }
    update();
  }
  return {start,stop,export:()=>{check(rows,'Connect to the adapter first.');ctx.csv('Switch-status.csv',[monitorColumns,...rows])}};
}

function render(ctx,work,page){
  const s=ctx.show;
  if(!s){
    work.innerHTML='<div class="op-empty">Choose or create a booking to plan its network.</div>';
    return;
  }
  const p=s.network||empty(),g=graph(s);
  if(ctx.ui.net?.show!==s.id)ctx.ui.net={show:s.id,tab:'Map',node:''};
  const ui=ctx.ui.net;
  if(ctx.ui.networkCable){
    const l=g.links.find(x=>x.cable===ctx.ui.networkCable);
    ui.cable=ctx.ui.networkCable;ui.tab='Links';ui.link=l?.id;ui.node=l?.from;
    ctx.ui.networkCable='';
  }
  const n=byId(g.nodes,ui.node)||g.nodes.find(x=>x.kind==='switch')||g.nodes[0];
  ui.node=n?.id;
  const assigned=new Set(g.links.map(l=>l.cable));
  const freeLines=g.physical.filter(r=>!assigned.has(r.id));
  const peak=g.links.reduce((max,x)=>x.utilization>(max?.utilization??-1)?x:max,null);
  const working=g.links.filter(x=>x.enabled).length;
  const deviceList=g.nodes.map(x=>[x.id,x.name]);
  const vlanList=g.vlans.map(x=>[x.id,x.id+' · '+x.name]);
  const tabs=['Map','Links','Traffic','VLANs','Checks','Monitor'];
  let body='';
  if(ui.tab==='Map'){
    body=n?'<section class="op-card"><div class="op-line"><div class="net-legend"><span>Copper</span><span>Fiber</span><span>High load</span><span>Down</span></div>'+
      select('netFocus','Inspect device',deviceList,n.id)+'</div>'+topology(g,ui)+
      '<small>Select a device to inspect its ports or a link to edit the patch.</small></section>'+rack(g,n,ui):
      '<div class="op-card net-empty"><h3>Build a network for '+esc(s.name)+'</h3><p>Start with a switch and endpoints, or import Ethernet and fiber lines from the saved design. Add flows to check reachability and link capacity.</p>'+
      '<div class="row">'+button('addSwitch','Add a managed switch','','primary')+
      (freeLines.length?button('import','Choose cable runs'):'')+'</div></div>';
  }else if(ui.tab==='Links'){
    const list=ui.cable?g.links.filter(l=>l.cable===ui.cable):g.links;
    const line=freeLines.find(x=>x.id===ui.cable);
    body=(ui.cable?'<div class="op-card"><div class="op-line"><strong>Physical cable · '+esc(ui.cable)+'</strong><div class="row">'+
      (line?button('import','Import line',line.id):'')+button('all','All links')+'</div></div></div>':'')+
      (list.length?linkTable(g,list,!!ctx.trace,ui):'<div class="op-empty">'+(ui.cable&&!line?'No matching network cable in this booking.':'No links patched. Connect two ports or choose a cable to import.')+'</div>');
  }else if(ui.tab==='Monitor')body=monitorPanel();
  else if(ui.tab==='Traffic')body=traffic(g,!!ctx.trace);
  else if(ui.tab==='VLANs'){
    body='<div class="op-card"><div class="op-line"><h3>Virtual networks</h3>'+button('addVlan','+ VLAN')+'</div>'+
      '<p>Use one untagged VLAN on access ports. Assign the same tagged VLANs at both ends of a trunk. New devices start on VLAN '+esc(p.vlans[0].id)+'.</p></div>'+
      grid(['VLAN','Name','Member ports','Flows','Actions'],g.vlans.map(v=>[v.id,esc(v.name),
        g.nodes.reduce((total,x)=>total+x.ports.filter(r=>r.vlans.includes(+v.id)).length,0),g.flows.filter(f=>f.vlan===+v.id).length,
        '<div class="row">'+button('editVlan','Edit',v.id)+button('deleteVlan','Remove',v.id,'danger')+'</div>']));
  }else{
    body='<div class="op-card"><h3>Design checks</h3><p>'+esc(modelNote)+'</p>'+
      (g.warnings.length?'<ol>'+g.warnings.map(w=>'<li>'+esc(w)+'</li>').join('')+'</ol>':'<p>No planning warnings.</p>')+'</div>';
  }
  const tools=button('addNode','+ Device','','primary')+button('addLink','+ Link')+button('addFlow','+ Flow')+
    button('import','Import cables ('+freeLines.length+')')+button('ports','Ports CSV')+button('report','Export print plan');
  work.innerHTML='<div class="net-page"><div class="op-title"><div><h2>Network topology</h2><p>'+esc(s.name)+' · Port planning and switch monitoring</p></div>'+
    '<div class="row">'+tools+'</div></div><div class="op-tiles">'+
    tile('Devices',g.nodes.length,g.nodes.filter(x=>x.kind==='switch').length+' managed switches')+
    tile('Working links',working+' / '+g.links.length,g.links.filter(x=>x.medium==='Fiber').length+' fiber links',working!==g.links.length)+
    tile('Peak link load',peak?pct(peak):'—',peak?.cable||peak?.caption||'No traffic modeled',peak?.utilization>=80)+
    tile('Design checks',g.warnings.length,g.warnings.length?'Review before deployment':'No open warnings',g.warnings.length)+'</div>'+
    '<nav class="row net-tabs" aria-label="Network sections">'+tabs.map(t=>button('tab',t+(t==='Checks'?' ('+g.warnings.length+')':''),t,'','aria-pressed="'+(ui.tab===t)+'"')).join('')+'</nav>'+
    body+'</div>';

  // Keep a selected switch visible even with a large fan-out, without moving the whole desk.
  const viewport=work.querySelector('.net-scroll'),selected=viewport?.querySelector('[aria-pressed="true"]');
  if(selected){
    viewport.scrollTop=selected.offsetTop-(viewport.clientHeight-selected.offsetHeight)/2;
    viewport.scrollLeft=selected.offsetLeft-(viewport.clientWidth-selected.offsetWidth)/2;
  }
  const watch=ui.tab==='Monitor'?monitor(ctx,work,g):null;
  const redraw=()=>render(ctx,work,page);
  const draft=()=>JSON.parse(JSON.stringify(p));
  function save(plan,msg,view={}){
    validatePlan(plan);
    check(ctx.show===s&&(!s.network||s.network===p),'The booking changed. Re-open this editor.');
    s.network=plan;
    Object.assign(ui,view);
    work.ownerDocument.getElementById('modal')?.close();
    ctx.save(msg);
  }
  function upsert(list,item){
    const i=list.findIndex(v=>v.id===item.id);
    if(i<0)list.push(item);
    else list[i]=item;
  }
  function nodeDialog(old,kind='device'){
    const node=old||newNode(ctx.uid,'',kind);
    const count=medium=>node.ports.filter(r=>r.medium===medium).length;
    const form=ctx.openDialog(old?'Edit device':'Add device',
      pair(input('name','Device name',node.name,'required placeholder="FOH switch"'),select('kind','Type',Object.entries(kinds),node.kind))+
      pair(input('location','Location',node.location),input('ip','IPv4 address',node.ip,'placeholder="Optional"'))+
      pair(input('copper','Copper ports',old?count('Copper'):kind==='switch'?8:1,'type="number" min="0" max="256" required'),
        input('fiber','Fiber ports',old?count('Fiber'):kind==='switch'?2:0,'type="number" min="0" max="256" required'))+
      '<div data-switch>'+pair(checkBox('igmp','IGMP snooping',node.igmp),checkBox('qos','QoS enabled',node.qos))+'</div>'+
      '<p>New copper ports start at 1 Gbps and fiber at 10 Gbps. Select a port on the map to change its speed and VLANs.</p>',
      old?'Save device':'Add device',v=>{
        const plan=draft(),next={...node,name:v.name.trim(),kind:v.kind,location:v.location.trim(),ip:v.ip.trim(),
          igmp:v.kind==='switch'&&!!v.igmp,qos:v.kind==='switch'&&!!v.qos,ports:[]};
        for(const medium of media){
          const requested=+v[medium.toLowerCase()],existing=node.ports.filter(r=>r.medium===medium);
          check(Number.isInteger(requested)&&requested>=0&&requested<=256,'Choose 0–256 ports per medium.');
          const patched=port=>g.links.some(l=>l.from===node.id&&l.fromPort===port.id||l.to===node.id&&l.toPort===port.id);
          check(existing.filter(patched).length<=requested,'Unpatch connected ports before removing them.');
          while(existing.length>requested)existing.splice(existing.map(patched).lastIndexOf(false),1);
          while(existing.length<requested){
            const prefix=medium==='Fiber'?'SFP ':'LAN ';
            let i=existing.length+1;
            while([...node.ports,...existing].some(port=>port.name===prefix+i))i++;
            existing.push(newPort(ctx.uid,medium,prefix+i,+plan.vlans[0].id));
          }
          next.ports.push(...existing);
        }
        upsert(plan.nodes,next);
        save(plan,'Device saved.',{node:node.id,tab:'Map',link:'',cable:''});
      });
    const type=form.elements.kind;
    const preset=()=>{
      form.querySelector('[data-switch]').hidden=type.value!=='switch';
      if(!old){
        form.elements.copper.value=type.value==='switch'?8:1;
        form.elements.fiber.value=type.value==='switch'?2:type.value==='converter'?1:0;
      }
    };
    type.onchange=preset;preset();
  }
  function portDialog(r){
    const form=ctx.openDialog(n.name+' · '+r.name,
      pair(input('name','Port name',r.name,'required'),input('speed',r.medium+' speed (Mbps)',r.speed,'type="number" min=".001" step=".001" max="800000" required'))+
      select('mode','Port mode',selectList(['Access','Trunk']),r.mode)+
      '<fieldset class="net-vlans"><legend>VLAN membership</legend>'+p.vlans.map(v=>checkBox('v'+v.id,v.id+' · '+v.name,r.vlans.includes(+v.id))).join('')+'</fieldset>'+
      '<p>Select one VLAN for access or one or more tagged VLANs for a trunk.</p>'+
      checkBox('bulk','Apply mode, speed and VLANs to every '+r.medium.toLowerCase()+' port on this device',false),
      'Save port',v=>{
        const plan=draft(),selected=p.vlans.filter(x=>v['v'+x.id]).map(x=>+x.id);
        for(const target of byId(plan.nodes,n.id).ports){
          if(target.id===r.id)target.name=v.name.trim();
          if(target.id===r.id||v.bulk&&target.medium===r.medium)Object.assign(target,{mode:v.mode,vlans:selected,speed:+v.speed});
        }
        save(plan,'Port settings saved.');
      });
    form.querySelector('fieldset').onchange=e=>{
      if(e.target.checked&&form.elements.mode.value==='Access')for(const box of form.querySelectorAll('fieldset input'))box.checked=box===e.target;
    };
  }
  function linkDialog(old,port){
    check(g.nodes.length>=2,'Add two devices first, or import cables.');
    const start=old?.from||n.id,end=old?.to||g.nodes.find(x=>x.id!==start).id;
    const lineList=g.physical.filter(r=>!assigned.has(r.id)||r.id===old?.cable);
    const form=ctx.openDialog(old?'Edit link':'Patch link',
      select('cable','Show cable',[['','Manual · no cable assigned'],...lineList.map(r=>[r.id,r.id+' · '+r.medium+' · '+r.from+' → '+r.to])],old?.cable||ui.cable)+
      '<p data-line></p>'+pair(select('from','Device A',deviceList,start),select('fromPort','Port A',[],''))+
      pair(select('to','Device B',deviceList,end),select('toPort','Port B',[],''))+
      pair(input('rate','Link rate (Mbps)',old?.rate,'type="number" min=".001" max="800000" step=".001" placeholder="Auto · profile or ports"'),
        select('linkMode','VLAN settings',[['keep','Keep individual port settings'],['Access','Make both access ports'],['Trunk','Make both tagged trunks']],'keep'))+
      '<fieldset class="net-vlans" hidden><legend>Assign VLANs to both ends</legend>'+p.vlans.map(v=>checkBox('v'+v.id,v.id+' · '+v.name,false)).join('')+'</fieldset>'+
      checkBox('enabled','Link enabled for route planning',old?.enabled??true)+'<p>Only free ports and the current patch are available. Turn a link off to test another route.</p>',
      old?'Save link':'Connect',v=>{
        const plan=draft(),line=byId(lineList,v.cable);
        const l={id:old?.id||ctx.uid(),from:v.from,fromPort:v.fromPort,to:v.to,toPort:v.toPort,cable:v.cable,code:line?.code||'',enabled:!!v.enabled,rate:v.rate?+v.rate:null};
        for(const which of ['from','to']){
          const r=byId(byId(plan.nodes,l[which]).ports,l[which+'Port']);
          check(r,'Choose a free port at each end.');
          check(!line||r.medium===line.medium,'Match both ports to the cable type.');
          if(v.linkMode!=='keep'){
            r.mode=v.linkMode;r.vlans=p.vlans.filter(x=>v['v'+x.id]).map(x=>+x.id);
          }
        }
        upsert(plan.links,l);
        save(plan,'Link saved.',{link:l.id,tab:'Links',cable:'',node:l.from});
      });
    const fields=form.elements;
    const used=new Set(g.links.filter(x=>x.id!==old?.id).flatMap(l=>[slot(l.from,l.fromPort),slot(l.to,l.toPort)]));
    function refresh(initial=false){
      const line=byId(lineList,fields.cable.value);
      form.querySelector('[data-line]').textContent=(old?.cable&&!byId(lineList,old.cable)?'The previous label is missing. ':'')+
        (line?line.media+' · '+line.status+' · '+line.signal+(line.code!==old?.code&&old?.cable===line.id?' · Saving will adopt this new label.':''):'This planned link will need a cable assignment.');
      for(const which of ['from','to']){
        const id=fields[which].value,portField=fields[which+'Port'];
        const choices=byId(g.nodes,id).ports.filter(r=>!used.has(slot(id,r.id))&&(!line||r.medium===line.medium));
        const preselect=initial?(old?.[which+'Port']||(which==='from'?port:'')):portField.value;
        const matching=which==='to'&&byId(byId(g.nodes,fields.from.value).ports,fields.fromPort.value);
        const preferred=choices.find(x=>x.id===preselect)||choices.find(x=>x.medium===matching?.medium);
        portField.innerHTML=choices.length?options(choices.map(r=>[r.id,r.name+' · '+r.medium+' · '+formatSpeed(r.speed)]),preferred?.id):'<option value="">No compatible open ports</option>';
      }
    }
    for(const k of ['cable','from','to','fromPort'])fields[k].onchange=()=>refresh();
    fields.linkMode.onchange=()=>{form.querySelector('fieldset').hidden=fields.linkMode.value==='keep'};
    refresh(true);
  }
  function flowDialog(old){
    check(g.nodes.length>=2,'Add a source and receiver first.');
    const start=old?.from||n.id;
    ctx.openDialog(old?'Edit traffic flow':'Add traffic flow',
      pair(input('name','Flow name',old?.name,'required placeholder="Main camera"'),select('protocol','Protocol',selectList(protocols),old?.protocol))+
      pair(select('from','Sender',deviceList,start),select('to','Receiver',deviceList,old?.to||g.nodes.find(x=>x.id!==start).id))+
      pair(select('vlan','VLAN',vlanList,old?.vlan),input('mbps','Total rate (Mbps)',old?.mbps,'type="number" min=".001" step=".001" max="800000" required'))+
      input('group','Multicast group or stream ID',old?.group,'placeholder="Leave blank for unicast"')+
      checkBox('redundant','Require an alternate route on separate links',old?.redundant)+
      '<p>Include packet overhead in the rate. For multicast, enter the same group and rate on each receiver flow.</p>',
      'Save flow',v=>{
        const plan=draft();
        upsert(plan.flows,{id:old?.id||ctx.uid(),name:v.name.trim(),protocol:v.protocol,from:v.from,to:v.to,vlan:+v.vlan,
          mbps:+v.mbps,group:v.group.trim(),redundant:!!v.redundant});
        save(plan,'Traffic model updated.',{tab:'Traffic'});
      });
  }
  function vlanDialog(old){
    ctx.openDialog(old?'Edit VLAN':'Add VLAN',
      pair(input('id','VLAN ID',old?.id,'required type="number" min="1" max="4094"'),input('name','Name',old?.name,'required')),
      'Save VLAN',v=>{
        const plan=draft(),next={id:v.id,name:v.name.trim()};
        if(old){
          Object.assign(byId(plan.vlans,old.id),next);
          for(const x of plan.nodes)for(const r of x.ports)r.vlans=r.vlans.map(id=>id===+old.id?+next.id:id);
          for(const f of plan.flows)if(f.vlan===+old.id)f.vlan=+next.id;
        }else plan.vlans.push(next);
        save(plan,'VLAN saved.');
      });
  }
  function importDialog(id){
    check(freeLines.length,'No unassigned Ethernet or fiber lines. Refresh gear after saving cable paths in the room.');
    const form=ctx.openDialog('Choose cable runs',
      '<p>Use only lines intended for this network. Matching device names are grouped. Confirm the inferred device types, port labels and speeds on the map.</p>'+
      checkBox('allLines','Select all',false)+'<div class="net-lines">'+freeLines.map((r,i)=>checkBox('line'+i,r.id+' · '+r.from+' → '+r.to+' · '+r.media,r.id===id)).join('')+'</div>',
      'Import selected',v=>{
        const plan=draft(),selected=freeLines.filter((r,i)=>v['line'+i]);
        check(selected.length,'Choose at least one line.');
        const count=importRuns(plan,selected,ctx.uid);
        const link=plan.links.find(l=>l.cable===selected[0].id);
        save(plan,'Imported '+count+' cable run'+(count===1?'':'s')+'.',{tab:'Map',link:link.id,node:link.from,cable:''});
      });
    form.elements.allLines.onchange=e=>{for(const box of form.querySelectorAll('.net-lines input'))box.checked=e.target.checked};
  }
  function remove(action,id){
    const key={deleteNode:'nodes',deleteLink:'links',deleteFlow:'flows',deleteVlan:'vlans'}[action];
    const plan=draft(),row=byId(plan[key],id);
    if(key==='vlans'){
      check(plan.vlans.length>1,'Keep at least one VLAN.');
      check(!plan.nodes.some(x=>x.ports.some(r=>r.vlans.includes(+id)))&&!plan.flows.some(f=>f.vlan===+id),'Move ports and flows to another VLAN first.');
    }
    let message='Remove '+(row.name||row.cable||'this link')+' from the network plan?';
    if(key==='nodes'){
      const keep=x=>x.from!==id&&x.to!==id;
      plan.links=plan.links.filter(keep);plan.flows=plan.flows.filter(keep);
      message+=' This also removes '+(p.links.length-plan.links.length)+' links and '+(p.flows.length-plan.flows.length)+' flows.';
    }
    plan[key]=plan[key].filter(x=>x.id!==id);
    ctx.confirmAction('Remove from network',message+' Physical cable records are kept.',()=>save(plan,'Network plan updated.',{link:'',cable:''}),'Remove');
  }
  function focus(id){
    ui.node=id;ui.link='';redraw();
  }
  work.onchange=e=>{if(e.target.name==='netFocus')focus(e.target.value)};
  work.onclick=e=>{
    const target=e.target.closest('[data-net]');
    if(!target)return;
    const {net:action,id}=target.dataset;
    try{
      switch(action){
        case 'mapping':ctx.download('Switch-ports.json',new Blob([JSON.stringify(monitorMap(g),null,2)],{type:'application/json'}));break;
        case 'watch':watch.start();break;
        case 'stop':watch.stop();break;
        case 'telemetry':watch.export();break;
        case 'tab':watch?.stop();ui.tab=id;ui.cable='';redraw();break;
        case 'all':ui.cable='';ui.link='';redraw();break;
        case 'focus':focus(id);break;
        case 'addSwitch':nodeDialog(null,'switch');break;
        case 'addNode':nodeDialog();break;
        case 'editNode':nodeDialog(byId(p.nodes,id));break;
        case 'port':portDialog(byId(n.ports,id));break;
        case 'addLink':linkDialog();break;
        case 'editLink':linkDialog(byId(p.links,id));break;
        case 'patch':linkDialog(null,id);break;
        case 'addFlow':flowDialog();break;
        case 'editFlow':flowDialog(byId(p.flows,id));break;
        case 'addVlan':vlanDialog();break;
        case 'editVlan':vlanDialog(byId(p.vlans,id));break;
        case 'import':importDialog(id||ui.cable);break;
        case 'deleteNode':case 'deleteLink':case 'deleteFlow':case 'deleteVlan':remove(action,id);break;
        case 'ports':ctx.csv('Network-ports.csv',portRows(g));break;
        case 'report':ctx.download('Network-plan.html',new Blob([report(s,g)],{type:'text/html'}));break;
        case 'trace':ctx.trace(id);break;
      }
    }catch(error){ctx.toast(error.message)}
  };
}

// Exercise the same rendering and routing used in a booking, with no writes to the user's data.
function review(ctx,work){
  let id=0;
  const s={id:'network-review',name:'Network review',network:empty(),production:{cables:[
    {id:'LAN-A',from:'FOH',to:'Switch',media:'Cat6 RJ45'},
    {id:'LAN-B',from:'Switch',to:'Stage',media:'OM4 duplex LC'}
  ]}};
  importRuns(s.network,runs(s),()=>String(++id));
  const [a,,b]=s.network.nodes;
  s.network.flows.push({id:'flow',name:'Review',from:a.id,to:b.id,vlan:1,mbps:10,protocol:'NDI',group:'',redundant:false});
  const test={...ctx,show:s,ui:{},db:{shows:[s]},toast:message=>{throw Error(message)}};
  try{
    validate(test.db);
    const g=graph(s);
    check(g.flows[0].path.length===2&&g.links.every(l=>l.forward===10),'Test routing failed.');
    render(test,work,'network');
    check(work.querySelectorAll('.net-canvas button').length===3,'Device map did not render.');
    work.querySelector('[data-net="tab"][data-id="Traffic"]').click();
    check(work.textContent.includes('LAN-A')&&work.textContent.includes('LAN-B'),'Flow documentation missing.');
    return true;
  }finally{
    work.replaceChildren();work.onclick=work.onchange=null;
  }
}
const api={empty,validate,graph,monitorMap,observed,issues,runs,importRuns,portRows,flowRows,report,render,review};
root.TSAVNetwork=api;
if(typeof module!=='undefined')module.exports=api;
})(globalThis);
