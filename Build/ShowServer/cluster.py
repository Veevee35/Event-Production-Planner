"""Optional three-host failover for Planner.

Workers use normal SQLite transactions. Temporary triggers collect only changed
row IDs. The independent witness commits the corresponding final rows and its
monotonic sequence in one durable transaction before an operator gets an ACK.
A standby can lead only at the witness's authoritative sequence. Clients use
the witness's stable, TLS pass-through port for HTTP and WebSockets.
"""
import base64
import contextlib
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import secrets
import select
import shutil
import socket
import socketserver
import sqlite3
import ssl
import tempfile
import threading
import time
from urllib.parse import urlsplit
import zlib

LEASE = 4.0
PULSE = .45
MAX_COMMIT = 256 * 1024 * 1024
STATE = """
CREATE TABLE IF NOT EXISTS epp_cluster(
    singleton INTEGER PRIMARY KEY CHECK(singleton=1), cluster TEXT, seq INTEGER, owner TEXT);
CREATE TABLE IF NOT EXISTS epp_log(seq INTEGER PRIMARY KEY, payload BLOB);
"""


def encode(obj):
    return json.dumps(obj, ensure_ascii=False, allow_nan=False, separators=(',',':')).encode()


def identity(db):
    if not db.execute("SELECT 1 FROM sqlite_master WHERE name='epp_cluster'").fetchone():
        return None
    return db.execute('SELECT cluster,seq,owner FROM epp_cluster WHERE singleton=1').fetchone()


