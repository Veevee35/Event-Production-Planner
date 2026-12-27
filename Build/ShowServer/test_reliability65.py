"""Local network qualification and incident retention checks."""
from pathlib import Path
import json
import tempfile
import time
import unittest
import uuid

import reliability65
import server


class Checks(unittest.TestCase):
    def setUp(self):
        scratch=tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.path=Path(scratch.name)/'trial.db'
        self.key=server.init(self.path,'Caller')
        self.host=server.ProductionServer(('127.0.0.1',0),server.Handler)
        self.host.database=self.path
        self.addCleanup(self.host.server_close)
        self.book=dict(id='ballroom',name='Ballroom',items=[],events=[])
        self.run_as('seed',tag='0',db=dict(stock=[],shows=[self.book]))
        self.planner=self.run_as('grant',role='planner',name='Video',show='ballroom',days=1)['key']
        self.station=str(uuid.uuid4())

    def run_as(self,action,key=None,**params):
        return server.request(self.path,key or self.key,dict(action=action,**params))

    def check(self,op,key=None,**params):
        return self.run_as('network65',key,op=op,**params)

    def test_permissions_and_reports(self):
        client=self.run_as('grant',role='client',name='Customer',show=self.book['id'],days=1)['key']
        for op in ['start','history','review']:
            with self.assertRaises(server.Problem):
                self.check(op,self.planner)
        with self.assertRaises(server.Problem):
            self.check('ping',client)
        with self.assertRaises(server.Problem):
            self.check('ping',data='m'*32769)
        run=self.check('start')['run']
        receipt=self.run_as('station',self.planner,station=dict(id=self.station,kind='Operations',revision=1))
        self.assertEqual(run,receipt['test65'])
        report=dict(stationId=self.station,run=run,rtt=19.1,jitter=2.1,missed=2,up=6.1,down=9.2)
        self.check('report',self.planner,**report)
        item=self.check('review')['tests'][0]
        self.assertEqual((item['name'],item['missed']),('Video',2))
        for key,value in [('run','unknown'),('rtt',float('nan')),('missed',21),('stationId','bad')]:
            with self.assertRaises(server.Problem):
                self.check('report',self.planner,**{**report,key:value})

    def test_udp_ticket_expires_and_rejects_reuse(self):
        with self.assertRaises(server.Problem):
            self.check('udp')
        self.host.monitor.recorder.listen('127.0.0.1',0)
        ticket=self.check('udp',self.planner)
        measurement=reliability65.datagrams('127.0.0.1',**ticket)
        self.assertEqual(measurement['missed'],0)
        data=dict(udp=True,token=ticket['token'],stationId=self.station,**measurement)
        with self.assertRaises(server.Problem):
            self.check('report',**data)
        self.check('report',self.planner,**data)
        self.assertEqual(self.check('review')['tests'][0]['protocol'],'UDP')
        with self.assertRaises(server.Problem):
            self.check('report',self.planner,**data)

    def test_recording_survives_restart_no_private_payloads(self):
        self.check('route',self.planner)
        self.run_as('station',self.planner,clientRtt=251,station=dict(id=self.station,kind='Operations'))
        self.run_as('live',show='ballroom',op='hardware',task='pulse',slot='Bridge',sid='test-screen-123',
                    status=dict(program='private',pgm=1,pvw=2,connected=False))
        self.host.server_close()
        self.host=server.ProductionServer(('127.0.0.1',0),server.Handler)
        self.host.database=self.path
        self.addCleanup(self.host.server_close)
        history=self.check('history')['events']
        output=json.dumps(history)
        self.assertIn('Desk changed gateway',output)
        self.assertIn('switcher disconnected',output)
        self.assertIn('Station RTT',output)
        self.assertNotIn('private',output)
        self.assertNotIn(self.key,output)
        self.assertNotIn(self.planner,output)
        self.assertEqual(sorted([x['seq'] for x in history],reverse=True),[x['seq'] for x in history])

    def test_operator_actions_record_once_and_never_carry_private_cue_titles(self):
        params=dict(op='add',show='ballroom',nonce='cue-1',version=0,
                    cues=[dict(title='Private example',departments=['Camera'])])
        self.run_as('live',**params)
        self.run_as('live',_notes=[],**params)
        self.run_as('live',show='ballroom',op='call',nonce='cue-2',version=1,phase='Standby')
        events=self.check('history')['events']
        self.assertEqual([e['kind'] for e in events if e['ref']=='ballroom'],['Cue Standby','Cues added'])
        self.assertNotIn('Private example',json.dumps(events))

    def test_bounded_history(self):
        recorder=self.host.monitor.recorder
        for n in range(1150):
            recorder.note({'name':'Test'},'Network','Demo',str(n))
        deadline=time.monotonic()+3
        while time.monotonic()<deadline:
            rows=self.check('history')['events']
            if rows and rows[0]['ref']=='1149':
                break
            time.sleep(.05)
        self.assertEqual(len(rows),1000)
        self.assertEqual(rows[0]['ref'],'1149')

    def test_gateways_are_origins_and_require_matching_identity(self):
        self.assertEqual(reliability65.origin('https://Gateway.Example:8080/'),'https://gateway.example:8080')
        self.assertEqual(reliability65.origin('https://Gateway.Example:443/'),'https://gateway.example')
        for sample in ('http://node.example','https://gateway.example/path','https://user@gateway.example'):
            with self.assertRaises(ValueError):
                reliability65.origin(sample)
        x=self.run_as('gateway65')
        y=self.run_as('gateway65',self.planner)
        self.assertEqual(x['scope'],y['scope'])
        self.assertNotEqual(x['user'],y['user'])
