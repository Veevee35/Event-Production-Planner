"""Offline production rehearsal. No remote host, access key or database options."""
import argparse
import asyncio
import base64
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import html
from http.client import HTTPConnection
import json
import math
import os
from pathlib import Path
import random
import struct
import tempfile
import threading
import time
import uuid

import server

HOST='127.0.0.1'
BUSES=('Production','Lighting','Audio','Warehouse','Stage','Video')
now=time.perf_counter


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


class Histogram:
    """Fixed memory over long runs. Values up to one minute in tenths of a millisecond."""
    def __init__(self):
        self.count=0
        self.max_ms=0
        self.samples=Counter()

    def observe(self, seconds):
        ms=max(0,seconds*1000)
        self.max_ms=max(self.max_ms,ms)
        self.samples[min(600000,round(ms*10))]+=1
        self.count+=1

    def summary(self):
        result={'count':self.count,'maxMs':round(self.max_ms,1)}
        for percentile in (50,95,99):
            remaining=math.ceil(self.count*percentile/100)
            for key,count in sorted(self.samples.items()):
                remaining-=count
                if remaining<=0:
                    result['p%dMs'%percentile]=key/10
                    break
        return result


def frame(kind,payload):
    # The receiving endpoint is always the temporary server created below.
    mask=os.urandom(4)
    n=len(payload)
    head=bytes([128|n]) if n<126 else struct.pack('!BH',254,n)
    bits=int.from_bytes(payload,'little')^int.from_bytes((mask*((n+3)//4))[:n],'little')
    return bytes([128|kind])+head+mask+bits.to_bytes(n,'little')


class Station:
    def __init__(self,trial,index,key):
        self.trial,self.index,self.key=trial,index,key
        self.route=[BUSES[index%6]] if index else list(BUSES)
        self.streams=[0]*trial.opts.users
        self.messages=0
        self.sent=0
        self.conn=HTTPConnection(HOST,trial.port,timeout=10)
        self.writer=self.task=None
        self.routed=False

    def http(self,action,**kw):
        stamp=now()
        self.conn.request('POST','/api',json.dumps(dict(kw,action=action)),
                          {'Content-Type':'application/json','Authorization':'Bearer '+self.key})
        reply=self.conn.getresponse()
        data=json.loads(reply.read())
        check(reply.status==200,action+' failed, HTTP '+str(reply.status))
        self.trial.api.observe(now()-stamp)
        return data

    def send(self,**data):
        self.writer.write(frame(1,json.dumps(data).encode()))

    async def join(self):
        reader,self.writer=await asyncio.open_connection(HOST,self.trial.port)
        nonce=base64.b64encode(os.urandom(16)).decode()
        address=HOST+':'+str(self.trial.port)
        self.writer.write(('GET /channels HTTP/1.1\r\nHost: '+address+'\r\nOrigin: http://'+address+
                           '\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n'
                           'Sec-WebSocket-Key: '+nonce+'\r\n\r\n').encode())
        check((await reader.readuntil(b'\r\n\r\n')).startswith(b'HTTP/1.1 101'),'Intercom unavailable.')
        self.send(type='join',show='trial',channel='Production',key=self.key)
        self.task=asyncio.create_task(self.listen(reader))

    async def listen(self,reader):
        try:
            while True:
                code,size=await reader.readexactly(2)
                if size>=126:
                    size=int.from_bytes(await reader.readexactly(2 if size==126 else 8),'big')
                payload=await reader.readexactly(size)
                if code==0x82:
                    check(size==644,'Unexpected voice payload.')
                    sender,number,at=struct.unpack_from('<IId',payload,4)
                    check(sender in self.trial.sources[self.index],'Unintended voice delivery.')
                    check(number==self.streams[sender],'Missing, duplicate or out-of-order voice frame.')
                    self.streams[sender]+=1
                    self.trial.voice.observe(now()-at)
                elif code==0x81:
                    # Large presence snapshots need no deserialization for this workload.
                    if b'"roster"' in payload[:42]:
                        continue
                    data=json.loads(payload)
                    kind=data['type']
                    if kind=='ready':
                        self.send(type='route',listen=self.route,talk=self.route)
                    elif kind=='routed':
                        self.routed=True
                    elif kind=='message':
                        count,at=data['message']['text'].split()
                        check(int(count)==self.messages,'Text sequence mismatch.')
                        self.messages+=1
                        self.trial.chat.observe(now()-float(at))
                    elif kind=='error':
                        raise RuntimeError('Intercom rejected an action.')
                elif code==0x89:
                    self.writer.write(frame(10,payload))
                elif code==0x88:
                    raise RuntimeError('Unexpected closed channel.')
        except Exception as exc:
            self.trial.errors.append('Station %d · %s'%(self.index,str(exc)[:150]))

    async def disconnect(self):
        self.routed=False
        self.conn.close()
        if self.task:
            self.task.cancel()
            await asyncio.gather(self.task,return_exceptions=True)
            self.task=None
        if self.writer:
            self.writer.close()
            await asyncio.gather(self.writer.wait_closed(),return_exceptions=True)
            self.writer=None


class Trial:
    def __init__(self,opts,notice,cancel):
        self.opts,self.notice,self.cancel=opts,notice,cancel
        self.random=random.Random(opts.seed)
        self.api,self.voice,self.chat=Histogram(),Histogram(),Histogram()
        self.errors=[]
        self.stations=[]
        self.frames=self.intended=self.omitted=self.skipped=self.texts=self.reports=self.saves=0
        self.reconnected=[]
        self.integrity=False
        self.elapsed=0
        self.started=datetime.now(timezone.utc).isoformat()

    def check(self):
        if self.cancel.is_set():
            raise InterruptedError('Stopped by operator.')
        if self.errors:
            raise RuntimeError(self.errors[0])

    async def wait(self,when,label):
        deadline=now()+15
        while not when():
            self.check()
            check(now()<deadline,'Timed out waiting for '+label)
            await asyncio.sleep(.01)

    def setup(self,path,key):
        def call(action,**args):
            return server.request(path,key,dict(args,action=action))
        room=dict(id='trial',name='Synthetic rehearsal',items=[],events=[
            dict(id=str(i),title='Stand by',notes='Rehearsal. '*100) for i in range(200)])
        self.revision=call('seed',tag='0',db=dict(stock=[],shows=[room]))
        self.packet=call('publish',audience='field',show='trial',tag=self.revision['tag'],details=dict(
            version=1,id='trial',show='Synthetic rehearsal',venue='Test',warehouse='Shop',
            tasks=[],trips=[],cables=[],events=[],units=[]))['id']
        self.desks=math.ceil(self.opts.users/3)
        for i in range(self.opts.users):
            self.check()
            role='planner' if i<self.desks else 'technician' if i%2 else 'warehouse'
            account=call('grant',role=role,name='Station '+str(i),show='trial',days=2)
            self.stations.append(Station(self,i,account['key']))
        self.sources=[{j for j in range(self.opts.users) if i!=j and (not i or not j or i%6==j%6)}
                      for i in range(self.opts.users)]
        self.fanout=[sum(j in s for s in self.sources) for j in range(self.opts.users)]

    def work(self,p):
        if not p.index:
            self.revision=p.http('save',**self.revision,changes=[[['shows',0,'events',0,'notes'],'Take '+str(self.saves)]])
            self.saves+=1
        elif p.index<self.desks:
            p.http('poll',delta=1,show='trial')
        elif p.index==self.desks:
            report=dict(id=str(uuid.uuid4()),kind='note',packet=self.packet,note='Field check')
            p.http('reply',**report)
            # Simulate a lost acknowledgment. A retry must not create a second record.
            p.http('reply',**report)
            self.reports+=1
        else:
            check(p.http('packet')['packet']['id']==self.packet,'Incorrect field guide.')

    async def calls(self,end):
        loop=asyncio.get_running_loop()
        while now()<end:
            self.check()
            start=now()
            self.stations[self.texts%len(self.stations)].send(type='message',channel='Production',
                id=str(uuid.uuid4()),text=str(self.texts)+' '+str(now()))
            self.texts+=1
            await asyncio.gather(*(loop.run_in_executor(self.pool,self.work,p) for p in self.stations))
            await asyncio.sleep(max(0,min(end,start+1)-now()))

    async def microphones(self,end):
        target=now()
        while target<end:
            self.check()
            await asyncio.sleep(max(0,target-now()))
            if now()>=target+.02:
                late=int((now()-target)/.02)
                self.skipped+=late
                target+=late*.02
            target+=.02
            self.frames+=1
            for p in self.stations[:self.opts.mics]:
                if self.random.random()*100<self.opts.loss:
                    self.omitted+=1
                    continue
                payload=struct.pack('<IId',p.index,p.sent,now())+bytes(624)
                p.writer.write(frame(2,payload))
                p.sent+=1
                self.intended+=self.fanout[p.index]

    async def phase(self,seconds):
        start=now()
        end=start+seconds
        tasks=[asyncio.create_task(f(end)) for f in (self.calls,self.microphones)]
        try:
            while not all(t.done() for t in tasks):
                self.check()
                for task in tasks:
                    if task.done():
                        task.result()
                self.notice('Rehearsing · %.0f / %d s · %s voice deliveries'%(
                    self.elapsed+min(seconds,now()-start),self.opts.seconds,format(self.voice.count,',')))
                await asyncio.sleep(.2)
            await asyncio.gather(*tasks)
            await self.wait(lambda:self.voice.count==self.intended and
                            all(p.messages==self.texts for p in self.stations),'voice and text deliveries')
        finally:
            for task in tasks:
                task.cancel()
            await asyncio.gather(*tasks,return_exceptions=True)
            self.elapsed+=min(seconds,now()-start)


    async def exercise(self):
        try:
            # Stagger joins so the presence queue can drain even on a small workstation.
            for p in self.stations:
                self.check()
                await asyncio.wait_for(p.join(),10)
                await self.wait(lambda:p.routed,'channel assignment')
            chunks=self.opts.interruptions+1
            for n in range(chunks):
                if n:
                    self.notice('Interrupting one desk and checking recovery…')
                    desk=self.stations[1]
                    await desk.disconnect()
                    # Commit an edit while the desk has no connection.
                    await asyncio.get_running_loop().run_in_executor(self.pool,self.work,self.stations[0])
                    await asyncio.sleep(.3)
                    start=now()
                    await asyncio.wait_for(desk.join(),10)
                    await self.wait(lambda:desk.routed,'rejoining the intercom')
                    loaded=await asyncio.get_running_loop().run_in_executor(self.pool,desk.http,'load')
                    check(loaded['tag']==self.revision['tag'] and loaded['db']['shows'][0]['events'][0]['notes']
                          =='Take '+str(self.saves-1),'A disconnected desk missed an edit.')
                    self.reconnected.append(round((now()-start)*1000,1))
                await self.phase(self.opts.seconds/chunks)
            self.check()
            check(self.voice.count==self.intended,'Some audio frames failed to arrive.')
        finally:
            await asyncio.gather(*(p.disconnect() for p in self.stations),return_exceptions=True)

    def run(self):
        opts=self.opts
        check(15<=opts.users<=100,'Use 15 to 100 stations.')
        check(1<=opts.mics<=min(15,opts.users),'Use 1 to 15 simultaneous microphones.')
        check(5<=opts.seconds<=86400,'Use 5 seconds through 24 hours.')
        check(0<=opts.interruptions<=min(100,opts.seconds//5),'Allow five seconds per interruption, up to 100 interruptions.')
        check(0<=opts.loss<=50,'Simulate zero to 50 percent upstream audio loss.')
        self.notice('Starting an isolated server on this computer…')
        with tempfile.TemporaryDirectory(prefix='Planner-Rehearsal-') as scratch:
            path=Path(scratch)/'rehearsal.db'
            key=server.init(path,'Local rehearsal')
            server.upgrade(path)
            with server.ProductionServer((HOST,0),server.Handler) as host, ThreadPoolExecutor(max_workers=12) as self.pool:
                host.daemon_threads=False
                host.database=path
                self.port=host.server_port
                self.setup(path,key)
                worker=threading.Thread(target=host.serve_forever,args=(.05,))
                worker.start()
                try:
                    self.host=host
                    asyncio.run(self.exercise())
                finally:
                    host.shutdown()
                    worker.join()
            with server.connection(path) as db:
                check(db.execute("PRAGMA integrity_check").fetchone()[0]=='ok','Database integrity failed.')
                for table in ('reply','report_summary'):
                    check(db.execute('SELECT count(*) FROM '+table).fetchone()[0]==self.reports,
                          'Mismatched field report count after retries.')
                check(db.execute('SELECT max(version) FROM document').fetchone()[0]==self.saves+1,
                      'Mismatched final revision.')
                self.integrity=True

    def result(self,problem=''):
        # The workload and server share a machine. Expose generator delays.
        return dict(startedUTC=self.started,users=self.opts.users,seconds=self.opts.seconds,
                    microphones=self.opts.mics,lossPercent=self.opts.loss,seed=self.opts.seed,
                    interruptions=self.opts.interruptions,liveSeconds=round(self.elapsed,2),
                    outcome='Stopped' if self.cancel.is_set() else 'Failed' if problem else
                     'Review pacing' if self.skipped>self.frames*.01 else 'Passed',
                    problem=problem,requestedVoiceDeliveries=self.intended,
                    omittedBeforeSend=self.omitted,schedulerMisses=self.skipped,micTicks=self.frames,
                    workspaceSaves=self.saves,reports=self.reports,reconnectMs=self.reconnected,
                    groupTexts=self.texts,databaseVerified=self.integrity,api=self.api.summary(),
                    voice=self.voice.summary(),text=self.chat.summary())


def report(data):
    esc=lambda value:html.escape(str(value))
    cells=lambda row:'<tr>'+''.join('<td>'+esc(c)+'</td>' for c in row)+'</tr>'
    table=''.join(cells([name]+[data[key].get(k,'—') for k in ('count','p50Ms','p95Ms','p99Ms','maxMs')])
                  for name,key in [('HTTP request','api'),('Voice relay','voice'),('Group text','text')])
    metrics=[
        ('Configured upstream audio loss',str(data['lossPercent'])+'%'),
        ('Frames intentionally omitted',data['omittedBeforeSend']),
        ('Expected voice deliveries',data['requestedVoiceDeliveries']),
        ('Missed 20 ms send intervals',data['schedulerMisses']),
        ('Workspace saves',data['workspaceSaves']),
        ('Unique field reports after retries',data['reports']),
        ('Restored desk connections',str(len(data['reconnectMs']))+' / '+str(data['interruptions'])),
        ('Slowest reconnect in ms',max(data['reconnectMs'],default='—')),
        ('Database and revision checks','Passed' if data['databaseVerified'] else 'Incomplete')]
    return '''<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Production server rehearsal</title><style>
*{box-sizing:border-box}body{margin:0 auto;padding:5vh 4vw;max-width:1050px;background:#0c1625;color:#eaf3fb;
font:16px/1.45 "Segoe UI",sans-serif}strong{font-size:12px;letter-spacing:2px;color:#82d8ff}
h1{margin:10px 0 4px;font-size:32px}h2{font-size:20px;margin:20px 0 8px;color:#9ddcfa}
p{color:#becddd}table{width:100%;border-collapse:collapse;background:#13253a}
td,th{padding:9px 14px;border-bottom:1px solid #284462;text-align:right;font-variant-numeric:tabular-nums}
th{background:#1b3753}td:first-child,th:first-child{text-align:left}
em{color:#ffce92;font-style:normal}section{overflow:auto}
@media print{body,table,th{background:white!important;color:black}strong,h2,p,em{color:black}}
</style><strong>EVENT PRODUCTION PLANNER &nbsp; / &nbsp; LOCAL REHEARSAL</strong>'''+(
        f"<h1>{esc(data['outcome'])} · {data['users']} stations · {data['microphones']} microphones</h1>"
        f"<p>{esc(data['startedUTC'])} · {data['liveSeconds']} of {data['seconds']} seconds of traffic</p>"
        f"<em>{esc(data['problem'])}</em><h2>Delivery times in milliseconds</h2><section>"
        f"<table><tr><th>Measurement</th><th>Count</th><th>Median</th><th>95th</th><th>99th</th><th>Max</th></tr>{table}</table></section>"
        "<h2>Delivery and recovery checks</h2><table>"+''.join(cells(row) for row in metrics)+"</table>"
        "<p>Loopback HTTP and WebSocket rehearsal with synthetic PCM, six departments and one all-call director. "
        "Loss is applied before sending. Reconnection time excludes the simulated outage. "
        "The local generator and server share CPU. Missed send intervals reduce offered load. "
        "A delivery pass does not establish venue coverage, headset latency or capacity under TLS.</p></html>")


def execute(opts,notice=print,cancel=None,trial_type=Trial):
    trial=trial_type(opts,notice,cancel or threading.Event())
    problem=''
    try:
        trial.run()
    except KeyboardInterrupt:
        trial.cancel.set()
        problem='Stopped by operator.'
    except Exception as exc:
        problem=type(exc).__name__+' · '+str(exc)[:400]
    data=trial.result(problem)
    out=Path(opts.output).resolve()
    out.mkdir(exist_ok=True,parents=True)
    base='Planner-rehearsal-'+datetime.now().strftime('%Y%m%d-%H%M%S')+'-'+uuid.uuid4().hex[:6]
    target=out/(base+'.html')
    with target.open('x',encoding='utf-8') as page:
        page.write(report(data))
    with target.with_suffix('.json').open('x',encoding='utf-8') as file:
        json.dump(data,file,indent=2)
    return data,target


def parser():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--users',type=int,default=15,help='Simulated crew members, 15 through 100')
    p.add_argument('--mics',type=int,default=3,help='Concurrent synthetic microphones, 1 through 15')
    p.add_argument('--seconds',type=int,default=30,help='Traffic duration, 5 through 86400 seconds')
    p.add_argument('--loss',type=float,default=1,help='Percent upstream audio frames to drop, 0 through 50')
    p.add_argument('--interruptions',type=int,default=1,help='Number of times a desk goes offline and rejoins')
    p.add_argument('--seed',type=int,default=62,help='Repeatable loss pattern')
    p.add_argument('--output',default=str(Path.cwd()/'Rehearsals'),help='Directory for HTML and JSON reports')
    p.add_argument('--gui',action='store_true',help='Show the local rehearsal window')
    return p


def gui(options):
    import tkinter as tk
    from tkinter import filedialog, ttk
    import queue
    app=tk.Tk()
    app.title('Production server rehearsal')
    app.resizable(False,False)
    panel=ttk.Frame(app,padding=22)
    panel.grid()
    ttk.Label(panel,text='Production server rehearsal',font=('Segoe UI',16,'bold')).grid(
        row=0,column=0,columnspan=3,sticky='w')
    ttk.Label(panel,text='Local test only. Use a separate computer during live events.').grid(
        row=1,column=0,columnspan=3,sticky='w',pady=(4,14))
    inputs={}
    for n,(key,label) in enumerate([('users','Virtual users  ·  15–100'),('mics','Live microphones  ·  1–15'),
            ('seconds','Traffic duration in seconds  ·  5–86,400'),('loss','Audio loss rate, percent  ·  0–50'),
            ('interruptions','Desk interruptions'),('seed','Random seed')],2):
        ttk.Label(panel,text=label).grid(row=n,column=0,sticky='w',pady=3)
        inputs[key]=tk.StringVar(value=str(getattr(options,key)))
        ttk.Entry(panel,textvariable=inputs[key],width=12).grid(row=n,column=1,sticky='e')
    destination=tk.StringVar(value=options.output)
    def choose():
        path=filedialog.askdirectory(parent=app,title='Choose a report folder')
        if path:
            destination.set(path)
    ttk.Button(panel,text='Report folder',command=choose).grid(row=8,column=0,sticky='w',pady=(10,3))
    ttk.Label(panel,textvariable=destination,wraplength=410).grid(row=9,column=0,columnspan=3,sticky='w')
    status=tk.StringVar(value='Ready')
    ttk.Label(panel,textvariable=status,wraplength=410).grid(row=10,column=0,columnspan=3,sticky='w',pady=12)
    stop=threading.Event()
    updates=queue.Queue()
    def run(opts):
        try:
            data,path=execute(opts,lambda msg:updates.put((False,msg)),stop)
            message=data['outcome']+' · '+str(path)
        except Exception as exc:
            message=str(exc)
        updates.put((True,message))
    def poll():
        while not updates.empty():
            done,text=updates.get()
            status.set(text)
            if done:
                start.configure(state='normal')
                cancel.configure(state='disabled')
                return
        app.after(180,poll)
    def begin():
        try:
            args={k:(float if k=='loss' else int)(v.get()) for k,v in inputs.items()}
        except ValueError:
            status.set('Enter valid numbers in every field.')
            return
        opts=argparse.Namespace(**args,output=destination.get())
        start.configure(state='disabled')
        cancel.configure(state='normal')
        stop.clear()
        threading.Thread(target=run,args=(opts,)).start()
        poll()
    start=ttk.Button(panel,text='Run rehearsal',command=begin)
    start.grid(row=11,column=0,sticky='w')
    cancel=ttk.Button(panel,text='Stop',command=stop.set,state='disabled')
    cancel.grid(row=11,column=1,sticky='e')
    app.protocol('WM_DELETE_WINDOW',lambda:(stop.set(),app.destroy()))
    app.mainloop()


def main():
    args=parser().parse_args()
    if args.gui:
        gui(args)
        return 0
    last=0
    def notice(message):
        nonlocal last
        if now()-last>=5:
            print(message.replace('…','...').replace('·','-'),flush=True)
            last=now()
    stats,path=execute(args,notice)
    print(json.dumps(stats,indent=2))
    print(path)
    return int(stats['outcome'] in ('Failed','Stopped'))


if __name__=='__main__':
    raise SystemExit(main())
