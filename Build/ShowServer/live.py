"""Show calls and shared layout updates inside the server's authenticated transaction."""
import json
import math
import secrets
import time

SCHEMA = """
CREATE TABLE IF NOT EXISTS live_board(booking TEXT PRIMARY KEY, version INTEGER NOT NULL, data TEXT NOT NULL);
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
    return req.get('op') in ('list','poll','layout')


def delete(db, show):
    for table in ('live_board','live_object','live_station'):
        db.execute('DELETE FROM '+table+' WHERE booking=?',(show,))


def txt(value, need, limit=100, optional=False):
    need(isinstance(value, str) and (optional or value.strip()) and len(value)<=limit
         and not any(ord(c)<32 and c not in '\n\t' for c in value),'Check the text, length and selection.')
    return value.strip()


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
        return dict(edits=edits,locks=locks,now=now)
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
    if op in ('layout','claim','move','release','leave'):
        need(desk,'A planner key is required for design changes.',403)
        return layout(db,user,req,need,show,now)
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
    if op in ('poll','station') and req.get('version')==version:
        return result
    b=json.loads(record[1]) if record else dict(cues=[],current=None,clock=None,history=[],issues=[],recent=[])
    if op not in ('poll','station'):
        nonce=txt(req.get('nonce'),need)
        if [uid,nonce] not in b['recent']:
            operate(b,req,need,desk,now,user,stations,version)
            b['recent']=(b['recent']+[[uid,nonce]])[-128:]
            version+=1
            db.execute('INSERT INTO live_board VALUES(?,?,?) ON CONFLICT(booking) DO UPDATE SET '
                       'version=excluded.version,data=excluded.data',(show,version,json.dumps(b,separators=(',',':'))))
            result['version']=version
    b.pop('recent',None)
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
        issue.update(assigned=assignee,owner=(name or issue.get('owner','')) if assignee else '',
                     status=status,rev=issue['rev']+1)
        issue['notes']=(issue['notes']+[dict(**stamp,note=note,status=status,owner=issue['owner'])])[-20:]
        return
    need(desk,'Only planners can call cues or set the clock.',403)
    need(version==r.get('version'),'The show changed. Check the latest state and retry.',409)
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
                                   departments=list(dict.fromkeys(depts))))
        return
    if op in ('remove','up'):
        cue=next((x for x in b['cues'] if x['id']==r.get('id')),None)
        need(cue,'Choose an upcoming cue.')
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
        cue=b['cues'].pop(0)
        current=b['current']=dict(**cue)
    else:
        allowed={'Standby':('Go','Hold','Cancel'),'Hold':('Go','Cancel'),'Go':('Hold',)}
        need(current and phase in allowed.get(current['phase'],()),'That cue transition is unavailable.')
    if prior:
        b['history'].insert(0,dict(prior))
        b['history']=b['history'][:100]
    # Retain the previous GO and its acknowledgements when advancing the rundown.
    current.update(phase=phase,sequence=secrets.token_hex(10),answers={},**stamp,
                   targets={s['id']:s['name'] for s in stations if s['department'] in current['departments']})
