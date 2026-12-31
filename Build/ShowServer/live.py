"""Show calls and shared layout updates inside the server's authenticated transaction."""
import json
import math
import secrets
import time
import hardware64

SCHEMA = """
CREATE TABLE IF NOT EXISTS live_generation(booking TEXT PRIMARY KEY, epoch TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS live_board(booking TEXT PRIMARY KEY, version INTEGER NOT NULL, data TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS live_display(booking TEXT PRIMARY KEY, version INTEGER NOT NULL, data TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS live_event(
 id INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT NOT NULL, at INTEGER NOT NULL,
 actor TEXT NOT NULL, kind TEXT NOT NULL, detail TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS live_events ON live_event(booking,id);
CREATE TABLE IF NOT EXISTS live_object(
 booking TEXT NOT NULL, project TEXT NOT NULL, object_id TEXT NOT NULL,
 version INTEGER NOT NULL, data TEXT NOT NULL, holder TEXT, owner TEXT, name TEXT,
 until_ms INTEGER NOT NULL, PRIMARY KEY(booking,project,object_id));
CREATE TABLE IF NOT EXISTS live_station(
 booking TEXT NOT NULL, person TEXT NOT NULL, department TEXT NOT NULL,
 seen INTEGER NOT NULL, PRIMARY KEY(booking,person));
"""
DEPTS = ('Director','Stage','Camera','Audio','Lighting','Video','Warehouse')
LEASE = 16000


def reading(req):
    return req.get('op') in ('list','poll','layout','timeline','rooms','hardware')


def generation(db, show):
    row = db.execute('SELECT epoch FROM live_generation WHERE booking=?', (show,)).fetchone()
    return row[0] if row else ''


def delete(db, show):
    # Deletion and replacement can both commit between two pulses. A new
    # generation fences old commands even on a replicated worker and leaves
    # the old room intact if the enclosing save is rolled back.
    prior = generation(db, show)
    db.execute('INSERT OR REPLACE INTO live_generation VALUES (?,?)', (show, secrets.token_hex(16)))
    for table in ('live_board','live_object','live_station','live_display','live_event'):
        db.execute('DELETE FROM '+table+' WHERE booking=?',(show,))
    return prior


def txt(value, need, limit=100, optional=False):
    need(isinstance(value, str) and (optional or value.strip()) and len(value)<=limit
         and not any(ord(c)<32 and c not in '\n\t' for c in value),'Check the text, length and selection.')
    return value.strip()


def event(db, show, now, user, kind, detail):
    # Separate from the rolling cue history. No audio, messages, scripts or access keys.
    seq=db.execute('INSERT INTO live_event(booking,at,actor,kind,detail) VALUES(?,?,?,?,?)',
                   (show,now,user['name'],kind,detail[:1000])).lastrowid
    if seq%128==0:
        db.execute('DELETE FROM live_event WHERE booking=? AND id<=(SELECT id FROM live_event '
                   'WHERE booking=? ORDER BY id DESC LIMIT 1 OFFSET 50000)',(show,show))


def schedule(db, before, data, user):
    """Record edits to actual calendar rows in the workspace save transaction."""
    old={s['id']:s for s in before['shows']}
    now=int(time.time()*1000)
    def times(row):
        return ' '.join(str(row.get(k,'') or '')[:140] for k in ('title','start','end')).strip()
    for show in data['shows']:
        prior=old.get(show['id'])
        if not prior or prior.get('events')==show.get('events'):
            continue
        a={e['id']:times(e) for e in prior['events']}
        b={e['id']:times(e) for e in show['events']}
        for key in sorted(a.keys()|b.keys()):
            if a.get(key)!=b.get(key):
                event(db,show['id'],now,user,'Schedule',a.get(key,'Added')+' → '+b.get(key,'Removed'))


