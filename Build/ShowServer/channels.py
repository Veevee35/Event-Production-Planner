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
        self.id = next(_calls) % 0x7fffffff or 0x7fffffff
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


class Foldback:
    """A momentary one-way interrupt. No return capture or normal voice bus."""
    def __init__(self, sender, target, request):
        self.sender, self.target = sender, target
        self.id = 0x80000000 | (next(_calls) & 0x7fffffff)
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
            group = (visible or peer, peer.studio)
            if group not in packets:
                members = [dict(id=i, name=p.user['name'], stream=p.stream, direct=p.direct,
                                opus=p.opus, priority=p.priority and not visible.isdisjoint(p.talk),
                                listen=[c for c in p.listen if c in visible],
                                talk=[c for c in p.talk if c in visible])
                           for i, p in self.users.items()
                           if p is peer or not visible.isdisjoint(p.allowed)]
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


def configure(path, show, version, channels, assignments, priority_ids=()):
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
            peer.version = version
            peer.allowed = allowed
            peer.channels = [c for c in channels if c in allowed]
            peer.listen = [c for c in peer.listen if c in allowed]
            peer.talk = [c for c in peer.talk if c in allowed]
            peer.can_priority = peer.user['role'] in ('admin', 'planner') or identity in priority_ids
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
            if peer.call and peer.allowed.isdisjoint(peer.call.other(peer).allowed):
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
        self.direct = False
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
            if isinstance(source, Whisper):
                return self.call is source and source.active
            if isinstance(source, Foldback):
                return self.ifb is source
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
        self.enqueue(event('catalog', channels=self.channels, version=self.version,
                           channel=self.channel, listen=self.listen, talk=self.talk,
                           canPriority=self.can_priority, **extra))

    def leave(self):
        if self.user and self.room.users.get(self.user['id']) is self:
            del self.room.users[self.user['id']]
            if self.ifb:
                self.ifb.end()
            if self.room.tally_owner is self:
                self.room.tally_owner = None
            if self.call:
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
                if mode in DIRECT and status in (403, 404, 409, 422, 429):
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
        self.console = req.get('console') is True
        self.studio = self.console and req.get('studio') is True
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
            history = event('ready', direct=True, opus=self.opus, canPriority=self.can_priority,
                            **({'console': True} if self.console else {}),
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
                  'direct': ('peer', 'id', 'text')}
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
        if self.talk or self.listen or self.programs or self.accept_ifb:
            self.programs = frozenset()
            self.accept_ifb = False
            self.talk = []
            self.listen = []
            self.purge()
            self.room.roster()

    def whisper(self, req):
        op, call = req.get('op'), self.call
        context = {'op': op} if op in ('invite', 'accept', 'decline', 'end') else {}
        if type(req.get('call')) is int:
            context['call'] = req['call']
        if call and call.expired():
            return
        if op == 'invite':
            if call or self.ifb or self.feed or self.bridge:
                self.error('whisper', 'Leave the existing call or audio feed first.', **context)
                return
            identity = req.get('peer')
            target = self.room.users.get(identity) if isinstance(identity, str) else None
            if (not target or target is self or target.final or not target.direct
                    or target.feed or target.bridge or target.ifb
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
                or not self.can_priority or self.ifb or self.talk or self.call or self.bridge or self.feed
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
        if self.call and (feed or bridge or ((self.call.active or self.call.caller is self) and (programs or accept))):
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
            if kind in ('tally', 'ifb'):
                return self.studio_control(req)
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
            if 'monitor' in req:
                # A late monitor command must never turn crew voice back on.
                if (not self.call or not self.call.active or type(req['monitor']) is not int
                        or self.call.id != req['monitor'] or talk != []):
                    self.error('route', 'That Whisper monitor is unavailable.', **ack)
                    return
            if self.call and (self.call.active or self.call.caller is self) and (listen or talk):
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
                    if self.ifb:
                        link = self.ifb
                        if link.sender is self and link.id == int.from_bytes(data[:4], 'little'):
                            if link.valid() and (not compressed or link.target.opus):
                                link.target.enqueue(frame(2, struct.pack('<I', link.stream) + data[4:]), now, link)
                        return
                    call = self.call
                    if (call and call.active and call.id == int.from_bytes(data[:4], 'little')
                            and not self.final):
                        other = call.other(self)
                        if (not other.final and other.call is call and (not compressed or other.opus)
                                and min(self.user['expires'], other.user['expires']) > time.time()
                                and not self.allowed.isdisjoint(other.allowed)):
                            other.enqueue(frame(2, self.header + data[4:]), now, call)
                    return
                if self.call and (self.call.active or self.call.caller is self):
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
    if not local and origin != expected:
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
