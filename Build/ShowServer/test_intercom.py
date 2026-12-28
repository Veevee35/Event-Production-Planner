"""Booking intercom plans, assignment persistence, and access boundaries."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import tempfile
import unittest

import server
from test_server import studio


class Plans(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)/'crew.db'
        self.key = server.init(self.path,'Director')
        self.call('seed',tag='0',db=studio())
        self.planner = self.grant('planner')

    def call(self, action, key=None, **data):
        return server.request(self.path,key or self.key,dict(data,action=action))

    def grant(self, role, show='set'):
        return self.call('grant',name='Operator',role=role,show=show,days=2)

    def plan(self, key=None, show='set', **data):
        return self.call('intercom',key,show=show,**data)

    def voice(self, key, mode='join', **data):
        return server.channel_api(self.path,key,dict(data,mode=mode,show='set'))

    def test_atomic_crew_preset(self):
        tech = self.grant('technician')
        config = self.plan()
        plan=[dict(id=a['id'],channels=['Audio'] if a['id']==tech['id'] else None,
                   priority=True) for a in config['accounts']]
        change=dict(op='preset',name='Show',names=config['channels'],version=0,plan=plan)
        with self.assertRaises(server.Problem):
            self.plan(tech['key'],**change)
        for bad in [plan[:-1],plan[:-1]+plan[:1],plan[:-1]+[dict(plan[-1],channels=['Unknown'])],
                    plan[:-1]+[dict(plan[-1],priority='true')]]:
            with self.assertRaises(server.Problem):
                self.plan(**dict(change,plan=bad))
            self.assertEqual(self.plan(),config)
        self.plan(**change)
        after=self.plan()
        self.assertEqual(after['version'],1)
        row=next(a for a in after['accounts'] if a['id']==tech['id'])
        self.assertEqual(row['channels'],['Audio'])
        self.assertTrue(row['priority'])
        with self.assertRaises(server.Problem):
            self.plan(**change)
        self.grant('technician')
        with self.assertRaises(server.Problem):
            self.plan(**dict(change,version=1))

    def test_scope_and_individual_assignment(self):
        desk = self.planner['key']
        tech = self.grant('technician')
        shop = self.grant('warehouse')
        other = self.grant('technician','other')
        client = self.grant('client')
        result = self.plan(desk)
        self.assertEqual(set(a['id'] for a in result['accounts']),
                         {self.call('login')['user']['id'],self.planner['id'],tech['id'],shop['id']})
        self.assertTrue(all(set(a)=={'name','role','id','channels','automatic','priority','whisper'} for a in result['accounts']))
        self.assertTrue(all(a['whisper'] for a in result['accounts']))
        for entry in [tech,shop,other,client]:
            with self.assertRaises(server.Problem) as problem:
                self.plan(entry['key'],op='add',name='New',version=0)
            self.assertEqual(problem.exception.status,403)
        for entry in [other,client]:
            with self.assertRaises(server.Problem):
                self.plan(op='assign',id=entry['id'],channels=['Production'],version=0)
        self.plan(desk,op='assign',id=tech['id'],channels=['Stage','Production'],version=0)
        self.call('publish',show='set',audience='field',tag='1',details={
            'version':1,'id':'set','show':'Test','venue':'Hall','warehouse':'Shop',
            'events':[],'tasks':[],'units':[],'cables':[],'trips':[]})
        self.plan(desk,op='add',name='Cameras',version=1)
        self.assertEqual(self.voice(tech['key'])['channels'],['Production','Stage'])
        self.assertIn('Cameras',self.voice(shop['key'])['channels'])
        self.assertNotIn('Cameras',self.plan(show='other')['channels'])
        for mode in ['join','send']:
            with self.assertRaises(server.Problem) as problem:
                self.voice(tech['key'],mode,channel='Cameras',id='no',text='No')
            self.assertEqual(problem.exception.status,403)
        self.plan(op='assign',id=tech['id'],channels=[],version=2)
        self.assertIsNone(self.voice(tech['key'])['channel'])
        self.plan(op='assign',id=tech['id'],channels=None,version=3)
        self.assertIn('Cameras',self.voice(tech['key'])['channels'])
        self.call('revoke',id=shop['id'])
        self.assertNotIn(shop['id'],[a['id'] for a in self.plan()['accounts']])
        # No operation above modifies the booking revision.
        self.assertEqual(self.call('poll')['tag'],'1')

    def test_priority_limited_to_assigned_booking(self):
        operator = self.grant('technician')
        self.assertTrue(self.voice(self.key)['priority'])
        self.call('publish',show='set',audience='field',tag='1',details={
            'version':1,'id':'set','show':'Test','venue':'Hall','warehouse':'Shop',
            'events':[],'tasks':[],'units':[],'cables':[],'trips':[]})
        self.assertFalse(self.voice(operator['key'])['priority'])
        with self.assertRaises(server.Problem):
            self.plan(op='assign',id=operator['id'],channels=None,priority='true',version=0)
        self.plan(op='assign',id=operator['id'],channels=None,priority=True,version=0)
        self.assertTrue(self.voice(operator['key'])['priority'])
        self.plan(op='assign',id=operator['id'],channels=['Production'],version=1)
        self.assertTrue(self.voice(operator['key'])['priority'])
        self.plan(op='assign',id=operator['id'],channels=None,priority=False,version=2)
        self.assertFalse(self.voice(operator['key'])['priority'])

    def test_whisper_permissions_persist_per_account_and_booking(self):
        with server.connection(self.path) as db:
            db.execute('DROP TABLE crew_whisper_denied')
        server.upgrade(self.path)
        self.assertTrue(self.voice(self.key)['whisper'])
        admin = self.call('login')['user']['id']
        with self.assertRaises(server.Problem):
            self.plan(op='assign',id=admin,channels=None,version=0,whisper='false')
        self.plan(self.planner['key'],op='assign',id=admin,channels=None,version=0,whisper=False)
        self.plan(op='assign',id=admin,channels=['Production'],version=1)
        server.upgrade(self.path)
        self.assertFalse(self.voice(self.key)['whisper'])
        self.assertTrue(self.voice(self.planner['key'])['whisper'])
        self.assertTrue(next(a for a in self.plan(show='other')['accounts'] if a['id']==admin)['whisper'])
        self.plan(op='assign',id=admin,channels=None,version=2,whisper=True)
        self.assertTrue(self.voice(self.key)['whisper'])

    def test_upgrade_removal_and_reuse(self):
        self.voice(self.key,'send',channel='Stage',id='line',text='Clear')
        with server.connection(self.path) as db:
            db.execute('DROP TABLE channel_plan')
            db.execute('DROP TABLE channel_assignment')
        server.upgrade(self.path)
        self.assertEqual(self.voice(self.key,channel='Stage')['messages'][0]['text'],'Clear')
        self.plan(op='assign',id=self.planner['id'],channels=['Stage'],version=0)
        self.plan(op='remove',name='Stage',version=1)
        self.plan(op='add',name='Stage',version=2)
        server.upgrade(self.path)
        self.assertEqual(self.voice(self.key,channel='Stage')['messages'],[])
        self.assertEqual(self.voice(self.planner['key'])['channels'],[])
        with self.assertRaises(server.Problem) as e:
            self.voice(self.key,'send',channel='Stage',version=1,id='old',text='Stale')
        self.assertEqual(e.exception.status,409)
        for version, name in enumerate(self.plan()['channels'],3):
            self.plan(op='remove',version=version,name=name)
        server.upgrade(self.path)
        self.assertEqual(self.plan()['channels'],[])
        show = studio()
        show['shows'].pop(0)
        self.call('save',tag='1',db=show)
        self.call('save',tag='2',db=studio())
        self.assertEqual(self.voice(self.planner['key'])['channels'],list(server.ROOMS))

    def test_concurrent_management_and_validation(self):
        def change(name):
            try:
                return self.plan(op='add',version=0,name=name)['version']
            except server.Problem as e:
                return e.status
        with ThreadPoolExecutor(max_workers=2) as pool:
            self.assertCountEqual(list(pool.map(change,['FOH','RF'])),[1,409])
        for name in ['  ','Audio','audio  ','Ａｕｄｉｏ','a\nb','x'*41,{}]:
            with self.assertRaises(server.Problem):
                self.plan(op='add',version=1,name=name)
        for choices in ['Stage', ['Stage','Stage'], [None], ['Unknown'], [123]]:
            with self.assertRaises(server.Problem):
                self.plan(op='assign',version=1,id=self.planner['id'],channels=choices)
        plan = self.plan()
        for i in range(len(plan['channels']),32):
            plan = self.plan(op='add',name='Channel '+str(i),version=plan['version'])
        with self.assertRaises(server.Problem):
            self.plan(op='add',name='One too many',version=plan['version'])


if __name__=='__main__':
    unittest.main()
