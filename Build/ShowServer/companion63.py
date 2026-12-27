"""Minimum fields for a planner's mobile summary and ephemeral workstation health."""
import json
import re
import time


def observe(monitor,user,r):
    sample=r.get('station')
    if not isinstance(sample,dict) or user['role']=='client':
        return
    uid=sample.get('id')
    if not isinstance(uid,str) or not re.fullmatch('[0-9a-f-]{36}',uid):
        return
    row={'name':user['name'],'role':user['role'],'at':time.monotonic(),'id':uid[:6]}
    for k in ('gpu','processor','sync','build','kind','scope','direction'):
        if isinstance(sample.get(k),str):
            row[k]=sample[k][:96]
    for k in ('cpu','ram','free','gpuMs','fps','missing','files','rtt','revision','pending','progress'):
        n=sample.get(k)
        if type(n) in (int,float) and 0<=n<=1e9:
            row[k]=round(n,1)
    with monitor.lock:
        if len(monitor.stations)>=512:
            del monitor.stations[min(monitor.stations,key=lambda k: monitor.stations[k]['at'])]
        monitor.stations[(user['id'],uid)]=row


def view(db,data,show,tag,need):
    fields=lambda row,keys:{k:row[k] for k in keys.split() if k in row and isinstance(row[k],(str,int,float))}
    shows=[fields(s,'id name venue identity start end') for s in data['shows']]
    if not show:
        return dict(shows=shows,tag=tag)
    booking=next((s for s in data['shows'] if s['id']==show),None)
    need(booking,'Booking unavailable.',404)
    names={item['key']:item for item in data['stock']}
    items=[dict(fields(names.get(i['key'],{}),'name category owned location service'),**fields(i,'key qty ordered'))
           for i in booking.get('items',[])]
    events=[fields(e,'title start end type people location') for e in booking.get('events',[])]
    drawing=db.execute("SELECT title,at,data FROM design_sheet WHERE booking=? AND audience='field' AND current=1",(show,)).fetchone()
    sheet=dict(title=drawing[0],at=drawing[1],**json.loads(drawing[2])) if drawing else None
    return dict(shows=shows,tag=tag,items=items,events=events,sheet=sheet)
