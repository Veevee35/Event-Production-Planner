"""Booking isolation and server-side decision checks for the 6.3 caller."""
import tempfile
import unittest
from pathlib import Path
import server
from test_server import Cases as _Fixtures, studio
seed_field = _Fixtures.field
del _Fixtures


class CallerCases(unittest.TestCase):
    def setUp(self):
        area = tempfile.TemporaryDirectory()
        self.addCleanup(area.cleanup)
        self.path = Path(area.name) / 'practice.db'
        self.key = server.init(self.path, 'Caller')
        self.run_as('seed', tag='0', db=studio())
        self.a = self.run_as('grant', name='Playback', role='technician', days=1, show='set')
        self.video = self.a['key']
        seed_field(self)
        self.serial = 0
        self.version = 0

    def run_as(self, action, key=None, **body):
        return server.request(self.path, key or self.key, dict(body, action=action))

    def send(self, op, key=None, **body):
        self.serial += 1
        args = dict(show='set', op=op, version=self.version, nonce=str(self.serial))
        data = self.run_as('live', key, **dict(args, **body))
        if body.get('show', 'set') == 'set':
            self.version = data.get('version', self.version)
        return data.get('board', data)

    def test_armed_go_gate_online_offline_and_override(self):
        self.send('rules', gate='Video', over=30, armed=True)
        self.send('add', cues=[dict(title='Intro', departments=['Video'])])
        standby = self.send('call', phase='Standby')['current']
        with self.assertRaises(server.Problem):
            self.send('call', phase='Go')
        self.send('station', self.video, department='Video')
        with self.assertRaises(server.Problem):
            self.send('ack', self.video, sequence=standby['sequence'])
        with self.assertRaises(server.Problem):
            self.send('call', phase='Go', override=True)
        self.send('call', phase='Go', override=True, reason='Standby confirmed on backup radio')
        hold = self.send('call', phase='Hold')['current']
        with self.assertRaises(server.Problem):
            self.send('call', phase='Go')
        self.send('ack', self.video, sequence=hold['sequence'])
        self.send('call', phase='Go')
        entries = self.send('timeline')['events']
        self.assertEqual([e['kind'] for e in entries].count('Override'), 1)
        self.assertIn('backup radio', next(e['detail'] for e in entries if e['kind']=='Override'))

    def test_source_fallback_is_manual_go_and_remains_overrideable(self):
        cues = [dict(title='Film',path='Main',departments=['Video']),
                dict(title='Q&A',path='No film',departments=['Stage'])]
        self.send('add', cues=cues)
        rules = dict(gate='Video', source='Playback A', fallback='No film', over=5, armed=True)
        with self.assertRaises(server.Problem):
            self.send('rules', self.video, **rules)
        self.send('rules', **rules)
        self.send('issue', self.video, title='Signal lost', item='Playback B')
        bad = self.send('issue', self.video, title='Missing cue', item='Playback A')
        self.assertEqual(bad['route'], 'No film')
        self.assertIsNone(bad['current'])
        self.assertEqual(len(bad['cues']), 2)
        manual = self.send('route', route='Main')
        self.assertNotIn('automationNotice', manual)
        chosen = self.send('call', phase='Standby')
        self.assertEqual(chosen['current']['title'], 'Film')
        self.send('rules', gate='', source='', fallback='', over=0, armed=False)
        self.send('call', phase='Go')

    def test_presenter_handoff_and_file_baselines(self):
        self.send('visit', name='Jamie', mic='RF-4', stage='Mic fitted')
        with self.assertRaises(server.Problem):
            self.send('visit', name='Alice', mic='rf-4', stage='Mic fitted')
        self.send('visit', name='Jamie', mic='RF-4', stage='Mic returned')
        self.send('visit', name='Alice', mic='RF-4', stage='Mic fitted')
        board = self.send('add', cues=[dict(title='Intro',departments=['Video'])])
        cue = board['cues'][0]['id']
        ref = dict(cue=cue,mode='baseline',name='Presenter.pptx',digest='a'*64,width=1920,height=1080,seconds=0,channels=0)
        with self.assertRaises(server.Problem):
            self.send('cueCheck', self.video, **ref)
        with self.assertRaises(server.Problem):
            self.send('cueCheck', **dict(ref,name='../wrong'))
        self.send('cueCheck', **ref)
        report = dict(cue=cue,mode='compare',digest='b'*64,against='a'*64,station='Playback B',result='Slide size differs')
        b = self.send('cueCheck', **report)
        self.assertFalse(b['mediaChecks'][cue]['reports'][0]['match'])
        self.send('cueCheck', **dict(ref,digest='b'*64))
        with self.assertRaises(server.Problem):
            self.send('cueCheck', **report)
        field = self.send('poll',self.video,version=-1)
        self.assertFalse({'presenters','mediaChecks'} & set(field))
        self.assertFalse(self.send('remove',id=cue)['mediaChecks'])

    def test_multiroom_summary_leaves_other_callers_private(self):
        self.send('station',department='Director')
        self.send('add',show='other',version=0,cues=[dict(title='Handoff',speaker='Jamie',departments=['Stage'])])
        self.send('issue',show='other',version=1,title='Private description')
        with self.assertRaises(server.Problem):
            self.send('rooms',self.video,rooms=['set','other'])
        with self.assertRaises(server.Problem):
            self.send('rooms',rooms=['set','set'])
        pack = self.send('rooms',rooms=['set','other'])
        self.assertNotIn('Private description',str(pack))
        self.assertNotIn('private labor',str(pack))
        self.assertEqual(pack['rooms'][1]['issues'],1)
        self.assertEqual(pack['rooms'][1]['cues'][0]['speaker'],'Jamie')
        self.assertEqual(pack['rooms'][0]['callers'],['Caller'])
        self.assertNotIn('stock',self.send('rooms',rooms=['set','other'],tag=pack['tag']))
