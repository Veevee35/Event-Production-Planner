"""One full-duplex WebSocket per user and booking. No media storage.

Join with {type:"join",key,show,channel?,direct:true}. The ready event contains the
available channels, catalog version, focused text channel and its messages.
Switch chat with {type:"chat",channel}. Audio is independent of chat focus.
{type:"route",listen:[...],talk:[...]} atomically replaces both voice buses.
Wait for routed before sending 20 ms of mono 16 kHz little-endian signed PCM
per binary message. A listener receives each matching source only once with
its 4-byte little-endian stream ID prepended. Whisper calls use a separate
644-byte upstream format with the accepted call ID in front of the PCM.
An Opus-capable client joins with opus:true and may instead send a four-byte
little-endian call ID (zero for group voice) followed by 1..500 Opus bytes.
Compressed audio is routed only to capable peers, with the stream ID prefix
replacing the call ID. The server assigns priority and checks every route.
Direct text uses directory/thread/direct/read independently of chat.
Close 4003 ends access and 4004 indicates this account opened the booking
on another device.
"""
import base64
import secrets
import unicodedata
from collections import deque
import hashlib
import itertools
import json
import re
import select
import socket
import ssl
import struct
import threading
import time


CHANNELS = ('Production', 'Audio', 'Lighting', 'Video', 'Stage', 'Warehouse')
DIRECT = ('directory', 'thread', 'direct', 'read')
RING_SECONDS = 30
MAX_MESSAGE = 16384
_slots = threading.BoundedSemaphore(128)
_lock = threading.Lock()
_rooms = {}
_streams = itertools.count(1)
_calls = itertools.count(1)
_checks = itertools.count(1)
_dropped = {}


def metrics(path):
    """Snapshot counts without exposing keys, call partners or assignments."""
    database = path.resolve()
    with _lock:
        users = [dict(id=p.user['id'], name=p.user['name'], role=p.user['role'],
                      queued=len(p.queue), opus=p.opus)
                 for (db, _), room in _rooms.items() if db == database
                 for p in room.users.values() if not p.final]
        return dict(connected=len(users), users=users, queued=sum(u['queued'] for u in users),
                    dropped=_dropped.get(database, 0))


def drop(path, count=1):
    # Called under the same lock as metrics. Bound old counters when a test
    # process cycles through many disposable databases.
    if path not in _dropped and len(_dropped) >= 32:
        del _dropped[next(iter(_dropped))]
    _dropped[path] = _dropped.get(path, 0) + count


def frame(opcode, payload):
    n = len(payload)
    length = (bytes([n]) if n < 126 else struct.pack('!BH', 126, n) if n < 65536
              else struct.pack('!BQ', 127, n))
    return bytes([128 | opcode]) + length + payload


def event(kind, **data):
    return frame(1, json.dumps(dict(data, type=kind), separators=(',', ':')).encode())


class ProtocolError(Exception):
    pass


