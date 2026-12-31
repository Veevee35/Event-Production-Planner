"""Transient, single-consumer control endpoints. Never replay commands after a reconnect."""
import json
import math
from pathlib import Path
import re
import threading
import time

_lock = threading.Lock()
_rooms = {}
BUTTONS = ('Standby', 'Go', 'Hold', 'Cancel', 'Mute', 'Activity')
SWITCH = ('Preview', 'Cut', 'Auto', 'Program')
PLAY = ('Play', 'Pause', 'Seek')
TTL = 2400


def label(value, limit=64):
    return ''.join(c for c in value[:limit] if c.isprintable()) if isinstance(value, str) else ''


def describe(slot, data, need):
    need(isinstance(data, dict), 'Invalid status.')
    if slot == 'Bridge':
        out = {k: label(data.get(k)) for k in ('program', 'preview', 'transition', 'info', 'oscIn', 'oscOut', 'receipt')}
        for k in ('connected', 'writable', 'simulated', 'osc'):
            out[k] = data.get(k) is True
        for k in ('pgm', 'pvw'):
            idx = data.get(k)
            need(type(idx) is int and 0 <= idx <= 65535, 'Invalid input.')
            out[k] = idx
        return out
    if slot == 'Surface':
        return dict(mode=label(data.get('mode')), timecode=label(data.get('timecode')),
                    mic=data.get('mic') is True, result=label(data.get('result')))
    duration, pos = data.get('duration'), data.get('position')
    need(all(type(x) in (int,float) and math.isfinite(x) and 0 <= x <= 864000 for x in (duration, pos))
         and pos <= duration and duration > 0, 'Invalid player position.')
    digest = data.get('digest')
    need(isinstance(digest,str) and re.fullmatch('[0-9a-f]{64}',digest), 'Check the playback file.')
    return dict(digest=digest, title=label(data.get('title')), duration=duration,
                position=pos, playing=data.get('playing') is True, error=label(data.get('error')))


def clear(path, show, epoch):
    with _lock:
        _rooms.pop((Path(path).resolve(), show, epoch), None)


