"""Scheduled isolated load checks. Operates exclusively on temporary loopback servers."""
import argparse
import asyncio
import base64
from datetime import datetime
import hashlib
from http.client import HTTPConnection
import json
from pathlib import Path
import sys
import threading
import time
import rehearse


class Extended(rehearse.Trial):
    def setup(self,path,key):
        super().setup(path,key)
        self.edits=self.transfers=self.bytes=0
        self.restart=None
        self.blobs=[]
        for i in range(8):
            raw=bytes([i])*262144
            self.blobs.append((hashlib.sha256(raw).hexdigest(),base64.b64encode(raw).decode('ascii')))

    def work(self,p):
        if p.index not in (2,3):
            return super().work(p)
        common=dict(project='stress', show='trial')
        if p.index==2:
            r=p.http('studio',op='commit',reason='Parallel edit',changes=[
                dict(item='@cable',rev=self.edits,value={'take':self.edits+1})],**common)
            self.edits=r['rev']
        elif self.texts%4==1:
            digest,data=self.blobs[self.transfers%len(self.blobs)]
            p.http('studio',op='upload',digest=digest,data=data,**common)
            copy=p.http('studio',op='download',digest=digest,**common)
            rehearse.check(copy['data']==data,'Corrupt file transfer')
            self.bytes+=524288
            self.transfers+=1
        else:
            super().work(p)

    async def phase(self,seconds):
        # Drain acknowledged traffic before closing all transports. Re-open
        # the same temporary database on a fresh server with a fresh listener.
        if self.restart is None and self.elapsed>0:
            await asyncio.gather(*(p.disconnect() for p in self.stations))
            started=time.perf_counter()
            path=self.host.database
            self.host.shutdown()
            self.host.server_close()
            with rehearse.server.ProductionServer((rehearse.HOST,0),rehearse.server.Handler) as host:
                # Exercise all subsequent phases before the temporary server closes.
                host.database=path
                self.port=host.server_port
                thread=threading.Thread(target=host.serve_forever,args=(.05,),daemon=True)
                thread.start()
                try:
                    for p in self.stations:
                        p.conn=HTTPConnection(rehearse.HOST,self.port,timeout=10)
                        await asyncio.wait_for(p.join(),10)
                        await self.wait(lambda:p.routed,'returning crew')
                    doc=self.stations[0].http('load')
                    saved=self.stations[2].http('studio',op='fetch',project='stress',show='trial')
                    rehearse.check(doc['tag']==self.revision['tag'] and saved['items']['@cable']['rev']==self.edits,
                                   'Acknowledged edits did not survive restart')
                    self.restart=round((time.perf_counter()-started)*1000,1)
                    await super().phase(seconds)
                finally:
                    await asyncio.gather(*(p.disconnect() for p in self.stations),return_exceptions=True)
                    host.shutdown()
                    thread.join()
            return
        await super().phase(seconds)

    def result(self,problem=''):
        return dict(super().result(problem),designEdits=getattr(self,'edits',0),
                    mediaBytes=getattr(self,'bytes',0),serverRestartMs=getattr(self,'restart',None))


def compare(current,prior,percent):
    flags=[]
    for group in ('voice','text','api'):
        a=current.get(group,{}).get('p95Ms')
        b=prior.get(group,{}).get('p95Ms')
        if a is not None and b and a>b*(1+percent/100):
            flags.append('%s p95 %.1f to %.1f ms'%(group,b,a))
    return flags


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--users',nargs='+',type=int,choices=(15,25,50,100),default=[15,25,50,100])
    parser.add_argument('--seconds',type=int,default=60,help='5 to 86400 seconds per size')
    parser.add_argument('--mics',type=int,default=3,choices=range(1,16))
    parser.add_argument('--at',type=datetime.fromisoformat,help='Local start such as 2027-02-15T21:30')
    parser.add_argument('--repeat-hours',type=float,default=24)
    parser.add_argument('--cycles',type=int,default=1)
    parser.add_argument('--output',type=Path,default=Path('Rehearsals'))
    parser.add_argument('--baseline',type=Path,help='Previous series JSON file')
    parser.add_argument('--threshold',type=float,default=25)
    a=parser.parse_args()
    if not (5<=a.seconds<=86400 and 1<=a.cycles<=365 and 0<a.repeat_hours<=8760 and 0<=a.threshold<=1000):
        parser.error('Check schedule, duration and threshold.')
    a.output.mkdir(exist_ok=True,parents=True)
    prior=json.loads(a.baseline.read_text('utf8')) if a.baseline else []
    start=a.at.timestamp() if a.at else time.time()
    code=0
    for cycle in range(a.cycles):
        target=start+cycle*a.repeat_hours*3600
        while time.time()<target:
            time.sleep(max(0,min(5,target-time.time())))
        results=[]
        for n in a.users:
            opts=rehearse.parser().parse_args(['--users',str(n),'--mics',str(a.mics),'--seconds',str(a.seconds),
                                               '--interruptions','1','--output',str(a.output)])
            data,path=rehearse.execute(opts,lambda s:None,trial_type=Extended)
            last=next((x for x in prior if x.get('users')==n and x.get('microphones')==a.mics
                       and x.get('seconds')==a.seconds and x.get('outcome')=='Passed'),{})
            data['baselineMatched']=bool(last)
            data['regressions']=compare(data,last,a.threshold)
            data['detail']=path.name
            results.append(data)
            print(n,data['outcome'],data['problem'],data['regressions'],path.name,flush=True)
            if data['outcome']!='Passed' or data['regressions']:
                code=1
            if data['outcome']=='Stopped':
                return 130
        output=a.output/('Series-'+datetime.now().strftime('%Y%m%d-%H%M%S-%f')+'.json')
        output.write_text(json.dumps(results,indent=2),encoding='utf8')
        print(output,flush=True)
        if not a.baseline:
            prior=results
    return code


if __name__=='__main__':
    sys.exit(main())