class Reader:
    """Incremental masked client frames, including interleaved control frames."""
    def __init__(self):
        self.buffer = bytearray()
        self.partial = bytearray()
        self.opcode = None

    def feed(self, data):
        buf = self.buffer
        buf.extend(data)
        while len(buf) >= 6:
            fin, op, n = buf[0] & 128, buf[0] & 15, buf[1] & 127
            if (buf[0] & 112 or not buf[1] & 128 or op not in (0, 1, 2, 8, 9, 10)
                    or op >= 8 and (not fin or n > 125)):
                raise ProtocolError(1002)
            i = 2
            if n == 127:
                raise ProtocolError(1009)
            if n == 126:
                n = int.from_bytes(buf[2:4], 'big')
                if n < 126:
                    raise ProtocolError(1002)
                i = 4
            if op < 8 and n + len(self.partial) > MAX_MESSAGE:
                raise ProtocolError(1009)
            end = i + 4 + n
            if len(buf) < end:
                return
            mask = buf[i:i+4]
            # XOR in C for audio packets from simultaneous speakers.
            word = int.from_bytes(buf[i+4:end], 'little')
            key = int.from_bytes((mask * ((n + 3) // 4))[:n], 'little')
            payload = (word ^ key).to_bytes(n, 'little')
            del buf[:end]
            if op >= 8:
                yield op, payload
                continue
            if (op == 0) != (self.opcode is not None):
                raise ProtocolError(1002)
            self.opcode = op or self.opcode
            self.partial.extend(payload)
            if fin:
                yield self.opcode, bytes(self.partial)
                self.opcode = None
                self.partial.clear()


class Whisper:
    """One pending or active pair. All transitions run under the relay lock."""
    def __init__(self, caller, callee):
        self.caller, self.callee = caller, callee
        self.id = next(_calls) % 0x3fffffff or 0x3fffffff
        self.deadline = time.monotonic() + RING_SECONDS
        self.active = False
        caller.call = callee.call = self
        self.tell(caller, 'outgoing')
        self.tell(callee, 'incoming')
        caller.leave_buses()

    def other(self, peer):
        return self.callee if peer is self.caller else self.caller

    def tell(self, peer, state, **extra):
        other = self.other(peer).user
        peer.enqueue(event('whisper', state=state, call=self.id, peer=other['id'],
                           name=other['name'], stream=self.other(peer).stream, **extra))

    def expired(self):
        if not self.active and time.monotonic() >= self.deadline:
            self.end('No answer')
            return True
        return False

    def accept(self):
        self.active = True
        self.tell(self.caller, 'active')
        self.tell(self.callee, 'active')
        self.callee.leave_buses()

    def end(self, reason):
        refresh = False
        for peer in (self.caller, self.callee):
            peer.call = None
            # An unanswered ring cannot take a crew member off an open
            # production mic. Accepted calls always leave both mics off.
            if self.active or peer is self.caller:
                refresh = refresh or bool(peer.listen)
                peer.listen = []
                peer.talk = []
                peer.priority = False
            peer.purge()
            self.tell(peer, 'ended', reason=reason)
        self.active = False
        if refresh:
            self.caller.room.roster()



SCHEMA64 = """
CREATE TABLE IF NOT EXISTS crew_whisper_denied(
 booking TEXT NOT NULL, account TEXT NOT NULL, PRIMARY KEY(booking,account));
CREATE TABLE IF NOT EXISTS crew_station64(
 booking TEXT NOT NULL, account TEXT NOT NULL, station TEXT NOT NULL,
 PRIMARY KEY(booking,account), UNIQUE(booking,station));
CREATE TABLE IF NOT EXISTS crew_shift64(
 booking TEXT NOT NULL, account TEXT NOT NULL, incoming INTEGER NOT NULL, data TEXT NOT NULL,
 PRIMARY KEY(booking,account,incoming));
CREATE TABLE IF NOT EXISTS crew_notice64(
 booking TEXT NOT NULL, channel TEXT NOT NULL, seq INTEGER NOT NULL, required INTEGER NOT NULL,
 author TEXT NOT NULL, body TEXT NOT NULL, stamp TEXT NOT NULL, PRIMARY KEY(booking,seq));
CREATE TABLE IF NOT EXISTS crew_receipt64(
 booking TEXT NOT NULL, seq INTEGER NOT NULL, account TEXT NOT NULL,
 delivered TEXT NOT NULL, confirmed TEXT, PRIMARY KEY(booking,seq,account));
"""


def clear64(db, show=None, channel=None, account=None):
    if account is not None:
        for table in ('crew_shift64','crew_station64','crew_whisper_denied'):
            db.execute(f'DELETE FROM {table} WHERE account=?', (account,))
    elif channel is None:
        for table in ('crew_shift64','crew_station64','crew_receipt64','crew_notice64','crew_whisper_denied'):
            db.execute(f'DELETE FROM {table} WHERE booking=?', (show,))
    else:
        db.execute('DELETE FROM crew_receipt64 WHERE booking=? AND seq IN '
                   '(SELECT seq FROM crew_notice64 WHERE booking=? AND channel=?)',(show,show,channel))
        db.execute('DELETE FROM crew_notice64 WHERE booking=? AND channel=?',(show,channel))
        # Trim removed buses but preserve unrelated handoff notes. A deleted
        # bus cannot regain a mixer entry through a newly created namesake.
        for who,raw in db.execute('SELECT account,data FROM crew_shift64 WHERE booking=? AND incoming=1',
                                  (show,)).fetchall():
            packet = json.loads(raw)
            if channel in packet['channels']:
                packet['channels'].remove(channel)
                for field in ('listen','talk','strips'):
                    packet['mix'][field] = [v for v in packet['mix'][field]
                                             if (v[0] if field=='strips' else v)!=channel]
                if not packet['channels']:
                    db.execute('DELETE FROM crew_shift64 WHERE booking=? AND account=? AND incoming=1',(show,who))
                else:
                    db.execute('UPDATE crew_shift64 SET data=? WHERE booking=? AND account=? AND incoming=1',
                               (json.dumps(packet),show,who))
        db.execute('DELETE FROM crew_shift64 WHERE booking=? AND incoming=0',(show,))


def stations(db, show):
    return dict(db.execute('SELECT account,station FROM crew_station64 WHERE booking=?',(show,)))


def shift(db, show, account, incoming):
    row = db.execute('SELECT data FROM crew_shift64 WHERE booking=? AND account=? AND incoming=?',
                     (show,account,int(incoming))).fetchone()
    return json.loads(row[0]) if row else None


def crew_change(db, req, show, crew, names, assigned, priority, need):
    people = {a['id']:a for a in crew}
    source = req.get('id')
    need(isinstance(source,str) and source in people,'Select a current crew member.')
    roles = stations(db,show)
    for account in set(roles)-people.keys():
        db.execute('DELETE FROM crew_station64 WHERE booking=? AND account=?',(show,account))
        del roles[account]
    if req['op']=='station':
        value = req.get('station')
        need(isinstance(value,str) and len(value)<=40 and (not value or value.isprintable()),
             'Use a visible post name of up to 40 characters.')
        value = ' '.join(unicodedata.normalize('NFKC',value).split())
        need(len(value)<=40 and (not value or (value.isprintable() and
             all(v.casefold()!=value.casefold() for k,v in roles.items() if k!=source))),
             'That post is unavailable. Clear or hand it off first.')
        db.execute('DELETE FROM crew_station64 WHERE booking=? AND account=?',(show,source))
        if value:
            db.execute('INSERT INTO crew_station64 VALUES (?,?,?)',(show,source,value))
        return source
    target = req.get('target')
    need(isinstance(target,str) and target in people and source!=target, 'Select a different replacement.')
    need(target not in roles, 'Clear or hand off the replacement’s current post first.')
    need(not shift(db,show,target,True),'Ask the replacement to clear their previous handoff first.')
    snapshot = shift(db,show,source,False)
    need(snapshot and snapshot['id']==req.get('snapshot') and snapshot['version']==req['version'],
         'Have the outgoing operator share the latest mix, then refresh.',409)
    routes = assigned.get(source,names)
    need(routes, 'The outgoing operator has no channels.')
    # Freeze current access. No automatic future access, keys, elevated privileges or DMs move.
    for who, selection in ((source,[]),(target,list(routes))):
        db.execute('INSERT OR REPLACE INTO channel_assignment VALUES (?,?,?)',(show,who,json.dumps(selection)))
        assigned[who] = selection
    db.execute('DELETE FROM channel_priority WHERE booking=? AND account=?',(show,source))
    priority.discard(source)
    db.execute('UPDATE crew_station64 SET account=? WHERE booking=? AND account=?',(target,show,source))
    db.execute('DELETE FROM crew_shift64 WHERE booking=? AND account IN (?,?)',(show,source,target))
    snapshot.update(sender=people[source]['name'],post=roles.get(source,''),channels=routes)
    db.execute('INSERT INTO crew_shift64 VALUES (?,?,1,?)',(show,target,json.dumps(snapshot)))
    return source+' -> '+target


def prepare(db, req, show, me, names, need):
    note, mix = req.get('note'),req.get('mix')
    need(names and isinstance(note,str) and 0<len(note.strip())<=1200,'Enter duties and pending instructions.')
    need(isinstance(mix,dict) and type(mix.get('muted')) is bool, 'Review your mix.')
    for key in ('talk','listen'):
        group = mix.get(key)
        need(isinstance(group,list) and all(isinstance(c,str) and c in names for c in group)
             and len(group)==len(set(group)), 'Review the selected routes.')
    strips = mix.get('strips')
    need(isinstance(strips,list) and len(strips)==len(names), 'Refresh your mixer.')
    clean = []
    for c,item in zip(names,strips):
        need(isinstance(item,list) and len(item)==2 and item[0]==c and isinstance(item[1],dict),'Check mixer channels.')
        v = item[1]
        for k,a,b in (('gain',0,150),('pan',-100,100)):
            need(type(v.get(k)) is int and a<=v[k]<=b,'Check levels.')
        need(type(v.get('mute')) is bool and type(v.get('solo')) is bool,'Check mute and solo settings.')
        clean.append([c,{k:v[k] for k in ('gain','pan','mute','solo')}])
    data = dict(note=note.strip(),version=req['version'],id=secrets.token_hex(12),
                mix=dict(strips=clean,talk=mix['talk'],listen=mix['listen'],muted=mix['muted']))
    db.execute('INSERT OR REPLACE INTO crew_shift64 VALUES (?,?,0,?)',(show,me,json.dumps(data)))


def notice64(db, req, user, show, names, need, now):
    """Resolve destinations on the server using the viewer's live assignment."""
    me, op = user['id'], req.get('operation')
    manager = user['role'] in ('planner','admin')
    seq = req.get('seq')
    channel = None
    if op=='prepare':
        prepare(db,req,show,me,names,need)
    elif op=='taken':
        item = shift(db,show,me,True)
        need(item and item['id']==req.get('snapshot'),'Refresh handoff details.',409)
        db.execute('DELETE FROM crew_shift64 WHERE booking=? AND account=? AND incoming=1',(show,me))
    elif op=='pin':
        need(manager,'Only a manager may pin instructions.',403)
        need(type(seq) is int and 0<seq<2**63 and type(req.get('required')) is bool,'Select a channel message.')
        row = db.execute('SELECT channel,user,text FROM channel_message WHERE booking=? AND seq=?',(show,seq)).fetchone()
        need(row and row[0] in names and row[0]==req.get('destination'),'Select an accessible channel message.',403)
        channel = row[0]
        need(db.execute('SELECT count(*) FROM crew_notice64 WHERE booking=? AND channel=?',(show,channel)).fetchone()[0]<4,
             'Unpin an instruction first. Up to four per channel.')
        need(not db.execute('SELECT 1 FROM crew_notice64 WHERE booking=? AND seq=?',(show,seq)).fetchone(),
             'Message already pinned.',409)
        db.execute('INSERT INTO crew_notice64 VALUES (?,?,?,?,?,?,?)',(show,channel,seq,int(req['required']),row[1],row[2],now()))
    elif op=='received':
        # One atomic receipt batch avoids a storm of writes on a busy reconnect.
        need(isinstance(seq,list) and 1<=len(seq)<=128 and
             all(type(n) is int and 0<n<2**63 for n in seq),'Check delivery batch.')
        selection = set(seq)
        pending = [(n,bus) for n,bus in db.execute('SELECT seq,channel FROM crew_notice64 WHERE booking=?',(show,))
                   if n in selection and bus in names]
        need(len(pending)==len(selection),'Refresh the list of pinned messages.',409)
        channel = sorted({bus for n,bus in pending})
        stamp = now()
        for n,bus in pending:
            db.execute('INSERT OR IGNORE INTO crew_receipt64 VALUES (?,?,?,?,NULL)',(show,n,me,stamp))
    elif op in ('remove','confirm'):
        need(type(seq) is int and 0<seq<2**63,'Select an instruction.')
        found = db.execute('SELECT channel,required FROM crew_notice64 WHERE booking=? AND seq=?',(show,seq)).fetchone()
        need(found and found[0] in names,'Instruction unavailable.',403)
        channel = found[0]
        if op=='remove':
            need(manager,'Only a manager may remove an instruction.',403)
            db.execute('DELETE FROM crew_notice64 WHERE booking=? AND seq=?',(show,seq))
            db.execute('DELETE FROM crew_receipt64 WHERE booking=? AND seq=?',(show,seq))
        else:
            db.execute('INSERT OR IGNORE INTO crew_receipt64 VALUES (?,?,?,?,NULL)',(show,seq,me,now()))
            if op=='confirm':
                need(found[1], 'Acknowledgment is not required for this instruction.')
                db.execute('UPDATE crew_receipt64 SET confirmed=coalesce(confirmed,?) WHERE booking=? AND seq=? AND account=?',
                           (now(),show,seq,me))
    else:
        need(op=='list','Unknown crew notice action.')
    return dict(changed=channel, operation=op)



def board64(db, user, show, names, directory):
    me = user['id']
    roles = stations(db,show)
    manager = user['role'] in ('planner','admin')
    rows = []
    viewers = {}
    for channel,seq,required,author,body,stamp in db.execute(
            'SELECT n.channel,n.seq,n.required,a.name,n.body,n.stamp FROM crew_notice64 n JOIN account a ON a.id=n.author '
            'WHERE n.booking=? ORDER BY n.seq DESC',(show,)):
        if channel not in names:
            continue
        receipt = {i:(d,a) for i,d,a in db.execute('SELECT account,delivered,confirmed FROM crew_receipt64 '
                                                    'WHERE booking=? AND seq=?',(show,seq))}
        row = dict(channel=channel,seq=seq,required=bool(required),author=author,body=body,at=stamp,
                   delivered=me in receipt,confirmed=bool(receipt.get(me,(None,None))[1]))
        if manager:
            if channel not in viewers:
                viewers[channel] = [dict(id=me,name=user['name'])]+directory(db,show,me,[channel])
            row['crew'] = [dict(id=c['id'],name=c['name'],post=roles.get(c['id'],''),
                                delivered=receipt.get(c['id'],(None,None))[0],
                                confirmed=receipt.get(c['id'],(None,None))[1]) for c in viewers[channel]]
        rows.append(row)
    packet = shift(db,show,me,True)
    if packet and not set(packet['channels']).issubset(names):
        packet = None
    return dict(pins=rows,post=roles.get(me,''),handoff=packet)


class Huddle:
    """One fixed invite list, one booking, one ephemeral full-duplex call."""
    def __init__(self, host, guests):
        self.caller = host
        self.id = 0x40000000 | (next(_calls) & 0x3fffffff)
        self.deadline = time.monotonic()+RING_SECONDS
        self.joined = [host]
        self.pending = list(guests)
        for member in self.joined+self.pending:
            member.call = self
        self.notify()
        host.leave_buses()

    def valid(self):
        peers = self.joined+self.pending
        return (len(peers)>1 and all(not p.final and p.user['expires']>time.time() for p in peers)
                and bool(self.caller.allowed.intersection(*(p.allowed for p in peers))))

    def notify(self):
        present = [dict(name=p.user['name'],id=p.user['id'],stream=p.stream,opus=p.opus) for p in self.joined]
        waiting = [p.user['name'] for p in self.pending]
        for p in self.joined+self.pending:
            state = 'incoming' if p in self.pending else 'active' if len(self.joined)>1 else 'outgoing'
            p.enqueue(event('whisper',huddle=True,state=state,peer=self.caller.user['id'],call=self.id,
                            name=self.caller.user['name'],people=present,waiting=waiting))

    def expired(self):
        if self.pending and time.monotonic()>=self.deadline:
            for p in list(self.pending):
                self.remove(p,'No answer')
                if not self.joined:
                    return True
        return False

    def accept(self, peer):
        self.pending.remove(peer)
        self.joined.append(peer)
        peer.leave_buses()
        self.notify()

    def discard(self, peer, reason):
        peer.call = None
        if peer in self.joined:
            self.joined.remove(peer)
            peer.leave_buses()
            peer.purge()
        else:
            self.pending.remove(peer)
        peer.enqueue(event('whisper',huddle=True,state='ended',call=self.id,reason=reason))

    def remove(self, peer, reason):
        self.discard(peer,reason)
        if peer is self.caller or len(self.joined+self.pending)<2:
            self.end('Group ended')
        else:
            self.notify()

    def end(self, reason):
        for p in self.joined+self.pending:
            self.discard(p,reason)

    def chat(self, source, text):
        packet = event('huddleText',call=self.id,author=source.user['name'],text=text)
        for p in self.joined:
            p.enqueue(packet,source=self)

    def audio(self, source, data, now, compressed):
        if source not in self.joined or not self.valid():
            return
        packet = frame(2,source.header+data)
        for other in self.joined:
            if other is not source and (not compressed or other.opus):
                other.enqueue(packet,now,self)


class QuickWhisper:
    """One outgoing key per station, independent incoming streams, no bus changes."""
    def __init__(self, sender, target, request):
        self.sender, self.target, self.request = sender, target, request
        self.id = 0xc0000000 | (next(_calls) & 0x3fffffff)
        self.stream = next(_streams) % 0xffffffff or 0xffffffff
        sender.outgoing = self
        target.incoming.add(self)
        for peer, other, mode in ((target, sender, 'listen'), (sender, target, 'talk')):
            peer.enqueue(event('quickWhisper', mode=mode, call=self.id, stream=self.stream,
                               requestId=request, peer=other.user['id'], name=other.user['name'], opus=other.opus))

    @staticmethod
    def allowed(a, b):
        return (a.can_whisper and a.accept_quick and b.accept_quick and a is not b
                and not a.allowed.isdisjoint(b.allowed) and not a.talk
                and not (a.final or b.final or a.call or b.call or a.feed or b.feed or a.bridge or b.bridge)
                and not (a.ifb and a.ifb.sender is a)
                and min(a.user['expires'], b.user['expires']) > time.time())

    def end(self):
        self.sender.outgoing = None
        self.target.incoming.remove(self)
        self.target.purge()
        for peer in (self.sender, self.target):
            peer.enqueue(event('quickWhisper', mode='end', call=self.id, requestId=self.request))


class Foldback:
    """A momentary one-way interrupt. No return capture or normal voice bus."""
    def __init__(self, sender, target, request):
        self.sender, self.target = sender, target
        self.id = 0x80000000 | (next(_calls) & 0x3fffffff)
        self.stream = next(_streams) % 0xffffffff or 0xffffffff
        self.deadline = time.monotonic() + 30
        sender.ifb = target.ifb = self
        target.enqueue(event('ifb', mode='listen', call=self.id, stream=self.stream,
                             name=sender.user['name']))
        sender.enqueue(event('ifb', mode='talk', call=self.id, stream=self.stream,
                             requestId=request, name=target.user['name'], opus=target.opus))

    def valid(self):
        a, b = self.sender, self.target
        return (a.can_priority and b.accept_ifb and not a.allowed.isdisjoint(b.allowed)
                and not (a.final or b.final or a.call or b.call or a.talk or a.feed or b.feed
                         or a.bridge or b.bridge)
                and min(a.user['expires'], b.user['expires']) > time.time()
                and time.monotonic() < self.deadline)

    def end(self):
        for peer in (self.target, self.sender):
            peer.ifb = None
            peer.purge()
            peer.enqueue(event('ifb', mode='end', call=self.id))


class Room:
    """All people in one booking, each with an independent set of routes."""
    def __init__(self):
        self.order = threading.Lock()
        self.outbox = deque()
        self.sending = False
        self.users = {}
        self.connections = 0
        self.generation = 0
        self.version = -1
        self.tally_owner = None
        self.tally_until = 0

    def roster(self):
        # Peers with the same permissions can share the serialized packet.
        packets = {}
        for peer in self.users.values():
            visible = peer.allowed
            # Two people with no assignments must each see only themselves.
            group = (visible or peer, peer.studio, peer.quick)
            if group not in packets:
                members = [dict(id=i, name=p.user['name'], stream=p.stream, direct=p.direct,
                                opus=p.opus, priority=p.priority and not visible.isdisjoint(p.talk),
                                listen=[c for c in p.listen if c in visible],
                                talk=[c for c in p.talk if c in visible])
                           for i, p in self.users.items()
                           if p is peer or not visible.isdisjoint(p.allowed)]
                if peer.quick:
                    for member in members:
                        member['quickWhisper'] = self.users[member['id']].accept_quick
                if peer.studio:
                    for member in members:
                        station = self.users[member['id']]
                        member.update(bridge=station.bridge, ifb=station.accept_ifb)
                        if station.feed and station.feed['channel'] in visible:
                            member['feed'] = dict(station.feed, live=bool(station.talk))
                            member['talk'] = []  # Separate from conversation buses.
                packets[group] = event('roster', members=members)
            peer.enqueue(packets[group])

    def refresh_contacts(self):
        # A grant, withdrawal or revocation may concern an offline contact.
        # Each panel refreshes its own authorized directory, never a global list.
        packet = event('contactsChanged')
        for peer in self.users.values():
            if peer.direct:
                peer.enqueue(packet)

    def submit(self, peer, req):
        # Called under the relay lock. Serialize history reads and chat
        # commits off the socket threads so a busy database can't stall audio.
        if len(self.outbox) >= 96:
            if req['type'] == 'catalog':
                peer.close(1012, 'Refresh crew assignments.')
            else:
                peer.error(req['type'], 'Channel busy. Please send again.')
            return
        self.outbox.append((peer, req, peer.version))
        if not self.sending:
            self.sending = True
            threading.Thread(target=self.drain, args=(peer.scope,), daemon=True).start()

    def drain(self, scope):
        while True:
            with _lock:
                if not self.outbox:
                    self.sending = False
                    if not self.connections:
                        del _rooms[scope]
                    return
                peer, req, version = self.outbox.popleft()
                if peer.final:
                    continue
                if version != peer.version:
                    if req['type'] != 'catalog':
                        peer.error(req['type'], 'Channel assignments changed. Please retry.')
                    continue
            with self.order:
                if req['type'] in DIRECT:
                    peer.private(req, version)
                elif req['type']=='notice64':
                    peer.notice(req,version)
                elif req['type'] == 'message':
                    peer.post(req, version)
                else:
                    peer.focus(req, version)


def restore_plan(db, req, show, names, crew, assigned, priority_ids, need):
    """Replace only this booking's active accounts, under server.intercom's write lock."""
    people = {a['id']: a['role'] for a in crew}
    plan = req.get('plan')
    stale = 'Crew or channels changed. Save a new preset after reviewing access.'
    need(req.get('names') == names and isinstance(plan, list) and len(plan) == len(people), stale)
    seen = set()
    for row in plan:
        need(isinstance(row, dict), stale)
        identity = row.get('id')
        need(isinstance(identity, str) and identity in people and identity not in seen, stale)
        seen.add(identity)
        routes = row.get('channels')
        need('channels' in row and (routes is None or isinstance(routes, list)
             and len(routes) <= len(names) and all(isinstance(v, str) and v in names for v in routes)
             and len(routes) == len(set(routes))), 'Check preset routes.')
        need(type(row.get('priority')) is bool, 'Check preset priority.')
    for row in plan:
        identity, routes = row['id'], row['channels']
        if routes is None:
            assigned.pop(identity, None)
            db.execute('DELETE FROM channel_assignment WHERE booking=? AND account=?', (show,identity))
        else:
            ordered = assigned[identity] = [c for c in names if c in routes]
            db.execute('INSERT OR REPLACE INTO channel_assignment VALUES (?,?,?)',
                       (show, identity, json.dumps(ordered)))
        if people[identity] not in ('planner', 'admin'):
            if row['priority']:
                priority_ids.add(identity)
                db.execute('INSERT OR IGNORE INTO channel_priority VALUES (?,?)', (show,identity))
            else:
                priority_ids.discard(identity)
                db.execute('DELETE FROM channel_priority WHERE booking=? AND account=?', (show,identity))


def configure(path, show, version, channels, assignments, priority_ids=(), replacement=None, denied=()):
    """Apply a committed catalog immediately. Grants never open the mic."""
    scope = path.resolve(), show
    with _lock:
        room = _rooms.get(scope)
        if not room or version <= room.version:
            return
        room.generation += 1
        room.version = version
        for identity, peer in room.users.items():
            allowed = frozenset(assignments.get(identity, channels))
            if identity==replacement:
                peer.talk = []
                peer.priority = False
                peer.feed = None
                if peer.ifb:
                    peer.ifb.end()
                if peer.call:
                    peer.call.end('Shift change')
                peer.enqueue(event('replacement64'))
            peer.version = version
            peer.allowed = allowed
            peer.channels = [c for c in channels if c in allowed]
            peer.listen = [c for c in peer.listen if c in allowed]
            peer.talk = [c for c in peer.talk if c in allowed]
            peer.can_priority = peer.user['role'] in ('admin', 'planner') or identity in priority_ids
            peer.can_whisper = identity not in denied
            if peer.priority and (not peer.can_priority or not peer.talk):
                peer.talk = []
                peer.priority = False
        # Keep queued frames for unchanged routes. Old frames must not bleed
        # across a revocation of either the sender's or listener's assignment.
        for peer in list(room.users.values()):
            peer.programs = frozenset(p for p in peer.programs if p[1] in peer.allowed)
            if peer.feed and (peer.feed['channel'] not in peer.allowed or not peer.can_priority):
                peer.feed = None
                peer.talk = []
            if peer.ifb and not peer.ifb.valid():
                peer.ifb.end()
            if peer.outgoing and (replacement in (peer.user['id'],peer.outgoing.target.user['id'])
                                  or not QuickWhisper.allowed(peer, peer.outgoing.target)):
                peer.outgoing.end()
            if peer.call and not peer.call.caller.can_whisper:
                peer.call.end('Whisper permission changed')
            elif isinstance(peer.call,Huddle):
                if not peer.call.valid():
                    peer.call.end('Channel access changed')
            elif peer.call and peer.allowed.isdisjoint(peer.call.other(peer).allowed):
                peer.call.end('Channel access changed')
            peer.purge()
            if peer.channel not in peer.allowed and (peer.channels or peer.channel is not None):
                peer.channel = None
                if peer.channels:
                    room.submit(peer, dict(type='catalog', channel=peer.channels[0]))
                else:
                    peer.catalog(messages=[])
            else:
                peer.catalog()
        room.roster()


def contacts_changed(path, show=None):
    """Notify online direct clients after account grants and field publication."""
    path = path.resolve()
    with _lock:
        for (database, booking), room in _rooms.items():
            if database == path and (show is None or booking == show):
                room.refresh_contacts()


def invalidate(path, *, account=None, show=None, field=False):
    """Stop affected streams immediately after revocation, withdrawal or deletion."""
    path = path.resolve()
    with _lock:
        for (database, booking), room in _rooms.items():
            if database != path or show is not None and booking != show:
                continue
            room.generation += 1
            if account is None and not field:
                room.version = -1
            for user_id, peer in list(room.users.items()):
                peer.purge()
                if account is not None and account != user_id:
                    continue
                if field and peer.user['role'] not in ('technician', 'warehouse'):
                    continue
                peer.close(4003, 'Channel access ended.')
            room.refresh_contacts()


class Peer:
    def __init__(self, handler, wake):
        self.server = handler.server
        self.recorder = getattr(getattr(self.server,'monitor',None),'recorder',None)
        self.meter = getattr(handler, 'meter', lambda incoming, outgoing: None)
        self.path = self.server.database.resolve()
        self.wake = wake
        self.queue = deque()
        self.queued_bytes = 0
        self.final = self.room = self.user = None
        self.stream = next(_streams) % 0xffffffff or 0xffffffff
        self.header = struct.pack('<I', self.stream)
        self.listen = []
        self.talk = []
        self.call = None
        self.extended = False
        self.direct = False
        self.quick = self.accept_quick = self.can_whisper = False
        self.outgoing = None
        self.incoming = set()
        self.priority = self.can_priority = self.opus = False
        self.channel = None
        self.checking = False
        self.console = self.studio = self.bridge = self.accept_ifb = False
        self.ifb = self.feed = None
        self.programs = frozenset()
        self.last_tally = -100
        self.indicators = {}
        self.last_beacon = self.last_roll = -100
        self.audio_drops = self.audio_sent = 0
        self.tokens = 100
        self.started = self.last_request = self.last_ping = self.pong = time.monotonic()

    def notify(self):
        # A full wake socket already has a pending notification.
        try:
            self.wake.send(b'x')
        except BlockingIOError:
            pass

    def enqueue(self, packet, timestamp=None, source=None):
        if self.final:
            return
        if len(self.queue) >= 256 or self.queued_bytes + len(packet) > 4 * 1024 * 1024:
            # Never build a backlog for a slow listener. Drop late audio.
            # A control overflow reconnects and reloads committed history.
            if timestamp is None:
                # The owner removes this peer after the broadcast iteration.
                self.final = frame(8, struct.pack('!H', 1013))
                self.queue.clear()
                self.notify()
            else:
                self.audio_drops += 1
                if self.recorder and self.user:
                    self.recorder.note(self.user,'Communications','Listener queue dropped frames',self.scope[1][:10],15)
                drop(self.path)
            return
        self.queue.append((packet, timestamp, source))
        self.queued_bytes += len(packet)
        if len(self.queue) == 1:
            self.notify()

    def purge(self):
        def keep(source):
            if source is None:
                return True
            if isinstance(source,Huddle):
                return self.call is source and self in source.joined
            if isinstance(source, Whisper):
                return self.call is source and source.active
            if isinstance(source, Foldback):
                return self.ifb is source
            if isinstance(source, QuickWhisper):
                return source in self.incoming
            if isinstance(source, Peer):
                return self.hears_program(source)
            if isinstance(source, int):
                return source == self.room.generation
            sender, routes = source
            return any(c in self.listen and c in sender.allowed for c in routes)
        self.queue = deque(item for item in self.queue if keep(item[2]))
        self.queued_bytes = sum(len(item[0]) for item in self.queue)

    def error(self, request, message, **extra):
        self.enqueue(event('error', request=request, message=message, **extra))

    def catalog(self, **extra):
        if self.quick:
            extra['canWhisper'] = self.can_whisper
        self.enqueue(event('catalog', channels=self.channels, version=self.version,
                           channel=self.channel, listen=self.listen, talk=self.talk,
                           canPriority=self.can_priority, **extra))

    def leave(self):
        if self.user and self.room.users.get(self.user['id']) is self:
            if self.recorder:
                self.recorder.note(self.user,'Communications','Intercom disconnected',self.scope[1][:10])
            del self.room.users[self.user['id']]
            self.stop_quick()
            if self.ifb:
                self.ifb.end()
            if self.room.tally_owner is self:
                self.room.tally_owner = None
            if isinstance(self.call,Huddle):
                self.call.remove(self,'Disconnected')
            elif self.call:
                self.call.end('Disconnected')
            self.room.roster()

    def close(self, code, reason=''):
        if self.final:
            return
        self.final = frame(8, struct.pack('!H', code) + reason.encode())
        if reason:
            self.final = event('error', message=reason) + self.final
        self.queue.clear()
        self.notify()
        self.leave()

    def api(self, mode, channel=None, *, focus_version=None, **extra):
        if self.final:
            return None
        _, show = self.scope
        try:
            return self.server.channel_api(self.path, self.key, dict(
                action='channels', mode=mode, show=show, channel=channel, **extra))
        except Exception as exc:
            status = getattr(exc, 'status', None)
            with _lock:
                if status == 403 and focus_version is not None and self.version != focus_version:
                    # This async history request lost its channel during a live
                    # reassignment. The newer catalog supplies a valid focus.
                    return None
                if (mode in DIRECT or mode=='notice64') and status in (403, 404, 409, 422, 429):
                    self.error(mode, str(exc), peer=extra.get('peer'))
                elif mode == 'send' and status in (409, 422, 429):
                    self.error('message', str(exc), channel=channel)
                elif status in (401, 403, 404, 409, 422):
                    self.close(4003, 'Check your key, booking and channel access.')
                else:
                    self.close(1011, 'Channel service temporarily unavailable.')
            return None

    def join(self, req):
        self.key, show, channel = req.get('key'), req.get('show'), req.get('channel')
        if not (req.get('type') == 'join' and isinstance(self.key, str)
                and re.fullmatch('[A-Za-z0-9_-]{43}', self.key) and isinstance(show, str)
                and 0 < len(show) <= 2000 and (channel is None or isinstance(channel, str))):
            raise ProtocolError(4003)
        self.scope = self.path, show
        self.direct = req.get('direct') is True
        self.quick = self.direct and req.get('quickWhisper') is True
        self.console = req.get('console') is True
        self.studio = self.console and req.get('studio') is True
        self.extended = self.studio and req.get('extended64') is True
        self.opus = req.get('opus') is True
        with _lock:
            self.room = room = _rooms.setdefault(self.scope, Room())
            room.connections += 1
            generation = room.generation
        with room.order:
            result = self.api('join', channel)
            if not result:
                return
            # Serializing a full history must not stall audio in other rooms.
            self.can_priority = result['user']['role'] in ('admin','planner') or result.get('priority') is True
            self.can_whisper = result.get('whisper', True) is True
            history = event('ready', direct=True, opus=self.opus, canPriority=self.can_priority,
                            **({'canWhisper': self.can_whisper} if self.quick else {}),
                            **({'console': True} if self.console else {}),
                            **({'extended64': True} if self.extended else {}),
                            **({'studio': True} if self.studio else {}),
                            monitor=True, messages=result['messages'], channel=result['channel'],
                            channels=result['channels'], version=result['version'])
            with _lock:
                if generation != room.generation or result['version'] < room.version:
                    # The revoked account may be unrelated. Retry the join and
                    # check access again without sending stale history.
                    self.close(1012, 'Channel access changed. Reconnecting.')
                    return
                self.user = result['user']
                self.channels = result['channels']
                self.allowed = frozenset(self.channels)
                self.version = result['version']
                self.channel = result['channel']
                identity = self.user['id']
                if identity in room.users:
                    room.users[identity].close(4004, 'Channel opened on another device.')
                room.users[identity] = self
                if self.recorder:
                    self.recorder.note(self.user,'Communications','Intercom joined',show[:10])
                self.check_at = time.monotonic() + 3
                self.enqueue(history)
                room.roster()

    def post(self, req, version):
        channel = req['channel']
        result = self.api('send', channel, id=req.get('id'), text=req.get('text'), version=version)
        if not result:
            return
        packet = event('message', channel=channel, message=result['message'])
        with _lock:
            if self.version != version:
                self.error('message', 'Channel assignments changed. Review your message.', channel=channel)
                return
            recipients = [self] if result.get('duplicate') else self.room.users.values()
            for target in recipients:
                if target.channel == channel and channel in target.allowed:
                    target.enqueue(packet)

    def focus(self, req, version):
        channel = req['channel']
        result = self.api('join', channel, focus_version=version)
        if not result:
            return
        kind = 'catalog' if req['type'] == 'catalog' else 'history'
        messages = result['messages']
        with _lock:
            if self.final or self.version != version or result['version'] != version:
                if kind == 'history':
                    self.error('chat', 'Channel assignments changed. Please retry.')
                return
            self.channel = channel
            if kind == 'catalog':
                self.catalog(messages=messages)
            else:
                self.enqueue(event(kind, channel=channel, messages=messages))

    def private(self, req, version):
        """Authorize each private operation in the database, including offline text."""
        kind = req['type']
        peer = req.get('peer')
        fields = {'directory': (), 'thread': ('peer',), 'read': ('peer', 'seq'),
                  'direct': ('peer', 'id', 'text', 'post')}
        with _lock:
            generation = self.room.generation
        result = self.api(kind, version=version, **{k:req.get(k) for k in fields[kind]})
        if result is None or kind == 'read':
            return
        if kind == 'directory':
            packet = event(kind, contacts=result['contacts'])
        elif kind == 'thread':
            packet = event(kind, peer=peer, messages=result['messages'])
        else:
            packet = event(kind, peer=peer, message=result['message'])
        with _lock:
            if self.version != version or generation != self.room.generation:
                self.error(kind, 'Crew access changed. Refresh and retry.', peer=peer)
                return
            self.enqueue(packet, source=generation)
            if kind == 'direct' and not result.get('duplicate'):
                recipient = self.room.users.get(peer)
                if (recipient and recipient is not self and recipient.direct
                        and not self.allowed.isdisjoint(recipient.allowed)):
                    recipient.enqueue(event('direct', peer=self.user['id'], message=result['message']),
                                      source=generation)

    def leave_buses(self):
        self.priority = False
        if self.talk or self.listen or self.programs or self.accept_ifb or self.accept_quick:
            self.accept_quick = False
            self.stop_quick()
            self.programs = frozenset()
            self.accept_ifb = False
            self.talk = []
            self.listen = []
            self.purge()
            self.room.roster()

    def notice(self, req, version):
        with _lock:
            generation = self.room.generation
        fields = {k:req.get(k) for k in ('operation','seq','destination','required','mix','note','snapshot')}
        result = self.api('notice64',version=version,**fields)
        if result is None:
            return
        with _lock:
            if self.final or self.version!=version or self.room.generation!=generation:
                return
            kind, channel = result['operation'],result['changed']
            self.enqueue(event('notice64',**result),source=generation)
            if channel:
                affected = channel if isinstance(channel,list) else [channel]
                for p in self.room.users.values():
                    if p is not self and p.extended and not p.allowed.isdisjoint(affected) and (
                            kind in ('pin','remove') or p.user['role'] in ('admin','planner')):
                        p.enqueue(event('noticeChanged'),source=generation)

    def huddle(self, req, context):
        op, call = req.get('op'), self.call
        if not self.extended:
            return self.error('whisper','Update your crew panel.',**context)
        if op=='invite':
            ids = req.get('peers')
            if (call or self.feed or self.bridge or self.ifb or not isinstance(ids,list) or not 2<=len(ids)<=14
                    or not all(isinstance(i,str) and 0<len(i)<=80 for i in ids) or len(set(ids))!=len(ids)
                    or self.user['id'] in ids or self.user['expires']<=time.time()):
                return self.error('whisper','Choose 2 to 14 other operators and leave any current call or feed.',**context)
            guests = [self.room.users.get(i) for i in ids]
            if (any(not p or p.final or not p.direct or not p.extended or p.user['expires']<=time.time()
                    or p.feed or p.ifb or p.bridge or p.call or p.outgoing or p.incoming for p in guests)
                    or not self.allowed.intersection(*(p.allowed for p in guests))):
                return self.error('whisper','Select available crew with a common assigned channel.',**context)
            Huddle(self,guests)
        elif not isinstance(call,Huddle) or type(req.get('call')) is not int or req['call']!=call.id:
            return self.error('whisper','This group call is unavailable.',**context)
        elif op=='accept' and self in call.pending and call.valid():
            call.accept(self)
        elif op=='decline' and self in call.pending:
            call.remove(self,'Declined')
        elif op=='end':
            call.remove(self,'Left group')
        elif op=='chat' and self in call.joined and call.valid():
            message = req.get('text')
            if isinstance(message,str) and 0<len(message.strip())<=500:
                call.chat(self,message.strip())
            else:
                self.error('huddleText','Use 1 to 500 characters.')
        else:
            self.error('whisper','Group call changed.',**context)

    def in_private(self):
        if isinstance(self.call,Huddle):
            return self in self.call.joined
        return self.call and (self.call.active or self.call.caller is self)


    def stop_quick(self):
        if self.outgoing:
            self.outgoing.end()
        for link in list(self.incoming):
            link.end()

    def quick_control(self, req):
        request, call = req.get('requestId'), req.get('call')
        if req.get('op') == 'end':
            link = self.outgoing
            if link and (type(call) is int and call == link.id or
                         call is None and type(request) is int and request == link.request):
                link.end()
            return
        key = req.get('peer')
        target = self.room.users.get(key) if isinstance(key,str) else None
        if (req.get('op') != 'start' or type(request) is not int or request < 0
                or type(req.get('version')) is not int or req['version'] != self.version
                or self.outgoing or not target or not QuickWhisper.allowed(self, target)):
            return self.error('quickWhisper', 'Whisper unavailable. Check permission and voice connection.',
                              requestId=request if type(request) is int else None)
        QuickWhisper(self, target, request)

    def whisper(self, req):
        op, call = req.get('op'), self.call
        context = {'op': op} if op in ('invite', 'accept', 'decline', 'end') else {}
        if type(req.get('call')) is int:
            context['call'] = req['call']
        if call and (call.expired() or self.call is not call):
            return
        if op == 'invite' and (not self.can_whisper or self.outgoing or self.incoming):
            return self.error('whisper', 'Check Whisper permission or finish current Whisper.', **context)
        if req.get('huddle') is True or isinstance(call,Huddle):
            return self.huddle(req,context)
        if op=='invite' and 'version' in req and req['version']!=self.version:
            return self.error('whisper','Crew changed. Select the post again.',**context)
        if op == 'invite':
            if call or self.ifb or self.feed or self.bridge:
                self.error('whisper', 'Leave the existing call or audio feed first.', **context)
                return
            identity = req.get('peer')
            target = self.room.users.get(identity) if isinstance(identity, str) else None
            if (not target or target is self or target.final or not target.direct
                    or target.feed or target.bridge or target.ifb or target.outgoing or target.incoming
                    or self.allowed.isdisjoint(target.allowed)
                    or min(self.user['expires'], target.user['expires']) <= time.time()):
                self.error('whisper', 'This crew member is unavailable.', **context)
            elif target.call and not target.call.expired():
                self.error('whisper', 'This crew member is busy.', **context)
            else:
                Whisper(self, target)
                return
            # A failed private call must not keep a broadcast mic open.
            if self.talk:
                self.talk = []
                self.priority = False
                self.room.roster()
            return
        if not call or type(req.get('call')) is not int or req['call'] != call.id:
            self.error('whisper', 'This call is no longer available.', **context)
        elif op == 'accept' and self is call.callee and not call.active:
            call.accept()
        elif op == 'decline' and self is call.callee and not call.active:
            call.end('Declined')
        elif op == 'end':
            call.end('Call ended' if call.active else 'Canceled')
        else:
            self.error('whisper', 'This action is unavailable for the current call.', **context)

    def control(self, req):
        """Ephemeral signals only. Never ring outside a shared booking and assignment."""
        kind, now, wall = req['type'], time.monotonic(), time.time()
        if not self.console or self.user['expires'] <= wall:
            return self.error(kind, 'Reconnect to use crew signals.')
        if kind == 'probe':
            if type(req.get('seq')) is int and 0 <= req['seq'] <= 0x7fffffff:
                self.enqueue(event('probe', seq=req['seq'], dropped=self.audio_drops, sent=self.audio_sent))
            return
        def visible(other):
            return (other is not self and other.console and not other.final and
                    other.user['expires'] > wall and not self.allowed.isdisjoint(other.allowed))
        if kind == 'confirmSignal':
            code = req.get('code')
            entry = self.indicators.pop(code, None) if type(code) is int else None
            if entry:
                identity, stream, expires, mode = entry
                sender = self.room.users.get(identity)
                if (expires > now and sender and sender.stream == stream and visible(sender)
                        and (mode == 'beacon' or type(req.get('heard')) is bool)):
                    sender.enqueue(event('signalReply', code=code, peer=self.user['id'],
                                         heard=mode == 'beacon' or req['heard']), source=self.room.generation)
                    return
            return self.error(kind, 'That signal expired. Request another check.')
        if kind == 'roll':
            if self.user['role'] not in ('admin', 'planner'):
                return self.error(kind, 'Only a planner can request a crew check.')
            if now - self.last_roll < 5:
                return self.error(kind, 'Wait five seconds before starting a new check.')
            destinations = [peer for peer in self.room.users.values() if visible(peer)]
            self.last_roll = now
        else:
            if now - self.last_beacon < 2:
                return self.error(kind, 'Wait two seconds before sending another call light.')
            peer = self.room.users.get(req.get('peer')) if isinstance(req.get('peer'), str) else None
            destinations = [peer] if peer and visible(peer) else []
            self.last_beacon = now
        if not destinations:
            return self.error(kind, 'No eligible crew online. Check assignments and client versions.')
        code = next(_checks)
        self.enqueue(event('signalSent', mode=kind, code=code,
                           people=[p.user['id'] for p in destinations]), source=self.room.generation)
        signal = event('signal', mode=kind, code=code, peer=self.user['id'], name=self.user['name'])
        for peer in destinations:
            peer.indicators = {k: v for k, v in peer.indicators.items()
                               if v[2] > now and (v[1], v[3]) != (self.stream, kind)}
            peer.indicators[code] = (self.user['id'], self.stream, now + 60, kind)
            peer.enqueue(signal, source=self.room.generation)

    def studio_control(self, req):
        kind, now = req['type'], time.monotonic()
        if not self.studio or self.user['expires'] <= time.time():
            return self.error(kind, 'Update the crew panel and reconnect.')
        if kind == 'tally':
            if self.user['role'] not in ('admin', 'planner') or not self.allowed:
                return self.error(kind, 'Only an assigned planner can publish tally.')
            if now - self.last_tally < .06:
                return
            self.last_tally = now
            program, preview = req.get('program'), req.get('preview')
            if not all(isinstance(v, str) and len(v) <= 80 and v.isprintable() for v in (program, preview)):
                return self.error(kind, 'Check both source labels.')
            room = self.room
            if room.tally_owner not in (None, self) and room.tally_until > now:
                return self.error(kind, 'Another director is publishing tally.')
            room.tally_owner = self if program or preview else None
            room.tally_until = now + 5
            packet = event('tally', program=program, preview=preview, name=self.user['name'])
            for peer in room.users.values():
                if (peer.studio and not self.allowed.isdisjoint(peer.allowed)
                        and peer.user['expires'] > time.time()):
                    peer.enqueue(packet, source=room.generation)
            return
        if req.get('op') == 'end':
            if self.ifb and type(req.get('call')) is int and req['call'] == self.ifb.id:
                self.ifb.end()
            return
        key = req.get('peer')
        target = self.room.users.get(key) if isinstance(key, str) else None
        if (req.get('op') != 'start' or type(req.get('requestId')) is not int
                or not self.can_priority or self.ifb or self.talk or self.call or self.bridge or self.feed or self.outgoing
                or not target or target is self or target.ifb or target.call or target.final
                or target.bridge or target.feed or not target.accept_ifb
                or self.allowed.isdisjoint(target.allowed) or target.user['expires'] <= time.time()):
            return self.error(kind, 'IFB unavailable. Check priority rights and the receiving station.')
        Foldback(self, target, req['requestId'])

    def hears_program(self, sender):
        return (sender.feed and sender.feed['channel'] in sender.allowed
                and sender.feed['channel'] in self.allowed
                and (sender.user['id'], sender.feed['channel'], sender.feed['label']) in self.programs)

    def studio_route(self, req, talk, priority):
        feed, programs = req.get('feed'), req.get('programs', [])
        bridge, accept = req.get('bridge') is True, req.get('acceptIfb') is True
        if 'monitor' in req and (feed or programs or accept or bridge):
            return False
        if self.call and (feed or bridge or (self.in_private() and (programs or accept))):
            return False
        if feed is not None:
            if not (isinstance(feed, dict) and self.can_priority and not priority and not accept
                    and isinstance(feed.get('label'), str) and feed['label'].strip()
                    and len(feed['label']) <= 40 and feed['label'].isprintable()
                    and isinstance(feed.get('channel'), str) and feed['channel'] in self.allowed
                    and (not talk or talk == [feed['channel']])):
                return False
            feed = dict(label=feed['label'].strip(), channel=feed['channel'])
        if not isinstance(programs, list) or len(programs) > 32 or (bridge and accept):
            return False
        for item in programs:
            if not (isinstance(item, list) and len(item) == 3
                    and all(isinstance(v, str) and 0 < len(v) <= 80 for v in item)
                    and item[1] in self.allowed and item[0] != self.user['id']):
                return False
        if self.ifb and self.ifb.sender is self and talk:
            return False
        changed = self.feed != feed
        self.feed, self.bridge, self.accept_ifb = feed, bridge, accept
        self.programs = frozenset(map(tuple, programs))
        if changed:
            for peer in self.room.users.values():
                peer.purge()
        if self.ifb and not self.ifb.valid():
            self.ifb.end()
        self.purge()
        return True

    def text(self, req):
        kind = req.get('type')
        if not self.room:
            return self.join(req)
        with _lock:
            if self.final:
                return
            if kind=='notice64' and self.extended:
                self.room.submit(self,req)
                return
            if kind in ('tally', 'ifb'):
                return self.studio_control(req)
            if kind == 'quickWhisper':
                return self.quick_control(req)
            if kind in ('beacon', 'roll', 'confirmSignal', 'probe'):
                return self.control(req)
            if kind in DIRECT or kind == 'whisper':
                if not self.direct:
                    self.error(kind, 'Update the crew panel to use direct communications.')
                elif kind == 'whisper':
                    self.whisper(req)
                elif kind != 'directory' and not (isinstance(req.get('peer'), str)
                                                  and 0 < len(req['peer']) <= 80
                                                  and req['peer'] != self.user['id']):
                    self.error(kind, 'Choose another crew member.')
                else:
                    self.room.submit(self, req)
                return
            if kind in ('message', 'chat'):
                channel = req.get('channel', self.channel if kind == 'message' else None)
                if (not isinstance(channel, str) or channel not in self.allowed
                        or kind == 'message' and channel != self.channel):
                    self.error(kind, 'Select an assigned chat channel.')
                    return
                req['channel'] = channel
                self.room.submit(self, req)
                return
            if kind != 'route':
                raise ProtocolError(1008)
            listen, talk = req.get('listen'), req.get('talk')
            ack = {'requestId': req['requestId']} if type(req.get('requestId')) is int else {}
            if self.outgoing and talk:
                return self.error('route', 'Release Whisper before talking to channels.', **ack)
            if 'monitor' in req:
                # A late monitor command must never turn crew voice back on.
                if (not isinstance(self.call,Whisper) or not self.call.active or type(req['monitor']) is not int
                        or self.call.id != req['monitor'] or talk != []):
                    self.error('route', 'That Whisper monitor is unavailable.', **ack)
                    return
            if self.in_private() and (listen or talk):
                if 'monitor' not in req:
                    self.error('route', 'End Whisper mode before rejoining channel voice.', **ack)
                    return
            priority = req.get('priority') is True
            if priority and (not self.can_priority or not talk):
                self.error('route', 'Priority talk requires permission and a destination.', **ack)
                if self.talk:
                    self.talk = []
                    self.priority = False
                    self.room.roster()
                return
            if not all(isinstance(bus, list) and len(bus) <= len(self.allowed)
                       and all(isinstance(c, str) and c in self.allowed for c in bus)
                       and len(set(bus)) == len(bus) for bus in (listen, talk)):
                # Never continue sending on an old bus after a failed switch.
                self.error('route', 'Choose only assigned crew channels.', **ack)
                if self.talk:
                    self.talk = []
                    self.priority = False
                    self.room.roster()
                return
            if self.studio and not self.studio_route(req, talk, priority):
                self.error('route', 'Check program selection, IFB permissions and feed routing.', **ack)
                self.leave_buses()
                return
            previous = self.listen
            self.accept_quick = (self.quick and req.get('quickWhisper') is True
                                 and not (self.feed or self.bridge or self.in_private()))
            if not self.accept_quick:
                self.stop_quick()
            self.listen, self.talk = listen, talk
            self.priority = priority
            if priority:
                ack['priority'] = True
            if not set(previous).issubset(listen):
                self.purge()
            self.enqueue(event('routed', listen=listen, talk=talk, **ack))
            self.room.roster()

    def check(self):
        try:
            result = self.api('check')
            with _lock:
                if result and result['version'] > self.version:
                    # A second process may have updated this database.
                    self.close(1012, 'Refresh crew assignments.')
        finally:
            self.checking = False

    def process(self, op, data):
        now = time.monotonic()
        self.tokens = min(100, self.tokens + (now - self.last_request)*80) - (5 if op == 1 else 1)
        self.last_request = now
        if self.tokens < 0:
            raise ProtocolError(1008)
        if op == 1:
            req = json.loads(data.decode())
            if not isinstance(req, dict):
                raise ProtocolError(1007)
            self.text(req)
            return
        with _lock:
            if op == 2:
                compressed = self.opus and 5 <= len(data) <= 504
                if not self.user or not compressed and len(data) not in (640, 644):
                    raise ProtocolError(1008)
                if len(data) == 644 or compressed and any(data[:4]):
                    # A tagged packet is private or discarded, even if it
                    # arrives after hangup, channel rejoin or a new call.
                    if self.outgoing:
                        link = self.outgoing
                        if (link.id == int.from_bytes(data[:4], 'little')
                                and QuickWhisper.allowed(self, link.target) and (not compressed or link.target.opus)):
                            link.target.enqueue(frame(2, struct.pack('<I', link.stream) + data[4:]), now, link)
                        return
                    if self.ifb:
                        link = self.ifb
                        if link.sender is self and link.id == int.from_bytes(data[:4], 'little'):
                            if link.valid() and (not compressed or link.target.opus):
                                link.target.enqueue(frame(2, struct.pack('<I', link.stream) + data[4:]), now, link)
                        return
                    call = self.call
                    if isinstance(call,Huddle):
                        if call.id == int.from_bytes(data[:4],'little'):
                            call.audio(self,data[4:],now,compressed)
                        return
                    if (call and call.active and call.id == int.from_bytes(data[:4], 'little')
                            and not self.final):
                        other = call.other(self)
                        if (not other.final and other.call is call and (not compressed or other.opus)
                                and min(self.user['expires'], other.user['expires']) > time.time()
                                and not self.allowed.isdisjoint(other.allowed)):
                            other.enqueue(frame(2, self.header + data[4:]), now, call)
                    return
                if self.in_private() or self.outgoing:
                    return
                if self.talk and not self.final:
                    packet = frame(2, self.header + (data[4:] if compressed else data))
                    if self.feed:
                        for peer in self.room.users.values():
                            if (peer is not self and (not compressed or peer.opus)
                                    and peer.hears_program(self)
                                    and min(self.user['expires'], peer.user['expires']) > time.time()):
                                peer.enqueue(packet, now, self)
                        return
                    destinations = frozenset(self.talk)
                    source = self, destinations
                    for peer in self.room.users.values():
                        if (peer is not self and (not compressed or peer.opus)
                                and not destinations.isdisjoint(peer.listen)):
                            peer.enqueue(packet, now, source)
            elif op == 9:
                self.enqueue(frame(10, data))
            elif op == 10:
                self.pong = now
            elif op == 8:
                code = int.from_bytes(data[:2], 'big') if data else 1000
                if len(data) == 1 or not (1000 <= code <= 1014 and code not in (1004, 1005, 1006)
                                          or 3000 <= code <= 4999):
                    raise ProtocolError(1002)
                data[2:].decode()
                self.close(code)

    def run(self, conn, wake):
        reader = Reader()
        while not self.final:
            now = time.monotonic()
            if not self.user and now - self.started > 8:
                raise ProtocolError(4003)
            if self.user and now >= self.check_at and not self.checking:
                self.checking = True
                self.check_at = now + 3
                threading.Thread(target=self.check, daemon=True).start()
            with _lock:
                if self.call:
                    self.call.expired()
                if self.ifb and not self.ifb.valid():
                    self.ifb.end()
                if self.user and self.user['expires'] <= time.time():
                    self.close(4003, 'Access expired.')
                    break
                if now - self.last_ping >= 10:
                    if self.pong < self.last_ping:
                        self.close(1001)
                        break
                    # Browsers answer protocol pings below JavaScript. The
                    # companion pulse lets the UI notice a lost network too.
                    self.enqueue(frame(9, b'') + event('pulse'))
                    self.last_ping = now
            pending = isinstance(conn, ssl.SSLSocket) and conn.pending()
            readable = select.select([conn, wake], [], [], 0 if pending else .5)[0]
            if wake in readable:
                wake.recv(4096)
            # Batch frames into one TLS write, alternating with reads even
            # under continuous fan-in so a listener can always talk back.
            with _lock:
                queued, self.queue = self.queue, deque()
                self.queued_bytes = 0
            if queued:
                cutoff = time.monotonic() - .25
                if any(stamp is not None and stamp < cutoff for _, stamp, _ in queued):
                    with _lock:
                        count = sum(stamp is not None and stamp < cutoff for _, stamp, _ in queued)
                        self.audio_drops += count
                        if self.recorder and self.user:
                            self.recorder.note(self.user,'Communications','Stale voice frames discarded',self.scope[1][:10],15)
                        drop(self.path, count)
                batch = b''.join(packet for packet, stamp, _ in queued if stamp is None or stamp >= cutoff)
                if batch and not self.final:
                    conn.sendall(batch)
                    if self.console:
                        self.audio_sent += sum(stamp is not None and stamp >= cutoff for _, stamp, _ in queued)
                    self.meter(0, len(batch))
            if pending or conn in readable:
                data = conn.recv(MAX_MESSAGE)
                if not data:
                    return
                self.meter(len(data), 0)
                for op, payload in reader.feed(data):
                    if self.final:
                        break
                    self.process(op, payload)


def handle(handler):
    """Upgrade /channels. Only this connection's owner ever reads/writes its TLS socket."""
    headers = handler.headers
    conn = handler.connection
    origin = headers.get('Origin', '')
    local = re.fullmatch(r'http://127\.0\.0\.1:[0-9]{1,5}', origin)
    expected = ('https://' if isinstance(conn, ssl.SSLSocket) else 'http://') + headers.get('Host', '')
    gateways=getattr(getattr(getattr(handler.server,'monitor',None),'recorder',None),'gateways',[])
    if not local and origin != expected and origin not in gateways:
        return handler.output(403)
    key = headers.get('Sec-WebSocket-Key', '')
    if (handler.request_version != 'HTTP/1.1' or headers.get('Upgrade', '').lower() != 'websocket'
            or 'upgrade' not in [s.strip() for s in headers.get('Connection', '').lower().split(',')]
            or headers.get('Sec-WebSocket-Version') != '13' or not re.fullmatch('[A-Za-z0-9+/]{22}==', key)
            or headers.get('Transfer-Encoding') or headers.get('Content-Length', '0') != '0'):
        return handler.output(400)
    if not _slots.acquire(blocking=False):
        return handler.output(503)
    try:
        handler.protocol_version = 'HTTP/1.1'
        handler.send_response(101)
        handler.send_header('Upgrade', 'websocket')
        handler.send_header('Connection', 'Upgrade')
        token = (key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()
        handler.send_header('Sec-WebSocket-Accept', base64.b64encode(hashlib.sha1(token).digest()).decode())
        handler.end_headers()
        handler.close_connection = True
        conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        conn.settimeout(2)
        read, write = socket.socketpair()
        with read, write:
            write.setblocking(False)
            peer = Peer(handler, write)
            try:
                try:
                    peer.run(conn, read)
                except (ValueError, RecursionError, ProtocolError) as exc:
                    with _lock:
                        peer.close(exc.args[0] if isinstance(exc, ProtocolError) else 1007)
                if peer.final:
                    conn.sendall(peer.final)
            finally:
                with _lock:
                    peer.leave()
                    peer.final = True
                    if peer.room:
                        peer.room.connections -= 1
                        if not peer.room.connections and not peer.room.sending:
                            del _rooms[peer.scope]
    except OSError:
        pass
    finally:
        _slots.release()
