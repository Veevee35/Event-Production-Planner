"""Private database and loopback only. No project, identity or network setup required."""
from concurrent.futures import ThreadPoolExecutor
import copy
import http.client
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from threading import Thread
import unittest

import server


def studio():
    return {'shows':[{'id':'set','name':'Practice stage','venue':'Practice venue',
        'items':[{'key':'led','qty':1,'ordered':0}],'events':[], 'stamp':'rev-1',
        'budget':{'private':'private labor cost'},
        'proposal':{'company':'Studio','client':'Venue LLC','terms':'Before show','tiers':['Base','Plus','Top'],
            'lines':[{'name':'Package','detail':'LED','qty':3,'price':100,'tier':-1,'option':'included'},
                     {'name':'Upgrade','detail':'Camera','qty':1,'price':50,'tier':0,'option':'optional'},
                     {'name':'Another tier','detail':'Add panel','qty':1,'price':250,'tier':2,'option':'included'}]}},
        {'id':'other','name':'Other private booking','items':[],'events':[]}],
        'contacts':[{'company':'private contact'}],'stock':[{'key':'led','owned':1}]}


class Cases(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.path = Path(d.name)/'practice.db'
        self.key = server.init(self.path,'Operator')
        self.run_as('seed',tag='0',db=studio())

    def run_as(self, action, key=None, **kw):
        return server.request(self.path,key or self.key,dict(kw,action=action))

    def grant(self, role):
        return self.run_as('grant',name='Practice '+role,role=role,days=1,show='set')

    def issue(self, client, tag='1'):
        return self.run_as('publish',audience=client['id'],show='set',design='Stage deck',
                           tag=tag,tier={'index':0,'amount':300})

    def field(self, tag='1'):
        return self.run_as('publish',audience='field',tag=tag,show='set',details={
            'version':1,'id':'set','show':'Studio','venue':'Practice','warehouse':'UTC',
            'events':[],'trips':[],'tasks':[{'id':'task','key':'basis','name':'Prep','done':False}],
            'units':[{'id':'tag','before':'tag0','code':'EQ-1','barcode':'123','out':False}],
            'cables':[{'id':'SDI','at':'','code':'link','qrA':'link-A','qrB':'link-B'}]})

    def test_scoped_views_and_revocation(self):
        planner = self.grant('planner')['key']
        with self.assertRaises(server.Problem):
            self.run_as('grant',planner,name='X',role='admin',days=1)
        self.assertEqual(self.run_as('poll',planner)['tag'],'1')
        for role in server.FIELD|{'client'}:
            account = self.grant(role)
            for action in ['status','load','poll','seed','publish','image','revoke','save']:
                with self.assertRaises(server.Problem) as err:
                    self.run_as(action,account['key'])
                self.assertEqual(err.exception.status,403)
            self.run_as('revoke',id=account['id'])
            with self.assertRaises(server.Problem) as err:
                self.run_as('packet',account['key'])
            self.assertEqual(err.exception.status,401)
        with server.connection(self.path) as db:
            self.assertNotIn(self.key, '\n'.join(db.iterdump()))

    def test_racing_desks_share_one_atomic_revision(self):
        def save(name):
            data = studio()
            data['shows'][0]['name']=name
            try:
                return self.run_as('save',db=data,tag='1')['tag']
            except server.Problem as e:
                return str(e.status)
        with ThreadPoolExecutor(max_workers=2) as workers:
            self.assertCountEqual(workers.map(save,['One','Two']),['2','409'])
        curr=self.run_as('load')
        self.assertIn(curr['db']['shows'][0]['name'], ['One','Two'])
        invalid=copy.deepcopy(curr['db'])
        invalid['shows'][0]['items'][0]['qty']=-5
        with self.assertRaises(server.Problem):
            self.run_as('save',tag='2',db=invalid)
        self.assertEqual(self.run_as('load'),curr)

    def test_client_sees_selected_scope_and_single_decision(self):
        client=self.grant('client')
        other=self.grant('client')
        fresh=self.issue(client)
        self.assertIsNone(self.run_as('packet',other['key'])['packet'])
        packet=self.run_as('packet',client['key'])['packet']
        self.assertEqual(packet['data']['amount'],300)
        self.assertEqual(len(packet['data']['lines']),2)
        self.assertNotIn('private',str(packet))
        reply=dict(id='r1',packet=fresh['id'],kind='Approved',note='Confirmed')
        self.run_as('reply',client['key'],**reply)
        self.run_as('reply',client['key'],**reply)
        reply['id']='r2'
        with self.assertRaises(server.Problem):
            self.run_as('reply',client['key'],**reply)
        data=self.run_as('load')
        self.assertEqual(data['tag'],'3')
        quote=data['db']['shows'][0]['portal']['quote']
        self.assertEqual(quote['stage'],'Approved')
        self.assertEqual(quote['client'],'Venue LLC')
        quote['stage']='Pending'
        with self.assertRaises(server.Problem):
            self.run_as('save',tag='3',db=data['db'])

    def test_stale_review_and_changes(self):
        client=self.grant('client')
        first=self.issue(client)
        data=self.run_as('load')['db']
        data['shows'][0]['stamp']='rev-2'
        self.run_as('save',tag='2',db=data)
        self.assertEqual(self.run_as('packet',client['key'])['packet']['stage'],'Reissue needed')
        reply=dict(id='q',packet=first['id'],kind='Changes requested',note='Shorter deck')
        with self.assertRaises(server.Problem):
            self.run_as('reply',client['key'],**reply)
        reply['packet']=self.issue(client,'3')['id']
        self.run_as('reply',client['key'],**reply)
        self.assertEqual(self.run_as('load')['db']['shows'][0]['portal']['quote']['note'],'Shorter deck')
        self.run_as('withdraw',show='set',tag='5')
        self.assertIsNone(self.run_as('packet',client['key'])['packet'])

    def test_independent_reports_roles_and_receipts(self):
        tech=self.grant('technician')['key']
        wh=self.grant('warehouse')['key']
        client=self.grant('client')['key']
        pkt=self.field()['id']
        self.assertIsNone(self.run_as('packet',client)['packet'])
        self.assertFalse(self.run_as('packet',tech)['packet']['data']['units'])
        self.assertTrue(self.run_as('packet',wh)['packet']['data']['units'])
        scan=dict(id='u',packet=pkt,kind='unit',item='tag',status='checkout')
        with self.assertRaises(server.Problem):
            self.run_as('reply',tech,**scan)
        self.run_as('reply',wh,**scan)
        self.run_as('reply',wh,**scan)
        self.run_as('reply',tech,id='t',packet=pkt,kind='task',item='task')
        self.run_as('reply',tech,id='l',packet=pkt,kind='line',item='link',end='link-B',status='Fault',note='Retest')
        image='data:image/jpeg;base64,/9j/AA=='
        self.run_as('reply',tech,id='n',packet=pkt,kind='note',image=image)
        rows=self.run_as('status',show='set')['inbox']
        self.assertEqual(len(rows),4)
        self.assertEqual(rows[0]['update']['units'][0]['before'],'tag0')
        self.assertEqual(rows[1]['update']['tasks'][0]['key'],'basis')
        self.assertEqual(rows[2]['update']['lines'][0]['end'],'link-B')
        self.assertTrue(rows[3]['image'])
        self.assertEqual(self.run_as('image',id='n')['image'],image)
        self.assertFalse(self.run_as('status',show='other')['inbox'])
        data=self.run_as('load')['db']
        data['shows'][0]['portal']={'reviews':[{'id':'u','action':'Applied'}]}
        self.run_as('save',tag='1',db=data)
        self.assertEqual(len(self.run_as('status',show='set')['inbox']),3)
        self.assertEqual(self.run_as('packet',wh)['packet']['activity'][0]['status'],'Applied')

    def test_prior_field_edits_pending_but_withdrawal_stays_final(self):
        tech=self.grant('technician')['key']
        issue=self.field()['id']
        self.field()
        self.run_as('reply',tech,id='pending',packet=issue,kind='task',item='task')
        row=self.run_as('status',show='set')['inbox'][0]
        self.assertIn('Earlier guide',row['summary'])
        self.assertEqual(row['packet'],issue)
        self.run_as('withdraw',show='set',tag='1')
        self.field('2')
        with self.assertRaises(server.Problem):
            self.run_as('reply',tech,id='withdrawn',packet=issue,kind='task',item='task')

    def test_http_and_cors(self):
        with server.ThreadingHTTPServer(('127.0.0.1',0), server.Handler) as httpd:
            httpd.database=self.path
            t=Thread(target=httpd.serve_forever)
            t.start()
            def fetch(method, path, headers=None, data=None):
                con=http.client.HTTPConnection('127.0.0.1',httpd.server_port,timeout=3)
                con.request(method,path,data,headers or {})
                response=con.getresponse()
                raw=response.read()
                con.close()
                return response, raw
            try:
                for path in server.STATIC:
                    self.assertEqual(fetch('GET',path)[0].status,200)
                self.assertEqual(fetch('GET','/server.py')[0].status,404)
                headers={'Origin':'http://127.0.0.1:3333'}
                self.assertEqual(fetch('OPTIONS','/api',headers)[0].getheader('Access-Control-Allow-Origin'),headers['Origin'])
                self.assertIsNone(fetch('OPTIONS','/api',{'Origin':'https://example.invalid'})[0].getheader('Access-Control-Allow-Origin'))
                self.assertEqual(fetch('POST','/api')[0].status,401)
                headers.update({'Content-Type':'application/json','Authorization':'Bearer '+self.key})
                status,raw=fetch('POST','/api',headers,'{"action":"poll"}')
                self.assertEqual(status.status,200)
                self.assertEqual(json.loads(raw),{'tag':'1'})
            finally:
                httpd.shutdown()
                t.join()

    def test_prior_database_upgrade_backup_and_restore(self):
        tech = self.grant('technician')['key']
        pkt = self.field()['id']
        photo = 'data:image/jpeg;base64,/9j/AA=='
        self.run_as('reply',tech,packet=pkt,id='picture',kind='note',image=photo,note='Stage')
        with server.connection(self.path) as db:
            for table in ['report_summary','active_show','channel_message','sync_revision']:
                db.execute('DROP TABLE '+table)
        server.upgrade(self.path)
        self.assertEqual(self.run_as('packet',tech)['packet']['id'],pkt)
        report = self.run_as('status',show='set')['inbox'][0]
        self.assertTrue(report['image'])
        self.assertNotIn(photo,str(report))
        channel = dict(show='set',channel='Audio')
        server.channel_api(self.path,tech,dict(channel,mode='send',text='Line check',id='msg'))
        backup = self.path.with_name('recovery.db')
        cli = [sys.executable,'-B',str(server.ROOT/'server.py')]
        subprocess.run(cli+['backup','--db',str(self.path),'--out',str(backup)],check=True,
                       stdout=subprocess.PIPE)
        server.upgrade(backup)
        self.assertEqual(server.request(backup,self.key,dict(action='image',id='picture'))['image'],photo)
        self.assertEqual(server.request(backup,self.key,dict(action='load')),self.run_as('load'))
        self.assertEqual(server.channel_api(backup,tech,dict(channel,mode='join'))['messages'][0]['text'],'Line check')
        recovered = subprocess.check_output(cli+['recover-admin','--db',str(backup)],text=True).splitlines()[-1]
        self.assertEqual(server.request(backup,recovered,dict(action='login'))['user']['role'],'admin')
        with self.assertRaises(server.Problem):
            self.run_as('login',recovered)


if __name__=='__main__':
    unittest.main(verbosity=2)
