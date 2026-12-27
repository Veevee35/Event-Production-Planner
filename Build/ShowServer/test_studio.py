"""Run only on fresh loopback workspace fixtures."""
from unittest import TestCase
import base64
import hashlib
import server
import test_server


class Studio(TestCase):
    setUp=test_server.Cases.setUp
    run_as=test_server.Cases.run_as
    grant=test_server.Cases.grant
    issue=test_server.Cases.issue
    field=test_server.Cases.field
    item='1'*32

    def send(self,op,key=None,**r):
        return self.run_as('studio',key,show='set',project='room',op=op,**r)

    def change(self,rev,name='Deck'):
        return dict(item=self.item,rev=rev,value=dict(id=self.item,name=name,state='{}',family='Stage',pose=[1]*10))

    def test_stale_and_selective(self):
        self.send('commit',changes=[self.change(0)],reason='riser')
        key=self.grant('planner')['key']
        rev=self.send('commit',key,changes=[self.change(1,'New deck')],reason='trim')['rev']
        cable=dict(item='@cable',value={'length':3},rev=0)
        with self.assertRaises(server.Problem):
            self.send('commit',changes=[cable,self.change(1)],reason='lost edit')
        self.assertNotIn('@cable',self.send('fetch')['items'])
        self.send('commit',changes=[cable],reason='route')
        self.send('restore',rev=rev,reason='undo trim')
        current=self.send('fetch')['items']
        self.assertEqual(current[self.item]['value']['name'],'Deck')
        self.assertEqual(current['@cable']['value']['length'],3)
        with self.assertRaises(server.Problem):
            self.send('restore',rev=rev,reason='out of date')
        self.assertEqual(len(self.send('history',q='trim')['rows']),2)
        self.send('commit',changes=[dict(item=self.item,rev=current[self.item]['rev'],value=None)],reason='delete')
        self.assertIsNone(self.send('fetch')['items'][self.item]['value'])

    def test_protect(self):
        key=self.grant('planner')['key']
        self.send('lock',locked=True,reason='live')
        for op,args in [('lock',dict(locked=False,reason='edit')),('commit',dict(changes=[self.change(0)],reason='add'))]:
            with self.assertRaises(server.Problem):
                self.send(op,key,**args)
        with self.assertRaises(server.Problem):
            self.run_as('live',key,op='claim',show='set',project='room',window='other',id=self.item,version=0,pose=[0]*6)
        db=self.run_as('load')['db']
        db['shows'][0]['items']=[]
        with self.assertRaises(server.Problem):
            self.run_as('save',db=db,tag='1')
        self.assertTrue(self.send('status')['lock'])
        self.send('lock',locked=False,reason='clear')
        self.run_as('save',db=db,tag='1')

    def test_assets(self):
        digest=hashlib.sha256(b'abc').hexdigest()
        info=dict(name='clip.mp4',chunks=[digest],size=3)
        with self.assertRaises(server.Problem):
            self.send('file',**info)
        with self.assertRaises(server.Problem):
            self.send('upload',digest=digest,data='YQ==')
        self.send('upload',digest=digest,data=base64.b64encode(b'abc').decode())
        self.send('file',**info)
        with self.assertRaises(server.Problem):
            self.send('file',**dict(info,name='../foo.jpg'))
        self.assertEqual(self.send('download',digest=digest)['data'],'YWJj')
        self.assertEqual(len(self.send('status')['files']),1)
        with self.assertRaises(server.Problem):
            self.send('download',self.grant('technician')['key'],digest=digest)

    def sheet(self,audience):
        obj=dict(x=0,y=2,z=4,width=2,height=1,depth=2,yaw=0,id=self.item,name='LED',secret='unused')
        return self.send('issue',audience=audience,sheet=dict(objects=[obj]),title='Hall')['id']

    def test_clients(self):
        a=self.grant('client')
        b=self.grant('client')
        self.issue(a)
        self.assertIn(a['id'],[x['id'] for x in self.send('list')['clients']])
        sheet=self.sheet(a['id'])
        with self.assertRaises(server.Problem):
            self.send('sheet',b['key'])
        self.assertNotIn('secret',str(self.send('sheet',a['key'])))
        note=dict(view='3D',sheet=sheet,target=self.item,note='',u=.2,v=.6,kind='Approved')
        self.send('mark',a['key'],**note)
        self.assertEqual(self.send('notes')['notes'][0]['kind'],'Approved')
        self.assertEqual(self.run_as('packet',a['key'])['packet']['stage'],'Pending')
        self.sheet(a['id'])
        with self.assertRaises(server.Problem):
            self.send('mark',a['key'],**note)

    def test_field(self):
        self.field()
        field=self.grant('technician')['key']
        sheet=self.sheet('field')
        self.send('mark',field,sheet=sheet,kind='Position',view='Top',u=.25,v=.75,target=self.item,xyz=[1,2,3],note='shifted')
        n=self.send('notes')['notes'][0]
        self.assertEqual(n['data']['planned']['x'],0)
        self.assertEqual(n['data']['xyz'],[1,2,3])
        self.send('resolve',id=n['id'],state='Accepted',reply='Checked')
        self.assertEqual(self.send('sheet',field)['notes'][0]['reply'],'Checked')
        with self.assertRaises(server.Problem):
            self.send('resolve',field,id=n['id'],state='Accepted',reply='Wrong role')
        self.send('withdrawSheet',audience='field')
        self.assertIsNone(self.send('sheet',field)['sheet'])
