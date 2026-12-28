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
from unittest.mock import patch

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
        self.refreshes = 0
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
        while True:
            op,payload = self.packet()
            if op != 1 or json.loads(payload).get('type') != 'contactsChanged':
                return op,payload
            self.test.assertEqual(json.loads(payload),{'type':'contactsChanged'})
            self.refreshes += 1

    def packet(self):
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

    def route(self, peers, listen=(), talk=()):
        self.send('route', listen=listen, talk=talk, requestId=14)
        self.test.assertEqual(self.expect('routed'), dict(type='routed', listen=list(listen),
                                                        talk=list(talk), requestId=14))
        for p in peers:
            p.members = p.expect('roster')['members']

    def speak(self, payload):
        self.sock.sendall(masked(2, payload))

    def whisper(self, call, payload):
        self.speak(struct.pack('<I', call) + payload)

    def hear(self, sender, payload):
        self.test.assertEqual(self.receive(), (2, struct.pack('<I', sender.stream) + payload))

    def barrier(self):
        # The next reply must be the pong, with no prior echo or duplicate.
        self.sock.sendall(masked(9, b'ping'))
        self.test.assertEqual(self.receive(), (10, b'ping'))

    def updated(self):
        events = {}
        for _ in range(2):
            op, data = self.receive()
            self.test.assertEqual(op, 1)
            item = json.loads(data)
            events[item['type']] = item
        self.members = events['roster']['members']
        return events['catalog']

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

    def connect(self, key=None, channel='Production', show='set', denied=False, direct=False, opus=False, console=False,
                quick=False):
        c = Client(self, 'http://127.0.0.1:9921')
        self.assertEqual(c.status, 101)
        c.send('join', key=key or self.key, channel=channel, show=show, direct=direct, opus=opus, console=console,
               quickWhisper=quick)
        if denied:
            c.closed(4003)
        else:
            c.ready = c.expect('ready')
            c.history = c.ready['messages']
            c.members = c.expect('roster')['members']
            c.stream = c.members[-1]['stream']
            c.identity = c.members[-1]['id']
        return c

    def test_private_lamp_and_line_check(self):
        a = self.connect(console=True)
        tech, lights = self.grant('technician'), self.grant('technician')
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1,'id':'set','show':'Test','venue':'Hall','warehouse':'Shop',
            'events':[],'tasks':[],'units':[],'cables':[],'trips':[]})
        b, c = self.connect(tech['key'], console=True), self.connect(lights['key'], console=True)
        a.expect('roster'); a.expect('roster'); b.expect('roster')
        a.send('beacon',peer=b.identity,name='Spoofed')
        ack=a.expect('signalSent')
        self.assertEqual(ack['people'],[b.identity])
        signal=b.expect('signal')
        self.assertEqual(signal['name'],'Lead')
        c.send('confirmSignal',code=signal['code'])
        c.expect('error')
        b.send('confirmSignal',code=signal['code'])
        self.assertEqual(a.expect('signalReply')['peer'],b.identity)
        b.send('confirmSignal',code=signal['code'])
        b.expect('error')
        c.send('roll');c.expect('error')
        a.send('roll')
        line=a.expect('signalSent')
        self.assertEqual(set(line['people']),{b.identity,c.identity})
        for p in (b,c):
            self.assertEqual(p.expect('signal')['code'],line['code'])
            p.send('confirmSignal',code=line['code'],heard=p is b)
            self.assertEqual(a.expect('signalReply')['heard'],p is b)
        a.send('roll');a.expect('error')
        b.route((a,b,c),listen=['Production'])
        a.route((a,b,c),talk=['Production'])
        a.speak(bytes(640));b.hear(a,bytes(640))
        b.send('probe',seq=42)
        self.assertEqual(b.expect('probe'),dict(type='probe',seq=42,dropped=0,sent=1))

    def test_signals_reject_disjoint_assignments(self):
        operator=self.grant()
        who=self.api('login')['user']['id']
        self.api('intercom',show='set',op='assign',id=who,channels=['Production'],version=0)
        self.api('intercom',show='set',op='assign',id=operator['id'],channels=['Stage'],version=1)
        a=self.connect(console=True)
        b=self.connect(operator['key'],channel='Stage',console=True)
        a.expect('roster')
        a.send('beacon',peer=b.identity);a.expect('error')
        a.send('roll');a.expect('error')
        b.barrier()

    def crew(self, size=3):
        peers = []
        for i in range(size):
            p = self.connect(self.grant()['key'] if i else self.key, direct=True)
            self.assertTrue(p.ready['direct'])
            self.assertTrue(p.members[-1]['direct'])
            for old in peers:
                old.expect('roster')
            peers.append(p)
        return peers

    def invite(self, a, b):
        a.send('whisper', op='invite', peer=b.identity)
        outgoing, incoming = a.expect('whisper'), b.expect('whisper')
        self.assertEqual((outgoing['state'],outgoing['peer']),('outgoing',b.identity))
        self.assertEqual((incoming['state'],incoming['peer']),('incoming',a.identity))
        self.assertEqual(outgoing['call'],incoming['call'])
        self.assertTrue(0 < outgoing['call'] < 2**32)
        return outgoing['call']

    def accept(self, a, b, call):
        b.send('whisper', op='accept', call=call)
        for p in (a,b):
            state = p.expect('whisper')
            self.assertEqual((state['state'],state['call']),('active',call))

    def ended(self, call, reason, *peers):
        for p in peers:
            msg = p.expect('whisper')
            self.assertEqual((msg['state'],msg['call'],msg['reason']), ('ended',call,reason))

    def quick_peers(self, size=3):
        peers = []
        for i in range(size):
            client = self.connect(self.grant()['key'] if i else self.key, direct=True, quick=True)
            self.assertTrue(client.ready['canWhisper'])
            for old in peers:
                old.expect('roster')
            peers.append(client)
            client.send('route', listen=['Production','Audio'], talk=[], quickWhisper=True)
            client.expect('routed')
            for p in peers:
                self.assertTrue(p.expect('roster')['members'][-1]['quickWhisper'])
        return peers

    def quick_link(self, a, b, seq=1, version=0):
        a.send('quickWhisper', op='start', peer=b.identity, version=version, requestId=seq)
        talk, listen = a.expect('quickWhisper'), b.expect('quickWhisper')
        self.assertEqual((talk['mode'],talk['peer'],talk['requestId']), ('talk',b.identity,seq))
        self.assertEqual((listen['mode'],listen['peer'],listen['requestId']), ('listen',a.identity,seq))
        self.assertEqual((talk['call'],talk['stream']), (listen['call'],listen['stream']))
        self.assertNotIn(talk['stream'], (a.stream,b.stream))
        return talk

    def quick_ended(self, link, *peers):
        for p in peers:
            self.assertEqual(p.expect('quickWhisper'), dict(type='quickWhisper', mode='end',
                             call=link['call'], requestId=link['requestId']))

    def test_quick_whisper_concurrent_monitoring_isolation_and_stale_frames(self):
        a,b,c = peers = self.quick_peers()
        c.send('route', listen=['Production'], talk=['Production'], quickWhisper=True)
        c.expect('routed')
        for p in peers:
            p.expect('roster')
        ab = self.quick_link(a,b)
        ba = self.quick_link(b,a)
        x,y,z = [secrets.token_bytes(640) for _ in range(3)]
        a.whisper(ab['call'],x)
        b.whisper(ba['call'],y)
        self.assertEqual(a.receive(), (2,struct.pack('<I',ba['stream'])+y))
        self.assertEqual(b.receive(), (2,struct.pack('<I',ab['stream'])+x))
        c.speak(z)
        for p in (a,b):
            p.hear(c,z)
        a.send('route', listen=[], talk=['Production'], quickWhisper=True)
        self.assertEqual(a.expect('error')['request'],'route')
        a.speak(x)
        c.whisper(ab['call'],z)
        for p in peers:
            p.barrier()
        a.send('quickWhisper', op='end', requestId=1)
        self.quick_ended(ab,a,b)
        ac = self.quick_link(a,c,seq=2)
        a.send('quickWhisper',op='end',requestId=1)
        a.whisper(ab['call'],x)
        a.whisper(ac['call'],y)
        self.assertEqual(c.receive(),(2,struct.pack('<I',ac['stream'])+y))
        b.barrier()
        a.send('quickWhisper', op='end', call=ac['call'])
        self.quick_ended(ac,a,c)
        a.send('route', listen=['Production'], talk=['Production'], quickWhisper=True)
        a.expect('routed')
        for p in peers:
            p.expect('roster')
        a.whisper(ac['call'],x)
        a.speak(z)
        for p in (b,c):
            p.hear(a,z)
            p.barrier()

    def test_quick_whisper_live_revocation_receive_only_and_legacy(self):
        a,b = self.quick_peers(2)
        link = self.quick_link(a,b)
        self.config(op='assign',id=a.identity,channels=None,whisper=False)
        self.quick_ended(link,a,b)
        self.assertFalse(a.updated()['canWhisper'])
        self.assertTrue(b.updated()['canWhisper'])
        self.assertEqual(a.members[0]['listen'], ['Production','Audio'])
        a.whisper(link['call'],bytes(640))
        a.send('quickWhisper',op='start',peer=b.identity,requestId=3,version=1)
        self.assertEqual(a.expect('error')['requestId'],3)
        a.send('whisper',op='invite',peer=b.identity)
        self.assertEqual(a.expect('error')['request'],'whisper')
        b.barrier()
        inverse = self.quick_link(b,a,version=1)
        b.whisper(inverse['call'],bytes(640))
        self.assertEqual(a.receive(),(2,struct.pack('<I',inverse['stream'])+bytes(640)))
        a.send('route',listen=[],talk=[],quickWhisper=False)
        self.quick_ended(inverse,a,b)
        a.expect('routed')
        for p in (a,b):
            p.expect('roster')
        b.send('quickWhisper',op='start',peer=a.identity,requestId=7,version=1)
        self.assertEqual(b.expect('error')['requestId'],7)
        a.barrier()
        old = self.connect(direct=True)
        a.closed(4004)
        b.expect('roster')
        b.expect('roster')
        self.assertNotIn('canWhisper',old.ready)
        old.send('whisper',op='invite',peer=b.identity)
        self.assertEqual(old.expect('error')['request'],'whisper')
        b.barrier()

    def test_whisper_two_way_consent_no_leak_and_no_channel_fallback(self):
        a,b,c = peers = self.crew()
        all_channels = a.ready['channels']
        for p in peers:
            p.route(peers,listen=all_channels,talk=all_channels)
        call = self.invite(a,b)
        for p in peers:
            roster = p.expect('roster')['members']
            self.assertFalse(roster[0]['talk'] or roster[0]['listen'])
            self.assertEqual(roster[1]['talk'],all_channels)
            self.assertNotIn('call',roster[0])
        # Early media, untargeted audio, and media from a third party are
        # discarded. The ringing crew member can continue calling the show.
        x,y = secrets.token_bytes(640),secrets.token_bytes(640)
        a.whisper(call,x)
        a.speak(x)
        a.barrier()
        b.speak(y)
        c.hear(b,y)
        for p in peers:
            p.barrier()
        self.accept(a,b,call)
        for p in peers:
            roster = p.expect('roster')['members']
            self.assertFalse(roster[1]['talk'] or roster[1]['listen'])
        a.speak(x)
        b.speak(y)
        c.whisper(call,y)
        c.speak(y)
        b.whisper(call+1,x)
        for p in peers:
            p.barrier()
        a.whisper(call,x)
        b.whisper(call,y)
        a.hear(b,y)
        b.hear(a,x)
        c.barrier()
        a.send('route',listen=all_channels,talk=all_channels)
        self.assertEqual(a.expect('error')['request'],'route')
        a.send('whisper',op='end',call=call)
        self.ended(call,'Call ended',a,b)
        for p in (a,b):
            p.whisper(call,x)
            p.speak(x)
            p.barrier()
        c.barrier()
        a.route(peers,talk=['Stage'])
        a.whisper(call,x)
        a.speak(y)
        c.hear(a,y)
        c.barrier()

    def test_priority_permission_is_checked_live_by_the_server(self):
        account=self.grant('technician')
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1, 'id':'set', 'show':'Studio', 'venue':'Local', 'warehouse':'UTC',
            'events':[], 'trips':[], 'tasks':[], 'units':[], 'cables':[]})
        lead=self.connect()
        camera=self.connect(account['key'])
        lead.expect('roster')
        self.assertTrue(lead.ready['canPriority'])
        self.assertFalse(camera.ready['canPriority'])
        camera.send('route',listen=[],talk=['Production'],priority=True)
        self.assertEqual(camera.expect('error')['request'],'route')
        lead.barrier()
        self.config(op='assign',id=camera.identity,channels=['Production'],priority=True)
        self.assertTrue(camera.updated()['canPriority'])
        lead.updated()
        camera.send('route',listen=[],talk=['Production'],priority=True)
        self.assertTrue(camera.expect('routed')['priority'])
        for peer in (lead,camera):
            self.assertTrue(peer.expect('roster')['members'][1]['priority'])
        self.config(op='assign',id=camera.identity,channels=None,priority=False)
        self.assertFalse(camera.updated()['canPriority'])
        lead.updated()
        self.assertFalse(lead.members[1]['priority'])
        self.assertEqual(lead.members[1]['talk'],[])
        camera.speak(bytes(640))
        lead.barrier()

    def test_opus_monitor_requires_call_id_and_closed_calls_never_leak(self):
        keys=[self.grant()['key'] for i in range(3)]
        crew=[]
        for key,opus in zip([self.key]+keys,[True,True,True,False]):
            p=self.connect(key,direct=True,opus=opus)
            for old in crew:old.expect('roster')
            crew.append(p)
            self.assertEqual(p.ready['opus'],opus)
        a,b,c,legacy=crew
        self.assertEqual(channels.metrics(self.path)['connected'],4)
        c.route(crew,talk=['Stage','Production'])
        legacy.route(crew,listen=['Stage'])
        call=self.invite(a,b)
        self.accept(a,b,call)
        compressed=bytes.fromhex('f8 ff fe')
        c.whisper(0,compressed)
        for p in crew:p.barrier()
        a.send('route',listen=['Stage'],talk=[],monitor=call+1)
        self.assertEqual(a.expect('error')['request'],'route')
        a.send('route',listen=['Stage'],talk=['Stage'],monitor=call)
        self.assertEqual(a.expect('error')['request'],'route')
        a.send('route',listen=['Stage'],talk=[],monitor=call)
        self.assertEqual(a.expect('routed')['talk'],[])
        for p in crew:
            self.assertNotIn('call',p.expect('roster')['members'][0])
        c.whisper(0,compressed)
        a.hear(c,compressed)
        # The listener cannot talk back on a crew route, even with a
        # forged untagged packet. The private packet goes only to B.
        a.whisper(0,compressed)
        a.whisper(call,compressed)
        b.hear(a,compressed)
        for p in crew:p.barrier()
        a.send('whisper',op='end',call=call)
        self.ended(call,'Call ended',a,b)
        for p in crew:self.assertFalse(p.expect('roster')['members'][0]['listen'])
        a.send('route',listen=['Stage'],talk=[],monitor=call)
        self.assertEqual(a.expect('error')['request'],'route')
        a.route(crew,talk=['Stage'])
        a.whisper(call,compressed)
        for p in crew:p.barrier()
        legacy.whisper(0,compressed)
        legacy.closed(1008)

    def test_whisper_decline_cancel_busy_stale_and_timeout(self):
        a,b,c = peers = self.crew()
        b.route(peers,talk=['Stage'])
        c.route(peers,listen=['Stage'])
        first = self.invite(a,b)
        b.send('whisper',op='invite',peer=a.identity)
        self.assertEqual(b.expect('error')['op'],'invite')
        c.send('whisper',op='invite',peer=b.identity)
        self.assertIn('busy',c.expect('error')['message'])
        for p in (a,c):
            p.send('whisper',op='accept',call=first)
            self.assertEqual(p.expect('error')['request'],'whisper')
        b.send('whisper',op='decline',call=first)
        self.ended(first,'Declined',a,b)
        b.speak(bytes(640))
        c.hear(b,bytes(640))
        second = self.invite(a,b)
        self.assertNotEqual(first,second)
        b.send('whisper',op='accept',call=first)
        self.assertEqual(b.expect('error')['call'],first)
        a.send('whisper',op='end',call=second)
        self.ended(second,'Canceled',a,b)
        b.speak(bytes(640))
        c.hear(b,bytes(640))
        self.assertEqual(channels.RING_SECONDS,30)
        with patch.object(channels,'RING_SECONDS',.2):
            third = self.invite(a,b)
            self.ended(third,'No answer',a,b)
        b.speak(bytes(640))
        c.hear(b,bytes(640))
        c.barrier()

    def test_15_users_seven_private_pairs_and_one_listener_on_all_channels(self):
        crew = self.crew(15)
        listener = crew[-1]
        listener.route(crew, listen=listener.ready['channels'], talk=listener.ready['channels'])
        pairs = []
        for i in range(0,14,2):
            a,b = crew[i:i+2]
            call = self.invite(a,b)
            self.accept(a,b,call)
            pairs.append((a,b,call))
        frames = {p: [secrets.token_bytes(640) for _ in range(25)] for p in crew}
        self.assertEqual(len({call for _,_,call in pairs}),7)
        for index in range(25):
            listener.speak(frames[listener][index])
            for a,b,call in pairs:
                a.whisper(call,frames[a][index])
                b.whisper(call,frames[b][index])
        for a,b,call in pairs:
            for index in range(25):
                a.hear(b,frames[b][index])
                b.hear(a,frames[a][index])
            a.send('direct', peer=b.identity, id='same-id', text=str(call))
            message = a.expect('direct')['message']
            self.assertEqual(b.expect('direct')['message'],message)
            self.assertEqual(message['text'],str(call))
            b.send('whisper',op='end',call=call)
            self.ended(call,'Call ended',a,b)
        for p in crew:
            p.barrier()

    def test_whisper_disconnect_reassignment_and_revoke(self):
        a,b = self.crew(2)
        first = self.invite(a,b)
        self.accept(a,b,first)
        self.config(op='assign',id=b.identity,channels=[])
        self.ended(first,'Channel access changed',a,b)
        a.updated()
        self.assertEqual(b.updated()['channels'],[])
        a.send('whisper',op='invite',peer=b.identity)
        a.expect('error')
        b.barrier()
        self.config(op='assign',id=b.identity,channels=['Audio'])
        a.updated()
        b.updated()
        second = self.invite(a,b)
        self.accept(a,b,second)
        a.whisper(first,bytes(640))
        a.barrier()
        b.barrier()
        b.sock.sendall(masked(8,struct.pack('!H',1000)))
        b.closed(1000)
        self.ended(second,'Disconnected',a)
        a.expect('roster')
        c = self.connect(self.grant()['key'],direct=True)
        a.expect('roster')
        third = self.invite(a,c)
        self.accept(a,c,third)
        self.api('revoke',id=c.identity)
        c.closed(4003)
        self.ended(third,'Disconnected',a)
        a.expect('roster')
        a.barrier()

    def test_direct_private_thread_acknowledgment_and_offline_delivery(self):
        a,b,c = self.crew()
        b.send('chat',channel='Stage')
        b.expect('history')
        text = dict(peer=b.identity, id='message1', text='Private note', user=c.identity, author='Spoof')
        a.send('direct',**text)
        echo,delivery = a.expect('direct'),b.expect('direct')
        self.assertEqual(echo['peer'],b.identity)
        self.assertEqual(delivery['peer'],a.identity)
        message = echo['message']
        self.assertEqual(delivery['message'],message)
        self.assertEqual((message['user'],message['author']),(a.identity,'Lead'))
        a.send('direct',**text)
        self.assertEqual(echo,a.expect('direct'))
        a.send('direct',**dict(text,text='Reuse the same ID'))
        self.assertEqual(a.expect('error')['request'],'direct')
        b.barrier()
        c.barrier()
        c.send('thread',peer=a.identity)
        self.assertEqual(c.expect('thread')['messages'],[])
        b.send('directory')
        people = {p['id']:p for p in b.expect('directory')['contacts']}
        self.assertEqual(people[a.identity]['unread'],1)
        b.send('thread',peer=a.identity)
        self.assertEqual(b.expect('thread')['messages'],[message])
        b.send('read',peer=a.identity,seq=message['seq'])
        b.send('directory')
        people = {p['id']:p for p in b.expect('directory')['contacts']}
        self.assertEqual(people[a.identity]['unread'],0)
        offline = self.grant()
        a.send('direct',peer=offline['id'],id='offline',text='For later')
        sent = a.expect('direct')['message']
        late = self.connect(offline['key'],direct=True)
        for p in (a,b,c):
            p.expect('roster')
        self.assertEqual(late.history,[])
        late.send('thread',peer=a.identity)
        self.assertEqual(late.expect('thread')['messages'],[sent])
        late.send('directory')
        people = {p['id']:p for p in late.expect('directory')['contacts']}
        self.assertEqual(people[a.identity]['unread'],1)

    def test_direct_scope_denials_keep_public_socket_usable(self):
        a,b = self.crew(2)
        self.config(op='assign',id=a.identity,channels=['Production'])
        a.updated()
        b.updated()
        self.config(op='assign',id=b.identity,channels=['Stage'])
        a.updated()
        b.updated()
        a.send('directory')
        self.assertEqual(a.expect('directory')['contacts'],[])
        for kind in ('thread','direct','read','whisper'):
            a.send(kind,op='invite',peer=b.identity,id='deny',text='Private',seq=1)
            self.assertEqual(a.expect('error')['request'],kind)
        b.barrier()
        a.send('message',id='normal',text='Normal crew message')
        self.assertEqual(a.expect('message')['message']['text'],'Normal crew message')
        old = self.connect(self.grant()['key'])
        a.expect('roster')
        b.expect('roster')
        self.assertFalse(old.members[-1]['direct'])
        a.send('whisper',op='invite',peer=old.identity)
        a.expect('error')
        old.send('whisper',op='invite',peer=a.identity)
        old.expect('error')
        a.send('direct',id='later',peer=old.identity,text='Check after upgrading')
        a.expect('direct')
        old.barrier()
        other = self.connect(show='other',direct=True)
        other.send('thread',peer=old.identity)
        self.assertEqual(other.expect('thread')['messages'],[])
        other.send('whisper',op='invite',peer=old.identity)
        other.expect('error')
        old.barrier()

    def test_direct_history_is_rechecked_after_access_changes(self):
        a,b = self.crew(2)
        a.send('direct',peer=b.identity,id='private',text='For the assigned crew member')
        a.expect('direct')
        b.expect('direct')
        entered,release = Event(),Event()
        def delayed_history(path,key,req):
            result = server.channel_api(path,key,req)
            if req['mode']=='thread':
                entered.set()
                if not release.wait(3):
                    raise RuntimeError('A channel reassignment waited for a history read.')
            return result
        self.httpd.channel_api = delayed_history
        b.send('thread',peer=a.identity)
        try:
            self.assertTrue(entered.wait(2))
            self.config(op='assign',id=b.identity,channels=[])
            a.updated()
            b.updated()
        finally:
            release.set()
        self.assertEqual(b.expect('error')['request'],'thread')
        b.send('directory')
        self.assertEqual(b.expect('directory')['contacts'],[])
        b.barrier()

    def test_contacts_refresh_on_offline_access_changes(self):
        a = self.connect(direct=True)
        legacy = self.connect(self.grant()['key'])
        a.expect('roster')
        other = self.connect(show='other',direct=True)
        before = a.refreshes
        field = self.grant('technician')
        a.barrier()
        self.assertEqual(a.refreshes,before+1)
        a.send('directory')
        self.assertNotIn(field['id'],[p['id'] for p in a.expect('directory')['contacts']])
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1, 'id':'set', 'show':'Studio', 'venue':'Local', 'warehouse':'UTC',
            'events':[], 'trips':[], 'tasks':[], 'units':[], 'cables':[]})
        a.send('directory')
        self.assertIn(field['id'],[p['id'] for p in a.expect('directory')['contacts']])
        self.assertEqual(a.refreshes,before+2)
        self.api('withdraw', tag='1', show='set')
        a.send('directory')
        self.assertNotIn(field['id'],[p['id'] for p in a.expect('directory')['contacts']])
        self.assertEqual(a.refreshes,before+3)
        other.barrier()
        self.assertEqual(other.refreshes,0)
        offline = self.grant()
        a.send('directory')
        self.assertIn(offline['id'],[p['id'] for p in a.expect('directory')['contacts']])
        self.assertEqual(a.refreshes,before+4)
        self.api('revoke',id=offline['id'])
        a.send('directory')
        self.assertNotIn(offline['id'],[p['id'] for p in a.expect('directory')['contacts']])
        self.assertEqual(a.refreshes,before+5)
        other.barrier()
        self.assertEqual(other.refreshes,2)
        legacy.barrier()
        self.assertEqual(legacy.refreshes,0)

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
        a.route([a,b], talk=['Production'])
        b.route([a,b], listen=['Production'])
        b.send('message',id='slow',text='Check')
        try:
            self.assertTrue(entered.wait(2))
            a.speak(bytes(640))
            b.hear(a, bytes(640))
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
        other = [self.connect(show='other'), self.connect(self.grant()['key'], channel='Stage')]
        a.expect('roster')
        b.expect('roster')
        message = dict(id='one', text='Ready ðŸŽ™', author='Spoof', user='not me')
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
        for c in other:
            c.barrier()
        self.assertEqual([saved, second], self.connect().history)
        self.assertEqual(self.api('poll')['tag'], '1')

    def test_full_duplex_multichannel_deduplication_and_independent_chat(self):
        a, b = self.connect(), self.connect(self.grant()['key'])
        a.expect('roster')
        c = self.connect(self.grant()['key'])
        a.expect('roster')
        b.expect('roster')
        peers = [a,b,c]
        both = ['Audio', 'Stage']
        a.route(peers, listen=both, talk=both)
        b.route(peers, listen=both, talk=['Audio'])
        c.route(peers, listen=['Lighting'], talk=['Stage'])
        # Listening to two channels delivers one copy from a dual-bus sender.
        # All three users may send at the same time, including a caller who
        # only monitors a different department.
        x, y, z = (secrets.token_bytes(640) for _ in peers)
        a.speak(x)
        b.hear(a, x)
        b.speak(y)
        a.hear(b, y)
        c.speak(z)
        a.hear(c, z)
        b.hear(c, z)
        for peer in peers:
            peer.barrier()
        b.send('chat', channel='Video')
        self.assertEqual(b.expect('history'), dict(type='history', channel='Video', messages=[]))
        b.send('message', channel='Video', id='standby', text='Video private')
        self.assertEqual(b.expect('message')['channel'], 'Video')
        a.speak(y)
        b.hear(a, y)
        b.speak(z)
        a.hear(b, z)
        a.send('chat', channel='Video')
        self.assertEqual(a.expect('history')['messages'][0]['text'], 'Video private')
        a.route(peers, listen=both)
        a.speak(z)
        a.barrier()
        b.barrier()
        b.speak(x)
        a.hear(b, x)
        c.barrier()

    def config(self, **kw):
        current = self.api('intercom', show='set')
        return self.api('intercom', show='set', version=current['version'], **kw)

    def test_live_channel_creation_assignment_and_removal(self):
        account = self.grant()
        a, b = self.connect(channel=None), self.connect(account['key'])
        self.assertEqual(a.ready['channel'], 'Production')
        a.expect('roster')
        custom = 'Director IFB'
        pair = ['Audio', custom]
        self.config(op='add', name=custom)
        for p in (a,b):
            self.assertIn(custom,p.updated()['channels'])
            p.send('chat', channel=custom)
            self.assertEqual(p.expect('history')['channel'], custom)
        self.config(op='assign', id=account['id'], channels=pair)
        a.updated()
        self.assertCountEqual(b.updated()['channels'],pair)
        a.route([a,b],listen=pair, talk=pair+['Stage'])
        b.route([a,b],listen=pair, talk=pair)
        self.assertEqual(b.members[0]['talk'],pair)
        self.assertEqual(a.members[0]['talk'],pair+['Stage'])
        self.connect(account['key'],channel='Stage',denied=True)
        b.send('chat',channel='Stage')
        self.assertEqual(b.expect('error')['request'],'chat')
        b.send('message',channel='Stage',id='bad',text='No')
        self.assertEqual(b.expect('error')['request'],'message')
        b.send('message',channel=custom,id='memo',text='Private')
        self.assertEqual(b.expect('message')['channel'],custom)
        a.expect('message')
        # A new assignment must take effect on an open socket without
        # silently adding a new microphone destination.
        self.config(op='assign',id=account['id'],channels=['Audio','Video'])
        self.assertEqual(a.updated()['channel'], custom)
        change = b.updated()
        self.assertEqual(change['listen'], ['Audio'])
        self.assertEqual(change['talk'], ['Audio'])
        self.assertIn(change['channel'], ['Audio','Video'])
        self.assertEqual(change['messages'], [])
        a.route([a,b],listen=pair,talk=[custom])
        a.speak(bytes(640))
        a.barrier()
        b.barrier()
        b.speak(bytes(640))
        a.hear(b,bytes(640))
        self.config(op='remove',name=custom)
        change = a.updated()
        self.assertEqual(change['talk'],[])
        self.assertNotIn(custom, change['channels'])
        self.assertNotEqual(change['channel'], custom)
        b.updated()
        self.config(op='add',name=custom)
        self.assertEqual(a.updated()['talk'],[])
        self.assertNotIn(custom,b.updated()['channels'])
        a.send('chat',channel=custom)
        self.assertEqual(a.expect('history')['messages'],[])

    def test_rejected_route_fails_closed_and_empty_assignments(self):
        account = self.grant()
        self.config(op='assign',id=account['id'],channels=['Video'])
        a, b = self.connect(), self.connect(account['key'],channel=None)
        a.expect('roster')
        a.route([a,b],listen=['Video'])
        b.route([a,b],talk=['Video'])
        for bad in (['Video','Stage'], ['Video','Video'], [None], 'Video', [['Video']]):
            b.send('route', listen=[], talk=bad, requestId=8)
            error = b.expect('error')
            self.assertEqual((error['request'],error['requestId']), ('route',8))
            if bad == ['Video','Stage']:
                self.assertEqual(a.expect('roster')['members'][1]['talk'],[])
                b.expect('roster')
            b.speak(bytes(640))
            b.barrier()
            a.barrier()
        self.config(op='assign',id=account['id'],channels=[])
        self.assertEqual(a.updated()['talk'], [])
        change=b.updated()
        self.assertEqual(change['channels'],[])
        self.assertIsNone(change['channel'])
        self.assertEqual(len(b.members),1)
        self.assertEqual(len(a.members),1)
        self.config(op='assign',id=account['id'],channels=None)
        a.updated()
        self.assertIn('Audio',b.updated()['channels'])
        self.assertEqual(len(b.members),2)

    def test_two_empty_assignments_have_separate_rosters(self):
        first, second = self.grant(), self.grant()
        for account in (first,second):
            self.config(op='assign',id=account['id'],channels=[])
        a,b = (self.connect(person['key'],channel=None) for person in (first,second))
        self.assertEqual([person['id'] for person in a.expect('roster')['members']], [first['id']])
        self.assertEqual([person['id'] for person in b.members],[second['id']])
        self.assertNotEqual(a.stream,b.stream)

    def test_assignment_during_chat_switch_preserves_unrelated_voice(self):
        account = self.grant()
        a,b = self.connect(account['key']),self.connect()
        a.expect('roster')
        a.route([a,b],listen=['Audio'],talk=['Audio'])
        b.route([a,b],listen=['Audio'],talk=['Audio'])
        entered,release = Event(),Event()

        def delay(path,key,req):
            if req['mode']=='join' and req['channel']=='Lighting':
                entered.set()
                if not release.wait(3):
                    raise RuntimeError('Live channel refresh blocked on a history read.')
            return server.channel_api(path,key,req)

        self.httpd.channel_api = delay
        a.send('chat',channel='Lighting')
        try:
            self.assertTrue(entered.wait(2))
            self.config(op='assign',id=account['id'],channels=['Audio'])
            self.assertEqual(b.updated()['channel'],'Production')
            a.expect('roster')
            a.speak(bytes(640))
            b.hear(a,bytes(640))
            b.speak(bytes(640))
            a.hear(b,bytes(640))
        finally:
            release.set()
        change = a.expect('catalog')
        self.assertEqual(change['channel'],'Audio')
        self.assertEqual(change['channels'],['Audio'])
        self.assertEqual(change['talk'],['Audio'])
        self.assertEqual(change['listen'],['Audio'])
        self.assertEqual(change['messages'],[])
        a.barrier()

    def test_15_simultaneous_joins_and_bidirectional_fanout(self):
        keys = [self.key] + [self.grant()['key'] for _ in range(14)]
        with ThreadPoolExecutor(max_workers=15) as group:
            peers = list(group.map(self.connect, keys))
        self.assertEqual(len({p.stream for p in peers}), 15)
        for peer in peers:
            while len(peer.members) < 15:
                peer.members = peer.expect('roster')['members']
        for peer in peers:
            peer.route(peers, listen=['Production','Stage'], talk=['Production','Stage'])
        for peer in peers:
            self.assertEqual(sum(bool(user['talk']) for user in peer.members),15)
        frames = {p.stream:[secrets.token_bytes(640) for _ in range(8)] for p in peers}
        for p in peers:
            p.sock.sendall(b''.join(masked(2, data) for data in frames[p.stream]))
        for listener in peers:
            heard = {s:[] for s in frames if s != listener.stream}
            for _ in range(8*14):
                op, packet = listener.receive()
                self.assertEqual(op, 2)
                stream = int.from_bytes(packet[:4],'little')
                heard[stream].append(packet[4:])
            for stream, packets in heard.items():
                self.assertEqual(packets,frames[stream])
            listener.barrier()


if __name__ == '__main__':
    unittest.main(verbosity=2)
