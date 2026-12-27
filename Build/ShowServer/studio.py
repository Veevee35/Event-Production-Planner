"""Booking-scoped design revisions, verified media, review and field markups."""
import base64
import hashlib
import json
import math
import re
import time

SCHEMA = """
CREATE TABLE IF NOT EXISTS design_lock(booking TEXT PRIMARY KEY, who TEXT, at TEXT, reason TEXT, locked INTEGER);
CREATE TABLE IF NOT EXISTS design_item(booking TEXT, project TEXT, item TEXT, payload TEXT, rev INTEGER, PRIMARY KEY(booking,project,item));
CREATE TABLE IF NOT EXISTS design_log(rev INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT, project TEXT, item TEXT, who TEXT, at TEXT, reason TEXT, previous TEXT, next TEXT, label TEXT);
CREATE INDEX IF NOT EXISTS design_lookup ON design_log(booking,project,rev);
CREATE TABLE IF NOT EXISTS design_chunk(booking TEXT, digest TEXT, payload TEXT, PRIMARY KEY(booking,digest));
CREATE TABLE IF NOT EXISTS design_file(booking TEXT, project TEXT, name TEXT, data TEXT, PRIMARY KEY(booking,project,name));
CREATE TABLE IF NOT EXISTS design_sheet(id INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT, project TEXT, audience TEXT, title TEXT, at TEXT, data TEXT, current INTEGER);
CREATE TABLE IF NOT EXISTS design_note(id INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT, sheet INTEGER, author TEXT, who TEXT, at TEXT, target TEXT, kind TEXT, data TEXT, state TEXT, reply TEXT);
"""
READ = ('status','fetch','history','list','download','sheet','notes','photo','drawing')
CHUNK = 1048576


def locked(db,show):
    return db.execute('SELECT * FROM design_lock WHERE booking=? AND locked=1',(show,)).fetchone()


def protect(db,old,new,need):
    for key, in db.execute('SELECT booking FROM design_lock WHERE locked=1'):
        a=old.get(key)
        b=next((s for s in new['shows'] if s['id']==key),None)
        need(a and b and all(a.get(k)==b.get(k) for k in
             ('identity','stamp','items','production','tileMap','network','patch','lines','cable','venue','name','rooms')),
             'Show locked. Ask the administrator to unlock this booking before changing equipment or patch.',423)


def remove(db,key):
    for table in ('design_lock','design_item','design_log','design_chunk','design_file','design_sheet','design_note'):
        db.execute('DELETE FROM '+table+' WHERE booking=?',(key,))


def hashbytes(b):
    return hashlib.sha256(b).hexdigest()


