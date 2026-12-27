"""Run a throwaway rehearsal across physical PCs, with separate runner tickets."""
import argparse
import asyncio
import base64
from http.client import HTTPConnection, HTTPSConnection
import json
from html import escape
import os
from pathlib import Path
import secrets
import ssl
import struct
import tempfile
import threading
import time
from urllib.parse import urlsplit
import uuid
import rehearse
import server

now = time.monotonic
check = rehearse.check


class Coordinator:
    def __init__(self):
        self.runners = {}
        self.stages = {}
        self.lock = threading.Lock()
        self.done = threading.Event()

    def arrive(self, token, stage, value):
        with self.lock:
            if token not in self.runners or stage not in ('joined','sent0','drain0','rejoin','sent1','drain1','report'):
                return None
            group = self.stages.setdefault(stage,{})
            group.setdefault(self.runners[token],value)
            full = len(group)==len(self.runners)
            return dict(ready=full,peers=list(group.values()) if full else [])


class Handler(server.Handler):
    def do_POST(self):
        if self.path!='/rehearsal64':
            return super().do_POST()
        self.close_connection=True
        try:
            n=int(self.headers.get('Content-Length',0))
            if not 0<n<=16384:
                raise ValueError()
            body=json.loads(self.rfile.read(n))
            board=self.server.coordinator
            result=board.arrive(self.headers.get('Authorization',''),body['stage'],body['value'])
            if result is None:
                raise ValueError()
            self.output(200,json.dumps(result).encode())
            if result['ready'] and body['stage']=='report':
                board.done.set()
        except (ValueError,KeyError,TypeError):
            self.output(400,b'{}')


def report_html(summary):
    def cell(value):
        return '<td>'+escape(str(value))+'</td>'
    rows=[]
    for r in sorted(summary['reports'],key=lambda x:x['runner']):
        values=[r['runner']+1,r['stations'],r['saves'],r['conflicts'],r['api'].get('p95Ms','—'),
                r['reconnectMs'],format(r['audio'],','),format(r['texts'],','),r['misses'],
                'Yes' if r['verified'] else 'Review']
        rows.append('<tr>'+''.join(map(cell,values))+'</tr>')
    return f"""<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Production server rehearsal</title>
<style>
body{{background:#101923;color:#ebf4fd;margin:6%;font:17px/1.55 Segoe UI, sans-serif}}
small{{letter-spacing:.13em;color:#ffab56;font-weight:700}} h1{{font-size:36px;margin:14px 0 4px}}
h2{{color:#87ceff;font-size:23px}} p{{color:#b8c9db;max-width:72ch}}
section{{overflow:auto}} table{{width:100%;border-collapse:collapse;background:#192b3b;text-align:right}}
td,th{{padding:16px 12px;border-bottom:1px solid #34506a;white-space:nowrap}}
th{{background:#25435d;font-size:15px}} td{{font-variant-numeric:tabular-nums}}
</style><small>EVENT PRODUCTION PLANNER &nbsp; / &nbsp; REHEARSAL</small>
<h1>{int(summary['users'])} stations across {int(summary['runners'])} runners</h1>
<p>Isolated production server &nbsp; · &nbsp; {int(summary['seconds'])} seconds of traffic &nbsp; · &nbsp; One reconnect per runner</p>
<h2>{escape(str(summary['result']))}</h2>
<section><table><thead><tr><th>Runner</th><th>Stations</th><th>Saves</th><th>Retries</th><th>API p95 (ms)</th>
<th>Rejoin (ms)</th><th>Audio frames</th><th>Texts</th><th>Late cycles</th><th>Verified</th></tr></thead>
<tbody>{''.join(rows)}</tbody></table></section>
<h2>How to read this run</h2>
<p>Check that each runner verified delivery. The host also compares saves with the final schedule.
Retries count edits that met another revision. Inspect late cycles and repeat under normal show conditions.</p>
<p>API p95 measures request time. Test voice delay separately with the actual headsets and network.
Review results.json for counters and errors.</p></html>"""