def journal(db, user, show, now, board, request):
    op=request['op']
    current=board.get('current') or {}
    if op=='call':
        event(db,show,now,user,'Cue',current['phase']+' · '+current['title'])
    elif op=='ack':
        event(db,show,now,user,'Reply',current['answers'][user['id']]['answer']+' · '+current['title'])
    elif op in ('issue','updateIssue'):
        item=board['issues'][0] if op=='issue' else next(i for i in board['issues'] if i['id']==request['id'])
        event(db,show,now,user,'Incident',' · '.join(x for x in
              (item['status'],item['item'],item['title'],item.get('owner','')) if x))
    elif op=='clock':
        event(db,show,now,user,'Timer',request['mode']+(' · %d s'%request['seconds'] if request['mode']=='start' else ''))
    elif op=='route':
        event(db,show,now,user,'Rundown','Selected path · '+board['route'])
    elif op=='add':
        event(db,show,now,user,'Rundown','Added %d cue(s) · '%len(request['cues'])+request['cues'][0]['title'])
    elif op in ('remove','up','plan'):
        event(db,show,now,user,'Rundown',{'remove':'Removed','up':'Moved up','plan':'Revised'}[op]+
              ' · '+request['_previousTitle'])


def display(db,show,req,user,desk,now,stations,need,result):
    row=db.execute('SELECT version FROM live_display WHERE booking=?',(show,)).fetchone()
    version=row[0] if row else 0
    result['displayVersion']=version
    changing=req['op']=='display'
    if not changing and req.get('displayVersion')==version:
        return
    d=json.loads(db.execute('SELECT data FROM live_display WHERE booking=?',(show,)).fetchone()[0]) if row else dict(
        recipients=[],message='',script='',rate=120,word=0,start=0)
    if changing:
        need(desk,'Only planners can operate presenter screens.',403)
        need(version==req.get('displayVersion'),'Presenter settings changed. Refresh before trying again.',409)
        mode=req.get('mode')
        total=len(d['script'].split())
        pos=min(total,d['word']+(max(0,now-d['start'])*d['rate']/60000 if d['start'] else 0))
        if mode=='send':
            ids=req.get('recipients')
            need(isinstance(ids,list) and 1<=len(ids)<=50 and
                 all(i in [s['id'] for s in stations] for i in ids),'Choose online screens.')
            script=txt(req.get('script'),need,48000,True)
            if script!=d['script']:
                d.update(word=0,start=0)
            d.update(message=txt(req.get('message'),need,300,True),script=script,recipients=list(dict.fromkeys(ids)))
        elif mode=='clear':
            d.update(recipients=[],message='',script='',word=0,start=0)
        elif mode in ('start','pause','seek','rate'):
            need(total and d['recipients'],'Send a script to a screen first.')
            rate=req.get('rate',d['rate'])
            need(type(rate) is int and 10<=rate<=350,'Choose 10 to 350 words per minute.')
            if mode=='seek':
                pos=req.get('word')
                need(type(pos) is int and 0<=pos<=total,'Select a word in the script.')
            if mode=='start' and pos>=total:
                pos=0
            run=mode=='start' or (mode!='pause' and d['start'] and pos<total)
            d.update(rate=rate,word=pos,start=now if run else 0)
        else:
            need(False,'Unknown display action.')
        version+=1
        result['displayVersion']=version
        db.execute('INSERT OR REPLACE INTO live_display VALUES(?,?,?)',(show,version,json.dumps(d)))
        event(db,show,now,user,'Presenter',mode+' · %d screen(s)'%len(d['recipients']))
    if desk:
        result['display']=d
    elif user['id'] in d['recipients']:
        result['display']={k:v for k,v in d.items() if k!='recipients'}
    else:
        result['display']=None


def properties(value,need):
    seconds=value.get('seconds',0)
    fixed=value.get('fixed',0)
    need(type(seconds) is int and 0<=seconds<=86400,'Set a duration up to 24 hours.')
    need(type(fixed) is int and 0<=fixed<=4102444800000,'Check the protected start date.')
    return dict(seconds=seconds,fixed=fixed,speaker=txt(value.get('speaker',''),need,100,True),
                path=txt(value.get('path',''),need,48,True))


def pose(value, need):
    need(isinstance(value,list) and len(value)==6 and all(
        type(x) in (int,float) and abs(x)<=(1000000 if i<3 else 360) and math.isfinite(x)
        for i,x in enumerate(value)), 'Invalid position or rotation.')
    return value


