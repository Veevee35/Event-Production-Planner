"""Station qualification, bounded event history and optional UDP path check."""
from collections import deque
from datetime import datetime, timezone
import math
import re
import secrets
import socket
import threading
import time

SCHEMA = """
CREATE TABLE IF NOT EXISTS incident65(
    at TEXT, actor TEXT, category TEXT, kind TEXT, ref TEXT);
"""
CATEGORIES = ('Communications','Sync','Hardware','Operator','Network')
SLOTS = ('Bridge','Surface','A','B')


def stamp():
    return datetime.now(timezone.utc).isoformat(timespec='milliseconds')


def origin(value):
    from urllib.parse import urlsplit
    address = urlsplit(value)
    if not (re.fullmatch(r'[a-zA-Z0-9.-]+(?::[0-9]{1,5})?',address.netloc)
            and (address.scheme=='https' or address.scheme=='http' and address.hostname=='127.0.0.1')
            and not address.path.strip('/') and not address.query and not address.fragment
            and address.port != 0):
        raise ValueError('Use a trusted HTTPS gateway origin or HTTP on 127.0.0.1.')
    default = 443 if address.scheme=='https' else 80
    suffix = '' if address.port in (None,default) else ':'+str(address.port)
    return address.scheme+'://'+address.hostname+suffix


