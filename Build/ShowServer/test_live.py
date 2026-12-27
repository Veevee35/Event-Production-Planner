import unittest
import tempfile
from pathlib import Path
from unittest.mock import patch
import server
from test_server import studio, Cases as _Fixtures
seed_field=_Fixtures.field
del _Fixtures


class LiveTests(unittest.TestCase):
    def setUp(self):
        d=tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.path=Path(d.name)/'practice.db'
        self.key=server.init(self.path,'Operator')
        self.run_as('seed',tag='0',db=studio())
        self.camera=self.run_as('grant',name='Camera',role='technician',days=1,show='set')
        self.other=self.run_as('grant',name='Planner',role='planner',days=1,show='set')
        self.n=0

    def run_as(self,action,key=None,**data):
        return server.request(self.path,key or self.key,dict(data,action=action))

    def send(self,op,key=None,**data):
        self.n+=1
        return self.run_as('live',key,**dict(dict(show='set',nonce=str(self.n),op=op),**data))

    def test_calls_and_access(self):
        key=self.camera['key']
        with self.assertRaises(server.Problem):
            self.send('poll',key)
        seed_field(self)
        self.send('station',key,department='Camera')
        with self.assertRaises(server.Problem):
            self.send('station',key,department='Director')
        with self.assertRaises(server.Problem):
            self.send('poll',key,show='other')
        add=dict(nonce='abc',version=0,cues=[dict(title='Walk on',departments=['Camera','Lighting'])]*2)
        self.send('add',**add)
        self.assertEqual(len(self.send('add',**add)['board']['cues']),2)
        with self.assertRaises(server.Problem):
            self.send('call',key,version=1,phase='Standby')
        standby=self.send('call',version=1,phase='Standby')['board']['current']
        self.assertIn(self.camera['id'],standby['targets'])
        with self.assertRaises(server.Problem):
            self.send('ack',sequence=standby['sequence'])
        self.send('ack',key,sequence=standby['sequence'])
        with self.assertRaises(server.Problem):
            self.send('call',version=2,phase='Go')
        self.send('call',version=3,phase='Hold')
        with self.assertRaises(server.Problem):
            self.send('ack',key,sequence=standby['sequence'])
        self.send('call',version=4,phase='Go')
        self.send('call',version=5,phase='Standby')
        state=self.send('call',version=6,phase='Cancel')
        self.assertEqual([x['phase'] for x in state['board']['history']],['Standby','Go','Hold','Standby'])
        self.assertEqual(state['board']['history'][-1]['answers'][self.camera['id']]['answer'],'Ready')
        self.assertNotIn('board',self.send('poll',key,version=7))
        self.run_as('revoke',id=self.camera['id'])
        with self.assertRaises(server.Problem):
            self.send('poll',key)

    def test_clock_and_incident(self):
        seed_field(self)
        key=self.camera['key']
        self.send('station',key,department='Camera')
        start=self.send('clock',version=0,seconds=90,mode='start')['board']['clock']
        with patch('live.time.time',return_value=start['start']/1000+12):
            t=self.send('clock',version=1,mode='pause')['board']['clock']
        self.assertAlmostEqual(t['elapsed'],12000,delta=1)
        self.send('clock',version=2,mode='resume')
        item=self.send('issue',key,title='No video',item='SDI')['board']['issues'][0]
        change=dict(id=item['id'],assigned=self.camera['id'],status='In progress',rev=1)
        with self.assertRaises(server.Problem):
            self.send('updateIssue',key,**change)
        self.send('updateIssue',**change)
        with self.assertRaises(server.Problem):
            self.send('updateIssue',**change)
        change.update(rev=2,status='Resolved',note='Replaced cable')
        data=self.send('updateIssue',key,**change)
        self.assertEqual(data['board']['issues'][0]['notes'][-1]['note'],'Replaced cable')

    def test_layout_lease_and_isolation(self):
        other=self.other['key']
        a=dict(window='left',project='stage',id='fixture',version=0,pose=[0]*6)
        self.send('claim',**a)
        b=dict(a,window='right',version=1,pose=[50]*6)
        with self.assertRaises(server.Problem):
            self.send('move',other,**b)
        self.send('claim',other,**dict(b,id='screen',version=0))
        self.send('move',**dict(a,version=1,pose=[5]*6))
        response=self.send('layout',other,**dict(b,known={'screen':1}))
        self.assertEqual(len(response['edits']),1)
        self.assertEqual(response['edits'][0]['pose'],[5]*6)
        self.assertFalse(response['locks']['fixture'][2])
        self.assertFalse(self.send('layout',**dict(a,project='elsewhere'))['edits'])
        with self.assertRaises(server.Problem):
            self.send('move',**dict(a,version=2,pose=[float('nan')]*6))
        with patch('live.time.time',return_value=response['now']/1000+18):
            self.send('claim',other,**dict(b,version=2))
            with self.assertRaises(server.Problem):
                self.send('move',**dict(a,version=2))
        self.send('leave',other,**b)
        self.assertFalse(self.send('layout',**a)['locks'])
        seed_field(self)
        with self.assertRaises(server.Problem):
            self.send('layout',self.camera['key'],**a)

    def test_segment_clock_and_one_branch_only(self):
        template=dict(departments=['Camera'],speaker='Jess',seconds=90)
        cues=[dict(template,title=title,path=route) for title,route in [
            ('Film','Main'),('Interview','No film'),('Q&A','No film'),('Closing',''),('Next film','Main')]]
        for invalid in [dict(seconds=-1),dict(fixed='tomorrow'),dict(seconds=86401),dict(path='x'*49)]:
            with self.assertRaises(server.Problem):
                self.send('add',version=0,cues=[dict(cues[0],**invalid)])
        draft=self.send('add',version=0,cues=cues)['board']
        self.send('plan',version=1,id=draft['cues'][1]['id'],seconds=75,path='No film',speaker='Heidi',fixed=2000000000000)
        with self.assertRaises(server.Problem):
            self.send('route',version=2,route='Unknown')
        self.send('route',version=2,route='No film')
        board=self.send('call',version=3,phase='Standby')['board']
        self.assertEqual(board['current']['title'],'Interview')
        self.assertEqual([x['title'] for x in board['cues']],['Q&A','Closing','Next film'])
        with self.assertRaises(server.Problem):
            self.send('call',version=4,phase='Go')
        board=self.send('call',version=4,phase='Go',confirmEarly=True)['board']
        self.assertEqual(board['air']['speaker'],'Heidi')
        self.assertEqual(board['clock']['duration'],75000)
        with patch('live.time.time',return_value=board['clock']['start']/1000+7):
            paused=self.send('call',version=5,phase='Hold')['board']['clock']
        self.assertAlmostEqual(paused['elapsed'],7000,delta=1)
        self.assertIsNone(paused['start'])
        resumed=self.send('call',version=6,phase='Go')['board']
        self.assertEqual(resumed['clock']['elapsed'],paused['elapsed'])
        self.send('route',version=7,route='Main')
        ready=self.send('call',version=8,phase='Standby')['board']
        self.assertEqual(ready['current']['title'],'Q&A')
        self.assertEqual(ready['air']['title'],'Interview')
        cancelled=self.send('call',version=9,phase='Cancel')['board']
        self.assertEqual(cancelled['air']['title'],'Interview')

    def test_script_scope_and_transport(self):
        seed_field(self)
        key=self.camera['key']
        extra=self.run_as('grant',name='Other station',role='technician',days=1,show='set')
        self.send('station',key,department='Camera')
        self.send('station',extra['key'],department='Video')
        args=dict(mode='send',displayVersion=0,message='Wrap early',script='One two three four five six seven',
                  recipients=[self.camera['id']])
        with self.assertRaises(server.Problem):
            self.send('display',key,**args)
        with self.assertRaises(server.Problem):
            self.send('display',**dict(args,recipients=['missing']))
        self.send('display',**args)
        self.assertIsNone(self.send('poll',extra['key'])['display'])
        d=self.send('poll',key,version=0)
        self.assertEqual(d['display']['message'],'Wrap early')
        self.assertNotIn('recipients',d['display'])
        self.assertNotIn('display',self.send('poll',key,displayVersion=1))
        with self.assertRaises(server.Problem):
            self.send('display',**args)
        with self.assertRaises(server.Problem):
            self.send('display',mode='start',displayVersion=1,rate=420)
        sent=self.send('display',mode='start',displayVersion=1,rate=90)
        with patch('live.time.time',return_value=sent['display']['start']/1000+2):
            paused=self.send('display',mode='pause',displayVersion=2)
        self.assertAlmostEqual(paused['display']['word'],3,delta=.01)
        self.assertEqual(paused['display']['start'],0)
        self.send('display',mode='seek',displayVersion=3,word=2)
        self.assertEqual(self.send('poll',key)['display']['word'],2)
        self.send('display',mode='clear',displayVersion=4)
        self.assertIsNone(self.send('poll',key)['display'])
        self.assertNotIn('Wrap early',str(self.send('timeline')))
        self.assertNotIn('One two three',str(self.send('timeline')))

    def test_recording_permissions_and_cleanup(self):
        seed_field(self)
        key=self.camera['key']
        self.send('station',key,department='Camera')
        entries=[dict(kind='Switcher',detail='Program = Camera 2'),dict(kind='Lighting',detail='Main = 12')]
        with self.assertRaises(server.Problem):
            self.send('telemetry',key,entries=entries)
        with self.assertRaises(server.Problem):
            self.send('timeline',key)
        self.send('telemetry',entries=entries)
        self.send('add',version=0,cues=[dict(title='Walk on',departments=['Camera'])])
        standby=self.send('call',version=1,phase='Standby')['board']['current']
        self.send('ack',key,sequence=standby['sequence'],nonce='press1')
        self.send('ack',key,sequence=standby['sequence'],nonce='press1')
        self.send('issue',key,item='Low battery',title='Battery change')
        doc=self.run_as('load')
        doc['db']['shows'][0]['events']=[dict(id='load',title='Check loom',start='2026-12-27T16:15')]
        after=self.run_as('save',tag=doc['tag'],db=doc['db'])
        rows=self.send('timeline')['events']
        self.assertEqual([r['kind'] for r in rows],['Switcher','Lighting','Rundown','Cue','Reply','Incident','Schedule'])
        self.assertEqual(self.send('timeline',after=rows[3]['id'])['events'],rows[4:])
        self.assertEqual(self.send('timeline',show='other')['events'],[])
        doc['db']['shows'].pop(0)
        again=self.run_as('save',tag=after['tag'],db=doc['db'])
        self.run_as('save',tag=again['tag'],db=studio())
        self.assertEqual(self.send('timeline')['events'],[])


if __name__ == '__main__':
    unittest.main()