def create(a):
    check((a.cert and a.key) or (a.bind=='127.0.0.1' and a.name=='127.0.0.1'),'A network rehearsal requires a TLS certificate and key.')
    check(2<=a.runners<=a.users<=30 and 6<=a.seconds<=86400,'Choose 2 to 30 stations, at least two runners and 6 to 86400 seconds.')
    a.out.mkdir(parents=True,exist_ok=False)
    with tempfile.TemporaryDirectory() as td, server.ProductionServer((a.bind,a.port),Handler) as host:
        url=('https://' if a.cert else 'http://')+a.name+':'+str(host.server_port)
        if a.cert:
            tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.load_cert_chain(a.cert,a.key)
            host.socket=tls.wrap_socket(host.socket,server_side=True)
        board=host.coordinator=Coordinator()
        host.database=Path(td)/'practice.sqlite3'
        admin=server.init(host.database,'Practice host')
        def call(action,**args):
            return server.request(host.database,admin,dict(action=action,**args))
        room=dict(id='trial',name='Isolated load rehearsal',items=[],events=[
            dict(id=str(i),title='Check',notes='0') for i in range(a.runners)])
        call('seed',tag='0',db=dict(stock=[],shows=[room]))
        for r in range(a.runners):
            token=secrets.token_urlsafe(32)
            board.runners[token]=r
            accounts=[dict(index=i,key=call('grant',role='planner',name='Test '+str(i),days=2,show='trial')['key'])
                      for i in range(r,a.users,a.runners)]
            ticket=dict(origin=url,token=token,runner=r,users=a.users,seconds=a.seconds,accounts=accounts)
            with (a.out/('runner-%d.json'%(r+1))).open('x',encoding='utf8') as file:
                json.dump(ticket,file)
        worker=threading.Thread(target=host.serve_forever,args=(.1,),daemon=True)
        worker.start()
        try:
            print('Practice server ready at',url,'Distribute one ticket per computer.',flush=True)
            check(board.done.wait(a.seconds+1200),'Runner timed out.')
            # Give waiting clients a chance to observe the final barrier.
            time.sleep(2)
            reports=list(board.stages['report'].values())
            edits=[int(x['notes']) for x in call('load')['db']['shows'][0]['events']]
            ok=all(row['verified'] and edits[row['runner']]==row['saves'] and row['saves']>=2 for row in reports)
            status='Failed' if not ok else 'Review pacing' if any(r['misses'] for r in reports) else 'Passed'
            summary=dict(result=status,users=a.users,runners=a.runners,seconds=a.seconds,edits=edits,reports=reports)
            (a.out/'results.json').write_text(json.dumps(summary,indent=2),'utf8')
            (a.out/'results.html').write_text(report_html(summary),'utf8')
            print(status,a.out/'results.json',flush=True)
            check(ok,'Review failed checks in results.json')
        finally:
            host.shutdown()
            worker.join()
            for i in range(a.runners):
                (a.out/('runner-%d.json'%(i+1))).unlink(missing_ok=True)


class Desk(rehearse.Station):
    def __init__(self,trial,index,key):
        self.trial,self.index,self.key=trial,index,key
        self.conn=trial.connection()
        self.writer=self.task=None
        self.routed=False
        self.sent=self.received=self.messages=0
        self.streams=[0]*trial.cfg['users']

    async def join(self):
        url=self.trial.url
        reader,self.writer=await asyncio.open_connection(url.hostname,url.port,ssl=self.trial.tls)
        nonce=base64.b64encode(os.urandom(16)).decode()
        self.writer.write(('GET /channels HTTP/1.1\r\nHost: '+url.netloc+'\r\nOrigin: '+self.trial.cfg['origin']+
            '\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n'
            'Sec-WebSocket-Key: '+nonce+'\r\n\r\n').encode())
        check((await reader.readuntil(b'\r\n\r\n')).startswith(b'HTTP/1.1 101'),'Cannot join intercom')
        self.send(type='join',show='trial',channel='Production',key=self.key)
        self.task=asyncio.create_task(self.listen(reader))

    async def listen(self,reader):
        try:
            while True:
                code,n=await reader.readexactly(2)
                if n>=126:
                    n=int.from_bytes(await reader.readexactly(2 if n==126 else 8),'big')
                data=await reader.readexactly(n)
                if code==0x82:
                    i,seq=struct.unpack_from('<II',data,4)
                    if len(data)!=644 or i==self.index or self.streams[i]!=seq:
                        self.trial.errors.add('Voice sequence mismatch')
                    self.streams[i]=seq+1
                    self.received+=1
                elif code==0x81:
                    msg=json.loads(data)
                    kind=msg['type']
                    if kind=='ready':
                        self.send(type='route',listen=['Production'],talk=['Production'])
                    elif kind=='routed':
                        self.routed=True
                    elif kind=='message':
                        self.messages+=1
                    elif kind=='error':
                        self.trial.errors.add('Rejected channel operation')
                elif code==0x89:
                    self.writer.write(rehearse.frame(10,data))
                elif code==0x88:
                    raise RuntimeError()
        except Exception:
            self.trial.errors.add('Unexpected intercom interruption')


