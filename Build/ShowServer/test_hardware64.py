"""Exercise only an isolated test database, never attached equipment."""
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase
from unittest.mock import patch
import server
from test_server import studio


class Devices(TestCase):
    def setUp(self):
        tmp=TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path=Path(tmp.name)/'devices.db'
        self.key=server.init(self.path,'Caller')
        server.request(self.path,self.key,dict(action='seed',tag='0',db=studio()))
        self.sid='operator-slot-one'
        self.status={'pgm':1,'pvw':2,'connected':True,'writable':True}

    def send(self,task='view',slot='Bridge',key=None,**values):
        data=dict(action='live',show='set',op='hardware',slot=slot,sid=self.sid,task=task,status=self.status)
        return server.request(self.path,key or self.key,dict(data,**values))

    def test_lease_access_and_revocation(self):
        other=server.request(self.path,self.key,dict(action='grant',days=1,role='planner',name='Operator',show='set'))
        guest=server.request(self.path,self.key,dict(action='grant',days=1,role='technician',name='Guest',show='set'))
        self.send('pulse')
        with self.assertRaises(server.Problem):
            self.send('pulse',key=other['key'])
        with self.assertRaises(server.Problem):
            self.send(key=guest['key'])
        with self.assertRaises(server.Problem):
            self.send('pulse',show='missing')
        self.send('leave')
        self.assertEqual(self.send('pulse',key=other['key'])['slots']['Bridge']['name'],'Operator')

    def test_tally_and_one_shot_fences(self):
        press=dict(button='Cut',pgm=1,pvw=2,nonce='same')
        self.send('pulse',status=dict(self.status,writable=False))
        with self.assertRaises(server.Problem):
            self.send('send',**press)
        self.send('pulse')
        with self.assertRaises(server.Problem):
            self.send('send',**dict(press,pgm=3))
        self.assertTrue(self.send('send',**press)['queued'])
        self.assertEqual(self.send('pulse')['action']['button'],'Cut')
        self.send('send',**press)
        self.assertNotIn('action',self.send('pulse'))

    def test_expired_whole_and_individual_transport(self):
        with patch('hardware64.time.monotonic',return_value=100):
            self.send('pulse')
            self.send('send',button='Cut',pgm=1,pvw=2,nonce='sample')
        with patch('hardware64.time.monotonic',return_value=102):
            self.assertNotIn('action',self.send('pulse'))
        with patch('hardware64.time.monotonic',return_value=105):
            self.assertFalse(self.send()['slots'])

    def test_companion_guard_and_media_digest(self):
        self.send('pulse','Bridge')
        self.send('pulse','Surface')
        with self.assertRaises(server.Problem):
            self.send('send','Surface',button='Go',version=0,nonce='x')
        with self.assertRaises(server.Problem):
            self.send('send','Surface',bridge=self.sid,button='Go',version=99,nonce='x')
        self.send('send','Surface',bridge=self.sid,button='Go',version=0,nonce='y')
        self.assertEqual(self.send('pulse','Surface')['action']['button'],'Go')
        self.send('pulse','A',status=dict(position=3,duration=40,digest='a'*64))
        with self.assertRaises(server.Problem):
            self.send('send','A',button='Play',digest='b'*64,nonce='m')
        with self.assertRaises(server.Problem):
            self.send('send','A',button='Seek',position=55,digest='a'*64,nonce='z')
        self.send('send','A',button='Seek',position=4,digest='a'*64,nonce='f')
        self.assertEqual(self.send('pulse','A',status=dict(position=3,duration=40,digest='a'*64))['action']['position'],4)

    def test_takeover_discards_queued_go_and_switch(self):
        other=server.request(self.path,self.key,dict(action='grant',days=1,role='planner',name='Other',show='set'))
        def cmd(key, op, **args):
            return server.request(self.path,key,dict(action='live',op=op,show='set',**args))
        for key in [self.key,other['key']]:
            cmd(key,'station',department='Director')
        cmd(self.key,'caller64',mode='pair',backup=other['id'],version=0,nonce='pair')
        self.send('pulse','Surface')
        self.send('pulse','Bridge')
        self.send('send','Surface',bridge=self.sid,button='Go',version=1,nonce='go')
        self.send('send','Bridge',button='Cut',pgm=1,pvw=2,nonce='cut')
        cmd(other['key'],'caller64',mode='take',version=1,nonce='take')
        self.assertNotIn('Surface',self.send()['slots'])
        self.assertNotIn('action',self.send('pulse','Bridge'))
        self.assertNotIn('action',self.send('pulse','Surface',key=other['key'],sid='new-caller-64'))
        with self.assertRaises(server.Problem):
            self.send('pulse','Surface')
        with self.assertRaises(server.Problem):
            self.send('send','Bridge',button='Cut',pgm=1,pvw=2,nonce='late')
        with self.assertRaises(server.Problem):
            cmd(self.key,'call',phase='Go',version=2,nonce='stale')

    def test_atomic_pair_queue_and_common_deadline(self):
        clip=dict(digest='a'*64,position=2,duration=90)
        with patch('hardware64.time.monotonic',return_value=100):
            self.send('pulse','A',status=clip)
            self.send('pulse','B',status=dict(clip,digest='b'*64))
            with self.assertRaises(server.Problem):
                self.send('send','A',partner=self.sid,digest=clip['digest'],nonce='x',button='Play')
            self.assertNotIn('action',self.send('pulse','A',status=clip))
            self.send('pulse','B',status=clip)
            self.send('send','A',partner=self.sid,digest=clip['digest'],nonce='y',button='Play')
            a=self.send('pulse','A',status=clip)['action']
        with patch('hardware64.time.monotonic',return_value=100.25):
            b=self.send('pulse','B',status=clip)['action']
        self.assertEqual((a['delay'],b['delay']),(850,600))