def layout(db, user, r, need, show, now):
    project = txt(r.get('project'),need)
    window = txt(r.get('window'),need)
    op = r['op']
    def info(row):
        held = row['until_ms']>now
        return dict(id=row['object_id'],version=row['version'],**json.loads(row['data']),
                    owner=row['name'] if held else '',ownerId=row['owner'] if held else '',
                    mine=bool(held and user['id']==row['owner'] and window==row['holder']))
    if op=='layout':
        rows = db.execute("SELECT * FROM live_object WHERE booking=? AND project=?",(show,project))
        # Send only changed poses plus a compact map of current leases.
        known = r.get('known',{})
        need(isinstance(known,dict),'Refresh layout.')
        edits,locks=[],{}
        for row in rows:
            data=info(row)
            if data['owner']:
                locks[data['id']]=[data['owner'],data['ownerId'],data['mine']]
            if known.get(data['id'])!=data['version']:
                edits.append(data)
        return dict(edits=edits,locks=locks,now=now,removed=list(set(known)-{r[0] for r in db.execute('SELECT object_id FROM live_object WHERE booking=? AND project=?',(show,project))}))
    if op=='leave':
        db.execute('UPDATE live_object SET until_ms=0 WHERE booking=? AND project=? AND owner=? AND holder=?',
                   (show,project,user['id'],window))
        return {}
    key = (show, project, txt(r.get('id'),need))
    find = 'SELECT * FROM live_object WHERE booking=? AND project=? AND object_id=?'
    row = db.execute(find,key).fetchone()
    mine = row and row['holder']==window and row['owner']==user['id'] and row['until_ms']>now
    need(mine or not row or row['until_ms']<=now,'Another designer is editing this object.',409)
    version=row['version'] if row else 0
    need(type(r.get('version')) is int and r['version']==version,'Layout changed. Check the shared position.',409)
    if op=='claim':
        if not row:
            original=pose(r.get('pose'),need)
            data=dict(base=original,pose=original,author=user['name'])
            db.execute('INSERT INTO live_object VALUES(?,?,?,?,?,?,?,?,?)',
                       (*key,1,json.dumps(data),window,user['id'],user['name'],now+LEASE))
        else:
            db.execute('UPDATE live_object SET holder=?,owner=?,name=?,until_ms=? WHERE booking=? AND project=? AND object_id=?',
                       (window,user['id'],user['name'],now+LEASE,*key))
    else:
        need(mine,'The edit lease ended. Claim the object again.',409)
        if op=='move':
            data=json.loads(row['data'])
            data.update(pose=pose(r.get('pose'),need),author=user['name'])
            db.execute('UPDATE live_object SET data=?,version=version+1,until_ms=? WHERE booking=? AND project=? AND object_id=?',
                       (json.dumps(data),now+LEASE,*key))
        elif op=='release':
            db.execute('UPDATE live_object SET until_ms=0 WHERE booking=? AND project=? AND object_id=?',key)
        else:
            need(False,'Unknown layout operation.')
    return dict(object=info(db.execute(find,key).fetchone()),now=now)