def schema(db):
    tables = {}
    for (table,) in db.execute("SELECT name FROM sqlite_master WHERE type='table'"):
        if table.startswith(('sqlite_','epp_')):
            continue
        if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',table):
            raise ValueError('Unsupported database table.')
        columns = [row[1] for row in db.execute(f'PRAGMA table_info("{table}")')]
        if not all(re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',name) for name in columns):
            raise ValueError('Unsupported column.')
        tables[table] = ','.join('"'+column+'"' for column in columns)
    return tables


def changes(db, tables):
    changed = {}
    for (table,) in db.execute('SELECT DISTINCT tbl FROM temp.epp_dirty'):
        if table not in tables:
            raise ValueError('Invalid change.')
        rows = [row[0] for row in db.execute('SELECT id FROM temp.epp_dirty WHERE tbl=?',(table,))]
        values = [tuple(row) for row in db.execute(
            f'SELECT rowid,* FROM "{table}" WHERE rowid IN (SELECT id FROM temp.epp_dirty WHERE tbl=?)',
            (table,))]
        changed[table] = (rows,values)
    db.execute('DELETE FROM temp.epp_dirty')
    return changed


def apply(db, tables, seq, payload):
    # No code or SQL is accepted over the control link. Column counts and
    # names come solely from the local installation's schema.
    expanded=zlib.decompressobj()
    raw=expanded.decompress(payload,MAX_COMMIT)
    if not expanded.eof or expanded.unused_data or len(raw)>=MAX_COMMIT:
        raise ValueError('Invalid or oversized cluster record.')
    data=json.loads(raw)
    for table,(rows,values) in data.items():
        if table not in tables:
            raise ValueError('Unexpected table. Install matching kits.')
        db.executemany(f'DELETE FROM "{table}" WHERE rowid=?', ((row,) for row in rows))
        if values:
            places = ','.join(['?']*(tables[table].count(',')+2))
            db.executemany(f'INSERT INTO "{table}"(rowid,{tables[table]}) VALUES ({places})',values)
    if db.execute('UPDATE epp_cluster SET seq=? WHERE seq=?',(seq,seq-1)).rowcount!=1:
        raise ValueError('Stale sequence.')


class Witness:
    """Own the only lease clock and the only durable write authority."""
    def __init__(self,path,nodes,secret):
        self.path,self.nodes,self.secret = path,nodes,secret
        self.lock = threading.Lock()
        self.leader = None
        self.expires = 0
        self.seen = {}
        self.db = sqlite3.connect(path,check_same_thread=False, isolation_level=None)
        self.db.execute('PRAGMA synchronous=FULL')
        self.db.executescript(STATE)
        self.db.execute("INSERT OR IGNORE INTO epp_cluster VALUES (1,?,0,'witness')",(secrets.token_hex(16),))
        self.cluster,self.seq,owner = identity(self.db)
        if owner!='witness':
            self.db.close()
            raise ValueError('Select the witness database, never a worker cache.')
        self.tables = schema(self.db)

    def current(self):
        return self.leader if time.monotonic()<self.expires else None

    def pulse(self, node, instance, cluster, seq):
        with self.lock:
            if cluster!=self.cluster or seq>self.seq or seq<0:
                raise ValueError('Different or newer cluster.')
            now=time.monotonic()
            self.seen[node]=(now,seq)
            if seq<self.seq:
                records=[]
                size=0
                for index,payload in self.db.execute(
                        'SELECT seq,payload FROM epp_log WHERE seq>? ORDER BY seq LIMIT 32',(seq,)):
                    if index!=seq+len(records)+1:
                        break
                    records.append(base64.b64encode(payload).decode())
                    size+=len(payload)
                    if size>=2*1024*1024:
                        break
                return dict(sync=records,bootstrap=not records)
            if self.current() is None or self.leader==(node,instance):
                self.leader = node,instance
                self.expires = now+LEASE
            other = 'b' if node=='a' else 'a'
            last,version=self.seen.get(other,(-LEASE,0))
            return dict(active=self.leader==(node,instance),peerOnline=now-last<LEASE,
                        lag=self.seq-version)

    def commit(self,node,instance,cluster,seq,payload):
        with self.lock:
            if self.current()!=(node,instance) or cluster!=self.cluster or self.seq!=seq:
                raise ValueError('No write lease.')
            with self.db as db:
                db.execute('BEGIN IMMEDIATE')
                apply(db,self.tables,seq+1,payload)
                db.execute('INSERT INTO epp_log VALUES (?,?)',(seq+1,payload))
                # A node too far behind reboots from a consistent snapshot.
                db.execute('DELETE FROM epp_log WHERE seq<=?',(seq-256,))
                if seq%16==0:
                    db.execute('DELETE FROM epp_log WHERE seq IN (SELECT seq FROM '
                               '(SELECT seq,sum(length(payload)) OVER (ORDER BY seq DESC) bytes '
                               'FROM epp_log) WHERE bytes>?)',(64*1024*1024,))
            self.seq+=1
            return dict(seq=self.seq)

    def backup(self,path):
        with contextlib.closing(sqlite3.connect(self.path)) as src,contextlib.closing(sqlite3.connect(path)) as dst:
            src.backup(dst)
            dst.execute('PRAGMA journal_mode=DELETE')
            dst.execute('DELETE FROM epp_log')
            dst.commit()


class Control(BaseHTTPRequestHandler):
    protocol_version='HTTP/1.1'
    disable_nagle_algorithm=True

    def log_message(self,*args):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(20)

    def do_POST(self):
        witness=self.server.witness
        try:
            size=int(self.headers['Content-Length'])
            if self.path == '/gateway' and size == 0 and not self.headers.get('Transfer-Encoding'):
                token = getattr(witness, 'gateway_key', None)
                if not token or not secrets.compare_digest(self.headers.get('Authorization',''), 'Bearer '+token):
                    raise ValueError('Gateway access denied.')
                with witness.lock:
                    active = witness.current()
                    raw = encode(dict(worker=active[0] if active else None, sequence=witness.seq,
                                      cluster=witness.cluster, lease=max(0, witness.expires-time.monotonic())))
                self.send_response(200)
                self.send_header('Content-Type','application/json')
                self.send_header('Cache-Control','no-store')
                self.send_header('Content-Length',str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            if not secrets.compare_digest(self.headers.get('Authorization',''),'Bearer '+witness.secret):
                raise ValueError('Unauthorized worker.')
            if self.headers.get('Transfer-Encoding') or not 0<=size<=MAX_COMMIT:
                raise ValueError('Invalid transfer.')
            node=self.headers['X-Node']
            instance=self.headers['X-Instance']
            if node not in witness.nodes or not re.fullmatch('[a-f0-9]{32}',instance):
                raise ValueError('Unknown worker.')
            if self.path=='/snapshot' and not size:
                with tempfile.TemporaryDirectory() as work:
                    path=Path(work)/'snapshot.db'
                    witness.backup(path)
                    self.send_response(200)
                    self.send_header('Content-Length',str(path.stat().st_size))
                    self.send_header('Cache-Control','no-store')
                    self.end_headers()
                    with path.open('rb') as source:
                        shutil.copyfileobj(source,self.wfile,1024*1024)
                return
            cluster=self.headers['X-Cluster']
            cursor=int(self.headers['X-Sequence'])
            if self.path=='/pulse' and not size:
                result=witness.pulse(node,instance,cluster,cursor)
            elif self.path=='/commit' and size:
                payload=self.rfile.read(size)
                if len(payload)!=size:
                    raise ValueError('Incomplete commit.')
                result=witness.commit(node,instance,cluster,cursor,payload)
            else:
                raise ValueError('Invalid command.')
            raw=encode(result)
            self.send_response(200)
            self.send_header('Content-Length',str(len(raw)))
            self.send_header('Cache-Control','no-store')
            self.end_headers()
            self.wfile.write(raw)
        except (KeyError,TypeError,ValueError,zlib.error,sqlite3.Error):
            self.close_connection=True
            self.send_error(409,'Cluster request rejected.')
        except OSError:
            self.close_connection=True


class Relay(socketserver.BaseRequestHandler):
    """Forward encrypted traffic without seeing crew keys or terminating TLS."""
    def handle(self):
        witness=self.server.witness
        leader=witness.current()
        if not leader:
            return
        try:
            with socket.create_connection(witness.nodes[leader[0]],timeout=2) as upstream:
                client=self.request
                for channel in (client,upstream):
                    channel.settimeout(3)
                    channel.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
                while witness.current()==leader:
                    readable,_,_=select.select([client,upstream],[],[],.5)
                    for channel in readable:
                        data=channel.recv(65536)
                        if not data or witness.current()!=leader:
                            return
                        (client if channel is upstream else upstream).sendall(data)
        except OSError:
            return


class Gateway(socketserver.ThreadingTCPServer):
    daemon_threads=True
    request_queue_size=256

    def __init__(self,address,witness):
        self.witness=witness
        self.slots=threading.BoundedSemaphore(256)
        super().__init__(address,Relay)

    def process_request(self,sock,address):
        if not self.slots.acquire(False):
            self.shutdown_request(sock)
            return
        try:
            super().process_request(sock,address)
        except Exception:
            self.slots.release()
            raise

    def process_request_thread(self,sock,address):
        try:
            super().process_request_thread(sock,address)
        finally:
            self.slots.release()


class Replica:
    def __init__(self,path,node,server,secret,writer,ca=None):
        url=urlsplit(server)
        local=url.scheme=='http' and url.hostname=='127.0.0.1'
        if (not (local or url.scheme=='https') or not url.hostname or url.username or url.password
                or url.path not in ('','/') or url.query or url.fragment):
            raise ValueError('Use an HTTPS witness origin or HTTP on 127.0.0.1.')
        self.address=(url.hostname,url.port or (80 if local else 443))
        self.tls=None if local else ssl.create_default_context(cafile=ca)
        self.path,self.node,self.secret,self.writer=path,node,secret,writer
        self.instance=secrets.token_hex(16)
        self.cluster=None
        self.sequence=0
        self.until=0
        self.online=False
        self.lag=0
        self.commit_ms=None
        self.session=None
        self.stopped=threading.Event()
        self.thread=threading.Thread(target=self.follow,daemon=True)
        if path.exists():
            with contextlib.closing(sqlite3.connect(path)) as db:
                row=identity(db)
                if not row or row[2]!='worker-'+node:
                    raise ValueError('Choose an unused worker path or the matching worker cache.')
                self.cluster,self.sequence=row[:2]
        self.bootstrap()

    def send(self,path,payload=b'',dest=None):
        if self.session is None:
            self.session=(http.client.HTTPSConnection(*self.address,timeout=5,context=self.tls) if self.tls
                          else http.client.HTTPConnection(*self.address,timeout=5))
        try:
            headers={'X-Node':self.node,'X-Instance':self.instance,'X-Cluster':self.cluster or '',
                     'X-Sequence':str(self.sequence),'Authorization':'Bearer '+self.secret}
            self.session.request('POST','/'+path,payload,headers)
            response=self.session.getresponse()
            if response.status!=200:
                raise ValueError('Witness rejected the worker or revision. Verify the token and cluster.')
            if dest:
                with dest.open('xb') as target:
                    shutil.copyfileobj(response,target,1024*1024)
                if dest.stat().st_size!=int(response.getheader('Content-Length')):
                    raise ValueError('Incomplete snapshot.')
                return
            return json.loads(response.read())
        except Exception:
            self.session.close()
            self.session=None
            raise

    def bootstrap(self):
        self.fence()
        self.path.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=self.path.parent) as work:
            snapshot=Path(work)/'copy.db'
            self.send('snapshot',dest=snapshot)
            with contextlib.closing(sqlite3.connect(snapshot)) as src:
                row=identity(src)
                if (not row or row[2]!='witness' or self.cluster and
                        (row[0]!=self.cluster or row[1]<self.sequence)):
                    raise ValueError('Refusing to overwrite a different or newer worker copy.')
                if src.execute('PRAGMA quick_check').fetchone()[0]!='ok':
                    raise ValueError('Invalid snapshot.')
                self.cluster,self.sequence=row[:2]
                self.tables=schema(src)
                src.execute('UPDATE epp_cluster SET owner=?',('worker-'+self.node,))
                src.commit()
                with contextlib.closing(sqlite3.connect(self.path)) as dest:
                    src.backup(dest)
                    dest.execute('PRAGMA journal_mode=WAL')

    def prepare(self,db):
        db.execute('PRAGMA recursive_triggers=ON')
        db.execute('CREATE TEMP TABLE epp_dirty(tbl TEXT,id INTEGER,PRIMARY KEY(tbl,id))')
        for name in self.tables:
            for event,op in [('INSERT','new'),('UPDATE','new'),('DELETE','old')]:
                db.execute(f"""CREATE TEMP TRIGGER "{name}_{event}" AFTER {event} ON main."{name}"
                    BEGIN INSERT OR IGNORE INTO epp_dirty VALUES ('{name}',{op}.rowid); END""")

    def fence(self):
        self.until=0

    def ready(self):
        return time.monotonic()<self.until

    def status(self):
        return dict(node=self.node,sequence=self.sequence,peerOnline=self.online,
                    lag=self.lag,commitMs=self.commit_ms)

    def commit(self,db):
        if not self.ready():
            raise ValueError('No active write lease.')
        dirty=changes(db,self.tables)
        if not dirty:
            return
        mark=time.monotonic()
        payload=zlib.compress(encode(dirty),1)
        result=self.send('commit',payload)
        seq=result['seq']
        if seq!=self.sequence+1 or db.execute(
                'UPDATE epp_cluster SET seq=? WHERE seq=?',(seq,self.sequence)).rowcount!=1:
            raise ValueError('Wrong commit order.')
        db.commit()
        self.commit_ms=round(1000*(time.monotonic()-mark),1)
        self.sequence=seq
        self.lag+=1

    def pulse(self):
        start=time.monotonic()
        reply=self.send('pulse')
        if reply.get('bootstrap'):
            self.bootstrap()
            return True
        if 'sync' in reply:
            self.fence()
            with contextlib.closing(sqlite3.connect(self.path,isolation_level=None)) as db,db:
                db.execute('BEGIN IMMEDIATE')
                cursor=self.sequence
                for payload in reply['sync']:
                    cursor+=1
                    apply(db,self.tables,cursor,base64.b64decode(payload,validate=True))
            self.sequence=cursor
            return True
        self.online,self.lag=reply['peerOnline'],reply['lag']
        self.until=start+LEASE-.5 if reply['active'] else 0
        return False

    def follow(self):
        while not self.stopped.is_set():
            try:
                with self.writer:
                    if self.pulse():
                        continue
            except (OSError,ValueError,sqlite3.Error,http.client.HTTPException,zlib.error):
                self.fence()
            self.stopped.wait(PULSE)

    def close(self):
        self.stopped.set()
        self.fence()
        if self.thread.is_alive():
            self.thread.join(7)
        if self.session:
            self.session.close()
        self.fence()


@contextlib.contextmanager
def service_lock(path):
    # One server role per local database. A crash releases the OS-owned lock
    # without relying on a clock, PID check or manual lock file deletion.
    path.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
    with contextlib.closing(sqlite3.connect(str(path)+'.service-lock',timeout=0)) as lock:
        lock.execute('BEGIN EXCLUSIVE')
        yield


def endpoint(value):
    host,port=value.rsplit(':',1)
    if not re.fullmatch('[a-zA-Z0-9.-]+',host) or not 1<=int(port)<=65535:
        raise ValueError('Use worker-name:port.')
    return host,int(port)


def secret_file(path):
    if not path:
        raise ValueError('A private --token-file is required.')
    token=path.read_text('ascii').strip()
    if not re.fullmatch('[a-zA-Z0-9_-]{43}',token):
        raise ValueError('Use a token file created by the pair command.')
    return token


def witness_server(args):
    if not (args.node_a and args.node_b):
        raise ValueError('Specify --node-a and --node-b.')
    nodes={'a':endpoint(args.node_a),'b':endpoint(args.node_b)}
    if nodes['a']==nodes['b']:
        raise ValueError('Use distinct worker addresses.')
    service=Witness(args.db,nodes,secret_file(args.token_file))
    if getattr(args,'gateway_token',None):
        service.gateway_key=secret_file(args.gateway_token)
        if service.gateway_key==service.secret:
            raise ValueError('Use a separate gateway token.')
    with ThreadingHTTPServer((args.bind,args.port),Control) as control,Gateway(
            (args.bind,args.public_port),service) as front:
        control.witness=service
        if args.cert:
            tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.minimum_version=ssl.TLSVersion.TLSv1_2
            tls.load_cert_chain(args.cert,args.key)
            control.socket=tls.wrap_socket(control.socket,server_side=True,do_handshake_on_connect=False)
        threading.Thread(target=front.serve_forever,daemon=True).start()
        print('Witness control',args.port,'public pass-through',args.public_port,flush=True)
        try:
            control.serve_forever()
        finally:
            front.shutdown()
            service.db.close()