class Runner:
    def __init__(self,a):
        self.cfg=json.loads(a.ticket.read_text('utf8'))
        self.url=urlsplit(self.cfg['origin'])
        check(self.url.scheme=='https' or (self.url.scheme=='http' and self.url.hostname=='127.0.0.1'),
              'Only a trusted HTTPS rehearsal or local loopback is supported.')
        check(not self.url.username and not self.url.password and not self.url.path and not self.url.query
              and not self.url.fragment and self.url.port,'Invalid practice address')
        self.tls=ssl.create_default_context(cafile=a.ca) if self.url.scheme=='https' else None
        self.desks=[Desk(self,**d) for d in self.cfg['accounts']]
        self.r=self.cfg['runner']
        self.errors=set()
        self.saves=self.conflicts=self.messages=self.misses=0
        self.api=rehearse.Histogram()

    def connection(self):
        addr=(self.url.hostname,self.url.port)
        return HTTPSConnection(*addr,context=self.tls,timeout=12) if self.tls else HTTPConnection(*addr,timeout=12)

    def barrier(self,stage,value):
        stop=now()+600
        while now()<stop:
            c=self.connection()
            try:
                c.request('POST','/rehearsal64',json.dumps(dict(stage=stage,value=value)),
                          {'Authorization':self.cfg['token'],'Content-Type':'application/json'})
                reply=c.getresponse()
                check(reply.status==200,'Invalid practice ticket or server')
                state=json.loads(reply.read())
            finally:
                c.close()
            if state['ready']:
                return state['peers']
            time.sleep(.2)
        raise RuntimeError('Waiting for other runners timed out.')

    def edit(self):
        d=self.desks[0]
        for retry in range(50):
            doc=d.http('load',delta=1)
            value=self.saves+1
            try:
                d.http('save',tag=doc['tag'],ticket=doc['ticket'],
                       changes=[[['shows',0,'events',self.r,'notes'],str(value)]])
                self.saves=value
                return
            except RuntimeError as exc:
                if '409' not in str(exc):
                    raise
                self.conflicts+=1
                time.sleep(.01*(self.r+1))
        raise RuntimeError('Failed to converge after 50 retries')

    async def traffic(self,end):
        while now()<end:
            tick=now()
            self.desks[0].send(type='message',channel='Production',id=str(uuid.uuid4()),
                               text='Test %d / %d'%(self.r,self.saves))
            self.messages+=1
            await asyncio.to_thread(self.edit)
            await asyncio.sleep(max(0,min(end,tick+1)-now()))

    async def join(self,desks):
        await asyncio.gather(*(d.join() for d in desks))
        end=now()+15
        while not all(d.routed for d in desks):
            check(now()<end,'Station routing timeout.')
            await asyncio.sleep(.02)

    async def run(self):
        try:
            await self.join(self.desks)
            await asyncio.to_thread(self.barrier,'joined',self.r)
            for phase in range(2):
                if phase==1:
                    lost=self.desks[-1]
                    await lost.disconnect()
                    await asyncio.sleep(1.5)
                    start=now()
                    await self.join([lost])
                    self.reconnect=round(1000*(now()-start),1)
                    await asyncio.to_thread(self.barrier,'rejoin',self.r)
                start=now()
                end=start+self.cfg['seconds']/2
                edits=asyncio.create_task(self.traffic(end))
                at=start
                while at<end-.001:
                    await asyncio.sleep(max(0,at-now()))
                    late=max(0,int((now()-at)/.02))
                    self.misses+=late
                    at+=(late+1)*.02
                    for d in self.desks:
                        d.writer.write(rehearse.frame(2,struct.pack('<II',d.index,d.sent)+bytes(632)))
                        d.sent+=1
                await edits
                totals=await asyncio.to_thread(self.barrier,'sent'+str(phase),
                     dict(frames=sum(d.sent for d in self.desks),texts=self.messages))
                frames=sum(t['frames'] for t in totals)
                texts=sum(t['texts'] for t in totals)
                wait=now()+5
                while any(d.received!=frames-d.sent or d.messages!=texts for d in self.desks):
                    if now()>wait:
                        self.errors.add('Delivery count mismatch')
                        break
                    await asyncio.sleep(.03)
                await asyncio.to_thread(self.barrier,'drain'+str(phase),self.r)
            report=dict(runner=self.r,stations=len(self.desks),saves=self.saves,conflicts=self.conflicts,
                        reconnectMs=self.reconnect,api=self.api.summary(),misses=self.misses,
                        audio=sum(d.received for d in self.desks),texts=sum(d.messages for d in self.desks),
                        verified=not self.errors,errors=sorted(self.errors))
            await asyncio.to_thread(self.barrier,'report',report)
            print(json.dumps(report))
            check(not self.errors,'Delivery errors')
        finally:
            await asyncio.gather(*(d.disconnect() for d in self.desks),return_exceptions=True)


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    sub=ap.add_subparsers(dest='command',required=True)
    host=sub.add_parser('host')
    host.add_argument('--bind',default='127.0.0.1')
    host.add_argument('--name',default='127.0.0.1')
    host.add_argument('--port',type=int,default=8896)
    host.add_argument('--cert')
    host.add_argument('--key')
    host.add_argument('--users',type=int,default=15)
    host.add_argument('--runners',type=int,default=3)
    host.add_argument('--seconds',type=int,default=60)
    host.add_argument('--out',type=Path,required=True)
    runner=sub.add_parser('join')
    runner.add_argument('ticket',type=Path)
    runner.add_argument('--ca')
    args=ap.parse_args()
    if args.command=='host':
        create(args)
    else:
        asyncio.run(Runner(args).run())


if __name__=='__main__':
    main()
