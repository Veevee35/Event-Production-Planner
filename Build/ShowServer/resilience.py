"""One bounded SQLite pool and a live, in-memory monitor per production host."""
import contextlib
import os
from pathlib import Path
import sqlite3
import threading
import time
from collections import deque

_hosts = {}


def host(path):
    candidate=Path(path)
    monitor=_hosts.get(candidate.absolute())
    if monitor or not _hosts:
        return monitor
    return _hosts.get(candidate.resolve())


def process_memory():
    """Resident bytes. Missing counters stay unknown, never fabricated."""
    try:
        if os.name == "nt":
            import ctypes as ct
            class Usage(ct.Structure):
                _fields_ = [('cb',ct.c_uint32),('faults',ct.c_uint32),
                            ('peak',ct.c_size_t),('working',ct.c_size_t),
                            ('other',ct.c_size_t * 6)]
            usage = Usage()
            usage.cb = ct.sizeof(usage)
            if ct.windll.psapi.GetProcessMemoryInfo(ct.c_void_p(-1),ct.byref(usage),usage.cb):
                return usage.working
        elif Path('/proc/self/statm').exists():
            return int(Path('/proc/self/statm').read_text().split()[1]) * os.sysconf('SC_PAGE_SIZE')
    except (ValueError, AttributeError, IndexError, OSError):
        pass
    return None


def sample(values):
    if not values:
        return None
    sorted_values = sorted(values)
    return round(sorted_values[(95*len(values)-1)//100], 1)


class Monitor:
    def __init__(self, path):
        self.path = Path(path).resolve()
        self.lock = threading.Lock()
        self.pool = []
        self.closed = False
        self.waiting = self.requests = self.inflight = self.errors = 0
        self.start = self.previous = time.monotonic()
        self.cpu = time.process_time()
        self.io = [0,0]
        self.prior_io = [0,0]
        self.rates = [0,0]
        self.percent = None
        self.history = deque(maxlen=4096)
        self.users = {}
        self.stations = {}
        self.replica = None
        _hosts[self.path] = self

    def meter(self, incoming, outgoing):
        with self.lock:
            self.io[0] += incoming
            self.io[1] += outgoing

    def person(self, user, req):
        # Client-measured round trip is advisory. Never retain keys, messages or show data.
        now = time.monotonic()
        with self.lock:
            if len(self.users) >= 512 and user['id'] not in self.users:
                self.users.pop(min(self.users, key=lambda i:self.users[i]['at']))
            record = self.users.setdefault(user['id'], {})
            record.update(id=user['id'],name=user['name'],role=user['role'],at=now)
            latency = req.get('clientRtt')
            if type(latency) in (int,float) and 0 <= latency <= 120000:
                record['rttMs'] = round(latency)

    @contextlib.contextmanager
    def timed(self, kind):
        start = time.monotonic()
        ok = False
        with self.lock:
            self.inflight += 1
        try:
            yield
            ok = True
        finally:
            end = time.monotonic()
            with self.lock:
                self.requests += 1
                self.inflight -= 1
                self.errors += int(not ok)
                self.history.append((end,kind,1000*(end-start)))

    def close(self):
        if _hosts.get(self.path) is self:
            del _hosts[self.path]
        with self.lock:
            self.closed = True
            while self.pool:
                self.pool.pop().close()

    @contextlib.contextmanager
    def borrow(self):
        # One borrower per handle. Keeping a few handles alive avoids a full
        # open, checkpoint and close for each chat message on Windows.
        with self.lock:
            db = self.pool.pop() if self.pool else None
        if db is None:
            db = sqlite3.connect(self.path, timeout=12, isolation_level=None, check_same_thread=False)
            db.row_factory = sqlite3.Row
            db.execute('PRAGMA cache_size=-2048')
            if self.replica:
                self.replica.prepare(db)
        try:
            yield db
        finally:
            if db.in_transaction:
                db.rollback()
            with self.lock:
                if self.closed or len(self.pool)>=16:
                    db.close()
                else:
                    self.pool.append(db)

    def snapshot(self, db, voice):
        now = time.monotonic()
        with self.lock:
            span = now - self.previous
            if span >= .5:
                cpu = time.process_time()
                self.percent = round(100*(cpu-self.cpu)/span/(os.cpu_count() or 1), 2)
                self.rates = [round((self.io[i]-self.prior_io[i])*8/span) for i in range(2)]
                self.previous, self.cpu, self.prior_io = now, cpu, self.io.copy()
            wall = now-60
            timings = [(group,duration) for at,group,duration in self.history if at >= wall]
            users = {k:dict(id=k,name=v['name'],role=v['role'],age=max(0,int(now-v['at'])),
                            rttMs=v.get('rttMs'),voice=False)
                     for k,v in self.users.items() if now-v['at'] < 30}
            result = dict(cpu=self.percent,requests=self.requests,errors=self.errors,
                          stations=[dict(row,age=int(now-row['at'])) for row in self.stations.values() if now-row['at']<90],
                          uptime=int(now-self.start),inboundBps=self.rates[0],outboundBps=self.rates[1],
                          active=self.inflight,waiting=self.waiting)
        rev=db.execute('SELECT coalesce(max(version),0) FROM document').fetchone()[0]
        for row in result['stations']:
            if row.get('kind')=='Operations':
                row['latest']=rev
        for person in voice['users']:
            user = users.setdefault(person['id'],dict(id=person['id'],name=person['name'],role=person['role']))
            user.update(voice=True,age=0,queued=person.get('queued',0))
        result.update(
            memory=process_memory(),dbBytes=db.execute('PRAGMA page_count').fetchone()[0]*
            db.execute('PRAGMA page_size').fetchone()[0],
            walBytes=wal_size(self.path),users=sorted(users.values(),key=lambda v:v['name'].casefold()),
            queued=voice.get('queued',0),dropped=voice.get('dropped'),connected=voice.get('connected',0),
            httpMs=sample([t for g,t in timings if g=='http']),
            readMs=sample([t for g,t in timings if g=='read']),
            writeMs=sample([t for g,t in timings if g=='write']),
            cluster=self.replica.status() if self.replica else None)
        return result


def wal_size(path):
    try:
        return Path(str(path)+'-wal').stat().st_size
    except OSError:
        return 0


@contextlib.contextmanager
def transaction(path, writing, writer, connection, problem):
    """Queue one writer locally. Cluster changes are durable at the witness before acknowledgment."""
    monitor = host(path)
    if writing and monitor:
        with monitor.lock:
            monitor.waiting += 1
    timer = monitor.timed('write' if writing else 'read') if monitor else contextlib.nullcontext()
    with timer, (writer if writing else contextlib.nullcontext()):
        if writing and monitor:
            with monitor.lock:
                monitor.waiting -= 1
        replica = monitor.replica if monitor else None
        if replica and not replica.ready():
            raise problem('Server switching. Reconnect in a few seconds.',503)
        with (monitor.borrow() if monitor else connection(path)) as db, db:
            db.execute('BEGIN IMMEDIATE' if writing else 'BEGIN')
            yield db
            if writing and replica:
                try:
                    replica.commit(db)
                except Exception as exc:
                    replica.fence()
                    raise problem('Shared storage unavailable. Pending changes will be retried.',503) from exc
