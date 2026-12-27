"""Booking-scoped crew channels over browser WebSockets, with no media storage.

Join using JSON {type:"join",key,show,channel}. The server returns ready with
message history, then roster with members and the current speaker account ID.
{type:"message",id,text} gets a persisted message echo (including seq).
{type:"listen",on:bool} opts into audio. Request the floor with "talk" in
the same format. Wait for roster.speaker to match your ID before sending
20 ms binary frames (320 signed little-endian 16 kHz mono PCM samples).
Close 4003 means access denied, 4004 means the channel was opened elsewhere.
"""
import base64
from collections import deque
import hashlib
import json
import re
import select
import socket
import ssl
import struct
import threading
import time


CHANNELS = ('Production', 'Audio', 'Lighting', 'Video', 'Stage', 'Warehouse')
MAX_MESSAGE = 16384
_slots = threading.BoundedSemaphore(96)
_lock = threading.Lock()
_rooms = {}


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
            payload = bytes(b ^ mask[j % 4] for j, b in enumerate(buf[i+4:end]))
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


class Room:
    def __init__(self):
        # Order history reads and message commits without ever holding the
        # relay lock over SQLite, TLS or blocking socket operations.
        self.order = threading.Lock()
        self.outbox = deque()
        self.sending = False
        self.users = {}
        self.connections = 0
        self.generation = 0
        self.speaker = None
        self.last_frame = 0

    def roster(self):
        packet = event('roster', speaker=self.speaker and self.speaker.user['id'],
                       members=[dict(id=i, name=p.user['name'], listening=p.listening)
                                for i, p in self.users.items()])
        for peer in self.users.values():
            peer.enqueue(packet)

    def expire_floor(self, now):
        if self.speaker and now - self.last_frame > 2:
            self.speaker = None
            self.roster()

    def submit(self, peer, req):
        # Never hold up this listener's socket while a database writer is
        # saving a booking, a photo or another message. Bound outstanding
        # work and keep at most one short-lived sender per busy room.
        with _lock:
            if len(self.outbox) >= 64:
                peer.enqueue(event('error', request='message', message='Channel busy. Please send again.'))
                return
            self.outbox.append((peer,req))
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
                peer, req = self.outbox.popleft()
            with self.order:
                result = peer.api('send', id=req.get('id'), text=req.get('text'))
                if result:
                    packet = event('message', message=result['message'])
                    with _lock:
                        recipients = [peer] if result.get('duplicate') else self.users.values()
                        for target in recipients:
                            target.enqueue(packet)


def invalidate(path, *, account=None, show=None, field=False):
    """Stop affected streams immediately after revocation, withdrawal or deletion."""
    path = path.resolve()
    with _lock:
        for (database, booking, _), room in _rooms.items():
            if database != path or show is not None and booking != show:
                continue
            room.generation += 1
            for user_id, peer in list(room.users.items()):
                if account is not None and account != user_id:
                    continue
                if field and peer.user['role'] not in ('technician', 'warehouse'):
                    continue
                peer.close(4003, 'Channel access ended.')


class Peer:
    def __init__(self, handler, wake):
        self.server = handler.server
        self.path = self.server.database.resolve()
        self.wake = wake
        self.queue = deque()
        self.final = self.room = self.user = None
        self.listening = False
        self.tokens = 100
        self.started = self.last_request = self.last_ping = self.pong = time.monotonic()

    def notify(self):
        # A full wake socket already has a pending notification.
        try:
            self.wake.send(b'x')
        except BlockingIOError:
            pass

    def enqueue(self, packet, timestamp=None):
        if self.final:
            return
        if len(self.queue) >= 64:
            # Never build a backlog for a slow listener. Drop late audio.
            # A control overflow reconnects and reloads committed history.
            if timestamp is None:
                # The owner removes this peer after the broadcast iteration.
                self.final = frame(8, struct.pack('!H', 1013))
                self.queue.clear()
                self.notify()
            return
        self.queue.append((packet, timestamp))
        if len(self.queue) == 1:
            self.notify()

    def leave(self):
        if self.user and self.room.users.get(self.user['id']) is self:
            del self.room.users[self.user['id']]
            if self.room.speaker is self:
                self.room.speaker = None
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

    def api(self, mode, **extra):
        if self.final:
            return None
        _, show, channel = self.scope
        try:
            return self.server.channel_api(self.path, self.key, dict(
                action='channels', mode=mode, show=show, channel=channel, **extra))
        except Exception as exc:
            status = getattr(exc, 'status', None)
            with _lock:
                if mode == 'send' and status in (409, 422, 429):
                    self.enqueue(event('error', request='message', message=str(exc)))
                elif status in (401, 403, 404, 409, 422):
                    self.close(4003, 'Check your key, booking and channel access.')
                else:
                    self.close(1011, 'Channel service temporarily unavailable.')
            return None

    def join(self, req):
        self.key, show, channel = req.get('key'), req.get('show'), req.get('channel')
        if not (req.get('type') == 'join' and isinstance(self.key, str)
                and re.fullmatch('[A-Za-z0-9_-]{43}', self.key) and isinstance(show, str)
                and 0 < len(show) <= 2000 and channel in CHANNELS):
            raise ProtocolError(4003)
        self.scope = self.path, show, channel
        with _lock:
            self.room = room = _rooms.setdefault(self.scope, Room())
            room.connections += 1
            generation = room.generation
        with room.order:
            result = self.api('join')
            if not result:
                return
            # Serializing a full history must not stall audio in other rooms.
            history = event('ready', messages=result['messages'])
            with _lock:
                if generation != room.generation:
                    # The revoked account may be unrelated. Retry the join and
                    # check access again without sending stale history.
                    self.close(1012, 'Channel access changed. Reconnecting.')
                    return
                self.user = result['user']
                identity = self.user['id']
                if identity in room.users:
                    room.users[identity].close(4004, 'Channel opened on another device.')
                room.users[identity] = self
                self.check_at = time.monotonic() + 3
                self.enqueue(history)
                room.roster()

    def text(self, req):
        kind = req.get('type')
        if not self.room:
            return self.join(req)
        room = self.room
        if kind == 'message':
            room.submit(self,req)
            return
        on = req.get('on')
        if kind not in ('listen', 'talk') or type(on) is not bool:
            raise ProtocolError(1008)
        with _lock:
            if self.final:
                return
            now = time.monotonic()
            room.expire_floor(now)
            if kind == 'listen':
                self.listening = on
            elif on:
                if self.listening and room.speaker in (None, self):
                    room.speaker, room.last_frame = self, now
                else:
                    self.enqueue(event('error', request='talk',
                                       message='Channel busy.' if self.listening else 'Join voice first.'))
            if not on and room.speaker is self:
                room.speaker = None
            room.roster()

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
                if len(data) != 640 or not self.user:
                    raise ProtocolError(1008)
                self.room.expire_floor(now)
                if self.room.speaker is self:
                    self.room.last_frame = now
                    packet = frame(2, data)
                    for peer in self.room.users.values():
                        if peer is not self and peer.listening:
                            peer.enqueue(packet, now)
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
            if self.user and now >= self.check_at:
                if not self.api('check'):
                    break
                self.check_at = now + 3
            with _lock:
                if self.room:
                    self.room.expire_floor(now)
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
            while True:
                with _lock:
                    if not self.queue:
                        break
                    packet, timestamp = self.queue.popleft()
                if timestamp is None or time.monotonic() - timestamp <= .25:
                    conn.sendall(packet)
            if pending or conn in readable:
                data = conn.recv(MAX_MESSAGE)
                if not data:
                    return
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