def room_overview(db,r,need,now,show):
    """Return selected booking summaries. Never include rates, scripts, contact details or notes."""
    keys=r.get('rooms')
    need(type(keys) is list and 1<=len(keys)<=16 and
         all(type(k) is str and 0<len(k)<=200 for k in keys) and
         len(set(keys))==len(keys) and show in keys,'Select this room and up to fifteen other bookings.')
    tag=db.execute('SELECT MAX(version) FROM document').fetchone()[0]
    result=dict(now=now,rooms=[],tag=tag)
    if r.get('tag')!=tag:
        doc=json.loads(db.execute('SELECT data FROM document WHERE version=?',(tag,)).fetchone()[0])
        rows=[s for s in doc['shows'] if s['id'] in keys]
        result['plan']=[dict(id=s['id'],name=s['name'],start=s.get('start'),end=s.get('end'),
            items=[dict(key=i['key'],qty=i.get('qty',0)) for i in s.get('items',[]) if i.get('key')]) for s in rows]
        used={i['key'] for row in result['plan'] for i in row['items']}
        result['stock']=[dict(key=i['key'],name=i.get('name',i['key']),owned=i.get('owned'))
                         for i in doc.get('stock',[]) if i.get('key') in used]
    for key in keys:
        if not db.execute('SELECT 1 FROM active_show WHERE id=?',(key,)).fetchone():
            continue
        record=db.execute('SELECT data FROM live_board WHERE booking=?',(key,)).fetchone()
        b=json.loads(record[0]) if record else {}
        names=[a[0] for a in db.execute(
            """SELECT a.name FROM live_station s JOIN account a ON s.person=a.id
               WHERE s.booking=? AND s.seen>? AND s.department='Director' AND a.revoked=0
               AND a.expires>? AND a.role IN ('admin','planner') ORDER BY a.name""",(key,now-18000,now/1000))]
        def fields(c):
            return {k:c[k] for k in ('id','title','speaker','fixed','seconds','phase','path') if k in c} if c else None
        route=b.get('route','Main')
        result['rooms'].append(dict(id=key,callers=names,current=fields(b.get('current')),
            air=b.get('air'),clock=b.get('clock'),route=route,
            cues=[fields(c) for c in b.get('cues',[]) if not c.get('path') or c['path']==route],
            issues=sum(i['status']!='Resolved' for i in b.get('issues',[]))))
    return result


STEPS=('Arrived','Mic fitted','Slides approved','Green room','Standby','On stage','Off stage','Mic returned')


def prepare(b,r,need,now,user):
    op=r['op']
    if op=='visit':
        rows=b.setdefault('presenters',[])
        name=txt(r.get('name'),need,100)
        mic=txt(r.get('mic',''),need,60,True)
        stage=r.get('stage')
        need(stage in STEPS,'Choose a valid checkpoint.')
        person=next((x for x in rows if x['name'].casefold()==name.casefold()),None)
        if person is None:
            need(len(rows)<200,'This booking already has 200 presenters.')
            person=dict(name=name,history=[])
            rows.append(person)
        elif not mic and person.get('stage') != 'Mic returned':
            # A blank optional field is not an instruction to release a pack.
            mic = person.get('mic', '')
        if mic and stage!='Mic returned':
            need(not any(x!=person and x.get('mic','').casefold()==mic.casefold() and
                         x.get('stage')!='Mic returned' for x in rows),'That mic is assigned to another presenter.',409)
        person.update(mic=mic,stage=stage,by=user['name'],at=now)
        person['history']=(person['history']+[dict(stage=stage,mic=mic,at=now,by=user['name'])])[-24:]
        return 'Presenter',stage+' · '+name
    if op=='cueCheck':
        cue=next((x for x in ([b['current']] if b['current'] else [])+b['cues'] if x['id']==r.get('cue')),None)
        need(cue,'That cue has left the rundown. Select a current cue.',409)
        media=b.setdefault('mediaChecks',{})
        asset=media.get(cue['id'])
        mode=r.get('mode')
        if mode=='clear':
            media.pop(cue['id'],None)
            return 'Preflight','Cleared reference · '+cue['title']
        digest=txt(r.get('digest'),need,64)
        need(len(digest)==64 and all(c in '0123456789abcdef' for c in digest),'Check the file signature.')
        if mode=='baseline':
            name=txt(r.get('name'),need,160)
            need('/' not in name and '\\' not in name and ':' not in name,'Use the file name only.')
            asset=media[cue['id']]=dict(name=name,digest=digest,by=user['name'],at=now,reports=[])
            for field,limit in [('width',65535),('height',65535),('channels',256),('seconds',86400)]:
                n=r.get(field)
                need(type(n) is int and 0<=n<=limit,'Check output size, length and channel count.')
                asset[field]=n
            return 'Preflight','Reference set · '+cue['title']
        need(mode=='compare' and asset and asset['digest']==r.get('against'),
             'The reference changed. Check the file again.',409)
        station=txt(r.get('station'),need,64)
        result=txt(r.get('result'),need,280)
        current=digest==asset['digest']
        report=dict(station=station,at=now,by=user['name'],match=current,result=result)
        asset['reports']=([report]+[x for x in asset['reports'] if x['station']!=station])[:32]
        return 'Preflight',('Matching copy' if current else 'Different copy')+' · '+station+' · '+cue['title']
    if op=='rules':
        gate=r.get('gate')
        source=txt(r.get('source',''),need,140,True)
        fallback=txt(r.get('fallback',''),need,48,True)
        seconds=r.get('over')
        need(type(r.get('armed')) is bool and gate in ('',*DEPTS[1:]),'Choose a valid rule state and department.')
        need(type(seconds) is int and 0<=seconds<=3600,'Check the overtime warning delay.')
        need(bool(source)==bool(fallback),'Enter both an affected source and an alternate path.')
        need(not source or fallback=='Main' or any(c.get('path')==fallback for c in b['cues']),
             'Add the fallback cues to the rundown first.')
        b.pop('automationNotice',None)
        b['rules']=dict(gate=gate,source=source,fallback=fallback,over=seconds,armed=r['armed'])
        return 'Rules','Armed' if r['armed'] else 'Disarmed'


