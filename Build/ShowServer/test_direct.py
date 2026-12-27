"""Private text stays scoped to two authenticated crew accounts and one booking."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import tempfile
import unittest

import server
from test_server import studio


class DirectText(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.db = Path(temp.name)/'crew.db'
        self.key = server.init(self.db,'Director')
        self.request('seed',tag='0',db=studio())
        self.lead = dict(key=self.key,id=self.request('login')['user']['id'])
        self.left = self.grant('planner')
        self.right = self.grant('planner')

    def grant(self, role, show='set'):
        return self.request('grant',name='Crew',role=role,show=show,days=2)

    def request(self, action, **args):
        return server.request(self.db,self.key,dict(args,action=action))

    def call(self, account, mode, other=None, show='set', **data):
        if other:
            data['peer'] = other['id']
        return server.channel_api(self.db,account['key'],dict(data,mode=mode,show=show))

    def directory(self, account):
        return {p['id']:p for p in self.call(account,'directory')['contacts']}

    def test_two_threads_identical_names_and_untrusted_fields(self):
        msg = self.call(self.left,'direct',self.right,id='1',text='Check camera 4',
                        sender=self.lead['id'],user=self.lead['id'],channel='Production')['message']
        self.assertEqual(msg['user'],self.left['id'])
        self.assertEqual(self.call(self.right,'thread',self.left)['messages'],[msg])
        self.assertEqual(self.call(self.left,'thread',self.right,show='other')['messages'],[])
        self.assertEqual(self.call(self.lead,'thread',self.left,first_id=self.left['id'],
                                   second_id=self.right['id'])['messages'],[])
        self.assertEqual(self.call(self.lead,'join',channel='Production')['messages'],[])
        self.assertNotIn('Check camera 4',str(self.request('status',show='set')))
        self.assertNotIn('Check camera 4',str(self.request('load')))
        self.assertNotIn('Check camera 4',str(self.request('intercom',show='set')))
        self.assertTrue(all(not a['last'] and not a['unread'] for a in self.directory(self.lead).values()))
        for op in ['thread','direct','read','directory']:
            with self.assertRaises(server.Problem):
                self.request(op,show='set',peer=self.right['id'])
        for peer in [self.left,dict(id='missing'),None]:
            with self.assertRaises(server.Problem):
                self.call(self.left,'direct',peer,id='1',text='No')

    def test_shared_assignment_and_field_publication_required(self):
        tech = self.grant('technician')
        other = self.grant('warehouse','other')
        customer = self.grant('client')
        for target in [tech,other,customer]:
            self.assertNotIn(target['id'],self.directory(self.left))
            with self.assertRaises(server.Problem):
                self.call(self.left,'direct',target,id='m',text='No')
            with self.assertRaises(server.Problem):
                self.call(target,'directory')
        self.request('publish',show='set',audience='field',tag='1',details={
            'version':1,'id':'set','show':'Practice','venue':'Hall','warehouse':'Shop',
            'events':[],'tasks':[],'units':[],'cables':[],'trips':[]})
        self.assertIn(tech['id'],self.directory(self.left))
        self.call(self.left,'direct',tech,id='1',text='Private')
        self.request('intercom',op='assign',show='set',id=tech['id'],channels=['Production'],version=0)
        self.request('intercom',op='assign',show='set',id=self.left['id'],channels=['Stage'],version=1)
        self.assertNotIn(tech['id'],self.directory(self.left))
        self.assertNotIn(self.left['id'],self.directory(tech))
        for a,b in [(self.left,tech),(tech,self.left)]:
            for op in ['thread','direct','read']:
                with self.assertRaises(server.Problem) as denial:
                    self.call(a,op,b,id='2',text='No',seq=1)
                self.assertEqual(denial.exception.status,403)
        with self.assertRaises(server.Problem) as stale:
            self.call(self.right,'direct',tech,id='3',text='No',version=0)
        self.assertEqual(stale.exception.status,409)
        self.request('withdraw',show='set',tag='1')
        self.assertNotIn(tech['id'],self.directory(self.right))
        with self.assertRaises(server.Problem):
            self.call(tech,'thread',self.right)
        self.request('revoke',id=self.right['id'])
        self.assertNotIn(self.right['id'],self.directory(self.lead))

    def test_duplicate_retry_unread_and_backup(self):
        def retry(_):
            return self.call(self.left,'direct',self.right,id='retry',text='Private')
        with ThreadPoolExecutor(max_workers=6) as workers:
            responses = list(workers.map(retry,range(6)))
        self.assertEqual(sum(bool(r.get('duplicate')) for r in responses),5)
        with self.assertRaises(server.Problem):
            self.call(self.left,'direct',self.right,id='retry',text='Conflicting content')
        a = responses[0]['message']['seq']
        b = self.call(self.left,'direct',self.right,id='next',text='Second')['message']['seq']
        c = self.call(self.lead,'direct',self.right,id='next',text='Separate')['message']['seq']
        self.call(self.right,'read',self.left,seq=c)
        self.assertEqual(self.directory(self.right)[self.left['id']]['unread'],2)
        self.call(self.right,'read',self.left,seq=a)
        self.assertEqual(self.directory(self.right)[self.left['id']]['unread'],1)
        self.assertEqual(self.directory(self.left)[self.right['id']]['unread'],0)
        backup = self.db.with_name('restored.db')
        with server.connection(self.db) as db, server.connection(backup) as target:
            db.backup(target)
        self.db = backup
        server.upgrade(backup)
        self.assertEqual(self.directory(self.right)[self.left['id']]['last'],b)
        self.call(self.right,'read',self.left,seq=b)
        directory = self.directory(self.right)
        self.assertEqual(directory[self.left['id']]['unread'],0)
        self.assertEqual(directory[self.lead['id']]['unread'],1)

    def test_migration_bound_and_booking_deletion(self):
        with server.connection(self.db) as db:
            db.execute('DROP TABLE direct_message')
        server.upgrade(self.db)
        for i in range(102):
            a,b = (self.left,self.right) if i%2 else (self.right,self.left)
            self.call(a,'direct',b,id=str(i),text='Thread')
        records = self.call(self.left,'thread',self.right)['messages']
        self.assertEqual([m['id'] for m in records],[str(i) for i in range(2,102)])
        self.assertEqual(self.directory(self.right)[self.left['id']]['unread'],50)
        draft = studio()
        draft['shows'].pop(0)
        self.request('save',tag='1',db=draft)
        self.request('save',tag='2',db=studio())
        self.assertEqual(self.call(self.left,'thread',self.right)['messages'],[])


if __name__=='__main__':
    unittest.main()
