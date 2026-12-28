"""Exercise the APK session code against an isolated Planner server. No phone, keys or real shows needed."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT/'Build'/'ShowServer'))
from test_channels import Channels


def run():
    parser = argparse.ArgumentParser()
    parser.add_argument('--lib', type=Path, required=True, help='Directory with OkHttp, Okio and org.json test JARs')
    parser.add_argument('--jdk', type=Path, help='Path to JDK, defaults to PATH')
    args = parser.parse_args()
    java = str(args.jdk/'bin'/'java') if args.jdk else 'java'
    javac = str(args.jdk/'bin'/'javac') if args.jdk else 'javac'
    if os.environ.get('PLANNER_TEST_CERT'):
        parser.error('This test uses a disposable loopback HTTP server. Unset PLANNER_TEST_CERT.')
    with tempfile.TemporaryDirectory() as output:
        # Android supplies org.json. Only the host JVM needs a separate copy.
        deps = [args.lib/'okhttp-3.14.9.jar',args.lib/'okio-1.17.2.jar']
        if not all(p.is_file() for p in deps):
            parser.error('Build the APK first and pass its lib directory with --lib.')
        name = 'json-20250517.jar'
        jar = args.lib/name
        if not jar.is_file():
            jar = Path(output)/name
            with urlopen('https://repo.maven.apache.org/maven2/org/json/json/20250517/'+name,timeout=45) as src:
                jar.write_bytes(src.read())
        if hashlib.sha256(jar.read_bytes()).hexdigest() != '3ea61b2a06e31edf1c91134fe9106b0ebb16628be169f3db75bc7a2b06b45796':
            raise RuntimeError('Unexpected host JSON dependency')
        cp = os.pathsep.join(map(str,[*deps,jar,output]))
        actual = ROOT/'AndroidCrew'/'src'/'com'/'tenthson'/'crew'/'CrewSession.java'
        subprocess.run([javac,'--release','8','-Xlint:-options','-encoding','UTF-8','-cp',cp,'-d',output,
                        str(actual), *map(str,HERE.glob('*.java'))],check=True)
        case = Channels()
        try:
            case.setUp()
            tech = case.grant('technician')
            director = case.grant()
            case.api('publish', show='set', audience='field', tag='1', details={
                'version':1,'id':'set','show':'Crew rehearsal','venue':'Hall','warehouse':'Shop',
                'events':[],'tasks':[],'units':[],'cables':[],'trips':[]})
            data = dict(origin='http://127.0.0.1:' + str(case.httpd.server_port),
                        lead=case.key, phone=tech['key'], director=director['key'])
            subprocess.run([java,'-ea','-cp',cp,'com.tenthson.crew.SessionTest'],
                           input=json.dumps(data),text=True,timeout=70,check=True)
        finally:
            case.doCleanups()


if __name__ == '__main__':
    run()