def ready(b,stations):
    c=b.get('current') or {}
    rules=b.get('rules') or {}
    gate=rules.get('gate') if rules.get('armed') else ''
    if not gate or gate not in c.get('departments',[]) or c.get('phase') not in ('Standby','Hold'):
        return ''
    people=[s for s in stations if s['department']==gate]
    if not people:
        return gate+' is offline'
    missing=[s['name'] for s in people if s['id'] not in c['answers']]
    if missing:
        return 'Waiting for '+gate+' · '+', '.join(missing)
    return ''


def apply_fallback(b,req):
    # Trigger on a fresh open incident, or when arming against an unresolved one.
    # Never switch equipment, discard alternate cues or call GO automatically.
    rules=b.get('rules') or {}
    if not rules.get('armed') or not rules.get('source') or req['op'] not in ('rules','issue','updateIssue'):
        return ''
    items=b['issues'] if req['op']=='rules' else [b['issues'][0]] if req['op']=='issue' else [
        i for i in b['issues'] if i['id']==req.get('id') and req.get('_reopened')]
    if not any(i['status']!='Resolved' and i['item'].casefold()==rules['source'].casefold() for i in items):
        return ''
    fallback=rules['fallback']
    if b.get('route','Main')==fallback:
        return ''
    block=[]
    for cue in b['cues']:
        if not cue.get('path'):
            if block:
                break
            continue
        block.append(cue['path'])
    if fallback not in block:
        return 'Check fallback · '+fallback+' is missing from the next branch'
    b['route']=fallback
    return 'Selected '+fallback+' · '+rules['source']+' incident'