def request(db, user, show, req, need, epoch):
    # Called after authentication, role and booking checks. No persistent station data.
    path = db.execute('PRAGMA database_list').fetchone()[2]
    row = db.execute('SELECT version,data FROM live_board WHERE booking=?',(show,)).fetchone()
    board = json.loads(row[1]) if row else {}
    owner = (board.get('caller64') or {}).get('primary')
    cue = board.get('current') or {}
    version = row[0] if row else 0
    task = req.get('task','view')
    need(task in ('view','pulse','leave','send'), 'Unknown adapter operation.')
    key = (Path(path), show, epoch)
    # Only the bridge may resume passive status reporting on a restored
    # booking. A caller must see the new booking and arm the controls again.
    if task == 'send' or (task in ('pulse','leave') and req.get('slot') != 'Bridge'):
        need(req.get('bookingEpoch','') == epoch, 'Booking replaced. Review the room and re-enable controls.', 409)
    with _lock:
        now = int(time.monotonic()*1000)
        for room_id, slots in list(_rooms.items()):
            for k, item in list(slots.items()):
                if now-item['seen'] > TTL:
                    del slots[k]
            if not slots:
                del _rooms[room_id]
        room = _rooms.get(key,{})
        if owner and room.get('Surface',{}).get('user') != owner:
            room.pop('Surface', None)
        result = dict(phase=cue.get('phase',''), cue=cue.get('title',''), sequence=cue.get('sequence',''),
                      version=version, bookingEpoch=epoch)
        if task != 'view':
            slot = req.get('slot')
            need(slot in ('Bridge','Surface','A','B'), 'Select a live endpoint.')
            if (slot == 'Surface' and task == 'pulse') or (slot != 'Surface' and task == 'send'):
                need(not owner or owner == user['id'], 'Switch and playback controls belong to the active caller.', 409)
            item = room.get(slot)
            sid = req.get('sid')
            need(isinstance(sid,str) and re.fullmatch(r'[a-zA-Z0-9-]{12,80}',sid), 'Check station ID.')
            if task == 'send':
                need(item and item['sid']==sid, 'Station changed. Check the live device.',409)
                action = req.get('button')
                nonce = req.get('nonce')
                need(isinstance(nonce,str) and 1<=len(nonce)<=90, 'Missing action ID.')
                cmd = dict(button=action, by=label(user['name']), nonce=nonce)
                status = item['status']
                recipients = [item]
                if slot == 'Surface':
                    bridge=room.get('Bridge')
                    need(bridge and bridge['sid']==req.get('bridge') and bridge['user']==user['id'],
                         'Use the active controller bridge.',403)
                    need(action in BUTTONS, 'Choose a Companion button.')
                    need(not owner or item['user'] == owner,'Caller changed. Re-enable remote keys.',409)
                    need(req.get('version')==version,'Refresh the caller before sending.',409)
                    cmd['version'] = version
                elif slot == 'Bridge':
                    need(action in SWITCH and status['writable'] and status['connected'], 'Switcher controls are disabled.',403)
                    need(req.get('pgm')==status['pgm'] and req.get('pvw')==status['pvw'], 'Switcher changed. Check tally.',409)
                    arg=req.get('input',0)
                    need(type(arg) is int and 0<=arg<=65535,'Check the switcher input.')
                    cmd.update(input=arg,pgm=status['pgm'],pvw=status['pvw'])
                else:
                    need(action in PLAY and status['digest']==req.get('digest'),'Check the playback version.',409)
                    pos=req.get('position',0)
                    need(type(pos) in (int,float) and 0<=pos<=status['duration'],'Check the seek position.')
                    cmd.update(position=pos,digest=status['digest'])
                    if slot=='A' and action=='Play' and req.get('partner') is not None:
                        partner=room.get('B')
                        need(partner and partner['sid']==req['partner']
                             and partner['status']['digest']==status['digest']
                             and abs(partner['status']['duration']-status['duration'])<.05,
                             'Confirm the same playback file on both devices.',409)
                        recipients.append(partner)
                        cmd['paired']=True
                    if slot=='B' and action=='Seek' and req.get('align') is True:
                        primary=room.get('A')
                        need(primary and primary['status']['digest']==status['digest'],'Check player A.',409)
                        cmd['align']=primary['sid']
                if all(nonce not in target['recent'] for target in recipients):
                    need(all(now-target.get('sent',-10000)>1500 or not target.get('action')
                             or action=='Pause' for target in recipients), 'A prior action is pending.',409)
                    for target in recipients:
                        target.update(sent=now,action=cmd.copy(),owner=owner,sender=user['id'],
                                      recent=(target['recent']+[nonce])[-64:])
                    result['queued']=True
            else:
                need(not item or (item['user']==user['id'] and sid==item['sid']), 'This position is in use.',409)
                if task=='leave':
                    room.pop(slot,None)
                else:
                    status=describe(slot,req.get('status'),need)
                    if not item:
                        need(key in _rooms or len(_rooms)<128,'Too many active device rooms.',503)
                        item=room[slot]=dict(user=user['id'],sid=sid,name=label(user['name']),recent=[])
                        _rooms[key]=room
                    item.update(seen=now,status=status)
                    action=item.pop('action',None)
                    if (action and now-item['sent']<=1500 and item['owner']==owner
                            and db.execute('SELECT 1 FROM account WHERE id=? AND revoked=0 AND expires>? '
                                           "AND role IN ('admin','planner')",(item['sender'],time.time())).fetchone()):
                        if action.get('paired'):
                            # Both players use a single server deadline. No synchronized wall clocks required.
                            action.update(delay=max(0,item['sent']+850-now))
                            result['action']=action
                        elif action.get('align'):
                            primary=room.get('A')
                            if (primary and primary['sid']==action['align']
                                    and primary['status']['digest']==action['digest']):
                                a=primary['status']
                                advance=(now-primary['seen'])/1000 if a['playing'] else 0
                                action.update(position=min(a['duration'],a['position']+advance))
                                result['action']=action
                        else:
                            result['action']=action
        result['slots']={k: dict(v['status'],sid=v['sid'],name=v['name'],age=now-v['seen']) for k,v in room.items()}
        return result
