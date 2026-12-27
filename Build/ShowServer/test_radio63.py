"""Loopback-only routing exercises for the 6.3 mixer, tally and one-way IFB."""
import unittest
import struct

import test_channels as radio


class StudioSignals(unittest.TestCase):
    setUp = radio.Channels.setUp
    grant = radio.Channels.grant
    api = radio.Channels.api
    config = radio.Channels.config

    def room(self):
        tech = self.grant('technician')
        video = self.grant('technician')
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1,'id':'set','show':'Studio','venue':'Hall','warehouse':'Shop',
            'events':[], 'trips':[], 'tasks':[], 'units':[], 'cables':[]})
        self.crew = []
        for key in (self.key, tech['key'], video['key']):
            p = radio.Client(self, 'http://127.0.0.1:9921')
            p.send('join', key=key, show='set', studio=True, direct=True, console=True, opus=True)
            self.assertTrue(p.expect('ready')['studio'])
            self.crew.append(p)
            self.roster()
            p.stream = p.members[-1]['stream']
            p.identity = p.members[-1]['id']
        return self.crew

    def roster(self):
        for p in self.crew:
            p.members = p.expect('roster')['members']

    def route(self, peer, **kw):
        peer.send('route', **dict(dict(listen=[], talk=[]), **kw))
        peer.expect('routed')
        self.roster()

    def denied(self, socket, kind, **kw):
        socket.send(kind, **kw)
        self.assertEqual(socket.expect('error')['request'], kind)

    def test_program_only_goes_to_explicit_subscriber_and_reauthorizes(self):
        host, talent, crew = self.room()
        feed = dict(channel='Audio', label='House')
        self.denied(talent, 'route', listen=[], talk=['Audio'], feed=feed)
        self.route(crew, listen=['Audio'])
        self.route(host, feed=feed, talk=['Audio'])
        self.assertTrue(crew.members[0]['feed']['live'])
        self.assertEqual(crew.members[0]['talk'], [])
        self.route(talent, programs=[[host.identity,'Audio','House']])
        x = bytes([11])*640
        for block in (x, bytes(4)+b'opus'):
            host.speak(block)
            talent.hear(host, block if len(block)==640 else block[4:])
            crew.barrier()
        self.route(host, feed=dict(channel='Audio', label='Broadcast'), talk=['Audio'])
        host.speak(x)
        host.barrier()
        talent.barrier()
        crew.barrier()
        self.route(host, feed=feed, talk=['Audio'])
        self.config(op='assign', id=talent.identity, channels=['Video'])
        for p in self.crew:
            p.updated()
        self.assertNotIn('feed', talent.members[0])
        self.denied(talent, 'route', listen=[], talk=[], programs=[[host.identity,'Audio','House']])
        host.speak(x)
        host.barrier()
        talent.barrier()
        crew.barrier()

    def test_only_authorized_interrupt_reaches_one_opted_in_recipient(self):
        host, talent, crew = self.room()
        self.route(crew, listen=['Production'])
        start = dict(op='start', peer=talent.identity, requestId=5)
        self.denied(host, 'ifb', **start)
        self.route(talent, listen=['Production'], acceptIfb=True)
        self.denied(crew, 'ifb', **start)
        host.send('ifb', **start)
        on = host.expect('ifb')
        target = talent.expect('ifb')
        self.assertEqual(on['mode'], 'talk')
        self.assertEqual(target['mode'], 'listen')
        self.assertEqual(on['call'], target['call'])
        self.assertNotEqual(host.stream, target['stream'])
        self.denied(crew, 'whisper', op='invite', peer=talent.identity)
        for payload in (b'D'*640, b'opus'):
            host.whisper(on['call'], payload)
            self.assertEqual(talent.receive(),(2,struct.pack('<I',target['stream'])+payload))
            crew.barrier()
        host.send('ifb', op='end', call=on['call'])
        for p in (host, talent):
            self.assertEqual(p.expect('ifb')['mode'], 'end')
        self.route(host, talk=['Production'])
        host.whisper(on['call'], b'X'*640)
        host.whisper(on['call'], b'X')
        host.speak(b'Y'*640)
        for p in (talent,crew):
            p.hear(host,b'Y'*640)
            p.barrier()

    def test_ifb_revocation_and_bridge_exclusion(self):
        host, talent, crew = self.room()
        self.denied(talent, 'route', listen=['Production'], talk=[], acceptIfb=True, bridge=True)
        self.route(talent, listen=['Production'], acceptIfb=True)
        host.send('ifb', op='start', requestId=1, peer=talent.identity)
        call = host.expect('ifb')['call']
        talent.expect('ifb')
        self.config(op='assign', id=talent.identity, channels=[])
        for p in (talent, host):
            self.assertEqual(p.expect('ifb')['mode'], 'end')
        for p in self.crew:
            p.updated()
        host.whisper(call,b'X'*640)
        host.barrier()
        talent.barrier()

    def test_tally_is_manager_only_and_limited_to_shared_assignments(self):
        host, talent, crew = self.room()
        self.config(op='assign', id=crew.identity, channels=['Audio'], priority=True)
        for p in self.crew:
            p.updated()
        self.config(op='assign', id=host.identity, channels=['Video'])
        for p in self.crew:
            p.updated()
        data = dict(program='Camera 3', preview='Camera 4')
        self.denied(talent, 'tally', **data)
        self.denied(crew, 'tally', **data)
        host.send('tally', **data)
        for p in (host, talent):
            self.assertEqual(p.expect('tally'), dict(data, type='tally', name='Lead'))
        crew.barrier()
