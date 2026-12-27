"""Loopback-only crew intercom tests. For WSS, set PLANNER_TEST_CERT and
PLANNER_TEST_KEY to a disposable self-signed localhost certificate/key pair.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import secrets
import socket
import ssl
import struct
import tempfile
from threading import Event, Thread
import unittest

import channels
import server
from test_server import studio

CERT = os.environ.get('PLANNER_TEST_CERT')


def masked(op, data, final=True):
    mask = secrets.token_bytes(4)
    n = len(data)
    length = bytes([128 | n]) if n < 126 else struct.pack('!BH', 254, n)
    return bytes([128*final | op]) + length + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data))


class Client:
    def __init__(self, test, origin):
        self.test = test
        self.sock = socket.create_connection(('127.0.0.1', test.httpd.server_port), timeout=6)
        if CERT:
            trusted = ssl.create_default_context(cafile=CERT)
            self.sock = trusted.wrap_socket(self.sock, server_hostname='localhost')
        test.addCleanup(self.sock.close)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.file = self.sock.makefile('rb')
        test.addCleanup(self.file.close)
        self.sock.sendall((
            f'GET /channels HTTP/1.1\r\nHost: localhost:{test.httpd.server_port}\r\nOrigin: {origin}\r\n'
            'Connection: keep-alive, Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n'
            'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n').encode())
        self.status = int(self.file.readline().split()[1])
        headers = {}
        while line := self.file.readline().strip():
            name, value = line.split(b':', 1)
            headers[name.lower()] = value.strip()
        if self.status == 101:
            test.assertEqual(headers[b'sec-websocket-accept'], b's3pPLMBiTxaQ9kYGzzhZRbK+xOo=')

    def send(self, kind, **kw):
        self.sock.sendall(masked(1, json.dumps(dict(kw, type=kind)).encode()))

    def receive(self):
        op, n = self.file.read(2)
        self.test.assertTrue(op & 128)
        self.test.assertLess(n, 128)
        if n in (126, 127):
            n = int.from_bytes(self.file.read(2 if n == 126 else 8), 'big')
        return op & 15, self.file.read(n)

    def expect(self, kind):
        op, payload = self.receive()
        self.test.assertEqual(op, 1)
        value = json.loads(payload)
        self.test.assertEqual(value['type'], kind)
        return value

    def closed(self, code):
        op, payload = self.receive()
        if op == 1:
            self.test.assertEqual(json.loads(payload)['type'], 'error')
            op, payload = self.receive()
        self.test.assertEqual((op, int.from_bytes(payload[:2], 'big')), (8, code))


class Channels(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)/'test.db'
        self.key = server.init(self.path, 'Lead')
        self.api('seed', tag='0', db=studio())
        self.httpd = server.ProductionServer(('127.0.0.1', 0), server.Handler)
        if CERT:
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.load_cert_chain(CERT, os.environ['PLANNER_TEST_KEY'])
            self.httpd.socket = tls.wrap_socket(self.httpd.socket, server_side=True,
                                                do_handshake_on_connect=False)
        self.httpd.database = self.path
        self.httpd.daemon_threads = False
        thread = Thread(target=self.httpd.serve_forever, args=(.01,))
        thread.start()
        self.addCleanup(self.httpd.server_close)
        self.addCleanup(thread.join)
        self.addCleanup(self.httpd.shutdown)

    def api(self, action, **kw):
        return server.request(self.path, self.key, dict(kw, action=action))

    def grant(self, role='planner'):
        return self.api('grant', name='Other', role=role, show='set', days=1)

    def connect(self, key=None, channel='Production', show='set', denied=False):
        c = Client(self, 'http://127.0.0.1:9921')
        self.assertEqual(c.status, 101)
        c.send('join', key=key or self.key, channel=channel, show=show)
        if denied:
            c.closed(4003)
        else:
            c.history = c.expect('ready')['messages']
            c.members = c.expect('roster')['members']
        return c

    def test_handshake_framing_and_limits(self):
        self.assertEqual(Client(self, 'https://unrelated.invalid').status, 403)
        scheme = 'https' if CERT else 'http'
        c = Client(self, f'{scheme}://localhost:{self.httpd.server_port}')
        self.assertEqual(c.status, 101)
        request = json.dumps(dict(type='join', key=self.key, channel='Lighting', show='set')).encode()
        c.sock.sendall(masked(1, request[:10], False) + masked(9, b'ping') + masked(0, request[10:]))
        self.assertEqual(c.receive(), (10, b'ping'))
        c.expect('ready')
        c.expect('roster')
        c.sock.sendall(channels.frame(1, b'unmasked'))
        c.closed(1002)
        for data, code in [(masked(1, b'\xff'), 1007), (masked(0, b'bad'), 1002),
                           (masked(1, b'a'*16385), 1009), (masked(2, b'bad'), 1008)]:
            c = self.connect()
            c.sock.sendall(data)
            c.closed(code)

    def test_field_scope_withdrawal_and_revocation(self):
        key = self.grant('technician')['key']
        self.connect(key, denied=True)
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1, 'id':'set', 'show':'Studio', 'venue':'Local', 'warehouse':'UTC',
            'events':[], 'trips':[], 'tasks':[], 'units':[], 'cables':[]})
        self.connect(self.grant('client')['key'], denied=True)
        self.connect(key, show='other', denied=True)
        self.connect(channel='Unknown', denied=True)
        a, b = self.connect(key), self.connect()
        a.expect('roster')
        self.api('withdraw', tag='1', show='set')
        a.closed(4003)
        self.assertEqual(len(b.expect('roster')['members']), 1)
        planner = self.grant()
        c = self.connect(planner['key'])
        b.expect('roster')
        self.api('revoke', id=planner['id'])
        c.closed(4003)
        self.assertEqual(len(b.expect('roster')['members']), 1)

    def test_expiry_and_duplicate_tabs(self):
        grant = self.grant()
        a, b = self.connect(grant['key']), self.connect(grant['key'])
        a.closed(4004)
        self.assertEqual(len(b.members), 1)
        with server.connection(self.path) as db:
            db.execute('UPDATE account SET expires=0 WHERE id=?', (grant['id'],))
        b.closed(4003)  # Neither a client request nor a manual revoke is required.

    def test_audio_continues_during_slow_chat_write(self):
        entered, release = Event(), Event()
        def delay(path, key, req):
            if req['mode']=='send':
                entered.set()
                if not release.wait(3):
                    raise RuntimeError('Voice blocked by chat')
            return server.channel_api(path,key,req)
        self.httpd.channel_api = delay
        a, b = self.connect(), self.connect(self.grant()['key'])
        a.expect('roster')
        for c in (a,b):
            c.send('listen',on=True)
            a.expect('roster')
            b.expect('roster')
        a.send('talk',on=True)
        a.expect('roster')
        b.expect('roster')
        b.send('message',id='slow',text='Check')
        try:
            self.assertTrue(entered.wait(2))
            a.sock.sendall(masked(2,bytes(640)))
            self.assertEqual(b.receive(),(2,bytes(640)))
        finally:
            release.set()
        self.assertEqual(b.expect('message')['message']['id'],'slow')

    def test_bounded_history_and_booking_deletion(self):
        for i in range(105):
            server.channel_api(self.path,self.key,dict(show='set',channel='Production',
                mode='send',id=str(i),text='Stand by'))
        listener = self.connect()
        self.assertEqual([m['id'] for m in listener.history], [str(i) for i in range(5,105)])
        db = studio()
        db['shows'].pop(0)
        self.api('save',tag='1',db=db)
        listener.closed(4003)
        self.connect(denied=True)
        self.api('save',tag='2',db=studio())
        self.assertEqual(self.connect().history,[])

    def test_access_change_during_join_requires_fresh_history(self):
        other = self.grant()
        def changed(path, key, req):
            result = server.channel_api(path, key, req)
            self.api('revoke', id=other['id'])
            return result
        self.httpd.channel_api = changed
        c = Client(self, 'http://127.0.0.1:9921')
        c.send('join', key=self.key, channel='Production', show='set')
        c.closed(1012)
        del self.httpd.channel_api
        self.connect(other['key'], denied=True)
        self.connect()

    def test_text_delivery_reconnect_idempotency_and_scope(self):
        a = self.connect()
        b = self.connect(self.grant()['key'])
        a.expect('roster')
        other = [self.connect(show='other'), self.connect(channel='Stage')]
        message = dict(id='one', text='Ready 🎙', author='Spoof', user='not me')
        a.send('message', **message)
        saved = a.expect('message')['message']
        self.assertEqual(saved['author'], 'Lead')
        self.assertEqual(saved['user'], a.members[0]['id'])
        self.assertEqual(saved, b.expect('message')['message'])
        a.send('message', **message)
        self.assertEqual(saved, a.expect('message')['message'])
        a.send('message', id='one', text='Changed')
        self.assertEqual(a.expect('error')['request'], 'message')
        a.send('message', id='two', text='a'*1001)
        a.expect('error')
        a.send('message', id='two', text='a'*1000)
        second = b.expect('message')['message']
        self.assertGreater(second['seq'], saved['seq'])
        self.assertEqual([saved, second], self.connect().history)
        for c in other:
            c.sock.sendall(masked(9, b'ping'))
            self.assertEqual(c.receive(), (10, b'ping'))
        self.assertEqual(self.api('poll')['tag'], '1')

    def test_audio_membership_arbitration_and_timeout(self):
        a, b = self.connect(), self.connect(self.grant()['key'])
        a.expect('roster')
        spectator = self.connect(self.grant()['key'])
        peers = (a, b, spectator)
        a.expect('roster')
        b.expect('roster')
        a.send('talk', on=True)
        self.assertEqual(a.expect('error')['request'], 'talk')
        for peer in peers:
            self.assertIsNone(peer.expect('roster')['speaker'])
        for peer in (a, b):
            peer.send('listen', on=True)
            for listener in peers:
                listener.expect('roster')
        a.send('talk', on=True)
        for peer in peers:
            self.assertEqual(peer.expect('roster')['speaker'], a.members[0]['id'])
        b.send('talk', on=True)
        b.expect('error')
        for peer in peers:
            self.assertEqual(peer.expect('roster')['speaker'], a.members[0]['id'])
        voice = secrets.token_bytes(640)
        b.sock.sendall(masked(2, bytes(640)))  # No floor, no relay.
        a.sock.sendall(masked(2, voice))
        self.assertEqual(b.receive(), (2, voice))
        for peer in peers:
            self.assertIsNone(peer.expect('roster')['speaker'])  # Silence releases floor.
        b.send('talk', on=True)
        for peer in peers:
            self.assertEqual(peer.expect('roster')['speaker'], b.members[1]['id'])
        b.sock.sendall(masked(8, struct.pack('!H', 1000)))
        b.closed(1000)
        self.assertIsNone(a.expect('roster')['speaker'])

    def test_15_simultaneous_joins_and_broadcast(self):
        keys = [self.key] + [self.grant()['key'] for _ in range(14)]
        with ThreadPoolExecutor(max_workers=15) as group:
            peers = list(group.map(self.connect, keys))
        for peer in peers:
            peer.send('listen', on=True)
        for peer in peers:
            while True:
                members = peer.expect('roster')['members']
                if sum(user['listening'] for user in members) == 15:
                    break
            self.assertEqual(len({user['id'] for user in members}), 15)
        lead = self.api('login')['user']['id']
        peers[0].send('talk', on=True)
        for peer in peers:
            self.assertEqual(peer.expect('roster')['speaker'], lead)
        frames = [secrets.token_bytes(640) for _ in range(8)]
        peers[0].sock.sendall(b''.join(masked(2, data) for data in frames))
        peers[0].send('talk', on=False)
        for listener in peers[1:]:
            for data in frames:
                self.assertEqual(listener.receive(), (2, data))
        for peer in peers:
            self.assertIsNone(peer.expect('roster')['speaker'])


if __name__ == '__main__':
    unittest.main(verbosity=2)