class Recorder:
    """Only short, preselected descriptions. Audio routing never waits for disk I/O."""
    def __init__(self,path,transaction):
        self.path,self.transaction = path,transaction
        self.identity = secrets.token_hex(16)
        self.gateways = []
        self.lock = threading.RLock()
        self.pending = deque(maxlen=2048)
        self.wake = threading.Event()
        self.stopping = threading.Event()
        self.seen,self.slow,self.tests,self.tickets = {},{},{},{}
        self.last,self.run,self.started = {},'',0
        self.port = None
        self.writer = threading.Thread(target=self._run,daemon=True)
        self.writer.start()

    def note(self,user,category,kind,ref='',interval=0):
        actor = user.get('name','') if user else 'Server'
        with self.lock:
            if interval:
                key=(actor,category,kind,ref)
                at=time.monotonic()
                if at-self.last.get(key,-1e9)<interval:
                    return
                if len(self.last)>=1024:
                    self.last.pop(next(iter(self.last)))
                self.last[key]=at
            if self.stopping.is_set():
                return
            self.pending.append((stamp(),actor[:48],category,kind[:96],str(ref)[:32]))
            self.wake.set()

    def _run(self):
        while True:
            self.wake.wait(.8)
            self.wake.clear()
            with self.lock:
                at=time.monotonic()
                for key,(user,when) in list(self.seen.items()):
                    if at-when>key[2]:
                        del self.seen[key]
                        self.note(user,'Hardware' if key[2]<15 else 'Network',
                                  key[0]+' stopped reporting',key[1])
                batch=list(self.pending)
                self.pending.clear()
            if batch:
                try:
                    with self.transaction(self.path,True) as db:
                        self.store(db,batch)
                except Exception:
                    if self.stopping.is_set():
                        break
                    # No lease, disk unavailable or shutting down. Retry as a batch.
                    with self.lock:
                        self.pending.extendleft(reversed(batch))
                    self.stopping.wait(.5)
            with self.lock:
                if self.stopping.is_set() and not self.pending:
                    break

    def close(self):
        self.stopping.set()
        self.wake.set()
        self.writer.join(2)
        if self.port:
            self.udp.close()

    def watch(self,user,kind,ref,timeout):
        if len(self.seen)>=2048:
            self.seen.pop(next(iter(self.seen)))
        self.seen[(kind,ref,timeout)]=({'name':user['name']},time.monotonic())

    def heartbeat(self,user,req,rev):
        s=req.get('station')
        if not isinstance(s,dict) or not isinstance(s.get('id'),str) or not re.fullmatch('[a-f0-9-]{36}',s['id']):
            return {}
        ref=s['id'][:6]
        with self.lock:
            self.watch(user,'Station',ref,22)
            delay=req.get('clientRtt')
            local=s.get('revision')
            if type(delay) in (int,float) and 250<delay<=120000:
                self.note(user,'Network','Station RTT above 250 ms',ref,30)
            stale=s.get('kind')=='Operations' and type(local) is int and local<rev
            if stale and len(self.slow)<2048:
                start=self.slow.setdefault(ref,time.monotonic())
                if time.monotonic()-start>10:
                    self.note(user,'Sync',f'Station behind by {rev-local} revisions',ref,30)
            elif not stale and time.monotonic()-self.slow.pop(ref,time.monotonic())>10:
                self.note(user,'Sync','Revision caught up',ref)
            if time.monotonic()-self.started<60 and self.run:
                return {'test65':self.run}
        return {}

    @staticmethod
    def store(db,batch):
        db.executemany('INSERT INTO incident65 VALUES (?,?,?,?,?)',batch)
        db.execute('DELETE FROM incident65 WHERE rowid <= '
                   '(SELECT max(rowid)-1000 FROM incident65)')

    def live(self,user,r,db):
        op=r.get('op')
        ref=str(r.get('show',''))[:10]
        if op=='hardware':
            task,slot=r.get('task'),r.get('slot')
            if slot not in SLOTS:
                return
            with self.lock:
                if task=='send':
                    self.note(user,'Operator','Command to '+slot+' · '+str(r.get('button','')),ref)
                if task=='leave':
                    self.seen.pop((slot,ref,6),None)
                    self.note(user,'Hardware',slot+' left',ref)
                if task=='pulse':
                    self.watch(user,slot,ref,6)
                    packet=r.get('status') or {}
                    if slot=='Bridge' and not packet.get('connected'):
                        self.note(user,'Hardware','Bridge reports switcher disconnected',ref,45)
                    if slot in ('A','B') and packet.get('error'):
                        self.note(user,'Hardware','Player '+slot+' reports error',ref,45)
        elif '_notes' in r:
            # The board stamps new nonces only. Commit the operator event with
            # that board revision so a rollback or retry cannot add a second cue.
            labels={'call':'Cue '+str(r.get('phase','')), 'caller64':'Show caller '+str(r.get('mode','')),
                    'clock':'Clock '+str(r.get('mode','')), 'issue':'Incident opened',
                    'updateIssue':'Incident updated', 'route':'Rundown path changed',
                    'ack':'Cue acknowledged', 'rules':'Automation rules changed',
                    'add':'Cues added', 'remove':'Cue removed', 'up':'Cue moved', 'plan':'Cue revised'}
            if op in labels:
                self.store(db,[(stamp(),user['name'][:48],'Operator',labels[op],ref)])

    def command(self,user,req,need,db):
        op=req.get('op')
        admin=user['role']=='admin'
        need(user['role']!='client','Crew only.',403)
        if op=='ping':
            payload=req.get('data','')
            need(isinstance(payload,str) and len(payload)<=32768 and payload.isascii(),'Check probe size.')
            reply={'seq':req.get('seq') if type(req.get('seq')) is int else 0}
            if req.get('direction')=='down':
                reply['data']='p'*32768
            else:
                reply['accepted']=len(payload)
            return reply
        with self.lock:
            if op=='start':
                need(admin,'Administrator access required.',403)
                need(time.monotonic()-self.started>=10 or not self.run,'Network test already running.',409)
                self.started=time.monotonic()
                self.run=secrets.token_hex(8)
                self.tests.clear()
                self.note(user,'Operator','Requested network qualification')
                return {'run':self.run}
            if op=='udp':
                need(self.port,'Optional UDP listener is disabled.',409)
                key=secrets.token_hex(16)
                if len(self.tickets)>=128:
                    self.tickets.pop(next(iter(self.tickets)))
                self.tickets[key]=(time.monotonic()+30,user['id'],set())
                return dict(token=key,port=self.port)
            if op=='report':
                station=req.get('stationId','')
                need(isinstance(station,str) and re.fullmatch('[0-9a-f-]{36}',station),'Invalid station.')
                udp=req.get('udp') is True
                if udp:
                    item=self.tickets.get(req.get('token',''))
                    need(item and item[0]>time.monotonic() and item[1]==user['id'],'Expired test ticket.',409)
                    self.tickets.pop(req['token'])
                else:
                    need(self.run and self.run==req.get('run') and time.monotonic()-self.started<=150,
                         'Test has expired. Run a new check.',409)
                values={}
                for k in ('rtt','jitter','up','down','missed'):
                    n=req.get(k)
                    need(type(n) in (int,float) and 0<=n<=1e7,'Invalid measurement.')
                    values[k]=round(n,2)
                count=80 if udp else 20
                need(type(req['missed']) is int and req['missed']<=count,'Invalid sequence count.')
                key=(user['id'],station)
                if len(self.tests)>=512:
                    self.tests.pop(next(iter(self.tests)))
                row=dict(name=user['name'],id=station[:6],at=stamp(),protocol='UDP' if udp else 'HTTP',count=count,**values)
                self.tests[key]=row
                if row['missed'] or row['rtt']>150 or row['jitter']>25 or not udp and not min(row['up'],row['down']):
                    self.note(user,'Network',row['protocol']+' test needs review',station[:6],15)
                return dict(ok=True)
            if op=='route':
                self.note(user,'Network','Desk changed gateway',interval=2)
                return dict(ok=True)
            if op=='drop':
                self.note(user,'Communications','Transmit queue dropped frames',interval=15)
                return dict(ok=True)
            need(admin,'Administrator access required.',403)
            if op=='review':
                return dict(run=self.run,remaining=max(0,math.ceil(60-time.monotonic()+self.started)) if self.run else 0,
                            tests=list(self.tests.values()),port=self.port)
            need(op=='history','Select a test.')
        rows=db.execute('SELECT rowid AS seq,* FROM incident65 ORDER BY at DESC,rowid DESC LIMIT 1000')
        return dict(events=[dict(r) for r in rows])


    def listen(self,bind,port):
        self.udp=socket.socket(socket.AF_INET,socket.SOCK_DGRAM)
        self.udp.bind((bind,port))
        self.port=self.udp.getsockname()[1]
        self.udp.settimeout(.5)
        threading.Thread(target=self._echo,daemon=True).start()

    def _echo(self):
        while not self.stopping.is_set():
            try:
                data,peer=self.udp.recvfrom(385)
                if len(data)!=384 or data[32]>=80:
                    continue
                with self.lock:
                    item=self.tickets.get(data[:32].decode('ascii','replace'))
                    if not item or item[0]<time.monotonic() or data[32] in item[2]:
                        continue
                    item[2].add(data[32])
                self.udp.sendto(data,peer)
            except TimeoutError:
                continue
            except OSError:
                break


