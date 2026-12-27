"""Temporary SQLite data and real socket peers, with optional TLS from test_channels."""
import unittest
import server
import test_channels as radio


class Crew64(unittest.TestCase):
    setUp = radio.Channels.setUp
    api = radio.Channels.api
    config = radio.Channels.config
    grant = radio.Channels.grant

    def room(self,size=4):
        users = [self.key]+[self.grant()['key'] for i in range(size-1)]
        self.crew = []
        for key in users:
            p = radio.Client(self, 'http://127.0.0.1:9921')
            p.send('join',key=key,show='set',studio=True,direct=True,console=True,extended64=True,opus=True)
            self.assertTrue(p.expect('ready')['extended64'])
            self.crew.append(p)
            for c in self.crew:
                c.members = c.expect('roster')['members']
            p.stream,p.identity = p.members[-1]['stream'],p.members[-1]['id']
        return self.crew

    def invite(self):
        host,b,c,other = self.crew
        host.send('whisper',op='invite',huddle=True,peers=[b.identity,c.identity])
        call = host.expect('whisper')['call']
        for p in (b,c):
            self.assertEqual(p.expect('whisper')['state'],'incoming')
        other.barrier()
        return call

    def accept(self, peer, call):
        peer.send('whisper',op='accept',call=call)
        for p in self.crew[:3]:
            self.assertEqual(p.expect('whisper')['call'],call)

    def test_group_is_private_opt_in_and_never_reuses_broadcast(self):
        host,b,c,other = self.room()
        other.route(self.crew,listen=['Production'])
        call = self.invite()
        self.accept(b,call)
        host.whisper(call,b'pcm')
        b.hear(host,b'pcm')
        c.barrier()
        other.barrier()
        self.accept(c,call)
        for p in (host,b,c):
            for payload in (b'A'*640,b'opus'):
                p.whisper(call,payload)
                for listener in (host,b,c):
                    if listener is not p:
                        listener.hear(p,payload)
                other.barrier()
        c.send('whisper',op='chat',call=call,huddle=True,text='Stand by for hold')
        for p in (host,b,c):
            self.assertEqual(p.expect('huddleText')['text'],'Stand by for hold')
        other.barrier()
        host.send('whisper',op='end',call=call)
        for p in (host,b,c):
            self.assertEqual(p.expect('whisper')['state'],'ended')
        host.route(self.crew,talk=['Production'])
        host.whisper(call,b'Z'*640)
        host.whisper(call,b'opq')
        host.speak(b'X'*640)
        other.hear(host,b'X'*640)
        for p in self.crew:
            p.barrier()

    def test_group_reauthorizes_on_channel_change(self):
        host,b,c,other = self.room()
        call=self.invite()
        self.accept(b,call)
        self.accept(c,call)
        self.config(op='assign',id=b.identity,channels=[])
        for p in (host,b,c):
            self.assertEqual(p.expect('whisper')['state'],'ended')
        for p in self.crew:
            p.updated()
        for invitees in ([b.identity,c.identity],[c.identity,c.identity],['absent',c.identity]):
            host.send('whisper',op='invite',huddle=True,peers=invitees)
            self.assertEqual(host.expect('error')['request'],'whisper')
        for p in self.crew:
            p.barrier()

    def test_pending_group_does_not_interrupt_unaccepted_talk(self):
        host,b,c,other = self.room()
        b.route(self.crew,talk=['Audio'])
        other.route(self.crew,listen=['Audio'])
        call=self.invite()
        self.accept(c,call)
        b.speak(b'A'*640)
        other.hear(b,b'A'*640)
        b.send('whisper',op='decline',call=call)
        self.assertEqual(b.expect('whisper')['state'],'ended')
        for p in (host,c):
            self.assertEqual(len(p.expect('whisper')['people']),2)
        b.whisper(call,b'late')
        for p in self.crew:
            p.barrier()

    def channel(self,key,mode,**kw):
        return server.channel_api(self.path,key,dict(mode=mode,show='set',**kw))

    def notice(self,key,operation='list',**kw):
        return self.channel(key,'notice64',operation=operation,version=self.config()['version'],**kw)

    def field(self):
        tech=self.grant('technician')
        self.api('publish', show='set', audience='field', tag='1', details={
            'version':1,'id':'set','show':'Studio','venue':'Hall','warehouse':'Shop',
            'events':[], 'trips':[], 'tasks':[], 'units':[], 'cables':[]})
        return tech

    def test_pin_visibility_authority_receipts_and_removal(self):
        tech = self.field()
        message = self.channel(self.key,'send',id='abc',text='Stand by cameras',channel='Video')['message']
        seq = message['seq']
        pin = dict(seq=seq,required=True,destination='Video')
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'pin',**pin)
        self.notice(self.key,'pin',**pin)
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'remove',seq=seq)
        self.assertNotIn('crew',self.notice(tech['key'])['pins'][0])
        self.notice(tech['key'],'received',seq=[seq])
        self.assertFalse(self.notice(tech['key'])['pins'][0]['confirmed'])
        self.notice(tech['key'],'confirm',seq=seq)
        self.notice(tech['key'],'confirm',seq=seq)
        people = self.notice(self.key)['pins'][0]['crew']
        self.assertEqual([p['id'] for p in people if p['confirmed']],[tech['id']])
        self.config(op='assign',id=tech['id'],channels=['Audio'])
        self.assertEqual(self.notice(tech['key'])['pins'],[])
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'confirm',seq=seq)
        self.config(op='remove',name='Video')
        self.config(op='add',name='Video')
        self.assertEqual(self.notice(self.key)['pins'],[])

    def test_handoff_replaces_access_duties_and_mix_without_old_dm_or_priority(self):
        tech,new = self.field(),self.grant('technician')
        self.config(op='assign',id=tech['id'],priority=True,channels=['Video'])
        self.config(op='station',id=tech['id'],station='Camera 2')
        with self.assertRaises(server.Problem):
            self.config(op='station',id=new['id'],station='CAMERA   2')
        mix=dict(strips=[['Video',dict(gain=80,pan=-25,mute=False,solo=True)]],
                 muted=False,talk=['Video'],listen=['Video'])
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'prepare',mix=dict(mix,talk=['Audio']),note='New batteries')
        self.notice(tech['key'],'prepare',mix=mix,note='New batteries')
        before = self.config(detail64=True)
        brief = next(a for a in before['accounts'] if a['id']==tech['id'])['brief']
        self.channel(self.key,'direct',peer=tech['id'],post='Camera 2',id='m1',text='Private')
        args = dict(op='handoff',id=tech['id'],target=new['id'])
        with self.assertRaises(server.Problem):
            self.config(**args,snapshot='stale')
        self.config(**args,snapshot=brief['id'])
        self.assertEqual(self.channel(tech['key'],'check')['channels'],[])
        self.assertFalse(self.channel(new['key'],'check')['priority'])
        self.assertEqual(self.channel(new['key'],'check')['channels'],['Video'])
        self.assertEqual(self.notice(new['key'])['handoff']['mix'],mix)
        self.assertEqual(self.notice(new['key'])['post'],'Camera 2')
        self.assertEqual(self.channel(new['key'],'directory')['contacts'][0]['unread'],0)
        self.notice(new['key'],'taken',snapshot=brief['id'])
        self.assertIsNone(self.notice(new['key'])['handoff'])
        self.config(op='assign',id=tech['id'],channels=['Video'])
        with self.assertRaises(server.Problem):
            self.channel(self.key,'direct',peer=tech['id'],post='Camera 2',id='m2',text='Wrong recipient')


    def test_fifteen_group_members_hear_every_other_member_once(self):
        crew = self.room(15)
        host = crew[0]
        host.send('whisper',op='invite',huddle=True,peers=[p.identity for p in crew[1:]])
        call = host.expect('whisper')['call']
        for p in crew[1:]:
            self.assertEqual(p.expect('whisper')['state'],'incoming')
        for i,p in enumerate(crew[1:],start=2):
            p.send('whisper',op='accept',call=call)
            for listener in crew:
                self.assertEqual(len(listener.expect('whisper')['people']),i)
        for index,p in enumerate(crew):
            content = bytes([index])*640
            p.whisper(call,content)
            for listener in crew:
                if listener is not p:
                    listener.hear(p,content)
        for p in crew:
            p.barrier()

    def test_department_permissions_cannot_be_combined_to_create_a_private_group(self):
        host,b,c,other = self.room()
        for p,route in ((b,['Audio']),(c,['Video'])):
            self.config(op='assign',id=p.identity,channels=route)
            for member in self.crew:
                member.updated()
        host.send('whisper',op='invite',huddle=True,peers=[b.identity,c.identity])
        self.assertEqual(host.expect('error')['request'],'whisper')
        for p in self.crew:
            p.barrier()

    def test_failed_batch_does_not_forge_delivery_and_informational_pin_needs_no_ack(self):
        tech=self.field()
        ids=[]
        for channel in ('Video','Audio'):
            row=self.channel(self.key,'send',id='note',text='Read by all crew',channel=channel)
            ids.append(row['message']['seq'])
            self.notice(self.key,'pin',destination=channel,seq=ids[-1],required=False)
        self.config(op='assign',id=tech['id'],channels=['Video'])
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'received',seq=ids)
        self.assertFalse(self.notice(tech['key'])['pins'][0]['delivered'])
        with self.assertRaises(server.Problem):
            self.notice(tech['key'],'confirm',seq=ids[0])
        self.assertFalse(self.notice(tech['key'])['pins'][0]['delivered'])
        self.notice(tech['key'],'received',seq=ids[:1])
        self.assertTrue(self.notice(tech['key'])['pins'][0]['delivered'])
        self.notice(self.key,'remove',seq=ids[0])
        self.assertEqual(self.notice(tech['key'])['pins'],[])

    def test_handoff_preserves_notes_when_an_unrelated_channel_is_removed(self):
        tech,new = self.field(),self.grant('technician')
        self.config(op='assign',id=tech['id'],channels=['Audio','Video'])
        mix=dict(strips=[[c,dict(gain=90,pan=0,mute=False,solo=False)] for c in ('Audio','Video')],
                 muted=False,talk=['Audio'],listen=['Video'])
        self.notice(tech['key'],'prepare',mix=mix,note='Return headset to video')
        snapshot=next(a for a in self.config(detail64=True)['accounts'] if a['id']==tech['id'])['brief']
        self.config(op='handoff',id=tech['id'],target=new['id'],snapshot=snapshot['id'])
        self.config(op='remove',name='Lighting')
        self.assertEqual(self.notice(new['key'])['handoff']['mix'],mix)
        self.config(op='remove',name='Audio')
        self.assertEqual(self.notice(new['key'])['handoff']['mix']['talk'],[])
        self.assertEqual(self.notice(new['key'])['handoff']['note'],'Return headset to video')
