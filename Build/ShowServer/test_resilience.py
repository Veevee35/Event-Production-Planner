"""Isolated local rehearsal using a real gateway, witness and two server instances."""
import contextlib
import http.client
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess
import sys
import ssl
import tempfile
import threading
import time
import unittest

import cluster
import server
from test_server import studio


class ClusterTests(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder=Path(tmp.name)
        self.primary=self.folder/'ops.sqlite3'
        self.key=server.init(self.primary,'Show caller')
        server.upgrade(self.primary)
        self.secret=secrets.token_urlsafe(32)
        self.nodes={}
        self.hosts={}
        self.workers={}
        self.cert=os.environ.get('PLANNER_TEST_CERT')
        self.ca=ssl.create_default_context(cafile=self.cert) if self.cert else None
        self.witness=cluster.Witness(self.primary,self.nodes,self.secret)
        self.addCleanup(self.witness.db.close)
        self.control=server.ThreadingHTTPServer(('127.0.0.1',0),cluster.Control)
        self.control.witness=self.witness
        self.start(self.control)
        self.url=('https' if self.cert else 'http')+'://127.0.0.1:'+str(self.control.server_port)
        for name in ('a','b'):
            host=server.ProductionServer(('127.0.0.1',0),server.Handler)
            self.hosts[name]=host
            self.nodes[name]=host.server_address
            worker=cluster.Replica(self.folder/(name+'.db'),name,self.url,self.secret,server._writer,self.cert)
            self.addCleanup(worker.close)
            host.database=worker.path
            self.workers[name]=host.monitor.replica=worker
            self.start(host)
            worker.thread.start()
            if name=='a':
                self.wait(worker.ready)
        self.front=cluster.Gateway(('127.0.0.1',0),self.witness)
        self.start(self.front,False)

    def start(self,srv,tls=True):
        if tls and self.cert:
            ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(self.cert,os.environ['PLANNER_TEST_KEY'])
            srv.socket=ctx.wrap_socket(srv.socket,server_side=True,do_handshake_on_connect=False)
        thread=threading.Thread(target=srv.serve_forever,args=(.02,))
        thread.start()
        self.addCleanup(srv.server_close)
        self.addCleanup(thread.join)
        self.addCleanup(srv.shutdown)

    def wait(self,ready):
        end=time.monotonic()+9
        while not ready():
            if time.monotonic()>end:
                self.fail('Timed out waiting for worker synchronization.')
            time.sleep(.04)

    def api(self,action,expect=200,key=None,host=None,**kw):
        endpoint=(host or self.front).server_address
        conn=(http.client.HTTPSConnection(*endpoint,timeout=6,context=self.ca) if self.ca
              else http.client.HTTPConnection(*endpoint,timeout=6))
        with contextlib.closing(conn):
            conn.request('POST','/api',json.dumps(dict(action=action,**kw)),{'Content-Type':'application/json',
                         'Authorization':'Bearer '+(key or self.key)})
            r=conn.getresponse()
            payload=json.loads(r.read())
            self.assertEqual(r.status,expect,payload)
            return payload

    def test_active_standby_fencing_and_committed_recovery(self):
        a,b=self.workers['a'],self.workers['b']
        self.api('login',host=self.hosts['b'],expect=503)
        version=self.api('seed',db=studio(),tag='0')
        for i in range(14):
            version=self.api('save',**version,changes=[[['shows',0,'name'],'Stage '+str(i)]])
        op=self.api('grant',name='Stage',role='planner',days=1)
        self.api('intercom',op='assign',show='set',id=op['id'],channels=['Audio'],version=0)
        self.api('live',op='station',show='set',department='Stage')
        server.channel_api(a.path,self.key,dict(mode='direct',show='set',peer=op['id'],id='msg',text='Private'))
        server.channel_api(a.path,self.key,dict(mode='send',channel='Audio',show='set',id='call',text='Standby'))
        self.wait(lambda:b.sequence==self.witness.seq)
        self.api('health',key=op['key'],expect=403)
        result=self.api('health',clientRtt=55)
        self.assertGreater(result['dbBytes'],0)
        self.assertEqual(result['cluster']['node'],'a')
        self.assertTrue(any(u.get('rttMs')==55 for u in result['users']))
        self.assertNotIn('Private',str(result))
        self.assertNotIn(op['key'],str(result))
        with self.assertRaises(ValueError):
            self.witness.commit('b',b.instance,b.cluster,b.sequence,b'')
        started=time.monotonic()
        a.close()
        self.hosts['a'].shutdown()
        self.wait(b.ready)
        returned=self.api('load',delta=1)
        elapsed=time.monotonic()-started
        self.assertLess(elapsed,10)
        self.assertEqual(returned['tag'],version['tag'])
        self.assertEqual(returned['ticket'],version['ticket'])
        self.assertEqual(returned['db']['shows'][0]['name'],'Stage 13')
        self.assertEqual(self.api('health')['cluster']['node'],'b')
        self.assertTrue(self.api('live',op='poll',show='set')['stations'])
        self.assertEqual(server.channel_api(b.path,op['key'],dict(mode='thread',show='set',
            peer=self.api('login')['user']['id']))['messages'][0]['text'],'Private')
        self.assertEqual(server.channel_api(b.path,op['key'],dict(mode='join',show='set'))['messages'][0]['text'],'Standby')
        self.api('save',**version,changes=[[['shows',0,'name'],'After failover']])
        with self.assertRaises(ValueError):
            self.witness.commit('a',a.instance,a.cluster,a.sequence,b'')
        with server.connection(self.primary) as db:
            self.assertEqual(server.latest(db)['shows'][0]['name'],'After failover')
            self.assertEqual(db.execute('PRAGMA integrity_check').fetchone()[0],'ok')
        print('Promotion through stable gateway %.2f s, acknowledged changes recovered.'%elapsed)

    def test_rejected_commit_rolls_back_and_catches_up(self):
        a,b=self.workers['a'],self.workers['b']
        self.api('seed',db=studio(),tag='0')
        with server._writer:
            self.witness.expires=0
            self.witness.leader=('b',b.instance)
            self.witness.expires=time.monotonic()+cluster.LEASE
        self.api('save',host=self.hosts['a'],tag='1',db=studio(),expect=503)
        self.wait(b.ready)
        self.assertEqual(self.api('poll')['tag'],'1')
        self.api('save',tag='1',db=studio())
        self.wait(lambda:a.sequence==self.witness.seq)
        self.assertFalse(a.ready())
        with server.connection(a.path) as db:
            self.assertEqual(db.execute('SELECT max(version) FROM document').fetchone()[0],2)

    def test_snapshot_fallback_and_mismatched_paths(self):
        with self.assertRaises(ValueError):
            cluster.Replica(self.primary,'b',self.url,self.secret,server._writer,self.cert)
        with self.assertRaises(ValueError):
            cluster.Replica(self.folder/'foreign.db','b',self.url,'wrong',server._writer,self.cert)
        a,b=self.workers['a'],self.workers['b']
        b.close()
        self.api('seed',db=studio(),tag='0')
        # Seeding also schedules a separate incident commit. Wait for the live
        # service to publish it before comparing a stopped worker with its peer.
        self.wait(lambda:any(e['kind']=='seed' for e in self.api('network65',op='history')['events']))
        with server._writer:
            self.witness.db.execute('DELETE FROM epp_log')
            self.assertLess(b.sequence,a.sequence)
            self.assertTrue(b.pulse())  # Missing deltas must trigger snapshot recovery.
            self.assertEqual(a.sequence,b.sequence)
            self.assertEqual(b.sequence,self.witness.seq)
        with server.connection(b.path) as db:
            self.assertEqual(server.latest(db),studio())
            self.assertEqual(db.execute("SELECT count(*) FROM incident65 WHERE kind='seed'").fetchone()[0],1)


class ProcessTests(unittest.TestCase):
    def test_abrupt_process_loss_and_rejoin(self):
        # Kill only the isolated child we created. Real CLI workers use
        # separate processes and locks, with no shared Python state.
        with tempfile.TemporaryDirectory() as td,contextlib.ExitStack() as stack:
            work=Path(td)
            program=[sys.executable,'-B',str(Path(server.__file__).resolve())]
            def cli(*args):
                # Provision the disposable witness and pairing file before measuring
                # recovery. A cold interpreter can take >10s during a native build.
                timeout = 30 if args[0] in ('init', 'pair') else 10
                return subprocess.check_output([*program,*args],cwd=work,text=True,timeout=timeout).strip()
            with contextlib.ExitStack() as sockets:
                ports=[]
                for _ in range(4):
                    s=sockets.enter_context(socket.socket())
                    s.bind(('127.0.0.1',0))
                    ports.append(str(s.getsockname()[1]))
                front,control,a,b=ports
            cert=os.environ.get('PLANNER_TEST_CERT')
            tls=['--cert',cert,'--key',os.environ['PLANNER_TEST_KEY']] if cert else []
            ca=['--ca',cert] if cert else []
            origin=('https' if cert else 'http')+'://127.0.0.1:'+control
            context=ssl.create_default_context(cafile=cert) if cert else None
            key=cli('init','--db','witness.db').splitlines()[-1]
            cli('pair','--token-file','workers.key')
            def launch(*args):
                child=subprocess.Popen([*program,*args,*tls,'--token-file','workers.key'],
                                       cwd=work,stdout=subprocess.DEVNULL)
                def stop():
                    if child.poll() is None:
                        child.terminate()
                        child.wait(timeout=6)
                stack.callback(stop)
                return child
            def wait(probe,process):
                start=time.monotonic()
                while time.monotonic()-start<9.8:
                    self.assertIsNone(process.poll())
                    try:
                        if probe():
                            return time.monotonic()-start
                    except (OSError,http.client.HTTPException):
                        pass
                    time.sleep(.08)
                self.fail('Timed out contacting the worker through the stable endpoint.')
            def check_control():
                with socket.create_connection(('127.0.0.1',int(control)),timeout=.5):
                    return True
            def call(action,**req):
                args=('127.0.0.1',int(front))
                client=(http.client.HTTPSConnection(*args,timeout=1,context=context) if cert
                        else http.client.HTTPConnection(*args,timeout=1))
                with contextlib.closing(client):
                    client.request('POST','/api',json.dumps(dict(action=action,**req)),
                                   {'Content-Type':'application/json','Authorization':'Bearer '+key})
                    response=client.getresponse()
                    if response.status==503:
                        return {}
                    self.assertEqual(response.status,200)
                    return json.loads(response.read())
            witness=launch('witness','--db','witness.db','--port',control,'--public-port',front,
                           '--node-a','127.0.0.1:'+a,'--node-b','127.0.0.1:'+b)
            wait(check_control,witness)
            def worker(name,port):
                return launch('serve','--db',name+'.db','--port',port,'--node',name,'--witness',origin,*ca)
            first=worker('a',a)
            wait(lambda:call('health').get('cluster',{}).get('node')=='a',first)
            version=call('seed',tag='0',db=studio())
            second=worker('b',b)
            wait(lambda:call('health').get('cluster',{}).get('peerOnline'),second)
            final=call('save',**version,changes=[[['shows',0,'name'],'Final before loss']])
            first.kill()
            first.wait(timeout=5)
            outage=wait(lambda:call('health').get('cluster',{}).get('node')=='b',second)
            self.assertEqual(call('load')['db']['shows'][0]['name'],'Final before loss')
            call('save',**final,changes=[[['shows',0,'name'],'Written during outage']])
            restarted=worker('a',a)
            wait(lambda:call('health').get('cluster',{}).get('peerOnline') and
                 call('health')['cluster']['lag']==0,restarted)
            cli('backup','--db','witness.db','--out','recovered.db')
            with server.connection(work/'recovered.db') as db:
                self.assertIsNone(cluster.identity(db))
                self.assertEqual(server.latest(db)['shows'][0]['name'],'Written during outage')
            self.assertEqual(call('health')['cluster']['node'],'b')
            print('Active worker process killed, standby served through the gateway in %.2f s.'%outage)


if __name__=='__main__':
    unittest.main()
