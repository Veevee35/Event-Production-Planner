"""Second pass-through listener and offline, explicitly fenced witness recovery."""
import argparse
import contextlib
import http.client
import json
import os
from pathlib import Path
import sqlite3
import ssl
import sys
import threading
import time
from urllib.parse import urlsplit
import cluster


class Route:
    """Cache only the unexpired portion of the witness's grant."""
    def __init__(self, origin, token, nodes, ca=None):
        url = urlsplit(origin)
        if (not (url.scheme == 'https' or (url.scheme == 'http' and url.hostname == '127.0.0.1'))
                or not url.hostname or url.username or url.password or url.path not in ('','/') or url.query or url.fragment):
            raise ValueError('Use the HTTPS witness origin.')
        self.nodes, self.token = nodes, token
        self.tls = ssl.create_default_context(cafile=ca) if url.scheme == 'https' else None
        self.address = (url.hostname, url.port or (443 if self.tls else 80))
        self.last = None
        self.source = None
        self.seq = -1
        self.stop = threading.Event()

    def refresh(self):
        start = time.monotonic()
        conn = (http.client.HTTPSConnection(*self.address, context=self.tls, timeout=2)
                if self.tls else http.client.HTTPConnection(*self.address, timeout=2))
        try:
            conn.request('POST', '/gateway', b'', {'Authorization':'Bearer '+self.token})
            res = conn.getresponse()
            if res.status != 200:
                raise ValueError('Control endpoint rejected gateway.')
            row = json.loads(res.read(2048))
            target = row['worker']
            if (self.source and self.source != row['cluster']) or row['sequence'] < self.seq:
                raise ValueError('Authority changed or moved backward. Review recovery.')
            self.source, self.seq = row['cluster'], row['sequence']
            self.last = (start+min(float(row['lease']),1.5),target) if target in self.nodes else None
        finally:
            conn.close()

    def current(self):
        row = self.last
        return (row[1],None) if row and row[0] > time.monotonic() else None

    def follow(self):
        old = None
        while not self.stop.is_set():
            try:
                self.refresh()
                state = self.current()
            except (OSError, http.client.HTTPException, ValueError, KeyError, TypeError):
                self.last = None
                state = 'Authority unavailable. Routing paused.'
            if state != old:
                print('Route',state,'sequence',self.seq,flush=True)
                old = state
            self.stop.wait(.45)


def inspect(db):
    row = cluster.identity(db)
    if (not row or row[2] not in ('witness','worker-a','worker-b')
            or db.execute('PRAGMA integrity_check').fetchall() != [('ok',)]
            or db.execute('PRAGMA foreign_key_check').fetchone()):
        raise ValueError('Unusable recovery source.')
    cluster.schema(db)
    return row


def recover(files, out=None, expected=None):
    """Lock every provided local copy for the entire comparison and export."""
    paths = sorted({f.resolve(strict=True) for f in files})
    with contextlib.ExitStack() as stack:
        versions = []
        for path in paths:
            stack.enter_context(cluster.service_lock(path))
            db = stack.enter_context(contextlib.closing(sqlite3.connect(path.as_uri()+'?mode=ro',uri=True)))
            db.execute('BEGIN')
            key,seq,role = inspect(db)
            versions.append((seq,role,key,db))
            print(path.name,role,'sequence',seq, 'cluster', key)
        if not versions or len({v[2] for v in versions}) != 1:
            raise ValueError('Supply copies of a single cluster.')
        seq,role,key,src = max(versions,key=lambda v:(v[0],v[1]=='witness'))
        if out is None:
            return seq
        if expected != seq or any(Path(str(out)+s).exists() for s in ('','-wal','-shm','-journal')):
            raise ValueError('Review the highest sequence and specify a fresh output file.')
        # Never overwrite, auto-promote or modify a candidate database.
        with os.fdopen(os.open(out, os.O_CREAT|os.O_WRONLY|os.O_EXCL, 0o600),'wb'):
            pass
        try:
            with contextlib.closing(sqlite3.connect(out)) as dest:
                src.backup(dest)
                dest.execute("UPDATE epp_cluster SET owner='witness'")
                dest.execute('DELETE FROM epp_log')
                dest.commit()
                if inspect(dest) != (key,seq,'witness'):
                    raise ValueError('Recovery verification failed.')
                dest.execute('PRAGMA wal_checkpoint(TRUNCATE)')
        except Exception:
            out.unlink(missing_ok=True)
            raise
        print('Verified offline witness at sequence',seq,'from',role)
        return seq


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command',required=True)
    for cmd in ('compare','recover'):
        p = sub.add_parser(cmd)
        p.add_argument('copies',type=Path,nargs='+')
        if cmd=='recover':
            p.add_argument('--out',required=True,type=Path)
            p.add_argument('--sequence',required=True,type=int)
            p.add_argument('--old-site-fenced',action='store_true',required=True)
    listener = sub.add_parser('serve')
    listener.add_argument('--bind',default='127.0.0.1')
    listener.add_argument('--port',default=8791,type=int)
    listener.add_argument('--gateway-token',type=Path,required=True)
    listener.add_argument('--witness',required=True)
    listener.add_argument('--ca')
    listener.add_argument('--node-a',required=True)
    listener.add_argument('--node-b',required=True)
    a = parser.parse_args()
    if a.command!='serve':
        return recover(a.copies,getattr(a,'out',None),getattr(a,'sequence',None))
    nodes = dict(a=cluster.endpoint(a.node_a),b=cluster.endpoint(a.node_b))
    if nodes['a']==nodes['b'] or (a.bind!='127.0.0.1' and not a.witness.startswith('https://')):
        parser.error('Use two separate workers and HTTPS for remote deployments.')
    route = Route(a.witness,cluster.secret_file(a.gateway_token),nodes,a.ca)
    route.refresh()
    with cluster.Gateway((a.bind,a.port),route) as service:
        threading.Thread(target=route.follow,daemon=True).start()
        try:
            service.serve_forever()
        finally:
            route.stop.set()


if __name__=='__main__':
    try:
        main()
    except (ValueError,OSError,sqlite3.Error) as exc:
        sys.exit(str(exc))