def datagrams(address,port,token):
    import select
    delays=[]
    seen=set()
    times={}
    key=token.encode('ascii')
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
        sock.connect((address,port))
        start=time.monotonic()
        for seq in range(80):
            times[seq]=time.monotonic()
            sock.send(key+bytes([seq])+bytes(351))
            until=start+(seq+1)*.02+(.8 if seq==79 else 0)
            while time.monotonic()<until and len(seen)<80:
                if not select.select([sock],[],[],max(0,until-time.monotonic()))[0]:
                    break
                raw=sock.recv(385)
                if len(raw)==384 and raw.startswith(key) and raw[32] in times and raw[32] not in seen:
                    seen.add(raw[32])
                    delays.append((time.monotonic()-times[raw[32]])*1000)
    jitter=[abs(b-a) for a,b in zip(delays,delays[1:])]
    return dict(rtt=round(sorted(delays)[math.ceil(.95*len(delays))-1],2) if delays else 0,
                jitter=round(sum(jitter)/max(1,len(jitter)),2),missed=80-len(seen),up=0,down=0)


def main():
    import argparse
    import getpass
    import http.client
    import json
    import ssl
    from urllib.parse import urlsplit
    import uuid
    parser=argparse.ArgumentParser(description='Measure authenticated UDP echo loss to an enabled Planner host.')
    parser.add_argument('--server',required=True)
    parser.add_argument('--ca')
    args=parser.parse_args()
    url=urlsplit(origin(args.server))
    key=getpass.getpass('Crew key (hidden): ').strip()
    conn=(http.client.HTTPSConnection(url.hostname,url.port,timeout=6,context=ssl.create_default_context(cafile=args.ca))
          if url.scheme=='https' else http.client.HTTPConnection(url.hostname,url.port,timeout=6))
    def api(op,**args):
        conn.request('POST','/api',json.dumps(dict(action='network65',op=op,**args)),
                     {'Content-Type':'application/json','Authorization':'Bearer '+key})
        response=conn.getresponse()
        data=json.loads(response.read())
        if response.status!=200:
            raise ValueError(data.get('error','Check the server address.'))
        return data
    try:
        ticket=api('udp')
        report=datagrams(url.hostname,ticket['port'],ticket['token'])
        api('report',udp=True,stationId=str(uuid.uuid4()),token=ticket['token'],**report)
        print('UDP echo loss',report['missed'],'/ 80 · RTT p95',report['rtt'],'ms · variation',report['jitter'],'ms')
    finally:
        conn.close()


if __name__=='__main__':
    try:
        main()
    except (ValueError,OSError) as error:
        raise SystemExit(str(error)) from None