def request(db,user,req,need):
    now=int(time.time()*1000)
    op=req.get('op')
    desk=user['role'] in ('admin','planner')
    need(desk or user['role'] in ('technician','warehouse'),'Crew access required.',403)
    if op=='list':
        need(desk,'A planner key is required.',403)
        doc=db.execute('SELECT data FROM document ORDER BY version DESC LIMIT 1').fetchone()
        return dict(shows=[dict(id=s['id'],name=s['name']) for s in json.loads(doc[0])['shows']] if doc else [])
    show=txt(req.get('show'),need,200)
    if not desk:
        need(user['assignment']==show and db.execute(
            "SELECT 1 FROM packet WHERE booking=? AND audience='field' AND current=1",(show,)).fetchone(),
            'You need a current published field guide for this booking.',403)
    need(db.execute('SELECT 1 FROM active_show WHERE id=?',(show,)).fetchone(),'Booking unavailable.',404)
    if op=='hardware':
        need(desk,'Planner access required for device control.',403)
        return hardware64.request(db,user,show,req,need,generation(db,show))
    if op in ('layout','claim','move','release','leave'):
        need(desk,'A planner key is required for design changes.',403)
        return layout(db,user,req,need,show,now)
    if op=='rooms':
        need(desk,'A planner key is required for multi-room monitoring.',403)
        return room_overview(db,req,need,now,show)
    if op=='timeline':
        need(desk,'Only planners can review recorded events.',403)
        after=req.get('after',0)
        need(type(after) is int and 0<=after<2**63,'Check timeline cursor.')
        rows=db.execute('SELECT id,at,actor,kind,detail FROM live_event WHERE booking=? AND id>? '
                        'ORDER BY id LIMIT 501',(show,after)).fetchall()
        return dict(events=[dict(e) for e in rows[:500]],more=len(rows)>500)
    if op=='telemetry':
        need(desk,'Only planners can log snapshots.',403)
        entries=req.get('entries')
        need(isinstance(entries,list) and 0<len(entries)<=2,'Check the recording.')
        for entry in entries:
            need(isinstance(entry,dict) and entry.get('kind') in ('Switcher','Lighting'),'Unknown state.')
            event(db,show,now,user,entry['kind'],txt(entry.get('detail'),need,1000))
        return dict(now=now)
    uid=user['id']
    if op=='station':
        role=req.get('department')
        need(role in DEPTS and (desk or role!='Director'),'Choose a crew role.')
        db.execute('INSERT INTO live_station VALUES(?,?,?,?) ON CONFLICT(booking,person) '
                   'DO UPDATE SET seen=excluded.seen,department=excluded.department',(show,uid,role,now))
    stations=[dict(id=row[0],name=row[1],department=row[2]) for row in db.execute(
        """SELECT a.id,a.name,s.department FROM live_station s JOIN account a ON a.id=s.person
           WHERE s.booking=? AND s.seen>? AND a.expires>? AND a.revoked=0 AND
           (a.role IN ('admin','planner') OR (a.assignment=s.booking AND EXISTS
           (SELECT 1 FROM packet WHERE booking=? AND audience='field' AND current=1))) ORDER BY a.name,a.id""",
        (show,now-18000,now/1000,show))]
    record=db.execute('SELECT version,data FROM live_board WHERE booking=?',(show,)).fetchone()
    version=record[0] if record else 0
    result=dict(now=now,version=version,stations=stations)
    if op=='display' and record:
        owner=json.loads(record[1]).get('caller64')
        need(not owner or owner['primary']==uid,'Presenter control belongs to the active caller.',409)
    display(db,show,req,user,desk,now,stations,need,result)
    if op in ('poll','station','display') and req.get('version')==version:
        return result
    b=json.loads(record[1]) if record else dict(cues=[],current=None,clock=None,history=[],issues=[],recent=[])
    if op not in ('poll','station','display'):
        nonce=txt(req.get('nonce'),need)
        if [uid,nonce] not in b['recent']:
            req['_notes']=[]
            operate(b,req,need,desk,now,user,stations,version)
            journal(db,user,show,now,b,req)
            for kind,detail in req.get('_notes',[]):
                event(db,show,now,user,kind,detail)
            notice=apply_fallback(b,req)
            if notice:
                b['automationNotice']=dict(detail=notice,at=now)
                event(db,show,now,user,'Rules',notice)
            if b.get('mediaChecks'):
                remaining={c['id'] for c in b['cues']}
                if b.get('current'):
                    remaining.add(b['current']['id'])
                b['mediaChecks']={k:v for k,v in b['mediaChecks'].items() if k in remaining}
            b['recent']=(b['recent']+[[uid,nonce]])[-128:]
            version+=1
            db.execute('INSERT INTO live_board VALUES(?,?,?) ON CONFLICT(booking) DO UPDATE SET '
                       'version=excluded.version,data=excluded.data',(show,version,json.dumps(b,separators=(',',':'))))
            result['version']=version
    b.pop('recent',None)
    if not desk:
        for private in ('mediaChecks','presenters'):
            b.pop(private,None)
    result['board']=b
    return result


