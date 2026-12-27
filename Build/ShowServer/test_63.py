import contextlib
import json
from pathlib import Path
import secrets
import shutil
import sqlite3
import tempfile
import unittest
import cluster
import gateway63
import server
import soak63
import test_server
import test_resilience


class SecondGateway(unittest.TestCase):
    setUp=test_resilience.ClusterTests.setUp
    start=test_resilience.ClusterTests.start
    wait=test_resilience.ClusterTests.wait
    api=test_resilience.ClusterTests.api

    def test_independent_pass_through(self):
        token=secrets.token_urlsafe(32)
        self.witness.gateway_key=token
        route=gateway63.Route(self.url,token,self.nodes,self.cert)
        route.refresh()
        self.assertEqual(route.current()[0],'a')
        alternate=cluster.Gateway(('127.0.0.1',0),route)
        self.start(alternate,False)
        self.api('seed',db=test_server.studio(),tag='0')
        self.front.shutdown()
        self.assertEqual(self.api('load',host=alternate)['db']['shows'][0]['id'],'set')
        self.api('save',host=alternate,tag='1',db=test_server.studio())
        route.refresh()
        self.assertEqual(route.seq,self.witness.seq)
        route.last=(0,'a')
        self.assertIsNone(route.current())
        with self.assertRaises(ValueError):
            gateway63.Route(self.url,self.secret,self.nodes,self.cert).refresh()


class Recovery(unittest.TestCase):
    def test_highest_offline_sequence_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            a,b,c,out=[Path(tmp)/file for file in ('a','b','c','target')]
            for path in a,c:
                server.init(path,'Test')
                cluster.Witness(path,{},'abc').db.close()
            shutil.copyfile(a,b)
            with contextlib.closing(sqlite3.connect(b)) as db:
                db.execute("UPDATE epp_cluster SET owner='worker-b',seq=7")
                db.commit()
            self.assertEqual(gateway63.recover([a,b]),7)
            with self.assertRaises(ValueError):
                gateway63.recover([a,b],out,6)
            with self.assertRaises(ValueError):
                gateway63.recover([a,c],out,7)
            self.assertFalse(out.exists())
            with cluster.service_lock(b),self.assertRaises(sqlite3.OperationalError):
                gateway63.recover([b])
            gateway63.recover([b,a],out,7)
            with contextlib.closing(sqlite3.connect(out)) as db:
                self.assertEqual(cluster.identity(db)[1:],(7,'witness'))
            with self.assertRaises(ValueError):
                gateway63.recover([b],out,7)

    def test_regression(self):
        self.assertEqual(soak63.compare({'voice':{'p95Ms':12}},{'voice':{'p95Ms':10}},25),[])
        self.assertTrue(soak63.compare({'voice':{'p95Ms':15}},{'voice':{'p95Ms':10}},25))


class Companion(unittest.TestCase):
    setUp=test_server.Cases.setUp
    run_as=test_server.Cases.run_as
    grant=test_server.Cases.grant

    def test_scope_and_projection(self):
        data=self.run_as('companion',show='set')
        self.assertEqual(len(data['shows']),2)
        self.assertNotIn('private labor cost',json.dumps(data))
        self.assertEqual(data['items'][0]['key'],'led')
        for role in ('client','technician','warehouse'):
            key=self.grant(role)['key']
            with self.assertRaises(Exception) as problem:
                self.run_as('companion',key,show='other')
            self.assertIn('Planner access',str(problem.exception))

    def test_station_health_is_ephemeral_and_only_admin(self):
        with server.ProductionServer(('127.0.0.1',0),server.Handler) as host:
            host.database=self.path
            key=self.grant('planner')['key']
            for uid in ('a','b'):
                self.run_as('station',key,station={'id':uid*36,'rtt':72,'gpuMs':18.2,'missing':3,'private':'secret'})
            report=self.run_as('health')['stations']
            self.assertEqual(len(report),2)
            self.assertNotIn('secret',json.dumps(report))
            with self.assertRaises(Exception) as problem:
                self.run_as('health',key)
            self.assertIn('Administrator',str(problem.exception))
