/* Event Production Planner truck pack. Storage uses cm and kg. X starts at the truck nose,
   Y at the left wall in the plan, and Z at the floor. Cases stay upright. */
(function (root) {
  'use strict';
const Units=globalThis.TSAVUnits || require("./units.js");
  const EPS = 1e-6;
  const INCH = 2.54, POUND = 0.45359237;
  const positive = n => Number.isFinite(+n) && +n > 0;
  const amount = n => positive(n) ? +n : 0;
  const count = n => Number.isSafeInteger(+n) && +n > 0 ? +n : 0;
  const label = text => String(text || '').trim();
  const groupOf = c => label(c.group).toLowerCase();
  const volume = c => c.length * c.width * c.height;
  const area = c => c.length * c.width;
  const span = c => Math.max(c.length, c.width);
  const dimensions = c => ['length', 'width', 'height'].every(k => positive(c[k]));
  const vehicleDefault = () => ({name:'Box truck', length:288*INCH, width:96*INCH, height:96*INCH,
    doorW:null, doorH:null, payload:null, reserve:null});
  const newCase = () => ({name:'', group:'', length:30*INCH, width:24*INCH, height:30*INCH,
    rotate:true, floor:false, accepts:'none', allow:'', top:null, tare:null, gross:null, contents:[]});

  // Measured loaded mass takes precedence over calculated case + equipment.
  // Unknown weights are never used to approve a stack or claim a payload margin.
  function prepare(cases, inventory) {
    const lookup = new Map(inventory.map(item => [String(item.id),item]));
    const assigned = new Map(), missing = new Map();
    const result = cases.map((c, i) => {
      let known = positive(c.tare), total = amount(c.tare), units = 0, orphan = false;
      const contents = [];
      for (const line of Array.isArray(c.contents) ? c.contents : []) {
        if (!line || typeof line!=='object') continue;
        const id = String(line.id), item = lookup.get(id), qty = count(line.qty);
        if (!qty) continue;
        units += qty;
        assigned.set(id, (assigned.get(id) || 0) + qty);
        if (!item) { orphan = true; missing.set(id, line.label || 'Removed item'); }
        if (!item || !positive(item.mass) || item.estimated) known = false;
        else total += qty * +item.mass;
        contents.push({id, qty, label: item ? item.label : line.label || 'Removed item', missing:!item});
      }
      // Edits to the source inventory can invalidate an older measured weight.
      // Retain the known lower bound and require reweighing when they conflict.
      const reweigh=positive(c.gross) && +c.gross+EPS < total;
      return {...c, no:i+1, length:amount(c.length), width:amount(c.width), height:amount(c.height),
        mass:positive(c.gross) && !reweigh ? +c.gross : total, known:!reweigh && (positive(c.gross) || known),
        units, orphan, contents, reweigh};
    });
    const balance = inventory.map(item => ({...item, assigned:assigned.get(String(item.id)) || 0,
      delta:count(item.qty) - (assigned.get(String(item.id)) || 0)}));
    return {cases:result, balance, missing};
  }
  function accepts(base, top) {
    if (top.floor || !top.known || !positive(base.top)) return false;
    const group = groupOf(top);
    if (base.accepts === 'any') return true;
    if (!group) return false;
    if (base.accepts === 'same') return group === groupOf(base);
    if (base.accepts === 'list') return String(base.allow || '').toLowerCase().split(',').some(s => s.trim() === group);
    return false;
  }
  function fitsWeight(base, c) {
    if (!accepts(base,c)) return false;
    for (let b=base; b; b=b.base) {
      if (b.above + c.mass > Number(b.top) + EPS) return false;
    }
    return true;
  }
  const overlap = (a,b) => Math.min(a.x+a.length,b.x+b.length)-Math.max(a.x,b.x)>EPS &&
    Math.min(a.y+a.width,b.y+b.width)-Math.max(a.y,b.y)>EPS;
  const inside = (a,b) => a.x >= b.x - EPS && a.y >= b.y - EPS &&
    a.x+a.length <= b.x+b.length+EPS && a.y+a.width <= b.y+b.width+EPS;

  // Maximal rectangles overlap by design. Subtract the footprint from every
  // intersecting free rectangle, then discard duplicates and contained ones.
  function subtract(free, box) {
    const list = [];
    for (const r of free) {
      if (!overlap(r,box)) { list.push(r); continue; }
      const x2 = box.x+box.length, y2 = box.y+box.width;
      if (box.x > r.x+EPS) list.push({...r, length:box.x-r.x});
      if (box.y > r.y+EPS) list.push({...r, width:box.y-r.y});
      if (x2 < r.x+r.length-EPS) list.push({...r, x:x2, length:r.x+r.length-x2});
      if (y2 < r.y+r.width-EPS) list.push({...r, y:y2, width:r.y+r.width-y2});
    }
    return list.filter((r,i) => !list.some((s,j) => i!==j && inside(r,s) && (j<i || !inside(s,r))));
  }
  function less(a,b) {
    if (!b) return true;
    for (let j=0; j<a.length; j++) if (Math.abs(a[j]-b[j])>EPS) return a[j]<b[j];
    return false;
  }
  function orientations(c,v) {
    const list = [{length:c.length, width:c.width, turned:false}];
    if (c.rotate && Math.abs(c.length-c.width)>EPS) list.push({length:c.width, width:c.length, turned:true});
    return list.filter(o => !positive(v.doorW) || o.width <= +v.doorW+EPS);
  }
  function checkEnvelope(c,v) {
    if (!dimensions(v)) return 'Invalid truck size';
    if (!dimensions(c)) return 'Missing case size';
    if (c.height > +v.height+EPS) return 'Above ceiling';
    if (positive(v.doorH) && c.height > +v.doorH+EPS) return 'Too tall for door';
    const opts = orientations(c,v);
    if (!opts.length) return 'Too wide for door';
    if (!opts.some(o => o.length<=+v.length+EPS && o.width<=+v.width+EPS)) return 'Exceeds truck footprint';
    return '';
  }
  const canSupport = c => c.accepts && c.accepts!=='none' && positive(c.top);
  // Each upper rectangle belongs to one case. There is no bridging between
  // adjacent lids, and every descendant consumes the capacity of all ancestors.
  function attempt(v, sorted, mode) {
    const surfaces = [{base:null, z:0, free:[{x:0,y:0,length:+v.length,width:+v.width}]}];
    const placed = [], rejected = [];
    let mass=0, unknown=0, used=0, end=0, floorArea=0, highest=0;
    for (const c of sorted) {
      const issue = checkEnvelope(c,v);
      if (issue) { rejected.push({...c,reason:issue}); continue; }
      if (positive(v.payload) && mass+c.mass > +v.payload+EPS) {
        rejected.push({...c,reason:'Payload exceeded'}); continue;
      }
      let best=null, rank=null;
      const opts=orientations(c,v);
      for (const s of surfaces) {
        if (s.z+c.height > +v.height+EPS || !s.free.length || (s.base && !fitsWeight(s.base,c))) continue;
        for (const r of s.free) for (const o of opts) {
          const dx = r.length-o.length, dy = r.width-o.width;
          if (dx < -EPS || dy < -EPS) continue;
          const short = Math.min(dx,dy), long = Math.max(dx,dy);
          const far = r.x+o.length, wall = r.y+o.width;
          const score = mode === 'grid' ? [s.base?0:1,
            -Math.floor((r.length+EPS)/o.length)*Math.floor((r.width+EPS)/o.width),far,wall,s.z] :
            mode === 'floor' ? [s.z,far,short,wall,long] :
            mode === 'tight' ? [s.base?0:1,short,long,far,wall,s.z] :
            mode === 'row' ? [s.base?0:1,far,dy,wall,short,s.z] :
            mode === 'across' ? [s.base?0:1,dy,far,wall,short,s.z] :
            [Math.max(end,far),s.base?0:1,far,short,wall,s.z];
          if (less(score,rank)) { rank=score; best={s,x:r.x,y:r.y,...o}; }
        }
      }
      if (!best) {
        let reason='No compatible space';
        if (c.floor) reason='No floor space';
        else if (!c.known) reason='No floor space · weight needed to stack';
        else if (surfaces.some(s=>s.base && accepts(s.base,c) && !fitsWeight(s.base,c) &&
          s.z+c.height<=+v.height+EPS && s.free.some(r=>opts.some(o=>r.length+EPS>=o.length && r.width+EPS>=o.width))))
          reason='Would exceed lid limit';
        rejected.push({...c,reason}); continue;
      }
      const {s,x,y,length,width,turned}=best;
      const box={...c,x,y,z:s.z,length,width,turned,above:0,base:s.base,tier:s.base?s.base.tier+1:1};
      s.free=subtract(s.free,box);
      for (let b=s.base; b; b=b.base) b.above+=c.mass;
      if (canSupport(box) && s.z+c.height < +v.height-EPS) surfaces.push({
        base:box,z:s.z+c.height,free:[{x,y,length,width}]
      });
      placed.push(box); mass+=c.mass; used+=volume(c);
      if (!c.known) unknown++;
      end=Math.max(end,x+length); highest=Math.max(highest,s.z+c.height);
      if (!s.base) floorArea+=length*width;
    }
    // Front to rear by floor row. A support and the cases on it load together.
    const ancestor = c => { while(c.base) c=c.base; return c; };
    placed.sort((a,b) => {
      const l=ancestor(a), r=ancestor(b);
      return l.x-r.x || l.y-r.y || a.z-b.z || a.x-b.x || a.y-b.y;
    });
    placed.forEach((c,i)=>{c.order=i+1;});
    return {placed,rejected,mass,unknown,used,end,highest,floorArea,mode};
  }
  function validate(v,plan) {
    const errors=[], loaded=new Set(), supported=new Map();
    let total=0;
    for (const c of plan.placed) {
      if (loaded.has(c.no) || !dimensions(c) || ![c.x,c.y,c.z].every(Number.isFinite) ||
        Math.min(c.x,c.y,c.z)<-EPS || c.z+c.height>+v.height+EPS ||
        !inside(c,{x:0,y:0,length:+v.length,width:+v.width})) errors.push('Bounds or duplicate '+c.no);
      if ((positive(v.doorW) && c.width > +v.doorW+EPS) || (positive(v.doorH) && c.height > +v.doorH+EPS))
        errors.push('Door '+c.no);
      if (c.base) {
        if (!loaded.has(c.base.no) || !inside(c,c.base) || Math.abs(c.z-c.base.z-c.base.height)>EPS ||
          !accepts(c.base,c)) errors.push('Support '+c.no);
        for (let b=c.base; b; b=b.base) supported.set(b,(supported.get(b)||0)+c.mass);
      } else if (Math.abs(c.z)>EPS) errors.push('Floating '+c.no);
      loaded.add(c.no);
      total+=c.mass;
      for (const p of plan.placed) {
        if (p===c) break;
        if (Math.min(c.z+c.height,p.z+p.height) - Math.max(c.z,p.z)>EPS && overlap(c,p))
          errors.push('Overlap '+c.no+' / '+p.no);
      }
    }
    for (const [b,mass] of supported) if (mass>+b.top+EPS) errors.push('Overloaded lid '+b.no);
    if (positive(v.payload) && total > +v.payload+EPS) errors.push('Over payload');
    return errors;
  }
  // Rear door at +X. Test a straight pull to the door, including any load
  // on the lid. An unassigned wave is unknown and cannot prove clearance.
  function obstructions(placed) {
    const conflicts=[];
    for(const c of placed) if(count(c.wave)) for(const b of placed) {
      if(!(count(b.wave)>count(c.wave))) continue;
      const above=b.z>=c.z+c.height-EPS && overlap(c,b);
      const behind=b.x>=c.x+c.length-EPS &&
        Math.min(c.y+c.width,b.y+b.width)>Math.max(c.y,b.y)+EPS &&
        Math.min(c.z+c.height,b.z+b.height)>Math.max(c.z,b.z)+EPS;
      if(above || behind)conflicts.push({caseNo:c.no,blocker:b.no,above});
    }
    return conflicts;
  }
  function pack(v, cases) {
    const bySupport = c => canSupport(c)?1:0;
    const strategies = [
      ['grid',area,bySupport], ['row',bySupport,area], ['tight',volume,area],
      ['across',span,area], ['floor',area,volume], ['row',c=>-c.mass,area],
      ['compact',bySupport,c=>-area(c)], ['tight',c=>c.floor?1:0,area],
      ['compact',c=>-area(c),volume], ['row',c=>c.width,area]
    ];
    let best=null, bestRank=null;
    const waves=cases.some(c=>count(c.wave));
    // Keep the original packing alternatives so a wave preference never
    // forces us to reject an otherwise packable case.
    const options=waves?[...strategies.map(s=>[...s,true]),...strategies]:strategies;
    for (const [mode,first,second,byWave] of options) {
      const sorted=[...cases].sort((a,b)=>(byWave && count(b.wave)-count(a.wave)) || first(b)-first(a) || second(b)-second(a) || a.no-b.no);
      const trial=attempt(v,sorted,mode);
      trial.blocks=waves?obstructions(trial.placed):[];
      const rank=[trial.rejected.length,-trial.used,trial.blocks.length,trial.end,trial.highest,trial.floorArea];
      if (less(rank,bestRank)) { best=trial; bestRank=rank; }
    }
    const errors=validate(v,best);
    if (errors.length) throw new Error('Load validation failed. '+errors.join(', '));
    return best;
  }

  const number = (n,places=1) => Number((Number(n)||0).toFixed(places));
  const serial = no => String(no).padStart(2,'0');
  const caseTag = c => serial(c.tag||c.no);
  function units(unit) {
    const metric=unit==='cm', sizeFactor=metric?1:INCH, massFactor=metric?1:POUND;
    const sizeUnit=metric?'cm':'in', weightUnit=metric?'kg':'lb';
    return {
      sizeFactor,massFactor,sizeUnit,weightUnit,
      size:n=>number(n/sizeFactor,2), weight:n=>number(n/massFactor,2),
      measure:n=>number(n/sizeFactor,2)+' '+sizeUnit,
      weigh:n=>number(n/massFactor,2)+' '+weightUnit,
      dims:c=>[c.length,c.width,c.height].map(n=>number(n/sizeFactor,2)).join(' × ')+' '+sizeUnit,
      load:c=>c.known?number(c.mass/massFactor,2)+' '+weightUnit:
        c.mass?'≥ '+number(c.mass/massFactor,2)+' '+weightUnit:'Unknown',
    };
  }
  function readTruck(ctx) {
    const truck=ctx.state.truck||{};
    const cases=Array.isArray(truck.cases)?truck.cases.filter(c=>c && typeof c==='object'):[];
    let nextTag=cases.reduce((n,c)=>Math.max(n,count(c.tag)+1),count(truck.nextTag)||1);
    const used=new Set();
    const tagged=cases.map(c=>{
      const tag=count(c.tag) && !used.has(+c.tag)?+c.tag:nextTag++;
      used.add(tag);
      return {...c,tag};
    });
    return {unit:Units.forScene(ctx,truck.unit!=='cm').suffix('size'), vehicle:{...vehicleDefault(),...truck.vehicle},
      cases:tagged, nextTag, custom:!!truck.custom};
  }
  function analyze(ctx) {
    const truck=readTruck(ctx), v=truck.vehicle, u=units(truck.unit);
    const items=ctx.items().map(row=>({id:String(row.key),label:label(row.name)||String(row.key),
      category:row.category, qty:count(row.qty), mass:amount(row.massKg),
      estimated:!!(row.massEstimated||row.estimated)}));
    const prep=prepare(truck.cases,items), plan=pack(v,prep.cases);
    const loose = prep.balance.reduce((s,b)=>s+Math.max(0,b.delta),0);
    const excess = prep.balance.filter(b=>b.delta<0).length+prep.missing.size;
    const cased = prep.cases.reduce((s,b)=>s+b.mass,0);
    const looseKnown = b => positive(b.mass) && !b.estimated;
    const looseMass = prep.balance.reduce((s,b)=>s+(b.delta>0 && looseKnown(b)?b.delta*b.mass:0),0);
    const looseMissing = prep.balance.reduce((s,b)=>s+(b.delta>0 && !looseKnown(b)?b.delta:0),0);
    const full = cased+looseMass, left = Math.max(0, full-plan.mass);
    const unknownCases = prep.cases.filter(b=>!b.known).length;
    const unknown = unknownCases + looseMissing;
    const margin = positive(v.payload) ? +v.payload-full : null;
    const over = margin!==null && margin < -EPS;
    const reserveWarning = margin!==null && !over && positive(v.reserve) && margin < +v.reserve-EPS;
    const warnings = [];
    const add = (level,message) => warnings.push({level,message});
    if(plan.blocks.length) {
      const {caseNo,blocker}=plan.blocks[0];
      add('warn',plan.blocks.length+' unload conflicts. #'+caseTag(prep.cases[caseNo-1])+' needs #'+caseTag(prep.cases[blocker-1])+' moved first. Review Cases & scans in Crew packets.');
    }
    if(prep.cases.some(c=>count(c.wave))&&prep.cases.some(c=>!count(c.wave)))
      add('warn','Assign every case an unload wave to check the full order.');
    if (plan.rejected.length) add('error','Cases left off the truck · '+plan.rejected.length+'. Check the load list.');
    if (loose) add('warn','Required units without a case · '+loose+'.');
    if (excess) add('warn','Inventory lines over-assigned or removed · '+excess+'.');
    if (prep.cases.length || loose) {
      if (!truck.custom) add('warn','Using an example cargo box. Enter the actual truck dimensions.');
      if (unknownCases) add('warn','Cases missing weights · '+unknownCases+'. Enter loaded weights or tare and unit weights.');
      const stale=prep.cases.filter(b=>b.reweigh);
      if (stale.length) add('error','Inventory weights exceed the measured total. Reweigh '+stale.map(b=>'#'+caseTag(b)).join(', ')+'.');
      if (looseMissing) add('warn','Loose items missing unit weights · '+looseMissing+'. Enter weights in Inventory.');
      if (!positive(v.payload)) add('warn','Truck payload limit missing. Weight check pending.');
      else if (over) add('error','Requested pack exceeds payload by '+(unknown?'at least ':'')+u.weigh(-margin)+'.');
      else if (reserveWarning) add('warn','Available payload is below the warning reserve of '+u.weigh(v.reserve)+'.');
      if (!positive(v.doorW) || !positive(v.doorH)) add('warn','Door clearance incomplete. Enter the usable opening.');
    }
    return {truck,v,u,display:Units.forScene(ctx),plan,prep,loose,excess,cased,looseMass,looseMissing,full,left,unknown,unknownCases,
      margin,over,reserveWarning,warnings};
  }
  const issues = ctx => analyze(ctx).warnings;

  // The common exporter handles quoting. Guard formulas in user-entered text
  // here as well so this module can also be used with a basic CSV writer.
  function manifest(a) {
    const {plan,v,prep}=a;
    const present=n=>a.display.active?n:number(n,3);
    const rows=[['Vehicle','Box length cm','Box width cm','Box height cm','Door width cm','Door height cm',
      'Payload kg','Status','Load order','Case ID','Case','Group','From nose cm','Across cm','Up cm',
      'Length cm','Width cm','Height cm','Turned 90 deg','Tier','On case','Loaded kg','Known minimum kg',
      'Supported kg','Lid limit kg','Contents','Case tag','Check']];
    const vehicle=[v.name,v.length,v.width,v.height,v.doorW||'',v.doorH||'',v.payload||''];
    const checks=a.warnings.map(w=>w.message).join(' / ');
    const allCases=[...plan.placed,...plan.rejected];
    for (const c of allCases) {
      rows.push([...vehicle,c.reason||'Planned',c.order||'',caseTag(c),c.name,c.group,
        ...[c.x,c.y,c.z,c.length,c.width,c.height].map(n=>n==null?'':present(n)),
        c.reason?'':(c.turned?'Yes':'No'),c.tier||'',c.base?caseTag(c.base):'',
        c.known?present(c.mass):'',present(c.mass),c.reason?'':present(c.above),canSupport(c)?c.top:'',
        c.contents.map(line=>line.qty+' × '+line.label+(line.missing?' [removed]':'')).join(' | '),c.id,checks]);
    }
    for (const b of prep.balance) if (b.delta) {
      const row=Array(rows[0].length).fill('');
      row.splice(0,vehicle.length,...vehicle);
      row[7]=b.delta>0?'Needs a case':'Over-assigned';
      row[25]=Math.abs(b.delta)+' × '+b.label; row[27]=checks;
      rows.push(row);
    }
    rows[0].push('Requested pack kg','Aboard kg','Left off kg','Weight complete','Payload minus requested kg','Reserve kg','Payload status');
    for (let i=1;i<rows.length;i++) rows[i].push(present(a.full),present(plan.mass),present(a.left),
      a.unknown?'No, minimum only':'Yes',a.margin===null?'':present(a.margin),v.reserve||'',
      a.over?'Over limit':a.margin===null?'No limit entered':a.unknown?'Unknown':a.reserveWarning?'Low reserve':'Under or at limit');
    // Include both systems so the same file works for rental shops and crews
    // that mark the trailer in inches and record payload in pounds.
    rows[0].push('From nose in','Across in','Up in','Length in','Width in','Height in','Case lb','Payload lb',
      'Requested pack lb','Aboard lb','Left off lb','Payload minus requested lb','Reserve lb');
    for (let i=1;i<rows.length;i++) {
      const c=allCases[i-1];
      const lengths=c?[c.x,c.y,c.z,c.length,c.width,c.height]:Array(6).fill(null);
      const weights=[c?.known?c.mass:null,v.payload||null,a.full,plan.mass,a.left,a.margin,v.reserve||null];
      rows[i].push(...lengths.map(n=>n==null?'':number(n/INCH,3)),...weights.map(n=>n==null?'':number(n/POUND,3)));
    }
    rows[0].push('Department','Destination','Unload wave','Blocked by');
    for(let i=1;i<rows.length;i++){
      const c=allCases[i-1];
      rows[i].push(c?.department||'',c?.destination||'',c?.wave||'',
        plan.blocks.filter(b=>b.caseNo===c?.no).map(b=>'#'+caseTag(prep.cases[b.blocker-1])).join(', '));
    }
    const report=a.display.columns(rows,{1:'size',2:'size',3:'size',4:'size',5:'size',6:'mass',
      12:'size',13:'size',14:'size',15:'size',16:'size',17:'size',21:'mass',22:'mass',23:'mass',24:'mass',
      28:'mass',29:'mass',30:'mass',32:'mass',33:'mass'},Array.from({length:13},(_,i)=>35+i));
    return report.map(row=>row.map(val=>typeof val==='string' && /^\s*[=+@-]/.test(val)?"'"+val:val));
  }

  const colors=['#57ddc8','#77b5fb','#f7be77','#c5a2ff','#ee98b0'];
  function diagram(a,selected,tier,esc) {
    const {v,u,plan}=a;
    if (!dimensions(v)) return '<p class="bad">Set a valid cargo box size to preview the load.</p>';
    const L=+v.length, W=+v.width, H=+v.height;
    const perspective=tier===0;
    const sx=perspective?0.54:0, sy=perspective?0.62:1, sz=perspective?0.94:0;
    const k=Math.min(1020/(L+sx*W), (perspective?355:320)/(sy*W+sz*H));
    const h=sy*W*k+sz*H*k+92, ox=(1140-(L+sx*W)*k)/2;
    const project=(x,y,z)=>[ox+(x+sx*y)*k, 36+(sy*y+sz*(H-z))*k];
    const path=pts=>pts.map(p=>project(...p).map(n=>number(n,3)).join(',')).join(' ');
    const rect=(x,y,z,l,w)=>[[x,y,z],[x+l,y,z],[x+l,y+w,z],[x,y+w,z]];
    const line=(p,q,cl='')=>'<line class="'+cl+'" x1="'+p[0]+'" y1="'+p[1]+'" x2="'+q[0]+'" y2="'+q[1]+'"/>';
    const text=(p,str,size,cl='')=>'<text class="'+cl+'" x="'+p[0]+'" y="'+p[1]+'" font-size="'+size+'">'+esc(str)+'</text>';
    let marks='<polygon class="truck-deck" points="'+path(rect(0,0,0,L,W))+'"/>';
    const step = a.truck.unit==='cm'?100:24*INCH;
    for(let i=1;i<Math.min(100,L/step);i++) marks+=line(project(i*step,0,0),project(i*step,W,0));
    for(let i=1;i<Math.min(100,W/step);i++) marks+=line(project(0,i*step,0),project(L,i*step,0));
    if (perspective) {
      marks+='<polygon class="truck-limit" points="'+path(rect(0,0,H,L,W))+'"/>';
      for(const [x,y] of [[0,0],[L,0],[0,W],[L,W]]) marks+=line(project(x,y,0),project(x,y,H),'truck-limit');
    }
    let objects='';
    const boxes=plan.placed.filter(c=>!tier || c.tier===tier).sort((a,b)=>a.z-b.z || a.y-b.y || b.x-a.x);
    for(const c of boxes) {
      const {x,y,z,length:l,width:w,height:t}=c;
      const color=colors[(c.tier-1)%colors.length];
      const points=rect(x,y,z+t,l,w);
      const center=project(x+l*.5,y+w*.5,z+t);
      const fs=Math.min(21,l*k/(caseTag(c).length*.76),w*sy*k*.56);
      const details='#'+caseTag(c)+' · '+c.name+' · '+u.dims(c)+' · '+u.load(c);
      objects+='<g class="truck-box'+(c.no===selected?' truck-chosen':'')+'" role="button" tabindex="0" data-pick="'+c.no+'" aria-label="'+esc(details)+'"><title>'+esc(details)+'</title>';
      if(perspective) {
        objects+='<polygon fill="'+color+'" points="'+path([points[0],points[3],[x,y+w,z],[x,y,z]])+'"/>';
        objects+='<polygon fill="'+color+'" points="'+path([points[2],points[3],[x,y+w,z],[x+l,y+w,z]])+'"/>';
      }
      objects+='<polygon class="truck-lid" fill="'+color+'" points="'+path(points)+'"/>';
      if(perspective && c.above>0 && k*w*sx>=35 && k*t*sz>=42) {
        objects+=text(project(x,y+w*.5,z+t*.5),caseTag(c),Math.min(17,k*w*sx/(caseTag(c).length+1)),'truck-side');
      } else if(fs>=9) objects+=text(center,caseTag(c),fs,'truck-mark');
      objects+='</g>';
    }
    const bottom=project(0,W,0)[1],door=project(L,W*.5,0),nose=project(0,W*.5,0);
    marks+=line(project(L,0,0),project(L,W,0),'truck-door');
    marks+=text([nose[0]-32,nose[1]],'Nose',16)+text([door[0]+32,door[1]],'Door',16);
    marks+=text([570,bottom+31],u.measure(L)+' long   ·   '+u.measure(W)+' wide   ·   '+u.measure(H)+' high',17);
    if (!boxes.length) {
      const center=project(L*.5,W*.5,0);
      marks+=text(center,plan.rejected.length?'Review cases below':'Add a case to start packing',19);
    }
    return '<svg class="truck-drawing" aria-label="Truck layout, nose left and cargo door right" viewBox="0 0 1140 '+h+'">'+marks+objects+'</svg>';
  }

  const check = yes=>yes?' checked':'';
  const select = yes=>yes?' selected':'';
  const labelList = c=>c.contents.map(line=>line.qty+' × '+line.label).join(', ')||'Empty case';
  function showCase(c,u,esc) {
    const support=c.base?'on #'+caseTag(c.base):'floor';
    const footing=c.reason?'Outside truck':`Tier ${c.tier} · ${support} · ${c.turned?'turned 90°':'straight'}`;
    const offset=c.reason?esc(c.reason):`${u.measure(c.x)} from nose · ${u.measure(c.y)} across · ${u.measure(c.z)} up`;
    return `<div class="truck-picked" aria-live="polite">
      <div><strong>#${caseTag(c)} &nbsp; ${esc(c.name)}</strong>
        <div>${esc(labelList(c))}</div><div class="muted">${u.dims(c)} · ${u.load(c)}</div></div>
      <div><strong>${footing}</strong><div class="${c.reason?'bad':'muted'}">${offset}</div>
        <div>Unload ${count(c.wave)||'pending'} · ${esc(c.destination||'Set destination')}</div>
        <div class="muted">${canSupport(c)?'Above this case '+u.weigh(c.above||0)+' of '+u.weigh(c.top):'Nothing stacks on this case'}</div></div>
      <button type="button" class="small" data-edit="${c.no}">Edit case</button></div>`;
  }
  function overview(a, selected, tier, esc, embedded=false) {
    const {truck,plan,prep,v,u,loose,excess,full,unknown,warnings}=a;
    const list=[...plan.placed,...plan.rejected], active=list.find(c=>c.no===selected);
    const util = dimensions(v)?number(plan.floorArea/area(v)*100):0;
    const maxTier = plan.placed.reduce((max,c)=>Math.max(max,c.tier),1);
    const layers=Array.from({length:maxTier},(_,i)=>`<option value="${i+1}"${select(tier===i+1)}>${i?'Tier '+(i+1):'Floor'}</option>`).join('');
    const limit = positive(v.payload);
    const totalText = (unknown?'≥ ':'')+u.weigh(full);
    const shown = (plan.unknown?'≥ ':'')+u.weigh(plan.mass);
    const weightStatus = !limit?'Enter payload':
      a.over?(unknown?'At least ':'')+u.weigh(-a.margin)+' over limit':
      unknown?'Weight incomplete':u.weigh(a.margin)+' under limit';
    const remaining=(unknown>plan.unknown?'≥ ':'')+u.weigh(a.left);
    const ratio=limit?number(full/+v.payload*100):0;
    const status=!limit||unknown||a.reserveWarning?'warn':'good';
    const itemRows = prep.balance.filter(b=>b.qty || b.assigned)
      .sort((a,b)=>b.delta-a.delta || a.label.localeCompare(b.label));
    const notes=warnings.map(w=>`<li class="${w.level==='error'?'bad':'warn'}">${esc(w.message)}</li>`).join('');
    const conflicts=warnings.filter(w=>w.level==='error').length;
    const missing=[...prep.missing.values()].map(t=>`<li class="bad">Missing inventory record for ${esc(t)}. Edit the case contents.</li>`).join('');
    return `<section class="truck-view">
      <div class="truck-heading"><div><h1>Truck pack</h1>
        <p class="muted">Enter the cargo box, tag gear to cases and review the suggested loading order.</p></div>
        <div class="row">
          <button type="button" data-print>${embedded?"Save print view":"Print pack"}</button>
          <button type="button" data-export${!list.length&&!loose?' disabled':''}>Export load CSV</button>
          <button type="button" data-crew>Case cards &amp; scans</button>
          <button type="button" class="primary" data-new>+ New case</button>
        </div>
      </div>
      <div class="card truck-panel">
        <div class="truck-heading">
          <div><div class="truck-sub">${truck.custom?'Vehicle':'Example vehicle'}</div>
            <h2>${esc(v.name)} <span class="muted truck-dims">${u.dims(v)}</span></h2>
            <span class="muted">Door ${v.doorW&&v.doorH?u.measure(v.doorW)+' × '+u.measure(v.doorH):'not measured'} &nbsp; · &nbsp; Payload ${limit?u.weigh(v.payload):'unknown'}</span>
          </div>
          <div class="row"><button type="button" data-vehicle class="${truck.custom?'':'primary'}">${truck.custom?'Edit vehicle':'Set vehicle'}</button>
            <select data-tier aria-label="Truck view"><option value="0"${select(!tier)}>All tiers · 3D</option>${layers}</select>
          </div>
        </div>
        <div class="truck-weight-panel">
          <div class="truck-heading">
            <div><div class="truck-sub">Total requested pack</div><strong>${totalText}</strong>
              <span class="muted">${limit?' / '+u.weigh(+v.payload)+' payload':''}</span></div>
            <div class="truck-margin ${a.over?'bad':status}">${weightStatus}</div>
          </div>
          ${limit?`<div class="truck-meter ${a.over?'truck-over':a.reserveWarning||unknown?'truck-caution':''}" role="img" aria-label="${ratio}% of payload">
            <progress max="100" value="${Math.max(0,Math.min(100,ratio))}">${ratio}%</progress>
          </div>`:''}
          <div class="truck-heading truck-weight-note">
            <span>${a.unknownCases?'≥ ':''}${u.weigh(a.cased)} in cases · ${a.looseMissing?'≥ ':''}${u.weigh(a.looseMass)} loose · ${remaining} left off</span>
            ${positive(v.reserve)?`<span class="${a.reserveWarning?'warn':''}">Warning reserve · ${u.weigh(v.reserve)}</span>`:''}
          </div>
          ${unknown?'<small class="warn">Minimum only. Add missing weights to verify the total and payload margin.</small>':''}
        </div>
        <div class="truck-stats">
          <div><div class="truck-sub">Cases aboard</div><strong>${plan.placed.length} / ${list.length}</strong>
            <span class="${plan.rejected.length?'bad':'muted'}">${plan.rejected.length?plan.rejected.length+' left off':'Automatic fit'}</span></div>
          <div><div class="truck-sub">Onboard mass</div><strong>${shown}</strong>
            <span class="${plan.unknown||!limit?'warn':'muted'}">${plan.unknown?'Loaded weight incomplete':!limit?'Payload unknown':u.weigh(+v.payload-plan.mass)+' unused'}</span></div>
          <div><div class="truck-sub">Floor occupied</div><strong>${util}%</strong>
            <span class="muted">${u.measure(plan.end)} used in length</span></div>
          <div><div class="truck-sub">Units without a case</div><strong class="${loose?'warn':''}">${loose}</strong>
            <span class="${excess?'bad':'muted'}">${excess?excess+' lines to reconcile':'Includes cross-rentals'}</span></div>
        </div>
        <div class="truck-stage">${diagram(a,selected,tier,esc)}</div>
        <div class="truck-heading truck-caption">
          <div class="row">${Array.from({length:Math.min(maxTier,5)},(_,i)=>`<span class="truck-tier truck-t${i}">${i?'Tier '+(i+1):'Floor'}</span>`).join('')}
            ${maxTier>5?'<span>Higher tiers repeat colors</span>':''}</div>
          <span class="muted">Numbers identify cases. Select one to see its position.</span>
        </div>
        <div data-picked>${active?showCase(active,u,esc):''}</div>
        ${notes?`<details class="truck-notes"${conflicts?' open':''}>
          <summary class="${conflicts?'bad':'warn'}">Review checks · ${warnings.length}${conflicts?' &nbsp; / &nbsp; Conflicts · '+conflicts:''}</summary><ul>${notes}${missing}</ul></details>`:''}
      </div>
      <div class="card">
        <div class="truck-heading">
          <div><h2>Load order</h2><div class="muted">All cases · ${a.unknownCases?'≥ ':''}${u.weigh(a.cased)} &nbsp; / &nbsp; X from nose, Y across, Z up (${u.sizeUnit})</div></div>
          <button type="button" data-new>+ New case</button>
        </div>
        <div class="scroll truck-list"><table><thead><tr>
          <th>Load</th><th>Case & contents</th><th>Mass</th><th>Position</th><th>Support</th><th>Edit</th>
        </tr></thead><tbody>${list.map(c=>`<tr class="${c.reason?'truck-off':''}" data-case-row="${c.no}">
          <td>${c.order||'<span class="bad">Off</span>'}</td>
          <td><button class="truck-link" type="button" data-pick="${c.no}">#${caseTag(c)} &nbsp;${esc(c.name)}</button>
            <div class="truck-summary ${c.orphan?'bad':'muted'}" title="${esc(labelList(c))}">${esc(labelList(c))}</div></td>
          <td class="${c.known?'':'warn'}">${u.load(c)}</td>
          <td>${c.reason?`<span class="bad">${esc(c.reason)}</span>`:
            `${u.size(c.x)}, ${u.size(c.y)}, ${u.size(c.z)}<br><span class="muted">${u.dims(c)}${c.turned?' · 90°':''}</span>`}</td>
          <td>${c.reason?'—':c.base?'On #'+caseTag(c.base):'Floor'}<br><span class="muted">${canSupport(c)?u.weigh(c.top)+' top':'No top load'}</span></td>
          <td><div class="row"><button type="button" class="small" data-edit="${c.no}">Edit</button>
            <button type="button" class="small" data-copy="${c.no}">Copy</button></div></td></tr>`).join('')||
          '<tr><td colspan="6" class="muted">No cases yet. Start from a required item below or add an empty case.</td></tr>'}</tbody></table></div>
      </div>
      <div class="card">
        <div class="truck-heading">
          <div><h2>Assign equipment</h2><p class="muted">Each quantity is counted once, including gear in cases left off the truck.</p></div>
          <div class="row"><input type="search" placeholder="Find show items" aria-label="Find show items" data-filter>
            <button type="button" data-inventory>Inventory</button></div>
        </div>
        <div class="scroll truck-list"><table><thead><tr><th>Required item</th><th>Need</th><th>In cases</th><th>Balance</th><th>Assign</th></tr></thead>
        <tbody>${itemRows.map(b=>`<tr data-find="${esc((b.category+' '+b.label).toLowerCase())}">
          <td>${esc(b.label)} <span class="muted">${esc(b.category||'')}</span></td><td>${b.qty}</td><td>${b.assigned}</td>
          <td class="${b.delta<0?'bad':b.delta?'warn':'good'}">${b.delta<0?(-b.delta)+' extra':b.delta?b.delta+' left':'Assigned'}</td>
          <td>${b.delta>0?`<button type="button" class="small" data-pack="${esc(b.id)}">Pack item</button>`:
            `<button type="button" class="small" data-show="${esc(b.id)}">Find cases</button>`}</td></tr>`).join('')||
          '<tr><td colspan="5" class="muted">Set required quantities in Inventory to tag equipment.</td></tr>'}
        </tbody></table></div>
      </div>
      <p class="truck-help muted">The planner compares ten arrangements, favors more cases aboard, then more packed volume and a shorter load.
        One case must support the entire case above it. Check the result against actual cargo space, door access, stacking ratings,
        axle limits, balance and securement. The model assumes a clear rectangular box without obstructions or loading clearances.</p>
      <dialog class="truck-dialog"></dialog>
    </section>`;
  }

  function vehicleForm(a,esc) {
    const {v,u}=a;
    const n=(key,caption,optional=false)=>`<label class="field">${caption} (${u.sizeUnit})
      <input name="${key}" type="number" step="any" min="0.001" value="${v[key]?number(v[key]/u.sizeFactor,6):''}" ${optional?'placeholder="Unknown"':'required'}>
    </label>`;
    return `<form data-form="vehicle">
      <div class="truck-heading"><h2>Set vehicle</h2><button type="button" data-cancel>Cancel</button></div>
      <p class="muted">Measure inside the usable space. Allow for the ramp, wheel wells and gear that stays in the truck.</p>
      <label class="field">Vehicle name<input required name="name" maxlength="100" value="${esc(v.name)}"></label>
      <h3>Usable cargo box</h3>
      <div class="truck-three">${n('length','Length') + n('width','Width') + n('height','Height')}</div>
      <h3>Door and weight limit</h3>
      <div class="grid2 truck-weights">${n('doorW','Door width',true) + n('doorH','Door height',true)}
        <label class="field">Cargo limit (${u.weightUnit})<input name="payload" type="number" step="any" min="0.001" placeholder="Unknown" value="${v.payload?number(v.payload/u.massFactor,6):''}"></label>
        <label class="field">Warning reserve (${u.weightUnit})<input name="reserve" type="number" step="any" min="0" placeholder="Optional" value="${v.reserve?number(v.reserve/u.massFactor,6):''}"></label>
      </div>
      <p class="muted">Enter remaining cargo allowance after passengers and permanent equipment. The reserve warns when less than this much payload remains. The cargo limit determines what can go aboard. Each case must pass upright through the door in its packed orientation. Blank limits stay unchecked.</p>
      <div data-error class="bad" role="alert"></div>
      <div class="truck-commit"><button class="primary" type="submit">Save & repack</button></div>
    </form>`;
  }

  function caseForm(a,c,editing,esc) {
    const {u,prep}=a;
    const n=(key,caption,weight=false,optional=false)=>`<label class="field">${caption} (${weight?u.weightUnit:u.sizeUnit})
      <input name="${key}" type="number" min="0.001" step="any" ${optional?'placeholder="Unknown"':'required'}
        value="${c[key]?number(c[key]/(weight?u.massFactor:u.sizeFactor),6):''}">
    </label>`;
    const groups=[...new Set(prep.cases.map(b=>label(b.group)).filter(Boolean))];
    return `<form data-form="case">
      <div class="truck-heading"><h2>${editing?'Edit case':'New case'}</h2><button type="button" data-cancel>Cancel</button></div>
      <div class="truck-three truck-id">
        <label class="field">Case name<input name="name" maxlength="100" required value="${esc(c.name)}" placeholder="Example, LED cart"></label>
        <label class="field">Stack group<input name="group" maxlength="60" list="truck-groups" value="${esc(c.group||'')}" placeholder="Example, LED"></label>
        <datalist id="truck-groups">${groups.map(group=>`<option value="${esc(group)}"></option>`).join('')}</datalist>
        ${editing?'':`<label class="field">Copies<input type="number" name="copies" value="1" required min="1" max="200" step="1"></label>`}
      </div>
      <h3>Delivery</h3>
      <div class="truck-three">
        <label class="field">Department<select name="department"><option value="">From contents</option>
          ${['Video','Lighting','Audio','Rigging','Power','Truck','General'].map(d=>`<option${select(c.department===d)}>${d}</option>`).join('')}</select></label>
        <label class="field">Destination<input name="destination" maxlength="72" value="${esc(c.destination||'')}" placeholder="FOH video"></label>
        <label class="field">Unload wave<input type="number" name="wave" min="1" max="999" step="1" value="${count(c.wave)||''}" placeholder="1 unloads first"></label>
      </div>
      <div class="truck-heading">
        <h3>Outside size</h3>
        <select aria-label="Example case sizes" data-template>
          <option value="">Example shells</option>
          ${[[30,24,30],[45,24,30],[48,24,24],[24,24,18]].map(d=>
            '<option value="'+d.join(',')+'">'+d.map(n=>u.size(n*INCH)).join(' × ')+' '+u.sizeUnit+'</option>').join('')}
        </select>
      </div>
      <div class="truck-three">${n('length','Length') + n('width','Width') + n('height','Height')}</div>
      <p class="muted">Include wheels, runners and handles. Verify that the equipment fits inside the case.</p>
      <div class="row truck-checks">
        <label><input type="checkbox" name="rotate"${check(c.rotate)}> Allow a 90° turn</label>
        <label><input type="checkbox" name="floor"${check(c.floor)}> Floor only</label>
      </div>
      <h3>Stacking</h3>
      <div class="truck-three">
        <label class="field">Allowed on top
          <select name="accepts">
            <option value="none"${select(c.accepts==='none')}>Nothing</option>
            <option value="same"${select(c.accepts==='same')}>Same group</option>
            <option value="list"${select(c.accepts==='list')}>Listed groups</option>
            <option value="any"${select(c.accepts==='any')}>Any group</option>
          </select>
        </label>
        ${n('top','Max load above',true,true)}
        <label class="field">Accepted groups<input name="allow" value="${esc(c.allow||'')}" placeholder="LED, Rack"></label>
      </div>
      <p class="muted">The top limit includes every case above this one. Cases with uncertain weights stay on the floor.</p>
      <h3>Contents per case</h3>
      <div data-lines></div>
      <div class="row"><button type="button" class="small" data-add-line>+ Tag equipment</button>
        <span class="muted" data-qty></span></div>
      <div class="grid2 truck-weights">${n('tare','Empty case',true,true)+n('gross','Weighed full case',true,true)}</div>
      <p class="muted" data-weight></p>
      <div data-error class="bad" role="alert"></div>
      <div class="truck-commit">${editing?'<button type="button" class="danger" data-delete>Remove case</button>':''}
        <button type="submit" class="primary">${editing?'Save & repack':'Add & pack'}</button></div>
    </form>`;
  }

  function render(container,ctx) {
    const esc = val=>ctx.esc(String(val??''));
    let selected=0,tier=0,a,section,dialog;
    const refresh=()=>{
      a=analyze(ctx);
      if (tier>1 && !a.plan.placed.some(c=>c.tier===tier)) tier=0;
      const all=[...a.plan.placed,...a.plan.rejected];
      if (!all.some(c=>c.no===selected)) selected=all.length?all[0].no:0;
      container.innerHTML=overview(a,selected,tier,esc,ctx.embedded);
      section=container.querySelector('.truck-view');
      dialog=section.querySelector('dialog');
      section.addEventListener('click',onClick);
      section.addEventListener('change',onChange);
      section.addEventListener('input',onInput);
      section.addEventListener('keydown',event=>{
        if (event.target.matches('g[data-pick]') && (event.key==='Enter' || event.key===' ')) {
          event.preventDefault(); pick(+event.target.dataset.pick,false);
        }
      });
      highlight();
    };
    const commit=(message)=>{
      if(dialog.open) dialog.close();
      const {unit,...physical}=a.truck;
      ctx.state.truck=physical;
      ctx.save();
      refresh();
      if (message) ctx.toast(message);
    };
    function highlight(){
      section.querySelectorAll('[data-case-row]').forEach(el=>el.classList.toggle('truck-selected',+el.dataset.caseRow===selected));
      section.querySelectorAll('.truck-box').forEach(el=>el.classList.toggle('truck-chosen',+el.dataset.pick===selected));
    }
    function pick(no,scroll){
      const c=[...a.plan.placed,...a.plan.rejected].find(b=>b.no===no);
      if(!c) return;
      selected=no;
      if(tier && tier!==c.tier) {
        tier=0; section.querySelector('[data-tier]').value='0';
        section.querySelector('.truck-stage').innerHTML=diagram(a,selected,tier,esc);
      }
      section.querySelector('[data-picked]').innerHTML=showCase(c,a.u,esc);
      highlight();
      if(scroll) section.querySelector('.truck-stage').scrollIntoView({block:'center'});
    }
    function openDialog(markup) {
      dialog.innerHTML=markup;
      if (!dialog.open) dialog.showModal();
      dialog.scrollTop=0;
      const form=dialog.querySelector('form');
      if(form) {
        form.querySelector('input[name="name"]')?.focus();
        form.onsubmit=event=>{event.preventDefault();submit(form);};
      }
      return form;
    }
    let editIndex=-1, editingCase, original;
    function edit(no,copy=false,tag=null) {
      const c=no?a.truck.cases[no-1]:newCase();
      editingCase=!!no && !copy;
      original=c; editIndex=editingCase?no-1:-1;
      const draft={...c,contents:(c.contents||[]).map(line=>({...line}))};
      if(copy) { draft.name=label(c.name).slice(0,91)+' copy'; draft.gross=null; }
      if(tag) {
        const match=draft.contents.find(l=>l.id===tag.id);
        if(match) match.qty=count(match.qty)+1;
        else draft.contents.push({id:tag.id,label:tag.label,qty:1});
        if(!no) {
          draft.name=tag.label.slice(0,90)+' case';
          draft.group=label(tag.category).slice(0,60);
        }
        draft.gross=null;
      }
      const form=openDialog(caseForm(a,draft,editingCase,esc));
      const list=form.querySelector('[data-lines]');
      draft.contents.forEach(line=>addLine(list,line));
      updateCase(form);
      if(tag) list.lastElementChild?.querySelector('input')?.focus();
    }
    function addLine(list,current) {
      const rows=a.prep.balance.filter(b=>b.qty>0 || b.id===current?.id)
        .sort((b,c)=>Number(c.delta>0)-Number(b.delta>0) || b.label.localeCompare(c.label));
      const missing=current && !rows.some(b=>b.id===current.id);
      const options=rows.map(b=>`<option value="${esc(b.id)}"${select(current?.id===b.id)}>${esc(b.label)} · ${Math.max(b.delta,0)} left</option>`).join('');
      list.insertAdjacentHTML('beforeend',`<div class="truck-line" data-line>
        <select required aria-label="Required item" name="item">
          <option value="">Choose equipment</option>
          ${missing?`<option selected value="${esc(current.id)}">${esc(current.label)} · removed</option>`:''}
          ${options}
        </select>
        <input required type="number" min="1" step="1" value="${count(current?.qty)||1}" name="quantity" aria-label="Units per case">
        <button type="button" class="small" data-unlink aria-label="Remove this item">Remove</button></div>`);
    }
    function readContents(form) {
      const merged=new Map();
      for(const row of form.querySelectorAll('[data-line]')) {
        const id=row.querySelector('select').value, qty=count(row.querySelector('input').value);
        if(!id||!qty) continue;
        const item=a.prep.balance.find(b=>b.id===id);
        const old=merged.get(id);
        merged.set(id,{id,qty:qty+(old?.qty||0),label:item?.label||a.prep.missing.get(id)||'Removed item'});
      }
      return [...merged.values()];
    }
    const input=(form,key)=>form.elements.namedItem(key);
    function value(form,key,factor,prior) {
      const entered=input(form,key).value;
      if(!positive(entered)) return null;
      return positive(prior) && +entered===number(prior/factor,6)?+prior:number(+entered*factor,8);
    }
    function updateCase(form) {
      const kind=input(form,'accepts').value;
      input(form,'top').required=kind!=='none';
      input(form,'top').disabled=kind==='none';
      input(form,'allow').required=kind==='list';
      input(form,'allow').disabled=kind!=='list';
      input(form,'group').required=kind==='same';
      const {u,prep}=a;
      const parts=readContents(form);
      const copies=count(input(form,'copies')?.value)||1;
      const tare=value(form,'tare',u.massFactor,original.tare);
      const gross=value(form,'gross',u.massFactor,original.gross);
      const row=prepare([{contents:parts,tare,gross}],prep.balance).cases[0];
      const qty=form.querySelector('[data-qty]');
      const hint=form.querySelector('[data-weight]');
      const surplus=parts.some(p=>{
        const b=prep.balance.find(x=>x.id===p.id);
        const inEdit=editingCase ? (original.contents||[]).filter(x=>x.id===p.id).reduce((n,x)=>n+count(x.qty),0) : 0;
        return !b || p.qty*copies>b.delta+inEdit;
      });
      qty.textContent=(row.units*copies)+' tagged units'+(surplus?' · Exceeds show quantity':'');
      qty.className=surplus?'warn':'muted';
      hint.textContent=gross?'Using '+u.weigh(gross)+' per case instead of the calculated weight. Reweigh after any changes.':
        row.known?'Calculated per case · '+u.weigh(row.mass):
        'Weight incomplete. Enter a measured full weight or supply both empty case and inventory weights.';
      hint.className=row.known?'muted':'warn';
    }
    function submit(form) {
      const {u,v,truck}=a, error=form.querySelector('[data-error]');
      const name=label(input(form,'name').value);
      if(!name) { error.textContent='Give this a name so your crew can identify it.'; return; }
      if(form.dataset.form==='vehicle') {
        const spec={name};
        for(const k of ['length','width','height','doorW','doorH']) spec[k]=value(form,k,u.sizeFactor,v[k]);
        spec.payload=value(form,'payload',u.massFactor,v.payload);
        spec.reserve=value(form,'reserve',u.massFactor,v.reserve);
        if (spec.reserve && (!spec.payload || spec.reserve>spec.payload+EPS)) {
          error.textContent='Set a cargo limit at least as large as the warning reserve.'; return;
        }
        if (!dimensions(spec)) {error.textContent='Enter positive inside dimensions.';return;}
        truck.vehicle=spec; truck.custom=true; tier=0;
        return commit('Vehicle saved and load recalculated.');
      }
      const c={name,contents:readContents(form),group:label(input(form,'group').value),
        department:input(form,'department').value,destination:label(input(form,'destination').value),wave:count(input(form,'wave').value),
        rotate:input(form,'rotate').checked,floor:input(form,'floor').checked,
        accepts:input(form,'accepts').value,allow:label(input(form,'allow').value)};
      for(const k of ['length','width','height']) c[k]=value(form,k,u.sizeFactor,original[k]);
      for(const k of ['tare','gross','top']) c[k]=value(form,k,u.massFactor,original[k]);
      if(c.accepts==='none') c.top=null;
      if(!dimensions(c)) {error.textContent='Enter positive case dimensions.';return;}
      if((c.accepts==='same'&&!c.group) || (c.accepts==='list'&&!c.allow.split(',').some(label))) {
        error.textContent='Specify the stack group names.';return;
      }
      const weightCheck=prepare([{...c,gross:null}],a.prep.balance).cases[0];
      if(c.gross && c.gross+EPS<weightCheck.mass) {
        error.textContent='Loaded weight is below the entered empty weight and known contents. Check the values.';return;
      }
      const copies=count(input(form,'copies')?.value)||1;
      tier=0;
      if(editingCase) {
        selected=editIndex+1;
        truck.cases[editIndex]={...c,id:original.id,tag:original.tag};
        return commit('Case saved and load recalculated.');
      }
      selected=truck.cases.length+1;
      for(let i=1;i<=copies;i++) truck.cases.push({...c,name:copies===1?name:name+' '+serial(i),
        id:ctx.uid(),tag:truck.nextTag++,contents:c.contents.map(line=>({...line}))});
      commit(copies===1?'Case added.':copies+' cases added.');
    }
    function itemDialog(id,assign) {
      const b=a.prep.balance.find(item=>item.id===id);
      if(!b) return;
      if(assign && !a.prep.cases.length) return edit(0,false,b);
      const rows=a.prep.cases.filter(c=>assign || c.contents.some(line=>line.id===id));
      openDialog(`<div class="truck-heading"><h2>${assign?'Assign equipment':'Cases containing this item'}</h2>
          <button type="button" data-cancel>Cancel</button></div><p>${esc(b.label)}</p>
        ${assign?`<button type="button" class="primary" data-dest="0" data-tag="${esc(id)}">+ Create new case</button>`:''}
        <div class="truck-destinations">${rows.map(c=>`<button type="button" data-dest="${c.no}" data-tag="${assign?esc(id):''}">
          <span>#${caseTag(c)} · ${esc(c.name)}</span><span class="muted">${esc(labelList(c))}</span></button>`).join('')}</div>`);
    }
    function onClick(event) {
      const button=event.target.closest('button,[data-pick]');
      if(!button || !section.contains(button)) return;
      const d=button.dataset;
      if('pick' in d) return pick(+d.pick,button.tagName==='BUTTON');
      if('vehicle' in d) return openDialog(vehicleForm(a,esc));
      if('new' in d) return edit(0);
      if('edit' in d) return edit(+d.edit);
      if('copy' in d) return edit(+d.copy,true);
      if('cancel' in d) return dialog.close();
      if('inventory' in d) return ctx.go('inventory');
      if('crew' in d){ctx.crewView={tab:'cases'};return ctx.go('crew');}
      if('print' in d) {
        const filter=section.querySelector('[data-filter]');
        filter.value='';
        for(const row of section.querySelectorAll('[data-find]')) row.hidden=false;
        if(ctx.embedded){
          const css=Array.from(document.styleSheets,s=>Array.from(s.cssRules,r=>r.cssText).join('\n')).join('\n');
          const copy=section.cloneNode(true);
          copy.querySelectorAll('button,dialog,script').forEach(el=>el.remove());
          copy.querySelectorAll('details').forEach(el=>el.open=true);
          copy.querySelectorAll('input,select,textarea').forEach(el=>el.replaceWith(document.createTextNode(el.selectedOptions?.[0]?.textContent??el.value)));
          return ctx.download('Truck-pack.html',new Blob(['<style>',css,'</style><main><h1>',ctx.esc(ctx.scene.name),'</h1>',copy.outerHTML,'</main>']));
        }
        root.print();
        return;
      }
      if('export' in d) return ctx.csv('Truck-load.csv',manifest(a));
      if('pack' in d) return itemDialog(d.pack,true);
      if('show' in d) return itemDialog(d.show,false);
      if('dest' in d) return edit(+d.dest,false,a.prep.balance.find(b=>b.id===d.tag));
      if('delete' in d) {
        if(button.dataset.confirm!=='yes') {
          button.dataset.confirm='yes'; button.textContent='Confirm removal'; return;
        }
        a.truck.cases.splice(editIndex,1); selected=0;
        return commit('Case removed. Inventory was kept.');
      }
      if('addLine' in d) {
        const list=dialog.querySelector('[data-lines]');
        addLine(list,null); list.lastElementChild.querySelector('select').focus();
      }
      if('unlink' in d) {
        button.closest('[data-line]').remove();
        const form=dialog.querySelector('form');
        input(form,'gross').value='';
        updateCase(form);
      }
    }
    function onInput(event) {
      const el=event.target;
      if (el.matches('[data-filter]')) {
        const q=el.value.trim().toLowerCase();
        for (const row of section.querySelectorAll('[data-find]')) row.hidden=!row.dataset.find.includes(q);
      }
      if (el.closest('[data-form="case"]')) updateCase(el.form);
    }
    function onChange(event) {
      const el=event.target;
      if (el.matches('[data-tier]')) {
        tier=+el.value;
        section.querySelector('.truck-stage').innerHTML=diagram(a,selected,tier,esc);
        const first=a.plan.placed.find(c=>c.tier===tier);
        if(first) pick(first.no,false);
      }
      if (el.matches('[data-template]') && el.value) {
        const sizes=el.value.split(',').map(Number);
        ['length','width','height'].forEach((k,i)=>input(el.form,k).value=number(sizes[i]*INCH/a.u.sizeFactor,6));
        el.value='';
      }
      if (el.closest('[data-form="case"]')) {
        if (el.closest('[data-line]') && el.name!=='gross') input(el.form,'gross').value='';
        updateCase(el.form);
      }
    }
    refresh();
    return ()=>{if(dialog?.open) dialog.close();};
  }
  const api={prepare,pack,validate,vehicleDefault,newCase,analyze,issues,manifest,diagram,units,render,obstructions};
  root.TSAVTruck=api;
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
})(typeof window !== 'undefined' ? window : globalThis);