def operate(b,r,need,desk,now,user,stations,version):
    op=r['op']
    uid=user['id']
    current=b['current']
    stamp=dict(at=now,by=user['name'],user=uid)
    if op=='ack':
        need(current and current['sequence']==r.get('sequence') and current['phase'] in ('Standby','Hold','Go'),
             'There is a newer call. Review it before responding.',409)
        need(uid in current['targets'],'This call is for another department.',403)
        current['answers'][uid]=dict(**stamp,answer='Ready' if current['phase']=='Standby' else 'Received')
        return
    if op=='issue':
        need(sum(i['status']!='Resolved' for i in b['issues'])<200,'Resolve open incidents first.')
        issue=dict(**stamp,id=secrets.token_hex(10),title=txt(r.get('title'),need,300),
                   item=txt(r.get('item',''),need,140,True),assigned='',status='Open',notes=[],rev=1)
        b['issues'].insert(0,issue)
        if len(b['issues'])>300:
            b['issues'].remove(next(i for i in reversed(b['issues']) if i['status']=='Resolved'))
        return
    if op=='updateIssue':
        issue=next((i for i in b['issues'] if i['id']==r.get('id')),None)
        need(issue and issue['rev']==r.get('rev'),'Incident changed. Check its status.',409)
        assignee=r.get('assigned')
        status=r.get('status')
        need(status in ('Open','In progress','Resolved'),'Select a status.')
        need(desk or (uid==issue['assigned'] and assignee==uid),'Only a lead or the assignee can update this.',403)
        name=next((s['name'] for s in stations if s['id']==assignee),None)
        need(assignee==issue['assigned'] or assignee=='' or name,'Select a current crew member.')
        note=txt(r.get('note',''),need,300,status!='Resolved')
        r['_reopened']=issue['status']=='Resolved' and status!='Resolved'
        issue.update(assigned=assignee,owner=(name or issue.get('owner','')) if assignee else '',
                     status=status,rev=issue['rev']+1)
        issue['notes']=(issue['notes']+[dict(**stamp,note=note,status=status,owner=issue['owner'])])[-20:]
        return
    need(desk,'Only planners can call cues or set the clock.',403)
    need(version==r.get('version'),'The show changed. Check the latest state and retry.',409)
    pair=b.get('caller64')
    if op=='caller64':
        mode=r.get('mode')
        here={s['id']:s['name'] for s in stations if s['department']=='Director'}
        if mode=='release':
            need(pair and (uid==pair['primary'] or user['role']=='admin'),'Only the caller or administrator can end protection.',403)
            del b['caller64']
            msg='Shared control restored'
        elif mode=='pair':
            need(not pair or pair['primary']==uid,'Another caller holds this show.',409)
            peer=r.get('backup')
            need(uid in here and isinstance(peer,str) and peer in here and peer!=uid,'Choose a second online Show caller with a distinct key.')
            b['caller64']=dict(primary=uid,backup=peer,lead=here[uid],second=here[peer])
            msg='Primary '+here[uid]+', backup '+here[peer]
        else:
            need(mode=='take' and pair and uid==pair['backup'] and uid in here,'Only the designated online backup can take control.',403)
            b['caller64']=dict(primary=uid,backup=pair['primary'],lead=here[uid],second=pair['lead'])
            msg=here[uid]+' assumed control from '+pair['lead']
        r['_notes'].append(('Caller',msg))
        return
    if pair and op not in ('visit','cueCheck'):
        need(uid==pair['primary'],'Backup monitoring only. Check the active caller before taking control.',409)
    if op in ('rules','visit','cueCheck'):
        r['_notes'].append(prepare(b,r,need,now,user))
        return
    if op=='route':
        route=txt(r.get('route'),need,48)
        need(route=='Main' or any(x.get('path')==route for x in b['cues']),'Choose an existing path.')
        b['route']=route
        b.pop('automationNotice',None)
        return
    if op=='clock':
        mode=r.get('mode')
        t=b['clock']
        if mode=='start':
            seconds=r.get('seconds')
            need(type(seconds) is int and 0<=seconds<=86400,'Set zero for elapsed or up to 24 hours.')
            b['clock']=dict(start=now,elapsed=0,duration=seconds*1000)
        elif mode=='clear':
            b['clock']=None
        elif mode=='pause' and t and t['start']:
            t.update(elapsed=t['elapsed']+now-t['start'],start=None)
        elif mode=='resume' and t and not t['start']:
            t.update(start=now)
        else:
            need(False,'Clock state changed. Refresh and retry.',409)
        return
    if op=='add':
        values=r.get('cues')
        need(isinstance(values,list) and 0<len(values)<=300-len(b['cues']),'Add up to 300 upcoming cues.')
        for v in values:
            need(isinstance(v,dict),'Check the cue.')
            depts=v.get('departments')
            need(isinstance(depts,list) and depts and all(d in DEPTS for d in depts),'Choose one or more departments.')
            b['cues'].append(dict(id=secrets.token_hex(10),title=txt(v.get('title'),need,140),
                                   departments=list(dict.fromkeys(depts)),**properties(v,need)))
        return
    if op in ('remove','up','plan'):
        cue=next((x for x in b['cues'] if x['id']==r.get('id')),None)
        need(cue,'Choose an upcoming cue.')
        r['_previousTitle']=cue['title']
        if op=='plan':
            cue.update(properties(r,need))
            return
        idx=b['cues'].index(cue)
        b['cues'].remove(cue)
        if op=='up':
            b['cues'].insert(max(idx-1,0),cue)
        return
    need(op=='call','Unknown show operation.')
    phase=r.get('phase')
    prior=current
    if phase=='Standby':
        need(b['cues'] and (not current or current['phase'] in ('Go','Cancel')),'Finish the active call first.')
        route=b.get('route','Main')
        # Commit the chosen variant when entering a contiguous block of
        # path-specific cues. Keep later blocks after the common rejoin.
        if b['cues'][0].get('path'):
            end=next((i for i,x in enumerate(b['cues']) if not x.get('path')),len(b['cues']))
            active=[x for x in b['cues'][:end] if x.get('path')==route]
            for entry in active:
                entry['selectedPath']=entry.pop('path')
            b['cues']=active+b['cues'][end:]
        need(b['cues'],'No upcoming cues on this path. Choose another path.')
        cue=b['cues'].pop(0)
        current=b['current']=dict(**cue)
    else:
        allowed={'Standby':('Go','Hold','Cancel'),'Hold':('Go','Cancel'),'Go':('Hold',)}
        need(current and phase in allowed.get(current['phase'],()),'That cue transition is unavailable.')
        if phase=='Go' and current.get('fixed',0)>now and (b.get('air') or {}).get('id')!=current['id']:
            need(r.get('confirmEarly') is True,'Confirm the protected start before calling early.',409)
    if phase=='Go':
        reason=ready(b,stations)
        if reason:
            need(r.get('override') is True,'GO blocked. '+reason+'.',409)
            r['_notes'].append(('Override',reason+' / '+txt(r.get('reason'),need,180)))
    if prior:
        b['history'].insert(0,dict(prior))
        b['history']=b['history'][:100]
    # Retain the previous GO and its acknowledgements when advancing the rundown.
    current.update(phase=phase,sequence=secrets.token_hex(10),answers={},**stamp,
                   targets={s['id']:s['name'] for s in stations if s['department'] in current['departments']})
    if phase=='Go':
        running=b.get('air') or {}
        if running.get('id')!=current['id']:
            b['air']=dict(id=current['id'],title=current['title'],speaker=current.get('speaker',''),
                          start=now,seconds=current.get('seconds',0))
            if current.get('seconds'):
                b['clock']=dict(start=now,elapsed=0,duration=current['seconds']*1000,cue=current['id'])
            elif (b.get('clock') or {}).get('cue'):
                b['clock']=None
        elif (b['clock'] or {}).get('cue')==current['id'] and not b['clock']['start']:
            b['clock']['start']=now
    elif phase in ('Hold','Cancel') and (b['clock'] or {}).get('cue')==current['id']:
        timer=b['clock']
        if timer['start']:
            timer.update(elapsed=timer['elapsed']+now-timer['start'],start=None)
        if phase=='Cancel':
            b['clock']=None
    if phase=='Cancel' and (b.get('air') or {}).get('id')==current['id']:
        b['air']=None