def request(db,user,r,api):
    need,text,encode,now=api
    show=text(r.get('show'),200)
    op=r.get('op')
    actor=user['name']
    role=user['role']
    desk=role in ('admin','planner')
    need(db.execute('SELECT 1 FROM active_show WHERE id=?',(show,)).fetchone(),'Booking unavailable.',404)
    if desk and op=='drawing':
        row=db.execute('SELECT data FROM design_sheet WHERE booking=? AND project=? AND id=?',(show,r.get('project'),r['id'])).fetchone()
        need(row,'Drawing unavailable.',404)
        return dict(sheet=json.loads(row[0]))
    if not desk:
        need(user['assignment']==show and op in ('sheet','mark','notes','photo','drawing'),'Not assigned to this review.',403)
    if op in ('list','issue','withdrawSheet','sheet','mark','notes','photo','resolve'):
        return review(db,user,show,r,desk,api)
    need(desk,'Planner access required.',403)
    lock=locked(db,show)
    if op=='lock':
        need(role=='admin','Use an administrator key to change Show Lock.',403)
        flag=r.get('locked')
        need(type(flag) is bool,'Choose a lock setting.')
        reason=text(r.get('reason'),300)
        at=now()
        db.execute('INSERT OR REPLACE INTO design_lock VALUES (?,?,?,?,?)',(show,actor,at,reason,int(flag)))
        db.execute('INSERT INTO design_log(booking,project,item,who,at,reason,label) VALUES(?,?,?,?,?,?,?)',
                   (show,'*','@lock',actor,at,reason,'Show locked' if flag else 'Show unlocked'))
        if flag:
            db.execute('UPDATE live_object SET until_ms=0 WHERE booking=?',(show,))
        return {'locked':flag}
    project=text(r.get('project'),100)
    need(re.fullmatch('[a-zA-Z0-9_-]+',project),'Invalid project ID.')
    key=(show,project)
    if op=='status':
        rev=db.execute('SELECT coalesce(max(rev),0) FROM design_log WHERE booking=? AND project=?',key).fetchone()[0]
        files=[json.loads(row[0]) for row in db.execute('SELECT data FROM design_file WHERE booking=? AND project=? ORDER BY name',key)]
        return dict(lock=dict(lock) if lock else None,rev=rev,files=files)
    if op=='fetch':
        rows=db.execute('SELECT item,rev,payload FROM design_item WHERE booking=? AND project=?',key)
        return dict(items={i:dict(rev=v,value=json.loads(p)) for i,v,p in rows})
    if op=='history':
        query=text(r.get('q',''),150,True)
        return dict(rows=[dict(x) for x in db.execute("""SELECT rev,item,who,at,reason,label FROM design_log
          WHERE booking=? AND project IN (?,'*') AND instr(lower(who||' '||reason||' '||label||' '||item),lower(?))>0
          ORDER BY rev DESC LIMIT 100""",(*key,query))])
    if op=='download':
        digest=text(r.get('digest'),64)
        row=db.execute('SELECT payload FROM design_chunk WHERE booking=? AND digest=?',(show,digest)).fetchone()
        need(row,'Missing asset chunk. Republish this file.',404)
        return dict(data=row[0])
    need(not lock,'Show locked by an administrator.',423)
    if op=='upload':
        raw=base64.b64decode(text(r.get('data'),1400000),validate=True)
        digest=hashbytes(raw)
        need(0<len(raw)<=CHUNK and digest==r.get('digest'),'Media verification failed.')
        db.execute('INSERT OR IGNORE INTO design_chunk VALUES (?,?,?)',(show,digest,r['data']))
        return dict(digest=digest)
    if op=='file':
        name=text(r.get('name'),100)
        need(re.fullmatch(r'[a-zA-Z0-9_ .-]+\.(mp4|mov|webm|mp3|wav|flac|png|jpg|jpeg|gdtf|ies|mvr|obj|stl|glb|tsavmodel|tsavshow|csv|json)',name,re.I),'Unsupported media filename.')
        chunks=r.get('chunks')
        size=r.get('size')
        need(type(size) is int and 0<size<=2048*CHUNK and isinstance(chunks,list) and
             len(chunks)==math.ceil(size/CHUNK),'Invalid file length.')
        for i,d in enumerate(chunks):
            length=min(CHUNK,size-i*CHUNK)
            row=db.execute('SELECT length(payload),substr(payload,-2) FROM design_chunk WHERE booking=? AND digest=?',(show,text(d,64))).fetchone()
            need(row and row[0]//4*3-row[1].count('=')==length,'Upload all chunks before publishing.')
        digest=hashbytes(''.join(chunks).encode('ascii'))
        data=dict(id=digest,name=name,size=size,chunks=chunks,at=now(),who=actor)
        old=db.execute('SELECT data FROM design_file WHERE booking=? AND project=? AND name=?',(*key,name.lower())).fetchone()
        need((json.loads(old[0])['id'] if old else None)==r.get('prior'),'Another operator updated this filename.',409)
        db.execute('INSERT OR REPLACE INTO design_file VALUES (?,?,?,?)',(*key,name.lower(),encode(data)))
        return data
    need(op in ('commit','restore'),'Unknown design operation.')
    reason=text(r.get('reason'),300)
    if op=='restore':
        row=db.execute('SELECT item,previous FROM design_log WHERE booking=? AND project=? AND rev=?',(*key,r.get('rev'))).fetchone()
        need(row,'Revision unavailable.',404)
        changes=[dict(item=row[0],value=json.loads(row[1]),rev=r.get('rev'))]
    else:
        changes=r.get('changes')
    need(isinstance(changes,list) and 0<len(changes)<=2001,'Publish 1 to 2,001 changes at once.')
    stamp=now()
    for c in changes:
        need(isinstance(c,dict) and 'value' in c,'Malformed change.')
        item=text(c['item'],80)
        value=c['value']
        need(re.fullmatch(r'([0-9a-fA-F-]{32,36}|@cable)',item),'Invalid item ID.')
        need(value is None or isinstance(value,dict) and (item=='@cable' or value.get('id')==item and
             isinstance(value.get('state'),str) and isinstance(value.get('pose'),list) and len(value['pose'])==10 and
             isinstance(value.get('name'),str) and isinstance(value.get('family'),str)),'Invalid design item.')
        prior=db.execute('SELECT payload,rev FROM design_item WHERE booking=? AND project=? AND item=?',(*key,item)).fetchone()
        need((prior[1] if prior else 0)==c.get('rev'),'Another designer changed this item. Compare the latest version.',409)
        raw=encode(value)
        prev=prior[0] if prior else 'null'
        need(prev!=raw,'No change to publish.')
        if item!='@cable':
            owner=db.execute("SELECT owner,until_ms FROM live_object WHERE booking=? AND project=? AND object_id=?",(*key,item)).fetchone()
            need(not owner or owner[0]==user['id'] or owner[1]<time.time()*1000,'Another operator has claimed this item.',409)
            db.execute('DELETE FROM live_object WHERE booking=? AND project=? AND object_id=?',(*key,item))
        label=('Remove ' if value is None else 'Add ' if prev=='null' else 'Edit ')+('cable plan' if item=='@cable' else (value or json.loads(prev))['name'][:160])
        rev=db.execute('INSERT INTO design_log(booking,project,item,who,at,reason,previous,next,label) VALUES (?,?,?,?,?,?,?,?,?)',
                       (*key,item,actor,stamp,reason,prev,raw,label)).lastrowid
        db.execute('INSERT OR REPLACE INTO design_item VALUES (?,?,?,?,?)',(*key,item,raw,rev))
    total,count=db.execute("SELECT sum(length(payload)),count(*) FROM design_item WHERE booking=? AND project=? AND payload!='null'",key).fetchone()
    need((total or 0)<=32000000 and count<=2001,'Shared room exceeds the design limit.')
    return dict(rev=rev,count=len(changes))


def review(db,user,show,r,desk,api):
    need,text,encode,now=api
    op=r.get('op')
    audience=r.get('audience') if desk else (user['id'] if user['role']=='client' else 'field')
    if desk and op=='list':
        return dict(clients=[dict(x) for x in db.execute("SELECT id,name FROM account WHERE role='client' AND assignment=? AND revoked=0 AND expires>?",(show,time.time()))])
    if op in ('resolve','photo'):
        need(desk,'Only planners review field work.',403)
        row=db.execute('SELECT * FROM design_note WHERE booking=? AND id=?',(show,r.get('id'))).fetchone()
        need(row,'Missing report.',404)
        if op=='photo':
            return dict(image=json.loads(row['data']).get('image',''))
        need(r.get('state') in ('Accepted','Addressed','Needs work','Open'),'Select a disposition.')
        db.execute('UPDATE design_note SET state=?,reply=? WHERE id=?',(r['state'],text(r.get('reply'),500),row['id']))
        return dict(ok=True)
    if desk and op=='notes':
        rows=db.execute("""SELECT n.*,s.title,s.project FROM design_note n JOIN design_sheet s ON s.id=n.sheet
                          WHERE n.booking=? AND s.project=? ORDER BY n.id DESC LIMIT 250""",(show,text(r['project'],100)))
        result=[]
        for row in rows:
            item=dict(row)
            item['data']=json.loads(item['data'])
            item['data']['image']=bool(item['data'].get('image'))
            result.append(item)
        return dict(notes=result)
    audience=text(audience,200)
    if op in ('issue','withdrawSheet'):
        need(desk,'Only planners may issue drawings.',403)
        db.execute('UPDATE design_sheet SET current=0 WHERE booking=? AND audience=?',(show,audience))
        if op=='withdrawSheet':
            return dict(ok=True)
        if audience!='field':
            need(db.execute("SELECT 1 FROM account WHERE id=? AND role='client' AND assignment=? AND revoked=0 AND expires>?",(audience,show,time.time())).fetchone(),'Invalid client.')
        sheet=r.get('sheet')
        need(isinstance(sheet,dict) and isinstance(sheet.get('objects'),list) and 0<len(sheet['objects'])<=5000,'Select up to 5,000 drawing objects.')
        objects=[]
        for obj in sheet['objects']:
            clean={k:text(obj[k],240) for k in ('id','name')}
            for k in ('x','y','z','width','depth','height','yaw'):
                v=obj[k]
                need(type(v) in (int,float) and math.isfinite(v) and abs(v)<10000000,'Invalid drawing values.')
                clean[k]=v
            objects.append(clean)
        image=sheet.get('image','')
        photo(image,need)
        payload=dict(objects=objects,image=image)
        identity=db.execute('INSERT INTO design_sheet(booking,project,audience,title,at,data,current) VALUES(?,?,?,?,?,?,1)',
           (show,text(r['project'],100),audience,text(r['title'],120),now(),encode(payload))).lastrowid
        return dict(id=identity)
    if not desk:
        need(db.execute('SELECT 1 FROM packet WHERE booking=? AND audience=? AND current=1',(show,audience)).fetchone(),
             'Ask the planner for an active publication.',403)
    row=db.execute('SELECT * FROM design_sheet WHERE booking=? AND audience=? AND current=1',(show,audience)).fetchone()
    if op=='sheet':
        if not row:
            return dict(sheet=None)
        notes=[dict(x) for x in db.execute('SELECT target,kind,state,reply,at FROM design_note WHERE sheet=? AND author=? ORDER BY id DESC LIMIT 100',(row['id'],user['id']))]
        return dict(sheet=dict(id=row['id'],title=row['title'],at=row['at'],**json.loads(row['data'])),notes=notes)
    need(not desk and op=='mark' and row and row['id']==r.get('sheet'),'Drawing changed. Refresh first.',409)
    drawing=json.loads(row['data'])
    kind=r.get('kind')
    client=user['role']=='client'
    need(kind in (('Comment','Approved','Revise') if client else ('Position','Cable route','Substitution','Installation')),'Choose a valid action.')
    target=text(r.get('target'),240)
    obj=next((o for o in drawing['objects'] if o['id']==target),None)
    need(obj or target=='@view','Choose a published object.')
    view=r.get('view')
    need(view in ('Top','Front','Side','3D','Photo'),'Invalid view.')
    angle=r.get('angle',32)
    need(type(angle) is int and 0<=angle<=360,'Invalid angle.')
    payload=dict(angle=angle,note=text(r.get('note'),1200,kind=='Approved'),view=view,planned=obj)
    for k in ('u','v'):
        x=r.get(k)
        need(type(x) in (float,int) and 0<=x<=1,'Choose a drawing location.')
        payload[k]=x
    if not client:
        if kind=='Position':
            need(obj,'Choose an installed object.')
            xyz=r.get('xyz')
            need(isinstance(xyz,list) and len(xyz)==3 and all(type(x) in (int,float) and abs(x)<=10000 for x in xyz),'Enter measured coordinates in metres.')
            payload['xyz']=xyz
        if r.get('image'):
            photo(r['image'],need)
            payload['image']=r['image']
    db.execute("INSERT INTO design_note(booking,sheet,author,who,at,target,kind,data,state,reply) VALUES(?,?,?,?,?,?,?,?,'Open','')",
               (show,row['id'],user['id'],user['name'],now(),target,kind,encode(payload)))
    return dict(ok=True)


def photo(value,need):
    if value:
        need(isinstance(value,str) and len(value)<=1850000 and value.startswith('data:image/jpeg;base64,') and
             base64.b64decode(value.split(',',1)[1],validate=True).startswith(b'\xff\xd8\xff'),'Use a JPEG image up to 1.3 MB.')
